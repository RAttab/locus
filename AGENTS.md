# Locus — Agent Context & Guide

Locus is a native Linux x86-64 TTRPG map-making desktop tool written in modern
GNU C (`-std=gnu23` / C23+, GCC only) and OpenGL 4.5. It compiles as unity
translation units into a **single portable executable** (`build/locus`) with all
fonts, icons, and shaders baked into `.rodata` via C23 `#embed`.

> **Heritage / Git Reference**: Locus was extracted from **Legion**, preserved
> in local git history at commit `12e8300` (`259a73d~1`). When an architectural
> choice, unused hook, or gutted interface looks puzzling, inspect git history
> (`git show 12e8300:<path>`) for the original context.

## Documentation Map

Read only what your task requires:

- **Vision & domain**: [`docs/project.md`](docs/project.md) — Map domain model
  (grid/PPI world space, levels, height-class layers, parametric areas, terrain
  brush, paths, walls, portals, objects/prefabs, text, lighting), `.locus`
  persistence, and tiled print export.
- **Workspace & chrome design**: [`docs/chrome.md`](docs/chrome.md) — Left icon rail,
  full-height overlay drawers, unified Scene/Lighting/History panels, direct
  curve & light gizmos, mouse/shortcut grammar, and session restore.
- **System overview**: [`docs/architecture.md`](docs/architecture.md) — File
  tree, module DAG, unity build layout, worker threads, frame loop, headless EGL
  capture, and coordinate spaces.
- **Build & dependencies**: [`docs/build.md`](docs/build.md) — Make targets,
  system libs (`glfw3`, `opengl`, `egl`, `freetype2`, `libpng`, `libwebp`,
  `libturbojpeg`), and C23 `#embed` asset baking.
- **Code style conventions**: [`docs/style.md`](docs/style.md) — C23, GLSL,
  Makefile, and Python (`scripts/*.py`) conventions, naming, bracing,
  allocator/container idioms, and recommended C23/GCC extensions.
- **Visual language**: [`docs/visual.md`](docs/visual.md) — Dark drafting-table
  palette, typography, spacing/radii, interaction states, and LLM UI anti-patterns.
- **Documentation rules**: [`docs/copy.md`](docs/copy.md) — Terse, present-tense
  maintenance rules.
- **Architecture decisions**: [`docs/adr/index.md`](docs/adr/index.md) —
  Append-only ADRs recording design rationale, rejected alternatives, and
  offline HTML/SVG UI mocks (`docs/adr/mocks/`).
- **Working list & backlog**: [`docs/todo.md`](docs/todo.md) — Ordered
  `[design]` / `[neon]` / `[hydrogen]` foundation stages, audited bugs, and
  editor roadmap (parked speculative notes live in [`docs/ideas.md`](docs/ideas.md)).
- **Optimization benchmark log**: [`docs/perf_log.md`](docs/perf_log.md) —
  Per-checkpoint CPU/GPU/iGPU/`llvmpipe`/real-map benchmark deltas and
  cumulative Stage 2 (`Perf`) speedups.
- **Testing rules**: [`test/testing.md`](test/testing.md) — Isolated suites,
  parameterized `check_*` helpers, fuzz/AFL harness, mandatory failure
  assertions, and Valgrind.
- **Embedded assets**: [`res/res.md`](res/res.md) — Fonts, UI icon atlas, GLSL 450 shaders,
  and texture allocation constraints.
- **Algorithm visual guides**: [`algos/index.html`](algos/index.html) —
  Offline SVG + MathML references for geometry, rendering, and shader
  algorithms (shared `algos/algos.css` + `algos/highlight.js`; authored,
  previewed, and validated via `scripts/algos.py`).
- **Workspace skills** (`.agents/skills/`):
  [`stage-loop`](.agents/skills/stage-loop/SKILL.md),
  [`debug`](.agents/skills/debug/SKILL.md),
  [`code-review`](.agents/skills/code-review/SKILL.md),
  [`sync-docs`](.agents/skills/sync-docs/SKILL.md),
  [`backlog`](.agents/skills/backlog/SKILL.md),
  [`new-test`](.agents/skills/new-test/SKILL.md),
  [`afl-fuzz`](.agents/skills/afl-fuzz/SKILL.md),
  [`bench`](.agents/skills/bench/SKILL.md),
  [`add-resource`](.agents/skills/add-resource/SKILL.md),
  [`new-view`](.agents/skills/new-view/SKILL.md), and
  [`ui-capture`](.agents/skills/ui-capture/SKILL.md).

