// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// What the EE-side checks of a microprogram that draws .ems meshes share (ee_bunny.cpp,
// ee_clipping.cpp, ee_chessboard.cpp): counting checks, finding the samples' embedded files,
// reading VIF1's registers and VU1's memory once everything has stopped, and walking a mesh's
// chain as the DMAC and VIF1 do to find its packets.

#pragma once

#include "core/debug.h"
#include "graphics/dma.h"
#include "graphics/hw.h"
#include "graphics/mesh.h"
#include "io/files.h"

#include <cstdint>
#include <cstdio>
#include <memory>
#include <span>

namespace ee_mesh {

using namespace eg;
using namespace eg::graphics;

inline const char *g_name = "ee"; // the test's name, for its messages: main() sets it
inline int g_checks = 0;
inline int g_failures = 0;

// A file that a sample's assets .S linked in (io/embed.inc), which has to be there.
inline const uint8_t *embeddedFile(const char *name)
{
    const std::span<const uint8_t> bytes = io::EmbeddedFiles().read(name);
    EG_ASSERT(!bytes.empty());
    return bytes.data();
}

inline void check(
    bool ok,
    const char *what)
{
    ++g_checks;
    if (!ok)
    {
        ++g_failures;
        if (g_failures <= 40)
            std::printf("%s: FAIL %s\n", g_name, what);
    }
}

inline void checkEq(
    uint32_t got,
    uint32_t want,
    const char *what)
{
    ++g_checks;
    if (got != want)
    {
        ++g_failures;
        if (g_failures <= 40)
            std::printf("%s: FAIL %s: got %08x, want %08x\n", g_name, what, (unsigned)got, (unsigned)want);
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

inline uint32_t vuWord(
    uint32_t qword,
    uint32_t word)
{
    return *reinterpret_cast<const volatile uint32_t *>(VU1_MEM + qword * 16 + word * 4);
}

inline uint32_t vpuStat()
{
    uint32_t v;
    __asm__ __volatile__("cfc2 %0, $vi29" : "=r"(v));
    return v;
}

// The EE may read VIF1's registers only while VIF1 is stopped, and VU1's memory only while VU1,
// VIF1 and the GIF all are (EE p.84-85, p.124). The DMAC is done when it has handed VIF1 the last
// qword; the other three are done some time later.
inline void waitForIdle()
{
    dma::wait(dma::Channel::vif1);
    for (uint32_t i = 0; i < 200u * 1000u * 1000u; ++i)
    {
        if ((read32(vif1::STAT) & (STAT_VPS | STAT_VEW | STAT_VGW | STAT_FQC)) == 0 &&
            (vpuStat() & VPU_STAT_VBS1) == 0 && (read32(gifregs::STAT) & GIF_STAT_BUSY) == 0)
            return;
    }
    std::printf(
        "%s: VIF1, VU1 or the GIF never stopped (VIF1_STAT %08x, VPU-STAT %08x, GIF_STAT %08x)\n", g_name,
        (unsigned)read32(vif1::STAT), (unsigned)vpuStat(), (unsigned)read32(gifregs::STAT));
    EG_ASSERT(!"VIF1, VU1 or the GIF never stopped");
}

// An UNPACK of a packet as the chain has it: the STCYCL in force, the UNPACK, and its data.
struct MeshUnpack
{
    uint32_t stcycl;
    uint32_t unpack;
    const uint32_t *data;
    uint32_t dataQwords; // what follows the UNPACK in the chain
};

// A packet of the mesh: what the chain puts in ITOP for it, the UNPACKs that write it, and the
// image they leave in VU memory.
struct MeshPacket
{
    static constexpr uint32_t MAX_UNPACKS = 8;

    uint32_t vertices;
    const uint32_t *data; // the image, qwords * 4 words: the file's data when one V4-32 writes it
    uint32_t qwords;
    MeshUnpack unpacks[MAX_UNPACKS];
    uint32_t unpackCount;
    std::unique_ptr<uint32_t[]> image; // the image, where it is not the file's own data
};

// The packet's UNPACKs as the chain sends them, for the first so many of its vertices: ITOP, then
// each UNPACK behind a ref tag to its data in the file, with its STCYCL.
inline void refPacket(
    Packet &p,
    const MeshPacket &packet,
    uint32_t vertices)
{
    p.qword(dma::tag(1, dma::Id::cnt), dword(vif::nop(), vif::nop()));
    p.qword(dword(vif::itop(vertices), vif::nop()), dword(vif::nop(), vif::nop()));
    for (uint32_t i = 0; i < packet.unpackCount; ++i)
    {
        const MeshUnpack &u = packet.unpacks[i];
        p.qword(dma::tag(u.dataQwords, dma::Id::ref, mem::physical(u.data)), dword(u.stcycl, u.unpack));
    }
}

// What VIF1 writes for the packet's UNPACKs: V4-32, or V4-8 unsigned, with WL of every CL qwords
// written (EE p.104).
inline void buildImage(
    MeshPacket &packet,
    const Mesh &mesh)
{
    packet.qwords = (packet.vertices + 3) / 4 * mesh.groupQwords();
    const MeshUnpack &only = packet.unpacks[0];
    if (packet.unpackCount == 1 && only.stcycl == vif::stcycl(1, 1) && (only.unpack & 0x3FF) == 0 &&
        only.unpack >> 24 == vif::unpackV4_32(0, 0, true) >> 24 && only.dataQwords == packet.qwords)
    {
        packet.data = only.data;
        return;
    }
    packet.image = std::make_unique<uint32_t[]>(packet.qwords * 4);
    uint32_t *image = packet.image.get();
    for (uint32_t i = 0; i < packet.unpackCount; ++i)
    {
        const MeshUnpack &u = packet.unpacks[i];
        const uint32_t cl = u.stcycl & 0xFF;
        const uint32_t wl = (u.stcycl >> 8) & 0xFF;
        const bool v4_8 = ((u.unpack >> 24) & 0x7F) == 0x6E;
        uint32_t count = (u.unpack >> 16) & 0xFF;
        if (count == 0)
            count = 256;
        const uint32_t address = u.unpack & 0x3FF;
        for (uint32_t n = 0; n < count; ++n)
        {
            const uint32_t at = address + n / wl * cl + n % wl;
            EG_ASSERT(at < packet.qwords);
            for (uint32_t f = 0; f < 4; ++f)
                image[at * 4 + f] = v4_8 ? (u.data[n] >> (8 * f)) & 0xFF : u.data[n * 4 + f];
        }
    }
    packet.data = image;
}

// Follows the mesh's chain as the DMAC and VIF1 do, from mesh.h's description of it, and lists the
// packets. Returns how many there are.
inline uint32_t walk(
    const Mesh &mesh,
    MeshPacket *packets,
    uint32_t capacity)
{
    const Qword *tag = mesh.chain();
    uint32_t count = 0;
    uint32_t stcycl = 0;
    uint32_t runs = 0;
    uint32_t chainQwords = 0;
    bool open = false; // packets[count] has had its ITOP, and its MSCNT is still to come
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
            const bool relative = (code & 0x8000) != 0;
            if (command == vif::NOP)
                continue;
            if (command == vif::STCYCL)
                stcycl = code;
            else if (command == vif::ITOP)
            {
                EG_ASSERT(!open && count < capacity);
                packets[count].vertices = code & 0x3FF;
                packets[count].unpackCount = 0;
                open = true;
            }
            else if (command == vif::MSCNT)
            {
                ++runs;
                if (open)
                {
                    buildImage(packets[count++], mesh);
                    open = false;
                }
            }
            else if (open && relative && (command == 0x6C || (command == 0x6E && (code & 0x4000) != 0)))
            {
                // UNPACK V4-32, or V4-8 unsigned, to TOPS + ADDR; its data starts on a qword
                uint32_t num = (code >> 16) & 0xFF;
                if (num == 0)
                    num = 256;
                const uint32_t words = command == 0x6C ? num * 4 : num;
                MeshPacket &packet = packets[count];
                EG_ASSERT(packet.unpackCount < MeshPacket::MAX_UNPACKS && words % 4 == 0 && word + words <= end);
                EG_ASSERT((reinterpret_cast<uintptr_t>(word) & 15) == 0);
                packet.unpacks[packet.unpackCount++] = MeshUnpack{stcycl, code, word, words / 4};
                word += words;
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
    check(codesKnown, "the chain holds only STCYCL, ITOP, MSCNT, NOP and UNPACK V4-32 or V4-8 to TOPS");
    check(!open, "every packet's ITOP has an MSCNT after it");
    check(stcycl == 0 || stcycl == vif::stcycl(1, 1), "the chain leaves CL 1, WL 1");
    checkEq(chainQwords, mesh.chainQwords(), "the chain is as long as the header says");
    checkEq(count, mesh.packetCount(), "packets in the chain");
    checkEq(runs, mesh.packetCount(), "MSCNTs in the chain, one a packet");
    uint32_t total = 0;
    for (uint32_t i = 0; i < count; ++i)
        total += packets[i].vertices;
    checkEq(total, mesh.vertexCount(), "vertices in the chain");
    return count;
}

} // namespace ee_mesh
