// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// The EE's side of s12_water_vu1.vcl ([t012]): VU1's memory, the water's grid and waves, the
// constants a frame sends and the chains that draw it. s12_water.cpp draws with it;
// tests/ee_water.cpp sends the same codes and compares what VU1 wrote with tests/water_model.h.

#pragma once

#include "core/debug.h"
#include "core/math.h"
#include "geo/geo.h"
#include "graphics/frame_state.h"
#include "graphics/hw.h"
#include "graphics/packet.h"
#include "graphics/shader.h"

#include <cmath>
#include <cstdint>

extern "C" {
// The microprogram: openvcl schedules s12_water_vu1.vcl and dvp-as assembles the result.
extern uint64_t water_vu1_CodeStart[];
extern uint64_t water_vu1_CodeEnd[];
}

namespace water_vu1 {

// VU1's memory, in qwords: the constants, then the VIF's two buffers, a strip in each.
constexpr uint32_t VU_MEMORY_QWORDS = 1024;
constexpr uint32_t CONSTANTS = 0;
constexpr uint32_t CONSTANT_QWORDS = 27;
constexpr uint32_t BUFFERS = 32;
constexpr uint32_t WAVES = 4;

// The grid: s02's board in size, about the origin at z = 0.
constexpr float SIZE = 64.0f;
constexpr uint32_t CELLS = 128; // along a side
constexpr float CELL = SIZE / (float)CELLS;

// A chunk: 32 cells square, drawn as 32 strips. It has a chain of its own, and is what is culled.
constexpr uint32_t CHUNK_CELLS = 32;
constexpr uint32_t CHUNKS = CELLS / CHUNK_CELLS; // along a side
constexpr uint32_t CHUNK_COUNT = CHUNKS * CHUNKS;
constexpr float CHUNK_SIZE = CELL * (float)CHUNK_CELLS;

// A strip of n cells has 2 (n + 1) vertices. The microprogram works in groups of four.
constexpr uint32_t stripVertices(uint32_t cells) { return 2 * (cells + 1); }
constexpr uint32_t stripGroups(uint32_t cells) { return (stripVertices(cells) + 3) / 4; }

// A buffer: the strip's two qwords, the GIFtag, then ST, RGBAQ and XYZ2 for every vertex of the
// strip's whole groups.
constexpr uint32_t STRIP_QWORDS = 2;
constexpr uint32_t OUTPUT_QWORDS_PER_VERTEX = 3;
constexpr uint32_t BUFFER_QWORDS = STRIP_QWORDS + 1 + OUTPUT_QWORDS_PER_VERTEX * 4 * stripGroups(CHUNK_CELLS);
static_assert(
    BUFFERS + 2 * BUFFER_QWORDS <= VU_MEMORY_QWORDS,
    "both buffers fit in VU1's memory");

// A strip in a chain: UNPACK and its two qwords, ITOP, MSCNT and a NOP. Twelve words.
constexpr uint32_t STRIP_CHAIN_QWORDS = 3;
// A chunk's chain: a ret tag and its strips.
constexpr uint32_t CHUNK_CHAIN_QWORDS = 1 + CHUNK_CELLS * STRIP_CHAIN_QWORDS;

// The clip volume's sides, in pixels from the screen's centre ([t109]).
constexpr float REACH = eg::graphics::GS_REACH;

// The polynomials of the microprogram, for g in turns from -0.5 to 0.5:
// - sin(2 pi g) = g (s0 + s1 g^2 + s2 g^4 + s3 g^6), within 0.0003, and 0 at 0.5: no step
//   where the phase wraps;
// - cos(2 pi g) = c0 + c1 g^2 + c2 g^4 + c3 g^6, within 0.0014.
constexpr float SINE[4] = {6.27806854f, -41.0712204f, 77.7164536f, -55.5226593f};
constexpr float COSINE[4] = {0.998606622f, -19.5556202f, 61.1381569f, -59.6627121f};

// 1.0's bits read as a number: what the powers by a float's bits turn on.
constexpr float ONE_BITS = 1065353216.0f;

// How far from the sky map's centre the horizon is, in half widths: inside the picture's rim.
constexpr float SKY_RIM = 0.93f;

constexpr float GRAVITY = 9.8f;
constexpr float TURN = 6.28318531f;

// A Gerstner wave. Its speed follows from its length, as on deep water.
struct Wave final
{
    float length;    // from crest to crest
    float amplitude; // of the height
    float heading;   // the way it travels: radians from +x towards +y
    float phase;     // turns, at time 0
};

// What the water looks like.
struct Water final
{
    Wave waves[WAVES] = {
        {14.0f, 0.250f, 0.30f, 0.00f},
        {9.0f, 0.140f, -0.79f, 0.31f},
        {5.5f, 0.070f, 1.36f, 0.62f},
        {3.5f, 0.035f, 2.22f, 0.17f},
    };
    // How sharp the crests are: 0 is a sine, 1 the sharpest before a crest folds over.
    float steepness = 0.6f;
    // How much of the sky a vertex reflects: (fresnelFrom + fresnelBy * cos)^fresnelPower, cos
    // between the view and the normal. 1, -1 rises towards a grazing view; 0, 1 falls.
    float fresnelFrom = 1.0f;
    float fresnelBy = -1.0f;
    float fresnelPower = 2.0f;
    // Where the reflection is flat water's: the normal's tilt falls with the square of the
    // distance from the eye, to nothing here. 0 leaves it alone.
    float calmAt = 45.0f;
    // The reflection's colour where all of it shows, in GS units: 128 is the texture's own.
    float tint[4] = {128.0f, 128.0f, 128.0f, 128.0f};
};

// The constants as they lie in VU memory from CONSTANTS up, a qword a line.
// s12_water_vu1.vcl has the same list.
struct Constants final
{
    float ones[4];        //  0
    float sine[4];        //  1
    float cosine[4];      //  2
    float numbers[4];     //  3     a group's step in x, 0.5, ONE_BITS / 2, 1 / calmAt^2
    float waveKx[4];      //  4     a wave a lane from here: turns a unit of x
    float waveKy[4];      //  5     and of y
    float wavePhase[4];   //  6     turns now, + 0.5 + a whole number
    float wavePx[4];      //  7     what cos adds to x
    float wavePy[4];      //  8     to y
    float wavePz[4];      //  9     what sin adds to z
    float waveNx[4];      // 10     the normal, pointing down: what cos adds to its x
    float waveNy[4];      // 11     to its y
    float waveNz[4];      // 12     what sin adds to its z, from -1
    float fromEye[4];     // 13     minus the eye
    eg::Mat4 toClip;      // 14..17 from the eye's place to clip space
    float gsScale[4];     // 18     clip space to GS space; w 0
    float gsOffset[4];    // 19     times w; w 1
    float texX[4];        // 20     texture matrix: the reflection's x
    float texY[4];        // 21     its y
    float texZ[4];        // 22     the paraboloid's divisor
    float fresnel[4];     // 23     from, by, power, (1 - power) * ONE_BITS
    float tint[4];        // 24
    eg::Qword gifTag;     // 25     the microprogram puts NLOOP and EOP into the first word
    uint32_t endOfPacket; // 26     0x8000
    uint32_t unused[3];
};
static_assert(
    sizeof(Constants) == CONSTANT_QWORDS * 16 && alignof(Constants) == 16,
    "the constants are 27 qwords");

// The GIFtag of every strip: a textured triangle strip, ST, RGBAQ and XYZ2 for each vertex.
constexpr eg::Qword gifTag(uint32_t vertices)
{
    using namespace eg::graphics;
    return gif::tag(
        vertices, true, true, gs::prim(gs::Prim::triangleStrip, true, true), gif::Flg::packed, OUTPUT_QWORDS_PER_VERTEX,
        gif::regs(gif::ST, gif::RGBAQ, gif::XYZ2));
}

// How far a wave can move a vertex from its place on the grid.
inline float reach(const Water &water)
{
    float across = 0.0f;
    float up = 0.0f;
    for (const Wave &wave : water.waves)
    {
        across += water.steepness * wave.length / (TURN * (float)WAVES);
        up += wave.amplitude;
    }
    return std::sqrt(across * across + up * up);
}

// A chunk's corner with the least x and y.
constexpr float chunkOrigin(uint32_t index) { return -0.5f * SIZE + CHUNK_SIZE * (float)index; }

// A sphere round all a chunk can draw.
inline eg::geo::Sphere chunkBound(
    uint32_t column,
    uint32_t row,
    const Water &water)
{
    return {
        {chunkOrigin(column) + 0.5f * CHUNK_SIZE, chunkOrigin(row) + 0.5f * CHUNK_SIZE, 0.0f},
        CHUNK_SIZE * 0.70710678f + reach(water)};
}

// The constants of a frame.
// - Positions are worked out from the eye, so toClip has the view's turn and no move.
// - The clip volume's sides are at REACH, and gsScale brings a vertex back, as s05 has it.
// - A wave's phase is kept within a turn here, so that it stays exact however long it runs.
inline Constants makeConstants(
    const eg::graphics::View &view,
    double seconds,
    const Water &water)
{
    Constants c{};
    for (int i = 0; i < 4; ++i)
    {
        c.ones[i] = 1.0f;
        c.sine[i] = SINE[i];
        c.cosine[i] = COSINE[i];
        c.tint[i] = water.tint[i];
    }
    c.numbers[0] = 2.0f * CELL;
    c.numbers[1] = 0.5f;
    c.numbers[2] = 0.5f * ONE_BITS;
    c.numbers[3] = water.calmAt > 0.0f ? 1.0f / (water.calmAt * water.calmAt) : 0.0f;

    for (uint32_t i = 0; i < WAVES; ++i)
    {
        const Wave &wave = water.waves[i];
        const float k = TURN / wave.length; // radians a unit
        const float dx = std::cos(wave.heading);
        const float dy = std::sin(wave.heading);
        // How far a crest leans over, for a unit of amplitude. A wave of no height has none.
        const float q = wave.amplitude > 0.0f ? water.steepness / (k * wave.amplitude * (float)WAVES) : 0.0f;
        c.waveKx[i] = dx / wave.length;
        c.waveKy[i] = dy / wave.length;
        // The whole number keeps x kx + y ky + phase above zero all over the grid.
        const float whole = std::ceil(0.5f * SIZE * (std::fabs(c.waveKx[i]) + std::fabs(c.waveKy[i]))) + 1.0f;
        const double turns = (double)std::sqrt(GRAVITY * k) / (double)TURN * seconds - (double)wave.phase;
        c.wavePhase[i] = whole + 0.5f - (float)(turns - std::floor(turns));
        c.wavePx[i] = q * wave.amplitude * dx;
        c.wavePy[i] = q * wave.amplitude * dy;
        c.wavePz[i] = wave.amplitude;
        c.waveNx[i] = dx * k * wave.amplitude;
        c.waveNy[i] = dy * k * wave.amplitude;
        c.waveNz[i] = q * k * wave.amplitude;
    }

    const eg::Vec3 &eye = view.eye.position;
    c.fromEye[0] = -eye.x, c.fromEye[1] = -eye.y, c.fromEye[2] = -eye.z;
    eg::Mat4 turn = view.worldToView;
    turn.m[3][0] = turn.m[3][1] = turn.m[3][2] = 0.0f;
    eg::Mat4 toReach = eg::Mat4::identity();
    toReach.m[0][0] = (float)view.extent.width * 0.5f / REACH;
    toReach.m[1][1] = (float)view.extent.height * 0.5f / REACH;
    c.toClip = toReach * view.projection * turn;
    c.gsScale[0] = REACH;
    c.gsScale[1] = -REACH;
    c.gsScale[2] = -view.depthMax / 32.0f; // a sixteenth of the GS's: one FTOI4 converts x, y and z
    c.gsOffset[0] = 2048.0f;
    c.gsOffset[1] = 2048.0f;
    c.gsOffset[2] = view.depthMax / 32.0f;
    c.gsOffset[3] = 1.0f;

    // s = 0.5 + 0.5 rim x / d, t = 0.5 - 0.5 rim y / d: the world's +y is the picture's top.
    c.texX[0] = 0.5f * SKY_RIM;
    c.texY[1] = -0.5f * SKY_RIM;
    c.texZ[0] = 0.5f, c.texZ[1] = 0.5f, c.texZ[2] = 1.0f;

    EG_ASSERT(water.fresnelPower > 0.0f);
    c.fresnel[0] = water.fresnelFrom;
    c.fresnel[1] = water.fresnelBy;
    c.fresnel[2] = water.fresnelPower;
    c.fresnel[3] = (1.0f - water.fresnelPower) * ONE_BITS;
    c.gifTag = gifTag(0);
    c.endOfPacket = 0x8000;
    return c;
}

// One strip's VIF codes: n cells along x from (x, y), between y and y + CELL.
inline void writeStrip(
    eg::graphics::Packet &p,
    float x,
    float y,
    uint32_t cells)
{
    using namespace eg::graphics;
    const float xs[4] = {x, x, x + CELL, x + CELL};
    const float ys[4] = {y, y + CELL, y, y + CELL};
    p.vif(vif::unpackV4_32(0, STRIP_QWORDS, true));
    p.floats(xs, 4);
    p.floats(ys, 4);
    p.vif(vif::itop(stripVertices(cells)));
    p.vif(vif::mscnt());
    p.vif(vif::nop());
}

// A chunk's chain, CHUNK_CHAIN_QWORDS long, for FrameState::call().
inline void writeChunk(
    eg::graphics::Packet &p,
    uint32_t column,
    uint32_t row)
{
    using namespace eg;
    using namespace eg::graphics;
    p.qword(dma::tag(CHUNK_CHAIN_QWORDS - 1, dma::Id::ret), dword(vif::nop(), vif::nop()));
    for (uint32_t strip = 0; strip < CHUNK_CELLS; ++strip)
        writeStrip(p, chunkOrigin(column), chunkOrigin(row) + CELL * (float)strip, CHUNK_CELLS);
}

// The start of a frame's water: the buffers, the constants, and the MSCAL that the strips' MSCNTs
// go on from. program is where the microprogram was loaded, an instruction index. The chunks'
// chains follow, and then a FLUSH.
inline void begin(
    eg::graphics::FrameState &frame,
    const Constants &constants,
    uint32_t program)
{
    using namespace eg::graphics;
    Packet &p = frame.packet();
    p.vif(vif::flushe());
    p.vif(vif::base(BUFFERS));
    p.vif(vif::offset(BUFFER_QWORDS));
    p.vif(vif::stcycl(1, 1));
    p.vif(vif::unpackV4_32(CONSTANTS, CONSTANT_QWORDS, false));
    p.bytes(&constants, sizeof constants);
    p.vif(vif::mscal(program));
}

} // namespace water_vu1
