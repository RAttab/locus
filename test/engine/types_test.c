/* types_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void types_check_contains(
        struct test_loc loc, struct rect r, struct pos p, bool exp)
{
    test_scope_push(loc, "r=(%ld,%ld,%ld,%ld) p=(%ld,%ld)",
            r.x, r.y, r.w, r.h, p.x, p.y);
    expect_eq(rect_contains(r, p), exp);
    test_scope_pop();
}

static void types_check_intersects(
        struct test_loc loc, struct rect a, struct rect b, bool exp)
{
    test_scope_push(loc, "a=(%ld,%ld,%ld,%ld) b=(%ld,%ld,%ld,%ld)",
            a.x, a.y, a.w, a.h, b.x, b.y, b.w, b.h);
    expect_eq(rect_intersects(a, b), exp);
    expect_eq(rect_intersects(b, a), exp);
    test_scope_pop();
}

static void types_check_clamp(
        struct test_loc loc, struct rect r, struct pos p, struct pos exp)
{
    test_scope_push(loc, "r=(%ld,%ld,%ld,%ld) p=(%ld,%ld)",
            r.x, r.y, r.w, r.h, p.x, p.y);
    struct pos got = rect_clamp(r, p);
    expect_eq(got.x, exp.x);
    expect_eq(got.y, exp.y);
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_types_pos_ops(void)
{
    struct pos z = pos_nil();
    expect(pos_is_nil(z));
    expect_eq(z.x, 0);
    expect_eq(z.y, 0);

    struct pos a = make_pos(12, -34);
    expect(!pos_is_nil(a));
    expect(!pos_is_nil(make_pos(1, 0)));
    expect(!pos_is_nil(make_pos(0, -1)));
    expect_eq(a.x, 12);
    expect_eq(a.y, -34);

    struct pos b = pos_add(a, -5, 40);
    expect_eq(b.x, 7);
    expect_eq(b.y, 6);

    struct pos c = pos_add(b, -7, -6);
    expect(pos_is_nil(c));
}

static void t_types_dim_ops(void)
{
    struct dim z = dim_nil();
    expect(dim_is_nil(z));
    expect_eq(z.w, 0);
    expect_eq(z.h, 0);

    struct dim d = make_dim(640, 480);
    expect(!dim_is_nil(d));
    expect(!dim_is_nil(make_dim(1, 0)));
    expect(!dim_is_nil(make_dim(0, 1)));
    expect_eq(d.w, 640);
    expect_eq(d.h, 480);
}

static void t_types_rect_ops(void)
{
    struct rect z = rect_nil();
    expect(rect_is_nil(z));
    expect_eq(z.x, 0);
    expect_eq(z.y, 0);
    expect_eq(z.w, 0);
    expect_eq(z.h, 0);

    expect(!rect_is_nil(make_rect(1, 0, 0, 0)));
    expect(!rect_is_nil(make_rect(0, 1, 0, 0)));
    expect(!rect_is_nil(make_rect(0, 0, 1, 0)));
    expect(!rect_is_nil(make_rect(0, 0, 0, 1)));

    struct rect r = make_rect_parts(make_pos(10, 20), make_dim(100, 50));
    expect_eq(r.x, 10);
    expect_eq(r.y, 20);
    expect_eq(r.w, 100);
    expect_eq(r.h, 50);

    struct pos p = rect_pos(r);
    struct dim d = rect_dim(r);
    expect_eq(p.x, 10);
    expect_eq(p.y, 20);
    expect_eq(d.w, 100);
    expect_eq(d.h, 50);

    struct rect moved = rect_set_pos(r, make_pos(-5, 30));
    expect_eq(moved.x, -5);
    expect_eq(moved.y, 30);
    expect_eq(moved.w, 100);
    expect_eq(moved.h, 50);

    struct rect resized = rect_set_dim(r, make_dim(250, 75));
    expect_eq(resized.x, 10);
    expect_eq(resized.y, 20);
    expect_eq(resized.w, 250);
    expect_eq(resized.h, 75);
}

static void t_types_rect_contains_cases(void)
{
    const struct rect r = make_rect(10, 20, 30, 40);

    // Interior and inclusive boundaries/corners
    types_check_contains(test_loc_here(), r, make_pos(25, 35), true);
    types_check_contains(test_loc_here(), r, make_pos(10, 20), true);
    types_check_contains(test_loc_here(), r, make_pos(40, 20), true);
    types_check_contains(test_loc_here(), r, make_pos(10, 60), true);
    types_check_contains(test_loc_here(), r, make_pos(40, 60), true);

    // Outside each edge
    types_check_contains(test_loc_here(), r, make_pos(9, 30), false);
    types_check_contains(test_loc_here(), r, make_pos(41, 30), false);
    types_check_contains(test_loc_here(), r, make_pos(25, 19), false);
    types_check_contains(test_loc_here(), r, make_pos(25, 61), false);

    // Negative origin and zero-size rect
    const struct rect neg = make_rect(-20, -10, 15, 8);
    types_check_contains(test_loc_here(), neg, make_pos(-10, -5), true);
    types_check_contains(test_loc_here(), neg, make_pos(-5, -2), true);
    types_check_contains(test_loc_here(), neg, make_pos(-4, -2), false);

    const struct rect pt = make_rect(5, 7, 0, 0);
    types_check_contains(test_loc_here(), pt, make_pos(5, 7), true);
    types_check_contains(test_loc_here(), pt, make_pos(6, 7), false);
}

static void t_types_rect_intersects_cases(void)
{
    const struct rect r = make_rect(10, 20, 30, 40);

    // Overlap, containment, identical
    types_check_intersects(test_loc_here(), r, r, true);
    types_check_intersects(test_loc_here(), r, make_rect(25, 35, 20, 30), true);
    types_check_intersects(test_loc_here(), r, make_rect(15, 25, 10, 10), true);
    types_check_intersects(test_loc_here(), r, make_rect(0, 0, 100, 100), true);
    types_check_intersects(test_loc_here(), r, make_rect(39, 59, 5, 5), true);

    // Touching edges/corners do not intersect (half-open interval test)
    types_check_intersects(test_loc_here(), r, make_rect(40, 20, 10, 40), false);
    types_check_intersects(test_loc_here(), r, make_rect(0, 20, 10, 40), false);
    types_check_intersects(test_loc_here(), r, make_rect(10, 60, 30, 10), false);
    types_check_intersects(test_loc_here(), r, make_rect(10, 10, 30, 10), false);
    types_check_intersects(test_loc_here(), r, make_rect(40, 60, 10, 10), false);

    // Disjoint and empty rects
    types_check_intersects(test_loc_here(), r, make_rect(100, 200, 10, 10), false);
    types_check_intersects(test_loc_here(), r, make_rect(20, 30, 0, 10), false);
    types_check_intersects(test_loc_here(), r, make_rect(20, 30, 10, 0), false);
    types_check_intersects(test_loc_here(), rect_nil(), rect_nil(), false);
}

static void t_types_rect_clamp_cases(void)
{
    const struct rect r = make_rect(10, 20, 30, 40);

    types_check_clamp(test_loc_here(), r, make_pos(25, 35), make_pos(25, 35));
    types_check_clamp(test_loc_here(), r, make_pos(10, 20), make_pos(10, 20));
    types_check_clamp(test_loc_here(), r, make_pos(40, 60), make_pos(40, 60));

    types_check_clamp(test_loc_here(), r, make_pos(-100, 35), make_pos(10, 35));
    types_check_clamp(test_loc_here(), r, make_pos(100, 35), make_pos(40, 35));
    types_check_clamp(test_loc_here(), r, make_pos(25, -50), make_pos(25, 20));
    types_check_clamp(test_loc_here(), r, make_pos(25, 200), make_pos(25, 60));
    types_check_clamp(test_loc_here(), r, make_pos(-5, 999), make_pos(10, 60));

    const struct rect neg = make_rect(-20, -10, 10, 5);
    types_check_clamp(test_loc_here(), neg, make_pos(-50, 50), make_pos(-20, -5));
}

static void t_types_render_proj_ops(void)
{
    struct render_proj z = render_proj_nil();
    expect(render_proj_is_nil(z));
    expect_eq(z.x, 0.0);
    expect_eq(z.y, 0.0);
    expect_eq(z.w, 0.0);
    expect_eq(z.h, 0.0);

    expect(render_proj_is_nil(make_render_proj(-0.0, 0.0, -0.0, 0.0)));
    expect(!render_proj_is_nil(make_render_proj(1.0, 0.0, 0.0, 0.0)));
    expect(!render_proj_is_nil(make_render_proj(0.0, 1.0, 0.0, 0.0)));
    expect(!render_proj_is_nil(make_render_proj(0.0, 0.0, 1.0, 0.0)));
    expect(!render_proj_is_nil(make_render_proj(0.0, 0.0, 0.0, 1.0)));
    expect(!render_proj_is_nil(make_render_proj(NAN, 0.0, 0.0, 0.0)));

    struct render_proj p = make_render_proj(1.25, -2.5, 1280.5, 800.75);
    expect(!render_proj_is_nil(p));
    expect_eq(p.x, 1.25);
    expect_eq(p.y, -2.5);
    expect_eq(p.w, 1280.5);
    expect_eq(p.h, 800.75);

    struct render_proj r = render_proj_rect(make_rect(-10, 20, 640, 480));
    expect(!render_proj_is_nil(r));
    expect_eq(r.x, -10.0);
    expect_eq(r.y, 20.0);
    expect_eq(r.w, 640.0);
    expect_eq(r.h, 480.0);

    expect(render_proj_is_nil(render_proj_rect(rect_nil())));
}

static void t_types_extreme_unit_overflow_guards(void)
{
    // Saturating unit addition / subtraction and pos_add.
    expect_eq(unit_saturate_add(unit_max, 1), unit_max);
    expect_eq(unit_saturate_add(unit_min, -1), unit_min);
    expect_eq(unit_saturate_add(unit_max, -10), unit_max - 10);
    expect_eq(unit_saturate_sub(unit_max, unit_min), unit_max);
    expect_eq(unit_saturate_sub(unit_min, unit_max), unit_min);

    struct pos p_sat = pos_add(make_pos(unit_max, unit_min), 100, -100);
    expect_eq(p_sat.x, unit_max);
    expect_eq(p_sat.y, unit_min);

    // rect_contains with extreme spans and negative sizes.
    const struct rect big_pos = make_rect(10, 20, unit_max, unit_max);
    types_check_contains(test_loc_here(), big_pos, make_pos(10, 20), true);
    types_check_contains(test_loc_here(), big_pos, make_pos(unit_max, unit_max), true);
    types_check_contains(test_loc_here(), big_pos, make_pos(9, 20), false);
    types_check_contains(test_loc_here(), big_pos, make_pos(10, 19), false);

    const struct rect big_neg = make_rect(unit_min, unit_min, unit_max, unit_max);
    types_check_contains(test_loc_here(), big_neg, make_pos(unit_min, unit_min), true);
    types_check_contains(test_loc_here(), big_neg, make_pos(-1, -1), true);
    types_check_contains(test_loc_here(), big_neg, make_pos(0, -1), false);
    types_check_contains(test_loc_here(), big_neg, make_pos(-1, 0), false);

    types_check_contains(test_loc_here(), make_rect(unit_min, 0, -1, 10), make_pos(unit_min, 0), false);

    // rect_intersects & rect_intersect with overflowing bounds and touching edges.
    const struct rect a = make_rect(10, 20, unit_max, unit_max);
    const struct rect b = make_rect(30, 50, unit_max, unit_max);
    types_check_intersects(test_loc_here(), a, b, true);
    struct rect ab = rect_intersect(a, b);
    expect(rect_eq(ab, make_rect(30, 50, unit_max - 20, unit_max - 30)));

    types_check_intersects(test_loc_here(),
            make_rect(unit_min, 0, unit_max, 10), make_rect(-1, 0, 5, 10), false);
    expect(rect_is_nil(rect_intersect(
            make_rect(unit_min, 0, unit_max, 10), make_rect(-1, 0, 5, 10))));

    types_check_intersects(test_loc_here(),
            make_rect(unit_min, 0, unit_max, 10), make_rect(-2, 0, 5, 10), true);
    expect(rect_eq(rect_intersect(
            make_rect(unit_min, 0, unit_max, 10), make_rect(-2, 0, 5, 10)),
            make_rect(-2, 0, 1, 10)));

    types_check_intersects(test_loc_here(),
            make_rect(unit_min, 0, -1, 10), make_rect(unit_min, 0, 10, 10), false);

    // rect_clamp with overflowing upper bounds and negative dimensions.
    types_check_clamp(test_loc_here(), big_pos, make_pos(unit_min, unit_max), make_pos(10, unit_max));
    types_check_clamp(test_loc_here(), big_neg, make_pos(100, -1), make_pos(-1, -1));
    types_check_clamp(test_loc_here(),
            make_rect(unit_max, unit_min, unit_max, -1), make_pos(0, 0),
            make_pos(unit_max, unit_min));
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case types_tests[] = {
    test_case(types_pos_ops),
    test_case(types_dim_ops),
    test_case(types_rect_ops),
    test_case(types_rect_contains_cases),
    test_case(types_rect_intersects_cases),
    test_case(types_rect_clamp_cases),
    test_case(types_render_proj_ops),
    test_case(types_extreme_unit_overflow_guards),
};
