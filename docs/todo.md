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

## Refactor — UX Boilerplate Reduction & Module Organization

- **`[design]` Audit `src/ux/` boilerplate & future module split (`ui` / `ux`)**:
  - Review [`src/ux.md`](../src/ux.md) and all views under `src/ux/` (panel
    scaffolding, modal/popover wiring, input/dropdown/slider sync, anonymous
    sub-struct widget grouping, layout builders, element lookup, and shared
    drawer patterns) to identify repetitive boilerplate and propose concrete,
    high-leverage helpers or `ui` primitives with tradeoff analysis.
  - Evaluate `src/ux/` folder layout and splitting `ux` into multiple unity
    modules to keep compile times and module DAG boundaries clean as UX code
    scales past the rest of the codebase combined (`Curves`, `Areas`, `Brush`,
    `Props`, `Lighting`, `Persist`). In particular, evaluate separating the four
    responsibilities currently bundled in `src/ux/editor/` into a clean DAG:
    1. **Session / workspace state** (headless active `map`, `hist_tree`,
       undoable commands, persisted presets/default layers, active tool, status
       flags, `bg_pick` audition state);
    2. **Shell / chrome orchestration** (generic `ux` slot/view host, `rail`,
       `status`, `cmds`, `script`, shared widgets, drawer/tool/pick
       coordination);
    3. **Standalone drawers & modals** (extract `new_map/` and `prefs/` out of
       `editor/` as siblings of `map/`, `scene/`, `history/`, `assets/`,
       `shortcuts/` depending only on session + `ui`);
    4. **Canvas / tools** (camera, GPU map/blur renderer, and future tool
       sub-folders compiling independently of drawers/modals).
  - Audit and decouple host-to-view back-references between `src/ux/ux.c` and
    `editor` (`ux_editor_open_new_map`, `ux_editor_open_prefs`,
    `ux_editor_toggle_assets_drawer`, default `ux_view_editor` in `ux_reset`,
    and slot/drawer lifecycle observation vs. view `close`/slot hooks so
    splitting `editor` out of `ux` avoids circular dependencies, re-entrant
    mute flags, and modal/same-burst reconciliation edge cases).
  - Design a common map/session-to-UI sync mechanism (e.g. typed change
    notifications / dirty flags or view subscriptions instead of every UX view
    repeatedly calling bespoke `*_sync()` functions on coarse generation
    counters in `show`/`event`/`layout`), so views react cleanly to specific
    domain changes (grid, levels, layers, history, tool/viewport state).
- **`[neon]` Apply approved UX simplifications & module split (`ui` / `ux`)**:
  - Implement the approved helpers, folder/module split (`Makefile`, umbrella
    headers/TUs, tests, and docs), and refactors across `src/ui/` and `src/ux/`,
    keeping `make check` green.

---

## Curves — Direct Handles, Paths, Walls & Portals

- **`[design]` Unified curve editing, wall perspective flag & portal splitting (`map` / `assets` / `ux`)**:
  - Spec `map/curve` (vertices, live corner fillets, midpoint arc bulges,
    quad/cubic Beziers, Catmull-Rom mode, self-intersection flagging),
    persisted Top-down vs. Perspective wall asset flags in `assets.cfg`, and
    non-destructive portal wall-splitting + light-state (`Closed`/`Open`/`Window`)
    contracts.
- **`[neon]` Direct curve engine & universal `Select` tool (`map/curve`, `ux/editor`)**:
  - Implement `src/map/curve.{h,c}` (flattening via `geom/curve`, live
    fillets, self-intersection detection, handle hit-testing), shared on-canvas
    direct curve manipulation, and **`Select` (`V`)** (pick, marquee
    multi-select, drag move, double-click node edit, inspector dispatch).
- **`[neon]` Standalone `Path` (`P`) tool & renderer (`map/path`, `ux/editor`)**:
  - Implement direct textured paths (`path` assets, width, texture scale,
    `left`/`center`/`right` alignment, independent `none`/`fade`/`triangle`
    endings) with live draw preview and Left Drawer inspector.
- **`[neon]` Standalone `Wall` (`W`) tool & renderer (`map/wall`, `assets`, `ux/editor`)**:
  - Persist Top-down vs. Perspective default wall flags in `assets.cfg`; hide
    `asset_flag_wall_end` companion assets from the Assets browser query/grid
    (consuming them automatically via `asset_link_wall_end` so wall end caps do
    not clutter the wall list); implement direct walls (`wall` assets,
    thickness, side flip, Infinite vs. Layer height, `Opaque`/`Translucent`/
    `None` light modes, automatic `asset_link_wall_end` endpoint caps,
    miter-limit beveling on sharp turns).
