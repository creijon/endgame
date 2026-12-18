// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// EE-side check of s05_chessboard's own microprogram, s05_chessboard_vu1.vcl, on the six chess
// pieces. Build with make test-ee, boot build/endgame/tests/ee_chessboard.elf on PCSX2 or a
// console, and read the console: the last line is "ee_chessboard: N checks, M failures".
//
// For each of a handful of cameras it sends every packet of every piece through the microprogram
// by itself, reads VU1's memory back while everything is stopped, and compares every vertex with
// tests/chessboard_model.h: the colour the lighting gives it; X, Y and Z, for the vertices inside
// the clip volume; and the ADC word, the microprogram's verdict on the triangle the vertex
// completes. The cameras are chosen so that between them the pieces cross the near plane, the far
// plane and a side of the clip volume, and the test says how many triangles each one drew and why
// it left out the others. It checks the clip volume's promise on what VU1 wrote: no vertex of a
// triangle that is drawn is outside what the GS takes.
//
// The microprogram is loaded away from the start of micro memory, as the sample has it behind
// s02's, and once more at the start. Frames are also drawn as the sample draws them, two meshes
// one after the other through the Conductor with the sample's own VIF codes (chessboard_vu1::draw),
// and VIF1's registers and the second mesh's last two packets looked at afterwards.

#include "app/app.h"
#include "chessboard_model.h"
#include "core/math.h"
#include "ee_mesh.h"
#include "graphics/dma.h"
#include "graphics/mesh.h"
#include "graphics/packet_buffer.h"
#include "s05_chessboard_vu1.h"

#include <kernel.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

using namespace eg;
using namespace eg::graphics;
using namespace eg::app;
using namespace ee_mesh;

extern "C" {
// samples/src/s05_assets.S
extern const uint8_t pawn_ems[];
extern const uint8_t rook_ems[];
extern const uint8_t knight_ems[];
extern const uint8_t bishop_ems[];
extern const uint8_t queen_ems[];
extern const uint8_t king_ems[];
}

namespace {

// The sample's view and light (s05_chessboard.cpp).
constexpr float FOV_Y = 45.0f * 3.14159265f / 180.0f;
constexpr float ASPECT = 4.0f / 3.0f;
constexpr float NEAR_DISTANCE = 1.25f;
constexpr float FAR_DISTANCE = 160.0f;
constexpr Vec3 TO_LIGHT{0.35f, -0.50f, 0.80f};

// and its two materials
struct Material final
{
    float ambient[3];
    float diffuse[3];
    float specular[3];
};
constexpr Material WHITE_PIECES{{72, 70, 62}, {150, 146, 132}, {32, 32, 32}};
constexpr Material BLACK_PIECES{{14, 14, 16}, {44, 44, 50}, {110, 110, 120}};

// Where in micro memory the microprogram is put, in instructions: anywhere but the start.
constexpr uint32_t ELSEWHERE = 700;

// A VU does not round as the EE does (and an emulator's VU not quite as a VU), so the last unit of
// a colour or a coordinate may differ. Z is built from two products that nearly cancel near the
// far plane.
constexpr int COLOUR_TOLERANCE = 1;
constexpr int XY_TOLERANCE = 1; // sixteenths of a pixel
constexpr int Z_TOLERANCE = 32; // of 16,777,216

// What a camera's pass over a mesh, or over all of them, found.
struct Tally final
{
    uint32_t vertices = 0;
    uint32_t triangles = 0;      // what the meshes' headers say there are
    uint32_t drawn = 0;          // triangles sent to the GS
    uint32_t leftOutNearFar = 0; // with a vertex beyond the near or the far plane
    uint32_t leftOutSides = 0;   // with a vertex outside a side of the clip volume, and none of those
    uint32_t uncertain = 0;      // a vertex too near a plane for the model to say
    uint32_t compared = 0;       // vertices whose X, Y and Z were compared
    uint32_t outOfRange = 0;     // of those, with something the GS does not take in what VU1 wrote
    int worstColour = 0;
    int worstXy = 0;
    int worstZ = 0;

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
        worstColour = t.worstColour > worstColour ? t.worstColour : worstColour;
        worstXy = t.worstXy > worstXy ? t.worstXy : worstXy;
        worstZ = t.worstZ > worstZ ? t.worstZ : worstZ;
    }
};

