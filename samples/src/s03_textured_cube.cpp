// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// s03_textured_cube: the s01 cube with a texture on every face. Built two ways from this file:
//   CUBE_VU1=0  the EE transforms the vertices and writes the GS packet itself (PATH3); the
//               texture goes up over PATH3 as well, the .etx packet sent as it stands
//   CUBE_VU1=1  VU1 transforms the resident vertices and XGKICKs the packet (PATH1); the texture
//               goes up over PATH2, the same packet wrapped in VIF DIRECT codes
//
// The texture is tools/godot/assets/textures/uvmapping.png, which the Godot project exports into
// a .etx file (a header and a GS upload packet, see endgame/graphics/include/graphics/texture.h) that
// s03_assets.S embeds in the ELF. The GS pages are chosen at export time: the 512x512 texture is
// PSMT4, 16 pages from page 480, with its CLUT on page 496. Those are clear of the presenter's
// buffers, which end at page 400 at their largest (graphics/gs_layout.h); the renderer checks.
//
// Texturing is perspective correct: every vertex carries (s, t), and the GS is given S = s/w,
// T = t/w and Q = 1/w, which it interpolates linearly and divides per pixel (GS p.60). The vertex
// colour is white (0x80, the GS's 1.0) so MODULATE shows the texture as it is.

#include "app/app.h"
#include "config.h"
#include "core/math.h"
#include "graphics/texture.h"

#include <array>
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

extern "C" {
extern const uint8_t uvmapping_etx[]; // the .etx file, s03_assets.S
}

#if CUBE_VU1
// The microprogram: openvcl schedules s03_textured_cube_vu1.vcl and dvp-as assembles the result.
extern "C" {
extern uint64_t textured_cube_vu1_CodeStart[];
extern uint64_t textured_cube_vu1_CodeEnd[];
}
#endif

