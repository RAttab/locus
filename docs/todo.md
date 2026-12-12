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

## Assets — Assets Database & `.dungeondraft_pack` Support

- **`[neon]` CPU linear-premul image downscaler & header probe (`utils`)**:
  - Extend `src/utils/image.h` and implement `src/utils/image_scale.c`
    (`image_probe`, `image_fit_size`, `image_downscale`,
    `image_downscale_exact`), wire `src/utils.c`, and test alpha halos, sRGB
    gamma, non-upscale invariants, and header probing in
    `test/utils/image_test.c`.
- **`[neon]` `assets` module scaffold, PCK v1/v2 reader, & `assets_pck_fuzz` (`assets`)**:
  - Update `Makefile` (`OBJECTS_LOCUS`, `TEST`), create `src/assets.{h,c}`,
    `src/assets/types.h`, `src/assets/pck.{h,c}`, and `test/assets_test.c` +
    `test/assets/pck_test.c` + `assets_pck_fuzz` corpus.
- **`[neon]` Persistence (`assets.cfg`), `mmap` binary index (`assets.idx`), & `assets_idx_fuzz` (`assets`)**:
  - Implement `src/assets/cfg.{h,c}` (`utils/config` S-expressions, `struct str`
    API) and `src/assets/index.{h,c}` (`mmap`-backed `mfile` zero-copy POD
    tables + in-memory `by_id`/`pack_by_id`/`tag_postings` runtime indexes),
    plus `test/assets/{cfg,index}_test.c` & `assets_idx_fuzz` corpus.
- **`[neon]` Scanner, metadata extractor, companion linker, & search query (`assets`)**:
  - Implement `src/assets/scan.c` (`.dungeondraft_pack` + `dir_walk` loose
    folders, `pack.json`, `default.dungeondraft_tags`, wall/tileset metadata,
    kind mapping, `smart*`/`roofs` skip, `colorable`/`custom_color_overrides`,
    `wall_end`/`caves`/`materials` companion links, incremental `(mtime, size)`
    revalidation, async scan worker) and `src/assets/query.c` (`#tag`, `@pack`,
    `-exclude`, ranked scoring, filters), with `test/assets/{scan,query}_test.c`.
- **`[neon]` Priority decode worker, sharded WebP disk cache, & GPU LRU (`assets`)**:
  - Implement `src/assets/cache.c` and `src/assets/assets.c` (`128px` max
    sharded `.webp` thumbs, `512px`-capped hover previews, condvar priority
    decode queue with `viewport_gen` cancellation, bounded per-frame
    `render_tex_alloc` uploads & LRU eviction, viewport decode progress), with
    `test/assets/cache_test.c` (mock + headless EGL).
- **`[neon]` Icons & reusable virtualized `ui_tile_grid` widget (`res`, `ui`)**:
  - Add `assets`, `star`, `palette`, `link`, `refresh`, `tag` to
    `res/icons/manifest.toml` (`make icons`), add `ui_tile_grid_style` to
    `src/ui/ui_style.{h,c}`, implement `src/ui/ui_tile_grid.{h,c}` (virtualized
    grid, checker backdrop, badges, top-edge loading progress bar, keyboard nav),
    and test in `test/ui/tile_grid_test.c` & `test/ui/focus_test.c`.
- **`[neon]` Docked `ux_assets` panel, capped hover preview, context menu, & Libraries modal (`ux`)**:
  - Add `assets` scope & commands to `src/ux/cmds.toml` (`make cmds`), register
    `ux_view_assets` in `ux.{h,c}` & `ux_toolbar.c`, implement
    `src/ux/ux_assets.{h,c}` (search/filters, scan & thumb progress bars,
    debounced `320px`-capped hover preview popover, right-click menu, tag modal)
    and `src/ux/ux_assets_libs.c` (Libraries & Packs modal with
    `ui_file_dialog`), plus `test/ux/assets_test.c` and `ui-capture`
    (`test/ux/captures/assets.cfg` at `1x`/`2x`).
- **`[hydrogen]` Documentation sync & full verification gate (`docs`)**:
  - Run `sync-docs` (`src/assets.md`, `docs/architecture.md`, `src/utils.md`,
    `src/ui.md`, `src/ux.md`, `res/res.md`, `test/testing.md`, `AGENTS.md`,
    `docs/todo.md`), `./scripts/check-docs.sh`, `make check`, and `make fuzz`.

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
