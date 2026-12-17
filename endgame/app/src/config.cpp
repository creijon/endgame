// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "app/config.h"

#include "core/debug.h"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <cstdio>

namespace eg::app {

using json = nlohmann::json;

namespace {

// The json library is built without exceptions and aborts where it would have thrown, so every
// value's type is tested before it is read (tests/test_json.cpp).

bool isString(
    const json &value,
    const char *text)
{
    return value.is_string() && value.get_ref<const std::string &>() == text;
}

// One of two whole numbers.
bool either(
    const json &value,
    uint32_t first,
    uint32_t second,
    uint32_t &out)
{
    if (!value.is_number_unsigned())
        return false;
    const uint64_t number = value.get<uint64_t>();
    if (number != first && number != second)
        return false;
    out = static_cast<uint32_t>(number);
    return true;
}

bool fail(
    std::string &error,
    const char *message)
{
    error = message;
    return false;
}

bool readDisplay(
    const json &source,
    graphics::DisplayConfig &display,
    std::string &error)
{
    if (!source.is_object())
        return fail(error, "\"display\" is an object of \"standard\", \"width\" and \"depthBits\"");
    for (auto item = source.begin(); item != source.end(); ++item)
    {
        const std::string &key = item.key();
        const json &value = item.value();
        if (key == "standard")
        {
            if (isString(value, "pal"))
                display.standard = graphics::VideoStandard::pal;
            else if (isString(value, "ntsc"))
                display.standard = graphics::VideoStandard::ntsc;
            else
                return fail(error, "\"standard\" is \"pal\" or \"ntsc\"");
        }
        else if (key == "width")
        {
            if (!either(value, 640, 512, display.width))
                return fail(error, "\"width\" is 640 or 512");
        }
        else if (key == "depthBits")
        {
            if (!either(value, 32, 16, display.depthBits))
                return fail(error, "\"depthBits\" is 32 or 16");
        }
        else
        {
            error = "\"display\" has no key \"" + key + "\"";
            return false;
        }
    }
    return true;
}

} // namespace

bool loadConfig(
    std::string_view text,
    Config &config,
    std::string &error)
{
    error.clear();

    // The third argument makes a syntax error a discarded value where it would have thrown.
    const json file = json::parse(text, nullptr, false);
    if (file.is_discarded())
        return fail(error, "the text is not JSON");
    if (!file.is_object())
        return fail(error, "the file is an object of \"display\"");

    Config read = config;
    for (auto item = file.begin(); item != file.end(); ++item)
    {
        if (item.key() == "display")
        {
            if (!readDisplay(item.value(), read.display, error))
                return false;
        }
        else
        {
            error = "there is no key \"" + item.key() + "\"";
            return false;
        }
    }
    config = read;
    return true;
}

Config loadConfig(std::string_view text)
{
    Config config;
    std::string error;
    if (!loadConfig(text, config, error))
    {
        std::printf("config: %s\n", error.c_str());
        EG_ASSERT(!"the configuration file is wrong");
    }
    return config;
}

} // namespace eg::app
