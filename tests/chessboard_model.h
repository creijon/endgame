// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// What samples/src/s05_chessboard_vu1.vcl should write for a vertex, in plain C++ from the
// description at the top of that file: the reference the tests compare against. The host test
// checks it against cases worked out by hand; tests/ee_chessboard.cpp compares what VU1 really
// wrote with it. The lighting is bunny_model.h's and the clip test clipping_model.h's, with the
// one question this microprogram asks: is any of the triangle's three vertices outside the clip
// volume.
//
// The arithmetic is done in the microprogram's order, but a VU does not round as the EE's FPU or
// the host does. For a colour or a coordinate that is a unit in the last place; for a flag it is
// all or nothing, so the model also says when a vertex is too near a plane for its flag to be
// relied on.

#pragma once

#include "s05_chessboard_vu1.h"

#include <cmath>
#include <cstdint>

namespace chessboard_model {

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

// A vertex as the microprogram leaves it for the GS.
struct Vertex
{
    int32_t rgba[4];  // the RGBAQ qword: r g b a
    int32_t xyz[3];   // the XYZ2 qword: x and y in sixteenths of a pixel, z
    uint32_t adcWord; // and its fourth word, of which the GS reads bit 15: the vertex draws nothing
    bool adc;         // that bit

    float clip[4];          // where it is in clip space
    uint32_t flags;         // what CLIP made of it
    uint32_t triangleFlags; // and of it and the two vertices before: what FCAND reads
    bool flagsCertain;      // false when a coordinate is within rounding of a plane
    bool adcCertain;        // the flags of all three vertices behind adc are certain
    bool inside;            // inside the clip volume: only then are its x, y and z worth having
};

// What goes from one vertex of a packet to the next: the flags of the two vertices before. A
// packet starts with none, which is as good as anything, since its first two vertices never draw.
struct History
{
    uint32_t flags[2] = {0, 0}; // the vertex before, and the one before that
    bool certain[2] = {true, true};
};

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
    const chessboard_vu1::Constants &c,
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
    const chessboard_vu1::Constants &c,
    const Group &group,
    int lane,
    History &history)
{
    Vertex v{};
    const Light l = light(c, group.nx[lane], group.ny[lane], group.nz[lane]);
    for (int i = 0; i < 4; ++i)
        v.rgba[i] = ftoi0(c.ambient[i] + c.diffuse[i] * l.lit + c.specular[i] * l.shine);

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
    // is outside any plane. FCAND's 1 or 0 plus 0x7FFF, the kick word's low half ORed in, and ISW
    // stores sixteen bits of that with zeros above them.
    v.triangleFlags = v.flags | history.flags[0] | history.flags[1];
    v.adcWord = ((v.triangleFlags != 0 ? 0x8000u : 0x7FFFu) | group.kick[lane]) & 0xFFFFu;
    v.adc = (v.adcWord & 0x8000u) != 0;
    v.adcCertain = v.flagsCertain && history.certain[0] && history.certain[1];
    history.certain[1] = history.certain[0];
    history.certain[0] = v.flagsCertain;
    history.flags[1] = history.flags[0];
    history.flags[0] = v.flags;

    // Clip space to GS space and the divide. A vertex outside the volume is never part of a drawn
    // triangle: its w may not be worth dividing by and its quotient may be more than an integer
    // holds, and its coordinates are not compared.
    v.inside = v.flags == 0 && v.flagsCertain && clip[3] > 0.0f;
    if (v.inside)
    {
        const float q = 1.0f / clip[3];
        for (int i = 0; i < 3; ++i)
            v.xyz[i] = ftoi4((clip[i] * c.gsScale[i] + c.gsOffset[i] * clip[3]) * q);
    }
    return v;
}

} // namespace chessboard_model
