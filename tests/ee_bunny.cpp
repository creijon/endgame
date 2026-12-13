// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// EE-side check of what s04_bunny puts through VIF1 and VU1: the bunny's .vum file, the frame's
// call to its chain, and the microprogram s04_bunny_vu1.vcl. Build with make test-ee, boot
// build/endgame/tests/ee_bunny.elf on PCSX2 or a console, and read the console: the last line is
// "ee_bunny: N checks, M failures".
//
// It draws frames as the sample does, through the Conductor with the sample's own VIF codes
// (bunny_vu1::draw), and then reads VIF1's registers and VU1's memory, which the EE can do while
// VU1 is stopped. The mesh's last two packets are still there, one in each buffer, with what the
// microprogram made of them behind them. That shows the chain was followed to its end, with the
// double buffer and the vertex counts where mesh.h says they will be. Then it sends every packet
// of the mesh through the microprogram by itself, with two sets of constants, and compares every
// vertex VU1 wrote with tests/bunny_model.h. The second set has the camera on the far side from
// the light, where the first two packets of a frame say nothing about the highlight.

#include "bunny_model.h"
#include "ps2/app.h"
#include "ps2/dma.h"
#include "ps2/math.h"
#include "ps2/mesh.h"
#include "ps2/packet_buffer.h"
#include "s04_bunny_vu1.h"

#include <kernel.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

using namespace endgame;

extern "C" {
extern const uint8_t stanford_bunny_vum[]; // samples/src/s04_assets.S
}

