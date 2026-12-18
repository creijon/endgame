// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// s05_chessboard: a chess set at the start of a game, laid out in Godot, loaded as a scene and
// flown round with s02's camera.
//
// The scene is tools/godot/assets/scenes/chess.tscn, which the Godot project exports as chess.esc
// with the seven meshes it names (the board and the six pieces, .ems files). s05_assets.S embeds
// all eight in the ELF. An eg::scene::Scene loads the .esc, asking this file for each mesh by
// name, and bakes it: 36 nodes, all static, each with its place in the world and a sphere round
// what it draws ([t005]).
//
// A FRAME is one pass along the scene's static nodes. A drawable whose sphere is in the camera's
// view is drawn, each with its own constants (its transform, and for a piece its light and
// material) and a call to its mesh's chain, as s02 and s04 draw their one mesh: 33 meshes at
// most, 33,392 triangles. The sixteen pawns are one mesh called sixteen times.
//
// HOW A NODE IS DRAWN is its dispatch mask's to say, which the exporter makes of the node's
// render layers in Godot: a drawable in the scene has a mesh and nothing else. This sample reads
// three bits of it (Dispatch below). That stands in for materials and for dispatch lists, which
// are still to come ([t006], [t007]): the nodes are drawn in the scene's order, not sorted.
//
// TWO MICROPROGRAMS are in micro memory, one behind the other, and each mesh's MSCAL starts its
// own:
//   - the board has vertex colours and is drawn by s02's, s02_clipping_vu1.vcl, which cuts its
//     triangles at the near plane. That microprogram needs triangles that are short beside the
//     near plane's distance, which is why a square of the board is 6 x 6 quads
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
#include "core/sphere.h"
#include "dynamics/camera_controller.h"
#include "graphics/camera.h"
#include "graphics/mesh.h"
#include "input/controller.h"
#include "s02_clipping_vu1.h"
#include "s05_chessboard_vu1.h"
#include "scene/scene.h"

#include <cmath>
#include <cstdio>
#include <memory>
#include <string_view>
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

extern "C" {
// s05_assets.S: the scene's text, and the .ems files
extern const char chess_esc[];
extern const char chess_esc_end[];
extern const uint8_t chessboard_ems[];
extern const uint8_t pawn_ems[];
extern const uint8_t rook_ems[];
extern const uint8_t knight_ems[];
extern const uint8_t bishop_ems[];
extern const uint8_t queen_ems[];
extern const uint8_t king_ems[];
}

namespace {

// The meshes a scene may name. A drawable node holds its mesh's place in this table.
struct Model final
{
    const char *name; // what the scene calls it: its EgMeshExport resource's file name in Godot
    const uint8_t *file;
};
const Model MODELS[] = {
    {"chessboard", chessboard_ems}, {"pawn", pawn_ems},   {"rook", rook_ems}, {"knight", knight_ems},
    {"bishop", bishop_ems},         {"queen", queen_ems}, {"king", king_ems},
};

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
// that long: guardBandHolds() in s02_clipping_vu1.h, which the renderer asserts. The far plane is
// beyond the whole board from anywhere near it.
constexpr float LONGEST_EDGE = 1.41421356f;
constexpr float NEAR_DISTANCE = 1.25f;
constexpr float FAR_DISTANCE = 160.0f;

// The light: from above, towards white's side and to its right, fixed in the world.
constexpr Vec3 TO_LIGHT{0.35f, -0.50f, 0.80f}; // normalised where it is used

// A piece's material under that light, in GS colour units: the three sum to 255 at most.
struct Material final
{
    float ambient[3];
    float diffuse[3];
    float specular[3];
};
constexpr Material WHITE_PIECES{{72.0f, 70.0f, 62.0f}, {150.0f, 146.0f, 132.0f}, {32.0f, 32.0f, 32.0f}};
constexpr Material BLACK_PIECES{{14.0f, 14.0f, 16.0f}, {44.0f, 44.0f, 50.0f}, {110.0f, 110.0f, 120.0f}};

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

// The camera's view volume in the world, for the cull.
struct Frustum final
{
    explicit Frustum(const Camera &camera)
        : eye(camera.transform.position)
        , ahead(camera.transform.direction(
              Vec3{
                  0.0f,
                  0.0f,
                  -1.0f}))
        , right(camera.transform.direction(
              Vec3{
                  1.0f,
                  0.0f,
                  0.0f}))
        , up(camera.transform.direction(
              Vec3{
                  0.0f,
                  1.0f,
                  0.0f}))
        , nearPlane(camera.nearPlane)
        , farPlane(camera.farPlane)
    {
        // A side plane goes through the eye, at the half angle of the view to the way ahead.
        const float tanY = std::tan(camera.fovY * 0.5f);
        const float tanX = tanY * camera.aspect;
        cosX = 1.0f / std::sqrt(1.0f + tanX * tanX);
        sinX = tanX * cosX;
        cosY = 1.0f / std::sqrt(1.0f + tanY * tanY);
        sinY = tanY * cosY;
    }

