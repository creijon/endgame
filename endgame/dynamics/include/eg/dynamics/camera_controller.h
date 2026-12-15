// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// Camera controllers: each moves a point of view round the world in its own way, from the pad or
// from whatever sets its members, and says where it has got to as a Transform, looking along its own -z
// with its own +y on top. They know nothing of rendering: a graphics::Camera is given the transform
// (eg/graphics/camera.h).

#pragma once

#include "eg/core/math.h"
#include "eg/core/transform.h"
#include "eg/input/controller.h"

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
};

// Stands anywhere and looks anywhere but straight up or down: a position, and the direction it
// looks in as two angles. With both angles at zero it looks along -z with +x to its right.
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
    float yaw = 0.0f;   // radians about the y axis; positive turns to the right
    float pitch = 0.0f; // radians above the horizon; negative looks down

    float moveSpeed = 6.0f; // world units a second
    float turnSpeed = 1.5f; // radians a second
    float fast = 4.0f;      // times moveSpeed, with R2 held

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

    void update(
        const input::Controller &pad,
        float seconds) override;

    // The yaw about the world's y, then the pitch about its own x.
    Transform transform() const override
    {
        const Quat turned = Quat::axisAngle(Vec3{0.0f, 1.0f, 0.0f}, -yaw);
        const Quat tilted = Quat::axisAngle(Vec3{1.0f, 0.0f, 0.0f}, pitch);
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
    float azimuth = 0.0f;   // radians round the y axis, from +z towards +x
    float elevation = 0.0f; // radians above the horizon

    float orbitSpeed = 1.5f; // radians a second
    float zoomSpeed = 1.0f;  // of the distance a second
    float nearest = 0.0f;    // the distance's limits; furthest 0 for none
    float furthest = 0.0f;

    // The unit vector from the target to the eye.
    Vec3 direction() const
    {
        const float level = std::cos(elevation);
        return {level * std::sin(azimuth), std::sin(elevation), level * std::cos(azimuth)};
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

    // At the eye, turned round the world's y to face the target and tilted down at it.
    Transform transform() const override
    {
        const Quat turned = Quat::axisAngle(Vec3{0.0f, 1.0f, 0.0f}, azimuth);
        const Quat tilted = Quat::axisAngle(Vec3{1.0f, 0.0f, 0.0f}, -elevation);
        return {eye(), 1.0f, turned * tilted};
    }
};

} // namespace eg::dynamics
