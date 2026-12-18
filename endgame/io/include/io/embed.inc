// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// Assembler macros that link files into an ELF for eg::io::EmbeddedFiles (io/files.h). In a .S
// file, which the compiler preprocesses:
//         eg_embed_begin
//         eg_embed chess.esc, /path/to/chess.esc
//         eg_embed pawn.ems, /path/to/pawn.ems
//         eg_embed_end
// - The name is what EmbeddedFiles::read() finds it by. Neither argument takes quotes.
// - A file starts on a 128-byte boundary: DMA reads a mesh's chain where it lies.
// - The table is three words a file: name, start, end. One table to an ELF.

        .macro eg_embed_begin
        .pushsection .rodata.eg_embedded_files, "a"
        .balign 4
        .globl eg_embedded_files
eg_embedded_files:
        .popsection
        .endm

        .macro eg_embed name, path
        .pushsection .rodata, "a"
        .balign 128
.Leg_start\@:
        .incbin "\path"
.Leg_end\@:
.Leg_name\@:
        .asciz "\name"
        .popsection
        .pushsection .rodata.eg_embedded_files, "a"
        .word .Leg_name\@, .Leg_start\@, .Leg_end\@
        .popsection
        .endm

        .macro eg_embed_end
        .pushsection .rodata.eg_embedded_files, "a"
        .globl eg_embedded_files_end
eg_embedded_files_end:
        .popsection
        .endm
