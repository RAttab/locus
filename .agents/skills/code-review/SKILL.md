---
name: code-review
description: Two-track pre-gate and on-demand code review checklists for Locus—Track A (Correctness, Safety & Contracts) and Track B (Codebase Integration, Reuse & Structure, with mandatory pre-read of `src/utils.md`, `src/common.h`, and module guides)—plus on-demand Simplify Pass mode. Load when auditing `git log -p master..<stage>` or reviewing substantial changes.
---

# Code Review Checklists (Parallel `pro` Pre-Gate Audits)

Pre-gate review runs as **two parallel `pro` tracks** over `master..<stage>` so correctness/bug hunting and whole-codebase reuse/cohesion do not compete for attention. Both tracks inspect `git log --stat master..<stage>` and `git diff master..<stage>` (skip line-by-line review of generated `src/engine/glad/gl.{h,c}` except verifying the requested OpenGL version header).

## Track A: Correctness, Safety & Contracts

### 1. C23 Safety, Lifetimes & Numeric Edge Cases
- **Overflow & signedness**: Check signed `int64_t` / `unit` arithmetic (`x + w`, `a - b`, shifts) for UB; prefer `ckd_add`/`ckd_sub`/`ckd_mul` or `double` intermediate math on wide coordinate bounds (`INT64_MIN`/`INT64_MAX`).
- **Non-finite floats**: Check all public float/double entry points (`angle`, `scale`, `radius`, `width`, `uv`, `proj`, `falloff`, `spread`) against `NaN`, `±Inf`, zero, and negative values (never emit non-finite floats into GPU buffers or divide by `<= 0`).
- **Bounds & off-by-one**: Verify capacity asserts (`<= cap` vs `< cap`), `uint32_t`/`GLsizei` count ceilings, buffer/string NUL termination, and zero-length inputs.
- **Container contracts**:
  - `htable` and `hset` never receive key `0` (`assert(key)`).
  - `vec*`, `ring*`, and `hset` return pointers are always captured on mutating calls.
  - `arr(T)` / `strbuf` / `bits` / `mem_alloc*` ownership is paired with cleanup/free on every path (including early error returns).
- **Control flow bugs**: Watch for accidental short-circuiting of side-effectful calls (`if (a_event() || b_event())`), missing `break`s, or stale state across reset/re-init cycles.

### 2. OpenGL 4.5, Shaders & Color-Space Invariants
- **Color space & premultiplied alpha**:
  - Color targets (`srgb8`) and linear HDR targets (`rgba16f`) both convert `struct rgba` inputs via sRGB→linear premultiplied on draw and clear (`glClearColor`), and un-premultiply properly in `render_target_read()`.
  - `render_blend_add` does not blow past `alpha = 1.0` on floating-point `rgba16f` targets.
  - Multi-element shapes (e.g., fill + stroke) render in a single quad or composite cleanly under all blend modes (`over`, `add`, `mul`, `erase`, `copy`) without double-blending AA edges.
- **ABI & GLSL layout**:
  - Every CPU struct uploaded to SSBO/VBO (`gpu_quad`, `gpu_mesh_vert`) has a `static_assert(sizeof(...) == ...)` matching GLSL `std430` / vertex attrib formats, and shader `const uint` discriminants/flag bits match C enums.
  - Shaders validate under `make shaders` (`glslang --glsl-version 450`).
- **GL lifecycle & state hygiene**:
  - `glDetachShader` before `glDeleteShader`; every `glCreate*`/`glGen*` resource has a matching `glDelete*` on close/resize.
  - Layer, clip, projection, and pass stacks balance cleanly; `glScissor` subtracts non-zero `area.{x,y}` origins; nested `render_target_begin/end` preserves outer pass state and restores FBO + viewport.

### 3. UI / UX & Event Contracts
- `ui_panel_render()` leaves 3 layers pushed for `ux_render()` to pop; all other widgets balance their own `render_layer_push/pop` and `render_clip_push/pop`.
- Focusable widgets register in `ui_focus` in logical Tab order and hide cleanly when inactive/switched tabs.
- `ux_*_elem()` returns `rect_nil()` when hidden and accurate `w.r` when visible; `ux_view_str` / `ux_view_parse` stay symmetric.
- 1px borders align on pixel centers (use `render_rect` fills/strokes rather than integer-boundary `render_line` hairlines) and look crisp at both 1× and 2× HiDPI.

### 4. Testing, Fuzzing & Valgrind Hygiene
- Every new/changed behavior has deterministic tests and headless GL pixel assertions (not just CPU struct checks) covering boundary inputs, negative/error paths, and non-default options/formats.
- Fuzz harnesses call `test_fuzz_open()` (`__AFL_INIT()`) **before** multi-threaded EGL/Mesa init (`engine_init_headless()`), bound persistent-loop caches, and clean temp dirs.
- Any `locus.supp` additions are narrowly scoped to verified external driver frames (e.g., `obj:*/libgallium-*.so`), never masking Locus uninitialized reads or leaks.

### Track A Output Format
Return a concise, prioritized report with **only real, actionable findings** (cite `path:line` and concrete fix; omit or state clean in one line if empty):
1. **Critical / Bug** — correctness, crash, UB, leak, visual/color corruption.
2. **Moderate / Edge Case** — boundary failure, missing coverage, non-trivial contract risk.
3. **Minor / Test & Hygiene** — test, fuzz, or Valgrind polish.

