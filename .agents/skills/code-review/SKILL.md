---
name: code-review
description: Four-track pre-gate and on-demand code review checklists for Locus—Track A (Correctness, Safety & Contracts), Track B (Codebase Integration, Reuse, Style & Docs, with mandatory pre-read of `src/utils.md`, `src/common.h`, and module guides), Track C (Simplification, Decomposition & Structural Clarity), and Track D (Visual Quality & Style Audit via delta-checked headless captures against `docs/visual.md`). Load when auditing `git log -p master..<stage>` or reviewing substantial changes.
---

# Code Review Checklists (Parallel Pre-Gate Audits)

Pre-gate review runs as **parallel tracks** over `master..<stage>` — **Track A
(Correctness)** using **adaptive model selection** (`Model: "Gemini Carbon (High)"`
reserved strictly for high-complexity targets; `Model: "flash"` for standard
slices; `Model: "flash_lite"` for purely mechanical slices) and **Tracks B, C,
and D** on `Model: "flash"` — so deep correctness/bug hunting, whole-codebase
reuse/cohesion, structural simplification, and visual audits do not compete for
attention while conserving quota. All tracks inspect
`git log --stat master..<stage>` and `git diff master..<stage>` (skip line-by-line
review of generated `src/engine/glad/gl.{h,c}` except verifying the requested
OpenGL version header).

- **Adaptive Track A sharding & model routing**:
  - Run `python3 scripts/review-packet.py --base <master-or-draft>` upfront to
    compute exact tracked + untracked file churn, balanced `~400–800` LOC Track A
    shards with recommended model tiers, and a pre-computed symbol caller +
    topic-emitter index (eliminating dozens of manual `git grep` turns). When
    reviewing an uncommitted working tree against a draft ref (`<stage>-draft`),
    use `python3 scripts/review-packet.py --base <ref> --diff <paths...>` so
    untracked working-tree files diff cleanly instead of appearing deleted.
  - When `master..<stage>` exceeds `~1,500` LOC or spans multiple independent
    subsystems, fan out **Track A** into parallel subsystem/file slices
    (`~400–800` LOC each) alongside Tracks B, C, and D so deep edge cases are not
    diluted by diff size.
  - **`Model: "Gemini Carbon (High)"` (high-complexity targets only)**: geometric
    algorithms, lighting & GLSL 450 shaders/color invariants, tricky
    concurrency/lifetimes, persistence codecs, or undo/rollback state machines
    (typically `1–2` slices max).
  - **`Model: "flash"` (Neon — standard logic)**: typical C implementation,
    UI/chrome/panel behavior, editor/session logic, and non-trivial tests.
  - **`Model: "flash_lite"` (Hydrogen — mechanical code)**: boilerplate wiring,
    prefs/config plumbing, repetitive call-site migrations, build/script glue,
    and routine tests.
- **Anti-oscillation & follow-up stop rules**: Pass prior fix commit SHAs as
  read-only constraints to every follow-up pass—never revert, rename, or re-split
  prior choices without a concrete bug or written rule violation. Each track stops
  independently:
  - **Track A**: stop once a pass reports zero Critical/Moderate findings.
  - **Tracks B & C**: re-run on follow-up passes only over code newly added or
    substantially reshaped by prior fixes (not already-settled files), and stop as
    soon as a pass returns `Clean — no actionable findings` (or only dropped
    taste/lateral items).
  - **Track D**: runs whenever `master..<stage>` touches UI, chrome, panels, editor,
    shaders, rendering, icons, or styles; delta-checked via `make visual` so
    unchanged screenshots are skipped, and stops once all `NEW`/`CHANGED`
    screenshots report zero Critical/Moderate visual findings.

## Track A: Correctness, Safety & Contracts

### 1. C23 Safety, Lifetimes & Numeric Edge Cases
- **Overflow & signedness**: Check signed `int64_t` / `unit` arithmetic (`x + w`,
  `a - b`, shifts) for UB; prefer `ckd_add`/`ckd_sub`/`ckd_mul` or `double`
  intermediate math on wide coordinate bounds (`INT64_MIN`/`INT64_MAX`).
- **Floating-point & extreme numeric regimes**: Check all public float/double entry
  points (`angle`, `scale`, `radius`, `width`, `uv`, `proj`, `falloff`, `spread`,
  coordinates, distances) against `NaN`, `±Inf`, zero, negative values, signed
  `-0.0` normalization, **subnormals** (`< DBL_MIN` / `< FLT_MIN`, e.g., squared
  distances underflowing to `0.0`), and **near-overflow scales** (`±1e308` / `±1e38`
  squaring, subtraction, `hypot`, or `fma`). Never emit non-finite floats into GPU
  buffers or divide by `<= 0`.
