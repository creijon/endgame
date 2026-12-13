# endgame

Playstation 2 Development Environment, based on Spock

## Initial Development

My initial idea was to point Claude at the official PS2 technical manuals that I remember from my time writing PS2 games.  There is a copy of them in /docs/manuals.

I instructed it to do a deep analysis of this and map the hardware to the timespan-centric design that I developed for Spock here: https://github.com/creijon/spock

It did a good job and the code architecutre is an ideal match for the PS2.  I had a suspicion it might be, since while I was designing Spock I kept on being reminded of the PS2 with its multiple DMA paths and VU processors in an efficient and easily understandable way.

The plan is to develop the engine as I did with Spock, by making more and more complicated samples.



## Samples

| Sample            | Description                                                  | Demonstrates                                                 | Status |
| ----------------- | ------------------------------------------------------------ | ------------------------------------------------------------ | ------ |
| s01_cube          | A spinning gouraud-shaded cube.                              | Use of framework, PATH3 (EE) and PATH1 (VU1) rendering, basic VU0 math, efficent arrangement of vertex data, VU1 coding in VCL and directly in vsm. | Done   |
| s02_clipping      | A large checkerboard plane made up of separate quads.  Camera moves over it. | Clipping of geometry on the VU1, controller input.           |        |
| s03_textured_cube | A spinning textured cube.                                    | Pre-processing a PNG file into memory-ready format.  Uploading textures to GS over PATH2 and PATH3. |        |
| s04_bunny         | The Stanford bunny, lit with a single directional light, viewed with an orbit camera. | Pre-processing an OBJ file into memory-ready format.  Rendering multiple packets.  Basic phong lighting on VU1. |        |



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

The texture tool and its tests also need Python 3 with Pillow (`sudo apt -y install python3-pil`).

Doesn't use:

- `gsKit`
- `ps2sdk` graphics libraries: uses the hardware registers directly.

The Makefiles put the toolchain on `PATH` themselves, so no exports are needed in your login script. If it lives somewhere other than `/usr/local/ps2dev`, say so: `make PS2DEV=/path/to/ps2dev`.

### Framework and samples

```bash
make
```

builds the framework library `libps2fw.a` and then the samples. The build is out of tree, in `../build/endgame/{framework,samples,tests}` next to the checkout; `make BUILD_ROOT=/some/dir` puts it elsewhere. The sample ELFs land in `../build/endgame/samples/`:

| ELF                  | Built from                                                   |
| -------------------- | ------------------------------------------------------------ |
| s01_cube.elf         | `samples/src/s01_cube.cpp` with the EE transforming, PATH3   |
| s01_cube_vu1.elf     | the same file with VU1 transforming, running `samples/src/s01_cube_vu1.vcl` (openvcl schedules it into a vsm in the build directory, dvp-as assembles that) |
| s01_cube_vu1_hand.elf | the same again, running the hand-scheduled `samples/src/s01_cube_vu1_hand.vsm` |

`make CUBE_MAX_FRAMES=600` builds samples that stop after 600 frames, for emulator runs that end by themselves. `make clean` removes the build directory.

### Assets

Textures are pre-processed by `tools/png2gs.py` into `.gst` files in `../build/endgame/samples/assets/`: a small header and a GS packet that uploads the texture, and its CLUT if it has one, to the pages chosen when the file is made, so the EE can send it as it is over PATH3 or PATH2. It writes PSMCT32, PSMCT24, PSMCT16, PSMT8 and PSMT4, reducing colours for the last two, and can read a file back:

```bash
tools/png2gs.py encode samples/assets/textures/uvmapping.png -o uvmapping.gst --psm t4 --quantize popular --page 480
tools/png2gs.py dump uvmapping.gst
tools/png2gs.py decode uvmapping.gst -o check.png
```

The flags each texture is built with are variables in `samples/Makefile` (`UVMAPPING_FLAGS`); the docstring at the top of the tool describes the file format.

### Tests

`make test` builds and runs the host tests in `tests/` with the host `g++` (C++20). They need the ps2sdk headers from the toolchain and nothing else, and check the register encoders against ps2sdk's own macros, the packet alignment rules and the cube's projection. It then runs `tests/test_png2gs.py`, which checks the texture tool's packets, texel packing and CLUT order against the GS manual and reads every format back. `make test-ee` builds `tests/ee_math.elf`, which compares the VU0 matrix code with the scalar version on an emulator or a console.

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
```

### Formatting

`.clang-format` needs clang-format 20 or newer.
