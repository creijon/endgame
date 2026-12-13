// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#pragma once

#include "ps2/foundry.h"
#include "ps2/frame_state.h"
#include "ps2/packet_buffer.h"
#include "ps2/presenter.h"

#include <cstdint>

namespace endgame {

// Which road into the GS a renderer's frame packets take. It decides which DMA channel the
// Conductor builds the frame chain on and what the renderer writes into its packet:
//   gif:  the packet is GS data (GIFtags) sent on channel 2, PATH3
//   vif1: the packet is VIF data (UNPACK, MSCALF, ...) sent on channel 1; the GS reaches the
//         screen through DIRECT (PATH2) for the static packets and XGKICK (PATH1) from VU1
enum class Path
{
    gif,
    vif1
};

struct ClearColor
{
    uint8_t r, g, b;
};

// The scene lifespan: the static packets, VU1 programs and resident data for one scene. The base
// class owns the clear, which stands in for Spock's render pass with its clear values.
class Renderer
{
public:
    Renderer(
        Foundry &foundry,
        const Presenter &presenter,
        Path path,
        ClearColor clear);
    virtual ~Renderer() = default;

    Renderer(const Renderer &) = delete;
    Renderer &operator=(const Renderer &) = delete;

    Path path() const { return m_path; }
    Extent extent() const { return m_extent; }

    // GS packet that clears colour and depth of the current frame buffer.
    const Packet &clearPacket() const { return m_clear.packet(); }

    // Writes the frame's content into frame.packet(): prepare() first, then render().
    void recordFrame(FrameState &frame);

protected:
    virtual void prepare(FrameState &) {}
    virtual void render(FrameState &frame) = 0;

    Foundry &m_foundry;
    Extent m_extent;
    uint32_t m_originX;
    uint32_t m_originY;

private:
    Path m_path;
    PacketBuffer m_clear;
};

} // namespace endgame
