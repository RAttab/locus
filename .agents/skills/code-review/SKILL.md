---
name: code-review
description: Three-track pre-gate and on-demand code review checklists for Locus—Track A (Correctness, Safety & Contracts), Track B (Codebase Integration, Reuse, Style & Docs, with mandatory pre-read of `src/utils.md`, `src/common.h`, and module guides), and Track C (Simplification, Decomposition & Structural Clarity). Load when auditing `git log -p master..<stage>` or reviewing substantial changes.
---

# Code Review Checklists (Parallel `pro` Pre-Gate Audits)

Pre-gate review runs as **three parallel `pro` tracks** over `master..<stage>` so correctness/bug hunting, whole-codebase reuse/cohesion, and structural simplification do not compete for attention. All three tracks inspect `git log --stat master..<stage>` and `git diff master..<stage>` (skip line-by-line review of generated `src/engine/glad/gl.{h,c}` except verifying the requested OpenGL version header).

## Track A: Correctness, Safety & Contracts

### 1. C23 Safety, Lifetimes & Numeric Edge Cases
- **Overflow & signedness**: Check signed `int64_t` / `unit` arithmetic (`x + w`, `a - b`, shifts) for UB; prefer `ckd_add`/`ckd_sub`/`ckd_mul` or `double` intermediate math on wide coordinate bounds (`INT64_MIN`/`INT64_MAX`).
- **Non-finite floats**: Check all public float/double entry points (`angle`, `scale`, `radius`, `width`, `uv`, `proj`, `falloff`, `spread`) against `NaN`, `±Inf`, zero, and negative values (never emit non-finite floats into GPU buffers or divide by `<= 0`).
- **Bounds & off-by-one**: Verify capacity asserts (`<= cap` vs `< cap`), `uint32_t`/`GLsizei` count ceilings, buffer/string NUL termination, and zero-length inputs.
- **Container contracts**:
  - `htable` and `hset` never receive key `0` (`assert(key)`).
  - `vec*`, `ring*`, and `hset` return pointers are always captured on mutating calls.
  - `arr(T)` / `strbuf` / `bits` / `mem_alloc*` ownership is paired with cleanup/free on every path (including early error returns).
  - `htable`/`hset` lookups keyed by 64-bit `wyhash` (`str_hash_key()` / `str_hash_key_ci()`) intentionally assume collision-free keys at Locus's scale (see `src/utils/hash.h`); do **not** flag omitted string-equality collision fallbacks.
- **Control flow bugs**: Watch for accidental short-circuiting of side-effectful calls (`if (a_event() || b_event())`), missing `break`s, or stale state across reset/re-init cycles.
- **Silent invariant masking**: Flag defensive guards (`if (!cap) return;`, silent no-ops that discard completed work) hiding broken or impossible internal states instead of `assert(...)` (per `docs/style.md`).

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
- `ui_panel_render()` and all widgets balance their own `render_layer_push/pop` and `render_clip_push/pop`.
- Focusable widgets register in `ui_focus` in logical Tab order and hide cleanly when inactive/switched tabs.
- `ux_*_elem()` returns `rect_nil()` when hidden and accurate `w.r` when visible; `ux_view_str` / `ux_view_parse` stay symmetric.
- `struct ux_<name>` groups all `ui_*` widgets (including `panel`) inside an anonymous `struct { ... } ui;` member, separate from view/domain state.
- Flag one-off per-widget `s.*` color/style overrides inside `src/ux/`; repeated visual states belong in shared `ui_st` presets (`src/ui/ui_style.c`) or dedicated `ui_*` widgets.
- 1px borders align on pixel centers (use `render_rect` fills/strokes rather than integer-boundary `render_line` hairlines) and look crisp at both 1× and 2× HiDPI.
- Scrollable grid/list widgets reserve `ui_scroll_track_w()` up front and call `ui_scroll_set_area()` once per layout pass—never twice with changing widths (which drops columns on scrollbar appearance and destructively clamps `scroll.off`).

### 4. Testing, Fuzzing & Valgrind Hygiene
- Every new/changed behavior has deterministic tests and headless GL pixel assertions (not just CPU struct checks) covering boundary inputs, negative/error paths, and non-default options/formats.
- Fuzz harnesses call `test_fuzz_open()` (`__AFL_INIT()`) **before** multi-threaded EGL/Mesa init (`engine_init_headless()`), bound persistent-loop caches, and clean temp dirs.
- Any `locus.supp` additions are narrowly scoped to verified external driver frames (e.g., `obj:*/libgallium-*.so`), never masking Locus uninitialized reads or leaks.

