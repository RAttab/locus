# Project — Locus

Locus is a native Linux desktop TTRPG map-making application written in C23 and
OpenGL 4.3. It targets fast, low-latency authoring of battlemaps, dungeons, and
regional maps, packaged as a single self-contained executable with all runtime
resources baked in.

## Goals & Design Pillars

- **Purpose-built TTRPG authoring**: Core primitives map directly to tabletop
  needs—rooms, walls, props, labels, and line-of-sight lighting—rather than
  generic vector/photo editing.
- **Immediate, tactile workflow**: 60 Hz GPU-accelerated canvas and custom
  monospace UI with keyboard-first shortcuts and zero framework bloat.
- **Print-ready grid & DPI coordinate space**: Map geometry is anchored to a
  physical grid and target print DPI rather than arbitrary screen pixels,
  making print layouts and VTT exports first-class.
- **Single-file portability**: Fonts, shaders, textures, and sounds compile
  straight into `.rodata` (`src/res.S`); the binary runs without external
  installation directories.
- **Crash-safe persistence**: Versioned binary saves (`utils/save.h`) and
  S-expression configs (`utils/config.h`) commit via temporary files and atomic
  hardlink swaps (`utils/fs.h`).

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
  category, and symbol name.
- **History & Persistence**: Command/snapshot undo-redo stack, compact `.locus`
  project files, and flat image + VTT wall/light metadata export.

## Current Status

Locus was recently extracted from an earlier engine/UI codebase. The
foundational layers (`utils`, `engine`, `ui`, and `editor/coord`) are in place;
`ux` and `editor` are stripped to minimal scaffolding ready for map-authoring
implementation (see [architecture.md](architecture.md) and [todo.md](todo.md)).
