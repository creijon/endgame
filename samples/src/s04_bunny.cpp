// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// s04_bunny: the Stanford bunny, lit by one directional light, with the camera in orbit round it.
//
// The mesh is tools/godot/assets/models/stanford-bunny.obj, which the Godot project exports into a
// .ems file (endgame/graphics/include/graphics/mesh.h): triangle strips cut into packets of up to 128 vertices,
// laid out as VU1 wants them, inside a DMA chain that unpacks each packet and runs the microprogram
// on it. It is the one node of the scene tools/godot/assets/scenes/bunny.tscn, exported as
// bunny.esc. s04_assets.S embeds both in the ELF as files, the App loads them, and nothing in the
// mesh is touched at run time. A frame uploads the microprogram, sends the material's colours and
// the other constants (s04_shaders.h) and calls the mesh's chain. The VIF then sends VU1 the 657 packets,
// 69,451 triangles, and VU1 transforms and lights each and kicks it to the GS over PATH1 while the
// VIF unpacks the next into the other buffer.
//
// The lighting is Phong's, worked out for every vertex by s04_bunny_vu1.vcl and interpolated across
// the triangles by the GS: ambient, diffuse and a highlight from one directional light. The light
// stands still in the world while the camera goes round, so the highlight moves over the surface
// and the diffuse shading does not. s04_bunny_vu1.h holds what this file and the microprogram
// share.
//
// The camera is an OrbitCameraController. Until a button or a stick is touched it circles by
// itself, which is what an emulator run without anyone at the pad shows. On a DualShock:
//     either stick, or the direction buttons    round the bunny, and over it
//     R1, L1                                    nearer, further
//     START                                     hand the camera back

#include "app/app.h"
#include "config.h"
#include "core/math.h"
#include "dynamics/camera_controller.h"
#include "geo/geo.h"
#include "graphics/material.h"
#include "graphics/mesh.h"
#include "input/controller.h"
#include "io/files.h"
#include "s04_bunny_vu1.h"
#include "s04_shaders.h"
#include "scene/scene.h"

#include <cmath>
#include <cstdio>
#include <memory>
#include <utility>

#ifndef BUNNY_MAX_FRAMES
#define BUNNY_MAX_FRAMES 0 // 0 runs forever
#endif

using namespace eg;
using namespace eg::graphics;
using namespace eg::input;
using namespace eg::dynamics;
using namespace eg::app;

