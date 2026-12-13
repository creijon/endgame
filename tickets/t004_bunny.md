[t004] Bunny

### Goal

The Stanford bunny, lit with a single directional light, viewed with an orbit camera.

Demonstrates: Pre-processing an OBJ file into memory-ready format.  Rendering multiple packets.  Basic phong lighting on VU1.

### Status

In progress: the mesh conditioning plugin for Godot is written and tested on the host (2026-12-13). The sample itself is not started, so no `.vum` file has yet been through a real VIF1 and VU1.

### Related

- [t001] Spinning Cube: the framework and the four-vertex VU1 loop this builds on; its vertex-format decision (groups of four, swizzled positions, packets padded to multiples of four) applies to the pre-processed mesh.
- [t003] Textured Cube: the other sample that pre-processes an asset into memory-ready format.

### Claude

**Done (2026-12-13), uncommitted until reviewed: the mesh conditioning plugin**

- **The bunny file.** What had been put at `tools/godot/assets/models/stanford-bunny.obj` was GitHub's web page for the file (369,961 bytes of HTML; the site does not display files that large), not the model. I replaced it with the raw file from the same repository, alecjacobson/common-3d-test-models (2,408,417 bytes, sha256 `1eb35d1e21ce99e5ce911353b6be278990713448dd9e8f5c9387f9de39b32205`): Stanford's `bun_zipper`, 35,947 vertices of which the faces use 34,834, 69,451 triangles, positions only (no normals, texture coordinates or colours), one connected, consistently wound surface with 223 open edges (the holes in the base).
- **Plugin** `tools/godot/addons/endgame/`:
  - `VuMeshExport.cs`: a `[GlobalClass]` resource, one `.tres` beside each model. The inspector shows the mesh, the packet size, and under **Vertex Attributes** five check boxes: Position, ticked and read-only, then Normal, Tex Coord 0, Tex Coord 1 and Vertex Color. `assets/models/stanford-bunny.tres` ticks Normal and sets 128 vertices a packet.
  - `Vu/VuMeshEncoder.cs`, `Vu/TriangleStripper.cs`, `Vu/VuMeshFormat.cs`, `Vu/VuMeshSource.cs`: the encoder in plain C# with no Godot types. It joins vertices that are the same in every exported attribute, covers the triangles with strips, packs the strips into packets of whole groups of four vertices, checks that the packets draw exactly the mesh's triangles with their winding, and writes the file.
  - `AssetExporter.cs`: one pass over `res://assets` now exports textures and meshes (`ExportAll`), reads a Godot `Mesh` into the encoder's arrays, and stops with a message when a resource cannot be loaded or two would be written under one name. Before, a resource that failed to load was skipped without a word.
  - `ExportCli.cs`: `export` covers meshes; new `encode-mesh MESH -o out.vum [--normal] [--texcoord0] [--texcoord1] [--color] [--packet-vertices N]`, where MESH is a mesh in the project, a mesh `.tres`, or a `.json` file of plain arrays (how the tests feed the encoder).
