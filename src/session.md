# Module: `session`

Headless workspace state hub owning the active [`map`](map.md) document,
`hist_tree` undo/redo tree, presets/default layers persistence, `assets_db`
catalog/selection/live-audition pick draft, active tool metadata, viewport
toggles, numeric camera/cursor state, and fine-grained `session_topic_*`
change notification. Compiles and links with zero `ui`, `chrome`, or `engine`
dependencies (`test/session` links against `OBJECTS_NO_UI`).

> [`session.h`](session.h) is the umbrella header (`common.h`, `map.h`,
> `engine/types.h`, `assets/types.h`, `session/types.h`, `session/session.h`).
> [`session.c`](session.c) compiles `session/*.c` as one unity translation unit.

## Files

| File | Role |
| :--- | :--- |
| [`session.h`](session.h), [`session.c`](session.c) | Umbrella header and unity TU `#include`-ing `session/session.c`, `session/select.c`, `session/assets.c`, `session/hist.c`, `session/map.c`, `session/layers.c`, `session/entities.c`, `session/entity_props.c`, and `session/curves.c` (plus `assets/{cfg,index,assets}.h` privately in `session.c`). |
| [`session/types.h`](session/types.h) | `enum session_tool` (`select..light`), `enum session_topic` bitmask (`map_meta`, `levels`, `layers`, `entities`, `history`, `tool`, `selection`, `assets`, `catalog`, `pick`, `viewport`, `cursor`, `presets`), `enum session_assets_ctx`, `enum session_pick_kind`, `struct session_tool_info`, `struct session_opts`, and `struct session_pick_preview`. |
| [`session/session.h`](session/session.h) | Public `session_*` API and camera zoom constants (`session_base_px_per_cell = 64.0`, `default = 48.0`, `min = 4.0`, `max = 512.0`). |
| [`session/session.c`](session/session.c) | Singleton lifecycle (`session_init()`/`close()`/`initialized()`), `session_emit()` topic fanout, unified `session_tool_info()` table, document reset, `~/.locus/locus.cfg` presets/default-layers/`(prefs ...)` load & save (`session_set_cfg_path()`, `session_upsert_preset()`, `session_apply_prefs()`, `session_prefs()`, `session_highlight_tint()`, `session_gpu_cache_mb()` synced to `assets_db_set_canvas_budget()`), viewport toggles, numeric camera (`zoom_step()`, `zoom_fit()`, `screen_to_world()`, `world_to_screen()`), and cursor tracking. |
| [`session/select.c`](session/select.c) | Pure headless active-level entity selection (`session_select_{count,ids,is_selected,common_kind,clear,set,add,toggle}()`), deduplicating and auto-pruning across deletions/undo/level switches. |
| [`session/assets.c`](session/assets.c) | Owns `struct assets_db *`, `session_tick()` (`assets_db_poll()` + `assets_db_gen()` change detection), `session_set_assets_db()`, `assets_ctx` / `default_kind` / `selected_asset`, `session_resolve_wall_end()`, and generalized live-audition picking (`session_pick_begin_level_bg()`, `session_pick_begin_entities()`, `preview_asset()`, `set_level_bg_props()`, `apply()`, `cancel()`, `session_pick_preview()`, `level_bg_preview()`, `entity_asset()`). |
| [`session/hist.c`](session/hist.c) | History plumbing (`session_push_hist()`, `session_post_hist()`) and navigation (`session_undo()`, `redo()`, `jump_hist()`, bookmarks, `coalesce_break()`). Contains no domain-specific mutators. |
| [`session/map.c`](session/map.c) | Undoable map/grid/level mutators (`session_set_map_name()`, `set_grid_props()`, `resize_map()`, `add/del/move/rename_level()`, `set_level_bg()`, `set_active_level()`). |
| [`session/layers.c`](session/layers.c) | Undoable layer CRUD & property mutators (`session_add/del/move/rename_layer()`, `set_layer_slot()`, `set_layer_height()`, `set_layer_visible/locked/printable()`, `set_active_layer()`), snapshotting and restoring layer entities on `session_del_layer()` + undo. |
| [`session/entities.c`](session/entities.c) | Undoable entity lifecycle & batch ops: creation (`session_add_{path,wall,portal}()`), coalesced `session_move_entities()` (skipping hosted portals for bit-exact undo), `session_set_entities_layer()`, and cascade `session_del_entities()` (wall-before-portals restore). |
| [`session/entity_props.c`](session/entity_props.c) | Coalescing batch property mutators (`session_set_{paths,walls,portals}_props()`, including portal host re-anchoring). |
| [`session/curves.c`](session/curves.c) | Undoable curve editing (`session_set_entity_curve()`, `session_set_walls_curve_flags()`, `session_curve_{insert,del}_vert()`) with hosted portal anchor remapping. |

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
- **Single-undo live audition**: `session_pick_begin_level_bg()` and
  `session_pick_begin_entities()` capture target state into an isolated draft
  (`pick`) and switch `assets_ctx` to the target kind. Draft asset previews and
  scale/tint adjustments emit `session_topic_pick` without touching `map` or
  `hist_tree`; `session_pick_apply()` commits as one history entry (including
  automatic `asset_link_wall_end` resolution for walls), and
  `session_pick_cancel()` / target removal / level switches / tool switches
  revert cleanly.
