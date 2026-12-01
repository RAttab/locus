# Testing Guidelines

Tests compile as **one unity test executable per module**: a top-level runner
`test/<mod>_test.c` centralizes `#include`s and `main()` registration for all
component suites in `test/<mod>/<comp>_test.c`, producing standalone executables
in `build/test/<mod>` (or `build/san/test/<mod>` under sanitizers) linked against
`test.o` ([`test/test.c`](test.c)) and `liblocus.a`.

## Core Principles

### 1. Strict Isolation & Determinism
- Every module test binary runs in its own process; every `<comp>_*` case
  registered in `test_main()` owns its full setup and teardown. Never share
  mutable global state across cases; execution order or filtered subsets must
  not matter.
- **Deterministic by default**: Use fixed inputs, fixed seeds (`make_rng(0)`),
  and in-memory backends (`save_mem_alloc()`) rather than wall-clock timing or
  `$HOME` state. Isolate any filesystem test (`utils/fs.h`, `save_file.c`) in a
  unique temporary path and clean it up on exit.
- **Fuzzing exception**: Only dedicated fuzz tests may use non-deterministic
  inputs, and they **must** print the exact seed / reproducer input on failure.

### 2. Silent on Pass, Verbose on Failure
- Passing test runs must produce **zero output** on `stdout` and `stderr`.
- `test_main()` automatically captures each case's `stderr` into an in-memory
  fd (`memfd_create`) while routing harness failure diagnostics directly to the
  real `stderr`:
  - **On pass**: captured `stderr` is discarded silently, so negative tests
    that trigger expected `errf(...)` diagnostics need no manual suppression.
  - **On failure**: captured `stderr` is dumped under `  [stderr] (<N> bytes):`
    alongside the assertion diagnostics.
- Tests verifying logged diagnostics can inspect or reset the active capture
  buffer via `test_stderr_read(dst, cap)` (flushes `stderr`, copies up to
  `cap - 1` NUL-terminated bytes, returns total captured bytes) and
  `test_stderr_clear()`.
- When a failure occurs, output as much diagnostic detail as possible (file and
  line, input parameters, expected vs. actual values, internal container/buffer
  state, and seed) so bugs can be diagnosed directly from failure output.

### 3. Minimize Boilerplate with `test/test.h` & `check_*` Helpers
- Use non-aborting `expect*` assertions so a failing run reports the full
  spectrum of failures in one pass, and `require*` early-return guards when a
  precondition failure makes continuing unsafe (e.g., null allocation):
  - Boolean & failure: `expect`, `expect_f`, `expect_fail`, `require`, `require_f`.
  - Comparisons: `expect_eq`, `expect_ne`, `expect_lt`, `expect_le`, `expect_gt`,
    `expect_ge`, `expect_near`, plus `_f` variants for formatted failure notes.
  - Pointers, strings, & memory: `expect_null`, `expect_not_null`,
    `require_not_null`, `expect_str_eq` / `expect_str_eq_f`, `expect_mem_eq` /
    `expect_mem_eq_f`.
  - Filesystem fixtures: `struct test_tmp_dir` via `test_tmp_dir_open(tmpl)` /
    `test_tmp_dir_close(&dir)` (`locus_cleanup(test_tmp_dir_close)`-ready
    and `{0}`-safe) and `test_write_file(loc, path, data, len)`.
- Do not repeat multi-line setup/act/assert sequences for every test case.
- Write small parameterized `<comp>_check_<behavior>(inputs..., expected...)`
  helpers (see `ring_check_save_run()` in
  [`utils/ring_test.c`](utils/ring_test.c)) and invoke them across normal,
  boundary, empty, wrap-around, and growth cases from `<comp>_*` cases.
- Preserve caller `file:line` and loop context via `test_scope(fmt, ...)` blocks
  or `struct test_loc` / `test_loc_here()` with `test_scope_push()` /
  `test_scope_pop()`. Do not `break`, `goto`, `return`, or call `require*` out
  of a `test_scope(...)` block (that skips its automatic pop); use
  `test_scope_push()` / `test_scope_pop()` or an exit flag instead.

### 4. Every Test Must Be Able to Fail — Verify by Code Mutation
- Every test **must** enforce concrete postconditions and exit non-zero on
  regression.
- **Mandatory mutation check in the development loop**: Whenever adding or
  modifying tests for a commit, temporarily mutate the implementation under test
  (e.g., introduce an off-by-one, invert a branch, skip a state update), run the
  suite to confirm the test catches it and prints useful failure diagnostics,
  and then revert the mutation.

### 5. Zero Leaks & Undefined Behavior
- Free every allocation inside each test case.
- Every module binary must pass `make valgrind-<mod>` cleanly (`--leak-check=full
  --track-origins=yes --error-exitcode=1`).

