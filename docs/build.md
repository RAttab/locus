# Build & Packaging

Locus builds with GNU Make and GCC into a **single portable executable**
(`build/locus`). Every runtime asset—fonts and shaders—is validated at build
time and embedded directly into the binary's `.rodata` section via C23
`#embed`.

## Dependencies

### Build-Time Tools

| Tool | Purpose |
| :--- | :--- |
| `gcc` | C compiler (`-std=gnu23`, `--embed-dir=.`, `_GNU_SOURCE`, `-march=native`). |
| `make` | GNU Make build orchestration. |
| `binutils` (`ar`) | Archiving `liblocus.a`. |
| `pkg-config` | Resolving compiler and linker flags for external C libraries. |
| `glslang` | Validating GLSL `#version 430 core` shaders in `res/shaders/`. |
| `valgrind` | Memory-error and leak checking for `valgrind*` targets (optional for plain builds). |

### Linked Libraries & Runtime Requirements

Resolved via `pkg-config` (`DEPS` in [`Makefile`](../Makefile)):

| Dependency | `pkg-config` Name | Role |
| :--- | :--- | :--- |
| **GLFW 3** | `glfw3` | Fullscreen window management, monitor video mode/DPI queries, keyboard/mouse/scroll input. |
| **OpenGL 4.3** | `opengl` | Core-profile GPU rendering, `GL_KHR_debug`, 4x MSAA (GLAD 2.0.8 loader in [`src/engine/glad/`](../src/engine/glad), refreshed via [`scripts/update-glad.sh`](../scripts/update-glad.sh)). |
| **EGL** | `egl` | Windowless OpenGL 4.3 context initialization for headless rendering and captures. |
| **FreeType 2** | `freetype2` | In-memory OpenType (`.otf`) glyph rasterization (`FT_Open_Face` with `FT_OPEN_MEMORY`). |
| **libpng** | `libpng` | PNG image decoding/encoding with `pHYs` print DPI metadata. |
| **libwebp** | `libwebp` | WebP lossy and lossless image decoding/encoding. |
| **libjpeg-turbo** | `libturbojpeg` | JPEG image decoding/encoding with JFIF print DPI metadata. |
| **glibc (`libm`, `pthread`)** | *(compiler flags `-lm -pthread`)* | Math routines, POSIX threads, and Linux syscalls (`sched_setaffinity`, `mremap`). |

**Runtime environment**:
- Linux x86-64 with an OpenGL 4.3+ capable GPU/driver.
- At least **4 logical CPU cores** (`threads_cpu_min = 4` in `engine/threads.c`).
- `$HOME` set in the environment (`engine_populate()` creates `~/.locus`).

## Portable Single-Binary Pipeline

No external `res/` folder is read at runtime. All assets are embedded into
`.rodata` via C23 `#embed` (`--embed-dir=.`) during compilation of `engine.o`:

```mermaid
flowchart LR
    SH["res/shaders/*"] -- "glslang (--glsl-version 430)" --> BSH["build/shaders/*.glsl (stamp)"]
    F["res/font/*.otf"] -- "#embed" --> ENG["engine.c -> engine.o"]
    SH -- "#embed" --> ENG
    BSH -. "dep" .-> ENG
    LIB["src/*.c -> build/obj/*.o -> build/liblocus.a"] --> BIN["build/locus"]
    MAIN["locus-main.o + locus.o"] --> BIN
```

### How `#embed` Works

Each asset is embedded as a `static constexpr` array in `engine/` (`db_font_*`
in [`src/engine/fonts.c`](../src/engine/fonts.c) and `db_shader_*` in
[`src/engine/shaders.c`](../src/engine/shaders.c)) with `sizeof(...)` providing
the exact compile-time byte length. GCC's `-MMD -MP` writes every `#embed` path
into `$(PREFIX)/obj/engine.d` so editing any asset triggers an incremental
rebuild.

### Adding a New Baked Resource

1. Drop the source asset in the matching [`res/`](../res/res.md) subdirectory.
2. Add a `static constexpr` `#embed "res/..."` array and register the enum
   entry in the corresponding `engine/{fonts,textures,shaders}.c` loader.
3. For shaders, `$(SHADERS)` automatically validates all `res/shaders/*` files
   with `glslang` before `engine.o` compiles.

## Compilation & Archive Layout