- **Bounds, off-by-one & struct-padding hashes**: Verify capacity asserts
  (`<= cap` vs `< cap`), `uint32_t`/`GLsizei` count ceilings, buffer/string NUL
  termination, zero-length inputs, and `hash_value(h, s)` calls (never hash a
  `struct` with internal padding bytes—hash its fields individually).
- **Linux pseudo-files (`sysfs`/`procfs`)**: Never cap `file_read_max()` below
  `8192` bytes when reading `/sys/...` or `/proc/...` files—Linux `sysfs`
  reports `st_size == 4096` even for 10-byte values, causing `EFBIG`.
- **Concurrency, lifecycle, rollback & re-entrancy**: Check lazy/global init and
  teardown ordering and locking; check undo/revert paths for ABA slot/handle
  aliasing and partial-rollback atomicity; check callback/hook lists for mutation or
  removal during iteration.
- **Container contracts**:
  - `htable` and `hset` never receive key `0` (`assert(key)`).
  - `hset` return pointers are always captured on mutating calls.
  - `arr(T)` / `strbuf` / `bits` / `mem_alloc*` ownership is paired with
    cleanup/free on every path (including early error returns).
  - `htable`/`hset` lookups keyed by 64-bit `wyhash` (`str_hash_key()` /
    `str_hash_key_ci()`) intentionally assume collision-free keys at Locus's scale
    (see `src/utils/hash.h`); do **not** flag omitted string-equality collision
    fallbacks.
- **Asset URI control-byte contract (`>= 0x20`)**: S-expression `$"..."` path
  literals reject all bytes `< 0x20`; verify every asset ingestion, index, embed,
  `map`, and `session` URI boundary validates `>= 0x20` (`map_asset_uri_valid()` /
  `io_uri_path_valid()`), not just `'\0'`.
- **Control flow & cross-function threshold gaps**: Watch for accidental
  short-circuiting of side-effectful calls (`if (a_event() || b_event())`),
  missing `break`s, stale state across reset/re-init cycles, and dead-zone gaps
  between sibling threshold checks across functions (e.g., an early-out at
  `v <= 1e-5` paired with a `partial` flag requiring `v > 1e-4` leaving
  `(1e-5, 1e-4]` unhandled).
- **Headless / test-only behavioral forks**: Flag `engine_is_headless()` or
  test-mode branches that silently disable or bypass live production pipelines
  (budgets, progressive caching, Draft/LOD state machines) unless there is an
  explicit test hook exercising the live codepath in `test/`.
- **Silent invariant masking**: Flag defensive guards (`if (!cap) return;`, silent
  no-ops that discard completed work) hiding broken or impossible internal states
  instead of `assert(...)` (per `docs/style.md`).

### 2. OpenGL 4.5, Shaders & Color-Space Invariants
- **Color space & premultiplied alpha**:
  - Color targets (`srgb8`) and linear HDR targets (`rgba16f`) both convert
    `struct rgba` inputs via sRGB→linear premultiplied on draw and clear
    (`glClearColor`), and un-premultiply properly in `render_target_read()`.
  - `render_blend_add` does not blow past `alpha = 1.0` on floating-point `rgba16f` targets.
  - Multi-element shapes (e.g., fill + stroke) render in a single quad or composite
    cleanly under all blend modes (`over`, `add`, `mul`, `erase`, `copy`) without
    double-blending AA edges.
- **ABI & GLSL layout**:
  - Every CPU struct uploaded to SSBO/VBO (`gpu_quad`, `gpu_mesh_vert`) has a
    `static_assert(sizeof(...) == ...)` matching GLSL `std430` / vertex attrib
    formats, and shader `const uint` discriminants/flag bits match C enums.
  - Shaders validate under `make shaders` (`glslang --glsl-version 450`).
- **GLSL 4.50 runtime UB & numerical range guards** (beyond `glslang` and `scripts/check-style.py`):
  - Verify `smoothstep(x - eps, x + eps, v)` on unbounded world-space values cannot
    collapse to `e0 == e1` under float32 ULP at large `x` (guard with explicit
    `step` when `e1 <= e0`).
  - Guard `mod`/`floor` against `isinf(...)` when inputs can derive from
    large/unbounded SSBO or world coordinates.
- **Viewport-culled asset texture polling**: Per-frame render/sync/poll loops must
  cull entities to visible/padded viewport bounds before calling
  `assets_db_tex_get()` (which promotes LRU entries and enqueues async decodes);
  never scan level-wide entities every frame. When syncing off-viewport cached
  state (e.g., lightmap cache cookies), use non-enqueuing `assets_db_tex_peek()`
  so panning away retains already-resident textures without enqueuing decodes or
  invalidating valid tiles.
- **GPU perf scope coverage**: Verify every GPU pass (including height blurring,
  mip/roof-mip generation, and `glCopyImageSubData` tile copies) runs inside an
  `engine_perf_scope(..., true)` so the `F3` HUD has no unattributed "grey" GPU
  spikes and GPU-budget EMAs see true frame cost.
