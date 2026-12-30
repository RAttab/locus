# Architecture

Locus is structured as eleven library modules (`utils`, `geom`, `map`, `io`, `assets`,
`session`, `engine`, `ui`, `chrome`, `panels`, `editor`) plus a thin executable
entrypoint (`locus`), compiled as unity translation units into `liblocus.a`
with baked binary resources (`#embed` into `.rodata`) in a single portable
executable.

## Repository Layout

```text
.
├── AGENTS.md              # Session primer, invariants, commands, and docs index
├── Makefile               # Build, shader checks, test/san/valgrind/fuzz/afl/analyze rules
├── LICENSE / pcg.LICENSE  # FreeBSD project license & MIT PCG attribution
├── locus.supp             # Valgrind suppressions file
├── .agents/skills/        # Agent playbooks (stage-loop, debug, code-review, sync-docs, backlog, new-test, afl-fuzz, add-resource, new-view, ui-capture)
├── scripts/               # Maintenance scripts (afl-seeds.sh, algos.py, bench.py, bench-perf.py, clex.py, check-docs.py, check-smells.py, check-style.py, compress-video.py, gen-test-assets.py, oracle-fuzz.py, update-cmds.py, update-glad.sh, update-icons.py, visual-diff.py)
├── docs/                  # Project, architecture, build, style, visual, copy, todo, ideas docs
├── algos/                 # Offline HTML math/algorithm learning guides (`algos.css`, `highlight.js`, `*.html`)
├── res/                   # Fonts, UI icon atlas, and GLSL shaders (`blur.frag`, `brush_mask.{vert,frag}`, etc.; embedded via C23 #embed)
│   └── res.md             # Resource inventory and format guide
├── src/
│   ├── common.h / .c      # Compiler macros, mem_* allocators, stdc bit/ckdint
│   ├── locus.h / .c       # Workspace bootstrap header & application TU
│   ├── locus/             # CLI parsing and windowed/headless startup (main.c)
│   ├── editor.h / .c      # Map editor canvas & tool-host umbrella header & unity TU
│   ├── editor/            # Canvas pan/zoom/ruler (`canvas.c`), entity/area/object/brush/bundle/grid/light renderer (`render*.c`), curve handles (`curve_*.c`), `tool_panel.c`, `tools/{select*,area*,brush*,path,wall,portal,object*,text,text_edit,light*,prefab_modal}.c`
│   ├── panels.h / .c      # Standalone drawers & modals umbrella header & unity TU
│   ├── panels/            # Drawers/modals (`map/`, `scene/`, `history/`, `assets/`, `new_map/`, `export/`, `prefs/` incl. `palettes.c`, `showcase/`, `light/`) & shared `grid_form`/`print_form`/`palette_grid`
│   ├── map.h / .c         # Map domain umbrella header & unity TU
│   ├── map/               # World grid/presets, `palette.{h,c}`, curves (`curve*.c`), entities (`path/wall/portal/object/text/group/light*/area*/brush*.c`), core map model (`map*.c`, `map_{objects,groups,lights,brushes}.c`), bundles (`bundle*.c`), branching history (`history.c`)
│   ├── io.h / .c          # Pure headless persistence umbrella header & unity TU
│   ├── io/                # Format & report types (`types.h`, `io.{h,c}`), shared S-expr codec (`sexpr/` incl. `brush.c`), `.prefab` v1 (`prefab/`), `.locus` v1 (`locus/`), Dungeondraft v3 (`dd/`), print tiling & presets (`print/`)
│   ├── geom.h / .c        # 2D geometry umbrella header & unity TU
│   ├── geom/              # Dynamic BVH (`bvh.c`), curves & RDP (`curve.c`), paths, polygons (`poly.c`, `poly_sweep.c`), triangulation, booleans, noise (`util.c`), and visibility
│   ├── chrome.h / .c      # Application chrome & workspace shell umbrella header & unity TU
│   ├── chrome/            # Screen slots, view registry, builtin commands (cmds.toml -> cmd_db.{h,c}), config persistence (`cmd_cfg.c`, `session_cfg.c`), `autosave.c`, `file_ops.c`, shortcuts modal, rail (`rail.c`), status/, `perf_hud*.c`, `asset_slot.c`, `workspace.c`, `script.c`
│   ├── session.h / .c     # Headless workspace session hub umbrella header & unity TU
│   ├── session/           # Document/hist_tree ownership, presets/default-layers/prefs cfg, selection, assets_db + pick draft (`assets_pick.c`), tool table, camera/toggles/cursor, `session_topic_*` emission (`session.c`, `io.c`, `select.c`, `assets*.c`, `hist.c`, `map.c`, `layers.c`, `entities*.c`, `entity_props.c`, `curves.c`, `areas.c`, `area_ops.c`, `brushes.c`, `objects.c`, `text.c`, `groups.c`, `lights.c`, `clipboard.c`)
│   ├── assets.h / .c      # Assets database umbrella header & unity TU
│   ├── assets/            # PCK reader, Dungeondraft/loose/prefab scanner (`scan*.c`, `scan_prefab.c`), portable `embed.c`, mmap assets.idx, ranked search, WebP cache & byte-budgeted GPU LRU (`cache_{disk,lru,policy}.c`)
│   ├── ui.h / .c          # UI widget toolkit umbrella header & unity TU
│   ├── ui/                # Retained layout DSL, widgets, overlays, scopes/commands, focus, clipboard, style, file dialog (`ui_file_dialog.c`, `ui_file_dialog_event.c`, `ui_file_preview.c`)
│   ├── engine.h / .c      # Platform/GPU umbrella header & unity TU
│   ├── engine/            # GLFW window, headless EGL, events, GL 4.5 renderer, two-tier telemetry & HW/VRAM (`perf*.c`), fonts (`fonts.c`, `fonts_sys.c`), icons, workers
│   ├── utils.h / .c       # Foundational utilities umbrella header & unity TU
│   └── utils/             # Containers, mmap I/O, S-expr config, JSON (`json*.c`, `json_write.c`), base64 (`b64.c`), image, RNG, str (`str.c`, `strbuf.c`, `str_conv.c`, `str_f64.c`)
├── bench/                 # Isolated per-module CPU & headless EGL GPU/editor benchmark suites (`bench.{h,c}`, `scenes.{h,c}`, `<mod>.c`)
└── test/                  # Unity test harness, per-module suites (*_test.c), fuzz/AFL driver
    ├── corpus/            # Checked-in AFL++ seed corpora per fuzz case
    └── testing.md         # Testing and fuzzing guidelines
```

