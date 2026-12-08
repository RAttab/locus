---
name: new-view
description: Scaffolds and registers a concrete UX view in src/ux/ following Locus's slot, panel 3-layer, focus, and element-lookup contracts. Use when adding a new application view or panel and writing ux_test coverage.
---

# New View

Implement concrete application views under `src/ux/ux_<name>.c`, register them in `ux.views[ux_view_len]`, and test them in `test/ux/ux_test.c`.

## Architecture & Key Types (`src/ux/ux.h`, `src/ux/ux.c`)

- **Registry struct**: `struct ux_view_state` (fields: `state`, `view`, `parent`, `slots`, `panel`, `fn.{free,show,hide,event,render,elem}`).
- **Fixed chrome vs. slots (`enum ux_slot`)**:
  - `ux_slot_nil` (`0`): Fixed chrome (`ux_view_toolbar`, `ux_view_status`); shown automatically by `ux_reset()` and toggled directly via `state->panel`.
  - Dockable bitmask: `ux_slot_back` (`1U << 0`), `ux_slot_left` (`1U << 3`), `ux_slot_right` (`1U << 1`). `ux_show()` occupies the first empty slot bit or evicts the lowest-set bit slot.
- **Scriptable element lookup (`.fn.elem`)**: `typedef struct rect (*ux_elem_fn)(void *, struct str elem);`. Enables `ux_elem_rect()`, `ux_elem_pos()`, and headless script `(pos <view>.<elem>)` targeting. Note: `ux_elem_rect()` already handles `""` and `"panel"` via `state->panel->w.r` before calling `fn.elem`.

## Step-by-Step

### 1. Register Enum & Initializer

1. Add `ux_view_<name>` before `ux_view_len` in `enum ux_view` (`src/ux/ux.h`).
2. Add its string name in `ux_view_str()` (`src/ux/ux.c`); `ux_view_parse()` scans `1..ux_view_len - 1` automatically.
3. Declare `void ux_<name>_init(struct ux_view_state *);` in `src/ux/ux.h`.
4. Add `#include "ux/ux_<name>.c"` to `src/ux.c` (unity TU) and call `ux_<name>_init(ux.views + ux_view_<name>);` in `ux_init()` (`src/ux/ux.c`).

### 2. Author `src/ux/ux_<name>.c`

Keep all `#include`s out of `src/ux/ux_<name>.c` (managed in `src/ux.h` / `src/ux.c`) and keep internal helpers/callbacks `static`.

1. **Group UI widgets in an anonymous `ui` struct**: Place `struct ui_panel *panel` (when present) and all child `ui_*` widgets inside `struct { ... } ui;` on `struct ux_<name>`, keeping domain/view state outside it so widget names never collide with state fields and UI vs. non-UI members stay obvious (`ex->ui.name` vs. `ex->name`).
2. **Allocate `panel` before the compound literal**: `ui_input_new(panel, cap)` requires a non-null `panel` at evaluation time. Use `ui_panel_alloc_title(dim, ui_str_c("..."))` for docked panels, `ui_panel_alloc_menu(dim)` for non-focus-stealing chrome, or omit `panel` for `ux_slot_back` canvas views.
3. **Register tab focus**: Every widget has `struct ui_widget w` at offset `0`. Register tabbable controls in `init` with `ui_focus_register_n(panel, focus, array_len(focus))` (inputs still need this in addition to `ui_input_new(panel, ...)`).
4. **Respect the panel event & 3-layer render contracts**:
   - `ux_event()` calls `ui_panel_event(state->panel)` before `fn.event()` and `ui_panel_event_consume(state->panel)` afterward—never call `ui_panel_event()` inside `fn.event()`.
   - `ux_render()` calls `ui_panel_render(state->panel, &layout)` which pushes **3 layers** (`bg`, `title`, `border`) and pops them after `fn.render(state, &inner)`. Never pop those 3 layers inside `fn.render()`, and balance any extra `render_layer_push(n)` / `render_layer_pop()` pairs you open.
   - Keep `fn.render()` purely declarative; sync model state into widgets inside a `static void ux_<name>_update(...)` helper called from `fn.show` and state-mutating `fn.event` paths.
   - Avoid one-off per-widget `s.*` color/style overrides inside views; if a visual state (e.g. active/toggled) repeats across controls, promote it into a shared `ui_st` preset in `src/ui/ui_style.c` or a dedicated `ui_*` widget instead.
5. **Implement `.fn.elem`** for named interactive controls, returning `rect_nil()` when hidden:

```c
struct ux_example
{
    struct
    {
        struct ui_panel *panel;
        struct ui_input name;
        struct ui_button apply;
    } ui;

    uint64_t selected;
};

static struct rect ux_example_elem(void *state, struct str elem)
{
    struct ux_example *ex = state;
    if (str_eq(elem, str_lit("name")))  return ex->ui.name.w.visible ? ex->ui.name.w.r : rect_nil();
    if (str_eq(elem, str_lit("apply"))) return ex->ui.apply.w.visible ? ex->ui.apply.w.r : rect_nil();
    return rect_nil();
}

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
        },
    };
    ui_widget_set_dim(&ex->ui.apply, make_dim(ui_layout_inf, ex->ui.apply.w.size.h));

    void *focus[] = { &ex->ui.name, &ex->ui.apply };
    ui_focus_register_n(panel, focus, array_len(focus));

    *state = (struct ux_view_state) {
        .state = ex,
        .view = ux_view_example,
        .slots = ux_slot_right,
        .panel = panel,
        .fn = {
            .free = ux_example_free,
            .show = ux_example_show,
            .hide = ux_example_hide,
            .event = ux_example_event,
            .render = ux_example_render,
            .elem = ux_example_elem,
        },
    };
}
```

### 3. Add Coverage & Update Docs

- Add tests in `test/ux/ux_test.c` using `ux_test_begin()` / `ux_test_end()` (mock `engine_test_init`) or `engine_init_headless()`:
  - `ux_view_parse()` / `ux_view_str()` round-trip.
  - Visibility transitions (`ux_show`, `ux_show_slot`, `ux_hide`, `ux_toggle`, `ux_reset`, and slot eviction if dockable).
  - `ux_elem_rect()` and `ux_elem_pos()` after `engine_step()` (non-empty laid-out bounds inside `panel`, `rect_nil()` / `false` when hidden or unknown).
  - Widget interaction via `ux_script_run_mem()` (`(click left (pos <view>.<elem>))`).
- Update the Files table and view inventory in `src/ux.md`.

## Verification

1. **Mutation check**: Temporarily break a visibility guard, slot assignment, or `.fn.elem` branch, confirm `make TEST_ARGS="-s ux" test-ux` fails cleanly, then revert (`git checkout -- <file>`).
2. **Suite, sanitizer, Valgrind, and full gate**:
   ```sh
   make test-ux
   make san-ux
   make valgrind-ux
   make check
   ```
