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

## Map — Grid World Space, Document Model & History

- **`[neon]` Dynamic AABB Tree spatial index (`geom/bvh`) & `algos/bvh.html`**:
  - Add shared `bbox` helpers in `src/geom/types.h`, implement dynamic AABB
    BVH (`src/geom/bvh.{h,c}`), delete uncompiled `src/utils/qtree.{h,c}`,
    write `algos/bvh.html` + `algos/index.html` card, and add
    `test/geom/bvh_test.c` + brute-force oracle `bvh_fuzz`.
- **`[hydrogen]` Retire legacy `editor/coord` & rename module `editor` → `map`**:
  - Delete `src/editor.h`, `src/editor.c`, `src/editor/coord.{h,c}`,
    `src/editor.md`, and `ui_str_set_coord()`, decouple `ui` and `engine` from
    `editor.h`, scaffold `src/map.{h,c}`, and update `Makefile` (`OBJECTS_LOCUS`)
    and `locus`/`ux_test` includes.
- **`[neon]` Grid math, presets & core map document (`map/types`, `map/grid`, `map/doc`, `map/cfg`)**:
  - Implement tagged `map_id`, square/pointy-hex/flat-hex transforms & snapping,
    ANSI/ISO/VTT presets, ordered Levels, 10-slot height-class Layers
    (`[1] Underfloor` .. `[0]`/`10` `GM Notes` non-print) with `(default-layers ...)`
    persistence in `~/.locus/locus.cfg`, non-destructive 4-edge resize, and
    `test/map_test.c` (`grid_test.c`, `doc_test.c`, `grid_fuzz`).
- **`[neon]` Branching history tree (`map/history`) & full doc sync**:
  - Implement `src/map/history.{h,c}` (vtable ops, nested transactions,
    coalescing guards, LCA jump, `active_child`, named bookmarks, `saved_node_id`
    dirty tracking, soft byte-budget pruning) + `map_hist_resize()`, add
    `history_test.c` + `history_fuzz`, and sync docs/skills.

---

## Workspace — Chrome, Editor Canvas & Structure Drawers

- **`[design]` Editor chrome, overlay drawers & `cmds.toml` scopes (`ux` / `ui`)**:
  - Spec the [`docs/ux.md`](ux.md) workspace layout: replace top
    [`src/ux/ux_toolbar.c`](../src/ux/ux_toolbar.c) with the `38px` 1-col left
    icon rail + Locus `≡` menu, full-height overlay `ux_slot_left` /
    `ux_slot_right` drawers (no canvas reflow), `24px` bottom `ux_view_status`
    bar, OS titlebar filename + `*` indicator, and [`src/ux/cmds.toml`](../src/ux/cmds.toml)
    tool/mode scopes and passive `hint` commands.
- **`[neon]` Editor canvas view & viewport overlays (`ux/editor`)**:
  - Implement `ux_view_editor` in `ux_slot_back`: pan (`Space+Left-Drag` and
    `Right-Drag > 4px` threshold—no middle-click), zoom-to-cursor
    (`Ctrl+Wheel` / bare `Wheel` in nav tools), square/hex grid overlay,
    `[0..W]×[0..H]` frame with soft overhanging art, per-level floor background
    with optional blurred lower-level underlay, ruler, coord-on-cursor readout,
    and active-layer/tool highlight mode.
- **`[neon]` Left icon rail, status bar & auto-filtered Assets drawer (`ux`)**:
  - Build `ux_rail` (Locus menu + 9 tool icons + 4 bottom drawers),
    `ux_view_status` (Level & Layer quick popovers with eye/lock toggles, live
    `ui_cmd` hint strip, mono grid coords, 6 toggles, zoom switcher), overlay
    slot geometry, and active-tool `ux_assets` kind auto-filtering.
- **`[neon]` Map, Scene & History drawers (`ux/editor`, `ux/scene`, `ux/history`)**:
  - Implement **Map & Grid (`M`)** (4-edge expand/crop, `GridPPI`, grid style,
    snap), **Unified Scene (`Y`)** (Levels + background picker + filterable
    Layers/Outliner `ui_tree` + virtual `Areas` group + Default Layers
    preferences modal), and **History (`H`)** (branching undo tree + bookmarks)
    with `test/ux_test.c` and `1x`/`2x` headless capture scripts.

---

## Curves — Direct Handles, Paths, Walls & Portals

