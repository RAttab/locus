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

## Persist — `io` Module, `.locus` & Dungeondraft I/O, Session Restore & Export

- **`[neon]` Typed S-expr tokens, `src/io/` module, unified `.locus` / `.prefab` codec, `F12` unification & embedded/missing assets (`utils`, `io`, `map`, `assets`, `session`, `chrome`, `panels`, `editor`)**:
  - Extend [`src/utils/token.h`](../src/utils/token.h) /
    [`src/utils/config.h`](../src/utils/config.h) with `token_color`
    (`#RRGGBB[AA]`), `token_bytes` (`%"<base64>"`), and `token_path`
    (`$"<path>"`) literals + reader/writer helpers (keeping legacy quoted-string
    read compat for existing `locus.cfg`/`.prefab`).
  - Create `src/io.{h,c}` + `test/io_test.c`, migrate `.prefab` v2 from
    `src/map/prefab*.{h,c}` onto a single shared entity S-expr codec with
    `.locus` v1 save/load (sticky portable `(embedded-assets ...)`), replace
    `chrome_workspace_debug_dump()`
    ([`src/chrome/debug_dump.c`](../src/chrome/debug_dump.c)) map/entity dump
    with `io_locus_save_mem()`, add `assets_db` map-scoped embedded fallback,
    render amber missing-asset placeholders + collapsible `Scene` missing-asset
    warnings, and add cross-OS float round-trip + `io_locus_fuzz` /
    `io_prefab_fuzz` tests.
- **`[neon]` Desktop file lifecycle, file-dialog map previews, session restore, autosave & script `(load)`/`(save)` (`engine`, `ui`, `editor`, `session`, `chrome`, `locus`)**:
  - Add `show_preview` + domain-agnostic `ui_file_preview_ops` right-hand
    thumbnail/metadata preview pane (with built-in `.png`/`.webp`/`.jpg`/`.jpeg`
    image previews via `utils/image`) and `;`-separated multi-extension filters
    to [`src/ui/ui_file_dialog.h`](../src/ui/ui_file_dialog.h), render an
    active-level `<= 384×384` WebP map thumbnail on interactive save via
    `editor_render_level_tile()`, wire unified `Ctrl+O` (`.locus` +
    `.dungeondraft_map` with `io_locus_probe()` live previews), `Ctrl+S`,
    `Ctrl+Shift+S`, dirty `Save`/`Discard`/`Cancel` guard on New/Open/Quit and
    GLFW window close, Recent Files (last 8) in the `≡` menu, positional CLI
    file open, `(load)`/`(save)` in
    [`src/chrome/script.c`](../src/chrome/script.c), `~/.locus/locus.cfg`
    `(session ...)` workspace restore, and debounced dirty-only
    `~/.locus/autosave/` crash recovery prompt.
- **`[neon]` `Export` (`Ctrl+E`) — tiled print images, Export Presets & portable `.locus` (`io`, `session`, `panels`, `editor`, `locus`)**:
  - Implement offscreen tile-by-tile level rendering callback in `editor`,
    print-sheet tiling math/white margins/crop marks/corner labels, target
    file-size cap advisor & JPEG/WebP quality auto-tuner, built-in + user
    `(export-presets ...)` persisted in `~/.locus/locus.cfg`, unified `Export`
    (`Ctrl+E`) modal with inline sheet-tile preview & frame-paced progress bar
    (Print Image + Portable `.locus` modes), and `Preferences -> Export
    Presets` CRUD tab.
- **`[neon]` Dungeondraft `.dungeondraft_map` import & export (`io`, `session`, `panels`, `chrome`)**:
  - Implement `src/io/dd*.c` bidirectional JSON codec (grid/levels, Z-bucketed
    layer mapping `-400..900` ↔ Locus height-class layers, walls, wall-hosted
    & freestanding portals, objects + `custom_color`, paths, patterns ↔ Areas,
    lights/ambient, text, `asset_manifest` / `res://` ↔ `dd:` resolution, and
    import/export summary warnings), wire into `Ctrl+O` and the `Export`
    modal's Dungeondraft mode, document current DD limitations & full-parity
    roadmap in [`README.md`](../README.md), and add synthetic unit +
    `io_dd_fuzz` tests.

