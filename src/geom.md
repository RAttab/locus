# Geom — 2D Geometry & Polygons

`src/geom.{h,c}` provides a standalone 2D geometry unity translation unit depending only on `common` and `utils`. It has zero OpenGL or UI coupling and implements robust geometric primitives, curve flattening, polygon offset extrusion, earcut triangulation, and Martinez-Rueda-Feito boolean operations.

## File & API Summary

| Header / Source | Core Types & Functions | Description |
| :--- | :--- | :--- |
| `src/geom/types.h` | `struct pt2`, `struct rect2`, `geom_default_tol` | Basic 2D point (`x`, `y`), bounding box (`x0`, `y0`, `x1`, `y1`), vector math (`pt2_add`, `pt2_sub`, `pt2_dot`, `pt2_cross`, `pt2_orient`), and rectangle queries (`rect2_contains`, `rect2_intersects`). |
| `src/geom/curve.{h,c}` | `curve_bulge_to`, `curve_quad_to`, `curve_cubic_to`, `curve_catmull_rom`, `curve_ellipse`, `curve_*_split` | Iterative adaptive curve flattening with sagitta tolerance <= `tol`, Catmull-Rom spline conversion, ellipse tessellation, and exact parameter `t` splitters. |
| `src/geom/path.{h,c}` | `struct path`, `struct path_mesh`, `struct path_vert`, `path_extrude`, `path_extrude_opts` | Open/closed paths with bulges, quadratic, and cubic segments; stroke extrusion with miter/bevel/round joins, butt/square/round caps, and center/left/right alignments. |
| `src/geom/poly.{h,c}` | `struct poly`, `struct poly_ring`, `enum poly_ring_role`, `poly_add_*`, `poly_contains`, `poly_extrude_rings` | Multi-ring polygons with automatic or explicit outer (CW) and hole (CCW) ring roles, shape/ring builders, containment tests, and ring stroke extrusion. |
| `src/geom/tri.{h,c}` | `poly_triangulate` | Morton Z-order earcut triangulation supporting complex polygons with islands and holes into `struct poly_mesh`. |
| `src/geom/bool.{h,c}` | `enum poly_bool_op`, `poly_bool`, `poly_clean` | Martinez-Rueda-Feito quantized `2^30` integer sweep-line boolean operations (union, intersection, difference, xor) and self-intersection cleanup using `__int128` exact predicates. |

## Data Flow & Invariants

1. **Winding**: Y-down coordinate space (+X right, +Y down). Outer boundary rings are CW (positive signed area); hole rings are CCW (negative signed area).
2. **Tolerance**: Adaptive subdivision tests sagitta deviation against `tol` (default `0.25`).
3. **Exact Booleans**: Coordinates are quantized to `2^30` fixed-point integers before running the sweepline intersection graph builder, using `__int128` for exact orientation and intersection predicates.

## Testing & Fuzzing

Tested via `test/geom_test.c` (`make test-geom`), covering types, curve flattening, path extrusion, polygon queries, triangulation, and boolean operations, including PRNG fuzz suites (`curve_fuzz`, `path_fuzz`, `tri_fuzz`, `bool_fuzz`).

See visual references in [`../algos/index.html`](../algos/index.html).
