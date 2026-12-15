// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "eg/graphics/dma.h"

#include "eg/core/debug.h"

#include <cstdio>

namespace eg::graphics::dma {

namespace {

constexpr uint32_t WAIT_LIMIT = 200u * 1000u * 1000u;

} // namespace

void reset()
{
    write32(D_CTRL, 0);
    write32(D_STAT, statClearAll);
    write32(D_PCR, 0);
    write32(D_SQWC, 0);
    write32(D_RBSR, 0);
    write32(D_RBOR, 0);
    write32(D_CTRL, ctrlEnable);
}

void sendNormal(
    Channel channel,
    const void *data,
    uint32_t qwc)
{
    EG_ASSERT(!busy(channel));
    EG_ASSERT(qwc > 0 && qwc < 65536); // QWC=0 at kick is an unsuccessful transfer (EE p.80)
    EG_ASSERT((mem::physical(data) & 15) == 0);
    write32(MADR(channel), mem::physical(data));
    write32(QWC(channel), qwc);
    mem::syncL();
    write32(CHCR(channel), chcrDirFromMemory | chcrModeNormal | chcrStr);
}

void sendChain(
    Channel channel,
    const void *tags,
    bool tte)
{
    EG_ASSERT(!busy(channel));
    EG_ASSERT((mem::physical(tags) & 15) == 0);
    write32(TADR(channel), mem::physical(tags));
    write32(QWC(channel), 0); // go straight to the tag
    mem::syncL();
    write32(CHCR(channel), chcrDirFromMemory | chcrModeChain | (tte ? chcrTte : 0) | chcrStr);
}

bool busy(Channel channel) { return (read32(CHCR(channel)) & chcrStr) != 0; }

void wait(Channel channel)
{
    for (uint32_t i = 0; i < WAIT_LIMIT; ++i)
    {
        if (!busy(channel))
            return;
    }
    std::printf(
        "dma: channel %u still running after %u polls (CHCR %08x)\n", (unsigned)channel, (unsigned)WAIT_LIMIT,
        (unsigned)read32(CHCR(channel)));
    EG_ASSERT(!"DMA channel hung");
}

} // namespace eg::graphics::dma
