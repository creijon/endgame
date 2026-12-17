// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// Host-side checks of everything in the framework that does not need the hardware: register
// encoders against ps2sdk's macros, Packet alignment rules, the .etx texture header, the .ems
// mesh header, and the cube's projection maths. Then s04_bunny's side of its microprogram: the
// constants, the chain a frame that draws a mesh becomes, the model the EE test compares VU1 with
// (bunny_model.h, tests/ee_bunny.cpp), and the orbit. Then s02_clipping's: its constants, clip
// space and the guard band's bound, the model of its microprogram (clipping_model.h,
// tests/ee_clipping.cpp), and the camera and the controller's sticks. And the GS's memory as a
// DisplayConfig lays it out, with the display registers and GS packets that follow (gs_layout.h).

#include "bunny_model.h"
#include "clipping_model.h"
#include "core/math.h"
#include "core/sphere.h"
#include "core/transform.h"
#include "dynamics/camera_controller.h"
#include "graphics/camera.h"
#include "graphics/frame_state.h"
#include "graphics/gs_layout.h"
#include "graphics/hw.h"
#include "graphics/mesh.h"
#include "graphics/packet.h"
#include "graphics/texture.h"
#include "input/controller.h"
#include "ps2sdk_reference.h"
#include "s02_clipping_vu1.h"
#include "s04_bunny_vu1.h"
#include "scene/node.h"

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

