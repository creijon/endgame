// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#pragma once

#include "core/debug.h"
#include "graphics/hw.h"

#include <cstdint>
#include <cstring>

namespace eg::graphics {

// A cursor over a qword-aligned buffer that DMA will read. VIF data is written a word at a time;
// GS data a qword at a time. The buffer is normally reached through the uncached-accelerated
// window, so nothing written here sits in the data cache.
class Packet
{
public:
    Packet() = default;

    Packet(
        Qword *base,
        uint32_t capacityQwords)
        : m_base(reinterpret_cast<uint32_t *>(base))
        , m_capacityWords(capacityQwords * 4)
    {
        EG_ASSERT((reinterpret_cast<uintptr_t>(base) & 15) == 0);
    }

    void reset() { m_cursor = 0; }

    uint32_t words() const { return m_cursor; }
    uint32_t qwords() const { return (m_cursor + 3) / 4; } // rounded up
    uint32_t capacityQwords() const { return m_capacityWords / 4; }
    bool qwordAligned() const { return (m_cursor & 3) == 0; }

    const Qword *data() const { return reinterpret_cast<const Qword *>(m_base); }
    Qword *data() { return reinterpret_cast<Qword *>(m_base); }
    uint32_t physical() const { return mem::physical(m_base); }

    // Word level, for VIF streams.
    void word(uint32_t w)
    {
        EG_ASSERT(m_cursor < m_capacityWords);
        m_base[m_cursor++] = w;
    }

    void words(
        const uint32_t *p,
        uint32_t count)
    {
        for (uint32_t i = 0; i < count; ++i)
            word(p[i]);
    }

    void floats(
        const float *p,
        uint32_t count)
    {
        for (uint32_t i = 0; i < count; ++i)
            word(floatBits(p[i]));
    }

    // An object as it lies in memory, a whole number of words of it: a struct of floats and
    // integers that an UNPACK carries, say. This is the way to write one. A pointer to it cast to
    // uint32_t * and given to words() reads floats as integers, which the compiler may take never
    // to happen, and then it need not have stored the floats by the time they are read.
    void bytes(
        const void *p,
        uint32_t byteCount)
    {
        EG_ASSERT(byteCount % 4 == 0 && m_cursor + byteCount / 4 <= m_capacityWords);
        std::memcpy(m_base + m_cursor, p, byteCount);
        m_cursor += byteCount / 4;
    }

    void vif(uint32_t vifcode) { word(vifcode); }

    // Pads with VIF NOPs (zero words) up to the next qword boundary.
    void alignQword(uint32_t fill = 0)
    {
        while (!qwordAligned())
            word(fill);
    }

    // The MPG code word must be in word 1 or 3 of a qword so the instructions after it are
    // 64-bit aligned (EE p.88).
    void alignForMpg(uint32_t fill = 0)
    {
        if ((m_cursor & 1) == 0)
            word(fill);
    }

    // The DIRECT code word must be the last word of its qword so the GIF data after it is
    // qword aligned (EE p.88).
    void alignForDirect(uint32_t fill = 0)
    {
        while ((m_cursor & 3) != 3)
            word(fill);
    }

    // Qword level, for GS streams and DMA tags. Requires qword alignment.
    void qword(
        uint64_t lo,
        uint64_t hi)
    {
        EG_ASSERT(qwordAligned());
        EG_ASSERT(m_cursor + 4 <= m_capacityWords);
        uint64_t *p = reinterpret_cast<uint64_t *>(m_base + m_cursor);
        p[0] = lo;
        p[1] = hi;
        m_cursor += 4;
    }

    void qword(const Qword &q) { qword(q.lo, q.hi); }

    void qwords(
        const Qword *p,
        uint32_t count)
    {
        for (uint32_t i = 0; i < count; ++i)
            qword(p[i]);
    }

    // Reserves qwords to be filled in later with qwordAt(); returns the index of the first.
    uint32_t reserveQwords(uint32_t count)
    {
        EG_ASSERT(qwordAligned());
        EG_ASSERT(m_cursor + count * 4 <= m_capacityWords);
        const uint32_t index = m_cursor / 4;
        m_cursor += count * 4;
        return index;
    }

    void setQword(
        uint32_t index,
        uint64_t lo,
        uint64_t hi)
    {
        EG_ASSERT(index * 4 + 4 <= m_cursor);
        uint64_t *p = reinterpret_cast<uint64_t *>(m_base + index * 4);
        p[0] = lo;
        p[1] = hi;
    }

    // GS helpers.
    void gifTag(const Qword &tag) { qword(tag); }
    void ad(
        gs::Reg reg,
        uint64_t value)
    {
        qword(gif::ad(reg, value));
    }

private:
    uint32_t *m_base = nullptr;
    uint32_t m_capacityWords = 0;
    uint32_t m_cursor = 0;
};

} // namespace eg::graphics
