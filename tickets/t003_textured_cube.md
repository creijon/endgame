[t003] Textured Cube

### Goal

A spinning textured cube.

Demonstrates: Pre-processing a PNG file into memory-ready format.  Uploading textures to GS over PATH2 and PATH3.

### Status

In progress: both builds run on PCSX2 with the texture exported by the Godot plugin (2026-12-13); the hardware run is still to do.

### Related

- [t001] Spinning Cube: the cube and the VU1 loop this adds a texture to.
- [t004] Bunny: the other sample that pre-processes an asset into memory-ready format.

### Claude

**Done (2026-12-13), uncommitted until reviewed: the Godot plugin and the sample**

- **Godot project** `tools/godot/` (Godot 4.6.2 .NET, `endgame_tools.csproj` on `Godot.NET.Sdk/4.6.2`, net8.0). Source assets now live in it: `uvmapping.png` moved from `samples/assets/textures/` to `tools/godot/assets/textures/`, because Godot only sees files inside its project.
- **Plugin** `tools/godot/addons/endgame/`:
  - `Gs/GsTextureEncoder.cs`, `Gs/GsTextureFormat.cs`, `Gs/Quantizer.cs`: the `.gst` encoder in plain C# with no Godot types, a port of `tools/png2gs.py` (same header, packet, texel packing, CSM1 CLUT order, page footprints and placement errors). Colour reduction is its own: exact when the image fits the CLUT, otherwise median cut over RGBA or `popular`, with optional Floyd-Steinberg dither.
  - `GsTextureExport.cs`: a `[GlobalClass]` resource, one `.tres` per texture beside the PNG, holding the source path, format, page, CLUT page, colour count, quantizer and dither as inspector properties. `assets/textures/uvmapping.tres` is PSMT4 at page 480, `Popular`.
  - `AssetExporter.cs`: walks `res://assets` for those resources and writes `<name>.gst` for each. It loads the PNG file itself (`Image.LoadFromFile`) rather than Godot's imported texture, so the export does not depend on the editor's import cache and works in a fresh clone.
  - `EndgamePlugin.cs`: the editor plugin; **Project > Tools > Export PS2 assets** runs the export into the `endgame/export/output_directory` project setting.
  - `ExportCli.cs`: the headless entry, a `SceneTree` subclass run with `godot --headless --path tools/godot --script res://addons/endgame/ExportCli.cs -- export --out DIR`, or `-- encode in.png -o out.gst --psm ... --page ...` with png2gs.py's flags. About 0.4 s a run once `dotnet build` has made the assembly.
- **Against png2gs.py**: for `uvmapping.png` the two write identical files as PSMCT32, PSMCT24 and PSMCT16, and identical files for indexed images whose colours fit the CLUT. Reduced images differ in the palette match only: the picture has 1799 colours, and Pillow's palette matching collapses near colours (its PSMT8 `popular` output uses 106 of 256 entries), so the C# result is closer to the source (mean error per channel 1.45 against 2.09 at 256 colours, 4.98 against 5.00 at 16).
- **Tests**: `tests/test_godot_export.py` (7 tests, run by `make test`, skipped with a message when no Godot is found) drives the same command line: byte equality with png2gs.py for the direct formats and exact palettes, same header and transfers and a picture at least as close to the source for reduced ones, the error exits, and the project export read back (texture at page 480, CLUT at 496). `tests/test_encoders.cpp` gained 34 checks: the new register encoders against ps2sdk's macros and the `.gst` header read through `texture.h`.
- **Framework**:
  - `hw.h`: encoders for TEX0, TEX1, CLAMP, TEXA, BITBLTBUF, TRXPOS, TRXREG, TRXDIR, and `gif::packedSt`.
  - `texture.h`/`texture.cpp`: `GsTextureHeader` (the 32 bytes, with layout asserts) and `GsTexture`, which wraps a `.gst` in memory and uploads it.
  - `Foundry::sendGS(data, qwords, path)`: sends GS data from anywhere in main memory over PATH3 (Normal mode on the GIF channel) or PATH2 (a chain of `ref` tags on VIF1 whose upper words are `[NOP][DIRECT n]`), cut at GIFtag boundaries into pieces of at most 65535 qwords, after a `FlushCache`. `Path` moved from `renderer.h` to `foundry.h` for it.
- **Sample** `samples/src/s03_textured_cube.cpp`, built twice: `s03_textured_cube.elf` (EE transforms, PATH3, texture uploaded over PATH3) and `s03_textured_cube_vu1.elf` (VU1 transforms, PATH1, texture uploaded over PATH2). The `.gst` is embedded by `samples/src/s03_assets.S` with `.incbin` behind a 128-byte aligned label. After the upload the renderer sets TEX1 (bilinear, fixed LOD), CLAMP (clamp both ways) and the file's TEX0 once; the per-frame packets do not touch them. The cube is s01's positions with (s, t) per vertex computed at compile time so each face shows the whole picture upright. Vertices are ST, RGBAQ, XYZ2 with S = s/w, T = t/w, Q = 1/w (GS p.60); the vertex colour is white (0x80) so MODULATE shows the texture unchanged.
- **VU1 program** `samples/src/s03_textured_cube_vu1.vcl` (76 instructions): the s01 loop with one (s, t, 1, 0) qword per vertex in place of the colours, multiplied by Q beside the position. The RGBAQ qwords are put into the output packet once at upload, so the loop stores only ST and XYZ2. VU Mem: groups at 16..78 (7 qwords each), GIFtag at 79, output at 80..187. `openvcl --cost --cost-loop groupLoop=9` puts the loop at 63 cycles per group of four with no stalls, against 61 for s01's (corrected 2026-12-13: first written as 66 against 64; the report had charged the three words after the loop to every pass, see the correction in [t001]).
- **Build**: `make` is now framework, `assets` (dotnet build of the plugin, then the headless export into `../build/endgame/assets/`), samples. `tools/godot/godot.mk` finds the Godot binary (`GODOT=` overrides). The Python tool is no longer part of the build; `UVMAPPING_FLAGS` is gone, the settings are in the `.tres`.
- **Results on PCSX2 2.8.2**: both ELFs ran 600 frames, 599 presented, no slot or FINISH waits, no assertion, at 50 fps in PAL 640x512, and show the same picture: the numbered colour grid on every face, upright and unmirrored on the sides, perspective correct. Screenshots `docs/images/t003_pcsx2_path3.png` and `docs/images/t003_pcsx2_path1.png`.
- **Mistake found and fixed on the way**: `tools/png2gs.py` wrote BITBLTBUF's destination base pointer into bits 13:0, the source field, so every upload would have gone to page 0, over the frame buffer. DBP is bits 45:32 (GS p.133, and ps2sdk's `GS_SET_BITBLTBUF` agrees). Its test had the same wrong literal. Both are corrected, and the framework's `gs::bitbltbuf` is now checked against ps2sdk.
- `endgame/core/include/eg/core/debug.h`: the `EG_ASSERT` macro's continuation column was re-aligned; the rename to `endgame` had left it two columns out for clang-format.

**Done (2026-12-13), earlier: the reference texture tool**

- **Texture tool** `tools/png2gs.py` (Python 3 with Pillow). `encode` turns a PNG into a `.gst` file: a 32-byte header (magic, size, storage mode, TBP/TBW/CBP, packet length, a ready-made TEX0 with TCC=1, TFX=modulate, CLD=1) followed by one GS packet that uploads the texture, then its CLUT if it has one, and ends with TEXFLUSH. The EE sends the packet as it stands over PATH3 or wrapped in DIRECT over PATH2; nothing is relocated at run time, the destination pages are chosen when the file is made (`--page`, `--clut-page`). Formats: PSMCT32, PSMCT24, PSMCT16 (A bit from PNG alpha >= 128), PSMT8 and PSMT4 with a PSMCT32 CLUT in CSM1 order (the 8x2-cell arrangement for 256 entries, plain 8x2 for 16; GS p.30, p.56). Texel rows are packed as GS p.79 (PSMT4 with the lower x in the low nibble) and go to the GS unswizzled, since the host-to-local transfer arranges local memory itself. Alpha 0..255 becomes 0..0x80. TBW rounds up to 128 texels for the 8- and 4-bit formats (GS p.27), the transfer width rules of GS p.76 are enforced, IMAGE GIFtags split at 32767 qwords, and the texture plus CLUT must fit in the 512 pages. Colour reduction (`--colours`, `--quantize`, `--dither`): exact when the image already has no more colours than the CLUT holds, otherwise median cut (default for opaque images), max coverage, fast octree (default when alpha varies) or `popular`, which keeps the most frequent colours exactly and maps the rest to the nearest. `decode` rebuilds a PNG from a `.gst` and `dump` walks the packet; both were used to check every format on the host.
- **Tests** `tests/test_png2gs.py`, 28 checks run by `make test`: header fields and TEX0 bits, the packet's GIFtags and A+D registers against the manual's layouts, the texel packing of every format, the CSM1 CLUT order stated independently of the encoder, round trips (exact for PSMCT32/24 and for indexed images with few colours, top five bits for PSMCT16), the quantizers, the page footprints of `uvmapping.png` in every format, and the placement and width errors.
- The tool is now the reference for the format and the way to `dump` or `decode` a file; the build uses the Godot export.

**Decisions**

- **Structure of the plugin** is mine: no plan for it had been written when the work was asked for. The encoder is kept free of Godot types so it can be tested through the command line against the Python reference, and export settings are resources so they are edited in the inspector and versioned with the asset.
- **Source assets move into the Godot project** (`tools/godot/assets/`). The alternative, leaving them under `samples/assets/` and reaching them by absolute path, works for the command line but not for the editor.
- **PSMT4 for `uvmapping.png`**, as before: the presenter's buffers end at page 480 and leave 32 pages; the 512x512 texture needs 16 as PSMT4 plus one for the CLUT, 32 plus one as PSMT8. PSMT8 would need a 16-bit Z buffer (PSMZ16S), 16-bit frame buffers or a 256x256 texture. With 16 colours the grid, digits and flat colours survive and the anti-aliased edges get rougher.
- **White vertex colours** rather than s01's faded face colours, so the texture is seen as it is; the colours are therefore constant and baked into the VU1 output packet.
- **Texture registers set once** at start-up, after the upload, following GS p.63 (TEXFLUSH, TEX1, TEX0). Nothing in the frame chain writes them. A scene with several textures will need TEX0 per batch.

**Left for later**

- The hardware run.
- A hand-scheduled VU1 version, as s01 has; only the VCL program was written.
- Editor conveniences: a preview of the reduced picture, per-resource export, a check of page overlaps between textures. Page allocation is by hand in each `.tres`.
- Mipmaps, TEXA for the 16- and 24-bit formats, and the PSMT8H/PSMT4HH/PSMT4HL modes are not handled by either exporter.
- `Foundry::sendGS` asserts that no single GS packet exceeds 65535 qwords; the files written here never do (IMAGE tags are cut at 32767).
- Mesh export for [t004]. By the layout above the source mesh would live in `tools/godot/assets/meshes/`; `samples/assets/meshes/` is an empty folder at the time of writing.
