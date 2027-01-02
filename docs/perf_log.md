# Stage 2 (`Perf`) — Optimization Benchmark Log

Chronological ledger of Stage 2 (`Perf`,
[ADR-0024](adr/0024-perf-lighting-cache-quality-and-vram-lru.md)) benchmark
impacts across five hardware/workload tiers: discrete GPU synthetic (`dGPU`),
real-map `Cows` (`map`), integrated GPU (`iGPU`), software OpenGL (`llvmpipe`),
and CPU micro-benchmarks.

## Environment & Protocol

- **CPU**: AMD Ryzen 9 7900X (12C/24T), Linux `7.3.9-arch1-1`. CPU-only suites
  pinned to core `0`; GPU suites (`engine`, `editor`) unpinned so Mesa/driver
  and `llvmpipe` threads scale across cores.
- **Discrete GPU (`dGPU`)**: AMD Radeon RX 7800 XT (`/dev/dri/renderD128`).
- **Integrated GPU (`iGPU`)**: AMD Radeon Graphics 2-CU Raphael
  (`/dev/dri/renderD129`).
- **Software OpenGL (`llvmpipe`)**: Mesa `llvmpipe` (`LLVM 23.1.7`, 256-bit).
- **Statistics**: Medians, 95% bootstrap median-ratio CIs, and Mann–Whitney U
  `p`-values (`* p < 0.05`, `** p < 0.01`) generated via
  `python3 scripts/bench.py compare --md` (`n = 25` dGPU/iGPU/CPU, `n = 5`
  `llvmpipe`). Frozen Stage 1 baselines live in `.bench/baseline-*.json`.

---

## Frozen Stage 1 (`Bench`) Baseline (`master` @ `a371265`)

### Tier 1 — dGPU Synthetic & Tier 3/4 Hardware Matrix

| Suite / Case | dGPU (ms) | iGPU (ms) | `llvmpipe` (ms) | Baseline Dirty | Dominant Bottleneck (dGPU / iGPU) |
| :--- | ---: | ---: | ---: | :---: | :--- |
| `engine_gpu/light_dyn_1` | 0.581 | 10.993 | 28.368 | `DN` | `light_denoise` (`6.74 ms` iGPU, `16.70 ms` SW) |
| `engine_gpu/light_dyn_5` | 1.329 | 29.756 | 49.927 | `DN` | `light_accum` (`22.51 ms` iGPU) |
| `engine_gpu/light_static_50l_500w` | 16.156 | 259.967 | 299.217 | `SN` | `light_accum` (`252.3 ms` iGPU) |
| `engine_gpu/light_heights_250` | 14.934 | 328.190 | 417.117 | `MASN` | `light_accum` + per-stamp GL state (`266` draws) |
| `engine_gpu/render_quads_10k` | 0.690 | 3.553 | 23.502 | `-` | `canvas_flush` |
| `medium_cows/pan_lit` | 12.286 | 291.847 | 405.850 | `WHMAS` | Full viewport light rebake every pan frame |
| `medium_cows/pan_unlit` | 0.312 | 1.862 | 9.407 | `-` | `canvas_flush` (`127` draws) |
| `medium_cows/zoom_lit` | 12.978 | 313.824 | 524.286 | `WHMAS` | Full viewport rebake + RT realloc every zoom |
| `medium_cows/light_drag` | 12.003 | 290.616 | 364.005 | `SD` | `rt->dirty.env` defeats `dyn_light_id` |
| `medium_cows/sun_drag` | 10.549 | 235.290 | 388.786 | `S` | `light_accum` (`32×128` roof/sun loops) |
| `medium_cows/portal_toggle` | 12.724 | 298.005 | 415.051 | `WHMAS` | Unnecessarily dirties `H` heights + meshes |
| `medium_cows/object_move` | 12.695 | 299.796 | 420.163 | `WHMAS` | Full-level rebake + full mesh cache wipe |
| `medium_cows/static_hover_lit` | 0.390 | 2.192 | 10.821 | `-` | Redundant albedo re-render (`128` draws) |
| `medium_cows/cold_light_and_export` | 30.615 | 686.730 | 957.949 | `WHMAS` | Full `light_accum` + export |
| `medium_cows/brush_and_area_bool` | 27.312 | 631.373 | 909.853 | `WHMAS` | Two `0x1f` rebakes + neighbor halo uploads |
| `medium_cows/blur_below_pan` | 4.758 | 80.555 | 134.197 | `WHMASB` | Re-renders & blurs below-level every pan |
| `large_dungeon/pan_lit` | 13.522 | 267.695 | 374.465 | `WHMAS` | Full viewport rebake + `1374` draws |
| `large_dungeon/pan_unlit` | 1.026 | 2.695 | 13.768 | `-` | Unculled `768` draws |
| `large_dungeon/zoom_lit` | 12.942 | 280.944 | 474.683 | `WHMAS` | Full viewport rebake + RT realloc |
| `large_dungeon/light_drag` | 13.556 | 242.218 | 307.291 | `SD` | Static rebake + `map_validate` + `select_tree` |
| `large_dungeon/sun_drag` | 12.889 | 273.955 | 329.050 | `S` | `light_accum` |
| `large_dungeon/portal_toggle` | 14.710 | 265.107 | 373.300 | `WHMAS` | Unnecessarily dirties `H` heights + meshes |
| `large_dungeon/object_move` | 14.762 | 264.818 | 381.269 | `WHMAS` | Full rebake + mesh wipe + `map_validate` |
| `large_dungeon/static_hover_lit` | 1.064 | 2.626 | 14.070 | `-` | Redundant albedo (`769` draws) |
| `large_dungeon/cold_light_and_export` | 35.992 | 687.572 | 930.706 | `WHMAS` | Full `light_accum` + export |
| `large_dungeon/brush_and_area_bool` | 29.151 | 528.305 | 749.635 | `WHMAS` | Two `0x1f` rebakes (`2754` draws) |
| `ui_drawer/assets_drawer_scroll_search` | 25.400 | 601.249 | 849.914 | `WHMAS` | `db->gen++` triggers two full GPU light rebakes |

