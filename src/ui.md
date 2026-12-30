# Module: `ui`

Retained-state widget toolkit with a retained declarative layout tree,
overlay stack, and dark drafting-table aesthetic ([`docs/visual.md`](../docs/visual.md))
built directly on `engine`'s batched renderer and input queue.

## Files

| File(s) | Role |
| :--- | :--- |
| [`ui.h`](ui.h), [`ui.c`](ui.c) | Umbrella header and unity TU `#include`-ing all `ui/*.c` files in topological order. |
| [`ui/ui.c`](ui/ui.c) | Module lifecycle (`ui_init()`, `ui_close()`). |
| [`ui/types.h`](ui/types.h) | Forward declarations (`ui_style`, `ui_panel`, `ui_layout_tree`, `ui_widget`, `ui_overlay`, `ui_scroll`, `ui_section`), `ui_node` / `ui_node_nil`, `ui_scope_t` / `ui_cmd_t`, `enum ui_align`, `enum ui_dir`, scope/command kinds & flags (`ui_scope_kind`, `ui_cmd_kind`, `ui_cmd_flags`, `ui_cmd_conflict_kind`), and `ui_set()` macro. |
| [`ui/ui_str.h`](ui/ui_str.h) / [`.c`](ui/ui_str.c) | Tagged UI string (`bool owned`, `uint16_t cols`, borrowed `struct str view` vs. owned `struct strbuf buf`), `ui_str_buf_new()`, and `ui_str_dim()` sizing. |
| [`ui/ui_shortcut.h`](ui/ui_shortcut.h) / [`.c`](ui/ui_shortcut.c) | `struct ui_shortcut` (`make_ui_shortcut`, `ui_shortcut_nil`, `ui_shortcut_is_nil`), `ui_shortcut_mod_mask`, `ui_shortcut_key_valid()`, `ui_shortcut_norm()`, `ui_shortcut_eq()`, `ui_shortcut_hash()`, `ui_shortcut_matches_ev()`, `ui_shortcut_match()`, `ui_shortcut_match_repeat()`, `ui_shortcut_mod_bit()`, `ui_shortcut_parse_key()`, `ui_shortcut_key_str()`, `ui_shortcut_fmt()`, and `ui_shortcut_parse()`. |
| [`ui/ui_scope.h`](ui/ui_scope.h) / [`.c`](ui/ui_scope.c) | Hierarchical scope registry (`ui_scope_global` seeded by `ui_scope_init()`, `ui_scope_close()`/`reset()`/`count()`), active stack (`global < canvas < up to 5 modes < focused panel->scope`), canvas-owned mode pruning, and conflict relation checks (`ui_scope_relation()`). |
| [`ui/ui_cmd.h`](ui/ui_cmd.h) / [`.c`](ui/ui_cmd.c) | Generic command registry (`ui_cmd_init()`/`close()`/`epoch()`, strict one-way `ui_cmd -> ui_scope`), `ui_cmd_dispatch()`/`ui_cmd_poll*()`, `ui_cmd_active_hints()` (active `ui_cmd_hint` entries ordered modes -> canvas -> global), and runtime remapping/conflict detection (`ui_cmd_bind`/`unbind`/`reset_*`, `ui_cmd_check_conflict`/`list_conflicts`). |
| [`ui/ui_capture.h`](ui/ui_capture.h) / [`.c`](ui/ui_capture.c) | Pointer capture singleton (`ui_capture_init`/`close`/`clear`, `set`, `release`, `release_panel`, `is`, `any`, `widget`, `button`). |
| [`ui/ui_widget.h`](ui/ui_widget.h) / [`.c`](ui/ui_widget.c) | `struct ui_widget` (`ui_widget_magic` at offset 0, `disabled`, `tabbable`, `text_input`, `nav_keys`, `page_keys`, `help_tooltip`, `ops`, `id`, `tooltip`, `ui_cmd_t cmd`, `size`, resolved `r`, `panel`, `tree`, `node`), `ui_widget_set_cmd()` (polled via `ui_cmd_poll()`), and shared widget lifecycle/hit/render helpers (`ui_widget_visible()`/`is_visible()` delegate to `ui_node`, `ui_widget_render_icon()`, `ui_widget_render_text_clipped()` with UTF-8 ellipsis `…` truncation, `ui_widget_render_icon_text()`, `ui_widget_render_row()`, `ui_widget_row_icon_px()`, `ui_widget_row_right_icon_x()`, `ui_widget_render_checker()`, `ui_rect_fit_center()`, `ui_widget_render_preview()`, `ui_widget_render_checkbox()`). |
| [`ui/ui_overlay.h`](ui/ui_overlay.h) / [`.c`](ui/ui_overlay.c) | Layered popup/modal stack (`ui_overlay_popup` vs. `ui_overlay_modal` with dimmed backdrop, outside-click dismissal, `Escape` handling, and panel blocking), `ui_overlay_count()` / `at()`, `ui_overlay_event()` / `render()`, and `ui_rect_clamp_popup()`. |
| [`ui/ui_clipboard.h`](ui/ui_clipboard.h) / [`.c`](ui/ui_clipboard.c) | Growable `struct strbuf` clipboard bridged to OS clipboard via `engine_clipboard_{get,set}` when GL is active, plus optional `ui_set_log_fn()` copy-notification callback (`ui_log_fn`). |
| [`ui/ui_scroll.h`](ui/ui_scroll.h) / [`.c`](ui/ui_scroll.c) | 2D pixel-offset scroll container (`ui_scroll_vert`, `ui_scroll_hori`, `ui_scroll_both`, `ui_scroll_track_w()`, `ui_scroll_drag_row()`) with wheel accumulation, slim auto-hiding scrollbars, drag-and-drop row hit-testing, and drag scrubbing. |
| [`ui/ui_layout.h`](ui/ui_layout.h) / [`.c`](ui/ui_layout.c), [`ui/ui_layout_solve.c`](ui/ui_layout_solve.c) | Retained 2-pass measure/arrange `ui_layout_tree` with composable sublayouts (`ui_node_subtree`, `ui_layout_set_sublayout()`, `ui_layout_tree_detach()`), slab-backed ID prefix/sub-ID interning (`slabs.id`, `slabs.mount`), flex/clamp sizing (`ui_fit`, `ui_px`, `ui_grow`, `ui_pct`), `ui_node_*` helpers (`visible`, `set_w`, `set_h`, `set_gap`, `parent_kind`, `rect`, strict-ancestor scroll clipping in `ui_node_clip_rect()`), and tree walkers (`ui_layout_find_id_node()`, `ui_layout_find_id()`, `ui_layout_list_ids()`, `ui_layout_visit_sections()`, `ui_layout_elem_rect()` with `<color_id>.swatch`/`.popover`, `ui_layout_hover_tooltip()`, `ui_layout_event()`, `ui_layout_scroll_event()`, `ui_layout_render()`, `ui_layout_free_widgets()`, `ui_layout_focus_cycle()`). |
| [`ui/ui_builder.h`](ui/ui_builder.h) / [`.c`](ui/ui_builder.c) | Declarative layout builder DSL (`ui_layout_build`, `ui_layout_build_tree`, `ui_layout_rebuild`, `ui_col`, `ui_row`, `ui_grid`, `ui_form`, `ui_section`, `ui_sublayout`, `ui_item`, `ui_field`, `ui_text`, `ui_help`, `ui_header`, `ui_rule`, `ui_rect_slot`, `ui_spacer`) with `locus_cleanup` unwinding, container `.id_prefix` composition, tree-owned leaf allocation/free, and subtree detach helpers. |
| [`ui/ui_tooltip.h`](ui/ui_tooltip.h) / [`.c`](ui/ui_tooltip.c) | Hover tooltip singleton (`ui_tooltip_init` / `close`, `set` / `set_help` / `set_cmd` / `unset` / `set_delay` / `active` / `visible` / `rect` / `str` / `wrapped_str` / `render`) with a `1 s` mouse-idle delay (`ui_tooltip_delay_default`, or `150 ms` `ui_tooltip_delay_help` for help icons, reset on cursor move, target/text change, or pre-consumption `ev_had_activity()` input via `engine_wake_at()`), command shortcut resolution via `ui_cmd_shortcut()`, UTF-8 word wrapping at `ui_tooltip_max_w = 280`, `font_measure()` sizing, and `engine_area()` clamping. |
| [`ui/ui_panel.h`](ui/ui_panel.h) / [`.c`](ui/ui_panel.c) | Chromeless bars (`ui_panel_alloc_menu`), docked panels (`ui_panel_alloc_title`), and movable framed windows (`ui_panel_alloc_framed`) owning a `ui_layout_tree` and optional `ui_scope_t scope` (`ui_panel_set_scope()`), `ui_panel_content_rect(panel, area)` chrome calculation, titlebar drag-move (`movable`), optional 4-edge anchored resizing (`ui_panel_set_resizable()` with `enum ui_panel_edge` bitmask and min/max clamping), `occluded` flag suppressing hover/close/resize/press/tooltips under floating chrome views, automatic `Tab`/`Shift+Tab` focus cycling in `ui_panel_event()`, `ui_panel_elem()`/`list_ids()`, automatic menu/color popup teardown on `ui_panel_hide()`/`free()`, and `ui_panel_free()`. |
| [`ui/ui_focus.h`](ui/ui_focus.h) / [`.c`](ui/ui_focus.c) | Per-panel and standalone widget focus tracker (`ui_focus_init`/`close`/`reset`, `cycle`, `acquire`/`clear`/`forget`, `struct ui_focus_saved` + `ui_focus_save()`/`restore()`, `is_text_input`, `wants_key`, active `panel` tracking). |
| [`ui/ui_style.h`](ui/ui_style.h) / [`.c`](ui/ui_style.c) | Global dark drafting-table theme singleton `ui_st` ([`docs/visual.md`](../docs/visual.md)): flat semantic color groups (`bg`, `border`, `fg`, `accent`, `select`, `primary`, `pick`, `status`, `danger`), IBM Plex Sans/Mono `font` roles, `constexpr` DIP metrics/radii/gaps/pads (`ui_gap_sm`, `ui_icon_sm`, `ui_ctrl_h`, `ui_rail_w = 38`, `ui_rail_btn_sz = 28`, `ui_radius_ctrl`, `ui_pad_panel`, etc.), and all widget/chrome style structs & presets (`button.rail`, `label.pick`, `panel.docked` / `panel.docked_pick`, `tile_grid.{base,pick}`) initialized by `ui_style_init()`. |
| [`ui/ui_label.h`](ui/ui_label.h) / [`.c`](ui/ui_label.c) | Text + optional icon label (`base`, `bold`, `small`, `header`, `muted`, `mono`, `mono_sm`, `caption`, `pick`, `ok`, `warn`, `error`). |
| [`ui/ui_help.h`](ui/ui_help.h) / [`.c`](ui/ui_help.c) | Quiet `16×16` `?` help icon (`icon_help` at `13px`, `tabbable = false`, `help_tooltip = true`, muted/accent hover/disabled tinting). |
| [`ui/ui_link.h`](ui/ui_link.h) / [`.c`](ui/ui_link.c) | Inline text hyperlink widget (`ui_link(...)`) with idle/hover/pressed/disabled states. |
| [`ui/ui_button.h`](ui/ui_button.h) / [`.c`](ui/ui_button.c) | Clickable and toggleable button (`ui_btn_base`, `primary`, `ghost`, `danger`, `toolbar`, `rail`) with icon/active-icon support, optional `.badge_cmd` single-key corner shortcut badge, and `Return`/`Space` activation when focused. |
| [`ui/ui_input.h`](ui/ui_input.h) / [`.c`](ui/ui_input.c) | Single-line editable text box (`ui_input(...)`, `ui_input_poll()` returning `enum ui_input_ev` flags `changed \| submitted \| blurred \| cancelled`, focus-safe `ui_input_sync()`/`_cstr()`/`syncf()`, `ui_input_set`/`set_end`/`set_str`/`set_end_str`/`setf`/`str`/`set_suffix`, optional right-aligned muted `.suffix` unit tag, mono mode, UTF-8 `ev_text`, pixel `scroll_x`, caret & selection, `Ctrl+A`/`C`/`V`/`X`, `Escape` cancel when no overlay is active, typed numeric getters `ui_input_get_{i64,i32,u64,u32,hex,f64,f32}`). |
| [`ui/ui_tabs.h`](ui/ui_tabs.h) / [`.c`](ui/ui_tabs.c) | Horizontally scrollable tab bar with active accent underline and optional per-tab close button (`ui_tabs_tab_rect()`). |
| [`ui/ui_list.h`](ui/ui_list.h) / [`.c`](ui/ui_list.c) | Vertically scrollable selectable row list keyed by non-zero `uint64_t` IDs with `ui_list_rebuild(list, sel_id, keep_scroll)` scroll/selection guard, left/right icons (`ui_list_set_icon()` / `ui_list_set_icon_right()` in-place updates without altering scroll, optional `hover_icon_right`, `ui_list_icon_right_id()`, `ui_list_context_id()`, `ui_list_sync_scroll()`), disabled rows, click detection (`ui_list_clicked()`), double-click / `Return` / `Space` activation (`ui_list_activated()`), and optional row drag-and-drop reordering (`.draggable`, `ui_list_dropped()`). |
| [`ui/ui_table.h`](ui/ui_table.h) / [`.c`](ui/ui_table.c), [`ui/ui_table_render.c`](ui/ui_table_render.c) | Vertically scrollable multi-column table (`ui_table(...)`, up to `ui_table_col_cap = 8` columns) with `ui_len` column sizing, left/right alignment, mono numeric columns, inline `.checkbox` toggle columns (`ui_table_checked`/`set_checked`/`toggled`, `Space` toggle) with per-column header/cell `.tooltip`, clickable sortable headers (`ui_table_sort_col`/`dir`/`changed`, `ui_table_header_rect`/`cell_rect`), keyboard nav, and double-click `ui_table_activated()`. |
| [`ui/ui_tree.h`](ui/ui_tree.h) / [`.c`](ui/ui_tree.c), [`ui/ui_tree_view.c`](ui/ui_tree_view.c) | Collapsible hierarchy widget (`ui_tree_rebuild(tree, sel_id, keep_scroll)` scroll/selection guard, `ui_tree_add_opts` left/right icons, optional `.badge` + `.badge_tint` status icon left of `icon_right`, or `16×16` `ui_tree_thumb` previews via `ui_widget_render_preview()`, optional `.icon_clickable` / `.icon_muted` with `ui_tree_icon_id()`, optional right-aligned muted mono `.meta`, `hset` open state, `.multi_select` highlight via `ui_tree_set_multi()` / `node->selected` / `ui_tree_collect_range()`, opt-in `.draggable` row drag-and-drop with `ui_tree_dropped()` & `before`/`into`/`after` drop indicators, `ui_tree_clicked()` / `ui_tree_click_mods()`, and double-click `ui_tree_activated()`; events & rendering in `ui_tree_view.c`). |
| [`ui/ui_tile_grid.h`](ui/ui_tile_grid.h) / [`.c`](ui/ui_tile_grid.c) | Virtualized responsive thumbnail grid (`ui_tile_grid(...)`, `ui_tile_grid_set_wide()` full-width 1-col strip mode with `max(tile_size / 2, 32)` preview height and footer-aligned badges/tag, `struct ui_tile_grid_ops { tile_at, index_of, render_preview }`, `ui_tile_grid_style`) rendering only visible rows, optional transparency checkerboards, custom preview hooks (3-layer bg/body/overlay), icon placeholders, up to `ui_tile_badge_cap = 3` badges, `ui_tile.picked` multi-pick highlight alongside `grid->selected`, optional `ui_tile.tag` pill (e.g. `"Current"`), top-edge `load_progress` bar, keyboard/mouse selection, `ui_tile_grid_clicked()`, `ui_tile_grid_context_id()`, and `ui_tile_grid_hovered()`. |
| [`ui/ui_checkbox.h`](ui/ui_checkbox.h) / [`.c`](ui/ui_checkbox.c) | Toggleable `14x14` check box + label (`ui_checkbox(...)`, `icon_check`, keyboard focus/activation). |
| [`ui/ui_sep.h`](ui/ui_sep.h) / [`.c`](ui/ui_sep.c) | `1px` hairline divider (`ui_sep_auto`, `ui_sep_hori`, `ui_sep_vert`) with optional `.inset`, cross-axis `.pad`, and `ui_sep_section(...)` (`ui_st.sep.section_pad`) for uniform tool/drawer panel section breaks. |
| [`ui/ui_section.h`](ui/ui_section.h) / [`.c`](ui/ui_section.c) | Collapsible section header (`ui_section_w(...)` + `ui_section(&sec, ...) { ... }` layout DSL block, `ui_section_open()` / `ui_section_default_open()` / `ui_section_set_open()`, `ui_section_set_active()` accent state, `ui_section_from_widget()`) that toggles `sec.content` visibility. |
| [`ui/ui_progress.h`](ui/ui_progress.h) / [`.c`](ui/ui_progress.c) | Determinate `[0, 1]` and oscillating `indeterminate` progress bar (`engine_wake_at()` driven animation). |
| [`ui/ui_splitter.h`](ui/ui_splitter.h) / [`.c`](ui/ui_splitter.c) | Draggable horizontal (`ui_dir_row`) or vertical (`ui_dir_col`) pane divider updating a `unit *target` with clamping, cursor feedback, and double-click reset. |
| [`ui/ui_slider.h`](ui/ui_slider.h) / [`.c`](ui/ui_slider.c) | Bounded fill-bar or unbounded drag numeric scrubber (`ui_slider_poll()` returning `enum ui_slider_ev` `changed \| done` with `pending_done` on deactivate, optional `.log = true` logarithmic positive-range mapping, saturating typed readers `ui_slider_{i64,i32,u64,u32,f64,f32}`, `Shift` 0.1x precision, `Ctrl` step snap, Left/Right stepping, click/double-click inline `ui_input` editing). |
| [`ui/ui_menu.h`](ui/ui_menu.h) / [`.c`](ui/ui_menu.c), [`ui/ui_menu_render.c`](ui/ui_menu_render.c), [`ui/ui_menu_event.c`](ui/ui_menu_event.c) | Overlay context and anchored menus (`ui_menu_begin`, `ui_menu_begin_anchored`, `ui_menu_owner_panel()`, `ui_menu_set_searchable`, `ui_menu_cmd`, `ui_menu_open`, `ui_menu_poll`, nested `ui_menu_sub_begin`/`ui_menu_sub_begin_str`/`end` up to `ui_menu_depth_cap = 4`) with optional inline substring search header (auto-focused on open, `"No matches"` empty state, focus save/restore), height-clamped vertical `ui_scroll` viewports (auto-scrolling checked items on open), `.text` / non-NUL `struct str` `.str` item text, icons, `.tooltip`/`.tooltip_str` hover tooltips, `ui_shortcut` hints, check/radio/disabled/danger items, and mouse/wheel/keyboard navigation (`Up`/`Down`/`PageUp`/`PageDown`/`Home`/`End`). |
| [`ui/ui_dropdown.h`](ui/ui_dropdown.h) / [`.c`](ui/ui_dropdown.c) | Combo-box trigger (`ui_dropdown(...)`) opening a panel-owned anchored `ui_menu` popup with optional `.searchable` substring filter, static or dynamic items (`.text` or non-NUL `struct str` `.str`), icons, and keyboard selection. |
| [`ui/ui_color.h`](ui/ui_color.h) / [`.c`](ui/ui_color.c), [`ui/ui_color_pop.c`](ui/ui_color_pop.c) | Color swatch (`ui_color_swatch_rect()`) + optional inline hex `ui_input` opening an overlay HSV SV-square/hue/alpha picker (`ui_color_poll()` returning `enum ui_color_ev` `changed \| done` across popover edits, `ui_color_is_open_for_panel()`, `ui_color_close_popup()`, `ui_color_close_for_panel()`) with RGBA sliders, built-in `ui_color_palette` presets (`ui_color_palette_generic`, `ui_color_palette_light`, `ui_color_palette_get()`, dynamic `ui_color_set_palette()`) or custom `.presets`, and recent swatch history. |
| [`ui/ui_modal.h`](ui/ui_modal.h) / [`.c`](ui/ui_modal.c) | Reusable modal shell (`struct ui_modal`, `struct ui_modal_ops { event, dismiss }`, `ui_modal_elem()` with `"modal"` alias, `ui_modal_list_ids()` delegating to `ui_panel_elem()`/`list_ids()`, and `ui_modal_recenter()`) opening centered on `ui_overlay_modal` with backdrop scrim, movable titlebar, optional `resizable` 4-edge resize, `closable` / `Escape` handling, shared `ui_focus_save()`/`restore()` focus trap, and post-event layout scrolling. |
| [`ui/ui_dialog.h`](ui/ui_dialog.h) / [`.c`](ui/ui_dialog.c) | Heap-allocated message + button-bar modal dialog built on `ui_modal` (`ui_dialog_alloc`, `ui_dialog_alloc_confirm`, `ui_dialog_alloc_danger`, `ui_dialog_alloc_alert`, up to `ui_dialog_btn_cap = 3` buttons, `Return` submit, and `ui_dialog_btn_rect()`). |
| [`ui/ui_file_dialog.h`](ui/ui_file_dialog.h) / [`.c`](ui/ui_file_dialog.c), [`ui/ui_file_preview.c`](ui/ui_file_preview.c), [`ui/ui_file_dialog_event.c`](ui/ui_file_dialog_event.c) | Heap-allocated modal file/folder chooser built on `ui_modal` (`ui_file_dialog_alloc`, `ui_file_open`, `ui_file_save`, `ui_file_folder`) with Places sidebar, splitter, sortable `ui_table` (`Name` / `Size` / `Modified`, directories-first), `;`-separated multi-extension filters, hidden toggle, inline folder creation, `ui_dialog` overwrite confirmation, optional right-hand thumbnail/metadata preview pane (`show_preview`, `ui_file_preview_ops` custom hook with built-in `.png`/`.webp`/`.jpg`/`.jpeg` fallback), and `ui_file_dialog_elem()` / `ui_file_dialog_elem_prefixed()` / `ui_file_dialog_list_ids()` (including `files.col.<n>` and `preview`). |

