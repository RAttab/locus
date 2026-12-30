# Documentation Guidelines

Repository documentation serves as persistent project memory for both humans and
agents. Optimize for reading speed and accuracy.

## Core Principles

1. **Be terse**: Prefer tables, flat bullet lists, and short imperative or
   declarative sentences. Cut filler, hedging, and narrative prose.
2. **High signal, zero duplication**: Explain *purpose*, *invariants*, *data
   flow*, *ownership*, and *gotchas*. Do not copy-paste full C APIs when a
   concept summary and header link suffice.
3. **Document current reality**: Describe what the code does today in the
   present tense. Keep future intent in [project.md](project.md) and defects or
   planned refactors in [todo.md](todo.md).
4. **Update alongside code**: When adding files, changing invariants, or fixing
   listed bugs, update the corresponding `src/<mod>.md`, [architecture.md](architecture.md),
   or [todo.md](todo.md) in the same session.

## Formatting Rules

- **Markdown**: GitHub-Flavored Markdown (GFM). One `#` H1 title per file; `##`
  and `###` for sections. No frontmatter unless required by tooling.
- **Line width**: Wrap prose at ~80 columns where practical (enforced at a
  hard 100-column ceiling by `scripts/check-docs.py`); do not wrap tables,
  URLs, or code blocks awkwardly just to fit.
- **Code spans**: Put types (`struct map_grid`), functions (`chrome_show()`), macros
  (`locus_alloc`), CLI flags, and paths (`src/engine/fonts.c`) in backticks.
- **Links**: Use relative Markdown links between repository files (e.g.,
  `[engine.md](../src/engine.md)`). Every link must resolve.
- **Diagrams**: Use fenced `mermaid` blocks (`flowchart` or `sequenceDiagram`)
  only when topology or multi-step flow is faster to scan visually than a table.

## Document Map

| Path | Responsibility |
| :--- | :--- |
| [`AGENTS.md`](../AGENTS.md) | Session entrypoint: project snapshot, build/test commands, invariants, and links to all docs. |
| [`docs/project.md`](project.md) | Product vision, map domain model, core tools, persistence, and export scope. |
| [`docs/chrome.md`](chrome.md) | Target editor workspace chrome, overlay drawers, panel layouts, and input grammar. |
| [`docs/architecture.md`](architecture.md) | Repository layout, module graph, unity build model, threading, frame loop, and coordinate spaces. |
| [`docs/build.md`](build.md) | Toolchain, external dependencies, embedded resource pipeline (`#embed`), and Make targets. |
| [`docs/style.md`](style.md) | C23, GLSL, Makefile, and Python script style conventions plus recommended modern C/GCC idioms. |
| [`docs/visual.md`](visual.md) | UI visual language, dark drafting-table tokens, typography, density, and LLM UI anti-pattern checklist. |
| [`docs/copy.md`](copy.md) | Documentation writing and maintenance rules (this file). |
| [`docs/adr/index.md`](adr/index.md) | Append-only Architecture Decision Records (rationale, rejected options, and offline HTML UI mocks in `docs/adr/mocks/`). |
| [`docs/todo.md`](todo.md) | Actionable backlog of build blockers, audited bugs, cleanup items, and roadmap tasks. |
| [`docs/perf_log.md`](perf_log.md) | Per-checkpoint benchmark impact ledger across dGPU, real-map, iGPU, `llvmpipe`, and CPU tiers. |
| [`docs/ideas.md`](ideas.md) | Parked speculative ideas and design notes with trigger conditions and caveats. |
| [`algos/index.html`](../algos/index.html) | Index of offline visual learning guides (inline SVGs + MathML, shared `algos.css` + `highlight.js`, validated by `scripts/algos.py`) for geometry, rendering, and shader algorithms (`algos/*.html`). |
| `src/*.md` | Per-module fast-orientation guide: file table, core types, data flow, and sharp edges. |
| [`test/testing.md`](../test/testing.md) | Test isolation, parameterized `check_*` conventions, fuzz/AFL harness, and Valgrind usage. |
| [`res/res.md`](../res/res.md) | Inventory, formats, and licensing of embedded fonts, UI icons, shaders, and texture constraints. |
