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
    // The file's materials and their indices in the material table, for "mat".
    std::vector<std::pair<std::string_view, uint32_t>> materials{};
    // The node being read, as the names or numbers on the way down to it, for error().
    std::string where{};

    bool fail(
        const char *format,
        ...)
        __attribute__((format(
            printf,
            2,
            3)));
    bool materialTable(const json &file);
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
    const uint32_t *findMaterial(std::string_view name) const;
    geo::Sphere prefabSphere(
        const Node &node,
        const Transform &parent) const;
    uint32_t flatCount(const Node &node) const;
    bool flatten(
        const Node &node,
        const Transform &parent,
        uint32_t material,
        uint8_t flags,
        int depth,
        uint32_t &index,
        uint32_t &last);
    bool bake(const std::vector<Node> &source);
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

// The file's materials: each is made by the resolver and its name kept for "mat".
bool Scene::Loader::materialTable(const json &file)
{
    where = "material";
    const auto list = file.find("material");
    if (list == file.end())
        return true;
    if (!list->is_array())
        return fail("\"material\" is a list of materials");

    uint32_t number = 0;
    for (const json &source : *list)
    {
        where = "material/[" + std::to_string(number++) + "]";
        if (!source.is_object())
            return fail("a material is an object");
        const auto name = source.find("nme");
        if (name == source.end() || !name->is_string())
            return fail("a material needs \"nme\", a string");
        Resolver::Material material;
        material.name = name->get_ref<const std::string &>();
        where = "material/";
        where += material.name;

        for (auto item = source.begin(); item != source.end(); ++item)
        {
            const std::string &key = item.key();
            const json &value = item.value();
            if (key == "nme")
            {
                continue;
            }
            else if (key == "shd")
            {
                if (!value.is_string())
                    return fail("\"shd\" is a string, a shader's name");
                material.shader = value.get_ref<const std::string &>();
            }
            else if (key == "dif")
            {
                if (!numbers(value, material.diffuse, 3))
                    return fail("\"dif\" is 3 numbers, red green blue");
                for (const float channel : material.diffuse)
                    if (!(channel >= 0.0f && channel <= 1.0f))
                        return fail("\"dif\" is from 0 to 1");
            }
            else if (key == "spp")
            {
                if (!value.is_number() || !(value.get<float>() >= 0.0f && value.get<float>() <= 255.0f))
                    return fail("\"spp\" is a number from 0 to 255");
                material.specularPower = value.get<float>();
            }
            else if (key == "frs")
            {
                if (!value.is_number() || !(value.get<float>() >= 0.0f && value.get<float>() <= 1.0f))
                    return fail("\"frs\" is a number from 0 to 1");
                material.fresnelFalloff = value.get<float>();
            }
            else if (key == "tex")
            {
                if (!value.is_string())
                    return fail("\"tex\" is a string, a texture's name");
                material.texture = value.get_ref<const std::string &>();
            }
            else if (key.size() == 2 && key[0] == 'p' && key[1] >= '0' && key[1] <= '7')
            {
                if (!numbers(value, material.custom[key[1] - '0'], 4))
                    return fail("\"%s\" is 4 numbers", key.c_str());
            }
            else
            {
                return fail("there is no key \"%s\"", key.c_str());
            }
        }

        if (findMaterial(material.name) != nullptr)
            return fail("there are two materials of that name");
        uint32_t id = 0;
        if (!resolver.addMaterial(material, id))
            return fail("there is no shader named \"%.*s\"", int(material.shader.size()), material.shader.data());
        if (id >= NO_MATERIAL)
            return fail("its index is over 0xFFFE");
        materials.emplace_back(material.name, id);
    }
    return true;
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
    const std::string *materialName = nullptr;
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
        else if (key == "mat")
        {
            if ((!isDrawable && !isInstance) || !value.is_string())
                return fail("\"mat\" is a drawable's or an instance's, and a string");
            materialName = &value.get_ref<const std::string &>();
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

    // A drawable's own material, or the one an instance gives its prefab's drawables.
    uint32_t material = NO_MATERIAL;
    if (materialName != nullptr)
    {
        const uint32_t *id = findMaterial(*materialName);
        if (id == nullptr)
            return fail("there is no material named \"%s\"", materialName->c_str());
        material = *id;
    }

    if (isDrawable)
    {
        if (mesh == nullptr)
            return fail("a drawable needs \"msh\"");
        if (materialName == nullptr)
            return fail("a drawable needs \"mat\"");
        Resolver::Mesh found;
        if (!resolver.findMesh(*mesh, found))
            return fail("there is no mesh named \"%s\"", mesh->c_str());
        if (found.id > drawable::MESH_MASK)
            return fail("mesh \"%s\" has an index over 16 bits", mesh->c_str());
        drawable::set(node, material, found.id);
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
        if (*index > instance::PREFAB_MASK)
            return fail("prefab \"%s\" has an index over 16 bits", prefab->c_str());
        instance::set(node, material, *index);
        // A dynamic instance's sphere is round its prefab, for the cull to leave it out whole.
        if (!bounded && &nodes == &scene.m_dynamicNodes)
        {
            const geo::Sphere sphere = prefabSphere(scene.m_prefabNodes[*index], Transform{});
            node.bound = sphere.radius < 0.0f ? geo::Sphere{} : sphere;
        }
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

const uint32_t *Scene::Loader::findMaterial(std::string_view name) const
{
    for (const auto &material : materials)
        if (material.first == name)
            return &material.second;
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
        sphere = geo::Sphere::merge(sphere, prefabSphere(scene.m_prefabNodes[instance::prefab(node)], world));
    for (const Node *child = node.child(); child != nullptr; child = child->sibling())
        sphere = geo::Sphere::merge(sphere, prefabSphere(*child, world));
    return sphere;
}

// How many nodes of the static tree a node, and all under it, is flattened into.
uint32_t Scene::Loader::flatCount(const Node &node) const
{
    // An instance is its prefab's node, with that node's children and then its own.
    uint32_t total = node.type == Node::Type::instance ? flatCount(scene.m_prefabNodes[instance::prefab(node)]) : 1;
    for (const Node *child = node.child(); child != nullptr; child = child->sibling())
        total += flatCount(*child);
    return total;
}

// Copies a node of the file's static tree or of the prefab tree, and all under it, into the
// static tree, in world space. index is where it went and last its last child there, or 0.
// - An instance is replaced by its prefab's node: placed by the instance, in the instance's
//   material unless one from further out is in force, and hidden if the instance is.
// - The instance's own children follow the prefab's. They are the scene's: neither applies.
// - A sphere is left as the node's own, in the world: bake() makes it enclose what is below.
bool Scene::Loader::flatten(
    const Node &node,
    const Transform &parent,
    uint32_t material,
    uint8_t flags,
    int depth,
    uint32_t &index,
    uint32_t &last)
{
    if (depth >= MAX_DEPTH)
        return fail("deeper than %d levels, with its instances' prefabs in place", MAX_DEPTH);

    std::vector<Node> &nodes = scene.m_staticNodes;
    const Transform world = parent * node.transform;
    const geo::Sphere sphere = node.bound.radius < 0.0f ? geo::Sphere{} : world * node.bound;
    if (node.type == Node::Type::instance)
    {
        const uint32_t inner = material != NO_MATERIAL ? material : instance::material(node);
        const uint8_t hidden = static_cast<uint8_t>(flags | (node.flags & Node::hidden));
        if (!flatten(scene.m_prefabNodes[instance::prefab(node)], world, inner, hidden, depth, index, last))
            return false;
        nodes[index].bound = geo::Sphere::merge(nodes[index].bound, sphere); // a "bnd" of the instance's
    }
    else
    {
        index = static_cast<uint32_t>(nodes.size());
        last = 0;
        Node &placed = nodes.emplace_back(node);
        placed.transform = world;
        placed.bound = sphere;
        placed.firstChild = 0;
        placed.nextSibling = 0;
        placed.flags |= flags;
        if (node.type == Node::Type::drawable)
            placed.content = drawable::contentUnder(node, material);
    }

    for (const Node *child = node.child(); child != nullptr; child = child->sibling())
    {
        uint32_t at = 0;
        uint32_t below = 0;
        if (!flatten(*child, world, material, flags, depth + 1, at, below))
            return false;
        if (last == 0)
            nodes[index].firstChild = static_cast<int32_t>(at - index);
        else
            nodes[last].nextSibling = static_cast<int32_t>(at - last);
        last = at;
    }
    return true;
}

// Makes the static tree of the file's: flattened into world space, each sphere enclosing all
// below it. A node with nothing to enclose has no sphere.
bool Scene::Loader::bake(const std::vector<Node> &source)
{
    where = "static";
    std::vector<Node> &nodes = scene.m_staticNodes;
    nodes.clear();
    nodes.reserve(flatCount(source.front())); // exactly: the tree never grows
    uint32_t index = 0;
    uint32_t last = 0;
    if (!flatten(source.front(), Transform{}, NO_MATERIAL, 0, 0, index, last))
        return false;

    // A parent is before its children, so backwards every child's sphere is done before its
    // parent takes it in.
    for (size_t i = nodes.size(); i-- > 0;)
    {
        Node &node = nodes[i];
        for (const Node *child = node.child(); child != nullptr; child = child->sibling())
            node.bound = geo::Sphere::merge(node.bound, child->bound);
    }
    return true;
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
        good = loader.fail("the file is an object of \"material\", \"static\", \"dynamic\" and \"prefab\"");
    for (auto item = file.begin(); good && item != file.end(); ++item)
        if (item.key() != "static" && item.key() != "dynamic" && item.key() != "prefab" && item.key() != "material")
            good = loader.fail("there is no key \"%s\"", item.key().c_str());

    // The materials first, which the nodes name, then the prefabs, which the other two trees
    // name. The static tree is read as the file has it and then baked.
    std::vector<Node> source(1);
    good = good && loader.materialTable(file) && loader.tree(file, "prefab", m_prefabNodes) &&
           loader.tree(file, "static", source) && loader.tree(file, "dynamic", m_dynamicNodes) && loader.bake(source);
    if (!good)
    {
        clear();
        return false;
    }

    m_dynamicCount = static_cast<uint32_t>(m_dynamicNodes.size());
    return true;
}

const Node &Scene::prefab(const Node &instance) const
{
    EG_ASSERT(instance.type == Node::Type::instance && instance::prefab(instance) < m_prefabNodes.size());
    return m_prefabNodes[instance::prefab(instance)];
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
