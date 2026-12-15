// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#pragma once

#include "eg/graphics/hw.h"

#include <cstdint>

namespace eg::graphics::dma {

// Resets the DMAC: clears every channel's status, disables stall control and the MFIFO, and
// enables DMA (EE p.62-72).
void reset();

// Normal mode: one contiguous block of qwc qwords at data. The channel must be idle.
void sendNormal(
    Channel channel,
    const void *data,
    uint32_t qwc);

// Source chain mode: the DMAC starts at the tag at tags and follows the chain. With tte the
// tag qwords themselves are sent to the device, which VIF channels read as two VIFcodes.
void sendChain(
    Channel channel,
    const void *tags,
    bool tte);

bool busy(Channel channel);

// Spins until the channel's STR bit clears. Fails loudly after a very long wait rather than
// hanging silently.
void wait(Channel channel);

} // namespace eg::graphics::dma