namespace {

constexpr uint32_t VERTEX_COUNT = 36;
constexpr uint32_t GROUP_COUNT = VERTEX_COUNT / 4;
constexpr float FOV_Y = 45.0f * 3.14159265f / 180.0f;
constexpr float ASPECT = 4.0f / 3.0f;
constexpr float NEAR = 1.0f;
constexpr float FAR = 20.0f;
constexpr float ORBIT_RADIUS = 5.0f;
constexpr float ORBIT_HEIGHT = 3.0f;
constexpr float ORBIT_RATE = 0.5f; // radians per second

constexpr const char *APP_NAME = CUBE_VU1 ? "s03_textured_cube_vu1" : "s03_textured_cube";
constexpr const char *PASS_NAME = CUBE_VU1 ? "VU1 (PATH1), texture over PATH2" : "EE (PATH3), texture over PATH3";
constexpr Path PATH = CUBE_VU1 ? Path::vif1 : Path::gif;

// The s01 cube's positions: groups of four with x, y and z swizzled into a qword each.
struct PositionGroup
{
    float x[4];
    float y[4];
    float z[4];
};

// Six faces of two triangles, in the order +x, -x, +y, -y, +z, -z; vertex n is lane n % 4 of
// group n / 4.
// clang-format off
constexpr PositionGroup POSITIONS[GROUP_COUNT] = {
    {{+1, +1, +1, +1}, {-1, +1, +1, -1}, {-1, -1, +1, -1}}, // +x: vertices 0-3
    {{+1, +1, -1, -1}, {+1, -1, -1, +1}, {+1, +1, +1, +1}}, // +x 4-5, -x 6-7
    {{-1, -1, -1, -1}, {+1, -1, +1, -1}, {-1, +1, -1, -1}}, // -x 8-11
    {{-1, -1, +1, -1}, {+1, +1, +1, +1}, {-1, +1, +1, -1}}, // +y 12-15
    {{+1, +1, +1, +1}, {+1, +1, -1, -1}, {+1, -1, -1, +1}}, // +y 16-17, -y 18-19
    {{-1, +1, -1, -1}, {-1, -1, -1, -1}, {+1, -1, +1, -1}}, // -y 20-23
    {{-1, +1, +1, -1}, {-1, -1, +1, -1}, {+1, +1, +1, +1}}, // +z 24-27
    {{+1, -1, -1, +1}, {+1, +1, +1, +1}, {+1, +1, -1, -1}}, // +z 28-29, -z 30-31
    {{+1, -1, +1, -1}, {-1, +1, -1, -1}, {-1, -1, -1, -1}}, // -z 32-35
};
// clang-format on

struct St
{
    float s, t;
};

// The whole texture on every face, upright for a camera above the cube looking in: s runs along
// what is screen-right when the face is seen head on, t runs down. T=0 is the first texel row
// uploaded, the top of the picture.
constexpr St faceSt(
    uint32_t face,
    float x,
    float y,
    float z)
{
    switch (face)
    {
    case 0: return {(1 - z) / 2, (1 - y) / 2};  // +x: seen from +x, screen right is -z
    case 1: return {(z + 1) / 2, (1 - y) / 2};  // -x
    case 2: return {(x + 1) / 2, (z + 1) / 2};  // +y: from above, the picture's top towards -z
    case 3: return {(x + 1) / 2, (1 - z) / 2};  // -y
    case 4: return {(x + 1) / 2, (1 - y) / 2};  // +z
    default: return {(1 - x) / 2, (1 - y) / 2}; // -z
    }
}

// A group as both passes read it: the positions, then (s, t) per vertex. The VU1 pass uploads the
// texture coordinates as one (s, t, 1, 0) qword per vertex.
struct VertexGroup
{
    float x[4];
    float y[4];
    float z[4];
    St st[4];
};

using Cube = std::array<VertexGroup, GROUP_COUNT>;

constexpr Cube makeCube()
{
    Cube cube{};
    for (uint32_t g = 0; g < GROUP_COUNT; ++g)
    {
        for (uint32_t lane = 0; lane < 4; ++lane)
        {
            const float x = POSITIONS[g].x[lane];
            const float y = POSITIONS[g].y[lane];
            const float z = POSITIONS[g].z[lane];
            cube[g].x[lane] = x;
            cube[g].y[lane] = y;
            cube[g].z[lane] = z;
            cube[g].st[lane] = faceSt((4 * g + lane) / 6, x, y, z);
        }
    }
    return cube;
}

constexpr Cube CUBE = makeCube();

constexpr uint8_t WHITE = 0x80; // 1.0 to the texture function

// The GIFtag both passes use: 36 vertices as a textured triangle list with perspective-correct
// (STQ) coordinates, each vertex an ST, an RGBAQ (which takes the ST's Q) and an XYZ2.
constexpr Qword cubeGIFTag()
{
    return gif::tag(
        VERTEX_COUNT, true, true, gs::prim(gs::Prim::triangle, true, true), gif::Flg::packed, 3,
        gif::regs(gif::ST, gif::RGBAQ, gif::XYZ2));
}

#if CUBE_VU1
// VU Mem layout in qwords; s03_textured_cube_vu1.vcl hard-codes the same numbers.
constexpr uint32_t VU_MATRIX_BASE = 0;
constexpr uint32_t VU_MATRIX_OFFSET = 8;
constexpr uint32_t VU_VERTICES = 16;
constexpr uint32_t VU_GROUP_QWORDS = 7;                                     // x, y, z, four (s t 1 0)
constexpr uint32_t VU_GIFTAG = VU_VERTICES + GROUP_COUNT * VU_GROUP_QWORDS; // 79; output follows
constexpr uint32_t VU_OUTPUT_QWORDS = VERTEX_COUNT * 3;                     // ST, RGBAQ, XYZ2 per vertex
constexpr uint32_t VU_PROGRAM_START = 0;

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

class TexturedCubeRenderer : public Renderer
{
public:
    TexturedCubeRenderer(
        Foundry &foundry,
        const Presenter &presenter)
        : Renderer(
              foundry,
              presenter,
              PATH,
              ClearColor{
                  24,
                  24,
                  48})
        , m_texture(uvmapping_etx)
    {
        // The texture's pages were fixed when it was exported: they must be past the buffers.
        EG_ASSERT(m_texture.header().tbp / BLOCKS_PER_PAGE >= presenter.layout().texturePage);
        EG_ASSERT(m_texture.header().cbp / BLOCKS_PER_PAGE >= presenter.layout().texturePage);
        m_viewProjection = gsViewport((float)m_extent.width, (float)m_extent.height, m_depthMax) *
                           perspective(FOV_Y, ASPECT, NEAR, FAR);
        m_mvp = m_viewProjection;
        uploadTexture();
#if CUBE_VU1
        m_foundry.uploadVU1Program(textured_cube_vu1_CodeStart, textured_cube_vu1_CodeEnd, VU_PROGRAM_START);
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
                const float q = 1.0f / c.w;
                const int32_t x = (int32_t)(c.x * q * 16.0f); // 12.4 fixed point
                const int32_t y = (int32_t)(c.y * q * 16.0f);
                const uint32_t z = (uint32_t)(c.z * q);
                p.qword(gif::packedSt(g.st[lane].s * q, g.st[lane].t * q, q));
                p.qword(gif::packedRgbaq(WHITE, WHITE, WHITE, WHITE));
                p.qword(gif::packedXyz2((uint32_t)x, (uint32_t)y, z));
            }
        }
#endif
    }

