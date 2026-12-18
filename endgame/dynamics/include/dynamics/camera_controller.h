// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// Camera controllers: each moves a point of view round the world in its own way, from the pad or
// from whatever sets its members, and says where it has got to as a Transform, looking along its own -z
// with its own +y on top. They know nothing of rendering: a graphics::Camera is given the transform
// (graphics/camera.h).
//
// The world has z up (core/math.h), so a camera that stands level is a quarter turn about x from
// the world's axes: its own +y, the top of the picture, is the world's +z, and it looks along the
// world's +y. Both controllers start from there.

#pragma once

#include "core/math.h"
#include "core/transform.h"
#include "input/controller.h"

#include <cmath>

namespace eg::dynamics {

class CameraController
{
public:
    virtual ~CameraController() = default;

    // One frame of the player's input: the pad as it was last polled, and the frame's length.
    virtual void update(
        const input::Controller &pad,
        float seconds) = 0;

    virtual Transform transform() const = 0;

protected:
    // From the world's axes to a camera standing level and looking along the world's +y: this
    // much about x.
    static constexpr float QUARTER_TURN = 1.57079633f;
};

// Stands anywhere and looks anywhere but straight up or down: a position, and the direction it
// looks in as two angles. With both angles at zero it looks along +y, level, with +x to its right.
//
// On the pad: the left stick moves it forwards, backwards and sideways, the right stick turns it
// and looks up and down, R1 and L1 move it straight up and down, and R2 held makes it fast. A pad
// without sticks moves with the direction buttons, turns with square and circle and looks up and
// down with triangle and cross.
class FreeCameraController : public CameraController
{
public:
    // How near to straight up or down it may look, in radians: the view direction and the world's
    // up have to stay apart.
    static constexpr float PITCH_LIMIT = 1.5f;

    Vec3 position{};
    float yaw = 0.0f;   // radians about the z axis, clockwise from above: positive turns to the right
    float pitch = 0.0f; // radians above the horizon; negative looks down

    float moveSpeed = 6.0f; // world units a second
    float turnSpeed = 1.5f; // radians a second
    float fast = 4.0f;      // times moveSpeed, with R2 held

    // The unit vector it looks along.
    Vec3 forward() const
    {
        const float level = std::cos(pitch);
        return {level * std::sin(yaw), level * std::cos(yaw), std::sin(pitch)};
    }

    // The unit vector to its right, which is always level.
    Vec3 right() const { return {std::cos(yaw), -std::sin(yaw), 0.0f}; }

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
        position = position + forward() * ahead + right() * sideways + WORLD_UP * up;
    }

    void update(
        const input::Controller &pad,
        float seconds) override;

    // Stood up and pitched about its own x, then the yaw about the world's z.
    Transform transform() const override
    {
        const Quat turned = Quat::axisAngle(WORLD_UP, -yaw);
        const Quat tilted = Quat::axisAngle(WORLD_RIGHT, QUARTER_TURN + pitch);
        return {position, 1.0f, turned * tilted};
    }
};

// On a sphere round a point, looking at the point: the point, the distance, and where on the
// sphere as two angles.
//
// On the pad: either stick, or the direction buttons, takes it round the point and over it, and R1
// and L1 bring it nearer and further.
class OrbitCameraController : public CameraController
{
public:
    static constexpr float ELEVATION_LIMIT = 1.5f; // radians: short of straight above or below

    Vec3 target{};
    float distance = 1.0f;
    float azimuth = 0.0f;   // radians round the z axis, from -y towards +x
    float elevation = 0.0f; // radians above the horizon

    float orbitSpeed = 1.5f; // radians a second
    float zoomSpeed = 1.0f;  // of the distance a second
    float nearest = 0.0f;    // the distance's limits; furthest 0 for none
    float furthest = 0.0f;

    // The unit vector from the target to the eye.
    Vec3 direction() const
    {
        const float level = std::cos(elevation);
        return {level * std::sin(azimuth), -level * std::cos(azimuth), std::sin(elevation)};
    }

    Vec3 eye() const { return target + direction() * distance; }

    // Takes it round by these angles, in radians, and multiplies the distance.
    void orbit(
        float round,
        float over,
        float scale)
    {
        constexpr float TURN = 6.28318531f;
        azimuth = std::fmod(azimuth + round, TURN);
        elevation += over;
        elevation = elevation > ELEVATION_LIMIT    ? ELEVATION_LIMIT
                    : elevation < -ELEVATION_LIMIT ? -ELEVATION_LIMIT
                                                   : elevation;
        distance *= scale;
        if (distance < nearest)
            distance = nearest;
        if (furthest > 0.0f && distance > furthest)
            distance = furthest;
    }

    void update(
        const input::Controller &pad,
        float seconds) override;

    // At the eye, stood up and tilted down at the target, then turned round the world's z to face it.
    Transform transform() const override
    {
        const Quat turned = Quat::axisAngle(WORLD_UP, azimuth);
        const Quat tilted = Quat::axisAngle(WORLD_RIGHT, QUARTER_TURN - elevation);
        return {eye(), 1.0f, turned * tilted};
    }
};

} // namespace eg::dynamics
