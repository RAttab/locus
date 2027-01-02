# Build & Packaging

Locus builds with GNU Make and GCC into a **single portable executable**
(`build/locus`). Every runtime asset—fonts, icons, and shaders—is validated or
baked at build/update time and embedded directly into the binary's `.rodata`
section via C23 `#embed`.

## Dependencies

Dependencies are separated into three tiers: **runtime** (non-dev libraries
required to run a prebuilt `build/locus` binary), **core build** (tools and
headers required for `make locus` and `make test`), and **dev / QA / bench**
(optional tooling for `make check`, `make visual`, `make icons`, `make bench*`,
and `make afl-*`).

### Runtime Dependencies (Non-Dev)

Shared libraries dynamically linked by `build/locus` (`DEPS` in
[`Makefile`](../Makefile)):

| Dependency | `pkg-config` Name | Arch Package | Role |
| :--- | :--- | :--- | :--- |
| **GLFW 3** | `glfw3` | `glfw` | Resizable window management, monitor workarea/DPI queries, native cursors, clipboard, and keyboard/mouse/scroll input. |
| **OpenGL 4.5** | `opengl` | `libglvnd` (+ `mesa` / GPU driver) | Core-profile GPU rendering, `GL_KHR_debug`, 4x MSAA (GLAD 2.0.8 loader in [`src/engine/glad/`](../src/engine/glad), refreshed via [`scripts/update-glad.sh`](../scripts/update-glad.sh)). |
| **EGL** | `egl` | `libglvnd` (+ `mesa` / GPU driver) | Windowless OpenGL 4.5 context initialization for headless rendering and captures. |
| **FreeType 2** | `freetype2` | `freetype2` | In-memory OpenType (`.otf`) rasterization and `FT_RENDER_MODE_SDF` generation (`FT_Open_Face` with `FT_OPEN_MEMORY`). |
| **libpng** | `libpng` | `libpng` | PNG image decoding/encoding with `pHYs` print DPI metadata. |
| **libwebp** | `libwebp` | `libwebp` | WebP lossy and lossless image decoding/encoding. |
| **libjpeg-turbo** | `libturbojpeg` | `libjpeg-turbo` | JPEG image decoding/encoding with JFIF print DPI metadata. |
| **glibc (`libm`, `pthread`)** | *(compiler flags `-lm -pthread`)* | `glibc` | Math routines, POSIX threads, and Linux syscalls (`mmap`, `memfd_create`, `getrandom`). |

**Runtime environment**:
- Linux x86-64 with an OpenGL 4.5+ capable GPU/driver (or software Mesa
  `llvmpipe` via `--software` in headless mode).
- `$HOME` set in the environment for windowed mode (`engine_populate()` creates
  `~/.locus`; headless mode skips `~/.locus`).

### Core Build Dependencies

Required to compile `make locus`, `make test`, and `make bench-build` (along
with development headers for the runtime libraries above):

| Tool | Arch Package | Purpose |
| :--- | :--- | :--- |
| `gcc` | `gcc` | C23+ compiler (`-std=gnu23`, `--embed-dir=.`, `_GNU_SOURCE`, `-march=native`). |
| `make` | `make` | GNU Make build orchestration. |
| `binutils` (`ar`) | `binutils` | Archiving `liblocus.a`. |
| `pkg-config` | `pkgconf` | Resolving compiler and linker flags for external C libraries. |
| `glslang` | `glslang` | Validating GLSL `#version 450 core` shaders in `res/shaders/`. |

### Dev, QA, Visual, Benchmarking & Fuzzing Dependencies

Required only for the full developer workflow (`make check`, `make visual`,
`make icons`, `make cmds`, `make bench*`, `make afl-*`):

