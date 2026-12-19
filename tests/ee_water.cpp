// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// EE-side check of s12_water's microprogram, s12_water_vu1.vcl ([t012]). Build with make test-ee,
// boot build/endgame/tests/ee_water.elf on PCSX2 or a console, and read the console: the last
// line is "ee_water: N checks, M failures".
//
// From each of a handful of cameras and times it sends every strip of the grid through the
// microprogram, two at a time so that both of the VIF's buffers are used, with the sample's own
// codes for a strip (water_vu1::writeStrip). It reads VU1's memory back while everything is
// stopped and compares every vertex with tests/water_model.h:
// - S, T and Q, the reflection's place in the sky map;
// - the colour the Fresnel term gives it;
// - X, Y and Z, for the vertices inside the clip volume;
// - the ADC word, the microprogram's verdict on the triangle the vertex completes.
// It also checks what VU1 wrote by itself: no vertex of a drawn triangle outside what the GS
// takes, none looking outside the sky's disc.
//
// The microprogram is loaded away from the start of micro memory, and once more at the start.
// Frames are also drawn as the sample draws them, two chunks' chains called through the Conductor
// behind water_vu1::begin(), and VIF1's registers and the last two strips looked at afterwards.

#include "app/app.h"
#include "core/math.h"
#include "dynamics/camera_controller.h"
#include "ee_mesh.h"
#include "graphics/dma.h"
#include "graphics/packet_buffer.h"
#include "s12_water_vu1.h"
#include "water_model.h"

#include <kernel.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

using namespace eg;
using namespace eg::graphics;
using namespace eg::dynamics;
using namespace eg::app;
using namespace ee_mesh;

namespace {

// The sample's lens (s12_water.cpp).
constexpr float FOV_Y = 45.0f * 3.14159265f / 180.0f;
constexpr float ASPECT = 4.0f / 3.0f;
constexpr float NEAR_DISTANCE = 0.25f;
constexpr float FAR_DISTANCE = 160.0f;

// Where in micro memory the microprogram is put, in instructions: anywhere but the start.
constexpr uint32_t ELSEWHERE = 700;

// A VU does not round as the EE does (and an emulator's VU not quite as a VU), and a vertex here
// is a sum of polynomials, not a number read from a mesh.
constexpr int COLOUR_TOLERANCE = 1;
constexpr int XY_TOLERANCE = 2; // sixteenths of a pixel
constexpr int Z_TOLERANCE = 64; // of 16,777,216
// S, T and Q, as a part of the largest of the three, and more where w is small.
constexpr float STQ_TOLERANCE = 1e-4f;
constexpr float STQ_TOLERANCE_OVER_W = 2e-5f;
constexpr float LEAST_W = 1e-3f; // nearer the eye's plane than this, 1 / w is anybody's guess

constexpr uint32_t STRIP_VERTICES = water_vu1::stripVertices(water_vu1::CHUNK_CELLS);
constexpr uint32_t STRIP_TRIANGLES = STRIP_VERTICES - 2;
constexpr uint32_t STRIPS = water_vu1::CHUNK_COUNT * water_vu1::CHUNK_CELLS;

// The two buffers: after the frame's MSCAL the first strip goes to BASE + OFFSET.
constexpr uint32_t FIRST_BUFFER = water_vu1::BUFFERS + water_vu1::BUFFER_QWORDS;
constexpr uint32_t SECOND_BUFFER = water_vu1::BUFFERS;

// What a camera's pass over the grid found.
struct Tally final
{
    uint32_t vertices = 0;
    uint32_t triangles = 0;
    uint32_t drawn = 0;          // triangles sent to the GS
    uint32_t leftOutNearFar = 0; // with a vertex beyond the near or the far plane
    uint32_t leftOutSides = 0;   // with a vertex outside a side of the clip volume, and none of those
    uint32_t uncertain = 0;      // a vertex too near a plane for the model to say
    uint32_t compared = 0;       // vertices whose X, Y and Z were compared
    uint32_t outOfRange = 0;     // of those, with something the GS does not take in what VU1 wrote
    uint32_t outsideDisc = 0;    // of those, looking outside the sky's disc
    uint32_t nearEyePlane = 0;   // vertices whose S, T and Q were not compared: w next to nothing
    int worstColour = 0;
    int worstXy = 0;
    int worstZ = 0;
    float worstStq = 0.0f; // as a part of the largest of the three

