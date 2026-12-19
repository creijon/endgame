// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "app/app.h"

#include "core/debug.h"
#include "geo/geo.h"
#include "graphics/dispatch_list.h"

#include <bit>
#include <cstdio>
#include <span>
#include <utility>

namespace eg::app {

namespace {

// A drawable's content is a dispatch list's as it stands: the cull copies it.
static_assert(
    graphics::DispatchList::content(
        1,
        2) == (1u << scene::drawable::MESH_BITS | 2u));

// A scene's tables as it loads.
// - A mesh: in the table, or else "<name>.ems" among the files, added to it.
// - A material: made by the shader in the slot it names, and added to the table.
class TableLoader final : public scene::Resolver
{
public:
    TableLoader(
        io::Files &files,
        std::vector<graphics::Mesh> &meshes,
        std::vector<std::string> &names,
        std::span<const std::unique_ptr<graphics::Shader>> shaders,
        std::vector<graphics::Material> &materials)
        : m_files(files)
        , m_meshes(meshes)
        , m_names(names)
        , m_shaders(shaders)
        , m_materials(materials)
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

    bool addMaterial(
        const Material &material,
        uint32_t &id) override
    {
        uint32_t slot = 0;
        if (!graphics::shaderSlot(material.shader, slot) || !m_shaders[slot])
            return false;
        graphics::MaterialDesc desc;
        desc.diffuse = {material.diffuse[0], material.diffuse[1], material.diffuse[2]};
        desc.specularPower = material.specularPower;
        desc.fresnelFalloff = material.fresnelFalloff;
        desc.texture = material.texture;
        for (int i = 0; i < 8; ++i)
            for (int j = 0; j < 4; ++j)
                desc.custom[i][j] = material.custom[i][j];
        id = (uint32_t)m_materials.size();
        m_materials.push_back(m_shaders[slot]->makeMaterial(desc));
        return true;
    }

private:
    io::Files &m_files;
    std::vector<graphics::Mesh> &m_meshes;
    std::vector<std::string> &m_names;
    std::span<const std::unique_ptr<graphics::Shader>> m_shaders;
    std::vector<graphics::Material> &m_materials;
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
    TableLoader loader(*m_files, m_meshes, m_meshNames, m_shaders, m_materials);
    if (!m_scene.load(std::string_view(reinterpret_cast<const char *>(text.data()), text.size()), loader))
    {
        std::printf("%s: %.*s: %s\n", m_name, (int)file.size(), file.data(), m_scene.error());
        return false;
    }
    return true;
}

// Every drawable's material and mesh are in the tables, and its material's shader can draw it:
// - the static tree's and the prefabs', in their own materials;
// - the dynamic tree's, in the materials its instances give their prefabs.
void App::checkScene() const
{
    const auto check = [this](uint32_t content) {
        const uint32_t material = graphics::DispatchList::material(content);
        const uint32_t mesh = graphics::DispatchList::mesh(content);
        EG_ASSERT(material < m_materials.size() && mesh < m_meshes.size());
        EG_ASSERT(m_materials[material].shader().draws(m_meshes[mesh]));
    };
    for (const scene::Node &node : m_scene.staticNodes())
        if (node.type == scene::Node::Type::drawable)
            check(node.content);
    for (const scene::Node &node : m_scene.prefabNodes())
        if (node.type == scene::Node::Type::drawable)
            check(node.content);
    m_scene.walkWithPrefabs(
        m_scene.dynamicRoot(), Transform{}, [&](const scene::Node &node, const Transform &, uint32_t material) {
            if (node.type == scene::Node::Type::drawable)
                check(scene::drawable::contentUnder(node, material));
            return true;
        });
}

void App::cull()
{
    graphics::Renderer &renderer = m_conductor->renderer();
    geo::Frustum frustum(m_camera.transform, m_camera.fovY, m_camera.aspect, m_camera.nearPlane, m_camera.farPlane);
    const graphics::Extent extent = m_presenter.extent();
    frustum.setGuardBand(graphics::guardBandX(extent), graphics::guardBandY(extent));
    m_visible = 0;
    m_clipped = 0;

    // A drawable, by its sphere in the world: into the lists if it is in view.
    const auto add = [&](const scene::Node &node, const Transform &world, const geo::Sphere &bound, uint32_t content) {
        if (!frustum.contains(bound))
            return;
        ++m_visible;
        // Across the near plane or the guard band: the shader's clipped program ([t109]).
        const uint32_t flags = frustum.needsClipping(bound) ? (uint32_t)graphics::DispatchList::clipped : 0u;
        m_clipped += flags != 0;
        // Into the list of each bit of its dispatch mask, where there is one.
        for (uint32_t mask = node.dispatchMask; mask != 0; mask &= mask - 1)
        {
            graphics::DispatchList *list = renderer.dispatchList((size_t)std::countr_zero(mask));
            if (list)
                list->add(world, content, flags);
        }
    };

    // The static tree: one pass. Its transforms and spheres are the world's already, and its
    // instances were flattened when it loaded.
    for (const scene::Node &node : m_scene.staticNodes())
        if (node.type == scene::Node::Type::drawable &&
            (node.flags & (scene::Node::hidden | scene::Node::deleted)) == 0)
            add(node, node.transform, node.bound, node.content);

    // The dynamic tree: world transforms on the way down, and on into each instance's prefab.
    // - a hidden instance draws nothing of its prefab;
    // - nor does one whose sphere, which is round its prefab, is out of view.
    m_scene.walkWithPrefabs(
        m_scene.dynamicRoot(), Transform{}, [&](const scene::Node &node, const Transform &world, uint32_t material) {
            if (node.flags & scene::Node::hidden)
                return false;
            if (node.type == scene::Node::Type::drawable)
                add(node, world, world * node.bound, scene::drawable::contentUnder(node, material));
            return node.type != scene::Node::Type::instance || frustum.contains(world * node.bound);
        });
    renderer.setView(graphics::makeView(m_camera, extent, m_presenter.depthMax()), m_lighting);
}

} // namespace eg::app
