// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#pragma once

#include "eg/graphics/packet.h"

#include <cstdint>

namespace eg::graphics {

// Owns a 128-byte aligned block of main memory and exposes it as a Packet through the
// uncached-accelerated window, so the DMAC reads exactly what was written without any cache
// write-back. 128-byte alignment keeps DMA slices (8 qwords) aligned, which the manual says is
// 30-40% faster.
class PacketBuffer
{
public:
    explicit PacketBuffer(uint32_t qwords);
    ~PacketBuffer();

    PacketBuffer(const PacketBuffer &) = delete;
    PacketBuffer &operator=(const PacketBuffer &) = delete;

    Packet &packet() { return m_packet; }
    const Packet &packet() const { return m_packet; }

private:
    void *m_raw = nullptr;
    Packet m_packet;
};

} // namespace eg::graphics
