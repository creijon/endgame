; Copyright (c) 2026 Jon Creighton
; SPDX-License-Identifier: AFL-3.0
;
; s12_water_vu1: a strip of water, made here from two qwords ([t012]).
; - The grid's vertices: four Gerstner waves summed.
; - The sky: the view reflected in each vertex's normal, looked up in a paraboloid map.
; - Fresnel: the reflection fades to black where the view is straight down on the water.
; - A triangle with a vertex outside the clip volume is left out, as in s05_chessboard_vu1.vcl.
;
; HOW IT RUNS
; - MSCAL, once a frame: stops at once. It is only where MSCNT goes on from.
; - MSCNT, once a strip: XTOP is the strip's buffer, XITOP its vertex count.
; - No branch is absolute: it runs wherever it is loaded.
;
; VU MEM, in qwords (s12_water_vu1.h has the same list):
;   0        ones
;   1        sine:    sin(2 pi g) = g (x + y g^2 + z g^4 + w g^6), for g from -0.5 to 0.5
;   2        cosine:  cos(2 pi g) = x + y g^2 + z g^4 + w g^6
;   3        numbers: x what a group's x grows by, y 0.5, z half of 1.0's bits as a number,
;            w 1 / the square of the distance at which the normal is flat water's
;   4..12    the waves, a wave a lane:
;     4, 5   turns for a unit of x, of y
;     6      the phase now, in turns, plus 0.5 and a whole number that keeps the sum positive
;     7..9   what cos adds to x and to y, what sin adds to z
;     10..12 the normal, pointing down: what cos adds to its x and y, sin to its z, from -1
;   13       minus the eye: x y z
;   14..17   from the eye's place to clip space, a column a qword
;   18, 19   clip space to GS space: the scale, and the offset that w multiplies (w: 0, and 1)
;   20..22   texture matrix: columns for the reflection's x, its y and the paraboloid's divisor
;   23       fresnel: base = x + y cos; z the power F; w (1 - F) times 1.0's bits as a number
;   24       tint: r g b a in GS units, which the Fresnel term multiplies
;   25       GIFtag: PRIM a textured strip, PACKED, NREG 3 = ST RGBAQ XYZ2
;   26       x: 0x8000 (EOP)
;   BASE.., BASE+OFFSET..   the VIF's two buffers, a strip in each:
;     0      x of the first group's four vertices
;     1      y of every group's
;     2      the GIFtag, written here
;     3..    ST, RGBAQ, XYZ2 for each vertex
;
; A GROUP is four vertices in strip order: (x, y0) (x, y1) (x + dx, y0) (x + dx, y1).
;
; A PASS, on four vertices at once, a lane each, as far as step 7:
; 1. each wave's phase in turns: u = x kx + (y ky + phase), g = u - trunc(u) - 0.5
; 2. sin and cos of 2 pi g by polynomial, sharing g^2, g^4 and g^6
; 3. i = the vertex - the eye, and the normal n, both sums over the waves. The normal's tilt
;    falls with distance, by 1 - (i.i) numbers.w: far off, a pixel is too much water to sample.
; 4. reflection, not normalised: r = i (n.n) - 2 (n.i) n, so |r| = |i| (n.n)
; 5. paraboloid: the texel is at (r.x, r.y) / (|r| + max(r.z, 0)). The GS divides: it is Q.
; 6. Fresnel: cos = (n.i) / sqrt((i.i)(n.n)), fresnel = (x + y cos)^F, both by the bits of a
;    float read as a number: bits(a^p b^q) = p bits(a) + q bits(b) + (1 - p - q) bits(1.0)
; 7. a lane at a time: to clip space, CLIP, to GS space, the divide; STQ; the tint times fresnel
;
; RULES KEPT FOR openvcl 0.4.0
; - XYZ2 is stored as SQ.xyz and its ADC word by ISW.w: never one register from an upper and a
;   lower instruction.
; - The order is the schedule: the four waves interleaved, and SQRT and DIV threaded through.
;
; Cost, from openvcl's report, not measured on hardware:
;   openvcl --cost --cost-loop groupLoop=17 <build dir>/s12_water_vu1_prog.vsm
; - a group of four vertices: 232 cycles, 58 a vertex
; - a strip of 66 vertices: 17 groups and 24 cycles more, 3968

        .syntax new
        .name water_vu1
        .vu
        .init_vf_all
        .init_vi_all

        --enter
        --endenter

        ; ---- once a frame: MSCAL ----
        --cont

        ; ---- once a strip: MSCNT ----
