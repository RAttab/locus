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

## Perf — Architectural CPU, GPU/Shader & Adaptive Quality Optimizations

- **`[design]` Architectural optimization & auto-adaptive quality plan (`engine`,
  `geom`, `map`, `io`, `assets`, `ui`, `editor`, `panels`, `res/shaders`)**:
  - **Stage 1 (`Bench`) baseline anchors** (Ryzen 9 7900X + RX 7800 XT
    `/dev/dri/renderD128`, `.bench/`):
    - `Cows` (`debug_2026-12-29_12-03-43.txt`, `1280×800` headless): `pan_lit`
      `5.85 ms` (`gpu=5.76 ms`, `light_accum=5.16 ms`, `canvas_flush=0.08 ms`,
      `dirty=0x1f`), `zoom_lit` `6.23 ms` (`dirty=0x1f`), `light_drag` `5.59 ms`
      (`light_accum=5.20 ms`, `dirty=0x30` confirming static-light rebake),
      `object_move` `6.41 ms`, `static_hover_lit` `0.45 ms` (`72` draws,
      `dirty=0x00`), `cold_light_and_export` `17.26 ms`, `brush_and_area_bool`
      `11.85 ms` (`gpu=10.18 ms`, `27` brush uploads).
    - Synthetic (`medium_cows` / `large_dungeon`): `pan_lit` `12.24` / `13.67 ms`
      (`pan_unlit` `0.35` / `1.11 ms`), `light_drag` `11.94` / `13.33 ms`
      (`dirty=0x30`), `sun_drag` `13.55` / `13.75 ms`, `portal_toggle` `14.54` /
      `18.26 ms` (also unnecessarily dirties `H` heights), `blur_below_pan`
      `6.06 ms` (`blur_below=5.45 ms`), `static_hover_lit` `0.41` / `1.14 ms`
      (`769` draws), `brush_and_area_bool` `27.27` / `27.66 ms`
      (`gpu=24.33` / `25.56 ms`), `assets_drawer_scroll_search` `24.97 ms`.
    - Isolated GPU & low-resource / software OpenGL (`engine_gpu`):
      `light_dyn_1` `1.07 ms` dGPU / `12.06 ms` 2-CU iGPU (`light_denoise=6.67 ms`)
      / `26.14 ms` `llvmpipe` (`light_denoise=16.37 ms`), `light_dyn_5` `2.22` /
      `34.91 ms`, `light_static_50l_500w` `18.63` / `259.13 ms`,
      `light_heights_250` `17.10` / `327.54 ms`, `render_quads_10k` `0.90` /
      `3.43 ms`.
    - CPU outliers: `io/locus_save_load_mem` `320.04 ms` (vs
      `utils/sexp_tokenize_locus` `~2 ms` & `sexp_write_f64_50k` `~5 ms`,
      isolating domain/map reconstruction), `assets/query_fuzzy_50k` `114.21 ms`
      (vs `utils/str_fuzzy_osa_50k` `~3.7 ms`), `map/brush_dab_smooth` `17.95 ms`,
      `geom/bvh_build_10k` `11.64 ms`, `geom/vis_poly_512_walls` `11.22 ms`.
  - **Hard invariants & targets**:
    - *No-Surprises WYSIWYG visual fidelity*: editor-only optimizations may
      reduce resolution or sampling fidelity (while print/export always renders
      at full oracle quality), **never** omit or drop visible lighting features
      (shadows, AO, roof blocking, lights). Keep `editor_render_export_parity`
      and `make oracle-deep-fuzz` green.
    - *Workload-aware smoothness*: occasional spikes on heavy structural map
      edits are acceptable; interactive operations (pan, zoom, drag, hover,
      brush) should feel fluid (soft targets: `60+ FPS` / `<16 ms` on large
      `60×60` 50-light maps, `120+ FPS` / `<8 ms` on medium Cows-class maps).
    - *Low-resource GPU & software OpenGL (`llvmpipe`) usability*: Locus must
      remain interactive on low-end/integrated GPUs (`make bench-igpu`) and
      software OpenGL (`make bench-sw`) via suitable live degradation mechanics
      (down to `0.25x` lightmap scale, reduced march steps / simplified live
      shadow/denoise quality during interaction while keeping WYSIWYG feature
      visibility and full `1.0x` oracle print/image export).
  - Rank structural bottlenecks directly from Stage 1 (`Bench`) baselines and
    flamegraphs, prioritizing **lossless architectural & caching wins first**:
    - Fix `editor_light_on_session_change()` setting `rt->dirty.env = true` on
      `session_topic_lights` (which triggers `render_light_set_env()` ->
      `light_dirty_static()` and currently defeats `dyn_light_id` drag
      isolation on every light-drag frame).
    - Decouple continuous pan and zoom from full lighting invalidation and
      per-zoom-step GL texture destruction/reallocation in
      [`src/editor/render_light.c`](../src/editor/render_light.c) and
      [`src/engine/light.c`](../src/engine/light.c) (world-space / overscan
      cached lightmap & height scrolling, resize hysteresis).
    - Eliminate wasted work on static hover (`ev_mouse_move_fn()` unconditional
      `engine_redraw()`, per-frame `editor_light_check_heights_tex()` and
      `editor_light_sync_sources()` asset scans, redundant full-canvas albedo
      re-rendering when scene/camera are clean).
    - Eliminate per-drag-frame CPU spikes spotted by `large_dungeon/light_drag`
      flamegraphs: avoid full `select_tree_sync()` + `font_measure()` item-tree
      rebuilds on every drag step in `chrome_event` and avoid full-level
      `map_validate()` / `map_validate_level_entities()` hash-table rebuilds on
      every `session_move_entities()` drag update (e.g., incremental or
      debug-only/tx-commit validation).
    - Add BVH spatial culling to `editor_render_entities()`
      ([`src/editor/render_entities.c`](../src/editor/render_entities.c)) and
      `light_cull_pack_src()`
      ([`src/engine/light_cull.c`](../src/engine/light_cull.c)), and narrow
      `editor_mesh_cache_invalidate()` so single-entity moves do not wipe every
      cached mesh on the level.
    - Optimize hottest shader loops in
      [`res/shaders/light_accum.frag`](../res/shaders/light_accum.frag) (5–15×
      `eval_obj_visibility_rays` height marches, `32×128` roof transit loops,
      redundant second `eval_walls_soft` / `eval_sun_roof_walls_joint` passes)
      and [`res/shaders/light_ao.frag`](../res/shaders/light_ao.frag)
      (un-culled linear wall loop), plus reduce per-pass buffer orphaning in
      `render_orphan_reserve()` and per-stamp GL state save/restore in
      `light_gl_stamp_height()`.
  - Spec **auto-adaptive live editing quality & software / constrained-GPU setup**
    built atop Stage 1's always-on Tier-1 frame timer and `engine_gl_info()`:
    - Zero-reallocation dynamic sub-viewport lightmap scaling (`1.0x` → `0.75x`
      → `0.5x` → `0.25x`) triggered with hysteresis on consecutive slow
      interactive frames, smoothly settling back to full target scale once
      interaction stops.
    - **Software-only OpenGL (`llvmpipe`) & old/integrated/constrained GPU
      setup**: auto-detect `engine_gl_info().is_software`, low VRAM budgets, and
      sustained GPU frame pressure to select conservative live defaults
      (starting at lower lightmap scale such as `0.5x`/`0.25x`, reduced raymarch
      steps, live hard-wall / single-ray object shadow / denoise degradation
      during active interaction—note `light_denoise` alone is 55–63% of dynamic
      light frames on iGPU/`llvmpipe`—smaller MSAA/LRU texture caps, and
      optional live settle-to-full-quality when idle), without ever dropping
      visible lighting features or altering full `1.0x` oracle print/image
      export.
    - Expose `Auto` / `1.0x` / `0.5x` / `0.25x` (and low-resource/software
      override) in `Preferences → General` while always keeping offscreen
      print/image export at full `1.0x` oracle quality.
- **`[neon]` Implement ranked architectural CPU, GPU/shader & adaptive quality wins
  (`engine`, `geom`, `map`, `io`, `assets`, `ui`, `editor`, `panels`, `res/shaders`)**:
  - Implement approved lossless architectural, caching, culling, and shader
    optimizations in atomic checkpoints, followed by auto-adaptive live quality
    and software / constrained-GPU setup.
  - Verify statistically significant before/after deltas via
    `make bench-compare` (including `Cows.locus`), `make bench-igpu`, and
    `make bench-sw`, record updated `.bench/` trend entries, and pass
    `make check`, `make visual`, and `make oracle-deep-fuzz`.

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
- **LLM code-smell auditor — heavier & parser-level follow-up passes
  (`scripts/check-smells.py`)**:
  Extend the advisory token-based v1 auditor in
  [`scripts/check-smells.py`](../scripts/check-smells.py) (which already covers
  `file_size`, `func_size`, `nesting`, `param_count`, `shared_params`,
  `static_cluster`, `passthrough`, `step_comments`, `reentrancy_bool`,
  `layering`, and α-renamed `clones`) with deferred heavier/noisier passes if
  real review pain calls for them:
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
