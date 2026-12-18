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

## Curves — Direct Handles, Paths, Walls & Portals

- **`[hydrogen]` Prep & cleanup (`utils`, `geom`, `assets/query`, `panels/scene`)**:
  - Add `rgba_mul`/`rgba_fmt_hex`/`rgba_parse_hex` in `utils/color`; expose
    `geom_segs_cross`/`geom_segs_intersect` from `geom/util.c`; hide
    `asset_flag_wall_end` by default in `assets_query_opts`; remove placeholder
    `"Areas (0)"` outliner row from `panels/scene` (ADR-0017).
- **`[neon]` `geom/path` tapering & `engine` alpha-mask wash (`geom`, `engine`)**:
  - Add independent `start`/`end` tapering (`None`/`Fade`/`Triangle`, `Len`
    half-width default vs. `Last Segment`) and `flip_v` to `geom/path.{h,c}` +
    tests; add `mesh_flag_alpha_mask`, `tex_flag_alpha_mask`, and
    `render_mesh_pack_vert` `rgba_mul` modulation + `make shaders` + tests.
- **`[neon]` Canvas GPU texture LRU (`assets`, `editor/render`)**:
  - Add configurable VRAM byte-budgeted `4096px` 3rd LRU (`assets_db_tex_get()`,
    live `assets_db_set_canvas_budget()`) with kind-derived wrap modes, async
    high-priority decode, thumb fallback, eviction/budget tests, and upgrade
    level backgrounds in `editor/render.c`.
- **`[neon]` `map/curve` engine (`map/curve`, `test/map`)**:
  - Implement `src/map/curve.{h,c}` (flattening, symmetric fillet clamping,
    `(seg_ix, seg_t) <-> arc_s` bijection, sweep self-intersection, vertex/
    handle/bulge edit ops) with deterministic + fuzz tests.
- **`[neon]` Paths, Walls, Portals, splitters, occluders & exact resize (`map`, `test/map`)**:
  - Implement `map/{path,wall,portal}.c`, typed `map_level` arrays +
    `layer->items` Z-order, closed-loop portal seam stitching,
    `map_wall_extract_lights()`, bit-exact `map_resize()` / `map_hist_resize()`,
    and `(prefs (highlight-tint ...) (gpu-cache-mb ...))` persistence + tests.
- **`[neon]` Selection, prefs, generalized pick & entity undo (`session`, `panels`, `chrome`)**:
  - Add `session` selection API + prune, `map_prefs_cfg` (`highlight_tint` +
    `gpu_cache_mb` synced live to `assets_db_set_canvas_budget()`) +
    `Preferences → General` controls, cascade/batch entity undo mutators,
    generalized `session_pick` + `chrome/workspace.c` / `panels/assets` updates,
    and `cmds.toml` additions + tests.
- **`[neon]` `ui_tree` thumb/multi-select & shared `editor/curve_edit` + `editor/render` (`ui`, `editor`)**:
  - Extend `ui_tree` for `16×16` thumbnails & multi-select; separate short
    right-click from drag-pan in `editor/canvas.c`; implement
    `editor/curve_edit.c` direct handles & smart snaps; implement entity mesh
    caching, `wall_end` caps, portal poses, and `alpha_mask` Highlight Tint wash
    in `editor/render.c`.
- **`[neon]` `Path` (`P`), `Wall` (`W`), `Portal` (`D`) & `Select` (`V`) tools + shared Inspector (`editor`)**:
  - Implement `tools/{path,wall,portal}.c`, `editor/tool_panel.c` dual-subtree
    Inspector reuse, and `tools/select{,_tree}.c` (`Filters`,
    `Objects | Inspector`, bulk actions, canvas marquee/move/portal slide),
    verified with `editor_test` + headless EGL `ui-capture`.

---

## Areas — Abstract Multi-Ring Areas & Live Extrusions

- **`[design]` Parametric Area model & live extrusion pipeline (`map/area`)**:
  - Spec multi-ring curved Area storage, boolean ops (`New`/`Union`/`Subtract`/
    `Intersect` via `geom/bool`), ordered live extrusion stack (`Floor`,
    `Wall`, `Path`, deterministic-seed `Scatter`), `Shift+Click` ring/island
    targeting, `Interior / Roofed` `roof_mask` flag, and `Detach / Bake`.
- **`[neon]` Area geometry, booleans & live extruders (`map/area`)**:
  - Implement `src/map/area.{h,c}` for `Rect`/`Ellipse`/`Poly`/`Freehand`
    creation, live regeneration of triangulated textured floors, perimeter
    walls/paths (preserving anchored portals), seeded object scatter (density,
    spread, jitter, perimeter-overlap), and `Detach / Bake`, with unit & fuzz
    tests.
- **`[neon]` `Area` (`A`) tool & extrusion inspector (`editor`)**:
  - Implement context-smart `Area` UX (`S`/`E`/`L`/`F` shapes, `Shift+Drag`
    Union, `Alt+Drag` Subtract, `Esc` deselect, immediate live handles),
    Left Drawer extrusion list & per-operation inspector, and `Scene` Outliner
    integration.

---

## Brush — Stacked Per-Layer Terrain Brush

- **`[design]` Stacked `R8` terrain masks & GPU compositing (`map/brush`, `engine`)**:
  - Spec per-layer sparse/tiled `R8` alpha masks (`16–32 px/grid-cell`), GPU
    mask texture lifecycle and world-tiled floor shader compositing, dab
    accumulation (Radius, Softness, Strength, Noise Edge, Erase, Smooth),
    coalesced undo tile deltas (self-inverse XOR `dst[i] ^= delta[i]` +
    zero-run RLE to keep sparse stroke deltas compact in RAM), and lossless
    WebP encoding.
- **`[neon]` Terrain-mask shader & painting engine (`engine`, `map/brush`)**:
  - Add GLSL 450 masked-floor compositing shader (`make shaders`), GPU mask
    upload/sub-rect updates, and `src/map/brush.{h,c}` stroke/erase/smooth
    rasterizer + undo deltas with unit tests.
- **`[neon]` `Terrain Brush` (`B`) tool (`editor`)**:
  - Implement dual-ring Radius/Hardness cursor, `Wheel`/`Shift+Wheel`/
    `Alt+Wheel` controls, `Alt+Drag` erase, auto-filtered `floor` Assets, and
    Left Drawer brush controls.

---

## Props — Objects, Groups, Prefabs & Text

- **`[design]` Objects, red-channel tinting, Prefabs & dynamic system fonts (`map`, `engine`, `assets`)**:
  - Spec Object transforms/variation, Dungeondraft red-channel custom-color
    recoloring (`asset_flag_colorable` + `custom_color_overrides`), in-map
    Groups (`Ctrl+G`) and `~/.locus/prefabs/` stamped-copy Prefabs, and
    dynamic lazy system font scanning in `engine/fonts`.
- **`[neon]` Red-channel recoloring & `Object` (`O`) tool (`engine`, `map/object`, `editor`)**:
  - Add optional red-channel hue-replacement shader path in `engine`, implement
    `src/map/object.{h,c}` and `Object` tool (`Wheel`/`Shift+Wheel`/
    `Alt+Wheel`, H/V flip, tinting, Placement Variation jitter, multi-asset
    stamp cycling).
- **`[neon]` Groups & cross-map Prefab library (`map/prefab`, `assets`, `panels/assets`)**:
  - Implement `Ctrl+G`/`Ctrl+Shift+G` grouping and `~/.locus/prefabs/` save,
    thumbnail, and stamp loading for mixed Objects/Lights/Paths/Text, exposed
    via a `Prefabs` filter in `panels/assets` (`chrome_view_assets`).
