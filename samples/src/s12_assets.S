// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// The texture s12_water embeds: the .etx file the Godot project exported, as it is. The Makefile
// passes its path as SKY_ETX. The label is 128-byte aligned so the DMAC reads the packet in whole
// slices; endgame/graphics/include/graphics/texture.h reads the header.

#define STRINGIFY_(x) #x
#define STRINGIFY(x) STRINGIFY_(x)

        .section .rodata
        .balign 128
        .globl sky_etx
sky_etx:
        .incbin STRINGIFY(SKY_ETX)
        .globl sky_etx_end
sky_etx_end:
