# ADR-0009: Live Parametric Areas, Universal Select & Direct Curve Handles

| Field | Value |
| :--- | :--- |
| **Date** | 2026-12-14 |
| **Status** | Accepted |
| **Modules** | [`docs/project.md`](../project.md), [`docs/chrome.md`](../chrome.md), `src/editor/`, `src/geom/` |
| **Mocks** | [`mocks/0009-area-curve-handles.html`](mocks/0009-area-curve-handles.html) |

## Context

In mapmakers like Dungeondraft, editing a room's outline after placing floors,
walls, borders, and scattered debris forces manual redrawing across every
primitive—and explicit per-tool `[Add | Edit]` mode switches cause frequent
mode errors. Curve editing across Areas, Walls, and Paths also needed a unified
mouse-centric grammar without sub-mode clutter.

## Decision

1. **Areas as the sole abstract primitive with Live Parametric Extrusions**:
   - Areas are multi-ring closed curved shapes (holes, islands, `New`/`Union`/
     `Subtract`/`Intersect` via `geom/bool`, created via `Rect`/`Ellipse`/
     `Poly`/`Freehand`) not bound to any single layer.
   - Each Area owns an ordered list of **live operations** targeting specific
     layers: **Extrude Floor** (all or `Shift+Click` non-hole regions),
     **Scatter Objects** (multi-asset palette, deterministic PRNG seed,
     density/spread/jitter/perimeter-overlap), and perimeter **Extrude Walls /
     Paths** (all or `Shift+Click` rings/edges).
   - Reshaping an Area updates all attached outputs in real time; any operation
     can be **Detached / Baked** into standalone Walls/Paths/Objects at any
     time.
   - Optional **`Interior / Roofed`** flag automatically feeds `engine/light`'s
     `roof_mask` (blocking sun and switching to indoor ambient).
2. **Universal `Select` (`V`) + Context-Smart `Area` (`A`)**
   ([Mock, Option A](mocks/0009-area-curve-handles.html)):
   - `Select` (`V`) picks, moves, marquee multi-selects, groups, and inspects
     any unlocked item; double-click enters node/curve editing.
   - In `Area` (`A`), a newly drawn Area remains selected with live handles
     immediately draggable, while dragging empty space applies the active
     boolean (`Shift+Drag` Union, `Alt+Drag` Subtract; `Esc` deselects to start
     a fresh Area). Standalone `Wall` (`W`) and `Path` (`P`) draw directly with
     live textured preview.
3. **Unified hover-revealed Direct Curve Handles**
   ([Mock](mocks/0009-area-curve-handles.html)):
   Shared identically across Areas, Walls, and Paths with zero curve sub-modes:
   - Vertex dot: drag moves; `Del` deletes; double-click toggles sharp ↔ smooth.
   - Inner corner ring: drag inward rounds/fillets corner with live radius.
   - Edge midpoint diamond: drag bulges into a circular arc; double-click flats.
   - Off-center edge: drag bends into a Bezier (exposing tangent handles);
     double-click inserts a vertex.
   - Per-shape **Catmull-Rom** toggle keeps all vertices C¹-tangent; crossing
     segments highlight immediately in `status.error` red (`#EB6B6B`).

## Options Considered

- **One-shot baked extrusions (or baked scatter only)**: Rejected; loses the
  core benefit of abstract Areas when revising room shapes.
- **Explicit per-tool `[Add | Edit]` mode toggle**
  ([Mock, Option B](mocks/0009-area-curve-handles.html)): Rejected; adds
  mode-switching friction and hinders moving mixed room items together.
- **Always-modaless per tool without `Select`**
  ([Mock, Option C](mocks/0009-area-curve-handles.html)): Rejected; drawing a
  new overlapping Area inside an existing one accidentally selects the old one.

## Consequences

- Reshaping a dungeon room updates its floor, walls, border path, rubble
  scatter, and `roof_mask` simultaneously in real time.
- Portals placed on live Area walls must anchor parametrically along wall rings so
  they survive non-destructive edits cleanly (see
  [ADR-0011](0011-walls-portals-props-and-text.md)).
