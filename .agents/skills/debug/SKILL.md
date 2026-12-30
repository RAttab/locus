---
name: debug
description: Diagnoses and fixes non-trivial bugs, fuzz/AFL failures, sanitizer crashes, hangs/timeouts, and geometric or algorithmic invariant violations in Locus using a `pro`-model workflow. Use whenever debugging failing tests, fuzz/AFL reproducers, Valgrind/ASan/UBSan errors, hangs, or complex geometry/rendering/state bugs.
---

# Debugging Workflow (`pro` Model)

## Model Routing Rule

Always run non-trivial debugging—especially geometric algorithms (`src/geom/`),
rendering/shaders (`src/engine/`, `res/shaders/`), fuzz/AFL reproducers,
memory/lifetime bugs, and hangs/timeouts—on **`Model: "Gemini Carbon (High)"`**
(delegate to a clean-context `self` subagent pinned to
`Model: "Gemini Carbon (High)"` so investigation and rebuild turns do not bloat
the main conversation).

Reserve `flash` strictly for trivial one-line build, include, or typo fixes
where the root cause is already obvious. Never let a lighter model churn through
speculative patches on algorithmic or invariant failures.

## Diagnosis & Fix Procedure

### 1. Lock Down a Fast, Deterministic Reproducer
- Reproduce under ASan + UBSan first using the exact failing case:
  ```sh
  build/san/test/<mod> -x <case> --seed <seed> --iters <n>
  # or for AFL/corpus crashes:
  build/san/test/<mod> -x <case> --input <path>
  ```
- For hangs or suspected infinite loops, bound execution with `--timeout <ms>`
  or capture stacks non-interactively under `gdb`:
  ```sh
  gdb -batch -q -ex 'set debuginfod enabled off' -ex run \
      -ex 'thread apply all bt' ./build/san/test/<mod> < /dev/null
  ```
  Never split multi-line GDB blocks (`commands`/`if`/`while`/`define` ... `end`) across
  separate `-ex` flags (GDB opens a `>` continuation prompt and blocks on
  stdin); put multi-line commands in a `-x <script>` file, always redirect
  `< /dev/null`, and set `NotificationTimeoutSeconds` on `run_command` so a
  wedged debugger never stalls the session.
- For memory/leak/origin bugs, reproduce under Valgrind (`make valgrind-<mod>
  TEST_ARGS="-x <case>"`).
- **Minimize the failing input** before changing production code (strip rings,
  vertices, or steps down to the smallest failing geometry/sequence so the
  violated invariant is obvious).

### 2. Trace the Invariant, Not the Symptom
- Inspect the algorithm's invariants against the code and the corresponding
  visual reference in [`algos/`](../../../algos/index.html) (winding/orientation,
  quantization grid, sweep-line status ordering, ear/bridge validity, premul
  color space, GL clip/layer/pass stacks).
- Form a concrete root-cause hypothesis and confirm it with targeted diagnostic
  prints (`dbg()` / `dbgf()` from `src/common.h` write unbuffered to `stderr`
  with `file:line`, which `test_main()` dumps automatically on test failure) or
  assertions before editing production logic.
- **Never** stack speculative guards or silent `if (!ptr) return;` fallbacks
  that mask a broken upstream invariant.

### 3. Fix at the Root Cause
- Apply the minimal, clean fix that restores the violated invariant while
  following [`docs/style.md`](../../../docs/style.md) (no mutable static
  globals, centralized includes, strict `snake_case`, explanatory comments on
  non-trivial math/invariants cross-referencing `algos/` where relevant).

### 4. Lock In a Regression Test & Verify
- Add a fast, isolated, silent-on-pass deterministic unit test capturing the
  minimized failure in `test/<mod>/*_test.c` (follow
  [`new-test`](../new-test/SKILL.md)).
- **Mutation verify**: temporarily revert the fix (or inject the original
  defect), confirm the new regression test fails with clear diagnostics, then
  restore the fix.
- Re-run:
  1. The exact original failing reproducer (fuzz seed / `--input` file).
  2. Extended randomized fuzzing on the affected suite
     (`make TEST=<mod> fuzz-san FUZZ_ITERS=10000`).
  3. Full static & sanitizer checks (`make all san analyze`, `make shaders` if GLSL
     changed, and `make valgrind-<mod>`).
- Remove any temporary debug prints and stray `core`, `core.*`, and `vgcore.*`
  dumps once you finish inspecting or resolving them.
- When cleaning up user-supplied `debug/` screenshots or `F12` dumps
  (`debug/debug_*.{png,txt}`), remove **only** the exact files you inspected and
  resolved—never wipe the whole `debug/` directory.
