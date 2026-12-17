// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "graphics/conductor.h"

#include "core/debug.h"

#include <cstdio>
#include <utility>

namespace eg::graphics {

// The chain for one frame, built in the frame's slot:
//
//   qword 0      ref   -> presenter.copyPacket()          the frame before, back buffer to front
//   qword 1      ref   -> presenter.environment()         FRAME/ZBUF/... for the back buffer
//   qword 2      ref   -> renderer.clearPacket()          colour and depth clear
//   qword 3      cnt n                                    n qwords of renderer content follow
//   qword 4..    content written by Renderer::recordFrame()
//   qword 4+n    refe  -> presenter.finishPacket()        FINISH, then the chain ends
//
// The chain is kicked at the vertical blank, once the frame before has raised FINISH: its copy to
// the front buffer is the first thing the GS does, while the screen is not being drawn. The first
// frame has none before it, and its qword 0 is an empty cnt.
//
// On the GIF channel (PATH3) the referenced packets are GS data and go straight through. On the
// VIF1 channel the tags are sent too (TTE=1) and their upper 64 bits carry [NOP][DIRECT n], so
// the VIF forwards each static GS packet to the GS over PATH2, in order with the renderer's VIF
// content between them.
//
// A renderer that draws a chain of its own, a mesh's, cuts the content there with
// FrameState::call(): the content tag becomes a call to that chain with the content so far as its
// data, and a new cnt for what the renderer writes next follows it, which is where the chain's
// ret comes back to. However often that happens, the last piece is the one closed here.
//
//   qword 3      call m -> the chain                      m qwords of content, then the chain
//   qword 4..    the content before the call
//   qword 4+m    cnt n                                    n qwords of content after it, n may be 0
//   ...          refe  -> presenter.finishPacket()

Conductor::Conductor(
    Foundry &foundry,
    Presenter &presenter,
    std::unique_ptr<Renderer> renderer,
    uint32_t packetQwords)
    : m_foundry(foundry)
    , m_presenter(presenter)
    , m_renderer(std::move(renderer))
    , m_channel(m_renderer->path() == Path::vif1 ? dma::Channel::vif1 : dma::Channel::gif)
    , m_pool(
          packetQwords,
          m_channel)
{
    std::printf(
        "conductor: %u frames in flight of %u qwords each on DMA channel %u\n", (unsigned)FrameStatePool::FRAME_COUNT,
        (unsigned)packetQwords, (unsigned)m_channel);
}

Conductor::~Conductor()
{
    // Let the last frame finish drawing and reach the screen before anything is torn down. No
    // frame follows it to carry its copy to the front buffer, so the copy goes by itself.
    dma::wait(m_channel);
    if (m_presenter.presentPending())
        m_foundry.sendGS(m_presenter.copyPacket(), m_renderer->path());
}

void Conductor::renderFrame()
{
    FrameStateGuard guard = m_pool.acquireFrame();
    FrameState &frame = guard.frame();
    frame.index = m_frames;

    beginChain(frame);
    m_renderer->recordFrame(frame);
    endChain(frame);
    submit(frame);
    ++m_frames;
}

void Conductor::beginChain(FrameState &frame)
{
    Packet &p = frame.packet();
    p.reset();
    frame.copyTag = p.reserveQwords(1);
    frame.environmentTag = p.reserveQwords(1);
    frame.clearTag = p.reserveQwords(1);
    frame.contentTag = p.reserveQwords(1);
    frame.contentStart = p.qwords();
}

void Conductor::endChain(FrameState &frame)
{
    Packet &p = frame.packet();
    p.alignQword(vif::nop());
    const uint32_t contentQwords = p.qwords() - frame.contentStart;

    // The frame before this one is still pending here: submit() waits for it before the kick.
    if (m_presenter.pending())
        writeReference(frame, frame.copyTag, dma::Id::ref, m_presenter.copyPacket());
    else
        p.setQword(frame.copyTag, dma::tag(0, dma::Id::cnt), dword(vif::nop(), vif::nop()));
    writeReference(frame, frame.environmentTag, dma::Id::ref, m_presenter.environment());
    writeReference(frame, frame.clearTag, dma::Id::ref, m_renderer->clearPacket());
    p.setQword(frame.contentTag, dma::tag(contentQwords, dma::Id::cnt), dword(vif::nop(), vif::nop()));

    const uint32_t finishTag = p.reserveQwords(1);
    writeReference(frame, finishTag, dma::Id::refe, m_presenter.finishPacket());
}

void Conductor::writeReference(
    FrameState &frame,
    uint32_t tagIndex,
    dma::Id id,
    const Packet &target)
{
    EG_ASSERT(target.qwordAligned() && target.qwords() > 0);
    const uint64_t upper = m_channel == dma::Channel::vif1 ? dword(vif::nop(), vif::direct(target.qwords())) : 0;
    frame.packet().setQword(tagIndex, dma::tag(target.qwords(), id, target.physical()), upper);
}

void Conductor::submit(FrameState &frame)
{
    // The previous frame's chain must have been consumed before the channel can be kicked again.
    dma::wait(m_channel);

    // The previous frame is in the back buffer, which this one is about to clear: it must have
    // been drawn, and the vertical blank reached, before this chain goes and copies it to the
    // front buffer. This is where the EE waits for the GS and the display.
    m_presenter.presentPending();
    m_presenter.clearFinish();

    dma::sendChain(m_channel, frame.packet().data(), m_channel == dma::Channel::vif1);
    m_pool.markSubmitted(frame);
    m_presenter.markPending();
}

} // namespace eg::graphics
