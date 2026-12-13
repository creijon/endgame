// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

using System;
using System.Collections.Generic;

namespace Endgame.Gs;

/// <summary>How an image with more colours than the CLUT holds is reduced.</summary>
public enum QuantizerKind
{
    /// <summary>Exact when the image fits the CLUT, median cut otherwise.</summary>
    Auto,
    /// <summary>Median cut over RGBA: boxes of colours split at the median of their widest channel.</summary>
    MedianCut,
    /// <summary>The most frequent colours kept exactly, every other pixel mapped to the nearest. Suits flat art.</summary>
    Popular,
}

public readonly record struct Rgba(byte R, byte G, byte B, byte A)
{
    /// <summary>Orders colours as the Python tool does: by R, then G, B, A.</summary>
    public uint Order => (uint)(R << 24 | G << 16 | B << 8 | A);

    public uint Key => (uint)(R | G << 8 | B << 16 | A << 24);

    public static Rgba FromKey(uint key) => new((byte)key, (byte)(key >> 8), (byte)(key >> 16), (byte)(key >> 24));
}

public sealed class PaletteResult
{
    /// <summary>Palette entries with PNG alpha (0..255), in CLUT order.</summary>
    public required List<Rgba> Palette { get; init; }

    /// <summary>One CLUT index per texel, in raster order.</summary>
    public required byte[] Indices { get; init; }

    /// <summary>"exact", "mediancut" or "popular": how the palette was chosen.</summary>
    public required string How { get; init; }
}

/// <summary>
/// Reduces an RGBA image to a palette of at most N colours, as palette_and_indices() in
/// tools/png2gs.py does. An image that already has no more colours than the CLUT holds keeps them
/// exactly, most frequent first (ties by colour), which is byte-for-byte what the Python tool
/// writes. The reductions are this file's own: the Python tool leans on Pillow's, so a reduced
/// image is the same picture but not necessarily the same bytes.
/// </summary>
public static class Quantizer
{
    public static PaletteResult Reduce(
        int width,
        int height,
        ReadOnlySpan<byte> rgba,
        int colours,
        QuantizerKind kind,
        bool dither)
    {
        if (rgba.Length != width * height * 4)
            throw new ArgumentException("rgba does not hold width x height pixels");

        var counts = CountColours(rgba);
        if (counts.Count <= colours)
            return Exact(rgba, counts);

        if (kind == QuantizerKind.Auto)
            kind = QuantizerKind.MedianCut;
        List<Rgba> palette = kind == QuantizerKind.Popular ? Popular(counts, colours) : MedianCut(counts, colours);
        byte[] indices = dither ? MapDithered(width, height, rgba, palette) : MapNearest(rgba, palette);
        return new PaletteResult
        {
            Palette = palette,
            Indices = indices,
            How = kind == QuantizerKind.Popular ? "popular" : "mediancut",
        };
    }

    private static Dictionary<uint, int> CountColours(ReadOnlySpan<byte> rgba)
    {
        var counts = new Dictionary<uint, int>();
        for (int i = 0; i < rgba.Length; i += 4)
        {
            uint key = (uint)(rgba[i] | rgba[i + 1] << 8 | rgba[i + 2] << 16 | rgba[i + 3] << 24);
            counts[key] = counts.TryGetValue(key, out int n) ? n + 1 : 1;
        }
        return counts;
    }

    /// <summary>Colours sorted most frequent first, ties in (R, G, B, A) order.</summary>
    private static List<Rgba> ByFrequency(Dictionary<uint, int> counts)
    {
        var entries = new List<KeyValuePair<uint, int>>(counts);
        entries.Sort((a, b) =>
        {
            int byCount = b.Value.CompareTo(a.Value);
            return byCount != 0 ? byCount : Rgba.FromKey(a.Key).Order.CompareTo(Rgba.FromKey(b.Key).Order);
        });
        var result = new List<Rgba>(entries.Count);
        foreach (var entry in entries)
            result.Add(Rgba.FromKey(entry.Key));
        return result;
    }

