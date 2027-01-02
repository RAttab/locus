---
name: afl-fuzz
description: Builds and runs coverage-guided AFL++ fuzzing campaigns and multi-round fuzz-fix loops against Locus's persistent-mode test harnesses, triages crashes and hangs under ASan/UBSan/Valgrind, and captures regression cases. Use when running AFL++ campaigns or fuzz-fix loops, inspecting fuzz coverage/stats, or debugging AFL++ forkserver timeouts and crashes.
---

# AFL++ Fuzzing

Run coverage-guided AFL++ campaigns (`afl-gcc-fast` + ASan + UBSan) against Locus's
persistent-mode fuzz cases (`build/afl/test/<mod>`).

## Prerequisites & Setup

1. **Check `core_pattern`** (required by AFL++ once per reboot):
   ```sh
   cat /proc/sys/kernel/core_pattern
   ```
   Must be `core` (not a `|...` crash handler pipe). If not, have the user run:
   ```sh
   make afl-setup   # runs: sudo sysctl -w kernel.core_pattern=core
   ```
2. **List available fuzz cases**:
   ```sh
   make fuzz-list
   ```
3. **Build instrumented binaries**
   (`build/afl/test/{utils,geom,map,assets,session,ui,chrome,panels,editor,engine}`):
   ```sh
   make afl-build                 # all TEST modules
   make TEST=<mod> afl-build      # single module (e.g. engine)
   ```
   Never rebuild `build/afl/test/<mod>` while another `afl-fuzz` campaign is
   actively executing that same binary.

## Running Campaigns

`Makefile` wires `AFL_SKIP_CPUFREQ=1`, `LIBGL_ALWAYS_SOFTWARE=1` +
`LP_NUM_THREADS=1` (forcing single-threaded Mesa `llvmpipe` instead of
`/dev/dri/renderD*` hardware DRM or multi-threaded software rasterizer contention on
pinned cores), `ASAN_OPTIONS=abort_on_error=1:symbolize=0:detect_leaks=0`,
`UBSAN_OPTIONS=abort_on_error=1:halt_on_error=1`, per-case `-t` timeouts via
`AFL_TIMEOUT` (fixed `3000` for `chrome_fuzz` so AFL++ does not auto-shrink below
slow multi-step `llvmpipe` inputs, `1000+` for `render_fuzz`, `500+` for
`script_fuzz`/`image_fuzz`, `100+` default), seed copy from `test/corpus/<case>/`
(falling back to deterministic 1/16/64/256-byte seeds), and output to
`build/afl/out/<case>/default/`.

- **Single time-boxed run** (`AFL_NO_UI=1` suppresses TUI escape noise; `-V <secs>`
  sets duration; `-b <cpu>` pins a core; override `-t` with `AFL_TIMEOUT=<ms>[+]` or
  `AFL_ARGS="-t ..."` — prefer `-t ...` inside `AFL_ARGS` rather than passing
  `AFL_TIMEOUT` as an env var):
  ```sh
  AFL_NO_UI=1 make afl-<mod> CASE=<case> AFL_ARGS="-V 600 -b 20"
  AFL_NO_UI=1 make afl-chrome CASE=chrome_fuzz AFL_ARGS="-V 600 -t 3000 -b 0"
  ```
- **Parallel campaigns across disjoint cases (preferred — single wakeup)**: Build
  once via `make afl-build`, then run one consolidated command via
  `scripts/afl-round.py` (or `make afl-round AFL_ROUND_ARGS="..."`). It pins
  each worker to a distinct CPU core (`-b`), prepares seeds via
  `scripts/afl-seeds.sh`, optionally runs `scripts/oracle-fuzz.py` (`--oracle`),
  waits for **all** workers to exit cleanly, and prints one summary table plus
  exact `san-<mod>` replay commands—avoiding staggered multi-task wakeups:
  ```sh
  ./scripts/afl-round.py --duration 1800 \
      --case engine:render_fuzz:2 --case utils:color_fuzz --oracle
  ./scripts/afl-round.py --duration 1800 --all --resume --oracle
  ./scripts/afl-round.py --duration 600 --mods engine,geom --dry-run
  ./scripts/afl-round.py --check-only --all
  ```
