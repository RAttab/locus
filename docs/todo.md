# Working List & Backlog (`todo.md`)

Ordered execution plan to shore up Locus's foundations before building the map
editor. Tasks are tagged by execution tier (see [`AGENTS.md`](../AGENTS.md) for
subagent routing):

- **`[hydrogen]`** (`flash_lite`): Pure mechanical deletions, include sweeps,
  renames, syntax/attribute passes, and formatting runs.
- **`[neon]`** (`flash`): Nontrivial C implementation, build/Makefile wiring,
  bug fixes, unit test authoring, and mutation verification.
- **`[design]`** (`pro` / Carbon `high`): Architectural spike, API header spec,
  or naming table settled with human approval before handing implementation off
  to `[neon]` or `[hydrogen]`.

---

## Stage 1 — Dead-Code Purge & Green Baseline Build

*Delete condemned subsystems first so subsequent sweeps never touch dead code,
and get `make locus` building and exiting `0`.*

- [ ] **1.1 `[neon]` Unblock compilation & drop orphaned Legion files**:
  - `src/engine.c:7`: Remove stale `#include "db.h"`.
  - Delete orphaned files: `src/locus/config.c`, `src/ux/ux_views.h`, and `doc/`
    (`doc/rgba.jpg`).
  - Drop networking (`src/utils/net.h`, `src/utils/net.c`), `#include
    "utils/net.c"` in `src/utils.c`, and `#include "utils/net.h"` /
    `<sys/epoll.h>` / `<sys/socket.h>` in `src/locus.c`.
  - Drop multiplayer user auth (`src/utils/user.h`, `src/utils/user.c`),
    `#include "utils/user.h"` in `src/editor.h`, and `#include "utils/user.c"`
    in `src/utils.c`.
  - Drop SPSC IPC ring (`src/utils/save_ring.c`), `#include "utils/save_ring.c"`
    in `src/utils/save.c`, and `save_ring*` declarations in `src/utils/save.h`.
  - Stub/clean `ux_toolbar` (`src/ux/ux_toolbar.c`, `src/ux/ux.c:60`) and
    `ux_view_editor` (`src/ux/ux.c:241`) so `build/locus` compiles and links.
  - Fix `render_layer_push_max()` (`src/engine/render.c:368`, `src/ux/ux.c:199`)
    so pushing on an empty `ux_slot_back` (`max == 0`) or non-zero `top` does
    not assert `layer < render.layers.top`.
  - `src/locus/main.c:72`: Return `0` instead of `true` (`1`).

- [ ] **1.2 `[hydrogen]` Remove sound subsystem & audio dependencies**:
  - Delete `src/engine/sound.h`, `src/engine/sound.c`, and `res/sounds/`.
  - Remove `sound.h`/`sound.c` includes (`src/engine.h`, `src/engine.c`),
    `sound_fork()` / `sound_join()` (`src/engine/engine.c`), `sound_sfx_play()`
    (`src/ui/ui_button.c`), and `db_sound_*` (`src/res.S`).
  - Remove `opus`, `alsa`, `ffmpeg`, `SOUNDS`, `OPUS`, and `sounds` rules from
    `Makefile`.

- [ ] **1.3 `[hydrogen]` Switch to OS cursor & drop `cursor` / `star` textures**:
  - Remove `GLFW_CURSOR_HIDDEN` in `src/engine/engine.c:147` to use the native
    OS hardware cursor.
  - Remove `render.cursor`, `render_cursor()`, `render_cursor_size()` (replace
    tooltip offset in `ui_tooltip.c:77` with cell/constant offset), and
    `render_star()` in `src/engine/render.{h,c}`.
  - Delete `res/textures/{cursor,star}.{tga,xcf}`, remove `db_texture_*` from
    `src/res.S`, and guard `textures_populate()` / `textures_close()` in
    `src/engine/textures.c` cleanly when no built-in textures are registered.