## Submodules

| Module | Umbrella / TU | Summary | Docs |
| :--- | :--- | :--- | :--- |
| **`common`** | `src/common.h`, `src/common.c` | Base C23/GCC attributes, type-safe `locus_*` macros, `<endian.h>` unaligned `read_u{32,64}_{le,be}`, zero-initializing `mem_*` allocators, `dbg`/`dbgf` macros. | *(covered below)* |
| **`utils`** | `src/utils.h`, `src/utils.c` | General-purpose containers & OS utilities (depends only on `common`): `arr`, `avlx`, `htable`, `hset`, `bits`, `b64`, `config`/`token`, `json`, `fs`, `mfile`/`mread`, `str`, `image`, `color`, `rng`/`hash`, `time`, `err`. | [src/utils.md](../src/utils.md) |
| **`assets`** | `src/assets.h`, `src/assets.c` | Asset catalog & browser backend: Godot PCK v1/v2 reader (`pck`), loose, `.dungeondraft_pack`, & prefab scanner + companion linker (`scan*`, `scan_prefab.c`), portable embedded fallback payloads (`embed.c`), `mmap`-backed binary `assets.idx` (`index`), `~/.locus/assets.cfg` persistence (`cfg`, `cfg_ui`), ranked multi-token search (`query`), priority decode workers + sharded WebP disk cache + byte-budgeted 3-tier GPU LRU & `assets_export_scope` (`cache_disk.c`, `cache_lru.c`, `cache.c`, `cache_policy.c`), and `assets_db` lifecycle/query API (`assets.c`, `assets_ops.c`). | [src/assets.md](../src/assets.md) |
| **`engine`** | `src/engine.h`, `src/engine.c` | OS & hardware abstraction: GLFW HiDPI window + headless EGL (`window.c`, `window_cfg.c`, `headless.c`), 256-slot input queue, GLAD OpenGL 4.5 DSA SSBO quad/mesh renderer (`render_target` MSAA/resolve FBOs, scissor clips, linear/sRGB compositing), GPU 2D HDR lighting/shadows/AO (`light*.c`), two-tier CPU/GPU telemetry, conservative GPU HW classifier & VRAM accounting (`perf.{h,c}`, `perf_hw.c`), hybrid raster/SDF `2048x2048` `GL_R8` font atlas + lazy system font discovery (`fonts.c`, `fonts_sys.c`), embedded HiDPI UI icon atlas (`icons*.{h,c}`), `render_tex_alloc()` + `utils/image` textures, paged GPU tile-atlas allocator (`atlas.{h,c}`), one-shot `worker` threads & persistent priority `worker_pool`. | [src/engine.md](../src/engine.md) |
| **`ui`** | `src/ui.h`, `src/ui.c` | Retained-state widget toolkit with retained 2-pass DSL `ui_layout_tree`, `ui_overlay` popup/modal stack, `ui_capture`/`ui_shortcut`, hierarchical `ui_scope`/`ui_cmd` dispatch & remapping, dark drafting `ui_st` theme (`label`, `button`, `link`, `input`, `list`, `table`, `tree`, `tile_grid`, `tabs`, `checkbox`, `sep`, `section`, `progress`, `splitter`, `slider`, `menu`, `dropdown`, `color`, `modal`, `dialog`, `file_dialog`, `panel`, `scroll`, `tooltip`). | [src/ui.md](../src/ui.md) |
| **`editor`** | `src/editor.h`, `src/editor.c` | Primary `chrome_slot_back` editor canvas (`canvas.c`, `light_quality.c`, `render*.c`, including `render_blur.c`, `render_assets.c`, `render_areas.c`, `render_objects.c`, `render_brush.c`, `render_light*.c`), shared direct curve handles (`curve_*.c`, including `curve_target.c`), left tool-options & reused Inspector host (`tool_panel.c`), `Save as Prefab` modal (`prefab_modal.c`), `Select`/`Area`/`Brush`/`Path`/`Wall`/`Portal`/`Object`/`Text`/`Light` tools (`tools/select*.c`, `tools/area*.c`, `tools/brush*.c`, `tools/{path,wall,portal,object*,text,text_edit}.c`, `tools/light*.c`), strictly isolated from `panels`. | [src/editor.md](../src/editor.md) |
| **`panels`** | `src/panels.h`, `src/panels.c` | Standalone drawers, modals, and secondary views (`map/`, `scene/`, `history/`, `assets/`, `new_map/`, `export/`, `prefs/` including `export.c` and `palettes.c`, `showcase/`, `light/`, plus shared `grid_form`/`print_form`/`palette_grid`) wired via [`session`](../src/session.md) and [`chrome`](../src/chrome.md), strictly isolated from `editor`. | [src/panels.md](../src/panels.md) |
| **`chrome`** | `src/chrome.h`, `src/chrome.c` | View registry & slot/topic fanout (`chrome_show_arg`, `fn.sync`), fixed chrome (`chrome_rail`, `chrome_status`, `chrome_shortcuts`), floating `perf_hud*.c` overlay, `chrome_workspace` coordination, file lifecycle (`file_ops.c`, `autosave.c`, `session_cfg.c`), shared `chrome_asset_slot` helper, `chrome_script` automation, `cmds.toml` command manifest, `~/.locus/locus.cfg` persistence, and status logging. | [src/chrome.md](../src/chrome.md) |
| **`session`** | `src/session.h`, `src/session.c` | Pure headless workspace state hub (zero `ui`/`chrome`/`engine`/`panels`/`editor` includes or link dependencies): owns `map`, `hist_tree`, history-backed mutators (`entities`, `entity_props`, `curves`, `areas`, `area_ops`, `objects`, `text`, `groups`, `clipboard`), document persistence (`io.c`), presets/default layers persistence, `assets_db` + `assets_ctx` + `selected_asset` + live-audition `pick` draft (`assets_pick.c`), active tool metadata, viewport toggles, numeric camera/cursor, `session_tick()`, and `session_topic_*` emission. | [src/session.md](../src/session.md) |
| **`io`** | `src/io.h`, `src/io.c` | Pure headless persistence module (zero `assets`/`engine`/`ui`/`chrome` dependencies): canonical S-expression entity/`map_light_env` codec (`sexpr/`), `.prefab` v1 bundle persistence (`prefab/`), `.locus` v1 map document persistence with header-first probes & portable `(embedded-assets ...)` (`locus/`), bidirectional Dungeondraft v3 `.dungeondraft_map` codec (`dd/`), print-sheet tiling & `(export-presets ...)` (`print/`), and warning/error reporting (`io_report`). | [src/io.md](../src/io.md) |
| **`map`** | `src/map.h`, `src/map.c` | Headless TTRPG map domain model: tagged `map_id` & decoupled `map_asset_ref` (`types`), square/hex grid transforms (`grid`), ISO/US/ANSI paper catalog, built-in/user presets & `(map-presets ...)` codec (`preset`), color palettes (`palette.{h,c}`), curves (`curve*.c`), entity/area/brush models (`path/wall/portal/object/text/group/light*/area*/brush*.c`), group/bundle capture & stamping (`bundle*.c`), branching undo/redo tree with nested tx, LCA jump, bookmarks & soft byte-budget pruning (`history`), multi-level `map`/`map_level`/`map_layer` model with per-level `bvh`, `map_{entities,areas,objects,groups,brushes,validate}.c`, & non-destructive 4-edge `map_resize()` / `map_hist_resize()` (`map_resize`), and 10-slot `~/.locus/locus.cfg` `(default-layers ...)` codec (`map_cfg`). | [src/map.md](../src/map.md) |
| **`geom`** | `src/geom.h`, `src/geom.c` | Standalone 2D geometry library: `pt`, `bbox`, dynamic AABB tree (`bvh`), `mesh`, adaptive curve flattening & iterative RDP (`curve`), path stroke extrusion (`path`), multi-ring polygons with `poly_classify`, disk Minkowski sweep & fBm roughening (`poly`, `poly_sweep`, `util`), Morton Z-order earcut triangulation (`poly_tri`), Martinez-Rueda-Feito boolean operations (`bool`), and CPU 2D visibility polygons (`vis`). | [src/geom.md](../src/geom.md) |
| **`locus`** | `src/locus.h`, `src/locus.c`, `src/locus/main.c` | CLI flag parsing (`getopt_long`) and windowed/headless lifecycle (`engine_populate` -> `engine_init` -> `locus_chrome_init(true)` -> `engine_loop` -> `locus_chrome_close()` + `engine_close`, or `engine_init_headless` -> `locus_chrome_init(false)` -> scripts/shot -> `locus_chrome_close()` + `engine_close`). | [src/locus.md](../src/locus.md) |

```mermaid
flowchart TD
    locus["locus (CLI & bootstrap)"] --> panels
    locus --> editor
    locus --> chrome
    locus --> engine
    locus --> session
    panels["panels (drawers, modals, light)"] --> chrome
    panels --> assets
    panels --> io
    editor["editor (canvas, tool_panel, tools)"] --> chrome
    editor --> io
    chrome["chrome (rail, status, slots, workspace, scripts)"] --> ui
    chrome --> session
    chrome --> io
    session["session (headless state hub)"] --> assets
    session --> map
    session --> io
    io["io (.locus, .prefab, .dungeondraft_map, print)"] --> map
    ui["ui (widgets & layout)"] --> engine
    assets["assets (catalog, PCK, search, cache)"] --> engine
    assets --> utils
    engine["engine (GLFW/EGL / GL 4.5 / FreeType / workers)"] --> geom
    map["map (grid, preset, map, map_cfg, history)"] --> geom
    geom["geom (bvh, curves, paths, poly, bool, vis)"] --> utils
    ui --> utils
    engine --> utils
    engine --> res["res/ (#embed into .rodata)"]
    utils["utils (arr, containers, config, json, image, fs, str, rng)"] --> common["common (macros & mem_*)"]
```

> **Host & log inversion**: `engine` stays strictly below `ui` and `chrome`, driving
> frames through `engine_set_host()`
> (`struct engine_host { event, render, close_req, ctx }`) wired by `locus`
> (`chrome_event()` / `chrome_render()`). Similarly, `ui` stays strictly below
> `chrome`, emitting clipboard copy notifications through `ui_set_log_fn()`
> registered in `chrome_init()`.

