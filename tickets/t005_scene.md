[t005] Scene

### Goal

A simple scene with a collection of meshes duplicated in different colors.

JSON serialisation, scene graph, materials, scene exported from Godot into a custom format.

This is not intended to be a fully featured scene graph like you might have in Blender etc.  It has to be efficient for the restricted memory, limited compute and tiny data cache that the EE has.

### Design

**Scene:**

Each scene has three root nodes:

- Static: the world transforms of all nodes are baked down to world space, the bounding spheres enclose all children.  This happens at load time so the JSON file can be edited.
- Dynamic: world transforms are updated during traversal, bounding spheres are only the current node.  Nodes can be moved, added and removed from this subtree.  It makes sense to set a fixed budget for the size this can grow to.  The cull phase runs after the static scene but the results are inserted into the same dispatch lists.
- Prefab: collection of subtrees that are instanced into the Static and Dynamic trees.  I think even in Static tree the nodes will have to be traversed to get their world transforms and bounds.  Prefabs are immutable.

**Node:**

Very simple structure with:

- Transform - position, uniform scale, orientation.  (3 + 1 + 4 floats = 32 bytes)
- Bounds - sphere centre and radius.  (4 floats = 16 bytes)
- Relative index to first child and next sibling, 0 for none, which make moving things around cheap.  (8 bytes)
- Bitmask for dispatch list. (16 bits)
- Flags for hidden, deleted, etc. (8 bits)
- Type identifier: used to specialise the node into a drawable, instance or other custom node (8 bits)
- Content word: flexible storage that depend on the type.  (4 bytes)

This is a neat 64 bytes, which matches the cache line.  It is defined in the code as `eg::scene::Node` in `endgame/scene/include/scene/node.h`.

Transform and Bounds are in world space for static nodes, local for dynamic and prefabs.

The choice of type for a node is immutable after loading.  This isn't a scene editor - it is a game.  There is only one Type per node.  To create a complex entity in the world (such as a car with physics, mesh, collision), multiple nodes are combined together or a custom node defined.  I think this gives the right balance between a memory-optimised path for the most common use and future flexibility.

The initial list of Types is:

- empty - the node is only there to transform child nodes.
- drawable - a mesh instance, can be directly added to the dispatch lists.
- instance - a reference to node in the prefab tree.

Drawable:

Most nodes will be drawable and the cull is the critical path, so a drawable is packed into the node: the cull copies the content word into the dispatch list and looks nothing up.  The content word is used as the sort key.  A node that draws and needs more (skeleton, particle) is custom and draws through an externally managed table of objects.

Instance:

For instances it will also be split into an index into a index into prefab tree and an index into the per-instance state table. TODO

Other Possible Types:

- camera
- audiosrc - audio source
- trigger - trigger volume
- collider - collision volume
- kinetic - rigid body
- particle - particle system
- skinned - skinned mesh with bones
- occluder - occlusion volume

**Culling:**

1. Traverse the static scene tree.  This can be a linear pass over the nodes, since all transforms are in world space.  Add visible nodes to their dispatch lists along with their world-space transforms.
2. Traverse the dynamic scene tree, resolving world-space transforms and bounding spheres as you descend.  Add visible nodes to their dispatch lists along with their world-space transforms.
3. Sort the dispatch lists by mesh, or bucket them during insert.
4. Render the instances of each mesh in turn by iterating through the sorted dispatch list.



**Resources generated on the EE:** 

Make the mesh table entry a handle, not a file: chain pointer, attributes, packet size, bounding sphere. A loaded `.ems` fills it from its header; a generator fills the same fields for memory it wrote itself. The scene then only needs "anything a DMA `call` tag can point at", which also covers the Lobster case where the "mesh" is a parameter block for a microprogram that makes the vertices. In JSON, a mesh is either a file name or a generator name with parameters. Two catches:

- A mesh regenerated every frame has the same race as `DynamicState`: it needs two copies, or it goes into the frame packet.
- Generated chains need the cache written back before the DMAC reads them (`Foundry::writeBackDataCache()`).



**Serialisation:**

Initially the scene will be stored in raw JSON, this gives a lot of flexibility for editing.  The file's extension is `.esc`.  Later on we might compile it into a binary representation, but I don't think it will be a big enough gain to warrant it.



**Limitations:**

