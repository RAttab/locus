# Locus

Native Linux x86-64 TTRPG map-making desktop tool written in GNU C23
(`-std=gnu23`) and OpenGL 4.5, compiled into a single self-contained executable
(`build/locus`) with fonts, icons, and shaders baked in via `#embed`.

## Quickstart

```sh
make locus                  # Build build/locus (100% offline)
make run                    # Build and launch windowed GUI
make check                  # Run shaders, locus, tests, sanitizers, Valgrind, and analyzer
make icons                  # Fetch upstream icons (if missing) and regenerate atlas
build/locus -H -o out.png   # Headless EGL screenshot capture
```

## Documentation

- [`AGENTS.md`](AGENTS.md) — Project invariants, commands, and stage workflow
- [`docs/project.md`](docs/project.md) — Vision, core map tools, and current status
- [`docs/architecture.md`](docs/architecture.md) — Module graph, lifecycle,
  rendering, and coordinates
- [`docs/build.md`](docs/build.md) — Dependencies, `#embed` pipeline, and Make targets
- [`docs/style.md`](docs/style.md) — C23 and Makefile coding conventions
- [`test/testing.md`](test/testing.md) — Unit testing, fuzzing, and AFL++ harness
- [`res/res.md`](res/res.md) — Embedded fonts, icons, shaders, and texture loader constraints
- [`LICENSE`](LICENSE) — FreeBSD-style license (`pcg.LICENSE` for PCG attribution)

## Dungeondraft Compatibility

Locus imports and exports **Dungeondraft Format 3** (`.dungeondraft_map`) files
directly from File Open, CLI (`locus map.dungeondraft_map`), automation scripts
(`(load ...)`), and the **Export -> Map File** tab (`Ctrl+E`).

- **Supported**: Square grids (and `mod.snappy_mod` pointy/flat hex grids on
  import), multi-level documents, Z-ordered layers (`-400`..`900`), ambient
  lighting, walls (including curved/area-baked walls on export), wall-hosted and
  freestanding portals, paths (including Catmull-Rom smoothing and start/end
  tapers), floor patterns (mapped to Locus Areas), objects (including
  `custom_color` and baked Area scatter), point lights, styled text labels, and
  bidirectional `res://packs/<id>/<rel>` <-> `dd:<id>/<rel>` asset &
  `asset_manifest` mapping.
- **Current Import Limitations** (skipped with structured warnings): `terrain`
  splats, `water` polygons, `cave` bitmaps, `roofs`, `materials`, and `tiles`;
  non-shadow-casting Dungeondraft lights import as shadow-casting.
- **Current Export Limitations** (exported with lossy-export warnings): hex
  grids export as square grids, cone lights as point lights, light elevation
  (`z`) is dropped, text rotation/halos are dropped, Area holes are seam-split
  into simple pattern shapes (hole outlines omitted), nested groups are
  flattened, and loose non-Dungeondraft asset URIs are emitted verbatim.
- **Goal**: Full bidirectional Dungeondraft parity as terrain, water, cave, roof,
  and tile features are implemented in upcoming Locus stages.

## Third-Party Attributions

Locus bundles or embeds the following third-party assets and source code (see
[`docs/build.md`](docs/build.md) for dynamically linked system libraries):

| Component | License | Attribution & Source |
| :--- | :--- | :--- |
| **Tabler Icons** (`v3.56.0`) | MIT | Copyright (c) 2020–2026 Paweł Kuna — [tabler.io/icons](https://tabler.io/icons) ([GitHub](https://github.com/tabler/tabler-icons)). Used for the baked UI icon atlas ([`res/icons/atlas.webp`](res/icons/atlas.webp), configured in [`res/icons/manifest.toml`](res/icons/manifest.toml)). |
| **IBM Plex Sans & IBM Plex Mono** | SIL OFL 1.1 | Copyright (c) 2017 IBM Corp. ([`res/font/license.txt`](res/font/license.txt)) — [github.com/IBM/plex](https://github.com/IBM/plex). Embedded UI and monospace typefaces in [`res/font/`](res/font/). |
| **PCG Random Number Generator** | MIT | Copyright (c) 2014–2017 Melissa O'Neill and PCG Project contributors ([`pcg.LICENSE`](pcg.LICENSE)) — [pcg-random.org](https://www.pcg-random.org/). Used in [`src/utils/rng.c`](src/utils/rng.c). |
| **GLAD 2** (`2.0.8`) | `(WTFPL OR CC0-1.0) AND Apache-2.0` | Generated OpenGL 4.5 Core loader from the Khronos OpenGL XML Registry — [github.com/Dav1dde/glad](https://github.com/Dav1dde/glad). Checked in under [`src/engine/glad/`](src/engine/glad/). |
