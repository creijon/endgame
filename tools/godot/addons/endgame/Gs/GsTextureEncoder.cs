// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

using System;
using System.Collections.Generic;
using System.IO;

namespace Endgame.Gs;

/// <summary>What to make of an image: the same choices as png2gs.py's encode flags.</summary>
public sealed class GsTextureOptions
{
    public GsTextureFormat Format { get; init; } = GsTextureFormat.T4;

    /// <summary>First GS page of the texture (8 KB each, 0..511).</summary>
    public int Page { get; init; }

    /// <summary>GS page of the CLUT; null puts it on the page after the texture.</summary>
    public int? ClutPage { get; init; }

    /// <summary>CLUT entries to use; null means the format's full CLUT.</summary>
    public int? Colours { get; init; }

    public QuantizerKind Quantizer { get; init; } = QuantizerKind.Auto;

    public bool Dither { get; init; }
}

/// <summary>What was made: the numbers png2gs.py prints after an encode.</summary>
public sealed class GsTextureInfo
{
    public int Width { get; init; }
    public int Height { get; init; }
    public GsTextureFormat Format { get; init; } = GsTextureFormat.Ct32;
    public int Page { get; init; }
    public int Pages { get; init; }
    public int Tbw { get; init; }
    public bool PowerOfTwo { get; init; }
    public int Colours { get; init; }
    public string How { get; init; } = "direct";
    public int? ClutPage { get; init; }
    public int PacketQwords { get; init; }
    public int Bytes { get; init; }

    public string Describe(
        string source,
        string destination)
    {
        string colours = Colours > 0 ? $", {Colours} colours ({How}), CLUT page {ClutPage}" : "";
        return $"{source}: {Width}x{Height} {Format.Name} at pages {Page}..{Page + Pages - 1}{colours}, "
             + $"{PacketQwords} qwords -> {destination} ({Bytes} bytes)";
    }
}

public sealed class GsTextureException : Exception
{
    public GsTextureException(string message)
        : base(message)
    {
    }
}

/// <summary>
/// Turns an RGBA image into a .gst file: a 32-byte header and one GS packet that uploads the
/// texture, then its CLUT if it has one, and ends with TEXFLUSH. The EE sends the packet as it is
/// over PATH3 or wrapped in DIRECT over PATH2. The layout is the one documented at the top of
/// tools/png2gs.py and read by endgame/graphics/include/eg/graphics/texture.h; this class writes the same bytes
/// as the Python tool for every direct-colour image and every indexed image whose colours fit the
/// CLUT, and tests/test_godot_export.py checks that.
/// </summary>
public static class GsTextureEncoder
{
    public const int HeaderSize = 32;
    public const ushort Version = 1;

    private const int Qword = 16;
    private const int VramPages = 512;
    private const int BlocksPerPage = 32;
    private const int MaxNloop = 0x7FFF; // NLOOP is 15 bits: one IMAGE GIFtag carries at most this many qwords
    private const byte NoClut = 0xFF;
    private const byte Psmct32 = 0x00;

    private const int GifPacked = 0;
    private const int GifImage = 2;
    private const int GifAd = 0xE;

    private const int RegTexflush = 0x3F;
    private const int RegBitbltbuf = 0x50;
    private const int RegTrxpos = 0x51;
    private const int RegTrxreg = 0x52;
    private const int RegTrxdir = 0x53;

    /// <summary>PNG alpha 0..255 to GS alpha 0..0x80 (0x80 = 1.0).</summary>
    public static byte GsAlpha(int a) => (byte)((a * 128 + 127) / 255);

    /// <summary>TW/TH: the power of two that covers n texels.</summary>
    public static int Log2Size(int n)
    {
        int bits = 0;
        while ((1 << bits) < n)
            ++bits;
        return bits;
    }

