// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

using System;
using System.Collections.Generic;
using System.IO;

namespace Endgame.Gs;

/// <summary>
/// What to make of an image: the same choices as png2gs.py's encode flags, and a size to resample
/// it to first. The resampling is done where the image is loaded (AssetExporter.EncodeFile): the
/// encoder takes the texels it is given.
/// </summary>
public sealed class EgTextureOptions
{
    /// <summary>The sizes an image can be resampled to, in texels a side: powers of two.</summary>
    public static readonly int[] Sizes = [8, 16, 32, 64, 128, 256];

    /// <summary>Texels across and down to resample to, each one of Sizes; 0 keeps the image's.</summary>
    public int Width { get; init; }
    public int Height { get; init; }

    public EgTextureFormat Format { get; init; } = EgTextureFormat.T4;

    /// <summary>CLUT entries to use; null means the format's full CLUT.</summary>
    public int? Colours { get; init; }

    public QuantizerKind Quantizer { get; init; } = QuantizerKind.Auto;

    public bool Dither { get; init; }
}

/// <summary>What was made: the numbers png2gs.py prints after an encode.</summary>
public sealed class EgTextureInfo
{
    public int Width { get; init; }
    public int Height { get; init; }
    public EgTextureFormat Format { get; init; } = EgTextureFormat.Ct32;
    public int Pages { get; init; }
    public int Tbw { get; init; }
    public bool PowerOfTwo { get; init; }
    public int Colours { get; init; }
    public string How { get; init; } = "direct";
    public int Qwords { get; init; }
    public int Bytes { get; init; }

    /// <summary>The image's size before it was resampled; 0 if it was not.</summary>
    public int SourceWidth { get; set; }
    public int SourceHeight { get; set; }

    public string Describe(
        string source,
        string destination)
    {
        string resampled = SourceWidth > 0 ? $" (resampled from {SourceWidth}x{SourceHeight})" : "";
        string colours = Colours > 0 ? $", {Colours} colours ({How})" : "";
        return $"{source}: {Width}x{Height}{resampled} {Format.Name}, {Pages} pages{colours}, "
             + $"{Qwords} qwords -> {destination} ({Bytes} bytes)";
    }
}

public sealed class EgTextureException : Exception
{
    public EgTextureException(string message)
        : base(message)
    {
    }
}

/// <summary>
/// Turns an RGBA image into a .etx file: a 32-byte header, then the texels as GS IMAGE packets and
/// the CLUT, if there is one, as one more. Nothing in the file says where in GS memory the texture
/// goes: the loader decides that and writes the registers that depend on it. The layout is the one
/// documented at the top of tools/png2gs.py and read by
/// endgame/graphics/include/graphics/texture.h; this class writes the same bytes as the Python
/// tool for every direct-colour image and every indexed image whose colours fit the CLUT, and
/// tests/test_godot_export.py checks that.
/// </summary>
public static class EgTextureEncoder
{
    public const int HeaderSize = 32;
    public const ushort Version = 2;

    private const int Qword = 16;
    private const int VramPages = 512;
    private const int MaxNloop = 0x7FFF; // NLOOP is 15 bits: one IMAGE GIFtag carries at most this many qwords
    private const byte NoClut = 0xFF;
    private const byte Psmct32 = 0x00;

    private const int GifImage = 2;

    /// <summary>PNG alpha 0..255 to GS alpha 0..0x80 (0x80 = 1.0).</summary>
    public static byte GsAlpha(int a) => (byte)((a * 128 + 127) / 255);