### 6. Design & Refactor for Testability
- Design production code to be testable in isolation where possible (explicit
  state, injectable inputs/paths/streams, pure logic decoupled from GPU/window
  side effects).
- If testing a target would force a test to violate any principle above
  (shared globals, `$HOME` mutation, wall-clock nondeterminism, unavoidable
  stdout/stderr noise), refactor the production code to make it testable rather
  than compromising the test.

## Test File Structure

- **Top-level unity runner (`test/<mod>_test.c`)**:
  - Centralizes all `#include`s (`"test.h"`, `"<mod>/*.h"`, system headers) and
    `#include`s each `"<mod>/<comp>_test.c"` in alphabetical order.
  - Defines any helpers shared across multiple component suites (e.g.,
    `utils_join_path` in [`utils_test.c`](utils_test.c)).
  - Registers every component suite with `test_suite(<comp>)` inside
    `static const struct test_suite suites[]` in `main()`.
- **Component suite (`test/<mod>/<comp>_test.c`)**:
  - Contains no `#include`s (except parameterized X-test headers such as
    [`vecx_test.h`](utils/vecx_test.h)) and no `main()`.
  - Namespaces every test case function, `static` helper, helper
    `struct`/`enum`/`constexpr`, and file-local `#define` by `<comp>_*` (avoiding
    collisions with production `<comp>_*` symbols and keeping `-k <comp>`
    filtering ergonomic).
  - Targets a single function of `<comp>` per `<comp>_*` case where practical;
    keep multi-call behavioral tests only where cross-function invariants
    matter.
  - Exports its case list in `static const struct test_case <comp>_tests[]` at
    the bottom of the file (before any EOF `#undef`s).
  - `#undef`s all file-local `#define` macros at EOF.

```c
/* test/utils/foo_test.c
   Author, Date
   FreeBSD-style copyright and disclaimer apply
*/

#define foo_test_val(x) ((x) + 1)

static void foo_check_op_case(struct test_loc loc, uint64_t in, uint64_t exp)
{
    test_scope_push(loc, "in=%lu", in);
    struct foo f = foo_make(in);
    expect_eq(foo_eval(&f), exp);
    foo_free(&f);
    test_scope_pop();
}

static void foo_op_cases(void)
{
    foo_check_op_case(test_loc_here(), 0, foo_test_val(0));
    foo_check_op_case(test_loc_here(), 1, 42);
    foo_check_op_case(test_loc_here(), UINT64_MAX, 99);
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case foo_tests[] = {
    test_case(foo_op_cases),
};

#undef foo_test_val
```

And in `test/<mod>_test.c`:

```c
#include "utils/foo_test.c"

int main(int argc, char **argv)
{
    static const struct test_suite suites[] = {
        test_suite(foo),
    };

    return test_main(argc, argv, suites, array_len(suites));
}
```

## Running, Filtering, & Registering Suites

- Run a module binary: `make test-<mod>` (e.g., `make test-utils`).
- Run under ASan + UBSan: `make san` or `make san-<mod>` (e.g., `make san-utils`).
- Run under Valgrind: `make valgrind-<mod>` (e.g., `make valgrind-utils`).
- Filter cases within a module binary via `TEST_ARGS` or direct binary flags:
  - `-l` / `--list`: Print matching case names and exit `0` (e.g., `make TEST_ARGS="-l" test-utils`).
  - `-s <name>` / `--suite <name>`: Run cases in the suite matching `<name>` exactly (repeatable).
  - `-k <pattern>` (or positional `<pattern>`): Run cases whose name contains `<pattern>`.
  - `-x <name>` / `--exact <name>`: Run cases matching `<name>` exactly.
  - Examples: `make TEST_ARGS="-s htable" test-utils`, `make TEST_ARGS="-s str -k parse" test-utils`, or `make TEST_ARGS="-x rng_dist_uni" san-utils`.
  - Unmatched filters exit `2` with an error message on `stderr`.
- Run specific modules: `make TEST="utils" test`, `make TEST="utils" san`, or `make TEST="utils" valgrind`.
- Run static analyzer: `make analyze` (`gcc -fanalyzer -fsyntax-only` across `src/`, `test/test.c`, and `test/*_test.c`).
- Run full pre-review gate: `make check` (`all`, `san`, `valgrind`, `analyze`).
- When adding a component suite `test/<mod>/<comp>_test.c`, `#include` it and
  register its `<comp>_*` cases in `test/<mod>_test.c`. When adding a new
  top-level `test/<mod>_test.c`, append `<mod>` to `TEST ?=` in
  [`Makefile`](../Makefile).
