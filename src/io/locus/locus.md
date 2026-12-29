# Locus S-Expression File Format (`.locus` v1 & `.prefab` v1)

Canonical specification for native `.locus` map files (`version 1`) and
`.prefab` bundle files (`version 1`) implemented across
[`src/io/locus/`](locus.h), [`src/io/sexpr/`](../sexpr/write.c), and
[`src/io/prefab/`](../prefab/prefab.h).

## Lexical Grammar & Typed Literals

Serialized via [`src/utils/config.h`](../../utils/config.h) and
[`src/utils/token.h`](../../utils/token.h) (`io_locus_max_bytes = 256 MiB`,
`io_prefab_max_bytes = 16 MiB`):

- **Encoding**: UTF-8 S-expressions, 2-space pretty-printed indentation, `;`
  line comments.
- **Numbers**: Signed/unsigned 64-bit integers (`u64`/`i64`) and IEEE-754
  doubles formatted via Ryū (`writer_f64()` ensures a `.0` suffix so floats
  round-trip as `token_float` with bit-exact precision). Positive infinity for
  `shadow-h` serializes as symbol `inf`.
- **Booleans & Enums**: Unquoted lowercase `kebab-case` symbols (`true`,
  `false`, `square`, `miter`, `point`, etc.).
- **Strings**: Double-quoted UTF-8 (`"..."`) with standard backslash escapes.
- **Native typed literals** (readers accept legacy quoted equivalents for
  backwards compatibility):
  - **RGBA color**: `#RRGGBBAA` (8 uppercase hex digits, e.g. `#38BDF873`).
  - **Binary blob**: `%"<base64>"` (standard RFC 4648 Base64, wrapped inside
    quotes; used for `thumb` WebP and portable `embedded-assets` payloads).
  - **Path / Asset URI**: `$"<path>"` (canonical asset URI such as
    `$"dd:<pack_id>/<rel>"` or `$"fs:<root_id>/<rel>"`, never runtime hashes;
    control characters `< 0x20` are rejected).
- **World units**: All entity positions, curve points, radii, offsets, margins,
  and sizes are in **grid cells** (`1.0` = one cell); angles are in **radians**
  (clockwise).

### Serialization Policy (Default Resilience vs. Safe Omissions)

1. **Active properties stay explicit**: Every active visual, geometric, or
   structural parameter (`scale`, `tint`, `angle`, `join`, `shadow-h`, `visible`,
   `locked`, `printable`, etc.) is written even when it matches today's editor
   default so saved maps render identically if future editor defaults change.
2. **Safe omissions**:
   - **Mode-irrelevant parameters** are omitted (e.g. `miter-limit` outside
     `miter`; `start`/`end` when `none` and taper `len` when `last-seg`; wall
     `light` `tint`/`opacity` unless `translucent`; portal `light`
     `tint`/`opacity` unless `window`; `cone` on `point` lights and `angle` on
     point lights without a `cookie`; `band-soft`/`band-scope` when `bands == 0`;
     `snap` `hex` on square grids and `div` on hex grids; `bg` `asset`/`scale`
     when untextured; `(export ...)` `quality` on lossless formats, `lossless`
     outside lossless WebP, `tile` when untiled, `custom-w`/`custom-h` outside
     `custom` paper, and `size-cap-bytes` when `0`).
   - **Disabled optional sub-blocks** are omitted (`halo`/`box`, `end-cap`,
     `border`, `cut`, disabled `ambient`/`sun`/`ao`, `color-override`). Presence
     implies enabled; readers initialize omitted flags to `false` while still
     accepting legacy `(enabled false)`.
   - **Empty boilerplate** is omitted (`(name "")`, `(group 0)`, freestanding
     portal host fields, `(ring 0)`, empty `(cookie ...)`, transparent
     `(custom-color #00000000)`, empty `(items)` / `(links)` / entity lists,
     and all-`line` `(segs ...)`).

---

## `.locus` v1 Document Envelope

Header forms appear **before** `(levels ...)` so `io_locus_probe*()` can stop
immediately upon encountering `(levels` without parsing map geometry.

```lisp
(locus-map
  (version 1)
  (name "Map Name")
  (next-id-seq 90)
  (active-level 1)
  (level-count 1)
  (portable false)
  (grid ...)
  (palette ...)          ; optional on read (defaults to map_palette_default)
  (export ...)           ; optional — omitted when no per-map export prefs exist
  (thumb %"<base64>")    ; optional — <= 384px WebP preview
  (levels
    (level ...) ...)
  (embedded-assets ...)) ; present only when (portable true)
```

