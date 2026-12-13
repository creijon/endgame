// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// Host-side checks of everything in the framework that does not need the hardware: register
// encoders against ps2sdk's macros, Packet alignment rules, the .gst texture header, the .vum
// mesh header, and the cube's projection maths.

#include "ps2/hw.h"
#include "ps2/math.h"
#include "ps2/mesh.h"
#include "ps2/packet.h"
#include "ps2/texture.h"
#include "ps2sdk_reference.h"

#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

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

using namespace endgame;

void testGsEncoders()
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

// The .gst header as tools/png2gs.py packs it ("<4sHHHBBHHHHIQ"), read back through texture.h.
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

// A whole .vum file: one triangle, positions only, as the Godot exporter writes it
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
    CHECK(
        !mesh.has(VuMesh::normal) && !mesh.has(VuMesh::texCoord0) && !mesh.has(VuMesh::texCoord1) &&
        !mesh.has(VuMesh::color));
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

    // The words of the chain, as framework/include/ps2/mesh.h gives them.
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
    CHECK_EQ(VuMesh::groupQwordsFor(VuMesh::position | VuMesh::texCoord0), 6);
    CHECK_EQ(VuMesh::groupQwordsFor(VuMesh::position | VuMesh::texCoord1 | VuMesh::color), 10);
    CHECK_EQ(
        VuMesh::groupQwordsFor(
            VuMesh::position | VuMesh::normal | VuMesh::texCoord0 | VuMesh::texCoord1 | VuMesh::color),
        15);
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

void testGif()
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

void testVif()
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

void testDma()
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

} // namespace

namespace endgame {

[[noreturn]] void fail(
    const char *file,
    int line,
    const char *what)
{
    std::printf("PS2_ASSERT failed: %s at %s:%d\n", what, file, line);
    std::abort();
}

} // namespace endgame

int main()
{
    testGsEncoders();
    testTextureEncoders();
    testGsTextureHeader();
    testVuMeshHeader();
    testPrivilegedEncoders();
    testGif();
    testVif();
    testDma();
    testPacket();
    testCubeProjection();
    std::printf("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
