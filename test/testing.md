# Testing Guidelines

Tests live in `test/<suite>_test.c` and compile into standalone executables in
`build/test/<suite>` (or `build/san/test/<suite>` under sanitizers) linked
against `liblocus.a`.

> **Note**: The test harness is slated for an upgrade to non-aborting assertions
> and single-test CLI targeting (see [`docs/todo.md`](../docs/todo.md)).

## Core Principles

### 1. Strict Isolation & Determinism
- Every test binary runs in its own process; every `check_*` function inside a
  suite owns its full setup and teardown. Never share mutable global state
  across `check_*` calls; execution order must not matter.
- **Deterministic by default**: Use fixed inputs, fixed seeds (`rng_make(0)`),
  and in-memory backends (`save_mem_new()`) rather than wall-clock timing or
  `$HOME` state. Isolate any filesystem test (`utils/fs.h`, `save_file.c`) in a
  unique temporary path and clean it up on exit.
- **Fuzzing exception**: Only dedicated fuzz tests may use non-deterministic
  inputs, and they **must** print the exact seed / reproducer input on failure.

### 2. Silent on Pass, Verbose on Failure
- Passing test runs must produce **zero output** on `stdout` and `stderr`.
- When a failure occurs, output as much diagnostic detail as possible (file and
  line, input parameters, expected vs. actual values, internal container/buffer
  state, and seed) so bugs can be diagnosed directly from failure output.
- *Current exception*: [`rng_test.c`](rng_test.c) prints ASCII histograms for
  manual visual inspection of PRNG distributions (`uni`, `exp`, `norm`). Making
  it silent via automated statistical checks is tracked in
  [`docs/todo.md`](../docs/todo.md).

### 3. Minimize Boilerplate with `check_*` Helpers
- Do not repeat multi-line setup/act/assert sequences for every test case.
- Write small parameterized `check_<behavior>(inputs..., expected...)` helpers
  (see `check_save(init, churn)` in [`ring_test.c`](ring_test.c)) and invoke them
  across normal, boundary, empty, wrap-around, and growth cases from `main()`.
- Preserve caller `__FILE__:__LINE__` context on shared check helpers via macros
  or explicit source-location parameters.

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

#include "utils/foo.h"

static void check_op(uint64_t in, uint64_t exp)
{
    struct foo f = foo_make(in);
    uint64_t got = foo_eval(&f);
    if (got != exp) {
        fprintf(stderr, "check_op(in=%lu): got=%lu != exp=%lu\n", in, got, exp);
        assert(false);
    }
    foo_free(&f);
}

int main(int, char **)
{
    check_op(0, 0);
    check_op(1, 42);
    check_op(UINT64_MAX, 99);

    return 0;
}
```

## Running & Registering Suites

- Run a single suite: `make test-<suite>` (e.g., `make test-ring`).
- Run under ASan + UBSan: `make san` or `make san-<suite>` (e.g., `make san-ring`).
- Run under Valgrind: `make valgrind-<suite>` (e.g., `make valgrind-ring`).
- Run multiple suites: `make TEST="ring rng" test`, `make TEST="ring rng" san`, or `make TEST="ring rng" valgrind`.
- Run static analyzer: `make analyze` (`gcc -fanalyzer -fsyntax-only` across `src/` and `test/*_test.c`).
- Run full pre-review gate: `make check` (`all`, `test`, `san`, `valgrind`, `analyze`).
- When adding a new silent `test/<suite>_test.c`, append `<suite>` to `TEST ?=`
  in [`Makefile`](../Makefile) so default `make test`, `make san`, and `make valgrind` run it.
