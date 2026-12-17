---
name: new-view
description: Scaffolds and registers a concrete UX view in src/panels/ (or core chrome in src/ux/) following Locus's slot, retained ui_layout DSL, focus, and element-lookup contracts. Use when adding a new application view or panel and writing panels_test or ux_test coverage.
---

# New View

Implement standalone drawers/modals in `src/panels/<name>/` (e.g., `src/panels/scene/`, `src/panels/history/`, `src/panels/showcase/`, `src/panels/assets/`, `src/panels/light/`), core chrome in `src/ux/ux_<name>.c`, and canvas/tools in `src/editor/`. Register views in `ux.views[ux_view_len]` via `ux_register()` from `panels_register()` (or `ux_init()` / `editor_register()`), and test them in `test/panels_test.c`, `test/editor_test.c`, or `test/ux_test.c`.

## Architecture & Key Types (`src/ux/ux.h`, `src/ux/ux.c`)

- **Registry struct**: `struct ux_view_state` (fields: `state`, `view`, `parent`, `slots`, `scope`, `topics`, `dirty`, `no_auto_show`, `default_back`, `panel`, `modal`, `fn.{free,show,hide,show_arg,sync,event,layout,render,elem,elem_list}`).
- **Fixed chrome vs. slots vs. modal views (`enum ux_slot`)**:
  - `ux_slot_nil` (`0`), `no_auto_show = false`: Fixed chrome (`ux_view_rail`, `ux_view_status`); shown automatically by `ux_reset()` and toggled directly via `state->panel`.
  - `ux_slot_nil` (`0`), `no_auto_show = true` (auto-set when `modal != nullptr`): On-demand modal views
    (`ux_view_shortcuts`, `ux_view_new_map`, `ux_view_prefs`); skipped by `ux_reset()` auto-show, leave
    `.panel = nullptr` and set `.modal = &s->modal`, so `ux_show_arg()` calls
    `ui_modal_open()` before `fn.show_arg`/`fn.show` (capturing pre-modal focus)
    and delegates element lookup through `ui_modal_elem()`.
  - Dockable bitmask: `ux_slot_back` (`1U << 0`), `ux_slot_right` (`1U << 1`), `ux_slot_left` (`1U << 3`). `ux_show()` occupies the first empty slot bit or evicts the lowest-set bit slot.
- **Automatic & custom element lookup**: `ux_elem_rect()` and `ux_elem_pos()` resolve `""` and `"panel"` via `state->panel->w.r`, automatically search `ui_layout_elem_rect(&state->panel->layout, elem)` for visible widgets with `.id`, and fall back to optional `.fn.elem(void *, struct str elem)` only for sub-rects (tabs, color swatches, canvas, active overlays).

## Step-by-Step

### 1. Register Enum & Initializer

1. Add `ux_view_<name>` before `ux_view_len` in `enum ux_view` (`src/ux/ux.h`).
2. Add its string name in `ux_view_str()` (`src/ux/ux.c`); `ux_view_parse()` scans `1..ux_view_len - 1` automatically.
3. Define `static void panels_<name>_init(struct ux_view_state *);` in `src/panels/<name>/<name>.c` (or declare `void ux_<name>_init(...)` in `src/ux/ux.h` for core chrome).
4. `#include` the file(s) (`ui.c`, cohesive feature `.c` files, and `<name>.c`) in `src/panels.c` (or `src/ux.c` for core chrome) and add `panels_<name>_init` to `panels_register()` (or call `ux_register()` in `ux_init()`).

### 2. Author `src/panels/<name>/<name>.c` (or `src/ux/ux_<name>.c`)

Keep all `#include`s out of submodules (managed in `src/panels.{h,c}` or `src/ux.{h,c}`) and keep internal helpers/callbacks `static`.