## Core Mental Model

1. **Retained state & retained layout tree**: Views construct widgets once via
   compound-literal macros (`ui_button(...)`, `ui_slider(...)`, etc.) after
   `ui_style_init()`, assemble them inside `ui_layout_build(panel) { ... }`, and
   let `ui_panel_free(panel)` (or `ui_layout_free_widgets()`) tear down all
   tree-owned widgets and `ui_scroll` containers automatically. Standalone
   widgets outside a layout tree (`ui_modal`, `ui_dialog`, `ui_file_dialog`) are freed
   explicitly.
2. **Two-pass frame contract**:
   - **Overlay & event pass**: `ui_overlay_event()` runs the topmost overlay
     first (dismissing popups on outside click/`Escape` and blocking lower
     panels during modals). Panel views run `ui_panel_event()` (which also
     auto-dispatches structural `ops->event` items like `ui_section`) ->
     widget `ui_<w>_event()` -> `ui_panel_event_consume()` (which auto-runs
     post-order `ui_scroll_event()` on layout `.scroll` containers so inner
     `ui_list`/`ui_tree` widgets get wheel events first). Interactive controls
     check `ui_widget_active()`, `ui_widget_hover()`, and `ui_capture_*`
     against previous-frame `w.r` rects.
   - **Layout solve & render pass**: `ui_panel_render()` / `ui_layout_render()`
     re-solves (`ui_layout_solve()`) only when `tree->dirty` or `area` changed,
     populates every visible widget's `w.r`, and traverses the node tree to
     render widgets and scrollbars. `ui_overlay_render()` draws active popups
     and modals above panels, followed by `ui_tooltip_render()`.
