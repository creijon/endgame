// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#pragma once

#include "app/config.h"
#include "graphics/conductor.h"
#include "graphics/foundry.h"
#include "graphics/presenter.h"
#include "graphics/renderer.h"

#include <cstdint>
#include <memory>

namespace eg::app {

// Owns the Foundry, the Presenter and the Conductor, and drives the frame loop: update(), then
// a frame. Subclasses implement createRenderer() and update(). The Config says which video
// standard it runs in and what buffers the display takes from GS memory (config.h); a renderer
// takes its textures' pages from the same place, the Foundry's MemoryManager.
class App
{
public:
    App(const char *name,
        const Config &config,
        uint32_t packetQwords = 4096);
    virtual ~App() = default;

    App(const App &) = delete;
    App &operator=(const App &) = delete;

    // Runs until maxFrames frames have been rendered, or forever if maxFrames is 0.
    int run(uint64_t maxFrames = 0);

protected:
    virtual std::unique_ptr<graphics::Renderer> createRenderer(
        graphics::Foundry &foundry,
        const graphics::Presenter &presenter) = 0;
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
    graphics::Foundry m_foundry;
    graphics::Presenter m_presenter;
    std::unique_ptr<graphics::Conductor> m_conductor;

private:
    uint32_t m_packetQwords;
    uint64_t m_frame = 0;
    double m_time = 0.0;
};

template <class T>
int runApp(
    const Config &config,
    uint64_t maxFrames = 0)
{
    T app(config);
    return app.run(maxFrames);
}

} // namespace eg::app
