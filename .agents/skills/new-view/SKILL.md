---
name: new-view
description: Scaffolds and registers a concrete UX view in src/panels/ (or core chrome in src/chrome/) following Locus's slot, retained ui_layout DSL, focus, and element-lookup contracts. Use when adding a new application view or panel and writing panels_test or chrome_test coverage.
---

# New View

Implement standalone drawers/modals in `src/panels/<name>/` (e.g.,
`src/panels/scene/`, `src/panels/history/`, `src/panels/showcase/`,
`src/panels/assets/`, `src/panels/light/`), core chrome in `src/chrome/<name>.c`,
and canvas/tools in `src/editor/`. Register views in `chrome.views[chrome_view_len]`
via `chrome_register()` from `panels_register()` (or `chrome_init()` /
`editor_register()`), and test them in `test/panels_test.c`, `test/editor_test.c`,
or `test/chrome_test.c`.

## Architecture & Key Types (`src/chrome/chrome.h`, `src/chrome/chrome.c`)

- **Registry struct**: `struct chrome_view_state` (fields: `state`, `view`, `slots`,
  `scope`, `topics`, `dirty`, `no_auto_show`, `default_back`, `panel`, `modal`,
  `fn.{free,show,hide,show_arg,sync,event,layout,render,elem,elem_list}`).
- **Fixed chrome vs. slots vs. modal views (`enum chrome_slot`)**:
  - `chrome_slot_nil` (`0`), `no_auto_show = false`: Fixed chrome
    (`chrome_view_rail`, `chrome_view_status`); shown automatically by
    `chrome_reset()` and toggled directly via `state->panel`.
  - `chrome_slot_nil` (`0`), `no_auto_show = true` (auto-set when
    `modal != nullptr`): On-demand modal views (`chrome_view_shortcuts`,
    `chrome_view_new_map`, `chrome_view_prefs`); skipped by `chrome_reset()`
    auto-show, leave `.panel = nullptr` and set `.modal = &s->modal`, so
    `chrome_show_arg()` calls `ui_modal_open()` before `fn.show_arg`/`fn.show`
    (capturing pre-modal focus) and delegates element lookup through
    `ui_modal_elem()`.
  - Dockable bitmask: `chrome_slot_back` (`1U << 0`), `chrome_slot_right`
    (`1U << 1`), `chrome_slot_left` (`1U << 3`). `chrome_show()` occupies the first
    empty slot bit or evicts the lowest-set bit slot.
- **Automatic & custom element lookup**: `chrome_elem_rect()` and
  `chrome_elem_pos()` resolve `""` and `"panel"` via `state->panel->w.r`,
  automatically search `ui_layout_elem_rect(&state->panel->layout, elem)` for
  visible widgets with `.id`, and fall back to optional
  `.fn.elem(void *, struct str elem)` only for sub-rects (tabs, color swatches,
  canvas, active overlays).

## Step-by-Step

### 1. Register Enum & Initializer

1. Add `chrome_view_<name>` before `chrome_view_len` in `enum chrome_view` (`src/chrome/chrome.h`).
2. Add its string name in `chrome_view_str()` (`src/chrome/chrome.c`);
   `chrome_view_parse()` scans `1..chrome_view_len - 1` automatically.
3. Define `static void panels_<name>_init(struct chrome_view_state *);` in
   `src/panels/<name>/<name>.c` (or declare `void chrome_<name>_init(...)` in
   `src/chrome/chrome.h` for core chrome).
4. `#include` the file(s) (`ui.c`, cohesive feature `.c` files, and `<name>.c`) in
   `src/panels.c` (or `src/chrome.c` for core chrome) and add `panels_<name>_init`
   to `panels_register()` (or call `chrome_register()` in `chrome_init()`).

### 2. Author `src/panels/<name>/<name>.c` (or `src/chrome/<name>.c`)

Keep all `#include`s out of submodules (managed in `src/panels.{h,c}` or
`src/chrome.{h,c}`) and keep internal helpers/callbacks `static`.

1. **Group UI widgets in an anonymous `ui` struct**: Place `struct ui_panel *panel`
   (when present) and all retained `ui_*` widgets inside `struct { ... } ui;` on
   `struct panels_<name>`, keeping domain/view state outside it so widget names
   never collide with state fields (`ex->ui.name` vs. `ex->selected`).