## Unity Build Model

Each subsystem compiles **one `.c` file** into `build/obj/<mod>.o` by
`#include`-ing its constituent `src/<mod>/*.c` files in dependency order:

- **Centralized includes**: Individual `src/<mod>/*.h` and `src/<mod>/*.c` files
  do not manage their own `#include`s; dependencies are ordered once in
  `src/<mod>.h` and `src/<mod>.c`.
- **Cycle breaking via `types.h` (never `types.c`)**: `geom/types.h`,
  `map/types.h`, `io/types.h`, `assets/types.h`, `engine/types.h`,
  `session/types.h`, `ui/types.h`, and `chrome/types.h` isolate base
  types/enums/constants so sibling sub-headers—or other modules needing only
  types—can include `<mod>/types.h` without pulling the full `src/<mod>.h`
  umbrella and creating header cycles.
- **Pros**: Fast clean builds, zero per-file `#include` bookkeeping, cross-file
  inlining without LTO, and module-scoped `static` encapsulation without global
  ELF symbol pollution.
- **Watch-out**: Declarations, `static` names, and macros carry across files
  within the same unity TU; `#undef` local helper macros at EOF.

`build/liblocus.a` archives `common.o`, `utils.o`, `geom.o`, `map.o`, `io.o`, `assets.o`,
`session.o`, `ui.o`, `chrome.o`, `panels.o`, `editor.o`, and `engine.o` (which embeds
`res/` assets into `.rodata` via C23 `#embed`). `build/locus`, `build/test/*`, and
`build/bench/*` link against `liblocus.a` (with explicit non-UI/non-engine link
rules in `Makefile` for `test/engine`, `test/session`, and `test/io`).

