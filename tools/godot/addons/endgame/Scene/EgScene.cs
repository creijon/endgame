// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

using System;
using System.Collections.Generic;

namespace Endgame.Eg;

/// <summary>A scene that cannot be exported, for a reason the message gives in full.</summary>
public sealed class EgSceneException : Exception
{
    public EgSceneException(string message)
        : base(message)
    {
    }
}

/// <summary>The node types the exporter writes: eg::scene::Node::Type less the custom ones.</summary>
public enum EgSceneNodeType
{
    Empty,
    Drawable,
    Instance,
}

/// <summary>
/// A node of a .esc file as plain values, with its children: what eg::scene::Scene loads into an
/// eg::scene::Node ([t005] has the schema). Nothing here knows about Godot:
/// EgSceneReader fills these in from a Godot scene, and EgSceneWriter writes them out.
/// </summary>
public sealed class EgSceneNode
{
    /// <summary>"nme". Not kept by the loader, except that an instance names a prefab node by it.</summary>
    public string? Name { get; set; }

    /// <summary>"typ".</summary>
    public EgSceneNodeType Type { get; set; } = EgSceneNodeType.Empty;

    /// <summary>"pos", "scl" and "rot", in the parent's space.</summary>
    public EgSceneTransform Transform { get; set; } = EgSceneTransform.Identity;

    /// <summary>"dsp": the dispatch mask, 16 bits.</summary>
    public int Dispatch { get; set; }

    /// <summary>"flg": hidden.</summary>
    public bool Hidden { get; set; }

    /// <summary>"msh", a drawable's: the mesh's name in the mesh table.</summary>
    public string? Mesh { get; set; }

    /// <summary>
    /// "mat": the name of one of the file's materials. A drawable's own, or an instance's, which
    /// then replaces the material of every drawable of its prefab; an instance may have none.
    /// </summary>
    public string? Material { get; set; }

    /// <summary>"ref", an instance's: the name of a node of the prefab tree.</summary>
    public string? Prefab { get; set; }

    /// <summary>"chl".</summary>
    public List<EgSceneNode> Children { get; } = new();
}

/// <summary>
/// A material of a .esc file as plain values: EgMaterial's properties ([t006]), which
/// eg::scene::Resolver::Material holds when the file is loaded.
/// </summary>
public sealed class EgSceneMaterial
{
    /// <summary>The names "shd" can have: the shader slots, in the order of their numbers.</summary>
    public static readonly string[] Shaders =
    [
        "dts", "vt",
        "shader00", "shader01", "shader02", "shader03", "shader04", "shader05", "shader06", "shader07",
        "shader08", "shader09", "shader0a", "shader0b", "shader0c", "shader0d", "shader0e", "shader0f",
    ];

    /// <summary>"nme": what a node's "mat" names it by.</summary>
    public string Name { get; set; } = "";

    /// <summary>"shd": one of Shaders.</summary>
    public string Shader { get; set; } = "dts";

    /// <summary>"dif": red, green and blue, 0 to 1.</summary>
    public float[] Diffuse { get; set; } = [1, 1, 1];

    /// <summary>"spp": the highlight's exponent, 0 to 255, 0 for no highlight.</summary>
    public float SpecularPower { get; set; }

    /// <summary>"frs": 0 to 1.</summary>
    public float FresnelFalloff { get; set; }

    /// <summary>"tex": the texture's name, as its .etx file is named.</summary>
    public string? Texture { get; set; }

    /// <summary>"p0" to "p7": four numbers each, for a custom shader.</summary>
    public float[][] Custom { get; } = [new float[4], new float[4], new float[4], new float[4], new float[4], new float[4], new float[4], new float[4]];
}

/// <summary>A .esc file: its materials and the root nodes of its three trees.</summary>
public sealed class EgSceneFile
{
    /// <summary>"material", in the order the loader numbers them: by shader, so a dispatch list has one run of each.</summary>
    public List<EgSceneMaterial> Materials { get; } = new();

    public EgSceneNode Static { get; set; } = new();

    public EgSceneNode Dynamic { get; set; } = new();

    public EgSceneNode Prefab { get; set; } = new();
}

/// <summary>What was written. The node counts are the loader's: each tree's root is one of them.</summary>
public readonly record struct EgSceneInfo(
    int StaticNodes,
    int DynamicNodes,
    int PrefabNodes,
    int Prefabs,
    int Materials,
    int Bytes)
{
    public string Describe(
        string source,
        string destination)
    {
        return $"{source}: {StaticNodes} static, {DynamicNodes} dynamic and {PrefabNodes} prefab nodes, "
             + $"{Prefabs} prefab{(Prefabs == 1 ? "" : "s")}, {Materials} material{(Materials == 1 ? "" : "s")}"
             + $" -> {destination} ({Bytes} bytes)";
    }
}
