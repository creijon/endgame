// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

using System;
using System.Collections.Generic;
using System.IO;

namespace Endgame.Vu;

/// <summary>What to make of a mesh: the attributes to keep and the size of a VU1 packet.</summary>
public sealed class VuMeshOptions
{
    /// <summary>The attributes to export. Position is always exported, whether set here or not.</summary>
    public VuMeshAttributes Attributes { get; init; } = VuMeshAttributes.Position;

    /// <summary>
    /// The most vertices in one packet, a multiple of four. The renderer's VU1 memory layout
    /// decides it: a packet takes PacketVertices / 4 groups of input, and the microprogram's
    /// output for as many vertices has to fit beside it.
    /// </summary>
    public int PacketVertices { get; init; } = 64;
}

/// <summary>What was made, for the one line the export prints.</summary>
public sealed class VuMeshInfo
{
    public VuMeshAttributes Attributes { get; init; }
    public int SourceVertices { get; init; }
    public int Vertices { get; init; }
    public int Triangles { get; init; }
    public int DegenerateTriangles { get; init; }
    public int Strips { get; init; }
    public int StripVertices { get; init; }
    public int Packets { get; init; }
    public int PacketVertices { get; init; }
    public int GroupQwords { get; init; }
    public int ChainQwords { get; init; }
    public int Bytes { get; init; }

    public string Describe(
        string source,
        string destination)
    {
        static string Count(
            int number,
            string one,
            string many)
        {
            return $"{number} {(number == 1 ? one : many)}";
        }

        double perTriangle = Triangles > 0 ? (double)StripVertices / Triangles : 0;
        string dropped = DegenerateTriangles > 0 ? $" ({DegenerateTriangles} degenerate dropped)" : "";
        return $"{source}: {Count(Triangles, "triangle", "triangles")}{dropped}, {Count(Vertices, "vertex", "vertices")} ({VuMeshFormat.Describe(Attributes)}) "
             + $"as {Count(Strips, "strip", "strips")}, {StripVertices} strip vertices ({perTriangle.ToString("0.00", System.Globalization.CultureInfo.InvariantCulture)} a triangle) "
             + $"in {Count(Packets, "packet", "packets")} of up to {PacketVertices} -> {destination} ({Bytes} bytes)";
    }
}

public sealed class VuMeshException : Exception
{
    public VuMeshException(string message)
        : base(message)
    {
    }
}

/// <summary>
/// Turns a mesh into a .vum file: an 80-byte header and a DMA chain for VIF1 that unpacks the
/// mesh into VU1 memory a packet at a time and runs the microprogram on each. The layout is
/// documented at the top of framework/include/ps2/mesh.h, which reads the file on the PS2, and
/// tests/vum.py reads it back on the host.
///
/// The steps: vertices that are the same in every exported attribute become one; the triangles
/// are covered with strips (TriangleStripper); the strips are laid end to end into packets, a
/// strip that crosses a packet boundary carrying its last two vertices over; and each packet is
/// written as whole groups of four vertices, positions, normals and texture coordinates
/// swizzled, the last group padded with copies of the last vertex.
/// </summary>
public static class VuMeshEncoder
{
    private const int Qword = 16;

