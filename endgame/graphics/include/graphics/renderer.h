// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#pragma once

#include "graphics/foundry.h"
#include "graphics/frame_state.h"
#include "graphics/material.h"
#include "graphics/mesh.h"
#include "graphics/packet_buffer.h"
#include "graphics/presenter.h"
#include "graphics/shader.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace eg::graphics {

class DispatchList;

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
    static constexpr size_t DISPATCH_LISTS = 16;

    Renderer(
        Foundry &foundry,
        const Presenter &presenter,
        Path path,
        ClearColor clear);
    virtual ~Renderer();

    Renderer(const Renderer &) = delete;
    Renderer &operator=(const Renderer &) = delete;

    Path path() const { return m_path; }
    Extent extent() const { return m_extent; }

    // GS packet that clears colour and depth of the back buffer.
    const Packet &clearPacket() const { return m_clear.packet(); }

    // What a list's content words index. The app owns them, for longer than the renderer.
    void setTables(
        std::span<const Material> materials,
        std::span<const Mesh> meshes);
    // The frame's view and light, which the app sets after its cull.
    void setView(
        const View &view,
        const Lighting &lighting);

    // The dispatch lists ([t007]):
    // - one slot for each bit of a node's dispatch mask;
    // - the app's cull fills them, and recordFrame() empties them once the frame is recorded.
    // Null for an empty slot.
    DispatchList *dispatchList(size_t index) const
    {
        return index < DISPATCH_LISTS ? m_dispatchLists[index].get() : nullptr;
    }

    // Writes the frame's content into frame.packet(): prepare(), then render(), then empties the
    // dispatch lists.
    void recordFrame(FrameState &frame);

protected:
    virtual void prepare(FrameState &) {}
    virtual void render(FrameState &frame) = 0;

    // Slot 0 starts with a plain DispatchList. A subclass sets its own in its constructor.
    void setDispatchList(
        size_t index,
        std::unique_ptr<DispatchList> list);
    // Draws the lists in slot order, with the tables, view and light set above.
    void drawLists(FrameState &frame);

    Foundry &m_foundry;
    Extent m_extent;
    uint32_t m_originX;
    uint32_t m_originY;
    float m_depthMax; // the Z the near plane maps to, which the Z buffer's depth decides

private:
    Path m_path;
    PacketBuffer m_clear;
    std::array<std::unique_ptr<DispatchList>, DISPATCH_LISTS> m_dispatchLists;
    std::span<const Material> m_materials;
    std::span<const Mesh> m_meshes;
    View m_view{};
    Lighting m_lighting;
};

} // namespace eg::graphics
