// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// The EE's side of s05_chessboard_vu1.vcl, the microprogram that lights a .ems mesh as s04's does
// and leaves out the triangles the GS cannot be given: where things are in VU1's memory, the clip
// volume, the constants the microprogram reads once a mesh, and the VIF1 codes that draw a mesh
// with it. s05_chessboard.cpp draws the chess pieces with it; tests/ee_chessboard.cpp runs the
// same codes and compares what the microprogram wrote with tests/chessboard_model.h.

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
// The microprogram: openvcl schedules s05_chessboard_vu1.vcl and dvp-as assembles the result.
extern uint64_t chessboard_vu1_CodeStart[];
extern uint64_t chessboard_vu1_CodeEnd[];
}

namespace chessboard_vu1 {

// VU1's memory, in qwords, as s04's microprogram has it: the constants at the bottom, then the
// VIF's two buffers at BASE and BASE + OFFSET, in each a packet of the mesh as the VIF unpacks it
// and, behind that, the GS packet the microprogram makes of it. The microprogram itself has no
// place of its own in micro memory: it runs wherever it is loaded, and draw() is told where.
constexpr uint32_t VU_MEMORY_QWORDS = 1024;
constexpr uint32_t CONSTANTS = 0;
constexpr uint32_t CONSTANT_QWORDS = 14;
constexpr uint32_t BUFFERS = 16;
constexpr uint32_t OUTPUT_QWORDS_PER_VERTEX = 2;

// The microprogram reads positions and normals and nothing else.
constexpr uint32_t ATTRIBUTES = eg::graphics::Mesh::position | eg::graphics::Mesh::normal;

// The highlight's exponent is the microprogram's four squarings.
constexpr int SHININESS = 16;

// THE CLIP VOLUME. The GS takes X and Y as 12.4 numbers, 0 to 4095.9375, with the screen's centre
// at 2048, and a vertex beyond that comes out on the wrong side of the screen: nothing clamps it.
// The clip volume's sides are therefore put this many pixels from the screen's centre, a little
// inside what the GS can hold, and a triangle is drawn only if all three of its vertices are
// inside the volume, the near and the far plane included. So nothing that is drawn can be out of
// the GS's range, whatever the mesh, and the GS's scissor cuts what is drawn at the screen's
// edges. What that costs is in s05_chessboard_vu1.vcl.
constexpr float REACH = eg::graphics::GS_REACH;

// One of the two buffers for a mesh: its largest packet, and the GS packet made of it.
inline uint32_t bufferQwords(const eg::graphics::Mesh &mesh)
{
    return mesh.packetQwords() + 1 + OUTPUT_QWORDS_PER_VERTEX * mesh.packetVertices();
}

// Whether the microprogram can draw the mesh: the attributes it reads, and room for both buffers.
inline bool draws(const eg::graphics::Mesh &mesh)
{
    return mesh.attributes() == ATTRIBUTES && BUFFERS + 2 * bufferQwords(mesh) <= VU_MEMORY_QWORDS;
}

// One directional light on one material, the two already multiplied together, as in s04. The
// directions are unit vectors in the mesh's own space, since that is where the microprogram
// lights: a mesh that is turned by its transform has its light and viewer turned the other way.
// The colours are in GS units, 0 to 255, and their sum may not pass 255 in any channel, because
// nothing clamps it.
struct Lighting
{
    eg::Vec3 toLight;
    eg::Vec3 toViewer; // one direction for the whole mesh: from the mesh to the camera
    float ambient[3];  // what a vertex turned away from the light gets
    float diffuse[3];  // added in full where the surface faces the light
    float specular[3]; // added in full at the centre of the highlight
    float gate = 8.0f; // r.v is held under gate * (n.l), so the highlight fades out where
                       // the surface turns away from the light and is gone on the far side
};

// The constants as they lie in VU memory from CONSTANTS up, a qword a line. s05_chessboard_vu1.vcl
// has the same list at its top and the qword numbers in its lq and ilw instructions.
struct Constants
{
    eg::Mat4 objectToClip;   //  0..3  object space to clip space: inside is -w <= x, y, z <= w
    float gsScale[4];        //  4     clip space to GS primitive space: x y z scaled by this,
    float gsOffset[4];       //  5     plus w times this; Z a sixteenth of the GS's
    float toLight[4];        //  6     x y z, and the gate
    float toViewer2[4];      //  7     twice the vector to the viewer: x y z, 0
    float lightDotViewer[4]; //  8     toLight . toViewer in all four
    float ambient[4];        //  9     r g b, and 128: the alpha every vertex gets, the GS's 1.0
    float diffuse[4];        // 10     r g b 0
    float specular[4];       // 11     r g b 0
    eg::Qword gifTag;        // 12     the microprogram puts NLOOP and EOP into the first word
    uint32_t outputOffset;   // 13     x: from the start of a buffer to the GS packet in it
    uint32_t endOfPacket;    //        y: 0x8000, EOP as the microprogram ORs it into NLOOP
    uint32_t unused[2];
};
static_assert(
    sizeof(Constants) == CONSTANT_QWORDS * 16 && alignof(Constants) == 16,
    "the constants are fourteen qwords");

// The GIFtag of every packet: a Gouraud-shaded triangle strip, RGBAQ and XYZ2 for each vertex.
constexpr eg::Qword gifTag(uint32_t vertices)
{
    using namespace eg;
    using namespace eg::graphics;
    return gif::tag(
        vertices, true, true, gs::prim(gs::Prim::triangleStrip, true), gif::Flg::packed, OUTPUT_QWORDS_PER_VERTEX,
        gif::regs(gif::RGBAQ, gif::XYZ2));
}

// objectToView takes the mesh's space to eye space and projection is the framework's
// perspective(): the two make ordinary clip space, whose sides are the screen's edges. They are
// moved out to REACH here, by scaling x and y down, and gsScale brings a vertex back:
//     X = REACH x + 2048 w
//     Y = -REACH y + 2048 w
//     Z = (-(depthMax / 2) z + (depthMax / 2) w) / 16 so that one FTOI4 converts X, Y and Z
// which is gsViewport()'s arithmetic, done by the microprogram after the clip test and before the
// divide. depthMax is the Z the near plane comes to, which the Z buffer's depth decides: the
// Presenter's.
inline Constants makeConstants(
    const eg::Mat4 &projection,
    const eg::Mat4 &objectToView,
    eg::graphics::Extent extent,
    float depthMax,
    const Lighting &lighting,
    const eg::graphics::Mesh &mesh)
{
    Constants c{};
    eg::Mat4 reach = eg::Mat4::identity();
    reach.m[0][0] = (float)extent.width * 0.5f / REACH;
    reach.m[1][1] = (float)extent.height * 0.5f / REACH;
    c.objectToClip = reach * projection * objectToView;
    c.gsScale[0] = REACH;
    c.gsScale[1] = -REACH;
    c.gsScale[2] = -depthMax / 32.0f;
    c.gsOffset[0] = 2048.0f;
    c.gsOffset[1] = 2048.0f;
    c.gsOffset[2] = depthMax / 32.0f;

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
// program is where in micro memory the microprogram was loaded, an instruction index.
//
// The FLUSHE waits for the microprogram to have stopped. That is not enough after another mesh: its
// last packet may still be on its way to the GS out of the buffer this mesh's first packet is
// about to be made in. So whatever draws meshes one after another sends a FLUSH after each, which
// waits for the GIF as well (s05_chessboard.cpp does).
inline void draw(
    eg::graphics::FrameState &frame,
    const eg::graphics::Mesh &mesh,
    const Constants &constants,
    uint32_t program)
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
    p.vif(vif::mscal(program));
    frame.call(mesh.chain());
}

} // namespace chessboard_vu1
