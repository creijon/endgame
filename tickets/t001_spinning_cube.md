[t001] Spinning Cube

### Goal

Draw a Gouraud-shaded, Z-buffered spinning cube on the PS2, in two passes that share one architecture: first with the EE building the GS packet and sending it over PATH3, then with VU1 transforming the same vertices and kicking the packet over PATH1. The point is to put the lifespan-oriented design from Spock in place before the procedural renderer, so that later tickets only add scene content and VU1 programs.

### Status

In progress: both passes run on PCSX2 (2026-12-12; the VU1 pass again with the four-vertex loop on 2026-12-13); the hardware run is still to do.

### Related

- [t002] Clipping, [t003] Textured Cube, [t004] Bunny: the planned samples that build on this framework and VU1 loop.

### Claude

**Done (2026-12-12), uncommitted until reviewed**

- **Framework** in `framework/` (`libps2fw.a`, namespace `endgame`), mirroring Spock's names: `Foundry` (DMAC, GIF, VIF1 and GS reset, `SetGsCrt`, synchronous VIF1/GIF sends, `uploadVu1Program` by MPG), `Presenter` (two PSMCT32 frame buffers and a PSMZ32 Z buffer, the display registers, FINISH and VSINT waits, the DISPFB flip), `Renderer` (the clear packet; subclasses record a frame), `FrameState`/`FrameStatePool`/`FrameStateGuard` (one DMA chain per slot in uncached-accelerated memory), `Conductor` (builds the chain around the renderer's content and kicks it), `App` (owns the three, runs update then renderFrame). Underneath: `hw.h` (register addresses and bit encoders, host-compilable), `packet.h` (word/qword cursor with the MPG and DIRECT alignment rules), `packet_buffer.h` (128-byte aligned memory through the 0x30000000 window), `dma.h` (Normal and source-chain kicks, busy, wait), `math.h` (column-major Mat4, perspective, lookAt, and `gsViewport` which folds the 2048 offset, the y flip and the Z range into the matrix so one matrix does everything), `debug.h` (`PS2_ASSERT`, which prints and halts).
- **Per-frame chain** (same for both passes): `ref` environment packet for the image, `ref` clear packet, `cnt` with the renderer's content, `refe` FINISH. On the GIF channel (PATH3) the referenced packets are GS data. On the VIF1 channel the chain is sent with TTE=1 and each tag's upper 64 bits are `[NOP][DIRECT n]`, so the VIF forwards the GS packets over PATH2 in order with the VIF content between them.
- **Sample** `samples/src/s01_cube.cpp`, built three times from one file: `s01_cube.elf` (EE transforms, PATH3), `s01_cube_vu1.elf` (VU1 transforms, PATH1, VCL program) and `s01_cube_vu1_hand.elf` (the same with the hand-scheduled program), switched by `CUBE_VU1` = 0, 1, 2. The cube is Spock's six-colour cube with the colour fading across each face so the Gouraud shading shows. Its 36 vertices are a literal table of nine `VertexGroup`s: four vertices each, positions swizzled into `x[4]`, `y[4]`, `z[4]` (one qword each in VU Mem) and four colours; the EE pass reads the same table one lane at a time. The camera orbits at radius 5, height 3.
- **VU1 program** `samples/src/s01_cube_vu1.vcl` (VCL source; openvcl schedules it into a .vsm in the build directory and dvp-as assembles that; 68 instructions): XTOP, load the four matrix columns, then nine iterations of four vertices each: three `LQ` of the swizzled positions and four of the colours; four MULAx/MADDAx/MADDAx/MADDw chains, each broadcasting lane x, y, z or w of the position qwords, so every result is an ordinary per-vertex qword and nothing is transposed back; four `DIV`s, each issued while the other vertices are still being transformed or converted; `MULq` on all four fields, so w becomes w/w within rounding of 1 and `FTOI0.zw` turns it into 0 or 1 (ADC clear without a separate instruction); `FTOI4.xy`; `FTOI0` of the colours; eight `SQ`s; then XGKICK of the GIFtag at qword 79 followed by the 72 output qwords. The loads and stores use offsets from one pointer per buffer, bumped once per group. `openvcl --cost --cost-loop groupLoop=9 <build>/s01_cube_vu1_prog.vsm` puts the loop at 58 words and 64 cycles per group of four, against 36 cycles per vertex for the one-vertex loop it replaced. VU Mem: matrix buffers at 0 and 8 (BASE 0, OFFSET 8), vertex groups at 16..78 (7 qwords each), GIFtag at 79, output at 80..151. Per frame the EE sends 5 qwords: STCYCL, UNPACK V4-32 FLG=1 of the matrix, MSCALF, FLUSH.
- **Host tests** in `tests/` (110 checks): every encoder against ps2sdk's macros (compiled separately with `-D_EE`), the Packet alignment rules, and the cube projection staying on screen with Z in (0, 2^24] all the way round the orbit for both video modes. `make test`.
- **Build**: top-level `Makefile` puts the toolchain on PATH and builds `framework/` then `samples/`, with all output out of tree in `../build/endgame/{framework,samples,tests}` (override with `BUILD_ROOT=`); `make CUBE_MAX_FRAMES=600` in `samples/` builds a self-terminating variant for the emulator.
- **Results on PCSX2 2.8.2** (SCPH-70004 BIOS, OpenGL renderer): both ELFs boot, print their setup lines, and run at 50 fps in PAL 640x512 interlaced field mode. The PATH3 build ran 2700 frames and the PATH1 build 2100 frames, every frame presented, no assertion. Screenshots in `docs/images/t001_pcsx2_*.png` show the Gouraud-shaded, Z-buffered cube orbiting (the PATH3 one was taken before the MAGH fix, so its picture is 480 wide). The emulator's EE console output needed `EnableEEConsole = true` in `~/.config/PCSX2/inis/PCSX2.ini`.
- **Results on PCSX2 with the four-vertex loop (2026-12-13)**: `s01_cube_vu1.elf` ran 600 frames, 599 presented, no slot or FINISH waits, no assertion, and the picture is the same cube; `s01_cube.elf` (same literal table, EE pass) likewise. Screenshot `docs/images/t001_pcsx2_path1_groups.png`. `s01_cube_vu1_hand.elf` (hand-scheduled program, 100 instructions, 138 qwords of resident data) also ran 600 frames, 599 presented, no waits, no assertion, same picture: `docs/images/t001_pcsx2_path1_hand.png`.
- **Mistakes found and fixed on the way**: the digest's MPG rule had the alignment backwards (the code must be in word 1 or 3, EE p.88), and the GS digest read the MAGH table on GS p.86 as magnifications rather than set values, which made the picture 480 wide on PCSX2; 640 wide needs MAGH=3, DW=2559. Both notes are corrected.

