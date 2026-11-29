# Working List & Backlog (`todo.md`)

Ordered execution plan to shore up Locus's foundations before building the map
editor. Each stage heading starts with its shorthand (`Build`, `Utils`,
`Normalize`, `UI`, `Engine`, `Docs`), used as the branch name (lowercase) and
commit prefix (`<Stage>: ...`). Remove items once completed (delete the stage
section when empty). Tasks are tagged by execution tier (see
[`AGENTS.md`](../AGENTS.md) for subagent routing):

- **`[hydrogen]`** (`flash_lite`): Pure mechanical deletions, include sweeps,
  renames, syntax/attribute passes, and formatting runs.
- **`[neon]`** (`flash`): Nontrivial C implementation, build/Makefile wiring,
  bug fixes, unit test authoring, and mutation verification.
- **`[design]`** (`pro` / Carbon `high`): Architectural spike, API header spec,
  or naming table settled with human approval before handing implementation off
  to `[neon]` or `[hydrogen]`.

---

## Build — Build System, Compiler Hardening, & Test Harness

*Stand up strict automated gates before running codebase-wide refactors.*

- **`[neon]` Modernize `Makefile`, `-std=gnu23`, Sanitizers, `-fanalyzer`, & C23 `#embed`**:
  - Update `Makefile` from `-std=gnu2x` to `-std=gnu23` (or `-std=gnu2y`).
  - Migrate embedded fonts (`src/engine/fonts.c`) and shaders
    (`src/engine/shaders.c`) from `.incbin` to C23 `#embed`, delete `src/res.S`
    and `ASM` rules in `Makefile`, and fix `make all` (`all: shaders locus test`).
  - Add `make san` / `make san-<suite>` (`-fsanitize=address,undefined
    -fno-omit-frame-pointer -fno-sanitize-recover=all`), `make analyze`
    (`gcc -fanalyzer -fsyntax-only`), and an aggregate `make check` pre-review
    gate target (`all`, `test`, `san`, `valgrind`, `analyze`).

- **`[design]` -> `[neon]` Strengthen GCC warnings & remove trampolines**:
  - Audit and enable high-signal flags in `Makefile`: `-Werror`, `-Wlogical-op`,
    `-Wduplicated-cond`, `-Wduplicated-branches`, `-Wnull-dereference`,
    `-Wshadow`, `-Wmissing-prototypes`, `-Wtrampolines`,
    `-fstrict-flex-arrays=3`, `-ftrivial-auto-var-init=zero`,
    `-D_FORTIFY_SOURCE=3`, and drop `-Wno-implicit-fallthrough`.
  - Convert escaping GNU nested functions (`src/engine/threads.c:149`,
    `src/engine/engine.c:277`, `src/utils/vecx.h:95`) to `static` functions +
    explicit context (`qsort_r`), and resolve newly surfaced warnings.

- **`[hydrogen]` Dependency update pass**:
  - Regenerate vendored OpenGL 4.3 Core loader in `src/engine/glad/` (currently
    glad 0.1.34) and verify external library / font asset versions.

- **`[design]` -> `[neon]` Build proper test harness (`test/`)**:
  - **`[design]`**: Spec lightweight `test/test.h` API providing non-aborting
    check/expect macros (capturing caller `file:line` and continuing execution so
    runs reveal the full spectrum of failures), silent-on-pass / rich-diagnostic
    failure reporting, and CLI filtering to target individual `check_*` cases
    within a suite.
  - **`[neon]`**: Implement harness, migrate `test/ring_test.c`, and convert
    `test/rng_test.c` to silent statistical PRNG distribution checks (dumping
    histograms only on failure) + add `rng` to default `TEST` in `Makefile`.

---

## Utils — `common` & `utils` Bug Fixes + Unit Test Suites

*Isolated, single-module `[neon]` commits verified under `make san`, `make
valgrind`, `make analyze`, and code-mutation checks.*

