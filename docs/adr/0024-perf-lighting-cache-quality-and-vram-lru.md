# ADR-0024: Tiled Lighting Cache, Quality Tiers, Interaction Draft Mode & VRAM LRU

| Field | Value |
| :--- | :--- |
| **Date** | 2026-12-29 |
| **Status** | Accepted |
| **Modules** | `src/utils/`, `src/geom/`, `src/map/`, `src/io/`, `src/engine/`, `src/assets/`, `src/session/`, `src/ui/`, `src/chrome/`, `src/panels/`, `src/editor/`, `res/shaders/`, `scripts/`, `algos/` |
| **Refines** | [ADR-0002](0002-gpu-2d-lighting.md), [ADR-0006](0006-assets-database-and-packs.md), [ADR-0020](0020-level-lighting-cookies-presets-and-gizmo.md), [ADR-0022](0022-terrain-brush-and-area-brush.md), [ADR-0023](0023-bench-and-perf-hud.md) |

## Context

Stage 1 (`Bench`, [ADR-0023](0023-bench-and-perf-hud.md)) exposed concrete
bottlenecks across Locus's live lighting pipeline, constrained GPUs / software
OpenGL (`llvmpipe`), asset VRAM management, and standalone CPU subsystems:

- **Lighting & live canvas**: `pan_lit` (`5.9–13.7 ms`) and `zoom_lit`
  (`6.2–13.0 ms`) rebake the entire viewport lighting on every frame;
  `light_drag` (`5.6–13.6 ms`, `dirty=0x30`) defeats `dyn_light_id` isolation
  because `session_topic_lights` unconditionally dirties `rt->dirty.env`;
  `portal_toggle` and `shadow_h == 0` brush strokes dirty all lighting domains;
  `assets_drawer_scroll_search` (`25.4 ms`) spends 95.7% in two full GPU
  lighting rebakes triggered by `db->gen++` on keystroke UI-profile saves;
  `light_heights_250` (`327.5 ms` iGPU) orphans buffers and saves/restores GL
  state per object; `light_denoise` consumes 55–63% of dynamic light frames on
  iGPU/`llvmpipe`; and `blur_below_pan` spends `4.8–6.1 ms` re-blurring on pan.
