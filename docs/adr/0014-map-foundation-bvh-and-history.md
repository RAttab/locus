# ADR-0014: Headless `map` Module, Dynamic BVH, Ryū Float I/O & Branching History

| Field | Value |
| :--- | :--- |
| **Date** | 2026-12-14 |
| **Status** | Accepted |
| **Modules** | [`src/map.md`](../../src/map.md), [`src/geom.md`](../../src/geom.md), [`src/utils.md`](../../src/utils.md), [`algos/ryu.html`](../../algos/ryu.html), [`algos/bvh.html`](../../algos/bvh.html), [`algos/hex.html`](../../algos/hex.html) |

## Context

Implementing [ADR-0008](0008-world-grid-and-height-layers.md) and the history
pillar of [ADR-0013](0013-history-input-persistence-and-export.md) required
settling concrete module boundaries, deterministic float serialization, spatial
indexing, print/in-world scale math, and reversible undo semantics before UI
views could bind to map state. Legacy `src/editor/coord.{h,c}` and
`src/utils/qtree.{h,c}` were tied to Legion's 32-bit integer coordinates and
fixed quadtree extents.

## Decision

1. **Rename `src/editor/` to headless `src/map/`**:
   - `src/map.{h,c}` depends strictly on `common`, `utils`, and `geom` — zero
     OpenGL, `ui`, or `assets` coupling — enabling fast headless tests, fuzzing,
     and standalone domain logic.
   - Asset links use a lightweight `struct map_asset_ref` (`strbuf uri`,
     `uint64_t hash` matching `assets_uri_id()`, cached `(w, h)`) so `map` stays
     decoupled from `assets.h`.
   - Entities use 64-bit tagged `map_id` handles (8-bit `enum map_kind` + 56-bit
     monotonic sequence; `map_id_nil = 0`) indexed in `struct map.id_index`.
2. **Pure-C Ryū `d2s` deterministic float I/O (`src/utils/str_f64.c`)**:
   - Format `double` values with Ulf Adams's Ryū `d2s` shortest exact
     round-trip algorithm and parse strictly in C locale (`utils/config` wired
     directly to it), guaranteeing bit-identical `.locus` / `.cfg` round-trips
     independent of OS `libc` formatting quirks.
3. **Dynamic 2D AABB BVH (`src/geom/bvh.{h,c}`) replacing `utils/qtree`**:
   - Pool-backed 80-byte `struct bvh_node_data` nodes with configurable fat-AABB
     padding (`bvh_default_fat_pad = 0.25`), SAH surface-area insertion,
     AVL-like height rotations (`|left.h - right.h| <= 1`), zero-allocation
     stack queries (`pt`, `bbox`, `radius`, `nearest`), and atomic in-place
     `bvh_shift()` for non-destructive map resize.
   - Handles unbounded positive/negative overhanging coordinates without fixed
     world extents or tree rebuilds during drags.
4. **Print-scale & in-world grid math (`src/map/grid.{h,c}`)**:
   - Square (`1`, `1/2`, `1/4` snap) and Pointy/Flat Hex (`1.0` flat-to-flat
     width, `R = 1/sqrt(3)`, `odd-r`/`odd-q` offset `map_cell` and cube-rounded
     axial `map_axial`, Voronoi-exact 13-point `hex_snap`).
   - Print presets default to **`300` PPI** (upgraded from ADR-0008's initial
     `70` PPI note for crisp physical printing; VTT presets remain `70`/`100`/
     `140` PPI).
   - Separate physical print cell size (`cell_in`, default `1.0"`, e.g. `0.5"`
     half-scale) from in-world cell scale (`cell_scale` + `enum map_unit`:
     `ft`/`m`/`mi`/`km`/`cells`), checking pixel dimensions
     `round(dim * cell_in * ppi)` against `image_dim_max` (`32768`).
5. **Pool-backed branching `hist_tree` & bit-exact resize (`src/map/history.{h,c}`,
   `src/map/map_resize.c`)**:
   - Generic vtable commands (`apply`, `revert`, `coalesce`, `free`,
     `size_bytes`) with O(1) `htable` node lookup, nestable transactions
     (`hist_tx_begin`/`end`/`abort`), LCA `hist_jump()` remembering
     `active_child` per fork, named bookmarks, dirty tracking, and
     `struct bits` spine-protected soft byte pruning (`256 MiB` default).
   - Coalescing is automatically blocked on `root`, branched nodes, bookmarked
     nodes, `saved`, open transactions, or after `hist_coalesce_break()`.
   - `map_hist_resize()` snapshots every level's BVH tight leaf boxes prior to
     shifting so `hist_undo()` restores bit-identical `double` coordinates
     without `(x + d) - d` ULP drift.
6. **10-slot TTRPG default layer stack (`src/map/map_cfg.c`)**:
   - Ships 10 height-class defaults (`Underfloor` `0.0` `[1]` through `Walls`
     `∞` `[7]`, `Canopy` `3.5` `[8]`, `Labels` `0.0` `[9]`, non-print `GM Notes`
     `0.0` `[0]`), persisted in `~/.locus/locus.cfg` under `(default-layers ...)`
     via `config_splice_form()`.

## Options Considered

- **Keeping `utils/qtree` with dynamic root expansion**: Rejected; quadtrees
  split poorly on clustered/overhanging entities and require structural rebuilds
  on Left/Top map resize shifts, whereas a dynamic BVH handles arbitrary
  coordinates and O(n) in-place shifts cleanly.
- **Using `snprintf("%.17g")` for `.locus` floats**: Rejected; produces noisy
  17-digit representations (`0.10000000000000001`), varies slightly across
  `libc` implementations, and is locale-sensitive.
- **Reverting resize via inverse shift `(-d_left, -d_top)` alone**: Rejected;
  floating-point `(x + d) - d` loses low mantissa bits on large shifts,
  breaking exact undo/redo invariants.
- **Keeping `src/editor/` depending on `assets` / `engine`**: Rejected; coupling
  document state to GPU/UI modules slows tests and blocks headless/CLI tools.

## Consequences

- `src/map` compiles, unit-tests, fuzzes, and passes Valgrind completely
  headless in milliseconds.
- `utils/qtree.{h,c}` and `editor/coord.{h,c}` are retired.
- Every future editor entity type (`curve`, `wall`, `portal`, `area`, `brush`,
  `object`, `text`, `light`) plugs uniformly into `map_id`, per-level `bvh`,
  `map_shift_hook`, and `hist_ops`.