### Tier 2 — Real Map `Cows` (`debug/debug_2026-12-29_12-03-43.txt`, dGPU)

| Case | Median (ms) | CPU (ms) | GPU (ms) | Draws | Dirty | Top Stage |
| :--- | ---: | ---: | ---: | ---: | :---: | :--- |
| `map/pan_lit` | 12.082 | 0.29 | 5.13 | 95 | `WHMAS` | `light_accum 4.61ms` |
| `map/pan_unlit` | 0.343 | 0.10 | 0.12 | 70 | `-` | `canvas_flush 0.12ms` |
| `map/zoom_lit` | 11.611 | 0.53 | 5.21 | 94 | `WHMAS` | `light_accum 4.67ms` |
| `map/light_drag` | 11.676 | 0.27 | 4.64 | 79 | `SD` | `light_accum 4.50ms` |
| `map/sun_drag` | 4.498 | 0.22 | 3.63 | 75 | `S` | `light_accum 3.51ms` |
| `map/portal_toggle` | 12.129 | 0.49 | 5.05 | 96 | `WHMAS` | `light_accum 4.52ms` |
| `map/object_move` | 12.126 | 0.49 | 5.01 | 98 | `WHMAS` | `light_accum 4.47ms` |
| `map/static_hover_lit` | 0.479 | 0.15 | 0.14 | 72 | `-` | `canvas_flush 0.09ms` |
| `map/cold_light_and_export` | 20.953 | 0.40 | 4.99 | 96 | `WHMAS` | `light_accum 4.45ms` |
| `map/brush_and_area_bool` | 19.584 | 1.14 | 9.96 | 196 | `WHMAS` | `light_accum 8.89ms` |

### Tier 5 — CPU Outliers (Pinned Core 0)

| Suite / Case | Median (ms) | Notes |
| :--- | ---: | :--- |
| `io/locus_save_load_mem` | 322.603 | `4096×4096` brush macro-tile + VP8L preset 6 |
| `assets/query_fuzzy_50k` | 116.834 | 3M+ redundant tag/pack scans, no bitmask prefilter |
| `map/brush_dab_paint_noise` | 33.211 | Unfiltered `geom_noise_fbm2` + `libm floor/hypot` |
| `map/brush_dab_smooth` | 18.143 | Non-separable 25-tap `gauss5x5` + `hypot`/`lround` |
| `geom/vis_poly_512_walls` | 11.304 | Unfiltered soft-`_Float128` + redundant 2nd node pass |
| `geom/bvh_build_10k` | 11.004 | Push-blind LIFO DFS in `bvh_best_sibling()` |

---

## Checkpoint Ledger

### CP-1 — Lossless Dirty-Flag, Hover, Drag-CPU & Asset-Gen Fixes

- **Changes**: `light_env_eq` + `roof_gen` guard restoring `dyn_light_id`
  isolation; granular `session_light_edit` domain delta (`portal_toggle` drops
  `H`, `shadow_h == 0` brushes drop lighting, upper-level edits skip
  `blur_below`); `assets_db->gen` decoupled from UI profile saves + 500 ms
  debounced `assets.cfg`; sub-DIP mouse dedup + `tex_gen` eviction bump +
  retained `rt->albedo`; `m->tree_gen` + lazy `select_tree_sync()` + `O(1)`
  `ui_tree_intrinsic()`; `O(1)` `map_validate` bijection + SWAR `count_nz` +
  targeted coalesced drag validation; per-entity mesh cache generations; 8-way
  1-px brush `border_sig[8]`.
- **Gates**: `make -j16 TEST="engine map assets session ui editor panels" check`
  (unit + ASan/UBSan + Valgrind + `-fanalyzer` + style + mutation checks) green.
- **Note**: CP-1 dGPU run executed under `powersave` governor (baseline was
  `performance`), so unchanged full-rebake cases show higher wall-clock medians
  while dirty masks, draws, and targeted cases reflect true algorithmic deltas.

