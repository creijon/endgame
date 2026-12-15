[t100] Library Split

### Goal

From my experience on games, this codebase will very quickly grow to be quite large.  So I will break it up into libraries now, some of these will just be placeholder until the functionality is ready.  All the libraries start with the prefix eg for "Endgame"


### Description


| Library    | Namespace      | Contains                                                     | Depends on        |
| ---------- | -------------- | ------------------------------------------------------------ | ----------------- |
| egCore     | `eg`           | debug, custom memory allocator, maths                        |                   |
| egIO       | `eg::io`       | file serialisation, loading from disc (image)                | egCore            |
| egInput    | `eg::input`    | controllers                                                  | egCore            |
| egGraphics | `eg::graphics` | direct rendering code, management of VU1, GS, dma packets,   | egCore            |
| egAudio    | `eg::audio`    | audio playback                                               | egCore            |
| egAnim     | `eg::anim`     | animation                                                    | egCore egGraphics |
| egDynamics | `eg::dynamics` | collision detection, physics                                 | egCore            |
| egScene    | `eg::scene`    | the scene graph structure.  To avoid creating dependencies, the actual components might live in the relevant libraries.  But they don't need to know about the rest of the scene graph so the interface definition of `eg::component` might live in egCore. | egCore egIO       |
| egApp      | `eg::app`      | application startup and management.  This will be a thin library but will have dependencies to all others | all               |



The include paths will follow the pattern: `core/include/eg/core/math.h`  `graphics/include/eg/graphics/renderer.h`

`graphics::conductor` might move to egApp.



### Status

Split done and running on PCSX2 (2026-12-15), awaiting review. Five libraries are placeholders.

### Related

### Claude

**Done (2026-12-15), uncommitted until reviewed**

- **Layout**: `endgame/<folder>/include/eg/<folder>/x.h` and `endgame/<folder>/src/x.cpp`; folders `core`, `io`, `input`, `graphics`, `audio`, `anim`, `dynamics`, `scene`, `app`.
- **Where the code went**:
  - `core`: `debug`, `math`.
  - `graphics`: `hw`, `dma`, `packet`, `packet_buffer`, `frame_state`, `foundry`, `presenter`, `renderer`, `conductor`, `mesh`, `texture`, `camera`.
  - `input`: `controller`.
  - `app`: `app`.
  - `io`, `audio`, `anim`, `dynamics`, `scene`: one header with an empty namespace each.
- **Namespaces** as the table: `eg`, `eg::graphics`, `eg::input`, `eg::app`. The hardware sub-namespaces are `eg::graphics::gs`, `gif`, `vif`, `dma`, `mem`.
- **Libraries**: `libegcore.a` ... `libegapp.a` in `<build>/endgame/lib`. Placeholders build as empty archives, so everything links against all nine from the start.
- **`PS2_ASSERT` is `EG_ASSERT`.**
- **Build**:
  - `endgame/common.mk`: the rules. A library's Makefile is its name, its `DEPENDS` and an include.
  - A library only gets the include paths of its `DEPENDS`, so the table is enforced by the compiler.
  - `endgame/libs.mk`: include paths and link order for samples and tests.
  - `-lpad` is now on every link line (for `input`); the linker drops it where unused.
- **One move not in the table**: `extentFor()` went from `app.h` to `graphics/presenter.h`, beside `Extent`, so graphics tests do not need `app`.
- **Checks**: clean build; host tests 382 checks, 0 failures; on PCSX2, `ee_clipping` 134, `ee_bunny` 25, `ee_math` 271 checks with 0 failures, `ee_json` all passed, and all seven samples ran 300 frames with no assertion.

**For review**

- The libraries sit under `endgame/`, not at the repository's top level. Say if "root folders" meant the top level.
- `Qword`, `dword()`, `qword()`, `floatBits()`, the memory windows (`eg::mem`) and `read32()`/`write32()` moved from `graphics/hw.h` to `core/hw.h`, namespace `eg` (2026-12-15): other libraries need them. `hw.h` keeps the GS, GIF, VIF and DMAC encoders.
- `conductor` is in `graphics` (it paces frames between renderer and presenter); `app` owns the loop.
- No component interface, allocator or factory registry yet: nothing uses them.
