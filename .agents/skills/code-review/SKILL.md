---
name: code-review
description: Three-track pre-gate and on-demand code review checklists for Locus—Track A (Correctness, Safety & Contracts), Track B (Codebase Integration, Reuse, Style & Docs, with mandatory pre-read of `src/utils.md`, `src/common.h`, and module guides), and Track C (Simplification, Decomposition & Structural Clarity). Load when auditing `git log -p master..<stage>` or reviewing substantial changes.
---

# Code Review Checklists (Parallel `pro` Pre-Gate Audits)

Pre-gate review runs as **parallel `pro` tracks** over `master..<stage>` so correctness/bug hunting, whole-codebase reuse/cohesion, and structural simplification do not compete for attention. All tracks inspect `git log --stat master..<stage>` and `git diff master..<stage>` (skip line-by-line review of generated `src/engine/glad/gl.{h,c}` except verifying the requested OpenGL version header).

- **Shard Track A on large diffs**: When `master..<stage>` exceeds `~1,500` LOC or spans multiple independent subsystems, fan out **Track A** into parallel subsystem/file slices (`~400–800` LOC each) alongside Track B and Track C so deep edge cases are not diluted by diff size.
- **Anti-oscillation & follow-up stop rules**: Pass prior fix commit SHAs as read-only constraints to every follow-up pass—never revert, rename, or re-split prior choices without a concrete bug or written rule violation. Each track stops independently:
  - **Track A**: stop once a pass reports zero Critical/Moderate findings.
  - **Tracks B & C**: re-run on follow-up passes only over code newly added or substantially reshaped by prior fixes (not already-settled files), and stop as soon as a pass returns `Clean — no actionable findings` (or only dropped taste/lateral items).

## Track A: Correctness, Safety & Contracts

### 1. C23 Safety, Lifetimes & Numeric Edge Cases
- **Overflow & signedness**: Check signed `int64_t` / `unit` arithmetic (`x + w`, `a - b`, shifts) for UB; prefer `ckd_add`/`ckd_sub`/`ckd_mul` or `double` intermediate math on wide coordinate bounds (`INT64_MIN`/`INT64_MAX`).
- **Floating-point & extreme numeric regimes**: Check all public float/double entry points (`angle`, `scale`, `radius`, `width`, `uv`, `proj`, `falloff`, `spread`, coordinates, distances) against `NaN`, `±Inf`, zero, negative values, signed `-0.0` normalization, **subnormals** (`< DBL_MIN` / `< FLT_MIN`, e.g., squared distances underflowing to `0.0`), and **near-overflow scales** (`±1e308` / `±1e38` squaring, subtraction, `hypot`, or `fma`). Never emit non-finite floats into GPU buffers or divide by `<= 0`.
- **Bounds & off-by-one**: Verify capacity asserts (`<= cap` vs `< cap`), `uint32_t`/`GLsizei` count ceilings, buffer/string NUL termination, and zero-length inputs.
- **Concurrency, lifecycle, rollback & re-entrancy**: Check lazy/global init and teardown ordering and locking; check undo/revert paths for ABA slot/handle aliasing and partial-rollback atomicity; check callback/hook lists for mutation or removal during iteration.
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
- `chrome_*_elem()` returns `rect_nil()` when hidden and accurate `w.r` when visible; `chrome_view_str` / `chrome_view_parse` stay symmetric.
- `struct panels_<name>` / `struct chrome_<name>` groups all `ui_*` widgets (including `panel`) inside an anonymous `struct { ... } ui;` member, separate from view/domain state.
- Flag one-off per-widget `s.*` color/style overrides inside `src/{chrome,panels,editor}/`; repeated visual states belong in shared `ui_st` presets (`src/ui/ui_style.c`) or dedicated `ui_*` widgets.
- **Scheduled wakeups (`engine_wake_at`)**: `engine_loop()` clears `engine.wake.next` every frame; verify every timed/expiring view or banner re-arms `engine_wake_at(deadline)` on every frame while active (one-shot arming stalls if any earlier event/wake runs before expiry).
- 1px borders align on pixel centers (use `render_rect` fills/strokes rather than integer-boundary `render_line` hairlines) and look crisp at both 1× and 2× HiDPI.
- Scrollable grid/list widgets reserve `ui_scroll_track_w()` up front and call `ui_scroll_set_area()` once per layout pass—never twice with changing widths (which drops columns on scrollbar appearance and destructively clamps `scroll.off`).

