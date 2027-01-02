/* poly.c
   Rémi Attab (remi.attab@gmail.com), 04 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Multi-ring polygon representation, point-in-polygon queries, and ring
// classification in Y-down (+X right, +Y down) coordinates:
//   CW  -> signed_area > 0 (outer/island rings)
//   CCW -> signed_area < 0 (holes)
// See algos/polygons.html (1. Winding, Shoelace Signed Area & Nesting).


// -----------------------------------------------------------------------------
// poly
// -----------------------------------------------------------------------------

void poly_free(struct poly *poly)
{
    if (!poly) return;
    arr_free(&poly->verts);
    arr_free(&poly->rings);
}

void poly_clear(struct poly *poly)
{
    if (!poly) return;
    arr_clear(&poly->verts);
    arr_clear(&poly->rings);
}

struct poly poly_clone(const struct poly *src)
{
    if (!src) return (struct poly) {0};
    struct poly dst = {0};
    arr_copy(&dst.verts, &src->verts);
    arr_copy(&dst.rings, &src->rings);
    return dst;
}


// -----------------------------------------------------------------------------
// builders
// -----------------------------------------------------------------------------

static uint32_t poly_active_ring_idx(struct poly *poly)
{
    if (!poly->rings.len) return poly_begin_ring(poly, poly_ring_auto);
    size_t idx = poly->rings.len - 1;
    struct poly_ring ring = poly->rings.v[idx];
    if ((size_t) ring.off + ring.len != poly->verts.len)
        return poly_begin_ring(poly, poly_ring_auto);
    return (uint32_t) idx;
}

static bool poly_curve_start(
        struct poly *poly, struct pt end, uint32_t *out_idx, struct pt *out_p0)
{
    uint32_t idx = poly_active_ring_idx(poly);
    struct poly_ring *ring = &poly->rings.v[idx];
    if (!ring->len) {
        arr_push(&poly->verts, end);
        ring->len = 1;
        return false;
    }

    *out_idx = idx;
    *out_p0 = poly->verts.v[ring->off + ring->len - 1];
    return true;
}

uint32_t poly_begin_ring(struct poly *poly, enum poly_ring_role role)
{
    if (!poly) return 0;
    assert(poly->verts.len <= UINT32_MAX);
    assert(poly->rings.len < UINT32_MAX);

    uint32_t idx = (uint32_t) poly->rings.len;
    arr_push(&poly->rings, (struct poly_ring) {
        .off = (uint32_t) poly->verts.len,
        .len = 0,
        .role = role,
    });
    return idx;
}

void poly_push(struct poly *poly, struct pt pt)
{
    if (!poly || !pt_finite(pt)) return;
    uint32_t idx = poly_active_ring_idx(poly);
    arr_push(&poly->verts, pt);
    poly->rings.v[idx].len++;
}

void poly_bulge_to(struct poly *poly, struct pt end, double bulge, double tol)
{
    if (!poly || !pt_finite(end) || !isfinite(bulge) || !isfinite(tol)) return;

    uint32_t idx = 0;
    struct pt p0 = {0};
    if (!poly_curve_start(poly, end, &idx, &p0)) return;

    size_t before = poly->verts.len;
    curve_bulge_to(&poly->verts, p0, end, bulge, tol);
    poly->rings.v[idx].len += (uint32_t) (poly->verts.len - before);
}

void poly_quad_to(struct poly *poly, struct pt p1, struct pt p2, double tol)
{
    if (!poly || !pt_finite(p1) || !pt_finite(p2) || !isfinite(tol)) return;

    uint32_t idx = 0;
    struct pt p0 = {0};
    if (!poly_curve_start(poly, p2, &idx, &p0)) return;

    size_t before = poly->verts.len;
    curve_quad_to(&poly->verts, p0, p1, p2, tol);
    poly->rings.v[idx].len += (uint32_t) (poly->verts.len - before);
}

void poly_cubic_to(
        struct poly *poly, struct pt c1, struct pt c2, struct pt p3, double tol)
{
    if (!poly || !pt_finite(c1) || !pt_finite(c2) || !pt_finite(p3) || !isfinite(tol))
        return;

    uint32_t idx = 0;
    struct pt p0 = {0};
    if (!poly_curve_start(poly, p3, &idx, &p0)) return;

    size_t before = poly->verts.len;
    curve_cubic_to(&poly->verts, p0, c1, c2, p3, tol);
    poly->rings.v[idx].len += (uint32_t) (poly->verts.len - before);
}

void poly_catmull_rom(
        struct poly *poly, const struct pt *pts, size_t len, bool closed, double tol)
{
    if (!poly || !pts || !len || !isfinite(tol)) return;
    if (!geom_pts_finite(pts, len)) return;

    uint32_t idx = poly_active_ring_idx(poly);
    size_t before = poly->verts.len;
    if (!poly->rings.v[idx].len && poly->verts.len > 0)
        arr_push(&poly->verts, pts[0]);
    curve_catmull_rom(&poly->verts, pts, len, closed, tol);
    poly->rings.v[idx].len += (uint32_t) (poly->verts.len - before);
}

void poly_add_ring(
        struct poly *poly, const struct pt *pts, size_t len, enum poly_ring_role role)
{
    if (!poly || !pts || !len) return;

    size_t finite_count = 0;
    for (size_t i = 0; i < len; ++i)
        if (pt_finite(pts[i])) finite_count++;
    if (!finite_count) return;

    uint32_t idx = poly_begin_ring(poly, role);
    arr_reserve(&poly->verts, poly->verts.len + finite_count);
    for (size_t i = 0; i < len; ++i)
        if (pt_finite(pts[i])) arr_push(&poly->verts, pts[i]);
    poly->rings.v[idx].len = (uint32_t) finite_count;
}

void poly_add_path(
        struct poly *poly, const struct path *path, enum poly_ring_role role)
{
    if (!poly || !path || !path->pts.len) return;
    poly_add_ring(poly, path->pts.v, path->pts.len, role);
}

void poly_add_rect(
        struct poly *poly, double x, double y, double w, double h, enum poly_ring_role role)
{
    if (!poly || !f64_all_finite(x, y, w, h) || w <= 0.0 || h <= 0.0) return;

    struct pt pts[4] = {
        make_pt(x, y),
        make_pt(x + w, y),
        make_pt(x + w, y + h),
        make_pt(x, y + h),
    };
    if (!geom_pts_finite(pts, 4)) return;
    poly_add_ring(poly, pts, 4, role);
}

void poly_add_ellipse(
        struct poly *poly,
        struct pt center, double rx, double ry, double angle, double tol,
        enum poly_ring_role role)
{
    if (!poly || !pt_finite(center)) return;
    if (!f64_is_pos(rx) || !f64_is_pos(ry)) return;
    if (!isfinite(angle) || !isfinite(tol)) return;

    size_t before = poly->verts.len;
    uint32_t idx = poly_begin_ring(poly, role);
    curve_ellipse(&poly->verts, center, rx, ry, angle, tol);
    if (poly->verts.len == before) poly->rings.len--;
    else poly->rings.v[idx].len = (uint32_t) (poly->verts.len - before);
}


// -----------------------------------------------------------------------------
// queries
// -----------------------------------------------------------------------------

// Shoelace signed area anchored at v[0] to minimize floating-point cancellation
// at large coordinates. In Y-down (+X right, +Y down), CW > 0 and CCW < 0.
// See algos/polygons.html (1. Winding, Shoelace Signed Area & Nesting).
double poly_ring_signed_area(const struct poly *poly, uint32_t ring_idx)
{
    if (!poly || ring_idx >= poly->rings.len) return 0.0;
    struct poly_ring r = geom_poly_ring(poly, ring_idx);
    if (r.len < 3) return 0.0;
    return geom_ring_area_stride(
            poly->verts.v + r.off, sizeof(poly->verts.v[0]), r.len);
}

double poly_signed_area(const struct poly *poly)
{
    if (!poly || !poly->rings.len) return 0.0;
    double sum = 0.0;
    for (size_t i = 0; i < poly->rings.len; ++i)
        sum += poly_ring_signed_area(poly, (uint32_t) i);
    return isfinite(sum) ? sum : 0.0;
}

static void poly_classify_meta(
        const struct poly *poly, bool find_parents, struct geom_ring_buf *meta)
{
    size_t n = poly->rings.len;
    geom_ring_buf_init(meta, n);

    for (size_t i = 0; i < n; ++i) {
        meta->v[i] = (struct geom_ring_desc) {0};
        double area = poly_ring_signed_area(poly, (uint32_t) i);
        if (area == 0.0) continue;

        struct poly_ring r = poly->rings.v[i];
        const struct pt *pts = poly->verts.v + r.off;
        meta->v[i] = (struct geom_ring_desc) {
            .bounds = bbox_from_pts(pts, r.len),
            .interior = (find_parents || r.role == poly_ring_auto)
                ? geom_ring_interior_pt_stride(pts, sizeof(pts[0]), r.len, false)
                : pt_nil(),
            .signed_area = area,
            .abs_area = fabs(area),
            .pts = pts,
            .stride = sizeof(pts[0]),
            .len = r.len,
            .role = r.role,
            .valid = true,
        };
    }

    geom_ring_classify(meta->v, meta->len, find_parents);
}

void poly_classify(const struct poly *poly, poly_ring_meta_arr *out)
{
    static_assert(poly_ring_nil == geom_ring_nil);
    if (!out) return;
    arr_clear(out);
    if (!poly || !poly->rings.len) return;

    locus_cleanup(geom_ring_buf_free) struct geom_ring_buf meta = {0};
    poly_classify_meta(poly, true, &meta);

    arr_reserve(out, poly->rings.len);
    for (size_t i = 0; i < poly->rings.len; ++i) {
        const struct geom_ring_desc *d = &meta.v[i];
        if (!d->valid) {
            arr_push(out, ((struct poly_ring_meta) {
                .bounds = bbox_nil(),
                .interior = pt_nil(),
                .parent = poly_ring_nil,
            }));
            continue;
        }
        arr_push(out, ((struct poly_ring_meta) {
            .bounds = d->bounds,
            .interior = d->interior,
            .signed_area = d->signed_area,
            .parent = d->parent,
            .depth = d->depth,
            .valid = true,
            .is_hole = d->is_hole,
        }));
    }
}

double poly_area(const struct poly *poly)
{
    if (!poly || !poly->rings.len) return 0.0;

    locus_cleanup(geom_ring_buf_free) struct geom_ring_buf meta = {0};
    poly_classify_meta(poly, false, &meta);

    double total = 0.0;
    for (size_t i = 0; i < poly->rings.len; ++i) {
        if (!meta.v[i].valid) continue;
        total += meta.v[i].is_hole ? -meta.v[i].abs_area : meta.v[i].abs_area;
    }
    return (total > 0.0 && isfinite(total)) ? total : 0.0;
}

struct bbox poly_bounds(const struct poly *poly)
{
    if (!poly || !poly->rings.len) return bbox_nil();

    bool any = false;
    struct bbox r = bbox_nil();
    for (size_t i = 0; i < poly->rings.len; ++i) {
        struct poly_ring ring = geom_poly_ring(poly, (uint32_t) i);
        if (!ring.len) continue;
        bool ring_any = false;
        struct bbox rr = bbox_from_pts_stride(
                poly->verts.v + ring.off, sizeof(poly->verts.v[0]), ring.len, &ring_any);
        if (!ring_any) continue;
        r = any ? bbox_union(r, rr) : rr;
        any = true;
    }
    return r;
}

// Combines explicit outer/hole nesting depth (> 0 inside) with auto-ring
// even-odd parity via XOR.
bool poly_contains(const struct poly *poly, struct pt p)
{
    if (!poly || !poly->rings.len || !pt_finite(p)) return false;

    int32_t explicit_depth = 0;
    bool auto_in = false;

    for (size_t i = 0; i < poly->rings.len; ++i) {
        struct poly_ring r = geom_poly_ring(poly, (uint32_t) i);
        if (r.len < 3) continue;

        const struct pt *pts = poly->verts.v + r.off;
        if (!geom_pts_finite(pts, r.len)) continue;
        if (!geom_ring_contains_stride(pts, sizeof(pts[0]), r.len, p)) continue;

        switch (r.role)
        {
        case poly_ring_outer: { explicit_depth++; break; }
        case poly_ring_hole: { explicit_depth--; break; }
        case poly_ring_auto:
        default: { auto_in = !auto_in; break; }
        }
    }

    return (explicit_depth > 0) ^ auto_in;
}

static struct bbox poly_ring_view_bounds(struct poly_ring_view v)
{
    if (!bbox_empty(v.bounds)) return v.bounds;
    return bbox_from_pts(v.pts, v.len);
}

double poly_ring_dist(const struct pt *pts, size_t len, struct pt p)
{
    if (!pts || len < 2 || !pt_finite(p) || !geom_pts_finite(pts, len))
        return INFINITY;

    double best = INFINITY;
    for (size_t i = 0; i < len; ++i) {
        double d = geom_pt_seg_dist(p, pts[i], pts[(i + 1) % len]);
        if (d < best) best = d;
        if (best <= 0.0) return 0.0;
    }
    return best;
}

double poly_edge_dist(
        const struct poly *poly, const struct bbox *opt_ring_bbs, struct pt p)
{
    if (!poly || !poly->rings.len || !pt_finite(p)) return INFINITY;

    double best = INFINITY;
    for (size_t r = 0; r < poly->rings.len; ++r) {
        struct poly_ring ring = geom_poly_ring(poly, (uint32_t) r);
        if (ring.len < 2) continue;
        if (opt_ring_bbs && bbox_valid(opt_ring_bbs[r]) &&
            bbox_dist(opt_ring_bbs[r], p) >= best)
            continue;

        const struct pt *pts = poly->verts.v + ring.off;
        if (!geom_pts_finite(pts, ring.len)) continue;
        for (uint32_t i = 0; i < ring.len; ++i) {
            double d = geom_pt_seg_dist(
                    p, pts[i], pts[(i + 1 == ring.len) ? 0 : (i + 1)]);
            if (d < best) best = d;
            if (best <= 0.0) return 0.0;
        }
    }
    return best;
}

bool poly_rings_intersect(
        struct poly_ring_view a, struct poly_ring_view b,
        poly_ring_hit_fn opt_cb, void *opt_ctx)
{
    if (!a.pts || !b.pts || a.len < 2 || b.len < 2) return false;
    struct bbox ab_all = poly_ring_view_bounds(a);
    struct bbox bb_all = poly_ring_view_bounds(b);
    if (!bbox_intersects(ab_all, bb_all)) return false;

    bool hit = false;
    for (size_t ea = 0; ea < a.len; ++ea) {
        struct pt a0 = a.pts[ea];
        struct pt a1 = a.pts[(ea + 1) % a.len];
        struct bbox ab = bbox_expand(bbox_from_pt(a0), a1);
        if (!bbox_intersects(ab, bb_all)) continue;

        for (size_t eb = 0; eb < b.len; ++eb) {
            struct pt b0 = b.pts[eb];
            struct pt b1 = b.pts[(eb + 1) % b.len];
            if (!bbox_intersects(ab, bbox_expand(bbox_from_pt(b0), b1))) continue;
            if (!geom_segs_intersect(a0, a1, b0, b1)) continue;

            hit = true;
            if (!opt_cb) return true;
            opt_cb(ea, eb, opt_ctx);
        }
    }
    return hit;
}

bool poly_ring_intersects_poly(
        struct poly_ring_view ring,
        const struct poly *p,
        const poly_ring_meta_arr *opt_meta)
{
    if (!ring.pts || ring.len < 2 || !p || !p->rings.len) return false;
    struct bbox r_bb = poly_ring_view_bounds(ring);

    for (size_t i = 0; i < p->rings.len; ++i) {
        struct poly_ring pr = geom_poly_ring(p, (uint32_t) i);
        if (pr.len < 3) continue;
        struct bbox pr_bb = (opt_meta && i < opt_meta->len && opt_meta->v[i].valid)
            ? opt_meta->v[i].bounds : bbox_nil();
        struct poly_ring_view pv = make_poly_ring_view(p->verts.v + pr.off, pr.len, pr_bb);
        if (poly_rings_intersect(make_poly_ring_view(ring.pts, ring.len, r_bb), pv, nullptr, nullptr))
            return true;
    }
    return false;
}

static inline struct pt poly_pt_blend(struct pt a, struct pt b, double t)
{
    double u = 1.0 - t;
    return make_pt(a.x * u + b.x * t, a.y * u + b.y * t);
}

static bool poly_seg_proj_t(
        struct pt p, struct pt a, struct pt b, double *out_t)
{
    struct geom_seg_frame f = geom_pt_seg_frame(p, a, b);
    if (!f.ok) return false;
    double l2 = pt_dot(f.ab, f.ab);
    if (!(l2 > 0.0)) return false;
    *out_t = pt_dot(f.ap, f.ab) / l2;
    return isfinite(*out_t);
}

static bool poly_segs_overlap_tol(
        struct pt a0, struct pt a1, struct pt b0, struct pt b1, double tol)
{
    double t0 = 0.0, t1 = 0.0;
    if (!poly_seg_proj_t(b0, a0, a1, &t0) || !poly_seg_proj_t(b1, a0, a1, &t1))
        return false;
    if (t0 > t1) { double tmp = t0; t0 = t1; t1 = tmp; }

    double t_lo = locus_max(t0, 0.0);
    double t_hi = locus_min(t1, 1.0);
    if (t_hi <= t_lo) return false;

    struct pt o0 = poly_pt_blend(a0, a1, t_lo);
    struct pt o1 = poly_pt_blend(a0, a1, t_hi);
    if (geom_pt_dist_safe(o0, o1) <= tol) return false;

    struct pt m1 = poly_pt_blend(o0, o1, 1.0 / 3.0);
    struct pt m2 = poly_pt_blend(o0, o1, 2.0 / 3.0);
    return geom_pt_seg_dist(m1, b0, b1) <= tol &&
           geom_pt_seg_dist(m2, b0, b1) <= tol;
}

static bool poly_ring_edge_overlaps_other(
        const struct pt *a, size_t a_len,
        const struct pt *b, size_t b_len,
        double tol)
{
    for (size_t i = 0; i < a_len; ++i) {
        struct pt p0 = a[i];
        struct pt p1 = a[(i + 1) % a_len];
        if (pt_dist(p0, p1) <= tol) continue;
        struct pt q1 = poly_pt_blend(p0, p1, 1.0 / 3.0);
        struct pt q2 = poly_pt_blend(p0, p1, 2.0 / 3.0);
        if (poly_ring_dist(b, b_len, q1) <= tol && poly_ring_dist(b, b_len, q2) <= tol)
            return true;

        struct bbox ab = bbox_pad(bbox_from_seg(p0, p1), tol);
        for (size_t j = 0; j < b_len; ++j) {
            struct pt b0 = b[j];
            struct pt b1 = b[(j + 1) % b_len];
            if (!bbox_intersects(ab, bbox_from_seg(b0, b1))) continue;
            if (poly_segs_overlap_tol(p0, p1, b0, b1, tol)) return true;
        }
    }
    return false;
}

bool poly_rings_share_edge(
        struct poly_ring_view a, struct poly_ring_view b, double tol)
{
    if (!a.pts || !b.pts || a.len < 3 || b.len < 3 || !isfinite(tol) || tol < 0.0)
        return false;
    if (!geom_pts_finite(a.pts, a.len) || !geom_pts_finite(b.pts, b.len))
        return false;
    struct bbox ab = poly_ring_view_bounds(a);
    struct bbox bb = poly_ring_view_bounds(b);
    if (!bbox_intersects(bbox_pad(ab, tol), bb)) return false;

    return poly_ring_edge_overlaps_other(a.pts, a.len, b.pts, b.len, tol) ||
           poly_ring_edge_overlaps_other(b.pts, b.len, a.pts, a.len, tol);
}

bool poly_rings_match(
        struct poly_ring_view a, struct poly_ring_view b, double tol)
{
    if (!a.pts || !b.pts || a.len < 3 || b.len < 3 || !isfinite(tol) || tol < 0.0)
        return false;
    if (!geom_pts_finite(a.pts, a.len) || !geom_pts_finite(b.pts, b.len))
        return false;

    struct bbox ab = poly_ring_view_bounds(a);
    struct bbox bb = poly_ring_view_bounds(b);
    if (fabs(ab.x0 - bb.x0) > tol || fabs(ab.y0 - bb.y0) > tol ||
        fabs(ab.x1 - bb.x1) > tol || fabs(ab.y1 - bb.y1) > tol)
        return false;

    double mag_a = 0.0, mag_b = 0.0;
    double area_a = fabs(geom_ring_area_mag_stride(a.pts, sizeof(a.pts[0]), a.len, &mag_a));
    double area_b = fabs(geom_ring_area_mag_stride(b.pts, sizeof(b.pts[0]), b.len, &mag_b));
    if (!isfinite(mag_a) || !isfinite(mag_b)) return false;
    double area_tol = 1e-3 * fmax(1.0, fmax(area_a, area_b));
    if (fabs(area_a - area_b) > area_tol) return false;

    for (size_t i = 0; i < a.len; ++i) {
        if (poly_ring_dist(b.pts, b.len, a.pts[i]) > tol) return false;
        struct pt mid = pt_mid(a.pts[i], a.pts[(i + 1) % a.len]);
        if (poly_ring_dist(b.pts, b.len, mid) > tol) return false;
    }
    for (size_t i = 0; i < b.len; ++i) {
        if (poly_ring_dist(a.pts, a.len, b.pts[i]) > tol) return false;
        struct pt mid = pt_mid(b.pts[i], b.pts[(i + 1) % b.len]);
        if (poly_ring_dist(a.pts, a.len, mid) > tol) return false;
    }
    return true;
}

// Strokes all resolved rings as closed ribbon loops. Enforces CW outer and CCW
// hole winding before delegating to path_extrude_ring_append() so n_left
// consistently points outward on outer walls and inward into holes.
void poly_extrude_rings(
        const struct poly *poly, struct path_extrude_opts opts, struct mesh *out)
{
    path_diag_reset(opts.diag);
    if (!out) return;
    mesh_clear(out);
    if (!poly || !poly->rings.len || !f64_is_pos(opts.width)) return;

    if (opts.diag && poly->verts.len)
        arr_resize(&opts.diag->seg_level, poly->verts.len);

    locus_cleanup(geom_ring_buf_free) struct geom_ring_buf meta = {0};
    poly_classify_meta(poly, false, &meta);

    locus_cleanup(arr_cleanup) pt_arr rev = {0};
    for (size_t i = 0; i < poly->rings.len; ++i) {
        struct poly_ring r = geom_poly_ring(poly, (uint32_t) i);
        if (r.len < 3) continue;

        const struct pt *pts = poly->verts.v + r.off;
        if (!geom_pts_finite(pts, r.len)) continue;

        bool flip = false;
        if (meta.v[i].valid) {
            double signed_area = poly_ring_signed_area(poly, (uint32_t) i);
            flip = meta.v[i].is_hole ? (signed_area > 0.0) : (signed_area < 0.0);
        }

        struct path_diag_ring diag_ring = {
            .off = r.off,
            .len = r.len,
            .flip = flip,
        };
        if (!flip) {
            path_extrude_ring_append(pts, r.len, true, opts, diag_ring, out);
            continue;
        }

        arr_clear(&rev);
        arr_append(&rev, pts, r.len);
        arr_reverse(&rev);
        path_extrude_ring_append(rev.v, rev.len, true, opts, diag_ring, out);
    }
}
