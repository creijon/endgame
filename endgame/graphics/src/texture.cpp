// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "eg/graphics/texture.h"

#include <cstdio>

namespace eg::graphics {

void GsTexture::upload(
    Foundry &foundry,
    Path path) const
{
    foundry.sendGS(packet(), packetQwords(), path);
    std::printf(
        "texture: %ux%u psm 0x%02x at page %u%s, %u qwords sent over %s\n", (unsigned)width(), (unsigned)height(),
        (unsigned)psm(), (unsigned)(m_header.tbp / 32), hasClut() ? " with CLUT" : "", (unsigned)packetQwords(),
        path == Path::gif ? "PATH3" : "PATH2");
}

} // namespace eg::graphics
