// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// EE-side check of s02_clipping's microprogram, s02_clipping_vu1.vcl, on its own mesh. Build with
// make test-ee, boot build/endgame/tests/ee_clipping.elf on PCSX2 or a console, and read the
// console: the last line is "ee_clipping: N checks, M failures".
//
// For each of a handful of cameras it sends every packet of the checkerboard through the
// microprogram by itself, reads VU1's memory back while everything is stopped, and compares every
// vertex with tests/clipping_model.h: the colour, which must be the mesh's; X, Y and Z, for the
// vertices the GS could be given; and ADC, the microprogram's verdict on the triangle the vertex
// completes. The cameras are chosen so that between them the board crosses every plane of the clip
// volume, and the test says how many triangles each one drew and why it left out the others.
//
// The clipper's fans are checked the same way. Only the last two are still in VU memory after a
// packet, one in each fan buffer, so a packet with cut triangles is sent again cut short after
// each group that has one, and the last two fans compared each time: every fan of a mesh with no
// more than two cut triangles to a group, which a mesh of separate quads is.
//
// It also checks the guard band's promise on the real mesh: no vertex of a triangle that is drawn
// lies outside the GS's coordinate range.

#include "clipping_model.h"
#include "ee_mesh.h"
#include "app/app.h"
#include "core/math.h"
#include "dynamics/camera_controller.h"
#include "graphics/camera.h"
#include "graphics/dma.h"
#include "graphics/mesh.h"
#include "graphics/packet_buffer.h"
#include "s02_clipping_vu1.h"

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

extern "C" {
extern const uint8_t checkerboard_ems[]; // samples/src/s02_assets.S
}

namespace {

// The sample's view (s02_clipping.cpp).
constexpr float FOV_Y = 45.0f * 3.14159265f / 180.0f;
constexpr float ASPECT = 4.0f / 3.0f;
constexpr float NEAR_DISTANCE = 1.25f;
constexpr float FAR_DISTANCE = 160.0f;

// A VU does not round as the EE does (and an emulator's VU not quite as a VU), so the last unit of
// a coordinate may differ. Z is built from two products that nearly cancel near the far plane.
constexpr int XY_TOLERANCE = 1; // sixteenths of a pixel
constexpr int Z_TOLERANCE = 32; // of 16,777,216

// A fan's new vertices come out of a divide and a multiply more than the others.
constexpr int FAN_XY_TOLERANCE = 2;
constexpr int FAN_Z_TOLERANCE = 64;

// What a camera's pass over the mesh found.
struct Tally
{
    uint32_t vertices = 0;
    uint32_t drawn = 0;          // triangles sent to the GS
    uint32_t crossingGuard = 0;  // of those, with a vertex outside the guard band
    uint32_t leftOutNearFar = 0; // with a vertex beyond the near or the far plane
    uint32_t leftOutOutside = 0; // wholly outside one side of the guard band
    uint32_t uncertain = 0;      // a vertex too near a plane for the model to say
    uint32_t outOfReach = 0;     // drawn, with a vertex the GS cannot hold
    int worstXy = 0;
    int worstZ = 0;