// Compares the buffer at the given place in VU memory with the packet that should be in it and
// with what the model makes of that packet. Returns the number of words that are wrong.
uint32_t compareBuffer(
    uint32_t buffer,
    const MeshPacket &packet,
    const chessboard_vu1::Constants &constants,
    float depthMax,
    Tally &tally)
{
    uint32_t wrong = 0;

    // The packet, as the VIF unpacked it.
    for (uint32_t i = 0; i < packet.qwords * 4; ++i)
        wrong += vuWord(buffer, i) != packet.data[i];

    // The GIFtag, with the packet's vertex count and EOP.
    const uint32_t output = buffer + constants.outputOffset;
    const Qword tag = chessboard_vu1::gifTag(packet.vertices);
    wrong += vuWord(output, 0) != (uint32_t)tag.lo;
    wrong += vuWord(output, 1) != (uint32_t)(tag.lo >> 32);
    wrong += vuWord(output, 2) != (uint32_t)tag.hi;
    wrong += vuWord(output, 3) != (uint32_t)(tag.hi >> 32);

    // The vertices, padding included: the microprogram works in whole groups.
    const uint32_t groups = (packet.vertices + 3) / 4;
    chessboard_model::History history;
    for (uint32_t g = 0; g < groups; ++g)
    {
        chessboard_model::Group group;
        std::memcpy(&group, packet.data + g * 28, sizeof group);
        for (int lane = 0; lane < 4; ++lane)
        {
            const uint32_t index = g * 4 + lane;
            const chessboard_model::Vertex want = chessboard_model::vertex(constants, group, lane, history);
            const uint32_t at = output + 1 + chessboard_vu1::OUTPUT_QWORDS_PER_VERTEX * index;
            for (int i = 0; i < 4; ++i)
            {
                const int d = std::abs((int32_t)vuWord(at, i) - want.rgba[i]);
                tally.worstColour = d > tally.worstColour ? d : tally.worstColour;
                wrong += d > COLOUR_TOLERANCE;
            }
            if (want.inside)
            {
                // What VU1 wrote for a vertex that may be drawn: the model's, and nothing the GS
                // would take for something else. X and Y are sixteen bits, and Z is not negative.
                const int32_t x = (int32_t)vuWord(at + 1, 0);
                const int32_t y = (int32_t)vuWord(at + 1, 1);
                const int32_t z = (int32_t)vuWord(at + 1, 2);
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
            }

            // The ADC word. Bit 15 is all the GS reads, and the mesh sets it by itself for a vertex
            // that draws nothing. The rest of the word says which it was, and is the model's too
            // once the two vertices before are this packet's: before that the microprogram sees
            // the flags the packet before left behind, which the model does not have.
            const uint32_t word = vuWord(at + 1, 3);
            const bool kicks = (group.kick[lane] & 0x8000) == 0;
            if (!kicks)
                wrong += (word & 0x8000) == 0;
            if (want.adcCertain && index >= 2)
                wrong += word != want.adcWord;
            else if (kicks)
                ++tally.uncertain;
            if (kicks && want.adcCertain && index >= 2)
            {
                if (!want.adc)
                    ++tally.drawn;
                else if (want.triangleFlags & (chessboard_model::near | chessboard_model::far))
                    ++tally.leftOutNearFar;
                else
                    ++tally.leftOutSides;
            }
        }
    }
    tally.vertices += packet.vertices;
    return wrong;
}

// A camera on a mesh: where it is and what it looks at, both from the middle of the mesh's sphere
// in the sphere's radii, and which side's material the mesh has.
struct View final
{
    const char *name;
    Vec3 eye;
    Vec3 target;
    const Material &material;
};

chessboard_vu1::Constants constantsFor(
    const Mesh &mesh,
    Extent extent,
    float depthMax,
    const Vec3 &eye,
    const Vec3 &target,
    const Material &material)
{
    const float *sphere = mesh.header().sphere;
    const Vec3 centre{sphere[0], sphere[1], sphere[2]};
    chessboard_vu1::Lighting lighting{};
    lighting.toLight = normalize(TO_LIGHT);
    const Vec3 toEye = eye - centre;
    lighting.toViewer = dot(toEye, toEye) > 1e-6f ? normalize(toEye) : normalize(eye - target);
    for (int i = 0; i < 3; ++i)
    {
        lighting.ambient[i] = material.ambient[i];
        lighting.diffuse[i] = material.diffuse[i];
        lighting.specular[i] = material.specular[i];
    }
    return chessboard_vu1::makeConstants(
        perspective(FOV_Y, ASPECT, NEAR_DISTANCE, FAR_DISTANCE), lookAt(eye, target, WORLD_UP), extent, depthMax,
        lighting, mesh);
}

