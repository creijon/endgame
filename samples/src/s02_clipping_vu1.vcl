; Copyright (c) 2026 Jon Creighton
; SPDX-License-Identifier: AFL-3.0
;
; s02_clipping_vu1: draws a .vum mesh (endgame/graphics/include/eg/graphics/mesh.h) that has positions and
; colours, one packet each time the mesh's chain continues it, and leaves out the triangles that
; the GS could not draw properly: it transforms the vertices to clip space, judges each against
; the clip volume with CLIP, and sets ADC on a vertex whose triangle is to be left out.
;
; A triangle that crosses the near plane is left out of the strip too, and drawn afterwards as a
; fan of what is left of it on the far side of the plane: THE CLIPPER below.
;
; HOW IT RUNS: as s04_bunny_vu1.vcl does. The frame's MSCAL starts it at the top, where it loads
; the frame's constants into registers and stops (--cont); every MSCNT in the mesh's chain then
; continues it at "packet" with the packet's address in XTOP and its vertex count in XITOP.
;
; VU MEM, in qwords, shared with s02_clipping_vu1.h:
;   0..8             the constants, sent every frame:
;     0..3           object space to clip space, a column a qword
;     4              clip space to GS primitive space, the scale:  x y z, 0
;     5              and the offset, which is multiplied by w:     x y z, 0
;     6              the GIFtag: PRE, PRIM a Gouraud triangle strip, PACKED, NREG 2 = RGBAQ XYZ2
;     7              integers: x the offset of the output within a buffer, y 0x8000 (EOP),
;                    z the fan buffer the next fan goes to, w the two fan buffers' addresses
;                    added together. The clipper changes z after every fan.
;     8              the GIFtag of a fan: as 6, PRIM a Gouraud triangle fan
;   BASE.., BASE+OFFSET..    the VIF's two buffers. Each is a packet as the VIF unpacked it, groups
;                    of four vertices in 8 qwords:
;                        [x0 x1 x2 x3] [y0..] [z0..] [k0 k1 k2 k3] (r g b a) (r g b a) (..) (..)
;                    and then, at the offset in constant 7, what this program writes and kicks:
;                    the GIFtag and (RGBAQ, XYZ2) for each vertex.
;   above the two    two fan buffers of 9 qwords, each a GIFtag and (RGBAQ, XYZ2) for the three
;                    or four vertices of one cut triangle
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
; value so that one FTOI4 converts all three. The clipper makes its new vertices in clip space
; and sends them down the same path, so that a cut triangle's edge lands where the uncut one's
; did. The colours are the mesh's, already the integers the GS wants, and are copied.
;
; THE CLIPPER runs after a packet's kick, and only if one of the packet's vertices was beyond the
; near or the far plane. It goes through the packet a second time, a vertex at a time, and for
; each triangle that crosses the near plane and is not left out for another reason:
;   - turns the triangle until its first vertex is the one furthest from the camera;
;   - goes round its three edges, keeping each vertex that is on the far side of the plane and
;     adding the point where an edge crosses it: three vertices if two were cut off, four if one;
;   - sends those as a triangle fan about the first, in the colour of the triangle's last vertex
;     (a triangle of the board is all one colour; a mesh with shading would need the colours cut
;     as the positions are).
; A fan is kicked as soon as it is made, so the fans of a packet follow its strip to the GS.
;
; Cost, from openvcl's report on what it scheduled, not measured on hardware: 78 cycles a group
; of four with nothing stalled, under 20 a vertex; 29 more a packet, 17 before the loop and 12
; for the kick; and 8 once a frame for the constants. The source is in the order one reads it, a vertex
; at a time, and no other order has been tried. The clipper is written to be read, not to be
; fast: about 24 cycles for every vertex of a packet it goes through, and some 270 more for
; each triangle it cuts.
;   openvcl --cost --cost-loop groupLoop=24 <build dir>/s02_clipping_vu1_prog.vsm
; (the label after the loop is there so that the report's figure for groupLoop is the loop's alone)

        .syntax new
        .name clipping_vu1
        .vu
        ; openvcl allocates from these; the clipper uses the rest by name, since what it keeps
        ; from one pass of its loops to the next openvcl does not see as still in use.
        .init_vf vf01-vf18
        .init_vi vi01-vi13

        --enter
        --endenter

        ; ---- once a frame: MSCAL ----
        lq      column0, 0(vi00)
        lq      column1, 1(vi00)
        lq      column2, 2(vi00)
        lq      column3, 3(vi00)
        lq      gsScale, 4(vi00)
        lq      gsOffset, 5(vi00)

        --cont

        ; ---- once a packet: MSCNT ----
