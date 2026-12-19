// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "geo/geo.h"

namespace eg::geo {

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

Frustum::Frustum(
    const Transform &transform,
    float fovY,
    float aspect,
    float nearPlane,
    float farPlane)
    : eye(transform.position)
    , ahead(transform.direction(
          Vec3{
              0.0f,
              0.0f,
              -1.0f}))
    , right(transform.direction(
          Vec3{
              1.0f,
              0.0f,
              0.0f}))
    , up(transform.direction(
          Vec3{
              0.0f,
              1.0f,
              0.0f}))
    , nearPlane(nearPlane)
    , farPlane(farPlane)
{
    // A side plane goes through the eye, at the half angle of the view to the way ahead.
    const float tanY = std::tan(fovY * 0.5f);
    const float tanX = tanY * aspect;
    cosX = 1.0f / std::sqrt(1.0f + tanX * tanX);
    sinX = tanX * cosX;
    cosY = 1.0f / std::sqrt(1.0f + tanY * tanY);
    sinY = tanY * cosY;
    setGuardBand(1.0f, 1.0f);
}

void Frustum::setGuardBand(
    float scaleX,
    float scaleY)
{
    const float tanX = sinX / cosX * scaleX;
    const float tanY = sinY / cosY * scaleY;
    guardCosX = 1.0f / std::sqrt(1.0f + tanX * tanX);
    guardSinX = tanX * guardCosX;
    guardCosY = 1.0f / std::sqrt(1.0f + tanY * tanY);
    guardSinY = tanY * guardCosY;
}

} // namespace eg::geo
