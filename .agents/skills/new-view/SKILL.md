---
name: new-view
description: Scaffolds and registers a concrete UX view in src/ux/ following Locus's slot, retained ui_layout DSL, focus, and element-lookup contracts. Use when adding a new application view or panel and writing ux_test coverage.
---

# New View

Implement single-file views under `src/ux/ux_<name>.c` and multi-file views in their own subfolder `src/ux/<name>/` (e.g., `src/ux/editor/`, `src/ux/scene/`, `src/ux/history/`, `src/ux/showcase/`, `src/ux/assets/`, `src/ux/light/`), register them in `ux.views[ux_view_len]`, and test them in `test/ux/ux_test.c`.

## Architecture & Key Types (`src/ux/ux.h`, `src/ux/ux.c`)

- **Registry struct**: `struct ux_view_state` (fields: `state`, `view`, `parent`, `slots`, `scope`, `no_auto_show`, `panel`, `fn.{free,show,hide,event,layout,render,elem,elem_list}`).
- **Fixed chrome vs. slots vs. modal views (`enum ux_slot`)**:
  - `ux_slot_nil` (`0`), `no_auto_show = false`: Fixed chrome (`ux_view_rail`, `ux_view_status`); shown automatically by `ux_reset()` and toggled directly via `state->panel`.
  - `ux_slot_nil` (`0`), `no_auto_show = true`: On-demand modal views
    (`ux_view_shortcuts`); skipped by `ux_reset()` auto-show, leave
    `.panel = nullptr` so `ux_show()` does not call `ui_panel_show()` and steal
    pre-modal focus/scopes before `fn.show()` (`ui_modal_open()`), and delegate
    `.fn.elem` / `.fn.elem_list` through `ui_modal_panel()` guarded by
    `ui_modal_is_open()`.
  - Dockable bitmask: `ux_slot_back` (`1U << 0`), `ux_slot_right` (`1U << 1`), `ux_slot_left` (`1U << 3`). `ux_show()` occupies the first empty slot bit or evicts the lowest-set bit slot.
- **Automatic & custom element lookup**: `ux_elem_rect()` and `ux_elem_pos()` resolve `""` and `"panel"` via `state->panel->w.r`, automatically search `ui_layout_elem_rect(&state->panel->layout, elem)` for visible widgets with `.id`, and fall back to optional `.fn.elem(void *, struct str elem)` only for sub-rects (tabs, color swatches, canvas, active overlays).

## Step-by-Step

### 1. Register Enum & Initializer

1. Add `ux_view_<name>` before `ux_view_len` in `enum ux_view` (`src/ux/ux.h`).
2. Add its string name in `ux_view_str()` (`src/ux/ux.c`); `ux_view_parse()` scans `1..ux_view_len - 1` automatically.
3. Declare `void ux_<name>_init(struct ux_view_state *);` in `src/ux/ux.h`.
4. Add `#include "ux/ux_<name>.c"` (or `#include "ux/<name>/..."` for multi-file views: `ui.c`, cohesive feature `.c` files, and `<name>.c`) to `src/ux.c` (unity TU) and call `ux_<name>_init(ux.views + ux_view_<name>);` in `ux_init()` (`src/ux/ux.c`).

### 2. Author `src/ux/ux_<name>.c`

Keep all `#include`s out of `src/ux/ux_<name>.c` (managed in `src/ux.h` / `src/ux.c`) and keep internal helpers/callbacks `static`.

1. **Group UI widgets in an anonymous `ui` struct**: Place `struct ui_panel *panel` (when present) and all retained `ui_*` widgets inside `struct { ... } ui;` on `struct ux_<name>`, keeping domain/view state outside it so widget names never collide with state fields (`ex->ui.name` vs. `ex->selected`).
2. **Allocate `panel` & construct widgets via `*_opts` macros**: Use `ui_panel_alloc_title(dim, "Title")` for docked panels, `ui_panel_alloc_menu(dim)` for non-focus-stealing chrome, `ui_modal(...)` (leaving `ux_view_state.panel = nullptr`) for on-demand modal views, or omit `panel` for `ux_slot_back` canvas views. Construct widgets via `ui_button(...)`, `ui_input(...)`, etc., tagging `.id` for automatic `ux_elem_rect()` lookup and `.tooltip` for automatic hover tooltips. When choosing default docked panel widths for scrollable grids, account for panel/well padding plus `ui_scroll_track_w()` so default column counts do not collapse once scrolling activates.
3. **Assemble layout & focus via `ui_layout_build(panel)`**: Compose `ui_col`, `ui_row`, `ui_grid`, `ui_section`, `ui_sep_section`, `ui_item`, `ui_rect_slot`, and `ui_spacer` once in `init` (use `ui_sep_section()` rather than bare `ui_sep()` or wrapper boxes between top-level drawer/tool panel sections so section spacing stays uniform across panels). `ui_layout_build(panel)` wires `w->panel` / `w->tree`, drives automatic `Tab`/`Shift+Tab` cycling via `ui_layout_focus_cycle()`, and lets `ui_panel_free(panel)` tear down all tree-owned widgets and `ui_scroll` containers automatically.
4. **Respect the panel event & balanced render contracts**:
   - `ux_event()` calls `ui_panel_event(state->panel)` before `fn.event()` and `ui_panel_event_consume(state->panel)` afterward—never call `ui_panel_event()` inside `fn.event()`.
   - `ux_render()` calls optional `fn.layout(state->state, panel_rect)` before `ui_panel_render(state->panel, panel_rect)` (so dynamic splitters/constraints can rebalance against `ui_panel_content_rect(state->panel, panel_rect)` before the layout tree solves), calls `ui_panel_render(state->panel, panel_rect)` (which solves & renders the layout tree and **balances its own layer pushes/pops**), then calls optional `fn.render(state->state, inner)` with `inner = ui_panel_content_rect(state->panel, panel_rect)` (or full area when `panel == nullptr`). Tree-only panel views omit `fn.layout` and `fn.render`.
   - Sync model state into retained widgets inside a `static void ux_<name>_update(...)` helper called from `init`, `fn.show`, and state-mutating `fn.event` paths.
   - Avoid one-off per-widget style/RGBA overrides in `src/ux/`; repeated visual states belong in `ui_st` (`src/ui/ui_style.c`) or dedicated `ui_*` widgets.
5. **Teardown & `.fn.elem`**: Free standalone overlays (`ui_modal_free()`, `ui_dialog_free()`, `ui_file_dialog_free()`) if any, then call `ui_panel_free(ex->ui.panel)` and `mem_free(ex)`. Only implement `.fn.elem` when exposing custom non-widget sub-rects:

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

void ux_example_init(struct ux_view_state *state)
{
    struct ui_panel *panel = ui_panel_alloc_title(
            make_dim(300, 0), "Example");

    struct ux_example *ex = mem_alloc_t(ex);
    *ex = (struct ux_example) {
        .ui = {
            .panel = panel,
            .name = ui_input(.placeholder = "Name", .max_len = 24, .id = "name"),
            .apply = ui_button(.text = "Apply", .variant = ui_btn_primary, .id = "apply"),
        },
    };

    ui_layout_build(panel) {
        ui_col(.gap = ui_gap_md) {
            ui_item(&ex->ui.name, .w = ui_grow(1));
            ui_item(&ex->ui.apply, .w = ui_grow(1));
        }
    }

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
