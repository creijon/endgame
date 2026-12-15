// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "eg/graphics/presenter.h"

#include "eg/core/debug.h"

#include <cstdio>

namespace eg::graphics {

namespace {

constexpr uint32_t PAGE_BYTES = 8192; // one GS page is 2048 words
constexpr uint32_t POLL_LIMIT = 200u * 1000u * 1000u;

// Read-circuit placement. The NTSC numbers are the GS manual's own example (docs/notes/gs.md
// section 10); the PAL vertical offset is the value homebrew libraries use, not from the manual.
struct DisplayPlacement
{
    uint32_t dx, dy;
};

DisplayPlacement placement(VideoStandard standard)
{
    return standard == VideoStandard::pal ? DisplayPlacement{656, 72} : DisplayPlacement{636, 50};
}

} // namespace

Presenter::Presenter(
    Foundry &foundry,
    Extent extent)
    : m_foundry(foundry)
    , m_extent(extent)
{
    EG_ASSERT(extent.width % 64 == 0 && extent.width > 0 && extent.height > 0);
    m_frameWidth64 = extent.width / 64;
    const uint32_t bytes = extent.width * extent.height * 4; // PSMCT32 frame, PSMZ32 depth
    m_pagesPerBuffer = (bytes + PAGE_BYTES - 1) / PAGE_BYTES;
    m_fbp[0] = 0;
    m_fbp[1] = m_pagesPerBuffer;
    m_zbp = 2 * m_pagesPerBuffer;
    EG_ASSERT(3 * m_pagesPerBuffer <= 512); // 4 MB of GS memory is 512 pages

    for (uint32_t image = 0; image < 2; ++image)
    {
        m_environment[image] = new PacketBuffer(16);
        buildEnvironment(image);
    }

    m_finish = new PacketBuffer(2);
    Packet &finish = m_finish->packet();
    finish.gifTag(gif::adTag(1));
    finish.ad(gs::FINISH, gs::finish());

    setupDisplay();

    std::printf(
        "presenter: %ux%u, frame buffers at pages %u and %u, Z at %u (%u pages each)\n", (unsigned)extent.width,
        (unsigned)extent.height, (unsigned)m_fbp[0], (unsigned)m_fbp[1], (unsigned)m_zbp, (unsigned)m_pagesPerBuffer);
}

void Presenter::buildEnvironment(uint32_t image)
{
    Packet &p = m_environment[image]->packet();
    p.reset();
    p.gifTag(gif::adTag(9));
    p.ad(gs::FRAME_1, gs::frame(m_fbp[image], m_frameWidth64, gs::PSMCT32));
    p.ad(gs::ZBUF_1, gs::zbuf(m_zbp, gs::PSMZ32, false));
    p.ad(gs::XYOFFSET_1, gs::xyoffset(originX() << 4, originY() << 4));
    p.ad(gs::SCISSOR_1, gs::scissor(0, m_extent.width - 1, 0, m_extent.height - 1));
    p.ad(gs::PRMODECONT, gs::prmodecont(true));
    p.ad(gs::COLCLAMP, gs::colclamp(true));
    p.ad(gs::DTHE, gs::dthe(false));
    p.ad(gs::FBA_1, gs::fba(false));
    p.ad(gs::TEST_1, gs::depthTest(gs::ZTest::gequal));
}

void Presenter::setupDisplay()
{
    using namespace gs::priv;
    const DisplayPlacement place = placement(m_foundry.standard());
    write(SMODE2, smode2(true, false));
    write(DISPFB2, dispfb(m_fbp[0], m_frameWidth64, gs::PSMCT32));
    // The active line is 2560 VCK wide in both NTSC and PAL; MAGH+1 is how many VCK each pixel
    // takes, so a 640-pixel buffer uses MAGH=3 (GS p.86 table of set values) and DW=2559.
    const uint32_t magh = 2560 / m_extent.width - 1;
    write(DISPLAY2, display(place.dx, place.dy, magh, 0, m_extent.width * (magh + 1) - 1, m_extent.height - 1));
    write(BGCOLOR, bgcolor(0, 0, 0));
    write(PMODE, pmode(false, true, true, true, false, 0xFF)); // read circuit 2 only, 0xFF66
}

uint32_t Presenter::acquireImage()
{
    const uint32_t image = m_nextImage;
    m_nextImage ^= 1;
    return image;
}

void Presenter::clearFinish() { gs::priv::write(gs::priv::CSR, gs::priv::csrFinish); }

void Presenter::markPending(uint32_t image)
{
    EG_ASSERT(m_pendingImage < 0);
    m_pendingImage = (int)image;
}

void Presenter::presentPending()
{
    if (m_pendingImage < 0)
        return;
    waitFinish();
    waitVsync();
    gs::priv::write(gs::priv::DISPFB2, gs::priv::dispfb(m_fbp[m_pendingImage], m_frameWidth64, gs::PSMCT32));
    m_pendingImage = -1;
    ++m_presented;
}

void Presenter::waitFinish()
{
    if (gs::priv::read(gs::priv::CSR) & gs::priv::csrFinish)
        return; // the GS was done before the EE got here
    ++m_finishWaits;
    for (uint32_t i = 0; i < POLL_LIMIT; ++i)
    {
        if (gs::priv::read(gs::priv::CSR) & gs::priv::csrFinish)
            return;
    }
    std::printf(
        "presenter: no FINISH after %u polls (CSR %08x)\n", (unsigned)POLL_LIMIT,
        (unsigned)gs::priv::read(gs::priv::CSR));
    EG_ASSERT(!"GS FINISH never arrived");
}

void Presenter::waitVsync()
{
    gs::priv::write(gs::priv::CSR, gs::priv::csrVsint);
    for (uint32_t i = 0; i < POLL_LIMIT; ++i)
    {
        if (gs::priv::read(gs::priv::CSR) & gs::priv::csrVsint)
            return;
    }
    EG_ASSERT(!"vertical blank never arrived");
}

} // namespace eg::graphics