3. **Focus, capture, scopes & shortcuts**:
   - `ui_panel_event()` delegates `Tab`/`Shift+Tab` to `ui_layout_focus_cycle()`
     (skipping hidden nodes, disabled widgets, and non-`tabbable`
     labels/separators/progress bars).
   - Active drags hold `ui_capture_set()` so pointer motion tracks outside
     widget bounds until button release.
   - `ui_shortcut_norm()` / `ui_shortcut_match()` / `ui_shortcut_fmt()` /
     `ui_shortcut_parse()` canonicalize (`Shift+/` -> `?`), match, format, and
     parse `Ctrl+` / `Alt+` / `Shift+` + key combos uniformly across panels and
     menus.
   - `ui_scope` and `ui_cmd` provide hierarchical scope stacks (`global <
     canvas < mode < submode < focused panel->scope`), single-winner
     `ui_cmd_dispatch()`, direct widget/menu/tooltip polling (`ui_cmd_poll()`,
     `ui_cmd_poll_scope()`, `ui_cmd_shortcut()`), runtime remapping, and
     conflict detection.
4. **`ui_str` ownership**:
   - `ui_str_c("literal")` / `ui_str_s(str)` (`owned == false`, `cols == 0`):
     Zero-allocation borrow measured with `font_measure(font, str)`.
   - `ui_str_v(cols)` / `ui_str_buf_new(cap)` (`owned == true`): Preallocated
     `struct strbuf`; `cols > 0` fixes width to `cols * font_metrics(font).mono_w`
     for jitter-free dynamic counters.
   - `ui_set(&elem)` promotes to owned `struct strbuf` on first write and
     marks `ui_widget_dirty()`; `ui_str_free()` releases owned buffers.

