// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#pragma once

#include "eg/graphics/dma.h"
#include "eg/graphics/packet_buffer.h"

#include <cstdint>

namespace eg::graphics {

// One frame in flight: the DMA chain the EE writes for a frame. The chain is read by the DMAC
// after the kick, so the slot cannot be rewritten until the channel has finished with it. That
// wait is the frame's lifespan, as the timeline semaphore is in Spock.
class FrameState
{
public:
    explicit FrameState(uint32_t packetQwords)
        : m_buffer(packetQwords)
    {
    }

    Packet &packet() { return m_buffer.packet(); }

    // Sends the DMAC through another chain at this point of the frame, between what the renderer
    // has written so far and what it writes next: a mesh's .vum, say (mesh.h). The content so far
    // becomes the data of a DMA call tag (EE p.59), which transfers it, follows the chain at the
    // address given as far as its ret tag and comes back to the qword after the content, where a
    // new piece of content begins. The chain lives outside the frame and must stay put until the
    // frame has been drawn; on VIF1 its tags are sent to the VIF as the frame's are, so their
    // upper halves must be VIFcodes. The DMAC keeps two return addresses, and this uses one.
    void call(const Qword *chain);

    uint32_t image = 0; // the Presenter image this frame draws into
    uint64_t index = 0; // frame number

    // Chain bookkeeping owned by the Conductor.
    uint32_t environmentTag = 0;
    uint32_t clearTag = 0;
    uint32_t contentTag = 0;
    uint32_t contentStart = 0;

private:
    PacketBuffer m_buffer;
};

class FrameStatePool;

// Returns the frame to the pool when it goes out of scope.
class FrameStateGuard
{
public:
    FrameStateGuard(
        FrameStatePool &pool,
        FrameState &frame)
        : m_pool(pool)
        , m_frame(frame)
    {
    }
    ~FrameStateGuard();

    FrameStateGuard(const FrameStateGuard &) = delete;
    FrameStateGuard &operator=(const FrameStateGuard &) = delete;

    FrameState &frame() { return m_frame; }

private:
    FrameStatePool &m_pool;
    FrameState &m_frame;
};

// Two FrameStates lent out in turn: one chain being read by the DMAC while the EE records the
// next. A channel takes one chain at a time and Conductor::submit() waits for it before each
// kick, so a third slot could never be in use and the slot handed out is always idle.
class FrameStatePool
{
public:
    static constexpr uint32_t FRAME_COUNT = 2;

    FrameStatePool(
        uint32_t packetQwords,
        dma::Channel channel);
    ~FrameStatePool();

    FrameStatePool(const FrameStatePool &) = delete;
    FrameStatePool &operator=(const FrameStatePool &) = delete;

    dma::Channel channel() const { return m_channel; }

    FrameStateGuard acquireFrame();

    // The slot's chain has been kicked on the pool's channel.
    void markSubmitted(FrameState &frame);

private:
    friend class FrameStateGuard;
    void release();

    FrameState *m_frames[FRAME_COUNT]{};
    dma::Channel m_channel;
    uint32_t m_next = 0;
    int m_lastSubmitted = -1;
    bool m_borrowed = false;
};

} // namespace eg::graphics
