// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

using System;
using System.Collections.Generic;
using System.Globalization;
using Godot;

namespace Endgame.Labs;

/// <summary>
/// The GS blend lab (tickets/t008_lightmaps.md): a base texture and a lightmap put together the
/// way the GS would, a layer at a time, to try blend states as one tries layer modes in a paint
/// program. Open labs/gs_blend/gs_blend_lab.tscn in the editor and run it (F6), or
///
///     godot --path tools/godot res://labs/gs_blend/gs_blend_lab.tscn
///
/// Each layer is one pass over the same surface: a texture as the PS2 would store it (the
/// preprocessing is a choice here), the texture function with a vertex colour, and the GS blend
/// against what the passes before it left in the frame buffer. gs_blend.gdshader does the
/// arithmetic in 8-bit integers; nothing is blended by the PC's graphics card. The picture can be
/// set against a true multiply of the two textures, and the error is measured.
///
/// For checking the arithmetic from a script:
///
///     ... gs_blend_lab.tscn -- --preset N [--base N] [--light N] [--fb 0|1|2] [--view N]
///                              [--nearest] [--dither] [--wrap] [--shot out.png] [--inputs DIR]
///
/// draws preset N; with --shot or --inputs it saves the 512 x 512 frame buffer or the two
/// textures and quits. It needs a display: Godot's headless mode draws nothing.
/// </summary>
public partial class GsBlendLab : Control
{
    private const int LayerCount = 4;
    private const int FrameSize = 512;
    private const int PanelWidth = 560;

    private static readonly string[] SourceNames = { "Base texture", "Light texture", "No texture (vertex colour)" };

    private static readonly string[] ColourNames =
    {
        "texel",
        "1 - texel (darkmap)",
        "luminance",
        "1 - luminance",
        "(1 - texel) x mean base colour",
        "(1 - texel) x base texel",
        "texel / 2",
        "white",
        "black",
    };

    private static readonly string[] AlphaNames =
    {
        "the file's alpha",
        "constant: scale",
        "sigma (patent) x scale",
        "max(R, G, B) x scale",
        "luminance x scale",
        "(1 - luminance) x scale",
        "red x scale",
        "green x scale",
        "blue x scale",
        "zero",
    };

    private static readonly string[] TfxNames = { "MODULATE", "DECAL", "HIGHLIGHT", "HIGHLIGHT2" };
    private static readonly string[] ColourTerm = { "Cs", "Cd", "0" };
    private static readonly string[] AlphaTerm = { "As", "Ad", "FIX" };
    private static readonly string[] FormatNames = { "PSMCT32 (8 bits of alpha)", "PSMCT24 (alpha reads 0x80)", "PSMCT16 (5:5:5 and 1 bit of alpha)" };

    private static readonly string[] ViewNames =
    {
        "Result",
        "True multiply (base x light)",
        "Difference x gain",
        "Signed: red too bright, blue too dark",
        "Frame buffer alpha",
        "Split: result | multiply",
    };

    private static readonly string[] BaseNames = { "Swatches", "Bricks", "uvmapping.png", "File..." };
    private static readonly string[] LightNames = { "White ramp", "Warm ramp", "Cool ramp", "Coloured spots", "Soft shadows", "File..." };

    /// <summary>One pass. The integers are the shader's, and the GS's where it has them.</summary>
    private sealed class Layer
    {
        public bool Enabled;
        public int Source;
        public int Colour;
        public int Alpha = 1;
        public int AlphaScale = 0x80;
        public int Tfx = 1;
        public Color Vertex = Color.Color8(0x80, 0x80, 0x80);
        public int VertexAlpha = 0x80;
        public bool Abe;
        public int A, B, C, D = 2;
        public int Fix = 0x80;
        public bool WriteR = true, WriteG = true, WriteB = true, WriteA = true;

        public Layer Copy() => (Layer)MemberwiseClone();
    }

    private sealed class Preset
    {
        public string Name = "";
        public string Note = "";
        public float ReferenceGain = 1.0f;
        public Layer[] Layers = Array.Empty<Layer>();
    }

    /// <summary>The controls of one layer, to show a preset in.</summary>
    private sealed class LayerUi
    {
        public CheckBox Enabled = null!;
        public OptionButton Source = null!, Colour = null!, Alpha = null!, Tfx = null!, A = null!, B = null!, C = null!, D = null!;
        public SpinBox AlphaScale = null!, VertexAlpha = null!, Fix = null!;
        public ColorPickerButton Vertex = null!;
        public CheckBox Abe = null!, WriteR = null!, WriteG = null!, WriteB = null!, WriteA = null!;
        public Label Equation = null!;
    }

    private readonly Layer[] _layers = new Layer[LayerCount];
    private readonly LayerUi[] _layerUi = new LayerUi[LayerCount];
    private readonly List<Preset> _presets = MakePresets();

    private ShaderMaterial _material = null!;
    private ShaderMaterial _errorMaterial = null!;
    private SubViewport _frame = null!;
    private SubViewport _errorFrame = null!;
    private TextureRect _baseThumb = null!;
    private TextureRect _lightThumb = null!;
    private Label _note = null!;
    private Label _error = null!;
    private OptionButton _presetChoice = null!;
    private SpinBox _referenceGain = null!;
    private FileDialog _fileDialog = null!;
    private bool _fileIsBase;

