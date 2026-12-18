/* tri_test.c
   Rémi Attab (remi.attab@gmail.com), 04 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void tri_check_centroid(
        const struct poly *poly,
        size_t tri_idx,
        struct pt a,
        struct pt b,
        struct pt c,
        double o)
{
    double max_x = locus_max(fabs(a.x), locus_max(fabs(b.x), fabs(c.x)));
    double max_y = locus_max(fabs(a.y), locus_max(fabs(b.y), fabs(c.y)));
    double coord_scale = locus_max(1.0, locus_max(max_x, max_y));
    double max_edge = locus_max(pt_dist(a, b), locus_max(pt_dist(b, c), pt_dist(c, a)));
    // Anchor centroid at `a` to preserve precision when |coord| is large, and
    // skip sub-precision slivers whose height <= ~8 ULPs where no representable
    // double centroid exists strictly inside all three edges.
    if (max_edge <= 0.0 || (o / max_edge) <= 8.0 * DBL_EPSILON * coord_scale) return;

    struct pt cen = make_pt(
            a.x + ((b.x - a.x) + (c.x - a.x)) / 3.0,
            a.y + ((b.y - a.y) + (c.y - a.y)) / 3.0);
    if (pt_orient(a, b, cen) > 0.0 &&
        pt_orient(b, c, cen) > 0.0 &&
        pt_orient(c, a, cen) > 0.0) {
        expect_f(poly_contains(poly, cen),
                "tri %zu centroid (%g,%g) outside poly", tri_idx, cen.x, cen.y);
    }
}

static void tri_check_valid_mesh(
        struct test_loc loc,
        const struct poly *poly,
        const struct mesh *mesh,
        bool check_area,
        double area_eps,
        bool check_centroids)
{
    test_scope_push(loc, "verts=%zu elems=%zu", mesh->verts.len, mesh->elems.len);
    expect(!mesh->edge_aa);
    expect_gt(mesh->verts.len, 0U);
    expect_gt(mesh->elems.len, 0U);
    expect_eq(mesh->elems.len % 3, 0U);

    struct bbox pb = poly_bounds(poly);
    for (size_t i = 0; i < mesh->verts.len; ++i) {
        struct mesh_vert v = mesh->verts.v[i];
        expect_f(pt_finite(mesh_vert_pt(v)), "non-finite vert %zu", i);
        expect_f(bbox_contains(pb, mesh_vert_pt(v)), "vert %zu outside poly_bounds", i);
        expect_f(f64_all_finite((double) v.u, (double) v.v, (double) v.edge),
                "non-finite uv/edge vert %zu", i);
        expect_near(v.edge, 0.0, 0.0);
        expect_ge_f(v.u, -1e-6f, "vert %zu u=%g", i, v.u);
        expect_le_f(v.u, 1.0f + 1e-6f, "vert %zu u=%g", i, v.u);
        expect_ge_f(v.v, -1e-6f, "vert %zu v=%g", i, v.v);
        expect_le_f(v.v, 1.0f + 1e-6f, "vert %zu v=%g", i, v.v);
    }

    for (size_t i = 0; i < mesh->elems.len; ++i)
        expect_lt_f(mesh->elems.v[i], mesh->verts.len, "elem %zu out of range", i);

    double area_sum = 0.0;
    for (size_t i = 0; i + 2 < mesh->elems.len; i += 3) {
        uint32_t i0 = mesh->elems.v[i];
        uint32_t i1 = mesh->elems.v[i + 1];
        uint32_t i2 = mesh->elems.v[i + 2];
        if (i0 >= mesh->verts.len || i1 >= mesh->verts.len || i2 >= mesh->verts.len)
            continue;

        struct pt a = mesh_vert_pt(mesh->verts.v[i0]);
        struct pt b = mesh_vert_pt(mesh->verts.v[i1]);
        struct pt c = mesh_vert_pt(mesh->verts.v[i2]);
        double o = pt_orient(a, b, c);
        expect_ge_f(o, -1e-9, "inverted tri %zu orient=%g", i / 3, o);
        area_sum += 0.5 * fabs(o);
        if (check_centroids && o > 1e-10) tri_check_centroid(poly, i / 3, a, b, c, o);
    }

    if (check_area) expect_near(area_sum, poly_area(poly), area_eps);
    test_scope_pop();
}

static size_t tri_mesh_hits(const struct mesh *mesh, struct pt q)
{
    size_t hits = 0;
    for (size_t i = 0; i + 2 < mesh->elems.len; i += 3) {
        struct pt a = mesh_vert_pt(mesh->verts.v[mesh->elems.v[i]]);
        struct pt b = mesh_vert_pt(mesh->verts.v[mesh->elems.v[i + 1]]);
        struct pt c = mesh_vert_pt(mesh->verts.v[mesh->elems.v[i + 2]]);
        struct bbox bb = bbox_expand(bbox_expand(bbox_from_pt(a), b), c);
        if (!bbox_contains(bb, q)) continue;
        if (pt_orient(a, b, c) >= 0.0) {
            if (pt_orient(a, b, q) >= 0.0 &&
                pt_orient(b, c, q) >= 0.0 &&
                pt_orient(c, a, q) >= 0.0)
                hits++;
        }
        else if (pt_orient(a, c, q) >= 0.0 &&
                 pt_orient(c, b, q) >= 0.0 &&
                 pt_orient(b, a, q) >= 0.0) {
            hits++;
        }
    }
    return hits;
}


// -----------------------------------------------------------------------------
// convex, pentagram guard, & concave
// -----------------------------------------------------------------------------

static void t_tri_convex_and_pentagram(void)
{
    // Convex rect -> O(n) fan: 4 verts, 2 tris.
    {
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_rect(&p, 10.0, 20.0, 100.0, 50.0, poly_ring_outer);

        locus_cleanup(mesh_free) struct mesh mesh = { .edge_aa = true };
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-9, true);
        expect_eq(mesh.verts.len, 4U);
        expect_eq(mesh.elems.len, 6U);
        for (size_t i = 0; i < mesh.verts.len; ++i) {
            expect_eq(mesh.verts.v[i].u, 0.0f);
            expect_eq(mesh.verts.v[i].v, 0.0f);
        }

        // Planar [0..1] bbox UV bake via mesh_uv().
        mesh_uv(&mesh, (struct mesh_tile) {0});
        expect_near(mesh.verts.v[0].u, 0.0, 1e-6);
        expect_near(mesh.verts.v[0].v, 0.0, 1e-6);
        expect_near(mesh.verts.v[1].u, 1.0, 1e-6);
        expect_near(mesh.verts.v[1].v, 0.0, 1e-6);
        expect_near(mesh.verts.v[2].u, 1.0, 1e-6);
        expect_near(mesh.verts.v[2].v, 1.0, 1e-6);
        expect_near(mesh.verts.v[3].u, 0.0, 1e-6);
        expect_near(mesh.verts.v[3].v, 1.0, 1e-6);

        // Rotated repeating tile UV bake (+pi/2 CW in Y-down):
        // (110, 20) rel (10, 20) = (100, 0) -> lx = 0, ly = -100 -> u = 0, v = -10.
        mesh_uv(&mesh, (struct mesh_tile) {
            .x = 10.0, .y = 20.0, .w = 20.0, .h = 10.0, .angle = (float) (0.5 * M_PI),
        });
        expect_near(mesh.verts.v[0].u, 0.0, 1e-5);
        expect_near(mesh.verts.v[0].v, 0.0, 1e-5);
        expect_near(mesh.verts.v[1].u, 0.0, 1e-5);
        expect_near(mesh.verts.v[1].v, -10.0, 1e-5);

        // Non-finite tile is ignored without corrupting existing UVs.
        mesh_uv(&mesh, (struct mesh_tile) { .x = NAN, .w = 10.0, .h = 10.0 });
        expect_near(mesh.verts.v[1].v, -10.0, 1e-5);
    }

    // Rotated ellipse -> O(n) fan: exact N-2 triangles.
    {
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ellipse(&p, make_pt(200.0, 150.0), 80.0, 40.0, 0.4, 0.25, poly_ring_outer);

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-7, true);
        expect_eq(mesh.elems.len, (mesh.verts.len - 2) * 3);
    }

    // Self-intersecting CW pentagram: every corner has orient > 0, yet Y-reversals == 4 > 2!
    // Must reject the O(n) fan fast-path (a fan from v0 would emit 3 convex-hull-covering tris).
    {
        locus_cleanup(poly_free) struct poly p = {0};
        struct pt star[5] = {0};
        for (size_t i = 0; i < 5; ++i) {
            double a = (double) ((i * 2) % 5) * (2.0 * M_PI / 5.0) + 0.314;
            star[i] = make_pt(100.0 * cos(a), 100.0 * sin(a));
        }
        poly_add_ring(&p, star, 5, poly_ring_outer);

        // Verify all 5 corners are strictly CW convex (so only Y-reversal check catches it!).
        for (size_t i = 0; i < 5; ++i) {
            expect_gt(pt_orient(star[(i + 4) % 5], star[i], star[(i + 1) % 5]), 0.0);
        }

        // Fast-path fan from v0 would make v0 the apex of all 3 triangles.
        // Verify the Y-reversal pentagram guard rejected the fan fast-path!
        locus_cleanup(mesh_free) struct mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, false, 0.0, false);

        size_t v0_uses = 0;
        for (size_t i = 0; i < mesh.elems.len; ++i)
            if (mesh.elems.v[i] == 0U) v0_uses++;
        expect_lt(v0_uses, mesh.elems.len / 3);
    }
}

static void t_tri_concave_shapes(void)
{
    // Deep invading spike (Panel 1 of algos/polygons.html).
    {
        static const struct pt pts[] = {
            { 55.0, 75.0 },
            { 355.0, 75.0 },
            { 355.0, 335.0 },
            { 55.0, 335.0 },
            { 55.0, 255.0 },
            { 275.0, 165.0 }, // Invades triangle(v0, v1, v2)
            { 55.0, 175.0 },
        };
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ring(&p, pts, array_len(pts), poly_ring_auto);

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-8, true);
    }

    // Concave comb with 5 teeth.
    {
        locus_cleanup(poly_free) struct poly p = {0};
        poly_begin_ring(&p, poly_ring_outer);
        poly_push(&p, make_pt(0.0, 0.0));
        for (int i = 0; i < 5; ++i) {
            double x = (double) i * 40.0;
            poly_push(&p, make_pt(x + 20.0, 0.0));
            poly_push(&p, make_pt(x + 20.0, 80.0));
            poly_push(&p, make_pt(x + 30.0, 80.0));
            poly_push(&p, make_pt(x + 30.0, 0.0));
        }
        poly_push(&p, make_pt(220.0, 0.0));
        poly_push(&p, make_pt(220.0, 120.0));
        poly_push(&p, make_pt(0.0, 120.0));

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-8, true);
    }

    // Spiral corridor (CCW caller winding to verify auto-reversal).
    {
        static const struct pt spiral[] = {
            { 0.0, 0.0 },
            { 0.0, 200.0 },
            { 200.0, 200.0 },
            { 200.0, 20.0 },
            { 40.0, 20.0 },
            { 40.0, 160.0 },
            { 160.0, 160.0 },
            { 160.0, 60.0 },
            { 80.0, 60.0 },
            { 80.0, 120.0 },
            { 120.0, 120.0 },
            { 120.0, 80.0 },
            { 140.0, 80.0 },
            { 140.0, 140.0 },
            { 60.0, 140.0 },
            { 60.0, 40.0 },
            { 180.0, 40.0 },
            { 180.0, 180.0 },
            { 20.0, 180.0 },
            { 20.0, 0.0 },
        };
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ring(&p, spiral, array_len(spiral), poly_ring_auto);

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-7, true);
    }
}


// -----------------------------------------------------------------------------
// holes, islands, & Morton Z-order
// -----------------------------------------------------------------------------

static void t_tri_holes_and_islands(void)
{
    // Two side-by-side holes (left hole's +X ray hits right hole!).
    {
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_rect(&p, 0.0, 0.0, 300.0, 200.0, poly_ring_outer);

        static const struct pt hole_left[] = {
            { 40.0, 60.0 }, { 100.0, 60.0 }, { 120.0, 100.0 },
            { 100.0, 140.0 }, { 40.0, 140.0 },
        };
        static const struct pt hole_right[] = {
            { 170.0, 50.0 }, { 230.0, 50.0 }, { 250.0, 100.0 },
            { 230.0, 150.0 }, { 170.0, 150.0 },
        };
        poly_add_ring(&p, hole_left, array_len(hole_left), poly_ring_hole);
        poly_add_ring(&p, hole_right, array_len(hole_right), poly_ring_hole);

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-7, true);
    }

    // Two vertically stacked holes both bridging to the SAME outer vertex M=(200, 0).
    {
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_rect(&p, 0.0, 0.0, 200.0, 200.0, poly_ring_auto);
        poly_add_rect(&p, 40.0, 20.0, 100.0, 50.0, poly_ring_auto);
        poly_add_rect(&p, 40.0, 110.0, 100.0, 50.0, poly_ring_auto);

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-7, true);
    }

    // Hole sharing a vertex with outer boundary (K == M).
    {
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_rect(&p, 0.0, 0.0, 100.0, 100.0, poly_ring_outer);
        static const struct pt hole[] = {
            { 30.0, 30.0 }, { 100.0, 50.0 }, { 30.0, 70.0 },
        };
        poly_add_ring(&p, hole, array_len(hole), poly_ring_hole);

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-7, true);
    }

    // 3 holes: leftmost hole's visibility wedge spans two closer holes on right.
    {
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_rect(&p, 0.0, 0.0, 400.0, 300.0, poly_ring_outer);
        poly_add_rect(&p, 29.0, 174.0, 52.0, 48.0, poly_ring_hole);
        poly_add_ellipse(&p, make_pt(145.0, 110.0), 16.0, 12.0, 0.2, 0.5, poly_ring_hole);
        poly_add_ellipse(&p, make_pt(235.0, 117.0), 22.0, 14.0, 0.2, 0.5, poly_ring_hole);

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-6, true);
    }

    // 4-level nesting with mixed caller windings: outer (CCW) -> hole (CW) -> island (CCW) -> hole (CW).
    {
        static const struct pt ccw_outer[] = {
            { 0.0, 0.0 }, { 0.0, 400.0 }, { 400.0, 400.0 }, { 400.0, 0.0 },
        };
        static const struct pt ccw_island[] = {
            { 100.0, 100.0 }, { 100.0, 300.0 }, { 300.0, 300.0 }, { 300.0, 100.0 },
        };
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ring(&p, ccw_outer, array_len(ccw_outer), poly_ring_auto);
        poly_add_rect(&p, 40.0, 40.0, 320.0, 320.0, poly_ring_auto);   // CW hole
        poly_add_ring(&p, ccw_island, array_len(ccw_island), poly_ring_auto);
        poly_add_rect(&p, 150.0, 150.0, 100.0, 100.0, poly_ring_auto); // CW hole-in-island

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-6, true);
    }
}

static void t_tri_large_morton(void)
{
    // Curved room + two elliptical holes (> 200 vertices -> Morton Z-order path).
    locus_cleanup(poly_free) struct poly p = {0};
    poly_begin_ring(&p, poly_ring_outer);
    poly_push(&p, make_pt(100.0, 100.0));
    poly_bulge_to(&p, make_pt(500.0, 100.0), 0.45, 0.1);
    poly_quad_to(&p, make_pt(560.0, 260.0), make_pt(500.0, 420.0), 0.1);
    poly_cubic_to(&p, make_pt(360.0, 480.0), make_pt(220.0, 380.0), make_pt(100.0, 420.0), 0.1);
    poly_add_ellipse(&p, make_pt(220.0, 260.0), 65.0, 40.0, 0.3, 0.05, poly_ring_hole);
    poly_add_ellipse(&p, make_pt(380.0, 260.0), 55.0, 45.0, -0.25, 0.05, poly_ring_hole);

    expect_gt(p.verts.len, 100U);

    locus_cleanup(mesh_free) struct mesh mesh = {0};
    expect(poly_triangulate(&p, &mesh));
    tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-5, true);
}


// -----------------------------------------------------------------------------
// degeneracies, huge world coords, & 3-pass recovery
// -----------------------------------------------------------------------------

static void t_tri_degenerates_and_recovery(void)
{
    locus_cleanup(mesh_free) struct mesh mesh = {0};

    // Null & empty.
    expect(!poly_triangulate(nullptr, &mesh));
    {
        locus_cleanup(poly_free) struct poly p = {0};
        arr_push(&mesh.verts, (struct mesh_vert) { .x = 1.0, .y = 1.0 });
        arr_push(&mesh.elems, 0U);
        mesh.edge_aa = true;
        expect(!poly_triangulate(&p, &mesh));
        expect_eq(mesh.verts.len, 0U);
        expect_eq(mesh.elems.len, 0U);
        expect(!mesh.edge_aa);

        // < 3 vertices & zero-area collinear ring.
        poly_push(&p, make_pt(0.0, 0.0));
        poly_push(&p, make_pt(10.0, 0.0));
        poly_push(&p, make_pt(20.0, 0.0));
        expect(!poly_triangulate(&p, &mesh));

        // NaN vertex rejected cleanly.
        poly_clear(&p);
        poly_add_rect(&p, 0.0, 0.0, 50.0, 50.0, poly_ring_outer);
        p.verts.v[1].y = NAN;
        expect(!poly_triangulate(&p, &mesh));
    }

    // Collinear spikes & consecutive duplicate vertices stripped cleanly.
    {
        static const struct pt pts[] = {
            { 0.0, 0.0 },
            { 0.0, 0.0 },
            { 50.0, 0.0 },
            { 120.0, 0.0 }, // Collinear spike out to 120 and back to 100
            { 100.0, 0.0 },
            { 100.0, 100.0 },
            { 50.0, 100.0 },
            { 0.0, 100.0 },
            { 0.0, 0.0 },
        };
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ring(&p, pts, array_len(pts), poly_ring_outer);
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-8, true);
    }

    // Stray uncontained hole alone -> false; with valid outer -> outer triangulates cleanly.
    {
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_rect(&p, 200.0, 200.0, 40.0, 40.0, poly_ring_hole);
        expect(!poly_triangulate(&p, &mesh));

        poly_add_rect(&p, 0.0, 0.0, 100.0, 100.0, poly_ring_outer);
        expect(poly_triangulate(&p, &mesh));
        expect_eq(mesh.elems.len, 6U);
        double area_sum = 0.0;
        for (size_t i = 0; i + 2 < mesh.elems.len; i += 3) {
            area_sum += 0.5 * fabs(pt_orient(
                    mesh_vert_pt(mesh.verts.v[mesh.elems.v[i]]),
                    mesh_vert_pt(mesh.verts.v[mesh.elems.v[i + 1]]),
                    mesh_vert_pt(mesh.verts.v[mesh.elems.v[i + 2]])));
        }
        expect_near(area_sum, 10000.0, 1e-7);
    }

    // Huge ~2^31 world coordinates preserve exact untouched doubles in out->verts.
    {
        double base = (double) (1ULL << 31);
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_rect(&p, base, base, 200.0, 120.0, poly_ring_outer);
        poly_add_rect(&p, base + 40.0, base + 30.0, 50.0, 40.0, poly_ring_hole);
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-3, true);
        expect(pt_eq(mesh_vert_pt(mesh.verts.v[0]), make_pt(base, base)));
    }

    // Asymmetric self-intersecting bowtie triggers recovery and terminates cleanly.
    {
        static const struct pt bowtie[] = {
            { 0.0, 0.0 },
            { 140.0, 100.0 },
            { 100.0, 0.0 },
            { 0.0, 60.0 },
        };
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ring(&p, bowtie, array_len(bowtie), poly_ring_outer);
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, false, 0.0, false);
    }
}

static void t_tri_precision_and_bridging_regression(void)
{
    // 1. Sub-precision 1-ULP and 2-ULP adjacent holes near 2^31 must triangulate
    //    cleanly without spurious centroid containment failures.
    {
        double base = (double) (1ULL << 31);
        double y_top_1ulp = nextafter(base + 100.0, INFINITY);
        double y_top_2ulp = nextafter(y_top_1ulp, INFINITY);
        double hole2_ys[2] = { y_top_1ulp, y_top_2ulp };
        for (size_t i = 0; i < array_len(hole2_ys); ++i) {
            locus_cleanup(poly_free) struct poly p = {0};
            poly_add_rect(&p, base, base, 400.0, 300.0, poly_ring_outer);
            poly_add_rect(&p, base + 55.0, base + 60.0, 40.0, 40.0, poly_ring_hole);
            poly_add_rect(&p, base + 145.0, hole2_ys[i], 40.0, 40.0, poly_ring_hole);

            locus_cleanup(mesh_free) struct mesh mesh = {0};
            expect(poly_triangulate(&p, &mesh));
            tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-3, true);
        }
    }

    // 2. Tiny disjoint triangles far apart inside a large bounding span must
    //    scale their minimum-area check per ring instead of global span.
    {
        static const struct pt tri_a[] = {
            { 20.0, 20.0 }, { 20.0 + 1e-7, 20.0 }, { 20.0, 20.0 + 1e-7 },
        };
        static const struct pt tri_b[] = {
            { 30.0, 30.0 }, { 30.0 + 1e-7, 30.0 }, { 30.0, 30.0 + 1e-7 },
        };
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ring(&p, tri_a, array_len(tri_a), poly_ring_outer);
        poly_add_ring(&p, tri_b, array_len(tri_b), poly_ring_outer);

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        expect_eq(mesh.elems.len, 6U);
        expect_near(poly_area(&p), 1e-14, 1e-18);
    }

    // 3. Auto-role hole sharing a topmost pinch vertex with a 1e-8 Y-step sliver
    //    must find a valid interior point from a taller Y-slab.
    {
        static const struct pt outer[] = {
            { -90.0, -90.0 }, { 90.0, -90.0 }, { 90.0, 90.0 }, { -90.0, 90.0 },
        };
        static const struct pt hole[] = {
            { -90.0, -90.0 }, { -89.999999, -90.0 + 1e-8 }, { -40.0, 0.0 }, { -90.0, 0.0 },
        };
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ring(&p, outer, array_len(outer), poly_ring_auto);
        poly_add_ring(&p, hole, array_len(hole), poly_ring_auto);

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-4, true);
        expect(!poly_contains(&p, make_pt(-70.0, -20.0)));
    }

    // 4. Multiple holes and an outer reflex corner aligned along a quantized
    //    slope: bridge visibility tightening avoids overlapping earlier bridges.
    {
        static const struct pt outer[] = {
            { -64.705882338439613, -88.23529412924831 },
            { 64.705882338439613, 41.176470547630917 },
            { 29.411764726184542, 21.92513366821906 },
            { 29.411764726184542, 64.705882387744929 },
            { -64.705882338439613, 100.0 },
        };
        static const struct pt hole1[] = {
            { 5.8823529846811586, 9.0909090819444885 },
            { 5.8823529846811586, 17.647058806127536 },
            { 17.647058855432848, 17.647058806127536 },
            { 17.647058855432848, 15.508021375081774 },
        };
        static const struct pt hole2[] = {
            { -29.411764726184542, -10.16042779746737 },
            { -29.411764726184542, 17.647058806127536 },
            { -5.8823528860705326, 17.647058806127536 },
            { -5.8823528860705326, 2.6737967888072024 },
        };
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ring(&p, outer, array_len(outer), poly_ring_outer);
        poly_add_ring(&p, hole1, array_len(hole1), poly_ring_hole);
        poly_add_ring(&p, hole2, array_len(hole2), poly_ring_hole);

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-4, true);
    }

    // 5. Narrow 1e-7 pinch corridor turning into a concave pocket: earcut must
    //    reject invading convex sliver tips and split-diagonal must keep CW area.
    {
        static const struct pt ring16[] = {
            { -100.0000000372529, -100.0 },
            { 60.000000018626451, -70.000000018626451 },
            { 80.000000037252903, -90.000000037252903 },
            { 30.000000037252903, 40.000000037252903 },
            { 14.000000022351742, 13.999999966472387 },
            { -20.000000055879354, -20.000000018626451 },
            { -30.000000018626451, -20.000000018626451 },
            { -30.000000018626451, -30.000000074505806 },
            { -29.999999925494194, -29.999999981373549 },
            { -19.999999962747097, -29.999999981373549 },
            { -19.999999962747097, -20.000000018626451 },
            { 13.999999929219484, 13.99999987334013 },
            { -50.000000037252903, -90.000000037252903 },
            { -89.999999981373549, -90.000000037252903 },
            { -39.999999981373549, -40.000000037252903 },
            { -39.999999981373549, -39.999999944120646 },
        };
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ring(&p, ring16, array_len(ring16), poly_ring_outer);

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-4, false);
    }

    // 6. Hole and outer wall separated by 1e-7 across a bridge vertex must not
    //    split off an inverted negative-area hole loop during Pass 2 recovery.
    {
        static const struct pt outer[] = {
            { -100.0000000372529, -100.0 },
            { 80.000000037252903, -90.000000037252903 },
            { 30.000000037252903, 40.000000037252903 },
            { 14.000000022351742, 13.999999966472387 },
            { -10.0, -9.999999962747097 },
            { -30.000000018626451, -9.999999962747097 },
            { -30.000000018626451, -29.999999981373549 },
            { 19.999999981373549, -29.999999981373549 },
            { 19.999999981373549, -40.000000037252903 },
            { -19.230769239366055, -40.000000037252903 },
            { -50.000000037252903, -90.000000037252903 },
            { -89.999999981373549, -90.000000037252903 },
            { -39.999999981373549, -40.000000037252903 },
            { -39.999999981373549, -39.999999944120646 },
        };
        static const struct pt hole[] = {
            { -9.9999999068677425, -9.999999962747097 },
            { 13.999999929219484, 13.99999987334013 },
            { -0.76923076063394547, -9.999999962747097 },
        };
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ring(&p, outer, array_len(outer), poly_ring_outer);
        poly_add_ring(&p, hole, array_len(hole), poly_ring_hole);

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-4, false);
    }

    // 7. Disjoint near-collinear outer edge aligned along a diagonal bridge must
    //    not false-cross in geom_segs_strict_cross() and pull M left of K.
    {
        static const struct pt outer[] = {
            { -59.99999996740371, 79.999999976716936 },
            { 4.9999999860301614, 15.000000023283064 },
            { -2.0, 0.0 },
            { -10.0, -32.35 },
            { 49.99999996740371, -50.000000018626451 },
            { 49.99999996740371, -29.999999958090484 },
            { 60.000000041909516, -40.00000003259629 },
            { 55.0, 10.0 },
            { 90.0, 89.999999962747097 },
        };
        static const struct pt hole[] = {
            { 3.7252902984619141e-08, 0.0 },
            { 6.6666666651144624, 13.333333344198763 },
            { 20.000000009313226, 0.0 },
        };
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ring(&p, outer, array_len(outer), poly_ring_outer);
        poly_add_ring(&p, hole, array_len(hole), poly_ring_hole);

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-4, true);
    }

    // 8. Reverse-wound pinch loop matching a candidate ear's corner rays must
    //    reject the empty ear in tri_pinch_invades_corner() instead of double-emitting.
    {
        static const struct pt corridor[] = {
            { 0.0, 0.0 }, { 0.0, 2.0 }, { 4.0, 10.0 }, { 1.0, 10.0 }, { 0.0, 10.0 },
            { 0.0, 9.0 }, { 1.0, 10.0 }, { 4.0, 10.0 }, { 0.0, 2.0 }, { -5.0, 3.0 },
        };
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ring(&p, corridor, array_len(corridor), poly_ring_outer);

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-6, true);
    }

    // 9. Minimized 7-ring touching-hole chain from bool_fuzz (exposes reverse-wound
    //    pinch corridor in tri_pinch_invades_corner() after hole bridging).
    {
        static const struct pt outer[] = {
            { -70.000000006984919, -69.99999999650754 },
            { -15.51886791467693, -60.094339622861163 },
            { -70.000000006984919, 79.999999968567863 },
            { -70.000000006984919, -40.00000000349246 },
            { -50.000000011641532, -40.00000000349246 },
            { -50.000000011641532, -40.666666630267478 },
            { -58.51851851713878, -46.913580225800729 },
            { -70.000000006984919, -45.000000002328306 },
        };
        static const struct pt h1[] = {
            { -49.090909150175072, -40.00000000349246 },
            { -49.999999937135726, -40.00000000349246 },
            { -35.223880648793681, -26.865671730631572 },
            { -36.694214954810633, -30.909090867287226 },
        };
        static const struct pt h2[] = {
            { -46.666666654249035, -40.00000000349246 },
            { -37.757009356804886, -33.831775714915295 },
            { -40.000000013969839, -40.00000000349246 },
        };
        static const struct pt h3[] = {
            { -40.000000461004674, -49.999999926658347 },
            { -40.000000013969839, -49.999999926658347 },
            { -40.000000013969839, -50.000000001164153 },
        };
        static const struct pt h4[] = {
            { -50.000000011641532, -48.333333359720804 },
            { -40.000000461004674, -49.999999926658347 },
            { -50.000000011641532, -49.999999926658347 },
        };
        static const struct pt h5[] = {
            { -50.000000011641532, -42.307692322109901 },
            { -50.000000011641532, -48.333333359720804 },
            { -57.014925415391353, -47.164179163015405 },
        };
        static const struct pt h6[] = {
            { -50.000000011641532, -40.666666630267478 },
            { -49.090909150175072, -40.00000000349246 },
            { -46.666666654249035, -40.00000000349246 },
            { -50.000000011641532, -42.307692322109901 },
        };
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ring(&p, outer, array_len(outer), poly_ring_outer);
        poly_add_ring(&p, h1, array_len(h1), poly_ring_hole);
        poly_add_ring(&p, h2, array_len(h2), poly_ring_hole);
        poly_add_ring(&p, h3, array_len(h3), poly_ring_hole);
        poly_add_ring(&p, h4, array_len(h4), poly_ring_hole);
        poly_add_ring(&p, h5, array_len(h5), poly_ring_hole);
        poly_add_ring(&p, h6, array_len(h6), poly_ring_hole);

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-4, true);
    }

    // 10. Near-collinear reflex outer vertex within ~1e-9 of hole K along
    //     candidate bridge (K, M): tri_orient_tol() endpoint clamp catches it
    //     so bridge does not skim past the narrow notch and cause earcut failure.
    {
        static const struct pt outer[] = {
            { -90.000000013969839, -89.999999962747097 },
            { 70.000000027939677, -89.999999962747097 },
            { 90.0, 89.999999962747097 },
            { 29.999999995343387, 29.999999958090484 },
            { 27.14285715483129, 29.999999958090484 },
            { 27.894736896269023, 27.89473685901612 },
            { 10.000000023283064, 10.000000074505806 },
            { 14.999999972060323, 29.999999958090484 },
            { -90.000000013969839, 89.999999962747097 },
        };
        static const struct pt hole[] = {
            { -20.000000023283064, -19.999999972060323 },
            { -20.000000023283064, 24.999999832361937 },
            { 9.9999999348074198, 9.9999999860301614 },
        };
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ring(&p, outer, array_len(outer), poly_ring_outer);
        poly_add_ring(&p, hole, array_len(hole), poly_ring_hole);

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-4, true);
    }

    // 11. Collinear outer vertex (80, 80) falling 1 ULP outside reflex-scan
    //     triangle (K, I, M) followed by (0, 80) left of K.x: tighten_vis must
    //     not treat endpoint touching as a crossing and jump backward left of K.
    {
        static const struct pt outer[] = {
            { -70.000000041909516, -90.000000013969839 },
            { 70.000000027939677, -90.000000013969839 },
            { 90.0, 90.0 },
            { 80.000000013969839, 80.000000013969839 },
            { 3.7252902984619141e-08, 80.000000013969839 },
            { -16.666666665114462, 29.999999995343387 },
        };
        static const struct pt hole[] = {
            { 14.000000017695129, 29.999999995343387 },
            { 20.000000009313226, 60.000000041909516 },
            { 29.999999995343387, 29.999999995343387 },
        };
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ring(&p, outer, array_len(outer), poly_ring_outer);
        poly_add_ring(&p, hole, array_len(hole), poly_ring_hole);

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-4, true);
    }

    // 12. 1-ULP near-collinear reflex vertex (50, 50) along bridge (K=(20,20), M=(100,100)):
    //     tighten_vis must not let geom_segs_strict_cross jump past (50,50) onto
    //     x == K.x ((20, 50) -> (20, 28.33)), slicing over hole edge (20, 20)->(20, 28).
    {
        static const struct pt outer[] = {
            { -29.999999981373549, -40.000000037252903 },
            { 19.999999972060323, -40.000000037252903 },
            { 19.999999972060323, -25.833333265036345 },
            { 64.070351775735617, -22.160803982988 },
            { 99.999999981373549, 100.0 },
            { 49.999999944120646, 49.999999962747097 },
            { 19.999999972060323, 49.999999962747097 },
            { 19.999999972060323, 28.333333302289248 },
            { 12.857142835855484, 19.999999990686774 },
            { 4.2857142724096775, 10.0 },
            { -10.0, -6.6666666232049465 },
            { -10.0, 10.0 },
            { -29.999999981373549, 10.0 },
        };
        static const struct pt hole[] = {
            { -10.0, -9.9999999813735485 },
            { -10.0, -8.0000000167638063 },
            { 5.0000000279396772, 10.0 },
            { 13.33333333954215, 19.999999990686774 },
            { 19.999999972060323, 28.000000016763806 },
            { 19.999999972060323, 19.999999990686774 },
        };
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ring(&p, outer, array_len(outer), poly_ring_outer);
        poly_add_ring(&p, hole, array_len(hole), poly_ring_hole);

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-4, true);
    }

    // 13. Touching holes + multiple bridges converging on shared vertex (20, 20):
    //     tri_pick_local_copy() must select the narrowest enclosing sector rather
    //     than the first wide touching corner so bridges stay angularly ordered.
    {
        static const struct pt outer[] = {
            { -79.999999981373549, 40.000000062088176 },
            { -79.303797427636908, -79.999999981373549 },
            { 90.000000010348032, -40.000000022765661 },
            { 100.0, 40.000000062088176 },
            { 100.0, 100.0 },
            { -69.99999999172158, 100.0 },
            { -47.721518942701159, 65.569620219828181 },
            { -35.789473759860059, 40.000000062088176 },
            { -40.000000022765661, 40.000000062088176 },
            { -43.529411744375047, 40.000000062088176 },
        };
        static const struct pt hole_r1[] = {
            { 19.999999998965198, 19.999999998965198 },
            { 24.000000095408822, 25.333333488829709 },
            { 40.000000062088176, 40.000000062088176 },
            { 43.846153930052481, 33.846153856581473 },
            { 13.07692315397609, 3.0769230805050869 },
            { 10.454545505297832, 7.2727272010436561 },
        };
        static const struct pt hole_r2[] = {
            { -40.000000022765661, 40.000000062088176 },
            { -30.000000033113693, 29.999999988617169 },
            { 19.999999998965198, 29.999999988617169 },
            { 19.999999998965198, 19.999999998965198 },
            { -23.636363676062437, 19.999999998965198 },
            { -24.872727334616009, 19.19999997967647 },
            { -25.454545492362797, 19.999999998965198 },
            { -30.000000033113693, 19.999999998965198 },
            { -30.000000033113693, 26.249999961065541 },
        };
        static const struct pt hole_r10[] = {
            { -23.404255282402424, 17.18085113838513 },
            { -22.0000000078645, 18.000000034562415 },
            { -22.857142897647996, 16.428571389322833 },
        };
        static const struct pt hole_r9[] = {
            { -29.550561798369039, 13.595505635813343 },
            { -29.199999930005937, 13.800000017115639 },
            { -26.499999990635033, 9.7500000242402578 },
            { -27.014925364299891, 8.8059701585515118 },
        };
        static const struct pt hole_r8[] = {
            { -31.428571544025864, 17.142857228597951 },
            { -30.410958878239519, 15.616438313737467 },
            { -30.567010301624009, 15.515463956992301 },
        };
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ring(&p, outer, array_len(outer), poly_ring_outer);
        poly_add_ring(&p, hole_r1, array_len(hole_r1), poly_ring_hole);
        poly_add_ring(&p, hole_r2, array_len(hole_r2), poly_ring_hole);
        poly_add_ring(&p, hole_r10, array_len(hole_r10), poly_ring_hole);
        poly_add_ring(&p, hole_r9, array_len(hole_r9), poly_ring_hole);
        poly_add_ring(&p, hole_r8, array_len(hole_r8), poly_ring_hole);

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-4, true);
    }

    // 14. Near-collinear reflex hole corner ending in a ~1e-9 micro-bridge
    //     to (50, 10): vertex-anchored tri_turn_orient() preserves the -8.67e-19
    //     reflex turn in tri_locally_inside() instead of cancelling to 0.0.
    {
        static const struct pt outer[] = {
            { -51.42857143111496, 81.428571473337527 },
            { -29.999999932850862, -80.0 },
            { 9.9999999808648425, -40.000000007121876 },
            { 9.9999999808648425, -1.4243757284759795e-08 },
            { 50.000000052905385, -1.4243757284759795e-08 },
            { 50.000000052905385, 9.9999999443945633 },
            { 89.99999996662109, -29.999999969321138 },
            { 89.99999996662109, 90.000000009313226 },
            { 29.999999977303904, 90.000000009313226 },
        };
        static const struct pt hole1[] = {
            { 29.999999977303904, 30.000000019996044 },
            { 31.11111110141092, 28.888888895889025 },
            { 30.90909090422441, 28.636363550452863 },
        };
        static const struct pt hole2[] = {
            { 32.608695608362282, 26.086956533827269 },
            { 32.99999995697916, 26.99999996115837 },
            { 49.999999973742966, 10.000000023556982 },
            { 43.333333308263278, 10.000000023556982 },
        };
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ring(&p, outer, array_len(outer), poly_ring_outer);
        poly_add_ring(&p, hole1, array_len(hole1), poly_ring_hole);
        poly_add_ring(&p, hole2, array_len(hole2), poly_ring_hole);

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-4, true);
    }

    // 15. Micro-step outer corner (60, -70) preceded by a long prior hole bridge
    //     along x + y = -10: tri_turn_orient() preserves the -8.67e-19 reflex
    //     turn at the copied bridge node so trailing holes split cleanly.
    {
        static const struct pt outer[] = {
            { -100.00000001862645, 29.999999981373549 },
            { -80.0, -79.999999981373549 },
            { -60.000000074505806, -100.0 },
            { -59.999999981373549, -59.999999962747097 },
            { -30.0, -59.999999962747097 },
            { -20.000000037252903, -50.0 },
            { 29.999999962747097, -50.0 },
            { 29.999999962747097, -40.000000037252903 },
            { 59.999999944120646, -69.999999925494194 },
            { 60.000000037252903, -70.000000018626451 },
            { 30.454545449465513, 30.454545468091965 },
            { 10.000000037252903, 100.0 },
            { -89.99999986961484, 89.999999944120646 },
        };
        static const struct pt hole_r5[] = {
            { -6.1111111380159855, -6.111111119389534 },
            { -5.0, -5.000000074505806 },
            { -2.5000000558793545, -7.5000000186264515 },
        };
        static const struct pt hole_r3[] = {
            { -47.999999970197678, 9.999999962747097 },
            { -20.000000037252903, 9.999999962747097 },
            { -10.000000074505806, 0.0 },
            { -13.333333395421505, -3.333333320915699 },
            { -20.000000037252903, -0.76923081651329994 },
        };
        static const struct pt hole_r2[] = {
            { -60.000000074505806, 14.615384582430124 },
            { -60.000000074505806, 50.0 },
            { -50.000000018626451, 40.000000037252903 },
            { -50.000000018626451, 28.000000026077032 },
            { -27.272727265954018, 17.272727284580469 },
            { -50.000000018626451, 10.769230779260397 },
        };
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ring(&p, outer, array_len(outer), poly_ring_outer);
        poly_add_ring(&p, hole_r5, array_len(hole_r5), poly_ring_hole);
        poly_add_ring(&p, hole_r3, array_len(hole_r3), poly_ring_hole);
        poly_add_ring(&p, hole_r2, array_len(hole_r2), poly_ring_hole);

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-4, true);
    }

    // 16. Antiparallel 1-grid-unit hairline spike from snap-rounded boolean union
    //     (id:000000): O(1) edges (30,30)->(52.86,7.14)->(30,30) with ~1e-9 chord
    //     cancel to 0.0 in naive u.x*v.y - u.y*v.x at -O1 without FMA. Kahan's
    //     FMA determinant in tri_turn_orient() preserves the exact +8.67e-19 turn.
    {
        static const struct pt outer[] = {
            { -90.0, -90.0 },
            { 30.000000009313226, -39.999999981373549 },
            { 30.000000009313226, 29.999999920837581 },
            { 52.85714291036129, 7.1428571082651615 },
            { 25.55555553175509, 34.444444486871362 },
            { 25.55555553175509, 34.444444398395717 },
            { 29.999999920837581, 30.000000009313226 },
            { 20.000000023283064, 30.000000009313226 },
            { 20.000000023283064, 20.000000023283064 },
            { 9.9999999487772584, 20.000000023283064 },
            { 19.99999993480742, 30.000000009313226 },
            { 10.000000037252903, 30.000000009313226 },
            { 10.000000037252903, 49.999999892897904 },
            { 24.999999972060323, 35.000000046566129 },
            { -21.250000018626451, 81.250000037252903 },
            { 10.000000037252903, 88.461538525298238 },
            { 10.000000037252903, 90.000000013969839 },
            { 16.666666665114462, 90.000000013969839 },
            { 59.99999996740371, 100.0 },
            { -33.750000023283064, 93.750000041909516 },
            { -39.999999981373549, 100.0 },
            { -41.886792471632361, 93.207547194324434 },
            { -90.0, 90.000000013969839 },
            { -46.779660978354514, 75.59322034008801 },
            { -46.84931502211839, 75.342465764842927 },
            { -46.363636464811862, 75.454545472748578 },
            { -3.7252902984619141e-08, 59.99999996740371 },
            { 9.9999998603016138, 50.000000069849193 },
            { -49.740259717218578, 64.935064986348152 },
            { -90.0, -80.000000013969839 },
            { -49.99999996740371, -39.999999981373549 },
            { -39.999999981373549, -39.999999981373549 },
        };
        static const struct pt hole[] = {
            { 9.9999999487772584, 9.9999999487772584 },
            { 9.9999999487772584, 10.000000037252903 },
            { 10.000000037252903, 10.000000037252903 },
        };
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ring(&p, outer, array_len(outer), poly_ring_outer);
        poly_add_ring(&p, hole, array_len(hole), poly_ring_hole);

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-4, true);
    }

    // 17. Strictly simple all-integer polygon whose only two initial ears
    //     (30,9) and (4,6) expose two exact zero-turn 180-deg spikes (0,0) and
    //     (40,0), stalling all ear/crossing/diagonal passes even in exact
    //     arithmetic; safety-net recovery must drop a zero-turn spike rather
    //     than reflex corner (20,20) (which would invent +400 phantom area).
    {
        static const struct pt outer[] = {
            { 30.0, 9.0 },
            { 40.0, 0.0 },
            { 18.0, 22.0 },
            { 10.0, 10.0 },
            { 4.0, 6.0 },
            { 0.0, 0.0 },
            { 20.0, 20.0 },
        };
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ring(&p, outer, array_len(outer), poly_ring_outer);

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-9, true);
    }

    // 18. Hole rightmost vertex K touching the interior of a diagonal outer
    //     edge (P -> Q) at rational coordinates whose normalized ray intersection
    //     rounds 1-2 ULPs left of K.x: tri_find_hole_edge_touch() must splice K
    //     into (P -> Q) instead of returning tri_nil and silently dropping the hole.
    {
        static const struct pt c0_outer[] = {
            { 100.0, 0.0 }, { 10.0, 70.0 }, { 0.0, 0.0 },
        };
        static const struct pt c0_hole[] = {
            { 20.0, 20.0 }, { 20.0, 40.0 }, { 430.0 / 7.0, 30.0 },
        };
        static const struct pt c1_outer[] = {
            { 80.0, 0.0 }, { 10.0, 90.0 }, { 0.0, 0.0 },
        };
        static const struct pt c1_hole[] = {
            { 15.0, 20.0 }, { 15.0, 45.0 }, { 163.0 / 3.0, 33.0 },
        };
        const struct {
            const struct pt *outer;
            const struct pt *hole;
        } cases[] = {
            { c0_outer, c0_hole },
            { c1_outer, c1_hole },
        };
        for (size_t i = 0; i < array_len(cases); ++i) {
            locus_cleanup(poly_free) struct poly p = {0};
            poly_add_ring(&p, cases[i].outer, 3, poly_ring_outer);
            poly_add_ring(&p, cases[i].hole, 3, poly_ring_hole);

            locus_cleanup(mesh_free) struct mesh mesh = {0};
            expect(poly_triangulate(&p, &mesh));
            tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-6, true);
        }
    }

    // 19. AFL++ round 1 (tri_fuzz id:000000): hairline polygon near 2^31 whose
    //     half_span / 2^30 is smaller than world double ULP; poly_clean() must
    //     use a power-of-2 ULP-safe bool_grid so unquantization stays 0-ULP exact
    //     and does not fold edges or invert centroid containment.
    {
        static const struct pt pts[] = {
            { 2147483897.0196061, 2147483897.019608 },
            { 2147483896.9525871, 2147483308.8944631 },
            { 2147483897.0195827, 2147483459.6416781 },
            { 2147483897.0196061, 2147483897.019608 },
            { 2147483897.0193462, 2147483308.7846918 },
            { 2147483897.019608, 2147483897.019608 },
        };
        locus_cleanup(poly_free) struct poly p = {0};
        locus_cleanup(poly_free) struct poly clean = {0};
        poly_add_ring(&p, pts, array_len(pts), poly_ring_outer);
        expect(poly_clean(&p, &clean));
        expect_gt(clean.rings.len, 0U);

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        expect(poly_triangulate(&clean, &mesh));
        tri_check_valid_mesh(test_loc_here(), &clean, &mesh, true, 1e-2, true);
    }
}


static void tri_check_edge_no_t_junction(
        const struct poly *p, size_t tri_idx, size_t edge_idx,
        struct pt u, struct pt w, double edge_eps)
{
    for (size_t v = 0; v < p->verts.len; ++v) {
        struct pt vp = p->verts.v[v];
        if (pt_eq(vp, u) || pt_eq(vp, w)) continue;
        expect_gt_f(geom_test_pt_seg_dist(vp, u, w), edge_eps,
                "T-junction tri %zu edge %zu through vert %zu",
                tri_idx, edge_idx, v);
    }
}

static void tri_check_pinned_convex_case(
        struct test_loc loc,
        const struct poly *p,
        struct pt query,
        size_t exp_hits,
        double area_eps)
{
    test_scope_push(loc, "rings=%zu verts=%zu", p->rings.len, p->verts.len);
    locus_cleanup(mesh_free) struct mesh mesh = {0};
    if (expect(poly_triangulate(p, &mesh))) {
        tri_check_valid_mesh(loc, p, &mesh, true, area_eps, true);

        double cscale = fmax(1.0, bbox_max_abs(poly_bounds(p)));
        double edge_eps = 128.0 * DBL_EPSILON * cscale;
        for (size_t i = 0; i + 2 < mesh.elems.len; i += 3) {
            struct pt a = mesh_vert_pt(mesh.verts.v[mesh.elems.v[i]]);
            struct pt b = mesh_vert_pt(mesh.verts.v[mesh.elems.v[i + 1]]);
            struct pt c = mesh_vert_pt(mesh.verts.v[mesh.elems.v[i + 2]]);
            expect_gt_f(pt_orient(a, b, c), 0.0, "degenerate tri %zu", i / 3);
            tri_check_edge_no_t_junction(p, i / 3, 0, a, b, edge_eps);
            tri_check_edge_no_t_junction(p, i / 3, 1, b, c, edge_eps);
            tri_check_edge_no_t_junction(p, i / 3, 2, c, a, edge_eps);
        }
        expect_eq_f(tri_mesh_hits(&mesh, query), exp_hits,
                "q=(%g,%g)", query.x, query.y);
    }
    test_scope_pop();
}

// AFL++ regression (tri_fuzz id:000000): convex rings carrying pinned
// collinear (or 1-ULP near-collinear) shared vertices must bypass the
// vertex-0 triangle fan so they neither emit zero-area degenerate triangles
// nor skip pinned vertices with T-junction edges.
static void t_tri_pinned_collinear_convex(void)
{
    // 1. Minimized AFL++ case: outer ring 0 touches outer ring 1 at (319.608, 319.608),
    //    pinning a collinear midpoint along ring 1's diagonal edge (x == y).
    {
        static const struct pt r0[] = {
            { -402.0, -277.0 },
            { -400.0, -402.0 },
            { 319.60784292221069, 319.60784292221069 },
        };
        static const struct pt r1[] = {
            { -3.0040740966796875e-05, -3.0040740966796875e-05 },
            { 0.30530691146850586, -0.9240117073059082 },
            { 500.0, 500.0 },
            { 319.60784292221069, 319.60784292221069 },
        };
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ring(&p, r0, array_len(r0), poly_ring_outer);
        poly_add_ring(&p, r1, array_len(r1), poly_ring_outer);
        tri_check_pinned_convex_case(test_loc_here(), &p,
                make_pt(-383.93752098083496, -383.93752098083496), 1U, 1e-4);
    }

    // 2. Pinned collinear midpoint at index 1 adjacent to fan apex v[0].
    {
        static const struct pt sq[] = {
            { 0.0, 0.0 }, { 50.0, 0.0 }, { 100.0, 0.0 },
            { 100.0, 100.0 }, { 0.0, 100.0 },
        };
        static const struct pt cap[] = {
            { 30.0, -40.0 }, { 70.0, -40.0 }, { 50.0, 0.0 },
        };
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ring(&p, sq, array_len(sq), poly_ring_outer);
        poly_add_ring(&p, cap, array_len(cap), poly_ring_outer);
        tri_check_pinned_convex_case(test_loc_here(), &p,
                make_pt(200.0, 0.0), 0U, 1e-7);
    }

    // 3. Triangle with pinned midpoints on all three edges (no single fan apex
    //    can triangulate without emitting zero-area triangles).
    {
        static const struct pt tri[] = {
            { 0.0, 0.0 }, { 50.0, 0.0 }, { 100.0, 0.0 },
            { 50.0, 50.0 }, { 0.0, 100.0 }, { 0.0, 50.0 },
        };
        static const struct pt c0[] = { { 40.0, -30.0 }, { 60.0, -30.0 }, { 50.0, 0.0 } };
        static const struct pt c1[] = { { 80.0, 40.0 }, { 70.0, 60.0 }, { 50.0, 50.0 } };
        static const struct pt c2[] = { { -30.0, 40.0 }, { 0.0, 50.0 }, { -30.0, 60.0 } };
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ring(&p, tri, array_len(tri), poly_ring_outer);
        poly_add_ring(&p, c0, array_len(c0), poly_ring_outer);
        poly_add_ring(&p, c1, array_len(c1), poly_ring_outer);
        poly_add_ring(&p, c2, array_len(c2), poly_ring_outer);
        tri_check_pinned_convex_case(test_loc_here(), &p,
                make_pt(10.0, 10.0), 1U, 1e-7);
    }

    // 4. 1-ULP outward-perturbed pinned vertex on ring 1's diagonal edge:
    //    tri_is_collinear() rejects the fast-path so earcut splits cleanly
    //    instead of forming a sub-ULP sliver along the diagonal.
    {
        double pinch_x = 319.60784292221069;
        double pinch_y = nextafter(pinch_x, INFINITY);
        struct pt r0[] = {
            { -402.0, -277.0 },
            { -400.0, -402.0 },
            { pinch_x, pinch_y },
        };
        struct pt r1[] = {
            { -3.0040740966796875e-05, -3.0040740966796875e-05 },
            { 0.30530691146850586, -0.9240117073059082 },
            { 500.0, 500.0 },
            { pinch_x, pinch_y },
        };
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ring(&p, r0, array_len(r0), poly_ring_outer);
        poly_add_ring(&p, r1, array_len(r1), poly_ring_outer);
        tri_check_pinned_convex_case(test_loc_here(), &p,
                make_pt(-383.93752098083496, -383.93752098083496), 1U, 1e-4);
    }
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

static bool tri_fuzz_near_edge(
        const struct poly *poly, const struct mesh *mesh, struct pt q, double eps)
{
    for (size_t i = 0; i + 2 < mesh->elems.len; i += 3) {
        struct pt a = mesh_vert_pt(mesh->verts.v[mesh->elems.v[i]]);
        struct pt b = mesh_vert_pt(mesh->verts.v[mesh->elems.v[i + 1]]);
        struct pt c = mesh_vert_pt(mesh->verts.v[mesh->elems.v[i + 2]]);
        if (geom_test_pt_seg_dist(q, a, b) <= eps ||
            geom_test_pt_seg_dist(q, b, c) <= eps ||
            geom_test_pt_seg_dist(q, c, a) <= eps)
            return true;
    }
    for (size_t r = 0; r < poly->rings.len; ++r) {
        struct poly_ring ring = poly->rings.v[r];
        for (uint32_t j = 0; j < ring.len; ++j) {
            struct pt a = poly->verts.v[ring.off + j];
            struct pt b = poly->verts.v[ring.off + ((j + 1 == ring.len) ? 0 : (j + 1))];
            if (geom_test_pt_seg_dist(q, a, b) <= eps) return true;
        }
    }
    return false;
}

static void tri_fuzz_check_coverage_and_uv(
        struct test_loc loc, struct test_fuzz *fz,
        const struct poly *poly, struct mesh *mesh)
{
    test_scope_push(loc, "verts=%zu elems=%zu", mesh->verts.len, mesh->elems.len);
    struct bbox bb = poly_bounds(poly);
    double cscale = fmax(1.0, fmax(fmax(fabs(bb.x0), fabs(bb.x1)),
            fmax(fabs(bb.y0), fabs(bb.y1))));
    double span = fmax(bbox_w(bb), bbox_h(bb));
    double eps = fmax(1e-7 * fmax(1.0, span), 1e-10 * cscale);

    for (size_t s = 0; s < 16; ++s) {
        double fx = (s < 8)
            ? (((double) (s % 4) + 0.5) / 4.0)
            : test_fuzz_f64(fz, 0.02, 0.98);
        double fy = (s < 8)
            ? (((double) (s / 4) + 0.5) / 2.0)
            : test_fuzz_f64(fz, 0.02, 0.98);
        struct pt q = make_pt(
                bb.x0 + fx * bbox_w(bb),
                bb.y0 + fy * bbox_h(bb));
        if (tri_fuzz_near_edge(poly, mesh, q, eps)) continue;

        size_t exp_hits = poly_contains(poly, q) ? 1U : 0U;
        size_t got_hits = tri_mesh_hits(mesh, q);
        expect_eq_f(got_hits, exp_hits, "q=(%g,%g) poly_contains=%zu",
                q.x, q.y, exp_hits);
    }

    mesh_uv(mesh, (struct mesh_tile) {0});
    for (size_t i = 0; i < mesh->verts.len; ++i) {
        struct mesh_vert v = mesh->verts.v[i];
        expect(isfinite(v.u) && isfinite(v.v));
        expect_ge(v.u, -1e-6f);
        expect_le(v.u, 1.0f + 1e-6f);
        expect_ge(v.v, -1e-6f);
        expect_le(v.v, 1.0f + 1e-6f);
    }

    mesh_uv(mesh, (struct mesh_tile) {
        .x = bb.x0, .y = bb.y0, .w = fmax(1e-4, span * 0.25),
        .h = fmax(1e-4, span * 0.25), .angle = 0.45f,
    });
    for (size_t i = 0; i < mesh->verts.len; ++i)
        expect(isfinite(mesh->verts.v[i].u) && isfinite(mesh->verts.v[i].v));

    test_scope_pop();
}

static void tri_fuzz_add_scaled_ring(
        struct poly *p, const struct pt *pts, size_t len,
        double base_x, double base_y, double scale,
        bool reverse, enum poly_ring_role role)
{
    uint32_t idx = poly_begin_ring(p, role);
    for (size_t i = 0; i < len; ++i) {
        size_t src = reverse ? (len - 1 - i) : i;
        poly_push(p, make_pt(base_x + pts[src].x * scale, base_y + pts[src].y * scale));
    }
    p->rings.v[idx].len = (uint32_t) len;
}

static void tri_fuzz_build_l_shape(
        struct test_fuzz *fz, struct poly *p, double base, double scale, bool use_auto)
{
    enum poly_ring_role r_outer = use_auto ? poly_ring_auto : poly_ring_outer;
    enum poly_ring_role r_hole = use_auto ? poly_ring_auto : poly_ring_hole;

    static const struct pt l_outer[] = {
        { 0.0, 0.0 }, { 400.0, 0.0 }, { 400.0, 120.0 },
        { 200.0, 120.0 }, { 200.0, 320.0 }, { 0.0, 320.0 },
    };
    tri_fuzz_add_scaled_ring(
            p, l_outer, array_len(l_outer), base, base, scale,
            use_auto && test_fuzz_bool(fz), r_outer);

    static const struct pt hole[] = {
        { 30.0, 30.0 }, { 30.0, 280.0 }, { 160.0, 280.0 }, { 160.0, 30.0 },
    };
    tri_fuzz_add_scaled_ring(
            p, hole, array_len(hole), base, base, scale,
            use_auto && test_fuzz_bool(fz), r_hole);

    if (test_fuzz_bool(fz)) {
        static const struct pt island[] = {
            { 60.0, 80.0 }, { 130.0, 80.0 }, { 130.0, 220.0 }, { 60.0, 220.0 },
        };
        tri_fuzz_add_scaled_ring(
                p, island, array_len(island), base, base, scale,
                use_auto && test_fuzz_bool(fz), r_outer);
    }
}

static void tri_fuzz_build_rect_holes(
        struct test_fuzz *fz, struct poly *p, double base, double scale, bool use_auto)
{
    enum poly_ring_role r_outer = use_auto ? poly_ring_auto : poly_ring_outer;
    enum poly_ring_role r_hole = use_auto ? poly_ring_auto : poly_ring_hole;

    static const struct pt rect[] = {
        { 0.0, 0.0 }, { 400.0, 0.0 }, { 400.0, 300.0 }, { 0.0, 300.0 },
    };
    tri_fuzz_add_scaled_ring(
            p, rect, array_len(rect), base, base, scale,
            use_auto && test_fuzz_bool(fz), r_outer);

    size_t nholes = test_fuzz_len(fz, 1, 4);
    for (size_t h = 0; h < nholes; ++h) {
        double cx = base + (55.0 + (double) h * 90.0) * scale;
        double cy = base + test_fuzz_f64(fz, 60.0, 240.0) * scale;
        double rx = test_fuzz_f64(fz, 16.0, 26.0) * scale;
        double ry = test_fuzz_f64(fz, 16.0, 26.0) * scale;
        if (test_fuzz_chance(fz, 1, 3)) {
            double tol = (test_fuzz_chance(fz, 1, 3) ? 0.05 : 0.5) * scale;
            poly_add_ellipse(p, make_pt(cx, cy), rx, ry, 0.2, tol, r_hole);
        }
        else {
            poly_add_rect(p, cx - rx, cy - ry, 2.0 * rx, 2.0 * ry, r_hole);
        }
        if (h == 0 && test_fuzz_bool(fz)) {
            poly_add_rect(p, cx - 0.5 * rx, cy - 0.5 * ry, rx, ry, r_outer);
            if (test_fuzz_bool(fz)) {
                poly_add_rect(p, cx - 0.2 * rx, cy - 0.2 * ry,
                        0.4 * rx, 0.4 * ry, r_hole);
            }
        }
    }
}

static void tri_fuzz_build_structured(
        struct test_fuzz *fz, struct poly *p, double *out_eps)
{
    uint64_t s_kind = test_fuzz_range(fz, 0, 5);
    double scale = (s_kind == 0) ? 1e-5 : 1.0;
    double base = (s_kind == 1)
        ? (test_fuzz_bool(fz) ? 1e9 : (double) (1ULL << 31))
        : (s_kind == 0 ? 0.0 : test_fuzz_f64(fz, -200.0, 200.0));
    bool use_auto = test_fuzz_bool(fz);

    if (test_fuzz_bool(fz)) tri_fuzz_build_l_shape(fz, p, base, scale, use_auto);
    else tri_fuzz_build_rect_holes(fz, p, base, scale, use_auto);

    double cscale = fmax(1.0, fabs(base) + 400.0 * scale);
    double span = 400.0 * scale;
    *out_eps = fmax(1e-16, fmax(poly_area(p) * 1e-8, 32.0 * DBL_EPSILON * cscale * span));
}

static struct pt tri_fuzz_pt(struct test_fuzz *fz, double base, double scale)
{
    if (test_fuzz_chance(fz, 1, 64)) {
        static constexpr double bad[] = { NAN, INFINITY, -INFINITY };
        double v = bad[test_fuzz_index(fz, array_len(bad))];
        double o = test_fuzz_f64(fz, -100.0, 100.0);
        return test_fuzz_bool(fz) ? make_pt(v, o) : make_pt(o, v);
    }
    if (test_fuzz_chance(fz, 1, 16)) {
        return make_pt(
                base + test_fuzz_f64(fz, -1e-4, 1e-4) * scale,
                base + test_fuzz_f64(fz, -1e-4, 1e-4) * scale);
    }
    return make_pt(
            base + test_fuzz_f64(fz, -500.0, 500.0) * scale,
            base + test_fuzz_f64(fz, -500.0, 500.0) * scale);
}

static void tri_fuzz_seed_mesh(struct mesh *mesh)
{
    mesh_clear(mesh);
    arr_push(&mesh->verts, (struct mesh_vert) { .x = 1.0, .y = 1.0 });
    arr_push(&mesh->elems, 0U);
    mesh->edge_aa = true;
}

static void tri_fuzz_random(struct test_fuzz *fz, struct poly *p, struct mesh *mesh)
{
    static constexpr enum poly_ring_role roles[] = {
        poly_ring_auto, poly_ring_outer, poly_ring_hole,
    };

    uint64_t s_kind = test_fuzz_range(fz, 0, 5);
    double scale = (s_kind == 0) ? 1e-5 : 1.0;
    double base = (s_kind == 1) ? (double) (1ULL << 31) : 0.0;
    bool injected_nonfinite = false;

    size_t rings = test_fuzz_len(fz, 0, 5);
    for (size_t r = 0; r < rings; ++r) {
        enum poly_ring_role role = roles[test_fuzz_index(fz, array_len(roles))];
        uint32_t idx = poly_begin_ring(p, role);
        size_t n = test_fuzz_len(fz, 0, 24);
        for (size_t i = 0; i < n; ++i) {
            struct pt pt = tri_fuzz_pt(fz, base, scale);
            if (p->rings.v[idx].len > 0 && pt_finite(pt) && test_fuzz_chance(fz, 1, 8))
                pt = p->verts.v[p->rings.v[idx].off + p->rings.v[idx].len - 1];
            if (!pt_finite(pt)) injected_nonfinite = true;
            arr_push(&p->verts, pt);
            p->rings.v[idx].len++;
        }
    }

    tri_fuzz_seed_mesh(mesh);
    bool ok = poly_triangulate(p, mesh);
    if (injected_nonfinite) expect(!ok);
    if (ok) {
        tri_check_valid_mesh(test_loc_here(), p, mesh, false, 0.0, false);
    }
    else {
        expect(mesh->verts.len == 0U && mesh->elems.len == 0U && !mesh->edge_aa);
    }

    if (!injected_nonfinite && test_fuzz_bool(fz)) {
        locus_cleanup(poly_free) struct poly clean = {0};
        if (poly_clean(p, &clean) && clean.rings.len > 0 && poly_area(&clean) > 0.0) {
            locus_cleanup(mesh_free) struct mesh cmesh = {0};
            if (expect(poly_triangulate(&clean, &cmesh))) {
                struct bbox cbb = poly_bounds(&clean);
                double cscale = fmax(1.0, fabs(base) + 500.0 * scale);
                double span = fmax(bbox_w(cbb), bbox_h(cbb));
                double eps = fmax(1e-16, fmax(poly_area(&clean) * 1e-6,
                        32.0 * DBL_EPSILON * cscale * span));
                tri_check_valid_mesh(test_loc_here(), &clean, &cmesh, true, eps, true);
                tri_fuzz_check_coverage_and_uv(test_loc_here(), fz, &clean, &cmesh);
            }
        }
    }
}

static void tri_fuzz_one(struct test_fuzz *fz, struct poly *p, struct mesh *mesh)
{
    poly_clear(p);
    if (test_fuzz_chance(fz, 1, 3)) {
        double area_eps = 1e-3;
        tri_fuzz_build_structured(fz, p, &area_eps);
        tri_fuzz_seed_mesh(mesh);
        expect(poly_triangulate(p, mesh));
        if (mesh->elems.len > 0U) {
            tri_check_valid_mesh(test_loc_here(), p, mesh, true, area_eps, true);
            tri_fuzz_check_coverage_and_uv(test_loc_here(), fz, p, mesh);
        }
        return;
    }

    tri_fuzz_random(fz, p, mesh);
}

static void t_tri_fuzz(void)
{
    locus_cleanup(poly_free) struct poly p = {0};
    locus_cleanup(mesh_free) struct mesh mesh = {0};

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(256);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        tri_fuzz_one(&fz, &p, &mesh);
        char err[128] = {0};
        expect_eq(test_stderr_read(err, sizeof(err)), 0U);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case tri_tests[] = {
    test_case(tri_convex_and_pentagram),
    test_case(tri_concave_shapes),
    test_case(tri_holes_and_islands),
    test_case(tri_large_morton),
    test_case(tri_degenerates_and_recovery),
    test_case(tri_precision_and_bridging_regression),
    test_case(tri_pinned_collinear_convex),
    test_fuzz_case(tri_fuzz),
};