- **`[neon]` Non-destructive `Portal` (`D`) tool (`map/portal`, `ux/editor`)**:
  - Implement `portal`-filtered placement snapping onto standalone and Area
    walls with live non-destructive geometry & shadow-occluder splitting (heals
    on move/resize/delete), optional freestanding placement, flip, and
    `Closed`/`Open`/`Window` light states.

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
- **`[neon]` `Area` (`A`) tool & extrusion inspector (`ux/editor`)**:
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
- **`[neon]` `Terrain Brush` (`B`) tool (`ux/editor`)**:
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
- **`[neon]` Red-channel recoloring & `Object` (`O`) tool (`engine`, `map/object`, `ux/editor`)**:
  - Add optional red-channel hue-replacement shader path in `engine`, implement
    `src/map/object.{h,c}` and `Object` tool (`Wheel`/`Shift+Wheel`/
    `Alt+Wheel`, H/V flip, tinting, Placement Variation jitter, multi-asset
    stamp cycling).
- **`[neon]` Groups & cross-map Prefab library (`map/prefab`, `assets`, `ux/assets`)**:
  - Implement `Ctrl+G`/`Ctrl+Shift+G` grouping and `~/.locus/prefabs/` save,
    thumbnail, and stamp loading for mixed Objects/Lights/Paths/Text, exposed
    via a `Prefabs` filter in `ux_assets`.
- **`[neon]` Dynamic system fonts & `Text` (`T`) tool (`engine/fonts`, `map/text`, `ux/editor`)**:
  - Grow `engine/fonts` face storage dynamically with lazy directory scanning
    (`/usr/share/fonts`, `/usr/local/share/fonts`, `~/.local/share/fonts`,
    `~/.fonts`), and implement `Text` authoring (world-space size, rotation,
    alignment, color, SDF halo, optional box, non-print GM layer support).

---

## Lighting — Level Lighting, Roof Masks & Elevation Gizmo

- **`[design]` Map-to-`render_light` sync, cookies & elevation gizmo (`map/light`, `engine/light`, `ux`)**:
  - Spec level ambiance/Sun state, Area `roof_mask` pass, height-class layer
    object/wall occlusion stamping, portal splits, optional `light`-kind cookie
    overlays, and on-canvas light gizmo ergonomics.
- **`[neon]` Live `render_light` scene sync & light cookies (`map/light`, `engine/light`)**:
  - Wire per-level static/dynamic `render_light` solving into `ux_view_editor`,
    stamp height-class layers & Area `roof_mask`, support `light`-kind cookie
    overlays, and connect the bottom-bar Lighting toggle.
- **`[neon]` `Lighting` (`L`) drawer & on-canvas elevation stem gizmo (`ux/editor`)**:
  - Build the 3-part Lighting drawer (`Sources`, `Ambiance`, and live `Layer
    Heights` sliders) plus the on-canvas gizmo (ground crosshair `⊕`,
    radius/core rings, cone aim/spread handles, vertical elevation stem & bulb
    `⊙` with `z` badge, `Wheel`/`Shift+Wheel`/`Alt+Wheel` scrubbing).

---

## Persist — `.locus` Files, Session Restore & Print Export

- **`[design]` `.locus` S-expr schema, portable asset bundling, session restore & export (`map/io`, `ux`)**:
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
- **`[neon]` Exact session restore, autosave & script `(load)` (`ux`, `locus`)**:
  - Persist & restore last map, camera, level/layer, active tool/options,
    drawer states, and status toggles in `~/.locus/locus.cfg` via
    `config_splice_form()`, add `~/.locus/autosave/` crash recovery prompt, and
    wire `(load "<path>")` in [`src/ux/ux_script.c`](../src/ux/ux_script.c).
- **`[neon]` `Export` (`Ctrl+E`) — tiled print images & portable `.locus` maps (`map/export`, `ux`)**:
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

- **Icons for remaining keyboard and mouse shortcuts & hints (`res/icons`, `ui`, `ux`)**:
  Extend the build-time `{<icon>}` / `{<icon>:<text>}` hint tokens and icon/keycap
  badges (already active in status bar Live Hints via
  [`src/ux/cmds.toml`](../src/ux/cmds.toml) →
  [`scripts/update-cmds.py`](../scripts/update-cmds.py) →
  [`src/ux/status/hints.c`](../src/ux/status/hints.c)) across the `?` shortcut
  reference modal ([`src/ux/ux_shortcuts.c`](../src/ux/ux_shortcuts.c)), menus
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
