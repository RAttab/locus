# ADR-0006: Indexed Asset Database, `.dungeondraft_pack` Support & Browser

| Field | Value |
| :--- | :--- |
| **Date** | 2026-12-11 |
| **Status** | Accepted |
| **Modules** | [`src/assets.md`](../../src/assets.md), `src/ux/assets/`, `src/utils/{fs,json,image_scale}.c` |

## Context

TTRPG map authors routinely maintain libraries of 30,000+ images (~5+ GB) across
hundreds of `.dungeondraft_pack` (Godot PCK v1/v2) archives and loose image
folders. Browsing, searching, and previewing must never block the UI, must avoid
duplicating gigabytes on disk, and must assign portable IDs so `.locus` maps
survive library directory moves.

## Decision

1. **Dedicated `src/assets/` module + prerequisite `utils/fs` & `utils/json`
   foundations**: Landed a fallible `utils/fs` overhaul (`dir_walk`,
   `file_read_range`, `file_write_atomic`), trailing-comma-tolerant
   `utils/json`, and premultiplied CPU box downscaling (`utils/image_scale`)
   first, then built `src/assets.{h,c}` depending on `utils` and `engine`.
2. **In-place reading + sharded cache**: Read `.dungeondraft_pack` (zero-copy
   `mmap` Godot PCK v1/v2) and loose PNG/WebP/JPEG roots directly in place
   without copying or unpacking source files.
3. **Locus-native kinds + bidirectional companion links**: Map Dungeondraft
   directories into Locus kinds (`object`, `floor`, `path`, `wall`, `portal`,
   `light`), decomposing caves (`floor`+`wall`) and materials (`*_tile`→`floor`,
   `*_border`→`path`), and indexing companion links (`wall ↔ wall_end`,
   `cave floor ↔ cave wall`, `material tile ↔ border`). Auto-detect unpacked
   Dungeondraft layouts in loose folders; otherwise use per-root default kind
   and subfolder-derived tags.
4. **Location-independent logical URIs**: Identify assets via
   `dd:<pack_id>/<rel_path>` and `fs:<root_id>/<rel_path>` (hashed to 64-bit
   `asset_id` in memory) so `.locus` maps and custom tags remain portable across
   library moves.
5. **Split binary index & S-expr user config**:
   - `mmap`-backed POD binary `~/.locus/cache/assets.idx` (`LAIX` v1, wyhash
     verified, incremental `(path, size, mtime)` reuse) for instant startup.
   - Separate S-expression `~/.locus/assets.cfg` for library roots, disabled
     packs, favorites, custom tags, and browser filter state (keeping
     `~/.locus/locus.cfg` churn-free).
6. **Priority background decode + sharded WebP disk cache + bounded GPU LRU**:
   2-thread `worker_pool` prioritizes `1024px` hover previews over `128px`
   visible tiles, caching thumbnails to `~/.locus/cache/thumbs/` as quality-85
   WebP and bounding GPU textures (`512` thumbs / `8` previews).
7. **Full `ux_assets` browser & Libraries modal**: Ranked multi-token search
   (`#tag`, `@pack`, `-exclude`, coverage-dominant scoring + OSA fuzzy
   fallback), cross-facet relevant Tags/Packs filters, virtualized
   `ui_tile_grid`, debounced hover preview, context menu, and Libraries & Packs
   modal. Red-channel recoloring shader deferred until editor object/floor
   tinting; smart tilesets & procedural roofs deferred to backlog.

## Options Considered

- **Copying/unpacking packs into `~/.locus/assets/`**: Rejected; wastes
  gigabytes of disk space on large libraries.
- **Content-hash asset IDs or raw filesystem paths**: Rejected; content hashing
  forces full-byte reads on initial scan, while raw paths break when folders
  move.
- **S-expression catalog cache or no disk index**: Rejected; parsing 37k+
  S-expr records on launch is noticeably slower than `mmap`-ing a POD binary
  index.
- **Keeping Dungeondraft's 11 categories 1:1**: Rejected; leaks third-party
  pack taxonomy into Locus's core tools.
- **Storing favorites/tags inside `~/.locus/locus.cfg`**: Rejected; avoids
  rewriting window/keybinding config on every favorite or tag edit.

## Consequences

- Startup over 37k+ assets is instantaneous via `mmap` `assets.idx`, scrolling
  remains smooth via virtualized `ui_tile_grid`, and `.locus` files can store
  portable canonical URIs with zero path fragility.
