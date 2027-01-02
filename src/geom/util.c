/* util.c
   Rémi Attab (remi.attab@gmail.com), 05 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// numeric
// -----------------------------------------------------------------------------

struct geom_norm
{
    struct pt center;
    double half_span;
};

static inline struct pt geom_stride_pt(const void *base, size_t stride, size_t i)
{
    struct pt p;
    memcpy(&p, (const uint8_t *) base + i * stride, sizeof(p));
    return p;
}

static inline bool geom_norm_from_bbox(
        struct bbox bb, bool any, struct geom_norm *out)
{
    if (!any || !out || !bbox_finite(bb)) return false;

    struct pt center = bbox_center(bb);
    struct pt half = bbox_half(bb);
    double half_span = fmax(half.x, half.y);
    if (!f64_is_pos(half_span) || !pt_finite(center) || !pt_finite(half))
        return false;

    *out = (struct geom_norm) { .center = center, .half_span = half_span };
    return true;
}

static inline struct pt geom_norm_pt(struct geom_norm n, struct pt p)
{
    return make_pt((p.x - n.center.x) / n.half_span, (p.y - n.center.y) / n.half_span);
}

static int geom_cmp_f64_asc(const void *pa, const void *pb)
{
    double a = *(const double *) pa;
    double b = *(const double *) pb;
    return (a > b) - (a < b);
}

static int geom_cmp_pt(struct pt a, struct pt b)
{
    if (a.x != b.x) return (a.x > b.x) - (a.x < b.x);
    return (a.y > b.y) - (a.y < b.y);
}


// -----------------------------------------------------------------------------
// validate
// -----------------------------------------------------------------------------

static inline struct poly_ring geom_poly_ring(
        const struct poly *poly, uint32_t ring_idx)
{
    assert(poly && ring_idx < poly->rings.len);
    struct poly_ring r = poly->rings.v[ring_idx];
    assert(r.off <= poly->verts.len && r.len <= poly->verts.len - r.off);
    return r;
}

static inline bool geom_pts_finite(const struct pt *pts, size_t len)
{
    if (!pts) return !len;
    for (size_t i = 0; i < len; ++i)
        if (!pt_finite(pts[i])) return false;
    return true;
}

static bool geom_poly_validate(const struct poly *poly)
{
    if (!poly) return true;
    for (size_t i = 0; i < poly->rings.len; ++i) {
        struct poly_ring r = geom_poly_ring(poly, (uint32_t) i);
        if (r.len && !geom_pts_finite(poly->verts.v + r.off, r.len)) return false;
    }
    return true;
}


// -----------------------------------------------------------------------------
// predicates
// -----------------------------------------------------------------------------

static inline bool geom_opp_signs(double a, double b)
{
    return (a > 0.0 && b < 0.0) || (a < 0.0 && b > 0.0);
}

// Half-open Y-interval (a.y > y) != (b.y > y) horizontal ray intersection;
// skips horizontal edges and counts shared-vertex grazings exactly once.
static inline bool geom_ray_cross_x(
        struct pt a, struct pt b, double y, double *out_x)
{
    if ((a.y > y) == (b.y > y)) return false;
    double dy = b.y - a.y;
    double num = y - a.y;
    if (!isfinite(dy) || !isfinite(num)) {
        dy = 0.5 * b.y - 0.5 * a.y;
        num = 0.5 * y - 0.5 * a.y;
    }
    double t = num / dy;
    double dx = b.x - a.x;
    double x_int = isfinite(dx) ? (a.x + t * dx) : ((1.0 - t) * a.x + t * b.x);
    if (!isfinite(x_int)) return false;
    if (out_x) *out_x = x_int;
    return true;
}

static inline bool geom_on_seg(struct pt a, struct pt b, struct pt p)
{
    return p.x >= locus_min(a.x, b.x) && p.x <= locus_max(a.x, b.x) &&
           p.y >= locus_min(a.y, b.y) && p.y <= locus_max(a.y, b.y);
}

static inline bool geom_interval_overlap(
        double a0, double a1, double b0, double b1, bool open)
{
    if (a0 > a1) { double t = a0; a0 = a1; a1 = t; }
    if (b0 > b1) { double t = b0; b0 = b1; b1 = t; }
    return open ? (a1 > b0 && b1 > a0) : (a1 >= b0 && b1 >= a0);
}

static inline bool geom_segs_bbox_overlap(
        struct pt a, struct pt b, struct pt c, struct pt d, bool open)
{
    return geom_interval_overlap(a.x, b.x, c.x, d.x, open) &&
           geom_interval_overlap(a.y, b.y, c.y, d.y, open);
}

static inline struct pt geom_scaled_diff(struct pt p, struct pt q)
{
    bool half = fabs(p.x) > 1e307 || fabs(q.x) > 1e307 ||
                fabs(p.y) > 1e307 || fabs(q.y) > 1e307;
    double dx = half ? (0.5 * q.x - 0.5 * p.x) : (q.x - p.x);
    double dy = half ? (0.5 * q.y - 0.5 * p.y) : (q.y - p.y);
    double d_max = fmax(fabs(dx), fabs(dy));
    if (!isfinite(d_max) || d_max == 0.0) return pt_nil();
    int exp = 0;
    (void) frexp(d_max, &exp);
    return make_pt(ldexp(dx, -exp), ldexp(dy, -exp));
}

static inline double geom_orient_scaled(struct pt p, struct pt q, struct pt r)
{
    return pt_cross(geom_scaled_diff(p, q), geom_scaled_diff(p, r));
}

bool geom_segs_strict_cross(
        struct pt a, struct pt b, struct pt c, struct pt d)
{
    if (!pt_finite(a) || !pt_finite(b) || !pt_finite(c) || !pt_finite(d)) return false;
    if (pt_eq(a, c) || pt_eq(a, d) || pt_eq(b, c) || pt_eq(b, d)) return false;

    // Open-bbox rejection prevents 1-ULP orientation sign flips from turning
    // disjoint near-collinear segments into false crossings.
    if (!geom_segs_bbox_overlap(a, b, c, d, true)) return false;

    double o1 = geom_orient_scaled(a, b, c);
    double o2 = geom_orient_scaled(a, b, d);
    double o3 = geom_orient_scaled(c, d, a);
    double o4 = geom_orient_scaled(c, d, b);
    return geom_opp_signs(o1, o2) && geom_opp_signs(o3, o4);
}

bool geom_segs_intersect(
        struct pt a, struct pt b, struct pt c, struct pt d)
{
    if (!pt_finite(a) || !pt_finite(b) || !pt_finite(c) || !pt_finite(d)) return false;
    if (!geom_segs_bbox_overlap(a, b, c, d, false)) return false;

    double o1 = geom_orient_scaled(a, b, c);
    double o2 = geom_orient_scaled(a, b, d);
    double o3 = geom_orient_scaled(c, d, a);
    double o4 = geom_orient_scaled(c, d, b);

    if (geom_opp_signs(o1, o2) && geom_opp_signs(o3, o4)) return true;
    if (o1 == 0.0 && geom_on_seg(a, b, c)) return true;
    if (o2 == 0.0 && geom_on_seg(a, b, d)) return true;
    if (o3 == 0.0 && geom_on_seg(c, d, a)) return true;
    if (o4 == 0.0 && geom_on_seg(c, d, b)) return true;
    return false;
}

static double geom_pt_dist_safe(struct pt p, struct pt q)
{
    int shift = 0;
    double dx = p.x - q.x;
    double dy = p.y - q.y;
    if (!f64_all_finite(dx, dy)) {
        shift = 1;
        dx = 0.5 * p.x - 0.5 * q.x;
        dy = 0.5 * p.y - 0.5 * q.y;
    }
    return ldexp(hypot(dx, dy), shift);
}

double geom_pt_seg_dist(struct pt p, struct pt a, struct pt b)
{
    struct geom_seg_frame f = geom_pt_seg_frame(p, a, b);
    if (!f.ok) return f.fallback;

    double l2 = pt_dot(f.ab, f.ab);
    if (l2 == 0.0) return geom_pt_dist_safe(p, a);

    double dot = pt_dot(f.ap, f.ab);
    if (dot <= 0.0) return geom_pt_dist_safe(p, a);
    if (dot >= l2) return geom_pt_dist_safe(p, b);

    double perp = fabs(pt_cross(f.ap, f.ab)) / hypot(f.ab.x, f.ab.y);
    return ldexp(perp, f.shift);
}

bool geom_clip_seg_bbox(
        struct pt a, struct pt b, struct bbox bounds,
        double *out_t0, double *out_t1)
{
    if (!pt_finite(a) || !pt_finite(b) || !bbox_valid(bounds)) return false;

    double dx = b.x - a.x;
    double dy = b.y - a.y;
    double p[4] = { -dx, dx, -dy, dy };
    double q[4] = {
        a.x - bounds.x0, bounds.x1 - a.x,
        a.y - bounds.y0, bounds.y1 - a.y,
    };
    if (!f64_all_finite(dx, dy, q[0], q[1], q[2], q[3])) {
        dx = 0.5 * b.x - 0.5 * a.x;
        dy = 0.5 * b.y - 0.5 * a.y;
        p[0] = -dx;
        p[1] = dx;
        p[2] = -dy;
        p[3] = dy;
        q[0] = 0.5 * a.x - 0.5 * bounds.x0;
        q[1] = 0.5 * bounds.x1 - 0.5 * a.x;
        q[2] = 0.5 * a.y - 0.5 * bounds.y0;
        q[3] = 0.5 * bounds.y1 - 0.5 * a.y;
    }

    double t0 = 0.0, t1 = 1.0;
    for (size_t i = 0; i < array_len(p); ++i) {
        if (p[i] == 0.0) {
            if (q[i] < 0.0) return false;
            continue;
        }
        double r = q[i] / p[i];
        if (p[i] < 0.0) {
            if (r > t1) return false;
            if (r > t0) t0 = r;
        }
        else {
            if (r < t0) return false;
            if (r < t1) t1 = r;
        }
    }
    if (out_t0) *out_t0 = t0;
    if (out_t1) *out_t1 = t1;
    return true;
}

static bool geom_pt_in_tri_cw(
        struct pt a, struct pt b, struct pt c, struct pt p)
{
    return pt_orient(a, b, p) >= 0.0 &&
           pt_orient(b, c, p) >= 0.0 &&
           pt_orient(c, a, p) >= 0.0;
}

static bool geom_pt_in_tri(
        struct pt a, struct pt b, struct pt c, struct pt p)
{
    // Reject outside the triangle AABB before half-plane checks so collinear
    // degenerate triangles cannot match distant points along their infinite line.
    struct bbox bb = bbox_expand(bbox_expand(bbox_from_pt(a), b), c);
    if (!bbox_contains(bb, p)) return false;
    if (pt_orient(a, b, c) >= 0.0) return geom_pt_in_tri_cw(a, b, c, p);
    return geom_pt_in_tri_cw(a, c, b, p);
}


// -----------------------------------------------------------------------------
// ring
// -----------------------------------------------------------------------------

static bool geom_ring_contains_stride(
        const void *base, size_t stride, size_t len, struct pt p)
{
    if (!base || len < 3 || !pt_finite(p)) return false;

    bool inside = false;
    for (size_t j = 0, k = len - 1; j < len; k = j++) {
        struct pt a = geom_stride_pt(base, stride, k);
        struct pt b = geom_stride_pt(base, stride, j);
        double x_int = 0.0;
        if (geom_ray_cross_x(a, b, p.y, &x_int) && p.x < x_int)
            inside = !inside;
    }
    return inside;
}

// Shoelace signed area anchored at the lexicographically smallest (x, y) vertex
// so cancellation is reduced at large coordinates AND the anchor stays invariant
// under cyclic rotation and arr_reverse(). When opt_out_mag is non-null, writes
// 0.5 * sum(|ax*by| + |ay*bx|) to bound floating-point cancellation noise.
// In Y-down (+X right, +Y down), CW > 0 and CCW < 0.
static double geom_ring_area_mag_stride(
        const void *base, size_t stride, size_t len, double *opt_out_mag)
{
    if (opt_out_mag) *opt_out_mag = 0.0;
    if (!base || len < 3) return 0.0;

    struct pt o = geom_stride_pt(base, stride, 0);
    if (!pt_finite(o)) {
        if (opt_out_mag) *opt_out_mag = INFINITY;
        return 0.0;
    }
    for (size_t i = 1; i < len; ++i) {
        struct pt p = geom_stride_pt(base, stride, i);
        if (!pt_finite(p)) {
            if (opt_out_mag) *opt_out_mag = INFINITY;
            return 0.0;
        }
        if (p.x < o.x || (p.x == o.x && p.y < o.y)) o = p;
    }

    double sum = 0.0;
    double mag = 0.0;
    struct pt a = pt_sub(geom_stride_pt(base, stride, 0), o);
    for (size_t i = 0; i < len; ++i) {
        struct pt b = pt_sub(geom_stride_pt(base, stride, (i + 1) % len), o);
        double p1 = a.x * b.y;
        double p2 = a.y * b.x;
        sum += p1 - p2;
        mag += fabs(p1) + fabs(p2);
        a = b;
    }

    double area = 0.5 * sum;
    double half_mag = 0.5 * mag;
    if (opt_out_mag) *opt_out_mag = isfinite(half_mag) ? half_mag : INFINITY;
    return isfinite(area) ? area : 0.0;
}

static double geom_ring_area_stride(const void *base, size_t stride, size_t len)
{
    return geom_ring_area_mag_stride(base, stride, len, nullptr);
}

// Horizontal band (y0, y1) of height dy = y1 - y0 between two consecutive
// distinct vertex Y-coordinates of a ring. Because no vertex lies strictly
// inside (y0, y1), any scanline y_mid in the band crosses edges cleanly
// without grazing vertices or horizontal edges; slabs are sorted tallest-first
// to probe the widest vertical opening and avoid razor-thin corner slivers.
struct geom_slab
{
    double y0, y1, dy;
};

typedef arr(struct geom_slab) geom_slab_arr;
typedef arr(double) geom_f64_arr;

static int geom_cmp_slab_desc(const void *pa, const void *pb)
{
    const struct geom_slab *a = pa;
    const struct geom_slab *b = pb;
    if (a->dy != b->dy) return (a->dy > b->dy) ? -1 : 1;
    if (a->y0 != b->y0) return (a->y0 < b->y0) ? -1 : 1;
    return 0;
}

static void geom_collect_y_slabs(
        const void *base, size_t stride, size_t len, geom_slab_arr *slabs)
{
    locus_cleanup(arr_cleanup) geom_f64_arr ys = {0};
    arr_reserve(&ys, len);
    for (size_t i = 0; i < len; ++i) {
        double y = geom_stride_pt(base, stride, i).y;
        if (isfinite(y)) arr_push(&ys, y);
    }
    arr_sort(&ys, geom_cmp_f64_asc);
    arr_unique(&ys, geom_cmp_f64_asc);
    if (ys.len < 2) return;

    arr_reserve(slabs, ys.len - 1);
    for (size_t i = 0; i + 1 < ys.len; ++i) {
        double y0 = ys.v[i];
        double y1 = ys.v[i + 1];
        assert(y1 > y0);
        arr_push(slabs, ((struct geom_slab) { .y0 = y0, .y1 = y1, .dy = y1 - y0 }));
    }
    arr_sort(slabs, geom_cmp_slab_desc);
}

// Computes a strictly interior value in (a, b), or a half-integer (k + 0.5)
// when half_int is true so rays never hit integer-grid vertices of sibling
// rings. Returns false if no representable double lies strictly between a and
// b (e.g. 1-ULP adjacent floats).
static inline bool geom_strict_mid(
        double a, double b, bool half_int, double *out)
{
    double mid = 0.5 * a + 0.5 * b;
    if (half_int) mid = (b - a >= 2.0) ? (floor(mid) + 0.5) : (a + 0.5);
    if (!(a < mid && mid < b)) return false;
    *out = mid;
    return true;
}

// Intersects the horizontal scanline y = y_mid with every ring edge and picks
// the midpoint of the widest strictly interior chord. Because y_mid lies inside
// a vertex-free slab, every sorted X crossing toggles outside <-> inside from
// x = -inf, so even pairs (xs[0], xs[1]), (xs[2], xs[3]), ... are guaranteed
// inside spans while odd gaps (xs[1], xs[2]), ... lie outside (e.g. a C-shape bay).
static bool geom_widest_scanline_x(
        const void *base, size_t stride, size_t len,
        double y_mid, geom_f64_arr *xs, double *out_x)
{
    arr_clear(xs);
    for (size_t j = 0, k = len - 1; j < len; k = j++) {
        struct pt a = geom_stride_pt(base, stride, k);
        struct pt b = geom_stride_pt(base, stride, j);
        double x_int = 0.0;
        if (geom_ray_cross_x(a, b, y_mid, &x_int))
            arr_push(xs, x_int);
    }
    if (xs->len < 2) return false;

    arr_sort(xs, geom_cmp_f64_asc);

    // Step by 2 over sorted crossings: each (xs[i], xs[i + 1]) is an inside span.
    double best_w = 0.0;
    double best_x = NAN;
    for (size_t i = 0; i + 1 < xs->len; i += 2) {
        double x0 = xs->v[i];
        double x1 = xs->v[i + 1];
        double w = x1 - x0;
        double x_mid = 0.0;
        if (w > best_w && geom_strict_mid(x0, x1, false, &x_mid)) {
            best_w = w;
            best_x = x_mid;
        }
    }
    if (!isfinite(best_x)) return false;
    *out_x = best_x;
    return true;
}

// Finds a strict interior point by scanning distinct Y-slabs from tallest to
// shortest and picking the midpoint of the widest scanline interval, avoiding
// degenerate corner slivers and pinched vertices.
static struct pt geom_ring_interior_pt_stride(
        const void *base, size_t stride, size_t len, bool half_int_y)
{
    if (!base || !len) return pt_nil();
    if (len < 3) return geom_stride_pt(base, stride, 0);

    locus_cleanup(arr_cleanup) geom_slab_arr slabs = {0};
    locus_cleanup(arr_cleanup) geom_f64_arr xs = {0};
    geom_collect_y_slabs(base, stride, len, &slabs);

    for (size_t s = 0; s < slabs.len; ++s) {
        double y_mid = 0.0;
        if (!geom_strict_mid(slabs.v[s].y0, slabs.v[s].y1, half_int_y, &y_mid))
            continue;

        double best_x = 0.0;
        if (geom_widest_scanline_x(base, stride, len, y_mid, &xs, &best_x))
            return make_pt(best_x, y_mid);
    }

    return geom_stride_pt(base, stride, 0);
}

constexpr uint32_t geom_ring_nil = UINT32_MAX;
constexpr size_t geom_ring_stack_cap = 32;

struct geom_ring_desc
{
    struct bbox bounds;
    struct pt interior;
    double signed_area;
    double abs_area;
    const void *pts;
    size_t stride;
    uint32_t len;
    uint32_t parent;
    uint32_t depth;
    enum poly_ring_role role;
    bool valid;
    bool is_hole;
};

struct geom_ring_buf
{
    struct geom_ring_desc *v;
    size_t len;
    struct geom_ring_desc stack[geom_ring_stack_cap];
};

static inline void geom_ring_buf_free(struct geom_ring_buf *buf)
{
    if (buf->v && buf->v != buf->stack) mem_free(buf->v);
    buf->v = nullptr;
    buf->len = 0;
}

static inline void geom_ring_buf_init(struct geom_ring_buf *buf, size_t len)
{
    assert(!buf->v);
    buf->len = len;
    buf->v = (len <= geom_ring_stack_cap)
        ? buf->stack
        : mem_array_alloc_t(*buf->v, len);
}

static bool geom_ring_encloses(
        const struct geom_ring_desc *outer, const struct geom_ring_desc *inner)
{
    if (outer->abs_area <= inner->abs_area) return false;
    if (!bbox_contains(outer->bounds, inner->interior)) return false;
    return geom_ring_contains_stride(outer->pts, outer->stride, outer->len, inner->interior);
}

// Resolves ring nesting roles: explicit outer/hole roles take precedence;
// poly_ring_auto counts strictly larger-area enclosing rings via even-odd depth.
// When find_parents is true, also attaches each hole to its smallest-area
// enclosing outer/island ring (geom_ring_nil if none).
static void geom_ring_classify(
        struct geom_ring_desc *rings, size_t len, bool find_parents)
{
    for (size_t i = 0; i < len; ++i) {
        rings[i].parent = geom_ring_nil;
        rings[i].depth = 0;
        if (!rings[i].valid) continue;
        if (!find_parents && rings[i].role != poly_ring_auto) {
            rings[i].is_hole = (rings[i].role == poly_ring_hole);
            continue;
        }

        size_t depth = 0;
        for (size_t j = 0; j < len; ++j) {
            if (j == i || !rings[j].valid) continue;
            if (geom_ring_encloses(&rings[j], &rings[i])) depth++;
        }
        rings[i].depth = (uint32_t) depth;
        if (rings[i].role == poly_ring_outer)      rings[i].is_hole = false;
        else if (rings[i].role == poly_ring_hole)  rings[i].is_hole = true;
        else                                       rings[i].is_hole = (depth % 2) != 0;
    }

    if (!find_parents) return;

    for (size_t i = 0; i < len; ++i) {
        if (!rings[i].valid || !rings[i].is_hole) continue;
        double best_area = INFINITY;
        uint32_t best_parent = geom_ring_nil;

        for (size_t j = 0; j < len; ++j) {
            if (!rings[j].valid || rings[j].is_hole) continue;
            if (rings[j].abs_area >= best_area) continue;
            if (geom_ring_encloses(&rings[j], &rings[i])) {
                best_area = rings[j].abs_area;
                best_parent = (uint32_t) j;
            }
        }
        rings[i].parent = best_parent;
    }
}


// -----------------------------------------------------------------------------
// arc
// -----------------------------------------------------------------------------

// Sagitta error for chord step da is r*(1 - cos(da/2)) = 2*r*sin^2(da/4) <= tol,
// giving step = 4*asin(sqrt(0.5*tol/r)). When ratio = tol/r >= 2, sin^2 <= 1
// holds for every chord so a single step suffices.
static size_t geom_arc_steps(
        double r, double sweep, double tol, size_t min_steps, size_t max_steps)
{
    if (min_steps > max_steps) min_steps = max_steps;
    if (!f64_all_finite(r, sweep, tol) || r <= 0.0 || tol <= 0.0)
        return min_steps;

    double ratio = tol / r;
    if (!isfinite(ratio) || ratio >= 2.0) return min_steps;

    double step = 4.0 * asin(sqrt(0.5 * ratio));
    if (step <= 0.0 || !isfinite(step)) return max_steps;

    double raw = ceil(fabs(sweep) / step);
    if (!isfinite(raw) || raw >= (double) max_steps) return max_steps;
    return locus_bound((size_t) raw, min_steps, max_steps);
}


// -----------------------------------------------------------------------------
// procedural noise
// -----------------------------------------------------------------------------

// Stafford Mix13 64-bit integer lattice hash mapped onto [-1.0, 1.0).
static inline double geom_noise_lattice_val(int64_t ix, int64_t iy)
{
    uint64_t h = (uint64_t) ix * 0x9E3779B185EBCA87ULL
               ^ (uint64_t) iy * 0xC2B2AE3D27D4EB4FULL
               ^ 0x165667B19E3779F9ULL;
    h ^= h >> 30;
    h *= 0xBF58476D1CE4E5B9ULL;
    h ^= h >> 27;
    h *= 0x94D049BB133111EBULL;
    h ^= h >> 31;
    return ((double) (h >> 11) * (1.0 / 9007199254740992.0)) * 2.0 - 1.0;
}

static inline int64_t geom_fast_floor_i64(double x)
{
    if (likely(fabs(x) < 4.5e15)) {
        int64_t ix = (int64_t) x;
        return ix - (x < (double) ix);
    }
    return (int64_t) floor(x);
}

static double geom_noise_value_1(double x, double y)
{
    int64_t ix = geom_fast_floor_i64(x);
    int64_t iy = geom_fast_floor_i64(y);
    double fx = x - (double) ix;
    double fy = y - (double) iy;

    double ux = fx * fx * (3.0 - 2.0 * fx);
    double uy = fy * fy * (3.0 - 2.0 * fy);

    double v00 = geom_noise_lattice_val(ix, iy);
    double v10 = geom_noise_lattice_val(ix + 1, iy);
    double v01 = geom_noise_lattice_val(ix, iy + 1);
    double v11 = geom_noise_lattice_val(ix + 1, iy + 1);

    double vx0 = v00 + (v10 - v00) * ux;
    double vx1 = v01 + (v11 - v01) * ux;
    return vx0 + (vx1 - vx0) * uy;
}

// 2-octave fractional Brownian motion (lacunarity 2, gain 0.5, normalized by 2/3 + 1/3).
double geom_noise_fbm2(double x, double y)
{
    if (!f64_all_finite(x, y)) return 0.0;
    // Wrap extreme coordinates before octave 2 scaling so |x| >= DBL_MAX / 2 stays finite.
    if (fabs(x) >= 1e15) x = fmod(x, 65536.0);
    if (fabs(y) >= 1e15) y = fmod(y, 65536.0);
    double o1 = geom_noise_value_1(x, y);
    // Offset octave 2 to break radial symmetry around (0, 0).
    double o2 = geom_noise_value_1(x * 2.0 + 17.3, y * 2.0 - 31.7);
    return (2.0 / 3.0) * o1 + (1.0 / 3.0) * o2;
}
