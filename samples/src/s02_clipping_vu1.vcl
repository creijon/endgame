; Copyright (c) 2026 Jon Creighton
; SPDX-License-Identifier: AFL-3.0
;
; s02_clipping_vu1: draws a .ems mesh (endgame/graphics/include/graphics/mesh.h) that has positions and
; colours, one packet each time the mesh's chain continues it ([t002], [t109]).
; - The strip: every triangle wholly inside the clip volume, as the packet has it.
; - THE CLIPPER, after the strip's kick: every triangle that crosses the clip volume, cut at the
;   planes it crosses and drawn as a fan.
;
; HOW IT RUNS: as s04_bunny_vu1.vcl does. The frame's MSCAL starts it at the top, where it loads
; the frame's constants into registers and stops (--cont); every MSCNT in the mesh's chain then
; continues it at "packet" with the packet's address in XTOP and its vertex count in XITOP.
;
; VU MEM, in qwords, shared with s02_clipping_vu1.h:
;   0..14            the constants, sent every frame:
;     0..3           object space to clip space, a column a qword
;     4              clip space to GS primitive space, the scale:  x y z, 0
;     5              and the offset, which is multiplied by w:     x y z, 0
;     6              the GIFtag: PRE, PRIM a Gouraud triangle strip, PACKED, NREG 2 = RGBAQ XYZ2
;     7              integers: x the offset of the output within a buffer, y 0x8000 (EOP),
;                    z the fan buffer the next fan goes to, w the two fan buffers' addresses
;                    added together. The clipper changes z after every fan.
;     8              the GIFtag of a fan: as 6, PRIM a Gouraud triangle fan
;     9              integers: x polygon buffer A, y polygon buffers A and B added together
;     10..14         the planes the clipper cuts at, near, right, left, top, bottom: (px py pz 1),
;                    inside where w + px x + py y + pz z >= 0
;   BASE.., BASE+OFFSET..    the VIF's two buffers. Each is a packet as the VIF unpacked it, groups
;                    of four vertices in 8 qwords:
;                        [x0 x1 x2 x3] [y0..] [z0..] [k0 k1 k2 k3] (r g b a) (r g b a) (..) (..)
;                    and then, at the offset in constant 7, what this program writes and kicks:
;                    the GIFtag and (RGBAQ, XYZ2) for each vertex.
;   above the two    two fan buffers of 17 qwords, each a GIFtag and (RGBAQ, XYZ2) for up to
;                    eight vertices; then polygon buffers A and B, 8 qwords each
;
; CLIP SPACE: inside is -w <= x, y, z <= w, which is what CLIP compares.
; - z: the near plane (z = -w) to the far plane (z = w), as perspective() makes it.
; - x and y: GS_REACH (2040) pixels each way from the screen's centre, the most the GS's 12.4
;   coordinates hold. The EE scales x and y down in the matrix; the scale in constant 4 is
;   GS_REACH. So the clip volume's sides are the guard band, and every vertex inside it can be
;   given to the GS.
;
; WHAT THE STRIP DRAWS. CLIP leaves six flags for a vertex, one for each plane it is outside of;
; the clipping flag register keeps the last four vertices' in 24 bits, the newest in the low six:
;     bit 0  x > w    1  x < -w    2  y > w    3  y < -w    4  z > w (far)    5  z < -w (near)
; - The triangle a vertex completes is that vertex and the two before it: the low 18 bits.
; - It is drawn only if all three are inside all six planes (FCAND 0x3FFFF) and the mesh's kick
;   word allows it. Otherwise ADC is set on its last vertex.
; - FCAND leaves 1 or 0 in VI01. Plus 0x7FFF, ORed with the kick word (0x8000 for a vertex that
;   draws nothing, mesh.h), that is bit 15 of the XYZ2's fourth word: ADC.
; - FCAND must read the register while its vertex's flags are the newest: no sooner than four
;   words after its CLIP, and before the next vertex's CLIP has taken effect. openvcl keeps to
;   both. A packet's first two vertices never draw, so what the register holds before them
;   does not matter.
;
; THE VERTICES are done one lane each, as in s04: the transform reads lane n of the position
; qwords through the broadcast field. Clip space to GS space is a multiply and an add on x, y and
; z (the offset by w, so that the divide still comes last), with Z left a sixteenth of its GS
; value so that one FTOI4 converts all three. The colours are the mesh's, already the integers
; the GS wants, and are copied. The XYZ2 is stored as SQ.xyz and ISW.w: openvcl can pair an FTOI4
; and an MFIR into one register and lose the MFIR.
;
; THE CLIPPER runs after a packet's kick, and only if a vertex of the packet was outside any
; plane. It goes through the packet a second time, a vertex at a time. A triangle is cut if the
; mesh draws it, a vertex is outside, and it is not left out for good:
; - left out for good: a vertex beyond the far plane, or all three outside one plane.
; The cut is Sutherland-Hodgman:
; - the planes are the ones a vertex is outside of, in the order near, right, left, top, bottom;
; - all four sides too when the near plane is crossed: behind the eye CLIP compares with |w|,
;   and its side flags say nothing about the part in front;
; - round each plane, every edge of the polygon so far, from the vertex before;
; - a crossing is always worked out from the inside vertex towards the outside one, so two
;   triangles that share an edge get the same point, to the last bit;
; - at most 3 + 5 = 8 vertices, sent as a triangle fan in the colour of the triangle's last
;   vertex (a triangle of the board is all one colour; shading would need the colours cut too).
; A fan is kicked as soon as it is made, so the fans of a packet follow its strip to the GS.
;
; Cost, from openvcl's report on what it scheduled, not measured on hardware:
; - the strip: 69 cycles a group of four, under 18 a vertex; 28 more a packet; 8 a frame for
;   the constants;
; - the clipper, written to be read, not to be fast: about 25 to 70 cycles for every vertex of a
;   packet it goes through; some 550 for a triangle cut at one side, three times that for one
;   through the near plane (all five planes).
;   openvcl --cost --cost-loop groupLoop=24 <build dir>/s02_clipping_vu1_prog.vsm
; (the label after the loop is there so that the report's figure for groupLoop is the loop's alone)

        .syntax new
        .name clipping_vu1
        .vu
        ; openvcl allocates from these; the clipper uses the rest by name, since what it keeps
        ; from one pass of its loops to the next openvcl does not see as still in use.
        .init_vf vf01-vf18
        .init_vi vi01-vi09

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
        iadd    tagAddress, vertexPtr, outputOffset
        iaddiu  outputPtr, tagAddress, 1

        ; The GIFtag with this packet's vertex count as NLOOP: the padding that fills the last
        ; group is transformed with the rest but not sent.
        lq      gifTag, 6(vi00)
        ior     tagWord, verticesLeft, endOfPacket
        sq      gifTag, 0(tagAddress)
        isw.x   tagWord, 0(tagAddress)

        iadd    anyOutside, vi00, vi00          ; set by any vertex's FCAND below

        ; The first group's positions. Every pass of the loop loads the next one's.
        lq      xs, 0(vertexPtr)
        lq      ys, 1(vertexPtr)
        lq      zs, 2(vertexPtr)

