/* bool.c
   Rémi Attab (remi.attab@gmail.com), 05 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Martinez-Rueda-Feito 2D polygon boolean operations & self-intersection cleanup:
//   0. Quantize A and B onto a [-2^30, +2^30] integer grid and orient rings
//      (outer CW area2 > 0, hole CCW area2 < 0 in Y-down) into p0 < p1 segments.
//   1. Noding (bool_node_all): two-stage hot-pixel snap rounding (Hobby/Halperin-
//      Packer ISR) — collect all endpoints and exact crossings without mutating
//      segments, then snap every edge traversing an open 1x1 hot pixel in batch.
//   2. Classification (bool_classify_sweep): static sweep over noded segments
//      accumulating per-polygon winding in an augmented AVL tree to evaluate
//      union / intersect / diff / xor (and poly_clean via self-union).
//   3. Contour chaining (bool_chain_contours): walk kept directed edges into
//      simple rings, resolving degree-4+ pinch corners via sharpest-turn order,
//      simplifying collinear vertices, and dropping sub-ULP slivers.
//
// References:
// - Martínez, Rueda & Feito (2009), "A new algorithm for computing Boolean
//   operations on polygons", Computers & Geosciences 35(6); Martínez, Ogayar,
//   Jiménez & Rueda (2013), "A simple algorithm for Boolean operations on
//   polygons", Advances in Engineering Software 64.
// - Hobby (1999), "Practical Segment Intersection with Finite Precision Output",
//   CGTA 13(4); Halperin & Packer (2002), "Iterated Snap Rounding", CGTA 23(2).
//
// See algos/booleans.html (Overview — 2D Polygon Boolean Operations (Union, Subtract, Intersect, XOR))
// and (1. Phase 1 — Two-Stage Hot-Pixel Snap Rounding (Noding)).


// -----------------------------------------------------------------------------
// poly_bool & poly_clean
// -----------------------------------------------------------------------------

// Hard cap on total noding splits (512^2 = 262,144; ~12 MiB of bool_seg).
// Matches the n_init <= 512 quadratic bound below so dense crossing grids or
// adversarial fuzz inputs fail cleanly instead of hanging or exhausting memory.
constexpr size_t bool_max_split_budget = 1u << 18;

static void bool_expand_poly_bounds(
        const struct poly *poly, struct bbox *bb, bool *any)
{
    if (!poly) return;
    for (size_t i = 0; i < poly->rings.len; ++i) {
        struct poly_ring r = poly->rings.v[i];
        if (r.len < 3) continue;
        bool ring_any = false;
        struct bbox rb = bbox_from_pts_stride(
                poly->verts.v + r.off, sizeof(poly->verts.v[0]), r.len, &ring_any);
        if (!ring_any) continue;
        *bb = *any ? bbox_union(*bb, rb) : rb;
        *any = true;
    }
}

static bool bool_poly_grid(
        const struct poly *a, const struct poly *b, struct bool_grid *grid)
{
    bool any = false;
    struct bbox bb = bbox_nil();
    bool_expand_poly_bounds(a, &bb, &any);
    bool_expand_poly_bounds(b, &bb, &any);
    return bool_grid_from_bbox(bb, any, grid);
}

static bool poly_bool_exec(
        const struct poly *a, const struct poly *b, enum poly_bool_op op, struct poly *out)
{
    if (!out) return false;
    if (!geom_poly_validate(a) || !geom_poly_validate(b)) {
        poly_clear(out);
        return false;
    }

    bool a_empty = (!a || !a->rings.len);
    bool b_empty = (!b || !b->rings.len);
    if ((a_empty && b_empty) ||
        (op == poly_bool_intersect && (a_empty || b_empty)) ||
        (op == poly_bool_diff && a_empty)) {
        poly_clear(out);
        return true;
    }

    struct bool_grid grid = {0};
    if (!bool_poly_grid(a, b, &grid)) {
        poly_clear(out);
        return true;
    }

    locus_cleanup(arr_cleanup) bool_seg_arr segs = {0};
    bool_emit_poly_segs(a, 0, grid, &segs);
    bool_emit_poly_segs(b, 1, grid, &segs);
    if (!segs.len) {
        poly_clear(out);
        return true;
    }

    size_t n_init = segs.len;
    size_t split_budget = (n_init > 512)
        ? bool_max_split_budget
        : locus_min(n_init * n_init + 4096, bool_max_split_budget);

    if (!bool_node_all(&segs, split_budget)) {
        poly_clear(out);
        return false;
    }

    locus_cleanup(arr_cleanup) bool_dir_arr dir_edges = {0};
    bool_classify_sweep(&segs, op, &dir_edges);

    locus_cleanup(poly_free) struct poly tmp = {0};
    bool_chain_contours(&dir_edges, grid, &tmp);

    poly_free(out);
    *out = tmp;
    tmp = (struct poly) {0};
    return true;
}

bool poly_bool(
        const struct poly *a, const struct poly *b, enum poly_bool_op op, struct poly *out)
{
    return poly_bool_exec(a, b, op, out);
}

bool poly_clean(const struct poly *in, struct poly *out)
{
    return poly_bool_exec(in, nullptr, poly_bool_union, out);
}
