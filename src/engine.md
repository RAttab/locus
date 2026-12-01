# Module: `engine`

Hardware and OS abstraction layer: GLFW windowing and input, OpenGL 4.3 batched
layered rendering, FreeType glyph atlases, RLE TGA textures, and CPU-pinned
thread pools.

## Files

| File | Role |
| :--- | :--- |
| [`engine.h`](engine.h), [`engine.c`](engine.c) | Umbrella header and unity TU `#include`-ing all `engine/*.c` files and `glad/gl.c`. |
| [`engine/glad/gl.h`](engine/glad/gl.h), [`engine/glad/gl.c`](engine/glad/gl.c) | Generated GLAD 2.0.8 loader for OpenGL 4.3 Core profile (refreshed via [`scripts/update-glad.sh`](../scripts/update-glad.sh)). |
| [`engine/types.h`](engine/types.h) | `unit` (`int64_t`), `struct pos` (`make_pos`, `pos_nil`, `pos_is_nil`), `struct dim`, `struct rect` geometry helpers. |
| [`engine/engine.h`](engine/engine.h) / [`.c`](engine/engine.c) | GLFW window/context lifecycle (`engine_init` / `engine_close`), headless `engine_test_init` / `engine_test_close`, 60 Hz main loop, DPI/cell metrics, `~/.locus` setup. |
| [`engine/events.h`](engine/events.h) / [`.c`](engine/events.c) | Per-frame 64-event consumptive input queue (key, mouse button, scroll), mouse delta state, and `ev_test_*` headless injectors. |
| [`engine/shaders.c`](engine/shaders.c) | Embeds (`#embed`), compiles, and links GLSL 430 vertex/fragment pairs (`prim`, `tex`, `font`) in `shaders_init()`. |
| [`engine/textures.c`](engine/textures.c) | Decodes embedded 32-bit RLE `.tga` images into mipmapped `GL_TEXTURE_2D`s in `textures_init()` (no built-in textures currently registered). |
| [`engine/fonts.c`](engine/fonts.c) | Embeds (`#embed`) and rasterizes `.otf` faces (`base`, `bold`, `italic`) via FreeType into `GL_TEXTURE_2D_ARRAY`s in `fonts_init()`. |
| [`engine/render.h`](engine/render.h) / [`.c`](engine/render.c) | Z-layer stack and dynamic CPU-batched VAO/VBO/EBO renderer for lines, tris, circles, textures, and text. |
| [`engine/threads.h`](engine/threads.h) / [`.c`](engine/threads.c) | `pthread` pool allocator (`threads_init`/`close`, `threads_alloc`/`free`) with `sched_setaffinity` per-core pinning and atomic join flags. |

## Subsystems

### 1. Window, Grid Metrics, & Loop (`engine.c`)
- Opens a fullscreen OpenGL 4.3 Core window with 4x MSAA, `GL_DEBUG_OUTPUT`
  hooked to `gl_error()`, native OS cursor, and raw mouse motion.
- Sizes the base font so `engine_cols_len` (`240`) columns match `viewport.w`,
  setting `engine_area()` to `{ 0, 0, glyph.w * 240, (w * viewport.h) / viewport.w }`.
- `engine_loop()` paces `engine_step()` (`events_poll` -> `ux_event` ->
  `render_clear` -> `ux_render` -> `render_draw`) at `60` Hz.

### 2. Consumptive Input Queue (`events.c`)
- `events_poll()` zeroes `events.io` and runs `glfwPollEvents()`.
- Iterate events with `for (auto ev = ev_next_key(nullptr); ev; ev = ev_next_key(ev))`
  (same pattern for `ev_next_button` and `ev_next_scroll`).
- ASCII uppercase keys are normalized to lowercase in `ev->c`; check `ev->mods`
  (`ev_mods_shift`, `ev_mods_ctrl`, `ev_mods_alt`, `ev_mods_caps_lock`),
  `ev_mods_allows(mods, mask)`, and `ev_mods_has(mods, mask)`.
- Calling `ev_consume_*()` clears `it->type = ev_type_nil` so downstream views
  skip consumed input.
- `ev_mouse()` returns `nullptr` unless the cursor is inside the window and
  moved since the previous frame; `ev_mouse_pos()` always returns current cursor
  position.
- Headless tests initialize grid metrics with `engine_test_init()` /
  `engine_test_close()` and inject events via `ev_test_reset()`,
  `ev_test_mouse()`, `ev_test_key()`, `ev_test_button()`, and
  `ev_test_scroll()`.

### 3. Layered Batch Renderer (`render.c`, `shaders.c`, `textures.c`, `fonts.c`)
- Maintains `render.buffer[32][render_type_len]` (`prim_line`, `prim_tri`,
  `font_base`, `font_bold`, `font_italic`).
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

### 4. CPU-Pinned Threads (`threads.c`)
- `threads_init(profile)` requires `get_nprocs() >= 4` and caps at `64` CPUs.
- Under `threads_profile_local`: CPU `0` = main/engine, CPU `2` = `sim`,
  CPUs `3..N-1` = `shards`.
- Worker loops poll `threads_done(pool, thread_id())` (`atomic_bool`) for
  cooperative shutdown triggered by `threads_join()` / `threads_free()`.
