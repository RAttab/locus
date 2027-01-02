# Module: `engine`

Hardware and OS abstraction layer: encapsulated GLFW windowed DPI shell,
OS clipboard, event-blocking frame loop, OpenGL 4.5 batched layered renderer,
hybrid raster/SDF FreeType font atlas, embedded HiDPI UI icon atlas, runtime 2D
textures, and worker threads & priority pools.

## Files

| File(s) | Role |
| :--- | :--- |
| [`engine.h`](engine.h), [`engine.c`](engine.c) | Umbrella header and unity TU `#include`-ing `engine/*.c` and `glad/gl.c`. |
| [`engine/glad/gl.h`](engine/glad/gl.h), [`engine/glad/gl.c`](engine/glad/gl.c) | Generated GLAD 2.0.8 loader for OpenGL 4.5 Core profile (refreshed via [`scripts/update-glad.sh`](../scripts/update-glad.sh)). |
| [`engine/types.h`](engine/types.h) | `unit` (`int64_t`), `struct pos`, `struct dim`, `struct rect`, `struct uv`, and `struct render_proj` geometry helpers. |
| [`engine/engine.h`](engine/engine.h) / [`.c`](engine/engine.c) | Shared `engine` singleton state, `struct engine_host` (including optional `close_req` window-close interception) / `engine_set_host()` host callback bridge, `gl_error()` debug hook, DPI-aware `engine_area()`/`viewport`/`scale`, shared subsystem init/close, `engine_step()`, `engine_wake_pending()`, `~/.locus` setup, and `engine_test_*` mock hooks. |
| [`engine/window_cfg.c`](engine/window_cfg.c) | Window geometry & monitor state persistence (`engine_config_path()`, `engine_window_cfg_*`, `engine_window_resolve_placement()`, `engine_window_capture_cfg()`) storing `(window ...)` in `~/.locus/locus.cfg` via `config_splice_form()`. |
| [`engine/window.c`](engine/window.c) | Windowed GLFW OpenGL 4.5 initialization/teardown, `~/.locus/locus.cfg` window geometry restore/save, resize/pos/maximize/DPI/focus callbacks, native cursors, OS clipboard, and event-blocking `engine_loop()` / wake / quit. |
| [`engine/headless.c`](engine/headless.c) | Headless EGL OpenGL 4.5 initialization/teardown (`eglQueryDevicesEXT` + `EGL_EXT_device_type` multi-GPU selection -> `EGL_PLATFORM_SURFACELESS_MESA` fallback, honoring `LIBGL_ALWAYS_SOFTWARE`), `engine_init_headless()`, `engine_is_headless()`, and `engine_capture()`. |
| [`engine/perf.h`](engine/perf.h), [`perf.c`](engine/perf.c), [`perf_hw.c`](engine/perf_hw.c), [`perf_rec.c`](engine/perf_rec.c) | Two-tier CPU/GPU telemetry (always-on Tier-1 frame work/swap/async `GL_TIMESTAMP` ring + 120-frame history; source-masked Tier-2 10-stage active stack with telescoping `GL_TIMESTAMP` boundaries + draw/light/cache/quality counters + `engine_perf_cur_seq()`), conservative Linux DRM/sysfs/GL GPU hardware classifier (`engine_gpu_profile()`, `engine_gpu_tier_str()`, `high`/`medium`/`low` tiers, integrated vs. discrete detection, 64-MiB aligned `auto_cache_mb`, and concise `short_name`), exact 7-category VRAM accounting (`htable`-tracked textures, targets, lighting RTs, atlases, fonts/icons, streaming buffers) + extension-guarded `NVX_gpu_memory_info` / `ATI_meminfo` driver queries, `engine_gl_info()`, Linux `perf` FIFO control (`engine_perf_ctl_*`), and live frame/GPU telemetry recording & JSON export (`engine_perf_rec_*`). |
| [`engine/events.h`](engine/events.h) / [`.c`](engine/events.c) | Per-frame 256-event consumptive input queue (`ev_key`, `ev_text`, `ev_button`, fractional `ev_scroll` with `mods`), live `ev_mods()`, pre-consumption activity latch (`ev_had_activity()`), mouse delta/DPI projection, and `ev_inject_*` synthetic event API (`ev_inject_clear()`, `ev_inject_reset()`, `ev_inject_mods()`). |
| [`engine/shaders.c`](engine/shaders.c) | Embeds (`#embed`), compiles, and links GLSL 450 shader programs (`quad_prim`, `quad_tex`, `quad_font`, `mesh`, `brush_mask`, `light_height`, `light_mip`, `light_roof_mip`, `light_ao`, `light_accum`, `light_denoise`, `light_composite`, `blur`) in `shaders_init()`. |
| [`engine/textures.c`](engine/textures.c) | Allocates premultiplied mipmapped `GL_TEXTURE_2D`s (`GL_SRGB8_ALPHA8` or `GL_RGBA8`) from `struct image` via OpenGL 4.5 DSA in `render_tex_alloc()` / `render_tex_free()`, plus single-channel `GL_R8` masks via `render_tex_r8_alloc()` / `render_tex_r8_update()`. |
| [`engine/atlas.h`](engine/atlas.h) / [`.c`](engine/atlas.c) | Generic paged GPU tile-atlas allocator (`render_atlas_alloc`/`free`, `render_atlas_slot_{alloc,free,upload,view}`, `render_atlas_{page_count,slot_count,vram_bytes}`) with per-page `struct bits` free tracking, automatic empty-page reclamation (keeping 1 warm page), and inset content-rect lookup. |
| [`engine/fonts.h`](engine/fonts.h) / [`.c`](engine/fonts.c) | FreeType face loader (`#embed` + dynamic `arr(struct font_face_slot)` via `font_load_mem()`/`font_load_file()`), hybrid `GL_R8` raster + `FT_RENDER_MODE_SDF` shelf-packed `2048x2048` atlas with 64-bit wyhash glyph keys, and alignment-aware UTF-8 measurement/cursor/hit-test API (`font_align`, `font_cursor_aligned()`, `font_hit_test_aligned()`). |
| [`engine/fonts_sys.c`](engine/fonts_sys.c) | Lazy system font discovery (`dir_walk()` over `~/.local/share/fonts`, `~/.fonts`, `/usr/local/share/fonts`, `/usr/share/fonts`, or `font_sys_set_dirs()`), zero-FD FreeType metadata probing, deduplication/sorting (embedded IBM Plex pinned first), and on-demand `font_sys_resolve()` face loading. |
| [`engine/icons_db.h`](engine/icons_db.h) / [`.c`](engine/icons_db.c) | Generated (`make icons`) `enum icon_id`, `enum icon_style` (`outline`/`filled`), physical bucket table (`{16, 24, 32, 48, 64}` px), tile coordinates, and `#embed "res/icons/atlas.webp"`. |
| [`engine/icons.h`](engine/icons.h) / [`.c`](engine/icons.c) | Embedded UI icon atlas lifecycle (`icons_init()`/`icons_close()`), HiDPI bucket selection (`icon_bucket_for()`), sprite/style lookup (`icon_lookup()`, `icon_has_style()`, `icon_is_color()`), and name lookup (`icon_name()`, `icon_find()`). |
| [`engine/render.h`](engine/render.h), [`render.c`](engine/render.c), [`render_flush.c`](engine/render_flush.c) | Pass/layer/clip/projection stacks (`render_pass_cap = 4`), blend modes (`render_blend`), and ring-appended `render_stream_buf` SSBO quad + VBO/EBO mesh upload/flush. |
| [`engine/render_prim.c`](engine/render_prim.c) | Analytic SDF quad primitives (`render_rect`, `render_line`, `render_circle`, `render_ellipse`), textured quads (`render_tex` with optional `render_tex_recolor`), and DPI-scaled UI icons (`render_icon`). |
| [`engine/render_mesh.c`](engine/render_mesh.c) | Unified [`geom`](geom.md) triangle mesh staging (`render_mesh`) and immediate `render_poly` / `render_path` helpers. |
| [`engine/render_text.c`](engine/render_text.c) | Raster pixel-snapped and rotated/haloed SDF text quad emission (`render_text` with `align` & `centered` box layout). |
| [`engine/render_target.c`](engine/render_target.c) | Nested offscreen MSAA/resolve FBOs (`render_target_fmt` + optional stencil), linear/sRGB readback (`render_target_read`), compositing (`render_target_draw`), and separable Gaussian blur (`render_target_blur`; see [`../algos/blur.html`](../algos/blur.html)). |
| [`engine/light.h`](engine/light.h), [`light.c`](engine/light.c), [`light_gl.c`](engine/light_gl.c), [`light_gl_passes.c`](engine/light_gl_passes.c), [`light_submit.c`](engine/light_submit.c), [`light_cull.c`](engine/light_cull.c), [`light_cache.c`](engine/light_cache.c), [`light_cache_solve.c`](engine/light_cache_solve.c), [`light_cache_gl.c`](engine/light_cache_gl.c) | Reusable `render_light` GPU 2D lighting/shadow pipeline and world-space tiled static lightmap cache (`render_light_cache_*`): batched `GL_RG16F` height buffer + `2x2 max()` mip pyramid, `GL_RG8` roof `(min, max)` mip pyramid, `16×16` wall grid + binned `GL_R8` contact AO, `std430` culled wall/light SSBOs, `GL_RGBA16F` HDR accumulation, 2-pass separable bilateral denoise, `272×272` `GL_TEXTURE_2D_ARRAY` tile pool with dyadic Po2 LOD hysteresis + `150 ms` live zoom-settle deferral, multi-batch rectangular strip baking, budgeted idle coarse + 1-tile border prefetch, 60-frame idle RT release, and batched 1-draw `render_light_cache_composite()`. |
| [`engine/threads.h`](engine/threads.h) / [`.c`](engine/threads.c) | All Locus threading primitives: one-shot `worker` threads (`worker_spawn`/`join`/`free`/`cancel`) and persistent priority-queued `worker_pool` (`worker_pool_alloc`/`push`/`filter`/`poll`/`pending`/`stop`/`free`) with automatic `engine_redraw()` wakeups. |

