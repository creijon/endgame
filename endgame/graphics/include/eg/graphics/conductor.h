// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#pragma once

#include "eg/graphics/foundry.h"
#include "eg/graphics/frame_state.h"
#include "eg/graphics/presenter.h"
#include "eg/graphics/renderer.h"

#include <cstdint>
#include <memory>

namespace eg::graphics {

// Owns the Renderer and the frames in flight, runs the frame loop and does the kick, as Spock's
// Conductor does the submit. Declared so the frames are destroyed before the renderer.
class Conductor
{
public:
    Conductor(
        Foundry &foundry,
        Presenter &presenter,
        std::unique_ptr<Renderer> renderer,
        uint32_t packetQwords);
    ~Conductor();

    Conductor(const Conductor &) = delete;
    Conductor &operator=(const Conductor &) = delete;

    // One frame: borrow a slot, record the renderer's content into its chain, and submit.
    void renderFrame();

    Renderer &renderer() { return *m_renderer; }
    uint64_t frames() const { return m_frames; }

private:
    void beginChain(FrameState &frame);
    void endChain(FrameState &frame);
    void submit(FrameState &frame);
    void writeReference(
        FrameState &frame,
        uint32_t tagIndex,
        dma::Id id,
        const Packet &target);

    Foundry &m_foundry;
    Presenter &m_presenter;
    std::unique_ptr<Renderer> m_renderer;
    dma::Channel m_channel;
    FrameStatePool m_pool;
    uint64_t m_frames = 0;
};

} // namespace eg::graphics
