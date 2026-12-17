// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "graphics/gs_layout.h"

namespace eg::graphics {

namespace {

// The GS manual's own example of a dither matrix (GS p.70).
constexpr int8_t DITHER[4][4] = {{-4, 2, -3, 3}, {0, -2, 1, -1}, {-3, 3, -4, 2}, {1, -1, 0, -2}};

// A texture's TW and TH: the power of two that holds that many texels.
constexpr uint32_t log2Ceil(uint32_t value)
{
    uint32_t bits = 0;
    while ((1u << bits) < value)
        ++bits;
    return bits;
}

// Context 2 pointed at the front buffer, with the window's corner at the origin of primitive space
// and nothing read from or written to the Z buffer: ZTE off is not allowed, so the test is ALWAYS
// with ZMSK set (GS p.68).
void frontBufferTarget(
    Packet &p,
    const GsLayout &layout)
{
    p.ad(gs::FRAME_2, gs::frame(layout.front.page, layout.width64, layout.front.psm));
    p.ad(gs::ZBUF_2, gs::zbuf(layout.depth.page, layout.depth.psm, true));
    p.ad(gs::XYOFFSET_2, gs::xyoffset(0, 0));
    p.ad(gs::SCISSOR_2, gs::scissor(0, layout.extent.width - 1, 0, layout.extent.height - 1));
    p.ad(gs::TEST_2, gs::depthTest(gs::ZTest::always));
}

} // namespace

void writeEnvironment(
    Packet &p,
    const GsLayout &layout)
{
    const uint32_t originX = 2048 - layout.extent.width / 2;
    const uint32_t originY = 2048 - layout.extent.height / 2;
    p.gifTag(gif::adTag(ENVIRONMENT_QWORDS - 1));
    p.ad(gs::FRAME_1, gs::frame(layout.back.page, layout.width64, layout.back.psm));
    p.ad(gs::ZBUF_1, gs::zbuf(layout.depth.page, layout.depth.psm, false));
    p.ad(gs::XYOFFSET_1, gs::xyoffset(originX << 4, originY << 4));
    p.ad(gs::SCISSOR_1, gs::scissor(0, layout.extent.width - 1, 0, layout.extent.height - 1));
    p.ad(gs::PRMODECONT, gs::prmodecont(true));
    p.ad(gs::COLCLAMP, gs::colclamp(true));
    p.ad(gs::DTHE, gs::dthe(false)); // must be off for a 32-bit frame buffer (GS p.105)
    p.ad(gs::FBA_1, gs::fba(false));
    p.ad(gs::TEST_1, gs::depthTest(gs::ZTest::gequal));
}

void writeCopy(
    Packet &p,
    const GsLayout &layout)
{
    const uint32_t width = layout.extent.width;
    const uint32_t height = layout.extent.height;

    p.gifTag(gif::adTag(copyQwords(layout) - 1));
    frontBufferTarget(p, layout);
    p.ad(gs::FBA_2, gs::fba(false));

    // The back buffer as a texture: DECAL without the texel's alpha, so a pixel is the texel and
    // nothing else, the nearest texel, and no mipmap (LCM 1 with K 0 is level 0 whatever Q is).
    const uint64_t backAsTexture = gs::tex0(
        layout.back.page * BLOCKS_PER_PAGE, layout.width64, layout.back.psm, log2Ceil(width), log2Ceil(height), false,
        gs::Tfx::decal, 0, 0, false, 0, 0);
    p.ad(gs::TEX0_2, backAsTexture);
    p.ad(gs::TEX1_2, gs::tex1(true, 0, gs::Filter::nearest, 0, false, 0, 0));
    p.ad(gs::CLAMP_2, gs::clamp(gs::Wrap::clamp, gs::Wrap::clamp));

    p.ad(gs::DIMX, gs::dimx(DITHER));
    p.ad(gs::DTHE, gs::dthe(true));
    p.ad(gs::COLCLAMP, gs::colclamp(true));
    p.ad(gs::PRMODECONT, gs::prmodecont(true));
    // The back buffer has just been drawn into: the texture page buffer may hold what it was (GS p.51).
    p.ad(gs::TEXFLUSH, gs::texflush());

    // Sprites with texel coordinates (FST), in context 2 (CTXT). A pixel's centre is at its number
    // and a texel's at its number and a half, so UV is XY and a half for one texel to a pixel.
    p.ad(gs::PRIM, gs::prim(gs::Prim::sprite, false, true, false, false, false, true, true));
    p.ad(gs::RGBAQ, gs::rgbaq(0x80, 0x80, 0x80, 0x80));
    for (uint32_t x = 0; x < width; x += COPY_STRIP_WIDTH)
    {
        const uint32_t x1 = x + COPY_STRIP_WIDTH;
        p.ad(gs::UV, gs::uv((x << 4) + 8, 8));
        p.ad(gs::XYZ2, gs::xyz(x << 4, 0, 0));
        p.ad(gs::UV, gs::uv((x1 << 4) + 8, (height << 4) + 8));
        p.ad(gs::XYZ2, gs::xyz(x1 << 4, height << 4, 0));
    }

    p.ad(gs::DTHE, gs::dthe(false));
}

void writeFrontClear(
    Packet &p,
    const GsLayout &layout)
{
    p.gifTag(gif::adTag(FRONT_CLEAR_QWORDS - 1));
    frontBufferTarget(p, layout);
    p.ad(gs::FBA_2, gs::fba(false));
    p.ad(gs::DTHE, gs::dthe(false));
    p.ad(gs::COLCLAMP, gs::colclamp(true));
    p.ad(gs::PRMODECONT, gs::prmodecont(true));
    p.ad(gs::PRIM, gs::prim(gs::Prim::sprite, false, false, false, false, false, false, true));
    p.ad(gs::RGBAQ, gs::rgbaq(0, 0, 0, 0x80));
    p.ad(gs::XYZ2, gs::xyz(0, 0, 0));
    p.ad(gs::XYZ2, gs::xyz(layout.extent.width << 4, layout.extent.height << 4, 0));
}

} // namespace eg::graphics
