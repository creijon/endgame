// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "graphics/texture.h"

#include <cstdio>
#include <cstring>

namespace eg::graphics {

namespace {

GsTextureHeader readHeader(const void *file)
{
    EG_ASSERT((reinterpret_cast<uintptr_t>(file) & 15) == 0);
    GsTextureHeader header;
    std::memcpy(&header, file, sizeof header);
    checkHeader(header);
    return header;
}

const Qword *texelsOf(const void *file)
{
    return static_cast<const Qword *>(file) + sizeof(GsTextureHeader) / sizeof(Qword);
}

// One IMAGE packet of the file: its qwords, GIFtag included.
uint32_t imageQwords(
    const Qword *packet,
    const Qword *end)
{
    const uint32_t qwords = 1 + (uint32_t)(packet->lo & 0x7FFF); // NLOOP
    EG_ASSERT((packet->lo >> 58 & 3) == (uint64_t)gif::Flg::image);
    EG_ASSERT((packet->lo >> 15 & 1) == 0); // no EOP: the upload ends with TEXFLUSH's
    EG_ASSERT(qwords > 1 && packet + qwords <= end);
    return qwords;
}

uint32_t imagePackets(
    const Qword *begin,
    const Qword *end)
{
    uint32_t count = 0;
    for (; begin < end; begin += imageQwords(begin, end))
        ++count;
    return count;
}

// The four registers of a host-to-local transfer, behind a tag of their own (GS p.76).
void writeTransfer(
    Packet &chain,
    uint32_t dbp,
    uint32_t dbw,
    uint32_t dpsm,
    uint32_t width,
    uint32_t height)
{
    chain.qword(dma::tag(5, dma::Id::cnt), dword(vif::nop(), vif::direct(5)));
    chain.gifTag(gif::adTag(4, false));
    chain.ad(gs::BITBLTBUF, gs::bitbltbuf(0, 0, 0, dbp, dbw, dpsm));
    chain.ad(gs::TRXPOS, gs::trxpos(0, 0, 0, 0));
    chain.ad(gs::TRXREG, gs::trxreg(width, height));
    chain.ad(gs::TRXDIR, gs::trxdir(gs::TrxDir::hostToLocal));
}

// The IMAGE packets of the file from one qword to another, one ref tag each.
void writeImages(
    Packet &chain,
    const Qword *begin,
    const Qword *end)
{
    while (begin < end)
    {
        const uint32_t qwords = imageQwords(begin, end);
        chain.qword(dma::tag(qwords, dma::Id::ref, mem::physical(begin)), dword(vif::nop(), vif::direct(qwords)));
        begin += qwords;
    }
}

} // namespace

void checkHeader(const GsTextureHeader &header)
{
    EG_ASSERT(std::memcmp(header.magic, "GSTX", 4) == 0);
    EG_ASSERT(header.version == GS_TEXTURE_VERSION); // version 1 files carried their addresses: export again
    EG_ASSERT(header.width >= 1 && header.width <= 1024 && header.height >= 1 && header.height <= 1024);
    EG_ASSERT(header.tbw >= 1 && header.tbw * 64u >= header.width);
    EG_ASSERT(header.pages > 0 && header.pages < GS_PAGES && header.texelQwords > 1);
    const bool indexed = header.psm == gs::PSMT8 || header.psm == gs::PSMT4;
    EG_ASSERT(indexed == (header.clutQwords != 0));
    EG_ASSERT(header.cpsm == (indexed ? (uint8_t)gs::PSMCT32 : GS_TEXTURE_NO_CLUT));
}

uint32_t uploadChainQwords(
    const GsTextureHeader &header,
    const void *file)
{
    const Qword *texels = texelsOf(file);
    const Qword *clut = texels + header.texelQwords;
    uint32_t qwords = 6 + imagePackets(texels, clut) + 3;
    if (header.clutQwords != 0)
        qwords += 6 + imagePackets(clut, clut + header.clutQwords);
    return qwords;
}

void writeUploadChain(
    Packet &chain,
    const GsTextureHeader &header,
    const void *file,
    uint32_t tbp,
    uint32_t cbp)
{
    const Qword *texels = texelsOf(file);
    const Qword *clut = texels + header.texelQwords;

    writeTransfer(chain, tbp, header.tbw, header.psm, header.width, header.height);
    writeImages(chain, texels, clut);
    if (header.clutQwords != 0)
    {
        // 256 colours are a 16 by 16 image, 16 colours 8 by 2 (GS p.30).
        const bool wide = header.psm == gs::PSMT8;
        writeTransfer(chain, cbp, 1, header.cpsm, wide ? 16 : 8, wide ? 16 : 2);
        writeImages(chain, clut, clut + header.clutQwords);
    }
    chain.qword(dma::tag(2, dma::Id::end), dword(vif::nop(), vif::direct(2)));
    chain.gifTag(gif::adTag(1, true));
    chain.ad(gs::TEXFLUSH, gs::texflush());
}

GsTexture::GsTexture(
    const void *file,
    MemoryManager &memory)
    : m_header(readHeader(file))
    , m_memory(memory.allocateTexture(
          m_header.pages,
          m_header.cpsm != GS_TEXTURE_NO_CLUT))
    , m_chain(uploadChainQwords(
          m_header,
          file))
{
    if (!m_memory)
    {
        memory.print("texture");
        std::printf("texture: no room for %u pages\n", (unsigned)m_header.pages);
        EG_ASSERT(!"GS memory has no room for the texture");
    }
    writeUploadChain(m_chain.packet(), m_header, file, m_memory.tbp(), hasClut() ? m_memory.cbp() : 0);
    std::printf(
        "texture: %ux%u psm 0x%02x in pages %u to %u", (unsigned)width(), (unsigned)height(), (unsigned)psm(),
        (unsigned)m_memory.page(), (unsigned)(m_memory.page() + m_memory.pages() - 1));
    if (hasClut())
        std::printf(
            ", CLUT at block %u of page %u", (unsigned)(m_memory.cbp() % BLOCKS_PER_PAGE),
            (unsigned)(m_memory.cbp() / BLOCKS_PER_PAGE));
    std::printf("\n");
}

} // namespace eg::graphics