    private static PaletteResult Exact(
        ReadOnlySpan<byte> rgba,
        Dictionary<uint, int> counts)
    {
        var palette = ByFrequency(counts);
        var lookup = new Dictionary<uint, byte>(palette.Count);
        for (int i = 0; i < palette.Count; ++i)
            lookup[palette[i].Key] = (byte)i;
        var indices = new byte[rgba.Length / 4];
        for (int i = 0; i < indices.Length; ++i)
            indices[i] = lookup[(uint)(rgba[4 * i] | rgba[4 * i + 1] << 8 | rgba[4 * i + 2] << 16 | rgba[4 * i + 3] << 24)];
        return new PaletteResult { Palette = palette, Indices = indices, How = "exact" };
    }

    private static List<Rgba> Popular(
        Dictionary<uint, int> counts,
        int colours)
    {
        var ordered = ByFrequency(counts);
        ordered.RemoveRange(colours, ordered.Count - colours);
        return ordered;
    }

    // --- median cut ---

    private sealed class Box
    {
        public required List<int> Members; // indices into the colour arrays
        public long Count;
        public int Range;    // of the widest channel
        public int Channel;  // the widest channel: 0 R, 1 G, 2 B, 3 A

        public void Measure(
            byte[][] channels,
            int[] counts)
        {
            Count = 0;
            Range = -1;
            foreach (int member in Members)
                Count += counts[member];
            for (int c = 0; c < 4; ++c)
            {
                int low = 255, high = 0;
                foreach (int member in Members)
                {
                    int value = channels[c][member];
                    if (value < low) low = value;
                    if (value > high) high = value;
                }
                if (high - low > Range)
                {
                    Range = high - low;
                    Channel = c;
                }
            }
        }
    }

    private static List<Rgba> MedianCut(
        Dictionary<uint, int> counts,
        int colours)
    {
        int n = counts.Count;
        var channels = new byte[4][] { new byte[n], new byte[n], new byte[n], new byte[n] };
        var weights = new int[n];
        int index = 0;
        foreach (var entry in counts)
        {
            Rgba colour = Rgba.FromKey(entry.Key);
            channels[0][index] = colour.R;
            channels[1][index] = colour.G;
            channels[2][index] = colour.B;
            channels[3][index] = colour.A;
            weights[index] = entry.Value;
            ++index;
        }

        var all = new List<int>(n);
        for (int i = 0; i < n; ++i)
            all.Add(i);
        var boxes = new List<Box> { new Box { Members = all } };
        boxes[0].Measure(channels, weights);

        while (boxes.Count < colours)
        {
            // Split the most populous box that still has more than one colour in it.
            Box? widest = null;
            foreach (Box box in boxes)
                if (box.Range > 0 && (widest == null || box.Count > widest.Count))
                    widest = box;
            if (widest == null)
                break;

            byte[] channel = channels[widest.Channel];
            widest.Members.Sort((a, b) => channel[a] != channel[b] ? channel[a].CompareTo(channel[b]) : a.CompareTo(b));
            long half = widest.Count / 2;
            long seen = 0;
            int cut = 0;
            while (cut < widest.Members.Count - 1 && seen + weights[widest.Members[cut]] <= half)
                seen += weights[widest.Members[cut++]];
            if (cut == 0)
                cut = 1;

            var upper = new Box { Members = widest.Members.GetRange(cut, widest.Members.Count - cut) };
            widest.Members.RemoveRange(cut, widest.Members.Count - cut);
            widest.Measure(channels, weights);
            upper.Measure(channels, weights);
            boxes.Add(upper);
        }

        var palette = new List<Rgba>(boxes.Count);
        foreach (Box box in boxes)
        {
            var sum = new long[4];
            foreach (int member in box.Members)
                for (int c = 0; c < 4; ++c)
                    sum[c] += (long)channels[c][member] * weights[member];
            palette.Add(new Rgba(
                (byte)((sum[0] + box.Count / 2) / box.Count),
                (byte)((sum[1] + box.Count / 2) / box.Count),
                (byte)((sum[2] + box.Count / 2) / box.Count),
                (byte)((sum[3] + box.Count / 2) / box.Count)));
        }
        // Most populous box first, so index 0 is the commonest colour as it is in the exact case.
        var order = new List<int>();
        for (int i = 0; i < boxes.Count; ++i)
            order.Add(i);
        order.Sort((a, b) => boxes[b].Count != boxes[a].Count ? boxes[b].Count.CompareTo(boxes[a].Count) : palette[a].Order.CompareTo(palette[b].Order));
        var sorted = new List<Rgba>(palette.Count);
        foreach (int i in order)
            sorted.Add(palette[i]);
        return sorted;
    }

