# Module: `ux`

Where all concrete user interfaces in Locus are built and controlled. While
[`ui`](ui.md) provides reusable, domain-agnostic widgets and layout primitives,
`ux` implements every actual screen and panel of the application (`ux_*` views),
wires them to [`assets`](assets.md) and [`editor`](editor.md) state, and
coordinates view visibility, screen slots, overlays, global shortcuts, and
status logging. Target editor workspace layout and interaction design live in
[`docs/ux.md`](../docs/ux.md).

## Files

| File | Role |
| :--- | :--- |
| [`ux.h`](ux.h) | Umbrella header (`common.h`, `ui.h`, `ux/types.h`, `ux/ux_cmd_db.h`, `ux/ux.h`, `ux/ux_cmd.h`, `ux/assets/assets.h`). |
| [`ux.c`](ux.c) | Unity translation unit `#include`-ing `ux/ux_cmd_db.c`, `ux/ux.c`, `ux/ux_cmd_cfg.c`, `ux/ux_shortcuts.c`, `ux/ux_toolbar.c`, `ux/showcase/{ui,showcase}.c`, `ux/assets/{ui,filters,preview,libs,actions,assets}.c`, `ux/light/{scene,light}.c`, and `ux/ux_script.c`. |
| [`ux/types.h`](ux/types.h) | `enum status_type : uint8_t` (`st_info`, `st_warn`, `st_error`). |
| [`ux/cmds.toml`](ux/cmds.toml) | Declarative TOML manifest (`[scopes]` + per-scope `[cmds.<scope>]`) of built-in scopes and commands (regenerated via `make cmds` / [`scripts/update-cmds.py`](../scripts/update-cmds.py)). |
| [`ux/ux_cmd_db.h`](ux/ux_cmd_db.h) / [`.c`](ux/ux_cmd_db.c) | Generated `ux_scope_id`/`ux_cmd_id` enums and `ux_builtin_scopes`/`ux_builtin_scope_views`/`ux_builtin_cmds` tables (do not edit manually). |
| [`ux/ux.h`](ux/ux.h) | Slot/view enums & parsers, `struct ux_view_state` interface (including `.scope`), `ux_init`/`ux_close`, visibility, element lookup, logging, and script runner APIs. |
| [`ux/ux.c`](ux/ux.c) | Slot manager, event/render frame dispatchers (including `ui_overlay` & `ui_cmd_dispatch` hooks), `ux_init()` view/panel scope binding (`ux_builtin_scope_views`), `ux_show`/`hide`/`toggle` (syncing canvas scopes via `ui_scope_set_canvas()`), automatic `.id` `ux_elem_rect`/`pos`/`list` lookup, `ux_log*`. |
| [`ux/ux_cmd.h`](ux/ux_cmd.h) | Built-in scope/command seeding (`ux_cmd_init`/`close`), late-registration wrapper (`ux_cmd_add` / `ux_cmd`), `~/.locus/locus.cfg` persistence API, and `?` shortcut modal controls. |
| [`ux/ux_cmd_cfg.c`](ux/ux_cmd_cfg.c) | Built-in seeding into `ui_scope`/`ui_cmd` and delta-only `(keybindings ...)` persistence in `~/.locus/locus.cfg` (coexisting alongside [`engine`](engine.md)'s `(window ...)` form via `config_splice_form()`): `ux_cmd_config_path`/`load`/`save`, fixed/hint rejection, unknown-command retention & conflict warnings across late `ux_cmd_add()`, and `ui_cmd_epoch()` staleness check. |
| [`ux/ux_shortcuts.c`](ux/ux_shortcuts.c) | Read-only `?` shortcut reference modal (`ux_shortcuts_init`, `ux_shortcuts_is_open`) shown/hidden via `ux_show`/`ux_hide(ux_view_shortcuts)` with `.panel = nullptr` so `ux_show()` preserves pre-modal focus/scopes, dismissing transient popups before opening, live filter `ui_input`, `All`/`Active`/`Conflicts` `ui_tabs`, 4-column `ui_table`, and conflict summary. |
| [`ux/ux_toolbar.c`](ux/ux_toolbar.c) | Top toolbar (`ux_toolbar_init`; `new`, `open`, `save`, `showcase`, `assets`, `light`, `shortcuts` buttons wired to `ux_cmd_*` via `ui_layout_build`). |
| [`ux/showcase/ui.c`](ux/showcase/ui.c) | Showcase state struct, fixture tables/populators, widget initialization, and declarative `ui_layout_build` layout for the 3 showcase tabs. |
| [`ux/showcase/showcase.c`](ux/showcase/showcase.c) | 3-tab widget showcase panel (`Inspector`, `Lists`, `Dialogs`) docked in `ux_slot_left` by default in `ux_init()`, handling tab/control events, context menus, modals, and element lookup (`ux_showcase_elem*`). |
| [`ux/assets/assets.h`](ux/assets/assets.h) / [`ui.c`](ux/assets/ui.c) | Assets panel state (`struct ux_assets`, `struct ux_assets_filter_{ui,sec}`), retained layout (`assets_search`, kind filter pills, favorites/colorable toggles + fuzzy match threshold slider `assets_fuzzy` (`50%–100%`) + thumbnail size slider `assets_tile_size`, progress row, `ui_tile_grid`, unified resizable collapsible Tags & Packs filter sections `assets_{tags,packs}_sec` with Tags above Packs), and `ux_assets_db()` / `ux_assets_set_db()` test/script accessors. |
| [`ux/assets/filters.c`](ux/assets/filters.c) | Unified Tags & Packs filter sections (`assets_{tags,packs}_split`, search, favorites `★`, selected-only `✓`, cross-facet relevant-only `icon_eye` via `assets_db_matching_{tags,packs}()` pinning checked items at the top so active filters never vanish, `ui_section_set_active()` header highlight + `ui_btn_danger` clear `×`, star/right-click favorite persistence, dual-open splitter clamping, scroll preservation, and `assets.cfg` `(ui ...)` state restore/capture). |
| [`ux/assets/preview.c`](ux/assets/preview.c) | Debounced (`200 ms`) hover preview popover (`preview_popover`) rendering `1024px`-decoded / `640`-DIP-capped (viewport-clamped) texture on checkerboard with cached kind/dimensions, pack/author, tags, and companion links. |
| [`ux/assets/libs.c`](ux/assets/libs.c) | Libraries & Packs modal (`libs_modal`, `ui_file_dialog` folder chooser, sortable `libs_roots` and `libs_packs` tables preserving selection, live `libs_pack_filter` search box, root kind selector including `Pack` for multi-kind roots, add/remove roots, untitled sortable inline pack enable/disable checkbox column with hover tooltip, Thumbnail Cache disk usage readout & `Clear Cache` action, scan progress/rescan). |
| [`ux/assets/actions.c`](ux/assets/actions.c) | Asset action handlers, right-click context menu (favorite toggle, Edit Custom Tags modal widget/layout/events, companion asset jumps with blocking-filter clearing), and popup teardown helpers. |
| [`ux/assets/assets.c`](ux/assets/assets.c) | Docked `ux_slot_right` asset browser (`ux_assets_init`, `ux_scope_assets` commands `assets.{search,libraries,rescan,favorite}`, grid provider, filter/query/UI-cfg lifecycle, element lookup, and headless/non-GL isolated DB init). |
| [`ux/light/scene.c`](ux/light/scene.c) | Lighting sandbox scene definition (`ux_light_walls`, procedural tree canopy texture, ground/prop/roof-mask target painting, and `render_light` scene sync). |
| [`ux/light/light.c`](ux/light/light.c) | Interactive 2D lighting sandbox (`ux_light_init`; `ux_slot_back` courtyard + cutaway tavern scene with `ui_layout_tree` toggle bar `sun`/`ao`/`objs`/`hard`/`roof`/`scale`/`vis` and draggable dynamic torch). |
| [`ux/ux_script.c`](ux/ux_script.c) | S-expression UI automation & visibility script runner (`ux_script_run_mem()`, `ux_script_run_file()`). |

## Slots & Views Architecture

`ux` maintains a static registry `ux.views[ux_view_len]` of `struct ux_view_state`
objects and an active slot table `ux.slots[ux_slot_len]`:

- **Fixed chrome views** (always active, not slot-managed):
  - `ux_view_toolbar`: Full-width top bar (`ui_toolbar_h`).
  - `ux_view_status`: Full-width bottom status bar (`ui_status_h`).
- **On-demand modal view** (`slots == ux_slot_nil`, `no_auto_show = true`, `panel = nullptr`):
  - `ux_view_shortcuts`: Read-only `?` shortcut reference modal (toggled via
    `ux_show(ux_view_shortcuts)` / `ux_hide(ux_view_shortcuts)`, skipped by
    `ux_reset()` auto-show and dismissed on reset, delegating element lookup
    via `ui_modal_panel()` when open so `ux_show(ux_view_shortcuts)` preserves
    pre-modal active scopes and focus, exposing
    `shortcuts.{modal,filter,tabs,tab_all,tab_active,tab_conflicts,table,summary,close}`).
- **Dockable slots (`enum ux_slot` bitmask)**:
  - `ux_slot_back` (`1 << 0`): Full-window background canvas (e.g., `ux_view_light`, `ux_view_editor`).
  - `ux_slot_left` (`1 << 3`): Left side panel docked between toolbar and status bar.
  - `ux_slot_right` (`1 << 1`): Right side panel docked between toolbar and status bar (e.g., `ux_view_assets`, resizable on its left edge).

Each view populates a `struct ux_view_state`:
- `state`: Opaque view-owned state pointer.
- `slots`: Bitmask of `enum ux_slot` positions the view is allowed to occupy (`ux_slot_nil` for fixed chrome or modal views).
- `scope`: Optional `ui_scope_t` populated automatically in `ux_init()` from `ux_builtin_scope_views[]` (canvas scopes sync via `ui_scope_set_canvas()`; panel scopes bind to `panel->scope` via `ui_panel_set_scope()`).
- `no_auto_show`: Set `true` for `ux_slot_nil` modal views (`ux_view_shortcuts`) so `ux_reset()` never opens them automatically (and leave `panel = nullptr` so `ux_show()` does not steal pre-modal focus before `fn.show()`).
- `panel`: Optional `struct ui_panel *` managed automatically on show/hide/event/render.
- `fn`: Optional callbacks `{ free, show, hide, event, layout, render, elem, elem_list }` (`fn.layout`, when set on a visible panel view, runs right before `ui_panel_render(panel, area)` so views can adjust layout sizes against `ui_panel_content_rect(panel, area)` on the same frame).

`ux_slot_parse()` and `ux_view_parse()` invert `ux_slot_str()` / `ux_view_str()`.
`ux_elem_rect()` and `ux_elem_pos()` resolve `"panel"` / empty to
`state->panel->w.r`, automatically search `ui_layout_find_id(&state->panel->layout,
elem)` for visible widgets with `.id`, and fall back to `fn.elem()` for custom
sub-rects (tabs, canvas, active overlays). `ux_elem_list()` enumerates all
currently visible element IDs via `ui_layout_list_ids()` plus `fn.elem_list()`.
Fixed-chrome views (`slots == ux_slot_nil`) toggle `state->panel` directly in
`ux_show()`/`hide()`/`toggle()` and are restored by `ux_reset()`.

## Automation Scripts & Visual Review (`ux/ux_script.c`, `test/ux/captures/`)

`ux_script_run_mem()` and `ux_script_run_file()` execute S-expression scripts
(parsed via [`utils/config`](utils.md), `;` line comments, 1 MiB file/`stdin`
cap; `"-"` reads `stdin`; 0-byte scripts are a no-op). Execution stops on the
first error. Curated headless visual review scripts live in
[`test/ux/captures/`](../test/ux/captures/) (`inspector.cfg`, `lists.cfg`,
`overlays.cfg`, `file_dialog.cfg`, `assets.cfg`); see [`ui-capture`](../.agents/skills/ui-capture/SKILL.md).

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
| `<view>` | `toolbar` \| `status` \| `editor` \| `showcase` \| `assets` \| `light` \| `shortcuts` | Must be registered in `ux.views[]`. |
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
| **`ux_event()`** | `ui_tooltip_unset()` -> `ui_overlay_event()` (returns early if `ui_overlay_has_modal()`) -> `ui_cmd_dispatch()` -> `toolbar` -> `status` -> `slot_left` -> `slot_right` -> `slot_back` -> global `view.showcase` / `view.assets` / `view.light` / `help.shortcuts` fallback polls |
| **`ux_render()`** | `slot_back` (base layers) -> `render_layer_push_max()` -> `toolbar`, `status`, `slot_left`, `slot_right` -> `ui_overlay_render()` (popups/modals) -> `render_layer_push_max()` -> `ui_tooltip_render()` |

If a view has an attached `panel`, `ux_event()` runs `ui_panel_event()` before
`state->fn.event()` (auto-hiding on close button or skipping if hidden/blocked
by an overlay) and `ui_panel_event_consume()` afterward to swallow unhandled
keys/clicks inside the panel bounds. `ux_cursor_panel()` returns whichever
visible panel currently contains the mouse cursor.

## Status Logging

`ux_log(type, fmt, ...)`, `ux_logv()`, and `ux_log_msg()` format `<inf>`,
`<wrn>`, or `<err>` messages (up to 256 bytes; no-op before `ux_init()`).
Currently writes to `stderr` until `ux_view_status` is wired.

## View Authoring Conventions

See [`ux_toolbar.c`](ux/ux_toolbar.c) for the minimal skeleton and
[`showcase/showcase.c`](ux/showcase/showcase.c) for retained DSL composition:

### 1. File & Struct Anatomy

- **Single vs. multi-file views**: Put single-file views in
  `src/ux/ux_<name>.c` and multi-file views in their own subfolder
  `src/ux/<name>/` (e.g., `src/ux/showcase/`, `src/ux/assets/`,
  `src/ux/light/`). `#include` the file(s) in [`ux.c`](ux.c), add
  `ux_view_<name>` to `enum ux_view` and `ux_view_str()`, declare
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
  check `ux_cursor_panel()` when needed so docked panels mask canvas hover.

## Gotchas

- `ux_reset()` skips `ux_show(ux_view_editor)` until an editor view initializer is
  registered, leaving `ux_slot_back` empty (`ux_view_nil`) (see
  [`docs/todo.md`](../docs/todo.md)).
