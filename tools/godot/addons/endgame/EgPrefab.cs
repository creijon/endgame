// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

using Godot;

namespace Endgame;

/// <summary>
/// The root of a scene that is instanced as a prefab ([t005]), for giving an instance a material:
/// - Material, set on the node that instances the scene, is drawn on every mesh of the prefab in
///   place of its own, the meshes of prefabs inside it too. The export writes it as the
///   instance's "mat".
/// - Of prefabs inside prefabs the outermost one's material counts.
/// - A mesh the instancing scene adds under the instance is that scene's: it keeps its own.
/// The viewport shows it through the RenderingServer, past the meshes' own Material Override,
/// which is left as it is: nothing of it is saved with the scene.
/// </summary>
[Tool, GlobalClass]
public partial class EgPrefab : Node3D
{
    private EgMaterial? _material;

    [Export]
    public EgMaterial? Material
    {
        get => _material;
        set
        {
            _material = value;
            Refresh();
        }
    }

    public override void _Ready()
    {
        Refresh();
    }

    /// <summary>Whether a node is one of this prefab's own, not one a scene added under an instance of it.</summary>
    public bool Owns(Node node)
    {
        Node? owner = node.Owner;
        return owner == this || (owner != null && IsAncestorOf(owner));
    }

    /// <summary>Draws the prefab's meshes as the outermost material over each has them.</summary>
    private void Refresh()
    {
        // From the outermost prefab this one is in that has a material: its covers this one's.
        EgPrefab from = this;
        for (Node? above = GetParent(); above != null; above = above.GetParent())
        {
            if (above is EgPrefab { _material: not null } outer && outer.Owns(this))
                from = outer;
        }
        from.Show(from, null);
    }

    private void Show(
        Node node,
        EgMaterial? material)
    {
        if (node is GeometryInstance3D geometry)
        {
            Material? shown = material ?? geometry.MaterialOverride;
            RenderingServer.InstanceGeometrySetMaterialOverride(geometry.GetInstance(), shown?.GetRid() ?? default);
        }
        // A prefab inside gives its material to its own nodes, not to what was added under it.
        EgPrefab? prefab = material == null ? node as EgPrefab : null;
        foreach (Node child in node.GetChildren())
        {
            if (Owns(child))
                Show(child, prefab == null || prefab.Owns(child) ? material ?? prefab?._material : null);
        }
    }
}
