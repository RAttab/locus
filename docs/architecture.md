# Architecture

Locus is structured as five library modules (`utils`, `engine`, `ui`, `ux`,
`editor`) plus a thin executable entrypoint (`locus`), compiled as unity
translation units into `liblocus.a` and linked with baked binary resources
(`src/res.S`) into a single portable executable.

## Repository Layout

```text
.
├── AGENTS.md              # Session primer and documentation index
├── Makefile               # Build, resource baking, test, and Valgrind rules
├── LICENSE / pcg.LICENSE  # FreeBSD project license & MIT PCG attribution
├── locus.supp             # Valgrind suppressions file
├── docs/                  # Project, architecture, build, style, copy, todo docs
├── res/                   # Raw fonts, GLSL shaders, TGA/XCF textures, Opus audio
│   └── res.md             # Resource inventory and format guide
├── src/
│   ├── common.h / .c      # Ubiquitous compiler macros, 128-bit ints, mem_* allocators
│   ├── res.S              # GNU assembler .incbin baking res/ & build/ into .rodata
│   ├── locus.c            # Application TU
│   ├── locus/             # CLI parsing and process startup (main.c)
│   ├── editor.h / .c      # Map editor umbrella header & unity TU
│   ├── editor/            # World coordinate space and map domain
│   ├── ux.h / .c          # UX view manager umbrella header & unity TU
│   ├── ux/                # Screen slots, views, toolbar, shortcuts, status log
│   ├── ui.h / .c          # UI widget toolkit umbrella header & unity TU
│   ├── ui/                # Monospace layout engine, widgets, focus, clipboard, style
│   ├── engine.h / .c      # Platform/GPU/audio umbrella header & unity TU
│   ├── engine/            # GLFW window/events, OpenGL 4.3 renderer, fonts, ALSA/Opus, threads
│   ├── utils.c            # Foundational utilities unity TU
│   └── utils/             # Containers, mmap I/O, binary save, S-expr config, RNG, net, str
└── test/                  # Standalone unit test executables (*_test.c)
    └── testing.md         # Testing guidelines
```

## Submodules

| Module | Umbrella / TU | Summary | Docs |
| :--- | :--- | :--- | :--- |
| **`common`** | `src/common.h`, `src/common.c` | Base C23/GCC attributes, type-safe `locus_*` macros, zero-initializing `mem_*` allocators, `dbg`/`dbgf` macros. | *(covered below)* |
| **`utils`** | `src/utils/*.h`, `src/utils.c` | General-purpose containers & OS utilities (depends only on `common`): `vec*`, `ring*`, `htable`, `hset`, `bits`, `heap`, `qtree`, `save*`, `config`/`token`/`symbol`, `fs`, `str`, `color`, `rng`/`hash`, `net`, `user`, `time`, `err`. | [src/utils/module.md](../src/utils/module.md) |
| **`engine`** | `src/engine.h`, `src/engine.c` | OS & hardware abstraction: GLFW fullscreen window + input queue, GLAD OpenGL 4.3 batched Z-layer renderer, FreeType glyph arrays, RLE TGA loader, ALSA+Opus sound thread, CPU-pinned pthreads. | [src/engine/module.md](../src/engine/module.md) |
| **`ui`** | `src/ui.h`, `src/ui.c` | Retained-state, immediate-render monospace widget toolkit (`label`, `button`, `link`, `input`, `list`, `tree`, `tabs`, `panel`, `scroll`, `tooltip`), directional row/col `ui_layout`, focus, clipboard, `ui_st` theme. | [src/ui/module.md](../src/ui/module.md) |
| **`ux`** | `src/ux.h`, `src/ux.c` | Concrete application views & interfaces: builds and controls all user-facing screens/panels (map canvas, toolbar, status bar, inspectors) out of `ui` widgets and `editor` state, plus slot/shortcut routing. | [src/ux/module.md](../src/ux/module.md) |
| **`editor`** | `src/editor.h`, `src/editor.c` | TTRPG map domain: currently implements hierarchical 32-bit world coordinates, bounding rects, and log-stepped zoom scaling (`coord.h`); will host layers, areas, lines, objects, texts, and lighting. | [src/editor/module.md](../src/editor/module.md) |
| **`locus`** | `src/locus.c`, `src/locus/main.c` | CLI flag parsing (`getopt_long`) and lifecycle bootstrap (`engine_populate` -> `threads_init` -> `engine_init` -> `engine_loop` -> `engine_close`). | [src/locus/module.md](../src/locus/module.md) |

