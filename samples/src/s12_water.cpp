// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// s12_water: a square of water that reflects the sky, its vertices made on VU1 ([t012]).
// - The water is s02's board in size: 64 units square at z = 0, 128 cells a side.
// - The EE sends no vertices. A strip is two qwords, and s12_water_vu1.vcl works out the rest:
//   four Gerstner waves, the view reflected in each vertex's normal, the sky looked up in a
//   paraboloid map, and a Fresnel term that fades the reflection to black.
// - Far off the normal's tilt fades out (Water::calmAt): a pixel there is too much water to sample.
// - The sky is tools/godot/assets/textures/sky.png, exported as sky.etx (256 x 256, PSMT8) and
//   embedded by s12_assets.S.
// - 16 chunks of 32 x 32 cells, each a chain built once. The app leaves out those not in view.
// - s12_water_vu1.h holds what this file and the microprogram share.
//
// THE CONTROLS are s02's: the sticks fly the camera, R1 and L1 move it up and down, R2 is fast,
// START hands it back to the tour. Until the pad is touched it flies the tour by itself.

#include "app/app.h"
#include "config.h"
#include "core/math.h"
#include "dynamics/camera_controller.h"
#include "geo/geo.h"
#include "graphics/texture.h"
#include "input/controller.h"
#include "s12_water_vu1.h"

#include <cmath>
#include <cstdio>
#include <memory>

#ifndef WATER_MAX_FRAMES
#define WATER_MAX_FRAMES 0 // 0 runs forever
#endif

using namespace eg;
using namespace eg::graphics;
using namespace eg::input;
using namespace eg::dynamics;
using namespace eg::app;

extern "C" {
extern const uint8_t sky_etx[]; // the .etx file, s12_assets.S
}

namespace {

// s02's lens.
constexpr float FOV_Y = 45.0f * 3.14159265f / 180.0f;
constexpr float ASPECT = 4.0f / 3.0f;
constexpr float NEAR_DISTANCE = 0.25f;
constexpr float FAR_DISTANCE = 160.0f;

// s02's tour: round the middle, rising and falling, looking inwards and nodding.
constexpr float TOUR_RADIUS = 22.0f;
constexpr float TOUR_RATE = 0.25f; // radians a second round the water
constexpr float TOUR_LOW = 1.5f;   // heights above the water at rest
constexpr float TOUR_HIGH = 6.0f;
constexpr float TOUR_HEIGHT_RATE = 0.37f;
constexpr float TOUR_INWARDS = 0.5f;
constexpr float TOUR_PITCH = -0.35f;
constexpr float TOUR_NOD = 0.30f;
constexpr float TOUR_NOD_RATE = 0.53f;

// The sky map's colour at the horizon, for what is above the water.
constexpr ClearColor HORIZON{164, 121, 106};

constexpr uint32_t PROGRAM = 0; // where the microprogram is loaded, an instruction index

void tour(
    FreeCameraController &camera,
    float t)
{
    const float angle = TOUR_RATE * t;
    const float height = TOUR_LOW + (TOUR_HIGH - TOUR_LOW) * (0.5f + 0.5f * std::cos(TOUR_HEIGHT_RATE * t));
    camera.position = {TOUR_RADIUS * std::sin(angle), -TOUR_RADIUS * std::cos(angle), height};
    camera.yaw = 1.57079633f - angle - TOUR_INWARDS;
    camera.pitch = TOUR_PITCH + TOUR_NOD * std::sin(TOUR_NOD_RATE * t);
}

// Owns the sky map, the microprogram's place and the chunks' chains. A frame is the constants,
// a call to each chunk in view, and a FLUSH.
class WaterRenderer : public Renderer
{
public:
    WaterRenderer(
        Foundry &foundry,
        const Presenter &presenter)
        : Renderer(
              foundry,
              presenter,
              Path::vif1,
              HORIZON)
        , m_sky(
              sky_etx,
              foundry.memory())
        , m_chunks(water_vu1::CHUNK_COUNT * water_vu1::CHUNK_CHAIN_QWORDS)
    {
        uploadSky();
        m_foundry.uploadVU1Program(water_vu1_CodeStart, water_vu1_CodeEnd, PROGRAM);
        for (uint32_t row = 0; row < water_vu1::CHUNKS; ++row)
            for (uint32_t column = 0; column < water_vu1::CHUNKS; ++column)
                water_vu1::writeChunk(m_chunks.packet(), column, row);
        std::printf(
            "water: %u x %u cells of %.2f in %u chunks; a strip is %u vertices in %u groups; a buffer is %u qwords\n",
            (unsigned)water_vu1::CELLS, (unsigned)water_vu1::CELLS, (double)water_vu1::CELL,
            (unsigned)water_vu1::CHUNK_COUNT, (unsigned)water_vu1::stripVertices(water_vu1::CHUNK_CELLS),
            (unsigned)water_vu1::stripGroups(water_vu1::CHUNK_CELLS), (unsigned)water_vu1::BUFFER_QWORDS);
        std::printf(
            "water: microprogram of %u instructions; sky map %ux%u\n",
            (unsigned)(water_vu1_CodeEnd - water_vu1_CodeStart), (unsigned)m_sky.width(), (unsigned)m_sky.height());
    }

