# Module: `map`

`src/map.{h,c}` provides the headless TTRPG map domain model depending only on
`common`, `utils`, and `geom` (zero OpenGL, `ui`, or `assets` coupling). It
implements tagged entity IDs, square and hexagonal grid math/presets, editable
parametric curves with symmetric corner filleting, Paths/Walls/Portals with
portal-split ribbon extrusion and light occluders, branching undo/redo history,
the multi-level map document with per-level `struct bvh` spatial indices and
non-destructive 4-edge resize, and `~/.locus/locus.cfg` default-layer, user
map-preset, and general preferences persistence.

## File & API Summary

| Header / Source | Core Types & Functions | Description |
| :--- | :--- | :--- |
| [`src/map/types.h`](map/types.h) | `map_id`, `enum map_kind`, `make_map_id()`, `struct map_asset_ref`, `map_asset_ppc`, `map_asset_natural_dim()` | 64-bit tagged IDs (8-bit `map_kind` + 56-bit monotonic sequence; `map_id_nil = 0`), `assets.h`-decoupled `map_asset_ref` (`str_hash_key(uri)` parity with `assets_uri_id()`), and canonical `256 px/cell` natural asset sizing helpers. |
| [`src/map/util.h`](map/util.h) / [`.c`](map/util.c) | `map_kind_{str,parse}()`, `map_asset_ref_{set,copy,clear,free,eq}()`, `map_obb_{bounds,contains}()` | Shared `map_kind` string parsers, `map_asset_ref` lifecycle/equality helpers, and rotated-OBB helpers. |
| [`src/map/grid.h`](map/grid.h) / [`.c`](map/grid.c) | `struct map_grid`, `enum map_unit`, `map_unit_convert()`, `struct map_cell`, `struct map_axial`, `map_grid_default()`, `map_grid_eq()`, `map_grid_snap()`, `map_grid_pixel_dim()` | Square (`map_snap_full`/`half`/`quarter` in `snap.div`) and Pointy/Flat Hex (`1.0` flat-to-flat width, `R = 1/sqrt(3)`, `odd-r`/`odd-q` `map_cell` and cube-rounded `map_axial`, Voronoi-exact 13-point `snap.hex`; see [`../algos/hex.html`](../algos/hex.html)), physical cell print size (`cell.in`, default `1.0"`, e.g. `0.5"` half-scale), per-map in-world scale & unit (`cell.scale` + `map_unit`: `ft`/`m`/`mi`/`km`/`cells`), `map_grid_max_dim` (`4096`), `16..1200` PPI bounds checked against `image_dim_max` (`32768`) via `round(dim * ppi * cell.in)`, and coordinate formatting (`map_grid_fmt_*`). |
| [`src/map/curve.h`](map/curve.h) / [`.c`](map/curve.c), [`curve_query.c`](map/curve_query.c), [`curve_edit.c`](map/curve_edit.c) | `struct map_curve`, `struct map_curve_flat`, `struct map_curve_sample`, `map_curve_eq()`, `map_curve_flatten()`, `map_curve_fillet_max()`, `map_curve_seg_to_arc()`, `map_curve_eval_arc()`, `map_curve_closest()`, `map_curve_{transform,flip,reverse}()` | Editable open/closed multi-segment curves (`line`, `bulge`, `quad`, `cubic`, and centripetal `catmull_rom`), structural equality (`map_curve_eq()`), symmetric corner-fillet edge-budget clamping, sweep-line self-intersection detection (`self_hits`) and merged per-edge ribbon limit diagnostics (`limit.{level,flags}` / `edge.limit`), exact `(seg_ix, seg_t) <-> arc_s` bijection and closest-point queries (`curve_query.c`), and exact geometry-preserving vertex/handle/bulge/smooth/transform/flip/reverse editing (`curve_edit.c`). |
| [`src/map/path.h`](map/path.h) / [`.c`](map/path.c) | `struct map_path`, `struct map_path_style`, `map_path_style_*()`, `map_path_width()`, `map_path_default()`, `map_path_eq()`, `map_path_build_mesh()`, `map_path_bounds()` | Parametric curved Paths with extracted `map_path_style` (`asset`, `scale` over natural `h/256` width and `w/256` tile length, `flip`, `join`, `tint`, `ends.{start,end}`) resolving `path_taper_last_seg` to full first/last logical segment arc length before calling `path_extrude()`. |
| [`src/map/wall.h`](map/wall.h) / [`.c`](map/wall.c) | `struct map_wall`, `struct map_wall_style`, `map_wall_style_*()`, `struct map_wall_cap`, `struct map_light_wall`, `map_wall_thickness()`, `map_wall_eq()`, `map_wall_build_split()`, `map_wall_extract_lights()` | Curved Walls with extracted `map_wall_style` (`asset`, `scale` over natural `h/256` thickness, `flip`, `join`, `tint`, `end_cap.{asset,enabled}`, `light.{height,mode,tint,opacity}`), portal-cutout interval sorting/merging, closed-loop vertex-`0` seam stitching, spine-anchored caps, and light-occluder extraction. |
| [`src/map/portal.h`](map/portal.h) / [`.c`](map/portal.c) | `struct map_portal`, `struct map_portal_pose`, `map_portal_width()`, `map_portal_depth()`, `map_portal_eq()`, `map_portal_pose_eval()`, `map_portal_bounds()`, `map_portal_remap_{insert,delete}()`, `map_portal_extract_freestanding_light()` | Wall-hosted (`host.id != map_id_nil`, `host.{ring,seg,offset}`, `cut.{enabled,scale}`) and freestanding Portals (uniform `scale` preserving natural `(w, h) / 256` aspect ratio, `light.{state,tint,opacity}`, `group_id`), chord-based pose & alignment-offset center evaluation, OBB bounds, curve vertex insert/delete remapping, and freestanding light occluders. |
| [`src/map/object.h`](map/object.h) / [`.c`](map/object.c) | `struct map_object`, `map_object_fallback_dim`, `map_object_{width,height}()`, `map_object_{default,free,clone,eq,valid,bounds,contains,transform}()` | Standalone placed Object props with uniform `scale`, `angle`, `flip.{x,y}`, multiplicative `tint`, Dungeondraft red-channel `custom_color`, rotated OBB bounds/hit-testing, and pivot transform. |
| [`src/map/text.h`](map/text.h) / [`.c`](map/text.c) | `struct map_text`, `enum map_text_align`, `map_text_max_bytes`, `map_text_{min,max,default}_size`, `map_text_box_size()`, `map_text_{default,free,clone,eq,valid,bounds,contains,transform}()` | Multiline UTF-8 Text labels with portable `(family, style)` font metadata, alignment, SDF `halo`, optional `box` frame/padding, FreeType `cached_dim` (ignored by `map_text_eq()`) with UTF-8 fallback dim heuristic, rotated OBB bounds/hit-testing, and clamped proportional transform. |
| [`src/map/group.h`](map/group.h) / [`.c`](map/group.c) | `struct map_group`, `map_group_max_depth`, `map_kind_groupable()`, `map_group_{default,free,clone,eq,valid}()` | Cross-layer nested group records (`<= 16` levels) holding `group_id` parent pointers and direct `members[]` across `object`, `path`, `wall`, `portal`, `text`, `light`, and child `group` entities. |
| [`src/map/light.h`](map/light.h) / [`.c`](map/light.c), [`map_lights.c`](map/map_lights.c), [`light_preset.c`](map/light_preset.c) | `struct map_light`, `struct map_light_env`, `enum map_light_kind`, `enum map_light_falloff`, `enum map_light_band_scope`, `map_light_{falloff,band_scope}_*()`, `map_light_{default,free,clone,eq,valid,bounds,contains,transform}()`, `map_light_env_{read,write_fields}()`, `map_light_preset_*()`, `map_light_preset_cfg_*()` | Level-scoped Point/Cone lights (tight marker bounds, uniform scale preserving `z`, `smooth`/`tabletop`/`sharp` `falloff`, per-light `style_bands`, optional `cookie` asset ref), per-level `map_light_env` (outdoor/indoor ambient, Sun/Moon, shadows with `soft_obj_shadows` default `true`, contact AO, and `grade` mood/stylization controls including `bands`, `scope`, and `band_soft`), 5 built-in presets (`Dawn`/`Day`/`Dusk`/`Night`/`Dungeon`), and up to 64 user presets persisted as `(light-presets ...)` via `config_splice_form()`. |
| [`src/map/palette.h`](map/palette.h) / [`.c`](map/palette.c) | `enum map_palette_preset_id`, `struct map_palette_preset`, `struct map_palette`, `struct map_palette_cfg`, `map_palette_*()`, `map_palette_preset_*()`, `map_palette_cfg_*()`, `map_collect_used_colors()` | 6 built-in curated 16-swatch TTRPG color palettes (`Tabletop Classics`, `Parchment & Ink`, `Dungeon Stone`, `Forest & Earth`, `Arcane & Fey`, `Desert & Sandstone`), up to 64 user presets (1..32 swatches each) persisted under `(color-palettes ...)` in `~/.locus/locus.cfg` via `config_splice_form()`, per-map `map.palette`, and `map_collect_used_colors()` entity color extractor. |
| [`src/map/area.h`](map/area.h) / [`.c`](map/area.c), [`area_shapes.c`](map/area_shapes.c), [`area_bool_emit.c`](map/area_bool_emit.c), [`area_bool.c`](map/area_bool.c), [`area_extrude.c`](map/area_extrude.c), [`area_scatter.c`](map/area_scatter.c) | `struct map_area`, `struct map_area_op`, `struct map_area_geom`, `map_area_op_wall_view()`, `map_area_shape_{rect,ellipse,freehand,brush}()`, `map_area_eval_geom()`, `map_area_apply_bool{,_curves}()`, `map_area_build_{floor,wall,path,scatter}()`, `map_area_bake_{wall,path,scatter}()` | Layer-independent multi-ring curved Areas with monotonic `ring_id`s, `origin`-anchored Floor UVs & Scatter (`custom_color` support), linked Floor borders (`border.{asset,enabled,flip,scale}`), 3-pass per-ring boolean preservation & lineage (`area_bool_emit.c` + `area_bool.c`: Pass 1 verbatim untouched rings keeping exact `ring_id` and parametric curve, Pass 2 modified/new rings with shared-boundary lineage, Pass 3 containment fallback; keeping `Pick` targets and hosted portals consistent across single- and multi-ring operands), Freehand & Circle Brush curve wrappers delegating RDP / disk sweep / fBm roughening to `geom` with pinch-ring sanitization, 4-cubic-arc ellipse shapes, `poly_clean()` triangulation fallback, and standalone Wall/Path/Scatter baking. |
| [`src/map/brush.h`](map/brush.h) / [`.c`](map/brush.c), [`brush_paint.c`](map/brush_paint.c), [`map_brushes.c`](map/map_brushes.c) | `struct map_brush`, `struct map_brush_chunk`, `struct map_brush_dab`, `struct map_brush_stroke`, `struct map_brush_delta`, `map_brush_{default,free,clone,eq,valid,bounds,chunk_bounds}()`, `map_brush_chunk_{get,ensure,recount}()`, `map_brush_{prune_empty,sample_border}()`, `map_brush_{dab_apply,stroke_seg,stroke_finish,stroke_rollback}()`, `map_brush_delta_{apply,bytes,empty}()`, `map_{brush_get,add_brush,restore_brush}()` | Sparse per-layer `R8` terrain masks (`64×64` chunks @ `32 px/cell`, integer cell `origin` shifted in O(1) by `map_resize()`), 1-px neighbor border gathering (`66×66`) for seamless GPU `GL_LINEAR` filtering, circle-AABB chunk culling, squared-distance band gating, Paint/Erase/separable-Gaussian-Smooth (with uniform-tile skip) + 2-octave world-space noise edge, self-inverse XOR+RLE stroke deltas, and `lvl->brushes` / `layer->items` Z-order integration (excluded from BVH, groups, and bundles). |
| [`src/map/preset.h`](map/preset.h) / [`.c`](map/preset.c), [`preset_cfg.c`](map/preset_cfg.c) | `enum map_unit_system`, `struct map_paper`, `struct map_preset`, `struct map_preset_def`, `struct map_preset_cfg`, `struct map_prefs_cfg`, `struct map_cfg_codec`, `map_paper_fit_cells()`, `map_preset_*()`, `map_preset_cfg_*()`, `map_prefs_cfg_*()`, `map_prefs_clamp_gpu_mb()`, `map_cfg_{read_name,validate_names,load,load_mem,load_reader,save}()` | Global Imperial/Metric preference (`map_unit_system`, persisted as `(units imperial|metric)`), ISO/US/ANSI single-sheet paper catalog (`A4`–`A1`, `Letter`, `Tabloid`, `ANSI C`–`E`) with `map_paper_fit_cells()`, 13 built-in read-only Print/VTT `map_preset_id` presets (`map_size_grid` / `map_size_print`), user preset definitions (`map_preset_def_*()`, optional `(export-preset "...")` default export link, `map_grid_from_preset_def()`), shared config codec & name/validation helpers, and `~/.locus/locus.cfg` `(map-presets ...)` & `(prefs (highlight-tint ...) (gpu-cache-mb auto|<u64>) (autosave-sec ...) (light-quality auto|high|medium|low) (draft-mode auto|on|off) ...)` persistence (`map_prefs_gpu_cache_auto_mb = 0` default, case-insensitive `auto` + legacy numeric load) with legacy `(light-scale ...)` migration via `config_splice_form()` (`preset_cfg.c`). |
| [`src/map/history.h`](map/history.h) / [`.c`](map/history.c) | `struct hist_tree`, `struct hist_ops`, `hist_id`, `hist_ckey()`, `hist_push()`, `hist_tx_*()`, `hist_jump()`, `hist_bookmark_*()` | Pool-backed branching undo/redo tree with `htable` O(1) ID lookup, namespaced coalescing keys (`hist_ckey(ns, id)`), vtable commands (`apply`, `revert`, `coalesce`, `free`, `size_bytes`), coalescing guards (blocked on `root`, branched, bookmarked, `saved`, `hist_coalesce_break()`, or open tx), nestable transactions (`hist_tx_begin`/`end`/`abort`), LCA `hist_jump()` with `active_child` memory, dirty tracking (`hist_mark_saved`/`is_dirty`), named bookmarks, inspection, `struct bits` spine-protected soft byte pruning (`256 MiB` default, `SIZE_MAX` unlimited), and `hist_validate()`. |
| [`src/map/map.h`](map/map.h) / [`.c`](map/map.c), [`map_entities.c`](map/map_entities.c), [`map_entities_ops.c`](map/map_entities_ops.c), [`map_objects.c`](map/map_objects.c), [`map_groups.c`](map/map_groups.c), [`map_areas.c`](map/map_areas.c), [`map_brushes.c`](map/map_brushes.c), [`map_validate.c`](map/map_validate.c), [`map_cfg.c`](map/map_cfg.c), [`map_resize.c`](map/map_resize.c) | `struct map`, `struct map_level`, `struct map_layer`, `enum map_zorder_op`, `map_add_{path,wall,portal,object,text,group,light,area,area_op,brush}()`, `map_restore_{path,wall,portal,object,text,group,light,area,area_op,brush}()`, `map_del_{entity,area_op}()`, `map_ungroup()`, `map_layer_{reorder_items,set_items_order}()`, `map_entity_{group_id,top_group,in_group,bounds,transform}()`, `map_group_{ancestor_depth,collect_leaves,bounds}()`, `map_area_op_move()`, `map_resolve_portal_host()`, `map_entity_{level_id,curve,curve_c,curve_bounds_ok,asset_c,sync_spatial,set_layer}()`, `map_level_set_lighting()`, `map_level_extract_lights()`, `map_index_rebuild_level()`, `map_{add,del}_{shift,free}_hook()`, `map_resize()`, `map_hist_resize()`, `map_validate()`, `map_cfg_read_shadow_h()`, `map_layer_cfg_*()` | Multi-level map model (`map_max_levels = 32`, `map_max_layers = 64`), per-level `struct bvh spatial`, typed entity arrays (`paths`, `walls`, `portals`, `objects`, `texts`, `groups`, `lights`, `areas`, `brushes`), per-layer Z-order (`layer->items` + `map_layer_reorder_items()` / `set_items_order()`), O(1) `htable id_index` (including 12/32/20-bit packed `map_kind_area_op` IDs), cross-layer nested groups with hosted-portal & depth validation (`map_objects.c`, `map_groups.c`), `wall_op` portal hosting & layer cascades (`map_entities.c`, `map_entities_ops.c`, `map_areas.c`), structural & spatial validation (`map_validate.c`), height-class layers (`shadow_h >= 0.0` or `+INFINITY`, unique `1..10` slots), undo-friendly `map_detach_level()`/`map_restore_{level,layer}()`, built-in 10-slot defaults (`map_cfg.c`), lifecycle `map_free_hook` callbacks, and bit-exact 4-edge `map_resize()` / `map_hist_resize()` snapshotting BVH tight boxes, curve points, area origins/ring curves, objects, texts, and freestanding portals (`map_resize.c`). |
| [`src/map/bundle.h`](map/bundle.h) / [`.c`](map/bundle.c), [`bundle_stamp.c`](map/bundle_stamp.c) | `struct map_bundle`, `struct map_bundle_item`, `struct map_bundle_stamp_opts`, `map_bundle_{free,clone,eq,valid,shift,capture,stamp}()` | ID-remapped multi-entity clipboard & prefab bundle supporting `object`, `path`, `wall`, `portal` (hosted or demoted freestanding), `text`, nested `group`, and `area` (with op layer names & area-hosted portals), topological capture, cross-level layer name/alias fallback, transform/flip stamp, and `wrap_as_group`. |

