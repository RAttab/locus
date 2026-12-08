# Module: `ui`

Retained-state widget toolkit with a retained declarative layout tree,
overlay stack, and dark drafting-table aesthetic ([`docs/visual.md`](../docs/visual.md))
built directly on `engine`'s batched renderer and input queue.

## Files

| File(s) | Role |
| :--- | :--- |
| [`ui.h`](ui.h), [`ui.c`](ui.c) | Umbrella header and unity TU `#include`-ing all `ui/*.c` files in topological order. |
| [`ui/types.h`](ui/types.h) | Forward declarations (`ui_style`, `ui_panel`, `ui_layout_tree`, `ui_widget`, `ui_overlay`, `ui_scroll`, `ui_section`), `enum ui_align`, `enum ui_dir`, `struct ui_shortcut`, and `ui_set()` / `ui_set_nil()` macros. |
| [`ui/ui_str.h`](ui/ui_str.h) / [`.c`](ui/ui_str.c) | Tagged UI string (`bool owned`, `uint16_t cols`, borrowed `struct str view` vs. owned `struct strbuf buf`), `ui_str_buf_new()`, and `ui_str_dim()` sizing. |
| [`ui/ui_widget.h`](ui/ui_widget.h) / [`.c`](ui/ui_widget.c) | `struct ui_widget` (`ui_widget_magic` at offset 0, `visible`, `disabled`, `tabbable`, `pressed`, `ops`, `id`, `tooltip`, `size`, resolved `r`, `panel`, `tree`, `node_ix`, intrusive `focus` links), widget helpers, `ui_capture_*` pointer capture, and `ui_shortcut_match()` / `ui_shortcut_fmt()`. |
| [`ui/ui_overlay.h`](ui/ui_overlay.h) / [`.c`](ui/ui_overlay.c) | Layered popup/modal stack (`ui_overlay_popup` vs. `ui_overlay_modal` with dimmed backdrop, outside-click dismissal, `Escape` handling, and panel blocking), `ui_overlay_event()` / `render()`, and `ui_rect_clamp_popup()`. |
| [`ui/ui_clipboard.h`](ui/ui_clipboard.h) / [`.c`](ui/ui_clipboard.c) | Growable `struct strbuf` clipboard bridged to OS clipboard via `engine_clipboard_{get,set}` when GL is active. |
| [`ui/ui_scroll.h`](ui/ui_scroll.h) / [`.c`](ui/ui_scroll.c) | 2D pixel-offset scroll container (`ui_scroll_vert`, `ui_scroll_hori`, `ui_scroll_both`) with wheel accumulation, slim auto-hiding scrollbars, and drag scrubbing. |
| [`ui/ui_layout.h`](ui/ui_layout.h) / [`.c`](ui/ui_layout.c), [`ui/ui_layout_solve.c`](ui/ui_layout_solve.c) | Retained 2-pass measure/arrange `ui_layout_tree` and declarative DSL (`ui_layout_build`, `ui_col`, `ui_row`, `ui_grid`, `ui_section`, `ui_item`, `ui_rect_slot`, `ui_spacer`), flex/clamp sizing (`ui_fit`, `ui_px`, `ui_grow`, `ui_pct`), `ui_block_visible()`, `ui_layout_find_id()`, `ui_layout_elem_rect()`, `ui_layout_hover_tooltip()`, `ui_layout_free_widgets()`, and `ui_layout_focus_cycle()`. |
| [`ui/ui_tooltip.h`](ui/ui_tooltip.h) / [`.c`](ui/ui_tooltip.c) | Hover tooltip singleton (`ui_tooltip_init` / `close`, `set` / `unset` / `render`) sized via `font_measure()` and clamped inside `engine_area()`. |
| [`ui/ui_panel.h`](ui/ui_panel.h) / [`.c`](ui/ui_panel.c) | Chromeless bars (`ui_panel_alloc_menu`), docked panels (`ui_panel_alloc_title`), and framed windows (`ui_panel_alloc_framed`) owning a `ui_layout_tree`, automatic `Tab`/`Shift+Tab` focus cycling in `ui_panel_event()`, and `ui_panel_free()`. |
| [`ui/ui_focus.h`](ui/ui_focus.h) / [`.c`](ui/ui_focus.c) | Per-panel focus tracker (`ui_focus_init`/`close`/`reset`, `register`/`unregister`, `cycle`, `acquire`/`release`/`forget`, active `panel` tracking). |
| [`ui/ui_style.h`](ui/ui_style.h) / [`.c`](ui/ui_style.c) | Global dark drafting-table theme singleton `ui_st` ([`docs/visual.md`](../docs/visual.md)): semantic `rgba` palette, IBM Plex Sans/Mono `font` roles, `metric`/`radius`/`gap`/`pad` tokens, and per-widget style presets initialized by `ui_style_init()`. |
| [`ui/ui_label.h`](ui/ui_label.h) / [`.c`](ui/ui_label.c) | Text + optional icon label (`base`, `bold`, `small`, `header`, `muted`, `mono`, `mono_sm`, `caption`, `ok`, `warn`, `error`) + `ui_values` enum-to-colored-string lookup. |
| [`ui/ui_link.h`](ui/ui_link.h) / [`.c`](ui/ui_link.c) | Inline text hyperlink widget (`ui_link(...)`) with idle/hover/pressed/disabled states. |
| [`ui/ui_button.h`](ui/ui_button.h) / [`.c`](ui/ui_button.c) | Clickable and toggleable button (`ui_btn_base`, `primary`, `ghost`, `danger`, `toolbar`) with icon/active-icon support and `Return`/`Space` activation when focused. |
| [`ui/ui_input.h`](ui/ui_input.h) / [`.c`](ui/ui_input.c) | Single-line editable text box (`ui_input(...)`, `ui_input_set_panel`, mono mode, UTF-8 `ev_text`, pixel `scroll_x`, caret, `Ctrl+C`/`V`/`X`, numeric parsers). |
| [`ui/ui_tabs.h`](ui/ui_tabs.h) / [`.c`](ui/ui_tabs.c) | Horizontally scrollable tab bar with active accent underline and optional per-tab close button (`ui_tabs_tab_rect()`). |
| [`ui/ui_list.h`](ui/ui_list.h) / [`.c`](ui/ui_list.c) | Vertically scrollable selectable row list keyed by non-zero `uint64_t` IDs with left/right icons, disabled rows, and double-click `ui_list_activated()`. |
| [`ui/ui_tree.h`](ui/ui_tree.h) / [`.c`](ui/ui_tree.c) | Collapsible hierarchy widget (`ui_tree_add_opts` left/right icons, `hset` open state, double-click `ui_tree_activated()`). |
| [`ui/ui_checkbox.h`](ui/ui_checkbox.h) / [`.c`](ui/ui_checkbox.c) | Toggleable `14x14` check box + label (`ui_checkbox(...)`, `icon_check`, keyboard focus/activation). |
| [`ui/ui_sep.h`](ui/ui_sep.h) / [`.c`](ui/ui_sep.c) | `1px` hairline divider (`ui_sep_auto`, `ui_sep_hori`, `ui_sep_vert`) with optional inset. |
| [`ui/ui_section.h`](ui/ui_section.h) / [`.c`](ui/ui_section.c) | Collapsible section header (`ui_section_w(...)` + `ui_section(&sec, ...) { ... }` layout DSL block) that toggles `sec.content` visibility. |
| [`ui/ui_progress.h`](ui/ui_progress.h) / [`.c`](ui/ui_progress.c) | Determinate `[0, 1]` and oscillating `indeterminate` progress bar (`engine_wake_at()` driven animation). |
| [`ui/ui_splitter.h`](ui/ui_splitter.h) / [`.c`](ui/ui_splitter.c) | Draggable horizontal (`ui_dir_row`) or vertical (`ui_dir_col`) pane divider updating a `unit *target` with clamping, cursor feedback, and double-click reset. |
| [`ui/ui_slider.h`](ui/ui_slider.h) / [`.c`](ui/ui_slider.c) | Bounded fill-bar or unbounded drag numeric scrubber (`Shift` 0.1x precision, `Ctrl` step snap, Left/Right stepping, click/double-click inline `ui_input` editing). |
| [`ui/ui_menu.h`](ui/ui_menu.h) / [`.c`](ui/ui_menu.c) | Overlay context and anchored menus (`ui_context_menu_begin`, `ui_menu_begin_anchored`, nested `ui_menu_sub_begin`/`end` up to `ui_menu_depth_cap = 4`) with icons, `ui_shortcut` hints, check/radio/disabled/danger items, and keyboard navigation. |
| [`ui/ui_dropdown.h`](ui/ui_dropdown.h) / [`.c`](ui/ui_dropdown.c) | Combo-box trigger (`ui_dropdown(...)`) opening an anchored `ui_menu` popup with static or dynamic items, icons, and keyboard selection. |
| [`ui/ui_color.h`](ui/ui_color.h) / [`.c`](ui/ui_color.c), [`ui/ui_color_pop.c`](ui/ui_color_pop.c) | Color swatch (`ui_color_swatch_rect()`) + optional inline hex `ui_input` opening an overlay HSV SV-square/hue/alpha picker with RGBA sliders, custom presets, and recent swatch history. |
| [`ui/ui_modal.h`](ui/ui_modal.h) / [`.c`](ui/ui_modal.c) | Centered framed dialog (`ui_modal_confirm`, `ui_modal_alert`, or `custom_body`) pushed onto `ui_overlay_modal` with backdrop scrim, focus save/trap/restore, and `Return`/`Escape` handling. |
| [`ui/ui_file_dialog.h`](ui/ui_file_dialog.h) / [`.c`](ui/ui_file_dialog.c), [`ui/ui_file_dialog_fs.c`](ui/ui_file_dialog_fs.c) | Modal file/folder chooser (`ui_file_open`, `ui_file_save`, `ui_file_folder`) with Places sidebar, splitter, extension filters, hidden toggle, inline folder creation, overwrite confirmation, and `ui_file_dialog_elem()`. |