    private Texture2D _baseTexture = null!;
    private Texture2D _lightTexture = null!;
    private int _baseTile = 1, _lightTile = 1;
    private bool _baseNearest, _lightNearest;
    private int _format;
    private bool _colclamp = true, _dither;
    private Color _clear = Colors.Black;
    private int _clearAlpha;
    private int _view;
    private float _diffGain = 4.0f, _refGain = 1.0f, _split = 0.5f;
    private int _measureIn;
    private int _baseIndex, _lightIndex;

    public override void _Ready()
    {
        for (int i = 0; i < LayerCount; ++i)
            _layers[i] = new Layer();
        int preset = ReadCommandLine(out string? shot, out string? inputs);
        _baseTexture = MakeBase(_baseIndex);
        _lightTexture = MakeLight(_lightIndex);

        var shader = GD.Load<Shader>("res://labs/gs_blend/gs_blend.gdshader");
        _material = new ShaderMaterial { Shader = shader };
        _errorMaterial = new ShaderMaterial { Shader = shader };
        _frame = MakeFrame(_material);
        _errorFrame = MakeFrame(_errorMaterial);

        BuildUi();
        ApplyPreset(preset);
        if (shot != null || inputs != null)
            Capture(shot, inputs);
    }

    public override void _Process(double delta)
    {
        // The error is read back a few frames after the last change, when the picture is drawn.
        if (_measureIn > 0 && --_measureIn == 0)
            Measure();
    }

    // ---------------------------------------------------------------------------------------
    // The frame buffers: one shown, one that holds result - multiply for the measurement.

    private SubViewport MakeFrame(ShaderMaterial material)
    {
        var viewport = new SubViewport
        {
            Size = new Vector2I(FrameSize, FrameSize),
            Disable3D = true,
            RenderTargetUpdateMode = SubViewport.UpdateMode.Always,
        };
        var rect = new ColorRect { Material = material, Size = new Vector2(FrameSize, FrameSize) };
        viewport.AddChild(rect);
        AddChild(viewport);
        return viewport;
    }

    // ---------------------------------------------------------------------------------------
    // State to shader.

    private void Refresh()
    {
        foreach (ShaderMaterial material in new[] { _material, _errorMaterial })
        {
            material.SetShaderParameter("base_tex", _baseTexture);
            material.SetShaderParameter("light_tex", _lightTexture);
            material.SetShaderParameter("base_tile", new Vector2(_baseTile, _baseTile));
            material.SetShaderParameter("light_tile", new Vector2(_lightTile, _lightTile));
            material.SetShaderParameter("base_nearest", _baseNearest);
            material.SetShaderParameter("light_nearest", _lightNearest);
            material.SetShaderParameter("base_mean", MeanColour(_baseTexture));
            material.SetShaderParameter("fb_format", _format);
            material.SetShaderParameter("colclamp", _colclamp);
            material.SetShaderParameter("dthe", _dither);
            material.SetShaderParameter("clear_rgba", new Vector4I(_clear.R8, _clear.G8, _clear.B8, _clearAlpha));
            material.SetShaderParameter("ref_gain", _refGain);
            for (int i = 0; i < LayerCount; ++i)
            {
                Layer l = _layers[i];
                material.SetShaderParameter($"l{i}_src", new Vector4I(l.Enabled ? 1 : 0, l.Source, l.Colour, l.Alpha));
                material.SetShaderParameter($"l{i}_tfx", new Vector4I(l.Tfx, l.AlphaScale, l.Abe ? 1 : 0, l.Fix));
                material.SetShaderParameter($"l{i}_blend", new Vector4I(l.A, l.B, l.C, l.D));
                material.SetShaderParameter($"l{i}_mask", new Vector4I(l.WriteR ? 1 : 0, l.WriteG ? 1 : 0, l.WriteB ? 1 : 0, l.WriteA ? 1 : 0));
                material.SetShaderParameter($"l{i}_vtx", new Vector4I(l.Vertex.R8, l.Vertex.G8, l.Vertex.B8, l.VertexAlpha));
            }
        }
        _material.SetShaderParameter("view_mode", _view);
        _material.SetShaderParameter("diff_gain", _diffGain);
        _material.SetShaderParameter("split", _split);
        _errorMaterial.SetShaderParameter("view_mode", 2);
        _errorMaterial.SetShaderParameter("diff_gain", 1.0f);

        for (int i = 0; i < LayerCount; ++i)
            _layerUi[i].Equation.Text = Describe(_layers[i]);
        _baseThumb.Texture = _baseTexture;
        _lightThumb.Texture = _lightTexture;
        _error.Text = "Error against the multiply: measuring";
        _measureIn = 4;
    }

    /// <summary>The layer's blend as the GS's ALPHA register: A, B, C, D in bits 0 to 7, FIX from bit 32.</summary>
    private static string Describe(Layer l)
    {
        if (!l.Enabled)
            return "not drawn";
        if (!l.Abe)
            return "Cv = Cs";
        ulong alpha = (uint)(l.A | l.B << 2 | l.C << 4 | l.D << 6) | (ulong)(uint)l.Fix << 32;
        return $"ALPHA = 0x{alpha:X10}";
    }

    private readonly Dictionary<Texture2D, Vector3> _means = new();

    private Vector3 MeanColour(Texture2D texture)
    {
        if (_means.TryGetValue(texture, out Vector3 known))
            return known;
        Image image = texture.GetImage();
        if (image.IsCompressed())
            image.Decompress();
        image.Convert(Image.Format.Rgba8);
        byte[] data = image.GetData();
        double r = 0, g = 0, b = 0;
        for (int i = 0; i + 3 < data.Length; i += 4)
        {
            r += data[i];
            g += data[i + 1];
            b += data[i + 2];
        }
        double count = Math.Max(1, data.Length / 4) * 255.0;
        var mean = new Vector3((float)(r / count), (float)(g / count), (float)(b / count));
        _means[texture] = mean;
        return mean;
    }

    /// <summary>Mean and largest difference from the multiply, in 8-bit steps, by channel.</summary>
    private void Measure()
    {
        Image image = _errorFrame.GetTexture().GetImage();
        image.Convert(Image.Format.Rgba8);
        byte[] data = image.GetData();
        double r = 0, g = 0, b = 0;
        int most = 0;
        for (int i = 0; i + 3 < data.Length; i += 4)
        {
            r += data[i];
            g += data[i + 1];
            b += data[i + 2];
            most = Math.Max(most, Math.Max(data[i], Math.Max(data[i + 1], data[i + 2])));
        }
        double count = Math.Max(1, data.Length / 4);
        _error.Text = string.Create(
            CultureInfo.InvariantCulture,
            $"Error against the multiply, of 255: mean R {r / count:F1}  G {g / count:F1}  B {b / count:F1};  largest {most}");
    }

    // ---------------------------------------------------------------------------------------
    // The controls.

    private void BuildUi()
    {
        var split = new HSplitContainer();
        split.SetAnchorsPreset(LayoutPreset.FullRect);
        AddChild(split);

        // Left: the preset, the textures, the frame buffer, then the layers in the order drawn.
        var scroll = new ScrollContainer
        {
            CustomMinimumSize = new Vector2(PanelWidth, 0),
            HorizontalScrollMode = ScrollContainer.ScrollMode.Disabled,
        };
        split.AddChild(scroll);
        var panel = new VBoxContainer { SizeFlagsHorizontal = SizeFlags.ExpandFill };
        scroll.AddChild(panel);

        var presetNames = new string[_presets.Count];
        for (int i = 0; i < _presets.Count; ++i)
            presetNames[i] = $"{i}: {_presets[i].Name}";
        HBoxContainer row = Row(panel);
        Text(row, "Preset").AddThemeColorOverride("font_color", HeadingColour);
        _presetChoice = Choice(row, presetNames, 0, ApplyPreset, true);
        _note = new Label { AutowrapMode = TextServer.AutowrapMode.WordSmart, CustomMinimumSize = new Vector2(PanelWidth - 30, 0) };
        panel.AddChild(_note);

        panel.AddChild(new HSeparator());
        row = Row(panel);
        Text(row, "Base");
        Choice(row, BaseNames, _baseIndex, i => ChooseTexture(true, i), true);
        Text(row, "repeats");
        Number(row, 1, 16, _baseTile, v => { _baseTile = v; Refresh(); });
        Toggle(row, "point sampled", _baseNearest, v => { _baseNearest = v; Refresh(); });

        row = Row(panel);
        Text(row, "Light");
        Choice(row, LightNames, _lightIndex, i => ChooseTexture(false, i), true);
        Text(row, "repeats");
        Number(row, 1, 16, _lightTile, v => { _lightTile = v; Refresh(); });
        Toggle(row, "point sampled", _lightNearest, v => { _lightNearest = v; Refresh(); });

        row = Row(panel);
        Text(row, "Frame buffer");
        Choice(row, FormatNames, _format, i => { _format = i; Refresh(); }, true);

        row = Row(panel);
        Toggle(row, "COLCLAMP", _colclamp, v => { _colclamp = v; Refresh(); }).TooltipText = "On, a colour is clamped to 0..255; off, it wraps.";
        Toggle(row, "Dither", _dither, v => { _dither = v; Refresh(); }).TooltipText = "DTHE with a DIMX matrix in common use. PSMCT16 only.";
        Text(row, "   clear to");
        Swatch(row, _clear, c => { _clear = c; Refresh(); });
        Text(row, "alpha");
        Number(row, 0, 255, _clearAlpha, v => { _clearAlpha = v; Refresh(); });

        for (int i = 0; i < LayerCount; ++i)
            BuildLayer(panel, i);

        // Right: the picture, what it shows, the measurement and the two textures.
        var right = new VBoxContainer { SizeFlagsHorizontal = SizeFlags.ExpandFill };
        split.AddChild(right);
        var picture = new TextureRect
        {
            Texture = _frame.GetTexture(),
            ExpandMode = TextureRect.ExpandModeEnum.IgnoreSize,
            StretchMode = TextureRect.StretchModeEnum.KeepAspectCentered,
            TextureFilter = TextureFilterEnum.Nearest,
            SizeFlagsVertical = SizeFlags.ExpandFill,
            MouseFilter = MouseFilterEnum.Stop,
        };
        picture.GuiInput += OnPictureInput;
        right.AddChild(picture);

        row = Row(right);
        Text(row, "Show");
        Choice(row, ViewNames, _view, i => { _view = i; Refresh(); }, true);
        Text(row, "reference x");
        _referenceGain = Decimal(row, 0.25, 4, 0.05, _refGain, v => { _refGain = v; Refresh(); });
        _referenceGain.TooltipText = "The reference is base x light x this: 2 for a lightmap that holds 0 to 2.";

        row = Row(right);
        Text(row, "Difference x");
        Slider(row, 1, 32, _diffGain, v => { _diffGain = v; Refresh(); });
        Text(row, "split at");
        Slider(row, 0, 1, _split, v => { _split = v; Refresh(); });

        _error = new Label { HorizontalAlignment = HorizontalAlignment.Center };
        right.AddChild(_error);
        right.AddChild(new Label
        {
            Text = "Hold the mouse button on the picture to see the true multiply.",
            HorizontalAlignment = HorizontalAlignment.Center,
            Modulate = new Color(1, 1, 1, 0.6f),
        });
        var thumbs = new HBoxContainer { Alignment = BoxContainer.AlignmentMode.Center };
        right.AddChild(thumbs);
        _baseThumb = Thumb(thumbs, "Base");
        _lightThumb = Thumb(thumbs, "Light");

        _fileDialog = new FileDialog
        {
            FileMode = FileDialog.FileModeEnum.OpenFile,
            Access = FileDialog.AccessEnum.Filesystem,
            Filters = new[] { "*.png, *.jpg, *.jpeg, *.webp, *.bmp, *.tga ; Images" },
        };
        _fileDialog.FileSelected += LoadTexture;
        AddChild(_fileDialog);
    }

