// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "ps2/frame_state.h"

#include "ps2/debug.h"

namespace endgame {

FrameStateGuard::~FrameStateGuard() { m_pool.release(); }

FrameStatePool::FrameStatePool(
    uint32_t count,
    uint32_t packetQwords,
    dma::Channel channel)
    : m_count(count)
    , m_channel(channel)
{
    PS2_ASSERT(count >= 1 && count <= MAX_FRAMES);
    for (uint32_t i = 0; i < count; ++i)
    {
        m_frames[i] = new FrameState(packetQwords);
        m_frames[i]->index = i;
    }
}

FrameStatePool::~FrameStatePool()
{
    // Nothing may still be reading a slot when it is freed.
    dma::wait(m_channel);
    for (uint32_t i = 0; i < m_count; ++i)
        delete m_frames[i];
}

FrameStateGuard FrameStatePool::acquireFrame()
{
    PS2_ASSERT(!m_borrowed);
    const uint32_t slot = m_next;
    // Transfers on one channel are serialised, so only the most recently kicked slot can still
    // be in flight; any earlier slot was finished before the later one could start.
    if (m_lastSubmitted == (int)slot && dma::busy(m_channel))
    {
        ++m_waits;
        dma::wait(m_channel);
    }
    m_borrowed = true;
    return FrameStateGuard(*this, *m_frames[slot]);
}

void FrameStatePool::markSubmitted(FrameState &frame)
{
    for (uint32_t i = 0; i < m_count; ++i)
    {
        if (m_frames[i] == &frame)
        {
            m_lastSubmitted = (int)i;
            return;
        }
    }
    PS2_ASSERT(!"frame does not belong to this pool");
}

void FrameStatePool::release()
{
    PS2_ASSERT(m_borrowed);
    m_borrowed = false;
    m_next = (m_next + 1) % m_count;
}

} // namespace endgame