## Track B: Codebase Integration, Reuse & Structure

### 0. Mandatory Pre-Read (Before Inspecting the Diff)
Do **not** rely on memory of what utilities exist. Before reading `git diff master..<stage>`, read:
- [`src/utils.md`](../../../src/utils.md) and [`src/common.h`](../../../src/common.h).
- [`docs/style.md`](../../../docs/style.md).
- `src/<mod>.md` for every touched module and its direct dependencies (`src/geom.md`, `src/engine.md`, `src/ui.md`, `src/ux.md`, `src/editor.md`, `src/locus.md` as applicable).

### 1. Diff Inventory & Internal Library Reuse
Explicitly inventory every new container, scratch buffer, flag/mask array, tree/map/set, parser, math/float/bit helper, string builder, allocator, or file/I/O loop introduced in the diff, and cross-check each against `src/utils.md`, `src/common.h`, and sibling modules. Flag concrete anti-patterns:
- **Bool / flag arrays**: `arr(uint8_t)`, `arr(bool)`, `bool *`, or manual byte-flag arrays → replace with `struct bits` (`utils/bits.h`).
- **Containers & algorithms**: hand-rolled trees, hash maps/sets, rings, heaps, growable string buffers, sorting/dedup loops, or raw `malloc`/`realloc` → replace with `avlx.h`, `htable`, `hset`, `ring*`, `heap`, `str`/`strbuf`, `arr_sort`/`arr_unique`, `mem_*`.
- **Common helpers & bitops**: hand-rolled clamps/min/max/swap, repeated `isfinite(...)` chains, or bit-twiddling/ceil-div/saturating math → replace with `locus_min`/`locus_max`/`locus_bound`/`locus_xchg`, `f32_is_pos`/`f64_all_finite`, `u64_pop`/`clz`/`ctz`/`ceil_div`/`*_saturate_add`, or `<stdckdint.h>`.
- **I/O, parsing, color & RNG**: raw syscalls, `fopen`, manual `mmap`, ad-hoc parsers/formatters, or duplicate sRGB/premul math → replace with `fs`/`mfile_*`, `config`/`token`, `image_*`, `color` (`rgba_*`, `srgb_*`), `rng_*`, `errf`/`failf`.
- **Cross-module & intra-module reuse**: flag `>= 2` copies of ray-casts, comparators, normalization frames, projections, or cleanup loops across sibling `.c` files (extract to `<mod>/types.h` or `<mod>/util.c`), reuse `geom` (`pt2_*`, `rect2_*`, `mesh*`, `curve_*`, `path_*`, `poly_*`), `engine` (`engine_area`/`viewport`/`scale`, `render_proj`), and `ui` (`ui_layout*`, `ui_focus*`, `ui_str*`), and flag general-purpose data structures embedded in a domain module that belong in `src/utils/`.

### 2. Structural Footprint & Style Compliance
- Inventory file/function line counts across touched `.c` files: flag functions `> ~60` lines, nesting `> 3` levels, numbered step comments (`// 1.`, `// 2.`) that should be named `static` helpers, single `.c` files `> ~700` lines that split cleanly by phase, and unexplained magic tolerances or speculative fast-paths.
- Verify [`docs/style.md`](../../../docs/style.md): centralized `#include`s in `src/<mod>.{h,c}` (none inside `src/<mod>/*.{h,c}`), strict `snake_case`, `#pragma once`, `constexpr`, `nullptr`, section banners, flat control flow, and explanatory comments on non-trivial math/algorithms (cross-referencing `algos/` where applicable).

### 3. Documentation & Skill Sync
- Run the **Change → Affected Docs Matrix** in [`sync-docs`](../sync-docs/SKILL.md) and confirm `./scripts/check-docs.sh` passes with zero broken links and zero stale symbol/version references.

### Track B Output Format
Treat codebase cohesion and idiomatic reuse as first-class findings—do **not** self-censor wrong-primitive or duplication findings just because the code is memory-safe. Cite exact `path:line` and concrete replacement/refactor:
1. **Missed Reuse / Wrong Primitive** — what was written, which `utils`/`common`/module primitive replaces it, or what should be extracted to `src/utils/` / `<mod>/util.c`.
2. **Structural / Readability** — oversized files/functions, deep nesting, duplication, or speculative complexity with concrete split/extraction steps.
3. **Style & Docs** — `docs/style.md` violations and `sync-docs` drift.

## Simplify Pass Mode (On-Demand `pro` Refactor Audit)
When asked to simplify a complex module outside the normal pre-gate audit:
1. Run Track B's file/function line-count, duplication, and reusable-utility inventory across the target module.
2. Produce a 100% behavior-preserving phase-split & helper-extraction blueprint plus a separate **Optional Cuts** table (LOC saved vs. perf/correctness tradeoff) and sequenced `[hydrogen]`/`[neon]` handoff checkpoints.
3. Pause for human approval, then verify every handoff checkpoint against `make all san analyze`, `make valgrind-<mod>`, `fuzz-san`, and any saved AFL++ seed corpus.
