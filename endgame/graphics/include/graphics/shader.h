// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// The EE's side of a microprogram pair, plain and clipped ([t006]).
// - A dispatch list uploads a shader when it changes to it: both programs, from instruction 0.
//   Nothing stays resident from one frame to the next.
// - A subclass owns its layout of VU memory: where its constants go and what a material holds.

#pragma once

#include "core/math.h"
#include "core/transform.h"
#include "graphics/camera.h"
#include "graphics/frame_state.h"
#include "graphics/mesh.h"
#include "graphics/packet_buffer.h"
#include "graphics/surface.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace eg::graphics {

class Material;

// A material names its shader by slot ([t006]). The numbers are EgShader's in the Godot plugin,
// the names a scene file's.
constexpr uint32_t SHADER_DTS = 0;     // "dts": (diffuse * texture) + specular
constexpr uint32_t SHADER_VT = 1;      // "vt": vertex colour * texture
constexpr uint32_t SHADER_CUSTOM = 16; // "shader00" to "shader0f": the game's own
constexpr uint32_t SHADER_SLOTS = 32;

// The slot of that name, or false if there is none.
bool shaderSlot(
    std::string_view name,
    uint32_t &slot);

// What a scene says of a material: EgMaterial's properties ([t006]).
struct MaterialDesc final
{
    Vec3 diffuse{1.0f, 1.0f, 1.0f};
    float specularPower = 0.0f; // the highlight's exponent: 0 for no highlight
    float fresnelFalloff = 0.0f;
    std::string_view texture{}; // a texture's name, or none
    float custom[8][4] = {};    // P0 to P7, for a custom shader
};

// What the shaders take of the camera, and the surface a dispatch list is drawn for. The camera
// itself is the app's.
struct View final
{
    Mat4 worldToView;
    Mat4 projection;
    Transform eye; // the camera's place in the world: it looks along its own -z
    Extent extent{};
    float depthMax = 0.0f; // the Z the near plane maps to, as the Renderer has it
};

inline View makeView(
    const Camera &camera,
    Extent extent,
    float depthMax)
{
    return View{camera.view(), camera.projection(), camera.transform, extent, depthMax};
}

// How far from the screen's centre, in pixels, a vertex sent to the GS can be ([t109]).
// - X and Y are 12.4 numbers, 0 to 4095.9375, with the centre at 2048.
// - A clipping shader's clip volume reaches this far: the guard band.
constexpr float GS_REACH = 2040.0f;

// The guard band over half the screen, across and up: for geo::Frustum::setGuardBand().
inline float guardBandX(Extent extent) { return GS_REACH / (0.5f * (float)extent.width); }
inline float guardBandY(Extent extent) { return GS_REACH / (0.5f * (float)extent.height); }

// The game's state that shaders read: one directional light for now.
struct Lighting final
{
    Vec3 toLight = WORLD_UP; // unit, in the world
};

class Shader
{
public:
    // Where MSCAL starts the plain program, an instruction index.
    static constexpr uint32_t PLAIN_ENTRY = 0;

    // The programs' instructions, as openvcl and dvp-as make them. Without a clipped program the
    // plain one draws everything.
    explicit Shader(
        std::span<const uint64_t> plain,
        std::span<const uint64_t> clipped = {});
    virtual ~Shader() = default;
    Shader(const Shader &) = delete;
    Shader &operator=(const Shader &) = delete;

    // MPG codes for both programs, ending in ret: for FrameState::call().
    const Qword *upload() const { return m_upload.packet().data(); }
    // Where MSCAL starts the clipped program: PLAIN_ENTRY when there is none.
    uint32_t clippedEntry() const { return m_clippedEntry; }
    uint32_t instructions() const { return m_instructions; }

    // Whether this shader can draw the mesh: its attributes, and room in VU memory.
    virtual bool draws(const Mesh &mesh) const = 0;

    // A material of this shader's, from what a scene says of it. By default one with no chain:
    // the shader takes nothing from it.
    virtual Material makeMaterial(const MaterialDesc &desc);

    // The start of a run of this shader in a list, just after its upload.
    virtual void begin(
        FrameState &frame,
        const View &view,
        const Lighting &lighting) = 0;
    // A change of material within the run. By default calls the material's chain, if it has one.
    virtual void bindMaterial(
        FrameState &frame,
        const Material &material);
    // One drawable: its constants, MSCAL at the plain or clipped entry, then the mesh's chain.
    virtual void draw(
        FrameState &frame,
        const Transform &transform,
        const Mesh &mesh,
        bool clipped) = 0;

protected:
    // A microprogram's instructions, from the symbols dvp-as puts round them.
    static std::span<const uint64_t> program(
        const uint64_t *start,
        const uint64_t *end)
    {
        return {start, (size_t)(end - start)};
    }

private:
    uint32_t m_instructions;
    uint32_t m_clippedEntry;
    PacketBuffer m_upload;
};

} // namespace eg::graphics
