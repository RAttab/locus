# Module: `map`

`src/map.{h,c}` provides the headless TTRPG map domain model depending only on
`common`, `utils`, and `geom` (zero OpenGL, `ui`, or `assets` coupling). It
implements tagged entity IDs, square and hexagonal grid math/presets, editable
parametric curves with symmetric corner filleting, branching undo/redo history,
the multi-level map document with per-level `struct bvh` spatial indices and
non-destructive 4-edge resize, and `~/.locus/locus.cfg` default-layer and user
map-preset persistence.

## File & API Summary

| Header / Source | Core Types & Functions | Description |
| :--- | :--- | :--- |
| [`src/map/types.h`](map/types.h) / [`.c`](map/types.c) | `map_id`, `enum map_kind`, `make_map_id()`, `struct map_asset_ref` | 64-bit tagged IDs (8-bit `map_kind` + 56-bit monotonic sequence; `map_id_nil = 0`), `map_kind_str()`/`parse()`, and `assets.h`-decoupled `map_asset_ref` (`str_hash_key(uri)` parity with `assets_uri_id()`). |
| [`src/map/grid.h`](map/grid.h) / [`.c`](map/grid.c) | `struct map_grid`, `enum map_unit`, `struct map_cell`, `struct map_axial`, `map_grid_default()`, `map_grid_snap()`, `map_grid_pixel_dim()` | Square (`map_snap_full`/`half`/`quarter`) and Pointy/Flat Hex (`1.0` flat-to-flat width, `R = 1/sqrt(3)`, `odd-r`/`odd-q` `map_cell` and cube-rounded `map_axial`, Voronoi-exact 13-point `hex_snap`; see [`../algos/hex.html`](../algos/hex.html)), physical cell print size (`cell_in`, default `1.0"`, e.g. `0.5"` half-scale), per-map in-world scale & unit (`cell_scale` + `map_unit`: `ft`/`m`/`mi`/`km`/`cells`), `map_grid_max_dim` (`4096`), `16..1200` PPI bounds checked against `image_dim_max` (`32768`) via `round(dim * ppi * cell_in)`, and coordinate formatting (`map_grid_fmt_*`). |
| [`src/map/curve.h`](map/curve.h) / [`.c`](map/curve.c), [`curve_query.c`](map/curve_query.c), [`curve_edit.c`](map/curve_edit.c) | `struct map_curve`, `struct map_curve_flat`, `struct map_curve_sample`, `map_curve_flatten()`, `map_curve_fillet_max()`, `map_curve_seg_to_arc()`, `map_curve_eval_arc()`, `map_curve_closest()` | Editable open/closed multi-segment curves (`line`, `bulge`, `quad`, `cubic`, and centripetal `catmull_rom`), symmetric corner-fillet edge-budget clamping, sweep-line self-intersection detection (`self_hits`), exact `(seg_ix, seg_t) <-> arc_s` bijection and closest-point queries (`curve_query.c`), and exact geometry-preserving vertex/handle/bulge/smooth editing (`curve_edit.c`). |
| [`src/map/preset.h`](map/preset.h) / [`.c`](map/preset.c), [`preset_cfg.c`](map/preset_cfg.c) | `enum map_unit_system`, `struct map_paper`, `struct map_preset`, `struct map_preset_def`, `struct map_preset_cfg`, `map_paper_fit_cells()`, `map_preset_*()`, `map_preset_cfg_*()` | Global Imperial/Metric preference (`map_unit_system`, persisted as `(units imperial|metric)`), ISO/US/ANSI single-sheet paper catalog (`A4`–`A1`, `Letter`, `Tabloid`, `ANSI C`–`E`) with `map_paper_fit_cells()`, 13 built-in read-only Print/VTT `map_preset_id` presets (`map_size_grid` / `map_size_print`), user preset definitions (`map_preset_def_*()`, `map_grid_from_preset_def()`), and `~/.locus/locus.cfg` `(map-presets ...)` persistence via `config_splice_form()` (`preset_cfg.c`). |
| [`src/map/history.h`](map/history.h) / [`.c`](map/history.c) | `struct hist_tree`, `struct hist_ops`, `hist_id`, `hist_push()`, `hist_tx_*()`, `hist_jump()`, `hist_bookmark_*()` | Pool-backed branching undo/redo tree with `htable` O(1) ID lookup, vtable commands (`apply`, `revert`, `coalesce`, `free`, `size_bytes`), coalescing guards (blocked on `root`, branched, bookmarked, `saved`, `hist_coalesce_break()`, or open tx), nestable transactions (`hist_tx_begin`/`end`/`abort`), LCA `hist_jump()` with `active_child` memory, dirty tracking (`hist_mark_saved`/`is_dirty`), named bookmarks, inspection, `struct bits` spine-protected soft byte pruning (`256 MiB` default, `SIZE_MAX` unlimited), and `hist_validate()`. |
| [`src/map/map.h`](map/map.h) / [`.c`](map/map.c), [`map_cfg.c`](map/map_cfg.c), [`map_resize.c`](map/map_resize.c) | `struct map`, `struct map_level`, `struct map_layer`, `map_resize()`, `map_hist_resize()`, `map_validate()`, `map_layer_cfg_*()` | Multi-level map model (`map_max_levels = 32`, `map_max_layers = 64`), per-level `struct bvh spatial`, level backgrounds, `map_level_set_name()`, height-class layers (`shadow_h >= 0.0` or `+INFINITY`, unique `1..10` shortcut slots per level, `map_layer_set_{visible,locked,printable}()`), undo-friendly `map_detach_level()`, `map_restore_{level,layer}()`, `map_layer_clone()`, `map_{level,layer}_free()`, `htable id_index`, and `map_validate()` (`map.c`); built-in 10-slot TTRPG default layer stack & `~/.locus/locus.cfg` `(default-layers ...)` persistence (`map_cfg.c`); non-destructive 4-edge `map_resize()` with `map_shift_hook` callbacks and `map_hist_resize()` snapshotting per-level BVH tight boxes (`map_resize.c`). |

