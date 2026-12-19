// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// s05_chessboard: a chess set at the start of a game, laid out in Godot, loaded as a scene and
// flown round with s02's camera.
//
// The scene is tools/godot/assets/scenes/chess.tscn, which the Godot project exports as chess.esc
// with the seven meshes it names (the board and the six pieces, .ems files). s05_assets.S embeds
// all eight in the ELF as files. The App loads chess.esc, and each mesh it names from
// "<name>.ems", and bakes its static tree: 48 nodes, each with its place in the world and a
// sphere round what it draws ([t005]).
//
// A FRAME is the App's cull, which adds each drawable whose sphere is in the camera's view to the
// renderer's dispatch list:
//   - one pass along the scene's static nodes;
//   - a walk of its dynamic tree, and on into the prefab of each instance in it.
// The list sorts its drawables by material and draws them: 33 meshes at most, 33,392 triangles.
//
// HOW A NODE IS DRAWN is its material's to say ([t005]). The scene has three, made in Godot as
// EgMaterials and exported with it: the board's, white's and black's. A piece's material is its
// node's, so one mesh is drawn in either.
//
// THE PAWNS are sixteen instances of one prefab, pawn.tscn, whose pawn is white. A black pawn is
// an instance with a material of its own, which replaces the prefab's ([t005]):
//   - fourteen are static, and the load put the prefab's nodes in their place;
//   - the two on the e file are dynamic. They step two squares out and back, and are the
//     instances the cull walks.
//
// TWO SHADERS (s02_shaders.h, s05_shaders.h) draw the materials, each in the slot the materials
// name it by. The list uploads each when it changes to it, once a frame:
//   - the board has vertex colours and is drawn by s02's microprogram, s02_clipping_vu1.vcl,
//     which cuts its triangles at the near plane and the clip volume's sides. A square of the
//     board is 6 x 6 quads (tools/checkerboard.py), which that microprogram no longer needs
//     ([t109]);
//   - the pieces have normals and are drawn by s05_chessboard_vu1.vcl, which lights them as s04's
//     does and leaves out every triangle that is not wholly inside the GS's coordinate range and
//     between the near and the far plane. Nothing is cut: fly into a piece and it opens along its
//     triangles' edges.
//
// THE CONTROLS are s02's, on a DualShock:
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
#include "graphics/dispatch_list.h"
#include "graphics/material.h"
#include "graphics/mesh.h"
#include "input/controller.h"
#include "io/files.h"
#include "s02_shaders.h"
#include "s05_shaders.h"
#include "scene/scene.h"

#include <cmath>
#include <cstdio>
#include <memory>
#include <utility>
#include <vector>

#ifndef CHESSBOARD_MAX_FRAMES
#define CHESSBOARD_MAX_FRAMES 0 // 0 runs forever
#endif

// Where in the tour the camera starts, in seconds: for looking at a later part of it in a short
// emulator run.
#ifndef CHESSBOARD_TOUR_START
#define CHESSBOARD_TOUR_START 0.0f
#endif

using namespace eg;
using namespace eg::graphics;
using namespace eg::input;
using namespace eg::dynamics;
using namespace eg::app;