## Layout Guide (`ui_layout`)

Layouts are **retained** trees built once (typically in `chrome_<view>_init()` /
`panels_<view>_init()`) and re-solved lazily whenever `tree->dirty` or the target
`area` changes.

### 1. Building a Tree

```c
ui_layout_build(panel) {                        // or ui_layout_build_tree(&tree)
    ui_col(.gap = ui_gap_md, .h = ui_grow(1)) {
        ui_row(.gap = ui_gap_sm, .align = ui_align_center) {
            ui_item(&v->title);
            ui_spacer();
            ui_item(&v->close_btn);
        }

        ui_grid(2, .gap = ui_gap_md, .cols = { ui_fit(), ui_grow(1) },
                .align = ui_align_center) {
            ui_item(&v->lbl_radius);   ui_item(&v->sl_radius, .w = ui_grow(1));
            ui_item(&v->lbl_opacity);  ui_item(&v->sl_opacity, .w = ui_grow(1));
            ui_item(&v->full_row, .col_span = 2, .w = ui_grow(1));
        }

        ui_section(&v->sec_adv, .gap = ui_gap_sm) {
            ui_item(&v->cb_shadows);
        }
    }
}
```

### 2. Containers & Leaves

- **Containers**:
  - `ui_col(...)` — vertical stack; children flow top-to-bottom.
  - `ui_row(...)` — horizontal stack; children flow left-to-right.
  - `ui_grid(ncols, ...)` — auto-wrapping grid (`1..8` columns, `ui_grid_max_cols`).
    Specify per-column track lengths with `.cols = { ui_fit(), ui_grow(1) }`,
    horizontal/vertical spacing with `.gap` / `.gap_y` (defaults to `.gap`),
    and multi-column items with `.col_span = k` (clamped to `1..ncols`; if an
    item doesn't fit in the remaining columns of the current row, the partial
    row ends and the item starts at column 0 of the next row).
  - `ui_section(&sec, ...)` — emits the clickable `ui_section` header (paired
    with a trailing `ui_help` icon in a `ui_row` when `.help` is non-empty) plus
    a child `ui_col` bound to `sec.content` (dispatched automatically by
    `ui_panel_event()` via `ops->event`).
  - `ui_form(lbl_w, ...)` — 2-column `ui_grid` (`{ lbl_w, ui_grow(1) }`,
    `ui_gap_sm`, `ui_align_center`) accepting `unit` or `struct ui_len` for `lbl_w`.