    /// <summary>While the mouse button is held on the picture it shows the multiply, to blink between the two.</summary>
    private void OnPictureInput(InputEvent input)
    {
        if (input is InputEventMouseButton { ButtonIndex: MouseButton.Left } button)
            _material.SetShaderParameter("view_mode", button.Pressed ? 1 : _view);
    }

    /// <summary>
    /// A layer's controls in six rows, the blend as the equation it is: ( A - B ) x C + D.
    /// </summary>
    private void BuildLayer(Container panel, int index)
    {
        Layer l = _layers[index];
        var ui = new LayerUi();
        _layerUi[index] = ui;
        panel.AddChild(new HSeparator());

        HBoxContainer row = Row(panel);
        ui.Enabled = Toggle(row, $"Layer {index + 1}", l.Enabled, v => { l.Enabled = v; Refresh(); });
        foreach (string name in new[] { "font_color", "font_pressed_color", "font_hover_color", "font_hover_pressed_color" })
            ui.Enabled.AddThemeColorOverride(name, HeadingColour);
        ui.Source = Choice(row, SourceNames, l.Source, i => { l.Source = i; Refresh(); }, true);

        row = Row(panel);
        Text(row, "Stored colour");
        ui.Colour = Choice(row, ColourNames, l.Colour, i => { l.Colour = i; Refresh(); }, true);

        row = Row(panel);
        Text(row, "Stored alpha");
        ui.Alpha = Choice(row, AlphaNames, l.Alpha, i => { l.Alpha = i; Refresh(); }, true);
        Text(row, "scale");
        ui.AlphaScale = Number(row, 0, 255, l.AlphaScale, v => { l.AlphaScale = v; Refresh(); });
        ui.AlphaScale.TooltipText = "128 (0x80) is 1.0, 255 nearly 2.0";

        row = Row(panel);
        Text(row, "Function");
        ui.Tfx = Choice(row, TfxNames, l.Tfx, i => { l.Tfx = i; Refresh(); }, true);
        Text(row, "vertex");
        ui.Vertex = Swatch(row, l.Vertex, c => { l.Vertex = c; Refresh(); });
        ui.Vertex.TooltipText = "The vertex colour. Grey 128 is 1.0: MODULATE gives texel x vertex >> 7.";
        Text(row, "alpha");
        ui.VertexAlpha = Number(row, 0, 255, l.VertexAlpha, v => { l.VertexAlpha = v; Refresh(); });

        row = Row(panel);
        ui.Abe = Toggle(row, "Blend   (", l.Abe, v => { l.Abe = v; Refresh(); });
        ui.Abe.TooltipText = "ABE. Off, the layer overwrites: Cv = Cs.";
        ui.A = Choice(row, ColourTerm, l.A, i => { l.A = i; Refresh(); });
        Text(row, "-");
        ui.B = Choice(row, ColourTerm, l.B, i => { l.B = i; Refresh(); });
        Text(row, ") x");
        ui.C = Choice(row, AlphaTerm, l.C, i => { l.C = i; Refresh(); });
        Text(row, "+");
        ui.D = Choice(row, ColourTerm, l.D, i => { l.D = i; Refresh(); });
        Text(row, "  FIX");
        ui.Fix = Number(row, 0, 255, l.Fix, v => { l.Fix = v; Refresh(); });
        ui.Fix.TooltipText = "128 (0x80) is 1.0";

        row = Row(panel);
        Text(row, "Writes");
        ui.WriteR = Toggle(row, "R", l.WriteR, v => { l.WriteR = v; Refresh(); });
        ui.WriteG = Toggle(row, "G", l.WriteG, v => { l.WriteG = v; Refresh(); });
        ui.WriteB = Toggle(row, "B", l.WriteB, v => { l.WriteB = v; Refresh(); });
        ui.WriteA = Toggle(row, "A", l.WriteA, v => { l.WriteA = v; Refresh(); });
        ui.WriteA.TooltipText = "What FBMSK leaves writable. The alpha written is As.";
        ui.Equation = Text(row, "");
        ui.Equation.SizeFlagsHorizontal = SizeFlags.ExpandFill;
        ui.Equation.HorizontalAlignment = HorizontalAlignment.Right;
        ui.Equation.AddThemeColorOverride("font_color", new Color(1.0f, 0.85f, 0.4f));
    }