    // False if the sphere is wholly outside one of the six planes: nothing in it can be seen.
    bool sees(const Sphere &sphere) const
    {
        if (sphere.radius < 0.0f)
            return true; // no sphere to go by
        const Vec3 d = sphere.center - eye;
        const float z = dot(d, ahead);
        const float x = std::fabs(dot(d, right));
        const float y = std::fabs(dot(d, up));
        const float r = sphere.radius;
        return z + r >= nearPlane && z - r <= farPlane && x * cosX - z * sinX <= r && y * cosY - z * sinY <= r;
    }

    Vec3 eye;
    Vec3 ahead, right, up; // unit vectors
    float nearPlane, farPlane;
    float cosX, sinX; // of the half angle of the view, across
    float cosY, sinY; // and up
};

// Finds the meshes a scene file names among MODELS.
class EmbeddedMeshes final : public scene::Resolver
{
public:
    explicit EmbeddedMeshes(const std::vector<graphics::Mesh> &meshes)
        : m_meshes(meshes)
    {
    }

    bool findMesh(
        std::string_view name,
        Mesh &mesh) override
    {
        for (uint32_t i = 0; i < m_meshes.size(); ++i)
        {
            if (name != MODELS[i].name)
                continue;
            const float *sphere = m_meshes[i].header().sphere;
            mesh.id = i;
            mesh.bound = Sphere{{sphere[0], sphere[1], sphere[2]}, sphere[3]};
            return true;
        }
        return false;
    }

private:
    const std::vector<graphics::Mesh> &m_meshes;
};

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
        , m_scene(1) // nothing in this scene moves: the dynamic tree is its root
    {
        for (const Model &model : MODELS)
            m_meshes.emplace_back(model.file);

        // Both microprograms: s02's where its draw() starts it, and the pieces' behind it.
        m_piecesProgram = clipping_vu1::PROGRAM_START + (uint32_t)(clipping_vu1_CodeEnd - clipping_vu1_CodeStart);
        m_foundry.uploadVU1Program(clipping_vu1_CodeStart, clipping_vu1_CodeEnd, clipping_vu1::PROGRAM_START);
        m_foundry.uploadVU1Program(chessboard_vu1_CodeStart, chessboard_vu1_CodeEnd, m_piecesProgram);

        EmbeddedMeshes resolver(m_meshes);
        if (!m_scene.load(std::string_view(chess_esc, (size_t)(chess_esc_end - chess_esc)), resolver))
        {
            std::printf("chessboard: chess.esc: %s\n", m_scene.error());
            EG_ASSERT(!"the scene did not load");
        }
        // This renderer draws the static tree and nothing else.
        EG_ASSERT(m_scene.prefabNodes().size() == 1 && m_scene.dynamicRoot().firstChild == 0);

        // The frames' chains call the meshes where the loader put them, and the DMAC reads main memory.
        m_foundry.writeBackDataCache();

        m_camera.fovY = FOV_Y;
        m_camera.aspect = ASPECT;
        m_camera.nearPlane = NEAR_DISTANCE;
        m_camera.farPlane = FAR_DISTANCE;
        m_projection = m_camera.projection();

        // Every drawable is one that its microprogram can draw.
        uint32_t triangles = 0;
        for (const scene::Node &node : m_scene.staticNodes())
        {
            if (node.type != scene::Node::Type::drawable)
                continue;
            const graphics::Mesh &mesh = m_meshes[scene::drawable::mesh(node)];
            if (node.dispatchMask & Dispatch::board)
            {
                EG_ASSERT(clipping_vu1::draws(mesh));
                EG_ASSERT(
                    clipping_vu1::guardBandHolds(
                        LONGEST_EDGE * node.transform.scale, NEAR_DISTANCE, m_projection, m_extent));
            }
            else
            {
                EG_ASSERT((node.dispatchMask & (Dispatch::white | Dispatch::black)) != 0);
                EG_ASSERT(chessboard_vu1::draws(mesh));
            }
            ++m_drawables;
            triangles += mesh.triangleCount();
        }
        std::printf(
            "chessboard: %u static nodes, %u of them drawables of %u meshes, %u triangles in all\n",
            (unsigned)m_scene.staticNodes().size(), (unsigned)m_drawables, (unsigned)m_meshes.size(),
            (unsigned)triangles);
        std::printf(
            "chessboard: VU1 programs at %u (board) and %u (pieces)\n", (unsigned)clipping_vu1::PROGRAM_START,
            (unsigned)m_piecesProgram);
    }

