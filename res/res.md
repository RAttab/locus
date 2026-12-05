# Resources (`res/`)

All runtime assets live under `res/` and are baked into the `locus` binary's
`.rodata` section via C23 `#embed` (see [`docs/build.md`](../docs/build.md) for
the build pipeline).

## Directory Inventory

| Directory | Files | Baked Arrays (`#embed`) | Loader |
| :--- | :--- | :--- | :--- |
| `res/font/` | 3 `IbmPlexSans{Regular,Bold,Italic}.otf` + 16 `IbmPlexMono*.otf` faces, `info.txt`, `license.txt` | `db_font_{ui,mono}_{regular,bold,italic}` | [`src/engine/fonts.c`](../src/engine/fonts.c) |
| `res/shaders/` | `quad.vert`, `quad_{prim,tex,font}.frag`, `mesh.{vert,frag}` | `db_shader_{quad_vert,quad_prim_frag,quad_tex_frag,quad_font_frag,mesh_vert,mesh_frag}` | [`src/engine/shaders.c`](../src/engine/shaders.c) |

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

### Shaders (`res/shaders/`)
- **Target**: GLSL `#version 450 core`, validated at build time with
  `glslang --glsl-version 450` and compiled/linked on startup.
- **Programs**:
  - `quad_prim` (`quad.vert` + `quad_prim.frag`): SSBO-backed (`binding = 0`,
    `struct gpu_quad`) analytic SDF primitives (`render_quad_rect` rounded/stroked
    rects, `render_quad_line` round/butt/square gradient lines, `render_quad_circle`
    rings/cones/falloff circles, `render_quad_ellipse` hollow/stroked ellipses via
    Eberly safeguarded `sd_ellipse()`), unpacking sRGB colors to linear
    premultiplied RGBA.
  - `quad_tex` (`quad.vert` + `quad_tex.frag`): SSBO-backed textured quads
    sampling premultiplied `sampler2D u_tex` (`binding = 0`) multiplied by linear
    tint `v_col0`.
  - `quad_font` (`quad.vert` + `quad_font.frag`): SSBO-backed hybrid raster/SDF
    glyph quads sampling the `2048x2048` `GL_R8` atlas (`binding = 0`).
    `v_aux1.z < 0.5` samples hinted grayscale coverage; `v_aux1.z >= 0.5` renders
    `fwidth`-antialiased SDF glyphs with optional outer halo (`v_aux1.w`, `v_col1`).
  - `mesh` (`mesh.vert` + `mesh.frag`): Indexed triangle meshes (`vs_pos`,
    `vs_uv`, `vs_edge`, `vs_rgba` unpacked to linear premultiplied RGBA) with
    optional texture sampling (`u_flags & 1u`) and `fwidth(v_edge)` edge
    anti-aliasing (`u_flags & 2u`).
- **Visual guide**: See [`algos/shaders.html`](../algos/shaders.html) for
  packing layouts, analytic SDF formulas, and blend-mode math.
