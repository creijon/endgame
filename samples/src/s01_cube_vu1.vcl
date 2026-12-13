; Copyright (c) 2026 Jon Creighton
; SPDX-License-Identifier: AFL-3.0
;
; s01_cube_vu1: transforms the resident cube and XGKICKs it to the GS.
;
; VCL source: openvcl allocates the registers, pairs the upper and lower instructions, schedules
; them around the latencies and inserts the WAITQ, the branch delay slot and the E bit. make runs
; it (openvcl -o ... this file) and dvp-as assembles the .vsm it writes into the build directory.
;
; The vertices are resident in groups of four with their positions swizzled: one qword holds the
; four x values, the next the four y values and the third the four z values. The loop body handles
; a whole group. Each vertex's transform reads its own lane of the three qwords through the
; broadcast field (lane x for the first vertex of the group, y for the second, and so on) and
; produces an ordinary [x y z w] result, so the output needs no transpose. The point of the layout
; is the perspective divide: DIV takes 7 cycles, its Q result is not interlocked and the FDIV unit
; takes one DIV at a time, so one vertex per iteration leaves the loop waiting on Q with nothing
; else to do. With four vertices in flight, each DIV is issued while the other vertices are still
; being transformed or converted, and the FDIV unit's 28 cycles per group run under the group's
; 32 upper instructions. The loop is 55 words and, by openvcl's cost report, 61 cycles per group of
; four, where the one-vertex loop it replaced took 36 cycles per vertex:
;   openvcl --cost --cost-loop groupLoop=9 <build dir>/s01_cube_vu1_prog.vsm
; (the report itself says 58 and 64: it counts a block as far as the next label, and with no label
; after the loop that takes in the three words that follow it)
;
; VU Mem layout (qwords), shared with s01_cube.cpp:
;   TOP+0..3    the matrix for this frame, one column per qword (UNPACKed with FLG=1, so it
;               lands in whichever of the two buffers at 0 and 8 the VIF is filling)
;   16..78      9 groups of 4 vertices, 7 qwords each: [x0 x1 x2 x3] [y0 y1 y2 y3] [z0 z1 z2 z3]
;               then the four colours (r g b 128) as floats, one qword per vertex
;   79          GIFtag: NLOOP 36, EOP, PRE, PRIM Gouraud triangle, NREG 2 = RGBAQ XYZ2
;   80..151     output: 36 x (RGBAQ, XYZ2) in PACKED format, written here then kicked

        .syntax new
        .name cube_vu1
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

; The loads and stores address from the group pointers with offsets, and the pointers advance once
; per group at the end: with (ptr++) forms every access would wait for the one before it to bump
; the pointer, and openvcl keeps them in that order.
groupLoop:
        lq      xs, 0(vertexPtr)
        lq      ys, 1(vertexPtr)
        lq      zs, 2(vertexPtr)
        lq      colour0, 3(vertexPtr)
        lq      colour1, 4(vertexPtr)
        lq      colour2, 5(vertexPtr)
        lq      colour3, 6(vertexPtr)

        ; Vertex n of the group is lane n of xs, ys and zs: the usual column-times-component
        ; chain, with the component broadcast from that lane.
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

        ; The perspective divides, one per vertex, each one's Q consumed before the next lands.
        ; Multiplying all four fields leaves w = w/w, within rounding of 1.0, which FTOI0 below
        ; turns into 0 or 1: either way bit 15 of the XYZ2's fourth word (ADC) is clear, so no
        ; instruction is spent zeroing w.
        div     q, vf00[w], screen0[w]
        mul     screen0, screen0, q
        div     q, vf00[w], screen1[w]
        mul     screen1, screen1, q
        div     q, vf00[w], screen2[w]
        mul     screen2, screen2, q
        div     q, vf00[w], screen3[w]
        mul     screen3, screen3, q

        ftoi4.xy screen0, screen0           ; 12.4 fixed point for X, Y
        ftoi0.zw screen0, screen0           ; Z as an integer, and w to 0 or 1 as above
        ftoi4.xy screen1, screen1
        ftoi0.zw screen1, screen1
        ftoi4.xy screen2, screen2
        ftoi0.zw screen2, screen2
        ftoi4.xy screen3, screen3
        ftoi0.zw screen3, screen3

        ftoi0   colourInt0, colour0
        ftoi0   colourInt1, colour1
        ftoi0   colourInt2, colour2
        ftoi0   colourInt3, colour3

        sq      colourInt0, 0(outputPtr)
        sq      screen0, 1(outputPtr)
        sq      colourInt1, 2(outputPtr)
        sq      screen1, 3(outputPtr)
        sq      colourInt2, 4(outputPtr)
        sq      screen2, 5(outputPtr)
        sq      colourInt3, 6(outputPtr)
        sq      screen3, 7(outputPtr)

        iaddiu  vertexPtr, vertexPtr, 7
        iaddiu  outputPtr, outputPtr, 8
        isubiu  groupsLeft, groupsLeft, 1
        ibne    groupsLeft, vi00, groupLoop

        --barrier
        xgkick  kickAddress

        --exit
        --endexit
