# Code Style Guide

Locus targets **Linux (`_GNU_SOURCE`) on x86-64** compiled exclusively with
**GCC** using the latest GNU C standard (`-std=gnu2x` / `-std=gnu23` / `-std=gnu2y`).
Cross-compiler or legacy C portability shims are non-goals; lean into modern C
and GNU extensions where they reduce boilerplate or catch bugs.

## File Structure & Unity Builds

- **Header banner**: Every `.h`, `.c`, and `Makefile` starts with the
  4-line author + FreeBSD attribution comment.
- **Include guards**: Always `#pragma once`. Never `#ifndef` guards.
- **Header & section organization**: Group related structs, enums, constants,
  and functions logically together rather than dumping all types at the top and
  all functions at the bottom. Separate each logical group with an 80-column
  dashed section banner so headers and source files are visually distinct and
  easy to scan. Mirror the header's section ordering in the corresponding `.c`
  file, placing `static` helpers immediately before the functions that use them:
  ```c
  // -----------------------------------------------------------------------------
  // section_name
  // -----------------------------------------------------------------------------
  ```
- **Unity modules & centralized `#include`s**:
  - Top-level modules expose `src/<mod>.h` (public umbrella header) and compile
    via a single `src/<mod>.c` translation unit that `#include`s implementation
    files in `src/<mod>/*.c`.
  - **Do not put `#include`s inside `src/<mod>/*.h` or `src/<mod>/*.c`**: Manage
    all header and source `#include`s in topological order at the `src/<mod>.h`
    and `src/<mod>.c` level.
  - **`<mod>/types.h` for cycle breaking (never `types.c`)**: Modules provide
    `src/<mod>/types.h` (`geom/types.h`, `map/types.h`, `io/types.h`,
    `engine/types.h`, `assets/types.h`, `session/types.h`, `ui/types.h`, and
    `chrome/types.h`) strictly for foundational types, enums, constants,
    typedefs, and forward declarations. `src/<mod>.h` includes `<mod>/types.h`
    first, and other modules may `#include "<mod>/types.h"` directly to avoid
    cyclic umbrella-header dependencies. Never add a `types.c` file—place
    module-level functions and helpers in `<mod>/<mod>.{h,c}` or `<mod>/util.{h,c}`
    (enforced by `no_types_c` in `scripts/check-style.py`).
  - **Module style singletons (`style.{h,c}`)**: Centralize UI layout metrics
    (`unit`, `struct dim`), chrome/panel dimensions, and canvas visual tokens in
    `ui_st` (`src/ui/ui_style.{h,c}`), `chrome_st` (`src/chrome/style.{h,c}`),
    `panels_st` (`src/panels/style.{h,c}`), and `editor_st`
    (`src/editor/style.{h,c}`) rather than file-local `constexpr unit`/`dim`
    constants (enforced by `style_metrics` in `scripts/check-style.py`).
- **Internal linkage**: Because submodules share a translation unit, keep
  module-private helpers and state `static`. For C99/C23 `inline` functions in
  headers, emit the external definition once in the `.c` unit (`extern void
  mem_free(void *);` in `src/common.c`).

## Naming

Everything uses **`snake_case`**—types, functions, variables, macros, and enum
constants (reserve `UPPER_SNAKE_CASE` only for standard/library macros like
`UINT32_MAX`, `_GNU_SOURCE`, or `EGL_*` constants).

