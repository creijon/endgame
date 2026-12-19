// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

using Endgame.Gs;
using Godot;

namespace Endgame;

/// <summary>
/// How one PNG in this project becomes a PS2 texture: the source file and the choices png2gs.py
/// takes as flags. Saved as a .tres beside the image (assets/textures/uvmapping.tres is one);
/// the export walks the assets folder for these and writes a .etx for each, named after the
/// resource file. Edit the values in the inspector; the build runs the same export headlessly.
/// Where the texture goes in GS memory is not among them: that is decided when it is loaded.
/// Width and Height are not png2gs.py's: the image is resampled to them before it is encoded.
/// </summary>
[Tool, GlobalClass]
public partial class EgTextureExport : Resource
{
    public enum TextureFormat
    {
        Ct32, // PSMCT32: 32-bit RGBA
        Ct24, // PSMCT24: 24-bit RGB, alpha from TEXA
        Ct16, // PSMCT16: 5 bits a channel and 1 alpha bit
        T8,   // PSMT8: 256-colour CLUT
        T4,   // PSMT4: 16-colour CLUT
    }

    public enum QuantizerChoice
    {
        Auto,      // exact when the colours fit the CLUT, median cut otherwise
        MedianCut,
        Popular,   // the most frequent colours kept exactly, the rest mapped to the nearest
    }

    // The choices of Width and Height: EgTextureOptions.Sizes, and the image's own size.
    private const string SizeChoices = "Source:0,8:8,16:16,32:32,64:64,128:128,256:256";

    [Export(PropertyHint.File, "*.png")]
    public string Source { get; set; } = "";

    /// <summary>Texels across to resample the image to; 0 (Source) keeps the image's.</summary>
    [Export(PropertyHint.Enum, SizeChoices)]
    public int Width { get; set; }

    /// <summary>Texels down to resample the image to; 0 (Source) keeps the image's.</summary>
    [Export(PropertyHint.Enum, SizeChoices)]
    public int Height { get; set; }

    [Export]
    public TextureFormat Format { get; set; } = TextureFormat.T4;

    /// <summary>CLUT entries to use for T8 and T4; 0 means the format's full CLUT.</summary>
    [Export(PropertyHint.Range, "0,256")]
    public int Colours { get; set; }

    [Export]
    public QuantizerChoice Quantizer { get; set; } = QuantizerChoice.Auto;

    /// <summary>Floyd-Steinberg dither while reducing colours.</summary>
    [Export]
    public bool Dither { get; set; }

    public EgTextureFormat GsFormat => Format switch
    {
        TextureFormat.Ct32 => EgTextureFormat.Ct32,
        TextureFormat.Ct24 => EgTextureFormat.Ct24,
        TextureFormat.Ct16 => EgTextureFormat.Ct16,
        TextureFormat.T8 => EgTextureFormat.T8,
        _ => EgTextureFormat.T4,
    };

    public EgTextureOptions ToOptions()
    {
        return new EgTextureOptions
        {
            Width = Width,
            Height = Height,
            Format = GsFormat,
            Colours = Colours > 0 ? Colours : null,
            Quantizer = Quantizer switch
            {
                QuantizerChoice.MedianCut => QuantizerKind.MedianCut,
                QuantizerChoice.Popular => QuantizerKind.Popular,
                _ => QuantizerKind.Auto,
            },
            Dither = Dither,
        };
    }
}