**Done (2026-12-13), uncommitted until reviewed**

- **Four vertices per VU1 iteration** with the positions swizzled `[xxxx] [yyyy] [zzzz]` per group, as described above; `corner()` and the constexpr generator are gone, the table is literal (checked equal to the generated one, vertex by vertex, on the host).
- **openvcl 0.4.0, measured on this loop**: its scheduler follows source order closely and schedules after register allocation, so the source has to be in roughly the order the schedule should have, and names whose live ranges do not overlap get the same register (which then serialises them). `lq`/`sq` with offsets and one pointer bump per group schedule better than the `(ptr++)` forms (62 words down to 58). Its generic software-pipeline rewrite only considers loops marked `--LoopCS` at the label with `iaddiu`/`isubiu` induction updates, and refuses this loop with `multi_store_loaded_suffix_stream` (loads, more than one `DIV` and more than one store to carry into the next iteration), although its planner estimates a 29-cycle main loop. A prologue/kernel/epilogue written by hand in VCL came out worse than the plain loop (allocator reuse forced the next group's loads behind this group's stores).
- **Against the GDC 2002 clipping talk, p.16** (`docs/papers/final-gdc2002-clippingps2.pdf`): that loop is 28 words for four vertices, 7 cycles per vertex, bounded by DIV throughput alone. It is modulo-scheduled across iterations: four vertices in flight in rotating registers (vf8..vf11, one register per vertex from `lq` through transform, `DIV`, `MULq` and `FTOI4`), one `DIV` every seven words with each Q read in the last word before the next lands, the translation column first (`mulaw ACC, col3, vf0`) so the chain ends in the vertex's own register, output written in place over the input (ST, RGBA untouched, XYZ2 over the position), and an `ibeq ... exit` after every vertex so the count need not be a multiple of four. Its data is AoS (position qwords at stride 3, component broadcast from the vertex's own fields), not swizzled: the swizzle saves one load per four vertices, in the lower pipe, which is not where the time goes. Ours keeps the group in flight only within one iteration, so the transform lead-in, the 28 cycles of divides and the convert-and-store tail add up: 58 words. Written in VCL with a priming `DIV` before the loop (it refuses a Q read before any `DIV`), the p.16 structure keeps its Q timing but schedules to 43 cycles per four; the 28 needs hand-written .vsm.
- **Hand-scheduled program** `samples/src/s01_cube_vu1_hand.vsm` (dvp-as source, 100 words, built into `s01_cube_vu1_hand.elf` with `CUBE_VU1=2`), the p.16 loop adapted to the swizzled groups. Kernel of four seven-word blocks, 28 words per group; block k transforms vertex 4j+k (MULA/MADDA/MADDA broadcasting lane k of the x, y, z qwords, MADDw into VF08+k), divides vertex 4j+k-1 at w4 (four words after its MADDw), multiplies vertex 4j+k-3 by Q at w3 (the last word before the next Q lands), converts vertex 4j+k-4 with FTOI4.xy and FTOI0.z into VF12 at w1 and w2 and stores it at w6. Every VF read sits exactly four words after its producer, so nothing stalls, and the kernel's 28 upper slots are all used. VF12's w is zeroed once and never written, so ADC is clear without an instruction. The RGBAQ qwords are uploaded into the output packet once and the loop stores only the XYZ2s (page 16's prelit colours). The group's y and z load at block 0 w1 and w2, the next group's x at block 3 w5, in the word after the last read of the old one. Prologue = iteration 0 without the stages that have no vertex yet (28 words); epilogue = one iteration that only finishes group 8 (34 words with the XGKICK). `openvcl --cost --cost-loop group_loop=8 samples/src/s01_cube_vu1_hand.vsm` reports no issue, FDIV or WAITQ stalls and 296 cycles per frame (38 + 8 x 28 + 34), against 585 for the VCL loop and about 1300 for the original one-vertex loop. Verified on PCSX2 (2026-12-13): 600 frames, same picture as the other two builds.

**Decisions**

- PAL by default, NTSC a one-word change in `main()`: the user's consoles are European. The two video modes differ only in `extentFor()` and the DISPLAY DX/DY placement.
- Kernel syscalls only (`SetGsCrt`, `GsPutIMR`, `FlushCache`); everything else is written against the registers in the notes. No gsKit, no libdma/libgraph/libdraw.
- The 0x30000000 uncached-accelerated window is confirmed in ps2sdk's `kernel.h` (`UNCACHED_ACCL_SEG`) and used for every packet buffer.
- **Vertex format for everything that follows (user, 2026-12-13, from the hand-scheduled loop's result)**: VU1 vertex data is groups of four vertices with the positions swizzled into `[x0 x1 x2 x3] [y0 y1 y2 y3] [z0 z1 z2 z3]` qwords, as the cube is, and every packet is padded to a multiple of four vertices. Meshes imported later are pre-processed into that layout rather than transformed on the fly. The GIFtag's NLOOP can stay at the real vertex count, so the padding is transformed but never drawn.
- The frame-in-flight wait in `FrameStatePool::acquireFrame` can never trigger with one DMA channel, because `Conductor::submit` must wait for the channel to go idle before it can kick the next chain anyway. The waits that matter are FINISH and VSINT in `Presenter::presentPending`; the Presenter counts frames where the EE had to wait for FINISH and `App` prints it with the slot-wait count every 300 frames.

**Left for later**
- The hardware run (ps2link or a USB loader).
- The group count is hard-coded as 9 (36 vertices, a multiple of four) in the VU1 program; a later program should take the count from ITOP and handle a partial group, as p.16's loop does with its mid-iteration exit.
- The VCL loop stays at 16 cycles per vertex; the hand-scheduled .vsm is the 7-cycle reference beside it. Baking the colours into the output packet, as the hand version does, would also take four conversions and eight memory operations per group out of the VCL loop.
- No clipping: the orbit keeps the cube in view, so nothing guards against vertices outside the GS coordinate range.
- `uploadVu1Program` splits at 256 instructions but has only been exercised with 32.

**Already in place before implementation**
- **Reference notes:** `docs/notes/architecture.md` section 9 gives the build order this ticket follows, and section 10 lists the hardware facts checked against the manuals. `docs/notes/gs.md` ends with a 640x448 recipe (FBP 0 and 140, ZBP 280, XYOFFSET, SCISSOR, TEST, PMODE, DISPLAY2) that is the display environment for this ticket.
- **Design to mirror:** Spock's `docs/spock_lifespans.md` and `samples/src/s01_cube.cpp`. The cube there is inline vertex data plus a renderer whose `render()` pushes one MVP matrix, and an app whose `update()` orbits the camera. The PS2 cube keeps that shape.
- **Toolchain:** ps2toolchain at `/usr/local/ps2dev` (GCC 15.2.0 for the EE, `dvp-as` for VU code).

**Lifespans, mapped from Spock to the PS2**

Each lifespan still ends where the host waits for the hardware. On the PS2 there are no semaphores; the waits are a DMA channel going idle, the GS raising FINISH, and the vertical blank.

| Spock lifespan | Owner | PS2 equivalent | What ends it |
|---|---|---|---|
| Device | `Foundry` | GS reset and video mode (`SetGsCrt` syscall), DMAC enabled (D_CTRL), VIF1 reset with ERR.ME0=1, VU1 microprogram uploaded with MPG | end of run |
| Surface and swapchain | `Presenter` | two frame buffers and one Z buffer in GS memory, DISPFB/DISPLAY/PMODE, the flip | a video mode change (never, in practice) |
| Scene | `Renderer` subclass | the drawing context as a static GS packet (FRAME, ZBUF, XYOFFSET, SCISSOR, TEST, PRMODECONT, COLCLAMP), the cube's 36 vertices as a static packet, and in pass 2 the VU1 program plus the vertices resident in VU Mem | scene change: FLUSH on VIF1 so VU Mem can be rewritten |
| Frame in flight | `FrameStatePool` | one DMA packet per slot in uncached accelerated memory, holding the per-frame matrix (pass 2) or the transformed vertices (pass 1) | the slot's DMA channel reports done (CHCR.STR=0 or D_STAT.CISn), which frees the packet memory |
| Swapchain image | `Presenter` | the frame buffer being drawn into | FINISH in CSR after a FINISH register write, then VSINT, then DISPFB is pointed at it |

Two frames in flight are enough: the frame-in-flight wait only guards the packet memory, and the GIF FIFO drains a packet long before the GS has drawn it. The frame buffer flip is a separate, later wait.

Keep Spock's class names where the lifespan is the same (`Foundry`, `Presenter`, `Renderer`, `FrameState`, `FrameStatePool`, `Conductor`, `App`) so the two codebases read alike. There is no `Window`; the display environment lives in the `Presenter`.

**To do, roughly in order**

1. **Boot and clear**
   - A crt0 and `main()` from ps2sdk's kernel library, a `Foundry` that calls `SetGsCrt`, enables the DMAC and resets VIF1 and the GIF, and a `Presenter` that writes the privileged display registers from the gs.md recipe.
   - Clear both frame buffers with a SPRITE primitive at Z=0 (ZTST=ALWAYS for the clear, GEQUAL for drawing, because bigger Z is nearer and Z is cleared to 0), FINISH, wait for CSR.FINISH, wait for vsync, flip. A solid colour that alternates per frame proves the flip and the FINISH wait.
   - Run on PCSX2 first; the first hardware run is the same binary over ps2link.

2. **Pass 1: cube over PATH3**
   - `CubeRenderer` owns the context packet and the 36 vertices (position and colour, as in s01). Per frame it transforms them on the EE (VU0 macro mode once it works, plain FPU to start), converts to 12.4 with the 2048 offset, and writes one PACKED packet into the frame's slot: GIFtag NLOOP=36, EOP=1, PRE=1, PRIM = triangle list with IIP=1 (0xB), NREG=2, REGS = RGBAQ then XYZ2. One SYNC.L, then DMA channel 2 in Normal mode.
   - `FrameStatePool::acquireFrame()` waits for the slot's channel to be idle before handing it out, as the timeline wait does in Spock.
   - `App::update()` orbits the view from a vsync count, as s01 does from `m_time`.

3. **Pass 2: cube over PATH1**
   - VU Mem layout: BASE 0, OFFSET 8 so the per-frame header (the 4x4 matrix) is double buffered by the VIF; vertices UNPACKed once with FLG=0 at an absolute address; the output packet (GIFtag plus 72 qwords) at an absolute address after them.
   - Per-frame packet on channel 1 in source chain mode with TTE=1: `cnt` tag carrying STCYCL and UNPACK V4-32 FLG=1 of the matrix, then `end` tag carrying MSCALF. MSCALF rather than MSCAL because the program's output buffer is reused every run and MSCAL does not wait for the previous XGKICK to finish.
   - The microprogram: XTOP, load the matrix, loop over the resident vertices with the MULAx/MADDAy/MADDAz/MADDw chain, DIV for the perspective divide with Q read no earlier than seven slots later, FTOI4 for X and Y and FTOI0 for Z, SQ the RGBAQ and XYZ2 qwords, then XGKICK at least four words after the last SQ and the E bit on a separate later word. Section 10 of `docs/notes/vu1-microcode.md` is the straight-line form of this loop with the stall arithmetic.
   - Assemble with the toolchain's `dvp-as`. The two passes should be switchable at build time so the PATH3 version stays as the known-good reference.

4. **Prove the waits**
   - Assert in debug builds that a slot is never handed out while its channel is running, that FINISH was seen before every flip, and that VIF1 and the GIF are idle before VU Mem is rewritten. Log a count of frames that waited, as the pool throws on a hung GPU in Spock.

**Open questions**
- **Video mode:** the gs.md recipe is NTSC 640x448 interlaced. A PAL console wants 640x512 at 50 Hz, and PCSX2 does not care. Pick one and keep the display constants in one place.
- **How much of ps2sdk:** the kernel library and its syscalls are needed regardless. The `dma`, `graph`, `draw` and `packet2` libraries would shorten step 1 but hide exactly the registers these notes exist to learn. The recommendation is to use the kernel only and write against the registers in `docs/notes`, borrowing from the ps2sdk sources when stuck.
- **Memory windows:** the 0x30000000 uncached accelerated alias for the packet buffers is a kernel TLB convention, not in the manuals. Confirm it against ps2sdk before relying on it, or use the 0xA0000000 KSEG1 uncached window to start.
- **Hardware deploy:** ps2link over the network and `ps2client`, or a USB loader. Decide once the toolchain is in.
