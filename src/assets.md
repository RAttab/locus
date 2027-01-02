# Module: `assets`

Indexed TTRPG asset catalog and browser backend (`assets_db`): Godot PCK v1/v2
reader, loose folder and `.dungeondraft_pack` scanner, `mmap`-backed binary
index (`assets.idx`), `~/.locus/assets.cfg` persistence, ranked multi-token
search, priority worker decoding, sharded WebP disk cache, and bounded GPU
texture LRU caches (depends on `common`, `utils`, and `engine`).

> [`assets.h`](assets.h) is the umbrella header exposing `assets/*.h`.
> [`assets.c`](assets.c) compiles all `assets/*.c` files as one unity
> translation unit.

## Files

| File(s) | Role |
| :--- | :--- |
| [`assets.h`](assets.h), [`assets.c`](assets.c) | Umbrella header and unity TU `#include`-ing all `assets/*.c` files (including `embed.c`) in topological order. |
| [`assets/types.h`](assets/types.h) | `asset_id` (`uint64_t`, `0` = nil), size/LRU/fuzzy constants (`assets_thumb_px = 128`, `assets_thumb_strip_w = 512`, `assets_preview_max_px = 1024`, `assets_canvas_max_px_{high,medium,low}` (`4096`/`2048`/`1024`), `assets_gpu_auto_{min,max}_mb`, `assets_gpu_canvas_{min,def,max}_mb`, `assets_gpu_canvas_bytes`, `assets_gpu_thumb_{min,max}_bytes` (`32`/`128 MiB`), `assets_gpu_preview_bytes` (`32 MiB`)), `enum asset_kind` (`object`, `floor`, `path`, `wall`, `portal`, `light`, `prefab`) / `asset_flags` / `asset_link_kind` / `assets_scan_state` / `assets_sort`, `asset_kind_bit()`, `struct assets_db_opts` (including `prefabs_dir`, `read_only`, and byte-budgeted `.gpu` policy `{ thumb_bytes, preview_bytes, canvas_bytes, canvas_max_px }`), `struct assets_tex`, and `struct assets_progress`. |
| [`assets/pck.h`](assets/pck.h) / [`.c`](assets/pck.c) | `mmap`-backed zero-copy Godot 3 PCK v1 & Godot 4 PCK v2 reader (`assets_pck_open()`, `assets_pck_read_mem()`, `assets_pck_close()`, `assets_pck_find()`, `assets_pck_entry_str()`). |
| [`assets/cfg.h`](assets/cfg.h) / [`.c`](assets/cfg.c), [`assets/cfg_ui.c`](assets/cfg_ui.c) | S-expression `~/.locus/assets.cfg` persistence (`assets_cfg_init/free/load/save`, `assets_ui_cfg_copy/free`, `assets_cfg_ui_for()`, `assets_cfg_set_ui_for()`, roots, disabled packs, favorites `hset`, favorite packs, favorite tags, user tags `htable`, default `(ui ...)`, and per-tool `(ui-profiles ...)` `struct assets_ui_profile` filter states). |
| [`assets/index.h`](assets/index.h) / [`.c`](assets/index.c) | 8-byte-aligned POD binary `assets.idx` format (`assets_idx_hdr`, `LAIX` v1, wyhash `payload_hash`), atomic writer (`assets_idx_save()`), `mmap` / memory loader (`assets_idx_open()` / `open_mem()`), and runtime hash/CSR indexes (`assets_catalog`). |
| [`assets/scan.h`](assets/scan.h), [`scan_pack.c`](assets/scan_pack.c), [`scan_link.c`](assets/scan_link.c), [`scan_prefab.c`](assets/scan_prefab.c), [`scan.c`](assets/scan.c) | Incremental library scanner (`assets_scan_build()`): walks roots & `prefabs_dir` via `dir_walk()`, parses `pack.json` / `.dungeondraft_tags` / `.dungeondraft_wall` / `.dungeondraft_tileset` and `.prefab` S-expr metadata (`scan_prefab.c`, zero `map.h` dependency), classifies Dungeondraft & loose assets, probes dimensions, and computes companion links (`assets_scan_link_range()`). |
| [`assets/query.c`](assets/query.c) | Token parser (`-neg`, `#tag`, `@pack`, plain), multi-pack bitmask union (`opts.pack_id` / `opts.packs`), CSR tag union collection (`opts.tag` / `opts.tags`), multi-field relevance scoring, sorting, `id_to_pos` lookup (`assets_catalog_query()`), and relevant facet queries (`assets_catalog_matching_{packs,tags}()`). |
| [`assets/cache_disk.c`](assets/cache_disk.c), [`cache_lru.c`](assets/cache_lru.c), [`cache.c`](assets/cache.c), [`cache_policy.c`](assets/cache_policy.c) | Sharded `128px` WebP disk cache & scaled CPU decode (`cache_disk.c`: `cache_webp_quality = 85`, prefab base64 WebP thumbs, in-memory embeds), pure byte-budgeted 3-tier main-thread GPU LRU with two-phase frame-generation working-set protection (`cache_lru.c`), 2-thread `engine/threads` `worker_pool` (`worker_prio_high` previews/canvas ahead of `worker_prio_normal` thumbs) and frame pump (`cache.c`), plus VRAM-aware `Auto` budget/`canvas_max_px` policy, `full_res` selective eviction, `assets_gpu_stats`, and depth-counted synchronous full-res `assets_export_scope` (`cache_policy.c`). |
| [`assets/embed.c`](assets/embed.c) | Map-scoped embedded-asset fallback overlay (`assets_db_set_embeds()`, `assets_db_clear_embeds()`, `assets_db_read_raw()`, `assets_db_find_by_rel()`) keeping local `db->catalog` precedence over `db->embeds`, evicting stale uncataloged GPU LRU entries on mount/clear, reading raw pack/loose bytes, and resolving active catalog packs by `pack_id` + case-insensitive `rel_path`. |
| [`assets/assets.h`](assets/assets.h) / [`.c`](assets/assets.c), [`assets/assets_ops.c`](assets/assets_ops.c) | Public `struct assets_db` facade: `assets_uri_id()` (wyhash with `0 -> 1`) and `struct str` enum helpers (`asset_kind_str()`, `asset_kind_label()`, `asset_kind_parse()`, `asset_link_kind_str()`), lifecycle (`assets_db_alloc()`/`free()`), async/sync scanning, `assets_db_prefabs_dir()`, `assets_db_rescan_prefabs()`, `assets_db_delete_prefab()`, `assets_db_poll()` / `assets_db_frame_end()` frame pump, `assets_db_pending()` / `assets_db_canvas_pending()` drain predicates, `assets_db_tex_gen()` / `assets_db_canvas_tex_gen()` GPU texture upload generation counters, thumbnail/preview/canvas texture lookup, live policy/budget/stats (`assets_db_tex_get()`, `assets_db_set_gpu_policy()`, `assets_db_set_canvas_budget()`, `assets_db_gpu_stats()`, `assets_export_scope()` / `assets_db_export_{begin,end}()` in `assets.c`), plus query/metadata accessors (`assets_db_info()` including `disk_path` and `embeds` fallback, `assets_db_has_tag()`, `assets_db_user_tags()`, `assets_db_asset_tags()`, `assets_db_links()`, `assets_db_pack_at()` including `color_override`) and root/config mutations including `assets_db_find_root_by_path()` and `assets_db_set_ui_profile()` (`assets_ops.c`). |

