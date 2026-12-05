/* path_test.c
   Rémi Attab (remi.attab@gmail.com), 04 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static double path_signed_area(const struct mesh *mesh)
{
    double sum = 0.0;
    for (size_t i = 0; i + 2 < mesh->elems.len; i += 3) {
        struct mesh_vert a = mesh->verts.v[mesh->elems.v[i]];
        struct mesh_vert b = mesh->verts.v[mesh->elems.v[i + 1]];
        struct mesh_vert c = mesh->verts.v[mesh->elems.v[i + 2]];
        sum += 0.5 * pt_orient(
                mesh_vert_pt(a), mesh_vert_pt(b), mesh_vert_pt(c));
    }
    return sum;
}

static void path_check_mesh_valid(
        struct test_loc loc, const struct mesh *mesh, bool check_nonneg_tris)
{
    test_scope_push(loc, "verts=%zu elems=%zu", mesh->verts.len, mesh->elems.len);
    expect_eq(mesh->elems.len % 3, 0U);
    if (mesh->elems.len > 0) expect(mesh->edge_aa);
    else expect(!mesh->edge_aa);

    for (size_t i = 0; i < mesh->verts.len; ++i) {
        struct mesh_vert v = mesh->verts.v[i];
        expect_f(f64_all_finite(v.x, v.y, (double) v.u, (double) v.v, (double) v.edge),
                "non-finite vert %zu", i);
        expect_le_f(fabsf(v.edge), 1.0f + 1e-6f, "vert %zu edge=%g", i, v.edge);
        expect_ge_f(v.v, -1e-6f, "vert %zu v=%g", i, v.v);
        expect_le_f(v.v, 1.0f + 1e-6f, "vert %zu v=%g", i, v.v);
    }

    for (size_t i = 0; i < mesh->elems.len; ++i)
        expect_lt_f(mesh->elems.v[i], mesh->verts.len, "elem %zu out of range", i);

    if (check_nonneg_tris) {
        for (size_t i = 0; i + 2 < mesh->elems.len; i += 3) {
            uint32_t i0 = mesh->elems.v[i];
            uint32_t i1 = mesh->elems.v[i + 1];
            uint32_t i2 = mesh->elems.v[i + 2];
            if (i0 >= mesh->verts.len || i1 >= mesh->verts.len || i2 >= mesh->verts.len)
                continue;
            struct mesh_vert a = mesh->verts.v[i0];
            struct mesh_vert b = mesh->verts.v[i1];
            struct mesh_vert c = mesh->verts.v[i2];
            double area2 = pt_orient(
                    mesh_vert_pt(a), mesh_vert_pt(b), mesh_vert_pt(c));
            expect_ge_f(area2, -1e-7, "inverted tri %zu area2=%g", i / 3, area2);
        }
    }

    test_scope_pop();
}

static struct bbox path_extrude_bounds(const struct mesh *mesh)
{
    if (!mesh->verts.len) return bbox_nil();
    struct bbox r = make_bbox(
            mesh->verts.v[0].x, mesh->verts.v[0].y,
            mesh->verts.v[0].x, mesh->verts.v[0].y);
    for (size_t i = 1; i < mesh->verts.len; ++i)
        r = bbox_expand(r, make_pt(mesh->verts.v[i].x, mesh->verts.v[i].y));
    return r;
}


// -----------------------------------------------------------------------------
// builders & queries
// -----------------------------------------------------------------------------

static void t_path_lifecycle_and_queries(void)
{
    // Empty, nullptr-safe, and cleanup.
    struct path p = {0};
    expect_near(path_length(&p), 0.0, 0.0);
    expect(bbox_is_nil(path_bounds(&p)));
    path_free(nullptr);
    path_clear(nullptr);
    expect_eq(path_clone(nullptr).pts.len, 0U);
    expect_near(path_length(nullptr), 0.0, 0.0);
    expect(bbox_is_nil(path_bounds(nullptr)));

    // Push & add_pts ignore non-finite points.
    path_push(&p, make_pt(NAN, 1.0));
    expect_eq(p.pts.len, 0U);

    static const struct pt pts[] = {
        { 0.0, 0.0 },
        { 30.0, 0.0 },
        { NAN, 5.0 },
        { 30.0, 40.0 },
    };
    path_add_pts(&p, pts, array_len(pts));
    expect_eq(p.pts.len, 3U);
    expect_near(path_length(&p), 70.0, 1e-12);

    p.closed = true;
    expect_near(path_length(&p), 120.0, 1e-12);

    struct bbox bb = path_bounds(&p);
    expect_near(bb.x0, 0.0, 1e-12);
    expect_near(bb.y0, 0.0, 1e-12);
    expect_near(bb.x1, 30.0, 1e-12);
    expect_near(bb.y1, 40.0, 1e-12);

    // Clone produces an independent copy.
    locus_cleanup(path_free) struct path copy = path_clone(&p);
    expect_eq(copy.pts.len, 3U);
    expect(copy.closed);
    path_push(&copy, make_pt(10.0, 10.0));
    expect_eq(copy.pts.len, 4U);
    expect_eq(p.pts.len, 3U);

    // Clear resets len & closed while keeping capacity.
    path_clear(&p);
    expect_eq(p.pts.len, 0U);
    expect(!p.closed);
    expect_gt(p.pts.cap, 0U);
    path_free(&p);
    expect_null(p.pts.v);
    expect_eq(p.pts.cap, 0U);

    // Manually injected non-finite point makes path_length return 0.0.
    locus_cleanup(path_free) struct path bad = {0};
    arr_push(&bad.pts, make_pt(0.0, 0.0));
    arr_push(&bad.pts, make_pt(INFINITY, 0.0));
    expect_near(path_length(&bad), 0.0, 0.0);
}

static void t_path_curve_builders(void)
{
    // Empty path curve_to pushes endpoint as starting point (or no-op if non-finite).
    {
        locus_cleanup(path_free) struct path p = {0};
        path_bulge_to(&p, make_pt(NAN, 0.0), 0.5, 0.25);
        path_quad_to(&p, make_pt(1.0, 2.0), make_pt(0.0, INFINITY), 0.25);
        path_cubic_to(&p, make_pt(1.0, 2.0), make_pt(3.0, 4.0), make_pt(NAN, 0.0), 0.25);
        expect_eq(p.pts.len, 0U);

        path_bulge_to(&p, make_pt(10.0, 20.0), 0.5, 0.25);
        expect_eq(p.pts.len, 1U);
        expect(pt_eq(p.pts.v[0], make_pt(10.0, 20.0)));

        path_clear(&p);
        path_quad_to(&p, make_pt(50.0, 10.0), make_pt(30.0, 40.0), 0.25);
        expect_eq(p.pts.len, 1U);
        expect(pt_eq(p.pts.v[0], make_pt(30.0, 40.0)));

        path_clear(&p);
        path_cubic_to(&p, make_pt(1.0, 1.0), make_pt(2.0, 2.0), make_pt(70.0, 80.0), 0.25);
        expect_eq(p.pts.len, 1U);
        expect(pt_eq(p.pts.v[0], make_pt(70.0, 80.0)));
    }

    // Chained curve_to builders match curve_*_to exactly.
    {
        locus_cleanup(path_free) struct path p = {0};
        locus_cleanup(arr_cleanup) pt_arr ref = {0};

        path_push(&p, make_pt(0.0, 0.0));
        path_bulge_to(&p, make_pt(100.0, 0.0), 0.4, 0.25);
        path_quad_to(&p, make_pt(150.0, 50.0), make_pt(100.0, 100.0), 0.25);
        path_cubic_to(&p, make_pt(50.0, 140.0), make_pt(20.0, 60.0), make_pt(0.0, 100.0), 0.25);

        arr_push(&ref, make_pt(0.0, 0.0));
        curve_bulge_to(&ref, make_pt(0.0, 0.0), make_pt(100.0, 0.0), 0.4, 0.25);
        curve_quad_to(&ref, make_pt(100.0, 0.0), make_pt(150.0, 50.0),
                make_pt(100.0, 100.0), 0.25);
        curve_cubic_to(&ref, make_pt(100.0, 100.0), make_pt(50.0, 140.0),
                make_pt(20.0, 60.0), make_pt(0.0, 100.0), 0.25);

        expect_eq(p.pts.len, ref.len);
        require(p.pts.len == ref.len);
        for (size_t i = 0; i < ref.len; ++i)
            expect(pt_eq(p.pts.v[i], ref.v[i]));
    }

    // path_catmull_rom sets closed when path was empty, preserves it when non-empty.
    {
        static const struct pt loop[] = {
            { 0.0, 0.0 },
            { 100.0, 0.0 },
            { 100.0, 100.0 },
            { 0.0, 100.0 },
        };
        locus_cleanup(path_free) struct path p = {0};
        path_catmull_rom(&p, loop, array_len(loop), true, 0.25);
        expect(p.closed);
        expect_gt(p.pts.len, array_len(loop));

        // Non-empty path keeps its existing closed flag.
        path_clear(&p);
        path_push(&p, make_pt(0.0, 0.0));
        path_catmull_rom(&p, loop, array_len(loop), true, 0.25);
        expect(!p.closed);
    }
}


// -----------------------------------------------------------------------------
// extrude: straight, alignment, joins, caps, closed, & degeneracies
// -----------------------------------------------------------------------------

static void t_path_extrude_straight_and_align(void)
{
    locus_cleanup(path_free) struct path p = {0};
    path_push(&p, make_pt(0.0, 0.0));
    path_push(&p, make_pt(100.0, 0.0));

    locus_cleanup(mesh_free) struct mesh mesh = {0};

    // Center alignment, butt cap: exact 4 verts, area = L * w, u = L / tile_len.
    path_extrude(&p, &mesh, (struct path_extrude_opts) {
        .width = 10.0,
        .tile_len = 25.0,
    });
    path_check_mesh_valid(test_loc_here(), &mesh, true);
    expect(mesh.edge_aa);
    expect_eq(mesh.verts.len, 4U);
    expect_eq(mesh.elems.len, 6U);
    require(mesh.verts.len == 4U && mesh.elems.len == 6U);
    expect_near(path_signed_area(&mesh), 1000.0, 1e-9);

    struct bbox bb = path_extrude_bounds(&mesh);
    expect_near(bb.x0, 0.0, 1e-12);
    expect_near(bb.y0, -5.0, 1e-12);
    expect_near(bb.x1, 100.0, 1e-12);
    expect_near(bb.y1, 5.0, 1e-12);

    for (size_t i = 0; i < mesh.verts.len; ++i) {
        struct mesh_vert v = mesh.verts.v[i];
        expect(v.edge == -1.0f || v.edge == 1.0f);
        expect(v.v == 0.0f || v.v == 1.0f);
        if (v.x < 50.0) expect_near(v.u, 0.0, 1e-6);
        else expect_near(v.u, 4.0, 1e-6);
    }

    // One-sided left alignment (+n_left = -Y on +X segment): right rail strictly on y == 0.
    path_extrude(&p, &mesh, (struct path_extrude_opts) {
        .width = 12.0,
        .align = path_align_left,
    });
    path_check_mesh_valid(test_loc_here(), &mesh, true);
    expect_near(path_signed_area(&mesh), 1200.0, 1e-9);
    bb = path_extrude_bounds(&mesh);
    expect_near(bb.y0, -12.0, 1e-12);
    expect_near(bb.y1, 0.0, 1e-12);
    for (size_t i = 0; i < mesh.verts.len; ++i) {
        if (mesh.verts.v[i].edge > 0.0f) expect_near(mesh.verts.v[i].y, 0.0, 1e-12);
        else expect_near(mesh.verts.v[i].y, -12.0, 1e-12);
    }

    // One-sided right alignment (-n_left = +Y on +X segment): left rail strictly on y == 0.
    path_extrude(&p, &mesh, (struct path_extrude_opts) {
        .width = 12.0,
        .align = path_align_right,
    });
    path_check_mesh_valid(test_loc_here(), &mesh, true);
    expect_near(path_signed_area(&mesh), 1200.0, 1e-9);
    bb = path_extrude_bounds(&mesh);
    expect_near(bb.y0, 0.0, 1e-12);
    expect_near(bb.y1, 12.0, 1e-12);
    for (size_t i = 0; i < mesh.verts.len; ++i) {
        if (mesh.verts.v[i].edge < 0.0f) expect_near(mesh.verts.v[i].y, 0.0, 1e-12);
        else expect_near(mesh.verts.v[i].y, 12.0, 1e-12);
    }

    // One-sided alignment around a 90-deg corner.
    path_push(&p, make_pt(100.0, 100.0));
    path_extrude(&p, &mesh, (struct path_extrude_opts) {
        .width = 12.0,
        .align = path_align_left,
        .join = path_join_miter,
    });
    path_check_mesh_valid(test_loc_here(), &mesh, true);
    bb = path_extrude_bounds(&mesh);
    expect_near(bb.x0, 0.0, 1e-12);
    expect_near(bb.y0, -12.0, 1e-12);
    expect_near(bb.x1, 112.0, 1e-12);
    expect_near(bb.y1, 100.0, 1e-12);
}

static void t_path_extrude_joins(void)
{
    // 90-deg right turn: miter, bevel, round.
    {
        locus_cleanup(path_free) struct path p = {0};
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(100.0, 0.0));
        path_push(&p, make_pt(100.0, 100.0));

        locus_cleanup(mesh_free) struct mesh mesh = {0};

        // Miter: exact outer corner (110, -10) and inner corner (90, +10), 4 tris.
        path_extrude(&p, &mesh, (struct path_extrude_opts) {
            .width = 20.0,
            .join = path_join_miter,
        });
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        expect_eq(mesh.elems.len, 12U);
        expect_near(path_signed_area(&mesh), 4000.0, 1e-9);
        struct bbox bb = path_extrude_bounds(&mesh);
        expect_near(bb.x1, 110.0, 1e-12);
        expect_near(bb.y0, -10.0, 1e-12);

        // Bevel: 5 tris (missing outer corner triangle of area 0.5*10*10 = 50).
        path_extrude(&p, &mesh, (struct path_extrude_opts) {
            .width = 20.0,
            .join = path_join_bevel,
        });
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        expect_eq(mesh.elems.len, 15U);
        expect_near(path_signed_area(&mesh), 3950.0, 1e-9);

        // Round: outer quarter circle of radius 10 around (100, 0), area ~= 4000 - 100 + 25*pi.
        path_extrude(&p, &mesh, (struct path_extrude_opts) {
            .width = 20.0,
            .tol = 0.05,
            .join = path_join_round,
        });
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        double exp_round = 3900.0 + 0.25 * M_PI * 100.0;
        expect_near(path_signed_area(&mesh), exp_round, 2.0);

        // Round join with left align: center vertex at (100, 0) must get flush edge == +1.0f.
        path_extrude(&p, &mesh, (struct path_extrude_opts) {
            .width = 20.0,
            .tol = 0.25,
            .join = path_join_round,
            .align = path_align_left,
        });
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        bool saw_flush_center = false;
        for (size_t i = 0; i < mesh.verts.len; ++i) {
            struct mesh_vert v = mesh.verts.v[i];
            if (fabs(v.x - 100.0) < 1e-9 && fabs(v.y) < 1e-9 && v.edge > 0.5f)
                saw_flush_center = true;
        }
        expect(saw_flush_center);
    }

    // 20-deg sharp hairpin: miter_limit=4.0 falls back to bevel; miter_limit=8.0 takes miter.
    {
        double angle = 20.0 * M_PI / 180.0;
        locus_cleanup(path_free) struct path p = {0};
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(100.0, 0.0));
        path_push(&p, make_pt(100.0 - 100.0 * cos(angle), 100.0 * sin(angle)));

        locus_cleanup(mesh_free) struct mesh m_def = {0};
        locus_cleanup(mesh_free) struct mesh m_bev = {0};
        locus_cleanup(mesh_free) struct mesh m_hi = {0};

        path_extrude(&p, &m_def, (struct path_extrude_opts) {
            .width = 10.0,
            .join = path_join_miter,
        });
        path_extrude(&p, &m_bev, (struct path_extrude_opts) {
            .width = 10.0,
            .join = path_join_bevel,
        });
        path_extrude(&p, &m_hi, (struct path_extrude_opts) {
            .width = 10.0,
            .miter_limit = 8.0,
            .join = path_join_miter,
        });

        path_check_mesh_valid(test_loc_here(), &m_def, true);
        path_check_mesh_valid(test_loc_here(), &m_hi, true);
        expect_eq(m_def.verts.len, m_bev.verts.len);
        expect_eq(m_def.elems.len, m_bev.elems.len);
        expect_lt(path_extrude_bounds(&m_def).x1, 106.0);
        expect_gt(path_extrude_bounds(&m_hi).x1, 120.0);
    }

    // Acute inner-corner fold clamping on short adjacent segment (L1 = 8 < hw = 10).
    {
        locus_cleanup(path_free) struct path p = {0};
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(8.0, 0.0));
        path_push(&p, make_pt(0.0, 8.0));

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        path_extrude(&p, &mesh, (struct path_extrude_opts) {
            .width = 20.0,
            .join = path_join_bevel,
        });
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        // Inner vertex was clamped to P1=(8, 0) instead of overshooting past x=0.
        bool saw_clamped_p1 = false;
        for (size_t i = 0; i < mesh.verts.len; ++i) {
            if (fabs(mesh.verts.v[i].x - 8.0) < 1e-9 && fabs(mesh.verts.v[i].y) < 1e-9)
                saw_clamped_p1 = true;
        }
        expect(saw_clamped_p1);
    }
}

static void t_path_extrude_caps(void)
{
    // Multi-point square and round caps.
    {
        locus_cleanup(path_free) struct path p = {0};
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(100.0, 0.0));

        locus_cleanup(mesh_free) struct mesh mesh = {0};

        path_extrude(&p, &mesh, (struct path_extrude_opts) {
            .width = 20.0,
            .tile_len = 20.0,
            .cap = path_cap_square,
        });
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        struct bbox bb = path_extrude_bounds(&mesh);
        expect_near(bb.x0, -10.0, 1e-12);
        expect_near(bb.x1, 110.0, 1e-12);
        expect_near(path_signed_area(&mesh), 2400.0, 1e-9);

        float u_min = 1e9f;
        float u_max = -1e9f;
        for (size_t i = 0; i < mesh.verts.len; ++i) {
            if (mesh.verts.v[i].u < u_min) u_min = mesh.verts.v[i].u;
            if (mesh.verts.v[i].u > u_max) u_max = mesh.verts.v[i].u;
        }
        expect_near(u_min, -0.5, 1e-6);
        expect_near(u_max, 5.5, 1e-6);

        // Round cap: semicircle rim vertices all have edge == +1.0f and exact radius 0.5*w.
        path_extrude(&p, &mesh, (struct path_extrude_opts) {
            .width = 20.0,
            .tol = 0.05,
            .cap = path_cap_round,
        });
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        expect_near(path_signed_area(&mesh), 2000.0 + M_PI * 100.0, 2.5);

        size_t start_centers = 0;
        size_t end_centers = 0;
        size_t cap_rims = 0;
        for (size_t i = 0; i < mesh.verts.len; ++i) {
            struct mesh_vert v = mesh.verts.v[i];
            if (v.edge == 0.0f) {
                expect_near(v.v, 0.5, 1e-6);
                if (fabs(v.x) < 1e-9 && fabs(v.y) < 1e-9) start_centers++;
                if (fabs(v.x - 100.0) < 1e-9 && fabs(v.y) < 1e-9) end_centers++;
            }
            else if (v.x < -1e-6 || v.x > 100.0 + 1e-6) {
                cap_rims++;
                expect_near(v.edge, 1.0, 1e-6);
                struct pt c = v.x < 0.0 ? make_pt(0.0, 0.0) : make_pt(100.0, 0.0);
                expect_near(pt_dist(make_pt(v.x, v.y), c), 10.0, 1e-9);
            }
        }
        expect_eq(start_centers, 1U);
        expect_eq(end_centers, 1U);
        expect_gt(cap_rims, 8U);

        // One-sided left align round cap centers at midpoint (0, -10) and (100, -10).
        path_extrude(&p, &mesh, (struct path_extrude_opts) {
            .width = 20.0,
            .cap = path_cap_round,
            .align = path_align_left,
        });
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        bool saw_left_mid = false;
        for (size_t i = 0; i < mesh.verts.len; ++i) {
            if (mesh.verts.v[i].edge == 0.0f && fabs(mesh.verts.v[i].y + 10.0) < 1e-9)
                saw_left_mid = true;
        }
        expect(saw_left_mid);
    }

    // Single-point path caps.
    {
        locus_cleanup(path_free) struct path p = {0};
        path_push(&p, make_pt(50.0, 60.0));

        locus_cleanup(mesh_free) struct mesh mesh = {0};

        // Butt cap -> empty.
        path_extrude(&p, &mesh, (struct path_extrude_opts) {
            .width = 16.0,
            .cap = path_cap_butt,
        });
        expect_eq(mesh.verts.len, 0U);
        expect_eq(mesh.elems.len, 0U);

        // Closed 1-point path -> empty even with round cap.
        p.closed = true;
        path_extrude(&p, &mesh, (struct path_extrude_opts) {
            .width = 16.0,
            .cap = path_cap_round,
        });
        expect_eq(mesh.verts.len, 0U);
        p.closed = false;

        // Square cap -> 16x16 quad centered at (50, 60).
        path_extrude(&p, &mesh, (struct path_extrude_opts) {
            .width = 16.0,
            .tile_len = 8.0,
            .cap = path_cap_square,
        });
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        expect_eq(mesh.verts.len, 4U);
        expect_eq(mesh.elems.len, 6U);
        expect_near(path_signed_area(&mesh), 256.0, 1e-9);
        struct bbox bb = path_extrude_bounds(&mesh);
        expect_near(bb.x0, 42.0, 1e-12);
        expect_near(bb.y0, 52.0, 1e-12);
        expect_near(bb.x1, 58.0, 1e-12);
        expect_near(bb.y1, 68.0, 1e-12);

        // Round cap -> circle fan radius 8, center edge=0 u=0.5 v=0.5, all rim edge=+1.
        path_extrude(&p, &mesh, (struct path_extrude_opts) {
            .width = 16.0,
            .tol = 0.05,
            .cap = path_cap_round,
        });
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        expect_near(path_signed_area(&mesh), M_PI * 64.0, 2.0);
        expect_near(mesh.verts.v[0].edge, 0.0, 1e-6);
        expect_near(mesh.verts.v[0].u, 0.5, 1e-6);
        expect_near(mesh.verts.v[0].v, 0.5, 1e-6);
        for (size_t i = 1; i < mesh.verts.len; ++i) {
            expect_near(mesh.verts.v[i].edge, 1.0, 1e-6);
            expect_near(pt_dist(make_pt(mesh.verts.v[i].x, mesh.verts.v[i].y),
                    make_pt(50.0, 60.0)), 8.0, 1e-9);
        }
    }
}

static void t_path_extrude_closed_and_degenerate(void)
{
    // Closed CW rectangle: zero caps, exact perimeter UVs and area.
    {
        locus_cleanup(path_free) struct path p = { .closed = true };
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(100.0, 0.0));
        path_push(&p, make_pt(100.0, 50.0));
        path_push(&p, make_pt(0.0, 50.0));
        // Trailing duplicate of pts[0] must be stripped cleanly.
        path_push(&p, make_pt(0.0, 0.0));

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        path_extrude(&p, &mesh, (struct path_extrude_opts) {
            .width = 10.0,
            .tile_len = 50.0,
            .join = path_join_miter,
            .cap = path_cap_round, // Ignored on closed paths.
        });
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        expect_eq(mesh.elems.len, 24U); // 4 segments * 2 tris
        expect_near(path_signed_area(&mesh), 3000.0, 1e-9);

        float max_u = 0.0f;
        for (size_t i = 0; i < mesh.verts.len; ++i)
            if (mesh.verts.v[i].u > max_u) max_u = mesh.verts.v[i].u;
        expect_near(max_u, 6.0, 1e-6);
    }

    // Closed curved loop via path_catmull_rom.
    {
        static const struct pt pts[] = {
            { 100.0, 50.0 },
            { 250.0, 70.0 },
            { 240.0, 210.0 },
            { 90.0, 190.0 },
        };
        locus_cleanup(path_free) struct path p = {0};
        path_catmull_rom(&p, pts, array_len(pts), true, 0.5);
        expect(p.closed);

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        path_extrude(&p, &mesh, (struct path_extrude_opts) {
            .width = 8.0,
            .join = path_join_round,
            .align = path_align_left,
        });
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        expect_gt(mesh.verts.len, 0U);
        expect_gt(path_signed_area(&mesh), 0.0);
    }

    // Invalid inputs & degeneracies (180-deg reversal, duplicate points, non-finite).
    {
        locus_cleanup(mesh_free) struct mesh mesh = {0};
        path_extrude(nullptr, &mesh, (struct path_extrude_opts) { .width = 10.0 });
        expect_eq(mesh.verts.len, 0U);

        locus_cleanup(path_free) struct path p = {0};
        path_extrude(&p, &mesh, (struct path_extrude_opts) { .width = 10.0 });
        expect_eq(mesh.verts.len, 0U);

        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(50.0, 0.0));
        path_extrude(&p, &mesh, (struct path_extrude_opts) { .width = 0.0 });
        expect_eq(mesh.verts.len, 0U);
        path_extrude(&p, &mesh, (struct path_extrude_opts) { .width = -5.0 });
        expect_eq(mesh.verts.len, 0U);
        path_extrude(&p, &mesh, (struct path_extrude_opts) { .width = NAN });
        expect_eq(mesh.verts.len, 0U);

        // Manually injected non-finite coordinate clears output cleanly.
        arr_push(&p.pts, make_pt(INFINITY, 0.0));
        path_extrude(&p, &mesh, (struct path_extrude_opts) { .width = 10.0 });
        expect_eq(mesh.verts.len, 0U);

        // 180-degree reversal & consecutive duplicates.
        path_clear(&p);
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(100.0, 0.0));
        path_push(&p, make_pt(100.0, 0.0));
        path_push(&p, make_pt(0.0, 0.0));

        static constexpr enum path_join joins[] = {
            path_join_miter, path_join_bevel, path_join_round,
        };
        for (size_t i = 0; i < array_len(joins); ++i) {
            path_extrude(&p, &mesh, (struct path_extrude_opts) {
                .width = 10.0,
                .join = joins[i],
            });
            path_check_mesh_valid(test_loc_here(), &mesh, true);
            expect_gt(mesh.verts.len, 0U);
        }

        // 2-point closed reversal loop.
        path_clear(&p);
        p.closed = true;
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(50.0, 0.0));
        path_extrude(&p, &mesh, (struct path_extrude_opts) {
            .width = 10.0,
            .join = path_join_round,
        });
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        expect_gt(mesh.verts.len, 0U);
    }
}

static void path_check_nonneg_orient(struct test_loc loc, const struct mesh *mesh)
{
    test_scope_push(loc, "verts=%zu elems=%zu", mesh->verts.len, mesh->elems.len);
    for (size_t i = 0; i + 2 < mesh->elems.len; i += 3) {
        struct mesh_vert a = mesh->verts.v[mesh->elems.v[i]];
        struct mesh_vert b = mesh->verts.v[mesh->elems.v[i + 1]];
        struct mesh_vert c = mesh->verts.v[mesh->elems.v[i + 2]];
        double area2 = pt_orient(
                mesh_vert_pt(a), mesh_vert_pt(b), mesh_vert_pt(c));
        expect_ge_f(area2, -1e-9, "tri %zu orient=%g", i / 3, area2);
    }
    test_scope_pop();
}

static void t_path_extrude_ubend(void)
{
    static constexpr enum path_join joins[] = {
        path_join_miter, path_join_bevel, path_join_round,
    };
    static constexpr enum path_align aligns[] = {
        path_align_center, path_align_left, path_align_right,
    };

    // Open short U-bend where d_fwd(join1) + d_back(join2) = 20 > seg1.len = 12.
    {
        locus_cleanup(path_free) struct path p = {0};
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(0.0, 10.0));
        path_push(&p, make_pt(12.0, 10.0));
        path_push(&p, make_pt(12.0, 0.0));

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        for (size_t j = 0; j < array_len(joins); ++j) {
            for (size_t a = 0; a < array_len(aligns); ++a) {
                path_extrude(&p, &mesh, (struct path_extrude_opts) {
                    .width = 20.0,
                    .tol = 0.25,
                    .join = joins[j],
                    .align = aligns[a],
                });
                path_check_mesh_valid(test_loc_here(), &mesh, true);
                path_check_nonneg_orient(test_loc_here(), &mesh);
                expect_gt(mesh.elems.len, 0U);
                expect_gt(path_signed_area(&mesh), 0.0);
            }
        }
    }

    // Tight closed U-bend / C-shape (exercises wrap-around rail tracking on segs[0]).
    {
        static const struct pt c_pts[] = {
            { 0.0, 0.0 },
            { 50.0, 0.0 },
            { 50.0, 12.0 },
            { 15.0, 12.0 },
            { 15.0, 24.0 },
            { 50.0, 24.0 },
            { 50.0, 36.0 },
            { 0.0, 36.0 },
        };
        locus_cleanup(path_free) struct path p = { .closed = true };
        path_add_pts(&p, c_pts, array_len(c_pts));

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        for (size_t j = 0; j < array_len(joins); ++j) {
            for (size_t a = 0; a < array_len(aligns); ++a) {
                path_extrude(&p, &mesh, (struct path_extrude_opts) {
                    .width = 20.0,
                    .tol = 0.25,
                    .join = joins[j],
                    .align = aligns[a],
                });
                path_check_mesh_valid(test_loc_here(), &mesh, true);
                path_check_nonneg_orient(test_loc_here(), &mesh);
                expect_gt(mesh.elems.len, 0U);
                expect_gt(path_signed_area(&mesh), 0.0);
            }
        }
    }
}

static void t_path_extrude_budget_rollback(void)
{
    // 1. Round-join path exceeding path_max_verts rolls back cleanly to zero.
    {
        locus_cleanup(path_free) struct path p = {0};
        for (size_t i = 0; i < 16384; ++i)
            path_push(&p, make_pt((double) i * 10.0, (i & 1) ? 10.0 : 0.0));

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        path_extrude(&p, &mesh, (struct path_extrude_opts) {
            .width = 20.0,
            .tol = 1e-4,
            .join = path_join_round,
        });
        expect_eq(mesh.verts.len, 0U);
        expect_eq(mesh.elems.len, 0U);
        expect(!mesh.edge_aa);
    }

    // 2. Pre-populated output (via ring 0 of poly_extrude_rings) rolls back ring 1
    //    atomically when segment emission hits path_max_verts.
    {
        locus_cleanup(poly_free) struct poly poly = {0};
        poly_add_rect(&poly, 0.0, 0.0, 40.0, 40.0, poly_ring_outer);

        locus_cleanup(mesh_free) struct mesh base = {0};
        poly_extrude_rings(&poly, &base, (struct path_extrude_opts) {
            .width = 4.0,
            .join = path_join_miter,
        });
        require(expect_gt(base.verts.len, 0U));
        require(expect_gt(base.elems.len, 0U));

        // Add collinear points on top/bottom edges so joins emit 0 verts and the
        // segment quad loop exhausts path_max_verts (4 * 262145 > 1 << 20).
        constexpr size_t seg_n = (1u << 18) + 1;
        locus_cleanup(arr_cleanup) pt_arr ring1 = {0};
        arr_reserve(&ring1, seg_n + 2);
        for (size_t i = 0; i < seg_n; ++i)
            arr_push(&ring1, make_pt(100.0 + (double) i, 0.0));
        arr_push(&ring1, make_pt(100.0 + (double) (seg_n - 1), 20.0));
        arr_push(&ring1, make_pt(100.0, 20.0));
        poly_add_ring(&poly, ring1.v, ring1.len, poly_ring_outer);

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        poly_extrude_rings(&poly, &mesh, (struct path_extrude_opts) {
            .width = 4.0,
            .join = path_join_miter,
        });
        expect_eq(mesh.verts.len, base.verts.len);
        expect_eq(mesh.elems.len, base.elems.len);
        expect(mesh.edge_aa);
    }
}

static void t_path_extrude_precision_regression(void)
{
    // Round caps with large |center| >> width must compute cap UVs from angle
    // direction rather than subtracting center from rim points.
    static constexpr enum path_align aligns[] = {
        path_align_center, path_align_left, path_align_right,
    };
    for (size_t i = 0; i < array_len(aligns); ++i) {
        locus_cleanup(path_free) struct path p = {0};
        path_push(&p, make_pt(1e5, -1e5));
        path_push(&p, make_pt(-1e5, 1e5));

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        path_extrude(&p, &mesh, (struct path_extrude_opts) {
            .width = 3.4e-11,
            .tol = 1.0,
            .tile_len = 1.0,
            .cap = path_cap_round,
            .align = aligns[i],
        });
        expect_gt(mesh.verts.len, 0U);
        path_check_mesh_valid(test_loc_here(), &mesh, false);
        for (size_t v = 0; v < mesh.verts.len; ++v) {
            expect_ge(mesh.verts.v[v].v, 0.0f);
            expect_le(mesh.verts.v[v].v, 1.0f);
        }
    }

    // Corner inner miter fold-clamp deltas must avoid (P + delta) - P cancellation.
    {
        locus_cleanup(path_free) struct path p = {0};
        path_push(&p, make_pt(1e5, 1e5));
        path_push(&p, make_pt(1e5 + 1.0, 1e5));
        path_push(&p, make_pt(1e5 + 1.0, 1e5 + 1.0));

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        path_extrude(&p, &mesh, (struct path_extrude_opts) {
            .width = 1e-9,
            .join = path_join_miter,
            .cap = path_cap_round,
        });
        expect_gt(mesh.verts.len, 0U);
        path_check_mesh_valid(test_loc_here(), &mesh, true);
    }
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

static struct pt path_fuzz_pt(struct test_fuzz *fz)
{
    if (test_fuzz_chance(fz, 1, 32)) {
        static constexpr double bad[] = { NAN, INFINITY, -INFINITY };
        return make_pt(
                bad[test_fuzz_index(fz, array_len(bad))],
                test_fuzz_f64(fz, -100.0, 100.0));
    }
    if (test_fuzz_chance(fz, 1, 16)) {
        static constexpr double scale[] = { 0.0, 1e-6, -1e-6, 1e5, -1e5 };
        return make_pt(
                scale[test_fuzz_index(fz, array_len(scale))],
                scale[test_fuzz_index(fz, array_len(scale))]);
    }
    return make_pt(
            test_fuzz_f64(fz, -500.0, 500.0),
            test_fuzz_f64(fz, -500.0, 500.0));
}

static void path_fuzz_one(struct test_fuzz *fz, struct path *p, struct mesh *mesh)
{
    path_clear(p);
    p->closed = test_fuzz_bool(fz);

    size_t n = test_fuzz_len(fz, 0, 48);
    for (size_t i = 0; i < n; ++i) {
        if (p->pts.len > 0 && test_fuzz_chance(fz, 1, 8)) {
            struct pt dup = p->pts.v[p->pts.len - 1];
            arr_push(&p->pts, dup);
        }
        else if (test_fuzz_chance(fz, 1, 32))
            arr_push(&p->pts, path_fuzz_pt(fz));
        else
            path_push(p, path_fuzz_pt(fz));
    }

    double len = path_length(p);
    expect(isfinite(len) && len >= 0.0);
    (void) path_bounds(p);

    locus_cleanup(path_free) struct path copy = path_clone(p);
    expect_eq(copy.pts.len, p->pts.len);

    static constexpr enum path_join joins[] = {
        path_join_miter, path_join_bevel, path_join_round,
    };
    static constexpr enum path_cap caps[] = {
        path_cap_butt, path_cap_square, path_cap_round,
    };
    static constexpr enum path_align aligns[] = {
        path_align_center, path_align_left, path_align_right,
    };

    double width = test_fuzz_chance(fz, 1, 16)
        ? test_fuzz_f64(fz, -5.0, 5.0)
        : test_fuzz_f64(fz, 0.1, 100.0);
    if (test_fuzz_chance(fz, 1, 32)) width = NAN;

    struct path_extrude_opts opts = {
        .width = width,
        .miter_limit = test_fuzz_chance(fz, 1, 8) ? -1.0 : test_fuzz_f64(fz, 0.5, 16.0),
        .tol = test_fuzz_chance(fz, 1, 8) ? 0.0 : test_fuzz_f64(fz, 1e-4, 5.0),
        .tile_len = test_fuzz_chance(fz, 1, 8) ? 0.0 : test_fuzz_f64(fz, 1.0, 200.0),
        .join = joins[test_fuzz_index(fz, array_len(joins))],
        .cap = caps[test_fuzz_index(fz, array_len(caps))],
        .align = aligns[test_fuzz_index(fz, array_len(aligns))],
    };

    path_extrude(p, mesh, opts);
    path_check_mesh_valid(test_loc_here(), mesh, false);
}

static void t_path_fuzz(void)
{
    locus_cleanup(path_free) struct path p = {0};
    locus_cleanup(mesh_free) struct mesh mesh = {0};

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(256);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        path_fuzz_one(&fz, &p, &mesh);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case path_tests[] = {
    test_case(path_lifecycle_and_queries),
    test_case(path_curve_builders),
    test_case(path_extrude_straight_and_align),
    test_case(path_extrude_joins),
    test_case(path_extrude_caps),
    test_case(path_extrude_closed_and_degenerate),
    test_case(path_extrude_ubend),
    test_case(path_extrude_budget_rollback),
    test_case(path_extrude_precision_regression),
    test_fuzz_case(path_fuzz),
};
