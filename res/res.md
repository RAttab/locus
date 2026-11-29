# Resources (`res/`)

All runtime assets live under `res/` and are baked into the `locus` binary's
`.rodata` section via [`src/res.S`](../src/res.S) (see
[`docs/build.md`](../docs/build.md) for the build pipeline).

## Directory Inventory

| Directory | Files | Baked Symbols (`src/res.S`) | Loader |
| :--- | :--- | :--- | :--- |
| `res/font/` | 16 `IbmPlexMono*.otf` faces, `info.txt`, `license.txt` | `db_font_{regular,italic,bold}_{data,len}` | [`src/engine/fonts.c`](../src/engine/fonts.c) |
| `res/shaders/` | `prim.{vert,frag}`, `tex.{vert,frag}`, `font.{vert,frag}` | `db_shader_{prim,tex,font}_{vert,frag}_{data,len}` | [`src/engine/shaders.c`](../src/engine/shaders.c) |
| `res/textures/` | `cursor.{xcf,tga}`, `star.{xcf,tga}` | `db_texture_{cursor,star}_{data,len}` | [`src/engine/textures.c`](../src/engine/textures.c) |
| `res/sounds/` | `sfx-button.opus` | `db_sound_sfx_button_{data,len}` *(via `build/sounds/`)* | [`src/engine/sound.c`](../src/engine/sound.c) |

## Formats & Constraints

### Fonts (`res/font/`)
- **Typeface**: IBM Plex Mono (OpenType `.otf`), licensed under the SIL Open
  Font License 1.1 (`res/font/license.txt`).
- **Active weights**: Only `Regular`, `Italic`, and `Bold` are currently
  embedded; the remaining 13 weights (`Thin`, `Extralight`, `Light`, `Medium`,
  `Semibold`, `Text`, and their italics) are available in `res/font/` if needed.
- **Rasterization**: `engine/fonts.c` opens faces from memory via FreeType,
  selects a point size so `240` columns of `'%'` match the viewport width, and
  rasterizes ASCII `33..127` (plus slot `0` blank fallback) into a
  `GL_TEXTURE_2D_ARRAY` per font style.

### Shaders (`res/shaders/`)
- **Target**: GLSL `#version 430 core`, validated at build time with
  `glslang --glsl-version 430` and compiled/linked on startup.
- **Programs**:
  - `prim`: Flat/per-vertex RGBA primitives (`vec4 vs_pos`, `vec4 vs_rgba`).
  - `tex`: RGBA-tinted 2D textured geometry (`vec4 vs_pos`, `vec4 vs_fg`,
    `vec2 vs_tex`, `sampler2D fs_tex`).
  - `font`: Glyph array quads (`vec4 vs_pos`, `vec4 vs_fg`, `vec3 vs_tex` where
    `.z` indexes the glyph layer, `vec4 vs_bg`, `sampler2DArray fs_tex`).

### Textures (`res/textures/`)
- **Authoring vs. runtime**: `.xcf` files are GIMP source projects; `.tga` files
  are the exported assets embedded into the binary.
- **Strict decoder requirements** (`textures_tga()` in `src/engine/textures.c`):
  - **Image type**: `10` (RLE-compressed true-color TGA; uncompressed type `2`
    is rejected).
  - **Depth**: `32` bits per pixel (BGRA in file, swizzled to RGBA8 in memory).
  - **Origin & color map**: Origin `(0, 0)`, no color map (`map_type == 0`).

### Sounds (`res/sounds/`)
- **Pipeline**: Source `.wav` or `.opus` files in `res/sounds/` are transcoded
  by `ffmpeg` into `build/sounds/<name>.opus` (`-acodec opus -ac 2 -ar 48000`)
  before assembly.
- **Strict container requirements** (`sound_open_file()` in
  `src/engine/sound.c`): Ogg container (`OggS` v0) wrapping `OpusHead` v1 with
  **2 channels**, **48,000 Hz** sample rate, `gain == 0`, channel mapping
  `family == 0`, followed by `OpusTags`.