    public static byte[] Encode(
        int width,
        int height,
        ReadOnlySpan<byte> rgba,
        GsTextureOptions options,
        out GsTextureInfo info)
    {
        GsTextureFormat fmt = options.Format;
        if (width < 1 || width > 1024 || height < 1 || height > 1024)
            throw new GsTextureException($"{width}x{height}: GS textures are 1 to 1024 texels a side");
        if (width % fmt.WidthMultiple != 0)
            throw new GsTextureException($"{fmt.Name} transfers need a width that is a multiple of {fmt.WidthMultiple} texels, not {width}");
        if (rgba.Length != width * height * 4)
            throw new GsTextureException("the image data does not hold width x height RGBA pixels");

        int tbw = Math.Max(1, (width + 63) / 64);
        if (fmt.Bits <= 8 && tbw % 2 == 1)
            ++tbw; // 8- and 4-bit buffers are a multiple of 128 texels wide (GS p.27)
        int footprint = PageFootprint(fmt, height, tbw);
        if (options.Page < 0 || options.Page + footprint > VramPages)
            throw new GsTextureException($"pages {options.Page}..{options.Page + footprint - 1} do not fit in the {VramPages} pages of local memory");
        int tbp = options.Page * BlocksPerPage;

        byte[] texels;
        byte[]? clut = null;
        int cbp = 0;
        byte cpsm = NoClut;
        int? clutPage = null;
        int coloursUsed = 0;
        string how = "direct";

        if (fmt.Indexed)
        {
            int wanted = options.Colours ?? fmt.Colours;
            if (wanted < 2 || wanted > fmt.Colours)
                throw new GsTextureException($"{fmt.Name} holds 2 to {fmt.Colours} colours, not {wanted}");
            PaletteResult reduced = Quantizer.Reduce(width, height, rgba, wanted, options.Quantizer, options.Dither);
            texels = fmt.Bits == 8 ? reduced.Indices : PackNibbles(reduced.Indices);
            clut = BuildClut(reduced.Palette, fmt.Colours);
            int page = options.ClutPage ?? options.Page + footprint;
            if (page < 0 || page >= VramPages)
                throw new GsTextureException($"CLUT page {page} is outside local memory");
            if (page >= options.Page && page < options.Page + footprint)
                throw new GsTextureException($"CLUT page {page} lies inside the texture's pages {options.Page}..{options.Page + footprint - 1}");
            clutPage = page;
            cbp = page * BlocksPerPage;
            cpsm = Psmct32;
            coloursUsed = reduced.Palette.Count;
            how = reduced.How;
        }
        else
        {
            if (options.Colours != null || options.Quantizer != QuantizerKind.Auto)
                throw new GsTextureException($"{fmt.Name} is direct colour; colours and quantizer apply to t8 and t4");
            texels = fmt.Bits switch
            {
                32 => TexelsCt32(rgba),
                24 => TexelsCt24(rgba),
                _ => TexelsCt16(rgba),
            };
        }

        var packet = new MemoryStream();
        Transfer(packet, tbp, tbw, fmt.Psm, width, height, texels);
        if (clut != null)
        {
            (int clutWidth, int clutHeight) = ClutImageSize(fmt.Colours);
            Transfer(packet, cbp, 1, Psmct32, clutWidth, clutHeight, clut);
        }
        GifTag(packet, 1, true, GifPacked, 1, GifAd);
        Ad(packet, RegTexflush, 0);
        int packetQwords = (int)(packet.Length / Qword);

        ulong tex0 = Tex0(tbp, tbw, fmt.Psm, Log2Size(width), Log2Size(height), 1, 0, cbp, Psmct32, 0, 0, clut != null ? 1 : 0);

        var file = new MemoryStream();
        using (var header = new BinaryWriter(file, System.Text.Encoding.ASCII, leaveOpen: true))
        {
            header.Write((byte)'G');
            header.Write((byte)'S');
            header.Write((byte)'T');
            header.Write((byte)'X');
            header.Write(Version);
            header.Write((ushort)width);
            header.Write((ushort)height);
            header.Write(fmt.Psm);
            header.Write(cpsm);
            header.Write((ushort)tbp);
            header.Write((ushort)tbw);
            header.Write((ushort)cbp);
            header.Write((ushort)HeaderSize);
            header.Write((uint)packetQwords);
            header.Write(tex0);
        }
        if (file.Length != HeaderSize)
            throw new InvalidOperationException("header is not 32 bytes");
        packet.WriteTo(file);

        info = new GsTextureInfo
        {
            Width = width,
            Height = height,
            Format = fmt,
            Page = options.Page,
            Pages = footprint,
            Tbw = tbw,
            PowerOfTwo = (width & (width - 1)) == 0 && (height & (height - 1)) == 0,
            Colours = coloursUsed,
            How = how,
            ClutPage = clutPage,
            PacketQwords = packetQwords,
            Bytes = (int)file.Length,
        };
        return file.ToArray();
    }

