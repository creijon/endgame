# Endgame

__Playstation 2™ Development Environment__

This is a ground-up implementation of a game engine for the PlayStation 2.

Based on the architecture of Spock: https://github.com/creijon/spock

Godot is used as an editor and asset toolchain (hence the name "Endgame", another famous Beckett play).


<img src="images/t005_chessboard.png" style="zoom:50%;" />

Chess scene laid out in Godot: 33 drawables of 7 meshes, 33,392 triangles. Phong lighting on the pieces. Culled per mesh on the EE, clipped on VU1.


## Project Goal

The initial idea for this was an experiment: point Claude at the official PS2 technical manuals, instruct it to do a deep analysis of them and map the hardware to the timespan-centric design from Spock.   All the manuals are publicly available.

It did an excellent job and I think the code structure is well suited to the PS2.  I had a suspicion it might be, since while I was writing Spock I was frequently reminded of the complex architecture of the PS2 with its multiple DMA paths and VU processors.

I worked on a number of PS2 games back in the early 2000's and I'm trying to build on what I remember from that time but update it with the intervening twenty years of software engineering practices.  It isn't intended to be a cross-platform engine at all; the idiosyncrasies of the PS2 mean that it is better to have a design solely focused on getting the most out of it.

The current goal of this framework is to help make the PS2 more understandable without hiding the implementation details.  To that end it uses the hardware registers directly, without any third-party library dependencies.  You can use it as a learning tool or as a starting point to build your PS2 games.

The development process will follow a similar strategy to Spock; build functionality through individual self-contained sample apps.  Each sample is used to bring up a particular feature set and evolve the code architecture to be more powerful and flexible.

I will use this to develop a full game, but that will come after the first dozen or so sample apps have been finished.


## Features

TBD

## Samples

| Sample            | Description                                                  | Demonstrates                                                 | Status |
| ----------------- | ------------------------------------------------------------ | ------------------------------------------------------------ | ------ |
| s01_cube          | A spinning gouraud-shaded cube.                              | Use of framework, PATH3 (EE) and PATH1 (VU1) rendering, basic VU0 math, efficent arrangement of vertex data, VU1 coding in VCL and directly in vsm. | Done   |
| s02_clipping      | A large checkerboard plane made up of yellow and green quads.  Camera moves over it under player control.  No collisions. | Clipping of individual triangles in a model on the VU1. Controller input.  Separate controller and camera classes. | Done   |
| s03_textured_cube | A spinning textured cube.                                    | Pre-processing a PNG file into memory-ready format.  Uploading textures to GS over PATH2 and PATH3. | Done   |
| s04_bunny         | The Stanford Bunny, lit with a single directional light, viewed with an orbit camera. | Pre-processing an OBJ file into memory-ready format.  Rendering multiple packets.  Basic phong lighting on VU1. | Done   |
| s05_chessboard    | A chess set at the start of a game, laid out in Godot: the board and 32 pieces in two colors.  Camera moves round it under player control. | JSON serialisation, scene graph, materials, scene exported from Godot into a custom format. | Done   |
| s12_water         | A square of water under a sunset sky, the size of s02's board.  Camera moves over it under player control. | Geometry made on VU1 from two qwords a strip: Gerstner waves, a sky reflected by paraboloid mapping with projective texture coordinates, approximate Fresnel. | To review |

## AI Use

I have used Claude Fable extensively in the development of this codebase.  By giving it the whole corpus of technical manuals to process it has built up a very detailed model of how the PS2 works which can be used for asking technical questions and trying experiments.  I think this is invaluable, since there aren't many publicly available examples of good code to refer to.

My focus has been:

- Design the code architecture, following from my work on Spock.
- Break down the project develop stages into self-contained samples.  These are critical as a set of references for developers.
- Define the asset conditioning tools in Godot, but allow Claude to write them.
- Working through the use of VCL.  Claude initially wrote the VU1 code directly as vsm but I want it to be human readable so I directed it to use VCL.  My early experiments show that Claude can produce extremely efficient vsm code, so I might do that as a final optimisation.  That is really exciting, since I remember the countless hours spent trying to squeeze the last few cycles out of the VU1 in order to ship games.
- Identify key optimisations, such as the swizzling of vertex data.  Data-centric design will also be a significant focus.

I think this approach makes sense; I want to produce something useful here and if I spent all my time optimising VU1 code and DMA packets it wouldn't be possible.

Once more of the fundamentals are in place I will add clean APIs mesh representation, animation etc.  These will be easier for humans to use directly.

## Architecture

From my experience, this codebase will very quickly grow to be quite large.  So from the start I have broken it up into libraries, some of these will just be placeholder until the functionality is ready.  All the libraries start with the prefix eg for "Endgame":

| Library    | Namespace      | Contains                                                     | Depends on        |
| ---------- | -------------- | ------------------------------------------------------------ | ----------------- |
| egCore     | `eg`           | debug, custom memory allocator, maths                        |                   |
| egGeo      | `eg::geo`      | geometric types: sphere, capsule etc                         | egCore            |
| egIO       | `eg::io`       | files read by name: linked into the ELF for now, from disc (image) later | egCore            |
| egInput    | `eg::input`    | controllers                                                  | egCore            |
| egGraphics | `eg::graphics` | direct rendering code, management of VU1, GS, dma packets, shaders, materials, dispatch lists | egCore            |
| egAudio    | `eg::audio`    | audio playback                                               | egCore            |
| egAnim     | `eg::anim`     | animation                                                    | egCore egGraphics |
| egDynamics | `eg::dynamics` | collision detection, physics, camera controllers             | egCore egInput    |
| egScene    | `eg::scene`    | the scene graph structure.  To avoid creating dependencies, the node subtypes will live in the relevant libraries. | egCore egGeo egIO |
| egApp      | `eg::app`      | application startup and management: the frame loop, the scene and its tables, the camera, the cull.  This will be a thin library but will have dependencies to all others | all               |

The include paths will follow the pattern: `core/include/core/math.h`  `graphics/include/graphics/renderer.h`

The main classes of a running application, and who owns what.  `App` is egApp's, `Scene` egScene's, `Files` egIO's and the rest egGraphics'.  An application derives from `App` and `Renderer`.