    public static byte[] Encode(
        VuMeshSource source,
        VuMeshOptions options,
        out VuMeshInfo info)
    {
        VuMeshAttributes attributes = options.Attributes | VuMeshAttributes.Position;
        int groupQwords = VuMeshFormat.GroupQwords(attributes);
        int packetVertices = options.PacketVertices;
        if (packetVertices < 4 || packetVertices > VuMeshFormat.MaxPacketVertices || packetVertices % 4 != 0)
            throw new VuMeshException($"a packet holds a multiple of four vertices from 4 to {VuMeshFormat.MaxPacketVertices}, not {packetVertices}");
        int packetQwords = packetVertices / 4 * groupQwords;
        if (packetQwords > VuMeshFormat.VuMemQwords)
            throw new VuMeshException($"a packet of {packetVertices} vertices with {VuMeshFormat.Describe(attributes)} takes {packetQwords} qwords, and VU1 memory holds {VuMeshFormat.VuMemQwords}");

        uint[] words = VertexWords(source, attributes, out int stride);
        int[] triangles = Weld(source, words, stride, out int[] vertexOf, out int degenerate);
        if (triangles.Length == 0)
            throw new VuMeshException("the mesh has no triangles to draw");

        var stripper = new TriangleStripper(triangles);
        List<TrianglePath> paths = stripper.BuildPaths();
        List<List<StripVertex>> packets = Pack(stripper, paths, packetVertices);
        Verify(triangles, packets);

        int stripVertices = 0;
        foreach (List<StripVertex> packet in packets)
            stripVertices += packet.Count;

        var chain = new MemoryStream();
        WriteChain(chain, packets, words, stride, vertexOf, attributes, groupQwords);
        int chainQwords = (int)(chain.Length / Qword);

        Bounds(words, stride, vertexOf, out float[] min, out float[] max, out float[] sphere);

        var file = new MemoryStream();
        using (var header = new BinaryWriter(file, System.Text.Encoding.ASCII, leaveOpen: true))
        {
            header.Write((byte)'V');
            header.Write((byte)'U');
            header.Write((byte)'M');
            header.Write((byte)'S');
            header.Write(VuMeshFormat.Version);
            header.Write((ushort)VuMeshFormat.HeaderSize);
            header.Write((uint)chainQwords);
            header.Write((ushort)attributes);
            header.Write((ushort)groupQwords);
            header.Write((ushort)packetVertices);
            header.Write((ushort)packetQwords);
            header.Write((uint)packets.Count);
            header.Write((uint)stripVertices);
            header.Write((uint)(triangles.Length / 3));
            foreach (float value in min)
                header.Write(value);
            foreach (float value in max)
                header.Write(value);
            foreach (float value in sphere)
                header.Write(value);
        }
        if (file.Length != VuMeshFormat.HeaderSize)
            throw new InvalidOperationException("header is not 80 bytes");
        chain.WriteTo(file);

        info = new VuMeshInfo
        {
            Attributes = attributes,
            SourceVertices = source.VertexCount,
            Vertices = vertexOf.Length,
            Triangles = triangles.Length / 3,
            DegenerateTriangles = degenerate,
            Strips = paths.Count,
            StripVertices = stripVertices,
            Packets = packets.Count,
            PacketVertices = packetVertices,
            GroupQwords = groupQwords,
            ChainQwords = chainQwords,
            Bytes = (int)file.Length,
        };
        return file.ToArray();
    }

    // --- vertices ---

    /// <summary>GS colour: 0 to 1 becomes 0 to 255 for red, green and blue, halves rounding up.</summary>
    public static byte GsColor(float value) => (byte)MathF.Round(Math.Clamp(value, 0f, 1f) * 255f, MidpointRounding.AwayFromZero);

    /// <summary>GS alpha: 0 to 1 becomes 0 to 0x80, the GS's 1.0.</summary>
    public static byte GsAlpha(float value) => (byte)MathF.Round(Math.Clamp(value, 0f, 1f) * 128f, MidpointRounding.AwayFromZero);

    private static uint Bits(
        float value,
        string what,
        int vertex)
    {
        if (!float.IsFinite(value))
            throw new VuMeshException($"vertex {vertex} has a {what} that is not a finite number");
        uint bits = BitConverter.SingleToUInt32Bits(value);
        return bits == 0x80000000u ? 0 : bits; // -0 and +0 are the same vertex
    }

    private static float[] Required(
        float[]? values,
        int perVertex,
        int vertices,
        string name)
    {
        if (values == null)
            throw new VuMeshException($"{name} is to be exported, but the mesh has none");
        if (values.Length != vertices * perVertex)
            throw new VuMeshException($"the mesh has {vertices} vertices but {values.Length} numbers of {name}, not {vertices * perVertex}");
        return values;
    }

