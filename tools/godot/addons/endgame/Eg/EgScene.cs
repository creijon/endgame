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
/// eg::scene::Node (tickets/t005_scene.md has the schema). Nothing here knows about Godot:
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

    /// <summary>"drw", a drawable's: the Drawable index, 16 bits.</summary>
    public int Drawable { get; set; }

    /// <summary>"ref", an instance's: the name of a node of the prefab tree.</summary>
    public string? Prefab { get; set; }

    /// <summary>"chl".</summary>
    public List<EgSceneNode> Children { get; } = new();
}

/// <summary>A .esc file: the root nodes of its three trees.</summary>
public sealed class EgSceneFile
{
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
    int Bytes)
{
    public string Describe(
        string source,
        string destination)
    {
        return $"{source}: {StaticNodes} static, {DynamicNodes} dynamic and {PrefabNodes} prefab nodes, "
             + $"{Prefabs} prefab{(Prefabs == 1 ? "" : "s")} -> {destination} ({Bytes} bytes)";
    }
}
