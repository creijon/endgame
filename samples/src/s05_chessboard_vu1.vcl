; Copyright (c) 2026 Jon Creighton
; SPDX-License-Identifier: AFL-3.0
;
; s05_chessboard_vu1: draws a .ems mesh (endgame/graphics/include/graphics/mesh.h) that has positions and
; normals, one packet each time the mesh's chain continues it: lights the vertices as
; s04_bunny_vu1.vcl does, and, since the camera of s05 can be anywhere, leaves out every triangle
; that the GS could not be given. The chess pieces are drawn with it; the board has vertex
; colours and is drawn with s02_clipping_vu1.vcl, which is loaded beside this.
;
; HOW IT RUNS: as s04_bunny_vu1.vcl does. The MSCAL that starts a mesh runs the top, which loads
; the mesh's constants into registers and stops (--cont); every MSCNT in the mesh's chain then
; continues it at "packet" with the packet's address in XTOP and its vertex count in XITOP. It
; has no branch that is not relative, so it runs wherever in micro memory it is loaded.
;
; VU MEM, in qwords, shared with s05_chessboard_vu1.h:
;   0..13            the constants, sent for every mesh that is drawn:
;     0..3           object space to clip space, a column a qword
;     4              clip space to GS primitive space, the scale:  x y z, 0
;     5              and the offset, which is multiplied by w:     x y z, 0
;     6              to the light: unit x y z in object space, w the highlight's gate
;     7              to the viewer, times two: x y z in object space
;     8              (to the light) . (to the viewer), four times
;     9              ambient colour:  r g b in GS units and 128.0, the alpha every vertex gets
;     10             diffuse colour:  r g b 0, added in full where the surface faces the light
;     11             specular colour: r g b 0, added in full at the centre of the highlight
;     12             the GIFtag: PRE, PRIM a Gouraud triangle strip, PACKED, NREG 2 = RGBAQ XYZ2
;     13             integers: x the offset of the output within a buffer, y 0x8000 (EOP)
;   BASE.., BASE+OFFSET..    the VIF's two buffers. Each is a packet as the VIF unpacked it, groups
;                    of four vertices in 7 qwords:
;                        [x0 x1 x2 x3] [y0..] [z0..] [k0 k1 k2 k3] [nx0..] [ny0..] [nz0..]
;                    and then, at the offset in constant 13, what this program writes and kicks:
;                    the GIFtag and (RGBAQ, XYZ2) for each vertex.
;
; WHAT IS DRAWN. Clip space is where a vertex is inside the clip volume when -w <= x, y, z <= w,
; which is what CLIP compares: in z the near plane to the far plane, and in x and y not the
; screen but nearly the whole of the range the GS takes its coordinates in, some 2040 pixels
; either side of the screen's centre (s05_chessboard_vu1.h). CLIP leaves six flags for a vertex,
; one for each plane it is outside of, and the clipping flag register keeps the last four
; vertices' in 24 bits, the newest in the low six. The triangle a vertex completes is that vertex
; and the two before it, so its flags are the low 18 bits, and it is drawn only if none of them is
; set: FCAND with all 18. Then
;   - no vertex of a drawn triangle is nearer than the near plane, where the divide gives nothing
;     useful, or beyond the far plane, where Z would be negative;
;   - and none is outside the GS's range, where a coordinate comes back in on the other side of
;     the screen. That holds whatever the mesh is like: nothing is asked of its triangles' size,
;     as s02's microprogram has to ask.
; A triangle that is left out and should have been seen is one that crosses the near plane, or
; one with a corner on the screen and another more than 1700 pixels off it, which a triangle of a
; chess piece is only when the camera is all but touching it. Nothing is cut: the pieces'
; triangles are small, and a piece that the camera flies into opens along their edges. The GS's
; scissor cuts what is drawn at the screen's edges.
;
; The result of FCAND is 1 or 0. Added to 0x7FFF it is a number with bit 15 set when the triangle
; is to be left out; the vertex's kick word from the mesh (0x8000 for a vertex that begins a strip,
; mesh.h) is ORed in, and that is the XYZ2's fourth word, where bit 15 is ADC and the GS reads
; nothing else. FCAND has to read the register while its vertex's flags are the newest: no sooner
; than four words after its CLIP, and before the next vertex's CLIP has taken effect. openvcl
; keeps to both. A packet's first vertices see what the packet before left in the register, which
; does not matter: a packet's first two vertices never draw (mesh.h).
;
; THE ADC WORD IS STORED BY ITSELF, with ISW, and the XYZ2's other three words with SQ.xyz. s02 and
; s04 put it into the register's fourth field with MFIR and store the whole qword, and that would
; do here, but for where openvcl puts it: in the same word as the FTOI4 that writes the other
; three fields of the same register, and when the upper and the lower instruction of a word write
; one register the lower one's result is discarded, even if they write different fields (VU
; manual, 3.4.3). openvcl 0.4.0 does not know that. Two stores to different fields of a qword
; are both lower instructions and can come in either order.
;
; THE LIGHTING is s04's, on a whole group at a time, on the swizzled normals. With n the normal, l
; the unit vector to the light and v the unit vector to the viewer, all in object space,
;     lit    = max(n.l, 0)
;     r.v    = (n.l)(2 n.v) - l.v
;     shine  = max(min(r.v, gate * n.l), 0)^16
;     colour = ambient + diffuse * lit + specular * shine
; s04_bunny_vu1.vcl says why each is as it is. The viewer's direction is one for the whole mesh:
; the EE gives the direction from the mesh to the camera, which for something as small in the
; view as a chess piece is near enough for every vertex of it. The colours are in GS units and
; sum to no more than 255 a channel (the EE checks), so nothing is clamped before FTOI0.
;
; THE VERTICES are done one lane each: the transform reads lane n of the position qwords through
; the broadcast field. Clip space to GS space is a multiply and an add on x, y and z (the offset
; by w, so that the divide still comes last), with Z left a sixteenth of its GS value so that one
; FTOI4 converts all three.
;
; THE ORDER of the loop is for openvcl, as s04's is: the lighting's long chain and the four divides
; are threaded through the transforms, and each vertex's FCAND is written after the transform of
; the next, where its CLIP's four words have passed anyway.
;
; Cost, from openvcl's report on what it scheduled, not measured on hardware: 84 cycles a group of
; four with nothing stalled, 21 a vertex, against s04's 66 without the clip test; 27 more a
; packet, 16 before the loop and 11 after it; and 14 once a mesh for the constants. With a vertex
; done after another, as one reads it, it was 98.
;   openvcl --cost --cost-loop groupLoop=32 <build dir>/s05_chessboard_vu1_prog.vsm
; (the label after the loop is there so that the report's figure for groupLoop is the loop's alone)

        .syntax new
        .name chessboard_vu1
        .vu
        .init_vf_all
        .init_vi_all

        --enter
        --endenter

        ; ---- once a mesh: MSCAL ----
        lq      column0, 0(vi00)
        lq      column1, 1(vi00)
        lq      column2, 2(vi00)
        lq      column3, 3(vi00)
        lq      gsScale, 4(vi00)
        lq      gsOffset, 5(vi00)
        lq      toLight, 6(vi00)
        lq      toViewer2, 7(vi00)
        lq      lightDotViewer, 8(vi00)
        lq      ambient, 9(vi00)
        lq      diffuse, 10(vi00)
        lq      specular, 11(vi00)

        --cont

        ; ---- once a packet: MSCNT ----
