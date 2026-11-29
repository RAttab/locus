# Module: `locus`

Process entrypoint, CLI flag parsing, and top-level startup/shutdown sequence.

## Files

| File | Compiled Into | Role |
| :--- | :--- | :--- |
| [`../locus.c`](../locus.c) | `build/obj/locus.o` | Application translation unit (`EAGAIN == EWOULDBLOCK` static check, `usage()` prototype). |
| [`main.c`](main.c) | `build/obj/locus-main.o` | `main()` CLI argument parsing (`getopt_long`) and engine lifecycle bootstrap. |
| [`config.c`](config.c) | *(uncompiled)* | Legacy client/server config file generator from pre-extraction codebase (candidate for removal or repurposing; see [`docs/todo.md`](../../docs/todo.md)). |

> **Why `locus.o` and `locus-main.o` live outside `liblocus.a`**: Test binaries
> in `test/*_test.c` define their own `main()` and link directly against
> `liblocus.a`. Keeping `locus-main.o` separate avoids duplicate `main` symbols.

## Startup & Shutdown Sequence

`main()` in [`main.c`](main.c) parses `--help` / `-h` and executes the process
lifecycle strictly in order:

1. `engine_populate()` — Ensures `~/.locus` exists on disk.
2. `threads_init(threads_profile_local)` — Verifies CPU count (`>= 4`) and pins
   the main thread to CPU `0`.
3. `engine_init()` — Initializes GLFW, OpenGL 4.3, embedded shaders/textures/
   fonts, renderer, `ux_init()`, and forks the background audio thread on CPU `1`.
4. `engine_loop()` — Runs the 60 Hz event + render loop until window close.
5. `engine_close()` — Joins the audio thread and tears down UX, UI, GL, and GLFW.

## Gotchas

- `main()` currently ends with `return true;` (`1`) instead of `0` and retains
  unused short option characters in `optstring` (tracked in
  [`docs/todo.md`](../../docs/todo.md)).
