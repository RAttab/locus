# ADR-0011: Walls, Non-Destructive Portals, Objects/Prefabs & System Fonts

| Field | Value |
| :--- | :--- |
| **Date** | 2026-12-14 |
| **Status** | Accepted (partially superseded by ADR-0017) |
| **Modules** | [`docs/project.md`](../project.md), `src/assets/`, `src/engine/fonts.c`, `src/editor/` |

## Context

Four concrete gaps surfaced when reconciling `vision.md` with existing
subsystems: sharp-turn wall-end overlaps, portal bisection on live Area and
perspective walls (plus a typo filtering portals to `paths`), reusable prefab
scope vs. grouping, and exposing Linux system fonts inside `engine/fonts`
(currently capped at `font_face_cap = 16`).

## Decision

1. **Walls & Paths**:
   - **Paths (`P`)**: `path` assets, width, scale, `left`/`center`/`right`
     alignment, independent `none`/`fade`/`triangle` start/end styles.
   - **Walls (`W`)**: `wall` assets, Top-down (centered) vs. Perspective
     (left/right extruded, flippable), thickness, Infinite vs. Layer height
     toggle, and light-blocking mode (`Opaque` | `Translucent / Tinted` |
     `None`). Automatically caps open and portal-split endpoints with linked
     `asset_link_wall_end` companions and bevels sharp interior bends via
     miter-limit clamping.
   - Persist per-asset **Top-down vs. Perspective** default wall flags in
     `~/.locus/assets.cfg` (seeded by pack heuristics) so portals align cleanly
     on perspective walls.
2. **Non-destructive Portals (`D`)**:
   - Filter Assets to **`portal`** (fixing the `vision.md` typo).
   - Placing a portal on a standalone or live Area wall **non-destructively
     splits** the rendered wall geometry and `engine/light` occluder across the
     portal width—sliding, resizing, flipping, or deleting the portal heals the
     wall automatically. Optional freestanding placement supports trapdoors and
     arches.
   - Light states: `Closed` (blocks light), `Open` (passes light), and `Window`
     (tinted translucent via `engine/light` wall `opacity` & `tint`).
3. **Objects (`O`), Groups & Cross-Map Prefabs**:
   - Support rotation, scale, H/V flip, tint + Dungeondraft red-channel
     custom-color recoloring (`asset_flag_colorable`), plus optional **Placement
     Variation** (random rotation/scale/flip jitter and multi-asset stamp
     cycling).
   - `Ctrl+G` creates in-map groups; any group (objects + lights + paths + text)
     can be saved as a **stamped-copy Prefab** in `~/.locus/prefabs/` and
     browsed from `ux_assets` under a `Prefabs` filter across all maps.
4. **Text (`T`) & Lazy System Font Discovery**:
   - Scan standard Linux font directories (`/usr/share/fonts`,
     `/usr/local/share/fonts`, `~/.local/share/fonts`, `~/.fonts`) in pure C
     without adding `libfontconfig`, loading `.ttf`/`.otf` faces lazily into a
     dynamically grown `engine/fonts` face table alongside embedded IBM Plex.
   - World-space sizing, rotation, alignment, color, `render_text` SDF halos,
     and per-layer **Print/Export** visibility for GM-only annotations.

## Options Considered

- **Destructive wall bisection on portal placement**: Rejected; breaks live
  Area-extruded walls and makes moving or deleting doors tedious.
- **Live-linked Prefab instances**: Rejected for v1; stamped copies avoid
  surprising cross-map mutations while still delivering full reuse.
- **Map-local prefabs only / manual font file picker**: Rejected; reusable
  furniture/lighting prefabs and browsable system fonts are core TTRPG
  authoring ergonomics.

## Consequences

- `engine/fonts.c` needs its fixed `font_face_cap = 16` replaced with a dynamic
  array.
- `assets` gains a `Prefabs` filter/source and persisted wall perspective flags
  in `assets.cfg`.
