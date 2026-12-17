// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#pragma once

#include "core/debug.h"
#include "graphics/foundry.h"
#include "graphics/hw.h"
#include "graphics/memory_manager.h"
#include "graphics/packet_buffer.h"

#include <cstddef>
#include <cstdint>

namespace eg::graphics {

// The header of a .etx file: the texture format the Godot project exports (tools/godot, the
// addons/endgame plugin) and tools/png2gs.py writes, whose docstring is the reference. 32 bytes,
// little endian, then the texels as GS IMAGE packets and, for an indexed texture, the CLUT as one
// more. Nothing in the file says where in GS memory the texture goes ([t103]): the MemoryManager
// decides that when the file is loaded, and GsTexture writes the registers that depend on it.
struct GsTextureHeader final
{
    char magic[4];    // "GSTX"
    uint16_t version; // 2
    uint16_t width;   // texels
    uint16_t height;
    uint8_t psm;          // PSMCT32, PSMCT24, PSMCT16, PSMT8 or PSMT4
    uint8_t cpsm;         // the CLUT's storage mode (PSMCT32), 0xFF when there is none
    uint16_t tbw;         // texture buffer width in 64-texel units
    uint16_t pages;       // GS pages the texels take
    uint32_t texelQwords; // the texels: IMAGE GIFtags and their data, straight after the header
    uint32_t clutQwords;  // the CLUT after them: one IMAGE GIFtag and its data; 0 without a CLUT
    uint64_t reserved;    // 0
};
static_assert(
    sizeof(GsTextureHeader) == 32,
    "the .etx header is 32 bytes");
constexpr bool gstHeaderLayoutIsPng2gs = offsetof(GsTextureHeader, psm) == 10 && offsetof(GsTextureHeader, tbw) == 12 &&
                                         offsetof(GsTextureHeader, pages) == 14 &&
                                         offsetof(GsTextureHeader, texelQwords) == 16 &&
                                         offsetof(GsTextureHeader, clutQwords) == 20;
static_assert(
    gstHeaderLayoutIsPng2gs,
    "the .etx header layout is png2gs.py's <4sHHHBBHHIIQ");

constexpr uint16_t GS_TEXTURE_VERSION = 2;
constexpr uint8_t GS_TEXTURE_NO_CLUT = 0xFF;

// Checks a header: stops on one this code does not read.
void checkHeader(const GsTextureHeader &header);

// The qwords of the chain writeUploadChain() writes for a file: a transfer's registers behind a
// tag (6) for the texels and again for the CLUT, a tag for every IMAGE packet of the file, and
// TEXFLUSH behind the last tag (3). Walks the file's GIFtags and stops on anything but IMAGE
// packets that fill the lengths the header gives.
uint32_t uploadChainQwords(
    const GsTextureHeader &header,
    const void *file);

// Writes the DMA chain that uploads a texture to where it has been put: tbp for the texels, cbp
// for the CLUT, both in 64-word blocks. What the GS receives is
//
//   BITBLTBUF, TRXPOS, TRXREG, TRXDIR   written here, with tbp
//   the texels' IMAGE packets           where they lie in the file, behind ref tags
//   BITBLTBUF, TRXPOS, TRXREG, TRXDIR   written here, with cbp     } with a CLUT
//   the CLUT's IMAGE packet             in the file                }
//   TEXFLUSH                            the only GIFtag with EOP, so no other path cuts in
//
// Every tag's upper half is [NOP][DIRECT n] for the n qwords the tag brings, so the chain goes
// over PATH2 as it is, and over PATH3 too, where the upper halves are not sent
// (Foundry::sendChain()). file is the whole .etx file, qword aligned.
void writeUploadChain(
    Packet &chain,
    const GsTextureHeader &header,
    const void *file,
    uint32_t tbp,
    uint32_t cbp);

// A .etx file in memory, qword aligned (the samples embed them with .incbin behind an aligned
// label), and its place in GS memory, which it takes from the MemoryManager and hands back when it
// is destroyed. Checks the header, and builds the chain that uploads it there and its TEX0. The
// file has to stay where it is for as long as the texture may be uploaded: the chain points at it.
class GsTexture
{
public:
    GsTexture(
        const void *file,
        MemoryManager &memory);

    const GsTextureHeader &header() const { return m_header; }
    uint32_t width() const { return m_header.width; }
    uint32_t height() const { return m_header.height; }
    uint32_t psm() const { return m_header.psm; }
    bool hasClut() const { return m_header.cpsm != GS_TEXTURE_NO_CLUT; }

    // Where it is in GS memory.
    const TextureMemory &memory() const { return m_memory; }

    // TEX0 with the texture function, the use of texel alpha and the CLUT load behaviour given.
    uint64_t tex0(
        gs::Tfx tfx,
        bool tcc,
        uint32_t cld) const
    {
        return gs::tex0(
            m_memory.tbp(), m_header.tbw, m_header.psm, gs::sizeLog2(m_header.width), gs::sizeLog2(m_header.height),
            tcc, tfx, hasClut() ? m_memory.cbp() : 0, gs::PSMCT32, false, 0, cld);
    }

    // TEX0 as most draws want it: texel alpha used (TCC=1), MODULATE, and the CLUT loaded (CLD=1).
    uint64_t tex0() const { return tex0(gs::Tfx::modulate, true, hasClut() ? 1 : 0); }

    // The chain writeUploadChain() made for it.
    const Packet &uploadChain() const { return m_chain.packet(); }

    // Sends the chain to the GS over the given path and waits for it. It ends with TEXFLUSH, so
    // afterwards TEX0 may name the texture (GS p.63).
    void upload(
        Foundry &foundry,
        Path path) const
    {
        foundry.sendChain(m_chain.packet(), path);
    }

private:
    GsTextureHeader m_header;
    TextureMemory m_memory;
    PacketBuffer m_chain;
};

} // namespace eg::graphics
