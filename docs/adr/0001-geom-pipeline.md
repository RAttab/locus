# ADR-0001: Standalone `geom` 2D Geometry & Exact Boolean Pipeline

| Field | Value |
| :--- | :--- |
| **Date** | 2026-12-03 |
| **Status** | Accepted |
| **Modules** | [`src/geom.md`](../../src/geom.md), `src/engine/render_mesh.c`, [`algos/index.html`](../../algos/index.html) |

## Context

Locus needs robust 2D curves, offset path strokes, multi-ring polygons with
holes/islands, triangulation, and union/subtract/intersect boolean operations
for areas, walls, and paths. Naive floating-point polygon clipping fails under
collinear overlaps, tiny slivers, and near-tangent crossings, and coupling
geometry math to OpenGL prevents isolated AFL++ fuzzing.

## Decision

1. **Zero-GPU standalone unity TU (`src/geom.{h,c}`)**: Depends strictly on
   `common` and `utils` so every algorithm runs deterministically in unit,
   sanitizer, Valgrind, and AFL++ harnesses without a GL context.
2. **Unified 32-byte CPU `struct mesh`**: Shared output for both path extrusion
   (`edge_aa = true`) and earcut polygon triangulation (`edge_aa = false`), with
   planar `[0..1]` and world-tiled rotated UV projection (`mesh_uv()`).
3. **Adaptive curve flattening (`geom/curve`)**: Iterative sagitta-bounded
   subdivision (`tol = 0.25` default) for circular bulges, quadratic/cubic
   Beziers, Catmull-Rom splines, and ellipses.
4. **Eberly earcut triangulation (`geom/poly_tri*.c`)**: Rightmost-first hole
   bridging + Morton Z-order spatial hashing + 3-pass degenerate recovery.
5. **Exact quantized Martinez-Rueda-Feito booleans (`geom/bool*.c`)**: Dyadic
   `bool_grid` quantization to `[-2^30, +2^30]` with `__int128` orientation and
   intersection predicates, 2-stage hot-pixel snap rounding, augmented `avlx`
   sweep, and sharpest-turn contour chaining.
6. **Phase-split internal decomposition**: Split monolithic math files into
   phase files (`bool_{quant,node,sweep,chain}.c`, `poly_tri_{bridge,ear}.c`)
   and shared `geom/util.c` helpers while keeping public headers stable.

## Options Considered

- **Pure `double` floating-point booleans**: Rejected; prone to topological
  inversions and non-terminating contour chaining on coincident edges and
  fuzz-generated near-collinear inputs.
- **External C++ library (Clipper2 / CGAL)**: Rejected; violates Locus's pure
  C23 single-binary, zero-C++ dependency architecture.
- **Embedding triangulation/clipping inside `engine`**: Rejected; blocks fast
  headless AFL++ fuzzing and couples editor domain geometry to rendering.

## Consequences

- `geom` achieves millions of crash/hang-free AFL++ executions across curves,
  paths, triangulation, and booleans (`make afl-geom`).
- `editor` can consume exact booleans and live meshes directly in `double`
  grid-cell coordinates without GL dependencies.