    uint32_t fans = 0;          // cut triangles compared
    uint32_t fanVertices = 0;   // their vertices
    uint32_t fansUncertain = 0; // not compared: the model cannot say what the fan is, or where
    uint32_t fansOutOfReach = 0;
    int worstFanXy = 0;
    int worstFanZ = 0;
};

// The cut triangles of a packet, in the order the clipper meets them.
struct PacketFan
{
    uint32_t vertex; // the index of the vertex that completes the triangle
    clipping_model::Fan fan;
    bool known; // false once the model cannot say how many fans came before, so which buffer
};

// Fills fans with the model's fans for the packet and returns how many there are.
uint32_t modelFans(
    const MeshPacket &packet,
    const clipping_vu1::Constants &constants,
    PacketFan *fans)
{
    uint32_t count = 0;
    bool known = true;
    clipping_model::History history;
    clipping_model::Vertex before[2]{};
    for (uint32_t index = 0; index < packet.vertices; ++index)
    {
        clipping_model::Group group;
        std::memcpy(&group, packet.data + (index / 4) * 32, sizeof group);
        const clipping_model::Vertex v = clipping_model::vertex(constants, group, index % 4, history);
        const bool certain = v.flagsCertain && before[0].flagsCertain && before[1].flagsCertain;
        if (!v.noKick && !certain)
            known = false; // cut or not, there is no telling
        else if (clipping_model::cuts(before[1], before[0], v))
            fans[count++] = {index, clipping_model::fan(constants, before[1], before[0], v), known};
        before[1] = before[0];
        before[0] = v;
    }
    return count;
}

// Compares a fan buffer with the fan that should be in it. Returns the number of words wrong.
uint32_t compareFan(
    uint32_t buffer,
    const clipping_model::Fan &want,
    Tally &tally)
{
    uint32_t wrong = 0;
    const Qword tag = clipping_vu1::fanTag(want.count);
    wrong += vuWord(buffer, 0) != (uint32_t)tag.lo;
    wrong += vuWord(buffer, 1) != (uint32_t)(tag.lo >> 32);
    wrong += vuWord(buffer, 2) != (uint32_t)tag.hi;
    wrong += vuWord(buffer, 3) != (uint32_t)(tag.hi >> 32);
    for (uint32_t j = 0; j < want.count; ++j)
    {
        const uint32_t at = buffer + 1 + clipping_vu1::OUTPUT_QWORDS_PER_VERTEX * j;
        for (int i = 0; i < 4; ++i)
            wrong += vuWord(at, i) != want.rgba[i];
        for (int i = 0; i < 3; ++i)
        {
            const int d = std::abs((int32_t)vuWord(at + 1, i) - want.xyz[j][i]);
            int &worst = i < 2 ? tally.worstFanXy : tally.worstFanZ;
            worst = d > worst ? d : worst;
            wrong += d > (i < 2 ? FAN_XY_TOLERANCE : FAN_Z_TOLERANCE);
        }
        wrong += vuWord(at + 1, 3) != 0; // ADC clear
        const float reach = clipping_vu1::GS_REACH * 16.0f;
        tally.fansOutOfReach += std::fabs((float)want.xyz[j][0] - 2048.0f * 16.0f) > reach ||
                                std::fabs((float)want.xyz[j][1] - 2048.0f * 16.0f) > reach || want.xyz[j][2] < 0;
    }
    ++tally.fans;
    tally.fanVertices += want.count;
    return wrong;
}

// Compares the buffer at the given place in VU memory with the packet that should be in it and
// with what the model makes of that packet. Returns the number of words that are wrong.
uint32_t compareBuffer(
    uint32_t buffer,
    const MeshPacket &packet,
    const clipping_vu1::Constants &constants,
    Tally &tally)
{
    uint32_t wrong = 0;

    // The packet, as the VIF unpacked it.
    for (uint32_t i = 0; i < packet.qwords * 4; ++i)
        wrong += vuWord(buffer, i) != packet.data[i];

    // The GIFtag, with the packet's vertex count and EOP.
    const uint32_t output = buffer + constants.outputOffset;
    const Qword tag = clipping_vu1::gifTag(packet.vertices);
    wrong += vuWord(output, 0) != (uint32_t)tag.lo;
    wrong += vuWord(output, 1) != (uint32_t)(tag.lo >> 32);
    wrong += vuWord(output, 2) != (uint32_t)tag.hi;
    wrong += vuWord(output, 3) != (uint32_t)(tag.hi >> 32);

    // The vertices, padding included: the microprogram works in whole groups.
    const uint32_t groups = (packet.vertices + 3) / 4;
    clipping_model::History history;
    clipping_model::Vertex before[2]{};
    for (uint32_t g = 0; g < groups; ++g)
    {
        clipping_model::Group group;
        std::memcpy(&group, packet.data + g * 32, sizeof group);
        for (int lane = 0; lane < 4; ++lane)
        {
            const uint32_t index = g * 4 + lane;
            const clipping_model::Vertex want = clipping_model::vertex(constants, group, lane, history);
            const uint32_t at = output + 1 + clipping_vu1::OUTPUT_QWORDS_PER_VERTEX * index;
            for (int i = 0; i < 4; ++i)
                wrong += vuWord(at, i) != want.rgba[i];
            if (want.inRange)
            {
                for (int i = 0; i < 2; ++i)
                {
                    const int d = std::abs((int32_t)vuWord(at + 1, i) - want.xyz[i]);
                    tally.worstXy = d > tally.worstXy ? d : tally.worstXy;
                    wrong += d > XY_TOLERANCE;
                }
                const int d = std::abs((int32_t)vuWord(at + 1, 2) - want.xyz[2]);
                tally.worstZ = d > tally.worstZ ? d : tally.worstZ;
                wrong += d > Z_TOLERANCE;
            }

            // ADC is bit 15 of the XYZ2's fourth word. A vertex of the packet proper that the mesh
            // lets draw completes a triangle, which is what the tally counts.
            const bool adc = (vuWord(at + 1, 3) & 0x8000) != 0;
            const bool kicks = index < packet.vertices && (group.kick[lane] & 0x8000) == 0;
            if (!want.adcCertain && kicks)
                ++tally.uncertain;
            else
                wrong += adc != want.adc;
            if (kicks && want.adcCertain)
            {
                const uint32_t any = want.flags | before[0].flags | before[1].flags;
                const uint32_t all = want.flags & before[0].flags & before[1].flags;
                if (!want.adc)
                {
                    ++tally.drawn;
                    tally.crossingGuard += any != 0;
                    tally.outOfReach += !(want.inRange && before[0].inRange && before[1].inRange);
                }
                else if (any & (clipping_model::near | clipping_model::far))
                    ++tally.leftOutNearFar;
                else if (all != 0)
                    ++tally.leftOutOutside;
            }
            before[1] = before[0];
            before[0] = want;
        }
    }
    tally.vertices += packet.vertices;
    return wrong;
}

clipping_vu1::Constants constantsFor(
    const VuMesh &mesh,
    Extent extent,
    const Transform &transform)
{
    const Camera camera{transform, FOV_Y, ASPECT, NEAR_DISTANCE, FAR_DISTANCE};
    return clipping_vu1::makeConstants(camera.projection(), camera.view(), extent, DEPTH_MAX_32, mesh);
}

// Every packet through the microprogram by itself: the constants and the MSCAL, then the packet
// where it lies in the file behind a ref tag that carries its ITOP and its UNPACK, then an MSCNT
// and a FLUSH. That is the chain's own sequence for one packet, so the packet lands in the buffer
// at BASE + OFFSET.
// The first so many vertices of a packet through the microprogram by itself.
void sendPacket(
    Packet &p,
    const VuMesh &mesh,
    const MeshPacket &packet,
    uint32_t vertices,
    const clipping_vu1::Constants &constants)
{
    const uint32_t offset = clipping_vu1::bufferQwords(mesh);
    p.reset();
    const uint32_t setUp = p.reserveQwords(1);
    p.vif(vif::base(clipping_vu1::BUFFERS));
    p.vif(vif::offset(offset));
    p.vif(vif::stcycl(1, 1));
    p.vif(vif::unpackV4_32(clipping_vu1::CONSTANTS, clipping_vu1::CONSTANT_QWORDS, false));
    p.words(reinterpret_cast<const uint32_t *>(&constants), clipping_vu1::CONSTANT_QWORDS * 4);
    p.vif(vif::mscal(clipping_vu1::PROGRAM_START));
    p.alignQword(vif::nop());
    p.setQword(setUp, dma::tag(p.qwords() - setUp - 1, dma::Id::cnt), dword(vif::nop(), vif::nop()));
    p.qword(
        dma::tag(packet.qwords, dma::Id::ref, mem::physical(packet.data)),
        dword(vif::itop(vertices), vif::unpackV4_32(0, packet.qwords, true)));
    p.qword(dma::tag(0, dma::Id::end), dword(vif::mscnt(), vif::flush()));
    dma::wait(dma::Channel::vif1);
    dma::sendChain(dma::Channel::vif1, p.data(), true);
    waitForIdle();
}

Tally testPackets(
    const VuMesh &mesh,
    const MeshPacket *packets,
    uint32_t packetCount,
    const clipping_vu1::Constants &constants,
    const char *name,
    bool report = true)
{
    const uint32_t buffer = clipping_vu1::BUFFERS + clipping_vu1::bufferQwords(mesh);
    PacketBuffer chain(32);
    Packet &p = chain.packet();
    const auto fans = std::make_unique<PacketFan[]>(mesh.packetVertices());
    Tally tally;
    uint32_t wrongPackets = 0;
    uint32_t wrongWords = 0;
    uint32_t wrongFans = 0;
    for (uint32_t i = 0; i < packetCount; ++i)
    {
        const MeshPacket &packet = packets[i];
        sendPacket(p, mesh, packet, packet.vertices, constants);
        uint32_t wrong = compareBuffer(buffer, packet, constants, tally);

        // The fans: after each group that has one, the last two the clipper made by then. The
        // constants go with every send, so the first fan is always in fan buffer 0.
        const uint32_t fanCount = modelFans(packet, constants, fans.get());
        for (uint32_t f = 0; f < fanCount; ++f)
        {
            const uint32_t group = fans[f].vertex / 4;
            if (f + 1 < fanCount && fans[f + 1].vertex / 4 == group)
                continue; // not the group's last
            const uint32_t sent = (group + 1) * 4 < packet.vertices ? (group + 1) * 4 : packet.vertices;
            if (sent != packet.vertices)
                sendPacket(p, mesh, packet, sent, constants);
            for (uint32_t back = 0; back < 2 && back <= f; ++back)
            {
                const PacketFan &want = fans[f - back];
                if (back == 1 && want.vertex / 4 != group)
                    break; // compared with its own group
                if (!want.known || !want.fan.certain)
                {
                    ++tally.fansUncertain;
                    continue;
                }
                const uint32_t fanWrong = compareFan(clipping_vu1::fanBuffer(mesh, (f - back) % 2), want.fan, tally);
                if (fanWrong != 0 && wrongFans < 5)
                    std::printf(
                        "ee_clipping: %s: packet %u: the fan of vertex %u has %u wrong words\n", name, (unsigned)i,
                        (unsigned)want.vertex, (unsigned)fanWrong);
                wrongFans += fanWrong != 0;
            }
        }
        if (fanCount != 0)
            sendPacket(p, mesh, packet, packet.vertices, constants); // as the last check below expects
        if (wrong != 0 && wrongPackets < 5)
            std::printf(
                "ee_clipping: %s: packet %u of %u vertices has %u wrong words\n", name, (unsigned)i,
                (unsigned)packet.vertices, (unsigned)wrong);
        wrongPackets += wrong != 0;
        wrongWords += wrong;
    }
    checkEq(wrongPackets, 0, "packets VU1 and the model disagree about");
    checkEq(wrongWords, 0, "words VU1 and the model disagree about");
    checkEq(wrongFans, 0, "fans VU1 and the model disagree about");
    checkEq(tally.fansOutOfReach, 0, "fan vertices outside the GS's coordinate range");
    checkEq(tally.outOfReach, 0, "drawn triangles with a vertex outside the GS's coordinate range");
    checkEq(
        tally.drawn + tally.leftOutNearFar + tally.leftOutOutside + tally.uncertain, mesh.triangleCount(),
        "triangles accounted for");
    check((read32(vif1::STAT) & STAT_ER1) == 0, "VIF1 met no VIFcode it did not know");
    if (!report)
        return tally;
    std::printf(
        "ee_clipping: %s: %u vertices; %u triangles drawn (%u across the guard band's edge), %u left out at the near "
        "or far plane, %u outside the guard band, %u too close to a plane to check; worst difference from the model: "
        "x or y %d, z %d\n",
        name, (unsigned)tally.vertices, (unsigned)tally.drawn, (unsigned)tally.crossingGuard,
        (unsigned)tally.leftOutNearFar, (unsigned)tally.leftOutOutside, (unsigned)tally.uncertain, tally.worstXy,
        tally.worstZ);
    std::printf(
        "ee_clipping: %s: %u triangles cut at the near plane into fans of %u vertices, %u more not compared; worst "
        "difference from the model: x or y %d, z %d\n",
        name, (unsigned)tally.fans, (unsigned)tally.fanVertices, (unsigned)tally.fansUncertain, tally.worstFanXy,
        tally.worstFanZ);
    return tally;
}

Transform cameraAt(
    const Vec3 &position,
    float yaw,
    float pitch)
{
    FreeCameraController camera;
    camera.position = position;
    camera.yaw = yaw;
    camera.pitch = pitch;
    return camera.transform();
}

} // namespace

