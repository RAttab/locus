/* curve_test.c
   Rémi Attab (remi.attab@gmail.com), 04 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct pt curve_eval_quad(
        struct pt p0, struct pt p1, struct pt p2, double t)
{
    double u = 1.0 - t;
    return make_pt(
            u * u * p0.x + 2.0 * u * t * p1.x + t * t * p2.x,
            u * u * p0.y + 2.0 * u * t * p1.y + t * t * p2.y);
}

static struct pt curve_eval_cubic(
        struct pt p0, struct pt c1, struct pt c2, struct pt p3, double t)
{
    double u = 1.0 - t;
    double u2 = u * u;
    double t2 = t * t;
    return make_pt(
            u2 * u * p0.x + 3.0 * u2 * t * c1.x + 3.0 * u * t2 * c2.x + t2 * t * p3.x,
            u2 * u * p0.y + 3.0 * u2 * t * c1.y + 3.0 * u * t2 * c2.y + t2 * t * p3.y);
}

static double curve_dist_point_polyline(
        struct pt p, struct pt start, const struct pt *pts, size_t len)
{
    if (!len) return pt_dist(p, start);
    double best = geom_test_pt_seg_dist(p, start, pts[0]);
    for (size_t i = 1; i < len; ++i) {
        double d = geom_test_pt_seg_dist(p, pts[i - 1], pts[i]);
        if (d < best) best = d;
    }
    return best;
}

static double curve_ring_signed_area(const struct pt *pts, size_t len)
{
    if (!pts || len < 3) return 0.0;
    struct pt o = pts[0];
    for (size_t i = 1; i < len; ++i) {
        if (pts[i].x < o.x || (pts[i].x == o.x && pts[i].y < o.y)) o = pts[i];
    }
    double sum = 0.0;
    for (size_t i = 0; i < len; ++i) {
        struct pt a = pt_sub(pts[i], o);
        struct pt b = pt_sub(pts[(i + 1) % len], o);
        sum += pt_cross(a, b);
    }
    return 0.5 * sum;
}

static void curve_check_last(
        struct test_loc loc, const pt_arr *out, struct pt exp)
{
    test_scope_push(loc, "len=%zu", out->len);
    const struct pt *last = arr_last(out);
    if (expect_not_null(last))
        expect(pt_eq(*last, exp));
    test_scope_pop();
}

static void curve_check_all_finite(
        struct test_loc loc, const struct pt *pts, size_t len)
{
    test_scope_push(loc, "len=%zu", len);
    for (size_t i = 0; i < len; ++i)
        expect_f(pt_finite(pts[i]), "non-finite vertex at %zu", i);
    test_scope_pop();
}

static double curve_coord_scale_pts(const struct pt *pts, size_t len)
{
    double s = 1.0;
    for (size_t i = 0; i < len; ++i)
        s = locus_max(s, locus_max(fabs(pts[i].x), fabs(pts[i].y)));
    return s;
}

static struct bbox curve_ctrl_bbox(const struct pt *pts, size_t len)
{
    struct bbox bb = bbox_from_pts(pts, len);
    double eps = 1e-11 * curve_coord_scale_pts(pts, len);
    return make_bbox(bb.x0 - eps, bb.y0 - eps, bb.x1 + eps, bb.y1 + eps);
}

static void curve_check_bulge_out(
        struct test_loc loc,
        struct pt p0, struct pt p1, double bulge, double tol,
        const pt_arr *out, bool expect_arc, bool strict_arc)
{
    test_scope_push(loc, "bulge=%g tol=%g len=%zu", bulge, tol, out->len);
    if (!expect_f(out->len >= 1U, "expected at least 1 vertex")) goto out;
    curve_check_all_finite(test_loc_here(), out->v, out->len);
    curve_check_last(test_loc_here(), out, p1);
    expect_le(out->len, 1024U);

    if (!expect_arc) {
        if (strict_arc) expect_eq(out->len, 1U);
        goto out;
    }

    if (strict_arc) expect(!pt_eq(out->v[0], p0));

    double dx = p1.x - p0.x;
    double dy = p1.y - p0.y;
    double len = hypot(dx, dy);
    double abs_b = fabs(bulge);
    double dc = (len * 0.25) * (1.0 / bulge - bulge);
    double r = (len * 0.25) * (1.0 / abs_b + abs_b);
    if (len <= 0.0 || !isfinite(len) || !isfinite(r) || r <= 0.0) goto out;

    struct pt n_left = make_pt(dy / len, -dx / len);
    struct pt center = pt_sub(pt_mid(p0, p1), pt_scale(n_left, dc));
    if (!pt_finite(center)) goto out;

    double eff_tol = tol <= 0.0 ? geom_default_tol : tol;
    double c_scale = locus_max(r, locus_max(fabs(center.x), fabs(center.y)));
    double r_eps = locus_max(1e-7, c_scale * 1e-9);
    for (size_t i = 0; i < out->len; ++i)
        expect_near_f(pt_dist(out->v[i], center), r, r_eps, "vertex %zu", i);

    if (out->len == 1U) {
        double theta = 4.0 * atan(bulge);
        double sag = r * (1.0 - cos(0.5 * fabs(theta)));
        expect_le_f(sag, eff_tol + r_eps, "single chord sag=%g", sag);
    }
    else if (out->len < 1024U) {
        struct pt prev = p0;
        for (size_t i = 0; i < out->len; ++i) {
            double chord = pt_dist(prev, out->v[i]);
            double d = sqrt(locus_max(0.0, r * r - 0.25 * chord * chord));
            double sag = (0.25 * chord * chord) / (r + d);
            expect_le_f(sag, eff_tol + r_eps, "chord %zu sagitta=%g", i, sag);
            prev = out->v[i];
        }
    }

  out:
    test_scope_pop();
}

static void curve_check_bulge_case(
        struct test_loc loc,
        struct pt p0, struct pt p1, double bulge, double tol,
        bool expect_arc)
{
    locus_cleanup(arr_cleanup) pt_arr out = {0};
    curve_bulge_to(&out, p0, p1, bulge, tol);
    curve_check_bulge_out(loc, p0, p1, bulge, tol, &out, expect_arc, true);
}

static bool curve_quad_clamped(
        struct pt p0, struct pt p1, struct pt p2, double eff_tol, size_t depth)
{
    double ddx = p0.x - 2.0 * p1.x + p2.x;
    double ddy = p0.y - 2.0 * p1.y + p2.y;
    if (ddx * ddx + ddy * ddy <= 16.0 * eff_tol * eff_tol) return false;
    if (depth >= curve_max_depth) return true;
    struct pt q0 = pt_mid(p0, p1), q1 = pt_mid(p1, p2), m = pt_mid(q0, q1);
    return curve_quad_clamped(p0, q0, m, eff_tol, depth + 1) ||
           curve_quad_clamped(m, q1, p2, eff_tol, depth + 1);
}

static bool curve_cubic_clamped(
        struct pt p0, struct pt c1, struct pt c2, struct pt p3,
        double eff_tol, size_t depth)
{
    double e1x = 3.0 * c1.x - 2.0 * p0.x - p3.x;
    double e1y = 3.0 * c1.y - 2.0 * p0.y - p3.y;
    double e2x = 3.0 * c2.x - p0.x - 2.0 * p3.x;
    double e2y = 3.0 * c2.y - p0.y - 2.0 * p3.y;
    double err2 = locus_max(e1x * e1x + e1y * e1y, e2x * e2x + e2y * e2y);
    if (err2 <= 256.0 * eff_tol * eff_tol) return false;
    if (depth >= curve_max_depth) return true;
    struct pt q0 = pt_mid(p0, c1), q1 = pt_mid(c1, c2), q2 = pt_mid(c2, p3);
    struct pt r0 = pt_mid(q0, q1), r1 = pt_mid(q1, q2), m = pt_mid(r0, r1);
    return curve_cubic_clamped(p0, q0, r0, m, eff_tol, depth + 1) ||
           curve_cubic_clamped(m, r1, q2, p3, eff_tol, depth + 1);
}

static void curve_check_quad_out(
        struct test_loc loc,
        struct pt p0, struct pt p1, struct pt p2, double tol,
        const pt_arr *out)
{
    test_scope_push(loc, "tol=%g len=%zu", tol, out->len);
    if (!expect_ge(out->len, 1U)) goto out;
    expect_le(out->len, (1U << curve_max_depth));
    curve_check_all_finite(test_loc_here(), out->v, out->len);
    curve_check_last(test_loc_here(), out, p2);

    struct pt ctrl[3] = { p0, p1, p2 };
    struct bbox hull = curve_ctrl_bbox(ctrl, 3);
    for (size_t i = 0; i < out->len; ++i)
        expect_f(bbox_contains(hull, out->v[i]), "vert %zu outside ctrl bbox", i);

    double eff_tol = tol <= 0.0 ? geom_default_tol : tol;
    double scale = curve_coord_scale_pts(ctrl, 3);
    double eps = locus_max(1e-9, scale * 1e-11);
    if (!curve_quad_clamped(p0, p1, p2, eff_tol, 0)) {
        for (size_t i = 1; i <= 40; ++i) {
            struct pt q = curve_eval_quad(p0, p1, p2, (double) i / 40.0);
            double d = curve_dist_point_polyline(q, p0, out->v, out->len);
            expect_le_f(d, eff_tol + eps, "sample %zu dist=%g", i, d);
        }
    }

  out:
    test_scope_pop();
}

static void curve_check_quad_case(
        struct test_loc loc,
        struct pt p0, struct pt p1, struct pt p2, double tol)
{
    locus_cleanup(arr_cleanup) pt_arr out = {0};
    curve_quad_to(&out, p0, p1, p2, tol);
    curve_check_quad_out(loc, p0, p1, p2, tol, &out);
}

static void curve_check_cubic_out(
        struct test_loc loc,
        struct pt p0, struct pt c1, struct pt c2, struct pt p3, double tol,
        const pt_arr *out)
{
    test_scope_push(loc, "tol=%g len=%zu", tol, out->len);
    if (!expect_ge(out->len, 1U)) goto out;
    expect_le(out->len, (1U << curve_max_depth));
    curve_check_all_finite(test_loc_here(), out->v, out->len);
    curve_check_last(test_loc_here(), out, p3);

    struct pt ctrl[4] = { p0, c1, c2, p3 };
    struct bbox hull = curve_ctrl_bbox(ctrl, 4);
    for (size_t i = 0; i < out->len; ++i)
        expect_f(bbox_contains(hull, out->v[i]), "vert %zu outside ctrl bbox", i);

    double eff_tol = tol <= 0.0 ? geom_default_tol : tol;
    double scale = curve_coord_scale_pts(ctrl, 4);
    double eps = locus_max(1e-9, scale * 1e-11);
    if (!curve_cubic_clamped(p0, c1, c2, p3, eff_tol, 0)) {
        // Wang bound max(||3*c1-2*p0-p3||, ||3*c2-p0-2*p3||) <= 16*tol bounds
        // max curve-to-chord distance by 1/4 * 16 * tol = 4 * tol.
        for (size_t i = 1; i <= 40; ++i) {
            struct pt q = curve_eval_cubic(p0, c1, c2, p3, (double) i / 40.0);
            double d = curve_dist_point_polyline(q, p0, out->v, out->len);
            expect_le_f(d, 4.0 * eff_tol + eps, "sample %zu dist=%g", i, d);
        }
    }

  out:
    test_scope_pop();
}

static void curve_check_cubic_case(
        struct test_loc loc,
        struct pt p0, struct pt c1, struct pt c2, struct pt p3, double tol)
{
    locus_cleanup(arr_cleanup) pt_arr out = {0};
    curve_cubic_to(&out, p0, c1, c2, p3, tol);
    curve_check_cubic_out(loc, p0, c1, c2, p3, tol, &out);
}

static void curve_check_ellipse_out(
        struct test_loc loc,
        struct pt center, double rx, double ry, double angle, double tol,
        const pt_arr *out, size_t exp_n_exact)
{
    test_scope_push(loc, "rx=%g ry=%g angle=%g tol=%g", rx, ry, angle, tol);
    if (!expect_ge(out->len, curve_ellipse_min)) goto out;
    expect_le(out->len, curve_ellipse_max);
    if (exp_n_exact) expect_eq(out->len, exp_n_exact);
    curve_check_all_finite(test_loc_here(), out->v, out->len);

    // Must be CW in Y-down (positive signed area).
    expect_gt(curve_ring_signed_area(out->v, out->len), 0.0);

    // Every vertex must lie on the rotated ellipse perimeter.
    double ca = cos(angle);
    double sa = sin(angle);
    double c_scale = locus_max(1.0, locus_max(fabs(center.x), fabs(center.y)));
    double r_min = locus_min(rx, ry);
    double eq_eps = locus_max(1e-11, (c_scale * 1e-13) / locus_max(1e-12, r_min));
    for (size_t i = 0; i < out->len; ++i) {
        double dx = out->v[i].x - center.x;
        double dy = out->v[i].y - center.y;
        double lx = dx * ca + dy * sa;
        double ly = -dx * sa + dy * ca;
        double norm_r2 = (lx * lx) / (rx * rx) + (ly * ly) / (ry * ry);
        expect_near_f(norm_r2, 1.0, eq_eps, "vertex %zu", i);
    }

    // Sagitta error check when not clamped to curve_ellipse_max.
    double eff_tol = tol <= 0.0 ? geom_default_tol : tol;
    if (out->len < curve_ellipse_max) {
        double r_max = locus_max(rx, ry);
        double sag = r_max * (1.0 - cos(M_PI / (double) out->len));
        expect_le(sag, eff_tol + 1e-11 * locus_max(1.0, r_max));
    }

  out:
    test_scope_pop();
}

static void curve_check_ellipse_case(
        struct test_loc loc,
        struct pt center, double rx, double ry, double angle, double tol,
        size_t exp_n_exact)
{
    locus_cleanup(arr_cleanup) pt_arr out = {0};
    curve_ellipse(&out, center, rx, ry, angle, tol);
    curve_check_ellipse_out(loc, center, rx, ry, angle, tol, &out, exp_n_exact);
}


// -----------------------------------------------------------------------------
// bulge
// -----------------------------------------------------------------------------

static void t_curve_bulge(void)
{
    struct pt p0 = make_pt(0.0, 0.0);
    struct pt p1 = make_pt(100.0, 0.0);

    // Positive, negative, semicircle, major arc, straight, degenerate, & extreme.
    curve_check_bulge_case(test_loc_here(), p0, p1, 0.45, 0.25, true);
    curve_check_bulge_case(test_loc_here(), p0, p1, -0.45, 0.25, true);
    curve_check_bulge_case(test_loc_here(), p0, p1, 1.0, 0.1, true);
    curve_check_bulge_case(test_loc_here(), p0, p1, -1.0, 0.1, true);
    curve_check_bulge_case(test_loc_here(), p0, p1, 2.0, 0.25, true);
    curve_check_bulge_case(test_loc_here(), p0, p1, -2.0, 0.25, true);
    curve_check_bulge_case(test_loc_here(), p0, p1, 0.0, 0.25, false);
    curve_check_bulge_case(test_loc_here(), p0, p1, 1e-8, 0.25, false);
    curve_check_bulge_case(test_loc_here(), p0, p1, -1e-8, 0.25, false);
    curve_check_bulge_case(test_loc_here(), p0, p0, 0.5, 0.25, false);
    curve_check_bulge_case(test_loc_here(), p0, p1, 0.5, 0.0, true);
    curve_check_bulge_case(test_loc_here(), p0, p1, 0.5, -1.0, true);
    curve_check_bulge_case(test_loc_here(), p0, p1, 1e9, 0.25, true);

    // Verify Y-down bow direction: positive bulge bows outward (-Y on +X edge).
    {
        locus_cleanup(arr_cleanup) pt_arr pos = {0};
        locus_cleanup(arr_cleanup) pt_arr neg = {0};
        curve_bulge_to(&pos, p0, p1, 0.5, 0.25);
        curve_bulge_to(&neg, p0, p1, -0.5, 0.25);
        require(pos.len > 2);
        require(neg.len > 2);
        expect_lt(pos.v[pos.len / 2].y, 0.0);
        expect_gt(neg.v[neg.len / 2].y, 0.0);
    }
}


// -----------------------------------------------------------------------------
// bezier
// -----------------------------------------------------------------------------

static void t_curve_quad_and_cubic(void)
{
    // Quadratic: flat, curved, default tol, & midpoint drag inverse.
    {
        locus_cleanup(arr_cleanup) pt_arr flat = {0};
        curve_quad_to(&flat, make_pt(0.0, 0.0), make_pt(50.0, 0.0),
                make_pt(100.0, 0.0), 0.25);
        expect_eq(flat.len, 1U);
        expect(pt_eq(flat.v[0], make_pt(100.0, 0.0)));
    }

    curve_check_quad_case(test_loc_here(),
            make_pt(10.0, 20.0), make_pt(80.0, -90.0), make_pt(210.0, 40.0), 0.25);
    curve_check_quad_case(test_loc_here(),
            make_pt(10.0, 20.0), make_pt(80.0, -90.0), make_pt(210.0, 40.0), 0.0);
    curve_check_quad_case(test_loc_here(),
            make_pt(0.0, 0.0), make_pt(100.0, 300.0), make_pt(200.0, 0.0), 0.05);

    // Depth clamp cap at 1024 segments.
    curve_check_quad_case(test_loc_here(),
            make_pt(0.0, 0.0), make_pt(500.0, 5000.0), make_pt(1000.0, 0.0), 1e-6);

    // curve_quad_from_midpoint: B(0.5) must equal dragged midpoint exactly.
    {
        struct pt p0 = make_pt(15.0, 42.0);
        struct pt mid = make_pt(95.0, -33.5);
        struct pt p2 = make_pt(210.0, 88.0);
        struct pt p1 = curve_quad_from_midpoint(p0, mid, p2);
        struct pt eval = curve_eval_quad(p0, p1, p2, 0.5);
        expect_near(eval.x, mid.x, 1e-12);
        expect_near(eval.y, mid.y, 1e-12);
    }

    // Cubic: flat (uniform 1/3, 2/3), symmetric arch, S-curve, & depth clamp.
    {
        locus_cleanup(arr_cleanup) pt_arr flat = {0};
        curve_cubic_to(&flat,
                make_pt(0.0, 0.0), make_pt(30.0, 0.0),
                make_pt(60.0, 0.0), make_pt(90.0, 0.0), 0.25);
        expect_eq(flat.len, 1U);
        expect(pt_eq(flat.v[0], make_pt(90.0, 0.0)));
    }

    // S-curve where B(0.5) == chord midpoint (100, 0); Wang bound must still subdivide.
    {
        locus_cleanup(arr_cleanup) pt_arr scurve = {0};
        curve_cubic_to(&scurve,
                make_pt(0.0, 0.0), make_pt(50.0, -120.0),
                make_pt(150.0, 120.0), make_pt(200.0, 0.0), 0.25);
        expect_gt(scurve.len, 8U);
    }

    curve_check_cubic_case(test_loc_here(),
            make_pt(0.0, 0.0), make_pt(50.0, -120.0),
            make_pt(150.0, 120.0), make_pt(200.0, 0.0), 0.25);
    curve_check_cubic_case(test_loc_here(),
            make_pt(-40.0, 20.0), make_pt(40.0, -160.0),
            make_pt(160.0, -160.0), make_pt(240.0, 30.0), 0.0);
    curve_check_cubic_case(test_loc_here(),
            make_pt(0.0, 0.0), make_pt(200.0, 4000.0),
            make_pt(800.0, -4000.0), make_pt(1000.0, 0.0), 1e-6);

    // Extreme +/-1e308 coordinates must not overflow flatness predicates into 1024-seg clamping.
    {
        locus_cleanup(arr_cleanup) pt_arr out = {0};
        struct pt hi = make_pt(1e308, -1e308);
        curve_quad_to(&out, hi, hi, hi, 0.25);
        expect_eq(out.len, 1U);
        expect(pt_eq(out.v[0], hi));

        arr_clear(&out);
        curve_quad_to(&out, make_pt(-1e308, 0.0), make_pt(0.0, 0.0), make_pt(1e308, 0.0), 0.25);
        expect_eq(out.len, 1U);
        expect(pt_eq(out.v[0], make_pt(1e308, 0.0)));

        // Squared deviation and tol^2 both overflow; hypot fallback still detects flatness.
        arr_clear(&out);
        curve_quad_to(&out, make_pt(-1e308, 0.0), make_pt(0.0, 1e308), make_pt(1e308, 0.0), 1e308);
        expect_eq(out.len, 1U);

        arr_clear(&out);
        curve_cubic_to(&out, hi, hi, hi, hi, 0.25);
        expect_eq(out.len, 1U);
        expect(pt_eq(out.v[0], hi));

        arr_clear(&out);
        curve_cubic_to(&out,
                make_pt(-1e308, 0.0), make_pt(-0.5e308, 0.0),
                make_pt(0.0, 0.0), make_pt(0.5e308, 0.0), 0.25);
        expect_eq(out.len, 1U);
        expect(pt_eq(out.v[0], make_pt(0.5e308, 0.0)));

        arr_clear(&out);
        curve_cubic_to(&out,
                make_pt(-1e308, 0.0), make_pt(-1e308, 1e308),
                make_pt(1e308, 1e308), make_pt(1e308, 0.0), 1e308);
        expect_eq(out.len, 1U);
    }
}


// -----------------------------------------------------------------------------
// catmull_rom
// -----------------------------------------------------------------------------

static bool curve_contains_pt(const pt_arr *out, struct pt target, double eps)
{
    for (size_t i = 0; i < out->len; ++i)
        if (pt_dist(out->v[i], target) <= eps) return true;
    return false;
}

static void t_curve_catmull_rom(void)
{
    // Empty / null / len == 1 / len == 2 & tail deduplication.
    {
        locus_cleanup(arr_cleanup) pt_arr out = {0};
        curve_catmull_rom(&out, nullptr, 3, false, 0.25);
        expect_eq(out.len, 0U);

        struct pt single = make_pt(5.0, 6.0);
        curve_catmull_rom(&out, &single, 0, false, 0.25);
        expect_eq(out.len, 0U);

        curve_catmull_rom(&out, &single, 1, false, 0.25);
        expect_eq(out.len, 1U);
        expect(pt_eq(out.v[0], single));

        // Second call with same starting point deduplicates against tail.
        struct pt pair[2] = { make_pt(5.0, 6.0), make_pt(25.0, 16.0) };
        curve_catmull_rom(&out, pair, 2, false, 0.25);
        expect_eq(out.len, 2U);
        expect(pt_eq(out.v[0], pair[0]));
        expect(pt_eq(out.v[1], pair[1]));

        // Closed len == 2 omits trailing duplicate of pair[0].
        arr_clear(&out);
        curve_catmull_rom(&out, pair, 2, true, 0.25);
        expect_eq(out.len, 2U);
        expect(pt_eq(out.v[0], pair[0]));
        expect(pt_eq(out.v[1], pair[1]));
    }

    // Open chain: passes through all knots and matches tangent smoothness.
    {
        static const struct pt pts[] = {
            { 0.0, 0.0 },
            { 60.0, -40.0 },
            { 140.0, -20.0 },
            { 210.0, 50.0 },
        };
        locus_cleanup(arr_cleanup) pt_arr out = {0};
        curve_catmull_rom(&out, pts, array_len(pts), false, 0.1);
        require(out.len > 4);
        curve_check_all_finite(test_loc_here(), out.v, out.len);
        expect(pt_eq(out.v[0], pts[0]));
        curve_check_last(test_loc_here(), &out, pts[3]);

        for (size_t i = 0; i < array_len(pts); ++i)
            expect_f(curve_contains_pt(&out, pts[i], 1e-12), "missing knot %zu", i);
    }

    // Uneven spacing loop-freedom: centripetal alpha=0.5 stays x-monotonic.
    {
        static const struct pt uneven[] = {
            { 0.0, 100.0 },
            { 160.0, 0.0 },
            { 168.0, 0.0 },
            { 328.0, 100.0 },
        };
        locus_cleanup(arr_cleanup) pt_arr out = {0};
        curve_catmull_rom(&out, uneven, array_len(uneven), false, 0.05);
        require(out.len > 4);
        for (size_t i = 1; i < out.len; ++i)
            expect_ge_f(out.v[i].x, out.v[i - 1].x - 1e-12, "loop back at %zu", i);
    }

    // Tangent smoothness across an interior knot with uneven spacing.
    {
        static const struct pt pts[] = {
            { 0.0, 50.0 },
            { 80.0, 0.0 },
            { 110.0, 10.0 },
            { 220.0, 80.0 },
        };
        locus_cleanup(arr_cleanup) pt_arr out = {0};
        curve_catmull_rom(&out, pts, array_len(pts), false, 1e-3);
        size_t k_idx = SIZE_MAX;
        for (size_t i = 1; i + 1 < out.len; ++i) {
            if (pt_eq(out.v[i], pts[1])) { k_idx = i; break; }
        }
        require_f(k_idx != SIZE_MAX, "interior knot pts[1] not found");
        struct pt t_in = pt_norm(pt_sub(out.v[k_idx], out.v[k_idx - 1]));
        struct pt t_out = pt_norm(pt_sub(out.v[k_idx + 1], out.v[k_idx]));
        expect_gt(pt_dot(t_in, t_out), 0.999);
    }

    // Closed loop: passes through all knots and omits trailing duplicate of pts[0].
    {
        static const struct pt loop[] = {
            { 100.0, 50.0 },
            { 250.0, 60.0 },
            { 270.0, 200.0 },
            { 120.0, 220.0 },
            { 70.0, 130.0 },
        };
        locus_cleanup(arr_cleanup) pt_arr out = {0};
        curve_catmull_rom(&out, loop, array_len(loop), true, 0.25);
        require(out.len > array_len(loop));
        curve_check_all_finite(test_loc_here(), out.v, out.len);
        expect(pt_eq(out.v[0], loop[0]));
        const struct pt *last = arr_last(&out);
        require_not_null(last);
        expect(!pt_eq(*last, loop[0]));
        expect_gt(curve_ring_signed_area(out.v, out.len), 0.0);

        for (size_t i = 0; i < array_len(loop); ++i)
            expect_f(curve_contains_pt(&out, loop[i], 1e-12), "missing loop knot %zu", i);
    }

    // Duplicate consecutive points stay finite and clean.
    {
        static const struct pt dupes[] = {
            { 10.0, 10.0 },
            { 10.0, 10.0 },
            { 60.0, 40.0 },
            { 60.0, 40.0 },
            { 110.0, 10.0 },
        };
        locus_cleanup(arr_cleanup) pt_arr out = {0};
        curve_catmull_rom(&out, dupes, array_len(dupes), false, 0.25);
        require(out.len >= 3);
        curve_check_all_finite(test_loc_here(), out.v, out.len);
        expect(pt_eq(out.v[0], dupes[0]));
        curve_check_last(test_loc_here(), &out, dupes[4]);
    }

    // Extreme knot scale (d_prev, d_next near 1e154) overflows denom to +inf;
    // curve_catmull_handle must fall back to the 1/3 chord handle cleanly.
    {
        double s = ldexp(1.0, 1020);
        const struct pt huge[] = {
            { -3.0 * s, -3.0 * s },
            {  3.0 * s,  3.0 * s },
            { -3.0 * s,  3.0 * s },
            {  3.0 * s, -3.0 * s },
        };
        locus_cleanup(arr_cleanup) pt_arr out = {0};
        curve_catmull_rom(&out, huge, array_len(huge), false, 0.25);
        curve_check_all_finite(test_loc_here(), out.v, out.len);
        expect_eq(out.len, array_len(huge));
        for (size_t i = 0; i < out.len && i < array_len(huge); ++i)
            expect(pt_eq(out.v[i], huge[i]));
    }
}


// -----------------------------------------------------------------------------
// ellipse
// -----------------------------------------------------------------------------

static void t_curve_ellipse(void)
{
    // Min clamp (N == 8), normal eccentric rotated, & max clamp (N == 512).
    curve_check_ellipse_case(
            test_loc_here(), make_pt(0.0, 0.0), 4.0, 3.0, 0.0, 10.0, curve_ellipse_min);
    curve_check_ellipse_case(
            test_loc_here(), make_pt(120.0, 80.0), 100.0, 40.0, 0.55, 0.25, 0);
    curve_check_ellipse_case(
            test_loc_here(), make_pt(-30.0, 50.0), 50.0, 120.0, -0.8, 0.0, 0);
    curve_check_ellipse_case(
            test_loc_here(), make_pt(0.0, 0.0), 1000.0, 500.0, 0.3, 1e-6, curve_ellipse_max);

    // Invalid inputs must be clean no-ops.
    locus_cleanup(arr_cleanup) pt_arr out = {0};
    curve_ellipse(&out, make_pt(0.0, 0.0), 0.0, 10.0, 0.0, 0.25);
    curve_ellipse(&out, make_pt(0.0, 0.0), 10.0, -5.0, 0.0, 0.25);
    curve_ellipse(&out, make_pt(NAN, 0.0), 10.0, 10.0, 0.0, 0.25);
    curve_ellipse(&out, make_pt(0.0, 0.0), 10.0, 10.0, INFINITY, 0.25);
    curve_ellipse(&out, make_pt(0.0, 0.0), 10.0, 10.0, 0.0, NAN);
    expect_eq(out.len, 0U);
}


// -----------------------------------------------------------------------------
// splitters & invalid inputs
// -----------------------------------------------------------------------------

static void curve_check_split_equiv(
        struct test_loc loc,
        struct pt start, const pt_arr *whole, const pt_arr *halves, double max_dist)
{
    test_scope_push(loc, "whole=%zu halves=%zu", whole->len, halves->len);
    require(whole->len >= 1 && halves->len >= 1);
    curve_check_last(test_loc_here(), halves, whole->v[whole->len - 1]);
    for (size_t i = 0; i < halves->len; ++i) {
        double d = curve_dist_point_polyline(
                halves->v[i], start, whole->v, whole->len);
        expect_le_f(d, max_dist + 1e-7, "half vertex %zu dist=%g", i, d);
    }
    test_scope_pop();
}

static void t_curve_splitters(void)
{
    static constexpr double ts[] = { 0.15, 0.5, 0.8 };

    // Bulge splitter: positive, negative, major arc, straight, & clamped t.
    {
        struct pt p0 = make_pt(20.0, 30.0);
        struct pt p1 = make_pt(180.0, 90.0);
        static constexpr double bulges[] = { 0.45, -0.75, 2.0, 0.0 };

        for (size_t bi = 0; bi < array_len(bulges); ++bi) {
            double b = bulges[bi];
            locus_cleanup(arr_cleanup) pt_arr whole = {0};
            curve_bulge_to(&whole, p0, p1, b, 0.1);

            for (size_t ti = 0; ti < array_len(ts); ++ti) {
                double t = ts[ti];
                struct curve_bulge_parts sp = {0};
                curve_bulge_split(p0, p1, b, t, &sp);

                locus_cleanup(arr_cleanup) pt_arr halves = {0};
                curve_bulge_to(&halves, p0, sp.mid, sp.a, 0.1);
                curve_bulge_to(&halves, sp.mid, p1, sp.b, 0.1);
                curve_check_split_equiv(test_loc_here(), p0, &whole, &halves, 0.1);
            }
        }

        // Clamped t <= 0, t >= 1, and nullptr output pointer.
        struct curve_bulge_parts sp = {0};
        curve_bulge_split(p0, p1, 0.6, -0.5, &sp);
        expect(pt_eq(sp.mid, p0));
        expect_near(sp.a, 0.0, 0.0);
        expect_near(sp.b, 0.6, 1e-12);

        curve_bulge_split(p0, p1, 0.6, 1.5, &sp);
        expect(pt_eq(sp.mid, p1));
        expect_near(sp.a, 0.6, 1e-12);
        expect_near(sp.b, 0.0, 0.0);

        curve_bulge_split(p0, p1, 0.6, 0.5, nullptr);
    }

    // Quadratic splitter.
    {
        struct pt p0 = make_pt(10.0, 20.0);
        struct pt p1 = make_pt(90.0, -140.0);
        struct pt p2 = make_pt(230.0, 60.0);
        locus_cleanup(arr_cleanup) pt_arr whole = {0};
        curve_quad_to(&whole, p0, p1, p2, 0.1);

        for (size_t ti = 0; ti < array_len(ts); ++ti) {
            double t = ts[ti];
            struct curve_quad_parts sp = {0};
            curve_quad_split(p0, p1, p2, t, &sp);

            struct pt eval_mid = curve_eval_quad(p0, p1, p2, t);
            expect_near(sp.mid.x, eval_mid.x, 1e-11);
            expect_near(sp.mid.y, eval_mid.y, 1e-11);

            struct pt eval_l = curve_eval_quad(p0, sp.a1, sp.mid, 0.4);
            struct pt orig_l = curve_eval_quad(p0, p1, p2, 0.4 * t);
            expect_near(eval_l.x, orig_l.x, 1e-11);
            expect_near(eval_l.y, orig_l.y, 1e-11);

            struct pt eval_r = curve_eval_quad(sp.mid, sp.b1, p2, 0.6);
            struct pt orig_r = curve_eval_quad(p0, p1, p2, t + 0.6 * (1.0 - t));
            expect_near(eval_r.x, orig_r.x, 1e-11);
            expect_near(eval_r.y, orig_r.y, 1e-11);

            locus_cleanup(arr_cleanup) pt_arr halves = {0};
            curve_quad_to(&halves, p0, sp.a1, sp.mid, 0.1);
            curve_quad_to(&halves, sp.mid, sp.b1, p2, 0.1);
            curve_check_split_equiv(test_loc_here(), p0, &whole, &halves, 0.1);
        }

        struct curve_quad_parts sp = {0};
        curve_quad_split(p0, p1, p2, -1.0, &sp);
        expect(pt_eq(sp.mid, p0));
        curve_quad_split(p0, p1, p2, 2.0, &sp);
        expect(pt_eq(sp.mid, p2));
        curve_quad_split(p0, p1, p2, 0.5, nullptr);
    }

    // Cubic splitter.
    {
        struct pt p0 = make_pt(0.0, 10.0);
        struct pt c1 = make_pt(60.0, -150.0);
        struct pt c2 = make_pt(170.0, 180.0);
        struct pt p3 = make_pt(250.0, -20.0);
        locus_cleanup(arr_cleanup) pt_arr whole = {0};
        curve_cubic_to(&whole, p0, c1, c2, p3, 0.1);

        for (size_t ti = 0; ti < array_len(ts); ++ti) {
            double t = ts[ti];
            struct curve_cubic_parts sp = {0};
            curve_cubic_split(p0, c1, c2, p3, t, &sp);

            struct pt eval_mid = curve_eval_cubic(p0, c1, c2, p3, t);
            expect_near(sp.mid.x, eval_mid.x, 1e-11);
            expect_near(sp.mid.y, eval_mid.y, 1e-11);

            struct pt eval_l = curve_eval_cubic(p0, sp.a1, sp.a2, sp.mid, 0.35);
            struct pt orig_l = curve_eval_cubic(p0, c1, c2, p3, 0.35 * t);
            expect_near(eval_l.x, orig_l.x, 1e-11);
            expect_near(eval_l.y, orig_l.y, 1e-11);

            struct pt eval_r = curve_eval_cubic(sp.mid, sp.b1, sp.b2, p3, 0.7);
            struct pt orig_r = curve_eval_cubic(p0, c1, c2, p3, t + 0.7 * (1.0 - t));
            expect_near(eval_r.x, orig_r.x, 1e-11);
            expect_near(eval_r.y, orig_r.y, 1e-11);

            locus_cleanup(arr_cleanup) pt_arr halves = {0};
            curve_cubic_to(&halves, p0, sp.a1, sp.a2, sp.mid, 0.1);
            curve_cubic_to(&halves, sp.mid, sp.b1, sp.b2, p3, 0.1);
            curve_check_split_equiv(test_loc_here(), p0, &whole, &halves, 0.4);
        }

        struct curve_cubic_parts sp = {0};
        curve_cubic_split(p0, c1, c2, p3, 0.0, &sp);
        expect(pt_eq(sp.mid, p0));
        curve_cubic_split(p0, c1, c2, p3, 1.0, &sp);
        expect(pt_eq(sp.mid, p3));
        curve_cubic_split(p0, c1, c2, p3, 0.5, nullptr);
    }

    // Extreme +/-1e308 splitters remain finite via pt_lerp overflow fallback.
    {
        struct pt a = make_pt(-1e308, 1e308);
        struct pt b = make_pt(1e308, -1e308);
        static constexpr double extreme_ts[] = { 0.0, 0.25, 0.5, 0.75, 1.0 };

        for (size_t ti = 0; ti < array_len(extreme_ts); ++ti) {
            double t = extreme_ts[ti];
            struct curve_bulge_parts bsp = {0};
            curve_bulge_split(a, b, 0.5, t, &bsp);
            expect(pt_finite(bsp.mid) && isfinite(bsp.a) && isfinite(bsp.b));

            struct curve_quad_parts qsp = {0};
            curve_quad_split(a, pt_nil(), b, t, &qsp);
            expect(pt_finite(qsp.a1) && pt_finite(qsp.mid) && pt_finite(qsp.b1));

            struct curve_cubic_parts csp = {0};
            curve_cubic_split(a, b, a, b, t, &csp);
            expect(pt_finite(csp.a1) && pt_finite(csp.a2) && pt_finite(csp.mid) &&
                   pt_finite(csp.b1) && pt_finite(csp.b2));
        }

        struct curve_bulge_parts bsp = {0};
        curve_bulge_split(a, b, 0.5, 0.5, &bsp);
        expect(pt_eq(bsp.mid, pt_nil()));

        struct curve_quad_parts qsp = {0};
        curve_quad_split(a, pt_nil(), b, 0.5, &qsp);
        expect(pt_eq(qsp.mid, pt_nil()));
        expect(pt_eq(qsp.a1, make_pt(-0.5e308, 0.5e308)));
        expect(pt_eq(qsp.b1, make_pt(0.5e308, -0.5e308)));

        struct curve_cubic_parts csp = {0};
        curve_cubic_split(a, b, a, b, 0.5, &csp);
        expect(pt_eq(csp.mid, pt_nil()));
    }
}

static void t_curve_non_finite_noop(void)
{
    struct pt ok = make_pt(10.0, 20.0);
    struct pt bad_nan = make_pt(NAN, 0.0);
    struct pt bad_inf = make_pt(0.0, INFINITY);
    struct pt sentinel = make_pt(42.0, 43.0);

    locus_cleanup(arr_cleanup) pt_arr out = {0};
    arr_push(&out, sentinel);

    curve_bulge_to(&out, bad_nan, ok, 0.5, 0.25);
    curve_bulge_to(&out, ok, bad_inf, 0.5, 0.25);
    curve_bulge_to(&out, ok, make_pt(50.0, 20.0), NAN, 0.25);
    curve_bulge_to(&out, ok, make_pt(50.0, 20.0), 0.5, INFINITY);

    curve_quad_to(&out, bad_nan, ok, ok, 0.25);
    curve_quad_to(&out, ok, bad_inf, ok, 0.25);
    curve_quad_to(&out, ok, ok, bad_nan, 0.25);
    curve_quad_to(&out, ok, ok, ok, NAN);

    curve_cubic_to(&out, bad_nan, ok, ok, ok, 0.25);
    curve_cubic_to(&out, ok, bad_inf, ok, ok, 0.25);
    curve_cubic_to(&out, ok, ok, bad_nan, ok, 0.25);
    curve_cubic_to(&out, ok, ok, ok, bad_inf, 0.25);
    curve_cubic_to(&out, ok, ok, ok, ok, -INFINITY);

    struct pt cr_bad[] = { ok, make_pt(30.0, 40.0), bad_nan };
    curve_catmull_rom(&out, cr_bad, array_len(cr_bad), false, 0.25);
    curve_catmull_rom(&out, cr_bad, 2, true, NAN);

    // Null output pointers must not crash.
    curve_bulge_to(nullptr, ok, make_pt(20.0, 20.0), 0.5, 0.25);
    curve_quad_to(nullptr, ok, ok, ok, 0.25);
    curve_cubic_to(nullptr, ok, ok, ok, ok, 0.25);
    curve_ellipse(nullptr, ok, 10.0, 10.0, 0.0, 0.25);

    struct curve_bulge_parts bsp = { .mid = sentinel, .a = 7.0, .b = 8.0 };
    struct curve_quad_parts qsp = { .mid = sentinel };
    struct curve_cubic_parts csp = { .mid = sentinel };
    curve_bulge_split(bad_nan, ok, 0.5, 0.5, &bsp);
    curve_quad_split(ok, bad_inf, ok, 0.5, &qsp);
    curve_cubic_split(ok, ok, ok, ok, NAN, &csp);
    expect(pt_eq(bsp.mid, sentinel) && pt_eq(qsp.mid, sentinel) && pt_eq(csp.mid, sentinel));
    expect_near(bsp.a, 7.0, 0.0);
    expect_near(bsp.b, 8.0, 0.0);

    expect_eq(out.len, 1U);
    expect(pt_eq(out.v[0], sentinel));
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

static struct pt curve_fuzz_pt(struct test_fuzz *fz, bool allow_bad)
{
    if (allow_bad && test_fuzz_chance(fz, 1, 32)) {
        static constexpr double bad[] = { NAN, INFINITY, -INFINITY };
        double v = bad[test_fuzz_index(fz, array_len(bad))];
        double o = test_fuzz_f64(fz, -1000.0, 1000.0);
        return test_fuzz_bool(fz) ? make_pt(v, o) : make_pt(o, v);
    }
    if (test_fuzz_chance(fz, 1, 16)) {
        static constexpr double scale[] = { 0.0, 1e-6, -1e-6, 1e6, -1e6 };
        return make_pt(
                scale[test_fuzz_index(fz, array_len(scale))],
                scale[test_fuzz_index(fz, array_len(scale))]);
    }
    return make_pt(
            test_fuzz_f64(fz, -2000.0, 2000.0),
            test_fuzz_f64(fz, -2000.0, 2000.0));
}

static double curve_fuzz_tol(struct test_fuzz *fz)
{
    static constexpr double bad[] = { NAN, INFINITY, -INFINITY };
    uint64_t kind = test_fuzz_range(fz, 0, 8);
    if (kind == 0) return 0.0;
    if (kind == 1) return -1.0;
    if (kind == 2) return 1e-4;
    if (kind == 3) return bad[test_fuzz_index(fz, array_len(bad))];
    return test_fuzz_f64(fz, 0.05, 10.0);
}

static double curve_fuzz_t(struct test_fuzz *fz)
{
    static constexpr double edge[] = { -0.5, 0.0, 1.0, 1.5, NAN, INFINITY, -INFINITY };
    if (test_fuzz_chance(fz, 1, 5))
        return edge[test_fuzz_index(fz, array_len(edge))];
    return test_fuzz_f64(fz, 0.01, 0.99);
}

static void curve_fuzz_check_bulge_split(
        struct pt p0, struct pt p1, double bulge, double tol, double t,
        const pt_arr *whole, pt_arr *halves)
{
    struct pt sentinel = make_pt(42.0, 43.0);
    struct curve_bulge_parts sp = { .mid = sentinel, .a = 7.0, .b = 8.0 };
    curve_bulge_split(p0, p1, bulge, t, nullptr);
    curve_bulge_split(p0, p1, bulge, t, &sp);
    if (!isfinite(t)) {
        expect(pt_eq(sp.mid, sentinel) && sp.a == 7.0 && sp.b == 8.0);
        return;
    }

    expect(pt_finite(sp.mid) && isfinite(sp.a) && isfinite(sp.b));
    if (t <= 0.0) expect(pt_eq(sp.mid, p0) && sp.a == 0.0);
    if (t >= 1.0) expect(pt_eq(sp.mid, p1) && sp.b == 0.0);

    arr_clear(halves);
    curve_bulge_to(halves, p0, sp.mid, sp.a, tol);
    curve_bulge_to(halves, sp.mid, p1, sp.b, tol);
    curve_check_all_finite(test_loc_here(), halves->v, halves->len);
    if (halves->len) curve_check_last(test_loc_here(), halves, p1);
    if (whole->len < 1024U) {
        double eff_tol = tol <= 0.0 ? geom_default_tol : tol;
        double len = pt_dist(p0, p1);
        double r = (fabs(bulge) >= 1e-6 && len > 0.0)
            ? (len * 0.25) * (1.0 / fabs(bulge) + fabs(bulge))
            : 0.0;
        double max_dist = locus_max(eff_tol, r * 1e-9);
        curve_check_split_equiv(test_loc_here(), p0, whole, halves, max_dist);
    }
}

static void curve_fuzz_bulge(struct test_fuzz *fz, pt_arr *out)
{
    struct pt p0 = curve_fuzz_pt(fz, true);
    struct pt p1 = curve_fuzz_pt(fz, true);
    double bulge = test_fuzz_chance(fz, 1, 16)
        ? (test_fuzz_bool(fz) ? 1e9 : -1e9)
        : test_fuzz_f64(fz, -5.0, 5.0);
    if (test_fuzz_chance(fz, 1, 32)) bulge = NAN;
    double tol = curve_fuzz_tol(fz);
    double t = curve_fuzz_t(fz);
    struct pt sentinel = make_pt(42.0, 43.0);

    curve_bulge_to(nullptr, p0, p1, bulge, tol);
    arr_clear(out);
    arr_push(out, sentinel);
    curve_bulge_to(out, p0, p1, bulge, tol);

    if (!pt_finite(p0) || !pt_finite(p1) || !isfinite(bulge) || !isfinite(tol)) {
        expect(out->len == 1U && pt_eq(out->v[0], sentinel));
        return;
    }

    arr_clear(out);
    curve_bulge_to(out, p0, p1, bulge, tol);
    bool is_arc = fabs(bulge) >= 1e-6 && pt_dist(p0, p1) > 0.0;
    curve_check_bulge_out(test_loc_here(), p0, p1, bulge, tol, out, is_arc, false);

    locus_cleanup(arr_cleanup) pt_arr halves = {0};
    curve_fuzz_check_bulge_split(p0, p1, bulge, tol, t, out, &halves);
}

static void curve_fuzz_check_quad_split(
        struct pt p0, struct pt p1, struct pt p2, double tol, double t,
        const pt_arr *whole, pt_arr *halves)
{
    struct pt sentinel = make_pt(42.0, 43.0);
    struct curve_quad_parts sp = { .a1 = sentinel, .mid = sentinel, .b1 = sentinel };
    curve_quad_split(p0, p1, p2, t, nullptr);
    curve_quad_split(p0, p1, p2, t, &sp);
    if (!isfinite(t)) {
        expect(pt_eq(sp.a1, sentinel) && pt_eq(sp.mid, sentinel) && pt_eq(sp.b1, sentinel));
        return;
    }

    expect(pt_finite(sp.a1) && pt_finite(sp.mid) && pt_finite(sp.b1));
    struct pt ctrl[3] = { p0, p1, p2 };
    double scale = curve_coord_scale_pts(ctrl, 3);
    double tc = locus_bound(t, 0.0, 1.0);
    struct pt eval_mid = curve_eval_quad(p0, p1, p2, tc);
    expect_near(sp.mid.x, eval_mid.x, locus_max(1e-11, scale * 1e-12));
    expect_near(sp.mid.y, eval_mid.y, locus_max(1e-11, scale * 1e-12));

    arr_clear(halves);
    curve_quad_to(halves, p0, sp.a1, sp.mid, tol);
    curve_check_last(test_loc_here(), halves, sp.mid);
    curve_quad_to(halves, sp.mid, sp.b1, p2, tol);
    curve_check_last(test_loc_here(), halves, p2);
    double eff_tol = tol <= 0.0 ? geom_default_tol : tol;
    if (!curve_quad_clamped(p0, p1, p2, eff_tol, 0)) {
        curve_check_split_equiv(
                test_loc_here(), p0, whole, halves, locus_max(eff_tol, scale * 1e-11));
    }

    struct pt recon = curve_quad_from_midpoint(p0, p1, p2);
    struct pt eval_half = curve_eval_quad(p0, recon, p2, 0.5);
    expect_near(eval_half.x, p1.x, locus_max(1e-11, scale * 1e-12));
    expect_near(eval_half.y, p1.y, locus_max(1e-11, scale * 1e-12));
}

static void curve_fuzz_quad(struct test_fuzz *fz, pt_arr *out)
{
    struct pt p0 = curve_fuzz_pt(fz, true);
    struct pt p1 = curve_fuzz_pt(fz, true);
    struct pt p2 = curve_fuzz_pt(fz, true);
    double tol = curve_fuzz_tol(fz);
    double t = curve_fuzz_t(fz);
    struct pt sentinel = make_pt(42.0, 43.0);

    curve_quad_to(nullptr, p0, p1, p2, tol);
    arr_clear(out);
    arr_push(out, sentinel);
    curve_quad_to(out, p0, p1, p2, tol);

    if (!pt_finite(p0) || !pt_finite(p1) || !pt_finite(p2) || !isfinite(tol)) {
        expect(out->len == 1U && pt_eq(out->v[0], sentinel));
        return;
    }

    arr_clear(out);
    curve_quad_to(out, p0, p1, p2, tol);
    curve_check_quad_out(test_loc_here(), p0, p1, p2, tol, out);

    locus_cleanup(arr_cleanup) pt_arr halves = {0};
    curve_fuzz_check_quad_split(p0, p1, p2, tol, t, out, &halves);
}

static void curve_fuzz_check_cubic_split(
        struct pt p0, struct pt c1, struct pt c2, struct pt p3, double tol, double t,
        const pt_arr *whole, pt_arr *halves)
{
    struct pt sentinel = make_pt(42.0, 43.0);
    struct curve_cubic_parts sp = {
        .a1 = sentinel, .a2 = sentinel, .mid = sentinel, .b1 = sentinel, .b2 = sentinel,
    };
    curve_cubic_split(p0, c1, c2, p3, t, nullptr);
    curve_cubic_split(p0, c1, c2, p3, t, &sp);
    if (!isfinite(t)) {
        expect(pt_eq(sp.mid, sentinel) && pt_eq(sp.a1, sentinel) && pt_eq(sp.b2, sentinel));
        return;
    }

    expect(pt_finite(sp.a1) && pt_finite(sp.a2) && pt_finite(sp.mid) &&
           pt_finite(sp.b1) && pt_finite(sp.b2));
    struct pt ctrl[4] = { p0, c1, c2, p3 };
    double scale = curve_coord_scale_pts(ctrl, 4);
    double tc = locus_bound(t, 0.0, 1.0);
    struct pt eval_mid = curve_eval_cubic(p0, c1, c2, p3, tc);
    expect_near(sp.mid.x, eval_mid.x, locus_max(1e-11, scale * 1e-12));
    expect_near(sp.mid.y, eval_mid.y, locus_max(1e-11, scale * 1e-12));

    arr_clear(halves);
    curve_cubic_to(halves, p0, sp.a1, sp.a2, sp.mid, tol);
    curve_check_last(test_loc_here(), halves, sp.mid);
    curve_cubic_to(halves, sp.mid, sp.b1, sp.b2, p3, tol);
    curve_check_last(test_loc_here(), halves, p3);
    double eff_tol = tol <= 0.0 ? geom_default_tol : tol;
    if (!curve_cubic_clamped(p0, c1, c2, p3, eff_tol, 0)) {
        curve_check_split_equiv(
                test_loc_here(), p0, whole, halves,
                locus_max(4.0 * eff_tol, scale * 1e-11));
    }
}

static void curve_fuzz_cubic(struct test_fuzz *fz, pt_arr *out)
{
    struct pt p0 = curve_fuzz_pt(fz, true);
    struct pt c1 = curve_fuzz_pt(fz, true);
    struct pt c2 = curve_fuzz_pt(fz, true);
    struct pt p3 = curve_fuzz_pt(fz, true);
    double tol = curve_fuzz_tol(fz);
    double t = curve_fuzz_t(fz);
    struct pt sentinel = make_pt(42.0, 43.0);

    curve_cubic_to(nullptr, p0, c1, c2, p3, tol);
    arr_clear(out);
    arr_push(out, sentinel);
    curve_cubic_to(out, p0, c1, c2, p3, tol);

    if (!pt_finite(p0) || !pt_finite(c1) || !pt_finite(c2) ||
        !pt_finite(p3) || !isfinite(tol)) {
        expect(out->len == 1U && pt_eq(out->v[0], sentinel));
        return;
    }

    arr_clear(out);
    curve_cubic_to(out, p0, c1, c2, p3, tol);
    curve_check_cubic_out(test_loc_here(), p0, c1, c2, p3, tol, out);

    locus_cleanup(arr_cleanup) pt_arr halves = {0};
    curve_fuzz_check_cubic_split(p0, c1, c2, p3, tol, t, out, &halves);
}

static void curve_fuzz_catmull(struct test_fuzz *fz, pt_arr *out)
{
    struct pt pts[16] = {0};
    size_t len = test_fuzz_len(fz, 0, array_len(pts));
    bool all_finite = true;
    for (size_t i = 0; i < len; ++i) {
        pts[i] = curve_fuzz_pt(fz, true);
        if (!pt_finite(pts[i])) all_finite = false;
    }

    bool closed = test_fuzz_bool(fz);
    double tol = curve_fuzz_tol(fz);
    struct pt sentinel = make_pt(42.0, 43.0);

    curve_catmull_rom(nullptr, pts, len, closed, tol);
    arr_clear(out);
    arr_push(out, sentinel);
    curve_catmull_rom(out, pts, len, closed, tol);

    if (!len || !all_finite || !isfinite(tol)) {
        expect(out->len == 1U && pt_eq(out->v[0], sentinel));
        return;
    }

    arr_clear(out);
    curve_catmull_rom(out, pts, len, closed, tol);
    curve_check_all_finite(test_loc_here(), out->v, out->len);
    require(expect_ge(out->len, 1U));
    expect(pt_eq(out->v[0], pts[0]));

    for (size_t i = 0; i < len; ++i)
        expect_f(curve_contains_pt(out, pts[i], 1e-12), "missing knot %zu", i);

    const struct pt *last = arr_last(out);
    require_not_null(last);
    if (!closed) {
        expect_le(pt_dist(*last, pts[len - 1]), 1e-24);
    }
    else if (len >= 2 && pt_dist(pts[len - 1], pts[0]) > 1e-24) {
        expect(!pt_eq(*last, pts[0]));
    }

    // Tail deduplication when appending onto a buffer already ending at pts[0].
    locus_cleanup(arr_cleanup) pt_arr app = {0};
    arr_push(&app, pts[0]);
    curve_catmull_rom(&app, pts, len, closed, tol);
    expect_eq(app.len, out->len);
    if (app.len == out->len && out->len >= 2)
        expect(pt_eq(app.v[1], out->v[1]));
}

static void curve_fuzz_ellipse(struct test_fuzz *fz, pt_arr *out)
{
    static constexpr double bad[] = { 0.0, -5.0, NAN, INFINITY, -INFINITY };
    struct pt center = curve_fuzz_pt(fz, true);
    double rx = test_fuzz_chance(fz, 1, 8)
        ? bad[test_fuzz_index(fz, array_len(bad))]
        : test_fuzz_f64(fz, 1.0, 2000.0);
    double ry = test_fuzz_chance(fz, 1, 8)
        ? bad[test_fuzz_index(fz, array_len(bad))]
        : test_fuzz_f64(fz, 1.0, 2000.0);
    double angle = test_fuzz_chance(fz, 1, 16)
        ? bad[test_fuzz_index(fz, array_len(bad))]
        : test_fuzz_f64(fz, -10.0, 10.0);
    double tol = curve_fuzz_tol(fz);
    struct pt sentinel = make_pt(42.0, 43.0);

    curve_ellipse(nullptr, center, rx, ry, angle, tol);
    arr_clear(out);
    arr_push(out, sentinel);
    curve_ellipse(out, center, rx, ry, angle, tol);

    if (!pt_finite(center) || !f64_is_pos(rx) || !f64_is_pos(ry) ||
        !isfinite(angle) || !isfinite(tol))
    {
        expect(out->len == 1U && pt_eq(out->v[0], sentinel));
        return;
    }

    arr_clear(out);
    curve_ellipse(out, center, rx, ry, angle, tol);
    curve_check_ellipse_out(test_loc_here(), center, rx, ry, angle, tol, out, 0);
}

static double curve_pt_polyline_dist(struct pt p, const struct pt *poly, size_t len)
{
    if (len == 1) return pt_dist(p, poly[0]);
    double best = INFINITY;
    for (size_t s = 0; s + 1 < len; ++s) {
        double d = geom_pt_seg_dist(p, poly[s], poly[s + 1]);
        if (d < best) best = d;
    }
    return best;
}

static void curve_fuzz_simplify(struct test_fuzz *fz, pt_arr *out)
{
    size_t n = (size_t) test_fuzz_range(fz, 1, 24);
    struct pt pts[24];
    for (size_t i = 0; i < n; ++i)
        pts[i] = curve_fuzz_pt(fz, false);
    double tol = test_fuzz_f64(fz, 0.0, 25.0);

    if (curve_simplify_open(pts, n, tol, out)) {
        require(out->len >= 1 && out->len <= n);
        curve_check_all_finite(test_loc_here(), out->v, out->len);
        // Every input vertex must lie within <= tol of some kept chord (or endpoint).
        for (size_t i = 0; i < n; ++i)
            expect_le(curve_pt_polyline_dist(pts[i], out->v, out->len), tol + 1e-7);
    }

    bool want_cw = test_fuzz_bool(fz);
    if (curve_simplify_closed(pts, n, tol, want_cw, out)) {
        require(out->len >= 3 && out->len <= n);
        curve_check_all_finite(test_loc_here(), out->v, out->len);
        double area = curve_ring_signed_area(out->v, out->len);
        if (want_cw) expect_gt(area, 1e-12);
        else expect_lt(area, -1e-12);
    }
}

static void t_curve_fuzz(void)
{
    locus_cleanup(arr_cleanup) pt_arr out = {0};
    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(256);

    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        switch (test_fuzz_range(&fz, 0, 5))
        {
        case 0: { curve_fuzz_bulge(&fz, &out); break; }
        case 1: { curve_fuzz_quad(&fz, &out); break; }
        case 2: { curve_fuzz_cubic(&fz, &out); break; }
        case 3: { curve_fuzz_catmull(&fz, &out); break; }
        case 4: { curve_fuzz_ellipse(&fz, &out); break; }
        default: { curve_fuzz_simplify(&fz, &out); break; }
        }
        char err[128] = {0};
        expect_eq(test_stderr_read(err, sizeof(err)), 0U);
    }
}


// -----------------------------------------------------------------------------
// Ramer-Douglas-Peucker simplification
// -----------------------------------------------------------------------------

static void t_curve_simplify(void)
{
    locus_cleanup(arr_cleanup) pt_arr out = {0};

    // 1. Open-arc RDP collapses collinear samples and preserves sharp corners.
    {
        static const struct pt pts[] = {
            { 0.0, 0.0 },
            { 2.0, 0.02 },
            { 5.0, -0.01 },
            { 10.0, 0.0 },
            { 10.0, 4.0 },
            { 10.0, 10.0 },
        };
        require(curve_simplify_open(pts, array_len(pts), 0.1, &out));
        require(expect_eq(out.len, 3U));
        expect(pt_eq(out.v[0], make_pt(0.0, 0.0)));
        expect(pt_eq(out.v[1], make_pt(10.0, 0.0)));
        expect(pt_eq(out.v[2], make_pt(10.0, 10.0)));
    }

    // 2. Hairpin U-turn uses segment distance (not infinite line distance) so apex survives.
    {
        static const struct pt hairpin[] = {
            { 0.0, 0.0 },
            { 10.0, 0.0 },
            { 0.1, 0.0 },
        };
        require(curve_simplify_open(hairpin, array_len(hairpin), 0.5, &out));
        require(expect_eq(out.len, 3U));
        expect(pt_eq(out.v[1], make_pt(10.0, 0.0)));
    }

    // 3. Closed-loop RDP via antipodal 2-anchor split, CW/CCW winding, and large-tol fallback.
    {
        static const struct pt ccw_sq[] = {
            { 0.0, 0.0 }, { 0.0, 5.0 }, { 0.0, 10.0 },
            { 5.0, 10.0 }, { 10.0, 10.0 },
            { 10.0, 5.0 }, { 10.0, 0.0 },
            { 5.0, 0.0 }, { 0.0, 0.0 },
        };
        require(curve_simplify_closed(ccw_sq, array_len(ccw_sq), 0.05, true, &out));
        require(expect_eq(out.len, 4U));
        expect_near(curve_ring_signed_area(out.v, out.len), 100.0, 1e-9);

        require(curve_simplify_closed(ccw_sq, array_len(ccw_sq), 0.05, false, &out));
        require(expect_eq(out.len, 4U));
        expect_near(curve_ring_signed_area(out.v, out.len), -100.0, 1e-9);

        // Huge tolerance must still keep >= 3 non-collinear vertices.
        require(curve_simplify_closed(ccw_sq, array_len(ccw_sq), 1e6, true, &out));
        expect_ge(out.len, 3U);
        expect_gt(curve_ring_signed_area(out.v, out.len), 1.0);

        // Needle triangle with area 5e-9 > 1e-12 survives fallback even when d^2 = 1e-20.
        static const struct pt needle[] = {
            { 0.0, 0.0 }, { 100.0, 0.0 }, { 50.0, 1e-10 },
        };
        require(curve_simplify_closed(needle, array_len(needle), 100.0, true, &out));
        expect_eq(out.len, 3U);
        expect_near(curve_ring_signed_area(out.v, out.len), 5e-9, 1e-15);
    }

    // 4. Scale-safe extreme tolerance (> 1e154) does not overflow tol^2 to +Inf.
    {
        static const struct pt huge[] = {
            { 0.0, 0.0 }, { 1e200, 0.0 }, { 1e200, 1e200 },
        };
        require(curve_simplify_open(huge, array_len(huge), 1e155, &out));
        expect_eq(out.len, 3U);
        expect(pt_eq(out.v[1], make_pt(1e200, 0.0)));
    }

    // 5. Floating-point cancellation and reversal-invariant shoelace anchor regressions.
    {
        // Zero-area self-retraced spike with distant anchor must reject cleanly.
        static const struct pt spike[] = {
            { 39.21568627450961, 39.21553627108483 },
            { 0.0, 0.0 },
            { 0.0, 1e6 },
            { -1960.936898860484, 572.0221251267503 },
            { 0.0, 1e6 },
            { 0.0, -1e6 },
            { 0.0, 0.0 },
        };
        expect(!curve_simplify_closed(spike, array_len(spike), 0.0, false, &out));

        // Sign-flipped cancellation loop with exact area ~6.7e-18 << 1e-12 rejects cleanly.
        static const struct pt cancel[] = {
            { 22.125842524509608, 39.21509785395028 },
            { 0.0, 0.0 },
            { 1e-6, 1e-6 },
            { -2000.0, -1999.9999999999866 },
            { 0.0, 0.0 },
        };
        expect(!curve_simplify_closed(cancel, array_len(cancel), 0.0, false, &out));

        // Boundary-rounding 1e-6 loop (exact area < 1e-12) rejects cleanly.
        static const struct pt boundary[] = {
            { 0.0, -1e-6 }, { 1e-6, 0.0 }, { -1e-6, -1e-6 }, { 0.0, 0.0 },
            { 0.0, 1e-6 }, { -1e-6, 0.0 }, { -1e-6, -1e-6 }, { -1e-6, 0.0 },
            { -1e-6, -1e-6 }, { 0.0, 0.0 },
        };
        expect(!curve_simplify_closed(boundary, array_len(boundary), 0.0, false, &out));

        // Tiny valid triangle far from origin preserves exact positive area.
        static const struct pt far_tri[] = {
            { -1843.137254901961, -1843.137254901961 },
            { -1843.137254901961, -1843.1372549051441 },
            { -1843.1277181587968, -1843.137254901961 },
        };
        require(curve_simplify_closed(far_tri, array_len(far_tri), 0.0, true, &out));
        expect_gt(curve_ring_signed_area(out.v, out.len), 1e-11);

        // Tiny triangle + distant collinear outlier preserves exact area across arr_reverse.
        static const struct pt rev_outlier[] = {
            { -1843.137254901961, -1843.137254901961 },
            { -1843.1277181587968, -1843.137254901961 },
            { -1843.137254901961, -1843.137254907587 },
            { 1262.7450980392156, -1843.137254901961 },
            { -1843.137254901961, -1843.137254901961 },
        };
        require(curve_simplify_closed(rev_outlier, array_len(rev_outlier), 0.0, true, &out));
        expect_gt(curve_ring_signed_area(out.v, out.len), 1e-11);
    }

    // 6. Invalid/degenerate inputs reject cleanly.
    {
        static const struct pt bad[] = { { 0.0, 0.0 }, { NAN, 1.0 }, { 2.0, 0.0 } };
        static const struct pt col[] = { { 0.0, 0.0 }, { 1.0, 0.0 }, { 2.0, 0.0 } };
        expect(!curve_simplify_open(nullptr, 3, 0.1, &out));
        expect(!curve_simplify_open(bad, 3, 0.1, &out));
        expect(!curve_simplify_open(col, 3, -0.1, &out));
        expect(!curve_simplify_closed(bad, 3, 0.1, true, &out));
        expect(!curve_simplify_closed(col, 3, 0.1, true, &out));
        expect(!curve_simplify_closed(col, 2, 0.1, true, &out));
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case curve_tests[] = {
    test_case(curve_bulge),
    test_case(curve_quad_and_cubic),
    test_case(curve_catmull_rom),
    test_case(curve_ellipse),
    test_case(curve_splitters),
    test_case(curve_non_finite_noop),
    test_case(curve_simplify),
    test_fuzz_case(curve_fuzz),
};
