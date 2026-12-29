# Dungeondraft Format 3 (`.dungeondraft_map`) Reference

Technical specification for Dungeondraft Format 3 map files and their bidirectional
mapping in [`src/io/dd/`](dd.h) (`util.c`, `import_entities.c`, `import.c`,
`export_entities.c`, `export.c`).

## Container & Value Conventions

- **Encoding**: Plain UTF-8 JSON (Godot 3 serialization; `io_dd_max_bytes = 128 MiB`).
- **World units**: `256.0` pixels per grid cell (`map_asset_ppc`). Divide by `256.0`
  on import; multiply by `256.0` on export. Angles are radians (clockwise, matching
  Locus world space).
- **Colors**: Lowercase hex strings **without** a `#` prefix, in **ARGB** byte order
  (`"aarrggbb"`), or 6-digit `"rrggbb"` (opaque). Swap channels when converting
  to/from Locus `RGBA`.
- **Node IDs**: Lowercase hexadecimal strings (`"1"`, `"a"`, `"1c"`). Freestanding
  portals use sentinel `"ffffffff"` for `wall_id`. `world.next_node_id` stores the
  next available hex ID.
- **Godot typed strings**:
  - `Vector2( x, y )` — 2D float pair (spaces around parentheses/commas are optional on parse).
  - `PoolVector2Array( x0, y0, x1, y1, ... )` — flat interleaved `x, y` float list (even count).
  - `PoolByteArray( b0, b1, ... )` — unsigned 8-bit integer list (`0..255`).
  - `PoolIntArray( i0, i1, ... )` — signed integer list (`-1` = empty tile cell).
- **Asset URIs**:
  - Custom packs: `res://packs/<pack_id>/<rel_path>` ↔ Locus `dd:<pack_id>/<rel_path>`.
  - Stock DD assets: `res://textures/<rel_path>` (resolved via
    `io_asset_resolver.resolve_dd()` when installed; preserved verbatim otherwise).
  - Non-DD Locus URIs (`fs:...`, etc.) export verbatim with `io_warn_lossy_export`.

---

## Top-Level Structure

```json
{
  "header": { ... },
  "world": { ... },
  "mod": { ... }
}
```

### `header`

| Field | Type | Notes |
| :--- | :--- | :--- |
| `creation_build` | `string` | Dungeondraft build string (Locus exports `"1.1.0.6"`). |
| `creation_date` | `object` | `{ year, month, day, weekday, dst, hour, minute, second }`. |
| `uses_default_assets` | `bool` | Whether stock DD assets may be referenced. |
| `asset_manifest` | `array<object>` | Referenced custom packs (`name`, `id`, `version`, `author`, `keywords`, `allow_3rd_party_mapping_software_to_read`, `custom_color_overrides: { enabled, min_redness, min_saturation, red_tolerance }`). |
| `editor_state` | `object` | Optional DD UI camera/tool state (ignored on import, omitted on export). |

### `world`

| Field | Type | Notes |
| :--- | :--- | :--- |
| `format` | `int` | Must be `3`; other versions are rejected on import. |
| `width`, `height` | `int` | Map size in grid cells (`1..map_grid_max_dim`). |
| `next_node_id` | `string` | Hex string for the next entity `node_id`. |
| `next_prefab_id` | `string` | Hex string (exported as `"0"`). |
| `grid` | `object` | `{ "color": "<aarrggbb>", "texture": "res://textures/grid/line.png" \| ".../dotted_line.png" }` (`"dotted"` maps to `map_grid_line_dashed`). |
| `wall_shadow` | `bool` | Global wall shadow toggle (exported `true`). |
| `object_shadow` | `bool` | Global object shadow toggle (exported `true`). |
| `trace_image_visible` | `bool` | Trace image overlay flag (exported `false`). |
| `embedded` | `object` | Embedded custom asset blobs (exported empty `{}`). |
| `levels` | `object` | Dictionary keyed by non-negative integer strings (`"0"`, `"1"`, …), sorted ascending bottom-to-top on import. |

### `mod` (Third-Party Mods — Import Only)