- **GL lifecycle & state hygiene**:
  - `glDetachShader` before `glDeleteShader`; every `glCreate*`/`glGen*` resource
    has a matching `glDelete*` on close/resize.
  - Layer, clip, projection, and pass stacks balance cleanly; `glScissor` subtracts
    non-zero `area.{x,y}` origins; nested `render_target_begin/end` preserves outer
    pass state and restores FBO + viewport.

### 3. UI / UX & Event Contracts
- `ui_panel_render()` and all widgets balance their own `render_layer_push/pop` and
  `render_clip_push/pop`.
- Focusable widgets register in `ui_focus` in logical Tab order and hide cleanly
  when inactive/switched tabs.
- `chrome_*_elem()` returns `rect_nil()` when hidden and accurate `w.r` when
  visible; `chrome_view_str` / `chrome_view_parse` stay symmetric.
- `struct panels_<name>` / `struct chrome_<name>` groups all `ui_*` widgets
  (including `panel`) inside an anonymous `struct { ... } ui;` member, separate from
  view/domain state.
- Flag one-off per-widget `s.*` color/style overrides inside
  `src/{chrome,panels,editor}/` and hardcoded RGBA/stroke/gizmo literals in
  `src/editor/`; repeated UI states belong in `ui_st` (`src/ui/ui_style.c`), layout
  metrics belong in `chrome_st` (`src/chrome/style.{h,c}`) / `panels_st`
  (`src/panels/style.{h,c}`) / `editor_st.panel`, and canvas/gizmo tokens belong in
  `editor_st` (`src/editor/style.{h,c}`).
- **Modal inline sub-rows & active jobs**: Verify expandable inline sub-rows inside
  a `ui_modal` (`Save As`, `New Folder`) consume `Escape` locally before
  `ui_overlay_handle_escape()`, and modals running active multi-frame/background
  jobs set `ui_modal_panel(&m)->closable = !busy`.
- **Custom `ui_capture` press hygiene**: Non-`ui_button` interactive overlays or
  widgets that hold a local `pressed` state must reset it whenever
  `!ui_capture_is(&w)` so a modal or popup stealing capture mid-click cannot
  trigger a phantom click on a later release.
- **Overlay panel binding & focus handoff**: Interactive popups/overlays hosting
  widgets (such as `ui_scroll` or `ui_input`) must bind a real `ui_panel` and pass
  it to `ui_overlay_push()` (never `nullptr`, which `ui_overlay_blocks_panel()`
  always blocks) and acquire focus onto the overlay panel on open so keystrokes
  cannot leak into occluded panels.
- **Mid-drag mode switches & commands**: Verify ruler toggles, right-button pan
  activation, and selection-mutating shortcuts (`Ctrl+A`, delete, undo) either
  cancel active tool/gizmo/ruler/text drags cleanly or ignore non-cancel commands
  while a drag is active.
- **Custom widget dirtying**: Verify custom widgets whose setters mutate their
  measured `w.size` call `ui_widget_dirty(w)` so `ui_layout_solve()` does not skip
  re-measure.
- **Scheduled wakeups (`engine_wake_at`)**: `engine_loop()` clears
  `engine.wake.next` every frame; verify every timed/expiring view or banner re-arms
  `engine_wake_at(deadline)` on every frame while active (one-shot arming stalls if
  any earlier event/wake runs before expiry).
- 1px borders align on pixel centers (use `render_rect` fills/strokes rather than
  integer-boundary `render_line` hairlines) and look crisp at both 1× and 2× HiDPI.
- Scrollable grid/list widgets reserve `ui_scroll_track_w()` up front and call
  `ui_scroll_set_area()` once per layout pass—never twice with changing widths
  (which drops columns on scrollbar appearance and destructively clamps
  `scroll.off`).

### 4. Testing, Fuzzing & Valgrind Hygiene
- Every new/changed behavior has deterministic tests and headless GL pixel
  assertions (not just CPU struct checks) covering boundary inputs, negative/error
  paths, and non-default options/formats.
- Flag tests that scrape `stdout`/`stderr` (`test_stderr_read()`) to verify positive
  behavior or info toasts instead of asserting typed state directly (reserve
  `test_stderr_read()` for negative-path diagnostic assertions and zero-stderr
  guards).
- Fuzz harnesses call `test_fuzz_open()` (`__AFL_INIT()`) **before** multi-threaded
  EGL/Mesa init (`engine_init_headless()`), bound persistent-loop caches, and clean
  temp dirs.
- Interactive/UI fuzz harnesses populate realistic non-empty backing fixtures (not
  `nullptr`/empty stores that bypass real UI/canvas interactions).
- Any `locus.supp` additions are narrowly scoped to verified external driver frames
  (e.g., `obj:*/libgallium-*.so`), never masking Locus uninitialized reads or leaks.

