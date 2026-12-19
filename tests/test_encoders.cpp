// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// Host-side checks of everything in the framework that does not need the hardware: register
// encoders against ps2sdk's macros, Packet alignment rules, the .etx texture header, the .ems
// mesh header, and the cube's projection maths. Then s04_bunny's side of its microprogram: the
// constants, the chain a frame that draws a mesh becomes, the model the EE test compares VU1 with
// (bunny_model.h, tests/ee_bunny.cpp), and the orbit. Then s02_clipping's: its constants, clip
// space and the GS's reach, the model of its microprogram (clipping_model.h,
// tests/ee_clipping.cpp), and the camera and the controller's sticks. Then s05_chessboard's own
// microprogram: its constants, its clip volume and its model (chessboard_model.h,
// tests/ee_chessboard.cpp). Then s12_water's: its constants, a strip's and a chunk's codes, and the
// model of its microprogram against the waves worked out in double (water_model.h,
// tests/ee_water.cpp). And GS memory: the surfaces
// and texture pages the MemoryManager hands out, the buffers each DisplayConfig takes with the
// display registers and GS packets that follow, and the chain that uploads a .etx texture to the
// pages it is given (surface.h, memory_manager.h, display.h, texture.h).

#include "bunny_model.h"
#include "chessboard_model.h"
#include "clipping_model.h"
#include "core/math.h"
#include "core/transform.h"
#include "dynamics/camera_controller.h"
#include "geo/geo.h"
#include "graphics/camera.h"
#include "graphics/dispatch_list.h"
#include "graphics/display.h"
#include "graphics/frame_state.h"
#include "graphics/hw.h"
#include "graphics/memory_manager.h"
#include "graphics/material.h"
#include "graphics/mesh.h"
#include "graphics/packet.h"
#include "graphics/shader.h"
#include "graphics/surface.h"
#include "graphics/texture.h"
#include "input/controller.h"
#include "io/files.h"
#include "ps2sdk_reference.h"
#include "s02_clipping_vu1.h"
#include "s04_bunny_vu1.h"
#include "s05_chessboard_vu1.h"
#include "s12_water_vu1.h"
#include "scene/node.h"
#include "water_model.h"

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <span>
#include <string>
#include <vector>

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
using namespace eg::geo;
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
    // The TEX0 of uvmapping.png as PSMT4 with its texels at page 480 and its CLUT at page 496.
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

// What the GS receives from a chain that uploads a texture: the chain followed as the DMAC follows
// it (EE p.60), a cnt or end tag bringing the qwords after it and a ref tag those at its address,
// which is somewhere in the file. Notes whether every tag's upper half is [NOP][DIRECT n] for the
// n qwords it brings, which is what lets VIF1 take the chain.
struct Received
{
    std::vector<Qword> qwords;
    uint32_t tags = 0;
    uint32_t refs = 0;
    bool directs = true;
    bool ended = false;
};

Received receive(
    const Packet &chain,
    const void *file,
    uint32_t fileQwords)
{
    Received out;
    const Qword *fileBegin = static_cast<const Qword *>(file);
    const Qword *q = chain.data();
    const Qword *end = q + chain.qwords();
    while (q < end && !out.ended)
    {
        const uint32_t qwc = (uint32_t)(q->lo & 0xFFFF);
        const dma::Id id = (dma::Id)(q->lo >> 28 & 7);
        ++out.tags;
        out.directs = out.directs && q->hi == dword(vif::nop(), vif::direct(qwc));
        if (id == dma::Id::ref)
        {
            // ADDR is a physical address; on the host that is the low bits of the pointer.
            const uint32_t address = (uint32_t)(q->lo >> 32 & 0x7FFFFFFF);
            const uint32_t index = ((address - mem::physical(fileBegin)) & (uint32_t)mem::physicalMask) / 16;
            EG_ASSERT(index + qwc <= fileQwords);
            out.qwords.insert(out.qwords.end(), fileBegin + index, fileBegin + index + qwc);
            ++out.refs;
            ++q;
        }
        else
        {
            EG_ASSERT(id == dma::Id::cnt || id == dma::Id::end);
            EG_ASSERT(q + 1 + qwc <= end);
            out.qwords.insert(out.qwords.end(), q + 1, q + 1 + qwc);
            out.ended = id == dma::Id::end;
            q += 1 + qwc;
        }
    }
    out.ended = out.ended && q == end;
    return out;
}

bool sameQwords(
    const std::vector<Qword> &a,
    const std::vector<Qword> &b)
{
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (a[i].lo != b[i].lo || a[i].hi != b[i].hi)
            return false;
    return true;
}

// How many GS packets a run of GIF data is, 0 if it is not whole packets: each GIFtag is followed
// by its data, and the last one alone has EOP.
uint32_t gsPackets(const std::vector<Qword> &data)
{
    uint32_t packets = 0;
    size_t i = 0;
    while (i < data.size())
    {
        const uint64_t tag = data[i].lo;
        const uint32_t nloop = (uint32_t)(tag & 0x7FFF);
        const uint32_t nreg = (uint32_t)(tag >> 60 & 0xF);
        const bool image = (tag >> 58 & 3) == (uint64_t)gif::Flg::image;
        i += 1 + (image ? nloop : nloop * nreg);
        if (tag >> 15 & 1)
        {
            ++packets;
            if (i != data.size())
                return 0;
        }
    }
    return i == data.size() ? packets : 0;
}

// The registers of a host-to-local transfer as GIF data, as writeUploadChain() has to send them.
void appendTransfer(
    std::vector<Qword> &out,
    uint32_t dbp,
    uint32_t dbw,
    uint32_t dpsm,
    uint32_t width,
    uint32_t height)
{
    out.push_back(gif::adTag(4, false));
    out.push_back(gif::ad(gs::BITBLTBUF, ref::bitbltbuf(0, 0, 0, dbp, dbw, dpsm)));
    out.push_back(gif::ad(gs::TRXPOS, 0));
    out.push_back(gif::ad(gs::TRXREG, ref::trxreg(width, height)));
    out.push_back(gif::ad(gs::TRXDIR, 0));
}

// A .etx file's header, field by field as tools/png2gs.py packs it ("<4sHHHBBHHIIQ").
void writeTextureHeader(
    Qword *file,
    uint16_t width,
    uint16_t height,
    uint8_t psm,
    uint8_t cpsm,
    uint16_t tbw,
    uint16_t pages,
    uint32_t texelQwords,
    uint32_t clutQwords)
{
    uint8_t *bytes = reinterpret_cast<uint8_t *>(file);
    std::memset(bytes, 0, 32);
    std::memcpy(bytes, "GSTX", 4);
    const uint16_t version = 2;
    std::memcpy(bytes + 4, &version, 2);
    std::memcpy(bytes + 6, &width, 2);
    std::memcpy(bytes + 8, &height, 2);
    bytes[10] = psm;
    bytes[11] = cpsm;
    std::memcpy(bytes + 12, &tbw, 2);
    std::memcpy(bytes + 14, &pages, 2);
    std::memcpy(bytes + 16, &texelQwords, 4);
    std::memcpy(bytes + 20, &clutQwords, 4);
}

// An IMAGE packet of n qwords, each marked so that one can be told from another.
void writeImage(
    Qword *packet,
    uint32_t qwords,
    uint64_t mark)
{
    packet[0] = gif::tag(qwords, false, false, 0, gif::Flg::image, 0, 0);
    for (uint32_t i = 1; i <= qwords; ++i)
        packet[i] = Qword{mark + i, ~(mark + i)};
}

// [t103] A .etx file says what a texture is and not where it goes: the MemoryManager says that when
// the file is loaded, and Texture writes what depends on it, the chain that uploads the texture
// and its TEX0.
void testTexture()
{
    // uvmapping.etx as the export makes it, the header spelled out byte by byte: 512x512 PSMT4 is
    // 16 pages of 128x128 texels; the texels are 8192 qwords behind one GIFtag and the 16-colour
    // CLUT is 4 behind another.
    constexpr uint32_t UV_TEXELS = 1 + 8192;
    constexpr uint32_t UV_CLUT = 1 + 4;
    constexpr uint32_t UV_QWORDS = 2 + UV_TEXELS + UV_CLUT;
    static Qword uvFile[UV_QWORDS];
    // clang-format off
    const uint8_t header[32] = {
        'G',  'S',  'T',  'X',                           // magic
        2,    0,                                         // version
        0x00, 0x02,                                      // width 512
        0x00, 0x02,                                      // height 512
        0x14,                                            // PSMT4
        0x00,                                            // CLUT in PSMCT32
        0x08, 0x00,                                      // tbw 8
        0x10, 0x00,                                      // 16 pages
        0x01, 0x20, 0x00, 0x00,                          // 8193 qwords of texels
        0x05, 0x00, 0x00, 0x00,                          // 5 qwords of CLUT
        0,    0,    0,    0,    0,    0,    0,    0};    // reserved
    // clang-format on
    std::memcpy(uvFile, header, 32);
    writeImage(uvFile + 2, 8192, 0x1000000);
    writeImage(uvFile + 2 + UV_TEXELS, 4, 0x2000000);

    TextureHeader read;
    std::memcpy(&read, uvFile, sizeof read);
    CHECK_EQ(read.version, TEXTURE_VERSION);
    CHECK_EQ(read.width, 512);
    CHECK_EQ(read.height, 512);
    CHECK_EQ(read.psm, gs::PSMT4);
    CHECK_EQ(read.cpsm, gs::PSMCT32);
    CHECK_EQ(read.tbw, 8);
    CHECK_EQ(read.pages, 16);
    CHECK_EQ(read.texelQwords, UV_TEXELS);
    CHECK_EQ(read.clutQwords, UV_CLUT);
    CHECK_EQ(read.reserved, 0);
    CHECK_EQ(uploadChainQwords(read, uvFile), 17);

    {
        // With the default display's buffers at the top of memory, the texture is at the bottom
        // and its CLUT in the highest page that was free, which is the one under the Z buffer.
        MemoryManager memory;
        const DisplaySurfaces display = allocateDisplaySurfaces(memory, DisplayConfig{});
        const uint32_t clutPage = display.depth->page() - 1;
        CHECK_EQ(clutPage, 111);

        const Texture texture(uvFile, memory);
        CHECK_EQ(texture.width(), 512);
        CHECK_EQ(texture.height(), 512);
        CHECK_EQ(texture.psm(), gs::PSMT4);
        CHECK(texture.hasClut());
        CHECK_EQ(texture.header().tbw, 8);
        CHECK(static_cast<bool>(texture.memory()));
        CHECK_EQ(texture.memory().page(), 0);
        CHECK_EQ(texture.memory().pages(), 16);
        CHECK_EQ(texture.memory().tbp(), 0);
        CHECK_EQ(texture.memory().cbp(), clutPage * 32);
        CHECK_EQ(memory.texturePages(), 16);
        CHECK_EQ(memory.clutPages(), 1);
        CHECK_EQ(memory.textures(), 1);

        // TEX0 from the header and the address: TBP0, TBW, PSM, TW and TH 2^9, TCC, MODULATE, CBP,
        // the CLUT in PSMCT32 and CSM1, and CLD 1 to load it.
        CHECK_EQ(texture.tex0(), ref::tex0(0, 8, 0x14, 9, 9, 1, 0, clutPage * 32, 0, 0, 0, 1));
        CHECK_EQ(texture.tex0(gs::Tfx::decal, false, 0), ref::tex0(0, 8, 0x14, 9, 9, 0, 1, clutPage * 32, 0, 0, 0, 0));

        // The chain, qword by qword.
        const Packet &chain = texture.uploadChain();
        const Qword *q = chain.data();
        CHECK_EQ(chain.qwords(), 17);
        CHECK_EQ(q[0].lo, 0x10000005);              // cnt, 5 qwords
        CHECK_EQ(q[0].hi, 0x5000000500000000ull);   // NOP, DIRECT 5
        CHECK_EQ(q[1].lo, gif::adTag(4, false).lo); // four registers, no EOP
        CHECK_EQ(q[1].lo, 4ull | 1ull << 60);
        CHECK_EQ(q[1].hi, 0xE);
        CHECK(q[2].hi == (uint64_t)gs::BITBLTBUF && q[2].lo == ref::bitbltbuf(0, 0, 0, 0, 8, 0x14));
        CHECK(q[3].hi == (uint64_t)gs::TRXPOS && q[3].lo == 0);
        CHECK(q[4].hi == (uint64_t)gs::TRXREG && q[4].lo == ref::trxreg(512, 512));
        CHECK(q[5].hi == (uint64_t)gs::TRXDIR && q[5].lo == 0);
        CHECK_EQ(q[6].lo, dma::tag(UV_TEXELS, dma::Id::ref, mem::physical(uvFile + 2))); // the texels, in the file
        CHECK_EQ(q[6].lo & 0xFFFF, 8193);
        CHECK_EQ(q[6].lo >> 28 & 7, 3);
        CHECK_EQ(q[6].hi, (uint64_t)(0x50000000u | 8193) << 32);
        CHECK_EQ(q[7].lo, 0x10000005);
        CHECK(q[9].hi == (uint64_t)gs::BITBLTBUF && q[9].lo == ref::bitbltbuf(0, 0, 0, clutPage * 32, 1, 0));
        CHECK(q[11].hi == (uint64_t)gs::TRXREG && q[11].lo == ref::trxreg(8, 2)); // 16 colours: 8 by 2
        CHECK_EQ(q[13].lo, dma::tag(UV_CLUT, dma::Id::ref, mem::physical(uvFile + 2 + UV_TEXELS)));
        CHECK_EQ(q[13].hi, (uint64_t)(0x50000000u | 5) << 32);
        CHECK_EQ(q[14].lo, 0x70000002); // end, 2 qwords
        CHECK_EQ(q[14].hi, 0x5000000200000000ull);
        CHECK_EQ(q[15].lo, 1ull | 1ull << 15 | 1ull << 60); // one register, EOP
        CHECK(q[16].hi == (uint64_t)gs::TEXFLUSH);

        // What reaches the GS is one packet: the registers of the transfer, the file's texels,
        // the same for the CLUT, and TEXFLUSH.
        const Received received = receive(chain, uvFile, UV_QWORDS);
        CHECK(received.ended);
        CHECK(received.directs);
        CHECK_EQ(received.tags, 5);
        CHECK_EQ(received.refs, 2);
        std::vector<Qword> want;
        appendTransfer(want, 0, 8, 0x14, 512, 512);
        want.insert(want.end(), uvFile + 2, uvFile + 2 + UV_TEXELS);
        appendTransfer(want, clutPage * 32, 1, 0x00, 8, 2);
        want.insert(want.end(), uvFile + 2 + UV_TEXELS, uvFile + UV_QWORDS);
        want.push_back(gif::adTag(1, true));
        want.push_back(gif::ad(gs::TEXFLUSH, 0));
        CHECK_EQ(received.qwords.size(), 5 + UV_TEXELS + 5 + UV_CLUT + 2);
        CHECK(sameQwords(received.qwords, want));
        CHECK_EQ(gsPackets(received.qwords), 1);

        {
            // The same file again is another texture: the pages after the first, and the next
            // place in the CLUT page.
            const Texture second(uvFile, memory);
            CHECK_EQ(second.memory().page(), 16);
            CHECK_EQ(second.memory().cbp(), clutPage * 32 + 4);
            CHECK_EQ(second.tex0(), ref::tex0(16 * 32, 8, 0x14, 9, 9, 1, 0, clutPage * 32 + 4, 0, 0, 0, 1));
            CHECK_EQ(second.uploadChain().data()[2].lo, ref::bitbltbuf(0, 0, 0, 16 * 32, 8, 0x14));
            CHECK_EQ(second.uploadChain().data()[9].lo, ref::bitbltbuf(0, 0, 0, clutPage * 32 + 4, 1, 0));
            CHECK_EQ(memory.texturePages(), 32);
            CHECK_EQ(memory.clutPages(), 1);
        }
        // It hands its pages back when it goes, and they are free once the GS has finished.
        CHECK_EQ(memory.texturePages(), 16);
        CHECK_EQ(memory.pendingPages(), 16);
        memory.collect();
        CHECK_EQ(memory.pendingPages(), 0);
        CHECK_EQ(memory.freePages(), GS_PAGES - 400 - 16 - 1);
    }

    {
        // Direct colour, and texels in more than one IMAGE packet: 64x64 PSMCT32 is two pages and
        // 1024 qwords, here as 512 and 512. No CLUT, so one transfer, and TEX0 has no CBP or CLD.
        constexpr uint32_t QWORDS = 2 + 513 + 513;
        static Qword file[QWORDS];
        writeTextureHeader(file, 64, 64, gs::PSMCT32, TEXTURE_NO_CLUT, 1, 2, 1026, 0);
        writeImage(file + 2, 512, 0x3000000);
        writeImage(file + 2 + 513, 512, 0x4000000);

        MemoryManager memory;
        TextureMemory below = memory.allocateTexture(7, false);
        const Texture texture(file, memory);
        CHECK(!texture.hasClut());
        CHECK_EQ(texture.memory().page(), 7);
        CHECK_EQ(texture.memory().pages(), 2);
        CHECK(!texture.memory().hasClut());
        CHECK_EQ(memory.clutPages(), 0);
        CHECK_EQ(texture.tex0(), ref::tex0(7 * 32, 1, 0x00, 6, 6, 1, 0, 0, 0, 0, 0, 0));

        const Packet &chain = texture.uploadChain();
        CHECK_EQ(chain.qwords(), 6 + 2 + 3);
        CHECK_EQ(uploadChainQwords(texture.header(), file), 11);
        CHECK_EQ(chain.data()[6].lo, dma::tag(513, dma::Id::ref, mem::physical(file + 2)));
        CHECK_EQ(chain.data()[7].lo, dma::tag(513, dma::Id::ref, mem::physical(file + 2 + 513)));
        const Received received = receive(chain, file, QWORDS);
        CHECK(received.ended && received.directs);
        CHECK_EQ(received.refs, 2);
        std::vector<Qword> want;
        appendTransfer(want, 7 * 32, 1, 0x00, 64, 64);
        want.insert(want.end(), file + 2, file + QWORDS);
        want.push_back(gif::adTag(1, true));
        want.push_back(gif::ad(gs::TEXFLUSH, 0));
        CHECK(sameQwords(received.qwords, want));
        CHECK_EQ(gsPackets(received.qwords), 1);
    }

    {
        // 256 colours: the CLUT is a 16 by 16 image, 64 qwords, and takes all four blocks of its place.
        constexpr uint32_t QWORDS = 2 + 513 + 65;
        static Qword file[QWORDS];
        writeTextureHeader(file, 128, 64, gs::PSMT8, gs::PSMCT32, 2, 1, 513, 65);
        writeImage(file + 2, 512, 0x5000000);
        writeImage(file + 2 + 513, 64, 0x6000000);

        MemoryManager memory;
        const Texture texture(file, memory);
        CHECK_EQ(texture.memory().page(), 0);
        CHECK_EQ(texture.memory().cbp(), 511 * 32); // nothing else has the top page
        CHECK_EQ(texture.tex0(), ref::tex0(0, 2, 0x13, 7, 6, 1, 0, 511 * 32, 0, 0, 0, 1));
        const Qword *q = texture.uploadChain().data();
        CHECK_EQ(texture.uploadChain().qwords(), 17);
        CHECK_EQ(q[2].lo, ref::bitbltbuf(0, 0, 0, 0, 2, 0x13));
        CHECK_EQ(q[4].lo, ref::trxreg(128, 64));
        CHECK_EQ(q[9].lo, ref::bitbltbuf(0, 0, 0, 511 * 32, 1, 0));
        CHECK_EQ(q[11].lo, ref::trxreg(16, 16));
        const Received received = receive(texture.uploadChain(), file, QWORDS);
        CHECK(received.ended && received.directs);
        CHECK_EQ(received.qwords.size(), 5 + 513 + 5 + 65 + 2);
        CHECK_EQ(gsPackets(received.qwords), 1);
    }
}