| Construct | Convention | Examples |
| :--- | :--- | :--- |
| Types | `struct <mod>_<name>` or terse domain noun | `struct ui_button`, `struct htable`, `struct map_grid` |
| Scalar aliases | `typedef <underlying> <name>` | `unit`, `sys_ts`, `hash_val`, `render_layer` |
| Functions | `<type>_<verb>` or `<mod>_<noun>_<verb>` | `htable_put()`, `ui_panel_render()`, `render_rect()` |
| Value constructors | `make_<type>(...)` | `make_pos()`, `make_rect()`, `make_rgba()`, `make_pt()` |
| Zero / empty sentinels | `<type>_nil()` / `<type>_is_nil()` | `rect_nil()`, `rgba_is_nil()`, `bbox_is_nil()` |
| Lifecycle pairs | `make_<type>`, `<type>_new`, `<type>_init`, `<type>_alloc`, `<type>_open`/`_close`, `<mod>_init`/`_close`, `_clone`/`_copy`/`_clear`/`_reset`/`_free` | `ui_button()`, `bits_init()` / `bits_free()`, `vec64_alloc()`, `mfile_open()` / `mfile_close()` |
| Enums | Fixed underlying type; `0` is `<stem>_nil`, count is `<stem>_len` | `enum chrome_view : uint8_t { chrome_view_nil = 0, ..., chrome_view_len };` |
| Scoped projection | `render_proj_push()`/`pop()` sets stack default; `*_opts.area` overrides per call | `render_proj_push(proj)`, `render_line(..., .area = proj)` |
| Styled constructors | `*_opts.style` or `_s` suffix takes explicit style override | `ui_button(.style = ...)`, `ui_scroll_new_s()` |

- **Consistent domain vocabulary**: Pick one form for domain nouns within a
  module—do not mix abbreviations (`lvl`, `lyr`) with full words (`level`,
  `layer`) in sibling functions or fields. Name helpers for their concrete
  effect (`editor_consume_pan_key`) rather than generic verbs (`*_update_keys`).

### Lifecycle

| Category | Constructor / Init | Teardown | State Ops | Contract & Attributes | Examples |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **Pure value (POD)** | `make_<type>(...)` | *(none)* | `<type>_nil()`, `<type>_is_nil(v)` | Value return; zero heap/OS resources. | `make_pos()`, `make_rgba()`, `make_rng()`, `make_str()`, `make_ui_widget()` |
| **Value-returned resource struct** | `<type>_new(...)`, `<type>(...)` | `<type>_free(struct <type> *)` | `<type>_clear(...)` | Value return; caller owns struct; `_free` is `{0}`-safe and zeroes pointers. | `ui_button()`, `ui_tree()`, `ui_values_new()` |
| **In-place struct** | `<type>_init(struct <type> *, ...)` | `<type>_free(struct <type> *)` | `<type>_clear(...)`, `<type>_reset(...)` | Initializes via pointer; `_free` is `{0}`-safe and zeroes fields. | `bits_init()` / `bits_free()`, `strbuf_init()` / `strbuf_free()`, `htable_free()` |
| **Heap object / FAM** | `<type>_alloc(...)`, `<type>_from(...)`, `<type>_clone(...)` | `<type>_free(struct <type> *)` | `<type>_clear(...)` | Returns `struct <type> *` (`[[nodiscard, gnu::malloc]]`); `_free(nullptr)` is no-op. | `hset_alloc()`, `hset_from()`, `ui_panel_alloc_menu()`, `render_target_alloc()` |
| **OS / I/O handle** | `<type>_open(...)`, `<type>_create*(...)`, `<type>_load(...)` | `<type>_close(...)` | `<type>_reset(...)` | Owns fd / `DIR *` / `mmap`; `_close` is null/`{0}`-safe. | `mfile_open()` / `mfile_close()`, `dir_it_open()` / `dir_it_close()`, `config_read()` / `config_close()` |
| **Module singleton** | `<mod>_init(...)` | `<mod>_close(void)` | `<mod>_reset(void)` | Process/subsystem global state; symmetric `_init` / `_close`. | `engine_init()` / `engine_close()`, `chrome_init()` / `chrome_close()`, `ui_clipboard_init()` / `ui_clipboard_close()` |
| **Copy / Clear / Reset** | — | — | `_clone`, `_copy`, `_clear`, `_reset` | `_clone` allocates new copy; `_copy(dst, src)` writes into existing `dst`; `_clear` empties keeping cap; `_reset` rewinds/restores defaults (**never frees**). | `hset_clone()`, `bits_copy()`, `htable_clear()`, `strbuf_clear()`, `chrome_reset()` |

