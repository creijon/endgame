// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// The scene: three trees of nodes.
//  - static:  baked when the scene loads. Transforms and spheres are in world space and a node's
//             sphere encloses everything below it.
//  - dynamic: transforms and spheres are local, and a sphere is the node's own. Nodes are added,
//             moved and removed as the game runs, within a budget fixed at the start.
//  - prefab:  the subtrees that instance nodes of all three trees draw. Local, and never changed.
// Each tree is an array of nodes with its root at index 0, a parent always before its children.

// See tickets/t005_scene.md for more details.

#pragma once

#include "node.h"

#include "core/debug.h"
#include "io/io.h"

#include <concepts>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace eg::scene {

// The deepest a tree can be, its root counted: walk() keeps this many levels on the stack.
inline constexpr int MAX_DEPTH = 32;

// What a scene file names and the scene does not hold. Asked while a file loads.
class Resolver
{
public:
    struct Mesh
    {
        uint32_t id = 0; // the mesh table's index, 16 bits: the top half of a drawable's content
        Sphere bound{};  // the mesh's sphere, in its own space
    };

    virtual ~Resolver() = default;

    // The mesh of that name, or false if there is none.
    virtual bool findMesh(
        std::string_view name,
        Mesh &mesh) = 0;
};

class Scene
{
public:
    static constexpr uint32_t DEFAULT_DYNAMIC_BUDGET = 256;

    // An empty scene: the three roots. dynamicBudget is the most nodes the dynamic tree can hold,
    // its root counted. That memory is taken here and never moves, so a pointer to a dynamic node
    // is good until the node is swept.
    explicit Scene(uint32_t dynamicBudget = DEFAULT_DYNAMIC_BUDGET);
    Scene(const Scene &) = delete;
    Scene(Scene &&) = delete;
    Scene &operator=(const Scene &) = delete;
    Scene &operator=(Scene &&) = delete;

    // Replaces the scene with that of a .esc file, given as its JSON text, and bakes the static
    // tree. False if the file is wrong: error() then says what and where, and the scene is empty.
    bool load(
        std::string_view text,
        Resolver &resolver);
    const char *error() const { return m_error.c_str(); }

    // The static tree. A cull is one pass along the array. The transforms and spheres are baked:
    // only a node's flags and dispatchMask may be changed.
    std::span<Node> staticNodes() { return m_staticNodes; }
    std::span<const Node> staticNodes() const { return m_staticNodes; }

    // The prefab tree, and the node of it that an instance node draws.
    std::span<const Node> prefabNodes() const { return m_prefabNodes; }
    const Node &prefab(const Node &instance) const;

    // The dynamic tree. Its array has holes where nodes were removed, so it is reached from its
    // root with walk(). A node is moved by writing its transform.
    Node &dynamicRoot() { return m_dynamicNodes.front(); }
    const Node &dynamicRoot() const { return m_dynamicNodes.front(); }
    uint32_t dynamicBudget() const { return m_dynamicBudget; }
    // Nodes holding a place in the budget: the root, and removed nodes until they are swept.
    uint32_t dynamicCount() const { return m_dynamicCount; }

    // A copy of node as the first child of parent, a node of the dynamic tree. The copy starts
    // with no children. Null when the budget is spent.
    Node *add(
        Node &parent,
        const Node &node);
    // Takes a dynamic node, and all below it, out of the tree: walk() no longer sees them. Their
    // places come back at the next sweep(), and pointers to them are good until then.
    void remove(Node &node);
    // Unlinks the removed nodes and returns their places to the budget. Once a frame is enough.
    void sweep();

private:
    struct Loader;

    void clear();
    bool isDynamic(const Node &node) const;
    void sweepChildren(Node &parent);
    void release(Node &node);

    std::vector<Node> m_staticNodes;
    std::vector<Node> m_dynamicNodes;
    std::vector<Node> m_prefabNodes;

    uint32_t m_dynamicBudget = 0;
    uint32_t m_dynamicCount = 0;
    uint32_t m_dynamicFree = 0; // the first free place below the array's end, or 0: a list through nextSibling
    std::string m_error;
};

// Node or const Node: walk() takes either.
template <typename T>
concept AnyNode = std::same_as<std::remove_const_t<T>, Node>;

// Calls visit(node, world) for root and every node below it, a parent before its children. world
// is the node's transform in the space parent is given in: the world's, for a dynamic root with
// Transform{}, or for a prefab node with its instance's world transform. A removed node is passed
// over with all below it, and so are the children of a node for which visit returns false.
// Not for the static tree, whose transforms are the world's already.
template <
    AnyNode NodeType,
    typename Visit>
void walk(
    NodeType &root,
    const Transform &parent,
    Visit &&visit)
{
    // One level for each depth: the next node to visit there and its parent's world transform.
    struct Level
    {
        NodeType *next;
        Transform parent;
    };
    Level levels[MAX_DEPTH];
    levels[0] = {&root, parent};

    for (int depth = 0; depth >= 0;)
    {
        Level &level = levels[depth];
        NodeType *node = level.next;
        if (node == nullptr)
        {
            --depth;
            continue;
        }
        level.next = depth > 0 ? node->sibling() : nullptr; // the root's siblings are not its tree
        if (node->flags & Node::deleted)
            continue;

        const Transform world = level.parent * node->transform;
        if (visit(*node, world) && node->firstChild != 0)
        {
            EG_ASSERT(depth + 1 < MAX_DEPTH);
            levels[++depth] = {node->child(), world};
        }
    }
}

} // namespace eg::scene