    // --- mapping pixels to the palette ---

    private static int Nearest(
        List<Rgba> palette,
        int r,
        int g,
        int b,
        int a)
    {
        int best = 0;
        long bestDistance = long.MaxValue;
        for (int i = 0; i < palette.Count; ++i)
        {
            Rgba p = palette[i];
            long dr = r - p.R, dg = g - p.G, db = b - p.B, da = a - p.A;
            long distance = dr * dr + dg * dg + db * db + da * da;
            if (distance < bestDistance)
            {
                bestDistance = distance;
                best = i;
            }
        }
        return best;
    }

    private static byte[] MapNearest(
        ReadOnlySpan<byte> rgba,
        List<Rgba> palette)
    {
        var cache = new Dictionary<uint, byte>();
        var indices = new byte[rgba.Length / 4];
        for (int i = 0; i < indices.Length; ++i)
        {
            uint key = (uint)(rgba[4 * i] | rgba[4 * i + 1] << 8 | rgba[4 * i + 2] << 16 | rgba[4 * i + 3] << 24);
            if (!cache.TryGetValue(key, out byte index))
            {
                index = (byte)Nearest(palette, rgba[4 * i], rgba[4 * i + 1], rgba[4 * i + 2], rgba[4 * i + 3]);
                cache[key] = index;
            }
            indices[i] = index;
        }
        return indices;
    }

    /// <summary>Floyd-Steinberg: each pixel's rounding error is spread over the pixels after it.</summary>
    private static byte[] MapDithered(
        int width,
        int height,
        ReadOnlySpan<byte> rgba,
        List<Rgba> palette)
    {
        var indices = new byte[width * height];
        var current = new float[(width + 2) * 4];
        var next = new float[(width + 2) * 4];
        for (int y = 0; y < height; ++y)
        {
            for (int x = 0; x < width; ++x)
            {
                int p = (y * width + x) * 4;
                int e = (x + 1) * 4;
                var value = new float[4];
                for (int c = 0; c < 4; ++c)
                    value[c] = Math.Clamp(rgba[p + c] + current[e + c], 0f, 255f);
                int index = Nearest(palette, (int)MathF.Round(value[0]), (int)MathF.Round(value[1]), (int)MathF.Round(value[2]), (int)MathF.Round(value[3]));
                indices[y * width + x] = (byte)index;
                Rgba chosen = palette[index];
                float[] error = { value[0] - chosen.R, value[1] - chosen.G, value[2] - chosen.B, value[3] - chosen.A };
                for (int c = 0; c < 4; ++c)
                {
                    current[e + 4 + c] += error[c] * 7 / 16;
                    next[e - 4 + c] += error[c] * 3 / 16;
                    next[e + c] += error[c] * 5 / 16;
                    next[e + 4 + c] += error[c] * 1 / 16;
                }
            }
            (current, next) = (next, current);
            Array.Clear(next);
        }
        return indices;
    }
}
