// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

using System;
using System.Collections.Generic;
using System.IO;
using System.Text;
using Endgame.Eg;
using Endgame.Gs;
using Endgame.Vu;
using Godot;

namespace Endgame;

/// <summary>An export that cannot go ahead for a reason the message gives in full.</summary>
public sealed class AssetExportException : Exception
{
    public AssetExportException(string message)
        : base(message)
    {
    }
}

/// <summary>
/// The export itself, shared by the editor's Tools menu and the headless command line: finds the
/// export resources in the project, runs the encoders and writes the files the PS2 build embeds.
/// </summary>
public static class AssetExporter
{
    /// <summary>Whether an exception is one whose message says it all, to be shown without a stack trace.</summary>
    public static bool IsReport(Exception error)
    {
        return error is AssetExportException or EgTextureException or EgMeshException or EgSceneException;
    }

    /// <summary>Where the export resources live.</summary>
    public const string AssetRoot = "res://assets";

    private const string OutputSetting = "endgame/export/output_directory";
    private const string OutputDefault = "../../../build/endgame/assets";

    /// <summary>How many files an export wrote.</summary>
    public readonly record struct Counts(
        int Textures,
        int Meshes,
        int Scenes)
    {
        public override string ToString()
        {
            return $"{Textures} texture{(Textures == 1 ? "" : "s")}, {Meshes} mesh{(Meshes == 1 ? "" : "es")} and {Scenes} scene{(Scenes == 1 ? "" : "s")}";
        }
    }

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

    private static void WriteFile(
        string destination,
        byte[] data)
    {
        string? directory = Path.GetDirectoryName(destination);
        if (!string.IsNullOrEmpty(directory))
            Directory.CreateDirectory(directory);
        File.WriteAllBytes(destination, data);
    }

    // --- textures ---

    /// <summary>Loads a PNG from an absolute path or a res:// path as an RGBA image.</summary>
    public static Image LoadImage(string path)
    {
        string absolute = path.StartsWith("res://") || path.StartsWith("user://") ? ProjectSettings.GlobalizePath(path) : path;
        if (!File.Exists(absolute))
            throw new EgTextureException($"{path}: no such file");
        Image? image = Image.LoadFromFile(absolute);
        if (image == null)
            throw new EgTextureException($"{path}: not an image Godot can load");
        if (image.IsCompressed())
            image.Decompress();
        image.Convert(Image.Format.Rgba8);
        return image;
    }

    /// <summary>Loads a PNG from an absolute path or a res:// path as RGBA bytes.</summary>
    public static byte[] LoadRgba(
        string path,
        out int width,
        out int height)
    {
        Image image = LoadImage(path);
        width = image.GetWidth();
        height = image.GetHeight();
        return image.GetData();
    }

    /// <summary>
    /// Encodes one image file with the given options and writes the .etx. With a width or a
    /// height in the options the image is resampled to it first, by Lanczos, which filters on
    /// the way down; each channel by itself, alpha included.
    /// </summary>
    public static EgTextureInfo EncodeFile(
        string source,
        string destination,
        EgTextureOptions options)
    {
        foreach (int size in (int[])[options.Width, options.Height])
        {
            if (size != 0 && Array.IndexOf(EgTextureOptions.Sizes, size) < 0)
                throw new EgTextureException($"{source}: {size} is not a size to resample to; they are {string.Join(", ", EgTextureOptions.Sizes)} texels");
        }
        Image image = LoadImage(source);
        int sourceWidth = image.GetWidth();
        int sourceHeight = image.GetHeight();
        int width = options.Width > 0 ? options.Width : sourceWidth;
        int height = options.Height > 0 ? options.Height : sourceHeight;
        bool resampled = width != sourceWidth || height != sourceHeight;
        if (resampled)
            image.Resize(width, height, Image.Interpolation.Lanczos);

        byte[] data = EgTextureEncoder.Encode(width, height, image.GetData(), options, out EgTextureInfo info);
        if (resampled)
        {
            info.SourceWidth = sourceWidth;
            info.SourceHeight = sourceHeight;
        }
        WriteFile(destination, data);
        return info;
    }

    // --- meshes ---