### Submodule Guides

- [`src/geom.md`](src/geom.md) — 2D geometry primitives, dynamic BVH (`bvh`),
  curves, offset paths, multi-ring polygons, earcut triangulation,
  Martinez-Rueda-Feito booleans, and CPU visibility polygons (`vis`).
- [`src/locus.md`](src/locus.md) — CLI parsing and windowed/headless startup/shutdown sequence.
- [`src/map.md`](src/map.md) — Headless map domain module (`map/types`, square/hex
  `map/grid`, branching `map/history`, multi-level/layer `map/map` with per-level
  `bvh` & 4-edge resize, and `map/map_cfg` `(default-layers ...)`).
- [`src/io.md`](src/io.md) — Pure headless persistence module (`.locus` v1 &
  `.prefab` v1 — see [`src/io/locus/locus.md`](src/io/locus/locus.md),
  `.dungeondraft_map` v3 — see [`src/io/dd/dd.md`](src/io/dd/dd.md), print-sheet
  tiling, export presets, shared S-expression codec, and warning/error reporting).
- [`src/assets.md`](src/assets.md) — Indexed asset database (`assets_db`), Godot PCK
  v1/v2 reader, `.dungeondraft_pack` scanner, `mmap` `assets.idx`, ranked search,
  sharded WebP disk cache, and GPU LRU.
- [`src/chrome.md`](src/chrome.md) — Concrete application chrome (`chrome_rail`,
  `chrome_status`, `chrome_shortcuts`), slots, `chrome_workspace` coordination,
  shared `chrome_asset_slot` helper, `cmds.toml` command manifest,
  `~/.locus/locus.cfg` persistence, status logging, and S-expression automation
  scripts.
- [`src/panels.md`](src/panels.md) — Standalone drawers, modals, and secondary views
  (`map`, `scene`, `history`, `assets`, `new_map`, `export`, `prefs`, `showcase`)
  isolated from `editor`.
- [`src/editor.md`](src/editor.md) — Primary `chrome_slot_back` editor canvas
  (`canvas`, `render`), shared left `tool_panel`, and modular `editor_tool_ops`
  vtable isolated from `panels`.
- [`src/session.md`](src/session.md) — Pure headless workspace state hub (`map`,
  `hist_tree`, presets/default layers, `assets_db` + `pick` draft, tool metadata,
  camera/toggles/cursor, and `session_topic_*` emission).
- [`src/ui.md`](src/ui.md) — Retained-state widget toolkit with declarative
  `ui_layout` tree, overlay stack, `ui_scope`/`ui_cmd` dispatch & remapping,
  `ui_str`, focus, and `ui_st` styles.
- [`src/engine.md`](src/engine.md) — GLFW windowed/headless EGL lifecycle, GL 4.5
  DSA SSBO quad/mesh renderer (`render_target`), GPU 2D lighting/shadows
  (`render_light`), hybrid raster/SDF FreeType atlas, embedded HiDPI UI icon atlas
  (`icons`/`render_icon`), one-shot `worker` threads & priority `worker_pool`.
- [`src/utils.md`](src/utils.md) — `arr`, `avlx`, `htable`, `hset`, `bits`,
  `config`/`token`, `json`, `fs`, `mfile`/`mread`, `str`, `image`, `color`, `rng`,
  `err`.

## Common Commands

Pass `-j16` to `make` by default (e.g. `make -j16 check`, `make -j16 test-assets`)
for faster parallel builds and checks.