2. **Allocate `panel` & construct widgets via `chrome_drawer_alloc` / `*_opts`
   macros**: Use
   `chrome_drawer_alloc("Title", ui_panel_edge_right, w, min_w, max_w)` for left
   drawers (and `ui_panel_edge_left` for right drawers), `ui_panel_alloc_menu(dim)`
   for non-focus-stealing chrome, `ui_modal(...)`
   (`chrome_view_state.modal = &ex->ui.modal`, leaving `.panel = nullptr`) for
   on-demand modal views, or omit `panel` for `chrome_slot_back` canvas views. Store
   drawer/modal/control layout dimensions (`unit`, `struct dim`) in `panels_st`
   (`src/panels/style.{h,c}`) or `chrome_st` (`src/chrome/style.{h,c}`) rather than
   file-local `constexpr` metrics (enforced by `style_metrics`). Construct widgets
   via `ui_button(...)`, `ui_input(...)`, etc., tagging `.id` for automatic
   `chrome_elem_rect()` lookup and `.tooltip` for automatic hover tooltips:
   - **Typed `ui_menu` item IDs**: When a `ui_menu` mixes `ui_cmd_t` (`uint32_t`)
     items with custom non-command items, define a typed
     `enum <view>_menu_id : uint64_t` anchored at `(uint64_t) UINT32_MAX + 1ULL`
     (see `src/chrome/rail.c`, `src/panels/assets/ui.c`)—never use raw hex
     `constexpr uint64_t` magic numbers.
   - **Do not repeat shortcut suffixes in `.tooltip` when `.cmd` is bound**:
     `ui_button` / `ui_checkbox` appends the live shortcut `(K)` automatically;
     write `.tooltip = "Rectangle"` (never `"Rectangle (R)"`).
   - **Logarithmic sliders for scale/multiplier ranges**: Any multiplicative slider
     spanning `< 1.0` to `> 1.0` (e.g. `0.1..8.0`) must set `.log = true` so
     sub-`1.0` values stay easy to select.
   - **Bounded scrollable dynamic lists**: Cap dynamic item lists inside a
     scrollable container with unobstructed scrollbar drag/click and full-row click
     + hover highlight (extending across the row up to trailing action buttons, not
     just the icon/label text).
3. **Assemble layout & focus via `ui_layout_build(panel)`**: Compose
   `ui_form`/`ui_field`/`ui_header`/`ui_rule`, `ui_col`, `ui_row`, `ui_grid`,
   `ui_section`, `ui_sep_section`, `ui_item`, `ui_rect_slot`, and `ui_spacer` once
   in `init`. `ui_layout_build(panel)` wires `w->panel` / `w->tree`, drives
   automatic `Tab`/`Shift+Tab` cycling, and lets `ui_panel_free(panel)` tear down
   all tree-owned widgets and `ui_scroll` containers automatically.
   - **Composable sub-views / editor tools**: When a component renders inside a host
     panel (e.g., `src/editor/tools/*.c`), own a standalone `struct ui_layout_tree`
     initialized with `ui_layout_tree_init(&t->layout, nullptr)` and built via
     `ui_layout_build_tree(&t->layout)`, mount it in the host with
     `ui_sublayout(sub, .id_prefix = "...")` / `ui_layout_set_sublayout()`, and free
     all its widgets in one call via
     `ui_layout_free_widgets(&t->layout); ui_layout_tree_free(&t->layout);` instead
     of manually freeing each widget field.
   - **Collapsible sections & contextual help**: Group dense inspector tabs into
     collapsible `ui_section(...)` blocks (keeping rarely tuned controls collapsed
     by default) and attach `ui_help(...)` (`?`) tooltips for non-obvious options.
     When a mode or kind filter restricts valid choices, disable incompatible
     sibling controls rather than leaving them clickable.