    /// <summary>
    /// A Godot mesh as the encoder takes one: the arrays of every surface run together, with only
    /// the attributes asked for read. The surfaces must be triangle lists; an attribute that is
    /// asked for and that a surface lacks is an error. Positions and normals are turned from
    /// Godot's axes (y up) to endgame's (z up) on the way, by EgAxes. The rest goes through as
    /// Godot holds it: its winding (clockwise seen from the front), which the turn leaves alone,
    /// and its UVs (0, 0 at the top left of the picture).
    /// </summary>
    public static EgMeshSource ReadMesh(
        Mesh mesh,
        EgMeshAttributes attributes,
        string name)
    {
        var positions = new List<float>();
        var normals = attributes.HasFlag(EgMeshAttributes.Normal) ? new List<float>() : null;
        var st0 = attributes.HasFlag(EgMeshAttributes.ST0) ? new List<float>() : null;
        var st1 = attributes.HasFlag(EgMeshAttributes.ST1) ? new List<float>() : null;
        var colors = attributes.HasFlag(EgMeshAttributes.Color) ? new List<float>() : null;
        var triangles = new List<int>();

        int surfaces = mesh.GetSurfaceCount();
        if (surfaces == 0)
            throw new EgMeshException($"{name}: the mesh has no surfaces");
        for (int surface = 0; surface < surfaces; ++surface)
        {
            string where = surfaces == 1 ? name : $"{name}: surface {surface}";
            if (mesh is ArrayMesh arrayMesh && arrayMesh.SurfaceGetPrimitiveType(surface) != Mesh.PrimitiveType.Triangles)
                throw new EgMeshException($"{where} is not a triangle list");
            Godot.Collections.Array arrays = mesh.SurfaceGetArrays(surface);

            Variant Attribute(
                Mesh.ArrayType type,
                string what)
            {
                Variant array = arrays[(int)type];
                if (array.VariantType == Variant.Type.Nil)
                    throw new EgMeshException($"{where} has no {what}; untick it, or give the mesh one");
                return array;
            }

            int first = positions.Count / 3;
            Vector3[] vertices = Attribute(Mesh.ArrayType.Vertex, "positions").AsVector3Array();
            foreach (Vector3 v in vertices)
            {
                Vector3 p = EgAxes.ToEndgame(v);
                positions.Add(p.X);
                positions.Add(p.Y);
                positions.Add(p.Z);
            }
            if (normals != null)
            {
                foreach (Vector3 n in Attribute(Mesh.ArrayType.Normal, "normals").AsVector3Array())
                {
                    Vector3 turned = EgAxes.ToEndgame(n);
                    normals.Add(turned.X);
                    normals.Add(turned.Y);
                    normals.Add(turned.Z);
                }
            }
            if (st0 != null)
            {
                foreach (Vector2 uv in Attribute(Mesh.ArrayType.TexUV, "ST0 (UV)").AsVector2Array())
                {
                    st0.Add(uv.X);
                    st0.Add(uv.Y);
                }
            }
            if (st1 != null)
            {
                foreach (Vector2 uv in Attribute(Mesh.ArrayType.TexUV2, "ST1 (UV2)").AsVector2Array())
                {
                    st1.Add(uv.X);
                    st1.Add(uv.Y);
                }
            }
            if (colors != null)
            {
                foreach (Color c in Attribute(Mesh.ArrayType.Color, "color").AsColorArray())
                {
                    colors.Add(c.R);
                    colors.Add(c.G);
                    colors.Add(c.B);
                    colors.Add(c.A);
                }
            }

            Variant indices = arrays[(int)Mesh.ArrayType.Index];
            if (indices.VariantType == Variant.Type.Nil)
            {
                for (int i = 0; i < vertices.Length; ++i)
                    triangles.Add(first + i);
            }
            else
            {
                foreach (int index in indices.AsInt32Array())
                    triangles.Add(first + index);
            }
        }

        return new EgMeshSource
        {
            Positions = positions.ToArray(),
            Normals = normals?.ToArray(),
            ST0 = st0?.ToArray(),
            ST1 = st1?.ToArray(),
            Colors = colors?.ToArray(),
            Triangles = triangles.ToArray(),
        };
    }

    /// <summary>Encodes a mesh with the given options and writes the .ems.</summary>
    public static EgMeshInfo EncodeMesh(
        EgMeshSource source,
        string destination,
        EgMeshOptions options)
    {
        byte[] data = EgMeshEncoder.Encode(source, options, out EgMeshInfo info);
        WriteFile(destination, data);
        return info;
    }

    /// <summary>
    /// Loads a mesh by its path: a model in the project (res://), or a mesh resource file
    /// anywhere. Models come through Godot's importers, so the project must have been imported
    /// since the file last changed: the editor does that when it opens the project, and
    /// godot --headless --import does it for the build.
    /// </summary>
    public static Mesh LoadMesh(string path)
    {
        if (!ResourceLoader.Exists(path))
            throw new EgMeshException($"{path}: no such resource, or not imported yet; a model has to be in the project, where godot --headless --import (which make runs) imports it");
        Mesh? mesh = ResourceLoader.Load(path) as Mesh;
        if (mesh == null)
            throw new EgMeshException($"{path}: not a mesh; an .obj must be imported as a Mesh in the Import dock");
        return mesh;
    }

    // --- scenes ---

    /// <summary>
    /// The names of the meshes the EgMeshExport resources under root export, for a scene's
    /// drawables to name their meshes by.
    /// </summary>
    public static EgMeshNames FindMeshNames(string root)
    {
        var names = new EgMeshNames();
        foreach (string path in FindResources(root))
        {
            if (ResourceLoader.Load(path) is EgMeshExport { Mesh: not null } export)
                names.Add(export.Mesh, path, export.Attributes);
        }
        return names;
    }

    /// <summary>Reads the scene at a path (res:// or absolute) and writes the .esc.</summary>
    public static EgSceneInfo ExportScene(
        string scene,
        string destination,
        EgMeshNames meshes,
        bool names,
        Action<string> log)
    {
        EgSceneFile file = EgSceneReader.Read(scene, meshes, names, log);
        string text;
        EgSceneInfo info;
        try
        {
            text = EgSceneWriter.Write(file, out info);
        }
        catch (EgSceneException error)
        {
            // The writer names a node by its place in the file; say which scene's file.
            throw new EgSceneException($"{scene}: {error.Message}");
        }
        WriteFile(destination, new UTF8Encoding(false).GetBytes(text));
        return info;
    }

    // --- the project ---

    /// <summary>Every .tres under root (res:// path), sorted.</summary>
    private static List<string> FindResources(string root)
    {
        var paths = new List<string>();
        CollectResources(root, paths);
        paths.Sort(StringComparer.Ordinal);
        return paths;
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
    /// Exports every texture, mesh and scene resource under root into outputDirectory, one line of
    /// log per file. Returns the numbers written; throws on the first failure.
    /// </summary>
    public static Counts ExportAll(
        string root,
        string outputDirectory,
        Action<string> log)
    {
        int textures = 0;
        int meshes = 0;
        var written = new Dictionary<string, string>(); // file name to the resource it came from
        // The scenes go last: their drawables name their meshes by the resources that export them.
        var meshNames = new EgMeshNames();
        var scenes = new List<(string Path, EgSceneExport Export)>();

        string Destination(
            string path,
            string extension)
        {
            string name = Path.GetFileNameWithoutExtension(path) + extension;
            if (written.TryGetValue(name, out string? other))
                throw new AssetExportException($"{path} and {other} would both be written as {name}; the output is one flat directory, so rename one");
            written.Add(name, path);
            return Path.Combine(outputDirectory, name);
        }

        foreach (string path in FindResources(root))
        {
            // A resource that does not load would otherwise be passed over as if it were not ours.
            Resource? resource = ResourceLoader.Load(path);
            if (resource == null)
                throw new AssetExportException($"{path}: could not be loaded; if it uses a model, import the project first (godot --headless --import, which make runs)");
            switch (resource)
            {
                case EgTextureExport texture:
                    ExportTexture(path, texture, Destination(path, ".etx"), log);
                    ++textures;
                    break;
                case EgMeshExport mesh:
                    ExportMesh(path, mesh, Destination(path, ".ems"), log);
                    meshNames.Add(mesh.Mesh!, path, mesh.Attributes);
                    ++meshes;
                    break;
                case EgSceneExport scene:
                    scenes.Add((path, scene));
                    break;
            }
        }
        foreach ((string path, EgSceneExport export) in scenes)
        {
            if (export.Scene == null)
                throw new EgSceneException($"{path}: no scene set");
            string destination = Destination(path, ".esc");
            EgSceneInfo info = ExportScene(export.Scene.ResourcePath, destination, meshNames, export.Names, log);
            log(info.Describe(export.Scene.ResourcePath, destination));
        }
        return new Counts(textures, meshes, scenes.Count);
    }

    private static void ExportTexture(
        string path,
        EgTextureExport export,
        string destination,
        Action<string> log)
    {
        if (string.IsNullOrEmpty(export.Source))
            throw new EgTextureException($"{path}: no source image set");
        EgTextureInfo info = EncodeFile(export.Source, destination, export.ToOptions());
        if (!info.PowerOfTwo)
            log($"warning: {export.Source} is {info.Width}x{info.Height}, not a power of two; TEX0 rounds TW/TH up");
        log(info.Describe(export.Source, destination));
    }

    private static void ExportMesh(
        string path,
        EgMeshExport export,
        string destination,
        Action<string> log)
    {
        if (export.Mesh == null)
            throw new EgMeshException($"{path}: no mesh set");
        string source = string.IsNullOrEmpty(export.Mesh.ResourcePath) ? path : export.Mesh.ResourcePath;
        int surfaces = export.Mesh.GetSurfaceCount();
        if (surfaces > 1)
            log($"warning: {source} has {surfaces} surfaces, exported as one mesh; their materials are not exported");
        EgMeshInfo info = EncodeMesh(ReadMesh(export.Mesh, export.Attributes, source), destination, export.ToOptions());
        log(info.Describe(source, destination));
    }
}