```mermaid
classDiagram
    direction TB

    class App {
        <<abstract>>
        +run(maxFrames)
        #createRenderer(foundry, presenter)* Renderer
        #update()
        #loadScene(file)
        -cull()
    }
    class Files {
        <<abstract>>
        +read(name)
    }
    class Scene {
        +load(text, resolver)
        +staticNodes()
    }
    class Camera {
        +view()
        +projection()
    }
    class Shader {
        <<abstract>>
        +upload()
        +draws(mesh)*
        +begin(frame, view, lighting)*
        +bindMaterial(frame, material)
        +draw(frame, transform, mesh, clipped)*
    }
    class Material {
        +shader()
        +chain()
    }
    class DispatchList {
        +add(transform, content, flags)
        +render(frame, view, lighting, materials, meshes)
    }
    class Foundry {
        +memory() MemoryManager
        +sendGS(packet, path)
        +sendChain(chain, path)
        +uploadVU1Program(begin, end)
    }
    class MemoryManager {
        +allocateSurface(extent, psm) SurfacePtr
        +allocateTexture(pages, clut) TextureMemory
        +collect()
    }
    class Surface {
        +frame()
        +zbuf(masked)
        +dispfb()
        +tex0(tfx, tcc)
    }
    class TextureMemory {
        +tbp()
        +cbp()
    }
    class Presenter {
        +backBuffer() Surface
        +frontBuffer() Surface
        +depthBuffer() Surface
        +presentPending()
    }
    class Conductor {
        +renderFrame()
    }
    class Renderer {
        <<abstract>>
        +setTables(materials, meshes)
        +setView(view, lighting)
        +dispatchList(index) DispatchList
        +recordFrame(frame)
        #prepare(frame)
        #render(frame)*
        #drawLists(frame)
    }
    class FrameStatePool {
        +acquireFrame() FrameStateGuard
    }
    class FrameState {
        +packet() Packet
        +call(chain)
    }
    class Texture {
        +tex0()
        +upload(foundry, path)
    }
    class Mesh {
        +chain()
    }

    App *-- Foundry
    App *-- Presenter
    App *-- Files
    App *-- Scene
    App *-- "*" Mesh
    App *-- "*" Shader
    App *-- "*" Material
    App *-- Camera
    App *-- Conductor
    App ..> DispatchList : culls into
    Mesh --> Files : its bytes
    Material --> Shader
    Foundry *-- MemoryManager
    MemoryManager *-- Surface
    MemoryManager ..> TextureMemory
    Presenter --> Foundry
    Presenter o-- Surface : back, front, depth
    Conductor --> Foundry
    Conductor --> Presenter
    Conductor *-- Renderer
    Conductor *-- FrameStatePool
    FrameStatePool *-- "2" FrameState
    Renderer --> Foundry
    Renderer ..> FrameState : records into
    Renderer *-- "16" DispatchList
    Renderer o-- Material : tables
    Renderer o-- Mesh : tables
    DispatchList ..> Shader : uploads, draws with
    Texture *-- TextureMemory
    Texture ..> Foundry : uploads through
    FrameState ..> Mesh : calls its chain
```

- Filled diamond: owns.  Open diamond: holds what another class allocated.
- Arrow: keeps a reference.  Dashed arrow: uses.
- Not shown: the camera controllers, and `View` and `Lighting`, the values the App gives the renderer each frame.

### The Frame