strip:
        xtop    stripPtr
        xitop   verticesLeft
        lq      ys, 1(stripPtr)
        lq      waveKy, 5(vi00)
        lq      wavePhase, 6(vi00)
        lq      ones, 0(vi00)
        lq      xs, 0(stripPtr)
        lq      numbers, 3(vi00)
        lq      waveKx, 4(vi00)

        ; the GIFtag with the strip's vertex count as NLOOP: the padding that fills the last
        ; group is worked out with the rest but not sent
        lq      gifTag, 25(vi00)
        ilw.x   endOfPacket, 26(vi00)
        ior     tagWord, verticesLeft, endOfPacket
        sq      gifTag, 2(stripPtr)
        isw.x   tagWord, 2(stripPtr)
        iaddiu  outputPtr, stripPtr, 3

        ; what y adds to each wave's phase: the same for every group of the strip
        mul     acc, ys, waveKy[x]
        madd    yPhaseA, ones, wavePhase[x]
        mul     acc, ys, waveKy[y]
        madd    yPhaseB, ones, wavePhase[y]
        mul     acc, ys, waveKy[z]
        madd    yPhaseC, ones, wavePhase[z]
        mul     acc, ys, waveKy[w]
        madd    yPhaseD, ones, wavePhase[w]

groupLoop:
        iaddiu  outputPtr, outputPtr, 12
        isubiu  verticesLeft, verticesLeft, 4
        lq      sine, 1(vi00)
        lq      cosine, 2(vi00)

        ; ---- 1. the phases ----
        mul     acc, xs, waveKx[x]
        madd    turnsA, yPhaseA, vf00[w]
        mul     acc, xs, waveKx[y]
        madd    turnsB, yPhaseB, vf00[w]
        mul     acc, xs, waveKx[z]
        madd    turnsC, yPhaseC, vf00[w]
        mul     acc, xs, waveKx[w]
        madd    turnsD, yPhaseD, vf00[w]
        ftoi0   wholeA, turnsA
        ftoi0   wholeB, turnsB
        ftoi0   wholeC, turnsC
        ftoi0   wholeD, turnsD
        itof0   wholeA, wholeA
        itof0   wholeB, wholeB
        itof0   wholeC, wholeC
        itof0   wholeD, wholeD
        sub     gA, turnsA, wholeA
        sub     gB, turnsB, wholeB
        sub     gC, turnsC, wholeC
        sub     gD, turnsD, wholeD
        sub     gA, gA, numbers[y]
        sub     gB, gB, numbers[y]
        sub     gC, gC, numbers[y]
        sub     gD, gD, numbers[y]

        ; ---- 2. sin and cos ----
        mul     gA2, gA, gA
        mul     gB2, gB, gB
        mul     gC2, gC, gC
        mul     gD2, gD, gD
        mul     gA4, gA2, gA2
        mul     gB4, gB2, gB2
        mul     gC4, gC2, gC2
        mul     gD4, gD2, gD2
        mul     gA6, gA4, gA2
        mul     gB6, gB4, gB2
        mul     gC6, gC4, gC2
        mul     gD6, gD4, gD2

        mul     acc, gA2, sine[y]
        madd    acc, gA4, sine[z]
        madd    acc, gA6, sine[w]
        madd    sinA, ones, sine[x]             ; sin over g
        mul     acc, gA2, cosine[y]
        madd    acc, gA4, cosine[z]
        madd    acc, gA6, cosine[w]
        madd    cosA, ones, cosine[x]
        mul     sinA, sinA, gA

        mul     acc, gB2, sine[y]
        madd    acc, gB4, sine[z]
        madd    acc, gB6, sine[w]
        madd    sinB, ones, sine[x]
        mul     acc, gB2, cosine[y]
        madd    acc, gB4, cosine[z]
        madd    acc, gB6, cosine[w]
        madd    cosB, ones, cosine[x]
        mul     sinB, sinB, gB

        mul     acc, gC2, sine[y]
        madd    acc, gC4, sine[z]
        madd    acc, gC6, sine[w]
        madd    sinC, ones, sine[x]
        lq      fromEye, 13(vi00)
        lq      wavePx, 7(vi00)
        mul     acc, gC2, cosine[y]
        madd    acc, gC4, cosine[z]
        madd    acc, gC6, cosine[w]
        madd    cosC, ones, cosine[x]
        mul     sinC, sinC, gC

        mul     acc, gD2, sine[y]
        madd    acc, gD4, sine[z]
        madd    acc, gD6, sine[w]
        madd    sinD, ones, sine[x]
        lq      ys, 1(stripPtr)
        lq      wavePy, 8(vi00)
        mul     acc, gD2, cosine[y]
        madd    acc, gD4, cosine[z]
        madd    acc, gD6, cosine[w]
        madd    cosD, ones, cosine[x]
        mul     sinD, sinD, gD

        ; ---- 3. from the eye to the vertex ----
        mul     acc, xs, vf00[w]
        madd    acc, ones, fromEye[x]
        madd    acc, cosA, wavePx[x]
        madd    acc, cosB, wavePx[y]
        madd    acc, cosC, wavePx[z]
        madd    ix, cosD, wavePx[w]
        lq      wavePz, 9(vi00)
        mul     acc, ys, vf00[w]
        madd    acc, ones, fromEye[y]
        madd    acc, cosA, wavePy[x]
        madd    acc, cosB, wavePy[y]
        madd    acc, cosC, wavePy[z]
        madd    iy, cosD, wavePy[w]
        lq      waveNx, 10(vi00)
        mul     acc, ones, fromEye[z]
        madd    acc, sinA, wavePz[x]
        madd    acc, sinB, wavePz[y]
        madd    acc, sinC, wavePz[z]
        madd    iz, sinD, wavePz[w]
        lq      waveNy, 11(vi00)

        ; i.i, and the next pass's x
        mul     acc, ix, ix
        madd    acc, iy, iy
        add     xs, xs, numbers[x]
        madd    ii, iz, iz
        lq      waveNz, 12(vi00)
        sqrt    q, ii[x]

        ; how much of the normal's tilt is left at this distance
        mul     acc, ones, vf00[w]
        msub    calm, ii, numbers[w]
        max     calm, calm, vf00[x]

        ; the normal, pointing down
        mul     acc, cosA, waveNx[x]
        madd    acc, cosB, waveNx[y]
        madd    acc, cosC, waveNx[z]
        madd    nx, cosD, waveNx[w]
        mul     acc, sinA, waveNz[x]
        madd    acc, sinB, waveNz[y]
        madd    acc, sinC, waveNz[z]
        madd    acc, sinD, waveNz[w]
        msub    nz, ones, vf00[w]
        lq      column0, 14(vi00)
        lq      column1, 15(vi00)
        add.x   len, vf00, q                    ; |i| of vertex 0
        sqrt    q, ii[y]
        mul     acc, cosA, waveNy[x]
        madd    acc, cosB, waveNy[y]
        madd    acc, cosC, waveNy[z]
        madd    ny, cosD, waveNy[w]
        lq      column2, 16(vi00)
        lq      column3, 17(vi00)
        mul     nx, nx, calm
        mul     ny, ny, calm

        ; vertex 0 to clip space
        mul     acc, column0, ix[x]
        madd    acc, column1, iy[x]
        madd    acc, column2, iz[x]
        madd    clip0, column3, vf00[w]
        add.y   len, vf00, q
        sqrt    q, ii[z]

        ; ---- 4. n.n and n.i, which is not negative from above the water ----
        mul     acc, nx, nx
        madd    acc, ny, ny
        madd    nn, nz, nz
        mul     acc, nx, ix
        madd    acc, ny, iy
        madd    ni, nz, iz
        mul     inn, ii, nn
        add.z   len, vf00, q
        sqrt    q, ii[w]

        mul     acc, column0, ix[y]
        madd    acc, column1, iy[y]
        madd    acc, column2, iz[y]
        madd    clip1, column3, vf00[w]
        add     ni2, ni, ni
        itof0   bitsNi, ni
        itof0   bitsInn, inn
        mul.w   len, vf00, q                    ; vf00's w is 1
        div     q, vf00[w], clip0[w]

        ; the reflection
        mul     acc, ix, nn
        msub    rx, nx, ni2
        mul     acc, iy, nn
        msub    ry, ny, ni2
        mul     acc, iz, nn
        msub    rz, nz, ni2
        mul     rlen, len, nn                   ; |r|

        mul     acc, column0, ix[z]
        madd    acc, column1, iy[z]
        madd    acc, column2, iz[z]
        madd    clip2, column3, vf00[w]
        max     rzUp, rz, vf00[x]               ; vf00's x is 0

        ; ---- 6. cos, as bits: bits(n.i) - bits((i.i)(n.n)) / 2 + bits(1.0) / 2 ----
        mul     acc, ones, numbers[z]
        madd    acc, bitsNi, vf00[w]
        msub    cosBits, bitsInn, numbers[y]

        mul     acc, column0, ix[w]
        madd    acc, column1, iy[w]
        madd    acc, column2, iz[w]
        madd    clip3, column3, vf00[w]
        lq      gsScale, 18(vi00)
        lq      gsOffset, 19(vi00)
        add     den, rlen, rzUp                 ; ---- 5. the paraboloid's divisor ----
        lq      texX, 20(vi00)
        lq      texY, 21(vi00)
        lq      texZ, 22(vi00)

        clipw.xyz clip0, clip0[w]
        mul     acc, clip0, gsScale
        madd    screen0, gsOffset, clip0[w]     ; and w goes through
        max     cosBits, cosBits, vf00[x]

        ; ---- 7. vertex 0's S, T and Q before the divide by w ----
        mul     acc, texX, rx[x]
        madd    acc, texY, ry[x]
        madd    st0, texZ, den[x]
        fcand   vi01, 0x03FFFF                  ; vertex 0 and the two before: any outside
        iaddiu  adc0, vi01, 0x7FFF              ; bit 15 if so: ADC
        isw.w   adc0, -10(outputPtr)
        clipw.xyz clip1, clip1[w]
        mul.xyz screen0, screen0, q
        ftoi0   cosView, cosBits                ; the bits are a float again
        lq      fresnel, 23(vi00)
        mul     acc, clip1, gsScale
        madd    screen1, gsOffset, clip1[w]
        mul     stq0, st0, q
        div     q, vf00[w], clip1[w]
        fcand   vi01, 0x03FFFF
        iaddiu  adc1, vi01, 0x7FFF
        isw.w   adc1, -7(outputPtr)

        mul     acc, texX, rx[y]
        madd    acc, texY, ry[y]
        madd    st1, texZ, den[y]
        mul     acc, ones, fresnel[x]
        madd    base, cosView, fresnel[y]
        ftoi4.xyz screen0, screen0
        clipw.xyz clip2, clip2[w]
        mul     acc, clip2, gsScale
        madd    screen2, gsOffset, clip2[w]
        sq      stq0, -12(outputPtr)
        max     base, base, vf00[x]
        mul.xyz screen1, screen1, q
        mul     stq1, st1, q
        div     q, vf00[w], clip2[w]
        sq.xyz  screen0, -10(outputPtr)
        fcand   vi01, 0x03FFFF
        iaddiu  adc2, vi01, 0x7FFF
        isw.w   adc2, -4(outputPtr)

        mul     acc, texX, rx[z]
        madd    acc, texY, ry[z]
        madd    st2, texZ, den[z]
        itof0   bitsBase, base
        clipw.xyz clip3, clip3[w]
        mul     acc, clip3, gsScale
        madd    screen3, gsOffset, clip3[w]
        ftoi4.xyz screen1, screen1
        sq      stq1, -9(outputPtr)

        ; fresnel = base^F: F bits(base) + (1 - F) bits(1.0)
        mul     acc, ones, fresnel[w]
        madd    power, bitsBase, fresnel[z]
        mul.xyz screen2, screen2, q
        mul     stq2, st2, q
        div     q, vf00[w], clip3[w]
        fcand   vi01, 0x03FFFF
        iaddiu  adc3, vi01, 0x7FFF
        isw.w   adc3, -1(outputPtr)
        mul     acc, texX, rx[w]
        madd    acc, texY, ry[w]
        madd    st3, texZ, den[w]
        max     power, power, vf00[x]
        sq.xyz  screen1, -7(outputPtr)
        lq      tint, 24(vi00)
        ftoi4.xyz screen2, screen2
        sq      stq2, -6(outputPtr)
        ftoi0   reflects, power
        mul.xyz screen3, screen3, q
        mul     stq3, st3, q
        sq.xyz  screen2, -4(outputPtr)

        ; the colours: the tint, by how much each vertex reflects
        mul     colour0, tint, reflects[x]
        mul     colour1, tint, reflects[y]
        mul     colour2, tint, reflects[z]
        mul     colour3, tint, reflects[w]
        ftoi4.xyz screen3, screen3
        sq      stq3, -3(outputPtr)
        ftoi0   colour0, colour0
        ftoi0   colour1, colour1
        ftoi0   colour2, colour2
        ftoi0   colour3, colour3
        sq.xyz  screen3, -1(outputPtr)

        sq      colour0, -11(outputPtr)
        sq      colour1, -8(outputPtr)
        sq      colour2, -5(outputPtr)
        sq      colour3, -2(outputPtr)
        ibgtz   verticesLeft, groupLoop

kick:
        --barrier
        xtop    kickAddress
        iaddiu  kickAddress, kickAddress, 2
        xgkick  kickAddress

        --cont
        b       strip

        --exit
        --endexit
