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

## Shortcuts — Command & Keybinding Registry

- **`[neon]` Central command table, scope stack & `ux_event()` dispatch (`ux/ux_cmd.c`)**:
  Implement built-in scope/command tables (`src/ux/types.h`,
  `src/ux/ux_cmd.{h,c}`), active scope stack (`global < canvas < mode < submode
  < panel`), `ux_scope_set_mode()` parent-chain/sibling transitions,
  `ux_scope_relation()` (`same`/`shadow`/`none`), `ux_cmd_dispatch()` +
  `ux_cmd_poll*()` + `ux_menu_*()`, `ux_event()` integration, and
  `test/ux/cmd_test.c` (including nested `Area -> Square/Hole` mode tests).
- **`[neon]` `~/.locus/config` persistence (`ux/ux_cmd_cfg.c`)**: Implement
  delta-only `(keybindings (bind ...) (unbind ...))` load/save with
  `ux_cmd_flag_fixed` rejection, unknown-command retention, `token_goto_close()`
  span-preserving partial rewrite, `path_is_file()` guard, and persistence /
  malformed-config tests + fuzzing.
- **`[neon]` Read-only `?` shortcut reference modal & view wiring (`ux/ux_shortcuts.c`)**:
  Implement `ux_view_shortcuts` (`ui_modal` + filter `ui_input` +
  `All`/`Active`/`Conflicts` `ui_tabs` + `ui_table` + conflict summary), wire
  `ux_toolbar`, `ux_light`, `ux_showcase`, `ux_script` (`f1..f12` +
  `shortcuts.*` elems), verify via headless UI captures, and sync docs.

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
