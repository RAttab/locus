# Module: `panels`

Standalone application drawers, modals, and secondary views built on
[`chrome`](chrome.md), [`ui`](ui.md), and [`session`](session.md). Registers `chrome_view_map`,
`chrome_view_scene`, `chrome_view_history`, `chrome_view_assets`, `chrome_view_new_map`,
`chrome_view_export`, `chrome_view_prefs`, `chrome_view_showcase`, and `chrome_view_light` via a single public
entrypoint (`panels_register()`) with zero compile or link dependencies on
[`editor`](editor.md).

> [`panels.h`](panels.h) exposes `void panels_register(void);`.
> [`panels.c`](panels.c) compiles all `panels/*/*.c` files
> as one unity translation unit (`build/obj/panels.o`).

## Files

| File | Role |
| :--- | :--- |
| [`panels.h`](panels.h), [`panels.c`](panels.c) | Minimal umbrella header (`common.h`, `chrome.h`) and unity TU (`#include`-ing `panels.h`, `assets.h`, internal `panels/grid_form.{h,c}`, `panels/print_form.{h,c}`, and all `panels/*/*.c`) registering all panel views via `panels_register()`. |
| [`panels/grid_form.h`](panels/grid_form.h), [`panels/grid_form.c`](panels/grid_form.c) | Shared harmonized grid & sizing widget group (`struct panels_grid_form`, built with `ui_form`/`ui_field`/`ui_text` under caller `.id_prefix` and `ui_input_poll()`/`ui_input_syncf()`) reused by `New Map`, `Preferences -> Map Presets`, and `Map & Grid (M)`. |
| [`panels/print_form.h`](panels/print_form.h), [`panels/print_form.c`](panels/print_form.c) | Shared print/image export options widget group (`struct panels_print_form`, output/scale/content/tiling/size-cap controls + unit conversion and validation) reused by `Export` (`Print / Image`) and `Preferences -> Export Presets`. |
| [`panels/map/ui.c`](panels/map/ui.c), [`map.c`](panels/map/map.c) | `Map & Grid (M)` left drawer (`chrome_view_map`, `chrome_drawer_alloc()`, `ui_form`/`ui_field`/`ui_header`/`ui_rule`): map name, harmonized summary, inline `Save as Preset`, 4-edge expand/crop with preview, shared `panels_grid_form` controls, line style/color (`ui_color_poll()`, `session_coalesce_break()`), and snap controls, driven by `session_topic_map_meta \| session_topic_presets`. |
| [`panels/scene/ui.c`](panels/scene/ui.c), [`levels.c`](panels/scene/levels.c), [`scene.c`](panels/scene/scene.c) | `Unified Scene (Y)` left drawer (`chrome_view_scene`, `chrome_drawer_alloc()`): collapsible `Missing Assets` warning banner (`scene_missing_sec` / `scene_missing_list`, hidden when empty, click-to-select affected entities + `Select` tool), Levels CRUD (`ui_list_rebuild()`), live-audition `chrome_asset_slot` floor picker (`scene_lvl_bg_pick` / `scene_lvl_bg_clear`, draft scale/tint edits, `blur_below`), `Edit Default Layers…` (`chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_layers)`), `Ctrl+F`-filtered layer `ui_tree_rebuild()` with eyeball toggles, and layer height/slot/flags controls, driven by `session_topic_{levels,layers,entities,pick,assets,catalog}`. |
| [`panels/history/ui.c`](panels/history/ui.c), [`graph.c`](panels/history/graph.c), [`history.c`](panels/history/history.c) | `History (H)` left drawer (`chrome_view_history`, `chrome_drawer_alloc()`): Undo/Redo, `Ctrl+B` Bookmarks section (`ui_list_rebuild()`, `fn.show_arg` `arg == 1` focusing `ui.bm.in` for canvas shortcuts via `chrome_show_arg(chrome_view_history, 1)`), and clickable branching undo graph with lane rails, jump context menu, and keyboard navigation (`Up`/`Down`/`PgUp`/`PgDn`/`Home`/`End` spine stepping, `Left`/`Right` sibling branch cycling), driven by `session_topic_history`. |
| [`panels/assets/ui.c`](panels/assets/ui.c), [`filters.c`](panels/assets/filters.c), [`preview.c`](panels/assets/preview.c), [`libs.c`](panels/assets/libs.c), [`actions.c`](panels/assets/actions.c), [`assets.c`](panels/assets/assets.c) | Docked `chrome_slot_right` asset browser (`chrome_view_assets`, `chrome_drawer_alloc()`): per-tool `(ui-profiles ...)` query, single-row 8-icon kind filter bar including `Prefab` (`asset_kind_prefab`) that disables incompatible kinds (and `All` when `< 2` kinds are allowed) based on `session_assets_allowed_kinds()` while scoping `All` queries and `Jump to` links to `kind_mask`, search clear button (`assets_search_clear`), & full-width strip mode (defaulting on for Path/Wall), composite wall + end-cap previews in both tile grid and hover popover, `Ctrl+Click` `Object` stamp-set toggling (`"In Set"` tag & check badge), `Delete Prefab...` danger confirmation modal (`assets_db_delete_prefab()`), live-audition pick banner (`session_pick_active()`, separated by a horizontal rule, including multi-select `session_pick_scatter_palette` and `session_pick_stamp_set` toggle with `"In Set"` tag & check badge), unified resizable Tags & Packs filter sections (`ui_list_rebuild()`), `1024px` debounced hover preview popover, Libraries & Packs modal, and Custom Tags modal, driven purely by `session_topic_{assets,catalog,pick,selection}` and `chrome_workspace_begin_{level_bg,entity,stamp_set}_pick()`. |
| [`panels/new_map/new_map.c`](panels/new_map/new_map.c) | First-class `New Map (Ctrl+N)` modal (`chrome_view_new_map`, `.id_prefix = "new_map_"`): built-in/user presets, inline `Save As` / `Update`, shared `panels_grid_form`, pixel-bounds validation, and fresh `session_reset_map()` + `ui_focus_reset()`. |
| [`panels/export/ui.c`](panels/export/ui.c), [`preview.c`](panels/export/preview.c), [`export.c`](panels/export/export.c) | First-class `Export (Ctrl+E)` modal (`chrome_view_export`, `.id_prefix = "export_"`): `Print / Image` (preset picker + inline save-as + `Manage…` link, shared `panels_print_form`, custom miniature sheet-tile preview widget, size-cap banner + `Apply Recommended`, and frame-paced tile-by-tile `ui_progress` queue via `chrome_tile_renderer()` + `io_print_export_sheet()`), `Portable .locus` (`io_locus_save()` with optional thumbnail), and `Dungeondraft` (`session_export_dd()`). |
| [`panels/prefs/ui.c`](panels/prefs/ui.c), [`presets.c`](panels/prefs/presets.c), [`layers.c`](panels/prefs/layers.c), [`lights.c`](panels/prefs/lights.c), [`export.c`](panels/prefs/export.c), [`prefs.c`](panels/prefs/prefs.c) | First-class `Preferences & Presets` modal (`chrome_view_prefs`, `.id_prefix = "prefs_"`): General (`Imperial`/`Metric`, `Highlight Tint`, `Texture Cache`, `Lightmap Scale` `1.0x`/`0.5x`), Map Presets CRUD, 10-slot Default Layers editor (`ui_list_rebuild()`), Lighting Presets CRUD (`Dawn`/`Day`/`Dusk`/`Night`/`Dungeon` + user presets, including `Shadows`, `Contact AO`, and `Tone & Style` grading with `Style Bands`, `Band Scope`, `Band Soft`, and `?` help tooltips), and Export Presets CRUD (built-in + user presets via shared `panels_print_form`), persisted via `session_apply_prefs()`. |
| [`panels/showcase/ui.c`](panels/showcase/ui.c), [`showcase.c`](panels/showcase/showcase.c) | On-demand 3-tab widget showcase panel (`chrome_view_showcase`, `chrome_drawer_alloc()`): `Inspector`, `Lists`, and `Dialogs` tabs demonstrating standard `ui_panel_elem()` (`menu`, `<id>.swatch`, `<id>.popover`) and modal flows. |
| [`panels/light/scene.c`](panels/light/scene.c), [`light.c`](panels/light/light.c) | Interactive 2D lighting sandbox (`chrome_view_light`, `chrome_slot_back`): courtyard + cutaway tavern scene with `render_light` sync, toggle bar (`sun`, `ao`, `objs`, `hard`, `roof`, `scale`, `vis`), and draggable torch. |

## Contracts

- **Module DAG isolation**: `src/panels*` never `#include`s `editor.h` and exports
  zero `editor_*` undefined symbols in `build/obj/panels.o`. Cross-panel actions
  (e.g., `Scene -> Edit Default Layers` or canvas `Ctrl+B -> History`) route
  through [`session`](session.md) or `chrome_show_arg()` / [`chrome_workspace`](chrome.md).
- **Retained topic-driven state**: Views declare `.topics` bitmasks in
  `struct chrome_view_state`, flush state in `fn.sync`, poll retained inputs/sliders/colors
  via `ui_input_poll()` / `ui_slider_poll()` / `ui_color_poll()`, and let `chrome` /
  `ui_panel_elem()` manage popup close and `"menu"` / `"<id>.swatch"` /
  `"<id>.popover"` element queries automatically.
