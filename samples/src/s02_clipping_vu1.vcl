; Copyright (c) 2026 Jon Creighton
; SPDX-License-Identifier: AFL-3.0
;
; s02_clipping_vu1: draws a .vum mesh (framework/include/ps2/mesh.h) that has positions and
; colours, one packet each time the mesh's chain continues it, and leaves out the triangles that
; the GS could not draw properly: it transforms the vertices to clip space, judges each against
; the clip volume with CLIP, and sets ADC on a vertex whose triangle is to be left out.
;
; This is the first stage of [t002]: triangles are drawn whole or not at all. The second stage
; will cut the ones that cross the near plane, which this one throws away.
;
; HOW IT RUNS: as s04_bunny_vu1.vcl does. The frame's MSCAL starts it at the top, where it loads
; the frame's constants into registers and stops (--cont); every MSCNT in the mesh's chain then
; continues it at "packet" with the packet's address in XTOP and its vertex count in XITOP.
;
; VU MEM, in qwords, shared with s02_clipping_vu1.h:
;   0..7             the constants, sent every frame:
;     0..3           object space to clip space, a column a qword
;     4              clip space to GS primitive space, the scale:  x y z, 0
;     5              and the offset, which is multiplied by w:     x y z, 0
;     6              the GIFtag: PRE, PRIM a Gouraud triangle strip, PACKED, NREG 2 = RGBAQ XYZ2
;     7              integers: x the offset of the output within a buffer, y 0x8000 (EOP)
;   BASE.., BASE+OFFSET..    the VIF's two buffers. Each is a packet as the VIF unpacked it, groups
;                    of four vertices in 8 qwords:
;                        [x0 x1 x2 x3] [y0..] [z0..] [k0 k1 k2 k3] (r g b a) (r g b a) (..) (..)
;                    and then, at the offset in constant 7, what this program writes and kicks:
;                    the GIFtag and (RGBAQ, XYZ2) for each vertex.
;
; CLIP SPACE is where a vertex is inside the clip volume when -w <= x, y, z <= w, which is what
; CLIP compares. In z that is the near plane (z = -w) to the far plane (z = w), as the framework's
; perspective() makes it. In x and y it is not the screen but the guard band, twice the screen's
; width and height: the EE has scaled x and y down by two in the matrix, and the scale in constant
; 4 puts the two back on the way to the GS. So x = w is a screen's width to the right of the
; screen's centre, not half of one.
;
; WHAT IS DRAWN. CLIP leaves six flags for a vertex, one for each plane it is outside of, and the
; clipping flag register keeps the last four vertices' in 24 bits, the newest in the low six:
;     bit 0  x > w    1  x < -w    2  y > w    3  y < -w    4  z > w (far)    5  z < -w (near)
; The triangle a vertex completes is that vertex and the two before it, so its flags are the low
; 18 bits. It is left out, by setting ADC in its last vertex, when
;   - any of the three vertices is beyond the near plane or the far plane: FCAND with the two z
;     bits of each of the three. A triangle through the near plane has a vertex whose w is zero or
;     negative, where the divide gives nothing useful, and one through the far plane would have a
;     negative Z, which the GS takes for a large one;
;   - or all three are outside the same plane of the guard band, where no part of the triangle
;     can be on the screen (see below for how that is asked).
; Every other triangle goes to the GS as it is. One that lies partly off the screen is cut by the
; GS's scissor, which is cheap for the GS as long as the triangle is not much bigger than the
; screen. One that crosses the guard band's edge is drawn too, and its far vertex must not leave
; the GS's coordinate range (-2048 to 2047 pixels from the screen's centre in a 12.4 number): no
; triangle may be much longer than the near plane is far. s02_clipping_vu1.h has the bound and
; the sample checks its mesh against it.
;
; HOW THE SECOND QUESTION IS ASKED. FCOR can answer it, once for each of the four side planes
; with every bit set but that plane's three. That is four flag tests a vertex that must all read
; the register while the vertex's flags are the newest, between its CLIP's result and the next
; vertex's, and the loop then goes no faster than they follow one another: 104 cycles a group.
; Here the flags are taken out of the register instead, once, with FCGET, which gives the newest
; two vertices' twelve bits, this vertex's low and the one before's above them. ANDed with the
; same word as it was a vertex earlier, the low six bits are the planes this vertex and the one
; before are both outside of, and the high six the same for the two before; that ANDed with
; itself a vertex earlier has, in its low six bits, the planes all three are outside of. Those six
; bits, plus the 1 or 0 that FCAND left in VI01, plus 0x7FFF, is a number with bit 15 set when
; there is any reason not to draw. The vertex's kick word from the mesh (0x8000 for a vertex that
; begins a strip, mesh.h) is ORed in, and MFIR puts the result into the XYZ2's fourth word, where
; bit 15 is ADC and the GS reads nothing else. The two z bits are among the six, which changes
; nothing: a triangle wholly beyond the near or the far plane is left out by either question.
;
; Only FCGET and FCAND read the register, and they have to do it while their vertex's flags are
; the newest: no sooner than four words after its CLIP, and before the next vertex's CLIP has
; taken effect. openvcl keeps to both. A packet starts with zeros for the two vertices before its
; first, and FCAND there sees what the packet before left in the register; neither matters, since
; a packet's first two vertices never draw (mesh.h).
;
; THE VERTICES are done one lane each, as in s04: the transform reads lane n of the position
; qwords through the broadcast field. Clip space to GS space is a multiply and an add on x, y and
; z (the offset by w, so that the divide still comes last), with Z left a sixteenth of its GS
; value so that one FTOI4 converts all three. The clipper of the second stage will make new
; vertices in clip space and send them down the same path, so that a clipped triangle's edge
; lands where the unclipped one's did. The colours are the mesh's, already the integers the GS
; wants, and are copied.
;
; Cost, from openvcl's report on what it scheduled, not measured on hardware: 80 cycles a group
; of four with nothing stalled, 20 a vertex; 18 more a packet, 13 before the loop and 5 for the
; kick; and 11 once a frame for the constants. The source is in the order one reads it, a vertex
; at a time, and no other order has been tried: the second stage will change the loop first.
;   openvcl --cost --cost-loop groupLoop=24 <build dir>/s02_clipping_vu1_prog.vsm
; (the label after the loop is there so that the report's figure for groupLoop is the loop's alone)

        .syntax new
        .name clipping_vu1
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
        lq      gsScale, 4(vi00)
        lq      gsOffset, 5(vi00)
        ilw.x   outputOffset, 7(vi00)
        ilw.y   endOfPacket, 7(vi00)
        iaddiu  sixBits, vi00, 0x3F

        --cont

        ; ---- once a packet: MSCNT ----
