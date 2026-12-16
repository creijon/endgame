# Shipped PS2 games and engines (non-RenderWare): lightmap textures versus baked vertex colours, and how the passes were blended on the GS

Evidence tags used on every title:

- **[DEV]** stated by a developer, in developer documentation, or in the game's own source code
- **[RE]** shown by reverse engineering (format documentation, re-implemented renderers, decompilation)
- **[INF]** inferred, second-hand, or forum hearsay; not confirmed
- **[NONE]** no source found in this research pass

Access limits that affect confidence:

- forum.beyond3d.com, forums.pcsx2.net and developer.valvesoftware.com returned HTTP 403 to automated fetches; archive.org fetches were blocked by the tool's permission layer. Beyond3D material below comes from search-engine excerpts only. Wording is close to verbatim but could not be checked against the page, and poster names are given only where the excerpt named them.
- The Game Developer "Red Faction" postmortem and the Jak postmortem PDF were not retrievable as full text.

## Quake-engine and Unreal-engine ports and other Western FPS titles: did the PS2 version keep lightmaps, and how were the two passes blended?

### Takeaway
Only one title on the list has hard evidence: Half-Life PS2 (Gearbox, 2001) kept GoldSrc lightmaps, shown by reverse engineering of its map format, with the exact blend equation still undocumented. For every other named port (Quake III Revolution, Unreal Tournament, Red Faction, Medal of Honor, 007, RtCW, SoF, CoD: Finest Hour, TimeSplitters, Killzone) no developer statement or format analysis of the lighting path was found.

### Cited Findings

