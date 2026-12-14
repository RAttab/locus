# Module: `editor`

Authoritative TTRPG map domain model and world-space coordinate math.

## Files

| File | Role |
| :--- | :--- |
| [`editor.h`](editor.h) | Umbrella header exposing `utils` primitives and `editor/coord.h`. |
| [`editor.c`](editor.c) | Unity translation unit `#include`-ing `editor/coord.c`. |
| [`editor/coord.h`](editor/coord.h) | `struct coord`, `struct coord_rect`, sector/area iterators, and `coord_scale` zoom math (`make_coord_scale`). |
| [`editor/coord.c`](editor/coord.c) | Hex string formatters (`coord_str`, `coord_scale_str`) and logarithmic zoom stepping (`coord_scale_inc`). |

## World Coordinate System (`coord.h`)

`struct coord` is an 8-byte packed `{ uint32_t x, y }` pair partitioning each
32-bit axis into three hierarchical tiers:

| Tier | Bits | Shift | Span / Mask | Hex Format (`coord_str`) |
| :--- | :--- | :--- | :--- | :--- |
| **Top** | `8` (`31..24`) | `24` | `256` areas per axis | `TT.__.____` |
| **Area** | `8` (`23..16`) | `16` | `256` sectors per area (`coord_area_inc = 1 << 24`) | `__.AA.____` |
| **Sector** | `16` (`15..0`) | `0` | `65,536` units per sector (`coord_sector_size = 1 << 16`) | `__.__.SSSS` |

- **Sentinels**: `coord_nil()` is `{0, 0}` (`coord_is_nil()`); world origin for
  new maps is `coord_center()` (`{UINT32_MAX / 2, UINT32_MAX / 2}`).
- **Hash/ID packing**: `coord_to_u64()` / `coord_from_u64()` losslessly pack a
  non-nil `struct coord` into a `uint64_t` suitable as an `htable` or `hset` key.
- **Formatting**: `coord_str()` writes `23` chars (`"TT.AA.SSSS x TT.AA.SSSS"`,
  no NUL terminator; `coord_str_len = 23`).

## Bounding Rects & Grid Iteration

- `struct coord_rect { struct coord top, bot; }`: Normalized via
  `make_coord_rect(a, b)` so `top` holds component-wise minima and `bot` holds
  maxima.
- `coord_rect_contains()`, `coord_rect_intersect()`, `coord_rect_center()`.
- `coord_rect_next_sector(rect, it)` / `coord_rect_next_area(rect, it)`:
  Stateless grid iterators over all sectors or areas overlapping `rect`. Pass
  `coord_nil()` to start; returns `coord_nil()` when exhausted.

## Zoom Scaling (`coord_scale`)

- `coord_scale` (`int64_t`) represents a fixed-point **zoom-out factor**
  (world units per logical screen unit, with `4` fractional bits where
  `make_coord_scale()` returns `coord_scale_min = 16`, meaning `1:1`).
- `coord_scale_mult(scale, screen_delta)` (`(val * scale) / 16`): Converts
  logical screen units (`engine_area()`) into world coordinate deltas (e.g.,
  camera panning and cursor-to-world picking).
- `coord_scale_div(scale, world_delta)` (`(val * 16) / scale`): Converts world
  coordinate deltas into logical screen units.
- **Direct world rendering**: Rather than manually scaling every vertex to
  screen pixels, map views convert the visible viewport into a world
  `struct coord_rect` and pass it as a `struct render_proj` via
  `render_proj_push()` (or `*_opts.area`), letting `render.c`'s
  `double`-precision projection map 32-bit world coordinates straight to
  physical screen pixels before shader NDC conversion.
- `coord_scale_inc(scale, dir)`: Steps `scale` out (`dir > 0`) or in (`dir < 0`)
  proportional to `2^(msb - 4)` so zoom speed stays uniform across scales.
- `coord_scale_str()`: Formats zoom as 6 chars `"xTT.BB"` (`coord_scale_str_len`).

## Planned Expansion

Per [`docs/project.md`](../docs/project.md) and
[`docs/todo.md`](../docs/todo.md), the current Legion-derived `top.area.sector`
`coord` scheme will be replaced by a `double` **grid-cell + mutable `GridPPI`**
world space, and this module will house `.locus` map documents, levels,
height-class layers, spatial indexing, branching undo/redo history, abstract
parametric areas, terrain masks, paths, walls, portals, objects/prefabs, text,
and per-level lighting.
