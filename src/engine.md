# Module: `engine`

Hardware and OS abstraction layer: encapsulated GLFW windowed DPI shell,
OS clipboard, event-blocking frame loop, OpenGL 4.5 batched layered renderer,
hybrid raster/SDF FreeType font atlas, runtime 2D textures, and one-shot worker
threads.

## Files

| File(s) | Role |
| :--- | :--- |
| [`engine.h`](engine.h), [`engine.c`](engine.c) | Umbrella header and unity TU `#include`-ing `engine/*.c` and `glad/gl.c`. |
| [`engine/glad/gl.h`](engine/glad/gl.h), [`engine/glad/gl.c`](engine/glad/gl.c) | Generated GLAD 2.0.8 loader for OpenGL 4.5 Core profile (refreshed via [`scripts/update-glad.sh`](../scripts/update-glad.sh)). |
| [`engine/types.h`](engine/types.h) | `unit` (`int64_t`), `struct pos`, `struct dim`, `struct rect`, `struct uv`, and `struct render_proj` geometry helpers. |
| [`engine/engine.h`](engine/engine.h) / [`.c`](engine/engine.c) | Shared `engine` singleton state, `gl_error()` debug hook, DPI-aware `engine_area()`/`viewport`/`scale`, shared subsystem init/close, `engine_step()`, `~/.locus` setup, and `engine_test_*` mock hooks. |
| [`engine/window.c`](engine/window.c) | Windowed GLFW OpenGL 4.5 initialization/teardown, resize/DPI/focus callbacks, native cursors, OS clipboard, and event-blocking `engine_loop()` / wake / quit. |
| [`engine/headless.c`](engine/headless.c) | Headless EGL OpenGL 4.5 initialization/teardown (`EGL_PLATFORM_SURFACELESS_MESA` -> `EGL_PLATFORM_DEVICE_EXT`), `engine_init_headless()`, `engine_is_headless()`, and `engine_capture()`. |
| [`engine/events.h`](engine/events.h) / [`.c`](engine/events.c) | Per-frame 256-event consumptive input queue (`ev_key`, `ev_text`, `ev_button`, fractional `ev_scroll`), mouse delta/DPI projection, and `ev_inject_*` synthetic event API. |
| [`engine/shaders.c`](engine/shaders.c) | Embeds (`#embed`), compiles, and links GLSL 430 vertex/fragment pairs (`prim`, `tex`, `font`) in `shaders_init()`. |
| [`engine/textures.c`](engine/textures.c) | Allocates premultiplied mipmapped `GL_TEXTURE_2D`s (`GL_SRGB8_ALPHA8` or `GL_RGBA8`) from `struct image` via OpenGL 4.5 DSA in `render_tex_alloc()` / `render_tex_free()`. |
| [`engine/fonts.h`](engine/fonts.h) / [`.c`](engine/fonts.c) | FreeType face loader (`#embed` + `font_load_mem()`/`font_load_file()`), hybrid `GL_R8` raster + `FT_RENDER_MODE_SDF` shelf-packed `2048x2048` atlas, and UTF-8 measurement/cursor/hit-test API. |
| [`engine/render.h`](engine/render.h) / [`.c`](engine/render.c) | Z-layer stack, nested `render_clip_push`/`pop` stack, batched primitives, `render_tex*` textured quads, `render_text*`, and `render_target` offscreen MSAA/resolve FBOs. |
| [`engine/threads.h`](engine/threads.h) / [`.c`](engine/threads.c) | On-demand one-shot `worker` threads (`worker_spawn`/`join`/`free`/`cancel`) with automatic `engine_redraw()` wakeup on completion. |

## Subsystems

### 1. Lifecycle, Window (GLFW), & Headless (EGL) (`engine.c`, `window.c`, `headless.c`)
- Opens a resizable, decorated OpenGL 4.5 Core window (`1280x800` clamped to
  monitor workarea) with `GLFW_SCALE_FRAMEBUFFER`, `GLFW_SRGB_CAPABLE`, 8-bit
  stencil, 4x MSAA, `GL_DEBUG_OUTPUT` hooked to `gl_error()`, native cursors
  (`engine_set_cursor`), and OS clipboard (`engine_clipboard_set` /
  `engine_clipboard_get`).
- Computes `engine_area()` in logical DIPs: uses `win_dim` directly when
  framebuffer differs from window size (Wayland fractional/2x scaling) or
  divides framebuffer by `engine_scale()` when `win_dim == viewport` (X11/1x).
- `engine_loop()` renders an initial frame then blocks in `glfwWaitEvents()`
  (or `glfwWaitEventsTimeout()` until the earliest `engine_wake_at(deadline)`)
  so idle CPU/GPU usage is zero; `engine_redraw()` sets an atomic flag and
  calls `glfwPostEmptyEvent()` for cross-thread wakeups.
- **Headless EGL context (`engine_init_headless`)**: Initializes an OpenGL 4.5
  Core context without a window via `EGL_PLATFORM_SURFACELESS_MESA` (falling
  back to `EGL_PLATFORM_DEVICE_EXT` via `eglQueryDevicesEXT`), using
  `EGL_NO_SURFACE` when `EGL_KHR_surfaceless_context` is advertised or a 1x1
  pbuffer otherwise. Decouples `engine_has_gl()` from `engine.window` and adds
  `engine_is_headless()`, `engine_should_quit()`, `engine_step()` (drives
  `ux_event()` -> offscreen `render_target` `ux_render()` -> `events_clear()`),
  and `engine_capture()` (reads back the headless root target as a top-down
  `struct image`).