private:
    // The texture's packet goes up over the pass's own path, then the sampling registers (GS
    // p.63): TEX1 bilinear with a fixed LOD, CLAMP so the face edges do not wrap to the far side
    // of the picture, and the file's TEX0, which loads the CLUT.
    void uploadTexture()
    {
        m_texture.upload(m_foundry, PATH);

        PacketBuffer buffer(4);
        Packet &p = buffer.packet();
        p.gifTag(gif::adTag(3));
        p.ad(gs::TEX1_1, gs::tex1(true, 0, gs::Filter::linear, 1, false, 0, 0));
        p.ad(gs::CLAMP_1, gs::clamp(gs::Wrap::clamp, gs::Wrap::clamp));
        p.ad(gs::TEX0_1, m_texture.tex0());
        m_foundry.sendGS(p, PATH);
    }

#if CUBE_VU1
    void uploadResidentData()
    {
        PacketBuffer buffer(200);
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
            for (const St &st : g.st)
            {
                const float stq[4] = {st.s, st.t, 1.0f, 0.0f};
                p.floats(stq, 4);
            }
        }
        // The output packet: the GIFtag, then every vertex's RGBAQ in place with its ST and XYZ2
        // zero, for the program to fill in.
        p.vif(vif::unpackV4_32(VU_GIFTAG, 1 + VU_OUTPUT_QWORDS, false));
        writeQword(p, cubeGIFTag());
        for (uint32_t v = 0; v < VERTEX_COUNT; ++v)
        {
            writeQword(p, gif::packedSt(0.0f, 0.0f, 1.0f));
            writeQword(p, gif::packedRgbaq(WHITE, WHITE, WHITE, WHITE));
            writeQword(p, gif::packedXyz2(0, 0, 0));
        }
        p.alignQword();
        m_foundry.sendVIF1(p);
        std::printf("cube: resident vertices and output packet in VU1 Mem (%u qwords sent)\n", (unsigned)p.qwords());
    }
#endif

    GsTexture m_texture;
    Mat4 m_viewProjection;
    Mat4 m_mvp;
};

class TexturedCubeApp : public App
{
public:
    explicit TexturedCubeApp(const Config &config)
        : App(APP_NAME,
              config)
    {
    }

protected:
    std::unique_ptr<Renderer> createRenderer(
        Foundry &foundry,
        const Presenter &presenter) override
    {
        return std::make_unique<TexturedCubeRenderer>(foundry, presenter);
    }

    void update() override
    {
        const float t = (float)time() * ORBIT_RATE;
        const Vec3 eye{ORBIT_RADIUS * std::sin(t), ORBIT_HEIGHT, ORBIT_RADIUS * std::cos(t)};
        renderer<TexturedCubeRenderer>().setView(lookAt(eye, Vec3{0, 0, 0}, Vec3{0, 1, 0}));
    }
};

} // namespace

int main()
{
    // The video standard and the GS's memory layout are samples/config/app.json's (config.h).
    return runApp<TexturedCubeApp>(sampleConfig(), CUBE_MAX_FRAMES);
}
