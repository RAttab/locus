# Module: `ui`

Retained-state, immediate-layout/render monospace widget toolkit built directly
on `engine`'s batched renderer and input queue.

## Files

| File(s) | Role |
| :--- | :--- |
| [`../ui.h`](../ui.h), [`../ui.c`](../ui.c) | Umbrella header and unity TU `#include`-ing all `ui/*.c` files. |
| [`types.h`](types.h) | `ui_widget` (`typedef struct rect`), `enum ui_align`, `ui_set()` / `ui_set_nil()` macros. |
| [`ui_str.h`](ui_str.h) / [`.c`](ui_str.c) | Non-NUL-terminated 128-byte max UI string (`ui_str_c` static borrow vs. `ui_str_v` owned buffer). |
| [`ui_layout.h`](ui_layout.h) / [`.c`](ui_layout.c) | Directional row/column box layout cursor (`ui_layout_add`, `split_x`/`y`, `next_row`, `sep_*`). |
| [`ui_style.h`](ui_style.h) / [`.c`](ui_style.c) | Global theme singleton `ui_st` initialized by `ui_style_default()`. |
| [`ui_focus.h`](ui_focus.h) / [`.c`](ui_focus.c) | Active `(panel, element)` focus tracker with per-panel focus memory (`htable`). |
| [`ui_clipboard.h`](ui_clipboard.h) / [`.c`](ui_clipboard.c) | Process-local growable text clipboard (`copy`, `copy_hex`, `paste`). |
| [`ui_panel.h`](ui_panel.h) / [`.c`](ui_panel.c) | Chromeless menu bars (`ui_panel_menu`) and titled/closable windows (`ui_panel_title`). |
| [`ui_scroll.h`](ui_scroll.h) / [`.c`](ui_scroll.c) | 2D cell-quantized scroll container with wheel and draggable scrollbar support. |
| [`ui_tooltip.h`](ui_tooltip.h) / [`.c`](ui_tooltip.c) | Hover tooltip singleton (`ui_tooltip_set` / `unset` / `render`) auto-flipped inside `engine_area()`. |
| [`ui_label.h`](ui_label.h) / [`.c`](ui_label.c) | Text label (dims leading `'0'`s) + `ui_values` (`uint64_t` -> colored string lookup). |
| [`ui_button.h`](ui_button.h) / [`.c`](ui_button.c) | Clickable button with idle/hover/pressed/disabled styles, alignment, and `sfx_button` audio. |
| [`ui_link.h`](ui_link.h) / [`.c`](ui_link.c) | Inline text hyperlink widget (idle/hover/pressed/disabled color states). |
| [`ui_input.h`](ui_input.h) / [`.c`](ui_input.c) | Single-line editable text box (max 256 chars, horizontal view scrolling, caret blink, `Ctrl+C`/`V`, integer/hex/symbol parsers). |
| [`ui_list.h`](ui_list.h) / [`.c`](ui_list.c) | Vertically scrollable selectable row list keyed by non-zero `uint64_t user` IDs. |
| [`ui_tree.h`](ui_tree.h) / [`.c`](ui_tree.c) | Collapsible hierarchy widget (`+`/`-` nodes) preserving open state across rebuilds via `hset`. |
| [`ui_tabs.h`](ui_tabs.h) / [`.c`](ui_tabs.c) | Horizontally scrollable tab bar (`<` / `>`) with optional per-tab `x` close button. |

## Core Mental Model

1. **Retained state, immediate layout**: Views own widget structs (`struct
   ui_button`, `struct ui_list`, etc.) across frames, initialized once via
   `ui_<widget>_new(...)` (after `ui_style_default()`) and freed via
   `ui_<widget>_free(&w)`.
2. **Two-pass frame contract**:
   - **Event pass**: Call `ui_<widget>_event(&w)`. It tests hit-boxes against
     `w.w` (computed during the *previous* frame's render pass!) and consumes
     matching `engine` events.
   - **Render pass**: Build a `struct ui_layout` for the container and pass
     `&layout` into `ui_<widget>_render(&w, &layout)`. `ui_layout_add()` writes
     the resolved screen `struct rect` into `w.w`, and the widget pushes/pops
     its own `render_layer`s.
3. **`ui_str` ownership**:
   - `ui_str_c("literal")` (`cap == 0`): Zero-allocation borrow of a static
     string; `ui_str_len()` returns `len`.
   - `ui_str_v(cap)` (`cap > 0`): Heap-allocated mutable buffer of fixed cell
     width `cap`; `ui_str_len()` returns `cap` so widget widths stay stable
     when text changes dynamically via `ui_str_setf(ui_set(&label), ...)`.
4. **Dynamic collections (`ui_list`, `ui_tree`, `ui_tabs`)**:
   - Designed for cheap per-frame or on-change rebuilds: `ui_*_reset()` zeroes
     `len` while keeping allocated entry buffers and `ui_str` capacities intact,
     and `ui_*_add(..., user)` returns a `struct ui_str *` to format in place.
   - `user` IDs **must be non-zero** (`0` means "nothing selected / no event").

## Gotchas & Invariants

- **`ui_panel_render()` leaves its 3 layers pushed**: Unlike leaf widgets,
  `ui_panel_render()` intentionally does **not** call `render_layer_pop()` when
  visible so child widgets draw above the panel background; the caller (`ux_render`)
  pops once after rendering the panel's contents.
- **Implicit panel capture**: `ui_input_new()` binds `input.p = ui_panel_current()`,
  which is set by the most recent `ui_panel_menu()` / `ui_panel_title()` call.
  Always allocate a view's `ui_panel` *before* its `ui_input` fields.
- **Style initialization order**: `ui_style_default()` queries `engine_cell()`,
  so fonts must be loaded before `ui_style_default()`, which in turn must run
  before any `ui_*_new()` constructor copies from `ui_st`.
