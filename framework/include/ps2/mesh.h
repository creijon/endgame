// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#pragma once

#include "ps2/debug.h"
#include "ps2/hw.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace endgame {

// The .vum format: a mesh as the Godot project exports it (tools/godot, the addons/endgame plugin,
// one VuMeshExport resource per mesh), ready for VIF1 and a VU1 microprogram with nothing left to
// do on the EE. This comment is the format's reference. The exporter is Vu/VuMeshEncoder.cs, and
// tests/vum.py reads the files back on the host by walking them as the hardware would.
//
// A file is a header (VuMeshHeader below, 80 bytes, little endian) and then, at chainOffset, a DMA
// chain for VIF1.
//
// THE VERTICES. The mesh is triangle strips, cut into packets of at most packetVertices vertices.
// A packet lies in VU memory as groups of four vertices, the last group filled out with copies of
// the packet's last vertex. Every group is groupQwords qwords, all 32-bit fields:
//
//     [x0 x1 x2 x3] [y0 y1 y2 y3] [z0 z1 z2 z3]     positions, floats, swizzled
//     [k0 k1 k2 k3]                                 kick words, see below
//     [nx0 nx1 nx2 nx3] [ny0 ..] [nz0 ..]           with normal: unit normals, swizzled
//     [s0 s1 s2 s3] [t0 t1 t2 t3]                   with texCoord0: floats, swizzled
//     [s0 s1 s2 s3] [t0 t1 t2 t3]                   with texCoord1
//     (r g b a) for each of the four vertices       with color: integers, r g b 0..255 and
//                                                   a 0..0x80, which is the GS's 1.0
//
// so 4 qwords, plus 3 for normals, 2 for each set of texture coordinates and 4 for colours.
// Positions, normals and texture coordinates are Godot's: y up, right-handed, (0, 0) the top left
// of a picture. Nothing a microprogram can make for itself is stored: the 1 that the perspective
// divide turns into Q, for one, belongs in a register it sets once.
//
// A vertex's kick word says whether the GS draws a triangle when the vertex arrives: KICK (0) if
// so, NO_KICK for the first two vertices of a strip, for a vertex repeated to turn a strip, and
// for padding. It is made to become the fourth word of the vertex's XYZ2 whichever way a
// microprogram finds cheapest, bit 15 of that word being ADC, which stops the drawing kick (EE
// p.154): as an integer its low sixteen bits are 0x8000 (ILW, then ISW or MFIR), and as a float it
// is 32896.0, which FTOI0 makes 0x8080. A microprogram that culls or clips adds its own reasons.
//
// WINDING. Front faces are clockwise as seen, as they are in Godot. A strip's triangles alternate,
// and the rule goes by a vertex's place in its packet: the triangle completed by vertex i is
// (v[i-2], v[i-1], v[i]) when i is even and (v[i-1], v[i-2], v[i]) when i is odd. Since a group is
// four vertices, that makes the sign of a facing test a constant per lane: lanes 0 and 2 one way,
// lanes 1 and 3 the other. A strip continued from the packet before starts with its last two
// vertices again, not drawn.
//
// THE CHAIN. One DMA packet or more, each a DMAtag and its data: cnt while another follows, ret
// for the last (EE p.59-60). No tag holds an address, so a file works wherever it is loaded, on a
// 16-byte boundary. A frame's chain draws the mesh with a call tag whose address is chain(); the
// ret comes back to the qword after the caller's packet. Sent by itself, the ret ends the
// transfer. Each tag's upper half is two VIF NOPs, for a channel with TTE on.
//
// The VIF data, for each packet of the mesh:
//
//     [STCYCL 1,1 | MSCNT] [ITOP n] [NOP] [UNPACK V4-32, TOPS + 0, up to 256 qwords]
//     the packet, qword for qword as above
//     [NOP] [NOP] [NOP] [UNPACK V4-32, TOPS + 256], more of the packet, and so on if it is longer
//
// and after the last packet [MSCNT] [NOP] [NOP] [NOP]. The first packet has the STCYCL where the
// others have an MSCNT, which runs the microprogram on the packet before: the VIF can then fill
// the other buffer while the VU works (EE p.99-101). n is the packet's vertex count, 3 to
// packetVertices, padding not counted.
//
// WHAT THE RENDERER DOES before it calls the chain: sets BASE and OFFSET for two buffers of at
// least packetQwords each; loads its microprogram and starts it once (MSCAL or MSCALF), so that it
// has done its setting up and stopped where it wants each packet to find it (--cont in VCL); and
// leaves the VIF's MODE at 0. The microprogram then, each time it is continued, has the vertex
// count in XITOP and the packet's address in XTOP, and must stop again when it has drawn it. It
// has to alternate its output between two buffers of its own as well: an MSCNT waits for the
// microprogram, not for the GIF to finish with what the last XGKICK sent (EE p.115).
struct VuMeshHeader
{
    char magic[4];           // "VUMS"
    uint16_t version;        // 1
    uint16_t chainOffset;    // from the start of the file, in bytes; a multiple of 16
    uint32_t chainQwords;    // length of the chain, tags included
    uint16_t attributes;     // VuMesh::Attribute bits
    uint16_t groupQwords;    // VU memory a group of four vertices takes
    uint16_t packetVertices; // the most vertices in a packet, a multiple of four
    uint16_t packetQwords;   // the most VU memory a packet takes: packetVertices / 4 * groupQwords
    uint32_t packetCount;    // how many times the chain runs the microprogram
    uint32_t vertexCount;    // strip vertices in all the packets, padding not counted
    uint32_t triangleCount;  // triangles drawn
    float boundsMin[4];      // x y z 1: the box round the mesh
    float boundsMax[4];      // x y z 1
    float sphere[4];         // x y z radius: a sphere round the mesh, centred on the box
};
static_assert(
    sizeof(VuMeshHeader) == 80,
    "the .vum header is 80 bytes");
