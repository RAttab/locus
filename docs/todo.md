# Working List & Backlog (`todo.md`)

Ordered execution plan to shore up Locus's foundations before building the map
editor. Each stage heading starts with its shorthand (`Build`, `Utils`,
`Normalize`, `UI`, `Engine`, `Tests`, `Capture`, `Docs`, `Render`), used as the
branch name (lowercase) and commit prefix (`<Stage>: ...`). Remove items once
completed (delete the stage section when empty). Tasks are tagged by execution
tier (see [`AGENTS.md`](../AGENTS.md) for subagent routing):

- **`[hydrogen]`** (`flash_lite`): Pure mechanical deletions, include sweeps,
  renames, syntax/attribute passes, and formatting runs.
- **`[neon]`** (`flash`): Nontrivial C implementation, build/Makefile wiring,
  bug fixes, unit test authoring, and mutation verification.
- **`[design]`** (`pro` / Carbon `high`): Architectural spike, API header spec,
  or naming table settled with human approval before handing implementation off
  to `[neon]` or `[hydrogen]`.

---

## Docs — Agent Skills & Pre-Editor Doc Sync

- **`[neon]` Add workspace skills (`.agents/skills/<name>/SKILL.md`)**:
  - `new-test`: Unity per-module runners (`test/<mod>_test.c` +
    `test/<mod>/<comp>_test.c`, `t_<comp>_*`, `test_case`/`test_fuzz_case`),
    `test/fuzz.h` (`test_fuzz_open`/`input`/`steps`, `test_fuzz_op_t`),
    `test_stderr_read`/`clear`, `test_tmp_dir`, mutation checks, and
    `make test/san/valgrind/fuzz/afl-<mod>`.
  - `add-resource`: C23 `#embed` (`--embed-dir=.`), `glslang --glsl-version 430`
    validation, hybrid raster/SDF fonts (`font_load_mem`), `res/res.md`
    updates, and `make shaders` / `make check`.
  - `new-view`: `enum ux_view`, `ux_slot` vs. fixed-chrome `ux_slot_nil`,
    `ux_view_def` including optional `.fn.elem` (`ux_elem_fn`) for scriptable
    `(pos <view>.<elem>)` lookups, `ui_widget` / `ui_focus_register_n` /
    `ui_panel` 3-layer contract, and `test/ux/ux_test.c` coverage.
  - `ui-capture`: Headless CLI (`-H/--headless`, `-S/--size`, `-x/--scale`,
    `--no-msaa`, `-s/--script`, `-e/--eval`, `-o/--shot`, `--dpi`,
    `--software`), dotted S-expression script syntax (`(ux.reset/show/hide/toggle)`,
    `(pos <view>[.<elem>] [(<dx> <dy>)])`, `(mouse.*)`, `(key.*)`, `(scroll ...)`,
    `(shot ...)`), and reading captured PNG/WebP/JPEG outputs for visual checks.
