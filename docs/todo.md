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

- **`[neon]` `fs_dir.c` (`dir_create_all`, `dir_walk`, fallible `dir_it`) & call-site cleanup (`utils`, `engine`, `ux`, `locus`)**:
  - Implement `dir_create_all()`, cycle-safe `dir_walk()` (`openat` + `fstat` +
    `fdopendir`, `(st_dev, st_ino)` ancestor stack, `dir_walk_depth_max`,
    `dir_walk_ctrl`), fallible `dir_it_open()` + `dir_it_ok()`, and `fstatat`
    `dir_list()`.
  - Migrate `engine_populate()`, `ux_cmd_cfg_ensure_parent()`, and
    `ux_script_read_fd()` / `ux_script_run_file()`, and remove unused
    `<sys/stat.h>` / `<unistd.h>` includes in `engine.c`, `ux.c`, and `locus.c`.
- **`[neon]` `fs_test.c` expansion, `fs_fuzz` harness, & doc sync (`test`, `docs`)**:
  - Cover all new `fs` APIs, `errno` edge cases, symlink cycles, depth limits,
    concurrent `file_write_atomic`, and zero-stderr invariants in
    [`test/utils/fs_test.c`](../test/utils/fs_test.c).
  - Add `fs_fuzz` covering path normalization, `path_stem`/`path_ext`,
    `path_rel` round-trips, self-aliasing, NUL-injection safety across OS calls,
    and periodic disk checks; mutation-verify, run `make check` + `make fuzz-utils`,
    and sync docs.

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
