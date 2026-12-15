// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// The texture s03_textured_cube embeds: the .gst file the Godot project exported, as it is. The
// Makefile passes its path as UVMAPPING_GST. The label is 128-byte aligned so the DMAC reads the
// packet in whole slices; endgame/graphics/include/eg/graphics/texture.h reads the header.

#define STRINGIFY_(x) #x
#define STRINGIFY(x) STRINGIFY_(x)

        .section .rodata
        .balign 128
        .globl uvmapping_gst
uvmapping_gst:
        .incbin STRINGIFY(UVMAPPING_GST)
        .globl uvmapping_gst_end
uvmapping_gst_end:
