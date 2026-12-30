# ADR-0023: Two-Tier Telemetry, VRAM Accounting, `F3` Performance HUD & `bench/` Suite

| Field | Value |
| :--- | :--- |
| **Date** | 2026-12-29 |
| **Status** | Accepted |
| **Modules** | `src/engine/`, `src/assets/`, `src/editor/`, `src/panels/`, `src/chrome/`, `res/icons/`, `bench/`, `scripts/`, `Makefile` |
| **Mocks** | [`0023-perf-hud.html`](mocks/0023-perf-hud.html) |

## Context

Heavy lighting scenes (such as `Cows.locus` at `2560×1386` with five
shadow-casting layers, roofed areas, soft object shadows, and 17 lights) showed
perceptible editor stutter without quantitative visibility into where CPU time,
GPU pass time, or VRAM were spent. Before applying architectural or shader
optimizations (Stage 2 `Perf`), Locus needs reproducible CPU and GPU/shader
baselines, Linux `perf` + `inferno` profiling integration, and an in-app live
performance & VRAM HUD.

## Decision

1. **Two-tier CPU/GPU telemetry (`src/engine/perf.{h,c}`)**:
   - **Tier 1 (always-on)**: Coarse CPU frame work time (measured across
     `engine_step_frame()` / `engine_step()` strictly excluding `glfwSwapBuffers()`
     vsync sleep, which is tracked separately as `swap_ns`), one async 4-slot
     ring-buffered `GL_TIMESTAMP` GPU frame pair, a 120-frame rolling history
     backfilled by monotonic `seq`, and always-on alloc/free VRAM byte counters.
     Keeps per-frame overhead to ~microseconds while warming the `F3` histogram
     before opening, enriching `F12` dumps, and feeding Stage 2 auto-adaptive
     live quality.
   - **Tier 2 (2-bit source mask `hud | bench`)**: Active-stage stack across 10
     pipeline stages (`events_ui`, `mesh_cache`, `brush_upload`, `albedo`,
     `light_heights`, `light_ao`, `light_accum`, `light_denoise`, `blur_below`,
     `canvas_flush`) emitting telescoping boundary `GL_TIMESTAMP` markers
     (4-slot ring × 256 query IDs per slot). Nested/multi-entry stages never
     double-count; `blur_below` holds an exclusive override; `brush_upload`
     enters only on the actual upload slow-path. Render (`draws`, `quads`,
     `tris` across both `render_pass_flush()` and direct `light_gl`/`blur`
     draws), lighting (`walls`, `wall_idx`, `statics`, `dyns`, `dirty` bits),
     and cache counters reset every frame.
   - Live HUD readouts anchor on the latest `gpu_ready` frame (never flickering
     `0.0 ms` on trailing in-flight queries); blocking `engine_perf_flush()`
     drains in-flight queries on Pause click, `F12` dump, `bench` frames, and
     ring wrap-around fallback.
2. **Exact non-double-counted VRAM accounting & safe driver queries**:
   - Uniform `.vram_cat` field on `render_tex_alloc_opts` (default `other`),
     `render_target_opts` (default `offscreen_fbos`), and `render_atlas_opts`
     (default `other`; `render_brush` passes `brush_atlas`).
   - Exact mipmap byte sums stored in an internal `htable` (`GLuint tex ->
     ((uint64_t) cat << 56) | bytes`, GL-mode only) for `render_tex_alloc()` /
     `render_tex_free()`, direct `vram_bytes` fields on `render_target`
     (resolve + MSAA + stencil RBOs) and `render_light` (height mip pyramid +
     AO + accum + lazy `static_lm` + lazy `denoise`), delta tracking on
     `render_orphan_reserve()` across all 8 streaming GL buffers, and `4 MiB`
     for the `fonts.c` glyph atlas. `perf_init()` runs right after
     `engine.gl.ready = true` (before `engine.headless.target` allocation) and
     tears down at the end of `engine_close()` so headless VRAM never
     underflows.
   - Driver VRAM probing checks `GL_NUM_EXTENSIONS` / `glGetStringi` once at
     init (preventing `GL_INVALID_ENUM` from tripping `gl_error()` -> `abort()`),
     preferring `GL_NVX_gpu_memory_info` (`0x9047` dedicated total + `0x9049`
     current free, never `0x9048` which includes GTT system RAM) and falling
     back to `GL_ATI_meminfo` (`0x87FC`). Dedicated total `0` (`llvmpipe`)
     omits `/ <total>` in the HUD.
3. **Multi-GPU headless EGL selection (`src/engine/headless.c`)**:
   - Adds `enum engine_gpu_pref` (`auto`, `discrete`, `integrated`, `software`)
     and optional `drm_node` to `struct engine_headless_opts`, plus cached
     `engine_gl_info()`.
   - Enumerates `eglQueryDevicesEXT()` before `EGL_PLATFORM_SURFACELESS_MESA`,
     classifying devices via `EGL_EXT_device_type` (sandbox-safe, handling dual
     same-vendor AMD GPUs without `/sys` assumptions) with fallback to
     `EGL_MESA_device_software`, `mem_info_vram_total`, and NVIDIA vendor ID.
     Treats `auto` as `software` whenever `LIBGL_ALWAYS_SOFTWARE` is enabled so
     `--software`, `make visual`, and AFL stay stderr-clean.
4. **Live `F3` floating Performance HUD (`src/chrome/perf_hud.c`, `src/chrome/perf_hud_render.c`)**:
   - Registered as slotless `chrome_view_perf_hud` (`.slots = chrome_slot_nil`,
     `.no_auto_show = true`), toggled via `view.perf_hud` (`F3`, `icon_gauge`),
     paused/resumed via `view.perf_hud_pause` (`Shift+F3`), and listed in
     Locus `≡` menu row 8 (after `Shortcuts`, preserving hardcoded menu
     coordinates in `file_ops_test.c` and `workspace_test.c`), anchored
     top-right of the canvas (auto-shifted left of `chrome_slot_right`), drawn
     above drawers and below overlays/modals/tooltips, and hooked into
     `chrome_point_occluded()`.
   - Supports Compact and Expanded layouts, 120-frame stacked histogram with
     `8.3`/`16.6 ms` guides, Pause/Freeze + hover-a-bar spike inspection, Reset
     Peaks, categorized VRAM gauge + driver readout, real Tabler icons (`pause`,
     `play`, `gauge`), and `F12` `debug_dump.c` telemetry output. Never spins
     `engine_redraw()` when idle.
5. **Top-level `bench/` suite & Linux `perf` + `inferno` workflow**:
   - Isolated top-level per-module `bench/` binaries (`utils`, `geom`, `map`,
     `io`, `assets`, `ui`, `engine`, `editor`) linking `build/liblocus.a`,
     included in `all` and `ANALYZE_SRCS` so `make check` prevents bit-rot.
   - `editor` covers interactive scenarios (`pan_lit`, `pan_unlit`, `zoom_lit`,
     `light_drag`, `sun_drag`, `portal_toggle`, `object_move`,
     `static_hover_lit`, `cold_light_and_export`, `brush_and_area_bool`,
     `blur_below_pan`, `assets_drawer_scroll_search`) across synthetic
     scenes and `--map <path.locus>` (using read-only
     `chrome_opts.mount_user_assets` to load `~/.locus/assets.cfg` +
     `assets.idx` without writing `~/.locus/locus.cfg`).
   - `scripts/bench.py` provides warn-and-record confounding checks, `quick` /
     `run` / `map` / interleaved A/B `compare` (median, MAD/IQR, p5/p50/p95/p99,
     trimmed mean, bootstrap 95% CI, Mann-Whitney U), and git-ignored `.bench/`
     trend history.
   - `scripts/bench-perf.py` uses `perf -D -1 --control=fifo:` hot-loop gating
     (zero setup/warmup contamination), un-multiplexed `:u` HW counter groups
     (`make bench-stat`), `perf record` piped through `inferno`
     (`make bench-flame`, `make bench-flame-live`, `make bench-flame-diff`)
     preserving `perf.data` + `stacks.folded` + `.svg`, and `perf annotate`
     (`make bench-annotate`).

## Options Considered

- **`GL_TIME_ELAPSED` queries instead of `GL_TIMESTAMP` markers**: Rejected;
  OpenGL forbids nesting `GL_TIME_ELAPSED`, preventing simultaneous total-frame
  and nested per-stage timing.
- **Custom Python SVG flamegraph renderer**: Rejected in favor of dev-only
  `inferno` (`extra/inferno`), avoiding ~250 lines of hand-rolled SVG/JS layout
  code while keeping standard `perf.data` + `.folded` artifacts compatible with
  `hotspot` and `speedscope`.
- **Single-stage combined tooling + optimization branch**: Rejected; merging
  clean measurement tooling and baseline data first prevents optimization edits
  from conflating with harness bugs and lets baselines prove known defects
  (such as `session_topic_lights` defeating `dyn_light_id` isolation).
- **Autonomous overnight perf-loop upfront**: Deferred to
  [`docs/ideas.md`](../ideas.md) until Stage 1 baselines and initial Stage 2
  lighting wins establish which metrics matter most.
