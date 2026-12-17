// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// The configuration every sample starts with ([t102]): the video standard, and how the GS's memory
// is laid out. It is samples/config/app.json, which config.S embeds in the ELF and this reads when
// the sample starts; app/config.h says what the file may hold. `make CONFIG=<file>` embeds another.

#pragma once

#include "app/config.h"

#include <string_view>

extern "C" {
extern const char sample_config_json[];
extern const char sample_config_json_end[];
}

inline eg::app::Config sampleConfig()
{
    return eg::app::loadConfig(
        std::string_view(sample_config_json, (size_t)(sample_config_json_end - sample_config_json)));
}