- [ ] **1.4 `[hydrogen]` Strip remaining Legion branding, stale code, & leaks**:
  - Update `"Legion"` window title (`src/engine/engine.c:131`), `"LEGION"` magic
    constants (`src/utils/save.c:14-15`), legacy `enum save_magic` entries
    (`src/utils/save.h:34-66` & `save.c:288`), and `*.legion` in `.gitignore`.
  - Remove unused `getopt_long` short flags (`src/locus/main.c:47`), `.lisp` mod
    path helpers (`src/engine/engine.c:327-335`), commented-out shortcuts and
    placeholder comments (`src/ux/ux.c:99-135`), and unused `worker`, `factory`,
    `energy`, `code`, and `map.lanes` theme fields (`src/ui/ui_style.{h,c}`,
    `src/ui/ui_label.{h,c}`).
  - Fix stale header-comment filenames (`src/editor.{h,c}`, `src/common.h`,
    `src/ux.c`, `src/ux/ux.{h,c}`, `src/utils/err.h`), duplicate declarations
    (`src/ui/ui_str.h:21-22`, `src/utils/vec.h:30,33`,
    `src/engine/textures.c:96,98`), `#undef ft_error` typo
    (`src/engine/fonts.c:216`), and missing `FT_Done_FreeType(ft_library)` in
    `fonts_close()` (`src/engine/fonts.c:256`).

---

## Stage 2 — Build System, Compiler Hardening, & Test Harness

*Stand up strict automated gates before running codebase-wide refactors.*

- [ ] **2.1 `[neon]` Modernize `Makefile`, `-std=gnu23`, Sanitizers, `-fanalyzer`, & C23 `#embed`**:
  - Update `Makefile` from `-std=gnu2x` to `-std=gnu23` (or `-std=gnu2y`).
  - Migrate embedded fonts (`src/engine/fonts.c`) and shaders
    (`src/engine/shaders.c`) from `.incbin` to C23 `#embed`, delete `src/res.S`
    and `ASM` rules in `Makefile`, and fix `make all` (`all: shaders locus test`).
  - Add `make san` / `make san-<suite>` (`-fsanitize=address,undefined
    -fno-omit-frame-pointer -fno-sanitize-recover=all`), `make analyze`
    (`gcc -fanalyzer -fsyntax-only`), and an aggregate `make check` pre-review
    gate target (`all`, `test`, `san`, `valgrind`, `analyze`).

- [ ] **2.2 `[design]` -> `[neon]` Strengthen GCC warnings & remove trampolines**:
  - Audit and enable high-signal flags in `Makefile`: `-Werror`, `-Wlogical-op`,
    `-Wduplicated-cond`, `-Wduplicated-branches`, `-Wnull-dereference`,
    `-Wshadow`, `-Wmissing-prototypes`, `-Wtrampolines`,
    `-fstrict-flex-arrays=3`, `-ftrivial-auto-var-init=zero`,
    `-D_FORTIFY_SOURCE=3`, and drop `-Wno-implicit-fallthrough`.
  - Convert escaping GNU nested functions (`src/engine/threads.c:149`,
    `src/engine/engine.c:277`, `src/utils/vecx.h:95`) to `static` functions +
    explicit context (`qsort_r`), and resolve newly surfaced warnings.

- [ ] **2.3 `[hydrogen]` Dependency update pass**:
  - Regenerate vendored OpenGL 4.3 Core loader in `src/engine/glad/` (currently
    glad 0.1.34) and verify external library / font asset versions.

- [ ] **2.4 `[design]` -> `[neon]` Build proper test harness (`test/`)**:
  - **`[design]`**: Spec lightweight `test/test.h` API providing non-aborting
    check/expect macros (capturing caller `file:line` and continuing execution so
    runs reveal the full spectrum of failures), silent-on-pass / rich-diagnostic
    failure reporting, and CLI filtering to target individual `check_*` cases
    within a suite.
  - **`[neon]`**: Implement harness, migrate `test/ring_test.c`, and convert
    `test/rng_test.c` to silent statistical PRNG distribution checks (dumping
    histograms only on failure) + add `rng` to default `TEST` in `Makefile`.

