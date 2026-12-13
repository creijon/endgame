// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

using Endgame.Vu;
using Godot;

namespace Endgame;

/// <summary>
/// How one mesh in this project becomes a PS2 mesh: the mesh, a check box for each vertex
/// attribute to export, and the size of a VU1 packet. Saved as a .tres beside the model
/// (assets/models/stanford-bunny.tres is one); the export walks the assets folder for these and
/// writes a .vum for each, named after the resource file. Edit the values in the inspector; the
/// build runs the same export headlessly.
///
/// The mesh is any Godot Mesh: an OBJ, which Godot imports as one, with the options of its
/// Import dock applied; a mesh saved out of an imported scene; or one of Godot's own. All its
/// surfaces are exported as one. The triangles are exported as triangle strips in groups of four
/// vertices, the layout framework/include/ps2/mesh.h describes.
/// </summary>
[Tool, GlobalClass]
public partial class VuMeshExport : Resource
{
    [Export]
    public Mesh? Mesh { get; set; }

    /// <summary>
    /// The most vertices in one packet, a multiple of four: as many as the renderer's VU1 buffers
    /// hold, input and output.
    /// </summary>
    [Export(PropertyHint.Range, "4,1020,4")]
    public int PacketVertices { get; set; } = 64;

    /// <summary>Always exported: shown ticked and cannot be changed.</summary>
    // A category and not a group: the inspector shows groups folded until they are clicked, and
    // these are what the resource is for.
    [ExportCategory("Vertex Attributes")]
    [Export]
    public bool Position
    {
        get => true;
        set { }
    }

    /// <summary>The unit normal.</summary>
    [Export]
    public bool Normal { get; set; }

    /// <summary>The first set of texture coordinates (Godot's UV).</summary>
    [Export]
    public bool TexCoord0 { get; set; }

    /// <summary>The second set of texture coordinates (Godot's UV2).</summary>
    [Export]
    public bool TexCoord1 { get; set; }

    /// <summary>The vertex colour, as the bytes the GS takes: 0 to 255, alpha 0 to 0x80.</summary>
    [Export]
    public bool VertexColor { get; set; }

    public VuMeshAttributes Attributes =>
        VuMeshAttributes.Position
        | (Normal ? VuMeshAttributes.Normal : 0)
        | (TexCoord0 ? VuMeshAttributes.TexCoord0 : 0)
        | (TexCoord1 ? VuMeshAttributes.TexCoord1 : 0)
        | (VertexColor ? VuMeshAttributes.Color : 0);

    public VuMeshOptions ToOptions()
    {
        return new VuMeshOptions
        {
            Attributes = Attributes,
            PacketVertices = PacketVertices,
        };
    }

    /// <summary>Position is there to be seen, not set: read-only in the inspector and not saved.</summary>
    public override void _ValidateProperty(Godot.Collections.Dictionary property)
    {
        if (property["name"].AsStringName() == PropertyName.Position)
            property["usage"] = (long)(PropertyUsageFlags.Editor | PropertyUsageFlags.ReadOnly);
    }
}
