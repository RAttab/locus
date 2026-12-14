# ADR-0004: Dark Drafting-Table Visual Language & Retained `ui_layout` DSL

| Field | Value |
| :--- | :--- |
| **Date** | 2026-12-08 |
| **Status** | Accepted |
| **Modules** | [`docs/visual.md`](../visual.md), [`src/ui.md`](../../src/ui.md), `src/engine/events.{h,c}` |
| **Mocks** | [`mocks/0004-ui-density.html`](mocks/0004-ui-density.html), [`mocks/0004-app-icon.html`](mocks/0004-app-icon.html) |

## Context

Locus's legacy Legion UI used ad-hoc cursor layout (`next_row`/`sep_col`),
per-widget style copies, and inconsistent spacing. Editor inspectors with 20–40
controls require a compact desktop aesthetic that steps back behind map art,
zero per-frame heap churn, and declarative layouts that stay readable in C.

## Decision

1. **Dark drafting-table palette & compact precision density**
   ([`docs/visual.md`](../visual.md), [Density Mock](mocks/0004-ui-density.html)):
   Neutral cool-graphite surfaces (`#111317`–`#242933`), `1px` SDF hairlines,
   sky-cyan (`#38BDF8`) focus/active states, warm amber (`#E5A028`) primary
   CTAs, tight `3px` radii, `26px` control height, `8px` panel padding (Option A
   in the density mockup), and strict bans on LLM UI anti-patterns (eyebrows,
   glows, cardception, emojis).
2. **Retained cached 2-pass `ui_layout_tree` with C DSL**:
   - Views declare widget hierarchy once in `init()` using block-scoped macros
     (`ui_layout_build`, `ui_col`, `ui_row`, `ui_grid`, `ui_section`, `ui_item`)
     with `locus_cleanup` unwinding.
   - `ui_layout_solve()` caches solved rects and skips work in `O(1)` unless
     dirty or resized, with zero steady-state per-frame heap allocations.
   - Layout tree automates rendering, cascading visibility, visual-order `Tab`
     cycling, hover tooltips, `.id` lookup for `ux_script`, and `ops->free`
     teardown.
3. **Zero-copy widget ergonomics**: Compound-literal opts constructors
   (`ui_button(...)`), shared `const` style pointers into `ui_st`, and borrowed
   `ui_str` strings.
4. **Hybrid overlay & popup ownership**: Fixed-depth `ui_overlay` stack +
   pointer capture (`ui_capture`). Stateful dialogs (`ui_dropdown`, `ui_color`,
   `ui_modal`, `ui_file_dialog`) are retained structs polled in `event()`;
   right-click context menus share one reusable `ui_menu` buffer with icons,
   shortcut hints, check/radio items, danger styling, and nested submenus.
5. **Precision widgets**: Unified Blender-style `ui_slider` (bounded fill bar
   and unbounded scrubber, `Shift` fine, `Ctrl` snap, click inline numeric
   edit); HSV SV-square + Hue/Alpha `ui_color` popover with curated domain
   presets (e.g., lighting tints); full desktop `ui_file_dialog` (Open/Save/
   Folder, Quick Places, sortable table, New Folder, overwrite confirm);
   `ui_splitter` and resizable (non-movable) side panels.
6. **Consumptive event polish**: Keep the 256-slot queue, add double/triple
   click counts to `ev_button` and concise match-and-consume helpers
   (`ev_click`, `ev_key_press`, `ev_foreach_*`).

## Options Considered

- **Balanced (`r=5px`, `h=30px`) or Ultra-Sharp (`r=0–1px`, `h=22px`) density**:
  Compared side-by-side in [`mocks/0004-ui-density.html`](mocks/0004-ui-density.html);
  Option A (`r=3px`, `h=26px`) gave the best density-to-legibility balance.
- **Single-pass stack combinators or per-frame immediate Flexbox**: Rejected;
  single-pass struggled with auto-aligned label/control grids, while per-frame
  rebuild sacrificed layout caching.
- **Callback-driven global popup/modal manager**: Rejected; breaks Locus's
  explicit polling C control flow.
- **Separate track-and-thumb slider + spinbox**: Rejected in favor of unified
  Blender-style numeric bars to save inspector space.
- **Movable/undockable tool panels**: Rejected; only modals are movable, while
  edge-anchored side drawers stay resizable.

## Consequences

- `ui` supports rich desktop tooling (virtualized `ui_tile_grid`, `ui_tree`,
  `ui_table`, `ui_file_dialog`) with zero steady-state per-frame allocations.
- All views share `ui_st` tokens, keeping visual consistency enforceable via
  headless `1x`/`2x` `ux_script` captures.
