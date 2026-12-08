# Working List & Backlog (`todo.md`)

Ordered execution plan to shore up Locus's foundations before building the map
editor. Each stage heading starts with a short, descriptive name representing
the work (e.g. `Render`, `Editor`), used as the branch name (lowercase) and
commit prefix (`<Stage>: ...`). Remove items once completed (delete the stage
section when empty). Tasks are tagged by execution tier (see
[`AGENTS.md`](../AGENTS.md) and
[`stage-loop`](../.agents/skills/stage-loop/SKILL.md)):

- **`[hydrogen]`** (`flash_lite`): Pure mechanical deletions, include sweeps,
  renames, syntax/attribute passes, and formatting runs.
- **`[neon]`** (`flash`): Nontrivial C implementation, build/Makefile wiring,
  bug fixes, unit test authoring, and mutation verification.
- **`[design]`** (`pro` / Carbon `high`): Architectural spike, API header spec,
  or naming table settled with human approval before handing implementation off
  to `[neon]` or `[hydrogen]`.

---

## UI — Modernize UI Toolkit & Visual Review Gate

Visual language settled in [`docs/visual.md`](visual.md) (dark drafting-table,
compact precision-tool Option A: `r=3px`, `ctrl_h=26px`, `pad=8px`, zero LLM UI
smells). Keep steady-state frames allocation-free (value-embedded widgets,
panel-owned pooled layout nodes, borrowed static strings/tooltips, `const` style
pointers, recycled scratch buffers). Defer `ux.c` safe-area slot rework and
movable panels (only modals float; panel resizing uses `ui_splitter`).

- **`[neon]` Implement new editor & desktop widgets**:
  - `ui_checkbox`, `ui_sep` (auto-oriented hairline), `ui_section` (collapsible
    inspector block), `ui_progress` (determinate & motivated indeterminate via
    `engine_wake_at()`), and `ui_splitter` (draggable pane resizer with min/max
    clamp and double-click reset).
  - `ui_slider`: unified Blender-style numeric bar / scrubber (bounded fill bar
    + unbounded drag scrubber, `Shift` fine / `Ctrl` snap, click/double-click
    inline numeric edit).
  - `ui_menu` + shared pooled `ui_context_menu` (icons, structured `ui_shortcut`
    match/format hints, checkable/radio items, disabled/danger states,
    separators, keyboard nav, nested submenus) and `ui_dropdown` backed by
    `ui_menu`.
  - `ui_color`: swatch (+ optional hex input) opening an overlay popover with
    GPU `render_mesh()` 2D SV square, Hue/Alpha bars, RGB/HSV/Hex inputs,
    caller-curated swatch presets, and recent colors.
  - `ui_modal` (dimmed backdrop, focus trap, confirm/alert helpers) and
    `ui_file_dialog` (Open File, Save File, Pick Folder; editable
    path/breadcrumb bar, Quick Places sidebar, extension filter dropdown,
    hidden-files toggle, New Folder, and Save overwrite confirmation).
- **`[neon]` Minimal `ux` migration, `ux_showcase`, & visual review `ux_script` suite**:
  - Update [`ux_toolbar.c`](../src/ux/ux_toolbar.c) and
    [`ux_light.c`](../src/ux/ux_light.c) cleanly onto the new APIs (icon buttons,
    shared toggle buttons, tooltips; no `ux.c` safe-area rework).
  - Expand [`ux_showcase.c`](../src/ux/ux_showcase.c) to exercise every widget,
    collapsible section, splitter, context menu, color picker (with curated
    lighting presets), modal, and file dialog.
  - Add isolated unit tests (`test/ui/*_test.c`) and a curated headless
    `ux_script` capture suite covering all widgets, popups/modals, states (idle,
    hover, focus, active, disabled, scrolled, tooltip), and `1x`/`2x` HiDPI
    scales audited against [`docs/visual.md`](visual.md).

---

## Editor — Locus Editor Roadmap (Post-Foundation)

*Parked until foundation stages above are complete:*

- **User config & window state persistence (`~/.locus/config`)**: Save and
  restore window position, size, maximized/windowed state, and monitor across
  sessions using `utils/config` so Locus re-opens where it was last closed
  (with safe clamping when monitors change).
- **Command & keybinding registry (`ux`)**: Centralized scoped keyboard
  shortcuts (global, canvas/tool, and panel scopes) backed by `ui_shortcut` so
  menus, buttons, and tooltips stay in sync with active bindings; auto-suppress
  unmodified shortcuts during text input, detect conflicts, persist user
  remappings in `~/.locus/config`, and provide a `?` shortcut reference modal.
- **Grid + print DPI coordinate system (`editor/coord`)**: Replace Legion's
  `top.area.sector` `struct coord` (`src/editor/coord.{h,c}`, including its
  `1 <<` shift-width and half-open/closed rect bugs) with a print-map coordinate
  model based on grid squares and target DPI.
- **Spatial index (`qtree`)**: Repair or rewrite uncompiled
  `src/utils/qtree.{h,c}` around the new coordinate system with isolated unit
  tests.
- **Canvas & viewport (`editor` + `ux_view_editor`)**: Panning,
  cursor-anchored zoom, grid overlay, and world <-> screen projection.
- **Layer management**: Ordered layer stack + inspector panel (visibility,
  lock, opacity, reordering, groups).
- **Assets database**: Built-in + `~/.locus` asset scanner/index, dynamic
  texture loading, and searchable browser panel.
- **Curves & patterned strokes (`engine/render`)**: Bézier/spline flattening
  into anti-aliased extruded triangle ribbons with arc-length repeating textures
  and curved area boundaries on top of `geom` and `render_poly()`/`render_path()`.
- **Core map primitives & tools**:
  - **Areas** (polygon/rect/freeform rooms & terrain, holes, textured fills)
  - **Lines** (walls, paths, variable-width textured strokes, occluder flags)
  - **Objects** (transformed stamp instances)
  - **Texts** (scalable map labels & annotations)
  - **Lighting & Shadows** (light placement/editing tools, occluder flags, and
    light/object height properties built on the `Lighting` renderer stage)
- **Save format (`docs/format.md`), undo/redo, & export**: Specify human-readable
  `.locus` `utils/config` S-expression schema in `docs/format.md`, wire command
  history + toolbar New/Open/Save, and implement print-DPI PNG + VTT wall/light
  export.