## Runtime Lifecycle & Threading

### Windowed Mode (default)

1. **`engine_populate()`**: Ensures `~/.locus` exists.
2. **`engine_init()`** (`engine/window.c`): Restores saved `(window ...)`
   geometry/monitor/maximized state from `~/.locus/locus.cfg` (`1280x800` default
   clamped to monitor workarea), opens a resizable, decorated GLFW OpenGL 4.5
   Core window (4x MSAA, `GLFW_SCALE_FRAMEBUFFER`), loads GLAD, compiles
   embedded GLSL 450 shaders, and initializes FreeType, the embedded UI icon
   atlas (`icons_init()`), and `render` buffers.
3. **`chrome_init()` & `engine_set_host()`**: Initializes `ui`/`chrome` views and
   registers `chrome_event()` / `chrome_render()` as the engine host callbacks.
4. **`engine_loop()`**: Renders an initial frame, then blocks in
   `glfwWaitEvents()` (or `glfwWaitEventsTimeout()` until the earliest
   `engine_wake_at()` deadline) with zero idle CPU/GPU wakeups until input,
   timer expiry, or `engine_redraw()` (`glfwPostEmptyEvent()`) fires.
5. **`chrome_close()` & `engine_close()`**: Detaches host callbacks, tears down
   `chrome`/`ui`, saves windowed geometry/monitor/maximized state to
   `~/.locus/locus.cfg`, and frees GL/GLFW resources.

