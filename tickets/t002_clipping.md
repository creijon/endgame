[t002] Clipping

### Goal

A large checkerboard plane made up of separate quads.  Camera moves over it.

Demonstrates: Clipping of geometry on the VU1, controller input.

### Plan

- Increase the size of the scissor rect to 2x the screen size.  That was pretty normal IIRC.
- Reject triangles that are fully outside of the clip space.
- Initially, just reject triangles that cross the near clip.

Then we have to write the triangle clipper:

- For the triangles that cross the near plane, generate a fan that starts from the vert furthest from the camera.
- Insert this triangle fan into the rendering after kicking the rest of the mesh.

### Status

Both stages run on PCSX2 (2026-12-14): guard band, rejection, controller, and the near-plane clipper. The second stage is awaiting review; nothing has run on hardware.

### Related

- [t001] Spinning Cube: the framework, the PATH1 pass and the four-vertex VU1 loop this builds on.
- [t004] Bunny: its orbit camera goes round by itself until the controller input from this ticket can drive it, and its microprogram draws without clipping.

### Claude

**The first stage (2026-12-14, committed)**

![The board on PCSX2](../docs/images/t002_pcsx2_board.png)

- **Sample** `samples/src/s02_clipping.cpp`, built as `s02_clipping.elf`. A board of 64 x 64 separate squares, each 1 across, yellow and green, drawn as s04 draws the bunny: the `.vum` embedded by `samples/src/s02_assets.S` and called from the frame. 8,192 triangles as 4,096 four-vertex strips, 16,384 strip vertices in 171 packets of 96. The camera is a `FlyCamera` flown from a `Controller`; until the pad is touched it flies a tour by itself (START hands it back), which is what unattended emulator runs show. The controls are listed at the top of the file.
- **The board** is `tools/checkerboard.py`'s output, committed as `tools/godot/assets/models/checkerboard.obj` (vertex colours in the `v` lines) with `checkerboard.tres` beside it: Color ticked, 96 vertices a packet. Imported with Godot's mesh compression off, so the corners are whole numbers exactly.
- **VU1 program** `samples/src/s02_clipping_vu1.vcl` (VCL, 110 instructions) and its EE side `samples/src/s02_clipping_vu1.h`. Per vertex: transform to clip space, `CLIP`, then clip space to GS space by a multiply and an add (the offset times w) before the divide, one `FTOI4` for X, Y and Z, colour copied from the mesh. The triangle a vertex completes is left out by setting ADC when
  - any of its three vertices is beyond the near or the far plane (`FCAND` on the two z bits of the last three judgments), or
  - all three are outside the same plane (`FCGET`, then three integer ANDs against the values kept from the two vertices before).
  Everything else goes to the GS whole and the scissor cuts it.
- **The plan's three points, as built:**
  - *Scissor rect 2x the screen.* The GS's own SCISSOR stays at the frame buffer's size: a larger one would let the GS write past the buffer, into the other frame buffer and the Z buffer. What is twice the screen is the clip volume's sides, the guard band: the matrix scales clip-space x and y down by `GUARD_BAND` = 2 and the way to the GS scales them back. This is my reading of the point; say if you meant something else.
  - *Reject triangles fully outside.* "All three vertices outside the same plane", which is the usual test and never throws away anything visible; a triangle outside but round a corner of the volume is drawn and scissored away.
  - *Reject triangles that cross the near clip.* Done, and it shows (below). Triangles across the far plane are left out the same way, which the plan does not say: beyond the far plane Z goes negative and the GS would take it for a very near one.
- **What the guard band asks of the mesh.** A triangle across the guard band's edge is drawn, so its outside vertex must still fit the GS's 12.4 coordinates, 2047 pixels either side of the centre. With the near plane as the only thing holding w up, that bounds the triangles' size: `guardBandReach()` in the header gives the furthest a drawn vertex can be, `640 + 1219 L / near` pixels in x for this view, L the longest edge. For the board (L = 1.414) the near plane can be no closer than about 1.23; the sample has it at 1.25 (reach 2020 pixels) and asserts the bound. Nearer than that, or with bigger squares, vertices wrap round and triangles streak across the screen. The clipper of the second stage does not change this: its new vertices lie inside triangles that already meet it.
- **What it looks like.** Mostly right, since the guard band takes care of the sides. Low down and looking down, the squares that reach behind the near plane vanish whole:

  ![Squares missing at the near plane](../docs/images/t002_pcsx2_near.png)

