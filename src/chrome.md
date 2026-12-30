# Module: `chrome`

Where application chrome, screen slot management, shared UX helpers, command
routing, and automation scripts are built. While [`ui`](ui.md) provides reusable,
domain-agnostic widgets and layout primitives and [`session`](session.md) owns
headless workspace state, `chrome` implements slot routing, fixed chrome (`rail`,
`status`, `shortcuts`), `chrome_workspace` coordination, shared
`chrome_asset_slot` helper, global command tables, and script automation—while
standalone drawers/modals live in [`panels`](panels.md) and the map canvas & tool
pipeline live in [`editor`](editor.md). Target editor workspace layout and
interaction design live in [`docs/chrome.md`](../docs/chrome.md).

## Files

| File | Role |
| :--- | :--- |
| [`chrome.h`](chrome.h) | Umbrella header (`common.h`, `map.h`, `ui.h`, `assets/types.h`, `session.h`, `chrome/types.h`, `chrome/cmd_db.h`, `chrome/chrome.h`, `chrome/workspace.h`, `chrome/cmd.h`, `chrome/status/status.h`, `chrome/asset_slot.h`). |
| [`chrome.c`](chrome.c) | Unity translation unit `#include`-ing `chrome/style.{h,c}`, `chrome/cmd_db.c`, `chrome/chrome.c`, `chrome/debug_dump.c`, `chrome/session_cfg.c`, `chrome/autosave.c`, `chrome/file_ops.c`, `chrome/workspace.c`, `chrome/cmd_cfg.c`, `chrome/shortcuts.c`, `chrome/rail.c`, `chrome/perf_hud.c`, `chrome/perf_hud_render.c`, `chrome/status/*.c`, `chrome/asset_slot.c`, and `chrome/script.c` (plus `"assets.h"` for `asset_slot.c` thumbnails). |
| [`chrome/style.h`](chrome/style.h) / [`.c`](chrome/style.c) | Module-private `chrome_st` style & layout metric singleton initialized from `ui_st` in `chrome_init()` (`drawer`, `rail`, `status` + hint palettes, `asset_slot`, `shortcuts`, and `perf_hud` dimensions/colors). |
| [`chrome/types.h`](chrome/types.h) | `enum status_type : uint8_t` (`st_info`, `st_warn`, `st_error`), `struct chrome_opts` (`user_cfg`, `mount_user_assets`, optional isolated `assets_dir`), and `struct chrome_script_opts` (`default_dpi`, `shot_dir`, `disable_io`). |
| [`chrome/cmds.toml`](chrome/cmds.toml) | Declarative TOML manifest (`[scopes]` + per-scope `[cmds.<scope>]`) of built-in scopes and commands (regenerated via `make cmds` / [`scripts/update-cmds.py`](../scripts/update-cmds.py); `kind = "hint"` entries use explicit `{<icon>}` / `{<icon>:<text>}` macros validated against `res/icons/manifest.toml`). |
| [`chrome/cmd_db.h`](chrome/cmd_db.h) / [`.c`](chrome/cmd_db.c) | Generated `chrome_scope_id`/`chrome_cmd_id` enums, `chrome_hint_tok*` types, and `chrome_builtin_scopes`/`chrome_builtin_scope_views`/`chrome_builtin_cmds`/`chrome_builtin_hint_*` tables (do not edit manually). |
| [`chrome/chrome.h`](chrome/chrome.h) | Slot/view enums (`chrome_view_*`, `enum chrome_prefs_tab`) & parsers, `enum chrome_topic` (`chrome_topic_slots`, `chrome_topic_cmds`), `struct chrome_view_state` (including `.topics`, `.dirty`, `.default_back`, `.modal`, `.fn.{show_arg,sync,debug_dump}`), `chrome_init(struct chrome_opts)`/`chrome_close()`, `chrome_register`, `chrome_set_level_renderer()`/`chrome_level_renderer()`, `chrome_set_draft_settler()`, `chrome_close_req()`, `chrome_is_user_cfg()`, `chrome_drawer_alloc`, visibility (`chrome_show_arg`, `chrome_sync_view`), element lookup, logging, and script runner APIs. |
| [`chrome/chrome.c`](chrome/chrome.c) | View registry & slot manager (`chrome_init()`, `chrome_register()`, `chrome_drawer_alloc()`), `chrome_set_level_renderer()` / `chrome_set_draft_settler()` / `chrome_close_req()` hooks, `chrome_render_map_thumb()`, [`session`](session.md) lifecycle/tick/topic fanout (`v->dirty |= (topics & v->topics)`, auto `fn.sync` flushing on show/event/render, `chrome_topic_cmds` on `ui_cmd_gen()` change), pre-overlay `F12` (`debug.screenshot`) interception, shortcut dispatch (skipping `ui_cmd_dispatch()` while `chrome_workspace_text_edit()` is active), event/render dispatch (zero-reflow `chrome_slot_left`/`chrome_slot_right`, calling `assets_db_frame_end()` + `chrome_workspace_check_vram_notice()` at end of `chrome_render()`), automatic `ui_modal_elem`/`ui_panel_elem` lookup, `chrome_show_arg`/`hide`/`toggle`, and `chrome_log*`. |
| [`chrome/debug_dump.c`](chrome/debug_dump.c) | `F12` (`debug.screenshot`) full-UI PNG + transient workspace/overlay header (including `gpu_cache=auto(<N>MiB)|<N>MiB`, `lru_used`, `max_px`, `over_budget`, `quality`, `draft`, and `eff_scale`), `io_locus_save_mem()` full map state dump, and active-slot/open-modal `debug_dump` tail into `debug/` (`chrome_workspace_debug_dump()`). |
| [`chrome/session_cfg.c`](chrome/session_cfg.c) | `~/.locus/locus.cfg` `(session ...)` persistence (`struct chrome_session_cfg`, `chrome_session_cfg_{load,save}{,_mem}`, `chrome_session_cfg_{push_recent,capture,apply}`) restoring last saved map path, camera, active level/layer sequence IDs, active tool, open drawers & widths, status toggles, delta-only collapsible drawer section states (`(sections ...)` across all registered drawer panels & tool sublayouts, skipping `chrome_view_assets` which owns per-context profiles in `assets.cfg`), and MRU recent files (`chrome_recent_max = 8`). |
| [`chrome/autosave.c`](chrome/autosave.c) | Debounced dirty-only atomic crash recovery in `~/.locus/autosave/` (`recovery.locus` + `recovery.meta`, configurable `(prefs (autosave-sec ...))` interval — default 120s max period / 30s idle debounce, `0` = disabled — via `engine_wake_at()`, `chrome_autosave_{set_dir,tick,clear,has_recovery,recover,discard,prompt_recovery}`), prompting `Recover Unsaved Work?` on windowed startup while keeping recovered maps marked dirty. |
| [`chrome/file_ops.c`](chrome/file_ops.c) | Unified desktop file lifecycle: `Ctrl+O` (`.locus` + `.dungeondraft_map` filter + `chrome_file_preview_load()` live thumbnail/metadata probe), `Ctrl+S` / `Ctrl+Shift+S` (embedding `<= 384px` WebP thumbnails via `chrome_render_map_thumb()`), shared `chrome_file_sanitize_name()` / `chrome_file_dialog_dir()`, 3-button `Save`/`Discard`/`Cancel` dirty guard (on New/Open/Recent/Quit/window `X`), and Recent Files tracking. |
| [`chrome/workspace.h`](chrome/workspace.h) / [`.c`](chrome/workspace.c) | Workspace coordinator (`chrome_workspace_init`/`reset`/`close`/`event`/`startup`/`shutdown`, `chrome_workspace_check_vram_notice()` emitting one non-blocking `st_warn` notice after 2 consecutive `over_budget` frames and re-arming on `(map, budget, max_px)` change), single `chrome_tool_ui_info()` metadata table, `chrome_workspace_set_curve_edit()`, `chrome_workspace_{,set_}group_edit()`, `chrome_workspace_{,set_}text_edit()`, `chrome_workspace_{,set_}area_{pick,bool,inspect,brush}()` + `chrome_workspace_clear_area_modes()`, synchronous `chrome_workspace_on_slot_change()` / `chrome_workspace_on_session_change()` (Assets auto-dock/pin & `session_pick_active()` / `chrome_workspace_begin_{level_bg,entity,area_op,scatter_palette,stamp_set}_pick()` coordination, `restore_tool_drawer`, scope modes including `editor.curve_edit`, `editor.group_edit`, `editor.text_edit`, `editor.area_pick`, and `editor.area_brush`, window titlebar), and global command routing (`file.new`, `file.open`, `file.save`, `file.save_as`, `file.export`, `app.prefs`, `app.quit`, `view.*`, `help.shortcuts`). |
| [`chrome/cmd.h`](chrome/cmd.h) | Built-in scope/command seeding (`chrome_cmd_init`/`close`), late-registration wrapper (`chrome_cmd_add` / `chrome_cmd`), `~/.locus/locus.cfg` persistence API, and `?` shortcut modal controls. |
| [`chrome/cmd_cfg.c`](chrome/cmd_cfg.c) | Built-in seeding into `ui_scope`/`ui_cmd` and delta-only `(keybindings ...)` persistence in `~/.locus/locus.cfg` (coexisting alongside [`engine`](engine.md)'s `(window ...)` form via `config_splice_form()`): `chrome_cmd_config_path`/`load`/`save`, fixed/hint rejection, unknown-command retention & conflict warnings across late `chrome_cmd_add()`, and `ui_cmd_epoch()` staleness check. |
| [`chrome/shortcuts.c`](chrome/shortcuts.c) | First-class `?` shortcut reference modal (`chrome_shortcuts_init`, `chrome_shortcuts_is_open`) using `.modal = &s->modal` + `.topics = chrome_topic_cmds`, preserving pre-modal focus/scopes (`s->modal.prev_focus.panel->scope`), live filter `ui_input`, `All`/`Active`/`Conflicts` `ui_tabs`, 4-column `ui_table`, and conflict summary. |
| [`chrome/asset_slot.h`](chrome/asset_slot.h) / [`.c`](chrome/asset_slot.c) | Reusable `34px`-tall left-panel asset slot widget (`struct chrome_asset_slot`, `chrome_asset_slot_new()`, `chrome_asset_slot_set()`, `chrome_asset_kind_icon()`) rendering a `26×26` thumbnail/placeholder swatch, name, and subtitle across `idle`, `active` (cool blue tool-binding), and `picking` (warm amber live-audition) modes with keyboard/mouse activation. |
| [`chrome/rail.c`](chrome/rail.c) | Fixed `38px` left icon rail (`chrome_rail_init`, subscribed to `session_topic_tool \| chrome_topic_slots` with `fn.sync`, reading `chrome_tool_ui_info()`, Locus `≡` button `.id = "menu_btn"` + popup `"menu"` with New/Open/Recent Files submenu/Save/Save As/Export/Prefs/Shortcuts/`F3` Performance HUD/Quit, 9 tool toggles `V..L`, 4 drawer toggles `M, Y, H, X`, and compact-height scaling). |
| [`chrome/perf_hud.c`](chrome/perf_hud.c), [`chrome/perf_hud_render.c`](chrome/perf_hud_render.c) | Live `F3` floating Performance & VRAM HUD (`chrome_view_perf_hud`, `chrome_perf_hud_init()`, `chrome_perf_hud_dump()`): top-right auto-shifted panel above `chrome_slot_back` with `120`-frame stacked stage histogram (`· DRAFT` warn indicator when active), `Ctrl+Shift+F3` / Record button live telemetry + Linux `perf` FIFO gating, `Shift+F3` pause/inspect bar selection, peak reset, compact/expanded toggle, quality/draft + `MaxTex` / `LRU <used>M / Auto(<budget>M)` counts rows (`gpu_cache`, `lru_used`, `max_px`, `over_budget`, `quality`, `draft`, `eff_scale` dump fields), VRAM breakdown, and `F12` debug dump telemetry. |
| [`chrome/status/status.h`](chrome/status/status.h), [`ui.c`](chrome/status/ui.c), [`popovers.c`](chrome/status/popovers.c), [`hints.c`](chrome/status/hints.c), [`status.c`](chrome/status/status.c) | Fixed `24px` bottom status bar (`chrome_status_init`, `chrome_status_close_popups()`, subscribed to `session_topic_{levels,layers,viewport,cursor,pick} \| chrome_topic_cmds \| chrome_topic_slots` with `fn.sync`): active level/layer quick-switch popovers with inline eye/lock toggles, centered structured `ui_cmd_active_hints()` strip (prioritizing `editor.pick` in warm-amber `ui_st.pick` styling, `editor.area_pick`, `chrome_workspace_area_bool()` with `editor.area_brush` when active and ruler off, `editor.text_edit`, `editor.curve_edit`, and `editor.group_edit`, while suppressing `editor.area` hints during `editor.area_brush` or plain `Select` inspection; temporarily overridden by `chrome_status_log*`), cursor coords, 6 toggles, and zoom menu. |
| [`chrome/script.c`](chrome/script.c) | S-expression UI automation & visibility script runner (`chrome_script_run_mem_opts()`, `chrome_script_run_file_opts()`, `chrome_script_run_mem()`, `chrome_script_run_file()`, `chrome_drain_assets()`). |

## Slots & Views Architecture

`chrome` maintains a static registry `chrome.views[chrome_view_len]` of `struct chrome_view_state`
objects and an active slot table `chrome.slots[chrome_slot_len]`:

- **Fixed chrome views** (always active, not slot-managed):
  - `chrome_view_rail`: Full-height left icon rail (`ui_rail_w = 38px`) above status
    bar (`rail.menu_btn` opens `rail.menu`).
  - `chrome_view_status`: Full-width bottom status bar (`ui_status_h = 24px`).
- **First-class modal views** (`slots == chrome_slot_nil`, `modal != nullptr`,
  auto-marked `no_auto_show = true`):
  - `chrome_view_shortcuts`: Read-only `?` shortcut reference modal (preserves
    pre-modal focus/scopes; exposes
    `shortcuts.{modal,filter,tabs,tab_all,tab_active,tab_conflicts,table,summary,close}`).
  - `chrome_view_new_map`: Dynamic-height `New Map` (`Ctrl+N`) modal (`new_map.*`,
    switching `chrome_slot_back` to `chrome_view_editor` only when creating a map).
  - `chrome_view_export`: Unified `Export` (`Ctrl+E`) modal (`export.*`, offering
    `Print / Image`, `Portable .locus`, and `Dungeondraft` tabs).
  - `chrome_view_prefs`: `Preferences & Presets` modal (`prefs.*`, opened via
    `chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_*)`).
- **Floating on-demand views** (`slots == chrome_slot_nil`, `panel == nullptr`,
  `modal == nullptr`, `no_auto_show = true`, toggled via `chrome_visible()` /
  `chrome_view_state.visible`):
  - `chrome_view_perf_hud`: Top-right floating Performance & VRAM HUD (`F3`
    toggle, `Shift+F3` pause/resume; auto-shifted left of `chrome_slot_right`).
- **Dockable slots (`enum chrome_slot` bitmask)**:
  - `chrome_slot_back` (`1 << 0`): Canvas area beside `chrome_view_rail` and above
    `chrome_view_status` (`chrome_view_editor` marked `.default_back = true` on
    `chrome_reset()`, or `chrome_view_light`).
  - `chrome_slot_left` (`1 << 3`): Full-height left overlay drawer (`chrome_view_tool`,
    `chrome_view_map`, `chrome_view_scene`, `chrome_view_history`, `chrome_view_showcase`)
    floating immediately right of `chrome_view_rail` with zero canvas reflow.
  - `chrome_slot_right` (`1 << 1`): Full-height right overlay drawer
    (`chrome_view_assets`, resizable on its left edge) floating over the canvas with
    zero canvas reflow.

`chrome_point_occluded(struct pos p)` returns `true` when `p` falls inside an active
overlay (`ui_overlay_active()`), `chrome_view_perf_hud`, `chrome_view_rail`,
`chrome_view_status`, or an active `chrome_slot_left` / `chrome_slot_right` drawer so
`chrome_slot_back` views suppress canvas hover/clicks behind overlays.

Each view registers a `struct chrome_view_state` via `chrome_register()`:
- `state`: Opaque view-owned state pointer.
- `slots`: Bitmask of `enum chrome_slot` positions the view is allowed to occupy
  (`chrome_slot_nil` for fixed chrome or modal views).
- `scope`: Optional `ui_scope_t` populated automatically in `chrome_register()` from
  `chrome_builtin_scope_views[]` (canvas scopes sync via `ui_scope_set_canvas()`;
  panel scopes bind to `panel` or `ui_modal_panel(modal)` via
  `ui_panel_set_scope()`).
- `topics`, `dirty`: Bitmask of `session_topic_*` / `enum chrome_topic`
  (`chrome_topic_slots`, `chrome_topic_cmds`) flags. Changes set
  `v->dirty |= (topics & v->topics)` without immediate work; `fn.sync(state, dirty)`
  flushes lazily on `chrome_show_arg()`/`chrome_show_slot()`, before active
  `fn.event()`/`chrome_render()`, or on `chrome_sync_view()`.
- `no_auto_show`, `default_back`: `chrome_reset()` opens non-slot, non-modal views
  unless `no_auto_show` (auto-set when `modal != nullptr`) and activates the view
  marked `default_back`.
- `panel`, `modal`: Mutually exclusive managed `struct ui_panel *` or `struct ui_modal *`.
- `fn`: Optional callbacks
  `{ free, show, hide, show_arg, sync, event, layout, render, elem, elem_list, debug_dump }`.
  `chrome_show_arg(view, arg)` opens `modal` (calling `ui_modal_open()` before
  `fn.show_arg`/`fn.show` so `ui_focus_save()` captures pre-modal focus) or assigns
  `slots` and notifies `chrome_workspace_on_slot_change()`; `chrome_drawer_alloc()`
  builds resizable docked drawer panels.

`chrome_slot_parse()` and `chrome_view_parse()` invert `chrome_slot_str()` / `chrome_view_str()`.
`chrome_elem_rect()` and `chrome_elem_pos()` delegate automatically to `ui_modal_elem()`
or `ui_panel_elem()` (resolving `"modal"`, `"panel"`, `"close"`, `"menu"`,
`"canvas"`, `.swatch`/`.popover`, and layout IDs) before falling back to
`fn.elem()`. `chrome_elem_list()` likewise combines `ui_modal_list_ids()` /
`ui_panel_list_ids()` with `fn.elem_list()`. Fixed-chrome and modal views
toggle directly in `chrome_show()`/`hide()`/`toggle()` and restore cleanly on `chrome_reset()`.

## Automation Scripts & Visual Review (`chrome/script.c`, `test/chrome/captures/`)

`chrome_script_run_mem()` and `chrome_script_run_file()` (plus `*_opts()` variants
accepting `struct chrome_script_opts`, where `disable_io = true` rejects
`(load ...)` and `(save ...)`) execute S-expression scripts (parsed via
[`utils/config`](utils.md), `;` line comments, 1 MiB file/`stdin` cap; `"-"` reads
`stdin`; 0-byte scripts are a no-op). Execution stops on the first error. Curated
headless visual review scripts live in
[`test/chrome/captures/`](../test/chrome/captures/) (`workspace.cfg`,
`workspace_drawers.cfg`, `export_modal.cfg`, `assets.cfg`, `area_stress.cfg`,
`brush_stress.cfg`, `curves.cfg`, `lighting_matrix.cfg`, `lighting_stress.cfg`,
`objects_stress.cfg`, `ribbon_stress.cfg`, `widgets.cfg`, `perf_hud.cfg`), driven by `make visual`
([`scripts/visual-diff.py`](../scripts/visual-diff.py) +
[`scripts/gen-test-assets.py`](../scripts/gen-test-assets.py)); see
[`ui-capture`](../.agents/skills/ui-capture/SKILL.md).

### Frame Semantics

- **Frame 0 auto-layout**: The first input or `(pos ...)` lookup renders an
  initial frame via `engine_step()` so widgets have laid-out screen rects.
- **Primitive batching**: Input and `chrome.*` primitives inject into the current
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
| `<view>` | `rail` \| `status` \| `editor` \| `tool` \| `map` \| `scene` \| `history` \| `showcase` \| `assets` \| `light` \| `shortcuts` \| `new_map` \| `export` \| `prefs` \| `perf_hud` | Must be registered in `chrome.views[]`. |
| `<slot>` | `back` \| `right` \| `left` | Must be in `chrome.views[view].slots`. |

### Command Reference

| Command | Category | Effect |
| :--- | :--- | :--- |
| `(mouse <pos>)` | Primitive | Injects cursor move (`in = true`). |
| `(mouse.leave <pos>)` | Primitive | Injects cursor leave (`in = false`). |
| `(button <down\|up> <btn> [<mods>...])` | Primitive | Injects mouse button press or release. |
| `(key <down\|up\|repeat> <key> [<mods>...])` | Primitive | Injects keyboard event. |
| `(text "<utf8>")` | Primitive | Decodes UTF-8 string and injects each codepoint via `ev_inject_text()`. |
| `(scroll (<dx> <dy>))` | Primitive | Injects floating-point scroll delta. |
| `(chrome.reset)` | Primitive | Calls `chrome_reset()`. |
| `(chrome.show <view> [<slot>])` | Primitive | Calls `chrome_show()` or `chrome_show_slot()`. |
| `(chrome.hide <view>)` | Primitive | Calls `chrome_hide()`. |
| `(chrome.toggle <view>)` | Primitive | Calls `chrome_toggle()`. |
| `(frame [<n>])` | Barrier | Steps `n` frames (`1..10000`, default `1`) and clears `frame_dirty`. |
| `(click <btn> <pos> [<mods>...])` | Sugar | Flushes pending state, steps `mouse` + `button down`, then steps `button up`. |
| `(dblclick <btn> <pos> [<mods>...])` | Sugar | Flushes pending state, steps `mouse` + `button down` (`clicks = 2`), then steps `button up` (`clicks = 2`) independent of wall-clock double-click timing. |
| `(press <key> [<mods>...])` | Sugar | Flushes pending state, steps `key down`, then steps `key up`. |
| `(drag <btn> <pos0> <pos1> [<steps>])` | Sugar | Flushes, steps press at `pos0`, `steps` (`1..1000`, default `1`) interpolated move frames, then release at `pos1`. |
| `(shot "<path>" [<dpi>])` | Output | Flushes, drains pending async asset scan/decodes (`chrome_drain_assets()`), captures headless framebuffer (`engine_capture()`), and writes image (relative paths resolve under `shot_dir`; format from extension; optional `dpi` in `1..65535`, defaults to caller `default_dpi`). Requires headless mode. |
| `(load <path>)` | Map I/O | Loads a `.locus` or `.dungeondraft_map` file (`"..."` or `$"..."`) via `session_load_locus()` / `session_import_dd()` and marks the frame dirty. |
| `(save <path>)` | Map I/O | Saves the active map to a `.locus` file (`"..."` or `$"..."`) via `session_save_locus()` (preserving `session_is_portable()`). |

## Event vs. Render Ordering

Input priority is the **exact inverse** of draw depth so overlays and floating
panels consume clicks/keys before the canvas sees them:

| Phase | Order |
| :--- | :--- |
| **`chrome_event()`** | `session_tick()` -> `chrome_topic_cmds` fanout + open-modal `fn.sync()` -> `ui_overlay_event()` (returns early if modal open) -> `ui_cmd_dispatch()` -> `chrome_view_perf_hud` (marks `slot_left`/`slot_right` `panel->occluded` on overlap) -> active `fn.sync()` + `fn.event()` across `rail`, `status`, `slot_left`, `slot_right`, `slot_back` -> `chrome_workspace_event()` |
| **`chrome_render()`** | `fn.sync()` flush -> `slot_back` (canvas area right of `rail`, above `status`) -> `render_layer_push_max()` -> `rail`, `status`, `slot_left`, `slot_right` (overlay drawers) -> `render_layer_push_max()` -> `chrome_view_perf_hud` -> open-modal `fn.sync()` flush + `ui_overlay_render()` (popups/modals) -> `render_layer_push_max()` -> `ui_tooltip_render()` |

If a view has an attached `panel`, `chrome_event()` runs `ui_panel_event()` before
`state->fn.event()` (auto-hiding on close button or skipping if hidden/blocked
by an overlay) and `ui_panel_event_consume()` afterward to swallow unhandled
keys/clicks inside the panel bounds. `chrome_cursor_panel()` returns whichever
visible panel currently contains the mouse cursor.

## Status Logging

`chrome_log(type, fmt, ...)`, `chrome_logv()`, and `chrome_log_msg()` format `<inf>`,
`<wrn>`, or `<err>` messages (up to 256 bytes; no-op before `chrome_init()`), write
warnings/errors (and `<inf>` when `locus_verbose()` / `-v` is enabled) to `stderr`,
and always surface them via `chrome_status_log()` (`chrome_status_log_ttl()` in
the bottom status bar center strip: `4 s` for info, `6 s` for warn/error,
click-to-dismiss).

## View Authoring Conventions

See [`rail.c`](chrome/rail.c) for single-file chrome views and
[`panels/showcase/showcase.c`](panels/showcase/showcase.c) or
[`editor/tool_panel.c`](editor/tool_panel.c) for views registered from
[`panels`](panels.md) / [`editor`](editor.md):

### 1. File & Struct Anatomy

- **Module placement (`src/panels/` vs. `src/chrome/` vs. `src/editor/`)**: Put
  standalone drawers/modals in `src/panels/<view>/` (`ui.c` for constants,
  types, widget init, and layout build, feature files such as `levels.c` /
  `graph.c`, and `<view>.c` for lifecycle/events/render/elem; registered in
  `panels_register()`), core chrome in `src/chrome/<name>.c`, and canvas/tools in
  `src/editor/`. Add `chrome_view_<name>` to `enum chrome_view` (`src/chrome/chrome.h`) and
  `chrome_view_str()` (`src/chrome/chrome.c`), and register via `chrome_register()`.
- **State struct & anonymous `ui` block**: `struct panels_<name>` (or
  `struct chrome_<name>` for core chrome) groups `ui_*` widgets (including
  `struct ui_panel *panel` when present, omitted for `chrome_slot_back` canvas
  views) inside an anonymous `struct { ... } ui;` member, separating retained
  widgets from view-local state (`selected`, toggles, block handles).
- **Section cadence**: Use 80-column dashed banners
  ([`style.md`](../docs/style.md)) in order: `static` forward declarations ->
  `state` -> `init / free` -> `show / hide` -> `sync` -> `event` -> `render`
  / `elem`.

### 2. Retained DSL Composition & Lifecycle

- **Construct & assemble once**: Allocate `panel = ui_panel_alloc_title(...)`
  (or `ui_panel_alloc_menu(...)`), initialize widgets via compound-literal
  macros (`ui_button(...)`, `ui_input(...)`, etc.) with `.id` tags for
  automatic `chrome_elem_rect()` lookup, and build the layout tree inside
  `ui_layout_build(panel) { ... }` (`ui_col`, `ui_row`, `ui_grid`,
  `ui_section`, `ui_item`, `ui_spacer`).
- **Tab order & visibility**: Tab order follows the depth-first `ui_layout_tree`
  automatically (`ui_layout_focus_cycle()`); `ui_node_visible(&panel->layout,
  block, visible)` and `ui_section()` hide/show subtrees, update layout dirty
  state, and clear focus/capture on hidden nodes.
- **Teardown**: `fn.free(void *state)` frees any standalone overlays
  (`ui_modal_free()`, `ui_dialog_free()`, `ui_file_dialog_free()`), calls
  `ui_panel_free(panel)` (which frees all widgets and `ui_scroll`s in
  `panel->layout` via `ui_layout_free_widgets()`), and calls `mem_free(state)`.
  For `chrome_slot_back` views owning a `ui_layout_tree` without a panel, call
  `ui_layout_free_widgets()` then `ui_layout_tree_free()`.
- **Show / hide contract**:
  - `chrome_show(view)` shows `state->panel`, calls `fn.show()`, and fills the first
    empty bit of `state->slots` (evicting the lowest-set bit slot via
    `old->fn.hide` + `ui_panel_hide`). `chrome_show_slot(view, slot)` pins `view` to
    a specific `slot` bit. `chrome_hide(view)` runs `fn.hide` -> `ui_panel_hide` ->
    clears the slot.
  - `ui_panel_hide()` automatically closes panel-owned menus and color popups;
    `.fn.hide()` closes transient view-owned dialogs/popups
    (`ui_dialog_close()`, `ui_file_dialog_close()`) and clears `ui_tooltip_unset()`.

### 3. Sync, Styles, & Events

- **Adhere to `docs/visual.md`**: Never hardcode per-view RGB colors or
  LLM UI smells (monospace eyebrows, pulsing badges, cardception, emojis,
  marketing copy). Reference `ui_st` tokens and widget variants.
- **Data binding**: Keep `render()` declarative and flush model/topic state into
  retained widgets inside `.fn.sync(state, dirty)` driven by `.topics` (flushed
  lazily on `chrome_show_arg()`, `chrome_show_slot()`, active `event()`/`render()`, and
  `chrome_sync_view()`).
- **Panel & overlay isolation**: `chrome_event()` skips blocked panels during
  modals/popups, calls `ui_panel_event()` (which handles close X, `Tab` cycling,
  and `ui_layout_hover_tooltip()`), runs `fn.event()`, and swallows remaining
  input via `ui_panel_event_consume()`. Background views in `chrome_slot_back`
  check `chrome_point_occluded(ev_mouse_pos())` so docked panels, chrome, and
  overlays mask canvas hover/clicks.
