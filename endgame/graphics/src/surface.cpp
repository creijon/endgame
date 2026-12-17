// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "graphics/surface.h"

#include "core/debug.h"

namespace eg::graphics {

namespace {

// The GS manual's own example of a dither matrix (GS p.70).
constexpr int8_t DITHER[4][4] = {{-4, 2, -3, 3}, {0, -2, 1, -1}, {-3, 3, -4, 2}, {1, -1, 0, -2}};

// Context 2 pointed at a colour surface, with the surface's corner at the origin of primitive
// space and nothing read from or written to a Z buffer: ZTE off is not allowed, so the test is
// ALWAYS with ZMSK set (GS p.68), and ZBUF names no buffer of ours, only a format of FRAME's group.
void writeTarget(
    Packet &p,
    const Surface &target)
{
    EG_ASSERT(!target.isDepth());
    p.ad(gs::FRAME_2, target.frame());
    p.ad(gs::ZBUF_2, gs::zbuf(0, target.psm() == gs::PSMCT16 ? gs::PSMZ16 : gs::PSMZ16S, true));
    p.ad(gs::XYOFFSET_2, gs::xyoffset(0, 0));
    p.ad(gs::SCISSOR_2, target.scissor());
    p.ad(gs::TEST_2, gs::depthTest(gs::ZTest::always));
}

} // namespace

void writeEnvironment(
    Packet &p,
    const Surface &colour,
    const Surface &depth)
{
    EG_ASSERT(drawsWith(colour, depth));
    const uint32_t originX = 2048 - colour.extent().width / 2;
    const uint32_t originY = 2048 - colour.extent().height / 2;
    p.gifTag(gif::adTag(ENVIRONMENT_QWORDS - 1));
    p.ad(gs::FRAME_1, colour.frame());
    p.ad(gs::ZBUF_1, depth.zbuf(false));
    p.ad(gs::XYOFFSET_1, gs::xyoffset(originX << 4, originY << 4));
    p.ad(gs::SCISSOR_1, colour.scissor());
    p.ad(gs::PRMODECONT, gs::prmodecont(true));
    p.ad(gs::COLCLAMP, gs::colclamp(true));
    p.ad(gs::DTHE, gs::dthe(false)); // must be off for a 32-bit frame buffer (GS p.105)
    p.ad(gs::FBA_1, gs::fba(false));
    p.ad(gs::TEST_1, gs::depthTest(gs::ZTest::gequal));
}

void writeCopy(
    Packet &p,
    const Surface &source,
    const Surface &target)
{
    const uint32_t width = target.extent().width;
    const uint32_t height = target.extent().height;
    EG_ASSERT(source.extent().width == width && source.extent().height == height);
    const bool dither = target.bits() == 16 && source.bits() > 16;

    p.gifTag(gif::adTag(copyQwords(target.extent()) - 1));
    writeTarget(p, target);
    p.ad(gs::FBA_2, gs::fba(false));

    // The source as a texture: DECAL without the texel's alpha, so a pixel is the texel and
    // nothing else, the nearest texel, and no mipmap (LCM 1 with K 0 is level 0 whatever Q is).
    p.ad(gs::TEX0_2, source.tex0(gs::Tfx::decal, false));
    p.ad(gs::TEX1_2, gs::tex1(true, 0, gs::Filter::nearest, 0, false, 0, 0));
    p.ad(gs::CLAMP_2, gs::clamp(gs::Wrap::clamp, gs::Wrap::clamp));

    p.ad(gs::DIMX, gs::dimx(DITHER));
    p.ad(gs::DTHE, gs::dthe(dither));
    p.ad(gs::COLCLAMP, gs::colclamp(true));
    p.ad(gs::PRMODECONT, gs::prmodecont(true));
    // The source may have just been drawn into: the texture page buffer may hold what it was (GS p.51).
    p.ad(gs::TEXFLUSH, gs::texflush());

    // Sprites with texel coordinates (FST), in context 2 (CTXT). A pixel's centre is at its number
    // and a texel's at its number and a half, so UV is XY and a half for one texel to a pixel.
    p.ad(gs::PRIM, gs::prim(gs::Prim::sprite, false, true, false, false, false, true, true));
    p.ad(gs::RGBAQ, gs::rgbaq(0x80, 0x80, 0x80, 0x80));
    for (uint32_t x = 0; x < width; x += COPY_STRIP_WIDTH)
    {
        const uint32_t x1 = x + COPY_STRIP_WIDTH < width ? x + COPY_STRIP_WIDTH : width;
        p.ad(gs::UV, gs::uv((x << 4) + 8, 8));
        p.ad(gs::XYZ2, gs::xyz(x << 4, 0, 0));
        p.ad(gs::UV, gs::uv((x1 << 4) + 8, (height << 4) + 8));
        p.ad(gs::XYZ2, gs::xyz(x1 << 4, height << 4, 0));
    }

    p.ad(gs::DTHE, gs::dthe(false));
}

void writeClear(
    Packet &p,
    const Surface &target)
{
    p.gifTag(gif::adTag(CLEAR_QWORDS - 1));
    writeTarget(p, target);
    p.ad(gs::FBA_2, gs::fba(false));
    p.ad(gs::DTHE, gs::dthe(false));
    p.ad(gs::COLCLAMP, gs::colclamp(true));
    p.ad(gs::PRMODECONT, gs::prmodecont(true));
    p.ad(gs::PRIM, gs::prim(gs::Prim::sprite, false, false, false, false, false, false, true));
    p.ad(gs::RGBAQ, gs::rgbaq(0, 0, 0, 0x80));
    p.ad(gs::XYZ2, gs::xyz(0, 0, 0));
    p.ad(gs::XYZ2, gs::xyz(target.extent().width << 4, target.extent().height << 4, 0));
}

} // namespace eg::graphics
