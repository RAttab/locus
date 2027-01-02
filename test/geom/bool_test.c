/* bool_test.c
   Rémi Attab (remi.attab@gmail.com), 04 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void bool_check_valid_poly(
        struct test_loc loc,
        const struct poly *p,
        bool check_tri,
        double area_eps)
{
    test_scope_push(loc, "rings=%zu verts=%zu", p->rings.len, p->verts.len);

    for (size_t i = 0; i < p->rings.len; ++i) {
        struct poly_ring r = p->rings.v[i];
        expect_le(r.off, p->verts.len);
        expect_le(r.len, p->verts.len - r.off);
        expect_ge(r.len, 3U);

        double sa = poly_ring_signed_area(p, (uint32_t) i);
        expect_ne(sa, 0.0);
        if (r.role == poly_ring_outer) expect_gt(sa, 0.0);
        if (r.role == poly_ring_hole) expect_lt(sa, 0.0);
    }

    for (size_t i = 0; i < p->verts.len; ++i)
        expect_f(pt_finite(p->verts.v[i]), "non-finite vert %zu", i);

    if (check_tri && p->rings.len > 0) {
        locus_cleanup(mesh_free) struct mesh mesh = {0};
        bool ok = poly_triangulate(p, &mesh);
        expect(ok);
        if (ok) {
            expect_gt(mesh.elems.len, 0U);
            expect_eq(mesh.elems.len % 3, 0U);
            double tri_area = 0.0;
            for (size_t i = 0; i + 2 < mesh.elems.len; i += 3) {
                struct pt a = mesh_vert_pt(mesh.verts.v[mesh.elems.v[i]]);
                struct pt b = mesh_vert_pt(mesh.verts.v[mesh.elems.v[i + 1]]);
                struct pt c = mesh_vert_pt(mesh.verts.v[mesh.elems.v[i + 2]]);
                double o = pt_orient(a, b, c);
                expect_ge(o, -1e-7);
                tri_area += 0.5 * fabs(o);
            }
            expect_near(tri_area, poly_area(p), area_eps);
        }
    }

    test_scope_pop();
}

static void bool_check_bounds_contained(
        struct test_loc loc,
        const struct poly *inner,
        const struct poly *outer,
        struct bbox union_bb)
{
    if (!inner->rings.len || !outer->rings.len) return;
    test_scope_push(loc, "rings=%zu", inner->rings.len);

    struct bbox bi = poly_bounds(inner);
    struct bbox bo = poly_bounds(outer);
    double half_span = 0.5 * fmax(bbox_w(union_bb), bbox_h(union_bb));
    double cscale = fmax(1.0, fmax(fmax(fabs(union_bb.x0), fabs(union_bb.x1)),
            fmax(fabs(union_bb.y0), fabs(union_bb.y1))));
    double q_eps = fmax(half_span / (double) (1LL << 29), 16.0 * DBL_EPSILON * cscale);

    expect_ge(bi.x0, bo.x0 - q_eps);
    expect_le(bi.x1, bo.x1 + q_eps);
    expect_ge(bi.y0, bo.y0 - q_eps);
    expect_le(bi.y1, bo.y1 + q_eps);
    test_scope_pop();
}

static void bool_check_self_ops(
        struct test_loc loc, const struct poly *a, double area_eps)
{
    test_scope_push(loc, "areaA=%g", poly_area(a));
    double aa = poly_area(a);

    locus_cleanup(poly_free) struct poly u = {0};
    locus_cleanup(poly_free) struct poly n = {0};
    locus_cleanup(poly_free) struct poly d = {0};
    locus_cleanup(poly_free) struct poly x = {0};

    expect(poly_bool(a, a, poly_bool_union, &u));
    expect(poly_bool(a, a, poly_bool_intersect, &n));
    expect(poly_bool(a, a, poly_bool_diff, &d));
    expect(poly_bool(a, a, poly_bool_xor, &x));

    expect_near(poly_area(&u), aa, area_eps);
    expect_near(poly_area(&n), aa, area_eps);
    expect_eq(d.rings.len, 0U);
    expect_eq(x.rings.len, 0U);
    test_scope_pop();
}

static double bool_poly_perimeter(const struct poly *p)
{
    if (!p) return 0.0;
    double sum = 0.0;
    for (size_t i = 0; i < p->rings.len; ++i) {
        struct poly_ring r = p->rings.v[i];
        if (r.len < 2) continue;
        for (uint32_t j = 0; j < r.len; ++j) {
            struct pt a = p->verts.v[r.off + j];
            struct pt b = p->verts.v[r.off + ((j + 1 == r.len) ? 0 : (j + 1))];
            sum += pt_dist(a, b);
        }
    }
    return sum;
}

static double bool_fuzz_area_eps(double base, double scale, double area)
{
    double cscale = fmax(1.0, fabs(base) + 200.0 * scale);
    double span = 400.0 * scale;
    return fmax(1e-13, fmax(area * 1e-5, 32.0 * DBL_EPSILON * cscale * span));
}

// Bounds area drift when re-quantizing two separately cleaned polygons ca, cb
// onto their combined 2^30 integer grid: each edge shifts by O(q_step) across
// quantization and hot-pixel snap rounding.
static double bool_fuzz_grid_area_eps(
        const struct poly *ca, const struct poly *cb, double base, double scale)
{
    double area_max = fmax(poly_area(ca), poly_area(cb));
    double eps = bool_fuzz_area_eps(base, scale, area_max);
    if (!ca->rings.len || !cb->rings.len) return eps;

    struct bbox u = bbox_union(poly_bounds(ca), poly_bounds(cb));
    double half_span = 0.5 * fmax(bbox_w(u), bbox_h(u));
    double cscale = fmax(1.0, fmax(
            fmax(fabs(u.x0), fabs(u.x1)),
            fmax(fabs(u.y0), fabs(u.y1))));
    double q_step = fmax(half_span / (double) (1LL << 28), 16.0 * DBL_EPSILON * cscale);
    double perim = bool_poly_perimeter(ca) + bool_poly_perimeter(cb);
    double q_verts = (double) (ca->verts.len + cb->verts.len);
    return fmax(eps, 2.0 * perim * q_step + 4.0 * q_verts * q_step * q_step);
}

struct bool_alg_expect
{
    const struct poly *n;
    const struct poly *d;
    double au;
    double an;
    double ax;
    struct { double input, op; } eps;
};

static void bool_check_algebra_symm(
        const struct poly *a, const struct poly *b, const struct bool_alg_expect *exp)
{
    locus_cleanup(poly_free) struct poly u_ba = {0};
    locus_cleanup(poly_free) struct poly n_ba = {0};
    locus_cleanup(poly_free) struct poly d_ba = {0};
    locus_cleanup(poly_free) struct poly x_ba = {0};
    expect(poly_bool(b, a, poly_bool_union, &u_ba));
    expect(poly_bool(b, a, poly_bool_intersect, &n_ba));
    expect(poly_bool(b, a, poly_bool_diff, &d_ba));
    expect(poly_bool(b, a, poly_bool_xor, &x_ba));

    expect_near(poly_area(&u_ba), exp->au, exp->eps.op);
    expect_near(poly_area(&n_ba), exp->an, exp->eps.op);
    expect_near(poly_area(&x_ba), exp->ax, exp->eps.op);
    expect_near(poly_area(&d_ba) + exp->an, poly_area(b), exp->eps.input);

    // (A\B) U (B\A) == A^B and (A\B) U (A&B) == A.
    locus_cleanup(poly_free) struct poly u_diffs = {0};
    locus_cleanup(poly_free) struct poly u_da_n = {0};
    expect(poly_bool(exp->d, &d_ba, poly_bool_union, &u_diffs));
    expect(poly_bool(exp->d, exp->n, poly_bool_union, &u_da_n));
    expect_near(poly_area(&u_diffs), exp->ax, exp->eps.op);
    expect_near(poly_area(&u_da_n), poly_area(a), exp->eps.input);
}

static void bool_check_algebra_tol(
        struct test_loc loc,
        const struct poly *a,
        const struct poly *b,
        double input_eps,
        double op_eps)
{
    test_scope_push(loc, "areaA=%g areaB=%g", poly_area(a), poly_area(b));

    locus_cleanup(poly_free) struct poly u = {0};
    locus_cleanup(poly_free) struct poly n = {0};
    locus_cleanup(poly_free) struct poly d = {0};
    locus_cleanup(poly_free) struct poly x = {0};

    expect(poly_bool(a, b, poly_bool_union, &u));
    expect(poly_bool(a, b, poly_bool_intersect, &n));
    expect(poly_bool(a, b, poly_bool_diff, &d));
    expect(poly_bool(a, b, poly_bool_xor, &x));

    bool_check_valid_poly(test_loc_here(), &u, true, op_eps);
    bool_check_valid_poly(test_loc_here(), &n, true, op_eps);
    bool_check_valid_poly(test_loc_here(), &d, true, op_eps);
    bool_check_valid_poly(test_loc_here(), &x, true, op_eps);

    double au = poly_area(&u);
    double an = poly_area(&n);
    double ax = poly_area(&x);
    expect_near(au + an, poly_area(a) + poly_area(b), input_eps);
    expect_near(poly_area(&d) + an, poly_area(a), input_eps);
    expect_near(ax, au - an, op_eps);

    bool_check_algebra_symm(a, b, &(struct bool_alg_expect) {
        .n = &n, .d = &d, .au = au, .an = an, .ax = ax,
        .eps = { .input = input_eps, .op = op_eps },
    });

    locus_cleanup(poly_free) struct poly u2 = {0};
    expect(poly_clean(&u, &u2));
    expect_eq(u2.rings.len, u.rings.len);
    expect_near(poly_area(&u2), au, op_eps);

    struct bbox bab = bbox_union(poly_bounds(a), poly_bounds(b));
    bool_check_bounds_contained(test_loc_here(), &n, a, bab);
    bool_check_bounds_contained(test_loc_here(), &n, b, bab);
    bool_check_self_ops(test_loc_here(), a, op_eps);

    test_scope_pop();
}

static void bool_check_algebra(
        struct test_loc loc,
        const struct poly *a,
        const struct poly *b,
        double area_eps)
{
    bool_check_algebra_tol(loc, a, b, area_eps, area_eps);
}


// -----------------------------------------------------------------------------
// core boolean ops & area algebra
// -----------------------------------------------------------------------------

static void t_bool_ops_and_algebra(void)
{
    // Overlapping rectangles.
    {
        locus_cleanup(poly_free) struct poly a = {0};
        locus_cleanup(poly_free) struct poly b = {0};
        poly_add_rect(&a, 0.0, 0.0, 100.0, 80.0, poly_ring_outer);
        poly_add_rect(&b, 60.0, 30.0, 100.0, 80.0, poly_ring_outer);

        bool_check_algebra(test_loc_here(), &a, &b, 1e-5);

        locus_cleanup(poly_free) struct poly inter = {0};
        expect(poly_bool(&a, &b, poly_bool_intersect, &inter));
        expect_near(poly_area(&inter), 40.0 * 50.0, 1e-6);
        expect(poly_contains(&inter, make_pt(80.0, 55.0)));
        expect(!poly_contains(&inter, make_pt(20.0, 20.0)));
    }

    // Overlapping rotated triangles / sloped intersections.
    {
        static const struct pt tri_a[] = {
            { 0.0, 50.0 }, { 120.0, 10.0 }, { 90.0, 130.0 },
        };
        static const struct pt tri_b[] = {
            { 30.0, 0.0 }, { 140.0, 80.0 }, { 10.0, 110.0 },
        };
        locus_cleanup(poly_free) struct poly a = {0};
        locus_cleanup(poly_free) struct poly b = {0};
        poly_add_ring(&a, tri_a, array_len(tri_a), poly_ring_outer);
        poly_add_ring(&b, tri_b, array_len(tri_b), poly_ring_outer);

        bool_check_algebra(test_loc_here(), &a, &b, 1e-4);
    }

    // Overlapping ellipses.
    {
        locus_cleanup(poly_free) struct poly a = {0};
        locus_cleanup(poly_free) struct poly b = {0};
        poly_add_ellipse(&a, make_pt(100.0, 100.0), 60.0, 40.0, 0.3, 0.5, poly_ring_outer);
        poly_add_ellipse(&b, make_pt(145.0, 115.0), 50.0, 45.0, -0.4, 0.5, poly_ring_outer);

        bool_check_algebra(test_loc_here(), &a, &b, 1e-3);
    }

    // Concave L-shape minus cross-bar.
    {
        static const struct pt l_shape[] = {
            { 0.0, 0.0 }, { 120.0, 0.0 }, { 120.0, 40.0 },
            { 40.0, 40.0 }, { 40.0, 120.0 }, { 0.0, 120.0 },
        };
        locus_cleanup(poly_free) struct poly a = {0};
        locus_cleanup(poly_free) struct poly b = {0};
        poly_add_ring(&a, l_shape, array_len(l_shape), poly_ring_auto);
        poly_add_rect(&b, 20.0, 20.0, 60.0, 60.0, poly_ring_auto);

        bool_check_algebra(test_loc_here(), &a, &b, 1e-5);
    }
}


// -----------------------------------------------------------------------------
// TTRPG grid walls, holes, notches, splits, pinch vertices, & islands
// -----------------------------------------------------------------------------

static void t_bool_grid_walls_and_pinch(void)
{
    // Two grid-snapped squares touching along exact vertical wall -> single 4-vertex rect!
    {
        locus_cleanup(poly_free) struct poly a = {0};
        locus_cleanup(poly_free) struct poly b = {0};
        poly_add_rect(&a, 0.0, 0.0, 10.0, 10.0, poly_ring_outer);
        poly_add_rect(&b, 10.0, 0.0, 10.0, 10.0, poly_ring_outer);

        locus_cleanup(poly_free) struct poly out = {0};
        expect(poly_bool(&a, &b, poly_bool_union, &out));
        bool_check_valid_poly(test_loc_here(), &out, true, 1e-5);
        expect_eq(out.rings.len, 1U);
        expect_eq(out.verts.len, 4U);
        expect_near(poly_area(&out), 200.0, 1e-5);
        expect(poly_contains(&out, make_pt(10.0, 5.0)));

        // Disjoint interior -> empty intersection, diff keeps A, xor merges both.
        locus_cleanup(poly_free) struct poly inter = {0};
        expect(poly_bool(&a, &b, poly_bool_intersect, &inter));
        expect_eq(inter.rings.len, 0U);

        locus_cleanup(poly_free) struct poly diff = {0};
        expect(poly_bool(&a, &b, poly_bool_diff, &diff));
        expect_eq(diff.rings.len, 1U);
        expect_near(poly_area(&diff), 100.0, 1e-5);

        locus_cleanup(poly_free) struct poly x = {0};
        expect(poly_bool(&a, &b, poly_bool_xor, &x));
        expect_eq(x.rings.len, 1U);
        expect_near(poly_area(&x), 200.0, 1e-5);
    }

    // Two grid-snapped squares touching along exact horizontal wall -> single 4-vertex rect!
    {
        locus_cleanup(poly_free) struct poly a = {0};
        locus_cleanup(poly_free) struct poly b = {0};
        poly_add_rect(&a, 0.0, 0.0, 10.0, 10.0, poly_ring_outer);
        poly_add_rect(&b, 0.0, 10.0, 10.0, 10.0, poly_ring_outer);

        locus_cleanup(poly_free) struct poly out = {0};
        expect(poly_bool(&a, &b, poly_bool_union, &out));
        bool_check_valid_poly(test_loc_here(), &out, true, 1e-5);
        expect_eq(out.rings.len, 1U);
        expect_eq(out.verts.len, 4U);
        expect_near(poly_area(&out), 200.0, 1e-5);
    }

    // T-junction vertical wall: [0,10]x[4,6] union [10,20]x[0,10] -> single 8-vertex T-room!
    {
        locus_cleanup(poly_free) struct poly a = {0};
        locus_cleanup(poly_free) struct poly b = {0};
        poly_add_rect(&a, 0.0, 4.0, 10.0, 2.0, poly_ring_outer);
        poly_add_rect(&b, 10.0, 0.0, 10.0, 10.0, poly_ring_outer);

        locus_cleanup(poly_free) struct poly out = {0};
        expect(poly_bool(&a, &b, poly_bool_union, &out));
        bool_check_valid_poly(test_loc_here(), &out, true, 1e-5);
        expect_eq(out.rings.len, 1U);
        expect_eq(out.verts.len, 8U);
        expect_near(poly_area(&out), 120.0, 1e-5);
    }

    // Diagonal pinch vertex: two squares touching at (10, 10) -> 2 clean simple rings!
    {
        locus_cleanup(poly_free) struct poly a = {0};
        locus_cleanup(poly_free) struct poly b = {0};
        poly_add_rect(&a, 0.0, 0.0, 10.0, 10.0, poly_ring_outer);
        poly_add_rect(&b, 10.0, 10.0, 10.0, 10.0, poly_ring_outer);

        locus_cleanup(poly_free) struct poly out = {0};
        expect(poly_bool(&a, &b, poly_bool_union, &out));
        bool_check_valid_poly(test_loc_here(), &out, true, 1e-5);
        expect_eq(out.rings.len, 2U);
        expect_eq(out.verts.len, 8U);
        expect_near(poly_area(&out), 200.0, 1e-5);
    }

    // Two diagonal holes kissing at (50, 50) inside a room -> 1 outer + 2 simple holes!
    {
        locus_cleanup(poly_free) struct poly room = {0};
        poly_add_rect(&room, 0.0, 0.0, 100.0, 100.0, poly_ring_outer);
        poly_add_rect(&room, 20.0, 20.0, 30.0, 30.0, poly_ring_hole);
        poly_add_rect(&room, 50.0, 50.0, 30.0, 30.0, poly_ring_hole);

        locus_cleanup(poly_free) struct poly clean = {0};
        expect(poly_clean(&room, &clean));
        bool_check_valid_poly(test_loc_here(), &clean, true, 1e-4);
        expect_eq(clean.rings.len, 3U);
        expect_near(poly_area(&clean), 10000.0 - 900.0 - 900.0, 1e-4);
    }
}

static void t_bool_holes_notches_splits_islands(void)
{
    // Two overlapping interior holes merged by poly_clean() AND sequential diff.
    {
        locus_cleanup(poly_free) struct poly raw = {0};
        poly_add_rect(&raw, 0.0, 0.0, 400.0, 300.0, poly_ring_outer);
        poly_add_rect(&raw, 60.0, 60.0, 120.0, 100.0, poly_ring_hole);
        poly_add_rect(&raw, 140.0, 100.0, 140.0, 100.0, poly_ring_hole);

        // Expected hole union area = 120*100 + 140*100 - 40*60 = 23600.
        double expected = 120000.0 - 23600.0;

        locus_cleanup(poly_free) struct poly clean = {0};
        expect(poly_clean(&raw, &clean));
        bool_check_valid_poly(test_loc_here(), &clean, true, 1e-4);
        expect_eq(clean.rings.len, 2U); // 1 outer + 1 merged peanut hole
        expect_near(poly_area(&clean), expected, 1e-4);

        // Sequential poly_bool_diff produces exact same topology & area.
        locus_cleanup(poly_free) struct poly r = {0};
        locus_cleanup(poly_free) struct poly h1 = {0};
        locus_cleanup(poly_free) struct poly h2 = {0};
        poly_add_rect(&r, 0.0, 0.0, 400.0, 300.0, poly_ring_outer);
        poly_add_rect(&h1, 60.0, 60.0, 120.0, 100.0, poly_ring_outer);
        poly_add_rect(&h2, 140.0, 100.0, 140.0, 100.0, poly_ring_outer);

        expect(poly_bool(&r, &h1, poly_bool_diff, &r));
        expect(poly_bool(&r, &h2, poly_bool_diff, &r));
        bool_check_valid_poly(test_loc_here(), &r, true, 1e-4);
        expect_eq(r.rings.len, 2U);
        expect_near(poly_area(&r), expected, 1e-4);
    }

    // Hole crossing the outer wall -> 1 C-shaped notched outer ring, 0 holes!
    {
        locus_cleanup(poly_free) struct poly raw = {0};
        poly_add_rect(&raw, 0.0, 0.0, 100.0, 100.0, poly_ring_outer);
        poly_add_rect(&raw, 60.0, 25.0, 80.0, 50.0, poly_ring_hole);

        locus_cleanup(poly_free) struct poly clean = {0};
        expect(poly_clean(&raw, &clean));
        bool_check_valid_poly(test_loc_here(), &clean, true, 1e-4);
        expect_eq(clean.rings.len, 1U);
        expect_eq(clean.rings.v[0].role, poly_ring_outer);
        expect_near(poly_area(&clean), 10000.0 - 40.0 * 50.0, 1e-4);
        expect(!poly_contains(&clean, make_pt(80.0, 50.0)));
        expect(poly_contains(&clean, make_pt(30.0, 50.0)));
    }

    // Cutout slicing a room completely in half -> 2 disjoint outer rings!
    {
        locus_cleanup(poly_free) struct poly a = {0};
        locus_cleanup(poly_free) struct poly b = {0};
        poly_add_rect(&a, 0.0, 0.0, 100.0, 100.0, poly_ring_outer);
        poly_add_rect(&b, 40.0, -10.0, 20.0, 120.0, poly_ring_outer);

        locus_cleanup(poly_free) struct poly out = {0};
        expect(poly_bool(&a, &b, poly_bool_diff, &out));
        bool_check_valid_poly(test_loc_here(), &out, true, 1e-4);
        expect_eq(out.rings.len, 2U);
        expect_near(poly_area(&out), 8000.0, 1e-4);
        expect(poly_contains(&out, make_pt(20.0, 50.0)));
        expect(poly_contains(&out, make_pt(80.0, 50.0)));
        expect(!poly_contains(&out, make_pt(50.0, 50.0)));
    }

    // Island inside a hole (depth 0 / 1 / 2) preserved across poly_clean & poly_bool!
    {
        locus_cleanup(poly_free) struct poly a = {0};
        poly_add_rect(&a, 0.0, 0.0, 200.0, 200.0, poly_ring_auto);
        poly_add_rect(&a, 30.0, 30.0, 140.0, 140.0, poly_ring_auto);
        poly_add_rect(&a, 70.0, 70.0, 60.0, 60.0, poly_ring_auto);

        double expected_a = 40000.0 - 19600.0 + 3600.0;
        locus_cleanup(poly_free) struct poly clean = {0};
        expect(poly_clean(&a, &clean));
        bool_check_valid_poly(test_loc_here(), &clean, true, 1e-4);
        expect_eq(clean.rings.len, 3U);
        expect_near(poly_area(&clean), expected_a, 1e-4);
        expect(poly_contains(&clean, make_pt(100.0, 100.0)));
        expect(!poly_contains(&clean, make_pt(50.0, 50.0)));
        expect(poly_contains(&clean, make_pt(15.0, 15.0)));

        // Union with a bridge crossing the hole into the island!
        locus_cleanup(poly_free) struct poly bridge = {0};
        poly_add_rect(&bridge, 10.0, 90.0, 100.0, 20.0, poly_ring_outer);

        locus_cleanup(poly_free) struct poly joined = {0};
        expect(poly_bool(&clean, &bridge, poly_bool_union, &joined));
        bool_check_valid_poly(test_loc_here(), &joined, true, 1e-5);
        expect(poly_contains(&joined, make_pt(50.0, 100.0)));
        expect(!poly_contains(&joined, make_pt(50.0, 50.0)));
    }

    // Curved room with overlapping elliptical holes -> poly_clean -> poly_triangulate.
    {
        locus_cleanup(poly_free) struct poly raw = {0};
        poly_begin_ring(&raw, poly_ring_outer);
        poly_push(&raw, make_pt(100.0, 100.0));
        poly_bulge_to(&raw, make_pt(400.0, 100.0), 0.45, 0.25);
        poly_quad_to(&raw, make_pt(460.0, 220.0), make_pt(400.0, 340.0), 0.25);
        poly_push(&raw, make_pt(100.0, 340.0));
        poly_add_ellipse(&raw, make_pt(210.0, 220.0), 65.0, 40.0, 0.3, 0.25, poly_ring_hole);
        poly_add_ellipse(&raw, make_pt(275.0, 235.0), 55.0, 45.0, -0.2, 0.25, poly_ring_hole);

        locus_cleanup(poly_free) struct poly clean = {0};
        expect(poly_clean(&raw, &clean));
        bool_check_valid_poly(test_loc_here(), &clean, true, 1e-3);
        expect_eq(clean.rings.len, 2U); // 1 outer + 1 merged hole
        expect(!poly_contains(&clean, make_pt(245.0, 225.0)));
        expect(poly_contains(&clean, make_pt(120.0, 140.0)));
    }
}


// -----------------------------------------------------------------------------
// aliasing, extreme scales, & degeneracies
// -----------------------------------------------------------------------------

static void t_bool_aliasing_scales_degenerates(void)
{
    // In-place aliasing: out == a, out == b, and poly_clean(a, a).
    {
        locus_cleanup(poly_free) struct poly a = {0};
        locus_cleanup(poly_free) struct poly b = {0};
        poly_add_rect(&a, 0.0, 0.0, 100.0, 100.0, poly_ring_outer);
        poly_add_rect(&b, 50.0, 0.0, 100.0, 100.0, poly_ring_outer);

        expect(poly_bool(&a, &b, poly_bool_union, &a));
        expect_near(poly_area(&a), 15000.0, 1e-4);

        expect(poly_bool(&a, &b, poly_bool_intersect, &b));
        expect_near(poly_area(&b), 10000.0, 1e-4);

        poly_add_rect(&a, 10.0, 10.0, 40.0, 40.0, poly_ring_hole);
        expect(poly_clean(&a, &a));
        expect_near(poly_area(&a), 15000.0 - 1600.0, 1e-4);
    }

    // Extreme sub-pixel scale (1e-5).
    {
        locus_cleanup(poly_free) struct poly a = {0};
        locus_cleanup(poly_free) struct poly b = {0};
        poly_add_rect(&a, 0.0, 0.0, 2e-5, 2e-5, poly_ring_outer);
        poly_add_rect(&b, 1e-5, 0.0, 2e-5, 2e-5, poly_ring_outer);

        locus_cleanup(poly_free) struct poly out = {0};
        expect(poly_bool(&a, &b, poly_bool_union, &out));
        bool_check_valid_poly(test_loc_here(), &out, true, 1e-14);
        expect_near(poly_area(&out), 6e-10, 1e-14);
    }

    // Extreme large world coordinates (1e9 and 2^30).
    {
        double base = 1e9;
        locus_cleanup(poly_free) struct poly a = {0};
        locus_cleanup(poly_free) struct poly b = {0};
        poly_add_rect(&a, base, base, 100.0, 100.0, poly_ring_outer);
        poly_add_rect(&b, base + 40.0, base + 20.0, 100.0, 100.0, poly_ring_outer);

        bool_check_algebra(test_loc_here(), &a, &b, 1e-3);

        double big = (double) (1ULL << 30);
        poly_clear(&a);
        poly_clear(&b);
        poly_add_rect(&a, big, big, 200.0, 120.0, poly_ring_outer);
        poly_add_rect(&b, big + 50.0, big + 30.0, 100.0, 60.0, poly_ring_outer);
        bool_check_algebra(test_loc_here(), &a, &b, 1e-3);
    }

    // Degenerate / empty / identical / non-finite inputs.
    {
        locus_cleanup(poly_free) struct poly a = {0};
        locus_cleanup(poly_free) struct poly b = {0};
        locus_cleanup(poly_free) struct poly out = {0};

        // Null out -> false.
        expect(!poly_bool(&a, &b, poly_bool_union, nullptr));
        expect(!poly_clean(&a, nullptr));

        // Both empty -> true & clears out.
        poly_add_rect(&out, 0.0, 0.0, 10.0, 10.0, poly_ring_outer);
        expect(poly_bool(&a, &b, poly_bool_union, &out));
        expect_eq(out.rings.len, 0U);
        expect(poly_clean(nullptr, &out));
        expect_eq(out.rings.len, 0U);

        // Disjoint intersection, A - A, A xor A -> true & empty out.
        poly_add_rect(&a, 0.0, 0.0, 40.0, 40.0, poly_ring_outer);
        poly_add_rect(&b, 100.0, 0.0, 40.0, 40.0, poly_ring_outer);
        expect(poly_bool(&a, &b, poly_bool_intersect, &out));
        expect_eq(out.rings.len, 0U);
        expect(poly_bool(&a, &a, poly_bool_diff, &out));
        expect_eq(out.rings.len, 0U);
        expect(poly_bool(&a, &a, poly_bool_xor, &out));
        expect_eq(out.rings.len, 0U);
        expect(poly_bool(&a, &a, poly_bool_union, &out));
        expect_near(poly_area(&out), 1600.0, 1e-6);

        // One side nullptr -> union/diff/xor preserve valid side, intersect clears.
        expect(poly_bool(&a, nullptr, poly_bool_union, &out));
        expect_near(poly_area(&out), 1600.0, 1e-6);
        expect(poly_bool(nullptr, &a, poly_bool_union, &out));
        expect_near(poly_area(&out), 1600.0, 1e-6);
        expect(poly_bool(nullptr, &a, poly_bool_diff, &out));
        expect_eq(out.rings.len, 0U);

        // NaN / Inf coordinate -> false and clears out (including out == a aliasing).
        b.verts.v[1].x = NAN;
        expect(!poly_bool(&a, &b, poly_bool_union, &out));
        expect_eq(out.rings.len, 0U);

        b.verts.v[1].x = INFINITY;
        expect(!poly_clean(&b, &b));
        expect_eq(b.rings.len, 0U);
    }
}


static void t_bool_pinch_tri_regression(void)
{
    // Iter-3992 regression: chain of touching holes sharing pinch vertices (including
    // (10, 40) where hole 5 and hole 6 meet) inside a concave outer contour.
    {
        static const struct pt outer[] = {
            { -44.4, 83.2 }, { -30.0, 40.0 }, { -31.125, 38.125 }, { -25.0, 25.0 },
            { -20.0, 10.0 }, { -18.75, 8.75 }, { -18.308823532424867, 10.66176475957036 },
            { -16.25, 6.25 }, { -10.0, 0.0 }, { 7.6923077227547765, -17.692307718098164 },
            { 72.727272775955498, 30.0 }, { 40.0, 30.0 }, { 40.0, 50.0 }, { 80.0, 50.0 },
            { 80.0, 110.0 }, { 40.0, 110.0 }, { 40.0, 80.0 },
            { -3.9999999804422259, 72.666666600853205 },
            { -6.9230769528076053, 60.0 }, { 5.7142856763675809, 60.0 },
            { -25.263157929293811, 41.929824594408274 },
            { -22.039999975822866, 59.120000097900629 },
        };
        static const struct pt hole_top[] = {
            { 40.0, 80.0 }, { 40.0, 70.0 }, { 22.857142728753388, 70.0 },
        };
        static const struct pt hole_chain_a[] = {
            { 10.0, 35.384615361690521 }, { 10.0, 10.0 }, { -10.0, 10.0 },
            { -10.0, 30.0 }, { 5.0, 30.0 }, { -10.0, 46.153846234083176 },
            { -10.094786784611642, 46.255924310535192 },
            { -10.0, 46.666667088866234 },
            { -9.2307692160829902, 50.0 }, { -5.8333334280177951, 50.0 },
        };
        static const struct pt hole_chain_b[] = {
            { 10.0, 40.0 }, { 20.0, 30.0 }, { 15.833333344198763, 30.0 },
            { 10.0, 35.384615361690521 },
        };
        static const struct pt hole_chain_c[] = {
            { 10.0, 50.0 }, { 10.0, 40.0 }, { 0.0, 50.0 },
        };
        static const struct pt hole_chain_d[] = {
            { 10.0, 60.0 }, { 30.0, 60.0 }, { 30.0, 50.0 }, { 10.0, 50.0 },
        };
        static const struct pt hole_chain_e[] = {
            { 5.7142856763675809, 60.0 }, { 10.0, 62.5 }, { 10.0, 60.0 },
        };

        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ring(&p, outer, array_len(outer), poly_ring_outer);
        poly_add_ring(&p, hole_top, array_len(hole_top), poly_ring_hole);
        poly_add_ring(&p, hole_chain_a, array_len(hole_chain_a), poly_ring_hole);
        poly_add_ring(&p, hole_chain_b, array_len(hole_chain_b), poly_ring_hole);
        poly_add_ring(&p, hole_chain_c, array_len(hole_chain_c), poly_ring_hole);
        poly_add_ring(&p, hole_chain_d, array_len(hole_chain_d), poly_ring_hole);
        poly_add_ring(&p, hole_chain_e, array_len(hole_chain_e), poly_ring_hole);

        bool_check_valid_poly(test_loc_here(), &p, true, 1e-4);

        locus_cleanup(poly_free) struct poly cleaned = {0};
        expect(poly_clean(&p, &cleaned));
        bool_check_valid_poly(test_loc_here(), &cleaned, true, 1e-4);
        expect_near(poly_area(&cleaned), poly_area(&p), 1e-4);
    }

    // Iter-7117 regression: smooth collinear pinch vertex on a diagonal outer edge
    // shared with an interior hole must not be stripped during triangulation.
    {
        static const struct pt outer[] = {
            { 0.0, 0.0 },
            { 90.0, 0.0 },
            { 74.717993986695205, 25.282006019633776 },
            { 60.000000016478772, 39.999999989850203 },
            { 55.555555627552863, 44.444444378776105 },
            { 60.0, 60.0 },
            { 0.0, 60.0 },
        };
        static const struct pt hole[] = {
            { 60.000000016478772, 39.999999989850203 },
            { 54.782022363683552, 31.303370737338206 },
            { 49.090909105540604, 21.818181804953255 },
            { 52.672164291988352, 34.352574788706995 },
            { 54.430379717496663, 40.506329031206135 },
        };

        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ring(&p, outer, array_len(outer), poly_ring_outer);
        poly_add_ring(&p, hole, array_len(hole), poly_ring_hole);

        bool_check_valid_poly(test_loc_here(), &p, true, 1e-4);

        locus_cleanup(poly_free) struct poly cleaned = {0};
        expect(poly_clean(&p, &cleaned));
        bool_check_valid_poly(test_loc_here(), &cleaned, true, 1e-4);
        expect_near(poly_area(&cleaned), poly_area(&p), 1e-4);
    }

    // Iter-9413 regression: horizontal hole bridge targeting a vertex shared with an
    // already-spliced hole must not see transient zero-length duplicate bridge edges.
    {
        static const struct pt outer[] = {
            { -90.0, -90.0 }, { -26.031746044754982, -30.952380890958011 },
            { 0.0, -70.0 }, { 20.0, -30.0 }, { 20.0, -50.0 }, { 80.0, -50.0 },
            { 80.0, 10.0 }, { -40.0, 10.0 }, { -40.0, 0.0 }, { -45.0, 0.0 },
            { -45.714285741560161, -1.4285714644938707 },
            { -26.666666641831398, -30.0 }, { -50.0, -30.0 }, { -50.0, -10.0 },
        };
        static const struct pt hole_touch[] = {
            { 20.0, -30.0 }, { 30.0, -10.0 }, { 40.0, -10.0 }, { 40.0, -30.0 },
        };
        static const struct pt hole_ray[] = {
            { -25.0, -30.0 }, { 10.0, 2.3076922865584493 }, { 10.0, -30.0 },
        };

        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ring(&p, outer, array_len(outer), poly_ring_outer);
        poly_add_ring(&p, hole_touch, array_len(hole_touch), poly_ring_hole);
        poly_add_ring(&p, hole_ray, array_len(hole_ray), poly_ring_hole);

        bool_check_valid_poly(test_loc_here(), &p, true, 1e-4);

        locus_cleanup(poly_free) struct poly cleaned = {0};
        expect(poly_clean(&p, &cleaned));
        bool_check_valid_poly(test_loc_here(), &cleaned, true, 1e-4);
        expect_near(poly_area(&cleaned), poly_area(&p), 1e-4);
    }

    // Iter-635 regression: vertical edge sweep-hit filtering when an earlier crossing
    // set need_resweep=true must not clamp or split non-intersecting active edges.
    {
        static const struct pt a_pts[] = {
            { -80.0, -50.0 }, { 80.0, -70.0 }, { 30.0, -30.0 }, { 50.0, -30.0 },
            { 50.0, 0.0 }, { 18.75, 0.0 }, { 0.0, 50.0 },
        };
        static const struct pt b_r0[] = {
            { -50.0, -70.0 }, { 90.0, 0.0 }, { -43.0, -49.0 },
        };
        static const struct pt b_r1[] = {
            { -33.333333333333336, -20.0 }, { -20.0, -10.0 }, { -30.0, -10.0 },
        };

        locus_cleanup(poly_free) struct poly a = {0};
        locus_cleanup(poly_free) struct poly b = {0};
        poly_add_ring(&a, a_pts, array_len(a_pts), poly_ring_outer);
        poly_add_ring(&b, b_r0, array_len(b_r0), poly_ring_outer);
        poly_add_ring(&b, b_r1, array_len(b_r1), poly_ring_outer);
        poly_add_rect(&b, -30.0, 10.0, 20.0, 60.0, poly_ring_outer);
        poly_add_rect(&b, 10.0, 0.0, 30.0, 30.0, poly_ring_outer);

        bool_check_algebra(test_loc_here(), &a, &b, 1e-3);
    }
}

static void t_bool_snap_round_regression(void)
{
    // Crossing diagonal walls with an adjacent near-collinear edge passing
    // inside the same quantized hot pixel must not trigger split-budget
    // leapfrog avalanches in Phase 1 noding.
    {
        static const struct pt a_r3[] = {
            { 0.0, 0.0 }, { -70.0, 0.0 }, { -100.0, 40.0 }, { 0.0, 0.0 },
            { -70.0, -10.0 }, { 30.0, 30.0 }, { 30.0, 30.0 }, { 30.0, 30.0 },
            { 0.0, 30.0 }, { -80.0, 50.0 }, { -80.0, -80.0 }, { -30.0, 30.0 },
        };
        static const struct pt b_r0[] = {
            { -100.0, 40.0 }, { 0.0, 0.0 }, { -70.0, -10.0 }, { 30.0, 30.0 },
            { 30.0, 30.0 }, { 30.0, 30.0 }, { 30.0, 30.0 }, { 30.0, 30.0 },
        };
        static const struct pt b_r1[] = {
            { 30.0, 30.0 }, { 80.0, 30.0 }, { 80.0, 80.0 }, { 30.0, 80.0 },
        };

        locus_cleanup(poly_free) struct poly a = {0};
        locus_cleanup(poly_free) struct poly b = {0};
        poly_add_rect(&a, -50.0, -50.0, 30.0, 50.0, poly_ring_hole);
        poly_add_rect(&a, -50.0, -50.0, 50.0, 40.0, poly_ring_outer);
        poly_add_rect(&a, -50.0, 0.0, 40.0, 10.0, poly_ring_auto);
        poly_add_ring(&a, a_r3, array_len(a_r3), poly_ring_auto);

        poly_add_ring(&b, b_r0, array_len(b_r0), poly_ring_hole);
        poly_add_ring(&b, b_r1, array_len(b_r1), poly_ring_outer);
        poly_add_rect(&b, 30.0, -30.0, 10.0, 10.0, poly_ring_outer);
        poly_add_rect(&b, -30.0, -30.0, 10.0, 50.0, poly_ring_auto);

        locus_cleanup(poly_free) struct poly out = {0};
        expect(poly_bool(&a, &b, poly_bool_union, &out));
        bool_check_valid_poly(test_loc_here(), &out, true, 1e-2);

        locus_cleanup(poly_free) struct poly ca = {0};
        locus_cleanup(poly_free) struct poly cb = {0};
        expect(poly_clean(&a, &ca));
        expect(poly_clean(&b, &cb));
        bool_check_algebra(test_loc_here(), &ca, &cb, 1e-2);
    }

    // Minimal 3-segment near-crossing hot-pixel configuration where two shallow
    // lines cross near (0.4, 0.2) and a third passes 0.14 units away.
    {
        static const struct pt tri_a[] = {
            { -200.0, 0.0 }, { 200.0, 100.0 }, { 200.0, 200.0 }, { -200.0, 200.0 },
        };
        static const struct pt tri_b[] = {
            { -200.0, 30.0 }, { 200.0, 70.0 }, { 200.0, -200.0 },
        };
        static const struct pt tri_c[] = {
            { -200.0, 50.0 + 1e-7 }, { 200.0, 50.0 + 1e-7 }, { 200.0, -150.0 },
        };

        locus_cleanup(poly_free) struct poly a = {0};
        locus_cleanup(poly_free) struct poly b = {0};
        poly_add_ring(&a, tri_a, array_len(tri_a), poly_ring_outer);
        poly_add_ring(&b, tri_b, array_len(tri_b), poly_ring_outer);
        poly_add_ring(&b, tri_c, array_len(tri_c), poly_ring_outer);

        locus_cleanup(poly_free) struct poly ca = {0};
        locus_cleanup(poly_free) struct poly cb = {0};
        expect(poly_clean(&a, &ca));
        expect(poly_clean(&b, &cb));
        bool_check_algebra(test_loc_here(), &ca, &cb, 1e-2);
    }

    // AFL++ round 1 (bool_fuzz id:000007 / id:000014): large ~1e9 multi-ring
    // boolean operations and hairline triangles must preserve exact binary64
    // grid alignment across repeated poly_clean(&u, &u2) calls.
    {
        static const struct pt b0[] = {
            { 972803166.15712941, 972803176.15712941 },
            { 972803216.15712941, 972803176.15712941 },
            { 972803216.15712941, 972803236.15712941 },
            { 972803166.15712941, 972803236.15712941 },
        };
        static const struct pt b1[] = {
            { 972803256.15712941, 972803266.15712941 },
            { 972803116.15712941, 972803136.15712941 },
            { 972803256.15712941, 972803256.15712941 },
            { 972803256.15712941, 972803306.15712941 },
            { 972803106.15712941, 972803256.15712941 },
            { 972803166.15712941, 972803306.15712941 },
            { 972803196.15712941, 972803196.15712941 },
            { 972803276.15712941, 972803276.15712941 },
            { 972803226.15712941, 972803226.15712941 },
        };
        locus_cleanup(poly_free) struct poly a = {0};
        locus_cleanup(poly_free) struct poly b = {0};
        locus_cleanup(poly_free) struct poly cb = {0};
        poly_add_ring(&b, b0, array_len(b0), poly_ring_outer);
        poly_add_ring(&b, b1, array_len(b1), poly_ring_outer);
        expect(poly_clean(&b, &cb));
        bool_check_algebra(test_loc_here(), &a, &cb, 1e-3);
    }

    // AFL++ round 1 (bool_fuzz id:000014) at ~1e9 with both outer and hole
    // re-cleaned under poly_clean() idempotency and triangulation area check.
    {
        static const struct pt u0[] = {
            { 997087822.02268887, 997087822.02268887 },
            { 997087817.85602236, 997087830.35602236 },
            { 997087822.02268887, 997087832.02268887 },
        };
        static const struct pt u1[] = {
            { 997087702.02268887, 997087702.02268887 },
            { 997087822.02268887, 997087822.02268887 },
            { 997087832.02268887, 997087832.02268887 },
            { 997087852.02268887, 997087852.02268887 },
            { 997087852.02268887, 997087892.02268887 },
            { 997087712.02268887, 997087852.02268887 },
            { 997087771.14033604, 997087812.61092424 },
        };
        static const struct pt u2[] = {
            { 997087832.02268887, 997087772.02268887 },
            { 997087882.02268887, 997087772.02268887 },
            { 997087882.02268887, 997087832.02268887 },
            { 997087832.02268887, 997087832.02268887 },
        };
        locus_cleanup(poly_free) struct poly a = {0};
        locus_cleanup(poly_free) struct poly b = {0};
        locus_cleanup(poly_free) struct poly ca = {0};
        poly_add_ring(&a, u0, array_len(u0), poly_ring_hole);
        poly_add_ring(&a, u1, array_len(u1), poly_ring_outer);
        poly_add_ring(&a, u2, array_len(u2), poly_ring_outer);
        expect(poly_clean(&a, &ca));
        bool_check_algebra(test_loc_here(), &ca, &b, 1e-3);
    }

    // AFL++ round 1 (bool_fuzz id:000000): raw quad cleaning down to a tiny
    // upper hairline triangle must keep exact dyadic grid alignment so a second
    // poly_bool/poly_clean pass over its shrunk bbox does not shift area.
    {
        static const struct pt q[] = {
            { 24.124348958333343, 13.089192708333343 },
            { 13.333333333333343, 13.333333333334792 },
            { 13.333333333333343, -124.16666666666667 },
            { 13.330090843567945, 13.333333333333343 },
        };
        locus_cleanup(poly_free) struct poly a = {0};
        locus_cleanup(poly_free) struct poly b = {0};
        locus_cleanup(poly_free) struct poly ca = {0};
        poly_add_ring(&a, q, array_len(q), poly_ring_hole);
        expect(poly_clean(&a, &ca));
        bool_check_algebra(test_loc_here(), &ca, &b, 3.9e-9);
    }

    // AFL++ round 1 (bool_fuzz id:000019): two ~1e9 rings touching near a
    // shifted corner must keep identical ring topology across poly_clean(&u, &u2).
    {
        static const struct pt r0[] = {
            { 997148242.07522666, 997148182.07522666 },
            { 997148292.07522666, 997148182.07522666 },
            { 997148292.07522666, 997148242.07522666 },
            { 997148242.07522666, 997148242.07522666 },
        };
        static const struct pt r1[] = {
            { 997148212.07522666, 997148272.07522666 },
            { 997148112.07522666, 997148112.07522666 },
            { 997148262.07522666, 997148262.07522666 },
            { 997148122.07522666, 997148302.07522666 },
            { 997148172.07522666, 997148312.07522666 },
            { 997148262.07522666, 997148262.07522666 },
            { 997148262.07522666, 997148262.07522666 },
            { 997148262.07522666, 997148252.07522666 },
            { 997148282.07522666, 997148232.07522666 },
        };
        locus_cleanup(poly_free) struct poly a = {0};
        locus_cleanup(poly_free) struct poly b = {0};
        locus_cleanup(poly_free) struct poly cb = {0};
        poly_add_ring(&b, r0, array_len(r0), poly_ring_outer);
        poly_add_ring(&b, r1, array_len(r1), poly_ring_outer);
        expect(poly_clean(&b, &cb));
        bool_check_algebra(test_loc_here(), &a, &cb, 1e-3);
    }

    // AFL++ round 2 (bool_fuzz id:000044..000046): separately cleaned disjoint
    // polygons (ca near +65, cb near -67) shift cb's 1.75-step sliver onto the
    // combined 2^30 grid; same-grid ops stay within 5.68e-10 while input-area
    // checks must include the combined-grid quantization error O(perim * q_step).
    {
        static const struct pt b0[] = {
            { -94.215756602615031, -109.90196078431373 },
            { -66.666666666666686, -66.666666450577537 },
            { -67.301432291666686, -66.666666666666686 },
            { -66.666666666666686, -66.666666666666686 },
            { -66.666666666666686, -66.666666666689423 },
        };
        static const struct pt a45[] = {
            { 65.091363549232483, 65.098039150238037 },
            { 65.098039269447327, 65.098039269447327 },
            { 65.091363668441772, 65.098039269447327 },
        };
        static const struct pt a44_0[] = {
            { 65.098012208938599, 36.819470882415771 },
            { 65.098039269447327, 63.331394553184509 },
            { 65.098037004470825, 63.331387042999268 },
        };
        static const struct pt a44_1[] = {
            { 65.098038673400879, 65.098037242889404 },
            { 65.098039269447327, 65.098039269447327 },
            { 65.098038673400879, 65.098039269447327 },
        };

        locus_cleanup(poly_free) struct poly b = {0};
        locus_cleanup(poly_free) struct poly cb = {0};
        poly_add_ring(&b, b0, array_len(b0), poly_ring_hole);
        expect(poly_clean(&b, &cb));

        locus_cleanup(poly_free) struct poly ca45 = {0};
        poly_add_ring(&ca45, a45, array_len(a45), poly_ring_outer);
        bool_check_algebra_tol(test_loc_here(), &ca45, &cb,
                bool_fuzz_grid_area_eps(&ca45, &cb, 0.0, 1.0),
                bool_fuzz_area_eps(0.0, 1.0, fmax(poly_area(&ca45), poly_area(&cb))));

        locus_cleanup(poly_free) struct poly ca44 = {0};
        poly_add_ring(&ca44, a44_0, array_len(a44_0), poly_ring_outer);
        poly_add_ring(&ca44, a44_1, array_len(a44_1), poly_ring_outer);
        bool_check_algebra_tol(test_loc_here(), &ca44, &cb,
                bool_fuzz_grid_area_eps(&ca44, &cb, 0.0, 1.0),
                bool_fuzz_area_eps(0.0, 1.0, fmax(poly_area(&ca44), poly_area(&cb))));
    }
}

static void bool_check_wide_poly_valid(struct test_loc loc, const struct poly *p)
{
    test_scope_push(loc, "rings=%zu verts=%zu", p->rings.len, p->verts.len);
    expect_gt(p->rings.len, 0U);
    for (size_t i = 0; i < p->rings.len; ++i) {
        struct poly_ring r = p->rings.v[i];
        expect_le(r.off, p->verts.len);
        expect_le(r.len, p->verts.len - r.off);
        expect_ge(r.len, 3U);
    }
    for (size_t i = 0; i < p->verts.len; ++i)
        expect_f(pt_finite(p->verts.v[i]), "non-finite vert %zu", i);

    locus_cleanup(mesh_free) struct mesh mesh = {0};
    expect(poly_triangulate(p, &mesh));
    expect_gt(mesh.elems.len, 0U);
    expect_eq(mesh.elems.len % 3, 0U);
    test_scope_pop();
}

static void t_bool_wide_coords_regression(void)
{
    // 1. ~1e155 span where raw pt_cross overflows double (> DBL_MAX).
    {
        locus_cleanup(poly_free) struct poly a = {0};
        locus_cleanup(poly_free) struct poly b = {0};
        locus_cleanup(poly_free) struct poly out = {0};
        poly_add_rect(&a, 0.0, 0.0, 1e155, 1e155, poly_ring_outer);
        poly_add_rect(&b, 0.5e155, 0.5e155, 1.5e155, 1.5e155, poly_ring_outer);

        expect(poly_bool(&a, &b, poly_bool_union, &out));
        expect_eq(out.rings.len, 1U);
        expect_eq(out.rings.v[0].role, poly_ring_outer);
        bool_check_wide_poly_valid(test_loc_here(), &out);
        expect(poly_contains(&out, make_pt(0.25e155, 0.25e155)));
        expect(poly_contains(&out, make_pt(1.25e155, 1.25e155)));
        expect(!poly_contains(&out, make_pt(0.25e155, 1.25e155)));

        expect(poly_bool(&a, &b, poly_bool_intersect, &out));
        expect_eq(out.rings.len, 1U);
        bool_check_wide_poly_valid(test_loc_here(), &out);
        expect(poly_contains(&out, make_pt(0.75e155, 0.75e155)));
        expect(!poly_contains(&out, make_pt(0.25e155, 0.25e155)));

        expect(poly_bool(&a, &b, poly_bool_diff, &out));
        expect_eq(out.rings.len, 1U);
        bool_check_wide_poly_valid(test_loc_here(), &out);
        expect(poly_contains(&out, make_pt(0.25e155, 0.25e155)));
        expect(!poly_contains(&out, make_pt(0.75e155, 0.75e155)));
    }

    // 2. Near-DBL_MAX coordinates verifying center snapping and unquantization stay finite.
    {
        locus_cleanup(poly_free) struct poly a = {0};
        locus_cleanup(poly_free) struct poly b = {0};
        locus_cleanup(poly_free) struct poly out = {0};
        poly_add_rect(&a, DBL_MAX * 0.90, DBL_MAX * 0.90,
                DBL_MAX * 0.06, DBL_MAX * 0.06, poly_ring_outer);
        poly_add_rect(&b, DBL_MAX * 0.92, DBL_MAX * 0.92,
                DBL_MAX * 0.06, DBL_MAX * 0.06, poly_ring_outer);

        expect(poly_bool(&a, &b, poly_bool_union, &out));
        expect_eq(out.rings.len, 1U);
        bool_check_wide_poly_valid(test_loc_here(), &out);

        expect(poly_bool(&a, &b, poly_bool_intersect, &out));
        expect_eq(out.rings.len, 1U);
        bool_check_wide_poly_valid(test_loc_here(), &out);

        expect(poly_bool(&a, &b, poly_bool_diff, &out));
        expect_eq(out.rings.len, 1U);
        bool_check_wide_poly_valid(test_loc_here(), &out);
    }

    // 3. Full +/-DBL_MAX box where quantized +/-2^29 * step overflows to +/-Inf before clamp.
    {
        static const struct pt max_box[] = {
            { -DBL_MAX, -DBL_MAX }, { DBL_MAX, -DBL_MAX },
            { DBL_MAX, DBL_MAX }, { -DBL_MAX, DBL_MAX },
        };
        static const struct pt mid_box[] = {
            { -0.5 * DBL_MAX, -0.5 * DBL_MAX }, { 0.5 * DBL_MAX, -0.5 * DBL_MAX },
            { 0.5 * DBL_MAX, 0.5 * DBL_MAX }, { -0.5 * DBL_MAX, 0.5 * DBL_MAX },
        };
        locus_cleanup(poly_free) struct poly a = {0};
        locus_cleanup(poly_free) struct poly b = {0};
        locus_cleanup(poly_free) struct poly out = {0};
        poly_add_ring(&a, max_box, array_len(max_box), poly_ring_outer);
        poly_add_ring(&b, mid_box, array_len(mid_box), poly_ring_outer);

        expect(poly_clean(&a, &out));
        expect_eq(out.rings.len, 1U);
        bool_check_wide_poly_valid(test_loc_here(), &out);

        expect(poly_bool(&a, &b, poly_bool_union, &out));
        expect_eq(out.rings.len, 1U);
        bool_check_wide_poly_valid(test_loc_here(), &out);

        expect(poly_bool(&a, &b, poly_bool_diff, &out));
        expect_eq(out.rings.len, 2U);
        bool_check_wide_poly_valid(test_loc_here(), &out);
    }
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

static bool bool_fuzz_near_poly_edge(const struct poly *p, struct pt q, double eps)
{
    for (size_t i = 0; i < p->rings.len; ++i) {
        struct poly_ring r = p->rings.v[i];
        for (uint32_t j = 0; j < r.len; ++j) {
            struct pt a = p->verts.v[r.off + j];
            struct pt b = p->verts.v[r.off + ((j + 1 == r.len) ? 0 : (j + 1))];
            if (geom_test_pt_seg_dist(q, a, b) <= eps) return true;
        }
    }
    return false;
}

static bool bool_fuzz_eval_op(bool in_a, bool in_b, enum poly_bool_op op)
{
    switch (op)
    {
    case poly_bool_union: { return in_a || in_b; }
    case poly_bool_intersect: { return in_a && in_b; }
    case poly_bool_diff: { return in_a && !in_b; }
    case poly_bool_xor: { return in_a != in_b; }
    default: { return false; }
    }
}

static void bool_fuzz_check_contains(
        struct test_loc loc, struct test_fuzz *fz,
        const struct poly *ca, const struct poly *cb,
        enum poly_bool_op op, const struct poly *out)
{
    struct bbox ba = poly_bounds(ca);
    struct bbox bb = poly_bounds(cb);
    struct bbox u = (ca->rings.len && cb->rings.len) ? bbox_union(ba, bb)
        : (ca->rings.len ? ba : bb);
    if (bbox_empty(u)) return;

    test_scope_push(loc, "op=%u", (unsigned) op);
    double span = fmax(bbox_w(u), bbox_h(u));
    double cscale = fmax(1.0, fmax(fmax(fabs(u.x0), fabs(u.x1)),
            fmax(fabs(u.y0), fabs(u.y1))));
    double eps = fmax(1e-6 * fmax(1.0, span),
            fmax(span / (double) (1LL << 28), 16.0 * DBL_EPSILON * cscale));

    for (size_t s = 0; s < 20; ++s) {
        double fx = (s < 9) ? (((double) (s % 3) + 0.5) / 3.0) : test_fuzz_f64(fz, 0.02, 0.98);
        double fy = (s < 9) ? (((double) (s / 3) + 0.5) / 3.0) : test_fuzz_f64(fz, 0.02, 0.98);
        struct pt q = make_pt(u.x0 + fx * bbox_w(u), u.y0 + fy * bbox_h(u));
        if (bool_fuzz_near_poly_edge(ca, q, eps) ||
            bool_fuzz_near_poly_edge(cb, q, eps) ||
            bool_fuzz_near_poly_edge(out, q, eps))
            continue;

        bool exp_in = bool_fuzz_eval_op(poly_contains(ca, q), poly_contains(cb, q), op);
        bool got_in = poly_contains(out, q);
        expect_eq_f(got_in, exp_in, "q=(%g,%g) op=%u", q.x, q.y, (unsigned) op);
    }
    test_scope_pop();
}

static void bool_fuzz_build_poly(
        struct test_fuzz *fz, struct poly *p,
        double base, double scale, bool *has_nonfinite)
{
    poly_clear(p);

    static constexpr enum poly_ring_role roles[] = {
        poly_ring_auto, poly_ring_outer, poly_ring_hole,
    };

    bool grid_mode = test_fuzz_chance(fz, 1, 2);
    size_t rings = test_fuzz_len(fz, 0, 5);

    for (size_t r = 0; r < rings; ++r) {
        enum poly_ring_role role = roles[test_fuzz_index(fz, array_len(roles))];
        if (grid_mode && test_fuzz_chance(fz, 2, 3)) {
            double x = base + (double) (test_fuzz_irange(fz, -5, 5) * 10) * scale;
            double y = base + (double) (test_fuzz_irange(fz, -5, 5) * 10) * scale;
            double w = (double) (test_fuzz_irange(fz, 1, 6) * 10) * scale;
            double h = (double) (test_fuzz_irange(fz, 1, 6) * 10) * scale;
            poly_add_rect(p, x, y, w, h, role);
            continue;
        }

        uint32_t idx = poly_begin_ring(p, role);
        size_t n = test_fuzz_len(fz, 0, 12);
        for (size_t i = 0; i < n; ++i) {
            struct pt pt = pt_nil();
            if (test_fuzz_chance(fz, 1, 64)) {
                static constexpr double bad[] = { NAN, INFINITY, -INFINITY };
                double v = bad[test_fuzz_index(fz, array_len(bad))];
                double o = test_fuzz_f64(fz, -100.0, 100.0);
                pt = test_fuzz_bool(fz) ? make_pt(v, o) : make_pt(o, v);
                *has_nonfinite = true;
            }
            else if (grid_mode) {
                pt = make_pt(
                        base + (double) (test_fuzz_irange(fz, -10, 10) * 10) * scale,
                        base + (double) (test_fuzz_irange(fz, -10, 10) * 10) * scale);
            }
            else {
                pt = make_pt(
                        base + test_fuzz_f64(fz, -200.0, 200.0) * scale,
                        base + test_fuzz_f64(fz, -200.0, 200.0) * scale);
            }
            arr_push(&p->verts, pt);
            p->rings.v[idx].len++;
        }
    }
}

static void bool_fuzz_check_alias_and_null(
        const struct poly *a, const struct poly *b, enum poly_bool_op op,
        const struct poly *ref, double area_eps)
{
    expect(!poly_bool(a, b, op, nullptr));
    expect(!poly_clean(a, nullptr));

    locus_cleanup(poly_free) struct poly alias_a = poly_clone(a);
    locus_cleanup(poly_free) struct poly alias_b = poly_clone(b);
    expect(poly_bool(&alias_a, b, op, &alias_a));
    expect_eq(alias_a.rings.len, ref->rings.len);
    expect_near(poly_area(&alias_a), poly_area(ref), area_eps);

    expect(poly_bool(a, &alias_b, op, &alias_b));
    expect_eq(alias_b.rings.len, ref->rings.len);
    expect_near(poly_area(&alias_b), poly_area(ref), area_eps);

    locus_cleanup(poly_free) struct poly clean_self = poly_clone(a);
    locus_cleanup(poly_free) struct poly clean_ref = {0};
    expect(poly_clean(&clean_self, &clean_self));
    expect(poly_clean(a, &clean_ref));
    expect_eq(clean_self.rings.len, clean_ref.rings.len);
    expect_near(poly_area(&clean_self), poly_area(&clean_ref), area_eps);
}

static void bool_fuzz_one(
        struct test_fuzz *fz, struct poly *a, struct poly *b, struct poly *out)
{
    uint64_t s_kind = test_fuzz_range(fz, 0, 5);
    double scale = (s_kind == 0) ? 1e-5 : 1.0;
    double base = (s_kind == 1)
        ? test_fuzz_f64(fz, 1e7, 1e9) * (test_fuzz_bool(fz) ? 1.0 : -1.0)
        : 0.0;

    bool bad_in = false;
    bool_fuzz_build_poly(fz, a, base, scale, &bad_in);
    bool_fuzz_build_poly(fz, b, base, scale, &bad_in);

    static constexpr enum poly_bool_op ops[] = {
        poly_bool_union, poly_bool_intersect, poly_bool_diff, poly_bool_xor,
    };
    enum poly_bool_op op = ops[test_fuzz_index(fz, array_len(ops))];

    poly_clear(out);
    poly_add_rect(out, 0.0, 0.0, 10.0, 10.0, poly_ring_outer);

    bool ok = poly_bool(a, b, op, out);
    if (bad_in) {
        expect(!ok);
        expect_eq(out->rings.len, 0U);
        return;
    }

    expect(ok);
    if (!ok) { expect_eq(out->rings.len, 0U); return; }

    double eps = bool_fuzz_area_eps(base, scale, poly_area(out));
    bool check_tri = (out->rings.len > 0 && out->verts.len <= 256);
    bool_check_valid_poly(test_loc_here(), out, check_tri, eps);

    if (test_fuzz_chance(fz, 1, 4))
        bool_fuzz_check_alias_and_null(a, b, op, out, eps);

    if (!test_fuzz_chance(fz, 1, 4)) return;

    locus_cleanup(poly_free) struct poly ca = {0};
    locus_cleanup(poly_free) struct poly cb = {0};
    expect(poly_clean(a, &ca));
    expect(poly_clean(b, &cb));
    if (ca.verts.len > 96 || cb.verts.len > 96) return;

    locus_cleanup(poly_free) struct poly op_out = {0};
    expect(poly_bool(&ca, &cb, op, &op_out));
    double op_eps = bool_fuzz_area_eps(base, scale,
            fmax(poly_area(&ca), poly_area(&cb)));
    double input_eps = bool_fuzz_grid_area_eps(&ca, &cb, base, scale);
    bool_fuzz_check_contains(test_loc_here(), fz, &ca, &cb, op, &op_out);
    bool_check_algebra_tol(test_loc_here(), &ca, &cb, input_eps, op_eps);
}

static void t_bool_fuzz(void)
{
    locus_cleanup(poly_free) struct poly a = {0};
    locus_cleanup(poly_free) struct poly b = {0};
    locus_cleanup(poly_free) struct poly out = {0};

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(256);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        bool_fuzz_one(&fz, &a, &b, &out);
        char err[128] = {0};
        expect_eq(test_stderr_read(err, sizeof(err)), 0U);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case bool_tests[] = {
    test_case(bool_ops_and_algebra),
    test_case(bool_grid_walls_and_pinch),
    test_case(bool_holes_notches_splits_islands),
    test_case(bool_aliasing_scales_degenerates),
    test_case(bool_pinch_tri_regression),
    test_case(bool_snap_round_regression),
    test_case(bool_wide_coords_regression),
    test_fuzz_case(bool_fuzz),
};