// A whole .ems file: one triangle, positions only, as the Godot exporter writes it
// (tests/test_godot_mesh.py checks the exporter against the same numbers). The header is spelled
// out byte by byte; the chain is built with the framework's own encoders, which must come to the
// words the format gives.
void testMeshHeader()
{
    alignas(16) uint8_t file[80 + 16 * 7]{};
    // clang-format off
    const uint8_t header[80] = {
        'V',  'U',  'M',  'S',                                                                          // magic
        3,    0,                                                                                        // version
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
        qword(Mesh::NO_KICK, Mesh::NO_KICK, Mesh::KICK, Mesh::NO_KICK),
        qword(vif::mscnt(), vif::nop(), vif::nop(), vif::nop()),
    };
    std::memcpy(file + 80, chain, sizeof chain);

    const Mesh mesh(file);
    CHECK_EQ(mesh.attributes(), Mesh::position);
    CHECK(mesh.has(Mesh::position));
    CHECK(!mesh.has(Mesh::normal) && !mesh.has(Mesh::st0) && !mesh.has(Mesh::st1) && !mesh.has(Mesh::color));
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
    CHECK((Mesh::NO_KICK & 0x8000) != 0 && (Mesh::NO_KICK & 0xFFFF) == 0x8000);
    CHECK_EQ((uint32_t)std::bit_cast<float>(Mesh::NO_KICK), 0x8080);
    CHECK((Mesh::KICK & 0x8000) == 0 && (uint32_t)std::bit_cast<float>(Mesh::KICK) == 0);

    CHECK_EQ(Mesh::groupQwordsFor(Mesh::position), 4);
    CHECK_EQ(Mesh::groupQwordsFor(Mesh::position | Mesh::normal), 7);
    CHECK_EQ(Mesh::groupQwordsFor(Mesh::position | Mesh::st0), 6);
    CHECK_EQ(Mesh::groupQwordsFor(Mesh::position | Mesh::st1 | Mesh::color), 10);
    CHECK_EQ(Mesh::groupQwordsFor(Mesh::position | Mesh::normal | Mesh::st0 | Mesh::st1 | Mesh::color), 15);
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

    // bytes(): an object as it lies in memory, floats and integers alike, from wherever the
    // cursor is.
    struct Mixed
    {
        float f[2];
        uint32_t u;
        float g;
    };
    const Mixed mixed{{1.0f, -2.5f}, 0xDEADBEEF, 0.1f};
    p.reset();
    p.word(7);
    p.bytes(&mixed, sizeof mixed);
    CHECK_EQ(p.words(), 5);
    uint32_t written[5];
    std::memcpy(written, storage, sizeof written);
    CHECK_EQ(written[0], 7);
    CHECK_EQ(written[1], 0x3F800000); // 1.0f
    CHECK_EQ(written[2], 0xC0200000); // -2.5f
    CHECK_EQ(written[3], 0xDEADBEEF);
    CHECK_EQ(written[4], std::bit_cast<uint32_t>(0.1f));
}

// [t102] A Surface: the pages a buffer takes, the formats, and the registers that follow from where
// the MemoryManager put it.
void testSurface()
{
    // A page is 64 pixels wide, and 32 lines at 32 bits a pixel or 64 at 16; what is left over at
    // the right or at the bottom takes whole pages too.
    CHECK_EQ(bufferPages({640, 512}, 32), 160);
    CHECK_EQ(bufferPages({640, 512}, 16), 80);
    CHECK_EQ(bufferPages({640, 480}, 32), 150);
    CHECK_EQ(bufferPages({640, 480}, 16), 80); // 7.5 rows of pages are 8
    CHECK_EQ(bufferPages({512, 448}, 32), 112);
    CHECK_EQ(bufferPages({320, 256}, 32), 40);
    CHECK_EQ(bufferPages({320, 256}, 16), 20);
    CHECK_EQ(bufferPages({64, 32}, 32), 1);
    CHECK_EQ(bufferPages({65, 33}, 32), 4);
    CHECK_EQ(bufferPages({100, 100}, 32), 2 * 4);
    CHECK_EQ(bufferPages({1, 1}, 16), 1);

    // The Z modes as BITBLTBUF and TEX0 name them (GS p.27); ZBUF.PSM is their low four bits.
    CHECK_EQ(gs::PSMZ32, 0x30);
    CHECK_EQ(gs::PSMZ24, 0x31);
    CHECK_EQ(gs::PSMZ16, 0x32);
    CHECK_EQ(gs::PSMZ16S, 0x3A);
    CHECK_EQ(gs::zbuf(280, gs::PSMZ32, false), ref::zbuf(280, 0, 0));
    CHECK_EQ(gs::zbuf(280, gs::PSMZ16S, true), ref::zbuf(280, 0xA, 1));
    CHECK_EQ(gs::zbuf(280, gs::PSMZ16, true), ref::zbuf(280, 2, 1));
    for (uint32_t psm : {gs::PSMZ32, gs::PSMZ24, gs::PSMZ16, gs::PSMZ16S})
        CHECK(gs::isDepthFormat(psm) && gs::isBufferFormat(psm));
    for (uint32_t psm : {gs::PSMCT32, gs::PSMCT24, gs::PSMCT16, gs::PSMCT16S})
        CHECK(!gs::isDepthFormat(psm) && gs::isBufferFormat(psm));
    for (uint32_t psm : {gs::PSMT8, gs::PSMT4})
        CHECK(!gs::isDepthFormat(psm) && !gs::isBufferFormat(psm));
    for (uint32_t psm : {gs::PSMCT32, gs::PSMCT24, gs::PSMZ32, gs::PSMZ24})
        CHECK_EQ(gs::bufferBits(psm), 32);
    for (uint32_t psm : {gs::PSMCT16, gs::PSMCT16S, gs::PSMZ16, gs::PSMZ16S})
        CHECK_EQ(gs::bufferBits(psm), 16);

    // One group of formats for a frame buffer and its Z buffer (GS p.26): PSMCT16 goes with PSMZ16
    // and nothing else does.
    for (uint32_t colour : {gs::PSMCT32, gs::PSMCT24, gs::PSMCT16S})
    {
        for (uint32_t depth : {gs::PSMZ32, gs::PSMZ24, gs::PSMZ16S})
            CHECK(gs::sameFormatGroup(colour, depth));
        CHECK(!gs::sameFormatGroup(colour, gs::PSMZ16));
    }
    CHECK(gs::sameFormatGroup(gs::PSMCT16, gs::PSMZ16));
    CHECK(!gs::sameFormatGroup(gs::PSMCT16, gs::PSMZ32) && !gs::sameFormatGroup(gs::PSMCT16, gs::PSMZ16S));

    CHECK_EQ(gs::sizeLog2(1), 0);
    CHECK_EQ(gs::sizeLog2(64), 6);
    CHECK_EQ(gs::sizeLog2(65), 7);
    CHECK_EQ(gs::sizeLog2(480), 9);
    CHECK_EQ(gs::sizeLog2(512), 9);
    CHECK_EQ(gs::sizeLog2(640), 10);
    CHECK_EQ(gs::sizeLog2(1024), 10);

    // Surfaces come from the top of memory, each under the last: a quarter-size colour buffer and
    // two Z buffers for it, one of each group.
    MemoryManager memory;
    const SurfacePtr colour = memory.allocateSurface({320, 256}, gs::PSMCT32);
    const SurfacePtr depth = memory.allocateSurface({320, 256}, gs::PSMZ16S);
    const SurfacePtr depth16 = memory.allocateSurface({320, 256}, gs::PSMZ16);
    CHECK(colour && depth && depth16);
    CHECK_EQ(colour->page(), 472);
    CHECK_EQ(colour->pages(), 40);
    CHECK_EQ(colour->end(), GS_PAGES);
    CHECK_EQ(colour->width64(), 5);
    CHECK_EQ(colour->bits(), 32);
    CHECK(!colour->isDepth());
    CHECK_EQ(colour->extent().width, 320);
    CHECK_EQ(colour->extent().height, 256);
    CHECK_EQ(depth->page(), 452);
    CHECK_EQ(depth->pages(), 20);
    CHECK_EQ(depth->end(), colour->page());
    CHECK_EQ(depth->bits(), 16);
    CHECK(depth->isDepth());
    CHECK_EQ(depth16->page(), 432);

    // The registers a surface gives: FRAME to draw into it, ZBUF to test against it, DISPFB to
    // show it, and TEX0 to read it as a texture of the power of two that holds it (512 by 256),
    // which a Z surface can be as well.
    CHECK_EQ(colour->frame(), ref::frame(472, 5, 0x00, 0));
    CHECK_EQ(colour->frame(0xFF000000), ref::frame(472, 5, 0x00, 0xFF000000));
    CHECK_EQ(depth->zbuf(false), ref::zbuf(452, 0xA, 0));
    CHECK_EQ(depth->zbuf(true), ref::zbuf(452, 0xA, 1));
    CHECK_EQ(depth16->zbuf(false), ref::zbuf(432, 0x2, 0));
    CHECK_EQ(colour->scissor(), ref::scissor(0, 319, 0, 255));
    CHECK_EQ(colour->dispfb(), ref::dispfb(472, 5, 0x00, 0, 0));
    CHECK_EQ(colour->tex0(gs::Tfx::decal, false), ref::tex0(472 * 32, 5, 0x00, 9, 8, 0, 1, 0, 0, 0, 0, 0));
    CHECK_EQ(colour->tex0(gs::Tfx::modulate, true), ref::tex0(472 * 32, 5, 0x00, 9, 8, 1, 0, 0, 0, 0, 0, 0));
    CHECK_EQ(depth->tex0(gs::Tfx::decal, false), ref::tex0(452 * 32, 5, 0x3A, 9, 8, 0, 1, 0, 0, 0, 0, 0));

    // What can be drawn together: a colour surface and a Z surface of its width and group, with
    // lines enough.
    const SurfacePtr small = memory.allocateSurface({256, 256}, gs::PSMZ32);
    const SurfacePtr tall = memory.allocateSurface({320, 512}, gs::PSMZ32);
    const SurfacePtr colour16 = memory.allocateSurface({320, 256}, gs::PSMCT16);
    CHECK(drawsWith(*colour, *depth));
    CHECK(!drawsWith(*colour, *depth16)); // PSMCT32 with PSMZ16
    CHECK(drawsWith(*colour16, *depth16));
    CHECK(!drawsWith(*colour16, *depth));
    CHECK(!drawsWith(*colour, *small)); // 4 pages across, not 5
    CHECK(drawsWith(*colour, *tall));
    CHECK(!drawsWith(*depth, *colour));
    CHECK(!drawsWith(*colour, *colour));
    CHECK_EQ(memory.surfaces(), 6);
}

// [t102] The MemoryManager: surfaces from the top, textures from the bottom, CLUTs eight to a page,
// and what is handed back free again once the GS has finished with it.
void testMemoryManager()
{
    {
        MemoryManager memory;
        CHECK_EQ(memory.freePages(), GS_PAGES);
        CHECK_EQ(memory.largestFreeRun(), GS_PAGES);
        CHECK_EQ(memory.surfaceFloor(), GS_PAGES);

        // Textures: the lowest run of pages that holds each.
        TextureMemory a = memory.allocateTexture(16, false);
        TextureMemory b = memory.allocateTexture(8, false);
        TextureMemory c = memory.allocateTexture(4, false);
        CHECK(a && b && c);
        CHECK_EQ(a.page(), 0);
        CHECK_EQ(b.page(), 16);
        CHECK_EQ(c.page(), 24);
        CHECK_EQ(a.tbp(), 0);
        CHECK_EQ(b.tbp(), 16 * 32);
        CHECK(!a.hasClut());
        CHECK_EQ(memory.texturePages(), 28);
        CHECK_EQ(memory.textures(), 3);
        CHECK_EQ(memory.freePages(), GS_PAGES - 28);

        // One handed back is not free until collect(): a frame on its way to the GS may read it.
        b = TextureMemory();
        CHECK(!b);
        CHECK_EQ(memory.texturePages(), 20);
        CHECK_EQ(memory.pendingPages(), 8);
        CHECK_EQ(memory.freePages(), GS_PAGES - 28);
        TextureMemory d = memory.allocateTexture(8, false);
        CHECK_EQ(d.page(), 28);
        memory.collect();
        CHECK_EQ(memory.pendingPages(), 0);
        CHECK_EQ(memory.freePages(), GS_PAGES - 28);

        // Then the gap is the lowest place for whatever fits it, and too small for anything larger.
        // Nothing is moved to make room.
        TextureMemory e = memory.allocateTexture(12, false);
        CHECK_EQ(e.page(), 36);
        TextureMemory f = memory.allocateTexture(6, false);
        CHECK_EQ(f.page(), 16);
        TextureMemory g = memory.allocateTexture(2, false);
        CHECK_EQ(g.page(), 22);
        TextureMemory h = memory.allocateTexture(1, false);
        CHECK_EQ(h.page(), 48);

        // Moving one moves the right to its pages: what it is moved from is empty and hands
        // nothing back, and what it is moved onto hands back what it had.
        TextureMemory moved(std::move(a));
        CHECK(moved && !a);
        CHECK_EQ(moved.page(), 0);
        CHECK_EQ(moved.pages(), 16);
        CHECK_EQ(memory.textures(), 7);
        h = std::move(g);
        CHECK(h && !g);
        CHECK_EQ(h.page(), 22);
        CHECK_EQ(memory.textures(), 6);
        CHECK_EQ(memory.pendingPages(), 1); // page 48
        memory.collect();
        TextureMemory again = memory.allocateTexture(1, false);
        CHECK_EQ(again.page(), 48); // everything below it is taken
    }

    {
        // No room: an empty TextureMemory or SurfacePtr, and nothing changed.
        MemoryManager memory;
        const DisplaySurfaces display = allocateDisplaySurfaces(memory, DisplayConfig{});
        CHECK_EQ(memory.largestFreeRun(), 112);
        TextureMemory tooBig = memory.allocateTexture(113, false);
        CHECK(!tooBig);
        CHECK_EQ(tooBig.pages(), 0);
        SurfacePtr noRoom = memory.allocateSurface({640, 512}, gs::PSMCT32);
        CHECK(!noRoom);
        CHECK_EQ(memory.freePages(), 112);
        CHECK_EQ(memory.textures(), 0);
        CHECK_EQ(memory.surfaces(), 3);

        // All of it for one texture leaves no page for its CLUT, and then it gets neither.
        TextureMemory noClut = memory.allocateTexture(112, true);
        CHECK(!noClut);
        CHECK_EQ(memory.freePages(), 112);
        CHECK_EQ(memory.clutPages(), 0);
        TextureMemory fits = memory.allocateTexture(111, true);
        CHECK(fits && fits.hasClut());
        CHECK_EQ(fits.page(), 0);
        CHECK_EQ(fits.cbp(), 111 * 32);
        CHECK_EQ(memory.freePages(), 0);
        CHECK_EQ(memory.largestFreeRun(), 0);
    }

    {
        // An off-screen surface comes and goes: it takes the pages under the display's, and when it
        // has gone they are the textures' again.
        MemoryManager memory;
        const DisplaySurfaces display = allocateDisplaySurfaces(memory, DisplayConfig{});
        const uint32_t floor = display.depth->page();
        CHECK_EQ(floor, 112);
        TextureMemory texture = memory.allocateTexture(64, false);
        {
            const SurfacePtr quarter = memory.allocateSurface({320, 256}, gs::PSMCT32);
            CHECK(quarter != nullptr);
            CHECK_EQ(quarter->pages(), 40);
            CHECK_EQ(quarter->end(), floor);
            CHECK_EQ(memory.surfaceFloor(), floor - 40);
            CHECK_EQ(memory.surfaces(), 4);
            CHECK_EQ(memory.surfacePages(), 440);
            CHECK_EQ(memory.largestFreeRun(), 8);
            CHECK(!memory.allocateTexture(9, false));

            // Each can be drawn with the display's Z buffer only if it is as wide: this one is not.
            CHECK(!drawsWith(*quarter, *display.depth));
        }
        CHECK_EQ(memory.surfaces(), 3);
        CHECK_EQ(memory.surfacePages(), 400);
        CHECK_EQ(memory.surfaceFloor(), floor);
        CHECK_EQ(memory.pendingPages(), 40);
        CHECK(!memory.allocateTexture(9, false)); // not before the GS has finished with it
        memory.collect();
        CHECK_EQ(memory.largestFreeRun(), 48);
        TextureMemory large = memory.allocateTexture(48, false);
        CHECK(static_cast<bool>(large));
        CHECK_EQ(large.page(), 64);

        // And the surfaces themselves are no more than MAX_SURFACES at once, their places reused.
        for (int i = 0; i < 20; ++i)
        {
            large = TextureMemory();
            memory.collect();
            const SurfacePtr again = memory.allocateSurface({320, 256}, gs::PSMCT16S);
            CHECK(again && again->end() == floor && again->pages() == 20);
        }
    }

    {
        // CLUTs: four blocks each, eight to a page, the page the highest that is free. A page is
        // taken when the first of its eight is and is an ordinary page again when the last has gone.
        MemoryManager memory;
        const SurfacePtr top = memory.allocateSurface({64, 32}, gs::PSMCT32); // page 511
        TextureMemory textures[17];
        for (uint32_t i = 0; i < 8; ++i)
        {
            textures[i] = memory.allocateTexture(1, true);
            CHECK(textures[i] && textures[i].hasClut());
            CHECK_EQ(textures[i].page(), i);
            CHECK_EQ(textures[i].cbp(), 510 * 32 + i * MemoryManager::CLUT_BLOCKS);
        }
        CHECK_EQ(memory.clutPages(), 1);
        CHECK_EQ(MemoryManager::CLUTS_PER_PAGE, 8);
        for (uint32_t i = 8; i < 17; ++i)
            textures[i] = memory.allocateTexture(1, true);
        CHECK_EQ(textures[8].cbp(), 509 * 32);
        CHECK_EQ(textures[15].cbp(), 509 * 32 + 28);
        CHECK_EQ(textures[16].cbp(), 508 * 32);
        CHECK_EQ(memory.clutPages(), 3);
        CHECK_EQ(memory.freePages(), GS_PAGES - 1 - 17 - 3);

        // A surface made now goes under the CLUT pages.
        {
            const SurfacePtr under = memory.allocateSurface({128, 64}, gs::PSMCT32);
            CHECK_EQ(under->end(), 508);
        }

        // A place handed back is the next one used, once collected.
        textures[3] = TextureMemory();
        TextureMemory early = memory.allocateTexture(1, true);
        CHECK_EQ(early.cbp(), 508 * 32 + 4); // not the one handed back: the GS may still read it
        memory.collect();
        TextureMemory late = memory.allocateTexture(1, true);
        CHECK_EQ(late.cbp(), 510 * 32 + 3 * MemoryManager::CLUT_BLOCKS);
        CHECK_EQ(late.page(), 3);

        // The second page's eight all gone: the page is free, and the others are as they were.
        for (uint32_t i = 8; i < 16; ++i)
            textures[i] = TextureMemory();
        CHECK_EQ(memory.clutPages(), 3);
        memory.collect();
        CHECK_EQ(memory.clutPages(), 2);
        CHECK_EQ(textures[16].cbp(), 508 * 32);
        const SurfacePtr inGap = memory.allocateSurface({64, 32}, gs::PSMCT32);
        CHECK_EQ(inGap->page(), 509);
    }

    {
        // Many allocations and frees in no order, against a map kept here: nothing ever shares a
        // page with anything else, and the counts agree.
        MemoryManager memory;
        const DisplaySurfaces display = allocateDisplaySurfaces(memory, DisplayConfig{VideoStandard::ntsc, 512, 16});
        constexpr uint32_t SLOTS = 24;
        TextureMemory textures[SLOTS];
        SurfacePtr surfaces[4];
        uint32_t seed = 12345;
        const auto random = [&seed](uint32_t below) {
            seed = seed * 1664525u + 1013904223u;
            return (seed >> 8) % below;
        };
        bool disjoint = true;
        bool counted = true;
        for (int step = 0; step < 4000; ++step)
        {
            const uint32_t slot = random(SLOTS);
            if (random(8) == 0)
            {
                SurfacePtr &surface = surfaces[random(4)];
                if (surface)
                    surface.reset();
                else
                    surface = memory.allocateSurface({64 * (1 + random(5)), 32 * (1 + random(8))}, gs::PSMCT32);
            }
            else if (textures[slot])
                textures[slot] = TextureMemory();
            else
                textures[slot] = memory.allocateTexture(1 + random(32), random(2) == 0);
            if (random(4) == 0)
                memory.collect();

            uint8_t owners[GS_PAGES] = {};
            uint32_t texturePages = 0;
            uint32_t surfacePages = 0;
            uint32_t clutBlocks[SLOTS];
            uint32_t cluts = 0;
            const auto claim = [&owners, &disjoint](uint32_t page, uint32_t pages) {
                for (uint32_t i = page; i < page + pages; ++i)
                    disjoint = disjoint && i < GS_PAGES && owners[i]++ == 0;
            };
            for (const SurfacePtr *surface : {&display.back, &display.front, &display.depth})
                claim((*surface)->page(), (*surface)->pages());
            surfacePages += display.back->pages() + display.front->pages() + display.depth->pages();
            for (const SurfacePtr &surface : surfaces)
            {
                if (!surface)
                    continue;
                claim(surface->page(), surface->pages());
                surfacePages += surface->pages();
            }
            for (const TextureMemory &texture : textures)
            {
                if (!texture)
                    continue;
                claim(texture.page(), texture.pages());
                texturePages += texture.pages();
                if (texture.hasClut())
                    clutBlocks[cluts++] = texture.cbp();
            }
            // A CLUT's page is nobody's pages, and no two CLUTs have one place.
            for (uint32_t i = 0; i < cluts; ++i)
            {
                disjoint = disjoint && clutBlocks[i] % MemoryManager::CLUT_BLOCKS == 0 &&
                           owners[clutBlocks[i] / BLOCKS_PER_PAGE] == 0;
                for (uint32_t j = 0; j < i; ++j)
                    disjoint = disjoint && clutBlocks[i] != clutBlocks[j];
            }
            counted = counted && memory.texturePages() == texturePages && memory.surfacePages() == surfacePages &&
                      memory.freePages() + memory.pendingPages() + texturePages + surfacePages + memory.clutPages() ==
                          GS_PAGES;
        }
        CHECK(disjoint);
        CHECK(counted);
        for (TextureMemory &texture : textures)
            texture = TextureMemory();
        for (SurfacePtr &surface : surfaces)
            surface.reset();
        memory.collect();
        CHECK_EQ(memory.textures(), 0);
        CHECK_EQ(memory.clutPages(), 0);
        CHECK_EQ(memory.freePages(), GS_PAGES - memory.surfacePages());
        CHECK_EQ(memory.largestFreeRun(), display.depth->page());
    }
}

