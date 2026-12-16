// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "core/sphere.h"

namespace eg {

Sphere Sphere::merge(
    const Sphere &a,
    const Sphere &b)
{
    if (a.radius < 0.0f)
        return b;
    if (b.radius < 0.0f)
        return a;
    const Vec3 separation = b.center - a.center;
    const float distance = std::sqrt(dot(separation, separation));
    if (distance + b.radius <= a.radius)
        return a;
    if (distance + a.radius <= b.radius)
        return b;
    const float radius = (distance + a.radius + b.radius) * 0.5f;
    return {a.center + separation * ((radius - a.radius) / distance), radius};
}

} // namespace eg
