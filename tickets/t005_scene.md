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
- Flags for hidden, deleted, frozen, etc. (8 bits)
- Type identifier: used to specialise the node into a drawable, instance or other custom node
- Content word: flexible storage that depend on the type.  (4 bytes)

This is a neat 64 bytes, which matches the cache line.  It is `eg::scene::Node` in `endgame/scene/include/scene/node.h`.

Transform and Bounds are in world space for static nodes, local for dynamic and prefabs.

The choice of type for a node is immutable after loading.  This isn't a scene editor - it is a game.  There is only one Type per node.  To create a complex entity in the world (such as a car with physics, mesh, collision), multiple nodes are combined together or a custom node defined.

The initial list of Types is:

- Empty - the node is only there to transform child nodes.
- Drawable - a mesh instance, can be directly added to the dispatch lists.
- Instance - a reference to node in the prefab tree.  The lower 16 bits are an index into a per-instance state table.

Most nodes will be drawable and the cull is the critical path, so a drawable is packed into the node: the cull copies the content word into the dispatch list and looks nothing up.  The word sorts by mesh as it stands.  A node that draws and needs more (skeleton, particle) is custom and draws through an externally managed table of objects.

- CollisionBounds - capsule, box, sphere, separate from the visual bounds
- CollisionMesh - simplified mesh stored in CPU-friendly format for collisions
- ParticleEmitter
- AudioEmitter
- Skeleton - for animation
- TriggerVolume

**Culling:**

1. Traverse the static scene tree.  This can be a linear pass over the nodes, since all transforms are in world space.  Add visible nodes to their dispatch lists along with their world-space transforms.
2. Traverse the dynamic scene tree, resolving world-space transforms and bounding spheres as you descend.  Add visible nodes to their dispatch lists along with their world-space transforms.
3. Sort the dispatch lists by mesh, or bucket them during insert.
4. Render the instances of each mesh in turn by iterating through the sorted dispatch list.



**Resources generated on the EE:** 

Make the mesh table entry a handle, not a file: chain pointer, attributes, packet size, bounding sphere. A loaded `.vum` fills it from its header; a generator fills the same fields for memory it wrote itself. The scene then only needs "anything a DMA `call` tag can point at", which also covers the Lobster case where the "mesh" is a parameter block for a microprogram that makes the vertices. In JSON, a mesh is either a file name or a generator name with parameters. Two catches:

- A mesh regenerated every frame has the same race as `DynamicState`: it needs two copies, or it goes into the frame packet.
- Generated chains need the cache written back before the DMAC reads them (`Foundry::writeBackDataCache()`).



**Serialisation:**

Initially the scene will be stored in raw JSON, this gives a lot of flexibility for editing.  Later on we might compile it into a binary representation, but I don't think it will be a big enough gain to warrant it.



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


### Status

### Related

### Claude

- **VU0 for transforms: wait for the dynamic traversal** (user, 2026-12-15).
  - `eg::Transform` and `eg::Quat` (`endgame/core`) are scalar code for now.
  - When the dynamic tree's traversal exists, write `parent * child` as one VU0 macro-mode routine and time it against the scalar code in `tests/ee_math.cpp`, as was done for the matrix product.
  - Good fits: quaternion product, rotating a vector (`OPMULA`/`OPMSUB`). Poor fits: quaternion to matrix, `axisAngle` (sin and cos), `normalize`.
  - The static tree is baked at load, so only the dynamic tree pays for this each frame.
  - Timing has to be measured on hardware; PCSX2 as configured does not model it.
- **Dispatch records** (2026-12-15, with the tagged content word now in Design):
  - Dispatch: the word and an entry index in a small record that is sorted or bucketed; transforms stay where they were appended.
- **`eg::scene::Node`** (2026-12-15): written by the user and me, as Design describes.
  - `alignas(64)`, so node arrays need an aligned allocation.
  - Checked on the host only: 33 checks in `tests/test_encoders.cpp`; the header also compiles for the EE.
