// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// Cameras: where the eye is and which way it looks, and the view matrix that follows. A camera
// knows nothing of controllers; whoever owns one turns and moves it, from a pad (controller.h),
// from the clock, or from both.

#pragma once

#include "eg/core/math.h"

#include <cmath>

namespace eg::graphics {

// A camera that can stand anywhere and look anywhere but straight up or down: a position, and the
// direction it looks in as two angles. The world is Godot's, y up and right-handed, and with both
// angles at zero the camera looks along -z with +x to its right.
struct FlyCamera
{
    // How near to straight up or down it may look, in radians: lookAt() needs the view direction
    // and the world's up to stay apart.
    static constexpr float PITCH_LIMIT = 1.5f;

    Vec3 position{};
    float yaw = 0.0f;   // radians about the y axis; positive turns to the right
    float pitch = 0.0f; // radians above the horizon; negative looks down

    // The unit vector it looks along.
    Vec3 forward() const
    {
        const float level = std::cos(pitch);
        return {level * std::sin(yaw), std::sin(pitch), -level * std::cos(yaw)};
    }

    // The unit vector to its right, which is always level.
    Vec3 right() const { return {std::cos(yaw), 0.0f, std::sin(yaw)}; }

    // Turns it by these angles, in radians: to the right, and upwards.
    void turn(
        float right,
        float up)
    {
        // The yaw is kept within one turn of zero so that it stays precise over a long run.
        constexpr float TURN = 6.28318531f;
        yaw = std::fmod(yaw + right, TURN);
        pitch += up;
        pitch = pitch > PITCH_LIMIT ? PITCH_LIMIT : pitch < -PITCH_LIMIT ? -PITCH_LIMIT : pitch;
    }

    // Moves it by these distances: along the way it looks, to its right, and straight up.
    void move(
        float ahead,
        float sideways,
        float up)
    {
        position = position + forward() * ahead + right() * sideways + Vec3{0.0f, up, 0.0f};
    }

    // World space to eye space.
    Mat4 view() const { return lookAt(position, position + forward(), Vec3{0.0f, 1.0f, 0.0f}); }
};

} // namespace eg::graphics
