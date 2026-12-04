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
// helpers
// -----------------------------------------------------------------------------

constexpr size_t poly_stack_rings = 32;

static inline bool poly_ring_valid(const struct poly *poly, uint32_t ring_idx)
{
    if (!poly || ring_idx >= poly->rings.len) return false;
    struct poly_ring r = poly->rings.v[ring_idx];
    return r.off <= poly->verts.len && r.len <= poly->verts.len - r.off;
}

static inline bool poly_pts_finite(const struct pt2 *pts, size_t len)
{
    for (size_t i = 0; i < len; ++i)
        if (!pt2_finite(pts[i])) return false;
    return true;
}

// Even-odd +X ray cast; half-open Y test (a.y > p.y) != (b.y > p.y) skips
// horizontal edges and counts shared-vertex grazings exactly once.
static bool poly_pts_ray_contains(const struct pt2 *pts, size_t len, struct pt2 p)
{
    if (len < 3) return false;

    bool inside = false;
    for (size_t j = 0, k = len - 1; j < len; k = j++) {
        struct pt2 a = pts[k];
        struct pt2 b = pts[j];
        if ((a.y > p.y) != (b.y > p.y)) {
            double x_int = a.x + (p.y - a.y) * (b.x - a.x) / (b.y - a.y);
            if (p.x < x_int) inside = !inside;
        }
    }
    return inside;
}

static void poly_sort_f64(double *vals, size_t len)
{
    for (size_t i = 1; i < len; ++i) {
        double key = vals[i];
        size_t j = i;
        while (j > 0 && vals[j - 1] > key) {
            vals[j] = vals[j - 1];
            j--;
        }
        vals[j] = key;
    }
}

// Finds a guaranteed strict interior point for nesting tests (robust even for
// concave rings where centroid/vertex probes fail). Probing at y_mid between
// y_min and the next smallest vertex Y avoids all vertex hits and horizontal
// edges, so sorted X crossings pair cleanly into inside/outside intervals.
static struct pt2 poly_pts_interior_point(const struct pt2 *pts, size_t len)
{
    if (!pts || !len) return pt2_nil();
    if (len < 3) return pts[0];

    double y_min = pts[0].y;
    for (size_t i = 1; i < len; ++i)
        if (pts[i].y < y_min) y_min = pts[i].y;

    double y_next = INFINITY;
    for (size_t i = 0; i < len; ++i)
        if (pts[i].y > y_min && pts[i].y < y_next) y_next = pts[i].y;

    if (!isfinite(y_next)) return pts[0];

    double y_mid = 0.5 * y_min + 0.5 * y_next;
    if (!(y_min < y_mid && y_mid < y_next)) return pts[0];

    double stack_xs[poly_stack_rings] = {0};
    locus_cleanup(arr_cleanup) arr(double) heap_xs = {0};
    size_t count = 0;

    for (size_t j = 0, k = len - 1; j < len; k = j++) {
        struct pt2 a = pts[k];
        struct pt2 b = pts[j];
        if ((a.y > y_mid) != (b.y > y_mid)) {
            double x_int = a.x + (y_mid - a.y) * (b.x - a.x) / (b.y - a.y);
            if (!isfinite(x_int)) continue;
            if (heap_xs.len) {
                arr_push(&heap_xs, x_int);
            }
            else if (count < array_len(stack_xs)) {
                stack_xs[count++] = x_int;
            }
            else {
                arr_append(&heap_xs, stack_xs, count);
                arr_push(&heap_xs, x_int);
            }
        }
    }

    double *xs = heap_xs.len ? heap_xs.v : stack_xs;
    size_t n = heap_xs.len ? heap_xs.len : count;
    if (n < 2) return pts[0];

    poly_sort_f64(xs, n);
    for (size_t i = 0; i + 1 < n; i += 2) {
        if (xs[i + 1] > xs[i]) {
            double x_mid = 0.5 * xs[i] + 0.5 * xs[i + 1];
            if (isfinite(x_mid)) return make_pt2(x_mid, y_mid);
        }
    }
    return pts[0];
}

struct poly_ring_meta
{
    double signed_area;
    double abs_area;
    struct pt2 rep;
    struct rect2 bounds;
    bool valid;
    bool is_hole;
};