int main()
{
    g_name = "ee_clipping";
    const DisplayConfig display; // PAL, 640 wide, a 32-bit Z buffer, which is DEPTH_MAX_32
    Foundry foundry(display.standard);
    Presenter presenter(foundry, display);

    const VuMesh mesh(checkerboard_ems);
    EG_ASSERT(clipping_vu1::draws(mesh));
    foundry.uploadVU1Program(clipping_vu1_CodeStart, clipping_vu1_CodeEnd, clipping_vu1::PROGRAM_START);
    foundry.writeBackDataCache();

    const auto packets = std::make_unique<MeshPacket[]>(mesh.packetCount());
    const uint32_t packetCount = walk(mesh, packets.get(), mesh.packetCount());
    std::printf(
        "ee_clipping: %u packets, %u strip vertices in the chain\n", (unsigned)packetCount,
        (unsigned)mesh.vertexCount());
    if (packetCount < 2 || g_failures != 0)
    {
        std::printf("ee_clipping: %d checks, %d failures\n", g_checks, g_failures);
        SleepThread();
        return 1;
    }
    const Extent extent = presenter.extent();

    // High above the middle, looking down at the whole board's middle: everything drawn or off
    // the sides, nothing near.
    const clipping_vu1::Constants high = constantsFor(mesh, extent, cameraAt({0, 40, 0.5f}, 0.3f, -1.5f));
    const Tally highTally = testPackets(mesh, packets.get(), packetCount, high, "from high above");
    check(
        highTally.drawn > 0 && highTally.leftOutOutside > 0, "from high above some is drawn and some is off the sides");
    checkEq(highTally.leftOutNearFar, 0, "from high above nothing is near or far");

    // Low over the board and looking down, as the tour's lowest point: the near plane cuts squares.
    const clipping_vu1::Constants low = constantsFor(mesh, extent, cameraAt({3.3f, 1.5f, 7.7f}, 0.7f, -0.65f));
    const Tally lowTally = testPackets(mesh, packets.get(), packetCount, low, "low, looking down");
    check(lowTally.leftOutNearFar > 0, "low down some triangles cross the near plane");
    check(lowTally.fans > 0 && lowTally.fanVertices > 3 * lowTally.fans, "low down some are cut, some into four");
    checkEq(highTally.fans + highTally.fansUncertain, 0, "from high above nothing is cut");
    check(lowTally.crossingGuard > 0, "low down some drawn triangles cross the guard band's edge");

    // Standing on the board, level: the board goes through the eye, behind it and to both sides.
    const clipping_vu1::Constants standing = constantsFor(mesh, extent, cameraAt({0.4f, 0.3f, 0.2f}, 2.0f, 0.0f));
    testPackets(mesh, packets.get(), packetCount, standing, "standing on the board");

    // Under the board, looking up through it.
    const clipping_vu1::Constants under = constantsFor(mesh, extent, cameraAt({-5.2f, -3.0f, 9.1f}, -1.0f, 1.2f));
    testPackets(mesh, packets.get(), packetCount, under, "from underneath");

    // Far off one corner, looking back along the diagonal: the far corner is beyond the far plane.
    const clipping_vu1::Constants distant = constantsFor(mesh, extent, cameraAt({110, 8, 110}, -0.785398f, -0.05f));
    const Tally distantTally = testPackets(mesh, packets.get(), packetCount, distant, "from far off a corner");
    check(distantTally.leftOutNearFar > 0, "from far off some triangles are beyond the far plane");

    // Skimming the board from a dozen places, for the clipper: the near plane meets only a few
    // squares at a time, and different ones each time.
    uint32_t skimFans = 0, skimVertices = 0, skimUncertain = 0;
    int skimXy = 0, skimZ = 0;
    for (int i = 0; i < 12; ++i)
    {
        const float t = (float)i;
        const Transform camera =
            cameraAt({-20.0f + 3.7f * t, 0.2f + 0.15f * t, 15.0f - 2.9f * t}, 0.55f * t, -0.9f + 0.12f * t);
        const Tally tally =
            testPackets(mesh, packets.get(), packetCount, constantsFor(mesh, extent, camera), "skimming", false);
        skimFans += tally.fans;
        skimVertices += tally.fanVertices;
        skimUncertain += tally.fansUncertain;
        skimXy = tally.worstFanXy > skimXy ? tally.worstFanXy : skimXy;
        skimZ = tally.worstFanZ > skimZ ? tally.worstFanZ : skimZ;
    }
    std::printf(
        "ee_clipping: skimming, 12 cameras: %u triangles cut at the near plane into fans of %u vertices, %u more not "
        "compared; worst difference from the model: x or y %d, z %d\n",
        (unsigned)skimFans, (unsigned)skimVertices, (unsigned)skimUncertain, skimXy, skimZ);
    check(skimFans >= 50 && skimVertices > 3 * skimFans, "skimming, many triangles are cut");

    // The comparison has to be able to fail: the last packet is still in its buffer as the last
    // camera left it, which is not what the model makes of it with the first.
    Tally unused;
    const uint32_t buffer = clipping_vu1::BUFFERS + clipping_vu1::bufferQwords(mesh);
    check(
        compareBuffer(buffer, packets[packetCount - 1], high, unused) != 0,
        "the comparison tells one camera from another");

    std::printf("ee_clipping: %d checks, %d failures\n", g_checks, g_failures);
    SleepThread();
    return g_failures ? 1 : 0;
}
