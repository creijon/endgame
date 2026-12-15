// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "eg/dynamics/camera_controller.h"

namespace eg::dynamics {

namespace {

using input::Controller;

// Two buttons as one axis: 1, -1, or 0 for neither or both.
float pair(
    const Controller &pad,
    Controller::Button positive,
    Controller::Button negative)
{
    return (pad.held(positive) ? 1.0f : 0.0f) - (pad.held(negative) ? 1.0f : 0.0f);
}

} // namespace

void FreeCameraController::update(
    const Controller &pad,
    float seconds)
{
    // The sticks, and for a pad without them the buttons, which read as a stick pushed home.
    float ahead = pad.leftStick().y;
    float sideways = pad.leftStick().x;
    float turnRight = pad.rightStick().x;
    float lookUp = pad.rightStick().y;
    if (!pad.analog())
    {
        ahead = pair(pad, Controller::up, Controller::down);
        sideways = pair(pad, Controller::right, Controller::left);
        turnRight = pair(pad, Controller::circle, Controller::square);
        lookUp = pair(pad, Controller::triangle, Controller::cross);
    }
    const float up = pair(pad, Controller::r1, Controller::l1);
    const float step = moveSpeed * (pad.held(Controller::r2) ? fast : 1.0f) * seconds;
    turn(turnRight * turnSpeed * seconds, lookUp * turnSpeed * seconds);
    move(ahead * step, sideways * step, up * step);
}

void OrbitCameraController::update(
    const Controller &pad,
    float seconds)
{
    // Both sticks and the direction buttons do the same, whichever is pushed furthest.
    const auto furthestOf = [](float a, float b, float c) {
        const auto size = [](float v) { return v < 0.0f ? -v : v; };
        const float ab = size(a) >= size(b) ? a : b;
        return size(ab) >= size(c) ? ab : c;
    };
    const float round =
        furthestOf(pad.leftStick().x, pad.rightStick().x, pair(pad, Controller::right, Controller::left));
    const float over = furthestOf(pad.leftStick().y, pad.rightStick().y, pair(pad, Controller::up, Controller::down));
    const float away = pair(pad, Controller::l1, Controller::r1);
    orbit(round * orbitSpeed * seconds, over * orbitSpeed * seconds, 1.0f + away * zoomSpeed * seconds);
}

} // namespace eg::dynamics