groupLoop:
        iaddiu  outputPtr, outputPtr, 8
        isubiu  verticesLeft, verticesLeft, 4

        ; Each vertex's clip and GS positions are in vf20..vf23 and vf24..vf27, by name: the
        ; clipper's registers, free until the kick. Given to openvcl, they all went to one
        ; register and the four vertices ran one after another (85 cycles a group, not 69).

        ; the colours, as they are
        lq      colour0, 4(vertexPtr)
        lq      colour1, 5(vertexPtr)
        lq      colour2, 6(vertexPtr)
        lq      colour3, 7(vertexPtr)
        sq      colour0, -8(outputPtr)
        sq      colour1, -6(outputPtr)
        sq      colour2, -4(outputPtr)
        sq      colour3, -2(outputPtr)

        ; ---- vertex 0 ----
        mul     acc, column0, xs[x]
        madd    acc, column1, ys[x]
        madd    acc, column2, zs[x]
        madd    vf20, column3, vf00[w]
        clipw.xyz vf20, vf20[w]
        div     q, vf00[w], vf20[w]
        mul.xyz acc, vf20, gsScale
        madd.xyz vf24, gsOffset, vf20[w]

        fcand   vi01, 0x03FFFF                  ; any of the three outside any plane
        ior     anyOutside, anyOutside, vi01
        iaddiu  adc0, vi01, 0x7FFF              ; bit 15 if one is
        ilw.x   kick0, 3(vertexPtr)
        ior     adc0, adc0, kick0               ; or if the mesh says so

        mul.xyz vf24, vf24, q
        ftoi4.xyz vf24, vf24
        sq.xyz  vf24, -7(outputPtr)
        isw.w   adc0, -7(outputPtr)

        ; ---- vertex 1 ----
        mul     acc, column0, xs[y]
        madd    acc, column1, ys[y]
        madd    acc, column2, zs[y]
        madd    vf21, column3, vf00[w]
        clipw.xyz vf21, vf21[w]
        div     q, vf00[w], vf21[w]
        mul.xyz acc, vf21, gsScale
        madd.xyz vf25, gsOffset, vf21[w]

        fcand   vi01, 0x03FFFF
        ior     anyOutside, anyOutside, vi01
        iaddiu  adc1, vi01, 0x7FFF
        ilw.y   kick1, 3(vertexPtr)
        ior     adc1, adc1, kick1

        mul.xyz vf25, vf25, q
        ftoi4.xyz vf25, vf25
        sq.xyz  vf25, -5(outputPtr)
        isw.w   adc1, -5(outputPtr)

        ; ---- vertex 2 ----
        mul     acc, column0, xs[z]
        madd    acc, column1, ys[z]
        madd    acc, column2, zs[z]
        madd    vf22, column3, vf00[w]
        clipw.xyz vf22, vf22[w]
        div     q, vf00[w], vf22[w]
        mul.xyz acc, vf22, gsScale
        madd.xyz vf26, gsOffset, vf22[w]

        fcand   vi01, 0x03FFFF
        ior     anyOutside, anyOutside, vi01
        iaddiu  adc2, vi01, 0x7FFF
        ilw.z   kick2, 3(vertexPtr)
        ior     adc2, adc2, kick2

        mul.xyz vf26, vf26, q
        ftoi4.xyz vf26, vf26
        sq.xyz  vf26, -3(outputPtr)
        isw.w   adc2, -3(outputPtr)

        ; ---- vertex 3 ----
        mul     acc, column0, xs[w]
        madd    acc, column1, ys[w]
        madd    acc, column2, zs[w]
        madd    vf23, column3, vf00[w]
        clipw.xyz vf23, vf23[w]
        div     q, vf00[w], vf23[w]
        mul.xyz acc, vf23, gsScale
        madd.xyz vf27, gsOffset, vf23[w]

        fcand   vi01, 0x03FFFF
        ior     anyOutside, anyOutside, vi01
        iaddiu  adc3, vi01, 0x7FFF
        ilw.w   kick3, 3(vertexPtr)
        ior     adc3, adc3, kick3

        mul.xyz vf27, vf27, q
        ftoi4.xyz vf27, vf27
        sq.xyz  vf27, -1(outputPtr)
        isw.w   adc3, -1(outputPtr)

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
        ibne    anyOutside, vi00, clipPass

