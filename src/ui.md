# Module: `ui`

Retained-state, immediate-layout/render proportional widget toolkit built directly
on `engine`'s batched renderer and input queue.

## Files

| File(s) | Role |
| :--- | :--- |
| [`ui.h`](ui.h), [`ui.c`](ui.c) | Umbrella header and unity TU `#include`-ing all `ui/*.c` files. |
| [`ui/types.h`](ui/types.h) | Forward declarations (`ui_style`, `ui_panel`, `ui_layout`, `ui_widget`), `enum ui_align : uint8_t`, and `ui_set()` / `ui_set_nil()` macros. |
| [`ui/ui_widget.h`](ui/ui_widget.h) / [`.c`](ui/ui_widget.c) | `struct ui_widget` (`ui_widget_magic` at offset 0, `visible`, `disabled`, requested `size`, resolved `r`/`pos`/`dim`/`x,y,w,h` union, `panel`, intrusive `focus` links; `make_ui_widget`, `ui_widget_init`, `ui_widget_set_dim`, `ui_widget_valid`, `ui_widget_active`, `ui_widget_hover`) and `ui_widget_visible`/`visible_n`/`show`/`hide`/`disabled`/`disabled_n`/`enable`/`disable`/`render_focus` helpers. |
| [`ui/ui_str.h`](ui/ui_str.h) / [`.c`](ui/ui_str.c) | Tagged UI string (`bool owned`, `uint16_t cols`, union of borrowed `struct str view` vs. owned `struct strbuf buf`) and `ui_str_dim()` proportional/fixed-column sizing. |
| [`ui/ui_layout.h`](ui/ui_layout.h) / [`.c`](ui/ui_layout.c) | Directional row/column box layout cursor (`make_ui_layout`, `ui_layout_nil`/`is_nil`, `ui_layout_add`, `split_x`/`y`, `next_row`, `sep_*` using `font_metrics(ui_st.font.base)`). |
| [`ui/ui_style.h`](ui/ui_style.h) / [`.c`](ui/ui_style.c) | Global theme singleton `ui_st` (including proportional IBM Plex Sans `ui_st.font.{base,bold,italic}` and IBM Plex Mono `ui_st.font.mono`, DIP constants, and `ui_st.rgba.focus`) initialized by `ui_style_init()`. |
| [`ui/ui_focus.h`](ui/ui_focus.h) / [`.c`](ui/ui_focus.c) | Zero-allocation `(panel, elem)` focus tracker (`ui_focus_init`/`close`/`reset`, `register`/`register_n`/`unregister`/`unregister_n`/`cycle`, `acquire`/`release`/`forget`, per-panel `focus` memory and intrusive widget list). |
| [`ui/ui_clipboard.h`](ui/ui_clipboard.h) / [`.c`](ui/ui_clipboard.c) | Growable `struct strbuf` clipboard bridged to OS clipboard via `engine_clipboard_{get,set}` when GL is active (`ui_clipboard_init()` / `ui_clipboard_close()`, `get`, `copy`, `copy_hex`, `paste`, `clear`). |
| [`ui/ui_panel.h`](ui/ui_panel.h) / [`.c`](ui/ui_panel.c) | Chromeless menu bars (`ui_panel_alloc_menu`, non-focus-stealing) and titled/closable windows (`ui_panel_alloc_title`, `ui_panel_focus`), automatic `Tab`/`Shift+Tab` focus cycling in `ui_panel_event()`, freed via `ui_panel_free()`. |
| [`ui/ui_scroll.h`](ui/ui_scroll.h) / [`.c`](ui/ui_scroll.c) | 2D cell-quantized scroll container with wheel and draggable scrollbar support. |
| [`ui/ui_tooltip.h`](ui/ui_tooltip.h) / [`.c`](ui/ui_tooltip.c) | Hover tooltip singleton (`ui_tooltip_init` / `close`, `set` / `unset` / `render`) sized via `font_measure()` and auto-flipped inside `engine_area()`. |
| [`ui/ui_label.h`](ui/ui_label.h) / [`.c`](ui/ui_label.c) | Text label (dims leading `'0'`s using `font_measure()`) + `ui_values` (`uint64_t` -> colored string lookup). |
| [`ui/ui_button.h`](ui/ui_button.h) / [`.c`](ui/ui_button.c) | Clickable button (and `Return`/`Space` activation when focused) with idle/hover/pressed/disabled styles and proportional alignment. |
| [`ui/ui_link.h`](ui/ui_link.h) / [`.c`](ui/ui_link.c) | Inline text hyperlink widget (idle/hover/pressed/disabled color states). |
| [`ui/ui_input.h`](ui/ui_input.h) / [`.c`](ui/ui_input.c) | Single-line editable text box bound via `w.panel` to an explicit nullable `struct ui_panel *` (`ui_input_new`, UTF-8 `ev_text` input, pixel `scroll_x` with clipped rendering, `font_cursor()` 2px caret, `font_hit_test()` clicks, `Ctrl+C`/`V`/`X`, parsers). |
| [`ui/ui_list.h`](ui/ui_list.h) / [`.c`](ui/ui_list.c) | Vertically scrollable selectable row list (`struct strbuf` entries) keyed by non-zero `uint64_t user` IDs. |
| [`ui/ui_tree.h`](ui/ui_tree.h) / [`.c`](ui/ui_tree.c) | Collapsible hierarchy widget (`+`/`-` nodes with DIP `indent` and `struct strbuf`) preserving open state across rebuilds via `hset`. |
| [`ui/ui_tabs.h`](ui/ui_tabs.h) / [`.c`](ui/ui_tabs.c) | Horizontally scrollable tab bar (`<` / `>`, `struct strbuf` labels sized via `font_measure()`) with optional per-tab `x` close button. |

