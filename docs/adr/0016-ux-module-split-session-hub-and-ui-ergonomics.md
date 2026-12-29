# ADR-0016: 4-Layer UX Module Split, Headless `session` Hub & `ui` Ergonomics

| Field | Value |
| :--- | :--- |
| **Date** | 2026-12-17 |
| **Status** | Accepted |
| **Modules** | [`src/session.md`](../../src/session.md), [`src/chrome.md`](../../src/chrome.md), [`src/panels.md`](../../src/panels.md), [`src/editor.md`](../../src/editor.md), [`src/ui.md`](../../src/ui.md), [`src/engine.md`](../../src/engine.md) |
| **Refines** | [ADR-0004](0004-ui-visual-language-and-layout.md), [ADR-0007](0007-editor-workspace-chrome.md), [ADR-0015](0015-workspace-chrome-profiles-and-ux-layout.md) |

## Context

After completing the Workspace chrome and drawers
([ADR-0015](0015-workspace-chrome-profiles-and-ux-layout.md)), `src/ux.c` grew to
~18.1k LOC across 40 `.c` files compiled as one unity translation unit—before any of
the nine drawing tools (`Curves`, `Areas`, `Brush`, `Props`, `Lighting`, `Persist`)
have been implemented. Four concrete structural issues emerged:

1. **Monolithic `struct chrome_editor` god-object & back-references**:
   `src/chrome/editor/editor.c` bundled headless document/history/preset state,
   drawer/assets-pick orchestration, `new_map`/`prefs` modals, and the
   canvas/camera/blur renderer. `src/chrome/chrome.c` reached back into
   `chrome_editor_*` for commands and `chrome_reset()`, `chrome_toggle()`
   special-cased `chrome_view_shortcuts`, and `editor.c` polled
   `chrome_editor_reconcile_drawers()` in five places to notice panel closes.
2. **Hidden upward cycles**: `src/ui.c` included `chrome.h` solely for
   `ui_clipboard.c` calling `chrome_log()`, and `src/engine.c` included `chrome.h`
   directly for `chrome_init`/`event`/`render`/`close`.
3. **Coarse pull-based state sync**: Every panel checked
   `last_map_gen`/`last_hist_gen`/`last_view_gen` in `show()`, `event()`, and
   `layout()`, relying on fragile `self_commit`, `prev_foc_*`, `foc_*_id`, and
   `was_capturing` workarounds.
4. **High per-view boilerplate**: Tool metadata was duplicated across three tables;
   views repeated 50+ write-once static `ui_label`/`ui_sep` struct fields, 23-field
   `chrome_grid_form_ids` string tables, manual `owns_menu` + `hide`/`free` popup
   closing, and bespoke `elem`/`elem_list` lookup for `"menu"`, `"color_swatch"`,
   and `"color_popover"`.

## Decision

1. **Enforce a strict 4-layer unity DAG** matching `Makefile`'s
   `src/%.c -> $(PREFIX)/obj/%.o` rule (with zero upward cycles):
   - Break `ui -> chrome` via `ui_set_log_fn()` and `engine -> chrome` via
     `struct engine_host` (`engine_set_host()`).
   - **`session` (`src/session/`)**: Pure headless workspace state hub (`map`,
     `hist_tree`, history-backed mutators, presets/default layers, `assets_db` +
     `assets_ctx` + `selected_asset` + live-audition `pick`, active `tool` +
     `session_tool_info`, selection, viewport toggles, numeric camera/cursor,
     `session_tick()`). Zero `ui`/`engine` includes; `test/session` links without
     `ui`/`chrome`/`panels`/`editor`.
   - **`chrome` (`src/chrome/`)**: Generic slot/view/modal host
     (`chrome_register()`, `chrome_show_arg()`, `struct ui_modal *modal`,
     `chrome_drawer_alloc()`), synchronous `chrome_workspace` orchestrator
     (tool/drawer/assets-pin/pick/scope/titlebar/global commands—eliminating
     `reconcile_drawers()`), `cmds.toml` / `cmd_cfg`, `rail`, `status`, `shortcuts`,
     `script`, and shared cross-module widget `chrome_asset_slot` (while
     `panels_grid_form` lives internally in `src/panels/grid_form.{h,c}`).
   - **`panels` (`src/panels/`)**: Standalone drawers & modals (`map`, `scene`,
     `history`, `assets`, `new_map`, `prefs`, `showcase`, `light`). Sibling views
     never call each other—only `session` and `chrome`.
   - **`editor` (`src/editor/`)**: Canvas input (`pan`/`zoom`/`ruler`), GPU map/blur
     renderer, `chrome_view_tool` host panel (toggling per-tool retained subtrees
     via `ui_node_visible()`), and `struct editor_tool_ops` vtable under
     `src/editor/tools/`.
   - **`locus` (`src/locus.c`)**: Thin top-level binder calling `session_init()` →
     `chrome_init()` → `panels_register()` → `editor_register()` → `chrome_reset()`
     and attaching `engine_set_host()`.

