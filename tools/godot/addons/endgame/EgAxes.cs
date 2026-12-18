// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

using Godot;

namespace Endgame;

/// <summary>
/// The one place where Godot's coordinates become endgame's ([t107]). Godot has y up and looks
/// along -z. endgame has z up, as Blender has, so that the ground is the xy plane. Both are
/// right-handed, and one is the other turned a quarter turn about x:
///
///     endgame (x, y, z) = Godot (x, -z, y)
///
/// These are Blender's own axes, number for number: Blender writes its (x, y, z) to a Y-up file
/// (OBJ, glTF) as (x, z, -y), Godot reads the file as it is, and this undoes it. Seen from
/// Blender's Front view x is to the right, z is up and +y goes away from the viewer, so a
/// model's front faces -y: Godot's +z. It is a turn and not a mirror image, so a triangle's
/// winding is as it was. Every mesh and every scene the exporter writes goes through here, and
/// nothing on the PS2 knows of Godot's axes.
/// </summary>
public static class EgAxes
{
    /// <summary>A position or a direction.</summary>
    public static Vector3 ToEndgame(Vector3 v)
    {
        return new Vector3(v.X, -v.Z + 0.0f, v.Y); // + 0.0f: no -0
    }

    /// <summary>
    /// A node's transform: the same turning, scaling and moving, said of endgame's axes. With C
    /// the quarter turn it is C T C^-1, so transforms multiply together as they did, and a mesh
    /// that went through ToEndgame() is drawn by it where C takes the place Godot draws it.
    /// </summary>
    public static Transform3D ToEndgame(Transform3D t)
    {
        // Where endgame's three axes go. Its y is Godot's -z and its z is Godot's y.
        return new Transform3D(
            ToEndgame(t.Basis.Column0),
            ToEndgame(-t.Basis.Column2),
            ToEndgame(t.Basis.Column1),
            ToEndgame(t.Origin));
    }
}
