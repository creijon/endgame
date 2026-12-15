// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// The EE's side of s02_clipping_vu1.vcl, the microprogram that draws a .vum mesh with vertex
// colours, leaves out the triangles the GS cannot be given and cuts the ones that cross the near
// plane: where things are in VU1's memory,
// clip space and the guard band, the constants the microprogram reads once a frame, and the VIF1
// codes that draw a mesh with it. s02_clipping.cpp draws with it; tests/ee_clipping.cpp runs the
// same codes and compares what the microprogram wrote with tests/clipping_model.h.

#pragma once

#include "eg/core/debug.h"
#include "eg/core/math.h"
#include "eg/graphics/frame_state.h"
#include "eg/graphics/hw.h"
#include "eg/graphics/mesh.h"
#include "eg/graphics/presenter.h"

#include <cstdint>

extern "C" {
// The microprogram: openvcl schedules s02_clipping_vu1.vcl and dvp-as assembles the result.
extern uint64_t clipping_vu1_CodeStart[];
extern uint64_t clipping_vu1_CodeEnd[];
}

namespace clipping_vu1 {

// VU1's memory, in qwords: the constants at the bottom, then the VIF's two buffers at BASE and
// BASE + OFFSET, in each a packet of the mesh as the VIF unpacks it and, behind that, the GS packet
// the microprogram makes of it, a GIFtag and an RGBAQ and an XYZ2 for every vertex. Above the
// second buffer are the clipper's two fan buffers, each a GIFtag and the three or four vertices of
// one cut triangle; two, because the GIF may still be reading one fan while the next is made.
constexpr uint32_t VU_MEMORY_QWORDS = 1024;
constexpr uint32_t PROGRAM_START = 0; // an instruction index
constexpr uint32_t CONSTANTS = 0;
constexpr uint32_t CONSTANT_QWORDS = 9;
constexpr uint32_t BUFFERS = 16;
constexpr uint32_t OUTPUT_QWORDS_PER_VERTEX = 2;
constexpr uint32_t FAN_VERTICES = 4; // a triangle cut by one plane has at most four corners
constexpr uint32_t FAN_QWORDS = 1 + OUTPUT_QWORDS_PER_VERTEX * FAN_VERTICES;
constexpr uint32_t FAN_BUFFERS = 2;

// The microprogram reads positions and colours and nothing else.
constexpr uint32_t ATTRIBUTES = eg::graphics::VuMesh::position | eg::graphics::VuMesh::color;

// 2^24: exact in a float, and leaves the 32-bit Z buffer room.
constexpr float Z_MAX = 16777216.0f;

// THE GUARD BAND. The clip volume's sides are not the screen's edges but a rectangle this many
// times the screen's width and height, about the same centre. A triangle that is wholly outside
// one side of it is not drawn; one that is partly inside goes to the GS whole, and the GS's
// scissor, which stays at the frame buffer's own size, cuts off what is not on the screen. So only
// the near plane needs triangles cut in two, and nothing that can be seen is ever thrown away for
// having a corner off the screen. 2 is what the ticket asks for.
constexpr float GUARD_BAND = 2.0f;

// What the guard band costs: the GS takes X and Y as 12.4 numbers, 0 to 4095.9375, with the
// screen's centre at 2048, so a vertex further than this many pixels from the centre comes out on
// the wrong side of the screen. Nothing clamps it.
constexpr float GS_REACH = 2047.0f;

// How far from the screen's centre, in pixels along one axis, a vertex of a drawn triangle can be.
//
//   longestEdge   the longest edge of any triangle in the mesh, in eye space (so after the model's
//                 own scale, if it has one)
//   near          the near plane's distance
//   scale         the projection's scale on the axis, m[0][0] or m[1][1]
//   halfExtent    half the screen's width or height in pixels
//
// A triangle that is drawn has no vertex nearer than the near plane, and at least one vertex B
// inside each side plane of the guard band. With g the plane's slope in eye space, x = g w, any
// other vertex A has x_A <= x_B + L <= g w_B + L <= g (w_A + L) + L, so
//     x_A / w_A <= g + (1 + g) L / near
// and in pixels, where the guard band's edge is at GUARD_BAND * halfExtent and g * scale is
// GUARD_BAND, that is the line below. The clipper keeps to it: it only makes
// vertices inside triangles that are already there, and none nearer than the near plane.
constexpr float guardBandReach(
    float longestEdge,
    float near,
    float scale,
    float halfExtent)
{
    return GUARD_BAND * halfExtent + halfExtent * (scale + GUARD_BAND) * longestEdge / near;
}

// Whether every vertex the microprogram sends for drawing stays inside the GS's coordinate range,
// for a mesh whose triangles have no edge longer than longestEdge.
constexpr bool guardBandHolds(
    float longestEdge,
    float near,
    const eg::Mat4 &projection,
    eg::graphics::Extent extent)
{
    return guardBandReach(longestEdge, near, projection.m[0][0], (float)extent.width * 0.5f) <= GS_REACH &&
           guardBandReach(longestEdge, near, projection.m[1][1], (float)extent.height * 0.5f) <= GS_REACH;
}

// One of the two buffers for a mesh: its largest packet, and the GS packet made of it.
inline uint32_t bufferQwords(const eg::graphics::VuMesh &mesh)
{
    return mesh.packetQwords() + 1 + OUTPUT_QWORDS_PER_VERTEX * mesh.packetVertices();
}

// Where fan buffer 0 or 1 is: above the VIF's two buffers.
inline uint32_t fanBuffer(
    const eg::graphics::VuMesh &mesh,
    uint32_t index)
{
    return BUFFERS + 2 * bufferQwords(mesh) + index * FAN_QWORDS;
}

// Whether the microprogram can draw the mesh: the attributes it reads, and room for the buffers.
inline bool draws(const eg::graphics::VuMesh &mesh)
{
    return mesh.attributes() == ATTRIBUTES && fanBuffer(mesh, FAN_BUFFERS) <= VU_MEMORY_QWORDS;
}

// The constants as they lie in VU memory from CONSTANTS up, a qword a line. s02_clipping_vu1.vcl
// has the same list at its top and the qword numbers in its lq and ilw instructions.
struct Constants
{
    eg::Mat4 objectToClip;      // 0..3  object space to clip space: inside is -w <= x, y, z <= w
    float gsScale[4];           // 4     clip space to GS primitive space: x y z scaled by this,
    float gsOffset[4];          // 5     plus w times this; Z a sixteenth of the GS's
    eg::graphics::Qword gifTag; // 6     the microprogram puts NLOOP and EOP into the first word
    uint32_t outputOffset;      // 7     x: from the start of a buffer to the GS packet in it
    uint32_t endOfPacket;       //       y: 0x8000, EOP as the microprogram ORs it into NLOOP
    uint32_t fanAddress;        //       z: the fan buffer the next fan goes to; the microprogram
                                //          changes it after every fan
    uint32_t fanAddresses;      //       w: the two fan buffers' addresses added together
    eg::graphics::Qword fanTag; // 8     as gifTag, for a fan
};
static_assert(
    sizeof(Constants) == CONSTANT_QWORDS * 16 && alignof(Constants) == 16,
    "the constants are nine qwords");

// The GIFtag of every packet: a Gouraud-shaded triangle strip, RGBAQ and XYZ2 for each vertex.
constexpr eg::graphics::Qword gifTag(uint32_t vertices)
{
    using namespace eg;
    using namespace eg::graphics;
    return gif::tag(
        vertices, true, true, gs::prim(gs::Prim::triangleStrip, true), gif::Flg::packed, OUTPUT_QWORDS_PER_VERTEX,
        gif::regs(gif::RGBAQ, gif::XYZ2));
}

// The GIFtag of a cut triangle: a triangle fan about its first vertex.
constexpr eg::graphics::Qword fanTag(uint32_t vertices)
{
    using namespace eg;
    using namespace eg::graphics;
    return gif::tag(
        vertices, true, true, gs::prim(gs::Prim::triangleFan, true), gif::Flg::packed, OUTPUT_QWORDS_PER_VERTEX,
        gif::regs(gif::RGBAQ, gif::XYZ2));
}

// objectToView takes the mesh's space to eye space and projection is the framework's
// perspective(): the two make ordinary clip space, whose sides are the screen's edges. The guard
// band is put in here, by scaling x and y down, and taken out again by gsScale.
//
// Clip space to GS primitive space is gsViewport()'s arithmetic, done by the microprogram after
// the clip test and before the divide:
//     X = (GUARD_BAND * width / 2) x + 2048 w
//     Y = -(GUARD_BAND * height / 2) y + 2048 w
//     Z = (-(Z_MAX / 2) z + (Z_MAX / 2) w) / 16       so that one FTOI4 converts X, Y and Z
inline Constants makeConstants(
    const eg::Mat4 &projection,
    const eg::Mat4 &objectToView,
    eg::graphics::Extent extent,
    const eg::graphics::VuMesh &mesh)
{
    Constants c{};
    eg::Mat4 guard = eg::Mat4::identity();
    guard.m[0][0] = 1.0f / GUARD_BAND;
    guard.m[1][1] = 1.0f / GUARD_BAND;
    c.objectToClip = guard * projection * objectToView;
    c.gsScale[0] = GUARD_BAND * (float)extent.width * 0.5f;
    c.gsScale[1] = -GUARD_BAND * (float)extent.height * 0.5f;
    c.gsScale[2] = -Z_MAX / 32.0f;
    c.gsOffset[0] = 2048.0f;
    c.gsOffset[1] = 2048.0f;
    c.gsOffset[2] = Z_MAX / 32.0f;
    c.gifTag = gifTag(0);
    c.outputOffset = mesh.packetQwords();
    c.endOfPacket = 0x8000;
    c.fanAddress = fanBuffer(mesh, 0);
    c.fanAddresses = fanBuffer(mesh, 0) + fanBuffer(mesh, 1);
    c.fanTag = fanTag(0);
    return c;
}

// Draws the mesh: writes the VIF1 codes into the frame that set up the two buffers, send the
// constants and start the microprogram, which loads them and stops, and then has the frame call
// the mesh's own chain, whose MSCNTs continue the microprogram a packet at a time (mesh.h). As in
// s04: the FLUSHE waits for the microprogram to have finished with the mesh before, and what
// follows this in the frame must wait in its turn, with FLUSH, before it sends the GS anything
// that should come after the mesh.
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

} // namespace clipping_vu1
