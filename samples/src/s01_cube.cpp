// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// s01_cube: a Gouraud-shaded, Z-buffered cube with the camera orbiting it. Built three ways from
// this one file:
//   CUBE_VU1=0  the EE transforms the vertices and writes the GS packet itself; the frame goes
//               to the GS on DMA channel 2, PATH3
//   CUBE_VU1=1  VU1 transforms resident vertices and XGKICKs the packet (PATH1); the EE sends
//               only the matrix each frame on DMA channel 1 through VIF1, with the clear and
//               FINISH packets passed through by DIRECT (PATH2). The microprogram is VCL.
//   CUBE_VU1=2  as 1, with the hand-scheduled s01_cube_vu1_hand.vsm: a software pipeline at
//               7 cycles per vertex that writes only the XYZ2 qwords, the colours having been
//               put into the output packet once at upload
//
// The vertex data is laid out for the VU1 pass: groups of four vertices with the positions
// swizzled into one qword of x values, one of y and one of z, so the microprogram handles four
// vertices per loop and keeps their four perspective divides in flight. The EE pass reads the same
// table one lane at a time.

#include "eg/app/app.h"
#include "eg/core/math.h"

#include <cmath>
#include <cstdio>
#include <memory>

#ifndef CUBE_VU1
#define CUBE_VU1 0
#endif

#ifndef CUBE_MAX_FRAMES
#define CUBE_MAX_FRAMES 0 // 0 runs forever
#endif

using namespace eg;
using namespace eg::graphics;
using namespace eg::app;

#if CUBE_VU1 == 1
// The microprogram: openvcl schedules s01_cube_vu1.vcl and dvp-as assembles the result into the
// ELF's .vutext section.
extern "C" {
extern uint64_t cube_vu1_CodeStart[]; // openvcl names them after the .name directive
extern uint64_t cube_vu1_CodeEnd[];
}
#elif CUBE_VU1 == 2
// The hand-scheduled microprogram, assembled by dvp-as from s01_cube_vu1_hand.vsm.
extern "C" {
extern uint64_t cube_vu1_hand_start[];
extern uint64_t cube_vu1_hand_end[];
}
#endif

