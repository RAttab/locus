/* curve.c
   Rémi Attab (remi.attab@gmail.com), 04 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Curve flattening & splitting in Y-down (+X right, +Y down) coordinates.
//
// References:
// - de Casteljau (1959); Farin (2002), "Curves and Surfaces for CAGD" (5th ed.)
//   (recursive midpoint subdivision).
// - Wang (1984), Zhejiang Univ. J.; Hain et al. (2005), "Fast, precise flattening
//   of cubic Bézier path and offset curves", Computers & Graphics 29(5)
//   (cubic flatness bound).
// - Catmull & Rom (1974); Barry & Goldman (1988); Yuksel, Schaefer & Keyser
//   (2011), "Parameterization and Applications of Catmull-Rom Curves", CAD 43(7)
//   (centripetal alpha = 0.5 cusp/loop-free Catmull-Rom splines).
//
// See algos/curves.html and algos/ellipses.html for derivations and diagrams.


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

// Depth-D binary Bézier traversal holds at most D + 1 segments on the stack.
constexpr size_t curve_stack_cap = 16;
constexpr size_t curve_bulge_max_segs = 1024;
constexpr double curve_bulge_eps = 1e-6;
constexpr double curve_knot_eps = 1e-12;

static inline double curve_norm_tol(double tol)
{
    return tol <= 0.0 ? geom_default_tol : tol;
}

static void curve_push_dedup(pt_arr *out, struct pt p)
{
    const struct pt *tail = arr_last(out);
    if (!tail || !pt_eq(*tail, p))
        arr_push(out, p);
}

struct curve_circle
{
    struct pt c;
    double r, a0, theta;
};

// Circular bulge parameter: b = tan(theta / 4), where theta is the signed sweep
// angle (> 0 curves toward +n_left in Y-down, < 0 toward -n_left).
// See algos/curves.html (1. Per-Edge Circular Bulge (b = tan(θ / 4))).
static bool curve_bulge_circle(
        struct pt p0, struct pt p1, double bulge, struct curve_circle *out)
{
    // Treat tiny bulges as straight chords to avoid 1 / bulge overflow.
    if (fabs(bulge) < curve_bulge_eps) return false;

    double dx = p1.x - p0.x;
    double dy = p1.y - p0.y;
    double len = hypot(dx, dy);
    if (len <= 0.0 || !isfinite(len)) return false;

    // From chord L and b = tan(theta/4):
    //   signed apothem dc = (L/2) / tan(theta/2) = (L/4) * (1/b - b)
    //   radius          r = (L/2) / sin(|theta|/2) = (L/4) * (1/|b| + |b|)
    // Circle center sits at mid - dc * n_left (n_left is 90 deg CCW in Y-down).
    struct pt n_left = make_pt(dy / len, -dx / len);
    struct pt mid = pt_mid(p0, p1);
    double dc = (len * 0.25) * (1.0 / bulge - bulge);
    double abs_b = fabs(bulge);
    double r = (len * 0.25) * (1.0 / abs_b + abs_b);
    struct pt c = pt_madd(mid, n_left, -dc);

    if (!isfinite(r) || r <= 0.0 || !pt_finite(c)) return false;

    *out = (struct curve_circle) {
        .c = c,
        .r = r,
        .a0 = atan2(p0.y - c.y, p0.x - c.x),
        .theta = 4.0 * atan(bulge),
    };
    return true;
}


// -----------------------------------------------------------------------------
// bulge
// -----------------------------------------------------------------------------

void curve_bulge_to(
        pt_arr *out, struct pt p0, struct pt p1, double bulge, double tol)
{
    if (!out || !pt_finite(p0) || !pt_finite(p1)) return;
    if (!isfinite(bulge) || !isfinite(tol)) return;

    tol = curve_norm_tol(tol);

    struct curve_circle circ = {0};
    if (!curve_bulge_circle(p0, p1, bulge, &circ)) {
        arr_push(out, p1);
        return;
    }

    // Bulge collapses to 1 chord when ratio = tol/r >= 2.0 (max sagitta <= 2*r <= tol).
    // See geom_arc_steps() and algos/curves.html (1. Per-Edge Circular Bulge).
    size_t n = geom_arc_steps(circ.r, circ.theta, tol, 1, curve_bulge_max_segs);

    arr_reserve(out, out->len + n);
    for (size_t i = 1; i < n; ++i) {
        double a = circ.a0 + circ.theta * ((double) i / (double) n);
        struct pt p = pt_polar(circ.c, circ.r, a);
        if (pt_finite(p)) arr_push(out, p);
    }
    arr_push(out, p1);
}


// -----------------------------------------------------------------------------
// bezier
// -----------------------------------------------------------------------------

// Adaptive de Casteljau midpoint subdivision on an explicit LIFO stack.
// See algos/curves.html (2. Quadratic & Cubic Bézier Adaptive Subdivision).
struct curve_quad_seg
{
    struct pt p0, p1, p2;
    size_t depth;
};

static inline bool curve_vec_within(double ex, double ey, double tol, double tol2)
{
    double err2 = ex * ex + ey * ey;
    if (likely(isfinite(err2) && isfinite(tol2)))
        return err2 <= tol2;
    return hypot(ex, ey) <= tol;
}

// Exact quadratic chord deviation peaks at t = 0.5:
//   B(0.5) - 0.5*(p0 + p2) = -0.25*(p0 - 2*p1 + p2)
// Pre-scaled by 0.25 (|coeff| sum == 1.0) so +/-1e308 endpoints never overflow
// before comparing against tol (with hypot fallback when squared norms overflow).
// Also underpins curve_quad_from_midpoint() in curve.h.
// See algos/curves.html (Quadratic Bézier (P0, P1, P2)).
void curve_quad_to(
        pt_arr *out, struct pt p0, struct pt p1, struct pt p2, double tol)
{
    if (!out || !pt_finite(p0) || !pt_finite(p1) || !pt_finite(p2)) return;
    if (!isfinite(tol)) return;

    tol = curve_norm_tol(tol);
    double tol2 = tol * tol;

    struct curve_quad_seg stack[curve_stack_cap] = {
        [0] = { .p0 = p0, .p1 = p1, .p2 = p2, .depth = 0 },
    };
    size_t sp = 1;

    while (sp > 0) {
        struct curve_quad_seg s = stack[--sp];

        double ex = 0.25 * s.p0.x - 0.5 * s.p1.x + 0.25 * s.p2.x;
        double ey = 0.25 * s.p0.y - 0.5 * s.p1.y + 0.25 * s.p2.y;

        if (s.depth >= curve_max_depth || curve_vec_within(ex, ey, tol, tol2)) {
            arr_push(out, s.p2);
            continue;
        }

        struct pt q0 = pt_mid(s.p0, s.p1);
        struct pt q1 = pt_mid(s.p1, s.p2);
        struct pt m = pt_mid(q0, q1);

        // Push right half first so LIFO popping emits vertices left-to-right.
        assert(sp + 2 <= curve_stack_cap);
        stack[sp++] = (struct curve_quad_seg) {
            .p0 = m, .p1 = q1, .p2 = s.p2, .depth = s.depth + 1,
        };
        stack[sp++] = (struct curve_quad_seg) {
            .p0 = s.p0, .p1 = q0, .p2 = m, .depth = s.depth + 1,
        };
    }
}

struct curve_cubic_seg
{
    struct pt p0, c1, c2, p3;
    size_t depth;
};

static inline bool curve_cubic_flat(
        struct curve_cubic_seg s, double tol, double tol2)
{
    double e1x = (3.0 / 16.0) * s.c1.x - 0.125 * s.p0.x - 0.0625 * s.p3.x;
    double e1y = (3.0 / 16.0) * s.c1.y - 0.125 * s.p0.y - 0.0625 * s.p3.y;
    if (!curve_vec_within(e1x, e1y, tol, tol2)) return false;

    double e2x = (3.0 / 16.0) * s.c2.x - 0.0625 * s.p0.x - 0.125 * s.p3.x;
    double e2y = (3.0 / 16.0) * s.c2.y - 0.0625 * s.p0.y - 0.125 * s.p3.y;
    return curve_vec_within(e2x, e2y, tol, tol2);
}

// Wang/Hain flatness bound: e1 = 3*(c1 - lerp(p0, p3, 1/3)) and
// e2 = 3*(c2 - lerp(p0, p3, 2/3)) catch S-curve inflections where B(0.5) sits on
// the chord; max(||e1||, ||e2||) <= 16 * tol is pre-scaled by 1/16 (|coeff| sum
// 3/8 <= 1.0) to compare against tol without overflowing near +/-1e308.
// See algos/curves.html (Cubic Bézier (P0, C1, C2, P3)).
void curve_cubic_to(
        pt_arr *out,
        struct pt p0, struct pt c1, struct pt c2, struct pt p3,
        double tol)
{
    if (!out || !pt_finite(p0) || !pt_finite(c1) ||
        !pt_finite(c2) || !pt_finite(p3))
        return;
    if (!isfinite(tol)) return;

    tol = curve_norm_tol(tol);
    double tol2 = tol * tol;

    struct curve_cubic_seg stack[curve_stack_cap] = {
        [0] = { .p0 = p0, .c1 = c1, .c2 = c2, .p3 = p3, .depth = 0 },
    };
    size_t sp = 1;

    while (sp > 0) {
        struct curve_cubic_seg s = stack[--sp];

        if (s.depth >= curve_max_depth || curve_cubic_flat(s, tol, tol2)) {
            arr_push(out, s.p3);
            continue;
        }

        struct pt q0 = pt_mid(s.p0, s.c1);
        struct pt q1 = pt_mid(s.c1, s.c2);
        struct pt q2 = pt_mid(s.c2, s.p3);
        struct pt r0 = pt_mid(q0, q1);
        struct pt r1 = pt_mid(q1, q2);
        struct pt m = pt_mid(r0, r1);

        // Push right half first so LIFO popping emits vertices left-to-right.
        assert(sp + 2 <= curve_stack_cap);
        stack[sp++] = (struct curve_cubic_seg) {
            .p0 = m, .c1 = r1, .c2 = q2, .p3 = s.p3, .depth = s.depth + 1,
        };
        stack[sp++] = (struct curve_cubic_seg) {
            .p0 = s.p0, .c1 = q0, .c2 = r0, .p3 = m, .depth = s.depth + 1,
        };
    }
}


// -----------------------------------------------------------------------------
// catmull_rom
// -----------------------------------------------------------------------------

// Centripetal Catmull-Rom (alpha = 0.5) knot intervals d_i = ||P_i - P_{i-1}||^0.5
// prevent cusps and self-intersecting loops on uneven point spacing.
// See algos/curves.html (3. Centripetal Catmull-Rom Spline (α = 0.5)).
struct pt curve_catmull_handle(
        struct pt prev, struct pt curr, struct pt next,
        double d_prev, double d_next)
{
    constexpr double t = 1.0 / 3.0;
    struct pt fb = pt_lerp(curr, next, t);
    if (!pt_finite(fb)) {
        constexpr double u = 1.0 - t;
        fb = make_pt(u * curr.x + t * next.x, u * curr.y + t * next.y);
    }

    if (d_prev <= curve_knot_eps || !isfinite(d_prev) || !isfinite(d_next))
        return fb;

    // Analytical cubic Bézier handle matching C^1 centripetal tangent at curr:
    //   H = curr + (d_prev^2*(next - curr) + d_next^2*(curr - prev)) / (3*d_prev*(d_prev + d_next))
    double denom = 3.0 * d_prev * (d_prev + d_next);
    if (!f64_is_pos(denom)) return fb;
    double w_next = (d_prev * d_prev) / denom;
    double w_prev = (d_next * d_next) / denom;

    struct pt h = make_pt(
            curr.x + w_next * (next.x - curr.x) + w_prev * (curr.x - prev.x),
            curr.y + w_next * (next.y - curr.y) + w_prev * (curr.y - prev.y));
    return pt_finite(h) ? h : fb;
}

static inline struct pt curve_catmull_ghost(struct pt a, struct pt b)
{
    return make_pt(2.0 * a.x - b.x, 2.0 * a.y - b.y);
}

void curve_catmull_rom(
        pt_arr *out, const struct pt *pts, size_t len, bool closed, double tol)
{
    if (!out || !pts || !len || !isfinite(tol)) return;
    for (size_t i = 0; i < len; ++i)
        if (!pt_finite(pts[i])) return;

    tol = curve_norm_tol(tol);
    curve_push_dedup(out, pts[0]);
    if (len == 1) return;
    if (len == 2) {
        curve_push_dedup(out, pts[1]);
        return;
    }

    size_t first_len = out->len;
    size_t spans = closed ? len : len - 1;

    for (size_t i = 0; i < spans; ++i) {
        struct pt p1 = pts[i];
        struct pt p2 = pts[(i + 1) % len];
        // Open ends synthesize reflected ghost points (natural zero-curvature ends);
        // closed splines wrap indices modulo len and strip the duplicate pts[0] below.
        struct pt p0 = (i > 0) ? pts[i - 1]
                : (closed ? pts[len - 1] : curve_catmull_ghost(pts[0], pts[1]));
        struct pt p3 = (i + 2 < len) ? pts[i + 2]
                : (closed ? pts[(i + 2) % len] : curve_catmull_ghost(pts[len - 1], pts[len - 2]));

        double d1 = sqrt(pt_dist(p0, p1));
        double d2 = sqrt(pt_dist(p1, p2));
        double d3 = sqrt(pt_dist(p2, p3));
        if (d2 <= curve_knot_eps || !isfinite(d2)) continue;

        struct pt c1 = curve_catmull_handle(p0, p1, p2, d1, d2);
        struct pt c2 = curve_catmull_handle(p3, p2, p1, d3, d2);
        curve_cubic_to(out, p1, c1, c2, p2, tol);
    }

    if (closed && out->len > first_len && pt_eq(*arr_last(out), pts[0]))
        out->len--;
}


// -----------------------------------------------------------------------------
// ellipse
// -----------------------------------------------------------------------------

// Affine stretch of the unit circle by (rx, ry) scales chord sagitta by at
// most r_max = max(rx, ry). Solving 2*r_max*sin^2(dt/4) <= tol gives
// step = dt/2 = 2*asin(sqrt(0.5*tol/r_max)) and N = ceil(pi/step), emitting CW
// Y-down vertices around center.
// See algos/ellipses.html (3. Exact Sagitta Tessellation for poly_add_ellipse()).
void curve_ellipse(
        pt_arr *out,
        struct pt center, double rx, double ry, double angle, double tol)
{
    if (!out || !pt_finite(center)) return;
    if (!f64_is_pos(rx) || !f64_is_pos(ry)) return;
    if (!isfinite(angle) || !isfinite(tol)) return;

    tol = curve_norm_tol(tol);
    size_t n = geom_arc_steps(
            locus_max(rx, ry), 2.0 * M_PI, tol, curve_ellipse_min, curve_ellipse_max);

    double ca = cos(angle);
    double sa = sin(angle);
    double step_t = (2.0 * M_PI) / (double) n;

    size_t base_len = out->len;
    arr_reserve(out, base_len + n);
    for (size_t i = 0; i < n; ++i) {
        double t = (double) i * step_t;
        struct pt local = make_pt(rx * cos(t), ry * sin(t));
        struct pt p = pt_add(center, pt_rot(local, ca, sa));
        if (!pt_finite(p)) {
            arr_trunc(out, base_len);
            return;
        }
        arr_push(out, p);
    }
}


// -----------------------------------------------------------------------------
// splitters
// -----------------------------------------------------------------------------

// Exact parametric splitters at arbitrary t in (0, 1) for mid-curve editing.
// Bulge split preserves circularity by splitting the central sweep theta -> t*theta, (1-t)*theta.
void curve_bulge_split(
        struct pt p0, struct pt p1, double bulge, double t,
        struct curve_bulge_parts *out)
{
    if (!out || !pt_finite(p0) || !pt_finite(p1) || !isfinite(bulge) || !isfinite(t))
        return;

    struct curve_bulge_parts res = { .mid = p0 };

    if (t <= 0.0) {
        res.mid = p0;
        res.b = fabs(bulge) < curve_bulge_eps ? 0.0 : bulge;
    }
    else if (t >= 1.0) {
        res.mid = p1;
        res.a = fabs(bulge) < curve_bulge_eps ? 0.0 : bulge;
    }
    else {
        struct curve_circle circ = {0};
        if (!curve_bulge_circle(p0, p1, bulge, &circ))
            res.mid = pt_lerp(p0, p1, t);
        else {
            double a_t = circ.a0 + t * circ.theta;
            res.mid = pt_polar(circ.c, circ.r, a_t);
            res.a = tan(t * circ.theta * 0.25);
            res.b = tan((1.0 - t) * circ.theta * 0.25);
        }
    }

    *out = res;
}

// Exact de Casteljau subdivision at arbitrary t in (0, 1) for quadratic & cubic spans.
void curve_quad_split(
        struct pt p0, struct pt p1, struct pt p2, double t,
        struct curve_quad_parts *out)
{
    if (!out || !pt_finite(p0) || !pt_finite(p1) || !pt_finite(p2) || !isfinite(t))
        return;

    struct curve_quad_parts res = {0};
    if (t <= 0.0) {
        res.a1 = p0;
        res.mid = p0;
        res.b1 = p1;
    }
    else if (t >= 1.0) {
        res.a1 = p1;
        res.mid = p2;
        res.b1 = p2;
    }
    else {
        res.a1 = pt_lerp(p0, p1, t);
        res.b1 = pt_lerp(p1, p2, t);
        res.mid = pt_lerp(res.a1, res.b1, t);
    }

    *out = res;
}

void curve_cubic_split(
        struct pt p0, struct pt c1, struct pt c2, struct pt p3, double t,
        struct curve_cubic_parts *out)
{
    if (!out || !pt_finite(p0) || !pt_finite(c1) || !pt_finite(c2) ||
        !pt_finite(p3) || !isfinite(t))
        return;

    struct curve_cubic_parts res = {0};
    if (t <= 0.0) {
        res.a1 = p0;
        res.a2 = p0;
        res.mid = p0;
        res.b1 = c1;
        res.b2 = c2;
    }
    else if (t >= 1.0) {
        res.a1 = c1;
        res.a2 = c2;
        res.mid = p3;
        res.b1 = p3;
        res.b2 = p3;
    }
    else {
        struct pt q1 = pt_lerp(c1, c2, t);
        res.a1 = pt_lerp(p0, c1, t);
        res.b2 = pt_lerp(c2, p3, t);
        res.a2 = pt_lerp(res.a1, q1, t);
        res.b1 = pt_lerp(q1, res.b2, t);
        res.mid = pt_lerp(res.a2, res.b1, t);
    }

    *out = res;
}


// -----------------------------------------------------------------------------
// Ramer-Douglas-Peucker simplification
// -----------------------------------------------------------------------------
//
// References:
//   - Urs Ramer, "An iterative procedure for the polygonal approximation of
//     plane curves", Computer Graphics and Image Processing 1(3), 1972.
//   - David H. Douglas & Thomas K. Peucker, "Algorithms for the reduction of
//     the number of points required to represent a digitized line or its
//     caricature", The Canadian Cartographer 10(2), 1973.
//   - See algos/curves.html#rdp for derivations, diagrams, and edge cases.
//
// Complexity & invariants:
//   - Expected O(n log n), worst-case O(n^2) time; O(n) heap stack & bitset
//     (iterative explicit stack prevents recursion overflow on long strokes).
//   - Every kept vertex is an original input point (no vertices synthesized)
//     emitted in strict original index order via the `keep` bitset.
//   - Every dropped vertex lies within <= tol of its covering chord under
//     clamped segment distance (geom_pt_seg_dist2). Using clamped segment
//     distance rather than infinite-line distance preserves U-turns/hairpins.
//   - Passing tol == 0.0 strips strictly collinear interior points (d2 == 0)
//     while keeping every vertex with non-zero deviation.
//   - RDP bounds vertex-to-chord deviation (<= tol) but does NOT guarantee
//     topological simplicity on tight concavities; callers requiring simple
//     polygons must follow up with poly_clean() / self-hit checks.

struct curve_rdp_span
{
    size_t a, b;
};
typedef arr(struct curve_rdp_span) curve_rdp_span_arr;

// Rejects non-finite points and collapses consecutive duplicates within 1e-9
// world units (plus wrap-around duplicates matching pts[0] when closed).
static bool curve_dedup_pts(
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

// Explicit-stack iterative Ramer-Douglas-Peucker pass over half-open interior
// indices (a, b) with endpoints pa = pts[a] and pb = pts[b % len].
// Indexing b modulo pts->len lets closed-loop callers pass [i1, len] directly
// to wrap back to pts[0] without copying or rotating the vertex array.
static void curve_rdp_arc(
        const pt_arr *pts, size_t a, size_t b, double tol,
        struct bits *keep, curve_rdp_span_arr *stack)
{
    arr_clear(stack);
    arr_push(stack, ((struct curve_rdp_span) { .a = a, .b = b }));

    while (stack->len > 0) {
        struct curve_rdp_span span = arr_pop(stack);
        if (span.b <= span.a + 1) continue;

        struct pt pa = pts->v[span.a];
        struct pt pb = pts->v[span.b % pts->len];
        size_t best_ix = span.a;
        double best_d = -1.0;

        for (size_t k = span.a + 1; k < span.b; ++k) {
            // Scale-safe clamped segment distance (frexp/ldexp + hypot in geom_pt_seg_dist)
            // avoids tol*tol overflow (> 1e154) and subnormal underflow (< 1e-154).
            double d = geom_pt_seg_dist(pts->v[k], pa, pb);
            if (d > best_d) {
                best_d = d;
                best_ix = k;
            }
        }
        if (best_d > tol) {
            bits_set(keep, best_ix);
            arr_push(stack, ((struct curve_rdp_span) { .a = span.a, .b = best_ix }));
            arr_push(stack, ((struct curve_rdp_span) { .a = best_ix, .b = span.b }));
        }
    }
}

static size_t curve_farthest_pt(const pt_arr *pts, struct pt origin)
{
    size_t best = 1;
    double max_d = -1.0;
    for (size_t i = 1; i < pts->len; ++i) {
        // pt_dist uses hypot() so extreme coordinates (~1e155) do not tie at +Inf.
        double d = pt_dist(origin, pts->v[i]);
        if (d > max_d) {
            max_d = d;
            best = i;
        }
    }
    return best;
}

static bool curve_collect_kept(
        const pt_arr *pts, const struct bits *keep, pt_arr *out)
{
    arr_clear(out);
    arr_reserve(out, pts->len);
    for (size_t i = 0; i < pts->len; ++i) {
        if (bits_has(keep, i)) arr_push(out, pts->v[i]);
    }
    return out->len > 0;
}

bool curve_simplify_open(
        const struct pt *pts, size_t len, double tol, pt_arr *out)
{
    if (!out) return false;
    arr_clear(out);
    if (!pts || !len || !isfinite(tol) || tol < 0.0) return false;

    locus_cleanup(arr_cleanup) pt_arr dedup = {0};
    if (!curve_dedup_pts(pts, len, false, &dedup)) return false;

    // 1-point and 2-point polylines have no interior vertices to simplify;
    // returning len == 1 lets single-click disk sweeps pass through cleanly.
    if (dedup.len < 3) {
        arr_copy(out, &dedup);
        return true;
    }

    locus_cleanup(bits_free) struct bits keep = {0};
    bits_grow(&keep, dedup.len);
    bits_set(&keep, 0);
    bits_set(&keep, dedup.len - 1);

    locus_cleanup(arr_cleanup) curve_rdp_span_arr stack = {0};
    curve_rdp_arc(&dedup, 0, dedup.len - 1, tol, &keep, &stack);
    return curve_collect_kept(&dedup, &keep, out);
}

bool curve_simplify_closed(
        const struct pt *pts, size_t len, double tol, bool want_cw, pt_arr *out)
{
    if (!out) return false;
    arr_clear(out);
    if (!pts || len < 3 || !isfinite(tol) || tol < 0.0) return false;

    locus_cleanup(arr_cleanup) pt_arr dedup = {0};
    if (!curve_dedup_pts(pts, len, true, &dedup) || dedup.len < 3)
        return false;

    // Split the closed loop at antipodal anchors (0, i1) so neither half-arc
    // has a degenerate zero-length chord (0 -> 0).
    size_t i1 = curve_farthest_pt(&dedup, dedup.v[0]);
    locus_cleanup(bits_free) struct bits keep = {0};
    bits_grow(&keep, dedup.len);
    bits_set(&keep, 0);
    bits_set(&keep, i1);

    locus_cleanup(arr_cleanup) curve_rdp_span_arr stack = {0};
    curve_rdp_arc(&dedup, 0, i1, tol, &keep, &stack);
    curve_rdp_arc(&dedup, i1, dedup.len, tol, &keep, &stack);
    (void) curve_collect_kept(&dedup, &keep, out);

    // If a large tolerance drops every interior vertex on both half-arcs, lock
    // the single vertex farthest from chord (P0, Pi1) to keep the widest
    // non-degenerate triangle instead of collapsing a valid ring.
    if (out->len < 3) {
        size_t best_k = SIZE_MAX;
        double best_d = 0.0;
        for (size_t i = 1; i < dedup.len; ++i) {
            if (i == i1) continue;
            double d = geom_pt_seg_dist(dedup.v[i], dedup.v[0], dedup.v[i1]);
            if (d > best_d) { best_d = d; best_k = i; }
        }
        if (best_k == SIZE_MAX) { arr_clear(out); return false; }
        bits_set(&keep, best_k);
        (void) curve_collect_kept(&dedup, &keep, out);
    }

    double mag = 0.0;
    double area = geom_ring_area_mag_stride(
            out->v, sizeof(out->v[0]), out->len, &mag);
    double eps = 1e-12 + 16.0 * (double) out->len * DBL_EPSILON * mag;
    if (!isfinite(area) || !isfinite(mag) || !isfinite(eps) || fabs(area) <= eps) {
        arr_clear(out);
        return false;
    }
    if ((want_cw && area < 0.0) || (!want_cw && area > 0.0))
        arr_reverse(out);
    return true;
}
