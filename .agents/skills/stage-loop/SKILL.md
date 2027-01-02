---
name: stage-loop
description: Runs Locus's end-to-end stage execution workflow from `docs/todo.md`: branching, `[design]` approval gate, tiered subagent checkpoints (`[hydrogen]`/`[neon]`/`[design]`), mutation & `make check` verification, parallel `pro` pre-gate audits (`code-review`), uncommitted human review gate, and `--no-ff` merge to `master`. Use whenever starting, executing, or merging a stage from `docs/todo.md`.
---

# Stage Execution & Human Review Protocol

Work through [`docs/todo.md`](../../../docs/todo.md) one stage per session (start
fresh sessions between stages to keep context lean).

Each stage heading in `docs/todo.md` starts with a short descriptive name (e.g.,
`Render`, `Editor`). Use its lowercase form (`<stage>`, e.g. `render`) for the
branch name and its capitalized form (`<Stage>: <summary>`, e.g.
`Render: add SDF rounded-rect primitive`) as every commit prefix in that stage.

## Model & Subagent Routing (Token-Budget Policy)

Delegate sub-tasks into clean-context subagents (`invoke_subagent` or
`run_workflow`) explicitly pinned to the tier matching their tag in `docs/todo.md`
so multi-turn compile/test/mutation loops do not bloat the main conversation
context. When waiting on delegated subagents, arm a single `schedule` watchdog timer
(e.g., 10 min with `TimerCondition`, cancelling any stale timer before re-arming) so
any wedged subagent (`waiting_for_dependents` / `waiting_for_input`) is detected and
unstuck automatically. Inline specs directly in leaf worker prompts (never point
worker `run_command` calls at parent brain/artifact directories outside the worker's
sandbox), forbid nested `run_workflow`/`invoke_subagent` calls in leaf workers, and
have workers revert mutation defects via `edit_file` (leaving `git` writes to the
parent) so workers never stall on permission prompts. When fanning out parallel
leaf workers on strictly disjoint files in `Workspace: "inherit"`, forbid
concurrent `make` runs (which race on `build/`), and have each worker syntax-check
its modified unity TU(s) read-only via `gcc -fsyntax-only -std=gnu23 -D_GNU_SOURCE
-Isrc -Isrc/engine -Wall -Wextra -Werror src/<mod>.c` (and `test/<mod>_test.c`
when tests are edited; remember `test/assert.h` uses `require(expect_ne(...))`,
not `require_ne`) before returning so compile typos never leak to the parent:

| Tag | Subagent `Model` | Scope |
| :--- | :--- | :--- |
| **`[hydrogen]`** & Mechanical Track A | `"flash_lite"` | Mechanical file/code deletions, include sweeps, lifecycle renames, C23 keyword/attribute passes, formatting, and mechanical Track A review slices (boilerplate wiring, prefs/config plumbing, call-site migrations, routine tests). |
| **`[neon]`**, Simple `[design]`, Standard Track A, & Tracks B/C/D Audits | `"flash"` | Nontrivial C implementation, build/Makefile wiring, trivial fixes, unit/fuzz tests, mutation verification (`Workspace: "share"` for disjoint parallel modules), pattern-following/UI `[design]` specs, standard Track A slices (typical C/UI/editor/session logic), and Track B/C/D code-review audits. |
| **Complex `[design]`**, Debugging, & High-Complexity Track A | `"Gemini Carbon (High)"` | High-stakes `[design]` specs (algorithmic, geometry, shader/lighting, concurrency, persistence formats, or cross-cutting architecture), non-trivial bug/fuzz/algorithmic debugging ([`debug`](../debug/SKILL.md)), and **only** high-complexity Track A targets (geometric algorithms, lighting/shaders, tricky concurrency/lifetimes, codecs, rollback state machines). |

## Per-Stage Loop

### 1. Branch
Create `<stage>` from `master`:
```sh
git checkout -b <stage> master
```

### 2. Design Gate (`[design]` tasks)
Before implementing `[design]` items:
1. Run design analysis — on `Model: "Gemini Carbon (High)"` for algorithmic,
   geometry, shader/lighting, concurrency, persistence-format, or cross-cutting
   architectural specs, or on `Model: "flash"` for pattern-following UI, panel,
   or standard CRUD feature specs — to evaluate credible alternatives
   with concise complexity/benefit tradeoffs, concrete C23 header declarations, and
   sample call-site code demonstrating API ergonomics. For algorithmic or
   multi-phase stages, specify upfront: (a) phase `.c` file breakdown (`<= ~700`
   lines/file), (b) existing `geom`/`utils` primitives to reuse, and (c) explicit
   non-goals or deferred optimizations.
