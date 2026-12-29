# Project — Locus

Locus is a native Linux desktop TTRPG map-making application written in C23 and
OpenGL 4.5. It targets fast, low-latency authoring of print-ready battlemaps and
dungeons, packaged as a single self-contained executable with embedded fonts,
icons, and shaders.

See [`docs/chrome.md`](chrome.md) for the workspace layout, panels, and input grammar,
and [`docs/todo.md`](todo.md) for the staged implementation roadmap.

## Goals & Design Pillars

- **Purpose-built TTRPG authoring**: Core primitives map directly to tabletop
  needs—parametric rooms/areas, blended terrain, walls/portals, objects, labels,
  and 2D height-aware lighting—rather than generic vector/photo editing.
- **Vertical-first, tactile workflow**: Compact left icon rail, full-height
  overlay drawers, keyboard-centric UI switching, and mouse-centric canvas
  drawing (see [`docs/chrome.md`](chrome.md)).
- **Print-ready grid & PPI world space**: Geometry lives in exact grid-cell
  units with upfront, mutable `GridPPI`, making engineering-sheet prints and
  future VTT exports first-class.
- **Single-file portability**: Fonts, UI icons, and shaders compile straight
  into `.rodata` via C23 `#embed`; maps save into single `.locus` files.
- **Crash-safe, deterministic persistence**: Versioned S-expression files commit
  via atomic swaps (`utils/fs.h`) with locale-independent exact IEEE-754 float
  round-tripping for reliable cross-OS opening.

## Map Domain Model

| Concept | Definition & Contracts |
| :--- | :--- |
| **Map (`.locus`)** | Ordered stack of **Levels** sharing grid geometry (`W × H` cells, square or pointy/flat hex), in-world cell scale & unit (`ft`/`m`/`mi`/`km`/`cells`, with a global default preference in `~/.locus/locus.cfg`), physical print cell size (`cell_in`, default `1.0"`, e.g. `0.5"` half-scale), and target `GridPPI`, saved in a single `.locus` file. |
| **World Space** | `double` **grid-cell units** (`1.0` = 1 square side or 1 hex flat-to-flat width). `[0..W] × [0..H]` defines the grid/print frame; overhanging art is permitted during editing (clipped on export) with non-destructive 4-edge expand/crop. |
| **Grid & Snapping** | Square (default), Pointy-top Hex, or Flat-top Hex with configurable line style/color/opacity. Sub-grid snap divisions (`1`, `1/2`, `1/4`; hex centers/edges/vertices) with momentary snap-invert while dragging. |
| **Level** | One visible floor/elevation of a map (e.g., Cellar, Ground, Upper Gallery). Owns its layer stack, abstract Areas, level-global lighting/sun/ambiance, and a floor background (floor texture or transparent). Transparent levels optionally reveal and blur the level beneath. |
| **Layer (Height Class)** | Ordered Z-stack container within a Level, seeded from user-configurable global defaults and customizable per level. Each layer defines a **shadow height** in grid units (`0.0`, `1.0`, `2.5`, `∞`, etc.) shared by all items on that layer (height-class workflow—no per-object height overrides), a `[1..9, 0]` shortcut slot (`Alt+1..9, Alt+0`), visibility, edit lock, and a **Print/Export** flag (e.g., hiding GM annotations on player prints). |
| **Area (Abstract)** | Multi-ring closed curve polygon (supporting holes, islands, union/subtract/intersect booleans, and direct curve editing). Not bound to a single layer—its live parametric extrusions and scatters target individual layers. |
| **Curve Primitive** | Shared open/closed polyline representation for Areas, Walls, and Paths supporting sharp vertices, live corner fillets/rounding, midpoint circular-arc bulges, quadratic/cubic Beziers, and a C¹-tangent Catmull-Rom mode. Self-intersections highlight in `status.error` red (`#EB6B6B`). |

## Core Tools

### Areas (Abstract Parametric Shapes)

Areas are the sole abstract geometric primitive so room/region boundaries can be
reused across multiple layers without redrawing:

- **Creation & booleans**: `Rect`, `Ellipse`, `Poly`, `Freehand`, and `Circle Brush`
  (swept multi-ring capsule + optional rocky roughness for cave carving) shapes;
  `New`, `Union`, `Subtract`, and `Intersect` operations; direct curve/vertex
  editing on the perimeter.
- **Live parametric extrusions**: Each Area owns an ordered list of live
  operations that update in real time whenever the Area is reshaped:
  - **Surface → Extrude Floor**: Fills all or `[All | Pick]`-targeted
    (`editor.area_pick`) non-hole islands onto a target layer (`floor` assets;
    scale, rotation, tint, and auto-linked border).
  - **Surface → Scatter Objects**: Distributes a multi-asset palette onto a
    target layer (`object` assets) over all or `[All | Pick]`-targeted islands
    using a deterministic PRNG seed with density, spread, scale/rotation
    jitter, and perimeter-overlap controls.
  - **Perimeter → Extrude Walls / Paths**: Strokes all or `[All | Pick]`-targeted
    (`editor.area_pick`) outer/hole rings onto a target layer using the standard
    Wall or Path settings.
- **Interior / Roofed flag**: Optional toggle feeding `engine/light`'s
  `roof_mask` so interior areas automatically block sunlight and switch from
  outdoor to indoor ambient lighting.
- **Detach / Bake**: Any live extrusion or scatter can be detached into
  independent standalone Walls, Paths, or Objects at any time.

### Terrain Brush

Soft-feathered multi-material floor blending complementing crisp vector Areas:

- **Stacked per-layer `R8` alpha masks**: Each painted `floor` asset stores a
  sparse chunked (`64×64` @ `32 px/cell`) GPU-backed `R8` mask (compressed as
  tiled lossless WebP inside `.locus`) as an ordered item in its Layer's
  Z-stack—eliminating fixed 4-slot terrain caps, allowing soft moss, puddles,
  snow, or scorch marks to be painted *above* stone floors on upper layers, and
  automatically casting height-buffer shadows when painted on `shadow_h > 0`
  layers.
- **Controls**: Paint, Erase (`Active` / `All` target scope), and Smooth modes;
  **Radius**, **Softness / Feather**, **Strength / Flow** (gradual pressure-like
  build-up), **Organic Noise Edge**, and per-mask `Scale`/`Angle`/`Tint`.

### Paths, Walls & Portals

Standalone Paths and Walls draw directly with live textured preview (sharing the
same direct curve handles as Areas):

- **Paths** (`path` assets): Uniform scale (`1.0x` = natural `256 px/cell` asset
  dimensions), `Center`/`Left`/`Right` extrusion alignment,
  `Miter`/`Bevel`/`Round` joins, tint, and independent start/end styles (`None`,
  `Fade`, `Triangle` with configurable taper length or last-segment mode).
- **Walls** (`wall` assets): Uniform scale (`1.0x` = natural `256 px/cell` asset
  dimensions), centerline extrusion with `Flip` (`v`-mirroring), join, tint,
  **Infinite vs. Layer height** toggle (default `Height = Layer`, with default
  `Walls` layer `shadow_h = 3.0`), and light mode (`Opaque`, `Translucent`,
  `None` with tint/opacity). Automatically places linked `wall_end` companion
  caps (`asset_link_wall_end`) at open/portal endpoints (toggleable per wall)
  and clamps sharp interior corners via miter-limit beveling.
- **Portals** (`portal` or `object` assets): Snap magnetically onto standalone or live
  Area-extruded walls with **non-destructive wall splitting** (wall geometry
  and shadow occluders heal automatically when the portal moves, resizes, or is
  deleted; optional freestanding placement for trapdoors/arches), and support
  `Closed` (blocks light), `Open` (passes light), and `Window` (tinted
  translucent) light states.

### Objects, Groups & Prefabs