namespace {

int failures = 0;
int checks = 0;

void checkEq(
    const char *what,
    uint64_t got,
    uint64_t want)
{
    ++checks;
    if (got != want)
    {
        ++failures;
        std::printf("FAIL %s: got %016llx want %016llx\n", what, (unsigned long long)got, (unsigned long long)want);
    }
}

void checkTrue(
    const char *what,
    bool ok)
{
    ++checks;
    if (!ok)
    {
        ++failures;
        std::printf("FAIL %s\n", what);
    }
}

#define CHECK_EQ(got, want) checkEq(#got, (uint64_t)(got), (uint64_t)(want))
#define CHECK(cond) checkTrue(#cond, (cond))

using namespace eg;
using namespace eg::graphics;
using namespace eg::input;
using namespace eg::dynamics;

void testGSEncoders()
{
    CHECK_EQ(gs::frame(0, 10, gs::PSMCT32, 0), ref::frame(0, 10, 0, 0));
    CHECK_EQ(gs::frame(140, 10, gs::PSMCT32, 0), ref::frame(140, 10, 0, 0));
    CHECK_EQ(gs::frame(0x1FF, 0x3F, 0x3F, 0xFFFFFFFF), ref::frame(0x1FF, 0x3F, 0x3F, 0xFFFFFFFF));
    CHECK_EQ(gs::frame(~0u, ~0u, ~0u, ~0u), ref::frame(~0u, ~0u, ~0u, ~0u));

    CHECK_EQ(gs::zbuf(280, gs::PSMZ32, false), ref::zbuf(280, 0, 0));
    CHECK_EQ(gs::zbuf(~0u, ~0u, true), ref::zbuf(~0u, ~0u, 1));

    CHECK_EQ(gs::xyoffset(1728 << 4, 1824 << 4), ref::xyoffset(1728 << 4, 1824 << 4));
    CHECK_EQ(gs::xyoffset(~0u, ~0u), ref::xyoffset(~0u, ~0u));

    CHECK_EQ(gs::scissor(0, 639, 0, 447), ref::scissor(0, 639, 0, 447));
    CHECK_EQ(gs::scissor(~0u, ~0u, ~0u, ~0u), ref::scissor(~0u, ~0u, ~0u, ~0u));

    CHECK_EQ(gs::test(false, 0, 0, 0, false, false, true, gs::ZTest::gequal), ref::test(0, 0, 0, 0, 0, 0, 1, 2));
    CHECK_EQ(gs::test(true, 7, 0xFF, 3, true, true, true, gs::ZTest::greater), ref::test(1, 7, 0xFF, 3, 1, 1, 1, 3));
    CHECK_EQ(gs::depthTest(gs::ZTest::always), ref::test(0, 0, 0, 0, 0, 0, 1, 1));
    CHECK_EQ(gs::depthTest(gs::ZTest::gequal), 0x50000);

    CHECK_EQ(gs::prim(gs::Prim::triangle, true), ref::prim(3, 1, 0, 0, 0, 0, 0, 0, 0));
    CHECK_EQ(gs::prim(gs::Prim::triangle, true), 0xB);
    CHECK_EQ(gs::prim(gs::Prim::sprite, false), 6);
    CHECK_EQ(
        gs::prim(gs::Prim::sprite, true, true, true, true, true, true, true, true),
        ref::prim(6, 1, 1, 1, 1, 1, 1, 1, 1));

    CHECK_EQ(gs::rgbaq(1, 2, 3, 0x80, 1.0f), ref::rgbaq(1, 2, 3, 0x80, 0x3F800000));
    CHECK_EQ(gs::rgbaq(0xFF, 0xFF, 0xFF, 0xFF, 0.0f), ref::rgbaq(0xFF, 0xFF, 0xFF, 0xFF, 0));

    CHECK_EQ(gs::xyz(1728 << 4, 1824 << 4, 0), ref::xyz(1728 << 4, 1824 << 4, 0));
    CHECK_EQ(gs::xyz(~0u, ~0u, ~0u), ref::xyz(~0u, ~0u, ~0u));
    CHECK_EQ(gs::xyz(0x1234, 0x5678, 0x9ABCDEF0), 0x9ABCDEF056781234ull);

    CHECK_EQ(gs::uv((639 << 4) + 8, (511 << 4) + 8), ref::uv((639 << 4) + 8, (511 << 4) + 8));
    CHECK_EQ(gs::uv(~0u, ~0u), ref::uv(~0u, ~0u));
    CHECK_EQ(gs::uv(0x1234, 0x2678), 0x26781234);

    // DIMX by hand from the manual's layout (GS p.104): ps2sdk's macro keeps two bits of each
    // entry where the register has three. An entry is a signed number in the 3 bits at
    // 4 * (4 * row + column), so -4 is 4, -3 is 5, -2 is 6 and -1 is 7.
    static const int8_t dither[4][4] = {{-4, 2, -3, 3}, {0, -2, 1, -1}, {-3, 3, -4, 2}, {1, -1, 0, -2}};
    CHECK_EQ(gs::dimx(dither), 0x6071243571603524ull);
    static const int8_t corners[4][4] = {{3, 0, 0, -4}, {0, 0, 0, 0}, {0, 0, 0, 0}, {-1, 0, 0, 1}};
    CHECK_EQ(gs::dimx(corners), 0x1007000000004003ull);
    static const int8_t all[4][4] = {{-1, -1, -1, -1}, {-1, -1, -1, -1}, {-1, -1, -1, -1}, {-1, -1, -1, -1}};
    CHECK_EQ(gs::dimx(all), 0x7777777777777777ull); // nothing above an entry's 3 bits

    CHECK_EQ(gs::prmodecont(true), ref::prmodecont(1));
    CHECK_EQ(gs::finish(), 0);
}

void testTextureEncoders()
{
    // The TEX0 that tools/png2gs.py writes for uvmapping.png as PSMT4 at page 480, CLUT at 496.
    CHECK_EQ(
        gs::tex0(480 * 32, 8, gs::PSMT4, 9, 9, true, gs::Tfx::modulate, 496 * 32, gs::PSMCT32, false, 0, 1),
        ref::tex0(480 * 32, 8, 0x14, 9, 9, 1, 0, 496 * 32, 0, 0, 0, 1));
    CHECK_EQ(
        gs::tex0(480 * 32, 8, gs::PSMT4, 9, 9, true, gs::Tfx::modulate, 496 * 32, gs::PSMCT32, false, 0, 1),
        0x2007c00665423c00ull);
    CHECK_EQ(
        gs::tex0(~0u, ~0u, ~0u, ~0u, ~0u, true, gs::Tfx::highlight2, ~0u, ~0u, true, ~0u, ~0u),
        ref::tex0(~0u, ~0u, ~0u, ~0u, ~0u, 1, 3, ~0u, ~0u, 1, ~0u, ~0u));

    CHECK_EQ(gs::tex1(true, 0, gs::Filter::linear, 1, false, 0, 0), ref::tex1(1, 0, 1, 1, 0, 0, 0));
    CHECK_EQ(gs::tex1(false, 6, gs::Filter::nearest, 5, true, 3, 0xFFF), ref::tex1(0, 6, 0, 5, 1, 3, 0xFFF));
    CHECK_EQ(gs::tex1(true, ~0u, gs::Filter::linear, ~0u, true, ~0u, ~0u), ref::tex1(1, ~0u, 1, ~0u, 1, ~0u, ~0u));

    CHECK_EQ(gs::clamp(gs::Wrap::clamp, gs::Wrap::clamp), ref::clamp(1, 1, 0, 0, 0, 0));
    CHECK_EQ(
        gs::clamp(gs::Wrap::regionRepeat, gs::Wrap::regionClamp, 0x3FF, 0x2AA, 0x155, 0x3FF),
        ref::clamp(3, 2, 0x3FF, 0x2AA, 0x155, 0x3FF));

    CHECK_EQ(gs::texa(0x80, true, 0x40), ref::texa(0x80, 1, 0x40));
    CHECK_EQ(gs::texa(0xFF, false, 0xFF), ref::texa(0xFF, 0, 0xFF));

    // BITBLTBUF for a host-to-local upload: the destination lives in the upper half.
    CHECK_EQ(gs::bitbltbuf(0, 0, 0, 480 * 32, 8, gs::PSMT4), ref::bitbltbuf(0, 0, 0, 480 * 32, 8, 0x14));
    CHECK_EQ(gs::bitbltbuf(0, 0, 0, 480 * 32, 8, gs::PSMT4), (uint64_t)(480 * 32) << 32 | 8ull << 48 | 0x14ull << 56);
    CHECK_EQ(gs::bitbltbuf(~0u, ~0u, ~0u, ~0u, ~0u, ~0u), ref::bitbltbuf(~0u, ~0u, ~0u, ~0u, ~0u, ~0u));
    CHECK_EQ(gs::trxpos(1, 2, 3, 4, 3), ref::trxpos(1, 2, 3, 4, 3));
    CHECK_EQ(gs::trxpos(~0u, ~0u, ~0u, ~0u, ~0u), ref::trxpos(~0u, ~0u, ~0u, ~0u, ~0u));
    CHECK_EQ(gs::trxreg(512, 512), ref::trxreg(512, 512));
    CHECK_EQ(gs::trxreg(~0u, ~0u), ref::trxreg(~0u, ~0u));
    CHECK_EQ(gs::trxdir(gs::TrxDir::hostToLocal), ref::trxdir(0));
    CHECK_EQ(gs::trxdir(gs::TrxDir::localToLocal), 2);

    const Qword st = gif::packedSt(0.5f, 0.25f, 2.0f);
    CHECK_EQ(st.lo, ref::st(floatBits(0.5f), floatBits(0.25f)));
    CHECK_EQ(st.hi, floatBits(2.0f));
}

// The .etx header as tools/png2gs.py packs it ("<4sHHHBBHHHHIQ"), read back through texture.h.
void testGsTextureHeader()
{
    alignas(16) uint8_t file[32 + 16 * 2]{};
    // clang-format off
    const uint8_t header[32] = {
        'G',  'S',  'T',  'X',                           // magic
        1,    0,                                         // version
        0x00, 0x02,                                      // width 512
        0x00, 0x02,                                      // height 512
        0x14,                                            // PSMT4
        0x00,                                            // CLUT in PSMCT32
        0x00, 0x3C,                                      // tbp 15360 (page 480)
        0x08, 0x00,                                      // tbw 8
        0x00, 0x3E,                                      // cbp 15872 (page 496)
        0x20, 0x00,                                      // packet at 32
        0x02, 0x00, 0x00, 0x00,                          // 2 qwords of packet
        0x00, 0x3C, 0x42, 0x65, 0x06, 0xC0, 0x07, 0x20}; // TEX0 0x2007c00665423c00
    // clang-format on
    for (int i = 0; i < 32; ++i)
        file[i] = header[i];
    file[32] = 0x01; // a GIFtag with NLOOP 1, then one data qword
    file[32 + 1] = 0x80;

    const GsTexture texture(file);
    CHECK_EQ(texture.width(), 512);
    CHECK_EQ(texture.height(), 512);
    CHECK_EQ(texture.psm(), gs::PSMT4);
    CHECK(texture.hasClut());
    CHECK_EQ(texture.header().tbp, 480 * 32);
    CHECK_EQ(texture.header().tbw, 8);
    CHECK_EQ(texture.header().cbp, 496 * 32);
    CHECK_EQ(texture.tex0(), 0x2007c00665423c00ull);
    CHECK_EQ(
        texture.tex0(),
        gs::tex0(480 * 32, 8, gs::PSMT4, 9, 9, true, gs::Tfx::modulate, 496 * 32, gs::PSMCT32, false, 0, 1));
    CHECK_EQ(texture.packetQwords(), 2);
    CHECK(texture.packet() == reinterpret_cast<const Qword *>(file + 32));
    CHECK_EQ(texture.packet()[0].lo, 0x8001);
    CHECK_EQ( // TFX, TCC and CLD replaced, the rest kept
        texture.tex0(gs::Tfx::decal, false, 0),
        gs::tex0(480 * 32, 8, gs::PSMT4, 9, 9, false, gs::Tfx::decal, 496 * 32, gs::PSMCT32, false, 0, 0));
}

// A whole .ems file: one triangle, positions only, as the Godot exporter writes it
// (tests/test_godot_mesh.py checks the exporter against the same numbers). The header is spelled
// out byte by byte; the chain is built with the framework's own encoders, which must come to the
// words the format gives.
void testVuMeshHeader()
{
    alignas(16) uint8_t file[80 + 16 * 7]{};
    // clang-format off
    const uint8_t header[80] = {
        'V',  'U',  'M',  'S',                                                                          // magic
        1,    0,                                                                                        // version
        0x50, 0x00,                                                                                     // chain at 80
        0x07, 0x00, 0x00, 0x00,                                                                         // of 7 qwords
        0x01, 0x00,                                                                                     // position only
        0x04, 0x00,                                                                                     // 4 qwords a group
        0x40, 0x00,                                                                                     // 64 vertices a packet
        0x40, 0x00,                                                                                     // 64 qwords a packet
        0x01, 0x00, 0x00, 0x00,                                                                         // 1 packet
        0x03, 0x00, 0x00, 0x00,                                                                         // 3 strip vertices
        0x01, 0x00, 0x00, 0x00,                                                                         // 1 triangle
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x3F, // min 0 0 0 1
        0x00, 0x00, 0x80, 0x3F, 0x00, 0x00, 0x80, 0x3F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x3F, // max 1 1 0 1
        0x00, 0x00, 0x00, 0x3F, 0x00, 0x00, 0x00, 0x3F, 0x00, 0x00, 0x00, 0x00, 0xF4, 0x04, 0x35, 0x3F  // sphere .5 .5 0 r
    };
    // clang-format on
    std::memcpy(file, header, sizeof header);
    const Qword chain[7] = {
        {dma::tag(6, dma::Id::ret), dword(vif::nop(), vif::nop())},
        qword(vif::stcycl(1, 1), vif::itop(3), vif::nop(), vif::unpackV4_32(0, 4, true)),
        qword(floatBits(0), floatBits(1), floatBits(0), floatBits(0)), // x, the fourth a copy of the third
        qword(floatBits(0), floatBits(0), floatBits(1), floatBits(1)), // y
        qword(floatBits(0), floatBits(0), floatBits(0), floatBits(0)), // z
        qword(VuMesh::NO_KICK, VuMesh::NO_KICK, VuMesh::KICK, VuMesh::NO_KICK),
        qword(vif::mscnt(), vif::nop(), vif::nop(), vif::nop()),
    };
    std::memcpy(file + 80, chain, sizeof chain);

    const VuMesh mesh(file);
    CHECK_EQ(mesh.attributes(), VuMesh::position);
    CHECK(mesh.has(VuMesh::position));
    CHECK(!mesh.has(VuMesh::normal) && !mesh.has(VuMesh::st0) && !mesh.has(VuMesh::st1) && !mesh.has(VuMesh::color));
    CHECK_EQ(mesh.groupQwords(), 4);
    CHECK_EQ(mesh.packetVertices(), 64);
    CHECK_EQ(mesh.packetQwords(), 64);
    CHECK_EQ(mesh.packetCount(), 1);
    CHECK_EQ(mesh.vertexCount(), 3);
    CHECK_EQ(mesh.triangleCount(), 1);
    CHECK(mesh.header().boundsMin[0] == 0.0f && mesh.header().boundsMin[3] == 1.0f);
    CHECK(
        mesh.header().boundsMax[0] == 1.0f && mesh.header().boundsMax[1] == 1.0f && mesh.header().boundsMax[2] == 0.0f);
    CHECK(mesh.header().sphere[0] == 0.5f && mesh.header().sphere[1] == 0.5f && mesh.header().sphere[2] == 0.0f);
    CHECK(mesh.header().sphere[3] >= std::sqrt(0.5f) && mesh.header().sphere[3] < 0.70711f);
    CHECK_EQ(mesh.chainQwords(), 7);
    CHECK(mesh.chain() == reinterpret_cast<const Qword *>(file + 80));

    // The words of the chain, as endgame/graphics/include/graphics/mesh.h gives them.
    uint32_t words[7 * 4];
    std::memcpy(words, file + 80, sizeof words);
    CHECK_EQ(words[0], 0x60000006); // ret, 6 qwords
    CHECK_EQ(words[1], 0);          // no address
    CHECK_EQ(words[4], 0x01000101); // STCYCL CL 1, WL 1
    CHECK_EQ(words[5], 0x04000003); // ITOP 3
    CHECK_EQ(words[7], 0x6C048000); // UNPACK V4-32 of 4 qwords to TOPS + 0
    CHECK_EQ(words[20], 0x47008000);
    CHECK_EQ(words[22], 0);
    CHECK_EQ(words[24], 0x17000000); // MSCNT

    // NO_KICK carries ADC, bit 15 of an XYZ2's last word, both as it stands and through FTOI0.
    CHECK_EQ(gif::packedXyz2(0, 0, 0, true).hi >> 32, 0x8000);
    CHECK((VuMesh::NO_KICK & 0x8000) != 0 && (VuMesh::NO_KICK & 0xFFFF) == 0x8000);
    CHECK_EQ((uint32_t)std::bit_cast<float>(VuMesh::NO_KICK), 0x8080);
    CHECK((VuMesh::KICK & 0x8000) == 0 && (uint32_t)std::bit_cast<float>(VuMesh::KICK) == 0);

    CHECK_EQ(VuMesh::groupQwordsFor(VuMesh::position), 4);
    CHECK_EQ(VuMesh::groupQwordsFor(VuMesh::position | VuMesh::normal), 7);
    CHECK_EQ(VuMesh::groupQwordsFor(VuMesh::position | VuMesh::st0), 6);
    CHECK_EQ(VuMesh::groupQwordsFor(VuMesh::position | VuMesh::st1 | VuMesh::color), 10);
    CHECK_EQ(VuMesh::groupQwordsFor(VuMesh::position | VuMesh::normal | VuMesh::st0 | VuMesh::st1 | VuMesh::color), 15);
}

void testPrivilegedEncoders()
{
    using namespace gs::priv;
    CHECK_EQ(pmode(false, true, true, true, false, 0xFF), ref::pmode(0, 1, 1, 1, 0, 0xFF));
    CHECK_EQ(pmode(false, true, true, true, false, 0xFF), 0xFF66);
    CHECK_EQ(pmode(true, true, false, false, true, 0), ref::pmode(1, 1, 0, 0, 1, 0));
    CHECK_EQ(smode2(true, false), ref::smode2(1, 0, 0));
    CHECK_EQ(smode2(true, true, 3), ref::smode2(1, 1, 3));
    CHECK_EQ(dispfb(140, 10, gs::PSMCT32), ref::dispfb(140, 10, 0, 0, 0));
    CHECK_EQ(dispfb(~0u, ~0u, ~0u, ~0u, ~0u), ref::dispfb(~0u, ~0u, ~0u, ~0u, ~0u));
    CHECK_EQ(display(636, 50, 2, 0, 1919, 447), ref::display(636, 50, 2, 0, 1919, 447));
    CHECK_EQ(display(~0u, ~0u, ~0u, ~0u, ~0u, ~0u), ref::display(~0u, ~0u, ~0u, ~0u, ~0u, ~0u));
    CHECK_EQ(bgcolor(1, 2, 3), ref::bgcolor(1, 2, 3));
    CHECK_EQ(CSR, ref::gsRegCsr());
    CHECK_EQ(PMODE, ref::gsRegPmode());
    CHECK_EQ(csrFinish, 2);
    CHECK_EQ(csrVsint, 8);
    CHECK_EQ(csrReset, 0x200);
}

void testGIF()
{
    // The cube's tag: 36 loops, EOP, PRE with a Gouraud triangle, PACKED, two registers.
    const Qword tag = gif::tag(
        36, true, true, gs::prim(gs::Prim::triangle, true), gif::Flg::packed, 2, gif::regs(gif::RGBAQ, gif::XYZ2));
    CHECK_EQ(tag.lo, ref::gifTag(36, 1, 1, 0xB, 0, 2));
    CHECK_EQ(tag.hi, 0x51);
    CHECK_EQ(tag.lo, 0x2005C00000008024ull); // NREG 2, PRIM 0xB<<47, PRE, EOP, NLOOP 36

    const Qword ad = gif::adTag(9);
    CHECK_EQ(ad.lo, ref::gifTag(9, 1, 0, 0, 0, 1));
    CHECK_EQ(ad.hi, 0xE);
    CHECK_EQ(gif::adTag(1, false).lo, ref::gifTag(1, 0, 0, 0, 0, 1));
    CHECK_EQ(gif::tag(0x7FFF, true, true, 0x7FF, gif::Flg::image, 0xF, 0).lo, ref::gifTag(0x7FFF, 1, 1, 0x7FF, 2, 0xF));

    CHECK_EQ(gif::regs(gif::AD, gif::NOP, gif::ST, gif::PRIM), 0x2FE); // first descriptor lowest
    CHECK_EQ(gif::ad(gs::FRAME_1, 0x1234).lo, 0x1234);
    CHECK_EQ(gif::ad(gs::FRAME_1, 0x1234).hi, 0x4C);

    const Qword c = gif::packedRgbaq(0x11, 0x22, 0x33, 0x80);
    CHECK_EQ(c.lo, 0x0000002200000011ull);
    CHECK_EQ(c.hi, 0x0000008000000033ull);
    const Qword v = gif::packedXyz2(0x1234, 0x5678, 0x9ABCDEF0);
    CHECK_EQ(v.lo, 0x0000567800001234ull);
    CHECK_EQ(v.hi, 0x000000009ABCDEF0ull);
    CHECK_EQ(gif::packedXyz2(0, 0, 0, true).hi, 0x0000800000000000ull);
}

void testVIF()
{
    CHECK_EQ(vif::unpackV4_32(0, 4, true), 0x6C048000);
    CHECK_EQ(vif::unpackV4_32(0, 4, true), ref::vifCode(0x8000, 4, ref::vifUnpackCmd(0, 3, 0), 0));
    CHECK_EQ(vif::unpackV4_32(16, 72, false), ref::vifCode(16, 72, ref::vifUnpackCmd(0, 3, 0), 0));
    CHECK_EQ(vif::unpackV4_32(88, 1, false, true, true), ref::vifCode(88 | 0x4000, 1, ref::vifUnpackCmd(1, 3, 0), 0));
    CHECK_EQ(vif::stcycl(1, 1), ref::vifCode(0x0101, 0, ref::vifCmdStcycl(), 0));
    CHECK_EQ(vif::mscalf(0), ref::vifCode(0, 0, ref::vifCmdMscalf(), 0));
    CHECK_EQ(vif::mscalf(0), 0x15000000);
    CHECK_EQ(vif::flush(), ref::vifCode(0, 0, ref::vifCmdFlush(), 0));
    CHECK_EQ(vif::direct(10), ref::vifCode(10, 0, ref::vifCmdDirect(), 0));
    CHECK_EQ(vif::direct(65536), 0x50000000);
    CHECK_EQ(vif::mpg(256, 0), ref::vifCode(0, 0, ref::vifCmdMpg(), 0));
    CHECK_EQ(vif::mpg(44, 0), 0x4A2C0000);
    CHECK_EQ(vif::mpg(1, 100), 0x4A010064);
    CHECK_EQ(vif::base(0), 0x03000000);
    CHECK_EQ(vif::offset(8), 0x02000008);
    CHECK_EQ(vif::nop(), 0);
    CHECK_EQ(vif::code(0x7F, 0xFF, 0xFFFF, true), 0xFFFFFFFF);
}

void testDMA()
{
    CHECK_EQ(dma::tag(10, dma::Id::ref, 0x00123450), ref::dmaTag(10, 0, ref::dmaIdRef(), 0, 0x00123450, 0));
    CHECK_EQ(dma::tag(2, dma::Id::refe, 0x01FFFFF0), ref::dmaTag(2, 0, ref::dmaIdRefe(), 0, 0x01FFFFF0, 0));
    CHECK_EQ(dma::tag(5, dma::Id::cnt), ref::dmaTag(5, 0, ref::dmaIdCnt(), 0, 0, 0));
    CHECK_EQ(dma::tag(0xFFFF, dma::Id::end, 0x7FFFFFFF, true, true), ref::dmaTag(0xFFFF, 0, 7, 1, 0x7FFFFFFF, 1));
    CHECK_EQ(dma::tag(5, dma::Id::cnt), 0x10000005);
    CHECK_EQ(dma::CHCR(dma::Channel::vif1), 0x10009000);
    CHECK_EQ(dma::TADR(dma::Channel::gif), 0x1000A030);
    CHECK_EQ(dma::chcrDirFromMemory | dma::chcrModeChain | dma::chcrTte | dma::chcrStr, 0x145);
}

void testPacket()
{
    alignas(16) Qword storage[8]{};
    Packet p(storage, 8);
    CHECK_EQ(p.qwords(), 0);
    CHECK(p.qwordAligned());

    p.alignForMpg();
    CHECK_EQ(p.words(), 1); // word 0 -> 1
    p.alignForMpg();
    CHECK_EQ(p.words(), 1); // already odd
    p.word(1);
    p.alignForMpg();
    CHECK_EQ(p.words(), 3); // word 2 -> 3
    p.alignQword();
    CHECK_EQ(p.words(), 4);
    p.alignForDirect();
    CHECK_EQ(p.words(), 7); // word 4 -> 7
    p.alignForDirect();
    CHECK_EQ(p.words(), 7);
    p.word(2);
    CHECK_EQ(p.qwords(), 2);
    CHECK_EQ(storage[0].lo, 0x0000000100000000ull); // word 1 holds the 1 written above

    p.reset();
    const uint32_t t = p.reserveQwords(2);
    CHECK_EQ(t, 0);
    p.word(0xAAAA);
    CHECK_EQ(p.qwords(), 3); // 9 words round up to 3 qwords
    p.alignQword(0x5555);
    CHECK_EQ(p.words(), 12);
    p.setQword(1, 0x1122334455667788ull, 0x99AABBCCDDEEFF00ull);
    CHECK_EQ(storage[1].lo, 0x1122334455667788ull);
    CHECK_EQ(storage[1].hi, 0x99AABBCCDDEEFF00ull);
    CHECK_EQ(storage[2].lo, 0x000055550000AAAAull);
    CHECK_EQ(storage[2].hi, 0x0000555500005555ull);

    p.reset();
    p.gifTag(gif::adTag(1));
    p.ad(gs::FINISH, gs::finish());
    CHECK_EQ(p.qwords(), 2);
    CHECK_EQ(storage[1].hi, 0x61);
}

// [t102] The eight display configurations, and the pages each buffer comes to by hand: a page is
// 64 pixels wide, and 32 lines at 32 bits a pixel or 64 at 16, so 640 pixels are 10 pages across
// and 512 are 8, and 512 lines are 16 rows of pages or 8, and 480 lines 15 or 8 (7.5 rounded up).
struct LayoutCase
{
    DisplayConfig config;
    uint32_t height;
    uint32_t backPages;
    uint32_t frontPages;
    uint32_t depthPages;
};

constexpr LayoutCase LAYOUT_CASES[] = {
    {{VideoStandard::pal, 640, 32}, 512, 160, 80, 160},  {{VideoStandard::pal, 640, 16}, 512, 160, 80, 80},
    {{VideoStandard::ntsc, 640, 32}, 480, 150, 80, 150}, {{VideoStandard::ntsc, 640, 16}, 480, 150, 80, 80},
    {{VideoStandard::pal, 512, 32}, 512, 128, 64, 128},  {{VideoStandard::pal, 512, 16}, 512, 128, 64, 64},
    {{VideoStandard::ntsc, 512, 32}, 480, 120, 64, 120}, {{VideoStandard::ntsc, 512, 16}, 480, 120, 64, 64},
};

void testGsLayout()
{
    // The default is the ticket's: PAL, 640 wide, a 32-bit Z buffer.
    const DisplayConfig standard;
    CHECK(standard.standard == VideoStandard::pal && standard.width == 640 && standard.depthBits == 32);
    CHECK(valid(standard));
    CHECK(!valid(DisplayConfig{VideoStandard::pal, 320, 32}));
    CHECK(!valid(DisplayConfig{VideoStandard::pal, 576, 32}));
    CHECK(!valid(DisplayConfig{VideoStandard::ntsc, 640, 24}));
    CHECK(!valid(DisplayConfig{VideoStandard::ntsc, 640, 0}));

    for (const LayoutCase &c : LAYOUT_CASES)
    {
        CHECK(valid(c.config));
        const GsLayout layout = makeGsLayout(c.config);
        const bool depth16 = c.config.depthBits == 16;
        CHECK_EQ(layout.extent.width, c.config.width);
        CHECK_EQ(layout.extent.height, c.height);
        CHECK_EQ(extentFor(c.config).width, c.config.width);
        CHECK_EQ(extentFor(c.config).height, c.height);
        CHECK_EQ(layout.width64 * 64, c.config.width);

        // Back, front, depth, textures: one after another from page 0 with nothing between.
        CHECK_EQ(layout.back.page, 0);
        CHECK_EQ(layout.back.pages, c.backPages);
        CHECK_EQ(layout.front.page, c.backPages);
        CHECK_EQ(layout.front.pages, c.frontPages);
        CHECK_EQ(layout.depth.page, c.backPages + c.frontPages);
        CHECK_EQ(layout.depth.pages, c.depthPages);
        CHECK_EQ(layout.texturePage, c.backPages + c.frontPages + c.depthPages);
        CHECK_EQ(layout.texturePage + layout.texturePages, GS_PAGES);
        CHECK(layout.texturePage < GS_PAGES);

        // The formats: one Z format group (GS p.26), and the depth scale that goes with the Z.
        CHECK_EQ(layout.back.psm, 0x00);                   // PSMCT32
        CHECK_EQ(layout.front.psm, 0x0A);                  // PSMCT16S
        CHECK_EQ(layout.depth.psm, depth16 ? 0x0A : 0x00); // PSMZ16S, PSMZ32: ZBUF.PSM is the low 4 bits
        CHECK(layout.depthMax == (depth16 ? 65535.0f : 16777216.0f));

        // Each buffer holds its pixels in 8 KB pages, with less than a row of pages to spare.
        const uint32_t pixels = c.config.width * c.height;
        const uint32_t row32 = c.config.width / 64 * 8192;
        CHECK(layout.back.pages * 8192 >= pixels * 4 && layout.back.pages * 8192 < pixels * 4 + row32);
        CHECK(layout.front.pages * 8192 >= pixels * 2 && layout.front.pages * 8192 < pixels * 2 + row32);
        const uint32_t depthBytes = pixels * (depth16 ? 2 : 4);
        CHECK(layout.depth.pages * 8192 >= depthBytes && layout.depth.pages * 8192 < depthBytes + row32);
    }

    // The largest layout leaves 112 pages for textures, the smallest 264.
    CHECK_EQ(makeGsLayout(DisplayConfig{VideoStandard::pal, 640, 32}).texturePages, 112);
    CHECK_EQ(makeGsLayout(DisplayConfig{VideoStandard::ntsc, 512, 16}).texturePages, 264);
}

// [t102] The read circuit shows the front buffer, 2560 video clocks wide whatever its width.
void testDisplayRegisters()
{
    for (const LayoutCase &c : LAYOUT_CASES)
    {
        const GsLayout layout = makeGsLayout(c.config);
        const DisplayRegisters registers = displayRegisters(c.config, layout);
        const bool pal = c.config.standard == VideoStandard::pal;
        const uint32_t magh = c.config.width == 640 ? 3 : 4;
        CHECK_EQ(registers.dispfb, ref::dispfb(c.backPages, c.config.width / 64, 0x0A, 0, 0));
        CHECK_EQ(registers.display, ref::display(pal ? 656 : 636, pal ? 72 : 34, magh, 0, 2559, pal ? 511 : 479));
        CHECK_EQ((magh + 1) * c.config.width, 2560);
    }
}

// A GS packet for the host: the qwords one of gs_layout.cpp's writers makes.
struct HostPacket
{
    alignas(16) Qword storage[128] = {};
    Packet packet{storage, 128};