- **Framework**, three additions:
  - `eg/input/controller.h`, `src/controller.cpp`: `Controller`, one pad. `poll()` once a frame, never waiting; buttons as a bit mask with held and pressed, two sticks as -1..1 with a dead zone; finds the pad, asks for analog mode and locks it, survives unplugging. It uses the ps2sdk's libpad (`-lpad`, linked by the sample) and loads `rom0:SIO2MAN` and `rom0:PADMAN`.
  - `eg/graphics/camera.h`: `FlyCamera`, a position, yaw and pitch, with `turn()`, `move()` and `view()`. It knows nothing of the controller; the sample's `fly()` joins the two.
  - `eg/core/math.h`: `Vec3` addition and scaling.
- **Cost**, from `openvcl --cost --cost-loop groupLoop=24`, an estimate and not a measurement: 80 cycles a group of four, 20 a vertex, against s04's 66 with lighting; 18 a packet and 11 a frame. The board is 4,096 groups: 11 + 171 x 18 + 4,096 x 80 = 330,769 cycles a frame, under 6% of a PAL field. The first version asked the all-outside question with four `FCOR`s a vertex and came to 104: the flag tests of one vertex have to sit between its `CLIP` and the next, and ten of them set the pace. I have not searched source orders as I did for s04; the second stage will change this loop.
- **Tests**:
  - `tests/clipping_model.h`: what the microprogram should write for a vertex, from the description, keeping three vertices' flags as three numbers.
  - `tests/test_encoders.cpp`, 102 more checks, 356 in all: the constants' layout and values, the buffer sizes, the VIF codes of a frame; the model on cases worked by hand (where points land, each of the six flags, triangles inside, outside each side, across a side, round a corner, across near and far, and a strip forgetting a vertex after three); the guard band's bound against 200,000 random triangles of the board's size close round the eye, none drawn with a vertex out of the GS's reach, and the same triangles with the near plane four times closer, where some are; `FlyCamera`; the sticks' dead zone.
  - `tests/ee_clipping.cpp`, built by `make test-ee`: every packet of the board through the microprogram from five cameras (high above, low and looking down, standing on the board, underneath, far off a corner), VU1's memory read back and each vertex compared with the model, colour, X, Y, Z and ADC. On PCSX2: 37 checks, no failures; worst differences one sixteenth of a pixel and 3 in Z. Between them the cameras draw 137 to 7,793 of the 8,192 triangles, leave out up to 4,430 at the near or far plane and up to 4,585 outside the guard band, and draw up to 143 across the guard band's edge, none with a vertex out of reach. A triangle with a vertex within rounding of a plane is not compared: none from four of the cameras, 348 from the fifth, all at the far plane, where clip-space z and w are nearly equal for a long way.
  - To see that it can fail I ran it against three wrong microprograms: the newest vertex's z flags ignored (4 failures), two vertices outside a plane taken for three in one lane (failures from every camera), and a wrong constant in place of 0x7FFF (thousands of words).
  - `tests/test_godot_mesh.py`: the project's export now counts two meshes, and a new test checks the committed OBJ is the script's output and the exported board square by square: corners, colours as the bytes meant, the longest edge. That is also the test of vertex colours read from a Godot mesh that [t004] left open.
  - `tests/ee_mesh.h`: the chain walk and the wait-until-stopped code, moved out of `ee_bunny.cpp` so both EE tests use them. `ee_bunny.elf` rerun on PCSX2 afterwards: 25 checks, no failures.
- **Results on PCSX2 2.8.2** (as set up: multi-threaded, instant VU1): `s02_clipping.elf` built with `MAX_FRAMES=900` ran its 900 frames at 50 fps, 899 presented, no FINISH waits, no assertion. The emulated pad was found as an analog pad and read every frame.

**Not done, and not verified**

