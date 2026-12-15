// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#pragma once

#include <cstdint>

namespace eg::input {

// One of the two sticks of an analog controller: -1 to 1 on each axis, 0 in the middle, with the
// slack round the middle taken out. x is positive to the right and y positive away from the
// player, which is not how the pad reports it.
struct Stick
{
    float x = 0.0f;
    float y = 0.0f;
};

// A controller in one of the console's two ports. Call poll() once a frame, then read the buttons
// and the sticks as that poll found them. A controller knows nothing of cameras, or of anything
// else it might be driving.
//
// The pad is the IOP's business: its driver is the PADMAN module in the console's ROM, and the EE
// asks it over the SIF. This class reaches it through the ps2sdk's libpad, the one place where
// the framework uses more of the ps2sdk than its kernel calls. The first Controller starts the
// SIF's remote calls and loads the two ROM modules, SIO2MAN and PADMAN.
//
// A pad takes a few frames to be found after it is plugged in, or after the port is opened, and a
// DualShock a few more to be put into analog mode, which this class asks of every pad that can do
// it. poll() never waits for any of that: until a pad is ready, connected() is false, no button is
// held and the sticks are in the middle.
class Controller
{
public:
    // The bits of buttons(): the pad's own, turned over so that 1 is a button held down.
    enum Button : uint16_t
    {
        select = 1 << 0,
        l3 = 1 << 1, // the left stick pressed in
        r3 = 1 << 2,
        start = 1 << 3,
        up = 1 << 4,
        right = 1 << 5,
        down = 1 << 6,
        left = 1 << 7,
        l2 = 1 << 8,
        r2 = 1 << 9,
        l1 = 1 << 10,
        r1 = 1 << 11,
        triangle = 1 << 12,
        circle = 1 << 13,
        cross = 1 << 14,
        square = 1 << 15,
    };

    // How far a stick can be from its middle and still read as 0, as a part of its travel.
    static constexpr float DEAD_ZONE = 0.25f;

    // port is 0 or 1, the console's sockets 1 and 2.
    explicit Controller(int port = 0);
    ~Controller();

    Controller(const Controller &) = delete;
    Controller &operator=(const Controller &) = delete;

    // Reads the pad. Once a frame; it does not wait.
    void poll();

    // A pad is plugged in and has been read.
    bool connected() const { return m_connected; }
    // The pad has sticks and they are switched on. Otherwise both read as the middle.
    bool analog() const { return m_analog; }

    uint16_t buttons() const { return m_buttons; }
    bool held(Button button) const { return (m_buttons & button) != 0; }
    // Held now and not at the poll before.
    bool pressed(Button button) const { return (m_buttons & ~m_previous & button) != 0; }

    const Stick &leftStick() const { return m_left; }
    const Stick &rightStick() const { return m_right; }

    // Anything at all is held or pushed.
    bool active() const
    {
        return m_buttons != 0 || m_left.x != 0.0f || m_left.y != 0.0f || m_right.x != 0.0f || m_right.y != 0.0f;
    }

    // A stick's axis as the pad reports it, 0 to 255 with 128 in the middle, as -1 to 1 with the
    // dead zone taken out and the rest of the travel stretched to fill the range.
    static constexpr float axis(uint8_t raw)
    {
        // 127 steps one way from the middle and 128 the other.
        const float value = ((float)raw - 128.0f) / 127.0f;
        const float size = value < 0.0f ? -value : value;
        if (size <= DEAD_ZONE)
            return 0.0f;
        const float stretched = (size - DEAD_ZONE) / (1.0f - DEAD_ZONE);
        const float clamped = stretched > 1.0f ? 1.0f : stretched;
        return value < 0.0f ? -clamped : clamped;
    }

private:
    enum class Phase
    {
        closed,      // the pad library or the port could not be opened: nothing is ever read
        searching,   // no pad has been found yet
        settingMode, // analog mode has been asked for
        ready
    };

    void release();

    int m_port;
    Phase m_phase = Phase::closed;
    bool m_connected = false;
    bool m_analog = false;
    uint16_t m_buttons = 0;
    uint16_t m_previous = 0;
    Stick m_left;
    Stick m_right;
};

} // namespace eg::input
