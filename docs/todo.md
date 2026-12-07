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

## Lighting — 2D Lighting, Visibility & Height-Aware Shadows

*Approved design & header spec: [`algos/lighting.html`](../algos/lighting.html#sec6-spec).*

- **`[neon]` CPU 2D visibility polygon (`geom/vis`)**:
  - Implement phase-split angular-sweep 2D visibility in `src/geom/vis.h`,
    `src/geom/vis_prep.c`, and `src/geom/vis.c` (reusing `utils/avlx.h`,
    `geom_arc_steps()`, and [`struct poly`](../src/geom/poly.h)): segment
    helpers (`vis_seg_add`, `vis_seg_add_path`, `vis_seg_add_poly`) and
    `vis_poly()` handling crossing, shared-endpoint, and collinear walls,
    `bounds`/`max_radius`, and optional cone `spread` -> CW `struct poly`.
  - Add isolated unit tests and a PRNG + AFL++ fuzz suite (`vis_fuzz`) in
    `test/geom/vis_test.c`.
- **`[neon]` GPU 2D lighting, shadows, AO & HDR compositing (`engine/light`)**:
  - Implement reusable `struct render_light` in `src/engine/light.h`,
    `src/engine/light_gl.c`, `src/engine/light_cull.c`, and
    `src/engine/light.c` plus 5 embedded GLSL 450 shaders (`light_height`,
    `light_mip`, `light_ao`, `light_accum`, `light_composite`) in
    `res/shaders/`:
    - **Light types**: Ambient (outdoor/indoor via optional `R8` `roof_mask`),
      global directional sun/moon, point, and spotlight cone, with smooth power
      and TTRPG dual-zone bright/dim 2D horizontal falloff (`z` drives 3D shadow
      projection, receiver clearance, and soft tip fade).
    - **Wall occluders**: Full-height and finite-height segments (`path`/`poly`
      helpers), 64-bit projected-emitter soft penumbras from `source_radius`
      (`0` -> 1 px AA hard edges), RGB tint/opacity (`T_glass`), and per-wall
      light-bleed offset (`b_wall`), CPU-culled into `std430` SSBOs.
    - **Object-layer shadows**: Padded (`overscan`) `RG16F` height/opacity
      buffer with `GL_MAX` blending (per-object `tex`/`poly` + uniform-height
      RGBA `render_target` adapter), `2x2 max()` mip pyramid + top `1x1`
      `h_max`, and jittered coarse-to-fine 3D raymarching with receiver testing.
    - **Contact AO, caching & HDR compositing**: 8-direction height + wall-base
      Contact AO cached in `R8`, granular domain dirty flags
      (`walls`/`objs`/`srcs`/`dyn` + lazily-allocated `static_lightmap`),
      software-GL quality knobs (`scale`, `disable_obj_shadows`,
      `disable_contact_ao`, `hard_wall_shadows`, `max_march_steps`), `RGBA16F`
      instanced additive accumulation, and max-channel identity-knee
      (`k = 0.80`) rational soft-shoulder tone mapping + exposure.
  - Add headless EGL pixel/regression tests, shader validation (`make shaders`),
    and sanitizer/Valgrind coverage in `test/engine/light_test.c`.
- **`[neon]` Interactive lighting sandbox, visual capture & AFL++ hardening (`ux`)**:
  - Add an interactive lighting sandbox view/scene in `src/ux/` (alongside
    [`src/ux/ux_showcase.c`](../src/ux/ux_showcase.c)) demonstrating walls
    (full/finite/tinted/bleed), mixed-height objects, indoor `roof_mask`,
    contact AO, sun + static/dynamic lights, quality toggles, and live
    mouse-drag inspection.
  - Add headless `ux_script` visual regression captures via `ui-capture` and run
    an AFL++ fuzz/fix loop on `vis_fuzz` until clean.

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