### 4. Testing, Fuzzing & Valgrind Hygiene
- Every new/changed behavior has deterministic tests and headless GL pixel assertions (not just CPU struct checks) covering boundary inputs, negative/error paths, and non-default options/formats.
- Fuzz harnesses call `test_fuzz_open()` (`__AFL_INIT()`) **before** multi-threaded EGL/Mesa init (`engine_init_headless()`), bound persistent-loop caches, and clean temp dirs.
- Interactive/UI fuzz harnesses populate realistic non-empty backing fixtures (not `nullptr`/empty stores that bypass real UI/canvas interactions).
- Any `locus.supp` additions are narrowly scoped to verified external driver frames (e.g., `obj:*/libgallium-*.so`), never masking Locus uninitialized reads or leaks.

### Track A Output Format
Audit every touched function systematically without capping finding count to appear brief; keep each entry terse and concrete. Cite `path:line`, the exact failing input/sequence or violated invariant, and a concrete fix (every accepted fix adds a regression test that fails before the fix). Returning **`Clean — no actionable findings`** is valid and preferred when nothing real is broken:
1. **Critical / Bug** — correctness, crash, UB, leak, race, rollback corruption, visual/color corruption.
2. **Moderate / Edge Case** — boundary/numeric-regime failure, missing coverage, non-trivial contract risk.
3. **Minor / Test & Hygiene** — test, fuzz, or Valgrind polish.

## Track B: Codebase Integration, Reuse, Style & Docs

### 0. Mandatory Pre-Read (Before Inspecting the Diff)
Do **not** rely on memory of what utilities exist. Before reading `git diff master..<stage>`, read:
- [`src/utils.md`](../../../src/utils.md) and [`src/common.h`](../../../src/common.h).
- [`docs/style.md`](../../../docs/style.md).
- `src/<mod>.md` for every touched module and its direct dependencies (`src/geom.md`, `src/map.md`, `src/assets.md`, `src/engine.md`, `src/ui.md`, `src/chrome.md`, `src/locus.md` as applicable).

### 1. Diff Inventory & Internal Library Reuse
Explicitly inventory every new container, scratch buffer, flag/mask array, tree/map/set, parser, math/float/bit helper, string builder, allocator, or file/I/O loop introduced in the diff, and cross-check each against `src/utils.md`, `src/common.h`, and sibling modules. Flag concrete anti-patterns:
- **Bool / flag arrays**: `arr(uint8_t)`, `arr(bool)`, `bool *`, or manual byte-flag arrays → replace with `struct bits` (`utils/bits.h`).
- **Containers & algorithms**: hand-rolled trees, hash maps/sets, rings, growable string buffers, sorting/dedup loops, or raw `malloc`/`realloc` → replace with `avlx.h`, `htable`, `hset`, `ring*`, `str`/`strbuf`, `arr_sort`/`arr_unique`, `mem_*`.
- **Strings (`char *` / `const char *`)**: audit every new `char *` / `const char *` field, parameter, and return value for replacement with `struct str` (non-owning slice) or `struct strbuf` (owned/mutable buffer); flag raw C-strings whenever callers re-measure with `strlen`/`make_str_cstr*` or duplicate into heap buffers outside C/OS FFI boundaries or literal-only opts.
- **Finite domain sets as `enum`s**: flag internal `struct str` / `struct strbuf` / `const char *` discriminants representing a closed set of internal states or contexts—replace with a fixed-width `enum` and map to strings only at persistence, CLI, or script boundaries.
- **Build-time structured tokens over runtime text matching**: flag runtime string-splitting or keyword-matching heuristics used to infer icons, keycaps, badges, or semantics from display text—use explicit structured markup/tokens validated at build time (like `{<icon>}` in `cmds.toml` via `scripts/update-cmds.py`).
- **Widget value helpers**: flag repeated `str_parse_*` or float-to-int clamping/rounding boilerplate around `ui_input` / `ui_slider` in `panels`/`chrome`/`editor`; reuse `ui_input_get_{i64,i32,u32,f64,f32}` and `ui_slider_{i64,i32,u64,u32,f64,f32}`.
- **Common helpers & bitops**: hand-rolled clamps/min/max/swap, repeated `isfinite(...)` chains, manual padding arrays (`uint8_t _pad[...]`), raw bit-mask alignment checks/round-ups (`& 7U`), or bit-twiddling/ceil-div/saturating math → replace with `locus_min`/`locus_max`/`locus_bound`/`locus_xchg`/`locus_pad`, `f32_is_pos`/`f64_all_finite`, `is_aligned`/`is_aligned_ptr`/`align_up`, `u64_pop`/`clz`/`ctz`/`ceil_div`/`*_saturate_add`, or `<stdckdint.h>`.
- **I/O, parsing, color & RNG**: raw syscalls, `fopen`, manual `mmap`, fd-read loops for read-only binary formats, manual little/big-endian byte-shift readers, ad-hoc parsers/formatters, or duplicate sRGB/premul math → replace with `fs`/`mfile_*`/`mread_*` (`<endian.h>` helpers), `config`/`token` (persisted files under `~/.locus/*.cfg` via `config_splice_form`), `image_*`, `color` (`rgba_*`, `srgb_*`), `rng_*`, `errf`/`failf`.
- **Cross-module & intra-module reuse**: flag `>= 2` copies of non-trivial logic (ray-casts, comparators, normalization frames, projections, path resolution, cleanup loops) across sibling `.c` files (extract to `<mod>/types.h` or `<mod>/util.c`), reuse `geom` (`pt2_*`, `rect2_*`, `mesh*`, `curve_*`, `path_*`, `poly_*`), `engine` (`engine_area`/`viewport`/`scale`, `render_proj`), and `ui` (`ui_layout*`, `ui_focus*`, `ui_str*`). Flag promotion to `src/utils/` only for **non-trivial** general-purpose logic (not 2–3 line wrappers) with `>= 2` concrete existing callers—never speculative future reuse.

