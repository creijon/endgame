// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// Loads a .esc file as the engine does, with eg::scene::Scene, and prints what the scene then
// holds, as JSON: tests/test_godot_scene.py compares that with the Godot scene the file was
// exported from. Built for the host by `make test`, with exceptions off as on the EE.
//
//     esc_dump scene.esc [dynamic budget]
//
// Each tree is a list of nodes, a parent before its children, each with the place of its parent in
// the list. Any mesh name is taken: a mesh's sphere is the unit sphere, so a static drawable's
// sphere is its place and scale in the world. The exit status is 1, after the loader's message,
// for a file the loader refuses.

#include "scene/scene.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace eg;
using namespace eg::geo;
using namespace eg::scene;

// On the EE this is egCore's.
[[noreturn]] void eg::fail(
    const char *file,
    int line,
    const char *what)
{
    std::fprintf(stderr, "EG_ASSERT failed: %s at %s:%d\n", what, file, line);
    std::abort();
}

namespace {

// Every name is a mesh, numbered by first use.
class Meshes : public Resolver
{
public:
    bool findMesh(
        std::string_view name,
        Mesh &mesh) override
    {
        uint32_t id = 0;
        while (id < names.size() && names[id] != name)
            ++id;
        if (id == names.size())
            names.emplace_back(name);
        mesh.id = id;
        mesh.bound = Sphere{{}, 1.0f};
        return true;
    }

    std::vector<std::string> names{};
};

const char *typeName(Node::Type type)
{
    switch (type)
    {
    case Node::Type::empty: return "empty";
    case Node::Type::drawable: return "drawable";
    case Node::Type::instance: return "instance";
    default: return "custom";
    }
}

struct Printer
{
    const Scene &scene;
    const Meshes &meshes;
    int count = 0;

    void node(
        const Node &node,
        int parent)
    {
        const int index = count++;
        std::printf("%s\n  {\"parent\": %d, \"type\": \"%s\"", index == 0 ? "" : ",", parent, typeName(node.type));
        if (node.type == Node::Type::drawable)
        {
            std::printf(
                ", \"mesh\": \"%s\", \"drawable\": %u", meshes.names[drawable::mesh(node)].c_str(),
                unsigned(drawable::index(node)));
        }
        if (node.type == Node::Type::instance)
            std::printf(", \"prefab\": %d", int(&scene.prefab(node) - scene.prefabNodes().data()));
        std::printf(", \"dispatch\": %u, \"flags\": %u", unsigned(node.dispatchMask), unsigned(node.flags));
        const Transform &t = node.transform;
        std::printf(
            ", \"pos\": [%.9g, %.9g, %.9g], \"scl\": %.9g, \"rot\": [%.9g, %.9g, %.9g, %.9g]", t.position.x,
            t.position.y, t.position.z, t.scale, t.orientation.x, t.orientation.y, t.orientation.z, t.orientation.w);
        std::printf(
            ", \"bound\": [%.9g, %.9g, %.9g, %.9g]}", node.bound.center.x, node.bound.center.y, node.bound.center.z,
            node.bound.radius);
        for (const Node *child = node.child(); child != nullptr; child = child->sibling())
            this->node(*child, index);
    }

    void tree(
        const char *name,
        const Node &root,
        const char *after)
    {
        count = 0;
        std::printf("\"%s\": [", name);
        node(root, -1);
        std::printf("\n ]%s\n", after);
    }
};

} // namespace

int main(
    int argc,
    char **argv)
{
    if (argc < 2 || argc > 3)
    {
        std::fprintf(stderr, "usage: esc_dump scene.esc [dynamic budget]\n");
        return 1;
    }
    std::FILE *file = std::fopen(argv[1], "rb");
    if (file == nullptr)
    {
        std::fprintf(stderr, "esc_dump: %s: cannot be opened\n", argv[1]);
        return 1;
    }
    std::string text;
    char buffer[4096];
    for (size_t got; (got = std::fread(buffer, 1, sizeof buffer, file)) > 0;)
        text.append(buffer, got);
    std::fclose(file);

    Meshes meshes;
    Scene scene(argc == 3 ? uint32_t(std::strtoul(argv[2], nullptr, 10)) : Scene::DEFAULT_DYNAMIC_BUDGET);
    if (!scene.load(text, meshes))
    {
        std::fprintf(stderr, "esc_dump: %s: %s\n", argv[1], scene.error());
        return 1;
    }

    Printer printer{scene, meshes};
    std::printf("{\n");
    printer.tree("static", scene.staticNodes()[0], ",");
    printer.tree("dynamic", scene.dynamicRoot(), ",");
    printer.tree("prefab", scene.prefabNodes()[0], ",");
    std::printf("\"meshes\": [");
    for (size_t i = 0; i < meshes.names.size(); ++i)
        std::printf("%s\"%s\"", i == 0 ? "" : ", ", meshes.names[i].c_str());
    std::printf("]\n}\n");
    return 0;
}