    void add(const Tally &t)
    {
        vertices += t.vertices;
        triangles += t.triangles;
        drawn += t.drawn;
        leftOutNearFar += t.leftOutNearFar;
        leftOutSides += t.leftOutSides;
        uncertain += t.uncertain;
        compared += t.compared;
        outOfRange += t.outOfRange;
        outsideDisc += t.outsideDisc;
        nearEyePlane += t.nearEyePlane;
        worstColour = t.worstColour > worstColour ? t.worstColour : worstColour;
        worstXy = t.worstXy > worstXy ? t.worstXy : worstXy;
        worstZ = t.worstZ > worstZ ? t.worstZ : worstZ;
        worstStq = t.worstStq > worstStq ? t.worstStq : worstStq;
    }
};

float vuFloat(
    uint32_t qword,
    uint32_t word)
{
    return std::bit_cast<float>(vuWord(qword, word));
}

// A strip of the grid: the cells along x from (x, y).
struct StripPlace final
{
    float x;
    float y;
};

StripPlace stripPlace(uint32_t index)
{
    const uint32_t chunk = index / water_vu1::CHUNK_CELLS;
    const uint32_t strip = index % water_vu1::CHUNK_CELLS;
    return {
        water_vu1::chunkOrigin(chunk % water_vu1::CHUNKS),
        water_vu1::chunkOrigin(chunk / water_vu1::CHUNKS) + water_vu1::CELL * (float)strip};
}

// Compares the buffer at the given place in VU memory with the strip that should be in it and
// with what the model makes of that strip. Returns the number of words that are wrong.
uint32_t compareBuffer(
    uint32_t buffer,
    const StripPlace &place,
    const water_vu1::Constants &constants,
    float depthMax,
    Tally &tally)
{
    uint32_t wrong = 0;

    // The strip, as the VIF unpacked it: the microprogram leaves it alone.
    water_model::Strip strip = water_model::strip(place.x, place.y);
    for (uint32_t i = 0; i < 4; ++i)
    {
        wrong += vuFloat(buffer, i) != strip.xs[i];
        wrong += vuFloat(buffer + 1, i) != strip.ys[i];
    }

    // The GIFtag, with the strip's vertex count and EOP.
    const Qword tag = water_vu1::gifTag(STRIP_VERTICES);
    wrong += vuWord(buffer + 2, 0) != (uint32_t)tag.lo;
    wrong += vuWord(buffer + 2, 1) != (uint32_t)(tag.lo >> 32);
    wrong += vuWord(buffer + 2, 2) != (uint32_t)tag.hi;
    wrong += vuWord(buffer + 2, 3) != (uint32_t)(tag.hi >> 32);

    // The vertices, padding included: the microprogram works in whole groups.
    const uint32_t groups = water_vu1::stripGroups(water_vu1::CHUNK_CELLS);
    const float rim = 0.5f * water_vu1::SKY_RIM;
    water_model::History history;
    for (uint32_t g = 0; g < groups; ++g)
    {
        for (int lane = 0; lane < 4; ++lane)
        {
            const uint32_t index = g * 4 + lane;
            const water_model::Vertex want = water_model::vertex(constants, strip.xs[lane], strip.ys[lane], history);
            const uint32_t at = buffer + 3 + water_vu1::OUTPUT_QWORDS_PER_VERTEX * index;

            // S, T and Q, and a fourth word that is zero, or minus zero.
            const float got[3] = {vuFloat(at, 0), vuFloat(at, 1), vuFloat(at, 2)};
            const float w = std::fabs(want.clip[3]);
            if (w < LEAST_W)
                ++tally.nearEyePlane;
            else
            {
                float largest = 0.0f;
                for (float f : want.stq)
                    largest = std::fabs(f) > largest ? std::fabs(f) : largest;
                for (int i = 0; i < 3; ++i)
                {
                    const float d = std::fabs(got[i] - want.stq[i]) / largest;
                    tally.worstStq = d > tally.worstStq ? d : tally.worstStq;
                    wrong += !(d <= STQ_TOLERANCE + STQ_TOLERANCE_OVER_W / w);
                }
            }
            wrong += (vuWord(at, 3) & 0x7FFFFFFFu) != 0;

            for (int i = 0; i < 4; ++i)
            {
                const int d = std::abs((int32_t)vuWord(at + 1, i) - want.rgba[i]);
                tally.worstColour = d > tally.worstColour ? d : tally.worstColour;
                wrong += d > COLOUR_TOLERANCE;
            }
            if (want.inside)
            {
                // What VU1 wrote for a vertex that may be drawn: the model's, and nothing the GS
                // would take for something else. X and Y are sixteen bits, Z is not negative, and
                // the reflection looks inside the sky's disc.
                const int32_t x = (int32_t)vuWord(at + 2, 0);
                const int32_t y = (int32_t)vuWord(at + 2, 1);
                const int32_t z = (int32_t)vuWord(at + 2, 2);
                const int dx = std::abs(x - want.xyz[0]);
                const int dy = std::abs(y - want.xyz[1]);
                const int dz = std::abs(z - want.xyz[2]);
                tally.worstXy = dx > tally.worstXy ? dx : tally.worstXy;
                tally.worstXy = dy > tally.worstXy ? dy : tally.worstXy;
                tally.worstZ = dz > tally.worstZ ? dz : tally.worstZ;
                wrong += dx > XY_TOLERANCE;
                wrong += dy > XY_TOLERANCE;
                wrong += dz > Z_TOLERANCE;
                ++tally.compared;
                tally.outOfRange += x < 0 || x > 0xFFFF || y < 0 || y > 0xFFFF || z < 0 || (float)z > depthMax;
                const float s = got[0] / got[2] - 0.5f;
                const float t = got[1] / got[2] - 0.5f;
                tally.outsideDisc += !(s * s + t * t <= rim * rim * 1.001f);
            }

            // The ADC word, once the two vertices before are this strip's: before that the
            // microprogram sees the flags the strip before left behind, and the vertex draws
            // nothing whatever it says.
            if (index < 2)
                continue;
            const bool padding = index >= STRIP_VERTICES;
            if (!want.adcCertain)
            {
                tally.uncertain += !padding;
                continue;
            }
            wrong += vuWord(at + 2, 3) != want.adcWord;
            if (padding)
                continue;
            if (!want.adc)
                ++tally.drawn;
            else if (want.triangleFlags & (water_model::near | water_model::far))
                ++tally.leftOutNearFar;
            else
                ++tally.leftOutSides;
        }
        water_model::nextGroup(strip, constants);
    }
    tally.vertices += STRIP_VERTICES;
    tally.triangles += STRIP_TRIANGLES;
    return wrong;
}

water_vu1::Constants constantsFor(
    Extent extent,
    float depthMax,
    const Vec3 &eye,
    float yaw,
    float pitch,
    double seconds,
    const water_vu1::Water &water)
{
    FreeCameraController controller;
    controller.position = eye;
    controller.yaw = yaw;
    controller.pitch = pitch;
    const Camera camera{controller.transform(), FOV_Y, ASPECT, NEAR_DISTANCE, FAR_DISTANCE};
    return water_vu1::makeConstants(makeView(camera, extent, depthMax), seconds, water);
}

// Two strips through the microprogram by themselves: the buffers, the constants and the MSCAL, as
// water_vu1::begin() has them, then each strip's own codes, then a FLUSH. The first lands in the
// buffer at BASE + OFFSET and the second in the one at BASE.
void sendStrips(
    Packet &p,
    const StripPlace &first,
    const StripPlace &second,
    const water_vu1::Constants &constants,
    uint32_t program)
{
    p.reset();
    const uint32_t setUp = p.reserveQwords(1);
    p.vif(vif::base(water_vu1::BUFFERS));
    p.vif(vif::offset(water_vu1::BUFFER_QWORDS));
    p.vif(vif::stcycl(1, 1));
    p.vif(vif::unpackV4_32(water_vu1::CONSTANTS, water_vu1::CONSTANT_QWORDS, false));
    p.bytes(&constants, sizeof constants);
    p.vif(vif::mscal(program));
    p.alignQword(vif::nop());
    p.setQword(setUp, dma::tag(p.qwords() - setUp - 1, dma::Id::cnt), dword(vif::nop(), vif::nop()));
    p.qword(dma::tag(2 * water_vu1::STRIP_CHAIN_QWORDS, dma::Id::cnt), dword(vif::nop(), vif::nop()));
    water_vu1::writeStrip(p, first.x, first.y, water_vu1::CHUNK_CELLS);
    water_vu1::writeStrip(p, second.x, second.y, water_vu1::CHUNK_CELLS);
    p.qword(dma::tag(0, dma::Id::end), dword(vif::flush(), vif::nop()));
    dma::wait(dma::Channel::vif1);
    dma::sendChain(dma::Channel::vif1, p.data(), true);
    waitForIdle();
}

// A camera on the water, and when.
struct Shot final
{
    const char *name;
    Vec3 eye;
    float yaw;
    float pitch;
    double seconds;
};

// Every strip of the grid from one camera, compared with the model.
Tally testShot(
    const Shot &shot,
    const water_vu1::Water &water,
    Extent extent,
    float depthMax,
    uint32_t program)
{
    const water_vu1::Constants constants =
        constantsFor(extent, depthMax, shot.eye, shot.yaw, shot.pitch, shot.seconds, water);
    PacketBuffer chain(48);
    Packet &p = chain.packet();
    Tally tally;
    uint32_t wrongStrips = 0;
    uint32_t wrongWords = 0;
    for (uint32_t i = 0; i < STRIPS; i += 2)
    {
        const StripPlace places[2] = {stripPlace(i), stripPlace(i + 1)};
        sendStrips(p, places[0], places[1], constants, program);
        const uint32_t buffers[2] = {FIRST_BUFFER, SECOND_BUFFER};
        for (int k = 0; k < 2; ++k)
        {
            const uint32_t wrong = compareBuffer(buffers[k], places[k], constants, depthMax, tally);
            if (wrong != 0 && wrongStrips < 3)
                std::printf(
                    "ee_water: %s: the strip from (%.1f, %.1f) has %u wrong words\n", shot.name, (double)places[k].x,
                    (double)places[k].y, (unsigned)wrong);
            wrongStrips += wrong != 0;
            wrongWords += wrong;
        }
    }
    checkEq(wrongStrips, 0, "strips VU1 and the model disagree about");
    checkEq(wrongWords, 0, "words VU1 and the model disagree about");
    checkEq(tally.triangles, 2 * water_vu1::CELLS * water_vu1::CELLS, "triangles in the grid");
    checkEq(
        tally.drawn + tally.leftOutNearFar + tally.leftOutSides + tally.uncertain, tally.triangles,
        "triangles accounted for");
    checkEq(tally.outOfRange, 0, "vertices inside the clip volume that the GS could not be given");
    checkEq(tally.outsideDisc, 0, "vertices inside the clip volume that look outside the sky's disc");
    check((read32(vif1::STAT) & STAT_ER1) == 0, "VIF1 met no VIFcode it did not know");
    std::printf(
        "ee_water: %s: %u vertices, %u triangles: %u drawn, %u left out at the near or far plane, %u at the sides, "
        "%u too close to a plane to check; worst difference from the model: S, T or Q %.1f millionths, colour %d, "
        "x or y %d, z %d\n",
        shot.name, (unsigned)tally.vertices, (unsigned)tally.triangles, (unsigned)tally.drawn,
        (unsigned)tally.leftOutNearFar, (unsigned)tally.leftOutSides, (unsigned)tally.uncertain,
        (double)(tally.worstStq * 1e6f), tally.worstColour, tally.worstXy, tally.worstZ);
    return tally;
}

// Draws two chunks each frame as the sample's renderer does: the constants and the MSCAL, a call
// to each chunk's chain, and a FLUSH.
class WaterTestRenderer : public Renderer
{
public:
    WaterTestRenderer(
        Foundry &foundry,
        const Presenter &presenter,
        const water_vu1::Constants &constants,
        const Qword *firstChunk,
        const Qword *secondChunk,
        uint32_t program)
        : Renderer(
              foundry,
              presenter,
              Path::vif1,
              ClearColor{
                  20,
                  24,
                  36})
        , m_constants(constants)
        , m_firstChunk(firstChunk)
        , m_secondChunk(secondChunk)
        , m_program(program)
    {
    }

protected:
    void render(FrameState &frame) override
    {
        water_vu1::begin(frame, m_constants, m_program);
        frame.call(m_firstChunk);
        frame.call(m_secondChunk);
        frame.packet().vif(vif::flush());
    }

private:
    const water_vu1::Constants &m_constants;
    const Qword *m_firstChunk;
    const Qword *m_secondChunk;
    uint32_t m_program;
};

// Whole frames through the Conductor, then what they leave behind: the constants, and the second
// chunk's last two strips, one in each buffer.
void testFrames(
    Foundry &foundry,
    Presenter &presenter,
    const water_vu1::Constants &constants,
    const water_vu1::Constants &others,
    uint32_t program)
{
    constexpr int FRAMES = 3;
    constexpr uint32_t FIRST_CHUNK = 5;   // column 1, row 1
    constexpr uint32_t SECOND_CHUNK = 10; // column 2, row 2
    PacketBuffer chunks(2 * water_vu1::CHUNK_CHAIN_QWORDS);
    water_vu1::writeChunk(chunks.packet(), FIRST_CHUNK % water_vu1::CHUNKS, FIRST_CHUNK / water_vu1::CHUNKS);
    water_vu1::writeChunk(chunks.packet(), SECOND_CHUNK % water_vu1::CHUNKS, SECOND_CHUNK / water_vu1::CHUNKS);
    checkEq(chunks.packet().qwords(), 2 * water_vu1::CHUNK_CHAIN_QWORDS, "qwords in two chunks' chains");
    foundry.writeBackDataCache();
    const uint32_t presentedBefore = (uint32_t)presenter.presentedFrames();
    {
        Conductor conductor(
            foundry, presenter,
            std::make_unique<WaterTestRenderer>(
                foundry, presenter, constants, chunks.packet().data(),
                chunks.packet().data() + water_vu1::CHUNK_CHAIN_QWORDS, program),
            4096);
        for (int i = 0; i < FRAMES; ++i)
            conductor.renderFrame();
    } // the Conductor waits for the last frame's FINISH as it goes
    waitForIdle();
    checkEq(
        (uint32_t)presenter.presentedFrames() - presentedBefore, FRAMES, "frames that reached FINISH and were shown");

    // VIF1: no VIFcode it did not know, and the double buffer where the last MSCNT left it. The
    // frame's MSCAL flips it once and each strip once more: 64 strips, the first at BASE + OFFSET,
    // so the last is at BASE.
    const uint32_t stat = read32(vif1::STAT);
    check((stat & STAT_ER1) == 0, "VIF1 met no VIFcode it did not know");
    checkEq(read32(VIF1_BASE) & 0x3FF, water_vu1::BUFFERS, "VIF1_BASE");
    checkEq(read32(VIF1_OFST) & 0x3FF, water_vu1::BUFFER_QWORDS, "VIF1_OFST");
    checkEq(read32(VIF1_TOP) & 0x3FF, SECOND_BUFFER, "VIF1_TOP: the last strip's buffer");
    checkEq(read32(VIF1_TOPS) & 0x3FF, FIRST_BUFFER, "VIF1_TOPS: the other buffer");
    checkEq(read32(VIF1_ITOP) & 0x3FF, STRIP_VERTICES, "VIF1_ITOP: a strip's vertex count");

    // VU1's memory: the constants, and the last two strips with their GS packets.
    uint32_t wrong = 0;
    uint32_t words[water_vu1::CONSTANT_QWORDS * 4];
    std::memcpy(words, &constants, sizeof words);
    for (uint32_t i = 0; i < water_vu1::CONSTANT_QWORDS * 4; ++i)
        wrong += vuWord(water_vu1::CONSTANTS, i) != words[i];
    checkEq(wrong, 0, "words of the constants that differ in VU memory");

    Tally tally;
    const float depthMax = presenter.depthMax();
    const StripPlace last = stripPlace(SECOND_CHUNK * water_vu1::CHUNK_CELLS + water_vu1::CHUNK_CELLS - 1);
    const StripPlace before = stripPlace(SECOND_CHUNK * water_vu1::CHUNK_CELLS + water_vu1::CHUNK_CELLS - 2);
    checkEq(
        compareBuffer(SECOND_BUFFER, last, constants, depthMax, tally), 0, "wrong words in the last strip's buffer");
    checkEq(
        compareBuffer(FIRST_BUFFER, before, constants, depthMax, tally), 0,
        "wrong words in the buffer of the strip before the last");

    // The comparison has to be able to fail: the same buffer is not what the model makes of the
    // strip at another time, or of the strip next to it.
    Tally unused;
    check(
        compareBuffer(SECOND_BUFFER, last, others, depthMax, unused) != 0,
        "the comparison tells one set of constants from another");
    check(
        compareBuffer(SECOND_BUFFER, before, constants, depthMax, unused) != 0,
        "the comparison tells one strip from another");
    std::printf(
        "ee_water: %d frames of chunks %u and %u; the last two strips are in VU memory at %u and %u; worst difference "
        "from the model: S, T or Q %.1f millionths, colour %d, x or y %d, z %d\n",
        FRAMES, (unsigned)FIRST_CHUNK, (unsigned)SECOND_CHUNK, (unsigned)FIRST_BUFFER, (unsigned)SECOND_BUFFER,
        (double)(tally.worstStq * 1e6f), tally.worstColour, tally.worstXy, tally.worstZ);
}

} // namespace