    /// <summary>
    /// Every source vertex as the words it is exported as, stride words each: x y z, then for
    /// each attribute kept: the unit normal's x y z, s t, s t, and the colour as r g b a bytes in
    /// one word. Two vertices are the same vertex exactly when their words are.
    /// </summary>
    private static uint[] VertexWords(
        VuMeshSource source,
        VuMeshAttributes attributes,
        out int stride)
    {
        if (source.Positions.Length == 0 || source.Positions.Length % 3 != 0)
            throw new VuMeshException("the mesh has no vertices");
        int count = source.VertexCount;
        float[]? normals = attributes.HasFlag(VuMeshAttributes.Normal) ? Required(source.Normals, 3, count, "normal") : null;
        float[]? texCoord0 = attributes.HasFlag(VuMeshAttributes.TexCoord0) ? Required(source.TexCoord0, 2, count, "tex coord 0") : null;
        float[]? texCoord1 = attributes.HasFlag(VuMeshAttributes.TexCoord1) ? Required(source.TexCoord1, 2, count, "tex coord 1") : null;
        float[]? colors = attributes.HasFlag(VuMeshAttributes.Color) ? Required(source.Colors, 4, count, "vertex color") : null;

        stride = 3 + (normals != null ? 3 : 0) + (texCoord0 != null ? 2 : 0) + (texCoord1 != null ? 2 : 0) + (colors != null ? 1 : 0);
        var words = new uint[count * stride];
        for (int v = 0; v < count; ++v)
        {
            int at = v * stride;
            for (int i = 0; i < 3; ++i)
                words[at++] = Bits(source.Positions[v * 3 + i], "position", v);
            if (normals != null)
            {
                double x = normals[v * 3], y = normals[v * 3 + 1], z = normals[v * 3 + 2];
                double length = Math.Sqrt(x * x + y * y + z * z);
                if (!double.IsFinite(length))
                    throw new VuMeshException($"vertex {v} has a normal that is not a finite number");
                double scale = length > 0 ? 1.0 / length : 0.0;
                words[at++] = Bits((float)(x * scale), "normal", v);
                words[at++] = Bits((float)(y * scale), "normal", v);
                words[at++] = Bits((float)(z * scale), "normal", v);
            }
            if (texCoord0 != null)
            {
                words[at++] = Bits(texCoord0[v * 2], "tex coord 0", v);
                words[at++] = Bits(texCoord0[v * 2 + 1], "tex coord 0", v);
            }
            if (texCoord1 != null)
            {
                words[at++] = Bits(texCoord1[v * 2], "tex coord 1", v);
                words[at++] = Bits(texCoord1[v * 2 + 1], "tex coord 1", v);
            }
            if (colors != null)
            {
                for (int i = 0; i < 4; ++i)
                {
                    if (!float.IsFinite(colors[v * 4 + i]))
                        throw new VuMeshException($"vertex {v} has a vertex color that is not a finite number");
                }
                words[at++] = (uint)GsColor(colors[v * 4])
                            | (uint)GsColor(colors[v * 4 + 1]) << 8
                            | (uint)GsColor(colors[v * 4 + 2]) << 16
                            | (uint)GsAlpha(colors[v * 4 + 3]) << 24;
            }
        }
        return words;
    }

    /// <summary>Compares source vertices by their exported words.</summary>
    private sealed class SameWords : IEqualityComparer<int>
    {
        private readonly uint[] _words;
        private readonly int _stride;

        public SameWords(
            uint[] words,
            int stride)
        {
            _words = words;
            _stride = stride;
        }

        public bool Equals(
            int a,
            int b)
        {
            return _words.AsSpan(a * _stride, _stride).SequenceEqual(_words.AsSpan(b * _stride, _stride));
        }

        public int GetHashCode(int vertex)
        {
            uint hash = 2166136261;
            for (int i = 0; i < _stride; ++i)
                hash = (hash ^ _words[vertex * _stride + i]) * 16777619;
            return (int)hash;
        }
    }