    // How many times the packet writes a register, and the value it writes the nth time.
    uint32_t count(gs::Reg reg) const
    {
        uint32_t n = 0;
        for (uint32_t i = 1; i < packet.qwords(); ++i)
            n += storage[i].hi == (uint64_t)reg ? 1 : 0;
        return n;
    }

    uint64_t value(
        gs::Reg reg,
        uint32_t nth = 0) const
    {
        for (uint32_t i = 1; i < packet.qwords(); ++i)
            if (storage[i].hi == (uint64_t)reg && nth-- == 0)
                return storage[i].lo;
        return ~0ull;
    }

    // One GIFtag of A+D writes that ends the packet, counting every qword after it.
    bool wellFormed() const
    {
        const Qword want = gif::adTag(packet.qwords() - 1);
        return packet.qwordAligned() && storage[0].lo == want.lo && storage[0].hi == want.hi &&
               (storage[0].lo & 0x7FFF) == packet.qwords() - 1 && (storage[0].lo >> 15 & 1) == 1;
    }
};

// [t102] The packets the Presenter sends: the environment of a frame, the copy from the back
// buffer to the front, and the first clear of the front buffer.
void testGsPackets()
{
    for (const LayoutCase &c : LAYOUT_CASES)
    {
        const GsLayout layout = makeGsLayout(c.config);
        const uint32_t width = c.config.width;
        const uint32_t height = c.height;
        const uint32_t fbw = width / 64;
        const uint32_t depthPage = c.backPages + c.frontPages;
        const uint32_t zpsm = c.config.depthBits == 16 ? 0xA : 0x0;

        // Context 1 draws into the back buffer, and the middle of it is 2048, 2048.
        HostPacket environment;
        writeEnvironment(environment.packet, layout);
        CHECK_EQ(environment.packet.qwords(), ENVIRONMENT_QWORDS);
        CHECK(environment.wellFormed());
        CHECK_EQ(environment.value(gs::FRAME_1), ref::frame(0, fbw, 0x00, 0));
        CHECK_EQ(environment.value(gs::ZBUF_1), ref::zbuf(depthPage, zpsm, 0));
        CHECK_EQ(environment.value(gs::XYOFFSET_1), ref::xyoffset((2048 - width / 2) << 4, (2048 - height / 2) << 4));
        CHECK_EQ(environment.value(gs::SCISSOR_1), ref::scissor(0, width - 1, 0, height - 1));
        CHECK_EQ(environment.value(gs::TEST_1), ref::test(0, 0, 0, 0, 0, 0, 1, 2));
        CHECK_EQ(environment.value(gs::DTHE), 0); // never dithered: the back buffer is 32-bit
        CHECK_EQ(environment.count(gs::FRAME_2), 0);

        // The copy: context 2 draws into the front buffer, leaves Z alone, and reads the back
        // buffer as a texture the size of the power of two that holds it.
        HostPacket copy;
        writeCopy(copy.packet, layout);
        CHECK_EQ(copy.packet.qwords(), copyQwords(layout));
        CHECK_EQ(copy.packet.qwords(), 18 + 4 * (width / 32));
        CHECK(copy.wellFormed());
        CHECK_EQ(copy.value(gs::FRAME_2), ref::frame(c.backPages, fbw, 0x0A, 0));
        CHECK_EQ(copy.value(gs::ZBUF_2), ref::zbuf(depthPage, zpsm, 1));
        CHECK_EQ(copy.value(gs::TEST_2), ref::test(0, 0, 0, 0, 0, 0, 1, 1));
        CHECK_EQ(copy.value(gs::XYOFFSET_2), 0);
        CHECK_EQ(copy.value(gs::SCISSOR_2), ref::scissor(0, width - 1, 0, height - 1));
        const uint32_t tw = width == 640 ? 10 : 9; // 1024 or 512 texels
        CHECK_EQ(copy.value(gs::TEX0_2), ref::tex0(0, fbw, 0x00, tw, 9, 0, 1, 0, 0, 0, 0, 0));
        CHECK_EQ(copy.value(gs::TEX1_2), ref::tex1(1, 0, 0, 0, 0, 0, 0));
        CHECK_EQ(copy.value(gs::CLAMP_2), ref::clamp(1, 1, 0, 0, 0, 0));
        CHECK_EQ(copy.value(gs::DIMX), 0x6071243571603524ull);
        CHECK_EQ(copy.value(gs::PRIM), 0x316); // sprite, TME, FST, CTXT
        CHECK_EQ(copy.value(gs::PRIM), ref::prim(6, 0, 1, 0, 0, 0, 1, 1, 0));

        // Nothing of context 1's is written, so a renderer's textures and tests are as it left them.
        for (gs::Reg reg :
             {gs::FRAME_1, gs::ZBUF_1, gs::XYOFFSET_1, gs::SCISSOR_1, gs::TEST_1, gs::TEX0_1, gs::TEX1_1, gs::CLAMP_1,
              gs::ALPHA_1, gs::FBA_1})
            CHECK_EQ(copy.count(reg), 0);

        // Dithering is on for the sprites and off again in the packet's last qword.
        CHECK_EQ(copy.count(gs::DTHE), 2);
        CHECK_EQ(copy.value(gs::DTHE, 0), 1);
        CHECK_EQ(copy.value(gs::DTHE, 1), 0);
        const uint32_t last = copy.packet.qwords() - 1;
        CHECK(copy.storage[last].hi == (uint64_t)gs::DTHE && copy.storage[last].lo == 0);

        // The sprites: 32 pixels wide from a multiple of 32, edge to edge across the buffer and
        // its full height, each corner's UV half a texel on from its XY, and a UV before each XYZ2.
        const uint32_t strips = width / 32;
        CHECK_EQ(copy.count(gs::XYZ2), 2 * strips);
        CHECK_EQ(copy.count(gs::UV), 2 * strips);
        bool edgeToEdge = true;
        bool texelToPixel = true;
        bool uvFirst = true;
        for (uint32_t strip = 0; strip < strips; ++strip)
        {
            const uint32_t x0 = strip * 32;
            const uint32_t x1 = x0 + 32;
            edgeToEdge = edgeToEdge && copy.value(gs::XYZ2, 2 * strip) == ref::xyz(x0 << 4, 0, 0) &&
                         copy.value(gs::XYZ2, 2 * strip + 1) == ref::xyz(x1 << 4, height << 4, 0);
            texelToPixel = texelToPixel && copy.value(gs::UV, 2 * strip) == ref::uv((x0 << 4) + 8, 8) &&
                           copy.value(gs::UV, 2 * strip + 1) == ref::uv((x1 << 4) + 8, (height << 4) + 8);
        }
        for (uint32_t i = 1; i < copy.packet.qwords(); ++i)
            if (copy.storage[i].hi == (uint64_t)gs::XYZ2)
                uvFirst = uvFirst && copy.storage[i - 1].hi == (uint64_t)gs::UV;
        CHECK(edgeToEdge);
        CHECK(texelToPixel);
        CHECK(uvFirst);
        CHECK_EQ(copy.value(gs::XYZ2, 2 * strips - 1), ref::xyz(width << 4, height << 4, 0));

        // The first clear: one black sprite over the front buffer, in context 2, undithered.
        HostPacket clear;
        writeFrontClear(clear.packet, layout);
        CHECK_EQ(clear.packet.qwords(), FRONT_CLEAR_QWORDS);
        CHECK(clear.wellFormed());
        CHECK_EQ(clear.value(gs::FRAME_2), ref::frame(c.backPages, fbw, 0x0A, 0));
        CHECK_EQ(clear.value(gs::ZBUF_2), ref::zbuf(depthPage, zpsm, 1));
        CHECK_EQ(clear.value(gs::PRIM), 0x206); // sprite, CTXT
        CHECK_EQ(clear.value(gs::RGBAQ) & 0xFFFFFF, 0);
        CHECK_EQ(clear.value(gs::DTHE), 0);
        CHECK_EQ(clear.count(gs::XYZ2), 2);
        CHECK_EQ(clear.value(gs::XYZ2, 0), 0);
        CHECK_EQ(clear.value(gs::XYZ2, 1), ref::xyz(width << 4, height << 4, 0));
        CHECK_EQ(clear.count(gs::FRAME_1), 0);
    }
}

// The cube's projection: every corner lands inside the window with Z in (0, Z_MAX], for both
// video modes and all the way round the orbit. The numbers mirror s01_cube.cpp.
void testCubeProjection()
{
    const float zMax = 16777216.0f;
    const float fov = 45.0f * 3.14159265f / 180.0f;
    const uint32_t sizes[2][2] = {{640, 448}, {640, 512}};
    int outside = 0;
    for (const auto &size : sizes)
    {
        const float w = (float)size[0], h = (float)size[1];
        const float originX = 2048 - w / 2, originY = 2048 - h / 2;
        const Mat4 vp = gsViewport(w, h, zMax) * perspective(fov, 4.0f / 3.0f, 1.0f, 20.0f);
        for (int step = 0; step < 64; ++step)
        {
            const float t = (float)step * 0.1f;
            const Vec3 eye{5.0f * std::sin(t), 3.0f, 5.0f * std::cos(t)};
            const Mat4 m = vp * lookAt(eye, Vec3{0, 0, 0}, Vec3{0, 1, 0});
            for (int corner = 0; corner < 8; ++corner)
            {
                const Vec4 c =
                    m * Vec4{corner & 1 ? 1.0f : -1.0f, corner & 2 ? 1.0f : -1.0f, corner & 4 ? 1.0f : -1.0f, 1.0f};
                const float x = c.x / c.w, y = c.y / c.w, z = c.z / c.w;
                if (!(c.w > 0 && x >= originX && x <= originX + w && y >= originY && y <= originY + h && z > 0 &&
                      z <= zMax))
                    ++outside;
            }
        }
    }
    CHECK_EQ(outside, 0);

    // The centre of the view projects to the centre of the screen, near maps to zMax, far to 0.
    const Mat4 vp = gsViewport(640, 448, zMax) * perspective(fov, 4.0f / 3.0f, 1.0f, 20.0f);
    const Vec4 nearPoint = vp * Vec4{0, 0, -1.0f, 1};
    const Vec4 farPoint = vp * Vec4{0, 0, -20.0f, 1};
    CHECK(std::fabs(nearPoint.x / nearPoint.w - 2048.0f) < 1e-3f);
    CHECK(std::fabs(nearPoint.y / nearPoint.w - 2048.0f) < 1e-3f);
    CHECK(std::fabs(nearPoint.z / nearPoint.w - zMax) < 4.0f);
    CHECK(std::fabs(farPoint.z / farPoint.w) < 4.0f);
    // A point to the right and above the axis goes right and up on screen (GS y grows downwards).
    const Vec4 upRight = vp * Vec4{1, 1, -5.0f, 1};
    CHECK(upRight.x / upRight.w > 2048.0f);
    CHECK(upRight.y / upRight.w < 2048.0f);

    // lookAt puts the eye at the origin of view space, looking down -z.
    const Vec3 eye{3, 4, 5};
    const Mat4 view = lookAt(eye, Vec3{0, 0, 0}, Vec3{0, 1, 0});
    const Vec4 e = view * Vec4{eye.x, eye.y, eye.z, 1};
    CHECK(std::fabs(e.x) < 1e-5f && std::fabs(e.y) < 1e-5f && std::fabs(e.z) < 1e-5f);
    const Vec4 target = view * Vec4{0, 0, 0, 1};
    CHECK(std::fabs(target.x) < 1e-5f && std::fabs(target.y) < 1e-5f && target.z < 0);

    // Matrix memory layout: column c, row r is m[c][r], and columns are what VU1 loads.
    const Mat4 i = Mat4::identity();
    CHECK_EQ(floatBits(i.column(3)[3]), floatBits(1.0f));
    CHECK_EQ(floatBits(gsViewport(640, 448, zMax).column(3)[0]), floatBits(2048.0f));
}

// A .ems file that is a header and a chain of one ret tag, shaped as the bunny's is unless told
// otherwise: positions and normals, in packets of up to 128 vertices.
struct MeshFile
{
    alignas(16) uint8_t bytes[sizeof(VuMeshHeader) + 2 * sizeof(Qword)]{};

