// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

using System;

namespace Endgame.Vu;

/// <summary>
/// The vertex attributes a .ems file carries, as the bits of its header's attributes field. The
/// position is in every file; the others are chosen when the mesh is exported.
/// </summary>
[Flags]
public enum EgMeshAttributes : ushort
{
    Position = 1 << 0,
    Normal = 1 << 1,
    ST0 = 1 << 2,
    ST1 = 1 << 3,
    Color = 1 << 4,
}

/// <summary>
/// The numbers of the .ems format, which endgame/graphics/include/graphics/mesh.h documents in full and
/// reads on the PS2: the header, and how a group of four vertices lies in VU1 memory.
/// </summary>
public static class EgMeshFormat
{
    public const int HeaderSize = 80;
    /// <summary>
    /// 3 since colours are 4 bytes a vertex in the chain, UNPACK V4-8 ([t109]); 2 had them as V4-32.
    /// 2 since positions and normals are in endgame's axes, z up ([t107]); 1 had Godot's.
    /// </summary>
    public const ushort Version = 3;

    /// <summary>VU1 data memory, in qwords: no packet can take more.</summary>
    public const int VuMemQwords = 1024;

    /// <summary>ITOP carries a packet's vertex count in ten bits, and packets are whole groups of four.</summary>
    public const int MaxPacketVertices = 1020;

    /// <summary>One UNPACK writes at most this many qwords (its NUM field is eight bits, 0 meaning 256).</summary>
    public const int MaxUnpackQwords = 256;

    /// <summary>A DMAtag's QWC is sixteen bits.</summary>
    public const int MaxTagQwords = 0xFFFF;

    /// <summary>A vertex's kick word when the vertex completes a triangle to be drawn.</summary>
    public const uint Kick = 0;

    /// <summary>
    /// A vertex's kick word when nothing is drawn at it: the first two vertices of a strip, the
    /// repeated vertex that turns one, and the padding of a packet's last group. It goes into the
    /// fourth word of the vertex's XYZ2, where bit 15 is ADC (EE p.154), and is chosen to get
    /// there either way: as an integer its low sixteen bits are 0x8000 (ILW, then ISW or MFIR), and
    /// as a float it is 32896.0, which FTOI0 turns into 0x8080.
    /// </summary>
    public const uint NoKick = 0x47008000;

    // VIFcodes (EE p.87, p.123): CMD in bits 30:24, NUM in 23:16, IMMEDIATE in 15:0.
    public const uint VifNop = 0x00000000;
    public const uint VifStcycl11 = 0x01000101; // CL 1, WL 1: every qword read is written

    /// <summary>STCYCL: write WL qwords, then skip CL - WL (CL in bits 7:0, WL in 15:8).</summary>
    public static uint VifStcycl(
        int cycleLength,
        int writeLength)
    {
        return 0x01000000u | (uint)(writeLength & 0xFF) << 8 | (uint)(cycleLength & 0xFF);
    }
    public const uint VifMscnt = 0x17000000;

    /// <summary>ITOP: the value the microprogram reads with XITOP once it is next started.</summary>
    public static uint VifItop(int value) => 0x04000000u | (uint)(value & 0x3FF);

    /// <summary>UNPACK V4-32 of count qwords to TOPS + address (FLG set), the buffer the VIF is filling.</summary>
    public static uint VifUnpackV4_32(
        int address,
        int count)
    {
        return 0x6C000000u | (uint)(count & 0xFF) << 16 | 0x8000u | (uint)(address & 0x3FF);
    }

    /// <summary>
    /// UNPACK V4-8, unsigned (USN), of count qwords to TOPS + address (FLG set): four bytes of data
    /// a qword, each widened to a word.
    /// </summary>
    public static uint VifUnpackV4_8(
        int address,
        int count)
    {
        return 0x6E000000u | (uint)(count & 0xFF) << 16 | 0x8000u | 0x4000u | (uint)(address & 0x3FF);
    }

    // DMAtag ids (EE p.59): the data follows the tag for both; cnt goes on to the tag after the
    // data, ret goes back to whoever called, or ends the transfer when nobody did.
    public const int DmaCnt = 1;
    public const int DmaRet = 6;

    /// <summary>The low 64 bits of a DMAtag with no address: QWC in 15:0, ID in 30:28.</summary>
    public static ulong DmaTag(
        int qwords,
        int id)
    {
        return (ulong)(uint)(qwords & 0xFFFF) | (ulong)(uint)(id & 7) << 28;
    }

    /// <summary>Qwords of VU1 memory one group of four vertices takes with these attributes.</summary>
    public static int GroupQwords(EgMeshAttributes attributes)
    {
        int qwords = 4; // x, y, z, kick
        if (attributes.HasFlag(EgMeshAttributes.Normal))
            qwords += 3; // nx, ny, nz
        if (attributes.HasFlag(EgMeshAttributes.ST0))
            qwords += 2; // s, t
        if (attributes.HasFlag(EgMeshAttributes.ST1))
            qwords += 2;
        if (attributes.HasFlag(EgMeshAttributes.Color))
            qwords += 4; // (r g b a) per vertex
        return qwords;
    }

    /// <summary>The attributes as words, for messages: "position, normal".</summary>
    public static string Describe(EgMeshAttributes attributes)
    {
        string text = "position";
        if (attributes.HasFlag(EgMeshAttributes.Normal))
            text += ", normal";
        if (attributes.HasFlag(EgMeshAttributes.ST0))
            text += ", ST0";
        if (attributes.HasFlag(EgMeshAttributes.ST1))
            text += ", ST1";
        if (attributes.HasFlag(EgMeshAttributes.Color))
            text += ", color";
        return text;
    }
}