```sh
make locus                  # Build standalone build/locus binary
make run                    # Build and launch build/locus
make test                   # Build and run TEST suites (default: utils geom map io assets session ui chrome panels editor engine)
make test-<mod>             # Build and run test/<mod>_test.c (e.g. make test-utils)
make san                    # Build and run TEST suites under ASan + UBSan
make san-<mod>              # Build and run a single sanitizer suite (e.g. make san-ui)
make valgrind               # Run TEST suites under Valgrind leak/origin checks
make valgrind-<mod>         # Run a single suite under Valgrind (e.g. make valgrind-utils)
make fuzz                   # Run PRNG fuzz cases (--fuzz --seed random --iters FUZZ_ITERS)
make fuzz-san               # Run PRNG fuzz cases under ASan + UBSan
make fuzz-list              # List fuzz cases across TEST modules
make oracle-deep            # Run multi-threaded zoomed 256x256 3D raytracer lighting oracle
make oracle-deep-fuzz       # Run zoomed multi-threaded deep lighting oracle fuzzer (ORACLE_ITERS=64)
make oracle-deep-loop       # Run time-boxed multi-seed deep lighting oracle loop (scripts/oracle-fuzz.py)
make afl-build              # Build AFL++ instrumented test binaries (afl-gcc-fast)
make afl-<mod> CASE=<case>  # Launch afl-fuzz campaign for a fuzz case
make analyze                # Run gcc -fanalyzer -fsyntax-only across src/ and test/
make check                  # Full pre-review gate: cmds-check, style-check, all, san, valgrind, and analyze
make style-check            # Run all docs/style.md checks across src/ (scripts/check-style.py)
make style-audit            # Run all docs/style.md checks on changed/new src/ files (--changed)
make smells                 # Run advisory LLM code-smell & clone auditor across src/, shaders, test/
make smells-audit           # Run advisory code-smell auditor filtered to changed files (--changed)
make TEST="<mods>" check    # Scoped check for small/localized changes (skips untouched suites)
make shaders                # Validate GLSL 450 shaders with glslang
make icons-fetch            # Fetch pinned upstream icon packs into res/icons/upstream/
make icons                  # Rasterize & pack res/icons/atlas.webp + src/engine/icons_db.{h,c}
make cmds                   # Regenerate src/chrome/cmd_db.{h,c} from src/chrome/cmds.toml
make visual                 # Run delta-checked headless visual review + HTML gallery
make visual-assets          # Generate synthetic SVG test asset packs in build/visual/assets/
make bench                  # Run CPU + headless EGL GPU benchmark suite & record .bench/ trend
make bench-quick            # Fast iteration benchmark run (~10s)
make bench-igpu             # Run engine + editor GPU suites on integrated GPU (--gpu integrated)
make bench-sw               # Run engine + editor GPU suites on Mesa llvmpipe (--gpu software)
make bench-map MAP=<path>   # Benchmark real .locus map or F12 debug dump on discrete GPU
make bench-stat CASE=<case> # FIFO-gated perf stat HW counters (IPC, L1D/LLC/branch miss %)
make bench-flame CASE=<case># FIFO-gated perf record + inferno SVG flamegraph under .bench/flames/
make bench-flame-live       # Hotkey-gated (Ctrl+Shift+F3) live build/locus flamegraph + telemetry
make bench-stat-live        # Hotkey-gated (Ctrl+Shift+F3) live build/locus perf stat + telemetry
make bench-clean            # Wipe ephemeral .bench/{flames,perf,live} (keeps history & latest)
make clean                  # Wipe and recreate build/
./scripts/check-docs.py     # Verify relative Markdown links & algos/*.html SVG/anchor invariants
./scripts/algos.py preview algos/<page>.html  # Extract & render inline SVGs to PNGs via rsvg-convert
```

## Critical Invariants

1. **Unity translation units & centralized includes**: Each module compiles via
   `src/<mod>.c` `#include`-ing `src/<mod>/*.c`, and all `#include`s are managed
   in `src/<mod>.h` and `src/<mod>.c`—not inside `src/<mod>/*.{h,c}` (use
   `<mod>/types.h` to break header cycles). Keep module-internal functions/state `static`.
2. **Naming & style**: Strict `snake_case` everywhere (including constants and
   macros), `#pragma once`, 4-space indentation, `nullptr`, `constexpr`, and
   `mem_*` zero-initializing allocators (`src/common.h`). Group coupled or
   symmetric struct fields (repeated prefixes/suffixes/infixes like
   `start_*`/`end_*`, `*_l`/`*_r`, `in_*`/`out_*`) into nested anonymous
   `struct`s rather than growing flat field lists, and pass existing structs to
   internal helpers instead of unpacking wide parameter lists. Always place
   output parameters (`*out*`) last, return `>= 3` outputs via an output
   `struct *out`, and bundle `4+` shared sibling parameters into a `*_ctx`
   struct. C23 `[[...]]`
   attributes (standard and `[[gnu::...]]`) may be used directly; never write
   raw `__attribute__` or `__builtin_*` in module code—wrap those in `locus_*`
   macros in `src/common.h`.
3. **Container contracts**:
   - `htable` and `hset` forbid key `0` (`assert(key)`).
   - `hset` reallocates in place (`vals[]` flexible array member); **always
     capture returned pointers** (`set = hset_put(set, key)`).
   - `arr(T)` (`{0}` valid empty) manages `{ v, len, cap }`; `arr_cleanup` /
     `arr_free()` frees and resets to `{0}`.
4. **Render layers & clips**: Every `render_*` call must use a layer `<
   render.layers.top`, bracketed by balanced `render_layer_push(n)` /
   `render_layer_pop()` calls, and `render_clip_push()` / `render_clip_pop()`
   calls must balance.
5. **Testing loop**: Tests must be isolated, deterministic (unless fuzzing),
   **silent on pass**, and **verbose on failure** (see [`test/testing.md`](test/testing.md)).
   When adding or changing tests, temporarily mutate the code under test to
   verify the tests fail as expected before finalizing a commit. For small or
   localized edits, scope verification to the affected module(s) (e.g.
   `make test-<mod> san-<mod> valgrind-<mod>`, plus `cmds-check` / `shaders`
   when relevant, or `make TEST="<mods>" check`); reserve full `make check` for
   pre-review/pre-merge gates and cross-cutting changes.
6. **Keep docs current**: Follow [`sync-docs`](.agents/skills/sync-docs/SKILL.md)
   whenever you add/split files, change APIs/GL/build config, fix listed bugs,
   or add skills.
7. **Non-interactive tools & subagent watchdogs**:
   - Never pass multi-line GDB blocks (`commands`/`if`/`while`/`define` ... `end`)
     across separate `-ex` flags (GDB blocks waiting on stdin); use `-x <script>`,
     redirect `< /dev/null`, and set `NotificationTimeoutSeconds` on debug/test
     `run_command` calls.
   - When waiting on long-running subagents (`invoke_subagent`), arm a
     `schedule` watchdog timer (e.g., `DurationSeconds: 600` with
     `TimerCondition` set to the subagent ID or `"any"`), cancelling any old
     timer before spawning a replacement. On trigger, inspect `manage_subagents`
     (`list`) and transcripts to unstick any subagent wedged in
     `waiting_for_dependents` or `waiting_for_input`.
   - **Subagent sandbox hygiene**: Never pass parent brain/artifact paths
     (`<appDataDir>/brain/<parent-id>/...`) to worker subagents to inspect via
     `run_command` (outside the subagent's own sandbox, triggering interactive
     prompts); inline the needed specs in the worker prompt, forbid nested
     `run_workflow` / `invoke_subagent` calls in leaf workers, keep worker
     `run_command` calls strictly inside the repo workspace (`BypassSandbox:
     false`), and revert temporary mutation defects via `edit_file` instead of
     `git checkout` (leaving `git commit` to the parent).
8. **Canvas–Export WYSIWYG parity**: Live editor rendering
   (`editor_canvas_render()`) and offscreen export (`editor_render_level_image()`)
   must stay on the single shared level/lighting/blur-below pipeline (see
   [`src/editor.md`](src/editor.md) Contracts). Never duplicate rendering logic
   for offscreen export; only render target/projection, live performance/caching
   toggles (e.g. `map_light_quality` / Draft mode, tiled `light_cache`,
   persistent RTs), explicit export toggles, and interactive editor overlays may
   differ.

## Workflow Skills