### 2. Style Compliance
- Verify [`docs/style.md`](../../../docs/style.md): centralized `#include`s in `src/<mod>.{h,c}` (none inside `src/<mod>/*.{h,c}`), strict `snake_case`, `#pragma once`, `constexpr`, `nullptr`, `sizeof(var)`/`sizeof(*ptr)` over `sizeof(type)` when a variable is in scope, nested anonymous structs for coupled state, explicit `{ mutex_guard(...); ... }` blocks for mutex critical sections, section banners, and explanatory comments on non-trivial math/algorithms (cross-referencing `algos/` and citing source papers/specs where applicable).
- Flag mixed domain abbreviations within the same module (`lvl` vs `level`, `lyr` vs `layer`) and vague function names (`*_update_keys`) that obscure the actual side effect.
- For any new or modified GLSL shader (`res/shaders/*`), explicitly verify it matches the commenting density and structure of [`res/shaders/quad_prim.frag`](../../../res/shaders/quad_prim.frag): file header with spaces/papers, unit tags on every uniform/SSBO/varying/output, 80-column section banners, helper doc comments, and conceptual step comments through multi-step math. Flag under-commented shaders as actionable findings.

### 3. Documentation & Skill Sync
- Run the **Change → Affected Docs Matrix** in [`sync-docs`](../sync-docs/SKILL.md) and confirm `./scripts/check-docs.sh` passes with zero broken links and zero stale symbol/version references.

### Track B Output Format
Report objective codebase-cohesion violations (wrong `utils`/`common` primitive, non-trivial duplication, `docs/style.md` violations, `sync-docs` drift) even when code is memory-safe, **and** apply a strict payoff-vs-churn filter:
- Returning **`Clean — no actionable findings`** is valid and preferred when the diff already fits the codebase. Never invent marginal nits or lateral moves (renaming clear `snake_case` symbols to synonyms, shuffling helpers between valid sibling files).
- Every finding must cite `path:line`, the concrete rule or maintenance cost removed, and the exact replacement; drop any suggestion whose only rationale is vague (*"cleaner"*, *"more modular"*).
1. **Missed Reuse / Wrong Primitive** — what was written, which `utils`/`common`/module primitive replaces it, or what non-trivial duplicated logic should be extracted.
2. **Style & Docs** — `docs/style.md` violations and `sync-docs` drift.

## Track C: Simplification, Decomposition & Structural Clarity

Runs in parallel during pre-gate review (and can also be invoked standalone on demand against any existing module outside a stage diff). Focus exclusively on making the code smaller, flatter, and easier to read without changing behavior—plus surfacing optional cuts with explicit tradeoffs.