| Case | Tier | Base | CP-1 | Delta | 95% Ratio CI | p-val | Dirty (A->B) | Top Stage (A->B) |
| :--- | :---: | ---: | ---: | ---: | :---: | ---: | :---: | :--- |
| `medium_cows/light_drag` | dGPU | 12.003 ms | 593.85 us | **-95.1%** | [0.048, 0.053] | 0.0000** | `SD` -> `D` | light_accum 11.40ms -> 0.30ms |
| `large_dungeon/light_drag` | dGPU | 13.556 ms | 566.81 us | **-95.8%** | [0.040, 0.055] | 0.0000** | `SD` -> `D` | light_accum 11.57ms -> 0.15ms |
| `map/light_drag` (`Cows`) | map | 11.676 ms | 356.09 us | **-97.0%** | [0.029, 0.068] | 0.0000** | `SD` -> `D` | light_accum 4.50ms -> canvas 0.08ms |
| `ui_drawer/assets_drawer_scroll_search` | dGPU | 25.400 ms | 684.61 us | **-97.3%** | [0.025, 0.029] | 0.0000** | `WHMAS` -> `-` | light_accum 22.75ms -> canvas 0.30ms |
| `large_dungeon/static_hover_lit` | dGPU | 1.064 ms | 236.95 us | **-77.7%** | [0.216, 0.227] | 0.0000** | `-` | albedo 0.39ms -> canvas 0.07ms (`769->62` draws) |
| `medium_cows/static_hover_lit` | dGPU | 390.34 us | 226.72 us | **-41.9%** | [0.567, 0.606] | 0.0000** | `-` | albedo 0.08ms -> canvas 0.08ms (`128->62` draws) |
| `map/static_hover_lit` (`Cows`) | map | 479.42 us | 257.31 us | **-46.3%** | [0.481, 0.557] | 0.0000** | `-` | canvas 0.09ms -> 0.10ms |
| `map/brush_and_area_bool` (`Cows`) | map | 19.584 ms | 13.389 ms | **-31.6%** | [0.587, 0.820] | 0.0001** | `WHMAS` | light_accum 8.89ms -> 5.87ms |
| `large_dungeon/brush_and_area_bool` | dGPU | 29.151 ms | 28.638 ms | -1.8% | [0.965, 0.990] | 0.0000** | `WHMAS` -> `HMAS` | light_accum 22.75ms -> 11.85ms |
| `medium_cows/portal_toggle` | dGPU | 12.724 ms | 19.695 ms | +54.8%* | [1.519, 2.074] | 0.0000** | `WHMAS` -> `WAS` | Dropped `H` heights & `148` draws (`215->66`) |
| `large_dungeon/portal_toggle` | dGPU | 14.710 ms | 19.572 ms | +33.1%* | [1.309, 1.344] | 0.0000** | `WHMAS` -> `WAS` | Dropped `H` heights & `1309` draws (`1375->66`) |
| `map/portal_toggle` (`Cows`) | map | 12.129 ms | 11.408 ms | -5.9% | [0.412, 1.907] | 0.0012** | `WHMAS` -> `WAS` | Dropped `H` heights |
| `map/object_move` (`Cows`) | map | 12.126 ms | 11.344 ms | -6.4% | [0.468, 1.949] | 0.0104* | `WHMAS` -> `HMAS` | Dropped `W` walls |

### CP-2 — Spatial Culling, Hot Shader Loops & GL Streaming

- **Changes**: BVH visibility culling + `O(1)` hosted-portal bucketing in
  `editor/render_{entities,areas}.c`; `16×16` uniform wall grid in
  `engine/light_cull.c` + upstream finite-wall sun AABB culling + `16×16` AO
  wall binning (`light_ao.frag`); `GL_RG8` `(min, max)` roof mip pyramid
  (`light_roof_mip.frag`) + solar/transit leaping, 2×2 max-mip object raymarch
  pre-check, `u_height_vp` shifts, hoisted `inv_v_tex0`, golden-angle rotation,
  and scoped `eval_walls_soft()` (preventing VGPR spills on iGPU) in
  `light_accum.frag`; uniform spatial LUT, integer `texelFetch`, empty-mip skip,
  and scissored dynamic-light denoise in `light_denoise.frag`; ring-append
  `render_stream_buf` (`render_flush.c`), batched 32 B Pass 1 heights, and
  single-scope `light_gl_save()`.
- **Gates**: `make shaders` (19 GLSL 450 shaders), `make -j16 TEST="engine editor" check`,
  and `make -j16 oracle-deep` (all 6 deep raytracer parity suites) green.

| Case | Tier | Base | CP-2 | Delta | 95% Ratio CI | p-val | Dirty (A->B) | Top Stage (A->B) |
| :--- | :---: | ---: | ---: | ---: | :---: | ---: | :---: | :--- |
| `engine_gpu/light_heights_250` | dGPU | 14.934 ms | 10.916 ms | **-26.9%** | [0.724, 0.737] | 0.0000** | `MASN` | `266 -> 17` draws; light_accum 13.45 -> 10.35ms |
| `engine_gpu/light_static_50l_500w` | dGPU | 16.156 ms | 13.486 ms | **-16.5%** | [0.791, 0.855] | 0.0000** | `SN` | light_accum 15.71 -> 13.07ms |
| `large_dungeon/portal_toggle` | dGPU | 14.710 ms | 8.454 ms | **-42.5%** | [0.566, 0.604] | 0.0000** | `WHMAS` -> `WAS` | light_accum 11.38 -> 8.19ms |
| `large_dungeon/sun_drag` | dGPU | 12.889 ms | 8.575 ms | **-33.5%** | [0.641, 0.713] | 0.0000** | `S` | light_accum 10.83 -> 8.34ms |
| `large_dungeon/brush_and_area_bool` | dGPU | 29.151 ms | 19.915 ms | **-31.7%** | [0.676, 0.703] | 0.0000** | `WHMAS` -> `HMAS` | light_accum 22.75 -> 16.13ms |
| `large_dungeon/pan_lit` | dGPU | 13.522 ms | 10.456 ms | **-22.7%** | [0.730, 0.876] | 0.0000** | `WHMAS` | light_accum 10.92 -> 8.83ms |
| `map/pan_lit` (`Cows`) | map | 12.082 ms | 5.947 ms | **-50.8%** | [0.461, 1.127] | 0.0117* | `WHMAS` | `5.95 ms` before tiled lightmaps |
| `map/portal_toggle` (`Cows`) | map | 12.129 ms | 5.363 ms | **-55.8%** | [0.413, 0.912] | 0.0000** | `WHMAS` -> `WAS` | Dropped `H` heights |
| `map/brush_and_area_bool` (`Cows`) | map | 19.584 ms | 9.062 ms | **-53.7%** | [0.438, 0.492] | 0.0000** | `WHMAS` | light_accum 8.89 -> 5.79ms |
| `engine_gpu/light_dyn_1` | iGPU | 10.993 ms | 3.968 ms | **-63.9%** | [0.327, 0.408] | 0.0000** | `DN` | light_denoise 6.74ms -> light_accum 3.06ms |
| `engine_gpu/light_heights_250` | iGPU | 328.190 ms | 222.429 ms | **-32.2%** | [0.677, 0.679] | 0.0000** | `MASN` | light_accum 300.5 -> 214.5ms |
| `engine_gpu/light_static_50l_500w` | iGPU | 259.967 ms | 207.131 ms | **-20.3%** | [0.796, 0.799] | 0.0000** | `SN` | light_accum 252.3 -> 202.2ms |
| `large_dungeon/pan_lit` | iGPU | 267.695 ms | 183.255 ms | **-31.5%** | [0.670, 0.699] | 0.0000** | `WHMAS` | light_accum 240.1 -> 172.8ms |
| `large_dungeon/sun_drag` | iGPU | 273.955 ms | 187.970 ms | **-31.4%** | [0.674, 0.702] | 0.0000** | `S` | light_accum 264.9 -> 185.3ms |
| `medium_cows/light_drag` | iGPU | 290.616 ms | 6.724 ms | **-97.7%** | [0.023, 0.023] | 0.0000** | `SD` -> `D` | light_accum 287.5 -> 4.58ms |
| `large_dungeon/light_drag` | iGPU | 242.218 ms | 2.412 ms | **-99.0%** | [0.010, 0.010] | 0.0000** | `SD` -> `D` | light_accum 237.5 -> canvas 1.16ms |
| `ui_drawer/assets_drawer_scroll_search` | iGPU | 601.249 ms | 5.495 ms | **-99.1%** | [0.009, 0.009] | 0.0000** | `WHMAS` -> `-` | light_accum 574.6 -> canvas 4.85ms |

### CP-3 — World-Space Tiled Static Lightmap, Progressive Time-Slicing & Overscan Below-Level Blur

- **Changes**: `render_light_cache` (`GL_TEXTURE_2D_ARRAY` `272×272` = `256 + 8`
  gutter, `u_noise_offset` IGN phase alignment, `render_cmd_light_tiles` 1-draw
  composite via `light_composite_tiles.frag`, dyadic Po2 zoom-LOD hysteresis &
  4-tier multi-LOD fallback, 3D regional shadow-reach + ray-corridor
  invalidation, stationary-height `dyn.rl` overlay, union-bbox `batch.rl` baker
  preserving cached heights/AO/walls across `sun_drag`, and GPU-EMA progressive
  time-slicing) in `engine/light_cache{,_gl}.c` and `editor/render_light_{heights,tiles}.c`;
  `1.5×` overscan world-anchored below-level blur in `editor/render_blur.c`;
  raised `perf_gpu_queries_cap` to `1024` with graceful saturation; kept
  offscreen `editor_render_level_image()` strictly untiled at `1.0x` oracle
  quality.
- **Gates**: `make shaders`, `./scripts/check-docs.py`,
  `python3 scripts/check-style.py --changed`, `make -j16 TEST="engine session editor" check`,
  `make -j16 oracle-deep`, and `editor_render_export_parity` all green.

| Case | Tier | Base | CP-3 | Delta | 95% Ratio CI | p-val | Dirty (A->B) | Top Stage (A->B) |
| :--- | :---: | ---: | ---: | ---: | :---: | ---: | :---: | :--- |
| `medium_cows/pan_lit` | dGPU | 12.286 ms | 393.40 us | **-96.8%** | [0.030, 0.036] | 0.0000** | `WHMAS` | light_accum 11.15ms -> canvas 0.10ms |
| `medium_cows/zoom_lit` | dGPU | 12.978 ms | 371.96 us | **-97.1%** | [0.027, 0.033] | 0.0000** | `WHMAS` | light_accum 11.21ms -> 0.36ms |
| `medium_cows/blur_below_pan` | dGPU | 4.758 ms | 328.25 us | **-93.1%** | [0.064, 0.075] | 0.0000** | `WHMASB` -> `WAS` | blur_below 4.12ms -> canvas 0.10ms |
| `medium_cows/object_move` | dGPU | 12.695 ms | 6.923 ms | **-45.5%** | [0.534, 0.558] | 0.0000** | `WHMAS` -> `MAS` | light_accum 11.43 -> 5.26ms |
| `large_dungeon/pan_lit` | dGPU | 13.522 ms | 1.055 ms | **-92.2%** | [0.076, 0.081] | 0.0000** | `WHMAS` -> `-` | light_accum 10.92ms -> albedo 0.42ms |
| `large_dungeon/zoom_lit` | dGPU | 12.942 ms | 1.091 ms | **-91.6%** | [0.080, 0.089] | 0.0000** | `WHMAS` | light_accum 9.71ms -> albedo 0.49ms |
| `large_dungeon/portal_toggle` | dGPU | 14.710 ms | 3.724 ms | **-74.7%** | [0.246, 0.262] | 0.0000** | `WHMAS` -> `WMAS` | light_accum 11.38 -> 2.24ms |
| `large_dungeon/object_move` | dGPU | 14.762 ms | 5.076 ms | **-65.6%** | [0.335, 0.354] | 0.0000** | `WHMAS` -> `MAS` | light_accum 11.34 -> 2.93ms |
| `map/pan_lit` (`Cows`) | map | 12.082 ms | 469.06 us | **-96.1%** | [0.037, 0.083] | 0.0000** | `WHMAS` -> `WMAS` | light_accum 4.61ms -> canvas 0.14ms |
| `map/zoom_lit` (`Cows`) | map | 11.611 ms | 458.32 us | **-96.1%** | [0.036, 0.067] | 0.0000** | `WHMAS` -> `WMAS` | light_accum 4.67ms -> 0.31ms |
| `map/object_move` (`Cows`) | map | 12.126 ms | 5.873 ms | **-51.6%** | [0.454, 1.012] | 0.0007** | `WHMAS` -> `MAS` | Regional tiles |
| `map/portal_toggle` (`Cows`) | map | 12.129 ms | 6.281 ms | **-48.2%** | [0.484, 1.079] | 0.0153* | `WHMAS` -> `WAS` | Regional tiles |
| `medium_cows/pan_lit` | iGPU | 291.847 ms | 2.396 ms | **-99.2%** | [0.008, 0.008] | 0.0000** | `WHMAS` -> `-` | `122×` faster (`278.9ms -> 1.46ms`) |
| `medium_cows/zoom_lit` | iGPU | 313.824 ms | 2.700 ms | **-99.1%** | [0.007, 0.012] | 0.0000** | `WHMAS` -> `WMAS` | `116×` faster |
| `medium_cows/blur_below_pan` | iGPU | 80.555 ms | 1.718 ms | **-97.9%** | [0.021, 0.022] | 0.0000** | `WHMASB` -> `-` | `47×` faster (`77.45ms -> 1.37ms`) |
| `large_dungeon/pan_lit` | iGPU | 267.695 ms | 2.823 ms | **-98.9%** | [0.010, 0.011] | 0.0000** | `WHMAS` -> `-` | `95×` faster |
| `large_dungeon/zoom_lit` | iGPU | 280.944 ms | 3.420 ms | **-98.8%** | [0.010, 0.017] | 0.0000** | `WHMAS` -> `WMAS` | `82×` faster |
| `large_dungeon/portal_toggle` | iGPU | 265.107 ms | 31.335 ms | **-88.2%** | [0.117, 0.120] | 0.0000** | `WHMAS` -> `WMAS` | Regional tiles |
| `large_dungeon/object_move` | iGPU | 264.818 ms | 55.970 ms | **-78.9%** | [0.210, 0.212] | 0.0000** | `WHMAS` -> `MAS` | Regional tiles |

### CP-4 — `Lighting Quality` Profiles, Conservative GPU Auto-Detect & Interaction-Scoped Draft Mode

- **Changes**: Replaced `light_scale` with `map_light_quality`
  (`auto`/`high`/`medium`/`low`) and `map_draft_mode` (`auto`/`on`/`off`) +
  legacy `(light-scale ...)` migration (`map/preset{,_cfg}.c`); added
  conservative Linux GPU classifier `engine/perf_hw.c` (`Auto` -> `High` RX 7800
  XT, `Medium` 2-CU Raphael iGPU, `Low` `llvmpipe`); added zero-oscillation
  sticky interaction-scoped Draft state machine (`editor/light_quality.c`,
  `200 ms` idle settle via `engine_wake_pending()`, `chrome_set_draft_settler`
  for deterministic headless shots); updated `Preferences -> General` (inline
  resolved `Auto (...)` labels), `F3` Performance HUD, and `F12` dump.
- **Gates**: `./scripts/check-docs.py`, `python3 scripts/check-style.py --changed`,
  `make -j16 TEST="engine map session chrome panels editor" check`, DAG
  isolation (`map.o`/`session.o`), and 4 mutation checks all green.