## World Space & Default Layer Invariants

1. **Grid-cell world space**: `1.0` world unit equals 1 square side or 1 hex
   flat-to-flat width (`Y`-down). `[0..W] × [0..H]` defines the print/grid frame,
   while overhanging coordinates remain valid during editing and resize.
2. **Height-class layers**: Shadow heights live on `struct map_layer`
   (`>= 0.0` or `+INFINITY`, never `NaN`/negative), with `slot` in `0` (none) or
   `1..10` (`Alt+1..9`, `Alt+0`) unique among sibling layers on the same level.
3. **Bit-exact resize undo**: `map_hist_resize()` snapshots every level's BVH
   leaf tight boxes before calling `map_resize()` so `hist_undo()` restores
   bit-identical `double` coordinates and invokes shift hooks with `(-d_left, -d_top)`.

## Testing & Fuzzing

Tested via [`../test/map_test.c`](../test/map_test.c) (`make test-map`,
`make san-map`, `make valgrind-map`):

- [`../test/map/curve_test.c`](../test/map/curve_test.c): Lifecycle/validation,
  `line`/`bulge`/`quad`/`cubic`/`catmull_rom` flattening, 90° & budget-clamped
  fillets, `(seg_ix, seg_t) <-> arc_s <-> closest` round-trips, sweep-line
  `self_hits`, edit operations, and stateful `map_curve_fuzz`.
- [`../test/map/grid_test.c`](../test/map/grid_test.c): Presets, coordinate
  conversions, hex vertex/edge geometry, extreme coordinates, and `grid_fuzz`
  (7-cell 1-ring snap oracle).
- [`../test/map/map_test.c`](../test/map/map_test.c): Tagged IDs, decoupled
  `map_asset_ref`, 10-slot defaults, `(default-layers ...)` and `(map-presets ...)`
  `config_splice_form()` round-trips, level/layer CRUD (detach/restore & flags),
  4-edge `map_resize()`, bit-exact `map_hist_resize()`, `map_cfg_fuzz`, and
  stateful `map_fuzz`.
- [`../test/map/history_test.c`](../test/map/history_test.c): Lifecycle,
  coalescing guards, nested transactions/abort, LCA branching & mid-jump failure
  recovery, dirty tracking, bookmarks, spine-protected pruning, and stateful
  shadow-model `history_fuzz`.
