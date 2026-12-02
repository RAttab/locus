# Module: `locus`

Process entrypoint, CLI flag parsing, and top-level startup/shutdown sequence.

## Files

| File | Compiled Into | Role |
| :--- | :--- | :--- |
| [`locus.c`](locus.c) | `build/obj/locus.o` | Application translation unit. |
| [`locus/main.c`](locus/main.c) | `build/obj/locus-main.o` | `main()` CLI argument parsing (`getopt_long`) and engine lifecycle bootstrap. |

> **Why `locus.o` and `locus-main.o` live outside `liblocus.a`**: Test binaries
> in `test/*_test.c` define their own `main()` and link directly against
> `liblocus.a`. Keeping `locus-main.o` separate avoids duplicate `main` symbols.

## CLI Options

`main()` in [`locus/main.c`](locus/main.c) parses CLI flags via `getopt_long`:

| Flag | Argument | Headless | Behavior |
| :--- | :--- | :--- | :--- |
| `-h`, `--help` | *(none)* | — | Print usage and exit `0`. |
| `-H`, `--headless` | *(none)* | Yes | Run windowless via `engine_init_headless()`. |
| `-S`, `--size` | `<WxH>` | Yes | Logical DIP viewport dimensions in `1..32768` (default `1280x800`). |
| `-x`, `--scale` | `<S>` | Yes | DPI content scale in `(0, 16]` (default `1.0`). |
| `--no-msaa` | *(none)* | Yes | Disable 4x MSAA on the headless root framebuffer. |
| `-s`, `--script` | `<path\|->` | Yes | Run S-expression automation script (`-` reads `stdin`). |
| `-e`, `--eval` | `<expr>` | Yes | Run inline S-expression script string. |
| `-o`, `--shot` | `<path>` | Yes | Step one frame, capture, and save screenshot to `<path>`. |
| `--dpi` | `<N>` | Yes | Default print DPI in `0..65535` for scripts and `--shot` (default `0`). |
| `--software` | *(none)* | Yes | Set `LIBGL_ALWAYS_SOFTWARE=1` before GL/EGL initialization. |

## Startup & Shutdown Sequence

### Windowed Mode (default)

1. `engine_populate()` — Ensures `~/.locus` exists on disk.
2. `engine_init()` — Initializes GLFW, OpenGL 4.3, embedded shaders/textures/fonts, renderer, and `ux_init()`.
3. `engine_loop()` — Runs the event + render-on-demand loop until window close.
4. `engine_close()` — Tears down UX, UI, GL, and GLFW.

### Headless Mode

Activated automatically by `--headless`, `--size`, `--scale`, `--no-msaa`, `--script`, `--eval`, `--shot`, `--dpi`, or `--software`:

1. `setenv("LIBGL_ALWAYS_SOFTWARE", "1", 1)` when `--software` is set.
2. `engine_init_headless()` — Creates an offscreen EGL OpenGL 4.3 context and FBO render target sized to `size * scale` (skips `engine_populate()` so read-only/sandboxed `$HOME` environments work cleanly).
3. Runs configured actions in order, short-circuiting on failure:
   1. `--script <path|->` via `ux_script_run_file()`.
   2. `--eval <expr>` via `ux_script_run_mem()`.
   3. `--shot <path>` steps one frame (`engine_step()`), captures `engine_capture()`, and writes via `image_save_opts()`.
4. `engine_close()` — Tears down UX, UI, headless render target, and EGL context.
