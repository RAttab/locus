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

## Fs — Filesystem & Path Design Pass

- **`[design]` Design pass on `utils/fs` (`utils`)**:
  - Audit [`src/utils/fs.h`](../src/utils/fs.h) / [`.c`](../src/utils/fs.c) and
    all call sites so `utils/fs` serves as Locus's sole fallible
    filesystem/path library: remove remaining `fail*` aborts (`file_exists`,
    `dir_it_open`, etc.), retire unused Legion APIs (`mfilew_*`,
    `mfile_writer_*`, `file_len*`, `file_truncate`, `file_tmp_swap`), design
    `dir_create_all()` (`mkdir -p`), cycle-safe recursive `dir_walk()`,
    `path_realpath()` / `path_stem()` / `path_rel()`, bounded
    `file_read_all()` / `file_read_range()`, `file_remove()`, concurrency-safe
    `file_write_atomic()` temp naming, and `fs_fuzz` path edge-case coverage.

---

## Assets — Assets Database & `.dungeondraft_pack` Support

- **`[design]` Assets DB, `.dungeondraft_pack` reader, & browser spec (`utils`, `assets`, `ui`, `ux`)**:
  - Settle header specs and phase breakdown for:
    - Trailing-comma-tolerant `utils/json.{h,c}` (for `pack.json`,
      `default.dungeondraft_tags`, `.dungeondraft_wall`, `.dungeondraft_tileset`)
      and CPU box/area downscaler in [`src/utils/image.h`](../src/utils/image.h).
    - New `src/assets/` module (`src/assets.{h,c}`, `test/assets_test.c`)
      depending on `engine` + `utils`: in-place Godot PCK v1/v2 reader +
      loose-folder scanner (`~/.locus/assets` + user roots), Locus-native kinds
      (`object`, `floor`, `path`, `wall`, `portal`, `light`) with indexed
      companion links (`wall`/`wall_end`, `caves` `floor`/`wall`, `materials`
      `tile`/`border`) and `colorable`/`custom_color_overrides` metadata,
      location-independent URIs (`dd:<pack_id>/<rel>`, `fs:<root>/<rel>`),
      versioned binary `~/.locus/cache/assets.idx` + lazy sharded WebP
      thumbnail cache (`~/.locus/cache/thumbs/`) + bounded LRU GPU cache,
      `~/.locus/assets.cfg` S-expression persistence (roots, disabled packs,
      favorites, custom tags), and ranked multi-token search (`#tag`, `@pack`,
      `-exclude`).
    - Reusable virtualized `ui_tile_grid` widget in `src/ui/` and docked
      `ux_assets` right panel (`ux_slot_right`) with filters, debounced hover
      full-size preview popover, context menu, and Libraries & Packs modal.

---

## Backlog

- **User config & window state persistence (`~/.locus/config`)**: Save and
  restore window position, size, maximized/windowed state, and monitor across
  sessions using `utils/config` so Locus re-opens where it was last closed
  (with safe clamping when monitors change).
- **Spatial index (`qtree`)**: Repair or rewrite uncompiled
  `src/utils/qtree.{h,c}` around the new coordinate system with isolated unit
  tests.
- **Consistent `engine_has_gl()` handling across render calls (`engine`)**: Audit
  every `render_*`, `render_target_*`, `render_light_*`, `render_tex_*`,
  `font_*`, and `icon_*` entry point so non-GL mock mode (`!engine_has_gl()`)
  follows one uniform contract—staging CPU command/state work consistently
  (instead of mixing early no-ops, synthetic texture IDs, and arbitrary
  placeholder draws like `render_light_composite()`), with explicit tests
  covering each entry point under `engine_test_init()`.
- **Dungeondraft red-channel custom-color recoloring (`engine` / `editor`)**:
  Add optional red-channel hue-replacement tinting (honoring `colorable` flags
  and pack `custom_color_overrides` thresholds indexed by `assets`) when editor
  object and floor tinting lands.
- **Textured light overlays / cookies (`engine/light` / `assets`)**: Explore
  supporting `light`-kind texture assets (radial glow masks, firefly clouds,
  spotlights from `.dungeondraft_pack` `textures/lights/`) as light cookies or
  additive overlays in `engine/light`.
- **Procedural roofs & smart 9-slice tilesets (`assets` / `editor`)**: Explore
  indexing and rendering Dungeondraft `textures/roofs/` (`edge`/`hip`/`ridge`/
  `tiles`) and `textures/tilesets/smart*` auto-tile sheets once core editor
  areas and walls are in place.