- **Box options (`struct ui_box_opts`)**:
  - `.w`, `.h` — container size (`struct ui_len`, default `ui_fit()`).
  - `.gap`, `.gap_y` — spacing between visible children in `[px]`.
  - `.pad` — inner padding `make_dim(pad_x, pad_y)` in `[px]`.
  - `.bg`, `.border`, `.radius` — optional container surface fill, `1px` border,
    and corner radius (rendered behind children on its own layer).
  - `.align` — cross-axis alignment for children: `ui_align_start` (default),
    `ui_align_center`, `ui_align_end`, `ui_align_stretch`.
  - `.hidden = true` — starts hidden (collapsed to `0` size; skipped during
    layout, rendering, hit-testing, and `Tab` focus cycling).
  - `.handle = &node` — captures the `ui_node` handle for later
    `ui_node_visible()`, `ui_node_rect()`, or `ui_layout_rebuild()`.
  - `.scroll = &sc` — attaches a `struct ui_scroll` viewport + scrollbar to the
    container (clips children, renders scrollbars, and dispatches
    `ui_scroll_event()` automatically in post-order during
    `ui_panel_event_consume()` / `ui_modal` event passes).
  - `.id_prefix` — composes a slab-interned prefix across nested containers and
    `ui_layout_rebuild()` onto child `w->id` entries (`n->local.id` /
    `n->mounted.id`, plus `.swatch` and `.popover` for `ui_color`).
