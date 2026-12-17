// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

using Godot;

namespace Endgame;

/// <summary>
/// Marks one scene of this project as a PS2 scene. Saved as a .tres beside the scene
/// (assets/scenes/paddock.tres is one); the export walks the assets folder for these and writes a
/// .esc for each, named after the resource file: the JSON text eg::scene::Scene loads, to the
/// schema in tickets/t005_scene.md. EgSceneReader says how a Godot scene becomes one.
/// </summary>
[Tool, GlobalClass]
public partial class EgSceneExport : Resource
{
    [Export]
    public PackedScene? Scene { get; set; }

    /// <summary>
    /// Whether the nodes' names go into the file. The loader keeps none; they are there for
    /// whoever reads the file, and for the loader's messages. A prefab is always named.
    /// </summary>
    [Export]
    public bool Names { get; set; } = true;
}
