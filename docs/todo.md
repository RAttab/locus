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

## Areas — Abstract Multi-Ring Areas & Live Extrusions

- **`[hydrogen]` Style struct extraction & shared prep (`geom`, `map`, `ui`, `res/icons`)**:
  - Expose `poly_classify()` in `src/geom/poly.{h,c}`, add `map_kind_area_op` in
    `src/map/types.{h,c}`, add `bool picked` in `src/ui/ui_tile_grid.{h,c}`, add
    `bool_intersect` icon to `res/icons/manifest.toml` (`make icons`), and
    extract `struct map_path_style` / `struct map_wall_style` updating callers.
- **`[neon]` Area domain model, shapes, booleans, extruders & scatter (`map`)**:
  - Implement `src/map/area.{h,c}`, `area_shapes.c`, `area_bool.c`,
    `area_extrude.c` (Floor + linked `asset_link_material` border, Wall + portal
    split/caps/lights, Path, `Detach / Bake`), `area_scatter.c` (origin-anchored
    spatial hash), `map_areas.c`, and hooks in `map.c`/`map_entities.c`/
    `map_resize.c`, with `test/map/area_test.c` + `map_area_fuzz` & mutation
    verification.
- **`[neon]` Session undo commands & live-audition pick modes (`session`, `panels/assets`)**:
  - Implement `src/session/areas.c`, generalize link lookup for
    `session_resolve_floor_border()`, extend `session/assets.c`
    (`session_pick_area_op`, `session_pick_scatter_palette`,
    `session_pick_toggle_asset`), `layers.c`, `entities.c`, and `panels/assets`
    toggle-add palette mode, with `test/session/areas_test.c` & mutation
    verification.
- **`[neon]` Commands, multi-ring curve editing & Area rendering (`chrome`, `editor`)**:
  - Update `src/chrome/{cmds.toml,workspace.{h,c},debug_dump.c}` (`make cmds`),
    add `src/editor/render_areas.c` + `src/editor/curve_target.c` + portal snap
    on `wall_op` rings (`tools/portal.c`).
- **`[neon]` `Area` (`A`) tool, `Select` (`V`) integration & visual stress capture (`editor`, `test`)**:
  - Implement `src/editor/tools/{area.c,area_ops.c,area_canvas.c}` (`R`/`E`/
    `C`/`F` shapes, `1`–`4` booleans, `S` smooth, `Alt+Drag` Subtract, Floor
    linked border toggle/scale/flip, `[All | Pick]` targeting, scatter palette
    strip, `Detach / Bake`), `Select (V)` `Areas` filter & top group,
    `test/editor/area_tools_test.c`, linked material test assets in
    `scripts/gen-test-assets.py`, and `test/chrome/captures/area_stress.cfg`
    (`make visual`).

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
  - Add a visual stress-corpus capture script
    (`test/chrome/captures/brush_stress.cfg`, verified via `make visual`)
    exercising stacked terrain layers, chunk boundaries, extreme
    radius/softness/strength/noise-edge blends, and erase/smooth transitions.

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
    stamp cycling), and enable Area Scatter `Detach / Bake` into standalone
    `map_object`s.
- **`[neon]` Groups & cross-map Prefab library (`map/prefab`, `assets`, `panels/assets`)**:
  - Implement `Ctrl+G`/`Ctrl+Shift+G` grouping and `~/.locus/prefabs/` save,
    thumbnail, and stamp loading for mixed Objects/Lights/Paths/Text, exposed
    via a `Prefabs` filter in `panels/assets` (`chrome_view_assets`).
- **`[neon]` Dynamic system fonts & `Text` (`T`) tool (`engine/fonts`, `map/text`, `editor`)**:
  - Grow `engine/fonts` face storage dynamically with lazy directory scanning
    (`/usr/share/fonts`, `/usr/local/share/fonts`, `~/.local/share/fonts`,
    `~/.fonts`), and implement `Text` authoring (world-space size, rotation,
    alignment, color, SDF halo, optional box, non-print GM layer support).
  - Add a visual stress-corpus capture script
    (`test/chrome/captures/props_stress.cfg`, verified via `make visual`)
    covering red-channel recoloring edge cases, extreme Object
    scales/rotations/flips, grouped/prefab stamps, and rotated/multiline/haloed
    Text at `1x` & `2x`.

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
  - Add a visual stress-corpus capture script
    (`test/chrome/captures/lighting_stress.cfg`, verified via `make visual`)
    covering multi-layer height occlusion, `roof_mask` interiors,
    opaque/translucent walls, open/closed/window portals, grazing shadows,
    light cookies, and overlapping colored lights.

---

## Persist — `.locus` Files, Session Restore & Print Export

- **`[design]` `.locus` S-expr schema, portable asset bundling, session restore & export (`map/io`, `chrome`)**:
  - Spec versioned S-expression `.locus` format (locale-independent exact
    IEEE-754 floats, base64 lossless WebP `R8` masks, canonical asset URIs +
    cached `(w, h)` non-destructive missing-pack placeholders, and optional
    deduplicated `(embedded-assets ...)` payload table for portable maps),
    unifying map serialization with the `F12` debug dump in
    [`src/chrome/debug_dump.c`](../src/chrome/debug_dump.c) so only one map
    serializer is maintained, plus `~/.locus/locus.cfg` `(session ...)` form,
    `~/.locus/autosave/` crash recovery, and multi-sheet print tiling.
- **`[neon]` Atomic `.locus` save/load, embedded-asset fallback & missing-asset resilience (`map/io`, `chrome`)**:
  - Implement `src/map/io.{h,c}` using `utils/config` +
    `file_write_atomic()`, loading embedded asset payloads automatically as a
    map-scoped fallback when local packs are absent, non-destructive missing-
    pack placeholders + Scene warnings, and cross-OS float round-trip +
    `map_io_fuzz` tests.
  - Hijack/replace the map and entity dump in `chrome_workspace_debug_dump()`
    ([`src/chrome/debug_dump.c`](../src/chrome/debug_dump.c)) with the `map/io`
    `.locus` serializer (retaining only transient camera/tool-draft/mesh
    diagnostics on top) so `F12` dumps reuse the single canonical map
    serialization path.
- **`[neon]` Exact session restore, autosave & script `(load)` (`chrome`, `locus`)**:
  - Persist & restore closing workspace and UI state (last map, viewport,
    active map/tool context and options, panel/drawer layout & geometry, and
    status toggles) in `~/.locus/locus.cfg` via `config_splice_form()` so
    reopening resumes with zero setup, add `~/.locus/autosave/` crash recovery
    prompt, and wire `(load "<path>")` in
    [`src/chrome/script.c`](../src/chrome/script.c).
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
