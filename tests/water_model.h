// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// What samples/src/s12_water_vu1.vcl should write for a vertex, in plain C++ from the description
// at the top of that file: the reference the tests compare against ([t012]).
// - The host test checks it against the waves, the reflection and the sky lookup worked out with
//   the library's sin, cos and pow, and against cases worked out by hand.
// - tests/ee_water.cpp compares what VU1 really wrote with it.
//
// The arithmetic is in the microprogram's order, but a VU does not round as the EE's FPU or the
// host does:
// - a colour or a coordinate may differ by a unit or two, S, T and Q in their last places;
// - a clip flag is all or nothing, so the model says when a vertex is too near a plane for its
//   flag to be relied on.

#pragma once

#include "s12_water_vu1.h"

#include <bit>
#include <cmath>
#include <cstdint>

namespace water_model {

// CLIP's six flags, as they stand in the clipping flag register for one vertex.
enum Flag : uint32_t
{
    right = 1 << 0, // x > w: clip space's x and y are the GS's range, not the screen
    left = 1 << 1,  // x < -w
    above = 1 << 2, // y > w: clip space's y is up
    below = 1 << 3, // y < -w
    far = 1 << 4,   // z > w
    near = 1 << 5,  // z < -w
};

// A vertex as the microprogram leaves it for the GS, and what led to it.
struct Vertex final
{
    float stq[3];     // the ST qword: S, T and Q, each already divided by w
    int32_t rgba[4];  // the RGBAQ qword: r g b a
    int32_t xyz[3];   // the XYZ2 qword: x and y in sixteenths of a pixel, z
    uint32_t adcWord; // and its fourth word, of which the GS reads bit 15: the vertex draws nothing
    bool adc;         // that bit

    float fromEye[3];    // where the waves put it, from the eye
    float normal[3];     // pointing down, not of length 1, its tilt already faded by distance
    float reflection[3]; // the view reflected, not of length 1
    float divisor;       // the paraboloid's: the reflection's length, and its z where that is up
    float cosView;       // between the view and the normal, as the bits make it
    float reflects;      // the Fresnel term