namespace {

constexpr uint32_t VERTEX_COUNT = 36;
constexpr uint32_t GROUP_COUNT = VERTEX_COUNT / 4;
constexpr float Z_MAX = 16777216.0f; // 2^24: exact in a float, and leaves the 32-bit Z buffer room
constexpr float FOV_Y = 45.0f * 3.14159265f / 180.0f;
constexpr float ASPECT = 4.0f / 3.0f; // a TV, whatever the frame buffer's pixel aspect is
constexpr float NEAR = 1.0f;
constexpr float FAR = 20.0f;
constexpr float ORBIT_RADIUS = 5.0f;
constexpr float ORBIT_HEIGHT = 3.0f;
constexpr float ORBIT_RATE = 0.5f; // radians per second

constexpr const char *APP_NAME = CUBE_VU1 == 2 ? "s01_cube_vu1_hand" : CUBE_VU1 ? "s01_cube_vu1" : "s01_cube";
constexpr const char *PASS_NAME = CUBE_VU1 == 2 ? "VU1 hand-scheduled (PATH1)"
                                  : CUBE_VU1    ? "VU1 (PATH1)"
                                                : "EE (PATH3)";

struct Rgb
{
    uint8_t r, g, b;
};

// Four vertices with their positions swizzled: x holds the four x values as one qword, then y and
// z. The VU1 program loads the three qwords and reads one lane per vertex. The colours stay one
// per vertex, which is how the GS takes them.
struct VertexGroup
{
    float x[4];
    float y[4];
    float z[4];
    Rgb colour[4];
};

// The cube as a triangle list: six faces of two triangles, the colour fading across each face so
// the Gouraud shading shows (half brightness at the first corner, full at the one opposite).
// Vertex n of the list is lane n % 4 of group n / 4; the triangles run straight on across the
// groups, so a group can end mid-face.
// clang-format off
constexpr VertexGroup CUBE[GROUP_COUNT] = {
    // +x, red: vertices 0-3
    {{+1, +1, +1, +1}, {-1, +1, +1, -1}, {-1, -1, +1, -1}, {{127, 0, 0}, {191, 0, 0}, {255, 0, 0}, {127, 0, 0}}},
    // +x vertices 4-5, then -x, green: vertices 6-7
    {{+1, +1, -1, -1}, {+1, -1, -1, +1}, {+1, +1, +1, +1}, {{255, 0, 0}, {191, 0, 0}, {0, 127, 0}, {0, 191, 0}}},
    // -x vertices 8-11
    {{-1, -1, -1, -1}, {+1, -1, +1, -1}, {-1, +1, -1, -1}, {{0, 255, 0}, {0, 127, 0}, {0, 255, 0}, {0, 191, 0}}},
    // +y, blue: vertices 12-15
    {{-1, -1, +1, -1}, {+1, +1, +1, +1}, {-1, +1, +1, -1}, {{0, 0, 127}, {0, 0, 191}, {0, 0, 255}, {0, 0, 127}}},
    // +y vertices 16-17, then -y, yellow: vertices 18-19
    {{+1, +1, +1, +1}, {+1, +1, -1, -1}, {+1, -1, -1, +1}, {{0, 0, 255}, {0, 0, 191}, {127, 127, 0}, {191, 191, 0}}},
    // -y vertices 20-23
    {{-1, +1, -1, -1}, {-1, -1, -1, -1}, {+1, -1, +1, -1}, {{255, 255, 0}, {127, 127, 0}, {255, 255, 0}, {191, 191, 0}}},
    // +z, magenta: vertices 24-27
    {{-1, +1, +1, -1}, {-1, -1, +1, -1}, {+1, +1, +1, +1}, {{127, 0, 127}, {191, 0, 191}, {255, 0, 255}, {127, 0, 127}}},
    // +z vertices 28-29, then -z, cyan: vertices 30-31
    {{+1, -1, -1, +1}, {+1, +1, +1, +1}, {+1, +1, -1, -1}, {{255, 0, 255}, {191, 0, 191}, {0, 127, 127}, {0, 191, 191}}},
    // -z vertices 32-35
    {{+1, -1, +1, -1}, {-1, +1, -1, -1}, {-1, -1, -1, -1}, {{0, 255, 255}, {0, 127, 127}, {0, 255, 255}, {0, 191, 191}}},
};
// clang-format on

// The GIFtag both passes use: 36 vertices, each an RGBAQ then an XYZ2, as a Gouraud triangle list.
constexpr Qword cubeGIFTag()
{
    return gif::tag(
        VERTEX_COUNT, true, true, gs::prim(gs::Prim::triangle, true), gif::Flg::packed, 2,
        gif::regs(gif::RGBAQ, gif::XYZ2));
}

#if CUBE_VU1
// VU Mem layout in qwords; s01_cube_vu1.vcl and s01_cube_vu1_hand.vsm hard-code the same numbers.
constexpr uint32_t VU_MATRIX_BASE = 0;   // VIFcode BASE: first matrix buffer
constexpr uint32_t VU_MATRIX_OFFSET = 8; // VIFcode OFFSET: the second buffer, 4 qwords each
constexpr uint32_t VU_VERTICES = 16;     // the groups: x, y, z, then four colour qwords each
constexpr uint32_t VU_GROUP_QWORDS = 7;
constexpr uint32_t VU_GIFTAG = VU_VERTICES + GROUP_COUNT * VU_GROUP_QWORDS; // 79; output follows
constexpr uint32_t VU_OUTPUT_QWORDS = VERTEX_COUNT * 2;                     // RGBAQ, XYZ2 per vertex
constexpr uint32_t VU_PROGRAM_START = 0;                                    // Micro Mem instruction index

#if CUBE_VU1 == 1
uint64_t *const VU1_PROGRAM_START = cube_vu1_CodeStart;
uint64_t *const VU1_PROGRAM_END = cube_vu1_CodeEnd;
#else
uint64_t *const VU1_PROGRAM_START = cube_vu1_hand_start;
uint64_t *const VU1_PROGRAM_END = cube_vu1_hand_end;
#endif

// A qword into a VIF data stream, which is not qword aligned after the UNPACK code word.
void writeQword(
    Packet &p,
    const Qword &q)
{
    p.word((uint32_t)q.lo);
    p.word((uint32_t)(q.lo >> 32));
    p.word((uint32_t)q.hi);
    p.word((uint32_t)(q.hi >> 32));
}
#endif

class CubeRenderer : public Renderer
{
public:
    CubeRenderer(
        Foundry &foundry,
        const Presenter &presenter)
        : Renderer(
              foundry,
              presenter,
              CUBE_VU1 ? Path::vif1 : Path::gif,
              ClearColor{
                  24,
                  24,
                  48})
    {
        m_viewProjection =
            gsViewport((float)m_extent.width, (float)m_extent.height, Z_MAX) * perspective(FOV_Y, ASPECT, NEAR, FAR);
        m_mvp = m_viewProjection;
#if CUBE_VU1
        m_foundry.uploadVU1Program(VU1_PROGRAM_START, VU1_PROGRAM_END, VU_PROGRAM_START);
        uploadResidentData();
#endif
        std::printf("cube: %u vertices, %s pass\n", (unsigned)VERTEX_COUNT, PASS_NAME);
    }

