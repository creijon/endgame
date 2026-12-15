// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "eg/graphics/conductor.h"

#include "eg/core/debug.h"

#include <cstdio>
#include <utility>

namespace eg::graphics {

// The chain for one frame, built in the frame's slot:
//
//   qword 0      ref   -> presenter.environment(image)   FRAME/ZBUF/... for this image
//   qword 1      ref   -> renderer.clearPacket()          colour and depth clear
//   qword 2      cnt n                                    n qwords of renderer content follow
//   qword 3..    content written by Renderer::recordFrame()
//   qword 3+n    refe  -> presenter.finishPacket()        FINISH, then the chain ends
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
//   qword 2      call m -> the chain                      m qwords of content, then the chain
//   qword 3..    the content before the call
//   qword 3+m    cnt n                                    n qwords of content after it, n may be 0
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
    // Let the last frame finish drawing and reach the screen before anything is torn down.
    dma::wait(m_channel);
    m_presenter.presentPending();
}

void Conductor::renderFrame()
{
    FrameStateGuard guard = m_pool.acquireFrame();
    FrameState &frame = guard.frame();
    frame.index = m_frames;
    frame.image = m_presenter.acquireImage();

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

    writeReference(frame, frame.environmentTag, dma::Id::ref, m_presenter.environment(frame.image));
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

    // The previous frame drew into the other image; it must be on screen before this frame
    // draws into the image it vacates. This is where the EE waits for the GS and the display.
    m_presenter.presentPending();
    m_presenter.clearFinish();

    dma::sendChain(m_channel, frame.packet().data(), m_channel == dma::Channel::vif1);
    m_pool.markSubmitted(frame);
    m_presenter.markPending(frame.image);
}

} // namespace eg::graphics