| Top-Level Form | Req | Notes |
| :--- | :---: | :--- |
| `(version <u64>)` | Yes | Must be `1..io_locus_version` (`1`); higher versions fail load. |
| `(name "<str>")` | No | Map title (`<= map_name_max` bytes). |
| `(next-id-seq <u64>)` | No | Monotonic ID allocator watermark (`>= 1`); bumped above max loaded seq on load. |
| `(active-level <u64>)` | No | Sequence ID of active level (falls back to `levels[0]`). |
| `(level-count <u64>)` | No | Header hint for fast `io_locus_probe*()`. |
| `(portable <bool>)` | No | Sticky flag marking portable self-contained saves. |
| `(grid ...)` | Yes | World grid geometry, PPI, units, snap, and style. |
| `(palette ...)` | No | Per-map quick-pick swatch palette. |
| `(export ...)` | No | Per-map print/image export preferences. |
| `(thumb %"<b64>")` | No | Embedded WebP thumbnail (`<= 384px`, probed by `ui_file_dialog`). |
| `(default-layers ...)` | — | Legacy form from older files; silently skipped on load. |
| `(levels ...)` | Yes | `1..map_max_levels` (`32`) ordered bottom-to-top. |
| `(embedded-assets ...)` | No | Transitive raw asset bytes + metadata for portable maps. |

Unknown top-level and nested forms in `.locus` (`strict = false`) are skipped
with `io_warn_unknown_form` for forward compatibility.

---

## Header Sub-Forms

### `(grid ...)`

```lisp
(grid
  (kind square)          ; square | hex-pointy | hex-flat
  (line solid)           ; solid | dashed | dots | crosshair
  (unit ft)              ; ft | m | mi | km | cells
  (snap (div 2))         ; square: (div 1|2|4); hex: (hex <bitmask>)
  (visible true)
  (w 24)
  (h 18)
  (ppi 300)
  (cell-in 1.0)
  (cell-scale 5.0)
  (color #E6EAF240))
```

### `(palette ...)`

```lisp
(palette
  (name "Tabletop Classics") ; omitted when empty
  (colors #FFFFFFFF #D8C39EFF ...)) ; 0..map_palette_max_colors (32)
```

### `(export ...)`

Optional per-map print/image export settings sharing the `io_print_opts` codec
with `~/.locus/locus.cfg` `(export-presets ...)`:

```lisp
(export
  (preset "Table Print")     ; optional matched preset name
  (format jpeg)              ; png | webp | jpeg
  (quality 85)               ; omitted on png and lossless webp (1..100)
  (lossless true)            ; emitted only when format=webp and lossless=true
  (scope active-level)       ; active-level | all-levels
  (ppi 300)                  ; 0 = match map grid PPI
  (cell-in 0.0)              ; 0.0 = match map grid cell-in
  (show
    (grid true)
    (lighting true)
    (non-print false))
  (tile                      ; omitted when untiled (tile.enabled == false)
    (enabled true)
    (paper letter)           ; paper key or custom
    (orient portrait)        ; portrait | landscape
    (custom-w 11.0)          ; emitted only when paper=custom
    (custom-h 17.0)          ; emitted only when paper=custom
    (margin 0.25)
    (overlap 0.25)
    (crop-marks true))
  (size-cap-bytes 20971520)) ; omitted when 0 (unlimited)
```

---

## Levels, Layers & Lighting

### `(level ...)`

```lisp
(level
  (id 1)
  (name "Level 1")
  (active-layer 2)
  (bg
    (asset $"dd:..." 1024 1024) ; omitted when untextured
    (scale 1.0)                 ; omitted when untextured
    (tint #FFFFFFFF)
    (blur-below false))
  (lighting ...)
  (layers (layer ...) ...)
  (paths (path ...) ...)        ; each entity list omitted when empty
  (walls (wall ...) ...)
  (portals (portal ...) ...)
  (objects (object ...) ...)
  (texts (text ...) ...)
  (lights (light ...) ...)
  (groups (group ...) ...)
  (areas (area ...) ...)
  (brushes (brush ...) ...))
```

### `(layer ...)`

```lisp
(layer
  (id 2)
  (name "Walls")
  (shadow-h inf)         ; non-negative float or symbol `inf`
  (slot 3)               ; 0 = none, 1..9 = Alt+1..9, 10 = Alt+0
  (visible true)
  (locked false)
  (printable true)
  (items                 ; omitted when empty; bottom-to-top Z-order
    (area-op 10 0)       ; (area-op <area_seq> <op_ix>)
    (brush 23)           ; (<kind> <entity_seq>)
    (wall 11)
    (object 12)))
```

### `(lighting ...)`