## Formatting

- **Indentation & width**: 4 spaces, no tabs in C files (tabs only in `Makefile`
  recipes). Target ~100 columns.
- **Pointers**: Bind `*` to the variable name (`struct htable *ht`), or after a
  space in unnamed parameter prototypes (`void htable_free(struct htable *);`).
- **Braces**:
  - **Functions, `struct`, `union`, `enum`, and `switch`**: Opening `{` on its
    own line (except trivial one-liners like `inline void mem_free(void *p) { free(p); }`).
  - **Control flow (`if`, `else`, `for`, `while`, `do`)**: Opening `{` on the
    same line; `else` / `else if` starts on a new line after `}`. Omit braces
    on single-statement branches (`if (...) return ...;`, `else foo();`).
  - **`switch` cases**: Wrap every case body in braces on one or more lines:
    ```c
    switch (kind)
    {
    case kind_foo: { do_foo(); break; }
    default: { assert(false); }
    }
    ```
- **Flat control flow & early returns**: Keep nesting shallow. Invert
  conditions to handle short/special/error cases with early `return` or
  `continue` (or `goto fail_*` when cleaning up resources) so the main path
  stays at top-level indentation.
- **Function size & decomposition**: Target focused functions **`<= ~60` lines**
  and nesting **`<= 3` levels**, and split single-file implementations exceeding
  **`~700` lines** along crisp phase boundaries (`src/<mod>/<comp>_<phase>.c`,
  ordered in `src/<mod>.c`). Whenever a function accumulates numbered step
  comments (`// 1.`, `// 2.`)—especially during bug or fuzz hardening—extract
  each phase into a named `static` helper instead of commenting blocks inline.
- **Function signatures & parameter lists**:
  - Always place output parameters (`*out*`) **last** in the parameter list, and
    reserve the `out` / `out_*` prefix strictly for actual output parameters
    (use `cand_*`, `res_*`, or `dst_*` for read-only inputs representing a
    candidate or resulting buffer/polygon).
  - When a function produces **3 or more outputs**, write them into a single
    output struct pointer (`struct <name> *out`) rather than flat `*out_*`
    parameters.
  - When sibling internal helpers repeatedly pass **4 or more shared
    parameters**, bundle them into a context struct (`struct <comp>_ctx`).
- **Shared math & predicates**: Extract raw inline geometry or math primitives
  (ray crossings, segment intersections, normalization frames, midpoints, arc
  step counts) into a module-shared `<mod>/util.{h,c}` on the **second** call
  site rather than duplicating them across sibling `.c` files. Give complex
  intermediate terms descriptive local names instead of nesting dense formulas.
- **Justify recovery & spatial-index machinery**: Document the measured win or
  exact failure mode (with a targeted regression test) for every non-trivial
  fast-path, fallback recovery pass, or spatial index; avoid speculative
  complexity without a verified payoff.
- **Comments on non-trivial math, formulas & tables**: Explain the *why*,
  geometric invariants, coordinate/winding conventions, numerical tolerances,
  units (e.g., bytes/px vs. bits/px), anchor/reference values on empirical
  curves, baked lookup tables, and sentinel offsets (e.g., `+ 1U` reserving `0`
  as nil) in any C or GLSL code—do not narrate obvious line-by-line code. When a
  matching visual guide exists in [`algos/`](../algos/index.html), reference the
  relevant page and section directly in the file or algorithm block comment
  (e.g., `See algos/polygons.html (Eberly Hole Bridging)`).
- **Cite source papers & specifications**: Whenever C code, a GLSL shader, or an
  `algos/*.html` page implements a published algorithm or technical standard
  (e.g., Martínez–Rueda–Feito, Hobby / Halperin–Packer ISR, Eberly, Tevs et al.,
  Jimenez IGN, Bavoil et al. HBAO, Porter–Duff, IEC 61966-2-1, OpenGL 4.5), cite
  the author(s), paper/spec title (or topic), and year in the algorithm block
  comment and list full bibliographic citations in `<section id="references">` of
  the corresponding `algos/*.html` guide.