    /// <summary>Pages a texture occupies from its base: whole page rows, tbw wide.</summary>
    public static int PageFootprint(
        GsTextureFormat fmt,
        int height,
        int tbw)
    {
        int pagesPerRow = Math.Max(1, tbw * 64 / fmt.PageWidth);
        return pagesPerRow * ((height + fmt.PageHeight - 1) / fmt.PageHeight);
    }

    // --- register and tag encoders (GS p.79, p.125, p.144-146; GIFtag EE p.149) ---

    private static void WriteU64(
        Stream s,
        ulong value)
    {
        Span<byte> bytes = stackalloc byte[8];
        for (int i = 0; i < 8; ++i)
            bytes[i] = (byte)(value >> (8 * i));
        s.Write(bytes);
    }

    private static void GifTag(
        Stream s,
        int nloop,
        bool eop,
        int flg,
        int nreg,
        ulong regs)
    {
        ulong low = (ulong)(uint)(nloop & 0x7FFF) | (eop ? 1ul << 15 : 0) | (ulong)(flg & 3) << 58 | (ulong)(nreg & 0xF) << 60;
        WriteU64(s, low);
        WriteU64(s, regs);
    }

    private static void Ad(
        Stream s,
        int reg,
        ulong value)
    {
        WriteU64(s, value);
        WriteU64(s, (ulong)reg);
    }

    private static ulong BitBltBuf(
        int dbp,
        int dbw,
        int dpsm)
    {
        // DBP[45:32], DBW[53:48], DPSM[61:56] (GS p.133). The source fields in the low half stay 0:
        // the host is the source.
        return (ulong)(uint)(dbp & 0x3FFF) << 32 | (ulong)(dbw & 0x3F) << 48 | (ulong)(dpsm & 0x3F) << 56;
    }

    private static ulong TrxReg(
        int width,
        int height)
    {
        return (ulong)(uint)(width & 0xFFF) | (ulong)(height & 0xFFF) << 32;
    }

    public static ulong Tex0(
        int tbp,
        int tbw,
        int psm,
        int tw,
        int th,
        int tcc,
        int tfx,
        int cbp,
        int cpsm,
        int csm,
        int csa,
        int cld)
    {
        return (ulong)(uint)(tbp & 0x3FFF)
             | (ulong)(tbw & 0x3F) << 14
             | (ulong)(psm & 0x3F) << 20
             | (ulong)(tw & 0xF) << 26
             | (ulong)(th & 0xF) << 30
             | (ulong)(tcc & 1) << 34
             | (ulong)(tfx & 3) << 35
             | (ulong)(cbp & 0x3FFF) << 37
             | (ulong)(cpsm & 0xF) << 51
             | (ulong)(csm & 1) << 55
             | (ulong)(csa & 0x1F) << 56
             | (ulong)(cld & 7) << 61;
    }

    // --- texel packing (GS p.79) ---

    private static byte[] TexelsCt32(ReadOnlySpan<byte> rgba)
    {
        var out32 = rgba.ToArray();
        for (int i = 3; i < out32.Length; i += 4)
            out32[i] = GsAlpha(out32[i]);
        return out32;
    }