- Only support uniform scale and quaternions for transforms.  This simplifies the culling and management of multiple levels of transform, no skewing etc.
- Meshes only have a single draw.  To create more complex models with multiple materials etc you build up a hierarchy of nodes.  I think this keeps it more simple.



**Questions and Ideas:**

- How to represent meshes and other resources that are generated on the EE?
- Use the scratchpad RAM when doing the transformation traversal.  Maybe some helper to manage this?
- Handling textures
- Detailed design of the dispatch lists

### Plan

1. get the JSON loader into egIO, define a basic schema for the scene.
2. build up the classes in egScene as stubs, populate from a manually written JSON file
3. write the Godot exporter, with necessary guards for ensuring all transforms have uniform scale etc.  Export a simple scene and load it up as nodes and components, without more functionality.
4. [t006] the design of the drawables.  This needs a lot more thought.  We've got the basics of efficient clipping supported but I think we should create normal 3D API concepts like shader, constants and vertex buffer.  Don't go too complex, but the important thing is that vertex buffers and constants can be set a runtime but still use the same shaders.
5. [t007] dispatch list design

### Schema

**File**

- One object with up to three keys, `static`, `dynamic` and `prefab`, each the root node of its tree. A missing key is a root alone.

```json
{
  "prefab": {
    "chl": [
      { "nme": "lamp", "typ": "drawable", "msh": "lamp", "dsp": 1 }
    ]
  },
  "static": {
    "chl": [
      { "typ": "drawable", "msh": "floor", "dsp": 1 },
      { "typ": "instance", "ref": "lamp", "pos": [1.5, 0.0, 0.0] }
    ]
  },
  "dynamic": {
    "chl": [
      { "nme": "player", "typ": "drawable", "msh": "crate", "pos": [0.0, 0.0, 3.0], "dsp": 1 }
    ]
  }
}
```

**Node**

- Every key is optional; a missing key takes the `Node` default.
- Children are nested. The loader lays the tree out depth first and works out `firstChild` and `nextSibling`.
- Names stay in the file: the loader resolves them to indices and the node keeps none.
- Type names are kept to 8 characters or less so that the JSON files don't get too large, all lower case.
- A key that is not in the table is an error, so `name` for `nme` is caught.
- `ref` names any named node of the prefab tree. Inside the prefab tree it can name only one that ends before the instance, so nothing draws itself. Two prefab nodes cannot share a name.
- A tree is at most 32 levels deep, its root counted.


| Key | Value | Default | Node field |
| --- | --- | --- | --- |
| `nme` | string | none | not stored; for `ref` and for messages |
| `typ` | `"empty"`, `"drawable"`, `"instance"`, `"custom00"` to `"custom07"` | `"empty"` | `type` |
| `pos` | 3 numbers | `[0, 0, 0]` | `transform.position` |
| `scl` | number above 0 | `1` | `transform.scale` |
| `rot` | 4 numbers, x y z w, unit length | `[0, 0, 0, 1]` | `transform.orientation` |
| `bnd` | 4 numbers, centre x y z and radius | worked out at load | `bound` |
| `dsp` | integer, 0 to 65535 | `0` | `dispatchMask` |
| `flg` | list of `"hidden"`, `"deleted"` | `[]` | `flags` |
| `msh` | string, drawable only: a name in the mesh table | required for a drawable | top 16 bits of `content` |
| `drw` | integer, drawable only: Drawable index ([t006]) | `0` | bottom 16 bits of `content` |
| `ref` | string, instance only: the `nme` of a prefab node | required for an instance | `content` (TODO in Design) |
| `val` | integer, custom only: the raw content word | `0` | `content` |
| `chl` | list of nodes | `[]` | `firstChild`, `nextSibling` |

```json
{
  "nme": "crate_stack",
  "pos": [4.0, 0.0, -2.5],
  "chl": [
    { "typ": "drawable", "msh": "crate", "drw": 3, "dsp": 1 },
    { "typ": "drawable", "msh": "crate", "drw": 4, "dsp": 1,
      "pos": [0.0, 1.0, 0.0], "rot": [0.0, 0.3827, 0.0, 0.9239], "scl": 0.5 },
    { "typ": "instance", "ref": "lamp", "pos": [1.5, 0.0, 0.0], "flg": ["hidden"] }
  ]
}
```

