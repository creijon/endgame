// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "ps2/app.h"

#include <cstdio>

namespace endgame {

App::App(
    const char *name,
    VideoStandard standard,
    uint32_t framesInFlight,
    uint32_t packetQwords)
    : m_name(name)
    , m_foundry(standard)
    , m_presenter(m_foundry, extentFor(standard))
    , m_framesInFlight(framesInFlight)
    , m_packetQwords(packetQwords)
{
}

int App::run(uint64_t maxFrames)
{
    std::printf("%s: starting\n", m_name);
    // The renderer is created here rather than in the constructor so that the subclass is fully
    // constructed when its createRenderer() runs.
    m_conductor = std::make_unique<Conductor>(
        m_foundry, m_presenter, createRenderer(m_foundry, m_presenter), m_framesInFlight, m_packetQwords);

    const double period = 1.0 / (double)m_foundry.refreshRate();
    while (maxFrames == 0 || m_frame < maxFrames)
    {
        update();
        m_conductor->renderFrame();
        ++m_frame;
        m_time = (double)m_frame * period;
        if (m_frame == 1 || m_frame % 300 == 0)
            std::printf(
                "%s: frame %llu, %llu presented, %llu slot waits, %llu finish waits\n", m_name,
                (unsigned long long)m_frame, (unsigned long long)m_presenter.presentedFrames(),
                (unsigned long long)m_conductor->slotWaits(), (unsigned long long)m_presenter.finishWaits());
    }

    m_conductor.reset();
    std::printf("%s: done after %llu frames\n", m_name, (unsigned long long)m_frame);
    return 0;
}

} // namespace endgame