### Track A Output Format
Audit every touched function systematically without capping finding count to appear
brief; keep each entry terse and concrete. Cite `path:line`, the exact failing
input/sequence or violated invariant, and a concrete fix (every accepted fix adds a
regression test that fails before the fix). Returning
**`Clean — no actionable findings`** is valid and preferred when nothing real is
broken:
1. **Critical / Bug** — correctness, crash, UB, leak, race, rollback corruption,
   visual/color corruption.
2. **Moderate / Edge Case** — boundary/numeric-regime failure, missing coverage,
   non-trivial contract risk.
3. **Minor / Test & Hygiene** — test, fuzz, or Valgrind polish.

## Track B: Codebase Integration, Reuse, Style & Docs

### 0. Mandatory Pre-Read (Before Inspecting the Diff)
Do **not** rely on memory of what utilities exist. Before reading `git diff master..<stage>`, read:
- [`src/utils.md`](../../../src/utils.md) and [`src/common.h`](../../../src/common.h).
- [`docs/style.md`](../../../docs/style.md).
- `src/<mod>.md` for every touched module and its direct dependencies
  (`src/geom.md`, `src/map.md`, `src/assets.md`, `src/engine.md`, `src/ui.md`,
  `src/chrome.md`, `src/locus.md` as applicable).

### 1. Diff Inventory & Internal Library Reuse
Explicitly inventory every new container, scratch buffer, flag/mask array,
tree/map/set, parser, math/float/bit helper, string builder, allocator, or file/I/O
loop introduced in the diff, and cross-check each against `src/utils.md`,
`src/common.h`, and sibling modules. Flag concrete anti-patterns:
- **Bool / flag arrays**: `arr(uint8_t)`, `arr(bool)`, `bool *`, or manual byte-flag
  arrays → replace with `struct bits` (`utils/bits.h`).
- **Containers & algorithms**: hand-rolled trees, hash maps/sets, growable string
  buffers, sorting/dedup loops, or raw `malloc`/`realloc` → replace with `avlx.h`,
  `htable`, `hset`, `arr(T)`, `str`/`strbuf`, `arr_sort`/`arr_unique`, `mem_*`.
- **Strings (`char *` / `const char *`)**: audit every new `char *` / `const char *`
  field, parameter, and return value for replacement with `struct str` (non-owning
  slice) or `struct strbuf` (owned/mutable buffer); flag raw C-strings whenever
  callers re-measure with `strlen`/`make_str_cstr*` or duplicate into heap buffers
  outside C/OS FFI boundaries or literal-only opts.
- **Finite domain sets as `enum`s**: flag internal `struct str` / `struct strbuf` /
  `const char *` discriminants representing a closed set of internal states or
  contexts—replace with a fixed-width `enum` and map to strings only at persistence,
  CLI, or script boundaries.
- **Build-time structured tokens over runtime text matching**: flag runtime
  string-splitting or keyword-matching heuristics used to infer icons, keycaps,
  badges, or semantics from display text—use explicit structured markup/tokens
  validated at build time (like `{<icon>}` in `cmds.toml` via
  `scripts/update-cmds.py`).
- **Widget value helpers**: flag repeated `str_parse_*` or float-to-int
  clamping/rounding boilerplate around `ui_input` / `ui_slider` in
  `panels`/`chrome`/`editor`; reuse `ui_input_get_{i64,i32,u32,f64,f32}` and
  `ui_slider_{i64,i32,u64,u32,f64,f32}`.
- **Namespaced undo coalescing keys & typed menu IDs**: flag raw hex/integer magic
  constants passed as `coalesce_key`—use an `enum` seeded via
  `hist_ckey(session_ckey_ns_<mod>, 1)` (`src/session/types.h`); flag raw hex
  `constexpr uint64_t` custom `ui_menu` item IDs—use a typed
  `enum <view>_menu_id : uint64_t` anchored at `(uint64_t) UINT32_MAX + 1ULL`.
- **Common helpers & bitops**: hand-rolled clamps/min/max/swap, repeated
  `isfinite(...)` chains, manual padding arrays (`uint8_t _pad[...]`), raw bit-mask
  alignment checks/round-ups (`& 7U`), or bit-twiddling/ceil-div/saturating math →
  replace with `locus_min`/`locus_max`/`locus_bound`/`locus_xchg`/`locus_pad`,
  `f32_is_pos`/`f64_all_finite`, `is_aligned`/`is_aligned_ptr`/`align_up`,
  `u64_pop`/`clz`/`ctz`/`ceil_div`/`*_saturate_add`, or `<stdckdint.h>`.
