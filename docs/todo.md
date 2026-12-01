# Working List & Backlog (`todo.md`)

Ordered execution plan to shore up Locus's foundations before building the map
editor. Each stage heading starts with its shorthand (`Build`, `Utils`,
`Normalize`, `UI`, `Engine`, `Tests`, `Docs`), used as the branch name (lowercase) and
commit prefix (`<Stage>: ...`). Remove items once completed (delete the stage
section when empty). Tasks are tagged by execution tier (see
[`AGENTS.md`](../AGENTS.md) for subagent routing):

- **`[hydrogen]`** (`flash_lite`): Pure mechanical deletions, include sweeps,
  renames, syntax/attribute passes, and formatting runs.
- **`[neon]`** (`flash`): Nontrivial C implementation, build/Makefile wiring,
  bug fixes, unit test authoring, and mutation verification.
- **`[design]`** (`pro` / Carbon `high`): Architectural spike, API header spec,
  or naming table settled with human approval before handing implementation off
  to `[neon]` or `[hydrogen]`.

---

## Utils — Growable Array / Buffer Utility

- **`[design]` -> `[neon]` Add reusable growable array helper in `src/utils/`**:
  - Replace repeated manual `{ data, len, cap }` doubling/reserve boilerplate
    (e.g., `fonts.glyphs`, `fonts.atlas.scratch`, `render_buffer`, `ui_list`,
    `ui_tree`, `ui_tabs`) with a type-safe in-place growable array/reserve
    utility in `src/utils/` (distinct from FAM-based `vec*`), with unit tests
    and migration of existing call sites.

---

## Tests — Granular Test Cases & Fuzzing Utilities

- **`[neon]` Split monolithic test cases into per-function unit tests**:
  - Break up oversized `test/<mod>/*_test.c` cases so each test function
    targets a single function of the component under test (keeping multi-call
    behavioral tests where cross-function invariants matter), and document the
    guideline in [`test/testing.md`](../test/testing.md).

- **`[design]` -> `[neon]` Add fuzzing utilities to `test/test.{h,c}` & fuzz tests**:
  - Add reusable deterministic-seed fuzz helpers in `test/test.{h,c}` (e.g.,
    CLI `--seed` / `--iters` flags, random byte/string/range generators, and
    automatic seed/reproducer printing on failure).
  - Add targeted fuzz cases for parsers, serializers, and stateful containers
    (`str`, `token`, `config`, `save`, `htable`, `hset`, `bits`, `heap`,
    `ring`, `ui_input`, `ui_focus`).

---

## Docs — Agent Skills & Pre-Editor Doc Sync

- **`[hydrogen]` Add workspace skills & refresh docs**:
  - Create `.agents/skills/<name>/SKILL.md` runbooks (`new-test`, `add-resource`,
    `new-view`) matching the finalized test harness, `#embed`, and `ux` patterns.
  - Update `AGENTS.md`, `docs/*.md`, and `src/*.md` to reflect all
    completed foundation changes (sound/net/symbol/res.S removal, `utils.h`,
    windowed render-on-demand engine, flexible fonts).

---

## Editor — Locus Editor Roadmap (Post-Foundation)

*Parked until foundation stages (`Build` through `Docs`) are complete:*

- **User config & window state persistence (`~/.locus/config`)**: Save and
  restore window position, size, maximized/windowed state, and monitor across
  sessions using `utils/config` so Locus re-opens where it was last closed
  (with safe clamping when monitors change).
- **Grid + print DPI coordinate system (`editor/coord`)**: Replace Legion's
  `top.area.sector` `struct coord` (`src/editor/coord.{h,c}`, including its
  `1 <<` shift-width and half-open/closed rect bugs) with a print-map coordinate
  model based on grid squares and target DPI.
- **Spatial index (`qtree`)**: Repair or rewrite uncompiled
  `src/utils/qtree.{h,c}` around the new coordinate system with isolated unit
  tests.
- **Canvas & viewport (`editor` + `ux_view_editor`)**: Panning,
  cursor-anchored zoom, grid overlay, and world <-> screen projection.
- **Layer management**: Ordered layer stack + inspector panel (visibility,
  lock, opacity, reordering, groups).
- **Assets database**: Built-in + `~/.locus` asset scanner/index, dynamic
  texture loading, and searchable browser panel.
- **Core map primitives & tools**:
  - **Areas** (polygon/rect/freeform rooms & terrain, textured fills)
  - **Lines** (walls, paths, variable-width textured strokes, occluder flags)
  - **Objects** (transformed stamp instances)
  - **Texts** (scalable map labels & annotations)
  - **Lighting & Shadows** (light sources, 2D visibility/shadow casting, falloff)
- **Save format (`docs/format.md`), undo/redo, & export**: Specify `.locus`
  binary schema in `docs/format.md`, wire command history + toolbar New/Open/Save,
  and implement print-DPI PNG + VTT wall/light export.