- **Objects** (`object` assets): Placed on the active height-class layer with
  rotation, scale, H/V flip, and tinting (including Dungeondraft red-channel
  custom-color recoloring for `colorable` assets). Optional **Placement
  Variation** adds random rotation/scale/flip jitter and multi-asset stamp
  cycling.
- **Groups & Prefabs**: `Ctrl+G` groups mixed in-map selections (objects,
  lights, paths, text) for unified transforms. Any group can be saved as a
  reusable **stamped-copy Prefab** in `~/.locus/prefabs/` and browsed from the
  Assets panel (`Prefabs` filter) across all maps.

### Text

- World-space labels, room numbers, and callouts with rotation, alignment,
  color, optional background box, and `engine/fonts` SDF halo/outline.
- Discovers system `.ttf`/`.otf` fonts via lazy directory scan
  (`/usr/share/fonts`, `/usr/local/share/fonts`, `~/.local/share/fonts`,
  `~/.fonts`) alongside embedded IBM Plex faces, backed by a dynamically grown
  font face table.
- GM notes live on layers with the **Print/Export** flag disabled for clean
  player handouts.

### Lighting & Shadows

Driven by `engine/light`'s HDR 2D shadow/AO pipeline, configured per Level:

- **Ambiance**: Outdoor and indoor ambient color/brightness (split via Area
  `roof_mask` and optional `roof_height` roof-plane sun blocking), directional
  Sun/Moon (enabled, azimuth, elevation, intensity, `Indoor` pass-through,
  softness/falloff, tint), `Walls` (`Hard Walls`), `Objects` (`Object Shadows`),
  `Obj Edges` (`Smooth`, `Soft Penumbra`), `Lightmap` (`Denoise`), Contact AO,
  and `Tone & Style` (`Exposure`, `Highlights`, `Shadow Desat`, `Shadow Floor`,
  `Style Bands`, `Band Scope`, `Band Soft`).
- **Sources** (`light` assets): Not bound to a layer; each light carries its own
  explicit world height `z`, point or cone geometry (angle, spread, cone soft),
  `Falloff` (`Smooth`/`Tabletop`/`Sharp`), optional per-light `Bands` override,
  radius, core radius, source softness, intensity, tint (plus optional rim tint),
  and optional light cookie overlay.
- **Layer shadow heights**: All layer heights are exposed directly in the
  Lighting drawer alongside light/sun controls for one-place live shadow tuning.

## Persistence, History & Export

- **`.locus` format**: Single versioned S-expression file (`utils/config.h`)
  written via `file_write_atomic()`. Coordinates serialize with
  locale-independent exact IEEE-754 round-trip precision; `R8` brush masks embed
  as base64 lossless WebP chunks. Standard saves reference assets by stable
  canonical URI plus cached `(w, h)` (rendering non-destructive placeholders and
  warnings if a pack is missing). Portable exports may also include an optional
  deduplicated `(embedded-assets ...)` block carrying the original encoded bytes
  and flags of every asset used in the map so the file opens intact on any
  machine without installed asset packs.
- **History**: In-memory **branching undo tree** with coalesced reversible
  deltas, clickable timeline, and named session bookmarks, paired with periodic
  `~/.locus/autosave/` crash recovery.
- **Session restore**: `~/.locus/locus.cfg` restores the last opened map,
  camera, active level/layer, active tool/options, drawer states, and status-bar
  toggles on launch.
- **Export (`Ctrl+E`)**:
  - **Print-first image export**: Export single or all levels to PNG/WebP/JPEG
    at map or override `GridPPI` and physical cell size (`1.0"` standard,
    `0.5"` half-scale, or custom), toggling grid overlay, lighting, and non-print
    layers. Supports an optional **target file-size cap** so Locus recommends
    format, quality, and `GridPPI` adjustments to fit print-service upload
    limits. Built-in **ANSI Engineering (`18×24"`, `24×36"`, `36×48"`)** and
    **ISO/US (`A4`–`A1`, `Letter`, `Tabloid`)** presets split oversized maps
    into tiled sheets with live preview, overlap margins, and corner
    crop/alignment marks.
  - **Portable `.locus` export**: Collects and deduplicates every asset
    referenced by the map (including companion `wall_end` caps and light
    cookies) and writes a self-contained `.locus` file with embedded original
    asset payloads for archival and cross-machine transfer.
  - *(UVTT / Foundry VTT metadata export is planned post-v1.)*