| Case | Tier | Base | CP-4 | Delta | 95% Ratio CI | p-val | Dirty (A->B) | Notes |
| :--- | :---: | ---: | ---: | ---: | :---: | ---: | :---: | :--- |
| `medium_cows/pan_lit` | iGPU | 291.847 ms | 2.329 ms | **-99.2%** | [0.008, 0.008] | 0.0000** | `WHMAS` -> `-` | `Auto -> Medium (0.5x)`, `125×` |
| `medium_cows/light_drag` | iGPU | 290.616 ms | 2.216 ms | **-99.2%** | [0.007, 0.008] | 0.0000** | `SD` -> `D` | `131×` faster |
| `medium_cows/sun_drag` | iGPU | 235.290 ms | 45.889 ms | **-80.5%** | [0.185, 0.205] | 0.0000** | `S` | Down from `492 ms` in CP-3 (`10.7×`) |
| `medium_cows/portal_toggle` | iGPU | 298.005 ms | 39.538 ms | **-86.7%** | [0.132, 0.133] | 0.0000** | `WHMAS` -> `WAS` | `7.5×` faster |
| `medium_cows/object_move` | iGPU | 299.796 ms | 27.068 ms | **-91.0%** | [0.090, 0.091] | 0.0000** | `WHMAS` -> `MAS` | `11.1×` faster |
| `medium_cows/brush_and_area_bool` | iGPU | 631.373 ms | 112.875 ms | **-82.1%** | [0.178, 0.179] | 0.0000** | `WHMAS` -> `MAS` | Down from `1085 ms` in CP-3 |
| `large_dungeon/pan_lit` | iGPU | 267.695 ms | 2.851 ms | **-98.9%** | [0.010, 0.011] | 0.0000** | `WHMAS` -> `-` | `94×` faster |
| `large_dungeon/light_drag` | iGPU | 242.218 ms | 1.762 ms | **-99.3%** | [0.007, 0.008] | 0.0000** | `SD` -> `D` | `137×` faster |
| `large_dungeon/sun_drag` | iGPU | 273.955 ms | 67.528 ms | **-75.4%** | [0.242, 0.251] | 0.0000** | `S` | `4.1×` faster |
| `large_dungeon/portal_toggle` | iGPU | 265.107 ms | 19.637 ms | **-92.6%** | [0.074, 0.075] | 0.0000** | `WHMAS` -> `WMAS` | `13.5×` faster |
| `large_dungeon/object_move` | iGPU | 264.818 ms | 22.293 ms | **-91.6%** | [0.083, 0.086] | 0.0000** | `WHMAS` -> `MAS` | `11.9×` faster |
| `medium_cows/pan_lit` | `llvmpipe` | 405.850 ms | 9.059 ms | **-97.8%** | [0.021, 0.024] | 0.0122* | `WHMAS` -> `-` | `Auto -> Low (0.25x)`, `45×` (`110 FPS`) |
| `medium_cows/zoom_lit` | `llvmpipe` | 524.286 ms | 10.026 ms | **-98.1%** | [0.018, 0.021] | 0.0122* | `WHMAS` -> `-` | `52×` (`100 FPS`) |
| `medium_cows/light_drag` | `llvmpipe` | 364.005 ms | 7.151 ms | **-98.0%** | [0.019, 0.020] | 0.0122* | `SD` -> `D` | `51×` (`140 FPS`) |
| `medium_cows/blur_below_pan` | `llvmpipe` | 134.197 ms | 7.910 ms | **-94.1%** | [0.052, 0.064] | 0.0122* | `WHMASB` -> `-` | `17×` (`126 FPS`) |
| `medium_cows/portal_toggle` | `llvmpipe` | 415.051 ms | 14.874 ms | **-96.4%** | [0.035, 0.037] | 0.0122* | `WHMAS` -> `WAS` | `28×` (`67 FPS`) |
| `medium_cows/sun_drag` | `llvmpipe` | 388.786 ms | 19.219 ms | **-95.1%** | [0.047, 0.051] | 0.0122* | `S` | `20×` (`52 FPS`) |
| `medium_cows/brush_and_area_bool` | `llvmpipe` | 909.853 ms | 68.210 ms | **-92.5%** | [0.074, 0.078] | 0.0122* | `WHMAS` -> `MAS` | `13×` faster |
| `large_dungeon/pan_lit` | `llvmpipe` | 374.465 ms | 11.347 ms | **-97.0%** | [0.029, 0.032] | 0.0122* | `WHMAS` -> `-` | `33×` (`88 FPS`) |
| `large_dungeon/zoom_lit` | `llvmpipe` | 474.683 ms | 12.210 ms | **-97.4%** | [0.025, 0.030] | 0.0122* | `WHMAS` -> `-` | `39×` (`82 FPS`) |
| `large_dungeon/light_drag` | `llvmpipe` | 307.291 ms | 6.615 ms | **-97.8%** | [0.020, 0.023] | 0.0122* | `SD` -> `D` | `46×` (`151 FPS`) |
| `ui_drawer/assets_drawer_scroll_search` | `llvmpipe` | 849.914 ms | 20.547 ms | **-97.6%** | [0.023, 0.025] | 0.0122* | `WHMAS` -> `-` | `41×` faster |

### CP-5 — VRAM-Aware Byte-Budgeted LRU & Full-Res Export Scope