2. Present the design (or place extensive specs into a markdown artifact for
   section-by-section walkthrough) and **pause for human approval** before migrating
   call sites:
   - **Any design change re-opens the gate**: If the user modifies, questions, or
     simplifies any part of a design, update the spec artifact, summarize the delta,
     and **stop** — never start implementing or spawn implementation subagents in
     the same turn a spec change is introduced.
   - **Require an explicit go-ahead**: Only transition from `[design]` to
     implementation after a user reply whose sole intent is approval (e.g.
     `"approved"`, `"go ahead"`, `"start implementing"`), with no unresolved
     questions or new design changes attached.
3. Once explicitly approved, replace the `[design]` entry in `docs/todo.md` with
   sequenced `[neon]` / `[hydrogen]` checkpoints and record the stage's settled
   architectural decisions, rejected alternatives, and tradeoffs in a new
   append-only ADR (`docs/adr/NNNN-<slug>.md`, linked from `docs/adr/index.md` and
   cross-referencing any earlier vision ADR it refines). (You may draft the ADR as
   `Proposed` alongside the design spec and flip its status to `Accepted` on
   explicit approval.)

### 3. Atomic Sub-Task Checkpoints
Execute each sub-task via its tagged subagent tier (`flash_lite` / `flash`):
1. Implement the scoped change cleanly.
2. Write/update silent, deterministic tests (load `new-test` when adding suites or
   fuzz cases; load `ui-capture` for visual UI/render changes).
3. **Mutation verify**: temporarily inject a defect into the code under test,
   confirm the tests fail with clear diagnostics, and revert
   (`git checkout -- <file>`).
4. Clean stray core dumps (`rm -f core core.* vgcore.*`), run
   `python3 scripts/check-style.py <modified src files>` (fixing any
   `struct_grouping`, `out_params`, or hard style violations immediately while call
   sites are small), run a quick structural check on modified files (`<= ~60L`
   functions, nesting `<= 3`, no duplicated loops/predicates across sibling `.c`
   files—especially after `debug`/AFL hardening fixes), and run verification: for
   localized checkpoints, scope to affected module(s)
   (`make test-<mod> san-<mod> valgrind-<mod>` plus `cmds-check` / `style-check` /
   `shaders` if relevant, or `make TEST="<mods>" check`); run full `make check` for
   cross-cutting checkpoints or before entering Step 4. On heavy algorithmic
   `[design]` checkpoints, optionally run a scoped Track-A `pro` check right after
   the checkpoint lands so deep numeric/invariant edge cases are caught before later
   checkpoints build on top of it.
5. Remove completed items from `docs/todo.md` (delete the stage section once empty)
   and update affected docs/skills via `sync-docs` (keeping the stage's
   `docs/adr/NNNN-*.md` accurate if implementation materially revised any settled
   decision).
6. Create an **atomic commit** on `<stage>` prefixed with `<Stage>: ...`.

### 4. Parallel Pre-Gate Audits
On non-trivial implementation stages (skip on pure deletion or formatting stages),
once `make check` passes:
0. **Upfront `smells-audit` & review packet (parent, zero subagent cost)**: Run
   `make smells-audit` and `python3 scripts/review-packet.py --base master` (or
   `--base <stage>-draft` for follow-up passes) before spawning reviewers. Clear
   obvious mechanical or high-severity hits (`literal_array_bound`, `dead_api`,
   `dead_field`, `gpu_perf_scope`, `nesting >= 5`, `param_count >= 8`, trivial
   passthroughs, or oversized newly added files) and hand each reviewer its
   pre-computed shard file list and symbol/caller context so Track A/B/C focus
   on real bugs and architecture instead of mechanical greps.
