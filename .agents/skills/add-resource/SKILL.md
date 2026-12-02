---
name: add-resource
description: Embeds new fonts, GLSL 430 shaders, or 32-bit RLE TGA textures into Locus via C23 #embed and updates loader tables and res/res.md. Use when adding or modifying files under res/ or registering embedded or runtime font faces.
---

# Add Resource

Bake runtime assets under `res/` into `.rodata` via C23 `#embed` (`--embed-dir=.` in `BASE_CFLAGS`). GCC's `-MMD -MP` writes `#embed` dependencies into `build/obj/engine.d` so modifying any asset triggers an incremental rebuild of `engine.o`.

## Asset Types & Loaders

| Asset | Directory | Loader | Embed / Constraints |
| :--- | :--- | :--- | :--- |
| Shaders | `res/shaders/` | `src/engine/shaders.c` | GLSL `#version 430 core`, validated by `glslang --quiet --glsl-version 430 -l`. |
| Fonts | `res/font/` | `src/engine/fonts.{h,c}` | Scalable OpenType/TrueType; max `font_face_cap` (`16`) faces total (built-in + runtime). |
| Textures | *(none baked yet)* | `src/engine/textures.c` | 32-bit RLE true-color `.tga` (`img_type == 10`, `bits == 32`, `map_type == 0`, origin `(0, 0)`). |

## Step-by-Step

### Option A: Add or Edit a Shader (`res/shaders/`)

1. Add `<name>.vert` and `<name>.frag` under `res/shaders/` targeting `#version 430 core`.
2. Add `shader_<name>` before `shader_len` in `enum render_shader` in `src/engine/shaders.c`.
3. Embed both sources and wire `shaders_db()` in `src/engine/shaders.c`:
   ```c
   static constexpr uint8_t db_shader_<name>_vert[] = {
   #embed "res/shaders/<name>.vert"
   };

   static constexpr uint8_t db_shader_<name>_frag[] = {
   #embed "res/shaders/<name>.frag"
   };
   ```
   Add `case shader_<name>:` to `shaders_db()` populating `vert` and `frag` (`name`, `type`, `len = sizeof(...)`, `src = (const GLchar *) ...`).
4. Note: `Makefile` expands `$(wildcard res/shaders/*)` into `$(SHADERS)` and validates every file in `res/shaders/` before `engine.o` compiles.

### Option B: Add an Embedded or Dynamic Font (`res/font/`, `src/engine/fonts.{h,c}`)

- **Embedded face**:
  1. Place the `.otf` (or scalable `.ttf`) file and license check in `res/font/`.
  2. Add `font_face_<name>` before `font_face_len` in `enum font_face` (`src/engine/fonts.h`); keep `font_face_len <= font_face_cap` (`16`).
  3. Embed and register in `src/engine/fonts.c`:
     ```c
     static constexpr uint8_t db_font_<name>[] = {
     #embed "res/font/<File>.otf"
     };
     ```
     Add `[font_face_<name>] = { db_font_<name>, sizeof(db_font_<name>) },` to `fonts_assets[font_face_len]`.

- **Runtime face**:
  - Load from an in-memory buffer via `font_load_mem(const uint8_t *data, size_t len)` (copies caller bytes internally) or from disk via `font_load_file(const char *path)`. Both return `font_face_nil` and log via `errf()` on invalid data, non-scalable faces, or when `fonts.ft.len >= font_face_cap`.

- **Hybrid raster / SDF rendering**:
  - `make_font(face, px)` uses `font_mode_raster` (hinted bitmaps rasterized at `spec.px * engine_scale()`).
  - `make_font_sdf(face, px)` uses `font_mode_sdf` (`FT_RENDER_MODE_SDF` cached once at `font_sdf_px = 48` with `font_sdf_spread = 8.0f`, scaled to `spec.px` for `render_text_a` / `render_text_halo_a`).
  - Both modes shelf-pack into the shared `2048x2048` `GL_R8` atlas (`font_atlas_pad = 1`).

### Option C: Add an Embedded Texture (`src/engine/textures.c`)

1. Export the texture as 32-bit RLE `.tga` (BGRA, `img_type == 10`, `map_type == 0`, origin `(0, 0)`).
2. Add `texture_<name>` before `texture_len` in `enum render_texture` in `src/engine/textures.c`.
3. Add `static constexpr uint8_t db_tex_<name>[] = { #embed "res/..." };` and a `case texture_<name>:` arm in `textures_db()`.

### Update `res/res.md`

- Update the **Directory Inventory** table (`Files`, `Baked Arrays (#embed)`, `Loader`) and **Formats & Constraints** (including uniform/attribute contracts for shaders or license info for fonts/textures) in `res/res.md`.

## Verification

1. Validate shaders:
   ```sh
   make shaders
   ```
2. Build binary and run engine tests (including `fonts` suite):
   ```sh
   make locus
   make test-engine
   make san-engine
   make valgrind-engine
   ```
3. Run the full gate before review:
   ```sh
   make check
   ```
