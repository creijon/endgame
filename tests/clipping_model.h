// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// What samples/src/s02_clipping_vu1.vcl should write for a vertex, in plain C++ from the
// description at the top of that file: the reference the tests compare against. The host test
// checks it against cases worked out by hand; tests/ee_clipping.cpp compares what VU1 really wrote
// with it. It keeps the three vertices' flags as three numbers and asks the two questions of them
// directly, where the microprogram has the clipping flag register and some integer arithmetic.
// cuts() and fan() are the clipper: whether a triangle is cut at the near plane, and the fan that
// is drawn in its place.
//
// The arithmetic is done in the microprogram's order, but a VU does not round as the EE's FPU or
// the host does. For a coordinate that is a unit in the last place; for a flag it is all or
// nothing, so the model also says when a vertex is too near a plane for its flag to be relied on.

#pragma once

#include "s02_clipping_vu1.h"

#include <cmath>
#include <cstdint>

namespace clipping_model {

// CLIP's six flags, as they stand in the clipping flag register for one vertex.
enum Flag : uint32_t
{
    right = 1 << 0, // x > w: clip space's x and y are the guard band's
    left = 1 << 1,  // x < -w
    above = 1 << 2, // y > w: clip space's y is up
    below = 1 << 3, // y < -w
    far = 1 << 4,   // z > w
    near = 1 << 5,  // z < -w
};

// A group as it lies in VU memory: eight qwords, mesh.h.
struct Group
{
    float x[4], y[4], z[4];
    uint32_t kick[4];
    uint32_t rgba[4][4];
};
static_assert(
    sizeof(Group) == 8 * 16,
    "a group with positions and colours is eight qwords");

// A vertex as the microprogram leaves it for the GS.
struct Vertex
{
    uint32_t rgba[4]; // the RGBAQ qword: the mesh's, as it was
    int32_t xyz[3];   // the XYZ2 qword: x and y in sixteenths of a pixel, z
    bool adc;         // bit 15 of its fourth word: the vertex draws nothing