## Language, Memory, & Error Idioms

- **Modern C23 keywords**:
  - Use `constexpr` for all compile-time constants (`constexpr size_t cap = 64;`)
    instead of anonymous `enum`s or `#define` numeric macros. Reserve `enum`
    strictly for actual enumerations of distinct variants with a fixed
    underlying type. Because C23 `constexpr` forbids non-null pointer
    initializers, use `static const` for vtables, codec descriptors, and
    tables holding function pointers or non-null addresses.
  - Use `nullptr` for null pointers.
  - Use unnamed parameters in function definitions when a parameter is unused
    (`void chrome_log_msg(enum status_type type, const char *msg, size_t)`).
  - Use `auto` for iterator loops
    (`for (auto ev = ev_next_key(nullptr); ev; ev = ev_next_key(ev))`).
  - Specify fixed enum widths (`enum status_type : uint8_t`) and verify binary
    layouts with `static_assert(sizeof(...) == ...)`. Type struct fields,
    parameters, and locals with the `enum` itself—including bitmask flag enums
    (e.g. `enum ev_mods`, `enum ui_panel_edge`, `enum token_flags`)—rather than
    the raw underlying integer type (`uint8_t`), so valid values are
    self-documenting (avoid `switch` on bitmask enums). Use fixed-width `enum`s
    for finite internal domains (contexts, modes, slots) rather than strings;
    convert to/from `struct str` only at serialization, CLI, or script
    boundaries.
  - Rely on built-in C23 `bool`/`true`/`false`, `static_assert`, `alignas`,
    `<stdbit.h>`, and `<stdckdint.h>` (`ckd_add`, `ckd_sub`, `ckd_mul`).
- **Nested anonymous `struct`s for coupled or symmetric state**: Group related
  fields into nested anonymous structs whenever fields share a repeated prefix,
  suffix, or infix—including symmetric pairs or 2D matrices (`start_*`/`end_*`,
  `*_l`/`*_r`, `in_*`/`out_*`), not just top-level singletons:
  ```c
  struct { uint16_t x, y, h; } shelf;
  struct { double l, r; } off;
  struct {
      struct pt p;
      struct { struct pt p; double used, budget; float v, edge; } l, r;
  } start, end;
  ```
  Declaring symmetric members in the same anonymous `struct` gives them the
  exact same type, letting helpers unify branches with `auto`
  (`auto e = is_end ? &seg->end : &seg->start;`), keeping names short, enabling
  single-expression resets (`shelf = {0}`), and clarifying invariants. Re-group
  promptly when incremental bug fixes cause flat prefixed/suffixed fields to
  accumulate, and pass the struct (or sub-struct) to internal helpers rather
  than unpacking 6+ fields across flat parameters.
- **Size variables, not types (`sizeof(var)` / `sizeof(*ptr)`)**: Prefer
  `sizeof(var)` or `sizeof(*ptr)` over `sizeof(type)` whenever a variable or
  pointer is in scope so type changes cannot silently desync buffer sizes,
  `memcpy` lengths, or offsets (reserve `sizeof(type)` for `static_assert` and
  contexts without a matching variable).
- **Zeroed memory & intrusive containers**:
  - Allocate exclusively through `mem_alloc*`, `mem_array_alloc*`, and
    `mem_struct_alloc*` (`src/common.h`), which zero-initialize both fresh and
    newly grown memory.
  - Intrusive FAM containers (`hset`) store metadata and `vals[]` in a single
    allocation via flexible array members (`mem_struct_alloc_t`). `nullptr` is a
    valid empty container; mutating operations return the (potentially
    reallocated) pointer: `set = hset_put(set, id);`.
- **Bounded string operations**: Avoid unbounded C string functions (`strlen`,
  `strcpy`, `strcat`, `sprintf`). Always use bounded counterparts (`strnlen`,
  `memcpy` with checked lengths, `snprintf`, `strncmp`) to prevent overreads and
  buffer overflows.