finished:
        --cont
        b       packet

        ; ---- the clipper: only for a packet with a vertex outside the clip volume ----
        ;
        ; What it keeps from one pass of a loop to the next is in the registers that openvcl was
        ; not given (.init_vf, .init_vi at the top):
        ;
        ;   vf20 vf21 vf22 vf23   the group's x, y, z and kick qwords, turned a lane a vertex
        ;                         (MR32) so that the vertex in turn is always in x
        ;   vf24 vf25 vf26        the last three vertices in clip space, the newest in vf26
        ;   vf19                  integers: x the plane's qword in the constants, y the
        ;                         polygon's first vertex, z one past its last
        ;   vf27 vf30             an edge: the vertex before, and this one
        ;   vf28                  z how far the vertex before is inside the plane, w this one
        ;   vf29                  the plane
        ;   vf31                  the triangle's colour
        ;   vi10                  the address of the next vertex's colour
        ;   vi11                  the vertices of the packet still to come, padding too
        ;   vi12                  the planes to cut at, a bit each: near 1 ... bottom 16
        ;   vi13                  the plane's bit; in the fan, one past the polygon's last vertex
        ;   vi14                  the polygon's vertex in turn
        ;   vi15                  where the next vertex goes: in the new polygon, then the fan
clipPass:
        xtop    vi10
        xitop   vi11
        iaddiu  vi11, vi11, 3                   ; up to a whole group: the padding is never
        iaddiu  three, vi00, 3                  ; a triangle (mesh.h)
        iand    spare, vi11, three
        isub    vi11, vi11, spare
        move    vf25, vf00
        move    vf26, vf00
        move    vf20, vf00                      ; loaded with the first group: these four only
        move    vf21, vf00                      ; tell openvcl that they are written before they
        move    vf22, vf00                      ; are read
        move    vf23, vf00