- **Leaves**:
  - `ui_item(&widget, ...)` — binds any `ui_*` widget (`.w`, `.h`, `.align`,
    `.col_span`). Sets `w.tree`, `w.panel`, and `w.node`.
  - `ui_text(s, ...)`, `ui_help(s, ...)`, `ui_header(s, ...)` — allocates a
    tree-owned static `ui_label` or `ui_help` (`ui_header` sets
    `.variant = ui_label_header`).
  - `ui_rule(...)` — allocates a tree-owned `ui_sep_section` (`.w = ui_grow(1)`)
    or vertical `ui_sep` (`.h = ui_grow(1)` when `.orient = ui_sep_vert`).
  - `ui_field(lbl, &widget, ...)` — emits a tree-owned `.variant = ui_label_small`
    label and `ui_item(&widget, ...)` (defaulting `.w = ui_grow(1)`), or wraps the
    control and a trailing `ui_help` icon in a compact `ui_row` when `.help` is
    non-empty.
  - `ui_rect_slot(&rect, ...)` — reserves space and writes the solved `struct rect`
    into `*rect` each solve (useful for custom canvases/previews).
  - `ui_spacer()` — flexible empty gap (`ui_grow(1)` on both axes).

### 3. Length Units (`struct ui_len`)

- `ui_fit()` *(default)* — use intrinsic `measure()` size.
- `ui_px(n)` — fixed pixel size.
- `ui_grow(weight)` — share remaining main-axis space proportionally after
  fixed/fit tracks are placed (pixel remainder absorbed cleanly).