## Core Mental Model

1. **Retained state, immediate layout**: Views own widget structs (`struct
   ui_button`, `struct ui_list`, etc.) across frames, initialized once via
   `ui_<widget>_new(...)` (after `ui_style_init()`) and freed via
   `ui_<widget>_free(&w)`.
2. **Two-pass frame contract**:
   - **Event pass**: Call `ui_<widget>_event(&w)`. When `ui_widget_active(&w)` is true, it
     tests hit-boxes via `ui_widget_hover(&w)` / `w.w.r` (computed during the *previous*
     frame's render pass!) and consumes matching `engine` events.
   - **Render pass**: Build a `struct ui_layout` for the container and pass
     `&layout` into `ui_<widget>_render(&w, &layout)`. Hidden widgets (`!w.w.visible`)
     return early without touching `layout` or render layers; visible widgets write
     their resolved screen `struct rect` into `w.w.r` via `ui_layout_add()` and
     push/pop their own `render_layer`s.
3. **`ui_str` ownership**:
   - `ui_str_c("literal")` / `ui_str_s(str)` (`owned == false`, `cols == 0`):
     Zero-allocation borrow of a static string or `struct str`; `ui_str_dim()`
     measures with `font_measure(font, str)`.
   - `ui_str_v(cols)` (`owned == true`): Preallocated `struct strbuf` with fixed
     column count `cols`; `ui_str_dim()` computes `cols * font_metrics(font).mono_w`
     so widget widths stay stable when text changes dynamically via `strbuf_setf(ui_set(&label), ...)`.
   - `ui_str_buf(&s)` (called by `ui_set()`) promotes a borrowed `ui_str` to an
     owned `struct strbuf` on first mutation; always release with
     `ui_str_free()`.
4. **Dynamic collections (`ui_list`, `ui_tree`, `ui_tabs`)**:
   - Designed for cheap per-frame or on-change rebuilds: `ui_*_clear()` zeroes
     `len` while keeping allocated entry buffers and `struct strbuf` capacities
     intact (`ui_*_deselect()` clears selection), and `ui_*_add(..., user)`
     returns a `struct strbuf *` to format in place.
   - `user` IDs **must be non-zero** (`0` means "nothing selected / no event").

## Gotchas & Invariants

- **`ui_panel_render()` leaves its 3 layers pushed**: Unlike leaf widgets,
  `ui_panel_render()` intentionally does **not** call `render_layer_pop()` when
  visible so child widgets draw above the panel background; the caller (`ux_render`)
  pops once after rendering the panel's contents.
- **Explicit panel binding, focus cycling, & teardown safety**:
  `ui_input_new(panel, len)` takes an explicit nullable `struct ui_panel *`
  (`nullptr` for standalone/canvas inputs, stored in `input.w.panel`). Every
  widget embeds `struct ui_widget w` at offset `0` (verified with `ui_widget_magic`),
  so callers pass `&elem` directly to `ui_focus_register` / `ui_focus_register_n`,
  `ui_widget_visible` / `ui_widget_visible_n` / `ui_widget_show` / `ui_widget_hide`,
  and `ui_widget_disabled` / `ui_widget_disabled_n` / `ui_widget_enable` / `ui_widget_disable`.
  `ui_panel_event()` handles `Tab`/`Shift+Tab` automatically, skipping `!visible`
  or `disabled` widgets. `ui_panel_free()` detaches all registered widgets and unregisters the
  panel from `ui_focus`, and widget `*_free()` calls `ui_focus_unregister(elem)`
  without dereferencing a freed `w.panel`, so widget/panel teardown order does
  not matter.
- **Style initialization order**: `ui_style_init()` queries `font_metrics()`,
  so the engine/font subsystem (or `engine_test_init()`) must be initialized before
  `ui_style_init()`, which in turn must run before any `ui_*_new()` constructor
  copies from `ui_st`.
