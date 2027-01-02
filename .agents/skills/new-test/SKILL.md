---
name: new-test
description: Authors and verifies isolated unit and fuzz tests in Locus's per-module unity test harness (`test/<mod>_test.c`). Use when adding a component test suite, writing deterministic or fuzz cases, inspecting captured stderr, or running mutation, sanitizer, Valgrind, and AFL++ checks.
---

# New Test

Write isolated, deterministic, silent-on-pass unit and fuzz tests compiled into
per-module unity binaries (`build/test/<mod>`).

## Harness Layout

| File | Role |
| :--- | :--- |
| `test/<mod>_test.c` | Top-level unity runner: centralizes `#include`s, shared module helpers, `#include "<mod>/<comp>_test.c"` (alphabetical), and `main()` calling `test_main(argc, argv, suites, array_len(suites))`. |
| `test/<mod>/<comp>_test.c` | Component suite: **no `#include`s** (except parameterized X-test headers) and **no `main()`**. |
| `test/engine_test.c` | White-box exception: `#include "engine.c"` directly to inspect static renderer/event state. |
| `Makefile` | Lists active module binaries in `TEST ?= utils geom map assets session ui chrome panels editor engine`. |

## Step-by-Step

### 1. Create `test/<mod>/<comp>_test.c`

- Namespace all `static` helpers, local `struct`/`enum`/`constexpr`, and `#define`s with `<comp>_*`.
- Prefix every test function with `t_<comp>_*` so `test_case(<comp>_foo)` and
  `test_fuzz_case(<comp>_foo)` expand to `t_<comp>_foo`.
- Factor repeated setup/act/assert logic into
  `static void <comp>_check_*(struct test_loc loc, ...)` helpers using
  `test_scope_push(loc, fmt, ...)` / `test_scope_pop()` or `test_scope(fmt, ...)`.
  Never `break`, `goto`, `return`, or `require*` out of a `test_scope(...)` block
  (use `test_scope_push()` / `test_scope_pop()` instead).
- Prefer non-aborting `expect*` (`expect`, `expect_f`, `expect_fail`, `expect_eq`,
  `expect_ne`, `expect_lt`, `expect_le`, `expect_gt`, `expect_ge`, `expect_near`,
  `expect_null`, `expect_not_null`, `expect_str_eq`, `expect_mem_eq`, plus `_f`
  variants) and use `require` / `require_f` / `require_not_null` only to guard
  unsafe continuation.
- Export cases at the bottom in
  `static const struct test_case <comp>_tests[] = { ... };` and `#undef` all
  file-local macros at EOF.

```c
/* foo_test.c
   Author, Date
   FreeBSD-style copyright and disclaimer apply
*/

static void foo_check_case(struct test_loc loc, uint64_t in, uint64_t exp)
{
    test_scope_push(loc, "in=%lu", in);
    expect_eq(foo_eval(in), exp);
    test_scope_pop();
}

static void t_foo_basics(void)
{
    foo_check_case(test_loc_here(), 0, 1);
    foo_check_case(test_loc_here(), UINT64_MAX, 0);
}

static const struct test_case foo_tests[] = {
    test_case(foo_basics),
};
```

### 2. Handle Isolation, `stderr`, and Temp Files

- Keep cases order-independent with fixed seeds (`make_rng(0)`) and in-memory stores
  (`config_read_mem()`, `config_write_mem()`). Free all allocations before
  returning.
- `test_main()` captures `stderr` per case via `memfd_create` and discards it on
  pass. Reserve `test_stderr_read()` strictly for **negative-path** error
  assertions and zero-stderr guards—never scrape `stderr`/`stdout` to verify
  positive actions or info toasts (inspect typed state such as
  `chrome_status_log_str()` instead so tests do not break under quiet/verbose
  log gating):

```c
test_stderr_clear();
expect(!foo_parse("bad"));

char err[512] = {0};
expect_gt(test_stderr_read(err, sizeof(err)), 0U);
expect_not_null(strstr(err, "expected substring"));
```

- For filesystem tests, use `struct test_tmp_dir`
  (`locus_cleanup(test_tmp_dir_close)`-ready and `{0}`-safe) and
  `test_write_file()`:

```c
locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
        test_tmp_dir_open("/tmp/locus_<mod>_XXXXXX");
require(dir.ok);

locus_cleanup(strbuf_free) struct strbuf path = {0};
path_join(&path, make_str_cstr(dir.path), str_lit("sample.cfg"));
test_write_file(test_loc_here(), strbuf_cstr(&path), "abc", 3);
```

### 3. Add Fuzz Cases (`test/fuzz.h`)

Register with `test_fuzz_case(<comp>_fuzz)` in `<comp>_tests[]`. Open
`test_fuzz_open(default_iters)` with `locus_cleanup(test_fuzz_close)` and loop via
`test_fuzz_next(&fz)`. Never condition PRNG draws on `fz.iters` (preserves
`--seed <S> --iters <k + 1>` replay), and call `test_stderr_clear()` at the top of
negative-path iterations.

- **Parsers / decoders** (handles `--afl` / `--input` raw bytes and PRNG synthesis):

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

- **Stateful containers / UI machines** (weighted ops via `test_fuzz_op_t` + `test_fuzz_steps`):

```c
static const test_fuzz_op_t(struct foo_fuzz_state) ops[] = {
    { 3, "put", foo_fuzz_op_put },
    { 1, "del", foo_fuzz_op_del },
};

locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(64);
while (test_fuzz_next(&fz)) {
    struct foo_fuzz_state s = foo_fuzz_state_init();
    test_fuzz_steps(&fz, &s, ops, 16, 64, foo_fuzz_check_invariants);
    foo_fuzz_state_free(&s);
}
```

- Available `test/fuzz.h` generators: `test_fuzz_u64`, `test_fuzz_u32`,
  `test_fuzz_bool`, `test_fuzz_chance`, `test_fuzz_range`, `test_fuzz_irange`,
  `test_fuzz_index`, `test_fuzz_f64`, `test_fuzz_edge_u64`, `test_fuzz_edge_i64`,
  `test_fuzz_len`, `test_fuzz_pick`, `test_fuzz_pick_stride`, `test_fuzz_bytes`,
  `test_fuzz_ascii`, `test_fuzz_cstr`, `test_fuzz_utf8_cp`, `test_fuzz_utf8`,
  `test_fuzz_shuffle`, `test_fuzz_mutate`, `test_fuzz_eof`.
- Keep one-time read-only/in-memory fixtures outside `while (test_fuzz_next(&fz))`
  (before `__AFL_INIT()`), and open `test_tmp_dir_open()` lazily inside the loop
  when `!dir.ok` so AFL++ persistent children clean up their own directories.
- **Harden invariants beyond crash-only** (see `Semantic Invariants` in
  [`test/testing.md`](../../../test/testing.md)):
  - Pair containers/state machines with shadow models checked mid-run; pair
    parsers/codecs with format->parse->re-format round-trips; pair geometry with
    algebraic identities and point/ray oracles across `1e-5..1e9` scales.
  - Assert zero unexpected `stderr` on valid paths (and diagnostic `stderr` +
    zeroed/latched outputs on failed paths), balanced render stacks /
    `glGetError() == GL_NO_ERROR`, post-`free()` zeroing, self-aliasing, and clean
    teardown (`ui_test_check_{globals,render_flush,measure,teardown}` in
    `test/ui/`).
  - Attach UI widgets to a `ui_panel` layout when fuzzing `ui_widget_visible()`,
    include same-frame event bursts and `NaN`/`±INF`/extreme-size edges, and bound
    persistent-loop state (`fonts.atlas` resets/bounded codepoints, per-iter temp
    subdir cleanup) for `__AFL_LOOP(10000)`.
  - **Populate realistic fixtures in interactive/UI fuzzers**: Do not fuzz views
    against empty/`nullptr` backing stores (e.g., empty `assets_db`, empty
    map/layers) where most controls silently early-return. Build a compact synthetic
    fixture lazily once per persistent child and cheaply reset mutable state each
    iteration so the fuzzer exercises populated grids, selection, picking, and
    mutation paths.
  - **Spatial & multi-pass shaders**: Do not rely solely on single-pixel
    cardinal-angle probes or `1:1` viewports. Test zoomed/non-1:1 scales with
    decoupled auxiliary masks, oblique angles, raw `GL_RGBA16F` finiteness audits,
    and whole-image physical invariants (monotonicity, chroma purity,
    watertightness, or differential reference comparison).

### 4. Register the Suite

- In `test/<mod>_test.c`, add `#include "<mod>/<comp>_test.c"` (alphabetical) and
  `test_suite(<comp>)` in `suites[]` (use `test_opt_in_suite(<comp>)` for expensive
  suites excluded from default `make test`/`check` and invoked explicitly via
  `-s <comp>` or a dedicated `Makefile` target like `make oracle-deep`).
- If creating a brand-new `test/<mod>_test.c`, append `<mod>` to `TEST ?=` in `Makefile`.
- Update `src/<mod>.md` if adding a new suite file.

## Verification

1. **Mutation check (mandatory)**: Temporarily inject a defect into the code under
   test (off-by-one, inverted condition, skipped update), run the targeted suite,
   confirm it fails with clear diagnostics, then revert (`git checkout -- <file>`):
   ```sh
   make TEST_ARGS="-s <comp>" test-<mod>
   ```
   - Target individual cases with `-x <case>`, suites with `-s <suite>`, or
     positional case names (`build/test/<mod> <case>`—never `--filter`).
   - **LRU / eviction pinning tests**: Fill `cap/cap` slots before triggering
     eviction and assert the entire pinned set (or explicitly the oldest
     LRU-tail entry, accounting for focus/distance insertion order) stays
     resident—confirming the assertion fails when pinning is disabled.
2. **Runner, sanitizer, and Valgrind**:
   ```sh
   make TEST_ARGS="-s <comp>" test-<mod>
   make TEST_ARGS="-s <comp>" san-<mod>
   make TEST_ARGS="-s <comp>" valgrind-<mod>
   ```
3. **Fuzz targets** (when fuzz cases exist):
   ```sh
   make fuzz-<mod> FUZZ_ITERS=2000
   make fuzz-san-<mod> TEST_ARGS="-x <comp>_fuzz"
   # AFL++ (one-time per reboot: make afl-setup)
   make afl-<mod> CASE=<comp>_fuzz
   ```
4. **Full gate**:
   ```sh
   make check
   ```