1. Spawn clean-context `research` subagents **in parallel** over `master..<stage>`,
   using **adaptive model selection for Track A** (`Model: "Gemini Carbon (High)"`
   only for high-complexity targets—geometric algorithms, lighting/shaders,
   concurrency/lifetimes, codecs, rollback state machines; `Model: "flash"` for
   standard logic; `Model: "flash_lite"` for mechanical code) and
   `Model: "flash"` for **Tracks B, C, and D**, each following its assigned
   track in [`code-review`](../code-review/SKILL.md):
   - **Track A (`Correctness Reviewer`)**: C23 safety/UB, extreme float regimes,
     concurrency/rollback/re-entrancy, GL/shader/color invariants, UI/UX contracts,
     and test/fuzz/Valgrind coverage. On large diffs (`> ~1,500` LOC or multiple
     subsystems), **shard Track A in parallel by subsystem** (`~400–800` LOC per
     slice) so deep edge cases are not diluted.
   - **Track B (`Integration & Reuse Reviewer`)**: mandatory pre-read of
     `src/utils.md`, `src/common.h`, `docs/style.md`, and touched/dependency
     `src/<mod>.md` guides; diff inventory for missed utility reuse, non-trivial
     duplication, style, and doc sync.
   - **Track C (`Simplification Reviewer`)**: file/function footprint, phase splits
     with narrow seams, helper extractions, dead indirection, and speculative
     complexity (behavior-preserving simplifications + Optional Cuts table).
   - **Track D (`Visual Reviewer`, when
     UI/chrome/panels/editor/shaders/rendering/icons changed)**: run `make visual`
     (`--software --no-msaa` + synthetic SVG assets + `master` delta check), curate
     `test/chrome/captures/` without script bloat, inspect only `NEW`/`CHANGED`
     screenshots against [`docs/visual.md`](../../../docs/visual.md), and flag
     perceptual/layout/rendering-artifact issues that unit tests and fuzzers cannot
     catch.
2. Triage and fold findings sequentially into `<stage>` via `flash` subagent(s):
   - Apply all valid Track-A fixes, locking each with a regression test and mutation check.
   - Apply all valid Track-D Critical/Moderate visual fixes (locking any
     rendering-artifact fix with a targeted headless GL regression test in
     `test/<mod>/`), then re-run `make visual` to confirm changed screenshots are
     clean.
   - Apply objective Track-B/C wins (written rule violations, wrong primitives, real
     duplication, clear cognitive-load reductions) and **drop** marginal taste or
     lateral-move suggestions; run `sync-docs` and re-run `make check`.
3. *(Optional / when requested or after a substantial Pass-1 fix commit)*: Run
   follow-up passes passing prior fix commit SHAs as read-only constraints so later
   passes cannot undo earlier choices. Re-run **Track A** until it reports zero
   Critical/Moderate findings; re-run **Tracks B & C** only over files/functions
   newly added or substantially reshaped by prior fixes, stopping each track as soon
   as it returns `Clean — no actionable findings` (or only dropped taste/lateral
   items).
4. *(Optional / when requested)*: Run AFL++ fuzzing (`afl-fuzz`) on changed/added
   fuzz suites and fold any fixes before the review gate.
5. **Post-review retro (continuous improvement)**: Run the **Post-Review Retro**
   section of [`code-review`](../code-review/SKILL.md) over the accepted
   findings and reviewer subagent transcripts, escalating reusable improvements
   up the 4-layer ladder (`check-style.py`/`check-smells.py` → `test/` invariant
   → skill/guide → `AGENTS.md`).

### 5. Code Review Gate (Uncommitted Working Tree)
Once everything is green:
```sh
git branch -f <stage>-draft HEAD
git reset master
```
**Pause for human review** so the user can inspect and edit all stage changes as
uncommitted working-tree changes in their editor. Provide a prioritized summary
separating:
- **High-signal review targets**: production behavior changes, state
  machines/invariants, shaders, tricky edge cases, and Valgrind suppressions.
- **Mechanical / safe-to-skim edits**: generated files, straightforward call-site
  migrations, routine tests, and doc syncs.

### 6. Restore Atomic Commits & Merge (`--no-ff`)
After human approval:
0. *(When human review surfaced non-trivial corrections or friction)*: Offer or
   run `/learn` following the escalation ladder in `AGENTS.md`
   (`scripts/check-style.py` → reusable tests → skills/docs → `AGENTS.md`) so
   fixes harden future stages before merging.
1. Clean any stray `core`, `core.*`, and `vgcore.*`, inspect `git status -s -u`
   first, and stage only stage-owned paths (never blindly `git add -A` over
   untracked user-local files such as `notes.md` or editor lock/autosave files
   `.#*` / `#*#` / `*~`). Then inspect `git diff --cached <stage>-draft` so new
   stage files are tracked and manual editor tweaks made during review are never
   clobbered:
   - **If diff is empty**: restore the atomic commits cleanly via `git reset --hard <stage>-draft`.
   - **If user (or post-gate edits) changed files**: fold that diff into the
     corresponding atomic commit(s) on `<stage>-draft` (or append a clean
     `<Stage>: ...` commit if distinct), point `<stage>` to the updated tip, and
     re-run verification (`make TEST="<mods>" check` for localized edits, or full
     `make check` for cross-cutting edits).
2. Merge into `master` preserving an explicit stage merge commit, then delete temporary branches:
   ```sh
   git checkout master
   git merge --no-ff <stage>
   git branch -d <stage> <stage>-draft
   ```
