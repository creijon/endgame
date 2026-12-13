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
/// </summary>
public sealed class VuMeshSource
{
    /// <summary>x, y, z per vertex.</summary>
    public float[] Positions { get; init; } = Array.Empty<float>();

    /// <summary>x, y, z per vertex; they need not be unit length, the encoder normalises them.</summary>
    public float[]? Normals { get; init; }

    /// <summary>s, t per vertex, with (0, 0) the top left of the picture, as Godot has them.</summary>
    public float[]? TexCoord0 { get; init; }

    public float[]? TexCoord1 { get; init; }

    /// <summary>r, g, b, a per vertex, each 0 to 1.</summary>
    public float[]? Colors { get; init; }

    /// <summary>Three vertex indices per triangle.</summary>
    public int[] Triangles { get; init; } = Array.Empty<int>();

    public int VertexCount => Positions.Length / 3;

    public int TriangleCount => Triangles.Length / 3;

    /// <summary>
    /// Reads a mesh from JSON: an object with the flat arrays "positions" (3 numbers a vertex) and
    /// "triangles" (3 indices a triangle), and optionally "normals" (3), "texCoord0" (2),
    /// "texCoord1" (2) and "colors" (4, each 0 to 1).
    /// </summary>
    public static VuMeshSource FromJson(string text)
    {
        JsonDocument document;
        try
        {
            document = JsonDocument.Parse(text);
        }
        catch (JsonException error)
        {
            throw new VuMeshException($"not a JSON mesh: {error.Message}");
        }
        using (document)
        {
            JsonElement root = document.RootElement;
            if (root.ValueKind != JsonValueKind.Object)
                throw new VuMeshException("a JSON mesh is an object with positions and triangles");
            return new VuMeshSource
            {
                Positions = Floats(root, "positions") ?? throw new VuMeshException("the JSON mesh has no positions"),
                Normals = Floats(root, "normals"),
                TexCoord0 = Floats(root, "texCoord0"),
                TexCoord1 = Floats(root, "texCoord1"),
                Colors = Floats(root, "colors"),
                Triangles = Indices(root, "triangles") ?? throw new VuMeshException("the JSON mesh has no triangles"),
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
            throw new VuMeshException($"{name} is not an array");
        var values = new List<float>(array.GetArrayLength());
        foreach (JsonElement element in array.EnumerateArray())
        {
            if (element.ValueKind != JsonValueKind.Number)
                throw new VuMeshException($"{name} holds something that is not a number");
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
            throw new VuMeshException($"{name} is not an array");
        var values = new List<int>(array.GetArrayLength());
        foreach (JsonElement element in array.EnumerateArray())
        {
            if (element.ValueKind != JsonValueKind.Number || !element.TryGetInt32(out int value))
                throw new VuMeshException($"{name} holds something that is not a whole number");
            values.Add(value);
        }
        return values.ToArray();
    }
}
