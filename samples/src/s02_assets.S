// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// The mesh s02_clipping embeds: the checkerboard's .vum file as the Godot project exported it.
// The Makefile passes its path as CHECKERBOARD_VUM. The frames' DMA chains call the chain inside it
// where it lies, so the file has to start on a 16-byte boundary; it gets the textures' 128.
// endgame/graphics/include/eg/graphics/mesh.h reads the header.

#define STRINGIFY_(x) #x
#define STRINGIFY(x) STRINGIFY_(x)

        .section .rodata
        .balign 128
        .globl checkerboard_vum
checkerboard_vum:
        .incbin STRINGIFY(CHECKERBOARD_VUM)
        .globl checkerboard_vum_end
checkerboard_vum_end:
