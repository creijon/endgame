// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

using System;
using System.Collections.Generic;
using System.Text.Json;

namespace Endgame.Vu;

/// <summary>
/// A mesh as the encoder takes it: plain arrays, one entry per vertex, and a triangle list that
/// indexes them. Only the positions and the triangles are required; an attribute that is to be
/// exported must be present. Nothing here knows about Godot: AssetExporter fills one in from a
/// Godot Mesh, and FromJson reads one from a file, which is how the tests feed the encoder.
/// Positions and normals are in endgame's axes, z up: AssetExporter turns Godot's as it reads
/// them, and a file's are written as they are given.
/// </summary>
public sealed class EgMeshSource
{
    /// <summary>x, y, z per vertex.</summary>
    public float[] Positions { get; init; } = Array.Empty<float>();

    /// <summary>x, y, z per vertex; they need not be unit length, the encoder normalises them.</summary>
    public float[]? Normals { get; init; }

    /// <summary>s, t per vertex, with (0, 0) the top left of the picture, as Godot has them.</summary>
    public float[]? ST0 { get; init; }

    public float[]? ST1 { get; init; }

    /// <summary>r, g, b, a per vertex, each 0 to 1.</summary>
    public float[]? Colors { get; init; }

    /// <summary>Three vertex indices per triangle.</summary>
    public int[] Triangles { get; init; } = Array.Empty<int>();

    public int VertexCount => Positions.Length / 3;

    public int TriangleCount => Triangles.Length / 3;

    /// <summary>
    /// Reads a mesh from JSON: an object with the flat arrays "positions" (3 numbers a vertex) and
    /// "triangles" (3 indices a triangle), and optionally "normals" (3), "st0" (2),
    /// "st1" (2) and "colors" (4, each 0 to 1).
    /// </summary>
    public static EgMeshSource FromJson(string text)
    {
        JsonDocument document;
        try
        {
            document = JsonDocument.Parse(text);
        }
        catch (JsonException error)
        {
            throw new EgMeshException($"not a JSON mesh: {error.Message}");
        }
        using (document)
        {
            JsonElement root = document.RootElement;
            if (root.ValueKind != JsonValueKind.Object)
                throw new EgMeshException("a JSON mesh is an object with positions and triangles");
            return new EgMeshSource
            {
                Positions = Floats(root, "positions") ?? throw new EgMeshException("the JSON mesh has no positions"),
                Normals = Floats(root, "normals"),
                ST0 = Floats(root, "st0"),
                ST1 = Floats(root, "st1"),
                Colors = Floats(root, "colors"),
                Triangles = Indices(root, "triangles") ?? throw new EgMeshException("the JSON mesh has no triangles"),
            };
        }
    }

    private static float[]? Floats(
        JsonElement root,
        string name)
    {
        if (!root.TryGetProperty(name, out JsonElement array))
            return null;
        if (array.ValueKind != JsonValueKind.Array)
            throw new EgMeshException($"{name} is not an array");
        var values = new List<float>(array.GetArrayLength());
        foreach (JsonElement element in array.EnumerateArray())
        {
            if (element.ValueKind != JsonValueKind.Number)
                throw new EgMeshException($"{name} holds something that is not a number");
            values.Add((float)element.GetDouble());
        }
        return values.ToArray();
    }

    private static int[]? Indices(
        JsonElement root,
        string name)
    {
        if (!root.TryGetProperty(name, out JsonElement array))
            return null;
        if (array.ValueKind != JsonValueKind.Array)
            throw new EgMeshException($"{name} is not an array");
        var values = new List<int>(array.GetArrayLength());
        foreach (JsonElement element in array.EnumerateArray())
        {
            if (element.ValueKind != JsonValueKind.Number || !element.TryGetInt32(out int value))
                throw new EgMeshException($"{name} holds something that is not a whole number");
            values.Add(value);
        }
        return values.ToArray();
    }
}