- **Resuming or restarting after a >25 min run**: AFL++ protects existing sessions
  >25 min from accidental overwrite. Pass `--resume` to `scripts/afl-round.py`
  (or `AFL_AUTORESUME=1` for direct `make afl-<mod>`) to resume from
  `build/afl/out/<case>`, or `--fresh` / `rm -rf build/afl/out/<case>` to start
  fresh.

## Harness Pitfalls & Rules

- **Multi-threaded drivers (EGL / OpenGL / Mesa)**: Call `test_fuzz_open()`
  (`__AFL_INIT()`) **before** `engine_init_headless()` or spawning worker threads.
  Forking the AFL++ forkserver after Mesa/EGL creates driver threads deadlocks
  forked children and triggers immediate `1000 ms` dry-run timeouts (see
  `t_chrome_fuzz` in `test/chrome/chrome_test.c`).
- **Persistent-loop bounded state**: Persistent mode runs `__AFL_LOOP(10000)` per
  child. Reset or bound cumulative caches inside the loop (e.g., reset the FreeType
  glyph atlas shelf when half full in `t_render_fuzz`) so fixed arenas never exhaust
  mid-campaign.
- **Filesystem temp dirs**: Open `test_tmp_dir_open()` lazily inside
  `while (test_fuzz_next(&fz))` when `!dir.ok` so each persistent child owns and
  cleans up its own directory.
- **Populated UI fixtures**: Seed interactive/UI fuzzers with realistic non-empty
  backing data (e.g., lazily built synthetic asset packs + `mmap` `assets.idx`,
  populated map/layers) restored cheaply per iteration so AFL++ exercises real
  rendering, selection, and mutation paths instead of empty-state early returns.
- **Deterministic per-input work**: Never gate work on persistent-loop `fz.iter`
  (e.g., `(fz.iter % 4) == 0`) in AFL/input mode—different runs of the same input
  during calibration will hit different code paths and tank AFL++ stability. Guard
  PRNG-only extras like `engine_capture()` with `fz.mode == test_fuzz_mode_prng`.
- **Seeds**: Add structured seed files under `test/corpus/<case>/` for parsers or
  binary decoders so AFL++ starts with valid syntax coverage (checked-in corpora
  exist for `b64_fuzz`, `fs_fuzz`, `image_fuzz`, `json_fuzz`, `config_fuzz`,
  `token_fuzz`, `map_cfg_fuzz`, `io_prefab_fuzz`, `assets_pck_fuzz`,
  `assets_idx_fuzz`, and `script_fuzz`).

## Collecting Stats & Triaging Crashes

1. **Read campaign summary**:
   ```sh
   grep -E '^(execs_done|execs_per_sec|corpus_count|saved_crashes|saved_hangs|bitmap_cvg|cycles_done)' \
       build/afl/out/<case>/default/fuzzer_stats
   ```
2. **Check for findings**:
   ```sh
   ls -la build/afl/out/<case>/default/crashes/ build/afl/out/<case>/default/hangs/
   ```
3. **Replay any crash/hang** with full `[FAIL]` diagnostics and symbolized stack traces:
   ```sh
   make TEST_ARGS="-x <case> --input build/afl/out/<case>/default/crashes/<id>" san-<mod>
   make TEST_ARGS="-x <case> --input build/afl/out/<case>/default/crashes/<id>" valgrind-<mod>
   ```
4. **Minimize a large reproducer** (optional, using file replay `--input @@`):
   ```sh
   afl-tmin -i <crash_file> -o /tmp/min_crash -- build/afl/test/<mod> -x <case> --input @@
   ```
5. **Fix & lock in**: Fix the root cause, add a minimal deterministic regression
   case (or corpus seed in `test/corpus/<case>/`), verify the regression fails on
   the unfixed code, then re-run `make afl-build` and a verification AFL++ run on
   the affected case.

