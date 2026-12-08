# Module: `ux`

Where all concrete user interfaces in Locus are built and controlled. While
[`ui`](ui.md) provides reusable, domain-agnostic widgets (`ui_button`,
`ui_tree`, `ui_panel`), `ux` implements every actual screen and panel of the
application (`ux_*` views: map canvas, toolbar, status bar, and upcoming layer,
asset, and tool inspectors), wires them to [`editor`](editor.md)
state, and coordinates view visibility, screen slots, global shortcuts, and
status logging.

## Files

| File | Role |
| :--- | :--- |
| [`ux.h`](ux.h) | Umbrella header (`common.h`, `ui.h`, `ux/types.h`, `ux/ux.h`). |
| [`ux.c`](ux.c) | Unity translation unit `#include`-ing `ux/ux.c`, `ux/ux_toolbar.c`, `ux/ux_showcase.c`, `ux/ux_light_scene.c`, `ux/ux_light.c`, and `ux/ux_script.c`. |
| [`ux/types.h`](ux/types.h) | `enum status_type : uint8_t` (`st_info`, `st_warn`, `st_error`). |
| [`ux/ux.h`](ux/ux.h) | Slot/view enums & parsers, `struct ux_view_state` interface, `ux_init`/`ux_close`, visibility, element lookup, logging, and script runner APIs. |
| [`ux/ux.c`](ux/ux.c) | Slot manager, event/render frame dispatchers, `ux_show`/`hide`/`toggle`, `ux_elem_rect`/`pos`, `ux_log*`. |
| [`ux/ux_toolbar.c`](ux/ux_toolbar.c) | Top toolbar (`ux_toolbar_init`; `new`, `open`, `save`, `showcase`, `light` buttons; `ux_toolbar_elem` lookup). |
| [`ux/ux_showcase.c`](ux/ux_showcase.c) | Widget showcase panel (`ux_showcase_init`; exercises `ui_panel`, `ui_tabs`, `ui_label`, `ui_button`, `ui_link`, `ui_input`, `ui_list`, `ui_tree`, `ui_scroll`, and `ui_tooltip`; docked in `ux_slot_left` by default in `ux_init()`). |
| [`ux/ux_light_scene.c`](ux/ux_light_scene.c) | Lighting sandbox scene definition (`ux_light_walls`, procedural tree canopy texture, ground/prop/roof-mask target painting, and `render_light` scene sync). |
| [`ux/ux_light.c`](ux/ux_light.c) | Interactive 2D lighting sandbox (`ux_light_init`; `ux_slot_back` courtyard + cutaway tavern scene with `sun`, `ao`, `objs`, `hard`, `roof`, `scale`, `vis` toggles and draggable dynamic torch). |
| [`ux/ux_script.c`](ux/ux_script.c) | S-expression UI automation & visibility script runner (`ux_script_run_mem()`, `ux_script_run_file()`). |

## Slots & Views Architecture

`ux` maintains a static registry `ux.views[ux_view_len]` of `struct ux_view_state`
objects and an active slot table `ux.slots[ux_slot_len]`:

- **Fixed chrome views** (always active, not slot-managed):
  - `ux_view_toolbar`: Full-width top bar (`ui_layout_up_down`).
  - `ux_view_status`: Full-width bottom status bar (`ui_layout_down_up`).
- **Dockable slots (`enum ux_slot` bitmask)**:
  - `ux_slot_back` (`1 << 0`): Full-window background canvas (e.g., `ux_view_editor`).
  - `ux_slot_left` (`1 << 3`): Left side panel docked between toolbar and status bar.
  - `ux_slot_right` (`1 << 1`): Right side panel docked between toolbar and status bar.

Each view populates a `struct ux_view_state`:
- `state`: Opaque view-owned state pointer.
- `slots`: Bitmask of `enum ux_slot` positions the view is allowed to occupy (`ux_slot_nil` for fixed chrome).
- `panel`: Optional `struct ui_panel *` managed automatically on show/hide/event/render.
- `fn`: Optional callbacks `{ free, show, hide, event, render, elem }`.

