// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "graphics/presenter.h"

#include "core/debug.h"

#include <cstdio>

namespace eg::graphics {

namespace {

constexpr uint32_t POLL_LIMIT = 200u * 1000u * 1000u;

} // namespace

Presenter::Presenter(
    Foundry &foundry,
    const DisplayConfig &config)
    : m_foundry(foundry)
    , m_config(config)
    , m_surfaces(allocateDisplaySurfaces(
          foundry.memory(),
          config))
{
    EG_ASSERT(config.standard == foundry.standard()); // the Foundry has set the video mode already
    const Surface &back = *m_surfaces.back;
    const Surface &front = *m_surfaces.front;
    const Surface &depth = *m_surfaces.depth;

    m_environment = new PacketBuffer(ENVIRONMENT_QWORDS);
    writeEnvironment(m_environment->packet(), back, depth);

    m_copy = new PacketBuffer(copyQwords(front.extent()));
    writeCopy(m_copy->packet(), back, front);

    m_finish = new PacketBuffer(2);
    Packet &finish = m_finish->packet();
    finish.gifTag(gif::adTag(1));
    finish.ad(gs::FINISH, gs::finish());

    // The screen shows the front buffer from here on, and nothing is copied into it until the
    // first frame has been drawn: black until then, not whatever was in GS memory.
    PacketBuffer clear(CLEAR_QWORDS);
    writeClear(clear.packet(), front);
    m_foundry.sendGIF(clear.packet());

    setupDisplay();

    std::printf(
        "presenter: %ux%u; back buffer at page %u, front at %u, Z (%u bits) at %u; pages 0 to %u for textures\n",
        (unsigned)back.extent().width, (unsigned)back.extent().height, (unsigned)back.page(), (unsigned)front.page(),
        (unsigned)depth.bits(), (unsigned)depth.page(), (unsigned)(m_foundry.memory().surfaceFloor() - 1));
}

void Presenter::setupDisplay()
{
    using namespace gs::priv;
    const DisplayRegisters registers = displayRegisters(m_config, *m_surfaces.front);
    write(SMODE2, smode2(true, false));
    write(DISPFB2, registers.dispfb);
    write(DISPLAY2, registers.display);
    write(BGCOLOR, bgcolor(0, 0, 0));
    write(PMODE, pmode(false, true, true, true, false, 0xFF)); // read circuit 2 only, 0xFF66
}

void Presenter::clearFinish() { gs::priv::write(gs::priv::CSR, gs::priv::csrFinish); }

void Presenter::markPending()
{
    EG_ASSERT(!m_pending);
    m_pending = true;
}

bool Presenter::presentPending()
{
    if (m_pending)
        waitFinish();
    // Nothing the GS was sent is still being drawn, so nothing can still read what was handed back.
    m_foundry.memory().collect();
    if (!m_pending)
        return false;
    waitVsync();
    m_pending = false;
    ++m_presented;
    return true;
}

void Presenter::waitFinish()
{
    if (gs::priv::read(gs::priv::CSR) & gs::priv::csrFinish)
        return; // the GS was done before the EE got here
    ++m_finishWaits;
    for (uint32_t i = 0; i < POLL_LIMIT; ++i)
    {
        if (gs::priv::read(gs::priv::CSR) & gs::priv::csrFinish)
            return;
    }
    std::printf(
        "presenter: no FINISH after %u polls (CSR %08x)\n", (unsigned)POLL_LIMIT,
        (unsigned)gs::priv::read(gs::priv::CSR));
    EG_ASSERT(!"GS FINISH never arrived");
}

void Presenter::waitVsync()
{
    gs::priv::write(gs::priv::CSR, gs::priv::csrVsint);
    for (uint32_t i = 0; i < POLL_LIMIT; ++i)
    {
        if (gs::priv::read(gs::priv::CSR) & gs::priv::csrVsint)
            return;
    }
    EG_ASSERT(!"vertical blank never arrived");
}

} // namespace eg::graphics