    /// <summary>
    /// Makes one vertex of all that export the same, numbering them in the order the triangles
    /// first use them, and drops the triangles that are left with two corners the same. Returns
    /// the triangle list over the new numbers; vertexOf gives a source vertex for each. Only
    /// vertices that a remaining triangle uses are numbered.
    /// </summary>
    private static int[] Weld(
        VuMeshSource source,
        uint[] words,
        int stride,
        out int[] vertexOf,
        out int degenerate)
    {
        if (source.Triangles.Length % 3 != 0)
            throw new VuMeshException($"{source.Triangles.Length} indices do not make whole triangles");
        int count = source.VertexCount;
        // First every vertex to the first source vertex that exports the same...
        var first = new Dictionary<int, int>(new SameWords(words, stride));
        var same = new int[3];
        // ...then those that are left in a triangle to their new numbers.
        var number = new Dictionary<int, int>();
        var representative = new List<int>();
        var triangles = new List<int>(source.Triangles.Length);
        degenerate = 0;
        for (int t = 0; t < source.Triangles.Length; t += 3)
        {
            for (int i = 0; i < 3; ++i)
            {
                int vertex = source.Triangles[t + i];
                if (vertex < 0 || vertex >= count)
                    throw new VuMeshException($"triangle {t / 3} uses vertex {vertex}, and the mesh has {count}");
                if (!first.TryGetValue(vertex, out same[i]))
                {
                    same[i] = vertex;
                    first.Add(vertex, vertex);
                }
            }
            if (same[0] == same[1] || same[1] == same[2] || same[2] == same[0])
            {
                ++degenerate;
                continue;
            }
            for (int i = 0; i < 3; ++i)
            {
                if (!number.TryGetValue(same[i], out int index))
                {
                    index = representative.Count;
                    number.Add(same[i], index);
                    representative.Add(same[i]);
                }
                triangles.Add(index);
            }
        }
        vertexOf = representative.ToArray();
        return triangles.ToArray();
    }

    // --- packets ---

    /// <summary>
    /// Lays the strips end to end into packets of at most packetVertices. A strip that does not
    /// fit goes on in the next packet, which starts with the strip's last two vertices again, not
    /// drawn. Packets hold an even number of vertices, so a vertex keeps the place, even or odd,
    /// that its triangle's winding was written for. What a packet ends with that draws nothing is
    /// left off.
    /// </summary>
    private static List<List<StripVertex>> Pack(
        TriangleStripper stripper,
        List<TrianglePath> paths,
        int packetVertices)
    {
        var packets = new List<List<StripVertex>>();
        var current = new List<StripVertex>(packetVertices);
        var strip = new List<StripVertex>();

        void Flush()
        {
            while (current.Count > 0 && !current[^1].Kick)
                current.RemoveAt(current.Count - 1);
            if (current.Count > 0)
                packets.Add(current);
            current = new List<StripVertex>(packetVertices);
        }

        foreach (TrianglePath path in paths)
        {
            if (packetVertices - current.Count < 3)
                Flush(); // no room for even one triangle
            strip.Clear();
            stripper.Emit(path, current.Count % 2 == 1, strip);
            for (int i = 0; i < strip.Count; ++i)
            {
                if (current.Count == packetVertices)
                {
                    Flush();
                    current.Add(new StripVertex(strip[i - 2].Vertex, false));
                    current.Add(new StripVertex(strip[i - 1].Vertex, false));
                }
                current.Add(strip[i]);
            }
        }
        Flush();
        return packets;
    }

    /// <summary>A triangle as one number, the same for its three rotations and different mirrored.</summary>
    private static (int, int, int) Canonical(
        int a,
        int b,
        int c)
    {
        if (a <= b && a <= c)
            return (a, b, c);
        return b <= c ? (b, c, a) : (c, a, b);
    }

    /// <summary>
    /// Checks the packets against the mesh before anything is written: the triangles they draw,
    /// with the winding their places give them, must be the mesh's triangles, each once.
    /// </summary>
    private static void Verify(
        int[] triangles,
        List<List<StripVertex>> packets)
    {
        var wanted = new List<(int, int, int)>(triangles.Length / 3);
        for (int t = 0; t < triangles.Length; t += 3)
            wanted.Add(Canonical(triangles[t], triangles[t + 1], triangles[t + 2]));
        var drawn = new List<(int, int, int)>(wanted.Count);
        foreach (List<StripVertex> packet in packets)
        {
            for (int i = 0; i < packet.Count; ++i)
            {
                if (!packet[i].Kick)
                    continue;
                if (i < 2)
                    throw new InvalidOperationException("a packet draws from its first two vertices");
                drawn.Add(i % 2 == 0
                    ? Canonical(packet[i - 2].Vertex, packet[i - 1].Vertex, packet[i].Vertex)
                    : Canonical(packet[i - 1].Vertex, packet[i - 2].Vertex, packet[i].Vertex));
            }
        }
        wanted.Sort();
        drawn.Sort();
        if (wanted.Count != drawn.Count)
            throw new InvalidOperationException($"the strips draw {drawn.Count} triangles and the mesh has {wanted.Count}");
        for (int i = 0; i < wanted.Count; ++i)
        {
            if (wanted[i] != drawn[i])
                throw new InvalidOperationException("the strips do not draw the mesh's triangles");
        }
    }

