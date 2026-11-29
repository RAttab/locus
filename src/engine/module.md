# Module: `engine`

Hardware and OS abstraction layer: GLFW windowing and input, OpenGL 4.3 batched
layered rendering, FreeType glyph atlases, RLE TGA textures, ALSA + Opus audio
mixing, and CPU-pinned thread pools.

## Files

| File | Role |
| :--- | :--- |
| [`../engine.h`](../engine.h), [`../engine.c`](../engine.c) | Umbrella header and unity TU `#include`-ing all `engine/*.c` files and `glad.c`. |
| [`glad/glad.h`](glad/glad.h), [`glad/glad.c`](glad/glad.c) | Generated GLAD 0.1.34 loader for OpenGL 4.3 Core profile. |
| [`types.h`](types.h) | `unit` (`int64_t`), `struct pos`, `struct dim`, `struct rect` geometry helpers. |
| [`engine.h`](engine.h) / [`.c`](engine.c) | GLFW window/context lifecycle, 60 Hz main loop, DPI/cell metrics, `~/.locus` setup. |
| [`events.h`](events.h) / [`.c`](events.c) | Per-frame 64-event consumptive input queue (key, mouse button, scroll) and mouse delta state. |
| [`shaders.c`](shaders.c) | Compiles and links embedded GLSL 430 vertex/fragment pairs (`prim`, `tex`, `font`). |
| [`textures.c`](textures.c) | Decodes embedded 32-bit RLE `.tga` images (`cursor`, `star`) into mipmapped `GL_TEXTURE_2D`s. |
| [`fonts.c`](fonts.c) | Rasterizes embedded `.otf` faces (`base`, `bold`, `italic`) via FreeType into `GL_TEXTURE_2D_ARRAY`s. |
| [`render.h`](render.h) / [`.c`](render.c) | Z-layer stack and dynamic CPU-batched VAO/VBO/EBO renderer for lines, tris, circles, textures, and text. |
| [`sound.h`](sound.h) / [`.c`](sound.c) | Dedicated 200 Hz audio thread: Ogg Opus parser, `libopus` float decoder, 1 BGM + 4 SFX mixer, ALSA PCM output. |
| [`threads.h`](threads.h) / [`.c`](threads.c) | `pthread` pool allocator with `sched_setaffinity` per-core pinning and atomic join flags. |

## Subsystems

### 1. Window, Grid Metrics, & Loop (`engine.c`)
- Opens a fullscreen OpenGL 4.3 Core window with 4x MSAA, `GL_DEBUG_OUTPUT`
  hooked to `gl_error()`, hidden system cursor, and raw mouse motion.
- Sizes the base font so `engine_cols_len` (`240`) columns match `viewport.w`,
  setting `engine_area()` to `{ 0, 0, glyph.w * 240, (w * viewport.h) / viewport.w }`.
- `engine_loop()` paces `engine_step()` (`events_poll` -> `ux_event` ->
  `render_clear` -> `ux_render` -> `render_cursor` -> `render_draw`) at `60` Hz.

### 2. Consumptive Input Queue (`events.c`)
- `events_poll()` zeroes `events.io` and runs `glfwPollEvents()`.
- Iterate events with `for (auto ev = ev_next_key(nullptr); ev; ev = ev_next_key(ev))`
  (same pattern for `ev_next_button` and `ev_next_scroll`).
- ASCII uppercase keys are normalized to lowercase in `ev->c`; check `ev->mods`
  (`ev_mods_shift`, `ev_mods_ctrl`, `ev_mods_alt`, `ev_mods_caps_lock`) and
  `ev_mods_allows(mods, mask)`.
- Calling `ev_consume_*()` clears `it->type = ev_type_nil` so downstream views
  skip consumed input.
- `ev_mouse()` returns `nullptr` unless the cursor is inside the window and
  moved since the previous frame; `ev_mouse_pos()` always returns current cursor
  position.

### 3. Layered Batch Renderer (`render.c`, `shaders.c`, `textures.c`, `fonts.c`)
- Maintains `render.buffer[32][render_type_len]` (`prim_line`, `prim_tri`,
  `tex_star`, `font_base`, `font_bold`) plus an always-on-top `render.cursor`
  buffer.
- **Layer stack**: Every draw call requires a `render_layer` strictly `<
  render.layers.top`. Push `n` layers via `render_layer base = render_layer_push(n)`,
  draw into `base .. base + n - 1`, and restore with `render_layer_pop()`.
  `render_layer_push_max()` advances `top` to `max + 1` and returns `max` (safe
  even when `max == 0` or `top > 0`), isolating overlay passes above prior draws.
  `render_draw()` logs an error if the stack is unbalanced at frame end.
- **Custom projection (`*_a` functions)**: Every `render_<prim>()` function has
  a `render_<prim>_a(..., struct rect area)` counterpart that projects positions
  relative to an arbitrary `area` rectangle into `[-1, +1]` NDC using `double`
  math—used to render world-space views without changing shaders or matrices.

### 4. Background Sound Engine (`sound.c`)
- Runs on its own thread (`threads_pool_sound`, CPU `1`), waking every `5` ms
  (`48,000 Hz`, `100` periods/sec, `480` frames/period, non-blocking
  `SND_PCM_FORMAT_FLOAT_LE`).
- Parses in-memory Ogg pages (`OggS` -> `OpusHead` -> `OpusTags` -> packets) and
  decodes Opus segments on the fly via `opus_decode_float()`.
- Main thread enqueues sound effects lock-free with `sound_sfx_play(sfx_button)`
  (4-slot CAS queue) and adjusts `master`/`sfx`/`bgm` volume via `atomic_float`.

### 5. CPU-Pinned Threads (`threads.c`)
- `threads_init(profile)` requires `get_nprocs() >= 4` and caps at `64` CPUs.
- Under `threads_profile_local`: CPU `0` = main/engine, CPU `1` = sound,
  CPU `2` = `sim`, CPUs `3..N-1` = `shards`.
- Worker loops poll `threads_done(pool, thread_id())` (`atomic_bool`) for
  cooperative shutdown triggered by `threads_join()` / `threads_free()`.
