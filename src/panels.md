# Module: `panels`

Standalone application drawers, modals, and secondary views built on
[`ux`](ux.md), [`ui`](ui.md), and [`session`](session.md). Registers `ux_view_map`,
`ux_view_scene`, `ux_view_history`, `ux_view_assets`, `ux_view_new_map`,
`ux_view_prefs`, `ux_view_showcase`, and `ux_view_light` via a single public
entrypoint (`panels_register()`) with zero compile or link dependencies on
[`editor`](editor.md).

> [`panels.h`](panels.h) exposes `void panels_register(void);`.
> [`panels.c`](panels.c) compiles all `panels/*/*.c` files
> as one unity translation unit (`build/obj/panels.o`).

## Files

| File | Role |
| :--- | :--- |
| [`panels.h`](panels.h), [`panels.c`](panels.c) | Minimal umbrella header (`common.h`, `ux.h`) and unity TU (`#include`-ing `panels.h`, `assets.h`, and all `panels/*/*.c`) registering all panel views via `panels_register()`. |
| [`panels/map/ui.c`](panels/map/ui.c), [`map.c`](panels/map/map.c) | `Map & Grid (M)` left drawer (`ux_view_map`, `ux_drawer_alloc()`, `ui_form`/`ui_field`/`ui_header`/`ui_rule`): map name, harmonized summary, inline `Save as Preset`, 4-edge expand/crop with preview, shared `ux_grid_form` controls, line style/color (`ui_color_poll()`, `session_coalesce_break()`), and snap controls, driven by `session_topic_map_meta \| session_topic_presets`. |
| [`panels/scene/ui.c`](panels/scene/ui.c), [`levels.c`](panels/scene/levels.c), [`scene.c`](panels/scene/scene.c) | `Unified Scene (Y)` left drawer (`ux_view_scene`, `ux_drawer_alloc()`): Levels CRUD (`ui_list_rebuild()`), live-audition `ux_asset_slot` floor picker (`scene_lvl_bg_pick` / `scene_lvl_bg_clear`, draft scale/tint edits, `blur_below`), `Edit Default Layers…` (`ux_show_arg(ux_view_prefs, ux_prefs_tab_layers)`), virtual `Areas` group + `Ctrl+F` filter `ui_tree_rebuild()` with eyeball toggles, and layer height/slot/flags controls, driven by `session_topic_{levels,layers,pick,assets}`. |
| [`panels/history/ui.c`](panels/history/ui.c), [`graph.c`](panels/history/graph.c), [`history.c`](panels/history/history.c) | `History (H)` left drawer (`ux_view_history`, `ux_drawer_alloc()`): Undo/Redo, `Ctrl+B` Bookmarks section (`ui_list_rebuild()`, `fn.show_arg` `arg == 1` focusing `bm_input` for canvas shortcuts via `ux_show_arg(ux_view_history, 1)`), and clickable branching undo graph with lane rails and jump context menu, driven by `session_topic_history`. |
| [`panels/assets/ui.c`](panels/assets/ui.c), [`filters.c`](panels/assets/filters.c), [`preview.c`](panels/assets/preview.c), [`libs.c`](panels/assets/libs.c), [`actions.c`](panels/assets/actions.c), [`assets.c`](panels/assets/assets.c) | Docked `ux_slot_right` asset browser (`ux_view_assets`, `ux_drawer_alloc()`): per-tool `(ui-profiles ...)` query, live-audition `bg_pick` banner, unified resizable Tags & Packs filter sections (`ui_list_rebuild()`), `1024px` debounced hover preview popover, Libraries & Packs modal, and Custom Tags modal, driven purely by `session_topic_{assets,catalog,pick,selection}` and `ux_workspace_*_level_bg_pick()`. |
| [`panels/new_map/new_map.c`](panels/new_map/new_map.c) | First-class `New Map (Ctrl+N)` modal (`ux_view_new_map`, `.id_prefix = "new_map_"`): built-in/user presets, inline `Save As` / `Update`, shared `ux_grid_form`, pixel-bounds validation, and fresh `session_reset_map()` + `ui_focus_reset()`. |
| [`panels/prefs/ui.c`](panels/prefs/ui.c), [`presets.c`](panels/prefs/presets.c), [`layers.c`](panels/prefs/layers.c), [`prefs.c`](panels/prefs/prefs.c) | First-class `Preferences & Presets` modal (`ux_view_prefs`, `.id_prefix = "prefs_"`): General (`Imperial`/`Metric`), Map Presets CRUD, and 10-slot Default Layers editor (`ui_list_rebuild()`), persisted via `session_apply_prefs()`. |
| [`panels/showcase/ui.c`](panels/showcase/ui.c), [`showcase.c`](panels/showcase/showcase.c) | On-demand 3-tab widget showcase panel (`ux_view_showcase`, `ux_drawer_alloc()`): `Inspector`, `Lists`, and `Dialogs` tabs demonstrating standard `ui_panel_elem()` (`menu`, `<id>.swatch`, `<id>.popover`) and modal flows. |
| [`panels/light/scene.c`](panels/light/scene.c), [`light.c`](panels/light/light.c) | Interactive 2D lighting sandbox (`ux_view_light`, `ux_slot_back`): courtyard + cutaway tavern scene with `render_light` sync, toggle bar (`sun`, `ao`, `objs`, `hard`, `roof`, `scale`, `vis`), and draggable torch. |

## Contracts

- **Module DAG isolation**: `src/panels*` never `#include`s `editor.h` and exports
  zero `editor_*` undefined symbols in `build/obj/panels.o`. Cross-panel actions
  (e.g., `Scene -> Edit Default Layers` or canvas `Ctrl+B -> History`) route
  through [`session`](session.md) or `ux_show_arg()` / [`ux_workspace`](ux.md).
- **Retained topic-driven state**: Views declare `.topics` bitmasks in
  `struct ux_view_state`, flush state in `fn.sync`, poll retained inputs/sliders/colors
  via `ui_input_poll()` / `ui_slider_poll()` / `ui_color_poll()`, and let `ux` /
  `ui_panel_elem()` manage popup close and `"menu"` / `"<id>.swatch"` /
  `"<id>.popover"` element queries automatically.
