// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

using System;
using System.Collections.Generic;
using Endgame.Gs;
using Godot;

namespace Endgame;

/// <summary>
/// The headless entry point, which the Makefiles and tests use:
///
///     godot --headless --path tools/godot --script res://addons/endgame/ExportCli.cs -- export [--out DIR]
///     godot --headless --path tools/godot --script res://addons/endgame/ExportCli.cs -- encode in.png -o out.gst
///             --psm ct32|ct24|ct16|t8|t4 --page N [--clut-page N] [--colours N]
///             [--quantize auto|mediancut|popular] [--dither]
///
/// "export" writes a .gst for every GsTextureExport resource under res://assets into DIR (the
/// project's endgame/export/output_directory setting when --out is absent). "encode" takes the
/// same flags as tools/png2gs.py encode, for one file at a time. The assembly must be built
/// first (dotnet build in tools/godot); the process exits 0 on success and 1 on any error.
///
/// Godot moves to the project folder when it starts, so relative paths on the command line are
/// resolved here against the directory the command was run from (the shell's PWD), as any other
/// command-line tool would take them.
/// </summary>
public partial class ExportCli : SceneTree
{
    public override void _Initialize()
    {
        int code;
        try
        {
            code = Run(OS.GetCmdlineUserArgs());
        }
        catch (GsTextureException error)
        {
            GD.PrintErr($"endgame: {error.Message}");
            code = 1;
        }
        catch (Exception error)
        {
            GD.PrintErr($"endgame: {error}");
            code = 1;
        }
        Quit(code);
    }

    private static int Run(string[] args)
    {
        if (args.Length == 0)
            return Usage();
        switch (args[0])
        {
            case "export":
                return Export(args);
            case "encode":
                return Encode(args);
            default:
                return Usage();
        }
    }

    /// <summary>
    /// A path from the command line as the caller meant it: res://, user:// and absolute paths as
    /// they are, relative ones against the caller's working directory rather than Godot's.
    /// </summary>
    private static string CallerPath(string path)
    {
        if (path.StartsWith("res://") || path.StartsWith("user://") || System.IO.Path.IsPathRooted(path))
            return path;
        string? caller = System.Environment.GetEnvironmentVariable("PWD");
        if (string.IsNullOrEmpty(caller) || !System.IO.Directory.Exists(caller))
            return path;
        return System.IO.Path.GetFullPath(System.IO.Path.Combine(caller, path));
    }

    private static int Usage()
    {
        GD.PrintErr("usage: ... -- export [--out DIR]");
        GD.PrintErr("       ... -- encode in.png -o out.gst --psm ct32|ct24|ct16|t8|t4 --page N [--clut-page N] [--colours N] [--quantize auto|mediancut|popular] [--dither]");
        return 1;
    }

    private static int Export(string[] args)
    {
        string? outDir = null;
        for (int i = 1; i < args.Length; ++i)
        {
            if (args[i] == "--out" && i + 1 < args.Length)
                outDir = CallerPath(args[++i]);
            else
                return Usage();
        }
        outDir ??= AssetExporter.OutputDirectory();
        int written = AssetExporter.ExportTextures(AssetExporter.AssetRoot, outDir, GD.Print);
        GD.Print($"endgame: {written} texture{(written == 1 ? "" : "s")} exported to {outDir}");
        return 0;
    }

    private static int Encode(string[] args)
    {
        string? input = null;
        string? output = null;
        GsTextureFormat? format = null;
        int? page = null;
        int? clutPage = null;
        int? colours = null;
        QuantizerKind quantizer = QuantizerKind.Auto;
        bool dither = false;

        for (int i = 1; i < args.Length; ++i)
        {
            string arg = args[i];
            string Next()
            {
                if (i + 1 >= args.Length)
                    throw new GsTextureException($"{arg} needs a value");
                return args[++i];
            }
            switch (arg)
            {
                case "-o":
                case "--output":
                    output = CallerPath(Next());
                    break;
                case "--psm":
                    format = GsTextureFormat.FromKey(Next()) ?? throw new GsTextureException($"unknown format {args[i]}; use ct32, ct24, ct16, t8 or t4");
                    break;
                case "--page":
                    page = ParseInt(Next(), "--page");
                    break;
                case "--clut-page":
                    clutPage = ParseInt(Next(), "--clut-page");
                    break;
                case "--colours":
                    colours = ParseInt(Next(), "--colours");
                    break;
                case "--quantize":
                    quantizer = Next() switch
                    {
                        "auto" => QuantizerKind.Auto,
                        "mediancut" => QuantizerKind.MedianCut,
                        "popular" => QuantizerKind.Popular,
                        _ => throw new GsTextureException($"unknown quantizer {args[i]}; use auto, mediancut or popular"),
                    };
                    break;
                case "--dither":
                    dither = true;
                    break;
                default:
                    if (arg.StartsWith('-') || input != null)
                        return Usage();
                    input = CallerPath(arg);
                    break;
            }
        }
        if (input == null || output == null || format == null || page == null)
            return Usage();

        var options = new GsTextureOptions
        {
            Format = format,
            Page = page.Value,
            ClutPage = clutPage,
            Colours = colours,
            Quantizer = quantizer,
            Dither = dither,
        };
        GsTextureInfo info = AssetExporter.EncodeFile(input, output, options);
        if (!info.PowerOfTwo)
            GD.PrintErr($"endgame: warning: {info.Width}x{info.Height} is not a power of two; TEX0 rounds TW/TH up");
        GD.Print(info.Describe(input, output));
        return 0;
    }

    private static int ParseInt(
        string text,
        string flag)
    {
        if (!int.TryParse(text, out int value))
            throw new GsTextureException($"{flag} wants a number, not {text}");
        return value;
    }
}
