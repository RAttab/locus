---
name: sync-docs
description: Keeps all Locus markdown documentation and workspace skills synchronized with code changes using a change-to-docs matrix, stale-reference greps, and automated relative-link verification (`scripts/check-docs.py`). Use before finishing any checkpoint, during `code-review`, or whenever files, APIs, build targets, shaders, views, or skills change.
---

# Sync Docs

Keep repository documentation accurate, terse, and present-tense per
[`docs/copy.md`](../../../docs/copy.md). Never leave stale symbols, old versions,
removed files, or broken links behind.

## Change → Affected Docs Matrix

Check every row that matches `git diff --stat master` (or your current commit):

| What Changed | Files to Inspect & Update |
| :--- | :--- |
| Added, deleted, renamed, or split `src/<mod>/*.{h,c}` | `src/<mod>.md`, [`src/io/locus/locus.md`](../../../src/io/locus/locus.md) (for `src/io/{locus,sexpr,prefab}/*`), [`src/io/dd/dd.md`](../../../src/io/dd/dd.md) (for `src/io/dd/*`), [`docs/architecture.md`](../../../docs/architecture.md) (file tree & module notes), and any referencing `algos/*.html` |
| Dependencies, Make targets, GL version, shaders, or embedded assets | `Makefile`, [`docs/build.md`](../../../docs/build.md) (including runtime & dev dependency tables), [`AGENTS.md`](../../../AGENTS.md), [`README.md`](../../../README.md), [`res/res.md`](../../../res/res.md), `.agents/skills/add-resource/SKILL.md` |
| Benchmarks, profiling scripts, or telemetry (`bench/*`, `scripts/bench*.py`) | [`docs/build.md`](../../../docs/build.md), [`docs/architecture.md`](../../../docs/architecture.md), [`docs/perf_log.md`](../../../docs/perf_log.md), [`src/engine.md`](../../../src/engine.md), [`src/locus.md`](../../../src/locus.md), `.agents/skills/bench/SKILL.md` |
| Public API idioms, naming suffixes, lifecycle rules, or C23 style | [`docs/style.md`](../../../docs/style.md), `src/<mod>.md`, [`AGENTS.md`](../../../AGENTS.md) |
| CLI flags, headless mode, UX views, slots, or script commands | [`src/locus.md`](../../../src/locus.md), [`src/chrome.md`](../../../src/chrome.md), [`docs/chrome.md`](../../../docs/chrome.md), `.agents/skills/ui-capture/SKILL.md`, `.agents/skills/new-view/SKILL.md` |
| UI widgets, layout, focus, or styles | [`src/ui.md`](../../../src/ui.md) |
| Test suites, fuzz harnesses, AFL++, or Valgrind rules | `src/<mod>.md`, [`test/testing.md`](../../../test/testing.md), `.agents/skills/new-test/SKILL.md`, `.agents/skills/afl-fuzz/SKILL.md` |
| Completed TODOs, new roadmap items, or parked ideas | [`docs/todo.md`](../../../docs/todo.md) (delete empty stage sections), [`docs/ideas.md`](../../../docs/ideas.md), [`docs/project.md`](../../../docs/project.md) (Current Status) |
| Added, renamed, or removed any `*.md` doc or `.agents/skills/*` | [`AGENTS.md`](../../../AGENTS.md) (Documentation Map / Workspace skills), [`docs/copy.md`](../../../docs/copy.md) (Document Map, for `docs/*.md`), [`docs/adr/index.md`](../../../docs/adr/index.md) (for `docs/adr/*.md`), and this matrix (`sync-docs/SKILL.md`) |

## Verification Steps

1. **Grep for removed or renamed terms** across all docs and skills (replace
   `<old_term>` with any deleted files, renamed functions, bumped versions, or
   retired formats):
   ```sh
   grep -rnE "<old_symbol_1>|<old_symbol_2>" AGENTS.md README.md docs/ src/*.md res/res.md test/testing.md algos/ .agents/skills/
   ```
2. **Verify every relative Markdown link resolves**:
   ```sh
   ./scripts/check-docs.py
   ```
   Must exit `0` with no broken link errors.
3. **Check `docs/copy.md` compliance**:
   - Present tense describing current reality (future intent goes in
     `docs/project.md`, actionable plans in `docs/todo.md`, speculative notes in
     `docs/ideas.md`).
   - Terse tables/bullets, ~80-col prose wrapping, backticks for symbols/paths,
     relative Markdown links between repo files.
