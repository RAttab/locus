/* curve_test.c
   Rémi Attab (remi.attab@gmail.com), 04 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct pt2 curve_eval_quad(
        struct pt2 p0, struct pt2 p1, struct pt2 p2, double t)
{
    double u = 1.0 - t;
    return make_pt2(
            u * u * p0.x + 2.0 * u * t * p1.x + t * t * p2.x,
            u * u * p0.y + 2.0 * u * t * p1.y + t * t * p2.y);
}

static struct pt2 curve_eval_cubic(
        struct pt2 p0, struct pt2 c1, struct pt2 c2, struct pt2 p3, double t)
{
    double u = 1.0 - t;
    double u2 = u * u;
    double t2 = t * t;
    return make_pt2(
            u2 * u * p0.x + 3.0 * u2 * t * c1.x + 3.0 * u * t2 * c2.x + t2 * t * p3.x,
            u2 * u * p0.y + 3.0 * u2 * t * c1.y + 3.0 * u * t2 * c2.y + t2 * t * p3.y);
}

static double curve_dist_point_seg(struct pt2 p, struct pt2 a, struct pt2 b)
{
    struct pt2 ab = pt2_sub(b, a);
    double len2 = pt2_len2(ab);
    if (len2 <= 0.0) return pt2_dist(p, a);

    double t = pt2_dot(pt2_sub(p, a), ab) / len2;
    t = locus_bound(t, 0.0, 1.0);
    return pt2_dist(p, pt2_lerp(a, b, t));
}

static double curve_dist_point_polyline(
        struct pt2 p, struct pt2 start, const struct pt2 *pts, size_t len)
{
    if (!len) return pt2_dist(p, start);
    double best = curve_dist_point_seg(p, start, pts[0]);
    for (size_t i = 1; i < len; ++i) {
        double d = curve_dist_point_seg(p, pts[i - 1], pts[i]);
        if (d < best) best = d;
    }
    return best;
}

static double curve_ring_signed_area(const struct pt2 *pts, size_t len)
{
    double sum = 0.0;
    for (size_t i = 0; i < len; ++i) {
        struct pt2 a = pts[i];
        struct pt2 b = pts[(i + 1) % len];
        sum += pt2_cross(a, b);
    }
    return 0.5 * sum;
}

static void curve_check_last(
        struct test_loc loc, const pt2_arr *out, struct pt2 exp)
{
    test_scope_push(loc, "len=%zu", out->len);
    const struct pt2 *last = arr_last(out);
    if (expect_not_null(last))
        expect(pt2_eq(*last, exp));
    test_scope_pop();
}

static void curve_check_all_finite(
        struct test_loc loc, const struct pt2 *pts, size_t len)
{
    test_scope_push(loc, "len=%zu", len);
    for (size_t i = 0; i < len; ++i)
        expect_f(pt2_finite(pts[i]), "non-finite vertex at %zu", i);
    test_scope_pop();
}

static void curve_check_bulge_case(
        struct test_loc loc,
        struct pt2 p0, struct pt2 p1, double bulge, double tol,
        bool expect_arc)
{
    test_scope_push(loc, "bulge=%g tol=%g", bulge, tol);
    locus_cleanup(arr_cleanup) pt2_arr out = {0};
    curve_bulge_to(&out, p0, p1, bulge, tol);

    if (!expect_f(out.len >= 1U, "expected at least 1 vertex")) goto out;
    curve_check_all_finite(test_loc_here(), out.v, out.len);
    curve_check_last(test_loc_here(), &out, p1);

    if (!expect_arc) {
        expect_eq(out.len, 1U);
        goto out;
    }

    expect(!pt2_eq(out.v[0], p0));
    expect_le(out.len, 1024U);

    double dx = p1.x - p0.x;
    double dy = p1.y - p0.y;
    double len = hypot(dx, dy);
    struct pt2 n_left = make_pt2(dy / len, -dx / len);
    struct pt2 mid = make_pt2(0.5 * (p0.x + p1.x), 0.5 * (p0.y + p1.y));
    double dc = (len * 0.25) * (1.0 / bulge - bulge);
    double r = (len * 0.25) * (1.0 / fabs(bulge) + fabs(bulge));
    struct pt2 center = pt2_sub(mid, pt2_scale(n_left, dc));
    double eff_tol = tol <= 0.0 ? geom_default_tol : tol;

    // Every vertex must sit on the exact arc circle (C, R).
    double r_eps = locus_max(1e-7, r * 1e-9);
    for (size_t i = 0; i < out.len; ++i)
        expect_near_f(pt2_dist(out.v[i], center), r, r_eps, "vertex %zu", i);

    // Every chord sagitta must stay <= eff_tol when N was not clamped at 1024.
    if (out.len < 1024U) {
        struct pt2 prev = p0;
        for (size_t i = 0; i < out.len; ++i) {
            double chord = pt2_dist(prev, out.v[i]);
            double sag = r - sqrt(locus_max(0.0, r * r - 0.25 * chord * chord));
            expect_le_f(sag, eff_tol + 1e-9, "chord %zu sagitta=%g", i, sag);
            prev = out.v[i];
        }
    }

  out:
    test_scope_pop();
}

static void curve_check_quad_case(
        struct test_loc loc,
        struct pt2 p0, struct pt2 p1, struct pt2 p2, double tol)
{
    test_scope_push(loc, "tol=%g", tol);
    locus_cleanup(arr_cleanup) pt2_arr out = {0};
    curve_quad_to(&out, p0, p1, p2, tol);

    if (!expect_ge(out.len, 1U)) goto out;
    expect_le(out.len, (1U << curve_max_depth));
    curve_check_all_finite(test_loc_here(), out.v, out.len);
    curve_check_last(test_loc_here(), &out, p2);

    double eff_tol = tol <= 0.0 ? geom_default_tol : tol;
    if (out.len < (1U << curve_max_depth)) {
        for (size_t i = 1; i <= 200; ++i) {
            struct pt2 q = curve_eval_quad(p0, p1, p2, (double) i / 200.0);
            double d = curve_dist_point_polyline(q, p0, out.v, out.len);
            expect_le_f(d, eff_tol + 1e-9, "sample %zu dist=%g", i, d);
        }
    }

  out:
    test_scope_pop();
}

static void curve_check_cubic_case(
        struct test_loc loc,
        struct pt2 p0, struct pt2 c1, struct pt2 c2, struct pt2 p3, double tol)
{
    test_scope_push(loc, "tol=%g", tol);
    locus_cleanup(arr_cleanup) pt2_arr out = {0};
    curve_cubic_to(&out, p0, c1, c2, p3, tol);

    if (!expect_ge(out.len, 1U)) goto out;
    expect_le(out.len, (1U << curve_max_depth));
    curve_check_all_finite(test_loc_here(), out.v, out.len);
    curve_check_last(test_loc_here(), &out, p3);

    double eff_tol = tol <= 0.0 ? geom_default_tol : tol;
    if (out.len < (1U << curve_max_depth)) {
        // Wang bound max(||3*c1-2*p0-p3||, ||3*c2-p0-2*p3||) <= 16*tol bounds
        // max curve-to-chord distance by 1/4 * 16 * tol = 4 * tol.
        for (size_t i = 1; i <= 200; ++i) {
            struct pt2 q = curve_eval_cubic(p0, c1, c2, p3, (double) i / 200.0);
            double d = curve_dist_point_polyline(q, p0, out.v, out.len);
            expect_le_f(d, 4.0 * eff_tol + 1e-9, "sample %zu dist=%g", i, d);
        }
    }

  out:
    test_scope_pop();
}

static void curve_check_ellipse_case(
        struct test_loc loc,
        struct pt2 center, double rx, double ry, double angle, double tol,
        size_t exp_n_exact)
{
    test_scope_push(loc, "rx=%g ry=%g angle=%g tol=%g", rx, ry, angle, tol);
    locus_cleanup(arr_cleanup) pt2_arr out = {0};
    curve_ellipse(&out, center, rx, ry, angle, tol);

    if (!expect_ge(out.len, curve_ellipse_min)) goto out;
    expect_le(out.len, curve_ellipse_max);
    if (exp_n_exact) expect_eq(out.len, exp_n_exact);
    curve_check_all_finite(test_loc_here(), out.v, out.len);

    // Must be CW in Y-down (positive signed area).
    expect_gt(curve_ring_signed_area(out.v, out.len), 0.0);

    // Every vertex must lie on the rotated ellipse perimeter.
    double ca = cos(angle);
    double sa = sin(angle);
    for (size_t i = 0; i < out.len; ++i) {
        double dx = out.v[i].x - center.x;
        double dy = out.v[i].y - center.y;
        double lx = dx * ca + dy * sa;
        double ly = -dx * sa + dy * ca;
        double norm_r2 = (lx * lx) / (rx * rx) + (ly * ly) / (ry * ry);
        expect_near_f(norm_r2, 1.0, 1e-11, "vertex %zu", i);
    }

    // Sagitta error check when not clamped to curve_ellipse_max.
    double eff_tol = tol <= 0.0 ? geom_default_tol : tol;
    if (out.len < curve_ellipse_max) {
        double r_max = locus_max(rx, ry);
        double sag = r_max * (1.0 - cos(M_PI / (double) out.len));
        expect_le(sag, eff_tol + 1e-12);
    }

  out:
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// bulge
// -----------------------------------------------------------------------------

static void t_curve_bulge(void)
{
    struct pt2 p0 = make_pt2(0.0, 0.0);
    struct pt2 p1 = make_pt2(100.0, 0.0);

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
        locus_cleanup(arr_cleanup) pt2_arr pos = {0};
        locus_cleanup(arr_cleanup) pt2_arr neg = {0};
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
        locus_cleanup(arr_cleanup) pt2_arr flat = {0};
        curve_quad_to(&flat, make_pt2(0.0, 0.0), make_pt2(50.0, 0.0),
                make_pt2(100.0, 0.0), 0.25);
        expect_eq(flat.len, 1U);
        expect(pt2_eq(flat.v[0], make_pt2(100.0, 0.0)));
    }

    curve_check_quad_case(test_loc_here(),
            make_pt2(10.0, 20.0), make_pt2(80.0, -90.0), make_pt2(210.0, 40.0), 0.25);
    curve_check_quad_case(test_loc_here(),
            make_pt2(10.0, 20.0), make_pt2(80.0, -90.0), make_pt2(210.0, 40.0), 0.0);
    curve_check_quad_case(test_loc_here(),
            make_pt2(0.0, 0.0), make_pt2(100.0, 300.0), make_pt2(200.0, 0.0), 0.05);

    // Depth clamp cap at 1024 segments.
    curve_check_quad_case(test_loc_here(),
            make_pt2(0.0, 0.0), make_pt2(500.0, 5000.0), make_pt2(1000.0, 0.0), 1e-6);

    // curve_quad_from_midpoint: B(0.5) must equal dragged midpoint exactly.
    {
        struct pt2 p0 = make_pt2(15.0, 42.0);
        struct pt2 mid = make_pt2(95.0, -33.5);
        struct pt2 p2 = make_pt2(210.0, 88.0);
        struct pt2 p1 = curve_quad_from_midpoint(p0, mid, p2);
        struct pt2 eval = curve_eval_quad(p0, p1, p2, 0.5);
        expect_near(eval.x, mid.x, 1e-12);
        expect_near(eval.y, mid.y, 1e-12);
    }

    // Cubic: flat (uniform 1/3, 2/3), symmetric arch, S-curve, & depth clamp.
    {
        locus_cleanup(arr_cleanup) pt2_arr flat = {0};
        curve_cubic_to(&flat,
                make_pt2(0.0, 0.0), make_pt2(30.0, 0.0),
                make_pt2(60.0, 0.0), make_pt2(90.0, 0.0), 0.25);
        expect_eq(flat.len, 1U);
        expect(pt2_eq(flat.v[0], make_pt2(90.0, 0.0)));
    }

    // S-curve where B(0.5) == chord midpoint (100, 0); Wang bound must still subdivide.
    {
        locus_cleanup(arr_cleanup) pt2_arr scurve = {0};
        curve_cubic_to(&scurve,
                make_pt2(0.0, 0.0), make_pt2(50.0, -120.0),
                make_pt2(150.0, 120.0), make_pt2(200.0, 0.0), 0.25);
        expect_gt(scurve.len, 8U);
    }

    curve_check_cubic_case(test_loc_here(),
            make_pt2(0.0, 0.0), make_pt2(50.0, -120.0),
            make_pt2(150.0, 120.0), make_pt2(200.0, 0.0), 0.25);
    curve_check_cubic_case(test_loc_here(),
            make_pt2(-40.0, 20.0), make_pt2(40.0, -160.0),
            make_pt2(160.0, -160.0), make_pt2(240.0, 30.0), 0.0);
    curve_check_cubic_case(test_loc_here(),
            make_pt2(0.0, 0.0), make_pt2(200.0, 4000.0),
            make_pt2(800.0, -4000.0), make_pt2(1000.0, 0.0), 1e-6);
}


// -----------------------------------------------------------------------------
// catmull_rom
// -----------------------------------------------------------------------------

static bool curve_contains_pt(const pt2_arr *out, struct pt2 target, double eps)
{
    for (size_t i = 0; i < out->len; ++i)
        if (pt2_dist(out->v[i], target) <= eps) return true;
    return false;
}

static void t_curve_catmull_rom(void)
{
    // Empty / null / len == 1 / len == 2 & tail deduplication.
    {
        locus_cleanup(arr_cleanup) pt2_arr out = {0};
        curve_catmull_rom(&out, nullptr, 3, false, 0.25);
        expect_eq(out.len, 0U);

        struct pt2 single = make_pt2(5.0, 6.0);
        curve_catmull_rom(&out, &single, 0, false, 0.25);
        expect_eq(out.len, 0U);

        curve_catmull_rom(&out, &single, 1, false, 0.25);
        expect_eq(out.len, 1U);
        expect(pt2_eq(out.v[0], single));

        // Second call with same starting point deduplicates against tail.
        struct pt2 pair[2] = { make_pt2(5.0, 6.0), make_pt2(25.0, 16.0) };
        curve_catmull_rom(&out, pair, 2, false, 0.25);
        expect_eq(out.len, 2U);
        expect(pt2_eq(out.v[0], pair[0]));
        expect(pt2_eq(out.v[1], pair[1]));

        // Closed len == 2 omits trailing duplicate of pair[0].
        arr_clear(&out);
        curve_catmull_rom(&out, pair, 2, true, 0.25);
        expect_eq(out.len, 2U);
        expect(pt2_eq(out.v[0], pair[0]));
        expect(pt2_eq(out.v[1], pair[1]));
    }

    // Open chain: passes through all knots and matches tangent smoothness.
    {
        static const struct pt2 pts[] = {
            { 0.0, 0.0 },
            { 60.0, -40.0 },
            { 140.0, -20.0 },
            { 210.0, 50.0 },
        };
        locus_cleanup(arr_cleanup) pt2_arr out = {0};
        curve_catmull_rom(&out, pts, array_len(pts), false, 0.1);
        require(out.len > 4);
        curve_check_all_finite(test_loc_here(), out.v, out.len);
        expect(pt2_eq(out.v[0], pts[0]));
        curve_check_last(test_loc_here(), &out, pts[3]);

        for (size_t i = 0; i < array_len(pts); ++i)
            expect_f(curve_contains_pt(&out, pts[i], 1e-12), "missing knot %zu", i);
    }

    // Uneven spacing loop-freedom: centripetal alpha=0.5 stays x-monotonic.
    {
        static const struct pt2 uneven[] = {
            { 0.0, 100.0 },
            { 160.0, 0.0 },
            { 168.0, 0.0 },
            { 328.0, 100.0 },
        };
        locus_cleanup(arr_cleanup) pt2_arr out = {0};
        curve_catmull_rom(&out, uneven, array_len(uneven), false, 0.05);
        require(out.len > 4);
        for (size_t i = 1; i < out.len; ++i)
            expect_ge_f(out.v[i].x, out.v[i - 1].x - 1e-12, "loop back at %zu", i);
    }

    // Tangent smoothness across an interior knot with uneven spacing.
    {
        static const struct pt2 pts[] = {
            { 0.0, 50.0 },
            { 80.0, 0.0 },
            { 110.0, 10.0 },
            { 220.0, 80.0 },
        };
        locus_cleanup(arr_cleanup) pt2_arr out = {0};
        curve_catmull_rom(&out, pts, array_len(pts), false, 1e-3);
        size_t k_idx = SIZE_MAX;
        for (size_t i = 1; i + 1 < out.len; ++i) {
            if (pt2_eq(out.v[i], pts[1])) { k_idx = i; break; }
        }
        require_f(k_idx != SIZE_MAX, "interior knot pts[1] not found");
        struct pt2 t_in = pt2_norm(pt2_sub(out.v[k_idx], out.v[k_idx - 1]));
        struct pt2 t_out = pt2_norm(pt2_sub(out.v[k_idx + 1], out.v[k_idx]));
        expect_gt(pt2_dot(t_in, t_out), 0.999);
    }

    // Closed loop: passes through all knots and omits trailing duplicate of pts[0].
    {
        static const struct pt2 loop[] = {
            { 100.0, 50.0 },
            { 250.0, 60.0 },
            { 270.0, 200.0 },
            { 120.0, 220.0 },
            { 70.0, 130.0 },
        };
        locus_cleanup(arr_cleanup) pt2_arr out = {0};
        curve_catmull_rom(&out, loop, array_len(loop), true, 0.25);
        require(out.len > array_len(loop));
        curve_check_all_finite(test_loc_here(), out.v, out.len);
        expect(pt2_eq(out.v[0], loop[0]));
        const struct pt2 *last = arr_last(&out);
        require_not_null(last);
        expect(!pt2_eq(*last, loop[0]));
        expect_gt(curve_ring_signed_area(out.v, out.len), 0.0);

        for (size_t i = 0; i < array_len(loop); ++i)
            expect_f(curve_contains_pt(&out, loop[i], 1e-12), "missing loop knot %zu", i);
    }

    // Duplicate consecutive points stay finite and clean.
    {
        static const struct pt2 dupes[] = {
            { 10.0, 10.0 },
            { 10.0, 10.0 },
            { 60.0, 40.0 },
            { 60.0, 40.0 },
            { 110.0, 10.0 },
        };
        locus_cleanup(arr_cleanup) pt2_arr out = {0};
        curve_catmull_rom(&out, dupes, array_len(dupes), false, 0.25);
        require(out.len >= 3);
        curve_check_all_finite(test_loc_here(), out.v, out.len);
        expect(pt2_eq(out.v[0], dupes[0]));
        curve_check_last(test_loc_here(), &out, dupes[4]);
    }
}


// -----------------------------------------------------------------------------
// ellipse
// -----------------------------------------------------------------------------

static void t_curve_ellipse(void)
{
    // Min clamp (N == 8), normal eccentric rotated, & max clamp (N == 512).
    curve_check_ellipse_case(
            test_loc_here(), make_pt2(0.0, 0.0), 4.0, 3.0, 0.0, 10.0, curve_ellipse_min);
    curve_check_ellipse_case(
            test_loc_here(), make_pt2(120.0, 80.0), 100.0, 40.0, 0.55, 0.25, 0);
    curve_check_ellipse_case(
            test_loc_here(), make_pt2(-30.0, 50.0), 50.0, 120.0, -0.8, 0.0, 0);
    curve_check_ellipse_case(
            test_loc_here(), make_pt2(0.0, 0.0), 1000.0, 500.0, 0.3, 1e-6, curve_ellipse_max);

    // Invalid inputs must be clean no-ops.
    locus_cleanup(arr_cleanup) pt2_arr out = {0};
    curve_ellipse(&out, make_pt2(0.0, 0.0), 0.0, 10.0, 0.0, 0.25);
    curve_ellipse(&out, make_pt2(0.0, 0.0), 10.0, -5.0, 0.0, 0.25);
    curve_ellipse(&out, make_pt2(NAN, 0.0), 10.0, 10.0, 0.0, 0.25);
    curve_ellipse(&out, make_pt2(0.0, 0.0), 10.0, 10.0, INFINITY, 0.25);
    curve_ellipse(&out, make_pt2(0.0, 0.0), 10.0, 10.0, 0.0, NAN);
    expect_eq(out.len, 0U);
}


// -----------------------------------------------------------------------------
// splitters & invalid inputs
// -----------------------------------------------------------------------------

static void curve_check_split_equiv(
        struct test_loc loc,
        struct pt2 start, const pt2_arr *whole, const pt2_arr *halves, double max_dist)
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
        struct pt2 p0 = make_pt2(20.0, 30.0);
        struct pt2 p1 = make_pt2(180.0, 90.0);
        static constexpr double bulges[] = { 0.45, -0.75, 2.0, 0.0 };

        for (size_t bi = 0; bi < array_len(bulges); ++bi) {
            double b = bulges[bi];
            locus_cleanup(arr_cleanup) pt2_arr whole = {0};
            curve_bulge_to(&whole, p0, p1, b, 0.1);

            for (size_t ti = 0; ti < array_len(ts); ++ti) {
                double t = ts[ti];
                struct pt2 mid = {0};
                double ba = 0.0;
                double bb = 0.0;
                curve_bulge_split(p0, p1, b, t, &mid, &ba, &bb);

                locus_cleanup(arr_cleanup) pt2_arr halves = {0};
                curve_bulge_to(&halves, p0, mid, ba, 0.1);
                curve_bulge_to(&halves, mid, p1, bb, 0.1);
                curve_check_split_equiv(test_loc_here(), p0, &whole, &halves, 0.1);
            }
        }

        // Clamped t <= 0, t >= 1, and nullptr output pointers.
        struct pt2 mid = {0};
        double ba = 0.0;
        double bb = 0.0;
        curve_bulge_split(p0, p1, 0.6, -0.5, &mid, &ba, &bb);
        expect(pt2_eq(mid, p0));
        expect_near(ba, 0.0, 0.0);
        expect_near(bb, 0.6, 1e-12);

        curve_bulge_split(p0, p1, 0.6, 1.5, &mid, &ba, &bb);
        expect(pt2_eq(mid, p1));
        expect_near(ba, 0.6, 1e-12);
        expect_near(bb, 0.0, 0.0);

        curve_bulge_split(p0, p1, 0.6, 0.5, nullptr, nullptr, nullptr);
    }

    // Quadratic splitter.
    {
        struct pt2 p0 = make_pt2(10.0, 20.0);
        struct pt2 p1 = make_pt2(90.0, -140.0);
        struct pt2 p2 = make_pt2(230.0, 60.0);
        locus_cleanup(arr_cleanup) pt2_arr whole = {0};
        curve_quad_to(&whole, p0, p1, p2, 0.1);

        for (size_t ti = 0; ti < array_len(ts); ++ti) {
            double t = ts[ti];
            struct pt2 a1, mid, b1;
            curve_quad_split(p0, p1, p2, t, &a1, &mid, &b1);

            struct pt2 eval_mid = curve_eval_quad(p0, p1, p2, t);
            expect_near(mid.x, eval_mid.x, 1e-11);
            expect_near(mid.y, eval_mid.y, 1e-11);

            struct pt2 eval_l = curve_eval_quad(p0, a1, mid, 0.4);
            struct pt2 orig_l = curve_eval_quad(p0, p1, p2, 0.4 * t);
            expect_near(eval_l.x, orig_l.x, 1e-11);
            expect_near(eval_l.y, orig_l.y, 1e-11);

            struct pt2 eval_r = curve_eval_quad(mid, b1, p2, 0.6);
            struct pt2 orig_r = curve_eval_quad(p0, p1, p2, t + 0.6 * (1.0 - t));
            expect_near(eval_r.x, orig_r.x, 1e-11);
            expect_near(eval_r.y, orig_r.y, 1e-11);

            locus_cleanup(arr_cleanup) pt2_arr halves = {0};
            curve_quad_to(&halves, p0, a1, mid, 0.1);
            curve_quad_to(&halves, mid, b1, p2, 0.1);
            curve_check_split_equiv(test_loc_here(), p0, &whole, &halves, 0.1);
        }

        struct pt2 a1, mid, b1;
        curve_quad_split(p0, p1, p2, -1.0, &a1, &mid, &b1);
        expect(pt2_eq(mid, p0));
        curve_quad_split(p0, p1, p2, 2.0, &a1, &mid, &b1);
        expect(pt2_eq(mid, p2));
        curve_quad_split(p0, p1, p2, 0.5, nullptr, nullptr, nullptr);
    }

    // Cubic splitter.
    {
        struct pt2 p0 = make_pt2(0.0, 10.0);
        struct pt2 c1 = make_pt2(60.0, -150.0);
        struct pt2 c2 = make_pt2(170.0, 180.0);
        struct pt2 p3 = make_pt2(250.0, -20.0);
        locus_cleanup(arr_cleanup) pt2_arr whole = {0};
        curve_cubic_to(&whole, p0, c1, c2, p3, 0.1);

        for (size_t ti = 0; ti < array_len(ts); ++ti) {
            double t = ts[ti];
            struct pt2 a1, a2, mid, b1, b2;
            curve_cubic_split(p0, c1, c2, p3, t, &a1, &a2, &mid, &b1, &b2);

            struct pt2 eval_mid = curve_eval_cubic(p0, c1, c2, p3, t);
            expect_near(mid.x, eval_mid.x, 1e-11);
            expect_near(mid.y, eval_mid.y, 1e-11);

            struct pt2 eval_l = curve_eval_cubic(p0, a1, a2, mid, 0.35);
            struct pt2 orig_l = curve_eval_cubic(p0, c1, c2, p3, 0.35 * t);
            expect_near(eval_l.x, orig_l.x, 1e-11);
            expect_near(eval_l.y, orig_l.y, 1e-11);

            struct pt2 eval_r = curve_eval_cubic(mid, b1, b2, p3, 0.7);
            struct pt2 orig_r = curve_eval_cubic(p0, c1, c2, p3, t + 0.7 * (1.0 - t));
            expect_near(eval_r.x, orig_r.x, 1e-11);
            expect_near(eval_r.y, orig_r.y, 1e-11);

            locus_cleanup(arr_cleanup) pt2_arr halves = {0};
            curve_cubic_to(&halves, p0, a1, a2, mid, 0.1);
            curve_cubic_to(&halves, mid, b1, b2, p3, 0.1);
            curve_check_split_equiv(test_loc_here(), p0, &whole, &halves, 0.4);
        }

        struct pt2 a1, a2, mid, b1, b2;
        curve_cubic_split(p0, c1, c2, p3, 0.0, &a1, &a2, &mid, &b1, &b2);
        expect(pt2_eq(mid, p0));
        curve_cubic_split(p0, c1, c2, p3, 1.0, &a1, &a2, &mid, &b1, &b2);
        expect(pt2_eq(mid, p3));
        curve_cubic_split(p0, c1, c2, p3, 0.5, nullptr, nullptr, nullptr, nullptr, nullptr);
    }
}

static void t_curve_non_finite_noop(void)
{
    struct pt2 ok = make_pt2(10.0, 20.0);
    struct pt2 bad_nan = make_pt2(NAN, 0.0);
    struct pt2 bad_inf = make_pt2(0.0, INFINITY);
    struct pt2 sentinel = make_pt2(42.0, 43.0);

    locus_cleanup(arr_cleanup) pt2_arr out = {0};
    arr_push(&out, sentinel);

    curve_bulge_to(&out, bad_nan, ok, 0.5, 0.25);
    curve_bulge_to(&out, ok, bad_inf, 0.5, 0.25);
    curve_bulge_to(&out, ok, make_pt2(50.0, 20.0), NAN, 0.25);
    curve_bulge_to(&out, ok, make_pt2(50.0, 20.0), 0.5, INFINITY);

    curve_quad_to(&out, bad_nan, ok, ok, 0.25);
    curve_quad_to(&out, ok, bad_inf, ok, 0.25);
    curve_quad_to(&out, ok, ok, bad_nan, 0.25);
    curve_quad_to(&out, ok, ok, ok, NAN);

    curve_cubic_to(&out, bad_nan, ok, ok, ok, 0.25);
    curve_cubic_to(&out, ok, bad_inf, ok, ok, 0.25);
    curve_cubic_to(&out, ok, ok, bad_nan, ok, 0.25);
    curve_cubic_to(&out, ok, ok, ok, bad_inf, 0.25);
    curve_cubic_to(&out, ok, ok, ok, ok, -INFINITY);

    struct pt2 cr_bad[] = { ok, make_pt2(30.0, 40.0), bad_nan };
    curve_catmull_rom(&out, cr_bad, array_len(cr_bad), false, 0.25);
    curve_catmull_rom(&out, cr_bad, 2, true, NAN);

    // Null output pointers must not crash.
    curve_bulge_to(nullptr, ok, make_pt2(20.0, 20.0), 0.5, 0.25);
    curve_quad_to(nullptr, ok, ok, ok, 0.25);
    curve_cubic_to(nullptr, ok, ok, ok, ok, 0.25);
    curve_ellipse(nullptr, ok, 10.0, 10.0, 0.0, 0.25);

    struct pt2 mid = sentinel;
    double ba = 7.0;
    double bb = 8.0;
    curve_bulge_split(bad_nan, ok, 0.5, 0.5, &mid, &ba, &bb);
    curve_quad_split(ok, bad_inf, ok, 0.5, nullptr, &mid, nullptr);
    curve_cubic_split(ok, ok, ok, ok, NAN, nullptr, nullptr, &mid, nullptr, nullptr);
    expect(pt2_eq(mid, sentinel));
    expect_near(ba, 7.0, 0.0);
    expect_near(bb, 8.0, 0.0);

    expect_eq(out.len, 1U);
    expect(pt2_eq(out.v[0], sentinel));
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

static struct pt2 curve_fuzz_pt(struct test_fuzz *fz, bool allow_bad)
{
    if (allow_bad && test_fuzz_chance(fz, 1, 32)) {
        static constexpr double bad[] = { NAN, INFINITY, -INFINITY };
        return make_pt2(
                bad[test_fuzz_index(fz, array_len(bad))],
                test_fuzz_f64(fz, -1000.0, 1000.0));
    }
    if (test_fuzz_chance(fz, 1, 16)) {
        static constexpr double scale[] = { 0.0, 1e-6, -1e-6, 1e6, -1e6 };
        return make_pt2(
                scale[test_fuzz_index(fz, array_len(scale))],
                scale[test_fuzz_index(fz, array_len(scale))]);
    }
    return make_pt2(
            test_fuzz_f64(fz, -2000.0, 2000.0),
            test_fuzz_f64(fz, -2000.0, 2000.0));
}

static double curve_fuzz_tol(struct test_fuzz *fz)
{
    uint64_t kind = test_fuzz_range(fz, 0, 7);
    if (kind == 0) return 0.0;
    if (kind == 1) return -1.0;
    if (kind == 2) return 1e-4;
    if (kind == 3) return NAN;
    return test_fuzz_f64(fz, 0.05, 10.0);
}

static void curve_fuzz_bulge(struct test_fuzz *fz, pt2_arr *out)
{
    struct pt2 p0 = curve_fuzz_pt(fz, true);
    struct pt2 p1 = curve_fuzz_pt(fz, true);
    double bulge = test_fuzz_chance(fz, 1, 16)
        ? (test_fuzz_bool(fz) ? 1e9 : -1e9)
        : test_fuzz_f64(fz, -5.0, 5.0);
    double tol = curve_fuzz_tol(fz);
    double t = test_fuzz_f64(fz, -0.25, 1.25);

    arr_clear(out);
    curve_bulge_to(out, p0, p1, bulge, tol);
    curve_check_all_finite(test_loc_here(), out->v, out->len);

    if (pt2_finite(p0) && pt2_finite(p1) && isfinite(bulge) && isfinite(tol)) {
        expect_ge(out->len, 1U);
        expect_le(out->len, 1024U);
        if (out->len) curve_check_last(test_loc_here(), out, p1);

        struct pt2 mid = {0};
        double ba = 0.0;
        double bb = 0.0;
        curve_bulge_split(p0, p1, bulge, t, &mid, &ba, &bb);
        expect(pt2_finite(mid));
        expect(isfinite(ba));
        expect(isfinite(bb));

        arr_clear(out);
        curve_bulge_to(out, p0, mid, ba, tol);
        curve_bulge_to(out, mid, p1, bb, tol);
        curve_check_all_finite(test_loc_here(), out->v, out->len);
        if (out->len) curve_check_last(test_loc_here(), out, p1);
    }
}

static void curve_fuzz_quad(struct test_fuzz *fz, pt2_arr *out)
{
    struct pt2 p0 = curve_fuzz_pt(fz, true);
    struct pt2 p1 = curve_fuzz_pt(fz, true);
    struct pt2 p2 = curve_fuzz_pt(fz, true);
    double tol = curve_fuzz_tol(fz);
    double t = test_fuzz_f64(fz, -0.25, 1.25);

    arr_clear(out);
    curve_quad_to(out, p0, p1, p2, tol);
    curve_check_all_finite(test_loc_here(), out->v, out->len);

    if (pt2_finite(p0) && pt2_finite(p1) && pt2_finite(p2) && isfinite(tol)) {
        expect_ge(out->len, 1U);
        expect_le(out->len, (1U << curve_max_depth));
        if (out->len) curve_check_last(test_loc_here(), out, p2);

        struct pt2 a1, mid, b1;
        curve_quad_split(p0, p1, p2, t, &a1, &mid, &b1);
        expect(pt2_finite(a1) && pt2_finite(mid) && pt2_finite(b1));
    }
}

static void curve_fuzz_cubic(struct test_fuzz *fz, pt2_arr *out)
{
    struct pt2 p0 = curve_fuzz_pt(fz, true);
    struct pt2 c1 = curve_fuzz_pt(fz, true);
    struct pt2 c2 = curve_fuzz_pt(fz, true);
    struct pt2 p3 = curve_fuzz_pt(fz, true);
    double tol = curve_fuzz_tol(fz);
    double t = test_fuzz_f64(fz, -0.25, 1.25);

    arr_clear(out);
    curve_cubic_to(out, p0, c1, c2, p3, tol);
    curve_check_all_finite(test_loc_here(), out->v, out->len);

    if (pt2_finite(p0) && pt2_finite(c1) && pt2_finite(c2) &&
        pt2_finite(p3) && isfinite(tol))
    {
        expect_ge(out->len, 1U);
        expect_le(out->len, (1U << curve_max_depth));
        if (out->len) curve_check_last(test_loc_here(), out, p3);

        struct pt2 a1, a2, mid, b1, b2;
        curve_cubic_split(p0, c1, c2, p3, t, &a1, &a2, &mid, &b1, &b2);
        expect(pt2_finite(a1) && pt2_finite(a2) && pt2_finite(mid) &&
               pt2_finite(b1) && pt2_finite(b2));
    }
}

static void curve_fuzz_catmull(struct test_fuzz *fz, pt2_arr *out)
{
    struct pt2 pts[16] = {0};
    size_t len = test_fuzz_len(fz, 0, array_len(pts));
    bool all_finite = true;
    for (size_t i = 0; i < len; ++i) {
        pts[i] = curve_fuzz_pt(fz, true);
        if (!pt2_finite(pts[i])) all_finite = false;
    }

    bool closed = test_fuzz_bool(fz);
    double tol = curve_fuzz_tol(fz);

    arr_clear(out);
    curve_catmull_rom(out, pts, len, closed, tol);
    curve_check_all_finite(test_loc_here(), out->v, out->len);

    if (len > 0 && all_finite && isfinite(tol))
        expect_ge(out->len, 1U);
    else
        expect_eq(out->len, 0U);
}

static void curve_fuzz_ellipse(struct test_fuzz *fz, pt2_arr *out)
{
    struct pt2 center = curve_fuzz_pt(fz, true);
    double rx = test_fuzz_f64(fz, -50.0, 2000.0);
    double ry = test_fuzz_f64(fz, -50.0, 2000.0);
    double angle = test_fuzz_f64(fz, -10.0, 10.0);
    double tol = curve_fuzz_tol(fz);

    arr_clear(out);
    curve_ellipse(out, center, rx, ry, angle, tol);
    curve_check_all_finite(test_loc_here(), out->v, out->len);

    if (pt2_finite(center) && f64_is_pos(rx) && f64_is_pos(ry) &&
        isfinite(angle) && isfinite(tol))
    {
        expect_ge(out->len, curve_ellipse_min);
        expect_le(out->len, curve_ellipse_max);
        expect_gt(curve_ring_signed_area(out->v, out->len), 0.0);
    }
    else {
        expect_eq(out->len, 0U);
    }
}

static void t_curve_fuzz(void)
{
    locus_cleanup(arr_cleanup) pt2_arr out = {0};
    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(256);

    while (test_fuzz_next(&fz)) {
        switch (test_fuzz_range(&fz, 0, 4))
        {
        case 0: { curve_fuzz_bulge(&fz, &out); break; }
        case 1: { curve_fuzz_quad(&fz, &out); break; }
        case 2: { curve_fuzz_cubic(&fz, &out); break; }
        case 3: { curve_fuzz_catmull(&fz, &out); break; }
        default: { curve_fuzz_ellipse(&fz, &out); break; }
        }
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
    test_fuzz_case(curve_fuzz),
};
