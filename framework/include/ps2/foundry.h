// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#pragma once

#include "ps2/packet.h"

#include <cstdint>

namespace endgame {

enum class VideoStandard
{
    ntsc, // 640x448, 60 Hz fields
    pal   // 640x512, 50 Hz fields
};

// Which road into the GS a transfer takes:
//   gif:  GS data (GIFtags) on DMA channel 2, PATH3
//   vif1: on DMA channel 1 through VIF1; GS data reaches the GIF through DIRECT (PATH2) and VU1's
//         output through XGKICK (PATH1)
enum class Path
{
    gif,
    vif1
};

// The device lifespan: lives for the whole run. Owns the state of the DMAC, the GIF, VIF1 and
// the GS video mode, which nothing else resets. Everything shorter-lived borrows it.
class Foundry
{
public:
    explicit Foundry(VideoStandard standard);

    Foundry(const Foundry &) = delete;
    Foundry &operator=(const Foundry &) = delete;

    VideoStandard standard() const { return m_standard; }
    uint32_t refreshRate() const { return m_standard == VideoStandard::pal ? 50 : 60; }

    // Synchronous transfers for setting things up; each waits until the DMAC has consumed the
    // packet. Not for per-frame work, which goes through the Conductor.
    void sendVif1(const Packet &packet);
    void sendGif(const Packet &packet);

    // Sends GS data that lives anywhere in main memory, a packet embedded in the ELF say, to the GS
    // over PATH3 (gif) or PATH2 (vif1, each piece behind a DIRECT), and waits for it. The data
    // cache is written back first. Pieces are cut at GIFtag boundaries so that none is longer than
    // one DMA transfer, which also means no GS packet may be longer than 65535 qwords.
    void sendGs(
        const Qword *data,
        uint32_t qwords,
        Path path);
    void sendGs(
        const Packet &packet,
        Path path)
    {
        sendGs(packet.data(), packet.qwords(), path);
    }

    // Writes the data cache back to main memory. The DMAC reads main memory and knows nothing of
    // the cache, so data a chain will refer to where it lies, an asset embedded in the ELF that a
    // frame calls say, needs this once before the first transfer that reads it. Packets written
    // through a PacketBuffer never need it, and sendGs() does it for itself.
    void writeBackDataCache();

    // Loads a VU1 microprogram at the given instruction index with VIFcode MPG and waits for it.
    void uploadVu1Program(
        const uint64_t *begin,
        const uint64_t *end,
        uint32_t instructionIndex = 0);

private:
    VideoStandard m_standard;
};

} // namespace endgame