namespace {

int g_checks = 0;
int g_failures = 0;

void check(
    bool ok,
    const char *what)
{
    ++g_checks;
    if (!ok)
    {
        ++g_failures;
        if (g_failures <= 40)
            std::printf("ee_bunny: FAIL %s\n", what);
    }
}

void checkEq(
    uint32_t got,
    uint32_t want,
    const char *what)
{
    ++g_checks;
    if (got != want)
    {
        ++g_failures;
        if (g_failures <= 40)
            std::printf("ee_bunny: FAIL %s: got %08x, want %08x\n", what, (unsigned)got, (unsigned)want);
    }
}

// VIF1's registers past the ones hw.h names, and the bits of VIF1_STAT (EE p.124-146).
constexpr uintptr_t VIF1_ITOPS = 0x10003C90;
constexpr uintptr_t VIF1_BASE = 0x10003CA0;
constexpr uintptr_t VIF1_OFST = 0x10003CB0;
constexpr uintptr_t VIF1_TOPS = 0x10003CC0;
constexpr uintptr_t VIF1_ITOP = 0x10003CD0;
constexpr uintptr_t VIF1_TOP = 0x10003CE0;
constexpr uint32_t STAT_VPS = 3u << 0;      // not idle
constexpr uint32_t STAT_VEW = 1u << 2;      // waiting for the microprogram
constexpr uint32_t STAT_VGW = 1u << 3;      // waiting for the GIF
constexpr uint32_t STAT_DBF = 1u << 7;      // TOPS is BASE + OFFSET
constexpr uint32_t STAT_ER1 = 1u << 13;     // a VIFcode it does not know
constexpr uint32_t STAT_FQC = 31u << 24;    // qwords still in its FIFO
constexpr uint32_t VPU_STAT_VBS1 = 1u << 8; // VU1 is running (VU p.204)

// GIF_STAT (EE p.164): a request waiting on any path, output going on, a path active, or qwords
// in the FIFO.
constexpr uint32_t GIF_STAT_BUSY = 7u << 6 | 1u << 9 | 3u << 10 | 31u << 24;

// VU Mem1 as the EE sees it (VU p.55).
constexpr uintptr_t VU1_MEM = 0x1100C000;

uint32_t vuWord(
    uint32_t qword,
    uint32_t word)
{
    return *reinterpret_cast<const volatile uint32_t *>(VU1_MEM + qword * 16 + word * 4);
}

uint32_t vpuStat()
{
    uint32_t v;
    __asm__ __volatile__("cfc2 %0, $vi29" : "=r"(v));
    return v;
}

// The EE may read VIF1's registers only while VIF1 is stopped, and VU1's memory only while VU1,
// VIF1 and the GIF all are (EE p.84-85, p.124). The DMAC is done when it has handed VIF1 the last
// qword; the other three are done some time later.
void waitForIdle()
{
    dma::wait(dma::Channel::vif1);
    for (uint32_t i = 0; i < 200u * 1000u * 1000u; ++i)
    {
        if ((read32(vif1::STAT) & (STAT_VPS | STAT_VEW | STAT_VGW | STAT_FQC)) == 0 &&
            (vpuStat() & VPU_STAT_VBS1) == 0 && (read32(gifregs::STAT) & GIF_STAT_BUSY) == 0)
            return;
    }
    std::printf(
        "ee_bunny: VIF1, VU1 or the GIF never stopped (VIF1_STAT %08x, VPU-STAT %08x, GIF_STAT %08x)\n",
        (unsigned)read32(vif1::STAT), (unsigned)vpuStat(), (unsigned)read32(gifregs::STAT));
    PS2_ASSERT(!"VIF1, VU1 or the GIF never stopped");
}

// A packet of the mesh where it lies in the file.
struct MeshPacket
{
    uint32_t vertices;    // what the chain puts in ITOP for it
    const uint32_t *data; // its image, qwords * 4 words
    uint32_t qwords;
};

// Follows the mesh's chain as the DMAC and VIF1 do, from mesh.h's description of it, and lists the
// packets. Returns how many there are.
uint32_t walk(
    const VuMesh &mesh,
    MeshPacket *packets,
    uint32_t capacity)
{
    const Qword *tag = mesh.chain();
    uint32_t count = 0;
    uint32_t vertices = 0;
    uint32_t runs = 0;
    uint32_t chainQwords = 0;
    bool codesKnown = true;
    bool tagsKnown = true;
    for (;;)
    {
        const uint32_t qwc = (uint32_t)(tag->lo & 0xFFFF);
        const dma::Id id = (dma::Id)((tag->lo >> 28) & 7);
        tagsKnown = tagsKnown && (id == dma::Id::cnt || id == dma::Id::ret) && tag->hi == 0 && (tag->lo >> 32) == 0;
        const uint32_t *word = reinterpret_cast<const uint32_t *>(tag + 1);
        const uint32_t *end = word + qwc * 4;
        while (word < end)
        {
            const uint32_t code = *word++;
            const uint32_t command = (code >> 24) & 0x7F;
            if (command == vif::NOP || command == vif::STCYCL)
                continue;
            if (command == vif::ITOP)
                vertices = code & 0x3FF;
            else if (command == vif::MSCNT)
                ++runs;
            else if (code >> 24 == vif::unpackV4_32(0, 0, true) >> 24 && (code & 0xFFFF) == 0x8000)
            {
                // UNPACK V4-32 to TOPS + 0: a whole packet, since none of the bunny's passes 256 qwords
                uint32_t qwords = (code >> 16) & 0xFF;
                if (qwords == 0)
                    qwords = 256;
                PS2_ASSERT(count < capacity && word + qwords * 4 <= end);
                packets[count++] = MeshPacket{vertices, word, qwords};
                word += qwords * 4;
            }
            else
                codesKnown = false;
        }
        chainQwords += 1 + qwc;
        if (id != dma::Id::cnt || !tagsKnown || !codesKnown)
            break;
        tag = reinterpret_cast<const Qword *>(end);
    }
    check(tagsKnown, "the chain's tags are cnt and then ret, with no address and two VIF NOPs");
    check(codesKnown, "the chain holds only STCYCL, ITOP, MSCNT, NOP and UNPACK V4-32 to TOPS");
    checkEq(chainQwords, mesh.chainQwords(), "the chain is as long as the header says");
    checkEq(count, mesh.packetCount(), "packets in the chain");
    checkEq(runs, mesh.packetCount(), "MSCNTs in the chain, one a packet");
    uint32_t total = 0;
    for (uint32_t i = 0; i < count; ++i)
        total += packets[i].vertices;
    checkEq(total, mesh.vertexCount(), "vertices in the chain");
    return count;
}

// The worst differences between VU1 and the model, in the units of the fields.
struct Worst
{
    int colour = 0;
    int xy = 0;
    int z = 0;
};

int distance(
    int32_t a,
    int32_t b)
{
    return std::abs(a - b);
}

// A VU does not round as the EE does (and an emulator's VU not quite as a VU), so the last unit of
// a colour or a coordinate may differ. Z is 24 bits of a float's 24, built from four products:
// units there are the float's own rounding.
constexpr int COLOUR_TOLERANCE = 1;
constexpr int XY_TOLERANCE = 1; // sixteenths of a pixel
constexpr int Z_TOLERANCE = 32; // of 16,777,216

// Compares the buffer at the given place in VU memory with the packet that should be in it and
// with what the model makes of that packet. Returns the number of words that are wrong.
uint32_t compareBuffer(
    uint32_t buffer,
    const MeshPacket &packet,
    const bunny_vu1::Constants &constants,
    Worst &worst)
{
    uint32_t wrong = 0;

    // The packet, as the VIF unpacked it.
    for (uint32_t i = 0; i < packet.qwords * 4; ++i)
        wrong += vuWord(buffer, i) != packet.data[i];

    // The GIFtag, with the packet's vertex count and EOP.
    const uint32_t output = buffer + constants.outputOffset;
    const Qword tag = bunny_vu1::gifTag(packet.vertices);
    wrong += vuWord(output, 0) != (uint32_t)tag.lo;
    wrong += vuWord(output, 1) != (uint32_t)(tag.lo >> 32);
    wrong += vuWord(output, 2) != (uint32_t)tag.hi;
    wrong += vuWord(output, 3) != (uint32_t)(tag.hi >> 32);

    // The vertices, padding included: the microprogram works in whole groups.
    const uint32_t groups = (packet.vertices + 3) / 4;
    for (uint32_t g = 0; g < groups; ++g)
    {
        bunny_model::Group group;
        std::memcpy(&group, packet.data + g * 28, sizeof group);
        for (int lane = 0; lane < 4; ++lane)
        {
            const bunny_model::Vertex want = bunny_model::vertex(constants, group, lane);
            const uint32_t at = output + 1 + bunny_vu1::OUTPUT_QWORDS_PER_VERTEX * (g * 4 + lane);
            for (int i = 0; i < 4; ++i)
            {
                const int d = distance((int32_t)vuWord(at, i), want.rgba[i]);
                worst.colour = d > worst.colour ? d : worst.colour;
                wrong += d > COLOUR_TOLERANCE;
            }
            for (int i = 0; i < 2; ++i)
            {
                const int d = distance((int32_t)vuWord(at + 1, i), want.xyz[i]);
                worst.xy = d > worst.xy ? d : worst.xy;
                wrong += d > XY_TOLERANCE;
            }
            const int d = distance((int32_t)vuWord(at + 1, 2), want.xyz[2]);
            worst.z = d > worst.z ? d : worst.z;
            wrong += d > Z_TOLERANCE;
            wrong += vuWord(at + 1, 3) != want.adc;
        }
    }
    return wrong;
}

// The sample's numbers for the view, with the camera wherever the test wants it.
bunny_vu1::Constants constantsFor(
    const VuMesh &mesh,
    Extent extent,
    float azimuth,
    float elevation)
{
    const float *sphere = mesh.header().sphere;
    const Vec3 centre{sphere[0], sphere[1], sphere[2]};
    const float radius = sphere[3];
    const float level = std::cos(elevation);
    const Vec3 toViewer{level * std::sin(azimuth), std::sin(elevation), level * std::cos(azimuth)};
    const float distance = 2.8f * radius;
    const Vec3 eye{
        centre.x + distance * toViewer.x, centre.y + distance * toViewer.y, centre.z + distance * toViewer.z};
    const Mat4 objectToGs = gsViewport((float)extent.width, (float)extent.height, 16777216.0f) *
                            perspective(45.0f * 3.14159265f / 180.0f, 4.0f / 3.0f, 1.3f * radius, 4.3f * radius) *
                            lookAt(eye, centre, Vec3{0, 1, 0});
    bunny_vu1::Lighting lighting{};
    lighting.toLight = normalize(Vec3{0.35f, 0.80f, 0.50f});
    lighting.toViewer = toViewer;
    const float ambient[3] = {48.0f, 38.0f, 32.0f};
    const float diffuse[3] = {143.0f, 113.0f, 90.0f};
    const float specular[3] = {64.0f, 64.0f, 64.0f};
    for (int i = 0; i < 3; ++i)
    {
        lighting.ambient[i] = ambient[i];
        lighting.diffuse[i] = diffuse[i];
        lighting.specular[i] = specular[i];
    }
    return bunny_vu1::makeConstants(objectToGs, lighting, mesh);
}

// Draws the mesh each frame as the sample's renderer does.
class BunnyTestRenderer : public Renderer
{
public:
    BunnyTestRenderer(
        Foundry &foundry,
        const Presenter &presenter,
        const VuMesh &mesh,
        const bunny_vu1::Constants &constants)
        : Renderer(
              foundry,
              presenter,
              Path::vif1,
              ClearColor{
                  24,
                  24,
                  48})
        , m_mesh(mesh)
        , m_constants(constants)
    {
    }

protected:
    void render(FrameState &frame) override
    {
        bunny_vu1::draw(frame, m_mesh, m_constants);
        frame.packet().vif(vif::flush());
    }

private:
    const VuMesh &m_mesh;
    const bunny_vu1::Constants &m_constants;
};

// Whole frames through the Conductor, then what they leave behind.
void testFrames(
    Foundry &foundry,
    Presenter &presenter,
    const VuMesh &mesh,
    const MeshPacket *packets,
    uint32_t packetCount,
    const bunny_vu1::Constants &constants)
{
    constexpr int FRAMES = 3;
    {
        Conductor conductor(
            foundry, presenter, std::make_unique<BunnyTestRenderer>(foundry, presenter, mesh, constants), 4096);
        for (int i = 0; i < FRAMES; ++i)
            conductor.renderFrame();
    } // the Conductor waits for the last frame's FINISH as it goes
    waitForIdle();
    checkEq((uint32_t)presenter.presentedFrames(), FRAMES, "frames that reached FINISH and were shown");

    // VIF1: no VIFcode it did not know, and the double buffer where the last MSCNT left it. A frame
    // flips it once for the MSCAL and once for each packet, so the packets alternate, the first in
    // the buffer at BASE + OFFSET.
    const uint32_t stat = read32(vif1::STAT);
    const uint32_t offset = bunny_vu1::bufferQwords(mesh);
    const uint32_t first = bunny_vu1::BUFFERS + offset;
    const uint32_t second = bunny_vu1::BUFFERS;
    const uint32_t last = packetCount - 1;
    const uint32_t lastBuffer = last % 2 == 0 ? first : second;
    const uint32_t otherBuffer = last % 2 == 0 ? second : first;
    check((stat & STAT_ER1) == 0, "VIF1 met no VIFcode it did not know");
    checkEq(read32(VIF1_BASE) & 0x3FF, bunny_vu1::BUFFERS, "VIF1_BASE");
    checkEq(read32(VIF1_OFST) & 0x3FF, offset, "VIF1_OFST");
    checkEq(read32(VIF1_TOP) & 0x3FF, lastBuffer, "VIF1_TOP: the last packet's buffer");
    checkEq(read32(VIF1_TOPS) & 0x3FF, otherBuffer, "VIF1_TOPS: the other buffer");
    checkEq((stat & STAT_DBF) != 0, otherBuffer == first, "VIF1_STAT.DBF agrees with TOPS");
    checkEq(read32(VIF1_ITOP) & 0x3FF, packets[last].vertices, "VIF1_ITOP: the last packet's vertex count");
    checkEq(read32(VIF1_ITOPS) & 0x3FF, packets[last].vertices, "VIF1_ITOPS");

    // VU1's memory: the constants, and the last two packets with their GS packets.
    uint32_t wrong = 0;
    const uint32_t *words = reinterpret_cast<const uint32_t *>(&constants);
    for (uint32_t i = 0; i < bunny_vu1::CONSTANT_QWORDS * 4; ++i)
        wrong += vuWord(bunny_vu1::CONSTANTS, i) != words[i];
    checkEq(wrong, 0, "words of the constants that differ in VU memory");

    Worst worst;
    checkEq(compareBuffer(lastBuffer, packets[last], constants, worst), 0, "wrong words in the last packet's buffer");
    checkEq(
        compareBuffer(otherBuffer, packets[last - 1], constants, worst), 0,
        "wrong words in the buffer of the packet before the last");
    std::printf(
        "ee_bunny: %d frames; packets %u and %u of %u are in VU memory at %u and %u (%u and %u vertices); worst "
        "difference from the model: colour %d, x or y %d, z %d\n",
        FRAMES, (unsigned)(last - 1), (unsigned)last, (unsigned)packetCount, (unsigned)otherBuffer,
        (unsigned)lastBuffer, (unsigned)packets[last - 1].vertices, (unsigned)packets[last].vertices, worst.colour,
        worst.xy, worst.z);
}

// Every packet through the microprogram by itself: the constants and the MSCAL, then the packet
// where it lies in the file behind a ref tag that carries its ITOP and its UNPACK, then an MSCNT
// and a FLUSH. That is the chain's own sequence for one packet, so the packet lands in the buffer
// at BASE + OFFSET.
void testPackets(
    const VuMesh &mesh,
    const MeshPacket *packets,
    uint32_t packetCount,
    const bunny_vu1::Constants &constants,
    const char *name)
{
    const uint32_t offset = bunny_vu1::bufferQwords(mesh);
    const uint32_t buffer = bunny_vu1::BUFFERS + offset;
    PacketBuffer chain(32);
    Packet &p = chain.packet();
    Worst worst;
    uint32_t wrongPackets = 0;
    uint32_t wrongWords = 0;
    uint32_t vertices = 0;
    for (uint32_t i = 0; i < packetCount; ++i)
    {
        const MeshPacket &packet = packets[i];
        p.reset();
        const uint32_t setUp = p.reserveQwords(1);
        p.vif(vif::base(bunny_vu1::BUFFERS));
        p.vif(vif::offset(offset));
        p.vif(vif::stcycl(1, 1));
        p.vif(vif::unpackV4_32(bunny_vu1::CONSTANTS, bunny_vu1::CONSTANT_QWORDS, false));
        p.words(reinterpret_cast<const uint32_t *>(&constants), bunny_vu1::CONSTANT_QWORDS * 4);
        p.vif(vif::mscal(bunny_vu1::PROGRAM_START));
        p.alignQword(vif::nop());
        p.setQword(setUp, dma::tag(p.qwords() - setUp - 1, dma::Id::cnt), dword(vif::nop(), vif::nop()));
        p.qword(
            dma::tag(packet.qwords, dma::Id::ref, mem::physical(packet.data)),
            dword(vif::itop(packet.vertices), vif::unpackV4_32(0, packet.qwords, true)));
        p.qword(dma::tag(0, dma::Id::end), dword(vif::mscnt(), vif::flush()));
        dma::wait(dma::Channel::vif1);
        dma::sendChain(dma::Channel::vif1, p.data(), true);
        waitForIdle();

        const uint32_t wrong = compareBuffer(buffer, packet, constants, worst);
        if (wrong != 0 && wrongPackets < 5)
            std::printf(
                "ee_bunny: %s: packet %u of %u vertices has %u wrong words\n", name, (unsigned)i,
                (unsigned)packet.vertices, (unsigned)wrong);
        wrongPackets += wrong != 0;
        wrongWords += wrong;
        vertices += packet.vertices;
    }
    checkEq(wrongPackets, 0, "packets VU1 and the model disagree about");
    checkEq(wrongWords, 0, "words VU1 and the model disagree about");
    check((read32(vif1::STAT) & STAT_ER1) == 0, "VIF1 met no VIFcode it did not know");
    std::printf(
        "ee_bunny: %s: %u packets, %u vertices by themselves; worst difference from the model: colour %d, x or y %d, "
        "z %d\n",
        name, (unsigned)packetCount, (unsigned)vertices, worst.colour, worst.xy, worst.z);
}

} // namespace

