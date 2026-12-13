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

    // Loads a VU1 microprogram at the given instruction index with VIFcode MPG and waits for it.
    void uploadVu1Program(
        const uint64_t *begin,
        const uint64_t *end,
        uint32_t instructionIndex = 0);

private:
    VideoStandard m_standard;
};

} // namespace endgame
