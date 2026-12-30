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

*(Appended after each `[neon]` checkpoint CP-1 .. CP-7.)*