// A packet through the microprogram by itself: the constants and the MSCAL, then the packet where
// it lies in the file behind a ref tag that carries its ITOP and its UNPACK, then an MSCNT and a
// FLUSH. That is the chain's own sequence for one packet, so the packet lands in the buffer at
// BASE + OFFSET.
void sendPacket(
    Packet &p,
    const Mesh &mesh,
    const MeshPacket &packet,
    const chessboard_vu1::Constants &constants,
    uint32_t program)
{
    const uint32_t offset = chessboard_vu1::bufferQwords(mesh);
    p.reset();
    const uint32_t setUp = p.reserveQwords(1);
    p.vif(vif::base(chessboard_vu1::BUFFERS));
    p.vif(vif::offset(offset));
    p.vif(vif::stcycl(1, 1));
    p.vif(vif::unpackV4_32(chessboard_vu1::CONSTANTS, chessboard_vu1::CONSTANT_QWORDS, false));
    p.bytes(&constants, sizeof constants);
    p.vif(vif::mscal(program));
    p.alignQword(vif::nop());
    p.setQword(setUp, dma::tag(p.qwords() - setUp - 1, dma::Id::cnt), dword(vif::nop(), vif::nop()));
    p.qword(
        dma::tag(packet.qwords, dma::Id::ref, mem::physical(packet.data)),
        dword(vif::itop(packet.vertices), vif::unpackV4_32(0, packet.qwords, true)));
    p.qword(dma::tag(0, dma::Id::end), dword(vif::mscnt(), vif::flush()));
    dma::wait(dma::Channel::vif1);
    dma::sendChain(dma::Channel::vif1, p.data(), true);
    waitForIdle();
}

// A mesh and its packets.
struct Piece final
{
    const char *name;
    const uint8_t *file;
    std::unique_ptr<Mesh> mesh;
    std::unique_ptr<MeshPacket[]> packets;
    uint32_t packetCount = 0;
};

// Every packet of the mesh, each by itself, compared with the model.
Tally testPackets(
    const Piece &piece,
    const chessboard_vu1::Constants &constants,
    float depthMax,
    uint32_t program,
    const char *name)
{
    const Mesh &mesh = *piece.mesh;
    const uint32_t buffer = chessboard_vu1::BUFFERS + chessboard_vu1::bufferQwords(mesh);
    PacketBuffer chain(32);
    Packet &p = chain.packet();
    Tally tally;
    uint32_t wrongPackets = 0;
    uint32_t wrongWords = 0;
    for (uint32_t i = 0; i < piece.packetCount; ++i)
    {
        const MeshPacket &packet = piece.packets[i];
        sendPacket(p, mesh, packet, constants, program);
        const uint32_t wrong = compareBuffer(buffer, packet, constants, depthMax, tally);
        if (wrong != 0 && wrongPackets < 3)
            std::printf(
                "ee_chessboard: %s: %s: packet %u of %u vertices has %u wrong words\n", name, piece.name, (unsigned)i,
                (unsigned)packet.vertices, (unsigned)wrong);
        wrongPackets += wrong != 0;
        wrongWords += wrong;
    }
    tally.triangles = mesh.triangleCount();
    checkEq(wrongPackets, 0, "packets VU1 and the model disagree about");
    checkEq(wrongWords, 0, "words VU1 and the model disagree about");
    checkEq(
        tally.drawn + tally.leftOutNearFar + tally.leftOutSides + tally.uncertain, mesh.triangleCount(),
        "triangles accounted for");
    return tally;
}

// Every piece from one camera.
Tally testView(
    const Piece *pieces,
    uint32_t pieceCount,
    const View &view,
    Extent extent,
    float depthMax,
    uint32_t program)
{
    Tally all;
    for (uint32_t i = 0; i < pieceCount; ++i)
    {
        const Mesh &mesh = *pieces[i].mesh;
        const float *sphere = mesh.header().sphere;
        const Vec3 centre{sphere[0], sphere[1], sphere[2]};
        const chessboard_vu1::Constants constants = constantsFor(
            mesh, extent, depthMax, centre + view.eye * sphere[3], centre + view.target * sphere[3], view.material);
        all.add(testPackets(pieces[i], constants, depthMax, program, view.name));
    }
    checkEq(all.outOfRange, 0, "vertices inside the clip volume that the GS could not be given");
    check((read32(vif1::STAT) & STAT_ER1) == 0, "VIF1 met no VIFcode it did not know");
    std::printf(
        "ee_chessboard: %s: %u vertices, %u triangles: %u drawn, %u left out at the near or far plane, %u at the "
        "sides, %u too close to a plane to check; worst difference from the model: colour %d, x or y %d, z %d\n",
        view.name, (unsigned)all.vertices, (unsigned)all.triangles, (unsigned)all.drawn, (unsigned)all.leftOutNearFar,
        (unsigned)all.leftOutSides, (unsigned)all.uncertain, all.worstColour, all.worstXy, all.worstZ);
    return all;
}