1. **Group UI widgets in an anonymous `ui` struct**: Place `struct ui_panel *panel` (when present) and all retained `ui_*` widgets inside `struct { ... } ui;` on `struct panels_<name>`, keeping domain/view state outside it so widget names never collide with state fields (`ex->ui.name` vs. `ex->selected`).
2. **Allocate `panel` & construct widgets via `ux_drawer_alloc` / `*_opts` macros**: Use `ux_drawer_alloc("Title", ui_panel_edge_right, w, min_w, max_w)` for left drawers (and `ui_panel_edge_left` for right drawers), `ui_panel_alloc_menu(dim)` for non-focus-stealing chrome, `ui_modal(...)` (`ux_view_state.modal = &ex->ui.modal`, leaving `.panel = nullptr`) for on-demand modal views, or omit `panel` for `ux_slot_back` canvas views. Construct widgets via `ui_button(...)`, `ui_input(...)`, etc., tagging `.id` for automatic `ux_elem_rect()` lookup and `.tooltip` for automatic hover tooltips.
3. **Assemble layout & focus via `ui_layout_build(panel)`**: Compose `ui_form`/`ui_field`/`ui_header`/`ui_rule`, `ui_col`, `ui_row`, `ui_grid`, `ui_section`, `ui_sep_section`, `ui_item`, `ui_rect_slot`, and `ui_spacer` once in `init`. `ui_layout_build(panel)` wires `w->panel` / `w->tree`, drives automatic `Tab`/`Shift+Tab` cycling, and lets `ui_panel_free(panel)` tear down all tree-owned widgets and `ui_scroll` containers automatically.
4. **Drive updates via `.topics` + `fn.sync`, and respect event/render contracts**:
   - Declare `.topics = session_topic_* | ux_topic_*` and sync retained widgets inside `fn.sync(state, dirty)` (polling retained controls via `ui_input_poll()`, `ui_slider_poll()`, `ui_color_poll()`, and rebuilding lists/trees via `ui_list_rebuild()` / `ui_tree_rebuild()`).
   - `ux_event()` calls `ui_panel_event_push()` before `fn.event()` and `ui_panel_event_pop()` afterward—never call `ui_panel_event()` inside `fn.event()`.
   - `ux_render()` calls optional `fn.layout(state->state, panel_rect)` before `ui_panel_render(state->panel, panel_rect)`, then optional `fn.render(state->state, inner)`.
   - Avoid one-off per-widget style/RGBA overrides in `src/panels/`; repeated visual states belong in `ui_st` (`src/ui/ui_style.c`) or dedicated `ui_*` widgets.
5. **Teardown & `.fn.elem`**: Free standalone overlays (`ui_modal_free()`, `ui_dialog_free()`, `ui_file_dialog_free()`) if any, then call `ui_panel_free(ex->ui.panel)` and `mem_free(ex)`. Only implement `.fn.elem` when exposing custom non-widget sub-rects:

```c
struct panels_example
{
    struct
    {
        struct ui_panel *panel;
        struct ui_input name;
        struct ui_button apply;
    } ui;

    uint64_t selected;
};

static void panels_example_init(struct ux_view_state *state)
{
    struct ui_panel *panel = ux_drawer_alloc(
            "Example", ui_panel_edge_left, 300, 240, 420);

    struct panels_example *ex = mem_alloc_t(ex);
    *ex = (struct panels_example) {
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
        .topics = session_topic_map_meta,
        .panel = panel,
        .fn = {
            .free = panels_example_free,
            .show = panels_example_show,
            .hide = panels_example_hide,
            .sync = panels_example_sync,
            .event = panels_example_event,
        },
    };
}
```
And add `panels_example_init` to `panels_register()` in `src/panels.c`.

### 3. Add Coverage & Update Docs

- Add tests in `test/panels/` (`test/panels_test.c`) for panel views, or `test/ux/` (`test/ux_test.c`) for chrome views, using `panels_test_begin()` / `ux_test_begin()` or `engine_init_headless()`:
  - `ux_view_parse()` / `ux_view_str()` round-trip.
  - Visibility transitions (`ux_show`, `ux_show_slot`, `ux_hide`, `ux_toggle`, `ux_reset`, and slot eviction if dockable).
  - `ux_elem_rect()` and `ux_elem_pos()` after `engine_step()` (non-empty laid-out bounds inside `panel`, `rect_nil()` / `false` when hidden or unknown).
  - Widget interaction via `ux_script_run_mem()` (`(click left (pos <view>.<elem>))`).
- Update the Files table and view inventory in `src/panels.md` (or `src/ux.md`).

## Verification

1. **Mutation check**: Temporarily break a visibility guard, slot assignment, or `.fn.elem` branch, confirm `make test-panels` (or `make test-ux`) fails cleanly, then revert (`git checkout -- <file>`).
2. **Suite, sanitizer, Valgrind, and full gate**:
   ```sh
   make test-panels
   make san-panels
   make valgrind-panels
   make check
   ```
