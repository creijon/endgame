# Endgame

__Playstation 2 Development Environment__

Based on the architecture of Spock: https://github.com/creijon/spock

Godot is used as an editor and asset toolchain (hence the name "Endgame" - another famous Beckett play)

<img src="docs/images/t004_bunny.png" style="zoom:50%;" />

Original Stanford Bunny model: 83,955 strip-verts, 69,451 triangles. Phong lighting. No culling or clipping.

## Project Goal

The initial idea for this was an experiment: point Claude at the official PS2 technical manuals, instruct it to do a deep analysis of them and map the hardware to the timespan-centric design from Spock.   All the manuals are publicly available and copies of them are in /docs/manuals.

It did an excellent job and I think the code structure is well suited to the PS2.  I had a suspicion it might be, since while I was writing Spock I was frequently reminded of the complex architecture of the PS2 with its multiple DMA paths and VU processors.

The current goal of this framework is to help make the PS2 more understandable without hiding the implementation details.  To that end it uses the hardware registers directly, without any third-party library dependencies.  You can use it as a learning tool or as a starting point to build your PS2 games.

The development process will follow a similar strategy to Spock; build functionality through individual self-contained sample apps.  Each sample is used to bring up a particular feature set and evolve the code architecture to be more powerful and flexible.


## Samples

| Sample            | Description                                                  | Demonstrates                                                 | Status |
| ----------------- | ------------------------------------------------------------ | ------------------------------------------------------------ | ------ |
| s01_cube          | A spinning gouraud-shaded cube.                              | Use of framework, PATH3 (EE) and PATH1 (VU1) rendering, basic VU0 math, efficent arrangement of vertex data, VU1 coding in VCL and directly in vsm. | Done   |
| s02_clipping      | A large checkerboard plane made up of textured quads.  Camera moves over it under player control.  No collisions. | Clipping of geometry on the VU1, controller input.  Separate controller and camera classes. |        |
| s03_textured_cube | A spinning textured cube.                                    | Pre-processing a PNG file into memory-ready format.  Uploading textures to GS over PATH2 and PATH3. | Done   |
| s04_bunny         | The Stanford Bunny, lit with a single directional light, viewed with an orbit camera. | Pre-processing an OBJ file into memory-ready format.  Rendering multiple packets.  Basic phong lighting on VU1. | Done   |
| s05_particles     | A fire with flame and smoke.                                 | Particle rendering, blending modes.                          |        |
| s06_hud           | A collection of text and graphic elements.                   | Immediate-mode rendering of dynamic text and other widgets.  |        |
| s07_scene         | A simple scene with a collection of meshes duplicated in different colors. | JSON serialisation, scene graph, materials, scene exported from Godot into a custom format. |        |
| s08_display_lists | The sample scene but with particle effects mixed in.         | Generic mesh classes.  The use of multiple display lists to sort the rendering of large scenes. |        |
| s09_post_effects  | Fog, color grading and depth of field.                       | Full screen post effects using depth and color buffer readback. |        |
| s10_collisions    | A small scene with objects that the player character collides with. | Bounding volumes: spheres, capsules and boxes.  These are defined in Godot and exported as part of the scene. |        |
| s11_flight        | A large rolling terrain that you can fly over.               | Bring together all of the existing samples to make a simple game.  Heightmap rendering.  Collision with a heightmap. |        |
| s12_debugging     | Debugging menus.                                             | CPU and GPU profiling counters.  Allowing in-game profiling to identify performance hotspots. |        |
| s13_forest        | A rolling terrain covered by trees.                          | Instanced rendering using billboards.                        |        |

## AI Use

I have used Claude Fable extensively in the development of this codebase.  By giving it the whole corpus of technical manuals to process it has built up a very detailed model of how the PS2 works which can be used for asking technical questions and trying experiments.  I think this is invaluable, since there aren't many publicly available examples of good code to refer to.

