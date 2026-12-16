# PS2 lightmaps: practical costs, alternatives used by games, and homebrew/open-source implementations

Conventions used in these notes:

- "States" = the source says it. "[own calculation]" = arithmetic done for these notes from cited inputs. "[search summary, not read]" = text seen only in a search-result summary because the page refused automated fetching (Beyond3D needs a login, psdevwiki and Scribd returned 403 or truncated pages); treat those as leads, not facts.
- GS User's Manual / Supplement / VU User's Manual = Sony manuals v6.0 as publicly mirrored at [ninjadynamics/PS2Docs](https://github.com/ninjadynamics/PS2Docs) (files `GS_Users_Manual.pdf`, `GS_Users_Manual_Supplement.pdf`, `VU_Users_Manual.pdf`). Section numbers (§) were checked against the manual text for these notes; bare page numbers (pp.47-49, p.98, pp.162-169 of the GS manual; p.52, p.196 of the VU manual) were taken from the repository's existing notes in `docs/notes/` and not re-checked.
- GitHub source links are pinned to the commit read on 2026-12-16.
- The two most detailed homebrew sources (glampert's Quake and Quake II ports) are one author's projects; their numbers are measurements of those ports, not general PS2 facts.

## Key Question 1: Video memory: what is left for textures, and how base textures plus lightmaps were fitted

### Takeaway

At full-height 640x448 with two 32-bit frame buffers and a 32-bit/24-bit Z buffer only about 0.72 MiB of the 4 MB is left for all textures; 16-bit buffers or half-height field buffers raise that to about 2.4 MiB, and Sony's own 2003 survey says 95% of games used full-height buffers and streamed an average of 1.5 MB of texture data to the GS every frame. Lightmaps that are documented (RenderWare, Half-Life PS2, the Quake homebrew ports) are low-resolution, palettised or alpha-only, packed into atlases, and kept resident; nothing found gives per-title lightmap budgets for commercial games.

### Cited Findings

Hardware and survey numbers:

- The GS "contains 4 MB of DRAM as local memory"; frame buffer, Z buffer, textures and CLUTs share "the same memory space"; frame+Z and texture ports "each have a page buffer of 8KB" — GS User's Manual §1.1.2, [mirror](https://github.com/ninjadynamics/PS2Docs)
- Texture modes: "16/24/32 bits (without CLUT), 4/8 bits (with CLUT)"; Z formats "16 bits, 24 bits and 32 bits" — GS User's Manual §1.1.1, [mirror](https://github.com/ninjadynamics/PS2Docs)
- TEX0 texture formats: PSMCT32, PSMCT24, PSMCT16, PSMCT16S, PSMT8, PSMT4, PSMT8H, PSMT4HL, PSMT4HH, PSMZ32/24/16/16S; texture width and height are `min(2^value, 1024)` — [ps2tek, GS Textures](https://israpps.github.io/ps2tek/PS2/GS/Textures.html)
- Host→Local, Local→Local and Local→Host transfers: "Maximum transmission speed: 1.2 GB/sec" (GS side) — GS User's Manual §1.1.2, [mirror](https://github.com/ninjadynamics/PS2Docs)
- Sony (SCEE Technology Group, 2003, "two years of scanning games" with the Performance Analyser): "95% were using full height buffers" — [Reaching for the Limits of PS2 Performance, slide 13](https://retrocdn.net/images/8/81/HowFarHaveWeGot.pdf)
- Same survey: "1.5MB of data sent to the GIF for textures – From 0.5MB to 5.5MB" per frame; "2.3MB of data sent to VIF1 for geometry – From 0.8MB to 5.3MB" — [slide 15](https://retrocdn.net/images/8/81/HowFarHaveWeGot.pdf)
- Same deck, texture syncing: "Three popular techniques – PATH2 – Interrupts – MSKPATH3. All three have the same problem – Texture is needed too soon and is not finished uploading"; advice "Send textures earlier", "End of the frame is a good time for first texture" — [slide 19](https://retrocdn.net/images/8/81/HowFarHaveWeGot.pdf)
- Same deck, data packing: "Use palletised textures when possible – More friendly to the DMA and VRAM", "Swizzle for optimal performance"; "Pack textures together to limit syncing problems – Double buffer texture area in VRAM – Less interrupts – Big textures are ok, as long as the texel to pixel ratio is ~1:1" — [slides 23-24](https://retrocdn.net/images/8/81/HowFarHaveWeGot.pdf)
- Same deck: VU1 "Often stalls on textures" — [slide 20](https://retrocdn.net/images/8/81/HowFarHaveWeGot.pdf)

Commercial-engine lightmap storage:

- RenderWare's PS2 lightmap pipeline stores luminance in the base texture's alpha: the callback "compute[s] the luminance and stores it in the alpha component of the texel", run "for each span of a full color image, or for the CLUT in a palettised image" — [RenderWare RtLtMap PS2 docs](https://opendbo.github.io/OpenDBO-3rdParty/rwdocs/topics/group__rtltmapps2.html)
- RenderWare consequences for memory: "base textures may not contain alpha - the pre-processing stage overwrites the alpha channel"; "A full 8 bits of alpha are required ... so 16-bit textures will be converted to a 32-bit texel format. Palettised textures are fully supported" — [same](https://opendbo.github.io/OpenDBO-3rdParty/rwdocs/topics/group__rtltmapps2.html)
- RenderWare: "lightmaps must be inverted to 'darkmaps'" (function `RtLtMapSkyLightMapMakeDarkMap`) — [same](https://opendbo.github.io/OpenDBO-3rdParty/rwdocs/topics/group__rtltmapps2.html)
- Half-Life PS2 (Gearbox) keeps lightmaps: its `.bs2` maps "share most of the lump types with PC maps", storing runtime structures with "the needed preprocessing already performed" (e.g. lightmap extents) — [BS2PC README](https://github.com/Triang3l/BS2PC/blob/87c14adb178ffc2025a35f951443ffc53ff78619/README.md)
- Argonaut's SWAT: Global Strike Team engine avoided lightmaps for memory reasons: "We didn't think we could store all the lightmaps for a single level in memory, as our levels were outdoor and rather sprawling" (said of the engine design, which was Xbox-led; the PS2 version "was a bit of an afterthought") — [Matt Godbolt, SWAT's lighting system](https://www.xania.org/201003/swat-lighting-system)
- Jak and Daxter stores level lighting as palette colours, not textures: each tfrag tree has "a time of day color palette" that "stores groups of 8 colors"; "There are usually 1024 or 2048 groups" — [OpenGOAL, porting tfrag](https://opengoal.dev/docs/porting-info/drawable_and_tfrag/porting_tfrag)
- Jak texture streaming: the PC port's texture pool "will need work for time-of-day textures and textures that are swapped in and out of VRAM"; mip levels to upload are chosen from the closest use — [OpenGOAL graphics](https://opengoal.dev/docs/porting-info/graphics), [porting tfrag](https://opengoal.dev/docs/porting-info/drawable_and_tfrag/porting_tfrag)

Homebrew budgets (Quake II and Quake ports, measured by their author):

- Quake II port: 640x448 NTSC / 640x512 PAL, double-buffered; "16-bit buffers cost 560 KB each instead of 1120 KB, which is where most of the texture heap's headroom comes from, and halve the GS's colour write and blend-read bandwidth" — [quake2-for-ps2 README](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/README.md)
- Same port: "A 640x512 16-bit framebuffer pair plus Z costs 30 more VRAM pages than 640x448: the texture heap drops from 2408 to 2168 KB" — [gs-renderer notes](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/.claude/rules/gs-renderer.md)
- Conflict inside that repo: the README and `lightmap.h` say the heap is "~1.27 MB in the 16-bit configuration"; the renderer notes say 2408 KB. 1.27 MiB matches two 32-bit frames plus a 16-bit Z, 2408 KB matches three 16-bit buffers minus one 8 KB CLUT page (see calculation below) — [README](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/README.md), [lightmap.h](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/src/ps2/renderer/lightmap.h)
- Quake II lightmaps: 256x256 atlases, 16 world units per luxel (fixed by the BSP format); "Measured over all 39 retail maps: they need 2 (fact3) to 6 (bunk1, power2, space, ...), packing 58-91% full"; "Six atlases is ~384 KB of GS VRAM ... they are pinned for the level, so every one of them is heap the textures cannot have" — [lightmap.h](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/src/ps2/renderer/lightmap.h)
- Quake II lightmap format: `Light8` = "1 byte/texel: PSMT8 indices ... through the light-ramp CLUT"; the chroma is kept only in EE RAM, "packed 5:6:5 ... 128 KB an atlas instead of 256" — [texture.h](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/src/ps2/renderer/texture.h), [lightmap.h](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/src/ps2/renderer/lightmap.h)
- Quake II: every lit face in the 39 retail maps "measures 17x17 luxels or under" — [lightmap.cpp](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/src/ps2/renderer/lightmap.cpp)
- Quake (1) port: 256x256 atlases, "Each is 64 KB of EE RAM, and of GS VRAM while it is resident ... the texture heap is about 1.3 MB"; per map the atlases total "128 to 256 KB" — [quake-ps2 lightmap.h](https://github.com/glampert/quake-ps2/blob/4c44cd3485a509577e89648eaf032f00846aa4f3/src/ps2/renderer/lightmap.h), [memory-budget notes](https://github.com/glampert/quake-ps2/blob/4c44cd3485a509577e89648eaf032f00846aa4f3/.claude/rules/memory-budget.md)
- Dynamic lightmap updates: Quake port "A rebuilt surface re-uploads its whole atlas, where QuakeSpasm uploads the rows that changed"; Quake II port rebuilds a dynamically lit surface "in place, over its own block" because a scratch atlas or dynamic twin atlases "cost VRAM this renderer does not have" — [quake-ps2 lightmap.cpp](https://github.com/glampert/quake-ps2/blob/4c44cd3485a509577e89648eaf032f00846aa4f3/src/ps2/renderer/lightmap.cpp), [quake2 lightmap.cpp](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/src/ps2/renderer/lightmap.cpp)
- Texture cache approach (Quake II port): "Textures stream in on first bind; while resident, binding one is just a TEX0/TEX1 register write — no DMA, no pipeline flush. When the heap fills, the least-recently-bound textures are evicted, never ones bound in the current frame"; world textures stay PSMT8, "a quarter the size of RGBA" — [README](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/README.md)
- Atlas packing saves pages: packing 89 small HUD pics into 256x256 atlases replaced 712 KB of VRAM; allocating by 256-byte block instead of whole pages "cut city3's walls from 2024 KB to 1391 KB" — [README](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/README.md), [gs-renderer notes](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/.claude/rules/gs-renderer.md)
- gsKit ships a VRAM texture manager (`gsKit_TexManager_bind`, `_invalidate`, `_free`, `_nextFrame`) that uploads on bind — [gsKit gsTexManager.h](https://github.com/ps2dev/gsKit/blob/19e43bcfb40a1ab76feab170385334122e0fe648/ee/gs/include/gsTexManager.h)

### Inferences

VRAM left for textures [own calculation]. Inputs: 4 MB = 4,194,304 B = 512 pages of 8,192 B; a page is 64x32 pixels in 32/24-bit formats and 64x64 in 16-bit formats (GS User's Manual, local memory layout chapter, pp.162-169, [mirror](https://github.com/ninjadynamics/PS2Docs); the same page sizes are listed in the [quake2 gs-renderer notes](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/.claude/rules/gs-renderer.md)); buffers start on page boundaries; two frame buffers plus one Z buffer.

| Configuration | Pages used | Bytes used | Left for textures and CLUTs |
|---|---:|---:|---:|
| 640x448, 2 x 32-bit frame + 32/24-bit Z | 3 x 140 = 420 | 3,440,640 | 92 pages = 753,664 B = 0.72 MiB |
| 640x512 (PAL), 2 x 32-bit + 32/24-bit Z | 3 x 160 = 480 | 3,932,160 | 32 pages = 262,144 B = 0.25 MiB |
| 640x448, 2 x 32-bit + 16-bit Z | 280 + 70 = 350 | 2,867,200 | 162 pages = 1,327,104 B = 1.27 MiB |
| 640x448, 2 x 16-bit + 16-bit Z | 3 x 70 = 210 | 1,720,320 | 302 pages = 2,473,984 B = 2.36 MiB |
| 640x512, 2 x 16-bit + 16-bit Z | 3 x 80 = 240 | 1,966,080 | 272 pages = 2,228,224 B = 2.12 MiB |
| 640x224 field buffers, 2 x 32-bit + 32-bit Z | 3 x 70 = 210 | 1,720,320 | 302 pages = 2.36 MiB |
| 640x256 field buffers (PAL), 2 x 32-bit + 32-bit Z | 3 x 80 = 240 | 1,966,080 | 272 pages = 2.12 MiB |
| 640x224 field buffers, 2 x 16-bit + 16-bit Z | 3 x 40 = 120 | 983,040 | 392 pages = 3.06 MiB |
| 512x448, 2 x 32-bit + 32-bit Z | 3 x 112 = 336 | 2,752,512 | 176 pages = 1.38 MiB |

- Check against a source: rows 4 and 5 give 2416 KB and 2176 KB; minus one 8 KB page of CLUTs that is the Quake II port's stated 2408 KB and 2168 KB, and the difference is its stated 30 pages.
- Whether a 32-bit frame buffer may legally pair with a 16-bit Z buffer is not established here; the Quake II README says "the GS requires colour and depth to share a page layout", which argues against row 3 as a real configuration even though its arithmetic matches that README's "~1.27 MB".

Lightmap sizes [own calculation]:

| Lightmap | Bytes | Pages | Count per 1 MiB |
|---|---:|---:|---:|
| 64x64 PSMT4 (16 grey levels through a CLUT) | 2,048 | 1/4 (a PSMT4 page is 128x128) | 512 |
| 64x64 PSMT8 | 4,096 | 1/2 (a PSMT8 page is 128x64) | 256 |
| 64x64 PSMCT16 | 8,192 | 1 | 128 |
| 64x64 PSMCT32 | 16,384 | 2 | 64 |
| 256x256 PSMT4 | 32,768 | 4 | 32 |
| 256x256 PSMT8 | 65,536 | 8 | 16 |
| 256x256 PSMCT32 | 262,144 | 32 | 4 |

- A 256-entry 32-bit CLUT is 1,024 B (16x16 PSMCT32); a 16-entry CLUT is 64 B. One grey ramp serves every lightmap.
- At Quake's 16 world units per luxel, one 256x256 atlas holds 65,536 luxels = up to 4096 x 4096 units of surface if fully packed; at the measured 58-91% packing, about 2,400-3,700 units square.
- Six PSMT8 atlases (384 KB) are 51% of the 0.72 MiB left in the full-height 32-bit configuration, 16% of the 2.36 MiB left in the 16-bit one. The same six atlases as 32-bit RGBA would be 1.5 MiB, more than the whole texture area of the first configuration.
- RenderWare's scheme moves part of the cost onto base textures: any base texture that was 16-bit direct colour doubles in size (to 32-bit) to carry luminance in alpha, while palettised base textures only change their CLUT.
- Re-uploading one 256x256 PSMT8 atlas (64 KB) for a dynamic light is 4.3% of the 1.5 MB average per-frame texture traffic Sony measured.
- With 0.72 MiB of texture space and 1.5 MB (average) to 5.5 MB (maximum) uploaded per frame, the typical commercial game re-uploaded its texture area more than once per frame; resident lightmaps reduce the space left for that streaming buffer.

### Gaps

- No source found giving lightmap resolution, texel density, format or VRAM share for a named commercial PS2 game. RenderWare's docs describe the mechanism but give no sizes.
- No public figure found for the EE-side cost of texture upload (bus time per MB over PATH2/PATH3). The GS-side 1.2 GB/s is a ceiling, not what a DMA transfer from main memory achieves.
- The SCEE "PS2 Optimisations" deck (George Bain, AGDC 2002) is on Scribd only; its slide text could not be read. A search summary attributes PATH3 throughput figures to it ("roughly 1,070 MB/s" for 32-bit, "about 380 MB/s" for 4-bit) — [search summary, not read], units and meaning unverified — [Scribd](https://www.scribd.com/document/204808076/PS2Optimisations)
- How many commercial games used 16-bit frame buffers or half-height field buffers to gain texture space: only the 95% full-height figure was found.

## Key Question 2: GS texture page and CLUT mechanics relevant to lightmaps

### Takeaway

Texels are read through an 8 KB page buffer that acts as a one-page cache, so low-bit-depth lightmaps packed into few pages are the cheapest textures the GS can sample; switching between resident textures is a register write, with TEXFLUSH needed only after new data is uploaded and a CLUT reload controlled by TEX0.CLD. Mipmap LOD is computed from Q (depth) with the L and K constants, not from the per-pixel footprint, and no source says whether commercial lightmaps were mipmapped.

### Cited Findings

- "Texel values are read through the SRAM buffer (called the texture page buffer) ... It is the same size as one page in local memory (64 x 32 pixels in PSMCT32) ... like a cache for main memory ... if not, the data should be reloaded from the texture buffer to the texture page buffer. As a result, drawing speed decreases." — GS User's Manual Supplement §1.4.1, [mirror](https://github.com/ninjadynamics/PS2Docs)
- "Generally, texture mapping can be performed at high speed with low reload count when using a format with small amount of data per texel, such as PSMT8 and PSMT4." — GS User's Manual Supplement §1.4.1, [mirror](https://github.com/ninjadynamics/PS2Docs)
- Minification without mipmaps reloads the page buffer "over and over again"; "using MIPMAP ... avoids causing a reload penalty. However, using Trilinear MIPMAP needs two textures to draw the pixels. Therefore, the two textures should exist on the same page" — GS User's Manual Supplement §1.4.2, [mirror](https://github.com/ninjadynamics/PS2Docs)
- Bilinear: "Texels in the adjacent column ... are also referred to ... unexpected reloading may decrease the drawing speed." — GS User's Manual Supplement §1.4.2, [mirror](https://github.com/ninjadynamics/PS2Docs)
- Texture base pointer is in units of 64 words (256 bytes); buffer width in units of 64 pixels; width/height up to 1024 — [ps2tek, GS Textures](https://israpps.github.io/ps2tek/PS2/GS/Textures.html)
- TEXFLUSH: "Writing any value to this register will invalidate the texture cache. Do this in the following situations: Using newly transferred texture data; Using newly transferred CLUT data or reloading the CLUT cache; Using framebuffer or zbuffer data as textures" — [ps2tek, GS Textures](https://israpps.github.io/ps2tek/PS2/GS/Textures.html)
- CLUT load control, TEX0 bits 61-63 (CLD): 0 = do not reload, 1 = reload, 2/3 = reload and copy CBP to CBP0/CBP1, 4/5 = reload only if CBP differs from CBP0/CBP1; bits 56-60 = CLUT entry offset/16 (CSA); TEX2 is a subset of TEX0 for changing format and CLUT without touching the base pointer — [ps2tek, GS Textures](https://israpps.github.io/ps2tek/PS2/GS/Textures.html)
- LOD: "LOD = (log2(1/Q) << L) + K" or "LOD = K" (TEX1.LCM); K is signed fixed point with 7 whole and 4 fractional bits, L is 2 bits; TEX1 bit 9 enables automatic calculation of mip level 1-3 addresses — GS User's Manual (TEX1 description), [mirror](https://github.com/ninjadynamics/PS2Docs); fields also in [ps2tek](https://israpps.github.io/ps2tek/PS2/GS/Textures.html)
- "Texture size must be 8 x 8 texels or more when using bilinear or trilinear sampling." — GS User's Manual (footnote in the register descriptions), [mirror](https://github.com/ninjadynamics/PS2Docs)
- Texture function MODULATE is `(Cv * Ct) >> 7` per channel, so 0x80 is identity and values above it brighten up to about 2x — [ps2tek, GS Textures](https://israpps.github.io/ps2tek/PS2/GS/Textures.html); same point from a shipped-game developer: "its idea of 'multiplying' two values together is actually (x * y) >> 7 ... allows you to brighten things by up to 2 times during lighting ... but actually throws one bit of accuracy each multiply" — [Matt Godbolt, Rendering in SWAT: PlayStation 2](https://www.xania.org/201003/swat-ps2-renderer)
- Homebrew practice, CLUT switching: all indexed textures bind with CLD=4 (compare against CBP0) so the CLUT is reloaded only when the address changes; "the compare is on the address only, so a bind of the CLUT whose contents changed would keep the old copy"; four CLUTs live in 4 KB of one page — [quake2 gs-renderer notes](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/.claude/rules/gs-renderer.md)
- Homebrew practice, mip LOD: "LOD is depth-only, so grazing floors under-filter"; with Q = 1/view depth, K = -log2(f), f = 320 at 640x448 and 90 degree fov; "Bilinear needs every level ≥ 8 texels per side: MXL = min(3, log2(min(w,h)) - 3)"; "TEX1.MTBA auto-layout only handles square sizes"; "TBW must be even for PSMT8/PSMT4 (128-px stride)" — [quake2 gs-renderer notes](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/.claude/rules/gs-renderer.md)
- Homebrew practice, lightmap filtering: lightmap atlases are "sampled linear whatever the setting, as ref_gl's lightmaps were" and are excluded from the wall mip-filter setting — [quake2 texture.h](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/src/ps2/renderer/texture.h)
- Alpha test pitfall for lightmaps stored as alpha: with the usual `NOTEQUAL 0` alpha test, "Any value where 0 is meaningful, such as a black lightmap luxel, must clamp to 1, or it draws nothing." — [quake2 gs-renderer notes](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/.claude/rules/gs-renderer.md)
- Large S/T values lose precision on a real GS but not in PCSX2: walls with a median of 13.5 texture repeats (max 160) "drew stretched and warped" on hardware until coordinates were rebased by whole repeats — [quake2 gs-renderer notes](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/.claude/rules/gs-renderer.md)

### Inferences

- A page holds 64x32 texels at 32-bit, 128x64 at 8-bit and 128x128 at 4-bit (GS User's Manual pp.162-169), so a 128x128 PSMT4 lightmap atlas is one page: any polygon sampling it never causes a second page-buffer load, whatever its UVs. The same atlas as PSMCT32 spans 8 pages. [own calculation]
- A lightmap magnified on screen (one luxel covering many pixels, as with 16-unit luxels) is the favourable case for the page buffer: the pass touches few texels per polygon. The base texture, usually minified, is the pass that needs mipmaps.
- Since LOD comes from Q with one K per texture, a lightmap atlas shared by surfaces at different texel densities cannot have a single correct K; together with magnification this is a reason to leave lightmaps unmipped with MMAG = LINEAR, as the Quake II port does. This is an inference; no commercial source confirms it.
- Per-pass texture switching (base texture → lightmap atlas → next base texture) costs TEX0 writes and, if the lightmap uses a different CLUT, a 1 KB CLUT buffer reload each way; putting both textures' state in the two drawing contexts (see Key Question 4) avoids rewriting TEX0 between passes but not the CLUT reload when the CLUTs differ.

### Gaps

- The cost in cycles of a texture page buffer reload, a CLUT buffer load and a TEXFLUSH is not stated in the manuals read; the manuals only say they slow drawing.
- No source states whether commercial PS2 games mipmapped lightmaps.
- ps2tek pages for alpha blending and special effects were not retrieved (URL guess failed); the blend equation is cited from the homebrew and PCSX2 sources in Key Questions 6 and 7 instead.

## Key Question 3: Fill rate and the cost of a second blended pass

### Takeaway

Sony's quoted rates (2.4 Gpixel/s untextured, 1.2 Gpixel/s textured) already assume Z testing and alpha blending are on, so a blended lightmap pass costs the same per pixel as an opaque textured pass; Sony's survey found retail games averaged 12 screens of pixels per frame and that pixel output was "usually not the main bottleneck". No source gives a measured frame-time cost for a lightmap pass in a commercial game; the available statements are qualitative ("reasonably cheap", "much more efficient than typical four-pass solutions").

### Cited Findings

- "The GS processes 16 pixels per cycle when not performing texture mapping and 8 pixels per cycle when performing texture mapping": 2.4 Gpixel/sec without and 1.2 Gpixel/sec with texture mapping, "(Each case has 32-bit pixels, Z-buffering ON and Alpha-Blending ON.)" — GS User's Manual §1.3, [mirror](https://github.com/ninjadynamics/PS2Docs)
- Feature list: "High-speed Z buffer processing without speed decrease"; "High-speed blending without speed decrease" — GS User's Manual §1.1.1, [mirror](https://github.com/ninjadynamics/PS2Docs)
- Triangle setup limit ranges from 75 M triangles/s (2 cycles, nothing enabled) to 16 M triangles/s (9 cycles) depending on texture, shading, fogging and anti-aliasing — GS User's Manual §1.3 table, [mirror](https://github.com/ninjadynamics/PS2Docs)
- Read-modify-write penalty: redrawing the same 2x8 pixel area within 7 cycles stalls; e.g. an 8x8 sprite drawn repeatedly at the same coordinates falls from 37.5 M sprites/s (2.4 Gpixel/s) to 21 M sprites/s; "it is more important not to extend over pages, since the penalty by a page break is larger" — GS User's Manual Supplement §1.3, [mirror](https://github.com/ninjadynamics/PS2Docs)
- Aggregator figures [search summary, not read; page returned 403]: 2.4 Gpix/s flat, 1.2 Gpix/s with Z, alpha and one texture, and 0.6 Gpix/s "with two textures" — [psdevwiki, Graphics Synthesizer](https://www.psdevwiki.com/ps2/Graphics_Synthesizer)
- Sony survey: "3.6M pixels output – From 0.9M to 12M – A full screen worth of pixel is about 0.3M pixels – That is 12 full screens worth of pixels on average – With a maximum of 40!" per frame — [Reaching for the Limits of PS2 Performance, slide 16](https://retrocdn.net/images/8/81/HowFarHaveWeGot.pdf)
- Sony survey: "52,000 polys per frame – Min 10,000 – Max 145,000"; "Framerate: 60% were running at 25/30 or less"; "Fastest so far seems to be 125k polys at 60fps" — [slides 13, 32](https://retrocdn.net/images/8/81/HowFarHaveWeGot.pdf)
- Sony: "Pixels Output – Usually not the main bottleneck – Expect for particles and fullscreen effects"; "Keep polygons GS friendly – 32 pixels wide, especially for fullscreen passes"; "Main slowdown is still CPU efficiency – Cache misses" — [slides 27, 32](https://retrocdn.net/images/8/81/HowFarHaveWeGot.pdf)
- Sony: "56% VU1 usage – Due to stalls on large polygons and textures" — [slide 14](https://retrocdn.net/images/8/81/HowFarHaveWeGot.pdf)
- RenderWare: its "proprietary two-pass algorithm used for lightmap rendering on PlayStation 2 (much more efficient than typical four-pass solutions for full-color lightmapping)" — [RenderWare RtLtMap PS2 docs](https://opendbo.github.io/OpenDBO-3rdParty/rwdocs/topics/group__rtltmapps2.html)
- SWAT (Argonaut): the PS2's "speed at rendering to the screen was unsurpassed at the time, but the blending it could do was very limited indeed"; it "could only sample a single texture, and either add or alpha blend with the screen" — [Rendering in SWAT: PlayStation 2](https://www.xania.org/201003/swat-ps2-renderer)
- SWAT: double submission of dynamic objects (texture pass + lighting pass through two contexts) "made the lighting reasonably cheap"; scenery "needed separate ... passes ... as the lighting geometry was unique for every light"; overall "We were already burning so much processing power doing our lighting" that dynamic shadows were dropped — [same](https://www.xania.org/201003/swat-ps2-renderer)
- SWAT: the full-screen multiply of the lit buffer onto the textured buffer took three passes (one per colour channel) of "thousands of quadrilaterals", prepared offline and replayed from VU1 — [same](https://www.xania.org/201003/swat-ps2-renderer)
- IO Interactive (Mikkelsen, 2004): per-pixel DOT3 lighting on the GS as "A cheap two-pass solution without per-pixel normalization and a per-pixel normalized alternative which requires four passes", running "in real-time on the PS2" at 512x448 with a 256x256 8-bit normal map; non-normal-mapped geometry is still drawn "in a single pass" with Gouraud shading — [DOT3 Normal Mapping on the PS2](https://mmikk.github.io/papers3d/ps2_normalmapping.pdf)
- Pass order, Quake II homebrew: all diffuse texture chains (one batch per texture), then all lightmap chains (one batch per atlas), then the sky; the lightmap pass has "Depth writes ... masked and the z-test is GREATER_EQUAL, so the pass re-covers exactly what pass one wrote without fighting it" — [view.cpp](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/src/ps2/renderer/view.cpp)
- Pass order, Quake homebrew: "textures, then the lightmaps, then the fullbright texels" (three passes over lit walls) — [quake-ps2 README](https://github.com/glampert/quake-ps2/blob/4c44cd3485a509577e89648eaf032f00846aa4f3/README.md)
- Measured on a console, Quake II homebrew (two-pass world, 640x448, debug build, first capture): "On hardware the GS/VU1 side takes ~12-13 ms per frame for ~4K triangles"; EE wait on GS/VU1 was 5.4 ms a frame — [performance notes](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/.claude/rules/performance.md)
- Same port, later: kicking the world pass (walls, lightmaps, sky) early so the GS draws it while the EE builds the rest took NTSC "from 56.7 to 59.9 fps"; after the VU1 microprogram rework the wait on GS and VU1 "fell from 3.68 ms to 1.40 ms a frame (0.87 to 0.33 µs a triangle)"; the author concludes "before oxide-vcl, VU1 was what the EE waited on" — [README](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/README.md), [performance notes](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/.claude/rules/performance.md)
- Same port: heavy views of 6,000+ triangles took "9.1 ms of EE work plus 9.0 ms of GsWait" before the early kick — [performance notes](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/.claude/rules/performance.md)
- Emulators do not show this cost: in PCSX2 "CLUT loads, fill rate, texture cache and overdraw are free. Only data moved (DMA/GIF qwords) and EE/VU1 instructions are charged." — [performance notes](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/.claude/rules/performance.md)
- Forum leads [search summaries, not read; Beyond3D requires login]: one poster says multipass "was very easy on PS2" because the GS switches textures in a few instructions; another that "four texturing passes on objects when emulating DOT3 isn't often practical for PS2 games" — [Beyond3D post](https://forum.beyond3d.com/goto/post?id=1956566), [Beyond3D thread](https://forum.beyond3d.com/threads/how-was-ps2-thought-to-work.6105/page-2)

### Inferences

- [own calculation] 1.2 Gpixel/s textured = 20 M pixels per 1/60 s frame = about 70 screens of 640x448 (286,720 pixels); Sony's measured average of 3.6 M pixels per frame is 18% of that ceiling and the measured maximum of 12 M is 60%.
- [own calculation] A lightmap pass over every lit world pixel adds the world's own overdraw again. If world geometry covers the screen with overdraw of 1.5-2.5, the pass adds 0.43-0.72 M pixels, i.e. 12-20% on top of the 3.6 M average. The overdraw range is an assumption, not a measurement.
- Because the quoted textured rate already includes Z test and blending, the second pass's cost is determined by its pixel count, page-buffer behaviour (small low-bit lightmaps are favourable) and the extra primitives sent, not by blending as such. 16-bit frame buffers halve blend-read and colour-write bandwidth per the Quake II README, which is not reflected in Sony's 32-bit figures.
- Sony's survey points away from fill rate as the limit: VU1 stalls on textures and large polygons, and EE cache misses, were the common bottlenecks. A second pass therefore costs most where it doubles geometry traffic (Key Question 4) or forces texture uploads mid-frame.
- Ordering all base passes first and all lightmap passes second (the GL-style order both homebrew ports use) groups state by texture/atlas and lets the lightmap pass run with Z writes off; SWAT's per-object double submit keeps the two passes of an object adjacent, at the price of alternating contexts for every primitive.

### Gaps

- No developer statement with a measured frame-time or percentage cost of a lightmap pass on PS2 was found. The homebrew numbers are whole-frame and were not split into base and lightmap passes.
- The psdevwiki "0.6 Gpix/s with two textures" figure could not be read at source and has no stated origin; it looks like the 1.2 figure halved.
- Sony's "Texture Issues" slide (21) is an image with no extractable text.
- Beyond3D threads with former PS2 developers could not be read; statements above from them are unverified.

## Key Question 4: Geometry cost of the second pass: transform twice or kick twice

### Takeaway

The hardware allows one transform to feed two passes: the GS keeps two complete drawing contexts (texture, blend, test and frame settings) selectable per primitive, and Argonaut's shipped engine transformed and clipped dynamic objects once and "just submit[ted] it to the rendering hardware twice, once per context". The Quake II homebrew port instead sends the lit surfaces through VU1 twice with the second UV set, and stresses that both passes must be clipped identically.

### Cited Findings

- "The PS2 had an unusual feature — it supported two separate hardware rendering contexts. A context held settings like texture modes, blending modes, render target and so on. At render time, a triangle could be submitted through either render context." — [Rendering in SWAT: PlayStation 2](https://www.xania.org/201003/swat-ps2-renderer)
- "Okre used this to perform lighting and texturing at the same time for dynamic objects: one context had the settings for the texture of an object, the other had the lighting settings. The lighting context was set to add to a different buffer" — [same](https://www.xania.org/201003/swat-ps2-renderer)
- "In the case of dynamic objects we could transform and clip all the triangles, and then just submit it to the rendering hardware twice, once per context. This made the lighting reasonably cheap." — [same](https://www.xania.org/201003/swat-ps2-renderer)
- Context registers exist in pairs (`TEX0_1/2`, `TEX1_1/2`, `TEX2_1/2` and so on) — [ps2tek, GS Textures](https://israpps.github.io/ps2tek/PS2/GS/Textures.html); the GS User's Manual lists 13 two-context registers (FRAME, ZBUF, TEX0, TEX1, TEX2, MIPTBP1, MIPTBP2, CLAMP, TEST, ALPHA, XYOFFSET, SCISSOR, FBA) selected by PRIM/PRMODE CTXT — GS User's Manual pp.47-49 and p.98, [mirror](https://github.com/ninjadynamics/PS2Docs)
- XGKICK timing: the instruction "ends when the GIF starts transferring"; if a previous PATH1 transfer is still running, the instruction after a second XGKICK stalls until that transfer ends; the VU must not overwrite a kicked buffer during transfer — VU User's Manual p.52 (XGKICK pipeline) and p.196 (XGKICK instruction), [mirror](https://github.com/ninjadynamics/PS2Docs)
- Homebrew detail on multi-tag packets: "One XGKICK with many GIF tags: only the last tag may set EOP. The GIF stops at the first EOP" — [quake2 gs-renderer notes](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/.claude/rules/gs-renderer.md)
- Quake II homebrew transforms twice: the lightmap pass is "same geometry, same transform, but sampling the atlas through the vertices' second UV set"; "Same vertices as the diffuse pass; the emit swaps in the second UV set and flattens the colour as it copies" — [view.cpp](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/src/ps2/renderer/view.cpp)
- Why both passes use one microprogram there: "clipping one pass on the EE and the other on the VU leaves the polygons disagreeing at the seam, and clipping only the diffuse one left the lightmap rejected whole and the surface fullbright" — [view.cpp](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/src/ps2/renderer/view.cpp)
- Same port's per-batch state: each batch's register block programs `TEST`, `ALPHA` and `ZBUF` alongside `TEX0`/`TEX1`; the block is 7 qwords and "can't grow" within its double buffer; chunks are up to 90 vertices — [README](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/README.md), [gs-renderer notes](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/.claude/rules/gs-renderer.md)
- Same port uses both GS drawing contexts for double buffering, not for multitexturing — [README](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/README.md)
- RenderWare has dedicated "lightmap vector code pipelines" (VU1 programs) for its two-pass method, tristrip only: "tristrips are much more efficient to render on PlayStation 2" — [RenderWare RtLtMap PS2 docs](https://opendbo.github.io/OpenDBO-3rdParty/rwdocs/topics/group__rtltmapps2.html)
- Retail games switch contexts heavily for blending: PCSX2's "Draw Buffering" option "Attempts to reduce draw calls in games which do heavy context switching for blending purposes" — [PCSX2 GraphicsSettingsWidget.cpp](https://github.com/PCSX2/pcsx2/blob/master/pcsx2-qt/Settings/GraphicsSettingsWidget.cpp)
- Geometry traffic is already the largest per-frame stream: 2.3 MB average to VIF1 against 1.5 MB of textures — [Reaching for the Limits of PS2 Performance, slide 15](https://retrocdn.net/images/8/81/HowFarHaveWeGot.pdf)

### Inferences

- A single VU1 program can write two GS packets from one transform: the XYZ (and fog) values are shared, and only ST/Q, RGBA and the PRIM context bit differ. The extra cost is the second set of output stores, a second GIF tag and the second packet's PATH1 transfer; the matrix multiply, clip test and perspective divide are not repeated. This matches SWAT's description but the VU1 code itself was not found, so the exact packet layout is inferred.
- Putting base state in context 1 and lightmap state in context 2 means neither TEX0 nor ALPHA is rewritten between the two packets of an object; only PRIM.CTXT differs.
- The second kick can stall VU1 if the GS is still drawing the first packet (XGKICK stall rule), so a double kick moves cost from VU1 arithmetic to VU1 waiting when the first pass is fill-heavy. Sony's "VU1 often stalls on big polygons" supports this as the likely limit.
- Transforming twice (the homebrew approach) doubles VIF1 traffic and VU1 time for lit world geometry. On a 2.3 MB-per-frame average geometry stream, doubling the world portion is a larger cost than the extra pixels.
- Whichever method is used, both passes must produce bit-identical XYZ (same program, same clipper), or the Z-equal/GEQUAL second pass leaves cracks or unlit pixels; the homebrew source reports exactly that failure.

### Gaps

- No source found that uses the term "double kick" for PS2 lightmapping or shows VU1 code emitting base and lightmap packets from one transform; the SWAT description covers additive lighting into a second buffer, not a lightmap multiply.
- RenderWare's docs do not say whether its lightmap pipeline transforms once or twice.
- No measured comparison of one-transform-two-kicks against two full passes was found.

## Key Question 5: Alternatives: vertex colours, hybrids, per-vertex dynamic lights, projected textures

### Takeaway

Documented PS2 engines mostly baked or computed light into vertex colours (Jak and Daxter's time-of-day palettes, Argonaut's precalculated light geometry, GTA's prelit and night vertex colours per modding sources), because it needs no VRAM and no second texture read; the stated quality cost is that the GS does not interpolate colours with perspective correction, so large polygons must be tessellated or kept evenly lit. Lightmaps were used where the engine or content demanded them (RenderWare's RtLtMap pipeline, Half-Life PS2), and a homebrew hybrid splits a coloured lightmap into per-pixel intensity plus per-vertex chroma.

### Cited Findings

Vertex-colour lighting in shipped games:

- Jak and Daxter: "The tfragments are lit by indexing into these groups" (groups of 8 colours); "The time of day system computes 8 weights" per frame and the palette is interpolated on the EE; "the r/g/b/a values are saturated so they don't overflow" — [OpenGOAL, porting tfrag](https://opengoal.dev/docs/porting-info/drawable_and_tfrag/porting_tfrag)
- SWAT (Argonaut): static scenery and lights were precalculated; a light's falloff came from a projected 2D texture multiplied by a per-vertex distance term ("the resulting value used as the vertex colour ... The rendering hardware then looked up the texture per pixel, and multiplied it by the vertex colour"); "For dynamic lights, the same calculation was made in a shader, making them slightly slower" — [Rendering in SWAT: PlayStation 2](https://www.xania.org/201003/swat-ps2-renderer)
- Quality limit of vertex colours on the GS: "the PS2 didn't interpolate its colours taking into account perspective. This meant we had to be careful to minimise the colour change over larger polygons, particularly if they were next to smaller polygons" — [same, footnote 2](https://www.xania.org/201003/swat-ps2-renderer)
- SWAT's precomputed shadows "were great, being relatively cheap at runtime, but they were limited to static scenery and non-moving lights. We could vary the intensity and colour of lights at runtime, but not their position. They also lent themselves well to the PlayStation 2 engine" — [SWAT's lighting system](https://www.xania.org/201003/swat-lighting-system)
- GTA III-era games [search summaries, not read]: the RenderWare stream format used by GTA has a Rockstar "Night Vertex Colors" plugin for static objects; a modding forum states that in San Andreas "the only light rendering is done by vertex colors and 2DFX" — [GTA wiki, RenderWare binary stream file](https://grandtheftwiki.com/RenderWare_binary_stream_file), [MTA forum](https://forum.mtasa.com/topic/121674-basics-of-vertex-color-and-alpha/)

Lightmaps in shipped engines:

- RenderWare offered full-colour lightmaps on PS2 through `RtLtMap` with a two-pass darkmap method; restrictions: no alpha in base textures, tristrips only, gamma must be accounted for, unprocessed base textures "tend to look 'dirty' or 'burned'" — [RenderWare RtLtMap PS2 docs](https://opendbo.github.io/OpenDBO-3rdParty/rwdocs/topics/group__rtltmapps2.html)
- Half-Life PS2: liquid and transparent surfaces are pre-subdivided into polygons of up to 32 texels whose vertices carry "coordinates of a single lightmap pixel"; the reverse-engineer's reading is "It's possible that this subdivision, at least for transparent surfaces, is done to apply vertex lighting from some of the lightmap pixels rather than the lightmap texture itself", noting that without it transparent surfaces "darken the image behind them, likely as a result of applying the lightmap as a second layer with blending" — [BS2PC README](https://github.com/Triang3l/BS2PC/blob/87c14adb178ffc2025a35f951443ffc53ff78619/README.md)

Hybrids and per-vertex dynamic light:

- Quake II homebrew hybrid: "a luxel is split — the atlases the hardware samples are alpha-only and carry the luxel's intensity, multiplied in per pixel, while its chroma rides in an EE-RAM mirror sampled per vertex and folded into the vertex colour the wall texture is modulated by ... full resolution in the term that varies per pixel, vertex resolution in the one that barely varies at all" — [README](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/README.md)
- Per-vertex dynamic lights added in the lightmap pass: "the Modulate blend leaves its source-colour term at zero, so the vertex colour was going spare, and the lit microprogram fills it with the point-light sum while the blend adds it on top of what the luxels modulate" (four dynamic lights on VU1) — [view.cpp](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/src/ps2/renderer/view.cpp)
- Quality trade-off of that per-vertex option, Quake port: it "costs the EE nothing but washes the walls a flat grey rather than brightening their texture"; the alternative is rebuilding and re-uploading the lightmaps the light reaches — [quake-ps2 README](https://github.com/glampert/quake-ps2/blob/4c44cd3485a509577e89648eaf032f00846aa4f3/README.md)
- Models are lit per vertex from the lightmap under them: the Quake II port samples the world lightmap at the entity's position ("16-texel lightmap granularity, one RGB triplet per luxel") for a per-model shade colour — [view.cpp](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/src/ps2/renderer/view.cpp)
- Tyra (homebrew engine): a material's `lightmapFlag` selects per-vertex colours (`result->many = materialFrame->colors`) instead of one ambient colour; there is no lightmap texture path — [static_pipeline.cpp](https://github.com/h4570/tyra/blob/b4be27a2f6f9bde4f3240cb3f3bfb70f18c1e050/engine/src/renderer/3d/pipeline/static/static_pipeline.cpp)

Projected textures, shadows, per-pixel lighting:

- SWAT: "we couldn't come up with a viable way to do true dynamic shadows on PS2. There's no stencil buffer or depth buffer support on PS2 and although there are some tricks to achieve both they're both very expensive"; they used "the more game-y black circle shadow" placed by the collision system and darkened whole objects from ray tests to nearby lights — [Rendering in SWAT: PlayStation 2](https://www.xania.org/201003/swat-ps2-renderer)
- SWAT: specular was "another pass adding on an environment mapped 'light highlight' texture" — [same](https://www.xania.org/201003/swat-ps2-renderer)
- Per-pixel (DOT3) lighting needs two or four passes plus a light accumulation buffer and a dot-product buffer; "Even if there is not enough VRAM for two draw buffers" a single light can use a free alpha channel — [Mikkelsen, DOT3 Normal Mapping on the PS2](https://mmikk.github.io/papers3d/ps2_normalmapping.pdf)
- Shadow mapping lead [search summary, not read]: a Beyond3D post says shadow mapping is possible on the GS by computing the light distance per vertex on the VU and passing it through vertex alpha, since the usual depth compare is unavailable — [Beyond3D post](https://forum.beyond3d.com/goto/post?id=2233088)

### Inferences

- Costs side by side, from the findings above:
  - Baked vertex colours: one pass, no VRAM, 3-4 bytes per vertex of main memory (or a palette index, as in Jak); detail limited by vertex density; non-perspective colour interpolation shows on large polygons.
  - Lightmap texture: second pass (or second kick), resident VRAM (64 KB per 256x256 8-bit atlas), second UV set per vertex; detail independent of tessellation; colour needs either RenderWare's base-texture preprocessing or a per-vertex chroma term.
  - Hybrid intensity lightmap + vertex chroma: same passes and VRAM as a monochrome lightmap, colour at vertex resolution.
  - Per-vertex dynamic lights on VU1: no VRAM, no upload, VU1 time per light per vertex; adds light as a flat colour unless it is folded into a modulating term.
- Tessellating to carry lighting detail trades VRAM and a fill pass for more vertices through VU1 and more VIF1 traffic; given Sony's finding that CPU efficiency and VU1 stalls, not pixel output, limited most games, which side is cheaper depends on the scene and cannot be settled from the sources found.
- Time-of-day lighting (Jak, GTA night colours) is a strong reason for vertex colours: blending between two or eight colour sets per vertex is a table interpolation on the EE, while the same effect with lightmaps would mean re-uploading or cross-fading lightmap textures.
- The Half-Life PS2 polygon data suggests a shipped lightmapped game still fell back to vertex lighting where the two-layer blend failed (alpha-tested and transparent surfaces). This rests on the BS2PC author's own hedged reading.

### Gaps

- No first-hand developer statement comparing vertex colours against lightmaps on PS2 for quality and cost was found (postmortems and GDC talks searched returned nothing specific). The GTA items are modding-community summaries not read at source.
- No source found on projected spotlight or shadow textures in a named PS2 game beyond SWAT's falloff texture, and none on detail textures.
- No source found for a commercial game combining a low-resolution lightmap with vertex colours; the hybrid evidence is homebrew only.
- Which well-known titles used RenderWare's RtLtMap pipeline on PS2 is not documented in the sources read.

## Key Question 6: Homebrew and open-source implementations of PS2 lightmapping or multitexturing

### Takeaway

Two open-source PS2 renderers draw lightmaps, both by the same author: the Quake and Quake II ports use a second pass with `GS_SET_ALPHA(BLEND_COLOR_DEST, BLEND_COLOR_ZERO, BLEND_ALPHA_SOURCE, BLEND_COLOR_ZERO, 0x80)`, i.e. Cd x As / 128, over 8-bit alpha-only atlases. The general-purpose libraries (gsKit, libdraw, ps2gl, Tyra) expose the ALPHA register but have no lightmap or multitexture path, and no PS2 renderer exists in OpenLara or, as far as could be found, Xash3D.

### Cited Findings

Quake II port (glampert/quake2-for-ps2):

- Blend modes and their comments — [gs.h](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/src/ps2/renderer/gs.h):
  - `Blend`: `GS_SET_ALPHA(BLEND_COLOR_SOURCE, BLEND_COLOR_DEST, BLEND_ALPHA_SOURCE, BLEND_COLOR_DEST, 0x80)` — "(Cs - Cd) * As / 128 + Cd : the ordinary translucency"
  - `Additive`: `GS_SET_ALPHA(BLEND_COLOR_SOURCE, BLEND_COLOR_ZERO, BLEND_ALPHA_SOURCE, BLEND_COLOR_DEST, 0x80)` — "(Cs - 0) * As / 128 + Cd"
  - `Modulate` (the lightmap pass): `GS_SET_ALPHA(BLEND_COLOR_DEST, BLEND_COLOR_ZERO, BLEND_ALPHA_SOURCE, BLEND_COLOR_ZERO, 0x80)` — "(Cd - 0) * As / 128 + 0 : scales the framebuffer, adds nothing of its own"
  - `ModulateAdd` (lightmap pass with VU1 dynamic lights): `GS_SET_ALPHA(BLEND_COLOR_DEST, BLEND_COLOR_ZERO, BLEND_ALPHA_SOURCE, BLEND_COLOR_SOURCE, 0x80)` — "(Cd - 0) * As / 128 + Cs : that, plus the draw's own colour on top"
- The libdraw constants behind those names: `BLEND_COLOR_SOURCE 0`, `BLEND_COLOR_DEST 1`, `BLEND_COLOR_ZERO 2`; `BLEND_ALPHA_SOURCE 0`, `BLEND_ALPHA_DEST 1`, `BLEND_ALPHA_FIXED 2` — [ps2sdk draw_blending.h](https://github.com/ps2dev/ps2sdk/blob/master/ee/draw/include/draw_blending.h)
- Why alpha-only: "ref_gl keeps RGBA8 atlases and modulates them over the diffuse pass with glBlendFunc(GL_ZERO, GL_SRC_COLOR). The GS blend unit computes (A - B) * C + D where C is a scalar alpha, never a second colour, so that multiply is not expressible here. What the GS can do is Cd * As" — [lightmap.cpp](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/src/ps2/renderer/lightmap.cpp)
- Texture preparation: luxel intensity goes into a `Light8` (PSMT8) atlas read through a light-ramp CLUT whose RGB "sits at the modulate identity (Ct * Cv >> 7 == Cv) with As still the luxel intensity"; the ramp also carries the gamma curve; chroma (rgb rescaled so the brightest channel is full) goes to a 5:6:5 EE-RAM mirror and into vertex colours of the diffuse pass. No inversion, no premultiplication of base textures — [render_system.cpp](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/src/ps2/renderer/render_system.cpp), [lightmap.h](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/src/ps2/renderer/lightmap.h), [README](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/README.md)
- Overbright: "Alpha 0x80 = 1.0. 0xFF is about 2× overbright under (Cs-Cd)*As/128+Cd"; base textures sample a palette copy "brightened by ps2_intensity" because "a light multiplies [them] back down" — [gs-renderer notes](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/.claude/rules/gs-renderer.md), [README](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/README.md)
- Pass order: `DrawTextureChains` then `DrawLightmapChains` ("Diffuse first, then the lightmap over it - ref_gl's DrawTextureChains() followed by R_BlendLightmaps()"), lightmap pass with vertex colour `kFullBright` ("alpha 0x80 keeps the luxel's own alpha"), Z writes masked, Z test GREATER_EQUAL — [view.cpp](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/src/ps2/renderer/view.cpp)
- libdraw pitfall noted there: blending enable is PRIM.ABE read at primitive emission, and "A global enable makes opaque fills blend about 2× bright" — [gs-renderer notes](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/.claude/rules/gs-renderer.md)
- Verification status: the port reports console (real hardware) runs, e.g. NTSC 59.9 fps over its perf demos — [README](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/README.md)

Quake port (glampert/quake-ps2):

- Monochrome lightmaps with overbright: a luxel is stored "shifted down by 8 - so 128 is the texture's own colour and 255 almost twice it, which the GS's Cd * As / 128 blend reaches through the light ramp" — [lightmap.cpp](https://github.com/glampert/quake-ps2/blob/4c44cd3485a509577e89648eaf032f00846aa4f3/src/ps2/renderer/lightmap.cpp)
- Same `Modulate` / `ModulateAdd` register values as the Quake II port, plus `KeepDest`: `GS_SET_ALPHA(BLEND_COLOR_ZERO, BLEND_COLOR_ZERO, BLEND_ALPHA_FIXED, BLEND_COLOR_DEST, 0x80)` — [gs.h](https://github.com/glampert/quake-ps2/blob/4c44cd3485a509577e89648eaf032f00846aa4f3/src/ps2/renderer/gs.h)
- Three world passes: "textures, then the lightmaps, then the fullbright texels" — [README](https://github.com/glampert/quake-ps2/blob/4c44cd3485a509577e89648eaf032f00846aa4f3/README.md)

Libraries:

- gsKit: `#define GS_SETREG_ALPHA(A, B, C, D, FIX) ((u64)(A) << 0) | ((u64)(B) << 2) | ((u64)(C) << 4) | ((u64)(D) << 6) | ((u64)(FIX) << 32)`; every example sets `gsKit_set_primalpha(gsGlobal, GS_SETREG_ALPHA(0,1,0,1,0), 0)` (ordinary alpha blend); no lightmap or multipass example — [gsInit.h](https://github.com/ps2dev/gsKit/blob/19e43bcfb40a1ab76feab170385334122e0fe648/ee/gs/include/gsInit.h), [examples/cube/cube.c](https://github.com/ps2dev/gsKit/blob/19e43bcfb40a1ab76feab170385334122e0fe648/examples/cube/cube.c)
- ps2sdk libdraw: `draw_alpha_blending(q, context, blend)` packs `GS_SET_ALPHA(blend->color1, blend->color2, blend->alpha, blend->color3, blend->fixed_alpha)` to `GS_REG_ALPHA + context`; no lightmap helper — [draw_environment.c](https://github.com/ps2dev/ps2sdk/blob/master/ee/draw/src/draw_environment.c)
- ps2gl: `glBlendFunc` implements three combinations only — `(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA)` → `SetAlphaBlendFunc(kSourceRGB, kDestRGB, kSourceAlpha, kDestRGB, 0x80)`; `(GL_SRC_ALPHA, GL_ONE)` → `(kSourceRGB, kZero, kSourceAlpha, kDestRGB, 0x80)`; `(GL_ONE_MINUS_SRC_ALPHA, GL_ONE)` → `(kZero, kSourceRGB, kSourceAlpha, kDestRGB, 0x80)`, commented "actually subtractive blending"; anything else hits `mNotImplemented` — [drawcontext.cpp](https://github.com/ps2dev/ps2gl/blob/881fbae441c69ef1c8b40316e4054b670d364abc/src/drawcontext.cpp)
- ps2gl README: "Limited alpha blending (src_alpha and one_minus_src_alpha)"; its `gl.h` declares `GL_ARB_multitexture` prototypes but no implementation was found in `src/` — [README](https://github.com/ps2dev/ps2gl/blob/881fbae441c69ef1c8b40316e4054b670d364abc/README.md), [gl.h](https://github.com/ps2dev/ps2gl/blob/881fbae441c69ef1c8b40316e4054b670d364abc/include/GL/gl.h)
- Tyra: "lightmap" means per-vertex colours (see Key Question 5); no second texture pass — [static_pipeline.cpp](https://github.com/h4570/tyra/blob/b4be27a2f6f9bde4f3240cb3f3bfb70f18c1e050/engine/src/renderer/3d/pipeline/static/static_pipeline.cpp)
- OpenLara: its platform list (32x, 3do, 3ds, android, dos, gba, psp, psv, xbox and others) has no PS2 target — [OpenLara src/platform](https://github.com/XProger/OpenLara/tree/master/src/platform)

Commercial reference with public documentation:

- RenderWare's API names for the PS2 lightmap path: `RtLtMapSkyLightMapMakeDarkMap`, `RtLtMapSkyBaseTextureProcess`, `RtLtMapSkyLumCalcSigmaCallBack` (default; luminance from a weighted RGB product), `RtLtMapSkyLumCalcMaxCallBack` (max of RGB), `RtLtMapSkyLumResetCallBack` ("resets the luminance value ... back to 255"); "At present, only the PlayStation 2 requires a luminance value to be present in the alpha channel" — [RenderWare RtLtMap PS2 docs](https://opendbo.github.io/OpenDBO-3rdParty/rwdocs/topics/group__rtltmapps2.html)

### Inferences

- [own calculation] Raw ALPHA register values from the gsKit bit layout (A bits 0-1, B bits 2-3, C bits 4-5, D bits 6-7, FIX bits 32-39) with FIX = 0x80:
  - `Modulate` (A=1, B=2, C=0, D=2): 0x0000008000000089
  - `ModulateAdd` (A=1, B=2, C=0, D=0): 0x0000008000000009
  - `Additive` (A=0, B=2, C=0, D=1): 0x0000008000000048
  - `Blend` (A=0, B=1, C=0, D=1): 0x0000008000000044
- The homebrew approach and RenderWare's differ in where the second colour lives: the homebrew keeps the lightmap pass monochrome and moves chroma to vertices; RenderWare keeps full-colour light in the texture and compensates through darkmaps and a luminance term in the base texture's alpha. The RenderWare register values are not public in the documentation read.
- ps2gl cannot run a GL-style lightmap pass as written: both usual GL lightmap blend functions (`GL_ZERO, GL_SRC_COLOR` and `GL_DST_COLOR, GL_ZERO`) fall into its not-implemented branch. This is why a GL-based Quake port through ps2gl would have no lightmaps without changes.
- Both Quake ports' repositories carry agent-rule files alongside the code; the register values quoted here were read from the C++ headers, and the measurements from those rule files and READMEs are the author's own records.

### Gaps

- No Xash3D or Half-Life homebrew port for PS2 was found (GitHub repository and web searches returned Vita, PSP, PS3 and Switch ports only). The retail Half-Life PS2 renderer is closed; BS2PC documents its map format only.
- No Quake III PS2 homebrew renderer was found.
- PS2 Linux sample code and ps2stuff were not examined for lightmap samples.
- GitHub code search for "lightmap" together with GS alpha macros returned nothing beyond the repositories above; smaller or non-GitHub projects may exist.

## Key Question 7: PCSX2: which GS blends are hard to emulate and which games' lighting depends on them

### Takeaway

PCSX2 classifies all 81 A/B/C/D combinations of the GS equation; the ones it calls impossible in fixed-function PC blending are those whose effective coefficient exceeds 1 (flag `BLEND_A_MAX`), and blends using destination colour as the multiplicand (`Cd*As`, `Cd*(1+As)`, `Cs + Cd*As`) need special hardware paths or two passes, with COLCLAMP=0 (wrapping) and destination-alpha blends handled by shader "software blending" that reads the frame buffer. Its game database lists several hundred titles needing raised blending accuracy, many annotated as lighting fixes, but it does not say which of those are lightmaps.

### Cited Findings

- Blend table comments (index digits are A, B, C, D) — [GSDevice.cpp `m_blendMap`](https://github.com/PCSX2/pcsx2/blob/master/pcsx2/GS/Renderers/Common/GSDevice.cpp):
  - `1202: (Cd - 0)*As + 0 ==> Cd*As` — flag `BLEND_HW2`, emulated with factors `DST_COLOR, SRC1_COLOR`
  - `1201: (Cd - 0)*As + Cd ==> Cd*(1 + As)` — `BLEND_HW1`
  - `1200: (Cd - 0)*As + Cs ==> Cs + Cd*As` — `BLEND_HW4`
  - `1222: (Cd - 0)*F + 0 ==> Cd*F` — `BLEND_HW2`; `1212: (Cd - 0)*Ad + 0 ==> Cd*Ad` — `BLEND_HW5`
  - `0201: (Cs - 0)*As + Cd ==> Cs*As + Cd` — `BLEND_ACCU`
  - `2001: (0 - Cs)*As + Cd ==> Cd - Cs*As` — `BLEND_ACCU`, `OP_REV_SUBTRACT`
  - `0102: (Cs - Cd)*As + 0 ==> Cs*As - Cd*As` — `BLEND_MIX1`, `OP_SUBTRACT`
  - `2101: (0 - Cd)*As + Cd ==> Cd*(1 - As)` and `2102: (0 - Cd)*As + 0 ==> 0 - Cd*As` — no flag
  - `0100: (Cs - Cd)*As + Cs ==> Cs*(As + 1) - Cd*As`, `0110`, `0120`, `0210`, `1001: (Cd - Cs)*As + Cd ==> Cd*(As + 1) - Cs*As`, `1011`, `1021` — `BLEND_A_MAX`
- Flag meanings: `BLEND_HW1`/`BLEND_HW2` "Clear color blending (use directly the destination color as blending factor)"; `BLEND_HW3` "Multiply Cs by (255/128) to compensate for wrong Ad/255 value, should be Ad/128"; `BLEND_HW4`-`BLEND_HW9` "HW rendering is split in 2 passes"; `BLEND_MIX1`-`3` "Mix of hw and sw"; `BLEND_ACCU` "Allow to use a mix of SW and HW blending"; `BLEND_NO_REC` "Doesn't require sampling of the RT as a texture"; `BLEND_A_MAX` "Impossible blending uses coeff bigger than 1" — [GSDevice.h](https://github.com/PCSX2/pcsx2/blob/master/pcsx2/GS/Renderers/Common/GSDevice.h)
- Source comments in `EmulateBlending` — [GSRendererHW.cpp](https://github.com/PCSX2/pcsx2/blob/master/pcsx2/GS/Renderers/HW/GSRendererHW.cpp):
  - "Blending with alpha > 1 will be wrong, except BLEND_HW2."
  - "Ad blends are completely wrong without sw blend (Ad is 0.5 not 1 for 128)."
  - "HW blend can handle it, no need for sw or hw colclip, Cd*Alpha or Cd*(1 - Alpha) where Alpha <= 128."
  - "Speed wise Texture barriers > blend multi pass > texture copies."
  - Colour clip (COLCLAMP.CLAMP == 0) has four paths: "The fastest algo that requires a single pass" (free), "A fast algo that requires 2 passes" (accumulation), "A slow algo that could requires several passes (barely used)" (software), and a hardware colclip mode with a separate colour-clip texture
  - Per-pixel alpha blending (PABE) is used by "Breath of Fire Dragon Quarter, Strawberry Shortcake, Super Robot Wars, Cartoon Network Racing, Simple 2000 Series Vol.81, SOTC"
- Accuracy levels are `Minimum, Basic, Medium, High, Full, Maximum`; default is `Basic` — [Config.h](https://github.com/PCSX2/pcsx2/blob/master/pcsx2/Config.h)
- What each level adds (fall-through switch; this is a reading of the condition variable names such as `alpha_c0_high_max_one`, not a documented statement): Minimum = software blending only for non-recursive modes; Basic = also barrier-requiring, accumulation and mix cases; Medium = small sprite draws; High = cases where the alpha coefficient can exceed 1 with C = Ad, or C = F with A ≠ B; Full = A ≠ B with As above 1; Maximum = everything — [GSRendererHW.cpp](https://github.com/PCSX2/pcsx2/blob/master/pcsx2/GS/Renderers/HW/GSRendererHW.cpp)
- User-facing description: "Control the accuracy level of the GS blending unit emulation. The higher the setting, the more blending is emulated in the shader accurately, and the higher the speed penalty will be." — [GraphicsSettingsWidget.cpp](https://github.com/PCSX2/pcsx2/blob/master/pcsx2-qt/Settings/GraphicsSettingsWidget.cpp)
- Game database entries whose comments tie lighting to blending accuracy (level numbers: 2 Medium, 3 High, 4 Full, 5 Maximum) — [GameIndex.yaml](https://github.com/PCSX2/pcsx2/blob/master/bin/resources/GameIndex.yaml):
  - SSX, SSX Tricky, SSX 3: recommended 4, "Fixes missing lighting"
  - Tony Hawk's Underground: minimum 3, "Fixes broken lighting on ground and buildings"
  - Armored Core Nexus / Nine Breaker / Last Raven / Formula Front: minimum 3, "Fixes level brightness"
  - Mace Griffin - Bounty Hunter: minimum 3, "Fixes missing lighting"
  - Lara Croft Tomb Raider - Legend (demo entry): minimum 4, "Fixes multiple lighting effects from lights, computers, cave walls and more"
  - Black: recommended 4, "Improves lighting on buildings and objects"
  - Tom Clancy's Splinter Cell: recommended 4, "Fixes lighting effects but has high barrier count"
  - Harry Potter and the Chamber of Secrets: recommended 4, "Fixes missing lighting effects"
  - 007 - Agent Under Fire; The Operative - No One Lives Forever: recommended 4, "Fixes lighting" / "Fixes missing lighting"
  - Medal of Honor - Vanguard: recommended 3, "Fixes banding and level lighting"
  - Gauntlet - Dark Legacy: recommended 5, "Corrects lighting to match software"
  - Dirge of Cerberus: recommended 4, "Fixes missing light brightness"
  - Ratchet & Clank 3: recommended 3, "Improves color and luminosity of surfaces"; Jak 3: recommended 3, "Improves metal reflections and shadow quality"
- Emulator timing caveat from a homebrew developer: PCSX2 charges nothing for GS-internal work (fill rate, CLUT loads, texture cache, overdraw) — [quake2 performance notes](https://github.com/glampert/quake2-for-ps2/blob/8bfc5ed8860650d9de51222526cd5d8b3858ed9f/.claude/rules/performance.md)

### Inferences

- [own analysis of GameIndex.yaml on 2026-12-16] Entry counts, including regional duplicates of the same game: `minimumBlendingLevel` 2: 115, 3: 76, 4: 62, 5: 1; `recommendedBlendingLevel` 2: 97, 3: 330, 4: 258, 5: 23. 289 distinct title/comment pairs mention light, shadow, brightness, darkness, bloom or glow.
- The homebrew lightmap blend `(Cd - 0)*As + 0` (table entry 1202) is one PCSX2 handles in hardware even when As exceeds 0x80 ("except BLEND_HW2"), so an alpha-intensity lightmap pass with overbright renders correctly at the default Basic level. The lit variant `(Cd - 0)*As + Cs` (1200, `BLEND_HW4`) is a two-pass case and is more exposed to accuracy settings. This follows from the table and comments; it was not tested.
- Subtractive lighting `(0 - Cs)*As + Cd` (2001), the natural blend for a "darkmap", maps to a PC reverse-subtract and is classed as an accumulation blend, so it is among the easier cases while COLCLAMP is clamping; with COLCLAMP = 0 any blend can need the colour-clip paths.
- The database comments identify symptoms, not techniques: none says the affected effect is a lightmap. Whether SSX's or Tony Hawk's Underground's "missing lighting" is a multiplied light layer, an additive light pass or something else is not established by PCSX2's sources.

### Gaps

- PCSX2's wiki and forum explanations of blending accuracy were not retrieved as primary text; the description above comes from the source code and UI strings.
- No PCSX2 source or issue was found that names a game as using lightmaps and ties a blend mode to it.
- Destination-alpha test (DATE) handling was seen only as option names in the source (`DATEOptions`, primitive-ID method, barriers); its interaction with lighting passes was not researched.
- The paraLLEl-GS blog post on GS emulation (themaister.net, July 2024) appeared in search results but was not read.
