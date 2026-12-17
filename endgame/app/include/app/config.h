// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#pragma once

#include "graphics/gs_layout.h"

#include <string>
#include <string_view>

namespace eg::app {

// What an application starts with ([t102]), as a JSON file sets it:
//
//     {
//         "display": {
//             "standard": "pal",
//             "width": 640,
//             "depthBits": 32
//         }
//     }
//
//   standard    "pal" or "ntsc": 640x512 at 50 Hz, or 640x480 at 60 Hz
//   width       640 or 512: the width of the frame buffers and the Z buffer, in pixels
//   depthBits   32 or 16: the Z buffer's depth
//
// Any key may be left out, and then has the value it has here.
struct Config final
{
    graphics::DisplayConfig display;
};

// Reads a Config from JSON text. False if the text is wrong: error then says what, and config is
// as it was.
bool loadConfig(
    std::string_view text,
    Config &config,
    std::string &error);

// The same for a program's start: a text that is wrong is printed with what is wrong in it, and
// the program stops.
Config loadConfig(std::string_view text);

} // namespace eg::app
