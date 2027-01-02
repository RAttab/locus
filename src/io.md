# Module: `io`

`src/io.{h,c}` provides pure headless map, prefab, and bundle persistence
depending strictly on `common`, `utils`, `geom`, and `map` (zero `assets`,
`engine`, `ui`, or `chrome` dependencies). It hosts one canonical S-expression
entity codec shared by `.locus` v1 and `.prefab` v1, a bidirectional
Dungeondraft Format 3 (`.dungeondraft_map`) JSON codec, plus asset-resolution
and warning/error reporting contracts.

## File & API Summary

| Header / Source | Core Types & Functions | Description |
| :--- | :--- | :--- |
| [`src/io/types.h`](io/types.h) | `io_locus_version`, `io_prefab_version`, `enum io_format`, `enum io_warn_kind`, `struct io_report`, `struct io_embed_asset`, `struct io_asset_resolver`, `io_asset_visit_fn`, `io_level_render_fn` | Pure cycle-breaking types, format constants, embedded-asset payload records, and abstract resolver/renderer callback typedefs. |
| [`src/io/io.h`](io/io.h) / [`.c`](io/io.c) | `io_report_*()`, `io_embed_asset_*()`, `io_area_visit_assets()`, `io_level_visit_assets()`, `io_detect_ext()` | Shared warning/error reporting (`skipped_forms`, `missing_assets`), embedded-asset lifecycle helpers, level/area asset visitors, and case-insensitive extension detection (`.locus`, `.dungeondraft_map`, `.prefab`). |
| [`src/io/sexpr/write.c`](io/sexpr/write.c) / [`read.c`](io/sexpr/read.c), [`read_entities.c`](io/sexpr/read_entities.c), [`read_area.c`](io/sexpr/read_area.c), [`brush.c`](io/sexpr/brush.c) | `io_w_*()`, `io_r_*()`, `io_w_brush()`, `io_r_brush()` | Canonical S-expression entity, curve, style, Area, `map_light_env`, and tiled lossless WebP `map_brush` (`8×8` chunk `<= 512×512 px` writer packing at preset `1`, backward-compatible `<= 4096×4096 px` reader with chunk-aligned block scatter) codec shared between `.prefab` (`strict = true`, local IDs, layer names) and `.locus` (`strict = false` unknown-form skipping with `io_warn_unknown_form`, exact `map_id_seq` IDs). Writes native `#RRGGBBAA`, `%"..."`, and `$"..."` tokens while reading legacy quoted strings for compatibility. |
| [`src/io/prefab/prefab.h`](io/prefab/prefab.h) / [`.c`](io/prefab/prefab.c) | `struct io_prefab_meta`, `io_prefab_dir()`, `io_prefab_{save,load}{,_mem}()`, `io_prefab_probe_mem()`, `io_prefab_read_thumb_mem()` | Self-contained `~/.locus/prefabs/*.prefab` persistence (`version 1`) over `struct map_bundle`, origin-normalized geometry, embedded `%"..."` WebP thumbnail, strict v1 validation, and fast header/thumb probes. |
| [`src/io/locus/locus.h`](io/locus/locus.h) / [`write.c`](io/locus/write.c), [`read.c`](io/locus/read.c), [`read_map.c`](io/locus/read_map.c) ([format ref](io/locus/locus.md)) | `struct io_locus_export`, `struct io_locus_save_opts`, `struct io_locus_meta`, `struct io_locus_load_out`, `io_locus_{save,load,probe}{,_mem}()` | Native `.locus` v1 map document persistence: header-first metadata, `(palette ...)`, optional `(export ...)` print/image preferences, & `%"..."` thumbnail (allowing `io_locus_probe*()` to stop immediately upon hitting `(levels ...)`), compact serialization omitting mode-irrelevant/disabled/empty fields while staying backwards-compatible with verbose files, exact `map_id_seq` & `layer.items` Z-order preservation, wall & `area-op` portal hosting (`op_by_seq` hash resolution), transitive `(embedded-assets ...)` collection with `fallback` retention (optionally returned via `io_locus_save_opts.out_embeds`), bulk `bvh_build_bulk()`/`id_index` rebuild, and `map_validate()` enforcement. |
| [`src/io/print/print.h`](io/print/print.h) / [`plan.c`](io/print/plan.c), [`render.c`](io/print/render.c) | `struct io_print_opts`, `struct io_print_sheet`, `struct io_print_plan`, `struct io_print_rec`, `io_print_opts_*()`, `io_print_plan_*()`, `io_print_estimate_bpp()`, `io_print_plan_set_bpp_scale()`, `io_print_recommend()`, `io_print_sheet_path()`, `io_print_export_sheet()` | Pure print-sheet tiling planner (`256`-sheet cap, WebP `16383px` cap via `image_format_dim_max()`, portrait/landscape paper & custom dimensions, border-aligned partial tiles, interior overlap bleed, `1/(ppi*cell_in)` world rect math), PPI-aware + empirically scalable BPP estimator, size-cap advisor, `2048px`-chunked tile composer (`io_level_render_fn`), white margins, `#222222FF` corner crop marks + alignment ticks + 5×7 bitmap labels, and JPEG/WebP binary-search quality auto-tuning. |
| [`src/io/dd/dd.h`](io/dd/dd.h) / [`util.c`](io/dd/util.c), [`import.c`](io/dd/import.c), [`export.c`](io/dd/export.c) ([format ref](io/dd/dd.md)) | Bidirectional Dungeondraft Format 3 (`.dungeondraft_map`) JSON codec (`io_dd_import{,_mem}()`, `io_dd_export{,_mem}()`): `256 px/cell` conversion, ARGB <-> RGBA colors, Godot `Vector2` / `PoolVector2Array` codec, `res://` <-> `dd:` URI & `asset_manifest` mapping, `mod.snappy_mod` hex grid import, multi-level dict & Z-bucketed layer mapping, walls + hosted/freestanding portals, paths, patterns <-> Areas (bisecting holed Area floors into simple hole-free DD patterns via `poly_bool_intersect`), objects, lights, texts, baked Area extrusions on export, and unsupported/lossy `io_report` warnings. |
| [`src/io/print/preset.h`](io/print/preset.h) / [`.c`](io/print/preset.c) | `enum io_export_preset_id`, `struct io_export_preset`, `struct io_export_preset_def`, `struct io_export_preset_cfg`, `io_export_preset_*()`, `io_export_preset_cfg_find_any()` | Five built-in export presets (`print-match`, `letter-tiled`, `a4-tiled`, `vtt-webp`, `handout`, with legacy alias resolution for `ansi-d-300`/`a1-300` -> `print-match`) plus up to `64` user presets persisted under `(export-presets ...)` in `~/.locus/locus.cfg` via `config_splice_form()`. |