// Resolves ring nesting roles: explicit outer/hole roles take precedence;
// poly_ring_auto counts strictly larger-area enclosing rings via even-odd depth
// (even = outer/island, odd = hole).
static void poly_classify_rings(const struct poly *poly, struct poly_ring_meta *meta)
{
    size_t n = poly->rings.len;
    for (size_t i = 0; i < n; ++i) {
        meta[i] = (struct poly_ring_meta) {0};
        double a = poly_ring_signed_area(poly, (uint32_t) i);
        if (a == 0.0) continue;

        struct poly_ring r = poly->rings.v[i];
        const struct pt2 *pts = poly->verts.v + r.off;
        meta[i] = (struct poly_ring_meta) {
            .signed_area = a,
            .abs_area = fabs(a),
            .rep = poly_pts_interior_point(pts, r.len),
            .bounds = rect2_from_pts(pts, r.len),
            .valid = true,
        };
    }

    for (size_t i = 0; i < n; ++i) {
        if (!meta[i].valid) continue;
        enum poly_ring_role role = poly->rings.v[i].role;
        if (role == poly_ring_outer) { meta[i].is_hole = false; continue; }
        if (role == poly_ring_hole) { meta[i].is_hole = true; continue; }

        size_t depth = 0;
        for (size_t j = 0; j < n; ++j) {
            if (j == i || !meta[j].valid) continue;
            if (meta[j].abs_area <= meta[i].abs_area) continue;
            if (!rect2_contains(meta[j].bounds, meta[i].rep)) continue;

            struct poly_ring rj = poly->rings.v[j];
            if (poly_pts_ray_contains(poly->verts.v + rj.off, rj.len, meta[i].rep))
                depth++;
        }
        meta[i].is_hole = (depth % 2) != 0;
    }
}

static uint32_t poly_active_ring_idx(struct poly *poly)
{
    if (!poly->rings.len) return poly_begin_ring(poly, poly_ring_auto);
    size_t idx = poly->rings.len - 1;
    struct poly_ring ring = poly->rings.v[idx];
    if ((size_t) ring.off + ring.len != poly->verts.len)
        return poly_begin_ring(poly, poly_ring_auto);
    return (uint32_t) idx;
}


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
    if (src->verts.len) arr_append(&dst.verts, src->verts.v, src->verts.len);
    if (src->rings.len) arr_append(&dst.rings, src->rings.v, src->rings.len);
    return dst;
}

void poly_mesh_free(struct poly_mesh *mesh)
{
    if (!mesh) return;
    arr_free(&mesh->verts);
    arr_free(&mesh->elems);
}

void poly_mesh_clear(struct poly_mesh *mesh)
{
    if (!mesh) return;
    arr_clear(&mesh->verts);
    arr_clear(&mesh->elems);
}


// -----------------------------------------------------------------------------
// builders
// -----------------------------------------------------------------------------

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

void poly_push(struct poly *poly, struct pt2 pt)
{
    if (!poly || !pt2_finite(pt)) return;
    uint32_t idx = poly_active_ring_idx(poly);
    arr_push(&poly->verts, pt);
    poly->rings.v[idx].len++;
}

void poly_bulge_to(struct poly *poly, struct pt2 end, double bulge, double tol)
{
    if (!poly || !pt2_finite(end) || !isfinite(bulge) || !isfinite(tol)) return;
    uint32_t idx = poly_active_ring_idx(poly);
    struct poly_ring *ring = &poly->rings.v[idx];
    if (!ring->len) {
        arr_push(&poly->verts, end);
        ring->len = 1;
        return;
    }

    struct pt2 p0 = poly->verts.v[ring->off + ring->len - 1];
    size_t before = poly->verts.len;
    curve_bulge_to(&poly->verts, p0, end, bulge, tol);
    poly->rings.v[idx].len += (uint32_t) (poly->verts.len - before);
}

void poly_quad_to(struct poly *poly, struct pt2 p1, struct pt2 p2, double tol)
{
    if (!poly || !pt2_finite(p1) || !pt2_finite(p2) || !isfinite(tol)) return;
    uint32_t idx = poly_active_ring_idx(poly);
    struct poly_ring *ring = &poly->rings.v[idx];
    if (!ring->len) {
        arr_push(&poly->verts, p2);
        ring->len = 1;
        return;
    }

    struct pt2 p0 = poly->verts.v[ring->off + ring->len - 1];
    size_t before = poly->verts.len;
    curve_quad_to(&poly->verts, p0, p1, p2, tol);
    poly->rings.v[idx].len += (uint32_t) (poly->verts.len - before);
}

void poly_cubic_to(
        struct poly *poly, struct pt2 c1, struct pt2 c2, struct pt2 p3, double tol)
{
    if (!poly || !pt2_finite(c1) || !pt2_finite(c2) || !pt2_finite(p3) || !isfinite(tol))
        return;
    uint32_t idx = poly_active_ring_idx(poly);
    struct poly_ring *ring = &poly->rings.v[idx];
    if (!ring->len) {
        arr_push(&poly->verts, p3);
        ring->len = 1;
        return;
    }

    struct pt2 p0 = poly->verts.v[ring->off + ring->len - 1];
    size_t before = poly->verts.len;
    curve_cubic_to(&poly->verts, p0, c1, c2, p3, tol);
    poly->rings.v[idx].len += (uint32_t) (poly->verts.len - before);
}

void poly_catmull_rom(
        struct poly *poly, const struct pt2 *pts, size_t len, bool closed, double tol)
{
    if (!poly || !pts || !len || !isfinite(tol)) return;
    if (!poly_pts_finite(pts, len)) return;

    uint32_t idx = poly_active_ring_idx(poly);
    size_t before = poly->verts.len;
    if (!poly->rings.v[idx].len && poly->verts.len > 0)
        arr_push(&poly->verts, pts[0]);
    curve_catmull_rom(&poly->verts, pts, len, closed, tol);
    poly->rings.v[idx].len += (uint32_t) (poly->verts.len - before);
}

void poly_add_ring(
        struct poly *poly, const struct pt2 *pts, size_t len, enum poly_ring_role role)
{
    if (!poly || !pts || !len) return;

    size_t finite_count = 0;
    for (size_t i = 0; i < len; ++i)
        if (pt2_finite(pts[i])) finite_count++;
    if (!finite_count) return;

    uint32_t idx = poly_begin_ring(poly, role);
    arr_reserve(&poly->verts, poly->verts.len + finite_count);
    for (size_t i = 0; i < len; ++i)
        if (pt2_finite(pts[i])) arr_push(&poly->verts, pts[i]);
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

    struct pt2 pts[4] = {
        make_pt2(x, y),
        make_pt2(x + w, y),
        make_pt2(x + w, y + h),
        make_pt2(x, y + h),
    };
    if (!poly_pts_finite(pts, 4)) return;
    poly_add_ring(poly, pts, 4, role);
}

void poly_add_ellipse(
        struct poly *poly,
        struct pt2 center, double rx, double ry, double angle, double tol,
        enum poly_ring_role role)
{
    if (!poly || !pt2_finite(center)) return;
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
    if (!poly_ring_valid(poly, ring_idx)) return 0.0;
    struct poly_ring r = poly->rings.v[ring_idx];
    if (r.len < 3) return 0.0;

    const struct pt2 *v = poly->verts.v + r.off;
    struct pt2 o = v[0];
    if (!pt2_finite(o) || !pt2_finite(v[1])) return 0.0;

    double sum = 0.0;
    for (uint32_t i = 1; i + 1 < r.len; ++i) {
        if (!pt2_finite(v[i + 1])) return 0.0;
        sum += pt2_cross(pt2_sub(v[i], o), pt2_sub(v[i + 1], o));
    }

    double area = 0.5 * sum;
    return isfinite(area) ? area : 0.0;
}

double poly_signed_area(const struct poly *poly)
{
    if (!poly || !poly->rings.len) return 0.0;
    double sum = 0.0;
    for (size_t i = 0; i < poly->rings.len; ++i)
        sum += poly_ring_signed_area(poly, (uint32_t) i);
    return isfinite(sum) ? sum : 0.0;
}

