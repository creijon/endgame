// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// What s05_chessboard embeds: the chess scene's .esc file and the .ems files of the seven meshes
// it names, as the Godot project exported them. The Makefile passes the folder they are in as
// ASSETS. The scene is JSON text, which eg::scene::Scene reads. The frames' DMA chains call the
// chain inside each mesh where it lies, so a mesh has to start on a 16-byte boundary; it gets the
// textures' 128. endgame/graphics/include/graphics/mesh.h reads the header.

#define STRINGIFY_(x) #x
#define STRINGIFY(x) STRINGIFY_(x)
#define ASSET(file) STRINGIFY(ASSETS/file)

        .section .rodata
        .balign 16
        .globl chess_esc
chess_esc:
        .incbin ASSET(chess.esc)
        .globl chess_esc_end
chess_esc_end:

        .balign 128
        .globl chessboard_ems
chessboard_ems:
        .incbin ASSET(chessboard.ems)

        .balign 128
        .globl pawn_ems
pawn_ems:
        .incbin ASSET(pawn.ems)

        .balign 128
        .globl rook_ems
rook_ems:
        .incbin ASSET(rook.ems)

        .balign 128
        .globl knight_ems
knight_ems:
        .incbin ASSET(knight.ems)

        .balign 128
        .globl bishop_ems
bishop_ems:
        .incbin ASSET(bishop.ems)

        .balign 128
        .globl queen_ems
queen_ems:
        .incbin ASSET(queen.ems)

        .balign 128
        .globl king_ems
king_ems:
        .incbin ASSET(king.ems)