    // What the app's update() decides: the view, the time and which chunks to draw, a bit each.
    void setFrame(
        const View &view,
        double seconds,
        uint32_t chunks)
    {
        m_constants = water_vu1::makeConstants(view, seconds, m_water);
        m_visible = chunks;
    }

    const water_vu1::Water &water() const { return m_water; }

protected:
    void render(FrameState &frame) override
    {
        water_vu1::begin(frame, m_constants, PROGRAM);
        for (uint32_t i = 0; i < water_vu1::CHUNK_COUNT; ++i)
            if (m_visible & (1u << i))
                frame.call(m_chunks.packet().data() + i * water_vu1::CHUNK_CHAIN_QWORDS);
        frame.packet().vif(vif::flush());
    }

private:
    // The map goes up over PATH2, then the sampling registers: bilinear, clamped, and the file's
    // TEX0. Nothing else in the sample draws with a texture, so they are set once.
    void uploadSky()
    {
        m_sky.upload(m_foundry, Path::vif1);

        PacketBuffer buffer(4);
        Packet &p = buffer.packet();
        p.gifTag(gif::adTag(3));
        p.ad(gs::TEX1_1, gs::tex1(true, 0, gs::Filter::linear, 1, false, 0, 0));
        p.ad(gs::CLAMP_1, gs::clamp(gs::Wrap::clamp, gs::Wrap::clamp));
        p.ad(gs::TEX0_1, m_sky.tex0());
        m_foundry.sendGS(p, Path::vif1);
    }

    Texture m_sky;
    PacketBuffer m_chunks;
    water_vu1::Water m_water;
    water_vu1::Constants m_constants{};
    uint32_t m_visible = 0;
};

class WaterApp : public App
{
public:
    explicit WaterApp(const Config &config)
        : App("s12_water",
              config)
    {
        m_camera.fovY = FOV_Y;
        m_camera.aspect = ASPECT;
        m_camera.nearPlane = NEAR_DISTANCE;
        m_camera.farPlane = FAR_DISTANCE;
    }

protected:
    std::unique_ptr<Renderer> createRenderer(
        Foundry &foundry,
        const Presenter &presenter) override
    {
        return std::make_unique<WaterRenderer>(foundry, presenter);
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

        // The cull: a chunk by the sphere round all its waves can reach.
        WaterRenderer &water = renderer<WaterRenderer>();
        const geo::Frustum frustum(
            m_camera.transform, m_camera.fovY, m_camera.aspect, m_camera.nearPlane, m_camera.farPlane);
        uint32_t chunks = 0;
        uint32_t count = 0;
        for (uint32_t row = 0; row < water_vu1::CHUNKS; ++row)
        {
            for (uint32_t column = 0; column < water_vu1::CHUNKS; ++column)
            {
                if (!frustum.contains(water_vu1::chunkBound(column, row, water.water())))
                    continue;
                chunks |= 1u << (row * water_vu1::CHUNKS + column);
                ++count;
            }
        }
        water.setFrame(makeView(m_camera, m_presenter.extent(), m_presenter.depthMax()), time(), chunks);
        if (frame() % 100 == 0 && frame() <= 300)
            std::printf(
                "water: frame %u draws %u of %u chunks\n", (unsigned)frame(), (unsigned)count,
                (unsigned)water_vu1::CHUNK_COUNT);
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
    return runApp<WaterApp>(sampleConfig(), WATER_MAX_FRAMES);
}