- **I/O, parsing, color & RNG**: raw syscalls, `fopen`, manual `mmap`, fd-read loops
  for read-only binary formats, manual little/big-endian byte-shift readers, ad-hoc
  parsers/formatters, or duplicate sRGB/premul math → replace with
  `fs`/`mfile_*`/`mread_*` (`<endian.h>` helpers), `config`/`token` (persisted files
  under `~/.locus/*.cfg` via `config_splice_form`), `image_*`, `color` (`rgba_*`,
  `srgb_*`), `rng_*`, `errf`/`failf`.
- **Cross-module & intra-module reuse**: flag `>= 2` copies of non-trivial logic
  (ray-casts, comparators, normalization frames, projections, path resolution,
  cleanup loops) across sibling `.c` files (extract to `<mod>/types.h` or
  `<mod>/util.c`), reuse `geom` (`pt2_*`, `rect2_*`, `mesh*`, `curve_*`, `path_*`,
  `poly_*`), `engine` (`engine_area`/`viewport`/`scale`, `render_proj`), and `ui`
  (`ui_layout*`, `ui_focus*`, `ui_str*`). Flag promotion to `src/utils/` only for
  **non-trivial** general-purpose logic (not 2–3 line wrappers) with `>= 2` concrete
  existing callers—never speculative future reuse.

### 2. Style Compliance
- **Run mechanical style & advisory smell audits first**: Execute
  `python3 scripts/check-style.py --changed` (covering `struct_grouping`,
  `out_params`, `editor_style`, `style_metrics`, `no_types_c`, `exempt_paths`,
  `shader_abi`, and all other hard rules) and
  `python3 scripts/check-smells.py --changed --rules clones,static_cluster,layering,reentrancy_bool,literal_array_bound,dead_api,dead_field,gpu_perf_scope,bbox_nil_sentinel`
  (advisory cross-repo reuse/duplication/dead-code/contract hotspots;
  complexity/shape rules are owned by Track C). Treat `check-style.py` as binding
  and `check-smells.py` strictly as **advisory triage input**—inspect the source
  before recommending any smell fix, and drop hits that fail the payoff-vs-churn
  filter (e.g., thin typed accessors, flat or format-specific codec parsers like
  `io_dd_parse_*` flagged by `layering`, symmetric public header `dead_api`
  companions/utilities kept for API consistency, or valid test fixtures).
- **Visual vs. behaviour constants**: Verify every new visual constant or layout
  metric used by chrome, panel, canvas, or widget renderers (colors, stroke widths,
  handle radii/stem lengths, gizmo dimensions, dash/padding tokens, drawer/modal
  dimensions, drag-drop indicators) lives in `chrome_st` (`src/chrome/style.{h,c}`),
  `panels_st` (`src/panels/style.{h,c}`), `editor_st` (`src/editor/style.{h,c}`), or
  the widget's `->s` style struct (`src/ui/ui_style.{h,c}`), never as a file-local
  `constexpr` or borrowed unrelated sibling token (e.g., `editor_st.portal.sel` for
  non-portals). Keep behaviour constants (hit-test radii, scale clamps, drag
  thresholds) local to their controller.
- Verify [`docs/style.md`](../../../docs/style.md): centralized `#include`s in
  `src/<mod>.{h,c}` (none inside `src/<mod>/*.{h,c}`), strict `snake_case`,
  `#pragma once`, `constexpr`, `nullptr`, `sizeof(var)`/`sizeof(*ptr)` over
  `sizeof(type)` when a variable is in scope, explicit `{ mutex_guard(...); ... }`
  blocks for mutex critical sections, section banners, and explanatory comments on
  non-trivial math/algorithms, empirical C formulas (units & anchor points), baked
  lookup tables, and sentinel offsets (`+ 1U` reserving `0` as nil)
  (cross-referencing `algos/` and citing source papers/specs where applicable).
- **Struct field grouping**: Audit every new or expanded `struct` for flat fields
  sharing repeated prefixes, suffixes, or infixes (especially symmetric
  pairs/matrices like `start_*`/`end_*`, `*_l`/`*_r`, `in_*`/`out_*`); group them
  into nested anonymous `struct`s per `docs/style.md`.
- Flag mixed domain abbreviations within the same module (`lvl` vs `level`, `lyr` vs
  `layer`) and vague function names (`*_update_keys`) that obscure the actual side
  effect.
- For any new or modified Python script (`scripts/*.py`), verify compliance with the
  **Python Script Style** section of `docs/style.md` (Python 3.14+ stdlib-only,
  strict typing, `@dataclass(slots=True)`, top-level constant comments, function
  docstrings, and `re.VERBOSE` documented regexes).
- For any new or modified GLSL shader (`res/shaders/*`), explicitly verify it
  matches the commenting density and structure of
  [`res/shaders/quad_prim.frag`](../../../res/shaders/quad_prim.frag): file header
  with spaces/papers, unit tags on every uniform/SSBO/varying/output, 80-column
  section banners, helper doc comments, and conceptual step comments through
  multi-step math. Flag under-commented shaders as actionable findings.