```lisp
(lighting
  (ambient               ; omitted if both out and in are disabled
    (out (color #A69CE0FF) (intensity 0.45))
    (in  (color #5C4A4EFF) (intensity 0.26)))
  (sun                   ; omitted if sun.enabled == false
    (color #FFF2D9FF)
    (intensity 1.0)
    (indoor 0.35)
    (azimuth 0.8)
    (elevation 0.65)
    (softness 0.08))
  (shadows
    (hard-walls false)
    (obj-shadows true)
    (smooth-obj-edges true)
    (soft-obj-shadows true)
    (denoise-shadows false))
  (ao                    ; omitted if ao.enabled == false
    (radius 0.5)
    (strength 0.35))
  (grade
    (exposure 1.0)
    (knee 0.8)
    (shadow-desat 0.25)
    (shadow-floor 0.02)
    (bands 0)            ; 0 (off) or 2..6
    (band-soft 0.35)     ; omitted when bands == 0
    (band-scope all)))   ; all | indoors | lights; omitted when bands == 0
```

---

## Shared Primitives & Entity Forms (`src/io/sexpr/`)

### Common Value Forms

- **Point**: `(<key> <x> <y>)` (e.g. `(pos 4.5 6.0)`).
- **Asset ref**: `(<key> $"<uri>" <w_px> <h_px>)` (e.g. `(asset $"dd:..." 256 256)`).
- **Entity metadata**:
  - In `.locus` (`by_seq = true`): `(id <seq>)`, `(layer <layer_seq>)` (for
    layered entities), optional `(group <group_seq>)` when grouped.
  - In `.prefab` (`by_seq = false`): `(local-id <u32>)`, `(layer "<name>")`,
    optional `(group <local_id>)`.
- **Optional name**: `(name "<str>")` omitted when empty.

### `(curve ...)`

```lisp
(curve
  (closed false)
  (catmull false)
  (pts
    (pt <x> <y> <fillet> <smooth_bool>) ...)
  (segs                  ; omitted when every segment is `line`
    (seg line)
    (seg bulge <bulge_f64>)
    (seg quad <c1x> <c1y>)
    (seg cubic <c1x> <c1y> <c2x> <c2y>)))
```

When `(segs ...)` is absent on read, the reader zero-fills `pts.len` `line`
segments.

### `(path ...)` & Path `(style ...)`

```lisp
(path
  (id 14) (layer 2) (group 9) (name "Road")
  (curve ...)
  (style
    (asset $"..." 512 128)
    (scale 1.0)
    (miter-limit 4.0)    ; emitted only when join == miter
    (flip false)
    (join round)         ; miter | bevel | round
    (tint #FFFFFFFF)
    (start fade len 1.5) ; omitted when none; `last-seg` omits <len>
    (end triangle last-seg)))
```

### `(wall ...)` & Wall `(style ...)`

```lisp
(wall
  (id 15) (layer 3)
  (curve ...)
  (style
    (asset $"..." 512 64)
    (scale 1.0)
    (miter-limit 4.0)    ; emitted only when join == miter
    (join miter)
    (flip false)
    (tint #FFFFFFFF)
    (end-cap             ; omitted when disabled or empty URI
      (asset $"..." 64 64))
    (light
      (height infinite)  ; infinite | layer
      (mode opaque)      ; opaque | translucent | none
      (tint #88CCFFFF)   ; emitted only when mode == translucent
      (opacity 0.5))))   ; emitted only when mode == translucent
```

### `(portal ...)`

```lisp
(portal
  (id 16) (layer 3)
  (host wall 15)         ; omitted when freestanding; or (host area-op <area_seq> <op_ix>)
  (asset $"..." 256 64)
  (ring 1)               ; hosted only; omitted when ring == 0
  (seg 0 0.5)            ; hosted only: (<seg_ix> <t>)
  (offset 0.0)           ; hosted only: lateral normal offset
  (pos 3.0 4.0)
  (angle 0.0)
  (scale 1.0)
  (flipped false)
  (cut 1.0)              ; omitted when cut.enabled == false; value is cut.scale
  (light closed))        ; closed | open | (light window #RRGGBBAA <opacity>)
```

Legacy verbose forms `(host none)`, `(cut <bool> <scale>)`, and 3-arg
`(light <state> #RRGGBBAA <opacity>)` remain accepted on read.

### `(object ...)`

```lisp
(object
  (id 17) (layer 4)
  (asset $"..." 256 256)
  (pos 6.0 5.0)
  (angle 1.5707963267948966)
  (scale 1.0)
  (flip false false)     ; (<flip_x> <flip_y>)
  (tint #FFFFFFFF)
  (custom-color #D94848FF)) ; omitted when alpha == 0
```

### `(text ...)`