### 1. Structural Footprint & Decomposition
- Inventory file and function line counts across all touched `.c` files:
  - Flag functions `> ~60` lines or control-flow nesting `> 3` levels **only** when extraction or early returns measurably simplify control flow without adding parameter-passing ceremony (e.g., passing 4+ pointers or inventing a single-use context struct). Exempt flat `switch` dispatch tables, declarative config/UI builders, and linear init/teardown sequences unless they have deep nesting or repeated blocks.
  - Flag numbered step comments (`// 1.`, `// 2.`) or repeated inline idioms only when they map to cohesive named `static` helpers with narrow signatures.
  - Flag single `.c` files `> ~700` lines only when they split into distinct cohesive phases with narrow seams (few cross-file forward declarations), not solely for nudging past the line threshold.

### 2. File Organization & Symbol Placement
- Audit every split component (`<stem>.c` + `<stem>_<part>.c`) in the unity TU to verify types, helpers, and public entry points live in the file that logically owns them rather than wherever `#include` order happened to expose them:
  - Core state structs, shared progress/lifecycle helpers, and public `<stem>_*` API functions belong in `<stem>.c` (or `panels/<view>/ui.c` for multi-file UX views matching `panels/showcase/ui.c`), not parked in a helper/phase sub-file that does not use them.
  - Shared helpers live in the lowest module that actually uses them (e.g., `panels`-only form helpers belong in `src/panels/`, not lifted speculatively into `src/chrome/`).
  - Companion split files use consistent `<stem>_<part>.c` naming (not unrelated prefixes) and order `#include`s in `src/<mod>.c` to minimize cross-file forward declarations; flag dead or unrelated forward-declaration blocks at the top of sub-files.

### 3. Redundancy, Indirection & Speculative Complexity
- Flag dead parameters, unreachable/redundant branches, single-use wrapper structs or unnecessary indirection, duplicated micro-loops/predicates within a module, and unexplained magic tolerances.
- **Post-refactor dead-API & vestigial-state sweep**: Audit every public function in touched headers and every state/generation field in touched structs for zero-caller leftovers (`*_unregister()`, unused `*_gen()` counters), redundant post-init setters (`*_set_hooks()` when callbacks belong in `*_init()`), or obsolete polling fields superseded by topics/events.
- **Ambient state & global behavioral flags**: Flag hidden global push/pop context stacks (when callers already have the parameter in scope) and global behavioral flags in shared metadata (when the active component/tool can consume events locally instead).
- **Boolean re-entrancy suppression flags**: Flag `suppress_*` / `ignore_*` / `in_sync` booleans toggled around calls to mute synchronous callbacks back into the caller—prefer unidirectional topic/slot notifications (`session_topic_*`, `chrome_topic_*`) or explicit previous-state reconciliation instead.
- Flag speculative fast-paths or premature caching/optimizations whose complexity outweighs their measured benefit—move these to **Optional Cuts** with an explicit tradeoff.
- Do **not** flag test-only helpers or general-purpose module utilities that keep unit/fuzz tests cleaner and simpler as dead code or Optional Cuts; code that serves test clarity and completeness is valid and intentionally kept.

### Track C Output Format
Apply a strict payoff-vs-churn filter before returning:
- Returning **`Clean — no actionable findings`** is valid and preferred when the code is already flat and cohesive. Never fabricate restructurings, lateral moves, or churn-heavy splits to populate a report.
- Drop any item whose only justification is vague (*"cleaner"*, *"better separation of concerns"*); every **Behavior-Preserving Simplification** must strictly reduce cognitive load (net-negative LOC or materially shallower control flow/indirection).
Return a concise, actionable simplification blueprint citing exact `path:line`:
1. **Behavior-Preserving Simplifications** — concrete helper extractions, phase splits, control-flow flattening, or dead-code/indirection removals ready to fold directly into `<stage>`.
2. **Optional Cuts** — a compact table (`Change`, `LOC Saved`, `Perf / Correctness Tradeoff`) for higher-leverage cuts requiring a human or coordinator call (default: skip unless clearly worthwhile).

*(Standalone on-demand mode: when asked to simplify an existing module outside pre-gate review, pause for human approval on the blueprint + Optional Cuts table, sequence the approved work into `[hydrogen]`/`[neon]` checkpoints, and verify each against `make all san analyze`, `make valgrind-<mod>`, `fuzz-san`, and any saved AFL++ seed corpus.)*
