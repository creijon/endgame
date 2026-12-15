// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// s02_clipping: a camera flown over a large checkerboard with the controller.
//
// The board is 64 by 64 separate squares, yellow and green, each a quad of its own: the mesh
// tools/checkerboard.py writes and the Godot project exports as a .vum file with vertex colours
// (endgame/graphics/include/eg/graphics/mesh.h), embedded by s02_assets.S and drawn as s04 draws the bunny, with
// one call to the mesh's own chain. What is new is that the camera can be anywhere, so the board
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

#include "eg/app/app.h"
#include "eg/core/math.h"
#include "eg/graphics/camera.h"
#include "eg/graphics/mesh.h"
#include "eg/input/controller.h"
#include "s02_clipping_vu1.h"

#include <cmath>
#include <cstdio>
#include <memory>

#ifndef CLIPPING_MAX_FRAMES
#define CLIPPING_MAX_FRAMES 0 // 0 runs forever
#endif

using namespace eg;
using namespace eg::graphics;
using namespace eg::input;
using namespace eg::app;

extern "C" {
extern const uint8_t checkerboard_vum[]; // the .vum file, s02_assets.S
}

namespace {

constexpr float FOV_Y = 45.0f * 3.14159265f / 180.0f;
constexpr float ASPECT = 4.0f / 3.0f;

// The board's squares are 1 across (tools/checkerboard.py), so its longest edge is a square's
// diagonal, and the near plane is as close as the guard band lets it be for triangles that long:
// see guardBandHolds() in s02_clipping_vu1.h, which the renderer asserts. The far plane is beyond
// the whole board from anywhere near it.
constexpr float LONGEST_EDGE = 1.41421356f;
constexpr float NEAR_DISTANCE = 1.25f;
constexpr float FAR_DISTANCE = 160.0f;

// The player's speeds.
constexpr float MOVE_SPEED = 6.0f; // board squares a second
constexpr float TURN_SPEED = 1.5f; // radians a second
constexpr float FAST = 4.0f;       // with R2 held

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

FlyCamera tour(float t)
{
    const float angle = TOUR_RATE * t;
    const float height = TOUR_LOW + (TOUR_HIGH - TOUR_LOW) * (0.5f + 0.5f * std::cos(TOUR_HEIGHT_RATE * t));
    FlyCamera camera;
    camera.position = {TOUR_RADIUS * std::sin(angle), height, TOUR_RADIUS * std::cos(angle)};
    // It flies along the circle, which at this angle is the direction with yaw pi/2 - angle, and
    // the middle of the board is on its left.
    camera.yaw = 1.57079633f - angle - TOUR_INWARDS;
    camera.pitch = TOUR_PITCH + TOUR_NOD * std::sin(TOUR_NOD_RATE * t);
    return camera;
}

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
        , m_mesh(checkerboard_vum)
    {
        EG_ASSERT(clipping_vu1::draws(m_mesh));
        m_foundry.uploadVU1Program(clipping_vu1_CodeStart, clipping_vu1_CodeEnd, clipping_vu1::PROGRAM_START);

        // The frames' chains call the mesh where the loader put it, and the DMAC reads main memory.
        m_foundry.writeBackDataCache();

        m_projection = perspective(FOV_Y, ASPECT, NEAR_DISTANCE, FAR_DISTANCE);
        EG_ASSERT(clipping_vu1::guardBandHolds(LONGEST_EDGE, NEAR_DISTANCE, m_projection, m_extent));
        setCamera(FlyCamera{});

        std::printf(
            "clipping: %u triangles as %u strip vertices in %u packets of up to %u; a chain of %u qwords\n",
            (unsigned)m_mesh.triangleCount(), (unsigned)m_mesh.vertexCount(), (unsigned)m_mesh.packetCount(),
            (unsigned)m_mesh.packetVertices(), (unsigned)m_mesh.chainQwords());
        std::printf(
            "clipping: guard band %.0fx the screen; a drawn vertex is at most %.0f and %.0f pixels from the centre\n",
            (double)clipping_vu1::GUARD_BAND,
            (double)clipping_vu1::guardBandReach(
                LONGEST_EDGE, NEAR_DISTANCE, m_projection.m[0][0], (float)m_extent.width * 0.5f),
            (double)clipping_vu1::guardBandReach(
                LONGEST_EDGE, NEAR_DISTANCE, m_projection.m[1][1], (float)m_extent.height * 0.5f));
    }

    // The frame's constants. The board has no matrix of its own: its space is the world's.
    void setCamera(const FlyCamera &camera)
    {
        m_constants = clipping_vu1::makeConstants(m_projection, camera.view(), m_extent, m_mesh);
    }

protected:
    void render(FrameState &frame) override
    {
        clipping_vu1::draw(frame, m_mesh, m_constants);
        // The frame's FINISH is next: it has to wait for VU1 and for the last packet to reach the GS.
        frame.packet().vif(vif::flush());
    }

private:
    VuMesh m_mesh;
    Mat4 m_projection;
    clipping_vu1::Constants m_constants;
};

class ClippingApp : public App
{
public:
    explicit ClippingApp(VideoStandard standard)
        : App("s02_clipping",
              standard)
    {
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
            m_camera = tour((float)time());
        else
            fly(1.0f / (float)m_foundry.refreshRate());
        renderer<ClippingRenderer>().setCamera(m_camera);
    }

private:
    // One frame of the player's flying: the controller's state into the camera.
    void fly(float seconds)
    {
        const Controller &pad = m_controller;
        const auto pair = [&pad](Controller::Button positive, Controller::Button negative) {
            return (pad.held(positive) ? 1.0f : 0.0f) - (pad.held(negative) ? 1.0f : 0.0f);
        };
        // The sticks, and for a pad without them the buttons, which read as a stick pushed home.
        float ahead = pad.leftStick().y;
        float sideways = pad.leftStick().x;
        float turnRight = pad.rightStick().x;
        float lookUp = pad.rightStick().y;
        if (!pad.analog())
        {
            ahead = pair(Controller::up, Controller::down);
            sideways = pair(Controller::right, Controller::left);
            turnRight = pair(Controller::circle, Controller::square);
            lookUp = pair(Controller::triangle, Controller::cross);
        }
        const float up = pair(Controller::r1, Controller::l1);
        const float distance = MOVE_SPEED * (pad.held(Controller::r2) ? FAST : 1.0f) * seconds;
        m_camera.turn(turnRight * TURN_SPEED * seconds, lookUp * TURN_SPEED * seconds);
        m_camera.move(ahead * distance, sideways * distance, up * distance);
    }

    Controller m_controller;
    FlyCamera m_camera;
    bool m_touring = true;
};

} // namespace

int main()
{
    // PAL by default: the consoles this is tested on are European. NTSC is the other value.
    return runApp<ClippingApp>(VideoStandard::pal, CLIPPING_MAX_FRAMES);
}