## Fuzz-Fix Loop

When asked to run a time-boxed AFL++ fuzz-fix loop (for example, 1–2 hours,
optionally followed by `sleep-after-task`), run an iterative **build → parallel fuzz
→ triage & fix → rebuild → resume** loop sized to the requested wall-clock budget:

1. **Pre-flight**:
   - Check `cat /proc/sys/kernel/core_pattern` (`core`), core count (`nproc`), and `make fuzz-list`.
   - Check whether `build/afl/out/<case>/default/crashes/` (or
     `build/oracle-fuzz/failures/`, when lighting is in scope) has stale failure
     files from prior sessions (archive or clear them once fixed so new findings in
     the current run are unambiguous).
   - Build all instrumented targets once upfront (`make afl-build` or
     `make TEST="<mods>" afl-build`), plus `make build/test/engine` if the deep
     lighting oracle is selected.
2. **Select targets & core pinning**:
   - Prioritize cases exercising recently changed code (e.g., `ui`, `chrome`,
     `engine`, plus touched `utils`/`geom` cases), expanding to additional cases if
     spare cores are available.
   - **Conditional deep lighting oracle (`make oracle-deep-loop`)**: Because
     `light_oracle_deep_fuzz` runs zoomed `192×192` GPU shaders against the
     multi-threaded 3D CPU raytracer on hardware EGL (where AFL++ `llvmpipe` does
     not cover GLSL shader paths), include it alongside AFL++ **only when recent
     changes can affect the lighting engine** (e.g.,
     `res/shaders/light*.{vert,frag}`, `src/engine/light*.{h,c}`,
     `src/engine/render*.{h,c}`, `src/editor/render_light.c`,
     `src/map/{wall,area,portal,light}*.{h,c}`, or `test/engine/light_oracle*.c`).
     Skip it when lighting is untouched. When `--oracle` is already active on
     hardware EGL, spend AFL++ cores on other CPU/state harnesses (e.g.,
     `map:map_fuzz`, `ui:layout_fuzz`) rather than duplicating
     `engine:light_oracle_fuzz` on slower `llvmpipe`.
   - Pin each AFL++ campaign to a distinct CPU core via `-b <cpu>`, keeping a few
     cores free for the OS/desktop and avoiding startup contention when fuzzing
     `chrome_fuzz` (e.g., at most `nproc - 4` workers). When `make oracle-deep-loop`
     is also running in parallel, cap its worker threads via `ORACLE_THREADS=4` (or
     `2` on smaller CPUs) and keep `afl_workers + ORACLE_THREADS <= nproc - 2` so
     CPU raytracing does not starve pinned AFL++ cores:
     ```sh
     make oracle-deep-loop ORACLE_DURATION=600 ORACLE_THREADS=4 ORACLE_ARGS="--clear"
     ```
   - For slow harnesses (`chrome_fuzz`, `render_fuzz`, `script_fuzz`) when spare
     cores exist, optionally pair a primary (`-M default`) with secondary workers
     (`-S s1`, `-S s2`, ...) under the same output dir.