- **Type-safe macros & X-headers**:
  - Wrap multi-statement expression macros in GNU statement expressions
    `({ ... })`, bind arguments once to `typeof(...)` locals to prevent double
    evaluation, and enforce type equality with `_Generic` where needed.
  - Wrap statement-only macros in `do { ... } while (false)`.
  - Never pass a macro parameter name as the tag to `locus_unique(...)`—argument
    substitution runs before `##` token pasting, breaking expressions like
    `&p->mu`. Use a distinct literal tag (e.g., `locus_unique(mu_guard)` with
    parameter `lock`).
  - Implement value-typed generic containers with parameterized include headers
    (`utils/avlx.h`) that `#undef` all parameters at EOF.
- **Concurrency boundary (`common`, `utils`, `engine`, `assets` only)**: Keep
  all higher modules (`geom`, `map`, `io`, `session`, `ui`, `chrome`, `panels`,
  `editor`, `locus`) strictly single-threaded—do not include `<stdatomic.h>` /
  `<pthread.h>` or use `locus_atomic`, `atomic_*`, `pthread_*`, or
  `thread_local` outside `common`, `utils`, `engine`, and `assets` without an
  explicit architectural justification (enforced mechanically by
  `no_concurrency` in `scripts/check-style.py`; within allowed modules, use
  `locus_atomic` from `src/common.h` rather than raw `_Atomic`).
- **Scoped mutex blocks (`mutex_guard`)**: Always delineate mutex critical
  sections in their own explicit `{ ... }` block using a `locus_cleanup`
  unlock guard (e.g., `mutex_guard(&p->mu);` in `src/engine/threads.c`) rather
  than manual `pthread_mutex_lock` / `pthread_mutex_unlock` pairs. This keeps
  locked regions visually obvious and guarantees unlock on `break`, `continue`,
  or early `return`.
- **Conditional compilation (`#ifdef`)**: Do not scatter `#ifdef` blocks inside
  function bodies. Isolate platform/toolchain-specific code into dedicated
  helper functions defined under a single top-level `#ifdef` / `#else` /
  `#endif` pair (with no-op/default stubs in `#else`) so call sites stay
  unconditional C (see `test_afl_*` in [`test/fuzz.c`](../test/fuzz.c)).
- **Compiler attributes & builtins (no raw `__` in module code)**:
  - **Rule**: C23 `[[...]]` attributes (standard `[[nodiscard]]`, `[[noreturn]]`,
    `[[fallthrough]]`, `[[maybe_unused]]` and `[[gnu::...]]` such as
    `[[gnu::packed]]`, `[[gnu::aligned(n)]]`, `[[gnu::format(printf, ...)]]`,
    `[[gnu::always_inline]]`, `[[gnu::malloc]]`, `[[gnu::malloc(dealloc, idx)]]`,
    `[[gnu::alloc_size(...)]]`, `[[gnu::cleanup(fn)]]`, `[[gnu::destructor]]`) and `alignas(n)` are
    clean on their own and **exempt** from wrapping—use them directly
    (e.g., `[[gnu::destructor]]` on `str_f64_fini_locale()` in `src/utils/str_f64.c`
    to tear down lazy module-static allocations cleanly for `make valgrind`).
    Never scatter raw `__attribute__((...))`, `__builtin_*`, or compiler
    `#pragma`s (other than `#pragma once`) across module code; wrap those in a
    `locus_*` macro in `src/common.h` (or a typed `inline` wrapper such as
    `u64_clz()` in `utils/bits.h`).
  - Existing wrappers in `src/common.h`: `locus_atomic`, `locus_alloc(free_fn)`
    (shorthand for `[[nodiscard, gnu::malloc(free_fn, 1)]]`), `locus_cleanup(fn)`
    (shorthand for `[[gnu::cleanup(fn)]]`), and `likely()` /
    `unlikely()` (`locus_unused`, `locus_packed`, `locus_aligned`, `locus_printf`,
    and `locus_always_inline` are retired).
  - Apply `[[nodiscard]]` on reallocating value-pointer containers (`hset_put`)
    and constructors/allocators; apply `[[gnu::malloc]]`
    on `inline` allocators and `locus_alloc(dealloc)` on out-of-line
    heap allocators. Use `locus_cleanup(fn)` where it cleanly simplifies
    local scope cleanup.