2. **Typed topic dirty sync**:
   - `session` emits a `uint32_t` bitmask of fine-grained `session_topic_*` flags
     (`map_meta`, `levels`, `layers`, `entities`, `history`, `tool`, `selection`,
     `assets`, `catalog`, `pick`, `viewport`, `cursor`, `presets`) to an
     `on_change(mask)` hook registered by `chrome` (which folds in
     `chrome_topic_slots` and `chrome_topic_cmds` and triggers `engine_redraw()`).
   - Views declare `.topics` and `.fn.sync(void *state, uint32_t dirty)` on
     `struct chrome_view_state`. `chrome` accumulates
     `view->dirty |= mask & view->topics` and flushes `fn.sync` on `chrome_show()`,
     before `fn.event()`, and before `fn.layout()`/`render()`.

3. **First-class modal views & clean element addressing**:
   - `new_map`, `prefs`, and `shortcuts` all attach a `struct ui_modal *modal`
     directly to `struct chrome_view_state` and open via `chrome_show()` /
     `chrome_show_arg()`, keeping `ui_modal_open()` before `fn.show_arg()` so
     `ui_focus_save()` captures pre-modal focus safely.
   - Standardize element IDs (`new_map.*`, `prefs.*`, `rail.menu_btn`,
     `<color_id>.swatch`, `<color_id>.popover`, `menu`, `modal`) across views,
     tests, and capture scripts.

4. **High-leverage `ui` event, popup, & form DSL primitives**:
   - `ui_input_poll()` (`changed | submitted | blurred | cancelled`, with
     `cancelled` mutually exclusive with `blurred`) + focus-safe `ui_input_sync()`;
     `ui_slider_poll()` and `ui_color_poll()` (`changed | done`, latching `done`
     across `ui_color_pop`'s overlay-before-panel event order).
   - UB-free `ui_menu` panel ownership via an explicit nullable `struct ui_panel *`
     parameter on `ui_menu_begin()` / `ui_menu_begin_anchored()`, enabling automatic
     menu/color popup teardown in `ui_panel_hide()`/`free()` and automatic `"menu"`
     / `<id>.swatch` / `<id>.popover` lookup in `ui_panel_elem()`/`list_ids()`.
   - Tree-owned static leaves (`ui_text()`, `ui_header()`, `ui_rule()`),
     `ui_form(lbl_w)` + `ui_field("Label", &widget)`, non-relocating slab-backed
     container `.id_prefix` (retiring `chrome_grid_form_ids`), and
     `ui_list_rebuild()` / `ui_tree_rebuild()` scroll-preserving guards.

5. **1:1 test suite split**:
   - Split tests into `test/session_test.c` (pure headless), `test/chrome_test.c`,
     `test/panels_test.c`, and `test/editor_test.c`.

## Alternatives Considered

- **Single `ux` TU with internal subfolders only**: Avoids `Makefile` changes, but
  leaves compile times coupled across ~18k+ growing LOC and fails to enforce acyclic
  header/linker boundaries.
- **Synchronous push pub-sub callbacks from `session` into views**: Risks re-entrant
  widget/list mutations mid-event and wasted rebuilds on hidden panels; deferred
  per-view dirty bitmasks give exact granularity with zero re-entrancy hazards.
- **Keeping `assets_db` in `panels/assets` and camera in `editor` bridged by
  hooks**: Preserves sibling coupling, misses `assets_db_poll()` when the Assets
  drawer is closed, and complicates future `Persist` session restore.
- **Dynamic `ui_layout_rebuild()` on tool switches**: Detaches widgets without
  freeing and discards per-tool scroll/section state; toggling retained per-tool
  subtrees via `ui_node_visible()` is simpler and zero-churn.

## Consequences

- **Positive**: Editing a drawing tool recompiles only `editor.o`; `session` is
  unit- and fuzz-testable without GL/UI; views drop `last_*_gen`, `self_commit`,
  `prev_foc_*`, `was_capturing`, manual popup cleanup, `chrome_grid_form_ids`, and
  dozens of write-once label struct fields.
- **Tradeoff**: Adds three top-level unity modules (`session`, `panels`, `editor`)
  and updates internal test/capture element IDs (`editor.prefs_*` → `prefs.*`,
  `rail.menu` → `rail.menu_btn`, `color_swatch` → `<id>.swatch`).
