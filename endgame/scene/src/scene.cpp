// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "scene/scene.h"

#include <nlohmann/json.hpp>

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <utility>

namespace eg::scene {

using json = nlohmann::json;

namespace {

bool typeNamed(
    const std::string &name,
    Node::Type &type)
{
    static constexpr struct
    {
        const char *name;
        Node::Type type;
    } TYPES[] = {
        {"empty", Node::Type::empty},       {"drawable", Node::Type::drawable}, {"instance", Node::Type::instance},
        {"custom00", Node::Type::custom00}, {"custom01", Node::Type::custom01}, {"custom02", Node::Type::custom02},
        {"custom03", Node::Type::custom03}, {"custom04", Node::Type::custom04}, {"custom05", Node::Type::custom05},
        {"custom06", Node::Type::custom06}, {"custom07", Node::Type::custom07},
    };
    for (const auto &entry : TYPES)
    {
        if (name == entry.name)
        {
            type = entry.type;
            return true;
        }
    }
    return false;
}

// The json library is built without exceptions and aborts where it would have thrown, so every
// value's type is tested before it is read (tests/test_json.cpp).

// A list of exactly count numbers.
bool numbers(
    const json &value,
    float *out,
    size_t count)
{
    if (!value.is_array() || value.size() != count)
        return false;
    for (size_t i = 0; i < count; ++i)
    {
        if (!value[i].is_number())
            return false;
        out[i] = value[i].get<float>();
    }
    return true;
}

// A whole number from 0 to most.
bool whole(
    const json &value,
    uint32_t most,
    uint32_t &out)
{
    if (!value.is_number_unsigned() || value.get<uint64_t>() > most)
        return false;
    out = value.get<uint32_t>();
    return true;
}

bool isString(
    const json &value,
    const char *text)
{
    return value.is_string() && value.get_ref<const std::string &>() == text;
}

// How many nodes a node of the file makes: itself and all under its "chl".
uint32_t count(const json &source)
{
    uint32_t total = 1;
    if (source.is_object())
    {
        const auto children = source.find("chl");
        if (children != source.end() && children->is_array())
            for (const json &child : *children)
                total += count(child);
    }
    return total;
}

} // namespace

// Reads a file into a scene. It lives for one load().
struct Scene::Loader
{
    Scene &scene;
    Resolver &resolver;
    // The named nodes of the prefab tree that are complete, for "ref". The names are the file's.
    std::vector<std::pair<std::string_view, uint32_t>> prefabs{};
    // The node being read, as the names or numbers on the way down to it, for error().
    std::string where{};