int main()
{
    const VideoStandard standard = VideoStandard::pal;
    Foundry foundry(standard);
    Presenter presenter(foundry, extentFor(standard));

    const VuMesh mesh(stanford_bunny_vum);
    PS2_ASSERT(bunny_vu1::draws(mesh));
    foundry.uploadVu1Program(bunny_vu1_CodeStart, bunny_vu1_CodeEnd, bunny_vu1::PROGRAM_START);
    foundry.writeBackDataCache();

    const auto packets = std::make_unique<MeshPacket[]>(mesh.packetCount());
    const uint32_t packetCount = walk(mesh, packets.get(), mesh.packetCount());
    std::printf(
        "ee_bunny: %u packets, %u strip vertices in the chain\n", (unsigned)packetCount, (unsigned)mesh.vertexCount());
    if (packetCount < 2 || g_failures != 0)
    {
        std::printf("ee_bunny: %d checks, %d failures\n", g_checks, g_failures);
        SleepThread();
        return 1;
    }

    // The camera on the lit side, and on the far side with the light behind the mesh, where the
    // highlight has to be held back.
    const bunny_vu1::Constants lit = constantsFor(mesh, presenter.extent(), 0.6f, 0.3f);
    const bunny_vu1::Constants unlit = constantsFor(mesh, presenter.extent(), 3.9f, 0.1f);

    testFrames(foundry, presenter, mesh, packets.get(), packetCount, lit);
    testPackets(mesh, packets.get(), packetCount, lit, "from the lit side");

    // The comparison has to be able to fail: the last packet is still in its buffer as the first
    // set of constants left it, which is not what the model makes of it with the second.
    Worst unused;
    const uint32_t buffer = bunny_vu1::BUFFERS + bunny_vu1::bufferQwords(mesh);
    check(
        compareBuffer(buffer, packets[packetCount - 1], unlit, unused) != 0,
        "the comparison tells one set of constants from the other");

    testPackets(mesh, packets.get(), packetCount, unlit, "from the far side");

    std::printf("ee_bunny: %d checks, %d failures\n", g_checks, g_failures);
    SleepThread();
    return g_failures ? 1 : 0;
}
