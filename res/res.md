# Resources (`res/`)

All runtime assets live under `res/` and are baked into the `locus` binary's
`.rodata` section via C23 `#embed` (see [`docs/build.md`](../docs/build.md) for
the build pipeline).

## Directory Inventory

| Directory | Files | Baked Arrays (`#embed`) | Loader |
| :--- | :--- | :--- | :--- |
| `res/font/` | 3 `IbmPlexSans{Regular,Bold,Italic}.otf` + 16 `IbmPlexMono*.otf` faces, `info.txt`, `license.txt` | `db_font_{ui,mono}_{regular,bold,italic}` | [`src/engine/fonts.c`](../src/engine/fonts.c) |
| `res/icons/` | `manifest.toml`, `atlas.webp`, `custom/{locus_emblem,mouse_left,mouse_right,mouse_wheel,key_arrows}.svg` (plus gitignored `upstream/` cache) | `db_icons_atlas` | [`src/engine/icons_db.c`](../src/engine/icons_db.c), [`src/engine/icons.c`](../src/engine/icons.c) |
| `res/shaders/` | `quad.vert`, `quad_{prim,tex,font}.frag`, `mesh.{vert,frag}`, `brush_mask.{vert,frag}`, `light_height.{vert,frag}`, `light_fs.vert`, `light_{mip,roof_mip,ao,denoise,composite,composite_tiles}.frag`, `light_accum.{vert,frag}`, `blur.frag` | `db_shader_{quad_vert,quad_prim_frag,quad_tex_frag,quad_font_frag,mesh_vert,mesh_frag,brush_mask_vert,brush_mask_frag,light_*,blur_frag}` | [`src/engine/shaders.c`](../src/engine/shaders.c) |

## Formats & Constraints

### Fonts (`res/font/`)
- **Typefaces**: IBM Plex Sans (`IbmPlexSans{Regular,Bold,Italic}.otf`,
  proportional UI faces) and IBM Plex Mono (`IbmPlexMono*.otf`, fixed-width
  faces), licensed under the SIL Open Font License 1.1 (`res/font/license.txt`).
- **Active weights**: `Regular`, `Bold`, and `Italic` are embedded for both IBM
  Plex Sans (`font_face_ui*`) and IBM Plex Mono (`font_face_mono*`); the
  remaining 13 IBM Plex Mono weights remain available in `res/font/` if needed.
- **Rasterization**: `engine/fonts.c` opens embedded (and dynamically loaded)
  scalable faces from memory/file via FreeType and shelf-packs hinted raster and
  `FT_RENDER_MODE_SDF` glyphs on demand into a `2048x2048` `GL_R8` atlas
  texture.

### UI Icons (`res/icons/`)
- **Sources & licensing**: Primary UI icons are sourced from **Tabler Icons**
  (`v3.56.0`, MIT License, Copyright (c) 2020–2026 Paweł Kuna) via pinned
  SHA-256 tarball cached locally in gitignored `res/icons/upstream/tabler/`
  (stamped by `res/icons/upstream/<source>.<sha256>.stamp`), paired with
  committed custom SVGs/rasters in `res/icons/custom/` (e.g. multicolor
  `locus_emblem.svg`).
- **Manifest & regeneration**: [`res/icons/manifest.toml`](icons/manifest.toml)
  declares pinned upstream sources, defaults (`buckets = [16, 24, 32, 48, 64]`,
  `padding = 2`, `stroke_width = 1.5`, `filled_stroke_width = 2.0`), and the curated
  `105`-icon roster (`icon_len = 106`, including `gauge`, `pause`, `play`,
  `paint`, `blur`, `help`, `bool_intersect`, `assets`, `star`, `palette`, `link`,
  `refresh`, `tag`, `rows`, `map`, `history`, `bookmark`, `crosshair`, `focus`,
  `printer`, `printer_off`, `swap`, `stack_{back,backward,forward,front}`,
  `mouse_{left,right,wheel}`, `key_{arrows,enter,space,shift}`). Run `make icons`
  (`scripts/update-icons.py`) to
  fetch missing upstream packs, rasterize all `outline` + paired `filled` variants
  (using native Tabler `filled/` SVGs when present and synthesizing bold
  `filled_stroke_width` variants for stroke-only mono SVGs) across all 5 physical
  buckets, pack `res/icons/atlas.webp` (lossless WebP), regenerate
  [`src/engine/icons_db.h`](../src/engine/icons_db.h) and
  [`src/engine/icons_db.c`](../src/engine/icons_db.c), and write a visual contact
  sheet to `build/icons/preview.png`.
- **Color & GPU upload**: Monochrome icons normalize strokes/fills to `#ffffff`
  for arbitrary linear premultiplied tinting via `quad_tex.frag`; icons marked
  `color = true` preserve original RGB hues in the same `GL_SRGB8_ALPHA8`
  atlas (`no_mipmaps = true`, `GL_LINEAR`, `GL_CLAMP_TO_EDGE`, `2px` gutter
  padding). `icons_init()` decodes and uploads `db_icons_atlas` once at startup
  when `engine_has_gl()` is true.

### Shaders (`res/shaders/`)
- **Target**: GLSL `#version 450 core`, validated at build time with
  `glslang --glsl-version 450` and compiled/linked on startup.
