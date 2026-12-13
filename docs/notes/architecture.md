# PS2 architecture for the procedural renderer

A synthesis of the EE Overview, the GDC 2001 procedural-rendering paper, the two
IEEE Micro papers and the SCEE slides, slanted at what the Lobster renderer needs.
Detailed, page-cited reference notes live next to this file:

| File | Covers |
|---|---|
| `ee-dmac-vif-gif.md` | DMAC channels and tags, VIFcodes and UNPACK, GIF paths and GIFtag formats |
| `vu1-microcode.md` | VU1 registers, pipeline, hazards, XGKICK, full instruction tables |
| `gs.md` | GS local memory, primitives, drawing environment, registers, display |
| `ee-core.md` | R5900 core, MMI, caches, memory map, VU0 macro mode |

Page citations use PDF page numbers: (EEO p.NN) EE Overview, (EE p.NN) EE User's
Manual, (VU p.NN), (GS p.NN), (EEC p.NN) EE Core User's Manual.

## 1. The machine in one page

- **EE (Emotion Engine)**, ~295 MHz: R5900 MIPS core (2-way superscalar, 128-bit
  GPRs, MMI SIMD integer ops, FPU), **VU0** (4 KB code, 4 KB data; COP2 of the
  core), **VU1** (16 KB code, 16 KB data, has the EFU), **VIF0/VIF1** (packet
  unpackers in front of each VU), **GIF** (the only door into the GS), 10-channel
  **DMAC**, IPU (MPEG), SIF (to the IOP), timers, INTC. 32 MB RDRAM. Main bus is
  128 bits at 150 MHz (EEO p.23, p.35).
- **GS (Graphics Synthesizer)**: pure rasteriser, 4 MB embedded DRAM holding
  frame, Z and texture buffers, 16 pixel engines, two drawing contexts. It does no
  vertex processing at all: no clipping (only 2D scissor), no transform. It eats
  register writes delivered through the GIF and kicks a primitive each time a
  vertex register is written.
- **IOP**: the PS1 CPU, running I/O (pads, DVD, memory cards, sound via SPU2).
  Not needed for rendering beyond reading the pad.

Caches (EEO p.17): I-cache 16 KB 2-way, D-cache 8 KB 2-way, both with 64-byte
(4-qword) lines; write-back buffer of 8 qwords; uncached-accelerated buffer
(UCAB) of 8 qwords; 16 KB scratchpad (SPR) with its own DMA channels.

## 2. Two geometry engines, three roads into the GS

The design intent (EEO p.14-15): two geometry engines share one rasteriser.

| Engine | Path to GS | Priority | Meant for |
|---|---|---|---|
| VU1 (standalone) | **PATH1**: VU1 executes `XGKICK`; GIF reads a GS packet straight out of VU1 data memory | highest | regular bulk geometry: transform, light, perspective |
| VIF1 | **PATH2**: `DIRECT`/`DIRECTHL` VIFcodes pass data from the VIF1 FIFO to the GIF | middle | textures and GS register setup inserted into a VIF1 DMA stream |
| CPU + VU0 via main memory | **PATH3**: DMA channel 2 (GIF) from main RAM or SPR | lowest | display lists built by the EE core / VU0 macro mode; textures |

The GIF arbitrates at **GS packet** boundaries: whenever a path finishes a GS
packet (the GIFtag with EOP=1), pending requests from the other paths are
checked in priority order (EEO p.60). So a PATH3 stream of big primitives can be
interleaved with PATH1 geometry only if its GIFtags carry EOP=1 frequently.

The GS keeps **two contexts** (drawing environments: frame buffer, Z buffer,
texture, scissor, alpha, test...) so the two engines do not trample each other's
state; each primitive says which context it uses via `PRIM.CTXT` (EEO p.14).

## 3. The three tags

Everything that moves is a 128-bit-aligned stream with headers in it. A DMA
packet contains VIF packets, which contain GS packets.

**DMAtag** (EEO p.51): 128 bits. `QWC[15:0]` data size in qwords, `ID`/flags in
`[31:24]`, `ADDR[63:32]`, upper 64 bits free (they reach the device when TTE is
on, which is how a VIFcode pair rides in a DMAtag). Source-chain IDs:

| ID | Data transferred | Next tag | Use |
|---|---|---|---|
| `cnt` | the QWC qwords following the tag | right after that data | plain sequential chunk |
| `next` | following data | ADDR | linked list |
| `ref` | QWC qwords at ADDR | right after this tag | reference shared data in place |
| `refs` | as `ref`, with stall control | after this tag | consumer of a producer DMA |
| `refe` | QWC at ADDR, then end | none | reference and finish |
| `call` | following data, pushes return address | ADDR | subroutine (2-deep stack: ASR0/1) |
| `ret` | following data | the pushed address | return |
| `end` | following data, then end | none | terminator |

The paper uses `call`/`ret` to instance one shared primitive packet (the torus
or sphere vertices) from many places in the per-frame chain.

**VIFcode** (EEO p.57): 32 bits, `CMD[31:24]`, `NUM[23:16]`, `IMMEDIATE[15:0]`.
The important ones:

| VIFcode | Does |
|---|---|
| `UNPACK` | decompress following packed data (S/V2/V3/V4 x 32/16/8 bit, V4-5) into VU Mem at an address, optionally relative to TOPS (FLG bit) |
| `STCYCL` | sets CL/WL write cycle (skipping or filling writes) |
| `STMASK`, `STROW`, `STCOL`, `STMOD` | per-element masking and additive decompression |
| `MPG` | load a microprogram into Micro Mem |
| `MSCAL` / `MSCNT` / `MSCALF` | start a microprogram at an address / continue / FLUSH then start |
| `FLUSHE` | wait for the microprogram to end |
| `FLUSH` | wait for microprogram end and end of PATH1/PATH2 GIF transfer (VIF1) |
| `FLUSHA` | wait for microprogram end and end of all GIF transfer incl. PATH3 (VIF1) |
| `BASE`, `OFFSET` | set the double-buffer base and offset (VIF1) |
| `ITOP` | sets ITOPS, readable by the VU via `XITOP` (a "count" for the program) |
| `DIRECT` / `DIRECTHL` | send following data to the GS via PATH2 |
| `MSKPATH3` | mask PATH3 so textures do not steal the GIF |
| `MARK` | set a register the EE can poll to see how far the stream got |
| `NOP` | padding |

**GIFtag** (EEO p.61): 128 bits. `NLOOP[14:0]`, `EOP[15]`, `PRE[46]` (write PRIM),
`PRIM[57:47]`, `FLG[59:58]` (00 PACKED, 01 REGLIST, 10 IMAGE), `NREG[63:60]`,
`REGS[127:64]` (16 x 4-bit register descriptors). In PACKED mode each qword
after the tag is one register write formatted for the descriptor (PRIM, RGBAQ,
ST, UV, XYZF2, XYZ2, FOG, A+D for any register, NOP); NLOOP counts how many
times the NREG descriptors repeat. REGLIST mode packs two raw 64-bit register
values per qword. IMAGE mode streams raw data into HWREG for texture upload.
The paper's observation: the VU program can read the vertex count straight out
of the GIFtag's NLOOP, so the tag doubles as the per-primitive header.

## 4. DMAC behaviour that matters

- Transfers are in qwords, sliced into 8-qword bursts, with arbitration between
  channels after each slice; CPU accesses also get slots (EEO p.50). SPR
  transfers are not sliced (burst). The SCEE slides claim aligning referenced
  data on 8-qword boundaries speeds DMA 30-40%.
- Stall control (`refs`/`cnts`, D_STADR) lets a drain channel trail a source
  channel so a producer (e.g. VU0 results landing in memory) feeds a consumer
  (VIF1/GIF) without CPU involvement (EEO p.54).
- MFIFO: a ring buffer in main memory fed from SPR and drained by VIF1 or GIF
  (EEO p.55); absorbs stalls when VU1 or the GS is the bottleneck.
- GIF arbitration modes (Bain, "Texture and Geometry Syncing"): in the default
  continuous mode PATH1/PATH2 wait for a PATH3 GS packet to finish (EOP). In
  intermittent mode (GIF_MODE.IMT, only for IMAGE-mode PATH3 data) the GIF
  re-checks PATH1/PATH2 every 8 qwords, so texture uploads interleave with
  XGKICKs. `FLUSHA` is the only VIF flush that waits for PATH3. Gating PATH3
  from the geometry stream with `MSKPATH3` needs at least 24 qwords between
  enable and disable (VIF1 FIFO 16 qwords + one 8-qword slice), and a
  `FLUSHA` before re-enabling.
- The DMAC is "a pigeon-hole stuffer": channel 1 (VIF1) and channel 2 (GIF)
  have hard-wired destination FIFOs. The GIF FIFO and the VU memories are also
  memory-mapped, so the EE can poke the GS directly for bring-up (paper p.11).