- **`[neon]` Audit `src/common.{h,c}` & add `locus_*` C23 macros**:
  - Prune dead utilities in `src/common.h` (e.g., unused `atomic_double`,
    `int128_t`/`uint128_t`, `locus_assert_type_eq`, `locus_swap`,
    `locus_zero_from`, `locus_zero_after`, `mem_align_*`—or fix `mem_align_realloc`
    leak/overflow at `src/common.h:196` and test if retained).
  - Add `locus_nodiscard`, `locus_fallthrough`, `locus_noreturn`,
    `locus_cleanup(fn)`, `locus_ctor`, `locus_dtor`, and `locus_malloc` /
    `locus_malloc_free(fn, idx)` in `src/common.h` (keeping module code free of
    raw `__attribute__` / `__builtin_*`).
  - Adopt `<stdckdint.h>` and `<stdbit.h>` inside `src/common.h` /
    `src/utils/bits.h`.

- **`[neon]` Fix `bits` bugs + `test/bits_test.c`**:
  - `src/utils/bits.h:40,45`: Fix `i64_ceil_div(0, d)` and `u64_ceil_div(0, d)`
    returning `1` instead of `0` (and fix `u64_ceil_div` return type to
    `uint64_t`).
  - `src/utils/bits.h:178`: Mask unused high bits in the final 64-bit word after
    `bits_flip()` so `bits_count()`, `bits_eq()`, `bits_msb()`, and `bits_next()`
    stay valid.
  - Add `test/bits_test.c` covering inline (`<= 64`) and heap (`> 64`) bitsets,
    math helpers, and `save`/`load`.

- **`[neon]` Fix `vec` & `heap` + `test/vec_test.c`, `test/heap_test.c`**:
  - `src/utils/vecx.h:60`: Handle `cap == 0` (`vec*_reserve(0)`) in
    `vec*_append()` so growth does not `0 * 2` and write out of bounds.
  - Add `test/vec_test.c` (reserve/grow/append/copy/eq/sort/save) and
    `test/heap_test.c` (size classes, multi-page `mremap`, free-list reuse,
    `save`/`load`).

- **`[neon]` Fix `htable` & `hset` + `test/htable_test.c`, `test/hset_test.c`**:
  - `src/utils/hset.c:83`: Fix `hset_clone()` heap buffer overflow / bucket
    corruption by allocating `src->cap` directly instead of `hset_reserve(src->len)`.
  - `src/utils/hset.h:43` & `hset.c:179`: Reconcile `hset_diff()` declaration vs.
    `hset_ret()` definition.
  - Add `test/htable_test.c` and `test/hset_test.c` (probing window saturation,
    resize cascades, set algebra, `save`/`load`).

- **`[neon]` Fix `str` & `color` + `test/str_test.c`, `test/color_test.c`**:
  - `src/utils/str.c:118,146`: Fix `(*src >= '0' || *src <= '9')` (`||` -> `&&`)
    in `str_atod()` and `str_atou()`.
  - `src/utils/str.c:142`: Fix `str_atou()` `"0x"` consumed-byte count.
  - `src/utils/str.c:162,230`: Clamp `unit` index in `str_scaled()` for values
    `>= 10^15`; fix `>=` bounds check in `str_keycode_shift()` (`c == 127`).
  - `src/utils/color.c:30,53`: Normalize negative hue in `hsv_from_rgb()` when
    `v == r` and `g < b`; handle `h == 1.0f` (`h * 6 == 6.0`) in `hsv_to_rgb()`.
  - Add `test/str_test.c` and `test/color_test.c`.

- **`[neon]` Fix `save` & `fs` + `test/save_test.c`**:
  - `src/utils/save_file.c:92,96,106,154`: Remove unreachable `munmap`, add
    missing `mem_free(save)` on failure paths, and leave `save->grow = nullptr`
    in `save_file_load()`.
  - Add `test/save_test.c` covering `save_mem`, `save_file` atomic swap/seal,
    and `save_prof`.

- **`[neon]` Fix `token` & `config` + `test/token_test.c`, `test/config_test.c`**:
  - `src/utils/token.c:75,223`: Fix 1-byte past-EOF dereference in `token_inc()`
    and move `token_eof()` check after consuming `'$'` in `case token_reg:`.
  - Add `test/token_test.c` and `test/config_test.c` (reader/writer round-trips
    and error reporting).

---

## Normalize — String Library, `utils.h`, Naming, & C23 Normalization

*Cross-cutting cleanups executed once `utils` is tested (skipping uncompiled
`src/utils/qtree.{h,c}` until Editor Phase).*