- `ui_pct(frac)` — fraction `[0..1]` of the parent's available inner axis.
- `ui_len_clamp(len, min, max)` — apply min/max pixel bounds (`0` = unbounded)
  to any track; clamped grow tracks lock iteratively before redistributing.

### 4. Dynamic Updates & Subtree Rebuilds

- **Show/hide nodes** (tabs, conditional rows, sections): save `.handle = &node`
  and call `ui_node_visible(tree, node, visible)`. Hiding automatically
  deactivates popovers/edits and releases focus/capture inside the subtree.
- **Resize a pane** (e.g. from `ui_splitter`): call
  `ui_node_set_w(tree, node, ui_px(w))` or `ui_node_set_h(tree, node, ui_px(h))`
  (both mark `tree->dirty` automatically).
- **Replace dynamic children**: call `ui_layout_rebuild(tree, node) { ... }` to
  detach `node`'s old children and populate new ones in place (inheriting any
  ancestor `.id_prefix` and freeing tree-owned `ui_text`/`ui_header`/`ui_rule`/`ui_field`
  leaves automatically; caller-owned heap widgets must still be freed explicitly).

### 5. Builder Rules & Ownership

- **Single active build**: `ui_layout_build*` uses a module-private builder
  pointer so large layouts can be split into helper functions without threading
  a handle, and enforces `assert(!ui_builder_cur)` (do not nest one
  `ui_layout_build` inside another).