```json
{
  "$schema": "https://json-schema.org/draft/2020-12/schema",
  "$id": "endgame/scene/node",
  "type": "object",
  "additionalProperties": false,
  "properties": {
    "nme": { "type": "string" },
    "typ": { "enum": ["empty", "drawable", "instance", "custom00", "custom01", "custom02",
                      "custom03", "custom04", "custom05", "custom06", "custom07"] },
    "pos": { "type": "array", "items": { "type": "number" }, "minItems": 3, "maxItems": 3 },
    "scl": { "type": "number", "exclusiveMinimum": 0 },
    "rot": { "type": "array", "items": { "type": "number" }, "minItems": 4, "maxItems": 4 },
    "bnd": { "type": "array", "items": { "type": "number" }, "minItems": 4, "maxItems": 4 },
    "dsp": { "type": "integer", "minimum": 0, "maximum": 65535 },
    "flg": { "type": "array", "items": { "enum": ["hidden", "deleted"] }, "uniqueItems": true },
    "msh": { "type": "string" },
    "drw": { "type": "integer", "minimum": 0, "maximum": 65535 },
    "ref": { "type": "string" },
    "val": { "type": "integer", "minimum": 0, "maximum": 4294967295 },
    "chl": { "type": "array", "items": { "$ref": "#" } }
  },
  "allOf": [
    { "if": { "properties": { "typ": { "const": "drawable" } }, "required": ["typ"] },
      "then": { "required": ["msh"] },
      "else": { "properties": { "msh": false, "drw": false } } },
    { "if": { "properties": { "typ": { "const": "instance" } }, "required": ["typ"] },
      "then": { "required": ["ref"] },
      "else": { "properties": { "ref": false } } },
    { "if": { "properties": { "typ": { "pattern": "^custom" } }, "required": ["typ"] },
      "else": { "properties": { "val": false } } }
  ]
}
```

Open:

- Nested `chl` against a flat list with relative indices as the node stores them. Nested is easier to edit by hand; flat loads with no layout pass.
- `dsp` as a number until [t007] names the dispatch lists; JSON has no hexadecimal.
- `drw` and `ref` follow [t006] and the instance TODO.
- `bnd` when missing: a drawable takes its mesh's sphere; a static node encloses its children.

### Status

### Related

### Claude

- **VU0 for transforms: wait for the dynamic traversal** (user, 2026-12-15).
  - `eg::Transform` and `eg::Quat` (`endgame/core`) are scalar code for now.
  - When the dynamic tree's traversal exists, write `parent * child` as one VU0 macro-mode routine and time it against the scalar code in `tests/ee_math.cpp`, as was done for the matrix product.
  - Good fits: quaternion product, rotating a vector (`OPMULA`/`OPMSUB`). Poor fits: quaternion to matrix, `axisAngle` (sin and cos), `normalize`.
  - The static tree is baked at load, so only the dynamic tree pays for this each frame.
  - Timing has to be measured on hardware; PCSX2 as configured does not model it.