---

## Brush — Stacked Per-Layer Terrain Brush

- **`[design]` Stacked `R8` terrain masks & GPU compositing (`map/brush`, `engine`, `io`)**:
  - Spec per-layer sparse/tiled `R8` alpha masks (`16–32 px/grid-cell`), GPU
    mask texture lifecycle and world-tiled floor shader compositing, dab
    accumulation (Radius, Softness, Strength, Noise Edge, Erase, Smooth),
    coalesced undo tile deltas (self-inverse XOR `dst[i] ^= delta[i]` +
    zero-run RLE to keep sparse stroke deltas compact in RAM), and base64
    lossless WebP `R8` mask persistence in `.locus` (`io`).
- **`[neon]` Terrain-mask shader & painting engine (`engine`, `map/brush`, `io`)**:
  - Add GLSL 450 masked-floor compositing shader (`make shaders`), GPU mask
    upload/sub-rect updates, `src/map/brush.{h,c}` stroke/erase/smooth
    rasterizer + undo deltas, and `.locus` base64 lossless WebP mask
    round-trip in `src/io/` with unit tests.
- **`[neon]` `Terrain Brush` (`B`) tool (`editor`)**:
  - Implement dual-ring Radius/Hardness cursor, `Wheel`/`Shift+Wheel`/
    `Alt+Wheel` controls, `Alt+Drag` erase, auto-filtered `floor` Assets, and
    Left Drawer brush controls.
  - Add a visual stress-corpus capture script
    (`test/chrome/captures/brush_stress.cfg`, verified via `make visual`)
    exercising stacked terrain layers, chunk boundaries, extreme
    radius/softness/strength/noise-edge blends, and erase/smooth transitions.

---

## Guides — Non-Print Alignment Guides & Symmetry

- **`[design]` Non-print guide model, snapping & mirror symmetry (`map/guide`, `session`, `editor`)**:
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

- **`[design]` Novice-user UX critique across all views, icons & workflows (`chrome`, `panels`, `editor`, `docs/visual.md`)**:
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
- **`[neon]` Apply UI copy, icon & workflow simplifications (`res/icons`, `chrome`, `panels`, `editor`)**:
  - Implement approved wording, tooltip, menu, hint, icon, and ergonomic
    workflow fixes across `src/{chrome,panels,editor}/`, regenerate
    `res/icons/atlas.webp` / `src/chrome/cmd_db.{h,c}`, and verify all affected
    visual captures via `make visual`.
- **`[neon]` Roll out `?` help tooltips across all drawers & modals (`ui`, `panels`, `editor`, `chrome`)**:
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

## Perf — Codebase Performance Optimization Pass

- **`[design]` Profiling baseline & hotspot audit (`engine`, `geom`, `map`, `assets`, `ui`, `editor`)**:
  - Build a reproducible profiling workload covering dense maps (hundreds of
    objects/walls/portals/lights, roofed areas, soft penumbras + bilateral
    denoise, large asset drawers, and pan/zoom/drag interactions) and measure
    CPU frame time (`perf`), GPU pass timings (`GL_TIME_ELAPSED` across height
    stamping, mips, AO, light accum, denoise, composite, and UI/canvas quads),
    draw-call / batch breaks, and per-frame allocations.
  - Rank concrete hotspots across `src/{engine,geom,map,assets,ui,editor}/` and
    `res/shaders/` by measured impact and settle targeted optimization specs
    before editing.
- **`[neon]` Implement ranked CPU, GPU & memory optimizations (`engine`, `geom`, `map`, `assets`, `ui`, `editor`)**:
  - Apply the approved optimizations (e.g., shader occupancy/register pressure,
    draw-call batching, dirty-tracking/cache reuse, BVH/geometry hot paths, and
    asset decode/upload throughput) without sacrificing correctness, visual
    fidelity, or code clarity.
  - Verify before/after benchmark numbers, `make check`, `make visual`, and
    lighting oracle differential fuzzing.

---

## Backlog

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
