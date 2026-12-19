// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#pragma once

#include "app/config.h"
#include "graphics/camera.h"
#include "graphics/conductor.h"
#include "graphics/foundry.h"
#include "graphics/material.h"
#include "graphics/mesh.h"
#include "graphics/presenter.h"
#include "graphics/renderer.h"
#include "graphics/shader.h"
#include "io/files.h"
#include "scene/node.h"
#include "scene/scene.h"

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace eg::app {

// Owns the Foundry, the Presenter, the scene with what draws it, the camera and the Conductor,
// and drives the frame loop: update(), the cull, then a frame. Subclasses implement
// createRenderer() and update(), set the shaders and load the scene. The Config says which video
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
    // How many drawables the last cull found in the camera's view.
    uint32_t visible() const { return m_visible; }
    // How many of those it flagged for clipping.
    uint32_t clipped() const { return m_clipped; }

    // Loads the scene from m_files: each mesh it names from "<name>.ems" into m_meshes, and each
    // of its materials into m_materials, made by the shader it names. After the shaders are set
    // and before run(). False, with the reason printed, if a file is missing or wrong.
    bool loadScene(std::string_view file);

    const char *m_name;
    graphics::Foundry m_foundry;
    graphics::Presenter m_presenter;

    // Where loadScene() reads from. What it reads lasts as long as this.
    std::unique_ptr<io::Files> m_files;

    // The scene and its tables ([t005]), which outlive the renderer:
    // - m_shaders is by slot (graphics::SHADER_DTS and so on): a scene's materials name them;
    // - a drawable's content indexes m_materials and m_meshes, as a dispatch list's does;
    // - a scene file has its materials in shader order;
    // - the shaders, materials and camera are to become part of the scene.
    scene::Scene m_scene;
    std::vector<graphics::Mesh> m_meshes;
    std::array<std::unique_ptr<graphics::Shader>, graphics::SHADER_SLOTS> m_shaders;
    std::vector<graphics::Material> m_materials;

    // What update() moves. The renderer sees only the View made of it.
    graphics::Camera m_camera;
    graphics::Lighting m_lighting;

    std::unique_ptr<graphics::Conductor> m_conductor;

private:
    void checkScene() const;
    // Fills the renderer's dispatch lists with the visible drawables, then sets its view.
    void cull();

    uint32_t m_packetQwords;
    uint32_t m_visible = 0;
    uint32_t m_clipped = 0;
    std::vector<std::string> m_meshNames; // m_meshes' names, for loadScene()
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
