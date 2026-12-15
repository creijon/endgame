// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// s04_bunny: the Stanford bunny, lit by one directional light, with the camera in orbit round it.
//
// The mesh is tools/godot/assets/models/stanford-bunny.obj, which the Godot project exports into a
// .vum file (endgame/graphics/include/eg/graphics/mesh.h): triangle strips cut into packets of up to 128 vertices,
// laid out as VU1 wants them, inside a DMA chain that unpacks each packet and runs the microprogram
// on it. s04_assets.S embeds the file in the ELF, and nothing in it is touched at run time. A frame
// is twenty qwords from the EE: the twelve of the constants below, the VIF codes round them and
// five DMA tags, one of them a call to the mesh's chain. The VIF then sends VU1 the 657 packets,
// 69,451 triangles, and VU1 transforms and lights each and kicks it to the GS over PATH1 while the
// VIF unpacks the next into the other buffer.
//
// The lighting is Phong's, worked out for every vertex by s04_bunny_vu1.vcl and interpolated across
// the triangles by the GS: ambient, diffuse and a highlight from one directional light. The light
// stands still in the world while the camera goes round, so the highlight moves over the surface
// and the diffuse shading does not. s04_bunny_vu1.h holds what this file and the microprogram
// share.
//
// The camera circles by itself. Controller input comes with s02, and the orbit's two angles and
// its distance are what a controller would then drive.

#include "eg/app/app.h"
#include "eg/core/math.h"
#include "eg/graphics/mesh.h"
#include "s04_bunny_vu1.h"

#include <cmath>
#include <cstdio>
#include <memory>

#ifndef BUNNY_MAX_FRAMES
#define BUNNY_MAX_FRAMES 0 // 0 runs forever
#endif

using namespace eg;
using namespace eg::graphics;
using namespace eg::app;

extern "C" {
extern const uint8_t stanford_bunny_vum[]; // the .vum file, s04_assets.S
}

namespace {

constexpr float Z_MAX = 16777216.0f; // 2^24: exact in a float, and leaves the 32-bit Z buffer room
constexpr float FOV_Y = 45.0f * 3.14159265f / 180.0f;
constexpr float ASPECT = 4.0f / 3.0f;

// The orbit, in units of the radius of the mesh's bounding sphere so that the whole mesh stays in
// view whatever its size: the microprogram does not clip. At 2.8 radii the sphere is 21 degrees
// from the centre of the view to its edge, inside the 22.5 that the field of view gives.
constexpr float ORBIT_DISTANCE = 2.8f;
constexpr float NEAR_DISTANCE = ORBIT_DISTANCE - 1.5f;
constexpr float FAR_DISTANCE = ORBIT_DISTANCE + 1.5f;
constexpr float ORBIT_RATE = 0.5f;       // radians a second round the vertical axis
constexpr float ORBIT_ELEVATION = 0.30f; // radians above the horizon, on average
constexpr float ORBIT_NOD = 0.25f;       // and this much up and down from that
constexpr float ORBIT_NOD_RATE = 0.23f;  // radians a second

// The light: from above and to one side, fixed in the world. The mesh has no matrix of its own, so
// the world's directions are the mesh's.
constexpr Vec3 TO_LIGHT{0.35f, 0.80f, 0.50f}; // normalised where it is used

// The material under that light, in GS colour units: the three sum to 255 at most.
constexpr float AMBIENT[3] = {48.0f, 38.0f, 32.0f};
constexpr float DIFFUSE[3] = {143.0f, 113.0f, 90.0f};
constexpr float SPECULAR[3] = {64.0f, 64.0f, 64.0f};

// A camera on a sphere round a point, looking at the point.
struct OrbitCamera
{
    Vec3 target{};
    float distance = 1.0f;
    float azimuth = 0.0f;   // radians round the y axis, from +z towards +x
    float elevation = 0.0f; // radians above the horizon

    // From the target to the eye.
    Vec3 direction() const
    {
        const float level = std::cos(elevation);
        return {level * std::sin(azimuth), std::sin(elevation), level * std::cos(azimuth)};
    }

