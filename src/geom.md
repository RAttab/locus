# Geom — 2D Geometry & Polygons

`src/geom.{h,c}` provides a standalone 2D geometry unity translation unit depending
only on `common` and `utils`. It has zero OpenGL or UI coupling and implements
robust geometric primitives, a dynamic AABB spatial index, curve flattening, polygon
offset extrusion, earcut triangulation, Martinez-Rueda-Feito boolean operations, and
CPU 2D visibility polygons.

## File & API Summary

| Header / Source | Core Types & Functions | Description |
| :--- | :--- | :--- |
| `src/geom/types.h` | `struct pt`, `struct bbox`, `struct geom_seg_frame`, `geom_pt_seg_frame`, `geom_transform_pose`, `geom_default_tol`, `geom_segs_strict_cross`, `geom_segs_intersect`, `geom_clip_seg_bbox` | Basic 2D point (`x`, `y`), bounding box (`x0`, `y0`, `x1`, `y1`), vector math (`pt_add`, `pt_sub`, `pt_mid`, `pt_madd`, `pt_polar`, `pt_rot`, `pt_rot_around`, `pt_dot`, `pt_cross`, `pt_orient`), pose transform around pivot (`geom_transform_pose`), bbox helpers (`bbox_eq`, `bbox_valid`, `bbox_perim`, `bbox_center`, `bbox_half`, `bbox_from_pts_stride`, `bbox_contains`, `bbox_contains_bbox`, `bbox_intersects`, `bbox_pad`, `bbox_shift`, `bbox_delta`, `bbox_dist`, `bbox_dist2`), segment projection (`geom_pt_seg_frame`), segment-vs-bbox clipping (`geom_clip_seg_bbox`), and segment intersection predicates (`geom_segs_strict_cross`, `geom_segs_intersect`). |
| `src/geom/bvh.{h,c}` | `struct bvh`, `struct bvh_bulk_item`, `bvh_node`, `bvh_init`, `bvh_reserve`, `bvh_build_bulk`, `bvh_insert`, `bvh_update`, `bvh_remove`, `bvh_shift`, `bvh_query_*`, `bvh_validate` | Pool-backed dynamic 2D AABB tree with fat vs. tight AABBs, `2x` velocity prediction, min-heap branch-and-bound SAH half-perimeter insertion, `bvh_build_bulk()` O(n log n) longest-axis median bulk construction, single-rotation height balancing, and zero-alloc stack queries (`pt`, `bbox`, `radius`, `nearest`). |
| `src/geom/util.c` | `geom_norm_*`, `geom_ray_cross_x`, `geom_ring_*`, `geom_segs_*`, `geom_clip_seg_bbox`, `geom_pt_in_tri*`, `geom_arc_steps`, `geom_noise_fbm2` | Shared math/predicate/ring utilities: normalization frames, half-open ray crossings, multi-slab interior-point probing, even-odd ring classification, public/internal segment & triangle predicates, Liang-Barsky segment-vs-bbox clipping (`geom_clip_seg_bbox`), sagitta arc step sizing, and deterministic 2-octave Stafford-Mix13 value-noise fBm (`geom_noise_fbm2`). |
| `src/geom/mesh.{h,c}` | `struct mesh`, `struct mesh_vert`, `struct mesh_tile`, `mesh_free`, `mesh_clear`, `mesh_uv` | Unified 40-byte CPU triangle mesh (`verts`, `elems`, `edge_aa`, `proj_v`) with per-vertex projective `q` weight for tapered ribbons and `mesh_uv()` planar `[0..1]` bbox / rotated repeating world-space tile UV projection. |
| `src/geom/curve.{h,c}` | `curve_bulge_to`, `curve_quad_to`, `curve_cubic_to`, `curve_catmull_handle`, `curve_catmull_rom`, `curve_ellipse`, `curve_*_split`, `curve_simplify_{open,closed}` | Iterative adaptive curve flattening with sagitta tolerance <= `tol`, Catmull-Rom handle & spline conversion, ellipse tessellation, exact parameter `t` splitters, and iterative Ramer–Douglas–Peucker open-arc & antipodal closed-loop simplification (`algos/curves.html#rdp`). |
| `src/geom/path.{h,c}`, `path_{prep,plan,join}.c` | `struct path`, `path_extrude`, `path_extrude_opts`, `path_end_opts`, `path_extrude_diag` | Phase-split open/closed paths and arc-length-ordered stroke extrusion (`path.c`: public `struct path` builders, core extrusion structs, shared vertex/arc/UV emitters, projective taper-triangle & segment quad emitters, and `path_extrude` entrypoints; `path_prep.c`: dedup, taper splitting, initial segment quads & square caps; `path_plan.c`: half-plane/inner-quad predicates, symmetric inner-rail budget allocation & scale-invariant self-overlap diagnostics; `path_join.c`: single-point/round caps, 180° reversal rounds, inner-corner clamping & miter/bevel/round joins). |
| `src/geom/poly.{h,c}` | `struct poly`, `struct poly_ring`, `struct poly_ring_meta`, `struct poly_ring_view`, `poly_classify`, `poly_add_*`, `poly_contains`, `poly_ring_dist`, `poly_edge_dist`, `poly_rings_intersect`, `poly_ring_intersects_poly`, `poly_rings_share_edge`, `poly_rings_match`, `poly_extrude_rings` | Multi-ring polygons with automatic or explicit outer (CW) and hole (CCW) ring roles, even-odd ring classification (`poly_classify`), shape/ring builders, containment tests, closed-ring / multi-ring edge distance (`poly_ring_dist`, `poly_edge_dist`), edge-intersection / shared-edge / symmetric-match predicates, and ring stroke extrusion. |
| `src/geom/poly_tri_{bridge,ear}.c`, `poly_tri.c` | `poly_triangulate` | Phase-split earcut triangulation (`poly_tri_bridge.c`: shared ring/node pool + Eberly rightmost-first hole bridging; `poly_tri_ear.c`: Morton Z-order + 3-pass recovery; `poly_tri.c`: sanitization, role/parent hierarchy, convex fast-path) into `struct mesh` (`edge_aa = false`). |
| `src/geom/bool_{quant,node,sweep,chain}.c`, `bool.{h,c}` | `enum poly_bool_op`, `poly_bool`, `poly_clean` | Phase-split Martinez-Rueda-Feito booleans (`bool_quant.c`: dyadic `bool_grid { center, step, inv_step }` `2^30` quantization + `__int128` predicates; `bool_node.c`: 2-stage `__int128` hot-pixel snap rounding; `bool_sweep.c`: augmented `utils/avlx.h` classification sweep; `bool_chain.c`: sharpest-turn contour chaining; `bool.c`: entrypoints). |
| `src/geom/poly_sweep.c` | `poly_sweep_disk`, `struct poly_roughen_opts`, `poly_roughen` | Polyline-disk Minkowski sum via spine RDP, convex capsule tessellation, and balanced binary-tree `poly_bool_union` reduction (preserving holes), plus outward-normal `geom_noise_fbm2()` boundary roughening and `poly_clean()` (`algos/polygons.html#sweep-roughen`). |
| `src/geom/vis.h`, `vis_prep.c`, `vis_node.c`, `vis_sweep.c`, `vis.c` | `struct vis_seg`, `vis_seg_arr`, `struct vis_opts`, `vis_seg_add*`, `vis_poly` | Phase-split CPU 2D angular-sweep visibility polygons (`vis_prep.c`: enclosure construction, `double` forward-error-filtered 113-bit `_Float128` predicates, pairwise crossings, and reference-ray splitting; `vis_node.c`: iterative X-sweep noding, hot-point Iterated Snap Rounding, and conditional post-`+u_min` snap check; `vis_sweep.c`: `utils/avlx.h` active sweep, precomputed half-plane event sort, batch-by-ray emission, star ring simplification; `vis.c`: world-space DP ring repair, cone wedges, and `vis_poly` entrypoints). |

## Data Flow & Invariants

1. **Winding**: Y-down coordinate space (+X right, +Y down). Outer boundary rings
   are CW (positive signed area); hole rings are CCW (negative signed area).
2. **Tolerance**: Adaptive subdivision tests sagitta deviation against `tol` (default `0.25`).
3. **Exact Booleans**: Coordinates are quantized onto a dyadic
   `bool_grid { center, step, inv_step }` in `[-2^30, +2^30]` fixed-point integers
   before running the sweepline intersection graph builder, using `__int128` for
   exact orientation and intersection predicates.

## Testing & Fuzzing

Tested via `test/geom_test.c` (`make test-geom`), covering types, dynamic BVH, curve
flattening, path extrusion, polygon queries, triangulation, boolean operations, and
visibility polygons, including PRNG/AFL++ fuzz suites (`bvh_fuzz`, `curve_fuzz`,
`path_fuzz`, `tri_fuzz`, `bool_fuzz`, `vis_fuzz`).

See visual references in [`../algos/index.html`](../algos/index.html).
