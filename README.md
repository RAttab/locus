# Locus

Native Linux x86-64 TTRPG map-making desktop tool written in GNU C23
(`-std=gnu23`) and OpenGL 4.3, compiled into a single self-contained executable
(`build/locus`) with fonts and shaders baked in via `#embed`.

## Quickstart

```sh
make locus                  # Build build/locus
make run                    # Build and launch windowed GUI
make check                  # Run shaders, locus, tests, sanitizers, Valgrind, and analyzer
build/locus -H -o out.png   # Headless EGL screenshot capture
```

## Documentation

- [`AGENTS.md`](AGENTS.md) — Project invariants, commands, and stage workflow
- [`docs/project.md`](docs/project.md) — Vision, core map tools, and current status
- [`docs/architecture.md`](docs/architecture.md) — Module graph, lifecycle, rendering, and coordinates
- [`docs/build.md`](docs/build.md) — Dependencies, `#embed` pipeline, and Make targets
- [`docs/style.md`](docs/style.md) — C23 and Makefile coding conventions
- [`test/testing.md`](test/testing.md) — Unit testing, fuzzing, and AFL++ harness
- [`res/res.md`](res/res.md) — Embedded fonts, shaders, and texture loader constraints
- [`LICENSE`](LICENSE) — FreeBSD-style license (`pcg.LICENSE` for PCG attribution)