- **`[design]` Unified curve editing, wall perspective flag & portal splitting (`editor` / `assets` / `ux`)**:
  - Spec `editor/curve` (vertices, live corner fillets, midpoint arc bulges,
    quad/cubic Beziers, Catmull-Rom mode, self-intersection flagging),
    persisted Top-down vs. Perspective wall asset flags in `assets.cfg`, and
    non-destructive portal wall-splitting + light-state (`Closed`/`Open`/`Window`)
    contracts.
- **`[neon]` Direct curve engine & universal `Select` tool (`editor/curve`, `ux/editor`)**:
  - Implement `src/editor/curve.{h,c}` (flattening via `geom/curve`, live
    fillets, self-intersection detection, handle hit-testing), shared on-canvas
    direct curve manipulation, and **`Select` (`V`)** (pick, marquee
    multi-select, drag move, double-click node edit, inspector dispatch).
- **`[neon]` Standalone `Path` (`P`) tool & renderer (`editor/path`, `ux/editor`)**:
  - Implement direct textured paths (`path` assets, width, texture scale,
    `left`/`center`/`right` alignment, independent `none`/`fade`/`triangle`
    endings) with live draw preview and Left Drawer inspector.
- **`[neon]` Standalone `Wall` (`W`) tool & renderer (`editor/wall`, `assets`, `ux/editor`)**:
  - Persist Top-down vs. Perspective default wall flags in `assets.cfg`;
    implement direct walls (`wall` assets, thickness, side flip, Infinite vs.
    Layer height, `Opaque`/`Translucent`/`None` light modes, automatic
    `asset_link_wall_end` endpoint caps, miter-limit beveling on sharp turns).
- **`[neon]` Non-destructive `Portal` (`D`) tool (`editor/portal`, `ux/editor`)**:
  - Implement `portal`-filtered placement snapping onto standalone and Area
    walls with live non-destructive geometry & shadow-occluder splitting (heals
    on move/resize/delete), optional freestanding placement, flip, and
    `Closed`/`Open`/`Window` light states.

---

## Areas — Abstract Multi-Ring Areas & Live Extrusions

- **`[design]` Parametric Area model & live extrusion pipeline (`editor/area`)**:
  - Spec multi-ring curved Area storage, boolean ops (`New`/`Union`/`Subtract`/
    `Intersect` via `geom/bool`), ordered live extrusion stack (`Floor`,
    `Wall`, `Path`, deterministic-seed `Scatter`), `Shift+Click` ring/island
    targeting, `Interior / Roofed` `roof_mask` flag, and `Detach / Bake`.
- **`[neon]` Area geometry, booleans & live extruders (`editor/area`)**:
  - Implement `src/editor/area.{h,c}` for `Rect`/`Ellipse`/`Poly`/`Freehand`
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

- **`[design]` Stacked `R8` terrain masks & GPU compositing (`editor/brush`, `engine`)**:
  - Spec per-layer sparse/tiled `R8` alpha masks (`16–32 px/grid-cell`), GPU
    mask texture lifecycle and world-tiled floor shader compositing, dab
    accumulation (Radius, Softness, Strength, Noise Edge, Erase, Smooth),
    coalesced undo tile deltas, and lossless WebP encoding.
- **`[neon]` Terrain-mask shader & painting engine (`engine`, `editor/brush`)**:
  - Add GLSL 450 masked-floor compositing shader (`make shaders`), GPU mask
    upload/sub-rect updates, and `src/editor/brush.{h,c}` stroke/erase/smooth
    rasterizer + undo deltas with unit tests.
- **`[neon]` `Terrain Brush` (`B`) tool (`ux/editor`)**:
  - Implement dual-ring Radius/Hardness cursor, `Wheel`/`Shift+Wheel`/
    `Alt+Wheel` controls, `Alt+Drag` erase, auto-filtered `floor` Assets, and
    Left Drawer brush controls.

---

## Props — Objects, Groups, Prefabs & Text

- **`[design]` Objects, red-channel tinting, Prefabs & dynamic system fonts (`editor`, `engine`, `assets`)**:
  - Spec Object transforms/variation, Dungeondraft red-channel custom-color
    recoloring (`asset_flag_colorable` + `custom_color_overrides`), in-map
    Groups (`Ctrl+G`) and `~/.locus/prefabs/` stamped-copy Prefabs, and
    dynamic lazy system font scanning in `engine/fonts`.