| Category | Tool(s) | Arch Package | Targets / Scripts Enabled |
| :--- | :--- | :--- | :--- |
| **Code & doc checks** | `python3` | `python` | `make cmds`, `make cmds-check`, `make style-check`, `make smells`, `scripts/check-docs.py`, `scripts/bench*.py`, `scripts/visual-diff.py`, `scripts/oracle-fuzz.py`. |
| **Memory & leak QA** | `valgrind`, `debuginfod-find` *(optional)* | `valgrind`, `debuginfod` | `make valgrind*`, `make check` (`debuginfod-find` caches `ld-linux` debuginfo for fast Valgrind EGL runs). |
| **Icons, visual review & algos** | `rsvg-convert`, `magick` | `librsvg`, `imagemagick` | `make icons`, `make icons-fetch`, `make visual`, `make visual-assets`, `scripts/algos.py preview`. |
| **CPU/GPU benchmarking** | `taskset`, `powerprofilesctl` *(optional)* | `util-linux`, `power-profiles-daemon` | `make bench*` (`powerprofilesctl` auto-holds the `performance` profile root-free during runs and restores on exit; enable `power-profiles-daemon.service`). |
| **Hardware profiling & flamegraphs** | `perf`, `inferno-*` | `perf`, `inferno` | `make bench-stat`, `make bench-stat-live`, `make bench-flame`, `make bench-flame-live`, `make bench-flame-diff`, `make bench-annotate`, `make bench-live-report`. |
| **Coverage-guided fuzzing** | `afl-gcc-fast`, `afl-fuzz` | `afl++` | `make afl-build`, `make afl-*`. |
| **Optional debugging / interactive profiling** | `gdb`, `ffmpeg`, `samply`, `hotspot` *(AUR)* | `gdb`, `ffmpeg`, `samply` | Non-interactive crash traces, `scripts/compress-video.py`, ad-hoc interactive timeline/`perf.data` inspection. |

#### Arch Linux Quick Setup

```sh
# Runtime + core build (`make locus`, `make test`)
sudo pacman -S --needed gcc make binutils pkgconf glslang \
    glfw libglvnd mesa freetype2 libpng libwebp libjpeg-turbo

# Full dev / QA / visual / bench / profiling suite (`make check`, `make visual`, `make bench*`)
sudo pacman -S --needed python valgrind debuginfod librsvg imagemagick \
    util-linux power-profiles-daemon perf inferno gdb
sudo systemctl enable --now power-profiles-daemon

# Optional fuzzing & ad-hoc interactive profiling
sudo pacman -S --needed afl++ samply ffmpeg
```

## Portable Single-Binary Pipeline

No external `res/` folder is read at runtime. All assets are embedded into
`.rodata` via C23 `#embed` (`--embed-dir=.`) during compilation of `engine.o`:

```mermaid
flowchart LR
    SH["res/shaders/*"] -- "glslang (--glsl-version 450)" --> BSH["build/shaders/*.glsl (stamp)"]
    F["res/font/*.otf"] -- "#embed" --> ENG["engine.c -> engine.o"]
    I["res/icons/atlas.webp"] -- "#embed" --> ENG
    SH -- "#embed" --> ENG
    BSH -. "dep" .-> ENG
    LIB["src/*.c -> build/obj/*.o -> build/liblocus.a"] --> BIN["build/locus"]
    MAIN["locus-main.o + locus.o"] --> BIN
```

### How `#embed` Works

Each asset is embedded as a `static constexpr` array in `engine/` (`db_font_*`
in [`src/engine/fonts.c`](../src/engine/fonts.c), `db_icons_atlas` in
[`src/engine/icons_db.c`](../src/engine/icons_db.c), and `db_shader_*` in
[`src/engine/shaders.c`](../src/engine/shaders.c)) with `sizeof(...)` providing
the exact compile-time byte length. GCC's `-MMD -MP` writes every `#embed` path
into `$(PREFIX)/obj/engine.d` so editing any asset triggers an incremental
rebuild.

### Adding a New Baked Resource

1. Drop the source asset in the matching [`res/`](../res/res.md) subdirectory
   (or add an entry to [`res/icons/manifest.toml`](../res/icons/manifest.toml)
   and run `make icons`).
2. Add a `static constexpr` `#embed "res/..."` array and register the enum
   entry in the corresponding `engine/{fonts,shaders}.c` loader (generated
   automatically into `engine/icons_db.{h,c}` for UI icons).
