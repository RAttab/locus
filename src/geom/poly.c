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

// Strokes all resolved rings as closed ribbon loops. Enforces CW outer and CCW
// hole winding before delegating to path_extrude_ring_append() so n_left
// consistently points outward on outer walls and inward into holes.
void poly_extrude_rings(
        const struct poly *poly, struct mesh *out, struct path_extrude_opts opts)
{
    if (!out) return;
    mesh_clear(out);
    if (!poly || !poly->rings.len || !f64_is_pos(opts.width)) return;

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

        if (!flip) {
            path_extrude_ring_append(pts, r.len, true, out, opts);
            continue;
        }

        arr_clear(&rev);
        arr_append(&rev, pts, r.len);
        arr_reverse(&rev);
        path_extrude_ring_append(rev.v, rev.len, true, out, opts);
    }
}
