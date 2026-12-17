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
    , m_layout(makeGsLayout(config))
{
    EG_ASSERT(valid(config));
    EG_ASSERT(config.standard == foundry.standard()); // the Foundry has set the video mode already

    m_environment = new PacketBuffer(ENVIRONMENT_QWORDS);
    writeEnvironment(m_environment->packet(), m_layout);

    m_copy = new PacketBuffer(copyQwords(m_layout));
    writeCopy(m_copy->packet(), m_layout);

    m_finish = new PacketBuffer(2);
    Packet &finish = m_finish->packet();
    finish.gifTag(gif::adTag(1));
    finish.ad(gs::FINISH, gs::finish());

    // The screen shows the front buffer from here on, and nothing is copied into it until the
    // first frame has been drawn: black until then, not whatever was in GS memory.
    PacketBuffer clear(FRONT_CLEAR_QWORDS);
    writeFrontClear(clear.packet(), m_layout);
    m_foundry.sendGIF(clear.packet());

    setupDisplay();

    std::printf(
        "presenter: %ux%u; back buffer at page %u, front at %u, Z (%u bits) at %u; %u pages for textures from %u\n",
        (unsigned)m_layout.extent.width, (unsigned)m_layout.extent.height, (unsigned)m_layout.back.page,
        (unsigned)m_layout.front.page, (unsigned)config.depthBits, (unsigned)m_layout.depth.page,
        (unsigned)m_layout.texturePages, (unsigned)m_layout.texturePage);
}

void Presenter::setupDisplay()
{
    using namespace gs::priv;
    const DisplayRegisters registers = displayRegisters(m_config, m_layout);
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
    if (!m_pending)
        return false;
    waitFinish();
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