clipVertex:
        ; a new group every fourth vertex: its qwords, and on to its colours
        iaddiu  three, vi00, 3
        iand    lane, vi11, three
        ibne    lane, vi00, sameGroup
        lq      vf20, 0(vi10)
        lq      vf21, 1(vi10)
        lq      vf22, 2(vi10)
        lq      vf23, 3(vi10)
        iaddiu  vi10, vi10, 4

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
        iaddiu  vi10, vi10, 1
        isubiu  vi11, vi11, 1

        ; Is the triangle this vertex completes one to cut? A vertex is outside, the mesh draws
        ; it, and it is not left out for good: a vertex beyond the far plane, or all three
        ; outside the same plane.
        fcand   vi01, 0x03FFFF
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

        ; The planes a vertex is outside of: bottom, top, left, right, then near in bit 0.
        fcand   vi01, 0x008208
        iadd    vi12, vi01, vi00
        fcand   vi01, 0x004104
        iadd    vi12, vi12, vi12
        iadd    vi12, vi12, vi01
        fcand   vi01, 0x002082
        iadd    vi12, vi12, vi12
        iadd    vi12, vi12, vi01
        fcand   vi01, 0x001041
        iadd    vi12, vi12, vi12
        iadd    vi12, vi12, vi01
        fcand   vi01, 0x020820
        iadd    vi12, vi12, vi12
        iadd    vi12, vi12, vi01
        ibeq    vi01, vi00, firstPolygon
        iaddiu  vi12, vi00, 0x1F                ; through the near plane: all four sides too

firstPolygon:
        ; the triangle, in polygon buffer A
        ilw.x   polygon, 9(vi00)
        sq      vf24, 0(polygon)
        sq      vf25, 1(polygon)
        sq      vf26, 2(polygon)
        iaddiu  polygonEnd, polygon, 3
        iaddiu  planeAt, vi00, 10
        mfir.x  vf19, planeAt
        mfir.y  vf19, polygon
        mfir.z  vf19, polygonEnd
        iaddiu  vi13, vi00, 1

plane:
        iand    cutHere, vi12, vi13
        ibeq    cutHere, vi00, nextPlane
        ; Round the polygon's edges, each from the vertex before, into the other buffer.
        mtir    planeAt, vf19[x]
        lq      vf29, 0(planeAt)
        mtir    vi14, vf19[y]
        mtir    polygonEnd, vf19[z]
        ilw.y   bothPolygons, 9(vi00)
        isub    vi15, bothPolygons, vi14
        lq      vf27, -1(polygonEnd)            ; the last vertex comes before the first
        mul.xyz along, vf27, vf29
        add.w   along, vf27, along[x]
        add.w   along, along, along[y]
        add.w   vf28, along, along[z]
        add.z   vf28, vf00, vf28[w]