    bool fail(
        const char *format,
        ...)
        __attribute__((format(
            printf,
            2,
            3)));
    bool tree(
        const json &file,
        const char *key,
        std::vector<Node> &nodes);
    bool place(
        const json &source,
        std::vector<Node> &nodes,
        int depth,
        uint32_t &index);
    bool read(
        const json &source,
        std::vector<Node> &nodes,
        Node &node);
    const uint32_t *findPrefab(std::string_view name) const;
    geo::Sphere prefabSphere(
        const Node &node,
        const Transform &parent) const;
    geo::Sphere bake(
        Node &node,
        const Transform &parent);
};

// Records what is wrong with the file. Returns false, for the caller to return.
bool Scene::Loader::fail(
    const char *format,
    ...)
{
    char message[160];
    va_list arguments;
    va_start(arguments, format);
    std::vsnprintf(message, sizeof message, format, arguments);
    va_end(arguments);
    scene.m_error = where.empty() ? std::string(message) : where + ": " + message;
    return false;
}

// One of the three trees, from its key of the file. Without the key the tree stays a root alone.
bool Scene::Loader::tree(
    const json &file,
    const char *key,
    std::vector<Node> &nodes)
{
    where = key;
    const auto root = file.find(key);
    if (root == file.end())
        return true;

    const uint32_t needed = count(*root);
    if (&nodes == &scene.m_dynamicNodes)
    {
        if (needed > scene.m_dynamicBudget)
            return fail("%u nodes, and the budget is %u", unsigned(needed), unsigned(scene.m_dynamicBudget));
    }
    else
    {
        nodes.reserve(needed); // exactly: these two trees never grow
    }
    nodes.clear();
    uint32_t index = 0;
    return place(*root, nodes, 0, index);
}

// Lays a node of the file, and all under it, into nodes: itself, then each child's whole subtree
// in turn. index is where it went.
bool Scene::Loader::place(
    const json &source,
    std::vector<Node> &nodes,
    int depth,
    uint32_t &index)
{
    if (!source.is_object())
        return fail("a node is an object");
    if (depth >= MAX_DEPTH)
        return fail("deeper than %d levels", MAX_DEPTH);

    index = static_cast<uint32_t>(nodes.size());
    if (!read(source, nodes, nodes.emplace_back()))
        return false;

    const auto children = source.find("chl");
    if (children != source.end())
    {
        if (!children->is_array())
            return fail("\"chl\" is a list of nodes");
        const size_t length = where.size();
        uint32_t previous = 0; // no child is at 0, the root's place
        uint32_t number = 0;
        for (const json &child : *children)
        {
            const auto name = child.is_object() ? child.find("nme") : child.end();
            where += '/';
            where += name != child.end() && name->is_string() ? name->get_ref<const std::string &>()
                                                              : "[" + std::to_string(number) + "]";
            uint32_t at = 0;
            if (!place(child, nodes, depth + 1, at))
                return false;
            where.resize(length);

            if (previous == 0)
                nodes[index].firstChild = static_cast<int32_t>(at - index);
            else
                nodes[previous].nextSibling = static_cast<int32_t>(at - previous);
            previous = at;
            ++number;
        }
    }

    // A prefab can be named by "ref" only once all of it is placed: nothing draws itself.
    const auto name = source.find("nme");
    if (&nodes == &scene.m_prefabNodes && name != source.end())
    {
        const std::string &text = name->get_ref<const std::string &>();
        if (findPrefab(text) != nullptr)
            return fail("there are two prefab nodes named \"%s\"", text.c_str());
        prefabs.emplace_back(text, index);
    }
    return true;
}

// A node's own keys. "chl" is place()'s.
bool Scene::Loader::read(
    const json &source,
    std::vector<Node> &nodes,
    Node &node)
{
    // The type first: it says which of the other keys the node may have.
    const auto type = source.find("typ");
    if (type != source.end() && (!type->is_string() || !typeNamed(type->get_ref<const std::string &>(), node.type)))
        return fail("\"typ\" is one of empty, drawable, instance, custom00 to custom07");
    const bool isDrawable = node.type == Node::Type::drawable;
    const bool isInstance = node.type == Node::Type::instance;
    const bool isCustom = static_cast<uint8_t>(node.type) >= static_cast<uint8_t>(Node::Type::custom00);

    const std::string *mesh = nullptr;
    const std::string *prefab = nullptr;
    uint32_t drawableIndex = 0;
    bool bounded = false;

    for (auto item = source.begin(); item != source.end(); ++item)
    {
        const std::string &key = item.key();
        const json &value = item.value();
        float v[4];
        uint32_t number = 0;

        if (key == "typ" || key == "chl")
        {
            continue;
        }
        else if (key == "nme")
        {
            if (!value.is_string())
                return fail("\"nme\" is a string");
        }
        else if (key == "pos")
        {
            if (!numbers(value, v, 3))
                return fail("\"pos\" is 3 numbers");
            node.transform.position = {v[0], v[1], v[2]};
        }
        else if (key == "scl")
        {
            if (!value.is_number() || !(value.get<float>() > 0.0f))
                return fail("\"scl\" is a number above 0");
            node.transform.scale = value.get<float>();
        }
        else if (key == "rot")
        {
            if (!numbers(value, v, 4))
                return fail("\"rot\" is 4 numbers, x y z w");
            const float lengthSquared = v[0] * v[0] + v[1] * v[1] + v[2] * v[2] + v[3] * v[3];
            if (std::fabs(lengthSquared - 1.0f) > 0.01f)
                return fail("\"rot\" is not of unit length");
            node.transform.orientation = normalize(Quat{v[0], v[1], v[2], v[3]});
        }
        else if (key == "bnd")
        {
            if (!numbers(value, v, 4) || v[3] < 0.0f)
                return fail("\"bnd\" is 4 numbers, a centre and a radius of 0 or more");
            node.bound = {{v[0], v[1], v[2]}, v[3]};
            bounded = true;
        }
        else if (key == "dsp")
        {
            if (!whole(value, 0xFFFF, number))
                return fail("\"dsp\" is a whole number from 0 to 65535");
            node.dispatchMask = static_cast<uint16_t>(number);
        }
        else if (key == "flg")
        {
            if (!value.is_array())
                return fail("\"flg\" is a list of hidden and deleted");
            for (const json &flag : value)
            {
                if (isString(flag, "hidden"))
                    node.flags |= Node::hidden;
                else if (isString(flag, "deleted"))
                    node.flags |= Node::deleted;
                else
                    return fail("\"flg\" is a list of hidden and deleted");
            }
        }
        else if (key == "msh")
        {
            if (!isDrawable || !value.is_string())
                return fail("\"msh\" is a drawable's, and a string");
            mesh = &value.get_ref<const std::string &>();
        }
        else if (key == "drw")
        {
            if (!isDrawable || !whole(value, drawable::INDEX_MASK, drawableIndex))
                return fail("\"drw\" is a drawable's, and a whole number from 0 to 65535");
        }
        else if (key == "ref")
        {
            if (!isInstance || !value.is_string())
                return fail("\"ref\" is an instance's, and a string");
            prefab = &value.get_ref<const std::string &>();
        }
        else if (key == "val")
        {
            if (!isCustom || !whole(value, 0xFFFFFFFF, node.content))
                return fail("\"val\" is a custom node's, and a whole number of 32 bits");
        }
        else
        {
            return fail("there is no key \"%s\"", key.c_str());
        }
    }

    if (isDrawable)
    {
        if (mesh == nullptr)
            return fail("a drawable needs \"msh\"");
        Resolver::Mesh found;
        if (!resolver.findMesh(*mesh, found))
            return fail("there is no mesh named \"%s\"", mesh->c_str());
        if (found.id > (drawable::MESH_MASK >> drawable::INDEX_BITS))
            return fail("mesh \"%s\" has an index over 16 bits", mesh->c_str());
        drawable::setDrawable(node, found.id, drawableIndex);
        if (!bounded)
            node.bound = found.bound;
    }
    if (isInstance)
    {
        if (prefab == nullptr)
            return fail("an instance needs \"ref\"");
        const uint32_t *index = findPrefab(*prefab);
        if (index == nullptr)
        {
            return fail(
                "there is no prefab named \"%s\"%s", prefab->c_str(),
                &nodes == &scene.m_prefabNodes ? " that ends before this node" : "");
        }
        // TODO: the instance's content word is not designed yet [t005]. For now
        // it is the prefab node's index, which only Scene::prefab() reads.
        node.content = *index;
    }
    return true;
}

const uint32_t *Scene::Loader::findPrefab(std::string_view name) const
{
    for (const auto &prefab : prefabs)
        if (prefab.first == name)
            return &prefab.second;
    return nullptr;
}

// The sphere round a prefab node and all that is drawn with it, in the space parent takes it to.
geo::Sphere Scene::Loader::prefabSphere(
    const Node &node,
    const Transform &parent) const
{
    const Transform world = parent * node.transform;
    geo::Sphere sphere = world * node.bound;
    if (node.type == Node::Type::instance)
        sphere = geo::Sphere::merge(sphere, prefabSphere(scene.m_prefabNodes[node.content], world));
    for (const Node *child = node.child(); child != nullptr; child = child->sibling())
        sphere = geo::Sphere::merge(sphere, prefabSphere(*child, world));
    return sphere;
}

// Takes a static node, and all below it, from its parent's space to the world's, and makes its
// sphere enclose all below it. Returns that sphere, which is none if there is nothing to enclose.
geo::Sphere Scene::Loader::bake(
    Node &node,
    const Transform &parent)
{
    node.transform = parent * node.transform;
    geo::Sphere sphere = node.transform * node.bound;
    if (node.type == Node::Type::instance)
        sphere = geo::Sphere::merge(sphere, prefabSphere(scene.m_prefabNodes[node.content], node.transform));
    for (Node *child = node.child(); child != nullptr; child = child->sibling())
        sphere = geo::Sphere::merge(sphere, bake(*child, node.transform));

    node.bound = sphere.radius < 0.0f ? geo::Sphere{} : sphere;
    return sphere;
}

Scene::Scene(uint32_t dynamicBudget)
    : m_dynamicBudget(dynamicBudget)
{
    EG_ASSERT(dynamicBudget >= 1);
    m_dynamicNodes.reserve(dynamicBudget);
    clear();
    // Node is over-aligned: this is the allocator's aligned operator new at work.
    EG_ASSERT(reinterpret_cast<uintptr_t>(m_dynamicNodes.data()) % alignof(Node) == 0);
}

// Back to the three roots. The dynamic tree's memory stays where it is.
void Scene::clear()
{
    m_staticNodes = std::vector<Node>(1);
    m_prefabNodes = std::vector<Node>(1);
    m_dynamicNodes.clear();
    m_dynamicNodes.emplace_back();
    m_dynamicCount = 1;
    m_dynamicFree = 0;
}

bool Scene::load(
    std::string_view text,
    Resolver &resolver)
{
    clear();
    m_error.clear();
    Loader loader{*this, resolver};

    // The third argument makes a syntax error a discarded value where it would have thrown.
    const json file = json::parse(text, nullptr, false);
    bool good = true;
    if (file.is_discarded())
        good = loader.fail("the text is not JSON");
    else if (!file.is_object())
        good = loader.fail("the file is an object of \"static\", \"dynamic\" and \"prefab\"");
    for (auto item = file.begin(); good && item != file.end(); ++item)
        if (item.key() != "static" && item.key() != "dynamic" && item.key() != "prefab")
            good = loader.fail("there is no key \"%s\"", item.key().c_str());

    // The prefabs first: the other two trees name them.
    good = good && loader.tree(file, "prefab", m_prefabNodes) && loader.tree(file, "static", m_staticNodes) &&
           loader.tree(file, "dynamic", m_dynamicNodes);
    if (!good)
    {
        clear();
        return false;
    }

    loader.bake(m_staticNodes.front(), Transform{});
    m_dynamicCount = static_cast<uint32_t>(m_dynamicNodes.size());
    return true;
}

const Node &Scene::prefab(const Node &instance) const
{
    EG_ASSERT(instance.type == Node::Type::instance && instance.content < m_prefabNodes.size());
    return m_prefabNodes[instance.content];
}

bool Scene::isDynamic(const Node &node) const
{
    return &node >= m_dynamicNodes.data() && &node < m_dynamicNodes.data() + m_dynamicNodes.size();
}

Node *Scene::add(
    Node &parent,
    const Node &node)
{
    EG_ASSERT(isDynamic(parent) && !(parent.flags & Node::deleted));

    // A place that was swept, or else the next of the array.
    Node *place = nullptr;
    if (m_dynamicFree != 0)
    {
        place = &m_dynamicNodes[m_dynamicFree];
        m_dynamicFree = place->nextSibling != 0 ? m_dynamicFree + place->nextSibling : 0;
    }
    else if (m_dynamicNodes.size() < m_dynamicBudget)
    {
        place = &m_dynamicNodes.emplace_back();
    }
    else
    {
        return nullptr;
    }

    const Node *first = parent.child();
    *place = node;
    place->flags &= static_cast<uint8_t>(~Node::deleted);
    place->firstChild = 0;
    place->nextSibling = first != nullptr ? static_cast<int32_t>(first - place) : 0;
    parent.firstChild = static_cast<int32_t>(place - &parent);
    ++m_dynamicCount;
    return place;
}

void Scene::remove(Node &node)
{
    EG_ASSERT(isDynamic(node) && &node != &dynamicRoot());
    node.flags |= Node::deleted;
}

void Scene::sweep() { sweepChildren(dynamicRoot()); }

// Unlinks the removed children of a node, and so on down through the children that stay.
void Scene::sweepChildren(Node &parent)
{
    Node *previous = nullptr;
    for (Node *child = parent.child(); child != nullptr;)
    {
        Node *next = child->sibling();
        if (child->flags & Node::deleted)
        {
            if (previous != nullptr)
                previous->nextSibling = next != nullptr ? static_cast<int32_t>(next - previous) : 0;
            else
                parent.firstChild = next != nullptr ? static_cast<int32_t>(next - &parent) : 0;
            release(*child);
        }
        else
        {
            sweepChildren(*child);
            previous = child;
        }
        child = next;
    }
}

// Puts the places of a node, and of all below it, on the list of free ones, which runs through
// nextSibling from m_dynamicFree.
void Scene::release(Node &node)
{
    for (Node *child = node.child(); child != nullptr;)
    {
        Node *next = child->sibling();
        release(*child);
        child = next;
    }

    const uint32_t index = static_cast<uint32_t>(&node - m_dynamicNodes.data());
    node = Node{};
    node.flags = Node::deleted;
    node.nextSibling = m_dynamicFree != 0 ? static_cast<int32_t>(m_dynamicFree - index) : 0;
    m_dynamicFree = index;
    --m_dynamicCount;
}

} // namespace eg::scene
