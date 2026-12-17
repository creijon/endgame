// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// The configuration every sample starts with: a JSON file, as it is. The Makefile passes its path
// as CONFIG_JSON, which is samples/config/app.json unless make is given CONFIG. config.h reads it.

#define STRINGIFY_(x) #x
#define STRINGIFY(x) STRINGIFY_(x)

        .section .rodata
        .balign 16
        .globl sample_config_json
sample_config_json:
        .incbin STRINGIFY(CONFIG_JSON)
        .globl sample_config_json_end
sample_config_json_end:
