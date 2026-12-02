# Working List & Backlog (`todo.md`)

Ordered execution plan to shore up Locus's foundations before building the map
editor. Each stage heading starts with a short, descriptive name representing
the work (e.g. `Render`, `Editor`), used as the branch name (lowercase) and
commit prefix (`<Stage>: ...`). Remove items once completed (delete the stage
section when empty). Tasks are tagged by execution tier (see
[`AGENTS.md`](../AGENTS.md) for subagent routing):

- **`[hydrogen]`** (`flash_lite`): Pure mechanical deletions, include sweeps,
  renames, syntax/attribute passes, and formatting runs.
- **`[neon]`** (`flash`): Nontrivial C implementation, build/Makefile wiring,
  bug fixes, unit test authoring, and mutation verification.
- **`[design]`** (`pro` / Carbon `high`): Architectural spike, API header spec,
  or naming table settled with human approval before handing implementation off
  to `[neon]` or `[hydrogen]`.

---

## Render — Rendering Primitives & Architecture Review

- **`[design]` Audit `engine/render` primitives & OpenGL 4.3 pipeline**:
  - Review [`src/engine/render.h`](../src/engine/render.h),
    [`src/engine/render.c`](../src/engine/render.c),
    [`src/engine/shaders.c`](../src/engine/shaders.c), and `res/shaders/*`
    against modern 2D OpenGL 4.3 best practices before building editor map
    primitives on top of them.
  - Evaluate CPU-tessellated `GL_LINES`/`GL_TRIANGLES` vs. instanced SDF /
    analytic anti-aliased primitives (variable-width strokes, caps/joins,
    circles, rounded rects), vertex/SSBO streaming & batching across
    `render_layer`s, premultiplied alpha / sRGB compositing across FBOs, and
    extensibility for textured fills, stamps, clipping/masks, and 2D lighting
    & shadows.
  - Recommend concrete improvements with complexity/benefit tradeoffs and
    follow up with `[neon]` implementation items for any approved changes.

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
- **Core map primitives & tools**:
  - **Areas** (polygon/rect/freeform rooms & terrain, textured fills)
  - **Lines** (walls, paths, variable-width textured strokes, occluder flags)
  - **Objects** (transformed stamp instances)
  - **Texts** (scalable map labels & annotations)
  - **Lighting & Shadows** (light sources, 2D visibility/shadow casting, falloff)
- **Save format (`docs/format.md`), undo/redo, & export**: Specify `.locus`
  binary schema in `docs/format.md`, wire command history + toolbar New/Open/Save,
  and implement print-DPI PNG + VTT wall/light export.
