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

## Render — Rendering Primitives & Architecture Overhaul

- **`[neon]` Runtime `render_tex_alloc/free` & TGA removal**:
  - Replace unused TGA loader in `src/engine/textures.c` with GL 4.5 DSA
    `render_tex_alloc(const struct image *, opts)` / `render_tex_free()`
    (`clamp`/`repeat`/`mirror`, `linear`/`nearest`, sRGB/linear, premultiplied
    mipmaps).
- **`[neon]` Split `render_*.c`, GL 4.5 DSA SSBO quad + mesh pipeline, linear/sRGB, nested FBOs, & UI/UX migration**:
  - Split `src/engine/render.c` into `render.c`, `render_prim.c`,
    `render_text.c`, and `render_target.c`.
  - Replace `buffer[32][4]`, `GL_DEPTH_TEST`, `GL_LINES`, and circle VLAs with
    per-layer submission-ordered `cmds` + `quads` + `mesh` staging arrays,
    unified 64B Quad SSBO + Mesh VAO/VBO/EBO (GL 4.5 DSA high-water-mark
    orphaning), `render_proj_push/pop`, and GLSL 450 `quad.*` + `mesh.*`
    shaders (`render_rect`, `render_line`, `render_circle`, `render_tex`,
    `render_text`, `render_mesh`).
  - Enable `GL_FRAMEBUFFER_SRGB` and premultiplied blending (`enum render_blend`:
    `over`, `add`, `mul`, `erase`, `copy`), 4-deep nested pass-slice stack in
    `render_target.c`, `enum render_target_fmt` (`srgb8`, `rgba8`, `rgba16f`,
    `r8`), optional `stencil`, linear premul clear, and linear un-premul
    `render_target_read()`.
  - Migrate all `src/ui/*` widgets and `src/ux/*` views directly to the new
    `render_*` API (dropping legacy `_ex`/`*_a` wrappers).
- **`[neon]` Add UI widget showcase panel & verify via `ui-capture`**:
  - Add a UX panel showcasing every UI widget (`panel`, `tabs`, `label`,
    `button`, `link`, `input`, `list`, `tree`, `scroll`, `tooltip`) and verify
    rendering & `ui_style.c` linear-space overlay alphas via headless
    `ui-capture` screenshots.
- **`[neon]` White-box + headless pixel tests & docs sync**:
  - Expand `test/engine/` coverage for intra-layer ordering, `render_proj`,
    analytic AA (`--no-msaa`), `render_mesh`, all `render_blend` modes, nested
    `render_target`, `rgba16f` HDR accumulation, `render_tex_alloc` wrap/premul,
    and `render_target_read()` un-premultiply accuracy; update affected docs
    and skills.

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
- **Editor rendering primitives (`engine/render`)**: Complex polygons (concave
  and with holes), curves (Bézier/spline strokes and curved area boundaries),
  and world-space tiled textures (repeating area fills and patterned strokes)
  built on top of the audited `engine/render` pipeline.
- **Core map primitives & tools**:
  - **Areas** (polygon/rect/freeform rooms & terrain, textured fills)
  - **Lines** (walls, paths, variable-width textured strokes, occluder flags)
  - **Objects** (transformed stamp instances)
  - **Texts** (scalable map labels & annotations)
  - **Lighting & Shadows** (light sources, 2D visibility/shadow casting, falloff)
- **Save format (`docs/format.md`), undo/redo, & export**: Specify `.locus`
  binary schema in `docs/format.md`, wire command history + toolbar New/Open/Save,
  and implement print-DPI PNG + VTT wall/light export.