    /// <summary>The layers of a preset into the state and the controls.</summary>
    private void ApplyPreset(int index)
    {
        Preset preset = _presets[Math.Clamp(index, 0, _presets.Count - 1)];
        _presetChoice.Selected = Math.Clamp(index, 0, _presets.Count - 1);
        _note.Text = preset.Note;
        _refGain = preset.ReferenceGain;
        _referenceGain.SetValueNoSignal(_refGain);
        for (int i = 0; i < LayerCount; ++i)
        {
            Layer from = i < preset.Layers.Length ? preset.Layers[i] : new Layer();
            Layer l = _layers[i];
            l.Enabled = from.Enabled;
            l.Source = from.Source;
            l.Colour = from.Colour;
            l.Alpha = from.Alpha;
            l.AlphaScale = from.AlphaScale;
            l.Tfx = from.Tfx;
            l.Vertex = from.Vertex;
            l.VertexAlpha = from.VertexAlpha;
            l.Abe = from.Abe;
            l.A = from.A;
            l.B = from.B;
            l.C = from.C;
            l.D = from.D;
            l.Fix = from.Fix;
            l.WriteR = from.WriteR;
            l.WriteG = from.WriteG;
            l.WriteB = from.WriteB;
            l.WriteA = from.WriteA;

            LayerUi ui = _layerUi[i];
            ui.Enabled.SetPressedNoSignal(l.Enabled);
            ui.Source.Selected = l.Source;
            ui.Colour.Selected = l.Colour;
            ui.Alpha.Selected = l.Alpha;
            ui.AlphaScale.SetValueNoSignal(l.AlphaScale);
            ui.Tfx.Selected = l.Tfx;
            ui.Vertex.Color = l.Vertex;
            ui.VertexAlpha.SetValueNoSignal(l.VertexAlpha);
            ui.Abe.SetPressedNoSignal(l.Abe);
            ui.A.Selected = l.A;
            ui.B.Selected = l.B;
            ui.C.Selected = l.C;
            ui.D.Selected = l.D;
            ui.Fix.SetValueNoSignal(l.Fix);
            ui.WriteR.SetPressedNoSignal(l.WriteR);
            ui.WriteG.SetPressedNoSignal(l.WriteG);
            ui.WriteB.SetPressedNoSignal(l.WriteB);
            ui.WriteA.SetPressedNoSignal(l.WriteA);
        }
        Refresh();
    }

    private void ChooseTexture(bool isBase, int index)
    {
        string[] names = isBase ? BaseNames : LightNames;
        if (index == names.Length - 1)
        {
            _fileIsBase = isBase;
            _fileDialog.PopupCenteredRatio(0.7f);
            return;
        }
        if (isBase)
            _baseTexture = MakeBase(index);
        else
            _lightTexture = MakeLight(index);
        Refresh();
    }

    private void LoadTexture(string path)
    {
        Image image = Image.LoadFromFile(path);
        if (image == null || image.IsEmpty())
        {
            GD.PrintErr($"gs blend lab: {path} is not an image Godot can load");
            return;
        }
        ImageTexture texture = ImageTexture.CreateFromImage(image);
        if (_fileIsBase)
            _baseTexture = texture;
        else
            _lightTexture = texture;
        Refresh();
    }

    // Small builders: each adds one control to a row.

    private static readonly Color HeadingColour = new(0.6f, 0.8f, 1.0f);

    private static HBoxContainer Row(Container panel)
    {
        var row = new HBoxContainer();
        panel.AddChild(row);
        return row;
    }

    private static Label Text(Container parent, string text)
    {
        var label = new Label { Text = text };
        parent.AddChild(label);
        return label;
    }

    private static OptionButton Choice(Container parent, string[] items, int selected, Action<int> changed, bool expand = false)
    {
        var option = new OptionButton();
        if (expand)
            option.SizeFlagsHorizontal = SizeFlags.ExpandFill;
        foreach (string item in items)
            option.AddItem(item);
        option.Selected = selected;
        option.ItemSelected += index => changed((int)index);
        parent.AddChild(option);
        return option;
    }

    private static SpinBox Number(Container parent, int low, int high, int value, Action<int> changed)
    {
        var spin = new SpinBox { MinValue = low, MaxValue = high, Step = 1, Value = value };
        spin.ValueChanged += v => changed((int)v);
        parent.AddChild(spin);
        return spin;
    }

    private static SpinBox Decimal(Container parent, double low, double high, double step, double value, Action<float> changed)
    {
        var spin = new SpinBox { MinValue = low, MaxValue = high, Step = step, Value = value };
        spin.ValueChanged += v => changed((float)v);
        parent.AddChild(spin);
        return spin;
    }