## Core Mental Model

1. **Retained state & retained layout tree**: Views construct widgets once via
   compound-literal macros (`ui_button(...)`, `ui_slider(...)`, etc.) after
   `ui_style_init()`, assemble them inside `ui_layout_build(panel) { ... }`, and
   let `ui_panel_free(panel)` (or `ui_layout_free_widgets()`) tear down all
   tree-owned widgets and `ui_scroll` containers automatically. Standalone
   widgets outside a layout tree (`ui_modal`, `ui_file_dialog`) are freed
   explicitly.
2. **Two-pass frame contract**:
   - **Overlay & event pass**: `ui_overlay_event()` runs the topmost overlay
     first (dismissing popups on outside click/`Escape` and blocking lower
     panels during modals). Panel views run `ui_panel_event()` -> widget
     `ui_<w>_event()` -> `ui_panel_event_consume()`. Interactive controls check
     `ui_widget_active()`, `ui_widget_hover()`, and `ui_capture_*` against
     previous-frame `w.r` rects.
   - **Layout solve & render pass**: `ui_panel_render()` / `ui_layout_render()`
     re-solves (`ui_layout_solve()`) only when `tree->dirty` or `area` changed,
     populates every visible widget's `w.r`, and traverses the node tree to
     render widgets and scrollbars. `ui_overlay_render()` draws active popups
     and modals above panels, followed by `ui_tooltip_render()`.