- **Dispatch records** (2026-12-15): the drawable's content word and an entry index in a small record that is sorted or bucketed; transforms stay where they were appended.
- **`eg::scene::Node`** (user's redesign, checked 2026-12-16):
  - Type is its own byte (empty 0, drawable 1, instance 2, custom 128 to 135); content is a whole 32-bit word.
  - Drawable content: mesh in the top 16 bits, Drawable index in the bottom 16 (`scene::drawable` helpers).
  - Fixed on review: the mesh mask was applied on the wrong side of the shift, so the mesh always read as 0; the helpers were not `inline`.
  - `alignas(64)`, so node arrays need an aligned allocation.
  - Checked on the host only: 40 checks in `tests/test_encoders.cpp`; two EE files including the header link.
  - Still open: the instance's content word (marked TODO in Design).
- **`eg::scene::Scene`** (2026-12-16; the user's skeleton, named `Scene` by the user, filled out by Claude, awaiting review): `scene/scene.h`, `scene/src/scene.cpp`.
  - `load(text, resolver)`: a `.esc` file's JSON text into the three trees, by the Schema above. `error()` says what is wrong and where, as `static/crate_stack/[1]: ...`.
  - Mesh names go through a `Resolver` the caller gives: there is no mesh table yet ([t006]), and egScene cannot see egGraphics.
  - Static bake, at load: world transforms; each sphere encloses all below it, and an instance's encloses the prefab it draws.
  - Spheres are `eg::Sphere` (`core/sphere.h`, the user's, 2026-12-16): `Node::bound`, `Sphere::merge()`, `transform * sphere`.
  - Dynamic tree: the budget is fixed in the constructor (256 nodes by default, 16 KB). `add()` copies a node in as its parent's first child, `remove()` sets `deleted`, `sweep()` unlinks the removed nodes and frees their places. A node has no link to its parent, hence the sweep.
  - `walk(root, parent, visit)`: world transforms down a dynamic tree or a prefab, a parent first, with no recursion.
  - `std::vector<Node>` gets its 64-byte alignment from the aligned `operator new`, on the EE too.
  - Checks: `tests/test_scene.cpp`, 193 on the host (clean under ASan and UBSan) and the same as `ee_scene.elf` on PCSX2.
  - Mine, to review:
    - The file's top level, and refusing unknown keys.
    - An instance's content is the prefab node's index, read only through `Scene::prefab()`, until the TODO in Design is settled.
    - The prefab node's own transform applies under the instance's.
    - A new dynamic node goes first among its siblings: no walk along them.
    - `bnd` is in the node's own space. Missing, a drawable takes its mesh's sphere and any other node has none.
    - No sphere is a radius below 0 (`eg::Sphere::NO_BOUND`, the default), and a node keeps it after loading: a cull has to pass over such a node, not test it.
  - Not there yet:
    - Culling and the dispatch lists ([t007]).
    - Finding a node or a prefab by name once loaded: names are not kept.
    - Reading the file from disc (egIO).
    - The scratchpad for `walk()`'s stack.
  - Schema: the example and the JSON Schema said `name`, `type`, `mesh` where the table has `nme`, `typ`, `msh`. Changed to the table's, which is what the loader reads.
- **Godot scene exporter** (2026-12-16, Plan step 3; by Claude, awaiting review): `tools/godot/addons/endgame`.
  - `EgSceneExport` resource beside a scene (`assets/scenes/paddock.tres`); `make assets` and **Tools > Export PS2 assets** write `paddock.esc`. One scene alone: `ExportCli.cs -- export-scene SCENE -o out.esc [--no-names]`.
  - `EgSceneReader.cs` walks the Godot scene; `Eg/` holds the plain node, the matrix to `eg::Transform` step and the JSON writer.
  - Guards, each stopping the export with the node's path: scale not uniform (over 1 part in 10,000), skew, mirror image, zero scale, more than 32 levels, a `Node3D` under a node that is not one, Top Level, a render layer above 16, a mesh with no `VuMeshExport` or with two, two prefab files of one name.
  - The writer refuses what the loader would, so a written file loads.
  - Example: `assets/scenes/paddock.tscn`, four instances of `cow.tscn` on the checkerboard and a dynamic bunny: 7 static, 2 dynamic and 2 prefab nodes, 857 bytes.
  - Checks: `tests/test_godot_scene.py`, 14 tests. Exported files are loaded by `tests/esc_dump.cpp` (the real `Scene::load()`) and every mesh must be where Godot draws it, worked out from the `.tscn` numbers with matrices. Exported files also validate against the JSON Schema above (checked by hand, not in the tests).
  - Mine, to review:
    - Static unless in the Godot group `dynamic`. A dynamic node becomes a child of the dynamic root with its parents' transforms folded into its own.
    - An instanced scene is a prefab named after its file; Editable Children exports its nodes in place. The prefab's root sits at the identity, the instance carries the transform.
    - `msh` is the `VuMeshExport` resource's file name, as the `.ems` is.
    - `dsp` is the `MeshInstance3D`'s render layers.
    - `hidden` from Visible, on that node only: Godot hides what is under it too, which is for the cull to decide ([t007]).
    - Nodes other than `Node3D` and `MeshInstance3D`: empty if something is under them, left out if not. The log lists both.
    - In the prefab tree only the prefabs are named: the loader refuses two prefab nodes of one name.
    - Numbers: positions as the shortest text that reads back the same, rotations to 6 decimal places, scale to 6 figures.
    - Layout: a node a line, a space further in for each level.
  - Not there yet:
    - `drw`, `bnd` and the custom types: nothing in Godot says them yet ([t006]).
    - A prefab the scene does not instance, for the game to add at run time.
    - A sample that loads a `.esc` on the PS2.