- **Nobody has flown it.** The pad was found and read with nothing pressed; no button or stick input has gone through `fly()`. The camera's arithmetic is host-tested, the directions of the controls are not: a stick may turn out to be the wrong way round.
- **Nothing here has run on a PS2**, the pad code included: libpad against a real PADMAN, a real DualShock's mode switch, unplugging.
- **The flag timing is the emulator's.** `FCGET` and `FCAND` read a register that `CLIP` writes four words later and nothing interlocks. The scheduled program has every test at least four words after its own `CLIP` and before the next one, which I checked by reading it, and PCSX2 agrees with the model; the console has not been asked.
- **Frame time on hardware is not known**, as for s04.
- **The far plane is a hard edge** at 160, well past the board from anywhere near it.

**Decisions** (mine, for review)

- **One clip volume, the guard band's**, for both questions, as the clipping talk does. A triangle wholly off the screen but inside the guard band goes to the GS and is scissored away; a second, screen-sized test would stop those at the cost of a second `CLIP` a vertex.
- **Clip space first, then GS space**, two more instructions a vertex than s04's single matrix. The second stage needs clip-space vertices, and its new ones can then go down the same instructions as the old, which is the talk's cure for tearing.
- **libpad for the pad.** The README says no ps2sdk graphics libraries; the pad is the IOP's and reached over SIF RPC, which I did not think worth writing again. It is the framework's first use of the ps2sdk beyond kernel calls.
- **The tour** when nobody is at the pad, so that the sample shows something by itself and emulator runs are repeatable.
- **A square of 1 and a near plane at 1.25**, from the bound above. Eye height on the tour is 1.5 to 6.
- **Packets of 96**: two buffers end at qword 786 of 1,024, which leaves the rest for the clipper.
- **The board as a committed OBJ** (660 KB) with the script that writes it, so that it goes through the same export as any model.
- **Cameras moved** (2026-12-15, [t100]): `FlyCamera` and `fly()` are now `dynamics::FreeCameraController` feeding a `graphics::Camera`; s04's `OrbitCamera` is `OrbitCameraController`.

**The second stage: the clipper (2026-12-14), uncommitted until reviewed**

![The same low view, cut at the near plane](../docs/images/t002_pcsx2_clipped.png)

- **What it does**, in `s02_clipping_vu1.vcl` after a packet's kick:
  - Runs only if a vertex of the packet was beyond the near or far plane.
  - Walks the packet again, one vertex at a time, same transform as the main loop.
  - Cuts each triangle that crosses the near plane and is not rejected otherwise.
  - Fan starts at the vertex with the largest w; 3 or 4 vertices; kicked at once.
  - New vertices are worked out from the inside vertex outwards, so a shared edge gets the same point from both triangles.
  - Colour: the triangle's last vertex's, for the whole fan. Enough for flat-coloured squares; a shaded mesh would need colours interpolated.
- **Memory**: two 9-qword fan buffers above the VIF's buffers (786 and 795 for the board), used alternately. Constants grew to 9 qwords (fan GIFtag, fan addresses). Largest packet is now 120 vertices, not 124.
- **Main loop**: unchanged except one `IOR` a vertex to note near/far flags; 78 cycles a group.
- **Cost** (openvcl's estimate): about 24 cycles per vertex of a packet the clipper walks, some 270 per cut triangle. A flagged packet costs a little over twice an unflagged one.
- **openvcl**: its register allocator loses values carried round a loop with branches inside. The clipper keeps those in registers withheld from it (`.init_vf vf01-vf18`, `.init_vi vi01-vi12`) and names them directly; the table is in the source.
- **Tests**:
  - `tests/clipping_model.h`: `cuts()` and `fan()`.
  - `tests/test_encoders.cpp`: 382 checks, 0 failures. Fans worked by hand (one vertex cut, two cut, shared edge, tie, the cases not cut).
  - `tests/ee_clipping.cpp` on PCSX2: 134 checks, 0 failures. 88 fans from 14 cameras compared word for word with the model; worst difference x/y 0, z 4.
  - Two broken clippers (no turn to the furthest vertex; no buffer swap) both fail it.
- **Sample on PCSX2**: 900 frames, 899 presented, no FINISH waits, no assertion. No holes at the near plane.

**Not verified (second stage)**

- Hardware: fan kicks rely on XGKICK waiting for the one before, which the emulator does not time.
- The EE test compares only the last two fans after each group: complete for separate quads, not for long strips.
- A fan's winding is not checked (nothing culls yet).
- Frame time when many packets are flagged.
