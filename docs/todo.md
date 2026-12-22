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

## Objects — Objects, Groups, Prefabs, Clipboard & Text

- **`[hydrogen]` Unify `Object` & `Select -> Items` nomenclature (`map`, `editor`, `chrome`, `docs`)**:
  - Rename default height-class layers `Low/Mid/Tall Props` → `Low/Mid/Tall Objects`
    (with `"Low Props"` fallback lookup in Area Scatter for existing user configs),
    rename the `Select (V)` all-entities tree tab `Objects` → `Items` (`Search items...`,
    `Focus Items Search`), and align `docs/` & `editor/tools/stub.c` copy to `Objects`.
- **`[neon]` Base64 helper, red-channel recoloring shader & dynamic system fonts (`utils`, `engine`)**:
  - Add `src/utils/b64.{h,c}` (RFC 4648 encode/decode), Dungeondraft red-channel
    hue-replacement path in `quad_tex.frag` / `render_tex_recolor` (keeping `gpu_quad`
    at 64 bytes), widen `enum font_face` to `uint16_t` with wyhash glyph cache keys,
    add lazy pure-C system font discovery (`src/engine/fonts_sys.c`), and add
    alignment-aware multiline `render_text` / `font_{cursor,hit_test}_aligned()` with
    unit & headless GL tests.
- **`[neon]` `map` Objects, Cross-Layer Nested Groups, Text, Z-Order, Bundle & Prefabs (`map`)**:
  - Implement `src/map/{object,text,group,map_groups,bundle,prefab}.{h,c}`,
    `map_area_bake_scatter()`, `map_layer_reorder_items()`, `custom_color` on Area
    Scatter, full `map_validate()` / `map_hist_resize()` integration, and deterministic
    + fuzz (`map_objects_fuzz`, `map_prefab_fuzz`) tests.
- **`[neon]` `assets` Prefab indexing & `session` Objects/Groups/Text/Clipboard/Bake (`assets`, `session`)**:
  - Add `asset_kind_prefab`, `src/assets/scan_prefab.c` (zero `map` dependency),
    embedded base64 WebP thumb decode in `assets/cache.c`, `assets_db_delete_prefab()` /
    `rescan_prefabs()`, `src/session/{objects,groups,text,clipboard}.c`, `Object` tool
    stamp-set state, and Area Scatter `Bake` into a `map_group`, with unit tests.
- **`[neon]` `Object` (`O`) tool & `panels/assets` Prefabs + `Ctrl+Click` stamp cycling (`panels`, `editor`, `chrome`)**:
  - Implement `src/editor/tools/object.c` and `src/editor/render_objects.c` (click
    stamp, drag aim/scale, `Wheel`/`Shift+Wheel`/`Alt+Wheel`, H/V flip, `tint` +
    `custom_color`, Placement Variation jitter, `Ctrl+Click` stamp set, Prefab stamping),
    wire colorable Scatter recoloring, and add `Prefab` filter + `Delete Prefab` in
    `panels/assets`.
- **`[neon]` `Select` (`V`) OBB gizmo, Group Edit, Prefab Save, Z-Order & Copy/Cut/Paste/Duplicate (`editor`, `chrome`)**:
  - Implement `src/editor/tools/select_gizmo.c` (4-corner uniform scale + top rotation
    stem for Objects/Groups/Text/freestanding Portals), `prefab_modal.c` (offscreen
    `256×256` WebP thumb capture), Group Edit isolation (`editor.group_edit`), `Items`
    tree `Groups` hierarchy, `Ctrl+G`/`Ctrl+Shift+G`, `]`/`[`/`Ctrl+]`/`Ctrl+[`, and
    universal `Ctrl+C`/`X`/`V`/`D` clipboard across all entity kinds, with tests.
- **`[neon]` `Text` (`T`) tool, inline on-canvas editing & visual stress corpus (`editor`, `chrome`)**:
  - Implement `src/editor/tools/text.c` and `text_edit.c` (family/style pickers, size,
    rotation, alignment, color, SDF halo, optional box, inline on-canvas typing/caret/
    selection, subtle dashed frame on `!layer->printable` layers), plus
    `test/chrome/captures/objects_stress.cfg` (`make visual` at `1x` & `2x`).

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
- **Chrome copy & terminology audit (`docs/visual.md`, `chrome`, `panels`, `editor`)**:
  Audit all user-facing UI labels, tooltips, menus, hints, placeholders, and
  status messages across `src/{chrome,panels,editor}/` and
  [`src/chrome/cmds.toml`](../src/chrome/cmds.toml) to replace cryptic
  abbreviations, jargon, and inconsistent phrasing with clear, plain terms, and
  expand the UI copy guidelines in [`docs/visual.md`](visual.md) (plus
  [`docs/chrome.md`](chrome.md) where relevant) with a canonical terminology
  reference to keep future chrome consistent.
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