---

## Stage 3 — `common` & `utils` Bug Fixes + Unit Test Suites

*Isolated, single-module `[neon]` commits verified under `make san`, `make
valgrind`, `make analyze`, and code-mutation checks.*

- [ ] **3.1 `[neon]` Audit `src/common.{h,c}` & add `locus_*` C23 macros**:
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

- [ ] **3.2 `[neon]` Fix `bits` bugs + `test/bits_test.c`**:
  - `src/utils/bits.h:40,45`: Fix `i64_ceil_div(0, d)` and `u64_ceil_div(0, d)`
    returning `1` instead of `0` (and fix `u64_ceil_div` return type to
    `uint64_t`).
  - `src/utils/bits.h:178`: Mask unused high bits in the final 64-bit word after
    `bits_flip()` so `bits_count()`, `bits_eq()`, `bits_msb()`, and `bits_next()`
    stay valid.
  - Add `test/bits_test.c` covering inline (`<= 64`) and heap (`> 64`) bitsets,
    math helpers, and `save`/`load`.

- [ ] **3.3 `[neon]` Fix `vec` & `heap` + `test/vec_test.c`, `test/heap_test.c`**:
  - `src/utils/vecx.h:60`: Handle `cap == 0` (`vec*_reserve(0)`) in
    `vec*_append()` so growth does not `0 * 2` and write out of bounds.
  - Add `test/vec_test.c` (reserve/grow/append/copy/eq/sort/save) and
    `test/heap_test.c` (size classes, multi-page `mremap`, free-list reuse,
    `save`/`load`).

- [ ] **3.4 `[neon]` Fix `htable` & `hset` + `test/htable_test.c`, `test/hset_test.c`**:
  - `src/utils/hset.c:83`: Fix `hset_clone()` heap buffer overflow / bucket
    corruption by allocating `src->cap` directly instead of `hset_reserve(src->len)`.
  - `src/utils/hset.h:43` & `hset.c:179`: Reconcile `hset_diff()` declaration vs.
    `hset_ret()` definition.
  - Add `test/htable_test.c` and `test/hset_test.c` (probing window saturation,
    resize cascades, set algebra, `save`/`load`).

- [ ] **3.5 `[neon]` Fix `str` & `color` + `test/str_test.c`, `test/color_test.c`**:
  - `src/utils/str.c:118,146`: Fix `(*src >= '0' || *src <= '9')` (`||` -> `&&`)
    in `str_atod()` and `str_atou()`.
  - `src/utils/str.c:142`: Fix `str_atou()` `"0x"` consumed-byte count.
  - `src/utils/str.c:162,230`: Clamp `unit` index in `str_scaled()` for values
    `>= 10^15`; fix `>=` bounds check in `str_keycode_shift()` (`c == 127`).
  - `src/utils/color.c:30,53`: Normalize negative hue in `hsv_from_rgb()` when
    `v == r` and `g < b`; handle `h == 1.0f` (`h * 6 == 6.0`) in `hsv_to_rgb()`.
  - Add `test/str_test.c` and `test/color_test.c`.

- [ ] **3.6 `[neon]` Fix `save` & `fs` + `test/save_test.c`**:
  - `src/utils/save_file.c:92,96,106,154`: Remove unreachable `munmap`, add
    missing `mem_free(save)` on failure paths, and leave `save->grow = nullptr`
    in `save_file_load()`.
  - `src/utils/save.c:288`: Cover `save_magic_vec32`, `save_magic_ring16`, and
    `save_magic_bits` in `save_prof_dump()`.
  - Add `test/save_test.c` covering `save_mem`, `save_file` atomic swap/seal,
    and `save_prof`.

- [ ] **3.7 `[neon]` Fix `token` & `config` + `test/token_test.c`, `test/config_test.c`**:
  - `src/utils/token.c:75,223`: Fix 1-byte past-EOF dereference in `token_inc()`
    and move `token_eof()` check after consuming `'$'` in `case token_reg:`.
  - Add `test/token_test.c` and `test/config_test.c` (reader/writer round-trips
    and error reporting).