### Track A Output Format
Return a concise, prioritized report with **only real, actionable findings** (cite `path:line` and concrete fix; omit or state clean in one line if empty):
1. **Critical / Bug** — correctness, crash, UB, leak, visual/color corruption.
2. **Moderate / Edge Case** — boundary failure, missing coverage, non-trivial contract risk.
3. **Minor / Test & Hygiene** — test, fuzz, or Valgrind polish.

## Track B: Codebase Integration, Reuse, Style & Docs

### 0. Mandatory Pre-Read (Before Inspecting the Diff)
Do **not** rely on memory of what utilities exist. Before reading `git diff master..<stage>`, read:
- [`src/utils.md`](../../../src/utils.md) and [`src/common.h`](../../../src/common.h).
- [`docs/style.md`](../../../docs/style.md).
- `src/<mod>.md` for every touched module and its direct dependencies (`src/geom.md`, `src/assets.md`, `src/engine.md`, `src/ui.md`, `src/ux.md`, `src/editor.md`, `src/locus.md` as applicable).

### 1. Diff Inventory & Internal Library Reuse
Explicitly inventory every new container, scratch buffer, flag/mask array, tree/map/set, parser, math/float/bit helper, string builder, allocator, or file/I/O loop introduced in the diff, and cross-check each against `src/utils.md`, `src/common.h`, and sibling modules. Flag concrete anti-patterns:
- **Bool / flag arrays**: `arr(uint8_t)`, `arr(bool)`, `bool *`, or manual byte-flag arrays → replace with `struct bits` (`utils/bits.h`).
- **Containers & algorithms**: hand-rolled trees, hash maps/sets, rings, growable string buffers, sorting/dedup loops, or raw `malloc`/`realloc` → replace with `avlx.h`, `htable`, `hset`, `ring*`, `str`/`strbuf`, `arr_sort`/`arr_unique`, `mem_*`.
- **Strings (`char *` / `const char *`)**: audit every new `char *` / `const char *` field, parameter, and return value for replacement with `struct str` (non-owning slice) or `struct strbuf` (owned/mutable buffer); flag raw C-strings whenever callers re-measure with `strlen`/`make_str_cstr*` or duplicate into heap buffers outside C/OS FFI boundaries or literal-only opts.
- **Common helpers & bitops**: hand-rolled clamps/min/max/swap, repeated `isfinite(...)` chains, manual padding arrays (`uint8_t _pad[...]`), raw bit-mask alignment checks/round-ups (`& 7U`), or bit-twiddling/ceil-div/saturating math → replace with `locus_min`/`locus_max`/`locus_bound`/`locus_xchg`/`locus_pad`, `f32_is_pos`/`f64_all_finite`, `is_aligned`/`is_aligned_ptr`/`align_up`, `u64_pop`/`clz`/`ctz`/`ceil_div`/`*_saturate_add`, or `<stdckdint.h>`.
- **I/O, parsing, color & RNG**: raw syscalls, `fopen`, manual `mmap`, fd-read loops for read-only binary formats, manual little/big-endian byte-shift readers, ad-hoc parsers/formatters, or duplicate sRGB/premul math → replace with `fs`/`mfile_*`/`mread_*` (`<endian.h>` helpers), `config`/`token` (persisted files under `~/.locus/*.cfg` via `config_splice_form`), `image_*`, `color` (`rgba_*`, `srgb_*`), `rng_*`, `errf`/`failf`.
- **Cross-module & intra-module reuse**: flag `>= 2` copies of ray-casts, comparators, normalization frames, projections, or cleanup loops across sibling `.c` files (extract to `<mod>/types.h` or `<mod>/util.c`), reuse `geom` (`pt2_*`, `rect2_*`, `mesh*`, `curve_*`, `path_*`, `poly_*`), `engine` (`engine_area`/`viewport`/`scale`, `render_proj`), and `ui` (`ui_layout*`, `ui_focus*`, `ui_str*`), and flag general-purpose data structures embedded in a domain module that belong in `src/utils/`.

