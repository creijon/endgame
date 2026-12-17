// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#pragma once

#include "graphics/display.h"
#include "graphics/foundry.h"
#include "graphics/packet_buffer.h"

#include <cstdint>

namespace eg::graphics {

// The display lifespan, standing in for Spock's Window and Presenter: the back, front and Z
// surfaces, which it takes from the Foundry's MemoryManager and hands back when it goes
// (display.h), the read circuit that shows the front buffer, and the copy that puts a finished
// frame into it.
//
// Every frame is drawn into the one back buffer, which is the swapchain image: its lifespan ends
// when the GS has raised FINISH for the frame and the copy to the front buffer has been sent. The
// copy is sent at the vertical blank, at the head of the next frame's chain, so that the screen
// never shows half of it.
class Presenter
{
public:
    Presenter(
        Foundry &foundry,
        const DisplayConfig &config);

    Presenter(const Presenter &) = delete;
    Presenter &operator=(const Presenter &) = delete;

    const Surface &backBuffer() const { return *m_surfaces.back; }
    const Surface &frontBuffer() const { return *m_surfaces.front; }
    const Surface &depthBuffer() const { return *m_surfaces.depth; }
    Extent extent() const { return m_surfaces.back->extent(); }

    // The Z the near plane maps to: what gsViewport() is given.
    float depthMax() const { return depthMaxFor(m_surfaces.depth->psm()); }

    // Primitive-space origin of the window, in pixels: XYOFFSET removes it, so a vertex at
    // (originX, originY) lands on the top-left pixel.
    uint32_t originX() const { return 2048 - extent().width / 2; }
    uint32_t originY() const { return 2048 - extent().height / 2; }

    // GS packet that points drawing context 1 at the back buffer and the Z buffer
    // (writeEnvironment() in surface.h).
    const Packet &environment() const { return m_environment->packet(); }

    // GS packet that copies the back buffer into the front buffer (writeCopy() in surface.h). It
    // draws in context 2 and leaves context 1 alone.
    const Packet &copyPacket() const { return m_copy->packet(); }

    // GS packet that writes FINISH.
    const Packet &finishPacket() const { return m_finish->packet(); }

    // Re-arms CSR.FINISH. Call before kicking a frame that ends with the finish packet.
    void clearFinish();

    // Records that a frame has been kicked and will raise FINISH.
    void markPending();

    // Whether a frame has been kicked whose copy has not been sent yet.
    bool pending() const { return m_pending; }

    // Waits for the pending frame's FINISH and then for the vertical blank, which is when its copy
    // must go: the caller sends copyPacket() next, before anything else is drawn. False, and no
    // wait, if no frame is pending. Either way the GS has then finished all it was sent, and the
    // MemoryManager is told so: what was handed back to it is free from here.
    bool presentPending();

    uint64_t presentedFrames() const { return m_presented; }

    // Frames whose FINISH had not arrived when the EE came to present them: the EE waited for
    // the GS. Zero means the GS always finished first and the frame rate is bound elsewhere.
    uint64_t finishWaits() const { return m_finishWaits; }

private:
    void setupDisplay();
    void waitFinish();
    void waitVsync();

    Foundry &m_foundry;
    DisplayConfig m_config;
    DisplaySurfaces m_surfaces;
    PacketBuffer *m_environment = nullptr;
    PacketBuffer *m_copy = nullptr;
    PacketBuffer *m_finish = nullptr;
    bool m_pending = false;
    uint64_t m_presented = 0;
    uint64_t m_finishWaits = 0;
};

} // namespace eg::graphics