    float clip[4];     // where it is in clip space
    bool noKick;       // the mesh says it completes no triangle
    uint32_t flags;    // what CLIP made of it
    bool flagsCertain; // false when a coordinate is within rounding of a plane
    bool adcCertain;   // the flags of all three vertices behind adc are certain
    bool inRange;      // the GS can hold its x and y, and its z is a Z
};

// What goes from one vertex of a packet to the next: the flags of the two vertices before. A
// packet starts with none, which is as good as anything, since its first two vertices never draw.
struct History
{
    uint32_t flags[2] = {0, 0}; // the vertex before, and the one before that
    bool certain[2] = {true, true};
};

// FTOI4 rounds towards zero.
inline int32_t ftoi4(float f) { return (int32_t)(f * 16.0f); }

inline Vertex vertex(
    const clipping_vu1::Constants &c,
    const Group &group,
    int lane,
    History &history)
{
    Vertex v{};
    for (int i = 0; i < 4; ++i)
        v.rgba[i] = group.rgba[lane][i];

    const float (*m)[4] = c.objectToClip.m;
    float *clip = v.clip;
    for (int row = 0; row < 4; ++row)
        clip[row] = m[0][row] * group.x[lane] + m[1][row] * group.y[lane] + m[2][row] * group.z[lane] + m[3][row];

    // CLIP compares x, y and z with |w|.
    const float w = std::fabs(clip[3]);
    v.flagsCertain = true;
    for (int axis = 0; axis < 3; ++axis)
    {
        if (clip[axis] > w)
            v.flags |= 1u << (2 * axis);
        if (clip[axis] < -w)
            v.flags |= 2u << (2 * axis);
        if (std::fabs(std::fabs(clip[axis]) - w) <= 4e-6f * (w + 1.0f))
            v.flagsCertain = false;
    }

    // The triangle this vertex completes, of it and the two before: left out if any of the three
    // is beyond the near or the far plane, or if all three are outside the same plane.
    const uint32_t any = v.flags | history.flags[0] | history.flags[1];
    const uint32_t all = v.flags & history.flags[0] & history.flags[1];
    const bool noKick = (group.kick[lane] & 0x8000) != 0;
    v.noKick = noKick;
    v.adc = noKick || (any & (near | far)) != 0 || all != 0;
    v.adcCertain = v.flagsCertain && history.certain[0] && history.certain[1];
    history.certain[1] = history.certain[0];
    history.certain[0] = v.flagsCertain;
    history.flags[1] = history.flags[0];
    history.flags[0] = v.flags;

    // Clip space to GS space and the divide. A vertex beyond the near plane has a w that is not
    // worth dividing by, and one far outside the guard band a quotient no integer holds: such a
    // vertex is never part of a drawn triangle, and its coordinates are not compared.
    float gs[3];
    const float q = 1.0f / clip[3];
    for (int i = 0; i < 3; ++i)
        gs[i] = (clip[i] * c.gsScale[i] + c.gsOffset[i] * clip[3]) * q;
    const bool behind = (v.flags & near) != 0 || clip[3] <= 0.0f;
    v.inRange = !behind && (v.flags & far) == 0 && std::fabs(gs[0] - 2048.0f) <= clipping_vu1::GS_REACH &&
                std::fabs(gs[1] - 2048.0f) <= clipping_vu1::GS_REACH;
    if (v.inRange)
        for (int i = 0; i < 3; ++i)
            v.xyz[i] = ftoi4(gs[i]);
    return v;
}

// A cut triangle as the clipper leaves it in a fan buffer: three or four vertices, all in the
// colour of the triangle's last vertex, the first the one that was furthest from the camera.
struct Fan
{
    uint32_t count;
    uint32_t rgba[4];
    int32_t xyz[4][3];
    bool certain; // false when rounding could change which vertex is first, or which are cut off
};

// Whether the clipper cuts the triangle that c completes, of a, b and c in the packet's order: it
// has a vertex beyond the near plane, the mesh draws it, and it is not left out for good, with a
// vertex beyond the far plane or all three outside the same plane.
inline bool cuts(
    const Vertex &a,
    const Vertex &b,
    const Vertex &c)
{
    const uint32_t any = a.flags | b.flags | c.flags;
    const uint32_t all = a.flags & b.flags & c.flags;
    return !c.noKick && (any & near) != 0 && (any & far) == 0 && all == 0;
}

// The fan for a triangle that cuts() says is cut.
inline Fan fan(
    const clipping_vu1::Constants &k,
    const Vertex &a,
    const Vertex &b,
    const Vertex &c)
{
    Fan f{};
    for (int i = 0; i < 4; ++i)
        f.rgba[i] = c.rgba[i];
    f.certain = a.flagsCertain && b.flagsCertain && c.flagsCertain;

    // Turned until the first vertex is the furthest, the one with the largest w.
    const Vertex *v[3] = {&a, &b, &c};
    int first = 0;
    for (int turns = 0; turns < 2; ++turns)
    {
        const float w1 = v[(first + 1) % 3]->clip[3];
        const float w2 = v[(first + 2) % 3]->clip[3];
        if (v[first]->clip[3] < (w1 > w2 ? w1 : w2))
            first = (first + 1) % 3;
    }
    for (int i = 1; i < 3; ++i)
    {
        const float w0 = v[first]->clip[3];
        if (std::fabs(w0 - v[(first + i) % 3]->clip[3]) <= 4e-6f * (std::fabs(w0) + 1.0f))
            f.certain = false; // as good as a tie: either could come first
    }

    // Round the three edges: a vertex that is inside the plane, and the point where an edge
    // crosses it, worked out from the inside vertex towards the outside one.
    float points[4][4];
    for (int e = 0; e < 3 && f.count < 4; ++e)
    {
        const float *p = v[(first + e) % 3]->clip;
        const float *n = v[(first + e + 1) % 3]->clip;
        const float insideP = p[3] + p[2];
        const float insideN = n[3] + n[2];
        const bool outP = insideP < 0.0f;
        const bool outN = insideN < 0.0f;
        if (!outP)
        {
            for (int i = 0; i < 4; ++i)
                points[f.count][i] = p[i];
            ++f.count;
        }
        if (outP != outN && f.count < 4)
        {
            const float *in = outP ? n : p;
            const float *out = outP ? p : n;
            const float q = outP ? insideN / (insideN - insideP) : insideP / (insideP - insideN);
            for (int i = 0; i < 4; ++i)
                points[f.count][i] = in[i] + (out[i] - in[i]) * q;
            ++f.count;
        }
    }

    for (uint32_t j = 0; j < f.count; ++j)
    {
        const float q = 1.0f / points[j][3];
        for (int i = 0; i < 3; ++i)
            f.xyz[j][i] = ftoi4((points[j][i] * k.gsScale[i] + k.gsOffset[i] * points[j][3]) * q);
    }
    return f;
}

} // namespace clipping_model
