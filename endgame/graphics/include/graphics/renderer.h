// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#pragma once

#include "graphics/foundry.h"
#include "graphics/frame_state.h"
#include "graphics/packet_buffer.h"
#include "graphics/presenter.h"

#include <cstdint>

namespace eg::graphics {

struct ClearColor
{
    uint8_t r, g, b;
};

// The scene lifespan: the static packets, VU1 programs and resident data for one scene. The base
// class owns the clear, which stands in for Spock's render pass with its clear values. Its Path
// (foundry.h) decides which DMA channel the Conductor builds the frame chain on and what the
// renderer writes into its packet: GS data for gif, VIF data for vif1.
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

    // GS packet that clears colour and depth of the back buffer.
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
    float m_depthMax; // the Z the near plane maps to, which the Z buffer's depth decides

private:
    Path m_path;
    PacketBuffer m_clear;
};

} // namespace eg::graphics
