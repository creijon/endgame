// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// A Surface is a rectangle of pixels in GS memory ([t102]): the front buffer, the back buffer, the
// Z buffer, or one drawn into off screen. It is whole pages, so it can be drawn into, and any
// surface can be read as a texture. The MemoryManager makes them (memory_manager.h).
//
// Everything here is arithmetic on a surface's place and shape and touches no hardware, so the
// host tests read it: the register values, and the GS packets that draw between surfaces.

#pragma once

#include "graphics/hw.h"
#include "graphics/packet.h"

#include <cstdint>

namespace eg::graphics {

struct Extent
{
    uint32_t width;
    uint32_t height;
};

constexpr uint32_t GS_PAGES = 512;       // 4 MB in 8 KB pages
constexpr uint32_t BLOCKS_PER_PAGE = 32; // TEX0.TBP0 counts 64-word blocks, FRAME.FBP pages

// The pages a buffer takes. A page is 64 pixels wide, and 32 lines high at 32 bits a pixel or 64
// at 16 (GS p.162-169). A buffer is whole pages: the blocks inside a page are not in line order,
// so the lines left over at the bottom still take a full row of them, and so do the pixels left
// over at the right.
constexpr uint32_t bufferPages(
    Extent extent,
    uint32_t bitsPerPixel)
{
    const uint32_t pageLines = bitsPerPixel == 16 ? 64 : 32;
    return ((extent.width + 63) / 64) * ((extent.height + pageLines - 1) / pageLines);
}

class Surface final
{
public:
    Extent extent() const { return m_extent; }
    uint32_t page() const { return m_page; }   // its first page: FBP, ZBP
    uint32_t pages() const { return m_pages; } // how many it takes
    uint32_t end() const { return m_page + m_pages; }
    uint32_t width64() const { return m_width64; } // its width in 64-pixel units: FBW, and TBW as a texture
    uint32_t psm() const { return m_psm; }
    bool isDepth() const { return gs::isDepthFormat(m_psm); }
    uint32_t bits() const { return gs::bufferBits(m_psm); }

    // FRAME, for drawing into it. Not for a Z surface.
    uint64_t frame(uint32_t mask = 0) const { return gs::frame(m_page, m_width64, m_psm, mask); }

    // ZBUF, for testing against it; masked, the test reads it and nothing is written. For a Z
    // surface alone.
    uint64_t zbuf(bool masked) const { return gs::zbuf(m_page, m_psm, masked); }

    // SCISSOR that lets every pixel of it be drawn.
    uint64_t scissor() const { return gs::scissor(0, m_extent.width - 1, 0, m_extent.height - 1); }

    // DISPFB, for showing it on the screen.
    uint64_t dispfb() const { return gs::priv::dispfb(m_page, m_width64, m_psm); }

    // TEX0, for reading it as a texture: one texel is one of its pixels, and the texture is the
    // power of two in each direction that holds them. tcc takes the alpha from its pixels too.
    uint64_t tex0(
        gs::Tfx tfx,
        bool tcc) const
    {
        return gs::tex0(
            m_page * BLOCKS_PER_PAGE, m_width64, m_psm, gs::sizeLog2(m_extent.width), gs::sizeLog2(m_extent.height),
            tcc, tfx, 0, 0, false, 0, 0);
    }

private:
    friend class MemoryManager;
    Surface() = default;

    Extent m_extent{};
    uint32_t m_page = 0;
    uint32_t m_pages = 0;
    uint32_t m_width64 = 0;
    uint32_t m_psm = 0;
};

// Whether a Z surface can be drawn with a colour surface: one buffer width, since ZBUF has none of
// its own and takes FRAME's, lines enough, and formats of one group.
inline bool drawsWith(
    const Surface &colour,
    const Surface &depth)
{
    return !colour.isDepth() && depth.isDepth() && colour.width64() == depth.width64() &&
           depth.extent().height >= colour.extent().height && gs::sameFormatGroup(colour.psm(), depth.psm());
}

// The GS packets that follow from surfaces. Each is register writes behind one GIFtag, and the
// count beside it is how many qwords it comes to.

// Points drawing context 1 at a colour surface and its Z surface, for the frame about to be drawn:
// FRAME, ZBUF, XYOFFSET, SCISSOR, PRMODECONT, COLCLAMP, DTHE, FBA and the default depth test.
// XYOFFSET puts the middle of the surface at 2048, 2048 in primitive space.
constexpr uint32_t ENVIRONMENT_QWORDS = 10;
void writeEnvironment(
    Packet &packet,
    const Surface &colour,
    const Surface &depth);

// Copies one surface into another of the same size: the source is a texture, drawn one texel to a
// pixel. Into a 16-bit surface from a deeper one it is dithered, which is how 32 bits become 16
// (GS p.70). It goes as sprites 32 pixels wide, edge to edge, because the GS draws along a line and
// a wide sprite keeps crossing pages (GSS p.6-7).
//
// It is drawn in context 2, so context 1 is as the renderer left it, textures and all. It leaves
// context 2's FRAME, ZBUF, XYOFFSET, SCISSOR, TEST, FBA, TEX0, TEX1 and CLAMP changed, and DIMX; a
// renderer that draws in context 2 sets those for each frame.
constexpr uint32_t COPY_STRIP_WIDTH = 32;
constexpr uint32_t copyQwords(Extent extent)
{
    return 18 + 4 * ((extent.width + COPY_STRIP_WIDTH - 1) / COPY_STRIP_WIDTH);
}
void writeCopy(
    Packet &packet,
    const Surface &source,
    const Surface &target);

// Fills a colour surface with black. Context 2 again.
constexpr uint32_t CLEAR_QWORDS = 14;
void writeClear(
    Packet &packet,
    const Surface &target);

} // namespace eg::graphics