Locus does not emit third-party mod blocks on export, but inspects `mod.snappy_mod`
on import to recover hex grids:

- `mod.snappy_mod.custom_grid_enabled` (`bool`): when `true`, reads
  `mod.snappy_mod.custom_preset.active_geometry`:
  - `1` → `map_grid_hex_flat` (flat-top hexes)
  - `2` → `map_grid_hex_pointy` (pointy-top hexes)
- Otherwise the imported grid defaults to `map_grid_square` at `256` PPI
  (`1.0"`/cell). Exporting a hex map warns (`io_warn_lossy_export`) and writes a
  standard square grid.

---

## Per-Level Schema (`world.levels["<n>"]`)

| Field | Type | Status |
| :--- | :--- | :--- |
| `label` | `string` | Imported/exported as `map_level.name`. |
| `environment` | `object` | Imported/exported (`baked_lighting`, `ambient_light`). |
| `layers` | `object` | Z-keyed layer name dictionary (imported/exported). |
| `patterns` | `array` | Imported as single-ring Floor Areas; exported from Floor Area ops. |
| `walls` | `array` | Imported/exported (including nested hosted `portals[]`). |
| `portals` | `array` | Freestanding portals (`wall_id == "ffffffff"`). |
| `paths` | `array` | Imported/exported (Area Path ops baked on export). |
| `objects` | `array` | Imported/exported (Area Scatter ops baked on export). |
| `lights` | `array` | Imported/exported (cone lights & non-default `z` warn on export). |
| `texts` | `array` | Imported/exported (`texts_vis` exported `true`). |
| `terrain` | `object` | Unsupported — warns on import if `enabled == true`. |
| `water` | `object` | Unsupported — warns on import if `polygons` or `tree` non-empty. |
| `cave` | `object` | Unsupported — warns on import if `bitmap` has non-zero bytes. |
| `tiles` | `object` | Unsupported — warns on import if `cells` contains any value `!= -1`. |
| `roofs` | `object` | Unsupported — warns on import if `roofs` array non-empty. |
| `materials` | `object` | Unsupported — warns on import if non-empty. |
| `shapes` | `object` | Unused legacy building helper (`{ polygons, walls }`, exported empty). |

---

## Layer Z-Buckets & Shadow Heights

Dungeondraft stores layer ordering as integer Z keys in `level.layers` and
per-entity `"layer"` fields:

| DD Layer Z | Standard DD Name | Locus `shadow_h` on Import | Export Rule (`io_dd_export_layer_z`) |
| :---: | :--- | :---: | :--- |
| `-400` | Below Ground | `0.0` | Bottom-most `shadow_h <= 0` layer when 2+ ground layers exist |
| `-100` | Below Water | `0.0` | Other `shadow_h <= 0` layers below walls |
| `100` | User Layer 1 | `0.0` | `0 < shadow_h <= 0.75` |
| `200` | User Layer 2 | `1.0` | `0.75 < shadow_h <= 1.5` |
| `300` | User Layer 3 | `2.0` | `1.5 < shadow_h < 3.0` |
| `400` | User Layer 4 | `3.0` | `3.0 <= shadow_h <= 3.25` |
| `500` | *(Walls — implicit)* | `∞` | `isinf(shadow_h)` |
| `700` | Above Walls | `4.0` | `shadow_h > 3.25` (finite) |
| `900` | Above Roofs | `0.0` | `shadow_h <= 0` positioned above walls |
| `1000` | *(Labels — implicit)* | `0.0` | Imported texts only (DD texts have no per-item `layer`) |

- On import, only Z buckets referenced by entities (plus implicit `500` for
  walls/portals and `1000` for texts) are created, sorted ascending, and capped at
  `map_max_layers` (`64`, merging excess Z buckets into the nearest kept layer with
  a warning).
- Non-standard Z values (e.g. hand-edited layers between `500` and `700`) are
  preserved as distinct Locus layers with interpolated `shadow_h`.

---

## Lighting & Environment Calibration

