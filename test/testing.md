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
  and in-memory backends (`config_read_mem()`, `config_write_mem()`) rather than
  wall-clock timing or `$HOME` state. Isolate any filesystem test (`utils/fs.h`,
  `config_read()`/`config_write()`) in a unique temporary path and clean it up on
  exit.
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
  `cap - 1` NUL-terminated bytes, returns total captured bytes),
  `test_stderr_clear()`, and `test_stderr_check_gl(loc, gl_err)` (asserts
  `GL_NO_ERROR` and zero captured `stderr`).
- **Do not scrape `stdout`/`stderr` for positive assertions**: Reserve
  `test_stderr_read()` strictly for negative-path diagnostic checks (verifying
  an error/warning was emitted) and zero-stderr guards on valid paths. To verify
  a positive UI/command outcome or status toast, expose and inspect typed state
  directly (e.g., `chrome_status_log_str()` / `chrome_status_log_active()`) so
  tests remain independent of logging verbosity (`-v` / `--verbose`).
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
  helpers (see `bits_check_flip_case()` in
  [`utils/bits_test.c`](utils/bits_test.c)) and invoke them across normal,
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
    `utils_find_colliding_keys` in [`utils_test.c`](utils_test.c); cross-module
    filesystem helpers like `test_join_path` live in [`fs.h`](fs.h), and shared
    chrome/panels/editor interaction & fixture helpers like
    `test_chrome_{click_pos,drag_at,type_str,press_key,click_elem,replace_input,pick_dropdown,check_view_elems,rects_differ,write_png}`
    live in [`chrome_helpers.h`](chrome_helpers.h)).
  - Registers every component suite with `test_suite(<comp>)` inside
    `static const struct test_suite suites[]` in `main()`.
- **Component suite (`test/<mod>/<comp>_test.c`)**:
  - Contains no `#include`s (except parameterized X-test headers) and no `main()`.
  - Namespaces every `static` helper, helper `struct`/`enum`/`constexpr`, and
    file-local `#define` by `<comp>_*`, and prefixes every test case function
    with `t_<comp>_*` (so `test_case(<comp>_foo)` / `test_fuzz_case(<comp>_foo)`
    binds `t_<comp>_foo` without colliding with production symbols or macros,
    while keeping `-k <comp>` filtering clean).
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

static void t_foo_op_cases(void)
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
  - `-l` / `--list`: Print matching case names and exit `0` (e.g.,
    `make TEST_ARGS="-l" test-utils`).
  - `-s <name>` / `--suite <name>`: Run cases in the suite matching `<name>` exactly (repeatable).
  - `-k <pattern>` (or positional `<pattern>`): Run cases whose name contains `<pattern>`.
  - `-x <name>` / `--exact <name>`: Run cases matching `<name>` exactly.
  - `-F` / `--fuzz`: Run only cases registered with `test_fuzz_case(...)` (exits `0`
    silently if a module has no fuzz cases and no `-s`/`-k`/`-x` filter was
    supplied).
  - `--no-fuzz`: Skip `test_fuzz_case(...)` cases.
  - `--seed <u64|random>`: Set root PRNG seed (decimal, `0x...` hex, or `random` via
    `getrandom()`). Default: fixed `test_fuzz_default_seed`.
  - `--iters <n>`: Override each fuzz loop's default iteration count verbatim (`n >= 1`).
  - `--timeout <ms>`: Set per-case and per-fuzz-iteration watchdog limit in
    milliseconds (`0` disables; default: `5000`; `make valgrind` passes
    `--timeout 90000` via `VALGRIND_TEST_ARGS`). Disabled under `--afl`.
  - `--input <path>`: Replay a raw byte input file (e.g., an AFL++ crash artifact)
    through a fuzz case for 1 iteration with full `[FAIL]` diagnostics.
  - `--afl`: Run a single matched fuzz case in AFL++ persistent mode (`__AFL_INIT()`
    + `__AFL_LOOP(10000)`), aborting immediately on assertion failure (requires
    `build/afl/test/<mod>`).
  - Examples: `make TEST_ARGS="-s htable" test-utils`,
    `make TEST_ARGS="-s str -k parse" test-utils`, or
    `make TEST_ARGS="-x rng_dist_uni" san-utils`.
  - Unmatched filters exit `2` with an error message on `stderr`.
- Run specific modules: `make TEST="utils" test`, `make TEST="utils" san`, or
  `make TEST="utils" valgrind`.
- Run randomized PRNG fuzzing: `make fuzz` or `make fuzz-san` (override
  `FUZZ_ITERS=10000` or `TEST_ARGS="-x htable_fuzz"`), or list all fuzz cases with
  `make fuzz-list`.
