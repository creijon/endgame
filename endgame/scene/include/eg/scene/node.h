// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// The scene graph's node (tickets/t005_scene.md): one cache line, holding where it is, what
// encloses it, where its child and sibling are, and what it is. Most nodes draw a mesh, so that
// case is packed into the node itself and the cull looks nothing else up.

#pragma once

#include "eg/core/math.h"
#include "eg/core/transform.h"

#include <cstdint>

namespace eg::scene {

struct alignas(64) Node
{
    // What a node is. One of these only: a node that draws and needs more than a mesh is custom, and
    // draws through a component.
    enum class Type : uint32_t
    {
        empty = 0,    // nothing: a transform for its children
        drawable = 1, // a mesh and its Drawable, both in the node
        instance = 2, // another node's subtree, drawn here
        custom = 3    // a list of components
    };

    // The state bits of flags.
    enum Flag : uint16_t
    {
        hidden = 1 << 0,
        deleted = 1 << 1,
        frozen = 1 << 2,
    };

    // The content word: type in top two bits, then 30 bits for:
    //   empty      all zero
    //   drawable   mesh ID (14 bits) + drawable index (16 bits), used directly for sorting display lists
    //   instance   index of the prototype node
    //   custom     index of the first component in the component lookup
    static constexpr uint32_t TYPE_SHIFT = 30;
    static constexpr uint32_t INDEX_MASK = (1u << TYPE_SHIFT) - 1;
    static constexpr uint32_t DRAWABLE_BITS = 16;
    static constexpr uint32_t DRAWABLE_MASK = (1u << DRAWABLE_BITS) - 1;
    static constexpr uint32_t MESH_BITS = TYPE_SHIFT - DRAWABLE_BITS;
    static constexpr uint32_t MESH_MASK = (1u << MESH_BITS) - 1;
    static constexpr uint32_t EMPTY = 0;

    // In world space for static nodes, in the parent's for dynamic nodes and prefabs.
    Transform transform;
    Vec3 boundCenter{};
    float boundRadius = 0.0f;

    // How far on in the node array the first child and the next sibling are; 0 for none. Being
    // relative, they survive a subtree being moved or copied.
    int32_t firstChild = 0;
    int32_t nextSibling = 0;

    uint16_t dispatchMask = 0; // the dispatch lists it goes into when it is visible
    uint16_t flags = 0;
    uint32_t content = EMPTY;

    Type type() const { return (Type)(content >> TYPE_SHIFT); }
    bool is(Flag flag) const { return (flags & flag) != 0; }

    // A drawable's two halves.
    uint32_t mesh() const { return (content >> DRAWABLE_BITS) & MESH_MASK; }
    uint32_t drawable() const { return content & DRAWABLE_MASK; }
    // An instance's node, or a custom node's first component.
    uint32_t index() const { return content & INDEX_MASK; }

    void setDrawable(
        uint32_t mesh,
        uint32_t drawable)
    {
        content = ((uint32_t)Type::drawable << TYPE_SHIFT)
                | ((mesh & MESH_MASK) << DRAWABLE_BITS)
                | (drawable & DRAWABLE_MASK);
    }
    void setInstance(uint32_t node)
    {
        content = ((uint32_t)Type::instance << TYPE_SHIFT)
                | (node & INDEX_MASK);
    }
    void setCustom(uint32_t component)
    {
        content = ((uint32_t)Type::custom << TYPE_SHIFT)
                | (component & INDEX_MASK);
    }
    void setEmpty() { content = EMPTY; }

    // The child and the sibling, or null.
    Node *child() { return firstChild ? this + firstChild : nullptr; }
    const Node *child() const { return firstChild ? this + firstChild : nullptr; }
    Node *sibling() { return nextSibling ? this + nextSibling : nullptr; }
    const Node *sibling() const { return nextSibling ? this + nextSibling : nullptr; }
};

static_assert(
    sizeof(Node) == 64 && alignof(Node) == 64,
    "Node must be one cache line");

} // namespace eg::scene
