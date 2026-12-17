// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// eg::app::Config ([t102]): a configuration file's text into the struct, what loadConfig() says of
// a text that is wrong, and the file the samples are built with, whose path is the argument. Built
// for the host by `make test`, with exceptions off as on the EE: the last line is
// "test_config: N checks, M failures".

#include "app/config.h"
#include "core/debug.h"

#include <cstdio>
#include <cstdlib>
#include <string>

using namespace eg;
using namespace eg::app;
using eg::graphics::VideoStandard;

// On the EE this is egCore's.
[[noreturn]] void eg::fail(
    const char *file,
    int line,
    const char *what)
{
    std::printf("EG_ASSERT failed: %s at %s:%d\n", what, file, line);
    std::abort();
}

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

bool is(
    const Config &config,
    VideoStandard standard,
    uint32_t width,
    uint32_t depthBits)
{
    return config.display.standard == standard && config.display.width == width &&
           config.display.depthBits == depthBits;
}

void testDefaults()
{
    // The ticket's default: PAL, 640 wide, a 32-bit Z buffer.
    CHECK(is(Config{}, VideoStandard::pal, 640, 32));

    // Any key may be left out, the whole "display" object among them.
    Config config;
    std::string error = "old";
    CHECK(loadConfig("{}", config, error));
    CHECK(error.empty());
    CHECK(is(config, VideoStandard::pal, 640, 32));
    CHECK(loadConfig(R"({"display": {}})", config, error));
    CHECK(is(config, VideoStandard::pal, 640, 32));
    CHECK(loadConfig(R"({"display": {"standard": "ntsc"}})", config, error));
    CHECK(is(config, VideoStandard::ntsc, 640, 32));

    // A key left out keeps the value the Config came with, which need not be the default.
    CHECK(loadConfig(R"({"display": {"width": 512}})", config, error));
    CHECK(is(config, VideoStandard::ntsc, 512, 32));
}

void testValues()
{
    struct Case
    {
        const char *text;
        VideoStandard standard;
        uint32_t width;
        uint32_t depthBits;
    };
    static const Case cases[] = {
        {R"({"display": {"standard": "pal", "width": 640, "depthBits": 32}})", VideoStandard::pal, 640, 32},
        {R"({"display": {"standard": "ntsc", "width": 640, "depthBits": 32}})", VideoStandard::ntsc, 640, 32},
        {R"({"display": {"standard": "pal", "width": 512, "depthBits": 16}})", VideoStandard::pal, 512, 16},
        {R"({"display": {"standard": "ntsc", "width": 512, "depthBits": 16}})", VideoStandard::ntsc, 512, 16},
        {R"({"display": {"depthBits": 16, "width": 640, "standard": "ntsc"}})", VideoStandard::ntsc, 640, 16},
    };
    for (const Case &c : cases)
    {
        Config config;
        std::string error;
        CHECK(loadConfig(c.text, config, error));
        CHECK(is(config, c.standard, c.width, c.depthBits));
        CHECK(graphics::valid(config.display));
        // And the call a program starts with reads the same.
        CHECK(is(loadConfig(c.text), c.standard, c.width, c.depthBits));
    }
}

void testErrors()
{
    struct Case
    {
        const char *text;
        const char *error;
    };
    static const Case cases[] = {
        {"", "the text is not JSON"},
        {R"({"display": )", "the text is not JSON"},
        {R"({"display": {"width": 640,}})", "the text is not JSON"},
        {"[]", "the file is an object of \"display\""},
        {"640", "the file is an object of \"display\""},
        {R"({"video": {}})", "there is no key \"video\""},
        {R"({"display": "pal"})", "\"display\" is an object of \"standard\", \"width\" and \"depthBits\""},
        {R"({"display": [640, 512]})", "\"display\" is an object of \"standard\", \"width\" and \"depthBits\""},
        {R"({"display": {"standard": "secam"}})", "\"standard\" is \"pal\" or \"ntsc\""},
        {R"({"display": {"standard": "PAL"}})", "\"standard\" is \"pal\" or \"ntsc\""},
        {R"({"display": {"standard": 50}})", "\"standard\" is \"pal\" or \"ntsc\""},
        {R"({"display": {"width": 320}})", "\"width\" is 640 or 512"},
        {R"({"display": {"width": "640"}})", "\"width\" is 640 or 512"},
        {R"({"display": {"width": 640.0}})", "\"width\" is 640 or 512"},
        {R"({"display": {"width": -640}})", "\"width\" is 640 or 512"},
        {R"({"display": {"depthBits": 24}})", "\"depthBits\" is 32 or 16"},
        {R"({"display": {"depthBits": true}})", "\"depthBits\" is 32 or 16"},
        {R"({"display": {"depthBits": 4294967312}})", "\"depthBits\" is 32 or 16"}, // 16 + 2^32
        {R"({"display": {"height": 448}})", "\"display\" has no key \"height\""},
    };
    for (const Case &c : cases)
    {
        // A text that is wrong says what is wrong and leaves the Config as it was, even where a
        // key before the wrong one was right.
        Config config;
        config.display = {VideoStandard::ntsc, 512, 16};
        std::string error;
        CHECK(!loadConfig(c.text, config, error));
        if (error != c.error)
            std::printf("  \"%s\" gave: %s\n", c.text, error.c_str());
        CHECK(error == c.error);
        CHECK(is(config, VideoStandard::ntsc, 512, 16));
    }

    Config config;
    std::string error;
    CHECK(!loadConfig(R"({"display": {"standard": "ntsc", "width": 512, "depthBits": 8}})", config, error));
    CHECK(is(config, VideoStandard::pal, 640, 32));
}

// The file the samples are built with: it reads, and it sets every key.
void testFile(const char *path)
{
    std::FILE *file = std::fopen(path, "rb");
    CHECK(file != nullptr);
    if (file == nullptr)
        return;
    std::string text;
    char buffer[256];
    for (size_t read; (read = std::fread(buffer, 1, sizeof buffer, file)) > 0;)
        text.append(buffer, read);
    std::fclose(file);

    Config config;
    std::string error;
    CHECK(loadConfig(text, config, error));
    if (!error.empty())
        std::printf("  %s: %s\n", path, error.c_str());
    CHECK(graphics::valid(config.display));
    for (const char *key : {"\"standard\"", "\"width\"", "\"depthBits\""})
        CHECK(text.find(key) != std::string::npos);
}

} // namespace

int main(
    int argc,
    char **argv)
{
    testDefaults();
    testValues();
    testErrors();
    if (argc > 1)
        testFile(argv[1]);
    std::printf("test_config: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
