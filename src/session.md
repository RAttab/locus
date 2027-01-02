# Module: `session`

Headless workspace state hub owning the active [`map`](map.md) document,
`hist_tree` undo/redo tree, presets/default layers persistence, `assets_db`
catalog/selection/live-audition pick draft, active tool metadata, viewport
toggles, numeric camera/cursor state, and fine-grained `session_topic_*`
change notification. Compiles and links with zero `ui`, `chrome`, or `engine`
dependencies (`test/session` links against `OBJECTS_NO_UI`).

> [`session.h`](session.h) is the umbrella header (`common.h`, `map.h`, `io.h`,
> `engine/types.h`, `assets/types.h`, `session/types.h`, `session/session.h`).
> [`session.c`](session.c) compiles `session/*.c` as one unity translation unit.

## Files

| File | Role |
| :--- | :--- |
| [`session.h`](session.h), [`session.c`](session.c) | Umbrella header and unity TU `#include`-ing `session/session.c`, `session/select.c`, `session/assets.c`, `session/hist.c`, `session/map.c`, `session/layers.c`, `session/entities.c`, `session/entities_del.c`, `session/entity_props.c`, `session/text.c`, `session/objects.c`, `session/groups.c`, `session/lights.c`, `session/brushes.c`, `session/clipboard.c`, `session/curves.c`, `session/areas.c`, `session/area_ops.c`, `session/assets_pick.c`, and `session/io.c` (plus `assets/{cfg,index,assets}.h` privately in `session.c`). |
| [`session/types.h`](session/types.h) | `enum session_tool` (`select..light`), `enum session_topic` bitmask (`map_meta`, `levels`, `layers`, `entities`, `history`, `tool`, `selection`, `assets`, `catalog`, `pick`, `viewport`, `cursor`, `presets`, `lights`), `enum session_assets_ctx`, `enum session_ckey_ns : uint32_t` (`map..brush` undo coalescing key namespaces paired with `hist_ckey()`), `enum session_pick_kind` (`level_bg`, `entity`, `area_op`, `scatter_palette`, `stamp_set`), `struct session_tool_info` (`auto_open_assets`), `struct session_opts`, and `struct session_pick_preview` (including `initial_asset`). |
| [`session/session.h`](session/session.h) | Public `session_*` API and camera zoom constants (`session_base_px_per_cell = 64.0`, `default = 48.0`, `min = 4.0`, `max = 512.0`). |
| [`session/session.c`](session/session.c) | Singleton lifecycle (`session_init()`/`close()`/`initialized()`), `session_emit()` topic fanout, unified `session_tool_info()` table (`auto_open_assets` opt-out for `Light`), active-level entity checks (`session_entity_on_active_level()`), document reset & per-map export preferences (`session_map_export_preset()` / `session_set_map_export_preset()` / `session_map_export_opts()` / `session_set_map_export_opts()`, dirty-tracked and persisted in `.locus` `(export ...)`), `~/.locus/locus.cfg` presets/default-layers/`(light-presets ...)`/`(export-presets ...)`/`(color-palettes ...)`/`(prefs ...)` load & save (`session_set_cfg_path()`, `session_upsert_preset()`, `session_upsert_light_preset()`, `session_upsert_export_preset()`, `session_upsert_palette()`, `session_light_presets()`, `session_export_presets()`, `session_palettes()`, `session_apply_prefs()` via `struct session_prefs_update`, `session_prefs()`, `session_highlight_tint()`, `session_gpu_cache_mb()` + `session_light_quality()` synced to `assets_db_set_gpu_policy()`, `session_autosave_sec()`, `session_light_quality()`, `session_draft_mode()`, `session_backup_on_save()`, `session_nonprint_outline()`), undoable `session_set_map_palette()`, viewport toggles, numeric camera (`zoom_step()`, `zoom_fit()`, `screen_to_world()`, `world_to_screen()`), and cursor tracking. |
| [`session/select.c`](session/select.c) | Pure headless active-level entity selection (`session_select_{count,ids,is_selected,common_kind,clear,set,add,toggle}()`) including layer-independent Areas, deduplicating and auto-pruning across deletions/undo/level switches. |
| [`session/assets.c`](session/assets.c) | Owns `struct assets_db *`, `session_tick()` (`assets_db_poll()` + `assets_db_gen()` change detection), `session_set_assets_db()`, `assets_ctx` / `default_kind` / `selected_asset`, allowed-kind bitmask helpers (`session_asset_kind_mask()` allowing `object` alongside `portal`, `session_assets_allowed_kinds()`), `session_stamp_set_{toggle,clear,has,ids,set}()`, `session_resolve_wall_end()`, and `session_resolve_floor_border()`. |
| [`session/assets_pick.c`](session/assets_pick.c) | Generalized live-audition picking (`session_pick_begin_{level_bg,entities,area_op,scatter_palette,stamp_set}()`, `preview_asset()`, `toggle_asset()`, `has_asset()`, `palette()`, `set_level_bg_props()`, `apply()`, `cancel()`, `session_pick_preview()`, `level_bg_preview()`, `entity_asset()`, `area_op_asset()`, `entity_ids()`, `area_op_id()`) for `object`/`path`/`wall`/`portal` (also accepting `object` assets)/`light`/`area_op`/`stamp_set`/`level_bg`, enforcing `session_assets_allowed_kinds()` and resolving `wall_end` and `material` border companions live. |
| [`session/hist.c`](session/hist.c) | History plumbing (`session_push_hist()`, `session_post_hist()`) and navigation (`session_undo()`, `redo()`, `jump_hist()`, bookmarks, `coalesce_break()`). Contains no domain-specific mutators. |
| [`session/map.c`](session/map.c) | Undoable map/grid/level mutators (`session_set_map_name()`, `set_grid_props()`, `resize_map()`, `add/del/move/rename_level()`, `set_level_bg()`, `set_active_level()`). |
| [`session/layers.c`](session/layers.c) | Undoable layer CRUD & property mutators (`session_add/del/move/rename_layer()`, `set_layer_slot()`, `set_layer_height()`, `set_layer_visible/locked/printable()`, `set_active_layer()`), snapshotting and restoring layer entities (including `object`, `text`, pruned empty groups, `area_op`s in `op_ix` order, and hosted portals) on `session_del_layer()` + undo. |
| [`session/entities.c`](session/entities.c), [`session/entities_del.c`](session/entities_del.c) | Undoable entity lifecycle & batch ops: creation (`session_add_{path,wall,portal}()`), coalesced `session_move_entities()` (Areas, Paths, Walls, Objects, Texts, freestanding Portals, & recursive Groups without double-moving shared descendants), `session_set_entities_layer()` (including Object/Text and cascading wall & `wall_op` portals; skipping Areas/Groups), and cascade `session_del_entities()` (`entities_del.c`: recursive Group delete + empty-parent cleanup, wall/area/`wall_op`-before-portals restore). |
| [`session/entity_props.c`](session/entity_props.c) | Coalescing batch property mutators (`session_set_{paths,walls,portals}_props()`, including portal host re-anchoring onto walls and `wall_op`s). |
| [`session/text.c`](session/text.c) | Undoable Text commands (`session_add_text()`, coalesced `session_set_texts_props()`) and non-history `session_sync_text_dim()` (`cached_dim` + BVH sync, silent when delta < `1e-6`). |
| [`session/objects.c`](session/objects.c) | Undoable Object, Transform & Z-Order commands (`session_add_object()`, coalesced `session_set_objects_props()`, `session_transform_entities()` expanding Groups and skipping locked layers, `session_reorder_entities()` per unlocked layer, and atomic 1-undo `session_move_entities_to_layer_pos()` for cross-layer + exact Z-order moves). |
| [`session/groups.c`](session/groups.c) | Undoable Group & Prefab commands (`session_group_selection()`, `session_ungroup_selection()`, `session_rename_group()`, and 1-undo `session_stamp_prefab()` with exact ID redo). |
| [`session/lights.c`](session/lights.c) | Undoable Lighting commands (`session_set_level_lighting()`, `session_add_light()`, coalesced `session_set_lights_props()`). |
| [`session/brushes.c`](session/brushes.c) | Undoable Terrain Brush commands (`session_add_brush()`, coalesced `session_set_brushes_props()`, and live-stroke `session_brush_stroke_{begin,dab,seg,commit,cancel,active}()` committing self-inverse XOR+RLE deltas + auto-created mask creation as one atomic undo step). |
| [`session/clipboard.c`](session/clipboard.c) | Universal clipboard (`session_clipboard_{copy,cut,paste,duplicate,has_data}()`) across all entity kinds including Areas & nested Groups with same-level ID / cross-level layer-name matching. |
| [`session/curves.c`](session/curves.c) | Undoable curve editing (`session_set_entity_curve()`, `session_set_walls_curve_flags()`, `session_curve_{insert,del}_vert()`) with hosted portal anchor remapping. |
| [`session/areas.c`](session/areas.c) | Undoable Area commands: `session_add_area()`, `session_set_area_props()`, ring curve editing & vert insert/del (`session_set_area_ring_curve()`, `session_area_ring_{insert,del}_vert()`) with hosted portal remaps, and single-/multi-ring `session_area_apply_bool{,_curves}()` (with exact portal detach/re-attach snapshots). |
| [`session/area_ops.c`](session/area_ops.c) | Undoable Area extrusion-op commands: `session_{add,del,move}_area_op()`, `session_set_area_op_{props,target}()`, and atomic `session_detach_area_op()` baking Wall/Path ops with portal re-anchoring and Scatter ops into a wrapped `map_group`. |
| [`session/io.c`](session/io.c) | Document `.locus` and `.dungeondraft_map` I/O (`session_load_locus{,_mem}()`, `session_save_locus{,_mem}()`, `session_import_dd()`, `session_export_dd()`, `session_file_path()`, `session_is_portable()`, `session_embeds()`, sticky portable embeds mounted onto `assets_db` via `assets_db_set_embeds()`), `session_asset_resolver()`, and `session_collect_missing_assets()` active-level scanner. |