namespace {

constexpr float FOV_Y = 45.0f * 3.14159265f / 180.0f;
constexpr float ASPECT = 4.0f / 3.0f;

// The near plane as close as Jak 1's ([t109]); the far plane beyond the whole board from anywhere
// near it.
constexpr float NEAR_DISTANCE = 0.25f;
constexpr float FAR_DISTANCE = 160.0f;

// The light: from above, towards white's side and to its right, fixed in the world.
constexpr Vec3 TO_LIGHT{0.35f, -0.50f, 0.80f}; // normalised where it is used

// The tour: round the board, looking at its middle. It starts above white's side with the whole
// set in view, comes down to the height of the pieces and in close to them, and goes back up.
constexpr Vec3 TOUR_TARGET{0.0f, 0.0f, 2.0f};
constexpr float TOUR_RATE = 0.25f;        // radians a second round the board
constexpr float TOUR_FAR = 56.0f;         // from the board's middle, level
constexpr float TOUR_NEAR = 30.0f;        // the board's corners are 34 from it
constexpr float TOUR_RADIUS_RATE = 0.37f; // radians a second
constexpr float TOUR_HIGH = 34.0f;        // heights above the board
constexpr float TOUR_LOW = 4.0f;          // a pawn is 6.4 high
constexpr float TOUR_HEIGHT_RATE = 0.31f; // radians a second

// The dynamic pawns: two squares of 6 along their file, out and back.
constexpr float PAWN_REACH = 12.0f;
constexpr float PAWN_SPEED = 1.0f; // radians a second

// Puts the camera's controller where the tour is at time t.
void tour(
    FreeCameraController &camera,
    float t)
{
    const float angle = TOUR_RATE * t;
    const float radius = TOUR_NEAR + (TOUR_FAR - TOUR_NEAR) * (0.5f + 0.5f * std::cos(TOUR_RADIUS_RATE * t));
    const float height = TOUR_LOW + (TOUR_HIGH - TOUR_LOW) * (0.5f + 0.5f * std::cos(TOUR_HEIGHT_RATE * t));
    camera.position = {radius * std::sin(angle), -radius * std::cos(angle), height};
    // Towards the target: at angle 0 the camera is on white's side, at -y, and looks along +y.
    camera.yaw = -angle;
    camera.pitch = std::atan2(TOUR_TARGET.z - height, radius);
}

// Draws the app's dispatch list: the whole scene is on render layer 1, which is list 0.
class ChessboardRenderer : public Renderer
{
public:
    ChessboardRenderer(
        Foundry &foundry,
        const Presenter &presenter)
        : Renderer(
              foundry,
              presenter,
              Path::vif1,
              ClearColor{
                  20,
                  24,
                  36})
    {
    }

protected:
    void render(FrameState &frame) override { drawLists(frame); }
};

class ChessboardApp : public App
{
public:
    explicit ChessboardApp(const Config &config)
        : App("s05_chessboard",
              config)
    {
        // The shaders the scene's materials name: the pieces' are lit, the board's has vertex
        // colours.
        m_shaders[SHADER_DTS] = std::make_unique<chessboard::PiecesShader>();
        m_shaders[SHADER_VT] = std::make_unique<clipping::ClippingShader>();
        m_files = std::make_unique<io::EmbeddedFiles>();
        if (!loadScene("chess.esc"))
            EG_ASSERT(!"the scene did not load");
        std::printf(
            "chessboard: %u materials; shaders of %u (pieces) and %u (board) instructions\n",
            (unsigned)m_materials.size(), (unsigned)m_shaders[SHADER_DTS]->instructions(),
            (unsigned)m_shaders[SHADER_VT]->instructions());

        m_camera.fovY = FOV_Y;
        m_camera.aspect = ASPECT;
        m_camera.nearPlane = NEAR_DISTANCE;
        m_camera.farPlane = FAR_DISTANCE;
        m_lighting.toLight = normalize(TO_LIGHT);

        uint32_t triangles = 0;
        const auto count = [&](const scene::Node &node) {
            if (node.type != scene::Node::Type::drawable)
                return;
            ++m_drawables;
            triangles += m_meshes[scene::drawable::mesh(node)].triangleCount();
        };
        for (const scene::Node &node : m_scene.staticNodes())
            count(node);
        const uint32_t fixed = m_drawables;
        m_scene.walkWithPrefabs(
            m_scene.dynamicRoot(), Transform{}, [&](const scene::Node &node, const Transform &, uint32_t) {
                count(node);
                return true;
            });
        for (const scene::Node *pawn = m_scene.dynamicRoot().child(); pawn; pawn = pawn->sibling())
            m_pawnHomes.push_back(pawn->transform.position.y);
        std::printf(
            "chessboard: %u static nodes, %u static and %u dynamic drawables of %u meshes, %u triangles in all\n",
            (unsigned)m_scene.staticNodes().size(), (unsigned)fixed, (unsigned)(m_drawables - fixed),
            (unsigned)m_meshes.size(), (unsigned)triangles);
    }

protected:
    std::unique_ptr<Renderer> createRenderer(
        Foundry &foundry,
        const Presenter &presenter) override
    {
        return std::make_unique<ChessboardRenderer>(foundry, presenter);
    }

    void update() override
    {
        if (frame() > 0 && frame() % 100 == 0)
            std::printf(
                "chessboard: frame %llu drew %u of %u drawables, %u of them clipped\n", (unsigned long long)frame(),
                (unsigned)visible(), (unsigned)m_drawables, (unsigned)clipped());

        // The dynamic pawns, each towards the other side of the board and back.
        const float advance = 0.5f * PAWN_REACH * (1.0f - std::cos(PAWN_SPEED * (float)time()));
        size_t moved = 0;
        for (scene::Node *pawn = m_scene.dynamicRoot().child(); pawn; pawn = pawn->sibling())
        {
            const float home = m_pawnHomes[moved++];
            pawn->transform.position.y = home < 0.0f ? home + advance : home - advance;
        }

        m_controller.poll();
        if (m_controller.pressed(Controller::start))
            m_touring = true;
        else if (m_controller.active())
            m_touring = false;

        if (m_touring)
            tour(m_freeCamera, CHESSBOARD_TOUR_START + (float)time());
        else
            m_freeCamera.update(m_controller, 1.0f / (float)m_foundry.refreshRate());
        m_camera.transform = m_freeCamera.transform();
    }

private:
    Controller m_controller;
    FreeCameraController m_freeCamera;
    bool m_touring = true;
    uint32_t m_drawables = 0;
    std::vector<float> m_pawnHomes; // where each dynamic pawn stands on its file, in the tree's order
};

} // namespace

int main()
{
    // The video standard and the GS's memory layout are samples/config/app.json's (config.h).
    return runApp<ChessboardApp>(sampleConfig(), CHESSBOARD_MAX_FRAMES);
}