## S-Expression Format Guidelines (`.locus` & `.prefab`)

1. **Keep active properties explicit (default resilience)**: Always write every
   active visual, geometric, and structural property (`scale`, `tint`, `flip`,
   `angle`, `join`, `color`, `size`, `align`, `shadow-h`,
   `visible`/`locked`/`printable`, active lighting/grade/grid parameters, etc.) even
   when its value matches today's editor default. Saved maps must reproduce
   identically if future versions change editor defaults.
2. **Omit mode-irrelevant, disabled, and empty fields**:
   - **Mode-irrelevant parameters**: Skip fields ignored under the current
     mode—`(miter-limit ...)` unless `join` is `miter`; path
     `(start ...)`/`(end ...)` when `none` (and taper `len` when `last-seg`); wall
     `light` `tint`/`opacity` unless `translucent`; portal `light` `tint`/`opacity`
     unless `window`; `(cone ...)` on `point` lights and `angle` on point lights
     without a `cookie`; `grade` `band-soft`/`band-scope` when `bands == 0`; `snap`
     `hex` on square grids and `div` on hex grids; `bg` `asset`/`scale` when no
     background texture is set; in `(export ...)`, `quality` on lossless formats,
     `lossless` outside lossless WebP, `tile` when untiled, `custom-w`/`custom-h`
     outside `custom` paper, and `size-cap-bytes` when `0`.
   - **Disabled sub-features**: Omit the whole block when disabled or inert
     (`halo`/`box` on Text, wall `end-cap`, Area floor `border`, portal `cut`,
     disabled `ambient`/`sun`/`ao` in `lighting`, disabled `color-override` on
     embedded assets). Presence of the block implies enabled—do not write redundant
     `(enabled true)`, and initialize disabled-by-omission flags to `false` in
     readers before parsing.
   - **Empty / null structural boilerplate**: Omit empty `(name "")`, `(group 0)`,
     freestanding portal `(host none)`/`ring`/`seg`/`offset`, wall-hosted
     `(ring 0)`, empty `(cookie ...)`, transparent `(custom-color #00000000)`, empty
     `(items)`/`(links)`/level entity lists, and all-`line` curve `(segs ...)`
     (readers zero-fill `pts.len` line segments when `(segs ...)` is absent).