## Subsystems

### 1. Lifecycle, Window (GLFW), & Headless (EGL) (`engine.c`, `window_cfg.c`, `window.c`, `headless.c`)
- Opens a resizable, decorated OpenGL 4.5 Core window (initially hidden via
  `GLFW_VISIBLE = GLFW_FALSE` while restoring saved `(window ...)` geometry,
  monitor, and maximized state from `~/.locus/locus.cfg` via `engine_window_cfg_*`
  and `engine_window_resolve_placement()`, falling back to `1280x800` clamped
  to monitor workarea; saves unmaximized restore geometry, active monitor, and
  maximized state back to `~/.locus/locus.cfg` on windowed close without touching
  sibling forms) with `GLFW_SCALE_FRAMEBUFFER`, `GLFW_SRGB_CAPABLE`, 8-bit
  stencil, 4x MSAA, `GL_DEBUG_OUTPUT` hooked to `gl_error()`, native cursors
  (`engine_set_cursor`), and OS clipboard (`engine_clipboard_set` /
  `engine_clipboard_get`). Headless (`engine_init_headless`) and test
  (`engine_test_init`) paths never read or write `~/.locus/locus.cfg`.
- Computes `engine_area()` in logical DIPs: uses `win_dim` directly when
  framebuffer differs from window size (Wayland fractional/2x scaling) or
  divides framebuffer by `engine_scale()` when `win_dim == viewport` (X11/1x).
- `engine_loop()` renders an initial frame then blocks in `glfwWaitEvents()`
  (or `glfwWaitEventsTimeout()` until the earliest `engine_wake_at(deadline)`,
  with `engine_wake_pending(since, delay, now)` scheduling the deadline when a
  debounce delay has not yet elapsed; `engine.wake.next` resets on every stepped
  frame so active timers must re-arm each frame until due—add keyed scheduled
  timers only if hidden/unmounted subsystems later need background deadlines)
  so idle CPU/GPU usage is zero; `engine_redraw()` sets an atomic flag and
  calls `glfwPostEmptyEvent()` for cross-thread wakeups.
- **Headless EGL context (`engine_init_headless`)**: Initializes an OpenGL 4.5
  Core context without a window via `EGL_PLATFORM_DEVICE_EXT`
  (`eglQueryDevicesEXT` for multi-GPU / `gpu` preference / `drm_node` selection,
  falling back to `EGL_PLATFORM_SURFACELESS_MESA`), using `EGL_NO_SURFACE` when
  `EGL_KHR_surfaceless_context` is advertised or a 1x1 pbuffer otherwise.
  Decouples `engine_has_gl()` from `engine.window` and adds
  `engine_is_headless()`, `engine_should_quit()`, `engine_set_host()`, `engine_step()`
  (drives `host.event()` -> offscreen `render_target` `host.render()` -> `events_clear()`),
  and `engine_capture()` (reads back the headless root target or windowed front
  framebuffer as a top-down opaque `struct image`).
- Mock unit tests initialize state via `engine_test_init()`, resize via
  `engine_test_resize()`, and tear down via `engine_test_close()` without
  creating a window or GL context (`!engine_has_gl()`), inspect the active
  cursor via `engine_test_cursor()`, and consume scheduled deadlines via
  `engine_test_take_wake()`.

### 2. Consumptive Input Queue (`events.c`)
- `events_clear()` resets `events.io` before `glfwWaitEvents*()` /
  `glfwPollEvents()`, and callbacks push up to `256` events per frame.
- Iterate events with `for (auto ev = ev_next_key(nullptr); ev; ev = ev_next_key(ev))`
  (or `ev_foreach_key` / `ev_foreach_text` / `ev_foreach_button` /
  `ev_foreach_scroll`), or use high-level match/consume helpers:
  - **Keys & text**: `ev_key_press()`, `ev_key_repeat()`, `ev_space_down()`,
    `ev_consume_all_keys()`, `ev_consume_all_text()`, and modifier predicates
    `ev_mods_allows()`, `ev_mods_has()`, `ev_mods_eq()`.
  - **Buttons & multi-click**: `ev_button.clicks` tracks OS/double-click counts
    (via `ev_inject_button_clicks()` in tests); `ev_button_press()`,
    `ev_button_release()`, `ev_click()`, `ev_dblclick()`, and
    `ev_consume_all_buttons()`.
  - **Scroll**: `ev_consume_all_scroll()`; `ev_scroll.mods` captures the active
    modifier mask when each scroll event is queued.
  - **Modifiers**: `ev_mods()` returns the current held modifier state (`ev_inject_mods()`
    in tests).
- `ev_key` normalizes ASCII uppercase to lowercase in `ev->c` and translates
  `F1`–`F12` (`ev_key_f1`..`ev_key_f12`); `ev_text` delivers Unicode
  `uint32_t codepoint` values from GLFW's char callback.
- Calling `ev_consume_*()` clears `it->type = ev_type_nil` so downstream views
  skip consumed input, while `ev_had_activity()` remains latched until
  `events_clear()` so post-consumption checks (such as tooltip idle detection)
  observe key/text/button/scroll activity without reacting to mouse motion alone.
- `ev_mouse_convert()` projects GLFW window coordinates into `engine_area()`
  (clamped to `[0, area.w] x [0, area.h]`, returning `pos_nil()` on zero-sized
  windows). `ev_mouse()` returns `nullptr` unless the cursor is inside the
  window with non-zero delta; `ev_mouse_pos()` always returns cursor position.
- Synthetic input can be injected via `ev_inject_reset()`, `ev_inject_clear()`,
  `ev_inject_mouse()`, `ev_inject_key()`, `ev_inject_text()`,
  `ev_inject_button()`, `ev_inject_scroll()`, and `ev_inject_mods()`.

### 3. Hybrid Raster & SDF Font Atlas & System Fonts (`fonts.h`, `fonts.c`, `fonts_sys.c`)
- Embeds (`#embed`) IBM Plex Sans Regular, Bold, and Italic `.otf` faces into
  `font_face_ui{,_bold,_italic}` and IBM Plex Mono Regular, Bold, and Italic
  `.otf` faces into `font_face_mono{,_bold,_italic}`.
- Widens `enum font_face` to `uint16_t` backed by a dynamic `arr(struct
  font_face_slot)` (up to `UINT16_MAX - 1` faces) via `font_load_mem()` (copies
  caller buffer) and `font_load_file()`, returning `font_face_nil` and logging
  via `errf` on invalid/non-scalable input.
- Lazily initializes FreeType and shelf-packs glyphs into a single `2048x2048`
  `GL_R8` atlas texture keyed by 64-bit wyhash over `(face, px_x, px_y, mode,
  cp)` (uploaded when `engine_has_gl()` is true; skipped in non-GL mock tests
  while retaining glyph metrics and atlas UVs).
- `font_mode_raster` rasterizes hinted bitmaps scaled by `engine_scale()`;
  `font_mode_sdf` loads unhinted outlines (`FT_LOAD_NO_HINTING`) and renders
  `FT_RENDER_MODE_NORMAL` → `FT_RENDER_MODE_SDF` (`bsdf`) at `font_sdf_px`
  (`48`)—avoiding overlapping-contour sign inversions—scaling advances/quads
  proportionally to `spec.px`.
- Provides `font_metrics()`, `font_measure()`, `font_cursor()`,
  `font_cursor_aligned()`, `font_hit_test()`, and `font_hit_test_aligned()` with
  `enum font_align` (`left`/`center`/`right`), multi-line support, UTF-8 decoding
  (invalid sequences yield `U+FFFD`), and kerning against real FreeType faces in
  windowed, headless EGL, and non-GL mock test runs.
- `fonts_sys.c` provides zero-startup-cost lazy font discovery (`font_sys_ensure()`,
  `font_sys_set_dirs()`, `font_sys_family_count()`, `font_sys_family_at()`,
  `font_sys_style_at()`, `font_sys_resolve()`): seeds embedded IBM Plex Sans &
  Mono pinned first, walks `.ttf`/`.otf` files via `dir_walk()`, probes family/style
  metadata without keeping open FDs, deduplicates case-insensitively (embedded >
  user > system), sorts non-embedded families and per-family styles (`Regular`,
  `Bold`, `Italic`, `Bold Italic`, alphabetical), and lazily loads `FT_Face` on
  `font_sys_resolve()` with `font_face_ui*` fallback when missing.

### 4. Embedded UI Icon Atlas (`icons.h`, `icons.c`, `icons_db.{h,c}`)
- Embeds (`#embed`) a pre-packed lossless WebP atlas (`res/icons/atlas.webp`,
  generated offline from [`res/icons/manifest.toml`](../res/icons/manifest.toml)
  via `make icons`) storing monochrome tintable (`#ffffff`) and multicolor icons
  across physical buckets `{ 16, 24, 32, 48, 64 }` px in both
  `icon_style_outline` and paired `icon_style_filled` styles (outline-only icons
  alias their outline tiles cleanly with zero duplicate atlas pixels).
- `icons_init()` eagerly decodes and uploads the atlas into a single
  `GL_SRGB8_ALPHA8` texture (`no_mipmaps = true`, `GL_LINEAR`,
  `GL_CLAMP_TO_EDGE`, `2px` gutter padding) when `engine_has_gl()` is true;
  `icons_close()` releases it. Non-GL tests skip GPU upload while keeping
  `icon_lookup()`, `icon_bucket_for()`, `icon_has_style()`, `icon_name()`, and
  `icon_find()` operational.
- `render_icon()` selects the smallest physical bucket `>= ceil(side * scale)`
  (honoring active `render_proj` / `engine_scale()`), fits aspect-preserving
  centered inside `dst`, delegates to `render_tex()` for single-atlas batching
  and linear premultiplied tinting, and no-ops on `icon_nil`, invalid styles, or
  `!engine_has_gl()`.

### 5. Layered Batch Renderer & Offscreen Targets (`render.h`, `render*.c`, `shaders.c`, `textures.c`)
- Split across `render.c` (pass/stack state), `render_flush.c` (ring-append
  `render_stream_buf` GL uploads, scissor projection, & draw flush), `render_prim.c`
  (SDF primitives & textured quads), `render_mesh.c` (indexed meshes,
  `render_poly`, `render_path`), `render_text.c` (text), and `render_target.c`
  (offscreen FBOs).
- Maintains up to `render_pass_cap` (`4`) nested `render_pass` slots, each with
  `128` layers (`pass->buf[layer]`) storing `gpu_quad` instances (64 bytes, SSBO
  `binding = 0`), `gpu_mesh_vert`/`uint32_t` mesh geometry (VBO/EBO), and coalesced
  `render_cmd` ranges (`render_cmd_quad_prim`, `render_cmd_quad_tex`,
  `render_cmd_quad_masked`, `render_cmd_quad_font`, `render_cmd_mesh`,
  `render_cmd_light_composite`).
  Consecutive commands coalesce only when kind, blend, flags, texture, and clip
  match, preserving exact intra-layer submission order without depth testing.
- **Linear / sRGB premultiplied compositing**: Enables `GL_FRAMEBUFFER_SRGB`.
  Shaders unpack sRGB inputs to linear premultiplied RGBA; `render_blend` selects
  `over` (`GL_ONE, GL_ONE_MINUS_SRC_ALPHA`, default), `add`
  (`glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ONE_MINUS_DST_ALPHA, GL_ONE)`),
  `mul` (`GL_DST_COLOR, GL_ONE_MINUS_SRC_ALPHA`), `erase` (`GL_ZERO,
  GL_ONE_MINUS_SRC_ALPHA`), or `copy` (`GL_ONE, GL_ZERO`).
- **Layer stack**: Every draw call requires a `render_layer` strictly `<
  pass->layers.top`. Push `n` layers via `render_layer_push(n)`, draw into
  `base .. base + n - 1`, and restore with `render_layer_pop()`.
  `render_layer_push_max()` advances `top` to `max + 1` and returns `max`.
- **Clip & projection stacks**: `render_clip_push(rect)` intersects with the
  active parent clip (clamping negative dimensions to zero) up to `16` levels
  and projects top-down DIP clips into bottom-up physical `glScissor` pixels.
  `render_proj_push(struct render_proj)` / `render_proj_pop()` (`16` levels)
  sets the active coordinate space when `*_opts.area` is nil, transforming
  coords in `double` precision via `render_xform_init()`.
- **Primitives, textures, & meshes (`render_prim.c`, `render_mesh.c`, `textures.c`)**:
  - `render_rect()` (rounded corners, inner/outer border, rotation, seamless
    perimeter `struct render_dash`), `render_checker()` (single-quad procedural
    2-color checkerboard with rounded corners & border), `render_grid()`
    (single-quad analytic SDF square grid: `solid`/`dashed`/`dots`/`crosshair` with
    double-precision origin modulo), `render_line()` (`round`/`butt`/`square` caps,
    2-stop gradient, analytic `struct render_dash` `.len`/`.gap`/`.phase`),
    `render_circle()` (ring `inner_radius`, cone `angle`/`spread`, gradient/stroke,
    seamless analytic `struct render_dash` stroke/ring dashing), and
    `render_ellipse()` (CPU circle fast-path, `ry > rx` `+pi/2` canonicalization,
    hollow `inner_rx`/`inner_ry`, radial gradient/stroke via Eberly `sd_ellipse()`)
    all render via analytic SDF AA in `quad_prim.frag`.
  - `render_tex_alloc()` / `render_tex_free()` upload `struct image` pixels into
    premultiplied mipmapped `GL_TEXTURE_2D`s (`GL_SRGB8_ALPHA8` default or
    `GL_RGBA8` with `.linear_color`) with independent `.wrap_x`/`.wrap_y`
    (`clamp`, `repeat`, `mirror`) and filter (`linear`, `nearest`) via OpenGL
    4.5 DSA; `render_tex_r8_alloc()` / `render_tex_r8_update()` manage
    zero-cleared `GL_R8` mask textures (`GL_LINEAR`, `GL_CLAMP_TO_EDGE`, no
    mipmaps); `render_tex()` emits tinted, flippable, pivot-rotatable, optionally
    alpha-masked (`alpha_mask`) or Dungeondraft red-channel recolored
    (`render_tex_recolor` packing target `color` in `meta.y` and thresholds in
    `meta.w` bits `8..31` for `quad_tex.frag`) textured quads (`uv_top_down()` for
    CPU uploads, `uv_fbo()` for FBOs); and `render_masked()` emits SSBO-pulled
    dual-texture (`u_tex` + `u_mask`) world-tiled masked-floor quads via
    `brush_mask.{vert,frag}` supporting untextured tint, affine rotated floor
    UVs, and `alpha_mask` washes.
  - `render_mesh()` streams unified [`geom`](geom.md) `struct mesh` geometry
    directly into GPU vertex/element buffers using the mesh's baked vertex UVs,
    fallback/modulating `opts.color` (`rgba_mul` when vertex colors are present),
    texture sampling (`opts.tex`), optional `alpha_mask` tint wash
    (`mesh_flag_alpha_mask`), projective `v`/`edge` division (`mesh->proj_v` /
    `mesh_flag_proj_v`) for tapered ribbons, and `fwidth(edge)` edge
    anti-aliasing (`mesh->edge_aa || opts.edge_aa`). `render_poly()` and `render_path()` are
    immediate conveniences that triangulate (plus `mesh_uv()` when textured) or
    extrude into internal `render.scratch` (freed in `render_close()`) and
    delegate to `render_mesh()`.
- **Text (`render_text.c`)**: `render_text()` emits `quad_font` quads with
  physical pixel-snapping for unrotated raster glyphs (`font_mode_raster`),
  multiline alignment (`align`) and centered box rotation (`centered`), and
  optional rotation and SDF halo distance (`opts.halo`, `opts.halo_width`) for
  `font_mode_sdf`.
- **Offscreen render targets (`render_target.c`)**: `render_target_alloc()` /
  `render_target_resize()` / `render_target_free()` manage an optional
  multisampled `msaa.fbo` (clamped to `GL_MAX_SAMPLES`), a resolved
  `GL_TEXTURE_2D` `resolve.fbo`, `render_target_fmt` (`srgb8`, `rgba8`,
  `rgba16f`, `r8`), and optional 8-bit `stencil` RBOs. `render_target_begin()` /
  `render_target_end()` push/pop nested passes (up to `render_pass_cap = 4`)
  and `engine_view` state, resolving MSAA on end and restoring the parent FBO
  and viewport. `render_target_draw()` composites upright via `uv_fbo()`, and
  `render_target_read()` reads back top-down pixels with format-appropriate
  un-premultiplication (`rgba_unpremul_srgb_u8` / `rgba_unpremul_srgb`) and
  `image_flip_y()`. `render_target_blur()` runs a two-pass separable Gaussian
  blur (`shader_blur`) from resolved `src` through an unaliased non-MSAA
  `scratch` target into non-MSAA `dst` (`src == dst` allowed; equal viewports,
  none open in an active pass).
- **Non-GL mock fallbacks (`!engine_has_gl()`)**: `render_tex_alloc()`/`free()`,
  `render_target_alloc()`/`resize()`/`free()`/`begin()`/`end()`/`draw()`/`read()`,
  and `render_light_*()` gracefully stub out GPU calls while preserving pass,
  viewport, and host struct state for `engine_test_init()` mock tests
  (`render_light_composite()` draws a flat placeholder rect).
- `render_draw()` logs errors if the layer, clip, or projection stack is
  unbalanced at frame end.

### 6. GPU 2D Lighting, Shadows, AO, & HDR Compositing (`light.h`, `light*.c`)
- `render_light_alloc()` / `render_light_resize()` / `render_light_set_quality()` /
  `render_light_free()` manage reusable GPU targets (`GL_RG16F` overscan-padded
  height buffer with full `2x2 max()` mip pyramid, `GL_RG8` roof `(min, max)`
  mip pyramid tracked via target `(id, gen)`, cached `GL_R8` contact AO,
  `GL_RGBA16F` HDR lightmap, lazily-allocated `static_lm`, 2-pass separable
  bilateral denoise, `bvh` wall culling + `16×16` AO wall grid,
  and `std430` ring-streamed SSBOs at `binding = 1..3`) using `double`
  `struct render_proj` world bounds
  (`render_light_height_viewport()`, `render_light_pad_area()`) with
  `world_area`-relative double-precision subtraction for 32-bit world coordinates.
- **Object height buffer (Pass 1 / 1b)**: `render_light_obj_tex()`,
  `render_light_obj_poly()`, and `render_light_obj_layer()` coalesce same-texture
  32-byte height vertices into `h_batch` (`GL_MAX` blending + `alpha_cut` discard),
  flushing on `render_light_solve()` and at the end of `render_light_obj_layer()`;
  `light_mip.frag` builds the conservative `max()` mip chain up to `1x1` `h_max`.
  Quality options (`render_light_opts`) also expose `fast_ao`, `roof_sun_taps`,
  `max_transit_steps`, and `noise_offset`.
- **Contact AO & HDR accumulation (Pass 2 / 3)**: `light_ao.frag` caches 8-direction
  jittered height + wall-base contact AO into `GL_R8`. `light_accum` seeds
  independent outdoor/indoor ambient (`ambient.out`/`ambient.in` via optional `R8`
  `roof_mask` + `roof_area`, storing `[0..1]` roof coverage in lightmap alpha), adds
  directional sun (using `1 - roof_mask` in mask-only mode when `roof_height <= 0`,
  or exact 3D elliptical roof-plane 8-tap Vogel-disc `eval_roof_sun_vis()` +
  per-column `eval_roof_transit_ray()`, switching to exact 32-ray joint 3D roof+wall
  integration `eval_sun_roof_walls_joint()` inside soft roof-shadow penumbras near
  walls to eliminate roof-wall double-darkening and outdoor stained-glass halos),
  and instances local point/spotlight bounding quads sorted by optional `cookie.tex`
  (`binding = 6`, `cookie_uv` in 112-byte `gpu_light`, rotated & clipped before
  shadows) with dual-zone/single-zone 2D radial falloff, optional per-light
  `style_bands`/`band_soft` quantization (`apply_local_bands()` on radial+wall
  radiance before object shadows), 32-column projected-emitter soft penumbras with
  per-column exact ray-wall height union and glass transmittance (`col_occ[]` /
  `col_tint[]`, or `hard_wall_shadows`), RGB stained-glass `tint` & `opacity`,
  per-wall `bleed`, and jittered mip-accelerated 3D raymarching.
- **Pass-level caching, tiled static cache & compositing (Pass 4)**: Domain
  dirty bits (`walls`, `mips`, `ao`, `static_pass`, `final_pass`) skip unchanged
  passes across `render_light_solve()`, and `render_light_dyn_*()` isolates
  moving lights from cached static lighting. `render_light_composite()` stages
  `render_cmd_light_composite` into `render.c` to apply optional `shadow_floor`
  lift, `style_bands` (`2..6`, scoped to `all` or `indoors` via lightmap alpha with
  configurable `band_soft`) irradiance quantization, `exposure * E_HDR` scaling,
  max-channel identity-knee (`k = 0.80` default, `1.0` raw clamp) rational
  soft-shoulder tone mapping, and `shadow_desat` Purkinje cool shadow
  desaturation.
- **World-space tiled static lightmap cache (`light_cache.c`,
  `light_cache_solve.c`, `light_cache_gl.c`)**:
  `render_light_cache_alloc()` / `_free()` / `_solve()` / `_composite()` manage
  a shared `272×272` (`256 px` inner + `8 px` cross-tile denoise gutter)
  `render_light` baker backed by a `GL_RGBA16F` `GL_TEXTURE_2D_ARRAY` pool
  (`128` layers default / `48` on software GL, tracked in `engine_vram_lighting_rts`),
  dyadic zoom-LOD buckets `k ∈ [-3..+3]` (`±0.65`-octave hysteresis deadband),
  world-locked IGN `noise_offset`, `htable` + 1-based doubly-linked LRU eviction,
  4-tier multi-LOD compositing fallback (exact -> ancestor -> `2×2` children ->
  ambient), regional `invalidate_box()` / `invalidate_ray_corridor()`,
  stationary-height dynamic light overlay (`cache->dyn.rl` stamped once per
  `height_world` and added in `light_composite.frag`), and progressive
  CPU/`engine_perf_latest_ready()` GPU-EMA time-slicing (`budget == 0` sync)
  drawn in one `render_cmd_light_composite` call (see
  [`../algos/lighting_cache.html`](../algos/lighting_cache.html)).

### 7. Worker Threads & Pools (`threads.h`, `threads.c`)
- `worker_cpu_count()` queries `_SC_NPROCESSORS_ONLN` (minimum `1`).
- **One-shot workers**: `worker_spawn(fn, ctx)` starts a single `pthread` running
  `fn(w, ctx)`, sets `worker_done(w)` on return, and calls `engine_redraw()` to
  wake `engine_loop()`. Workers poll `worker_cancelled(w)` for cooperative
  cancellation; `worker_join(w)` waits for normal completion and frees `w`, while
  `worker_free(w)` signals `worker_cancel(w)` before joining and freeing
  (`nullptr`-safe).
- **Persistent priority worker pools**: `worker_pool_alloc(opts)` manages a
  reusable pool of worker `pthread`s (optionally `.lazy`-started on first push)
  with priority lanes (`worker_prio_high` drained strictly ahead of
  `worker_prio_normal`), in-place queue pruning (`worker_pool_filter()`),
  lock-free-to-caller result delivery (`worker_pool_poll()` /
  `worker_pool_pending()` with automatic `engine_redraw()` on every non-null
  result), and clean `worker_pool_stop()` (join + drain, resumable on next push)
  / `worker_pool_free()`.

## Tests

- [`test/engine_test.c`](../test/engine_test.c) includes `src/engine.c` directly for
  white-box testing of static renderer/event/loop state across
  [`test/engine/`](../test/engine/) (`atlas`, `types`, `events`, `headless`,
  `icons`, `light`, `light_oracle` + `light_oracle_deep` sharing
  [`test/engine/light_oracle.c`](../test/engine/light_oracle.c), `perf`, `render`,
  `textures`, `fonts`, `fonts_sys`, `threads`, `window_cfg`), executed via
  `make test-engine`, `make san-engine`, `make valgrind-engine`, and opt-in
  `make oracle-deep` / `make oracle-deep-fuzz`.
