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
- **`[design]`** (`Gemini Carbon (High)` for algorithmic/shader/cross-cutting
  architecture; `flash` for pattern-following UI/CRUD specs): Architectural
  spike, API header spec, or naming table settled with human approval before
  handing implementation off to `[neon]` or `[hydrogen]`.

---

## LightAPI — Unify `render_light` & Tiled Cache Interface

- **`[design]` Unify `render_light` and `render_light_cache` behind a single
  `engine/light.h` facade**:
  - Fold the tiled static lightmap cache (`render_light_cache`) into
    `struct render_light` as an engine-internal mode (`opts.tiled` /
    `opts.cache`), renaming the single-target solver privately inside
    [`src/engine/`](../src/engine.md) (`light_pass`) so callers hold one handle
    and one set of submission, invalidation, solve, and composite entrypoints
    (`render_light_*`).
  - Unify height stamping through the nullable `stamp_fn` callback on
    `render_light_solve()` (keeping `render_light_obj_{layer,tex,poly}` valid
    both inside `stamp_fn` and for direct-mode engine tests/oracles), and make
    `render_light_wall_{path,poly}` work identically in direct and tiled modes.
- **`[neon]` Migrate `engine`, `editor`, `bench`, and tests to the unified
  `render_light` API**:
  - Eliminate all `if (use_cache)` forks, dual `rt->rl`/`rt->cache` pointers,
    and duplicate `editor_light_sync_rt()` / `editor_light_sync_cache()` paths
    in [`src/editor/render_light.c`](../src/editor/render_light.c),
    [`src/editor/render_light_tiles.c`](../src/editor/render_light_tiles.c),
    and [`src/editor/render_blur.c`](../src/editor/render_blur.c).
  - Update [`test/engine/light_test.c`](../test/engine/light_test.c),
    [`test/editor/light_test.c`](../test/editor/light_test.c),
    [`bench/engine.c`](../bench/engine.c), and docs.

---

## Smells — Repo-Wide Code Smell Sweep

- **`[neon]` Re-run `make smells` across the entire codebase**:
  - Run `python3 scripts/check-smells.py --all` across `src/`, `res/shaders/`,
    `bench/`, and `test/` to pick up hits from the newly added
    `literal_array_bound` and `early_return` rules alongside existing
    `nesting`/`param_count`/`shared_params`/`clones` hotspots, triage by
    payoff vs churn, and clean up actionable findings.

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

## Backlog

- **Polish Preferences → General tab (`panels/prefs`)**:
  Revisit the layout, visual grouping, spacing, and copy of the first
  Preferences tab (`General`, [`src/panels/prefs/ui.c`](../src/panels/prefs/ui.c)
  / [`src/panels/prefs/prefs.c`](../src/panels/prefs/prefs.c))—organizing units,
  canvas/display toggles (`Highlight Tint`, `Non-Print Frame`), performance
  (`Texture Cache`, `Lighting Quality`, `Draft While Editing`), and persistence
  (`Map Backups`, `Autosave`) into clean sections with consistent control
  alignment and visual polish per [`docs/visual.md`](visual.md) (sketching an
  HTML/SVG mock first).
