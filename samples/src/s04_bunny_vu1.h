// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// The EE's side of s04_bunny_vu1.vcl, the microprogram that transforms and lights a .vum mesh:
// where things are in VU1's memory, the constants the microprogram reads once a frame, and the
// VIF1 codes that draw a mesh with it. s04_bunny.cpp draws with it; tests/ee_bunny.cpp runs the
// same codes and compares what the microprogram wrote with tests/bunny_model.h.

#pragma once

#include "eg/core/debug.h"
#include "eg/core/math.h"
#include "eg/graphics/frame_state.h"
#include "eg/graphics/hw.h"
#include "eg/graphics/mesh.h"

#include <cstdint>

extern "C" {
// The microprogram: openvcl schedules s04_bunny_vu1.vcl and dvp-as assembles the result.
extern uint64_t bunny_vu1_CodeStart[];
extern uint64_t bunny_vu1_CodeEnd[];
}

namespace bunny_vu1 {

// VU1's memory, in qwords. The constants are at the bottom, where the microprogram reads them by
// address. The VIF's two buffers follow, at BASE and BASE + OFFSET: in each a packet of the mesh
// as the VIF unpacks it and, behind that, the GS packet the microprogram makes of it, a GIFtag and
// an RGBAQ and an XYZ2 for every vertex.
constexpr uint32_t VU_MEMORY_QWORDS = 1024;
constexpr uint32_t PROGRAM_START = 0; // an instruction index
constexpr uint32_t CONSTANTS = 0;
constexpr uint32_t CONSTANT_QWORDS = 12;
constexpr uint32_t BUFFERS = 16;
constexpr uint32_t OUTPUT_QWORDS_PER_VERTEX = 2;

// What the microprogram does to a mesh's vertices needs positions and normals and nothing else.
constexpr uint32_t ATTRIBUTES = eg::graphics::VuMesh::position | eg::graphics::VuMesh::normal;

// The highlight's exponent is the microprogram's four squarings.
constexpr int SHININESS = 16;

// One of the two buffers for a mesh: its largest packet, and the GS packet made of it.
inline uint32_t bufferQwords(const eg::graphics::VuMesh &mesh)
{
    return mesh.packetQwords() + 1 + OUTPUT_QWORDS_PER_VERTEX * mesh.packetVertices();
}

// Whether the microprogram can draw the mesh: the attributes it reads, and room for both buffers.
inline bool draws(const eg::graphics::VuMesh &mesh)
{
    return mesh.attributes() == ATTRIBUTES && BUFFERS + 2 * bufferQwords(mesh) <= VU_MEMORY_QWORDS;
}

// One directional light on one material, the two already multiplied together. The directions are
// unit vectors in the mesh's own space, since that is where the microprogram lights: a mesh that is
// turned by its matrix has its light and viewer turned the other way. The colours are in GS units,
// 0 to 255, and their sum may not pass 255 in any channel, because nothing clamps it.
struct Lighting
{
    eg::Vec3 toLight;
    eg::Vec3 toViewer; // the viewer is taken to be far away: one direction for the whole mesh
    float ambient[3];  // what a vertex turned away from the light gets
    float diffuse[3];  // added in full where the surface faces the light
    float specular[3]; // added in full at the centre of the highlight
    float gate = 8.0f; // r.v is held under gate * (n.l), so the highlight fades out where
                       // the surface turns away from the light and is gone on the far side
};

// The constants as they lie in VU memory from CONSTANTS up, a qword a line. s04_bunny_vu1.vcl has
// the same list at its top and the qword numbers in its lq and ilw instructions.
struct Constants
{
    eg::Mat4 objectToGs;        //  0..3  object space to GS primitive space, Z a sixteenth of the GS's
    float toLight[4];           //  4     x y z, and the gate
    float toViewer2[4];         //  5     twice the vector to the viewer: x y z, 0
    float lightDotViewer[4];    //  6     toLight . toViewer in all four
    float ambient[4];           //  7     r g b, and 128: the alpha every vertex gets, the GS's 1.0
    float diffuse[4];           //  8     r g b 0
    float specular[4];          //  9     r g b 0
    eg::graphics::Qword gifTag; // 10     the microprogram puts NLOOP and EOP into the first word
    uint32_t outputOffset;      // 11     x: from the start of a buffer to the GS packet in it
    uint32_t endOfPacket;       //        y: 0x8000, EOP as the microprogram ORs it into NLOOP
    uint32_t unused[2];
};
static_assert(
    sizeof(Constants) == CONSTANT_QWORDS * 16 && alignof(Constants) == 16,
    "the constants are twelve qwords");

// The GIFtag of every packet: a Gouraud-shaded triangle strip, RGBAQ and XYZ2 for each vertex.
constexpr eg::graphics::Qword gifTag(uint32_t vertices)
{
    using namespace eg;
    using namespace eg::graphics;
    return gif::tag(
        vertices, true, true, gs::prim(gs::Prim::triangleStrip, true), gif::Flg::packed, OUTPUT_QWORDS_PER_VERTEX,
        gif::regs(gif::RGBAQ, gif::XYZ2));
}

// objectToGs takes the mesh's space to GS primitive space as gsViewport() defines it, with the full
// zMax: the sixteenth is taken off here.
inline Constants makeConstants(
    const eg::Mat4 &objectToGs,
    const Lighting &lighting,
    const eg::graphics::VuMesh &mesh)
{
    Constants c{};
    c.objectToGs = objectToGs;
    for (int column = 0; column < 4; ++column)
        c.objectToGs.m[column][2] *= 1.0f / 16.0f; // one FTOI4 then converts X, Y and Z
    const eg::Vec3 &l = lighting.toLight;
    const eg::Vec3 &v = lighting.toViewer;
    const float lightDotViewer = dot(l, v);
    for (int i = 0; i < 3; ++i)
    {
        EG_ASSERT(lighting.ambient[i] >= 0 && lighting.diffuse[i] >= 0 && lighting.specular[i] >= 0);
        EG_ASSERT(lighting.ambient[i] + lighting.diffuse[i] + lighting.specular[i] <= 255.0f);
        c.ambient[i] = lighting.ambient[i];
        c.diffuse[i] = lighting.diffuse[i];
        c.specular[i] = lighting.specular[i];
        c.lightDotViewer[i] = lightDotViewer;
    }
    c.lightDotViewer[3] = lightDotViewer;
    c.ambient[3] = 128.0f;
    c.toLight[0] = l.x, c.toLight[1] = l.y, c.toLight[2] = l.z, c.toLight[3] = lighting.gate;
    c.toViewer2[0] = 2.0f * v.x, c.toViewer2[1] = 2.0f * v.y, c.toViewer2[2] = 2.0f * v.z;
    c.gifTag = gifTag(0);
    c.outputOffset = mesh.packetQwords();
    c.endOfPacket = 0x8000;
    return c;
}

// Draws the mesh: writes the VIF1 codes into the frame that set up the two buffers, send the
// constants and start the microprogram, which loads them and stops, and then has the frame call
// the mesh's own chain, whose MSCNTs continue the microprogram a packet at a time (mesh.h).
//
// The FLUSHE waits for the microprogram to stop, which matters when it is still at work on the
// mesh drawn before this one: UNPACK waits for nothing, and the constants would change under it.
// What follows this in the frame must wait in its turn, with FLUSH, before it sends the GS
// anything that should come after the mesh, the frame's FINISH for one: the last packet is still
// being transformed and sent when the chain returns.
inline void draw(
    eg::graphics::FrameState &frame,
    const eg::graphics::VuMesh &mesh,
    const Constants &constants)
{
    using namespace eg;
    using namespace eg::graphics;
    EG_ASSERT(draws(mesh));
    Packet &p = frame.packet();
    p.vif(vif::flushe());
    p.vif(vif::base(BUFFERS));
    p.vif(vif::offset(bufferQwords(mesh)));
    p.vif(vif::stcycl(1, 1));
    p.vif(vif::unpackV4_32(CONSTANTS, CONSTANT_QWORDS, false));
    p.words(reinterpret_cast<const uint32_t *>(&constants), CONSTANT_QWORDS * 4);
    p.vif(vif::mscal(PROGRAM_START));
    frame.call(mesh.chain());
}

} // namespace bunny_vu1
