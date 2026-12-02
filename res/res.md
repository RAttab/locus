# Resources (`res/`)

All runtime assets live under `res/` and are baked into the `locus` binary's
`.rodata` section via C23 `#embed` (see [`docs/build.md`](../docs/build.md) for
the build pipeline).

## Directory Inventory

| Directory | Files | Baked Arrays (`#embed`) | Loader |
| :--- | :--- | :--- | :--- |
| `res/font/` | 3 `IbmPlexSans{Regular,Bold,Italic}.otf` + 16 `IbmPlexMono*.otf` faces, `info.txt`, `license.txt` | `db_font_{ui,mono}_{regular,bold,italic}` | [`src/engine/fonts.c`](../src/engine/fonts.c) |
| `res/shaders/` | `prim.{vert,frag}`, `tex.{vert,frag}`, `font.{vert,frag}` | `db_shader_{prim,tex,font}_{vert,frag}` | [`src/engine/shaders.c`](../src/engine/shaders.c) |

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
- **Target**: GLSL `#version 430 core`, validated at build time with
  `glslang --glsl-version 430` and compiled/linked on startup.
- **Programs**:
  - `prim`: Flat/per-vertex RGBA primitives (`vec4 vs_pos`, `vec4 vs_rgba`).
  - `tex`: RGBA-tinted 2D textured geometry (`vec4 vs_pos`, `vec4 vs_fg`,
    `vec2 vs_tex`, `sampler2D fs_tex`).
  - `font`: Hybrid raster/SDF glyph quads (`vec4 vs_pos`, `vec2 vs_uv`,
    `vec4 vs_fg`, `vec4 vs_halo`, `vec2 vs_sdf`, `sampler2D fs_tex` bound to the
    `2048x2048` `GL_R8` atlas). `vs_sdf.x == 0` samples hinted grayscale coverage;
    `vs_sdf.x == 1` renders `fwidth`-antialiased SDF glyphs with optional outer
    halo (`vs_sdf.y`, `vs_halo`).

### Textures (`src/engine/textures.c`)
- No built-in textures are currently baked; `textures_tga()` remains ready for
  32-bit RLE `.tga` assets:
  - **Image type**: `10` (RLE-compressed true-color TGA; uncompressed type `2`
    is rejected).
  - **Depth**: `32` bits per pixel (BGRA in file, swizzled to RGBA8 in memory).
  - **Origin & color map**: Origin `(0, 0)`, no color map (`map_type == 0`).