## World Space & Default Layer Invariants

1. **Grid-cell world space**: `1.0` world unit equals 1 square side or 1 hex
   flat-to-flat width (`Y`-down). `[0..W] × [0..H]` defines the print/grid frame,
   while overhanging coordinates remain valid during editing and resize.
2. **Height-class layers**: Shadow heights live on `struct map_layer`
   (`>= 0.0` or `+INFINITY`, never `NaN`/negative), with `slot` in `0` (none) or
   `1..10` (`Alt+1..9`, `Alt+0`) unique among sibling layers on the same level.
3. **Bit-exact resize undo**: `map_hist_resize()` snapshots every level's BVH
   leaf tight boxes, curve control/vertex points, and freestanding portal
   positions before calling `map_resize()` so `hist_undo()` restores
   bit-identical `double` coordinates and invokes shift hooks with `(-d_left, -d_top)`.

## Testing & Fuzzing

Tested via [`../test/map_test.c`](../test/map_test.c) (`make test-map`,
`make san-map`, `make valgrind-map`):

- [`../test/map/area_test.c`](../test/map/area_test.c): Area & op lifecycle/bounds,
  Rect/Ellipse/Freehand/Circle Brush shapes (including multi-ring pillar holes &
  rocky roughness), even-odd ring nesting & self/cross hit detection, per-island
  single- and multi-ring booleans (`Pick` inheritance & portal
  preserve/re-anchor/detach), Floor + linked border, Wall/Path extrude & bake,
  origin-anchored Scatter, `wall_op` document integration, `map_hist_resize()`, and
  stateful `map_area_fuzz` / `map_area_brush_fuzz`.