    // --- the file ---

    private static void WriteWord(
        Stream s,
        uint value)
    {
        Span<byte> bytes = stackalloc byte[4];
        for (int i = 0; i < 4; ++i)
            bytes[i] = (byte)(value >> (8 * i));
        s.Write(bytes);
    }

    private static void WriteQword(
        Stream s,
        uint w0,
        uint w1,
        uint w2,
        uint w3)
    {
        WriteWord(s, w0);
        WriteWord(s, w1);
        WriteWord(s, w2);
        WriteWord(s, w3);
    }

    /// <summary>
    /// One packet as it lies in VU1 memory: groups of four vertices, each group the qwords
    /// [x x x x] [y y y y] [z z z z] [kick x4], then [nx x4] [ny x4] [nz x4], then [s x4] [t x4]
    /// for each set of texture coordinates, then (r g b a) for each vertex, for whichever
    /// attributes are kept. The last group is filled out with the last vertex, not drawn.
    /// </summary>
    private static uint[] PacketImage(
        List<StripVertex> packet,
        uint[] words,
        int stride,
        int[] vertexOf,
        VuMeshAttributes attributes,
        int groupQwords)
    {
        int groups = (packet.Count + 3) / 4;
        var image = new uint[groups * groupQwords * 4];
        for (int slot = 0; slot < groups * 4; ++slot)
        {
            bool padding = slot >= packet.Count;
            StripVertex vertex = packet[padding ? packet.Count - 1 : slot];
            int from = vertexOf[vertex.Vertex] * stride;
            int lane = slot % 4;
            int qword = slot / 4 * groupQwords;

            image[(qword + 0) * 4 + lane] = words[from];
            image[(qword + 1) * 4 + lane] = words[from + 1];
            image[(qword + 2) * 4 + lane] = words[from + 2];
            image[(qword + 3) * 4 + lane] = vertex.Kick && !padding ? VuMeshFormat.Kick : VuMeshFormat.NoKick;
            from += 3;
            qword += 4;
            if (attributes.HasFlag(VuMeshAttributes.Normal))
            {
                image[(qword + 0) * 4 + lane] = words[from];
                image[(qword + 1) * 4 + lane] = words[from + 1];
                image[(qword + 2) * 4 + lane] = words[from + 2];
                from += 3;
                qword += 3;
            }
            if (attributes.HasFlag(VuMeshAttributes.TexCoord0))
            {
                image[(qword + 0) * 4 + lane] = words[from];
                image[(qword + 1) * 4 + lane] = words[from + 1];
                from += 2;
                qword += 2;
            }
            if (attributes.HasFlag(VuMeshAttributes.TexCoord1))
            {
                image[(qword + 0) * 4 + lane] = words[from];
                image[(qword + 1) * 4 + lane] = words[from + 1];
                from += 2;
                qword += 2;
            }
            if (attributes.HasFlag(VuMeshAttributes.Color))
            {
                uint rgba = words[from];
                image[(qword + lane) * 4 + 0] = rgba & 0xFF;
                image[(qword + lane) * 4 + 1] = rgba >> 8 & 0xFF;
                image[(qword + lane) * 4 + 2] = rgba >> 16 & 0xFF;
                image[(qword + lane) * 4 + 3] = rgba >> 24;
            }
        }
        return image;
    }

