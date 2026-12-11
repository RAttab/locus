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

## Fuzz — Fuzzer Invariant Hardening

- **`[neon]` Strengthen fuzzer invariants across all modules (`test`)**:
  - Audit every `test_fuzz_case` across [`test/utils/`](../test/utils_test.c)
    (`avl`, `bits`, `color`, `config`, `hset`, `htable`, `image`, `ring`, `str`,
    `token`), [`test/geom/`](../test/geom_test.c) (`bool`, `curve`, `path`,
    `tri`, `vis`), [`test/engine/`](../test/engine_test.c) (`render`),
    [`test/ui/`](../test/ui_test.c) (`focus`, `layout`, `widgets_fuzz`), and
    [`test/ux/`](../test/ux_test.c) (`ux`, `script`), moving beyond crash-only
    checks to semantic invariants (following the `test/ui/` widget fuzzer
    pattern).
  - Add differential/shadow models, round-trip & metamorphic/idempotency checks
    (e.g. parse -> format -> re-parse, layout/render twice, boolean/visibility/
    triangulation algebraic & area/containment checks), balanced stack and
    post-teardown resource/state leak assertions, zero unexpected `stderr` on
    valid paths, and multi-event/burst stress ops.
  - Fix any defects exposed and verify with `make check`, `make fuzz`, and
    `make fuzz-san`.

---

## Shortcuts — Command & Keybinding Registry

- **`[design]` Centralized scoped command & keybinding registry (`ux`)**:
  - Design a scoped shortcut/command registry (global, canvas/tool, and panel
    scopes) backed by [`ui_shortcut`](../src/ui/ui_shortcut.h) so menus,
    buttons, and tooltips stay in sync with active bindings.
  - Specify text-input suppression rules for unmodified keys, conflict
    detection, `~/.locus/config` user remapping persistence, and a `?` shortcut
    reference modal.
  - Settle concrete header spec and follow up with `[neon]` implementation
    checkpoints.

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
- **Assets database & `.dungeondraft_pack` support**:
  - **`[design]` Research `.dungeondraft_pack` format specification**: Web-search
    the `.dungeondraft_pack` binary/archive format specs and inspect the
    `~/data/ttrpg/assets/2mt` asset library as a real-world example (pack
    layout, metadata/tags, colorable/terrain/path/wall/object conventions) to
    inform Locus's asset importer and catalog schema.
  - Built-in + `~/.locus` asset scanner/index, dynamic texture loading, and
    searchable browser panel.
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
- **Shader compiler stats parser & diagnostics (`engine`)**: Intercept
  `GL_DEBUG_SOURCE_SHADER_COMPILER` `Shader Stats:` notifications in
  [`src/engine/engine.c`](../src/engine/engine.c), parse register/scratch/wave/loop
  metrics (e.g. Mesa RadeonSI), emit warnings on regressions (register spills,
  non-zero scratch, low wave occupancy), and suppress noisy raw info lines in
  favor of a summarized stats report (e.g. via a debug/CLI flag).
- **Consistent `engine_has_gl()` handling across render calls (`engine`)**: Audit
  every `render_*`, `render_target_*`, `render_light_*`, `render_tex_*`,
  `font_*`, and `icon_*` entry point so non-GL mock mode (`!engine_has_gl()`)
  follows one uniform contract—staging CPU command/state work consistently
  (instead of mixing early no-ops, synthetic texture IDs, and arbitrary
  placeholder draws like `render_light_composite()`), with explicit tests
  covering each entry point under `engine_test_init()`.
- **`[design]` Design pass on `utils/fs` (`utils`)**: Comprehensive API and
  contract review of [`src/utils/fs.h`](../src/utils/fs.h) / [`.c`](../src/utils/fs.c)
  so it serves as Locus's sole filesystem/path library: unify error-handling
  semantics (replacing remaining `fail*` aborts like `file_len*`/`file_exists`/
  `file_truncate`/`file_tmp_swap` with explicit fallible returns or clearly
  separated `_or_fail` helpers), retire or redesign unused legacy Legion APIs
  (`mfilew_*`, `mfile_writer_*`), evaluate atomic read/write helpers (sharing
  the `.tmp` + rename path used by `utils/image.c` and `utils/config.c`),
  `mkdir -p` / recursive directory walk / canonicalization (`realpath` / `..`
  collapse), and add a `fs_fuzz` harness covering path manipulation edge cases.
