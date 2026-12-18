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
| [`session.h`](session.h), [`session.c`](session.c) | Umbrella header and unity TU `#include`-ing `session/session.c`, `session/assets.c`, `session/hist.c`, and `session/hist_layers.c` (plus `assets/{cfg,index,assets}.h` privately in `session.c`). |
| [`session/types.h`](session/types.h) | `enum session_tool` (`select..light`), `enum session_topic` bitmask (`map_meta`, `levels`, `layers`, `entities`, `history`, `tool`, `selection`, `assets`, `catalog`, `pick`, `viewport`, `cursor`, `presets`), `enum session_assets_ctx`, `struct session_tool_info`, `struct session_opts`, and `struct session_pick_preview`. |
| [`session/session.h`](session/session.h) | Public `session_*` API and camera zoom constants (`session_base_px_per_cell = 64.0`, `default = 48.0`, `min = 4.0`, `max = 512.0`). |
| [`session/session.c`](session/session.c) | Singleton lifecycle (`session_init()`/`close()`/`initialized()`), `session_emit()` topic fanout, unified `session_tool_info()` table, document reset, `~/.locus/locus.cfg` presets/default-layers load & save (`session_set_cfg_path()`, `session_upsert_preset()`, `session_apply_prefs()`), viewport toggles, numeric camera (`zoom_step()`, `zoom_fit()`, `screen_to_world()`, `world_to_screen()`), and cursor tracking. |
| [`session/assets.c`](session/assets.c) | Owns `struct assets_db *`, `session_tick()` (`assets_db_poll()` + `assets_db_gen()` change detection), `session_set_assets_db()`, `assets_ctx` / `default_kind` / `selected_asset`, and live-audition level background picking (`session_pick_begin_level_bg()`, `preview_asset()`, `set_level_bg_props()`, `apply()`, `cancel()`, `level_bg_preview()`). |
| [`session/hist.c`](session/hist.c) | History navigation (`session_undo()`, `redo()`, `jump_hist()`, bookmarks, `coalesce_break()`) and history-backed map/grid/resize/level mutators (`session_set_map_name()`, `set_grid_props()`, `resize_map()`, `add/del/move/rename_level()`, `set_level_bg()`, `set_active_level()`). |
| [`session/hist_layers.c`](session/hist_layers.c) | History-backed layer CRUD & property mutators (`session_add/del/move/rename_layer()`, `set_layer_slot()`, `set_layer_height()`, `set_layer_visible/locked/printable()`, `set_active_layer()`). |

## Topics & Contracts

- **Header & link isolation**: `src/session*` never includes `ui.h`, `chrome.h`, or
  `engine.h`, and `build/obj/session.o` exports zero undefined `ui_*`/`chrome_*`/
  `engine_*` symbols.
- **Topic emission**: Mutators emit exact `enum session_topic` bitmasks via
  `session_emit()`, bumping internal `map`/`hist`/`view` counters and invoking
  `on_change(topics, ctx)`. `session_set_cursor()` emits only
  `session_topic_cursor` when coordinates or `in_canvas` change.
- **Single-undo live audition**: `session_pick_begin_level_bg()` captures the
  level's current floor into an isolated draft (`bg_pick`) and switches
  `assets_ctx` to `session_assets_ctx_level_bg`. Draft asset previews and scale/tint adjustments
  emit `session_topic_pick` without touching `map` or `hist_tree`;
  `session_pick_apply()` commits floor + scale + tint as one `Level Background`
  history entry, and `session_pick_cancel()` / level switches / tool switches
  revert cleanly.
