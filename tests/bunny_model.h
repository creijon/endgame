// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// What samples/src/s04_bunny_vu1.vcl should write for a group of four vertices, in plain C++ from
// the description at the top of that file: the reference the tests compare against. The host test
// checks it against cases worked out by hand; tests/ee_bunny.cpp compares what VU1 really wrote
// with it. The arithmetic is done in the microprogram's order, but a VU does not round as the EE's
// FPU or the host does, so the comparison allows for the last unit.

#pragma once

#include "s04_bunny_vu1.h"

#include <cstdint>
#include <cstring>

namespace bunny_model {

// A vertex as the microprogram leaves it for the GS, a word a field.
struct Vertex
{
    int32_t rgba[4]; // the RGBAQ qword: r g b a
    int32_t xyz[3];  // the XYZ2 qword: x and y in sixteenths of a pixel, z
    uint32_t adc;    // and its fourth word: bit 15 set if the vertex draws nothing
};

// A group as it lies in VU memory: seven qwords, mesh.h.
struct Group
{
    float x[4], y[4], z[4];
    uint32_t kick[4];
    float nx[4], ny[4], nz[4];
};
static_assert(
    sizeof(Group) == 7 * 16,
    "a group with positions and normals is seven qwords");

inline float max(
    float a,
    float b)
{
    return a > b ? a : b;
}

inline float min(
    float a,
    float b)
{
    return a < b ? a : b;
}

// FTOI0 and FTOI4 round towards zero.
inline int32_t ftoi0(float f) { return (int32_t)f; }
inline int32_t ftoi4(float f) { return (int32_t)(f * 16.0f); }

// How lit a vertex is and how much of the highlight it has, both 0 to 1.
struct Light
{
    float lit;
    float shine;
};

inline Light light(
    const bunny_vu1::Constants &c,
    float nx,
    float ny,
    float nz)
{
    const float nDotL = nx * c.toLight[0] + ny * c.toLight[1] + nz * c.toLight[2];
    const float nDotV2 = nx * c.toViewer2[0] + ny * c.toViewer2[1] + nz * c.toViewer2[2];
    const float rDotV = nDotL * nDotV2 - c.lightDotViewer[0];
    const float gate = c.toLight[3];
    float shine = max(min(rDotV, nDotL * gate), 0.0f);
    for (int squaring = 0; squaring < 4; ++squaring)
        shine *= shine;
    return {max(nDotL, 0.0f), shine};
}

inline Vertex vertex(
    const bunny_vu1::Constants &c,
    const Group &group,
    int lane)
{
    Vertex v{};
    const Light l = light(c, group.nx[lane], group.ny[lane], group.nz[lane]);
    for (int i = 0; i < 4; ++i)
        v.rgba[i] = ftoi0(c.ambient[i] + c.diffuse[i] * l.lit + c.specular[i] * l.shine);

    const float (*m)[4] = c.objectToGs.m;
    float p[4];
    for (int row = 0; row < 4; ++row)
        p[row] = m[0][row] * group.x[lane] + m[1][row] * group.y[lane] + m[2][row] * group.z[lane] + m[3][row];
    const float q = 1.0f / p[3];
    for (int i = 0; i < 3; ++i)
        v.xyz[i] = ftoi4(p[i] * q);

    // ILW takes the kick word's low half and MFIR sign extends it.
    v.adc = (uint32_t)(int32_t)(int16_t)(group.kick[lane] & 0xFFFF);
    return v;
}

} // namespace bunny_model