- **Programs**:
  - `quad_prim` (`quad.vert` + `quad_prim.frag`): SSBO-backed (`binding = 0`,
    `struct gpu_quad`) analytic SDF primitives (`render_quad_rect` rounded/stroked
    rects, `render_quad_line` round/butt/square gradient lines, `render_quad_circle`
    rings/cones — each supporting analytic dashing via `struct render_dash` —
    `render_quad_ellipse` hollow/stroked ellipses via Eberly safeguarded
    `sd_ellipse()`, `render_quad_checker` transparency checkerboards, and
    `render_quad_grid` single-quad solid/dashed/dots/crosshair grids), unpacking
    sRGB colors to linear premultiplied RGBA.
  - `quad_tex` (`quad.vert` + `quad_tex.frag`): SSBO-backed textured quads
    sampling premultiplied `sampler2D u_tex` (`binding = 0`) multiplied by linear
    tint `v_col0`, supporting `tex_flag_alpha_mask` (`v_col0 * tex.a`) and
    `tex_flag_recolor` (Dungeondraft sRGB red-channel replacement toward
    `v_col1` using packed unorm8 thresholds in `v_meta.w` bits `8..31`).
  - `quad_font` (`quad.vert` + `quad_font.frag`): SSBO-backed hybrid raster/SDF
    glyph quads sampling the `2048x2048` `GL_R8` atlas (`binding = 0`).
    `v_aux1.z < 0.5` samples hinted grayscale coverage; `v_aux1.z >= 0.5` renders
    `fwidth`-antialiased SDF glyphs with optional outer halo (`v_aux1.w`, `v_col1`).
  - `mesh` (`mesh.vert` + `mesh.frag`): Indexed triangle meshes (`vs_pos`,
    `vs_uv`, `vs_edge`, `vs_q`, `vs_rgba` unpacked to linear premultiplied RGBA)
    with optional texture sampling (`u_flags & 1u`), `fwidth(edge)` edge
    anti-aliasing (`u_flags & 2u`), alpha-mask tint wash (`u_flags & 4u`), and
    projective `v`/`edge` division by `v_q` (`u_flags & 8u`) for tapered ribbons.
  - `brush_mask` (`brush_mask.vert` + `brush_mask.frag`): SSBO-backed
    (`binding = 0`, `struct gpu_quad`) dual-texture masked-floor quads sampling
    repeating floor albedo (`u_tex`, `binding = 0`, optional `has_tex` bit 0) at
    affine rotated/scaled UVs and a `GL_R8` chunk/atlas mask (`u_mask`,
    `binding = 1`) with `m <= 0.0` discard and `alpha_mask` (bit 1) wash mode.
  - `light_height` (`light_height.vert` + `light_height.frag`): Pass 1 object
    height stamping (`GL_RG16F` with `GL_MAX` blending and `alpha_cut` discard)
    for textured sprites, triangulated polygons, and uniform-height RGBA targets.
  - `light_mip` (`light_fs.vert` + `light_mip.frag`): Pass 1b `2x2 max()`
    downsample with conservative odd-dimension handling up to `1x1` `h_max`.
  - `light_roof_mip` (`light_fs.vert` + `light_roof_mip.frag`): Builds `GL_RG8`
    `(min_roof, max_roof)` mip pyramid from `roof_mask` for sun/transit/denoise culling.
  - `light_ao` (`light_fs.vert` + `light_ao.frag`): Pass 2 8-dir (or 4-dir
    `u_fast_ao`) jittered height-buffer and `16×16` grid-binned wall-base contact
    AO into cached `GL_R8`.
  - `light_accum` (`light_accum.vert` + `light_accum.frag`): Pass 3 `GL_RGBA16F`
    HDR accumulation (ambient*AO with optional `R8` `roof_mask`, global sun using
    `u_roof_mip` at `binding = 7` and `eval_obj_visibility_rays()` max-mip fan
    pre-checks, and instanced local point/cone lights with SSBO walls at
    `binding = 1..3`, optional rotated RGB cookie textures via `u_cookie_tex` at
    `binding = 6`, and coarse-to-fine mip raymarching).
  - `light_denoise` (`light_fs.vert` + `light_denoise.frag`): Optional two-pass
    separable joint bilateral filter (`H` then `V`, scissored on dynamic-only updates)
    over `GL_RGBA16F` HDR lightmaps (`u_src_tex` at `binding = 0`) with height
    (`u_height_tex` at `binding = 1`), roof-mask (`u_roof_tex` at `binding = 2`),
    `u_roof_mip` (`binding = 3`), and relative luminance edge-stopping.
  - `light_composite` (`quad.vert` + `light_composite.frag`): Pass 4 HDR
    compositing (`albedo * exposure * E_HDR`) with shadow floor lift, optional
    `2..6` stylized irradiance banding, max-channel identity-knee rational
    soft-shoulder tone mapping, and Purkinje cool shadow desaturation
    preserving premultiplied alpha.
  - `light_composite_tiles` (`quad.vert` + `light_composite_tiles.frag`): Pass 4
    single-draw batched composite over `u_albedo` (`binding = 0`), cached static
    lightmap tile array `u_tile_arr` (`GL_TEXTURE_2D_ARRAY`, `binding = 1`), and
    optional dynamic lightmap overlay `u_dyn_light` (`binding = 2`), adding
    `E_static + E_dyn` and applying identical grading math to `light_composite`.
  - `blur` (`light_fs.vert` + `blur.frag`): Two-pass separable Gaussian blur
    over linear premultiplied `u_src` textures (`render_target_blur()`; see
    [`../algos/blur.html`](../algos/blur.html)).
- **Visual guides**: See [`algos/shaders.html`](../algos/shaders.html) for
  packing layouts, analytic SDF formulas, and blend-mode math, and
  [`algos/lighting.html`](../algos/lighting.html) for the 2.5D lighting, shadow,
  AO, and HDR compositing pipeline.