    explicit MeshFile(
        uint16_t attributes = VuMesh::position | VuMesh::normal,
        uint16_t packetVertices = 128)
    {
        VuMeshHeader header{};
        std::memcpy(header.magic, "VUMS", 4);
        header.version = 1;
        header.chainOffset = sizeof header;
        header.chainQwords = 2;
        header.attributes = attributes;
        header.groupQwords = (uint16_t)VuMesh::groupQwordsFor(attributes);
        header.packetVertices = packetVertices;
        header.packetQwords = (uint16_t)(packetVertices / 4 * header.groupQwords);
        header.packetCount = 1;
        header.vertexCount = 3;
        header.triangleCount = 1;
        header.sphere[3] = 1.0f;
        std::memcpy(bytes, &header, sizeof header);
        const Qword chain[2] = {
            {dma::tag(1, dma::Id::ret), dword(vif::nop(), vif::nop())},
            qword(vif::mscnt(), vif::nop(), vif::nop(), vif::nop()),
        };
        std::memcpy(bytes + sizeof header, chain, sizeof chain);
    }
};

// A light and a material whose sums come out well away from whole numbers, so that the last bit
// of a float decides nothing.
bunny_vu1::Lighting testLighting(
    const Vec3 &toLight,
    const Vec3 &toViewer)
{
    bunny_vu1::Lighting lighting{};
    lighting.toLight = toLight;
    lighting.toViewer = toViewer;
    const float ambient[3] = {10.25f, 20.25f, 30.25f};
    const float diffuse[3] = {100.5f, 50.5f, 25.5f};
    const float specular[3] = {64.0f, 32.0f, 16.0f};
    for (int i = 0; i < 3; ++i)
    {
        lighting.ambient[i] = ambient[i];
        lighting.diffuse[i] = diffuse[i];
        lighting.specular[i] = specular[i];
    }
    return lighting;
}

// What s04_bunny_vu1.h tells the microprogram: s04_bunny_vu1.vcl reads the constants by qword
// number, 0 to 11, and builds each GIFtag from the one it is given.
void testBunnyConstants()
{
    using bunny_vu1::Constants;
    CHECK_EQ(offsetof(Constants, objectToGs), 0 * 16);
    CHECK_EQ(offsetof(Constants, toLight), 4 * 16);
    CHECK_EQ(offsetof(Constants, toViewer2), 5 * 16);
    CHECK_EQ(offsetof(Constants, lightDotViewer), 6 * 16);
    CHECK_EQ(offsetof(Constants, ambient), 7 * 16);
    CHECK_EQ(offsetof(Constants, diffuse), 8 * 16);
    CHECK_EQ(offsetof(Constants, specular), 9 * 16);
    CHECK_EQ(offsetof(Constants, gifTag), 10 * 16);
    CHECK_EQ(offsetof(Constants, outputOffset), 11 * 16);    // x of qword 11
    CHECK_EQ(offsetof(Constants, endOfPacket), 11 * 16 + 4); // y

    // VU memory: the constants, then two buffers of a packet and the GS packet made of it.
    const MeshFile file;
    const VuMesh mesh(file.bytes);
    CHECK(bunny_vu1::draws(mesh));
    CHECK_EQ(mesh.packetQwords(), 224);
    CHECK_EQ(bunny_vu1::bufferQwords(mesh), 224 + 1 + 2 * 128);
    CHECK(bunny_vu1::BUFFERS >= bunny_vu1::CONSTANTS + bunny_vu1::CONSTANT_QWORDS);
    CHECK(bunny_vu1::BUFFERS + 2 * bunny_vu1::bufferQwords(mesh) <= 1024);

    // It does not draw a mesh with other attributes, or one whose packets leave no room: at 132
    // vertices the buffers end at qword 1008, at 136 they would end at 1038.
    const MeshFile positionsOnly(VuMesh::position);
    const MeshFile textured(VuMesh::position | VuMesh::normal | VuMesh::st0);
    const MeshFile largest(VuMesh::position | VuMesh::normal, 132);
    const MeshFile tooLarge(VuMesh::position | VuMesh::normal, 136);
    CHECK(!bunny_vu1::draws(VuMesh(positionsOnly.bytes)));
    CHECK(!bunny_vu1::draws(VuMesh(textured.bytes)));
    CHECK(bunny_vu1::draws(VuMesh(largest.bytes)));
    CHECK(!bunny_vu1::draws(VuMesh(tooLarge.bytes)));

    // The GIFtag: a Gouraud-shaded triangle strip, RGBAQ and XYZ2 for each vertex, EOP.
    const Qword tag = bunny_vu1::gifTag(128);
    CHECK_EQ(tag.lo, ref::gifTag(128, 1, 1, 0xC, 0, 2));
    CHECK_EQ(tag.hi, 0x51);

    // The constants themselves. The matrix goes in with its Z row a sixteenth, the rest untouched.
    Mat4 matrix;
    for (int column = 0; column < 4; ++column)
        for (int row = 0; row < 4; ++row)
            matrix.m[column][row] = (float)(1 + column * 4 + row);
    const Vec3 toLight{0.0f, 1.0f, 0.0f};
    const Vec3 toViewer{0.6f, 0.8f, 0.0f};
    const Constants c = bunny_vu1::makeConstants(matrix, testLighting(toLight, toViewer), mesh);
    bool matrixAsGiven = true;
    for (int column = 0; column < 4; ++column)
        for (int row = 0; row < 4; ++row)
            matrixAsGiven = matrixAsGiven &&
                            c.objectToGs.m[column][row] == matrix.m[column][row] * (row == 2 ? 1.0f / 16.0f : 1.0f);
    CHECK(matrixAsGiven);
    CHECK(c.toLight[0] == 0.0f && c.toLight[1] == 1.0f && c.toLight[2] == 0.0f);
    CHECK(c.toLight[3] == 8.0f); // the gate, where nobody set another
    CHECK(c.toViewer2[0] == 1.2f && c.toViewer2[1] == 1.6f && c.toViewer2[2] == 0.0f && c.toViewer2[3] == 0.0f);
    CHECK(
        c.lightDotViewer[0] == 0.8f && c.lightDotViewer[1] == 0.8f && c.lightDotViewer[2] == 0.8f &&
        c.lightDotViewer[3] == 0.8f);
    CHECK(c.ambient[0] == 10.25f && c.ambient[1] == 20.25f && c.ambient[2] == 30.25f);
    CHECK(c.ambient[3] == 128.0f); // the alpha of every vertex: the GS's 1.0
    CHECK(c.diffuse[0] == 100.5f && c.diffuse[1] == 50.5f && c.diffuse[2] == 25.5f && c.diffuse[3] == 0.0f);
    CHECK(c.specular[0] == 64.0f && c.specular[1] == 32.0f && c.specular[2] == 16.0f && c.specular[3] == 0.0f);
    CHECK_EQ(c.outputOffset, 224);
    CHECK_EQ(c.endOfPacket, 0x8000);
    CHECK(c.unused[0] == 0 && c.unused[1] == 0);

    // The microprogram writes the tag it is given and then stores the vertex count ORed with
    // endOfPacket over its first word, a 16-bit integer in a 32-bit field. That makes the tag of
    // every count only because nothing else of a GIFtag lives in that word.
    CHECK_EQ(c.gifTag.lo, bunny_vu1::gifTag(0).lo);
    CHECK_EQ(c.gifTag.hi, bunny_vu1::gifTag(0).hi);
    bool tagsAsBuilt = true;
    for (uint32_t vertices = 1; vertices <= 128; ++vertices)
    {
        const Qword want = bunny_vu1::gifTag(vertices);
        tagsAsBuilt = tagsAsBuilt && (uint32_t)want.lo == (vertices | c.endOfPacket) &&
                      want.lo >> 32 == c.gifTag.lo >> 32 && want.hi == c.gifTag.hi;
    }
    CHECK(tagsAsBuilt);
}

// A frame that draws a mesh: the VIF codes bunny_vu1::draw() writes, and the chain that
// FrameState::call() makes of the frame's content (conductor.cpp has the picture).
void testBunnyFrame()
{
    const MeshFile file;
    const VuMesh mesh(file.bytes);
    const bunny_vu1::Constants constants =
        bunny_vu1::makeConstants(Mat4::identity(), testLighting(Vec3{0, 1, 0}, Vec3{0, 1, 0}), mesh);

    // A frame as Conductor::beginChain() leaves it: four tags, and the content after them.
    FrameState frame(64);
    Packet &p = frame.packet();
    frame.copyTag = p.reserveQwords(1);
    frame.environmentTag = p.reserveQwords(1);
    frame.clearTag = p.reserveQwords(1);
    frame.contentTag = p.reserveQwords(1);
    frame.contentStart = p.qwords();

    bunny_vu1::draw(frame, mesh, constants);

    // The codes: wait for the microprogram, two buffers, the constants, start the microprogram.
    uint32_t words[14 * 4];
    std::memcpy(words, p.data() + 4, sizeof words);
    CHECK_EQ(words[0], 0x10000000); // FLUSHE
    CHECK_EQ(words[1], 0x03000010); // BASE 16
    CHECK_EQ(words[2], 0x020001E1); // OFFSET 481
    CHECK_EQ(words[3], 0x01000101); // STCYCL CL 1, WL 1
    CHECK_EQ(words[4], 0x6C0C0000); // UNPACK V4-32 of 12 qwords to address 0
    CHECK(std::memcmp(words + 5, &constants, sizeof constants) == 0);
    CHECK_EQ(words[53], 0x14000000); // MSCAL 0
    CHECK(words[54] == 0 && words[55] == 0);

    // Those fourteen qwords are now the data of a call to the mesh's chain, whose tag has two VIF
    // NOPs for the VIF, and a new piece of content has begun behind a tag of its own: the qword
    // the chain's ret comes back to.
    CHECK_EQ(p.data()[3].lo, dma::tag(14, dma::Id::call, mem::physical(mesh.chain())));
    CHECK_EQ(p.data()[3].lo & 0x7000FFFF, 0x5000000E);
    CHECK_EQ(p.data()[3].hi, 0);
    CHECK_EQ(frame.contentTag, 18);
    CHECK_EQ(frame.contentStart, 19);
    CHECK_EQ(p.qwords(), 19);

    // A second call straight away has no content to carry: its tag alone.
    alignas(16) static const Qword other[1] = {{dma::tag(0, dma::Id::ret), 0}};
    frame.call(other);
    CHECK_EQ(p.data()[18].lo, dma::tag(0, dma::Id::call, mem::physical(other)));
    CHECK_EQ(frame.contentTag, 19);
    CHECK_EQ(frame.contentStart, 20);

    // Content that stops inside a qword is filled out with NOPs and counted whole.
    p.vif(vif::flush());
    frame.call(other);
    CHECK_EQ(p.data()[19].lo, dma::tag(1, dma::Id::call, mem::physical(other)));
    CHECK_EQ(p.data()[20].lo, 0x11000000); // FLUSH, NOP
    CHECK_EQ(p.data()[20].hi, 0);
    CHECK_EQ(frame.contentTag, 21);
    CHECK_EQ(frame.contentStart, 22);
}

// The model of the microprogram, bunny_model.h, against cases worked out by hand. The EE test
// compares what VU1 writes with this model, so what is checked here is that the model says what
// the comment at the top of s04_bunny_vu1.vcl says.
void testBunnyModel()
{
    const MeshFile file;
    const VuMesh mesh(file.bytes);
    const Vec3 up{0.0f, 1.0f, 0.0f};

    // The light and the viewer both straight up.
    const bunny_vu1::Constants above = bunny_vu1::makeConstants(Mat4::identity(), testLighting(up, up), mesh);
    // Facing them: fully lit, and the centre of the highlight.
    const bunny_model::Light facing = bunny_model::light(above, 0.0f, 1.0f, 0.0f);
    CHECK(facing.lit == 1.0f && facing.shine == 1.0f);
    // A quarter turn from the light and further: neither.
    const bunny_model::Light edgeOn = bunny_model::light(above, 1.0f, 0.0f, 0.0f);
    const bunny_model::Light away = bunny_model::light(above, 0.0f, -1.0f, 0.0f);
    CHECK(edgeOn.lit == 0.0f && edgeOn.shine == 0.0f);
    CHECK(away.lit == 0.0f && away.shine == 0.0f);
    // n.l = 0.8: r.v = 2 * 0.8 * 0.8 - 1 = 0.28, whose sixteenth power is 1.4e-9.
    const bunny_model::Light tilted = bunny_model::light(above, 0.6f, 0.8f, 0.0f);
    CHECK(std::fabs(tilted.lit - 0.8f) < 1e-6f);
    CHECK(tilted.shine > 1.0e-9f && tilted.shine < 2.0e-9f);

    // The viewer to one side: r.v = 2 (n.l) (n.v) - l.v = 2 * 1 * 0.8 - 0.8, and 0.8^16 = 0.0281475.
    const bunny_vu1::Constants aside =
        bunny_vu1::makeConstants(Mat4::identity(), testLighting(up, Vec3{0.6f, 0.8f, 0.0f}), mesh);
    const bunny_model::Light glancing = bunny_model::light(aside, 0.0f, 1.0f, 0.0f);
    CHECK(glancing.lit == 1.0f);
    CHECK(std::fabs(glancing.shine - 0.0281475f) < 1e-6f);

    // The viewer on the far side from the light, and a surface the light only grazes: n.l = 0.05,
    // n.v = -0.05, l.v = -1, so r.v = 0.995 and a highlight of 0.995^16 = 0.923 where there is
    // next to no light. The gate holds r.v down to 8 * 0.05, and 0.4^16 = 4.29e-7.
    const Vec3 down{0.0f, -1.0f, 0.0f};
    const bunny_vu1::Constants behind = bunny_vu1::makeConstants(Mat4::identity(), testLighting(up, down), mesh);
    const bunny_model::Light grazed = bunny_model::light(behind, 0.99875f, 0.05f, 0.0f);
    CHECK(std::fabs(grazed.lit - 0.05f) < 1e-6f);
    CHECK(grazed.shine > 4.2e-7f && grazed.shine < 4.4e-7f);
    bunny_vu1::Lighting ungated = testLighting(up, down);
    ungated.gate = 1.0e6f;
    const bunny_model::Light flared =
        bunny_model::light(bunny_vu1::makeConstants(Mat4::identity(), ungated, mesh), 0.99875f, 0.05f, 0.0f);
    CHECK(std::fabs(flared.shine - 0.92293f) < 1e-4f);

    // A group of four through the whole model. The camera is 2 from the origin on +z and looks at
    // it, with the near plane at 1 and the far plane at 3, so the origin is the middle of the
    // window and a quarter of the Z range (z in NDC is 0.5 there), and a point 1 nearer is on the
    // near plane. Half a unit right is 0.5 * (f / aspect) / 2 * 320 = 144.85 pixels right, and half
    // a unit up 0.5 * f / 2 * 256 = 154.51 pixels up, with f = 1 / tan(22.5 degrees) = 2.41421.
    const float zMax = 16777216.0f;
    const Mat4 objectToGs = gsViewport(640.0f, 512.0f, zMax) *
                            perspective(45.0f * 3.14159265f / 180.0f, 4.0f / 3.0f, 1.0f, 3.0f) *
                            lookAt(Vec3{0, 0, 2}, Vec3{0, 0, 0}, up);
    const bunny_vu1::Constants c = bunny_vu1::makeConstants(objectToGs, testLighting(up, up), mesh);
    // clang-format off
    const bunny_model::Group group = {
        {0.0f, 0.5f, 0.0f, 0.0f},                                       // x
        {0.0f, 0.0f, 0.5f, 0.0f},                                       // y
        {0.0f, 0.0f, 0.0f, 1.0f},                                       // z
        {VuMesh::NO_KICK, VuMesh::NO_KICK, VuMesh::KICK, VuMesh::KICK}, // kick words
        {0.0f, 1.0f, 0.6f, 0.0f},                                       // nx
        {1.0f, 0.0f, 0.8f, -1.0f},                                      // ny
        {0.0f, 0.0f, 0.0f, 0.0f},                                       // nz
    };
    // clang-format on
    const int32_t wantXyz[4][3] = {
        {32768, 32768, 4194304},
        {35085, 32768, 4194304},
        {32768, 30295, 4194304},
        {32768, 32768, 16777216},
    };
    // ambient + diffuse * lit + specular * shine, cut off below the point; alpha is the GS's 1.0.
    const int32_t wantRgba[4][4] = {
        {174, 102, 71, 128}, // 174.75 102.75 71.75: everything
        {10, 20, 30, 128},   // ambient alone
        {90, 60, 50, 128},   // 10.25 + 80.4, 20.25 + 40.4, 30.25 + 20.4
        {10, 20, 30, 128},
    };
    bool positionsRight = true, coloursRight = true;
    for (int lane = 0; lane < 4; ++lane)
    {
        const bunny_model::Vertex v = bunny_model::vertex(c, group, lane);
        for (int i = 0; i < 2; ++i)
            positionsRight = positionsRight && std::abs(v.xyz[i] - wantXyz[lane][i]) <= 1;
        positionsRight = positionsRight && std::abs(v.xyz[2] - wantXyz[lane][2]) <= 16;
        for (int i = 0; i < 4; ++i)
            coloursRight = coloursRight && v.rgba[i] == wantRgba[lane][i];
    }
    CHECK(positionsRight);
    CHECK(coloursRight);

    // The kick word's low half, sign extended: ADC, bit 15, for a vertex that draws nothing.
    CHECK_EQ(bunny_model::vertex(c, group, 0).adc, 0xFFFF8000);
    CHECK_EQ(bunny_model::vertex(c, group, 1).adc, 0xFFFF8000);
    CHECK_EQ(bunny_model::vertex(c, group, 2).adc, 0);
    CHECK_EQ(bunny_model::vertex(c, group, 3).adc, 0);

    // s04_bunny.cpp's material at its brightest, a surface facing a light with the viewer in it:
    // the three parts sum to 255 at most, since nothing clamps the sum.
    bunny_vu1::Lighting sample{};
    sample.toLight = sample.toViewer = up;
    const float ambient[3] = {48.0f, 38.0f, 32.0f};
    const float diffuse[3] = {143.0f, 113.0f, 90.0f};
    const float specular[3] = {64.0f, 64.0f, 64.0f};
    for (int i = 0; i < 3; ++i)
    {
        sample.ambient[i] = ambient[i];
        sample.diffuse[i] = diffuse[i];
        sample.specular[i] = specular[i];
    }
    const bunny_model::Vertex brightest =
        bunny_model::vertex(bunny_vu1::makeConstants(objectToGs, sample, mesh), group, 0);
    CHECK(brightest.rgba[0] == 255 && brightest.rgba[1] == 215 && brightest.rgba[2] == 186 && brightest.rgba[3] == 128);
}

// The bunny's orbit: the sphere round the mesh stays inside the window with Z in (0, Z_MAX], for
// both video modes, all the way round and from the bottom of the camera's nodding to the top. It
// has to, because the microprogram does not clip. The numbers mirror s04_bunny.cpp, with the
// sphere's radius as the unit.
void testBunnyOrbit()
{
    const float zMax = 16777216.0f;
    const float fov = 45.0f * 3.14159265f / 180.0f;
    const float distance = 2.8f, near = distance - 1.5f, far = distance + 1.5f;
    const float elevations[3] = {0.30f - 0.25f, 0.30f, 0.30f + 0.25f};
    const uint32_t sizes[2][2] = {{640, 448}, {640, 512}};
    int outside = 0;
    float smallestZ = zMax, largestZ = 0.0f, closestToEdge = 1.0e9f;
    for (const auto &size : sizes)
    {
        const float w = (float)size[0], h = (float)size[1];
        const float originX = 2048 - w / 2, originY = 2048 - h / 2;
        const Mat4 vp = gsViewport(w, h, zMax) * perspective(fov, 4.0f / 3.0f, near, far);
        for (int step = 0; step < 32; ++step)
        {
            const float azimuth = (float)step * (6.2831853f / 32.0f);
            for (const float elevation : elevations)
            {
                const float level = std::cos(elevation);
                const Vec3 eye{
                    distance * level * std::sin(azimuth), distance * std::sin(elevation),
                    distance * level * std::cos(azimuth)};
                const Mat4 m = vp * lookAt(eye, Vec3{0, 0, 0}, Vec3{0, 1, 0});
                for (int ring = 0; ring <= 32; ++ring)
                {
                    const float polar = (float)ring * (3.14159265f / 32.0f);
                    for (int spoke = 0; spoke < 64; ++spoke)
                    {
                        const float around = (float)spoke * (6.2831853f / 64.0f);
                        const Vec4 c = m * Vec4{
                                               std::sin(polar) * std::cos(around), std::cos(polar),
                                               std::sin(polar) * std::sin(around), 1.0f};
                        const float x = c.x / c.w, y = c.y / c.w, z = c.z / c.w;
                        if (!(c.w > 0 && x >= originX && x <= originX + w && y >= originY && y <= originY + h &&
                              z > 0 && z <= zMax))
                            ++outside;
                        smallestZ = z < smallestZ ? z : smallestZ;
                        largestZ = z > largestZ ? z : largestZ;
                        const float margin = std::fmin(y - originY, originY + h - y) / h;
                        closestToEdge = margin < closestToEdge ? margin : closestToEdge;
                    }
                }
            }
        }
    }
    CHECK_EQ(outside, 0);
    // The sphere's edge is asin(1 / 2.8) = 20.9 degrees off the axis of a view 22.5 degrees high
    // each way: it comes within 4% of the window's height of the top and bottom, and no nearer.
    CHECK(closestToEdge > 0.03f && closestToEdge < 0.05f);
    // And it uses the Z range it was given without touching either end of it.
    CHECK(smallestZ > 0.02f * zMax && largestZ < 0.98f * zMax);
}

// ---- s02_clipping ----

// The view the clipping checks use: the eye at the origin looking along -z, the near plane at 1
// and the far plane at 3, on a 640 by 512 screen. With f = 1 / tan(22.5 degrees) = 2.41421, the
// screen's right edge is where x = w * (4 / 3) / f = 0.55228 w and the guard band's at twice that;
// the top edges are at y = 0.41421 w and 0.82843 w.
constexpr Extent CLIP_EXTENT{640, 512};

Mat4 clipTestProjection(
    float near = 1.0f,
    float far = 3.0f)
{
    return perspective(45.0f * 3.14159265f / 180.0f, 4.0f / 3.0f, near, far);
}

// A group of four vertices that all draw, in yellow.
clipping_model::Group clipGroup(
    const Vec3 &v0,
    const Vec3 &v1,
    const Vec3 &v2,
    const Vec3 &v3)
{
    clipping_model::Group group{};
    const Vec3 v[4] = {v0, v1, v2, v3};
    for (int lane = 0; lane < 4; ++lane)
    {
        group.x[lane] = v[lane].x;
        group.y[lane] = v[lane].y;
        group.z[lane] = v[lane].z;
        group.kick[lane] = VuMesh::KICK;
        group.rgba[lane][0] = 240, group.rgba[lane][1] = 200, group.rgba[lane][2] = 40, group.rgba[lane][3] = 128;
    }
    return group;
}

void testClippingConstants()
{
    using clipping_vu1::Constants;
    CHECK_EQ(offsetof(Constants, objectToClip), 0 * 16);
    CHECK_EQ(offsetof(Constants, gsScale), 4 * 16);
    CHECK_EQ(offsetof(Constants, gsOffset), 5 * 16);
    CHECK_EQ(offsetof(Constants, gifTag), 6 * 16);
    CHECK_EQ(offsetof(Constants, outputOffset), 7 * 16);    // x of qword 7
    CHECK_EQ(offsetof(Constants, endOfPacket), 7 * 16 + 4); // y

    // VU memory for the checkerboard's packets of 96: the constants, then two buffers of 192
    // qwords of vertices and the GS packet made of them, with room above for the clipper to come.
    const MeshFile file(VuMesh::position | VuMesh::color, 96);
    const VuMesh mesh(file.bytes);
    CHECK(clipping_vu1::draws(mesh));
    CHECK_EQ(mesh.groupQwords(), 8);
    CHECK_EQ(mesh.packetQwords(), 192);
    CHECK_EQ(clipping_vu1::bufferQwords(mesh), 192 + 1 + 2 * 96);
    CHECK(clipping_vu1::BUFFERS >= clipping_vu1::CONSTANTS + clipping_vu1::CONSTANT_QWORDS);
    CHECK_EQ(clipping_vu1::BUFFERS + 2 * clipping_vu1::bufferQwords(mesh), 786);

    // It does not draw a mesh with other attributes, or one whose packets leave no room: at 120
    // vertices the fan buffers end at qword 996, at 124 they would end at 1028.
    const MeshFile withNormals(VuMesh::position | VuMesh::normal | VuMesh::color, 64);
    const MeshFile positionsOnly(VuMesh::position, 96);
    const MeshFile largest(VuMesh::position | VuMesh::color, 120);
    const MeshFile tooLarge(VuMesh::position | VuMesh::color, 124);
    CHECK(!clipping_vu1::draws(VuMesh(withNormals.bytes)));
    CHECK(!clipping_vu1::draws(VuMesh(positionsOnly.bytes)));
    CHECK(clipping_vu1::draws(VuMesh(largest.bytes)));
    CHECK(!clipping_vu1::draws(VuMesh(tooLarge.bytes)));

    const Qword tag = clipping_vu1::gifTag(96);
    CHECK_EQ(tag.lo, ref::gifTag(96, 1, 1, 0xC, 0, 2));
    CHECK_EQ(tag.hi, 0x51);

    // Clip space is the projection's with x and y halved, which is the guard band, and the way to
    // the GS doubles them again: 640 and 512 where gsViewport() has 320 and 256.
    const Mat4 projection = clipTestProjection();
    const Constants c = clipping_vu1::makeConstants(projection, Mat4::identity(), CLIP_EXTENT, DEPTH_MAX_32, mesh);
    bool clipSpaceAsDescribed = true;
    for (int column = 0; column < 4; ++column)
        for (int row = 0; row < 4; ++row)
            clipSpaceAsDescribed = clipSpaceAsDescribed &&
                                   c.objectToClip.m[column][row] == projection.m[column][row] * (row < 2 ? 0.5f : 1.0f);
    CHECK(clipSpaceAsDescribed);
    CHECK(c.gsScale[0] == 640.0f && c.gsScale[1] == -512.0f && c.gsScale[2] == -524288.0f && c.gsScale[3] == 0.0f);
    CHECK(c.gsOffset[0] == 2048.0f && c.gsOffset[1] == 2048.0f && c.gsOffset[2] == 524288.0f && c.gsOffset[3] == 0.0f);
    CHECK_EQ(c.outputOffset, 192);
    CHECK_EQ(c.endOfPacket, 0x8000);
    CHECK_EQ(c.gifTag.lo, clipping_vu1::gifTag(0).lo);
    CHECK_EQ(c.gifTag.hi, clipping_vu1::gifTag(0).hi);
    bool tagsAsBuilt = true;
    for (uint32_t vertices = 1; vertices <= 124; ++vertices)
    {
        const Qword want = clipping_vu1::gifTag(vertices);
        tagsAsBuilt = tagsAsBuilt && (uint32_t)want.lo == (vertices | c.endOfPacket) &&
                      want.lo >> 32 == c.gifTag.lo >> 32 && want.hi == c.gifTag.hi;
    }
    CHECK(tagsAsBuilt);

    // The VIF codes of a frame that draws with it, in a frame as Conductor::beginChain() leaves
    // one: the bunny's codes with these buffers and constants, ten qwords, then the call.
    FrameState frame(64);
    Packet &p = frame.packet();
    frame.copyTag = p.reserveQwords(1);
    frame.environmentTag = p.reserveQwords(1);
    frame.clearTag = p.reserveQwords(1);
    frame.contentTag = p.reserveQwords(1);
    frame.contentStart = p.qwords();
    clipping_vu1::draw(frame, mesh, c);
    uint32_t words[11 * 4];
    std::memcpy(words, p.data() + 4, sizeof words);
    CHECK_EQ(words[0], 0x10000000); // FLUSHE
    CHECK_EQ(words[1], 0x03000010); // BASE 16
    CHECK_EQ(words[2], 0x02000181); // OFFSET 385
    CHECK_EQ(words[3], 0x01000101); // STCYCL CL 1, WL 1
    CHECK_EQ(words[4], 0x6C090000); // UNPACK V4-32 of 9 qwords to address 0
    CHECK(std::memcmp(words + 5, &c, sizeof c) == 0);
    CHECK_EQ(words[41], 0x14000000); // MSCAL 0
    CHECK(words[42] == 0 && words[43] == 0);
    CHECK_EQ(p.data()[3].lo, dma::tag(11, dma::Id::call, mem::physical(mesh.chain())));
}

void testClippingModel()
{
    using namespace clipping_model;
    const MeshFile file(VuMesh::position | VuMesh::color, 96);
    const VuMesh mesh(file.bytes);
    const clipping_vu1::Constants c =
        clipping_vu1::makeConstants(clipTestProjection(), Mat4::identity(), CLIP_EXTENT, DEPTH_MAX_32, mesh);

    // One vertex at a time: where it lands, and its flags. Two units ahead w is 2, so the screen's
    // right edge is at x = 1.10457 and the guard band's at 2.20914; the top edges are at y = 0.82843
    // and 1.65685. z in clip space is 1 there, half way to w, which makes Z a quarter of its range.
    {
        const Group group = clipGroup({0, 0, -2}, {0.5f, 0, -2}, {1.10457f, 0, -2}, {0, 0.82843f, -2});
        History history;
        const Vertex centre = vertex(c, group, 0, history);
        CHECK(centre.flags == 0 && centre.flagsCertain && centre.inRange);
        CHECK(centre.xyz[0] == 2048 * 16 && centre.xyz[1] == 2048 * 16 && centre.xyz[2] == 4194304);
        CHECK(centre.rgba[0] == 240 && centre.rgba[1] == 200 && centre.rgba[2] == 40 && centre.rgba[3] == 128);
        // half a unit right: 0.5 / 1.10457 of the 320 pixels to the screen's edge
        const Vertex aside = vertex(c, group, 1, history);
        CHECK(aside.flags == 0 && std::abs(aside.xyz[0] - (int32_t)((2048 + 144.853f) * 16)) <= 1);
        CHECK(aside.xyz[1] == 2048 * 16);
        // on the screen's right edge, and on its top edge, which is up: a smaller Y
        const Vertex rightEdge = vertex(c, group, 2, history);
        CHECK(rightEdge.flags == 0 && std::abs(rightEdge.xyz[0] - (2048 + 320) * 16) <= 2);
        const Vertex topEdge = vertex(c, group, 3, history);
        CHECK(topEdge.flags == 0 && std::abs(topEdge.xyz[1] - (2048 - 256) * 16) <= 2);
    }
    {
        // Inside the guard band but off the screen, and outside it on each of its four sides.
        const Group group = clipGroup({2.0f, 0, -2}, {2.5f, 0, -2}, {-2.5f, 0, -2}, {0, 2.0f, -2});
        History history;
        const Vertex offScreen = vertex(c, group, 0, history);
        CHECK(offScreen.flags == 0 && offScreen.inRange);
        CHECK(std::abs(offScreen.xyz[0] - (int32_t)((2048 + 579.41f) * 16)) <= 2);
        const Vertex beyondRight = vertex(c, group, 1, history);
        CHECK(beyondRight.flags == right && beyondRight.inRange);
        CHECK(std::abs(beyondRight.xyz[0] - (int32_t)((2048 + 724.26f) * 16)) <= 2);
        CHECK(vertex(c, group, 2, history).flags == left);
        CHECK(vertex(c, group, 3, history).flags == above);
        const Group more = clipGroup({0, -2.0f, -2}, {0, 0, -0.5f}, {0, 0, -4}, {0, 0, 1});
        CHECK(vertex(c, more, 0, history).flags == below);
        // nearer than the near plane, beyond the far plane, and behind the eye, where w is negative
        const Vertex tooNear = vertex(c, more, 1, history);
        CHECK(tooNear.flags == near && !tooNear.inRange);
        const Vertex tooFar = vertex(c, more, 2, history);
        CHECK(tooFar.flags == far && !tooFar.inRange);
        const Vertex behind = vertex(c, more, 3, history);
        CHECK((behind.flags & near) != 0 && !behind.inRange);
        // on the planes themselves the flags are not to be relied on
        const Group onPlanes = clipGroup({2.20914f, 0, -2}, {0, 0, -1}, {0, 0, -3}, {0, 0, -2});
        CHECK(!vertex(c, onPlanes, 0, history).flagsCertain);
        CHECK(!vertex(c, onPlanes, 1, history).flagsCertain);
        CHECK(!vertex(c, onPlanes, 2, history).flagsCertain);
        const Vertex clear = vertex(c, onPlanes, 3, history);
        CHECK(clear.flagsCertain && !clear.adcCertain);
    }

    // Triangles: adc of a vertex is about it and the two before it. Each case is a strip of four,
    // so two triangles, and starts with no history.
    const auto strip = [&c](const Group &group, bool adc[4]) {
        History history;
        for (int lane = 0; lane < 4; ++lane)
            adc[lane] = vertex(c, group, lane, history).adc;
    };
    bool adc[4];
    // All inside: both drawn. (The first two vertices of a real strip have kick words that stop
    // them; here they are judged with no vertices before them, which are inside everything.)
    strip(clipGroup({0, 0, -2}, {0.5f, 0, -2}, {0, 0.5f, -2}, {0.5f, 0.5f, -2}), adc);
    CHECK(!adc[2] && !adc[3]);
    // The kick word alone stops a vertex.
    {
        Group group = clipGroup({0, 0, -2}, {0.5f, 0, -2}, {0, 0.5f, -2}, {0.5f, 0.5f, -2});
        group.kick[2] = VuMesh::NO_KICK;
        strip(group, adc);
        CHECK(adc[2] && !adc[3]);
    }
    // Wholly right of the guard band: neither. The same to the left, above and below.
    strip(clipGroup({2.5f, 0, -2}, {3.0f, 0, -2}, {2.5f, 0.5f, -2}, {3.0f, 0.5f, -2}), adc);
    CHECK(adc[2] && adc[3]);
    strip(clipGroup({-2.5f, 0, -2}, {-3.0f, 0, -2}, {-2.5f, 0.5f, -2}, {-3.0f, 0.5f, -2}), adc);
    CHECK(adc[2] && adc[3]);
    strip(clipGroup({0, 2.0f, -2}, {0.5f, 2.0f, -2}, {0, 2.5f, -2}, {0.5f, 2.5f, -2}), adc);
    CHECK(adc[2] && adc[3]);
    strip(clipGroup({0, -2.0f, -2}, {0.5f, -2.0f, -2}, {0, -2.5f, -2}, {0.5f, -2.5f, -2}), adc);
    CHECK(adc[2] && adc[3]);
    // Across the guard band's right side: the first triangle has one vertex inside and is drawn,
    // the second has none and is not.
    strip(clipGroup({2.0f, 0, -2}, {2.5f, 0, -2}, {2.5f, 0.5f, -2}, {3.0f, 0.5f, -2}), adc);
    CHECK(!adc[2] && adc[3]);
    // Every vertex outside the guard band, but not all on one side: it may cover the screen, and
    // is drawn. The fourth vertex then makes a triangle that is wholly to the right.
    strip(clipGroup({-2.5f, 0, -2}, {0, 2.0f, -2}, {2.5f, 0, -2}, {2.5f, 2.0f, -2}), adc);
    CHECK(!adc[2] && !adc[3]);
    strip(clipGroup({-2.5f, 0, -2}, {2.5f, 2.0f, -2}, {2.5f, 0, -2}, {3.0f, 0, -2}), adc);
    CHECK(!adc[2] && adc[3]);
    // One vertex nearer than the near plane spoils every triangle it is part of: here both.
    strip(clipGroup({0, 0, -2}, {0.5f, 0, -2}, {0, 0, -0.5f}, {0.5f, 0.5f, -2}), adc);
    CHECK(adc[2] && adc[3]);
    // And so does one beyond the far plane.
    strip(clipGroup({0, 0, -2}, {0.5f, 0, -2}, {0, 0.5f, -2}, {0, 0, -4}), adc);
    CHECK(!adc[2] && adc[3]);
    // A longer strip: the flags of a vertex are forgotten three vertices on.
    {
        const Group first = clipGroup({0, 0, -0.5f}, {0, 0, -2}, {0.5f, 0, -2}, {0, 0.5f, -2});
        const Group second = clipGroup({0.5f, 0.5f, -2}, {0, 0, -2}, {0, 0, -2}, {0, 0, -2});
        History history;
        bool drawn[5];
        for (int lane = 0; lane < 4; ++lane)
            drawn[lane] = !vertex(c, first, lane, history).adc;
        drawn[4] = !vertex(c, second, 0, history).adc;
        CHECK(!drawn[0] && !drawn[1] && !drawn[2] && drawn[3] && drawn[4]);
    }
}

// The guard band's bound, guardBandReach(), against triangles thrown at the model: whatever is
// drawn must be within the GS's reach when guardBandHolds() says so.
// The clipper's fans, on triangles cut by hand. With clipTestProjection() the near plane is one
// unit ahead, so a cut vertex has z = -1 in eye space, w = 1, and Z the whole of its range.
void testClippingFan()
{
    using namespace clipping_model;
    const MeshFile file(VuMesh::position | VuMesh::color, 96);
    const VuMesh mesh(file.bytes);
    const clipping_vu1::Constants c =
        clipping_vu1::makeConstants(clipTestProjection(), Mat4::identity(), CLIP_EXTENT, DEPTH_MAX_32, mesh);
    const auto vertices = [&c](const Group &group, Vertex v[4]) {
        History history;
        for (int lane = 0; lane < 4; ++lane)
            v[lane] = vertex(c, group, lane, history);
    };
    const auto at = [](const Fan &f, uint32_t i, float pixelsRight, int32_t z) {
        return i < f.count && std::abs(f.xyz[i][0] - (int32_t)((2048 + pixelsRight) * 16)) <= 2 &&
               f.xyz[i][1] == 2048 * 16 && std::abs(f.xyz[i][2] - z) <= 32;
    };
    const int32_t nearZ = 16777216;
    Vertex v[4];

    // The fan's memory: above both buffers, and inside VU1's.
    CHECK_EQ(clipping_vu1::fanBuffer(mesh, 0), clipping_vu1::BUFFERS + 2 * clipping_vu1::bufferQwords(mesh));
    CHECK_EQ(clipping_vu1::fanBuffer(mesh, 1), clipping_vu1::fanBuffer(mesh, 0) + 9);
    CHECK(clipping_vu1::fanBuffer(mesh, 2) <= clipping_vu1::VU_MEMORY_QWORDS);
    CHECK_EQ(c.fanAddress, clipping_vu1::fanBuffer(mesh, 0));
    CHECK_EQ(c.fanAddresses - c.fanAddress, clipping_vu1::fanBuffer(mesh, 1));
    CHECK_EQ((uint32_t)c.fanTag.lo, 0x8000u); // the microprogram writes this word, NLOOP and EOP
    CHECK_EQ((uint32_t)(clipping_vu1::fanTag(4).lo & 0xFFFF), 0x8004u);
    CHECK_EQ((uint32_t)((clipping_vu1::fanTag(4).lo >> 47) & 0x7), 5u); // PRIM: a triangle fan

    // One vertex cut off, the last, half a unit behind the eye: the furthest comes first as it is,
    // and four vertices are left. The cut on the second edge is two fifths of the way along it,
    // 0.3 of a unit right at one unit ahead, where 0.552285 is the screen's edge, 320 pixels.
    vertices(clipGroup({0, 0, -2.5f}, {0.5f, 0, -2}, {0, 0, 0.5f}, {0, 0, -2}), v);
    CHECK(cuts(v[0], v[1], v[2]));
    {
        const Fan f = fan(c, v[0], v[1], v[2]);
        CHECK(f.count == 4 && f.certain);
        CHECK(f.xyz[0][0] == v[0].xyz[0] && f.xyz[0][2] == v[0].xyz[2]);
        CHECK(f.xyz[1][0] == v[1].xyz[0] && f.xyz[1][2] == v[1].xyz[2]);
        CHECK(at(f, 2, 0.3f / 0.552285f * 320.0f, nearZ) && at(f, 3, 0, nearZ));
        CHECK(f.rgba[0] == v[2].rgba[0] && f.rgba[1] == v[2].rgba[1] && f.rgba[3] == v[2].rgba[3]);
    }

    // Two cut off, and the furthest vertex in the middle: the fan starts there and has three.
    // The cuts are half way from it, at 0.25 and 0 right, one unit ahead.
    vertices(clipGroup({0, 0, 0.5f}, {0, 0, -2.5f}, {0.5f, 0, 0.5f}, {0, 0, -2}), v);
    CHECK(cuts(v[0], v[1], v[2]));
    {
        const Fan f = fan(c, v[0], v[1], v[2]);
        CHECK(f.count == 3 && f.certain);
        CHECK(f.xyz[0][0] == v[1].xyz[0] && f.xyz[0][2] == v[1].xyz[2]);
        CHECK(at(f, 1, 0.25f / 0.552285f * 320.0f, nearZ) && at(f, 2, 0, nearZ));
    }

    // Two triangles of a strip that share a cut edge get the same point on it, to the last bit,
    // though they meet the edge in opposite directions.
    vertices(clipGroup({0.3f, 0, -2.7f}, {-0.2f, 0, -1.9f}, {0.7f, 0, -0.3f}, {0.9f, 0, -2.2f}), v);
    CHECK(cuts(v[0], v[1], v[2]) && cuts(v[1], v[2], v[3]));
    {
        const Fan f = fan(c, v[0], v[1], v[2]);
        const Fan g = fan(c, v[1], v[2], v[3]);
        CHECK(f.count == 4 && g.count == 4);
        bool shared = false;
        for (uint32_t i = 0; i < f.count; ++i)
            for (uint32_t j = 0; j < g.count; ++j)
                shared =
                    shared || (f.xyz[i][0] == g.xyz[j][0] && f.xyz[i][2] == g.xyz[j][2] && f.xyz[i][2] != v[1].xyz[2]);
        CHECK(shared);
    }

    // Two vertices as far away as each other: which comes first is not to be relied on.
    vertices(clipGroup({0, 0, -2}, {0.5f, 0, -2}, {0, 0, 0.5f}, {0, 0, -2}), v);
    CHECK(cuts(v[0], v[1], v[2]) && !fan(c, v[0], v[1], v[2]).certain);

    // What is not cut: a triangle wholly inside; one the mesh does not draw; one with a vertex
    // beyond the far plane as well; one wholly nearer than the near plane; one wholly off a side.
    vertices(clipGroup({0, 0, -2}, {0.5f, 0, -2}, {0, 0.5f, -2}, {0, 0, 0}), v);
    CHECK(!cuts(v[0], v[1], v[2]) && cuts(v[1], v[2], v[3]));
    {
        Group group = clipGroup({0, 0, -2.5f}, {0.5f, 0, -2}, {0, 0, 0}, {0, 0, -2});
        group.kick[2] = VuMesh::NO_KICK;
        vertices(group, v);
        CHECK(!cuts(v[0], v[1], v[2]) && cuts(v[1], v[2], v[3]));
    }
    vertices(clipGroup({0, 0, -4}, {0.5f, 0, -2}, {0, 0, 0}, {0, 0, -2}), v);
    CHECK(!cuts(v[0], v[1], v[2]));
    vertices(clipGroup({0, 0, -0.5f}, {0.5f, 0, -0.5f}, {0, 0, 0}, {0, 0, -2}), v);
    CHECK(!cuts(v[0], v[1], v[2]));
    vertices(clipGroup({5, 0, -2}, {6, 0, -2}, {5, 0, -0.5f}, {0, 0, -2}), v);
    CHECK(!cuts(v[0], v[1], v[2]));
}

void testClippingGuardBand()
{
    using namespace clipping_model;
    // The sample's numbers: squares 1 across, the near plane at 1.25.
    constexpr float LONGEST_EDGE = 1.41421356f;
    constexpr float NEAR = 1.25f;
    const Mat4 projection = clipTestProjection(NEAR, 160.0f);
    const float reachX = clipping_vu1::guardBandReach(LONGEST_EDGE, NEAR, projection.m[0][0], 320.0f);
    const float reachY = clipping_vu1::guardBandReach(LONGEST_EDGE, NEAR, projection.m[1][1], 256.0f);
    // 640 + 320 * (1.81066 + 2) * 1.13137 and 512 + 256 * (2.41421 + 2) * 1.13137
    CHECK(std::fabs(reachX - 2019.6f) < 0.5f);
    CHECK(std::fabs(reachY - 1790.5f) < 0.5f);
    CHECK(clipping_vu1::guardBandHolds(LONGEST_EDGE, NEAR, projection, Extent{640, 512}));
    CHECK(clipping_vu1::guardBandHolds(LONGEST_EDGE, NEAR, projection, Extent{640, 448}));
    // A near plane at 1 would be too close for squares this size, and so would squares of 1.1.
    CHECK(!clipping_vu1::guardBandHolds(LONGEST_EDGE, 1.0f, clipTestProjection(1.0f, 160.0f), Extent{640, 512}));
    CHECK(!clipping_vu1::guardBandHolds(1.1f * LONGEST_EDGE, NEAR, projection, Extent{640, 512}));

    const MeshFile file(VuMesh::position | VuMesh::color, 96);
    const VuMesh mesh(file.bytes);
    uint32_t seed = 12345;
    const auto random = [&seed](float low, float high) {
        seed = seed * 1664525u + 1013904223u;
        return low + (high - low) * (float)(seed >> 8) / 16777216.0f;
    };
    // Counts, for a near plane, the triangles the model draws and how many of those have a vertex
    // outside the guard band, and outside the GS's reach. The triangles are in eye space, all round
    // the eye and close to it, with no edge longer than the board's longest.
    struct Count
    {
        int drawn = 0, beyondGuardBand = 0, beyondReach = 0;
    };
    const auto count = [&](float near) {
        const clipping_vu1::Constants c = clipping_vu1::makeConstants(
            clipTestProjection(near, 160.0f), Mat4::identity(), CLIP_EXTENT, DEPTH_MAX_32, mesh);
        Count result;
        for (int i = 0; i < 200000; ++i)
        {
            Vec3 v[3];
            v[0] = {random(-8, 8), random(-8, 8), random(-8, 2)};
            for (int n = 1; n < 3; ++n)
            {
                for (;;)
                {
                    v[n] = v[0] + Vec3{random(-1, 1), random(-1, 1), random(-1, 1)} * LONGEST_EDGE;
                    const Vec3 a = v[n] - v[0], b = v[n] - v[n - 1];
                    if (dot(a, a) <= LONGEST_EDGE * LONGEST_EDGE && dot(b, b) <= LONGEST_EDGE * LONGEST_EDGE)
                        break;
                }
            }
            const Group group = clipGroup(v[0], v[1], v[2], v[2]);
            History history;
            Vertex out[3];
            for (int lane = 0; lane < 3; ++lane)
                out[lane] = vertex(c, group, lane, history);
            if (out[2].adc)
                continue;
            ++result.drawn;
            result.beyondGuardBand += (out[0].flags | out[1].flags | out[2].flags) != 0;
            result.beyondReach += !(out[0].inRange && out[1].inRange && out[2].inRange);
        }
        return result;
    };
    const Count sample = count(NEAR);
    CHECK(sample.drawn > 1000);
    CHECK(sample.beyondGuardBand > 100); // the guard band's edge is being crossed
    CHECK_EQ(sample.beyondReach, 0);     // and nothing that is drawn leaves the GS's range
    // With the near plane four times as close the same triangles do leave it: the check can fail.
    const Count tooClose = count(NEAR / 4.0f);
    CHECK(tooClose.beyondReach > 0);
}

void testCamera()
{
    const auto close = [](const Vec3 &a, const Vec3 &b) {
        return std::fabs(a.x - b.x) < 1e-5f && std::fabs(a.y - b.y) < 1e-5f && std::fabs(a.z - b.z) < 1e-5f;
    };
    // As it starts: looking along -z, with +x to its right.
    FreeCameraController camera;
    CHECK(close(camera.forward(), Vec3{0, 0, -1}));
    CHECK(close(camera.right(), Vec3{1, 0, 0}));
    // A quarter turn to the right looks along +x, and what was behind is on the right.
    camera.turn(1.57079633f, 0.0f);
    CHECK(close(camera.forward(), Vec3{1, 0, 0}));
    CHECK(close(camera.right(), Vec3{0, 0, 1}));
    // Looking up raises the view and leaves the right where it was; it stops short of straight up.
    camera.turn(0.0f, 0.5f);
    CHECK(close(camera.forward(), Vec3{std::cos(0.5f), std::sin(0.5f), 0}));
    CHECK(close(camera.right(), Vec3{0, 0, 1}));
    camera.turn(0.0f, 5.0f);
    CHECK(camera.pitch == FreeCameraController::PITCH_LIMIT);
    camera.turn(0.0f, -10.0f);
    CHECK(camera.pitch == -FreeCameraController::PITCH_LIMIT);

    // Moving: ahead is the way it looks, sideways is level, up is the world's.
    FreeCameraController mover;
    mover.position = {1, 2, 3};
    mover.turn(1.57079633f, 0.5f);
    mover.move(2.0f, 3.0f, 4.0f);
    CHECK(close(mover.position, Vec3{1 + 2 * std::cos(0.5f), 2 + 2 * std::sin(0.5f) + 4, 3 + 3}));

    // The controller hands a transform to the render camera, whose view matrix puts the eye at the
    // origin, what it looks at on -z, its right on +x and what is above it on +y.
    CHECK(close(mover.transform().position, mover.position));
    CHECK(close(mover.transform().direction(Vec3{0, 0, -1}), mover.forward()));
    CHECK(close(mover.transform().direction(Vec3{1, 0, 0}), mover.right()));
    CHECK(mover.transform().scale == 1.0f);
    Camera lens;
    lens.transform = mover.transform();
    const Mat4 view = lens.view();
    const auto inEye = [&view](const Vec3 &p) {
        const Vec4 e = view * Vec4{p.x, p.y, p.z, 1.0f};
        return Vec3{e.x, e.y, e.z};
    };
    CHECK(close(inEye(mover.position), Vec3{0, 0, 0}));
    CHECK(close(inEye(mover.position + mover.forward() * 5.0f), Vec3{0, 0, -5}));
    CHECK(close(inEye(mover.position + mover.right() * 2.0f), Vec3{2, 0, 0}));
    CHECK(close(inEye(mover.position + cross(mover.right(), mover.forward())), Vec3{0, 1, 0}));

    // The render camera's projection is perspective() of its lens.
    lens.fovY = 0.9f;
    lens.aspect = 1.5f;
    lens.nearPlane = 2.0f;
    lens.farPlane = 50.0f;
    const Mat4 projection = lens.projection();
    const Mat4 expected = perspective(0.9f, 1.5f, 2.0f, 50.0f);
    CHECK(std::memcmp(&projection, &expected, sizeof(Mat4)) == 0);

    // In orbit: the eye is the distance from the target, along +z to begin with, looking back.
    OrbitCameraController orbit;
    orbit.target = {1, 2, 3};
    orbit.distance = 4.0f;
    CHECK(close(orbit.eye(), Vec3{1, 2, 7}));
    CHECK(close(orbit.transform().position, orbit.eye()));
    CHECK(close(orbit.transform().direction(Vec3{0, 0, -1}), Vec3{0, 0, -1}));
    // A quarter turn round puts it on +x; over the top raises it, and stops short of overhead.
    orbit.orbit(1.57079633f, 0.0f, 1.0f);
    CHECK(close(orbit.eye(), Vec3{5, 2, 3}));
    orbit.orbit(0.0f, 0.5f, 1.0f);
    CHECK(close(orbit.eye(), Vec3{1 + 4 * std::cos(0.5f), 2 + 4 * std::sin(0.5f), 3}));
    orbit.orbit(0.0f, 5.0f, 1.0f);
    CHECK(orbit.elevation == OrbitCameraController::ELEVATION_LIMIT);
    orbit.orbit(0.0f, -10.0f, 1.0f);
    CHECK(orbit.elevation == -OrbitCameraController::ELEVATION_LIMIT);
    // The distance scales, within its limits; and the target comes out straight ahead of the eye.
    orbit.nearest = 3.0f;
    orbit.furthest = 6.0f;
    orbit.orbit(0.0f, 0.0f, 1.25f);
    CHECK(orbit.distance == 5.0f);
    orbit.orbit(0.0f, 0.0f, 2.0f);
    CHECK(orbit.distance == 6.0f);
    orbit.orbit(0.0f, 0.0f, 0.1f);
    CHECK(orbit.distance == 3.0f);
    CHECK(close(orbit.transform().direction(Vec3{0, 0, 1}), orbit.direction()));
    CHECK(close(orbit.transform().direction(Vec3{1, 0, 0}), normalize(cross(Vec3{0, 1, 0}, orbit.direction()))));
    lens.transform = orbit.transform();
    // and the view is the look-at matrix from the eye to the target
    const Mat4 orbitView = lens.view();
    const Mat4 looking = lookAt(orbit.eye(), orbit.target, Vec3{0, 1, 0});
    bool same = true;
    for (int c = 0; c < 4; ++c)
        for (int row = 0; row < 4; ++row)
            same = same && std::fabs(orbitView.m[c][row] - looking.m[c][row]) < 1e-5f;
    CHECK(same);
    const Vec4 ahead = lens.view() * Vec4{1, 2, 3, 1};
    CHECK(close(Vec3{ahead.x, ahead.y, ahead.z}, Vec3{0, 0, -3}));
}

void testSphere()
{
    const auto same = [](const Sphere &s, float x, float y, float z, float radius) {
        return std::fabs(s.center.x - x) < 1e-5f && std::fabs(s.center.y - y) < 1e-5f &&
               std::fabs(s.center.z - z) < 1e-5f && std::fabs(s.radius - radius) < 1e-5f;
    };
    CHECK_EQ(sizeof(Sphere), 16u);
    CHECK_EQ(offsetof(Sphere, radius), 12u);

    // A sphere starts as none, and merging passes over none on either side.
    const Sphere none;
    CHECK(none.radius == Sphere::NO_BOUND && none.radius < 0.0f);
    const Sphere unit{{0, 0, 0}, 1.0f};
    CHECK(same(Sphere::merge(none, unit), 0, 0, 0, 1));
    CHECK(same(Sphere::merge(unit, none), 0, 0, 0, 1));
    CHECK(Sphere::merge(none, none).radius < 0.0f);

    // One inside the other is the bigger one, whichever way round, and so is one on its own centre.
    const Sphere inside{{0.5f, 0, 0}, 0.25f};
    CHECK(same(Sphere::merge(unit, inside), 0, 0, 0, 1));
    CHECK(same(Sphere::merge(inside, unit), 0, 0, 0, 1));
    CHECK(same(Sphere::merge(unit, Sphere{{0, 0, 0}, 3.0f}), 0, 0, 0, 3));
    CHECK(same(Sphere::merge(unit, unit), 0, 0, 0, 1));
    // Touching the inside of the bigger one still fits.
    CHECK(same(Sphere::merge(unit, Sphere{{0.75f, 0, 0}, 0.25f}), 0, 0, 0, 1));

    // Apart, or overlapping: from the far side of one to the far side of the other.
    CHECK(same(Sphere::merge(unit, Sphere{{10, 0, 0}, 2.0f}), 5.5f, 0, 0, 6.5f)); // -1 to 12
    CHECK(same(Sphere::merge(Sphere{{10, 0, 0}, 2.0f}, unit), 5.5f, 0, 0, 6.5f));
    CHECK(same(Sphere::merge(unit, Sphere{{0, 1.5f, 0}, 1.0f}), 0, 0.75f, 0, 1.75f)); // -1 to 2.5
    CHECK(same(Sphere::merge(Sphere{{1, 2, 3}, 0.0f}, Sphere{{1, 2, 7}, 0.0f}), 1, 2, 5, 2)); // two points

    // Through a transform: the centre goes where a point goes and the radius takes the scale.
    Transform t;
    t.position = {10, 0, 0};
    t.scale = 2.0f;
    t.orientation = Quat::axisAngle({0, 1, 0}, 1.57079633f); // x to -z
    CHECK(same(t * Sphere{{1, 1, 0}, 0.5f}, 10, 2, -2, 1));
    CHECK((t * none).radius < 0.0f);
    CHECK(same(Transform{} * unit, 0, 0, 0, 1));
}

void testTransform()
{
    const auto close = [](const Vec3 &a, const Vec3 &b) {
        return std::fabs(a.x - b.x) < 1e-5f && std::fabs(a.y - b.y) < 1e-5f && std::fabs(a.z - b.z) < 1e-5f;
    };
    constexpr float QUARTER = 1.57079633f;
    const Vec3 X{1, 0, 0}, Y{0, 1, 0}, Z{0, 0, 1};

    // Quaternions: right-handed quarter turns take x to y to z to x, the identity does nothing,
    // the conjugate turns back, and a product is the right-hand rotation first.
    CHECK(close(rotate(Quat::identity(), Vec3{1, 2, 3}), Vec3{1, 2, 3}));
    const Quat aboutZ = Quat::axisAngle(Z, QUARTER);
    const Quat aboutX = Quat::axisAngle(X, QUARTER);
    const Quat aboutY = Quat::axisAngle(Y, QUARTER);
    CHECK(close(rotate(aboutZ, X), Y));
    CHECK(close(rotate(aboutX, Y), Z));
    CHECK(close(rotate(aboutY, Z), X));
    CHECK(close(rotate(conjugate(aboutZ), Y), X));
    CHECK(close(rotate(aboutX * aboutZ, X), Z));
    CHECK(close(rotate(aboutX * aboutZ, Vec3{1, 2, 3}), rotate(aboutX, rotate(aboutZ, Vec3{1, 2, 3}))));
    const Quat long4 = normalize(Quat{aboutZ.x * 4, aboutZ.y * 4, aboutZ.z * 4, aboutZ.w * 4});
    CHECK(close(rotate(long4, X), Y));
    // and as a matrix it does the same to a point
    const Quat tilted = normalize(aboutX * aboutZ * Quat::axisAngle(normalize(Vec3{1, 2, 3}), 0.7f));
    const Vec4 byMatrix = rotation(tilted) * Vec4{4, 5, 6, 1};
    CHECK(close(Vec3{byMatrix.x, byMatrix.y, byMatrix.z}, rotate(tilted, Vec3{4, 5, 6})));
    CHECK(byMatrix.w == 1.0f);

    // A transform is the scene node's: two qwords, the scale beside the position.
    CHECK_EQ(sizeof(Transform), 32u);
    CHECK_EQ(offsetof(Transform, scale), 12u);
    CHECK_EQ(offsetof(Transform, orientation), 16u);
    const Transform still;
    CHECK(close(still.point(Vec3{1, 2, 3}), Vec3{1, 2, 3}));

    // A point is scaled, then turned, then moved; a direction is only turned.
    Transform parent;
    parent.position = {10, 20, 30};
    parent.scale = 2.0f;
    parent.orientation = aboutZ;
    CHECK(close(parent.point(Vec3{1, 0, 0}), Vec3{10, 22, 30}));
    CHECK(close(parent.point(Vec3{0, 1, 3}), Vec3{8, 20, 36}));
    CHECK(close(parent.direction(X), Y));

    // The matrix, the inverse and the product agree with that.
    Transform child;
    child.position = {1, 2, 3};
    child.scale = 0.5f;
    child.orientation = tilted;
    const Vec3 p{0.3f, -0.7f, 1.1f};
    const Vec4 m = parent.matrix() * Vec4{p.x, p.y, p.z, 1.0f};
    CHECK(close(Vec3{m.x, m.y, m.z}, parent.point(p)));
    CHECK(close(child.inverse().point(child.point(p)), p));
    CHECK(close((child * child.inverse()).point(p), p));
    const Transform both = parent * child;
    CHECK(close(both.point(p), parent.point(child.point(p))));
    CHECK(std::fabs(both.scale - 1.0f) < 1e-6f);
    const Vec4 mm = (parent.matrix() * child.matrix()) * Vec4{p.x, p.y, p.z, 1.0f};
    CHECK(close(Vec3{mm.x, mm.y, mm.z}, both.point(p)));
}

void testSceneNode()
{
    using scene::Node;

    // One cache line, with the transform and the bounds as whole qwords.
    CHECK_EQ(sizeof(Node), 64u);
    CHECK_EQ(alignof(Node), 64u);
    CHECK_EQ(offsetof(Node, transform), 0u);
    CHECK_EQ(offsetof(Node, bound), 32u);
    CHECK_EQ(offsetof(Node, bound) + offsetof(Sphere, radius), 44u);
    CHECK_EQ(offsetof(Node, firstChild), 48u);
    CHECK_EQ(offsetof(Node, nextSibling), 52u);
    CHECK_EQ(offsetof(Node, dispatchMask), 56u);
    CHECK_EQ(offsetof(Node, flags), 58u);
    CHECK_EQ(offsetof(Node, type), 59u);
    CHECK_EQ(offsetof(Node, content), 60u);

    // As it starts: empty, alone, in no dispatch list, and all of that zero, so cleared memory
    // past the transform is empty nodes, but for the sphere: a new node has none, where cleared
    // memory is a point.
    Node node;
    CHECK(node.bound.radius == Sphere::NO_BOUND);
    CHECK(node.type == Node::Type::empty);
    CHECK_EQ(node.content, 0u);
    CHECK_EQ(node.flags, 0u);
    CHECK_EQ(node.dispatchMask, 0u);
    CHECK(node.child() == nullptr && node.sibling() == nullptr);
    CHECK(node.transform.scale == 1.0f);

    // The types: the engine's own from zero, the user's eight from 128.
    CHECK_EQ((uint8_t)Node::Type::empty, 0u);
    CHECK_EQ((uint8_t)Node::Type::drawable, 1u);
    CHECK_EQ((uint8_t)Node::Type::instance, 2u);
    CHECK_EQ((uint8_t)Node::Type::custom00, 128u);
    CHECK_EQ((uint8_t)Node::Type::custom07, 135u);

    // A drawable's content: the mesh in the top half and the Drawable in the bottom, so content
    // words sort by mesh. Neither half spills into the other, and nothing else in the node moves.
    scene::drawable::setDrawable(node, 0x1234, 0xABCD);
    CHECK_EQ(node.content, 0x1234ABCDu);
    CHECK_EQ(scene::drawable::mesh(node), 0x1234u);
    CHECK_EQ(scene::drawable::index(node), 0xABCDu);
    CHECK(node.type == Node::Type::empty); // the type is the caller's to set
    scene::drawable::setDrawable(node, 0xFFFF, 0);
    CHECK_EQ(node.content, 0xFFFF0000u);
    CHECK_EQ(scene::drawable::mesh(node), 0xFFFFu);
    CHECK_EQ(scene::drawable::index(node), 0u);
    scene::drawable::setDrawable(node, 0, 0xFFFF);
    CHECK_EQ(node.content, 0x0000FFFFu);
    CHECK_EQ(scene::drawable::mesh(node), 0u);
    CHECK_EQ(scene::drawable::index(node), 0xFFFFu);
    scene::drawable::setDrawable(node, 0x10005, 0x20006); // too big: the extra bits are dropped
    CHECK_EQ(node.content, 0x00050006u);
    Node other;
    scene::drawable::setDrawable(other, 5, 0xFFFF);
    scene::drawable::setDrawable(node, 6, 0);
    CHECK(other.content < node.content);

    // Flags, and links that are relative to the node itself.
    node.flags = Node::hidden;
    CHECK((node.flags & Node::hidden) != 0 && (node.flags & Node::deleted) == 0);
    CHECK_EQ(Node::hidden | Node::deleted, 3);
    Node nodes[4];
    nodes[0].firstChild = 1;
    nodes[1].nextSibling = 2;
    nodes[3].nextSibling = -2;
    CHECK(nodes[0].child() == &nodes[1]);
    CHECK(nodes[1].sibling() == &nodes[3]);
    CHECK(nodes[3].sibling() == &nodes[1]);
    CHECK(nodes[1].child() == nullptr);
}

void testControllerSticks()
{
    // A stick's axis from the pad's byte: the middle, the ends, and the dead zone round the middle,
    // a quarter of the travel, with the rest stretched over the whole range.
    CHECK(Controller::axis(128) == 0.0f);
    CHECK(Controller::axis(255) == 1.0f);
    CHECK(Controller::axis(0) == -1.0f);
    CHECK(Controller::axis(128 + 31) == 0.0f && Controller::axis(128 - 31) == 0.0f);
    CHECK(Controller::axis(128 + 32) > 0.0f && Controller::axis(128 + 32) < 0.01f);
    CHECK(Controller::axis(128 - 32) < 0.0f && Controller::axis(128 - 32) > -0.01f);
    bool rising = true;
    for (int raw = 1; raw < 256; ++raw)
        rising = rising && Controller::axis((uint8_t)raw) >= Controller::axis((uint8_t)(raw - 1));
    CHECK(rising);
    // half way out from the middle is a third of the way through what is left
    CHECK(std::fabs(Controller::axis(128 + 64) - (64.0f / 127.0f - 0.25f) / 0.75f) < 1e-6f);
    CHECK_EQ(Controller::cross, 0x4000);
    CHECK_EQ(Controller::start, 0x0008);
}

} // namespace