constexpr bool vumHeaderLayoutIsTheExporters =
    offsetof(VuMeshHeader, chainQwords) == 8 && offsetof(VuMeshHeader, attributes) == 12 &&
    offsetof(VuMeshHeader, packetCount) == 20 && offsetof(VuMeshHeader, boundsMin) == 32 &&
    offsetof(VuMeshHeader, sphere) == 64;
static_assert(
    vumHeaderLayoutIsTheExporters,
    "the .vum header layout is the exporter's <4sHHIHHHHIII4f4f4f");

// A .vum file in memory, qword aligned (embedded with .incbin behind an aligned label, like the
// textures). Checks the header and hands out its fields and the chain.
class VuMesh
{
public:
    enum Attribute : uint16_t
    {
        position = 1 << 0, // always there
        normal = 1 << 1,
        texCoord0 = 1 << 2,
        texCoord1 = 1 << 3,
        color = 1 << 4,
    };

    // The kick words. NO_KICK has ADC, bit 15, set both as it is and after FTOI0.
    static constexpr uint32_t KICK = 0;
    static constexpr uint32_t NO_KICK = 0x47008000;

    // VU memory a group of four vertices takes with these attributes.
    static constexpr uint32_t groupQwordsFor(uint32_t attributes)
    {
        return 4 + (attributes & normal ? 3 : 0) + (attributes & texCoord0 ? 2 : 0) + (attributes & texCoord1 ? 2 : 0) +
               (attributes & color ? 4 : 0);
    }

    explicit VuMesh(const void *file)
        : m_file(static_cast<const uint8_t *>(file))
    {
        PS2_ASSERT((reinterpret_cast<uintptr_t>(file) & 15) == 0);
        std::memcpy(&m_header, file, sizeof m_header);
        PS2_ASSERT(std::memcmp(m_header.magic, "VUMS", 4) == 0);
        PS2_ASSERT(m_header.version == 1);
        PS2_ASSERT(m_header.chainOffset % 16 == 0 && m_header.chainQwords > 0);
        PS2_ASSERT((m_header.attributes & position) != 0);
        PS2_ASSERT(m_header.groupQwords == groupQwordsFor(m_header.attributes));
        PS2_ASSERT(m_header.packetVertices % 4 == 0);
        PS2_ASSERT(m_header.packetQwords == m_header.packetVertices / 4u * m_header.groupQwords);
    }

    const VuMeshHeader &header() const { return m_header; }
    uint32_t attributes() const { return m_header.attributes; }
    bool has(Attribute attribute) const { return (m_header.attributes & attribute) != 0; }
    uint32_t groupQwords() const { return m_header.groupQwords; }
    uint32_t packetVertices() const { return m_header.packetVertices; }
    uint32_t packetQwords() const { return m_header.packetQwords; }
    uint32_t packetCount() const { return m_header.packetCount; }
    uint32_t vertexCount() const { return m_header.vertexCount; }
    uint32_t triangleCount() const { return m_header.triangleCount; }

    // The chain's first DMAtag: what a call tag points at.
    const Qword *chain() const { return reinterpret_cast<const Qword *>(m_file + m_header.chainOffset); }
    uint32_t chainQwords() const { return m_header.chainQwords; }

private:
    const uint8_t *m_file;
    VuMeshHeader m_header;
};

} // namespace endgame