### 3. Documentation & Skill Sync
- Run the **Change → Affected Docs Matrix** in [`sync-docs`](../sync-docs/SKILL.md)
  and confirm `./scripts/check-docs.py` passes with zero broken links and zero stale
  symbol/version references.

### Track B Output Format
Report objective codebase-cohesion violations (wrong `utils`/`common` primitive,
non-trivial duplication, `docs/style.md` violations, `sync-docs` drift) even when
code is memory-safe, **and** apply a strict payoff-vs-churn filter:
- Returning **`Clean — no actionable findings`** is valid and preferred when the
  diff already fits the codebase. Never invent marginal nits or lateral moves
  (renaming clear `snake_case` symbols to synonyms, shuffling helpers between valid
  sibling files).
- Every finding must cite `path:line`, the concrete rule or maintenance cost
  removed, and the exact replacement; drop any suggestion whose only rationale is
  vague (*"cleaner"*, *"more modular"*).
1. **Missed Reuse / Wrong Primitive** — what was written, which
   `utils`/`common`/module primitive replaces it, or what non-trivial duplicated
   logic should be extracted.
2. **Style & Docs** — `docs/style.md` violations and `sync-docs` drift.

## Track C: Simplification, Decomposition & Structural Clarity

Runs in parallel during pre-gate review (and can also be invoked standalone on
demand against any existing module outside a stage diff). Focus exclusively on
making the code smaller, flatter, and easier to read without changing behavior—plus
surfacing optional cuts with explicit tradeoffs.

### 1. Structural Footprint & Decomposition
- **Step 0 — deterministic complexity/shape triage**: Run
  `python3 scripts/check-smells.py --changed --rules nesting,early_return,func_size,file_size,param_count,shared_params,passthrough,step_comments`
  (or on target paths in standalone mode) before skimming the diff (reuse/clone
  rules are owned by Track B). Explicitly triage every high-severity hit in
  stage-touched code (`nesting >= 5`, `func_size >= 100L`, `param_count >= 8`,
  and newly introduced files `> 700L`)—either include a concrete simplification
  or verify it is justified. Never mechanically refactor hits just to reduce
  counts—verify each hit in source and apply the payoff-vs-churn filter below:
- Inventory file and function line counts across all touched `.c` files:
  - Flag functions `> ~60` lines or control-flow nesting `> 3` levels **only** when
    extraction or early returns measurably simplify control flow without adding
    parameter-passing ceremony (e.g., passing 4+ pointers or inventing a single-use
    context struct). Exempt flat `switch` dispatch tables, declarative config/UI
    builders, and linear init/teardown sequences unless they have deep nesting or
    repeated blocks.
  - Flag numbered step comments (`// 1.`, `// 2.`) or repeated inline idioms only
    when they map to cohesive named `static` helpers with narrow signatures.
  - Flag single `.c` files `> ~700` lines only when they split into distinct
    cohesive phases with narrow seams (few cross-file forward declarations), not
    solely for nudging past the line threshold.
  - Flag bloated multi-line `case` blocks inside large `switch` dispatchers and
    multi-step math/branch blocks inlined inside GLSL `main()` when extracting a
    named helper keeps the dispatcher/entry point flat and scannable.

### 2. File Organization & Symbol Placement
- Audit every split component (`<stem>.c` + `<stem>_<part>.c`) in the unity TU to
  verify types, helpers, and public entry points live in the file that logically
  owns them rather than wherever `#include` order happened to expose them:
  - Core state structs, shared progress/lifecycle helpers, and public `<stem>_*` API
    functions belong in `<stem>.c` (or `panels/<view>/ui.c` for multi-file UX views
    matching `panels/showcase/ui.c`), not parked in a helper/phase sub-file that
    does not use them.
  - Shared helpers live in the lowest module that actually uses them (e.g.,
    `panels`-only form helpers belong in `src/panels/`, not lifted speculatively
    into `src/chrome/`).
  - Companion split files use consistent `<stem>_<part>.c` naming (not unrelated
    prefixes) and order `#include`s in `src/<mod>.c` to minimize cross-file forward
    declarations; flag dead or unrelated forward-declaration blocks at the top of
    sub-files.

### 3. Redundancy, Indirection & Speculative Complexity
- **Struct layout & wide parameter lists**: Audit new or incrementally grown
  `struct`s for flat prefix/suffix/infix field proliferation (`start_*`/`end_*`,
  `*_l`/`*_r`, `in_*`/`out_*`) that collapses into nested anonymous `struct`s
  (unifying symmetric branches via `auto`), and flag internal helpers unpacking 6+
  fields from a `struct` that callers already hold. Also flag non-trailing output
  parameters (`*out*` not last), functions with `>= 3` flat `*out_*` parameters
  (bundle into an output struct), and sibling helpers threading `4+` shared
  parameters (bundle into a `*_ctx` struct).
