# Working List & Backlog (`todo.md`)

Ordered execution plan to shore up Locus's foundations before building the map
editor. Each stage heading starts with a short, descriptive name representing
the work (e.g. `Render`, `Editor`), used as the branch name (lowercase) and
commit prefix (`<Stage>: ...`). Remove items once completed (delete the stage
section when empty). Tasks are tagged by execution tier (see
[`AGENTS.md`](../AGENTS.md) and
[`stage-loop`](../.agents/skills/stage-loop/SKILL.md)):

- **`[hydrogen]`** (`flash_lite`): Pure mechanical deletions, include sweeps,
  renames, syntax/attribute passes, and formatting runs.
- **`[neon]`** (`flash`): Nontrivial C implementation, build/Makefile wiring,
  bug fixes, unit test authoring, and mutation verification.
- **`[design]`** (`pro` / Carbon `high`): Architectural spike, API header spec,
  or naming table settled with human approval before handing implementation off
  to `[neon]` or `[hydrogen]`.

---

## Render — Reuse Geom Math in Renderer

- **`[neon]` Audit `engine/render*.c` to reuse or extend `geom` math utilities (`engine/render*`)**:
  - Inspect [`src/engine/render.c`](../src/engine/render.c),
    [`src/engine/render_prim.c`](../src/engine/render_prim.c),
    [`src/engine/render_mesh.c`](../src/engine/render_mesh.c), and
    [`src/engine/render_text.c`](../src/engine/render_text.c) for hand-rolled
    2D vector, rotation, bounding-box, projection, and midpoint math that can
    reuse existing [`src/geom/types.h`](../src/geom/types.h) helpers (`pt_*`,
    `bbox_*`) or promote clean shared 2D math helpers into `geom`.
  - Refactor call sites without changing renderer behavior, add tests for any
    new `geom` math helpers, and verify `make check` and `make fuzz-san`.

---

## Lighting — 2D Lighting & Height-Aware Shadows

- **`[design]` Lighting & shadows learning artifact + renderer architecture**:
  - Start by generating an educational design artifact walking through 2D
    lighting and shadow techniques in OpenGL 4.5 (reviewed section-by-section
    before implementation).
  - Design renderer support for:
    - **Wall light occlusion** (wall segments blocking light via visibility
      polygons / shadow geometry / stencil masking).
    - **Object-layer shadows** (casting shadows from a rendered layer of
      objects / silhouettes).
    - **Height-aware shadow length** (using light height and object height to
      determine shadow projection length and soft falloff).
  - Settle concrete `engine/render` API specs, FBO/shader passes (`rgba16f`
    lightmap, `r8`/stencil shadow masks), and follow up with `[neon]` items.
- **`[neon]` Implement approved 2D lighting & shadow passes**:
  - Implement wall occlusion, object-layer shadow casting with height-driven
    shadow lengths, and HDR lightmap compositing in `src/engine/`, with
    headless pixel, visual `ui-capture`, and fuzz tests.

---

## UI — Modernize UI Toolkit, Icons & Visual Review Gate

- **`[design]` UI modernization, new editor widgets, SVG icons, & tooltips**:
  - Evaluate SVG rasterization options (lightweight C library vs. build-time
    rasterized assets) and design an embedded/runtime icon library API for
    pulling crisp DPI-scaled icons.
  - Design image/icon support in [`ui_button`](../src/ui/ui_button.h) and
    [`ui_label`](../src/ui/ui_label.h) (icon-only, text-only, icon+text layout,
    tinting/disabled states).
  - Design universal tooltip support across all interactive widgets (revisiting
    optional tooltip fields on `struct ui_widget` vs. helper registration,
    accounting for static vs. dynamic text and struct size).
  - Design missing desktop/editor widgets leveraging the new SDF primitives:
    - **Progress bars** (determinate & indeterminate, for exports and background
      `worker` tasks).
    - **Modal dialog boxes** (dimmed backdrop, focus trap, confirm/cancel/alert
      flows for New Map, Export, and unsaved-changes prompts).
    - **Checkboxes & toggle buttons** (snap-to-grid, occluder flags, layer
      visibility/lock, active tool states).
    - **Sliders & numeric scrubbers** (opacity, stroke width, rotation, light
      radius/height/intensity).
    - **Dropdown / combo selectors & popup/context menus** (blend modes, font
      faces, grid presets, right-click actions).
    - **Color swatches / color picker** (fills, tints, light/halo colors).
    - **Separators & collapsible inspector sections** (organizing dense tool and
      property panels).
  - Define visual refresh parameters in [`ui_style.c`](../src/ui/ui_style.c)
    using `render_rect()` SDF primitives (rounded corners, inset borders,
    spacing, focus/hover polish).
- **`[neon]` Implement UI modernization, new widgets, & visual review `ux_script` suite**:
  - Implement the approved SVG/icon library, button/label image support,
    universal tooltips, new widgets (progress bar, modals, checkboxes, sliders,
    dropdowns/menus, color picker, collapsible sections), and rounded-corner /
    border styling across `src/ui/` and `src/ux/ux_showcase.c`.
  - Create a curated set of headless `ux_script` capture scripts covering all
    widgets, modal overlays, states (idle, hover, focus, active, disabled,
    scrolled, tooltip), and 1×/2× HiDPI scales so they can be run routinely as
    part of the review gate.

---

## Test — Harness Watchdog, AFL++ Isolation & Seed Corpora