- Run coverage-guided AFL++ fuzzing (`afl-gcc-fast` + ASan/UBSan):
  - One-time per reboot kernel config: `make afl-setup` (`sudo sysctl -w kernel.core_pattern=core`).
  - Build instrumented binaries: `make afl-build`.
  - Launch campaign: `make afl-utils CASE=token_fuzz` (copies seeds from
    `test/corpus/<case>/` when present—checked in for `b64_fuzz`, `image_fuzz`,
    `json_fuzz`, `config_fuzz`, `token_fuzz`, `fs_fuzz`, `map_cfg_fuzz`,
    `io_prefab_fuzz`, `assets_pck_fuzz`, `assets_idx_fuzz`, and
    `script_fuzz`—falling back to deterministic 1/16/64/256-byte seeds; sets
    `LIBGL_ALWAYS_SOFTWARE=1` and `LP_NUM_THREADS=1` to keep headless GL targets
    single-threaded on software Mesa `llvmpipe` instead of hardware DRM, and
    `-t $(AFL_TIMEOUT)` defaulting to fixed `3000` for `chrome_fuzz`, `1000+` for
    `render_fuzz`, `500+` for `script_fuzz`/`image_fuzz`, and `100+` otherwise;
    override via `AFL_TIMEOUT=<ms>[+]` or `AFL_ARGS`).
  - Replay a crash under ASan or Valgrind:
    `make TEST_ARGS="-x token_fuzz --input <crash_file>" san-utils`.
- Run static analyzer: `make analyze` (`gcc -fanalyzer -fsyntax-only` across `src/`,
  `test/test.c`, and `test/*_test.c`).
- Run full pre-review gate: `make check` (`all`, `san`, `valgrind`, `analyze`).
- When adding a component suite `test/<mod>/<comp>_test.c`, `#include` it and
  register its `<comp>_*` cases in `test/<mod>_test.c`. When adding a new
  top-level `test/<mod>_test.c`, append `<mod>` to `TEST ?=` in
  [`Makefile`](../Makefile).

## Writing Fuzz Cases (`test/fuzz.{h,c}`)

- Fuzzing helpers live in [`test/fuzz.h`](fuzz.h) / [`test/fuzz.c`](fuzz.c)
  (included by [`test/test.h`](test.h) / [`test/test.c`](test.c), with the
  watchdog in [`test/watchdog.c`](watchdog.c)).
- Register fuzz cases with `test_fuzz_case(<comp>_fuzz)` in `<comp>_tests[]`.
  Default `make test`/`san`/`valgrind`/`check` runs all fuzz cases with a fixed
  deterministic seed and small `default_iters` so coverage and leak checks stay
  fast and reproducible.
- Every non-AFL test case (and each `test_fuzz_next()` iteration inside fuzz
  cases, plus setup/teardown outside `test_fuzz_next()`) is monitored by a lazy
  background watchdog thread (`--timeout <ms>`, default `5000` ms; `make valgrind`
  passes `--timeout 90000` via `VALGRIND_TEST_ARGS`; disabled with `--timeout 0`
  and never spawned under `--afl`). If a test case or a `test_fuzz_next()`
  iteration exceeds the limit, the watchdog prints the failing case (plus
  iteration and seed/input if inside `test_fuzz_next()`) and reproducer command
  directly to stderr and calls `abort()`.
- Drive each fuzz case with an RAII loop so read-only/in-memory one-time
  fixtures (`ui_test_begin()`) live outside the loop (and
  run before `__AFL_INIT()` in `--afl` mode). Exception: call
  `test_fuzz_open()` **before** `engine_init_headless()` or any multi-threaded
  driver init, since forking the AFL++ forkserver after Mesa/EGL spawns driver
  threads deadlocks forked children. Open filesystem temp dirs
  (`test_tmp_dir_open()`) lazily inside the loop when `!dir.ok` so each AFL++
  persistent child owns and cleans up its own directory:
  ```c
  static void t_foo_fuzz(void)
  {
      locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(256);
      while (test_fuzz_next(&fz)) {
          test_stderr_clear();
          const uint8_t *in = nullptr;
          size_t len = 0;
          if (test_fuzz_input(&fz, &in, &len)) {
              foo_fuzz_one(in, len);
              continue;
          }
          uint8_t buf[256] = {0};
          len = test_fuzz_len(&fz, 0, sizeof(buf));
          test_fuzz_bytes(&fz, buf, len);
          foo_fuzz_one(buf, len);
      }
  }
  ```
