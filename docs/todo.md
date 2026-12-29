# Working List & Backlog (`todo.md`)

Ordered execution plan to build the Locus map editor from its completed
foundations. Each stage heading starts with a single short word representing
the work (e.g. `Map`, `Workspace`, `Curves`), used as the lowercase git branch
name and commit prefix (`<Stage>: ...`). Remove items once completed (delete
the stage section when empty). Tasks are tagged by execution tier (see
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

## Guides — Non-Print Alignment Guides & Symmetry

- **`[design]` Non-print guide model, snapping & mirror symmetry (`map/guide`,
  `session`, `editor`)**:
  - Spec map-level non-printed guide primitives (horizontal/vertical/angled
    infinite lines, segments, circles/arcs, and map-center / cell-center
    markers) excluded from print/image export and lighting, stored per-map or
    per-level with visibility/lock/snap toggles.
  - Spec guide snapping (intersections, axes, midpoints, radial angles) and
    symmetry/mirror mode (mirroring strokes, curves, walls, portals, objects,
    and transforms across one or more active guide axes, plus radial symmetry
    around a center marker).
- **`[neon]` Guide storage, persistence & snap queries (`map/guide`, `session/guides`)**:
  - Implement `src/map/guide.{h,c}`, undoable guide CRUD in
    `src/session/guides.c`, `.locus` save/load support, and world-space guide
    snap queries integrated with [`src/editor/canvas.c`](../src/editor/canvas.c)
    and unit tests.
- **`[neon]` `Guides` tool, map-center helpers & live symmetry mirroring (`editor`, `chrome`)**:
  - Add the `Guides` tool & canvas overlay (quick map-center crosshairs,
    draggable H/V/angled alignment lines, color/label/lock controls, and status
    bar visibility/snap toggle), plus live mirror/symmetry previews and
    mirrored commits across drawing and placement tools.
  - Add a visual stress-corpus capture script
    (`test/chrome/captures/guides_stress.cfg`, verified via `make visual`)
    covering map-center markers, angled/intersecting alignment lines, guide
    snapping readouts, and mirrored curve/wall/portal/object previews at `1x`
    & `2x`.

---

## Polish — First-Time User UI Critique & Ergonomics

- **`[design]` Novice-user UX critique across all views, icons & workflows
  (`chrome`, `panels`, `editor`, `docs/visual.md`)**:
  - Walk through every drawer, modal, toolbar, status bar, context menu, and
    creation/editing workflow across `src/{chrome,panels,editor}/` and
    [`src/chrome/cmds.toml`](../src/chrome/cmds.toml) from the perspective of a
    first-time user with no prior knowledge of Locus internals.
  - Identify confusing or jargon-heavy wording, cryptic abbreviations,
    inconsistent terminology, ambiguous or weak icons
    ([`res/icons/manifest.toml`](../res/icons/manifest.toml)), hidden or overly
    complex multi-step workflows, and missing visual affordances or empty-state
    guidance.
  - Settle concrete copy, icon, and workflow simplification specs and expand
    [`docs/visual.md`](visual.md) (and [`docs/chrome.md`](chrome.md) where
    relevant) with a canonical terminology reference.
- **`[neon]` Apply UI copy, icon & workflow simplifications (`res/icons`, `chrome`,
  `panels`, `editor`)**:
  - Implement approved wording, tooltip, menu, hint, icon, and ergonomic
    workflow fixes across `src/{chrome,panels,editor}/`, regenerate
    `res/icons/atlas.webp` / `src/chrome/cmd_db.{h,c}`, and verify all affected
    visual captures via `make visual`.
- **`[neon]` Roll out `?` help tooltips across all drawers & modals (`ui`, `panels`,
  `editor`, `chrome`)**:
  - Add multi-line `ui_field(..., .help = ...)` / `ui_help(...)` tooltips
    ([`src/ui/ui_help.h`](../src/ui/ui_help.h),
    [`src/ui/ui_builder.h`](../src/ui/ui_builder.h)) to all remaining tool
    drawers (`Select`, `Area`, `Path`, `Wall`, `Portal`, `Object`, `Text`,
    `Terrain Brush`, `Guides`), side drawers (`Map`, `Scene`, `History`,
    `Assets`), and modals (`New Map`, `Preferences`, `Export`), matching the
    concise plain-language style established in the `Lighting` drawer.
  - Verify layout alignment and zero label/control clipping at `1x` & `2x`
    across `make visual`.

---

## Perf — Codebase Performance & Benchmarking Pass

- **`[design]` Hot-loop inventory & CPU/GPU benchmarking suite spec (`bench`,
  `engine`, `geom`, `map`, `io`, `assets`, `ui`, `editor`, `res/shaders`)**:
  - Audit `src/{utils,geom,map,io,assets,ui,editor,engine}/` and `res/shaders/`
    to catalog hot CPU loops (geometry/BVH/booleans/triangulation, map rebuilds
    & serialization, asset search/decode/upload, UI layout/hit-testing, canvas
    submission) and hot GPU passes (height stamping, mips, AO, light accum,
    bilateral denoise, composite, blur-below, and UI/canvas quads).
  - Design a lightweight reusable benchmarking tool-suite (`bench/` +
    `make bench`) aimed at surfacing problem spots and tracking performance
    trends over time across both CPU workloads and headless EGL GPU/shader
    passes (`GL_TIME_ELAPSED` timer queries on dense synthetic maps):
    - **Confounding-variable controls**: core pinning, CPU governor / turbo /
      thermal & GPU steady-state warm-up checks, interleaved/randomized A/B
      run ordering, cache-hot vs. cache-cold isolation, deterministic seeds,
      explicit GPU sync fences, and captured machine/build metadata.
    - **Statistical rigor & trend history**: full distribution reporting
      (median, MAD/IQR, p5/p50/p95/p99, trimmed mean, bootstrap CIs,
      non-parametric A/B significance tests, outlier/noise flags, allocations,
      and draw-call/batch counts) plus commit-keyed history storage for
      longitudinal regression and trend tracking.
    - **Hardware counters & flamegraphs (`perf`)**: integrate Linux `perf stat`
      hardware/system metrics (cycles, IPC, L1/LLC cache misses, branch
      mispredictions, page faults, context switches) and `perf record -g`
      flamegraph generation for both benchmark runs and live/scripted editor
      sessions on large maps to visually pinpoint call-stack hotspots.
  - Spec an unattended continuous/overnight optimization loop (analogous to
    `afl-fuzz`, e.g., a workspace skill + driver script) that benchmarks,
    identifies top hotspots, verifies candidate wins against statistical
    significance + `make check` / `make visual` / lighting oracle, and logs
    trend deltas.
  - Spec a toggleable in-app live performance & VRAM HUD (`engine`, `assets`,
    `editor`, `chrome`) covering:
    - **VRAM usage gauge & breakdown**: tracked byte totals across asset GPU
      LRU ([`src/assets/cache.c`](../src/assets/cache.c)), paged `GL_R8` brush
      chunk atlas ([`src/editor/render_brush.c`](../src/editor/render_brush.c)),
      lighting & offscreen render targets
      ([`src/engine/light_gl.c`](../src/engine/light_gl.c),
      [`src/engine/render_target.c`](../src/engine/render_target.c)),
      font/icon atlases ([`src/engine/fonts.c`](../src/engine/fonts.c),
      [`src/engine/icons.c`](../src/engine/icons.c)), and SSBOs/VBOs
      ([`src/engine/render.c`](../src/engine/render.c)), alongside optional
      driver VRAM queries (`GL_NVX_gpu_memory_info` / `GL_ATI_meminfo`) where
      available.
    - **Frame timing histogram & per-stage breakdown**: rolling frame-time
      histogram / stacked timeline combining CPU wall-clock scopes and
      double-buffered/ring-buffered `GL_TIME_ELAPSED` GPU timer queries (no
      mid-frame stalls) broken down by stage (events/UI layout, mesh/geometry
      cache rebuild, brush atlas uploads, canvas draw submission, height/AO/
      light-accum/denoise/composite passes, blur-below, and UI/swap).
- **`[neon]` Implement CPU & GPU/shader benchmarking suite, trend store & baseline
  (`bench`, `Makefile`, `.agents/skills`)**:
  - Build the approved benchmarking library, confounding-variable harness,
    statistical reporter / A/B comparator, `perf` hardware-counter & flamegraph
    capture helpers, commit-keyed trend log, `Makefile` targets, and overnight
    perf-loop driver/skill.
  - Author initial micro/macro benchmark suites covering the cataloged CPU hot
    loops and headless EGL shader/render passes (dense maps with hundreds of
    objects/walls/portals/lights, roofed areas, soft penumbras, and large asset
    drawers) and record the initial reproducible CPU + GPU baseline.
- **`[neon]` Live VRAM gauge & per-stage frame-timing histogram HUD (`engine`,
  `assets`, `editor`, `chrome`)**:
  - Instrument GPU memory accounting in
    [`src/engine/textures.c`](../src/engine/textures.c),
    [`src/engine/render_target.c`](../src/engine/render_target.c),
    [`src/engine/light_gl.c`](../src/engine/light_gl.c),
    [`src/engine/render.c`](../src/engine/render.c),
    [`src/assets/cache.c`](../src/assets/cache.c), and
    [`src/editor/render_brush.c`](../src/editor/render_brush.c), plus
    asynchronous ring-buffered GPU timer queries and CPU stage timers in
    [`src/engine/engine.c`](../src/engine/engine.c) /
    [`src/editor/render.c`](../src/editor/render.c).
  - Render the toggleable VRAM gauge (with category breakdown) and rolling
    frame-timing histogram (with stacked per-stage CPU/GPU breakdown) in the
    chrome overlay without perturbing idle frame cost when disabled; add unit
    tests covering accounting invariants (alloc/free symmetry) and timer ring
    wrap-around.
- **`[design]` Architectural optimization plan (`engine`, `geom`, `map`, `io`,
  `assets`, `ui`, `editor`, `res/shaders`)**:
  - Review the measured CPU and GPU/shader baselines to rank structural
    bottlenecks, prioritizing **architectural improvements over
    micro-optimizations** (e.g., algorithmic/spatial-index complexity,
    caching & dirty-region invalidation, render-pass / shader pipeline
    restructuring, draw-call batching, and async decode/upload architecture)
    where the largest durable gains live.
- **`[neon]` Implement ranked architectural CPU, GPU/shader & memory improvements
  (`engine`, `geom`, `map`, `io`, `assets`, `ui`, `editor`, `res/shaders`)**:
  - Apply the approved architectural improvements (and iterate via the
    continuous overnight perf loop) without sacrificing correctness, visual
    fidelity, or code clarity.
  - Verify statistically significant before/after benchmark deltas, trend-log
    updates, `make check`, `make visual`, and lighting oracle differential
    fuzzing.

---

## Backlog

- **Polish Preferences → General tab (`panels/prefs`)**:
  Revisit the layout, visual grouping, spacing, and copy of the first
  Preferences tab (`General`, [`src/panels/prefs/ui.c`](../src/panels/prefs/ui.c)
  / [`src/panels/prefs/prefs.c`](../src/panels/prefs/prefs.c))—organizing units,
  canvas/display toggles (`Highlight Tint`, `Non-Print Frame`), performance
  (`Texture Cache`, `Lightmap Scale`), and persistence (`Map Backups`,
  `Autosave`) into clean sections with consistent control alignment and visual
  polish per [`docs/visual.md`](visual.md) (sketching an HTML/SVG mock first).
- **Uniform preset controls & string import/export (`chrome`, `panels`, `editor`, `map`, `io`)**:
  - Extract a single consistent preset-selector bar pattern (dropdown +
    `Update` / inline `Save As` / `Manage…` affordances, state syncing, and
    built-in vs. user labeling) shared across every preset picker outside
    Preferences—`New Map` ([`src/panels/new_map/new_map.c`](../src/panels/new_map/new_map.c)),
    `Map` palette ([`src/panels/map/map.c`](../src/panels/map/map.c)),
    `Export` ([`src/panels/export/export.c`](../src/panels/export/export.c)),
    `Light` tool Ambiance ([`src/editor/tools/light_tabs.c`](../src/editor/tools/light_tabs.c)),
    and `Lighting` drawer ([`src/panels/light/light.c`](../src/panels/light/light.c)).
  - Add single-preset string export/import (versioned S-expression or compact
    copy-paste string via clipboard/dialog) for sharing presets across map
    ([`src/map/preset_cfg.c`](../src/map/preset_cfg.c)), lighting
    ([`src/map/light_preset.c`](../src/map/light_preset.c)), export
    ([`src/io/print/preset.c`](../src/io/print/preset.c)), color palette
    ([`src/map/palette.c`](../src/map/palette.c)), and default-layer
    ([`src/map/map_cfg.c`](../src/map/map_cfg.c)) presets, wired into
    Preferences (`src/panels/prefs/`) with name-collision handling and
    validation errors on malformed input.
- **Canvas eyedropper / screen color picker in color dialog (`ui`, `engine`, `editor`)**:
  Add an eyedropper button to the `ui_color` popover
  ([`src/ui/ui_color.h`](../src/ui/ui_color.h),
  [`src/ui/ui_color_pop.c`](../src/ui/ui_color_pop.c)) that enters a temporary
  pick mode, reads the rendered pixel color under the cursor (via a lightweight
  1×1 framebuffer readback or cached canvas snapshot in
  [`src/engine/engine.h`](../src/engine/engine.h) /
  [`src/editor/render.c`](../src/editor/render.c)), shows a live color swatch
  preview while hovering the map, commits the sampled color on click (or
  cancels on `Esc` / right-click), and updates recent swatches.
- **Emissive / light-source objects (`map/object`, `io`, `engine`, `editor`)**:
  Allow tagging individual `map_object` instances (braziers, torches, lanterns,
  glowing runes, portals) as light emitters / non-shadow-casting via a per-object
  flag in [`src/map/object.h`](../src/map/object.h) (persisted in `.locus` and
  `.prefab` via [`src/io/`](../src/io/)): skip tagged objects during the
  `editor_ent_heights_only` shadow-caster pass
  ([`src/editor/render_objects.c`](../src/editor/render_objects.c),
  [`src/editor/render_light.c`](../src/editor/render_light.c)) so they never
  block their own point lights or receive self-AO, optionally composite them as
  self-illuminated / unshadowed above dark ambient (or attach a linked
  `map_light`), and expose the toggle in the `Object` and `Select` inspectors.
- **Multiple roof heights per level (`engine`, `editor`, `res/shaders`)**:
  Replace the single level-wide `env.roof_height` + `R8` `roof_mask`
  ([`src/editor/render_light.c`](../src/editor/render_light.c),
  [`src/engine/light.h`](../src/engine/light.h),
  [`res/shaders/light_accum.frag`](../res/shaders/light_accum.frag),
  [`res/shaders/light_denoise.frag`](../res/shaders/light_denoise.frag)) with
  discrete per-height roof buckets (e.g., `RGBA8` for up to 4 heights or an `R8`
  `GL_TEXTURE_2D_ARRAY` for up to 8 heights) derived per roofed `map_area` from
  the max finite `layer->shadow_h` of its visible wall ops (avoiding
  `GL_LINEAR` height-ramp artifacts at roof borders). Evaluate overlapping roof
  planes in `eval_roof_sun_vis()`, seal each wall against its own `w_h` in
  `wall_vertical_occ()`, update `eval_roof_transit_ray()` per bucket, and add
  multi-height scenes to
  [`test/engine/light_oracle_test.c`](../test/engine/light_oracle_test.c).
- **Portal-free wall cuts / openings (`map/wall`, `map/area`, `editor`)**:
  Allow cutting open gaps (archways, broken walls, doorways without a placed
  door/window asset) directly into standalone walls
  ([`src/map/wall.h`](../src/map/wall.h), [`src/map/wall.c`](../src/map/wall.c))
  and area perimeter wall ops
  ([`src/map/area.h`](../src/map/area.h),
  [`src/map/area_extrude.c`](../src/map/area_extrude.c)) without placing a
  `map_portal`—reusing the existing span-carving, `wall_end` cap placement, and
  light-wall extraction pipeline, with interactive span/split editing in
  [`src/editor/tools/wall.c`](../src/editor/tools/wall.c) /
  [`src/editor/tools/area.c`](../src/editor/tools/area.c) and full undo/redo
  coverage.
- **Icons for remaining keyboard and mouse shortcuts & hints (`res/icons`, `ui`, `chrome`)**:
  Extend the build-time `{<icon>}` / `{<icon>:<text>}` hint tokens and icon/keycap
  badges (already active in status bar Live Hints via
  [`src/chrome/cmds.toml`](../src/chrome/cmds.toml) →
  [`scripts/update-cmds.py`](../scripts/update-cmds.py) →
  [`src/chrome/status/hints.c`](../src/chrome/status/hints.c)) across the `?` shortcut
  reference modal ([`src/chrome/shortcuts.c`](../src/chrome/shortcuts.c)), menus
  ([`src/ui/ui_menu.c`](../src/ui/ui_menu.c)), and tooltips
  ([`src/ui/ui_tooltip.c`](../src/ui/ui_tooltip.c)), adding any remaining mouse
  and key icons to [`res/icons/manifest.toml`](../res/icons/manifest.toml).
- **VTT export (`map/export`)**: Export Universal VTT (`.dd2vtt`) and
  FoundryVTT packages carrying rendered map images alongside wall occluders,
  portals, light sources, and grid metadata.
- **Code formatting guidelines (`docs/style.md`)**: Audit and expand the
  formatting rules in [`docs/style.md`](style.md) (wrapping, spacing, alignment,
  bracing, declarations, comments, and GLSL formatting) and run a consistency
  pass across `src/`, `test/`, and `res/shaders/` (evaluating automated check
  tooling if helpful).
- **LLM code-smell & duplication auditor (`scripts/check-smells.py`, `Makefile`,
  `code-review`)**:
  - Build an advisory stdlib-Python audit script (`scripts/check-smells.py`,
    reusing the C23 lexer from
    [`scripts/check-style.py`](../scripts/check-style.py), with `--changed`,
    `--summary`, and ranked top-N hotspot output) to catch myopic LLM edits
    across `src/`:
    - **Token-shingle clone detector**: α-rename local variables/params (keeping
      keywords, types, and callees), hash rolling `K`-token windows
      (`K ≈ 28..40`), merge adjacent hits into maximal duplicate blocks, and
      rank cross-file/cross-function clusters.
    - **Layering / hoisting detector**: flag `>= 15`-line `static` functions in
      higher modules (`map`, `io`, `session`, `editor`, `panels`) that reference
      zero owning-module symbols and only operate on lower-layer types (`geom`,
      `utils`, `engine`).
    - **Reinvented `static` utility clustering**: group `static` helpers by
      shared suffix + arity/return type (`*_u32_in`, `*_hset_cleanup`,
      `*_fire_hooks`, `*_dist2`).
    - **Size, nesting & parameter-sprawl hotspots**: report `.c` files `> ~700`
      lines, functions `> ~60` lines or `> 3` nesting levels, `>= 6` flat
      params, and sibling `static` helpers repeating `>= 4` shared params
      (`*_ctx` candidates).
    - **Magic literals & single-caller wrappers**: flag non-trivial repeated
      numeric literals / hardcoded array loop bounds (outside `constexpr` and
      `style.c`) and 1–3 line single-caller pass-through `static` wrappers
      (skipping address-taken callbacks).
  - Keep it advisory (wired as an optional Make target and fed into Track B/C
    of [`code-review`](../.agents/skills/code-review/SKILL.md), not blocking
    `make check`), suppressing intentional structural idioms (`switch` dispatch
    tables, `ui_layout` DSL blocks, `*_free`/`*_cleanup` shims) and tuning
    thresholds against `src/` for a crisp, high-signal report.
- **Consistent `engine_has_gl()` handling across render calls (`engine`)**: Audit
  every `render_*`, `render_target_*`, `render_light_*`, `render_tex_*`,
  `font_*`, and `icon_*` entry point so non-GL mock mode (`!engine_has_gl()`)
  follows one uniform contract—staging CPU command/state work consistently
  (instead of mixing early no-ops, synthetic texture IDs, and arbitrary
  placeholder draws like `render_light_composite()`), with explicit tests
  covering each entry point under `engine_test_init()`.
- **Procedural roofs & smart 9-slice tilesets (`assets` / `map`)**: Explore
  indexing and rendering Dungeondraft `textures/roofs/` (`edge`/`hip`/`ridge`/
  `tiles`) and `textures/tilesets/smart*` auto-tile sheets once core editor
  areas and walls are in place.
