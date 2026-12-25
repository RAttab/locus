# Module: `io`

`src/io.{h,c}` provides pure headless map, prefab, and bundle persistence
depending strictly on `common`, `utils`, `geom`, and `map` (zero `assets`,
`engine`, `ui`, or `chrome` dependencies). It hosts one canonical S-expression
entity codec shared by `.locus` v1 and `.prefab` v2, plus asset-resolution
and warning/error reporting contracts.

## File & API Summary

| Header / Source | Core Types & Functions | Description |
| :--- | :--- | :--- |
| [`src/io/types.h`](io/types.h) / [`.c`](io/types.c) | `io_locus_version`, `io_prefab_version`, `enum io_format`, `enum io_warn_kind`, `struct io_report`, `struct io_embed_asset`, `struct io_asset_resolver`, `io_tile_render_fn`, `io_report_*()`, `io_embed_asset_*()`, `io_detect_ext()` | Format constants, structured warning/error reporting (`skipped_forms`, `missing_assets`), portable embedded-asset payload records (`links`, `color_override`, raw `bytes`), abstract `io_asset_resolver` and `io_tile_render_fn` callbacks, and case-insensitive extension detection (`.locus`, `.dungeondraft_map`, `.prefab`). |
| [`src/io/sexpr_write.c`](io/sexpr_write.c) / [`sexpr_read.c`](io/sexpr_read.c), [`sexpr_read_entities.c`](io/sexpr_read_entities.c), [`sexpr_read_area.c`](io/sexpr_read_area.c) | `io_w_*()`, `io_r_*()` | Canonical S-expression entity, curve, style, Area, and `map_light_env` codec shared between `.prefab` (`strict = true`, local IDs, layer names) and `.locus` (`strict = false` unknown-form skipping with `io_warn_unknown_form`, exact `map_id_seq` IDs). Writes native `#RRGGBBAA`, `%"..."`, and `$"..."` tokens while reading legacy quoted strings for compatibility. |
| [`src/io/prefab.h`](io/prefab.h) / [`.c`](io/prefab.c) | `struct io_prefab_meta`, `io_prefab_dir()`, `io_prefab_{save,load}{,_mem}()`, `io_prefab_probe_mem()`, `io_prefab_read_thumb_mem()` | Self-contained `~/.locus/prefabs/*.prefab` persistence (`version 2`) over `struct map_bundle`, origin-normalized geometry, embedded WebP thumbnail, strict v1/v2 validation, and fast header/thumb probes. |
| [`src/io/locus.h`](io/locus.h) / [`locus_write.c`](io/locus_write.c), [`locus_read.c`](io/locus_read.c), [`locus_read_map.c`](io/locus_read_map.c) | `struct io_locus_save_opts`, `struct io_locus_meta`, `struct io_locus_load_out`, `io_locus_{save,load,probe}{,_mem}()` | Native `.locus` v1 map document persistence: header-first metadata & `%"..."` thumbnail (allowing `io_locus_probe*()` to stop immediately upon hitting `(levels ...)`), exact `map_id_seq` & `layer.items` Z-order preservation, wall & `area-op` portal hosting, transitive `(embedded-assets ...)` collection with `fallback` retention, BVH/`id_index` rebuild, and `map_validate()` enforcement. |

## Testing & Fuzzing

Tested via [`../test/io_test.c`](../test/io_test.c) (`make test-io`,
`make san-io`, `make valgrind-io`, linked strictly against `OBJECTS_NO_ENGINE`
+ `map.o` + `io.o`):

- [`../test/io/prefab_test.c`](../test/io/prefab_test.c): `.prefab` v2 round-trips
  (typed `#`/`%`/`$` literals), v1/v2 legacy quoted compat, light falloff,
  probe/thumb extraction, strict malformed rejections, and `io_prefab_fuzz`.
- [`../test/io/locus_test.c`](../test/io/locus_test.c): `io_detect_ext()`, multi-level
  `.locus` v1 round-trips across all grid kinds, layer flags/`inf` shadow heights/Z-order,
  curves, wall/`area-op`/freestanding portals, nested groups, lights & `map_light_env`,
  Ryū IEEE-754 precision, early-stop `io_locus_probe*()`, portable `(embedded-assets ...)`
  transitive link collection + `fallback` + `io_warn_missing_asset`, `version > 1`
  rejection, unknown-form forward tolerance, malformed rejections, and `io_locus_fuzz`.