- **Parsers & binary decoders**: Check `test_fuzz_input(&fz, &in, &len)` so
  `--afl` and `--input` pass raw testcase bytes straight into the parser while
  PRNG mode synthesizes structure-aware/mutated inputs.
- **Stateful containers & UI state machines**: Draw operations and arguments
  directly via `test_fuzz_u64`/`range`/`irange`/`index`/`pick`/`edge_u64`/`utf8`
  and check `test_failed()` (or `test_fuzz_eof(&fz)`) in inner step loops. Both
  PRNG and `--afl`/`--input` modes work automatically.
- **Keep fuzz loops shallow**: Because `while (test_fuzz_next(&fz))` plus step
  loops and `test_scope(...)` already add several levels of nesting, factor
  per-iteration bodies and per-operation handlers into small `static`
  `<comp>_fuzz_*` helpers so `t_<comp>_fuzz()` stays concise and flat. For
  weighted state-machine fuzzers, pair operation weights, names, and typed
  handlers in a single table using `test_fuzz_op_t(state_t)` and drive the loop
  via `test_fuzz_steps(&fz, &s, ops, min, max [, check_fn])`:
  ```c
  static const test_fuzz_op_t(struct foo_fuzz_state) ops[] = {
      { 3, "put", foo_fuzz_op_put },
      { 1, "del", foo_fuzz_op_del },
  };
  test_fuzz_steps(&fz, &s, ops, 16, 64, foo_fuzz_check_invariants);
  ```
- **Deterministic replay invariant**: Never condition PRNG draws on `fz.iters`,
  so `--seed <S> --iters <k + 1>` replays iteration `k` identically. Clear
  captured `stderr` via `test_stderr_clear()` at the top of negative-path
  iterations so failure output contains only the failing iteration's logs.

### Semantic Invariants (Beyond Crash-Only)

Fuzz cases must assert concrete behavioral invariants—not just crash/sanitizer
freedom:

- **Differential & shadow models**: Pair stateful containers (`avl`, `bits`,
  `hset`, `htable`, `ring`, `strbuf`), UI state machines (`focus`, `menu`,
  `list`, `table`, `tabs`, `tree`), and lexers/codecs (`token`, `color`) with a
  simple reference model. Verify full parity periodically mid-run (not only at
  end of iteration) so transient corruption is not masked by later ops.
- **Round-trip, algebraic, & metamorphic checks**:
  - *Parsers & codecs*: Synthesize valid inputs -> format/encode -> parse/decode
    -> verify structural/pixel equality, plus format -> parse -> re-format
    idempotency.
  - *Geometry*: Enforce algebraic identities (commutativity, inclusion-exclusion,
    self-ops), point-containment or independent ray-sweep oracles (not just area
    sums), flatness/sagitta accuracy, non-negative triangle winding, and
    `poly_clean` idempotency across `1e-5`, normal, and `1e9`/`2^31` scales.
  - *UI & renderer*: Assert solve/render idempotency, hidden subtrees clearing
    rects to `rect_nil()`, sibling monotonicity/non-overlap, `ui_scroll` bounds,
    `render_cmd` coalescing, clip containment, and zero-area clip suppression.
- **Strict `stderr` & error-latching**: Never swallow `stderr` mid-iteration.
  Assert `test_stderr_read(...) == 0` on valid paths (or only expected `<inf> `
  lines in headless GL/UX paths), and verify failed paths emit diagnostic
  `stderr`, latch error state, and leave outputs cleanly zeroed (even when
  pre-populated).
- **Balanced stacks, lifecycle, & aliasing**: Assert balanced render stacks
  (`render_layer_push(1) == 0`), `glGetError() == GL_NO_ERROR` in GL harnesses,
  post-`*_free()` zeroing & double-free safety, self-aliasing (`out == in`),
  and clean post-teardown global state (`ui_test_check_globals()`,
  `ui_test_check_render_flush()`, `ui_test_check_measure()`, and
  `ui_test_check_teardown()`—no lingering capture, focus, overlay, tooltip, or
  clipboard).
- **Realistic stress & persistent-loop hygiene**: Attach UI widgets to a layout
  tree (`ui_panel` + `ui_layout_build`) when fuzzing `ui_widget_visible()` so
  hide/show actually exercises deactivation; include multi-event same-frame
  bursts and `NaN`/`±INF`/zero-dim/huge-dim edges; bound cumulative caches
  (`fonts.atlas`) and clean temporary subdirectories between iterations so
  `__AFL_LOOP(10000)` never exhausts fixed arenas or leaks disk state.