- Flag dead parameters, unreachable/redundant branches, single-use wrapper structs
  or unnecessary indirection, duplicated micro-loops/predicates within a module, and
  unexplained magic tolerances.
- **Post-refactor dead-API & vestigial-state sweep**: Audit every public function in
  touched headers and every state/generation field in touched structs for
  zero-caller leftovers (`*_unregister()`, unused `*_gen()` counters), redundant
  post-init setters (`*_set_hooks()` when callbacks belong in `*_init()`), or
  obsolete polling fields superseded by topics/events. Distinguish dead internal
  helpers or true post-refactor leftovers from symmetric public header APIs (e.g.,
  `*_parse()` companions to `*_str()`, widget setters, or standalone utilities
  like `geom/vis`): never delete ambiguous public APIs autonomously—list them in
  the review report for a human call.
- **Ambient state & global behavioral flags**: Flag hidden global push/pop context
  stacks (when callers already have the parameter in scope) and global behavioral
  flags in shared metadata (when the active component/tool can consume events
  locally instead).
- **Boolean re-entrancy suppression flags**: Flag `suppress_*` / `ignore_*` /
  `in_sync` booleans toggled around calls to mute synchronous callbacks back into
  the caller—prefer unidirectional topic/slot notifications (`session_topic_*`,
  `chrome_topic_*`) or explicit previous-state reconciliation instead.
- Flag speculative fast-paths or premature caching/optimizations whose complexity
  outweighs their measured benefit—move these to **Optional Cuts** with an explicit
  tradeoff.
- Do **not** flag test-only helpers or general-purpose module utilities that keep
  unit/fuzz tests cleaner and simpler as dead code or Optional Cuts; code that
  serves test clarity and completeness is valid and intentionally kept.

### Track C Output Format
Apply a strict payoff-vs-churn filter before returning:
- Returning **`Clean — no actionable findings`** is valid and preferred when the
  code is already flat and cohesive. Never fabricate restructurings, lateral moves,
  or churn-heavy splits to populate a report.
