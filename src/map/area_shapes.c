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


static bool map_area_simplify_closed_ring(
        const pt_arr *pts, double rdp_tol, bool want_cw, bool catmull_rom,
        struct map_curve *out)
{
    if (!pts || pts->len < 3) return false;

    size_t i1 = 1;
    double max_d2 = -1.0;
    for (size_t i = 1; i < pts->len; ++i) {
        double d2 = pt_dist2(pts->v[0], pts->v[i]);
        if (d2 > max_d2) { max_d2 = d2; i1 = i; }
    }

    locus_cleanup(bits_free) struct bits keep = {0};
    bits_grow(&keep, pts->len);
    bits_set(&keep, 0);
    bits_set(&keep, i1);

    locus_cleanup(arr_cleanup) map_area_rdp_span_arr stack = {0};
    double tol2 = rdp_tol * rdp_tol;
    map_area_rdp_arc(pts, 0, i1, tol2, &keep, &stack);
    map_area_rdp_arc(pts, i1, pts->len, tol2, &keep, &stack);

    locus_cleanup(arr_cleanup) pt_arr simp = {0};
    for (size_t i = 0; i < pts->len; ++i) {
        if (bits_has(&keep, i)) arr_push(&simp, pts->v[i]);
    }

    if (simp.len < 3) {
        size_t best_k = SIZE_MAX;
        double best_d2 = 1e-18;
        for (size_t i = 1; i < pts->len; ++i) {
            if (i == i1) continue;
            double d2 = geom_pt_seg_dist2(pts->v[i], pts->v[0], pts->v[i1]);
            if (d2 > best_d2) { best_d2 = d2; best_k = i; }
        }
        if (best_k == SIZE_MAX) return false;
        bits_set(&keep, best_k);
        arr_clear(&simp);
        for (size_t i = 0; i < pts->len; ++i) {
            if (bits_has(&keep, i)) arr_push(&simp, pts->v[i]);
        }
    }

    double area = 0.0;
    {
        struct poly_ring simp_ring = {
            .off = 0,
            .len = (uint32_t) simp.len,
            .role = poly_ring_auto,
        };
        struct poly simp_poly = {
            .verts = { .v = simp.v, .len = simp.len, .cap = simp.len },
            .rings = { .v = &simp_ring, .len = 1, .cap = 1 },
        };
        area = poly_ring_signed_area(&simp_poly, 0);
    }
    if (!isfinite(area) || fabs(area) <= 1e-12) return false;
    if ((want_cw && area < 0.0) || (!want_cw && area > 0.0))
        arr_reverse(&simp);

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

static bool map_area_dedup_pts(
        const struct pt *pts, size_t len, bool closed, pt_arr *out)
{
    arr_clear(out);
    arr_reserve(out, len);
    for (size_t i = 0; i < len; ++i) {
        if (!pt_finite(pts[i])) return false;
        if (out->len > 0 && pt_dist2(*arr_last(out), pts[i]) <= 1e-18)
            continue;
        arr_push(out, pts[i]);
    }
    if (closed) {
        while (out->len > 1 && pt_dist2(*arr_last(out), out->v[0]) <= 1e-18)
            out->len--;
    }
    return out->len > 0;
}

bool map_area_shape_freehand(
        const struct pt *pts, size_t len, double rdp_tol, struct map_curve *out)
{
    if (!out) return false;
    map_curve_free(out);
    if (!pts || len < 3 || !isfinite(rdp_tol) || rdp_tol < 0.0) return false;

    locus_cleanup(arr_cleanup) pt_arr dedup = {0};
    if (!map_area_dedup_pts(pts, len, true, &dedup) || dedup.len < 3)
        return false;

    return map_area_simplify_closed_ring(&dedup, rdp_tol, true, true, out);
}


// -----------------------------------------------------------------------------
// circle brush stroke shape
// -----------------------------------------------------------------------------

typedef arr(struct poly) map_area_poly_arr;

static void map_area_poly_arr_free(map_area_poly_arr *ps)
{
    if (!ps) return;
    for (size_t i = 0; i < ps->len; ++i)
        poly_free(&ps->v[i]);
    arr_free(ps);
}

static bool map_area_brush_simplify_spine(
        const struct pt *pts, size_t len, double radius, pt_arr *out)
{
    locus_cleanup(arr_cleanup) pt_arr dedup = {0};
    if (!map_area_dedup_pts(pts, len, false, &dedup)) return false;

    if (dedup.len < 3) {
        arr_copy(out, &dedup);
        return true;
    }

    double spine_tol = 0.08 * radius;
    locus_cleanup(bits_free) struct bits keep = {0};
    bits_grow(&keep, dedup.len);
    bits_set(&keep, 0);
    bits_set(&keep, dedup.len - 1);

    locus_cleanup(arr_cleanup) map_area_rdp_span_arr stack = {0};
    map_area_rdp_arc(&dedup, 0, dedup.len - 1, spine_tol * spine_tol, &keep, &stack);

    arr_clear(out);
    arr_reserve(out, dedup.len);
    for (size_t i = 0; i < dedup.len; ++i) {
        if (bits_has(&keep, i)) arr_push(out, dedup.v[i]);
    }
    return out->len >= 1;
}

static bool map_area_brush_add_circle(
        struct poly *out, struct pt c, double radius, size_t n)
{
    (void) poly_begin_ring(out, poly_ring_outer);
    for (size_t i = 0; i < n; ++i) {
        double a = ((double) i * (2.0 * M_PI)) / (double) n;
        struct pt p = pt_polar(c, radius, a);
        if (!pt_finite(p)) return false;
        poly_push(out, p);
    }
    return true;
}

static bool map_area_brush_add_capsule(
        struct poly *out, struct pt a, struct pt b, double radius, size_t half_n)
{
    struct pt d = pt_sub(b, a);
    if (!pt_finite(d)) return false;
    double theta = atan2(d.y, d.x);

    (void) poly_begin_ring(out, poly_ring_outer);
    // Semicircular cap around b then semicircular cap around a in CW Y-down order.
    for (size_t k = 0; k <= half_n; ++k) {
        double ang = (theta - 0.5 * M_PI) + (M_PI * (double) k) / (double) half_n;
        struct pt p = pt_polar(b, radius, ang);
        if (!pt_finite(p)) return false;
        poly_push(out, p);
    }
    for (size_t k = 0; k <= half_n; ++k) {
        double ang = (theta + 0.5 * M_PI) + (M_PI * (double) k) / (double) half_n;
        struct pt p = pt_polar(a, radius, ang);
        if (!pt_finite(p)) return false;
        poly_push(out, p);
    }
    return true;
}

static bool map_area_brush_union_capsules(
        const pt_arr *spine, double radius, struct poly *out)
{
    double chord = locus_bound(0.25 * radius, 0.05, 0.4);
    int n_raw = (int) ceil((2.0 * M_PI * radius) / chord);
    size_t n = (size_t) locus_bound(n_raw, 16, 48);
    size_t half_n = (size_t) locus_bound((int) (n / 2), 8, 24);

    if (spine->len == 1)
        return map_area_brush_add_circle(out, spine->v[0], radius, n);

    locus_cleanup(map_area_poly_arr_free) map_area_poly_arr polys = {0};
    arr_reserve(&polys, spine->len - 1);

    for (size_t i = 0; i + 1 < spine->len; ++i) {
        if (pt_dist2(spine->v[i], spine->v[i + 1]) <= 1e-18) continue;
        struct poly cap = {0};
        if (!map_area_brush_add_capsule(&cap, spine->v[i], spine->v[i + 1], radius, half_n)) {
            poly_free(&cap);
            return false;
        }
        arr_push(&polys, cap);
    }

    if (!polys.len)
        return map_area_brush_add_circle(out, spine->v[0], radius, n);

    // Balanced binary-tree union reduction computes exact Minkowski sum + interior holes.
    size_t count = polys.len;
    while (count > 1) {
        size_t next_count = 0;
        for (size_t i = 0; i + 1 < count; i += 2) {
            if (!poly_bool(&polys.v[i], &polys.v[i + 1], poly_bool_union, &polys.v[next_count]))
                return false;
            next_count++;
        }
        if (count & 1) {
            size_t tail = count - 1;
            if (next_count != tail) {
                poly_free(&polys.v[next_count]);
                polys.v[next_count] = polys.v[tail];
                polys.v[tail] = (struct poly) {0};
            }
            next_count++;
        }
        count = next_count;
    }

    poly_free(out);
    *out = polys.v[0];
    polys.v[0] = (struct poly) {0};
    return out->rings.len > 0;
}

static void map_area_brush_subdivide_ring(
        const struct pt *pts, size_t len, bool flip, double step, pt_arr *out)
{
    arr_clear(out);
    arr_reserve(out, len);
    for (size_t k = 0; k < len; ++k) {
        size_t i0 = flip ? (len - 1 - k) : k;
        size_t i1 = flip ? (len - 1 - ((k + 1) % len)) : ((k + 1) % len);
        struct pt p0 = pts[i0];
        struct pt p1 = pts[i1];
        double elen = pt_dist(p0, p1);
        size_t sub = 1;
        if (isfinite(elen) && elen > step && out->len < map_curve_flat_max_pts) {
            size_t cap_rem = map_curve_flat_max_pts - out->len;
            double dsub = ceil(elen / step);
            double max_sub = (double) locus_min(cap_rem, 4096UL);
            sub = (!isfinite(dsub) || dsub >= max_sub) ? (size_t) max_sub : (size_t) dsub;
            if (sub < 1) sub = 1;
        }
        for (size_t s = 0; s < sub; ++s)
            arr_push(out, pt_lerp(p0, p1, (double) s / (double) sub));
    }
}

static bool map_area_brush_roughen_poly(
        const struct poly *src, const poly_ring_meta_arr *meta,
        double radius, double roughness, struct poly *out)
{
    double step = locus_bound(0.28 * radius, 0.08, 0.6);
    double freq = 2.0 / locus_max(radius, 0.25);
    double amp = roughness * 0.28 * radius;

    locus_cleanup(poly_free) struct poly displaced = {0};
    locus_cleanup(arr_cleanup) pt_arr sub = {0};
    locus_cleanup(arr_cleanup) pt_arr disp = {0};

    for (size_t r = 0; r < src->rings.len; ++r) {
        struct poly_ring ring = src->rings.v[r];
        if (ring.len < 3 || !meta->v[r].valid || fabs(meta->v[r].signed_area) <= 1e-12)
            continue;

        bool is_hole = meta->v[r].is_hole;
        bool flip = is_hole ? (meta->v[r].signed_area > 0.0) : (meta->v[r].signed_area < 0.0);
        map_area_brush_subdivide_ring(src->verts.v + ring.off, ring.len, flip, step, &sub);
        if (sub.len < 3) continue;

        arr_clear(&disp);
        arr_reserve(&disp, sub.len);
        size_t n = sub.len;
        for (size_t k = 0; k < n; ++k) {
            struct pt p = sub.v[k];
            struct pt prev = sub.v[(k + n - 1) % n];
            struct pt next = sub.v[(k + 1) % n];
            // Y-down CW outer normal (e.y, -e.x) / |e| also points into CCW holes.
            struct pt n0 = pt_norm(pt_perp_left(pt_sub(p, prev)));
            struct pt n1 = pt_norm(pt_perp_left(pt_sub(next, p)));
            struct pt nsum = pt_add(n0, n1);
            struct pt n_out = (pt_len2(nsum) > 1e-12) ? pt_norm(nsum)
                : ((pt_len2(n0) > 1e-12) ? n0 : n1);
            struct pt dp = pt_madd(p, n_out, amp * map_noise_fbm2(p.x * freq, p.y * freq));
            arr_push(&disp, pt_finite(dp) ? dp : p);
        }

        struct poly_ring dr = { .off = 0, .len = (uint32_t) disp.len, .role = poly_ring_auto };
        struct poly dp_wrap = {
            .verts = { .v = disp.v, .len = disp.len, .cap = disp.len },
            .rings = { .v = &dr, .len = 1, .cap = 1 },
        };
        double disp_area = poly_ring_signed_area(&dp_wrap, 0);
        if (!isfinite(disp_area)) continue;
        if (is_hole ? (disp_area >= -1e-12) : (disp_area <= 1e-12)) continue;

        poly_add_ring(
                &displaced, disp.v, disp.len,
                is_hole ? poly_ring_hole : poly_ring_outer);
    }

    if (!displaced.rings.len) return false;
    return poly_clean(&displaced, out);
}

static void map_area_brush_emit_rings(
        const struct poly *poly, const poly_ring_meta_arr *meta,
        double min_area, double rdp_tol, bool catmull_rom,
        map_curve_arr *out_rings)
{
    locus_cleanup(arr_cleanup) pt_arr ring_pts = {0};
    for (size_t r = 0; r < poly->rings.len; ++r) {
        struct poly_ring ring = poly->rings.v[r];
        if (ring.len < 3 || !meta->v[r].valid || fabs(meta->v[r].signed_area) <= min_area)
            continue;

        if (!map_area_dedup_pts(poly->verts.v + ring.off, ring.len, true, &ring_pts) ||
            ring_pts.len < 3)
            continue;

        struct map_curve curve = {0};
        if (!map_area_simplify_closed_ring(
                &ring_pts, rdp_tol, !meta->v[r].is_hole, catmull_rom, &curve))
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
    if (n < 3 || !rg->cross_hits.len) return;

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

static bool map_area_brush_sanitize_rings(
        double min_area, map_curve_arr *out_rings)
{
    locus_cleanup(map_area_geom_free) struct map_area_geom geom = {0};
    if (!map_area_brush_eval_rings(out_rings, &geom)) return false;
    if (!geom.has_error) return true;

    if (!map_area_brush_clean_rings(&geom, min_area, out_rings)) return false;
    if (!map_area_brush_eval_rings(out_rings, &geom)) return false;
    if (!geom.has_error) return true;

    // poly_clean() can still leave two rings kissing at a shared degree-4 pinch
    // vertex; nudge non-dominant touching vertices slightly inward, then drop
    // any stubborn degenerate ring so output always satisfies !geom.has_error.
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
    while (geom.has_error && out_rings->len > 1) {
        size_t drop_ix = SIZE_MAX;
        double drop_area = INFINITY;
        for (size_t i = 0; i < geom.rings.len && i < out_rings->len; ++i) {
            if (!geom.rings.v[i].has_error) continue;
            double a = fabs(geom.meta.v[i].signed_area);
            if (a < drop_area) {
                drop_area = a;
                drop_ix = i;
            }
        }
        if (drop_ix == SIZE_MAX) break;
        map_curve_free(&out_rings->v[drop_ix]);
        arr_erase(out_rings, drop_ix);
        if (!map_area_brush_eval_rings(out_rings, &geom)) return false;
    }

    return out_rings->len > 0 && !geom.has_error;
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

    locus_cleanup(arr_cleanup) pt_arr spine = {0};
    if (!map_area_brush_simplify_spine(pts, len, radius, &spine))
        return false;

    locus_cleanup(poly_free) struct poly swept = {0};
    if (!map_area_brush_union_capsules(&spine, radius, &swept))
        return false;

    locus_cleanup(arr_cleanup) poly_ring_meta_arr meta = {0};
    poly_classify(&swept, &meta);

    if (roughness > 0.0) {
        locus_cleanup(poly_free) struct poly rough = {0};
        if (!map_area_brush_roughen_poly(&swept, &meta, radius, roughness, &rough))
            return false;
        poly_free(&swept);
        swept = rough;
        rough = (struct poly) {0};
        poly_classify(&swept, &meta);
    }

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
