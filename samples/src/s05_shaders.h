// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// s05_chessboard's own microprogram as a graphics::Shader ([t006]): the lit pieces. The board is
// drawn with s02's (s02_shaders.h).
// - It leaves out the triangles it cannot draw, so it has no clipped version.
// - A material holds its three colours, made of a scene's material.

#pragma once

#include "s05_chessboard_vu1.h"

#include "core/debug.h"
#include "core/math.h"
#include "core/transform.h"
#include "graphics/hw.h"
#include "graphics/material.h"
#include "graphics/shader.h"

#include <cmath>
#include <cstddef>
#include <cstdint>

namespace chessboard {

class PiecesShader final : public eg::graphics::Shader
{
public:
    // A material's colours under the scene's light, in GS units: the three sum to 255 at most.
    struct Colours final
    {
        float ambient[3];
        float diffuse[3];
        float specular[3];
    };

    PiecesShader()
        : Shader(program(
              chessboard_vu1_CodeStart,
              chessboard_vu1_CodeEnd))
    {
    }

    // A material: a chain that unpacks its colours where the constants keep them.
    eg::graphics::Material makeMaterial(const Colours &colours)
    {
        using namespace eg;
        using namespace eg::graphics;
        float block[MATERIAL_QWORDS][4] = {};
        for (int i = 0; i < 3; ++i)
        {
            EG_ASSERT(colours.ambient[i] >= 0 && colours.diffuse[i] >= 0 && colours.specular[i] >= 0);
            EG_ASSERT(colours.ambient[i] + colours.diffuse[i] + colours.specular[i] <= 255.0f);
            block[0][i] = colours.ambient[i];
            block[1][i] = colours.diffuse[i];
            block[2][i] = colours.specular[i];
        }
        block[0][3] = 128.0f; // the alpha every vertex gets, the GS's 1.0

        Material material(*this, 1 + MATERIAL_QWORDS + 1);
        Packet &chain = material.chainPacket();
        chain.qword(
            dma::tag(MATERIAL_QWORDS, dma::Id::cnt),
            dword(vif::stcycl(1, 1), vif::unpackV4_32(MATERIAL, MATERIAL_QWORDS, false)));
        chain.bytes(block, sizeof block);
        chain.qword(dma::tag(0, dma::Id::ret), dword(vif::nop(), vif::nop()));
        return material;
    }

    // The scene's light, as the Godot project's eg_light_color and eg_ambient_color have it.
    static constexpr float LIGHT = 0.75f;
    static constexpr float AMBIENT = 0.25f;

    // A scene's material ([t005]) as this microprogram's three colours:
    // - ambient and diffuse: its diffuse colour under the ambient and under the light;
    // - specular: white, as much as leaves the brightest channel under 255, if it has a highlight;
    // - the highlight's exponent is the microprogram's, whatever the material's.
    eg::graphics::Material makeMaterial(const eg::graphics::MaterialDesc &desc) override
    {
        const float diffuse[3] = {desc.diffuse.x, desc.diffuse.y, desc.diffuse.z};
        Colours colours{};
        float brightest = 0.0f;
        for (int i = 0; i < 3; ++i)
        {
            colours.ambient[i] = diffuse[i] * AMBIENT * 255.0f;
            colours.diffuse[i] = diffuse[i] * LIGHT * 255.0f;
            brightest = std::fmax(brightest, colours.ambient[i] + colours.diffuse[i]);
        }
        const float highlight = desc.specularPower > 0.0f ? std::fmax(254.0f - brightest, 0.0f) : 0.0f;
        for (float &channel : colours.specular)
            channel = highlight;
        return makeMaterial(colours);
    }

    bool draws(const eg::graphics::Mesh &mesh) const override { return chessboard_vu1::draws(mesh); }

    void begin(
        eg::graphics::FrameState &,
        const eg::graphics::View &view,
        const eg::graphics::Lighting &lighting) override
    {
        m_worldToView = view.worldToView;
        m_projection = view.projection;
        m_extent = view.extent;
        m_depthMax = view.depthMax;
        m_eye = view.eye.position;
        m_back = view.eye.direction(eg::Vec3{0.0f, 0.0f, 1.0f});
        m_toLight = lighting.toLight;
    }

    // Every constant but the material's three, which bindMaterial() sent.
    void draw(
        eg::graphics::FrameState &frame,
        const eg::Transform &transform,
        const eg::graphics::Mesh &mesh,
        bool) override
    {
        using namespace eg;
        using namespace eg::graphics;
        EG_ASSERT(draws(mesh));
        const chessboard_vu1::Constants c = chessboard_vu1::makeConstants(
            m_projection, m_worldToView * transform.matrix(), m_extent, m_depthMax, objectLighting(transform, mesh),
            mesh);
        const char *bytes = reinterpret_cast<const char *>(&c);

        Packet &p = frame.packet();
        p.vif(vif::flushe());
        p.vif(vif::base(chessboard_vu1::BUFFERS));
        p.vif(vif::offset(chessboard_vu1::bufferQwords(mesh)));
        p.vif(vif::stcycl(1, 1));
        p.vif(vif::unpackV4_32(chessboard_vu1::CONSTANTS, MATERIAL, false));
        p.bytes(bytes, MATERIAL * 16);
        p.vif(vif::unpackV4_32(MATERIAL_END, chessboard_vu1::CONSTANT_QWORDS - MATERIAL_END, false));
        p.bytes(bytes + MATERIAL_END * 16, (chessboard_vu1::CONSTANT_QWORDS - MATERIAL_END) * 16);
        p.vif(vif::mscal(PLAIN_ENTRY));
        frame.call(mesh.chain());
    }

private:
    // The material's qwords in the constants: ambient, diffuse, specular.
    static constexpr uint32_t MATERIAL = offsetof(chessboard_vu1::Constants, ambient) / 16;
    static constexpr uint32_t MATERIAL_QWORDS = 3;
    static constexpr uint32_t MATERIAL_END = MATERIAL + MATERIAL_QWORDS;
    static_assert(
        chessboard_vu1::CONSTANTS == 0 &&
            offsetof(
                chessboard_vu1::Constants,
                diffuse) == MATERIAL * 16 + 16 &&
            offsetof(
                chessboard_vu1::Constants,
                specular) == MATERIAL * 16 + 32,
        "the material's colours are three qwords in a row");

    // The light and the viewer in the mesh's own space, where the microprogram lights. The viewer's
    // direction is from the middle of the mesh's sphere to the camera. The colours are left at 0:
    // they are the material's.
    chessboard_vu1::Lighting objectLighting(
        const eg::Transform &transform,
        const eg::graphics::Mesh &mesh) const
    {
        using namespace eg;
        const Quat toObject = conjugate(transform.orientation);
        const float *sphere = mesh.header().sphere;
        const Vec3 toCamera = m_eye - transform.point(Vec3{sphere[0], sphere[1], sphere[2]});
        const float distance = std::sqrt(dot(toCamera, toCamera));
        chessboard_vu1::Lighting l{};
        l.toLight = rotate(toObject, m_toLight);
        // with the camera in the very middle of the sphere, the way back along its view
        l.toViewer = rotate(toObject, distance > 1e-3f ? toCamera * (1.0f / distance) : m_back);
        return l;
    }

    eg::Mat4 m_worldToView;
    eg::Mat4 m_projection;
    eg::graphics::Extent m_extent{};
    float m_depthMax = 0.0f;
    eg::Vec3 m_eye{};
    eg::Vec3 m_back{};
    eg::Vec3 m_toLight{};
};

} // namespace chessboard
