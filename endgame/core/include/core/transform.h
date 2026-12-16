// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// The basic transform supported by Endgame: a position, a scale and an orientation.
//   position: the translation
//   scale: uniform around position
//   orientation: quaternion, which is a rotation about an axis by an angle.
// Fits into two aligned qwords, so that it can be passed to the renderer as a single uniform.  This is enforced.

#pragma once

#include "core/math.h"

namespace eg {

// Two qwords: the position with the scale in its fourth lane, and the orientation. A point is
// scaled, then turned, then moved.
struct Transform final
{
    Vec3 position{};
    float scale = 1.0f;
    Quat orientation = Quat::identity();

    // A point, or a direction, of this transform's space in its parent's.
    Vec3 point(const Vec3 &p) const { return position + rotate(orientation, p * scale); }
    Vec3 direction(const Vec3 &d) const { return rotate(orientation, d); }

    // The same as a matrix, for the renderer.
    Mat4 matrix() const
    {
        // TODO: for perf it might be better to integrate scale into version of the rotation function.
        Mat4 r = rotation(orientation);
        for (int c = 0; c < 3; ++c)
            for (int row = 0; row < 3; ++row)
                r.m[c][row] *= scale;
        r.m[3][0] = position.x;
        r.m[3][1] = position.y;
        r.m[3][2] = position.z;
        return r;
    }

    // The transform that undoes this one.
    Transform inverse() const
    {
        Transform r;
        r.scale = 1.0f / scale;
        r.orientation = conjugate(orientation);
        r.position = rotate(r.orientation, position * -r.scale);
        return r;
    }
};

static_assert(
    sizeof(Transform) == 32 && alignof(Transform) == 16,
    "Transform must be two aligned qwords");

// A child's transform in its parent's parent's space: parent * child, as with matrices.
inline Transform operator*(
    const Transform &parent,
    const Transform &child)
{
    Transform r;
    r.position = parent.point(child.position);
    r.scale = parent.scale * child.scale;
    r.orientation = parent.orientation * child.orientation;
    return r;
}

} // namespace eg