packet:
        xtop    vertexPtr
        xitop   verticesLeft
        ilw.x   outputOffset, 7(vi00)
        ilw.y   endOfPacket, 7(vi00)
        iaddiu  sixBits, vi00, 0x3F
        iadd    tagAddress, vertexPtr, outputOffset
        iaddiu  outputPtr, tagAddress, 1

        ; The GIFtag with this packet's vertex count as NLOOP: the padding that fills the last
        ; group is transformed with the rest but not sent.
        lq      gifTag, 6(vi00)
        ior     tagWord, verticesLeft, endOfPacket
        sq      gifTag, 0(tagAddress)
        isw.x   tagWord, 0(tagAddress)

        ; No flags yet for the two vertices before this packet's first. Whatever stood here, the
        ; first two vertices of a packet draw nothing.
        iadd    pair3, vi00, vi00
        iadd    both3, vi00, vi00
        iadd    anyNearOrFar, vi00, vi00        ; set by any vertex's FCAND below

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
        ior     anyNearOrFar, anyNearOrFar, vi01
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
        ior     anyNearOrFar, anyNearOrFar, vi01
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
        ior     anyNearOrFar, anyNearOrFar, vi01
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
        ior     anyNearOrFar, anyNearOrFar, vi01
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
        xtop    kickAddress
        ilw.x   outputOffset, 7(vi00)
        iadd    kickAddress, kickAddress, outputOffset
        xgkick  kickAddress
        ibne    anyNearOrFar, vi00, clipPass

finished:
        --cont
        b       packet

        ; ---- the clipper: only for a packet with a vertex beyond the near or the far plane ----
        ;
        ; Goes through the packet again a vertex at a time and cuts the triangles that cross the
        ; near plane, which the loop above left out. What it keeps from one vertex to the next is
        ; in the registers that openvcl was not given (.init_vf, .init_vi at the top):
        ;
        ;   vf20 vf21 vf22 vf23   the group's x, y, z and kick qwords, turned a lane a vertex
        ;                         (MR32) so that the vertex in turn is always in x
        ;   vf24 vf25 vf26        the last three vertices in clip space, the newest in vf26
        ;   vf27 vf28 vf29        the triangle being cut, as P, N and O
        ;   vf30                  a new vertex, where an edge crosses the plane
        ;   vf31                  the triangle's colour
        ;   vf19                  in x, as an integer, the edges still to do
        ;   vi14                  the address of the next vertex's colour
        ;   vi15                  the vertices of the packet still to come, padding too
        ;   vi15                  the vertices in the fan so far, then those still to do
clipPass:
        xtop    vi13
        xitop   vi14
        iaddiu  vi14, vi14, 3             ; up to a whole group: the padding is never
        iaddiu  three, vi00, 3                  ; a triangle (mesh.h)
        iand    spare, vi14, three
        isub    vi14, vi14, spare
        move    vf25, vf00
        move    vf26, vf00
        move    vf20, vf00                      ; loaded with the first group: these four only
        move    vf21, vf00                      ; tell openvcl that they are written before they
        move    vf22, vf00                      ; are read
        move    vf23, vf00

clipVertex:
        ; a new group every fourth vertex: its qwords, and on to its colours
        iaddiu  three, vi00, 3
        iand    lane, vi14, three
        ibne    lane, vi00, sameGroup
        lq      vf20, 0(vi13)
        lq      vf21, 1(vi13)
        lq      vf22, 2(vi13)
        lq      vf23, 3(vi13)
        iaddiu  vi13, vi13, 4

sameGroup:
        ; the loop's transform, instruction for instruction: the same position to the last bit
        move    vf24, vf25
        move    vf25, vf26
        mul     acc, column0, vf20[x]
        madd    acc, column1, vf21[x]
        madd    acc, column2, vf22[x]
        madd    vf26, column3, vf00[w]
        clipw.xyz vf26, vf26[w]
        mtir    kickWord, vf23[x]
        mr32    vf20, vf20
        mr32    vf21, vf21
        mr32    vf22, vf22
        mr32    vf23, vf23
        iaddiu  vi13, vi13, 1
        isubiu  vi14, vi14, 1

        ; Is the triangle this vertex completes one to cut? It has a vertex beyond the near
        ; plane, the mesh draws it, and it is not one that stays left out: a vertex beyond the
        ; far plane, or all three outside the same plane, the near plane among them.
        fcand   vi01, 0x020820
        ibeq    vi01, vi00, nextVertex
        ibne    kickWord, vi00, nextVertex
        fcand   vi01, 0x010410
        ibne    vi01, vi00, nextVertex
        fcor    vi01, 0xFDF7DF
        ibne    vi01, vi00, nextVertex
        fcor    vi01, 0xFFEFBE
        ibne    vi01, vi00, nextVertex
        fcor    vi01, 0xFFDF7D
        ibne    vi01, vi00, nextVertex
        fcor    vi01, 0xFFBEFB
        ibne    vi01, vi00, nextVertex
        fcor    vi01, 0xFF7DF7
        ibne    vi01, vi00, nextVertex

        ; ---- cut the triangle at the near plane ----
        move    vf27, vf24
        move    vf28, vf25
        move    vf29, vf26
        lq      vf31, -1(vi13)

        ; Turn it until P is the vertex furthest from the camera, the one with the largest w,
        ; where the fan starts: P - max(N, O) is negative in w while another is further. That
        ; vertex is never beyond the near plane.
