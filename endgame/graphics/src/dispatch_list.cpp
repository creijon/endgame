// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "graphics/dispatch_list.h"

#include "core/debug.h"
#include "graphics/hw.h"

#include <algorithm>

namespace eg::graphics {

void DispatchList::add(
    const Transform &worldTransform,
    uint32_t content,
    uint32_t flags)
{
    m_entries.push_back({worldTransform, content, flags});
}

void DispatchList::sort()
{
    std::sort(m_entries.begin(), m_entries.end(), [](const Entry &a, const Entry &b) { return a.content < b.content; });
}

void DispatchList::render(
    FrameState &frame,
    const View &view,
    const Lighting &lighting,
    std::span<const Material> materials,
    std::span<const Mesh> meshes)
{
    if (!m_enabled)
        return;
    sort();
    preRender(frame);

    // Materials numbered in shader order keep each shader to one run, so one upload a frame.
    Shader *shader = nullptr;
    const Material *bound = nullptr;
    for (const Entry &entry : m_entries)
    {
        EG_ASSERT(material(entry.content) < materials.size() && mesh(entry.content) < meshes.size());
        const Material &m = materials[material(entry.content)];
        if (&m.shader() != shader)
        {
            shader = &m.shader();
            frame.call(shader->upload());
            shader->begin(frame, view, lighting);
            bound = nullptr; // the last shader's material constants are not this one's
        }
        if (&m != bound)
        {
            shader->bindMaterial(frame, m);
            bound = &m;
        }
        shader->draw(frame, entry.transform, meshes[mesh(entry.content)], (entry.flags & clipped) != 0);

        // The next drawable's constants and first packet must wait for VU1 to finish with this
        // one and for its last packet to reach the GS. So must the frame's FINISH.
        frame.packet().vif(vif::flush());
    }

    postRender(frame);
}

} // namespace eg::graphics