    private static byte[] TexelsCt24(ReadOnlySpan<byte> rgba)
    {
        var out24 = new byte[rgba.Length / 4 * 3];
        for (int i = 0, o = 0; i < rgba.Length; i += 4, o += 3)
        {
            out24[o] = rgba[i];
            out24[o + 1] = rgba[i + 1];
            out24[o + 2] = rgba[i + 2];
        }
        return out24;
    }

    private static byte[] TexelsCt16(ReadOnlySpan<byte> rgba)
    {
        var out16 = new byte[rgba.Length / 2];
        for (int i = 0, o = 0; i < rgba.Length; i += 4, o += 2)
        {
            int word = rgba[i] >> 3 | (rgba[i + 1] >> 3) << 5 | (rgba[i + 2] >> 3) << 10 | (rgba[i + 3] >= 128 ? 1 << 15 : 0);
            out16[o] = (byte)word;
            out16[o + 1] = (byte)(word >> 8);
        }
        return out16;
    }

    /// <summary>PSMT4: the texel with the lower x in the low nibble.</summary>
    private static byte[] PackNibbles(byte[] indices)
    {
        var packed = new byte[(indices.Length + 1) / 2];
        for (int i = 0; i < indices.Length; ++i)
            packed[i / 2] |= (byte)((indices[i] & 0xF) << (4 * (i % 2)));
        return packed;
    }

    /// <summary>
    /// CLUT entry held by each pixel of the CLUT image, in raster order (CSM1, GS p.30 and p.56).
    /// 256 entries are a 16x16 PSMCT32 image in 8x2 cells of 16 consecutive entries: row 0 holds
    /// 00-07 then 10-17, row 1 holds 08-0f then 18-1f, and so on. 16 entries are an 8x2 image in
    /// plain order.
    /// </summary>
    public static int[] ClutImageOrder(int entries)
    {
        var order = new int[entries];
        if (entries == 256)
        {
            for (int y = 0; y < 16; ++y)
                for (int x = 0; x < 16; ++x)
                    order[y * 16 + x] = 16 * ((y / 2) * 2 + x / 8) + 8 * (y % 2) + x % 8;
        }
        else
        {
            for (int i = 0; i < entries; ++i)
                order[i] = i;
        }
        return order;
    }

    public static (int Width, int Height) ClutImageSize(int entries) => entries == 256 ? (16, 16) : (8, 2);

    private static byte[] BuildClut(
        List<Rgba> palette,
        int entries)
    {
        var clut = new byte[entries * 4];
        int[] order = ClutImageOrder(entries);
        for (int pixel = 0; pixel < entries; ++pixel)
        {
            int entry = order[pixel];
            Rgba colour = entry < palette.Count ? palette[entry] : new Rgba(0, 0, 0, 0);
            clut[pixel * 4] = colour.R;
            clut[pixel * 4 + 1] = colour.G;
            clut[pixel * 4 + 2] = colour.B;
            clut[pixel * 4 + 3] = GsAlpha(colour.A);
        }
        return clut;
    }

    // --- the packet ---

    /// <summary>One host-to-local transfer: the four registers, then IMAGE tags with the data.</summary>
    private static void Transfer(
        Stream s,
        int dbp,
        int dbw,
        int dpsm,
        int width,
        int height,
        byte[] data)
    {
        int padded = (data.Length + Qword - 1) / Qword * Qword;
        int qwords = padded / Qword;
        GifTag(s, 4, false, GifPacked, 1, GifAd);
        Ad(s, RegBitbltbuf, BitBltBuf(dbp, dbw, dpsm));
        Ad(s, RegTrxpos, 0);
        Ad(s, RegTrxreg, TrxReg(width, height));
        Ad(s, RegTrxdir, 0);
        for (int start = 0; start < qwords; start += MaxNloop)
        {
            int count = Math.Min(MaxNloop, qwords - start);
            GifTag(s, count, false, GifImage, 0, 0);
            int from = start * Qword;
            int to = Math.Min(data.Length, (start + count) * Qword);
            s.Write(data, from, to - from);
            for (int pad = to; pad < (start + count) * Qword; ++pad)
                s.WriteByte(0);
        }
    }
}