- Drop any item whose only justification is vague (*"cleaner"*, *"better separation
  of concerns"*); every **Behavior-Preserving Simplification** must strictly reduce
  cognitive load (net-negative LOC or materially shallower control
  flow/indirection). Return a concise, actionable simplification blueprint citing
  exact `path:line`:
1. **Behavior-Preserving Simplifications** — concrete helper extractions, phase
   splits, control-flow flattening, or dead-code/indirection removals ready to fold
   directly into `<stage>`.
2. **Optional Cuts** — a compact table (`Change`, `LOC Saved`,
   `Perf / Correctness Tradeoff`) for higher-leverage cuts requiring a human or
   coordinator call (default: skip unless clearly worthwhile).

*(Standalone on-demand mode: when asked to simplify an existing module outside
pre-gate review, pause for human approval on the blueprint + Optional Cuts table,
sequence the approved work into `[hydrogen]`/`[neon]` checkpoints, and verify each
against `make all san analyze`, `make valgrind-<mod>`, `fuzz-san`, and any saved
AFL++ seed corpus.)*

## Track D: Visual Quality & Style Audit

Runs whenever `master..<stage>` touches `src/{ui,chrome,panels,editor,engine}/`,
`res/{shaders,icons,font}/`, or visual styling (skip on purely headless
`utils`/`geom`/`map`/`assets`/`session` stages unless rendering output changes).
Track D focuses exclusively on **perceptual, ergonomic, and holistic visual
quality** that unit tests and fuzzers cannot catch.

### 0. Mandatory Pre-Read
Before inspecting screenshots, read [`docs/visual.md`](../../../docs/visual.md) and
[`test/chrome/captures/`](../../../test/chrome/captures/).

### 1. Capture Script Curation (Anti-Bloat Discipline)
Audit `test/chrome/captures/*.cfg` against the UI/rendering changes in
`master..<stage>` before (or alongside) running captures:
- **Keep the suite compact and durable** (`~6–10` area-based scripts, `<= ~30`
  unique `1x` shots total): never add chrome scripts or shots merely to show
  activity.
- **Edit** an existing area script when a workflow or panel evolves;
  **delete/prune** superseded showcase or obsolete shots once real views cover those
  widgets; **add** a new script only when a genuinely new top-level UI surface or
  canvas tool family lands (drawing/rendering tool stages should include a compact
  stress-corpus script like `ribbon_stress.cfg` exercising edge-case geometry,
  shaders, and compositing regimes).
- Use relative `(shot "<area>_<NN>_<name>.png")` filenames (resolved via
  `--shot-dir`) and rely on the procedural SVG test asset library
  (`build/visual/assets/` via `--assets-dir`) rather than hardcoded `/tmp/` paths or
  user-local `~/.locus/` packs.
- Prefer exact `assets.assets_search` filtering + row-0 col-0 click `(-140 -240)`
  over hardcoded multi-row/column grid pixel offsets whenever a capture requires a
  specific asset.

### 2. Delta-Checked Headless Capture
Run `make visual` (which generates `build/visual/assets/`, captures all curated
scripts at `1x` plus `VISUAL_HIDPI` scripts at `2x` under `--software --no-msaa`,
diffs against cached `master` captures in `build/visual/base-<sha>/`, skips
unchanged shots below tolerance, and writes `build/visual/manifest.json` +
`build/visual/report.html`):
- Inspect **only** shots marked `NEW` or `CHANGED` in `build/visual/manifest.json`
  via `read_file` (for `CHANGED` shots, inspect the current PNG and, when helpful,
  the `diff` / `base` PNGs). Skip all `UNCHANGED` shots.
- Verify any `DELETED` shots were intentionally removed or renamed.

### 3. Visual Inspection & Regression Promotion
Audit every `NEW`/`CHANGED` screenshot systematically against
[`docs/visual.md`](../../../docs/visual.md):
- **Layout & bounds**: zero widget/chip/button/text overflow past panel or viewport
  edges, consistent `8px` outer inset, clean section dividers (`ui_sep_section()`,
  zero double-borders), scrollbar clearance, balanced modal footers, and non-empty
  empty states.
- **Text & iconography**: zero glyph clipping or overlap, clean truncation,
  `font.mono` for numeric/shortcut readouts, crisp `1x` and `2x` optical centering,
  contrast scrims over canvas/thumbnails, and dark/checkerboard wells behind
  transparent assets.
- **Canvas & direct manipulation**: quiet grid hierarchy, clean path/wall/portal
  geometry (zero miter spikes, folded kinks, seam gaps, missing end-caps/tapers, or
  alpha halos), high-contrast Bezier handles/anchors only during active edit, and
  readable alpha-masked Highlight Tint wash.
- **Semantic states & LLM smells**: unmistakable idle/hover/focus/active/disabled
  and blue (`accent.*`) vs. warm-amber (`pick.*`) live-audition states; zero
  forbidden LLM UI smells (eyebrows, pulsing static badges, cardception, emojis,
  marketing copy, or ad-hoc per-view RGB literals).
- **Rendering-artifact regression promotion**: whenever a Track D finding uncovers a
  rendering artifact (geometry kink, miter spike, seam gap, clipping/z-order leak,
  alpha halo), the fix **must** also add a targeted headless GL regression test in
  `test/<mod>/` so the artifact cannot silently return.

### Track D Output Format
Apply the same strict anti-nitpick bar as Tracks A–C: returning
**`Clean — no actionable visual findings`** is valid and preferred when all
`NEW`/`CHANGED` shots conform to `docs/visual.md`:
1. **Capture Suite Changes** — any script additions, updates, or prunings
   recommended/applied, plus `manifest.json` counts (`new`, `changed`, `deleted`,
   `unchanged` skipped).
2. **Critical Visual Findings** — screenshot key (`1x/...` or `2x/...`), exact
   visual defect + `docs/visual.md` rule violated, probable source `path:line`,
   concrete fix, and (for rendering artifacts) required headless GL regression test.
3. **Moderate Visual Findings** — screenshot key, concrete
   alignment/spacing/truncation/contrast/HiDPI issue + `docs/visual.md` rule, and
   concrete fix.

## Post-Review Retro (Continuous Improvement)

After triaging and fixing findings from **any** review (pre-gate or on-demand):
1. **Scan accepted findings & reviewer transcripts**: Briefly inspect both the
   accepted findings and the reviewer subagents' transcripts
   (`<appDataDir>/brain/<subagent-id>/.system_generated/logs/transcript.jsonl`)
   for:
   - Mechanical checks that consumed multiple manual grep/read turns (e.g., ABI
     constants, dead APIs/fields, stale exemptions, GPU perf scopes).
   - Recurring bug classes or state-invalidation invariants that a deterministic
     or randomized oracle test can catch automatically on every `make test`.
   - Missing pre-computed context that
     [`scripts/review-packet.py`](../../../scripts/review-packet.py) or
     [`scripts/csym.py`](../../../scripts/csym.py) can emit upfront.
2. **Escalate up the 4-layer ladder** (per `AGENTS.md` `/learn` rules):
   1. Low-noise mechanical rule in [`scripts/check-style.py`](../../../scripts/check-style.py)
      or advisory detector in [`scripts/check-smells.py`](../../../scripts/check-smells.py).
   2. Reusable invariant / parity oracle test in `test/`.
   3. Narrow checklist or playbook update in `.agents/skills/*` or `docs/`.
   4. `AGENTS.md` only for universal guardrails.
3. Apply quick high-payoff hardening immediately or queue larger tooling work in
   [`docs/todo.md`](../../../docs/todo.md); skip if the review surfaced nothing
   reusable (*"Clean — no retro actions"* is a valid outcome).
