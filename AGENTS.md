# Locus — Agent Context & Guide

Locus is a native Linux x86-64 TTRPG map-making desktop tool written in modern
GNU C (`-std=gnu23` / C23+, GCC only) and OpenGL 4.3. It compiles as unity
translation units into a **single portable executable** (`build/locus`) with all
fonts and shaders baked into `.rodata` via C23 `#embed`.

> **Heritage / Git Reference**: Locus was extracted from **Legion**, preserved
> in local git history at commit `12e8300` (`259a73d~1`). When an architectural
> choice, unused hook, or gutted interface looks puzzling, inspect git history
> (`git show 12e8300:<path>`) for the original context.

## Documentation Map

Read only what your task requires:

- **Vision & scope**: [`docs/project.md`](docs/project.md) — Core map tools
  (areas, lines, objects, texts, lighting/shadows), layers, and asset DB.
- **System overview**: [`docs/architecture.md`](docs/architecture.md) — File
  tree, module DAG, unity build layout, worker threads, frame loop, headless EGL
  capture, and coordinate spaces.
- **Build & dependencies**: [`docs/build.md`](docs/build.md) — Make targets,
  system libs (`glfw3`, `opengl`, `egl`, `freetype2`, `libpng`, `libwebp`,
  `libturbojpeg`), and C23 `#embed` asset baking.
- **C & Make conventions**: [`docs/style.md`](docs/style.md) — Naming, bracing,
  allocator/container idioms, and recommended C23/GCC extensions.
- **Documentation rules**: [`docs/copy.md`](docs/copy.md) — Terse, present-tense
  maintenance rules.
- **Working list & backlog**: [`docs/todo.md`](docs/todo.md) — Ordered
  `[design]` / `[neon]` / `[hydrogen]` foundation stages, audited bugs, and
  editor roadmap.
- **Testing rules**: [`test/testing.md`](test/testing.md) — Isolated suites,
  parameterized `check_*` helpers, fuzz/AFL harness, mandatory failure
  assertions, and Valgrind.
- **Embedded assets**: [`res/res.md`](res/res.md) — Fonts, GLSL 430 shaders,
  and RLE TGA texture loader constraints.
- **Workspace skills**: Task playbooks in `.agents/skills/`:
  [`new-test`](.agents/skills/new-test/SKILL.md),
  [`add-resource`](.agents/skills/add-resource/SKILL.md),
  [`new-view`](.agents/skills/new-view/SKILL.md), and
  [`ui-capture`](.agents/skills/ui-capture/SKILL.md).

### Submodule Guides

- [`src/locus.md`](src/locus.md) — CLI parsing and windowed/headless startup/shutdown sequence.
- [`src/editor.md`](src/editor.md) — Hierarchical 32-bit `coord` world space, `coord_scale` zoom, and map model.
- [`src/ux.md`](src/ux.md) — Concrete application views/interfaces (toolbar, slots, S-expression automation scripts), and status logging.
- [`src/ui.md`](src/ui.md) — Retained-state, immediate-layout proportional widget toolkit, `ui_layout`, `ui_str`, focus, and `ui_st` styles.
- [`src/engine.md`](src/engine.md) — GLFW windowed/headless EGL lifecycle, batched Z-layer OpenGL 4.3 renderer (`render_target`), hybrid raster/SDF FreeType atlas, one-shot `worker` threads.
- [`src/utils.md`](src/utils.md) — `arr`, `vec*`, `ring*`, `htable`, `hset`, `bits`, `heap`, `save*`, `config`/`token`, `fs`, `str`, `image`, `color`, `rng`, `err`.

## Common Commands

```sh
make locus                  # Build standalone build/locus binary
make run                    # Build and launch build/locus
make test                   # Build and run TEST suites (default: utils ui engine ux)
make test-<mod>             # Build and run test/<mod>_test.c (e.g. make test-utils)
make san                    # Build and run TEST suites under ASan + UBSan
make san-<mod>              # Build and run a single sanitizer suite (e.g. make san-ui)
make valgrind               # Run TEST suites under Valgrind leak/origin checks
make valgrind-<mod>         # Run a single suite under Valgrind (e.g. make valgrind-utils)
make fuzz                   # Run PRNG fuzz cases (--fuzz --seed random --iters FUZZ_ITERS)
make fuzz-san               # Run PRNG fuzz cases under ASan + UBSan
make fuzz-list              # List fuzz cases across TEST modules
make afl-build              # Build AFL++ instrumented test binaries (afl-gcc-fast)
make afl-<mod> CASE=<case>  # Launch afl-fuzz campaign for a fuzz case
make analyze                # Run gcc -fanalyzer -fsyntax-only across src/ and test/
make check                  # Full pre-review gate: all, san, valgrind, and analyze
make shaders                # Validate GLSL 430 shaders with glslang
make clean                  # Wipe and recreate build/
```

## Critical Invariants

1. **Unity translation units & centralized includes**: Each module compiles via
   `src/<mod>.c` `#include`-ing `src/<mod>/*.c`, and all `#include`s are managed
   in `src/<mod>.h` and `src/<mod>.c`—not inside `src/<mod>/*.{h,c}` (use
   `<mod>/types.h` to break header cycles). Keep module-internal functions/state `static`.
2. **Naming & style**: Strict `snake_case` everywhere (including constants and
   macros), `#pragma once`, 4-space indentation, `nullptr`, `constexpr`, and
   `mem_*` zero-initializing allocators (`src/common.h`). C23 `[[...]]`
   attributes (standard and `[[gnu::...]]`) may be used directly; never write
   raw `__attribute__` or `__builtin_*` in module code—wrap those in `locus_*`
   macros in `src/common.h`.