- **`environment.ambient_light`** (`"aarrggbb"`): Dungeondraft multiplies albedo in
  **sRGB space**. On import, Locus converts `(r, g, b)` to linear RGB, takes
  `intensity = max(lr, lg, lb)`, normalizes the chromaticity back to sRGB for
  `ambient.{out,in}.color`, disables `sun`, and sets `ao.strength = 0.25`. On
  export, `ambient.out` is re-encoded via
  `linear_to_srgb_u8(srgb_to_linear(c) * intensity)`.
- **`lights[]`**:
  - Fields: `position` (`Vector2` px), `rotation` (rad), `range` (**grid cells**,
    not pixels), `intensity` (float), `color` (`"aarrggbb"`), `texture` (URI),
    `shadows` (`bool`), `node_id`.
  - Stock DD textures (`point.png`, `soft.png`, `fragments.png`) import as plain
    point lights with `falloff = map_light_falloff_smooth`, `z = 2.5`,
    `core = 0.25 * outer`. Any other texture imports as `map_light.cookie`.
  - **Intensity gain** (`io_dd_light_gain()`): scales DD's sRGB additive `Light2D`
    energy into Locus's linear HDR lightmap by
    `1.6 * clamp(srgb_peak / linear_peak, 1.0, 2.0)` on import, and divides by the
    same factor on export.
  - Non-shadow lights (`shadows == false`) warn on import; cone lights and
    non-default `z` (`|z - 2.5| > 0.5`) warn on export.

---

## Entity Mappings

### `walls[]` & Hosted `portals[]`

- **Wall fields**: `points` (`PoolVector2Array` px, world space), `texture`, `color`
  (`"aarrggbb"`), `loop` (`bool`), `type` (`1`), `joint` (`0` = miter, `1` = bevel,
  `2` = round), `normalize_uv` (`true`), `shadow` (`bool` → `opaque` / `none`),
  `node_id`, `portals[]`.
- **Hosted portal fields**: `position` (`Vector2` px), `rotation` (rad), `scale`
  (`Vector2( 1, 1 )`), `direction` (`Vector2( cos, sin )`), `texture`, `radius`
  (half-width in px → `scale = 2 * radius / asset_w`), `point_index` (segment
  index), `wall_id` (parent wall `node_id`), `wall_distance` (`point_index + t`
  along polyline segment), `closed` (`bool` → `closed` / `open`), `node_id`.
- On import, if `wall_distance - point_index` falls outside `[0, 1]`, placement
  falls back to closest-point projection of `position` onto the wall polyline.
- On export, curved walls are flattened to polylines, Area Wall ops are baked
  (`map_area_bake_wall()`), and portals anchored to curves/areas have their
  `(point_index, wall_distance)` re-evaluated on the flattened polyline.

### Freestanding `portals[]`

- Same schema as hosted portals at `level.portals[]`, distinguished by
  `wall_id == "ffffffff"` (or empty). Hosted portals may also appear duplicated in
  `level.portals[]` in some DD builds and are skipped there when `wall_id` is
  non-sentinel.

### `paths[]`

- **Fields**: `position` (`Vector2` px, local origin), `rotation` (rad), `scale`
  (`Vector2`), `edit_points` (`PoolVector2Array` px in **local** space relative to
  `position`), `smoothness` (`> 0` → `catmull_rom = true`), `texture`, `width` (px →
  `scale = width / asset_h`), `layer` (int Z), `fade_in`, `fade_out`, `grow`,
  `shrink`, `block_light`, `loop`, `node_id`.
- On import, each local point `p` transforms to world cells via
  `(position + rot(p * scale)) / 256.0`. `grow`/`shrink` take precedence over
  `fade_in`/`fade_out` (`path_end_triangle` vs `path_end_fade`).
- On export, paths with Bezier handles or corner fillets are flattened
  (`smoothness = 0.0`), Area Path ops are baked, and `edit_points` are emitted
  relative to `pts[0]`.

### `patterns[]` (Floors / Areas)

- **Fields**: `position` (`Vector2` px), `shape_rotation` (rad, rotates polygon),
  `scale` (`Vector2`), `points` (`PoolVector2Array` px, single simple polygon ring),
  `layer` (int Z), `color` (`"aarrggbb"`), `outline` (`bool` →
  `floor.border.enabled`), `texture`, `rotation` (rad, rotates floor texture),
  `node_id`.
- Dungeondraft patterns do **not** support hole rings. On export, Floor Area ops
  with holes are recursively bisected through hole interiors via
  `poly_bool_intersect` (up to `io_dd_max_hole_splits = 64` splits) into simple
  hole-free patterns; if holes remain after the split cap, hole rings are omitted
  with `io_warn_lossy_export`. If `border.enabled` is set on a split holed Area, a
  warning notes internal split seams.

### `objects[]`

- **Fields**: `position` (`Vector2` px), `rotation` (rad), `scale` (`Vector2`),
  `mirror` (`bool`), `texture`, `custom_color` (optional `"aarrggbb"`, omitted when
  transparent), `layer` (int Z), `shadow` (`bool`), `block_light` (`bool`),
  `node_id`.
- On import: `scale = 0.5 * (|sx| + |sy|)`, `flip.x = mirror ^ (sx < 0)`, `flip.y = (sy < 0)`.
- On export: `scale = Vector2( s, flip.y ? -s : s )`, `mirror = flip.x`. Area
  Scatter ops are baked (`map_area_bake_scatter()`) into individual objects.

### `texts[]`

- **Fields**: `text`, `position` (`Vector2` px), `font_name`, `font_size` (px at
  `64 px/cell`), `font_color` (`"aarrggbb"`), `box_shape` (`0` = none, `1` = rect,
  `2` = rounded), `box_border_width` (px at `64 px/cell`), `box_background_color`,
  `box_border_color`, `node_id`.
- On export, text rotation and halos emit `io_warn_lossy_export` because DD texts do
  not support them.

---

## Unsupported DD Sections (Future Reference)

Observed structure in real Format 3 files for future import/export support:

- **`terrain`**:
  `{ enabled, expand_slots, smooth_blending, texture_1..texture_4, splat: "PoolByteArray(...)" }`
  — 4-channel (`RGBA`) vertex/sub-cell weight splatmap blending 4 terrain textures
  (8 slots when `expand_slots == true`).
- **`tiles`**:
  `{ cells: "PoolIntArray(...)", colors: ["aarrggbb", ...], lookup: { "0": "res://...", ... } }`
  — per-cell grid of integer indices into `lookup` (`-1` = empty) paired with
  per-cell tint colors.
- **`cave`**:
  `{ bitmap: "PoolByteArray(...)", entrance_bitmap: "PoolByteArray(...)", ground_color, wall_color, texture }`
  — sub-cell occupancy bitmasks defining carved cave interiors and entrances.
- **`water`**: `{ disable_border, polygons: [...], tree: [...] }` — nested water
  polygons with shore/deep color transitions.
- **`roofs`**: `{ shade, shade_contrast, sun_direction, roofs: [...] }` — parametric
  pitched/hipped roof objects.
- **`materials`**: layer-keyed dictionary of brush-painted material masks.

---

## Known Lossy Conversions & Warnings

- **Import warnings (`io_warn_unsupported_feature`)**: enabled `terrain`, non-empty
  `water` / `cave` / `roofs` / `materials` / `tiles`, non-shadow lights
  (`shadows == false`), and levels exceeding `64` distinct Z layers.
- **Export warnings**: `io_warn_lossy_export` for hex grids (written as square),
  nested groups (flattened), cone lights (exported as point), non-default light `z`,
  text rotation & halos, non-DD asset URIs, and split/omitted Area hole rings;
  `io_warn_unsupported_feature` when exporting levels containing terrain brush masks
  (`lvl->brushes`).
- **Not represented in DD**: terrain brush masks (`map_brush`), Locus level
  backgrounds (`map_level.bg`), `blur_below`, per-layer printability/locking,
  `wall_end` caps, translucent walls/windows, `sun`/contact AO/color grading/style
  bands, and color palettes.