int main()
{
    g_name = "ee_water";
    const DisplayConfig display; // PAL, 640 wide, a 32-bit Z buffer
    Foundry foundry(display.standard);
    Presenter presenter(foundry, display);
    const Extent extent = presenter.extent();
    const float depthMax = presenter.depthMax();

    foundry.uploadVU1Program(water_vu1_CodeStart, water_vu1_CodeEnd, ELSEWHERE);
    std::printf(
        "ee_water: microprogram of %u instructions; %u strips of %u vertices\n",
        (unsigned)(water_vu1_CodeEnd - water_vu1_CodeStart), (unsigned)STRIPS, (unsigned)STRIP_VERTICES);

    const water_vu1::Water water; // the sample's
    const uint32_t all = 2 * water_vu1::CELLS * water_vu1::CELLS;

    // Where the sample's tour starts: the eye is over the water, and what is behind it or far off
    // to its side is left out.
    const Shot tour{"where the tour starts", {12.9f, -17.8f, 5.5f}, 0.45f, -0.25f, 2.5};
    const Tally tourTally = testShot(tour, water, extent, depthMax, ELSEWHERE);
    check(tourTally.drawn > all / 2, "where the tour starts most of the water is drawn");

    // Straight down from high up: all of it is in the clip volume, and next to nothing reflects.
    const Shot down{"straight down from 30 up", {0.0f, 0.0f, 30.0f}, 0.0f, -1.5f, 977.3};
    const Tally downTally = testShot(down, water, extent, depthMax, ELSEWHERE);
    checkEq(downTally.drawn + downTally.uncertain, all, "from high up every triangle is drawn");

    // Low over the water, a month on: the phase is still a phase.
    const Shot low{"low over the water, a month on", {-20.0f, 6.0f, 1.5f}, 1.9f, -0.06f, 86400.0 * 30.0};
    const Tally lowTally = testShot(low, water, extent, depthMax, ELSEWHERE);
    check(lowTally.drawn > 0 && lowTally.leftOutNearFar > 0, "low over the water some is drawn and some is behind");

    // From a corner, in among the waves: the near plane and the sides of the clip volume go
    // through the water next to the eye.
    const Shot corner{"from a corner, among the waves", {31.0f, 31.0f, 0.8f}, -2.3f, -0.1f, 4.0};
    const Tally cornerTally = testShot(corner, water, extent, depthMax, ELSEWHERE);
    check(
        cornerTally.drawn > 0 && cornerTally.leftOutNearFar > 0 && cornerTally.leftOutSides > 0,
        "from a corner some is drawn, some is too near and some is off to the side");

    // Under the crests, where the normal faces away from the eye: the bits of a negative number.
    const Shot under{"from under the crests", {3.0f, -2.0f, -0.1f}, 0.7f, 0.1f, 11.0};
    testShot(under, water, extent, depthMax, ELSEWHERE);

    // The other Fresnel, the cosine to a power, with a tint and without the calm.
    water_vu1::Water other;
    other.fresnelFrom = 0.0f;
    other.fresnelBy = 1.0f;
    other.fresnelPower = 3.0f;
    other.calmAt = 0.0f;
    other.steepness = 0.9f;
    other.tint[0] = 96.0f, other.tint[1] = 128.0f, other.tint[2] = 255.0f, other.tint[3] = 64.0f;
    const Shot tinted{"another Fresnel and tint", {-9.0f, 14.0f, 3.0f}, 2.6f, -0.3f, 1.25};
    testShot(tinted, other, extent, depthMax, ELSEWHERE);

    // Frames as the sample draws them.
    testFrames(
        foundry, presenter, constantsFor(extent, depthMax, tour.eye, tour.yaw, tour.pitch, tour.seconds, water),
        constantsFor(extent, depthMax, tour.eye, tour.yaw, tour.pitch, tour.seconds + 0.5, water), ELSEWHERE);

    // And where the sample has it, at the start of micro memory.
    foundry.uploadVU1Program(water_vu1_CodeStart, water_vu1_CodeEnd, 0);
    const Shot again{"from a corner, loaded at 0", corner.eye, corner.yaw, corner.pitch, corner.seconds};
    const Tally againTally = testShot(again, water, extent, depthMax, 0);
    checkEq(againTally.drawn, cornerTally.drawn, "the same triangles are drawn wherever it is loaded");

    std::printf("ee_water: %d checks, %d failures\n", g_checks, g_failures);
    SleepThread();
    return g_failures ? 1 : 0;
}
