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
/// </summary>
[Tool, GlobalClass]
public partial class GsTextureExport : Resource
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

    [Export(PropertyHint.File, "*.png")]
    public string Source { get; set; } = "";

    [Export]
    public TextureFormat Format { get; set; } = TextureFormat.T4;

    /// <summary>First GS page of the texture (8 KB each, 0..511).</summary>
    [Export(PropertyHint.Range, "0,511")]
    public int Page { get; set; }

    /// <summary>GS page of the CLUT for T8 and T4; -1 puts it on the page after the texture.</summary>
    [Export(PropertyHint.Range, "-1,511")]
    public int ClutPage { get; set; } = -1;

    /// <summary>CLUT entries to use for T8 and T4; 0 means the format's full CLUT.</summary>
    [Export(PropertyHint.Range, "0,256")]
    public int Colours { get; set; }

    [Export]
    public QuantizerChoice Quantizer { get; set; } = QuantizerChoice.Auto;

    /// <summary>Floyd-Steinberg dither while reducing colours.</summary>
    [Export]
    public bool Dither { get; set; }

    public GsTextureFormat GsFormat => Format switch
    {
        TextureFormat.Ct32 => GsTextureFormat.Ct32,
        TextureFormat.Ct24 => GsTextureFormat.Ct24,
        TextureFormat.Ct16 => GsTextureFormat.Ct16,
        TextureFormat.T8 => GsTextureFormat.T8,
        _ => GsTextureFormat.T4,
    };

    public GsTextureOptions ToOptions()
    {
        return new GsTextureOptions
        {
            Format = GsFormat,
            Page = Page,
            ClutPage = ClutPage >= 0 ? ClutPage : null,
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