namespace {

constexpr float FOV_Y = 45.0f * 3.14159265f / 180.0f;
constexpr float ASPECT = 4.0f / 3.0f;

// The orbit, in units of the radius of the mesh's bounding sphere so that the whole mesh stays in
// view whatever its size: the microprogram does not clip. At 2.8 radii the sphere is 21 degrees
// from the centre of the view to its edge, inside the 22.5 that the field of view gives.
constexpr float ORBIT_DISTANCE = 2.8f;
constexpr float NEAR_DISTANCE = ORBIT_DISTANCE - 1.5f;
constexpr float FAR_DISTANCE = ORBIT_DISTANCE + 1.5f;
// How near and how far the pad may take the camera: the bunny's sphere stays between the planes.
constexpr float ORBIT_NEAREST = NEAR_DISTANCE + 1.0f;
constexpr float ORBIT_FURTHEST = FAR_DISTANCE - 1.0f;
constexpr float ORBIT_RATE = 0.5f;       // radians a second round the vertical axis
constexpr float ORBIT_ELEVATION = 0.30f; // radians above the horizon, on average
constexpr float ORBIT_NOD = 0.25f;       // and this much up and down from that
constexpr float ORBIT_NOD_RATE = 0.23f;  // radians a second

// The light: from above and to one side, fixed in the world.
constexpr Vec3 TO_LIGHT{0.35f, -0.50f, 0.80f}; // normalised where it is used

// The material under that light, in GS colour units: the three sum to 255 at most.
constexpr bunny::BunnyShader::Colours BUNNY{{48.0f, 38.0f, 32.0f}, {143.0f, 113.0f, 90.0f}, {64.0f, 64.0f, 64.0f}};

// Draws the app's dispatch list: the bunny is the one node of the scene.
class BunnyRenderer : public Renderer
{
public:
    BunnyRenderer(
        Foundry &foundry,
        const Presenter &presenter)
        : Renderer(
              foundry,
              presenter,
              Path::vif1,
              ClearColor{
                  24,
                  24,
                  48})
    {
    }

protected:
    void render(FrameState &frame) override { drawLists(frame); }
};

class BunnyApp : public App
{
public:
    explicit BunnyApp(const Config &config)
        : App("s04_bunny",
              config)
    {
        m_files = std::make_unique<io::EmbeddedFiles>();
        if (!loadScene("bunny.esc"))
            EG_ASSERT(!"the scene did not load");
        EG_ASSERT(m_meshes.size() == 1);
        const Mesh &mesh = m_meshes.front();
        // The bunny's sphere in the world, which the orbit goes round.
        for (const scene::Node &node : m_scene.staticNodes())
            if (node.type == scene::Node::Type::drawable)
                m_bound = node.bound;
        EG_ASSERT(m_bound.radius > 0.0f);

        auto shader = std::make_unique<bunny::BunnyShader>();
        m_materials.push_back(shader->makeMaterial(BUNNY));
        m_shaders.push_back(std::move(shader));

        m_camera.fovY = FOV_Y;
        m_camera.aspect = ASPECT;
        m_camera.nearPlane = NEAR_DISTANCE * m_bound.radius;
        m_camera.farPlane = FAR_DISTANCE * m_bound.radius;
        m_lighting.toLight = normalize(TO_LIGHT);

        std::printf(
            "bunny: %u triangles as %u strip vertices in %u packets of up to %u; a chain of %u qwords\n",
            (unsigned)mesh.triangleCount(), (unsigned)mesh.vertexCount(), (unsigned)mesh.packetCount(),
            (unsigned)mesh.packetVertices(), (unsigned)mesh.chainQwords());
        std::printf(
            "bunny: VU1 buffers of %u qwords at %u and %u\n", (unsigned)bunny_vu1::bufferQwords(mesh),
            (unsigned)bunny_vu1::BUFFERS, (unsigned)(bunny_vu1::BUFFERS + bunny_vu1::bufferQwords(mesh)));
    }

protected:
    std::unique_ptr<Renderer> createRenderer(
        Foundry &foundry,
        const Presenter &presenter) override
    {
        return std::make_unique<BunnyRenderer>(foundry, presenter);
    }

    void update() override
    {
        m_orbit.target = m_bound.center;
        m_orbit.nearest = ORBIT_NEAREST * m_bound.radius;
        m_orbit.furthest = ORBIT_FURTHEST * m_bound.radius;

        m_controller.poll();
        if (m_controller.pressed(Controller::start))
            m_circling = true;
        else if (m_controller.active())
            m_circling = false;

        if (m_circling)
        {
            const float t = (float)time();
            m_orbit.distance = ORBIT_DISTANCE * m_bound.radius;
            m_orbit.azimuth = ORBIT_RATE * t;
            m_orbit.elevation = ORBIT_ELEVATION + ORBIT_NOD * std::sin(ORBIT_NOD_RATE * t);
        }
        else
            m_orbit.update(m_controller, 1.0f / (float)m_foundry.refreshRate());
        m_camera.transform = m_orbit.transform();
    }

private:
    Controller m_controller;
    OrbitCameraController m_orbit;
    bool m_circling = true;
    geo::Sphere m_bound;
};

} // namespace

int main()
{
    // The video standard and the GS's memory layout are samples/config/app.json's (config.h).
    return runApp<BunnyApp>(sampleConfig(), BUNNY_MAX_FRAMES);
}