`ux_slot_parse()` and `ux_view_parse()` invert `ux_slot_str()` / `ux_view_str()`.
`ux_elem_rect()` and `ux_elem_pos()` query laid-out bounds or center coordinates
of visible views (supporting `"panel"` / empty for `state->panel->w.r` and
delegating named widgets to `fn.elem`). Fixed-chrome views (`slots == ux_slot_nil`)
toggle `state->panel` directly in `ux_show()`/`ux_hide()`/`ux_toggle()` and are
restored by `ux_reset()`.

## Automation Scripts (`ux/ux_script.c`)

`ux_script_run_mem()` and `ux_script_run_file()` execute S-expression scripts
(parsed via [`utils/config`](utils.md), `;` line comments, 1 MiB file/`stdin`
cap; `"-"` reads `stdin`; 0-byte scripts are a no-op). Execution stops on the
first error.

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
| `<key>` | Printable char symbol/string (`a`, `"-"`, `" "`) or special name | Specials: `space`, `escape`, `return`, `tab`, `backspace`, `insert`, `delete`, `right`, `left`, `down`, `up`, `page_up`, `page_down`, `home`, `end`. |
| `<view>` | `toolbar` \| `status` \| `editor` \| `showcase` \| `light` | Must be registered in `ux.views[]`. |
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

```lisp
; Capture initial UI, hovered toolbar button, and hidden-chrome view
(ux.reset)
(shot "out/01_initial.png")
(mouse (pos toolbar.open))
(shot "out/02_hover.png")
(click left (pos toolbar.open (2 -1)))
(ux.hide toolbar)
(shot "out/03_hidden.png" 300)
```

## Event vs. Render Ordering

Input priority is the **exact inverse** of draw depth so floating UI panels
consume clicks/keys before the canvas sees them:

| Phase | Order |
| :--- | :--- |
| **`ux_event()`** | `ux_event_shortcuts()` (`Alt+<key>`) -> `toolbar` -> `status` -> `slot_left` -> `slot_right` -> `slot_back` |
| **`ux_render()`** | `slot_back` (base layers) -> `render_layer_push_max()` -> `toolbar`, `status`, `slot_left`, `slot_right` -> `render_layer_push_max()` -> `ui_tooltip_render()` |

If a view has an attached `panel`, `ux_event()` runs `ui_panel_event()` before
`state->fn.event()` (auto-hiding on close button or skipping if hidden) and
`ui_panel_event_consume()` afterward to swallow unhandled keys/clicks inside the
panel bounds. `ux_cursor_panel()` returns whichever visible panel currently
contains the mouse cursor.

## Status Logging

`ux_log(type, fmt, ...)`, `ux_logv()`, and `ux_log_msg()` format `<inf>`,
`<wrn>`, or `<err>` messages (up to 256 bytes; no-op before `ux_init()`).
Currently writes to `stderr` until `ux_view_status` is wired.

## View Authoring Conventions

Patterns below modernize Legion's `src/ux/` (`12e8300`) conventions for Locus's
current [`ui`](ui.md) and [`utils`](utils.md) APIs (see
[`ux_toolbar.c`](ux/ux_toolbar.c) for the minimal skeleton).

### 1. File & Struct Anatomy

- **One file per view**: Implement `ux_<name>` in `src/ux/ux_<name>.c`,
  `#include` it in [`ux.c`](ux.c), add `ux_view_<name>` to `enum ux_view` and
  `ux_view_str()`, declare `void ux_<name>_init(struct ux_view_state *);` in
  [`ux/ux.h`](ux/ux.h), and call it from `ux_init()`.
- **State struct & anonymous `ui` block**: `struct ux_<name>` groups all
  `ui_*` widgets (including `struct ui_panel *panel` when present, omitted for
  `ux_slot_back` canvas views) inside an anonymous `struct { ... } ui;` member,
  separating retained widgets from view-local state (active selection ID, toggle
  flags, camera/scroll caches) so UI elements never collide with state field
  names and UI vs. non-UI state is immediately clear at call sites (`ex->ui.name`
  vs. `ex->selected`).