edge:
        ; How far this vertex is inside the plane, and which of the two are outside: the MAC
        ; flags' signs of z (0x20, the vertex before) and w (0x10, this one).
        lq      vf30, 0(vi14)
        mul.xyz along, vf30, vf29
        add.w   along, vf30, along[x]
        add.w   along, along, along[y]
        add.w   vf28, along, along[z]
        add.zw  signs, vf28, vf00[x]
        iaddiu  signBits, vi00, 0x30
        fmand   outside, signBits
        ibeq    outside, vi00, keep             ; both inside: this vertex
        ibeq    outside, signBits, nextEdge     ; both outside: nothing
        iaddiu  leavingBit, vi00, 0x10
        ibeq    outside, leavingBit, leaving

        ; Coming in: the crossing, from this vertex towards the one before, then this vertex.
        sub.w   span, vf28, vf28[z]
        div     q, vf28[w], span[w]
        sub     step, vf27, vf30
        mul     acc, vf30, vf00[w]
        madd    crossing, step, q
        sq      crossing, 0(vi15)
        iaddiu  vi15, vi15, 1
        b       keep

leaving:
        ; Going out: the crossing, from the vertex before towards this one.
        sub.z   span, vf28, vf28[w]
        div     q, vf28[z], span[z]
        sub     step, vf30, vf27
        mul     acc, vf27, vf00[w]
        madd    crossing, step, q
        sq      crossing, 0(vi15)
        iaddiu  vi15, vi15, 1
        b       nextEdge

keep:
        sq      vf30, 0(vi15)
        iaddiu  vi15, vi15, 1

nextEdge:
        move    vf27, vf30
        add.z   vf28, vf00, vf28[w]
        mtir    polygonEnd, vf19[z]
        iaddiu  vi14, vi14, 1
        ibne    vi14, polygonEnd, edge

        ; The new polygon is the next plane's. Fewer than three vertices: nothing is left.
        ilw.y   bothPolygons, 9(vi00)
        mtir    polygon, vf19[y]
        isub    polygon, bothPolygons, polygon
        isub    count, vi15, polygon
        isubiu  count, count, 3
        ibltz   count, nextVertex
        mfir.y  vf19, polygon
        mfir.z  vf19, vi15

nextPlane:
        mtir    planeAt, vf19[x]
        iaddiu  planeAt, planeAt, 1
        mfir.x  vf19, planeAt
        iadd    vi13, vi13, vi13
        iaddiu  afterLast, vi00, 0x20
        ibne    vi13, afterLast, plane

        ; The fan's GIFtag with its vertex count, and then its vertices to GS space by the
        ; loop's own instructions, each with the triangle's colour. ADC is clear: a fan's
        ; first two vertices draw nothing by themselves.
        mtir    vi14, vf19[y]
        mtir    vi13, vf19[z]
        isub    count, vi13, vi14
        lq      fanTag, 8(vi00)
        ilw.y   fanEnd, 7(vi00)
        ilw.z   vi15, 7(vi00)
        ior     fanWord, count, fanEnd
        sq      fanTag, 0(vi15)
        isw.x   fanWord, 0(vi15)
        lq      vf31, -1(vi10)

fanVertex:
        lq      point, 0(vi14)
        mul.xyz acc, point, gsScale
        madd.xyz fanScreen, gsOffset, point[w]
        div     q, vf00[w], point[w]
        mul.xyz fanScreen, fanScreen, q
        ftoi4.xyz fanScreen, fanScreen
        sq      vf31, 1(vi15)
        sq.xyz  fanScreen, 2(vi15)
        isw.w   vi00, 2(vi15)
        iaddiu  vi14, vi14, 1
        iaddiu  vi15, vi15, 2
        ibne    vi14, vi13, fanVertex

        ; The kick, which waits for the kick before it. The next fan goes to the other fan
        ; buffer: this one is the GIF's until the kick after it has begun.
        ilw.z   fan, 7(vi00)
        ilw.w   bothFans, 7(vi00)
        xgkick  fan
        isub    otherFan, bothFans, fan
        isw.z   otherFan, 7(vi00)

nextVertex:
        ibne    vi11, vi00, clipVertex
        b       finished

        --exit
        --endexit
