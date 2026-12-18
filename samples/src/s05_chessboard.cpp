// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// s05_chessboard: a chess set at the start of a game, laid out in Godot, loaded as a scene and
// flown round with s02's camera.
//
// The scene is tools/godot/assets/scenes/chess.tscn, which the Godot project exports as chess.esc
// with the seven meshes it names (the board and the six pieces, .ems files). s05_assets.S embeds
// all eight in the ELF as files. The App loads chess.esc, and each mesh it names from
// "<name>.ems", and bakes it: 36 nodes, all static, each with its place in the world and a sphere
// round what it draws ([t005]).
//
// A FRAME is the App's cull, one pass along the scene's static nodes, which adds each drawable
// whose sphere is in the camera's view to the renderer's dispatch list for its dispatch mask:
// board, white, black. Each list sorts its drawables by material and draws them: 33 meshes at
// most, 33,392 triangles. The sixteen pawns are one mesh called sixteen times.
//
// HOW A NODE IS DRAWN is its material's to say. The scene has no materials yet, so this sample
// picks one from three bits of the dispatch mask (Dispatch below), which the exporter makes of
// the node's render layers in Godot.
//
// TWO SHADERS (s02_shaders.h, s05_shaders.h) draw the materials. A list uploads each when it changes to it, so
// the pieces' is uploaded twice a frame, once for each side's list:
//   - the board has vertex colours and is drawn by s02's microprogram, s02_clipping_vu1.vcl,
//     which cuts its triangles at the near plane. That microprogram needs triangles that are
//     short beside the near plane's distance, which is why a square of the board is 6 x 6 quads
//     (tools/checkerboard.py);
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
#include "s02_clipping_vu1.h"
#include "s02_shaders.h"
#include "s05_shaders.h"
#include "scene/scene.h"

#include <cmath>
#include <cstdio>
#include <memory>
#include <utility>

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

// The dispatch masks this sample knows, and the render layers they are in chess.tscn.
enum Dispatch : uint16_t
{
    board = 1 << 0, // layer 1: vertex colours, s02's microprogram
    white = 1 << 1, // layer 2: lit, in white's material
    black = 1 << 2, // layer 3: lit, in black's material
};

constexpr float FOV_Y = 45.0f * 3.14159265f / 180.0f;
constexpr float ASPECT = 4.0f / 3.0f;

// The board's quads are 1 across (tools/checkerboard.py --divide), so its longest edge is a
// quad's diagonal, and the near plane is as close as s02's guard band lets it be for triangles
// that long: guardBandHolds() in s02_clipping_vu1.h, which the app asserts. The far plane is
// beyond the whole board from anywhere near it.
constexpr float LONGEST_EDGE = 1.41421356f;
constexpr float NEAR_DISTANCE = 1.25f;
constexpr float FAR_DISTANCE = 160.0f;

// The light: from above, towards white's side and to its right, fixed in the world.
constexpr Vec3 TO_LIGHT{0.35f, -0.50f, 0.80f}; // normalised where it is used

// The pieces' materials under that light.
constexpr chessboard::PiecesShader::Colours WHITE_PIECES{
    {72.0f, 70.0f, 62.0f}, {150.0f, 146.0f, 132.0f}, {32.0f, 32.0f, 32.0f}};
constexpr chessboard::PiecesShader::Colours BLACK_PIECES{
    {14.0f, 14.0f, 16.0f}, {44.0f, 44.0f, 50.0f}, {110.0f, 110.0f, 120.0f}};

// The materials, in shader order: the board's shader first, then the pieces'.
enum MaterialId : uint32_t
{
    boardMaterial = 0,
    whiteMaterial = 1,
    blackMaterial = 2,
};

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

// Draws the app's dispatch lists, one for each dispatch mask the scene has.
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
        // The board's is slot 0, the base class's.
        setDispatchList(1, std::make_unique<DispatchList>()); // white
        setDispatchList(2, std::make_unique<DispatchList>()); // black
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
        m_files = std::make_unique<io::EmbeddedFiles>();
        if (!loadScene("chess.esc"))
            EG_ASSERT(!"the scene did not load");
        // The app culls the static tree and nothing else.
        EG_ASSERT(m_scene.prefabNodes().size() == 1 && m_scene.dynamicRoot().firstChild == 0);

        // In MaterialId's order.
        auto board = std::make_unique<clipping::ClippingShader>();
        auto pieces = std::make_unique<chessboard::PiecesShader>();
        m_materials.emplace_back(*board);
        m_materials.push_back(pieces->makeMaterial(WHITE_PIECES));
        m_materials.push_back(pieces->makeMaterial(BLACK_PIECES));
        std::printf(
            "chessboard: shaders of %u (board) and %u (pieces) instructions\n", (unsigned)board->instructions(),
            (unsigned)pieces->instructions());
        m_shaders.push_back(std::move(board));
        m_shaders.push_back(std::move(pieces));

        m_camera.fovY = FOV_Y;
        m_camera.aspect = ASPECT;
        m_camera.nearPlane = NEAR_DISTANCE;
        m_camera.farPlane = FAR_DISTANCE;
        m_lighting.toLight = normalize(TO_LIGHT);

        uint32_t triangles = 0;
        for (const scene::Node &node : m_scene.staticNodes())
        {
            if (node.type != scene::Node::Type::drawable)
                continue;
            const graphics::Mesh &mesh = m_meshes[scene::drawable::mesh(node)];
            if (materialOf(node) == boardMaterial)
                EG_ASSERT(
                    clipping_vu1::guardBandHolds(
                        LONGEST_EDGE * node.transform.scale, NEAR_DISTANCE, m_camera.projection(),
                        m_presenter.extent()));
            ++m_drawables;
            triangles += mesh.triangleCount();
        }
        std::printf(
            "chessboard: %u static nodes, %u of them drawables of %u meshes, %u triangles in all\n",
            (unsigned)m_scene.staticNodes().size(), (unsigned)m_drawables, (unsigned)m_meshes.size(),
            (unsigned)triangles);
    }

protected:
    std::unique_ptr<Renderer> createRenderer(
        Foundry &foundry,
        const Presenter &presenter) override
    {
        return std::make_unique<ChessboardRenderer>(foundry, presenter);
    }

    // From the dispatch mask: stands in for the scene naming a material.
    uint32_t materialOf(const scene::Node &node) const override
    {
        if (node.dispatchMask & Dispatch::board)
            return boardMaterial;
        EG_ASSERT((node.dispatchMask & (Dispatch::white | Dispatch::black)) != 0);
        return node.dispatchMask & Dispatch::white ? whiteMaterial : blackMaterial;
    }

    void update() override
    {
        if (frame() > 0 && frame() % 100 == 0)
            std::printf(
                "chessboard: frame %llu drew %u of %u drawables\n", (unsigned long long)frame(), (unsigned)visible(),
                (unsigned)m_drawables);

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
};

} // namespace

int main()
{
    // The video standard and the GS's memory layout are samples/config/app.json's (config.h).
    return runApp<ChessboardApp>(sampleConfig(), CHESSBOARD_MAX_FRAMES);
}
