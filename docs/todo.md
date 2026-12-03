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

## Cleanup — Remove Binary Save Utils

- **`[neon]` Remove `utils/save*` and commit to readable `utils/config` formats**:
  - Delete `src/utils/save.h`, `src/utils/save.c`, `src/utils/save_mem.c`,
    `src/utils/save_file.c`, `test/utils/save_test.c`, and any container
    `*_save()` / `*_load()` binary serialization helpers across `src/utils/`
    (`bits`, `htable`, `hset`, `ring`, `vec*`, etc.) and their tests.
  - Keep `utils/config` / `utils/token` as the sole file serialization layer for
    human-readable project and config formats.
  - Sync affected docs (`docs/project.md`, `docs/architecture.md`,
    `src/utils.md`, `test/testing.md`, `AGENTS.md`).

---

## Meshes — Complex Shapes & Polygons with Holes

- **`[design]` Polygon triangulation with holes on `render_mesh()`**:
  - Design the CPU polygon-with-holes representation (outer contour + hole
    rings, winding rules, world-space tiled UV projection) and evaluate
    triangulation algorithms (ear-clipping with hole bridging vs. monotone
    partitioning) targeting `render_mesh()` in
    [`src/engine/render.h`](../src/engine/render.h).
  - Account for future integration with curved area boundaries and boolean
    union/subtract in the Editor stage.
- **`[design]` Ellipses (`engine/render` SDF primitive vs. mesh)**:
  - Evaluate adding a dedicated `quad_kind_ellipse` SDF primitive in
    [`res/shaders/quad_prim.frag`](../res/shaders/quad_prim.frag) +
    `render_ellipse()` in [`src/engine/render.h`](../src/engine/render.h)
    (exact `sdEllipse` vs. gradient-normalized SDF for uniform 1 px AA and inset
    strokes with rotation, fill/stroke/ring support) versus tessellating
    ellipses onto `render_mesh()` (needed if ellipses must support tiled
    textures, holes, or boolean ops).
- **`[neon]` Implement polygon-with-holes meshing, ellipses, & tests**:
  - Implement approved triangulation, `render_mesh()` submission helpers, and
    the chosen ellipse path with isolated unit, fuzz/AFL, and headless pixel
    tests covering concave shapes, nested/multiple holes, high-eccentricity
    rotated ellipses (AA & stroke uniformity), degenerate inputs, and repeating
    tiled textures.

---

## Lighting — 2D Lighting & Height-Aware Shadows

- **`[design]` Lighting & shadows learning artifact + renderer architecture**:
  - Start by generating an educational design artifact walking through 2D
    lighting and shadow techniques in OpenGL 4.5 (reviewed section-by-section
    before implementation).
  - Design renderer support for:
    - **Wall light occlusion** (wall segments blocking light via visibility
      polygons / shadow geometry / stencil masking).
    - **Object-layer shadows** (casting shadows from a rendered layer of
      objects / silhouettes).
    - **Height-aware shadow length** (using light height and object height to
      determine shadow projection length and soft falloff).
  - Settle concrete `engine/render` API specs, FBO/shader passes (`rgba16f`
    lightmap, `r8`/stencil shadow masks), and follow up with `[neon]` items.
- **`[neon]` Implement approved 2D lighting & shadow passes**:
  - Implement wall occlusion, object-layer shadow casting with height-driven
    shadow lengths, and HDR lightmap compositing in `src/engine/`, with
    headless pixel, visual `ui-capture`, and fuzz tests.

---

## UI — Modernize UI Toolkit, Icons & Visual Review Gate

- **`[design]` UI modernization, new editor widgets, SVG icons, & tooltips**:
  - Evaluate SVG rasterization options (lightweight C library vs. build-time
    rasterized assets) and design an embedded/runtime icon library API for
    pulling crisp DPI-scaled icons.
  - Design image/icon support in [`ui_button`](../src/ui/ui_button.h) and
    [`ui_label`](../src/ui/ui_label.h) (icon-only, text-only, icon+text layout,
    tinting/disabled states).
  - Design universal tooltip support across all interactive widgets (revisiting
    optional tooltip fields on `struct ui_widget` vs. helper registration,
    accounting for static vs. dynamic text and struct size).
  - Design missing desktop/editor widgets leveraging the new SDF primitives:
    - **Progress bars** (determinate & indeterminate, for exports and background
      `worker` tasks).
    - **Modal dialog boxes** (dimmed backdrop, focus trap, confirm/cancel/alert
      flows for New Map, Export, and unsaved-changes prompts).
    - **Checkboxes & toggle buttons** (snap-to-grid, occluder flags, layer
      visibility/lock, active tool states).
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
- **`[neon]` Implement UI modernization, new widgets, & visual review `ux_script` suite**:
  - Implement the approved SVG/icon library, button/label image support,
    universal tooltips, new widgets (progress bar, modals, checkboxes, sliders,
    dropdowns/menus, color picker, collapsible sections), and rounded-corner /
    border styling across `src/ui/` and `src/ux/ux_showcase.c`.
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
  and curved area boundaries on top of `render_mesh()` and the `Meshes` stage.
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