    Vec3 eye() const
    {
        const Vec3 d = direction();
        return {target.x + distance * d.x, target.y + distance * d.y, target.z + distance * d.z};
    }

    Mat4 view() const { return lookAt(eye(), target, Vec3{0, 1, 0}); }
};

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
        , m_mesh(stanford_bunny_vum)
    {
        EG_ASSERT(bunny_vu1::draws(m_mesh));
        m_foundry.uploadVU1Program(bunny_vu1_CodeStart, bunny_vu1_CodeEnd, bunny_vu1::PROGRAM_START);

        // The frames' chains call the mesh where the loader put it, and the DMAC reads main memory.
        m_foundry.writeBackDataCache();

        const float radius = m_mesh.header().sphere[3];
        m_viewport = gsViewport((float)m_extent.width, (float)m_extent.height, Z_MAX);
        m_projection = perspective(FOV_Y, ASPECT, NEAR_DISTANCE * radius, FAR_DISTANCE * radius);
        setCamera(OrbitCamera{sphereCentre(), ORBIT_DISTANCE * radius, 0.0f, ORBIT_ELEVATION});

        std::printf(
            "bunny: %u triangles as %u strip vertices in %u packets of up to %u; a chain of %u qwords\n",
            (unsigned)m_mesh.triangleCount(), (unsigned)m_mesh.vertexCount(), (unsigned)m_mesh.packetCount(),
            (unsigned)m_mesh.packetVertices(), (unsigned)m_mesh.chainQwords());
        std::printf(
            "bunny: VU1 buffers of %u qwords at %u and %u\n", (unsigned)bunny_vu1::bufferQwords(m_mesh),
            (unsigned)bunny_vu1::BUFFERS, (unsigned)(bunny_vu1::BUFFERS + bunny_vu1::bufferQwords(m_mesh)));
    }

    Vec3 sphereCentre() const
    {
        const float *sphere = m_mesh.header().sphere;
        return {sphere[0], sphere[1], sphere[2]};
    }
    float sphereRadius() const { return m_mesh.header().sphere[3]; }

    // The frame's constants: the camera's matrix, and the light as the camera's place makes it look.
    void setCamera(const OrbitCamera &camera)
    {
        bunny_vu1::Lighting lighting{};
        lighting.toLight = normalize(TO_LIGHT);
        lighting.toViewer = camera.direction();
        for (int i = 0; i < 3; ++i)
        {
            lighting.ambient[i] = AMBIENT[i];
            lighting.diffuse[i] = DIFFUSE[i];
            lighting.specular[i] = SPECULAR[i];
        }
        m_constants = bunny_vu1::makeConstants(m_viewport * m_projection * camera.view(), lighting, m_mesh);
    }

protected:
    void render(FrameState &frame) override
    {
        bunny_vu1::draw(frame, m_mesh, m_constants);
        // The frame's FINISH is next: it has to wait for VU1 and for the last packet to reach the GS.
        frame.packet().vif(vif::flush());
    }

private:
    VuMesh m_mesh;
    Mat4 m_viewport;
    Mat4 m_projection;
    bunny_vu1::Constants m_constants;
};

class BunnyApp : public App
{
public:
    explicit BunnyApp(VideoStandard standard)
        : App("s04_bunny",
              standard)
    {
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
        BunnyRenderer &bunny = renderer<BunnyRenderer>();
        const float t = (float)time();
        OrbitCamera camera;
        camera.target = bunny.sphereCentre();
        camera.distance = ORBIT_DISTANCE * bunny.sphereRadius();
        camera.azimuth = ORBIT_RATE * t;
        camera.elevation = ORBIT_ELEVATION + ORBIT_NOD * std::sin(ORBIT_NOD_RATE * t);
        bunny.setCamera(camera);
    }
};

} // namespace

int main()
{
    // PAL by default: the consoles this is tested on are European. NTSC is the other value.
    return runApp<BunnyApp>(VideoStandard::pal, BUNNY_MAX_FRAMES);
}
