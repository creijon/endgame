// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

using System;
using System.Collections.Generic;
using Endgame.Eg;
using Endgame.Gs;
using Endgame.Vu;
using Godot;

namespace Endgame;

/// <summary>
/// The headless entry point, which the Makefiles and tests use:
///
///     godot --headless --path tools/godot --script res://addons/endgame/ExportCli.cs -- export [--out DIR]
///     godot --headless --path tools/godot --script res://addons/endgame/ExportCli.cs -- encode in.png -o out.etx
///             --psm ct32|ct24|ct16|t8|t4 [--colours N]
///             [--quantize auto|mediancut|popular] [--dither] [--width N] [--height N]
///     godot --headless --path tools/godot --script res://addons/endgame/ExportCli.cs -- encode-mesh MESH -o out.ems
///             [--normal] [--st0] [--st1] [--color] [--packet-vertices N]
///     godot --headless --path tools/godot --script res://addons/endgame/ExportCli.cs -- export-scene SCENE -o out.esc
///             [--no-names]
///
/// "export" writes a .etx for every EgTextureExport resource, a .ems for every EgMeshExport
/// resource and a .esc for every EgSceneExport resource under res://assets into DIR (the
/// project's endgame/export/output_directory setting when --out is absent). "encode" takes the
/// same flags as tools/png2gs.py encode, for one file at a time, and --width and --height, which
/// are the resource's Width and Height: the size to resample the image to (8, 16, 32, 64, 128 or
/// 256 texels). "encode-mesh" does one mesh: MESH
/// is the path of a mesh Godot can load, which for a model means a res:// path in the project (an
/// imported .obj, say), or a .json file of plain arrays (EgMeshSource.FromJson), which is how the
/// tests feed the encoder; the flags are the resource's check boxes. "export-scene" does one
/// scene: SCENE is a .tscn, in the project or not; its meshes are named by the project's
/// EgMeshExport resources, as in "export". The assembly must be built first (dotnet build in
/// tools/godot), and models imported (godot --headless --import); the process exits 0 on success
/// and 1 on any error.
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
        catch (Exception error) when (AssetExporter.IsReport(error))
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
            case "encode-mesh":
                return EncodeMesh(args);
            case "export-scene":
                return ExportScene(args);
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
        GD.PrintErr("       ... -- encode in.png -o out.etx --psm ct32|ct24|ct16|t8|t4 [--colours N] [--quantize auto|mediancut|popular] [--dither] [--width N] [--height N]");
        GD.PrintErr("       ... -- encode-mesh res://model|mesh.tres|mesh.json -o out.ems [--normal] [--st0] [--st1] [--color] [--packet-vertices N]");
        GD.PrintErr("       ... -- export-scene scene.tscn -o out.esc [--no-names]");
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
        AssetExporter.Counts written = AssetExporter.ExportAll(AssetExporter.AssetRoot, outDir, GD.Print);
        GD.Print($"endgame: {written} exported to {outDir}");
        return 0;
    }

    private static int Encode(string[] args)
    {
        string? input = null;
        string? output = null;
        EgTextureFormat? format = null;
        int? colours = null;
        QuantizerKind quantizer = QuantizerKind.Auto;
        bool dither = false;
        int width = 0;
        int height = 0;

        for (int i = 1; i < args.Length; ++i)
        {
            string arg = args[i];
            string Next()
            {
                if (i + 1 >= args.Length)
                    throw new EgTextureException($"{arg} needs a value");
                return args[++i];
            }
            switch (arg)
            {
                case "-o":
                case "--output":
                    output = CallerPath(Next());
                    break;
                case "--psm":
                    format = EgTextureFormat.FromKey(Next()) ?? throw new EgTextureException($"unknown format {args[i]}; use ct32, ct24, ct16, t8 or t4");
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
                        _ => throw new EgTextureException($"unknown quantizer {args[i]}; use auto, mediancut or popular"),
                    };
                    break;
                case "--dither":
                    dither = true;
                    break;
                case "--width":
                    width = ParseInt(Next(), "--width");
                    break;
                case "--height":
                    height = ParseInt(Next(), "--height");
                    break;
                default:
                    if (arg.StartsWith('-') || input != null)
                        return Usage();
                    input = CallerPath(arg);
                    break;
            }
        }
        if (input == null || output == null || format == null)
            return Usage();

        var options = new EgTextureOptions
        {
            Width = width,
            Height = height,
            Format = format,
            Colours = colours,
            Quantizer = quantizer,
            Dither = dither,
        };
        EgTextureInfo info = AssetExporter.EncodeFile(input, output, options);
        if (!info.PowerOfTwo)
            GD.PrintErr($"endgame: warning: {info.Width}x{info.Height} is not a power of two; TEX0 rounds TW/TH up");
        GD.Print(info.Describe(input, output));
        return 0;
    }

    private static int EncodeMesh(string[] args)
    {
        string? input = null;
        string? output = null;
        EgMeshAttributes attributes = EgMeshAttributes.Position;
        int? packetVertices = null;

        for (int i = 1; i < args.Length; ++i)
        {
            string arg = args[i];
            switch (arg)
            {
                case "-o":
                case "--output":
                    if (i + 1 >= args.Length)
                        throw new EgMeshException($"{arg} needs a value");
                    output = CallerPath(args[++i]);
                    break;
                case "--normal":
                    attributes |= EgMeshAttributes.Normal;
                    break;
                case "--st0":
                    attributes |= EgMeshAttributes.ST0;
                    break;
                case "--st1":
                    attributes |= EgMeshAttributes.ST1;
                    break;
                case "--color":
                    attributes |= EgMeshAttributes.Color;
                    break;
                case "--packet-vertices":
                    if (i + 1 >= args.Length)
                        throw new EgMeshException($"{arg} needs a value");
                    packetVertices = ParseInt(args[++i], "--packet-vertices");
                    break;
                default:
                    if (arg.StartsWith('-') || input != null)
                        return Usage();
                    input = CallerPath(arg);
                    break;
            }
        }
        if (input == null || output == null)
            return Usage();

        EgMeshSource source;
        if (input.EndsWith(".json", StringComparison.OrdinalIgnoreCase))
        {
            if (!System.IO.File.Exists(input))
                throw new EgMeshException($"{input}: no such file");
            source = EgMeshSource.FromJson(System.IO.File.ReadAllText(input));
        }
        else
        {
            source = AssetExporter.ReadMesh(AssetExporter.LoadMesh(input), attributes, input);
        }

        var options = new EgMeshOptions
        {
            Attributes = attributes,
            PacketVertices = packetVertices ?? new EgMeshOptions().PacketVertices,
        };
        EgMeshInfo info = AssetExporter.EncodeMesh(source, output, options);
        GD.Print(info.Describe(input, output));
        return 0;
    }

    private static int ExportScene(string[] args)
    {
        string? input = null;
        string? output = null;
        bool names = true;

        for (int i = 1; i < args.Length; ++i)
        {
            string arg = args[i];
            switch (arg)
            {
                case "-o":
                case "--output":
                    if (i + 1 >= args.Length)
                        throw new EgSceneException($"{arg} needs a value");
                    output = CallerPath(args[++i]);
                    break;
                case "--no-names":
                    names = false;
                    break;
                default:
                    if (arg.StartsWith('-') || input != null)
                        return Usage();
                    input = CallerPath(arg);
                    break;
            }
        }
        if (input == null || output == null)
            return Usage();

        EgMeshNames meshes = AssetExporter.FindMeshNames(AssetExporter.AssetRoot);
        EgSceneInfo info = AssetExporter.ExportScene(input, output, meshes, names, GD.Print);
        GD.Print(info.Describe(input, output));
        return 0;
    }

    private static int ParseInt(
        string text,
        string flag)
    {
        if (!int.TryParse(text, out int value))
            throw new EgTextureException($"{flag} wants a number, not {text}");
        return value;
    }
}