- **`[design]` -> `[neon]` Replace `struct symbol` with a full-fledged string library**:
  - **`[design]`**: Spec unified string / string-view / owned-buffer types in
    `src/utils/str.h` to retire 30-char restricted `struct symbol`
    (`src/utils/symbol.{h,c}`) and consolidate `strbuf` / `ui_str` *(avoiding
    `symbol`'s current `symbol_cmp` sign bug, NUL-underflow, and unvalidated
    `symbol_load` lengths)*.
  - **`[neon]`**: Implement and test in `str_test.c`, migrate `token`, `config`,
    and `ui`, and delete `src/utils/symbol.{h,c}`.

- **`[hydrogen]` Unify `utils` into centralized include model (`src/utils.h`)**:
  - Create top-level `src/utils.h` umbrella header (plus `src/utils/types.h` if
    needed) and strip per-file `#include "utils/*.h"` cherry-picking across all
    modules.

- **`[design]` -> `[hydrogen]` Normalize lifecycle naming conventions**:
  - **`[design]`**: Finalize a single constructor/destructor & reset table in
    [`docs/style.md`](style.md) (standardizing `make_*`, `*_init`/`*_free`,
    `*_alloc`/`*_free`, and `*_clear` vs. `*_reset` across `htable`, `bits`,
    `strbuf`, `ui_*`, `ux`, `engine`).
  - **`[hydrogen]`**: Apply mechanical renames one module per commit.

- **`[hydrogen]` C23 keyword/attribute sweep & `.clang-format`**:
  - Sweep `src/` and `test/`: `NULL` -> `nullptr`, `#define` / anonymous `enum`
    constants -> `constexpr`, fixed underlying types on all `enum`s, C23 unnamed
    unused parameters, and drop redundant `<stdbool.h>` / `<assert.h>` shims.
  - Apply `locus_nodiscard` (`vec*`, `ring*`, `hset`, `save_read_magic`),
    `locus_noreturn` (`fail*`, `usage`), `locus_fallthrough`, `locus_malloc`,
    and `locus_cleanup` where appropriate.
  - Add `.clang-format` matching [`docs/style.md`](style.md) + `make fmt` /
    `make fmt-check` targets, and format the repository in one dedicated commit.

---

## UI — `ui`, `ux`, & Renderer Bug Fixes + Focus Rework

- **`[neon]` Fix audited `ui`, `ux`, & `engine` bugs**:
  - `src/ui/ui_input.c:44,85,219,285`: Add missing `break;` after `case '
    '...'~':` (currently falls through to `ev_key_delete`); fix
    `mem_array_alloc_t(*input.buf.c, ...)` element size; widen `buf.len` and
    `carret` so length `256` (`ui_input_cap`) cannot wrap `uint8_t` to `0`.
  - `src/ui/ui_str.c:76`: Clamp `str->len` on `vsnprintf()` truncation *(if not
    already superseded by `Normalize`)*.
  - `src/ui/ui_tabs.c:122,228,349`: Guard `ui->len == 0` underflow; remove bogus
    `assert(ui->first > 0)` when clicking right scroll arrow; check
    `ui->right.show` instead of `ui->left.show` when rendering `>`.
  - `src/ui/ui_scroll.c:111,228,262`: Divide horizontal drag by `scroll->w.w`
    instead of `scroll->w.h`; add missing `break;` in `ev_state_down`; guard
    `visible == 0` underflow in `ui_scroll_visible()`.
  - `src/ui/ui_list.c:119`: Filter for `ev_state_up` so clicks do not fire twice.
  - `src/ui/ui_panel.c:128`: Skip `ui_button_event(&panel->close)` on
    `panel->menu` panels.
  - `src/ux/ux.c:266,274`: Call `old->fn.hide` when evicting a slot in
    `ux_show()`; add missing `return;` after `if (!slot) ux_show(view);` in
    `ux_show_slot()`.
  - `src/engine/engine.c:97,202,209` & `render.c:899`: Guard `len <= 0` in
    `gl_error()`; rename swapped `(rows, cols)` parameters in `engine_dim()` /
    `engine_dim_margin()` to `(cols, rows)`; wire `render_type_font_italic` in
    `render.c`.

