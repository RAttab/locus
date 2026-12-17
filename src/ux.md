# Module: `ux`

Where all concrete user interfaces in Locus are built and controlled. While
[`ui`](ui.md) provides reusable, domain-agnostic widgets and layout primitives,
`ux` implements every actual screen and panel of the application (`ux_*` views),
wires them to [`assets`](assets.md) and [`map`](map.md) state, and
coordinates view visibility, screen slots, overlays, global shortcuts, and
status logging. Target editor workspace layout and interaction design live in
[`docs/ux.md`](../docs/ux.md).

## Files

| File | Role |
| :--- | :--- |
| [`ux.h`](ux.h) | Umbrella header (`common.h`, `map.h`, `ui.h`, `assets/types.h`, `session.h`, `ux/types.h`, `ux/ux_cmd_db.h`, `ux/ux.h`, `ux/ux_workspace.h`, `ux/ux_cmd.h`, `ux/status/status.h`, `ux/ux_grid_form.h`, `ux/ux_asset_slot.h`, `ux/assets/assets.h`, `ux/editor/editor.h`). |
| [`ux.c`](ux.c) | Unity translation unit `#include`-ing `ux/ux_cmd_db.c`, `ux/ux.c`, `ux/ux_workspace.c`, `ux/ux_cmd_cfg.c`, `ux/ux_shortcuts.c`, `ux/ux_rail.c`, `ux/status/*.c`, `ux/ux_tool.c`, `ux/editor/*.c`, `ux/ux_grid_form*.c`, `ux/ux_asset_slot.c`, `ux/map/*.c`, `ux/scene/*.c`, `ux/history/*.c`, `ux/showcase/*.c`, `ux/assets/*.c`, `ux/light/*.c`, and `ux/ux_script.c`. |
| [`ux/types.h`](ux/types.h) | `enum status_type : uint8_t` (`st_info`, `st_warn`, `st_error`). |
| [`ux/cmds.toml`](ux/cmds.toml) | Declarative TOML manifest (`[scopes]` + per-scope `[cmds.<scope>]`) of built-in scopes and commands (regenerated via `make cmds` / [`scripts/update-cmds.py`](../scripts/update-cmds.py); `kind = "hint"` entries use explicit `{<icon>}` / `{<icon>:<text>}` macros validated against `res/icons/manifest.toml`). |
| [`ux/ux_cmd_db.h`](ux/ux_cmd_db.h) / [`.c`](ux/ux_cmd_db.c) | Generated `ux_scope_id`/`ux_cmd_id` enums, `ux_hint_tok*` types, and `ux_builtin_scopes`/`ux_builtin_scope_views`/`ux_builtin_cmds`/`ux_builtin_hint_*` tables (do not edit manually). |
| [`ux/ux.h`](ux/ux.h) | Slot/view enums (`ux_view_new_map`, `ux_view_prefs`, `enum ux_prefs_tab`) & parsers, `enum ux_topic` (`ux_topic_slots`, `ux_topic_cmds`), `struct ux_view_state` (including `.topics`, `.dirty`, `.default_back`, `.modal`, `.fn.{show_arg,sync}`), `ux_register`/`ux_unregister`, `ux_drawer_alloc`, visibility (`ux_show_arg`, `ux_sync_view`), element lookup, logging, and script runner APIs. |
| [`ux/ux.c`](ux/ux.c) | View registry & slot manager (`ux_register()`, `ux_drawer_alloc()`), [`session`](session.md) lifecycle/tick/topic fanout (`v->dirty |= (topics & v->topics)`, auto `fn.sync` flushing on show/event/render, `ux_topic_cmds` on `ui_cmd_gen()` change), event/render dispatch (`ui_panel_event_push()`/`pop()`, zero-reflow `ux_slot_left`/`ux_slot_right`), automatic `ui_modal_elem`/`ui_panel_elem` lookup, `ux_show_arg`/`hide`/`toggle`, and `ux_log*`. |
| [`ux/ux_workspace.h`](ux/ux_workspace.h) / [`.c`](ux/ux_workspace.c) | Workspace coordinator (`ux_workspace_init`/`reset`/`close`/`event`), single `ux_tool_ui_info()` metadata table, synchronous `ux_workspace_on_slot_change()` / `ux_workspace_on_session_change()` (Assets auto-dock/pin & `bg_pick` cancellation, `restore_tool_drawer`, scope modes, window titlebar), and global command routing (`file.new`, `app.prefs`, `app.quit`, `view.*`, `help.shortcuts`). |
| [`ux/ux_cmd.h`](ux/ux_cmd.h) | Built-in scope/command seeding (`ux_cmd_init`/`close`), late-registration wrapper (`ux_cmd_add` / `ux_cmd`), `~/.locus/locus.cfg` persistence API, and `?` shortcut modal controls. |
| [`ux/ux_cmd_cfg.c`](ux/ux_cmd_cfg.c) | Built-in seeding into `ui_scope`/`ui_cmd` and delta-only `(keybindings ...)` persistence in `~/.locus/locus.cfg` (coexisting alongside [`engine`](engine.md)'s `(window ...)` form via `config_splice_form()`): `ux_cmd_config_path`/`load`/`save`, fixed/hint rejection, unknown-command retention & conflict warnings across late `ux_cmd_add()`, and `ui_cmd_epoch()` staleness check. |
| [`ux/ux_shortcuts.c`](ux/ux_shortcuts.c) | First-class `?` shortcut reference modal (`ux_shortcuts_init`, `ux_shortcuts_is_open`) using `.modal = &s->modal` + `.topics = ux_topic_cmds`, preserving pre-modal focus/scopes (`s->modal.prev_focus.panel->scope`), live filter `ui_input`, `All`/`Active`/`Conflicts` `ui_tabs`, 4-column `ui_table`, and conflict summary. |
| [`ux/ux_asset_slot.h`](ux/ux_asset_slot.h) / [`.c`](ux/ux_asset_slot.c) | Reusable `34px`-tall left-panel asset slot widget (`struct ux_asset_slot`, `ux_asset_slot(...)`, `ux_asset_slot_set_*()`) rendering a `26×26` thumbnail/placeholder swatch, name, and subtitle across `idle`, `active` (cool blue tool-binding), and `picking` (warm amber live-audition) modes with keyboard/mouse activation. |
| [`ux/ux_rail.c`](ux/ux_rail.c) | Fixed `38px` left icon rail (`ux_rail_init`, subscribed to `session_topic_tool \| ux_topic_slots` with `fn.sync`, reading `ux_tool_ui_info()`, Locus `≡` button `.id = "menu_btn"` + popup `"menu"`, 9 tool toggles `V..L`, 4 drawer toggles `M, Y, H, X`, and compact-height scaling). |
| [`ux/status/status.h`](ux/status/status.h), [`ui.c`](ux/status/ui.c), [`popovers.c`](ux/status/popovers.c), [`hints.c`](ux/status/hints.c), [`status.c`](ux/status/status.c) | Fixed `24px` bottom status bar (`ux_status_init`, subscribed to `session_topic_{levels,layers,viewport,cursor,pick} \| ux_topic_cmds \| ux_topic_slots` with `fn.sync`): active level/layer quick-switch popovers with inline eye/lock toggles, centered structured `ui_cmd_active_hints()` strip (switched to warm-amber `ui_st.pick` styling during `editor.pick`, temporarily overridden by `ux_status_log*`), cursor coords, 6 toggles, and zoom menu. |
| [`ux/ux_tool.c`](ux/ux_tool.c) | Left tool options drawer (`ux_tool_init` via `ux_drawer_alloc()`, subscribed to `session_topic_tool \| ux_topic_cmds`, reading `ux_tool_ui_info()`). |
| [`ux/ux_grid_form.h`](ux/ux_grid_form.h), [`ux/ux_grid_form.c`](ux/ux_grid_form.c), [`ux/ux_grid_form_event.c`](ux/ux_grid_form_event.c) | Shared harmonized grid & sizing widget group (`struct ux_grid_form`, built with `ui_form`/`ui_field`/`ui_text` under caller `.id_prefix` and `ui_input_poll()`/`ui_input_syncf()`) reused by `New Map`, `Preferences -> Map Presets`, and `Map & Grid (M)`: `Grid / VTT` vs. `Print / Paper` sizing toggle, paper catalog + `in`/`mm` + swap + margin, inline unit suffixes, `Grid Type`, `Cell Scale + Unit`, `Cell Size` chips, `Resolution` chips, live-edit dirty gating, and summary formatting. |
| [`ux/editor/editor.h`](ux/editor/editor.h), [`editor.c`](ux/editor/editor.c), [`canvas.c`](ux/editor/canvas.c), [`render.c`](ux/editor/render.c), [`new_map.c`](ux/editor/new_map.c), [`prefs.c`](ux/editor/prefs.c), [`prefs_presets.c`](ux/editor/prefs_presets.c), [`prefs_layers.c`](ux/editor/prefs_layers.c) | Primary `ux_slot_back` (`.default_back = true`) editor canvas (`ux_editor_init`) bridged onto [`session`](session.md) & [`ux_workspace`](ux/ux_workspace.h): camera pan/zoom, square/hex grid & print frame, ruler & coord-on-cursor overlays, live-audition level floor draft preview (`editor.pick`), `render_target_blur()` level backdrop blur, thin forwarding wrappers for un-migrated drawers, and standalone first-class modals `ux_view_new_map` (`new_map.c`, `.id_prefix = "new_map_"`) & `ux_view_prefs` (`prefs*.c`, `.id_prefix = "prefs_"`). |
| [`ux/map/ui.c`](ux/map/ui.c), [`map.c`](ux/map/map.c) | `Map & Grid (M)` left drawer (`ux_map_init`): map name, harmonized summary, inline `Save as Preset`, 4-edge expand/crop with preview, shared `ux_grid_form` Grid & Scale controls, line style/color, and snap controls. |
| [`ux/scene/ui.c`](ux/scene/ui.c), [`levels.c`](ux/scene/levels.c), [`scene.c`](ux/scene/scene.c) | `Unified Scene (Y)` left drawer (`ux_scene_init`): Levels CRUD + live-audition `ux_asset_slot` floor background picker (`scene_lvl_bg_pick` / `scene_lvl_bg_clear`, draft `Scale`/`Tint` edits, `blur_below`), virtual `Areas` group + `Ctrl+F` layer filter `ui_tree` with clickable visibility eyeballs, and height/slot/visibility/lock/print layer controls. |
| [`ux/history/ui.c`](ux/history/ui.c), [`graph.c`](ux/history/graph.c), [`history.c`](ux/history/history.c) | `History (H)` left drawer (`ux_history_init`): Undo/Redo, `Ctrl+B` Bookmarks section, and clickable branching undo graph with lane rails and jump context menu. |
| [`ux/showcase/ui.c`](ux/showcase/ui.c) | Showcase state struct, fixture tables/populators, widget initialization, and declarative `ui_layout_build` layout for the 3 showcase tabs. |
| [`ux/showcase/showcase.c`](ux/showcase/showcase.c) | On-demand 3-tab widget showcase panel (`Inspector`, `Lists`, `Dialogs`; `ux_slot_left` / `ux_slot_right`) opened via `view.showcase` or scripts, handling tab/control events, context menus, modals, and element lookup (`ux_showcase_elem*`). |
| [`ux/assets/assets.h`](ux/assets/assets.h) / [`ui.c`](ux/assets/ui.c) | Assets panel state (`struct ux_assets`, `struct ux_assets_filter_{ui,sec}`), retained layout (`assets_pick_{target,sub,cancel,apply}` warm-amber live-audition pick banner, `assets_search`, kind filter pills, favorites/colorable toggles + fuzzy match threshold slider `assets_fuzzy` (`50%–100%`) + thumbnail size slider `assets_tile_size`, progress row, `ui_tile_grid`, unified resizable collapsible Tags & Packs filter sections `assets_{tags,packs}_sec` with Tags above Packs), live-audition pick API (`ux_assets_begin_pick()` / `end_pick()` / `is_picking()` / `set_pick_can_apply()` / `poll_pick()`), and `ux_assets_db()` / `ux_assets_set_db()` test/script accessors. |
| [`ux/assets/filters.c`](ux/assets/filters.c) | Unified Tags & Packs filter sections (`assets_{tags,packs}_split`, search, favorites `★`, selected-only `✓`, cross-facet relevant-only `icon_eye` via `assets_db_matching_{tags,packs}()` pinning checked items at the top so active filters never vanish, `ui_section_set_active()` header highlight + `ui_btn_danger` clear `×`, star/right-click favorite persistence, dual-open splitter clamping, scroll preservation, and `assets.cfg` `(ui ...)` state restore/capture). |
| [`ux/assets/preview.c`](ux/assets/preview.c) | Debounced (`200 ms`) hover preview popover (`preview_popover`) rendering `1024px`-decoded / `640`-DIP-capped (viewport-clamped) texture on checkerboard with cached kind/dimensions, pack/author, tags, and companion links (suppressed during live-audition picking and replaced by a compact name/size `ui_tooltip_set()`). |
| [`ux/assets/libs.c`](ux/assets/libs.c) | Libraries & Packs modal (`libs_modal`, `ui_file_dialog` folder chooser, sortable `libs_roots` and `libs_packs` tables preserving selection, live `libs_pack_filter` search box, root kind selector including `Pack` for multi-kind roots, add/remove roots, untitled sortable inline pack enable/disable checkbox column with hover tooltip, Thumbnail Cache disk usage readout & `Clear Cache` action, scan progress/rescan). |
| [`ux/assets/actions.c`](ux/assets/actions.c) | Asset action handlers, right-click context menu (favorite toggle, Edit Custom Tags modal widget/layout/events, companion asset jumps with blocking-filter clearing), and popup teardown helpers. |
| [`ux/assets/assets.c`](ux/assets/assets.c) | Docked `ux_slot_right` asset browser (`ux_assets_init`, `ux_scope_assets` commands `assets.{search,libraries,rescan,favorite}`, per-tool `ux_assets_set_context()` `(ui-profiles ...)` switching backed by [`session`](session.md)'s `assets_db` and `assets_ctx`, grid provider, filter/query/UI-cfg lifecycle, element lookup). |
| [`ux/light/scene.c`](ux/light/scene.c) | Lighting sandbox scene definition (`ux_light_walls`, procedural tree canopy texture, ground/prop/roof-mask target painting, and `render_light` scene sync). |
| [`ux/light/light.c`](ux/light/light.c) | Interactive 2D lighting sandbox (`ux_light_init`; `ux_slot_back` courtyard + cutaway tavern scene with `ui_layout_tree` toggle bar `sun`/`ao`/`objs`/`hard`/`roof`/`scale`/`vis` and draggable dynamic torch). |
| [`ux/ux_script.c`](ux/ux_script.c) | S-expression UI automation & visibility script runner (`ux_script_run_mem()`, `ux_script_run_file()`). |

## Slots & Views Architecture

`ux` maintains a static registry `ux.views[ux_view_len]` of `struct ux_view_state`
objects and an active slot table `ux.slots[ux_slot_len]`:

- **Fixed chrome views** (always active, not slot-managed):
  - `ux_view_rail`: Full-height left icon rail (`ui_rail_w = 38px`) above status bar (`rail.menu_btn` opens `rail.menu`).
  - `ux_view_status`: Full-width bottom status bar (`ui_status_h = 24px`).
- **First-class modal views** (`slots == ux_slot_nil`, `modal != nullptr`, auto-marked `no_auto_show = true`):
  - `ux_view_shortcuts`: Read-only `?` shortcut reference modal (preserves pre-modal focus/scopes; exposes `shortcuts.{modal,filter,tabs,tab_all,tab_active,tab_conflicts,table,summary,close}`).
  - `ux_view_new_map`: Dynamic-height `New Map` (`Ctrl+N`) modal (`new_map.*`, switching `ux_slot_back` to `ux_view_editor` only when creating a map).
  - `ux_view_prefs`: `Preferences & Presets` modal (`prefs.*`, opened via `ux_show_arg(ux_view_prefs, ux_prefs_tab_*)`).
- **Dockable slots (`enum ux_slot` bitmask)**:
  - `ux_slot_back` (`1 << 0`): Canvas area beside `ux_view_rail` and above
    `ux_view_status` (`ux_view_editor` marked `.default_back = true` on
    `ux_reset()`, or `ux_view_light`).
  - `ux_slot_left` (`1 << 3`): Full-height left overlay drawer (`ux_view_tool`,
    `ux_view_map`, `ux_view_scene`, `ux_view_history`, `ux_view_showcase`)
    floating immediately right of `ux_view_rail` with zero canvas reflow.
  - `ux_slot_right` (`1 << 1`): Full-height right overlay drawer
    (`ux_view_assets`, resizable on its left edge) floating over the canvas with
    zero canvas reflow.

`ux_point_occluded(struct pos p)` returns `true` when `p` falls inside an active
overlay (`ui_overlay_active()`), `ux_view_rail`, `ux_view_status`, or an active
`ux_slot_left` / `ux_slot_right` drawer so `ux_slot_back` views suppress canvas
hover/clicks behind overlays.

Each view registers a `struct ux_view_state` via `ux_register()` (and optional `ux_unregister()`):
- `state`: Opaque view-owned state pointer.
- `slots`: Bitmask of `enum ux_slot` positions the view is allowed to occupy (`ux_slot_nil` for fixed chrome or modal views).
- `scope`: Optional `ui_scope_t` populated automatically in `ux_register()` from `ux_builtin_scope_views[]` (canvas scopes sync via `ui_scope_set_canvas()`; panel scopes bind to `panel` or `ui_modal_panel(modal)` via `ui_panel_set_scope()`).
- `topics`, `dirty`: Bitmask of `session_topic_*` / `enum ux_topic` (`ux_topic_slots`, `ux_topic_cmds`) flags. Changes set `v->dirty |= (topics & v->topics)` without immediate work; `fn.sync(state, dirty)` flushes lazily on `ux_show_arg()`/`ux_show_slot()`, before active `fn.event()`/`ux_render()`, or on `ux_sync_view()`.
- `no_auto_show`, `default_back`: `ux_reset()` opens non-slot, non-modal views unless `no_auto_show` (auto-set when `modal != nullptr`) and activates the view marked `default_back`.
- `panel`, `modal`: Mutually exclusive managed `struct ui_panel *` or `struct ui_modal *`.
- `fn`: Optional callbacks `{ free, show, hide, show_arg, sync, event, layout, render, elem, elem_list }`. `ux_show_arg(view, arg)` opens `modal` (calling `ui_modal_open()` before `fn.show_arg`/`fn.show` so `ui_focus_save()` captures pre-modal focus) or assigns `slots` and notifies `ux_workspace_on_slot_change()`; `ux_drawer_alloc()` builds resizable docked drawer panels.

`ux_slot_parse()` and `ux_view_parse()` invert `ux_slot_str()` / `ux_view_str()`.
`ux_elem_rect()` and `ux_elem_pos()` delegate automatically to `ui_modal_elem()`
or `ui_panel_elem()` (resolving `"modal"`, `"panel"`, `"close"`, `"menu"`,
`"canvas"`, `.swatch`/`.popover`, and layout IDs) before falling back to
`fn.elem()`. `ux_elem_list()` likewise combines `ui_modal_list_ids()` /
`ui_panel_list_ids()` with `fn.elem_list()`. Fixed-chrome and modal views
toggle directly in `ux_show()`/`hide()`/`toggle()` and restore cleanly on `ux_reset()`.

## Automation Scripts & Visual Review (`ux/ux_script.c`, `test/ux/captures/`)

`ux_script_run_mem()` and `ux_script_run_file()` execute S-expression scripts
(parsed via [`utils/config`](utils.md), `;` line comments, 1 MiB file/`stdin`
cap; `"-"` reads `stdin`; 0-byte scripts are a no-op). Execution stops on the
first error. Curated headless visual review scripts live in
[`test/ux/captures/`](../test/ux/captures/) (`inspector.cfg`, `lists.cfg`,
`overlays.cfg`, `file_dialog.cfg`, `assets.cfg`, `workspace.cfg`,
`workspace_drawers.cfg`); see [`ui-capture`](../.agents/skills/ui-capture/SKILL.md).

### Frame Semantics

- **Frame 0 auto-layout**: The first input or `(pos ...)` lookup renders an
  initial frame via `engine_step()` so widgets have laid-out screen rects.
- **Primitive batching**: Input and `ux.*` primitives inject into the current
  pending frame and set `frame_dirty = true` without stepping, allowing multiple
  events on one frame until `(frame [n])`.
- **Auto-flush**: `(pos ...)`, `(shot ...)`, and multi-frame sugar (`click`,
  `press`, `drag`) step a frame first whenever Frame 0 has not rendered or
  `frame_dirty` is set.

### Argument Forms

| Form | Syntax | Notes |
| :--- | :--- | :--- |
| `<pos>` | `(<x> <y>)` or `(pos <view>[.<elem>] [(<dx> <dy>)])` | Logical DIP coordinates, or center of a visible widget (`<view>` alone defaults to `panel`; quotes allowed for `<view>.<elem>`; optional integer offset `(<dx> <dy>)`). |
| `<btn>` | `left` \| `right` \| `middle` | Mouse button code (`enum ev_button_code`). |
| `<mods>` | Zero or more of `alt`, `ctrl`, `shift` | Bitwise-ORed into `enum ev_mods`. |
| `<key>` | Printable char symbol/string (`a`, `"-"`, `" "`) or special name | Specials: `space`, `escape`, `return`, `tab`, `backspace`, `insert`, `delete`, `right`, `left`, `down`, `up`, `page_up`, `page_down`, `home`, `end`, `f1`..`f12`. |
| `<view>` | `rail` \| `status` \| `editor` \| `tool` \| `map` \| `scene` \| `history` \| `showcase` \| `assets` \| `light` \| `shortcuts` \| `new_map` \| `prefs` | Must be registered in `ux.views[]`. |
| `<slot>` | `back` \| `right` \| `left` | Must be in `ux.views[view].slots`. |

### Command Reference

| Command | Category | Effect |
| :--- | :--- | :--- |
| `(mouse <pos>)` | Primitive | Injects cursor move (`in = true`). |
| `(mouse.leave <pos>)` | Primitive | Injects cursor leave (`in = false`). |
| `(button <down\|up> <btn> [<mods>...])` | Primitive | Injects mouse button press or release. |
| `(key <down\|up\|repeat> <key> [<mods>...])` | Primitive | Injects keyboard event. |
| `(text "<utf8>")` | Primitive | Decodes UTF-8 string and injects each codepoint via `ev_inject_text()`. |
| `(scroll (<dx> <dy>))` | Primitive | Injects floating-point scroll delta. |
| `(ux.reset)` | Primitive | Calls `ux_reset()`. |
| `(ux.show <view> [<slot>])` | Primitive | Calls `ux_show()` or `ux_show_slot()`. |
| `(ux.hide <view>)` | Primitive | Calls `ux_hide()`. |
| `(ux.toggle <view>)` | Primitive | Calls `ux_toggle()`. |
| `(frame [<n>])` | Barrier | Steps `n` frames (`1..10000`, default `1`) and clears `frame_dirty`. |
| `(click <btn> <pos> [<mods>...])` | Sugar | Flushes pending state, steps `mouse` + `button down`, then steps `button up`. |
| `(press <key> [<mods>...])` | Sugar | Flushes pending state, steps `key down`, then steps `key up`. |
| `(drag <btn> <pos0> <pos1> [<steps>])` | Sugar | Flushes, steps press at `pos0`, `steps` (`1..1000`, default `1`) interpolated move frames, then release at `pos1`. |
| `(shot "<path>" [<dpi>])` | Output | Flushes, captures headless framebuffer (`engine_capture()`), and writes image (format from extension; optional `dpi` in `1..65535`, defaults to caller `default_dpi`). Requires headless mode. |
| `(load "<path>")` | Stub | Forward hook for `.locus` map loading (currently errors as unimplemented). |

## Event vs. Render Ordering

Input priority is the **exact inverse** of draw depth so overlays and floating
panels consume clicks/keys before the canvas sees them:

| Phase | Order |
| :--- | :--- |
| **`ux_event()`** | `session_tick()` -> `ux_topic_cmds` fanout + open-modal `fn.sync()` -> `ui_overlay_event()` (returns early if modal open) -> `ui_cmd_dispatch()` -> active `fn.sync()` + `ui_panel_event_push/pop()` + `fn.event()` across `rail`, `status`, `slot_left`, `slot_right`, `slot_back` -> `ux_workspace_event()` |
| **`ux_render()`** | `fn.sync()` flush -> `slot_back` (canvas area right of `rail`, above `status`) -> `render_layer_push_max()` -> `rail`, `status`, `slot_left`, `slot_right` (overlay drawers) -> open-modal `fn.sync()` flush + `ui_overlay_render()` (popups/modals) -> `render_layer_push_max()` -> `ui_tooltip_render()` |

If a view has an attached `panel`, `ux_event()` runs `ui_panel_event()` before
`state->fn.event()` (auto-hiding on close button or skipping if hidden/blocked
by an overlay) and `ui_panel_event_consume()` afterward to swallow unhandled
keys/clicks inside the panel bounds. `ux_cursor_panel()` returns whichever
visible panel currently contains the mouse cursor.

## Status Logging

`ux_log(type, fmt, ...)`, `ux_logv()`, and `ux_log_msg()` format `<inf>`,
`<wrn>`, or `<err>` messages (up to 256 bytes; no-op before `ux_init()`), write
to `stderr`, and surface them via `ux_status_log()` (`ux_status_log_ttl()` in
the bottom status bar center strip: `4 s` for info, `6 s` for warn/error,
click-to-dismiss).

## View Authoring Conventions

See [`ux_rail.c`](ux/ux_rail.c) / [`ux_tool.c`](ux/ux_tool.c) for single-file
views and [`showcase/showcase.c`](ux/showcase/showcase.c) for multi-file
composition:

### 1. File & Struct Anatomy

- **Single vs. multi-file views (`src/ux/<view>/` convention)**: Put single-file
  views in `src/ux/ux_<name>.c` and multi-file views in their own subfolder
  `src/ux/<name>/` (`ui.c` for constants, types, widget init, and layout build,
  feature files such as `levels.c` / `graph.c` / `popovers.c`, and `<name>.c`
  for lifecycle/events/render/elem; see
  [`ADR-0015`](../docs/adr/0015-workspace-chrome-profiles-and-ux-layout.md)).
  `#include` the file(s) in [`ux.c`](ux.c), add `ux_view_<name>` to
  `enum ux_view` and `ux_view_str()`, declare
  `void ux_<name>_init(struct ux_view_state *);` in [`ux/ux.h`](ux/ux.h), and
  call it from `ux_init()`.
- **State struct & anonymous `ui` block**: `struct ux_<name>` groups `ui_*`
  widgets (including `struct ui_panel *panel` when present, omitted for
  `ux_slot_back` canvas views) inside an anonymous `struct { ... } ui;` member,
  separating retained widgets from view-local state (`selected`, toggles, block
  handles).
- **Section cadence**: Use 80-column dashed banners
  ([`style.md`](../docs/style.md)) in order: `static` forward declarations ->
  `state` -> `init / free` -> `show / hide` -> `update` -> `event` -> `render`
  / `elem`.

### 2. Retained DSL Composition & Lifecycle

- **Construct & assemble once**: Allocate `panel = ui_panel_alloc_title(...)`
  (or `ui_panel_alloc_menu(...)`), initialize widgets via compound-literal
  macros (`ui_button(...)`, `ui_input(...)`, etc.) with `.id` tags for
  automatic `ux_elem_rect()` lookup, and build the layout tree inside
  `ui_layout_build(panel) { ... }` (`ui_col`, `ui_row`, `ui_grid`,
  `ui_section`, `ui_item`, `ui_spacer`).
- **Tab order & visibility**: Tab order follows the depth-first `ui_layout_tree`
  automatically (`ui_layout_focus_cycle()`); `ui_node_visible(&panel->layout,
  block, visible)` and `ui_section()` hide/show subtrees, update layout dirty
  state, and clear focus/capture on hidden nodes.
- **Teardown**: `ux_<name>_free(void *state)` frees any standalone overlays
  (`ui_dialog_free()`, `ui_file_dialog_free()`), calls `ui_panel_free(panel)`
  (which frees all widgets and `ui_scroll`s in `panel->layout` via
  `ui_layout_free_widgets()`), and calls `mem_free(state)`. For `ux_slot_back`
  views owning a `ui_layout_tree` without a panel, call `ui_layout_free_widgets()`
  then `ui_layout_tree_free()`.
- **Show / hide contract**:
  - `ux_show(view)` shows `state->panel`, calls `fn.show()`, and fills the first
    empty bit of `state->slots` (evicting the lowest-set bit slot via
    `old->fn.hide` + `ui_panel_hide`). `ux_show_slot(view, slot)` pins `view` to
    a specific `slot` bit. `ux_hide(view)` runs `fn.hide` -> `ui_panel_hide` ->
    clears the slot.
  - `.fn.hide()` closes transient view-owned popups/modals (`ui_menu_close_popup()`,
    `ui_dialog_close()`, `ui_file_dialog_close()`) and clears `ui_tooltip_unset()`.

### 3. Update, Styles, & Events

- **Adhere to `docs/visual.md`**: Never hardcode per-view RGB colors or
  LLM UI smells (monospace eyebrows, pulsing badges, cardception, emojis,
  marketing copy). Reference `ui_st` tokens and widget variants.
- **Data binding**: Keep `render()` declarative and sync model state into
  retained widgets inside `ux_<name>_update()` helpers called from `show()` and
  state-mutating `event()` handlers.
- **Panel & overlay isolation**: `ux_event()` skips blocked panels during
  modals/popups, calls `ui_panel_event()` (which handles close X, `Tab` cycling,
  and `ui_layout_hover_tooltip()`), runs `fn.event()`, and swallows remaining
  input via `ui_panel_event_consume()`. Background views in `ux_slot_back`
  check `ux_point_occluded(ev_mouse_pos())` so docked panels, chrome, and
  overlays mask canvas hover/clicks.
