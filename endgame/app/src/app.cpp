// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "app/app.h"

#include "core/debug.h"
#include "geo/geo.h"
#include "graphics/dispatch_list.h"

#include <bit>
#include <cstdio>

namespace eg::app {

namespace {

// Finds a scene's meshes: in the table, or else as "<name>.ems" among the files, added to it.
class MeshLoader final : public scene::Resolver
{
public:
    MeshLoader(
        io::Files &files,
        std::vector<graphics::Mesh> &meshes,
        std::vector<std::string> &names)
        : m_files(files)
        , m_meshes(meshes)
        , m_names(names)
    {
    }

    bool findMesh(
        std::string_view name,
        Mesh &mesh) override
    {
        uint32_t i = 0;
        while (i < m_names.size() && m_names[i] != name)
            ++i;
        if (i == m_names.size())
        {
            const std::string file = std::string(name) + ".ems";
            const std::span<const uint8_t> bytes = m_files.read(file);
            if (bytes.empty())
            {
                std::printf("app: no file %s\n", file.c_str());
                return false;
            }
            m_meshes.emplace_back(bytes.data());
            m_names.emplace_back(name);
        }
        const float *sphere = m_meshes[i].header().sphere;
        mesh.id = i;
        mesh.bound = geo::Sphere{{sphere[0], sphere[1], sphere[2]}, sphere[3]};
        return true;
    }

private:
    io::Files &m_files;
    std::vector<graphics::Mesh> &m_meshes;
    std::vector<std::string> &m_names;
};

} // namespace

App::App(
    const char *name,
    const Config &config,
    uint32_t packetQwords)
    : m_name(name)
    , m_foundry(config.display.standard)
    , m_presenter(
          m_foundry,
          config.display)
    , m_packetQwords(packetQwords)
{
}

int App::run(uint64_t maxFrames)
{
    std::printf("%s: starting\n", m_name);
    // The renderer is created here rather than in the constructor so that the subclass is fully
    // constructed when its createRenderer() runs.
    m_conductor = std::make_unique<graphics::Conductor>(
        m_foundry, m_presenter, createRenderer(m_foundry, m_presenter), m_packetQwords);
    m_foundry.memory().print(m_name);
    checkScene();
    m_conductor->renderer().setTables(m_materials, m_meshes);
    // The frames' chains call the meshes where the loader put them, and the DMAC reads main memory.
    m_foundry.writeBackDataCache();

    const double period = 1.0 / (double)m_foundry.refreshRate();
    while (maxFrames == 0 || m_frame < maxFrames)
    {
        // Updates the dynamic scene and the camera.
        update();
        cull();
        m_conductor->renderFrame();
        ++m_frame;
        m_time = (double)m_frame * period;
        if (m_frame == 1 || m_frame % 300 == 0)
            std::printf(
                "%s: frame %llu, %llu presented, %llu finish waits\n", m_name, (unsigned long long)m_frame,
                (unsigned long long)m_presenter.presentedFrames(), (unsigned long long)m_presenter.finishWaits());
    }

    m_conductor.reset();
    std::printf("%s: done after %llu frames\n", m_name, (unsigned long long)m_frame);
    return 0;
}

bool App::loadScene(std::string_view file)
{
    EG_ASSERT(m_files && !m_conductor);
    const std::span<const uint8_t> text = m_files->read(file);
    if (text.empty())
    {
        std::printf("%s: no file %.*s\n", m_name, (int)file.size(), file.data());
        return false;
    }
    MeshLoader loader(*m_files, m_meshes, m_meshNames);
    if (!m_scene.load(std::string_view(reinterpret_cast<const char *>(text.data()), text.size()), loader))
    {
        std::printf("%s: %.*s: %s\n", m_name, (int)file.size(), file.data(), m_scene.error());
        return false;
    }
    return true;
}

// Every drawable's material and mesh are in the tables, and its material's shader can draw it.
void App::checkScene() const
{
    for (const scene::Node &node : m_scene.staticNodes())
    {
        if (node.type != scene::Node::Type::drawable)
            continue;
        const uint32_t material = materialOf(node);
        const uint32_t mesh = scene::drawable::mesh(node);
        EG_ASSERT(material < m_materials.size() && mesh < m_meshes.size());
        EG_ASSERT(m_materials[material].shader().draws(m_meshes[mesh]));
    }
}

void App::cull()
{
    graphics::Renderer &renderer = m_conductor->renderer();
    geo::Frustum frustum(m_camera.transform, m_camera.fovY, m_camera.aspect, m_camera.nearPlane, m_camera.farPlane);
    const graphics::Extent extent = m_presenter.extent();
    frustum.setGuardBand(graphics::guardBandX(extent), graphics::guardBandY(extent));
    m_visible = 0;
    m_clipped = 0;
    for (const scene::Node &node : m_scene.staticNodes())
    {
        // A static node's sphere is in the world's space already.
        if (node.type != scene::Node::Type::drawable ||
            (node.flags & (scene::Node::hidden | scene::Node::deleted)) != 0 || !frustum.contains(node.bound))
            continue;
        ++m_visible;
        // Across the near plane or the guard band: the shader's clipped program ([t109]).
        const uint32_t flags = frustum.needsClipping(node.bound) ? (uint32_t)graphics::DispatchList::clipped : 0u;
        m_clipped += flags != 0;
        const uint32_t content = graphics::DispatchList::content(materialOf(node), scene::drawable::mesh(node));
        // Into the list of each bit of its dispatch mask, where there is one.
        for (uint32_t mask = node.dispatchMask; mask != 0; mask &= mask - 1)
        {
            graphics::DispatchList *list = renderer.dispatchList((size_t)std::countr_zero(mask));
            if (list)
                list->add(node.transform, content, flags);
        }
    }
    renderer.setView(graphics::makeView(m_camera, extent, m_presenter.depthMax()), m_lighting);
}

} // namespace eg::app
