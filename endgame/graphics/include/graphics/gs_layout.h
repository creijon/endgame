// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// The GS's 4 MB of memory as a project uses it ([t102]), from its first page:
//   back   PSMCT32   what a frame is drawn into, with 8 bits of alpha to blend against
//   front  PSMCT16S  what the screen shows: the back buffer is copied into it, dithered, once the
//                    frame is drawn
//   depth  PSMZ32 or PSMZ16S
// and the pages after those are for textures. All three buffers are one size: 640 or 512 pixels
// wide, and as many lines as the video standard shows.
//
// Everything here follows from a DisplayConfig by arithmetic and touches no hardware, so the host
// tests read it: the layout, the display registers, and the GS packets the Presenter sends.

#pragma once

#include "graphics/hw.h"
#include "graphics/packet.h"

#include <cstdint>

namespace eg::graphics {

enum class VideoStandard
{
    ntsc, // 480 lines, 60 Hz fields
    pal   // 512 lines, 50 Hz fields
};

struct Extent
{
    uint32_t width;
    uint32_t height;
};

// What an application chooses about its display. app::Config reads one from JSON (app/config.h).
struct DisplayConfig final
{
    VideoStandard standard = VideoStandard::pal;
    uint32_t width = 640;    // of the buffers, in pixels: 640 or 512
    uint32_t depthBits = 32; // of the Z buffer: 32 or 16
};

constexpr bool valid(const DisplayConfig &config)
{
    return (config.width == 640 || config.width == 512) && (config.depthBits == 32 || config.depthBits == 16);
}

// The size of the buffers: the width asked for, and every line the standard shows.
constexpr Extent extentFor(const DisplayConfig &config)
{
    return {config.width, config.standard == VideoStandard::pal ? 512u : 480u};
}

// The largest Z a vertex should carry, which is what the near plane maps to (gsViewport() in
// core/math.h). 2^24 for a 32-bit Z buffer: exact in a float, and VU1's arithmetic has no more
// bits than that. A 16-bit buffer holds no more than 65535.
constexpr float DEPTH_MAX_32 = 16777216.0f;
constexpr float DEPTH_MAX_16 = 65535.0f;

constexpr uint32_t GS_PAGES = 512;       // 4 MB in 8 KB pages
constexpr uint32_t BLOCKS_PER_PAGE = 32; // TEX0.TBP0 counts 64-word blocks, FRAME.FBP pages

// A buffer in GS memory.
struct GsBuffer final
{
    uint32_t page;  // its first page: FBP, ZBP
    uint32_t pages; // how many it takes
    uint32_t psm;   // its storage mode

