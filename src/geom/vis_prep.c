/* vis_prep.c
   Rémi Attab (remi.attab@gmail.com), 06 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Phase 1 preparation for CPU 2D visibility polygons: enclosure construction,
// exact 113-bit orientation filtering, Euclidean X-sweep noding of crossings /
// T-junctions / collinear overlaps, hot-point Iterated Snap Rounding, and
// single-pass orientation + reference-ray (+X / cone start) splitting.
//
// References:
// - Lee (1978), "Proximity and Reachability in the Plane"; Asano (1985),
//   "An efficient algorithm for finding the visibility polygon for a polygonal
//   region with holes", Trans. IEICE E68(9) (angular visibility sweep).
// - Hobby (1999), "Practical Segment Intersection with Finite Precision Output",
//   CGTA 13(4); Halperin & Packer (2002), "Iterated Snap Rounding", CGTA 23(2).
//
// See algos/lighting.html (2. CPU 2D Angular-Sweep Visibility Polygons).


// -----------------------------------------------------------------------------
// exact predicates & half-plane helpers
// -----------------------------------------------------------------------------

typedef _Float128 vis_f128;

constexpr size_t vis_max_split_budget = 1u << 18;
constexpr size_t vis_max_node_passes = 32;
constexpr double vis_origin_collinear_eps = 0x1p-49; // ~8 ULPs at unit scale
constexpr double vis_node_snap_eps = 0x1p-51;        // ~2 ULPs hot-pixel hit half-width
constexpr double vis_node_cluster_eps = 0x1p-49;     // ~8 ULPs = 4 * snap_eps cluster radius
constexpr double vis_collinear_sin2_eps = 1e-24;
constexpr double vis_ring_merge_eps = vis_origin_collinear_eps;
constexpr double vis_min_cone_spread = 1e-12;

typedef arr(struct vis_seg_w) vis_seg_w_arr;

struct vis_split
{
    uint32_t seg;
    struct pt p;
};
typedef arr(struct vis_split) vis_split_arr;

struct vis_hot_pt
{
    struct pt p;
    uint32_t rep;
    uint8_t prio;
};
typedef arr(struct vis_hot_pt) vis_hot_arr;

struct vis_rep_grid
{
    pt_arr reps;
    arr(uint32_t) heads;
    arr(uint32_t) next;
    size_t mask;
};

static inline vis_f128 vis_cross128(struct pt a, struct pt b)
{
    return (vis_f128) a.x * (vis_f128) b.y - (vis_f128) a.y * (vis_f128) b.x;
}

static inline vis_f128 vis_dot128(struct pt a, struct pt b)
{
    return (vis_f128) a.x * (vis_f128) b.x + (vis_f128) a.y * (vis_f128) b.y;
}

// Computes u x (a - b) in 113-bit extended floating-point precision.
static inline vis_f128 vis_cross_sub128(struct pt u, struct pt a, struct pt b)
{
    vis_f128 dx = (vis_f128) a.x - (vis_f128) b.x;
    vis_f128 dy = (vis_f128) a.y - (vis_f128) b.y;
    return (vis_f128) u.x * dy - (vis_f128) u.y * dx;
}

static inline vis_f128 vis_orient128(struct pt a, struct pt b, struct pt c)
{
    vis_f128 abx = (vis_f128) b.x - (vis_f128) a.x;
    vis_f128 aby = (vis_f128) b.y - (vis_f128) a.y;
    vis_f128 acx = (vis_f128) c.x - (vis_f128) a.x;
    vis_f128 acy = (vis_f128) c.y - (vis_f128) a.y;
    return abx * acy - aby * acx;
}

static inline int vis_cmp_u32(uint32_t a, uint32_t b)
{
    return (a > b) - (a < b);
}

// Evaluates a + t * (b - a) in 113-bit precision with t clamped to [0, 1] and
// rounds inside the segment's double bounding box to prevent 1-ULP overshoot.
static inline struct pt vis_lerp128_clamped(struct pt a, struct pt b, vis_f128 t)
{
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    double x0 = locus_min(a.x, b.x), x1 = locus_max(a.x, b.x);
    double y0 = locus_min(a.y, b.y), y1 = locus_max(a.y, b.y);
    vis_f128 dx = (vis_f128) b.x - (vis_f128) a.x;
    vis_f128 dy = (vis_f128) b.y - (vis_f128) a.y;
    return make_pt(
            locus_bound((double) ((vis_f128) a.x + t * dx), x0, x1),
            locus_bound((double) ((vis_f128) a.y + t * dy), y0, y1));
}

// Y-down CW half-plane index relative to reference zero-ray u_min:
//   0 for [0, pi)   (u_min x v > 0, or collinear with u_min . v > 0)
//   1 for [pi, 2pi)
// See algos/lighting.html (2.3 Exact Ordering Without atan2 Traps).
static inline int vis_half(struct pt v, struct pt u_min)
{
    vis_f128 c = vis_cross128(u_min, v);
    if (c > 0) return 0;
    if (c < 0) return 1;
    return (vis_dot128(u_min, v) > 0) ? 0 : 1;
}

// Matches vertices aligned strictly with +u_min (u_min x v == 0, u_min . v > 0).
static inline bool vis_on_umin(struct pt v, struct pt u_min)
{
    return vis_cross128(u_min, v) == 0 && vis_dot128(u_min, v) > 0;
}

static inline int vis_cmp_ray(struct pt a, struct pt b, struct pt u_min)
{
    int ha = vis_half(a, u_min);
    int hb = vis_half(b, u_min);
    if (ha != hb) return (ha < hb) ? -1 : 1;
    vis_f128 c = vis_cross128(a, b);
    if (c > 0) return -1;
    if (c < 0) return 1;
    return 0;
}


// -----------------------------------------------------------------------------
// input validation & enclosure construction
// -----------------------------------------------------------------------------

static inline bool vis_bbox_strict_contains(struct bbox b, struct pt p)
{
    return bbox_finite(b) &&
           p.x > b.x0 && p.x < b.x1 &&
           p.y > b.y0 && p.y < b.y1;
}

static bool vis_validate_inputs(
        struct pt origin,
        const struct vis_seg *segs,
        size_t len,
        struct vis_opts opts,
        bool *out_use_cone,
        struct pt *out_umin,
        struct pt *out_umax)
{
    if (!pt_finite(origin)) return false;
    if (len > 0 && !segs) return false;
    if (!bbox_finite(opts.bounds)) return false;
    if (!f64_all_finite(opts.max_radius, opts.dir, opts.spread, opts.tol))
        return false;
    if (opts.max_radius < 0.0 || opts.spread < 0.0) return false;
    if (opts.max_radius <= 0.0 && !vis_bbox_strict_contains(opts.bounds, origin))
        return false;

    for (size_t i = 0; i < len; ++i) {
        if (!pt_finite(pt_sub(segs[i].a, origin)) ||
            !pt_finite(pt_sub(segs[i].b, origin)))
            return false;
    }

    *out_use_cone = false;
    *out_umin = make_pt(1.0, 0.0);
    *out_umax = make_pt(1.0, 0.0);

    if (opts.spread > 0.0 && opts.spread < M_PI) {
        double a_min = opts.dir - opts.spread;
        double a_max = opts.dir + opts.spread;
        struct pt u0 = make_pt(cos(a_min), sin(a_min));
        struct pt u1 = make_pt(cos(a_max), sin(a_max));
        if (!pt_finite(u0) || !pt_finite(u1)) return false;

        // If 2 * spread reaches or wraps back onto u0 within vis_min_cone_spread,
        // treat as a full 360 sweep rather than emitting a sub-epsilon slit.
        vis_f128 c = vis_cross128(u0, u1);
        if (opts.spread > 0.5 * M_PI &&
            vis_dot128(u0, u1) > 0 &&
            c >= -(vis_f128) vis_min_cone_spread) {
            return true;
        }

        *out_use_cone = true;
        *out_umin = u0;
        *out_umax = u1;
    }
    return true;
}

// Filters radial / zero-width walls whose perpendicular distance to origin is
// within vis_origin_collinear_eps * max_c (algos/lighting.html, Sec. 2.4).
static inline bool vis_origin_collinear(struct pt a, struct pt b)
{
    vis_f128 c = vis_cross128(a, b);
    if (c == 0) return true;

    vis_f128 dx = (vis_f128) b.x - (vis_f128) a.x;
    vis_f128 dy = (vis_f128) b.y - (vis_f128) a.y;
    vis_f128 len2 = dx * dx + dy * dy;
    double max_c = locus_max(
            locus_max(fabs(a.x), fabs(a.y)),
            locus_max(fabs(b.x), fabs(b.y)));
    vis_f128 tol = (vis_f128) vis_origin_collinear_eps * (vis_f128) max_c;
    return (c * c) <= (tol * tol) * len2;
}

static bool vis_push_rel_seg(
        struct pt a_rel, struct pt b_rel, vis_seg_w_arr *out)
{
    if (!pt_finite(a_rel) || !pt_finite(b_rel)) return false;
    if (pt_eq(a_rel, b_rel) || vis_origin_collinear(a_rel, b_rel)) return true;
    if (geom_cmp_pt(a_rel, b_rel) > 0)
        a_rel = locus_xchg(&b_rel, a_rel);
    arr_push(out, ((struct vis_seg_w) { .a = a_rel, .b = b_rel }));
    return true;
}

static bool vis_add_bbox_enclosure(
        struct pt origin, struct bbox b, vis_seg_w_arr *out)
{
    struct pt c0 = pt_sub(make_pt(b.x0, b.y0), origin);
    struct pt c1 = pt_sub(make_pt(b.x1, b.y0), origin);
    struct pt c2 = pt_sub(make_pt(b.x1, b.y1), origin);
    struct pt c3 = pt_sub(make_pt(b.x0, b.y1), origin);
    return vis_push_rel_seg(c0, c1, out) &&
           vis_push_rel_seg(c1, c2, out) &&
           vis_push_rel_seg(c2, c3, out) &&
           vis_push_rel_seg(c3, c0, out);
}

static bool vis_add_enclosure(
        struct pt origin, struct vis_opts opts, vis_seg_w_arr *out)
{
    if (opts.max_radius > 0.0) {
        double tol = (opts.tol <= 0.0) ? geom_default_tol : opts.tol;
        size_t steps = geom_arc_steps(
                opts.max_radius, 2.0 * M_PI, tol, curve_ellipse_min, curve_ellipse_max);
        double step_a = (2.0 * M_PI) / (double) steps;

        struct pt first = pt_polar(pt_nil(), opts.max_radius, 0.0);
        struct pt prev = first;
        for (size_t i = 1; i < steps; ++i) {
            struct pt cur = pt_polar(pt_nil(), opts.max_radius, (double) i * step_a);
            if (!vis_push_rel_seg(prev, cur, out)) return false;
            prev = cur;
        }
        if (!vis_push_rel_seg(prev, first, out)) return false;
    }

    if (vis_bbox_strict_contains(opts.bounds, origin)) {
        if (!vis_add_bbox_enclosure(origin, opts.bounds, out)) return false;
    }
    return true;
}


// -----------------------------------------------------------------------------
// orientation & reference-ray (+X / u_min) splitting
// -----------------------------------------------------------------------------

// Orients each noded segment CW around origin (a x b > 0) and splits once at
// +u_min via t = (a x u_min) / ((a x u_min) + (u_min x b)) so all sweep
// intervals live cleanly in [0, 2*pi] (algos/lighting.html, Sec. 2.2 & 2.4).
static void vis_emit_orient_split_umin(
        struct pt u_min, struct vis_seg_w s, vis_seg_w_arr *out)
{
    if (pt_eq(s.a, s.b) || vis_origin_collinear(s.a, s.b)) return;
    vis_f128 c = vis_cross128(s.a, s.b);
    if (c < 0) {
        s.a = locus_xchg(&s.b, s.a);
        s.a_is_zero = locus_xchg(&s.b_is_2pi, s.a_is_zero);
        s.end_at_umin = false;
    }

    if (s.end_at_umin) {
        if (vis_cross128(u_min, s.b) > 0) {
            arr_push(out, s);
            return;
        }
        s.a_is_zero = false;
        s.end_at_umin = false;
    }

    if (vis_on_umin(s.a, u_min)) s.a_is_zero = true;
    if (vis_on_umin(s.b, u_min)) s.b_is_2pi = true;
    if (s.a_is_zero && s.b_is_2pi) return;
    if (s.a_is_zero && vis_cross128(u_min, s.b) <= 0) return;
    if (s.b_is_2pi && vis_cross128(u_min, s.a) >= 0) return;

    if (s.a_is_zero || s.b_is_2pi ||
        vis_half(s.a, u_min) != 1 || vis_half(s.b, u_min) != 0) {
        arr_push(out, s);
        return;
    }

    vis_f128 num = vis_cross128(s.a, u_min);
    vis_f128 den = num + vis_cross128(u_min, s.b);
    struct pt p_cut = vis_lerp128_clamped(s.a, s.b, num / den);
    if (u_min.x == 1.0 && u_min.y == 0.0) p_cut.y = 0.0;

    if (pt_eq(p_cut, s.a) || vis_cross128(s.a, p_cut) <= 0) {
        if (vis_cross128(u_min, s.b) > 0)
            arr_push(out, ((struct vis_seg_w) { .a = s.a, .b = s.b, .a_is_zero = true }));
        return;
    }
    if (pt_eq(p_cut, s.b) || vis_cross128(p_cut, s.b) <= 0) {
        if (vis_cross128(u_min, s.a) < 0)
            arr_push(out, ((struct vis_seg_w) { .a = s.a, .b = s.b, .b_is_2pi = true }));
        // If s.b sits <= 0.5 ULP past rotated u_min so p_cut snapped onto s.b,
        // retain the crossing span [0, angle(s.b)] on u_min with no sub-ULP gap.
        if (vis_cross128(u_min, s.b) > 0) {
            arr_push(out, ((struct vis_seg_w) {
                .a = s.a, .b = s.b, .a_is_zero = true, .end_at_umin = true,
            }));
        }
        return;
    }

    arr_push(out, ((struct vis_seg_w) { .a = s.a, .b = p_cut, .b_is_2pi = true }));
    arr_push(out, ((struct vis_seg_w) { .a = p_cut, .b = s.b, .a_is_zero = true }));
}


// -----------------------------------------------------------------------------
// x-sweep intersection & t-junction noding
// -----------------------------------------------------------------------------

static inline void vis_seg_canon_pts(struct vis_seg_w s, struct pt *lo, struct pt *hi)
{
    if (geom_cmp_pt(s.a, s.b) <= 0) { *lo = s.a; *hi = s.b; }
    else { *lo = s.b; *hi = s.a; }
}

static int vis_cmp_seg_lex(const void *pa, const void *pb)
{
    struct pt a0, a1, b0, b1;
    vis_seg_canon_pts(*(const struct vis_seg_w *) pa, &a0, &a1);
    vis_seg_canon_pts(*(const struct vis_seg_w *) pb, &b0, &b1);
    int c = geom_cmp_pt(a0, b0);
    return c ? c : geom_cmp_pt(a1, b1);
}

static void vis_dedup_segs(vis_seg_w_arr *segs, bool keep_orient)
{
    if (segs->len <= 1) return;
    if (!keep_orient) {
        for (size_t i = 0; i < segs->len; ++i) {
            if (geom_cmp_pt(segs->v[i].a, segs->v[i].b) > 0) {
                segs->v[i].a = locus_xchg(&segs->v[i].b, segs->v[i].a);
                segs->v[i].a_is_zero = locus_xchg(&segs->v[i].b_is_2pi, segs->v[i].a_is_zero);
            }
        }
    }
    arr_sort(segs, vis_cmp_seg_lex);

    size_t write = 0;
    for (size_t i = 0; i < segs->len; ) {
        struct vis_seg_w cur = segs->v[i];
        size_t j = i + 1;
        while (j < segs->len &&
               pt_eq(cur.a, segs->v[j].a) &&
               pt_eq(cur.b, segs->v[j].b)) {
            cur.a_is_zero |= segs->v[j].a_is_zero;
            cur.b_is_2pi |= segs->v[j].b_is_2pi;
            cur.end_at_umin |= segs->v[j].end_at_umin;
            j++;
        }
        segs->v[write++] = cur;
        i = j;
    }
    segs->len = write;
}

static int vis_cmp_seg_min_x(const void *pa, const void *pb, void *ctx)
{
    uint32_t ia = *(const uint32_t *) pa;
    uint32_t ib = *(const uint32_t *) pb;
    const struct vis_seg_w *segs = ctx;
    double xa = locus_min(segs[ia].a.x, segs[ia].b.x);
    double xb = locus_min(segs[ib].a.x, segs[ib].b.x);
    if (xa != xb) return (xa < xb) ? -1 : 1;
    return vis_cmp_u32(ia, ib);
}

static inline bool vis_strict_seg_interior(struct pt a, struct pt b, struct pt p)
{
    if (pt_eq(p, a) || pt_eq(p, b)) return false;
    if (!geom_on_seg(a, b, p)) return false;
    vis_f128 dx = (vis_f128) b.x - (vis_f128) a.x;
    vis_f128 dy = (vis_f128) b.y - (vis_f128) a.y;
    vis_f128 t0 = ((vis_f128) p.x - (vis_f128) a.x) * dx +
                  ((vis_f128) p.y - (vis_f128) a.y) * dy;
    vis_f128 t1 = ((vis_f128) b.x - (vis_f128) p.x) * dx +
                  ((vis_f128) b.y - (vis_f128) p.y) * dy;
    return t0 > 0 && t1 > 0;
}

static inline void vis_push_split_if_strict(
        uint32_t seg, struct pt a, struct pt b, struct pt p, vis_split_arr *splits)
{
    if (!vis_strict_seg_interior(a, b, p)) return;
    arr_push(splits, ((struct vis_split) { .seg = seg, .p = p }));
}

static inline double vis_pt_scale(struct pt p)
{
    return fmax(fabs(p.x), fabs(p.y));
}

static inline double vis_pt_max_coord(struct pt a, struct pt b)
{
    return fmax(vis_pt_scale(a), vis_pt_scale(b));
}

static inline bool vis_pt_within_ulps(struct pt a, struct pt b, double scale)
{
    double s = fmax(scale, vis_pt_max_coord(a, b));
    double tol = vis_origin_collinear_eps * s;
    return fabs(a.x - b.x) <= tol && fabs(a.y - b.y) <= tol;
}

// Solves p = a + t * (b - a) at the 113-bit crossing of a->b and c->d using
// t = ((c - a) x (d - c)) / ((b - a) x (d - c)) clamped to both segments'
// shared bounding box (algos/lighting.html, Sec. 2.2).
static void vis_cross_proper_pair(
        uint32_t i, struct pt a, struct pt b,
        uint32_t j, struct pt c, struct pt d,
        vis_split_arr *splits)
{
    vis_f128 rx = (vis_f128) b.x - (vis_f128) a.x;
    vis_f128 ry = (vis_f128) b.y - (vis_f128) a.y;
    vis_f128 sx = (vis_f128) d.x - (vis_f128) c.x;
    vis_f128 sy = (vis_f128) d.y - (vis_f128) c.y;
    vis_f128 denom = rx * sy - ry * sx;
    if (denom == 0) return;

    vis_f128 qpx = (vis_f128) c.x - (vis_f128) a.x;
    vis_f128 qpy = (vis_f128) c.y - (vis_f128) a.y;
    vis_f128 t = (qpx * sy - qpy * sx) / denom;

    double ix0 = locus_max(locus_min(a.x, b.x), locus_min(c.x, d.x));
    double ix1 = locus_min(locus_max(a.x, b.x), locus_max(c.x, d.x));
    double iy0 = locus_max(locus_min(a.y, b.y), locus_min(c.y, d.y));
    double iy1 = locus_min(locus_max(a.y, b.y), locus_max(c.y, d.y));
    if (ix0 > ix1 || iy0 > iy1) return;

    struct pt p = vis_lerp128_clamped(a, b, t);
    p.x = locus_bound(p.x, ix0, ix1);
    p.y = locus_bound(p.y, iy0, iy1);

    // Snap near-endpoint crossings onto an existing endpoint inside the shared
    // bbox using the pair's coordinate scale so 1-ULP rounding near an axis
    // cannot march a split point across 32 passes.
    double scale = fmax(vis_pt_max_coord(a, b), vis_pt_max_coord(c, d));
    struct pt ends[4] = { a, b, c, d };
    double best_d2 = INFINITY;
    struct pt snapped = p;
    for (size_t k = 0; k < 4; ++k) {
        struct pt e = ends[k];
        if (e.x < ix0 || e.x > ix1 || e.y < iy0 || e.y > iy1) continue;
        if (!vis_pt_within_ulps(p, e, scale)) continue;
        double d2 = pt_dist2(p, e);
        if (d2 < best_d2) {
            best_d2 = d2;
            snapped = e;
        }
    }
    p = snapped;

    vis_push_split_if_strict(i, a, b, p, splits);
    vis_push_split_if_strict(j, c, d, p, splits);
}

static void vis_cross_pair(
        const struct vis_seg_w *segs,
        uint32_t i,
        uint32_t j,
        vis_split_arr *splits)
{
    struct pt a = segs[i].a, b = segs[i].b;
    struct pt c = segs[j].a, d = segs[j].b;

    vis_f128 o1 = vis_orient128(a, b, c);
    vis_f128 o2 = vis_orient128(a, b, d);
    vis_f128 o3 = vis_orient128(c, d, a);
    vis_f128 o4 = vis_orient128(c, d, b);

    bool opp12 = (o1 > 0 && o2 < 0) || (o1 < 0 && o2 > 0);
    bool opp34 = (o3 > 0 && o4 < 0) || (o3 < 0 && o4 > 0);
    if (opp12 && opp34) {
        vis_cross_proper_pair(i, a, b, j, c, d, splits);
        return;
    }

    if (o1 == 0) vis_push_split_if_strict(i, a, b, c, splits);
    if (o2 == 0) vis_push_split_if_strict(i, a, b, d, splits);
    if (o3 == 0) vis_push_split_if_strict(j, c, d, a, splits);
    if (o4 == 0) vis_push_split_if_strict(j, c, d, b, splits);
}

static int vis_cmp_split_seg(const void *pa, const void *pb)
{
    const struct vis_split *a = pa;
    const struct vis_split *b = pb;
    return vis_cmp_u32(a->seg, b->seg);
}

static int vis_cmp_pt_proj(const void *pa, const void *pb, void *ctx)
{
    const struct pt *a = pa;
    const struct pt *b = pb;
    const struct vis_seg_w *s = ctx;
    vis_f128 dx = (vis_f128) s->b.x - (vis_f128) s->a.x;
    vis_f128 dy = (vis_f128) s->b.y - (vis_f128) s->a.y;
    vis_f128 ta = ((vis_f128) a->x - (vis_f128) s->a.x) * dx +
                  ((vis_f128) a->y - (vis_f128) s->a.y) * dy;
    vis_f128 tb = ((vis_f128) b->x - (vis_f128) s->a.x) * dx +
                  ((vis_f128) b->y - (vis_f128) s->a.y) * dy;
    if (ta != tb) return (ta < tb) ? -1 : 1;
    return geom_cmp_pt(*a, *b);
}

static inline bool vis_pt_strict_proj(struct pt a, struct pt b, struct pt p)
{
    if (pt_eq(p, a) || pt_eq(p, b)) return false;
    vis_f128 dx = (vis_f128) b.x - (vis_f128) a.x;
    vis_f128 dy = (vis_f128) b.y - (vis_f128) a.y;
    vis_f128 dot_a = ((vis_f128) p.x - (vis_f128) a.x) * dx +
                     ((vis_f128) p.y - (vis_f128) a.y) * dy;
    vis_f128 dot_b = ((vis_f128) b.x - (vis_f128) p.x) * dx +
                     ((vis_f128) b.y - (vis_f128) p.y) * dy;
    return dot_a > 0 && dot_b > 0;
}

static inline void vis_push_noded_piece(
        struct pt u_min,
        struct vis_seg_w seg,
        bool keep_orient,
        vis_seg_w_arr *next)
{
    if (!keep_orient) arr_push(next, seg);
    else vis_emit_orient_split_umin(u_min, seg, next);
}

static void vis_apply_seg_splits(
        struct pt u_min,
        struct vis_seg_w s,
        const struct vis_split *splits,
        size_t k0,
        size_t k1,
        bool keep_orient,
        pt_arr *pts,
        vis_seg_w_arr *next,
        size_t *applied)
{
    arr_clear(pts);
    for (size_t k = k0; k < k1; ++k)
        arr_push(pts, splits[k].p);
    arr_sort_r(pts, vis_cmp_pt_proj, &s);

    struct pt prev = s.a;
    for (size_t m = 0; m < pts->len; ++m) {
        struct pt p = pts->v[m];
        if (pt_eq(p, prev) || pt_eq(p, s.b)) continue;
        if (!vis_pt_strict_proj(prev, s.b, p)) continue;
        bool is_first = pt_eq(prev, s.a);
        vis_push_noded_piece(u_min, (struct vis_seg_w) {
            .a = prev,
            .b = p,
            .a_is_zero = is_first && s.a_is_zero,
            .end_at_umin = is_first && s.end_at_umin,
        }, keep_orient, next);
        prev = p;
        (*applied)++;
    }
    bool tail_first = pt_eq(prev, s.a);
    vis_push_noded_piece(u_min, (struct vis_seg_w) {
        .a = prev,
        .b = s.b,
        .a_is_zero = tail_first && s.a_is_zero,
        .b_is_2pi = s.b_is_2pi,
        .end_at_umin = tail_first && s.end_at_umin,
    }, keep_orient, next);
}

static int vis_cmp_pt_lex(const void *pa, const void *pb)
{
    return geom_cmp_pt(*(const struct pt *) pa, *(const struct pt *) pb);
}

static inline double vis_pt_snap_r(struct pt h)
{
    double s = vis_pt_scale(h);
    return (s < 0x1p-959) ? 0.0 : vis_node_snap_eps * s;
}

static inline double vis_seg_snap_bound_r(struct vis_seg_w s)
{
    return 2.0 * vis_node_snap_eps * vis_pt_max_coord(s.a, s.b);
}

static int vis_cmp_seg_snap_x(const void *pa, const void *pb, void *ctx)
{
    uint32_t ia = *(const uint32_t *) pa;
    uint32_t ib = *(const uint32_t *) pb;
    const struct vis_seg_w *segs = ctx;
    double xa = locus_min(segs[ia].a.x, segs[ia].b.x) - vis_seg_snap_bound_r(segs[ia]);
    double xb = locus_min(segs[ib].a.x, segs[ib].b.x) - vis_seg_snap_bound_r(segs[ib]);
    if (xa != xb) return (xa < xb) ? -1 : 1;
    return vis_cmp_u32(ia, ib);
}

static bool vis_seg_hits_hot_pt(struct vis_seg_w s, struct pt h)
{
    if (pt_eq(h, s.a) || pt_eq(h, s.b)) return false;

    double r = vis_pt_snap_r(h);
    if (r <= 0.0) return false;
    if (h.x < locus_min(s.a.x, s.b.x) - r || h.x > locus_max(s.a.x, s.b.x) + r ||
        h.y < locus_min(s.a.y, s.b.y) - r || h.y > locus_max(s.a.y, s.b.y) + r) {
        return false;
    }

    vis_f128 dx = (vis_f128) s.b.x - (vis_f128) s.a.x;
    vis_f128 dy = (vis_f128) s.b.y - (vis_f128) s.a.y;
    vis_f128 hx = (vis_f128) h.x - (vis_f128) s.a.x;
    vis_f128 hy = (vis_f128) h.y - (vis_f128) s.a.y;
    vis_f128 dot_a = hx * dx + hy * dy;
    vis_f128 dot_b = ((vis_f128) s.b.x - (vis_f128) h.x) * dx +
                     ((vis_f128) s.b.y - (vis_f128) h.y) * dy;
    if (dot_a <= 0 || dot_b <= 0) return false;

    vis_f128 c = hx * dy - hy * dx;
    if (c < 0) c = -c;
    vis_f128 adx = (dx < 0) ? -dx : dx;
    vis_f128 ady = (dy < 0) ? -dy : dy;
    return c < (vis_f128) r * (adx + ady);
}

static bool vis_collect_pass_splits(
        const vis_seg_w_arr *segs,
        size_t split_budget,
        size_t total_splits,
        vis_split_arr *splits)
{
    locus_cleanup(arr_cleanup) arr(uint32_t) order = {0};
    arr_reserve(&order, segs->len);
    for (uint32_t i = 0; i < (uint32_t) segs->len; ++i)
        arr_push(&order, i);
    arr_sort_r(&order, vis_cmp_seg_min_x, segs->v);

    for (size_t ii = 0; ii < order.len; ++ii) {
        uint32_t i = order.v[ii];
        struct pt ai = segs->v[i].a, bi = segs->v[i].b;
        double max_xi = locus_max(ai.x, bi.x);
        double min_yi = locus_min(ai.y, bi.y);
        double max_yi = locus_max(ai.y, bi.y);

        for (size_t jj = ii + 1; jj < order.len; ++jj) {
            uint32_t j = order.v[jj];
            struct pt aj = segs->v[j].a, bj = segs->v[j].b;
            if (locus_min(aj.x, bj.x) > max_xi) break;
            if (max_yi < locus_min(aj.y, bj.y) || locus_max(aj.y, bj.y) < min_yi)
                continue;

            vis_cross_pair(segs->v, i, j, splits);
            if (total_splits + splits->len > split_budget) return false;
        }
    }
    return true;
}

static inline int vis_pt_binade(struct pt p)
{
    double s = vis_pt_scale(p);
    return (s < 0x1p-960) ? INT_MIN : ilogb(s);
}

static inline double vis_binade_cell(int b)
{
    return (b == INT_MIN) ? 0.0 : ldexp(1.0, b - 47);
}

static inline uint64_t vis_hash_cell(int b, int64_t ix, int64_t iy)
{
    uint64_t h = hash_u64((uint64_t) (uint32_t) b);
    h = hash_u64(h ^ (uint64_t) ix);
    return hash_u64(h ^ (uint64_t) iy);
}

static void vis_rep_grid_free(struct vis_rep_grid *g)
{
    arr_free(&g->reps);
    arr_free(&g->heads);
    arr_free(&g->next);
    g->mask = 0;
}

static void vis_rep_grid_init(struct vis_rep_grid *g, size_t expected)
{
    size_t want = locus_max((size_t) 16, expected * 2);
    size_t cap = stdc_bit_ceil(want);
    arr_resize(&g->heads, cap);
    arr_reserve(&g->reps, expected);
    arr_reserve(&g->next, expected);
    g->mask = cap - 1;
}

static void vis_grid_search_bucket(
        const struct vis_rep_grid *g,
        struct pt p,
        double sp,
        uint64_t slot,
        vis_f128 *best_d2,
        uint32_t *best_rep)
{
    for (uint32_t cur = g->heads.v[slot]; cur; cur = g->next.v[cur - 1]) {
        uint32_t rid = cur - 1;
        struct pt r = g->reps.v[rid];
        double smax = fmax(sp, vis_pt_scale(r));
        vis_f128 rad = (smax < 0x1p-959)
            ? 0
            : (vis_f128) vis_node_cluster_eps * (vis_f128) smax;
        vis_f128 rx = (vis_f128) p.x - (vis_f128) r.x;
        vis_f128 ry = (vis_f128) p.y - (vis_f128) r.y;
        vis_f128 d2 = rx * rx + ry * ry;
        if (d2 <= rad * rad && (d2 < *best_d2 || (d2 == *best_d2 && rid < *best_rep))) {
            *best_d2 = d2;
            *best_rep = rid;
        }
    }
}

static void vis_grid_search_binade(
        const struct vis_rep_grid *g,
        struct pt p,
        int b,
        vis_f128 *best_d2,
        uint32_t *best_rep)
{
    double sp = vis_pt_scale(p);
    if (b == INT_MIN) {
        uint64_t slot = vis_hash_cell(INT_MIN, 0, 0) & g->mask;
        vis_grid_search_bucket(g, p, sp, slot, best_d2, best_rep);
        return;
    }

    double cell = vis_binade_cell(b);
    int64_t ix0 = (int64_t) floor(p.x / cell);
    int64_t iy0 = (int64_t) floor(p.y / cell);
    for (int dx = -1; dx <= 1; ++dx) {
        for (int dy = -1; dy <= 1; ++dy) {
            uint64_t slot = vis_hash_cell(b, ix0 + dx, iy0 + dy) & g->mask;
            vis_grid_search_bucket(g, p, sp, slot, best_d2, best_rep);
        }
    }
}

static uint32_t vis_rep_grid_find(const struct vis_rep_grid *g, struct pt p)
{
    int b = vis_pt_binade(p);
    vis_f128 best_d2 = (vis_f128) INFINITY;
    uint32_t best_rep = UINT32_MAX;
    vis_grid_search_binade(g, p, b, &best_d2, &best_rep);
    if (b == INT_MIN) return best_rep;

    double s = vis_pt_scale(p);
    double lo = ldexp(1.0, b);
    double hi = ldexp(1.0, b + 1);
    if (b > -960 && s <= lo * (1.0 + 4.0 * vis_node_cluster_eps))
        vis_grid_search_binade(g, p, b - 1, &best_d2, &best_rep);
    if (s >= hi * (1.0 - 4.0 * vis_node_cluster_eps))
        vis_grid_search_binade(g, p, b + 1, &best_d2, &best_rep);
    return best_rep;
}

static uint32_t vis_rep_grid_insert(struct vis_rep_grid *g, struct pt p)
{
    uint32_t id = (uint32_t) g->reps.len;
    arr_push(&g->reps, p);

    int b = vis_pt_binade(p);
    int64_t ix = 0, iy = 0;
    if (b != INT_MIN) {
        double cell = vis_binade_cell(b);
        ix = (int64_t) floor(p.x / cell);
        iy = (int64_t) floor(p.y / cell);
    }
    uint64_t slot = vis_hash_cell(b, ix, iy) & g->mask;
    arr_push(&g->next, g->heads.v[slot]);
    g->heads.v[slot] = id + 1;
    return id;
}

static int vis_cmp_hot_lex(const void *pa, const void *pb)
{
    const struct vis_hot_pt *a = pa;
    const struct vis_hot_pt *b = pb;
    int c = geom_cmp_pt(a->p, b->p);
    if (c != 0) return c;
    return (b->prio > a->prio) - (b->prio < a->prio);
}

static int vis_cmp_hot_order(const void *pa, const void *pb, void *ctx)
{
    uint32_t ia = *(const uint32_t *) pa;
    uint32_t ib = *(const uint32_t *) pb;
    const struct vis_hot_pt *hot = ctx;
    if (hot[ia].prio != hot[ib].prio)
        return (hot[ib].prio > hot[ia].prio) - (hot[ib].prio < hot[ia].prio);
    return vis_cmp_u32(ia, ib);
}

static uint32_t vis_hot_lookup(const vis_hot_arr *hot, struct pt p)
{
    size_t lo = 0, hi = hot->len;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int c = geom_cmp_pt(hot->v[mid].p, p);
        if (c == 0) return hot->v[mid].rep;
        if (c < 0) lo = mid + 1;
        else hi = mid;
    }
    assert(false);
    return UINT32_MAX;
}

static inline uint8_t vis_hot_end_prio(
        struct vis_seg_w s, bool is_a, bool keep_orient)
{
    if (!keep_orient) return 1;
    bool anchored = is_a
        ? (s.a_is_zero || s.end_at_umin)
        : (s.b_is_2pi || s.end_at_umin);
    return anchored ? 2 : 1;
}

// Clusters all segment endpoints and raw intersection points into pairwise
// disjoint canonical representatives separated by > vis_node_cluster_eps * scale
// so nearby floating-point intersections unify instead of drifting across passes.
static void vis_cluster_hot_pts(
        const vis_seg_w_arr *segs,
        const vis_split_arr *splits,
        bool keep_orient,
        vis_hot_arr *hot,
        pt_arr *reps)
{
    arr_clear(hot);
    arr_reserve(hot, segs->len * 2 + splits->len);
    for (size_t i = 0; i < segs->len; ++i) {
        struct vis_seg_w s = segs->v[i];
        arr_push(hot, ((struct vis_hot_pt) { .p = s.a, .prio = vis_hot_end_prio(s, true, keep_orient) }));
        arr_push(hot, ((struct vis_hot_pt) { .p = s.b, .prio = vis_hot_end_prio(s, false, keep_orient) }));
    }
    for (size_t k = 0; k < splits->len; ++k)
        arr_push(hot, ((struct vis_hot_pt) { .p = splits->v[k].p, .prio = 0 }));

    arr_sort(hot, vis_cmp_hot_lex);
    size_t write = 0;
    for (size_t i = 0; i < hot->len; ++i) {
        if (write > 0 && pt_eq(hot->v[write - 1].p, hot->v[i].p)) continue;
        hot->v[write++] = hot->v[i];
    }
    hot->len = write;

    locus_cleanup(arr_cleanup) arr(uint32_t) order = {0};
    arr_reserve(&order, hot->len);
    for (uint32_t i = 0; i < (uint32_t) hot->len; ++i)
        arr_push(&order, i);
    arr_sort_r(&order, vis_cmp_hot_order, hot->v);

    locus_cleanup(vis_rep_grid_free) struct vis_rep_grid grid = {0};
    vis_rep_grid_init(&grid, hot->len);
    for (size_t oi = 0; oi < order.len; ++oi) {
        uint32_t idx = order.v[oi];
        uint32_t rep = vis_rep_grid_find(&grid, hot->v[idx].p);
        if (rep == UINT32_MAX) rep = vis_rep_grid_insert(&grid, hot->v[idx].p);
        hot->v[idx].rep = rep;
    }

    arr_clear(reps);
    arr_append(reps, grid.reps.v, grid.reps.len);
}

static int vis_cmp_split_pt_seg(const void *pa, const void *pb)
{
    const struct vis_split *a = pa;
    const struct vis_split *b = pb;
    int c = geom_cmp_pt(a->p, b->p);
    return c ? c : vis_cmp_u32(a->seg, b->seg);
}

static inline bool vis_split_has_seg(
        const struct vis_split *splits, size_t lo, size_t hi, uint32_t seg)
{
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (splits[mid].seg == seg) return true;
        if (splits[mid].seg < seg) lo = mid + 1;
        else hi = mid;
    }
    return false;
}

static void vis_remap_segs_and_splits(
        const vis_seg_w_arr *segs,
        const vis_hot_arr *hot,
        const pt_arr *reps,
        vis_seg_w_arr *snapped,
        vis_split_arr *splits,
        bool *changed)
{
    locus_cleanup(arr_cleanup) arr(uint32_t) seg_map = {0};
    arr_reserve(&seg_map, segs->len);
    arr_clear(snapped);
    arr_reserve(snapped, segs->len);

    for (size_t i = 0; i < segs->len; ++i) {
        struct vis_seg_w s = segs->v[i];
        struct pt ra = reps->v[vis_hot_lookup(hot, s.a)];
        struct pt rb = reps->v[vis_hot_lookup(hot, s.b)];
        if (!pt_eq(ra, s.a) || !pt_eq(rb, s.b)) *changed = true;
        if (pt_eq(ra, rb)) {
            arr_push(&seg_map, UINT32_MAX);
            continue;
        }
        s.a = ra;
        s.b = rb;
        arr_push(&seg_map, (uint32_t) snapped->len);
        arr_push(snapped, s);
    }

    size_t write = 0;
    for (size_t k = 0; k < splits->len; ++k) {
        uint32_t si = seg_map.v[splits->v[k].seg];
        if (si == UINT32_MAX) continue;
        struct pt rp = reps->v[vis_hot_lookup(hot, splits->v[k].p)];
        struct vis_seg_w s = snapped->v[si];
        if (!vis_pt_strict_proj(s.a, s.b, rp)) continue;
        splits->v[write++] = (struct vis_split) { .seg = si, .p = rp };
    }
    splits->len = write;
    arr_sort(splits, vis_cmp_split_pt_seg);
    arr_unique(splits, vis_cmp_split_pt_seg);
}

// Stage 2 hot-point Iterated Snap Rounding (Hobby 1999; Halperin & Packer 2002):
// clusters hot points into disjoint canonical representatives, snaps endpoints
// and crossing splits onto them, and splits any segment entering a hot pixel.
static bool vis_snap_hot_pts(
        const vis_seg_w_arr *segs,
        bool keep_orient,
        size_t split_budget,
        size_t total_splits,
        vis_seg_w_arr *snapped,
        vis_split_arr *splits,
        bool *changed)
{
    locus_cleanup(arr_cleanup) vis_hot_arr hot = {0};
    locus_cleanup(arr_cleanup) pt_arr reps = {0};
    vis_cluster_hot_pts(segs, splits, keep_orient, &hot, &reps);
    vis_remap_segs_and_splits(segs, &hot, &reps, snapped, splits, changed);
    arr_sort(&reps, vis_cmp_pt_lex);

    size_t n0 = splits->len;
    locus_cleanup(arr_cleanup) arr(uint32_t) order = {0};
    locus_cleanup(arr_cleanup) arr(uint32_t) active = {0};
    arr_reserve(&order, snapped->len);
    for (uint32_t i = 0; i < (uint32_t) snapped->len; ++i)
        arr_push(&order, i);
    arr_sort_r(&order, vis_cmp_seg_snap_x, snapped->v);

    size_t seg_cur = 0, sp0 = 0;
    for (size_t hi = 0; hi < reps.len; ++hi) {
        struct pt h = reps.v[hi];
        while (sp0 < n0 && geom_cmp_pt(splits->v[sp0].p, h) < 0) sp0++;
        size_t sp1 = sp0;
        while (sp1 < n0 && pt_eq(splits->v[sp1].p, h)) sp1++;

        for (size_t a_i = 0; a_i < active.len; ) {
            struct vis_seg_w s = snapped->v[active.v[a_i]];
            if (locus_max(s.a.x, s.b.x) + vis_seg_snap_bound_r(s) < h.x)
                active.v[a_i] = active.v[--active.len];
            else
                a_i++;
        }
        while (seg_cur < order.len) {
            uint32_t sid = order.v[seg_cur];
            struct vis_seg_w s = snapped->v[sid];
            double r = vis_seg_snap_bound_r(s);
            if (locus_min(s.a.x, s.b.x) - r > h.x) break;
            seg_cur++;
            if (locus_max(s.a.x, s.b.x) + r >= h.x) arr_push(&active, sid);
        }
        for (size_t a_i = 0; a_i < active.len; ++a_i) {
            uint32_t sid = active.v[a_i];
            if (vis_split_has_seg(splits->v, sp0, sp1, sid)) continue;
            if (!vis_seg_hits_hot_pt(snapped->v[sid], h)) continue;
            arr_push(splits, ((struct vis_split) { .seg = sid, .p = h }));
            if (total_splits + splits->len > split_budget) return false;
        }
    }
    return true;
}

static bool vis_node_segments(
        struct pt u_min,
        vis_seg_w_arr *segs,
        size_t split_budget,
        size_t *total_splits,
        bool keep_orient)
{
    locus_cleanup(arr_cleanup) vis_split_arr splits = {0};
    locus_cleanup(arr_cleanup) vis_seg_w_arr snapped = {0};
    locus_cleanup(arr_cleanup) vis_seg_w_arr next = {0};
    locus_cleanup(arr_cleanup) pt_arr pts = {0};

    for (size_t pass = 0; pass < vis_max_node_passes; ++pass) {
        vis_dedup_segs(segs, keep_orient);
        if (segs->len <= 1) return true;

        arr_clear(&splits);
        if (!vis_collect_pass_splits(segs, split_budget, *total_splits, &splits))
            return false;
        if (!splits.len) return true;

        bool changed = false;
        if (!vis_snap_hot_pts(
                segs, keep_orient, split_budget, *total_splits,
                &snapped, &splits, &changed)) {
            return false;
        }

        arr_sort(&splits, vis_cmp_split_seg);
        arr_clear(&next);
        size_t applied = 0;
        size_t k = 0;
        for (uint32_t i = 0; i < (uint32_t) snapped.len; ++i) {
            size_t k0 = k;
            while (k < splits.len && splits.v[k].seg == i)
                k++;
            if (k == k0) vis_push_noded_piece(u_min, snapped.v[i], keep_orient, &next);
            else {
                vis_apply_seg_splits(
                        u_min, snapped.v[i], splits.v, k0, k,
                        keep_orient, &pts, &next, &applied);
            }
        }

        if (!changed && !applied) return true;
        *total_splits += applied;
        if (*total_splits > split_budget) return false;
        arr_copy(segs, &next);
        if (segs->len > split_budget) return false;
    }

    return false;
}

static bool vis_prepare_segments(
        struct pt origin,
        const struct vis_seg *in_segs,
        size_t len,
        struct vis_opts opts,
        struct pt u_min,
        vis_seg_w_arr *out_segs)
{
    locus_cleanup(arr_cleanup) vis_seg_w_arr raw = {0};
    arr_reserve(&raw, len + 64);

    if (!vis_add_enclosure(origin, opts, &raw)) return false;
    for (size_t i = 0; i < len; ++i) {
        struct pt a_rel = pt_sub(in_segs[i].a, origin);
        struct pt b_rel = pt_sub(in_segs[i].b, origin);
        if (!vis_push_rel_seg(a_rel, b_rel, &raw)) return false;
    }

    size_t n_init = raw.len;
    size_t split_budget = (n_init > 512)
        ? vis_max_split_budget
        : locus_min(n_init * n_init + 4096, vis_max_split_budget);
    size_t total_splits = 0;

    // Node in Euclidean space before +u_min splitting, then re-node out_segs
    // preserving CW flags so 0.5-ULP p_cut rounding never leaves a new crossing.
    if (!vis_node_segments(u_min, &raw, split_budget, &total_splits, false))
        return false;

    arr_clear(out_segs);
    arr_reserve(out_segs, raw.len + 8);
    for (size_t i = 0; i < raw.len; ++i)
        vis_emit_orient_split_umin(u_min, raw.v[i], out_segs);

    return vis_node_segments(u_min, out_segs, split_budget, &total_splits, true);
}