- [`../test/map/brush_test.c`](../test/map/brush_test.c): `map_brush` lifecycle/eq/valid,
  sparse `64×64` chunk ops & 8-neighbor `66×66` border sampling, Paint/Erase/Smooth
  across chunk borders, spacing-invariant strokes & origin-relative noise,
  self-inverse XOR+RLE deltas & rollback, document CRUD/Z-order/O(1) `map_hist_resize()`,
  `map_validate()` failure cases, and stateful `map_brush_fuzz`.
- [`../test/map/curve_test.c`](../test/map/curve_test.c): Lifecycle/validation,
  `line`/`bulge`/`quad`/`cubic`/`catmull_rom` flattening, 90° & budget-clamped
  fillets, `(seg_ix, seg_t) <-> arc_s <-> closest` round-trips, sweep-line
  `self_hits`, edit operations, and stateful `map_curve_fuzz`.
- [`../test/map/entities_test.c`](../test/map/entities_test.c): `map_path`
  extrusion & curved `path_taper_last_seg`, `map_wall` portal splitting,
  closed-loop seam stitching & `wall_end` caps across alignments/`flip`,
  wall/portal light extraction, `map_portal` pose & vertex insert/delete
  remapping, entity CRUD/BVH/layer cascades, bit-exact `map_hist_resize()`,
  `(prefs ...)` config splice round-trips, and `map_wall_split_fuzz`.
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
- [`../test/map/light_test.c`](../test/map/light_test.c): `map_light` &
  `map_light_env` validation, built-in presets, `(light-presets ...)`
  `config_splice_form()` round-trips, `map_{add,restore,del}_light()`, BVH
  spatial sync, `map_hist_resize()` light shifts, and group/level cleanup.
- [`../test/map/objects_test.c`](../test/map/objects_test.c): `map_object` and
  `map_text` lifecycle/OBB/transform/resize undo, cross-layer nested `map_group`
  rules (`<= 16` depth, hosted-portal & delete/ungroup/restore semantics),
  `map_layer_reorder_items()` / `set_items_order()`, `map_area_bake_scatter()`
  with `custom_color`, and stateful `map_objects_fuzz`.
- [`../test/map/prefab_test.c`](../test/map/prefab_test.c): `map_bundle_capture()`
  & `stamp()` across all entity kinds (Areas + hosted portals, freestanding
  portal demotion, flip/rotate/scale, layer name/alias matching, `wrap_as_group`).