- **`[neon]` Dynamic system fonts & `Text` (`T`) tool (`engine/fonts`, `map/text`, `editor`)**:
  - Grow `engine/fonts` face storage dynamically with lazy directory scanning
    (`/usr/share/fonts`, `/usr/local/share/fonts`, `~/.local/share/fonts`,
    `~/.fonts`), and implement `Text` authoring (world-space size, rotation,
    alignment, color, SDF halo, optional box, non-print GM layer support).

---

## Lighting — Level Lighting, Roof Masks & Elevation Gizmo

- **`[design]` Map-to-`render_light` sync, cookies & elevation gizmo (`map/light`, `engine/light`, `chrome`)**:
  - Spec level ambiance/Sun state, Area `roof_mask` pass, height-class layer
    object/wall occlusion stamping, portal splits, optional `light`-kind cookie
    overlays, and on-canvas light gizmo ergonomics.
- **`[neon]` Live `render_light` scene sync & light cookies (`map/light`, `engine/light`)**:
  - Wire per-level static/dynamic `render_light` solving into `chrome_view_editor`,
    stamp height-class layers & Area `roof_mask`, support `light`-kind cookie
    overlays, and connect the bottom-bar Lighting toggle.
- **`[neon]` `Lighting` (`L`) drawer & on-canvas elevation stem gizmo (`editor`)**:
  - Build the 3-part Lighting drawer (`Sources`, `Ambiance`, and live `Layer
    Heights` sliders) plus the on-canvas gizmo (ground crosshair `⊕`,
    radius/core rings, cone aim/spread handles, vertical elevation stem & bulb
    `⊙` with `z` badge, `Wheel`/`Shift+Wheel`/`Alt+Wheel` scrubbing).

---

## Persist — `.locus` Files, Session Restore & Print Export

- **`[design]` `.locus` S-expr schema, portable asset bundling, session restore & export (`map/io`, `chrome`)**:
  - Spec versioned S-expression `.locus` format (locale-independent exact
    IEEE-754 floats, base64 lossless WebP `R8` masks, canonical asset URIs +
    cached `(w, h)` non-destructive missing-pack placeholders, and optional
    deduplicated `(embedded-assets ...)` payload table for portable maps),
    `~/.locus/locus.cfg` `(session ...)` form, `~/.locus/autosave/` crash
    recovery, and multi-sheet print tiling.
- **`[neon]` Atomic `.locus` save/load, embedded-asset fallback & missing-asset resilience (`map/io`)**:
  - Implement `src/map/io.{h,c}` using `utils/config` +
    `file_write_atomic()`, loading embedded asset payloads automatically as a
    map-scoped fallback when local packs are absent, non-destructive missing-
    pack placeholders + Scene warnings, and cross-OS float round-trip +
    `map_io_fuzz` tests.
- **`[neon]` Exact session restore, autosave & script `(load)` (`chrome`, `locus`)**:
  - Persist & restore last map, camera, level/layer, active tool/options,
    drawer states, and status toggles in `~/.locus/locus.cfg` via
    `config_splice_form()`, add `~/.locus/autosave/` crash recovery prompt, and
    wire `(load "<path>")` in [`src/chrome/script.c`](../src/chrome/script.c).
- **`[neon]` `Export` (`Ctrl+E`) — tiled print images & portable `.locus` maps (`map/export`, `chrome`)**:
  - Implement offscreen `render_target` export for single or batch-all levels
    (PNG/WebP/JPEG at map or override `GridPPI` and physical cell size `1.0"` /
    `0.5"` / custom, toggling grid/lighting/non-print layers), optional
    **target file-size cap** with format/quality/PPI recommendations to fit
    print-service upload limits, ANSI Engineering (`18×24"`, `24×36"`, `36×48"`)
    & ISO/US (`A4`–`A1`, `Letter`, `Tabloid`) presets, live sheet-tile preview,
    overlap margins, and corner crop/alignment marks.
  - Add **Portable Map (`.locus`)** export mode collecting and deduplicating
    every asset used in the map (including companion `wall_end` caps and light
    cookies) into an embedded self-contained `.locus` file for preservation and
    transfer.

---

## Backlog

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