## Core Subsystems

### 1. Godot PCK v1/v2 Reader (`pck.{h,c}`)
- Maps `.dungeondraft_pack` read-only via `mfile_open_opt()` (`assets_pck_open()`)
  or reads caller-owned memory (`assets_pck_read_mem()`) through `struct mread`,
  parsing little-endian `GDPC` v1 (Godot 3) and v2 (Godot 4, `file_base` offset
  addition) headers with zero string or payload copies.
- Rejects fatal header/framing errors (bad magic/version, encrypted pack header,
  truncation, `path_len == 0` or `> assets_pck_path_max` (`4096`)); skips
  individual bad entries (`pck->skipped`) when framing is intact but path
  normalization fails (embedded NUL, `..` traversal, empty after stripping
  `res://`), per-entry `pck_flag_encrypted` is set, or payload offset/size is
  out-of-bounds. Each valid `assets_pck_entry.{path, data}` slices directly into
  the mapped file.

### 2. Scanning, Dungeondraft Classification & Links (`scan*.{h,c}`)
- **Incremental reuse**: Matches `(path, size, mtime)` in `prev->sources`
  (`struct assets_source_stamp`) to copy unchanged `.dungeondraft_pack` packs
  verbatim and reuse cached dimensions for unchanged loose files.
- **Pack metadata**: Reads `pack.json` (`id`, `name`, `author`, `version`,
  `custom_color_overrides`), `data/default.dungeondraft_tags` (`tags` + `sets`
  expansion), and `data/{walls,tilesets}/*.dungeondraft_{wall,tileset}`
  (`"type": "custom_color"` -> `asset_flag_colorable`) via
  [`utils/json`](utils.md) (`scan_meta_max_bytes = 16 MiB`).