    private static void Slider(Container parent, double low, double high, double value, Action<float> changed)
    {
        var slider = new HSlider
        {
            MinValue = low,
            MaxValue = high,
            Step = (high - low) / 200.0,
            Value = value,
            SizeFlagsHorizontal = SizeFlags.ExpandFill,
            SizeFlagsVertical = SizeFlags.ShrinkCenter,
            CustomMinimumSize = new Vector2(80, 0),
        };
        slider.ValueChanged += v => changed((float)v);
        parent.AddChild(slider);
    }

    private static CheckBox Toggle(Container parent, string text, bool value, Action<bool> changed)
    {
        var check = new CheckBox { Text = text, ButtonPressed = value };
        check.Toggled += on => changed(on);
        parent.AddChild(check);
        return check;
    }

    private static ColorPickerButton Swatch(Container parent, Color value, Action<Color> changed)
    {
        var button = new ColorPickerButton { Color = value, EditAlpha = false, CustomMinimumSize = new Vector2(60, 24) };
        button.ColorChanged += c => changed(c);
        parent.AddChild(button);
        return button;
    }

    private static TextureRect Thumb(Container row, string caption)
    {
        var box = new VBoxContainer();
        row.AddChild(box);
        var rect = new TextureRect
        {
            CustomMinimumSize = new Vector2(128, 128),
            ExpandMode = TextureRect.ExpandModeEnum.IgnoreSize,
            StretchMode = TextureRect.StretchModeEnum.KeepAspectCentered,
            TextureFilter = TextureFilterEnum.Nearest,
        };
        box.AddChild(rect);
        box.AddChild(new Label { Text = caption, HorizontalAlignment = HorizontalAlignment.Center });
        return rect;
    }

    // ---------------------------------------------------------------------------------------
    // The textures the lab makes for itself.

    /// <summary>
    /// 0: bands of flat colour, top to bottom: greys, primaries, secondaries, the patent's three
    /// worked colours, and some surface colours. With a ramp for the light, each band shows one
    /// colour from unlit on the left to fully lit on the right. 1: a brick wall. 2: the project's
    /// uvmapping.png.
    /// </summary>
    private static Texture2D MakeBase(int which)
    {
        if (which == 2)
            return GD.Load<Texture2D>("res://assets/textures/uvmapping.png");

        const int size = 256;
        Image image = Image.CreateEmpty(size, size, false, Image.Format.Rgba8);
        if (which == 0)
        {
            Color[] bands =
            {
                new(1.0f, 1.0f, 1.0f), new(0.75f, 0.75f, 0.75f), new(0.5f, 0.5f, 0.5f), new(0.25f, 0.25f, 0.25f),
                new(1.0f, 0.0f, 0.0f), new(0.0f, 1.0f, 0.0f), new(0.0f, 0.0f, 1.0f), new(1.0f, 1.0f, 0.0f),
                new(0.8f, 0.2f, 0.2f), new(0.2f, 0.8f, 0.2f), new(0.2f, 0.2f, 0.8f), new(0.0f, 0.6f, 0.6f),
                new(0.62f, 0.33f, 0.24f), new(0.55f, 0.5f, 0.4f), new(0.3f, 0.42f, 0.22f), new(0.35f, 0.38f, 0.48f),
            };
            for (int y = 0; y < size; ++y)
                for (int x = 0; x < size; ++x)
                    image.SetPixel(x, y, bands[y * bands.Length / size]);
        }
        else
        {
            // Bricks 64 x 32 with 3 pixels of mortar, every other course half a brick along.
            var mortar = new Color(0.62f, 0.6f, 0.56f);
            for (int y = 0; y < size; ++y)
            {
                int course = y / 32;
                for (int x = 0; x < size; ++x)
                {
                    int along = (x + (course & 1) * 32) % size;
                    int brick = along / 64;
                    bool joint = y % 32 < 3 || along % 64 < 3;
                    float grain = (Hash(x, y) - 0.5f) * 0.08f;
                    float tone = 0.8f + 0.35f * Hash(brick * 7 + 3, course * 13 + 5);
                    Color colour = joint ? mortar : new Color(0.56f * tone, 0.24f * tone, 0.17f * tone);
                    image.SetPixel(x, y, new Color(colour.R + grain, colour.G + grain, colour.B + grain));
                }
            }
        }
        return ImageTexture.CreateFromImage(image);
    }