### 2. Style Compliance
- Verify [`docs/style.md`](../../../docs/style.md): centralized `#include`s in `src/<mod>.{h,c}` (none inside `src/<mod>/*.{h,c}`), strict `snake_case`, `#pragma once`, `constexpr`, `nullptr`, `sizeof(var)`/`sizeof(*ptr)` over `sizeof(type)` when a variable is in scope, nested anonymous structs for coupled state, explicit `{ mutex_guard(...); ... }` blocks for mutex critical sections, section banners, and explanatory comments on non-trivial math/algorithms (cross-referencing `algos/` and citing source papers/specs where applicable).
- For any new or modified GLSL shader (`res/shaders/*`), explicitly verify it matches the commenting density and structure of [`res/shaders/quad_prim.frag`](../../../res/shaders/quad_prim.frag): file header with spaces/papers, unit tags on every uniform/SSBO/varying/output, 80-column section banners, helper doc comments, and conceptual step comments through multi-step math. Flag under-commented shaders as actionable findings.

### 3. Documentation & Skill Sync
- Run the **Change → Affected Docs Matrix** in [`sync-docs`](../sync-docs/SKILL.md) and confirm `./scripts/check-docs.sh` passes with zero broken links and zero stale symbol/version references.

### Track B Output Format
Treat codebase cohesion and idiomatic reuse as first-class findings—do **not** self-censor wrong-primitive or duplication findings just because the code is memory-safe. Cite exact `path:line` and concrete replacement/refactor:
1. **Missed Reuse / Wrong Primitive** — what was written, which `utils`/`common`/module primitive replaces it, or what should be extracted to `src/utils/` / `<mod>/util.c`.
2. **Style & Docs** — `docs/style.md` violations and `sync-docs` drift.

## Track C: Simplification, Decomposition & Structural Clarity

Runs in parallel during pre-gate review (and can also be invoked standalone on demand against any existing module outside a stage diff). Focus exclusively on making the code smaller, flatter, and easier to read without changing behavior—plus surfacing optional cuts with explicit tradeoffs.

### 1. Structural Footprint & Decomposition
- Inventory file and function line counts across all touched `.c` files:
  - Flag functions `> ~60` lines or control-flow nesting `> 3` levels that flatten cleanly via early returns or helper extraction.
  - Flag numbered step comments (`// 1.`, `// 2.`) or repeated inline idioms that belong in small named `static` helpers.
  - Flag single `.c` files `> ~700` lines that split cleanly by phase (e.g., prep/quant/sweep/chain).

### 2. File Organization & Symbol Placement
- Audit every split component (`<stem>.c` + `<stem>_<part>.c`) in the unity TU to verify types, helpers, and public entry points live in the file that logically owns them rather than wherever `#include` order happened to expose them:
  - Core state structs, shared progress/lifecycle helpers, and public `<stem>_*` API functions belong in `<stem>.c` (or `ux/<view>/ui.c` for multi-file UX views matching `ux/showcase/ui.c`), not parked in a helper/phase sub-file that does not use them.
  - Companion split files use consistent `<stem>_<part>.c` naming (not unrelated prefixes) and order `#include`s in `src/<mod>.c` to minimize cross-file forward declarations; flag dead or unrelated forward-declaration blocks at the top of sub-files.

### 3. Redundancy, Indirection & Speculative Complexity
- Flag dead parameters, unreachable/redundant branches, single-use wrapper structs or unnecessary indirection, duplicated micro-loops/predicates within a module, and unexplained magic tolerances.
- Flag speculative fast-paths or premature caching/optimizations whose complexity outweighs their measured benefit—move these to **Optional Cuts** with an explicit tradeoff.
- Do **not** flag test-only helpers or general-purpose module utilities that keep unit/fuzz tests cleaner and simpler as dead code or Optional Cuts; code that serves test clarity and completeness is valid and intentionally kept.

### Track C Output Format
Return a concise, actionable simplification blueprint citing exact `path:line`:
1. **Behavior-Preserving Simplifications** — concrete helper extractions, phase splits, control-flow flattening, or dead-code/indirection removals ready to fold directly into `<stage>`.
2. **Optional Cuts** — a compact table (`Change`, `LOC Saved`, `Perf / Correctness Tradeoff`) for higher-leverage cuts requiring a human or coordinator call.

*(Standalone on-demand mode: when asked to simplify an existing module outside pre-gate review, pause for human approval on the blueprint + Optional Cuts table, sequence the approved work into `[hydrogen]`/`[neon]` checkpoints, and verify each against `make all san analyze`, `make valgrind-<mod>`, `fuzz-san`, and any saved AFL++ seed corpus.)*
