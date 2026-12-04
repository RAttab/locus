/* tri_test.c
   Rémi Attab (remi.attab@gmail.com), 04 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void tri_check_valid_mesh(
        struct test_loc loc,
        const struct poly *poly,
        const struct poly_mesh *mesh,
        bool check_area,
        double area_eps,
        bool check_centroids)
{
    test_scope_push(loc, "verts=%zu elems=%zu", mesh->verts.len, mesh->elems.len);
    expect_gt(mesh->verts.len, 0U);
    expect_gt(mesh->elems.len, 0U);
    expect_eq(mesh->elems.len % 3, 0U);

    for (size_t i = 0; i < mesh->verts.len; ++i)
        expect_f(pt2_finite(mesh->verts.v[i]), "non-finite vert %zu", i);

    for (size_t i = 0; i < mesh->elems.len; ++i)
        expect_lt_f(mesh->elems.v[i], mesh->verts.len, "elem %zu out of range", i);

    double area_sum = 0.0;
    for (size_t i = 0; i + 2 < mesh->elems.len; i += 3) {
        uint32_t i0 = mesh->elems.v[i];
        uint32_t i1 = mesh->elems.v[i + 1];
        uint32_t i2 = mesh->elems.v[i + 2];
        if (i0 >= mesh->verts.len || i1 >= mesh->verts.len || i2 >= mesh->verts.len)
            continue;

        struct pt2 a = mesh->verts.v[i0];
        struct pt2 b = mesh->verts.v[i1];
        struct pt2 c = mesh->verts.v[i2];
        double o = pt2_orient(a, b, c);
        expect_ge_f(o, -1e-9, "inverted tri %zu orient=%g", i / 3, o);
        area_sum += 0.5 * fabs(o);

        if (check_centroids && fabs(o) > 1e-10) {
            struct pt2 cen = make_pt2(
                    (a.x + b.x + c.x) / 3.0,
                    (a.y + b.y + c.y) / 3.0);
            expect_f(poly_contains(poly, cen),
                    "tri %zu centroid (%g,%g) outside poly", i / 3, cen.x, cen.y);
        }
    }

    if (check_area)
        expect_near(area_sum, poly_area(poly), area_eps);

    test_scope_pop();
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

        locus_cleanup(poly_mesh_free) struct poly_mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-9, true);
        expect_eq(mesh.verts.len, 4U);
        expect_eq(mesh.elems.len, 6U);
    }

    // Rotated ellipse -> O(n) fan: exact N-2 triangles.
    {
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ellipse(&p, make_pt2(200.0, 150.0), 80.0, 40.0, 0.4, 0.25, poly_ring_outer);

        locus_cleanup(poly_mesh_free) struct poly_mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-7, true);
        expect_eq(mesh.elems.len, (mesh.verts.len - 2) * 3);
    }

    // Self-intersecting CW pentagram: every corner has orient > 0, yet Y-reversals == 4 > 2!
    // Must reject the O(n) fan fast-path (a fan from v0 would emit 3 convex-hull-covering tris).
    {
        locus_cleanup(poly_free) struct poly p = {0};
        struct pt2 star[5] = {0};
        for (size_t i = 0; i < 5; ++i) {
            double a = (double) ((i * 2) % 5) * (2.0 * M_PI / 5.0) + 0.314;
            star[i] = make_pt2(100.0 * cos(a), 100.0 * sin(a));
        }
        poly_add_ring(&p, star, 5, poly_ring_outer);

        // Verify all 5 corners are strictly CW convex (so only Y-reversal check catches it!).
        for (size_t i = 0; i < 5; ++i) {
            expect_gt(pt2_orient(star[(i + 4) % 5], star[i], star[(i + 1) % 5]), 0.0);
        }

        // Fast-path fan from v0 would make v0 the apex of all 3 triangles.
        // Verify the Y-reversal pentagram guard rejected the fan fast-path!
        locus_cleanup(poly_mesh_free) struct poly_mesh mesh = {0};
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
        static const struct pt2 pts[] = {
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

        locus_cleanup(poly_mesh_free) struct poly_mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-8, true);
    }

    // Concave comb with 5 teeth.
    {
        locus_cleanup(poly_free) struct poly p = {0};
        poly_begin_ring(&p, poly_ring_outer);
        poly_push(&p, make_pt2(0.0, 0.0));
        for (int i = 0; i < 5; ++i) {
            double x = (double) i * 40.0;
            poly_push(&p, make_pt2(x + 20.0, 0.0));
            poly_push(&p, make_pt2(x + 20.0, 80.0));
            poly_push(&p, make_pt2(x + 30.0, 80.0));
            poly_push(&p, make_pt2(x + 30.0, 0.0));
        }
        poly_push(&p, make_pt2(220.0, 0.0));
        poly_push(&p, make_pt2(220.0, 120.0));
        poly_push(&p, make_pt2(0.0, 120.0));

        locus_cleanup(poly_mesh_free) struct poly_mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-8, true);
    }

    // Spiral corridor (CCW caller winding to verify auto-reversal).
    {
        static const struct pt2 spiral[] = {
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

        locus_cleanup(poly_mesh_free) struct poly_mesh mesh = {0};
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

        static const struct pt2 hole_left[] = {
            { 40.0, 60.0 }, { 100.0, 60.0 }, { 120.0, 100.0 },
            { 100.0, 140.0 }, { 40.0, 140.0 },
        };
        static const struct pt2 hole_right[] = {
            { 170.0, 50.0 }, { 230.0, 50.0 }, { 250.0, 100.0 },
            { 230.0, 150.0 }, { 170.0, 150.0 },
        };
        poly_add_ring(&p, hole_left, array_len(hole_left), poly_ring_hole);
        poly_add_ring(&p, hole_right, array_len(hole_right), poly_ring_hole);

        locus_cleanup(poly_mesh_free) struct poly_mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-7, true);
    }

    // Two vertically stacked holes both bridging to the SAME outer vertex M=(200, 0).
    {
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_rect(&p, 0.0, 0.0, 200.0, 200.0, poly_ring_auto);
        poly_add_rect(&p, 40.0, 20.0, 100.0, 50.0, poly_ring_auto);
        poly_add_rect(&p, 40.0, 110.0, 100.0, 50.0, poly_ring_auto);

        locus_cleanup(poly_mesh_free) struct poly_mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-7, true);
    }

    // Hole sharing a vertex with outer boundary (K == M).
    {
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_rect(&p, 0.0, 0.0, 100.0, 100.0, poly_ring_outer);
        static const struct pt2 hole[] = {
            { 30.0, 30.0 }, { 100.0, 50.0 }, { 30.0, 70.0 },
        };
        poly_add_ring(&p, hole, array_len(hole), poly_ring_hole);

        locus_cleanup(poly_mesh_free) struct poly_mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-7, true);
    }

    // 3 holes: leftmost hole's visibility wedge spans two closer holes on right.
    {
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_rect(&p, 0.0, 0.0, 400.0, 300.0, poly_ring_outer);
        poly_add_rect(&p, 29.0, 174.0, 52.0, 48.0, poly_ring_hole);
        poly_add_ellipse(&p, make_pt2(145.0, 110.0), 16.0, 12.0, 0.2, 0.5, poly_ring_hole);
        poly_add_ellipse(&p, make_pt2(235.0, 117.0), 22.0, 14.0, 0.2, 0.5, poly_ring_hole);

        locus_cleanup(poly_mesh_free) struct poly_mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-6, true);
    }

    // 4-level nesting with mixed caller windings: outer (CCW) -> hole (CW) -> island (CCW) -> hole (CW).
    {
        static const struct pt2 ccw_outer[] = {
            { 0.0, 0.0 }, { 0.0, 400.0 }, { 400.0, 400.0 }, { 400.0, 0.0 },
        };
        static const struct pt2 ccw_island[] = {
            { 100.0, 100.0 }, { 100.0, 300.0 }, { 300.0, 300.0 }, { 300.0, 100.0 },
        };
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ring(&p, ccw_outer, array_len(ccw_outer), poly_ring_auto);
        poly_add_rect(&p, 40.0, 40.0, 320.0, 320.0, poly_ring_auto);   // CW hole
        poly_add_ring(&p, ccw_island, array_len(ccw_island), poly_ring_auto);
        poly_add_rect(&p, 150.0, 150.0, 100.0, 100.0, poly_ring_auto); // CW hole-in-island

        locus_cleanup(poly_mesh_free) struct poly_mesh mesh = {0};
        expect(poly_triangulate(&p, &mesh));
        tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-6, true);
    }
}

static void t_tri_large_morton(void)
{
    // Curved room + two elliptical holes (> 200 vertices -> Morton Z-order path).
    locus_cleanup(poly_free) struct poly p = {0};
    poly_begin_ring(&p, poly_ring_outer);
    poly_push(&p, make_pt2(100.0, 100.0));
    poly_bulge_to(&p, make_pt2(500.0, 100.0), 0.45, 0.1);
    poly_quad_to(&p, make_pt2(560.0, 260.0), make_pt2(500.0, 420.0), 0.1);
    poly_cubic_to(&p, make_pt2(360.0, 480.0), make_pt2(220.0, 380.0), make_pt2(100.0, 420.0), 0.1);
    poly_add_ellipse(&p, make_pt2(220.0, 260.0), 65.0, 40.0, 0.3, 0.05, poly_ring_hole);
    poly_add_ellipse(&p, make_pt2(380.0, 260.0), 55.0, 45.0, -0.25, 0.05, poly_ring_hole);

    expect_gt(p.verts.len, 100U);

    locus_cleanup(poly_mesh_free) struct poly_mesh mesh = {0};
    expect(poly_triangulate(&p, &mesh));
    tri_check_valid_mesh(test_loc_here(), &p, &mesh, true, 1e-5, true);
}


// -----------------------------------------------------------------------------
// degeneracies, huge world coords, & 3-pass recovery
// -----------------------------------------------------------------------------

static void t_tri_degenerates_and_recovery(void)
{
    locus_cleanup(poly_mesh_free) struct poly_mesh mesh = {0};

    // Null & empty.
    expect(!poly_triangulate(nullptr, &mesh));
    {
        locus_cleanup(poly_free) struct poly p = {0};
        arr_push(&mesh.verts, make_pt2(1.0, 1.0));
        arr_push(&mesh.elems, 0U);
        expect(!poly_triangulate(&p, &mesh));
        expect_eq(mesh.verts.len, 0U);
        expect_eq(mesh.elems.len, 0U);

        // < 3 vertices & zero-area collinear ring.
        poly_push(&p, make_pt2(0.0, 0.0));
        poly_push(&p, make_pt2(10.0, 0.0));
        poly_push(&p, make_pt2(20.0, 0.0));
        expect(!poly_triangulate(&p, &mesh));

        // NaN vertex rejected cleanly.
        poly_clear(&p);
        poly_add_rect(&p, 0.0, 0.0, 50.0, 50.0, poly_ring_outer);
        p.verts.v[1].y = NAN;
        expect(!poly_triangulate(&p, &mesh));
    }

    // Collinear spikes & consecutive duplicate vertices stripped cleanly.
    {
        static const struct pt2 pts[] = {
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
            area_sum += 0.5 * fabs(pt2_orient(
                    mesh.verts.v[mesh.elems.v[i]],
                    mesh.verts.v[mesh.elems.v[i + 1]],
                    mesh.verts.v[mesh.elems.v[i + 2]]));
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
        expect(pt2_eq(mesh.verts.v[0], make_pt2(base, base)));
    }

    // Asymmetric self-intersecting bowtie triggers recovery and terminates cleanly.
    {
        static const struct pt2 bowtie[] = {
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


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

static struct pt2 tri_fuzz_pt(struct test_fuzz *fz, double base)
{
    if (test_fuzz_chance(fz, 1, 64)) {
        static constexpr double bad[] = { NAN, INFINITY, -INFINITY };
        return make_pt2(
                bad[test_fuzz_index(fz, array_len(bad))],
                test_fuzz_f64(fz, -100.0, 100.0));
    }
    if (test_fuzz_chance(fz, 1, 16)) {
        return make_pt2(
                base + test_fuzz_f64(fz, -1e-4, 1e-4),
                base + test_fuzz_f64(fz, -1e-4, 1e-4));
    }
    return make_pt2(
            base + test_fuzz_f64(fz, -500.0, 500.0),
            base + test_fuzz_f64(fz, -500.0, 500.0));
}

static void tri_fuzz_one(struct test_fuzz *fz, struct poly *p, struct poly_mesh *mesh)
{
    poly_clear(p);

    static constexpr enum poly_ring_role roles[] = {
        poly_ring_auto, poly_ring_outer, poly_ring_hole,
    };

    double base = test_fuzz_chance(fz, 1, 8) ? (double) (1ULL << 31) : 0.0;
    bool injected_nonfinite = false;

    if (test_fuzz_chance(fz, 1, 3)) {
        // Structured room with strictly disjoint holes to verify bridging + Morton + area.
        poly_add_rect(p, base, base, 400.0, 300.0, poly_ring_outer);
        size_t nholes = test_fuzz_len(fz, 1, 4);
        for (size_t h = 0; h < nholes; ++h) {
            double cx = base + 55.0 + (double) h * 90.0;
            double cy = base + test_fuzz_f64(fz, 55.0, 245.0);
            double rx = test_fuzz_f64(fz, 10.0, 26.0);
            double ry = test_fuzz_f64(fz, 10.0, 26.0);
            if (test_fuzz_chance(fz, 1, 4)) {
                double tol = test_fuzz_chance(fz, 1, 4) ? 0.05 : 0.5;
                poly_add_ellipse(
                        p, make_pt2(cx, cy), rx, ry, 0.2, tol, poly_ring_hole);
            }
            else {
                poly_add_rect(p, cx - rx, cy - ry, 2.0 * rx, 2.0 * ry, poly_ring_hole);
            }
        }
        if (poly_triangulate(p, mesh))
            tri_check_valid_mesh(test_loc_here(), p, mesh, true, 1e-3, true);
        return;
    }

    size_t rings = test_fuzz_len(fz, 0, 5);
    for (size_t r = 0; r < rings; ++r) {
        enum poly_ring_role role = roles[test_fuzz_index(fz, array_len(roles))];
        uint32_t idx = poly_begin_ring(p, role);
        size_t n = test_fuzz_len(fz, 0, 32);
        for (size_t i = 0; i < n; ++i) {
            struct pt2 pt = tri_fuzz_pt(fz, base);
            if (p->rings.v[idx].len > 0 && pt2_finite(pt) && test_fuzz_chance(fz, 1, 8)) {
                pt = p->verts.v[p->rings.v[idx].off + p->rings.v[idx].len - 1];
            }
            if (!pt2_finite(pt)) injected_nonfinite = true;
            arr_push(&p->verts, pt);
            p->rings.v[idx].len++;
        }
    }

    bool ok = poly_triangulate(p, mesh);
    if (injected_nonfinite) expect(!ok);
    if (ok) {
        tri_check_valid_mesh(test_loc_here(), p, mesh, false, 0.0, false);
    }
    else {
        expect_eq(mesh->verts.len, 0U);
        expect_eq(mesh->elems.len, 0U);
    }
}

static void t_tri_fuzz(void)
{
    locus_cleanup(poly_free) struct poly p = {0};
    locus_cleanup(poly_mesh_free) struct poly_mesh mesh = {0};

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(256);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        tri_fuzz_one(&fz, &p, &mesh);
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
    test_fuzz_case(tri_fuzz),
};
