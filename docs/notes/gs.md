# Graphics Synthesizer (GS) reference notes

Source: *GS User's Manual* v6.0 (April 2002), cited as (GS p.NN) by PDF page (PDF page == printed footer page), and *GS User's Manual Supplement* v6.0, cited as (GSS p.NN). Physical addresses of privileged registers and the GIF IMAGE/ADC facts come from the *EE User's Manual* v6.0 §2.2.3 and §7.5 (cited as EE p.NN where used).

Project context: VU1 builds GIF packets (PRIM + per-vertex RGBAQ/XYZ2 for Gouraud strips and fans) and XGKICKs them to the GS; the EE sets up two PSMCT32 frame buffers plus a Z buffer, clears them, draws, and flips with the PCRTC. Everything a coder needs for that path is here; texture mapping is covered in full for the later textured stage.

Notation: bit fields are written `name[hi:lo]`. Fixed-point formats follow the manual's `int s:i:f` = sign bits : integer bits : fraction bits (GS p.99). All general registers are 64-bit, write-only.

---

## 1. Overview

### 1.1 Block diagram in words (GS p.16-17)

```
Host bus <-> Host Interface -> Setup/Rasterizing (DDA) -> Pixel Pipeline x16 -> Memory Interface <-> Local Memory (4 MB DRAM)
                                                                                      |                    |
                                                                                 Frame page buffer    Texture page buffer
                                                                                      |                    |
                                                             PCRTC (display function block) <- Local Memory -> Video Out
```

| Block | Role |
|---|---|
| Host interface | Receives register writes (vertex data, environment) and buffer-transfer data from the host (EE via GIF). Contains a 32-stage input FIFO for general-register writes (GSS p.22); privileged-register writes bypass the FIFO. |
| Setup / Rasterizing | Computes DDA initial values and gradients (RGBA, Z, STQ/UV, fog) from vertex info; the DDA generates 8 or 16 pixels per cycle and performs scissoring. |
| Pixel pipeline x16 | Texture mapping, fogging, antialiasing, pixel tests, alpha blending, formatting. Up to 16 pixels concurrently. |
| Memory interface | Reads/writes local memory: writes RGBA+Z at end of pixel op, reads frame/Z values for tests and blending, reads RGBA for display. |
| Local memory | 4 MB (32 Mbit) embedded DRAM: frame buffer, Z buffer, textures, CLUTs in one unified space. 1024-bit read port + 1024-bit write port for frame/Z, separate 512-bit port for texture reads. Two 8 KB page buffers (frame+Z, texture), concurrently accessible (GS p.15). |
| PCRTC | Reads frame memory in scan order, two independent rectangular read circuits, merge circuit, DAC. NTSC/PAL/VESA/DTV, interlace or progressive. |

Bandwidth (GS p.15): frame buffer 38.4 GB/s (1024 bits x 150 MHz x 2), texture 9.6 GB/s (512 bits x 150 MHz), DRAM->page buffer 8192 bits per cycle max, host/local buffer transfer 1.2 GB/s max.

### 1.2 Headline features (GS p.14)

Primitives: Point, Line, LineStrip, Triangle, TriangleStrip, TriangleFan, Sprite. Flat/Gouraud shading. 32-bit internal colour precision (8 bits each RGBA). Texture: perspective-correct, bilinear/trilinear, MIPMAP (7 levels), wrap modes; 16/24/32-bit direct or 4/8-bit CLUT textures. Z buffer 16/24/32-bit "without speed decrease". Alpha blending without speed decrease. Edge antialiasing (AA1) for lines and triangles. Per-pixel fog. Scissoring in hardware. Two full drawing-environment contexts (CTXT) so two environments can be interleaved without save/restore.

### 1.3 Maximum performance (GS p.18)

Pixel write rate (32-bit pixels, Z on, alpha blend on): **2.4 Gpixel/s untextured (16 px/cycle), 1.2 Gpixel/s textured (8 px/cycle)** at 150 MHz.

Setup (preprocessor) limits, cycles per primitive at 150 MHz:

| Primitive | Texture | Shading | Fog | AA1 | Cycles | Rate |
|---|---|---|---|---|---|---|
| Triangle | off | flat | any | off | 2 | 75 M/s |
| Triangle | on | flat/Gouraud | off | off | 4 | 37.5 M/s |
| Triangle | on | flat/Gouraud | on | off | 5 | 30 M/s |
| Triangle | any | Gouraud | off | off | 4 | 37.5 M/s |
| Triangle | any | Gouraud | on | off | 5 | 30 M/s |
| Triangle | off | flat | any | on | 6 | 25 M/s |
| Triangle | on | flat/Gouraud | off | on | 8 | 18 M/s |
| Triangle | on | flat/Gouraud | on | on | 9 | 16 M/s |
| Triangle | any | Gouraud | off | on | 8 | 18 M/s |
| Triangle | any | Gouraud | on | on | 9 | 16 M/s |
| Line | on | flat/Gouraud | off | off | 4 | 37.5 M/s |
| Line | on | flat/Gouraud | on | off | 5 | 30 M/s |
| Line | off | flat | any | on | 6 | 25 M/s |
| Line | on | flat/Gouraud | off | on | 7 | 21 M/s |
| Sprite | any | flat/Gouraud | any | off | 3 | 50 M/s |
| Point | any | flat/Gouraud | any | off | 1 | 150 M/s |

So for this project (untextured Gouraud triangles, no fog, no AA1): 4 cycles per triangle = 37.5 M tri/s setup bound. Penalty: if the Z difference between a primitive's vertices exceeds 2^16, extra cycles are needed (GS p.18).

### 1.4 Drawing contexts

13 environment registers exist twice (`_1` / `_2`): FRAME, ZBUF, TEX0, TEX1, TEX2, MIPTBP1, MIPTBP2, CLAMP, TEST, ALPHA, XYOFFSET, SCISSOR, FBA (GS p.98). The PRIM/PRMODE `CTXT` bit selects which set a primitive uses; it can be switched per primitive or even mid-strip via PRMODE (GS p.47-49). Everything else (PRMODECONT, TEXCLUT, SCANMSK, TEXA, FOGCOL, DIMX, DTHE, COLCLAMP, PABE) is global.

---

## 2. Local memory

### 2.1 Address space and units (GS p.21, p.162)

- 4 MB, addressed linearly in **32-bit words**: word addresses 0x00000-0xFFFFF.
- Three access units, all format-dependent rectangles in 2-D:

| Unit | Size | Who points at it | Count in 4 MB |
|---|---|---|---|
| Page | 8 KB (2048 words) | FRAME.FBP, ZBUF.ZBP (page boundaries; same as a DRAM page, no page break inside a page) | 512 |
| Block | 256 bytes (64 words) | TEX0.TBP0, MIPTBP1/2.TBPn, BITBLTBUF.SBP/DBP, TEX0.CBP | 16 384 (32 per page) |
| Column | 64 bytes (512 bits) | internal; one column of frame+Z is read or written in one cycle (2048 bits total) | 65 536 (4 per block) |

