[t009] Sponza

### Goal

Render the Sponza test scene on the PS2, to show what the engine can do with a scene people know.

- The demonstration (user, 2026-12-16): an industry-standard test scene, exported from Godot, with high quality lighting, at 60 frames a second.
- Textures reduced and materials simplified to fit the machine.
- [t008] Lightmaps is an interim step before this.
- Bistro is a later goal, not this ticket: it is ten times the size and needs streaming.

### Scene

- Sponza, the Crytek version: about 262,000 triangles and 25 materials (from memory, to be checked against the file).
- Lit in Godot and baked to lightmaps, drawn as the sigma darkmaps of [t008] (user, 2026-12-16); one diffuse texture per draw; alpha test for the foliage and chains; no normal maps.

### Fit

Estimates, not measurements. From the bunny (83,955 strip vertices in 2.36 MB) and openvcl's cycle counts.

| Limit | Sponza needs | Have | Fits |
| --- | --- | --- | --- |
| Meshes and drawables | a few hundred | 65,536 of each | yes |
| Nodes | up to about 5,000, split for culling (320 KB) | bounded by memory | yes |
| Geometry memory | 12 to 20 MB | 32 MB main memory | yes, tight |
| Texture memory | under 1 MB at 128x128, 8-bit with mipmaps | about 256 KB today | no, see below |
| VU1 time at 60 Hz | about 300,000 vertices unculled, lightmapped ones sent twice | about 250,000 a frame | only with culling |
| Guard band | very large floor and wall triangles | edges up to 1.41 units in s02 | no, see below |

### Needed first

- **A 32-bit back buffer and a 16-bit front buffer** (user, 2026-12-16, with [t008]): the lightmaps need 8 bits of alpha in the buffer drawn to. At 640x512 this leaves 0.875 MB for textures with a 32-bit Z, or 1.5 MB with PSMZ16S; today's three 32-bit buffers leave 0.25 MB.
- **Large triangles.** Subdivide at export until every edge is inside the guard band's bound, or clip to the side planes as well as the near plane.
- **Scene graph and culling** ([t005]), **drawables** ([t006]), **dispatch lists** ([t007]).
- **Vertex colours through the pipeline**: the `.ems` attribute exists; a microprogram that uses colours with texture coordinates does not.
- **Textured, alpha-tested drawables** with palettes and mipmaps.
- **A Godot export of a whole scene**: meshes, textures, nodes, baked lighting.

### Open

- Which Sponza file, and its licence.
- Vertex compression (16-bit positions through VIF UNPACK) if geometry memory runs short.
- Texture size: at 256x256 the textures no longer all fit, and need uploading as they are used.
- A free camera with collision, or a tour.
- **Lightmap textures** (user, 2026-12-16; settled the same day as [t008]'s sigma darkmaps): Black on the PlayStation 2 used them, and a similar look would be ideal. Against baked vertex colours:
  - Lighting detail no longer depends on vertex density, so the large floors and walls need subdividing only for the guard band.
  - The `.ems` format already has a second set of texture coordinates (`st1`); Godot can bake lightmaps and unwrap that set.
  - The GS has one texture a pass, so a lightmapped surface is drawn twice and blended: see [t008] for the method (sigma-weighted darkmaps).
  - The method needs a 32-bit buffer to draw into: hence the 32-bit back and 16-bit front buffers under Needed first.
  - Costs: a second pass of fill and VU1 time for lightmapped draws, and lightmap pages in a 4 MB video memory that is already tight.

### Status

Not started. Written 2026-12-16 from the feasibility discussion.

### Related

- [t005] Scene, [t006] Drawables, [t007] Dispatch list, [t008] Lightmaps.
- [t002] Clipping: the guard band's bound and the near-plane clipper.
- [t004] Bunny: the mesh size and cost figures used above.

### Claude

- **60 frames a second** (user, 2026-12-16) means the NTSC mode, 640x448, which the Foundry already sets. The 640x512 figures above are PAL's.
  - Buffers at 640x448: back 140 pages, front 70, Z 140 as Z32 or Z24, leaving 162 pages, 1.27 MB, for textures; 1.81 MB with PSMZ16S.
  - VU1: about 4.9 million cycles a frame, against 5.9 million at 50 Hz.
  - A lightmapped surface is sent to the GS twice. Whether it is transformed twice depends on the microprogram: RenderWare's reads as one transform kicked twice ([t008]).
  - Nothing has been timed. PCSX2 as configured runs VU1 instantly, so it cannot say whether 60 holds: the first hardware run ([t101]) will.
