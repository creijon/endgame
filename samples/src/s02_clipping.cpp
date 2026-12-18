// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// s02_clipping: a camera flown over a large checkerboard with the controller.
//
// The board is 64 by 64 separate squares, yellow and green, each a quad of its own: the mesh
// tools/checkerboard.py writes and the Godot project exports as a .ems file with vertex colours
// (endgame/graphics/include/graphics/mesh.h). It is the one node of the scene
// tools/godot/assets/scenes/clipping.tscn, exported as clipping.esc. s02_assets.S embeds both as
// files, the App loads them, and the board is drawn as s04 draws the bunny, with one call to the
// mesh's own chain (s02_shaders.h). What is new is that the camera can be anywhere, so the board
// reaches off the screen and behind the eye, and the GS can draw neither: it has no clipping, only
// a scissor, and takes its coordinates in a range of 4096 pixels. The microprogram,
// s02_clipping_vu1.vcl, therefore judges every vertex against a clip volume, leaves out the
// triangles the GS must not be given and cuts the ones that cross the near plane.
// s02_clipping_vu1.h holds what this file and the microprogram share, and says what the guard
// band is.
//
// A triangle that is wholly off one side of the guard band is left out. One that crosses the near
// plane is cut there and what is left of it drawn as a fan: fly low and look down, and the squares
// along the bottom of the screen end at the near plane.
//
// THE CONTROLS, on a DualShock:
//     left stick            forwards and backwards, the way the camera looks; sideways
//     right stick           turn; look up and down
//     R1, L1                straight up, straight down
//     R2                    held: four times as fast
//     START                 hand the camera back to the tour
// and with a pad that has no sticks: the direction buttons move, square and circle turn, triangle
// and cross look up and down. Until a button or a stick is touched the camera flies a tour by
// itself, which is also what an emulator run without anyone at the pad shows.

#include "app/app.h"
#include "config.h"
#include "core/math.h"
#include "dynamics/camera_controller.h"
#include "graphics/material.h"
#include "graphics/mesh.h"
#include "input/controller.h"
#include "io/files.h"
#include "s02_clipping_vu1.h"
#include "s02_shaders.h"

#include <cmath>
#include <cstdio>
#include <memory>
#include <utility>

#ifndef CLIPPING_MAX_FRAMES
#define CLIPPING_MAX_FRAMES 0 // 0 runs forever
#endif

using namespace eg;
using namespace eg::graphics;
using namespace eg::input;
using namespace eg::dynamics;
using namespace eg::app;