- **Embedded assets (`#embed`)**: Embed raw assets directly as `static constexpr
  uint8_t` arrays via C23 `#embed "res/..."` (`--embed-dir=.` in `Makefile`),
  using `sizeof(...)` for length so `-MMD` tracks asset dependencies automatically.
- **No escaping nested functions (`-Wtrampolines`)**: Non-escaping local nested
  helpers are allowed where clear, but never take the address of a nested
  function (use `static` functions + explicit `void *ctx` / `qsort_r` for thread
  entrypoints and callbacks).
- **No padded structs in `hash_value()`**: Never pass a `struct` containing
  internal alignment padding (e.g., `{ uint32_t; double; }`) to `hash_value()`—
  hash scalar or zero-padded fields individually to avoid Valgrind
  uninitialized-read hazards and spurious cache misses.
- **Error handling**:
  - **Programmer invariants**: Fail loudly with `assert(...)` (and `assert(false)`
    on unreachable branches). Do not paper over impossible, uninitialized, or
    use-after-free/double-close states with silent `if (!ptr) return;` guards;
    only accept `nullptr` where it is explicitly part of the type's contract
    (e.g., empty `hset` or `*_free(nullptr)`).
  - **Unrecoverable OS/GPU/resource errors**: `fail` / `failf` / `fail_errno` /
    `fail_posix` (`utils/err.h`), which log `<file>:<line>: <err> ...` to
    `stderr` and `abort()`.
  - **Expected runtime outcomes**: Return `bool`, `nullptr`, `-1` fd, or a small
    value struct (`struct htable_ret { bool ok; uint64_t value; }`). Use reverse
    `goto fail_*` labels for multi-step resource initialization cleanup.

## GLSL Shader Style (`res/shaders/*`)

Use [`res/shaders/quad_prim.frag`](../res/shaders/quad_prim.frag) as the
canonical commenting and structure reference for every new or edited shader:

- **Version & naming**: Target `#version 450 core` (validated via `make shaders`).
  Use `snake_case` everywhere (`vs_*` vertex inputs, `v_*` varyings, `u_*`
  uniforms, `fs_*` fragment outputs) and 4-space indentation matching C.
- **No magic numbers for ABI contracts**: Declare named `const uint` / `const int`
  constants for every discriminant, pass mode, enum value, or flag bit (e.g.,
  `quad_kind_rect`, `cap_round`, `pass_local`, `wall_flag_inf`) and comment which
  C enum/file they match.
- **Cross-tile determinism & `precise` qualifier**: Never qualify a GLSL
  function return type with `precise` (Mesa rejects it); qualify local
  intermediates inside the function body instead (`precise float gx = ...;`).
  Use `precise` intermediates for noise hashes (`ign()`) and dyadic pixel-step
  world coordinates (`precise vec2 px_world = u_world_rect.zw / u_light_vp;`)
  whenever single-tile and multi-tile passes must evaluate identically across
  driver async uniform-inlining variants.
- **File header, section banners & unit tags**:
  - Open each shader with a header comment stating its pass role, coordinate
    spaces, color/radiance space (`[linear premul]`, `[linear HDR]`), `algos/`
    cross-reference, and source paper/spec citations.
  - Organize non-trivial shaders into 80-column dashed section banners
    (`// ---...`) summarizing the packed inputs/outputs for each logical stage.
  - Annotate **every** uniform, SSBO/buffer field, `in`/`out` varying, and
    non-obvious local variable with consistent unit tags:
    - `[world]` — Y-down world units (usually relative to `world_area` origin)
    - `[px]` — pass-relative physical pixels (`[0, u_viewport]`, top-down)
    - `[px, rel center]` — pixel vector relative to shape center `(0, 0)`
    - `[px, signed]` — signed pixel distance (`< 0` inside, `> 0` outside)
    - `[NDC]` — OpenGL clip coordinates (`[-1, +1]`, bottom-up)
    - `[0..1]` / `[-1..+1]` — normalized scalar or symmetric coordinate
    - `[uv]` — texture coordinates; `[rad]` — angle in radians
    - `[linear premul]` / `[linear HDR]` — linear premultiplied or unclamped HDR radiance