double poly_area(const struct poly *poly)
{
    if (!poly || !poly->rings.len) return 0.0;

    struct poly_ring_meta stack_meta[poly_stack_rings] = {0};
    locus_cleanup(arr_cleanup) arr(struct poly_ring_meta) heap_meta = {0};
    struct poly_ring_meta *meta = stack_meta;
    if (poly->rings.len > poly_stack_rings) {
        arr_reserve(&heap_meta, poly->rings.len);
        heap_meta.len = poly->rings.len;
        meta = heap_meta.v;
    }

    poly_classify_rings(poly, meta);

    double total = 0.0;
    for (size_t i = 0; i < poly->rings.len; ++i) {
        if (!meta[i].valid) continue;
        total += meta[i].is_hole ? -meta[i].abs_area : meta[i].abs_area;
    }
    return (total > 0.0 && isfinite(total)) ? total : 0.0;
}

struct rect2 poly_bounds(const struct poly *poly)
{
    if (!poly || !poly->rings.len) return rect2_nil();

    bool any = false;
    struct rect2 r = rect2_nil();
    for (size_t i = 0; i < poly->rings.len; ++i) {
        if (!poly_ring_valid(poly, (uint32_t) i)) continue;
        struct poly_ring ring = poly->rings.v[i];
        bool ring_any = false;
        for (uint32_t j = 0; j < ring.len; ++j) {
            if (pt2_finite(poly->verts.v[ring.off + j])) { ring_any = true; break; }
        }
        if (!ring_any) continue;

        struct rect2 rr = rect2_from_pts(poly->verts.v + ring.off, ring.len);
        r = any ? rect2_union(r, rr) : rr;
        any = true;
    }
    return r;
}

// Combines explicit outer/hole nesting depth (> 0 inside) with auto-ring
// even-odd parity via XOR.
bool poly_contains(const struct poly *poly, struct pt2 p)
{
    if (!poly || !poly->rings.len || !pt2_finite(p)) return false;

    int32_t explicit_depth = 0;
    bool auto_in = false;

    for (size_t i = 0; i < poly->rings.len; ++i) {
        if (!poly_ring_valid(poly, (uint32_t) i)) continue;
        struct poly_ring r = poly->rings.v[i];
        if (r.len < 3) continue;

        const struct pt2 *pts = poly->verts.v + r.off;
        if (!poly_pts_finite(pts, r.len)) continue;
        if (!poly_pts_ray_contains(pts, r.len, p)) continue;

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
        const struct poly *poly, struct path_mesh *out, struct path_extrude_opts opts)
{
    if (!out) return;
    path_mesh_clear(out);
    if (!poly || !poly->rings.len || !f64_is_pos(opts.width)) return;

    struct poly_ring_meta stack_meta[poly_stack_rings] = {0};
    locus_cleanup(arr_cleanup) arr(struct poly_ring_meta) heap_meta = {0};
    struct poly_ring_meta *meta = stack_meta;
    if (poly->rings.len > poly_stack_rings) {
        arr_reserve(&heap_meta, poly->rings.len);
        heap_meta.len = poly->rings.len;
        meta = heap_meta.v;
    }

    poly_classify_rings(poly, meta);

    locus_cleanup(arr_cleanup) pt2_arr rev = {0};
    for (size_t i = 0; i < poly->rings.len; ++i) {
        if (!poly_ring_valid(poly, (uint32_t) i)) continue;
        struct poly_ring r = poly->rings.v[i];
        if (r.len < 3) continue;

        const struct pt2 *pts = poly->verts.v + r.off;
        if (!poly_pts_finite(pts, r.len)) continue;

        bool flip = false;
        if (meta[i].valid) {
            flip = meta[i].is_hole
                ? (meta[i].signed_area > 0.0)
                : (meta[i].signed_area < 0.0);
        }

        if (!flip) {
            path_extrude_ring_append(pts, r.len, true, out, opts);
            continue;
        }

        arr_clear(&rev);
        arr_reserve(&rev, r.len);
        for (uint32_t j = r.len; j > 0; --j)
            arr_push(&rev, pts[j - 1]);
        path_extrude_ring_append(rev.v, rev.len, true, out, opts);
    }
}
