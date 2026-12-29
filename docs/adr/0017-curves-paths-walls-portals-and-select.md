# ADR-0017: Direct Curve Handles, Unified Path/Wall/Portal Geometry & Select Inspector Split

| Field | Value |
| :--- | :--- |
| **Date** | 2026-12-18 |
| **Status** | Accepted |
| **Modules** | [`src/geom.md`](../../src/geom.md), [`src/engine.md`](../../src/engine.md), [`src/assets.md`](../../src/assets.md), [`src/map.md`](../../src/map.md), [`src/session.md`](../../src/session.md), [`src/ui.md`](../../src/ui.md), [`src/chrome.md`](../../src/chrome.md), [`src/panels.md`](../../src/panels.md), [`src/editor.md`](../../src/editor.md) |
| **Refines** | [ADR-0007](0007-editor-workspace-chrome.md), [ADR-0009](0009-parametric-areas-and-curves.md), [ADR-0011](0011-walls-portals-props-and-text.md), [ADR-0016](0016-ux-module-split-session-hub-and-ui-ergonomics.md) |

## Context

Implementing the first interactive authoring tools (`Select`, `Path`, `Wall`,
`Portal`) surfaced five concrete architectural refinements against earlier vision
ADRs:

1. **Panel density & control duplication**: `Scene (Y)` is already dense with Levels
   (list, floor background, scale, tint, blur) and 10+ Height-Class Layers (filter,
   list, height, slot, flags). Nesting hundreds of scene entities into `Scene`
   crowds layer management, while duplicating `Path`/`Wall`/`Portal` controls inside
   `Select (V)` creates drift and widget bloat.
2. **Wall perspective heuristics**: Dungeondraft packs provide no reliable filename
   or metadata signal distinguishing top-down from perspective wall strips. The
   actual geometric difference is simply stroke alignment (`Center` vs. one-sided
   `Left`/`Right` extrusion).
3. **Canvas texture residency & wrapping**: `assets_db` previously served only
   `128px` thumbs and an `8`-slot `1024px` hover preview LRU using
   `GL_CLAMP_TO_EDGE`, whereas Paths/Walls require horizontal `GL_REPEAT`, native
   detail (up to `4096px`), and high residency across maps with many distinct
   assets.
4. **Bulk selection visibility**: Bounding boxes alone become unreadable under
   multi-layer bulk selection, and simple multiplicative tinting disappears on dark
   stone walls.
5. **Exact curve-to-portal anchoring**: Portals placed on curved or closed walls
   must survive vertex moves, inserts, deletes, map resizes, and overlapping cutouts
   without leaving slivers or duplicate `wall_end` caps at closed-loop seams.

## Decision

1. **Unified `map/curve` primitive & smart direct handles**:
   - Store per-vertex `{ pos, fillet, smooth }`, per-segment
     `{ kind (line|bulge|quad|cubic), bulge, c1, c2 }`, and curve-level
     `{ closed, catmull_rom }`.
   - Corner `fillet` applies between straight `line` segments (ignored adjacent to
     curved segments or in Auto-Smooth / Catmull-Rom mode) with symmetric $O(N)$
     edge-budget clamping so neighboring fillets never overlap; `smooth` enforces
     collinear C¹ cubic tangents.
   - Flattening preserves exact `(seg_ix, seg_t) <-> arc_s` bijection and runs a
     sweep-line self-intersection pass (`geom_segs_intersect()`) highlighting
     crossing segments in `status.error` (`#EB6B6B`).
   - `Path (P)` and `Wall (W)` share one click/click-drag Bezier draw + post-finish
     direct handle controller (`editor/curve_edit.c`), with `Shift` momentarily
     inverting `Snap`, magnetic vertex-to-vertex endpoint snapping, and smart
     curve-handle snapping (quarter-circle grid-step & max-radius fillets,
     `0`/`90°`/`180°` bulges, `45°`/`90°`/tangent Bezier handles).