packet:
        xtop    vertexPtr
        xitop   verticesLeft
        iadd    kickAddress, vertexPtr, outputOffset
        iaddiu  outputPtr, kickAddress, 1

        ; The GIFtag with this packet's vertex count as NLOOP: the padding that fills the last
        ; group is transformed with the rest but not sent.
        lq      gifTag, 6(vi00)
        ior     tagWord, verticesLeft, endOfPacket
        sq      gifTag, 0(kickAddress)
        isw.x   tagWord, 0(kickAddress)

        ; No flags yet for the two vertices before this packet's first. Whatever stood here, the
        ; first two vertices of a packet draw nothing.
        iadd    pair3, vi00, vi00
        iadd    both3, vi00, vi00

        ; The first group's positions. Every pass of the loop loads the next one's.
        lq      xs, 0(vertexPtr)
        lq      ys, 1(vertexPtr)
        lq      zs, 2(vertexPtr)

groupLoop:
        iaddiu  outputPtr, outputPtr, 8
        isubiu  verticesLeft, verticesLeft, 4

        lq      colour0, 4(vertexPtr)
        lq      colour1, 5(vertexPtr)
        lq      colour2, 6(vertexPtr)
        lq      colour3, 7(vertexPtr)

        ; ---- vertex 0 ----
        mul     acc, column0, xs[x]
        madd    acc, column1, ys[x]
        madd    acc, column2, zs[x]
        madd    clip0, column3, vf00[w]
        clipw.xyz clip0, clip0[w]
        div     q, vf00[w], clip0[w]
        mul.xyz acc, clip0, gsScale
        madd.xyz screen0, gsOffset, clip0[w]

        fcget   pair0                           ; this vertex's flags, with the one before's above them
        fcand   vi01, 0x030C30                  ; any of the three beyond near or far
        iand    both0, pair0, pair3             ; planes this vertex and the one before are both outside of
        iand    adc0, both0, both3              ; and the one before that: the low six bits
        iand    adc0, adc0, sixBits
        iadd    adc0, adc0, vi01
        iaddiu  adc0, adc0, 0x7FFF              ; bit 15 if there is a reason not to draw
        ilw.x   kick0, 3(vertexPtr)
        ior     adc0, adc0, kick0               ; or if the mesh says so

        mul.xyz screen0, screen0, q
        ftoi4.xyz screen0, screen0
        mfir.w  screen0, adc0

        ; ---- vertex 1 ----
        mul     acc, column0, xs[y]
        madd    acc, column1, ys[y]
        madd    acc, column2, zs[y]
        madd    clip1, column3, vf00[w]
        clipw.xyz clip1, clip1[w]
        div     q, vf00[w], clip1[w]
        mul.xyz acc, clip1, gsScale
        madd.xyz screen1, gsOffset, clip1[w]

        fcget   pair1
        fcand   vi01, 0x030C30
        iand    both1, pair1, pair0
        iand    adc1, both1, both0
        iand    adc1, adc1, sixBits
        iadd    adc1, adc1, vi01
        iaddiu  adc1, adc1, 0x7FFF
        ilw.y   kick1, 3(vertexPtr)
        ior     adc1, adc1, kick1

        mul.xyz screen1, screen1, q
        ftoi4.xyz screen1, screen1
        mfir.w  screen1, adc1

        ; ---- vertex 2 ----
        mul     acc, column0, xs[z]
        madd    acc, column1, ys[z]
        madd    acc, column2, zs[z]
        madd    clip2, column3, vf00[w]
        clipw.xyz clip2, clip2[w]
        div     q, vf00[w], clip2[w]
        mul.xyz acc, clip2, gsScale
        madd.xyz screen2, gsOffset, clip2[w]

        fcget   pair2
        fcand   vi01, 0x030C30
        iand    both2, pair2, pair1
        iand    adc2, both2, both1
        iand    adc2, adc2, sixBits
        iadd    adc2, adc2, vi01
        iaddiu  adc2, adc2, 0x7FFF
        ilw.z   kick2, 3(vertexPtr)
        ior     adc2, adc2, kick2

        mul.xyz screen2, screen2, q
        ftoi4.xyz screen2, screen2
        mfir.w  screen2, adc2

        ; ---- vertex 3 ----
        mul     acc, column0, xs[w]
        madd    acc, column1, ys[w]
        madd    acc, column2, zs[w]
        madd    clip3, column3, vf00[w]
        clipw.xyz clip3, clip3[w]
        div     q, vf00[w], clip3[w]
        mul.xyz acc, clip3, gsScale
        madd.xyz screen3, gsOffset, clip3[w]

        fcget   pair3
        fcand   vi01, 0x030C30
        iand    both3, pair3, pair2
        iand    adc3, both3, both2
        iand    adc3, adc3, sixBits
        iadd    adc3, adc3, vi01
        iaddiu  adc3, adc3, 0x7FFF
        ilw.w   kick3, 3(vertexPtr)
        ior     adc3, adc3, kick3

        mul.xyz screen3, screen3, q
        ftoi4.xyz screen3, screen3
        mfir.w  screen3, adc3

        sq      colour0, -8(outputPtr)
        sq      screen0, -7(outputPtr)
        sq      colour1, -6(outputPtr)
        sq      screen1, -5(outputPtr)
        sq      colour2, -4(outputPtr)
        sq      screen2, -3(outputPtr)
        sq      colour3, -2(outputPtr)
        sq      screen3, -1(outputPtr)

        ; the next group's positions
        lq      xs, 8(vertexPtr)
        lq      ys, 9(vertexPtr)
        lq      zs, 10(vertexPtr)
        iaddiu  vertexPtr, vertexPtr, 8
        ibgtz   verticesLeft, groupLoop

kick:
        --barrier
        xgkick  kickAddress

        --cont
        b       packet

        --exit
        --endexit
