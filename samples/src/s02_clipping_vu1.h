// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// The EE's side of s02_clipping_vu1.vcl, the microprogram that draws a .ems mesh with vertex
// colours and cuts the triangles that cross the clip volume ([t002], [t109]): where things are in
// VU1's memory, clip space, the constants the microprogram reads once a frame, and the VIF1 codes
// that draw a mesh with it. s02_clipping.cpp draws with it; tests/ee_clipping.cpp runs the same
// codes and compares what the microprogram wrote with tests/clipping_model.h.

#pragma once

#include "core/debug.h"
#include "core/math.h"
#include "graphics/frame_state.h"
#include "graphics/hw.h"
#include "graphics/mesh.h"
#include "graphics/presenter.h"
#include "graphics/shader.h"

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
// second buffer:
// - the clipper's two fan buffers, each a GIFtag and the vertices of one cut triangle; two,
//   because the GIF may still be reading one fan while the next is made;
// - its two polygon buffers, a cut triangle in clip space before and after each plane.
constexpr uint32_t VU_MEMORY_QWORDS = 1024;
constexpr uint32_t PROGRAM_START = 0; // an instruction index
constexpr uint32_t CONSTANTS = 0;
constexpr uint32_t CONSTANT_QWORDS = 15;
constexpr uint32_t BUFFERS = 16;
constexpr uint32_t OUTPUT_QWORDS_PER_VERTEX = 2;
constexpr uint32_t CLIP_PLANES = 5;                // near, right, left, top, bottom
constexpr uint32_t FAN_VERTICES = 3 + CLIP_PLANES; // each plane adds at most one corner
constexpr uint32_t FAN_QWORDS = 1 + OUTPUT_QWORDS_PER_VERTEX * FAN_VERTICES;
constexpr uint32_t FAN_BUFFERS = 2;
constexpr uint32_t POLYGON_QWORDS = FAN_VERTICES;
constexpr uint32_t POLYGON_BUFFERS = 2;

// The microprogram reads positions and colours and nothing else.
constexpr uint32_t ATTRIBUTES = eg::graphics::Mesh::position | eg::graphics::Mesh::color;

// One of the two buffers for a mesh: its largest packet, and the GS packet made of it.
inline uint32_t bufferQwords(const eg::graphics::Mesh &mesh)
{
    return mesh.packetQwords() + 1 + OUTPUT_QWORDS_PER_VERTEX * mesh.packetVertices();
}

// Where fan buffer 0 or 1 is: above the VIF's two buffers.
inline uint32_t fanBuffer(
    const eg::graphics::Mesh &mesh,
    uint32_t index)
{
    return BUFFERS + 2 * bufferQwords(mesh) + index * FAN_QWORDS;
}

// Where polygon buffer 0 or 1 is: above the fan buffers.
inline uint32_t polygonBuffer(
    const eg::graphics::Mesh &mesh,
    uint32_t index)
{
    return fanBuffer(mesh, FAN_BUFFERS) + index * POLYGON_QWORDS;
}

// Whether the microprogram can draw the mesh: the attributes it reads, and room for the buffers.
inline bool draws(const eg::graphics::Mesh &mesh)
{
    return mesh.attributes() == ATTRIBUTES && polygonBuffer(mesh, POLYGON_BUFFERS) <= VU_MEMORY_QWORDS;
}

// The constants as they lie in VU memory from CONSTANTS up, a qword a line. s02_clipping_vu1.vcl
// has the same list at its top and the qword numbers in its lq and ilw instructions.
struct Constants
{
    eg::Mat4 objectToClip;        // 0..3  object space to clip space: inside is -w <= x, y, z <= w
    float gsScale[4];             // 4     clip space to GS primitive space: x y z scaled by this,
    float gsOffset[4];            // 5     plus w times this; Z a sixteenth of the GS's
    eg::Qword gifTag;             // 6     the microprogram puts NLOOP and EOP into the first word
    uint32_t outputOffset;        // 7     x: from the start of a buffer to the GS packet in it
    uint32_t endOfPacket;         //       y: 0x8000, EOP as the microprogram ORs it into NLOOP
    uint32_t fanAddress;          //       z: the fan buffer the next fan goes to; the microprogram
                                  //          changes it after every fan
    uint32_t fanAddresses;        //       w: the two fan buffers' addresses added together
    eg::Qword fanTag;             // 8     as gifTag, for a fan
    uint32_t polygonAddress;      // 9      x: polygon buffer 0
    uint32_t polygonAddresses;    //        y: the two polygon buffers' addresses added together
    uint32_t unused[2];           //
    float planes[CLIP_PLANES][4]; // 10..14 near, right, left, top, bottom: (px py pz 1), inside
                                  //        where w + px x + py y + pz z >= 0
};
static_assert(
    sizeof(Constants) == CONSTANT_QWORDS * 16 && alignof(Constants) == 16,
    "the constants are fifteen qwords");