```lisp
(text
  (id 18) (layer 6)
  (body "Room 1")
  (family "IBM Plex Sans")
  (style "Regular")
  (size 0.5)
  (align center)         ; left | center | right
  (pos 4.0 3.0)
  (angle 0.0)
  (color #FFFFFFFF)
  (halo                  ; omitted when halo.enabled == false
    (color #000000FF)
    (width 0.08))
  (box                   ; omitted when box.enabled == false
    (fill #16171AD2)
    (border #E6EAF280)
    (border-w 0.04)
    (padding 0.15)
    (radius 0.12)))
```

### `(light ...)`

```lisp
(light
  (id 19)
  (kind point)           ; point | cone
  (falloff smooth)       ; smooth | tabletop | sharp
  (enabled true)
  (style-bands 3)        ; omitted when 0 (inherit); 1 (off) or 2..6
  (cookie $"..." 256 256); omitted when empty
  (pos 5.0 5.0)
  (z 2.5)
  (radius (outer 6.0) (core 0.5) (source 0.25))
  (intensity 1.2)
  (center #FFCC80FF)
  (edge #FF7B29FF)
  (angle 0.0)            ; emitted for cone lights or lights with a cookie
  (cone                  ; emitted only when kind == cone
    (spread 0.8)
    (soft 0.25)))
```

### `(group ...)`

```lisp
(group
  (id 20) (group 19) (name "Table Set")
  (members               ; .locus only (omitted in .prefab)
    (object 17)
    (light 19)))
```

### `(area ...)`

```lisp
(area
  (id 21) (name "Tavern")
  (next-ring-id 2)
  (roofed true)
  (origin 0.0 0.0)
  (rings
    (ring (id 1) (curve ...)))
  (ops
    (op
      (id 22)            ; .locus only
      (kind floor)       ; floor | wall | path | scatter
      (layer 2)
      (target all)       ; (target all) | (target pick <ring_id> ...)
      ; kind=floor:
      (asset $"..." 512 512) (scale 1.0) (rotation 0.0) (tint #FFFFFFFF)
      (border            ; omitted when disabled or empty URI
        (asset $"..." 256 64) (flip false) (scale 1.0))
      ; kind=wall:    (style ...) — same as standalone wall style
      ; kind=path:    (style ...) — same as standalone path style
      ; kind=scatter:
      ;   (palette (entry (asset $"..." w h) (weight 1.0)) ...)
      ;   (seed 42) (density 1.0) (spread 0.5)
      ;   (scale <min> <max>) (rot <min> <max>)
      ;   (flip <h> <v>) (contain true)
      ;   (tint #FFFFFFFF) [(custom-color #RRGGBBAA)] (margin 0.0)
    )))
```

### `(brush ...)`

```lisp
(brush
  (id 23) (layer 2) (name "Moss")
  (asset $"..." 512 512) ; omitted when empty URI
  (origin 0 0)           ; integer grid-cell anchor
  (scale 1.0)
  (angle 0.0)
  (tint #FFFFFFFF)
  (tiles                 ; omitted when no non-zero chunks
    (tile 0 0 %"<base64>"))) ; <= 4096x4096 px lossless WebP macro-tiles
```

---

## Portable `(embedded-assets ...)`

Present only when `(portable true)`. Includes every asset URI referenced by
levels plus transitive companion links (`wall-end`, `cave`, `material`):

```lisp
(embedded-assets
  (asset
    (uri $"dd:ZwRO3T8z/textures/walls/stone.webp")
    (kind wall)          ; nil | object | floor | path | wall | portal | light | prefab
    (flags 4)            ; bitmask: 1=colorable, 2=wall_end, 4=from_pack
    (w 512)
    (h 64)
    (color-override true 0.1 0.04 0.1) ; omitted when disabled
    (links               ; omitted when empty
      (wall-end $"dd:ZwRO3T8z/textures/walls/stone_end.webp"))
    (data %"<base64>"))) ; raw source asset file bytes verbatim
```

---

## `.prefab` v1 Differences (`src/io/prefab/prefab.c`)

Stored in `~/.locus/prefabs/*.prefab` using the same shared `src/io/sexpr/`
entity forms with `strict = true` (unknown forms fail load) and `by_seq = false`:

```lisp
(prefab
  (version 1)
  (name "Campfire")
  (tags "camp" "light")
  (dim 3.5 3.5)
  (thumb %"<base64>")    ; optional WebP preview (strict binary literal)
  (items
    (object (local-id 1) (layer "Low Props") ...)
    (light (local-id 2) ...)))
```

- All item coordinates are origin-normalized (`origin` subtracted on save).
- Entities reference layers by name (`(layer "<name>")`) and groups/hosts by
  1-based `local-id` (portals use `(host <host_local_id> <area_op_ix>)`).
- Strict `version == 1` with native `%"..."` thumbnails (`io_prefab_version = 1`).
