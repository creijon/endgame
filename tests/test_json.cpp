// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// nlohmann/json as the EE build uses it: exceptions off, where the library calls std::abort()
// anywhere it would have thrown. This checks the calls that report an error some other way, the
// ones a loader of configuration files should keep to. Built for the host by `make test`, with
// exceptions off as on the EE, and as ee_json.elf by `make test-ee` for PCSX2 or a console.

#include <nlohmann/json.hpp>

#include <cstdint>
#include <cstdio>
#include <string>

using json = nlohmann::json;

namespace {

int failures = 0;

#define CHECK(condition)                                                              \
    do                                                                                \
    {                                                                                 \
        if (!(condition))                                                             \
        {                                                                             \
            std::printf("%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #condition); \
            ++failures;                                                               \
        }                                                                             \
    } while (0)

const char *const SCENE = R"({
    "name": "bunny",
    "mesh": "stanford-bunny.vum",
    "packetVertices": 128,
    "scale": 0.25,
    "position": [0.0, -1.5, 4.0],
    "lit": true,
    "seed": 1234567890123,
    "textures": [{"file": "uvmapping.gst", "page": 480}]
})";

void testParse()
{
    // The third argument turns the exception a syntax error would throw into a discarded value.
    const json scene = json::parse(SCENE, nullptr, false);
    CHECK(!scene.is_discarded());
    CHECK(scene.is_object());
    CHECK(scene.value("name", std::string()) == "bunny");
    CHECK(scene.value("packetVertices", 0) == 128);
    CHECK(scene.value("scale", 0.0f) == 0.25f);
    CHECK(scene.value("lit", false));
    CHECK(scene.value("seed", INT64_C(0)) == INT64_C(1234567890123));

    // find() and the is_ tests come before any operator[] or get<>(), which abort on the wrong type.
    const auto position = scene.find("position");
    CHECK(position != scene.end() && position->is_array() && position->size() == 3);
    if (position != scene.end() && position->is_array() && position->size() == 3)
    {
        CHECK((*position)[1].is_number());
        CHECK((*position)[1].get<float>() == -1.5f);
    }

    const auto textures = scene.find("textures");
    CHECK(textures != scene.end() && textures->is_array() && textures->size() == 1);
    if (textures != scene.end() && textures->is_array() && !textures->empty())
    {
        const json &texture = textures->front();
        CHECK(texture.is_object());
        CHECK(texture.value("file", std::string()) == "uvmapping.gst");
        CHECK(texture.value("page", -1) == 480);
    }
}

void testErrors()
{
    CHECK(json::parse(R"({"name": "bunny", )", nullptr, false).is_discarded());
    CHECK(json::parse("", nullptr, false).is_discarded());
    CHECK(!json::accept("[1, 2,]"));
    CHECK(json::accept("[1, 2]"));

    // A missing key takes the default. value() still aborts when the key is there with a type
    // that does not convert, or when it is called on something that is not an object.
    const json scene = json::parse(R"({"name": "bunny", "page": "480"})", nullptr, false);
    CHECK(scene.value("packetVertices", 64) == 64);
    CHECK(!scene.contains("mesh"));
    CHECK(scene.contains("page") && !scene["page"].is_number());
}

void testWrite()
{
    json out;
    out["name"] = "bunny";
    out["position"] = {0.0, -1.5, 4.0};
    out["page"] = 480;
    const std::string text = out.dump();
    CHECK(text == R"({"name":"bunny","page":480,"position":[0.0,-1.5,4.0]})");
    CHECK(json::parse(text, nullptr, false) == out);
}

} // namespace

int main()
{
    testParse();
    testErrors();
    testWrite();
    if (failures != 0)
    {
        std::printf("test_json: %d FAILED\n", failures);
        return 1;
    }
    std::printf("test_json: all passed\n");
    return 0;
}
