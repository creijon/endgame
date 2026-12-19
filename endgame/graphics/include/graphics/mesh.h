// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#pragma once

#include "core/debug.h"
#include "graphics/hw.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace eg::graphics {

// .ems is the Godot exporter’s mesh format: an 80-byte little-endian MeshHeader followed at
// chainOffset by VIF1 data for a VU1 microprogram. Meshes are triangle strips split into packets.
//
// Each packet stores vertices in groups of four, with the final group padded by copies of its last
// vertex. Attributes are component-major and swizzled across each group.  A group uses 3 qwords
// for positions and 1 for kick flags, plus 3 for normals, 2 per texture-coordinate set, and 4 for
// colors. Texture coordinates use Godot's top-left origin.

//     [x0 x1 x2 x3] [y0 y1 y2 y3] [z0 z1 z2 z3]     positions, floats, swizzled
//     [k0 k1 k2 k3]                                 kick words, see below
//     [nx0 nx1 nx2 nx3] [ny0 ..] [nz0 ..]           with normal: unit normals, swizzled
//     [s0 s1 s2 s3] [t0 t1 t2 t3]                   with st0: floats, swizzled
//     [s0 s1 s2 s3] [t0 t1 t2 t3]                   with st1
//     (r g b a) for each of the four vertices       with color: integers, r g b 0..255 and
//                                                   a 0..0x80, which is the GS's 1.0
//
// Positions and normals use endgame's right-handed, z-up coordinates. Front faces are clockwise,
// matching Godot; strip triangle winding alternates by vertex, and continued strips repeat their
// previous two vertices without drawing them.
//
// For each packet, VIF1 sets the vertex count with ITOP and UNPACKs the packet into VU memory.
// MSCNT continues the VU1 microprogram between packets; the final MSCNT starts its last run. The
// count excludes padding. See the renderer and exporter for implementation details.
// - Without color: one block of V4-32 data, CL 1, WL 1.
// - With color ([t109]): the colours are 4 bytes a vertex in the chain, V4-8 unsigned. Skipping
//   write (STCYCL) puts them where the layout above has them:
//   - V4-32, CL groupQwords, WL groupQwords - 4: everything but the colours;
//   - V4-8, CL groupQwords, WL 4, from qword groupQwords - 4: the colours;
//   - the chain's last qword sets CL 1, WL 1 again.
struct MeshHeader
{
    char magic[4];           // "VUMS"
    uint16_t version;        // 3: 2 had colours as V4-32, 1 positions and normals in Godot's axes
    uint16_t chainOffset;    // from the start of the file, in bytes; a multiple of 16
    uint32_t chainQwords;    // length of the chain, tags included
    uint16_t attributes;     // Mesh::Attribute bits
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
    sizeof(MeshHeader) == 80,
    "the .ems header is 80 bytes");
constexpr bool meshHeaderLayoutIsTheExporters =
    offsetof(MeshHeader, chainQwords) == 8 && offsetof(MeshHeader, attributes) == 12 &&
    offsetof(MeshHeader, packetCount) == 20 && offsetof(MeshHeader, boundsMin) == 32 &&
    offsetof(MeshHeader, sphere) == 64;
static_assert(
    meshHeaderLayoutIsTheExporters,
    "the .ems header layout is the exporter's <4sHHIHHHHIII4f4f4f");

// A .ems file in memory, qword aligned (embedded with .incbin behind an aligned label, like the
// textures). Checks the header and hands out its fields and the chain.
class Mesh
{
public:
    enum Attribute : uint16_t
    {
        position = 1 << 0, // always there
        normal = 1 << 1,
        st0 = 1 << 2,
        st1 = 1 << 3,
        color = 1 << 4,
    };

    // The version of the format this reads, and no other: a file of version 1 has its positions
    // and normals in Godot's axes and would be drawn lying on its side; version 2 has colours that
    // VIF1 would read as V4-32.
    static constexpr uint16_t VERSION = 3;

    // The kick words. NO_KICK has ADC, bit 15, set both as it is and after FTOI0.
    static constexpr uint32_t KICK = 0;
    static constexpr uint32_t NO_KICK = 0x47008000;

    // VU memory a group of four vertices takes with these attributes.
    static constexpr uint32_t groupQwordsFor(uint32_t attributes)
    {
        return 4 + (attributes & normal ? 3 : 0) + (attributes & st0 ? 2 : 0) + (attributes & st1 ? 2 : 0) +
               (attributes & color ? 4 : 0);
    }

    explicit Mesh(const void *file)
        : m_file(static_cast<const uint8_t *>(file))
    {
        EG_ASSERT((reinterpret_cast<uintptr_t>(file) & 15) == 0);
        std::memcpy(&m_header, file, sizeof m_header);
        EG_ASSERT(std::memcmp(m_header.magic, "VUMS", 4) == 0);
        EG_ASSERT(m_header.version == VERSION);
        EG_ASSERT(m_header.chainOffset % 16 == 0 && m_header.chainQwords > 0);
        EG_ASSERT((m_header.attributes & position) != 0);
        EG_ASSERT(m_header.groupQwords == groupQwordsFor(m_header.attributes));
        EG_ASSERT(m_header.packetVertices % 4 == 0);
        EG_ASSERT(m_header.packetQwords == m_header.packetVertices / 4u * m_header.groupQwords);
    }

    const MeshHeader &header() const { return m_header; }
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
    MeshHeader m_header;
};

} // namespace eg::graphics
