# Index: PlayStation 2 Linux Games Programming (Fortuna)

- Site: https://ps2-edu.tensioncore.com/index.html (a mirror; old version at `/old/index.html`)
- Author: Dr Henry S Fortuna, University of Abertay Dundee. Course tutorials for the PS2 Linux kit.
- Indexed 2026-12-14 from the two index pages only. The tutorials themselves have not been read.
- Caveat: written for PS2 Linux and its SPS2 library, not ps2sdk. Hardware use (DMAC, VIF, VU1, GS) carries over; set-up, pads and audio do not.
- URLs: tutorial `name` is at `/name/name.html`, code at `/name/name.zip`, screenshot at `/name/sshot.jpg`. Old-site pages are under `/old/`.
- **[sNN]** marks a tutorial that bears on that endgame sample.

## Articles

- [The PS2 Direct Memory Access Controller](https://ps2-edu.tensioncore.com/articles/dmac.html)
- [Using the DMAC in Games Programming](https://ps2-edu.tensioncore.com/articles/dmac2a.html)
- [PlayStation2 in Higher Education](https://ps2-edu.tensioncore.com/articles/ps2ed.html), [conference paper (PDF)](https://ps2-edu.tensioncore.com/articles/cgaige04.pdf), [presentation](https://ps2-edu.tensioncore.com/articles/HEA.html)
- Framework files: [2D](https://ps2-edu.tensioncore.com/ffiles/ffiles2d.zip), [3D](https://ps2-edu.tensioncore.com/ffiles/ffiles3d.zip)

## Introductory

- `start` Getting Started
- `pads` Using the Control Pads
- `padclass` Control Pad Manager Class
- `vs` Developing With Microsoft Visual C++ .NET
- `dfwc` Development Framework Wrapper Classes

## 2D graphics

- `2ddp1`, `2ddp2` Drawing 2D Primitives with a Dynamic Packet
- `2dsp` Drawing 2D Primitives with a Static Packet
- `zbuf` Introducing the Z-Buffer
- `game` A simple 2D game framework
- `texmap1` 2D Texture Mapping
- `anim2d` 2D Sprite Movement and Animation
- `spmov` 2D Sprite Movement With Angles
- `spmat` 2D Sprite Movement With Matrices
- `wmat` Understanding the World Matrix
- `collide` 2D Collision Detection and Response

## General

- `font` Rendering Text **[s07 hud]**
- `timer` Using a Performance Timer
- `asm` Using Inline Assembly And The FPU
- `vu0` Using Vector Unit 0 In MACRO Mode
- `audio` Using Audio Under PS2 Linux
- `sshot` Capturing The Screen To A File **[s09 post effects: buffer readback]**

## 3D graphics

- `3dintro` Introducing The 3rd Dimension
- `view` Viewing In 3 Dimensions
- `vutut1` Transforming a Coloured Quad With VU1 **[s01]**
- `crend` Controlling Primitive Rendering
- `backf` Back Face Culling
- `vutut2` Processing UV Texture Coordinates With VU1 **[s03]**
- `vutut3` Perspective Correct Texture Mapping (STQ) **[s03]**
- `vutut4` Render Cube With STQ, Colour, Position **[s03]**
- `vutut5` Cube With User Controlled Movement
- `vutut6` Cube With Frustum Clipping **[s02]**
- `light1` One Simple Directional Light & Ambient Light **[s04]**
- `many` Rendering Many Textured, Lit, Clipped Cubes **[s02, s05 scene]**
- `camera` Moving the Camera Around **[s02]**
- `lights3` Ambient Light and 3 Directional Coloured Lights **[s04]**
- `axes` Drawing 3D World and Local Axes **[s12 debugging]**
- `buff4` Setting-Up Quad Buffers in VU Data Memory **[s02, s04: VU memory layout]**
- `point` Creating a Point Light Source
- `spclr` Creating Lighting with Specular Highlights **[s04]**
- `3dmod` Rendering a 3D Model **[s04]**
- `quat` Rotating with Quaternions
- `vuman` Uploading VU Programs During Run-Time

## Application frameworks

- `gframe` Game Framework Template
- `3dapi` 3D Graphics API for PS2 Linux
- `audiofw` Audio Application Framework

## Network

- `udpnet` Remote Camera Control Using UDP
- `netcar` Network Car Control

## Technical demos

- `racer` Simple Racing Car Demo
- `aicar` AI Spline Based Racing Car Demo
- `split` Dual View With Split Screen
- `sky` Creating a Sky Box

## Old site only

Listed at https://ps2-edu.tensioncore.com/old/index.html; pages at `/old/name/name.html`. The rest of the old site repeats the list above.

- `tut2` Using The DMAC
- `dmatags` Using DMAC Tags
- `stitch` DMAC Packet Stitching **[s06 display lists]**
- `palt` Palletised Textures **[s03: CLUT]**
- `text` Rendering Text With In-Built SPS2 Functions
- `wrap` SPS2 Wrapper Class
- `3dtog` Putting The 3D Components Together
- `3dper` Perspective Correct Texture Mapping
- `ms3d` A 3D Model Loader
- `manip` Viewing and Manipulating a Model in 3D
- `path2` Sending Geometry Data Via Path 2 (VIF1)
- `texp2` Sending Texture Data Via Path 2 (VIF1) **[s03]**
- `vu1_1` A simple VU1 Micro Program (PATH 1) **[s01]**
- `vcl` Vector Unit Command Line Pre-Processor (VCL) **[all VU1 work]**
- `vtrans` Simple Vertex Transformation With VU1
- `vu1_2` 2D Sprite Rotation Using VU1
- `vmat1` Simple Matrix Transformation with VU1
