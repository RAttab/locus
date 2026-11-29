# C & Make Style Guide

Locus targets **Linux (`_GNU_SOURCE`) on x86-64** compiled exclusively with
**GCC** using the latest GNU C standard (`-std=gnu2x` / `-std=gnu23` / `-std=gnu2y`).
Cross-compiler or legacy C portability shims are non-goals; lean into modern C
and GNU extensions where they reduce boilerplate or catch bugs.

## File Structure & Unity Builds

- **Header banner**: Every `.h`, `.c`, `.S`, and `Makefile` starts with the
  4-line author + FreeBSD attribution comment.
- **Include guards**: Always `#pragma once`. Never `#ifndef` guards.
- **Section dividers**: Group related declarations/definitions under 80-column
  dashed banners:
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
  - **`<mod>/types.h` for cycle breaking**: Modules provide `src/<mod>/types.h`
    (still present in `engine/types.h`, `ui/types.h`, and `ux/types.h`) for
    foundational types, enums, and forward declarations. `src/<mod>.h` includes
    `<mod>/types.h` first, and other modules may `#include "<mod>/types.h"`
    directly to avoid cyclic umbrella-header dependencies.
  - **Current exception**: `src/utils/` currently lacks a `src/utils.h` umbrella
    header and manages `#include "common.h"` / `#include "utils/*.h"` per file
    (tracked in [`todo.md`](todo.md) to unify under a top-level `src/utils.h`
    included everywhere).
- **Internal linkage**: Because submodules share a translation unit, keep
  module-private helpers and state `static`. For C99/C23 `inline` functions in
  headers, emit the external definition once in the `.c` unit (`extern void
  mem_free(void *);` in `src/common.c`).

## Naming

Everything uses **`snake_case`**—types, functions, variables, macros, and enum
constants (reserve `UPPER_SNAKE_CASE` only for assembly/preprocessor build
injections like `DB_RES` and `LOCUS_BUILD_PREFIX`).

| Construct | Convention | Examples |
| :--- | :--- | :--- |
| Types | `struct <mod>_<name>` or terse domain noun | `struct ui_button`, `struct htable`, `struct coord` |
| Scalar aliases | `typedef <underlying> <name>` | `unit`, `sys_ts`, `hash_val`, `render_layer` |
| Functions | `<type>_<verb>` or `<mod>_<noun>_<verb>` | `htable_put()`, `ui_panel_render()`, `render_rect_fill()` |
| Value constructors | `make_<type>(...)` | `make_pos()`, `make_rect()`, `make_rgba()`, `make_coord()` |
| Zero / empty sentinels | `<type>_nil()` / `<type>_is_nil()` | `rect_nil()`, `rgba_is_nil()`, `coord_is_nil()` |
| Lifecycle pairs | `_new`/`_free`, `_init`/`_close` or `_free`, `_alloc`/`_free`, `_reserve`/`_free` | `ui_tree_new()` / `ui_tree_free()`, `engine_init()` / `engine_close()` |
| Enums | Fixed underlying type; `0` is `<stem>_nil`, count is `<stem>_len` | `enum ux_view : uint8_t { ux_view_nil = 0, ..., ux_view_len };` |
| Projectionclip variants | `_a` suffix takes explicit clip/projection `struct rect area` | `render_line()` vs. `render_line_a()` |
| Styled constructors | `_s` suffix takes explicit style override | `ui_button_new()` vs. `ui_button_new_s()` |

## Formatting

- **Indentation & width**: 4 spaces, no tabs in C files (tabs only in `Makefile`
  recipes and `.S` assembly). Target ~80 columns.
- **Pointers**: Bind `*` to the variable name (`struct save *save`), or after a
  space in unnamed parameter prototypes (`void save_mem_free(struct save *);`).
- **Braces**:
  - **Functions, `struct`, `union`, `enum`, and `switch`**: Opening `{` on its
    own line (except trivial one-liners like `inline void mem_free(void *p) { free(p); }`).
  - **Control flow (`if`, `else`, `for`, `while`, `do`)**: Opening `{` on the
    same line; `else` / `else if` starts on a new line after `}`. Omit braces
    for single-line `if (...) return ...;` / `continue;` / `break;` guards.
  - **`switch` cases**: Wrap every case body in braces on one or more lines:
    ```c
    switch (kind)
    {
    case kind_foo: { do_foo(); break; }
    default: { assert(false); }
    }
    ```

## Language, Memory, & Error Idioms