// Draws two meshes each frame as the sample's renderer does: each with its constants and its
// MSCAL, and a FLUSH behind it.
class ChessboardTestRenderer : public Renderer
{
public:
    ChessboardTestRenderer(
        Foundry &foundry,
        const Presenter &presenter,
        const Mesh &first,
        const chessboard_vu1::Constants &firstConstants,
        const Mesh &second,
        const chessboard_vu1::Constants &secondConstants,
        uint32_t program)
        : Renderer(
              foundry,
              presenter,
              Path::vif1,
              ClearColor{
                  20,
                  24,
                  36})
        , m_first(first)
        , m_firstConstants(firstConstants)
        , m_second(second)
        , m_secondConstants(secondConstants)
        , m_program(program)
    {
    }

protected:
    void render(FrameState &frame) override
    {
        chessboard_vu1::draw(frame, m_first, m_firstConstants, m_program);
        frame.packet().vif(vif::flush());
        chessboard_vu1::draw(frame, m_second, m_secondConstants, m_program);
        frame.packet().vif(vif::flush());
    }

private:
    const Mesh &m_first;
    const chessboard_vu1::Constants &m_firstConstants;
    const Mesh &m_second;
    const chessboard_vu1::Constants &m_secondConstants;
    uint32_t m_program;
};

// Whole frames through the Conductor, then what they leave behind: the second mesh's constants and
// its last two packets, one in each buffer.
void testFrames(
    Foundry &foundry,
    Presenter &presenter,
    const Piece &first,
    const chessboard_vu1::Constants &firstConstants,
    const Piece &second,
    const chessboard_vu1::Constants &secondConstants,
    uint32_t program)
{
    constexpr int FRAMES = 3;
    {
        Conductor conductor(
            foundry, presenter,
            std::make_unique<ChessboardTestRenderer>(
                foundry, presenter, *first.mesh, firstConstants, *second.mesh, secondConstants, program),
            4096);
        for (int i = 0; i < FRAMES; ++i)
            conductor.renderFrame();
    } // the Conductor waits for the last frame's FINISH as it goes
    waitForIdle();
    checkEq((uint32_t)presenter.presentedFrames(), FRAMES, "frames that reached FINISH and were shown");

    // VIF1: no VIFcode it did not know, and the double buffer where the second mesh's last MSCNT
    // left it. A mesh's MSCAL flips it once and each packet once more, so the packets alternate,
    // the first in the buffer at BASE + OFFSET.
    const Mesh &mesh = *second.mesh;
    const MeshPacket *packets = second.packets.get();
    const uint32_t stat = read32(vif1::STAT);
    const uint32_t offset = chessboard_vu1::bufferQwords(mesh);
    const uint32_t firstBuffer = chessboard_vu1::BUFFERS + offset;
    const uint32_t secondBuffer = chessboard_vu1::BUFFERS;
    const uint32_t last = second.packetCount - 1;
    const uint32_t lastBuffer = last % 2 == 0 ? firstBuffer : secondBuffer;
    const uint32_t otherBuffer = last % 2 == 0 ? secondBuffer : firstBuffer;
    check((stat & STAT_ER1) == 0, "VIF1 met no VIFcode it did not know");
    checkEq(read32(VIF1_BASE) & 0x3FF, chessboard_vu1::BUFFERS, "VIF1_BASE");
    checkEq(read32(VIF1_OFST) & 0x3FF, offset, "VIF1_OFST");
    checkEq(read32(VIF1_TOP) & 0x3FF, lastBuffer, "VIF1_TOP: the last packet's buffer");
    checkEq(read32(VIF1_TOPS) & 0x3FF, otherBuffer, "VIF1_TOPS: the other buffer");
    checkEq(read32(VIF1_ITOP) & 0x3FF, packets[last].vertices, "VIF1_ITOP: the last packet's vertex count");

    // VU1's memory: the second mesh's constants, and its last two packets with their GS packets.
    uint32_t wrong = 0;
    uint32_t words[chessboard_vu1::CONSTANT_QWORDS * 4];
    std::memcpy(words, &secondConstants, sizeof words);
    for (uint32_t i = 0; i < chessboard_vu1::CONSTANT_QWORDS * 4; ++i)
        wrong += vuWord(chessboard_vu1::CONSTANTS, i) != words[i];
    checkEq(wrong, 0, "words of the second mesh's constants that differ in VU memory");

    Tally tally;
    const float depthMax = presenter.depthMax();
    checkEq(
        compareBuffer(lastBuffer, packets[last], secondConstants, depthMax, tally), 0,
        "wrong words in the last packet's buffer");
    checkEq(
        compareBuffer(otherBuffer, packets[last - 1], secondConstants, depthMax, tally), 0,
        "wrong words in the buffer of the packet before the last");
    std::printf(
        "ee_chessboard: %d frames of the %s and then the %s; the %s's packets %u and %u of %u are in VU memory at %u "
        "and %u (%u and %u vertices); worst difference from the model: colour %d, x or y %d, z %d\n",
        FRAMES, first.name, second.name, second.name, (unsigned)(last - 1), (unsigned)last,
        (unsigned)second.packetCount, (unsigned)otherBuffer, (unsigned)lastBuffer, (unsigned)packets[last - 1].vertices,
        (unsigned)packets[last].vertices, tally.worstColour, tally.worstXy, tally.worstZ);
}

} // namespace