- **Early exit safe**: `ui_layout_build*`, `ui_col`, `ui_row`, `ui_grid`, and
  `ui_section` all unwind via `locus_cleanup`, so `break`, `continue`, or
  `return` inside a build block cleanly pops open containers, restores
  `ui_builder_cur`, and marks the tree dirty.
- **Widget teardown**: `ui_panel_free(panel)` runs `ui_layout_free_widgets()`
  on all widgets and `ui_scroll` containers currently attached to the tree.
- **Composable sublayouts (`ui_sublayout`)**: Reusable components can own a
  standalone `struct ui_layout_tree`, build it once via
  `ui_layout_build_tree(&sub)`, mount it into a parent tree with
  `ui_sublayout(&sub, .id_prefix = "...", .handle = &slot)` (or swap it via
  `ui_layout_set_sublayout()`), and free its widgets independently via
  `ui_layout_free_widgets(&sub); ui_layout_tree_free(&sub);`. Unmounting or
  freeing the host detaches the sublayout without freeing the child's widgets,
  and freeing a mounted sublayout cleanly detaches itself from its host. Dirty,
  visibility, scroll-clip, panel-binding, focus, and `.id_prefix` propagation
  all cross sublayout boundaries automatically (one active host mount per
  `ui_layout_tree` instance at a time).

## Gotchas & Invariants

- **Do not hardcode colors in `src/chrome/`**: Reference `ui_st` semantic tokens
  and widget presets (`docs/visual.md`); keep all theme edits in
  [`ui/ui_style.c`](ui/ui_style.c).
- **Widget header invariant**: Every widget embeds `struct ui_widget w` at
  offset `0` (checked with `static_assert` and `ui_widget_magic`).
- **`ui_panel_render()` layer contract**: `ui_panel_render()` pushes 3 layers
  and pops them on return after calling `ui_layout_render(&panel->layout,
  panel->content)` for tree-based panels; custom `fn.render()` views draw
  relative to `inner = ui_panel_content_rect(panel, area)` after `ui_panel_render()`.
- **Non-zero user IDs**: `ui_list`, `ui_table`, `ui_tree`, `ui_tile_grid`, `ui_tabs`,
  `ui_dropdown`, and `ui_menu` reserve `0` as "nothing selected / no event".
- **Init order**: Initialize `engine` (or `engine_test_init()`) before
  `ui_init()` (`ui_style_init()`, `ui_scope_init()`, `ui_cmd_init()`,
  `ui_focus_init()`, `ui_clipboard_init()`, `ui_tooltip_init()`,
  `ui_overlay_init()`, `ui_capture_init()`, `ui_menu_init()`, `ui_color_init()`)
  before calling any `ui_<widget>(...)` constructor.
