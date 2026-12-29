# ADR-0019: Objects, Red-Channel Recoloring, Cross-Layer Groups, Prefabs, Universal Clipboard & System Fonts

| Field | Value |
| :--- | :--- |
| **Date** | 2026-12-22 |
| **Status** | Accepted |
| **Modules** | [`src/utils.md`](../../src/utils.md), [`src/engine.md`](../../src/engine.md), [`src/map.md`](../../src/map.md), [`src/assets.md`](../../src/assets.md), [`src/session.md`](../../src/session.md), [`src/panels.md`](../../src/panels.md), [`src/chrome.md`](../../src/chrome.md), [`src/editor.md`](../../src/editor.md) |
| **Refines** | [ADR-0011](0011-walls-portals-props-and-text.md), [ADR-0017](0017-curves-paths-walls-portals-and-select.md), [ADR-0018](0018-parametric-areas-and-extrusions.md) |

## Context

Implementing the `Objects` stage (formerly `Props` in `docs/todo.md`) introduces
standalone `map_object` stamps with Dungeondraft red-channel custom-color
recoloring, in-map Groups (`Ctrl+G`), cross-map Prefabs (`~/.locus/prefabs/`),
universal entity Copy/Cut/Paste/Duplicate (`Ctrl+C/X/V/D`), `Select` on-canvas
transform gizmos and intra-layer Z-order, and `Text` labels backed by dynamically
discovered Linux system fonts. Seven concrete architectural decisions were resolved
up front:

1. **Nomenclature collision**: `Object` was already used across `assets`, `map`,
   `session`, `cmds.toml` (`O`), and Dungeondraft packs (`textures/objects/`), while
   `Prop` appeared in default layer names (`Low/Mid/Tall Props`) and stage docs, and
   `Select (V)` named its all-entities tree tab `Objects`.
2. **Red-channel recoloring without SSBO bloat**: `struct gpu_quad` is packed to 64
   bytes (`rect`, `aux0`, `aux1`, `meta`), yet Dungeondraft colorable assets require
   both multiplicative `tint`, a `custom_color` replacement swatch, and per-pack
   `custom_color_overrides` thresholds (`min_redness`, `red_tolerance`,
   `min_saturation`).
3. **Cross-layer height-class Groups vs. single-layer Groups**: In Locus, shadow
   heights belong to layers (`Low/Mid/Tall Objects`, `Floor`, `Walls`), so a
   multi-part vignette (rug on `Floor`, table on `Mid Objects`, mugs on
   `Low Objects`, label on `Labels`) must retain per-member layers when grouped.
4. **Prefab storage & module DAG isolation**: `assets` compiles strictly below `map`
   (`common`, `utils`, `engine` only), yet Prefabs should be indexed, searched,
   tagged, favorited, and thumbnailed inside `assets_db` and `panels/assets` without
   introducing a `map` dependency in `assets`.
5. **Entity clipboard vs. Prefabs**: Copy/Cut/Paste/Duplicate across all entity
   kinds (including Areas, hosted portals, and nested groups) and Prefab save/stamp
   share identical deep-clone, ID-remapping, and layer-matching semantics.
6. **Dynamic system fonts without `libfontconfig`**: `engine/fonts.c` had a 16-face
   static cap and 4-bit face ID inside `font_glyph_key()`, while Linux desktops
   typically hold 200–1,000+ `.ttf`/`.otf` files.
7. **Text authoring & non-print GM layers**: Labels need natural multiline inline
   canvas editing alongside Inspector controls, and non-print GM notes
   (`!layer->printable`) need a subtle canvas cue without introducing special-case
   layer switchers.

## Decision

1. **Unified `Object` / `Items` nomenclature**:
   - Standardize on **`Object`** everywhere (`O` tool, `asset_kind_object`,
     `map_kind_object`, default layers `Low Objects` / `Mid Objects` /
     `Tall Objects` with `"Low Props"` fallback lookup for existing user configs,
     and stage/branch `Objects`/`objects`).
   - Rename the `Select (V)` all-entities tree tab from `Objects` to **`Items`**,
     matching the existing `"%zu items"` Inspector summary.
2. **64-byte `gpu_quad` Dungeondraft red-channel recoloring & uniform Object scale**:
   - `map_object` uses uniform `scale` (matching `map_portal` & Area Scatter),
     `pos`, `angle`, `flip.{x,y}`, and separate `tint` (multiplicative, default
     white) + `custom_color` (red-channel replacement when `a > 0` on
     `asset_flag_colorable` assets; also applied to colorable entries in Area
     Scatter).
   - `quad_tex.frag` packs `custom_color` into unused `meta.y` (`v_col1`), sets
     `tex_flag_recolor` (bit 1 of `meta.w`), and packs
     `(min_redness, red_tolerance, min_saturation)` as 3×8-bit unorms in `meta.w`
     bits `8..31`, keeping `struct gpu_quad` at 64 bytes. Un-premultiplied sRGB
     redness detection preserves highlight/shadow luminance
     (`custom_srgb * (r - neutral) + neutral`) before multiplicative `tint`.
