// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// The files s02_clipping reads (io/embed.inc): the scene, and the checkerboard's mesh, as the Godot
// project exported them. The Makefile passes the folder they are in as ASSETS.

#include "io/embed.inc"

#define STRINGIFY_(x) #x
#define STRINGIFY(x) STRINGIFY_(x)
#define ASSET(file) STRINGIFY(ASSETS/file)

        eg_embed_begin
        eg_embed clipping.esc, ASSET(clipping.esc)
        eg_embed checkerboard.ems, ASSET(checkerboard.ems)
        eg_embed_end