#### Half-Life (Gearbox, 2001) — lightmaps kept [RE]; blend method [INF]
- The PS2 map format keeps a lighting lump alongside visibility and entities: the header stores per-lump counts "except for the visibility, lighting and entities lumps". — [BS2PC README, Triang3l](https://github.com/Triang3l/BS2PC)
- PS2 maps are runtime-ready structures, unlike PC maps which "require some processing on load (such as computing lightmap extents of surfaces)"; on PS2 "the needed preprocessing [is] already performed". — [BS2PC README](https://github.com/Triang3l/BS2PC)
- Surfaces carry up to four lightmap styles (`max_lightmaps = 4`, `styles[max_lightmaps]`) and a byte offset into the lighting lump (`lighting_offset`, `UINT32_MAX` if no lighting). Header comment: "In Half-Life on the PS2 though, liquids have lightmaps." — [bs2pclib.hpp](https://github.com/Triang3l/BS2PC/blob/HEAD/bs2pclib/bs2pclib.hpp)
- World textures are 8-bit with a 256-colour palette of 4-byte entries, fourth byte "always being 0x80", except the cutout colour of `{` textures which is 0,0,0,0. — [BS2PC README](https://github.com/Triang3l/BS2PC)
- Ordinary lit surfaces use palettes with "7 bits per channel, with values ranging from 0 to 0x7F"; transparent `{` surfaces and `!` liquids keep 8 bits per channel. — [BS2PC README](https://github.com/Triang3l/BS2PC)
- Textures are resampled to power-of-two sizes; mips go down to 8 texels on the short axis. — [BS2PC README](https://github.com/Triang3l/BS2PC)
- Two lumps are new versus PC: drawing-hull clipnodes and "subdivided polygons". Liquids and transparent surfaces are subdivided; each resulting vertex stores position, texture coordinates "and coordinates of a single lightmap pixel" (`light_st[2]`, two bytes). — [BS2PC README](https://github.com/Triang3l/BS2PC); [bs2pclib.hpp](https://github.com/Triang3l/BS2PC/blob/HEAD/bs2pclib/bs2pclib.hpp)
- The reverse engineer's reading of that (explicitly hedged as "It's possible"): the subdivision exists "to apply vertex lighting from some of the lightmap pixels rather than the lightmap texture itself", because of "the very basic shading functionality on the PS2 which likely made it complicated to draw alpha cutout surfaces with multiple textures". — [BS2PC README](https://github.com/Triang3l/BS2PC)
- Observed behaviour supporting a blended second lightmap layer: "if transparent surfaces are drawn without the subdivided polygons, it can be seen how they darken the image behind them, likely as a result of applying the lightmap as a second layer with blending". — [BS2PC README](https://github.com/Triang3l/BS2PC)
- Gearbox's own statement is general only: the team "had to write a significant amount of rendering and other engine system technology specifically for the PlayStation 2" and spent a lot of work "rewriting the rendering software to use the PS2's vector units". — [GameSpot Half-Life Q&A](https://www.gamespot.com/articles/half-life-qanda/1100-2812076/)

#### Red Faction (Volition, 2001) — lightmaps as a product feature [INF]; PS2 method [NONE]
- The store page for the game lists "dynamic, real-time lighting including lightmaps, object shadow casting" as a feature. This is marketing copy for the game in general, not a PS2 technical statement. — [Steam: Red Faction](https://store.steampowered.com/app/20530/Red%20Faction)
- A 2001 preview claimed the Geo-Mod engine "promises shadow-casting and amazing lighting effects by using the PS2's advanced lighting capabilities". Promotional, not technical. — [GameSpot preview](https://gamespot.com/articles/red-faction-preview/1100-2616905/)

#### Quake III Revolution (Bullfrog/EA, 2001) [NONE]
- No developer or reverse-engineering source on its lighting path was found. Reviews only describe the result ("lighting effects have been carefully scaled to preserve performance"). — [Retro Replay](https://retro-replay.com/db/playstation-2/quake-iii-revolution/)
- A forum post states someone reverse-engineered the Revolution maps, but concerns assets, not the renderer. — [Quake3World thread](https://www.quake3world.com/forum/viewtopic.php?t=54929)

#### Unreal Tournament PS2 (2000), Medal of Honor: Frontline / Rising Sun, 007 Agent Under Fire / Nightfire, RtCW: Operation Resurrection, Soldier of Fortune, Call of Duty: Finest Hour [NONE]
- No source found for any of these on lightmap retention or pass blending. Searches returned only reviews and platform lists.

#### TimeSplitters 1-3 (Free Radical) [NONE]
- A reverse-engineering project exists that documents TimeSplitters 2 formats (PAK, PS2 textures, model format, level data "about 70% done"); its lighting data was not examined in this pass. — [TS-ReSplit](https://github.com/GoomiChan/TS-ReSplit)

#### Killzone (Guerrilla, 2004) [NONE]
- Only the PS3 sequels are documented: Killzone 2 stored indirect lighting for static geometry in lightmaps. That says nothing about the PS2 game. — [Guerrilla GDC 2009 presenter notes](https://www.guerrilla-games.com/media/News/Files/GDC09_Valient_Rendering_Technology_Of_Killzone_2_Extended_Presenter_Notes.pdf)

#### Other Western engines with a documented decision (not on the requested list, included because sources exist)
- **SWAT: Global Strike Team (Argonaut, 2003) — lightmaps rejected [DEV].** The team wanted "a proper shadowing solution that didn't rely on the texture-based solution of the time — lightmaps, as used in Quake and so on", and "didn't think we could store all the lightmaps for a single level in memory" because levels were outdoor and sprawling. Instead an offline process clipped scenery against each light's shadow volumes and stored one geometry piece per light per chunk. — [Matt Godbolt, "SWAT's lighting system"](https://www.xania.org/201003/swat-lighting-system)
- SWAT on PS2: per-triangle lighting used a 2D falloff texture plus distance dimming in vertex colour; static cases precalculated. Two GS contexts were used, one holding texture state and one lighting state that added into a separate screen-sized light buffer; each triangle was transformed once and submitted twice. — [Matt Godbolt, "Rendering in SWAT: PlayStation 2"](https://xania.org/201003/swat-ps2-renderer)
- **Shadow Man: 2econd Coming (Acclaim, 2002) — per-vertex lighting on VU1; lightmaps not mentioned [DEV].** Up to four point lights per VU packet, attenuation by distance only ("I simply couldn't afford that" for N·L), results accumulated into vertex colour. Sun visibility was precalculated per world vertex for 16 times of day, stored as bits. — [Martin Fuller, "PS2 Vector Unit Lighting on Shadowman2"](https://martinfullerblog.wordpress.com/2023/01/29/ps2-vector-unit-lighting-on-shadowman2/)
- **Star Wars Battlefront II (Pandemic, 2005) — offline vertex lighting [DEV, tool documentation].** Meshes tagged `-vertexlighting` are "vertex lit offline"; a light's "Static" flag says whether it "has been burned into ALL "-vertexlighting" objects". Per-object light limit is "4 omni lights (3 on PS2)". A light's projected texture has a "Blend Mode" parameter described as "(PS2 only) how the light texture should be blended". — [SWBF2 mod tools: lighting](https://sites.google.com/site/swbf2modtoolsdocumentation/bf2_lighting)
- **Tony Hawk's Underground (Neversoft, 2003) — multi-pass materials with a fixed blend vocabulary [DEV, unofficially published source].** PS2 meshes carry a pass number and PS2 materials store a ready-made GS ALPHA register value (register table in the third section). — [thug1src/thug, NGPS/NX/mesh.cpp](https://github.com/thug1src/thug/blob/HEAD/Code/Gfx/NGPS/NX/mesh.cpp); [material.cpp](https://github.com/thug1src/thug/blob/HEAD/Code/Gfx/NGPS/NX/material.cpp)

### Inferences
- Half-Life PS2 drew a base-texture pass and a blended lightmap pass on ordinary walls; the darkening of the background seen when cutout surfaces are drawn through that path is what a frame-buffer-attenuating second pass would produce. Whether that pass was a subtract, a `Cd*As` modulate or a per-channel scheme is not established.
- The 7-bit (0..0x7F) palettes on lit Half-Life surfaces, against 8-bit palettes on surfaces lit another way, suggest the lit path needed headroom, e.g. for a lighting step that scales by up to 2x. This is my inference; the README records the fact only.
- Developers who documented a decision cite memory for large outdoor levels (SWAT) and VU cost budgets (Shadow Man 2), not the blend limitation, as the reason to avoid lightmap textures.

### Gaps
- No primary source for Quake III Revolution, Unreal Tournament, Red Faction, Medal of Honor, 007, RtCW, Soldier of Fortune, Call of Duty: Finest Hour, TimeSplitters or Killzone PS2 lighting. Red Faction's Game Developer postmortem (2001) was not locatable online in this pass.
- Half-Life PS2 lightmap texel format in VRAM and its ALPHA register value are not documented; a PCSX2 GS dump of a wall draw would settle it.
- TS-ReSplit and the Revolution map work may answer the TimeSplitters and Quake III questions if their level-format notes are read directly.

## First-party and Japanese titles: lightmap textures or baked vertex colours?

### Takeaway
Every title with evidence used baked or computed per-vertex colour for world lighting, not lightmap textures: Jak (palette of eight time-of-day colours per vertex colour group), Ratchet & Clank (same Naughty Dog renderers, per-vertex RGBA plus light indices), Final Fantasy X and Kingdom Hearts (vertex colours, standard alpha/additive blends only), Shadow of the Colossus (ambient in vertex colour). Subtractive texture passes do appear, but for fake bump shadows (Silent Hill 3) and shadows, not for lightmaps.

### Cited Findings

#### Jak and Daxter / Jak II / Jak 3 (Naughty Dog) — vertex colour palettes, time-of-day blend [RE]
- tfrag is "the renderer for non-instanced background geometry"; "It has a level of detail system, and time of day lighting, optionaly transparancy and that's it. No other features." — [OpenGOAL: porting tfrag](https://opengoal.dev/docs/porting-info/drawable_and_tfrag/porting_tfrag)
- "Each 'tree' contains a bunch of `tfragment`s and a time of day color palette." The palette is in groups of 8 colours; "There are usually 1024 or 2048 groups." "The tfragments are lit by indexing into these groups." — [OpenGOAL: porting tfrag](https://opengoal.dev/docs/porting-info/drawable_and_tfrag/porting_tfrag)
- "The time of day system computes 8 weights, passed to this function. Each of the 8 colors is multiplied by the weight and added." Results are saturated; the C++ port clamps RGB to 255 and alpha to 128. — [OpenGOAL: porting tfrag](https://opengoal.dev/docs/porting-info/drawable_and_tfrag/porting_tfrag)
- Per frame, for each tree the engine uploads visibility data, interpolates time-of-day colours (`time-of-day-interp-colors-scratch`), then draws. — [OpenGOAL: drawable and tfrag basics](https://opengoal.dev/docs/porting-info/drawable_and_tfrag/basics)
- Tree variants: `drawable-tree-tfrag`, `-trans-tfrag`, `-dirt-tfrag`, `-ice-tfrag`, `-lowres-tfrag`, `-lowres-trans-tfrag`; "A `tfragment` can have multiple shaders. There is a different shader per texture." — [OpenGOAL: porting tfrag](https://opengoal.dev/docs/porting-info/drawable_and_tfrag/porting_tfrag)
- The developer postmortem confirms only that artists followed "very specialized construction rules they had to follow to support our various renderers"; it has no lighting detail. — [Stephen White, Jak and Daxter postmortem, Game Developer, 2002](https://www.gamedeveloper.com/design/postmortem-naughty-dog-s-i-jak-and-daxter-the-precursor-legacy-i-)
- Levels cycled through times of day on a real-time cycle of about 24 minutes. — [AWN, "Animating For Games... Naughty Dog Style"](https://www.awn.com/print/animationworld/animating-games-naughty-dog-style)

#### Ratchet & Clank series (Insomniac) — per-vertex colour, Naughty Dog renderers [RE]
- The tfrag renderer "was created at Naughty Dog for the Jak & Daxter games before being ported for use in Ratchet & Clank"; shrub and tie renderers are likewise "Inherited from Naughty Dog". — [wrench docs: tfrag renderer](https://github.com/chaoticgd/wrench/blob/HEAD/docs/tfrag_renderer.md); [wrench docs: renderers](https://github.com/chaoticgd/wrench/blob/HEAD/docs/renderers.md)
- The tfrag header has `rgba_ofs`, per-LOD rgba counts, `light_ofs`, `dir_lights_one`, `dir_lights_upd` and `point_lights` fields; VU1 memory holds a per-vertex colour table. — [wrench docs: tfrag renderer](https://github.com/chaoticgd/wrench/blob/HEAD/docs/tfrag_renderer.md)
- Shrubs store a colour palette and per-vertex "STs + colour indices". — [wrench docs: shrub renderer](https://github.com/chaoticgd/wrench/blob/HEAD/docs/shrub_renderer.md)
- A re-implemented tfrag renderer feeds each vertex position, normal, RGBA (scaled by 1/0x80), UVs and four directional-light indices; there is no second texture or lightmap UV set. — [noclip.website RatchetAndClank/render-tfrag.ts](https://github.com/magcius/noclip.website/blob/HEAD/src/RatchetAndClank/render-tfrag.ts)

#### Final Fantasy X (Square, 2001) — vertex colours; only alpha and additive blends on map geometry [RE]
- Map vertex data is "3 positions, 4 colors, 2 UV coordinates, (up to) 4 extra values for effects"; colour bytes are scaled by 1/0x80. — [noclip.website FinalFantasyX/bin.ts](https://github.com/magcius/noclip.website/blob/HEAD/src/FinalFantasyX/bin.ts)
- The renderer accepts exactly two ALPHA values on level geometry, 0x44 and 0x48, and throws "unknown alpha blend setting" for anything else; it has no lightmap path. — [noclip.website FinalFantasyX/render.ts](https://github.com/magcius/noclip.website/blob/HEAD/src/FinalFantasyX/render.ts)

#### Kingdom Hearts (Square, 2002) — vertex colours [RE]
- The map renderer's vertex format has a per-vertex colour attribute and an "Enable Vertex Colors" viewer toggle for map and sky; blending is source-alpha / one-minus-source-alpha. No lightmap path appears. — [noclip.website KingdomHearts/render.ts](https://github.com/magcius/noclip.website/blob/HEAD/src/KingdomHearts/render.ts)

#### Shadow of the Colossus and Ico (SCE Japan) — vertex colour ambient [RE]; shadows and pseudo-HDR [DEV]
- From extracted assets: "The lighting which show a nice blue ambient color is saved inside the vertex color"; on colossi, vertex colours "are also used to give a natural Ambient Occlusion". The author states they "don't know at all how it was made originally". — [Froyok, Shadow of the Colossus breakdown](https://www.froyok.fr/blog/2012-10-breakdown-shadow-of-the-colossus-pal-ps2/)
- Developer-sourced article (SCE staff quoted, including Fumito Ueda and Takuya Seki): stencil shadow volumes extruded on VU1 with self-shadowing, using caster models at about 1/40 the visible polygon count; the stencil result is blurred and drawn in a soft colour. Per-vertex lighting is stated for fur and particles. Lightmaps are not mentioned. In Ico real-time shadows were limited to two characters. — [Game Watch, 3D graphics course on Shadow of the Colossus, 2005 (Japanese)](https://game.watch.impress.co.jp/docs/20051207/3dwa.htm)
- Same article: pseudo-HDR is built from a depth-derived mask shrunk to 64x64, blended with the previous frame at a per-"scene box" ratio and upscaled as the bloom source; the pipeline is 8-bit. — [Game Watch](https://game.watch.impress.co.jp/docs/20051207/3dwa.htm)

#### Silent Hill 2 and 3 (Team Silent) — per-vertex flashlight [INF]; subtractive second pass for fake bump [RE, unverified]
- Silent Hill 3: "the geometry is actually drawn twice, once normally with the ground tiles texture, and again by offsetting the texture at a slight distance from the direction of the light source. The second pass uses a blend function that subtracts color from the frame buffer, giving the illusion of shadows being cast off the edge of the tiles." Evidence offered is a GIF; no tool or register values named. — [ResetEra post by Murugo, 2023](https://www.resetera.com/threads/silent-hill-3-might-just-have-taken-the-best-ps2-graphics-crown-from-mgs3-imo-somewhat-lttp.709541/page-2)
- Silent Hill 2: fan comparison material says the PS2 version computes the flashlight per vertex, where Xbox and PC are per pixel. Search excerpt only; page not read. — [Silent Hill 2: Enhanced Edition comparison](https://enhanced.townofsilenthill.com/SH2/compare.htm)

#### Gran Turismo 3/4 (Polyphony) — vertex colours present in model data [RE]; lightmap question [NONE]
- PS2 model sets store vertex buffers as VIF UNPACK data holding "vertex positions, texture coordinates, normals, strip resets & colors". Nothing found on course lightmaps. — [Nenkai, GT modding hub: model sets](https://nenkai.github.io/gt-modding-hub/blog/2023/11/26/lifting-bonnet-on-gt-models)

#### Resident Evil 4 PS2 port (Capcom, 2005) [INF only]
- Forum speculation before release: the PS2 version "will have dramatic frame-rate problems if they try to include all the texture layers and polygonal lighting featured in the GC version". Not a developer statement. — [Beyond3D, "RE 4 impressions"](https://forum.beyond3d.com/threads/re-4-impressions.15794/page-9)

#### Sly Cooper, God of War, Metal Gear Solid 2 and 3, Final Fantasy XII, Tekken, Ace Combat [NONE]
- No developer statement or format analysis of world lighting was found for any of these in this pass.

### Inferences
- Naughty Dog's choice of an indexed palette of eight colours per vertex-colour group, blended by eight weights, gives time-of-day lighting with no extra GS pass; a lightmap would have needed a second pass per time of day or a blend between lightmaps.
- The first-party titles with evidence share one pattern: lighting arrives in the vertex colour and is applied by the MODULATE texture function in the same pass as the base texture, which sidesteps the frame-buffer blend limit entirely.
- Where a second, subtractive textured pass is reported (Silent Hill 3), it produces local darkening, the same operation a subtractive "dark map" would use.

### Gaps
- No GS-level capture confirms the Silent Hill 3 claim; SH2/SH3 map formats were not found documented for lighting data.
- The Shadow of the Colossus making-of translation (selmiak.bplaced.net) failed with a certificate error and was not read.
- God of War, MGS2/3, FFXII, Tekken, Ace Combat, Sly Cooper: the modding and decompilation projects for these were not searched in depth (GitHub code search was rate limited).
- Jak: OpenGOAL documents the palette mechanism but the pages read do not give ALPHA register values for tfrag variants.

## Documented GS state: ALPHA register values, pass order and texture formats

### Takeaway
Concrete register values were found for Neversoft's engine (a full blend-mode table, including a `Cd*As` "modulate" and a `Cd - Cs*As` "subtract"), for Final Fantasy X (0x44 and 0x48 only) and for IO Interactive's and Argonaut's multiply workarounds. No PCSX2 issue or GS dump documenting a lightmap pass in a specific shipped game was found.

### Cited Findings

#### Register semantics (verifies the stated background)
- Blend formula: "Output = (((A - B) * C) >> 7) + D"; "A, B, and D are colors and C is an alpha value." A/B/D select 0 = source RGB, 1 = frame-buffer RGB, 2 = zero; C selects 0 = source alpha, 1 = frame-buffer alpha, 2 = FIX. — [ps2tek](https://psi-rockin.github.io/ps2tek/)
- "Internally, alpha-blending treats each color component as 9-bit. The output is then clamped accordingly by COLCLAMP." With COLCLAMP = 1 results clamp to 0..0xFF; otherwise each component is ANDed with 0xFF. — [ps2tek](https://psi-rockin.github.io/ps2tek/)
- MODULATE texture function: "Rv = (Rv * Rt) >> 7", so vertex colour 0x80 is 1.0 and values above it brighten up to about 2x. HIGHLIGHT adds vertex alpha: "Rv = ((Rv * Rt) >> 7) + Av". — [ps2tek](https://psi-rockin.github.io/ps2tek/)
- Field packing used by a shipped engine: A at bit 0, B at bit 2, C at bit 4, D at bit 6, FIX at bit 32. — [thug1src/thug, NGPS/NX/gs.h](https://github.com/thug1src/thug/blob/HEAD/Code/Gfx/NGPS/NX/gs.h)

#### Tony Hawk's Underground (Neversoft, 2003) [DEV, unofficially published source]
Blend-mode table, written `PackALPHA(A,B,C,D,FIX)`, from the PS2 particle code; equations expanded by me from the selector values:

| Mode | A,B,C,D | Result |
|---|---|---|
| Diffuse / None | 0,0,0,0 | Cs |
| Blend | 0,1,0,1 | (Cs - Cd)*As + Cd |
| Add | 0,2,0,1 | Cs*As + Cd |
| Sub / Subtract | 2,0,0,1 | Cd - Cs*As |
| Modulate | 1,2,0,2 | Cd*As |
| Brighten | 1,2,0,1 | Cd*As + Cd |
| FixBlend / FixAdd / FixSub | C = 2 (FIX) | as above with FIX in place of As |
| FixModulate | 1,2,2,2 | Cd*FIX |
| FixBrighten | 1,2,2,1 | Cd*FIX + Cd |

- Table source; As and FIX are scaled so 0x80 is 1.0, and the particle code sets FIX to 64 (0.5). — [thug1src/thug, NGPS/p_nxnewparticle.cpp](https://github.com/thug1src/thug/blob/HEAD/Code/Gfx/NGPS/p_nxnewparticle.cpp)
- The cross-platform headers describe the same mode as "( Dst - 0 ) * Src + 0" for `vBLEND_MODE_MODULATE` and "( Dst - 0 ) * Fixed + 0" for `vBLEND_MODE_MODULATE_FIXED`. On PS2 "Src" can only be the source alpha. — [thug1src/thug, XBox/NX/render.h](https://github.com/thug1src/thug/blob/HEAD/Code/Gfx/XBox/NX/render.h)
- PS2 scene files carry the finished register: the loader reads "ALPHA register value" straight into `pMat->RegALPHA`, and each mesh has a "pass number" (file version 5 and later). — [material.cpp](https://github.com/thug1src/thug/blob/HEAD/Code/Gfx/NGPS/NX/material.cpp); [mesh.cpp](https://github.com/thug1src/thug/blob/HEAD/Code/Gfx/NGPS/NX/mesh.cpp)
- Shadow darkening pass: COLCLAMP = 1; TEX0 = shadow buffer at 0x3740, PSMCT16S, DECAL; TEXA = (ShadowDensity, 1, ShadowDensity); ALPHA_1 = `PackALPHA(2,1,0,1,0)`, i.e. Cd*(1 - As); drawn as a SPRITE with z-test always. A second context uses ALPHA_2 = `PackALPHA(2,1,2,1,ShadowDensity)`, i.e. Cd*(1 - FIX/128), with alpha test AGEQUAL 0x80 and FRAME_2 mask 0xFF000000. — [thug1src/thug, NGPS/NX/render.cpp](https://github.com/thug1src/thug/blob/HEAD/Code/Gfx/NGPS/NX/render.cpp)

#### Final Fantasy X [RE]
- Level draws use ALPHA low byte 0x44 (A = Cs, B = Cd, C = As, D = Cd: standard alpha blend) or 0x48 (A = Cs, B = 0, C = As, D = Cd: additive), or blending off. — [noclip.website FinalFantasyX/render.ts](https://github.com/magcius/noclip.website/blob/HEAD/src/FinalFantasyX/render.ts)

#### Jak and Daxter [RE]
- Each tfrag shader is a set of GS registers stored in level data: TEST_1, TEX0_1, TEX1_1, MIPTBP1_1, CLAMP_1 and ALPHA_1. ALPHA_1 is "set properly in the level data and `login` doesn't touch it"; TEX1_1 holds 0x120 with the texture ID in the address field until login. Values of ALPHA_1 are not listed. — [OpenGOAL: porting tfrag](https://opengoal.dev/docs/porting-info/drawable_and_tfrag/porting_tfrag)
- PCSX2 source comment: "Ratchet & Clank, Jak do alpha integer multiplication (tfx) which is mostly equivalent to +1/-1". This concerns alpha produced by the texture function, not lightmaps. — [PCSX2 GSRendererHW.cpp](https://github.com/PCSX2/pcsx2/blob/master/pcsx2/GS/Renderers/HW/GSRendererHW.cpp)

#### Half-Life PS2 [RE]
- Texture formats only: 8-bit indexed, 4-byte CLUT entries with alpha 0x80, RGB limited to 0..0x7F on lit surfaces. No ALPHA value documented. — [BS2PC README](https://github.com/Triang3l/BS2PC)

#### SWAT: Global Strike Team [DEV]
- The PS2 "multiply" computes `(x * y) >> 7`, doubling the expected result and losing a bit per multiply. — [Godbolt, PS2 renderer](https://xania.org/201003/swat-ps2-renderer)
- Full-screen colour multiply of the unlit scene by the light buffer: the 32bpp light buffer is described to the GS as an 8bpp palettised texture so one colour component is read at a time; the palette maps each index to a neutral colour with alpha set to the light value; repeated for red, green and blue. Quad commands for one block of the non-linear 32bpp layout were pre-built and replayed from VU1. — [Godbolt, PS2 renderer](https://xania.org/201003/swat-ps2-renderer)
- Bloom used subtractive blending to threshold the brightest pixels, then downsample, upsample and add. — [Godbolt, PS2 renderer](https://xania.org/201003/swat-ps2-renderer)

#### IO Interactive normal mapping (Mikkelsen, 2004) [DEV]
- Two-pass signed multiply: "Pass 1: Render triangles using the positive palette with alpha blending disabled and the texture function set to MODULATE. Pass 2: Render the triangles again but use the negative palette and enable alpha blending to do a subtraction of the source from the frame buffer. Set vertex alpha to 128 so the texture alpha ... may be passed to the frame buffer alpha (set TCC=RGBA and use MODULATE)." — [Mikkelsen, "DOT3 Normal Mapping on the PS2"](https://mmikk.github.io/papers3d/ps2_normalmapping.pdf)
- Four-pass variant blend mode: "(normalmap_rgb − framebuffer_rgb) · normalmap_a + framebuffer_rgb", one pass per channel with a write mask "to affect red only", then green, then blue, using three palettes that pass X, Y, Z through alpha. — [Mikkelsen](https://mmikk.github.io/papers3d/ps2_normalmapping.pdf)
- Colour clamp is disabled for the signed passes ("Disable color clamp") and re-enabled before accumulation. — [Mikkelsen](https://mmikk.github.io/papers3d/ps2_normalmapping.pdf)
- Final combine: "Multiply the buffer (unsigned) of the diffuse layer with the LAB", with the light accumulation buffer copied into free alpha channels when only one draw buffer is available. — [Mikkelsen](https://mmikk.github.io/papers3d/ps2_normalmapping.pdf)

#### PCSX2 [RE]
- The hardware renderer has dedicated emulation paths for frame-buffer-scaling blends: "Cd*Alpha or Cd*(1 - Alpha) where Alpha <= 128", "Cd*(1 + Alpha)", "Cs + Cd*Alpha, Cs - Cd*Alpha" and accumulation "Cs*As + Cd". No game is tied to lightmaps in those comments. — [PCSX2 GSRendererHW.cpp](https://github.com/PCSX2/pcsx2/blob/master/pcsx2/GS/Renderers/HW/GSRendererHW.cpp)
- An issue search of PCSX2/pcsx2 for "lightmap" returned one unrelated hit (#5660, Dark Cloud mipmaps); "subtractive blending" returned none. — [PCSX2 issue 5660](https://github.com/PCSX2/pcsx2/issues/5660)

### Inferences
- The Neversoft table is the clearest shipped-engine evidence for the "monochrome multiply": `Cd*As` exists as a named material blend mode, so a greyscale lightmap in a texture's alpha could be applied in one extra pass. Whether Neversoft's PS2 levels used it for lightmaps is not shown; the table comes from particle code and the scene exporter that wrote `RegALPHA` is not in the repository files read.
- The same table shows the two darkening operations available to a lightmap pass: multiply by alpha (`Cd*As`, or `Cd*(1 - As)` as in the shadow pass) and subtract (`Cd - Cs*As`). A coloured result needs either the subtract form or one masked pass per channel.
- Argonaut and IO Interactive both reached a true per-channel multiply only by reading a buffer back as a palettised texture whose alpha carries one channel, three times with channel masks: three extra full passes, which explains why it was used for full-screen combines and not per-surface lightmaps.

### Gaps
- No GS dump or emulator bug report was found that records a lightmap pass (ALPHA value, pass order, lightmap PSM) for any named retail game.
- PCSX2 forum threads (including the "impossible blend" blog) could not be fetched.
- THUG: the blend table applies to particles; the tool that converts material blend modes into `RegALPHA` for level geometry was not found, so per-material values in shipped levels are unconfirmed.

## Published talks and articles on PS2 multi-pass lighting in general

### Takeaway
Developer accounts agree on the constraint (one texture per pass; blend factor is an alpha or constant, never a colour) and on the consequence: lighting was mostly accumulated per vertex and applied through the texture function, with lightmaps called "a bit of a pain". The documented ways round the missing colour multiply are: monochrome light in alpha, subtraction, and per-channel passes through palettised read-back.

### Cited Findings
- The PS2 "could only sample a single texture, and either add or alpha blend with the screen"; it has no true multiplicative blend, "the best it can do is multiply textures by a constant value and by either alpha or (1-alpha)". — [Godbolt, "Rendering in SWAT: PlayStation 2"](https://xania.org/201003/swat-ps2-renderer)
- Beyond3D, developer thread on PS2 lighting (about 2005, date inferred from the thread's reported age): "Lighting is not done multipass on the PS2 very much - for one [thing] the PS2 lacks a multiplicative blending mode"; lightmapping is "a bit of a pain to do"; lighting is accumulated per vertex before rasterisation; "multipass effects are bread and butter for the PS2 considering its fillrate, but blend modes limit the use cases a bit". Poster not confirmed. — [Beyond3D, "Just wondering about lighting on ps2", page 2](https://forum.beyond3d.com/threads/just-wondering-about-lighting-on-ps2.23413/page-2)
- Same thread: the opening developer post says PS2 lighting "is entirely done in software, so you can do as many or as few lights as you have time for" (attributed to MrWibble); a reply attributed to Fafalada says games usually use 3-4 light influences per object and that "lightmaps are precalc and PS2 doesn't do per-pixel lighting, so there isn't a whole lot of option". — [Beyond3D, "Just wondering about lighting on ps2"](https://forum.beyond3d.com/threads/just-wondering-about-lighting-on-ps2.23413/)
- Same thread: "In the PS2 you cannot have a colour channel for c, only for a, b or d"; a light-times-texture product cannot be done in the alpha blend "unless you use monochromatic lighting and encode the light value in the alpha". — [Beyond3D, "Just wondering about lighting on ps2"](https://forum.beyond3d.com/threads/just-wondering-about-lighting-on-ps2.23413/)
- Same thread: dynamic lights and shadows could be added with an extra pass over the light's volume "assuming a destination alpha buffer is available to accumulate the light and shadows". — [Beyond3D, "Just wondering about lighting on ps2"](https://forum.beyond3d.com/threads/just-wondering-about-lighting-on-ps2.23413/)
- Engine-advice thread by Beyond3D poster corysama (posted 13 Nov 2020, written as advice to someone building a new PS2 engine; the poster's own credits were not verified): "Lightmapping - 2 sets of UVs. Unfortunately, the GS can only do monochrome multiplication." — [Beyond3D, "Handing out free advice..."](https://forum.beyond3d.com/threads/handing-out-free-advice-for-everyone-making-their-own-playstation-2-game-engines.62122/)
- Same post: "Blending - Environments geo needs to mix textures to hide tiling. Investigate combining vertex and texture alpha. Optionally needs a lightmap pass in addition." — [Beyond3D, "Handing out free advice..."](https://forum.beyond3d.com/threads/handing-out-free-advice-for-everyone-making-their-own-playstation-2-game-engines.62122/)
- Same post: "The weakness of the GS is that it can only read 1 texture and it has a very limited blend equation. So, you can only do [math] linearly in a equation like (((A op B) op C) op D)"; multipass "is a necessity on the GS because you are required to do multipass rendering to do any interesting shading". — [Beyond3D, "Handing out free advice..."](https://forum.beyond3d.com/threads/handing-out-free-advice-for-everyone-making-their-own-playstation-2-game-engines.62122/)
- Same post, on shadows (search excerpt, near-verbatim, not checked against the page): the best you can do is subtract, but "subtracting colors looks unnatural. So usually you subtract 255 to slam the shadow to full black". — [Beyond3D, "Handing out free advice..."](https://forum.beyond3d.com/threads/handing-out-free-advice-for-everyone-making-their-own-playstation-2-game-engines.62122/)
- Beyond3D, "Questions about PS2": the PS2 "could only read from a single texture sample per pass", so everything was multipass by definition; destination alpha "was used quite a bit on the PS2", e.g. as a stored mask so only windows receive reflections. — [Beyond3D, "Questions about PS2", page 27](https://forum.beyond3d.com/threads/questions-about-ps2.57768/page-27)
- Precedent for the positive/negative split: Mark Breugelmans (2002) computed signed products on the GS with two palettes, one per sign, in four passes: "NMpos · TLpos + NMneg · TLneg − NMneg · TLpos − NMpos · TLneg". — cited in [Mikkelsen, "DOT3 Normal Mapping on the PS2"](https://mmikk.github.io/papers3d/ps2_normalmapping.pdf)
- Light accumulation buffer design (IO Interactive, 2004): render ambient into a 32-bit LAB, add each light, render diffuse textures unlit, then "Multiply the buffer (unsigned) of the diffuse layer with the LAB". — [Mikkelsen](https://mmikk.github.io/papers3d/ps2_normalmapping.pdf)
- Dr Henry Fortuna's PS2 Linux tutorials cover 2D texture mapping with alpha blending, palettised textures, vertex lighting and many lit textured cubes; no multitexture or lightmap tutorial turned up in the search (the tutorial index itself was not read page by page). — [ps2-edu: 2D texture mapping](https://ps2-edu.tensioncore.com/old/tex2d/tex2d.html); [ps2-edu: palettised textures](https://ps2-edu.tensioncore.com/old/palt/palt.html); [ps2-edu: lighting 1](https://ps2-edu.tensioncore.com/light1/light1.html); [ps2-edu: lighting 3](https://ps2-edu.tensioncore.com/lights3/lights3.html); [ps2-edu: many](https://ps2-edu.tensioncore.com/many/many.html)
- Homebrew, not a shipped game (author's README, not independently checked): a Quake II PS2 port packs BSP light samples "into 256x256 atlases at load time" with "a second UV set on the vertices". Because "the GS blend unit computes `(A - B) * C + D` where `C` is a scalar alpha and never a second colour", each luxel is split: atlases "are alpha-only and carry the luxel's *intensity*, multiplied in per pixel, while its chroma rides in an EE-RAM mirror sampled per vertex and folded into the vertex colour the wall texture is modulated by". — [glampert/quake2-ps2 README](https://github.com/glampert/quake2-ps2)
- Homebrew Quake PS2 port: the world draws "in its passes: textures, then the lightmaps, then the fullbright texels"; dynamic lights rebuild the lightmaps they reach. — [glampert/quake-ps2 README](https://github.com/glampert/quake-ps2)

### Inferences
- Three families of workaround are attested: (1) greyscale light in texture alpha applied as `Cd*As`; (2) subtraction of a preprocessed texture from the frame buffer; (3) per-channel passes with a write mask and a palette that routes one colour channel into alpha. Lightmaps on shipped games most plausibly used (1) or (2), since (3) costs three passes.
- "Intensity per pixel times chroma per vertex" (the homebrew Quake II split) is a fourth option that keeps one extra pass and coloured light; no shipped game was found documenting it.
- General PS2 fill rate made the extra pass affordable; the stated objections to lightmaps are blend quality and memory, not pixel cost.

### Gaps
- No GDC, SCEE/SCEA conference paper, Game Developer article or book chapter devoted to PS2 lightmapping was located. Game Programming Gems, ShaderX and Real-Time Rendering were not searched page by page.
- Robin Green's GDC 2001 procedural rendering talk and Breugelmans' 2002 bump-mapping paper were not read directly (Breugelmans is cited through Mikkelsen).
- Beyond3D quotations need checking against the live pages; poster identities other than MrWibble, Fafalada and corysama are unknown.

## Named descriptions: "dark maps", "inverse lightmaps", "subtractive lightmaps", "destination alpha lightmaps"

### Takeaway
Only one named description was found: RenderWare's PS2 lightmap toolkit says lightmaps "must be inverted to 'darkmaps'" and base textures preprocessed to carry luminance in alpha, in a two-pass algorithm. No non-RenderWare source uses "dark map", "inverse lightmap" or "subtractive lightmap" by name; the nearest descriptions are subtractive passes for shadows and bump effects.

### Cited Findings
- RenderWare `RtLtMapPS2` documentation (another researcher covers RenderWare in depth; listed here because it is the only use of the term found): a "proprietary two-pass algorithm used for lightmap rendering on PlayStation 2", presented as cheaper than four-pass approaches to full-colour lightmapping. — [RenderWare docs mirror: rtltmapps2](https://opendbo.github.io/OpenDBO-3rdParty/rwdocs/topics/group__rtltmapps2.html)
- "lightmaps must be inverted to 'darkmaps'", via `RtLtMapSkyLightMapMakeDarkMap` or `RtLtMapLightingSessionLightMapProcess`. — [rtltmapps2](https://opendbo.github.io/OpenDBO-3rdParty/rwdocs/topics/group__rtltmapps2.html)
- Base textures must be preprocessed (`RtLtMapSkyBaseTextureProcess` and related): a luminance value is computed per texel or per palette entry and stored in alpha. "base textures may not contain alpha - the pre-processing stage overwrites the alpha channel." "A full 8 bits of alpha are required", so 16-bit textures are converted to 32-bit. "Palettised textures are fully supported and alpha-masking will also work". — [rtltmapps2](https://opendbo.github.io/OpenDBO-3rdParty/rwdocs/topics/group__rtltmapps2.html)
- "Lightmap rendering performed with base textures which have not been pre-processed will tend to look 'dirty' or 'burned'." "At present, only the PlayStation 2 requires a luminance value to be present in the alpha channel of the base texture." — [rtltmapps2](https://opendbo.github.io/OpenDBO-3rdParty/rwdocs/topics/group__rtltmapps2.html)
- The page as read does not state the blend equation used for the darkmap pass. — [rtltmapps2](https://opendbo.github.io/OpenDBO-3rdParty/rwdocs/topics/group__rtltmapps2.html)
- Subtraction for shadows, unnamed: subtracting colours "looks unnatural. So usually you subtract 255 to slam the shadow to full black" (search excerpt). — [Beyond3D, "Handing out free advice..."](https://forum.beyond3d.com/threads/handing-out-free-advice-for-everyone-making-their-own-playstation-2-game-engines.62122/)
- Subtractive textured second pass in a shipped game, unnamed: Silent Hill 3's ground "uses a blend function that subtracts color from the frame buffer". — [ResetEra post by Murugo](https://www.resetera.com/threads/silent-hill-3-might-just-have-taken-the-best-ps2-graphics-crown-from-mgs3-imo-somewhat-lttp.709541/page-2)
- "Subtract" as a named engine blend mode with its register value: `PackALPHA(2,0,0,1,0)`. — [thug1src/thug, p_nxnewparticle.cpp](https://github.com/thug1src/thug/blob/HEAD/Code/Gfx/NGPS/p_nxnewparticle.cpp)
- Destination alpha as a light/shadow accumulator, unnamed: an extra pass over a light's volume "assuming a destination alpha buffer is available to accumulate the light and shadows". — [Beyond3D, "Just wondering about lighting on ps2"](https://forum.beyond3d.com/threads/just-wondering-about-lighting-on-ps2.23413/)
- Monochrome lightmap in alpha, unnamed: light-times-texture is possible in the blend only if "you use monochromatic lighting and encode the light value in the alpha". — [Beyond3D, "Just wondering about lighting on ps2"](https://forum.beyond3d.com/threads/just-wondering-about-lighting-on-ps2.23413/)

### Inferences
- The RenderWare description matches the claim under test (lightmaps preprocessed so a subtractive blend approximates the multiply): a darkmap is 1 - lightmap, and base luminance stored in alpha lets the second pass subtract darkmap scaled by a per-pixel grey value. A plausible GS setup is pass 1 writing base RGB plus luminance to frame-buffer alpha, pass 2 with A = 0, B = Cs, C = Ad, D = Cd, giving Cd - dark*lum. That equals base*light exactly for grey texels and approximately for coloured ones, which would explain the "dirty" or "burned" look when alpha holds no luminance. The register choice is my reconstruction; the page does not state it.
- Outside RenderWare, the term "dark map" does not appear to have been in general use; developers describe the same operation as "subtract" or as shadow passes.

### Gaps
- No source uses "inverse lightmap", "subtractive lightmap" or "destination alpha lightmap" as a name.
- The original statement by the "experienced PS2 developer" about preprocessing lightmaps for a subtractive blend was not located as a quotable text outside the RenderWare documentation.
- The RenderWare darkmap blend equation should be confirmed from the RenderWare researcher's sources or a GS dump of a RenderWare PS2 title.