// The GIFtag of every packet: a Gouraud-shaded triangle strip, RGBAQ and XYZ2 for each vertex.
constexpr eg::Qword gifTag(uint32_t vertices)
{
    using namespace eg;
    using namespace eg::graphics;
    return gif::tag(
        vertices, true, true, gs::prim(gs::Prim::triangleStrip, true), gif::Flg::packed, OUTPUT_QWORDS_PER_VERTEX,
        gif::regs(gif::RGBAQ, gif::XYZ2));
}

// The GIFtag of a cut triangle: a triangle fan about its first vertex.
constexpr eg::Qword fanTag(uint32_t vertices)
{
    using namespace eg;
    using namespace eg::graphics;
    return gif::tag(
        vertices, true, true, gs::prim(gs::Prim::triangleFan, true), gif::Flg::packed, OUTPUT_QWORDS_PER_VERTEX,
        gif::regs(gif::RGBAQ, gif::XYZ2));
}

// objectToView takes the mesh's space to eye space and projection is the framework's
// perspective(): the two make ordinary clip space, whose sides are the screen's edges. Here x and
// y are scaled down so that the sides are GS_REACH pixels from the centre, and gsScale scales
// them back up.
//
// Clip space to GS primitive space is gsViewport()'s arithmetic, done by the microprogram after
// the clip test and before the divide:
//     X = GS_REACH x + 2048 w
//     Y = -GS_REACH y + 2048 w
//     Z = (-(depthMax / 2) z + (depthMax / 2) w) / 16 so that one FTOI4 converts X, Y and Z
// depthMax is the Z the near plane comes to, which the Z buffer's depth decides: the Presenter's.
inline Constants makeConstants(
    const eg::Mat4 &projection,
    const eg::Mat4 &objectToView,
    eg::graphics::Extent extent,
    float depthMax,
    const eg::graphics::Mesh &mesh)
{
    using eg::graphics::GS_REACH;
    Constants c{};
    eg::Mat4 reach = eg::Mat4::identity();
    reach.m[0][0] = (float)extent.width * 0.5f / GS_REACH;
    reach.m[1][1] = (float)extent.height * 0.5f / GS_REACH;
    c.objectToClip = reach * projection * objectToView;
    c.gsScale[0] = GS_REACH;
    c.gsScale[1] = -GS_REACH;
    c.gsScale[2] = -depthMax / 32.0f;
    c.gsOffset[0] = 2048.0f;
    c.gsOffset[1] = 2048.0f;
    c.gsOffset[2] = depthMax / 32.0f;
    c.gifTag = gifTag(0);
    c.outputOffset = mesh.packetQwords();
    c.endOfPacket = 0x8000;
    c.fanAddress = fanBuffer(mesh, 0);
    c.fanAddresses = fanBuffer(mesh, 0) + fanBuffer(mesh, 1);
    c.fanTag = fanTag(0);
    c.polygonAddress = polygonBuffer(mesh, 0);
    c.polygonAddresses = polygonBuffer(mesh, 0) + polygonBuffer(mesh, 1);
    const float planes[CLIP_PLANES][4] = {
        {0.0f, 0.0f, 1.0f, 1.0f},  // near: w + z
        {-1.0f, 0.0f, 0.0f, 1.0f}, // right: w - x
        {1.0f, 0.0f, 0.0f, 1.0f},  // left: w + x
        {0.0f, -1.0f, 0.0f, 1.0f}, // top: w - y
        {0.0f, 1.0f, 0.0f, 1.0f},  // bottom: w + y
    };
    for (uint32_t i = 0; i < CLIP_PLANES; ++i)
        for (uint32_t j = 0; j < 4; ++j)
            c.planes[i][j] = planes[i][j];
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
    const eg::graphics::Mesh &mesh,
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
    p.bytes(&constants, sizeof constants);
    p.vif(vif::mscal(PROGRAM_START));
    frame.call(mesh.chain());
}

} // namespace clipping_vu1
