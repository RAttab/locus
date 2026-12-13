# Project — Locus

Locus is a native Linux desktop TTRPG map-making application written in C23 and
OpenGL 4.5. It targets fast, low-latency authoring of battlemaps, dungeons, and
regional maps, packaged as a single self-contained executable with all runtime
resources baked in.

## Goals & Design Pillars

- **Purpose-built TTRPG authoring**: Core primitives map directly to tabletop
  needs—rooms, walls, props, labels, and line-of-sight lighting—rather than
  generic vector/photo editing.
- **Immediate, tactile workflow**: Event-driven GPU-accelerated canvas and retained
  DSL layout & overlay UI with keyboard-first shortcuts and zero framework bloat.
- **Print-ready grid & DPI coordinate space**: Map geometry is anchored to a
  physical grid and target print DPI rather than arbitrary screen pixels,
  making print layouts and VTT exports first-class.
- **Single-file portability**: Fonts, UI icons, and shaders compile straight
  into `.rodata` via C23 `#embed`; the binary runs without external installation
  directories.
- **Crash-safe persistence**: S-expression configs (`utils/config.h`) commit via
  temporary files and atomic hardlink swaps (`utils/fs.h`).

## Core Tooling

| Tool / Domain | Scope |
| :--- | :--- |
| **Areas** | Polygonal, rectangular, and freeform regions for rooms, floors, water, and terrain biomes; patterned/textured fills; boolean union/subtract; optional automatic perimeter stroke generation. |
| **Lines** | Walls, cliffs, corridors, roads, paths, and rivers; configurable stroke width, caps, and repeating textures; per-segment metadata (e.g., light/movement occlusion, doors/windows). |
| **Objects** | Placed stamps, props, furniture, foliage, and tokens sourced from the assets database; translation, rotation, scale, tint, z-ordering, and optional shadow-casting footprints. |
| **Texts** | Room numbers, region titles, callouts, and GM notes; font face/size selection, alignment, background/halo contrast, and world-space vs. screen-space sizing. |
| **Lighting & Shadows** | Point, cone/directional, and ambient light sources with color, intensity, and falloff curves; 2D shadow casting and visibility polygons computed from occluding lines and objects. |

## Supporting Subsystems

- **Layer Management**: Ordered layer stack (e.g., terrain, grid, areas, walls,
  objects, lighting, annotations) supporting visibility toggles, edit locks,
  opacity/blending, reordering, and layer groups.
- **Assets Database**: Indexed catalog of built-in and user-imported stamps,
  tileable area/line textures, and fonts (`~/.locus`), searchable by tag,
  category, and asset name.
- **History & Persistence**: Command/snapshot undo-redo stack, compact `.locus`
  project files, and flat image + VTT wall/light metadata export.

## Current Status

The foundational layers are complete and covered by isolated unit, sanitizer,
Valgrind, analyzer, and fuzz/AFL test suites (`test/*_test.c`): `utils` (`arr`,
`vec*`, `ring*`, `htable`, `hset`, `bits`, `config`/`token`, `image`,
`str`, `color`, `fs`, `json`, `rng`), `geom` (adaptive curve flattening, path stroke
extrusion, multi-ring polygons, earcut triangulation, Martinez-Rueda-Feito
boolean operations, and 2D visibility polygons (`vis_poly()`)), `assets` (Godot
PCK v1/v2 reader, `.dungeondraft_pack` & loose folder scanner, `mmap`-backed
binary `assets.idx`, `~/.locus/assets.cfg` persistence, ranked multi-token
search, priority WebP disk cache, and bounded GPU texture LRU), `engine`
(windowed HiDPI GLFW + headless EGL context, OpenGL 4.5 DSA SSBO quad/mesh
renderer with clip/projection stacks, analytic SDF primitives (`render_rect`,
`render_line`, `render_circle`, `render_ellipse`), path and polygon meshes
(`render_path`, `render_poly`), linear/sRGB premultiplied compositing, nested
`render_target` FBOs, GPU 2D lighting/shadows (`render_light`), hybrid
raster/SDF FreeType atlas, embedded HiDPI `outline`/`filled` UI icon atlas
(`icons` / `render_icon`), one-shot `worker` threads and priority `worker_pool`s), `ui` (declarative DSL
layout, widgets including virtualized `ui_tile_grid`, overlay toolkit, and
scoped command/keybinding engine), `ux` (slot manager, built-in `cmds.toml`
manifest with `~/.locus/locus.cfg` persistence, `?` shortcut reference modal,
toolbar skeleton, showcase panel, docked asset browser with hover preview and
Libraries & Packs modal (`ux_assets`), interactive 2D lighting sandbox
(`ux_light`), and S-expression automation/capture scripts), and `editor/coord`.
Next steps build out `editor` map authoring and `ux` views (see
[architecture.md](architecture.md) and [todo.md](todo.md)).
