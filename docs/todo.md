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

## Assets — Embedded SVG & Icon Asset Library

- **`[design]` SVG rasterization & embedded icon/asset library**:
  - Evaluate SVG rasterization options (lightweight C library vs. build-time
    rasterized assets) and design an embedded/runtime icon & UI asset library
    API for pulling crisp DPI-scaled icons (atlas/texture caching, tintable
    monochrome vs. multicolor icons, 1×/2× HiDPI scaling, and `res/` `#embed` /
    `Makefile` pipeline).
- **`[neon]` Implement embedded icon/asset library & verification**:
  - Implement the approved SVG/icon asset library, populate an initial set of
    UI/editor icons under `res/`, sync `res/res.md` and `add-resource`, and add
    unit + headless-GL pixel/HiDPI verification tests.

---

## UI — Modernize UI Toolkit & Visual Review Gate

- **`[design]` UI modernization, new editor widgets, & tooltips**:
  - Design image/icon support in [`ui_button`](../src/ui/ui_button.h) and
    [`ui_label`](../src/ui/ui_label.h) backed by the `Assets` icon library
    (icon-only, text-only, icon+text layout, tinting/disabled states).
  - Design universal tooltip support across all interactive widgets (revisiting
    optional tooltip fields on `struct ui_widget` vs. helper registration,
    accounting for static vs. dynamic text and struct size).
  - Design missing desktop/editor widgets leveraging the new SDF primitives:
    - **Progress bars** (determinate & indeterminate, for exports and background
      `worker` tasks).
    - **Modal dialog boxes** (dimmed backdrop, focus trap, confirm/cancel/alert
      flows for New Map, Export, and unsaved-changes prompts).
    - **Checkboxes & toggle buttons** (snap-to-grid, occluder flags, layer
      visibility/lock, active tool states; replace the temporary one-off button
      style overrides in [`ux_light_update_ui()`](../src/ux/ux_light.c) with the
      shared toggle widget / `ui_st` active style).
    - **Sliders & numeric scrubbers** (opacity, stroke width, rotation, light
      radius/height/intensity).
    - **Dropdown / combo selectors & popup/context menus** (blend modes, font
      faces, grid presets, right-click actions).
    - **Color swatches / color picker** (fills, tints, light/halo colors).
    - **Separators & collapsible inspector sections** (organizing dense tool and
      property panels).
  - Define visual refresh parameters in [`ui_style.c`](../src/ui/ui_style.c)
    using `render_rect()` SDF primitives (rounded corners, inset borders,
    spacing, focus/hover polish).
  - Design proper slot/safe-area layout in [`ux.c`](../src/ux/ux.c) so
    `ux_slot_back` views receive (or can query) the current-frame area
    unoccluded by `toolbar`, `status`, `left`, and `right` panels—replacing the
    ad-hoc sibling-panel probing in
    [`ux_light_compute_layout()`](../src/ux/ux_light.c).
  - Bake mock/non-GL fallback handling into the `ui`/`engine` rendering
    framework so `src/ux/` views never branch on `engine_has_gl()` directly
    (removing the guard in [`ux_light_render_canvas()`](../src/ux/ux_light.c)).
  - Look into improvements to the event interface
    ([`events.h`](../src/engine/events.h)) for cleaner, less boilerplate-heavy
    use in `ui` and `ux`.
  - Design contextual menus (right-click popups / context-sensitive action
    menus) and interactive panel resizing (draggable docked panel edges /
    splitter handles in [`ui_panel`](../src/ui/ui_panel.h)).
- **`[neon]` Implement UI modernization, new widgets, & visual review `ux_script` suite**:
  - Implement button/label icon support, universal tooltips, new widgets
    (progress bar, modals, checkboxes, sliders, dropdowns/menus, color picker,
    collapsible sections), slot/safe-area layout, non-GL framework fallback,
    event-interface polish, contextual menus & panel resizing, and
    rounded-corner / border styling across `src/ui/`, `src/ux/`, and
    `src/ux/ux_showcase.c`.
  - Create a curated set of headless `ux_script` capture scripts covering all
    widgets, modal overlays, states (idle, hover, focus, active, disabled,
    scrolled, tooltip), and 1×/2× HiDPI scales so they can be run routinely as
    part of the review gate.

---

## Editor — Locus Editor Roadmap (Post-Foundation)

*Parked until foundation stages above are complete:*

- **User config & window state persistence (`~/.locus/config`)**: Save and
  restore window position, size, maximized/windowed state, and monitor across
  sessions using `utils/config` so Locus re-opens where it was last closed
  (with safe clamping when monitors change).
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
