// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// The files s05_chessboard reads (io/embed.inc): the chess scene and the seven meshes it names, as
// the Godot project exported them. The Makefile passes the folder they are in as ASSETS.

#include "io/embed.inc"

#define STRINGIFY_(x) #x
#define STRINGIFY(x) STRINGIFY_(x)
#define ASSET(file) STRINGIFY(ASSETS/file)

        eg_embed_begin
        eg_embed chess.esc, ASSET(chess.esc)
        eg_embed chessboard.ems, ASSET(chessboard.ems)
        eg_embed pawn.ems, ASSET(pawn.ems)
        eg_embed rook.ems, ASSET(rook.ems)
        eg_embed knight.ems, ASSET(knight.ems)
        eg_embed bishop.ems, ASSET(bishop.ems)
        eg_embed queen.ems, ASSET(queen.ems)
        eg_embed king.ems, ASSET(king.ems)
        eg_embed_end
