// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "graphics/display.h"

#include "core/debug.h"

namespace eg::graphics {

DisplaySurfaces allocateDisplaySurfaces(
    MemoryManager &memory,
    const DisplayConfig &config)
{
    EG_ASSERT(valid(config));
    const Extent extent = extentFor(config);
    DisplaySurfaces surfaces;
    surfaces.back = memory.allocateSurface(extent, gs::PSMCT32);
    surfaces.front = memory.allocateSurface(extent, gs::PSMCT16S);
    surfaces.depth = memory.allocateSurface(extent, config.depthBits == 16 ? gs::PSMZ16S : gs::PSMZ32);
    EG_ASSERT(surfaces.back && surfaces.front && surfaces.depth);
    return surfaces;
}

} // namespace eg::graphics