    public static byte[] Encode(
        int width,
        int height,
        ReadOnlySpan<byte> rgba,
        EgTextureOptions options,
        out EgTextureInfo info)
    {
        EgTextureFormat fmt = options.Format;
        if (width < 1 || width > 1024 || height < 1 || height > 1024)
            throw new EgTextureException($"{width}x{height}: GS textures are 1 to 1024 texels a side");
        if (width % fmt.WidthMultiple != 0)
            throw new EgTextureException($"{fmt.Name} transfers need a width that is a multiple of {fmt.WidthMultiple} texels, not {width}");
        if (rgba.Length != width * height * 4)
            throw new EgTextureException("the image data does not hold width x height RGBA pixels");

        int tbw = Math.Max(1, (width + 63) / 64);
        if (fmt.Bits <= 8 && tbw % 2 == 1)
            ++tbw; // 8- and 4-bit buffers are a multiple of 128 texels wide (GS p.27)
        int footprint = PageFootprint(fmt, height, tbw);
        if (footprint >= VramPages)
            throw new EgTextureException($"{footprint} pages: local memory is {VramPages} pages, and the display's buffers are in it");

        byte[] texels;
        byte[]? clut = null;
        byte cpsm = NoClut;
        int coloursUsed = 0;
        string how = "direct";

        if (fmt.Indexed)
        {
            int wanted = options.Colours ?? fmt.Colours;
            if (wanted < 2 || wanted > fmt.Colours)
                throw new EgTextureException($"{fmt.Name} holds 2 to {fmt.Colours} colours, not {wanted}");
            PaletteResult reduced = Quantizer.Reduce(width, height, rgba, wanted, options.Quantizer, options.Dither);
            texels = fmt.Bits == 8 ? reduced.Indices : PackNibbles(reduced.Indices);
            clut = BuildClut(reduced.Palette, fmt.Colours);
            cpsm = Psmct32;
            coloursUsed = reduced.Palette.Count;
            how = reduced.How;
        }
        else
        {
            if (options.Colours != null || options.Quantizer != QuantizerKind.Auto)
                throw new EgTextureException($"{fmt.Name} is direct colour; colours and quantizer apply to t8 and t4");
            texels = fmt.Bits switch
            {
                32 => TexelsCt32(rgba),
                24 => TexelsCt24(rgba),
                _ => TexelsCt16(rgba),
            };
        }

        var texelData = new MemoryStream();
        ImageData(texelData, texels);
        var clutData = new MemoryStream();
        if (clut != null)
            ImageData(clutData, clut);
        int texelQwords = (int)(texelData.Length / Qword);
        int clutQwords = (int)(clutData.Length / Qword);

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
            header.Write((ushort)tbw);
            header.Write((ushort)footprint);
            header.Write((uint)texelQwords);
            header.Write((uint)clutQwords);
            header.Write(0ul); // reserved
        }
        if (file.Length != HeaderSize)
            throw new InvalidOperationException("header is not 32 bytes");
        texelData.WriteTo(file);
        clutData.WriteTo(file);

        info = new EgTextureInfo
        {
            Width = width,
            Height = height,
            Format = fmt,
            Pages = footprint,
            Tbw = tbw,
            PowerOfTwo = (width & (width - 1)) == 0 && (height & (height - 1)) == 0,
            Colours = coloursUsed,
            How = how,
            Qwords = texelQwords + clutQwords,
            Bytes = (int)file.Length,
        };
        return file.ToArray();
    }

    /// <summary>Pages a texture occupies from its base: whole page rows, tbw wide.</summary>
    public static int PageFootprint(
        EgTextureFormat fmt,
        int height,
        int tbw)
    {
        int pagesPerRow = Math.Max(1, tbw * 64 / fmt.PageWidth);
        return pagesPerRow * ((height + fmt.PageHeight - 1) / fmt.PageHeight);
    }

    // --- the GIFtag (EE p.149) ---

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

    // --- the image data ---

    /// <summary>The data of one host-to-local transfer as IMAGE packets: GIFtags, each with its qwords.</summary>
    private static void ImageData(
        Stream s,
        byte[] data)
    {
        int padded = (data.Length + Qword - 1) / Qword * Qword;
        int qwords = padded / Qword;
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
