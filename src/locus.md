# Module: `locus`

Process entrypoint, CLI flag parsing, and top-level startup/shutdown sequence.

## Files

| File | Compiled Into | Role |
| :--- | :--- | :--- |
| [`locus.h`](locus.h), [`locus.c`](locus.c) | `build/obj/locus.o` | Top-level workspace bootstrap (`locus_chrome_init(struct chrome_opts)`, `locus_chrome_close()`) composing `chrome_init()`, `panels_register()`, `editor_register()`, `chrome_set_level_renderer(editor_render_level_image, nullptr)`, `chrome_reset()`, and `engine_set_host()` (with `chrome_close_req`). |
| [`locus/main.c`](locus/main.c) | `build/obj/locus-main.o` | `main()` CLI argument parsing (`getopt_long`, optional positional `[map_file]`) and engine lifecycle bootstrap (`chrome_workspace_startup()` / `chrome_workspace_shutdown()`). |

> **Why `locus.o` and `locus-main.o` live outside `liblocus.a`**: Test binaries
> in `test/*_test.c` define their own `main()` and link directly against
> `liblocus.a`. Keeping `locus-main.o` separate avoids duplicate `main` symbols.

## CLI Options

`main()` in [`locus/main.c`](locus/main.c) parses CLI flags via `getopt_long` (plus
an optional positional `[map_file]` argument after options):

| Flag | Argument | Headless | Behavior |
| :--- | :--- | :--- | :--- |
| `-h`, `--help` | *(none)* | — | Print usage and exit `0`. |
| `-v`, `--verbose` | *(none)* | Optional | Enable informational (`<inf>`, `dbg*`) and OpenGL notification logs (off by default so only warnings and errors print). |
| `-H`, `--headless` | *(none)* | Yes | Run windowless via `engine_init_headless()`. |
| `-S`, `--size` | `<WxH>` | Yes | Logical DIP viewport dimensions in `1..32768` (default `1280x800`). |
| `-x`, `--scale` | `<S>` | Yes | DPI content scale in `(0, 16]` (default `1.0`). |
| `--no-msaa` | *(none)* | Yes | Disable 4x MSAA on the headless root framebuffer. |
| `-s`, `--script` | `<path\|->` | Yes | Run S-expression automation script (`-` reads `stdin`). |
| `-e`, `--eval` | `<expr>` | Yes | Run inline S-expression script string. |
| `-o`, `--shot` | `<path>` | Yes | Step one frame, drain pending asset decodes, capture, and save screenshot to `<path>`. |
| `--shot-dir` | `<dir>` | Yes | Resolve relative `(shot ...)` paths under `<dir>` (creates subdirs; rejects `..`). |
| `--assets-dir` | `<dir>` | Optional | Load isolated assets root `<dir>` synchronously without touching `~/.locus` assets/cache (works in both windowed and headless modes). |
| `--dpi` | `<N>` | Yes | Default print DPI in `0..65535` for scripts and `--shot` (default `0`). |
| `--software` | *(none)* | Yes | Set `LIBGL_ALWAYS_SOFTWARE=1` before GL/EGL initialization. |
| `--perf-ctl` | `<ctl>:<ack>` | Optional | Connect to Linux `perf` `--control=fifo:<ctl>,<ack>` FIFOs so live recording (`Ctrl+Shift+F3` / HUD Record button) gates `perf` around interactive bursts. |
| `--perf-out` | `<path>` | Optional | Set default output path for live frame/GPU telemetry JSON (defaults to `.bench/live/live_<timestamp>.json`). |

## Startup & Shutdown Sequence

### Windowed Mode (default)

1. `engine_populate()` — Ensures `~/.locus` exists on disk.
2. `engine_init()` — Initializes GLFW, OpenGL 4.5, embedded shaders/fonts/icons, and renderer.
3. `locus_chrome_init({ .user_cfg = true, .assets_dir = ... })` — Initializes
   [`chrome`](chrome.md) (with `~/.locus/locus.cfg` bindings, or isolated
   `--assets-dir` when specified), calls `panels_register()` and
   `editor_register()`, registers `editor_render_level_image` via
   `chrome_set_level_renderer()`, runs `chrome_reset()`, and registers
   `chrome_event()`, `chrome_render()`, and `chrome_close_req()` via
   `engine_set_host()`.
4. `chrome_workspace_startup(cli_map_path)` — Restores `(session ...)` config from
   `~/.locus/locus.cfg` (or opens positional `cli_map_path`), and prompts crash
   recovery if `~/.locus/autosave/recovery.locus` is present.
5. `engine_loop()` — Runs the event + render-on-demand loop until window close
   (guarded by `chrome_close_req()`).
6. `chrome_workspace_shutdown()` — Captures and saves `(session ...)` state to
   `~/.locus/locus.cfg` and clears `~/.locus/autosave/`.
7. `locus_chrome_close()` & `engine_close()` — Detaches host callbacks and tears
   down UX, UI, GL, and GLFW.

### Headless Mode

Activated automatically by `--headless`, `--size`, `--scale`, `--no-msaa`,
`--script`, `--eval`, `--shot`, `--shot-dir`, `--dpi`, or `--software`:

1. `setenv("LIBGL_ALWAYS_SOFTWARE", "1", 1)` when `--software` is set.
2. `engine_init_headless()` — Creates an offscreen EGL OpenGL 4.5 context and FBO
   render target sized to `size * scale` (skips `engine_populate()` so
   read-only/sandboxed `$HOME` environments work cleanly), followed by
   `locus_chrome_init({ .user_cfg = false, .assets_dir = ... })`.
3. If a positional `[map_file]` was provided, loads it via `session_load_locus()`
   (`.locus`) or `session_import_dd()` (`.dungeondraft_map`).
4. Runs configured actions in order, short-circuiting on failure:
   1. `--script <path|->` via `chrome_script_run_file_opts()`.
   2. `--eval <expr>` via `chrome_script_run_mem_opts()`.
   3. `--shot <path>` steps one frame (`engine_step()`), drains pending asset
      decodes (`chrome_drain_assets()`), captures `engine_capture()`, and writes via
      `image_save_opts()`.
5. `locus_chrome_close()` & `engine_close()` — Detaches host callbacks and tears
   down UX, UI, headless render target, and EGL context.