### Headless EGL Capture Mode

Activated by `-H`/`--headless`, `-S`/`--size`, `-x`/`--scale`, `--no-msaa`,
`-s`/`--script`, `-e`/`--eval`, `-o`/`--shot`, `--dpi`, or `--software`:

1. **`engine_init_headless()`** (`engine/headless.c`): Acquires an offscreen
   OpenGL 4.5 Core context via `EGL_PLATFORM_DEVICE_EXT` (`eglQueryDevicesEXT`
   with discrete/integrated/software GPU selection, falling back to
   `EGL_PLATFORM_SURFACELESS_MESA`), binds an offscreen `render_target` sized to
   `size * scale`, and initializes subsystems without touching `~/.locus`,
   followed by `chrome_init()` and `engine_set_host()`.
2. **Script & capture execution**: Runs `--script` (`chrome_script_run_file()`),
   `--eval` (`chrome_script_run_mem()`), and/or `--shot` (`engine_step()` +
   `engine_capture()` + `image_save_opts()`).
3. **`chrome_close()` & `engine_close()`**: Detaches host callbacks and tears down
   UX, UI, headless `render_target`, GL, and EGL.

### Worker Threads & Pools (`engine/threads.{h,c}`)

- `worker_cpu_count()` queries `_SC_NPROCESSORS_ONLN` (minimum `1`; no fixed
  core count requirement or CPU pinning).
- `worker_spawn(fn, ctx)` starts a single on-demand `pthread`, polls
  cooperative cancellation via `worker_cancelled()`, marks `worker_done()`, and
  calls `engine_redraw()` to wake `engine_loop()`. Wait/teardown uses
  `worker_join()` or `worker_free()` (signals cancel, joins, and frees).
- `worker_pool_alloc(opts)` manages a persistent (optionally `.lazy`) priority
  thread pool (`worker_prio_high` drained ahead of `worker_prio_normal`),
  supporting `worker_pool_push()`, in-place queue pruning via
  `worker_pool_filter()`, non-blocking result draining via `worker_pool_poll()`
  / `worker_pool_pending()` with automatic `engine_redraw()` wakeups, and
  `worker_pool_stop()` / `worker_pool_free()` teardown.

## Frame Pipeline: Consumptive Events & Layered Batch Rendering

Every active tick in `engine_step_frame()` / `engine_step()` runs two phases:

1. **Event Phase (`chrome_event()`)**:
   - Windowed GLFW callbacks (or `ev_inject_*` synthetic helpers in scripts and
     tests) populate a 256-slot per-frame queue (`events.io.queue`) of key,
     UTF-8 `ev_text`, mouse button, and fractional scroll events plus mouse
     delta state (`events_clear()` resets at end of wait/step).
   - `chrome_event()` dispatches in priority order: `ui_overlay_event()` (returns
     early if `ui_overlay_has_modal()`) -> scoped command dispatch
     (`ui_cmd_dispatch()`) -> `rail` -> `status` -> `left` slot -> `right`
     slot -> `back` slot.
   - Widgets iterate unconsumed events (`ev_next_key`, `ev_next_text`,
     `ev_next_button`, `ev_next_scroll`) and call `ev_consume_*()` (which
     zeroes `ev->type` in place). Focused or hovered panels swallow remaining
     key/mouse events in `ui_panel_event_consume()`.