- **Guide the reader through the math**:
  - Every non-trivial helper function must have a short block comment stating
    what geometric or physical quantity it computes, its parameter/return units,
    edge/bias invariants, and source paper citation where applicable.
  - Break dense formulas into short, named intermediate variables (`proj`,
    `closest`, `dist_to_edge`, `x_hit`, `z_ray`, `dz_pen`) and small focused
    helpers (`sd_box`, `coverage_aa`, `clip_wall_local`, `leap_mip_cell`)—GLSL
    compilers fold locals into SSA registers at zero runtime cost.
  - Inside multi-step math (coordinate-frame transforms, slab clipping,
    emitter projection, DDA/mip stepping, occlusion ramps, tone curves), add a
    1-line comment before each conceptual step explaining *what* the math is
    doing and *why* any bias/clamp/early-out is required.
- **GLSL 4.50 UB & NaN safety**: Ensure every `smoothstep(e0, e1, x)` strictly
  satisfies `e0 < e1` (invert as `1.0 - smoothstep(lo, hi, x)` and guard
  unbounded `x ± eps` intervals against float32 ULP collapse), guard 2-arg
  `atan(y, x)` against `(0.0, 0.0)`, guard `mod`/`floor` against `isinf(...)`,
  and write float UV bounds checks in NaN-safe form
  (`!(all(greaterThanEqual(...)) && all(lessThanEqual(...)))`). Version,
  interface naming/docs, `#define`, magic ABI `uint` literals, reversed
  `smoothstep`, unguarded `atan(y, x)`, and NaN-unsafe float UV bounds are
  enforced mechanically by [`scripts/check-style.py`](../scripts/check-style.py).

## Makefile Style

- Separate logical sections (`config`, `top`, `shaders`, `icons`, `cmds`, `locus`, `test`,
  `valgrind`, `san`, `fuzz`, `afl`, `analyze & check`) with 80-column `# ---...`
  headers.
- Append flag variables (`WARN_CFLAGS`, `BASE_CFLAGS`, `CFLAGS`, `SAN_CFLAGS`,
  `VALGRIND_FLAGS`) incrementally (`VAR := $(VAR) -Wfoo`) with **one option per
  line** for readability and clean diffs.
- Keep recipes quiet (`@`) and print uniform colored step tags:
  `@echo -e "\e[32m[build]\e[0m $@"`.
- Generate header dependencies via `-MMD -MP` and `-include $(wildcard $(PREFIX)/obj/*.d)`.

## Python Script Style (`scripts/*.py`)

Repository automation scripts (`scripts/*.py`) follow the same structural rigor
as Locus's C code—self-contained, strictly typed, cleanly decomposed, and loud
on invalid inputs.

- **Runtime & dependencies**: Target **Python 3.14+**, **stdlib only** (zero
  third-party `pip` dependencies; invoke external tools such as `git`,
  `rsvg-convert`, or `magick` explicitly via `subprocess.run`). Start every
  script with `#!/usr/bin/env python3` and a concise module docstring (purpose
  and `Usage:`). Python 3.14 evaluates annotations lazily by default (PEP 649),
  so do not add `from __future__ import annotations`.
- **File structure & section banners**:
  - Group imports in alphabetical stdlib order; no unused imports.
  - Organize each script top-to-bottom: constants & compiled regexes →
    `@dataclass` types → pure helpers → domain phases (discovery, parsing,
    processing, rendering/emission) → CLI `main()`.
  - Separate logical sections with 80-column dashed banners matching C and
    `Makefile`:
    ```python
    # -----------------------------------------------------------------------------
    # section_name
    # -----------------------------------------------------------------------------
    ```