Each top-level module compiles as a **unity translation unit** using `BASE_CFLAGS`
(`-ggdb -march=native -std=gnu23 -fstrict-flex-arrays=3 -MMD -MP` plus strict
`WARN_CFLAGS` with `-Werror` and `-Wtrampolines`):

1. `src/{common,utils,editor,ui,ux,engine}.c` -> `$(PREFIX)/obj/*.o` (compiled with `CFLAGS`: `BASE_CFLAGS` + `-O3 -D_FORTIFY_SOURCE=3 -ftrivial-auto-var-init=zero`)
2. Archived via `ar rcs` into `$(PREFIX)/liblocus.a`
3. Application binary: `locus-main.o` (`src/locus/main.c`) + `locus.o`
   (`src/locus.c`) + `liblocus.a` -> `$(PREFIX)/locus`
4. Test binaries: `test-<name>.o` (`test/<name>_test.c`) + `test.o` (`test/test.c`) + `liblocus.a` ->
   `$(PREFIX)/test/<name>`
5. Sanitizer builds compile separately into `$(PREFIX)/san/obj/`,
   `$(PREFIX)/san/liblocus.a`, and `$(PREFIX)/san/test/<name>` using
   `SAN_CFLAGS` (`BASE_CFLAGS` + `-O1 -fsanitize=address,undefined
   -fno-omit-frame-pointer -fno-sanitize-recover=all`).

## Make Reference

### Targets

| Command | Effect |
| :--- | :--- |
| `make all` | Validate shaders, build `build/locus`, and run `$(TEST)`. |
| `make locus` | Build the standalone `build/locus` executable (compiles code, validates shaders, embeds resources). |
| `make run` | Build and run `build/locus`. |
| `make shaders` | Validate all `res/shaders/*` with `glslang --glsl-version 430`. |
| `make test` | Build and execute test suites listed in `$(TEST)` (default: `utils ui engine ux`). |
| `make test-<name>` | Build and run a single test binary `build/test/<name>` (e.g., `make test-rng`). |
| `make san` | Build and execute `$(TEST)` suites under ASan + UBSan (`build/san/test/`). |
| `make san-<name>` | Build and run a single sanitizer test binary `build/san/test/<name>`. |
| `make valgrind` | Run `$(TEST)` suites under Valgrind leak/origin checks using `locus.supp`. |
| `make valgrind-<name>` | Run a single test binary under Valgrind (e.g., `make valgrind-ring`). |
| `make valgrind-run` | Run `build/locus` under Valgrind. |
| `make analyze` | Run `gcc -fanalyzer -fsyntax-only` over all top-level `src/`, `test/test.c`, and `test/*_test.c` TUs. |
| `make check` | Aggregate pre-review gate running `all`, `san`, `valgrind`, and `analyze`. |
| `make clean` | Delete `$(PREFIX)/` and recreate build directories. |

### Configuration Variables

| Variable | Default | Description |
| :--- | :--- | :--- |
| `PREFIX` | `build` | Output directory for objects, processed resources, archives, and binaries. |
| `TEST` | `utils ui engine ux` | Space-separated list of suites (`test/<name>_test.c`) run by `make test`, `make san`, and `make valgrind`. |
| `TEST_ARGS` | *(empty)* | Extra CLI flags passed to test binaries (e.g., `make TEST_ARGS="-k check_basics" test-ring`). |
| `WARN_CFLAGS` | *(see `Makefile`)* | Strict warning flags (`-Wall -Wextra -Werror -Wshadow -Wmissing-prototypes -Wtrampolines`, etc.). |
| `BASE_CFLAGS` | *(see `Makefile`)* | Shared compiler flags (`-std=gnu23 -fstrict-flex-arrays=3`, includes, `WARN_CFLAGS`, and user `CFLAGS`). |
| `CFLAGS` | *(see `Makefile`)* | Release/build flags (`BASE_CFLAGS` + `-O3 -D_FORTIFY_SOURCE=3 -ftrivial-auto-var-init=zero`). |
| `SAN_CFLAGS` | *(see `Makefile`)* | Compiler/linker flags for sanitizer builds (`BASE_CFLAGS` + ASan/UBSan). |
| `VALGRIND_FLAGS` | *(see `Makefile`)* | Extra flags prepended to Valgrind invocations. |
