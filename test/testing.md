# Testing Guidelines

Tests live in `test/<suite>_test.c`, include [`test/test.h`](test.h), and
compile into standalone executables in `build/test/<suite>` (or
`build/san/test/<suite>` under sanitizers) linked against `test.o`
([`test/test.c`](test.c)) and `liblocus.a`.

## Core Principles

### 1. Strict Isolation & Determinism
- Every test binary runs in its own process; every `check_*` case registered in
  `test_main()` owns its full setup and teardown. Never share mutable global
  state across cases; execution order or filtered subsets must not matter.
- **Deterministic by default**: Use fixed inputs, fixed seeds (`rng_make(0)`),
  and in-memory backends (`save_mem_new()`) rather than wall-clock timing or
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
- Do not repeat multi-line setup/act/assert sequences for every test case.
- Write small parameterized `check_<behavior>(inputs..., expected...)` helpers
  (see `check_save_run()` in [`ring_test.c`](ring_test.c)) and invoke them
  across normal, boundary, empty, wrap-around, and growth cases from `check_*`
  cases.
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
- Free every allocation inside each `check_*` function.
- Every suite must pass `make valgrind-<suite>` cleanly (`--leak-check=full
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

```c
/* foo_test.c
   Author, Date
   FreeBSD-style copyright and disclaimer apply
*/

#include "test.h"
#include "utils/foo.h"

static void check_op_case(struct test_loc loc, uint64_t in, uint64_t exp)
{
    test_scope_push(loc, "in=%lu", in);
    struct foo f = foo_make(in);
    expect_eq(foo_eval(&f), exp);
    foo_free(&f);
    test_scope_pop();
}

static void check_op(void)
{
    check_op_case(test_loc_here(), 0, 0);
    check_op_case(test_loc_here(), 1, 42);
    check_op_case(test_loc_here(), UINT64_MAX, 99);
}

int main(int argc, char **argv)
{
    static const struct test_case tests[] = {
        test_case(check_op),
    };

    return test_main(argc, argv, tests, array_len(tests));
}
```

## Running, Filtering, & Registering Suites

- Run a single suite: `make test-<suite>` (e.g., `make test-ring`).
- Run under ASan + UBSan: `make san` or `make san-<suite>` (e.g., `make san-ring`).
- Run under Valgrind: `make valgrind-<suite>` (e.g., `make valgrind-ring`).
- Filter cases within a suite via `TEST_ARGS` or direct binary flags:
  - `-l` / `--list`: Print matching case names and exit `0`.
  - `-k <pattern>` (or positional `<pattern>`): Run cases whose name contains `<pattern>`.
  - `-x <name>` / `--exact <name>`: Run cases matching `<name>` exactly.
  - Example: `make TEST_ARGS="-k check_basics" test-ring` or `make TEST_ARGS="-x check_uni" san-rng`.
  - Unmatched filters exit `2` with an error message on `stderr`.
- Run multiple suites: `make TEST="ring rng" test`, `make TEST="ring rng" san`, or `make TEST="ring rng" valgrind`.
- Run static analyzer: `make analyze` (`gcc -fanalyzer -fsyntax-only` across `src/`, `test/test.c`, and `test/*_test.c`).
- Run full pre-review gate: `make check` (`all`, `san`, `valgrind`, `analyze`).
- When adding a new silent `test/<suite>_test.c`, append `<suite>` to `TEST ?=`
  in [`Makefile`](../Makefile) so default `make test`, `make san`, and `make valgrind` run it.
