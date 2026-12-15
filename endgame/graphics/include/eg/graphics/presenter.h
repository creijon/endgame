// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#pragma once

#include "eg/graphics/foundry.h"
#include "eg/graphics/packet_buffer.h"

#include <cstdint>

namespace eg::graphics {

struct Extent
{
    uint32_t width;
    uint32_t height;
};

// The frame buffer size each standard displays.
inline Extent extentFor(VideoStandard standard)
{
    return standard == VideoStandard::pal ? Extent{640, 512} : Extent{640, 448};
}

// The display lifespan, standing in for Spock's Window and Presenter: two frame buffers and a
// Z buffer in GS memory, the read circuit that shows one of them, and the flip.
//
// The frame buffer being drawn into is the swapchain image: its lifespan ends when the GS has
// raised FINISH for the frame and the next vertical blank has pointed DISPFB at it.
class Presenter
{
public:
    Presenter(
        Foundry &foundry,
        Extent extent);

    Presenter(const Presenter &) = delete;
    Presenter &operator=(const Presenter &) = delete;

    Extent extent() const { return m_extent; }
    uint32_t imageCount() const { return 2; }

    // Primitive-space origin of the window, in pixels: XYOFFSET removes it, so a vertex at
    // (originX, originY) lands on the top-left pixel.
    uint32_t originX() const { return 2048 - m_extent.width / 2; }
    uint32_t originY() const { return 2048 - m_extent.height / 2; }

    // The image the next frame draws into. Images alternate; the caller must not draw into it
    // before presentPending() has flipped the previous frame off it.
    uint32_t acquireImage();

    // GS packet that points the drawing context at an image: FRAME, ZBUF, XYOFFSET, SCISSOR,
    // PRMODECONT, COLCLAMP, DTHE, FBA and the default depth test.
    const Packet &environment(uint32_t image) const { return m_environment[image]->packet(); }

    // GS packet that writes FINISH.
    const Packet &finishPacket() const { return m_finish->packet(); }

    // Re-arms CSR.FINISH. Call before kicking a frame that ends with the finish packet.
    void clearFinish();

    // Records that a frame has been kicked into image and will raise FINISH.
    void markPending(uint32_t image);

    // Waits for the pending frame's FINISH, then for vertical blank, then shows its image.
    // Does nothing if no frame is pending.
    void presentPending();

    uint64_t presentedFrames() const { return m_presented; }

    // Frames whose FINISH had not arrived when the EE came to present them: the EE waited for
    // the GS. Zero means the GS always finished first and the frame rate is bound elsewhere.
    uint64_t finishWaits() const { return m_finishWaits; }

private:
    void buildEnvironment(uint32_t image);
    void setupDisplay();
    void waitFinish();
    void waitVsync();

    Foundry &m_foundry;
    Extent m_extent;
    uint32_t m_frameWidth64; // FBW: width in 64-pixel units
    uint32_t m_pagesPerBuffer;
    uint32_t m_fbp[2];
    uint32_t m_zbp;
    PacketBuffer *m_environment[2]{};
    PacketBuffer *m_finish = nullptr;
    uint32_t m_nextImage = 0;
    int m_pendingImage = -1;
    uint64_t m_presented = 0;
    uint64_t m_finishWaits = 0;
};

} // namespace eg::graphics