2. **Render Phase (`render_clear()` -> `chrome_render()` -> `render_draw()`, or
   wrapped in `render_target_begin()`/`end()` in headless mode)**:
   - Drawing is staged on CPU per pass (`render_pass_cap = 4`) into
     `pass->buf[layer]` (`128` max layers), storing `gpu_quad` instances,
     `gpu_mesh_vert`/`uint32_t` mesh geometry, and coalesced `render_cmd` ranges
     (`render_cmd_quad_prim`, `render_cmd_quad_tex`, `render_cmd_quad_font`,
     `render_cmd_mesh`, `render_cmd_light_composite`, `render_cmd_light_tiles`)
     for hardware `glScissor` clips
     (`render_clip_push`/`pop`, max depth `16`), `render_blend` modes, and texture
     bindings.
   - Callers bracket draw calls with `render_layer_push(n)` /
     `render_layer_pop()`; layers flush sequentially `[0, layers.max)` with
     `GL_FRAMEBUFFER_SRGB` and linear premultiplied blending (default
     `render_blend_over`: `GL_ONE, GL_ONE_MINUS_SRC_ALPHA`) without depth
     testing, preserving exact intra-layer submission order.
   - `chrome_render()` draws `chrome_slot_back` (full area beside `rail` and above
     `status`) first, calls `render_layer_push_max()` to draw `rail`, `status`,
     `left`, and `right` overlay panels, then draws active
     `ui_overlay_render()` popups/modals and `ui_tooltip_render()` before
     `render_draw()` uploads quads to an SSBO (`glDrawArrays`) and meshes to
     VBO/EBO (`glDrawElementsBaseVertex`) via OpenGL 4.5 DSA.
   - `render_target` provides nested offscreen MSAA + resolved `GL_TEXTURE_2D`
     FBOs (`srgb8`, `rgba8`, `rgba16f`, `r8` formats; optional 8-bit stencil)
     for headless captures, HDR lighting, and cached render passes.
   - **Hybrid font atlas (`engine/fonts.c`)**: FreeType shelf-packs hinted
     raster glyphs (scaled by `engine_scale()`) and `FT_RENDER_MODE_SDF`
     glyphs (`48` px base) into a single `2048x2048` `GL_R8` `GL_TEXTURE_2D`
     atlas.

## Coordinate Systems

| Space | Type | Origin & Units | Purpose |
| :--- | :--- | :--- | :--- |
| **World Space** | `struct pt` / `struct bbox` (`double`) | Y-down grid-cell units (`1.0` = 1 square side or 1 hex flat-to-flat width). `[0..W] × [0..H]` defines the grid/print frame; overhanging art is permitted. | Authoritative map geometry, `geom/bvh` spatial indexing, and `map_resize()` / `map_hist_resize()` non-destructive 4-edge shifts. |
| **Logical UI / Area Space** | `struct rect engine_area()` (`int64_t unit`) | Top-left `(0, 0)` in device-independent pixels (DIPs): uses `win_dim` when framebuffer differs from window size, or `viewport / engine_scale()` when `win_dim == viewport`. | All `ui_layout`, widget hit-boxes, and `render_*` calls without an explicit projection. |
| **Viewport Space** | `struct dim engine_viewport()` | Physical framebuffer pixels (`width x height`). | OpenGL `glViewport`, `u_viewport` uniform, and hardware `glScissor` rects. |
| **Physical / Clip Space** | `float` screen coords -> `vec2 ndc` | Top-left `(0, 0)` physical pixels mapped in shaders to `[-1, +1]` X/Y NDC with flipped Y. | Projected on CPU in `double` precision (`(pos - proj.origin) * scale` via `render_xform_init()`) before storing `float` SSBO/VBO coordinates. |

