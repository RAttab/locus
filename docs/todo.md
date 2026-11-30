# Working List & Backlog (`todo.md`)

Ordered execution plan to shore up Locus's foundations before building the map
editor. Each stage heading starts with its shorthand (`Build`, `Utils`,
`Normalize`, `UI`, `Engine`, `Tests`, `Docs`), used as the branch name (lowercase) and
commit prefix (`<Stage>: ...`). Remove items once completed (delete the stage
section when empty). Tasks are tagged by execution tier (see
[`AGENTS.md`](../AGENTS.md) for subagent routing):

- **`[hydrogen]`** (`flash_lite`): Pure mechanical deletions, include sweeps,
  renames, syntax/attribute passes, and formatting runs.
- **`[neon]`** (`flash`): Nontrivial C implementation, build/Makefile wiring,
  bug fixes, unit test authoring, and mutation verification.
- **`[design]`** (`pro` / Carbon `high`): Architectural spike, API header spec,
  or naming table settled with human approval before handing implementation off
  to `[neon]` or `[hydrogen]`.

---

## Engine — `engine` Desktop Modernization

*Convert the fullscreen game shell into an event-driven desktop editor shell.*

- **`[design]` Investigate removing GLFW for native Linux windowing**:
  - Evaluate replacing `glfw3` with a direct Wayland / X11 + EGL/GLX +
    `xkbcommon` backend *before* writing windowed mode, resize, and clipboard
    code so platform integration is implemented once.

- **`[design]` -> `[neon]` Windowed desktop app, DPI-fixed UI, & resize reflow**:
  - Switch from primary-monitor fullscreen to a standard, resizable desktop
    window with OS clipboard integration (`ui_clipboard`).
  - Decouple `engine_area()` from `viewport.w / 240` so UI coordinates map 1:1
    to window space, UI font size stays fixed across resizes, `ev_mouse_convert()`
    (`src/engine/events.c:219`) matches `engine_area()` exactly, and `ux` slots /
    `ui_layout` containers reflow cleanly on resize.

- **`[design]` -> `[neon]` Render-as-needed loop & one-time worker threads**:
  - Switch `engine_loop()` from fixed 60 Hz polling to event-blocking +
    dirty/timer invalidation (e.g., caret blink) so idle CPU/GPU usage is zero.
  - Replace Legion's CPU-pinned persistent thread pools (`src/engine/threads.{h,c}`)
    with on-demand one-shot worker threads (dropping the `>= 4` core assertion).

- **`[design]` -> `[neon]` Flexible proportional & multi-size font system**:
  - Replace static uniform-cell monospace font arrays (`src/engine/fonts.c`,
    `render.c`, and `ui` cell-grid assumptions) with variable-width glyph
    metrics (advance/bearing/kerning) and multi-size glyph atlases or SDF/MSDF
    *(superseding `fonts_face_pt()`'s broken binary search at `fonts.c:136`)*.

- **`[neon]` Add headless `engine` unity test suite (`test/engine_test.c`)**:
  - Add `test/engine_test.c` + `test/engine/*_test.c` (registered in `TEST ?=`)
    covering pure-logic and headless engine subsystems (geometry/types,
    event routing & mouse coordinate projection, render layer/batching logic,
    font glyph metrics/layout, and worker threads).

---

## Tests — Granular Test Cases & Fuzzing Utilities

- **`[neon]` Split monolithic test cases into per-function unit tests**:
  - Break up oversized `test/<mod>/*_test.c` cases so each test function
    targets a single function of the component under test (keeping multi-call
    behavioral tests where cross-function invariants matter), and document the
    guideline in [`test/testing.md`](../test/testing.md).

- **`[design]` -> `[neon]` Add fuzzing utilities to `test/test.{h,c}` & fuzz tests**:
  - Add reusable deterministic-seed fuzz helpers in `test/test.{h,c}` (e.g.,
    CLI `--seed` / `--iters` flags, random byte/string/range generators, and
    automatic seed/reproducer printing on failure).
  - Add targeted fuzz cases for parsers, serializers, and stateful containers
    (`str`, `token`, `config`, `save`, `htable`, `hset`, `bits`, `heap`,
    `ring`, `ui_input`, `ui_focus`).

---

## Docs — Agent Skills & Pre-Editor Doc Sync

- **`[hydrogen]` Add workspace skills & refresh docs**:
  - Create `.agents/skills/<name>/SKILL.md` runbooks (`new-test`, `add-resource`,
    `new-view`) matching the finalized test harness, `#embed`, and `ux` patterns.
  - Update `AGENTS.md`, `docs/*.md`, and `src/*.md` to reflect all
    completed foundation changes (sound/net/symbol/res.S removal, `utils.h`,
    windowed render-on-demand engine, flexible fonts).

---

## Editor — Locus Editor Roadmap (Post-Foundation)

*Parked until foundation stages (`Build` through `Docs`) are complete:*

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
