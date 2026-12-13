# endgame

__Playstation 2 Development Environment__

Based on Spock: https://github.com/creijon/spock

Uses Godot as an editor and toolchain, hence the name "endgame" - another famous Beckett play.

![](docs/images/t004_bunny.png)


## Initial Development

My initial idea was to point Claude at the official PS2 technical manuals that I remember from my time writing PS2 games.  There is a copy of them in /docs/manuals.

I instructed it to do a deep analysis of this and map the hardware to the timespan-centric from Spock.

It did a good job and the code architecutre is an ideal match for the PS2.  I had a suspicion it might be, since while I was designing Spock I kept on being reminded of the PS2 with its multiple DMA paths and VU processors in an efficient and easily understandable way.

The plan is to develop the engine as I did with Spock, by making more and more complicated samples.


## Samples

| Sample            | Description                                                  | Demonstrates                                                 | Status |
| ----------------- | ------------------------------------------------------------ | ------------------------------------------------------------ | ------ |
| s01_cube          | A spinning gouraud-shaded cube.                              | Use of framework, PATH3 (EE) and PATH1 (VU1) rendering, basic VU0 math, efficent arrangement of vertex data, VU1 coding in VCL and directly in vsm. | Done   |
| s02_clipping      | A large checkerboard plane made up of separate quads.  Camera moves over it. | Clipping of geometry on the VU1, controller input.           |        |
| s03_textured_cube | A spinning textured cube.                                    | Pre-processing a PNG file into memory-ready format.  Uploading textures to GS over PATH2 and PATH3. | Done   |
| s04_bunny         | The Stanford bunny, lit with a single directional light, viewed with an orbit camera. | Pre-processing an OBJ file into memory-ready format.  Rendering multiple packets.  Basic phong lighting on VU1. | Done   |
| s05_particles     | A fire with flame and smoke.                                 | Particle rendering, blending modes.                          |        |
| s06_hud           | A collection of text and graphic elements.                   | Rendering dynamic text and other widgets on the screen.      |        |
| s07_scene         | A simple scene with the same Stanford bunny duplicated in different colors. | The scene graph, materials, scene importing from Godot.      |        |
| s08_display_lists | The sample scene but with particle effects mixed in.         | The use of multiple display lists to sort the rendering of large scenes. |        |
| s09_post_effects  | Fog, color grading and depth of field.                       | Full screen post effects using depth and color buffer readback. |        |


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

### Framework and samples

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

### Assets

Assets are conditioned in Godot: `tools/godot/` is a Godot 4.6 .NET project whose C# plugin, `addons/endgame`, turns what is in the project into the memory-ready files the samples embed. Source assets live in the project (`tools/godot/assets/`), so open that folder in the Godot editor to work on them.

Textures come first. A PNG gets a `GsTextureExport` resource beside it (`assets/textures/uvmapping.tres` for `uvmapping.png`), which holds what the inspector shows: the source file, the GS storage mode (PSMCT32, PSMCT24, PSMCT16, PSMT8 or PSMT4), the GS page the texture goes to, the CLUT's page, how many colours to keep and how to reduce them (median cut, or `Popular`, which keeps the most frequent colours exactly and suits flat art), and dithering. The export writes one `.gst` file per resource, named after it: a small header and a GS packet that uploads the texture, and its CLUT if it has one, to the pages chosen, so the EE can send it as it is over PATH3 or PATH2.

Meshes are next. A model goes into the project (`assets/models/stanford-bunny.obj`), where Godot imports it, and gets a `VuMeshExport` resource beside it (`stanford-bunny.tres`). The inspector shows the mesh, the most vertices a VU1 packet may hold, and under **Vertex Attributes** a check box for each attribute to export: position, which is always exported, and normal, tex coord 0, tex coord 1 and vertex color (Godot's UV, UV2 and vertex colour). The export writes one `.vum` file per resource: a header, then a DMA chain for VIF1 that unpacks the mesh into VU1 memory a packet at a time and runs the microprogram on each, so a frame draws the mesh with one `call` tag. The mesh is exported as triangle strips. Vertices that are the same in every ticked attribute are joined first, so the fewer attributes a mesh carries the longer its strips, and the vertices are laid out in the groups of four that the VU1 loops work on, with positions, normals and texture coordinates swizzled. The bunny, 69,451 triangles with normals, comes to 83,955 strip vertices in 657 packets of up to 128, 1.21 vertices a triangle. `framework/include/ps2/mesh.h` describes the file in full and reads its header.

The export runs two ways, with the same code:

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

### Tests

`make test` builds and runs the host tests in `tests/` with the host `g++` (C++20). They need the ps2sdk headers from the toolchain and nothing else, and check the register encoders against ps2sdk's own macros, the packet alignment rules, the `.gst` and `.vum` headers and the cube's projection. It then runs `tests/test_png2gs.py`, which checks the texture tool's packets, texel packing and CLUT order against the GS manual and reads every format back, `tests/test_godot_export.py`, which puts the same images through the Godot exporter and compares the files with the Python tool's, and `tests/test_godot_mesh.py`, which puts meshes through the Godot exporter, reads the files back with `tests/vum.py` and checks that the strips draw each of the mesh's triangles once, wound as the mesh has it, and that the exported bunny is the OBJ's (the two Godot tests are skipped with a message when no Godot is found). `make test-ee` builds `tests/ee_math.elf`, which compares the VU0 matrix code with the scalar version on an emulator or a console.

For s04 the host tests also check the constants the bunny's microprogram reads, the DMA chain that a frame drawing a mesh becomes, and a C++ model of the microprogram, `tests/bunny_model.h`, against cases worked by hand. `make test-ee` builds a second ELF for it, `tests/ee_bunny.elf`, after building the samples: on an emulator or a console it draws the bunny as the sample does, reads VIF1's registers and VU1's memory back, and compares every vertex the microprogram wrote with that model. Its last line of output is `ee_bunny: N checks, M failures`.

### Running

The samples have been run on PCSX2 2.8.2, the Linux AppImage, with a BIOS dumped from your own console placed in `~/.config/PCSX2/bios`. Load an ELF from System > Run ELF, or without the UI:

```bash
pcsx2 -batch -elf /path/to/build/endgame/samples/s01_cube_vu1.elf -logfile run.log
```

The samples print their set-up and a frame count every 300 frames, which PCSX2 only passes on with `EnableEEConsole = true` in `~/.config/PCSX2/inis/PCSX2.ini`. They run in PAL at 640x512; NTSC is a one-word change in `main()`.

Running on a console (ps2link and `ps2client` come with the toolchain) has not been done yet.

### Microcode cost reports

openvcl reports the scheduled cost of any vsm, which is how the cycle counts in `tickets/t001_spinning_cube.md` were measured:

```bash
openvcl --cost --cost-loop groupLoop=9 ../build/endgame/samples/s01_cube_vu1_prog.vsm
openvcl --cost --cost-loop group_loop=8 samples/src/s01_cube_vu1_hand.vsm
openvcl --cost --cost-loop groupLoop=9 ../build/endgame/samples/s03_textured_cube_vu1_prog.vsm
openvcl --cost --cost-loop groupLoop=32 ../build/endgame/samples/s04_bunny_vu1_prog.vsm
```

The report counts a block from its label to the next label, so a loop with no label after it is charged on every pass for the words that follow it: 3 cycles a pass too many for the two cube programs written in VCL, whose tickets give the figures with that taken off, and nothing for the other two.

### Formatting

`.clang-format` needs clang-format 20 or newer.