- **`[neon]` Sync repo docs to finalized foundation**:
  - [`AGENTS.md`](../AGENTS.md): Remove `src/res.S`/Opus/ALSA/CPU-pinned
    threads/240-column/`symbol` references; add `arr`/`image`; update `Common
    Commands` (`make check`, `san`, `fuzz`, `fuzz-san`, `afl-*`, `analyze`,
    module test targets) and stage list.
  - [`docs/architecture.md`](architecture.md): Replace obsolete fullscreen,
    `GL_TEXTURE_2D_ARRAY`, `threads_init` / 4-core CPU-pinned pools, 60 Hz
    loop, 64-slot event queue, 5-type renderer, and 240-column UI docs with
    windowed HiDPI DIPs, event-driven `glfwWaitEvents*`, one-shot `worker`s,
    hybrid raster/SDF font atlas, `prim_line`/`prim_tri`/`tex`/`font` +
    `render_target`, `utils/{arr,image}`, `engine/{window,headless}.c`,
    `ux/ux_script.c`, and headless EGL capture mode.
  - [`docs/build.md`](build.md): Fix fullscreen/`sched_setaffinity`/4-core
    notes, add optional `afl-gcc-fast`/`afl-fuzz`, document `fuzz*`/`afl-*`
    targets and `FUZZ_ITERS`/`AFL_ARGS`/`CASE`, and update `test-ring`/`rng`
    examples to module targets.
  - [`res/res.md`](../res/res.md): Update the `font` shader entry from
    `sampler2DArray` / `vs_bg` to the `2048x2048` `GL_R8` hybrid raster/SDF
    `sampler2D` atlas (`halo`/`sdf` attributes).
  - [`docs/project.md`](project.md), [`docs/copy.md`](copy.md),
    [`docs/style.md`](style.md), [`README.md`](../README.md), and `src/*.md`:
    Clear remaining `res.S`/`DB_RES`/`.S`/sounds/60 Hz/monospace leftovers,
    refresh `project.md` Current Status, add `fuzz`/`afl` to `style.md`
    Makefile sections, and verify consistency across `src/*.md`.

---

## Render — Rendering Primitives & Architecture Review

- **`[design]` Audit `engine/render` primitives & OpenGL 4.3 pipeline**:
  - Review [`src/engine/render.h`](../src/engine/render.h),
    [`src/engine/render.c`](../src/engine/render.c),
    [`src/engine/shaders.c`](../src/engine/shaders.c), and `res/shaders/*`
    against modern 2D OpenGL 4.3 best practices before building editor map
    primitives on top of them.
  - Evaluate CPU-tessellated `GL_LINES`/`GL_TRIANGLES` vs. instanced SDF /
    analytic anti-aliased primitives (variable-width strokes, caps/joins,
    circles, rounded rects), vertex/SSBO streaming & batching across
    `render_layer`s, premultiplied alpha / sRGB compositing across FBOs, and
    extensibility for textured fills, stamps, clipping/masks, and 2D lighting
    & shadows.
  - Recommend concrete improvements with complexity/benefit tradeoffs and
    follow up with `[neon]` implementation items for any approved changes.

---

## Editor — Locus Editor Roadmap (Post-Foundation)

*Parked until foundation stages above are complete:*

- **User config & window state persistence (`~/.locus/config`)**: Save and
  restore window position, size, maximized/windowed state, and monitor across
  sessions using `utils/config` so Locus re-opens where it was last closed
  (with safe clamping when monitors change).
- **Grid + print DPI coordinate system (`editor/coord`)**: Replace Legion's
  `top.area.sector` `struct coord` (`src/editor/coord.{h,c}`, including its
  `1 <<` shift-width and half-open/closed rect bugs) with a print-map coordinate
  model based on grid squares and target DPI.
- **Spatial index (`qtree`)**: Repair or rewrite uncompiled
  `src/utils/qtree.{h,c}` around the new coordinate system with isolated unit
  tests.
- **Canvas & viewport (`editor` + `ux_view_editor`)**: Panning,
  cursor-anchored zoom, grid overlay, and world <-> screen projection.
- **Layer management**: Ordered layer stack + inspector panel (visibility,
  lock, opacity, reordering, groups).
- **Assets database**: Built-in + `~/.locus` asset scanner/index, dynamic
  texture loading, and searchable browser panel.
- **Core map primitives & tools**:
  - **Areas** (polygon/rect/freeform rooms & terrain, textured fills)
  - **Lines** (walls, paths, variable-width textured strokes, occluder flags)
  - **Objects** (transformed stamp instances)
  - **Texts** (scalable map labels & annotations)
  - **Lighting & Shadows** (light sources, 2D visibility/shadow casting, falloff)
- **Save format (`docs/format.md`), undo/redo, & export**: Specify `.locus`
  binary schema in `docs/format.md`, wire command history + toolbar New/Open/Save,
  and implement print-DPI PNG + VTT wall/light export.