My focus has been:

- Design the code architecture, following from my work in Spock.
- Break down the project develop stages into self-contained samples.  This is critical as a reference tool for myself in the future or any other developers who are interested in the project.
- Some of these samples I will write by hand, others I'll rely on the AI to generate.
- Define the asset conditioning tools in Godot, but allow Claude to write them.
- Working through the use of VCL.  Claude initially wrote the VU1 code directly as vsm but I want it to be human readable so I directed it to use VCL.  My early experiments show that Claude can produce extremely efficient vsm code, so I might do that as a final optimisation.  That is really exciting, since I remember the countless hours I spent trying to squeeze the last few cycles out of the VU1 in order to ship games.
- Direct it to make key optimisations, such as the swizzling of vertex data and the use of 32-pixel wide strips when doing full-screen renders.

I think this makes sense; I want to produce something useful here and if I spent all my time optimising VU1 code and DMA packets it wouldn't be possible.  The goal is to use AI productively and to ensure that the generated code is of a high standard and can be read and understood by a human developer with good technical skills.

Once more of the fundamentals are in place I will add clean APIs for the scene tree, mesh representation, animation etc.  These will be easier for humans to use directly.

## Architecture

TDB

## Building

Development has been on Ubuntu 26.04 so far; nothing else has been tried.

### Toolchain

Everything is built with the ps2dev toolchain from https://github.com/ps2dev/ps2dev, built from source into `/usr/local/ps2dev`. Its README lists the packages each distribution needs; on Ubuntu:

```bash
sudo apt -y install gcc g++ make cmake patch git texinfo flex bison gettext libgsl-dev libgmp3-dev libmpfr-dev libmpc-dev zlib1g-dev autopoint
export PS2DEV=/usr/local/ps2dev
sudo mkdir -p $PS2DEV && sudo chown -R $USER: $PS2DEV
git clone https://github.com/ps2dev/ps2dev.git
cd ps2dev && ./build-all.sh
```

That installs everything this project uses:

- `mips64r5900el-ps2-elf-gcc` for the EE (15.2.0)
- `dvp-as` for VU microcode
- `openvcl` for compiling VU1 code (0.4.0)
- `ps2sdk` for its headers, start-up code and kernel library.

Assets are conditioned by a Godot project (see Assets below), so the build also needs:

- the Godot 4.6 .NET editor (the "mono" build; 4.6.2 here, unpacked under `~/Applications`), which the build runs headlessly
- the .NET SDK, 8 or newer (`sudo apt -y install dotnet-sdk-9.0`), which builds the project's C# plugin.

The Makefiles look for `~/Applications/Godot_v4*mono*/Godot_v4*mono*.x86_64`, then `godot` on `PATH`; anything else is `make GODOT=/path/to/the/binary`.

The reference texture tool and the tests need Python 3 with Pillow (`sudo apt -y install python3-pil`).

Doesn't use:

- `gsKit`
- `ps2sdk` graphics libraries: uses the hardware registers directly.

The Makefiles put the toolchain on `PATH` themselves, so no exports are needed in your login script. If it lives somewhere other than `/usr/local/ps2dev`, say so: `make PS2DEV=/path/to/ps2dev`.

### Framework and Samples

```bash
make
```

builds the framework library `libps2fw.a`, exports the assets from the Godot project (`make assets` does that step alone) and then builds the samples. The build is out of tree, in `../build/endgame/{framework,assets,samples,tests}` next to the checkout; `make BUILD_ROOT=/some/dir` puts it elsewhere. The sample ELFs land in `../build/endgame/samples/`:

| ELF                  | Built from                                                   |
| -------------------- | ------------------------------------------------------------ |
| s01_cube.elf         | `samples/src/s01_cube.cpp` with the EE transforming, PATH3   |
| s01_cube_vu1.elf     | the same file with VU1 transforming, running `samples/src/s01_cube_vu1.vcl` (openvcl schedules it into a vsm in the build directory, dvp-as assembles that) |
| s01_cube_vu1_hand.elf | the same again, running the hand-scheduled `samples/src/s01_cube_vu1_hand.vsm` |
| s03_textured_cube.elf | `samples/src/s03_textured_cube.cpp` with the EE transforming, PATH3; the texture is uploaded over PATH3 |
| s03_textured_cube_vu1.elf | the same file with VU1 transforming, running `samples/src/s03_textured_cube_vu1.vcl`; the texture is uploaded over PATH2 |
| s04_bunny.elf        | `samples/src/s04_bunny.cpp`: VU1 transforms and lights the bunny over PATH1, running `samples/src/s04_bunny_vu1.vcl` on each packet of the mesh; the mesh is the Godot project's export, embedded in the ELF |

`make MAX_FRAMES=600` builds samples that stop after 600 frames, for emulator runs that end by themselves (`CUBE_MAX_FRAMES=600` does it for the cubes alone). `make clean` removes the build directory.

## Assets

The intention is to use the Godot game engine as a full scene editor and asset conditioning tool.  Textures, meshes, animation data and audio samples are added to a Godot project and custom editor plugins are used to configure and process them into memory-ready assets that can either be included in the PS2 elf files or streamed in off disc.  There isn't any plan to do code generation from Godot, for simplicity and efficiency I will keep the game logic in native C++.

Currently I just support textures and meshes:

#### Textures

Textures have a `GsTextureExport` a metadata resource beside them that defines:

- source file
- GS storage mode (PSMCT32, PSMCT24, PSMCT16, PSMT8 or PSMT4)
- GS page for the texels
- GS page for the CLUT, if the texture is palleted
- color reduction
- dithering

The export writes one `.gst` file per resource: a small header and a GS packet that uploads the texture and its CLUT (if it has one) to the pages chosen.  This is compatible with PATH3 or PATH2 uploads.

#### Meshes

Meshes have a `VuMeshExport` metadata resource next to them.  The inspector shows the mesh, the most vertices a VU1 packet may hold and under **Vertex Attributes** a set of check boxes to select which attributes to export:

- position (always exported)
- normal
- ST0
- ST1
- color

The export writes one `.vum` file per resource: a header, then a DMA chain for VIF1 that unpacks the mesh into VU1 memory a packet at a time and runs the microprogram on each.  This allows the whole mesh to be rendered with one `call` tag.

The mesh is exported as triangle strips, with the vertices laid out in groups of four and swizzled positions, normals and ST attributes that the VU1 loops work on. 

`framework/include/ps2/mesh.h` describes the file in full and reads its header.

#### Exporting Assets

The export can run either directly from the editor or as part of the endgame build process:

- in the editor, **Project > Tools > Export PS2 assets**, which writes to the directory named by the `endgame/export/output_directory` project setting (`../build/endgame/assets` by default)
- headlessly, which is what `make assets` does after building the plugin with `dotnet build` and having Godot import the project (`godot --headless --path tools/godot --import`, which is what the editor does when it opens the project: a model cannot be loaded before Godot has imported it):

```bash
godot --headless --path tools/godot --script res://addons/endgame/ExportCli.cs -- export --out ../build/endgame/assets
godot --headless --path tools/godot --script res://addons/endgame/ExportCli.cs -- encode in.png -o out.gst --psm t4 --page 480 --quantize popular
godot --headless --path tools/godot --script res://addons/endgame/ExportCli.cs -- encode-mesh res://assets/models/stanford-bunny.obj -o bunny.vum --normal --packet-vertices 128
```

`tools/png2gs.py` is the reference for the `.gst` format (its docstring describes the file) and the tool for looking inside one. Its `encode` takes the same flags as the line above; for direct-colour textures, and for indexed ones whose colours already fit the CLUT, the two write the same bytes.