namespace eg {

[[noreturn]] void fail(
    const char *file,
    int line,
    const char *what)
{
    std::printf("EG_ASSERT failed: %s at %s:%d\n", what, file, line);
    std::abort();
}

// The framework's PacketBuffer reaches its memory through a window of the EE's address space and
// writes the data cache back first (packet_buffer.cpp). The host has neither to do, and with this
// in its place endgame/graphics/src/frame_state.cpp runs here as it is.
PacketBuffer::PacketBuffer(uint32_t qwords)
{
    m_raw = std::aligned_alloc(128, (qwords * sizeof(Qword) + 127) / 128 * 128);
    EG_ASSERT(m_raw != nullptr);
    m_packet = Packet(static_cast<Qword *>(m_raw), qwords);
}

PacketBuffer::~PacketBuffer() { std::free(m_raw); }

} // namespace eg

int main()
{
    testGSEncoders();
    testTextureEncoders();
    testGsTextureHeader();
    testVuMeshHeader();
    testPrivilegedEncoders();
    testGIF();
    testVIF();
    testDMA();
    testPacket();
    testGsLayout();
    testDisplayRegisters();
    testGsPackets();
    testCubeProjection();
    testBunnyConstants();
    testBunnyFrame();
    testBunnyModel();
    testBunnyOrbit();
    testClippingConstants();
    testClippingModel();
    testClippingFan();
    testClippingGuardBand();
    testCamera();
    testTransform();
    testSphere();
    testSceneNode();
    testControllerSticks();
    std::printf("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
