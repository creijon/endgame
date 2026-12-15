// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "eg/graphics/packet_buffer.h"

#include <kernel.h>
#include <malloc.h>

namespace eg::graphics {

PacketBuffer::PacketBuffer(uint32_t qwords)
{
    EG_ASSERT(qwords > 0);
    m_raw = memalign(128, qwords * sizeof(Qword));
    EG_ASSERT(m_raw != nullptr);
    // The allocator may have touched this memory through the cached window; write any dirty
    // lines back now so they can never land on top of what is written through the UCA window.
    FlushCache(0);
    m_packet = Packet(mem::uncachedAccelerated(static_cast<Qword *>(m_raw)), qwords);
}

PacketBuffer::~PacketBuffer() { free(m_raw); }

} // namespace eg::graphics
