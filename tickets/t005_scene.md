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

**Node** (draft by Claude, 2026-12-16, awaiting review):

- Every key is optional; a missing key takes the `Node` default.
- Children are nested. The loader lays the tree out depth first and works out `firstChild` and `nextSibling`.
- Names stay in the file: the loader resolves them to indices and the node keeps none.
- Type names are kept to 8 characters or less so that the JSON files don't get too large, all lower case.


| Key | Value | Default | Node field |
| --- | --- | --- | --- |
| `nme` | string | none | not stored; for `ref` and for messages |
| `typ` | `"empty"`, `"drawable"`, `"instance"`, `"custom00"` to `"custom07"` | `"empty"` | `type` |
| `pos` | 3 numbers | `[0, 0, 0]` | `transform.position` |
| `scl` | number above 0 | `1` | `transform.scale` |
| `rot` | 4 numbers, x y z w, unit length | `[0, 0, 0, 1]` | `transform.orientation` |
| `bnd` | 4 numbers, centre x y z and radius | worked out at load | `boundCenter`, `boundRadius` |
| `dsp` | integer, 0 to 65535 | `0` | `dispatchMask` |
| `flg` | list of `"hidden"`, `"deleted"` | `[]` | `flags` |
| `msh` | string, drawable only: a name in the mesh table | required for a drawable | top 16 bits of `content` |
| `drw` | integer, drawable only: Drawable index ([t006]) | `0` | bottom 16 bits of `content` |
| `ref` | string, instance only: the `name` of a prefab node | required for an instance | `content` (TODO in Design) |
| `val` | integer, custom only: the raw content word | `0` | `content` |
| `chl` | list of nodes | `[]` | `firstChild`, `nextSibling` |

```json
{
  "name": "crate_stack",
  "pos": [4.0, 0.0, -2.5],
  "chl": [
    { "type": "drawable", "mesh": "crate", "drw": 3, "dsp": 1 },
    { "type": "drawable", "mesh": "crate", "drw": 4, "dsp": 1,
      "pos": [0.0, 1.0, 0.0], "rot": [0.0, 0.3827, 0.0, 0.9239], "scl": 0.5 },
    { "type": "instance", "ref": "lamp", "pos": [1.5, 0.0, 0.0], "flg": ["hidden"] }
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
    "name": { "type": "string" },
    "type": { "enum": ["empty", "drawable", "instance", "custom00", "custom01", "custom02",
                       "custom03", "custom04", "custom05", "custom06", "custom07"] },
    "pos": { "type": "array", "items": { "type": "number" }, "minItems": 3, "maxItems": 3 },
    "scl": { "type": "number", "exclusiveMinimum": 0 },
    "rot": { "type": "array", "items": { "type": "number" }, "minItems": 4, "maxItems": 4 },
    "bnd": { "type": "array", "items": { "type": "number" }, "minItems": 4, "maxItems": 4 },
    "dsp": { "type": "integer", "minimum": 0, "maximum": 65535 },
    "flg": { "type": "array", "items": { "enum": ["hidden", "deleted"] }, "uniqueItems": true },
    "mesh": { "type": "string" },
    "drw": { "type": "integer", "minimum": 0, "maximum": 65535 },
    "ref": { "type": "string" },
    "val": { "type": "integer", "minimum": 0, "maximum": 4294967295 },
    "chl": { "type": "array", "items": { "$ref": "#" } }
  },
  "allOf": [
    { "if": { "properties": { "type": { "const": "drawable" } }, "required": ["type"] },
      "then": { "required": ["mesh"] },
      "else": { "properties": { "mesh": false, "drw": false } } },
    { "if": { "properties": { "type": { "const": "instance" } }, "required": ["type"] },
      "then": { "required": ["ref"] },
      "else": { "properties": { "ref": false } } },
    { "if": { "properties": { "type": { "pattern": "^custom" } }, "required": ["type"] },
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