packet:
        xtop    vertexPtr
        xitop   verticesLeft
        ilw.x   outputOffset, 13(vi00)
        ilw.y   endOfPacket, 13(vi00)
        iadd    tagAddress, vertexPtr, outputOffset
        iaddiu  outputPtr, tagAddress, 1

        ; The GIFtag with this packet's vertex count as NLOOP: the padding that fills the last
        ; group is transformed with the rest but not sent.
        lq      gifTag, 12(vi00)
        ior     tagWord, verticesLeft, endOfPacket
        sq      gifTag, 0(tagAddress)
        isw.x   tagWord, 0(tagAddress)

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

        ; vertex 0 to clip space
        mul     acc, column0, xs[x]
        madd    acc, column1, ys[x]
        madd    acc, column2, zs[x]
        madd    clip0, column3, vf00[w]

        ; n.l and 2 n.v for the four vertices
        mul     acc, nxs, toLight[x]
        madd    acc, nys, toLight[y]
        madd    nDotL, nzs, toLight[z]
        mul     acc, nxs, toViewer2[x]
        madd    acc, nys, toViewer2[y]
        madd    nDotV2, nzs, toViewer2[z]

        ; vertex 0's flags, and on towards the GS
        clipw.xyz clip0, clip0[w]
        div     q, vf00[w], clip0[w]
        mul.xyz acc, clip0, gsScale
        madd.xyz screen0, gsOffset, clip0[w]

        mul     cap, nDotL, toLight[w]          ; gate * n.l
        max     lit, nDotL, vf00[x]             ; vf00 is (0, 0, 0, 1)
        mul     acc, nDotL, nDotV2
        msub    rDotV, lightDotViewer, vf00[w]

        ; vertex 1, and what vertex 0's flags say
        mul     acc, column0, xs[y]
        madd    acc, column1, ys[y]
        madd    acc, column2, zs[y]
        madd    clip1, column3, vf00[w]
        fcand   vi01, 0x03FFFF                  ; any of the three outside any plane
        iaddiu  adc0, vi01, 0x7FFF              ; bit 15 if so
        ilw.x   kick0, 3(vertexPtr)
        ior     adc0, adc0, kick0               ; or if the mesh says so
        isw.w   adc0, -7(outputPtr)
        clipw.xyz clip1, clip1[w]
        mul.xyz screen0, screen0, q
        div     q, vf00[w], clip1[w]
        mul.xyz acc, clip1, gsScale
        madd.xyz screen1, gsOffset, clip1[w]

        mini    capped, rDotV, cap
        max     shine1, capped, vf00[x]
        ftoi4.xyz screen0, screen0
        mul     shine2, shine1, shine1

        ; vertex 2
        mul     acc, column0, xs[z]
        madd    acc, column1, ys[z]
        madd    acc, column2, zs[z]
        madd    clip2, column3, vf00[w]
        fcand   vi01, 0x03FFFF
        iaddiu  adc1, vi01, 0x7FFF
        ilw.y   kick1, 3(vertexPtr)
        ior     adc1, adc1, kick1
        isw.w   adc1, -5(outputPtr)
        clipw.xyz clip2, clip2[w]
        mul.xyz screen1, screen1, q
        div     q, vf00[w], clip2[w]
        mul.xyz acc, clip2, gsScale
        madd.xyz screen2, gsOffset, clip2[w]

        mul     shine4, shine2, shine2
        ftoi4.xyz screen1, screen1

        ; vertex 3
        mul     acc, column0, xs[w]
        madd    acc, column1, ys[w]
        madd    acc, column2, zs[w]
        madd    clip3, column3, vf00[w]
        mul     shine8, shine4, shine4
        fcand   vi01, 0x03FFFF
        iaddiu  adc2, vi01, 0x7FFF
        ilw.z   kick2, 3(vertexPtr)
        ior     adc2, adc2, kick2
        isw.w   adc2, -3(outputPtr)
        clipw.xyz clip3, clip3[w]
        mul.xyz screen2, screen2, q
        div     q, vf00[w], clip3[w]
        mul.xyz acc, clip3, gsScale
        madd.xyz screen3, gsOffset, clip3[w]

        mul     shine, shine8, shine8
        ftoi4.xyz screen2, screen2

        ; the colours: lane n of lit and of shine scales the diffuse and the specular colour
        mul     acc, ambient, vf00[w]
        madd    acc, diffuse, lit[x]
        madd    colour0, specular, shine[x]
        mul     acc, ambient, vf00[w]
        madd    acc, diffuse, lit[y]
        madd    colour1, specular, shine[y]
        fcand   vi01, 0x03FFFF
        iaddiu  adc3, vi01, 0x7FFF
        ilw.w   kick3, 3(vertexPtr)
        ior     adc3, adc3, kick3
        isw.w   adc3, -1(outputPtr)
        mul.xyz screen3, screen3, q
        mul     acc, ambient, vf00[w]
        madd    acc, diffuse, lit[z]
        madd    colour2, specular, shine[z]
        mul     acc, ambient, vf00[w]
        madd    acc, diffuse, lit[w]
        madd    colour3, specular, shine[w]
        ftoi4.xyz screen3, screen3

        ftoi0   colour0, colour0
        ftoi0   colour1, colour1
        ftoi0   colour2, colour2
        ftoi0   colour3, colour3

        ; x, y and z only: the fourth word of each XYZ2 is the ADC word, stored above
        sq.xyz  screen0, -7(outputPtr)
        sq      colour0, -8(outputPtr)
        sq.xyz  screen1, -5(outputPtr)
        sq      colour1, -6(outputPtr)
        sq.xyz  screen2, -3(outputPtr)
        sq      colour2, -4(outputPtr)
        sq      colour3, -2(outputPtr)
        sq.xyz  screen3, -1(outputPtr)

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
        xtop    kickAddress
        ilw.x   outputOffset, 13(vi00)
        iadd    kickAddress, kickAddress, outputOffset
        xgkick  kickAddress

        --cont
        b       packet

        --exit
        --endexit
