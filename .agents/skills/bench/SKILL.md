---
name: bench
description: Authors and runs Locus CPU/GPU benchmarks (`bench/<mod>.c`), discrete/iGPU/software-GL comparisons (`make bench*`), and FIFO-gated Linux `perf` / Inferno flamegraphs (both batch `bench-flame`/`bench-stat` and live `build/locus` `Ctrl+Shift+F3` profiling). Use when adding or modifying benchmarks, comparing A/B performance, profiling slow frames or live editing sessions, or tuning `.bench/` tooling.
---

# Benchmarking & Profiling (`bench/`)

Workflow and invariants for Locus's top-level benchmark suites (`bench/*.c`),
statistical runner (`scripts/bench.py`), and Linux `perf` / Inferno profiling
driver (`scripts/bench-perf.py`).

## Suite Layout & Authoring Rules

1. **One suite per module (`bench/<mod>.c`)**: Keep suites 1-to-1 with
   `src/<mod>` (`utils`, `geom`, `map`, `io`, `assets`, `ui`, `engine`,
   `editor`). Never bundle unrelated modules into combined files. Register new
   suites in `BENCH` (`Makefile`) and `DEFAULT_SUITES` (`scripts/bench.py`).
2. **Always use `bench_loop` (`bench/bench.{h,c}`)**: Never hand-roll warmup
   loops, `sys_now()` pairs, or `perf` FIFO toggles inside individual cases.
   Use:
   ```c
   locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
   while (bench_loop_next(&lp)) {
       // ... timed workload ...
       bench_loop_pause(&lp);   // optional: untimed per-iteration reset/teardown
       // ... reset mutable state ...
   }
   ```
   - `bench_loop_next` / `bench_loop_pause` wrap `bench_now()` compiler memory
     barriers inline with zero harness overhead inside `[t0, t1]`, handle
     warmup/GPU flush/VRAM/stage capture, and automatically support
     `--min-time <secs>` for flamegraph sampling.
   - Feed live outputs into `bench_sink_u64()` / `bench_sink_f64()` /
     `bench_sink_ptr()` so GCC `-O3` cannot DCE the timed work.
3. **Immutable seed state across iterations**: Never mutate persistent fixture
   state across timed steps (e.g., saturating a brush chunk or exhausting a
   scene across iterations). Build an immutable seed once before the loop and
   clone/reset it inside `bench_loop_pause(&lp)`.
4. **Explicit `needs_map` flag**: Set `.needs_map = true` on `struct bench_case`
   only for cases that require `--map <path>`.
5. **Style & sanitizer parity**: `bench/` is checked by `make style-check`,
   `make smells`, `make analyze`, and `make san` (`build/san/bench/*`).

## Running Benchmarks & Hardware Tiers

- **Three hardware tiers** (baselines stored separately in
  `.bench/latest[-<tier>].json` and `.bench/history[-<tier>].jsonl`; `--filter`
  and `--map` never overwrite tier baselines):
  ```sh
  make bench                      # Full CPU + discrete GPU (25 iters, bootstrap CIs)
  make bench-quick                # Fast iteration pass (~10s)
  make bench-igpu                 # engine + editor on integrated GPU (--gpu integrated)
  make bench-sw                   # engine + editor on Mesa llvmpipe (--gpu software)
  make bench-map MAP=<path>       # Real .locus map or F12 debug dump (.bench/latest-map.json)
  make bench-compare BENCH_ARGS="--a-json <A> --b-json <B>"   # or --a <dirA> --b <dirB>
  make bench-trend                # Grouped history + sparklines (--gpu integrated|software)
  ```
- **CPU pinning rule**: CPU-only suites default to `taskset -c 0` for low
  jitter; GPU suites (`GPU_SUITES = {"engine", "editor"}`) MUST stay **unpinned**
  so Mesa/driver and `llvmpipe` software rasterizer threads scale across cores
  (pinning `llvmpipe` to 1 core degrades software GL by ~10×).
- **Power profile**: `scripts/bench.py` and `scripts/bench-perf.py` auto-hold
  `powerprofilesctl launch -p performance` root-free when
  `power-profiles-daemon` is active (override with `--no-perf-profile`).

## Linux `perf`, Inferno Flamegraphs & Live Profiling

- **Batch benchmark profiling** (FIFO-gated via
  `-D -1 --control=fifo:<ctl>,<ack>` so setup/warmup/teardown are excluded):
  ```sh
  make bench-stat CASE=<case>                              # Two un-multiplexed :u passes (IPC, branch/L1D/LLC/dTLB)
  make bench-flame CASE=<case>                             # 4000 Hz, --min-time 3.0 -> .bench/flames/latest/flamegraph.svg
  make bench-flame CASE=<case> PERF_ARGS="--min-time 10"   # Denser capture for GPU-bound cases (<1ms CPU/frame)
  make bench-flame-diff PERF_ARGS="--a <old> --b <new>"    # Differential Inferno SVG
  make bench-annotate PERF_ARGS="--sym <func>"             # Defaults to .bench/flames/latest/perf.data
  ```
- **Live `build/locus` profiling** (hotkey-gated by default: press
  `Ctrl+Shift+F3` or the Perf HUD Record button to start/stop `perf` +
  GPU/stage telemetry around just the slow interaction):
  ```sh
  make bench-flame-live                                    # Hotkey-gated perf record + telemetry.json summary
  make bench-stat-live                                     # Hotkey-gated perf stat (--group core|cache|all)
  make bench-flame-live PERF_ARGS="-- path/to/map.locus"   # Forward map/args to build/locus
  make bench-flame-live PERF_ARGS="--pid <pid> --duration 10"  # Attach to running locus
  make bench-live-report FILE=.bench/live/live_*.json      # Inspect standalone Ctrl+Shift+F3 capture
  ```
- **Pitfalls to preserve in `scripts/bench-perf.py`**:
  - Always set `DEBUGINFOD_URLS=""` for `perf record`/`script`/`annotate` by
    default (opt-in `--debuginfod`) so Arch Linux's
    `/etc/profile.d/debuginfod.sh` does not silently stall downloading 300+ MB
    of Mesa/LLVM debuginfo.
  - Clamp `--freq` to `/proc/sys/kernel/perf_event_max_sample_rate` and warn
    when `< 500` samples are captured.
  - Keep `.bench/` auto-pruning active (20 flame runs, `perf.data` kept for
    newest 3 unless `--keep-data`, 20 `perf/` & `live/` files, atomic `latest`
    symlink) and use `make bench-clean` (`PERF_ARGS="--all"` for full wipe).

## CLI Output Standards (`scripts/bench*.py`)

When extending benchmark or profiling reports:
- Group rows under bold cyan `[group]` headers in module order, with dim
  aligned column headers, dynamic `Case` widths, and a footer legend.
- Flag noisy measurements visibly (`!` for `CV > 10%`; amber/red for relative
  95% CI width `> 15%` / `> 30%`; amber for multiplexed `< 99.9%` `perf`
  counters).