- **`[neon]` Red-channel recoloring & `Object` (`O`) tool (`engine`, `editor/object`, `ux/editor`)**:
  - Add optional red-channel hue-replacement shader path in `engine`, implement
    `src/editor/object.{h,c}` and `Object` tool (`Wheel`/`Shift+Wheel`/
    `Alt+Wheel`, H/V flip, tinting, Placement Variation jitter, multi-asset
    stamp cycling).
- **`[neon]` Groups & cross-map Prefab library (`editor/prefab`, `assets`, `ux/assets`)**:
  - Implement `Ctrl+G`/`Ctrl+Shift+G` grouping and `~/.locus/prefabs/` save,
    thumbnail, and stamp loading for mixed Objects/Lights/Paths/Text, exposed
    via a `Prefabs` filter in `ux_assets`.
- **`[neon]` Dynamic system fonts & `Text` (`T`) tool (`engine/fonts`, `editor/text`, `ux/editor`)**:
  - Grow `engine/fonts` face storage dynamically with lazy directory scanning
    (`/usr/share/fonts`, `/usr/local/share/fonts`, `~/.local/share/fonts`,
    `~/.fonts`), and implement `Text` authoring (world-space size, rotation,
    alignment, color, SDF halo, optional box, non-print GM layer support).

---

## Lighting — Level Lighting, Roof Masks & Elevation Gizmo

- **`[design]` Editor-to-`render_light` sync, cookies & elevation gizmo (`editor/light`, `engine/light`, `ux`)**:
  - Spec level ambiance/Sun state, Area `roof_mask` pass, height-class layer
    object/wall occlusion stamping, portal splits, optional `light`-kind cookie
    overlays, and on-canvas light gizmo ergonomics.
- **`[neon]` Live `render_light` scene sync & light cookies (`editor/light`, `engine/light`)**:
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

- **`[design]` `.locus` S-expr schema, portable asset bundling, session restore & export (`editor/io`, `ux`)**:
  - Spec versioned S-expression `.locus` format (locale-independent exact
    IEEE-754 floats, base64 lossless WebP `R8` masks, canonical asset URIs +
    cached `(w, h)` non-destructive missing-pack placeholders, and optional
    deduplicated `(embedded-assets ...)` payload table for portable maps),
    `~/.locus/locus.cfg` `(session ...)` form, `~/.locus/autosave/` crash
    recovery, and multi-sheet print tiling.
- **`[neon]` Atomic `.locus` save/load, embedded-asset fallback & missing-asset resilience (`editor/io`)**:
  - Implement `src/editor/io.{h,c}` using `utils/config` +
    `file_write_atomic()`, loading embedded asset payloads automatically as a
    map-scoped fallback when local packs are absent, non-destructive missing-
    pack placeholders + Scene warnings, and cross-OS float round-trip +
    `editor_io_fuzz` tests.
- **`[neon]` Exact session restore, autosave & script `(load)` (`ux`, `locus`)**:
  - Persist & restore last map, camera, level/layer, active tool/options,
    drawer states, and status toggles in `~/.locus/locus.cfg` via
    `config_splice_form()`, add `~/.locus/autosave/` crash recovery prompt, and
    wire `(load "<path>")` in [`src/ux/ux_script.c`](../src/ux/ux_script.c).
- **`[neon]` `Export` (`Ctrl+E`) — tiled print images & portable `.locus` maps (`editor/export`, `ux`)**:
  - Implement offscreen `render_target` export for single or batch-all levels
    (PNG/WebP/JPEG at map or override `GridPPI`, toggling grid/lighting/non-
    print layers), ANSI Engineering (`18×24"`, `24×36"`, `36×48"`) & ISO/US
    (`A4`–`A1`, `Letter`, `Tabloid`) presets, live sheet-tile preview, overlap
    margins, and corner crop/alignment marks.
  - Add **Portable Map (`.locus`)** export mode collecting and deduplicating
    every asset used in the map (including companion `wall_end` caps and light
    cookies) into an embedded self-contained `.locus` file for preservation and
    transfer.

---

## Backlog

- **VTT export (`editor/export`)**: Export Universal VTT (`.dd2vtt`) and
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
- **Procedural roofs & smart 9-slice tilesets (`assets` / `editor`)**: Explore
  indexing and rendering Dungeondraft `textures/roofs/` (`edge`/`hip`/`ridge`/
  `tiles`) and `textures/tilesets/smart*` auto-tile sheets once core editor
  areas and walls are in place.