- **`[neon]` Isolate AFL++ from hardware GPU & tune exec timeouts (`Makefile`, `test/`)**:
  - Add `LIBGL_ALWAYS_SOFTWARE=1` to `AFL_ENV` in [`Makefile`](../Makefile) so
    headless GL fuzz targets such as `ux_fuzz`
    ([`test/ux/ux_test.c`](../test/ux/ux_test.c)) run on Mesa `llvmpipe`
    instead of opening `/dev/dri/renderD128` (`amdgpu`), preventing rapid
    open/`SIGKILL` churn from triggering `gpu_sched`/`amdgpu` kernel lockups.
  - Wire explicit `-t <ms>+` AFL++ timeouts (e.g. `500+`–`1000+` ms for
    `ux_fuzz`/`render_fuzz`, `100+` ms for `str_fuzz`/`token_fuzz`) and update
    [`.agents/skills/afl-fuzz/SKILL.md`](../.agents/skills/afl-fuzz/SKILL.md)
    and [`test/testing.md`](../test/testing.md) so slow inputs do not trigger
    constant auto-calibrated 20–40 ms timeout `SIGKILL`/respawn storms.
  - Verify `ux_fuzz` runs cleanly under `LIBGL_ALWAYS_SOFTWARE=1` with a short
    AFL++ smoke campaign confirming minimal timeouts and no hardware DRM opens,
    then run `make check` and `./scripts/check-docs.sh`.
- **`[neon]` Extend timeout watchdog to all test cases (`test/`)**:
  - Generalize the background watchdog thread in
    [`test/fuzz.{h,c}`](../test/fuzz.c) and
    [`test/runner.c`](../test/runner.c) so `--timeout <ms>` guards every
    registered `test_case(...)` as well as each `test_fuzz_next()` iteration
    (disabled under `--afl` and `--timeout 0`), printing the exact hung case
    name (and fuzz iter/seed/repro when inside a fuzz loop) before calling
    `abort()`.
  - Account for slow headless EGL / Valgrind cases cleanly, update
    [`test/testing.md`](../test/testing.md), and verify with a live timeout
    mutation test plus `make check`.
- **`[neon]` Generate seed corpora (`test/corpus/<case>/`) for AFL++ campaigns**:
  - Add minimal valid binary/text seed files under `test/corpus/` so `make
    afl-<mod>` starts with valid parser and decoder coverage instead of a single
    `\0` byte—prioritizing `image_fuzz` (tiny valid PNG RGB/RGBA/Gray/Palette/
    16-bit/Adam7, lossless & lossy WebP, and JPEG seeds), `config_fuzz`,
    `token_fuzz`, and `script_fuzz`.
  - Verify measurable bitmap coverage growth across seeded campaigns and ensure
    `make fuzz-san` and `make check` stay green.

---

## Utils — Cleanup

- **`[hydrogen]` Evaluate & remove unused `utils/heap` slab allocator (`utils/heap`)**:
  - [`src/utils/heap.{h,c}`](../src/utils/heap.h) has zero production callers
    outside [`test/utils/heap_test.c`](../test/utils/heap_test.c). Confirm no
    upcoming `editor`/`qtree` need for stable 32-bit `mremap` offsets, then
    remove `src/utils/heap.{h,c}`, `test/utils/heap_test.c`, their entries in
    `src/utils.{h,c}` and `test/utils_test.c`, and sync docs (`src/utils.md`,
    `docs/architecture.md`, `AGENTS.md`).

---

## Algos — Visual Shader Algorithm Reference

- **`[neon]` Generate shader algorithm reference (`algos/shaders.html`)**:
  - Author a self-contained offline HTML guide (inline SVG diagrams + native
    MathML, matching [`algos/polygons.html`](../algos/polygons.html)) covering
    Locus's GLSL 450 shaders: [`quad.vert`](../res/shaders/quad.vert) SSBO quad
    pulling/padding/rotation, [`quad_prim.frag`](../res/shaders/quad_prim.frag)
    analytic SDFs (rounded boxes, capsules/caps, circles/rings/cones/dual-zone
    halos, inset strokes), [`quad_font.frag`](../res/shaders/quad_font.frag)
    hybrid raster vs. SDF glyphs & halos, [`mesh.frag`](../res/shaders/mesh.frag)
    `fwidth(v_edge)` ribbon AA, and sRGB/linear premultiplied compositing.
  - Register `shaders.html` in [`algos/index.html`](../algos/index.html) (with
    the standard `← Index` header link) and verify diagrams visually with
    `rsvg-convert`.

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
- **Curves & patterned strokes (`engine/render`)**: Bézier/spline flattening
  into anti-aliased extruded triangle ribbons with arc-length repeating textures
  and curved area boundaries on top of `geom` and `render_poly()`/`render_path()`.
- **Core map primitives & tools**:
  - **Areas** (polygon/rect/freeform rooms & terrain, holes, textured fills)
  - **Lines** (walls, paths, variable-width textured strokes, occluder flags)
  - **Objects** (transformed stamp instances)
  - **Texts** (scalable map labels & annotations)
  - **Lighting & Shadows** (light placement/editing tools, occluder flags, and
    light/object height properties built on the `Lighting` renderer stage)
- **Save format (`docs/format.md`), undo/redo, & export**: Specify human-readable
  `.locus` `utils/config` S-expression schema in `docs/format.md`, wire command
  history + toolbar New/Open/Save, and implement print-DPI PNG + VTT wall/light
  export.
