# ADR-0018: Parametric Multi-Ring Areas, Live Extrusions & Scatter

| Field | Value |
| :--- | :--- |
| **Date** | 2026-12-21 |
| **Status** | Accepted |
| **Modules** | [`src/geom.md`](../../src/geom.md), [`src/map.md`](../../src/map.md), [`src/session.md`](../../src/session.md), [`src/ui.md`](../../src/ui.md), [`src/panels.md`](../../src/panels.md), [`src/chrome.md`](../../src/chrome.md), [`src/editor.md`](../../src/editor.md) |
| **Refines** | [ADR-0009](0009-parametric-areas-and-curves.md), [ADR-0017](0017-curves-paths-walls-portals-and-select.md) |

## Context

`Areas` (`docs/todo.md`) introduces abstract multi-ring curved polygons whose
surfaces and perimeters drive live multi-layer extrusions (`Floor`, `Wall`, `Path`,
`Scatter`). Implementing this cleanly on top of the `Path`/`Wall`/`Portal`/`Select`
foundations ([ADR-0017](0017-curves-paths-walls-portals-and-select.md)) required
settling seven concrete architectural decisions:

1. **Curve rings vs. booleans**: `geom/bool` (`poly_bool`) operates on flattened
   polylines (`struct poly`), while users expect direct Bezier/fillet/bulge handle
   editing on Area perimeters after applying `Union`/`Subtract`/`Intersect`.
2. **Extrusion Z-order & multi-wall Portal hosting**: An Area is layer-independent
   while each extrusion targets a height-class layer (`Floor`, `Walls`, `Low Props`,
   etc.) and may host Portals along any perimeter ring.
3. **Individual island/perimeter targeting**: Extrusions should default to acting on
   all rings/islands at once, while letting users pick and choose specific islands
   (for `Floor`/`Scatter`) or individual outer/hole rings (for `Wall`/`Path`).
4. **Linked floor borders**: `assets/scan_link.c` already indexes
   `asset_link_material` companions (`*_tile` floor ↔ `*_border` path) just like
   `asset_link_wall_end`.
5. **Scatter stability & staging**: Standalone `map_object` entities belong to the
   later `Props` stage, yet live debris/prop scatter is a core Area use case and
   must not "swim" across the room when dragging a wall or moving the Area.
6. **Keybinding & modifier collisions**: In `src/chrome/cmds.toml`, `L` is already
   bound to `Light Tool` and `Shift` momentarily inverts Grid Snap across canvas
   tools.
7. **`Select (V)` integration**: An abstract multi-layer Area must not be duplicated
   across multiple Layer rows in the `Objects` tree, yet clicking any of its
   extrusions on canvas should select and move the Area cleanly.

## Decision

1. **Editable closed `map_curve` rings with per-island boolean fast-paths**:
   - `struct map_area` lives on `map_level->areas` (layer-independent) and stores
     closed `struct map_area_ring { uint32_t id; struct map_curve curve; }` entries
     with monotonic per-Area `ring_id`s, a `struct pt origin` anchor (shifted on
     Area move and snapshotted in `map_hist_resize()` for bit-exact undo), and a
     `bool roofed` (`Interior / Roofed`) flag (`map_area_roof_poly()` ready for
     `Lighting`).
   - Expose `poly_classify()` in `src/geom/poly.{h,c}` (wrapping
     `geom_ring_classify()`) for even-odd island/hole nesting.
   - `map_area_apply_bool()` runs per island component: untouched islands keep exact
     parametric curves, `ring_id`s, `Pick` membership, and portal anchors;
     strictly-contained `Subtract` appends an exact CCW hole ring;
     strictly-contained `Union` appends an exact CW island ring; overlapping regions
     run `poly_bool()` and rebuild clean rings. Modified rings inherit `Pick`
     inclusion from overlapping ancestors; hosted portals re-anchor to the closest
     point on surviving targeted rings within wall-thickness tolerance or detach to
     freestanding (one undo step). Empty `Subtract`/`Intersect` returns
     `map_area_bool_empty` (rejected cleanly with a status toast).
   - Direct handle drags that self-intersect or cross sibling rings remain
     non-destructively editable with `status.error` red highlights while
     Floor/Scatter triangulation safely runs `poly_clean()`.