```mermaid
flowchart TD
    locus["locus (CLI & main)"] --> engine
    locus --> editor
    ux["ux (app views & interfaces)"] --> ui
    ux --> editor
    ui["ui (widgets & layout)"] --> engine
    ui --> editor
    engine["engine (GLFW / GL 4.3 / FreeType / ALSA / threads)"] -. "drives loop" .-> ux
    editor["editor (world coords & map model)"] --> utils
    ux --> utils
    ui --> utils
    engine --> utils
    engine --> res["res.S (.rodata assets)"]
    utils["utils (containers, save, config, fs, str, rng)"] --> common["common (macros & mem_*)"]
```

> **Note on cyclic coupling**: `engine` owns the main 60 Hz frame loop and calls
> `ux_init()`, `ux_event()`, `ux_render()`, and `ux_free()` directly, while `ux`
> and `ui` call `engine` for input polling, glyph metrics, and draw submission.

## Unity Build Model

Each subsystem compiles **one `.c` file** into `build/obj/<mod>.o` by
`#include`-ing its constituent `src/<mod>/*.c` files in dependency order:

- **Centralized includes**: Individual `src/<mod>/*.h` and `src/<mod>/*.c` files
  do not manage their own `#include`s; dependencies are ordered once in
  `src/<mod>.h` and `src/<mod>.c` (`utils` is currently the lone exception,
  slated for unification in [`todo.md`](todo.md)).
- **Cycle breaking via `types.h`**: `engine/types.h`, `ui/types.h`, and
  `ux/types.h` isolate base types/enums so sibling sub-headers—or other modules
  needing only types—can include `<mod>/types.h` without pulling the full
  `src/<mod>.h` umbrella and creating header cycles.
- **Pros**: Fast clean builds, zero per-file `#include` bookkeeping, cross-file
  inlining without LTO, and module-scoped `static` encapsulation without global
  ELF symbol pollution.
- **Watch-out**: Declarations, `static` names, and macros carry across files
  within the same unity TU; `#undef` local helper macros at EOF.

`build/liblocus.a` archives `common.o`, `utils.o`, `editor.o`, `ui.o`, `ux.o`,
and `engine.o`. Both `build/locus` and `build/test/*` link against `liblocus.a`
plus `src/res.S`.

## Runtime Lifecycle & Threading

1. **`engine_populate()`**: Ensures `~/.locus` exists.
2. **`threads_init(threads_profile_local)`**: Queries core count (`>= 4`
   required) and pins the main thread to **CPU 0** via `sched_setaffinity()`.
3. **`engine_init()`**: Opens the GLFW OpenGL 4.3 Core window, loads GLAD,
   compiles embedded GLSL shaders, decodes embedded TGA textures, rasterizes
   embedded OTF fonts via FreeType into `GL_TEXTURE_2D_ARRAY`s, initializes
   render buffers and `ux_init()`, and forks the background audio thread on
   **CPU 1**.
4. **`engine_loop()`**: Runs `engine_step()` at 60 Hz (`sys_sleep_until`).
5. **`engine_close()`**: Joins the audio thread, frees UX/UI/GL/GLFW resources.

| Pool (`threads_profile_local`) | CPU Affinity | Role |
| :--- | :--- | :--- |
| Main / `threads_pool_engine` | CPU `0` | GLFW event polling, UX/UI logic, OpenGL 4.3 command submission (60 Hz). |
| `threads_pool_sound` | CPU `1` | Lock-free atomic SFX/BGM queue drain, Opus float decoding, non-blocking ALSA PCM output (200 Hz). |
| `threads_pool_sim` | CPU `2` | Reserved for background simulation / heavy editor tasks. |
| `threads_pool_shards` | CPUs `3..N-1` | Reserved for parallel data-sharded worker threads. |

Cross-thread communication avoids mutexes: `sound` uses `_Atomic` slots/mix
levels, and `utils/save_ring.c` provides a lock-free SPSC "magic ring buffer"
(back-to-back `memfd` VMAs + `eventfd` wakeup) when streaming structured packets
between threads.

## Frame Pipeline: Consumptive Events & Layered Batch Rendering

Every 16.67 ms tick in `engine_step()` executes two strict phases:

1. **Event Phase (`events_poll()` -> `ux_event()`)**:
   - GLFW callbacks populate a per-frame 64-slot queue (`events.io.queue`) of
     key, mouse button, and scroll events plus mouse delta state.
   - `ux_event()` dispatches in priority order: global `Alt+<key>` shortcuts ->
     `toolbar` -> `status` -> `left` slot -> `right` slot -> `back` slot
     (canvas).
   - Widgets iterate unconsumed events (`ev_next_key`, `ev_next_button`,
     `ev_next_scroll`) and call `ev_consume_*()` (which zeroes `ev->type` in
     place). Focused or hovered panels swallow remaining key/mouse events in
     `ui_panel_event_consume()` so clicks on UI panels never leak through to the
     map canvas behind them.

2. **Render Phase (`render_clear()` -> `ux_render()` -> `render_cursor()` -> `render_draw()`)**:
   - All drawing is batched on CPU into `render.buffer[layer][type]` dynamic
     vertex/index arrays (`32` max Z-layers x `5` pipeline types: `prim_line`,
     `prim_tri`, `tex_star`, `font_base`, `font_bold`, plus dedicated `cursor`).
   - Callers bracket draw calls with `render_layer base = render_layer_push(k)`
     and `render_layer_pop()`, mapping integer layer `[0, 32)` to NDC `z` depth
     with `GL_LEQUAL` depth testing and alpha blending.
   - `ux_render()` draws `ux_slot_back` (map canvas) first, then pushes above
     its max layer to draw `toolbar`, `status`, `left`, and `right` panels, then
     pushes again for `ui_tooltip_render()`, and `engine_step()` draws the
     software cursor last before `render_draw()` issues one `glDrawElements` per
     populated `(layer, type)` bucket.

## Coordinate Systems

Understanding how coordinates map from map data to GPU clip space is essential:

| Space | Type | Origin & Units | Purpose |
| :--- | :--- | :--- | :--- |
| **World Space** | `struct coord` (`uint32_t x, y`) | Top-left `(0, 0)`, center `(2^31-1, 2^31-1)`. 32 bits split into `8` top + `8` area + `16` sector bits (`XX.XX.XXXX` hex). | Authoritative map geometry. `coord_scale` (`min = 16`) scales screen deltas into world units (`coord_scale_mult`). |
| **Logical UI / Area Space** | `struct pos`, `struct dim`, `struct rect` (`int64_t unit`) | Top-left `(0, 0)`. Width fixed to **`240` base font glyph columns** (`area.w = glyph.w * 240`); height scaled by viewport aspect ratio. | All `ui_layout`, widget hit-boxes, and `render_*` calls without an explicit `area` rect. |
| **Viewport Space** | `struct dim` (`engine_viewport()`) | Physical framebuffer pixels (`width x height`). | OpenGL `glViewport`; FreeType sizes the base font so `240` columns closely match `viewport.w`. |
| **Clip Space (NDC)** | `float pos[4]` | `[-1, +1]` X/Y, `z = -layer / 64.0`. | Computed on CPU in `double` precision (`render_project_ndc`) before truncating to `float` VBO attributes. |

**World-to-screen rendering idiom**: Map views compute the visible world
`struct coord_rect` from `engine_area()` and camera `(pos, scale)`, convert that
bounding box to a `struct rect render_area`, and pass raw 32-bit world
coordinates directly into `render_*_a(..., render_area)`. Because `render.c`
projects `(pos - area.origin) / area.dim` in `double` precision on the CPU,
32-bit world coordinates (`~2^31`, exceeding `float`'s 24-bit mantissa) project
into NDC `[-1, +1]` without precision loss or shader camera matrices.

## Heritage: Extraction from Legion

Locus was extracted from **Legion**, whose pre-extraction state is preserved in
local git history at commit `12e8300` (`259a73d~1`, prior to `259a73d Clear up
for locus`). Several existing mechanisms originate from Legion's architecture
and explain otherwise surprising hooks:

- **Client/server & simulation pools**: `threads_profile_{local,client,server}`,
  `threads_pool_{sim,shards}`, `save_ring` SPSC magic ring buffers, `utils/net`,
  `utils/user`, and `locus/config.c` powered Legion's decoupled simulation/network
  proxy (`proxy_*`).
- **Build-time `gen` & `db`**: Stale `#include "db.h"` (`src/engine.c`) and
  `// .include "db/gen/man.S"` (`src/res.S`) come from Legion's build-time asset
  compiler (`src/gen`), which generated C headers and `.incbin` assembly into
  `src/db/gen/`.
- **UX slot bitmask gap**: `ux_slot` skips `1U << 2` because Legion had a fourth
  dockable slot (`ux_slot_right_sub`) paired with `ux_view_state.parent`.

When a design decision or half-removed hook is unclear, inspect the pre-extraction
git history (`git show 12e8300:<path>`) rather than external directories.