3. **Escalating multi-round schedule**:
   - Reserve the last ~10–15 minutes of the total wall-clock budget for final
     triage, cleanup, and verification.
   - **Round 1 (quick triage blitz)**: Run ~10–15 min (`-V 600`–`900`, matching
     `ORACLE_DURATION=600`–`900`) when code has just changed to surface shallow
     crashes quickly, or ~25–30 min (`-V 1500`–`1800`) if the suite is already
     clean.
   - **Round 2+ (deepening)**: Resume AFL++ with `AFL_AUTORESUME=1` so corpus and
     coverage carry over, stepping up to ~30–50 min rounds (`-V 1800`–`3000`,
     matching `ORACLE_DURATION`) until the remaining budget is consumed.
   - Launch the entire round through **one** `scripts/afl-round.py` invocation
     (with `WaitMsBeforeAsync: 500` and `NotificationTimeoutSeconds` set slightly
     above `--duration + --grace`, e.g. `duration + 400`; `--grace` defaults to
     `300s` and sends `SIGINT` to slow `chrome_fuzz` workers that overrun `-V` so
     they flush `fastresume.bin` and exit cleanly) so all AFL++ workers and
     `--oracle` complete together in a single reactive wakeup (never poll,
     `sleep`, or fan out 10+ separate background `run_command` tasks per round):
     ```sh
     # Round 1 (quick triage blitz):
     ./scripts/afl-round.py --duration 600 --case engine:render_fuzz:2 \
         --case chrome:chrome_fuzz:2 --case geom:poly_bool_fuzz --oracle --oracle-clear
     # Round 2+ (deepening with corpus carryover):
     ./scripts/afl-round.py --duration 1800 --resume --case engine:render_fuzz:2 \
         --case chrome:chrome_fuzz:2 --case geom:poly_bool_fuzz --oracle
     ```
4. **Between-round triage, fix, and rebuild**:
   - `scripts/afl-round.py` waits until **all** `afl-fuzz` and `oracle-fuzz.py`
     processes have exited and prints the per-case stats table plus exact replay
     commands for any on-disk `crashes/`, `hangs/`, and `oracle-fuzz/failures/`
     (exiting `0` when clean, `1` when findings exist, `2` on config error).
   - If crashes, hangs, or deep-oracle failures are found:
     1. Replay AFL++ inputs under `san-<mod>` (and `valgrind-<mod>` if needed) with
        `TEST_ARGS="-x <case> --input <file>"`. For `chrome_fuzz` `3000 ms`
        software-GL timeouts, batch-replay all files in
        `build/afl/out/chrome_fuzz/*/hangs/id:*` under `build/san/test/chrome`
        with `LIBGL_ALWAYS_SOFTWARE=1 LP_NUM_THREADS=1` before clearing
        non-failing slow inputs between rounds. For deep-oracle findings, inspect
        the archived `build/oracle-fuzz/failures/fail_*.png` triptych via
        `read_file` and replay the exact `repro:` command from the companion `.log`
        (also test under `san-engine`).
     2. Deduplicate and fix every root cause (keep fixes clean and minimal).
     3. Add a deterministic regression test (or corpus seed under
        `test/corpus/<case>/`) for each bug.
     4. Verify fixes on the affected module(s)
        (`make TEST="<mods>" test san valgrind fuzz-san`, plus `make oracle-deep` if
        lighting changed), then remove fixed crash files from
        `build/afl/out/<case>/default/crashes/` and `build/oracle-fuzz/failures/`
        and rebuild the affected `afl-build` / `build/test/engine` targets before
        starting the next round.
   - If a round is 100% clean, skip the rebuild and immediately launch the next
     `AFL_AUTORESUME=1` round (and next `oracle-deep-loop` round if lighting is in
     scope) for the remaining budget.
5. **Final gate & summary**:
   - Remove stray core dumps (`rm -f core core.* vgcore.*`).
   - If any code was modified during the campaign, run `make check && make fuzz-san`
     (scoped to `TEST="<mods>"` if fixes were localized to a single module, or full
     `make check` if cross-cutting), plus `make oracle-deep` if lighting was
     touched.
   - Report a concise table of per-case stats (`execs_done`, `execs_per_sec`,
     `corpus_count`, `bitmap_cvg`, `crashes`, `hangs`; plus `scenes_done`,
     `scenes_per_sec`, `failures` for `oracle-deep-loop` when run) plus all bugs
     fixed and regression tests added.

## Cleanup & Verification

- Because `core_pattern=core` writes `core` / `core.<pid>` on `SIGABRT` and
  Valgrind writes `vgcore.<pid>` on aborts/timeouts, always remove stray core
  files once you finish inspecting them (and before checking status or
  committing):
  ```sh
  rm -f core core.* vgcore.*
  ```
- Run the full verification gate after any fixes:
  ```sh
  make check && make fuzz-san
  ```
