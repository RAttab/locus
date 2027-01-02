/* vis_prep.c
   Rémi Attab (remi.attab@gmail.com), 06 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Phase 1a preparation for CPU 2D visibility polygons: enclosure construction,
// exact 113-bit orientation filtering, pairwise crossing / T-junction /
// collinear overlap detection, and single-pass orientation + reference-ray
// (+X / cone start) splitting. Iterative hot-point Iterated Snap Rounding lives
// in vis_node.c.
//
// References:
// - Lee (1978), "Proximity and Reachability in the Plane"; Asano (1985),
//   "An efficient algorithm for finding the visibility polygon for a polygonal
//   region with holes", Trans. IEICE E68(9) (angular visibility sweep).
//
// See algos/lighting.html (2. CPU 2D Angular-Sweep Visibility Polygons).


// -----------------------------------------------------------------------------
// exact predicates & half-plane helpers
// -----------------------------------------------------------------------------

typedef _Float128 vis_f128;

constexpr double vis_origin_collinear_eps = 0x1p-49; // ~8 ULPs at unit scale
constexpr double vis_collinear_sin2_eps = 1e-24;
constexpr double vis_ring_merge_eps = vis_origin_collinear_eps;
constexpr double vis_min_cone_spread = 1e-12;
constexpr double vis_min_norm_area = 1e-15; // matches tri_area_eps in poly_tri.c

typedef arr(struct vis_seg_w) vis_seg_w_arr;

struct vis_split
{
    uint32_t seg;
    struct pt p;
};
typedef arr(struct vis_split) vis_split_arr;

struct vis_umin_cuts
{
    pt_arr pts;
    arr(uint32_t) segs;
};

static void vis_umin_cuts_free(struct vis_umin_cuts *c)
{
    arr_free(&c->pts);
    arr_free(&c->segs);
}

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

static inline int vis_cross_sign(struct pt a, struct pt b)
{
    double l = a.x * b.y;
    double r = a.y * b.x;
    double det = l - r;
    double sum = fabs(l) + fabs(r);
    double err = 4.4408920985006262e-16 * sum;
    if (isfinite(err) && sum >= 0x1p-960 && fabs(det) > err)
        return (det > 0.0) ? 1 : -1;
    vis_f128 c = vis_cross128(a, b);
    return (c > 0) - (c < 0);
}

static inline int vis_orient_sign(struct pt a, struct pt b, struct pt c)
{
    double l = (b.x - a.x) * (c.y - a.y);
    double r = (b.y - a.y) * (c.x - a.x);
    double det = l - r;
    double sum = fabs(l) + fabs(r);
    double err = 3.3306690738754716e-16 * sum;
    if (isfinite(err) && sum >= 0x1p-960 && fabs(det) > err)
        return (det > 0.0) ? 1 : -1;
    vis_f128 o = vis_orient128(a, b, c);
    return (o > 0) - (o < 0);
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
    int s = vis_cross_sign(u_min, v);
    if (s > 0) return 0;
    if (s < 0) return 1;
    return (vis_dot128(u_min, v) > 0) ? 0 : 1;
}

// Matches vertices aligned strictly with +u_min (u_min x v == 0, u_min . v > 0).
static inline bool vis_on_umin(struct pt v, struct pt u_min)
{
    return vis_cross_sign(u_min, v) == 0 && vis_dot128(u_min, v) > 0;
}

static inline int vis_cmp_ray(struct pt a, struct pt b, struct pt u_min)
{
    int ha = vis_half(a, u_min);
    int hb = vis_half(b, u_min);
    if (ha != hb) return (ha < hb) ? -1 : 1;
    int s = vis_cross_sign(a, b);
    return -s;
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

struct vis_cone
{
    bool active;
    struct pt umin, umax;
};

static bool vis_validate_inputs(
        struct pt origin,
        const struct vis_seg *segs,
        size_t len,
        struct vis_opts opts,
        struct vis_cone *out)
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

    *out = (struct vis_cone) {
        .active = false,
        .umin = make_pt(1.0, 0.0),
        .umax = make_pt(1.0, 0.0),
    };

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

        out->active = true;
        out->umin = u0;
        out->umax = u1;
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
        struct pt u_min, struct vis_seg_w s,
        struct vis_umin_cuts *opt_cuts, vis_seg_w_arr *out)
{
    if (pt_eq(s.a, s.b)) return;
    int cs = vis_cross_sign(s.a, s.b);
    if (cs == 0) return;
    if (cs < 0) {
        s.a = locus_xchg(&s.b, s.a);
        s.a_is_zero = locus_xchg(&s.b_is_2pi, s.a_is_zero);
        s.end_at_umin = false;
    }

    if (s.end_at_umin) {
        if (vis_cross_sign(u_min, s.b) > 0) {
            arr_push(out, s);
            return;
        }
        s.a_is_zero = false;
        s.end_at_umin = false;
    }

    if (vis_on_umin(s.a, u_min)) s.a_is_zero = true;
    if (vis_on_umin(s.b, u_min)) s.b_is_2pi = true;
    if (s.a_is_zero && s.b_is_2pi) return;
    if (s.a_is_zero && vis_dot128(u_min, s.b) > 0 && vis_cross_sign(u_min, s.b) <= 0)
        return;
    if (s.b_is_2pi && vis_dot128(u_min, s.a) > 0 && vis_cross_sign(u_min, s.a) >= 0)
        return;

    if (s.a_is_zero || s.b_is_2pi ||
        vis_half(s.a, u_min) != 1 || vis_half(s.b, u_min) != 0) {
        arr_push(out, s);
        return;
    }

    vis_f128 num = vis_cross128(s.a, u_min);
    vis_f128 den = num + vis_cross128(u_min, s.b);
    struct pt p_cut = vis_lerp128_clamped(s.a, s.b, num / den);
    if (u_min.x == 1.0 && u_min.y == 0.0) p_cut.y = 0.0;

    if (pt_eq(p_cut, s.a) || vis_cross_sign(s.a, p_cut) <= 0) {
        if (vis_cross_sign(u_min, s.b) > 0)
            arr_push(out, ((struct vis_seg_w) { .a = s.a, .b = s.b, .a_is_zero = true }));
        return;
    }
    if (pt_eq(p_cut, s.b) || vis_cross_sign(p_cut, s.b) <= 0) {
        if (vis_cross_sign(u_min, s.a) < 0)
            arr_push(out, ((struct vis_seg_w) { .a = s.a, .b = s.b, .b_is_2pi = true }));
        // If s.b sits <= 0.5 ULP past rotated u_min so p_cut snapped onto s.b,
        // retain the crossing span [0, angle(s.b)] on u_min with no sub-ULP gap.
        if (vis_cross_sign(u_min, s.b) > 0) {
            arr_push(out, ((struct vis_seg_w) {
                .a = s.a, .b = s.b, .a_is_zero = true, .end_at_umin = true,
            }));
        }
        return;
    }

    uint32_t base = (uint32_t) out->len;
    arr_push(out, ((struct vis_seg_w) { .a = s.a, .b = p_cut, .b_is_2pi = true }));
    arr_push(out, ((struct vis_seg_w) { .a = p_cut, .b = s.b, .a_is_zero = true }));
    if (opt_cuts) {
        arr_push(&opt_cuts->pts, p_cut);
        arr_push(&opt_cuts->segs, base);
        arr_push(&opt_cuts->segs, base + 1U);
    }
}


// -----------------------------------------------------------------------------
// x-sweep intersection & t-junction noding
// -----------------------------------------------------------------------------

static inline void vis_seg_canon_pts(struct vis_seg_w s, struct pt *lo, struct pt *hi)
{
    if (geom_cmp_pt(s.a, s.b) <= 0) { *lo = s.a; *hi = s.b; }
    else { *lo = s.b; *hi = s.a; }
}

static inline uint8_t vis_seg_flags(struct vis_seg_w s)
{
    return (uint8_t) ((s.a_is_zero ? 1 : 0) |
                      (s.b_is_2pi ? 2 : 0) |
                      (s.end_at_umin ? 4 : 0));
}

static int vis_cmp_seg_lex(const void *pa, const void *pb)
{
    struct pt a0, a1, b0, b1;
    vis_seg_canon_pts(*(const struct vis_seg_w *) pa, &a0, &a1);
    vis_seg_canon_pts(*(const struct vis_seg_w *) pb, &b0, &b1);
    int c = geom_cmp_pt(a0, b0);
    return c ? c : geom_cmp_pt(a1, b1);
}

static int vis_cmp_seg_orient(const void *pa, const void *pb)
{
    const struct vis_seg_w *a = pa;
    const struct vis_seg_w *b = pb;
    int c = geom_cmp_pt(a->a, b->a);
    if (c != 0) return c;
    c = geom_cmp_pt(a->b, b->b);
    if (c != 0) return c;
    return vis_cmp_u32(vis_seg_flags(*a), vis_seg_flags(*b));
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
        arr_sort(segs, vis_cmp_seg_lex);
    }
    else {
        arr_sort(segs, vis_cmp_seg_orient);
    }

    size_t write = 0;
    for (size_t i = 0; i < segs->len; ) {
        struct vis_seg_w cur = segs->v[i];
        uint8_t flags = vis_seg_flags(cur);
        size_t j = i + 1;
        while (j < segs->len &&
               pt_eq(cur.a, segs->v[j].a) &&
               pt_eq(cur.b, segs->v[j].b) &&
               (!keep_orient || flags == vis_seg_flags(segs->v[j]))) {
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

static inline bool vis_pt_within_ulps(struct pt a, struct pt b)
{
    double tol = vis_origin_collinear_eps * vis_pt_max_coord(a, b);
    return fabs(a.x - b.x) <= tol && fabs(a.y - b.y) <= tol;
}

// Snapping/splitting a -> b onto p must not pull either sub-segment onto or
// across origin (0, 0): origin must stay outside triangle(a, b, p) and neither
// sub-segment may zero/flip orientation with dot <= 0.
static inline bool vis_split_preserves_origin(struct pt a, struct pt b, struct pt p)
{
    if (pt_is_nil(p)) return false;
    vis_f128 c_ab = vis_cross128(a, b);
    if (c_ab == 0) return false;

    vis_f128 c_ap = vis_cross128(a, p);
    vis_f128 c_pb = vis_cross128(p, b);
    bool flip_ap = (c_ab > 0) ? (c_ap <= 0) : (c_ap >= 0);
    bool flip_pb = (c_ab > 0) ? (c_pb <= 0) : (c_pb >= 0);

    if (flip_ap && flip_pb) return false;
    if (flip_ap && vis_dot128(a, p) <= 0) return false;
    if (flip_pb && vis_dot128(p, b) <= 0) return false;
    return true;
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
    // bbox at the intersection's local coordinate scale, rejecting any snap that
    // pulls either segment onto or across origin (0, 0).
    struct pt ends[4] = { a, b, c, d };
    bool have_snap = false;
    vis_f128 best_d2 = 0;
    struct pt snapped = p;
    for (size_t k = 0; k < array_len(ends); ++k) {
        struct pt e = ends[k];
        if (e.x < ix0 || e.x > ix1 || e.y < iy0 || e.y > iy1) continue;
        if (!vis_pt_within_ulps(p, e)) continue;
        if (!pt_eq(e, a) && !pt_eq(e, b) && !vis_split_preserves_origin(a, b, e))
            continue;
        if (!pt_eq(e, c) && !pt_eq(e, d) && !vis_split_preserves_origin(c, d, e))
            continue;
        vis_f128 dx = (vis_f128) p.x - (vis_f128) e.x;
        vis_f128 dy = (vis_f128) p.y - (vis_f128) e.y;
        vis_f128 d2 = dx * dx + dy * dy;
        if (!have_snap || d2 < best_d2) {
            have_snap = true;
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

    int o1 = vis_orient_sign(a, b, c);
    int o2 = vis_orient_sign(a, b, d);
    int o3 = vis_orient_sign(c, d, a);
    int o4 = vis_orient_sign(c, d, b);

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
    else vis_emit_orient_split_umin(u_min, seg, nullptr, next);
}

struct vis_split_emit_ctx
{
    struct pt u_min;
    bool keep_orient;
    pt_arr *pts;
    vis_seg_w_arr *next;
    size_t applied;
};

static void vis_apply_seg_splits(
        struct vis_split_emit_ctx *ec, struct vis_seg_w s,
        const struct vis_split *splits, size_t k0, size_t k1)
{
    arr_clear(ec->pts);
    for (size_t k = k0; k < k1; ++k)
        arr_push(ec->pts, splits[k].p);
    arr_sort_r(ec->pts, vis_cmp_pt_proj, &s);

    struct pt prev = s.a;
    for (size_t m = 0; m < ec->pts->len; ++m) {
        struct pt p = ec->pts->v[m];
        if (pt_eq(p, prev) || pt_eq(p, s.b)) continue;
        if (!vis_pt_strict_proj(prev, s.b, p)) continue;
        bool is_first = pt_eq(prev, s.a);
        vis_push_noded_piece(ec->u_min, (struct vis_seg_w) {
            .a = prev,
            .b = p,
            .a_is_zero = is_first && s.a_is_zero,
            .end_at_umin = is_first && s.end_at_umin,
        }, ec->keep_orient, ec->next);
        prev = p;
        ec->applied++;
    }
    bool tail_first = pt_eq(prev, s.a);
    vis_push_noded_piece(ec->u_min, (struct vis_seg_w) {
        .a = prev,
        .b = s.b,
        .a_is_zero = tail_first && s.a_is_zero,
        .b_is_2pi = s.b_is_2pi,
        .end_at_umin = tail_first && s.end_at_umin,
    }, ec->keep_orient, ec->next);
}
