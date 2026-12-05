---
name: afl-fuzz
description: Builds and runs coverage-guided AFL++ fuzzing campaigns against Locus's persistent-mode test harnesses, triages crashes and hangs under ASan/UBSan/Valgrind, and captures regression cases. Use when running AFL++ campaigns, inspecting fuzz coverage/stats, or debugging AFL++ forkserver timeouts and crashes.
---

# AFL++ Fuzzing

Run coverage-guided AFL++ campaigns (`afl-gcc-fast` + ASan + UBSan) against Locus's persistent-mode fuzz cases (`build/afl/test/<mod>`).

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
3. **Build instrumented binaries** (`build/afl/test/{utils,ui,engine,ux}`):
   ```sh
   make afl-build                 # all TEST modules
   make TEST=<mod> afl-build      # single module (e.g. engine)
   ```
   Never rebuild `build/afl/test/<mod>` while another `afl-fuzz` campaign is actively executing that same binary.

## Running Campaigns

`Makefile` wires `AFL_SKIP_CPUFREQ=1`, `LIBGL_ALWAYS_SOFTWARE=1` (forcing Mesa `llvmpipe` instead of `/dev/dri/renderD*` hardware DRM for headless GL harnesses), `ASAN_OPTIONS=abort_on_error=1:symbolize=0:detect_leaks=0`, `UBSAN_OPTIONS=abort_on_error=1:halt_on_error=1`, per-case `-t <ms>+` timeouts via `AFL_TIMEOUT` (`1000+` for `ux_fuzz`/`render_fuzz`, `500+` for `script_fuzz`/`image_fuzz`, `100+` default), seed copy from `test/corpus/<case>/` (falling back to a `\0` seed), and output to `build/afl/out/<case>/default/`.

- **Single time-boxed run** (`AFL_NO_UI=1` suppresses TUI escape noise; `-V <secs>` sets duration; `-b <cpu>` pins a core; override `-t` with `AFL_TIMEOUT=<ms>+` or `AFL_ARGS="-t ..."`):
  ```sh
  AFL_NO_UI=1 make afl-<mod> CASE=<case> AFL_ARGS="-V 600 -b 20"
  AFL_NO_UI=1 make afl-ux CASE=ux_fuzz AFL_TIMEOUT=2000+ AFL_ARGS="-V 600"
  ```
- **Parallel campaigns across disjoint cases**: Check core count (`nproc`), build once via `make afl-build`, then launch one background command per case pinned to distinct `-b <cpu>` IDs (set `WaitMsBeforeAsync: 500` and `NotificationTimeoutSeconds` above the `-V` limit so each campaign wakes you on completion without polling):
  ```sh
  AFL_NO_UI=1 make afl-engine CASE=render_fuzz AFL_ARGS="-V 1800 -b 22"
  AFL_NO_UI=1 make afl-utils  CASE=color_fuzz  AFL_ARGS="-V 1800 -b 23"
  ```
- **Resuming or restarting after a >25 min run**: AFL++ protects existing sessions >25 min from accidental overwrite. Pass `AFL_AUTORESUME=1` to resume from `build/afl/out/<case>`, or `rm -rf build/afl/out/<case>` to start fresh.

## Harness Pitfalls & Rules

- **Multi-threaded drivers (EGL / OpenGL / Mesa)**: Call `test_fuzz_open()` (`__AFL_INIT()`) **before** `engine_init_headless()` or spawning worker threads. Forking the AFL++ forkserver after Mesa/EGL creates driver threads deadlocks forked children and triggers immediate `1000 ms` dry-run timeouts (see `t_ux_fuzz` in `test/ux/ux_test.c`).
- **Persistent-loop bounded state**: Persistent mode runs `__AFL_LOOP(10000)` per child. Reset or bound cumulative caches inside the loop (e.g., reset the FreeType glyph atlas shelf when half full in `t_render_fuzz`) so fixed arenas never exhaust mid-campaign.
- **Filesystem temp dirs**: Open `test_tmp_dir_open()` lazily inside `while (test_fuzz_next(&fz))` when `!dir.ok` so each persistent child owns and cleans up its own directory.
- **Seeds**: Add structured seed files under `test/corpus/<case>/` for parsers or binary decoders so AFL++ starts with valid syntax coverage (checked-in corpora exist for `image_fuzz`, `config_fuzz`, `token_fuzz`, and `script_fuzz`).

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
5. **Fix & lock in**: Fix the root cause, add a minimal deterministic regression case (or corpus seed in `test/corpus/<case>/`), verify the regression fails on the unfixed code, then re-run `make afl-build` and a verification AFL++ run on the affected case.

## Cleanup & Verification

- Because `core_pattern=core` writes `core.<pid>` in the working directory on any `SIGABRT`, remove stray core files before checking status or committing:
  ```sh
  rm -f core.*
  ```
- Run the full verification gate after any fixes:
  ```sh
  make check && make fuzz-san
  ```