4. **Drive updates via `.topics` + `fn.sync`, and respect event/render contracts**:
   - Declare `.topics = session_topic_* | chrome_topic_*` and sync retained widgets
     inside `fn.sync(state, dirty)` (polling retained controls via
     `ui_input_poll()`, `ui_slider_poll()`, `ui_color_poll()`, and rebuilding
     lists/trees via `ui_list_rebuild()` / `ui_tree_rebuild()`). For continuous
     coalesced undo edits, declare an `enum <view>_ckey : uint64_t` seeded via
     `hist_ckey(session_ckey_ns_<mod>, 1)`—never invent raw hex constants.
   - `chrome_event()` runs `ui_panel_event()` before `fn.event()` and
     `ui_panel_event_consume()` afterward—never call `ui_panel_event()` inside
     `fn.event()`.
   - `chrome_render()` calls optional `fn.layout(state->state, panel_rect)` before
     `ui_panel_render(state->panel, panel_rect)`, then optional
     `fn.render(state->state, inner)`.
   - Avoid one-off per-widget style/RGBA overrides in `src/panels/`; repeated visual
     states belong in `ui_st` (`src/ui/ui_style.c`) or dedicated `ui_*` widgets, and
     layout dimensions belong in `panels_st` (`src/panels/style.{h,c}`) /
     `chrome_st` (`src/chrome/style.{h,c}`).
   - **Modal inline sub-rows & async jobs**: Inside a `ui_modal`, `ui_input`
     suppresses `ui_input_ev_cancelled` because `ui_overlay_active()` is true; any
     expandable inline sub-row (`Save As`, `New Folder`) must consume
     `ev_key_press(ev_key_escape, ev_mods_nil)` in the modal's `event` callback so
     `Escape` closes only the sub-row rather than dismissing the whole modal. While
     a modal runs an active multi-frame/background job, set
     `ui_modal_panel(&m)->closable = !busy` so titlebar `X` and `Escape` cannot
     silently abort work.
   - **Units & shared sub-forms**: Display explicit units on every non-grid-cell
     physical/world measurement following the global `Imperial`/`Metric` preference
     (keeping `PPI` in both modes) without baking display units into domain structs
     or presets. Reuse real-world and paper unit conversion helpers from `src/map/`
     (`map_unit_convert()`, `map_in_to_paper_unit()`, `map_paper_unit_to_in()`)
     instead of writing local conversion functions in `panels` or `editor`. Factor
     multi-widget forms shared by `>= 2` views/modals into a single retained
     sub-form helper (e.g., `src/panels/grid_form.c`) rather than duplicating
     controls.
5. **Teardown & `.fn.elem`**: Free standalone overlays (`ui_modal_free()`,
   `ui_dialog_free()`, `ui_file_dialog_free()`) if any, then call
   `ui_panel_free(ex->ui.panel)` and `mem_free(ex)`. Only implement `.fn.elem` when
   exposing custom non-widget sub-rects:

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

static void panels_example_init(struct chrome_view_state *state)
{
    struct ui_panel *panel = chrome_drawer_alloc(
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

    *state = (struct chrome_view_state) {
        .state = ex,
        .view = chrome_view_example,
        .slots = chrome_slot_right,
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

- Add tests in `test/panels/` (`test/panels_test.c`) for panel views, or
  `test/chrome/` (`test/chrome_test.c`) for chrome views, using
  `panels_test_begin()` / `chrome_test_begin()` or `engine_init_headless()`:
  - `chrome_view_parse()` / `chrome_view_str()` round-trip.
  - Visibility transitions (`chrome_show`, `chrome_show_slot`, `chrome_hide`,
    `chrome_toggle`, `chrome_reset`, and slot eviction if dockable).
  - `chrome_elem_rect()` and `chrome_elem_pos()` after `engine_step()` (non-empty
    laid-out bounds inside `panel`, `rect_nil()` / `false` when hidden or unknown).
  - Widget interaction via `chrome_script_run_mem()` (`(click left (pos <view>.<elem>))`).
  - Register any new drawer, modal, or editor tool view in the Tab-cycling smoke
    tests (`drawers_tab_cycle_smoke` in `test/panels/drawers_test.c` or
    `editor_tab_cycle_smoke` in `test/editor/select_objects_test.c`) to verify
    forward `Tab`, reverse `Shift+Tab`, focus containment, and dynamic show/hide
    transitions.
  - For views using `ui_section` + popovers (`ui_color`, `ui_dropdown`), assert that
    collapsing a section clears child focus, closes open popovers via
    `*_close_popup()` without breaking subsequent opens (never calling subsystem
    `*_close()`), and clamps `scroll.off`.
- Update the Files table and view inventory in `src/panels.md` (or `src/chrome.md`).

## Verification

1. **Mutation check**: Temporarily break a visibility guard, slot assignment, or
   `.fn.elem` branch, confirm `make test-panels` (or `make test-chrome`) fails
   cleanly, then revert (`git checkout -- <file>`).
2. **Suite, sanitizer, Valgrind, and full gate**:
   ```sh
   make test-panels
   make san-panels
   make valgrind-panels
   make check
   ```
