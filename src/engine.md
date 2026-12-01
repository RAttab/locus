# Module: `engine`

Hardware and OS abstraction layer: encapsulated GLFW windowed DPI shell,
OS clipboard, event-blocking frame loop, OpenGL 4.3 batched layered renderer,
hybrid raster/SDF FreeType font atlas, RLE TGA textures, and one-shot worker
threads.

## Files

| File(s) | Role |
| :--- | :--- |
| [`engine.h`](engine.h), [`engine.c`](engine.c) | Umbrella header and unity TU `#include`-ing `engine/*.c` and `glad/gl.c`. |
| [`engine/glad/gl.h`](engine/glad/gl.h), [`engine/glad/gl.c`](engine/glad/gl.c) | Generated GLAD 2.0.8 loader for OpenGL 4.3 Core profile (refreshed via [`scripts/update-glad.sh`](../scripts/update-glad.sh)). |
| [`engine/types.h`](engine/types.h) | `unit` (`int64_t`), `struct pos`, `struct dim`, `struct rect` geometry helpers. |
| [`engine/engine.h`](engine/engine.h) / [`.c`](engine/engine.c) | Windowed GLFW/GL 4.3 lifecycle, DPI-aware `engine_area()`/`viewport`/`scale`, OS clipboard, cursors, event-blocking `engine_loop()`, `~/.locus` setup, and `engine_test_*` headless hooks. |
| [`engine/events.h`](engine/events.h) / [`.c`](engine/events.c) | Per-frame 64-event consumptive input queue (`ev_key`, `ev_text`, `ev_button`, `ev_scroll`), mouse delta/DPI projection, and `ev_test_*` headless injectors. |
| [`engine/shaders.c`](engine/shaders.c) | Embeds (`#embed`), compiles, and links GLSL 430 vertex/fragment pairs (`prim`, `tex`, `font`) in `shaders_init()`. |
| [`engine/textures.c`](engine/textures.c) | Decodes embedded 32-bit RLE `.tga` images into mipmapped `GL_TEXTURE_2D`s in `textures_init()` (no built-in textures currently registered). |
| [`engine/fonts.h`](engine/fonts.h) / [`.c`](engine/fonts.c) | FreeType face loader, hybrid `GL_R8` raster + `FT_RENDER_MODE_SDF` shelf-packed `2048x2048` atlas, UTF-8 measurement/cursor/hit-test API, and `font_test_*` overrides. |
| [`engine/render.h`](engine/render.h) / [`.c`](engine/render.c) | Z-layer stack, nested `render_clip_push`/`pop` stack, batched primitives and `render_text*`, and `render_test_*` inspection hooks. |
| [`engine/threads.h`](engine/threads.h) / [`.c`](engine/threads.c) | On-demand one-shot `worker` threads (`worker_spawn`/`join`/`free`/`cancel`) with automatic `engine_redraw()` wakeup on completion. |

## Subsystems

### 1. Window, DPI Metrics, Clipboard, & Event-Blocking Loop (`engine.c`)
- Opens a resizable, decorated OpenGL 4.3 Core window (`1280x800` clamped to
  monitor workarea) with `GLFW_SCALE_FRAMEBUFFER`, 4x MSAA, `GL_DEBUG_OUTPUT`
  hooked to `gl_error()`, native cursors (`engine_set_cursor`), and OS
  clipboard (`engine_clipboard_set` / `engine_clipboard_get`).
- Computes `engine_area()` in logical DIPs: uses `win_dim` directly when
  framebuffer differs from window size (Wayland fractional/2x scaling) or
  divides framebuffer by `engine_scale()` when `win_dim == viewport` (X11/1x).
- `engine_loop()` renders an initial frame then blocks in `glfwWaitEvents()`
  (or `glfwWaitEventsTimeout()` until the earliest `engine_wake_at(deadline)`)
  so idle CPU/GPU usage is zero; `engine_redraw()` sets an atomic flag and
  calls `glfwPostEmptyEvent()` for cross-thread wakeups.
- Headless tests initialize state via `engine_test_init()`,
  `engine_test_set_window()`, `engine_test_reset_loop_state()`, and
  `engine_test_close()` without creating a window or GL context (`!engine_has_gl()`).

### 2. Consumptive Input Queue (`events.c`)
- `events_clear()` resets `events.io` before `glfwWaitEvents*()` /
  `glfwPollEvents()`, and callbacks push up to `64` events per frame.