## 5. VU1 from the programmer's seat

- 64-bit LIW: upper 32 bits drive the four FMACs (one 4-wide float op per cycle,
  4-cycle latency); lower 32 bits drive FDIV (7-cycle DIV/SQRT, 13-cycle RSQRT),
  EFU (VU1 only: ESIN, ECOS... results in P), IALU (16-bit ints), LSU (128-bit
  loads/stores with xyzw masks), branches, random unit (EEO p.36-41).
- Registers: VF00-VF31 (VF00 = 0,0,0,1 constant), VI00-VI15 (VI00 = 0), ACC,
  I (immediate), Q (FDIV result), R (random), P (EFU result), flags.
- Broadcast forms (`MULAx`, `MADDAy`, `MADDAz`, `MADDw`) give a 4x4 matrix times
  vector in 4 upper instructions; with the divide and load/store software
  pipelined a perspective transform runs at 7 cycles per vertex, limited by the
  scalar divider (VU paper p.44; clipping paper). Latencies quoted by Sony:
  matrix*vector 8 latency / 4 throughput, one vertex incl. divide 19 / 8 (EEO
  p.40).
- `FTOI4` converts to the GS's 12.4 fixed-point XY format; `ITOF0/4/12/15` and
  VIF unpack of 8/16-bit data are how compressed geometry is expanded.
- `XTOP` reads the TOP register (the base of the buffer the VIF just filled),
  `XITOP` reads ITOP, `XGKICK vi` hands the GS packet at VU Mem address `vi`
  (in qwords) to the GIF via PATH1 and continues executing. VU1 data memory is
  1024 qwords; the VU addresses it in qwords and the GIF reads it concurrently.
- Double buffering (EEO p.59): VIF1 `BASE`+`OFFSET` define two areas; `UNPACK`
  with FLG=1 writes relative to TOPS; `MSCAL` swaps TOP and TOPS, so the program
  processes the buffer the VIF just finished while the VIF fills the other.
- `CLIP` compares xyz against |w| and shifts 6 bits into the clip-flag register
  (holds 4 vertices); `FCAND`/`FCOR` test them. The GS cannot clip, so VU code
  either trivially rejects, uses a guard band plus GS scissor, or clips in
  software (clipping paper).
- The ADC bit of `XYZ2` (set per vertex in PACKED mode) suppresses the kick, so a
  whole torus can be one long strip with "don't draw" vertices at the band
  seams (paper p.24).

## 6. GS from the programmer's seat

- Primitives: point, line, line strip, triangle, triangle strip, triangle fan,
  sprite. `PRIM` carries type plus Gouraud (IIP), texture (TME), fog (FGE), alpha
  blend (ABE), antialias (AA1), ST vs UV (FST), context (CTXT), FIX.
- Per vertex you write colour (`RGBAQ`), optionally texture coords (`ST` or
  `UV`), then `XYZ2` or `XYZF2`, which is the **kick**: the GS consumes a vertex
  and draws when it has enough for the primitive type. `XYZ3`/`XYZF3` write
  without kicking. Coordinates are 12.4 unsigned fixed point in a 4096-unit
  space offset by `XYOFFSET` (the convention is to centre the screen at 2048),
  Z is an unsigned integer.
- Local memory is 4 MB organised in 8 KB pages (frame/Z caches are page-sized;
  the SCEE slides recommend 32-pixel-wide strips to limit page misses). Frame
  buffer, Z buffer and textures are placed by base-page and width registers;
  a 512x448 32-bit double-buffered frame plus Z already uses ~2.6 MB.