---

## Stage 4 — String Library, `utils.h`, Naming, & C23 Normalization

*Cross-cutting cleanups executed once `utils` is tested (skipping uncompiled
`src/utils/qtree.{h,c}` until Editor Phase).*

- [ ] **4.1 `[design]` -> `[neon]` Replace `struct symbol` with a full-fledged string library**:
  - **`[design]`**: Spec unified string / string-view / owned-buffer types in
    `src/utils/str.h` to retire 30-char restricted `struct symbol`
    (`src/utils/symbol.{h,c}`) and consolidate `strbuf` / `ui_str` *(avoiding
    `symbol`'s current `symbol_cmp` sign bug, NUL-underflow, and unvalidated
    `symbol_load` lengths)*.
  - **`[neon]`**: Implement and test in `str_test.c`, migrate `token`, `config`,
    and `ui`, and delete `src/utils/symbol.{h,c}`.

- [ ] **4.2 `[hydrogen]` Unify `utils` into centralized include model (`src/utils.h`)**:
  - Create top-level `src/utils.h` umbrella header (plus `src/utils/types.h` if
    needed) and strip per-file `#include "utils/*.h"` cherry-picking across all
    modules.

- [ ] **4.3 `[design]` -> `[hydrogen]` Normalize lifecycle naming conventions**:
  - **`[design]`**: Finalize a single constructor/destructor & reset table in
    [`docs/style.md`](style.md) (standardizing `make_*`, `*_init`/`*_free`,
    `*_alloc`/`*_free`, and `*_clear` vs. `*_reset` across `htable`, `bits`,
    `strbuf`, `ui_*`, `ux`, `engine`).
  - **`[hydrogen]`**: Apply mechanical renames one module per commit.

- [ ] **4.4 `[hydrogen]` C23 keyword/attribute sweep & `.clang-format`**:
  - Sweep `src/` and `test/`: `NULL` -> `nullptr`, `#define` / anonymous `enum`
    constants -> `constexpr`, fixed underlying types on all `enum`s, C23 unnamed
    unused parameters, and drop redundant `<stdbool.h>` / `<assert.h>` shims.
  - Apply `locus_nodiscard` (`vec*`, `ring*`, `hset`, `save_read_magic`),
    `locus_noreturn` (`fail*`, `usage`), `locus_fallthrough`, `locus_malloc`,
    and `locus_cleanup` where appropriate.
  - Add `.clang-format` matching [`docs/style.md`](style.md) + `make fmt` /
    `make fmt-check` targets, and format the repository in one dedicated commit.

---

## Stage 5 — `ui`, `ux`, & Renderer Bug Fixes + Focus Rework

- [ ] **5.1 `[neon]` Fix audited `ui`, `ux`, & `engine` bugs**:
  - `src/ui/ui_input.c:44,85,219,285`: Add missing `break;` after `case '
    '...'~':` (currently falls through to `ev_key_delete`); fix
    `mem_array_alloc_t(*input.buf.c, ...)` element size; widen `buf.len` and
    `carret` so length `256` (`ui_input_cap`) cannot wrap `uint8_t` to `0`.
  - `src/ui/ui_str.c:76`: Clamp `str->len` on `vsnprintf()` truncation *(if not
    already superseded by Stage 4.1)*.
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

- [ ] **5.2 `[design]` -> `[neon]` Rework the UI focus system**:
  - Redesign `src/ui/ui_focus.{h,c}` and `ui_panel` focus tracking to eliminate
    implicit `ui_panel_current()` capture and leaked static `ui_focus.panels`
    `htable` state, with unit tests.

---

## Stage 6 — `engine` Desktop Modernization

*Convert the fullscreen game shell into an event-driven desktop editor shell.*

