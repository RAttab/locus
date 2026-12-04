/* curve.c
   Rémi Attab (remi.attab@gmail.com), 04 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

constexpr size_t curve_stack_cap = 16;
constexpr size_t curve_bulge_max_segs = 1024;
constexpr double curve_bulge_eps = 1e-6;
constexpr double curve_knot_eps = 1e-12;

static inline double curve_norm_tol(double tol)
{
    return tol <= 0.0 ? geom_default_tol : tol;
}

static inline struct pt2 curve_mid(struct pt2 a, struct pt2 b)
{
    return make_pt2(0.5 * a.x + 0.5 * b.x, 0.5 * a.y + 0.5 * b.y);
}

static void curve_push_dedup(pt2_arr *out, struct pt2 p)
{
    const struct pt2 *tail = arr_last(out);
    if (!tail || !pt2_eq(*tail, p))
        arr_push(out, p);
}

static bool curve_bulge_circle(
        struct pt2 p0, struct pt2 p1, double bulge,
        struct pt2 *out_c, double *out_r, double *out_a0, double *out_theta)
{
    if (fabs(bulge) < curve_bulge_eps) return false;

    double dx = p1.x - p0.x;
    double dy = p1.y - p0.y;
    double len = hypot(dx, dy);
    if (len <= 0.0 || !isfinite(len)) return false;

    struct pt2 n_left = make_pt2(dy / len, -dx / len);
    struct pt2 mid = curve_mid(p0, p1);
    double dc = (len * 0.25) * (1.0 / bulge - bulge);
    double abs_b = fabs(bulge);
    double r = (len * 0.25) * (1.0 / abs_b + abs_b);
    struct pt2 c = pt2_sub(mid, pt2_scale(n_left, dc));

    if (!isfinite(r) || r <= 0.0 || !pt2_finite(c)) return false;

    *out_c = c;
    *out_r = r;
    *out_a0 = atan2(p0.y - c.y, p0.x - c.x);
    *out_theta = 4.0 * atan(bulge);
    return true;
}


// -----------------------------------------------------------------------------
// bulge
// -----------------------------------------------------------------------------

void curve_bulge_to(
        pt2_arr *out, struct pt2 p0, struct pt2 p1, double bulge, double tol)
{
    if (!out || !pt2_finite(p0) || !pt2_finite(p1)) return;
    if (!isfinite(bulge) || !isfinite(tol)) return;

    tol = curve_norm_tol(tol);

    struct pt2 c = {0};
    double r = 0.0;
    double a0 = 0.0;
    double theta = 0.0;
    if (!curve_bulge_circle(p0, p1, bulge, &c, &r, &a0, &theta)) {
        arr_push(out, p1);
        return;
    }

    size_t n = 1;
    double ratio = tol / r;
    if (ratio < 2.0) {
        double step_half = 2.0 * asin(sqrt(0.5 * ratio));
        if (step_half <= 0.0 || !isfinite(step_half))
            n = curve_bulge_max_segs;
        else {
            double raw = ceil(fabs(theta) / (2.0 * step_half));
            if (!isfinite(raw) || raw >= (double) curve_bulge_max_segs)
                n = curve_bulge_max_segs;
            else
                n = locus_bound((size_t) raw, 1U, curve_bulge_max_segs);
        }
    }

    arr_reserve(out, out->len + n);
    for (size_t i = 1; i < n; ++i) {
        double a = a0 + theta * ((double) i / (double) n);
        struct pt2 p = make_pt2(c.x + r * cos(a), c.y + r * sin(a));
        if (pt2_finite(p)) arr_push(out, p);
    }
    arr_push(out, p1);
}


// -----------------------------------------------------------------------------
// bezier
// -----------------------------------------------------------------------------

struct curve_quad_seg
{
    struct pt2 p0, p1, p2;
    size_t depth;
};

void curve_quad_to(
        pt2_arr *out, struct pt2 p0, struct pt2 p1, struct pt2 p2, double tol)
{
    if (!out || !pt2_finite(p0) || !pt2_finite(p1) || !pt2_finite(p2)) return;
    if (!isfinite(tol)) return;

    tol = curve_norm_tol(tol);
    double tol2 = 16.0 * tol * tol;

    struct curve_quad_seg stack[curve_stack_cap] = {
        [0] = { .p0 = p0, .p1 = p1, .p2 = p2, .depth = 0 },
    };
    size_t sp = 1;

    while (sp > 0) {
        struct curve_quad_seg s = stack[--sp];

        double ddx = s.p0.x - 2.0 * s.p1.x + s.p2.x;
        double ddy = s.p0.y - 2.0 * s.p1.y + s.p2.y;
        double len2 = ddx * ddx + ddy * ddy;

        if (s.depth >= curve_max_depth || len2 <= tol2) {
            arr_push(out, s.p2);
            continue;
        }

        struct pt2 q0 = curve_mid(s.p0, s.p1);
        struct pt2 q1 = curve_mid(s.p1, s.p2);
        struct pt2 m = curve_mid(q0, q1);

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
    struct pt2 p0, c1, c2, p3;
    size_t depth;
};

void curve_cubic_to(
        pt2_arr *out,
        struct pt2 p0, struct pt2 c1, struct pt2 c2, struct pt2 p3,
        double tol)
{
    if (!out || !pt2_finite(p0) || !pt2_finite(c1) ||
        !pt2_finite(c2) || !pt2_finite(p3))
        return;
    if (!isfinite(tol)) return;

    tol = curve_norm_tol(tol);
    double tol2 = 256.0 * tol * tol;

    struct curve_cubic_seg stack[curve_stack_cap] = {
        [0] = { .p0 = p0, .c1 = c1, .c2 = c2, .p3 = p3, .depth = 0 },
    };
    size_t sp = 1;

    while (sp > 0) {
        struct curve_cubic_seg s = stack[--sp];

        double e1x = 3.0 * s.c1.x - 2.0 * s.p0.x - s.p3.x;
        double e1y = 3.0 * s.c1.y - 2.0 * s.p0.y - s.p3.y;
        double e2x = 3.0 * s.c2.x - s.p0.x - 2.0 * s.p3.x;
        double e2y = 3.0 * s.c2.y - s.p0.y - 2.0 * s.p3.y;
        double err2 = locus_max(e1x * e1x + e1y * e1y, e2x * e2x + e2y * e2y);

        if (s.depth >= curve_max_depth || err2 <= tol2) {
            arr_push(out, s.p3);
            continue;
        }

        struct pt2 q0 = curve_mid(s.p0, s.c1);
        struct pt2 q1 = curve_mid(s.c1, s.c2);
        struct pt2 q2 = curve_mid(s.c2, s.p3);
        struct pt2 r0 = curve_mid(q0, q1);
        struct pt2 r1 = curve_mid(q1, q2);
        struct pt2 m = curve_mid(r0, r1);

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

static struct pt2 curve_catmull_handle(
        struct pt2 prev, struct pt2 curr, struct pt2 next,
        double d_prev, double d_next)
{
    if (d_prev <= curve_knot_eps || !isfinite(d_prev))
        return pt2_lerp(curr, next, 1.0 / 3.0);

    double denom = 3.0 * d_prev * (d_prev + d_next);
    double w_next = (d_prev * d_prev) / denom;
    double w_prev = (d_next * d_next) / denom;

    struct pt2 h = make_pt2(
            curr.x + w_next * (next.x - curr.x) + w_prev * (curr.x - prev.x),
            curr.y + w_next * (next.y - curr.y) + w_prev * (curr.y - prev.y));
    return pt2_finite(h) ? h : pt2_lerp(curr, next, 1.0 / 3.0);
}

void curve_catmull_rom(
        pt2_arr *out, const struct pt2 *pts, size_t len, bool closed, double tol)
{
    if (!out || !pts || !len || !isfinite(tol)) return;
    for (size_t i = 0; i < len; ++i)
        if (!pt2_finite(pts[i])) return;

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
        struct pt2 p1 = pts[i];
        struct pt2 p2 = pts[(i + 1) % len];
        struct pt2 p0 = (i > 0) ? pts[i - 1]
                : (closed ? pts[len - 1]
                          : make_pt2(2.0 * pts[0].x - pts[1].x,
                                     2.0 * pts[0].y - pts[1].y));
        struct pt2 p3 = (i + 2 < len) ? pts[i + 2]
                : (closed ? pts[(i + 2) % len]
                          : make_pt2(2.0 * pts[len - 1].x - pts[len - 2].x,
                                     2.0 * pts[len - 1].y - pts[len - 2].y));

        double d1 = sqrt(pt2_dist(p0, p1));
        double d2 = sqrt(pt2_dist(p1, p2));
        double d3 = sqrt(pt2_dist(p2, p3));
        if (d2 <= curve_knot_eps || !isfinite(d2)) continue;

        struct pt2 c1 = curve_catmull_handle(p0, p1, p2, d1, d2);
        struct pt2 c2 = curve_catmull_handle(p3, p2, p1, d3, d2);
        curve_cubic_to(out, p1, c1, c2, p2, tol);
    }

    if (closed && out->len > first_len && pt2_eq(*arr_last(out), pts[0]))
        out->len--;
}


// -----------------------------------------------------------------------------
// ellipse
// -----------------------------------------------------------------------------

void curve_ellipse(
        pt2_arr *out,
        struct pt2 center, double rx, double ry, double angle, double tol)
{
    if (!out || !pt2_finite(center)) return;
    if (!f64_is_pos(rx) || !f64_is_pos(ry)) return;
    if (!isfinite(angle) || !isfinite(tol)) return;

    tol = curve_norm_tol(tol);
    double r_max = locus_max(rx, ry);
    double ratio = tol / r_max;

    size_t n = curve_ellipse_min;
    if (ratio < 1.0) {
        double step = 2.0 * asin(sqrt(0.5 * ratio));
        if (step <= 0.0 || !isfinite(step))
            n = curve_ellipse_max;
        else {
            double raw = ceil(M_PI / step);
            if (!isfinite(raw) || raw >= (double) curve_ellipse_max)
                n = curve_ellipse_max;
            else
                n = locus_bound((size_t) raw, curve_ellipse_min, curve_ellipse_max);
        }
    }

    double ca = cos(angle);
    double sa = sin(angle);
    double step_t = (2.0 * M_PI) / (double) n;

    size_t base_len = out->len;
    arr_reserve(out, base_len + n);
    for (size_t i = 0; i < n; ++i) {
        double t = (double) i * step_t;
        double lx = rx * cos(t);
        double ly = ry * sin(t);
        struct pt2 p = make_pt2(
                center.x + lx * ca - ly * sa,
                center.y + lx * sa + ly * ca);
        if (!pt2_finite(p)) {
            arr_trunc(out, base_len);
            return;
        }
        arr_push(out, p);
    }
}


// -----------------------------------------------------------------------------
// splitters
// -----------------------------------------------------------------------------

void curve_bulge_split(
        struct pt2 p0, struct pt2 p1, double bulge, double t,
        struct pt2 *out_mid, double *out_bulge_a, double *out_bulge_b)
{
    if (!pt2_finite(p0) || !pt2_finite(p1) || !isfinite(bulge) || !isfinite(t))
        return;

    struct pt2 mid = p0;
    double ba = 0.0;
    double bb = 0.0;

    if (t <= 0.0) {
        mid = p0;
        ba = 0.0;
        bb = fabs(bulge) < curve_bulge_eps ? 0.0 : bulge;
    }
    else if (t >= 1.0) {
        mid = p1;
        ba = fabs(bulge) < curve_bulge_eps ? 0.0 : bulge;
        bb = 0.0;
    }
    else {
        struct pt2 c = {0};
        double r = 0.0;
        double a0 = 0.0;
        double theta = 0.0;
        if (!curve_bulge_circle(p0, p1, bulge, &c, &r, &a0, &theta)) {
            mid = pt2_lerp(p0, p1, t);
        }
        else {
            double a_t = a0 + t * theta;
            mid = make_pt2(c.x + r * cos(a_t), c.y + r * sin(a_t));
            ba = tan(t * theta * 0.25);
            bb = tan((1.0 - t) * theta * 0.25);
        }
    }

    if (out_mid) *out_mid = mid;
    if (out_bulge_a) *out_bulge_a = ba;
    if (out_bulge_b) *out_bulge_b = bb;
}

void curve_quad_split(
        struct pt2 p0, struct pt2 p1, struct pt2 p2, double t,
        struct pt2 *out_a1, struct pt2 *out_mid, struct pt2 *out_b1)
{
    if (!pt2_finite(p0) || !pt2_finite(p1) || !pt2_finite(p2) || !isfinite(t))
        return;

    struct pt2 a1, mid, b1;
    if (t <= 0.0) {
        a1 = p0;
        mid = p0;
        b1 = p1;
    }
    else if (t >= 1.0) {
        a1 = p1;
        mid = p2;
        b1 = p2;
    }
    else {
        a1 = pt2_lerp(p0, p1, t);
        b1 = pt2_lerp(p1, p2, t);
        mid = pt2_lerp(a1, b1, t);
    }

    if (out_a1) *out_a1 = a1;
    if (out_mid) *out_mid = mid;
    if (out_b1) *out_b1 = b1;
}

void curve_cubic_split(
        struct pt2 p0, struct pt2 c1, struct pt2 c2, struct pt2 p3, double t,
        struct pt2 *out_a1, struct pt2 *out_a2, struct pt2 *out_mid,
        struct pt2 *out_b1, struct pt2 *out_b2)
{
    if (!pt2_finite(p0) || !pt2_finite(c1) || !pt2_finite(c2) ||
        !pt2_finite(p3) || !isfinite(t))
        return;

    struct pt2 a1, a2, mid, b1, b2;
    if (t <= 0.0) {
        a1 = p0;
        a2 = p0;
        mid = p0;
        b1 = c1;
        b2 = c2;
    }
    else if (t >= 1.0) {
        a1 = c1;
        a2 = c2;
        mid = p3;
        b1 = p3;
        b2 = p3;
    }
    else {
        struct pt2 q1 = pt2_lerp(c1, c2, t);
        a1 = pt2_lerp(p0, c1, t);
        b2 = pt2_lerp(c2, p3, t);
        a2 = pt2_lerp(a1, q1, t);
        b1 = pt2_lerp(q1, b2, t);
        mid = pt2_lerp(a2, b1, t);
    }

    if (out_a1) *out_a1 = a1;
    if (out_a2) *out_a2 = a2;
    if (out_mid) *out_mid = mid;
    if (out_b1) *out_b1 = b1;
    if (out_b2) *out_b2 = b2;
}