// [t102] The eight display configurations, and the pages each buffer comes to by hand: a page is
// 64 pixels wide, and 32 lines at 32 bits a pixel or 64 at 16, so 640 pixels are 10 pages across
// and 512 are 8, and 512 lines are 16 rows of pages or 8, and 480 lines 15 or 8 (7.5 rounded up).
struct DisplayCase
{
    DisplayConfig config;
    uint32_t height;
    uint32_t backPages;
    uint32_t frontPages;
    uint32_t depthPages;
};

constexpr DisplayCase DISPLAY_CASES[] = {
    {{VideoStandard::pal, 640, 32}, 512, 160, 80, 160},  {{VideoStandard::pal, 640, 16}, 512, 160, 80, 80},
    {{VideoStandard::ntsc, 640, 32}, 480, 150, 80, 150}, {{VideoStandard::ntsc, 640, 16}, 480, 150, 80, 80},
    {{VideoStandard::pal, 512, 32}, 512, 128, 64, 128},  {{VideoStandard::pal, 512, 16}, 512, 128, 64, 64},
    {{VideoStandard::ntsc, 512, 32}, 480, 120, 64, 120}, {{VideoStandard::ntsc, 512, 16}, 480, 120, 64, 64},
};

void testDisplaySurfaces()
{
    // The default is the ticket's: PAL, 640 wide, a 32-bit Z buffer.
    const DisplayConfig standard;
    CHECK(standard.standard == VideoStandard::pal && standard.width == 640 && standard.depthBits == 32);
    CHECK(valid(standard));
    CHECK(!valid(DisplayConfig{VideoStandard::pal, 320, 32}));
    CHECK(!valid(DisplayConfig{VideoStandard::pal, 576, 32}));
    CHECK(!valid(DisplayConfig{VideoStandard::ntsc, 640, 24}));
    CHECK(!valid(DisplayConfig{VideoStandard::ntsc, 640, 0}));

    for (const DisplayCase &c : DISPLAY_CASES)
    {
        CHECK(valid(c.config));
        MemoryManager memory;
        const DisplaySurfaces display = allocateDisplaySurfaces(memory, c.config);
        const Surface &back = *display.back;
        const Surface &front = *display.front;
        const Surface &depth = *display.depth;
        const bool depth16 = c.config.depthBits == 16;
        CHECK_EQ(extentFor(c.config).width, c.config.width);
        CHECK_EQ(extentFor(c.config).height, c.height);
        for (const Surface *surface : {&back, &front, &depth})
        {
            CHECK_EQ(surface->extent().width, c.config.width);
            CHECK_EQ(surface->extent().height, c.height);
            CHECK_EQ(surface->width64() * 64, c.config.width);
        }

        // Back, front, depth: one under another from the top of memory with nothing between, and
        // every page below them free for textures.
        const uint32_t backPage = GS_PAGES - c.backPages;
        const uint32_t frontPage = backPage - c.frontPages;
        const uint32_t depthPage = frontPage - c.depthPages;
        CHECK_EQ(back.page(), backPage);
        CHECK_EQ(back.pages(), c.backPages);
        CHECK_EQ(back.end(), GS_PAGES);
        CHECK_EQ(front.page(), frontPage);
        CHECK_EQ(front.pages(), c.frontPages);
        CHECK_EQ(depth.page(), depthPage);
        CHECK_EQ(depth.pages(), c.depthPages);
        CHECK_EQ(memory.surfaces(), 3);
        CHECK_EQ(memory.surfacePages(), c.backPages + c.frontPages + c.depthPages);
        CHECK_EQ(memory.surfaceFloor(), depthPage);
        CHECK_EQ(memory.freePages(), depthPage);
        CHECK_EQ(memory.largestFreeRun(), depthPage);

        // The formats: one Z format group (GS p.26), and the depth scale that goes with the Z.
        CHECK_EQ(back.psm(), 0x00);                   // PSMCT32
        CHECK_EQ(front.psm(), 0x0A);                  // PSMCT16S
        CHECK_EQ(depth.psm(), depth16 ? 0x3A : 0x30); // PSMZ16S, PSMZ32
        CHECK(drawsWith(back, depth));
        CHECK(drawsWith(front, depth));
        CHECK(depthMaxFor(depth.psm()) == (depth16 ? 65535.0f : 16777216.0f));

        // Each buffer holds its pixels in 8 KB pages, with less than a row of pages to spare.
        const uint32_t pixels = c.config.width * c.height;
        const uint32_t row32 = c.config.width / 64 * 8192;
        CHECK(back.pages() * 8192 >= pixels * 4 && back.pages() * 8192 < pixels * 4 + row32);
        CHECK(front.pages() * 8192 >= pixels * 2 && front.pages() * 8192 < pixels * 2 + row32);
        const uint32_t depthBytes = pixels * (depth16 ? 2 : 4);
        CHECK(depth.pages() * 8192 >= depthBytes && depth.pages() * 8192 < depthBytes + row32);

        // The first texture is at page 0 whatever the display, and its CLUT under the buffers.
        const TextureMemory texture = memory.allocateTexture(16, true);
        CHECK(static_cast<bool>(texture));
        CHECK_EQ(texture.page(), 0);
        CHECK_EQ(texture.cbp(), (depthPage - 1) * BLOCKS_PER_PAGE);
    }

    // The largest display leaves 112 pages for textures, the smallest 264.
    {
        MemoryManager memory;
        const DisplaySurfaces largest = allocateDisplaySurfaces(memory, DisplayConfig{VideoStandard::pal, 640, 32});
        CHECK_EQ(memory.freePages(), 112);
    }
    {
        MemoryManager memory;
        const DisplaySurfaces smallest = allocateDisplaySurfaces(memory, DisplayConfig{VideoStandard::ntsc, 512, 16});
        CHECK_EQ(memory.freePages(), 264);
    }
}

// [t102] The read circuit shows the front buffer, 2560 video clocks wide whatever its width.
void testDisplayRegisters()
{
    for (const DisplayCase &c : DISPLAY_CASES)
    {
        MemoryManager memory;
        const DisplaySurfaces display = allocateDisplaySurfaces(memory, c.config);
        const DisplayRegisters registers = displayRegisters(c.config, *display.front);
        const bool pal = c.config.standard == VideoStandard::pal;
        const uint32_t magh = c.config.width == 640 ? 3 : 4;
        const uint32_t frontPage = GS_PAGES - c.backPages - c.frontPages;
        CHECK_EQ(registers.dispfb, ref::dispfb(frontPage, c.config.width / 64, 0x0A, 0, 0));
        CHECK_EQ(registers.display, ref::display(pal ? 656 : 636, pal ? 72 : 34, magh, 0, 2559, pal ? 511 : 479));
        CHECK_EQ((magh + 1) * c.config.width, 2560);
    }
}