- **Section cadence**: Use 80-column dashed banners
  ([`style.md`](../docs/style.md)) in order:
  1. `static` forward declarations for `.fn` callbacks (`_free`, `_show`, `_hide`, `_event`, `_render`)
  2. `// state`: `constexpr` sizes, local enums, `struct ux_<name>` (and row/section sub-structs)
  3. `// init / free`: `ux_<name>_init()`, `ux_<name>_free()`
  4. `// show / hide`: typed `ux_<name>_show(...)` entrypoints, `.fn.show`, `.fn.hide`
  5. `// update`: static `ux_<name>_update()` model-to-widget binding helpers
  6. `// event`: `.fn.event` plus action and shortcut helpers
  7. `// render`: `.fn.render` plus row/sub-pane render helpers

### 2. Lifecycle & Focus Registration

- **Allocate & bind `panel` first**: Allocate via `mem_alloc_t(ux)`, and create
  `struct ui_panel *panel = ui_panel_alloc_title(...);` (or
  `ui_panel_alloc_menu(...)`) in a local **before** evaluating `*ux = (struct
  ux_<name>) { ... }` so child `ui_input_new(panel, len)` calls receive the
  valid pointer (`ux->ui.panel` is still `nullptr` while the compound literal
  evaluates).
- **Post-literal setup**: Set fill widths (`ui_widget_set_dim(&ux->ui.btn, make_dim(ui_layout_inf, ux->ui.btn.w.size.h));`),
  alignments (`ux->ui.btn.s.align = ui_align_center;`), static `ui_tabs` entries,
  and initial `ui_panel_hide(panel)` when starting hidden outside slot
  management.
- **Tab order**: Register tabbable widgets once during `init` via
  `ui_focus_register(panel, &elem)` or `ui_focus_register_n(panel, elems,
  array_len(elems))`. Because every widget starts with `struct ui_widget w` at
  offset `0`, pass `&ux->ui.field` directly in `void *elems[]`. Note that
  `ui_input_new(panel, len)` binds `w.panel` for click focus only—inputs still
  need `ui_focus_register*` to join `Tab`/`Shift+Tab` cycling.
- **Teardown**: `ux_<name>_free(void *state)` calls `ui_panel_free(ux->ui.panel)`,
  frees every child widget (`ui_*_free`, `ui_values_free`, `ui_str_free`, and
  view-owned heap buffers), and calls `mem_free(ux)`. `ui_panel_free()` detaches
  child widgets and widget `*_free()` calls `ui_focus_unregister()`, so panel
  vs. child free order does not matter.
- **Show / hide contract**:
  - `ux_show(view)` shows `state->panel`, calls `fn.show()`, and fills the first
    empty bit of `state->slots` (evicting the lowest-set bit slot via
    `old->fn.hide` + `ui_panel_hide`). `ux_show_slot(view, slot)` pins `view` to
    a specific `slot` bit. `ux_hide(view)` runs `fn.hide` -> `ui_panel_hide` ->
    clears the slot.
  - Typed `ux_<name>_show(arg)` entrypoints store `arg`, call
    `ux_hide(ux_view_<name>)` and return on nil/empty sentinels, run
    `ux_<name>_update(ux)` before revealing, then call `ux_show()` /
    `ux_show_slot()`.
  - `.fn.show()` refreshes view state on argumentless `ux_show()` /
    `ux_toggle()`; `.fn.hide()` clears transient selection, filter, or sub-mode
    state.

```c
struct ux_example
{
    struct
    {
        struct ui_panel *panel;
        struct ui_input name;
        struct ui_button apply;
        struct ui_list list;
    } ui;

    uint64_t selected;
};

void ux_example_init(struct ux_view_state *state)
{
    struct ui_panel *panel = ui_panel_alloc_title(
            make_dim(300, ui_layout_inf), ui_str_c("example"));

    struct ux_example *ex = mem_alloc_t(ex);
    *ex = (struct ux_example) {
        .ui = {
            .panel = panel,
            .name = ui_input_new(panel, 24),
            .apply = ui_button_new(ui_str_c("apply")),
            .list = ui_list_new(make_dim(ui_layout_inf, ui_layout_inf), 24),
        },
    };
    ui_widget_set_dim(&ex->ui.apply, make_dim(ui_layout_inf, ex->ui.apply.w.size.h));

    void *focus[] = { &ex->ui.name, &ex->ui.apply, &ex->ui.list };
    ui_focus_register_n(panel, focus, array_len(focus));

    *state = (struct ux_view_state) {
        .state = ex,
        .view = ux_view_example,
        .slots = ux_slot_right,
        .panel = panel,
        .fn = {
            .free = ux_example_free,
            .show = ux_example_show_cb,
            .hide = ux_example_hide,
            .event = ux_example_event,
            .render = ux_example_render,
        },
    };
}
```

