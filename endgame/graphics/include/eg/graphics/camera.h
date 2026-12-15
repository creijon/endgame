// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// The render camera: an eye in the world and a lens, and the two matrices that follow. It does not
// move by itself and knows nothing of controllers: whatever moves it gives it a transform, usually one
// of dynamics' camera controllers (eg/dynamics/camera_controller.h).

#pragma once

#include "eg/core/math.h"
#include "eg/core/transform.h"

namespace eg::graphics {

struct Camera
{
    // Where the eye is and which way round: it looks along its own -z with its own +y on top, as a
    // Godot camera does. The scale has no part in the picture.
    Transform transform;

    // The lens: the vertical field of view in radians, the picture's width over its height, and
    // the distances of the near and far planes.
    float fovY = 45.0f * 3.14159265f / 180.0f;
    float aspect = 4.0f / 3.0f;
    float nearPlane = 1.0f;
    float farPlane = 100.0f;

    // World space to eye space: the transform undone.
    Mat4 view() const
    {
        Transform eye = transform;
        eye.scale = 1.0f;
        return eye.inverse().matrix();
    }

    // Eye space to clip space.
    Mat4 projection() const { return perspective(fovY, aspect, nearPlane, farPlane); }
};

} // namespace eg::graphics