- **The `.vum` format**, documented at the top of `framework/include/ps2/mesh.h`, which also reads the header (`VuMeshHeader`, `VuMesh`): an 80-byte header (attributes, group and packet sizes, counts, bounding box and sphere) and a DMA chain for VIF1 with no addresses in it (`cnt` tags, then `ret`), to be drawn with one `call` tag. For each packet the chain has `[MSCNT][ITOP n][NOP][UNPACK V4-32 to TOPS]` and the vertices, the MSCNT running the microprogram on the packet before while the VIF fills the other buffer; a last MSCNT runs the last packet. In VU memory a group of four vertices is `[x×4][y×4][z×4][kick×4]`, then `[nx×4][ny×4][nz×4]`, then `[s×4][t×4]` for each set of texture coordinates, then `(r g b a)` per vertex as integers, for whichever attributes are ticked: 4 to 15 qwords a group.
- **Triangle strips with ADC.** Each vertex has a kick word: 0 to draw, `0x47008000` not to (bit 15, ADC, is set both as an integer and after FTOI0). A new strip costs two undrawn vertices and a strip changing direction costs one, so the whole mesh is strips with no degenerate triangles. Winding goes by a vertex's place in its packet, even or odd, which is constant per lane of a group of four.
- **The bunny exported**: 69,451 triangles and 34,834 vertices with normals become 83,955 strip vertices, 1.21 a triangle, in 1,181 strips and 657 packets of up to 128 (224 qwords each); the file is 2,364,784 bytes, a chain of 147,794 qwords in three DMA packets. Of the 14,504 vertices that draw nothing, 10,974 are turns, 2,362 start strips and 1,168 carry a strip over a packet's end. The export takes half a second.
- **Build**: `make assets` builds the plugin, has Godot import the project (`godot --headless --import`, 3 s, redone when an asset changes), then exports. Checked from a copy of the project without Godot's cache, as a fresh clone has it: same files, 6 s.
- **Tests**, all run by `make test`:
  - `tests/vum.py`: a reader written from the format's description, sharing nothing with the exporter. It walks the DMA chain, runs the VIFcodes through a small model of VIF1 (STCYCL, ITOP, UNPACK, MSCNT, the double buffer's TOPS and TOP) and takes each packet out of VU memory as the microprogram would find it.
  - `tests/test_godot_mesh.py`, 15 tests through the command line: a one-triangle file byte for byte; a group with every attribute word for word; every choice of attributes; colours to GS bytes; welding following the ticked attributes; degenerate triangles; packet cutting and the carried-over vertices; winding at odd and even places; a fan (turns); random triangle soups with non-manifold edges and duplicates; a packet longer than one UNPACK; buffers anywhere in VU memory; one of Godot's own meshes with normals and both UV sets; the error messages; and the project's bunny against the OBJ: every triangle once, turned over (Godot's front faces are clockwise), each vertex with its own unit normal, the bounds.
  - `tests/test_encoders.cpp`: 32 more checks, a whole one-triangle `.vum` built with the framework's own VIF and DMA encoders and read through `mesh.h`.
  - To see that the tests can fail, I broke the exporter twice on purpose (normals written to the neighbouring lane; every triangle mirrored, self-check included): 3 and 11 of the tests failed.
- **Checked by hand**: the inspector in the editor (`docs/images/t004_godot_inspector.png`, taken from a scratch copy of the project), the Tools menu export there (same bytes as the build's), and a small OBJ with vertex colours, texture coordinates and two materials (colours and flipped V come through, the two surfaces become one strip, with a warning).

**Not done, and not verified**

- **The sample**: no VU1 program, no lighting, no camera, no way yet for the Conductor to `call` a mesh inside a frame. I took the request to be the plugin.
- **No `.vum` has run on a PS2 or on PCSX2.** The DMA tags and VIFcodes are checked against the manuals by `tests/vum.py`, which is my reading of them twice over, not the hardware. New here compared with what s01 and s03 already run: `call`/`ret`, ITOP, MSCNT and a microprogram that stops and is continued.

**Decisions** (mine, for review)

- **The source is a Godot `Mesh`**, not a parser of my own for OBJ. Any model Godot can import will do, and "tex coord 0", "tex coord 1" and "vertex color" are Godot's UV, UV2 and vertex colour. The price is the import step in the build. What Godot does to an OBJ on the way in: it turns the triangles over (its front faces are clockwise), flips V, drops unused vertices, and makes smooth normals when the file has none. Normals come back from it a hair out (about 1.5e-5), because it keeps them in two 16-bit numbers.
- **`force_disable_mesh_compression=true`** in the bunny's import settings, so positions are the OBJ's exactly. By default Godot keeps positions in 16 bits across the bounding box: with it on, every one of the bunny's positions came back changed, by up to 2.4e-6 (the bunny is 0.156 across).
- **The file is a DMA chain to `call`**, with the microprogram driven by MSCNT and the vertex count passed in ITOP. What it asks of the renderer is written in `mesh.h`: BASE and OFFSET set, the microprogram started once and left waiting, two output buffers.
- **Normals and texture coordinates are swizzled like positions**, `[s0 s1 s2 s3][t0 t1 t2 t3]` for each set (user, 2026-12-13, on review). I had first written each set as `(s t 1 0)`, a qword a vertex, copied from s03's cube table, where the 1 is there for one `mul` by Q to make `(s/w, t/w, 1/w)`. That put two constants in the file, the DMA stream and VU memory for every two numbers. The 1 is the microprogram's to keep: in a register set once before the loop, as the clipping talk's loop on p.16 does with `lq.xy` and `mulq.xyz`. Measured with `openvcl --cost` on scratch variants of the s03 loop, not run: 66 cycles a group of four with a qword a vertex, 68 with the swizzled pair at the best source order I found (68 to 81 over twenty orders and three ways of taking the lanes apart: broadcast adds in the upper slots, MOVE and MR32 in the lower, and a mix). Taking the lanes apart is two instructions a vertex, `add.x st, vf00, ss[lane]` and `add.y st, vf00, ts[lane]`; as I read the best schedule, the two cycles are the first vertex's pair, which has to come before its multiply by Q and so lands among the transforms, where every upper slot was already taken, while the other six fill slots that were idle. Against that a set takes 2 qwords a group in place of 4. s03's own cube table still has `(s t 1 0)`; I did not touch it.
- **Colours are one `(r g b a)` qword a vertex**, already GS integers (alpha 1.0 is 0x80). Nothing in them is constant and swizzled they would take the same four qwords, so I left them as they were; for review with the rest.
- **Welding by ticked attributes**: unticking normals on a hard-edged mesh lets strips cross its edges.
- **Packet size is per resource** (default 64). 128 for the bunny: 224 qwords of input and 257 of output, twice each, fit in VU1's 1024.
- **All surfaces of a mesh are exported as one**; materials are not exported.
- **An inspector category, not a group**, for the check boxes: Godot folds groups until they are clicked.
- **The strip finder is the simple one** (SGI's method: go to the neighbour with the fewest unused neighbours, avoid turns on ties). I tried weighting turns against strip starts and looking several steps ahead: 1.7% fewer vertices on the bunny at best, and worse on two other meshes, so I left them out.
- **Every UNPACK is V4-32**: nothing is compressed yet.

**Left for later**

- The sample and the first run on VIF1 and VU1, as above; then hardware.
- Smaller files: V4-8 for colours, V4-16 with a scale for positions and texture coordinates.
- Better strips: joining strips end to end, filling packet ends with short strips. A few per cent.
- Per-surface export with materials, which s07's scene will want.
- A test in the suite for vertex colours read from a Godot mesh (it needs a model file in the project; the colour encoding itself is tested through JSON).