- **Changes**: Replaced hardcoded `512 MiB` canvas default, arbitrary count caps
  (`512` thumbs / `8` previews / `2048` canvas), and `canvas_frame.blocked`
  refusal with `Auto` VRAM-aware byte budgets (`[256..4096]` MiB, `(gpu-cache-mb
  auto)` in `locus.cfg`) across `canvas`, `thumbs` (`32..128 MiB`), and
  `previews` (`32 MiB`); split `assets/cache_{disk,lru,policy}.c`; implemented
  two-phase frame-generation soft working-set protection (`frame_end()` evicts
  stale off-screen textures while never refusing/evicting active-frame textures)
  + one-time status-bar `st_warn` after 2 over-budget frames; added tier-scaled
  `canvas_max_px` (`4096`/`2048`/`1024`) with selective `full_res` eviction and
  depth-counted synchronous `assets_export_scope(db)` for full-res export; added
  `Auto (<N> MiB)` toggle in Preferences and live `LRU` / `MaxTex` telemetry in
  `F3` HUD & `F12` dumps.
- **Gates**: `./scripts/check-docs.py`, `python3 scripts/check-style.py --changed`,
  `python3 scripts/check-smells.py --changed`,
  `make -j16 TEST="map assets session chrome panels editor" check`, DAG
  isolation (`session.o`), and 4 mutation checks all green.

### CP-6 — Standalone CPU Outliers (`utils`, `geom`, `map`, `io`, `assets`)

- **Changes**: Min-heap best-first SAH + `bvh_reserve()` / exact-median
  `bvh_build_bulk()` (`geom/bvh.{h,c}`); Shewchuk `double` forward-error
  predicates ahead of `_Float128`, cached `ev.half`, snap-gated `+u_min`
  re-noding, and packed `active[]` (`geom/vis_{prep,node,sweep}.c`); separable
  `[1,4,6,4,1]` Gaussian smooth, uniform-chunk/circle-AABB skip, `r2` band
  gating, and branchless `geom_fast_floor_i64()` (`map/brush_paint.c`,
  `geom/util.c`); `image_opts.lossless_level` (VP8L preset `1`), `512×512`
  brush writer buckets + aligned `64×64` zero-skip scatter, `op_by_seq` hash
  table, and `bvh_build_bulk()` (`utils/image.{h,c}`, `io/sexpr/brush.c`,
  `io/locus/read_map.c`); `str_contains_ci` first-char guard, catalog
  `search_meta` 36-bit bitmask + `max_word_len` prefilter, per-query interned
  tag/pack score tables, dominance short-circuit, and 64-bit prefix `sort_key`
  (`utils/str.c`, `assets/index.{h,c}`, `assets/query.c`).
- **Gates**: `./scripts/check-docs.py`, `python3 scripts/check-style.py --changed`,
  `make -j16 TEST="utils geom map io assets" check`, `fuzz-san FUZZ_ITERS=200`
  (+ `400`-iter `bvh_fuzz` & `vis_fuzz`), and 6 mutation checks all green.

| Case | Tier | Base | CP-6 | Delta | 95% Ratio CI | p-val | Notes |
| :--- | :---: | ---: | ---: | ---: | :---: | ---: | :--- |
| `map/brush_dab_smooth` | CPU | 18.143 ms | 3.244 ms | **-82.1%** | [0.178, 0.179] | 0.0000** | `5.6×` faster (separable + uniform skip) |
| `assets/query_fuzzy_50k` | CPU | 116.834 ms | 27.742 ms | **-76.3%** | [0.237, 0.239] | 0.0000** | `4.2×` faster (`+1.88 ms` one-time open) |
| `geom/vis_poly_512_walls` | CPU | 11.304 ms | 3.040 ms | **-73.1%** | [0.268, 0.270] | 0.0000** | `3.7×` faster (exact `_Float128` fallback) |
| `io/locus_save_load_mem` | CPU | 322.603 ms | 114.610 ms | **-64.5%** | [0.352, 0.358] | 0.0000** | `2.8×` faster (`512×512` + VP8L preset 1) |
| `map/brush_dab_paint_noise` | CPU | 33.211 ms | 20.409 ms | **-38.5%** | [0.613, 0.616] | 0.0000** | `r2` noise gating + fast floor |
| `geom/bvh_build_10k` | CPU | 11.004 ms | 8.349 ms | **-24.1%** | [0.757, 0.762] | 0.0000** | Best-first min-heap SAH (`-22.5%` churn) |

---

## Cumulative Stage 2 (`Perf`) Summary Matrix

End-to-end comparison from frozen Stage 1 (`Bench`) baselines (`master` @
`a371265`) through Stage 2 (`Perf`) completion across all five hardware and
workload tiers (with full `1.0x` oracle export parity and zero dropped visible
lighting features):

### Interactive Editor & Real-Map Speedups