### 3. Slot Sizing & `ui_layout` Composition

| Pattern | Idiom | Notes |
| :--- | :--- | :--- |
| **Chrome bar** | `ui_panel_alloc_menu(make_dim(ui_layout_inf, ui_st.button.base.height))` | Top/bottom full-width strips; non-focus-stealing. |
| **Docked panel** | `ui_panel_alloc_title(make_dim(300, ui_layout_inf), ...)` | `ui_panel_alloc_*` adds `2 * panel->s.margin` to finite axes; use `ui_st.pad.box` for inner padding. |
| **Dynamic width** | `ui_panel_resize(ex->ui.panel, make_dim(w, ui_layout_inf))` | Used by master-detail or drawer panels when detail panes open/close. |
| **Fill remainder** | `ui_widget_set_dim(&w, make_dim(ui_layout_inf, ...))` or `make_dim(ui_layout_inf, ui_layout_inf)` | Claims remaining row width or layout height inside `ui_layout_add()`. |
| **Row stacking** | `ui_*_render(..., layout); ... ui_layout_next_row(layout);` | Call `ui_layout_sep_y()` / `ui_layout_sep_row()` only **after** `ui_layout_next_row()` (`row.dim.h == 0`). |
| **Inline gaps & tabs** | `ui_layout_sep_x()`, `ui_layout_sep_col()`, `ui_layout_sep_cols()`, `ui_layout_tab()`, `ui_layout_mid()` | `ui_layout_tab(layout, col)` requires `ui_layout_left_right`. |
| **Right-aligned items** | `ui_layout_dir_hori(layout, ui_layout_right_left)` -> render fixed widgets -> restore `ui_layout_left_right` | Render right-pinned buttons **before** a `ui_layout_inf` widget on the same row so the fill widget claims leftover width. |
| **Panes & scroll** | `ui_layout_split_x(layout, w)`, `ui_layout_split_y(layout, h)`, `ui_layout_inner(layout)` | Wrap scrollable lists/grids with `inner = ui_scroll_render(&ex->ui.scroll, layout); if (ui_layout_is_nil(inner)) return;`. |

- **3-layer panel contract**: `ui_panel_render()` pushes **3 layers** (`bg`,
  `title`, `border`) and leaves them pushed so child widgets draw above panel
  chrome; `ux_render()` issues the matching `render_layer_pop()` after
  `fn.render()` (and skips hidden panels completely before calling
  `ui_panel_render`). Views must never pop the panel's layers and must balance
  any custom `render_layer_push(n)` / `render_layer_pop()` pairs inside
  `render()`. Hidden widgets (`!w.visible`) return immediately without advancing
  `layout` or touching layers.
- **Collapsible sections**: Group collapsible controls in `void *section[] = {
  &ex->ui.a, &ex->ui.b };` and toggle with `ui_widget_visible_n(section,
  array_len(section), open)`. Pre-registering section widgets via
  `ui_focus_register_n()` causes `ui_focus_cycle()` to skip collapsed widgets
  and restore exact Tab order on expand.

### 4. Update / Data-Binding & State Formatting

- **Separate binding from drawing**: Keep `render()` purely declarative
  (layout + `ui_*_render()` / `render_*()`). Sync [`editor`](editor.md) model
  state into retained widgets inside static `ux_<name>_update()` helpers called
  from `show()` and state-mutating `event()` handlers.
- **`ui_str` choice**: Use `ui_str_c("literal")` / `ui_str_s(...)` for constant
  text (zero allocation) and `ui_str_v(cols)` for dynamic value fields so column
  widths stay fixed across updates.