    constexpr uint32_t end() const { return page + pages; }
};

struct GsLayout final
{
    Extent extent;         // of all three buffers
    uint32_t width64;      // their width in 64-pixel units: FBW, and TBW when one is read as a texture
    GsBuffer back;         // PSMCT32
    GsBuffer front;        // PSMCT16S
    GsBuffer depth;        // PSMZ32 or PSMZ16S
    uint32_t texturePage;  // the first page free for textures
    uint32_t texturePages; // and how many there are, to the end of memory
    float depthMax;        // DEPTH_MAX_32 or DEPTH_MAX_16
};

// The pages a buffer takes. A page is 64 pixels wide, and 32 lines high at 32 bits a pixel or 64
// at 16 (GS p.162-169). A buffer is whole pages: the blocks inside a page are not in line order,
// so the lines left over at the bottom still take a full row of them.
constexpr uint32_t bufferPages(
    Extent extent,
    uint32_t bitsPerPixel)
{
    const uint32_t pageLines = bitsPerPixel == 16 ? 64 : 32;
    return (extent.width / 64) * ((extent.height + pageLines - 1) / pageLines);
}

// The front buffer is PSMCT16S and not PSMCT16 because it has to share a Z format group with the
// back buffer (GS p.26): PSMCT32 and PSMCT16S go with PSMZ32 and PSMZ16S, PSMCT16 with PSMZ16 alone.
constexpr GsLayout makeGsLayout(const DisplayConfig &config)
{
    const Extent extent = extentFor(config);
    const bool depth16 = config.depthBits == 16;

    GsLayout layout{};
    layout.extent = extent;
    layout.width64 = extent.width / 64;
    layout.back = {0, bufferPages(extent, 32), gs::PSMCT32};
    layout.front = {layout.back.end(), bufferPages(extent, 16), gs::PSMCT16S};
    layout.depth = {layout.front.end(), bufferPages(extent, config.depthBits), depth16 ? gs::PSMZ16S : gs::PSMZ32};
    layout.texturePage = layout.depth.end();
    layout.texturePages = GS_PAGES - layout.texturePage;
    layout.depthMax = depth16 ? DEPTH_MAX_16 : DEPTH_MAX_32;
    return layout;
}

// The read circuit's two registers: DISPFB says where the front buffer is, DISPLAY where on the
// screen it goes. Neither changes while the program runs.
struct DisplayRegisters final
{
    uint64_t dispfb;
    uint64_t display;
};

// The picture is 2560 video clocks wide whatever the buffer's width: MAGH + 1 is how many clocks a
// pixel takes, 4 at 640 and 5 at 512 (GS p.86). DX and DY are where the picture starts, in clocks
// and lines: the values homebrew libraries use, not from the manual. NTSC's 34 is the 50 they give
// a 448-line picture, moved up by the 16 lines that 480 adds above it.
constexpr DisplayRegisters displayRegisters(
    const DisplayConfig &config,
    const GsLayout &layout)
{
    const bool pal = config.standard == VideoStandard::pal;
    const uint32_t dx = pal ? 656 : 636;
    const uint32_t dy = pal ? 72 : 34;
    const uint32_t magh = 2560 / layout.extent.width - 1;
    return {
        gs::priv::dispfb(layout.front.page, layout.width64, layout.front.psm),
        gs::priv::display(dx, dy, magh, 0, layout.extent.width * (magh + 1) - 1, layout.extent.height - 1)};
}

// The GS packets that follow from the layout. Each is register writes behind one GIFtag, and the
// count beside it is how many qwords it comes to.

// Points drawing context 1 at the back buffer, for the frame about to be drawn: FRAME, ZBUF,
// XYOFFSET, SCISSOR, PRMODECONT, COLCLAMP, DTHE, FBA and the default depth test. XYOFFSET puts the
// middle of the buffer at 2048, 2048 in primitive space.
constexpr uint32_t ENVIRONMENT_QWORDS = 10;
void writeEnvironment(
    Packet &packet,
    const GsLayout &layout);

// Copies the back buffer into the front buffer: the back buffer is a texture, drawn one texel to a
// pixel with dithering on, which is how 32 bits become 16 (GS p.70). It goes as sprites 32 pixels
// wide, edge to edge, because the GS draws along a line and a wide sprite keeps crossing pages
// (GSS p.6-7).
//
// It is drawn in context 2, so context 1 is as the renderer left it, textures and all. It leaves
// context 2's FRAME, ZBUF, XYOFFSET, SCISSOR, TEST, FBA, TEX0, TEX1 and CLAMP changed, and DIMX; a
// renderer that draws in context 2 sets those for each frame.
constexpr uint32_t COPY_STRIP_WIDTH = 32;
constexpr uint32_t copyQwords(const GsLayout &layout) { return 18 + 4 * (layout.extent.width / COPY_STRIP_WIDTH); }
void writeCopy(
    Packet &packet,
    const GsLayout &layout);

// Fills the front buffer with black, for the time before the first frame has been copied into it.
// Context 2 again.
constexpr uint32_t FRONT_CLEAR_QWORDS = 14;
void writeFrontClear(
    Packet &packet,
    const GsLayout &layout);

} // namespace eg::graphics