    void setCamera(const Transform &transform) { m_camera.transform = transform; }

    // How many of the scene's drawables there are, and how many the last frame drew.
    uint32_t drawables() const { return m_drawables; }
    uint32_t drawn() const { return m_drawn; }

protected:
    void render(FrameState &frame) override
    {
        const Mat4 view = m_camera.view();
        const Frustum frustum(m_camera);
        m_drawn = 0;
        for (const scene::Node &node : m_scene.staticNodes())
        {
            // The cull: a static node's sphere is in the world's space already.
            if (node.type != scene::Node::Type::drawable ||
                (node.flags & (scene::Node::hidden | scene::Node::deleted)) != 0 || !frustum.sees(node.bound))
                continue;

            const graphics::Mesh &mesh = m_meshes[scene::drawable::mesh(node)];
            const Mat4 objectToView = view * node.transform.matrix();
            if (node.dispatchMask & Dispatch::board)
                clipping_vu1::draw(
                    frame, mesh, clipping_vu1::makeConstants(m_projection, objectToView, m_extent, m_depthMax, mesh));
            else
            {
                const Material &material = node.dispatchMask & Dispatch::white ? WHITE_PIECES : BLACK_PIECES;
                chessboard_vu1::draw(
                    frame, mesh,
                    chessboard_vu1::makeConstants(
                        m_projection, objectToView, m_extent, m_depthMax, lighting(node, material), mesh),
                    m_piecesProgram);
            }
            // The next mesh's constants and first packet must not arrive before VU1 has finished
            // with this one and its last packet has reached the GS, and nor must the frame's
            // FINISH after the last mesh.
            frame.packet().vif(vif::flush());
            ++m_drawn;
        }
    }

private:
    // The light and the viewer as a node's mesh has them: in its own space, where the microprogram
    // lights. The viewer's direction is from the middle of the node's sphere to the camera.
    chessboard_vu1::Lighting lighting(
        const scene::Node &node,
        const Material &material) const
    {
        const Quat toObject = conjugate(node.transform.orientation);
        const Vec3 toCamera = m_camera.transform.position - node.bound.center;
        const float distance = std::sqrt(dot(toCamera, toCamera));
        chessboard_vu1::Lighting l{};
        l.toLight = rotate(toObject, normalize(TO_LIGHT));
        // with the camera in the very middle of the sphere, the way back along its view
        l.toViewer = rotate(
            toObject,
            distance > 1e-3f ? toCamera * (1.0f / distance) : m_camera.transform.direction(Vec3{0.0f, 0.0f, 1.0f}));
        for (int i = 0; i < 3; ++i)
        {
            l.ambient[i] = material.ambient[i];
            l.diffuse[i] = material.diffuse[i];
            l.specular[i] = material.specular[i];
        }
        return l;
    }

    std::vector<graphics::Mesh> m_meshes; // MODELS, in its order
    scene::Scene m_scene;
    uint32_t m_piecesProgram = 0; // where the pieces' microprogram is in micro memory
    uint32_t m_drawables = 0;
    uint32_t m_drawn = 0;
    Camera m_camera;
    Mat4 m_projection; // the camera's, which does not change
};

class ChessboardApp : public App
{
public:
    explicit ChessboardApp(const Config &config)
        : App("s05_chessboard",
              config)
    {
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
        ChessboardRenderer &chessboard = renderer<ChessboardRenderer>();
        if (frame() > 0 && frame() % 100 == 0)
            std::printf(
                "chessboard: frame %llu drew %u of %u drawables\n", (unsigned long long)frame(),
                (unsigned)chessboard.drawn(), (unsigned)chessboard.drawables());

        m_controller.poll();
        if (m_controller.pressed(Controller::start))
            m_touring = true;
        else if (m_controller.active())
            m_touring = false;

        if (m_touring)
            tour(m_camera, CHESSBOARD_TOUR_START + (float)time());
        else
            m_camera.update(m_controller, 1.0f / (float)m_foundry.refreshRate());
        chessboard.setCamera(m_camera.transform());
    }

private:
    Controller m_controller;
    FreeCameraController m_camera;
    bool m_touring = true;
};

} // namespace

int main()
{
    // The video standard and the GS's memory layout are samples/config/app.json's (config.h).
    return runApp<ChessboardApp>(sampleConfig(), CHESSBOARD_MAX_FRAMES);
}
