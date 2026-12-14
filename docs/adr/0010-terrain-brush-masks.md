# ADR-0010: Stacked Per-Layer `R8` Soft-Mask Terrain Brush

| Field | Value |
| :--- | :--- |
| **Date** | 2026-12-14 |
| **Status** | Accepted |
| **Modules** | [`docs/project.md`](../project.md), `src/editor/brush.*`, `src/engine/` |
| **Mocks** | [`mocks/0010-terrain-brush.html`](mocks/0010-terrain-brush.html) |

## Context

Areas handle crisp geometric and curved shapes, but outdoor and weathered maps
need soft, pressure-like feathered transitions between floor materials (grass →
dirt → mud → cobblestone, plus moss, puddles, snowdrifts, and scorch marks over
existing floors). The vision draft left the brush architecture open.

## Decision

1. **Stacked per-layer `R8` alpha masks**
   ([Brush Mock, Option A](mocks/0010-terrain-brush.html)):
   - Each painted `floor` asset owns a lightweight sparse/tiled GPU `R8` alpha
     mask (`16–32 px/grid-cell`, compressed as lossless WebP inside `.locus`) on
     its assigned Layer, composited via a world-tiled floor shader.
   - Removes any fixed 4-terrain slot limit per level and allows soft materials
     (moss, ash, puddles, snow) to be painted *above* stone floors on upper
     layers while honoring full Layer Z-order.
2. **Pressure-like brush ergonomics**:
   - Modes: **Paint**, **Erase** (`Alt+Drag`), and **Smooth**.
   - Controls: **Radius**, **Softness / Feather** (visualized by a dual-ring
     cursor showing outer radius and inner core), **Strength / Flow** (gradual
     build-up per stroke, compatible with stylus pressure later), and optional
     **Organic Noise Edge** to break up circular spray-paint artifacts.
3. **Complemented by `Area` Freehand mode**: Organic outlines that still need
   live extruded walls/paths (e.g., caves, rivers) use the `Freehand` shape
   mode inside `Area` (`A`), keeping `Brush` (`B`) focused purely on soft floor
   blending.

## Options Considered

- **Fixed 4-slot ground splatmap (`RGBA8` weight texture)**
  ([Brush Mock, Option B](mocks/0010-terrain-brush.html)): Rejected; imposes
  Dungeondraft's 4-terrain-per-level cap and restricts soft blending strictly to
  the bottom ground plane.
- **Pure vector freehand polygons**
  ([Brush Mock, Option C](mocks/0010-terrain-brush.html)): Rejected; produces
  hard cut-out contours instead of gradual airbrush blending and explodes vertex
  count during painterly strokes.

## Consequences

- Requires a compact GLSL 450 masked-floor compositing shader and coalesced
  tile-delta undo records for brush strokes.
- Sparse `R8` masks compress to only a few kilobytes in lossless WebP inside
  `.locus` saves.