- **Avoid one-off widget style overrides**: Do not hardcode ad-hoc RGB colors or
  per-widget `s.idle` / `s.hover` mutations inside `ux_*_update()` (or
  view-local code). Whenever a visual state repeats across controls (e.g.,
  active/toggled buttons, warning badges, selected states), define a shared
  preset in [`ui_style.c`](ui/ui_style.c) (`ui_st`) or a dedicated `ui_*`
  widget rather than overriding styles per view.
- **Formatting & nil states**: Mutate owned strings with `ui_set(&elem)` (clears
  `w.disabled` and returns `struct strbuf *`) + `strbuf_setf()`, `strbuf_set()`,
  `strbuf_set_cstr()`, `strbuf_utoa()`, `strbuf_utox()`, or `strbuf_scaled()`.
  For `ui_str_set_coord(&elem.str, coord)`, re-enable with
  `ui_widget_enable(&elem)`. Disable absent fields with `ui_set_nil(&elem)`
  (disables widget, forgets focus, writes `"nil"`). Use `ui_values`
  (`ui_values_new()` / `ui_values_set()`) for enum-to-colored-string status
  labels.
- **Rebuilding collections (`ui_list`, `ui_tree`, `ui_tabs`)**: Call
  `ui_*_clear()` (retains `strbuf` capacities and `ui_tree.open` state across
  rebuilds), then populate via `ui_*_add(..., user)` with non-zero `uint64_t
  user` IDs, formatting into the returned `struct strbuf *` (capture
  `ui_tree_index(&tree)` before `ui_tree_add()` for parent node handles).

### 5. Event Handling, Focus, & Shortcuts

- **Panel wrapper behavior**: Because `ux_event()` calls `ui_panel_event()`
  before `fn.event()` and `ui_panel_event_consume()` afterward whenever
  `state->panel` is set, views never call `ui_panel_event()` on their own
  panel. Unhandled keys inside the focused panel and clicks inside a visible
  panel's bounds are swallowed automatically so they never leak to
  `ux_slot_back`.
- **Recommended `event()` order**:
  1. Guard on empty/inactive state.
  2. Handle panel-scoped shortcuts (`if (ui_focus_panel() == ex->ui.panel)`),
     calling `ev_consume_key(ev)` on matches (`ui_input_event()` leaves
     `Escape`, `Tab`, and unmapped `Ctrl+<key>` unconsumed).
  3. Process child widget events (`ui_input_event()`, `ui_button_event()`,
     `ui_link_event()`, `ui_list_event()`, `ui_tree_event()`, `ui_tabs_event()`,
     `ui_scroll_event()`).
  4. Publish hover hints via `if (ui_widget_hover(&elem))
     ui_tooltip_set(elem.w.r, ui_str_c("..."));` (call `ui_tooltip_unset()` when
     clearing dynamic hover targets).
- **Forms, modals, & key bindings**:
  - `Return` in a single-line input submits directly; in multi-field forms,
    `Return` advances focus (`ui_input_focus(&next)` / `ui_focus_acquire(panel,
    next)`) and submits on the final field. Focused buttons activate on `Return`
    or `Space`.
  - `Escape` blurs a focused input/sub-mode (`ui_focus_release(panel, elem)`)
    first, or closes/hides a transient panel (`ux_hide(view)`).
  - `Alt+<key>` is reserved for global shortcuts in `ux_event_shortcuts()`;
    `Ctrl+<key>` is panel-scoped (`ui_focus_panel() == ux->ui.panel`, alongside
    `Ctrl+C`/`Ctrl+V` inside `ui_input`).
- **Canvas hover isolation**: Background views in `ux_slot_back` check
  `ux_cursor_panel()` during `render()` (and rely on `ux_event()`'s
  `ui_panel_event_consume()`) so docked panels mask canvas hover highlights.
- **Feedback**: Report validation errors, warnings, and command confirmations via
  `ux_log(st_info | st_warn | st_error, fmt, ...)`.

## Gotchas

- `ux_reset()` skips `ux_show(ux_view_editor)` until an editor view initializer is
  registered, leaving `ux_slot_back` empty (`ux_view_nil`) (see
  [`docs/todo.md`](../docs/todo.md)).
