; Copyright (c) 2026 Jon Creighton
; SPDX-License-Identifier: AFL-3.0
;
; s04_bunny_vu1: draws a .vum mesh (endgame/graphics/include/eg/graphics/mesh.h) that has positions and normals,
; one packet each time the mesh's chain continues it: transforms the vertices, lights them with one
; directional light, and XGKICKs the packet as a triangle strip.
;
; HOW IT RUNS. The frame's MSCAL starts it at the top, where it loads the frame's constants into
; registers and stops (--cont: openvcl ends that part with NOP[E]). Every MSCNT in the mesh's chain
; then continues it at "packet" with the packet's address in XTOP and its vertex count in XITOP,
; and it stops again when it has kicked the packet. The registers keep the constants across the
; stops; nothing else runs on VU1 in between.
;
; VU MEM, in qwords, shared with s04_bunny_vu1.h:
;   0..11            the constants, sent every frame:
;     0..3           object space to GS primitive space, a column a qword, Z scaled down by 16
;     4              to the light: unit x y z in object space, w the highlight's gate (see below)
;     5              to the viewer, times two: x y z in object space
;     6              (to the light) . (to the viewer), four times
;     7              ambient colour:  r g b in GS units and 128.0, the alpha every vertex gets
;     8              diffuse colour:  r g b 0, added in full where the surface faces the light
;     9              specular colour: r g b 0, added in full at the centre of the highlight
;     10             the GIFtag: PRE, PRIM a Gouraud triangle strip, PACKED, NREG 2 = RGBAQ XYZ2
;     11             integers: x the offset of the output within a buffer, y 0x8000 (EOP)
;   BASE.., BASE+OFFSET..    the VIF's two buffers. Each is a packet as the VIF unpacked it, groups
;                    of four vertices in 7 qwords:
;                        [x0 x1 x2 x3] [y0..] [z0..] [k0 k1 k2 k3] [nx0..] [ny0..] [nz0..]
;                    and then, at the offset in constant 11, what this program writes and kicks:
;                    the GIFtag and (RGBAQ, XYZ2) for each vertex.
;
; The output lies behind the input in the same buffer, so it alternates between two places as the
; input does, which is what PATH1 needs: the kick of one packet stalls until the GIF has finished
; with the packet before, so by the time this program is continued to write a buffer's output
; again, the transfer that read it last has ended. The VIF meanwhile only writes the input part.
;
; THE LIGHTING is done on a whole group at a time, on the swizzled normals: each instruction in
; the loop that has no lane to it works out one quantity for four vertices. With n the normal, l
; the unit vector to the light and v the unit vector to the viewer, all in object space,
;     lit    = max(n.l, 0)                              Lambert's cosine
;     r.v    = (n.l)(2 n.v) - l.v                       the light's reflection, r = 2 (n.l) n - l,
;                                                       against the direction to the viewer
;     shine  = max(min(r.v, gate * n.l), 0)^16          Phong's highlight
;     colour = ambient + diffuse * lit + specular * shine
; The viewer is taken to be far away, so v is one direction for the whole mesh and r.v needs no
; vector per vertex, only a second dot product. The gate keeps the highlight off surfaces that face
; away from the light, where r.v can still be large (the light behind the mesh, say): it holds r.v
; under gate * n.l, which is negative there and passes 1 a little way into the lit side, so the
; highlight fades in across the terminator and nothing has to be compared. The colours are in GS
; units and sum to no more than 255 a channel (the EE checks), so nothing is clamped before FTOI0.
;
; THE VERTICES are done one lane each, as in s01 and s03: the transform reads lane n of the
; position qwords through the broadcast field, and the colour is built from lane n of lit and
; shine the same way. Z comes out of the matrix a sixteenth of its GS value so that one FTOI4
; converts X, Y and Z. The kick word's low half (0x8000 or 0, mesh.h) goes into the XYZ2's fourth
; word, where bit 15 is ADC; MFIR sign extends it, and the GS reads nothing above bit 15 there.
;
; No clipping and no culling: the sample keeps the whole mesh inside the view.
;
; THE ORDER of the loop is for openvcl, which schedules best what is already nearly in order. The
; lighting is one long chain (two dot products, the reflection, four squarings, then the colours)
; and the four divides are another, since the divider takes them one at a time; the transforms are
; threaded between the two. The loads are written at the bottom, for the next group: openvcl
; issues each as soon as this group's value has been read for the last time, so their latency
; passes under work that is going on anyway, and the first group is loaded before the loop. The
; last pass loads the six qwords after the packet, which are never used. The pointers are bumped
; before the stores and in the branch's delay slot, where they cost no word of their own.
;
; Cost, from openvcl's report on what it scheduled, not measured on hardware: 66 cycles a group of
; four with nothing stalled, 16.5 a vertex; 19 more a packet, 14 before the loop and 5 for the
; kick; and 14 once a frame for the constants. With the loads at the top of the loop the best
; order I found was 72.
;   openvcl --cost --cost-loop groupLoop=32 <build dir>/s04_bunny_vu1_prog.vsm
; (the label after the loop is there so that the report's figure for groupLoop is the loop's alone)

        .syntax new
        .name bunny_vu1
        .vu
        .init_vf_all
        .init_vi_all

        --enter
        --endenter

        ; ---- once a frame: MSCAL ----
        lq      column0, 0(vi00)
        lq      column1, 1(vi00)
        lq      column2, 2(vi00)
        lq      column3, 3(vi00)
        lq      toLight, 4(vi00)
        lq      toViewer2, 5(vi00)
        lq      lightDotViewer, 6(vi00)
        lq      ambient, 7(vi00)
        lq      diffuse, 8(vi00)
        lq      specular, 9(vi00)
        ilw.x   outputOffset, 11(vi00)
        ilw.y   endOfPacket, 11(vi00)

        --cont

        ; ---- once a packet: MSCNT ----