## File Split Rule

- **Keep [`hist.c`](session/hist.c) strictly for history infrastructure**: push/post-commit
  helpers, undo/redo/jump navigation, bookmarks, and coalesce breaks.
- **Group undoable commands by domain, never by `hist_*` prefix**: every
  document mutator pushes onto `sess.hist`, so files are named after the domain
  they mutate (`map.c`, `layers.c`, `entities.c`, `entity_props.c`, `curves.c`,
  and future domain files such as `areas.c`, `objects.c`, `lights.c`).
- **Keep pure document logic in [`map`](map.md)**: struct value equality
  (`map_*_eq()`), validation (`map_*_valid()`), and bounds checks
  (`map_entity_curve_bounds_ok()`) live in `src/map/`, leaving `src/session/`
  focused on command snapshots, coalescing, and topic emission.

## Topics & Contracts

- **Header & link isolation**: `src/session*` never includes `ui.h`, `chrome.h`, or
  `engine.h`, and `build/obj/session.o` exports zero undefined `ui_*`/`chrome_*`/
  `engine_*` symbols.
- **Topic emission**: Mutators emit exact `enum session_topic` bitmasks via
  `session_emit()`, bumping internal `map`/`hist`/`view` counters and invoking
  `on_change(topics, ctx)`. `session_set_cursor()` emits only
  `session_topic_cursor` when coordinates or `in_canvas` change.
- **Single-undo live audition**: `session_pick_begin_level_bg()`,
  `session_pick_begin_entities()`, `session_pick_begin_area_op()`, and
  `session_pick_begin_scatter_palette()` capture target state into an isolated
  draft (`pick`) and switch `assets_ctx` to the target kind. Draft asset
  previews, scatter palette toggles, and scale/tint adjustments emit
  `session_topic_pick` without touching `map` or `hist_tree`;
  `session_pick_apply()` commits as one history entry (including automatic
  `asset_link_wall_end` and `asset_link_material` border resolution), and
  `session_pick_cancel()` / target removal / level switches / tool switches
  revert cleanly.