3. **Container contracts**:
   - `htable` and `hset` forbid key `0` (`assert(key)`).
   - `vec*`, `ring*`, and `hset` reallocate in place (`vals[]` flexible array
     member); **always capture returned pointers** (`v = vec64_append(v, x)`).
   - `arr(T)` (`{0}` valid empty) manages `{ v, len, cap }`; `arr_cleanup` /
     `arr_free()` frees and resets to `{0}`.
4. **Render layers & clips**: Every `render_*` call must use a layer `<
   render.layers.top`, bracketed by balanced `render_layer_push(n)` /
   `render_layer_pop()` calls (note: `ui_panel_render()` leaves 3 layers pushed
   for `ux_render()` to pop), and `render_clip_push()` / `render_clip_pop()`
   calls must balance.
5. **Testing loop**: Tests must be isolated, deterministic (unless fuzzing),
   **silent on pass**, and **verbose on failure** (see [`test/testing.md`](test/testing.md)).
   When adding or changing tests, temporarily mutate the code under test to
   verify the tests fail as expected before finalizing a commit.
6. **Keep docs current**: Update the relevant `src/<mod>.md` and [`docs/todo.md`](docs/todo.md)
   whenever you fix listed bugs, add files, or change module behavior.

## Stage Execution & Human Review Protocol

Work through [`docs/todo.md`](docs/todo.md) one stage per session (start fresh
sessions between stages to keep context lean).

### Model & Subagent Routing (Token-Budget Policy)

Delegate sub-tasks into clean-context subagents (`invoke_subagent` or
`run_workflow`) explicitly pinned to the tier matching their tag in
[`docs/todo.md`](docs/todo.md) so multi-turn compile/test/mutation loops do not
bloat the main conversation context:

- **`[hydrogen]` -> `Model: "flash_lite"`**: Mechanical file/code deletions,
  include sweeps, lifecycle renames, C23 keyword/attribute passes, formatting.
- **`[neon]` -> `Model: "flash"`**: Nontrivial implementation, build/Makefile
  wiring, bug fixes, unit tests, and mutation verification (use
  `Workspace: "share"` when fanning out disjoint modules in parallel).
- **`[design]` & Pre-Gate Audit -> `Model: "pro"` (Carbon)**: Architectural
  design specs/tradeoffs and the single-shot pre-review diff audit.

### Per-Stage Loop

Each stage heading in [`docs/todo.md`](docs/todo.md) starts with a short,
descriptive name representing the work (e.g. `Render`, `Editor`). Use its
lowercase form (`<stage>`, e.g. `render`) for branch names and its capitalized
form (`<Stage>: <summary>`, e.g. `Render: add SDF rounded-rect primitive`) as
the prefix for every commit in that stage.

1. **Branch**: Create `<stage>` from `master` (`git checkout -b <stage> master`).
2. **Design Gate (`[design]` tasks)**: Before implementing `[design]` items,
   propose credible alternatives with concise tradeoff analysis plus concrete
   header declarations and sample call-site code demonstrating API ergonomics.
   **Pause for human approval** before migrating call sites.
3. **Atomic Sub-Task Checkpoints**: Execute sub-tasks via their tagged subagent
   tier (`flash_lite` / `flash`):
   - Implement -> write/update silent, deterministic tests -> temporarily mutate
     code under test to confirm failure + diagnostics -> revert mutation
     (`git checkout -- <file>`) -> run `make check` -> remove completed items
     from `docs/todo.md` (delete the stage section once empty) and update
     affected docs/`src/<mod>.md`/skills -> create an **atomic commit** on
     `<stage>` prefixed with `<Stage>: ...`.
4. **Single-Shot `pro` Pre-Gate Audit**: On non-trivial implementation stages
   (skip on pure deletion or formatting stages), once `make check` passes, spawn
   one clean-context `research` subagent with `Model: "pro"` to audit
   `git log -p master..<stage>` for subtle C logic/lifetime/signedness bugs,
   missed opportunities to reuse internal Locus libraries (`utils`
   `str_*`/`strbuf_*`/`mfile_*`/`arr*`/`config`, `engine`, `ui`) instead of
   hand-rolled loops or raw syscalls, missing boundary test cases,
   [`docs/style.md`](docs/style.md) drift, and documentation/skill drift
   (`AGENTS.md`, `docs/*.md`, `src/*.md`, `res/res.md`, `test/testing.md`, and
   `.agents/skills/*/SKILL.md` stay aligned with the stage's changes). Fold any
   real fixes into the atomic commits and re-run `make check`.
5. **Code Review Gate (Uncommitted Working Tree)**: Once green:
   ```sh
   git branch -f <stage>-draft HEAD
   git reset master
   ```
   **Pause for human review** so the user can inspect and edit all stage changes
   as uncommitted working-tree changes in their editor. Include a prioritized
   list of high-signal review targets in the summary (production behavior
   changes, complex state machines/invariants, and tricky edge cases) versus
   mechanical edits that are safe to skim.
6. **Restore Atomic Commits & Merge (`--no-ff`)**: After human approval:
   - Stage the working tree (`git add -A`) and inspect
     `git diff --cached <stage>-draft` so new files are tracked and manual
     editor tweaks made during review are never clobbered:
     - **If diff is empty**: restore the atomic commits cleanly via
       `git reset --hard <stage>-draft`.
     - **If user edited files**: fold that diff into the corresponding atomic
       commit(s) on `<stage>-draft`, point `<stage>` to the updated tip,
       and re-run `make check`.
   - Merge into `master` keeping an explicit stage merge commit, then clean up:
     ```sh
     git checkout master
     git merge --no-ff <stage>
     git branch -d <stage> <stage>-draft
     ```
