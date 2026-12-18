// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// A frame's list of drawables ([t007]): the cull adds them, render() sorts and draws them.
// - The sort key is the content word: material in the top 16 bits, mesh in the bottom ([t006]).
// - Constants are built while drawing, after the sort, straight into the frame's packet. Nothing
//   in the list is needed once render() returns.

#pragma once

#include "core/transform.h"
#include "graphics/frame_state.h"
#include "graphics/material.h"
#include "graphics/mesh.h"
#include "graphics/shader.h"

#include <cstdint>
#include <span>
#include <vector>

namespace eg::graphics {

class DispatchList
{
public:
    enum Flags : uint32_t
    {
        clipped = 1 << 0, // draw with the shader's clipped program
    };

    // A drawable's content word, and its halves.
    static constexpr uint32_t content(
        uint32_t material,
        uint32_t mesh)
    {
        return material << 16 | (mesh & 0xFFFF);
    }
    static constexpr uint32_t material(uint32_t content) { return content >> 16; }
    static constexpr uint32_t mesh(uint32_t content) { return content & 0xFFFF; }

    DispatchList() = default;
    virtual ~DispatchList() = default;

    // Disabled lists still accept add() calls, but render() does nothing.
    void enable() { m_enabled = true; }
    void disable() { m_enabled = false; }
    bool isEnabled() const { return m_enabled; }

    // Add a drawable to the list.
    void add(
        const Transform &worldTransform,
        uint32_t content,
        uint32_t flags = 0);
    uint32_t size() const { return (uint32_t)m_entries.size(); }
    void reset() { m_entries.clear(); }

    // Sorts the list and draws it into the frame: preRender(), the drawables, postRender().
    // A content word's material indexes materials, its mesh meshes.
    void render(
        FrameState &frame,
        const View &view,
        const Lighting &lighting,
        std::span<const Material> materials,
        std::span<const Mesh> meshes);

protected:
    // Used to set up the renderer's state before and after drawing the list.
    virtual void preRender(FrameState &) {}
    // Resolve render-to-texture surfaces, etc after the list has been drawn.
    virtual void postRender(FrameState &) {}

    void sort();

    struct Entry final
    {
        Transform transform; // the world transform of the drawable
        uint32_t content;    // material and mesh: the sort key
        uint32_t flags;      // Flags
    };

    std::vector<Entry> m_entries;
    bool m_enabled = true;
};

} // namespace eg::graphics
