// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "ps2/foundry.h"

#include "ps2/debug.h"
#include "ps2/dma.h"
#include "ps2/packet_buffer.h"

#include <kernel.h>

#include <cstdio>

namespace endgame {

namespace {

// Arguments to the SetGsCrt syscall: interlace flag, the kernel's video standard code, and
// FFMD (0 = FIELD mode, 1 = FRAME mode).
constexpr int16_t CRT_INTERLACED = 1;
constexpr int16_t CRT_NTSC = 2;
constexpr int16_t CRT_PAL = 3;
constexpr int16_t CRT_FIELD = 0;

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

void Foundry::sendVif1(const Packet &packet)
{
    PS2_ASSERT(packet.qwordAligned());
    dma::wait(dma::Channel::vif1);
    dma::sendNormal(dma::Channel::vif1, packet.data(), packet.qwords());
    dma::wait(dma::Channel::vif1);
}

void Foundry::sendGif(const Packet &packet)
{
    PS2_ASSERT(packet.qwordAligned());
    dma::wait(dma::Channel::gif);
    dma::sendNormal(dma::Channel::gif, packet.data(), packet.qwords());
    dma::wait(dma::Channel::gif);
}

void Foundry::uploadVu1Program(
    const uint64_t *begin,
    const uint64_t *end,
    uint32_t instructionIndex)
{
    const uint32_t count = (uint32_t)(end - begin);
    PS2_ASSERT(count > 0 && instructionIndex + count <= 2048); // Micro Mem1 holds 2048 instructions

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
    sendVif1(packet);
    std::printf("foundry: VU1 program of %u instructions loaded at %u\n", (unsigned)count, (unsigned)instructionIndex);
}

} // namespace endgame
