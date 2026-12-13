; Copyright (c) 2026 Jon Creighton
; SPDX-License-Identifier: AFL-3.0
;
; s03_textured_cube_vu1: transforms the resident textured cube and XGKICKs it to the GS.
;
; The s01_cube_vu1 loop with texture coordinates: the groups of four hold the swizzled positions
; and then one (s, t, 1, 0) qword per vertex instead of the colours, and every vertex's
; perspective divide now feeds two multiplies: the position, and the texture coordinates, which
; become (s/w, t/w, 1/w) for the GS to interpolate (GS p.60). The output packet is ST, RGBAQ, XYZ2
; per vertex; the RGBAQ qwords are white, put there once at upload, and the loop writes only the ST
; and XYZ2 qwords around them.
;
; VU Mem layout (qwords), shared with s03_textured_cube.cpp:
;   TOP+0..3    the matrix for this frame, one column per qword (UNPACKed with FLG=1)
;   16..78      9 groups of 4 vertices, 7 qwords each: [x0 x1 x2 x3] [y0 y1 y2 y3] [z0 z1 z2 z3]
;               then (s t 1 0) per vertex
;   79          GIFtag: NLOOP 36, EOP, PRE, PRIM textured triangle, NREG 3 = ST RGBAQ XYZ2
;   80..187     output: 36 x (ST, XYZ2 with RGBAQ between them), written here then kicked

        .syntax new
        .name textured_cube_vu1
        .vu
        .init_vf_all
        .init_vi_all

        --enter
        --endenter

        xtop    matrixBase
        lq      column0, 0(matrixBase)
        lq      column1, 1(matrixBase)
        lq      column2, 2(matrixBase)
        lq      column3, 3(matrixBase)

        iaddiu  vertexPtr, vi00, 16
        iaddiu  outputPtr, vi00, 80
        iaddiu  kickAddress, vi00, 79
        iaddiu  groupsLeft, vi00, 9

groupLoop:
        lq      xs, 0(vertexPtr)
        lq      ys, 1(vertexPtr)
        lq      zs, 2(vertexPtr)
        lq      st0, 3(vertexPtr)
        lq      st1, 4(vertexPtr)
        lq      st2, 5(vertexPtr)
        lq      st3, 6(vertexPtr)

        mul     acc, column0, xs[x]
        madd    acc, column1, ys[x]
        madd    acc, column2, zs[x]
        madd    screen0, column3, vf00[w]

        mul     acc, column0, xs[y]
        madd    acc, column1, ys[y]
        madd    acc, column2, zs[y]
        madd    screen1, column3, vf00[w]

        mul     acc, column0, xs[z]
        madd    acc, column1, ys[z]
        madd    acc, column2, zs[z]
        madd    screen2, column3, vf00[w]

        mul     acc, column0, xs[w]
        madd    acc, column1, ys[w]
        madd    acc, column2, zs[w]
        madd    screen3, column3, vf00[w]

        ; One divide per vertex; each Q is read twice, for the position and for (s, t, 1), before
        ; the next lands. The position's w becomes w/w, which FTOI0 turns into 0 or 1 so the
        ; XYZ2's ADC bit stays clear.
        div     q, vf00[w], screen0[w]
        mul     screen0, screen0, q
        mul     stq0, st0, q
        div     q, vf00[w], screen1[w]
        mul     screen1, screen1, q
        mul     stq1, st1, q
        div     q, vf00[w], screen2[w]
        mul     screen2, screen2, q
        mul     stq2, st2, q
        div     q, vf00[w], screen3[w]
        mul     screen3, screen3, q
        mul     stq3, st3, q

        ftoi4.xy screen0, screen0           ; 12.4 fixed point for X, Y
        ftoi0.zw screen0, screen0           ; Z as an integer, w to 0 or 1
        ftoi4.xy screen1, screen1
        ftoi0.zw screen1, screen1
        ftoi4.xy screen2, screen2
        ftoi0.zw screen2, screen2
        ftoi4.xy screen3, screen3
        ftoi0.zw screen3, screen3

        sq      stq0, 0(outputPtr)
        sq      screen0, 2(outputPtr)
        sq      stq1, 3(outputPtr)
        sq      screen1, 5(outputPtr)
        sq      stq2, 6(outputPtr)
        sq      screen2, 8(outputPtr)
        sq      stq3, 9(outputPtr)
        sq      screen3, 11(outputPtr)

        iaddiu  vertexPtr, vertexPtr, 7
        iaddiu  outputPtr, outputPtr, 12
        isubiu  groupsLeft, groupsLeft, 1
        ibne    groupsLeft, vi00, groupLoop

        --barrier
        xgkick  kickAddress

        --exit
        --endexit
