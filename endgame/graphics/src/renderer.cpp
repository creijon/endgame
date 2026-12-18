// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "graphics/renderer.h"

#include "core/debug.h"
#include "graphics/dispatch_list.h"

#include <utility>

namespace eg::graphics {

Renderer::Renderer(
    Foundry &foundry,
    const Presenter &presenter,
    Path path,
    ClearColor clear)
    : m_foundry(foundry)
    , m_extent(presenter.extent())
    , m_originX(presenter.originX())
    , m_originY(presenter.originY())
    , m_depthMax(presenter.depthMax())
    , m_path(path)
    , m_clear(8)
{
    // A screen-sized sprite at Z=0 with the depth test forced to pass, then the depth test back
    // to GEQUAL. ZTE=0 is prohibited, so "always" is how the clear writes every pixel.
    Packet &p = m_clear.packet();
    const uint32_t x0 = m_originX << 4;
    const uint32_t y0 = m_originY << 4;
    const uint32_t x1 = (m_originX + m_extent.width) << 4;
    const uint32_t y1 = (m_originY + m_extent.height) << 4;
    p.gifTag(gif::adTag(6));
    p.ad(gs::TEST_1, gs::depthTest(gs::ZTest::always));
    p.ad(gs::PRIM, gs::prim(gs::Prim::sprite, false));
    p.ad(gs::RGBAQ, gs::rgbaq(clear.r, clear.g, clear.b, 0x80));
    p.ad(gs::XYZ2, gs::xyz(x0, y0, 0));
    p.ad(gs::XYZ2, gs::xyz(x1, y1, 0));
    p.ad(gs::TEST_1, gs::depthTest(gs::ZTest::gequal));

    m_dispatchLists[0] = std::make_unique<DispatchList>();
}

Renderer::~Renderer() = default;

void Renderer::setDispatchList(
    size_t index,
    std::unique_ptr<DispatchList> list)
{
    EG_ASSERT(index < DISPATCH_LISTS);
    m_dispatchLists[index] = std::move(list);
}

void Renderer::setTables(
    std::span<const Material> materials,
    std::span<const Mesh> meshes)
{
    m_materials = materials;
    m_meshes = meshes;
}

void Renderer::setView(
    const View &view,
    const Lighting &lighting)
{
    m_view = view;
    m_lighting = lighting;
}

void Renderer::recordFrame(FrameState &frame)
{
    prepare(frame);
    render(frame);
    // The constants are in the frame's packet now: nothing in the lists is needed.
    for (const std::unique_ptr<DispatchList> &list : m_dispatchLists)
    {
        if (list)
        {
            list->reset();
        }
    }
}

void Renderer::drawLists(FrameState &frame)
{
    for (const std::unique_ptr<DispatchList> &list : m_dispatchLists)
    {
        if (list)
        {
            list->render(frame, m_view, m_lighting, m_materials, m_meshes);
        }
    }
}

} // namespace eg::graphics
