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
| [`assets.h`](assets.h), [`assets.c`](assets.c) | Umbrella header and unity TU `#include`-ing all `assets/*.c` files in topological order. |
| [`assets/types.h`](assets/types.h) / [`.c`](assets/types.c) | `asset_id` (`uint64_t`, `0` = nil), `assets_uri_id()` (FNV-1a with `0 -> 1`), size/LRU constants (`assets_thumb_px = 128`, `assets_preview_max_px = 512`, `assets_gpu_thumb_cap = 512`, `assets_gpu_preview_cap = 8`), `enum asset_kind` / `asset_flags` / `asset_link_kind` / `assets_scan_state` / `assets_sort`, and string helpers. |
| [`assets/pck.h`](assets/pck.h) / [`.c`](assets/pck.c) | Streaming in-place Godot 3 PCK v1 & Godot 4 PCK v2 reader (`assets_pck_read_fd()`, `assets_pck_read_mem()`, `assets_pck_find()`, `assets_pck_extract_fd()`). |
| [`assets/cfg.h`](assets/cfg.h) / [`.c`](assets/cfg.c) | S-expression `~/.locus/assets.cfg` persistence (`assets_cfg_init/free/load/save`, roots, disabled packs, favorites `hset`, user tags `htable`). |
| [`assets/index.h`](assets/index.h) / [`.c`](assets/index.c) | 8-byte-aligned POD binary `assets.idx` format (`assets_idx_hdr`, `LAIX` v1, FNV-1a `payload_hash`), atomic writer (`assets_idx_save()`), `mmap` / memory loader (`assets_idx_open()` / `open_mem()`), and runtime hash/CSR indexes (`assets_catalog`). |
| [`assets/scan.h`](assets/scan.h), [`scan_pack.c`](assets/scan_pack.c), [`scan_link.c`](assets/scan_link.c), [`scan.c`](assets/scan.c) | Incremental library scanner (`assets_scan_build()`): walks roots via `dir_walk()`, parses `pack.json` / `.dungeondraft_tags` / `.dungeondraft_wall` / `.dungeondraft_tileset`, classifies Dungeondraft & loose assets, probes dimensions, and computes companion links (`assets_scan_link_range()`). |
| [`assets/query.c`](assets/query.c) | Token parser (`-neg`, `#tag`, `@pack`, plain), CSR `#tag` intersection, multi-field relevance scoring, sorting, and `id_to_pos` lookup (`assets_catalog_query()`). |
| [`assets/cache.c`](assets/cache.c) | 2-thread priority decode pool (`preview_q` before `thumb_q`), sharded `128px` WebP disk cache (`cache_webp_quality = 85`), `512px`-capped hover previews, and bounded main-thread GPU LRU caches (`render_tex_alloc()`). |
| [`assets/assets.h`](assets/assets.h) / [`.c`](assets/assets.c) | Public `struct assets_db` facade: lifecycle (`assets_db_alloc()`/`free()`), async/sync scanning, `assets_db_poll()` frame pump, query/metadata accessors, config mutations, and thumbnail/preview texture lookup. |

## Core Subsystems

### 1. Godot PCK v1/v2 Reader (`pck.{h,c}`)
- Parses little-endian `GDPC` v1 (Godot 3) and v2 (Godot 4, `file_base`
  offset addition) headers from file descriptors or memory without copying entry
  payloads.
- Rejects encrypted headers or per-entry `pck_flag_encrypted` flags, paths
  exceeding `assets_pck_path_max` (`4096`), embedded NULs, and `..` path
  traversal segments; strips leading `res://` prefixes before storing entries
  in `pck->pool`.
- `assets_pck_extract_fd()` extracts individual entries via `file_read_range_fd()`
  up to `max_bytes`.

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
  (`magic = 0x4C414958`, `version = 1`, FNV-1a `payload_hash`), written
  atomically via `file_write_atomic()`.
- `assets_idx_open()` maps `assets.idx` read-only via `mfile_open_opt()` with
  full section bounds, alignment, and `payload_hash` validation (`assets_idx_open_mem()`
  mirrors from aligned `owned` memory).
- Builds in-memory acceleration structures on open: `by_id` (`asset_id ->
  entry_ix + 1`), `pack_by_id`, lowercase `tag_by_name`, inverted CSR
  `tag_ranges`/`tag_postings`, per-kind counts, and overlaid `pack_disabled`
  flags (never mutating mapped bytes).

### 4. Config Persistence & Ranked Search (`cfg.{h,c}`, `query.c`)
- `~/.locus/assets.cfg` persists `tile_size`, `roots` (preserving the implicit
  `~/.locus/assets` root), `disabled_packs`, `favorites` URIs (`hset`), and
  `user_tags` (`htable`) via [`utils/config`](utils.md).
- `assets_query()` / `assets_catalog_query()` evaluate kind, pack, colorable,
  and favorites filters plus whitespace-separated `-exclude`, `#tag`, `@pack`,
  and plain tokens, intersecting CSR `tag_postings` when positive `#tag` filters
  are active.
- Plain tokens score across exact/prefix/substring name matches
  (`10000`/`5000`/`2500`), catalog + user tags (`1200`/`800`), pack metadata
  (`400`), and `rel_path` (`200`), sorting by `assets_sort_{relevance,name,pack}`
  with deterministic name/URI tie-breaking and O(1) `id_to_pos` selection lookup.

### 5. Priority Decode Workers, Sharded Disk Cache & GPU LRU (`cache.c`, `assets.c`)
- Two persistent worker threads (`cache_workers_count = 2`) drain `preview_q`
  strictly ahead of `thumb_q` and drop stale thumbnail requests whose
  `viewport_gen != c->viewport_gen`.
- Thumbnails (`128px`, `assets_thumb_px`) read/write sharded WebP files at
  `<cache_dir>/thumbs/<top-byte-hex>/<id-hex>.webp` (quality `85`,
  `file_write_atomic()`); hover previews downscale on demand up to `512px`
  (`assets_preview_max_px`) without disk caching.
- `assets_db_poll()` uploads up to `cache_poll_batch_max` (`8`) ready images per
  frame via `render_tex_alloc()` into bounded main-thread GPU LRU caches
  (`thumbs` cap `512`, `previews` cap `8`), posts `engine_redraw()` while
  more decoded items remain queued, and swaps finished async `worker_spawn()`
  scan catalogs atomically onto the main thread.

### 6. Headless & Test Isolation
- `struct assets_db_opts` accepts explicit `cfg_path`, `cache_dir`,
  `default_root`, and `no_default_root = true` so tests and headless runs never
  touch `~/.locus/`. When `!engine_has_gl()`, `render_tex_alloc()`/`free()` stub
  out GL texture calls while preserving GPU LRU eviction and state tracking.

## Tests

- [`test/assets_test.c`](../test/assets_test.c) aggregates `test/assets/`
  (`cache`, `cfg`, `index`, `pck`, `query`, `scan`, plus `assets_pck_fuzz` and
  `assets_idx_fuzz` with checked-in corpora under `test/corpus/`), executed via
  `make test-assets`, `make san-assets`, and `make valgrind-assets`.
