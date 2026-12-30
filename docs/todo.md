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

Settled design: [ADR-0024](adr/0024-perf-lighting-cache-quality-and-vram-lru.md).
Benchmark deltas logged per checkpoint in [`docs/perf_log.md`](perf_log.md).

- **`[neon]` CP-1 — Lossless dirty-flag, hover, drag-CPU & asset-gen fixes
  (`engine`, `map`, `assets`, `session`, `ui`, `editor`, `panels`)**:
  - Restore `dyn_light_id` isolation (`map_light_env_eq` / `light_env_eq` +
    `roof_gen`, plus `Select` single-light drag isolation).
  - Add granular `session_light_edit` domain delta (fixing `portal_toggle`,
    `shadow_h == 0` brushes, and upper-level edits); decouple `assets_db->gen`
    from UI profile edits & debounce `assets.cfg` (fixing
    `assets_drawer_scroll_search`).
  - Deduplicate sub-DIP mouse moves (`ev_mouse_move_fn`), bump `tex_gen` on LRU
    evictions, retain `rt->albedo`, and fast-skip clean printable layers in
    `editor_ent_unlit_screen`.
  - Add `m->tree_gen` + lazy `select_tree_sync()` + `O(1)` `ui_tree_intrinsic()`;
    replace `O(N^2)` `map_validate_level_bvh_leaves()` with `O(1)` bijection +
    SWAR `map_brush_count_nz()` + targeted `map_validate_entity()` on coalesced
    drag steps; add per-entity mesh cache generations and directional 1-px brush
    chunk `border_sig[8]`.
- **`[neon]` CP-2 — Spatial culling, hot shader loops & GL streaming
  (`engine`, `editor`, `res/shaders`)**:
  - Add BVH spatial culling in [`src/editor/render_entities.c`](../src/editor/render_entities.c)
    and [`src/engine/light_cull.c`](../src/engine/light_cull.c) (plus sun
    frustum culling and `16×16` AO wall binning).
  - Optimize [`res/shaders/light_ao.frag`](../res/shaders/light_ao.frag),
    [`res/shaders/light_accum.frag`](../res/shaders/light_accum.frag) (single-pass
    walls & joint roof, `GL_RG8` `(min, max)` roof mip leaping, 2×2 max-mip
    object raymarch pre-check, division hoisting), and
    [`res/shaders/light_denoise.frag`](../res/shaders/light_denoise.frag)
    (uniform spatial LUT, integer `texelFetch`, empty-mip skip, scissored dyn
    denoise).
  - Replace per-pass buffer orphaning with cursor-append `render_stream_buf`
    (`render.c` / `render_flush.c`), batch Pass 1 heights (`32 B` vert), and
    consolidate `light_gl_save()` / `restore()` to one scope per solve.
- **`[neon]` CP-3 — World-space tiled static lightmap, progressive time-slicing
  & overscan below-level blur (`engine`, `editor`, `res/shaders`)**:
  - Implement `render_light_cache` (`GL_TEXTURE_2D_ARRAY` `272×272` = `256 + 8`
    gutter, `u_noise_offset` IGN alignment, `render_cmd_light_tiles` 1-draw
    composite, Po2 zoom-LOD hysteresis & fallback, 3D regional + ray-corridor
    invalidation, stationary-height `dyn.rl`, GPU-EMA progressive time-slicing)
    in `src/engine/light_cache{,_gl}.c` and `src/editor/render_light_tiles.c`.
  - Split `src/editor/render_blur.c` with `1.5×` overscan world-anchored
    below-level blur cache and lower-level edit isolation; keep
    `editor_render_level_image()` untiled at `1.0x` oracle quality.
- **`[neon]` CP-4 — `Lighting Quality` profiles, conservative GPU auto-detect &
  interaction-scoped Draft mode (`engine`, `map`, `session`, `editor`, `panels`,
  `chrome`)**:
  - Replace `light_scale` with `map_light_quality` (`auto`/`high`/`medium`/`low`)
    and `map_draft_mode` (`auto`/`on`/`off`) + legacy `(light-scale ...)` config
    migration.
  - Add `src/engine/perf_hw.c` conservative Linux GPU classifier and
    `src/editor/light_quality.c` zero-oscillation sticky Draft state machine
    (`200 ms` idle settle + `editor_settle_draft()`).
  - Update `Preferences -> General` (inline resolved `Auto (...)` labels),
    `F3` Performance HUD, and `F12` debug dump.
- **`[neon]` CP-5 — VRAM-aware byte-budgeted LRU & full-res export scope
  (`assets`, `session`, `panels`, `chrome`, `editor`)**:
  - Split `src/assets/cache_disk.c`; replace `512 MiB` default, item-count caps,
    and `canvas_frame.blocked` with `Auto` VRAM-aware byte budgets across
    `canvas`/`thumbs`/`previews`, two-phase frame-generation soft working-set
    protection, one-time status-bar over-budget notice, tier-scaled
    `canvas_max_px`, and `assets_export_scope(db)` full-res export isolation.
- **`[neon]` CP-6 — Standalone CPU outliers (`utils`, `geom`, `map`, `io`, `assets`)**:
  - `.locus` `512×512` brush packing + `opts.lossless_level` VP8L preset `1` +
    chunk-block scatter + `op_by_seq` + `bvh_build_bulk()`.
  - `assets/query.c` 36-bit bitmask + `max_word_len` prefilter, per-query
    interned tag/pack score tables, `str_contains_ci` first-char guard, and
    64-bit prefix `sort_key`.
  - `map/brush_dab_smooth` separable `[1,4,6,4,1]` Gaussian + uniform-chunk /
    circle-AABB / `r2` band gating.
  - `geom/bvh` min-heap best-first SAH + `bvh_reserve()` / `bvh_build_bulk()`;
    `geom/vis` Shewchuk `double` forward-error filters + localized `+u_min` check.
- **`[neon]` CP-7 — `algos/` visual guides, cumulative benchmark log & final
  verification (`algos`, `docs`)**:
  - Author `algos/lighting_cache.html` + targeted subsections in `lighting.html`,
    `bvh.html`, `search.html`, and `shaders.html`, update `algos/index.html`,
    validate with `scripts/algos.py` and `scripts/check-docs.py`, and finalize
    cumulative 5-tier deltas in [`docs/perf_log.md`](perf_log.md).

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
