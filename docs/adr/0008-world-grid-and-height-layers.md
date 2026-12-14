# ADR-0008: `double` Grid-Cell World Space & Height-Class Layer Model

| Field | Value |
| :--- | :--- |
| **Date** | 2026-12-14 |
| **Status** | Accepted |
| **Modules** | [`docs/project.md`](../project.md), `src/editor/` |

## Context

Locus inherited Legion's 32-bit `TT.AA.SSSS` `struct coord` space, which is
unsuited to tabletop grid + print-PPI map authoring. Additionally, battlemaps
often contain hundreds of props, and managing shadow heights per individual
object becomes tedious unless heights are structured cleanly at the layer level.

## Decision

1. **IEEE-754 `double` grid-cell world coordinates**:
   - `1.0` equals one square cell side or one hex flat-to-flat width, matching
     `geom`'s `double` `struct pt` and `engine/light`'s grid-unit heights
     directly with zero unit conversions.
   - `GridPPI` is set upfront from presets (ANSI `18×24"`, `24×36"`, `36×48"` at
     70 PPI; A4–A1; 1"=5ft; VTT presets) and remains mutable anytime without
     re-quantizing or degrading geometry.
   - Supports **Square** (default), **Pointy-top Hex**, and **Flat-top Hex**
     grids with configurable sub-grid snap divisions (`1`, `1/2`, `1/4`, hex
     centers/edges/vertices).
   - `[0..W] × [0..H]` defines the grid/print frame; overhanging art is allowed
     during editing (clipped on export), and maps support non-destructive
     **4-edge Expand / Crop**.
2. **Cross-OS deterministic float persistence**: `.locus` serialization must
   use locale-independent C-locale exact IEEE-754 round-trip formatting and
   parsing so maps open identically across machines and future OS ports.
3. **Strictly layer-driven shadow heights (height-class layers)**:
   - Layers act as **height classes** (e.g., Floors `0.0`, Ground `0.0`,
     Chairs `0.5`, Tables `1.0`, Tall Props `2.5`, Walls `∞`, Canopy `3.5`).
   - All objects on a layer share that layer's height—no per-object height
     overrides—so adjusting one slider updates shadows for an entire height
     class (e.g., every table) at once.
   - Walls retain an **Infinite vs. Layer height** toggle; Lights remain
     level-global with their own explicit height `z`.
   - The full list of layer shadow heights is exposed directly inside the
     **Lighting (`L`)** drawer so all lighting and shadow tuning happens in one
     place.

## Options Considered

- **Integer sub-pixel coordinates baked from initial `GridPPI`**: Rejected;
  changing print/export PPI later would rescale or drift existing vertices.
- **Square-only v1 (deferring hex grids)**: Rejected; designing square and
  pointy/flat hex grid transforms into `editor/grid` from the start avoids
  baked-in square assumptions.
- **Layer default height + per-object height overrides**: Initially recommended
  to avoid splitting furniture across layers, but **rejected by the user**
  because per-object height tuning across hundreds of props quickly becomes
  unmanageable—height-class layers make batch shadow tuning faster and cleaner.

## Consequences

- `editor/coord.{h,c}` will be retired in favor of `editor/grid.{h,c}` and
  `double` `struct pt` / `struct bbox` world math.
- Default layer templates (configurable globally in Preferences) should ship
  with sensible TTRPG height classes out of the box.