3. **Focus, capture, & shortcuts**:
   - `ui_panel_event()` delegates `Tab`/`Shift+Tab` to `ui_layout_focus_cycle()`
     when a panel has a `ui_layout_tree` (skipping hidden blocks, disabled
     widgets, and non-`tabbable` labels/separators/progress bars), falling back
     to the intrusive focus list otherwise.
   - Active drags hold `ui_capture_set()` so pointer motion tracks outside
     widget bounds until button release.
   - `ui_shortcut_match()` / `ui_shortcut_fmt()` match and format `Ctrl+` /
     `Alt+` / `Shift+` + key combos uniformly across panels and menus.
4. **`ui_str` ownership**:
   - `ui_str_c("literal")` / `ui_str_s(str)` (`owned == false`, `cols == 0`):
     Zero-allocation borrow measured with `font_measure(font, str)`.
   - `ui_str_v(cols)` / `ui_str_buf_new(cap)` (`owned == true`): Preallocated
     `struct strbuf`; `cols > 0` fixes width to `cols * font_metrics(font).mono_w`
     for jitter-free dynamic counters.
   - `ui_set(&elem)` promotes to owned `struct strbuf` on first write and
     marks `ui_widget_dirty()`; `ui_str_free()` releases owned buffers.

## Gotchas & Invariants

- **Do not hardcode colors in `src/ux/`**: Reference `ui_st` semantic tokens
  and widget presets (`docs/visual.md`); keep all theme edits in
  [`ui/ui_style.c`](ui/ui_style.c).
- **Widget header invariant**: Every widget embeds `struct ui_widget w` at
  offset `0` (checked with `static_assert` and `ui_widget_magic`).
- **`ui_panel_render()` layer contract**: `ui_panel_render()` pushes 3 layers
  and pops them on return after calling `ui_layout_render(&panel->layout,
  panel->content)` for tree-based panels; custom `fn.render()` views draw
  relative to `inner = ui_panel_content_rect(panel)` after `ui_panel_render()`.
- **Non-zero user IDs**: `ui_list`, `ui_tree`, `ui_tabs`, `ui_dropdown`, and
  `ui_menu` reserve `0` as "nothing selected / no event".
- **Init order**: Initialize `engine` (or `engine_test_init()`) before
  `ui_init()` (`ui_style_init()`, `ui_overlay_init()`, `ui_capture_init()`,
  `ui_focus_init()`, `ui_clipboard_init()`, `ui_tooltip_init()`,
  `ui_menu_init()`, `ui_color_init()`) before calling any `ui_<widget>(...)`
  constructor.