int main()
{
    g_name = "ee_chessboard";
    const DisplayConfig display; // PAL, 640 wide, a 32-bit Z buffer
    Foundry foundry(display.standard);
    Presenter presenter(foundry, display);
    const Extent extent = presenter.extent();
    const float depthMax = presenter.depthMax();

    Piece pieces[] = {
        {"pawn", pawn_ems, {}, {}},     {"rook", rook_ems, {}, {}},   {"knight", knight_ems, {}, {}},
        {"bishop", bishop_ems, {}, {}}, {"queen", queen_ems, {}, {}}, {"king", king_ems, {}, {}},
    };
    constexpr uint32_t PIECES = sizeof pieces / sizeof pieces[0];
    uint32_t packetTotal = 0;
    for (Piece &piece : pieces)
    {
        piece.mesh = std::make_unique<Mesh>(piece.file);
        EG_ASSERT(chessboard_vu1::draws(*piece.mesh));
        piece.packets = std::make_unique<MeshPacket[]>(piece.mesh->packetCount());
        piece.packetCount = walk(*piece.mesh, piece.packets.get(), piece.mesh->packetCount());
        check(piece.packetCount >= 2, "a piece is two packets or more");
        packetTotal += piece.packetCount;
    }
    foundry.uploadVU1Program(chessboard_vu1_CodeStart, chessboard_vu1_CodeEnd, ELSEWHERE);
    foundry.writeBackDataCache();
    std::printf("ee_chessboard: %u pieces, %u packets in their chains\n", (unsigned)PIECES, (unsigned)packetTotal);
    if (g_failures != 0)
    {
        std::printf("ee_chessboard: %d checks, %d failures\n", g_checks, g_failures);
        SleepThread();
        return 1;
    }

    // The side of the clip volume, as an angle from the way the camera looks: REACH pixels from the
    // screen's centre, where half the screen's width is the field of view's.
    const float sideTangent = chessboard_vu1::REACH / ((float)extent.width * 0.5f) * ASPECT * std::tan(FOV_Y * 0.5f);
    const float sideAngle = std::atan(sideTangent);

    // From across the board: the whole piece is in view and all of it is drawn.
    const View across{"from across the board", {5.0f, -4.0f, 2.5f}, {0, 0, 0}, WHITE_PIECES};
    const Tally acrossTally = testView(pieces, PIECES, across, extent, depthMax, ELSEWHERE);
    checkEq(acrossTally.drawn, acrossTally.triangles, "from across the board every triangle is drawn");

    // Close enough for the near plane to go through the piece.
    const View close{"up close", {0.27f, -0.13f, 0.05f}, {0, 0, 0}, BLACK_PIECES};
    const Tally closeTally = testView(pieces, PIECES, close, extent, depthMax, ELSEWHERE);
    check(closeTally.drawn > 0 && closeTally.leftOutNearFar > 0, "up close some is drawn and some is too near");

    // From the middle of the piece: it is all round the camera, behind it as well.
    const View inside{"from inside", {0, 0, 0}, {0.5f, -0.3f, 0.1f}, WHITE_PIECES};
    const Tally insideTally = testView(pieces, PIECES, inside, extent, depthMax, ELSEWHERE);
    check(insideTally.leftOutNearFar > insideTally.drawn, "from inside most of it is too near or behind");

    // With the far plane through the middle of the piece.
    const Vec3 away = normalize(Vec3{1.0f, -0.2f, 0.3f});
    Tally farTally;
    for (Piece &piece : pieces)
    {
        const float *sphere = piece.mesh->header().sphere;
        const Vec3 centre{sphere[0], sphere[1], sphere[2]};
        const chessboard_vu1::Constants constants =
            constantsFor(*piece.mesh, extent, depthMax, centre + away * FAR_DISTANCE, centre, BLACK_PIECES);
        farTally.add(testPackets(piece, constants, depthMax, ELSEWHERE, "at the far plane"));
    }
    checkEq(farTally.outOfRange, 0, "vertices inside the clip volume that the GS could not be given");
    check(farTally.drawn > 0 && farTally.leftOutNearFar > 0, "at the far plane some is drawn and some is beyond it");
    std::printf(
        "ee_chessboard: at the far plane: %u triangles: %u drawn, %u left out beyond it, %u too close to a plane to "
        "check; worst difference from the model: colour %d, x or y %d, z %d\n",
        (unsigned)farTally.triangles, (unsigned)farTally.drawn, (unsigned)farTally.leftOutNearFar,
        (unsigned)farTally.uncertain, farTally.worstColour, farTally.worstXy, farTally.worstZ);

    // Looking away from the piece, so far that a side of the clip volume goes through its middle:
    // what is drawn has an X near the end of the GS's range. The camera is off the planes the piece
    // is symmetrical about, where a side of the clip volume would go through a whole row of its
    // vertices and the model could say nothing of them.
    const Vec3 asideEye{3.0f, -0.55f, 0.3f};
    const float turned = std::atan2(-asideEye.y, asideEye.x) + sideAngle;
    const View aside{
        "off to the side",
        asideEye,
        {asideEye.x - std::cos(turned), asideEye.y + std::sin(turned), asideEye.z},
        WHITE_PIECES};
    const Tally asideTally = testView(pieces, PIECES, aside, extent, depthMax, ELSEWHERE);
    check(asideTally.drawn > 0 && asideTally.leftOutSides > 0, "off to the side some is drawn and some is outside");

    // Frames as the sample draws them, a pawn and then a knight.
    {
        const Mesh &pawn = *pieces[0].mesh;
        const Mesh &knight = *pieces[2].mesh;
        const chessboard_vu1::Constants pawnConstants =
            constantsFor(pawn, extent, depthMax, Vec3{9, -21, 14}, Vec3{0, 0, 3}, WHITE_PIECES);
        const chessboard_vu1::Constants knightConstants =
            constantsFor(knight, extent, depthMax, Vec3{-11, -16, 9}, Vec3{0, 0, 3}, BLACK_PIECES);
        testFrames(foundry, presenter, pieces[0], pawnConstants, pieces[2], knightConstants, ELSEWHERE);

        // The comparison has to be able to fail: the knight's last packet is still in its buffer as
        // the frames left it, which is not what the model makes of it with the pawn's constants.
        Tally unused;
        const uint32_t last = pieces[2].packetCount - 1;
        const uint32_t buffer = chessboard_vu1::BUFFERS + (last % 2 == 0 ? chessboard_vu1::bufferQwords(knight) : 0);
        check(
            compareBuffer(buffer, pieces[2].packets[last], pawnConstants, depthMax, unused) != 0,
            "the comparison tells one set of constants from another");
    }

    // And where every other sample's microprogram is, at the start of micro memory.
    foundry.uploadVU1Program(chessboard_vu1_CodeStart, chessboard_vu1_CodeEnd, 0);
    const View again{"up close, loaded at 0", close.eye, close.target, close.material};
    const Tally againTally = testView(pieces, PIECES, again, extent, depthMax, 0);
    checkEq(againTally.drawn, closeTally.drawn, "the same triangles are drawn wherever it is loaded");

    std::printf("ee_chessboard: %d checks, %d failures\n", g_checks, g_failures);
    SleepThread();
    return g_failures ? 1 : 0;
}
