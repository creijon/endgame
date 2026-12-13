// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#pragma once

#include "ps2/dma.h"
#include "ps2/packet_buffer.h"

#include <cstdint>

namespace endgame {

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

// A fixed ring of FrameStates lent out in turn. acquireFrame() waits until the slot's last chain
// has been consumed by the DMAC, so the EE never writes over a chain still being read.
class FrameStatePool
{
public:
    static constexpr uint32_t MAX_FRAMES = 4;

    FrameStatePool(
        uint32_t count,
        uint32_t packetQwords,
        dma::Channel channel);
    ~FrameStatePool();

    FrameStatePool(const FrameStatePool &) = delete;
    FrameStatePool &operator=(const FrameStatePool &) = delete;

    uint32_t count() const { return m_count; }
    dma::Channel channel() const { return m_channel; }

    FrameStateGuard acquireFrame();

    // The slot's chain has been kicked on the pool's channel.
    void markSubmitted(FrameState &frame);

    // Number of acquires that had to wait for the DMAC.
    uint64_t waits() const { return m_waits; }

private:
    friend class FrameStateGuard;
    void release();

    FrameState *m_frames[MAX_FRAMES]{};
    uint32_t m_count;
    dma::Channel m_channel;
    uint32_t m_next = 0;
    int m_lastSubmitted = -1;
    bool m_borrowed = false;
    uint64_t m_waits = 0;
};

} // namespace endgame
