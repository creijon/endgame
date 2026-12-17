// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// What an application chooses about its display ([t102]), the three surfaces that choice comes to,
// and the registers that put the front one on the screen:
//   back   PSMCT32   what a frame is drawn into, with 8 bits of alpha to blend against
//   front  PSMCT16S  what the screen shows: the back buffer is copied into it, dithered, once the
//                    frame is drawn
//   depth  PSMZ32 or PSMZ16S
// All three are one size: 640 or 512 pixels wide, and as many lines as the video standard shows.
// They are the first surfaces taken from the MemoryManager, so they sit at the top of GS memory
// and the pages below them are the textures'.

#pragma once

#include "graphics/foundry.h"
#include "graphics/memory_manager.h"

#include <cstdint>

namespace eg::graphics {

// app::Config reads one from JSON (app/config.h).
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
constexpr float depthMaxFor(uint32_t depthPsm) { return gs::bufferBits(depthPsm) == 16 ? DEPTH_MAX_16 : DEPTH_MAX_32; }

struct DisplaySurfaces final
{
    SurfacePtr back;
    SurfacePtr front;
    SurfacePtr depth;
};

// Takes the three from the MemoryManager, in that order. The front buffer is PSMCT16S and not
// PSMCT16 because it has to share a Z format group with the back buffer (GS p.26).
DisplaySurfaces allocateDisplaySurfaces(
    MemoryManager &memory,
    const DisplayConfig &config);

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
inline DisplayRegisters displayRegisters(
    const DisplayConfig &config,
    const Surface &front)
{
    const bool pal = config.standard == VideoStandard::pal;
    const uint32_t dx = pal ? 656 : 636;
    const uint32_t dy = pal ? 72 : 34;
    const Extent extent = front.extent();
    const uint32_t magh = 2560 / extent.width - 1;
    return {front.dispfb(), gs::priv::display(dx, dy, magh, 0, extent.width * (magh + 1) - 1, extent.height - 1)};
}

} // namespace eg::graphics