- **Classification & dimension probe**:
  - Dungeondraft paths (`textures/objects/`, `paths/`, `walls/` with
    `_wall_end`/`_end` -> `asset_flag_wall_end`, `portals/`, `lights/`,
    `terrain/`/`patterns/`/`tilesets/simple/` -> `floor`, `caves/` ->
    `wall`/`floor`, `materials/` `*_border` -> `path`/`floor`) skip
    `preview.png`, `thumbnails/`, `textures/roofs/`, and
    `textures/tilesets/smart*`.
  - Loose images outside `textures/` inherit `root.default_kind` and derive
    tags from parent directory segments.
  - Reads only the first `64 KiB` (`scan_probe_bytes`) per entry and calls
    `image_probe()` to populate `w, h` without full pixel decode.
- **Companion links (`scan_link.c`)**: `assets_scan_link_range()` links
  `wall <-> wall_end` (`asset_link_wall_end`), `cave floor <-> cave wall`
  (`asset_link_cave`), and `*_tile floor <-> *_border path`
  (`asset_link_material`) bidirectionally within each pack or loose root.

### 3. `mmap`-Backed Binary Index (`index.{h,c}`)
- Serializes 8-byte-aligned POD sections (`sources`, `packs`, `entries`, `tags`,
  `asset_tags`, `links`, `pool`) prefixed by an `80`-byte `assets_idx_hdr`
  (`magic = 0x4C414958`, `version = 1`, wyhash `payload_hash`), written
  atomically via `file_write_atomic()`.
- `assets_idx_open()` maps `assets.idx` read-only via `mfile_open_opt()` with
  full section bounds, alignment, and `payload_hash` validation (`assets_idx_open_mem()`
  mirrors from aligned `owned` memory).
- Builds in-memory acceleration structures on open: `by_id` (`asset_id ->
  entry_ix + 1`), `search_meta` (36-bit `name_mask` + `max_word_len` and
  `rel_mask` prefilters), `pack_idx.{by_id,disabled}` (overlaid `struct bits`
  flags, never mutating mapped bytes), and `tag_idx.{by_name,ranges,postings}`
  (lowercase tag hash + inverted CSR index).

### 4. Config Persistence & Ranked Search (`cfg.{h,c}`, `cfg_ui.c`, `query.c`)
- `~/.locus/assets.cfg` persists `tile_size`, `roots` (preserving the implicit
  `~/.locus/assets` root), `disabled_packs`, `favorites` URIs (`hset`),
  `favorite_packs`, `favorite_tags`, `user_tags` (`htable`), default `(ui ...)`
  browser filter/section state (`assets_db_set_ui_cfg()`, omitted when default),
  and per-context `(ui-profiles ...)` filter profiles (`assets_cfg_ui_for()`,
  `assets_cfg_set_ui_for()`, `assets_db_set_ui_profile()`) via
  [`utils/config`](utils.md).
- `assets_query()` / `assets_catalog_query()` evaluate kind, optional allowed-kind
  bitmask (`opts.kind_mask`, built with `asset_kind_bit()`, scoping `All` results
  and relevant packs/tags facets), multi-pack union (OR) filters (`opts.pack_id`
  and/or `opts.packs` / `opts.packs_len`), colorable, favorites, and
  `include_wall_ends` (default `false`, hiding `asset_flag_wall_end` companions
  while keeping `assets_db_info()` and `assets_db_links()` unfiltered), multi-tag
  union (OR) filters (`opts.tag` and/or `opts.tags` / `opts.tags_len`), plus
  whitespace-separated `-exclude`, `#tag`, `@pack`, and plain tokens, seeding
  candidates from CSR `tag_idx.postings` when any tag filter is active, using
  per-query interned tag/pack lookup tables, `search_meta` prefilters,
  score-dominance short-circuiting, and a 64-bit lowercased prefix `sort_key`.
- `assets_db_matching_packs()` and `assets_db_matching_tags()` run the same
  filter pipeline to return the deduplicated `pack_id`s or catalog + custom user
  tags present on matching assets for cross-facet relevance filtering.
- Plain tokens use OR across words with coverage-dominant relevance ranking
  (`matched * 20000 + sum`), scoring exact/prefix/substring name matches
  (`10000`/`5000`/`2500`), catalog + user tags (`1200`/`800`), pack metadata
  (`400`), `rel_path` (`200`), and bounded word-level Damerau–Levenshtein (OSA)
  fuzzy fallback (`str_osa_dist_ci()` gated by `opts.fuzzy_threshold`, default
  `0.75`, `1.0` = exact/substring only; never applied to `-exclude`, `#tag`, or
  `@pack`), sorting by `assets_sort_{relevance,name,pack}` with deterministic
  name/URI tie-breaking and O(1) `id_to_pos` selection lookup.

