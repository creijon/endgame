// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#pragma once

#include "ps2/conductor.h"
#include "ps2/foundry.h"
#include "ps2/presenter.h"
#include "ps2/renderer.h"

#include <cstdint>
#include <memory>

namespace endgame {

// Owns the Foundry, the Presenter and the Conductor, and drives the frame loop: update(), then
// a frame. Subclasses implement createRenderer() and update().
class App
{
public:
    App(
        const char *name,
        VideoStandard standard,
        uint32_t framesInFlight = 2,
        uint32_t packetQwords = 4096);
    virtual ~App() = default;

    App(const App &) = delete;
    App &operator=(const App &) = delete;

    // Runs until maxFrames frames have been rendered, or forever if maxFrames is 0.
    int run(uint64_t maxFrames = 0);

protected:
    virtual std::unique_ptr<Renderer> createRenderer(
        Foundry &foundry,
        const Presenter &presenter) = 0;
    virtual void update() {}

    template <class T>
    T &renderer()
    {
        return static_cast<T &>(m_conductor->renderer());
    }

    // Seconds since the first frame, advanced by one field period per frame.
    double time() const { return m_time; }
    uint64_t frame() const { return m_frame; }

    const char *m_name;
    Foundry m_foundry;
    Presenter m_presenter;
    std::unique_ptr<Conductor> m_conductor;

private:
    uint32_t m_framesInFlight;
    uint32_t m_packetQwords;
    uint64_t m_frame = 0;
    double m_time = 0.0;
};

template <class T>
int runApp(
    VideoStandard standard,
    uint64_t maxFrames = 0)
{
    T app(standard);
    return app.run(maxFrames);
}

// The frame buffer size each standard displays.
inline Extent extentFor(VideoStandard standard)
{
    return standard == VideoStandard::pal ? Extent{640, 512} : Extent{640, 448};
}

} // namespace endgame