## Current Status

Foundational and core editor subsystems are complete and covered by isolated
unit, sanitizer, Valgrind, `-fanalyzer`, and fuzz/AFL suites (`test/*_test.c`):

| Module | Implemented |
| :--- | :--- |
| [`utils`](../src/utils.md) | Containers, `b64`, `config`/`token`, `json`, `image`, `str` + deterministic Ryū `str_f64` I/O, `color`, `fs`, `rng`. |
| [`geom`](../src/geom.md) | Dynamic `bvh`, curves + iterative RDP simplification, path extrusion, multi-ring polygons, disk Minkowski sweep + fBm roughening, earcut triangulation, exact Martínez–Rueda–Feito booleans, CPU visibility polygons. |
| [`map`](../src/map.md) | `double` grid-cell world space, square/hex grids & 13 print/VTT presets, multi-level/layer model with 10-slot `(default-layers ...)` persistence and 4-edge resize, level lighting + 5 built-in / `(light-presets ...)` presets, sparse `R8` terrain brushes (`XOR+RLE` deltas), `prefab` v1 with lights, and branching undo/redo `history` tree. |
| [`io`](../src/io.md) | `.locus` v1 persistence with portable `(embedded-assets ...)` and fast probes, `.prefab` v1, Dungeondraft `.dungeondraft_map` v3 import/export, print-sheet tiling & size-cap advisor, and `(export-presets ...)`. |
| [`assets`](../src/assets.md) | Godot PCK v1/v2 reader, `.dungeondraft_pack` & loose scanner, `mmap` `assets.idx`, ranked search, companion links, sharded WebP cache, and GPU LRU. |
| [`engine`](../src/engine.md) | GLFW + headless EGL, OpenGL 4.5 DSA SSBO quad/mesh/masked renderer, paged `render_atlas` tile allocator, nested `render_target` FBOs, GPU 2D HDR `render_light` shadows/AO + rotated cookies, hybrid raster/SDF FreeType atlas + system font discovery, embedded HiDPI UI icons, and worker threads/pools. |
| [`ui`](../src/ui.md) | Retained layout DSL, widgets, overlays, `ui_file_dialog` with live preview pane, and scoped command/keybinding engine. |
| [`session`](../src/session.md) | Headless workspace state hub, `.locus` / `.dungeondraft_map` I/O, topic notifications, and camera/pick/preset/lighting management. |
| [`chrome`](../src/chrome.md) | Slot manager, `cmds.toml` manifest, `?` shortcut modal, `chrome_rail`/`chrome_status`, `chrome_workspace`, `autosave` crash recovery, `session_cfg` restore, `file_ops` lifecycle, and `chrome_script` automation. |
| [`panels`](../src/panels.md) | `map`/`scene`/`history` drawers, `assets` browser with per-tool filter profiles, `new_map`/`export`/`prefs` modals (`Highlight Tint`, VRAM cache cap, `Lightmap Scale`, `Lighting Presets`, `Export Presets`), `showcase`, and `light` sandbox. |
| [`editor`](../src/editor.md) | Unified live/offscreen canvas (`editor_render_level_image()`) with `render_light`, `Area.roofed` `roof_mask`, multi-layer height occlusion, `render_atlas`-backed brush masks, shared left tool-options & reused Inspector drawer, direct curve handles, elevation stem gizmo, and `Select`, `Area` (with `Circle Brush`), `Terrain Brush`, `Path`, `Wall`, `Portal`, `Object`, `Text`, and `Light` tools. |

Next stages implement guides, polish, and performance benchmarking (see
[`docs/todo.md`](todo.md)).