// A GS packet for the host: the qwords one of surface.cpp's writers makes.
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
    for (const DisplayCase &c : DISPLAY_CASES)
    {
        MemoryManager memory;
        const DisplaySurfaces display = allocateDisplaySurfaces(memory, c.config);
        const uint32_t width = c.config.width;
        const uint32_t height = c.height;
        const uint32_t fbw = width / 64;
        const uint32_t backPage = GS_PAGES - c.backPages;
        const uint32_t frontPage = backPage - c.frontPages;
        const uint32_t depthPage = frontPage - c.depthPages;
        const uint32_t zpsm = c.config.depthBits == 16 ? 0xA : 0x0;

        // Context 1 draws into the back buffer, and the middle of it is 2048, 2048.
        HostPacket environment;
        writeEnvironment(environment.packet, *display.back, *display.depth);
        CHECK_EQ(environment.packet.qwords(), ENVIRONMENT_QWORDS);
        CHECK(environment.wellFormed());
        CHECK_EQ(environment.value(gs::FRAME_1), ref::frame(backPage, fbw, 0x00, 0));
        CHECK_EQ(environment.value(gs::ZBUF_1), ref::zbuf(depthPage, zpsm, 0));
        CHECK_EQ(environment.value(gs::XYOFFSET_1), ref::xyoffset((2048 - width / 2) << 4, (2048 - height / 2) << 4));
        CHECK_EQ(environment.value(gs::SCISSOR_1), ref::scissor(0, width - 1, 0, height - 1));
        CHECK_EQ(environment.value(gs::TEST_1), ref::test(0, 0, 0, 0, 0, 0, 1, 2));
        CHECK_EQ(environment.value(gs::DTHE), 0); // never dithered: the back buffer is 32-bit
        CHECK_EQ(environment.count(gs::FRAME_2), 0);

        // The copy: context 2 draws into the front buffer with no Z buffer read or written (the
        // test is ALWAYS and ZMSK is set, and ZBUF names a format of the frame's group and no
        // page of the display's), and reads the back buffer as a texture the size of the power of
        // two that holds it.
        HostPacket copy;
        writeCopy(copy.packet, *display.back, *display.front);
        CHECK_EQ(copy.packet.qwords(), copyQwords(display.front->extent()));
        CHECK_EQ(copy.packet.qwords(), 18 + 4 * (width / 32));
        CHECK(copy.wellFormed());
        CHECK_EQ(copy.value(gs::FRAME_2), ref::frame(frontPage, fbw, 0x0A, 0));
        CHECK_EQ(copy.value(gs::ZBUF_2), ref::zbuf(0, 0xA, 1));
        CHECK_EQ(copy.value(gs::TEST_2), ref::test(0, 0, 0, 0, 0, 0, 1, 1));
        CHECK_EQ(copy.value(gs::XYOFFSET_2), 0);
        CHECK_EQ(copy.value(gs::SCISSOR_2), ref::scissor(0, width - 1, 0, height - 1));
        const uint32_t tw = width == 640 ? 10 : 9; // 1024 or 512 texels
        CHECK_EQ(copy.value(gs::TEX0_2), ref::tex0(backPage * 32, fbw, 0x00, tw, 9, 0, 1, 0, 0, 0, 0, 0));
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
        writeClear(clear.packet, *display.front);
        CHECK_EQ(clear.packet.qwords(), CLEAR_QWORDS);
        CHECK(clear.wellFormed());
        CHECK_EQ(clear.value(gs::FRAME_2), ref::frame(frontPage, fbw, 0x0A, 0));
        CHECK_EQ(clear.value(gs::ZBUF_2), ref::zbuf(0, 0xA, 1));
        CHECK_EQ(clear.value(gs::TEST_2), ref::test(0, 0, 0, 0, 0, 0, 1, 1));
        CHECK_EQ(clear.value(gs::PRIM), 0x206); // sprite, CTXT
        CHECK_EQ(clear.value(gs::RGBAQ) & 0xFFFFFF, 0);
        CHECK_EQ(clear.value(gs::DTHE), 0);
        CHECK_EQ(clear.count(gs::XYZ2), 2);
        CHECK_EQ(clear.value(gs::XYZ2, 0), 0);
        CHECK_EQ(clear.value(gs::XYZ2, 1), ref::xyz(width << 4, height << 4, 0));
        CHECK_EQ(clear.count(gs::FRAME_1), 0);
    }

    // Between off-screen surfaces: a copy of one 32-bit surface into another is not dithered, the
    // last strip of a width that is no multiple of 32 stops at the edge, and a PSMCT16 target
    // takes the Z format of its own group.
    MemoryManager memory;
    const SurfacePtr source = memory.allocateSurface({200, 100}, gs::PSMCT32);
    const SurfacePtr target = memory.allocateSurface({200, 100}, gs::PSMCT32);
    const SurfacePtr target16 = memory.allocateSurface({200, 100}, gs::PSMCT16);
    HostPacket copy;
    writeCopy(copy.packet, *source, *target);
    CHECK(copy.wellFormed());
    CHECK_EQ(copy.packet.qwords(), copyQwords({200, 100}));
    CHECK_EQ(copy.packet.qwords(), 18 + 4 * 7);
    CHECK_EQ(copy.value(gs::FRAME_2), ref::frame(target->page(), 4, 0x00, 0));
    CHECK_EQ(copy.value(gs::TEX0_2), ref::tex0(source->page() * 32, 4, 0x00, 8, 7, 0, 1, 0, 0, 0, 0, 0));
    CHECK_EQ(copy.count(gs::DTHE), 2);
    CHECK_EQ(copy.value(gs::DTHE, 0), 0);
    CHECK_EQ(copy.value(gs::DTHE, 1), 0);
    CHECK_EQ(copy.count(gs::XYZ2), 14);
    CHECK_EQ(copy.value(gs::XYZ2, 12), ref::xyz(192 << 4, 0, 0));
    CHECK_EQ(copy.value(gs::XYZ2, 13), ref::xyz(200 << 4, 100 << 4, 0));
    CHECK_EQ(copy.value(gs::UV, 13), ref::uv((200 << 4) + 8, (100 << 4) + 8));

    HostPacket copy16;
    writeCopy(copy16.packet, *source, *target16);
    CHECK_EQ(copy16.value(gs::FRAME_2), ref::frame(target16->page(), 4, 0x02, 0));
    CHECK_EQ(copy16.value(gs::ZBUF_2), ref::zbuf(0, 0x2, 1));
    CHECK_EQ(copy16.value(gs::DTHE, 0), 1);

    HostPacket clear16;
    writeClear(clear16.packet, *target16);
    CHECK(clear16.wellFormed());
    CHECK_EQ(clear16.value(gs::ZBUF_2), ref::zbuf(0, 0x2, 1));
    CHECK_EQ(clear16.value(gs::XYZ2, 1), ref::xyz(200 << 4, 100 << 4, 0));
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
            const Vec3 eye{5.0f * std::sin(t), -5.0f * std::cos(t), 3.0f};
            const Mat4 m = vp * lookAt(eye, Vec3{0, 0, 0}, WORLD_UP);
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
    alignas(16) uint8_t bytes[sizeof(MeshHeader) + 2 * sizeof(Qword)]{};

    explicit MeshFile(
        uint16_t attributes = Mesh::position | Mesh::normal,
        uint16_t packetVertices = 128)
    {
        MeshHeader header{};
        std::memcpy(header.magic, "VUMS", 4);
        header.version = Mesh::VERSION;
        header.chainOffset = sizeof header;
        header.chainQwords = 2;
        header.attributes = attributes;
        header.groupQwords = (uint16_t)Mesh::groupQwordsFor(attributes);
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
    const Mesh mesh(file.bytes);
    CHECK(bunny_vu1::draws(mesh));
    CHECK_EQ(mesh.packetQwords(), 224);
    CHECK_EQ(bunny_vu1::bufferQwords(mesh), 224 + 1 + 2 * 128);
    CHECK(bunny_vu1::BUFFERS >= bunny_vu1::CONSTANTS + bunny_vu1::CONSTANT_QWORDS);
    CHECK(bunny_vu1::BUFFERS + 2 * bunny_vu1::bufferQwords(mesh) <= 1024);

    // It does not draw a mesh with other attributes, or one whose packets leave no room: at 132
    // vertices the buffers end at qword 1008, at 136 they would end at 1038.
    const MeshFile positionsOnly(Mesh::position);
    const MeshFile textured(Mesh::position | Mesh::normal | Mesh::st0);
    const MeshFile largest(Mesh::position | Mesh::normal, 132);
    const MeshFile tooLarge(Mesh::position | Mesh::normal, 136);
    CHECK(!bunny_vu1::draws(Mesh(positionsOnly.bytes)));
    CHECK(!bunny_vu1::draws(Mesh(textured.bytes)));
    CHECK(bunny_vu1::draws(Mesh(largest.bytes)));
    CHECK(!bunny_vu1::draws(Mesh(tooLarge.bytes)));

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
    const Mesh mesh(file.bytes);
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
    const Mesh mesh(file.bytes);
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
        {Mesh::NO_KICK, Mesh::NO_KICK, Mesh::KICK, Mesh::KICK}, // kick words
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
                    distance * level * std::sin(azimuth), -distance * level * std::cos(azimuth),
                    distance * std::sin(elevation)};
                const Mat4 m = vp * lookAt(eye, Vec3{0, 0, 0}, WORLD_UP);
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
// screen's right edge is where x = w * (4 / 3) / f = 0.55228 w and the clip volume's side
// GS_REACH / 320 = 6.375 times that, 3.52082 w; the top edges are at y = 0.41421 w and
// 0.41421 * 2040 / 256 = 3.30078 w.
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
        group.kick[lane] = Mesh::KICK;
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
    CHECK_EQ(offsetof(Constants, fanTag), 8 * 16);
    CHECK_EQ(offsetof(Constants, polygonAddress), 9 * 16);       // x of qword 9
    CHECK_EQ(offsetof(Constants, polygonAddresses), 9 * 16 + 4); // y
    CHECK_EQ(offsetof(Constants, planes), 10 * 16);

    // VU memory for the checkerboard's packets of 96: the constants, then two buffers of 192
    // qwords of vertices and the GS packet made of them, with room above for the clipper.
    const MeshFile file(Mesh::position | Mesh::color, 96);
    const Mesh mesh(file.bytes);
    CHECK(clipping_vu1::draws(mesh));
    CHECK_EQ(mesh.groupQwords(), 8);
    CHECK_EQ(mesh.packetQwords(), 192);
    CHECK_EQ(clipping_vu1::bufferQwords(mesh), 192 + 1 + 2 * 96);
    CHECK(clipping_vu1::BUFFERS >= clipping_vu1::CONSTANTS + clipping_vu1::CONSTANT_QWORDS);
    CHECK_EQ(clipping_vu1::BUFFERS + 2 * clipping_vu1::bufferQwords(mesh), 786);

    // It does not draw a mesh with other attributes, or one whose packets leave no room: at 116
    // vertices the polygon buffers end at qword 996, at 120 they would end at 1028.
    const MeshFile withNormals(Mesh::position | Mesh::normal | Mesh::color, 64);
    const MeshFile positionsOnly(Mesh::position, 96);
    const MeshFile largest(Mesh::position | Mesh::color, 116);
    const MeshFile tooLarge(Mesh::position | Mesh::color, 120);
    CHECK(!clipping_vu1::draws(Mesh(withNormals.bytes)));
    CHECK(!clipping_vu1::draws(Mesh(positionsOnly.bytes)));
    CHECK(clipping_vu1::draws(Mesh(largest.bytes)));
    CHECK_EQ(clipping_vu1::polygonBuffer(Mesh(largest.bytes), 2), 996);
    CHECK(!clipping_vu1::draws(Mesh(tooLarge.bytes)));

    const Qword tag = clipping_vu1::gifTag(96);
    CHECK_EQ(tag.lo, ref::gifTag(96, 1, 1, 0xC, 0, 2));
    CHECK_EQ(tag.hi, 0x51);

    // Clip space is the projection's with x and y scaled so that w is GS_REACH pixels from the
    // centre, and the way to the GS scales them back: 2040 where gsViewport() has 320 and 256.
    const Mat4 projection = clipTestProjection();
    const Constants c = clipping_vu1::makeConstants(projection, Mat4::identity(), CLIP_EXTENT, DEPTH_MAX_32, mesh);
    const float scale[4] = {320.0f / 2040.0f, 256.0f / 2040.0f, 1.0f, 1.0f};
    bool clipSpaceAsDescribed = true;
    for (int column = 0; column < 4; ++column)
        for (int row = 0; row < 4; ++row)
            clipSpaceAsDescribed =
                clipSpaceAsDescribed && c.objectToClip.m[column][row] == projection.m[column][row] * scale[row];
    CHECK(clipSpaceAsDescribed);
    CHECK(c.gsScale[0] == 2040.0f && c.gsScale[1] == -2040.0f && c.gsScale[2] == -524288.0f && c.gsScale[3] == 0.0f);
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
    // The planes, inside where w + px x + py y + pz z >= 0: near, right, left, top, bottom.
    const float planes[5][4] = {{0, 0, 1, 1}, {-1, 0, 0, 1}, {1, 0, 0, 1}, {0, -1, 0, 1}, {0, 1, 0, 1}};
    CHECK(std::memcmp(c.planes, planes, sizeof planes) == 0);

    // The VIF codes of a frame that draws with it, in a frame as Conductor::beginChain() leaves
    // one: the bunny's codes with these buffers and constants, seventeen qwords, then the call.
    FrameState frame(64);
    Packet &p = frame.packet();
    frame.copyTag = p.reserveQwords(1);
    frame.environmentTag = p.reserveQwords(1);
    frame.clearTag = p.reserveQwords(1);
    frame.contentTag = p.reserveQwords(1);
    frame.contentStart = p.qwords();
    clipping_vu1::draw(frame, mesh, c);
    uint32_t words[17 * 4];
    std::memcpy(words, p.data() + 4, sizeof words);
    CHECK_EQ(words[0], 0x10000000); // FLUSHE
    CHECK_EQ(words[1], 0x03000010); // BASE 16
    CHECK_EQ(words[2], 0x02000181); // OFFSET 385
    CHECK_EQ(words[3], 0x01000101); // STCYCL CL 1, WL 1
    CHECK_EQ(words[4], 0x6C0F0000); // UNPACK V4-32 of 15 qwords to address 0
    CHECK(std::memcmp(words + 5, &c, sizeof c) == 0);
    CHECK_EQ(words[65], 0x14000000); // MSCAL 0
    CHECK(words[66] == 0 && words[67] == 0);
    CHECK_EQ(p.data()[3].lo, dma::tag(17, dma::Id::call, mem::physical(mesh.chain())));
}

void testClippingModel()
{
    using namespace clipping_model;
    const MeshFile file(Mesh::position | Mesh::color, 96);
    const Mesh mesh(file.bytes);
    const clipping_vu1::Constants c =
        clipping_vu1::makeConstants(clipTestProjection(), Mat4::identity(), CLIP_EXTENT, DEPTH_MAX_32, mesh);

    // One vertex at a time: where it lands, and its flags. Two units ahead w is 2, so the screen's
    // right edge is at x = 1.10457 and the clip volume's side at 7.04163; the top edges are at
    // y = 0.82843 and 6.60155. z in clip space is 1 there, half way to w, which makes Z a quarter
    // of its range.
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
        // Inside the clip volume but off the screen, and outside it on each of its four sides,
        // where the GS cannot hold it.
        const Group group = clipGroup({2.0f, 0, -2}, {7.5f, 0, -2}, {-7.5f, 0, -2}, {0, 7.0f, -2});
        History history;
        const Vertex offScreen = vertex(c, group, 0, history);
        CHECK(offScreen.flags == 0 && offScreen.inRange);
        CHECK(std::abs(offScreen.xyz[0] - (int32_t)((2048 + 579.41f) * 16)) <= 2);
        const Vertex beyondRight = vertex(c, group, 1, history);
        CHECK(beyondRight.flags == right && !beyondRight.inRange);
        CHECK(vertex(c, group, 2, history).flags == left);
        CHECK(vertex(c, group, 3, history).flags == above);
        const Group more = clipGroup({0, -7.0f, -2}, {0, 0, -0.5f}, {0, 0, -4}, {0, 0, 1});
        CHECK(vertex(c, more, 0, history).flags == below);
        // nearer than the near plane, beyond the far plane, and behind the eye, where w is negative
        const Vertex tooNear = vertex(c, more, 1, history);
        CHECK(tooNear.flags == near && !tooNear.inRange);
        const Vertex tooFar = vertex(c, more, 2, history);
        CHECK(tooFar.flags == far && !tooFar.inRange);
        const Vertex behind = vertex(c, more, 3, history);
        CHECK((behind.flags & near) != 0 && !behind.inRange);
        // on the planes themselves the flags are not to be relied on
        const Group onPlanes = clipGroup({7.04163f, 0, -2}, {0, 0, -1}, {0, 0, -3}, {0, 0, -2});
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
        group.kick[2] = Mesh::NO_KICK;
        strip(group, adc);
        CHECK(adc[2] && !adc[3]);
    }
    // Off the screen but inside the clip volume: both drawn, the GS's scissor does the rest.
    strip(clipGroup({5.0f, 0, -2}, {5.5f, 0, -2}, {5.0f, 0.5f, -2}, {5.5f, 0.5f, -2}), adc);
    CHECK(!adc[2] && !adc[3]);
    // Wholly right of the clip volume: neither. The same to the left, above and below.
    strip(clipGroup({7.5f, 0, -2}, {8.0f, 0, -2}, {7.5f, 0.5f, -2}, {8.0f, 0.5f, -2}), adc);
    CHECK(adc[2] && adc[3]);
    strip(clipGroup({-7.5f, 0, -2}, {-8.0f, 0, -2}, {-7.5f, 0.5f, -2}, {-8.0f, 0.5f, -2}), adc);
    CHECK(adc[2] && adc[3]);
    strip(clipGroup({0, 7.0f, -2}, {0.5f, 7.0f, -2}, {0, 7.5f, -2}, {0.5f, 7.5f, -2}), adc);
    CHECK(adc[2] && adc[3]);
    strip(clipGroup({0, -7.0f, -2}, {0.5f, -7.0f, -2}, {0, -7.5f, -2}, {0.5f, -7.5f, -2}), adc);
    CHECK(adc[2] && adc[3]);
    // Across the right side, or every vertex outside but not all on one side: not drawn whole,
    // and left to the clipper (testClippingFan).
    strip(clipGroup({6.5f, 0, -2}, {7.5f, 0, -2}, {7.5f, 0.5f, -2}, {8.0f, 0.5f, -2}), adc);
    CHECK(adc[2] && adc[3]);
    strip(clipGroup({-7.5f, 0, -2}, {0, 7.0f, -2}, {7.5f, 0, -2}, {7.5f, 7.0f, -2}), adc);
    CHECK(adc[2] && adc[3]);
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

