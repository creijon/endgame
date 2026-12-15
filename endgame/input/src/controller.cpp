// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "eg/input/controller.h"

#include "eg/core/debug.h"

#include <libpad.h>
#include <loadfile.h>
#include <sifrpc.h>

#include <cstdio>

namespace eg::input {

namespace {

constexpr int SLOT = 0; // a port has one slot unless a multitap is in it

// What libpad and PADMAN share for each port: 256 bytes on a 64-byte boundary, which the IOP
// writes the pad's state into.
alignas(64) char g_padArea[2][256];

bool g_started = false;
bool g_available = false;

// Once a run: the SIF's remote calls, the two modules from the console's ROM, and libpad.
bool startPads()
{
    if (g_started)
        return g_available;
    g_started = true;
    SifInitRpc(0);
    const int sio2 = SifLoadModule("rom0:SIO2MAN", 0, nullptr);
    const int padman = SifLoadModule("rom0:PADMAN", 0, nullptr);
    if (sio2 < 0 || padman < 0)
    {
        std::printf("controller: rom0:SIO2MAN or rom0:PADMAN did not load (%d, %d)\n", sio2, padman);
        return false;
    }
    if (padInit(0) != 1)
    {
        std::printf("controller: padInit failed\n");
        return false;
    }
    g_available = true;
    return true;
}

// Whether the pad can be put into DualShock mode, which is where its sticks report.
bool hasAnalogMode(int port)
{
    const int modes = padInfoMode(port, SLOT, PAD_MODETABLE, -1);
    for (int i = 0; i < modes; ++i)
    {
        if (padInfoMode(port, SLOT, PAD_MODETABLE, i) == PAD_TYPE_DUALSHOCK)
            return true;
    }
    return false;
}

} // namespace

Controller::Controller(int port)
    : m_port(port)
{
    EG_ASSERT(port == 0 || port == 1);
    if (!startPads())
        return;
    if (padPortOpen(m_port, SLOT, g_padArea[m_port]) == 0)
    {
        std::printf("controller: port %d did not open\n", m_port);
        return;
    }
    m_phase = Phase::searching;
    std::printf("controller: port %d open\n", m_port);
}

Controller::~Controller()
{
    if (m_phase != Phase::closed)
        padPortClose(m_port, SLOT);
}

void Controller::release()
{
    m_connected = false;
    m_analog = false;
    m_buttons = 0;
    m_left = Stick{};
    m_right = Stick{};
}

void Controller::poll()
{
    m_previous = m_buttons;
    if (m_phase == Phase::closed)
        return;

    const int state = padGetState(m_port, SLOT);
    if (state != PAD_STATE_STABLE && state != PAD_STATE_FINDCTP1)
    {
        // Unplugged, or still being found, or busy with a request.
        if (state == PAD_STATE_DISCONN)
        {
            if (m_connected)
                std::printf("controller: port %d: pad removed\n", m_port);
            m_phase = Phase::searching;
        }
        release();
        return;
    }

    if (m_phase == Phase::searching)
    {
        if (hasAnalogMode(m_port))
        {
            // Asks for DualShock mode and locks it, so that the pad's own Analog button cannot
            // switch the sticks off. The request is carried out over the next few frames.
            padSetMainMode(m_port, SLOT, PAD_MMODE_DUALSHOCK, PAD_MMODE_LOCK);
            m_phase = Phase::settingMode;
            return;
        }
        m_phase = Phase::ready;
    }
    if (m_phase == Phase::settingMode)
    {
        if (padGetReqState(m_port, SLOT) == PAD_RSTAT_BUSY)
            return;
        m_phase = Phase::ready;
    }

    padButtonStatus status;
    if (padRead(m_port, SLOT, &status) == 0)
    {
        release();
        return;
    }
    if (!m_connected)
        std::printf(
            "controller: port %d: %s pad\n", m_port,
            (status.mode >> 4) == PAD_TYPE_DUALSHOCK ? "an analog" : "a digital");
    m_connected = true;
    m_buttons = (uint16_t)~status.btns; // the pad reports a held button as 0
    m_analog = (status.mode >> 4) == PAD_TYPE_DUALSHOCK;
    if (m_analog)
    {
        // The pad counts down the stick's travel from the top; up is positive here.
        m_left = Stick{axis(status.ljoy_h), -axis(status.ljoy_v)};
        m_right = Stick{axis(status.rjoy_h), -axis(status.rjoy_v)};
    }
    else
    {
        m_left = Stick{};
        m_right = Stick{};
    }
}

} // namespace eg::input