2. **Paths, Walls (`path_align`), and Non-Destructive Portals**:
   - **Natural asset sizing (`map_asset_ppc = 256.0`)**: Floor backgrounds, Paths,
     Walls (+ linked `wall_end` caps), and Portals derive their `1.0x` world
     dimensions from `(w, h) / 256` (Dungeondraft canonical `256 px/cell`, decoupled
     from map print `GridPPI`) and expose a single uniform `Scale` (`1.00x` default)
     multiplier; textured Portals preserve their own natural `(h / w)` aspect ratio
     when hosted in walls, while untextured entities use clean cell-unit fallbacks.
   - **Paths**: Extend `geom/path` with `flip_v` and independent start/end `None` /
     `Fade` (vertex alpha ramp) / `Triangle` (width pinch) endings plus a taper
     toggle (`Len`, defaulting to half-width, vs. `Last Segment` resolved to logical
     curve segment arc length).
   - **Walls** *(partially supersedes
     [ADR-0011](0011-walls-portals-props-and-text.md) §1)*: Drop `assets.cfg` wall
     perspective flags and pack heuristics; represent top-down vs. perspective
     directly via `map_wall.align` (`Center` / `Left` / `Right`) + `flip` (swapping
     `Left` ↔ `Right`, mirroring texture `V` on `Center`). Hide
     `asset_flag_wall_end` from `assets_query()` by default while auto-placing
     linked `asset_link_wall_end` caps at open and portal-split endpoints (per-wall
     toggle, default on; start caps invert `flip_y` alongside their `+π` outward
     rotation to preserve cross-wall `V` parity). Keep shadow occluders on the drawn
     base centerline via `map_wall_extract_lights()`.
   - **Portals**: Anchor by `(host_id, host_ring, seg_ix, seg_t)` + uniform `scale`
     + `flipped` + `Closed` / `Open` / `Window` light states (editor-only state
     overlay; never alters exported art). Merge overlapping cutouts (wrapping modulo
     `L` and seam-stitching closed loops across vertex `0` to prevent duplicate end
     caps), cascade-delete anchored portals with their host wall in one undo step,
     and support magnetic wall snap with empty-space / `Alt` freestanding placement.
   - **Document ownership & exact resize**: `map_level` owns typed
     `paths`/`walls`/`portals` arrays indexed in `map.id_index` and `level.spatial`;
     `map_layer` owns `arr(map_id) items` for mixed-type Z-order (hosted portals
     inherit their host wall's layer and render directly above it).
     `map_hist_resize()` snapshots pre-shift `struct pt`s alongside BVH boxes for
     bit-exact undo.

3. **Configurable VRAM-budgeted canvas GPU texture LRU (`assets_db_tex_get`)**:
   - Add a 3rd `canvas` GPU texture LRU in `src/assets/cache.c` (max `4096px`,
     kind-derived hardware wrap modes: `floor` repeat/repeat, `path`/`wall`
     repeat/clamp, `portal`/`object`/`light` clamp/clamp, async high-priority decode
     with thumb fallback).
   - Budget by estimated VRAM bytes (`64..8192 MiB`, default `512 MiB`, entry safety
     cap `2048`), configurable live via `assets_db_set_canvas_budget()` from
     **Preferences → General** and persisted under `(prefs (gpu-cache-mb ...))` in
     `~/.locus/locus.cfg`.

4. **`Select (V)` `Objects | Inspector` split & zero-duplication Inspector reuse**
   *(partially supersedes [ADR-0007](0007-editor-workspace-chrome.md) §4)*:
   - Keep `Scene (Y)` strictly focused on **Levels & Height-Class Layers** (removing
     its placeholder `"Areas (0)"` outliner row).
   - Host pinned **Selection Filters** (Kind icon toggles with `Alt+Click` solo +
     Layer scope dropdown governing both canvas picking and tree) and
     **`Objects | Inspector`** tabs in `Select (V)`.
   - `Objects` displays a searchable Layer → Entity (+ nested hosted Portal)
     `ui_tree` with `16×16` cached asset thumbnails on the left (kind icon fallback)
     and a subtle right-side kind icon, supporting `Ctrl`/`Shift` multi-select and
     clicking a Layer row to bulk-select its filtered unlocked items.
   - `Inspector` stays in `Select` canvas mode while reusing
     `Path`/`Wall`/`Portal`'s existing retained tool subtrees in
     `editor/tool_panel.c` for single and homogeneous multi-select (generalizing
     `session_pick_*` for amber live-audition entity asset swapping); mixed
     multi-select shows clickable kind breakdown chips + Layer move + Delete.

5. **Alpha-masked Highlight Tint wash**:
   - Add `mesh_flag_alpha_mask` / `tex_flag_alpha_mask` to `mesh.frag` and
     `quad_tex.frag` plus `rgba_mul` vertex-color modulation in
     `render_mesh_pack_vert()`.
   - When bottom-bar `Highlight` is ON, draw the configurable RGBA **Highlight
     Tint** (Preferences → General, `(prefs (highlight-tint "#38BDF873"))`) over all
     selected entities — or over all entities on the active layer when selection is
     empty — respecting exact texture alpha silhouettes and ribbon edge-AA without
     dimming the map or allocating offscreen FBOs.

## Alternatives Considered

- **Separate cloned inspector widgets inside `tools/select.c`**: Rejected;
  duplicates dozens of controls and widget IDs across tools and risks behavioral
  drift.
- **Per-asset wall perspective heuristics persisted in `assets.cfg`**: Rejected;
  Dungeondraft pack names lack consistent perspective signals, whereas explicit
  `Center` / `Left` / `Right` alignment on the Wall tool is direct, transparent, and
  gives anchored portals exact extrusion geometry.
- **Dynamic 2D texture atlas for canvas assets**: Rejected; breaks hardware
  `GL_REPEAT` and mipmaps on tiled floors/paths/walls and introduces 2D bin-packing
  fragmentation.
- **Offscreen FBO highlight pass or pure multiplicative tint**: Rejected; FBO passes
  add unnecessary memory/blit overhead, while multiplicative tint disappears on dark
  stone walls.

## Consequences

- **Positive**: Zero duplicated tool inspector controls, fast multi-layer filtering
  and bulk selection in `Select`, crisp dark/light highlight visibility,
  hardware-tiled native-res canvas textures with user-tunable VRAM cap, and
  watertight closed-loop portal splitting ready for `Areas` (`host_ring`) and
  `Lighting` (`map_wall_extract_lights()`).
- **Tradeoff**: `Path`, `Wall`, and `Portal` tools each support a small
  `set_inspect` branch to target either tool defaults or selected entity IDs, and
  `ui_tree` gains lightweight thumbnail + multi-select fields.

## Amendment (Centered Ribbon Extrusion & Flip)

- **Walls and Paths always extrude centered (`path_align_center`)**: Real
  Dungeondraft perspective wall textures and one-sided shadow paths bake asymmetric
  padding inside their textures, whereas one-sided `Left`/`Right` extrusion floats
  art away from the draw spine and introduces asymmetric inner-corner pinch
  artifacts. Removed `map_wall.align`, `map_wall_effective_align()`, and
  `map_path.align`, keeping `flip` (`F`, cross-ribbon `v`-mirroring) on both Walls
  and Paths.
