// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

using System;

namespace Endgame.Gs;

/// <summary>
/// A GS texture storage mode: its PSM code, bits per texel, page geometry (GS p.162-169), the
/// width multiple that host-to-local transfers need (GS p.76) and the CLUT size of the indexed
/// modes. The same table as FORMATS in tools/png2gs.py, which is the reference for this exporter.
/// </summary>
public sealed record EgTextureFormat(
    string Name,
    string Key,
    byte Psm,
    int Bits,
    int PageWidth,
    int PageHeight,
    int WidthMultiple,
    int Colours)
{
    public static readonly EgTextureFormat Ct32 = new("PSMCT32", "ct32", 0x00, 32, 64, 32, 2, 0);
    public static readonly EgTextureFormat Ct24 = new("PSMCT24", "ct24", 0x01, 24, 64, 32, 8, 0);
    public static readonly EgTextureFormat Ct16 = new("PSMCT16", "ct16", 0x02, 16, 64, 64, 4, 0);
    public static readonly EgTextureFormat T8 = new("PSMT8", "t8", 0x13, 8, 128, 64, 8, 256);
    public static readonly EgTextureFormat T4 = new("PSMT4", "t4", 0x14, 4, 128, 128, 8, 16);

    public static readonly EgTextureFormat[] All = { Ct32, Ct24, Ct16, T8, T4 };

    /// <summary>True for the modes that store CLUT indices rather than colours.</summary>
    public bool Indexed => Colours > 0;

    /// <summary>The format named by a png2gs-style key such as "t4", or null.</summary>
    public static EgTextureFormat? FromKey(string key) => Array.Find(All, f => f.Key == key);

    public static EgTextureFormat? FromPsm(int psm) => Array.Find(All, f => f.Psm == psm);
}
