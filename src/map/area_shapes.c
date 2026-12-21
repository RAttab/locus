/* area_shapes.c
   Rémi Attab (remi.attab@gmail.com), 21 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// shape builders
// -----------------------------------------------------------------------------

bool map_area_shape_rect(struct pt a, struct pt b, struct map_curve *out)
{
    if (!out) return false;
    map_curve_free(out);
    if (!pt_finite(a) || !pt_finite(b)) return false;

    double x0 = locus_min(a.x, b.x);
    double x1 = locus_max(a.x, b.x);
    double y0 = locus_min(a.y, b.y);
    double y1 = locus_max(a.y, b.y);
    if (!f64_is_pos(x1 - x0) || !f64_is_pos(y1 - y0)) return false;

    out->closed = true;
    map_curve_push(out, make_pt(x0, y0));
    map_curve_push(out, make_pt(x1, y0));
    map_curve_push(out, make_pt(x1, y1));
    map_curve_push(out, make_pt(x0, y1));
    return map_curve_valid(out);
}

bool map_area_shape_ellipse(struct pt a, struct pt b, struct map_curve *out)
{
    if (!out) return false;
    map_curve_free(out);
    if (!pt_finite(a) || !pt_finite(b)) return false;

    double x0 = locus_min(a.x, b.x);
    double x1 = locus_max(a.x, b.x);
    double y0 = locus_min(a.y, b.y);
    double y1 = locus_max(a.y, b.y);
    if (!f64_is_pos(x1 - x0) || !f64_is_pos(y1 - y0)) return false;

    double cx = 0.5 * x0 + 0.5 * x1;
    double cy = 0.5 * y0 + 0.5 * y1;
    double rx = 0.5 * x1 - 0.5 * x0;
    double ry = 0.5 * y1 - 0.5 * y0;
    if (!f64_all_finite(cx, cy) || !f64_is_pos(rx) || !f64_is_pos(ry))
        return false;

    // Classic 4-cubic-arc kappa = 4/3 * (sqrt(2) - 1) approximation in CW Y-down order.
    constexpr double k = 4.0 / 3.0 * (M_SQRT2 - 1.0);
    double kx = k * rx;
    double ky = k * ry;

    out->closed = true;
    map_curve_push(out, make_pt(cx, cy - ry));
    map_curve_push(out, make_pt(cx + rx, cy));
    map_curve_push(out, make_pt(cx, cy + ry));
    map_curve_push(out, make_pt(cx - rx, cy));

    for (size_t i = 0; i < 4; ++i)
        out->pts.v[i].smooth = true;

    out->segs.v[0] = (struct map_curve_seg) {
        .kind = map_seg_cubic,
        .c1 = make_pt(cx + kx, cy - ry),
        .c2 = make_pt(cx + rx, cy - ky),
    };
    out->segs.v[1] = (struct map_curve_seg) {
        .kind = map_seg_cubic,
        .c1 = make_pt(cx + rx, cy + ky),
        .c2 = make_pt(cx + kx, cy + ry),
    };
    out->segs.v[2] = (struct map_curve_seg) {
        .kind = map_seg_cubic,
        .c1 = make_pt(cx - kx, cy + ry),
        .c2 = make_pt(cx - rx, cy + ky),
    };
    out->segs.v[3] = (struct map_curve_seg) {
        .kind = map_seg_cubic,
        .c1 = make_pt(cx - rx, cy - ky),
        .c2 = make_pt(cx - kx, cy - ry),
    };
    return map_curve_valid(out);
}

struct map_area_rdp_span
{
    size_t a, b;
};
typedef arr(struct map_area_rdp_span) map_area_rdp_span_arr;

static void map_area_rdp_arc(
        const pt_arr *pts, size_t a, size_t b, double tol2,
        struct bits *keep, map_area_rdp_span_arr *stack)
{
    arr_clear(stack);
    arr_push(stack, ((struct map_area_rdp_span) { .a = a, .b = b }));

    while (stack->len > 0) {
        struct map_area_rdp_span span = arr_pop(stack);
        if (span.b <= span.a + 1) continue;

        struct pt pa = pts->v[span.a];
        struct pt pb = pts->v[span.b % pts->len];
        size_t best_ix = span.a;
        double best_d2 = -1.0;

        for (size_t k = span.a + 1; k < span.b; ++k) {
            double d2 = geom_pt_seg_dist2(pts->v[k], pa, pb);
            if (d2 > best_d2) {
                best_d2 = d2;
                best_ix = k;
            }
        }
        if (best_d2 > tol2) {
            bits_set(keep, best_ix);
            arr_push(stack, ((struct map_area_rdp_span) { .a = span.a, .b = best_ix }));
            arr_push(stack, ((struct map_area_rdp_span) { .a = best_ix, .b = span.b }));
        }
    }
}

static double map_area_pts_signed_area(const pt_arr *pts)
{
    if (pts->len < 3) return 0.0;
    struct pt o = pts->v[0];
    struct pt prev = pts->v[1];
    double sum = 0.0;
    for (size_t i = 1; i + 1 < pts->len; ++i) {
        struct pt cur = pts->v[i + 1];
        sum += pt_cross(pt_sub(prev, o), pt_sub(cur, o));
        prev = cur;
    }
    return 0.5 * sum;
}

bool map_area_shape_freehand(
        const struct pt *pts, size_t len, double rdp_tol, struct map_curve *out)
{
    if (!out) return false;
    map_curve_free(out);
    if (!pts || len < 3 || !isfinite(rdp_tol) || rdp_tol < 0.0) return false;

    locus_cleanup(arr_cleanup) pt_arr dedup = {0};
    arr_reserve(&dedup, len);
    for (size_t i = 0; i < len; ++i) {
        if (!pt_finite(pts[i])) return false;
        if (dedup.len > 0 && pt_dist2(*arr_last(&dedup), pts[i]) <= 1e-18)
            continue;
        arr_push(&dedup, pts[i]);
    }
    while (dedup.len > 1 && pt_dist2(*arr_last(&dedup), dedup.v[0]) <= 1e-18)
        dedup.len--;
    if (dedup.len < 3) return false;

    size_t i1 = 1;
    double max_d2 = -1.0;
    for (size_t i = 1; i < dedup.len; ++i) {
        double d2 = pt_dist2(dedup.v[0], dedup.v[i]);
        if (d2 > max_d2) { max_d2 = d2; i1 = i; }
    }

    locus_cleanup(bits_free) struct bits keep = {0};
    bits_grow(&keep, dedup.len);
    bits_set(&keep, 0);
    bits_set(&keep, i1);

    locus_cleanup(arr_cleanup) map_area_rdp_span_arr stack = {0};
    double tol2 = rdp_tol * rdp_tol;
    map_area_rdp_arc(&dedup, 0, i1, tol2, &keep, &stack);
    map_area_rdp_arc(&dedup, i1, dedup.len, tol2, &keep, &stack);

    locus_cleanup(arr_cleanup) pt_arr simp = {0};
    for (size_t i = 0; i < dedup.len; ++i) {
        if (bits_has(&keep, i)) arr_push(&simp, dedup.v[i]);
    }

    if (simp.len < 3) {
        size_t best_k = SIZE_MAX;
        double best_d2 = 1e-18;
        for (size_t i = 1; i < dedup.len; ++i) {
            if (i == i1) continue;
            double d2 = geom_pt_seg_dist2(dedup.v[i], dedup.v[0], dedup.v[i1]);
            if (d2 > best_d2) { best_d2 = d2; best_k = i; }
        }
        if (best_k == SIZE_MAX) return false;
        bits_set(&keep, best_k);
        arr_clear(&simp);
        for (size_t i = 0; i < dedup.len; ++i) {
            if (bits_has(&keep, i)) arr_push(&simp, dedup.v[i]);
        }
    }

    double area = map_area_pts_signed_area(&simp);
    if (!isfinite(area) || fabs(area) <= 1e-12) return false;
    if (area < 0.0) arr_reverse(&simp);

    out->closed = true;
    out->catmull_rom = true;
    for (size_t i = 0; i < simp.len; ++i)
        map_curve_push(out, simp.v[i]);
    return map_curve_valid(out);
}


// -----------------------------------------------------------------------------
// hit testing
// -----------------------------------------------------------------------------

static bool map_area_ring_contains(
        const struct map_area_geom *geom, size_t ring_ix, struct pt query)
{
    if (ring_ix >= geom->poly.rings.len) return false;
    struct poly_ring r = geom->poly.rings.v[ring_ix];
    if (r.len < 3) return false;
    if (ring_ix < geom->meta.len && geom->meta.v[ring_ix].valid &&
        !bbox_contains(geom->meta.v[ring_ix].bounds, query))
        return false;

    struct poly_ring single_ring = { .off = 0, .len = r.len, .role = poly_ring_outer };
    struct poly single = {
        .verts = { .v = geom->poly.verts.v + r.off, .len = r.len, .cap = r.len },
        .rings = { .v = &single_ring, .len = 1, .cap = 1 },
    };
    return poly_contains(&single, query);
}

bool map_area_hit_outline(
        const struct map_area_geom *geom, struct pt query, double tol,
        uint32_t *out_ring_id, struct map_curve_sample *opt_out_sample)
{
    if (out_ring_id) *out_ring_id = map_area_ring_nil;
    if (opt_out_sample) *opt_out_sample = (struct map_curve_sample) {0};
    if (!geom || !pt_finite(query) || !isfinite(tol) || tol < 0.0) return false;

    double tol2 = tol * tol;
    double best_d2 = tol2;
    uint32_t best_id = map_area_ring_nil;
    struct map_curve_sample best_smp = {0};

    for (size_t i = 0; i < geom->rings.len; ++i) {
        const struct map_area_ring_geom *rg = &geom->rings.v[i];
        if (bbox_dist2(rg->flat.bounds, query) > best_d2) continue;
        struct map_curve_sample smp = {0};
        double d2 = INFINITY;
        if (!map_curve_closest(&rg->flat, query, &smp, &d2)) continue;
        if (d2 <= best_d2) {
            best_d2 = d2;
            best_id = rg->ring_id;
            best_smp = smp;
        }
    }

    if (best_id == map_area_ring_nil) return false;
    if (out_ring_id) *out_ring_id = best_id;
    if (opt_out_sample) *opt_out_sample = best_smp;
    return true;
}

bool map_area_hit_island(
        const struct map_area_geom *geom, struct pt query,
        uint32_t *out_island_ring_id)
{
    if (out_island_ring_id) *out_island_ring_id = map_area_ring_nil;
    if (!geom || !pt_finite(query) || !geom->rings.len) return false;

    bool found = false;
    uint32_t best_depth = 0;
    double best_area = INFINITY;
    uint32_t best_id = map_area_ring_nil;

    for (size_t i = 0; i < geom->rings.len; ++i) {
        const struct map_area_ring_geom *rg = &geom->rings.v[i];
        if (rg->is_hole) continue;
        if (!map_area_ring_contains(geom, i, query)) continue;

        bool in_hole = false;
        for (size_t h = 0; h < geom->rings.len; ++h) {
            if (geom->rings.v[h].is_hole && geom->rings.v[h].parent_ix == i &&
                map_area_ring_contains(geom, h, query))
            {
                in_hole = true;
                break;
            }
        }
        if (in_hole) continue;

        double area = (i < geom->meta.len) ? fabs(geom->meta.v[i].signed_area) : 0.0;
        if (!found || rg->depth > best_depth ||
            (rg->depth == best_depth && area < best_area))
        {
            found = true;
            best_depth = rg->depth;
            best_area = area;
            best_id = rg->ring_id;
        }
    }

    if (!found) return false;
    if (out_island_ring_id) *out_island_ring_id = best_id;
    return true;
}

static bool map_area_hit_targeted_outline(
        const struct map_area_geom *geom, const struct map_area_op *op,
        struct pt query, double tol, bool by_island)
{
    if (!f64_is_pos(tol) && tol != 0.0) return false;
    double tol2 = tol * tol;

    for (size_t i = 0; i < geom->rings.len; ++i) {
        const struct map_area_ring_geom *rg = &geom->rings.v[i];
        uint32_t key = by_island ? rg->island_id : rg->ring_id;
        if (!map_area_op_targets_ring(op, key)) continue;
        if (bbox_dist2(rg->flat.bounds, query) > tol2) continue;

        double d2 = INFINITY;
        if (map_curve_closest(&rg->flat, query, nullptr, &d2) && d2 <= tol2)
            return true;
    }
    return false;
}

bool map_area_op_contains(
        const struct map_area_geom *geom, const struct map_area_op *op,
        struct pt query, double hit_tol)
{
    if (!geom || !op || !pt_finite(query) || !isfinite(hit_tol)) return false;
    double extra = fmax(0.0, hit_tol);

    switch (op->kind)
    {
    case map_area_op_floor: {
        uint32_t isl = map_area_ring_nil;
        if (map_area_hit_island(geom, query, &isl) && map_area_op_targets_ring(op, isl))
            return true;
        if (op->floor.border.enabled && !strbuf_empty(&op->floor.border.asset.uri)) {
            double bw = map_asset_natural_dim(
                    op->floor.border.asset.h, map_path_fallback_width) * op->floor.border.scale;
            return map_area_hit_targeted_outline(geom, op, query, 0.5 * bw + extra, true);
        }
        return extra > 0.0 && map_area_hit_targeted_outline(geom, op, query, extra, true);
    }
    case map_area_op_scatter: {
        uint32_t isl = map_area_ring_nil;
        if (map_area_hit_island(geom, query, &isl) && map_area_op_targets_ring(op, isl))
            return true;
        double pad = fmax(0.0, -op->scatter.margin) + extra;
        return pad > 0.0 && map_area_hit_targeted_outline(geom, op, query, pad, true);
    }
    case map_area_op_wall: {
        double hw = 0.5 * map_wall_style_thickness(&op->wall);
        return map_area_hit_targeted_outline(geom, op, query, hw + extra, false);
    }
    case map_area_op_path: {
        double hw = 0.5 * map_path_style_width(&op->path);
        return map_area_hit_targeted_outline(geom, op, query, hw + extra, false);
    }
    default: { return false; }
    }
}
