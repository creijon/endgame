// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// What every library needs of the EE itself: the quadword and the words it is built from, main
// memory's windows, and access to the memory-mapped registers. Nothing here touches hardware off
// the EE, so code that uses it can be compiled on the host: the accessors do nothing there.

#pragma once

#include <bit>
#include <cstdint>

namespace eg {

// A 128-bit quadword as the DMAC, VIF and GIF see it: lo holds bits 63:0 (words 0 and 1).
struct Qword
{
    uint64_t lo;
    uint64_t hi;
};
static_assert(
    sizeof(Qword) == 16,
    "Qword must be 128 bits");

constexpr uint64_t dword(
    uint32_t low,
    uint32_t high)
{
    return (uint64_t)high << 32 | low;
}
constexpr Qword qword(
    uint32_t w0,
    uint32_t w1,
    uint32_t w2,
    uint32_t w3)
{
    return {dword(w0, w1), dword(w2, w3)};
}
constexpr uint32_t floatBits(float f) { return std::bit_cast<uint32_t>(f); }

// ---------------------------------------------------------------------------------------------
// Memory windows (EE Core manual ch. 5; the window addresses are the PS2 kernel's TLB
// convention, also used by ps2sdk's kernel.h, not a hardware fact).
// ---------------------------------------------------------------------------------------------
namespace mem {

constexpr uintptr_t uncachedAcceleratedWindow = 0x30000000u;
constexpr uintptr_t physicalMask = 0x0FFFFFFFu;

// Main memory seen through the uncached-accelerated window: stores gather in the write-back
// buffer, loads go through the 128-byte UCAB, and nothing lands in the data cache.
template <class T>
inline T *uncachedAccelerated(T *p)
{
    return reinterpret_cast<T *>(reinterpret_cast<uintptr_t>(p) | uncachedAcceleratedWindow);
}

inline uint32_t physical(const void *p) { return (uint32_t)(reinterpret_cast<uintptr_t>(p) & physicalMask); }

// Drain the write-back buffer so a DMA kick that follows sees every store (EEC p.126, ISA p.121).
inline void syncL()
{
#ifdef _EE
    __asm__ __volatile__("sync.l" ::: "memory");
#endif
}

} // namespace mem

// ---------------------------------------------------------------------------------------------
// Memory-mapped 32-bit EE registers (DMAC, VIF, GIF)
// ---------------------------------------------------------------------------------------------
inline void write32(
    uintptr_t reg,
    uint32_t value)
{
#ifdef _EE
    *reinterpret_cast<volatile uint32_t *>(reg) = value;
#else
    (void)reg;
    (void)value;
#endif
}

inline uint32_t read32(uintptr_t reg)
{
#ifdef _EE
    return *reinterpret_cast<volatile uint32_t *>(reg);
#else
    (void)reg;
    return 0;
#endif
}

} // namespace eg
