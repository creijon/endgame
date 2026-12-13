[t003] Textured Cube

### Goal

A spinning textured cube.

Demonstrates: Pre-processing a PNG file into memory-ready format.  Uploading textures to GS over PATH2 and PATH3.

### Status

In progress: the texture tool is done and tested on the host (2026-12-13); the sample itself is not started.

### Related

- [t001] Spinning Cube: the cube and the VU1 loop this adds a texture to.
- [t004] Bunny: the other sample that pre-processes an asset into memory-ready format.

### Claude

**Done (2026-12-13), uncommitted until reviewed**

- **Texture tool** `tools/png2gs.py` (Python 3 with Pillow). `encode` turns a PNG into a `.gst` file: a 32-byte header (magic, size, storage mode, TBP/TBW/CBP, packet length, a ready-made TEX0 with TCC=1, TFX=modulate, CLD=1) followed by one GS packet that uploads the texture, then its CLUT if it has one, and ends with TEXFLUSH. The EE sends the packet as it stands over PATH3 or wrapped in DIRECT over PATH2; nothing is relocated at run time, the destination pages are chosen when the file is made (`--page`, `--clut-page`). Formats: PSMCT32, PSMCT24, PSMCT16 (A bit from PNG alpha >= 128), PSMT8 and PSMT4 with a PSMCT32 CLUT in CSM1 order (the 8x2-cell arrangement for 256 entries, plain 8x2 for 16; GS p.30, p.56). Texel rows are packed as GS p.79 (PSMT4 with the lower x in the low nibble) and go to the GS unswizzled, since the host-to-local transfer arranges local memory itself. Alpha 0..255 becomes 0..0x80. TBW rounds up to 128 texels for the 8- and 4-bit formats (GS p.27), the transfer width rules of GS p.76 are enforced, IMAGE GIFtags split at 32767 qwords, and the texture plus CLUT must fit in the 512 pages. Colour reduction (`--colours`, `--quantize`, `--dither`): exact when the image already has no more colours than the CLUT holds, otherwise median cut (default for opaque images), max coverage, fast octree (default when alpha varies) or `popular`, which keeps the most frequent colours exactly and maps the rest to the nearest; for flat art like `uvmapping.png` at 16 colours median cut merges the greys and `popular` keeps them. `decode` rebuilds a PNG from a `.gst` and `dump` walks the packet; both were used to check every format on the host.
- **Tests** `tests/test_png2gs.py`, 28 checks run by `make test`: header fields and TEX0 bits, the packet's GIFtags and A+D registers against the manual's layouts, the texel packing of every format, the CSM1 CLUT order stated independently of the encoder, round trips (exact for PSMCT32/24 and for indexed images with few colours, top five bits for PSMCT16), the quantizers, the page footprints of `uvmapping.png` in every format, and the placement and width errors.
- **Build**: `make` now also writes `../build/endgame/samples/assets/uvmapping.gst`, with `UVMAPPING_FLAGS` in `samples/Makefile` (default `--psm t4 --quantize popular --page 480`).

**Decisions and open points**

- **Local memory budget.** The presenter's two 640x512 PSMCT32 frame buffers and the PSMZ32 Z buffer take pages 0..479, leaving 32 pages (256 KB). `uvmapping.png` at 512x512 needs 128 pages as PSMCT32, 64 as PSMCT16, 32 as PSMT8 plus one more for its 1 KB CLUT, or 16 as PSMT4 plus a page for its CLUT. Only PSMT4 fits as things stand, which is why the build defaults to it (16 colours; the flat colours, digits and grid survive, the anti-aliased edges get rougher). PSMT8 is visually identical to the source but is one page short: the options are a 16-bit Z buffer (PSMZ16S, 80 pages instead of 160, leaving 112), 16-bit frame buffers, or a 256x256 texture. To be decided when the sample is written; the tool then just runs with other flags.
- The `.gst` header carries TEX0 for convenience; the sample still sets TEX1 (filtering), CLAMP and the PRIM texture bits itself.

**Left for the sample**

- Loading the `.gst` (embed it in the ELF with `.incbin` behind aligned symbols, like the VU1 programs, or read it from the host file system), the PATH3 and PATH2 upload paths, TEX0/TEX1/CLAMP set-up, texture coordinates on the cube's vertices (UV or STQ) through the VU1 loop, and a PCSX2 run.
