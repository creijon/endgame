// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#pragma once

#include "eg/core/debug.h"
#include "eg/graphics/foundry.h"
#include "eg/graphics/hw.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace eg::graphics {

// The header of a .gst file: the texture format the Godot project exports (tools/godot, the
// addons/endgame plugin) and tools/png2gs.py writes, whose docstring is the reference. 32 bytes,
// little endian, then one GS packet that uploads the texture and its CLUT to pages fixed when
// the file was made and ends with TEXFLUSH. Nothing is relocated at run time.
struct GsTextureHeader
{
    char magic[4];    // "GSTX"
    uint16_t version; // 1
    uint16_t width;   // texels
    uint16_t height;
    uint8_t psm;           // PSMCT32, PSMCT24, PSMCT16, PSMT8 or PSMT4
    uint8_t cpsm;          // the CLUT's storage mode (PSMCT32), 0xFF when there is none
    uint16_t tbp;          // texture base pointer in 64-word blocks (page * 32)
    uint16_t tbw;          // texture buffer width in 64-texel units
    uint16_t cbp;          // CLUT base pointer in 64-word blocks, 0 without a CLUT
    uint16_t packetOffset; // from the start of the file, in bytes
    uint32_t packetQwords; // length of the packet
    uint64_t tex0;         // ready to use: TCC=1, TFX modulate, CSM1, CSA 0, CLD=1 with a CLUT
};
static_assert(
    sizeof(GsTextureHeader) == 32,
    "the .gst header is 32 bytes");
constexpr bool gstHeaderLayoutIsPng2gs = offsetof(GsTextureHeader, psm) == 10 && offsetof(GsTextureHeader, tbp) == 12 &&
                                         offsetof(GsTextureHeader, packetQwords) == 20 &&
                                         offsetof(GsTextureHeader, tex0) == 24;
static_assert(
    gstHeaderLayoutIsPng2gs,
    "the .gst header layout is png2gs.py's <4sHHHBBHHHHIQ");

// A .gst file in memory, qword aligned (the samples embed them with .incbin behind an aligned
// label). Checks the header and hands out its fields and the packet; upload() sends the packet.
class GsTexture
{
public:
    explicit GsTexture(const void *file)
        : m_file(static_cast<const uint8_t *>(file))
    {
        EG_ASSERT((reinterpret_cast<uintptr_t>(file) & 15) == 0);
        std::memcpy(&m_header, file, sizeof m_header);
        EG_ASSERT(std::memcmp(m_header.magic, "GSTX", 4) == 0);
        EG_ASSERT(m_header.version == 1);
        EG_ASSERT(m_header.packetOffset % 16 == 0 && m_header.packetQwords > 0);
    }

    const GsTextureHeader &header() const { return m_header; }
    uint32_t width() const { return m_header.width; }
    uint32_t height() const { return m_header.height; }
    uint32_t psm() const { return m_header.psm; }
    bool hasClut() const { return m_header.cpsm != 0xFF; }

    // TEX0 as the file has it: texel alpha used (TCC=1), MODULATE, and the CLUT loaded (CLD=1).
    uint64_t tex0() const { return m_header.tex0; }

    // The file's TEX0 with the texture function, the use of texel alpha and the CLUT load
    // behaviour replaced.
    uint64_t tex0(
        gs::Tfx tfx,
        bool tcc,
        uint32_t cld) const
    {
        constexpr uint64_t replaced = (uint64_t)1 << 34 | (uint64_t)3 << 35 | (uint64_t)7 << 61;
        return (m_header.tex0 & ~replaced) | (uint64_t)tcc << 34 | (uint64_t)tfx << 35 | (uint64_t)(cld & 7) << 61;
    }

    const Qword *packet() const { return reinterpret_cast<const Qword *>(m_file + m_header.packetOffset); }
    uint32_t packetQwords() const { return m_header.packetQwords; }

    // Sends the upload packet to the GS over the given path and waits for it. The packet ends
    // with TEXFLUSH, so afterwards TEX0 may name the texture (GS p.63).
    void upload(
        Foundry &foundry,
        Path path) const;

private:
    const uint8_t *m_file;
    GsTextureHeader m_header;
};

} // namespace eg::graphics