```bash
tools/png2gs.py dump ../build/endgame/assets/uvmapping.gst
tools/png2gs.py decode ../build/endgame/assets/uvmapping.gst -o check.png
```

On the PS2 side `framework/include/ps2/texture.h` reads the header, and `samples/src/s03_assets.S` shows how a sample embeds a file.

For meshes, `tests/vum.py` is the reader the tests use: it walks a `.vum` file's DMA chain and VIFcodes as the PS2 would. Run on a file, it prints the header and where the strip vertices go:

```bash
python3 tests/vum.py ../build/endgame/assets/stanford-bunny.vum
```

The bunny is the Stanford Bunny, from the Stanford Computer Graphics Laboratory's 3D Scanning Repository: the `bun_zipper` reconstruction, as the OBJ file in [common-3d-test-models](https://github.com/alecjacobson/common-3d-test-models).

## Tests

`make test` builds and runs the host tests in `tests/` with the host `g++` (C++20). They need the ps2sdk headers from the toolchain and nothing else, and check the register encoders against ps2sdk's own macros, the packet alignment rules, the `.gst` and `.vum` headers and the cube's projection. It then runs `tests/test_png2gs.py`, which checks the texture tool's packets, texel packing and CLUT order against the GS manual and reads every format back, `tests/test_godot_export.py`, which puts the same images through the Godot exporter and compares the files with the Python tool's, and `tests/test_godot_mesh.py`, which puts meshes through the Godot exporter, reads the files back with `tests/vum.py` and checks that the strips draw each of the mesh's triangles once, wound as the mesh has it, and that the exported bunny is the OBJ's (the two Godot tests are skipped with a message when no Godot is found). `make test-ee` builds `tests/ee_math.elf`, which compares the VU0 matrix code with the scalar version on an emulator or a console.

For s04 the host tests also check the constants the bunny's microprogram reads, the DMA chain that a frame drawing a mesh becomes, and a C++ model of the microprogram, `tests/bunny_model.h`, against cases worked by hand. `make test-ee` builds a second ELF for it, `tests/ee_bunny.elf`, after building the samples: on an emulator or a console it draws the bunny as the sample does, reads VIF1's registers and VU1's memory back, and compares every vertex the microprogram wrote with that model. Its last line of output is `ee_bunny: N checks, M failures`.

### Running

The samples have been run on PCSX2 2.8.2, the Linux AppImage, with a BIOS dumped from your own console placed in `~/.config/PCSX2/bios`. Load an ELF from System > Run ELF, or without the UI:

```bash
pcsx2 -batch -elf /path/to/build/endgame/samples/s01_cube_vu1.elf -logfile run.log
```

The samples print their set-up and a frame count every 300 frames, which PCSX2 only passes on with `EnableEEConsole = true` in `~/.config/PCSX2/inis/PCSX2.ini`. They run in PAL at 640x512; NTSC is a one-word change in `main()`.

Running on a console (ps2link and `ps2client` come with the toolchain) has not been done yet.

### Microcode Reports

openvcl reports the scheduled cost of any vsm, which is how the cycle counts in `tickets/t001_spinning_cube.md` were measured:

```bash
openvcl --cost --cost-loop groupLoop=9 ../build/endgame/samples/s01_cube_vu1_prog.vsm
openvcl --cost --cost-loop group_loop=8 samples/src/s01_cube_vu1_hand.vsm
openvcl --cost --cost-loop groupLoop=9 ../build/endgame/samples/s03_textured_cube_vu1_prog.vsm
openvcl --cost --cost-loop groupLoop=32 ../build/endgame/samples/s04_bunny_vu1_prog.vsm
```

The report counts a block from its label to the next label, so a loop with no label after it is charged on every pass for the words that follow it: 3 cycles a pass too many for the two cube programs written in VCL, whose tickets give the figures with that taken off, and nothing for the other two.

## Formatting

`.clang-format` needs clang-format 20 or newer.
