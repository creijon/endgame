// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "graphics/foundry.h"

#include "core/debug.h"
#include "graphics/dma.h"
#include "graphics/packet_buffer.h"

#include <kernel.h>

#include <cstdio>

namespace eg::graphics {

namespace {

// Arguments to the SetGsCrt syscall: interlace flag, the kernel's video standard code, and
// FFMD (0 = FIELD mode, 1 = FRAME mode).
constexpr int16_t CRT_INTERLACED = 1;
constexpr int16_t CRT_NTSC = 2;
constexpr int16_t CRT_PAL = 3;
constexpr int16_t CRT_FIELD = 0;

// QWC and DIRECT's count are 16 bits (0 meaning 65536 for DIRECT, nothing for QWC).
constexpr uint32_t MAX_PIECE_QWORDS = 65535;

// Qwords a GIFtag and its data occupy (EE p.149): PACKED carries NREG x NLOOP qwords, REGLIST
// NREG x NLOOP dwords rounded up to a qword, IMAGE NLOOP qwords. NREG 0 means 16.
uint32_t gsPacketQwords(const Qword &tag)
{
    const uint32_t nloop = (uint32_t)(tag.lo & 0x7FFF);
    const uint32_t flg = (uint32_t)(tag.lo >> 58) & 3;
    uint32_t nreg = (uint32_t)(tag.lo >> 60) & 0xF;
    if (nreg == 0)
        nreg = 16;
    switch (flg)
    {
    case 0: return 1 + nloop * nreg;
    case 1: return 1 + (nloop * nreg + 1) / 2;
    default: return 1 + nloop;
    }
}

} // namespace

Foundry::Foundry(VideoStandard standard)
    : m_standard(standard)
{
    dma::reset();

    // GIF and VIF1 back to their initial state; mask the DMAtag-mismatch error detector that the
    // manual documents as faulty (EE p.142, p.146).
    write32(gifregs::CTRL, gifregs::ctrlReset);
    write32(vif1::FBRST, vif1::fbrstReset);
    write32(vif1::ERR, vif1::errMaskDmaTagMismatch);

    // GS reset, all GS interrupts masked (this framework polls CSR), then the video mode through
    // the kernel, which owns SMODE1/SYNCH/SYNCV.
    gs::priv::write(gs::priv::CSR, gs::priv::csrReset);
    GsPutIMR(gs::priv::imrMaskAll);
    SetGsCrt(CRT_INTERLACED, standard == VideoStandard::pal ? CRT_PAL : CRT_NTSC, CRT_FIELD);

    std::printf(
        "foundry: DMAC, GIF, VIF1 reset; GS in %s interlaced field mode\n",
        standard == VideoStandard::pal ? "PAL" : "NTSC");
}

void Foundry::sendVIF1(const Packet &packet)
{
    EG_ASSERT(packet.qwordAligned());
    dma::wait(dma::Channel::vif1);
    dma::sendNormal(dma::Channel::vif1, packet.data(), packet.qwords());
    dma::wait(dma::Channel::vif1);
}

void Foundry::sendGIF(const Packet &packet)
{
    EG_ASSERT(packet.qwordAligned());
    dma::wait(dma::Channel::gif);
    dma::sendNormal(dma::Channel::gif, packet.data(), packet.qwords());
    dma::wait(dma::Channel::gif);
}

void Foundry::sendGS(
    const Qword *data,
    uint32_t qwords,
    Path path)
{
    EG_ASSERT((reinterpret_cast<uintptr_t>(data) & 15) == 0 && qwords > 0);
    writeBackDataCache(); // the data may sit in the data cache; the DMAC reads main memory

    // On VIF1 the pieces become a chain of ref tags whose upper words carry [NOP][DIRECT n], as
    // the Conductor sends its static packets; the last one is refe. Any two pieces in a row
    // together exceed the limit, so this many tags always suffice.
    PacketBuffer chain(path == Path::vif1 ? 2 * (qwords / MAX_PIECE_QWORDS) + 2 : 1);
    Packet &tags = chain.packet();
    uint32_t lastTag = 0;

    uint32_t start = 0;
    uint32_t end = 0;
    while (start < qwords)
    {
        uint32_t count = 0;
        while (end < qwords)
        {
            const uint32_t packet = gsPacketQwords(data[end]);
            EG_ASSERT(packet <= MAX_PIECE_QWORDS && end + packet <= qwords);
            if (count + packet > MAX_PIECE_QWORDS)
                break;
            count += packet;
            end += packet;
        }
        if (path == Path::gif)
        {
            dma::wait(dma::Channel::gif);
            dma::sendNormal(dma::Channel::gif, data + start, count);
            dma::wait(dma::Channel::gif);
        }
        else
        {
            lastTag = tags.reserveQwords(1);
            tags.setQword(
                lastTag, dma::tag(count, dma::Id::ref, mem::physical(data + start)),
                dword(vif::nop(), vif::direct(count)));
        }
        start = end;
    }
    if (path == Path::vif1)
    {
        Qword &last = tags.data()[lastTag];
        last.lo = dma::tag((uint32_t)(last.lo & 0xFFFF), dma::Id::refe, (uint32_t)(last.lo >> 32));
        dma::wait(dma::Channel::vif1);
        dma::sendChain(dma::Channel::vif1, tags.data(), true);
        dma::wait(dma::Channel::vif1);
    }
}

void Foundry::sendChain(
    const Packet &chain,
    Path path)
{
    EG_ASSERT(chain.qwordAligned() && chain.qwords() > 0);
    writeBackDataCache(); // what the chain points at may sit in the data cache
    const dma::Channel channel = path == Path::vif1 ? dma::Channel::vif1 : dma::Channel::gif;
    dma::wait(channel);
    dma::sendChain(channel, chain.data(), path == Path::vif1);
    dma::wait(channel);
}

void Foundry::writeBackDataCache() { FlushCache(0); }

void Foundry::uploadVU1Program(
    const uint64_t *begin,
    const uint64_t *end,
    uint32_t instructionIndex)
{
    const uint32_t count = (uint32_t)(end - begin);
    EG_ASSERT(count > 0 && instructionIndex + count <= 2048); // Micro Mem1 holds 2048 instructions

    // Each MPG carries at most 256 instructions; the code word must sit in word 1 or 3 of a
    // qword so the instructions that follow are 64-bit aligned (EE p.88).
    PacketBuffer buffer(count * 2 / 4 + (count / 256 + 1) * 2 + 2);
    Packet &packet = buffer.packet();
    const uint32_t *code = reinterpret_cast<const uint32_t *>(begin);
    for (uint32_t done = 0; done < count;)
    {
        const uint32_t chunk = count - done > 256 ? 256 : count - done;
        packet.alignForMpg();
        packet.vif(vif::mpg(chunk, instructionIndex + done));
        packet.words(code + done * 2, chunk * 2);
        done += chunk;
    }
    packet.alignQword();
    sendVIF1(packet);
    std::printf("foundry: VU1 program of %u instructions loaded at %u\n", (unsigned)count, (unsigned)instructionIndex);
}

} // namespace eg::graphics
