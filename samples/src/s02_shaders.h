// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// s02_clipping's microprogram as a graphics::Shader ([t006]).
// - It cuts every triangle at the near plane, so it is its own clipped version.
// - It takes nothing from a material: the meshes it draws have vertex colours.
// - s05_chessboard draws its board with it too.

#pragma once

#include "s02_clipping_vu1.h"

#include "core/math.h"
#include "core/transform.h"
#include "graphics/shader.h"

namespace clipping {

class ClippingShader final : public eg::graphics::Shader
{
public:
    ClippingShader()
        : Shader(program(
              clipping_vu1_CodeStart,
              clipping_vu1_CodeEnd))
    {
    }

    bool draws(const eg::graphics::Mesh &mesh) const override { return clipping_vu1::draws(mesh); }

    void begin(
        eg::graphics::FrameState &,
        const eg::graphics::View &view,
        const eg::graphics::Lighting &) override
    {
        m_worldToView = view.worldToView;
        m_projection = view.projection;
        m_extent = view.extent;
        m_depthMax = view.depthMax;
    }

    void draw(
        eg::graphics::FrameState &frame,
        const eg::Transform &transform,
        const eg::graphics::Mesh &mesh,
        bool) override
    {
        static_assert(clipping_vu1::PROGRAM_START == PLAIN_ENTRY);
        clipping_vu1::draw(
            frame, mesh,
            clipping_vu1::makeConstants(m_projection, m_worldToView * transform.matrix(), m_extent, m_depthMax, mesh));
    }

private:
    eg::Mat4 m_worldToView;
    eg::Mat4 m_projection;
    eg::graphics::Extent m_extent{};
    float m_depthMax = 0.0f;
};

} // namespace clipping