| Workload | dGPU Base -> Final | `Cows` Base -> Final | 2-CU iGPU Base -> Final | `llvmpipe` Base -> Final |
| :--- | :---: | :---: | :---: | :---: |
| `medium_cows/pan_lit` | `12.29 -> 0.39 ms` (**-96.8%**, `31×`) | `12.08 -> 0.47 ms` (**-96.1%**, `26×`) | `291.8 -> 2.33 ms` (**-99.2%**, `125×`) | `405.9 -> 9.06 ms` (**-97.8%**, `45×`) |
| `medium_cows/zoom_lit` | `12.98 -> 0.37 ms` (**-97.1%**, `35×`) | `11.61 -> 0.46 ms` (**-96.1%**, `25×`) | `313.8 -> 2.60 ms` (**-99.2%**, `121×`) | `524.3 -> 10.03 ms` (**-98.1%**, `52×`) |
| `medium_cows/light_drag` | `12.00 -> 0.63 ms` (**-94.7%**, `19×`) | `11.68 -> 0.50 ms` (**-95.7%**, `23×`) | `290.6 -> 2.22 ms` (**-99.2%**, `131×`) | `364.0 -> 7.15 ms` (**-98.0%**, `51×`) |
| `medium_cows/blur_below_pan` | `4.76 -> 0.33 ms` (**-93.1%**, `14×`) | — | `80.6 -> 1.62 ms` (**-98.0%**, `50×`) | `134.2 -> 7.91 ms` (**-94.1%**, `17×`) |
| `medium_cows/portal_toggle` | `12.72 -> 11.76 ms` (-7.6%) | `12.13 -> 6.28 ms` (**-48.2%**) | `298.0 -> 39.54 ms` (**-86.7%**, `7.5×`) | `415.1 -> 14.87 ms` (**-96.4%**, `28×`) |
| `medium_cows/object_move` | `12.70 -> 6.92 ms` (**-45.5%**) | `12.13 -> 5.87 ms` (**-51.6%**) | `299.8 -> 27.07 ms` (**-91.0%**, `11×`) | `420.2 -> 36.14 ms` (**-91.4%**, `12×`) |
| `medium_cows/sun_drag` | `10.55 -> 19.78 ms`* | `4.50 -> 8.32 ms`* | `235.3 -> 45.89 ms` (**-80.5%**, `5.1×`) | `388.8 -> 19.22 ms` (**-95.1%**, `20×`) |
| `large_dungeon/pan_lit` | `13.52 -> 1.06 ms` (**-92.2%**, `13×`) | — | `267.7 -> 2.85 ms` (**-98.9%**, `94×`) | `374.5 -> 11.35 ms` (**-97.0%**, `33×`) |
| `large_dungeon/zoom_lit` | `12.94 -> 1.09 ms` (**-91.6%**, `12×`) | — | `280.9 -> 2.96 ms` (**-98.9%**, `95×`) | `474.7 -> 12.21 ms` (**-97.4%**, `39×`) |
| `large_dungeon/light_drag` | `13.56 -> 0.64 ms` (**-95.3%**, `21×`) | — | `242.2 -> 1.76 ms` (**-99.3%**, `137×`) | `307.3 -> 6.62 ms` (**-97.8%**, `46×`) |
| `large_dungeon/portal_toggle` | `14.71 -> 3.72 ms` (**-74.7%**, `4.0×`) | — | `265.1 -> 19.64 ms` (**-92.6%**, `14×`) | `373.3 -> 31.66 ms` (**-91.5%**, `12×`) |
| `large_dungeon/object_move` | `14.76 -> 5.08 ms` (**-65.6%**, `2.9×`) | — | `264.8 -> 22.29 ms` (**-91.6%**, `12×`) | `381.3 -> 38.06 ms` (**-90.0%**, `10×`) |
| `large_dungeon/static_hover_lit` | `1.06 -> 0.26 ms` (**-75.1%**, `4.0×`) | `0.48 -> 0.35 ms` (**-26.9%**) | `2.63 -> 1.46 ms` (**-44.4%**) | `14.07 -> 5.05 ms` (**-64.1%**, `2.8×`) |
| `ui_drawer/assets_drawer_scroll_search` | `25.40 -> 0.76 ms` (**-97.0%**, `33×`) | — | `601.2 -> 5.84 ms` (**-99.0%**, `103×`) | `849.9 -> 20.55 ms` (**-97.6%**, `41×`) |

*\*At `High (1.0x)` zoom-fit (`~48 ppc`), dyadic tile LOD `k = 0` (`64 ppc`)
supersamples `~2.0×–3.1×` more static pixels than the viewport during full-screen
`sun_drag`, while interactive `Draft While Editing` engages `0.5x` on slow
gestures (`> 16.6 ms`) and settles crisp on `200 ms` idle.*

### Standalone CPU & Isolated GPU Speedups

| Benchmark | Tier | Base | Final | Delta | Speedup |
| :--- | :---: | ---: | ---: | ---: | :---: |
| `engine_gpu/light_dyn_1` | iGPU | 10.993 ms | 3.968 ms | **-63.9%** | `2.8×` |
| `engine_gpu/light_heights_250` | iGPU | 328.190 ms | 222.429 ms | **-32.2%** | `1.5×` |
| `engine_gpu/light_heights_250` | dGPU | 14.934 ms | 10.916 ms | **-26.9%** | `1.4×` |
| `map/brush_dab_smooth` | CPU | 18.143 ms | 3.244 ms | **-82.1%** | `5.6×` |
| `assets/query_fuzzy_50k` | CPU | 116.834 ms | 27.742 ms | **-76.3%** | `4.2×` |
| `geom/vis_poly_512_walls` | CPU | 11.304 ms | 3.040 ms | **-73.1%** | `3.7×` |
| `io/locus_save_load_mem` | CPU | 322.603 ms | 114.610 ms | **-64.5%** | `2.8×` |
| `map/brush_dab_paint_noise` | CPU | 33.211 ms | 20.409 ms | **-38.5%** | `1.6×` |
| `geom/bvh_build_10k` | CPU | 11.004 ms | 8.349 ms | **-24.1%** | `1.3×` |
