// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#pragma once

#include "math.h"
#include "transform.h"

namespace eg {

// A bounding sphere. A radius below zero is no sphere at all, which is how one starts: merge()
// passes over it, and a scene node with nothing of its own to enclose keeps it.
struct Sphere
{
    static constexpr float NO_BOUND = -1.0f;

    // The smallest sphere round both.
    static Sphere merge(
        const Sphere &a,
        const Sphere &b);

    Vec3 center{};
    float radius = NO_BOUND;
};

static_assert(
    sizeof(Sphere) == 16,
    "Sphere must be four floats");

// The sphere in the space the transform takes it to: transform * sphere, as with matrices and
// points. No sphere stays no sphere.
inline Sphere operator*(
    const Transform &transform,
    const Sphere &sphere)
{
    Sphere s;
    s.center = transform.point(sphere.center);
    s.radius = sphere.radius * transform.scale;
    return s;
}

} // namespace eg
