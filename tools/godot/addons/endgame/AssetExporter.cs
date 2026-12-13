// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

using System;
using System.Collections.Generic;
using System.IO;
using Endgame.Gs;
using Godot;

namespace Endgame;

/// <summary>
/// The export itself, shared by the editor's Tools menu and the headless command line: finds the
/// export resources in the project, runs the encoders and writes the files the PS2 build embeds.
/// </summary>
public static class AssetExporter
{
    /// <summary>Where the export resources live.</summary>
    public const string AssetRoot = "res://assets";

    private const string OutputSetting = "endgame/export/output_directory";
    private const string OutputDefault = "../../../build/endgame/assets";

    /// <summary>The output directory from the project settings, as an absolute path.</summary>
    public static string OutputDirectory()
    {
        string value = ProjectSettings.HasSetting(OutputSetting)
            ? ProjectSettings.GetSetting(OutputSetting).AsString()
            : OutputDefault;
        if (value.StartsWith("res://") || value.StartsWith("user://"))
            return ProjectSettings.GlobalizePath(value);
        return Path.GetFullPath(Path.Combine(ProjectSettings.GlobalizePath("res://"), value));
    }

    /// <summary>Loads a PNG from an absolute path or a res:// path as RGBA bytes.</summary>
    public static byte[] LoadRgba(
        string path,
        out int width,
        out int height)
    {
        string absolute = path.StartsWith("res://") || path.StartsWith("user://") ? ProjectSettings.GlobalizePath(path) : path;
        if (!File.Exists(absolute))
            throw new GsTextureException($"{path}: no such file");
        Image? image = Image.LoadFromFile(absolute);
        if (image == null)
            throw new GsTextureException($"{path}: not an image Godot can load");
        if (image.IsCompressed())
            image.Decompress();
        image.Convert(Image.Format.Rgba8);
        width = image.GetWidth();
        height = image.GetHeight();
        return image.GetData();
    }

    /// <summary>Encodes one image file with the given options and writes the .gst.</summary>
    public static GsTextureInfo EncodeFile(
        string source,
        string destination,
        GsTextureOptions options)
    {
        byte[] rgba = LoadRgba(source, out int width, out int height);
        byte[] data = GsTextureEncoder.Encode(width, height, rgba, options, out GsTextureInfo info);
        string? directory = Path.GetDirectoryName(destination);
        if (!string.IsNullOrEmpty(directory))
            Directory.CreateDirectory(directory);
        File.WriteAllBytes(destination, data);
        return info;
    }

    /// <summary>Every .tres under root (res:// path), sorted, that is a GsTextureExport.</summary>
    public static List<(string Path, GsTextureExport Export)> FindTextureExports(string root)
    {
        var paths = new List<string>();
        CollectResources(root, paths);
        paths.Sort(StringComparer.Ordinal);
        var exports = new List<(string, GsTextureExport)>();
        foreach (string path in paths)
        {
            Resource? resource = ResourceLoader.Load(path);
            if (resource is GsTextureExport export)
                exports.Add((path, export));
        }
        return exports;
    }

    private static void CollectResources(
        string directory,
        List<string> paths)
    {
        using DirAccess? dir = DirAccess.Open(directory);
        if (dir == null)
            return;
        dir.ListDirBegin();
        for (string name = dir.GetNext(); name != ""; name = dir.GetNext())
        {
            if (name == "." || name == "..")
                continue;
            string path = directory.TrimEnd('/') + "/" + name;
            if (dir.CurrentIsDir())
                CollectResources(path, paths);
            else if (name.EndsWith(".tres", StringComparison.Ordinal))
                paths.Add(path);
        }
        dir.ListDirEnd();
    }

    /// <summary>
    /// Exports every texture resource under root into outputDirectory, one line of log per file.
    /// Returns the number written; throws on the first failure.
    /// </summary>
    public static int ExportTextures(
        string root,
        string outputDirectory,
        Action<string> log)
    {
        int written = 0;
        foreach ((string path, GsTextureExport export) in FindTextureExports(root))
        {
            if (string.IsNullOrEmpty(export.Source))
                throw new GsTextureException($"{path}: no source image set");
            string name = Path.GetFileNameWithoutExtension(path) + ".gst";
            string destination = Path.Combine(outputDirectory, name);
            GsTextureInfo info = EncodeFile(export.Source, destination, export.ToOptions());
            if (!info.PowerOfTwo)
                log($"warning: {export.Source} is {info.Width}x{info.Height}, not a power of two; TEX0 rounds TW/TH up");
            log(info.Describe(export.Source, destination));
            ++written;
        }
        return written;
    }
}