- **Naming & typing**:
  - Use `snake_case` for functions, methods, and variables, `PascalCase` for
    classes/dataclasses, `UPPER_SNAKE_CASE` for module-level constants and
    compiled `re.Pattern` objects, and a leading `_` for script-internal helpers.
  - Annotate **every** function parameter, return type, and non-trivial
    collection using modern built-in syntax (`list[T]`, `dict[K, V]`,
    `tuple[...]`, `T | None`; never legacy `typing.List`/`Optional`). Avoid bare
    `dict` or `list` annotations (`dict[str, object]`).
  - Model structured specs, keys, and multi-field records with
    `@dataclass(frozen=True, slots=True)` (and `@dataclass(slots=True)` for
    mutable context/accumulator structs) instead of untyped nested dicts or
    4+ element anonymous tuples.
  - Use immutable `frozenset` and `tuple` for module-level lookup tables and
    constant collections. Precompile module-level `re.Pattern` constants instead
    of passing pattern strings inside loops.
- **Formatting, control flow, & decomposition**:
  - 4-space indentation, no tabs, target ~100 columns.
  - Target focused functions **`<= ~60` lines** and nesting **`<= 3` levels**;
    invert guards for flat early `return` / `continue`. Extract HTML/C template
    constants, per-phase renderers, and multi-step helpers so `main()` stays a
    concise CLI coordinator, and break monolithic `if`/`elif` dispatch blobs
    into small named rule helpers.
  - **Document constants, functions, & complex regexes**: Comment every
    top-level constant, allowlist, regex, and lookup table with what it
    represents and which rule/stage consumes it. Give every top-level function
    a concise docstring explaining its purpose, invariants, and heuristics.
    Write multi-branch regexes with `re.VERBOSE` and an inline comment on each
    branch.
  - Bundle **4+ shared sibling parameters** (especially mutable registries or
    per-file state) into a `@dataclass(slots=True)` context object.
  - Prefer `pathlib.Path` over `os.path.*` string manipulation.
- **I/O, subprocesses, & error handling**:
  - Pass explicit `encoding="utf-8"` on every text read/write.
  - Write persistent generated files and cache stamps **atomically** (write to
    a sibling temporary file, then `os.replace()`).
  - Never call `subprocess.run(..., shell=True)`. Pass explicit argv lists and
    report contextual errors containing the failing command/target and stderr.
  - Use one consistent CLI error path per script—either a typed
    `die(msg: str, code: int = 1) -> NoReturn` helper or a module exception
    caught cleanly in `main()`—never mix `sys.exit(...)`, `die(...)`, and raw
    `RuntimeError` tracebacks for expected user/tool errors.
  - Expose `def main() -> int:` returning explicit exit codes (`0` success, `1`
    check/runtime failure, `2` usage/invalid arguments) and invoke it via:
    ```python
    if __name__ == "__main__":
        raise SystemExit(main())
    ```
  - Validate CLI arguments, git refs, external tools, and manifest fields
    upfront (`math.isfinite()` on CLI floats, reject directory outputs via
    `output.is_dir()` before work, guard `Path.relative_to(ROOT)` with
    `is_relative_to(ROOT)` for external paths, and check `isinstance(data, dict)`
    on parsed JSON); fail loudly instead of silently returning empty results.
    For long-running child subprocesses, launch in a new session
    (`start_new_session=True`) and forward `SIGINT`/`SIGTERM` cleanly to the
    child process group without recording clean aborts as failures.

---

## Planned C23/C2y & GCC Additions

Remaining compiler/library idioms slated for future stages:

### 1. C2y `defer`
Pair `defer` (once stabilized in GCC) with `render_layer_push()` /
`render_layer_pop()` and multi-step resource cleanup.

### 2. Constructor Hooks (`[[gnu::constructor]]`)
- **`[[gnu::constructor]]`**: Self-register UX views, editor tools, or asset
  importers into a table at startup instead of maintaining central registration
  lists.
