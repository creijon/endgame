// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// The files s04_bunny reads (io/embed.inc): the scene, and the bunny's mesh, as the Godot project
// exported them. The Makefile passes the folder they are in as ASSETS.

#include "io/embed.inc"

#define STRINGIFY_(x) #x
#define STRINGIFY(x) STRINGIFY_(x)
#define ASSET(file) STRINGIFY(ASSETS/file)

        eg_embed_begin
        eg_embed bunny.esc, ASSET(bunny.esc)
        eg_embed stanford-bunny.ems, ASSET(stanford-bunny.ems)
        eg_embed_end
