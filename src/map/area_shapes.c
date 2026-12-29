/* area_shapes.c
   Rémi Attab (remi.attab@gmail.com), 21 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// shape builders
// -----------------------------------------------------------------------------

static bool map_area_shape_rect_bounds(
        struct pt a, struct pt b, struct map_curve *out, struct bbox *out_bb)
{
    if (!out) return false;
    map_curve_free(out);
    if (!pt_finite(a) || !pt_finite(b)) return false;

    double x0 = locus_min(a.x, b.x);
    double x1 = locus_max(a.x, b.x);
    double y0 = locus_min(a.y, b.y);
    double y1 = locus_max(a.y, b.y);
    if (!f64_is_pos(x1 - x0) || !f64_is_pos(y1 - y0)) return false;

    *out_bb = make_bbox(x0, y0, x1, y1);
    return true;
}

bool map_area_shape_rect(struct pt a, struct pt b, struct map_curve *out)
{
    struct bbox bb = {0};
    if (!map_area_shape_rect_bounds(a, b, out, &bb)) return false;

    out->closed = true;
    map_curve_push(out, make_pt(bb.x0, bb.y0));
    map_curve_push(out, make_pt(bb.x1, bb.y0));
    map_curve_push(out, make_pt(bb.x1, bb.y1));
    map_curve_push(out, make_pt(bb.x0, bb.y1));
    return map_curve_valid(out);
}

bool map_area_shape_ellipse(struct pt a, struct pt b, struct map_curve *out)
{
    struct bbox bb = {0};
    if (!map_area_shape_rect_bounds(a, b, out, &bb)) return false;

    double cx = 0.5 * bb.x0 + 0.5 * bb.x1;
    double cy = 0.5 * bb.y0 + 0.5 * bb.y1;
    double rx = 0.5 * bb.x1 - 0.5 * bb.x0;
    double ry = 0.5 * bb.y1 - 0.5 * bb.y0;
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

static bool map_area_ring_to_curve(
        const struct pt *pts, size_t len, double rdp_tol, bool want_cw,
        bool catmull_rom, struct map_curve *out)
{
    locus_cleanup(arr_cleanup) pt_arr simp = {0};
    if (!curve_simplify_closed(pts, len, rdp_tol, want_cw, &simp))
        return false;

    map_curve_free(out);
    out->closed = true;
    out->catmull_rom = catmull_rom;
    for (size_t i = 0; i < simp.len; ++i)
        map_curve_push(out, simp.v[i]);
    if (!map_curve_valid(out)) {
        map_curve_free(out);
        return false;
    }
    return true;
}

bool map_area_shape_freehand(
        const struct pt *pts, size_t len, double rdp_tol, struct map_curve *out)
{
    if (!out) return false;
    map_curve_free(out);
    return map_area_ring_to_curve(pts, len, rdp_tol, true, true, out);
}


// -----------------------------------------------------------------------------
// circle brush stroke shape
// -----------------------------------------------------------------------------

static void map_area_brush_emit_rings(
        const struct poly *poly, const poly_ring_meta_arr *meta,
        double min_area, double rdp_tol, bool catmull_rom,
        map_curve_arr *out_rings)
{
    for (size_t r = 0; r < poly->rings.len; ++r) {
        struct poly_ring ring = poly->rings.v[r];
        if (ring.len < 3 || !meta->v[r].valid || fabs(meta->v[r].signed_area) <= min_area)
            continue;

        struct map_curve curve = {0};
        if (!map_area_ring_to_curve(
                poly->verts.v + ring.off, ring.len, rdp_tol,
                !meta->v[r].is_hole, catmull_rom, &curve))
        {
            map_curve_free(&curve);
            continue;
        }
        arr_push(out_rings, curve);
    }
}

static bool map_area_brush_eval_rings(
        const map_curve_arr *rings, struct map_area_geom *out_geom)
{
    locus_cleanup(map_area_free) struct map_area chk = map_area_default();
    for (size_t i = 0; i < rings->len; ++i)
        (void) map_area_add_ring(&chk, &rings->v[i]);
    return map_area_eval_geom(&chk, 0.02, out_geom);
}

static bool map_area_brush_clean_rings(
        const struct map_area_geom *geom, double min_area, map_curve_arr *out_rings)
{
    locus_cleanup(poly_free) struct poly dirty = {0};
    locus_cleanup(poly_free) struct poly cleaned = {0};
    for (size_t i = 0; i < geom->rings.len; ++i) {
        const struct map_area_ring_geom *rg = &geom->rings.v[i];
        if (rg->flat.pts.len < 3) continue;
        enum poly_ring_role role = rg->is_hole ? poly_ring_hole : poly_ring_outer;
        poly_add_ring(&dirty, rg->flat.pts.v, rg->flat.pts.len, role);
    }
    if (!dirty.rings.len || !poly_clean(&dirty, &cleaned)) return false;

    locus_cleanup(arr_cleanup) poly_ring_meta_arr cmeta = {0};
    poly_classify(&cleaned, &cmeta);
    map_curve_arr_free(out_rings);
    map_area_brush_emit_rings(&cleaned, &cmeta, min_area, 0.0, false, out_rings);
    return out_rings->len > 0;
}

static void map_area_brush_nudge_pinch(
        struct map_curve *curve, const struct map_area_ring_geom *rg)
{
    size_t n = curve->pts.len;
    if (n < 4 || !rg->cross_hits.len) return;

    locus_cleanup(bits_free) struct bits mark = {0};
    bits_grow(&mark, n);
    for (size_t i = 0; i < rg->cross_hits.len; ++i) {
        size_t s = rg->cross_hits.v[i];
        if (s < n) {
            bits_set(&mark, s);
            bits_set(&mark, (s + 1) % n);
        }
    }

    locus_cleanup(arr_cleanup) pt_arr next = {0};
    arr_resize(&next, n);
    for (size_t i = 0; i < n; ++i) {
        struct pt p = curve->pts.v[i].pos;
        if (bits_has(&mark, i)) {
            struct pt prev = curve->pts.v[(i + n - 1) % n].pos;
            struct pt nxt = curve->pts.v[(i + 1) % n].pos;
            p = pt_lerp(p, pt_mid(prev, nxt), 0.01);
        }
        next.v[i] = p;
    }
    for (size_t i = 0; i < n; ++i) curve->pts.v[i].pos = next.v[i];
}

static void map_area_brush_drop_ring_subtree(
        map_curve_arr *rings, const struct map_area_geom *geom, size_t drop_ix)
{
    locus_cleanup(bits_free) struct bits doomed = {0};
    bits_grow(&doomed, rings->len);
    bits_set(&doomed, drop_ix);

    // Dropping an outer ring without its enclosed holes would orphan those holes
    // and flip voids into solid islands; cascade to direct child holes.
    if (drop_ix < geom->meta.len && !geom->meta.v[drop_ix].is_hole) {
        for (size_t i = 0; i < rings->len && i < geom->meta.len; ++i) {
            if (geom->meta.v[i].is_hole && geom->meta.v[i].parent == drop_ix)
                bits_set(&doomed, i);
        }
    }

    for (size_t i = rings->len; i > 0; --i) {
        size_t idx = i - 1U;
        if (!bits_has(&doomed, idx)) continue;
        map_curve_free(&rings->v[idx]);
        arr_erase(rings, idx);
    }
}

static bool map_area_brush_rings_valid(
        const struct map_area_geom *geom, double min_area)
{
    if (!geom || !geom->rings.len || geom->has_error) return false;
    for (size_t i = 0; i < geom->meta.len; ++i) {
        if (!geom->meta.v[i].valid || fabs(geom->meta.v[i].signed_area) <= min_area)
            return false;
    }
    return true;
}

static bool map_area_brush_sanitize_rings(
        double min_area, map_curve_arr *out_rings)
{
    locus_cleanup(map_area_geom_free) struct map_area_geom geom = {0};
    if (!map_area_brush_eval_rings(out_rings, &geom)) return false;
    if (map_area_brush_rings_valid(&geom, min_area)) return true;

    if (!map_area_brush_clean_rings(&geom, min_area, out_rings)) return false;
    if (!map_area_brush_eval_rings(out_rings, &geom)) return false;
    if (map_area_brush_rings_valid(&geom, min_area)) return true;

    // poly_clean() can still leave two rings kissing at a shared degree-4 pinch
    // vertex; nudge non-dominant touching vertices slightly inward, then drop
    // any stubborn degenerate ring (with enclosed child holes) so output always
    // satisfies !geom.has_error and valid non-degenerate ring areas.
    size_t best_ix = 0;
    double best_area = -1.0;
    for (size_t i = 0; i < geom.rings.len; ++i) {
        double a = fabs(geom.meta.v[i].signed_area);
        if (!geom.rings.v[i].is_hole && a > best_area) {
            best_area = a;
            best_ix = i;
        }
    }

    for (size_t i = 0; i < out_rings->len && i < geom.rings.len; ++i) {
        if (i == best_ix || !geom.rings.v[i].cross_hits.len) continue;
        map_area_brush_nudge_pinch(&out_rings->v[i], &geom.rings.v[i]);
    }

    if (!map_area_brush_eval_rings(out_rings, &geom)) return false;
    while (out_rings->len > 0 && !map_area_brush_rings_valid(&geom, min_area)) {
        size_t drop_ix = SIZE_MAX;
        double drop_area = INFINITY;
        for (size_t i = 0; i < geom.rings.len && i < out_rings->len; ++i) {
            bool bad = geom.rings.v[i].has_error || !geom.meta.v[i].valid ||
                fabs(geom.meta.v[i].signed_area) <= min_area;
            if (!bad) continue;
            double a = fabs(geom.meta.v[i].signed_area);
            if (a < drop_area) {
                drop_area = a;
                drop_ix = i;
            }
        }
        if (drop_ix == SIZE_MAX) break;
        map_area_brush_drop_ring_subtree(out_rings, &geom, drop_ix);
        if (!out_rings->len) return false;
        if (!map_area_brush_eval_rings(out_rings, &geom)) return false;
    }

    return out_rings->len > 0 && map_area_brush_rings_valid(&geom, min_area);
}

bool map_area_shape_brush(
        const struct pt *pts, size_t len,
        struct map_area_brush_opts opts,
        map_curve_arr *out_rings)
{
    if (!out_rings) return false;
    map_curve_arr_free(out_rings);

    if (!pts || !len || !isfinite(opts.radius) || opts.radius <= 0.0 ||
        !isfinite(opts.roughness) || !isfinite(opts.rdp_tol) || opts.rdp_tol < 0.0)
    {
        return false;
    }

    double radius = locus_bound(opts.radius, map_brush_min_radius, map_brush_max_radius);
    double roughness = locus_bound(opts.roughness, 0.0, 1.0);
    double min_area = locus_max(1e-6, 1e-4 * radius * radius);

    locus_cleanup(poly_free) struct poly swept = {0};
    if (!poly_sweep_disk(pts, len, radius, &swept))
        return false;

    if (roughness > 0.0) {
        struct poly_roughen_opts ropts = {
            .step = locus_bound(0.28 * radius, 0.08, 0.6),
            .freq = 2.0 / locus_max(radius, 0.25),
            .amp = roughness * 0.28 * radius,
        };
        if (!poly_roughen(&swept, ropts, &swept))
            return false;
    }

    locus_cleanup(arr_cleanup) poly_ring_meta_arr meta = {0};
    poly_classify(&swept, &meta);

    map_area_brush_emit_rings(
            &swept, &meta, min_area, opts.rdp_tol, opts.catmull_rom, out_rings);
    if (!out_rings->len || !map_area_brush_sanitize_rings(min_area, out_rings)) {
        map_curve_arr_free(out_rings);
        return false;
    }
    return true;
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

    double best_d = tol;
    uint32_t best_id = map_area_ring_nil;
    struct map_curve_sample best_smp = {0};

    for (size_t i = 0; i < geom->rings.len; ++i) {
        const struct map_area_ring_geom *rg = &geom->rings.v[i];
        if (bbox_dist(rg->flat.bounds, query) > best_d) continue;
        struct map_curve_sample smp = {0};
        if (!map_curve_closest(&rg->flat, query, &smp, nullptr)) continue;
        double d = pt_dist(smp.pos, query);
        if (d <= best_d) {
            best_d = d;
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
        if (i < geom->meta.len && !geom->meta.v[i].valid) continue;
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
    if (!isfinite(tol) || tol < 0.0) return false;

    for (size_t i = 0; i < geom->rings.len; ++i) {
        const struct map_area_ring_geom *rg = &geom->rings.v[i];
        uint32_t key = by_island ? rg->island_id : rg->ring_id;
        if (!map_area_op_targets_ring(op, key)) continue;
        if (bbox_dist(rg->flat.bounds, query) > tol) continue;

        struct map_curve_sample smp = {0};
        if (map_curve_closest(&rg->flat, query, &smp, nullptr) &&
            pt_dist(smp.pos, query) <= tol)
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
            double bw = map_area_floor_border_width(&op->floor);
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
