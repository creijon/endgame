// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#pragma once

#include "core/math.h"
#include "core/transform.h"

namespace eg::geo {

struct Ray final
{
    Vec3 origin{};
    Vec3 direction{0.0f, 0.0f, 1.0f};

    Ray() = default;
    Ray(Vec3 const& origin, Vec3 const& direction)
        : origin(origin), direction(direction)
    {}

    Vec3 calcPos(float t) const { return origin + direction * t; }
};

struct Edge final
{
    Vec3 v0{};
    Vec3 v1{};

    Edge() = default;
    Edge(Vec3 const& v0, Vec3 const& v1)
        : v0(v0), v1(v1)
    {}

    Vec3 axis() const { return v1 - v0; }
    Vec3 center() const { return (v0 + v1) * 0.5f; }
    Vec3 calcDirection() const
    {
        Vec3 a = axis();
        float magSqr = dot(a, a);
        if (magSqr > 0.0f)
            return normalize(a);
        return Vec3{0.0f, 0.0f, 1.0f};
    }
};

struct Plane final
{
    Vec3 normal{0.0f, 0.0f, 1.0f};
    float distance{0.0f};

    Plane() = default;
    Plane(Vec3 const& normal, float distance)
        : normal(normal), distance(distance)
    {}

    float signedDistance(Vec3 const& point) const { return dot(normal, point) - distance; }
    Vec3 project(Vec3 const& point) const { return point - normal * signedDistance(point); }
};

static_assert(sizeof(Plane) == 16, "Plane must be four floats");

struct Aabb final
{
    Vec3 center{};
    Vec3 extents{};

    Aabb() = default;
    Aabb(Vec3 const& center, Vec3 const& extents)
        : center(center), extents(extents)
    {}

    Vec3 size() const { return extents * 2.0f; }
    Vec3 min() const { return center - extents; }
    Vec3 max() const { return center + extents; }

    void setMinMax(Vec3 const& minimum, Vec3 const& maximum)
    {
        extents = (maximum - minimum) * 0.5f;
        center = minimum + extents;
    }
};

// A bounding sphere. A radius below zero is no sphere at all, which is how one starts: merge()
// passes over it, and a scene node with nothing of its own to enclose keeps it.
struct Sphere final
{
    static constexpr float NO_BOUND = -1.0f;

    // The smallest sphere round both.
    static Sphere merge(
        const Sphere &a,
        const Sphere &b);

    Vec3 center{};
    float radius = NO_BOUND;
};

static_assert(sizeof(Sphere) == 16, "Sphere must be four floats");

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

// A camera's view volume, for the cull. The camera looks along its own -z with its own +y on top,
// as graphics::Camera does.
struct Frustum final
{
    // The camera's transform (its scale is ignored) and its lens: vertical field of view in
    // radians, width over height, near and far distances.
    Frustum(
        const Transform &transform,
        float fovY,
        float aspect,
        float nearPlane,
        float farPlane);

    // False if the sphere is wholly outside one of the six planes. No sphere is always seen.
    bool contains(const Sphere &sphere) const
    {
        if (sphere.radius < 0.0f)
            return true;
        const Vec3 d = sphere.center - eye;
        const float z = dot(d, ahead);
        const float x = std::fabs(dot(d, right));
        const float y = std::fabs(dot(d, up));
        const float r = sphere.radius;
        return z + r >= nearPlane && z - r <= farPlane && x * cosX - z * sinX <= r && y * cosY - z * sinY <= r;
    }

    // Widens the side planes needsClipping() asks about: the tangent of each half angle times
    // these. 1 and 1 (the default) is the view itself.
    void setGuardBand(
        float scaleX,
        float scaleY);

    // True unless the sphere is wholly inside the near plane and the guard band's four sides
    // ([t109]). The far plane is not asked. No sphere always needs clipping.
    bool needsClipping(const Sphere &sphere) const
    {
        if (sphere.radius < 0.0f)
            return true;
        const Vec3 d = sphere.center - eye;
        const float z = dot(d, ahead);
        const float x = std::fabs(dot(d, right));
        const float y = std::fabs(dot(d, up));
        const float r = sphere.radius;
        return z - r < nearPlane || x * guardCosX - z * guardSinX > -r || y * guardCosY - z * guardSinY > -r;
    }

    Vec3 eye;
    Vec3 ahead, right, up; // unit vectors
    float nearPlane, farPlane;
    float cosX, sinX;           // of the half angle of the view, across
    float cosY, sinY;           // and up
    float guardCosX, guardSinX; // of the guard band's half angles
    float guardCosY, guardSinY;
};

} // namespace eg::geo