3. **Layer-independent cross-layer nested Groups & `Select` OBB gizmos / Z-order**:
   - `struct map_group` lives on `map_level->groups` (like `areas`); groupable
     entities (`object`, `path`, `wall`, `portal`, `text`, `group`, future `light`;
     excluding `area`) carry a `map_id group_id` parent pointer (`<= 16` nesting
     depth, acyclic, bidirectionally validated in `map_validate()`), retaining their
     own layers and intra-layer Z-order.
   - Single-click selects the owning Group; double-click enters Group Edit isolation
     (`editor.group_edit`, stepping down nested levels; `Esc` or outside click
     pops/exits), alongside direct child selection in `Select -> Items`.
   - `Select (V)` renders a compact on-canvas OBB transform gizmo (4 corner
     uniform-scale handles + top rotation stem with `Shift` 15° snap) for Objects,
     Groups, Text, and freestanding Portals, and exposes intra-layer Z-order
     (`]`/`[`/`Ctrl+]`/`Ctrl+[`).
   - Area Scatter `Bake` removes the live Scatter op and creates standalone
     `map_object`s wrapped in a `map_group` named after the op.
4. **Shared `map_bundle`, self-contained `.prefab` files & universal editor clipboard**:
   - `src/utils/b64.{h,c}` provides reusable RFC 4648 base64 encode/decode (also
     reused by `Brush` and `Persist`).
   - `src/map/bundle.{h,c}` captures/instantiates ID-remapped multi-entity graphs
     (supporting Areas + extrusions, Paths, Walls + hosted Portals, freestanding
     Portals, Objects, nested Groups, and Text).
   - **Prefabs** serialize via `src/map/prefab.{h,c}` into single self-contained
     `~/.locus/prefabs/<slug>.prefab` S-expression files carrying an embedded base64
     WebP thumbnail (rendered via offscreen `render_target` at `256×256` on save).
     `assets` stays decoupled from `map` by peeking only the top-level
     `(prefab (name ...) (tags ...) (dim ...) (thumb "..."))` fields directly via
     `utils/config` + `utils/b64` in `assets/scan_prefab.c` and `assets/cache.c`,
     exposing `asset_kind_prefab` with full search, tags, favorites, `Prefab`
     filter, Delete, and direct stamping in `Object (O)` (matching saved layer names
     with active-layer fallback and wrapping stamped copies in a `map_group`).
   - **Copy/Cut/Paste/Duplicate** (`Ctrl+C`/`X`/`V`/`D`) uses an internal session
     `map_bundle` clipboard (never clobbering the OS text clipboard): `Ctrl+V`
     pastes centered at the cursor (or `+0.5, +0.5` cells if off-canvas), preserving
     original layers on the same level and matching by layer name across levels;
     `Ctrl+D` duplicates at `+0.5, +0.5` cells without altering the clipboard.
5. **Dynamic lazy system fonts & inline `Text (T)` authoring**:
   - Widen `enum font_face` to `uint16_t`, store dynamic faces in `arr(...)`, and
     switch `font_glyph_key()` to a 64-bit wyhash.
   - `src/engine/fonts_sys.c` lazily walks `~/.local/share/fonts`, `~/.fonts`,
     `/usr/local/share/fonts`, `/usr/share/fonts` via `dir_walk()`, probes
     `family_name`/`style_name` without holding open FDs, groups styles under sorted
     Families (embedded IBM Plex pinned first), and opens `FT_Face` on demand
     (`font_sys_resolve()`), persisting portable `(family, style)` on `map_text`
     with IBM Plex Sans fallback.
   - Add alignment-aware multiline `render_text()` (`align`, `centered`) and
     `font_{cursor,hit_test}_aligned()` to power inline on-canvas text editing
     (`editor.text_edit`) synced with the Inspector, plus subtle dashed canvas
     framing for Text on `!layer->printable` layers.

## Alternatives Considered

- **Single `color` field overloading tint + custom color**: Rejected; prevents
  darkening/tinting a recolored sprite and behaves inconsistently in mixed
  selections.
- **Paired `.prefab` + `.webp` files on disk**: Rejected; single self-contained
  `.prefab` files avoid orphaned thumbnails on copy/rename/delete.
- **OS clipboard serialization for map entities**: Rejected for now; keeps the OS
  text clipboard clean during mixed map/text editing.
- **Non-uniform `(scale_x, scale_y)` on Objects**: Rejected; uniform scale matches
  `map_portal` and Area Scatter cleanly without distorting top-down art.
- **Panel-only text editing**: Rejected; inline on-canvas typing with synced
  Inspector controls gives immediate spatial feedback for room labels and callouts.

## Consequences

- **Positive**: Uniform `Object`/`Items` terminology everywhere, zero SSBO growth
  for Dungeondraft red-channel recoloring, zero `map` coupling in `assets`, reusable
  `utils/b64` and `map_bundle` primitives ready for `Brush` and `Persist`, and 0 ms
  startup overhead for system font discovery.
- **Tradeoff**: `enum font_face` widens from 1 byte to 2 bytes (`struct font_spec`
  stays compact at 6 bytes), and `map_text` tracks a non-undoable `cached_dim`
  synced from FreeType so `map` stays strictly FreeType-free.