### 5. Priority Decode Workers, Sharded Disk Cache & Byte-Budgeted GPU LRU (`cache*.c`, `assets.c`)
- A lazily-started 2-thread [`engine/threads`](engine.md) `worker_pool`
  (`cache_workers_count = 2`) drains preview and canvas jobs (`worker_prio_high`)
  strictly ahead of thumbnail jobs (`worker_prio_normal`) and drops stale queued
  thumbnails via `worker_pool_filter()` whenever `viewport_gen` advances (all
  inflight/failed tracking stays single-threaded on the main thread).
- Thumbnails (`128×128`, `assets_thumb_px`; `512×128`, `assets_thumb_strip_w` for
  path/wall strips with lazy stale-thumb upgrade) read/write sharded WebP files at
  `<cache_dir>/thumbs/<top-byte-hex>/<id-hex>.webp` (quality `85`,
  `file_write_atomic()`); hover previews downscale on demand up to `1024px`
  (`assets_preview_max_px`) without disk caching; canvas textures
  (`assets_db_tex_get()`, plus non-enqueuing `assets_db_tex_peek()`) downscale
  to tier-scaled `canvas_max_px` (`4096`/`2048`/`1024`,
  clamped by `engine_gpu_profile().max_tex_px` when GL is active) without disk caching,
  upload with kind-derived GL wrap modes (`floor -> repeat/repeat` on both canvas
  textures and thumbnails, `path`/`wall -> repeat/clamp` on canvas textures, others
  `clamp/clamp`), and return any already-cached thumbnail with `.pending = true`
  while decoding. `assets_db_thumb_cache_stats()` reports disk usage (`bytes`,
  `files`) under `<cache_dir>/thumbs`, and `assets_db_thumb_cache_clear()` stops
  decode workers, flushes queued/GPU thumbnails (preserving `previews` and
  `canvas` LRUs), and removes all cached WebP shards while preserving `assets.idx`.
  `assets_db_progress()` also exposes a monotonic `thumbs.gen` counter bumped on
  disk thumbnail writes and cache clears so UI panels can refresh cache stats
  reliably even when small batches complete within one poll.
- `assets_db_poll()` uploads up to `cache_poll_batch_max` (`8`) ready images per
  frame via `render_tex_alloc()` into pure byte-budgeted main-thread GPU LRU
  caches (zero count caps; `Auto` resolves `canvas` from `engine_gpu_profile().auto_cache_mb`
  clamped `[64..8192]` MiB with `512 MiB` non-GL fallback, `thumbs` as
  `clamp(canvas / 16, 32 MiB, 128 MiB)`, and `previews` as `32 MiB`), posts
  `engine_redraw()` while more decoded items remain queued, and swaps finished
  async `worker_spawn()` scan catalogs atomically onto the main thread.
  `assets_cache_enqueue()` never refuses requests due to budget; instead, two-phase
  frame-generation working-set protection preserves Frame `G-1`/`G` uploads during
  `poll()` and trims stale off-screen entries (`< G`) in `assets_db_frame_end()`
  while keeping 100% of Frame `G` and updating `assets_db_gpu_stats()`
  (`working_set`, `over_budget`). `assets_db_set_gpu_policy()` updates budget and
  `canvas_max_px` live (preserving `full_res` entries on upgrade and evicting only
  `> next_max_px` on downgrade). Depth-counted `assets_export_scope(db)` serves
  synchronous full-res textures (reusing `full_res` entries from `lru.canvas`
  without mutation, decoding missing/downscaled entries at `max_tex_px` into an
  isolated `export.lru` under `engine_vram_offscreen_fbos`, and freeing all
  temporary export textures immediately when depth returns to `0`).

### 6. Headless & Test Isolation
- `struct assets_db_opts` accepts explicit `cfg_path`, `cache_dir`,
  `default_root`, and `no_default_root = true` so tests and headless runs never
  touch `~/.locus/`. When `!engine_has_gl()`, `render_tex_alloc()`/`free()` stub
  out GL texture calls while preserving GPU LRU eviction and state tracking.

## Tests

- [`test/assets_test.c`](../test/assets_test.c) aggregates `test/assets/`
  (`cache`, `cfg`, `index`, `pck`, `prefab`, `query`, `scan`, plus `assets_pck_fuzz` and
  `assets_idx_fuzz` with checked-in corpora under `test/corpus/`), executed via
  `make test-assets`, `make san-assets`, and `make valgrind-assets`.