namespace {

constexpr float FOV_Y = 45.0f * 3.14159265f / 180.0f;
constexpr float ASPECT = 4.0f / 3.0f;

// The board's squares are 1 across (tools/checkerboard.py), so its longest edge is a square's
// diagonal, and the near plane is as close as the guard band lets it be for triangles that long:
// see guardBandHolds() in s02_clipping_vu1.h, which the app asserts. The far plane is beyond
// the whole board from anywhere near it.
constexpr float LONGEST_EDGE = 1.41421356f;
constexpr float NEAR_DISTANCE = 1.25f;
constexpr float FAR_DISTANCE = 160.0f;

// The tour: round the middle of the board, rising and falling, looking in towards the middle and
// nodding. At its lowest and steepest the near plane cuts into the board at the bottom of the
// screen.
constexpr float TOUR_RADIUS = 22.0f;
constexpr float TOUR_RATE = 0.25f; // radians a second round the board
constexpr float TOUR_LOW = 1.5f;   // heights above the board
constexpr float TOUR_HIGH = 6.0f;
constexpr float TOUR_HEIGHT_RATE = 0.37f; // radians a second
constexpr float TOUR_INWARDS = 0.5f;      // radians the view is turned from the way it flies
constexpr float TOUR_PITCH = -0.35f;      // radians above the horizon, on average
constexpr float TOUR_NOD = 0.30f;         // and this much up and down from that
constexpr float TOUR_NOD_RATE = 0.53f;    // radians a second

// Puts the camera's controller where the tour is at time t.
void tour(
    FreeCameraController &camera,
    float t)
{
    const float angle = TOUR_RATE * t;
    const float height = TOUR_LOW + (TOUR_HIGH - TOUR_LOW) * (0.5f + 0.5f * std::cos(TOUR_HEIGHT_RATE * t));
    camera.position = {TOUR_RADIUS * std::sin(angle), -TOUR_RADIUS * std::cos(angle), height};
    // It flies along the circle, which at this angle is the direction with yaw pi/2 - angle, and
    // the middle of the board is on its left.
    camera.yaw = 1.57079633f - angle - TOUR_INWARDS;
    camera.pitch = TOUR_PITCH + TOUR_NOD * std::sin(TOUR_NOD_RATE * t);
}

// Draws the app's dispatch list: the board is the one node of the scene.
class ClippingRenderer : public Renderer
{
public:
    ClippingRenderer(
        Foundry &foundry,
        const Presenter &presenter)
        : Renderer(
              foundry,
              presenter,
              Path::vif1,
              ClearColor{
                  96,
                  144,
                  208})
    {
    }

protected:
    void render(FrameState &frame) override { drawLists(frame); }
};

class ClippingApp : public App
{
public:
    explicit ClippingApp(const Config &config)
        : App("s02_clipping",
              config)
    {
        m_files = std::make_unique<io::EmbeddedFiles>();
        if (!loadScene("clipping.esc"))
            EG_ASSERT(!"the scene did not load");
        EG_ASSERT(m_meshes.size() == 1);
        const Mesh &mesh = m_meshes.front();

        // The board has vertex colours: its material takes nothing.
        auto shader = std::make_unique<clipping::ClippingShader>();
        m_materials.emplace_back(*shader);
        m_shaders.push_back(std::move(shader));

        m_camera.fovY = FOV_Y;
        m_camera.aspect = ASPECT;
        m_camera.nearPlane = NEAR_DISTANCE;
        m_camera.farPlane = FAR_DISTANCE;
        const Mat4 projection = m_camera.projection();
        const Extent extent = m_presenter.extent();
        EG_ASSERT(clipping_vu1::guardBandHolds(LONGEST_EDGE, NEAR_DISTANCE, projection, extent));

        std::printf(
            "clipping: %u triangles as %u strip vertices in %u packets of up to %u; a chain of %u qwords\n",
            (unsigned)mesh.triangleCount(), (unsigned)mesh.vertexCount(), (unsigned)mesh.packetCount(),
            (unsigned)mesh.packetVertices(), (unsigned)mesh.chainQwords());
        std::printf(
            "clipping: guard band %.0fx the screen; a drawn vertex is at most %.0f and %.0f pixels from the centre\n",
            (double)clipping_vu1::GUARD_BAND,
            (double)clipping_vu1::guardBandReach(
                LONGEST_EDGE, NEAR_DISTANCE, projection.m[0][0], (float)extent.width * 0.5f),
            (double)clipping_vu1::guardBandReach(
                LONGEST_EDGE, NEAR_DISTANCE, projection.m[1][1], (float)extent.height * 0.5f));
    }

protected:
    std::unique_ptr<Renderer> createRenderer(
        Foundry &foundry,
        const Presenter &presenter) override
    {
        return std::make_unique<ClippingRenderer>(foundry, presenter);
    }

    void update() override
    {
        m_controller.poll();
        if (m_controller.pressed(Controller::start))
            m_touring = true;
        else if (m_controller.active())
            m_touring = false;

        if (m_touring)
            tour(m_freeCamera, (float)time());
        else
            m_freeCamera.update(m_controller, 1.0f / (float)m_foundry.refreshRate());
        m_camera.transform = m_freeCamera.transform();
    }

private:
    Controller m_controller;
    FreeCameraController m_freeCamera;
    bool m_touring = true;
};

} // namespace

int main()
{
    // The video standard and the GS's memory layout are samples/config/app.json's (config.h).
    return runApp<ClippingApp>(sampleConfig(), CLIPPING_MAX_FRAMES);
}
