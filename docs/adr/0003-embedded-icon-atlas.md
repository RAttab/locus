# ADR-0003: Embedded HiDPI UI Icon Atlas Pipeline

| Field | Value |
| :--- | :--- |
| **Date** | 2026-12-08 |
| **Status** | Accepted |
| **Modules** | `res/icons/manifest.toml`, `scripts/update-icons.py`, `src/engine/icons*.{h,c}` |

## Context

Locus ships as a single self-contained binary (`#embed`) and needs crisp,
HiDPI-scaled UI icons across `1x` and `2x` displays without committing entire
upstream icon packs to git or adding runtime SVG/build dependencies to
`make locus`.

## Decision

1. **Tabler Icons (MIT) baseline with `1.5px` stroke weight**: Selected Tabler
   for broad technical/CAD/editor coverage while overriding its default `2.0px`
   stroke to `1.5px` (with per-icon overrides) for crisp Iconoir-like density.
   UI icons stay separate from map-making asset packs (`src/assets/`).
2. **Offline manifest + pre-packed lossless WebP atlas**:
   - Curated icon roster lives in [`res/icons/manifest.toml`](../../res/icons/manifest.toml);
     upstream SVGs cache in gitignored `res/icons/upstream/` via
     `make icons-fetch`.
   - `make icons` runs [`scripts/update-icons.py`](../../scripts/update-icons.py)
     to rasterize and pack [`res/icons/atlas.webp`](../../res/icons/atlas.webp)
     and generate `src/engine/icons_db.{h,c}` (`enum icon_id`, `outline` and
     `filled` styles, bucket UVs), committed to git so `make locus` has zero
     Python/SVG build dependencies.
3. **Physical HiDPI bucket ladder `{16, 24, 32, 48, 64}` px**: `render_icon()`
   picks the smallest bucket `>= ceil(logical_px * scale)` for sharp sampling
   without mipmap bleeding (`2px` gutter padding).
4. **Tintable monochrome default + multicolor flag**: Monochrome icons rasterize
   as white alpha-tinted sprites inheriting widget ink; multicolor icons (e.g.,
   app emblem) render untinted.
5. **Eager GPU upload + full lookup API**: `icons_init()` uploads the single
   atlas once when GL is active; exposes `render_icon()`, `icon_lookup()`,
   `icon_name()`, and `icon_find()`.

## Options Considered

- **Phosphor / Solar / Iconoir as primary pack**: Phosphor and Solar had less
  CAD/drafting coverage; Iconoir's style was appealing (`1.5px` stroke), which
  we captured by overriding Tabler's stroke width while keeping Tabler's larger
  drawing-primitive coverage.
- **Individual per-icon files + runtime shelf-packing**: Rejected; complicates
  packaging, slows startup, and risks atlas fragmentation compared to one
  offline-packed WebP texture.
- **Strict `GL_R8` monochrome-only atlas**: Rejected; prevents multicolor
  emblem/status icons.
- **S-expression manifest or implicit `make locus` regeneration**: Rejected;
  TOML is clean for Python stdlib `tomllib`, and decoupling `make icons` keeps
  standard builds offline and dependency-free.

## Consequences

- Adding a new UI icon is a 1-line edit in `res/icons/manifest.toml` +
  `make icons` (documented in `add-resource` skill).
- All UI icons batch into a single `GL_SRGB8_ALPHA8` texture bind.