3. **Typed literals, stable URIs, & exact floats**:
   - Use native tokenizer literals—`#RRGGBBAA` for RGBA colors, `%"..."` for binary
     payloads (`thumb`, embedded assets), `$"..."` for asset URIs/paths, and
     `kebab-case` symbols for enums/booleans—while accepting legacy quoted
     equivalents on read.
   - Never persist internal runtime hashes (`asset_id`); write canonical URIs
     (`dd:<pack_id>/<rel>`, `fs:<root_id>/<rel>`).
   - Emit floats with Ryū exact round-trip formatting (`writer_f64()`).
4. **Header-first layout, compatibility, & validation**:
   - Place probeable header metadata (`version`, `name`, `grid`, `palette`,
     `export`, `thumb`) before `(levels ...)` so `io_locus_probe*()` stops
     immediately on `(levels`.
   - Readers must stay backwards-compatible with older verbose forms (explicit
     `(enabled false)`, legacy `(default-layers ...)`, 3-arg portal `(light ...)`,
     `(cut <bool> <scale>)`), skip unknown optional forms with
     `io_warn_unknown_form` in `.locus` (`strict = false`), reject unsupported major
     versions (`version > io_locus_version`), and validate assembled documents via
     `map_validate()`.

## Testing & Fuzzing

Tested via [`../test/io_test.c`](../test/io_test.c) (`make test-io`,
`make san-io`, `make valgrind-io`, linked strictly against `OBJECTS_NO_ENGINE`
+ `map.o` + `io.o`):

- [`../test/io/prefab_test.c`](../test/io/prefab_test.c): `.prefab` v1 round-trips
  (typed `#`/`%`/`$` literals), light falloff,
  probe/thumb extraction, strict malformed rejections, and `io_prefab_fuzz`.
- [`../test/io/locus_test.c`](../test/io/locus_test.c): `io_detect_ext()`, multi-level
  `.locus` v1 round-trips across all grid kinds, layer flags/`inf` shadow heights/Z-order,
  curves, wall/`area-op`/freestanding portals, nested groups, lights & `map_light_env`,
  Ryū IEEE-754 precision, early-stop `io_locus_probe*()`, portable `(embedded-assets ...)`
  transitive link collection + `fallback` + `io_warn_missing_asset`, `version > 1`
  rejection, unknown-form forward tolerance, malformed rejections, and `io_locus_fuzz`.
- [`../test/io/print_test.c`](../test/io/print_test.c): single & tiled print
  planning, paper/orientation/bleed/world-rect invariants, size-cap advisor,
  sheet path slugging, `2048px` chunked export composition with crop marks +
  5×7 bitmap labels + JPEG/WebP quality auto-tuning, and `(export-presets ...)`
  built-in/user CRUD + `config_splice_form()` round-trips.
- [`../test/io/dd_test.c`](../test/io/dd_test.c): Dungeondraft Format 3 import,
  export, and round-trip tests across entities, multi-level dicts, ARGB swap,
  wall-hosted/freestanding portals, local `edit_points` paths, pattern -> Area
  floors, `mod.snappy_mod` hex grids, Z-bucketed layers, unsupported/lossy
  warnings, malformed rejections, and `io_dd_fuzz`.