    /// <summary>
    /// The VIF1 stream, cut into DMA packets. Each mesh packet is a qword of four VIFcodes and
    /// then its image: MSCNT to run the microprogram on the packet before (STCYCL in the first
    /// packet's place), ITOP with this packet's vertex count, and in the last word, so that the
    /// image starts on a qword, the UNPACK that writes it to the buffer the VIF is filling. An
    /// image longer than one UNPACK carries goes on behind further UNPACKs. A last MSCNT runs the
    /// last packet. The DMAtags in front hold no addresses, so the file works wherever it is put:
    /// cnt while more follows, ret for the last, each with VIF NOPs in its upper half.
    /// </summary>
    private static void WriteChain(
        Stream chain,
        List<List<StripVertex>> packets,
        uint[] words,
        int stride,
        int[] vertexOf,
        VuMeshAttributes attributes,
        int groupQwords)
    {
        var piece = new MemoryStream();

        void EndPiece(bool last)
        {
            ulong tag = VuMeshFormat.DmaTag((int)(piece.Length / Qword), last ? VuMeshFormat.DmaRet : VuMeshFormat.DmaCnt);
            WriteQword(chain, (uint)tag, (uint)(tag >> 32), VuMeshFormat.VifNop, VuMeshFormat.VifNop);
            piece.WriteTo(chain);
            piece.SetLength(0);
        }

        for (int p = 0; p < packets.Count; ++p)
        {
            uint[] image = PacketImage(packets[p], words, stride, vertexOf, attributes, groupQwords);
            int imageQwords = image.Length / 4;
            int unpacks = (imageQwords + VuMeshFormat.MaxUnpackQwords - 1) / VuMeshFormat.MaxUnpackQwords;
            // The last MSCNT has to fit behind the last packet as well.
            int room = p + 1 == packets.Count ? 1 : 0;
            if (piece.Length / Qword + imageQwords + unpacks + room > VuMeshFormat.MaxTagQwords)
                EndPiece(false);

            for (int start = 0; start < imageQwords; start += VuMeshFormat.MaxUnpackQwords)
            {
                int count = Math.Min(VuMeshFormat.MaxUnpackQwords, imageQwords - start);
                uint unpack = VuMeshFormat.VifUnpackV4_32(start, count);
                if (start > 0)
                    WriteQword(piece, VuMeshFormat.VifNop, VuMeshFormat.VifNop, VuMeshFormat.VifNop, unpack);
                else
                    WriteQword(piece, p == 0 ? VuMeshFormat.VifStcycl11 : VuMeshFormat.VifMscnt, VuMeshFormat.VifItop(packets[p].Count), VuMeshFormat.VifNop, unpack);
                for (int i = start * 4; i < (start + count) * 4; ++i)
                    WriteWord(piece, image[i]);
            }
        }
        WriteQword(piece, VuMeshFormat.VifMscnt, VuMeshFormat.VifNop, VuMeshFormat.VifNop, VuMeshFormat.VifNop);
        EndPiece(true);
    }

    /// <summary>
    /// The box round the vertices in use, as two points (x y z 1), and a sphere round them
    /// (x y z radius) centred on the box.
    /// </summary>
    private static void Bounds(
        uint[] words,
        int stride,
        int[] vertexOf,
        out float[] min,
        out float[] max,
        out float[] sphere)
    {
        min = new[] { float.MaxValue, float.MaxValue, float.MaxValue, 1f };
        max = new[] { float.MinValue, float.MinValue, float.MinValue, 1f };
        foreach (int vertex in vertexOf)
        {
            for (int i = 0; i < 3; ++i)
            {
                float value = BitConverter.UInt32BitsToSingle(words[vertex * stride + i]);
                min[i] = Math.Min(min[i], value);
                max[i] = Math.Max(max[i], value);
            }
        }
        // The centre as the file holds it, so that the radius is measured from where it will be read.
        var centre = new float[3];
        for (int i = 0; i < 3; ++i)
            centre[i] = (float)(((double)min[i] + max[i]) / 2);
        double furthest = 0;
        foreach (int vertex in vertexOf)
        {
            double squared = 0;
            for (int i = 0; i < 3; ++i)
            {
                double d = (double)BitConverter.UInt32BitsToSingle(words[vertex * stride + i]) - centre[i];
                squared += d * d;
            }
            furthest = Math.Max(furthest, squared);
        }
        // Rounded up, so that no vertex is outside by the last bit.
        float radius = MathF.BitIncrement((float)Math.Sqrt(furthest));
        sphere = new[] { centre[0], centre[1], centre[2], radius };
    }
}