2. **First-class `map_kind_area_op` IDs, shared styles & linked floor borders**:
   - Extract `struct map_path_style` and `struct map_wall_style` so `map_area_op`
     reuses `map_wall_build_split()`, `map_wall_extract_lights()`,
     `map_portal_pose_eval()`, and `map_path_build_mesh()` verbatim via transient
     adapters.
   - Each live extrusion receives a first-class `map_kind_area_op` ID packed O(1) in
     `map.id_index` as `(lvl_ix << 52) | (area_ix << 20) | op_ix`, inserted into its
     target `layer->items` for exact Z-order interleaving and dual-indexed in
     `lvl->spatial` BVH alongside `map_kind_area`.
   - Hosted Portals anchor to `(host.id = wall_op_id, host.ring = stable_ring_id)`,
     supporting multiple Wall extrusions per Area and seamless `Detach / Bake`
     re-anchoring onto standalone `map_wall`s (`host.ring = 0`).
   - `struct map_area_floor_op` adds `border.{ asset, enabled, flip, scale }`
     auto-resolved via `session_resolve_floor_border()` (`asset_link_material` →
     `asset_kind_path`, mirroring `wall.end_cap`), stroking all outer and hole rings
     of targeted islands when enabled (with live amber audition preview and BVH
     border padding).

3. **Ring/Island targeting (`[All | Pick]`) & origin-anchored Scatter**:
   - Extrusions default to `map_area_target_all`; toggling `Pick` enters
     `editor.area_pick` mode where eligible Islands (`Floor`/`Scatter`) or Perimeter
     Rings (`Wall`/`Path`) highlight on canvas hover and single-click toggles
     membership live (`Esc`/`Enter`/`All` exits).
   - `map_area_build_scatter()` runs a deterministic jittered spatial grid +
     min-spacing rejection in `(world - area->origin)` space (capped by cell/item
     safety limits), keeping interior instances locked while reshaping edges and
     moving instances with the Area. Multi-asset `object` palettes use an inline
     thumbnail strip + amber toggle-add pick mode (`session_pick_scatter_palette` +
     `ui_tile.picked`) in `panels/assets` with live canvas preview and single-undo
     `Apply`/`Enter`. Live Scatter ships now; Scatter `Detach / Bake` defers until
     `Props` introduces `map_object`.

4. **Conflict-free `Area (A)` UX & Area-centric `Select (V)`**:
   - New Areas start empty/abstract with one-click `+ Floor`, `+ Wall`, `+ Path`,
     `+ Scatter` buttons targeting smart default layers (`Floor`, `Walls`,
     `Ground`/`Low Props`, or active layer fallback).
   - Shortcuts in `editor.area`: `R` Rect, `E` Ellipse (4-cubic-arc), `C`
     Curve/Poly, `F` Freehand (RDP + Catmull-Rom), `1` New, `2` Union, `3` Subtract,
     `4` Intersect, `S` Auto-Smooth, `Alt+Drag` momentary Subtract, `Shift` Grid
     Snap invert, `Esc` exit/deselect.
   - `Select (V)` adds an `Areas` Kind filter toggle and a dedicated `Areas` top
     group in `Objects` (expandable to live extrusions with target-layer badges +
     nested hosted portals under Wall extrusions). Clicking an Area outline or any
     live extrusion selects the Area, moves all extrusions together, reuses the
     Area/Extrusion Inspector in `Select → Inspector` (hiding the creation-only
     Shape/Boolean strip), and double-click enters multi-ring direct curve editing
     (`editor/curve_target.c`).

## Alternatives Considered

- **Non-destructive CSG shape stack**: Rejected; prevents direct Bezier/fillet
  handle editing on merged room perimeters.
- **Per-edge Perimeter targeting**: Deferred; ring/island granularity keeps
  closed-loop wall/path extrusion and stable `ring_id` semantics simple, with
  `Detach / Bake` available for arbitrary open wall edits.
- **Implicit per-layer Area scan (no `layer->items` IDs)**: Rejected; prevents
  Z-order interleaving with standalone entities and complicates multi-wall Portal
  hosting.
- **Bbox-seeded Poisson-disc scatter**: Rejected; causes every scattered prop in a
  room to jump/swim whenever any wall vertex is dragged.
- **Forking `ui_tile_grid` for multi-asset palette pick**: Rejected; a single
  `bool picked` flag on `struct ui_tile` reuses the existing Assets drawer and
  filter stack cleanly.

## Consequences

- **Positive**: Exact parametric curves survive untouched booleans, floor borders
  work out of the box with linked Dungeondraft materials, debris stays anchored
  during wall drags, and Wall/Path/Portal/Curve editing code is shared with zero
  duplication.
- **Tradeoff**: `map_path` and `map_wall` callers access style properties through
  `.style.*`, and `lvl->spatial` tracks both `map_kind_area` and `map_kind_area_op`
  leaves (kept consistent by `map_areas.c` and verified by `map_validate()`).