furthest:
        max.w   others, vf28, vf29
        sub.w   others, vf27, others
        iaddiu  signOfW, vi00, 0x0010           ; the MAC flag for a negative w
        fmand   vi01, signOfW
        ibeq    vi01, vi00, startFan
        move    turned, vf27
        move    vf27, vf28
        move    vf28, vf29
        move    vf29, turned
        b       furthest

        ; Round the three edges, each P to N in its turn. How far a vertex is inside the plane
        ; is z + w, negative beyond it: the same answer as CLIP's flag, so the clipper and the
        ; loop above agree about every vertex. P goes into the fan if it is inside, and then the
        ; point where the edge crosses the plane if N is on the other side. The fan's vertices
        ; are written in clip space where their XYZ2s will be.
startFan:
        iadd    vi15, vi00, vi00
        iaddiu  edgesLeft, vi00, 3
        mfir.x  vf19, edgesLeft

edge:
        iaddiu  signOfW, vi00, 0x0010
        add.w   insideP, vf27, vf27[z]
        fmand   vi01, signOfW
        iadd    outP, vi01, vi00
        add.w   insideN, vf28, vf28[z]
        fmand   vi01, signOfW
        iadd    outN, vi01, vi00

        ibne    outP, vi00, afterP
        ilw.z   slot, 7(vi00)
        iadd    slot, slot, vi15
        iadd    slot, slot, vi15
        sq      vf27, 2(slot)
        iaddiu  vi15, vi15, 1

afterP:
        ibeq    outP, outN, afterCrossing
        ; Always from the inside vertex towards the outside one, so that two triangles that
        ; share the edge get the same point whichever way round they meet it: the inside vertex
        ; plus the part of the way to the other at which z + w reaches 0.
        ibne    outP, vi00, inwards
        sub.w   span, insideP, insideN
        div     q, insideP[w], span[w]
        sub     step, vf28, vf27
        mul     acc, vf27, vf00[w]
        madd    vf30, step, q
        b       crossed

inwards:
        sub.w   span, insideN, insideP
        div     q, insideN[w], span[w]
        sub     step, vf27, vf28
        mul     acc, vf28, vf00[w]
        madd    vf30, step, q

crossed:
        ilw.z   slot, 7(vi00)
        iadd    slot, slot, vi15
        iadd    slot, slot, vi15
        sq      vf30, 2(slot)
        iaddiu  vi15, vi15, 1

afterCrossing:
        move    turned, vf27
        move    vf27, vf28
        move    vf28, vf29
        move    vf29, turned
        mtir    edgesLeft, vf19[x]
        isubiu  edgesLeft, edgesLeft, 1
        mfir.x  vf19, edgesLeft
        ibne    edgesLeft, vi00, edge

        ; The fan's GIFtag with its vertex count, and then its vertices to GS space, last to
        ; first, by the loop's own instructions, each with the triangle's colour. ADC is clear:
        ; a fan's first two vertices draw nothing by themselves.
        lq      fanTag, 8(vi00)
        ilw.y   fanEnd, 7(vi00)
        ilw.z   fan, 7(vi00)
        ior     fanWord, vi15, fanEnd
        sq      fanTag, 0(fan)
        isw.x   fanWord, 0(fan)

fanVertex:
        ilw.z   slot, 7(vi00)
        iadd    slot, slot, vi15
        iadd    slot, slot, vi15
        lq      point, 0(slot)
        mul.xyz acc, point, gsScale
        madd.xyz fanScreen, gsOffset, point[w]
        div     q, vf00[w], point[w]
        mul.xyz fanScreen, fanScreen, q
        ftoi4.xyz fanScreen, fanScreen
        mfir.w  fanScreen, vi00
        sq      vf31, -1(slot)
        sq      fanScreen, 0(slot)
        isubiu  vi15, vi15, 1
        ibne    vi15, vi00, fanVertex

        ; The kick, which waits for the kick before it. The next fan goes to the other fan
        ; buffer: this one is the GIF's until the kick after it has begun.
        ilw.z   fan, 7(vi00)
        ilw.w   bothFans, 7(vi00)
        xgkick  fan
        isub    otherFan, bothFans, fan
        isw.z   otherFan, 7(vi00)

nextVertex:
        ibne    vi14, vi00, clipVertex
        b       finished

        --exit
        --endexit