- [ ] **6.1 `[design]` Investigate removing GLFW for native Linux windowing**:
  - Evaluate replacing `glfw3` with a direct Wayland / X11 + EGL/GLX +
    `xkbcommon` backend *before* writing windowed mode, resize, and clipboard
    code so platform integration is implemented once.

- [ ] **6.2 `[design]` -> `[neon]` Windowed desktop app, DPI-fixed UI, & resize reflow**:
  - Switch from primary-monitor fullscreen to a standard, resizable desktop
    window with OS clipboard integration (`ui_clipboard`).
  - Decouple `engine_area()` from `viewport.w / 240` so UI coordinates map 1:1
    to window space, UI font size stays fixed across resizes, `ev_mouse_convert()`
    (`src/engine/events.c:219`) matches `engine_area()` exactly, and `ux` slots /
    `ui_layout` containers reflow cleanly on resize.

- [ ] **6.3 `[design]` -> `[neon]` Render-as-needed loop & one-time worker threads**:
  - Switch `engine_loop()` from fixed 60 Hz polling to event-blocking +
    dirty/timer invalidation (e.g., caret blink) so idle CPU/GPU usage is zero.
  - Replace Legion's CPU-pinned persistent thread pools (`src/engine/threads.{h,c}`)
    with on-demand one-shot worker threads (dropping the `>= 4` core assertion).

- [ ] **6.4 `[design]` -> `[neon]` Flexible proportional & multi-size font system**:
  - Replace static uniform-cell monospace font arrays (`src/engine/fonts.c`,
    `render.c`, and `ui` cell-grid assumptions) with variable-width glyph
    metrics (advance/bearing/kerning) and multi-size glyph atlases or SDF/MSDF
    *(superseding `fonts_face_pt()`'s broken binary search at `fonts.c:136`)*.

---

## Stage 7 — Agent Skills & Pre-Editor Doc Sync

- [ ] **7.1 `[hydrogen]` Add workspace skills & refresh docs**:
  - Create `.agents/skills/<name>/SKILL.md` runbooks (`new-test`, `add-resource`,
    `new-view`) matching the finalized test harness, `#embed`, and `ux` patterns.
  - Update `AGENTS.md`, `docs/*.md`, and `src/*/module.md` to reflect all
    completed foundation changes (sound/net/symbol/res.S removal, `utils.h`,
    windowed render-on-demand engine, flexible fonts).

---

## Phase B — Locus Editor Roadmap (Post-Foundation)

*Parked until Stages 1–7 are complete:*

- [ ] **Grid + print DPI coordinate system (`editor/coord`)**: Replace Legion's
  `top.area.sector` `struct coord` (`src/editor/coord.{h,c}`, including its
  `1 <<` shift-width and half-open/closed rect bugs) with a print-map coordinate
  model based on grid squares and target DPI.
- [ ] **Spatial index (`qtree`)**: Repair or rewrite uncompiled
  `src/utils/qtree.{h,c}` around the new coordinate system with isolated unit
  tests.
- [ ] **Canvas & viewport (`editor` + `ux_view_editor`)**: Panning,
  cursor-anchored zoom, grid overlay, and world <-> screen projection.
- [ ] **Layer management**: Ordered layer stack + inspector panel (visibility,
  lock, opacity, reordering, groups).
- [ ] **Assets database**: Built-in + `~/.locus` asset scanner/index, dynamic
  texture loading, and searchable browser panel.
- [ ] **Core map primitives & tools**:
  - **Areas** (polygon/rect/freeform rooms & terrain, textured fills)
  - **Lines** (walls, paths, variable-width textured strokes, occluder flags)
  - **Objects** (transformed stamp instances)
  - **Texts** (scalable map labels & annotations)
  - **Lighting & Shadows** (light sources, 2D visibility/shadow casting, falloff)
- [ ] **Save format (`docs/format.md`), undo/redo, & export**: Specify `.locus`
  binary schema in `docs/format.md`, wire command history + toolbar New/Open/Save,
  and implement print-DPI PNG + VTT wall/light export.