- **Modern C23 keywords**:
  - Use `constexpr` for compile-time constants (`constexpr size_t cap = 64;`).
  - Use `nullptr` for null pointers (legacy files still contain `NULL`; prefer
    `nullptr` in new/touched code).
  - Use `auto` for iterator loops (`for (auto ev = ev_next_key(nullptr); ev; ev = ev_next_key(ev))`).
  - Specify fixed enum widths (`enum status_type : uint8_t`) and verify binary
    layouts with `static_assert(sizeof(...) == ...)`.
- **Zeroed memory & intrusive containers**:
  - Allocate exclusively through `mem_alloc*`, `mem_array_alloc*`, and
    `mem_struct_alloc*` (`src/common.h`), which zero-initialize both fresh and
    newly grown memory.
  - Dynamic homogeneous containers (`vec*`, `ring*`, `hset`) store `{ len, cap,
    vals[] }` in a single allocation via flexible array members (`mem_struct_alloc_t`).
    `nullptr` is a valid empty container; mutating operations return the
    (potentially reallocated) pointer: `list = vec64_append(list, id);`.
  - Large streaming/arena buffers (`heap`, `save_mem`, `save_file`, `config`
    writer) use page-sized `mmap()` + `mremap(..., MREMAP_MAYMOVE)`.
- **Type-safe macros & X-headers**:
  - Wrap multi-statement expression macros in GNU statement expressions
    `({ ... })`, bind arguments once to `typeof(...)` locals to prevent double
    evaluation, and enforce type equality with `_Generic` (`locus_assert_type_eq`).
  - Wrap statement-only macros in `do { ... } while (false)`.
  - Implement value-typed generic containers with parameterized include headers
    (`utils/vecx.h`, `utils/ringx.h`) that `#undef` all parameters at EOF.
- **Compiler attributes & builtins (no raw `__` in module code)**:
  - **Rule**: Never scatter raw `__attribute__((...))`, `[[gnu::...]]`,
    `__builtin_*`, or compiler `#pragma`s (other than `#pragma once`) across
    module code. Wrap every compiler attribute, directive, or builtin in a
    `locus_*` macro in `src/common.h` (or a typed `inline` wrapper such as
    `u64_clz()` in `utils/bits.h`).
  - Existing wrappers in `src/common.h`: `locus_unused`, `locus_packed`,
    `locus_aligned(n)`, `locus_printf(fmt, args)`, `locus_always_inline`,
    `locus_atomic`, and `likely()` / `unlikely()`.
- **Error handling**:
  - **Programmer invariants**: `assert(...)` (and `assert(false)` on unreachable
    branches).
  - **Unrecoverable OS/GPU/resource errors**: `fail` / `failf` / `fail_errno` /
    `fail_posix` (`utils/err.h`), which log `<file>:<line>: <err> ...` to
    `stderr` and `abort()`.
  - **Expected runtime outcomes**: Return `bool`, `nullptr`, `-1` fd, or a small
    value struct (`struct htable_ret { bool ok; uint64_t value; }`). Use reverse
    `goto fail_*` labels for multi-step resource initialization cleanup.

## Makefile Style

- Separate logical sections (`config`, `top`, `shaders`, `locus`, `test`, `san`,
  `analyze & check`) with 80-column `# ---...` headers.
- Append flag variables (`WARN_CFLAGS`, `BASE_CFLAGS`, `CFLAGS`, `SAN_CFLAGS`,
  `VALGRIND_FLAGS`) incrementally (`VAR := $(VAR) -Wfoo`) with **one option per
  line** for readability and clean diffs.
- Keep recipes quiet (`@`) and print uniform colored step tags:
  `@echo -e "\e[32m[build]\e[0m $@"`.
- Generate header dependencies via `-MMD -MP` and `-include $(wildcard $(PREFIX)/obj/*.d)`.

---

## Suggested Improvements: Modern C23/C2y & GCC Toys

Because Locus targets recent GCC only (GCC 16+ on the current toolchain), the
following features fit the codebase's low-boilerplate philosophy and directly
address bug classes found during the code audit:

### 1. C23 `#embed` for Baked Resources
GCC 15+ supports standard C23 `#embed`. Raw assets (fonts, shaders, TGA
textures) can be embedded directly in C without `src/res.S` `.incbin` macros or
`extern const uint8_t db_*_data[]` / `_len` symbol pairs:
```c
static constexpr uint8_t db_shader_prim_vert[] = {
#embed "../res/shaders/prim.vert"
};
// sizeof(db_shader_prim_vert) is a compile-time constant, and -MMD tracks the file!
```
*(Generated build artifacts like transcoded `.opus` files work via `--embed-dir=$(PREFIX)`).*