    void setView(const Mat4 &view) { m_mvp = m_viewProjection * view; }

protected:
    void render(FrameState &frame) override
    {
        Packet &p = frame.packet();
#if CUBE_VU1
        // The matrix into the buffer the VIF is filling (TOPS), then run the program. MSCALF
        // waits for the previous frame's program and its XGKICK; FLUSH makes sure this frame's
        // cube has reached the GS before the FINISH that follows over PATH2.
        p.vif(vif::stcycl(1, 1));
        p.vif(vif::unpackV4_32(0, 4, true));
        for (int c = 0; c < 4; ++c)
            p.floats(m_mvp.column(c), 4);
        p.vif(vif::mscalf(VU_PROGRAM_START));
        p.vif(vif::flush());
#else
        p.gifTag(cubeGIFTag());
        for (const VertexGroup &g : CUBE)
        {
            for (int lane = 0; lane < 4; ++lane)
            {
                const Vec4 c = m_mvp * Vec4{g.x[lane], g.y[lane], g.z[lane], 1.0f};
                const float iw = 1.0f / c.w;
                const int32_t x = (int32_t)(c.x * iw * 16.0f); // 12.4 fixed point
                const int32_t y = (int32_t)(c.y * iw * 16.0f);
                const uint32_t z = (uint32_t)(c.z * iw);
                const Rgb &colour = g.colour[lane];
                p.qword(gif::packedRgbaq(colour.r, colour.g, colour.b, 0x80));
                p.qword(gif::packedXyz2((uint32_t)x, (uint32_t)y, z));
            }
        }
#endif
    }

private:
#if CUBE_VU1
    void uploadResidentData()
    {
        PacketBuffer buffer(160);
        Packet &p = buffer.packet();
        p.vif(vif::base(VU_MATRIX_BASE));
        p.vif(vif::offset(VU_MATRIX_OFFSET));
        p.vif(vif::stcycl(1, 1));
        p.vif(vif::unpackV4_32(VU_VERTICES, GROUP_COUNT * VU_GROUP_QWORDS, false));
        for (const VertexGroup &g : CUBE)
        {
            p.floats(g.x, 4);
            p.floats(g.y, 4);
            p.floats(g.z, 4);
            for (const Rgb &c : g.colour)
            {
                const float colour[4] = {(float)c.r, (float)c.g, (float)c.b, 128.0f};
                p.floats(colour, 4);
            }
        }
#if CUBE_VU1 == 2
        // The hand-scheduled program stores only the XYZ2 qwords, so the whole output packet goes
        // up once: the GIFtag, then every vertex's RGBAQ in place and its XYZ2 zero.
        p.vif(vif::unpackV4_32(VU_GIFTAG, 1 + VU_OUTPUT_QWORDS, false));
        writeQword(p, cubeGIFTag());
        for (const VertexGroup &g : CUBE)
        {
            for (const Rgb &c : g.colour)
            {
                writeQword(p, gif::packedRgbaq(c.r, c.g, c.b, 0x80));
                writeQword(p, gif::packedXyz2(0, 0, 0));
            }
        }
#else
        p.vif(vif::unpackV4_32(VU_GIFTAG, 1, false));
        writeQword(p, cubeGIFTag());
#endif
        p.alignQword();
        m_foundry.sendVIF1(p);
        std::printf("cube: resident vertices and GIFtag in VU1 Mem (%u qwords sent)\n", (unsigned)p.qwords());
    }
#endif

    Mat4 m_viewProjection;
    Mat4 m_mvp;
};

class CubeApp : public App
{
public:
    explicit CubeApp(VideoStandard standard)
        : App(APP_NAME,
              standard)
    {
    }

protected:
    std::unique_ptr<Renderer> createRenderer(
        Foundry &foundry,
        const Presenter &presenter) override
    {
        return std::make_unique<CubeRenderer>(foundry, presenter);
    }

    void update() override
    {
        const float t = (float)time() * ORBIT_RATE;
        const Vec3 eye{ORBIT_RADIUS * std::sin(t), ORBIT_HEIGHT, ORBIT_RADIUS * std::cos(t)};
        renderer<CubeRenderer>().setView(lookAt(eye, Vec3{0, 0, 0}, Vec3{0, 1, 0}));
    }
};

} // namespace

int main()
{
    // PAL by default: the consoles this is tested on are European. NTSC is the other value.
    return runApp<CubeApp>(VideoStandard::pal, CUBE_MAX_FRAMES);
}
