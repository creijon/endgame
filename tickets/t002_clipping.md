[t002] Clipping

### Goal

A large checkerboard plane made up of separate quads.  Camera moves over it.

Demonstrates: Clipping of geometry on the VU1, controller input.

### Plan

- Increase the size of the scissor rect to 2x the screen size.  That was pretty normal IIRC.
- Reject triangles that are fully outside of the clip space.
- Initially, just reject triangles that cross the near clip.

Then we have to write the triangle clipper:

- For the triangles that cross the near plane, generate a fan that starts from the vert furthest from the camera.
- Insert this triangle fan into the rendering after kicking the rest of the mesh.

### Status

Not started.

### Related

- [t001] Spinning Cube: the framework, the PATH1 pass and the four-vertex VU1 loop this builds on.
- [t004] Bunny: its orbit camera goes round by itself until the controller input from this ticket can drive it, and its microprogram draws without clipping.

### Claude

nothing yet