    float clip[4];          // where it is in clip space
    uint32_t flags;         // what CLIP made of it
    uint32_t triangleFlags; // and of it and the two vertices before: what FCAND reads
    bool flagsCertain;      // false when a coordinate is within rounding of a plane
    bool adcCertain;        // the flags of all three vertices behind adc are certain
    bool inside;            // inside the clip volume: only then are its x, y and z worth having
};

// What goes from one vertex of a strip to the next: the flags of the two vertices before. A strip
// starts with none, which is as good as anything, since its first two vertices never draw.
struct History final
{
    uint32_t flags[2] = {0, 0}; // the vertex before, and the one before that
    bool certain[2] = {true, true};
};

// A strip as it lies in VU memory, and as the microprogram steps along it: xs grows by a group's
// step after each group.
struct Strip final
{
    float xs[4];
    float ys[4];
};

inline Strip strip(
    float x,
    float y)
{
    using water_vu1::CELL;
    return {{x, x, x + CELL, x + CELL}, {y, y + CELL, y, y + CELL}};
}

inline void nextGroup(
    Strip &s,
    const water_vu1::Constants &c)
{
    for (float &x : s.xs)
        x += c.numbers[0];
}

inline float max(
    float a,
    float b)
{
    return a > b ? a : b;
}

// FTOI0 and FTOI4 round towards zero.
inline int32_t ftoi0(float f) { return (int32_t)f; }
inline int32_t ftoi4(float f) { return (int32_t)(f * 16.0f); }

// A float's bits as a number, as ITOF0 reads a register that holds a float, and back.
inline float bitsOf(float f) { return (float)std::bit_cast<int32_t>(f); }
inline float fromBits(float bits) { return std::bit_cast<float>(ftoi0(bits)); }

inline Vertex vertex(
    const water_vu1::Constants &c,
    float x,
    float y,
    History &history)
{
    Vertex v{};

    // 1, 2. Each wave's phase in turns, less the whole turns and a half, then its sin and cos.
    float sine[4];
    float cosine[4];
    for (int i = 0; i < 4; ++i)
    {
        const float turns = x * c.waveKx[i] + (y * c.waveKy[i] + c.wavePhase[i]);
        const float g = turns - (float)ftoi0(turns) - c.numbers[1];
        const float g2 = g * g;
        const float g4 = g2 * g2;
        const float g6 = g4 * g2;
        sine[i] = (g2 * c.sine[1] + g4 * c.sine[2] + g6 * c.sine[3] + c.sine[0]) * g;
        cosine[i] = g2 * c.cosine[1] + g4 * c.cosine[2] + g6 * c.cosine[3] + c.cosine[0];
    }

    // 3. From the eye to the vertex, and the normal, its tilt less with distance.
    float ix = x + c.fromEye[0];
    float iy = y + c.fromEye[1];
    float iz = c.fromEye[2];
    float nx = 0.0f;
    float ny = 0.0f;
    float nz = 0.0f;
    for (int i = 0; i < 4; ++i)
    {
        ix += cosine[i] * c.wavePx[i];
        iy += cosine[i] * c.wavePy[i];
        iz += sine[i] * c.wavePz[i];
        nx += cosine[i] * c.waveNx[i];
        ny += cosine[i] * c.waveNy[i];
        nz += sine[i] * c.waveNz[i];
    }
    const float ii = ix * ix + iy * iy + iz * iz;
    const float calm = max(1.0f - ii * c.numbers[3], 0.0f);
    nx *= calm;
    ny *= calm;
    nz -= 1.0f;
    v.fromEye[0] = ix, v.fromEye[1] = iy, v.fromEye[2] = iz;
    v.normal[0] = nx, v.normal[1] = ny, v.normal[2] = nz;

    // 4, 5. The reflection, and the paraboloid's divisor.
    const float nn = nx * nx + ny * ny + nz * nz;
    const float ni = nx * ix + ny * iy + nz * iz;
    const float ni2 = ni + ni;
    const float rx = ix * nn - nx * ni2;
    const float ry = iy * nn - ny * ni2;
    const float rz = iz * nn - nz * ni2;
    const float divisor = std::sqrt(ii) * nn + max(rz, 0.0f);
    v.reflection[0] = rx, v.reflection[1] = ry, v.reflection[2] = rz;
    v.divisor = divisor;

    // 6. Fresnel, by the bits of the floats.
    const float cosBits = max(c.numbers[2] + bitsOf(ni) - bitsOf(ii * nn) * c.numbers[1], 0.0f);
    v.cosView = fromBits(cosBits);
    const float base = max(c.fresnel[0] + v.cosView * c.fresnel[1], 0.0f);
    v.reflects = fromBits(max(c.fresnel[3] + bitsOf(base) * c.fresnel[2], 0.0f));
    for (int i = 0; i < 4; ++i)
        v.rgba[i] = ftoi0(c.tint[i] * v.reflects);

    // 7. To clip space.
    const float (*m)[4] = c.toClip.m;
    float *clip = v.clip;
    for (int row = 0; row < 4; ++row)
        clip[row] = m[0][row] * ix + m[1][row] * iy + m[2][row] * iz + m[3][row];

    // CLIP compares x, y and z with |w|. The vertex is a sum of polynomials, so it is less exact
    // than one read from a mesh.
    const float w = std::fabs(clip[3]);
    v.flagsCertain = true;
    for (int axis = 0; axis < 3; ++axis)
    {
        if (clip[axis] > w)
            v.flags |= 1u << (2 * axis);
        if (clip[axis] < -w)
            v.flags |= 2u << (2 * axis);
        if (std::fabs(std::fabs(clip[axis]) - w) <= 2e-5f * (w + 1.0f))
            v.flagsCertain = false;
    }

    // The triangle this vertex completes, of it and the two before: left out if any of the three
    // is outside any plane. FCAND's 1 or 0 plus 0x7FFF, of which ISW stores sixteen bits.
    v.triangleFlags = v.flags | history.flags[0] | history.flags[1];
    v.adcWord = v.triangleFlags != 0 ? 0x8000u : 0x7FFFu;
    v.adc = (v.adcWord & 0x8000u) != 0;
    v.adcCertain = v.flagsCertain && history.certain[0] && history.certain[1];
    history.certain[1] = history.certain[0];
    history.certain[0] = v.flagsCertain;
    history.flags[1] = history.flags[0];
    history.flags[0] = v.flags;

    // S, T and Q, each over w: the GS divides S and T by Q at every pixel.
    const float q = 1.0f / clip[3];
    for (int i = 0; i < 3; ++i)
        v.stq[i] = (c.texX[i] * rx + c.texY[i] * ry + c.texZ[i] * divisor) * q;

    // Clip space to GS space and the divide. A vertex outside the volume is never part of a drawn
    // triangle: its quotient may be more than an integer holds, and its coordinates are not
    // compared.
    v.inside = v.flags == 0 && v.flagsCertain && clip[3] > 0.0f;
    if (v.inside)
        for (int i = 0; i < 3; ++i)
            v.xyz[i] = ftoi4((clip[i] * c.gsScale[i] + c.gsOffset[i] * clip[3]) * q);
    return v;
}

} // namespace water_model
