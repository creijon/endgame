// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// eg::scene::Scene: a .esc file's text into the three trees, the static tree's bake, the dynamic
// tree's add, remove and sweep, walk(), and what load() says of a file that is wrong. Built for
// the host by `make test`, with exceptions off as on the EE, and as ee_scene.elf by `make test-ee`
// for PCSX2 or a console: the last line is "test_scene: N checks, M failures".

#include "scene/scene.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <span>
#include <string>
#include <utility>

using namespace eg;
using namespace eg::geo;
using namespace eg::scene;

#ifndef _EE
// On the EE this is egCore's.
[[noreturn]] void eg::fail(
    const char *file,
    int line,
    const char *what)
{
    std::printf("EG_ASSERT failed: %s at %s:%d\n", what, file, line);
    std::abort();
}
#endif

namespace {

int checks = 0;
int failures = 0;

#define CHECK(condition)                                                              \
    do                                                                                \
    {                                                                                 \
        ++checks;                                                                     \
        if (!(condition))                                                             \
        {                                                                             \
            std::printf("%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #condition); \
            ++failures;                                                               \
        }                                                                             \
    } while (0)

bool near(
    float a,
    float b)
{
    return std::fabs(a - b) < 1e-4f;
}

bool near(
    const Vec3 &a,
    float x,
    float y,
    float z)
{
    return near(a.x, x) && near(a.y, y) && near(a.z, z);
}

// The mesh table a scene's file names: two meshes with spheres, and one whose index is too big.
class Meshes : public Resolver
{
public:
    bool findMesh(
        std::string_view name,
        Mesh &mesh) override
    {
        if (name == "crate")
            mesh = {5, {{0.0f, 0.5f, 0.0f}, 1.0f}};
        else if (name == "post")
            mesh = {9, {{0.0f, 2.0f, 0.0f}, 2.0f}};
        else if (name == "huge")
            mesh = {70000, {{}, 1.0f}};
        else
            return false;
        return true;
    }
};

const char *const SCENE = R"({
    "prefab": {
        "chl": [
            { "nme": "lamp", "typ": "drawable", "msh": "post", "dsp": 2,
              "chl": [
                { "nme": "bulb", "typ": "drawable", "msh": "crate", "drw": 7, "pos": [0, 4, 0], "scl": 0.25 }
              ] },
            { "nme": "pair",
              "chl": [
                { "typ": "instance", "ref": "lamp", "pos": [-3, 0, 0] },
                { "typ": "instance", "ref": "lamp", "pos": [3, 0, 0] }
              ] }
        ]
    },
    "static": {
        "pos": [10, 0, 0],
        "chl": [
            { "nme": "stack", "pos": [4, 0, -2.5], "rot": [0, 0.7071068, 0, 0.7071068], "scl": 2,
              "chl": [
                { "typ": "drawable", "msh": "crate", "drw": 3, "dsp": 1 },
                { "typ": "drawable", "msh": "crate", "drw": 4, "dsp": 1,
                  "pos": [1, 1, 0], "scl": 0.5, "flg": ["hidden"] }
              ] },
            { "typ": "instance", "ref": "lamp", "pos": [0, 0, 20] },
            { "typ": "custom03", "val": 4000000000, "bnd": [0, 0, 0, 1.5] },
            { "nme": "nothing" }
        ]
    },
    "dynamic": {
        "chl": [
            { "nme": "player", "typ": "drawable", "msh": "crate", "pos": [1, 2, 3], "scl": 3,
              "rot": [0.0, 0.3827, 0.0, 0.9239] }
        ]
    }
})";

// Every child's sphere inside its parent's, all the way down.
bool enclosed(const Node &node)
{
    for (const Node *child = node.child(); child != nullptr; child = child->sibling())
    {
        if (child->bound.radius < 0.0f)
            continue; // nothing there, and so nothing below it either
        const Vec3 between = child->bound.center - node.bound.center;
        if (std::sqrt(dot(between, between)) + child->bound.radius > node.bound.radius + 1e-4f)
            return false;
        if (!enclosed(*child))
            return false;
    }
    return true;
}

void testEmpty()
{
    Scene scene;
    CHECK(scene.staticNodes().size() == 1 && scene.prefabNodes().size() == 1);
    CHECK(scene.dynamicCount() == 1);
    CHECK(scene.dynamicBudget() == Scene::DEFAULT_DYNAMIC_BUDGET);
    CHECK(scene.dynamicRoot().child() == nullptr);
    CHECK(scene.staticNodes()[0].type == Node::Type::empty);
    CHECK(scene.staticNodes()[0].bound.radius == Sphere::NO_BOUND && scene.dynamicRoot().bound.radius < 0.0f);
    CHECK(scene.error()[0] == '\0');

    // Node is 64-byte aligned, and so its arrays must be: the allocator has to honour it.
    CHECK(reinterpret_cast<uintptr_t>(&scene.dynamicRoot()) % 64 == 0);
    CHECK(reinterpret_cast<uintptr_t>(scene.staticNodes().data()) % 64 == 0);
    CHECK(reinterpret_cast<uintptr_t>(scene.prefabNodes().data()) % 64 == 0);

    // A file with nothing in it is the same scene.
    Meshes meshes;
    CHECK(scene.load("{}", meshes));
    CHECK(scene.staticNodes().size() == 1 && scene.prefabNodes().size() == 1 && scene.dynamicCount() == 1);
}

void testLoadStatic()
{
    Meshes meshes;
    Scene scene;
    const bool loaded = scene.load(SCENE, meshes);
    CHECK(loaded);
    if (!loaded)
    {
        std::printf("%s\n", scene.error());
        return;
    }

    // Depth first: the root, the stack and its two crates, the instance, the custom node, nothing.
    const std::span<const Node> nodes = std::as_const(scene).staticNodes();
    CHECK(nodes.size() == 7);
    if (nodes.size() != 7)
        return;
    CHECK(nodes[0].firstChild == 1 && nodes[0].nextSibling == 0);
    CHECK(nodes[1].firstChild == 1 && nodes[1].nextSibling == 3);
    CHECK(nodes[2].firstChild == 0 && nodes[2].nextSibling == 1);
    CHECK(nodes[3].firstChild == 0 && nodes[3].nextSibling == 0);
    CHECK(nodes[4].firstChild == 0 && nodes[4].nextSibling == 1);
    CHECK(nodes[5].firstChild == 0 && nodes[5].nextSibling == 1);
    CHECK(nodes[6].firstChild == 0 && nodes[6].nextSibling == 0);
    CHECK(reinterpret_cast<uintptr_t>(nodes.data()) % 64 == 0);

    // The node's own fields.
    CHECK(nodes[1].type == Node::Type::empty && nodes[1].content == 0);
    CHECK(nodes[2].type == Node::Type::drawable && nodes[2].content == 0x00050003u);
    CHECK(nodes[2].dispatchMask == 1 && nodes[2].flags == 0);
    CHECK(nodes[3].type == Node::Type::drawable && drawable::mesh(nodes[3]) == 5 && drawable::index(nodes[3]) == 4);
    CHECK(nodes[3].flags == Node::hidden);
    CHECK(nodes[4].type == Node::Type::instance);
    CHECK(&scene.prefab(nodes[4]) == &scene.prefabNodes()[1]);
    CHECK(nodes[5].type == Node::Type::custom03 && nodes[5].content == 4000000000u);
    CHECK(nodes[6].type == Node::Type::empty);

    // Baked: every transform is the world's. The stack is turned a quarter about y, which takes
    // x to -z, and is twice the size, so its second crate's (1, 1, 0) is (0, 2, -2) from it.
    CHECK(near(nodes[0].transform.position, 10.0f, 0.0f, 0.0f));
    CHECK(near(nodes[1].transform.position, 14.0f, 0.0f, -2.5f) && near(nodes[1].transform.scale, 2.0f));
    CHECK(near(nodes[2].transform.position, 14.0f, 0.0f, -2.5f) && near(nodes[2].transform.scale, 2.0f));
    CHECK(near(nodes[3].transform.position, 14.0f, 2.0f, -4.5f) && near(nodes[3].transform.scale, 1.0f));
    CHECK(near(nodes[3].transform.orientation.y, 0.7071068f) && near(nodes[3].transform.orientation.w, 0.7071068f));
    CHECK(near(nodes[3].transform.direction({1.0f, 0.0f, 0.0f}), 0.0f, 0.0f, -1.0f));
    CHECK(near(nodes[4].transform.position, 10.0f, 0.0f, 20.0f));

    // The spheres are the world's too. A crate's is its mesh's, (0, 0.5, 0) radius 1, placed.
    CHECK(near(nodes[2].bound.center, 14.0f, 1.0f, -2.5f) && near(nodes[2].bound.radius, 2.0f));
    CHECK(near(nodes[3].bound.center, 14.0f, 2.5f, -4.5f) && near(nodes[3].bound.radius, 1.0f));
    // The instance's is round the prefab it draws: the post, radius 2 about (0, 2, 0), and the
    // bulb, a quarter-size crate on top, reaching 4.375 up. Together 0 to 4.375.
    CHECK(near(nodes[4].bound.center, 10.0f, 2.1875f, 20.0f) && near(nodes[4].bound.radius, 2.1875f));
    // "bnd" is used as given, and a node with nothing to enclose has no sphere.
    CHECK(near(nodes[5].bound.center, 10.0f, 0.0f, 0.0f) && near(nodes[5].bound.radius, 1.5f));
    CHECK(nodes[6].bound.radius == Sphere::NO_BOUND);
    // And each encloses all below it. The stack has no sphere of its own, so its is its crates'.
    CHECK(enclosed(nodes[0]));
    // The figures are worked out apart from this code, by the same rule: the smallest sphere
    // round two, a child at a time.
    CHECK(near(nodes[1].bound.center, 14.0f, 1.45f, -3.1f) && near(nodes[1].bound.radius, 2.75f));
    CHECK(
        std::fabs(nodes[0].bound.center.x - 12.04796f) < 1e-3f &&
        std::fabs(nodes[0].bound.center.y - 1.80991f) < 1e-3f);
    CHECK(
        std::fabs(nodes[0].bound.center.z - 8.17301f) < 1e-3f && std::fabs(nodes[0].bound.radius - 14.19643f) < 1e-3f);
}

void testLoadPrefabAndDynamic()
{
    Meshes meshes;
    Scene scene(16);
    CHECK(scene.load(SCENE, meshes));

    // The prefab tree keeps its local transforms and each node's own sphere.
    const std::span<const Node> prefabs = scene.prefabNodes();
    CHECK(prefabs.size() == 6);
    if (prefabs.size() != 6)
        return;
    CHECK(prefabs[1].type == Node::Type::drawable && drawable::mesh(prefabs[1]) == 9 && prefabs[1].dispatchMask == 2);
    CHECK(prefabs[1].firstChild == 1 && prefabs[1].nextSibling == 2);
    CHECK(near(prefabs[1].bound.center, 0.0f, 2.0f, 0.0f) && near(prefabs[1].bound.radius, 2.0f));
    CHECK(drawable::mesh(prefabs[2]) == 5 && drawable::index(prefabs[2]) == 7);
    CHECK(near(prefabs[2].transform.position, 0.0f, 4.0f, 0.0f) && near(prefabs[2].transform.scale, 0.25f));
    CHECK(near(prefabs[2].bound.center, 0.0f, 0.5f, 0.0f) && near(prefabs[2].bound.radius, 1.0f));
    CHECK(prefabs[3].type == Node::Type::empty && prefabs[3].bound.radius == Sphere::NO_BOUND);
    CHECK(prefabs[4].type == Node::Type::instance && &scene.prefab(prefabs[4]) == &prefabs[1]);
    CHECK(prefabs[5].type == Node::Type::instance && &scene.prefab(prefabs[5]) == &prefabs[1]);
    CHECK(near(prefabs[5].transform.position, 3.0f, 0.0f, 0.0f));

    // A prefab is walked from wherever an instance puts it.
    Transform at;
    at.position = {100.0f, 0.0f, 0.0f};
    at.scale = 2.0f;
    int visited = 0;
    bool placed = true;
    walk(prefabs[3], at, [&](const Node &node, const Transform &world) {
        const float x = &node == &prefabs[3] ? 100.0f : &node == &prefabs[4] ? 94.0f : 106.0f;
        placed = placed && near(world.position, x, 0.0f, 0.0f) && near(world.scale, 2.0f);
        ++visited;
        return true;
    });
    CHECK(visited == 3 && placed);

    // The dynamic tree is local as well: the file's nodes, within the budget.
    CHECK(scene.dynamicBudget() == 16 && scene.dynamicCount() == 2);
    const Node *player = scene.dynamicRoot().child();
    CHECK(player != nullptr && player->sibling() == nullptr && player->child() == nullptr);
    if (player == nullptr)
        return;
    CHECK(player->type == Node::Type::drawable && drawable::mesh(*player) == 5);
    CHECK(near(player->transform.position, 1.0f, 2.0f, 3.0f) && near(player->transform.scale, 3.0f));
    CHECK(near(player->bound.center, 0.0f, 0.5f, 0.0f) && near(player->bound.radius, 1.0f));
    // "rot" comes back to unit length: the file's four digits are a little off it.
    const Quat &q = player->transform.orientation;
    CHECK(near(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w, 1.0f) && std::fabs(q.y - 0.3827f) < 1e-3f);

    // Loading again replaces everything; the dynamic tree's memory stays where it was.
    const Node *root = &scene.dynamicRoot();
    CHECK(scene.load(R"({"static": {"chl": [{}, {}]}})", meshes));
    CHECK(scene.staticNodes().size() == 3 && scene.prefabNodes().size() == 1 && scene.dynamicCount() == 1);
    CHECK(&scene.dynamicRoot() == root && scene.dynamicRoot().child() == nullptr);
}

// The nodes walk() reaches from the dynamic root, in order, as the letters in their content.
std::string walked(Scene &scene)
{
    std::string order;
    walk(scene.dynamicRoot(), Transform{}, [&](Node &node, const Transform &) {
        order += &node == &scene.dynamicRoot() ? '/' : static_cast<char>(node.content);
        return true;
    });
    return order;
}

Node lettered(char letter)
{
    Node node;
    node.type = Node::Type::custom00;
    node.content = static_cast<uint32_t>(letter);
    return node;
}

void testDynamic()
{
    Scene scene(8);
    Node &root = scene.dynamicRoot();
    CHECK(walked(scene) == "/");

    // A new node is its parent's first child, and a parent comes before its children.
    Node *a = scene.add(root, lettered('a'));
    Node *b = scene.add(root, lettered('b'));
    Node *c = scene.add(root, lettered('c'));
    CHECK(a != nullptr && b != nullptr && c != nullptr);
    Node *d = scene.add(*a, lettered('d'));
    Node *e = scene.add(*a, lettered('e'));
    Node *f = scene.add(*d, lettered('f'));
    CHECK(walked(scene) == "/cbaedf");
    CHECK(scene.dynamicCount() == 7);
    CHECK(root.child() == c && c->sibling() == b && b->sibling() == a && a->sibling() == nullptr);
    CHECK(a->child() == e && e->sibling() == d && d->child() == f);

    // The copy takes the node's own fields and none of its links, nor a removal.
    Node linked = lettered('g');
    linked.firstChild = 5;
    linked.nextSibling = -3;
    linked.flags = Node::hidden | Node::deleted;
    linked.dispatchMask = 0x8001;
    linked.transform.position = {1.0f, 2.0f, 3.0f};
    Node *g = scene.add(*b, linked);
    CHECK(g != nullptr && g->child() == nullptr && g->sibling() == nullptr);
    CHECK(g->flags == Node::hidden && g->dispatchMask == 0x8001 && near(g->transform.position, 1.0f, 2.0f, 3.0f));
    CHECK(walked(scene) == "/cbgaedf");

    // The budget is the budget.
    CHECK(scene.dynamicCount() == 8 && scene.dynamicBudget() == 8);
    CHECK(scene.add(root, lettered('x')) == nullptr);
    CHECK(scene.dynamicCount() == 8);

    // World transforms come down the tree: a child is placed, scaled and turned by its parents.
    a->transform.position = {1.0f, 0.0f, 0.0f};
    a->transform.scale = 2.0f;
    a->transform.orientation = Quat::axisAngle({0.0f, 1.0f, 0.0f}, 1.5707963f);
    d->transform.position = {1.0f, 1.0f, 0.0f};
    f->transform.position = {0.0f, 0.0f, 1.0f};
    f->transform.scale = 0.5f;
    Vec3 atD{}, atF{};
    float scaleF = 0.0f;
    walk(std::as_const(root), Transform{}, [&](const Node &node, const Transform &world) {
        if (&node == d)
            atD = world.position;
        if (&node == f)
        {
            atF = world.position;
            scaleF = world.scale;
        }
        return true;
    });
    CHECK(near(atD, 1.0f, 2.0f, -2.0f));                       // (1, 1, 0) doubled and turned: x to -z
    CHECK(near(atF, 3.0f, 2.0f, -2.0f) && near(scaleF, 1.0f)); // (0, 0, 1) doubled and turned: z to x

    // A visit that returns false keeps the walk out of that node's children only.
    std::string order;
    walk(root, Transform{}, [&](Node &node, const Transform &) {
        order += &node == &root ? '/' : static_cast<char>(node.content);
        return &node != a;
    });
    CHECK(order == "/cbga");

    // Removing takes the node and all below it out of the walk at once, and nothing else.
    scene.remove(*a);
    CHECK(walked(scene) == "/cbg");
    CHECK(scene.dynamicCount() == 8);
    CHECK(scene.add(root, lettered('x')) == nullptr);
    CHECK(a->content == 'a' && d->content == 'd'); // still there to read until the sweep

    // The sweep gives back the four places, and add() uses them again before any other.
    scene.sweep();
    CHECK(scene.dynamicCount() == 4);
    CHECK(walked(scene) == "/cbg");
    CHECK(b->sibling() == nullptr);
    Node *reused[4];
    for (int i = 0; i < 4; ++i)
        reused[i] = scene.add(*c, lettered(static_cast<char>('h' + i)));
    CHECK(scene.add(root, lettered('x')) == nullptr && scene.dynamicCount() == 8);
    for (Node *old : {a, d, e, f})
    {
        bool again = false;
        for (Node *now : reused)
            again = again || now == old;
        CHECK(again);
    }
    CHECK(walked(scene) == "/ckjihbg");

    // A first child, a middle one and a last one removed, and a removed node inside a removed one.
    scene.remove(*reused[3]); // k, c's first
    scene.remove(*reused[1]); // i, in the middle
    scene.remove(*g);
    scene.remove(*b); // with g already removed below it
    CHECK(walked(scene) == "/cjh");
    scene.sweep();
    CHECK(walked(scene) == "/cjh" && scene.dynamicCount() == 4);
    CHECK(root.child() == c && c->sibling() == nullptr);
    CHECK(c->child() == reused[2] && reused[2]->sibling() == reused[0] && reused[0]->sibling() == nullptr);

    // A sweep with nothing removed changes nothing, and the places are all usable again.
    scene.sweep();
    CHECK(walked(scene) == "/cjh" && scene.dynamicCount() == 4);
    int added = 0;
    while (scene.add(root, lettered('z')) != nullptr)
        ++added;
    CHECK(added == 4 && scene.dynamicCount() == 8);
    CHECK(walked(scene) == "/zzzzcjh");

    // Everything removed: the root alone, with the whole budget back.
    for (Node *child = root.child(); child != nullptr; child = child->sibling())
        scene.remove(*child);
    scene.sweep();
    CHECK(walked(scene) == "/" && scene.dynamicCount() == 1 && root.child() == nullptr);
    added = 0;
    while (scene.add(root, lettered('y')) != nullptr)
        ++added;
    CHECK(added == 7);
}

// A tree of the most levels walk() takes, as a file and as added nodes.
void testDepth()
{
    Meshes meshes;
    const auto nested = [](int levels) {
        std::string text = R"({"dynamic": )";
        for (int i = 0; i < levels; ++i)
            text += i + 1 < levels ? R"({"pos": [1, 0, 0], "chl": [)" : R"({"pos": [1, 0, 0]})";
        for (int i = 0; i + 1 < levels; ++i)
            text += "]}";
        return text + "}";
    };

    Scene scene(64);
    CHECK(scene.load(nested(MAX_DEPTH), meshes));
    CHECK(scene.dynamicCount() == static_cast<uint32_t>(MAX_DEPTH));
    int visited = 0;
    float furthest = 0.0f;
    walk(scene.dynamicRoot(), Transform{}, [&](const Node &, const Transform &world) {
        ++visited;
        furthest = world.position.x;
        return true;
    });
    CHECK(visited == MAX_DEPTH && near(furthest, static_cast<float>(MAX_DEPTH)));

    CHECK(!scene.load(nested(MAX_DEPTH + 1), meshes));
    CHECK(std::strstr(scene.error(), "deeper than 32 levels") != nullptr);
}

void testErrors()
{
    Meshes meshes;
    Scene scene(4);

    // Each file is wrong in one way; the message has to say which, and where.
    const struct
    {
        const char *text;
        const char *message;
    } WRONG[] = {
        {"", "not JSON"},
        {R"({"static": {"pos": [1, 2, 3]})", "not JSON"},
        {"[]", "the file is an object"},
        {R"({"statik": {}})", "there is no key \"statik\""},
        {R"({"static": []})", "static: a node is an object"},
        {R"({"static": {"name": "x"}})", "static: there is no key \"name\""},
        {R"({"static": {"chl": {}}})", "static: \"chl\" is a list"},
        {R"({"static": {"chl": [{}, 7]}})", "static/[1]: a node is an object"},
        {R"({"static": {"typ": "camera"}})", "\"typ\" is one of"},
        {R"({"static": {"typ": 1}})", "\"typ\" is one of"},
        {R"({"static": {"nme": 5}})", "\"nme\" is a string"},
        {R"({"static": {"pos": [1, 2]}})", "\"pos\" is 3 numbers"},
        {R"({"static": {"pos": [1, 2, "3"]}})", "\"pos\" is 3 numbers"},
        {R"({"static": {"scl": 0}})", "\"scl\" is a number above 0"},
        {R"({"static": {"scl": "2"}})", "\"scl\" is a number above 0"},
        {R"({"static": {"rot": [0, 0, 1]}})", "\"rot\" is 4 numbers"},
        {R"({"static": {"rot": [0, 0, 0, 2]}})", "\"rot\" is not of unit length"},
        {R"({"static": {"bnd": [0, 0, 0, -1]}})", "\"bnd\" is 4 numbers"},
        {R"({"static": {"dsp": 65536}})", "\"dsp\" is a whole number"},
        {R"({"static": {"dsp": -1}})", "\"dsp\" is a whole number"},
        {R"({"static": {"dsp": 1.5}})", "\"dsp\" is a whole number"},
        {R"({"static": {"flg": ["gone"]}})", "\"flg\" is a list"},
        {R"({"static": {"flg": "hidden"}})", "\"flg\" is a list"},
        {R"({"static": {"chl": [{"typ": "drawable"}]}})", "static/[0]: a drawable needs \"msh\""},
        {R"({"static": {"chl": [{"nme": "a", "chl": [{"nme": "b", "typ": "drawable", "msh": "nope"}]}]}})",
         "static/a/b: there is no mesh named \"nope\""},
        {R"({"static": {"typ": "drawable", "msh": "huge"}})", "index over 16 bits"},
        {R"({"static": {"typ": "drawable", "msh": "crate", "drw": 70000}})", "\"drw\" is a drawable's"},
        {R"({"static": {"msh": "crate"}})", "\"msh\" is a drawable's"},
        {R"({"static": {"drw": 1}})", "\"drw\" is a drawable's"},
        {R"({"static": {"val": 1}})", "\"val\" is a custom node's"},
        {R"({"static": {"typ": "custom00", "val": 4294967296}})", "\"val\" is a custom node's"},
        {R"({"static": {"ref": "lamp"}})", "\"ref\" is an instance's"},
        {R"({"static": {"typ": "instance"}})", "an instance needs \"ref\""},
        {R"({"static": {"typ": "instance", "ref": "lamp"}})", "static: there is no prefab named \"lamp\""},
        {R"({"dynamic": {"chl": [{"typ": "instance", "ref": "lamp"}]}, "static": {"nme": "lamp"}})",
         "dynamic/[0]: there is no prefab named \"lamp\""},
        // A prefab cannot draw itself, or one that is not finished.
        {R"({"prefab": {"chl": [{"nme": "all", "chl": [{"typ": "instance", "ref": "all"}]}]}})",
         "prefab/all/[0]: there is no prefab named \"all\" that ends before this node"},
        {R"({"prefab": {"chl": [{"typ": "instance", "ref": "late"}, {"nme": "late"}]}})",
         "there is no prefab named \"late\" that ends before this node"},
        {R"({"prefab": {"chl": [{"nme": "a"}, {"chl": [{"nme": "a"}]}]}})", "there are two prefab nodes named \"a\""},
        {R"({"dynamic": {"chl": [{}, {}, {}, {}]}})", "dynamic: 5 nodes, and the budget is 4"},
    };
    for (const auto &wrong : WRONG)
    {
        const bool loaded = scene.load(wrong.text, meshes);
        const bool said = std::strstr(scene.error(), wrong.message) != nullptr;
        CHECK(!loaded && said);
        if (loaded || !said)
            std::printf("  for %s\n  said \"%s\", wanted \"%s\"\n", wrong.text, scene.error(), wrong.message);
        // And the scene is left empty, not half loaded.
        CHECK(scene.staticNodes().size() == 1 && scene.prefabNodes().size() == 1 && scene.dynamicCount() == 1);
    }

    // The budget counts the root, so four nodes fit; and a good load clears the message.
    CHECK(scene.load(R"({"dynamic": {"chl": [{}, {}, {}]}})", meshes));
    CHECK(scene.dynamicCount() == 4 && scene.error()[0] == '\0');
    CHECK(scene.add(scene.dynamicRoot(), Node{}) == nullptr);

    // A prefab may draw one that ended before it, and the same name is free in the other trees.
    CHECK(scene.load(
        R"({"prefab": {"chl": [{"nme": "a"}, {"nme": "b", "chl": [{"typ": "instance", "ref": "a"}]}]},
            "static": {"nme": "a", "chl": [{"nme": "a", "typ": "instance", "ref": "b"}]}})",
        meshes));
    CHECK(&scene.prefab(scene.prefab(std::as_const(scene).staticNodes()[1]).child()[0]) == &scene.prefabNodes()[1]);
}

} // namespace

int main()
{
    testEmpty();
    testLoadStatic();
    testLoadPrefabAndDynamic();
    testDynamic();
    testDepth();
    testErrors();
    std::printf("test_scene: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