3. For shaders, `$(SHADERS)` automatically validates all `res/shaders/*` files
   with `glslang` before `engine.o` compiles.

## Compilation & Archive Layout

Each top-level module compiles as a **unity translation unit** using `BASE_CFLAGS`
(`-ggdb -march=native -std=gnu23 -fstrict-flex-arrays=3 -MMD -MP` plus strict
`WARN_CFLAGS` with `-Werror` and `-Wtrampolines`):

1. **Release build (`$(PREFIX)/`)**:
   `src/{common,utils,geom,map,assets,session,ui,chrome,panels,editor,engine}.c` ->
   `$(PREFIX)/obj/*.o` -> `$(PREFIX)/liblocus.a` using `CFLAGS` (`BASE_CFLAGS`
   + `-O3 -D_FORTIFY_SOURCE=3 -ftrivial-auto-var-init=zero`). Links
   `$(PREFIX)/locus` (`locus-main.o`, `locus.o`, `liblocus.a`) and
   `$(PREFIX)/test/<name>` (`test-<name>.o`, `test.o`, `liblocus.a`).
2. **Valgrind build (`$(PREFIX)/vg/`)**: Uses `VG_CFLAGS` (`CFLAGS` +
   `-march=x86-64-v3`, capping SIMD below AVX-512 for Valgrind's VEX decoder).
   When `debuginfod-find` is available, `$(PREFIX)/vg/debuginfo/.ready` caches
   only `ld-linux-x86-64.so.2`'s debuginfo so Valgrind runs with
   `--enable-debuginfod=no --extra-debuginfo-path=$(PREFIX)/vg/debuginfo`
   (avoiding multi-hundred-MB Mesa/LLVM DWARF fetches/parses on headless EGL
   tests).
3. **Sanitizer build (`$(PREFIX)/san/`)**: Uses `SAN_CFLAGS` (`BASE_CFLAGS` +
   `-O1 -fsanitize=address,undefined -fno-omit-frame-pointer
   -fno-sanitize-recover=all`).
4. **AFL++ build (`$(PREFIX)/afl/`)**: Compiles with `$(AFL_CC)` (default
   `afl-gcc-fast`) and `AFL_CFLAGS` (`$(SAN_CFLAGS)`).
5. **White-box `engine` test exception**: `test/engine_test.c` `#include`s
   `src/engine.c` directly and links against `$(OBJECTS_NO_ENGINE)` instead of
   `liblocus.a`.

## Make Reference

### Targets

| Command | Effect |
| :--- | :--- |
| `make all` | Validate shaders, build `build/locus`, build `bench/*`, and run `$(TEST)`. |
| `make locus` | Build the standalone `build/locus` executable (compiles code, validates shaders, embeds resources). |
| `make run` | Build and run `build/locus`. |
| `make shaders` | Validate all `res/shaders/*` with `glslang --glsl-version 450`. |
| `make visual` / `make visual-review` | Build `build/locus` + `build/visual/assets/`, run curated `test/chrome/captures/*.cfg` scripts with `master`-vs-working-tree pixel delta checking (`VISUAL_BASE`, `VISUAL_SCRIPTS`, `VISUAL_HIDPI`, `VISUAL_SIZE`), and emit `build/visual/manifest.json` + offline `build/visual/report.html` gallery. |
| `make visual-assets` | Generate/refresh the procedural SVG test asset packs in `build/visual/assets/` via [`scripts/gen-test-assets.py`](../scripts/gen-test-assets.py). |
| `make icons-fetch` | Download and SHA-256-verify pinned upstream icon pack(s) into gitignored `res/icons/upstream/` (tracked per source via `res/icons/upstream/<source>.<sha256>.stamp`). |
| `make icons` | Depends on per-source fetch stamps, rasterizes `res/icons/manifest.toml` into `res/icons/atlas.webp`, regenerates `src/engine/icons_db.{h,c}`, and writes `build/icons/preview.png`. |
| `make cmds` | Validates [`src/chrome/cmds.toml`](../src/chrome/cmds.toml) via [`scripts/update-cmds.py`](../scripts/update-cmds.py) and regenerates `src/chrome/cmd_db.{h,c}`. |
| `make cmds-check` | Verifies [`src/chrome/cmd_db.{h,c}`](../src/chrome/cmd_db.h) match `src/chrome/cmds.toml` without writing. |
| `make style-check` | Runs [`scripts/check-style.py`](../scripts/check-style.py) across `src/`, `res/shaders/`, and `bench/` (all `docs/style.md` rules including `struct_grouping` and `out_params`). |
| `make style-audit` | Runs [`scripts/check-style.py`](../scripts/check-style.py) `--changed` (all rules on modified/untracked `src/`, `res/shaders/`, and `bench/` files). |
| `make smells` | Runs the advisory [`scripts/check-smells.py`](../scripts/check-smells.py) hotspot & clone auditor across `src/`, `res/shaders/`, `bench/`, and `test/` (partitioned top-15 output; exit `0`). |
| `make smells-audit` | Runs [`scripts/check-smells.py`](../scripts/check-smells.py) `--changed` (indexes full repo and filters findings/clusters touching changed files). |
| `make test` | Build and execute test suites listed in `$(TEST)` (default: `utils geom map assets session ui chrome panels editor engine`). |
| `make test-<name>` | Build and run a single module test binary `build/test/<name>` (e.g., `make test-utils`). |
| `make san` | Build and execute `$(TEST)` suites under ASan + UBSan (`build/san/test/`). |
| `make san-<name>` | Build and run a single sanitizer test binary `build/san/test/<name>`. |
| `make valgrind` | Run `$(TEST)` suites under Valgrind leak/origin checks using `locus.supp` and `$(VALGRIND_TEST_ARGS)` (`--timeout 90000`). |
| `make valgrind-<name>` | Run a single module test binary under Valgrind with `$(VALGRIND_TEST_ARGS)` (e.g., `make valgrind-utils`). |
| `make valgrind-run` | Run `build/vg/locus` under Valgrind. |
| `make fuzz` | Run all fuzz cases across `$(TEST)` using `$(FUZZ_ARGS)` (`--fuzz --seed random --iters $(FUZZ_ITERS)`). |
| `make fuzz-<name>` | Run fuzz cases in a single module binary (e.g., `make fuzz-utils`). |
| `make fuzz-san` | Run all fuzz cases across `$(TEST)` under ASan + UBSan. |
| `make fuzz-san-<name>` | Run fuzz cases in a single module under ASan + UBSan. |
| `make fuzz-list` | List all registered fuzz cases across `$(TEST)` modules. |
| `make oracle-deep` | Run the opt-in multi-threaded zoomed `256×256` 3D CPU raytracer lighting oracle suite (`light_oracle_deep`, dumping `build/oracle/*.png` triptychs on failure). |
| `make oracle-deep-fuzz` | Run the multi-threaded zoomed `192×192` deep lighting oracle PRNG fuzzer (`ORACLE_ITERS`, `ORACLE_SEED`). |
| `make oracle-deep-loop` | Run time-boxed multi-seed deep lighting oracle batches (`scripts/oracle-fuzz.py`; `ORACLE_DURATION=600`, `ORACLE_BATCH=32`, `ORACLE_THREADS=4`, `ORACLE_MAX_FAILS=10`), archiving failure logs/triptychs under `build/oracle-fuzz/`. |
| `make afl-build` | Build AFL++ instrumented test binaries in `build/afl/test/`. |
| `make afl-setup` | Run `sudo sysctl -w kernel.core_pattern=core` once per reboot for `afl-fuzz`. |
| `make afl-<name> CASE=<case>` | Launch `afl-fuzz` persistent mode on `<case>` in `build/afl/test/<name>` (seeds from `test/corpus/<CASE>/` if present, `LIBGL_ALWAYS_SOFTWARE=1` via `AFL_ENV`, and `-t $(AFL_TIMEOUT)`). |
| `make afl-round` | Run a pinned parallel AFL++ round (plus optional `--oracle`) in a single blocking process via `scripts/afl-round.py $(AFL_ROUND_ARGS)`. |
| `make analyze` | Run `gcc -fanalyzer -fsyntax-only` over all top-level `src/`, `test/test.c`, `test/*_test.c`, and `bench/*.c` TUs. |
| `make bench-build` | Compile top-level `bench/` suites (`$(BENCH)`) into `build/bench/`. |
| `make bench` / `make bench-quick` | Run CPU & headless EGL GPU benchmarks via [`scripts/bench.py`](../scripts/bench.py) (full stats + bootstrap CIs, or fast quick pass), appending to `.bench/history.jsonl`. |
| `make bench-igpu` / `make bench-sw` | Run `engine` + `editor` GPU suites on the integrated GPU (`--gpu integrated`, saved to `.bench/latest-integrated.json`) or Mesa `llvmpipe` software OpenGL (`--gpu software`, `--iters 2 --warmup 1`, saved to `.bench/latest-software.json`; narrow via `BENCH_ARGS="--filter ..."`). |
| `make bench-map MAP=<path>` | Benchmark interactive GPU/editor scenarios against a `.locus` file or `F12` debug dump (`debug/*.txt`). |
| `make bench-compare` | Compare saved `.bench/` JSON baselines or run interleaved A/B benchmarks with Mann-Whitney U significance testing (`BENCH_ARGS`). |
| `make bench-stat CASE=<case>` | Run FIFO-gated Linux `perf stat` un-multiplexed `:u` HW counter groups (`IPC`, branch/L1D/LLC/dTLB miss rates) via [`scripts/bench-perf.py`](../scripts/bench-perf.py) (`bench-stat-live` profiles live `build/locus`, hotkey-gated by default via `Ctrl+Shift+F3`, or `--all` / `--pid <pid>`). |
| `make bench-flame CASE=<case>` | Capture FIFO-gated `perf record` + `inferno` SVG flamegraph under `.bench/flames/` (`bench-flame-live` profiles live `build/locus` hotkey-gated by default via `Ctrl+Shift+F3`, or `--all` / `--pid <pid>`, and prints GPU/stage telemetry; `bench-flame-diff` builds A/B differential SVGs). |
| `make bench-live-report FILE=<path>` | Print a compact CPU/GPU/stage/VRAM summary for a recorded live telemetry JSON (`.bench/live/*.json` or `telemetry.json`). |
| `make bench-annotate` | Dump source-interleaved `perf annotate --stdio` cycle breakdown over a recorded `perf.data` (defaults to `.bench/flames/latest`). |
| `make bench-clean` | Remove ephemeral `.bench/{flames,perf,live}` captures while keeping `.bench/history*.jsonl` and `.bench/latest*.json` (pass `PERF_ARGS="--all"` for a full reset; `bench-perf.py` also auto-prunes to the latest 20 runs and strips `perf.data` beyond the newest 3). |
| `make bench-trend` | Print commit-keyed longitudinal deltas from `.bench/history.jsonl`. |
| `make check` | Aggregate pre-review gate running `cmds-check`, `style-check`, `all`, `san`, `valgrind`, and `analyze`. |
| `make clean` | Delete `$(PREFIX)/` and recreate build directories. |

### Configuration Variables

| Variable | Default | Description |
| :--- | :--- | :--- |
| `PREFIX` | `build` | Output directory for objects, processed resources, archives, and binaries. |
| `TEST` | `utils geom map assets session ui chrome panels editor engine` | Space-separated list of module suites (`test/<name>_test.c`) run by `test`, `san`, `valgrind`, `fuzz*`, and `afl-build`. |
| `TEST_ARGS` | *(empty)* | Extra CLI flags passed to test binaries (e.g., `make TEST_ARGS="-s arr -k basics" test-utils`). |
| `BENCH` | `utils geom map io assets ui engine editor` | Space-separated list of per-module benchmark suites (`bench/<name>.c`) built by `bench-build` and `san`. |
| `BENCH_ARGS` | *(empty)* | Extra CLI flags forwarded to `scripts/bench.py` (`bench`, `bench-quick`, `bench-compare`, `bench-map`, `bench-trend`) or standalone `bench-<suite>` targets. |
| `MAP` | *(empty)* | `.locus` map or `F12` debug dump path for `make bench-map` (and optional map override for `bench-stat`/`bench-flame`). |
| `PERF_ARGS` | *(empty)* | Extra CLI flags forwarded to `scripts/bench-perf.py` (`bench-stat`, `bench-flame*`, `bench-annotate`). |
| `FUZZ_ITERS` | `2000` | Iteration count passed via `FUZZ_ARGS` (`--iters $(FUZZ_ITERS)`). |
| `FUZZ_ARGS` | `--fuzz --seed random --iters $(FUZZ_ITERS)` | Flags passed to test binaries by `fuzz` and `fuzz-san` targets. |
| `ORACLE_ITERS` | `64` | Iteration count for `make oracle-deep-fuzz`. |
| `ORACLE_SEED` | `random` | PRNG root seed for `make oracle-deep-fuzz`. |
| `ORACLE_DURATION` | `600` | Wall-clock duration in seconds for `make oracle-deep-loop`. |
| `ORACLE_BATCH` | `32` | Iterations per random 64-bit seed in `make oracle-deep-loop`. |
| `ORACLE_THREADS` | `4` | Worker thread cap (`LOCUS_ORACLE_THREADS`) for `make oracle-deep-loop` (keeps CPU headroom when running alongside AFL++). |
| `ORACLE_MAX_FAILS` | `10` | Early-stop failure cap for `make oracle-deep-loop`. |
| `ORACLE_ARGS` | *(empty)* | Extra CLI flags forwarded to `scripts/oracle-fuzz.py` (e.g., `--san`, `--clear`). |
| `AFL_CC` | `afl-gcc-fast` | Compiler wrapper used for `afl-*` builds. |
| `AFL_ENV` | *(see `Makefile`)* | Environment variables passed to `afl-fuzz` (`AFL_SKIP_CPUFREQ=1`, `LIBGL_ALWAYS_SOFTWARE=1`, ASan/UBSan options). |
| `AFL_TIMEOUT` | `1000+` / `500+` / `100+` | Per-exec timeout passed via `-t $(AFL_TIMEOUT)` (`1000+` for `chrome_fuzz`/`render_fuzz`, `500+` for `script_fuzz`/`image_fuzz`, `100+` otherwise). |
| `AFL_ARGS` | *(empty)* | Extra CLI flags forwarded to `afl-fuzz`. |
| `AFL_ROUND_ARGS` | *(empty)* | CLI flags forwarded to `scripts/afl-round.py` by `make afl-round`. |
| `CASE` | *(empty)* | Required fuzz test case name for `make afl-<name> CASE=<case>`. |
| `WARN_CFLAGS` | *(see `Makefile`)* | Strict warning flags (`-Wall -Wextra -Werror -Wshadow -Wmissing-prototypes -Wtrampolines`, etc.). |
| `BASE_CFLAGS` | *(see `Makefile`)* | Shared compiler flags (`-std=gnu23 -fstrict-flex-arrays=3`, includes, `WARN_CFLAGS`, and user `CFLAGS`). |
| `CFLAGS` | *(see `Makefile`)* | Release/build flags (`BASE_CFLAGS` + `-O3 -D_FORTIFY_SOURCE=3 -ftrivial-auto-var-init=zero`). |
| `SAN_CFLAGS` | *(see `Makefile`)* | Compiler/linker flags for sanitizer builds (`BASE_CFLAGS` + ASan/UBSan). |
| `VG_CFLAGS` | *(see `Makefile`)* | Valgrind build flags (`CFLAGS` + `-march=x86-64-v3`). |
| `AFL_CFLAGS` | `$(SAN_CFLAGS)` | Compiler/linker flags for AFL++ instrumented builds. |
| `VALGRIND_FLAGS` | *(see `Makefile`)* | Extra flags prepended to Valgrind invocations. |
| `VALGRIND_TEST_ARGS` | `--timeout 90000` | Extra CLI flags passed to test binaries by `valgrind-%` targets. |