packet:
        xtop    vertexPtr
        xitop   verticesLeft
        iadd    kickAddress, vertexPtr, outputOffset
        iaddiu  outputPtr, kickAddress, 1

        ; The GIFtag with this packet's vertex count as NLOOP: the padding that fills the last
        ; group is transformed with the rest but not sent.
        lq      gifTag, 10(vi00)
        ior     tagWord, verticesLeft, endOfPacket
        sq      gifTag, 0(kickAddress)
        isw.x   tagWord, 0(kickAddress)

        ; The first group. Every pass of the loop loads the next one's.
        lq      nxs, 4(vertexPtr)
        lq      nys, 5(vertexPtr)
        lq      nzs, 6(vertexPtr)
        lq      xs, 0(vertexPtr)
        lq      ys, 1(vertexPtr)
        lq      zs, 2(vertexPtr)

groupLoop:
        iaddiu  outputPtr, outputPtr, 8
        isubiu  verticesLeft, verticesLeft, 4

        ilw.x   kick0, 3(vertexPtr)
        ilw.y   kick1, 3(vertexPtr)
        ilw.z   kick2, 3(vertexPtr)
        ilw.w   kick3, 3(vertexPtr)

        ; n.l and 2 n.v for the four vertices
        mul     acc, nxs, toLight[x]
        madd    acc, nys, toLight[y]
        madd    nDotL, nzs, toLight[z]
        mul     acc, nxs, toViewer2[x]
        madd    acc, nys, toViewer2[y]
        madd    nDotV2, nzs, toViewer2[z]

        ; vertex 0 is transformed first so that the divides start early
        mul     acc, column0, xs[x]
        madd    acc, column1, ys[x]
        madd    acc, column2, zs[x]
        madd    screen0, column3, vf00[w]
        div     q, vf00[w], screen0[w]

        mul     cap, nDotL, toLight[w]          ; gate * n.l
        max     lit, nDotL, vf00[x]             ; vf00 is (0, 0, 0, 1)
        mul     acc, nDotL, nDotV2
        msub    rDotV, lightDotViewer, vf00[w]

        mul     acc, column0, xs[y]
        madd    acc, column1, ys[y]
        madd    acc, column2, zs[y]
        madd    screen1, column3, vf00[w]

        mini    capped, rDotV, cap
        max     shine1, capped, vf00[x]

        mul.xyz screen0, screen0, q
        div     q, vf00[w], screen1[w]
        mfir.w  screen0, kick0
        ftoi4.xyz screen0, screen0

        mul     shine2, shine1, shine1
        mul     acc, column0, xs[z]
        madd    acc, column1, ys[z]
        madd    acc, column2, zs[z]
        madd    screen2, column3, vf00[w]
        mul     shine4, shine2, shine2

        mul.xyz screen1, screen1, q
        div     q, vf00[w], screen2[w]
        mfir.w  screen1, kick1
        ftoi4.xyz screen1, screen1

        mul     shine8, shine4, shine4
        mul     acc, column0, xs[w]
        madd    acc, column1, ys[w]
        madd    acc, column2, zs[w]
        madd    screen3, column3, vf00[w]
        mul     shine, shine8, shine8

        mul.xyz screen2, screen2, q
        div     q, vf00[w], screen3[w]
        mfir.w  screen2, kick2
        ftoi4.xyz screen2, screen2

        ; the colours: lane n of lit and of shine scales the diffuse and the specular colour
        mul     acc, ambient, vf00[w]
        madd    acc, diffuse, lit[x]
        madd    colour0, specular, shine[x]
        mul     acc, ambient, vf00[w]
        madd    acc, diffuse, lit[y]
        madd    colour1, specular, shine[y]
        mul     acc, ambient, vf00[w]
        madd    acc, diffuse, lit[z]
        madd    colour2, specular, shine[z]
        mul     acc, ambient, vf00[w]
        madd    acc, diffuse, lit[w]
        madd    colour3, specular, shine[w]

        mul.xyz screen3, screen3, q
        mfir.w  screen3, kick3
        ftoi4.xyz screen3, screen3

        ftoi0   colour0, colour0
        ftoi0   colour1, colour1
        ftoi0   colour2, colour2
        ftoi0   colour3, colour3

        sq      colour0, -8(outputPtr)
        sq      screen0, -7(outputPtr)
        sq      colour1, -6(outputPtr)
        sq      screen1, -5(outputPtr)
        sq      colour2, -4(outputPtr)
        sq      screen2, -3(outputPtr)
        sq      colour3, -2(outputPtr)
        sq      screen3, -1(outputPtr)

        ; the next group
        lq      nxs, 11(vertexPtr)
        lq      nys, 12(vertexPtr)
        lq      nzs, 13(vertexPtr)
        lq      xs, 7(vertexPtr)
        lq      ys, 8(vertexPtr)
        lq      zs, 9(vertexPtr)
        iaddiu  vertexPtr, vertexPtr, 7
        ibgtz   verticesLeft, groupLoop

kick:
        --barrier
        xgkick  kickAddress

        --cont
        b       packet

        --exit
        --endexit
