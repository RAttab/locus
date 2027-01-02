/* types_test.c
   Rémi Attab (remi.attab@gmail.com), 04 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void types_check_pt_near(
        struct test_loc loc, struct pt got, struct pt exp, double eps)
{
    test_scope_push(loc, "got=(%g,%g) exp=(%g,%g)", got.x, got.y, exp.x, exp.y);
    expect_near(got.x, exp.x, eps);
    expect_near(got.y, exp.y, eps);
    test_scope_pop();
}

static void types_check_bbox_near(
        struct test_loc loc, struct bbox got, struct bbox exp, double eps)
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
// pt
// -----------------------------------------------------------------------------

static void t_types_pt_basics(void)
{
    expect_near(geom_default_tol, 0.25, 0.0);

    struct pt nil = pt_nil();
    expect(pt_is_nil(nil));
    expect(pt_finite(nil));
    expect(pt_eq(nil, make_pt(0.0, 0.0)));
    expect(pt_eq(nil, make_pt(-0.0, 0.0)));

    struct pt a = make_pt(3.0, -4.0);
    struct pt b = make_pt(-1.5, 2.5);
    expect(!pt_is_nil(a));
    expect(!pt_is_nil(make_pt(0.0, 1.0)));
    expect(!pt_is_nil(make_pt(1.0, 0.0)));
    expect(pt_finite(a));
    expect(!pt_eq(a, b));
    expect(pt_eq(a, make_pt(3.0, -4.0)));

    expect(!pt_finite(make_pt(NAN, 0.0)));
    expect(!pt_finite(make_pt(0.0, NAN)));
    expect(!pt_finite(make_pt(INFINITY, 0.0)));
    expect(!pt_finite(make_pt(0.0, -INFINITY)));
    expect(!pt_eq(make_pt(NAN, 0.0), make_pt(NAN, 0.0)));
}

static void t_types_pt_arith(void)
{
    struct pt a = make_pt(3.0, -4.0);
    struct pt b = make_pt(-2.0, 8.0);

    types_check_pt_near(test_loc_here(), pt_add(a, b), make_pt(1.0, 4.0), 1e-12);
    types_check_pt_near(test_loc_here(), pt_sub(a, b), make_pt(5.0, -12.0), 1e-12);
    types_check_pt_near(test_loc_here(), pt_scale(a, -2.5), make_pt(-7.5, 10.0), 1e-12);

    types_check_pt_near(test_loc_here(), pt_lerp(a, b, 0.0), a, 1e-12);
    types_check_pt_near(test_loc_here(), pt_lerp(a, b, 1.0), b, 1e-12);
    types_check_pt_near(test_loc_here(), pt_lerp(a, b, 0.5), make_pt(0.5, 2.0), 1e-12);
    types_check_pt_near(test_loc_here(), pt_lerp(a, b, 0.25), make_pt(1.75, -1.0), 1e-12);
    types_check_pt_near(test_loc_here(), pt_lerp(a, b, 2.0), make_pt(-7.0, 20.0), 1e-12);

    // Overflow-safe fallback when (b - a) exceeds DBL_MAX.
    struct pt lo = make_pt(-1e308, 1e308);
    struct pt hi = make_pt(1e308, -1e308);
    struct pt l0 = pt_lerp(lo, hi, 0.0);
    struct pt l25 = pt_lerp(lo, hi, 0.25);
    struct pt l50 = pt_lerp(lo, hi, 0.5);
    struct pt l100 = pt_lerp(lo, hi, 1.0);
    expect(pt_finite(l0) && pt_finite(l25) && pt_finite(l50) && pt_finite(l100));
    expect(pt_eq(l0, lo));
    expect(pt_eq(l50, pt_nil()));
    expect(pt_eq(l100, hi));
    types_check_pt_near(test_loc_here(), l25, make_pt(-0.5e308, 0.5e308), 1e294);
}

static void t_types_pt_metric_and_orient(void)
{
    struct pt a = make_pt(3.0, 4.0);
    struct pt b = make_pt(-4.0, 3.0);

    expect_near(pt_dot(a, b), 0.0, 1e-12);
    expect_near(pt_dot(a, a), 25.0, 1e-12);
    expect_near(pt_cross(a, b), 25.0, 1e-12);
    expect_near(pt_cross(b, a), -25.0, 1e-12);

    expect_near(pt_len2(a), 25.0, 1e-12);
    expect_near(pt_len(a), 5.0, 1e-12);
    expect_near(pt_dist2(a, b), 50.0, 1e-12);
    expect_near(pt_dist(a, b), sqrt(50.0), 1e-12);

    types_check_pt_near(test_loc_here(), pt_norm(a), make_pt(0.6, 0.8), 1e-12);
    expect(pt_is_nil(pt_norm(pt_nil())));
    expect(pt_is_nil(pt_norm(make_pt(NAN, 1.0))));
    expect(pt_is_nil(pt_norm(make_pt(INFINITY, 1.0))));
    expect(pt_is_nil(pt_norm(make_pt(1.5e308, 1.5e308))));

    // Y-down normals: (1, 0) moving right -> left normal points up (0, -1).
    struct pt right = make_pt(3.0, 0.0);
    types_check_pt_near(
            test_loc_here(), pt_perp_left(right), make_pt(0.0, -3.0), 1e-12);
    types_check_pt_near(
            test_loc_here(), pt_perp_right(right), make_pt(0.0, 3.0), 1e-12);
    expect_near(pt_dot(a, pt_perp_left(a)), 0.0, 1e-12);
    expect_near(pt_dot(a, pt_perp_right(a)), 0.0, 1e-12);

    // Y-down orient: > 0 CW right turn, < 0 CCW left turn, 0 collinear.
    struct pt p0 = make_pt(0.0, 0.0);
    struct pt p1 = make_pt(10.0, 0.0);
    expect_gt(pt_orient(p0, p1, make_pt(10.0, 10.0)), 0.0);
    expect_lt(pt_orient(p0, p1, make_pt(10.0, -10.0)), 0.0);
    expect_near(pt_orient(p0, p1, make_pt(25.0, 0.0)), 0.0, 1e-12);
}

static void t_types_pt_rot(void)
{
    struct pt p = make_pt(3.0, -4.0);

    // Zero angle and cardinal 90/180/270-deg CW rotations in Y-down space.
    types_check_pt_near(test_loc_here(), pt_rot(pt_nil(), 0.0, 1.0), pt_nil(), 1e-12);
    types_check_pt_near(test_loc_here(), pt_rot(p, 1.0, 0.0), p, 1e-12);
    types_check_pt_near(test_loc_here(), pt_rot(p, 0.0, 1.0), pt_perp_right(p), 1e-12);
    types_check_pt_near(test_loc_here(), pt_rot(p, -1.0, 0.0), make_pt(-3.0, 4.0), 1e-12);
    types_check_pt_near(test_loc_here(), pt_rot(p, 0.0, -1.0), pt_perp_left(p), 1e-12);

    // Arbitrary angle matches pt_polar() and preserves vector length.
    double a = 0.7;
    double ca = cos(a);
    double sa = sin(a);
    struct pt r = pt_rot(p, ca, sa);
    types_check_pt_near(
            test_loc_here(), r, pt_polar(pt_nil(), pt_len(p), atan2(p.y, p.x) + a), 1e-12);
    expect_near(pt_len(r), pt_len(p), 1e-12);

    // Pivot rotation: zero-offset, zero-angle, cardinal, negative, and arbitrary angle.
    struct pt origin = make_pt(-10.0, 5.0);
    types_check_pt_near(test_loc_here(), pt_rot_around(origin, origin, ca, sa), origin, 1e-12);
    types_check_pt_near(
            test_loc_here(), pt_rot_around(p, pt_nil(), ca, sa), pt_rot(p, ca, sa), 1e-12);
    types_check_pt_near(test_loc_here(), pt_rot_around(p, origin, 1.0, 0.0), p, 1e-12);
    types_check_pt_near(
            test_loc_here(),
            pt_rot_around(make_pt(-6.0, 5.0), origin, 0.0, 1.0),
            make_pt(-10.0, 9.0), 1e-12);

    struct pt around = pt_rot_around(make_pt(-6.0, 5.0), origin, ca, sa);
    types_check_pt_near(test_loc_here(), around, pt_polar(origin, 4.0, a), 1e-12);
    expect_near(pt_dist(around, origin), 4.0, 1e-12);

    // Non-finite inputs propagate non-finite outputs without crashing.
    expect(!pt_finite(pt_rot(make_pt(NAN, 1.0), 1.0, 0.0)));
    expect(!pt_finite(pt_rot(p, INFINITY, 0.0)));
    expect(!pt_finite(pt_rot_around(p, make_pt(0.0, -INFINITY), 1.0, 0.0)));
}


// -----------------------------------------------------------------------------
// bbox
// -----------------------------------------------------------------------------

static void t_types_bbox_basics(void)
{
    struct bbox nil = bbox_nil();
    expect(bbox_is_nil(nil));
    expect(bbox_finite(nil));
    expect(bbox_empty(nil));
    expect_near(bbox_w(nil), 0.0, 0.0);
    expect_near(bbox_h(nil), 0.0, 0.0);
    types_check_pt_near(test_loc_here(), bbox_center(nil), pt_nil(), 0.0);
    types_check_pt_near(test_loc_here(), bbox_half(nil), pt_nil(), 0.0);

    struct bbox r = make_bbox(10.0, 20.0, 50.0, 80.0);
    expect(!bbox_is_nil(r));
    expect(bbox_finite(r));
    expect(!bbox_empty(r));
    expect_near(bbox_w(r), 40.0, 1e-12);
    expect_near(bbox_h(r), 60.0, 1e-12);
    types_check_pt_near(test_loc_here(), bbox_center(r), make_pt(30.0, 50.0), 1e-12);
    types_check_pt_near(test_loc_here(), bbox_half(r), make_pt(20.0, 30.0), 1e-12);

    struct bbox neg = make_bbox(-12.0, -20.0, 4.0, -6.0);
    types_check_pt_near(test_loc_here(), bbox_center(neg), make_pt(-4.0, -13.0), 1e-12);
    types_check_pt_near(test_loc_here(), bbox_half(neg), make_pt(8.0, 7.0), 1e-12);

    struct bbox dot = bbox_from_pt(make_pt(7.5, -2.5));
    types_check_pt_near(test_loc_here(), bbox_center(dot), make_pt(7.5, -2.5), 1e-12);
    types_check_pt_near(test_loc_here(), bbox_half(dot), pt_nil(), 1e-12);

    struct bbox inv = make_bbox(50.0, 80.0, 10.0, 20.0);
    types_check_pt_near(test_loc_here(), bbox_center(inv), make_pt(30.0, 50.0), 1e-12);
    types_check_pt_near(test_loc_here(), bbox_half(inv), make_pt(-20.0, -30.0), 1e-12);

    struct bbox wide = make_bbox(-1e308, -1e308, 1e308, 1e308);
    expect(bbox_finite(wide));
    expect(!bbox_empty(wide));
    expect(pt_finite(bbox_center(wide)));
    types_check_pt_near(test_loc_here(), bbox_center(wide), pt_nil(), 0.0);
    expect(pt_finite(bbox_half(wide)));
    types_check_pt_near(test_loc_here(), bbox_half(wide), make_pt(1e308, 1e308), 0.0);

    expect(bbox_empty(make_bbox(10.0, 20.0, 10.0, 80.0)));
    expect(bbox_empty(make_bbox(10.0, 20.0, 50.0, 20.0)));
    expect(bbox_empty(make_bbox(50.0, 20.0, 10.0, 80.0)));
    expect(bbox_empty(make_bbox(10.0, 80.0, 50.0, 20.0)));

    struct bbox bad = make_bbox(0.0, 0.0, NAN, 10.0);
    expect(!bbox_finite(bad));
    expect(bbox_empty(bad));
    expect(!bbox_finite(make_bbox(0.0, 0.0, 10.0, INFINITY)));
    expect(!pt_finite(bbox_center(bad)));
    expect(!pt_finite(bbox_half(bad)));
    expect(!pt_finite(bbox_center(make_bbox(0.0, 0.0, 10.0, INFINITY))));
    expect(!pt_finite(bbox_half(make_bbox(0.0, 0.0, 10.0, INFINITY))));
}

static void t_types_bbox_queries_and_build(void)
{
    struct bbox r = make_bbox(10.0, 20.0, 30.0, 50.0);

    expect(bbox_contains(r, make_pt(10.0, 20.0)));
    expect(bbox_contains(r, make_pt(30.0, 50.0)));
    expect(bbox_contains(r, make_pt(20.0, 35.0)));
    expect(!bbox_contains(r, make_pt(9.99, 35.0)));
    expect(!bbox_contains(r, make_pt(30.01, 35.0)));
    expect(!bbox_contains(r, make_pt(20.0, 19.99)));
    expect(!bbox_contains(r, make_pt(20.0, 50.01)));
    expect(!bbox_contains(r, make_pt(NAN, 35.0)));

    expect(bbox_intersects(r, make_bbox(25.0, 45.0, 60.0, 90.0)));
    expect(bbox_intersects(r, make_bbox(30.0, 20.0, 40.0, 50.0)));
    expect(bbox_intersects(r, make_bbox(30.0, 50.0, 40.0, 60.0)));
    expect(!bbox_intersects(r, make_bbox(30.1, 20.0, 40.0, 50.0)));
    expect(!bbox_intersects(r, make_bbox(10.0, 50.1, 30.0, 60.0)));
    expect(!bbox_intersects(r, make_bbox(0.0, 20.0, 9.9, 50.0)));
    expect(!bbox_intersects(r, make_bbox(10.0, 0.0, 30.0, 19.9)));

    types_check_bbox_near(
            test_loc_here(),
            bbox_expand(r, make_pt(5.0, 60.0)),
            make_bbox(5.0, 20.0, 30.0, 60.0), 1e-12);
    types_check_bbox_near(
            test_loc_here(),
            bbox_union(r, make_bbox(-5.0, 25.0, 40.0, 30.0)),
            make_bbox(-5.0, 20.0, 40.0, 50.0), 1e-12);

    // bbox_from_pts: empty, nullptr, all non-finite, and mixed finite/non-finite.
    expect(bbox_is_nil(bbox_from_pts(nullptr, 0)));
    expect(bbox_is_nil(bbox_from_pts(nullptr, 4)));

    const struct pt bad_pts[] = {
        make_pt(NAN, 1.0),
        make_pt(2.0, INFINITY),
    };
    expect(bbox_is_nil(bbox_from_pts(bad_pts, array_len(bad_pts))));

    const struct pt pts[] = {
        make_pt(NAN, 999.0),
        make_pt(12.0, -4.0),
        make_pt(-3.0, 8.0),
        make_pt(INFINITY, 0.0),
        make_pt(5.0, 22.0),
    };
    types_check_bbox_near(
            test_loc_here(),
            bbox_from_pts(pts, array_len(pts)),
            make_bbox(-3.0, -4.0, 12.0, 22.0), 1e-12);

    // bbox_valid, bbox_perim, bbox_contains_bbox, bbox_pad, bbox_shift, bbox_dist2.
    expect(bbox_valid(make_bbox(1.0, 2.0, 1.0, 2.0)));
    expect(bbox_valid(make_bbox(1.0, 2.0, 5.0, 2.0)));
    expect(!bbox_valid(make_bbox(5.0, 2.0, 1.0, 6.0)));
    expect(!bbox_valid(make_bbox(1.0, 6.0, 5.0, 2.0)));
    expect(!bbox_valid(make_bbox(NAN, 0.0, 1.0, 1.0)));

    expect_near(bbox_perim(r), 100.0, 1e-12);
    expect_near(bbox_perim(make_bbox(3.0, 4.0, 3.0, 4.0)), 0.0, 1e-12);

    expect(bbox_contains_bbox(r, r));
    expect(bbox_contains_bbox(r, make_bbox(12.0, 22.0, 28.0, 48.0)));
    expect(!bbox_contains_bbox(r, make_bbox(9.9, 22.0, 28.0, 48.0)));
    expect(!bbox_contains_bbox(r, make_bbox(12.0, 22.0, 30.1, 48.0)));

    types_check_bbox_near(
            test_loc_here(), bbox_pad(r, 2.5), make_bbox(7.5, 17.5, 32.5, 52.5), 1e-12);
    types_check_bbox_near(
            test_loc_here(), bbox_shift(r, -5.0, 10.0), make_bbox(5.0, 30.0, 25.0, 60.0), 1e-12);

    expect_near(bbox_dist2(r, make_pt(20.0, 35.0)), 0.0, 0.0);
    expect_near(bbox_dist2(r, make_pt(10.0, 20.0)), 0.0, 0.0);
    expect_near(bbox_dist2(r, make_pt(7.0, 35.0)), 9.0, 1e-12);
    expect_near(bbox_dist2(r, make_pt(34.0, 53.0)), 25.0, 1e-12);
    expect_near(bbox_dist(r, make_pt(34.0, 53.0)), 5.0, 1e-12);

    // NaN propagation per axis in bbox_delta, bbox_dist2, and bbox_dist.
    struct pt dx_nan = bbox_delta(r, make_pt(NAN, 35.0));
    expect(isnan(dx_nan.x));
    expect_near(dx_nan.y, 0.0, 0.0);
    expect(isnan(bbox_dist2(r, make_pt(NAN, 35.0))));
    expect(isnan(bbox_dist(r, make_pt(NAN, 35.0))));

    struct pt dy_nan = bbox_delta(r, make_pt(20.0, NAN));
    expect_near(dy_nan.x, 0.0, 0.0);
    expect(isnan(dy_nan.y));
    expect(isnan(bbox_dist2(r, make_pt(20.0, NAN))));
    expect(isnan(bbox_dist(r, make_pt(20.0, NAN))));

    const struct bbox nan_boxes[] = {
        make_bbox(NAN, 20.0, 30.0, 50.0),
        make_bbox(10.0, 20.0, NAN, 50.0),
        make_bbox(10.0, NAN, 30.0, 50.0),
        make_bbox(10.0, 20.0, 30.0, NAN),
    };
    for (size_t i = 0; i < array_len(nan_boxes); ++i) {
        struct pt d = bbox_delta(nan_boxes[i], make_pt(20.0, 35.0));
        if (i < 2) {
            expect(isnan(d.x));
            expect_near(d.y, 0.0, 0.0);
        }
        else {
            expect_near(d.x, 0.0, 0.0);
            expect(isnan(d.y));
        }
        expect(isnan(bbox_dist2(nan_boxes[i], make_pt(20.0, 35.0))));
        expect(isnan(bbox_dist(nan_boxes[i], make_pt(20.0, 35.0))));
    }
}

static void t_types_segs_intersect(void)
{
    // Proper crossing in interiors
    struct pt a = make_pt(0.0, 0.0), b = make_pt(10.0, 10.0);
    struct pt c = make_pt(0.0, 10.0), d = make_pt(10.0, 0.0);
    expect(geom_segs_strict_cross(a, b, c, d));
    expect(geom_segs_intersect(a, b, c, d));
    expect(geom_segs_strict_cross(b, a, d, c));
    expect(geom_segs_intersect(b, a, d, c));

    // Shared endpoints (angled and collinear) -> intersect true, strict_cross false
    struct pt p0 = make_pt(0.0, 0.0), p1 = make_pt(10.0, 0.0), p2 = make_pt(10.0, 10.0);
    expect(!geom_segs_strict_cross(p0, p1, p1, p2));
    expect(geom_segs_intersect(p0, p1, p1, p2));
    expect(!geom_segs_strict_cross(p0, p1, p0, p2));
    expect(geom_segs_intersect(p0, p1, p0, p2));

    // T-junction (endpoint on interior of other segment) -> intersect true, strict_cross false
    struct pt t0 = make_pt(5.0, 0.0), t1 = make_pt(5.0, 8.0);
    expect(!geom_segs_strict_cross(p0, p1, t0, t1));
    expect(geom_segs_intersect(p0, p1, t0, t1));
    expect(!geom_segs_strict_cross(t0, t1, p0, p1));
    expect(geom_segs_intersect(t0, t1, p0, p1));

    // Collinear overlap (partial, contained, identical) -> intersect true, strict_cross false
    expect(!geom_segs_strict_cross(make_pt(0.0, 0.0), make_pt(10.0, 0.0),
                                   make_pt(4.0, 0.0), make_pt(14.0, 0.0)));
    expect(geom_segs_intersect(make_pt(0.0, 0.0), make_pt(10.0, 0.0),
                               make_pt(4.0, 0.0), make_pt(14.0, 0.0)));
    expect(!geom_segs_strict_cross(make_pt(0.0, 0.0), make_pt(10.0, 0.0),
                                   make_pt(2.0, 0.0), make_pt(8.0, 0.0)));
    expect(geom_segs_intersect(make_pt(0.0, 0.0), make_pt(10.0, 0.0),
                               make_pt(2.0, 0.0), make_pt(8.0, 0.0)));
    expect(!geom_segs_strict_cross(p0, p1, p0, p1));
    expect(geom_segs_intersect(p0, p1, p0, p1));

    // Collinear disjoint -> both false
    expect(!geom_segs_strict_cross(make_pt(0.0, 0.0), make_pt(4.0, 0.0),
                                   make_pt(5.0, 0.0), make_pt(9.0, 0.0)));
    expect(!geom_segs_intersect(make_pt(0.0, 0.0), make_pt(4.0, 0.0),
                                make_pt(5.0, 0.0), make_pt(9.0, 0.0)));

    // Parallel disjoint and skew disjoint (with overlapping bounding boxes) -> both false
    expect(!geom_segs_strict_cross(make_pt(0.0, 0.0), make_pt(10.0, 0.0),
                                   make_pt(0.0, 2.0), make_pt(10.0, 2.0)));
    expect(!geom_segs_intersect(make_pt(0.0, 0.0), make_pt(10.0, 0.0),
                                make_pt(0.0, 2.0), make_pt(10.0, 2.0)));
    expect(!geom_segs_strict_cross(make_pt(0.0, 0.0), make_pt(10.0, 10.0),
                                   make_pt(6.0, 0.0), make_pt(10.0, 4.0)));
    expect(!geom_segs_intersect(make_pt(0.0, 0.0), make_pt(10.0, 10.0),
                                make_pt(6.0, 0.0), make_pt(10.0, 4.0)));

    // Degenerate point-segment on vs off another segment
    expect(!geom_segs_strict_cross(t0, t0, p0, p1));
    expect(geom_segs_intersect(t0, t0, p0, p1));
    expect(!geom_segs_strict_cross(make_pt(5.0, 1.0), make_pt(5.0, 1.0), p0, p1));
    expect(!geom_segs_intersect(make_pt(5.0, 1.0), make_pt(5.0, 1.0), p0, p1));

    // Non-finite inputs always return false
    static constexpr double bad[] = { NAN, INFINITY, -INFINITY };
    for (size_t i = 0; i < array_len(bad); ++i) {
        struct pt bp = make_pt(bad[i], 0.0);
        expect(!geom_segs_strict_cross(bp, b, c, d));
        expect(!geom_segs_strict_cross(a, bp, c, d));
        expect(!geom_segs_strict_cross(a, b, bp, d));
        expect(!geom_segs_strict_cross(a, b, c, bp));
        expect(!geom_segs_intersect(bp, b, c, d));
        expect(!geom_segs_intersect(a, bp, c, d));
        expect(!geom_segs_intersect(a, b, bp, d));
        expect(!geom_segs_intersect(a, b, c, bp));
    }

    // Extreme scale boundaries (1e-200 underflow and 1e200 overflow)
    static constexpr double scales[] = { 1e-200, 1e200 };
    for (size_t i = 0; i < array_len(scales); ++i) {
        double s = scales[i];
        struct pt sa = make_pt(-s, -s), sb = make_pt(s, s);
        struct pt sc = make_pt(-s, s),  sd = make_pt(s, -s);
        expect(geom_segs_strict_cross(sa, sb, sc, sd));
        expect(geom_segs_intersect(sa, sb, sc, sd));

        // Skew disjoint with overlapping bbox
        expect(!geom_segs_strict_cross(make_pt(0.0, 0.0), make_pt(s, s),
                                       make_pt(0.6 * s, 0.0), make_pt(s, 0.4 * s)));
        expect(!geom_segs_intersect(make_pt(0.0, 0.0), make_pt(s, s),
                                    make_pt(0.6 * s, 0.0), make_pt(s, 0.4 * s)));

        // Collinear overlap & T-junction
        expect(!geom_segs_strict_cross(make_pt(0.0, 0.0), make_pt(s, 0.0),
                                       make_pt(0.5 * s, 0.0), make_pt(0.5 * s, s)));
        expect(geom_segs_intersect(make_pt(0.0, 0.0), make_pt(s, 0.0),
                                   make_pt(0.5 * s, 0.0), make_pt(0.5 * s, s)));
        expect(geom_segs_intersect(make_pt(0.0, 0.0), make_pt(s, 0.0),
                                   make_pt(0.4 * s, 0.0), make_pt(1.4 * s, 0.0)));
    }

    // Near-DBL_MAX disjoint segments: uniform scaling in geom_scaled_diff() must not
    // distort orientation into a false intersection.
    struct pt ha = make_pt(0.0, 0.0), hb = make_pt(1.5e307, 1.5e307);
    struct pt hc = make_pt(0.9e307, 1.2e307), hd = make_pt(0.8e307, 1.7e307);
    expect(!geom_segs_strict_cross(ha, hb, hc, hd));
    expect(!geom_segs_intersect(ha, hb, hc, hd));
}


static void t_types_pt_seg_dist2(void)
{
    expect_eq(geom_pt_seg_dist2(pt_nil(), make_pt(-1e308, 0.0), make_pt(1e308, 0.0)), 0.0);
    expect_eq(geom_pt_seg_dist2(make_pt(-1e308, 0.0), make_pt(-1e308, 0.0), make_pt(1e308, 0.0)), 0.0);
    expect_eq(geom_pt_seg_dist2(make_pt(1e308, 0.0), make_pt(-1e308, 0.0), make_pt(1e308, 0.0)), 0.0);
    expect_near(geom_pt_seg_dist2(make_pt(3.0, 4.0), make_pt(0.0, 0.0), make_pt(10.0, 0.0)), 16.0, 1e-12);
    expect(isnan(geom_pt_seg_dist2(make_pt(NAN, 0.0), make_pt(0.0, 0.0), make_pt(1.0, 0.0))));
}

static void t_types_transform_pose(void)
{
    // Identity transform leaves pos and angle exact.
    struct pt pos = make_pt(12.5, -7.25);
    double angle = 0.75;
    expect(geom_transform_pose(make_pt(100.0, 200.0), 0.0, 1.0, &pos, &angle));
    expect(pt_eq(pos, make_pt(12.5, -7.25)));
    expect_near(angle, 0.75, 0.0);

    // Pure scale around pivot.
    pos = make_pt(15.0, 20.0);
    angle = 0.5;
    expect(geom_transform_pose(make_pt(10.0, 10.0), 0.0, 2.5, &pos, &angle));
    types_check_pt_near(test_loc_here(), pos, make_pt(22.5, 35.0), 1e-12);
    expect_near(angle, 0.5, 1e-12);

    // Pure 90 deg CW rotation in Y-down space around non-zero pivot.
    pos = make_pt(14.0, 10.0);
    angle = 0.25;
    expect(geom_transform_pose(make_pt(10.0, 10.0), 0.5 * M_PI, 1.0, &pos, &angle));
    types_check_pt_near(test_loc_here(), pos, make_pt(10.0, 14.0), 1e-12);
    expect_near(angle, 0.25 + 0.5 * M_PI, 1e-12);

    // Combined rotation and scaling around pivot + pivot == pos.
    pos = make_pt(10.0, 10.0);
    angle = -0.3;
    expect(geom_transform_pose(pos, 1.2, 3.0, &pos, &angle));
    types_check_pt_near(test_loc_here(), pos, make_pt(10.0, 10.0), 1e-12);
    expect_near(angle, 0.9, 1e-12);

    pos = make_pt(13.0, 14.0);
    angle = 0.2;
    struct pt pivot = make_pt(10.0, 10.0);
    double d_angle = 0.4;
    double scale = 1.5;
    expect(geom_transform_pose(pivot, d_angle, scale, &pos, &angle));
    struct pt exp_pos = pt_madd(pivot, pt_rot(make_pt(3.0, 4.0), cos(d_angle), sin(d_angle)), scale);
    types_check_pt_near(test_loc_here(), pos, exp_pos, 1e-12);
    expect_near(angle, 0.6, 1e-12);

    // Invalid / non-finite inputs fail without modifying io_pos or io_angle.
    struct pt saved_pos = make_pt(3.0, 4.0);
    double saved_angle = 1.0;
    pos = saved_pos;
    angle = saved_angle;
    expect(!geom_transform_pose(pivot, 0.0, 1.0, nullptr, &angle));
    expect(!geom_transform_pose(pivot, 0.0, 1.0, &pos, nullptr));
    expect(!geom_transform_pose(make_pt(NAN, 0.0), 0.0, 1.0, &pos, &angle));
    expect(!geom_transform_pose(pivot, NAN, 1.0, &pos, &angle));
    expect(!geom_transform_pose(pivot, INFINITY, 1.0, &pos, &angle));
    expect(!geom_transform_pose(pivot, 0.0, 0.0, &pos, &angle));
    expect(!geom_transform_pose(pivot, 0.0, -2.0, &pos, &angle));
    expect(!geom_transform_pose(pivot, 0.0, NAN, &pos, &angle));
    expect(!geom_transform_pose(pivot, 0.0, INFINITY, &pos, &angle));
    expect(pt_eq(pos, saved_pos));
    expect_near(angle, saved_angle, 0.0);

    struct pt bad_pos = make_pt(INFINITY, 0.0);
    double bad_angle = NAN;
    expect(!geom_transform_pose(pivot, 0.0, 1.0, &bad_pos, &angle));
    expect(!geom_transform_pose(pivot, 0.0, 1.0, &pos, &bad_angle));

    // Overflow in relative vector, scaled position, or angle rejects cleanly.
    pos = make_pt(1e308, 0.0);
    angle = 0.5;
    expect(!geom_transform_pose(make_pt(-1e308, 0.0), 0.0, 2.0, &pos, &angle));
    expect(pt_eq(pos, make_pt(1e308, 0.0)));
    expect_near(angle, 0.5, 0.0);

    pos = make_pt(1e308, 0.0);
    angle = 0.5;
    expect(!geom_transform_pose(pt_nil(), 0.0, 2.0, &pos, &angle));
    expect(pt_eq(pos, make_pt(1e308, 0.0)));
    expect_near(angle, 0.5, 0.0);

    pos = make_pt(1.0, 0.0);
    angle = DBL_MAX;
    expect(!geom_transform_pose(pt_nil(), DBL_MAX, 1.0, &pos, &angle));
    expect(pt_eq(pos, make_pt(1.0, 0.0)));
    expect_near(angle, DBL_MAX, 0.0);
}

static void t_types_clip_seg_bbox(void)
{
    struct bbox bb = make_bbox(10.0, 20.0, 30.0, 40.0);
    double t0 = -1.0, t1 = -1.0;

    // Completely inside -> [0, 1].
    expect(geom_clip_seg_bbox(make_pt(12.0, 22.0), make_pt(28.0, 38.0), bb, &t0, &t1));
    expect_near(t0, 0.0, 1e-12);
    expect_near(t1, 1.0, 1e-12);

    // Completely outside (left, right, top, bottom, and diagonal corner miss).
    expect(!geom_clip_seg_bbox(make_pt(0.0, 25.0), make_pt(9.0, 35.0), bb, &t0, &t1));
    expect(!geom_clip_seg_bbox(make_pt(31.0, 25.0), make_pt(40.0, 35.0), bb, &t0, &t1));
    expect(!geom_clip_seg_bbox(make_pt(15.0, 0.0), make_pt(25.0, 19.0), bb, &t0, &t1));
    expect(!geom_clip_seg_bbox(make_pt(15.0, 41.0), make_pt(25.0, 50.0), bb, &t0, &t1));
    expect(!geom_clip_seg_bbox(make_pt(0.0, 35.0), make_pt(15.0, 50.0), bb, &t0, &t1));

    // Partial clip: one endpoint inside, both endpoints outside, and grazing corner.
    expect(geom_clip_seg_bbox(make_pt(0.0, 30.0), make_pt(20.0, 30.0), bb, &t0, &t1));
    expect_near(t0, 0.5, 1e-12);
    expect_near(t1, 1.0, 1e-12);

    expect(geom_clip_seg_bbox(make_pt(0.0, 10.0), make_pt(40.0, 50.0), bb, &t0, &t1));
    expect_near(t0, 0.25, 1e-12);
    expect_near(t1, 0.75, 1e-12);

    expect(geom_clip_seg_bbox(make_pt(0.0, 30.0), make_pt(20.0, 10.0), bb, &t0, &t1));
    expect_near(t0, 0.5, 1e-12);
    expect_near(t1, 0.5, 1e-12);

    // Axis-aligned segments: horizontal, vertical, and exact boundary edges.
    expect(geom_clip_seg_bbox(make_pt(15.0, 0.0), make_pt(15.0, 60.0), bb, &t0, &t1));
    expect_near(t0, 1.0 / 3.0, 1e-12);
    expect_near(t1, 2.0 / 3.0, 1e-12);

    expect(geom_clip_seg_bbox(make_pt(0.0, 20.0), make_pt(40.0, 20.0), bb, &t0, &t1));
    expect_near(t0, 0.25, 1e-12);
    expect_near(t1, 0.75, 1e-12);

    expect(geom_clip_seg_bbox(make_pt(10.0, 15.0), make_pt(10.0, 35.0), bb, &t0, &t1));
    expect_near(t0, 0.25, 1e-12);
    expect_near(t1, 1.0, 1e-12);

    // Degenerate point segment inside, on boundary, and outside.
    expect(geom_clip_seg_bbox(make_pt(20.0, 30.0), make_pt(20.0, 30.0), bb, &t0, &t1));
    expect_near(t0, 0.0, 1e-12);
    expect_near(t1, 1.0, 1e-12);
    expect(geom_clip_seg_bbox(make_pt(10.0, 20.0), make_pt(10.0, 20.0), bb, &t0, &t1));
    expect(!geom_clip_seg_bbox(make_pt(9.9, 30.0), make_pt(9.9, 30.0), bb, &t0, &t1));

    // Optional output pointers.
    expect(geom_clip_seg_bbox(make_pt(0.0, 30.0), make_pt(40.0, 30.0), bb, nullptr, nullptr));

    // Extreme coordinate overflow guard.
    expect(geom_clip_seg_bbox(
            make_pt(-1e308, 30.0), make_pt(1e308, 30.0), make_bbox(0.0, 20.0, 1e308, 40.0),
            &t0, &t1));
    expect_near(t0, 0.5, 1e-12);
    expect_near(t1, 1.0, 1e-12);

    // Invalid bounds & non-finite inputs always return false.
    expect(!geom_clip_seg_bbox(make_pt(15.0, 25.0), make_pt(25.0, 35.0),
            make_bbox(30.0, 20.0, 10.0, 40.0), &t0, &t1));
    static constexpr double bad[] = { NAN, INFINITY, -INFINITY };
    for (size_t i = 0; i < array_len(bad); ++i) {
        expect(!geom_clip_seg_bbox(make_pt(bad[i], 30.0), make_pt(25.0, 30.0), bb, &t0, &t1));
        expect(!geom_clip_seg_bbox(make_pt(15.0, 30.0), make_pt(25.0, bad[i]), bb, &t0, &t1));
        expect(!geom_clip_seg_bbox(make_pt(15.0, 30.0), make_pt(25.0, 30.0),
                make_bbox(bad[i], 20.0, 30.0, 40.0), &t0, &t1));
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case types_tests[] = {
    test_case(types_pt_basics),
    test_case(types_pt_arith),
    test_case(types_pt_metric_and_orient),
    test_case(types_pt_rot),
    test_case(types_bbox_basics),
    test_case(types_bbox_queries_and_build),
    test_case(types_segs_intersect),
    test_case(types_pt_seg_dist2),
    test_case(types_transform_pose),
    test_case(types_clip_seg_bbox),
};
