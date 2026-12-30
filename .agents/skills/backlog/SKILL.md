---
name: backlog
description: Adds, updates, or promotes actionable TODO items in `docs/todo.md` and parked IDEA notes in `docs/ideas.md` following Locus's stage, tier-tag, and documentation conventions. Use whenever the user asks to add a TODO, record an idea, reorganize the backlog, or promote an idea into the roadmap.
---

# Backlog (`todo.md` & `ideas.md`)

Maintain Locus's actionable execution backlog (`docs/todo.md`) and parked design
notes (`docs/ideas.md`) cleanly without mixing committed work and speculative ideas.

## Where Does It Belong?

| File | Use For | Rule of Thumb |
| :--- | :--- | :--- |
| [`docs/todo.md`](../../../docs/todo.md) | Actionable bugs, features, refactors, and roadmap milestones we intend to build. | "We will do this; put it in the ordered plan." |
| [`docs/ideas.md`](../../../docs/ideas.md) | Speculative designs, ergonomic shortcuts, or optimizations to revisit only if a concrete pain point appears. | "Good to remember; don't build unless triggered." |

If the user's intent is ambiguous between TODO and IDEA, ask before choosing.

## Adding a TODO Item (`docs/todo.md`)

1. **Choose the right stage**:
   - Append to an existing `## <Stage> — <Summary>` section when the item belongs to
     that body of work.
   - Otherwise create a new stage section in dependency order. `<Stage>` must be a
     single short word — it becomes the lowercase git branch name (`<stage>`) and
     commit prefix (`<Stage>: ...`).
2. **Assign an execution tier tag** (required for active/upcoming stages; optional
   for high-level parked roadmap bullets):
   - **`[design]`** (`Gemini Carbon (High)` for algorithmic/shader/concurrency/cross-cutting
     architecture; `flash` for pattern-following UI/CRUD specs): Design spec, API
     header, or tradeoff decision requiring human approval before coding.
   - **`[neon]`** (`flash`): Nontrivial C implementation, build/Makefile wiring, bug
     fixes, tests, and mutation verification.
   - **`[hydrogen]`** (`flash_lite`): Pure mechanical deletions, include sweeps,
     renames, syntax/attribute passes, or formatting.
3. **Write a crisp, high-signal entry**:
   - Start with `- **` [tier]` <Short title> (`<mod/file>`)**:` (or `- **<Short
     title>**:` in parked roadmap sections).
   - Name concrete files, modules, or symbols in backticks (use relative Markdown
     links like `../src/...` when pointing to specific files).
   - State the concrete goal, constraints, or acceptance criteria — avoid vague reminders.
   - Keep prose terse, present-tense, and wrapped at ~80 columns (see `docs/copy.md`).
4. **Template**:
   ```markdown
   ## <Stage> — <Short Stage Summary>

   - **`[design]` <Architectural decision or API spec>**:
     - Review [`src/<mod>/<file>.h`](../src/<mod>/<file>.h) and evaluate
       <option A> vs. <option B> for <goal>.
     - Settle concrete header spec and follow up with `[neon]` items.
   - **`[neon]` <Concrete implementation task> (`<mod>/<comp>`)**:
     - Implement <behavior> in `src/<mod>/<comp>.{h,c}` with isolated unit tests
       in `test/<mod>/<comp>_test.c`.
   ```
5. **Completion cleanup**: Remove items from `docs/todo.md` as they land; delete the
   entire `## <Stage>` section (and its `---` separator) once empty.

## Adding an IDEA Item (`docs/ideas.md`)

1. Append a new `---` separator and `## <Descriptive Title>` section at the end of `docs/ideas.md`.
2. Open with a single-sentence **trigger condition** ("If X grows tedious..." or "If
   profiling shows Y...").
3. Include two concrete bullets so future sessions don't re-derive the design from scratch:
   - **`- **Mechanism**:`** Concrete sketch naming the affected structs, functions,
     and relative file links (`[`src/...`](../src/...)`).
   - **`- **Caveats to account for**:`** Nested bullets covering edge cases,
     memory/ABI/UB risks, bloat, or interactions with existing patterns.
4. **Template**:
   ```markdown
   ---

   ## <Descriptive Idea Title>

   If <concrete trigger or pain point arises>:

   - **Mechanism**: <Concrete design sketch referencing [`src/...`](../src/...)>.
   - **Caveats to account for**:
     - **<Risk / edge case>**: <Why it matters and how to handle it>.
     - **<Tradeoff>**: <Cost vs. benefit to re-check before adopting>.
   ```

## Promoting or Demoting Items

- **Idea → TODO**: Distill the entry from `docs/ideas.md` into a `[design]` or
  `[neon]` item in the right `docs/todo.md` stage (retaining key caveats as
  constraints) and delete the promoted section from `docs/ideas.md`.
- **TODO → Idea**: Move speculative or deferred items out of `docs/todo.md` into
  `docs/ideas.md` with an explicit trigger condition and caveats.

## Verification

1. Verify every relative Markdown link (`../src/...`, `../docs/...`) resolves to an existing file.
2. Confirm formatting matches `docs/copy.md` (~80-column prose wrapping, GFM
   bullets, terse present tense, no stray empty stage sections).