    /// <summary>
    /// 0 to 2: a ramp from unlit on the left to fully lit on the right, white, warm and cool.
    /// 3: three coloured lights over a dim ambient. 4: white light with soft shadows across it.
    /// 64 texels square, as a lightmap is coarse beside the texture it lights.
    /// </summary>
    private static Texture2D MakeLight(int which)
    {
        const int size = 64;
        Image image = Image.CreateEmpty(size, size, false, Image.Format.Rgba8);
        Color[] tints = { new(1.0f, 1.0f, 1.0f), new(1.0f, 0.7f, 0.4f), new(0.4f, 0.6f, 1.0f) };
        for (int y = 0; y < size; ++y)
        {
            for (int x = 0; x < size; ++x)
            {
                float u = (x + 0.5f) / size, v = (y + 0.5f) / size;
                Color colour;
                if (which <= 2)
                {
                    float level = x / (size - 1.0f);
                    colour = new Color(tints[which].R * level, tints[which].G * level, tints[which].B * level);
                }
                else if (which == 3)
                {
                    float warm = Glow(u, v, 0.28f, 0.3f, 0.22f), cool = Glow(u, v, 0.72f, 0.4f, 0.2f), white = Glow(u, v, 0.5f, 0.8f, 0.16f);
                    colour = new Color(
                        0.12f + warm * 1.0f + cool * 0.3f + white * 0.9f,
                        0.12f + warm * 0.65f + cool * 0.55f + white * 0.9f,
                        0.16f + warm * 0.3f + cool * 1.0f + white * 0.9f);
                }
                else
                {
                    // Bars of shadow with soft edges, leaning, over a light that falls off downwards.
                    float bars = 0.5f + 0.5f * Mathf.Sin((u + v * 0.35f) * Mathf.Tau * 3.0f);
                    float lit = Mathf.SmoothStep(0.25f, 0.6f, bars);
                    float level = (0.2f + 0.8f * lit) * (1.0f - 0.35f * v);
                    colour = new Color(level, level, level);
                }
                image.SetPixel(x, y, new Color(Mathf.Clamp(colour.R, 0, 1), Mathf.Clamp(colour.G, 0, 1), Mathf.Clamp(colour.B, 0, 1)));
            }
        }
        return ImageTexture.CreateFromImage(image);
    }

    private static float Glow(float u, float v, float cu, float cv, float radius)
    {
        float d2 = (u - cu) * (u - cu) + (v - cv) * (v - cv);
        return Mathf.Exp(-d2 / (radius * radius));
    }

    private static float Hash(int x, int y)
    {
        uint h = (uint)(x * 374761393 + y * 668265263);
        h = (h ^ (h >> 13)) * 1274126177u;
        return ((h ^ (h >> 16)) & 0xFFFF) / 65535.0f;
    }

    // ---------------------------------------------------------------------------------------
    // The presets. Where a method is somebody's, the note says whose; the rest are for trying.

    private static Layer Opaque(int source, int colour = 0, int alpha = 1, int alphaScale = 0x80) => new()
    {
        Enabled = true,
        Source = source,
        Colour = colour,
        Alpha = alpha,
        AlphaScale = alphaScale,
    };

    private static Layer Blend(int source, int colour, int alpha, int a, int b, int c, int d, int fix = 0x80, int alphaScale = 0x80, bool writeAlpha = false) => new()
    {
        Enabled = true,
        Source = source,
        Colour = colour,
        Alpha = alpha,
        AlphaScale = alphaScale,
        Abe = true,
        A = a,
        B = b,
        C = c,
        D = d,
        Fix = fix,
        WriteA = writeAlpha,
    };

