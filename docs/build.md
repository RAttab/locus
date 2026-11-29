# Build & Packaging

Locus builds with GNU Make and GCC into a **single portable executable**
(`build/locus`). Every runtime asset—fonts, shaders, textures, and audio—is
validated or transcoded at build time and linked directly into the binary's
`.rodata` section via [`src/res.S`](../src/res.S).

## Dependencies

### Build-Time Tools

| Tool | Purpose |
| :--- | :--- |
| `gcc` | C compiler (`-std=gnu2x`, `_GNU_SOURCE`, `-march=native`, 128-bit integer support). |
| `make` | GNU Make build orchestration. |
| `binutils` (`as`, `ar`) | Assembling `src/res.S` (`.incbin`) and archiving `liblocus.a`. |
| `pkg-config` | Resolving compiler and linker flags for external C libraries. |
| `ffmpeg` | Transcoding `res/sounds/*` into 48 kHz stereo Ogg Opus in `build/sounds/`. |
| `glslang` | Validating GLSL `#version 430 core` shaders in `res/shaders/`. |
| `valgrind` | Memory-error and leak checking for `valgrind*` targets (optional for plain builds). |

### Linked Libraries & Runtime Requirements

Resolved via `pkg-config` (`DEPS` in [`Makefile`](../Makefile)):

| Dependency | `pkg-config` Name | Role |
| :--- | :--- | :--- |
| **GLFW 3** | `glfw3` | Fullscreen window management, monitor video mode/DPI queries, keyboard/mouse/scroll input. |
| **OpenGL 4.3** | `opengl` | Core-profile GPU rendering, `GL_KHR_debug`, 4x MSAA (loader bundled in [`src/engine/glad/`](../src/engine/glad)). |
| **FreeType 2** | `freetype2` | In-memory OpenType (`.otf`) glyph rasterization (`FT_Open_Face` with `FT_OPEN_MEMORY`). |
| **libopus** | `opus` | Real-time float PCM decoding of embedded Opus audio streams. |
| **ALSA** | `alsa` | Non-blocking interleaved float PCM output (`libasound`). |
| **glibc (`libm`, `pthread`)** | *(compiler flags `-lm -pthread`)* | Math routines, POSIX threads, and Linux syscalls (`memfd_create`, `eventfd`, `signalfd`, `epoll`, `sched_setaffinity`, `getrandom`, `mremap`). |

**Runtime environment**:
- Linux x86-64 with an OpenGL 4.3+ capable GPU/driver and functional ALSA
  `"default"` playback device.
- At least **4 logical CPU cores** (`threads_cpu_min = 4` in `engine/threads.c`).
- `$HOME` set in the environment (`engine_populate()` creates `~/.locus`).

## Portable Single-Binary Pipeline

No external `res/` folder is read at runtime. All assets are embedded into ELF
`.rodata` during the build:

```mermaid
flowchart LR
    S["res/sounds/*"] -- "ffmpeg (48kHz stereo opus)" --> BS["build/sounds/*.opus"]
    SH["res/shaders/*"] -- "glslang (--glsl-version 430)" --> BSH["build/shaders/*.glsl (stamp)"]
    F["res/font/*.otf"] --> R["src/res.S (.incbin)"]
    T["res/textures/*.tga"] --> R
    SH --> R
    BS --> R
    BSH -. "order dep" .-> R
    LIB["src/*.c -> build/obj/*.o -> build/liblocus.a"] --> BIN["build/locus"]
    MAIN["locus-main.o + locus.o"] --> BIN
    R --> BIN
```

### How `src/res.S` Works

`DB_RES <symbol_prefix> <dir> <file>` in [`src/res.S`](../src/res.S) expands to
two global object symbols in `.section .rodata`:

- `<symbol_prefix>_data`: 64-byte-aligned raw file bytes included via `.incbin`.
- `<symbol_prefix>_len`: 4-byte `uint32_t` byte length (`_data_end - _data`).

Subsystems bind these symbols with `extern` declarations—no filesystem I/O:
- Fonts (`engine/fonts.c`): `db_font_{regular,italic,bold}_{data,len}`
- Textures (`engine/textures.c`): `db_texture_{cursor,star}_{data,len}`
- Shaders (`engine/shaders.c`): `db_shader_{prim,tex,font}_{vert,frag}_{data,len}`
- Sounds (`engine/sound.c`): `db_sound_sfx_button_{data,len}` (reads from
  `LOCUS_BUILD_PREFIX "sounds/sfx-button.opus"`, defined via `-DLOCUS_BUILD_PREFIX="$(PREFIX)"`).

### Adding a New Baked Resource

1. Drop the source asset in the matching [`res/`](../res/res.md) subdirectory.
2. Add a `DB_RES db_<kind>_<name> ...` line in [`src/res.S`](../src/res.S).
3. Ensure [`Makefile`](../Makefile) lists the asset pattern as a prerequisite of
   `src/res.S` so edits re-trigger linking.
4. Register the enum entry and `extern` symbol lookup in the corresponding
   `engine/{fonts,textures,shaders,sound}.c` loader.

## Compilation & Archive Layout

Each top-level module compiles as a **unity translation unit** (`-O3 -ggdb
-march=native -MMD -MP`):

1. `src/{common,utils,editor,ui,ux,engine}.c` -> `$(PREFIX)/obj/*.o`
2. Archived via `ar rcs` into `$(PREFIX)/liblocus.a`
3. Application binary: `locus-main.o` (`src/locus/main.c`) + `locus.o`
   (`src/locus.c`) + `liblocus.a` + `src/res.S` -> `$(PREFIX)/locus`
4. Test binaries: `test-<name>.o` (`test/<name>_test.c`) + `liblocus.a` +
   `src/res.S` -> `$(PREFIX)/test/<name>`

## Make Reference

### Targets

| Command | Effect |
| :--- | :--- |
| `make locus` | Build the standalone `build/locus` executable (compiles code, transcodes audio, validates shaders, embeds resources). |
| `make run` | Build and run `build/locus`. |
| `make sounds` | Transcode all `res/sounds/*.{wav,opus}` into `build/sounds/*.opus`. |
| `make shaders` | Validate all `res/shaders/*` with `glslang --glsl-version 430`. |
| `make test` | Build and execute test suites listed in `$(TEST)` (default: `ring`). |
| `make test-<name>` | Build and run a single test binary `build/test/<name>` (e.g., `make test-rng`). |
| `make valgrind` | Run `$(TEST)` suites under Valgrind leak/origin checks using `locus.supp`. |
| `make valgrind-<name>` | Run a single test binary under Valgrind (e.g., `make valgrind-ring`). |
| `make valgrind-run` | Run `build/locus` under Valgrind. |
| `make clean` | Delete `$(PREFIX)/` and recreate `obj/` and `test/` directories. |
| `make all` | Intended to build resources, `locus`, and `test` *(currently broken: missing `res` target; see [todo.md](todo.md))*. |

### Configuration Variables

| Variable | Default | Description |
| :--- | :--- | :--- |
| `PREFIX` | `build` | Output directory for objects, processed resources, archives, and binaries. |
| `TEST` | `ring` | Space-separated list of suites (`test/<name>_test.c`) run by `make test` and `make valgrind`. |
| `CFLAGS` | *(see `Makefile`)* | Extra compiler flags prepended to project flags. |
| `VALGRIND_FLAGS` | *(see `Makefile`)* | Extra flags prepended to Valgrind invocations. |

> **Current build status**: Compiling `ux.o` currently fails due to an unfinished
> `ux_toolbar` refactor during the recent project extraction. See the top
> section of [todo.md](todo.md) for exact blockers.
