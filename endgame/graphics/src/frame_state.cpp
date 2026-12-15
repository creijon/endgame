// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "eg/graphics/frame_state.h"

#include "eg/core/debug.h"

namespace eg::graphics {

void FrameState::call(const Qword *chain)
{
    EG_ASSERT((reinterpret_cast<uintptr_t>(chain) & 15) == 0);
    Packet &p = packet();
    p.alignQword(vif::nop());
    const uint32_t contentQwords = p.qwords() - contentStart;
    p.setQword(contentTag, dma::tag(contentQwords, dma::Id::call, mem::physical(chain)), dword(vif::nop(), vif::nop()));

    // The chain's ret comes back to the qword after the call's data: the tag of the content that
    // follows, which the Conductor fills in when the renderer has finished, or the next call does.
    contentTag = p.reserveQwords(1);
    contentStart = p.qwords();
}

FrameStateGuard::~FrameStateGuard() { m_pool.release(); }

FrameStatePool::FrameStatePool(
    uint32_t packetQwords,
    dma::Channel channel)
    : m_channel(channel)
{
    for (uint32_t i = 0; i < FRAME_COUNT; ++i)
    {
        m_frames[i] = new FrameState(packetQwords);
        m_frames[i]->index = i;
    }
}

FrameStatePool::~FrameStatePool()
{
    // Nothing may still be reading a slot when it is freed.
    dma::wait(m_channel);
    for (uint32_t i = 0; i < FRAME_COUNT; ++i)
        delete m_frames[i];
}

FrameStateGuard FrameStatePool::acquireFrame()
{
    EG_ASSERT(!m_borrowed);
    const uint32_t slot = m_next;
    // Transfers on one channel are serialised, so only the most recently kicked slot can still
    // be in flight, and with two slots in turn that is never the one handed out here.
    EG_ASSERT(!(m_lastSubmitted == (int)slot && dma::busy(m_channel)));
    m_borrowed = true;
    return FrameStateGuard(*this, *m_frames[slot]);
}

void FrameStatePool::markSubmitted(FrameState &frame)
{
    for (uint32_t i = 0; i < FRAME_COUNT; ++i)
    {
        if (m_frames[i] == &frame)
        {
            m_lastSubmitted = (int)i;
            return;
        }
    }
    EG_ASSERT(!"frame does not belong to this pool");
}

void FrameStatePool::release()
{
    EG_ASSERT(m_borrowed);
    m_borrowed = false;
    m_next = (m_next + 1) % FRAME_COUNT;
}

} // namespace eg::graphics
