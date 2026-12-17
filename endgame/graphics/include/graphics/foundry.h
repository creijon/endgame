// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#pragma once

#include "graphics/memory_manager.h"
#include "graphics/packet.h"

#include <cstdint>

namespace eg::graphics {

enum class VideoStandard
{
    ntsc, // 480 lines, 60 Hz fields
    pal   // 512 lines, 50 Hz fields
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
// the GS video mode, which nothing else resets, and the GS's memory, which it hands out through
// its MemoryManager. Everything shorter-lived borrows it.
class Foundry
{
public:
    explicit Foundry(VideoStandard standard);

    Foundry(const Foundry &) = delete;
    Foundry &operator=(const Foundry &) = delete;

    VideoStandard standard() const { return m_standard; }
    uint32_t refreshRate() const { return m_standard == VideoStandard::pal ? 50 : 60; }

    // Who has which pages of the GS's memory ([t102], memory_manager.h): the display's buffers,
    // surfaces drawn into off screen and textures all take theirs from here, and have to have
    // handed them back by the time the Foundry goes.
    MemoryManager &memory() { return m_memory; }
    const MemoryManager &memory() const { return m_memory; }

    // Synchronous transfers for setting things up; each waits until the DMAC has consumed the
    // packet. Not for per-frame work, which goes through the Conductor.
    void sendVIF1(const Packet &packet);
    void sendGIF(const Packet &packet);

    // Sends GS data over PATH3 (gif) or PATH2 (vif1, each piece behind a DIRECT), and waits for it.
    // The data cache is written back first.  Pieces are cut at GIFtag boundaries so that none is
    // longer than one DMA transfer (max 65535 qwords).
    void sendGS(
        const Qword *data,
        uint32_t qwords,
        Path path);
    void sendGS(
        const Packet &packet,
        Path path)
    {
        sendGS(packet.data(), packet.qwords(), path);
    }

    // Sends a DMA chain that carries GS data, and waits for it: over PATH3 (gif), where the tags'
    // upper halves are not sent, or over PATH2 (vif1), where they are the VIFcodes, a DIRECT for
    // the data each tag brings. One chain serves either path. The data cache is written back first.
    void sendChain(
        const Packet &chain,
        Path path);

    // Writes the data cache back to main memory so that the DMAC reads are consistent.
    void writeBackDataCache();

    // Loads a VU1 microprogram at the given instruction index with VIFcode MPG and waits for it.
    void uploadVU1Program(
        const uint64_t *begin,
        const uint64_t *end,
        uint32_t instructionIndex = 0);

private:
    VideoStandard m_standard;
    MemoryManager m_memory;
};

} // namespace eg::graphics