- Mock unit tests initialize state via `engine_test_init()` and
  `engine_test_close()` without creating a window or GL context
  (`!engine_has_gl()`), and consume scheduled deadlines via
  `engine_test_take_wake()`.

### 2. Consumptive Input Queue (`events.c`)
- `events_clear()` resets `events.io` before `glfwWaitEvents*()` /
  `glfwPollEvents()`, and callbacks push up to `256` events per frame.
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
- Synthetic input can be injected via `ev_inject_reset()`, `ev_inject_mouse()`,
  `ev_inject_key()`, `ev_inject_text()`, `ev_inject_button()`, and
  `ev_inject_scroll()`.

### 3. Hybrid Raster & SDF Font Atlas (`fonts.h`, `fonts.c`)
- Embeds (`#embed`) IBM Plex Sans Regular, Bold, and Italic `.otf` faces into
  `font_face_ui{,_bold,_italic}` and IBM Plex Mono Regular, Bold, and Italic
  `.otf` faces into `font_face_mono{,_bold,_italic}`.
- Supports runtime loading of up to `font_face_cap` (`16`) total scalable
  faces via `font_load_mem()` (copies caller buffer) and `font_load_file()`,
  returning `font_face_nil` and logging via `errf` on invalid/non-scalable input
  or capacity exhaustion.
- Lazily initializes FreeType and shelf-packs glyphs into a single `2048x2048`
  `GL_R8` atlas texture (uploaded when `engine_has_gl()` is true; skipped in
  non-GL mock tests (`!engine_has_gl()`, e.g. `engine_test_init()`) while
  retaining glyph metrics and atlas UVs).
- `font_mode_raster` rasterizes hinted bitmaps scaled by `engine_scale()`;
  `font_mode_sdf` renders `FT_RENDER_MODE_SDF` at `font_sdf_px` (`48`) and
  scales advances/quads proportionally to `spec.px`.
- Provides `font_metrics()`, `font_measure()`, `font_cursor()`, and
  `font_hit_test()` with multi-line support, UTF-8 decoding (invalid sequences
  yield `U+FFFD`), and kerning against real FreeType faces in windowed,
  headless EGL, and non-GL mock test runs.

### 4. Layered Batch Renderer & Offscreen Targets (`render.h`, `render.c`, `shaders.c`, `textures.c`)
- Maintains `render.buffer[32][render_type_len]` (`render_type_prim_line`,
  `render_type_prim_tri`, `render_type_tex`, `render_type_font`) and enables `glBlendFuncSeparate(GL_SRC_ALPHA,
  GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_ALPHA)` so transparent FBOs
  preserve destination alpha.
- **Layer stack**: Every draw call requires a `render_layer` strictly `<
  render.layers.top`. Push `n` layers via `render_layer_push(n)`, draw into
  `base .. base + n - 1`, and restore with `render_layer_pop()`.
  `render_layer_push_max()` advances `top` to `max + 1` and returns `max`.
- **Clip stack**: `render_clip_push(rect)` intersects with the active parent
  clip (clamping negative dimensions to zero) up to `16` levels. Each layer
  buffer records coalesced scissor/texture draw ranges (`cmds`) so
  `render_draw()` applies hardware `glScissor` and texture bindings across
  every primitive type (lines, rects, triangles, circles, textured quads, text)
  and projects top-down DIP clips into bottom-up physical framebuffer pixels.
- **Textured quads (`render_tex*`)**: `render_tex_alloc()` / `render_tex_free()`
  upload `struct image` pixels into premultiplied `GL_TEXTURE_2D`s (`GL_SRGB8_ALPHA8`
  by default or `GL_RGBA8` with `.linear_color`) with configurable wrap, filter,
  and mipmap generation via OpenGL 4.5 DSA. `render_tex()` / `render_tex_a()`
  batch textured quads into `render_type_tex` (coalescing consecutive commands
  with matching texture ID and clip), with `uv_top_down()` for CPU-uploaded
  textures and `uv_fbo()` for bottom-up FBO textures (`struct uv` in
  `engine/types.h`).
- **Offscreen render targets (`render_target`)**: `render_target_alloc()` /
  `render_target_resize()` / `render_target_free()` manage an optional
  multisampled `msaa.fbo` (`GL_RGBA8` + `GL_DEPTH_COMPONENT24` RBOs, clamped to
  `GL_MAX_SAMPLES`) plus a single-sample `resolve.fbo` (`GL_TEXTURE_2D` color
  attachment). `render_target_begin()` / `render_target_end()` isolate a
  non-nested pass (pushing/popping `struct engine_view` and saving/restoring the
  outer FBO and scissor state, resolving MSAA on end without swapping or
  clearing the outer FBO). `render_target_draw()` composites a resolved target
  upright via `uv_fbo()`, and `render_target_read()` reads back top-down pixels via
  `glReadPixels` + `image_flip_y()`.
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

- [`test/engine_test.c`](../test/engine_test.c) includes `src/engine.c` directly
  for white-box testing of static renderer/event/loop state across
  [`test/engine/`](../test/engine/) (`types`, `events`, `headless`, `render`,
  `textures`, `fonts`, `threads`), executed via `make test-engine`,
  `make san-engine`, and `make valgrind-engine`.