- **Uniform preset controls & string import/export (`chrome`, `panels`, `editor`, `map`, `io`)**:
  - Extract a single consistent preset-selector bar pattern (dropdown +
    `Update` / inline `Save As` / `Manage…` affordances, state syncing, and
    built-in vs. user labeling) shared across every preset picker outside
    Preferences—`New Map` ([`src/panels/new_map/new_map.c`](../src/panels/new_map/new_map.c)),
    `Map` palette ([`src/panels/map/map.c`](../src/panels/map/map.c)),
    `Export` ([`src/panels/export/export.c`](../src/panels/export/export.c)), and
    `Light` tool Ambiance ([`src/editor/tools/light_tabs.c`](../src/editor/tools/light_tabs.c)).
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
- **Audit & simplify generation-counter (`*_gen`) invalidation (`map`, `assets`,
  `session`, `engine`, `editor`, `panels`, `ui`)**:
  Audit all monotonic generation counters and `had_pending` / cache-busting
  paths for subtle stale-cache bugs, missed bumps, cross-tier churn, or
  unnecessary invalidation across
  [`src/assets/assets.h`](../src/assets/assets.h) (`assets_db_gen`,
  `assets_db_tex_gen`, `assets_db_canvas_tex_gen`, `thumbs.gen`, `frame.gen`,
  `viewport_gen`), [`src/map/map.h`](../src/map/map.h) (`tree_gen`, `edit_gen`,
  `cut_gen`, per-entity `.gen`),
  [`src/session/session.h`](../src/session/session.h) (`session_pick_gen`),
  [`src/engine/light.h`](../src/engine/light.h) (`roof_gen`, `rt_gen`),
  [`src/editor/internal.h`](../src/editor/internal.h) (albedo, heights, sources,
  roof, blur, mesh, and tree caches),
  [`src/panels/export/plan.c`](../src/panels/export/plan.c), and
  [`src/ui/ui_cmd.h`](../src/ui/ui_cmd.h) (`ui_cmd_gen`). Evaluate structural
  improvements to reduce boilerplate and coupling (e.g., unifying overlapping
  `*_gen` polling with typed invalidation topics/versions or a shared cache-key
  pattern).
- **Optimize Valgrind test runtime (`test/`, `Makefile`)**:
  Profile per-case Valgrind wall-clock timings across the slowest headless-GL
  suites ([`test/editor/light_test.c`](../test/editor/light_test.c),
  [`test/engine/light_test.c`](../test/engine/light_test.c),
  [`test/panels/`](../test/panels_test.c),
  [`test/chrome/`](../test/chrome_test.c)) to cut `make check` tail latency
  without losing leak or uninitialized-read coverage—e.g., sharing headless EGL
  contexts across sibling cases where isolation allows, reducing redundant
  multi-iteration pixel/readback loops under Valgrind (or `valgrind.h`
  `RUNNING_ON_VALGRIND` / smaller test viewports), and auditing `Makefile`
  Valgrind flags.
- **Generic CSR / jagged-bucket container (`utils/csr`, `engine`, `assets`, `session`, `editor`)**:
  Add a lightweight `csr(T)` container (`struct csr_row { uint32_t off, len; }`,
  `csr_reset()`, `csr_count()`, `csr_build()`, `csr_push()`, `csr_row_ptr()`,
  `csr_row_len()`, `csr_free()`) in `src/utils/csr.h` with isolated unit tests in
  `test/utils/csr_test.c`, mirroring `arr(T)` for 2-pass count → prefix-sum →
  scatter dense-row tables. Adopt it across
  [`src/engine/light_cull.c`](../src/engine/light_cull.c) (`wall_grid`),
  [`src/assets/scan_link.c`](../src/assets/scan_link.c) (replacing `entry_count`
  temporary per-row `arr` heap allocations), and evaluate unifying other
  jagged-bucket builders ([`src/session/objects.c`](../src/session/objects.c),
  [`src/editor/tools/select_tree.c`](../src/editor/tools/select_tree.c)) while
  keeping GPU SSBO slices (`light_cull_ao_grid()`) explicit.
- **LLM code-smell auditor — heavier & parser-level follow-up passes
  (`scripts/check-smells.py`)**:
  Extend the advisory token-based v1 auditor in
  [`scripts/check-smells.py`](../scripts/check-smells.py) (which already covers
  `file_size`, `func_size`, `nesting`, `param_count`, `shared_params`,
  `static_cluster`, `passthrough`, `step_comments`, `reentrancy_bool`,
  `literal_array_bound`, `layering`, and α-renamed `clones`) with deferred
  heavier/noisier passes if real review pain calls for them:
  - **Magic literals & hardcoded loop bounds**: flag non-trivial repeated
    numeric literals / hardcoded array loop bounds outside `constexpr`,
    `style.c`, lookup tables, and test fixtures with low-noise allowlisting.
  - **Scope-aware `sizeof(type)` check**: flag `sizeof(type)` when a matching
    local variable or parameter is already in scope (preferring `sizeof(var)` /
    `sizeof(*ptr)`).
  - **Optional inline suppression & semantic checks**: evaluate `// smell:`
    opt-out tags and parser/AST-backed checks (dead struct fields, unused
    parameters across TUs, type-aware hoisting).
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