**World-to-screen rendering idiom**: Map views compute the visible world
`struct bbox` from `engine_area()` and camera `(center, zoom)`, convert that
bounding box to a `struct render_proj`, and push it with `render_proj_push()`
(or pass `.area` in `render_*_opts`) before submitting `double` world-space
coordinates. Because `render.c` / `render_prim.c` project `(pos - proj.origin) *
scale` in `double` precision on the CPU, zoomed-in or large world coordinates
transform cleanly into physical screen coordinates without precision loss or
shader camera matrices.

## Heritage: Extraction from Legion

Locus was extracted from **Legion**, whose pre-extraction state is preserved in
local git history at commit `12e8300` (`259a73d~1`, prior to `259a73d Clear up
for locus`). Several existing mechanisms originate from Legion's architecture
and explain otherwise surprising hooks:

- **Removed client/server & simulation pools**: Earlier `threads_profile_*` and
  `threads_pool_*` pools (along with removed `save_ring`, `utils/net`,
  `utils/user`, and `locus/config.c`) powered Legion's decoupled
  simulation/network proxy (`proxy_*`) before Locus simplified to one-shot
  `worker` threads (later complemented by the lightweight `worker_pool` for
  async asset decoding).
- **Build-time `gen` & `db`**: Earlier assembly `.incbin` resource tables came
  from Legion's build-time asset compiler (`src/gen`), which generated C headers
  and assembly into `src/db/gen/` before Locus migrated to C23 `#embed`.
- **UX slot bitmask gap**: `chrome_slot` skips `1U << 2` because Legion had a fourth
  dockable slot (`chrome_slot_right_sub`) paired with `chrome_view_state.parent`.

When a design decision or half-removed hook is unclear, inspect the pre-extraction
git history (`git show 12e8300:<path>`) rather than external directories.

## Workspace Skills

Task-specific playbooks live under `.agents/skills/`:

| Skill | Scope |
| :--- | :--- |
| [`stage-loop`](../.agents/skills/stage-loop/SKILL.md) | End-to-end roadmap stage execution, `[design]` approval gate, subagent checkpoints, review gate, and `--no-ff` merge. |
| [`debug`](../.agents/skills/debug/SKILL.md) | `Gemini Carbon (High)` diagnosis and fixes for non-trivial bugs, fuzz/AFL failures, sanitizer crashes, and hangs. |
| [`code-review`](../.agents/skills/code-review/SKILL.md) | Four-track pre-gate and on-demand code review checklists (Correctness, Integration/Reuse, Simplification, Visual). |
| [`sync-docs`](../.agents/skills/sync-docs/SKILL.md) | Synchronizing markdown docs and workspace skills with code changes and verifying relative links. |
| [`backlog`](../.agents/skills/backlog/SKILL.md) | Adding, updating, or promoting actionable TODOs in `docs/todo.md` and parked notes in `docs/ideas.md`. |
| [`new-test`](../.agents/skills/new-test/SKILL.md) | Adding module/component unit tests, fuzzers, AFL targets, and mutation checks. |
| [`afl-fuzz`](../.agents/skills/afl-fuzz/SKILL.md) | Coverage-guided AFL++ campaigns, multi-round fuzz-fix loops, and crash/hang triage. |
| [`add-resource`](../.agents/skills/add-resource/SKILL.md) | Adding `#embed` fonts, UI icons, or shaders and validating with `make icons` / `make shaders` / `make check`. |
| [`new-view`](../.agents/skills/new-view/SKILL.md) | Creating `chrome` views, slot vs. fixed-chrome layout, focus registration, and `chrome_elem_fn`. |
| [`ui-capture`](../.agents/skills/ui-capture/SKILL.md) | Headless EGL screenshots, S-expression automation scripts, and visual inspection. |