- `update()`: the application moves the camera and the dynamic scene.
- The cull, in `App`:
  - each visible drawable goes into the dispatch list of each bit of its dispatch mask, as its `Transform` and a content word: material << 16 | mesh;
  - the static nodes are one pass along an array; the dynamic tree is walked, and on into the prefab of each instance in it, whose material, if it has one, replaces its drawables' own;
  - then the renderer gets a `View` (view and projection matrices, the camera's transform, the surface) and the `Lighting`. It never sees the `Camera`.
- `renderFrame()`, in `Conductor`: the `Renderer` records the frame, and its `drawLists()` sorts each list by content word and draws it:
  - a change of shader uploads its microprograms: nothing stays in VU1 memory from one frame to the next;
  - a change of material calls its chain of constants;
  - each drawable sends its constants and calls its mesh's chain.
- The lists are emptied once the frame is recorded: the constants are in the frame's packet by then.
- The scene and its tables are the App's and outlive the renderer. Shaders and the camera are to become part of the scene (t005).
- `App::loadScene()` reads a `.esc` and each mesh it names, `<name>.ems`, from the App's `Files`, and makes each material the file holds with the shader in the slot it names: the application sets its shaders first.
- s01 and s03 use the `Renderer` directly: they show the GIF path and data kept in VU1 memory, which the dispatch lists do not do.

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

builds the libraries in `endgame/` (`libegcore.a`, `libeggraphics.a` and the rest, see t100), exports the assets from the Godot project (`make assets` does that step alone) and then builds the samples. The build is out of tree, in `../build/endgame/{endgame,assets,samples,tests}` next to the checkout; `make BUILD_ROOT=/some/dir` puts it elsewhere. The sample ELFs land in `../build/endgame/samples/`:

| ELF                  | Built from                                                   |
| -------------------- | ------------------------------------------------------------ |
| s01_cube.elf         | `samples/src/s01_cube.cpp` with the EE transforming, PATH3   |
| s01_cube_vu1.elf     | the same file with VU1 transforming, running `samples/src/s01_cube_vu1.vcl` (openvcl schedules it into a vsm in the build directory, dvp-as assembles that) |
| s01_cube_vu1_hand.elf | the same again, running the hand-scheduled `samples/src/s01_cube_vu1_hand.vsm` |
| s02_clipping.elf     | `samples/src/s02_clipping.cpp`: a camera flown with the controller over a checkerboard that VU1 draws over PATH1, running `samples/src/s02_clipping_vu1.vcl`, which leaves out the triangles outside the guard band and cuts the ones across the near plane into fans; a one-node scene of `tools/checkerboard.py`'s board, exported by the Godot project and embedded in the ELF as files |
| s03_textured_cube.elf | `samples/src/s03_textured_cube.cpp` with the EE transforming, PATH3; the texture is uploaded over PATH3 |
| s03_textured_cube_vu1.elf | the same file with VU1 transforming, running `samples/src/s03_textured_cube_vu1.vcl`; the texture is uploaded over PATH2 |
| s04_bunny.elf        | `samples/src/s04_bunny.cpp`: VU1 transforms and lights the bunny over PATH1, running `samples/src/s04_bunny_vu1.vcl` on each packet of the mesh; a one-node scene, exported by the Godot project and embedded in the ELF as files |
| s05_chessboard.elf   | `samples/src/s05_chessboard.cpp`: the chess scene, loaded as an `eg::scene::Scene` and flown round with s02's camera; the board is drawn by s02's microprogram and the pieces by `samples/src/s05_chessboard_vu1.vcl`, which lights them as s04's does and leaves out every triangle that is not wholly inside the GS's coordinate range; the scene and its seven meshes are the Godot project's export, embedded in the ELF as files |
| s12_water.elf        | `samples/src/s12_water.cpp`: 64 by 64 units of water in 16 chunks, flown over with s02's camera; the EE sends two qwords a strip and `samples/src/s12_water_vu1.vcl` makes the vertices: four Gerstner waves, the view reflected in each normal and looked up in a paraboloid map of the sky (`tools/godot/assets/textures/sky.png`, exported as `sky.etx` and embedded), faded to black by an approximate Fresnel term |

`make MAX_FRAMES=600` builds samples that stop after 600 frames, for emulator runs that end by themselves (`CUBE_MAX_FRAMES=600` does it for the cubes alone). `make clean` removes the build directory.

### Display Configuration

The samples take their display settings from `samples/config/app.json` (t102), which is embedded in each ELF and read at startup:

```json
{
    "display": {
        "standard": "pal",
        "width": 640,
        "depthBits": 32
    }
}
```

- `standard`: `"pal"` (512 lines, 50 Hz) or `"ntsc"` (480 lines, 60 Hz).
- `width`: 640 or 512 pixels, for the back, front and Z buffers alike.
- `depthBits`: 32 or 16, for the Z buffer.
- A key left out keeps the value shown above.
- `make CONFIG=/path/to/other.json` builds the samples with another file.

GS memory is handed out by the Foundry's `MemoryManager` (`endgame/graphics/include/graphics/memory_manager.h`):

- The display's buffers come from the top: a 32-bit back buffer, a 16-bit front buffer, then the Z buffer.
- Textures go from the first page up, placed when they are loaded. A CLUT takes one of eight places in a page under the buffers.
- Off-screen surfaces take pages under the Z buffer and hand them back for textures when they are done.
- A frame is drawn into the back buffer and copied, dithered, to the front buffer after the next vertical sync.

In 8 KB pages, of which the GS has 512:

| Buffers | Back | Front | Z at 32 bits (16) | Left for textures |
| ------- | ---- | ----- | ----------------- | ----------------- |
| 640x512 | 160  | 80    | 160 (80)          | 112 (192)         |
| 640x480 | 150  | 80    | 150 (80)          | 132 (202)         |
| 512x512 | 128  | 64    | 128 (64)          | 192 (256)         |
| 512x480 | 120  | 64    | 120 (64)          | 208 (264)         |

## Assets

The intention is to use the Godot game engine as a full scene editor and asset conditioning tool.  Textures, meshes, animation data and audio samples are added to a Godot project and custom editor plugins are used to configure and process them into memory-ready assets that can either be included in the PS2 elf files or streamed in off disc.  There isn't any plan to do code generation from Godot, for simplicity and efficiency I will keep the game logic in native C++.

Exported files use `e**` extensions:

| Extension | Holds |
| --- | --- |
| `.etx` | texture |
| `.ems` | mesh |
| `.esc` | scene |
| `,emt` | material |
| `.eau` | audio |
| `.ean` | animation |

Currently I just support textures, meshes and scenes:

#### Textures

Textures have an `EgTextureExport` a metadata resource beside them that defines:

- source file
- width and height to resample it to: 8, 16, 32, 64, 128 or 256 texels each, or the source's own
- GS storage mode (PSMCT32, PSMCT24, PSMCT16, PSMT8 or PSMT4)
- color reduction
- dithering

![The EgTextureExport resource in Godot's inspector](images/t003_godot_inspector.png)

The export writes one `.etx` file per resource: a small header, then the texels and the CLUT (if it has one) as GS image data.  The file does not say where in GS memory the texture goes: that is decided when it is loaded.  The upload works over PATH3 or PATH2.

#### Meshes

Meshes have an `EgMeshExport` metadata resource next to them.  The inspector shows the mesh, the most vertices a VU1 packet may hold and under **Vertex Attributes** a set of check boxes to select which attributes to export:

- position (always exported)
- normal
- ST0
- ST1
- color

![The EgMeshExport resource in Godot's inspector](images/t004_godot_inspector.png)

The export writes one `.ems` file per resource: a header, then a DMA chain for VIF1 that unpacks the mesh into VU1 memory a packet at a time and runs the microprogram on each.  This allows the whole mesh to be rendered with one `call` tag.

The mesh is exported as triangle strips, with the vertices laid out in groups of four and swizzled positions, normals and ST attributes that the VU1 loops work on. 

`endgame/graphics/include/graphics/mesh.h` describes the file in full and reads its header.

#### Scenes

Scenes have an `EgSceneExport` metadata resource next to them: the scene, and whether the nodes' names go into the file.  The export writes one `.esc` file per resource: the JSON text of t005, with its static, dynamic and prefab trees, which `eg::scene::Scene` loads.

- A node is static unless it is in the Godot group `dynamic`.  A dynamic node moves to the dynamic tree with everything under it, and keeps its place in the world.
- A scene instanced in the scene is a prefab: exported once, named after its file, and each node that instances it is an `instance`.  With **Editable Children** ticked its nodes are exported in place instead.
- A `MeshInstance3D` is a `drawable`.  Its mesh is named by the `EgMeshExport` resource that exports it (`cow.tres` gives `cow`), and its render layers 1 to 16 are the dispatch mask.
- A drawable's material is the `EgMaterial` Godot draws it with (Material Override, Surface Material Override or the mesh's own).  The materials a scene uses are written into its `.esc`, named by their Resource Name or their file.
- A prefab whose root is an `EgPrefab` node has a **Material** on each node that instances it: set, it replaces the material of every drawable of the prefab, for that instance.  The engine puts a static instance's prefab nodes in its place when the file loads, and walks into a dynamic one's each frame.
- Any other node is `empty`.  One that is not a plain `Node3D` and has nothing under it (a camera, a light) is left out.
- A node that is not visible is `hidden`.
- The export stops, naming the node, for what the engine cannot hold: a scale that differs between axes, a skew, a mirror image, a tree over 32 levels deep, a mesh with no `EgMeshExport`, a drawable with no `EgMaterial`, a material whose shader reads a vertex attribute its mesh is exported without.

`tools/godot/assets/scenes/paddock.tscn` is the example: four instances of `cow.tscn` on the checkerboard, and a dynamic bunny.

`tools/godot/assets/scenes/chess.tscn` is the scene s05_chessboard draws: the board and 32 pieces in three materials (`tools/godot/assets/materials`).  The pawns are instances of `pawn.tscn`, a white pawn under an `EgPrefab`: black's have its Material set, and the two on the e file are dynamic.

`clipping.tscn` and `bunny.tscn` are s02_clipping's and s04_bunny's: one drawable each.

#### Coordinate System

Endgame uses a right-handed Z-up coordinate system, like Blender:

- x; right
- y: forward
- z: up

This was chosen because the primary movement in most games is on the horizontal plane and by representing this in the XY components you can simplify a lot of the AI and collision math.

However Godot is Y-up, so the exporters convert:

- engine `(x, y, z)` = Godot `(x, -z, y)`
- it is a quarter turn about x, not a mirror, so triangle winding is unchanged
- applied to mesh positions and normals (`.ems`) and to node positions and rotations (`.esc`); texture coordinates are untouched
- the numbers in Godot's inspector stay Godot's: a node at `(4, 0, -2.5)` there is at `(4, 2.5, 0)` in Endgame
- a camera's own space is unchanged: it looks along its -z with its +y on top

#### Exporting Assets

The export can run either directly from the editor or as part of the endgame build process:

- in the editor, **Project > Tools > Export PS2 assets**, which writes to the directory named by the `endgame/export/output_directory` project setting (`../build/endgame/assets` by default)
- headlessly, which is what `make assets` does after building the plugin with `dotnet build` and having Godot import the project (`godot --headless --path tools/godot --import`, which is what the editor does when it opens the project: a model cannot be loaded before Godot has imported it):

```bash
godot --headless --path tools/godot --script res://addons/endgame/ExportCli.cs -- export --out ../build/endgame/assets
godot --headless --path tools/godot --script res://addons/endgame/ExportCli.cs -- encode in.png -o out.etx --psm t4 --quantize popular
godot --headless --path tools/godot --script res://addons/endgame/ExportCli.cs -- encode-mesh res://assets/models/stanford-bunny.obj -o bunny.ems --normal --packet-vertices 128
godot --headless --path tools/godot --script res://addons/endgame/ExportCli.cs -- export-scene res://assets/scenes/paddock.tscn -o paddock.esc
```

`tools/png2gs.py` is the reference for the `.etx` format (its docstring describes the file) and the tool for looking inside one. Its `encode` takes the same flags as the line above (the Godot one also has `--width` and `--height`, which resample the image first); for direct-colour textures, and for indexed ones whose colours already fit the CLUT, the two write the same bytes.

```bash
tools/png2gs.py dump ../build/endgame/assets/uvmapping.etx
tools/png2gs.py decode ../build/endgame/assets/uvmapping.etx -o check.png
```

On the PS2 side `endgame/graphics/include/graphics/texture.h` reads the header, takes the texture's pages from the Foundry's `MemoryManager` and builds its upload and its TEX0, and `samples/src/s03_assets.S` shows how a sample embeds a file.

`samples/src/s05_assets.S` links a scene and its meshes into the ELF as files, with the macros in `endgame/io/include/io/embed.inc`; the App finds them by name through `eg::io::EmbeddedFiles`.

For meshes, `tests/vum.py` is the reader the tests use: it walks a `.ems` file's DMA chain and VIFcodes as the PS2 would. Run on a file, it prints the header and where the strip vertices go:

```bash
python3 tests/vum.py ../build/endgame/assets/stanford-bunny.ems
```

The bunny is the Stanford Bunny, from the Stanford Computer Graphics Laboratory's 3D Scanning Repository: the `bun_zipper` reconstruction, as the OBJ file in [common-3d-test-models](https://github.com/alecjacobson/common-3d-test-models).

## Tests

`make test` runs the host tests. It needs the host `g++` (C++20), the ps2sdk headers and Python 3 with Pillow; the Godot tests are skipped if no Godot is found.

- `tests/test_encoders.cpp`: register encoders against ps2sdk's macros, packet alignment, the `.etx` and `.ems` headers, GS memory (surfaces, texture pages and texture uploads), the maths behind each sample, a shader's upload chain, the order a dispatch list draws in, and the embedded file table.
- `tests/test_json.cpp`: nlohmann/json with exceptions off.
- `tests/test_scene.cpp`: the scene's three trees, loaded from JSON text.
- `tests/test_config.cpp`: the display configuration, loaded from JSON text.
- `tests/test_png2gs.py`: the texture tool against the GS manual.
- `tests/test_godot_export.py`: the Godot texture export against the Python tool.
- `tests/test_godot_mesh.py`: the Godot mesh export, read back with `tests/vum.py`.
- `tests/test_godot_scene.py`: the Godot scene export, loaded by `tests/esc_dump.cpp`, which is `eg::scene::Scene` as a command.

`make test-ee` builds ELFs to run on PCSX2 or a console. Each prints its result as its last line of console output.

- `ee_math.elf`: VU0 matrix code against the scalar version.
- `ee_json.elf`: the JSON test on the EE.
- `ee_scene.elf`: the scene test on the EE.
- `ee_bunny.elf`: s04's microprogram against a C++ model, `tests/bunny_model.h`.
- `ee_clipping.elf`: s02's microprogram against `tests/clipping_model.h`.
- `ee_chessboard.elf`: s05's microprogram against `tests/chessboard_model.h`.
- `ee_water.elf`: s12's microprogram against `tests/water_model.h`.

### Running

The samples have been run on PCSX2 2.8.2, the Linux AppImage, with a BIOS dumped from your own console placed in `~/.config/PCSX2/bios`. Load an ELF from System > Run ELF, or without the UI:

```bash
pcsx2 -batch -elf /path/to/build/endgame/samples/s01_cube_vu1.elf -logfile run.log
```

The samples print their set-up and a frame count every 300 frames, which PCSX2 only passes on with `EnableEEConsole = true` in `~/.config/PCSX2/inis/PCSX2.ini`. They run in PAL at 640x512 unless the display configuration says otherwise.

Running on a console (ps2link and `ps2client` come with the toolchain) has not been done yet.

### Microcode Reports

openvcl reports the scheduled cost of any vsm, which is how the cycle counts in t001 were measured:

```bash
openvcl --cost --cost-loop groupLoop=9 ../build/endgame/samples/s01_cube_vu1_prog.vsm
openvcl --cost --cost-loop group_loop=8 samples/src/s01_cube_vu1_hand.vsm
openvcl --cost --cost-loop groupLoop=9 ../build/endgame/samples/s03_textured_cube_vu1_prog.vsm
openvcl --cost --cost-loop groupLoop=32 ../build/endgame/samples/s04_bunny_vu1_prog.vsm
openvcl --cost --cost-loop groupLoop=24 ../build/endgame/samples/s02_clipping_vu1_prog.vsm
openvcl --cost --cost-loop groupLoop=32 ../build/endgame/samples/s05_chessboard_vu1_prog.vsm
openvcl --cost --cost-loop groupLoop=17 ../build/endgame/samples/s12_water_vu1_prog.vsm
```

The report counts a block from its label to the next label, so a loop with no label after it is charged on every pass for the words that follow it: 3 cycles a pass too many for the two cube programs written in VCL, whose tickets give the figures with that taken off, and nothing for the other four.

## Formatting

- `.clang-format` needs clang-format 20 or newer.
- A struct or class of a fixed size is marked `final`, as `Transform` and `Node` are.