- **Stage execution & human review**: Load [`stage-loop`](.agents/skills/stage-loop/SKILL.md)
  when working through [`docs/todo.md`](docs/todo.md) (branching, `[design]`
  gate, subagent model routing, atomic checkpoints, uncommitted review gate, and
  `--no-ff` merge). Any user question, modification, or simplification re-opens
  the `[design]` gate: update the spec, summarize the delta, and stop until a
  reply whose sole intent is explicit approval.
- **Debugging**: Load [`debug`](.agents/skills/debug/SKILL.md) (routes
  non-trivial bug, fuzz/AFL, hang, and geometric/algorithmic debugging to
  `Model: "Gemini Carbon (High)"`).
- **Pre-gate & on-demand audits**: Load
  [`code-review`](.agents/skills/code-review/SKILL.md) (adaptive Track A
  Correctness—`Gemini Carbon (High)` only for high-complexity targets like
  geometric algorithms and lighting/shaders, `flash` for standard logic,
  `flash_lite` for mechanical code—plus Integration/Reuse, Simplification, and
  Visual on `flash` over `master..<stage>`).
- **Documentation & backlog**: Load [`sync-docs`](.agents/skills/sync-docs/SKILL.md)
  for doc/skill sync and [`backlog`](.agents/skills/backlog/SKILL.md) for adding
  or promoting TODOs and IDEAs.
- **Retrospective & `/learn` escalation**: Whenever `/learn` runs (especially
  before merging a stage), classify every reusable correction into the highest
  practical enforcement layer in order: (1) low-noise mechanical rule in
  [`scripts/check-style.py`](scripts/check-style.py), (2) reusable test/smoke
  invariant in `test/` + [`new-test`](.agents/skills/new-test/SKILL.md) /
  [`new-view`](.agents/skills/new-view/SKILL.md), (3) narrow skill or guide
  ([`docs/style.md`](docs/style.md), [`docs/visual.md`](docs/visual.md),
  `.agents/skills/*`), and (4) `AGENTS.md` only for universal guardrails.

## Engineering Posture

- **Object once on material flaws, never silently override**: Follow user
  instructions—never quietly substitute your own design. If a request has a
  concrete bug, broken invariant, or much simpler alternative, pause and state
  the objection and tradeoff plainly (skip flattery/hedging) before editing; if
  the user confirms their approach, execute it cleanly without re-arguing.
- **No busywork**: *"Clean / no changes needed"* is a good answer. Do not add
  speculative abstractions, wrapper layers, or marginal review nits just to
  produce output.
- **Explicit over implicit, typed over stringly**: Pass context explicitly
  (nullable parameters, `*_init()` callbacks) and let active components consume
  events locally instead of adding ambient global stacks, redundant `*_set_*()`
  setters, or global behavioral flags. Use fixed-width `enum`s for finite
  internal domains (converting to `struct str` only at persistence, CLI, or
  script boundaries), and place shared helpers in the lowest module that uses
  them.
- **Read before claiming**: Never state unread APIs, flags, or file behavior as
  fact—inspect the source/docs first or explicitly mark it unverified.
- **Root causes over band-aids**: Never mask broken invariants with silent
  early returns, widened tolerances, or suppressed warnings; assert internal
  invariants loudly and verify production code before loosening a test.
- **Pause on real ambiguity or failed loops**: Ask before coding when an
  ambiguity materially changes architecture, public APIs, or UI workflows
  (restate intent in your own words and sketch a quick HTML/SVG mock before
  reworking a panel or mode switch); if two debugging attempts fail to cleanly
  resolve a bug, stop patching and re-derive from first principles.
- **Surgical cleanup of `debug/` artifacts**: When cleaning up `debug/`
  screenshots or `F12` dumps after investigating an issue, delete only the exact
  filenames you actually inspected and processed—never wildcard-wipe `debug/*`.
- **Automatic cleanup of core dumps (`core`, `core.*`, `vgcore.*`)**: Always
  remove any `core`, `core.*`, and `vgcore.*` files produced by crashes,
  Valgrind aborts/timeouts, or fuzzing runs once you finish inspecting or
  resolving them—never leave core dumps behind in the workspace.
