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

## Geom — 2D Geometry, Curves, Paths, Booleans, & Ellipses

- **`[neon]` Scaffold `geom` TU, `geom/types`, & `geom/curve` + `curve_fuzz`**:
  - Wire `geom` into [`Makefile`](../Makefile) (`TEST`, `OBJECTS_LOCUS`), add
    `src/geom.{h,c}`, `src/geom/types.h` (`pt2`, `pt2_arr`, `rect2`, vector
    helpers), and `src/geom/curve.{h,c}` (adaptive `bulge`, `quad`, `cubic`,
    `catmull_rom`, `ellipse`, splitters, and `curve_quad_from_midpoint`).
  - Add `test/geom_test.c` and `test/geom/{types,curve}_test.c` with `curve_fuzz`
    for AFL++, mutation verification, and `make check`.
- **`[neon]` Implement `geom/path` builders & ribbon extrusion + `path_fuzz`**:
  - Implement `src/geom/path.{h,c}` (`struct path`, curve builders,
    `path_extrude()` with miter/bevel/round joins, miter limit, inner-corner
    clamp, butt/square/round caps, `center`/`left`/`right` one-sided alignment,
    and arc-length repeating UVs).
  - Add `test/geom/path_test.c` with `path_fuzz`, mutation verification, and
    `make check`.
- **`[neon]` Implement `geom/poly` & `geom/tri` triangulation + `tri_fuzz`**:
  - Implement `src/geom/poly.{h,c}` (`struct poly`, `struct poly_mesh`, curve
    builders, `poly_extrude_rings()`, area/bounds/contains) and
    `src/geom/tri.{h,c}` (`poly_triangulate()` with `[-1,+1]` normalization,
    convex `O(n)` fast-path + pentagram guard, rightmost-first Eberly hole
    bridging, 30-bit Morton Z-order for `n > 64`, and iterative 3-pass recovery).
  - Add `test/geom/{poly,tri}_test.c` with `tri_fuzz`, mutation verification,
    and `make check`.
- **`[neon]` Implement `geom/bool` 2D sweep-line booleans + `bool_fuzz`**:
  - Implement `src/geom/bool.{h,c}` (`poly_bool()` union/intersect/diff/xor and
    `poly_clean()` via Martinez-Rueda–Feito sweep-line on `2^30` quantized
    `int64_t` grid with `__int128` predicates/splits, coincident wall rules,
    sharpest-turn + pinch-split contour chaining, and hard split cap).
  - Add `test/geom/bool_test.c` with `bool_fuzz`, mutation verification, and
    `make check`.
- **`[neon]` Wire `engine/render` & `quad_prim.frag` (`render_ellipse`, `render_poly*`, `render_path*`, `wrap_x`/`wrap_y`)**:
  - Replace `.wrap` with `.wrap_x, .wrap_y` in
    [`src/engine/render.h`](../src/engine/render.h) and
    [`src/engine/textures.c`](../src/engine/textures.c) so path textures repeat
    on X while clamping on Y.
  - Add `render_ellipse()` (CPU circle fast-path + `ry > rx` canonicalization +
    Eberly safeguarded `sd_ellipse()` in
    [`res/shaders/quad_prim.frag`](../res/shaders/quad_prim.frag)),
    `render_poly_mesh()`, `render_poly()`, `render_path_mesh()`, and
    `render_path()` (scratch cleanup in `render_close()`).
  - Extend `test/engine/{textures,render}_test.c` with staging, fuzz, and
    headless EGL pixel tests + `make shaders && make check`.
- **`[hydrogen]` Sync docs & clean up `docs/todo.md` (`sync-docs`)**:
  - Author `src/geom.md`, update `docs/architecture.md`, `src/engine.md`,
    `res/res.md`, `test/testing.md`, remove completed `Geom` items from
    `docs/todo.md`, and run `./scripts/check-docs.sh`, `make shaders`, and
    `make check`.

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

## Fuzz — AFL++ Seed Corpora

- **`[neon]` Generate seed corpora (`test/corpus/<case>/`) for AFL++ campaigns**:
  - Add minimal valid binary/text seed files under `test/corpus/` so `make
    afl-<mod>` starts with valid parser and decoder coverage instead of a single
    `\0` byte—prioritizing `image_fuzz` (tiny valid PNG RGB/RGBA/Gray/Palette/
    16-bit/Adam7, lossless & lossy WebP, and JPEG seeds), `config_fuzz`,
    `token_fuzz`, and `script_fuzz`.
  - Verify measurable bitmap coverage growth across seeded campaigns and ensure
    `make fuzz-san` and `make check` stay green.

---

## Algos — Visual Shader Algorithm Reference

- **`[neon]` Generate shader algorithm reference (`algos/shaders.html`)**:
  - Author a self-contained offline HTML guide (inline SVG diagrams + native
    MathML, matching [`algos/polygons.html`](../algos/polygons.html)) covering
    Locus's GLSL 450 shaders: [`quad.vert`](../res/shaders/quad.vert) SSBO quad
    pulling/padding/rotation, [`quad_prim.frag`](../res/shaders/quad_prim.frag)
    analytic SDFs (rounded boxes, capsules/caps, circles/rings/cones/dual-zone
    halos, inset strokes), [`quad_font.frag`](../res/shaders/quad_font.frag)
    hybrid raster vs. SDF glyphs & halos, [`mesh.frag`](../res/shaders/mesh.frag)
    `fwidth(v_edge)` ribbon AA, and sRGB/linear premultiplied compositing.
  - Register `shaders.html` in [`algos/index.html`](../algos/index.html) (with
    the standard `← Index` header link) and verify diagrams visually with
    `rsvg-convert`.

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