- **`[design]` -> `[neon]` Rework the UI focus system**:
  - Redesign `src/ui/ui_focus.{h,c}` and `ui_panel` focus tracking to eliminate
    implicit `ui_panel_current()` capture and leaked static `ui_focus.panels`
    `htable` state, with unit tests.

---

## Engine — `engine` Desktop Modernization

*Convert the fullscreen game shell into an event-driven desktop editor shell.*

- **`[design]` Investigate removing GLFW for native Linux windowing**:
  - Evaluate replacing `glfw3` with a direct Wayland / X11 + EGL/GLX +
    `xkbcommon` backend *before* writing windowed mode, resize, and clipboard
    code so platform integration is implemented once.

- **`[design]` -> `[neon]` Windowed desktop app, DPI-fixed UI, & resize reflow**:
  - Switch from primary-monitor fullscreen to a standard, resizable desktop
    window with OS clipboard integration (`ui_clipboard`).
  - Decouple `engine_area()` from `viewport.w / 240` so UI coordinates map 1:1
    to window space, UI font size stays fixed across resizes, `ev_mouse_convert()`
    (`src/engine/events.c:219`) matches `engine_area()` exactly, and `ux` slots /
    `ui_layout` containers reflow cleanly on resize.

- **`[design]` -> `[neon]` Render-as-needed loop & one-time worker threads**:
  - Switch `engine_loop()` from fixed 60 Hz polling to event-blocking +
    dirty/timer invalidation (e.g., caret blink) so idle CPU/GPU usage is zero.
  - Replace Legion's CPU-pinned persistent thread pools (`src/engine/threads.{h,c}`)
    with on-demand one-shot worker threads (dropping the `>= 4` core assertion).

- **`[design]` -> `[neon]` Flexible proportional & multi-size font system**:
  - Replace static uniform-cell monospace font arrays (`src/engine/fonts.c`,
    `render.c`, and `ui` cell-grid assumptions) with variable-width glyph
    metrics (advance/bearing/kerning) and multi-size glyph atlases or SDF/MSDF
    *(superseding `fonts_face_pt()`'s broken binary search at `fonts.c:136`)*.

---

## Docs — Agent Skills & Pre-Editor Doc Sync

- **`[hydrogen]` Add workspace skills & refresh docs**:
  - Create `.agents/skills/<name>/SKILL.md` runbooks (`new-test`, `add-resource`,
    `new-view`) matching the finalized test harness, `#embed`, and `ux` patterns.
  - Update `AGENTS.md`, `docs/*.md`, and `src/*/module.md` to reflect all
    completed foundation changes (sound/net/symbol/res.S removal, `utils.h`,
    windowed render-on-demand engine, flexible fonts).

---

## Editor — Locus Editor Roadmap (Post-Foundation)

*Parked until foundation stages (`Build` through `Docs`) are complete:*

- **Grid + print DPI coordinate system (`editor/coord`)**: Replace Legion's
  `top.area.sector` `struct coord` (`src/editor/coord.{h,c}`, including its
  `1 <<` shift-width and half-open/closed rect bugs) with a print-map coordinate
  model based on grid squares and target DPI.
- **Spatial index (`qtree`)**: Repair or rewrite uncompiled
  `src/utils/qtree.{h,c}` around the new coordinate system with isolated unit
  tests.
- **Canvas & viewport (`editor` + `ux_view_editor`)**: Panning,
  cursor-anchored zoom, grid overlay, and world <-> screen projection.
- **Layer management**: Ordered layer stack + inspector panel (visibility,
  lock, opacity, reordering, groups).
- **Assets database**: Built-in + `~/.locus` asset scanner/index, dynamic
  texture loading, and searchable browser panel.
- **Core map primitives & tools**:
  - **Areas** (polygon/rect/freeform rooms & terrain, textured fills)
  - **Lines** (walls, paths, variable-width textured strokes, occluder flags)
  - **Objects** (transformed stamp instances)
  - **Texts** (scalable map labels & annotations)
  - **Lighting & Shadows** (light sources, 2D visibility/shadow casting, falloff)
- **Save format (`docs/format.md`), undo/redo, & export**: Specify `.locus`
  binary schema in `docs/format.md`, wire command history + toolbar New/Open/Save,
  and implement print-DPI PNG + VTT wall/light export.
