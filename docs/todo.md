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

## Backlog

- **User config & window state persistence (`~/.locus/config`)**: Save and
  restore window position, size, maximized/windowed state, and monitor across
  sessions using `utils/config` so Locus re-opens where it was last closed
  (with safe clamping when monitors change).
- **Spatial index (`qtree`)**: Repair or rewrite uncompiled
  `src/utils/qtree.{h,c}` around the new coordinate system with isolated unit
  tests.
- **Assets database & `.dungeondraft_pack` support**:
  - **`[design]` Research `.dungeondraft_pack` format specification**: Web-search
    the `.dungeondraft_pack` binary/archive format specs and inspect the
    `~/data/ttrpg/assets/2mt` asset library as a real-world example (pack
    layout, metadata/tags, colorable/terrain/path/wall/object conventions) to
    inform Locus's asset importer and catalog schema.
  - Built-in + `~/.locus` asset scanner/index, dynamic texture loading, and
    searchable browser panel.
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