- **Constrained hardware & software GL**: A binary `Full`/`Half` lightmap scale
  toggle cannot keep 2-CU iGPUs or `llvmpipe` responsive without manual tuning,
  while naive closed-loop live FPS adaptation risks oscillation ("when is it
  safe to upgrade quality without hitching again?").
- **VRAM LRU footgun**: Hardcoded `512 MiB` default canvas budget, arbitrary
  item-count caps (`512` thumbs / `2048` canvas), and hard refusal
  (`canvas_frame.blocked`) starve large maps on 16 GiB GPUs and freeze on-screen
  assets at 128 px thumbnails once the working set exceeds budget.
- **CPU outliers**: Per-drag `select_tree_sync()` + `font_measure()` and
  full-level `map_validate()` (`O(N^2)` BVH leaf check), `.locus` 4096 px brush
  macro-tile VP8L encoding (`322.6 ms`), `assets/query_fuzzy_50k` (`116.8 ms`),
  `map/brush_dab_smooth` (`18.1 ms`), `geom/bvh_build_10k` (`11.0 ms`), and
  `geom/vis_poly_512_walls` (`11.3 ms`).

## Decision

1. **Lossless lighting, shader, culling & GL streaming wins first**:
   - Guard `rt->dirty.env` with `map_light_env_eq()` and `render_light_set_env()`
     with `light_env_eq()` (+ `roof_gen`), restoring `dyn_light_id` isolation.
   - Replace coarse `scene_topics` invalidation with a fine-grained
     `session_light_edit` ledger (`albedo`, `walls`, `heights`, `roof`,
     `lights`, `env`, `global` + world `bbox` and `max_h`), decouple
     `assets_db->gen` from UI profile edits, deduplicate sub-DIP mouse moves,
     bump `tex_gen` on LRU evictions, and retain `rt->albedo` when clean.
   - Add BVH culling to `editor_render_entities()` and `light_cull.c`, `16×16`
     AO wall binning, per-entity mesh cache generations, 8-way 1-px brush chunk
     `border_sig[8]`, single-pass wall/joint evaluation + `GL_RG8` `(min, max)`
     roof mip leaping + 2×2 max-mip object raymarch pre-checks in
     `light_accum.frag`, LUT/mip-skipped/scissored `light_denoise.frag`,
     cursor-append ring buffer streaming (`render_stream_buf`), and batched
     Pass 1 height stamping under one `light_gl_save()` scope.
2. **World-space tiled static lightmap (`GL_TEXTURE_2D_ARRAY`) + overscan
   below-level blur**:
   - Store static lighting in a `GL_RGBA16F` `GL_TEXTURE_2D_ARRAY` pool
     (`272×272` = `256` inner + `8 px` gutter, `128` layers dGPU / `48` layers
     constrained). Because `8 >= R_denoise + 1 = 5` and world-grid
     `u_noise_offset` aligns IGN phases across adjacent gutters, tiles stitch
     seamlessly after bilateral denoise and composite in one batched draw call.
   - Quantize tile density into dyadic power-of-2 zoom-LOD buckets with `±0.15`
     octave hysteresis and multi-LOD parent/child fallbacks.
   - Invalidate only resident tiles intersecting each edit's 3D shadow-reach
     bbox or infinite-wall directional sun corridor; composite `dyn_light_id`
     separately using stationary cached heights and scissored bilateral denoise.
   - Time-slice multi-tile bakes on slow frames (`8 ms` CPU / `10 ms` GPU-EMA
     budget, `engine_redraw()` continuation; `budget == 0` stays synchronous for
     deterministic tests) and cache `blur_below` in a `1.5×` overscan
     world-anchored RT.
   - Offscreen export (`editor_render_level_image()`) remains strictly untiled
     at `1.0x` oracle quality on the shared pipeline.
3. **Conservative `Lighting Quality` profiles & zero-oscillation interaction
   Draft mode**:
   - Replace `Lightmap Scale` with `Lighting Quality` (`Auto` / `High` /
     `Medium` / `Low`) and `Draft While Editing` (`Auto` / `On` / `Off`),
     migrating legacy `(light-scale ...)` configs seamlessly.
   - Classify hardware once in `src/engine/perf_hw.c`: Software GL -> `Low`
     (`0.25x`, hard walls, 1-ray objs, no denoise, `24` steps, `1024` max px),
     integrated/UMA or `<= 1 GiB` dedicated VRAM -> `Medium` (`0.5x`, soft
     walls, 1-ray objs, no denoise, `32` steps, `2048` max px), discrete GPU ->
     `High` (`1.0x`, level shadow settings, `64` steps, `4096` max px). No tier
     ever drops visible lighting features (WYSIWYG invariant).
   - Interaction-scoped Draft mode engages sticky during an active gesture only
     when `Draft = On` or (`Draft = Auto` and gesture frames exceed `16.6 ms`
     for 2 frames or `33.3 ms` once), and always settles cleanly to full target
     quality `200 ms` after input stops via `engine_wake_pending()` — zero
     mid-gesture oscillation.
   - Display resolved `Auto (...)` labels inline in Preferences and `F3` HUD.
4. **VRAM-aware pure byte-budgeted LRU & full-res export scope**:
   - Replace the hardcoded `512 MiB` budget and arbitrary item-count caps with
     an `Auto` budget derived from true VRAM / system RAM (`256..4096 MiB`,
     64-MiB aligned, plus manual MiB override) and pure byte eviction across
     `canvas`, `thumbs` (`32..128 MiB`), and `previews` (`32 MiB`).
   - Delete `canvas_frame.blocked`; protect active working-set textures via
     two-phase frame-generation LRU trimming (evicting only stale off-screen
     textures) and emit a one-time status-bar notice if live textures exceed
     budget.
   - Tag LRU nodes with `full_res` and wrap offscreen export in
     `assets_export_scope(db)` so export reuses matching `full_res` live
     textures and synchronously decodes capped/cold assets into an ephemeral
     export LRU freed on scope exit.
5. **Standalone CPU outliers & persistent documentation**:
   - Fix `select_tree` (`m->tree_gen` + `O(1)` `ui_tree_intrinsic()`),
     `map_validate` (`O(1)` bijection + SWAR `count_nz` + targeted coalesced
     drag validation), `.locus` brush serialization (`512×512` writer buckets +
     VP8L preset `1` + chunk-block scatter + bulk BVH), `assets/query.c`
     (36-bit bitmask prefilter + per-query tag/pack tables + 64-bit prefix sort
     key), `map/brush_dab_smooth` (separable `[1,4,6,4,1]` + `r2` gating),
     `geom/bvh` (min-heap best-first SAH + exact-median `bvh_build_bulk()`),
     and `geom/vis` (Shewchuk `double` forward-error filters ahead of
     `_Float128` + localized `+u_min` check).
   - Document optimization algorithms in
     [algos/lighting_cache.html](../../algos/lighting_cache.html) and sibling
     `algos/` pages, and record per-checkpoint benchmark deltas in
     [`docs/perf_log.md`](../perf_log.md).

## Rejected Alternatives

- **Closed-loop continuous FPS adaptation**: Stepping quality down on slow
  frames and up on fast frames risks feedback oscillation when a lowered tier
  appears fast; interaction-scoped Draft mode solves upgrade timing cleanly
  because idle settle is always safe.
- **2D paged atlas or individual textures for tiled lightmaps**: 2D atlases
  risk cross-slot bilinear bleed and force large page allocations; individual
  textures explode draw/bind counts. `GL_TEXTURE_2D_ARRAY` gives direct FBO
  layer rendering, hardware per-layer clamp, and 1-draw compositing.
- **Background-thread / shared-GL-context rendering, compute-shader lighting,
  and BC7/ASTC GPU texture compression**: Too invasive for this stage; parked
  in [`docs/ideas.md`](../ideas.md) with explicit triggers and caveats.

## Consequences

- **Module DAG preserved**: `map` and `session` remain free of `engine`/`ui`
  dependencies; `engine/perf_hw.c`, `engine/light_cache*.c`,
  `assets/cache_disk.c`, `editor/light_quality.c`, `editor/render_light_tiles.c`,
  and `editor/render_blur.c` keep every `.c` file under ~700 lines.
- **Backward compatibility**: `.locus` v1 wire format and `assets.idx` v1
  remain unchanged; legacy `(light-scale ...)` preferences migrate cleanly.
- **Benchmark discipline**: Every checkpoint logs verified A/B deltas across
  dGPU, `Cows.locus`, iGPU, `llvmpipe`, and CPU suites into
  [`docs/perf_log.md`](../perf_log.md) while keeping `make check`,
  `make visual`, and `make oracle-deep-fuzz` green.