- Iterate events with `for (auto ev = ev_next_key(nullptr); ev; ev = ev_next_key(ev))`
  (same pattern for `ev_next_text`, `ev_next_button`, and `ev_next_scroll`).
- `ev_key` normalizes ASCII uppercase to lowercase in `ev->c`; `ev_text`
  delivers Unicode `uint32_t codepoint` values from GLFW's char callback.
- Calling `ev_consume_*()` clears `it->type = ev_type_nil` so downstream views
  skip consumed input.
- `ev_mouse_convert()` projects GLFW window coordinates into `engine_area()`
  (clamped to `[0, area.w] x [0, area.h]`, returning `pos_nil()` on zero-sized
  windows). `ev_mouse()` returns `nullptr` unless the cursor is inside the
  window with non-zero delta; `ev_mouse_pos()` always returns cursor position.
- Headless tests inject input via `ev_test_reset()`, `ev_test_mouse()`,
  `ev_test_mouse_raw()`, `ev_test_key()`, `ev_test_text()`, `ev_test_button()`,
  and `ev_test_scroll()`.

### 3. Hybrid Raster & SDF Font Atlas (`fonts.h`, `fonts.c`)
- Embeds (`#embed`) IBM Plex Mono Regular, Bold, and Italic `.otf` faces into
  `font_face_{ui,mono}{,_bold,_italic}`.
- Lazily initializes FreeType and shelf-packs glyphs into a single `2048x2048`
  `GL_R8` atlas texture (uploaded when `engine_has_gl()` is true; skipped in
  headless mode while retaining glyph metrics and atlas UVs).
- `font_mode_raster` rasterizes hinted bitmaps scaled by `engine_scale().y`;
  `font_mode_sdf` renders `FT_RENDER_MODE_SDF` at `font_sdf_px` (`48`) and
  scales advances/quads proportionally to `spec.px`.
- Provides `font_metrics()`, `font_measure()`, `font_cursor_x()`, and
  `font_hit_test()` with UTF-8 decoding (invalid sequences yield `U+FFFD`),
  kerning, and `font_test_set_*` / `font_test_clear_overrides()` test hooks.

### 4. Layered Batch Renderer (`render.h`, `render.c`, `shaders.c`, `textures.c`)
- Maintains `render.buffer[32][render_type_len]` (`prim_line`, `prim_tri`,
  `font`).
- **Layer stack**: Every draw call requires a `render_layer` strictly `<
  render.layers.top`. Push `n` layers via `render_layer_push(n)`, draw into
  `base .. base + n - 1`, and restore with `render_layer_pop()`.
  `render_layer_push_max()` advances `top` to `max + 1` and returns `max`.
- **Clip stack**: `render_clip_push(rect)` intersects with the active parent
  clip (clamping negative dimensions to zero) up to `16` levels;
  `render_rect_fill*()` and `render_text*()` clip quads and interpolate UVs
  in software before pushing vertices.
- **Custom projection (`*_a` functions) & text**: `render_<prim>_a(..., struct
  rect area)` projects positions into `[-1, +1]` NDC using `double` math.
  `render_text()`, `render_text_a()`, and `render_text_halo_a()` emit textured
  glyph quads with optional SDF halo distance.
- `render_draw()` logs errors if the layer or clip stack is unbalanced at frame
  end.

### 5. One-Shot Worker Threads (`threads.h`, `threads.c`)
- `worker_cpu_count()` queries `_SC_NPROCESSORS_ONLN` (minimum `1`).
- `worker_spawn(fn, ctx)` starts a single `pthread` running `fn(w, ctx)`, sets
  `worker_done(w)` on return, and calls `engine_redraw()` to wake
  `engine_loop()`.
- Workers poll `worker_cancelled(w)` for cooperative cancellation; `worker_join(w)`
  waits for normal completion and frees `w`, while `worker_free(w)` signals
  `worker_cancel(w)` before joining and freeing (`nullptr`-safe).

## Tests

- [`test/engine_test.c`](../test/engine_test.c) aggregates headless suites in
  [`test/engine/`](../test/engine/) (`types`, `events`, `render`, `fonts`,
  `threads`), executed via `make test-engine`, `make san-engine`, and
  `make valgrind-engine`.