Buffer base-pointer units (GS p.21, verified against each register's description):

| Register field | Unit | Formula | Width |
|---|---|---|---|
| FRAME.FBP | 2048 words (= 8 KB page) | FBP = word_address / 2048 | 9 bits (0-511) |
| ZBUF.ZBP | 2048 words | ZBP = word_address / 2048 | 9 bits |
| TEX0.TBP0, MIPTBPn.TBPn | 64 words (= 256 B block) | TBP = word_address / 64 | 14 bits (0-16383) |
| TEX0/TEX2.CBP | 64 words | CBP = word_address / 64 | 14 bits |
| BITBLTBUF.SBP/DBP | 64 words | = word_address / 64 | 14 bits |
| DISPFB.FBP | 2048 words | = word_address / 2048 | 9 bits |
| EXTBUF.EXBP | 64 words | = word_address / 64 | 14 bits |

Buffer widths: FRAME.FBW, DISPFB.FBW, TEX0.TBW, MIPTBPn.TBWn, BITBLTBUF.SBW/DBW, EXTBUF.EXBW, TEXCLUT.CBW are all **width in pixels / 64** (6 bits). FBW and SBW/DBW valid range is 1-32 (GS p.101, p.110). Texture buffer width must be a multiple of 64 texels, and **a multiple of 128 texels for PSMT8/PSMT4** (GS p.27); MIPTBP widths below 64 are set to 1 (GS p.113).

Byte conversions: page = 8192 B; a 640x448 PSMCT32 frame = 640*448*4 = 1 146 880 B = 140 pages exactly (10 pages wide x 14 high). Frame-buffer height is not a register field; it is whatever you draw/scissor (GS p.23).

### 2.2 Pixel/texel/Z storage formats and codes (GS p.22, 25, 29, 101)

The 6-bit PSM code is shared by FRAME.PSM, TEX0.PSM, BITBLTBUF.SPSM/DPSM. ZBUF.PSM and TEX0.CPSM use the low 4 bits only; DISPFB.PSM uses 5 bits.

| Name | Code (bin) | Code (hex) | bits/pixel | Layout in a 32-bit word | Use |
|---|---|---|---|---|---|
| PSMCT32 | 000000 | 0x00 | 32 | A[31:24] B[23:16] G[15:8] R[7:0] | frame, texture, CLUT |
| PSMCT24 | 000001 | 0x01 | 24 (in 32) | [31:24] unused, B G R | frame, texture |
| PSMCT16 | 000010 | 0x02 | 16 | two RGBA16: A[15] B[14:10] G[9:5] R[4:0], upper half [31:16] | frame, texture, CLUT |
| PSMCT16S | 001010 | 0x0A | 16 | as PSMCT16, different block swizzle | frame, texture, CLUT |
| PSMT8 | 010011 | 0x13 | 8 | four 8-bit indices | texture only |
| PSMT4 | 010100 | 0x14 | 4 | eight 4-bit indices | texture only |
| PSMT8H | 011011 | 0x1B | 8 (in 32) | index in [31:24], rest unused | texture only |
| PSMT4HL | 100100 | 0x24 | 4 (in 32) | index in [27:24] | texture only |
| PSMT4HH | 101100 | 0x2C | 4 (in 32) | index in [31:28] | texture only |
| PSMZ32 | 110000 | 0x30 | 32 | Z[31:0] | Z buffer (ZBUF.PSM = 0000) |
| PSMZ24 | 110001 | 0x31 | 24 (in 32) | Z[23:0] | Z buffer (ZBUF.PSM = 0001) |
| PSMZ16 | 110010 | 0x32 | 16 | two Z16 | Z buffer (ZBUF.PSM = 0010) |
| PSMZ16S | 111010 | 0x3A | 16 | two Z16, different swizzle | Z buffer (ZBUF.PSM = 1010) |

Colour formats: RGBA32 (8/8/8/8), RGB24, RGBA16 (A1 B5 G5 R5), IDTEX8, IDTEX4 (GS p.22). The "not used" bits of PSMCT24/PSMT8H/PSMT4HL/PSMT4HH are independent, so e.g. a PSMCT24 texture and a PSMT8H texture can share the same memory (GS p.29). Frame-buffer PSM values 0x13-0x2C are reserved (not allowed) (GS p.110). Alpha convention everywhere: **0x80 = 1.0** (so 0xFF is >1.0 and is clamped in blends).

### 2.3 Frame-buffer / Z-buffer format pairing (GS p.26)

Frame format and Z format must be from the same group:

| Group 1 | Group 2 |
|---|---|
| PSMCT32, PSMCT24, PSMCT16S with PSMZ32, PSMZ24, PSMZ16S | PSMCT16 with PSMZ16 |

Examples from the manual: CT32+Z24 yes, CT32+Z16 **no**, CT32+Z16S yes, CT16+Z24 **no**, CT16S+Z24 yes, CT16+Z16 yes. The Z buffer has the same width and height as the frame buffer and the same coordinate system (GS p.26); ZBUF has no width field.

### 2.4 Page / block / column geometry per format (GS p.162-169)

| Format | Page W x H (px) | Block W x H | Column W x H | Blocks per page |
|---|---|---|---|---|
| PSMCT32, PSMCT24, PSMZ32, PSMZ24, (PSMT8H, PSMT4HL, PSMT4HH) | 64 x 32 | 8 x 8 | 8 x 2 | 8 x 4 |
| PSMCT16, PSMCT16S, PSMZ16, PSMZ16S | 64 x 64 | 16 x 8 | 16 x 2 | 4 x 8 |
| PSMT8 | 128 x 64 | 16 x 16 | 16 x 4 | 8 x 4 |
| PSMT4 | 128 x 128 | 32 x 16 | 32 x 4 | 4 x 8 |

Pages are laid out in the buffer in row-major order, FBW pages per row (GS p.163): with FBW=10 (640 px), page n is at page-row n/10, page-column n%10. Data with the same block and column number in the same page is the same memory regardless of format (GS p.164).

Block order inside a page (numbers are block indices 0-31; each cell is one block; reading left-to-right across the page width):

PSMCT32 / PSMCT24 (also PSMT8H/4HL/4HH) - 64x32 px page, blocks 8 px wide (GS p.164):
```
 0  1  4  5 16 17 20 21
 2  3  6  7 18 19 22 23
 8  9 12 13 24 25 28 29
10 11 14 15 26 27 30 31
```
PSMZ32 / PSMZ24 (GS p.164):
```
24 25 28 29  8  9 12 13
26 27 30 31 10 11 14 15
16 17 20 21  0  1  4  5
18 19 22 23  2  3  6  7
```
PSMCT16 - 64x64 px page, blocks 16 px wide (GS p.165):
```
 0  2  8 10
 1  3  9 11
 4  6 12 14
 5  7 13 15
16 18 24 26
17 19 25 27
20 22 28 30
21 23 29 31
```
PSMZ16 (GS p.165):
```
24 26 16 18
25 27 17 19
28 30 20 22
29 31 21 23
 8 10  0  2
 9 11  1  3
12 14  4  6
13 15  5  7
```
PSMCT16S (GS p.165):
```
 0  2 16 18
 1  3 17 19
 8 10 24 26
 9 11 25 27
 4  6 20 22
 5  7 21 23
12 14 28 30
13 15 29 31
```
PSMZ16S (GS p.165):
```
24 26  8 10
25 27  9 11
16 18  0  2
17 19  1  3
28 30 12 14
29 31 13 15
20 22  4  6
21 23  5  7
```
PSMT8 - 128x64 px page, blocks 16x16 (GS p.166): same pattern as PSMCT32:
```
 0  1  4  5 16 17 20 21
 2  3  6  7 18 19 22 23
 8  9 12 13 24 25 28 29
10 11 14 15 26 27 30 31
```
PSMT4 - 128x128 px page, blocks 32x16 (GS p.168): same pattern as PSMCT16:
```
 0  2  8 10
 1  3  9 11
 4  6 12 14
 5  7 13 15
16 18 24 26
17 19 25 27
20 22 28 30
21 23 29 31
```

Note the Z formats are the colour patterns with the block numbers XOR'd by 24 (CT32 block b <-> Z32 block b^24 in the same place); this is why a Z buffer and frame buffer of the same size interleave well in DRAM.

Columns in a block: 4 columns stacked vertically (COLUMN 0 at the top). Word order inside a PSMCT32 column (8x2 px; numbers are word offsets) (GS p.164):
```
 0  1  4  5  8  9 12 13
 2  3  6  7 10 11 14 15
```
PSMCT16 column (16x2): the same 8x2 word pattern, low halfword holds the left 8 px and high halfword the right 8 px of each row (GS p.166). PSMT8 and PSMT4 columns use the 8x2 word pattern replicated per byte/nibble lane, and the lane order swaps between columns 0/2 and 1/3 (GS p.167, p.169). §8.6 (GS p.172-175) gives the exact PSMT4/PSMT8/PSMT16 -> PSMCT32 column-permutation tables for uploading indexed textures as 32-bit data; copy from the manual if needed, not reproduced here.

Pointing a texture base at a block that is not a page start (GS p.171): the pointed block becomes the top-left of the texture's 2-D space; block order continues as if from a page start, wrapping into the next page. E.g. TBP0 at block 1 of a PSMCT32 page gives the layout `1 2 5 6 17 18 21 22 / 3 4 7 8 19 20 23 24 / 9 10 13 14 25 26 29 30 / 11 12 15 16 27 28 31 0(next page)`.

Occupied area (GS p.170): an 8x8 PSMCT32 texture occupies block 0 only; 8x16 occupies blocks 0 and 2; 8x32 occupies 0,2,8,10; 32x32 occupies blocks 0-15. Use this to pack small textures between buffers.

### 2.5 Coordinate systems (GS p.23-24)

- **Primitive coordinate system**: X,Y are unsigned 12.4 fixed point, 0 to 4095.9375. All vertex XY values are in this space.
- **Window coordinate system**: origin at the top-left of the frame buffer; memory addresses are computed from it. `Wx = Px - OFX`, `Wy = Py - OFY` with (OFX, OFY) from XYOFFSET_n (12.4).
- Pixel centres are at integer window coordinates (fractional part 0) (GS p.24). Texel centres are at fractional part 0.5 (GS p.28).
- Convention for this project: `XYOFFSET = ((2048 - W/2) << 4, (2048 - H/2) << 4)` so that primitive (2048.0, 2048.0) is the screen centre and VU1 can output `screen_xy + 2048` with +/-2048 px of guard band before the unsigned 12.4 range is left. (Convention, not manual text; the manual gives only the formula above.)

### 2.6 Z values (GS p.22, 26)

Z32 = 32-bit, Z24 = 24-bit, Z16 = 16-bit unsigned integers. XYZ2/XYZ3 carry a 32-bit Z; XYZF2/XYZF3 carry only 24 bits of Z (plus 8-bit fog). The depth test passes on GEQUAL/GREATER only, i.e. **larger Z = nearer** by default: clear Z to 0 and emit Z that increases toward the camera, or invert in the projection.

### 2.7 Texture buffer coordinates (GS p.27-28)

- Texture width/height are powers of two, 1..1024 texels, independent of buffer width. TW/TH are log2 sizes.
- STQ: homogeneous (S,T,Q), s = S/Q, t = T/Q in [0,1] across the texture; floats with the low 8 mantissa bits dropped.
- UV: texel coordinates, unsigned 12.4 (int 0:10:4 in the UV register, i.e. 0..1023.9375), 1.0 = one texel.

### 2.8 CLUT buffer (GS p.30-31, 55-57)

- CLUT entries use pixel formats: CSM1 allows CPSM = PSMCT32, PSMCT16, PSMCT16S; CSM2 allows **PSMCT16 only**.
- CBP in 64-word units. 16 entries for IDTEX4, 256 for IDTEX8.
- **CSM1** (fast): entries laid out as a 2-D image at the buffer start. IDTEX4: 8x2 (index 0-7 row 0, 8-f row 1). IDTEX8: 16x16, but in the **swizzled 8x2-cell order**: row 0 holds 00-07 then 10-17, row 1 holds 08-0f then 18-1f, row 2 holds 20-27, 30-37, row 3 holds 28-2f, 38-3f, ... (i.e. each 8x2 cell is 16 consecutive indices; cells go left-to-right then down). Must start at X=Y=0 of the buffer.
- **CSM2**: entries in a 1-D row (width 16 or 256, height 1) at a position given by TEXCLUT (CBW, COU, COV); several CLUTs can share one big buffer; slower to load.
- Temporary (on-chip) CLUT buffer: 1 KB = 256 x 32-bit or 512 x 16-bit entries. CSA (0-15 for 32-bit CPSM, 0-31 for 16-bit) selects an offset of CSA*16 entries. Loads happen when TEX0 or TEX2 is written, per CLD (see TEX0). Internal CBP0/CBP1 cache tags work only in CSM1.
- After storing CLUT data in local memory, a TEXFLUSH is required before the first load (GS p.55).

---

## 3. Drawing function

### 3.1 Pipeline order (GS p.34-35)

Host interface -> Setup -> Rasterizing/DDA (scissor) -> Texture mapping + texture function -> Fogging -> Antialiasing -> Pixel tests (alpha, dest alpha, depth) -> Alpha blending -> Formatting (dither, clamp, alpha correction, format conversion, mask) -> Memory interface. Note that blending etc. are computed even for pixels that failed a test; the failure only suppresses the final write (GS p.66).

### 3.2 Primitive types and PRIM (GS p.36-38, p.116)

| PRIM[2:0] | Type | Vertices consumed per draw | Vertex queue behaviour |
|---|---|---|---|
| 000 | Point | 1 | each kick draws |
| 001 | Line | 2 | pairs (1-2), (3-4), ... |
| 010 | LineStrip | 2 then 1 | (1-2), (2-3), (3-4) ... last vertex kept |
| 011 | Triangle | 3 | (1-2-3), (4-5-6), ... |
| 100 | TriangleStrip | 3 then 1 | (1-2-3), (2-3-4), (3-4-5) ... last two kept |
| 101 | TriangleFan | 3 then 1 | (1-2-3), (1-3-4), (1-4-5) ... first and last kept |
| 110 | Sprite | 2 | diagonal corners (1-2), (3-4), ... |
| 111 | prohibited | | |

PRIM attribute bits: IIP[3] 0=flat 1=Gouraud; TME[4] texture on; FGE[5] fog on; ABE[6] alpha blend on; AA1[7] antialias on; FST[8] 0=STQ 1=UV; CTXT[9] 0=context 1, 1=context 2; FIX[10] 1 = fragment values (RGBA, F, STQ) not interpolated by DDA ("fixed"). Point and Sprite are always flat-shaded with AA1 off (GS p.38). FST=1 disables perspective correction.

Writing PRIM also **resets the vertex queue** (GS p.38, p.116), so every strip/fan begins with a PRIM write.

PRMODECONT.AC (0x1a): AC=1 -> attribute bits come from PRIM; AC=0 -> from PRMODE (0x1b, same bit positions 3-10, no type field) so attributes can change mid-strip (GS p.117-118). Note: the example in §3.2.6 (GS p.43) says "PRMODECONT AC=1" then uses PRMODE; this contradicts the register definition (GS p.118) and the second example (GS p.49, AC=0). The register definition wins: **AC=0 to use PRMODE**.

### 3.3 Vertex registers and the kick rule (GS p.38-43)

| Register | Addr | Vertex kick | Drawing kick |
|---|---|---|---|
| XYZ2 | 0x05 | yes | yes |
| XYZF2 | 0x04 | yes | yes |
| XYZ3 | 0x0d | yes | no |
| XYZF3 | 0x0c | yes | no |
| RGBAQ | 0x01 | no | no |
| ST | 0x02 | no | no |
| UV | 0x03 | no | no |
| FOG | 0x0a | no | no |

Procedure: write PRIM; for each vertex write its attributes (RGBAQ, ST/UV, FOG) **then** XYZ2/XYZF2. The XYZ write copies the currently held attribute values plus XYZ into the vertex queue and advances it; when the queue holds enough vertices for the primitive type, drawing starts. XYZ3/XYZF3 advance the queue without drawing: in a strip this skips exactly one triangle while keeping vertex order (GS p.42). In GIF PACKED mode the XYZ2/XYZF2 descriptor has an **ADC** bit: 0 routes the data to XYZ2/XYZF2 (draw), 1 routes it to XYZ3/XYZF3 (no draw) (EE p.154).

Enabled vertex info (GS p.43): for Sprite, Z and F of the first vertex are ignored, the second vertex's are used. For flat shading the colour written immediately before each drawing kick is used (so a flat-shaded strip can still be per-triangle coloured by writing RGBAQ before each XYZ2).

Register order rule (GS p.43): the pipeline preserves input order, so register writes never overtake drawing and host->local transfers never overtake earlier primitives. The one exception that needs explicit action is the texture page buffer: issue TEXFLUSH before using freshly transferred/drawn data as texture or CLUT.

### 3.4 Primitive drawing rules (GS p.44-46)

- Point: the pixel nearest the XY coordinate is drawn.
- Line/LineStrip: pixels whose area the line passes through are drawn, **except the end point**; shared endpoints in a strip are drawn once; lines never break.
- Triangles: a pixel whose centre lies exactly on an edge is drawn if the edge is a **left** edge or a **top** (horizontal) edge, and not drawn for right/bottom edges. Shared edges therefore produce neither gaps nor double-drawn pixels.
- Sprite: rectangle between the two diagonal vertices; top and left edges inclusive, bottom and right exclusive. A sprite from (x0,y0) to (x1,y1) in 12.4 at integer pixel positions covers pixels x0..x1-1, y0..y1-1. For a full-screen clear use (0,0)-(W,H) in window units, i.e. OFX+0..OFX+W<<4.

### 3.5 Drawing environment registers (GS p.47)

| Register | Per-context | Purpose |
|---|---|---|
| XYOFFSET | yes | primitive -> window offset |
| PRMODECONT | no | PRIM vs PRMODE attribute source |
| TEX0, TEX1, TEX2 | yes | texture buffer/sampling/CLUT |
| CLAMP | yes | wrap modes |
| TEXCLUT | no | CSM2 CLUT position |
| SCANMSK | no | odd/even raster mask |
| MIPTBP1, MIPTBP2 | yes | mip base pointers |
| TEXA | no | alpha expansion for 16/24-bit texels |
| FOGCOL | no | fog colour |
| SCISSOR | yes | scissor box |
| ALPHA | yes | blend equation |
| DIMX, DTHE | no | dither matrix / enable |
| COLCLAMP | no | clamp vs wrap of 9-bit colour |
| TEST | yes | alpha/dest-alpha/depth tests |
| PABE | no | per-pixel blend enable by alpha MSB |
| FBA | yes | alpha MSB correction |
| FRAME | yes | frame buffer |
| ZBUF | yes | Z buffer |

Once set, an environment persists across primitives and can be changed mid-strip (GS p.47).

### 3.6 Texture mapping (GS p.50-63)

**Flow** (GS p.50): DDA gives RGBA, (U,V) or (S,T,Q); s=S/Q, t=T/Q; u = s*USIZE, v = t*VSIZE (USIZE = 2^TW, VSIZE = 2^TH); wrap mode -> address; texel read through the texture page buffer; bit expansion/CLUT; filter (point/bilinear); texture function (MODULATE/DECAL/HIGHLIGHT/HIGHLIGHT2) with the fragment colour -> pixel colour.

**Texture page buffer invalidation** (GS p.51, p.131): write any value to TEXFLUSH (0x3f) when starting to use (a) data transferred from the host or within local memory as texture, (b) CLUT data newly stored in the CLUT buffer, or (c) an image produced by drawing, as a texture. TEXFLUSH waits for the current drawing to finish, invalidates the page buffer, and later drawing starts after that. The §3.4.13 procedure (GS p.63) is: upload texture; upload CLUT; TEXCLUT if CSM2; **TEXFLUSH (once)**; TEXA; TEX1; TEX0; MIPTBP1; MIPTBP2; then per primitive PRIM, ST/UV, RGBAQ, XYZF.

**TEX0 fields** (GS p.125-126): TBP0 (64-word units), TBW (64-texel units, same width the texture was uploaded with, not the texture size), PSM, TW/TH (log2, max 10), TCC (0 RGB: texture alpha ignored and fragment alpha passes; 1 RGBA: texture alpha used, TEXA supplies alpha for RGB24/RGBA16), TFX, CBP, CPSM, CSM, CSA, CLD. Bilinear/trilinear requires texture size >= 8x8 (GS p.51, p.126); textures 4 texels or smaller in a dimension give wrong results with bilinear/trilinear (GS p.62).

**Coordinate range** (GS p.52): u,v computable range is -2047..+2047 (clamped beyond); S,T,Q floats lose their low 8 mantissa bits; Q may be negative but all vertices of one primitive must have the same sign (GS p.119). With LCM=0 the LOD is computed from Q even when FST=1 (UV mode) (GS p.62), so set a sane Q (1.0) in RGBAQ even for UV-mapped primitives.

**Wrap modes** (CLAMP.WMS/WMT, GS p.52-54):

| Code | Mode | u' |
|---|---|---|
| 00 | REPEAT | u % USIZE |
| 01 | CLAMP | clamp to [0, USIZE] |
| 10 | REGION_CLAMP | clamp to [MINU, MAXU] (mip level n uses MINU>>n etc.) |
| 11 | REGION_REPEAT | (uint & UMSK) \| UFIX, with UMSK=MINU field, UFIX=MAXU field; for bilinear, UFIX bits at or below the top set bit of UMSK must be 0 |

MINU/MAXU/MINV/MAXV are don't-care for REPEAT/CLAMP. Antialiasing or bilinear with a bad wrap mode shows texels from outside the primitive at edges.

**Format conversion** (GS p.54-55): RGBA16 5-bit channels expand to 8 bits as `EDCBA000`. Alpha for RGBA16/RGB24 texels comes from TEXA: RGBA16 with A=0 -> TA0, A=1 -> TA1; RGB24 -> TA0; with AEM=1, texels whose R=G=B=0 get alpha 0 (transparent black).

**Sampling** (GS p.58): point: iu = int(s*USIZE), iv = int(t*VSIZE). Bilinear: iu0 = int(s*USIZE - 0.5), iu1 = iu0+1, weights = fractional parts of (s*USIZE - 0.5); i.e. texel centres are at +0.5, standard half-texel convention. Wrap is applied to each of the four texel coordinates.

**Texture function** (GS p.59), with `*` = (a*b)>>7 clamped to 0..0xFF, so fragment 0x80 is "x1.0":

| TFX | Code | TCC=RGB | TCC=RGBA |
|---|---|---|---|
| MODULATE | 00 | RGB = Rt*Rf; A = Af | RGB = Rt*Rf; A = At*Af |
| DECAL | 01 | RGB = Rt; A = Af | RGB = Rt; A = At |
| HIGHLIGHT | 10 | RGB = Rt*Rf + Af; A = Af | RGB = Rt*Rf + Af; A = At + Af |
| HIGHLIGHT2 | 11 | RGB = Rt*Rf + Af; A = Af | RGB = Rt*Rf + Af; A = At |

**Perspective correction** (GS p.60): per vertex send S = s/W, T = t/W, Q = 1/W (W = the perspective divisor); the GS interpolates S,T,Q linearly then divides. For sprites (constant Z) UV can be used directly. S,T go in ST; Q in RGBAQ (so RGBAQ must be written per vertex even if colour is constant when using STQ).

**MIPMAP / LOD** (GS p.61-62, p.127): levels 0-6, each half size, down to 1 (point) or 8 (bilinear). Level 1-6 base pointers and widths in MIPTBP1 (levels 1-3) and MIPTBP2 (levels 4-6); MXL in TEX1 is the maximum level used. With TEX1.MTBA=1 and square power-of-two textures (32..512 for 32/24-bit and H formats; 32..1024 for 16-bit, PSMT8, PSMT4) the GS computes TBP1-3 automatically as contiguous memory when TEX0 is written. LOD: LCM=0 -> LOD = (log2(1/|Q|) << L) + K; LCM=1 -> LOD = K. K is int 1:7:4 (signed, 4 fraction bits), L is 2 bits. LOD <= 0 uses level 0 with filter MMAG (0 NEAREST, 1 LINEAR); LOD > 0 uses MMIN: 0 NEAREST, 1 LINEAR (level 0 only), 2 NEAREST_MIPMAP_NEAREST, 3 NEAREST_MIPMAP_LINEAR, 4 LINEAR_MIPMAP_NEAREST, 5 LINEAR_MIPMAP_LINEAR (trilinear; costs drawing time, unlike per-level bilinear). K = -(log2(Z0/h) << L) where Z0 is the depth at which texel:pixel is 1:1 and Q = h/Z.

### 3.7 Fog (GS p.64, p.108)

Per-vertex F (8 bits; in XYZF2/XYZF3 bits 63:56, or the FOG register) interpolated, then `C = F*Cv + (0xFF-F)*FOGCOL` with `*` = (a*b)>>8. F=0 is full fog colour, F=255 is no fog. Alpha is unchanged. Enabled by FGE. To remove fog entirely, set FGE=0 rather than F=255.

### 3.8 Antialiasing AA1 (GS p.65, GSS p.12-20) - brief

Coverage replaces alpha for edge pixels (0x80 = full coverage). Requires the ALPHA register set to A=Cs, B=Cd, C=As, D=Cd and **ABE=0** (blending is implicit when AA1=1; with AA1=1 and ABE=1, pixels with A=0x80 get coverage blending and others get normal blending) (GS p.65, p.69). Z is **not written** for pixels with coverage < 0x80, so AA1 lines never write Z. Primitives must be drawn far-to-near. The antialiasing area is one screen pixel wide regardless of distance; attribute values in it are extrapolated (clamp textures, expect odd colours/Z). Applies to lines and triangles only.

### 3.9 Pixel tests (GS p.66-68, p.124)

Order: **scissor -> alpha test -> destination alpha test -> depth test**. Scissor is actually done in the DDA; it cannot be disabled.

Scissor (SCISSOR_n, window coordinates, **inclusive** on all four edges): pass iff SCAX0 <= x <= SCAX1 and SCAY0 <= y <= SCAY1. For a 640x448 buffer: SCAX0=0, SCAX1=639, SCAY0=0, SCAY1=447. Because frame-buffer height is not a register, the scissor is what stops drawing from running off the end of the buffer into whatever follows.

Alpha test (ATE, ATST, AREF, AFAIL):

| ATST | Pass condition |
|---|---|
| 000 NEVER | none |
| 001 ALWAYS | all |
| 010 LESS | A < AREF |
| 011 LEQUAL | A <= AREF |
| 100 EQUAL | A == AREF |
| 101 GEQUAL | A >= AREF |
| 110 GREATER | A > AREF |
| 111 NOTEQUAL | A != AREF |

AFAIL on failure: 00 KEEP (nothing written), 01 FB_ONLY (RGBA written, Z not), 10 ZB_ONLY (Z written, colour not), 11 RGB_ONLY (RGB written, A and Z not; only for PSMCT32, otherwise acts as FB_ONLY). "Controlled" (suppressed) components stay suppressed even if later tests pass. Trick: ATE=1, ATST=NEVER, AFAIL=FB_ONLY draws colour without touching Z; ZB_ONLY draws Z only.

Destination alpha test (DATE, DATM): PSMCT32: pass if frame alpha bit 7 == DATM; PSMCT16: pass if frame A bit == DATM; PSMCT24: always passes.

Depth test (ZTE, ZTST): ZTST 00 NEVER, 01 ALWAYS, 10 GEQUAL (Z >= zbuf passes), 11 GREATER. **ZTE=0 is prohibited** ("may cause a malfunction", GS p.68; "not allowed", p.124). To disable depth testing use ZTE=1, ZTST=ALWAYS, and ZBUF.ZMSK=1; then the Z buffer is neither read nor written.

### 3.10 Alpha blending (GS p.69, p.100)

`Cv = ((A - B) * C >> 7) + D`, per RGB channel, with selectors in ALPHA_n:

| Field | Bits | 00 | 01 | 10 | 11 |
|---|---|---|---|---|---|
| A | 1:0 | Cs (source RGB) | Cd (frame RGB) | 0 | reserved |
| B | 3:2 | Cs | Cd | 0 | reserved |
| C | 5:4 | As (source alpha) | Ad (frame alpha) | FIX | reserved |
| D | 7:6 | Cs | Cd | 0 | reserved |
| FIX | 39:32 | fixed alpha 0-255, 0x80 = 1.0 | | | |

Standard "source over": A=Cs, B=Cd, C=As, D=Cd -> Cs*As + Cd*(0x80-As) (ALPHA = 0x44). Others: (Cd,Cs,FIX=0x80,0) = Cd-Cs; (Cd,0,As,Cd) = Cd*(1+As); (0,Cd,As,Cd) = Cd*(1-As). Source alpha As is written to the frame buffer unchanged (subject to FBA). Frame alpha Ad in PSMCT16 is 0 or 0x80 from the 1-bit A; in PSMCT24 it is 0x80. Blend output is **not clamped** (9 bits per channel) until COLCLAMP. ABE in PRIM/PRMODE enables blending; PABE=1 additionally gates blending per pixel on the source alpha MSB (bit 7 set -> blend, clear -> no blend).

### 3.11 Writing to the frame buffer (GS p.70-72)

- **Dithering** (DTHE, DIMX): only meaningful for 16-bit frame formats, adds DIMX[y%4][x%4] (signed 3-bit, -4..3) to each 8-bit channel before the 8->5 bit reduction. Must be off for PSMCT32/24 ("result not guaranteed", p.70; "should be turned off", p.105).
- **Colour clamp** (COLCLAMP.CLAMP): 1 = clamp 9-bit results to 0..255; 0 = keep the low 8 bits (wrap). Use 1.
- **Alpha correction** (FBA_n): written A = As | (FBA<<7) in RGBA32, A = As | FBA in RGBA16; used to force alpha=1 into a buffer that will be reused as a texture.
- **Format conversion**: RGBA32 stored as is; RGB24 drops A; RGBA16 keeps the top 5 bits of R,G,B and bit 7 of A.
- **Masking** (FRAME.FBMSK, 32 bits): 1 = bit **not** updated. The mask is applied to the pre-conversion RGBA32 value, so for PSMCT16 the mask bits that matter are 7:3, 15:11, 23:19 and 31 (GS p.72). FBMSK=0x00FFFFFF writes alpha only; 0xFF000000 writes RGB only. Z write enable is all-or-nothing via ZBUF.ZMSK.
- SCANMSK (0x22): MSK=10 prohibits drawing to even-Y pixels, 11 odd-Y; halves efficiency at worst; affects drawing primitives only (not transfers).

---

## 4. Image transmission (GS p.73-79)

Three directions: host->local, local->host, local->local. Transfers convert storage arrangement but never pixel values (no colour reduction, alpha ops or masking). Local->local only between formats with the same bits per pixel (e.g. PSMT4 <-> PSMT4HH is fine).

| Register | Addr | Fields |
|---|---|---|
| BITBLTBUF | 0x50 | SBP[13:0] src base /64 words; SBW[21:16] src width /64 px (1-32); SPSM[29:24] src format; DBP[45:32]; DBW[53:48]; DPSM[61:56] |
| TRXPOS | 0x51 | SSAX[10:0], SSAY[26:16] src top-left px; DSAX[42:32], DSAY[58:48] dst top-left px; DIR[60:59] pixel order (local->local only): 00 UL->LR, 01 LL->UR, 10 UR->LL, 11 LR->UL |
| TRXREG | 0x52 | RRW[11:0] width px; RRH[43:32] height px |
| TRXDIR | 0x53 | XDIR[1:0]: 00 host->local, 01 local->host, 10 local->local, 11 deactivate. **Writing TRXDIR starts the transfer.** |
| HWREG | 0x54 | DATA[63:0]: host->local data port, 64 bits per write |

Rules:
- Host->local sets only the D* fields; local->host only S*; local->local both. Width/height apply to the destination (source must be the same size).
- Coordinates wrap at 2048: actual pixel = ((SAX+RRX) % 2048, (SAY+RRY) % 2048); rectangles also wrap when they exceed the buffer width (p.133).
- Start-X and width limits (not for local->host) (GS p.76): PSMCT32/Z32: width multiple of 2; PSMCT24/Z24: width multiple of 8; 16-bit formats: width multiple of 4; PSMT8/8H: start X multiple of 2, width multiple of 8; PSMT4/4HL/4HH: start X multiple of 4, width multiple of 8.
- Local->host cannot use PSMT4/PSMT4HL/PSMT4HH.
- Host->local: data is written to HWREG in 64-bit units; from the EE this is a GIF packet with the GIFtag in **IMAGE mode** (FLG=2): each 128-bit qword following the tag is sent as two 64-bit HWREG writes (low half first), NLOOP times; the GIFtag's REGS/NREG/PRIM/PRE fields are ignored (EE p.160). Other registers may be written and primitives issued during a transfer; transfer data never overtakes a primitive issued before TRXDIR. If TRXDIR is written again before the expected amount of data arrived, the old transfer ends and a new one starts with the current BITBLTBUF/TRXPOS/TRXREG.
- Data packing (GS p.79): pixels are packed tightly in scanline order in the format's natural width - 32-bit per RGBA32/Z32 texel, 3 bytes per RGB24/Z24 texel (no padding; texel 1 straddles words), 16 bits per RGBA16, 8 bits per IDTEX8, 4 bits per IDTEX4 (texel 0 in the low nibble). No padding is needed for sparse formats like PSMCT24 or PSMT8H.
- Local->host procedure (GS p.77): set parameters; write FINISH; wait CSR.FINISH=1; clear it; write BUSDIR=1; read the data from the host interface; write BUSDIR=0. The general-register FIFO is reversed meanwhile, so no general registers may be written (privileged ones may). The total size must be a multiple of 128 bytes for DMA reads, 16 bytes for IO reads.
- **Drawing right after a transfer** (GS p.78): if the next drawn pixel is on the same DRAM page as the last transferred pixel and no page break occurred, the Z value is written to a wrong address (as if ZBP=0). Workarounds: force a page break with a dummy transfer to another address, or draw a dummy primitive (e.g. a LINE) with Z writes suppressed via the alpha test; for local->local, changing DIR may help. Matters when transferring into the frame buffer or drawing with Z into a texture area.
- **Using transferred data as a texture**: TEXFLUSH is required before the first textured primitive because memory write order is not guaranteed (GS p.77).

---

## 5. CRTC / display (GS p.82-91, p.143-157)

### 5.1 What the PCRTC does

Two independent **rectangular area read output circuits** (1 and 2), each with its own DISPFBn (where in memory) and DISPLAYn (where on screen), feed a **merge circuit** that alpha-blends circuit 1 over circuit 2 or over BGCOLOR, and outputs to the DAC as OUT1 (GS p.87-88). A feedback-write circuit (EXTBUF/EXTDATA/EXTWRITE) can capture the output back into memory as PSMCT32 - not needed here. Supported modes (GS p.84): NTSC 59.94 Hz, 15.734 kHz, 256/320/384/512/640 x 448 (224 non-interlaced); PAL 50 Hz, 15.625 kHz, same widths x 512 (256); VESA 640x480 .. 1280x1024; DTV 480p, 1080i.

### 5.2 Video clock, sync and the registers you don't hand-set

The display horizontal unit is **VCK** (video clock, sub-pixel) (GS p.85). The VCK frequency, SMODE1, SRFSH (DRAM refresh), SYNCH1/2 and SYNCV are set by the kernel service for the chosen video mode (GS p.85: "The VCK frequency predetermined for each video mode is set by the kernel service"); the GS manual v6.0 does not document SMODE1/SRFSH/SYNCH/SYNCV at all. **Leave them to the kernel (`SetGsCrt` / `sceGsResetGraph`)** and only program PMODE, SMODE2, DISPFBn, DISPLAYn, BGCOLOR yourself.

### 5.3 SMODE2 (priv 0x02, phys 0x12000020) (GS p.157)

| Field | Bits | Meaning |
|---|---|---|
| INT | 0 | 0 non-interlace, 1 interlace |
| FFMD | 1 | interlace read mode: 0 FIELD (each field reads every other line: +0,+2,+4... / +1,+3,+5...), 1 FRAME (each field reads consecutive lines +0,+1,+2...) |
| DPMS | 3:2 | VESA power: 00 on, 01 stand-by, 10 suspend, 11 off |

FIELD mode with a full-height (448/512-line) buffer displays it correctly interlaced (even field shows even lines, odd field odd lines). FRAME mode displays the same lines in both fields, which is how a half-height (224/256-line) buffer is shown in interlace, at the cost of line doubling. The Supplement recommends 448/480-line buffers for quality with AA1 lines (GSS p.20).

### 5.4 DISPFB1/2 (priv 0x07 / 0x09, phys 0x12000070 / 0x12000090) (GS p.147-148)

| Field | Bits | Meaning |
|---|---|---|
| FBP | 8:0 | base pointer, word address / 2048 (same units as FRAME.FBP) |
| FBW | 14:9 | buffer width / 64 px (must equal the FBW the buffer was drawn with) |
| PSM | 19:15 | 00000 PSMCT32, 00001 PSMCT24, 00010 PSMCT16, 01010 PSMCT16S, 10010 PS-GPU24 (circuit 1 only) |
| DBX | 42:32 | X of the top-left pixel of the displayed rectangle within the buffer (pixels) |
| DBY | 53:43 | Y of the top-left pixel (pixels) |

**Flipping = writing DISPFBn.FBP** (or DBY) to the finished buffer, during VBlank. Note the field layout differs from FRAME (FBW at 14:9 and PSM at 19:15 here vs 21:16 and 29:24 in FRAME).

### 5.5 DISPLAY1/2 (priv 0x08 / 0x0a, phys 0x12000080 / 0x120000a0) (GS p.149-150)

| Field | Bits | Meaning |
|---|---|---|
| DX | 11:0 | X position of the display area on screen, in VCK units |
| DY | 22:12 | Y position, in raster (line) units |
| MAGH | 26:23 | horizontal magnification - 1 (0000 = x1 ... 1111 = x16); one frame-buffer pixel is MAGH+1 VCKs wide |
| MAGV | 28:27 | vertical magnification - 1 (00 = x1 .. 11 = x4) |
| DW | 43:32 | display area width - 1, in VCK units |
| DH | 54:44 | display area height - 1, in lines |

So `DW = width_px * (MAGH+1) - 1` and `DH = height_lines * (MAGV+1) - 1`. The manual gives the MAGH *set values* (the field value, magnification - 1) for NTSC/PAL widths (GS p.86): 256 px -> 9, 320 -> 7, 384 -> 6, 512 -> 4, 640 -> 3. These all make width * (MAGH+1) = 2560 VCK, the full active line. E.g. 640 wide: MAGH=3, DW = 640*4-1 = 2559. (An earlier version of this note read the table as magnifications and derived MAGH=2 / DW=1919, which PCSX2 displays as a 480-pixel-wide picture.) DX/DY are the screen offsets of the active area (centering values depend on the mode's sync timing; the standard SDK values are DX=636, DY=50 for NTSC and DX=656, DY=72 for PAL in VCK/line units - these are SDK conventions, not stated in the manual). In interlaced FIELD mode the SDK convention is DH = frame height - 1 (447 for a 448-line buffer) with MAGV=0, each field then showing half the lines; the manual itself only defines DH as "display area height - 1 (in pixel units)" (GS p.149).

### 5.6 PMODE (priv 0x00, phys 0x12000000) (GS p.155)

| Field | Bits | Meaning |
|---|---|---|
| EN1 | 0 | read circuit 1 on |
| EN2 | 1 | read circuit 2 on |
| CRTMD | 4:2 | CRT output switching, **always 001** |
| MMOD | 5 | blend alpha source: 0 = alpha from circuit 1 (frame alpha, 0x80 = 1.0, doubled then clamped to 0xFF), 1 = ALP field |
| AMOD | 6 | alpha output to OUT1: 0 from circuit 1, 1 from circuit 2 |
| SLBG | 7 | what circuit 1 blends with: 0 = OUT2 (circuit 2), 1 = BGCOLOR |
| ALP | 15:8 | fixed alpha, 0xFF = 1.0 |

Undefined bits must be 0. Merge formula (GS p.88): `Ro = (Rs*A + Rd*(0xFF-A)) * 256/255` with Rs from circuit 1 and Rd from circuit 2 or BGCOLOR. Circuit 2 outputs BGCOLOR outside its rectangle or when disabled; alpha outside its rectangle is 0. Alpha by read format: PSMCT32 uses the 8-bit A; PSMCT24 and PS-GPU24 use 0x80; PSMCT16 uses 0x80 for A=1, 0x00 for A=0. 16-bit colour is expanded `EDCBA000`.

Single-buffer-on-screen setup for this project: EN1=0, EN2=1, CRTMD=1, MMOD=1, AMOD=1, SLBG=0, ALP=0xFF -> PMODE = 0xFF66 (circuit 2 only; this is the usual SDK choice, so that circuit 1 can later overlay a UI). Equivalent alternative: EN1=1, EN2=0, MMOD=1, SLBG=1, ALP=0xFF shows circuit 1 over the background colour.

### 5.7 BGCOLOR (priv 0x0e, phys 0x120000e0) (GS p.143)

R[7:0], G[15:8], B[23:16]. Shown wherever no enabled circuit covers the screen (and as the blend partner when SLBG=1).

### 5.8 CSR fields for display timing (GS p.145-146)

| Field | Bit | Meaning |
|---|---|---|
| HSINT | 2 | HSync interrupt flag (write 1 to clear/enable) |
| VSINT | 3 | VSync interrupt flag (write 1 to clear/enable) |
| NFIELD | 12 | current NFIELD output, sampled at VSync |
| FIELD | 13 | field being displayed: 0 EVEN, 1 ODD (non-interlace: equivalent values) |

Double-buffer flip recipe: draw into buffer B while A is displayed; write FINISH, wait for CSR.FINISH (or an interrupt); wait for VSync (CSR.VSINT, cleared by writing 1); write DISPFB2.FBP = B; swap FRAME_n.FBP (and the Z buffer stays shared); clear the new back buffer with a sprite. For interlaced FIELD mode with two half-height field buffers (not used here) read CSR.FIELD at VSync to decide which lines/buffer to present next.

### 5.9 Feedback write (brief, GS p.90-91)

EXTBUF (EXBP/64 words, EXBW/64, FBIN 0=OUT1 1=OUT2, WFFMD, EMODA, EMODC, WDX, WDY), EXTDATA (SX in VCK, SY lines, SMPH/SMPV sampling, WW, WH = size-1), EXTWRITE.WRITE 1=start next frame, 0=stop. Writes PSMCT32 only; optional RGB->YCbCr. Completion sets CSR.EDWINT.

---

## 6. Signals: SIGNAL, FINISH, LABEL, CSR, IMR (GS p.94-95, 107, 112, 122, 145-146, 154, 156)

| Register | Addr | Fields | Effect |
|---|---|---|---|
| SIGNAL | gen 0x60 | ID[31:0], IDMSK[63:32] (1 = bit updated) | Immediately (regardless of drawing progress) writes ID into SIGLBLID.SIGID (masked by IDMSK) and sets CSR.SIGNAL=1; interrupt if IMR.SIGMSK=0. |
| FINISH | gen 0x61 | none (any data) | After all preceding drawing and host->local transfers complete, sets CSR.FINISH=1; interrupt if IMR.FINISHMSK=0. |
| LABEL | gen 0x62 | ID[31:0], IDMSK[63:32] | Updates SIGLBLID.LBLID; no interrupt, drawing continues. |
| SIGLBLID | priv 0x48 (0x12001080, r/w) | SIGID[31:0], LBLID[63:32] | Read the IDs. |
| CSR | priv 0x40 (0x12001000, r/w) | see below | status / clear |
| IMR | priv 0x41 (0x12001010, w) | SIGMSK[8], FINISHMSK[9], HSMSK[10], VSMSK[11], EDWMSK[12]; 1 = masked; all 1 after reset; undefined bits must be written 1 | interrupt masks |

CSR bit layout (GS p.145-146):

| Field | Bits | Write | Read |
|---|---|---|---|
| SIGNAL | 0 | 1 = clear old event and re-enable | 1 = SIGNAL event occurred |
| FINISH | 1 | 1 = enable (clear) | 1 = FINISH event occurred |
| HSINT | 2 | 1 = enable (clear) | 1 = HSync occurred |
| VSINT | 3 | 1 = enable (clear) | 1 = VSync occurred |
| EDWINT | 4 | 1 = enable (clear) | 1 = feedback write finished |
| (5,6) | | write 0 | |
| FLUSH | 8 | 1 = suspend drawing and clear the FIFO | |
| RESET | 9 | 1 = GS system reset | |
| NFIELD | 12 | | NFIELD output (sampled at VSync) |
| FIELD | 13 | | 0 EVEN / 1 ODD field displayed |
| FIFO | 15:14 | | 00 neither, 01 empty, 10 almost full, 11 reserved |
| REV | 23:16 | | GS revision |
| ID | 31:24 | | GS ID |

Waiting for drawing completion (GS p.77, p.95): put `FINISH` (any value) at the end of the GS packet; before that, write 1 to CSR.FINISH to clear the stale flag; then poll `CSR & 2` until set (or take the GS interrupt with IMR.FINISHMSK=0). Clear by writing 1 again. FINISH can be written repeatedly without stalling the GS. SIGNAL is different: a second SIGNAL before the first is cleared **stops the GS** (it stops drawing and ignores general-register writes) until CSR.SIGNAL is cleared; the pending second interrupt is then raised by toggling IMR.SIGMSK 1->0 (GS p.95). Privileged writes bypass the FIFO, which is why the CSR write can still get through (GSS p.22).

Erratum: GS p.95 says writing FINISH makes "the FINISH flag of the CSR register become 0"; the CSR definition (p.145) and the local->host procedure (p.77, "wait until FINISH becomes 1") show it becomes **1**.

---

## 7. Register reference

### 7.1 General registers (write-only, 64-bit; address = GIF register descriptor) (GS p.98-141, 158-159)

Ctx = per-context pair (`_1` / `_2`).

| Addr | Name | Ctx | Fields (name[bits] format: meaning) |
|---|---|---|---|
| 0x00 | PRIM | | PRIM[2:0] type; IIP[3]; TME[4]; FGE[5]; ABE[6]; AA1[7]; FST[8]; CTXT[9]; FIX[10]. Resets the vertex queue. Attribute bits honoured only when PRMODECONT.AC=1. |
| 0x01 | RGBAQ | | R[7:0]; G[15:8]; B[23:16]; A[31:24] (0x80=1.0); Q[63:32] float32 (low 8 mantissa bits dropped; sign must be uniform within a primitive) |
| 0x02 | ST | | S[31:0] float32; T[63:32] float32 |
| 0x03 | UV | | U[13:0] int 0:10:4; V[29:16] int 0:10:4 (used when FST=1) |
| 0x04 | XYZF2 | | X[15:0] 0:12:4; Y[31:16] 0:12:4; Z[55:32] 24-bit; F[63:56] fog. Vertex kick + drawing kick. |
| 0x05 | XYZ2 | | X[15:0]; Y[31:16]; Z[63:32] 32-bit. Vertex kick + drawing kick. |
| 0x06/0x07 | TEX0 | yes | TBP0[13:0] /64 words; TBW[19:14] /64 texels; PSM[25:20]; TW[29:26] log2 w; TH[33:30] log2 h; TCC[34] 0 RGB 1 RGBA; TFX[36:35] 00 MODULATE 01 DECAL 10 HIGHLIGHT 11 HIGHLIGHT2; CBP[50:37] /64 words; CPSM[54:51] 0000 CT32 0010 CT16 1010 CT16S; CSM[55] 0 CSM1 1 CSM2; CSA[60:56] offset/16 (0 in CSM2); CLD[63:61] 000 no load, 001 load, 010 load+CBP->CBP0, 011 load+CBP->CBP1, 100 load if CBP!=CBP0 (then CBP0=CBP), 101 load if CBP!=CBP1 |
| 0x08/0x09 | CLAMP | yes | WMS[1:0]; WMT[3:2] (00 REPEAT 01 CLAMP 10 REGION_CLAMP 11 REGION_REPEAT); MINU[13:4]; MAXU[23:14]; MINV[33:24]; MAXV[43:34] (10-bit each; = UMSK/UFIX/VMSK/VFIX in REGION_REPEAT) |
| 0x0a | FOG | | F[63:56] fog value (0 = full fog colour, 255 = none) |
| 0x0c | XYZF3 | | as XYZF2; vertex kick only, no drawing |
| 0x0d | XYZ3 | | as XYZ2; vertex kick only, no drawing |
| 0x14/0x15 | TEX1 | yes | LCM[0] 0 formula 1 K only; MXL[4:2] max mip level 0-6; MMAG[5] 0 NEAREST 1 LINEAR; MMIN[8:6] 0..5 (see §3.6); MTBA[9] 1 = auto TBP1-3; L[20:19] int 0:2:0; K[43:32] int 1:7:4 |
| 0x16/0x17 | TEX2 | yes | Subset of TEX0 at the same bit positions: PSM[25:20]; CBP[50:37]; CPSM[54:51]; CSM[55]; CSA[60:56]; CLD[63:61]. Writing it also triggers CLUT load per CLD. |
| 0x18/0x19 | XYOFFSET | yes | OFX[15:0] int 0:12:4; OFY[47:32] int 0:12:4 |
| 0x1a | PRMODECONT | | AC[0]: 0 = attributes from PRMODE, 1 = from PRIM |
| 0x1b | PRMODE | | IIP[3]; TME[4]; FGE[5]; ABE[6]; AA1[7]; FST[8]; CTXT[9]; FIX[10] (no type field; used when AC=0) |
| 0x1c | TEXCLUT | | CBW[5:0] /64 px; COU[11:6] offset/16 px; COV[21:12] offset px (CSM2 only) |
| 0x22 | SCANMSK | | MSK[1:0]: 00 normal, 01 reserved, 10 no even-Y pixels, 11 no odd-Y pixels |
| 0x34/0x35 | MIPTBP1 | yes | TBP1[13:0]; TBW1[19:14]; TBP2[33:20]; TBW2[39:34]; TBP3[53:40]; TBW3[59:54] (TBP /64 words, TBW /64 texels, min 1) |
| 0x36/0x37 | MIPTBP2 | yes | TBP4[13:0]; TBW4[19:14]; TBP5[33:20]; TBW5[39:34]; TBP6[53:40]; TBW6[59:54] |
| 0x3b | TEXA | | TA0[7:0] alpha for A=0 (RGBA16) / RGB24; AEM[15] 1 = R=G=B=0 means A=0; TA1[39:32] alpha for A=1 (RGBA16) |
| 0x3d | FOGCOL | | FCR[7:0]; FCG[15:8]; FCB[23:16] |
| 0x3f | TEXFLUSH | | no fields; any write invalidates the texture page buffer after current drawing finishes |
| 0x40/0x41 | SCISSOR | yes | SCAX0[10:0]; SCAX1[26:16]; SCAY0[42:32]; SCAY1[58:48]; window coords, inclusive |
| 0x42/0x43 | ALPHA | yes | A[1:0]; B[3:2]; C[5:4]; D[7:6] (see §3.10); FIX[39:32] |
| 0x44 | DIMX | | DMrc at bits [4*(4r+c)+2 : 4*(4r+c)], int 1:2:0 (signed, -4..3): DM00[2:0] DM01[6:4] DM02[10:8] DM03[14:12] DM10[18:16] ... DM33[62:60] |
| 0x45 | DTHE | | DTHE[0] 1 = dither on |
| 0x46 | COLCLAMP | | CLAMP[0] 0 = mask (wrap low 8 bits), 1 = clamp to 0..255 |
| 0x47/0x48 | TEST | yes | ATE[0]; ATST[3:1]; AREF[11:4]; AFAIL[13:12] 00 KEEP 01 FB_ONLY 10 ZB_ONLY 11 RGB_ONLY; DATE[14]; DATM[15]; ZTE[16] (must be 1); ZTST[18:17] 00 NEVER 01 ALWAYS 10 GEQUAL 11 GREATER |
| 0x49 | PABE | | PABE[0] 1 = blend only pixels whose source alpha MSB is 1 |
| 0x4a/0x4b | FBA | yes | FBA[0] OR'd into alpha MSB on write |
| 0x4c/0x4d | FRAME | yes | FBP[8:0] /2048 words; FBW[21:16] /64 px (1-32); PSM[29:24] (CT32/CT24/CT16/CT16S/Z32/Z24/Z16/Z16S only); FBMSK[63:32] 1 = bit not written |
| 0x4e/0x4f | ZBUF | yes | ZBP[8:0] /2048 words; PSM[27:24] 0000 Z32 0001 Z24 0010 Z16 1010 Z16S; ZMSK[32] 1 = Z never written |
| 0x50 | BITBLTBUF | | SBP[13:0]; SBW[21:16]; SPSM[29:24]; DBP[45:32]; DBW[53:48]; DPSM[61:56] |
| 0x51 | TRXPOS | | SSAX[10:0]; SSAY[26:16]; DSAX[42:32]; DSAY[58:48]; DIR[60:59] |
| 0x52 | TRXREG | | RRW[11:0]; RRH[43:32] (pixels) |
| 0x53 | TRXDIR | | XDIR[1:0] 00 host->local 01 local->host 10 local->local 11 off; starts the transfer |
| 0x54 | HWREG | | DATA[63:0] |
| 0x60 | SIGNAL | | ID[31:0]; IDMSK[63:32] |
| 0x61 | FINISH | | none |
| 0x62 | LABEL | | ID[31:0]; IDMSK[63:32] |

Unlisted addresses (0x0b, 0x0e-0x13, 0x1d-0x21, 0x23-0x33, 0x38-0x3a, 0x3c, 0x3e, 0x55-0x5f, 0x63+) are not defined in the manual; do not write them. GIF A+D (register 0x0e in a GIFtag REGS list) is a GIF-level mechanism, not a GS register.

### 7.2 Privileged registers (GS p.142-157; physical addresses from EE p.26 §2.2.3)

Accessed by the EE with 64-bit loads/stores (LD/SD) in the range 0x12000000-0x13FFFFFF; the GS sees address bits [12] and [9:4] as its 7-bit register code, so `phys = 0x12000000 + ((code & 0x40) << 6) + ((code & 0x3F) << 4)`. Registers are 64-bit; fields above bit 63 do not exist.

| Code | Phys addr | Name | R/W | Fields |
|---|---|---|---|---|
| 0x00 | 0x12000000 | PMODE | w | EN1[0]; EN2[1]; CRTMD[4:2]=001; MMOD[5]; AMOD[6]; SLBG[7]; ALP[15:8]; other bits 0 |
| 0x01 | 0x12000010 | SMODE1 | w | sync/PLL mode - **not documented in GS manual v6.0; set by kernel SetGsCrt** |
| 0x02 | 0x12000020 | SMODE2 | w | INT[0]; FFMD[1]; DPMS[3:2] |
| 0x03 | 0x12000030 | SRFSH | w | DRAM refresh - not documented; kernel |
| 0x04 | 0x12000040 | SYNCH1 | w | sync - not documented; kernel |
| 0x05 | 0x12000050 | SYNCH2 | w | sync - not documented; kernel |
| 0x06 | 0x12000060 | SYNCV | w | vertical sync/start - not documented; kernel |
| 0x07 | 0x12000070 | DISPFB1 | w | FBP[8:0]; FBW[14:9]; PSM[19:15]; DBX[42:32]; DBY[53:43] |
| 0x08 | 0x12000080 | DISPLAY1 | w | DX[11:0]; DY[22:12]; MAGH[26:23]; MAGV[28:27]; DW[43:32]; DH[54:44] |
| 0x09 | 0x12000090 | DISPFB2 | w | as DISPFB1 (no PS-GPU24) |
| 0x0a | 0x120000a0 | DISPLAY2 | w | as DISPLAY1 |
| 0x0b | 0x120000b0 | EXTBUF | w | EXBP[13:0]; EXBW[19:14]; FBIN[21:20]; WFFMD[22]; EMODA[24:23]; EMODC[26:25]; WDX[42:32]; WDY[53:43] |
| 0x0c | 0x120000c0 | EXTDATA | w | SX[11:0]; SY[22:12]; SMPH[26:23]; SMPV[28:27]; WW[43:32]; WH[54:44] |
| 0x0d | 0x120000d0 | EXTWRITE | w | WRITE[0] |
| 0x0e | 0x120000e0 | BGCOLOR | w | R[7:0]; G[15:8]; B[23:16] |
| 0x40 | 0x12001000 | CSR | r/w | SIGNAL[0]; FINISH[1]; HSINT[2]; VSINT[3]; EDWINT[4]; FLUSH[8]; RESET[9]; NFIELD[12]; FIELD[13]; FIFO[15:14]; REV[23:16]; ID[31:24]; bits 5,6 write 0 |
| 0x41 | 0x12001010 | IMR | w | SIGMSK[8]; FINISHMSK[9]; HSMSK[10]; VSMSK[11]; EDWMSK[12]; undefined bits write 1 |
| 0x44 | 0x12001040 | BUSDIR | w | DIR[0] 0 host->local (normal), 1 local->host; FIFO must be empty when switching |
| 0x48 | 0x12001080 | SIGLBLID | r/w | SIGID[31:0]; LBLID[63:32] |

Other addresses in 0x12000000-0x13FFFFFF are reserved or images of the above (EE manual table). General and privileged address codes overlap (e.g. 0x44 is DIMX as a general register and BUSDIR as a privileged one); they live in different spaces.

---

## 8. Supplement: internals that affect performance (GSS p.6-22)

- **Pixel order and page breaks** (GSS p.6-7): the DDA interpolates down the three edges then walks each scanline horizontally. A horizontally long polygon crosses many DRAM pages per scanline (a PSMCT32 page is 64 px wide x 32 tall); the example 256-px-wide triangle A causes 32 page breaks versus 1 for a compact triangle B. Page breaks are the dominant penalty.
- **Parallel pixel engines** (GSS p.8): 16 engines. Without texture, each DDA step produces a 16-pixel group of 2 rows x 8 columns; with texture, 8 pixels as 2 rows x 4 columns. Small polygons (or big textures minified onto small polygons) leave engines idle.
- **Pipeline depth / RMW penalty** (GSS p.9): the read-modify-write for Z test and blending takes at least **7 clocks** from read to write-back. A later pixel hitting the same address must wait for the earlier write-back; worst cases: repeated points to the same coordinate 150 M/s -> 21 M/s (14%), 2x8 sprites 50 M/s -> 21 M/s (43%), 8x8 sprites 37.5 M/s -> 21 M/s (60%). Occurs whether or not blending is on. The write unit to memory is a 2x8-pixel rectangle (an 8x2 column); writing the same rectangle within 7 cycles stalls.
- **Texture page buffer** (GSS p.10): texel reads go through an SRAM page buffer the size of one memory page (64x32 px in PSMCT32), equivalent to the DRAM sense amps; it reloads whenever the needed texels are on another page, which slows drawing. Formats with fewer bits/texel (PSMT8, PSMT4) cover more texels per page and reload less. Minifying a big texture onto a small polygon reloads constantly - use MIPMAP. Trilinear needs two levels at once: put adjacent levels on the same page. Bilinear touches the neighbouring column too and can trigger extra reloads.
- **AA1 details** (GSS p.12-20): edges widened by one pixel in X (edges steeper than 45 degrees) or Y (shallower); coverage interpolated 1.0 at the original edge to 0.0 at the widened edge, precision 12 bits (7 effective in alpha); strip/fan interior shared edges are handled because the AA area does not write Z; concave joins still show jaggies unless Z test is off; overlapping AA areas get blended twice (vertices look pointed); AA1 lines do not draw the original line, only the 2-px blended band with the line's values replicated (so they look thick, worse in 224-line interlaced buffers).
- **Input FIFO** (GSS p.22): 32 stages for general-register writes; when ALMOST FULL the GS stops accepting (the GIF/DMA stalls) until drawing drains it. Privileged writes bypass the FIFO.

---

## 9. Rules that bite (all verified in the manual unless marked *inference*)

1. **ZTE must be 1.** ZTE=0 "may cause a malfunction" (GS p.68, p.124). Disable depth testing with ZTE=1, ZTST=ALWAYS, ZMSK=1.
2. **Frame/Z format groups** (GS p.26): PSMCT32/24/16S pair with PSMZ32/24/16S; PSMCT16 pairs only with PSMZ16.
3. **Z semantics**: only GEQUAL/GREATER exist; bigger Z wins. Clear Z to 0 (not 0xFFFFFFFF) unless you invert the projection. *Inference* from the ZTST table (GS p.124).
4. **PRIM resets the vertex queue** (GS p.38, p.116); never rely on vertices surviving a PRIM write. Writing PRIM mid-strip starts a new strip.
5. **Vertex attributes before XYZ**: RGBAQ/ST/UV/FOG are latched into the queue only at the XYZ2/XYZF2/XYZ3/XYZF3 write (GS p.38). Attributes written after XYZ apply to the *next* vertex.
6. **Flat shading uses the colour written immediately before the drawing kick** (GS p.43), i.e. the last vertex's colour of each triangle, not the first.
7. **Sprite Z/F come from the second vertex** (GS p.43).
8. **PRMODECONT.AC**: 0 = PRMODE, 1 = PRIM (GS p.118). The §3.2.6 example's "AC=1" is a manual typo. If AC=0, the attribute bits in every PRIM you send are ignored.
9. **XY range is unsigned 0..4095.9375 in primitive space** (GS p.23, p.137); use XYOFFSET to put the window inside it. The register field is 16 bits, so a value outside the range cannot be represented - a VU1 result that overflows 12.4 will alias to a wrong on-screen position (*inference*; the manual only states the range). Clip or guard-band before sending.
10. **Scissor is inclusive on all four edges** (GS p.66) and cannot be turned off; it is also the only thing bounding the frame-buffer height. SCAX1/SCAY1 = width-1/height-1.
11. **TEXFLUSH** before the first use of (a) a texture or CLUT written by host->local or local->local transfer, (b) a drawn image used as a texture, (c) a newly stored CLUT before its first CLD load (GS p.43, p.51, p.55, p.77). One TEXFLUSH after the upload sequence is enough (GS p.63). It stalls until drawing finishes, so do not sprinkle it.
12. **Drawing with Z right after a transfer onto the same DRAM page** writes Z to the wrong address (as if ZBP=0) (GS p.78). Force a page break (dummy transfer or dummy primitive with Z writes suppressed) between an upload into the frame area and drawing.
13. **Transfer width/start alignment** (GS p.76): width multiple of 2 (32-bit), 8 (24-bit, 8-bit, 4-bit), 4 (16-bit); start X multiple of 2 for PSMT8/8H, 4 for PSMT4/4HL/4HH. Local->host cannot read 4-bit formats and needs sizes that are multiples of 128 B (DMA) or 16 B (IO).
14. **Local->local only between formats with the same bits per pixel** (GS p.73, p.101).
15. **FBW/SBW/DBW valid range 1-32** (GS p.101, p.110). FBW is in 64-px units, so widths must be multiples of 64 px; PSMT8/PSMT4 texture buffers need widths that are multiples of 128 texels (GS p.27).
16. **TBW is the upload width, not the texture width** (GS p.51); TW/TH are log2 sizes independent of TBW.
17. **DISPFB must describe the buffer as drawn** - same FBP, FBW and PSM as FRAME, otherwise the read circuit de-swizzles the wrong layout. *Inference*: DISPFB.FBW is used for address conversion exactly like FRAME.FBW (GS p.85, p.147).
18. **Frame and Z buffers must not overlap** - not stated as a rule, but Z writes at every drawn pixel would corrupt colour (and vice versa); keep them in disjoint page ranges. *Inference*. The manual only says FBP/ZBP point at page boundaries (GS p.162).
19. **Bilinear/trilinear need textures >= 8x8** (GS p.51, p.126); <= 4 texels in a dimension gives wrong results (GS p.62).
20. **Dithering off for PSMCT32/24** (GS p.70, p.105).
21. **AA1 needs ABE=0 and ALPHA = (Cs, Cd, As, Cd)**; AA1 never writes Z for coverage < 0x80 and AA1 lines never write Z (GS p.65, p.69). Draw far to near.
22. **Alpha 0x80 = 1.0** in RGBAQ, ALPHA.FIX, TEXA, texture function and blending (GS p.59, p.69, p.100, p.119); but PMODE.ALP uses 0xFF = 1.0 (GS p.155) and PCRTC doubles frame alpha before use (GS p.88).
23. **Blend result is 9 bits and unclamped until COLCLAMP** (GS p.69, p.71); set COLCLAMP=1 unless wrap is wanted.
24. **FBMSK bit positions are pre-conversion** (GS p.72): for 16-bit frames the meaningful mask bits are the top 5 of each byte and bit 31.
25. **Q must have the same sign across a primitive** and S,T,Q lose their low 8 mantissa bits (GS p.52, p.119). LOD is computed from Q even in UV mode when LCM=0 (GS p.62): keep Q = 1.0 in RGBAQ for untextured/UV work.
26. **u,v beyond +/-2047 are clamped** (GS p.52), so large ST values with REPEAT misbehave.
27. **CSM2 CLUTs must be PSMCT16 and CSA=0** (GS p.31, p.126); the CBP0/CBP1 cache tags only work in CSM1 (GS p.57).
28. **Z difference > 2^16 within a primitive costs extra setup cycles** (GS p.18).
29. **Writing SIGNAL twice without clearing CSR.SIGNAL halts the GS** (GS p.95). Prefer FINISH/LABEL. FINISH may be re-issued freely.
30. **IMR undefined bits must be written 1; PMODE undefined bits 0; CSR bits 5,6 written 0** (GS p.154, p.155, p.146).
31. **PMODE.CRTMD must be 001** (GS p.155).
32. **Privileged registers are accessed with 64-bit LD/SD** (EE manual §2.2.3) and are not ordered with the general-register FIFO (GSS p.22); a DISPFB write takes effect immediately, so do it in VBlank, after FINISH.
33. **TRXDIR starts the transfer** (GS p.75); BITBLTBUF/TRXPOS/TRXREG must be set first, and HWREG writes outside an active transfer are ignored (GS p.111). Re-writing TRXDIR aborts a partial transfer (GS p.77).
34. **Transfer coordinates wrap at 2048** and rectangles wrap at the buffer width (GS p.75, p.133).
35. **No strip length limit is stated** in the manual; strips/fans continue until the next PRIM write. The practical limit is the GIFtag NLOOP (15 bits) per packet, which is a GIF rule.
36. **PCRTC read circuit 2 does not support PS-GPU24** (GS p.87, p.148).
37. **Local->host requires the input FIFO to be empty** (FINISH handshake) before BUSDIR=1, and general registers cannot be written while reversed (GS p.77).
38. **RMW penalty**: hitting the same 2x8 pixel block again within 7 cycles stalls the pipeline (GSS p.9) - avoid clearing with points or stacking tiny sprites.

---

## 10. Recipe for this project (640x448 PSMCT32 double buffer + PSMZ24, NTSC interlaced FIELD mode)

Memory map (word addresses; 1 page = 2048 words):

| Buffer | Pages | FBP/ZBP (page units) | Word address | Bytes |
|---|---|---|---|---|
| Frame 0 (640x448 CT32) | 140 | 0 | 0x00000 | 1 146 880 |
| Frame 1 | 140 | 140 | 0x46000 | 1 146 880 |
| Z (640x448 Z24, same 64x32 page geometry) | 140 | 280 | 0x8C000 | 1 146 880 |
| Free for textures | 92 | TBP0 = 420*32 = 13440 blocks | 0xD2000 | 753 664 |

(512x448 instead: 112 pages per buffer; Z16S would halve the Z buffer to 70 pages because 16-bit pages are 64x64 px.) Use FBP = 0 / 140, ZBP = 280. ZBUF.PSM = 0001 (Z24) or 0000 (Z32); both are Group 1 with PSMCT32.

Drawing environment packet (context 1), once at start-up, via GIF A+D:
```
FRAME_1    FBP=buf, FBW=10, PSM=0x00, FBMSK=0
ZBUF_1     ZBP=280, PSM=0x01 (Z24), ZMSK=0
XYOFFSET_1 OFX=(2048-320)<<4, OFY=(2048-224)<<4
SCISSOR_1  SCAX0=0, SCAX1=639, SCAY0=0, SCAY1=447
TEST_1     ATE=0, DATE=0, ZTE=1, ZTST=2 (GEQUAL)
PRMODECONT AC=1
COLCLAMP   CLAMP=1
DTHE       0
ALPHA_1    0x44 (Cs,Cd,As,Cd) ready for later blending
FOGCOL     any; FGE=0 in PRIM
TEXA/TEX1  defaults; TME=0 for now
```
Clear per frame: PRIM = sprite (6), IIP=0, ABE=0; then with TEST ZTST=ALWAYS: RGBAQ=clear colour, XYZ2=(OFX, OFY, Z=0), XYZ2=(OFX+640<<4, OFY+448<<4, Z=0) - sprite covers x0..x1-1, y0..y1-1; restore ZTST=GEQUAL afterwards. (A cheaper clear path: set FRAME_2/ZBUF_2 to the same buffers with context 2 and leave context 1 untouched.)

Per-frame draw: VU1 emits GIFtag(PRIM: tri-strip 4 or fan 5, IIP=1, TME=0, ABE=0, CTXT=0; REGS = RGBAQ, XYZ2 ...) with `XYZ2 = (sx+OFX, sy+OFY, z)` in 12.4 and a 32-bit Z increasing toward the viewer; XYZ3 (ADC=1) for degenerate-strip restarts if needed.

Flip: `FINISH` at the end of the packet; wait CSR.FINISH; wait VSync (CSR.VSINT); DISPFB2 = {FBP=drawn buffer, FBW=10, PSM=0}; then swap FRAME_1.FBP for the next frame. PMODE = 0xFF66 (EN2 only), SMODE2 = INT=1, FFMD=0 (FIELD), DISPLAY2 = {DX=636, DY=50, MAGH=3, MAGV=0, DW=2559, DH=447} (DX/DY are the usual NTSC values, not from the manual); SetGsCrt(interlace, NTSC, field) from the kernel first.
