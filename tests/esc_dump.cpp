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
// sphere is its place and scale in the world. Any material is taken too, and printed as the
// loader gave it. The exit status is 1, after the loader's message, for a file the loader refuses.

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

// Every name is a mesh, numbered by first use, and every material is made, numbered in the
// file's order.
class Tables : public Resolver
{
public:
    struct Made
    {
        std::string name;
        std::string shader;
        std::string texture;
        Material material;
    };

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

    bool addMaterial(
        const Material &material,
        uint32_t &id) override
    {
        id = uint32_t(materials.size());
        materials.push_back(
            {std::string(material.name), std::string(material.shader), std::string(material.texture), material});
        return true;
    }

    // A material's name, or null for an instance's "none".
    void printName(uint32_t material) const
    {
        if (material == NO_MATERIAL)
            std::printf("null");
        else
            std::printf("\"%s\"", materials[material].name.c_str());
    }

    std::vector<std::string> names{};
    std::vector<Made> materials{};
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
    const Tables &tables;
    int count = 0;

    void node(
        const Node &node,
        int parent)
    {
        const int index = count++;
        std::printf("%s\n  {\"parent\": %d, \"type\": \"%s\"", index == 0 ? "" : ",", parent, typeName(node.type));
        if (node.type == Node::Type::drawable)
        {
            std::printf(", \"mesh\": \"%s\", \"material\": ", tables.names[drawable::mesh(node)].c_str());
            tables.printName(drawable::material(node));
        }
        if (node.type == Node::Type::instance)
        {
            std::printf(", \"prefab\": %d, \"material\": ", int(&scene.prefab(node) - scene.prefabNodes().data()));
            tables.printName(instance::material(node));
        }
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

    Tables tables;
    Scene scene(argc == 3 ? uint32_t(std::strtoul(argv[2], nullptr, 10)) : Scene::DEFAULT_DYNAMIC_BUDGET);
    if (!scene.load(text, tables))
    {
        std::fprintf(stderr, "esc_dump: %s: %s\n", argv[1], scene.error());
        return 1;
    }

    Printer printer{scene, tables};
    std::printf("{\n");
    printer.tree("static", scene.staticNodes()[0], ",");
    printer.tree("dynamic", scene.dynamicRoot(), ",");
    printer.tree("prefab", scene.prefabNodes()[0], ",");
    std::printf("\"meshes\": [");
    for (size_t i = 0; i < tables.names.size(); ++i)
        std::printf("%s\"%s\"", i == 0 ? "" : ", ", tables.names[i].c_str());
    std::printf("],\n\"materials\": [");
    for (size_t i = 0; i < tables.materials.size(); ++i)
    {
        const Tables::Made &made = tables.materials[i];
        const Resolver::Material &m = made.material;
        std::printf(
            "%s\n  {\"name\": \"%s\", \"shader\": \"%s\", \"texture\": \"%s\", \"diffuse\": [%.9g, %.9g, %.9g]",
            i == 0 ? "" : ",", made.name.c_str(), made.shader.c_str(), made.texture.c_str(), m.diffuse[0], m.diffuse[1],
            m.diffuse[2]);
        std::printf(
            ", \"specularPower\": %.9g, \"fresnelFalloff\": %.9g, \"custom\": [", m.specularPower, m.fresnelFalloff);
        for (int p = 0; p < 8; ++p)
            std::printf(
                "%s[%.9g, %.9g, %.9g, %.9g]", p == 0 ? "" : ", ", m.custom[p][0], m.custom[p][1], m.custom[p][2],
                m.custom[p][3]);
        std::printf("]}");
    }
    std::printf("%s]\n}\n", tables.materials.empty() ? "" : "\n ");
    return 0;
}