- Rasterisation conventions (jbit's sprite note, confirmed on hardware): the
  centre of a pixel is at .0 and the centre of a texel at .5; the GS does not
  draw the bottom/right edge of a primitive (so adjacent triangles tile without
  overlap, and a 32-pixel sprite drawn from 0 to 31 fills 31 pixels). For
  pixel-perfect linear-filtered sprites use UV (0.5,0.5)..(W-0.375,H-0.375)
  against XY (0,0)..(W-0.9375,H-0.9375), i.e. one 1/16 step short of W.
- Throughput (SCEE slides): 16 pixels/cycle untextured (2.4 Gpix/s, ~75 M flat
  tris/s), 8 pixels/cycle textured (1.2 Gpix/s); 48 GB/s internal bandwidth.
  Alpha blending is free. The GS input FIFO fills on large primitives; when it
  is full the GIF stops requesting, XGKICK stalls VU1, and VIF1 stalls on
  MSCAL/FLUSH, which is exactly the chain of stalls in the paper's timing diagrams.
- Display: PCRTC reads one or two rectangles (DISPFB/DISPLAY) with a merge
  circuit; double buffering is a swap of DISPFB base pages after vsync, and
  `FINISH`/`SIGNAL` with the CSR register tell the EE when drawing is complete.

## 7. EE core memory model

- Three access modes (EEO p.18): cached (through D-cache + WBB), uncached (write
  straight through WBB), uncached accelerated (reads via the 8-qword UCAB).
  Display-list building is one-way streaming data, so Sony's guidance, and the
  paper's code, build DMA packets in uncached-accelerated memory and keep
  cached memory for data with reuse. Anything built in cached memory must be
  written back (`FlushCache(0)` / `SyncDCache`) before the DMAC reads it.
- The kernel maps main RAM three times in the user segment: 0x0000_0000 cached,
  0x2000_0000 uncached, 0x3000_0000 uncached accelerated; SPR appears at
  0x7000_0000. (Convention of the PS2 kernel/TLB setup; see `ee-core.md` for the
  manual's cache-mode bits.) Hardware registers live at 0x1000_0000 (EE), VU
  memories at 0x1100_0000, GS privileged registers at 0x1200_0000 (EEO p.25).
- SPR is not "fast memory" so much as "memory off the bus": use it to batch
  writes while the DMAC is streaming, then burst them out with the fromSPR
  channel (paper p.12).

## 8. The Lobster renderer, as designed in the paper

Scope chosen by Green (option 2 of 4): the EE core walks the horn grammar and
produces, per primitive instance, an object-to-screen 4x4 matrix, a 3x3
object-to-light matrix and a surface colour; VU1 transforms and lights a stock
object-space torus or sphere with them and kicks the result. Pipeline per frame:

1. Once at start: upload both VU1 programs with `MPG` (torus and sphere
   variants; the sphere needs three GIFtags: two fans plus one strip).
2. Per frame: `BASE`/`OFFSET` and an `UNPACK` of the light constants to VU Mem 0
   (3x3 transposed light direction matrix + 3x4 light colours incl. ambient),
   so three directional lights cost the same as one (three dot products as one
   3x3 multiply via broadcast MADDs).
3. Per primitive type change: `call` the shared packet that `UNPACK`s the
   GIFtag + object-space vertices/normals (triangle-strip order, ADC bits in the
   normal's w) into buffer A at qword 17.
4. Per instance: `FLUSHE`; `UNPACK` the header at qword 7 (4x4 object-screen
   matrix, 3 rows of the light matrix, colour*255, input and output buffer
   addresses); `MSCAL` the program. The program reads the vertex count from the
   GIFtag's NLOOP, transforms each vertex (matrix, divide by W, `FTOI4`),
   lights each normal, multiplies by surface colour, writes RGBA + XYZ2 to the
   output buffer and `XGKICK`s it. Output alternates between buffers B and C so
   the next instance can be computed while the previous kicks.
5. Frame level: two 80000-qword DMA packets in uncached-accelerated memory;
   build the next frame's packet while the previous one renders, swap at vsync.

VU1 memory layout used: constants at 0-6, header at 7-16, buffer A from 17,
output buffers at BASE 349 with OFFSET 337 (so 349-685 and 686-1022).

Numbers to beat: VCL produced a 22-cycle inner loop for transform+light; Green
lists moving the light transform out of the loop (saves 4+ cycles/vertex),
double-buffering the header to drop the `FLUSHE`, coding the horn matrix chain
as a VU0 microprogram (needs sin/cos/pow approximations: no transcendental
instructions on VU0), and ultimately moving the whole horn into VU1 (the
"monster program", serialising everything on one unit).

## 9. What this project needs to prove, in order

1. Boot a program (emulator first), set up a frame buffer and Z buffer, clear,
   flip. (GS privileged registers, PATH3 GIF packets, DMA channel 2.)
2. Draw a Gouraud triangle via PATH3 from the EE. (GIFtag PACKED, PRIM, RGBAQ,
   XYZ2, XYOFFSET, SCISSOR, TEST, FRAME, ZBUF.)
3. Upload a VU1 microprogram with `MPG`, unpack data, `MSCAL`, `XGKICK` the
   same triangle via PATH1.
4. Transform-and-kick loop with a matrix and perspective divide; then lighting.
5. The horn grammar on the EE, instancing via `call`/`ret` packets, header
   unpacks and the triple-buffer scheme.
6. Then Green's optimisation list.

## 10. Facts checked first-hand against the manuals (2026-12-12)

The items I was unsure of in the paper-level picture, resolved by reading the
pages themselves. The detailed notes carry the full tables.

**VIF synchronisation (EE p.111-116)**
- `UNPACK` does not wait for anything: an UNPACK into memory the running
  microprogram still reads is a race. That is why the paper puts `FLUSHE` before
  each per-instance header UNPACK (and lists double-buffering the header as the
  way to remove it). `MPG`, by contrast, does wait for the running microprogram
  to end before loading code (EE p.120), so a program reload needs no FLUSHE.
- `MSCAL addr/8` waits for the running microprogram to end, then starts the new
  one. This is the stall the triple-buffer timing diagrams rely on.
- `MSCNT` waits for the program to end and continues from the address after the
  E-bit instruction. `MSCALF` waits for the program AND for PATH1/PATH2 GIF
  transfer to end before starting.
- `FLUSHE` waits for the microprogram only. `FLUSH` waits for the microprogram
  and PATH1+PATH2 transfer, with a documented hole: if the last `XGKICK` carries
  the E bit and an earlier XGKICK's PATH1 transfer is still running, FLUSH
  returns when the earlier transfer finishes and does not wait for the E-bit
  kick. `FLUSHA` additionally waits until there is no PATH3 request.
- `OFFSET` also resets the double-buffer state: clears DBF and loads TOPS from
  BASE (EE p.105). `ITOP` writes ITOPS, which the VU reads with `XITOP` (p.107).

**VU1 pipeline (VU p.44-55)**
- FMAC stages M T X Y Z S: results are usable 4 cycles later; the hardware
  interlocks on VF registers per field (x/y/z/w checked independently), so no
  NOPs are required for correctness, only for speed. VF00 and VI00 are never
  hazard-checked.
- Integer ALU latency is 1 with bypasses; the only integer hazard is a
  load/store (ILW/ILWR) into a VI register.
- ACC, I, Q, P, R have no hazard checks. `DIV`/`SQRT` write Q after D1-D6 + F
  (7 cycles), `RSQRT` after D1-DC + F (13). A `MULq` issued before the F stage
  silently uses the previous Q (VU p.47, Figure 3-8). Put six other
  instructions between, or `WAITQ`. A second DIV while one is in flight stalls
  on the divider resource.
- When upper and lower instructions in one pair write the same register, the
  upper wins and the lower result is dropped, even for different fields (VU
  p.44).
- Conditional branches have one delay slot. A branch that tests an integer
  register needs one instruction between the instruction that sets it and the
  branch; flag-reading instructions (FCAND, FSAND, FMAND...) are the exception
  and may be followed immediately by the branch (VU p.50).
- Status/MAC flags are written at the S stage; a flag read too early sees an
  older instruction's flags (VU p.51).
- `XGKICK` issues without stalling; a second XGKICK while the first PATH1
  transfer is still running stalls the instruction after it (not the XGKICK
  itself) until the first transfer completes (VU p.52). The GIF reads VU Mem
  asynchronously, so a kicked buffer must not be rewritten until the kick is
  known to be finished (a later XGKICK's stall, or program end, guarantees it).
- E bit: one-instruction delay slot after the E-bit instruction, then the
  program stops and TPC holds the next address. The delay slot may not hold a
  branch, XTOP/XITOP, XGKICK, any VU Mem load/store, or another E-bit
  instruction. FDIV/EFU in flight finish after termination (VU p.54).
- VU memories as seen by the EE (VU p.55): MicroMem0 0x1100_0000, VUMem0
  0x1100_4000, MicroMem1 0x1100_8000, VUMem1 0x1100_C000; accessible when the
  VU is stopped.

**GIF PACKED formats (EE p.153-155)**
- `RGBAQ`: R[7:0], G[39:32], B[71:64], A[103:96]; Q is taken from the GIF's
  internal register, which `ST` sets and which resets to 1.0 at each GIFtag.
- `ST`: S[31:0], T[63:32], Q[95:64] floats. `UV`: U[13:0], V[45:32] as 10.4.
- `XYZ2`: X[15:0], Y[47:32] signed 12.4; Z[95:64] 32-bit; ADC[111] (1 = send
  to XYZ3, i.e. no drawing kick).
- `XYZF2`: X[15:0], Y[47:32]; Z[91:68] 24-bit; F[107:100]; ADC[111]. The low
  nibble of the Z and F words is dropped, which is why `FTOI4` output can be
  stored straight into the qword.
- `A+D`: DATA[63:0], ADDR[71:64]. Warning in the manual: do not use A+D on
  PATH3 while PATH1 is active in parallel (rare GS hang).
- With PRE=0 the PRIM step still costs one idle GIF cycle per tag.

**GS coordinates and kicks (GS p.23-24, 38-45, 136)**
- Primitive coordinate space is 0..4095.9375 in 12.4 unsigned fixed point;
  window coordinates are primitive minus `XYOFFSET` (OFX[15:0], OFY[47:32],
  also 12.4). Pixel centres sit at integer window coordinates. Centring with
  XYOFFSET = 2048 is a convention that keeps signed clip-space results
  positive.
- `FBP` is the frame address in 2048-word (8 KB page) units; FBW is a multiple
  of 64 pixels; height is only bounded by SCISSOR.
- Writing `PRIM` resets the vertex queue. XYZ2/XYZF2 = vertex kick + drawing
  kick; XYZ3/XYZF3 = vertex kick only; RGBAQ/ST/UV/FOG never kick. Flat shading
  uses the colour set before the drawing kick.
- Fill rule: a pixel whose centre lies on a left or top edge is drawn, on a
  right or bottom edge it is not; shared edges never gap or double-draw. Line
  end points are not drawn.
- Register writes and drawing are processed strictly in order, but a texture
  or CLUT freshly written by host-local or local-local transfer must be
  preceded by `TEXFLUSH` before first use.

**Added from the detailed digests, each re-checked against the cited page**
- The VIF1 double buffer is strictly two-way: every `MSCAL`/`MSCALF`/`MSCNT`
  copies TOPS to TOP, flips DBF and reloads TOPS from BASE or BASE+OFST
  (EE p.99-101, p.135). The paper's third buffer is absolute addressing chosen
  by the microprogram, not a hardware feature.
- `MSCAL`/`MSCALF` IMMEDIATE is the Micro Mem address divided by 8 (EE p.114,
  p.116), matching `torus_start_here >> 3` in the paper.
- DMA `call`/`ret` nest two deep (ASR0/ASR1). A third `call` stops the channel
  without transferring that packet; `ret` on an empty stack ends the chain
  (EE p.55, p.59-60).
- Writing CHCR.STR=0 alone may not stop a running channel. Hold the DMAC with
  D_ENABLEW (CPND bit 16), do two or more uncached reads, then clear STR, then
  restore D_ENABLEW; restore CHCR[31:16] before resuming a chain (EE p.62).
- Set VIFn_ERR.ME0=1 at init on both VIFs: the DMAtag-mismatch detector is
  documented as faulty (EE p.142, p.146).
- `MSKPATH3` (VIF1) and GIF_MODE.M3R are independent masks; PATH3 runs only
  when both are clear and each is cleared only by its own setter (EE p.149,
  p.163).
- `LQ`/`SQ` mask the low four address bits silently and never raise an
  alignment error (ISA p.141, p.287); `LQC2`/`SQC2` do fault. Align every
  128-bit object to 16 bytes.
- `BC2T`/`BC2F` test whether VU1 is running, not VU0 (VU p.230-232). Poll
  VPU-STAT bit 0 (VBS0) for VU0.
- No bus snooping: write back cached buffers (or build packets in uncached
  accelerated space) and execute `SYNC.L` before writing the kick register, so
  the write-back buffer has drained (EEC p.41, p.126, p.138; ISA p.121).
- The EE FPU is not IEEE 754: truncation only, no NaN, infinity or denormals,
  x/0 gives +-Fmax silently (EEC p.162-165). The VU floats behave the same way
  (VU p.26-29). Grammar code that tests for NaN or relies on rounding modes
  will misbehave.

Still to confirm against ps2sdk rather than the manual: the 0x2000_0000 /
0x3000_0000 uncached windows and the 0x7000_0000 scratchpad address are kernel
TLB conventions that no manual states (the EE Core manual only defines the TLB
C-field modes 2, 3 and 7 and the S bit).

## Glossary

qword: 128 bits. Slice: 8 qwords, the DMA arbitration unit. GS packet: one or
more GS primitives (GIFtag + data) ending with EOP=1. GS primitive: GIFtag +
data. Context: a GS drawing environment (two exist). Display list: a batch of
GS primitives. VU Mem / Micro Mem: VU data / program memory. TOP/TOPS/ITOP: VIF
double-buffer registers visible to the VU. Kick: writing XYZ2/XYZF2, which makes
the GS consume a vertex.
