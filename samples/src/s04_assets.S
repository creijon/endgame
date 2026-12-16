// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// The mesh s04_bunny embeds: the .ems file the Godot project exported, as it is. The Makefile
// passes its path as BUNNY_EMS. The frames' DMA chains call the chain inside it where it lies, so
// the file has to start on a 16-byte boundary; it gets the textures' 128.
// endgame/graphics/include/graphics/mesh.h reads the header.

#define STRINGIFY_(x) #x
#define STRINGIFY(x) STRINGIFY_(x)

        .section .rodata
        .balign 128
        .globl stanford_bunny_ems
stanford_bunny_ems:
        .incbin STRINGIFY(BUNNY_EMS)
        .globl stanford_bunny_vum_end
stanford_bunny_vum_end:
