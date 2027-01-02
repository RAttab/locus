# Ideas (`ideas.md`)

Parked ideas and design notes to revisit if current patterns become cumbersome.

---

## Rename Execution Tier Tags to `light`, `balanced`, and `heavy`

If the periodic-table tier tags (`[hydrogen]`, `[neon]`, `[design]`) feel opaque
when reading [`docs/todo.md`](todo.md) or onboarding new skills:

- **Mechanism**: Replace the task/model tier tags across [`docs/todo.md`](todo.md),
  [`AGENTS.md`](../AGENTS.md), and workspace skills
  ([`stage-loop`](../.agents/skills/stage-loop/SKILL.md),
  [`backlog`](../.agents/skills/backlog/SKILL.md),
  [`debug`](../.agents/skills/debug/SKILL.md),
  [`code-review`](../.agents/skills/code-review/SKILL.md)) with self-descriptive
  compute-weight names:
  - `[hydrogen]` → `[light]` (maps to `Model: "flash_lite"`).
  - `[neon]` → `[balanced]` (maps to `Model: "flash"`).
  - `[design]` / `pro` → `[heavy]` (maps to `Model: "pro"`).
- **Caveats to account for**:
  - **Approval-gate distinction**: Currently `[design]` carries two meanings—using
    the `pro` model *and* pausing for human approval before coding. Splitting or
    keeping an explicit gate note (e.g., `[heavy]` + design gate) avoids
    accidentally skipping the human review pause on architectural specs or
    triggering an unnecessary pause on `[heavy]` debugging/audit tasks.
  - **Tool API enum names**: `invoke_subagent` still takes literal `"flash_lite"`,
    `"flash"`, and `"pro"` strings for its `Model` parameter, so the routing table
    in [`stage-loop`](../.agents/skills/stage-loop/SKILL.md) must keep the explicit
    tag → `Model` mapping.

---

## Area & Segment Light Sources (`engine/light`)

If battlemap authoring needs extended linear or polygonal emitters (lava rivers,
glowing runes, window strips, fireplaces) where chains of point lights feel clunky
or show hot-spot scalloping:

- **Mechanism**: Add a segment-light primitive
  (`(a, b, z, radius, source_radius, color)`) to the `engine/light` SSBO pipeline
  described in [`algos/lighting.html`](../algos/lighting.html#sec6-spec). Evaluate
  capsule distance from receiver `P` to segment `ab` for 2D falloff, and project
  each occluding wall onto the segment's angular span (or sample a small stratified
  set of emitter points along `ab`) for soft penumbras.
- **Caveats to account for**:
  - **Wall projection complexity**: Unlike a disk emitter (where `u(Q)` projects
    onto a fixed transverse bar at distance `d_L`), an oblique line emitter varies
    in distance across its length, so wall occlusion must either integrate
    analytically over the segment or subdivide into virtual point emitters.
  - **Object raymarch fan-out**: Marching the `RG16F` height buffer toward a single
    closest point on `ab` can produce abrupt shadow jumps near segment bends unless
    softened or multi-sampled.

---

## One-Way Directional Wall Occluders (`engine/light`)

If multi-elevation outdoor or cavern maps need cliffs, balconies, and terraces that
let light shine downward from high ground while blocking light coming up from low
ground:

- **Mechanism**: Add a signed one-way flag bit to `struct render_light_wall` /
  `gpu_wall` (see [`algos/lighting.html`](../algos/lighting.html#sec6-gpu)) using
  the segment's left-hand normal `n = pt_perp_left(b - a)`. Skip wall occlusion in
  `light_accum.frag` whenever the light lies on the pass-through side
  (`dot(L - a, n) > 0`, or sun direction aligns with `n`).
- **Caveats to account for**:
  - **Winding consistency**: Artists need clear visual directional ticks in the
    editor (matching `geom` Y-down `path_align_left` orientation) so one-way walls
    are not drawn backwards by accident.
  - **Global sun & finite height interaction**: Decide whether a one-way cliff casts
    a finite-height shadow when the sun shines from the *high* side onto the *low*
    side (yes—a cliff edge still casts a drop shadow down onto the lower basin!) vs.
    zero shadow when shining from the high side onto the high plateau.

---

## Detached Elevated Object Height Slabs (`z_min > 0`)

If maps frequently need floating canopies, hanging chandeliers, bridges, or archways
that cast detached shadows offset from their footprint while allowing light to pass
underneath:

- **Mechanism**: Widen the Pass 1 height buffer (see
  [`algos/lighting.html`](../algos/lighting.html#sec4-buffer)) from `GL_RG16F`
  `(z_top, opacity)` to `GL_RGBA16F` `(z_top, z_min, opacity, 0)`, and test
  `z_ray(s) ∈ [z_min, z_top]` (with vertical penumbra band `±Δz_pen`) during Pass 3
  heightfield raymarching instead of `z_ray(s) ≤ z_top`.
- **Caveats to account for**:
  - **`GL_MAX` blending breaks on `z_min`**: Taking `max()` independently on `z_top`
    and `z_min` when a grounded pillar (`[0, 3.0]`) overlaps a floating canopy
    (`[2.0, 4.0]`) would falsely produce `[2.0, 4.0]`, letting light leak under the
    solid pillar! Overlapping elevated slabs require either a separate elevated
    layer pass or depth-sorted custom blending.
  - **Mip pyramid validity**: The max-height mip pyramid still safely accelerates
    skipping when `z_ray > max(z_top)`, and can store `(max(z_top), min(z_min))` to
    skip rays passing strictly underneath canopies too.

---

## Coarse 2D Screen-Tile Wall Binning for Global Sun & Giant Lights

If profiling large outdoor maps (`> 100` sun-visible walls, or massive full-screen
lights) shows per-fragment wall loops in `light_accum.frag` bottlenecking frame time
(especially on CPU / `llvmpipe`):

- **Mechanism**: Partition the viewport into coarse screen tiles (e.g., `16×16`
  tiles) on the CPU (or a compute shader) during wall culling in
  `engine/light_cull.c`, binning each wall segment only into tiles overlapping its
  extruded shadow bounding box along the sun direction (see
  [`algos/lighting.html`](../algos/lighting.html#sec3-terms)). Each sun fragment
  indexes its tile's slice `(tile_wall_offset, tile_wall_count)` instead of looping
  over all viewport-visible walls.
- **Caveats to account for**:
  - **Shadow-box projection bounds**: For finite-height walls under sun elevation
    `θ`, the extruded shadow box extends `(h_w / tan(θ))` along `(cos φ, sin φ)`
    (plus angular penumbra pad `tan(β_sun)`). Infinite walls (`h_w = ∞`) extend to
    the viewport edge along the sun vector.
  - **CPU culling cost vs. payoff**: Only worth activating above a wall-count
    threshold (e.g., `> 64` sun-visible walls); below that, a flat culled list
    avoids tile-binning overhead and keeps cache locality high.

---

## Shader Fuzzing (`engine` / GLSL)

If math-heavy shaders ([`light_accum.frag`](../res/shaders/light_accum.frag),
[`light_ao.frag`](../res/shaders/light_ao.frag),
[`light_composite.frag`](../res/shaders/light_composite.frag),
[`quad_prim.frag`](../res/shaders/quad_prim.frag)) accumulate complex branches,
root-finders, or raymarching loops that unit tests and `RGBA8` `render_fuzz` cannot
reliably stress:

- **Mechanism**: Add headless shader fuzz harnesses (`light_fuzz`,
  `prim_shader_fuzz`) rendering into tiny (`16×16` or `32×32`) floating-point FBOs
  (`GL_RGBA16F` / `GL_RGBA32F`) under `llvmpipe`, reading back `GL_FLOAT` pixels via
  `glReadPixels`, and asserting shader-level invariants:
  - **Numeric hygiene**: Every output channel is finite (`isfinite`, catching
    `NaN`/`±Inf` that `RGBA8` targets silently clamp), HDR radiance is non-negative,
    premultiplied `quad_prim` output satisfies `0 <= rgb <= a <= 1`, and
    AO/tone-mapped composite stays in `[0, 1]`.
  - **Edge-case stress**: Fuzz degenerate geometry and parameters—zero-length or
    light-coincident walls, `source_radius >= dist`, `radius == core_radius`,
    extreme sun elevations (`0°` / `90°`), extreme ellipse aspect ratios in Eberly's
    `sd_ellipse` solver, huge corner radii, and tiny/non-power-of-two
    viewports—while verifying bounded frame time (catching runaway DDA/mip-march
    loops).
  - **Metamorphic properties**: Adding an opaque occluder never brightens a
    receiver; zero-intensity/zero-radius lights contribute zero delta;
    axis-symmetric inputs produce symmetric pixels.
  - **Optional GLSL coverage feedback for AFL++**: Because AFL only instruments CPU
    object code and is blind to branches inside `llvmpipe`-JIT'd GLSL, a test-only
    preprocessor pass can instrument GLSL branches with `atomicOr` into a small
    `std430` SSBO (OpenGL 4.5) and fold the hit bitmap into AFL's shared-memory edge
    map after draw completion.
- **Caveats to account for**:
  - **`llvmpipe` vs. real GPU divergence**: Software `llvmpipe` catches algorithmic
    `NaN`/divide-by-zero/branch bugs, but differs from hardware drivers on FP16
    subnormals, `pow(0, 0)`, and undefined `inversesqrt`/`atan(0, 0)` behavior—worth
    pairing with periodic hardware-GPU runs (without `LIBGL_ALWAYS_SOFTWARE=1`) and
    `glslang` / SPIR-V validation.
  - **Throughput budget**: Even at `16×16`, GL draw + `glReadPixels` sync limits
    persistent-mode throughput to tens/hundreds of execs/s, so batch multiple fuzzed
    scenes or tile many independent test quads into a single FBO draw + single
    readback per fuzz iteration.
  - **No `RGBA8` masking**: Standard `GL_RGBA8` targets mask `NaN`s and out-of-range
    values during fixed-point conversion; always attach a float render target when
    asserting shader numeric invariants.

---

## Full `ui_widget_ops.event` Dispatch with Latched Queries (`ui`)

Right now [`ui_layout_event()`](../src/ui/ui_layout.c) only auto-dispatches
structural controls (`ui_section` via `ops->event` and `.scroll` containers
post-order via `ui_layout_scroll_event()`). If future editor inspector panels grow
to 20–40 interactive controls where manual `ui_<w>_event()` polling becomes
error-prone:

- **Mechanism**: Wire `ops->event` on all interactive widgets (`ui_button`,
  `ui_slider`, `ui_checkbox`, `ui_input`, `ui_dropdown`, `ui_color`, `ui_list`,
  `ui_tree`, `ui_tabs`, `ui_splitter`) and latch each widget's per-frame trigger
  (`clicked`, `changed`, `submitted`, `selected`, `activated`) so `ux` views only
  query pure getters (`ui_button_clicked(&b)`, `ui_slider_changed(&s)`), eliminating
  forgotten `(void) ui_*_event()` calls and `||` short-circuit bugs.
- **Caveats to account for**:
  - **Stale latch hygiene**: Every latched result must be cleared at the start of
    `ui_layout_event()` AND inside `ops->deactivate()` / `ui_panel_hide()` so hiding
    a panel or switching tabs on the frame a control fired never replays a stale
    trigger when re-shown.
  - **Pre-widget interception**: Views that intercept raw keys/clicks before child
    widgets consume them (e.g., `Ctrl+L` or `Escape` in
    [`ui_file_dialog.c`](../src/ui/ui_file_dialog.c)) need a pre-pass or priority
    shortcut hook before `ui_layout_event()` consumes events.

---

## Image Preview Pane in `ui_file_dialog` (`ui` / `utils/image`)

If browsing folders of TTRPG battlemaps, tokens, and texture stamps in
[`ui_file_dialog`](../src/ui/ui_file_dialog.h) becomes slow or error-prone by
filename alone:

- **Mechanism**: Add an optional right-hand preview pane inside
  [`ui_file_dialog.c`](../src/ui/ui_file_dialog.c) (controlled via `bool preview` in
  `ui_file_dialog_opts`, hidden in `ui_file_folder` mode) backed by a small
  `ui_image` widget rendering an aspect-fitted thumbnail over a checkerboard
  backdrop plus mono metadata (`W × H px`, size, DPI). When a PNG/WebP/JPEG
  (`image_detect_ext()` in [`src/utils/image.h`](../src/utils/image.h)) is selected,
  debounce ~80–100 ms via `engine_wake_at()`, decode and box-filter downscale to
  thumbnail size (`<= 512px`) on a background `worker_spawn()` thread
  ([`src/engine/threads.h`](../src/engine/threads.h)), then poll `worker_done()` on
  the main thread to upload via `render_tex_alloc()` and draw via `render_tex()`
  ([`src/engine/render.h`](../src/engine/render.h)).
- **Caveats to account for**:
  - **CPU downscaling**: Reuse the existing linear premultiplied box downscaler
    (`image_fit_size()` / `image_downscale()` in
    [`src/utils/image_scale.c`](../src/utils/image_scale.c)) so browsing 4K–8K map
    images never uploads full-resolution textures to the GPU just to paint a ~200 px
    preview.
  - **Worker lifecycle & stale completions**: Track a monotonic request generation
    and join/discard in-flight workers cleanly on selection change,
    `ui_file_dialog_close()`, and `ui_file_dialog_free()`; cap decoded file size
    (e.g., 16–32 MiB) and render a muted `"Preview unavailable"` placeholder on
    decode failure without logging `stderr` noise.
  - **AFL++ & test determinism**: Keep preview opt-in (or skip background thread
    spawning in non-GL test mode) so `file_dialog_fuzz` stays deterministic and
    avoids spawning worker threads inside AFL++ persistent children.

---

## Shader Compiler Stats Parser & Diagnostics (`engine`)

If GLSL shader complexity grows enough that register spills, scratch usage, or
wave-occupancy regressions become a recurring performance concern (or noisy
`Shader Stats:` driver notifications become distracting on hardware GPUs):

- **Mechanism**: Intercept `GL_DEBUG_SOURCE_SHADER_COMPILER` +
  `GL_DEBUG_SEVERITY_NOTIFICATION` `"Shader Stats:"` messages inside `gl_error()`
  ([`src/engine/engine.c`](../src/engine/engine.c)), parse key/value metrics (SGPRs,
  VGPRs, Code Size, LDS, Scratch, Max Waves, Spilled SGPRs/VGPRs, InlineUniforms,
  DivergentLoop, and trailing `(stage, W32/W64)` tags from Mesa RadeonSI), suppress
  the raw info spam, emit `errf()` warnings on regressions (non-zero spills or
  scratch, or low wave occupancy), and optionally print a summarized table behind a
  CLI flag in [`src/locus/main.c`](../src/locus/main.c).
- **Caveats to account for**:
  - **Async driver compiler threads & attribution**: Mesa RadeonSI compiles shader
    ISA asynchronously on background `util_queue` threads without
    `GL_DEBUG_OUTPUT_SYNCHRONOUS`, so `gl_error()` can fire concurrently from worker
    threads and out of `shaders_compile_program()` order in
    [`src/engine/shaders.c`](../src/engine/shaders.c) (e.g., `light_accum.frag`
    finishing after `light_composite`). Any shared stats storage needs mutex
    synchronization, and accurate program-name attribution requires explicit
    per-program sync (e.g., querying `GL_PROGRAM_BINARY_LENGTH` with
    `GL_DEBUG_OUTPUT_SYNCHRONOUS` when reporting).
  - **Driver-specific formats & internal shaders**: Only drivers like Mesa RadeonSI
    emit `Shader Stats:` notifications (software `llvmpipe` emits none, and other
    vendors use different formats), and Mesa also emits stats for internal
    blit/clear/resolve compute shaders outside Locus's `shaders_db[]`.
  - **Simpler alternative**: If the only annoyance is raw `stderr` noise, filtering
    `GL_DEBUG_SEVERITY_NOTIFICATION` via `glDebugMessageControl()` avoids
    maintaining a vendor-specific parser altogether.

---

## Unified Icon & Keycap Shortcut Rendering in Tooltips (`ui` / `res/icons`)

If plain-text shortcut badges in tooltips (`ui_tooltip_set_cmd()` in
[`src/ui/ui_tooltip.c`](../src/ui/ui_tooltip.c)) feel visually inconsistent with the
status bar's iconized hints
([`src/chrome/status/hints.c`](../src/chrome/status/hints.c)) or we want bespoke key
icons for every keyboard letter and mouse action across tooltips, hints, and menus:

- **Mechanism**: Promote the structured hint token model (`chrome_hint_tok` in
  [`src/chrome/cmd_db.h`](../src/chrome/cmd_db.h) /
  [`src/chrome/status/hints.c`](../src/chrome/status/hints.c)) into a shared `ui`
  helper (e.g. `ui_hint_tok` / `ui_shortcut_to_toks()` + `ui_hint_measure()` /
  `ui_hint_render()`) used by both the status bar and
  [`src/ui/ui_tooltip.c`](../src/ui/ui_tooltip.c) (including `ui_tooltip_set_cmd()`
  and arbitrary `{<icon>}` tooltip hints). Add dedicated keycap icons for `A`–`Z`,
  `0`–`9`, modifiers (`Ctrl`/`Alt`/`Shift`), and punctuation/navigation keys to
  [`res/icons/manifest.toml`](../res/icons/manifest.toml) (`make icons`) so every
  shortcut renders uniformly with icon glyphs instead of mixed monospace text.
- **Caveats to account for**:
  - **Atlas budget vs. procedural keycaps**: Adding 40–60 individual
    letter/digit/symbol SVGs to [`res/icons/atlas.webp`](../res/icons/atlas.webp)
    increases atlas area and binary size (`res/res.md` constraints) compared to
    drawing a shared rounded keycap box (`render_rect()`) around crisp SDF/mono font
    glyphs while reserving atlas icons for non-text symbols (`mouse_*`, `key_enter`,
    `key_shift`, `key_space`, `key_arrows`). Re-check atlas dimensions before baking
    full A–Z glyphs.
  - **Dynamic user remappings & punctuation**: `ui_tooltip_set_cmd()` reads live
    `ui_cmd_shortcut()` bindings from `~/.locus/locus.cfg`, which can bind any
    printable ASCII key (`;`, `[`, `]`, `/`, `F1`–`F12`), so `ui_shortcut_to_toks()`
    still needs a clean text-keycap fallback for any key without a dedicated icon.
  - **Tooltip layout & wrapping**: [`src/ui/ui_tooltip.c`](../src/ui/ui_tooltip.c)
    currently measures plain text height/width; mixing inline keycap/icon rows with
    multi-line description text requires explicit inline measurement and vertical
    baseline alignment at `1x` and `2x` DPI.

---

## User-Configurable UI Scaling (`engine` / `ui` / `ux`)

If the compact drafting-table chrome (`38px` rail, `24px` status bar, `26px` rows,
small typography) proves too small for high-resolution displays or visually impaired
users who need a larger UI scale (`100%` / `125%` / `150%` / `200%`) persisted in
`~/.locus/locus.cfg`:

- **Mechanism**: Two viable approaches—prefer the first unless per-widget
  proportional overrides are needed:
  1. **Virtual UI scale multiplier in
     [`src/engine/engine.c`](../src/engine/engine.c) (lowest churn)**: Compose a
     user `ui_scale` preference on top of the OS HiDPI content scale in
     `engine_apply_metrics()`—dividing logical `engine_area()` and pointer input
     coordinates (`src/engine/events.c`) by `ui_scale` while multiplying
     `engine_scale()` by `ui_scale`. Because FreeType raster/SDF fonts
     ([`src/engine/fonts.c`](../src/engine/fonts.c)), HiDPI icon buckets
     (`icon_bucket_for()` in [`src/engine/icons.c`](../src/engine/icons.c)), and the
     GL quad/clip projection already consume `engine_scale()`, every panel, widget,
     and hardcoded logical constant scales crisply without rewriting per-view pixel
     metrics.
  2. **Scaled runtime tokens in `ui_st`
     ([`src/ui/ui_style.h`](../src/ui/ui_style.h))**: Replace compile-time
     `constexpr unit` metrics (`ui_row_h`, `ui_rail_w`, `ui_status_h`, `ui_gap_*`,
     `ui_pad_*`, font sizes, and per-view widths) with `ui_scale`-multiplied runtime
     fields and trigger a full layout rebuild when changed.
- **Caveats to account for**:
  - **Keep map canvas at native resolution**: Under Approach 1,
    [`src/editor/render.c`](../src/editor/render.c) and `render_target` offscreen
    passes (level blur, lighting) must size FBOs from physical framebuffer pixels
    (not logical UI units) so zooming the UI does not blur or downscale the map
    viewport.
  - **Fractional scales (`1.25×` / `1.5×`) & pixel snapping**: Integer `unit`
    (`int32_t`) rects and `1px` borders can shimmer or show uneven stroke widths at
    non-integer combined scales unless borders snap to physical pixels and font
    metrics stay consistent with `engine_scale()`.
  - **Icon atlas bucket ceiling & layout overflow**: Scaling `2×` on a `2×` HiDPI
    monitor yields `4×` physical pixels (exceeding the current `16/24/32/48` px
    buckets in [`res/icons/manifest.toml`](../res/icons/manifest.toml) and
    potentially needing an extra bucket or SDF icons), and large scales on smaller
    windows (`1280×800`) shrink logical `engine_area()` enough that modals
    (`New Map`, `Preferences`) and docked drawers must clamp cleanly without
    clipping controls.

---

## Incremental Area Circle Brush Sweep (`geom` / `editor`)

If very long, single-stroke cave drags (`> 500–1000` raw samples) show noticeable
frame drops during live preview in
[`area_canvas_update_brush_drag()`](../src/editor/tools/area_canvas.c) despite spine
RDP simplification and preview throttling:

- **Mechanism**: Cache an un-roughened swept `struct poly` on `struct area_tool`
  alongside a pending tail buffer of recent spine points. Instead of re-sweeping the
  entire stroke from scratch on every drag update via `poly_sweep_disk()`
  ([`src/geom/poly_sweep.c`](../src/geom/poly_sweep.c)), simplify and binary-tree
  union small batches of new capsules (e.g., every ~16 segments) into the cached
  `swept` polygon, and only run `poly_roughen()` + RDP on the preview (or preview
  the un-roughened sweep live and run `poly_roughen()` + final clean rebuild on
  release).
- **Caveats to account for**:
  - **Fast-drag capsules vs. single circles**: Mouse jumps larger than `radius`
    between frames still require sweeping a capsule from `prev_pt` to `cur_pt` (not
    a single circle at `cur_pt`) to avoid scalloped gaps or disconnected islands.
  - **`bool_grid` re-quantization & local isolation**: Because `poly_bool()`
    ([`src/geom/bool.c`](../src/geom/bool.c)) quantizes both inputs onto a
    combined-bbox `bool_grid` and sweeps all edges, uniting one capsule per frame
    into a growing polygon re-quantizes the entire stroke repeatedly
    (`O(k² log k)`). Either batch merges in mini-trees (bounding re-quantization
    depth) or add bbox-filtered local union in `geom/bool` that only sweeps
    rings/edges intersecting the new capsule's bbox.
  - **Mid-drag parameter edits & WYSIWYG parity**: Changing `Radius` (`Wheel`),
    `Roughness` (`Shift+Wheel`), or smooth mode (`S`) mid-drag must invalidate the
    cached `swept` polygon (or trigger a full clean `poly_sweep_disk()` rebuild on
    mouse release) so live preview and committed cave geometry stay bit-exact.

---

## Unattended Overnight Performance Optimization Loop (`bench` / `.agents/skills`)

If manual/agent-guided optimization passes in Stage 2 (`Perf`) leave a long tail
of incremental shader, cache, or geometry tuning where unattended multi-round
experimentation would pay off:

- **Mechanism**: Add a workspace skill (`.agents/skills/perf-loop/SKILL.md`) and
  driver script (`scripts/perf-loop.py`) analogous to
  [`afl-fuzz`](../.agents/skills/afl-fuzz/SKILL.md) that runs `make bench` +
  `perf` flamegraphs, proposes scoped optimizations on top hotspots, validates
  statistically significant wins via interleaved `make bench-compare` plus
  `make check`, `make visual`, and `make oracle-deep-fuzz`, and logs accepted
  deltas into `.bench/history.jsonl`.
- **Caveats to account for**:
  - **Metric gaming & fidelity drift**: Automated loops can overfit synthetic
    benchmarks or silently trade visual quality for speed unless strictly gated
    by `make visual`, `make oracle-deep-fuzz`, and real-map (`--map`) checks.
  - **Noise & false positives**: On turbo/powersave desktops, minor (<3%) wins
    can be thermal noise; enforce interleaved A/B Mann-Whitney significance plus
    a minimum effect-size threshold before accepting candidate patches.

---

## Background-Thread / Shared-GL-Context Idle-Time Rendering (`engine` / `editor`)

If single-threaded progressive tile baking (`render_light_cache`) still causes
perceptible main-thread UI stalls during heavy cold-map pans, massive
multi-level switches, or software-GL (`llvmpipe`) lighting bakes:

- **Mechanism**: Create a secondary hidden GLFW/EGL OpenGL 4.5 context sharing
  texture/buffer namespaces with the main context
  ([`src/engine/window.c`](../src/engine/window.c),
  [`src/engine/headless.c`](../src/engine/headless.c)) on a dedicated render
  worker thread ([`src/engine/threads.h`](../src/engine/threads.h)). Snapshot
  immutable scene/lighting tile jobs from the main thread during idle windows,
  bake `GL_RGBA16F` tiles and offscreen below-level blur targets on the worker
  context, insert a `glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0)`, and publish
  completed layer handles back to the main thread via a lock-free ring +
  `engine_redraw()` swap.
- **Caveats to account for**:
  - **Driver shared-context fragility**: Some Linux OpenGL drivers serialize
    shared-context command queues internally or exhibit stalls/races on FBO
    container objects (FBOs and VAOs are *not* shared across GL contexts—only
    textures and buffers are).
  - **Immutable scene snapshotting**: `struct map` and `assets_db` are
    main-thread-owned; background height/albedo rendering requires either an
    immutable draw-list snapshot or retaining asset textures pinned until the
    worker fence signals, adding significant lifecycle complexity.

---

## GPU Compute-Shader Lighting & Tiled Wall-Binning Pipeline (`engine` / `res/shaders`)

If extreme battlemaps (`> 500` analytic walls, `> 100` overlapping local lights,
or 4K HiDPI viewports) saturate fragment-shader loops in
[`light_accum.frag`](../res/shaders/light_accum.frag) even with BVH culling and
world-space static tile caching:

- **Mechanism**: Replace fragment-driven light/wall loops with OpenGL 4.5
  compute shaders (`GL_COMPUTE_SHADER`, `16×16` workgroups in
  [`src/engine/light_gl.c`](../src/engine/light_gl.c)): pass 1 bins walls and
  local lights into per-workgroup shared memory (`shared uint wg_walls[...]`),
  and pass 2 evaluates ambient, sun, and all overlapping local lights in a
  single workgroup pass writing directly to `image2D` (`rgba16f`) with zero
  overdraw or additive-blend bandwidth.
- **Caveats to account for**:
  - **Oracle & shader duplication**: Maintaining parity with
    [`test/engine/light_oracle.c`](../test/engine/light_oracle.c) and existing
    soft-penumbra / cookie / stained-glass semantics requires sharing GLSL math
    modules or retiring the fragment path cleanly.
  - **Software GL (`llvmpipe`) behavior**: Compute workgroup barriers and
    `shared` memory patterns benchmark differently on `llvmpipe` than on discrete
    GPUs and must be verified on both `make bench` and `make bench-sw`.

---

## Compressed GPU Texture Cache (`BC7` / `S3TC` / `ASTC`) (`assets` / `engine`)

If massive multi-pack maps with hundreds of unique 2K–4K floor, roof, and prop
textures still exceed live VRAM budgets on 2–4 GiB GPUs even with tier-scaled
`canvas_max_px` and pure byte-budgeted LRU eviction:

- **Mechanism**: Encode decoded canvas textures into block-compressed GPU formats
  (`GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM` / BC7 on desktop GL 4.5, with BC3/DXT5
  fallback) on [`src/assets/cache.c`](../src/assets/cache.c) worker threads (and
  optionally persist pre-compressed blocks alongside `.webp` thumbnails in the
  sharded disk cache), uploading via `glCompressedTextureSubImage2D()` in
  [`src/engine/textures.c`](../src/engine/textures.c) to cut canvas asset VRAM
  usage by ~4× (`1 B/px` vs. `4 B/px`).
- **Caveats to account for**:
  - **Encode latency & quality on thin alpha**: Fast CPU BC7 encoders still add
    per-texture encode cost on cold loads and can introduce block artifacts on
    crisp 1-px linework, alpha-cutout shadows (`alpha_cut`), or red-channel
    recolorable sprites (`quad_tex.frag`), requiring careful opt-out for
    recolorable assets and keeping uncompressed native decode for offscreen
    export.
  - **Mipmap generation**: Hardware `glGenerateTextureMipmap()` does not run on
    compressed internal formats; CPU workers must box-downscale and compress
    every mip level explicitly.