// The clipper's fans, on triangles cut by hand. With clipTestProjection() the near plane is one
// unit ahead, so a vertex cut there has z = -1 in eye space, w = 1, and Z the whole of its range.
void testClippingFan()
{
    using namespace clipping_model;
    const MeshFile file(Mesh::position | Mesh::color, 96);
    const Mesh mesh(file.bytes);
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
    const auto same = [](const Fan &f, uint32_t i, const Vertex &v) {
        return i < f.count && f.xyz[i][0] == v.xyz[0] && f.xyz[i][1] == v.xyz[1] && f.xyz[i][2] == v.xyz[2];
    };
    const int32_t nearZ = 16777216;
    Vertex v[4];

    // The fan and polygon buffers: above both VIF buffers, and inside VU1's memory.
    CHECK_EQ(clipping_vu1::fanBuffer(mesh, 0), clipping_vu1::BUFFERS + 2 * clipping_vu1::bufferQwords(mesh));
    CHECK_EQ(clipping_vu1::fanBuffer(mesh, 1), clipping_vu1::fanBuffer(mesh, 0) + 17);
    CHECK_EQ(clipping_vu1::polygonBuffer(mesh, 0), clipping_vu1::fanBuffer(mesh, 2));
    CHECK_EQ(clipping_vu1::polygonBuffer(mesh, 1), clipping_vu1::polygonBuffer(mesh, 0) + 8);
    CHECK(clipping_vu1::polygonBuffer(mesh, 2) <= clipping_vu1::VU_MEMORY_QWORDS);
    CHECK_EQ(c.fanAddress, clipping_vu1::fanBuffer(mesh, 0));
    CHECK_EQ(c.fanAddresses - c.fanAddress, clipping_vu1::fanBuffer(mesh, 1));
    CHECK_EQ(c.polygonAddress, clipping_vu1::polygonBuffer(mesh, 0));
    CHECK_EQ(c.polygonAddresses - c.polygonAddress, clipping_vu1::polygonBuffer(mesh, 1));
    CHECK_EQ((uint32_t)c.fanTag.lo, 0x8000u); // the microprogram writes this word, NLOOP and EOP
    CHECK_EQ((uint32_t)(clipping_vu1::fanTag(8).lo & 0xFFFF), 0x8008u);
    CHECK_EQ((uint32_t)((clipping_vu1::fanTag(8).lo >> 47) & 0x7), 5u); // PRIM: a triangle fan

    // One vertex cut off at the near plane, the last, half a unit behind the eye: every plane is
    // tried. The fan starts where the last edge comes in, at 0 right, then the two kept, then
    // where the second edge goes out, two fifths of the way: 0.3 right at one unit ahead, where
    // 0.552285 is the screen's edge, 320 pixels.
    vertices(clipGroup({0, 0, -2.5f}, {0.5f, 0, -2}, {0, 0, 0.5f}, {0, 0, -2}), v);
    CHECK(cuts(v[0], v[1], v[2]));
    {
        const Fan f = fan(c, v[0], v[1], v[2]);
        CHECK(f.count == 4 && f.certain && f.planes == 31);
        CHECK(at(f, 0, 0, nearZ) && same(f, 1, v[0]) && same(f, 2, v[1]));
        CHECK(at(f, 3, 0.3f / 0.552285f * 320.0f, nearZ));
        CHECK(f.rgba[0] == v[2].rgba[0] && f.rgba[1] == v[2].rgba[1] && f.rgba[3] == v[2].rgba[3]);
    }

    // Two cut off, the middle vertex kept: three, half way from it, at 0 and 0.25 right.
    vertices(clipGroup({0, 0, 0.5f}, {0, 0, -2.5f}, {0.5f, 0, 0.5f}, {0, 0, -2}), v);
    CHECK(cuts(v[0], v[1], v[2]));
    {
        const Fan f = fan(c, v[0], v[1], v[2]);
        CHECK(f.count == 3 && f.certain);
        CHECK(at(f, 0, 0, nearZ) && same(f, 1, v[1]) && at(f, 2, 0.25f / 0.552285f * 320.0f, nearZ));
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

    // A vertex on the near plane: which side it is on is not to be relied on.
    vertices(clipGroup({0, 0, -1}, {0.5f, 0, -2}, {0, 0, 0.5f}, {0, 0, -2}), v);
    CHECK(!fan(c, v[0], v[1], v[2]).certain);

    // Across the right side alone, two units ahead where it is at x = 7.04163: the side is the
    // only plane, and the fan has the two kept vertices and two on the side, 2040 pixels right.
    vertices(clipGroup({6, 0, -2}, {8, 0, -2}, {6, 0.5f, -2}, {0, 0, -2}), v);
    CHECK(cuts(v[0], v[1], v[2]));
    {
        const Fan f = fan(c, v[0], v[1], v[2]);
        CHECK(f.count == 4 && f.certain && f.planes == 2);
        CHECK(same(f, 0, v[0]) && same(f, 3, v[2]));
        CHECK(std::abs(f.xyz[1][0] - (2048 + 2040) * 16) <= 2 && std::abs(f.xyz[1][1] - 2048 * 16) <= 1);
        CHECK(std::abs(f.xyz[2][0] - (2048 + 2040) * 16) <= 2 && f.xyz[2][1] < 2048 * 16); // up a little
    }

    // Across the right side and the top: five vertices, none beyond either.
    vertices(clipGroup({6, 6, -2}, {8, 6, -2}, {6, 7, -2}, {0, 0, -2}), v);
    CHECK(cuts(v[0], v[1], v[2]));
    {
        const Fan f = fan(c, v[0], v[1], v[2]);
        CHECK(f.count == 5 && f.certain && f.planes == (2 | 8));
        bool inside = true;
        for (uint32_t i = 0; i < f.count; ++i)
            inside = inside && f.xyz[i][0] <= (2048 + 2040) * 16 + 2 && f.xyz[i][1] >= (2048 - 2040) * 16 - 2;
        CHECK(inside);
    }

    // Through the near plane, and what is in front of it wholly right of the side: nothing.
    vertices(clipGroup({20, 0, -2}, {20, 0.5f, -2}, {0, 0, 0.5f}, {0, 0, -2}), v);
    CHECK(cuts(v[0], v[1], v[2]));
    CHECK(fan(c, v[0], v[1], v[2]).count == 0);

    // What is not cut: a triangle wholly inside; one the mesh does not draw; one with a vertex
    // beyond the far plane as well; one wholly nearer than the near plane; one wholly off a side.
    vertices(clipGroup({0, 0, -2}, {0.5f, 0, -2}, {0, 0.5f, -2}, {0, 0, 0}), v);
    CHECK(!cuts(v[0], v[1], v[2]) && cuts(v[1], v[2], v[3]));
    {
        Group group = clipGroup({0, 0, -2.5f}, {0.5f, 0, -2}, {0, 0, 0}, {0, 0, -2});
        group.kick[2] = Mesh::NO_KICK;
        vertices(group, v);
        CHECK(!cuts(v[0], v[1], v[2]) && cuts(v[1], v[2], v[3]));
    }
    vertices(clipGroup({0, 0, -4}, {0.5f, 0, -2}, {0, 0, 0}, {0, 0, -2}), v);
    CHECK(!cuts(v[0], v[1], v[2]));
    vertices(clipGroup({0, 0, -0.5f}, {0.5f, 0, -0.5f}, {0, 0, 0}, {0, 0, -2}), v);
    CHECK(!cuts(v[0], v[1], v[2]));
    vertices(clipGroup({15, 0, -2}, {16, 0, -2}, {15, 0, -0.5f}, {0, 0, -2}), v);
    CHECK(!cuts(v[0], v[1], v[2]));
}

// Triangles of every size all round the eye: whatever is drawn, whole or cut, stays in the GS's
// range, with the near plane as close as 0.25 and 0.05 ([t109]).
void testClippingReach()
{
    using namespace clipping_model;
    const MeshFile file(Mesh::position | Mesh::color, 96);
    const Mesh mesh(file.bytes);
    uint32_t seed = 12345;
    const auto random = [&seed](float low, float high) {
        seed = seed * 1664525u + 1013904223u;
        return low + (high - low) * (float)(seed >> 8) / 16777216.0f;
    };
    for (const float near : {0.25f, 0.05f})
    {
        const clipping_vu1::Constants c = clipping_vu1::makeConstants(
            clipTestProjection(near, 160.0f), Mat4::identity(), CLIP_EXTENT, DEPTH_MAX_32, mesh);
        int drawn = 0, nearCuts = 0, sideCuts = 0, empty = 0, beyond = 0;
        for (int i = 0; i < 100000; ++i)
        {
            const float size = random(0.1f, 40.0f);
            Vec3 p[3];
            p[0] = {random(-8, 8), random(-8, 8), random(-8, 2)};
            for (int n = 1; n < 3; ++n)
                p[n] = p[0] + Vec3{random(-1, 1), random(-1, 1), random(-1, 1)} * size;
            const Group group = clipGroup(p[0], p[1], p[2], p[2]);
            History history;
            Vertex out[3];
            for (int lane = 0; lane < 3; ++lane)
                out[lane] = vertex(c, group, lane, history);
            if (!out[2].adc)
            {
                ++drawn;
                beyond += !(out[0].inRange && out[1].inRange && out[2].inRange);
                continue;
            }
            if (!cuts(out[0], out[1], out[2]))
                continue;
            const Fan f = fan(c, out[0], out[1], out[2]);
            if (!f.certain)
                continue;
            empty += f.count == 0;
            nearCuts += f.count != 0 && (f.planes & 1) != 0;
            sideCuts += f.count != 0 && (f.planes & 1) == 0;
            for (uint32_t j = 0; j < f.count; ++j)
                beyond += std::abs(f.xyz[j][0] - 2048 * 16) > 2047 * 16 ||
                          std::abs(f.xyz[j][1] - 2048 * 16) > 2047 * 16 || f.xyz[j][2] < 0;
        }
        CHECK(drawn > 1000);
        CHECK(nearCuts > 1000);
        CHECK(sideCuts > 1000);
        CHECK(empty > 0);
        CHECK_EQ(beyond, 0);
    }
}

// ---- s05_chessboard ----

// testLighting()'s light and material for s05's microprogram.
chessboard_vu1::Lighting chessLighting(
    const Vec3 &toLight,
    const Vec3 &toViewer)
{
    const bunny_vu1::Lighting from = testLighting(toLight, toViewer);
    chessboard_vu1::Lighting lighting{};
    lighting.toLight = from.toLight;
    lighting.toViewer = from.toViewer;
    for (int i = 0; i < 3; ++i)
    {
        lighting.ambient[i] = from.ambient[i];
        lighting.diffuse[i] = from.diffuse[i];
        lighting.specular[i] = from.specular[i];
    }
    return lighting;
}

// A group of four vertices that all draw, their normals straight up.
chessboard_model::Group chessGroup(
    const Vec3 &v0,
    const Vec3 &v1,
    const Vec3 &v2,
    const Vec3 &v3)
{
    chessboard_model::Group group{};
    const Vec3 v[4] = {v0, v1, v2, v3};
    for (int lane = 0; lane < 4; ++lane)
    {
        group.x[lane] = v[lane].x;
        group.y[lane] = v[lane].y;
        group.z[lane] = v[lane].z;
        group.kick[lane] = Mesh::KICK;
        group.ny[lane] = 1.0f;
    }
    return group;
}

// What s05_chessboard_vu1.h tells its microprogram: s05_chessboard_vu1.vcl reads the constants by
// qword number, 0 to 13, and is started wherever it was loaded.
void testChessboardConstants()
{
    using chessboard_vu1::Constants;
    CHECK_EQ(offsetof(Constants, objectToClip), 0 * 16);
    CHECK_EQ(offsetof(Constants, gsScale), 4 * 16);
    CHECK_EQ(offsetof(Constants, gsOffset), 5 * 16);
    CHECK_EQ(offsetof(Constants, toLight), 6 * 16);
    CHECK_EQ(offsetof(Constants, toViewer2), 7 * 16);
    CHECK_EQ(offsetof(Constants, lightDotViewer), 8 * 16);
    CHECK_EQ(offsetof(Constants, ambient), 9 * 16);
    CHECK_EQ(offsetof(Constants, diffuse), 10 * 16);
    CHECK_EQ(offsetof(Constants, specular), 11 * 16);
    CHECK_EQ(offsetof(Constants, gifTag), 12 * 16);
    CHECK_EQ(offsetof(Constants, outputOffset), 13 * 16);    // x of qword 13
    CHECK_EQ(offsetof(Constants, endOfPacket), 13 * 16 + 4); // y

    // VU memory as s04 has it, with two more qwords of constants under the same buffers.
    const MeshFile file;
    const Mesh mesh(file.bytes);
    CHECK(chessboard_vu1::draws(mesh));
    CHECK_EQ(chessboard_vu1::bufferQwords(mesh), 224 + 1 + 2 * 128);
    CHECK(chessboard_vu1::BUFFERS >= chessboard_vu1::CONSTANTS + chessboard_vu1::CONSTANT_QWORDS);
    CHECK_EQ(chessboard_vu1::BUFFERS + 2 * chessboard_vu1::bufferQwords(mesh), 978);

    // It does not draw the board, which has colours and no normals, or a mesh whose packets leave
    // no room: at 132 vertices the buffers end at qword 1008, at 136 they would end at 1038.
    const MeshFile coloured(Mesh::position | Mesh::color, 96);
    const MeshFile largest(Mesh::position | Mesh::normal, 132);
    const MeshFile tooLarge(Mesh::position | Mesh::normal, 136);
    CHECK(!chessboard_vu1::draws(Mesh(coloured.bytes)));
    CHECK(chessboard_vu1::draws(Mesh(largest.bytes)));
    CHECK(!chessboard_vu1::draws(Mesh(tooLarge.bytes)));

    const Qword tag = chessboard_vu1::gifTag(128);
    CHECK_EQ(tag.lo, ref::gifTag(128, 1, 1, 0xC, 0, 2));
    CHECK_EQ(tag.hi, 0x51);

    // Clip space is the projection's with x and y scaled down, so that its sides are REACH pixels
    // from the screen's centre and not half the screen, and the way to the GS scales them back.
    const Mat4 projection = clipTestProjection();
    const Vec3 toLight{0.0f, 1.0f, 0.0f};
    const Vec3 toViewer{0.6f, 0.8f, 0.0f};
    const Constants c = chessboard_vu1::makeConstants(
        projection, Mat4::identity(), CLIP_EXTENT, DEPTH_MAX_32, chessLighting(toLight, toViewer), mesh);
    bool clipSpaceAsDescribed = true;
    for (int column = 0; column < 4; ++column)
        for (int row = 0; row < 4; ++row)
        {
            const float scale = row == 0 ? 320.0f / 2040.0f : row == 1 ? 256.0f / 2040.0f : 1.0f;
            const float want = projection.m[column][row] * scale;
            clipSpaceAsDescribed =
                clipSpaceAsDescribed && std::fabs(c.objectToClip.m[column][row] - want) <= 1e-6f * std::fabs(want);
        }
    CHECK(clipSpaceAsDescribed);
    CHECK(c.gsScale[0] == 2040.0f && c.gsScale[1] == -2040.0f && c.gsScale[2] == -524288.0f && c.gsScale[3] == 0.0f);
    CHECK(c.gsOffset[0] == 2048.0f && c.gsOffset[1] == 2048.0f && c.gsOffset[2] == 524288.0f && c.gsOffset[3] == 0.0f);

    // The light and the material, as s04's.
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
    CHECK_EQ(c.gifTag.lo, chessboard_vu1::gifTag(0).lo);
    CHECK_EQ(c.gifTag.hi, chessboard_vu1::gifTag(0).hi);
    bool tagsAsBuilt = true;
    for (uint32_t vertices = 1; vertices <= 132; ++vertices)
    {
        const Qword want = chessboard_vu1::gifTag(vertices);
        tagsAsBuilt = tagsAsBuilt && (uint32_t)want.lo == (vertices | c.endOfPacket) &&
                      want.lo >> 32 == c.gifTag.lo >> 32 && want.hi == c.gifTag.hi;
    }
    CHECK(tagsAsBuilt);

    // The VIF codes of a frame that draws with it, in a frame as Conductor::beginChain() leaves
    // one: the bunny's codes with these constants, and an MSCAL to where the microprogram was
    // loaded, here behind another of 318 instructions. Sixteen qwords, then the call.
    FrameState frame(64);
    Packet &p = frame.packet();
    frame.copyTag = p.reserveQwords(1);
    frame.environmentTag = p.reserveQwords(1);
    frame.clearTag = p.reserveQwords(1);
    frame.contentTag = p.reserveQwords(1);
    frame.contentStart = p.qwords();
    chessboard_vu1::draw(frame, mesh, c, 318);
    uint32_t words[16 * 4];
    std::memcpy(words, p.data() + 4, sizeof words);
    CHECK_EQ(words[0], 0x10000000); // FLUSHE
    CHECK_EQ(words[1], 0x03000010); // BASE 16
    CHECK_EQ(words[2], 0x020001E1); // OFFSET 481
    CHECK_EQ(words[3], 0x01000101); // STCYCL CL 1, WL 1
    CHECK_EQ(words[4], 0x6C0E0000); // UNPACK V4-32 of 14 qwords to address 0
    CHECK(std::memcmp(words + 5, &c, sizeof c) == 0);
    CHECK_EQ(words[61], 0x1400013E); // MSCAL 318
    CHECK(words[62] == 0 && words[63] == 0);
    CHECK_EQ(p.data()[3].lo, dma::tag(16, dma::Id::call, mem::physical(mesh.chain())));
}

// The model of the microprogram, chessboard_model.h, against cases worked out by hand. The EE test
// compares what VU1 writes with this model, so what is checked here is that the model says what
// the comment at the top of s05_chessboard_vu1.vcl says.
void testChessboardModel()
{
    using namespace chessboard_model;
    const MeshFile file;
    const Mesh mesh(file.bytes);
    const Vec3 up{0.0f, 1.0f, 0.0f};
    const Vec3 aslant{0.6f, 0.8f, 0.0f};
    const chessboard_vu1::Constants c = chessboard_vu1::makeConstants(
        clipTestProjection(), Mat4::identity(), CLIP_EXTENT, DEPTH_MAX_32, chessLighting(up, aslant), mesh);

    // The lighting is s04's: the same numbers as its model gives for the same light, viewer and
    // normal, and the case worked out for it: r.v = 2 * 1 * 0.8 - 0.8, and 0.8^16 = 0.0281475.
    const bunny_vu1::Constants bunny = bunny_vu1::makeConstants(Mat4::identity(), testLighting(up, aslant), mesh);
    const float normals[5][3] = {{0, 1, 0}, {1, 0, 0}, {0, -1, 0}, {0.6f, 0.8f, 0}, {0.48f, 0.6f, 0.64f}};
    bool lightAsTheBunnys = true;
    for (const float *n : normals)
    {
        const Light mine = light(c, n[0], n[1], n[2]);
        const bunny_model::Light theirs = bunny_model::light(bunny, n[0], n[1], n[2]);
        lightAsTheBunnys = lightAsTheBunnys && mine.lit == theirs.lit && mine.shine == theirs.shine;
    }
    CHECK(lightAsTheBunnys);
    const Light glancing = light(c, 0.0f, 1.0f, 0.0f);
    CHECK(glancing.lit == 1.0f && std::fabs(glancing.shine - 0.0281475f) < 1e-6f);

    // One vertex at a time: where it lands, and its flags. The eye is at the origin looking along
    // -z with the near plane at 1 and the far plane at 3. Two units ahead w is 2, so the screen's
    // right edge is at x = 1.10457 and its top edge at y = 0.82843, as for s02; the sides of the
    // clip volume are 2040 pixels out, at x = 1.10457 * 2040 / 320 = 7.0416 and
    // y = 0.82843 * 2040 / 256 = 6.6015. z in clip space is 1 there, which makes Z a quarter of its
    // range.
    {
        const Group group = chessGroup({0, 0, -2}, {0.5f, 0, -2}, {1.10457f, 0, -2}, {0, 0.82843f, -2});
        History history;
        const Vertex centre = vertex(c, group, 0, history);
        CHECK(centre.flags == 0 && centre.flagsCertain && centre.inside);
        CHECK(centre.xyz[0] == 2048 * 16 && centre.xyz[1] == 2048 * 16 && centre.xyz[2] == 4194304);
        // ambient + diffuse + 0.0281475 of the specular, cut off below the point
        CHECK(centre.rgba[0] == 112 && centre.rgba[1] == 71 && centre.rgba[2] == 56 && centre.rgba[3] == 128);
        const Vertex aside = vertex(c, group, 1, history);
        CHECK(aside.flags == 0 && std::abs(aside.xyz[0] - (int32_t)((2048 + 144.853f) * 16)) <= 1);
        CHECK(aside.xyz[1] == 2048 * 16);
        const Vertex rightEdge = vertex(c, group, 2, history);
        CHECK(rightEdge.flags == 0 && std::abs(rightEdge.xyz[0] - (2048 + 320) * 16) <= 2);
        const Vertex topEdge = vertex(c, group, 3, history);
        CHECK(topEdge.flags == 0 && std::abs(topEdge.xyz[1] - (2048 - 256) * 16) <= 2);
    }
    {
        // Far off the screen and still inside the volume: within the GS's 0 to 4095.9375. Then
        // outside each of its four sides.
        const Group inside = chessGroup({7.0f, 0, -2}, {-7.0f, 0, -2}, {0, 6.5f, -2}, {0, -6.5f, -2});
        History history;
        const Vertex farRight = vertex(c, inside, 0, history);
        CHECK(farRight.flags == 0 && farRight.inside);
        CHECK(std::abs(farRight.xyz[0] - (int32_t)((2048 + 2027.94f) * 16)) <= 2);
        const Vertex farLeft = vertex(c, inside, 1, history);
        CHECK(farLeft.flags == 0 && std::abs(farLeft.xyz[0] - (int32_t)((2048 - 2027.94f) * 16)) <= 2);
        const Vertex farUp = vertex(c, inside, 2, history);
        CHECK(farUp.flags == 0 && std::abs(farUp.xyz[1] - (int32_t)((2048 - 2008.62f) * 16)) <= 2);
        const Vertex farDown = vertex(c, inside, 3, history);
        CHECK(farDown.flags == 0 && std::abs(farDown.xyz[1] - (int32_t)((2048 + 2008.62f) * 16)) <= 2);
        const Group outside = chessGroup({7.1f, 0, -2}, {-7.1f, 0, -2}, {0, 6.7f, -2}, {0, -6.7f, -2});
        const Vertex beyondRight = vertex(c, outside, 0, history);
        CHECK(beyondRight.flags == right && !beyondRight.inside);
        CHECK(vertex(c, outside, 1, history).flags == left);
        CHECK(vertex(c, outside, 2, history).flags == above);
        CHECK(vertex(c, outside, 3, history).flags == below);
        // nearer than the near plane, beyond the far plane, and behind the eye, where w is negative
        const Group more = chessGroup({0, 0, -0.5f}, {0, 0, -4}, {0, 0, 1}, {0, 0, -2});
        const Vertex tooNear = vertex(c, more, 0, history);
        CHECK(tooNear.flags == near && !tooNear.inside);
        const Vertex tooFar = vertex(c, more, 1, history);
        CHECK(tooFar.flags == far && !tooFar.inside);
        const Vertex behind = vertex(c, more, 2, history);
        CHECK((behind.flags & near) != 0 && !behind.inside);
        // on the planes themselves the flags are not to be relied on, nor is the verdict on a
        // triangle with such a vertex
        const Group onPlanes = chessGroup({0, 0, -1}, {0, 0, -3}, {0, 0, -2}, {0, 0, -2});
        CHECK(!vertex(c, onPlanes, 0, history).flagsCertain);
        CHECK(!vertex(c, onPlanes, 1, history).flagsCertain);
        const Vertex clear = vertex(c, onPlanes, 2, history);
        CHECK(clear.flagsCertain && clear.inside && !clear.adcCertain);
    }

    // Triangles: the ADC word of a vertex is about it and the two before it. Each case is a strip
    // of four, so two triangles, and starts with no history. The word is 0x7FFF for a triangle
    // that is drawn and 0x8000 for one that is left out, with the mesh's own 0x8000 ORed in.
    const auto strip = [&c](const Group &group, uint32_t word[4]) {
        History history;
        for (int lane = 0; lane < 4; ++lane)
        {
            const Vertex v = vertex(c, group, lane, history);
            word[lane] = v.adcWord;
            CHECK(v.adc == ((v.adcWord & 0x8000) != 0) && v.adcCertain);
        }
    };
    uint32_t word[4];
    // All inside: both drawn. (The first two vertices of a real strip have kick words that stop
    // them; here they are judged with no vertices before them, which are inside everything.)
    strip(chessGroup({0, 0, -2}, {0.5f, 0, -2}, {0, 0.5f, -2}, {0.5f, 0.5f, -2}), word);
    CHECK(word[2] == 0x7FFF && word[3] == 0x7FFF);
    // The kick word alone stops a vertex, drawn or not: the word has no bits above the sixteen.
    {
        Group group = chessGroup({0, 0, -2}, {0.5f, 0, -2}, {0, 0.5f, -2}, {7.1f, 0.5f, -2});
        group.kick[0] = group.kick[1] = group.kick[2] = Mesh::NO_KICK;
        strip(group, word);
        CHECK(word[0] == 0xFFFF && word[1] == 0xFFFF && word[2] == 0xFFFF && word[3] == 0x8000);
        group.kick[3] = Mesh::NO_KICK;
        strip(group, word);
        CHECK(word[3] == 0x8000);
    }
    // One vertex outside a side spoils every triangle it is part of, though the rest of the
    // triangle is on the screen: nothing is cut. Here the last vertex, so the second triangle.
    strip(chessGroup({0, 0, -2}, {0.5f, 0, -2}, {0, 0.5f, -2}, {7.1f, 0.5f, -2}), word);
    CHECK(word[2] == 0x7FFF && word[3] == 0x8000);
    strip(chessGroup({0, 0, -2}, {0.5f, 0, -2}, {0, 0.5f, -2}, {0.5f, -6.7f, -2}), word);
    CHECK(word[2] == 0x7FFF && word[3] == 0x8000);
    // One nearer than the near plane, in both triangles; one beyond the far plane, in the second.
    strip(chessGroup({0, 0, -2}, {0.5f, 0, -2}, {0, 0, -0.5f}, {0.5f, 0.5f, -2}), word);
    CHECK(word[2] == 0x8000 && word[3] == 0x8000);
    strip(chessGroup({0, 0, -2}, {0.5f, 0, -2}, {0, 0.5f, -2}, {0, 0, -4}), word);
    CHECK(word[2] == 0x7FFF && word[3] == 0x8000);
    // A longer strip: the flags of a vertex are forgotten three vertices on.
    {
        const Group first = chessGroup({0, 0, -0.5f}, {0, 0, -2}, {0.5f, 0, -2}, {0, 0.5f, -2});
        const Group second = chessGroup({0.5f, 0.5f, -2}, {0, 0, -2}, {0, 0, -2}, {0, 0, -2});
        History history;
        bool drawn[5];
        for (int lane = 0; lane < 4; ++lane)
            drawn[lane] = !vertex(c, first, lane, history).adc;
        drawn[4] = !vertex(c, second, 0, history).adc;
        CHECK(!drawn[0] && !drawn[1] && !drawn[2] && drawn[3] && drawn[4]);
    }

    // The clip volume's promise: a vertex inside it is within what the GS takes, 0 to 4095.9375 in
    // X and Y and 0 to the Z buffer's most in Z, wherever it is. Points all over the view and well
    // outside it, with the sample's near and far planes and both screen heights.
    const Extent extents[2] = {{640, 448}, {640, 512}};
    uint32_t inside = 0, outside = 0, beyond = 0;
    for (const Extent &extent : extents)
    {
        const chessboard_vu1::Constants sample = chessboard_vu1::makeConstants(
            clipTestProjection(1.25f, 160.0f), Mat4::identity(), extent, DEPTH_MAX_32, chessLighting(up, up), mesh);
        for (float depth = 0.3f; depth < 200.0f; depth *= 1.37f)
            for (float across = -9.0f; across <= 9.0f; across += 0.47f)
                for (float upwards = -9.0f; upwards <= 9.0f; upwards += 0.53f)
                {
                    const Vec3 point{across * depth, upwards * depth, -depth};
                    History history;
                    const Vertex v = vertex(sample, chessGroup(point, point, point, point), 0, history);
                    if (!v.inside)
                    {
                        ++outside;
                        continue;
                    }
                    ++inside;
                    beyond += v.xyz[0] < 0 || v.xyz[0] > 0xFFFF || v.xyz[1] < 0 || v.xyz[1] > 0xFFFF || v.xyz[2] < 0 ||
                              (float)v.xyz[2] > DEPTH_MAX_32;
                }
    }
    CHECK(inside > 5000 && outside > 5000);
    CHECK_EQ(beyond, 0);
}

// A camera for the water checks: where it stands and the two angles it looks along, with s12's
// lens, on a 640 by 512 screen.
View waterView(
    const Vec3 &position,
    float yaw,
    float pitch)
{
    FreeCameraController controller;
    controller.position = position;
    controller.yaw = yaw;
    controller.pitch = pitch;
    Camera camera;
    camera.transform = controller.transform();
    camera.nearPlane = 0.25f;
    camera.farPlane = 160.0f;
    return makeView(camera, CLIP_EXTENT, DEPTH_MAX_32);
}

// s12_water's side of its microprogram: VU memory, the constants, a strip's codes, a chunk's chain
// and the start of a frame (s12_water_vu1.h).
void testWaterConstants()
{
    using water_vu1::Constants;
    CHECK_EQ(offsetof(Constants, ones), 0 * 16);
    CHECK_EQ(offsetof(Constants, sine), 1 * 16);
    CHECK_EQ(offsetof(Constants, cosine), 2 * 16);
    CHECK_EQ(offsetof(Constants, numbers), 3 * 16);
    CHECK_EQ(offsetof(Constants, waveKx), 4 * 16);
    CHECK_EQ(offsetof(Constants, waveKy), 5 * 16);
    CHECK_EQ(offsetof(Constants, wavePhase), 6 * 16);
    CHECK_EQ(offsetof(Constants, wavePx), 7 * 16);
    CHECK_EQ(offsetof(Constants, wavePy), 8 * 16);
    CHECK_EQ(offsetof(Constants, wavePz), 9 * 16);
    CHECK_EQ(offsetof(Constants, waveNx), 10 * 16);
    CHECK_EQ(offsetof(Constants, waveNy), 11 * 16);
    CHECK_EQ(offsetof(Constants, waveNz), 12 * 16);
    CHECK_EQ(offsetof(Constants, fromEye), 13 * 16);
    CHECK_EQ(offsetof(Constants, toClip), 14 * 16);
    CHECK_EQ(offsetof(Constants, gsScale), 18 * 16);
    CHECK_EQ(offsetof(Constants, gsOffset), 19 * 16);
    CHECK_EQ(offsetof(Constants, texX), 20 * 16);
    CHECK_EQ(offsetof(Constants, texY), 21 * 16);
    CHECK_EQ(offsetof(Constants, texZ), 22 * 16);
    CHECK_EQ(offsetof(Constants, fresnel), 23 * 16);
    CHECK_EQ(offsetof(Constants, tint), 24 * 16);
    CHECK_EQ(offsetof(Constants, gifTag), 25 * 16);
    CHECK_EQ(offsetof(Constants, endOfPacket), 26 * 16);

    // The grid and VU memory: a strip of 32 cells is 66 vertices, worked out as 17 groups, and its
    // buffer is the two qwords sent, the GIFtag and three qwords a vertex. Two of them fit.
    CHECK(water_vu1::CELL == 0.5f && water_vu1::CHUNK_SIZE == 16.0f);
    CHECK_EQ(water_vu1::CHUNK_COUNT, 16);
    CHECK_EQ(water_vu1::stripVertices(32), 66);
    CHECK_EQ(water_vu1::stripGroups(32), 17);
    CHECK_EQ(water_vu1::BUFFER_QWORDS, 2 + 1 + 3 * 68);
    CHECK(water_vu1::BUFFERS >= water_vu1::CONSTANTS + water_vu1::CONSTANT_QWORDS);
    CHECK_EQ(water_vu1::BUFFERS + 2 * water_vu1::BUFFER_QWORDS, 446);
    CHECK_EQ(water_vu1::CHUNK_CHAIN_QWORDS, 97);

    // The GIFtag: a textured, Gouraud triangle strip with STQ, and ST, RGBAQ, XYZ2 a vertex.
    const Qword tag = water_vu1::gifTag(66);
    CHECK_EQ(tag.lo, ref::gifTag(66, 1, 1, 0x1C, 0, 3));
    CHECK_EQ(tag.hi, 0x512);

    const water_vu1::Water water;
    const Vec3 eye{3.0f, -20.0f, 4.0f};
    const View view = waterView(eye, 0.4f, -0.3f);
    const Constants c = water_vu1::makeConstants(view, 0.0, water);
    for (int i = 0; i < 4; ++i)
    {
        CHECK(c.ones[i] == 1.0f && c.sine[i] == water_vu1::SINE[i] && c.cosine[i] == water_vu1::COSINE[i]);
        CHECK(c.tint[i] == 128.0f);
    }
    CHECK(c.numbers[0] == 1.0f && c.numbers[1] == 0.5f && c.numbers[2] == 532676608.0f);
    CHECK(std::fabs(c.numbers[3] - 1.0f / 2025.0f) < 1e-9f);
    CHECK(water_vu1::makeConstants(view, 0.0, water_vu1::Water{.calmAt = 0.0f}).numbers[3] == 0.0f);

    // The waves. The first: 14 long and 0.25 high, heading 0.3 radians from +x.
    // - k = 2 pi / 14 = 0.448799, and q = steepness / (k A 4) = 0.6 / 0.448799 = 1.336901
    // - turns a unit: cos(0.3) / 14 = 0.068238 and sin(0.3) / 14 = 0.021109
    // - x and y move by q A = 0.334225 along the heading, z by A
    // - the normal tilts by k A = 0.112200 along the heading, and its z by q k A = 0.15
    const auto near = [](float got, double want, double tolerance = 2e-6) {
        return std::fabs((double)got - want) <= tolerance;
    };
    CHECK(near(c.waveKx[0], 0.068238) && near(c.waveKy[0], 0.021109));
    CHECK(near(c.wavePx[0], 0.319297) && near(c.wavePy[0], 0.098770) && c.wavePz[0] == 0.25f);
    CHECK(near(c.waveNx[0], 0.107189) && near(c.waveNy[0], 0.033157) && near(c.waveNz[0], 0.15));
    // Its phase: no turns yet, the half turn, and the whole number that keeps the sum positive
    // out to the grid's corners, which are 32 (0.068238 + 0.021109) = 2.86 turns away.
    CHECK(c.wavePhase[0] == 4.5f);
    // The second starts 0.31 of a turn on: 0.5 + 0.31 - 1, and 32 (0.078204 + 0.078931) = 5.03
    // turns to a corner.
    CHECK(near(c.wavePhase[1], 7.0 - 0.19, 1e-5));
    bool positive = true;
    float steepest = 0.0f;
    for (int i = 0; i < 4; ++i)
    {
        positive = positive && c.wavePhase[i] - 32.0f * (std::fabs(c.waveKx[i]) + std::fabs(c.waveKy[i])) > 0.0f;
        steepest += c.waveNz[i];
    }
    CHECK(positive);
    CHECK(near(steepest, 0.6)); // the steepness: under 1, so no crest folds over

    // A wave of no height moves nothing, and divides nothing by its height.
    water_vu1::Water still;
    for (water_vu1::Wave &wave : still.waves)
        wave.amplitude = 0.0f;
    const Constants flat = water_vu1::makeConstants(view, 3.0, still);
    for (int i = 0; i < 4; ++i)
        CHECK(flat.wavePx[i] == 0.0f && flat.wavePy[i] == 0.0f && flat.wavePz[i] == 0.0f && flat.waveNz[i] == 0.0f);

    // However long it has run, the phase is the same after a whole number of each wave's periods.
    bool periodic = true;
    for (int i = 0; i < 4; ++i)
    {
        const float k = water_vu1::TURN / water.waves[i].length;
        const double period = (double)water_vu1::TURN / (double)std::sqrt(water_vu1::GRAVITY * k);
        for (const double start : {0.0, 12.345, 86400.0, 31536000.0})
        {
            const float a = water_vu1::makeConstants(view, start + 0.4 * period, water).wavePhase[i];
            const float b = water_vu1::makeConstants(view, start + 1000.4 * period, water).wavePhase[i];
            periodic = periodic && std::fabs(a - b) < 1e-5f;
        }
    }
    CHECK(periodic);

    // Positions are worked out from the eye, so the matrix has the view's turn and no move: it
    // takes a point less the eye to where the projection and the view take the point, with x and
    // y scaled down to put the clip volume's sides at REACH.
    CHECK(c.fromEye[0] == -3.0f && c.fromEye[1] == 20.0f && c.fromEye[2] == -4.0f && c.fromEye[3] == 0.0f);
    const Mat4 whole = view.projection * view.worldToView;
    bool fromTheEye = true;
    for (const Vec3 &point : {Vec3{0, 0, 0}, Vec3{-31.5f, 30.0f, 0.4f}, Vec3{12.0f, -9.0f, -0.3f}})
    {
        const Vec4 want = whole * Vec4{point.x, point.y, point.z, 1.0f};
        const Vec4 got = c.toClip * Vec4{point.x - eye.x, point.y - eye.y, point.z - eye.z, 1.0f};
        fromTheEye = fromTheEye && std::fabs(got.x - want.x * 320.0f / 2040.0f) < 1e-4f &&
                     std::fabs(got.y - want.y * 256.0f / 2040.0f) < 1e-4f && std::fabs(got.z - want.z) < 1e-4f &&
                     std::fabs(got.w - want.w) < 1e-4f;
    }
    CHECK(fromTheEye);
    CHECK(c.gsScale[0] == 2040.0f && c.gsScale[1] == -2040.0f && c.gsScale[2] == -524288.0f && c.gsScale[3] == 0.0f);
    CHECK(c.gsOffset[0] == 2048.0f && c.gsOffset[1] == 2048.0f && c.gsOffset[2] == 524288.0f && c.gsOffset[3] == 1.0f);

    // The texture matrix, the Fresnel term and the tag.
    CHECK(c.texX[0] == 0.465f && c.texX[1] == 0.0f && c.texX[2] == 0.0f && c.texX[3] == 0.0f);
    CHECK(c.texY[0] == 0.0f && c.texY[1] == -0.465f && c.texY[2] == 0.0f && c.texY[3] == 0.0f);
    CHECK(c.texZ[0] == 0.5f && c.texZ[1] == 0.5f && c.texZ[2] == 1.0f && c.texZ[3] == 0.0f);
    CHECK(c.fresnel[0] == 1.0f && c.fresnel[1] == -1.0f && c.fresnel[2] == 2.0f && c.fresnel[3] == -1065353216.0f);
    CHECK_EQ(c.endOfPacket, 0x8000);
    CHECK(c.unused[0] == 0 && c.unused[1] == 0 && c.unused[2] == 0);
    CHECK_EQ(c.gifTag.lo, water_vu1::gifTag(0).lo);
    CHECK_EQ(c.gifTag.hi, water_vu1::gifTag(0).hi);
    const Qword built = water_vu1::gifTag(66);
    CHECK((uint32_t)built.lo == (66 | c.endOfPacket) && built.lo >> 32 == c.gifTag.lo >> 32 && built.hi == c.gifTag.hi);

    // A strip's codes: twelve words. Its two qwords go to the buffer the VIF is filling.
    PacketBuffer stripBuffer(4);
    Packet &sp = stripBuffer.packet();
    water_vu1::writeStrip(sp, -16.0f, 7.5f, 32);
    CHECK_EQ(sp.qwords(), 3);
    CHECK(sp.qwordAligned());
    uint32_t stripWords[12];
    std::memcpy(stripWords, sp.data(), sizeof stripWords);
    CHECK_EQ(stripWords[0], 0x6C028000); // UNPACK V4-32 of 2 qwords to TOPS + 0
    const float wantStrip[8] = {-16.0f, -16.0f, -15.5f, -15.5f, 7.5f, 8.0f, 7.5f, 8.0f};
    CHECK(std::memcmp(stripWords + 1, wantStrip, sizeof wantStrip) == 0);
    CHECK_EQ(stripWords[9], 0x04000042);  // ITOP 66
    CHECK_EQ(stripWords[10], 0x17000000); // MSCNT
    CHECK_EQ(stripWords[11], 0);

    // A chunk's chain: a ret tag and 32 strips, each a cell further up y.
    PacketBuffer chunkBuffer(water_vu1::CHUNK_CHAIN_QWORDS);
    Packet &cp = chunkBuffer.packet();
    water_vu1::writeChunk(cp, 3, 1);
    CHECK_EQ(cp.qwords(), 97);
    CHECK_EQ(cp.data()[0].lo, dma::tag(96, dma::Id::ret));
    CHECK_EQ(cp.data()[0].hi, 0);
    bool stripsAsBuilt = true;
    for (uint32_t i = 0; i < 32; ++i)
    {
        uint32_t words[12];
        std::memcpy(words, cp.data() + 1 + 3 * i, sizeof words);
        const float y = -16.0f + 0.5f * (float)i;
        const float want[8] = {16.0f, 16.0f, 16.5f, 16.5f, y, y + 0.5f, y, y + 0.5f};
        stripsAsBuilt = stripsAsBuilt && words[0] == 0x6C028000 && std::memcmp(words + 1, want, sizeof want) == 0 &&
                        words[9] == 0x04000042 && words[10] == 0x17000000 && words[11] == 0;
    }
    CHECK(stripsAsBuilt);

    // The start of a frame's water, in a frame as Conductor::beginChain() leaves one: the buffers,
    // the constants and the MSCAL. Twenty-eight qwords and two words.
    FrameState frame(64);
    Packet &p = frame.packet();
    frame.copyTag = p.reserveQwords(1);
    frame.environmentTag = p.reserveQwords(1);
    frame.clearTag = p.reserveQwords(1);
    frame.contentTag = p.reserveQwords(1);
    frame.contentStart = p.qwords();
    water_vu1::begin(frame, c, 318);
    uint32_t words[5 + 27 * 4 + 1];
    std::memcpy(words, p.data() + 4, sizeof words);
    CHECK_EQ(words[0], 0x10000000); // FLUSHE
    CHECK_EQ(words[1], 0x03000020); // BASE 32
    CHECK_EQ(words[2], 0x020000CF); // OFFSET 207
    CHECK_EQ(words[3], 0x01000101); // STCYCL CL 1, WL 1
    CHECK_EQ(words[4], 0x6C1B0000); // UNPACK V4-32 of 27 qwords to address 0
    CHECK(std::memcmp(words + 5, &c, sizeof c) == 0);
    CHECK_EQ(words[113], 0x1400013E); // MSCAL 318

    // What is culled: a chunk's sphere holds every vertex of the chunk wherever the waves put it.
    bool held = true;
    for (const double seconds : {0.0, 0.83, 7.1})
    {
        const Constants at = water_vu1::makeConstants(view, seconds, water);
        for (uint32_t row = 0; row < water_vu1::CHUNKS; ++row)
            for (uint32_t column = 0; column < water_vu1::CHUNKS; ++column)
            {
                const Sphere bound = water_vu1::chunkBound(column, row, water);
                for (uint32_t j = 0; j <= 32; j += 4)
                    for (uint32_t i = 0; i <= 32; i += 4)
                    {
                        water_model::History history;
                        const water_model::Vertex v = water_model::vertex(
                            at, water_vu1::chunkOrigin(column) + 0.5f * (float)i,
                            water_vu1::chunkOrigin(row) + 0.5f * (float)j, history);
                        const Vec3 place{v.fromEye[0] + eye.x, v.fromEye[1] + eye.y, v.fromEye[2] + eye.z};
                        const Vec3 off = place - bound.center;
                        held = held && dot(off, off) <= bound.radius * bound.radius;
                    }
            }
    }
    CHECK(held);
    CHECK(water_vu1::chunkOrigin(0) == -32.0f && water_vu1::chunkOrigin(3) == 16.0f);
}

// What the microprogram's arithmetic stands for, with the library's sin, cos, sqrt and pow in
// double: the Gerstner waves, the normal, the view reflected in it, the paraboloid lookup and the
// Fresnel term.
struct WaterExact
{
    double place[3];
    double normal[3]; // pointing up, not of length 1
    double s, t;
    double cosView;
    double reflects;
};

WaterExact waterExact(
    const water_vu1::Water &water,
    const Vec3 &eye,
    double seconds,
    double x,
    double y)
{
    const double turn = 6.283185307179586;
    WaterExact e{{x, y, 0.0}, {0.0, 0.0, 1.0}, 0.0, 0.0, 0.0, 0.0};
    for (const water_vu1::Wave &wave : water.waves)
    {
        const double k = turn / wave.length;
        const double dx = std::cos((double)wave.heading);
        const double dy = std::sin((double)wave.heading);
        const double q = wave.amplitude > 0.0f ? water.steepness / (k * wave.amplitude * 4.0) : 0.0;
        // Its turns a second are the header's, from floats: over a month their last bits are a
        // good part of a turn.
        const double rate =
            (double)std::sqrt(water_vu1::GRAVITY * (water_vu1::TURN / wave.length)) / (double)water_vu1::TURN;
        const double angle = turn * ((dx * x + dy * y) / wave.length - rate * seconds + wave.phase);
        e.place[0] += q * wave.amplitude * dx * std::cos(angle);
        e.place[1] += q * wave.amplitude * dy * std::cos(angle);
        e.place[2] += wave.amplitude * std::sin(angle);
        e.normal[0] -= dx * k * wave.amplitude * std::cos(angle);
        e.normal[1] -= dy * k * wave.amplitude * std::cos(angle);
        e.normal[2] -= q * k * wave.amplitude * std::sin(angle);
    }
    const double i[3] = {e.place[0] - eye.x, e.place[1] - eye.y, e.place[2] - eye.z};
    const double ii = i[0] * i[0] + i[1] * i[1] + i[2] * i[2];
    const double calm = water.calmAt > 0.0f ? std::fmax(1.0 - ii / ((double)water.calmAt * water.calmAt), 0.0) : 1.0;
    e.normal[0] *= calm;
    e.normal[1] *= calm;
    const double *n = e.normal;
    const double nn = n[0] * n[0] + n[1] * n[1] + n[2] * n[2];
    const double ni = n[0] * i[0] + n[1] * i[1] + n[2] * i[2];
    double r[3];
    for (int a = 0; a < 3; ++a)
        r[a] = i[a] - 2.0 * ni / nn * n[a];
    const double divisor = std::sqrt(ii) + std::fmax(r[2], 0.0);
    e.s = 0.5 + 0.5 * 0.93 * r[0] / divisor;
    e.t = 0.5 - 0.5 * 0.93 * r[1] / divisor;
    e.cosView = std::fmax(-ni / std::sqrt(ii * nn), 0.0);
    e.reflects = std::pow(std::fmax(water.fresnelFrom + water.fresnelBy * e.cosView, 0.0), (double)water.fresnelPower);
    return e;
}

// The model of the microprogram, water_model.h. The EE test compares what VU1 writes with this
// model, so what is checked here is that the model says what the comment at the top of
// s12_water_vu1.vcl says: against cases worked out by hand on flat water, and against waterExact()
// all over the grid.
void testWaterModel()
{
    using namespace water_model;

    // FLAT WATER, the eye 3 above the origin, looking along +y and 0.5 radians down.
    water_vu1::Water still;
    for (water_vu1::Wave &wave : still.waves)
        wave.amplitude = 0.0f;
    still.calmAt = 0.0f;
    const View above = waterView(Vec3{0.0f, 0.0f, 3.0f}, 0.0f, -0.5f);
    const water_vu1::Constants flat = water_vu1::makeConstants(above, 5.0, still);
    {
        // The vertex at (4, 0, 0): a 3-4-5 triangle.
        // - from the eye (4, 0, -3), the normal straight down, the reflection (4, 0, 3)
        // - the divisor 5 + 3, so s = 0.5 + 0.465 * 4 / 8 = 0.7325 and t = 0.5
        // - cos = 3 / 5, by the bits: 3 is 1.5 * 2, 25 is 1.5625 * 16, so its exponent is
        //   128 + 63.5 - 131 / 2 = 126 and its fraction 0.5 - 0.5625 / 2 = 0.21875: 0.609375
        // - Fresnel: (1 - 0.609375)^2 = 0.390625^2. 0.390625 is 1.5625 / 4: by the bits its square
        //   has the exponent 2 * 125.5625 - 127 = 124.125, which is 1.125 / 8 = 0.140625, where
        //   the square is 0.1526. Times 128 that is 18.
        History history;
        const Vertex v = vertex(flat, 4.0f, 0.0f, history);
        CHECK(v.fromEye[0] == 4.0f && v.fromEye[1] == 0.0f && v.fromEye[2] == -3.0f);
        CHECK(v.normal[0] == 0.0f && v.normal[1] == 0.0f && v.normal[2] == -1.0f);
        CHECK(v.reflection[0] == 4.0f && v.reflection[1] == 0.0f && v.reflection[2] == 3.0f);
        CHECK(v.divisor == 8.0f);
        CHECK(v.cosView == 0.609375f);
        CHECK(v.reflects == 0.140625f);
        CHECK(v.rgba[0] == 18 && v.rgba[1] == 18 && v.rgba[2] == 18 && v.rgba[3] == 18);
        CHECK(std::fabs(v.stq[0] / v.stq[2] - 0.7325f) < 1e-6f);
        CHECK(std::fabs(v.stq[1] / v.stq[2] - 0.5f) < 1e-6f);
        // Q is the divisor over w, and w the distance along the view: -3 sin(-0.5) = 1.438277.
        CHECK(std::fabs(v.clip[3] - 1.438277f) < 1e-5f);
        CHECK(std::fabs(v.stq[2] - 8.0f / 1.438277f) < 1e-4f);
    }
    {
        // Straight down: the zenith is the middle of the map, and next to nothing is reflected.
        // cos is 1; by the bits, 3 / sqrt(9) is 2^(128.5 + 63.5 - 130.125 / 2) = 0.96875.
        History history;
        const Vertex v = vertex(flat, 0.0f, 0.0f, history);
        CHECK(v.reflection[0] == 0.0f && v.reflection[1] == 0.0f && v.reflection[2] == 3.0f);
        CHECK(v.stq[0] / v.stq[2] == 0.5f && v.stq[1] / v.stq[2] == 0.5f);
        CHECK(v.cosView == 0.96875f);
        CHECK(v.rgba[0] == 0 && v.rgba[3] == 0);
    }
    {
        // Far along +y, 100 away: the reflection is a hair above the horizon, which is the top of
        // the map, 0.465 from its middle: t = 0.5 - 0.465 * 100 / (100.045 + 3) = 0.04874.
        // Nearly all of it is reflected: cos = 3 / 100.045 = 0.03.
        History history;
        const Vertex v = vertex(flat, 0.0f, 100.0f, history);
        CHECK(v.stq[0] / v.stq[2] == 0.5f);
        CHECK(std::fabs(v.stq[1] / v.stq[2] - 0.04874f) < 1e-5f);
        CHECK(std::fabs(v.cosView - 0.03f) < 0.002f);
        CHECK(v.rgba[0] >= 116 && v.rgba[0] <= 122); // 128 * 0.97^2 = 120.4
    }
    {
        // Where the reflection looks is clip space's business too: s grows with x, t falls as y
        // grows, whichever way the camera faces.
        const View turned = waterView(Vec3{0.0f, 0.0f, 3.0f}, 2.0f, -0.9f);
        const water_vu1::Constants c = water_vu1::makeConstants(turned, 5.0, still);
        History history;
        const Vertex east = vertex(c, 4.0f, 0.0f, history);
        const Vertex north = vertex(c, 0.0f, 4.0f, history);
        CHECK(std::fabs(east.stq[0] / east.stq[2] - 0.7325f) < 1e-6f);
        CHECK(std::fabs(east.stq[1] / east.stq[2] - 0.5f) < 1e-6f);
        CHECK(std::fabs(north.stq[0] / north.stq[2] - 0.5f) < 1e-6f);
        CHECK(std::fabs(north.stq[1] / north.stq[2] - 0.2675f) < 1e-6f);
    }
    {
        // The other Fresnel, the cosine to a power: (0 + 1 cos)^1 is the cosine by the bits.
        water_vu1::Water falling = still;
        falling.fresnelFrom = 0.0f;
        falling.fresnelBy = 1.0f;
        falling.fresnelPower = 1.0f;
        const water_vu1::Constants c = water_vu1::makeConstants(above, 5.0, falling);
        History history;
        const Vertex v = vertex(c, 4.0f, 0.0f, history);
        CHECK(v.reflects == 0.609375f);
        CHECK(v.rgba[0] == 78);
    }
    {
        // The screen and the clip flags, the eye looking along +y, level, from 3 up.
        // - (0, 10, 3) is the screen's middle, and (0, 10, 0) below it: 3 / 10 of the way to
        //   where y = w, which is 256 pixels down at tan(22.5 degrees) = 0.414214: 185.4 pixels
        // - z: with n = 0.25 and f = 160, z over w is (f + n) / (f - n) - 2 f n / ((f - n) w)
        //   = 1.003130 - 0.500782 / 10 = 0.953052, so Z = 2^23 (1 - 0.953052) = 393826
        const View level = waterView(Vec3{0.0f, 0.0f, 3.0f}, 0.0f, 0.0f);
        const water_vu1::Constants c = water_vu1::makeConstants(level, 0.0, still);
        History history;
        const Vertex v = vertex(c, 0.0f, 10.0f, history);
        CHECK(v.inside && v.flags == 0 && v.flagsCertain);
        CHECK(std::fabs(v.clip[3] - 10.0f) < 1e-5f);
        CHECK_EQ(v.xyz[0], 2048 * 16);
        CHECK(std::abs(v.xyz[1] - (int32_t)((2048.0f + 0.3f / 0.414214f * 256.0f) * 16.0f)) <= 1);
        CHECK(std::abs(v.xyz[2] - 393826) <= 16);
        CHECK_EQ(v.adcWord, 0x7FFF);
        CHECK(!v.adc);

        // Behind the eye: beyond the near plane. It leaves out the triangle it completes and the
        // two after.
        History strip;
        const Vertex ahead = vertex(c, 0.0f, 10.0f, strip);
        const Vertex behind = vertex(c, 0.0f, -1.0f, strip);
        const Vertex next = vertex(c, 1.0f, 10.0f, strip);
        const Vertex after = vertex(c, 1.0f, 11.0f, strip);
        const Vertex clear = vertex(c, 2.0f, 10.0f, strip);
        CHECK(ahead.flags == 0 && !ahead.adc);
        CHECK((behind.flags & near) != 0 && !behind.inside && behind.adc);
        CHECK(next.flags == 0 && next.adc && after.flags == 0 && after.adc);
        CHECK(!clear.adc);
        CHECK_EQ(behind.adcWord, 0x8000);
        // 40 to the side of a point 10 ahead: 4 w, where the clip volume's side is at 3.52082 w.
        const Vertex aside = vertex(c, 40.0f, 10.0f, strip);
        CHECK_EQ(aside.flags, right);
        const Vertex other = vertex(c, -40.0f, 10.0f, strip);
        CHECK_EQ(other.flags, left);
        // 3 below the eye and 0.5 ahead: 6 w down, where the volume's floor is at 3.30078 w.
        const Vertex under = vertex(c, 0.0f, 0.5f, strip);
        CHECK_EQ(under.flags, below);
        const Vertex beyond = vertex(c, 0.0f, 200.0f, strip);
        CHECK_EQ(beyond.flags, far);
        // On a plane to within rounding: nothing is said of it, or of the two after.
        const Vertex onSide = vertex(c, 3.52082f * 2.0f, 2.0f, strip);
        CHECK(!onSide.flagsCertain && !onSide.adcCertain);
    }

    // A STRIP, as the microprogram steps along it: four vertices a group, x a cell on each pair.
    {
        const water_vu1::Constants c = water_vu1::makeConstants(above, 0.0, still);
        Strip s = strip(-16.0f, 7.5f);
        CHECK(s.xs[0] == -16.0f && s.xs[1] == -16.0f && s.xs[2] == -15.5f && s.xs[3] == -15.5f);
        CHECK(s.ys[0] == 7.5f && s.ys[1] == 8.0f && s.ys[2] == 7.5f && s.ys[3] == 8.0f);
        nextGroup(s, c);
        CHECK(s.xs[0] == -15.0f && s.xs[3] == -14.5f && s.ys[1] == 8.0f);
    }

    // THE WAVES, all over the grid from four cameras at four times, against waterExact().
    // - Places: the cosine's polynomial is within 0.0014 and moves a vertex by up to 0.764 of
    //   it, the sine's within 0.0003 of up to 0.495.
    // - Normals: 0.353 of the cosine's error across, 0.6 of the sine's in z.
    // - S and T: the reflection turns by twice the normal's error.
    // - cos and Fresnel are the bits' approximations: piecewise linear in the fraction.
    const water_vu1::Water water;
    struct Shot
    {
        Vec3 eye;
        float yaw;
        float pitch;
        double seconds;
    };
    const Shot shots[] = {
        {{12.9f, -17.8f, 5.5f}, 0.45f, -0.25f, 2.5},
        {{-20.0f, 6.0f, 1.5f}, 1.9f, -0.06f, 0.0},
        {{0.0f, 0.0f, 30.0f}, 0.0f, -1.5f, 977.3},
        {{31.0f, 31.0f, 0.8f}, -2.3f, -0.1f, 86400.0 * 30.0},
    };
    double worstPlace = 0.0;
    double worstNormal = 0.0;
    double worstST = 0.0;
    double worstCos = 0.0;
    double worstReflects = 0.0;
    int worstXY = 0;
    int worstZ = 0;
    uint32_t insideCount = 0;
    uint32_t outsideCount = 0;
    uint32_t flagsWrong = 0;
    bool colourInRange = true;
    bool inTheDisc = true;
    for (const Shot &shot : shots)
    {
        const View view = waterView(shot.eye, shot.yaw, shot.pitch);
        const water_vu1::Constants c = water_vu1::makeConstants(view, shot.seconds, water);
        const Mat4 whole = view.projection * view.worldToView;
        for (uint32_t j = 0; j <= water_vu1::CELLS; ++j)
            for (uint32_t i = 0; i <= water_vu1::CELLS; ++i)
            {
                const float x = -32.0f + 0.5f * (float)i;
                const float y = -32.0f + 0.5f * (float)j;
                History history;
                const Vertex v = vertex(c, x, y, history);
                const WaterExact e = waterExact(water, shot.eye, shot.seconds, x, y);
                const double eye[3] = {shot.eye.x, shot.eye.y, shot.eye.z};
                for (int a = 0; a < 3; ++a)
                {
                    worstPlace = std::fmax(worstPlace, std::fabs(v.fromEye[a] + eye[a] - e.place[a]));
                    worstNormal = std::fmax(worstNormal, std::fabs(-v.normal[a] - e.normal[a]));
                }
                worstCos = std::fmax(worstCos, std::fabs(v.cosView - e.cosView));
                worstReflects = std::fmax(worstReflects, std::fabs(v.reflects - e.reflects));
                colourInRange = colourInRange && v.rgba[0] >= 0 && v.rgba[0] <= 128 && v.rgba[3] == v.rgba[0];

                // S and T as the GS has them after its divide, and inside the sky's disc.
                const double s = (double)v.stq[0] / (double)v.stq[2];
                const double t = (double)v.stq[1] / (double)v.stq[2];
                worstST = std::fmax(worstST, std::fmax(std::fabs(s - e.s), std::fabs(t - e.t)));
                inTheDisc = inTheDisc && std::hypot(s - 0.5, t - 0.5) <= 0.465 * 1.0001;

                // The screen, from the place the model has for it by the view's own matrices.
                const Vec4 h =
                    whole * Vec4{v.fromEye[0] + shot.eye.x, v.fromEye[1] + shot.eye.y, v.fromEye[2] + shot.eye.z, 1.0f};
                const double px = (double)h.x / h.w * 320.0;
                const double py = (double)h.y / h.w * 256.0;
                const double pz = (double)h.z / h.w;
                const bool want =
                    h.w > 0.0f && std::fabs(px) <= 2040.0 && std::fabs(py) <= 2040.0 && std::fabs(pz) <= 1.0;
                if (v.flagsCertain)
                    flagsWrong += (v.flags == 0 && v.clip[3] > 0.0f) != want;
                if (!v.inside)
                {
                    ++outsideCount;
                    continue;
                }
                ++insideCount;
                const int dx = std::abs(v.xyz[0] - (int32_t)((2048.0 + px) * 16.0));
                const int dy = std::abs(v.xyz[1] - (int32_t)((2048.0 - py) * 16.0));
                const int dz = std::abs(v.xyz[2] - (int32_t)(8388608.0 * (1.0 - pz)));
                worstXY = std::max(worstXY, std::max(dx, dy));
                worstZ = std::max(worstZ, dz);
            }
    }
    std::printf(
        "water model against the library's sin, cos and pow: place %.5f, normal %.5f, s or t %.5f, cos %.4f, "
        "Fresnel %.4f; against the view's matrices: x or y %d, z %d; %u vertices inside the clip volume, %u outside\n",
        worstPlace, worstNormal, worstST, worstCos, worstReflects, worstXY, worstZ, (unsigned)insideCount,
        (unsigned)outsideCount);
    CHECK(worstPlace < 0.0015);
    CHECK(worstNormal < 0.001);
    CHECK(worstST < 0.002);
    CHECK(worstCos < 0.06);
    CHECK(worstReflects < 0.08);
    CHECK(worstXY <= 2);
    CHECK(worstZ <= 64);
    CHECK(insideCount > 20000 && outsideCount > 5000);
    CHECK_EQ(flagsWrong, 0);
    CHECK(colourInRange);
    CHECK(inTheDisc);
}

void testCamera()
{
    const auto close = [](const Vec3 &a, const Vec3 &b) {
        return std::fabs(a.x - b.x) < 1e-5f && std::fabs(a.y - b.y) < 1e-5f && std::fabs(a.z - b.z) < 1e-5f;
    };
    // As it starts: looking along +y, level, with +x to its right. The world has z up ([t107]).
    FreeCameraController camera;
    CHECK(close(camera.forward(), WORLD_AHEAD));
    CHECK(close(camera.right(), WORLD_RIGHT));
    CHECK(close(camera.transform().direction(Vec3{0, 1, 0}), WORLD_UP)); // the top of the picture
    // A quarter turn to the right looks along +x, and what was behind is on the right.
    camera.turn(1.57079633f, 0.0f);
    CHECK(close(camera.forward(), Vec3{1, 0, 0}));
    CHECK(close(camera.right(), Vec3{0, -1, 0}));
    // Looking up raises the view and leaves the right where it was; it stops short of straight up.
    camera.turn(0.0f, 0.5f);
    CHECK(close(camera.forward(), Vec3{std::cos(0.5f), 0, std::sin(0.5f)}));
    CHECK(close(camera.right(), Vec3{0, -1, 0}));
    camera.turn(0.0f, 5.0f);
    CHECK(camera.pitch == FreeCameraController::PITCH_LIMIT);
    camera.turn(0.0f, -10.0f);
    CHECK(camera.pitch == -FreeCameraController::PITCH_LIMIT);

    // Moving: ahead is the way it looks, sideways is level, up is the world's.
    FreeCameraController mover;
    mover.position = {1, 2, 3};
    mover.turn(1.57079633f, 0.5f);
    mover.move(2.0f, 3.0f, 4.0f);
    CHECK(close(mover.position, Vec3{1 + 2 * std::cos(0.5f), 2 - 3, 3 + 2 * std::sin(0.5f) + 4}));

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

    // In orbit: the eye is the distance from the target, along -y to begin with, looking back
    // along +y with the world's z on top.
    OrbitCameraController orbit;
    orbit.target = {1, 2, 3};
    orbit.distance = 4.0f;
    CHECK(close(orbit.eye(), Vec3{1, -2, 3}));
    CHECK(close(orbit.transform().position, orbit.eye()));
    CHECK(close(orbit.transform().direction(Vec3{0, 0, -1}), WORLD_AHEAD));
    CHECK(close(orbit.transform().direction(Vec3{0, 1, 0}), WORLD_UP));
    // A quarter turn round puts it on +x; over the top raises it, and stops short of overhead.
    orbit.orbit(1.57079633f, 0.0f, 1.0f);
    CHECK(close(orbit.eye(), Vec3{5, 2, 3}));
    orbit.orbit(0.0f, 0.5f, 1.0f);
    CHECK(close(orbit.eye(), Vec3{1 + 4 * std::cos(0.5f), 2, 3 + 4 * std::sin(0.5f)}));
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
    CHECK(close(orbit.transform().direction(Vec3{1, 0, 0}), normalize(cross(WORLD_UP, orbit.direction()))));
    lens.transform = orbit.transform();
    // and the view is the look-at matrix from the eye to the target
    const Mat4 orbitView = lens.view();
    const Mat4 looking = lookAt(orbit.eye(), orbit.target, WORLD_UP);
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

void testFrustum()
{
    // 90 degrees each way, so a side plane is at 45 degrees to the way ahead.
    const float right = 1.57079633f;
    const Frustum ahead(Transform{}, right, 1.0f, 1.0f, 100.0f);
    CHECK(ahead.contains(Sphere{{0, 0, -10}, 1.0f}));
    CHECK(!ahead.contains(Sphere{{0, 0, 10}, 1.0f}));     // behind
    CHECK(!ahead.contains(Sphere{{0, 0, -0.5f}, 0.1f}));  // before the near plane
    CHECK(!ahead.contains(Sphere{{0, 0, -200}, 1.0f}));   // past the far plane
    CHECK(ahead.contains(Sphere{{0, 0, -0.5f}, 0.75f}));  // across the near plane
    CHECK(!ahead.contains(Sphere{{20, 0, -10}, 1.0f}));   // off to the side
    CHECK(ahead.contains(Sphere{{10.5f, 0, -10}, 1.0f})); // across the side plane
    CHECK(!ahead.contains(Sphere{{0, -20, -10}, 1.0f}));
    CHECK(ahead.contains(Sphere{{0, -10.5f, -10}, 1.0f}));
    CHECK(ahead.contains(Sphere{{0, 0, 10}})); // no sphere

    // The camera's transform turns it: a quarter turn about x and it looks along +y.
    Transform t;
    t.orientation = Quat::axisAngle({1, 0, 0}, right);
    t.scale = 5.0f; // ignored
    const Frustum turned(t, right, 1.0f, 1.0f, 100.0f);
    CHECK(turned.contains(Sphere{{0, 10, 0}, 1.0f}));
    CHECK(!turned.contains(Sphere{{0, -10, 0}, 1.0f}));
    CHECK(!turned.contains(Sphere{{0, 0, -10}, 1.0f}));

    // needsClipping(): the guard band is the view itself until it is set.
    Frustum guarded(Transform{}, right, 1.0f, 1.0f, 100.0f);
    CHECK(!guarded.needsClipping(Sphere{{0, 0, -10}, 1.0f}));
    CHECK(guarded.needsClipping(Sphere{{9.5f, 0, -10}, 1.0f})); // across the view's side
    // Three times the tangent: the sides are at x = 30 ten units ahead.
    guarded.setGuardBand(3.0f, 3.0f);
    CHECK(!guarded.needsClipping(Sphere{{9.5f, 0, -10}, 1.0f}));
    CHECK(!guarded.needsClipping(Sphere{{25, 0, -10}, 1.0f}));
    CHECK(guarded.needsClipping(Sphere{{29.5f, 0, -10}, 1.0f}));
    CHECK(guarded.needsClipping(Sphere{{-29.5f, 0, -10}, 1.0f}));
    CHECK(!guarded.needsClipping(Sphere{{0, 25, -10}, 1.0f}));
    CHECK(guarded.needsClipping(Sphere{{0, -29.5f, -10}, 1.0f}));
    CHECK(guarded.needsClipping(Sphere{{0, 0, -1.5f}, 1.0f}));  // across the near plane
    CHECK(!guarded.needsClipping(Sphere{{0, 0, -2.5f}, 1.0f})); // just inside it
    CHECK(!guarded.needsClipping(Sphere{{0, 0, -100}, 1.0f}));  // across the far plane: not asked
    CHECK(guarded.needsClipping(Sphere{{0, 0, -10}}));          // no sphere
}

// A shader's upload chain: an MPG of 256 instructions at most behind each cnt tag, the clipped
// program behind the plain one, a ret at the end.
void testShaderUpload()
{
    struct Plain final : Shader
    {
        using Shader::Shader;
        bool draws(const Mesh &) const override { return true; }
        void begin(
            FrameState &,
            const View &,
            const Lighting &) override
        {
        }
        void draw(
            FrameState &,
            const Transform &,
            const Mesh &,
            bool) override
        {
        }
    };
    std::vector<uint64_t> code(300 + 45);
    for (uint32_t i = 0; i < code.size(); ++i)
        code[i] = 0x1000000000ull * i + i;
    const Plain shader(std::span<const uint64_t>(code.data(), 300), std::span<const uint64_t>(code.data() + 300, 45));
    CHECK_EQ(shader.instructions(), 345);
    CHECK_EQ(shader.clippedEntry(), 300);

    const Qword *q = shader.upload();
    CHECK_EQ(q[0].lo, dma::tag(128, dma::Id::cnt));
    CHECK_EQ(q[0].hi, dword(vif::nop(), vif::mpg(256, 0)));
    CHECK(std::memcmp(q + 1, code.data(), 256 * 8) == 0);
    q += 1 + 128;
    CHECK_EQ(q[0].lo, dma::tag(22, dma::Id::cnt));
    CHECK_EQ(q[0].hi, dword(vif::nop(), vif::mpg(44, 256)));
    CHECK(std::memcmp(q + 1, code.data() + 256, 44 * 8) == 0);
    q += 1 + 22;
    // 45 instructions: 23 qwords, the last half a NOP pair.
    CHECK_EQ(q[0].lo, dma::tag(23, dma::Id::cnt));
    CHECK_EQ(q[0].hi, dword(vif::nop(), vif::mpg(45, 300)));
    CHECK(std::memcmp(q + 1, code.data() + 300, 45 * 8) == 0);
    CHECK_EQ(q[23].hi, 0);
    q += 1 + 23;
    CHECK_EQ(q[0].lo, dma::tag(0, dma::Id::ret));

    // No clipped program: the plain one is both.
    const Plain alone(std::span<const uint64_t>(code.data(), 3));
    CHECK_EQ(alone.clippedEntry(), Shader::PLAIN_ENTRY);
    CHECK_EQ(alone.upload()[0].lo, dma::tag(2, dma::Id::cnt));
    CHECK_EQ(alone.upload()[3].lo, dma::tag(0, dma::Id::ret));
}

// The order a dispatch list draws in: sorted by content word, one upload and begin() a run of a
// shader, bindMaterial() a change of material, a FLUSH after every drawable.
void testDispatchList()
{
    std::string log;
    struct Logged final : Shader
    {
        Logged(
            std::span<const uint64_t> code,
            char name,
            std::string &log)
            : Shader(code)
            , name(name)
            , log(log)
        {
        }
        bool draws(const Mesh &) const override { return true; }
        void begin(
            FrameState &,
            const View &,
            const Lighting &) override
        {
            log += name;
            log += ':';
        }
        void bindMaterial(
            FrameState &frame,
            const Material &material) override
        {
            log += 'm';
            Shader::bindMaterial(frame, material);
        }
        void draw(
            FrameState &frame,
            const Transform &transform,
            const Mesh &,
            bool clipped) override
        {
            log += clipped ? 'C' : 'd';
            log += (char)('0' + (int)transform.position.x);
            frame.call(chain);
        }

        char name;
        std::string &log;
        const Qword *chain = nullptr;
    };

    static const uint64_t code[4] = {};
    Logged a(code, 'a', log);
    Logged b(code, 'b', log);
    const MeshFile file0, file1;
    const Mesh meshes[2] = {Mesh(file0.bytes), Mesh(file1.bytes)};
    a.chain = meshes[0].chain();
    b.chain = meshes[1].chain();

    std::vector<Material> materials;
    materials.emplace_back(a);    // 0
    materials.emplace_back(b);    // 1
    materials.emplace_back(b, 2); // 2: with a chain
    Packet &chain = materials[2].chainPacket();
    chain.qword(dma::tag(1, dma::Id::ret), dword(vif::nop(), vif::nop()));
    chain.qword(0, 0);

    DispatchList list;
    const auto at = [](float x) {
        Transform t;
        t.position.x = x;
        return t;
    };
    list.add(at(1), DispatchList::content(2, 1));
    list.add(at(2), DispatchList::content(0, 1), DispatchList::clipped);
    list.add(at(3), DispatchList::content(1, 0));
    list.add(at(4), DispatchList::content(2, 0));
    list.add(at(5), DispatchList::content(0, 0));
    CHECK_EQ(list.size(), 5);

    FrameState frame(256);
    Packet &p = frame.packet();
    frame.contentTag = p.reserveQwords(1);
    frame.contentStart = p.qwords();
    const uint32_t first = frame.contentTag;
    list.render(frame, View{}, Lighting{}, materials, std::span<const Mesh>(meshes, 2));
    CHECK(log == "a:md5C2b:md3md4d1");

    // What the frame calls, in order, and the FLUSHes between.
    std::vector<uint32_t> calls;
    uint32_t flushes = 0;
    for (uint32_t at = first; at != frame.contentTag;)
    {
        const uint64_t tag = p.data()[at].lo;
        CHECK_EQ(tag >> 28 & 7, (uint64_t)dma::Id::call);
        calls.push_back((uint32_t)(tag >> 32));
        const uint32_t qwc = (uint32_t)(tag & 0xFFFF);
        uint32_t words[4];
        for (uint32_t i = 1; i <= qwc; ++i)
        {
            std::memcpy(words, p.data() + at + i, sizeof words);
            for (uint32_t w : words)
                flushes += w == vif::flush();
        }
        at += 1 + qwc;
    }
    uint32_t tail[4];
    std::memcpy(tail, p.data() + frame.contentTag + 1, sizeof tail);
    flushes += tail[0] == vif::flush();
    const uint32_t up = mem::physical(a.upload()), bp = mem::physical(b.upload());
    const uint32_t m0 = mem::physical(meshes[0].chain()), m1 = mem::physical(meshes[1].chain());
    const uint32_t mat = mem::physical(materials[2].chain());
    const std::vector<uint32_t> want = {up, m0, m0, bp, m1, mat, m1, m1};
    CHECK(calls == want);
    CHECK_EQ(flushes, 5);

    // Disabled: nothing drawn.
    log.clear();
    list.disable();
    list.render(frame, View{}, Lighting{}, materials, std::span<const Mesh>(meshes, 2));
    CHECK(log.empty());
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

    // A drawable's content: the material in the top half and the mesh in the bottom, so content
    // words sort by material. Neither half spills into the other, and nothing else in the node
    // moves. It is the dispatch list's content word as it stands.
    scene::drawable::set(node, 0x1234, 0xABCD);
    CHECK_EQ(node.content, 0x1234ABCDu);
    CHECK_EQ(scene::drawable::material(node), 0x1234u);
    CHECK_EQ(scene::drawable::mesh(node), 0xABCDu);
    CHECK_EQ(node.content, DispatchList::content(0x1234, 0xABCD));
    CHECK(node.type == Node::Type::empty); // the type is the caller's to set
    scene::drawable::set(node, 0xFFFE, 0);
    CHECK_EQ(node.content, 0xFFFE0000u);
    CHECK_EQ(scene::drawable::material(node), 0xFFFEu);
    CHECK_EQ(scene::drawable::mesh(node), 0u);
    scene::drawable::set(node, 0, 0xFFFF);
    CHECK_EQ(node.content, 0x0000FFFFu);
    CHECK_EQ(scene::drawable::material(node), 0u);
    CHECK_EQ(scene::drawable::mesh(node), 0xFFFFu);
    scene::drawable::set(node, 0x10005, 0x20006); // too big: the extra bits are dropped
    CHECK_EQ(node.content, 0x00050006u);
    Node other;
    scene::drawable::set(other, 5, 0xFFFF);
    scene::drawable::set(node, 6, 0);
    CHECK(other.content < node.content);

    // Under an instance's material a drawable keeps its mesh; under none, its own material too.
    scene::drawable::set(node, 6, 0x0102);
    CHECK_EQ(scene::drawable::contentUnder(node, 9), 0x00090102u);
    CHECK_EQ(scene::drawable::contentUnder(node, scene::NO_MATERIAL), 0x00060102u);
    CHECK_EQ(scene::NO_MATERIAL, 0xFFFFu);

    // An instance's content: its material, or none, in the top half and its prefab's node in
    // the bottom.
    scene::instance::set(node, 0x0021, 0xBEEF);
    CHECK_EQ(node.content, 0x0021BEEFu);
    CHECK_EQ(scene::instance::material(node), 0x0021u);
    CHECK_EQ(scene::instance::prefab(node), 0xBEEFu);
    scene::instance::set(node, scene::NO_MATERIAL, 3);
    CHECK_EQ(node.content, 0xFFFF0003u);
    CHECK_EQ(scene::instance::material(node), scene::NO_MATERIAL);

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

// The table io/embed.inc writes, as EmbeddedFiles reads it: whole names, the bytes in place.
void testEmbeddedFiles()
{
    alignas(16) static const uint8_t a[32] = {1, 2, 3};
    alignas(16) static const uint8_t b[16] = {4};
    const eg::io::EmbeddedFiles::Entry table[] = {{"a.ems", a, a + 32}, {"b.esc", b, b + 5}};
    eg::io::EmbeddedFiles files(table);
    std::span<const uint8_t> got = files.read("a.ems");
    CHECK(got.data() == a);
    CHECK_EQ(got.size(), 32);
    got = files.read("b.esc");
    CHECK(got.data() == b);
    CHECK_EQ(got.size(), 5);
    CHECK(files.read("c.ems").empty());
    CHECK(files.read("a").empty());
    CHECK(files.read("a.ems2").empty());
    // three words, as eg_embed writes them
    CHECK_EQ(sizeof(eg::io::EmbeddedFiles::Entry), 3 * sizeof(void *));
}

int main()
{
    testGSEncoders();
    testTextureEncoders();
    testTexture();
    testMeshHeader();
    testPrivilegedEncoders();
    testGIF();
    testVIF();
    testDMA();
    testPacket();
    testSurface();
    testMemoryManager();
    testDisplaySurfaces();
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
    testClippingReach();
    testChessboardConstants();
    testChessboardModel();
    testWaterConstants();
    testWaterModel();
    testCamera();
    testTransform();
    testSphere();
    testFrustum();
    testSceneNode();
    testControllerSticks();
    testShaderUpload();
    testDispatchList();
    testEmbeddedFiles();
    std::printf("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
