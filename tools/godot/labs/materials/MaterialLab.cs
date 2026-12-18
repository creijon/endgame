// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

using Godot;

namespace Endgame.Labs;

/// <summary>
/// The material lab ([t006]): EgMaterials at different settings, drawn by the preview shaders.
/// This node stands in for the game, which owns the light:
/// - the Sun child's direction: eg_to_light
/// - the Sun's colour times its energy: eg_light_color
/// - Ambient: eg_ambient_color
/// Turn the Sun in the editor to move the light. Outside the lab the three shader globals keep
/// the values in the project settings.
/// </summary>
[Tool]
public partial class MaterialLab : Node3D
{
    [Export(PropertyHint.ColorNoAlpha)]
    public Color Ambient { get; set; } = new(0.25f, 0.25f, 0.25f);

    public override void _Process(double delta)
    {
        if (GetNodeOrNull<DirectionalLight3D>("Sun") is not { } sun)
            return;
        RenderingServer.GlobalShaderParameterSet("eg_to_light", sun.GlobalBasis.Z);
        RenderingServer.GlobalShaderParameterSet("eg_light_color", sun.LightColor * sun.LightEnergy);
        RenderingServer.GlobalShaderParameterSet("eg_ambient_color", Ambient);
    }
}
