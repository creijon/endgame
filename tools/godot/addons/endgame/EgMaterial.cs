// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

using Godot;

namespace Endgame;

/// <summary>
/// The shaders a material can name ([t006]). The two standard ones cover the rest with
/// parameters at zero (Material/shader_dts.gdshader and shader_vt.gdshader list which).
/// Shader00 to Shader0F are the slots for custom shaders.
/// </summary>
public enum EgShader
{
    ShaderDTS = 0, // (Diffuse * Texture) + Specular, back faces culled
    ShaderVT = 1,  // Vertex * Texture
    Shader00 = 16,
    Shader01,
    Shader02,
    Shader03,
    Shader04,
    Shader05,
    Shader06,
    Shader07,
    Shader08,
    Shader09,
    Shader0A,
    Shader0B,
    Shader0C,
    Shader0D,
    Shader0E,
    Shader0F,
}

/// <summary>
/// A drawable's material ([t006]): a shader and its parameters. It goes wherever Godot takes a
/// material, and the viewport draws it with a Godot shader that does what VU1 and the GS will:
/// - ShaderDTS: Material/shader_dts.gdshader
/// - ShaderVT: Material/shader_vt.gdshader
/// - a custom slot: as ShaderVT, until the slot has a preview of its own
/// The light is the project's shader globals eg_to_light, eg_light_color and eg_ambient_color.
/// A ShaderMaterial only so that Godot will draw it: its own shader property stays empty.
/// A scene's export writes the materials its drawables and instances use into the .esc ([t005]).
/// </summary>
[Tool, GlobalClass]
public partial class EgMaterial : ShaderMaterial
{
    private const string DtsPath = "res://addons/endgame/Material/shader_dts.gdshader";
    private const string VtPath = "res://addons/endgame/Material/shader_vt.gdshader";

    private EgShader _shader = EgShader.ShaderDTS;
    private Texture2D? _texture;
    private Color _diffuse = Colors.White;
    private int _specularPower;
    private float _fresnelFalloff;
    private readonly Vector4[] _custom = new Vector4[8];
    private Godot.Shader? _preview;

    public EgMaterial()
    {
        Apply();
    }

    [Export]
    public EgShader EgShader
    {
        get => _shader;
        set
        {
            _shader = value;
            Apply();
            NotifyPropertyListChanged(); // the parameters shown depend on the shader
        }
    }

    [Export]
    public Texture2D? Texture
    {
        get => _texture;
        set
        {
            _texture = value;
            Apply();
        }
    }

    /// <summary>What the export will call the texture: its file's name without the extension.</summary>
    [Export]
    public string TextureName
    {
        get => _texture == null ? "" : _texture.ResourcePath.GetFile().GetBaseName();
        set { }
    }

    [Export(PropertyHint.ColorNoAlpha)]
    public Color Diffuse
    {
        get => _diffuse;
        set
        {
            _diffuse = value;
            Apply();
        }
    }

    /// <summary>The highlight's exponent: 0 for no highlight.</summary>
    [Export(PropertyHint.Range, "0,255,1")]
    public int SpecularPower
    {
        get => _specularPower;
        set
        {
            _specularPower = value;
            Apply();
        }
    }

    /// <summary>The exponent of N.V in the highlight: 0 leaves the highlight as it is.</summary>
    [Export(PropertyHint.Range, "0,1,0.01")]
    public float FresnelFalloff
    {
        get => _fresnelFalloff;
        set
        {
            _fresnelFalloff = value;
            Apply();
        }
    }

    /// <summary>Eight raw values for a custom shader.</summary>
    [ExportGroup("Custom Parameters")]
    [Export]
    public Vector4 P0 { get => _custom[0]; set => SetCustom(0, value); }

    [Export]
    public Vector4 P1 { get => _custom[1]; set => SetCustom(1, value); }

    [Export]
    public Vector4 P2 { get => _custom[2]; set => SetCustom(2, value); }

    [Export]
    public Vector4 P3 { get => _custom[3]; set => SetCustom(3, value); }

    [Export]
    public Vector4 P4 { get => _custom[4]; set => SetCustom(4, value); }

    [Export]
    public Vector4 P5 { get => _custom[5]; set => SetCustom(5, value); }

    [Export]
    public Vector4 P6 { get => _custom[6]; set => SetCustom(6, value); }

    [Export]
    public Vector4 P7 { get => _custom[7]; set => SetCustom(7, value); }

    public bool IsCustom => _shader >= EgShader.Shader00;

    /// <summary>
    /// What the inspector shows:
    /// - ShaderMaterial's own shader, next pass and render priority: never, and not saved
    /// - TextureName: read-only and not saved
    /// - the lighting parameters: not for ShaderVT, which is unlit
    /// - P0 to P7: for the custom slots only
    /// A hidden parameter keeps its value.
    /// </summary>
    public override void _ValidateProperty(Godot.Collections.Dictionary property)
    {
        StringName name = property["name"].AsStringName();
        if (IsGodots(name))
            property["usage"] = (long)PropertyUsageFlags.None;
        else if (name == PropertyName.TextureName)
            property["usage"] = (long)(PropertyUsageFlags.Editor | PropertyUsageFlags.ReadOnly);
        else if ((IsLighting(name) && _shader == EgShader.ShaderVT) || (IsCustomParameter(name) && !IsCustom))
            property["usage"] = (long)PropertyUsageFlags.NoEditor;
    }

    private static bool IsGodots(StringName name)
    {
        return name == ShaderMaterial.PropertyName.Shader
            || name == Material.PropertyName.NextPass
            || name == Material.PropertyName.RenderPriority;
    }

    private static bool IsLighting(StringName name)
    {
        return name == PropertyName.Diffuse
            || name == PropertyName.SpecularPower
            || name == PropertyName.FresnelFalloff;
    }

    private static bool IsCustomParameter(StringName name)
    {
        return name == PropertyName.P0 || name == PropertyName.P1 || name == PropertyName.P2 || name == PropertyName.P3
            || name == PropertyName.P4 || name == PropertyName.P5 || name == PropertyName.P6 || name == PropertyName.P7;
    }

    private void SetCustom(
        int index,
        Vector4 value)
    {
        _custom[index] = value;
        EmitChanged();
    }

    /// <summary>
    /// Hands the preview shader and its uniforms to the renderer, past ShaderMaterial: given the
    /// shader, it would list every uniform as a property of its own and save it.
    /// </summary>
    private void Apply()
    {
        Rid material = GetRid();
        string path = _shader == EgShader.ShaderDTS ? DtsPath : VtPath;
        if (_preview == null || _preview.ResourcePath != path)
        {
            _preview = GD.Load<Godot.Shader>(path);
            RenderingServer.MaterialSetShader(material, _preview.GetRid());
        }

        RenderingServer.MaterialSetParam(material, "tex", _texture != null ? _texture.GetRid() : default(Variant));
        RenderingServer.MaterialSetParam(material, "textured", _texture != null);
        RenderingServer.MaterialSetParam(material, "diffuse", new Vector3(_diffuse.R, _diffuse.G, _diffuse.B));
        RenderingServer.MaterialSetParam(material, "specular_power", (float)_specularPower);
        RenderingServer.MaterialSetParam(material, "fresnel_falloff", _fresnelFalloff);
        EmitChanged();
    }
}