    private static List<Preset> MakePresets()
    {
        const int Base = 0, Light = 1;
        const int Cs = 0, Cd = 1, Zero = 2;
        const int As = 0, Ad = 1, Fix = 2;

        Layer tinted = Opaque(Base);
        tinted.Tfx = 0;
        tinted.Vertex = Color.Color8(0x80, 0x68, 0x48);

        var red = Blend(Light, 0, 6, Cd, Zero, As, Zero);
        red.WriteG = red.WriteB = false;
        var green = Blend(Light, 0, 7, Cd, Zero, As, Zero);
        green.WriteR = green.WriteB = false;
        var blue = Blend(Light, 0, 8, Cd, Zero, As, Zero);
        blue.WriteR = blue.WriteG = false;

        return new List<Preset>
        {
            new()
            {
                Name = "Base texture only",
                Note = "One pass, unlit. The error shown is how far unlit is from lit.",
                Layers = new[] { Opaque(Base) },
            },
            new()
            {
                Name = "Vertex colour only",
                Note = "One pass: MODULATE by a vertex colour, the GS's one true colour multiply. Lighting baked to vertices looks like this within a triangle.",
                Layers = new[] { tinted },
            },
            new()
            {
                Name = "Plain darkmap: Cd - Cs",
                Note = "Base, then the lightmap inverted and subtracted. Too dark by (1 - base) x (1 - light): exact only on white.",
                Layers = new[] { Opaque(Base), Blend(Light, 1, 1, Cd, Cs, Fix, Zero) },
            },
            new()
            {
                Name = "Sigma darkmap: Cd - Cs x Ad",
                Note = "Criterion's patent US 7,230,619 and RenderWare's PS2 lightmaps. The base texture's alpha holds sigma, which the first pass leaves in the frame buffer; the darkmap is scaled by it. Needs 8 bits of frame buffer alpha: try PSMCT16.",
                Layers = new[] { Opaque(Base, 0, 2), Blend(Light, 1, 9, Zero, Cs, Ad, Cd) },
            },
            new()
            {
                Name = "Max darkmap: Cd - Cs x Ad, alpha max(R, G, B)",
                Note = "RenderWare's other weight: the largest channel in the base texture's alpha.",
                Layers = new[] { Opaque(Base, 0, 3), Blend(Light, 1, 9, Zero, Cs, Ad, Cd) },
            },
            new()
            {
                Name = "Tinted darkmap: Cd - (1 - light) x mean base colour",
                Note = "No source: the darkmap baked for the texture it will lie on, multiplied by that texture's average colour. Any frame buffer format. Off by (base - mean) x (1 - light).",
                Layers = new[] { Opaque(Base), Blend(Light, 4, 1, Cd, Cs, Fix, Zero) },
            },
            new()
            {
                Name = "Premultiplied darkmap: Cd - (1 - light) x base",
                Note = "No source: exact, but the darkmap then has to be as fine as the base texture and unique to where it lies.",
                Layers = new[] { Opaque(Base), Blend(Light, 5, 1, Cd, Cs, Fix, Zero) },
            },
            new()
            {
                Name = "Monochrome lightmap in source alpha: Cd x As",
                Note = "The lightmap's brightness as its alpha (8-bit, through a CLUT), multiplying what is in the frame buffer. Exact for white light, any frame buffer format; coloured light loses its colour. The two homebrew Quake ports do this.",
                Layers = new[] { Opaque(Base), Blend(Light, 0, 4, Cd, Zero, As, Zero) },
            },
            new()
            {
                Name = "Monochrome lightmap and vertex colour: (base x Cf) x As",
                Note = "As above with the light's colour carried by the vertices of the base pass. Here one colour for the whole surface.",
                Layers = new[] { tinted, Blend(Light, 0, 4, Cd, Zero, As, Zero) },
            },
            new()
            {
                Name = "Monochrome light in frame alpha: Cs x Ad",
                Note = "The light's brightness is written to the frame buffer's alpha first, and the base texture is drawn scaled by it. Needs 8 bits of frame buffer alpha.",
                Layers = new[] { Opaque(Light, 8, 4), Blend(Base, 0, 1, Cs, Zero, Ad, Zero) },
            },
            new()
            {
                Name = "Reversed sigma darkmap: Cs - Cd x As",
                Note = "No source: the darkmap goes down first, then the base texture with sigma in its own alpha. No frame buffer alpha needed, so try PSMCT16, where the darkmap is held at 5 bits.",
                Layers = new[] { Opaque(Light, 1), Blend(Base, 0, 2, Zero, Cd, As, Cs) },
            },
            new()
            {
                Name = "Colour multiply in four passes: Cd x As a channel at a time",
                Note = "Exact for coloured light: the base, then the lightmap three times with its red, green and blue as alpha, each pass writing one channel (FBMSK). Probably the four-pass method RenderWare's documents call typical.",
                Layers = new[] { Opaque(Base), red, green, blue },
            },
            new()
            {
                Name = "Additive light: Cd + Cs x FIX",
                Note = "Light added, not multiplied: what a glow or a light buffer does. Not a lightmap method by itself.",
                Layers = new[] { Opaque(Base), Blend(Light, 0, 1, Cs, Zero, Fix, Cd) },
            },
            new()
            {
                Name = "Overbright monochrome lightmap: Cd x As, As up to 2.0",
                Note = "The lightmap holds 0 to 2 in its alpha (scale 255), so it can brighten as well as darken. Compared with base x light x 2.",
                ReferenceGain = 2.0f,
                Layers = new[] { Opaque(Base), Blend(Light, 0, 4, Cd, Zero, As, Zero, alphaScale: 255) },
            },
        };
    }

    // ---------------------------------------------------------------------------------------
    // For scripts: draw a preset, save the frame buffer and the textures, and quit.

    /// <summary>The options after "--" into the state; returns the preset to start with.</summary>
    private int ReadCommandLine(out string? shot, out string? inputs)
    {
        int preset = 3;
        shot = null;
        inputs = null;
        string[] args = OS.GetCmdlineUserArgs();
        for (int i = 0; i < args.Length; ++i)
        {
            string next = i + 1 < args.Length ? args[i + 1] : "";
            int Value()
            {
                ++i;
                return int.TryParse(next, NumberStyles.Integer, CultureInfo.InvariantCulture, out int value) ? value : 0;
            }
            switch (args[i])
            {
                case "--preset":
                    preset = Value();
                    break;
                case "--base":
                    _baseIndex = Math.Clamp(Value(), 0, BaseNames.Length - 2);
                    break;
                case "--light":
                    _lightIndex = Math.Clamp(Value(), 0, LightNames.Length - 2);
                    break;
                case "--fb":
                    _format = Math.Clamp(Value(), 0, FormatNames.Length - 1);
                    break;
                case "--view":
                    _view = Math.Clamp(Value(), 0, ViewNames.Length - 1);
                    break;
                case "--nearest":
                    _baseNearest = _lightNearest = true;
                    break;
                case "--dither":
                    _dither = true;
                    break;
                case "--wrap":
                    _colclamp = false;
                    break;
                case "--shot":
                    shot = next;
                    ++i;
                    break;
                case "--inputs":
                    inputs = next;
                    ++i;
                    break;
                default:
                    GD.PrintErr($"gs blend lab: unknown option {args[i]}");
                    break;
            }
        }
        return preset;
    }

    private async void Capture(string? shot, string? inputs)
    {
        for (int frame = 0; frame < 4; ++frame)
            await ToSignal(RenderingServer.Singleton, RenderingServer.SignalName.FramePostDraw);
        if (shot != null)
            _frame.GetTexture().GetImage().SavePng(shot);
        if (inputs != null)
        {
            _baseTexture.GetImage().SavePng(inputs.PathJoin("base.png"));
            _lightTexture.GetImage().SavePng(inputs.PathJoin("light.png"));
        }
        GetTree().Quit();
    }
}
