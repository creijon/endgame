// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// The scene graph's node.
// 64 bytes long so that it neatly fits on a cache line, this is enforced.
// The node's content is stored in a single 32-bit word, which is interpreted differently depending on the type.
// The graph is walked by following the firstChild and nextSibling offsets, which are relative to the node's address.
// This allows for moving or copying subtrees without needing to update the offsets.
// Customisation is possible by using the custom node types, and by setting the flags and dispatchMask.

// See tickets/t005_scene.md for more details.

#pragma once

#include "core/math.h"
#include "core/transform.h"

#include <cstdint>

namespace eg::scene {

struct alignas(64) Node final
{
    // The type of node, stored as a 8-bit value
    enum class Type : uint8_t
    {
        // Rule: keep the names to 8 characters or less so that the JSON files don't get too large, all lower case.
        empty = 0,    // nothing: a transform for its children
        drawable = 1, // a mesh and its Drawable, both in the node
        instance = 2, // another node's subtree, drawn here
        // TODO: add additional node types, such as:
        //  - camera
        //  - audiosrc - audio source
        //  - trigger - trigger volume
        //  - collider - collision volume
        //  - kinetic - rigid body
        //  - particle - particle system
        //  - skinned - skinned mesh with bones
        //  - occluder - occlusion volume

        // Reserved for the user to define their own node types (eg "car" or "tree"), starting at 128.
        custom00 = 128,
        custom01 = 129,
        custom02 = 130,
        custom03 = 131,
        custom04 = 132,
        custom05 = 133,
        custom06 = 134,
        custom07 = 135
    };

    // The state bits of flags.
    enum Flags : uint8_t
    {
        hidden = 1 << 0,
        deleted = 1 << 1,
    };

    // In world space for static nodes, in the parent's for dynamic nodes and prefabs.
    Transform transform;
    Vec3 boundCenter{};
    float boundRadius = 0.0f;

    // How far on in the node array the first child and the next sibling are; 0 for none. Being
    // relative, they survive a subtree being moved or copied.
    int32_t firstChild = 0;
    int32_t nextSibling = 0;

    uint16_t dispatchMask = 0; // the dispatch lists it goes into when it is visible
    uint8_t flags = 0;
    Type type = Type::empty;
    uint32_t content = 0;

    // The child and the sibling, or null.
    Node *child() { return firstChild ? this + firstChild : nullptr; }
    const Node *child() const { return firstChild ? this + firstChild : nullptr; }
    Node *sibling() { return nextSibling ? this + nextSibling : nullptr; }
    const Node *sibling() const { return nextSibling ? this + nextSibling : nullptr; }
};

// Helper functions for accessing the drawable content of a node.
namespace drawable {
static constexpr uint32_t INDEX_BITS = 16;
static constexpr uint32_t INDEX_MASK = (1u << INDEX_BITS) - 1;
static constexpr uint32_t MESH_MASK = ~INDEX_MASK;
inline uint32_t mesh(const Node &node) { return (node.content & MESH_MASK) >> INDEX_BITS; }
inline uint32_t index(const Node &node) { return node.content & INDEX_MASK; }
inline void setDrawable(
    Node &node,
    uint32_t mesh,
    uint32_t index)
{
    node.content = ((mesh << INDEX_BITS) & MESH_MASK) | (index & INDEX_MASK);
}
} // namespace drawable

static_assert(
    sizeof(Node) == 64 && alignof(Node) == 64,
    "Node must be one cache line");

} // namespace eg::scene