### 2. Scope-Bound Cleanup (`locus_cleanup` / C2y `defer`)
Wrap GCC's `cleanup` attribute (or C2y `defer` once stabilized in GCC) in
`src/common.h` to eliminate forgotten `*_free()` calls, `goto fail_*` ladders,
and unbalanced `render_layer_push()` / `render_layer_pop()` pairs:
```c
// src/common.h
#define locus_cleanup(fn) __attribute__((__cleanup__(fn)))

// usage
static inline void cleanup_fd(int *fd) { if (*fd >= 0) close(*fd); }
locus_cleanup(cleanup_fd) int fd = open(path, O_RDONLY);
```
Pairing a scope guard with `render_layer_push()` also guarantees balanced layer
pops on early `return`s in UI widgets.

### 3. Constructor & Destructor Hooks (`locus_ctor` / `locus_dtor`)
Expose `locus_ctor` and `locus_dtor` macros in `src/common.h`:
- **`locus_dtor`**: Automatically tear down lazy module-static allocations
  (e.g., `ui_focus.panels` hash table or FreeType's `ft_library`) at process
  exit so `make valgrind` stays leak-free without threading teardown calls
  through unrelated modules.
- **`locus_ctor`**: Self-register UX views, editor tools, asset importers, and
  unit-test `check_*` functions into a table at startup instead of maintaining
  central registration lists.

### 4. Standard C23 Attributes (`locus_nodiscard`, `locus_fallthrough`, `locus_noreturn`)
Define clean wrappers in `src/common.h` (mapping to `[[nodiscard]]`,
`[[fallthrough]]`, `[[noreturn]]`, and `[[maybe_unused]]` for `locus_unused`):
- **`locus_nodiscard`**: Crucial on reallocating value-pointer containers
  (`vec*_append`, `vec*_grow`, `ring*_push`, `hset_put`) where ignoring the
  return value silently leaks or uses a freed pointer, and on `save_read_magic()`.
- **`locus_fallthrough`**: Drop `-Wno-implicit-fallthrough` from `Makefile` and
  mark intentional fallthroughs (`ux.c:149`) explicitly with `locus_fallthrough;`.
  Enabling `-Wimplicit-fallthrough` catches real bugs like the missing `break`
  in `ui_input.c:285` and `ui_scroll.c:228`.
- **`locus_noreturn`**: Mark `usage()` and `abort()`-wrapping helpers so GCC
  improves control-flow and uninitialized-variable analysis.

### 5. `<stdckdint.h>` & `<stdbit.h>`
- Replace ad-hoc overflow/saturation helpers with C23 `<stdckdint.h>`
  (`ckd_add`, `ckd_sub`, `ckd_mul`), which compile directly to hardware carry/
  overflow flag branches on x86-64.
- Replace `long`-width-sensitive `__builtin_clzl` / `__builtin_ctzl` internals
  inside `utils/bits.h` with type-generic `<stdbit.h>` (`stdc_leading_zeros`,
  `stdc_trailing_zeros`, `stdc_count_ones`, `stdc_bit_ceil`).

### 6. Allocator Ownership Macros (`locus_malloc`)
Define `locus_malloc` and `locus_malloc_free(dealloc, idx)` in `src/common.h`
(wrapping `malloc` and `alloc_size` attributes) and apply them to `mem_alloc*`
and custom constructors (`save_mem_new`, `hset_reserve`, `dir_it`). GCC's
optimizer uses aliasing guarantees on fresh pointers, and `-fanalyzer`
statically flags leaks, double frees, and mismatched deallocators.

### 7. Replace Escaping Nested Functions & Enable `-Wtrampolines`
The codebase currently uses GNU nested functions (`ux.c`, `fonts.c`, `sound.c`,
`threads.c`, `vecx.h`). When a nested function's address is passed to
`pthread_create()` (`threads.c`, `sound.c`) or `qsort()` (`vecx.h`), capturing
any enclosing variable causes GCC to emit an executable-stack trampoline—a
security hazard (NX stack fault) and a dangling-stack-frame bug if the thread
outlives the caller. Add `-Wtrampolines` to `CFLAGS`, keep local helpers
non-escaping, and use `static` functions + `ctx` pointers (or `qsort_r`) for
thread entrypoints and callbacks.
