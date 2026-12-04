/* types_test.c
   Rémi Attab (remi.attab@gmail.com), 04 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void types_check_pt2_near(
        struct test_loc loc, struct pt2 got, struct pt2 exp, double eps)
{
    test_scope_push(loc, "got=(%g,%g) exp=(%g,%g)", got.x, got.y, exp.x, exp.y);
    expect_near(got.x, exp.x, eps);
    expect_near(got.y, exp.y, eps);
    test_scope_pop();
}

static void types_check_rect2_near(
        struct test_loc loc, struct rect2 got, struct rect2 exp, double eps)
{
    test_scope_push(loc, "got=(%g,%g,%g,%g) exp=(%g,%g,%g,%g)",
            got.x0, got.y0, got.x1, got.y1, exp.x0, exp.y0, exp.x1, exp.y1);
    expect_near(got.x0, exp.x0, eps);
    expect_near(got.y0, exp.y0, eps);
    expect_near(got.x1, exp.x1, eps);
    expect_near(got.y1, exp.y1, eps);
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// pt2
// -----------------------------------------------------------------------------

static void t_types_pt2_basics(void)
{
    expect_near(geom_default_tol, 0.25, 0.0);

    struct pt2 nil = pt2_nil();
    expect(pt2_is_nil(nil));
    expect(pt2_finite(nil));
    expect(pt2_eq(nil, make_pt2(0.0, 0.0)));
    expect(pt2_eq(nil, make_pt2(-0.0, 0.0)));

    struct pt2 a = make_pt2(3.0, -4.0);
    struct pt2 b = make_pt2(-1.5, 2.5);
    expect(!pt2_is_nil(a));
    expect(!pt2_is_nil(make_pt2(0.0, 1.0)));
    expect(!pt2_is_nil(make_pt2(1.0, 0.0)));
    expect(pt2_finite(a));
    expect(!pt2_eq(a, b));
    expect(pt2_eq(a, make_pt2(3.0, -4.0)));

    expect(!pt2_finite(make_pt2(NAN, 0.0)));
    expect(!pt2_finite(make_pt2(0.0, NAN)));
    expect(!pt2_finite(make_pt2(INFINITY, 0.0)));
    expect(!pt2_finite(make_pt2(0.0, -INFINITY)));
    expect(!pt2_eq(make_pt2(NAN, 0.0), make_pt2(NAN, 0.0)));
}

static void t_types_pt2_arith(void)
{
    struct pt2 a = make_pt2(3.0, -4.0);
    struct pt2 b = make_pt2(-2.0, 8.0);

    types_check_pt2_near(test_loc_here(), pt2_add(a, b), make_pt2(1.0, 4.0), 1e-12);
    types_check_pt2_near(test_loc_here(), pt2_sub(a, b), make_pt2(5.0, -12.0), 1e-12);
    types_check_pt2_near(test_loc_here(), pt2_scale(a, -2.5), make_pt2(-7.5, 10.0), 1e-12);

    types_check_pt2_near(test_loc_here(), pt2_lerp(a, b, 0.0), a, 1e-12);
    types_check_pt2_near(test_loc_here(), pt2_lerp(a, b, 1.0), b, 1e-12);
    types_check_pt2_near(test_loc_here(), pt2_lerp(a, b, 0.5), make_pt2(0.5, 2.0), 1e-12);
    types_check_pt2_near(test_loc_here(), pt2_lerp(a, b, 0.25), make_pt2(1.75, -1.0), 1e-12);
    types_check_pt2_near(test_loc_here(), pt2_lerp(a, b, 2.0), make_pt2(-7.0, 20.0), 1e-12);
}

static void t_types_pt2_metric_and_orient(void)
{
    struct pt2 a = make_pt2(3.0, 4.0);
    struct pt2 b = make_pt2(-4.0, 3.0);

    expect_near(pt2_dot(a, b), 0.0, 1e-12);
    expect_near(pt2_dot(a, a), 25.0, 1e-12);
    expect_near(pt2_cross(a, b), 25.0, 1e-12);
    expect_near(pt2_cross(b, a), -25.0, 1e-12);

    expect_near(pt2_len2(a), 25.0, 1e-12);
    expect_near(pt2_len(a), 5.0, 1e-12);
    expect_near(pt2_dist2(a, b), 50.0, 1e-12);
    expect_near(pt2_dist(a, b), sqrt(50.0), 1e-12);

    types_check_pt2_near(test_loc_here(), pt2_norm(a), make_pt2(0.6, 0.8), 1e-12);
    expect(pt2_is_nil(pt2_norm(pt2_nil())));
    expect(pt2_is_nil(pt2_norm(make_pt2(NAN, 1.0))));
    expect(pt2_is_nil(pt2_norm(make_pt2(INFINITY, 1.0))));
    expect(pt2_is_nil(pt2_norm(make_pt2(1.5e308, 1.5e308))));

    // Y-down normals: (1, 0) moving right -> left normal points up (0, -1).
    struct pt2 right = make_pt2(3.0, 0.0);
    types_check_pt2_near(
            test_loc_here(), pt2_perp_left(right), make_pt2(0.0, -3.0), 1e-12);
    types_check_pt2_near(
            test_loc_here(), pt2_perp_right(right), make_pt2(0.0, 3.0), 1e-12);
    expect_near(pt2_dot(a, pt2_perp_left(a)), 0.0, 1e-12);
    expect_near(pt2_dot(a, pt2_perp_right(a)), 0.0, 1e-12);

    // Y-down orient: > 0 CW right turn, < 0 CCW left turn, 0 collinear.
    struct pt2 p0 = make_pt2(0.0, 0.0);
    struct pt2 p1 = make_pt2(10.0, 0.0);
    expect_gt(pt2_orient(p0, p1, make_pt2(10.0, 10.0)), 0.0);
    expect_lt(pt2_orient(p0, p1, make_pt2(10.0, -10.0)), 0.0);
    expect_near(pt2_orient(p0, p1, make_pt2(25.0, 0.0)), 0.0, 1e-12);
}


// -----------------------------------------------------------------------------
// rect2
// -----------------------------------------------------------------------------

static void t_types_rect2_basics(void)
{
    struct rect2 nil = rect2_nil();
    expect(rect2_is_nil(nil));
    expect(rect2_finite(nil));
    expect(rect2_empty(nil));
    expect_near(rect2_w(nil), 0.0, 0.0);
    expect_near(rect2_h(nil), 0.0, 0.0);

    struct rect2 r = make_rect2(10.0, 20.0, 50.0, 80.0);
    expect(!rect2_is_nil(r));
    expect(rect2_finite(r));
    expect(!rect2_empty(r));
    expect_near(rect2_w(r), 40.0, 1e-12);
    expect_near(rect2_h(r), 60.0, 1e-12);

    expect(rect2_empty(make_rect2(10.0, 20.0, 10.0, 80.0)));
    expect(rect2_empty(make_rect2(10.0, 20.0, 50.0, 20.0)));
    expect(rect2_empty(make_rect2(50.0, 20.0, 10.0, 80.0)));
    expect(rect2_empty(make_rect2(10.0, 80.0, 50.0, 20.0)));

    struct rect2 bad = make_rect2(0.0, 0.0, NAN, 10.0);
    expect(!rect2_finite(bad));
    expect(rect2_empty(bad));
    expect(!rect2_finite(make_rect2(0.0, 0.0, 10.0, INFINITY)));
}

static void t_types_rect2_queries_and_build(void)
{
    struct rect2 r = make_rect2(10.0, 20.0, 30.0, 50.0);

    expect(rect2_contains(r, make_pt2(10.0, 20.0)));
    expect(rect2_contains(r, make_pt2(30.0, 50.0)));
    expect(rect2_contains(r, make_pt2(20.0, 35.0)));
    expect(!rect2_contains(r, make_pt2(9.99, 35.0)));
    expect(!rect2_contains(r, make_pt2(30.01, 35.0)));
    expect(!rect2_contains(r, make_pt2(20.0, 19.99)));
    expect(!rect2_contains(r, make_pt2(20.0, 50.01)));
    expect(!rect2_contains(r, make_pt2(NAN, 35.0)));

    expect(rect2_intersects(r, make_rect2(25.0, 45.0, 60.0, 90.0)));
    expect(rect2_intersects(r, make_rect2(30.0, 20.0, 40.0, 50.0)));
    expect(rect2_intersects(r, make_rect2(30.0, 50.0, 40.0, 60.0)));
    expect(!rect2_intersects(r, make_rect2(30.1, 20.0, 40.0, 50.0)));
    expect(!rect2_intersects(r, make_rect2(10.0, 50.1, 30.0, 60.0)));
    expect(!rect2_intersects(r, make_rect2(0.0, 20.0, 9.9, 50.0)));
    expect(!rect2_intersects(r, make_rect2(10.0, 0.0, 30.0, 19.9)));

    types_check_rect2_near(
            test_loc_here(),
            rect2_expand(r, make_pt2(5.0, 60.0)),
            make_rect2(5.0, 20.0, 30.0, 60.0), 1e-12);
    types_check_rect2_near(
            test_loc_here(),
            rect2_union(r, make_rect2(-5.0, 25.0, 40.0, 30.0)),
            make_rect2(-5.0, 20.0, 40.0, 50.0), 1e-12);

    // rect2_from_pts: empty, nullptr, all non-finite, and mixed finite/non-finite.
    expect(rect2_is_nil(rect2_from_pts(nullptr, 0)));
    expect(rect2_is_nil(rect2_from_pts(nullptr, 4)));

    const struct pt2 bad_pts[] = {
        make_pt2(NAN, 1.0),
        make_pt2(2.0, INFINITY),
    };
    expect(rect2_is_nil(rect2_from_pts(bad_pts, array_len(bad_pts))));

    const struct pt2 pts[] = {
        make_pt2(NAN, 999.0),
        make_pt2(12.0, -4.0),
        make_pt2(-3.0, 8.0),
        make_pt2(INFINITY, 0.0),
        make_pt2(5.0, 22.0),
    };
    types_check_rect2_near(
            test_loc_here(),
            rect2_from_pts(pts, array_len(pts)),
            make_rect2(-3.0, -4.0, 12.0, 22.0), 1e-12);
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case types_tests[] = {
    test_case(types_pt2_basics),
    test_case(types_pt2_arith),
    test_case(types_pt2_metric_and_orient),
    test_case(types_rect2_basics),
    test_case(types_rect2_queries_and_build),
};
