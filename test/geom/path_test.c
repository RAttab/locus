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

    // Center alignment, butt cap: centerline-split quad (6 verts, 4 tris), area = L * w, u = L / tile_len.
    path_extrude(&p, (struct path_extrude_opts) {
        .width = 10.0,
        .tile_len = 25.0,
    }, &mesh);
    path_check_mesh_valid(test_loc_here(), &mesh, true);
    expect(mesh.edge_aa);
    expect_eq(mesh.verts.len, 6U);
    expect_eq(mesh.elems.len, 12U);
    require(mesh.verts.len == 6U && mesh.elems.len == 12U);
    expect_near(path_signed_area(&mesh), 1000.0, 1e-9);

    struct bbox bb = path_extrude_bounds(&mesh);
    expect_near(bb.x0, 0.0, 1e-12);
    expect_near(bb.y0, -5.0, 1e-12);
    expect_near(bb.x1, 100.0, 1e-12);
    expect_near(bb.y1, 5.0, 1e-12);

    for (size_t i = 0; i < mesh.verts.len; ++i) {
        struct mesh_vert v = mesh.verts.v[i];
        expect(v.edge == -1.0f || v.edge == 0.0f || v.edge == 1.0f);
        expect(v.v == 0.0f || v.v == 0.5f || v.v == 1.0f);
        if (v.x < 50.0) expect_near(v.u, 0.0, 1e-6);
        else expect_near(v.u, 4.0, 1e-6);
    }

    // One-sided left alignment (+n_left = -Y on +X segment): right rail strictly on y == 0.
    path_extrude(&p, (struct path_extrude_opts) {
        .width = 12.0,
        .align = path_align_left,
    }, &mesh);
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
    path_extrude(&p, (struct path_extrude_opts) {
        .width = 12.0,
        .align = path_align_right,
    }, &mesh);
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
    path_extrude(&p, (struct path_extrude_opts) {
        .width = 12.0,
        .align = path_align_left,
        .join = path_join_miter,
    }, &mesh);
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

        // Miter: exact outer corner (110, -10) and inner corner (90, +10), 2 centerline-split trapezoids (8 tris).
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 20.0,
            .join = path_join_miter,
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        expect_eq(mesh.elems.len, 24U);
        expect_near(path_signed_area(&mesh), 4000.0, 1e-9);
        struct bbox bb = path_extrude_bounds(&mesh);
        expect_near(bb.x1, 110.0, 1e-12);
        expect_near(bb.y0, -10.0, 1e-12);

        // Bevel: 13 tris (2 centerline-split trapezoids + 4 split inner wedge tris + 1 outer bevel tri,
        // missing area 0.5*10*10 = 50).
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 20.0,
            .join = path_join_bevel,
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        expect_eq(mesh.elems.len, 39U);
        expect_near(path_signed_area(&mesh), 3950.0, 1e-9);

        // Round: outer quarter circle of radius 10 around (100, 0), area ~= 4000 - 100 + 25*pi.
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 20.0,
            .tol = 0.05,
            .join = path_join_round,
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        double exp_round = 3900.0 + 0.25 * M_PI * 100.0;
        expect_near(path_signed_area(&mesh), exp_round, 2.0);

        // Round join with left align: center vertex at (100, 0) must get flush edge == +1.0f.
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 20.0,
            .tol = 0.25,
            .join = path_join_round,
            .align = path_align_left,
        }, &mesh);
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

        path_extrude(&p, (struct path_extrude_opts) {
            .width = 10.0,
            .join = path_join_miter,
        }, &m_def);
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 10.0,
            .join = path_join_bevel,
        }, &m_bev);
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 10.0,
            .miter_limit = 8.0,
            .join = path_join_miter,
        }, &m_hi);

        path_check_mesh_valid(test_loc_here(), &m_def, true);
        path_check_mesh_valid(test_loc_here(), &m_hi, true);
        expect_eq(m_def.verts.len, m_bev.verts.len);
        expect_eq(m_def.elems.len, m_bev.elems.len);
        expect_lt(path_extrude_bounds(&m_def).x1, 106.0);
        expect_gt(path_extrude_bounds(&m_hi).x1, 120.0);
    }

    // Acute inner-corner short segment (L1 = 8 < hw = 10): clips inner rail
    // proportionally to r_safe with matching v_eff instead of jutting an unjoined ear.
    {
        locus_cleanup(path_free) struct path p = {0};
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(8.0, 0.0));
        path_push(&p, make_pt(0.0, 8.0));

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 20.0,
            .join = path_join_bevel,
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        bool saw_center_p1 = false;
        bool saw_clipped_in = false;
        for (size_t i = 0; i < mesh.verts.len; ++i) {
            struct mesh_vert v = mesh.verts.v[i];
            if (fabs(v.x - 8.0) < 1e-9 && fabs(v.y) < 1e-9 &&
                fabsf(v.v - 0.5f) < 1e-6f && fabsf(v.edge) < 1e-6f)
            {
                saw_center_p1 = true;
            }
            if (v.x < 8.0 && v.y > 0.5 && v.y < 9.5 && v.v > 0.55f && v.v < 0.95f)
                saw_clipped_in = true;
            // No unjoined jutting inner ear at (8, 10).
            expect(!(fabs(v.x - 8.0) < 1e-6 && fabs(v.y - 10.0) < 1e-6));
        }
        expect(saw_center_p1);
        expect(saw_clipped_in);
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

        path_extrude(&p, (struct path_extrude_opts) {
            .width = 20.0,
            .tile_len = 20.0,
            .cap = path_cap_square,
        }, &mesh);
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
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 20.0,
            .tol = 0.05,
            .cap = path_cap_round,
        }, &mesh);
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
        // 1 cap center + 1 centerline-split segment midpoint at each end.
        expect_eq(start_centers, 2U);
        expect_eq(end_centers, 2U);
        expect_gt(cap_rims, 8U);

        // One-sided left align round cap centers at midpoint (0, -10) and (100, -10).
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 20.0,
            .cap = path_cap_round,
            .align = path_align_left,
        }, &mesh);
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
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 16.0,
            .cap = path_cap_butt,
        }, &mesh);
        expect_eq(mesh.verts.len, 0U);
        expect_eq(mesh.elems.len, 0U);

        // Closed 1-point path -> empty even with round cap.
        p.closed = true;
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 16.0,
            .cap = path_cap_round,
        }, &mesh);
        expect_eq(mesh.verts.len, 0U);
        p.closed = false;

        // Square cap -> 16x16 quad centered at (50, 60).
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 16.0,
            .tile_len = 8.0,
            .cap = path_cap_square,
        }, &mesh);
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
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 16.0,
            .tol = 0.05,
            .cap = path_cap_round,
        }, &mesh);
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
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 10.0,
            .tile_len = 50.0,
            .join = path_join_miter,
            .cap = path_cap_round, // Ignored on closed paths.
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        expect_eq(mesh.elems.len, 48U); // 4 mitered trapezoidal segments * 4 tris (centerline-split)
        expect_near(path_signed_area(&mesh), 3000.0, 1e-9);

        float max_u = 0.0f;
        for (size_t i = 0; i < mesh.verts.len; ++i)
            if (mesh.verts.v[i].u > max_u) max_u = mesh.verts.v[i].u;
        // Centerline perimeter = 300 / 50 = 6.0; outer 90-deg miter extends +hw (+5 / 50 = +0.1).
        expect_near(max_u, 6.1, 1e-6);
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
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 8.0,
            .join = path_join_round,
            .align = path_align_left,
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        expect_gt(mesh.verts.len, 0U);
        expect_gt(path_signed_area(&mesh), 0.0);
    }

    // Invalid inputs & degeneracies (180-deg reversal, duplicate points, non-finite).
    {
        locus_cleanup(mesh_free) struct mesh mesh = {0};
        path_extrude(nullptr, (struct path_extrude_opts) { .width = 10.0 }, &mesh);
        expect_eq(mesh.verts.len, 0U);

        locus_cleanup(path_free) struct path p = {0};
        path_extrude(&p, (struct path_extrude_opts) { .width = 10.0 }, &mesh);
        expect_eq(mesh.verts.len, 0U);

        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(50.0, 0.0));
        path_extrude(&p, (struct path_extrude_opts) { .width = 0.0 }, &mesh);
        expect_eq(mesh.verts.len, 0U);
        path_extrude(&p, (struct path_extrude_opts) { .width = -5.0 }, &mesh);
        expect_eq(mesh.verts.len, 0U);
        path_extrude(&p, (struct path_extrude_opts) { .width = NAN }, &mesh);
        expect_eq(mesh.verts.len, 0U);

        // Manually injected non-finite coordinate clears output cleanly.
        arr_push(&p.pts, make_pt(INFINITY, 0.0));
        path_extrude(&p, (struct path_extrude_opts) { .width = 10.0 }, &mesh);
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
            path_extrude(&p, (struct path_extrude_opts) {
                .width = 10.0,
                .join = joins[i],
            }, &mesh);
            path_check_mesh_valid(test_loc_here(), &mesh, true);
            expect_gt(mesh.verts.len, 0U);
        }

        // 2-point closed reversal loop.
        path_clear(&p);
        p.closed = true;
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(50.0, 0.0));
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 10.0,
            .join = path_join_round,
        }, &mesh);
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

static void path_check_joins_aligns(
        struct test_loc loc,
        const struct path *p,
        struct path_extrude_opts base_opts,
        bool vary_cap,
        bool check_area)
{
    static constexpr enum path_join joins[] = {
        path_join_miter, path_join_bevel, path_join_round,
    };
    static constexpr enum path_align aligns[] = {
        path_align_center, path_align_left, path_align_right,
    };
    static constexpr enum path_cap caps[] = {
        path_cap_butt, path_cap_square, path_cap_round,
    };

    locus_cleanup(mesh_free) struct mesh mesh = {0};
    for (size_t j = 0; j < array_len(joins); ++j) {
        for (size_t a = 0; a < array_len(aligns); ++a) {
            struct path_extrude_opts opts = base_opts;
            opts.join = joins[j];
            opts.align = aligns[a];
            if (vary_cap) opts.cap = caps[a];

            path_extrude(p, opts, &mesh);
            expect_gt(mesh.verts.len, 0U);
            path_check_mesh_valid(loc, &mesh, true);
            path_check_nonneg_orient(loc, &mesh);
            if (check_area) {
                expect_gt(mesh.elems.len, 0U);
                expect_gt(path_signed_area(&mesh), 0.0);
            }
        }
    }
}

static void t_path_extrude_ubend(void)
{
    // Open short U-bend where d_fwd(join1) + d_back(join2) = 20 > seg1.len = 12.
    {
        locus_cleanup(path_free) struct path p = {0};
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(0.0, 10.0));
        path_push(&p, make_pt(12.0, 10.0));
        path_push(&p, make_pt(12.0, 0.0));

        path_check_joins_aligns(test_loc_here(), &p, (struct path_extrude_opts) {
            .width = 20.0,
            .tol = 0.25,
        }, false, true);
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

        path_check_joins_aligns(test_loc_here(), &p, (struct path_extrude_opts) {
            .width = 20.0,
            .tol = 0.25,
        }, false, true);
    }

    // Short-chord miter corner where outer miter would reverse adjacent outer rail:
    // falls back to bevel cleanly with non-negative orientation and positive area.
    {
        locus_cleanup(path_free) struct path p = {0};
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(4.0, 0.0));
        path_push(&p, make_pt(7.0, 4.0));
        path_push(&p, make_pt(14.0, 6.0));

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 16.0,
            .tol = 0.25,
            .join = path_join_miter,
            .start = { .style = path_end_triangle, .len = 6.0 },
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        path_check_nonneg_orient(test_loc_here(), &mesh);
        expect_gt(path_signed_area(&mesh), 0.0);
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
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 20.0,
            .tol = 1e-4,
            .join = path_join_round,
        }, &mesh);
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
        poly_extrude_rings(&poly, (struct path_extrude_opts) {
            .width = 4.0,
            .join = path_join_miter,
        }, &base);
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
        poly_extrude_rings(&poly, (struct path_extrude_opts) {
            .width = 4.0,
            .join = path_join_miter,
        }, &mesh);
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
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 3.4e-11,
            .tol = 1.0,
            .tile_len = 1.0,
            .cap = path_cap_round,
            .align = aligns[i],
        }, &mesh);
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
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 1e-9,
            .join = path_join_miter,
            .cap = path_cap_round,
        }, &mesh);
        expect_gt(mesh.verts.len, 0U);
        path_check_mesh_valid(test_loc_here(), &mesh, true);
    }

    // AFL++ round 2 (path_fuzz id:000002): mixed-scale corners (|P.x| << |P.y|
    // and sub-ULP width) can swallow one component of P + delta while preserving
    // the other, flipping inner/outer miter points across the segment centerline.
    {
        static const struct pt pts[] = {
            { 486.69397868080739, 94.177692527821819 },
            { 1e-6, -1e5 },
            { 1e5, 1e-6 },
            { 17.906724609432899, 106.445565845734 },
        };

        for (size_t closed_i = 0; closed_i < 2; ++closed_i) {
            locus_cleanup(path_free) struct path p = { .closed = (closed_i != 0) };
            path_add_pts(&p, pts, array_len(pts));
            path_check_joins_aligns(test_loc_here(), &p, (struct path_extrude_opts) {
                .width = 1.1359801987964602e-12,
                .miter_limit = 9.4761061088594492,
                .tol = -1.0,
            }, true, false);
        }

        // Power-of-2 coordinate boundary with sub-ULP width and huge tol.
        locus_cleanup(path_free) struct path p2 = {0};
        path_push(&p2, make_pt(0.0, 65536.0));
        path_push(&p2, make_pt(100.0, 65536.0 + 1e-3));
        path_push(&p2, make_pt(0.0, 65536.0 - 1e-3));
        path_check_joins_aligns(test_loc_here(), &p2, (struct path_extrude_opts) {
            .width = 2e-11,
            .tol = 5.0,
        }, false, false);
    }
}

static void t_path_extrude_flip_v(void)
{
    static constexpr enum path_align aligns[] = {
        path_align_center, path_align_left, path_align_right,
    };

    // Straight segments across all alignments: v mirrors [0, 1] -> [1, 0], u and edge preserved.
    {
        locus_cleanup(path_free) struct path p = {0};
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(100.0, 0.0));

        locus_cleanup(mesh_free) struct mesh m_norm = {0};
        locus_cleanup(mesh_free) struct mesh m_flip = {0};

        for (size_t i = 0; i < array_len(aligns); ++i) {
            path_extrude(&p, (struct path_extrude_opts) {
                .width = 12.0, .tile_len = 25.0, .align = aligns[i],
            }, &m_norm);
            path_extrude(&p, (struct path_extrude_opts) {
                .width = 12.0, .tile_len = 25.0, .align = aligns[i], .flip_v = true,
            }, &m_flip);
            path_check_mesh_valid(test_loc_here(), &m_flip, true);
            require(expect_eq(m_flip.verts.len, m_norm.verts.len));
            for (size_t k = 0; k < m_norm.verts.len; ++k) {
                struct mesh_vert a = m_norm.verts.v[k];
                struct mesh_vert b = m_flip.verts.v[k];
                expect_near(b.x, a.x, 1e-12);
                expect_near(b.y, a.y, 1e-12);
                expect_near(b.u, a.u, 1e-6);
                expect_near(b.edge, a.edge, 1e-6);
                expect_near(b.v, 1.0f - a.v, 1e-6);
            }
        }
    }

    // Round caps, round joins, and closed loops also mirror v across all vertices.
    {
        locus_cleanup(path_free) struct path p = {0};
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(60.0, 0.0));
        path_push(&p, make_pt(60.0, 60.0));

        locus_cleanup(mesh_free) struct mesh m_norm = {0};
        locus_cleanup(mesh_free) struct mesh m_flip = {0};

        path_extrude(&p, (struct path_extrude_opts) {
            .width = 16.0, .tol = 0.25,
            .join = path_join_round, .cap = path_cap_round, .align = path_align_left,
        }, &m_norm);
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 16.0, .tol = 0.25,
            .join = path_join_round, .cap = path_cap_round, .align = path_align_left,
            .flip_v = true,
        }, &m_flip);
        path_check_mesh_valid(test_loc_here(), &m_flip, true);
        require(expect_eq(m_flip.verts.len, m_norm.verts.len));
        for (size_t k = 0; k < m_norm.verts.len; ++k) {
            expect_near(m_flip.verts.v[k].u, m_norm.verts.v[k].u, 1e-6);
            expect_near(m_flip.verts.v[k].edge, m_norm.verts.v[k].edge, 1e-6);
            expect_near(m_flip.verts.v[k].v, 1.0f - m_norm.verts.v[k].v, 1e-6);
        }

        p.closed = true;
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 10.0, .join = path_join_bevel,
        }, &m_norm);
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 10.0, .join = path_join_bevel, .flip_v = true,
        }, &m_flip);
        path_check_mesh_valid(test_loc_here(), &m_flip, true);
        require(expect_eq(m_flip.verts.len, m_norm.verts.len));
        for (size_t k = 0; k < m_norm.verts.len; ++k)
            expect_near(m_flip.verts.v[k].v, 1.0f - m_norm.verts.v[k].v, 1e-6);
    }
}

static void t_path_extrude_taper_fade(void)
{
    locus_cleanup(mesh_free) struct mesh mesh = {0};

    // Non-tapered path always emits rgba_nil() on every vertex.
    {
        locus_cleanup(path_free) struct path p = {0};
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(100.0, 0.0));
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 20.0, .cap = path_cap_round,
        }, &mesh);
        for (size_t i = 0; i < mesh.verts.len; ++i)
            expect(rgba_is_nil(mesh.verts.v[i].color));
    }

    // Start fade with explicit len = 25 splits at x = 25, forces start butt cap,
    // and keeps end round cap intact when end.style == path_end_none.
    {
        locus_cleanup(path_free) struct path p = {0};
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(100.0, 0.0));

        path_extrude(&p, (struct path_extrude_opts) {
            .width = 20.0, .tol = 0.25, .cap = path_cap_round,
            .start = { .style = path_end_fade, .mode = path_taper_len, .len = 25.0 },
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        struct bbox bb = path_extrude_bounds(&mesh);
        expect_near(bb.x0, 0.0, 1e-12);     // Forced butt at start
        expect_gt(bb.x1, 105.0);            // End round cap preserved

        size_t zero_a = 0, split_x = 0;
        for (size_t i = 0; i < mesh.verts.len; ++i) {
            struct mesh_vert v = mesh.verts.v[i];
            if (fabs(v.x) < 1e-9) {
                zero_a++;
                expect(rgba_eq(v.color, make_rgba(255, 255, 255, 0)));
            }
            if (fabs(v.x - 25.0) < 1e-9) {
                split_x++;
                expect(rgba_is_nil(v.color) || v.color.a == 255);
            }
            if (v.x > 25.0 + 1e-9)
                expect(rgba_is_nil(v.color));
        }
        expect_eq(zero_a, 3U);
        expect_eq(split_x, 6U); // Shared by [0,25] end and [25,100] start (left/mid/right)
    }

    // End fade with default len <= 0 uses 0.5 * width (= 10.0) and honors start square cap.
    {
        locus_cleanup(path_free) struct path p = {0};
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(100.0, 0.0));

        path_extrude(&p, (struct path_extrude_opts) {
            .width = 20.0, .cap = path_cap_square,
            .end = { .style = path_end_fade, .mode = path_taper_len, .len = 0.0 },
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        struct bbox bb = path_extrude_bounds(&mesh);
        expect_near(bb.x0, -10.0, 1e-12); // Start square cap preserved
        expect_near(bb.x1, 100.0, 1e-12); // End butt cap forced

        size_t zero_a = 0, split_x = 0;
        for (size_t i = 0; i < mesh.verts.len; ++i) {
            struct mesh_vert v = mesh.verts.v[i];
            if (fabs(v.x - 100.0) < 1e-9) {
                zero_a++;
                expect(rgba_eq(v.color, make_rgba(255, 255, 255, 0)));
            }
            if (fabs(v.x - 90.0) < 1e-9) {
                split_x++;
                expect(rgba_is_nil(v.color) || v.color.a == 255);
            }
        }
        expect_eq(zero_a, 3U);
        expect_eq(split_x, 6U);
    }

    // Overlapping start + end fade scales proportionally (90 + 60 on 100 -> 60 and 40).
    {
        locus_cleanup(path_free) struct path p = {0};
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(100.0, 0.0));

        path_extrude(&p, (struct path_extrude_opts) {
            .width = 10.0,
            .start = { .style = path_end_fade, .mode = path_taper_len, .len = 90.0 },
            .end = { .style = path_end_fade, .mode = path_taper_len, .len = 60.0 },
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        expect_eq(mesh.verts.len, 12U); // 2 centerline-split segments at x = 60
        size_t peak_n = 0;
        for (size_t i = 0; i < mesh.verts.len; ++i) {
            struct mesh_vert v = mesh.verts.v[i];
            if (fabs(v.x - 60.0) < 1e-9) {
                peak_n++;
                expect(rgba_is_nil(v.color) || v.color.a == 255);
            }
            if (fabs(v.x) < 1e-9 || fabs(v.x - 100.0) < 1e-9)
                expect(rgba_eq(v.color, make_rgba(255, 255, 255, 0)));
        }
        expect_eq(peak_n, 6U);
    }

    // path_taper_last_seg fades first/last chord and multi-segment corner join carries ramp alpha.
    {
        locus_cleanup(path_free) struct path p = {0};
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(30.0, 0.0));
        path_push(&p, make_pt(80.0, 0.0));
        path_push(&p, make_pt(100.0, 0.0));

        path_extrude(&p, (struct path_extrude_opts) {
            .width = 10.0,
            .start = { .style = path_end_fade, .mode = path_taper_last_seg },
            .end = { .style = path_end_fade, .mode = path_taper_last_seg },
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        for (size_t i = 0; i < mesh.verts.len; ++i) {
            struct mesh_vert v = mesh.verts.v[i];
            if (fabs(v.x) < 1e-9 || fabs(v.x - 100.0) < 1e-9)
                expect(rgba_eq(v.color, make_rgba(255, 255, 255, 0)));
            else
                expect(rgba_is_nil(v.color) || v.color.a == 255);
        }

        // Corner inside start fade ramp: (0,0)->(20,0)->(20,40) with len=40, join at s=20 -> a=128.
        path_clear(&p);
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(20.0, 0.0));
        path_push(&p, make_pt(20.0, 40.0));
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 8.0, .tol = 0.25, .join = path_join_round,
            .start = { .style = path_end_fade, .mode = path_taper_len, .len = 40.0 },
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        size_t mid_alpha = 0;
        for (size_t i = 0; i < mesh.verts.len; ++i) {
            struct mesh_vert v = mesh.verts.v[i];
            if (pt_dist(mesh_vert_pt(v), make_pt(20.0, 0.0)) < 5.0 &&
                v.x > 10.0 && v.y < 10.0) {
                expect(rgba_eq(v.color, make_rgba(255, 255, 255, 128)));
                mid_alpha++;
            }
        }
        expect_gt(mid_alpha, 2U);
    }

    // Closed path ignores start/end tapering completely.
    {
        locus_cleanup(path_free) struct path p = { .closed = true };
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(80.0, 0.0));
        path_push(&p, make_pt(80.0, 40.0));
        path_push(&p, make_pt(0.0, 40.0));

        locus_cleanup(mesh_free) struct mesh ref = {0};
        path_extrude(&p, (struct path_extrude_opts) { .width = 10.0 }, &ref);
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 10.0,
            .start = { .style = path_end_fade, .len = 20.0 },
            .end = { .style = path_end_triangle, .len = 20.0 },
        }, &mesh);
        expect_eq(mesh.verts.len, ref.verts.len);
        expect_eq(mesh.elems.len, ref.elems.len);
        expect_near(path_signed_area(&mesh), path_signed_area(&ref), 1e-9);
        for (size_t i = 0; i < mesh.verts.len; ++i)
            expect(rgba_is_nil(mesh.verts.v[i].color));
    }

    // Extreme 1e308 overlapping tapers normalize without len_s + len_e overflow.
    {
        locus_cleanup(path_free) struct path p = {0};
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(90.0, 0.0));

        path_extrude(&p, (struct path_extrude_opts) {
            .width = 10.0,
            .start = { .style = path_end_fade, .mode = path_taper_len, .len = 1e308 },
            .end = { .style = path_end_fade, .mode = path_taper_len, .len = 5e307 },
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        expect_eq(mesh.verts.len, 12U); // Split at x = 60 (2 centerline-split quads)
        size_t peak_n = 0;
        for (size_t i = 0; i < mesh.verts.len; ++i) {
            struct mesh_vert v = mesh.verts.v[i];
            if (fabs(v.x - 60.0) < 1e-9) {
                peak_n++;
                expect(rgba_is_nil(v.color) || v.color.a == 255);
            }
            if (fabs(v.x) < 1e-9 || fabs(v.x - 90.0) < 1e-9)
                expect(rgba_eq(v.color, make_rgba(255, 255, 255, 0)));
        }
        expect_eq(peak_n, 6U);
    }

    // Long-plus-short (1e15 + 0.05) end taper preserves exact end fade via suffix arc lengths.
    {
        locus_cleanup(path_free) struct path p = {0};
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(1e15, 0.0));
        path_push(&p, make_pt(1e15, 0.05));

        path_extrude(&p, (struct path_extrude_opts) {
            .width = 1.0,
            .join = path_join_bevel,
            .end = { .style = path_end_fade, .mode = path_taper_len, .len = 0.025 },
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);

        size_t split_n = 0, end_n = 0, corner_n = 0;
        for (size_t i = 0; i < mesh.verts.len; ++i) {
            struct mesh_vert v = mesh.verts.v[i];
            if (v.x < 1e14) continue;
            if (fabs(v.y - 0.025) < 1e-6) {
                split_n++;
                expect(rgba_is_nil(v.color) || v.color.a == 255);
            }
            else if (fabs(v.y - 0.05) < 1e-6) {
                end_n++;
                expect(rgba_eq(v.color, make_rgba(255, 255, 255, 0)));
            }
            else if (fabs(v.y) < 1e-6) {
                corner_n++;
                expect(rgba_is_nil(v.color) || v.color.a == 255);
            }
        }
        expect_eq(split_n, 6U);
        expect_eq(end_n, 3U);
        expect_gt(corner_n, 0U);
    }
}

static void t_path_extrude_taper_triangle(void)
{
    locus_cleanup(mesh_free) struct mesh mesh = {0};

    // Start triangle on straight path across center/left/right alignments: exact area & pinch.
    {
        locus_cleanup(path_free) struct path p = {0};
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(100.0, 0.0));

        // Center: area = 0.5 * 25 * 20 + 75 * 20 = 1750; forced butt start, square end.
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 20.0, .cap = path_cap_square,
            .start = { .style = path_end_triangle, .mode = path_taper_len, .len = 25.0 },
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        expect_near(path_signed_area(&mesh), 1750.0 + 200.0, 1e-9); // +200 from end square cap
        struct bbox bb = path_extrude_bounds(&mesh);
        expect_near(bb.x0, 0.0, 1e-12);
        expect_near(bb.x1, 110.0, 1e-12);

        // Start vertices pinch strictly to (0, 0).
        for (size_t i = 0; i < mesh.verts.len; ++i) {
            if (mesh.verts.v[i].x < 1e-9)
                expect_near(mesh.verts.v[i].y, 0.0, 1e-12);
        }

        // Left align: right rail anchored on y == 0; left rail reaches y == -20 at x == 25.
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 20.0, .align = path_align_left,
            .start = { .style = path_end_triangle, .mode = path_taper_len, .len = 25.0 },
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        expect_near(path_signed_area(&mesh), 1750.0, 1e-9);
        bb = path_extrude_bounds(&mesh);
        expect_near(bb.y0, -20.0, 1e-12);
        expect_near(bb.y1, 0.0, 1e-12);
        for (size_t i = 0; i < mesh.verts.len; ++i) {
            if (mesh.verts.v[i].edge > 0.0f) expect_near(mesh.verts.v[i].y, 0.0, 1e-12);
        }

        // Right align: left rail anchored on y == 0; right rail reaches y == +20 at x == 25.
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 20.0, .align = path_align_right,
            .start = { .style = path_end_triangle, .mode = path_taper_len, .len = 25.0 },
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        expect_near(path_signed_area(&mesh), 1750.0, 1e-9);
        bb = path_extrude_bounds(&mesh);
        expect_near(bb.y0, 0.0, 1e-12);
        expect_near(bb.y1, 20.0, 1e-12);
        for (size_t i = 0; i < mesh.verts.len; ++i) {
            if (mesh.verts.v[i].edge < 0.0f) expect_near(mesh.verts.v[i].y, 0.0, 1e-12);
        }
    }

    // Both ends overlapping triangle taper -> diamond shape of area 0.5 * L * width.
    {
        locus_cleanup(path_free) struct path p = {0};
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(100.0, 0.0));

        path_extrude(&p, (struct path_extrude_opts) {
            .width = 20.0,
            .start = { .style = path_end_triangle, .len = 75.0 },
            .end = { .style = path_end_triangle, .len = 75.0 },
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        expect_near(path_signed_area(&mesh), 1000.0, 1e-9);
        for (size_t i = 0; i < mesh.verts.len; ++i) {
            struct mesh_vert v = mesh.verts.v[i];
            if (fabs(v.x) < 1e-9 || fabs(v.x - 100.0) < 1e-9)
                expect_near(v.y, 0.0, 1e-12);
            else if (fabs(v.x - 50.0) < 1e-9 && fabsf(v.edge) > 0.5f)
                expect_near(fabs(v.y), 10.0, 1e-12);
        }
    }

    // Multi-segment bent path inside triangle taper across joins & alignments.
    {
        locus_cleanup(path_free) struct path p = {0};
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(15.0, 0.0));
        path_push(&p, make_pt(15.0, 20.0));
        path_push(&p, make_pt(50.0, 35.0));
        path_push(&p, make_pt(60.0, 15.0));

        path_check_joins_aligns(test_loc_here(), &p, (struct path_extrude_opts) {
            .width = 16.0, .tol = 0.25,
            .start = { .style = path_end_triangle, .mode = path_taper_len, .len = 40.0 },
            .end = { .style = path_end_triangle, .mode = path_taper_last_seg },
        }, true, true);
    }

    // Single-point path with taper forces butt cap -> empty mesh.
    {
        locus_cleanup(path_free) struct path p = {0};
        path_push(&p, make_pt(10.0, 20.0));
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 16.0, .cap = path_cap_round,
            .start = { .style = path_end_triangle },
        }, &mesh);
        expect_eq(mesh.verts.len, 0U);
        expect_eq(mesh.elems.len, 0U);
    }

    // Short 2-point segments with dual triangle tapers (AFL Signature 3):
    // asymmetric overlap and sub-2*dup_eps segments must retain peak width & positive area.
    {
        locus_cleanup(path_free) struct path p = {0};
        path_push(&p, make_pt(100000.0, 0.0));
        path_push(&p, make_pt(100000.0, 1e-6));

        path_extrude(&p, (struct path_extrude_opts) {
            .width = 76.0, .cap = path_cap_round,
            .start = { .style = path_end_triangle, .mode = path_taper_len, .len = 38.0 },
            .end = { .style = path_end_triangle, .mode = path_taper_last_seg },
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        expect_gt(mesh.verts.len, 4U);
        expect_near(path_signed_area(&mesh), 0.5 * 1e-6 * 76.0, 1e-10);

        // Segment shorter than 2 * dup_eps (6.19e-12 vs dup_eps = 4.02e-12) splits at midpoint.
        path_clear(&p);
        path_push(&p, make_pt(-460.78431372549022, -460.78431372548403));
        path_push(&p, make_pt(-460.78431372549022, -460.78431372549022));
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 4.0, .join = path_join_round, .cap = path_cap_round,
            .start = { .style = path_end_triangle, .mode = path_taper_last_seg },
            .end = { .style = path_end_triangle, .mode = path_taper_last_seg },
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        expect_gt(mesh.verts.len, 4U);
        expect_gt(path_signed_area(&mesh), 0.0);

        // Non-overlapping sub-dup_eps dual tapers preserve full interior peak instead of collapsing.
        path_clear(&p);
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(10.0, 0.0));
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 1.0,
            .start = { .style = path_end_triangle, .mode = path_taper_len, .len = 1e-14 },
            .end = { .style = path_end_triangle, .mode = path_taper_len, .len = 1e-14 },
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        expect_gt(mesh.verts.len, 4U);
        expect_near(path_signed_area(&mesh), 10.0, 1e-9);
    }

    // Shallow bend followed by sharp opposite bend inside a triangle taper:
    // the tilted opposite end edge can cross the inner miter corner even when
    // d_back <= avail_prev (AFL path_fuzz crash id:000042).
    {
        // Narrowing end taper, left shallow turn then 90-deg right turn (left_outer).
        locus_cleanup(path_free) struct path p = {0};
        path_push(&p, make_pt(0.0, -2.0));
        path_push(&p, make_pt(10.0, 0.0));
        path_push(&p, make_pt(11.0, 0.0));
        path_push(&p, make_pt(11.0, 1.0));
        path_check_joins_aligns(test_loc_here(), &p, (struct path_extrude_opts) {
            .width = 20.0, .tol = 0.25,
            .end = { .style = path_end_triangle, .mode = path_taper_len, .len = 10.0 },
        }, true, false);

        // Narrowing end taper, mirrored right shallow turn then 90-deg left turn (!left_outer).
        path_clear(&p);
        path_push(&p, make_pt(0.0, 2.0));
        path_push(&p, make_pt(10.0, 0.0));
        path_push(&p, make_pt(11.0, 0.0));
        path_push(&p, make_pt(11.0, -1.0));
        path_check_joins_aligns(test_loc_here(), &p, (struct path_extrude_opts) {
            .width = 20.0, .tol = 0.25,
            .end = { .style = path_end_triangle, .mode = path_taper_len, .len = 10.0 },
        }, true, false);

        // Widening start taper, sharp left turn then 90-deg right turn (cand crosses start_l->end_l).
        path_clear(&p);
        path_push(&p, make_pt(1.0, -0.5));
        path_push(&p, make_pt(0.134, 0.0));
        path_push(&p, make_pt(1.134, 0.0));
        path_push(&p, make_pt(1.134, 2.0));
        path_check_joins_aligns(test_loc_here(), &p, (struct path_extrude_opts) {
            .width = 1.25, .tol = 0.05,
            .start = { .style = path_end_triangle, .mode = path_taper_len, .len = 2.5 },
        }, true, false);
    }
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

static double path_fuzz_bad_f64(struct test_fuzz *fz)
{
    static constexpr double bad[] = { NAN, INFINITY, -INFINITY };
    return bad[test_fuzz_index(fz, array_len(bad))];
}

static struct pt path_fuzz_pt(struct test_fuzz *fz)
{
    if (test_fuzz_chance(fz, 1, 32)) {
        double v = path_fuzz_bad_f64(fz);
        double o = test_fuzz_f64(fz, -100.0, 100.0);
        return test_fuzz_bool(fz) ? make_pt(v, o) : make_pt(o, v);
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

static double path_fuzz_opt_f64(struct test_fuzz *fz, double min, double max)
{
    if (test_fuzz_chance(fz, 1, 16)) return path_fuzz_bad_f64(fz);
    if (test_fuzz_chance(fz, 1, 8)) return test_fuzz_bool(fz) ? 0.0 : -1.0;
    return test_fuzz_f64(fz, min, max);
}

static void path_fuzz_build(struct test_fuzz *fz, struct path *p)
{
    path_clear(p);
    p->closed = test_fuzz_bool(fz);

    if (test_fuzz_chance(fz, 1, 5)) {
        struct pt cr[6] = {0};
        size_t cr_n = test_fuzz_len(fz, 1, array_len(cr));
        for (size_t i = 0; i < cr_n; ++i)
            cr[i] = make_pt(test_fuzz_f64(fz, -300.0, 300.0), test_fuzz_f64(fz, -300.0, 300.0));
        bool cr_closed = test_fuzz_bool(fz);
        path_catmull_rom(p, cr, cr_n, cr_closed, 1.0);
        return;
    }

    size_t n = test_fuzz_len(fz, 0, 24);
    for (size_t i = 0; i < n; ++i) {
        if (p->pts.len > 0 && test_fuzz_chance(fz, 1, 8)) {
            arr_push(&p->pts, p->pts.v[p->pts.len - 1]);
            continue;
        }
        uint64_t kind = test_fuzz_range(fz, 0, 7);
        if (kind == 0) {
            struct pt batch[4] = {
                path_fuzz_pt(fz), path_fuzz_pt(fz), path_fuzz_pt(fz), path_fuzz_pt(fz),
            };
            path_add_pts(p, batch, test_fuzz_len(fz, 1, 4));
        }
        else if (kind == 1) {
            path_bulge_to(p, path_fuzz_pt(fz), test_fuzz_f64(fz, -2.0, 2.0), 1.0);
        }
        else if (kind == 2) {
            path_quad_to(p, path_fuzz_pt(fz), path_fuzz_pt(fz), 1.0);
        }
        else if (kind == 3) {
            path_cubic_to(p, path_fuzz_pt(fz), path_fuzz_pt(fz), path_fuzz_pt(fz), 1.0);
        }
        else if (test_fuzz_chance(fz, 1, 16)) {
            arr_push(&p->pts, path_fuzz_pt(fz));
        }
        else {
            path_push(p, path_fuzz_pt(fz));
        }
    }
}

static size_t path_fuzz_distinct_count(const struct path *p, double width)
{
    double dup_eps = 1e-12 * locus_max(1.0, width);
    locus_cleanup(arr_cleanup) pt_arr clean = {0};
    for (size_t i = 0; i < p->pts.len; ++i) {
        if (!clean.len) { arr_push(&clean, p->pts.v[i]); continue; }
        struct pt prev = clean.v[clean.len - 1];
        if (!pt_eq(prev, p->pts.v[i]) && pt_dist(prev, p->pts.v[i]) > dup_eps)
            arr_push(&clean, p->pts.v[i]);
    }
    if (p->closed) {
        while (clean.len > 1) {
            struct pt last = clean.v[clean.len - 1];
            if (!pt_eq(last, clean.v[0]) && pt_dist(last, clean.v[0]) > dup_eps)
                break;
            clean.len--;
        }
    }
    return clean.len;
}

static void path_fuzz_check_bounds_and_uv(
        struct test_loc loc, struct mesh *mesh,
        struct path_extrude_opts opts, struct bbox pb)
{
    test_scope_push(loc, "verts=%zu", mesh->verts.len);
    if (mesh->verts.len > 0) {
        double eff_miter = (!isfinite(opts.miter_limit) || opts.miter_limit <= 0.0)
            ? 4.0 : opts.miter_limit;
        double eff_tol = (!isfinite(opts.tol) || opts.tol <= 0.0)
            ? locus_min(geom_default_tol, opts.width * 0.05) : opts.tol;
        if (!isfinite(eff_tol) || eff_tol <= 0.0) eff_tol = geom_default_tol;

        double cscale = locus_max(1.0, locus_max(
                locus_max(fabs(pb.x0), fabs(pb.x1)),
                locus_max(fabs(pb.y0), fabs(pb.y1))));
        double pad = opts.width * locus_max(1.2, eff_miter) + eff_tol + 1e-9 * cscale;
        struct bbox mb = path_extrude_bounds(mesh);
        expect_ge(mb.x0, pb.x0 - pad);
        expect_le(mb.x1, pb.x1 + pad);
        expect_ge(mb.y0, pb.y0 - pad);
        expect_le(mb.y1, pb.y1 + pad);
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
        .x = 12.0, .y = -8.0, .w = 25.0, .h = 15.0, .angle = 0.7f,
    });
    for (size_t i = 0; i < mesh->verts.len; ++i)
        expect(isfinite(mesh->verts.v[i].u) && isfinite(mesh->verts.v[i].v));

    test_scope_pop();
}

static void path_fuzz_poly_rings(struct test_fuzz *fz, struct mesh *mesh,
        struct path_extrude_opts opts)
{
    locus_cleanup(poly_free) struct poly poly = {0};
    static constexpr enum poly_ring_role roles[] = {
        poly_ring_auto, poly_ring_outer, poly_ring_hole,
    };
    size_t rings = test_fuzz_len(fz, 1, 3);
    for (size_t r = 0; r < rings; ++r) {
        enum poly_ring_role role = roles[test_fuzz_index(fz, array_len(roles))];
        double x = test_fuzz_f64(fz, -200.0, 200.0);
        double y = test_fuzz_f64(fz, -200.0, 200.0);
        if (test_fuzz_bool(fz)) {
            poly_add_rect(&poly, x, y, test_fuzz_f64(fz, 5.0, 100.0),
                    test_fuzz_f64(fz, 5.0, 100.0), role);
        }
        else {
            poly_add_ellipse(&poly, make_pt(x, y), test_fuzz_f64(fz, 5.0, 60.0),
                    test_fuzz_f64(fz, 5.0, 60.0), 0.3, 1.0, role);
        }
    }

    arr_push(&mesh->verts, (struct mesh_vert) { .x = 1.0, .y = 1.0 });
    arr_push(&mesh->elems, 0U);
    mesh->edge_aa = true;

    poly_extrude_rings(&poly, opts, mesh);
    path_check_mesh_valid(test_loc_here(), mesh, true);
    if (!f64_is_pos(opts.width)) {
        expect(mesh->verts.len == 0U && mesh->elems.len == 0U && !mesh->edge_aa);
    }
    else if (mesh->elems.len > 0U) {
        double area = path_signed_area(mesh);
        expect_ge(area, -1e-9);
        if (opts.align == path_align_center && opts.width >= 0.01)
            expect_gt(area, 0.0);
    }
}

static struct path_end_opts path_fuzz_end_opts(struct test_fuzz *fz)
{
    static constexpr enum path_end_style styles[] = {
        path_end_none, path_end_fade, path_end_triangle,
    };
    static constexpr enum path_taper_mode modes[] = {
        path_taper_len, path_taper_last_seg,
    };

    return (struct path_end_opts) {
        .style = styles[test_fuzz_index(fz, array_len(styles))],
        .mode = modes[test_fuzz_index(fz, array_len(modes))],
        .len = path_fuzz_opt_f64(fz, 0.1, 200.0),
    };
}

static struct path_extrude_opts path_fuzz_opts(struct test_fuzz *fz)
{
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
    if (test_fuzz_chance(fz, 1, 32)) width = path_fuzz_bad_f64(fz);

    return (struct path_extrude_opts) {
        .width = width,
        .miter_limit = path_fuzz_opt_f64(fz, 0.5, 16.0),
        .tol = path_fuzz_opt_f64(fz, 1e-4, 5.0),
        .tile_len = path_fuzz_opt_f64(fz, 1.0, 200.0),
        .join = joins[test_fuzz_index(fz, array_len(joins))],
        .cap = caps[test_fuzz_index(fz, array_len(caps))],
        .align = aligns[test_fuzz_index(fz, array_len(aligns))],
        .flip_v = test_fuzz_bool(fz),
        .start = path_fuzz_end_opts(fz),
        .end = path_fuzz_end_opts(fz),
    };
}

static void path_fuzz_one(struct test_fuzz *fz, struct path *p, struct mesh *mesh)
{
    path_fuzz_build(fz, p);

    bool all_finite = true;
    bool any_finite = false;
    for (size_t i = 0; i < p->pts.len; ++i) {
        if (pt_finite(p->pts.v[i])) any_finite = true;
        else all_finite = false;
    }

    double len = path_length(p);
    expect(isfinite(len) && len >= 0.0);
    struct bbox pb = path_bounds(p);
    if (any_finite) {
        expect(bbox_finite(pb));
        for (size_t i = 0; i < p->pts.len; ++i)
            if (pt_finite(p->pts.v[i])) expect(bbox_contains(pb, p->pts.v[i]));
    }
    else {
        expect(bbox_is_nil(pb));
    }

    locus_cleanup(path_free) struct path copy = path_clone(p);
    expect_eq(copy.pts.len, p->pts.len);
    expect_eq(copy.closed, p->closed);
    expect_near(path_length(&copy), len, 0.0);

    struct path_extrude_opts opts = path_fuzz_opts(fz);

    // Pre-populate mesh so invalid / empty cases must clear it cleanly.
    arr_push(&mesh->verts, (struct mesh_vert) { .x = 1.0, .y = 1.0 });
    arr_push(&mesh->elems, 0U);
    mesh->edge_aa = true;

    path_extrude(p, opts, mesh);

    bool expect_empty = !f64_is_pos(opts.width) || !all_finite || !p->pts.len;
    size_t distinct_n = (!expect_empty) ? path_fuzz_distinct_count(p, opts.width) : 0;
    bool has_taper = !p->closed &&
        (opts.start.style != path_end_none || opts.end.style != path_end_none);
    if (!expect_empty && (distinct_n == 0 ||
            (distinct_n == 1 && (p->closed || opts.cap == path_cap_butt || has_taper)))) {
        expect_empty = true;
    }

    if (expect_empty) {
        expect(mesh->verts.len == 0U && mesh->elems.len == 0U && !mesh->edge_aa);
    }
    else {
        expect_gt(mesh->verts.len, 0U);
        expect_gt(mesh->elems.len, 0U);
        path_check_mesh_valid(test_loc_here(), mesh, true);
        if (mesh->elems.len > 0U) {
            double area = path_signed_area(mesh);
            expect_ge(area, -1e-9);
            if (opts.align == path_align_center && opts.width >= 0.01)
                expect_gt(area, 0.0);
            path_fuzz_check_bounds_and_uv(test_loc_here(), mesh, opts, pb);
        }
    }

    if (test_fuzz_chance(fz, 1, 4))
        path_fuzz_poly_rings(fz, mesh, opts);
}

static void t_path_fuzz(void)
{
    locus_cleanup(path_free) struct path p = {0};
    locus_cleanup(mesh_free) struct mesh mesh = {0};

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(256);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        path_fuzz_one(&fz, &p, &mesh);
        char err[128] = {0};
        expect_eq(test_stderr_read(err, sizeof(err)), 0U);
    }
}


static void t_path_extrude_corner_uv_and_inner_width(void)
{
    // 1. Round join outer arc advances u continuously instead of smearing one column.
    {
        locus_cleanup(path_free) struct path p = {0};
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(4.0, 0.0));
        path_push(&p, make_pt(4.0, 4.0));

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 1.0,
            .tile_len = 1.0,
            .tol = 0.005,
            .join = path_join_round,
            .align = path_align_center,
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);

        float arc_u_min = 1e9f;
        float arc_u_max = -1e9f;
        size_t arc_n = 0;
        for (size_t i = 0; i < mesh.verts.len; ++i) {
            struct mesh_vert v = mesh.verts.v[i];
            if (v.x >= 4.0 - 1e-6 && v.y <= 0.0 + 1e-6 && v.v < 0.01f) {
                arc_u_min = fminf(arc_u_min, v.u);
                arc_u_max = fmaxf(arc_u_max, v.u);
                arc_n++;
            }
        }
        expect_gt(arc_n, 4U);
        // Quarter circle r=0.5 has arc length pi/4 ~= 0.7854.
        expect_near(arc_u_max - arc_u_min, 0.25 * M_PI, 1e-5);
        // Interior arc verts must progress strictly between arc_u_min and arc_u_max.
        size_t interior_ok = 0;
        for (size_t i = 0; i < mesh.verts.len; ++i) {
            struct mesh_vert v = mesh.verts.v[i];
            if (v.x > 4.0 + 1e-6 && v.y < 0.0 - 1e-6 && v.v < 0.01f &&
                v.u > arc_u_min + 1e-4f && v.u < arc_u_max - 1e-4f)
            {
                interior_ok++;
            }
        }
        expect_gt(interior_ok, 2U);

        // Bevel join outer chord also spans non-zero u (chord len sqrt(0.5) ~= 0.7071).
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 1.0,
            .tile_len = 1.0,
            .join = path_join_bevel,
            .align = path_align_center,
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        float bev_u_min = 1e9f;
        float bev_u_max = -1e9f;
        for (size_t i = 0; i < mesh.verts.len; ++i) {
            struct mesh_vert v = mesh.verts.v[i];
            if (v.v < 0.01f &&
                ((fabs(v.x - 4.0) < 1e-6 && fabs(v.y + 0.5) < 1e-6) ||
                 (fabs(v.x - 4.5) < 1e-6 && fabs(v.y) < 1e-6)))
            {
                bev_u_min = fminf(bev_u_min, v.u);
                bev_u_max = fmaxf(bev_u_max, v.u);
            }
        }
        expect_near(bev_u_max - bev_u_min, sqrt(0.5), 1e-5);
    }

    // 1b. Short diagonal segment between two Round bends keeps exact 1:1 u span
    //     (no outer stretching / cross-rail shear from stealing join arc u).
    {
        locus_cleanup(path_free) struct path p = {0};
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(5.0, 0.0));
        path_push(&p, make_pt(7.0, 1.0));
        path_push(&p, make_pt(7.0, 5.0));

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 2.0,
            .tile_len = 6.0,
            .tol = 0.005,
            .join = path_join_round,
            .align = path_align_center,
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);

        // Segments and joins are emitted strictly in arc-length order:
        // seg0 (6 verts), join0, seg1 (6 verts), join1, seg2 (6 verts).
        // Locate seg1 by finding the 6-vert Center quad starting near (5,0) and ending near (7,1).
        const struct mesh_vert *mid_q = nullptr;
        for (size_t i = 0; i + 6 <= mesh.verts.len; ++i) {
            const struct mesh_vert *q = &mesh.verts.v[i];
            if (fabsf(q[0].v - 0.0f) < 1e-6f && fabsf(q[1].v - 0.0f) < 1e-6f &&
                fabsf(q[2].v - 0.5f) < 1e-6f && fabsf(q[3].v - 0.5f) < 1e-6f &&
                fabsf(q[4].v - 1.0f) < 1e-6f && fabsf(q[5].v - 1.0f) < 1e-6f &&
                q[2].x > 4.5 && q[2].x < 5.8 && q[3].x > 6.2 && q[3].x < 7.5)
            {
                mid_q = q;
                break;
            }
        }
        require(mid_q != nullptr);
        // Every rail (left, center, right) advances u at exact 1 / tile_len along the
        // diagonal direction (zero length-dependent stretch and zero cross-rail shear).
        struct pt d_dir = pt_norm(make_pt(2.0, 1.0));
        expect_near(mid_q[2].v, 0.5f, 1e-6);
        expect_near(mid_q[3].v, 0.5f, 1e-6);
        expect_near(mid_q[1].u - mid_q[0].u,
                pt_dist(mesh_vert_pt(mid_q[0]), mesh_vert_pt(mid_q[1])) / 6.0, 1e-5);
        expect_near(mid_q[4].u - mid_q[5].u,
                pt_dist(mesh_vert_pt(mid_q[5]), mesh_vert_pt(mid_q[4])) / 6.0, 1e-5);
        expect_near(mid_q[3].u - mid_q[2].u,
                pt_dist(mesh_vert_pt(mid_q[2]), mesh_vert_pt(mid_q[3])) / 6.0, 1e-5);
        for (size_t k = 0; k < 6; ++k) {
            double exp_u = mid_q[2].u
                + pt_dot(pt_sub(mesh_vert_pt(mid_q[k]), mesh_vert_pt(mid_q[2])), d_dir) / 6.0;
            expect_near(mid_q[k].u, exp_u, 1e-5);
        }
    }

    // 1e. Mitered segments of mixed lengths (long + short + acute corners) maintain exact
    //     1 / tile_len scale on every rail and zero cross-rail shear regardless of segment length.
    {
        static const struct pt wall_pts[] = {
            { 0.0, 0.0 },
            { 11.0, 0.0 },
            { 5.0, 9.0 },
            { 5.0, 15.0 },
            { 7.25, 15.0 },
            { 6.25, 12.5 },
        };
        locus_cleanup(path_free) struct path p = {0};
        path_add_pts(&p, wall_pts, array_len(wall_pts));

        double tile_len = 4.0;
        locus_cleanup(mesh_free) struct mesh mesh = {0};
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 2.0,
            .tile_len = tile_len,
            .join = path_join_miter,
            .align = path_align_center,
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);

        // 5 trapezoidal miter segments * 6 verts = 30 verts; verify every segment's u gradient.
        require(expect_eq(mesh.verts.len, 30U));
        for (size_t s = 0; s < 5; ++s) {
            const struct mesh_vert *q = &mesh.verts.v[s * 6];
            struct pt dir = pt_norm(pt_sub(wall_pts[s + 1], wall_pts[s]));
            for (size_t k = 0; k < 6; ++k) {
                double exp_u = q[2].u
                    + pt_dot(pt_sub(mesh_vert_pt(q[k]), mesh_vert_pt(q[2])), dir) / tile_len;
                expect_near(q[k].u, exp_u, 1e-5);
            }
        }
    }

    // 1f. Sharp hairpin corners exceeding miter_limit across Miter, Bevel, and Round:
    //     - Long hairpin (m_in succeeds): inner connector wedges carry projected u (exact 1/tile_len,
    //       no stretched horizontal blur across the 13g cutout) for Miter->Bevel, Bevel, and Round.
    //     - Short hairpin (m_in exceeds segment length): Miter fallback to Bevel must not
    //       prematurely trim inner rails and leave a missing black notch (matches Bevel area).
    {
        double w = 600.0 / 256.0;
        double tl = 2538.0 / 256.0;

        static const struct pt long_hp[] = {
            { 28.0, 13.0 },
            { 50.0, 13.0 },
            { 28.0, 17.0 },
        };
        locus_cleanup(path_free) struct path p1 = {0};
        path_add_pts(&p1, long_hp, array_len(long_hp));

        enum path_join joins[] = { path_join_miter, path_join_bevel, path_join_round };
        for (size_t j = 0; j < array_len(joins); ++j) {
            locus_cleanup(mesh_free) struct mesh mesh = {0};
            path_extrude(&p1, (struct path_extrude_opts) {
                .width = w,
                .tile_len = tl,
                .miter_limit = 4.0,
                .tol = 0.02,
                .join = joins[j],
                .align = path_align_center,
            }, &mesh);
            path_check_mesh_valid(test_loc_here(), &mesh, true);

            // Inner miter m_in sits ~13g back from P1=(50,13); verify wedge vertices at m_in
            // carry projected u (~1.31 tiles below u(P1)), never equal to u(P1).
            bool saw_proj_mi = false;
            double u_p1_seg0 = 22.0 / tl;
            for (size_t i = 0; i < mesh.verts.len; ++i) {
                struct mesh_vert v = mesh.verts.v[i];
                if (v.x < 40.0 && v.x > 34.0 && fabsf(v.v - 1.0f) < 1e-5f) {
                    if (fabs((double) v.u - (u_p1_seg0 - (50.0 - v.x) / tl)) < 1e-3)
                        saw_proj_mi = true;
                }
            }
            expect(saw_proj_mi);
        }

        static const struct pt short_hp[] = {
            { 44.0, 20.0 },
            { 50.0, 20.0 },
            { 44.0, 22.0 },
        };
        locus_cleanup(path_free) struct path p2 = {0};
        path_add_pts(&p2, short_hp, array_len(short_hp));

        locus_cleanup(mesh_free) struct mesh m_miter = {0};
        locus_cleanup(mesh_free) struct mesh m_bevel = {0};
        path_extrude(&p2, (struct path_extrude_opts) {
            .width = w, .tile_len = tl, .miter_limit = 4.0,
            .join = path_join_miter, .align = path_align_center,
        }, &m_miter);
        path_extrude(&p2, (struct path_extrude_opts) {
            .width = w, .tile_len = tl, .miter_limit = 4.0,
            .join = path_join_bevel, .align = path_align_center,
        }, &m_bevel);
        path_check_mesh_valid(test_loc_here(), &m_miter, true);
        path_check_mesh_valid(test_loc_here(), &m_bevel, true);
        expect_eq(m_miter.elems.len, m_bevel.elems.len);
        expect_near(path_signed_area(&m_miter), path_signed_area(&m_bevel), 1e-9);
    }

    // 1g. Tight Auto-Smooth (Catmull-Rom) hairpin where local curvature radius R < hw:
    //     inner rails clip proportionally to r_safe with matching (v_eff, edge_eff)
    //     so outer border texture (v = 1.0) never swings across the interior floor.
    {
        static const struct pt cr_pts[] = {
            { 24.0, 14.0 },
            { 43.0, 14.0 },
            { 24.0, 19.0 },
        };
        locus_cleanup(path_free) struct path p = {0};
        path_catmull_rom(&p, cr_pts, array_len(cr_pts), false, 0.02);
        require(p.pts.len > 10U);

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 3.0,
            .tile_len = 6.0,
            .tol = 0.02,
            .join = path_join_round,
            .align = path_align_center,
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);

        bool saw_clipped_inner = false;
        for (size_t i = 0; i < mesh.verts.len; ++i) {
            struct mesh_vert v = mesh.verts.v[i];
            if (v.v > 0.501f && v.v < 0.99f && v.edge > 0.001f && v.edge < 0.99f)
                saw_clipped_inner = true;
        }
        expect(saw_clipped_inner);
    }

    // 1c. Triangle taper start & end tips carry symmetric center_v (0.5) & center_edge (0.0).
    {
        locus_cleanup(path_free) struct path p = {0};
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(6.0, 0.0));

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 2.0,
            .tile_len = 2.0,
            .align = path_align_center,
            .start = { .style = path_end_triangle, .mode = path_taper_len, .len = 1.5 },
            .end   = { .style = path_end_triangle, .mode = path_taper_len, .len = 1.5 },
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);

        bool saw_start_tip = false, saw_end_tip = false;
        for (size_t i = 0; i < mesh.verts.len; ++i) {
            struct mesh_vert v = mesh.verts.v[i];
            if (fabs(v.x - 0.0) < 1e-6 && fabs(v.y - 0.0) < 1e-6) {
                expect_near(v.v, 0.5f, 1e-6);
                expect_near(v.edge, 0.0f, 1e-6);
                saw_start_tip = true;
            }
            if (fabs(v.x - 6.0) < 1e-6 && fabs(v.y - 0.0) < 1e-6) {
                expect_near(v.v, 0.5f, 1e-6);
                expect_near(v.edge, 0.0f, 1e-6);
                saw_end_tip = true;
            }
        }
        expect(saw_start_tip);
        expect(saw_end_tip);
    }

    // 1d. Closed acute triangle with Center alignment splits trapezoidal segments along their
    //     centerline (v = 0.5, edge = 0.0) so sharp miter corners do not kink affine V interpolation.
    {
        static const struct pt tri_pts[] = {
            { 0.0, 0.0 },
            { 6.0, 0.0 },
            { 3.0, 4.0 },
        };
        locus_cleanup(path_free) struct path p = { .closed = true };
        path_add_pts(&p, tri_pts, array_len(tri_pts));

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 0.8,
            .join = path_join_miter,
            .align = path_align_center,
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        size_t center_verts = 0;
        for (size_t i = 0; i < mesh.verts.len; ++i) {
            if (fabs(mesh.verts.v[i].v - 0.5f) < 1e-6 && fabs(mesh.verts.v[i].edge) < 1e-6)
                ++center_verts;
        }
        // 3 trapezoidal segments * 2 centerline endpoints = 6 centerline vertices.
        expect_ge(center_verts, 6U);
    }

    // 2. Closed polygon with short edges: Center keeps full width (no pinch to P),
    //    and one-sided Right keeps all segments non-empty (no vanished walls).
    {
        static const struct pt poly_pts[] = {
            { 0.0, 0.0 },
            { 10.0, 0.0 },
            { 10.0, 2.5 },
            { 0.0, 2.5 },
        };
        locus_cleanup(path_free) struct path p = { .closed = true };
        path_add_pts(&p, poly_pts, array_len(poly_pts));

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        // Center with width=3.6 (hw=1.8 > 2.5/2): inner miter collides on short side.
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 3.6,
            .join = path_join_miter,
            .align = path_align_center,
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        // No inner rail vertex (v == 1.0) should collapse onto centerline corners.
        for (size_t i = 0; i < mesh.verts.len; ++i) {
            struct mesh_vert v = mesh.verts.v[i];
            if (fabsf(v.v - 1.0f) < 1e-5f) {
                for (size_t k = 0; k < array_len(poly_pts); ++k)
                    expect_gt(pt_dist(mesh_vert_pt(v), poly_pts[k]), 0.5);
            }
        }

        // One-sided Right with width=3.6 on same short closed loop: every segment
        // must survive with positive area (4 segments * 2 tris = 24 elems).
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 3.6,
            .join = path_join_miter,
            .align = path_align_right,
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        expect_eq(mesh.elems.len, 24U);
        for (size_t t = 0; t + 2 < mesh.elems.len; t += 3) {
            struct mesh_vert a = mesh.verts.v[mesh.elems.v[t]];
            struct mesh_vert b = mesh.verts.v[mesh.elems.v[t + 1]];
            struct mesh_vert c = mesh.verts.v[mesh.elems.v[t + 2]];
            expect_gt(pt_orient(mesh_vert_pt(a), mesh_vert_pt(b), mesh_vert_pt(c)), 0.0);
        }
    }

    // 2b. Tiny closed over-wide square (L = 1.0 < width = 1.5, Miter): symmetric
    //     inner-rail budget pre-pass makes all 4 corners identical (no closing-seam overshoot).
    {
        static const struct pt sq[] = {
            { 0.0, 0.0 },
            { 1.0, 0.0 },
            { 1.0, 1.0 },
            { 0.0, 1.0 },
        };
        locus_cleanup(path_free) struct path p = { .closed = true };
        path_add_pts(&p, sq, array_len(sq));

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 1.5,
            .join = path_join_miter,
            .align = path_align_center,
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);

        // Every inner corner vertex (inside [0,1]^2) must sit symmetrically at the same
        // distance from its corner and carry the exact same proportionally clipped v_eff.
        float ref_v = -1.0f;
        double ref_d = -1.0;
        size_t inner_n = 0;
        for (size_t i = 0; i < mesh.verts.len; ++i) {
            struct mesh_vert v = mesh.verts.v[i];
            if (v.x > 0.01 && v.x < 0.99 && v.y > 0.01 && v.y < 0.99 && v.v > 0.6f) {
                double d_min = 1e9;
                for (size_t k = 0; k < 4; ++k)
                    d_min = fmin(d_min, pt_dist(mesh_vert_pt(v), sq[k]));
                if (ref_v < 0.0f) { ref_v = v.v; ref_d = d_min; }
                expect_near(v.v, ref_v, 1e-5);
                expect_near(d_min, ref_d, 1e-5);
                expect_lt(v.v, 0.99f);
                inner_n++;
            }
        }
        expect_eq(inner_n, 8U); // 4 segments * 2 shared inner endpoints
    }

    // 2c. Short acute Z-bend under Bevel & Round: bisected inner clipping prevents
    //     any unjoined inner-rail ear from poking outside the Z-bend envelope.
    {
        static const struct pt z_pts[] = {
            { 0.0, 0.0 },
            { 6.0, 0.0 },
            { 4.5, 1.5 },
            { 6.2, 1.5 },
            { 4.7, 3.0 },
            { 0.0, 3.0 },
        };
        locus_cleanup(path_free) struct path p = {0};
        path_add_pts(&p, z_pts, array_len(z_pts));

        enum path_join joins[] = { path_join_bevel, path_join_round };
        for (size_t j = 0; j < array_len(joins); ++j) {
            locus_cleanup(mesh_free) struct mesh mesh = {0};
            path_extrude(&p, (struct path_extrude_opts) {
                .width = 1.5,
                .tol = 0.05,
                .join = joins[j],
                .align = path_align_center,
            }, &mesh);
            path_check_mesh_valid(test_loc_here(), &mesh, true);
            // Inner ears from the short middle connector (y = 1.5) must stay inside [0, 3].
            for (size_t i = 0; i < mesh.verts.len; ++i) {
                struct mesh_vert v = mesh.verts.v[i];
                expect_ge(v.y, -0.76);
                expect_le(v.y, 3.76);
            }
        }
    }

    // 2d. Arc-length draw order: Round join 0 triangles are emitted AFTER seg 0
    //     and BEFORE seg 1 so self-overlapping ribbons never bury later joins.
    {
        locus_cleanup(path_free) struct path p = {0};
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(10.0, 0.0));
        path_push(&p, make_pt(10.0, 10.0));

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 2.0,
            .tol = 0.05,
            .join = path_join_round,
            .align = path_align_center,
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        // Seg 0 has x in [0..10], y in [-1..1] (first 4 tris); seg 1 reaches y == 10 (last 4 tris).
        size_t first_seg1_tri = SIZE_MAX;
        size_t last_join_tri = 0;
        for (size_t t = 0; t + 2 < mesh.elems.len; t += 3) {
            struct mesh_vert a = mesh.verts.v[mesh.elems.v[t]];
            struct mesh_vert b = mesh.verts.v[mesh.elems.v[t + 1]];
            struct mesh_vert c = mesh.verts.v[mesh.elems.v[t + 2]];
            double max_x = fmax(a.x, fmax(b.x, c.x));
            double max_y = fmax(a.y, fmax(b.y, c.y));
            if (max_y > 5.0 && first_seg1_tri == SIZE_MAX) first_seg1_tri = t;
            if (max_x > 10.01 && max_y < 1.01) last_join_tri = t;
        }
        expect_ge(last_join_tri, 12U); // After seg 0's 4 tris (12 elems)
        expect_lt(last_join_tri, first_seg1_tri); // Strictly before seg 1
    }

    // 2e. One-sided growing stair-shadow Triangle tapers (Align: Left & Right):
    //     projective v/edge weights (q = 0 at tip, q = 1 at base) preserve exact
    //     radial v in [0..1] gradients all the way to the pointed tip with 1 triangle.
    {
        locus_cleanup(path_free) struct path p = {0};
        path_push(&p, make_pt(0.0, 0.0));
        path_push(&p, make_pt(20.0, 0.0));

        enum path_align aligns[] = { path_align_left, path_align_right };
        for (size_t a = 0; a < array_len(aligns); ++a) {
            locus_cleanup(mesh_free) struct mesh mesh = {0};
            path_extrude(&p, (struct path_extrude_opts) {
                .width = 4.0,
                .align = aligns[a],
                .start = { .style = path_end_triangle, .mode = path_taper_last_seg },
            }, &mesh);
            path_check_mesh_valid(test_loc_here(), &mesh, true);
            expect(mesh.proj_v);
            expect_eq(mesh.verts.len, 3U);
            expect_eq(mesh.elems.len, 3U);
            expect_near(path_signed_area(&mesh), 40.0, 1e-9);
            size_t tip_q0 = 0, base_v0 = 0, base_v1 = 0;
            for (size_t i = 0; i < mesh.verts.len; ++i) {
                struct mesh_vert v = mesh.verts.v[i];
                if (fabs(v.x) < 1e-6) {
                    if (fabsf(v.q) < 1e-6f) tip_q0++;
                }
                else {
                    expect_near(v.q, 1.0f, 1e-6f);
                    if (fabsf(v.v) < 1e-6f) base_v0++;
                    if (fabsf(v.v - 1.0f) < 1e-6f) base_v1++;
                }
            }
            expect_eq(tip_q0, 1U);
            expect_eq(base_v0, 1U);
            expect_eq(base_v1, 1U);
        }
    }

    // 2f. Geometry limit diagnostics (path_extrude_diag): clean -> ok, tight inner >70% -> warn,
    //     inner clip -> over, miter near/over limit -> warn/over, and non-adjacent overlap -> over.
    {
        locus_cleanup(mesh_free) struct mesh mesh = {0};
        locus_cleanup(path_extrude_diag_free) struct path_extrude_diag diag = {0};

        // Clean 90-deg corner with plenty of leg length -> ok.
        locus_cleanup(path_free) struct path clean = {0};
        path_push(&clean, make_pt(0.0, 0.0));
        path_push(&clean, make_pt(10.0, 0.0));
        path_push(&clean, make_pt(10.0, 10.0));
        path_extrude(&clean, (struct path_extrude_opts) {
            .width = 2.0, .join = path_join_miter, .diag = &diag,
        }, &mesh);
        expect_eq(diag.worst, path_limit_ok);
        expect_eq(diag.flags, path_limit_flag_none);
        expect_eq(diag.seg_level.len, 2U);
        expect_eq(diag.seg_level.v[0], path_limit_ok);
        expect_eq(diag.seg_level.v[1], path_limit_ok);

        // Closed 2.0x2.0 square with width = 1.5 (hw = 0.75, 1.50/2.0 = 75% > 70%) -> warn (tight_inner).
        locus_cleanup(path_free) struct path warn_sq = { .closed = true };
        path_push(&warn_sq, make_pt(0.0, 0.0));
        path_push(&warn_sq, make_pt(2.0, 0.0));
        path_push(&warn_sq, make_pt(2.0, 2.0));
        path_push(&warn_sq, make_pt(0.0, 2.0));
        path_extrude(&warn_sq, (struct path_extrude_opts) {
            .width = 1.5, .join = path_join_miter, .diag = &diag,
        }, &mesh);
        expect_eq(diag.worst, path_limit_warn);
        expect((diag.flags & path_limit_flag_tight_inner) != 0);

        // Closed 1.0x1.0 square with width = 1.5 (clipped) -> over (tight_inner).
        locus_cleanup(path_free) struct path over_sq = { .closed = true };
        path_push(&over_sq, make_pt(0.0, 0.0));
        path_push(&over_sq, make_pt(1.0, 0.0));
        path_push(&over_sq, make_pt(1.0, 1.0));
        path_push(&over_sq, make_pt(0.0, 1.0));
        path_extrude(&over_sq, (struct path_extrude_opts) {
            .width = 1.5, .join = path_join_miter, .diag = &diag,
        }, &mesh);
        expect_eq(diag.worst, path_limit_over);
        expect((diag.flags & path_limit_flag_tight_inner) != 0);

        // Sharp 20-deg hairpin with miter_limit = 4.0 -> over (miter_limit).
        double ang = 20.0 * M_PI / 180.0;
        locus_cleanup(path_free) struct path spike = {0};
        path_push(&spike, make_pt(0.0, 0.0));
        path_push(&spike, make_pt(20.0, 0.0));
        path_push(&spike, make_pt(20.0 - 20.0 * cos(ang), 20.0 * sin(ang)));
        path_extrude(&spike, (struct path_extrude_opts) {
            .width = 1.0, .miter_limit = 4.0, .join = path_join_miter, .diag = &diag,
        }, &mesh);
        expect_eq(diag.worst, path_limit_over);
        expect((diag.flags & path_limit_flag_miter_limit) != 0);

        // Tight U-bend whose parallel legs are 0.8 apart with width = 1.5 -> over (overlap).
        locus_cleanup(path_free) struct path overlap = {0};
        path_push(&overlap, make_pt(0.0, 0.0));
        path_push(&overlap, make_pt(8.0, 0.0));
        path_push(&overlap, make_pt(8.0, 0.8));
        path_push(&overlap, make_pt(0.0, 0.8));
        path_extrude(&overlap, (struct path_extrude_opts) {
            .width = 1.5, .join = path_join_round, .diag = &diag,
        }, &mesh);
        expect_eq(diag.worst, path_limit_over);
        expect((diag.flags & path_limit_flag_overlap) != 0);
        expect_eq(diag.seg_level.v[0], path_limit_over);
        expect_eq(diag.seg_level.v[2], path_limit_over);
    }

    // 3. Closed loop round join preserves monotonic u along last segment (no negative wrap).
    {
        static const struct pt tri[] = {
            { 0.0, 0.0 },
            { 4.0, 0.0 },
            { 2.0, 3.0 },
        };
        locus_cleanup(path_free) struct path p = { .closed = true };
        path_add_pts(&p, tri, array_len(tri));

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 1.0,
            .tile_len = 1.0,
            .tol = 0.05,
            .join = path_join_round,
            .align = path_align_center,
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        for (size_t i = 0; i < mesh.verts.len; ++i)
            expect_ge(mesh.verts.v[i].u, -1e-5f);
    }

    // 4. Tight Catmull-Rom S-curve stays within half-width with non-negative tris.
    {
        static const struct pt ctrl[] = {
            { 0.0, 0.0 },
            { 2.0, 0.0 },
            { 2.0, 1.5 },
            { 0.0, 1.5 },
            { 0.0, 3.0 },
            { 2.0, 3.0 },
        };
        locus_cleanup(path_free) struct path p = {0};
        path_catmull_rom(&p, ctrl, array_len(ctrl), false, 0.01);
        locus_cleanup(mesh_free) struct mesh mesh = {0};
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 1.0,
            .tile_len = 1.0,
            .tol = 0.01,
            .join = path_join_round,
            .align = path_align_center,
        }, &mesh);
        path_check_mesh_valid(test_loc_here(), &mesh, true);
        for (size_t i = 0; i < mesh.verts.len; ++i) {
            struct pt vp = mesh_vert_pt(mesh.verts.v[i]);
            double best = 1e30;
            for (size_t j = 0; j + 1 < p.pts.len; ++j) {
                struct pt a = p.pts.v[j], b = p.pts.v[j + 1];
                struct pt ab = pt_sub(b, a);
                double l2 = pt_len2(ab);
                double t = l2 > 0.0 ? locus_bound(pt_dot(pt_sub(vp, a), ab) / l2, 0.0, 1.0) : 0.0;
                double d = pt_dist(vp, pt_madd(a, ab, t));
                if (d < best) best = d;
            }
            expect_le(best, 0.5 + 1e-4);
        }
    }

    // 5. Extreme-scale overlap diagnostics (w=1e200, w=1e-170) & huge diagonal delta
    //    must neither overflow/underflow squared distance nor produce NaN inner budgets.
    {
        // Huge width (w=1e200): unnormalized (0.92*w)^2 would overflow to +Inf.
        {
            double s = 1e200;
            locus_cleanup(path_free) struct path p = {0};
            path_push(&p, make_pt(0.0, 0.0));
            path_push(&p, make_pt(8.0 * s, 0.0));
            path_push(&p, make_pt(8.0 * s, 0.5 * s));
            path_push(&p, make_pt(0.0, 0.5 * s));
            locus_cleanup(mesh_free) struct mesh mesh = {0};
            locus_cleanup(path_extrude_diag_free) struct path_extrude_diag diag = {0};
            path_extrude(&p, (struct path_extrude_opts) {
                .width = s, .tile_len = s, .join = path_join_round, .diag = &diag,
            }, &mesh);
            expect_eq(diag.worst, path_limit_over);
            expect((diag.flags & path_limit_flag_overlap) != 0);
        }

        // Tiny width (w=1e-170) with unit-length legs: unnormalized (0.92*w)^2 would
        // underflow to 0.0 and miss the non-adjacent 0.5*w close approach.
        {
            double s = 1e-170;
            locus_cleanup(path_free) struct path p = {0};
            path_push(&p, make_pt(0.0, 0.0));
            path_push(&p, make_pt(1.0, 0.0));
            path_push(&p, make_pt(1.0, 1.0));
            path_push(&p, make_pt(0.0, 0.5 * s));
            locus_cleanup(mesh_free) struct mesh mesh = {0};
            locus_cleanup(path_extrude_diag_free) struct path_extrude_diag diag = {0};
            path_extrude(&p, (struct path_extrude_opts) {
                .width = s, .tile_len = 1.0, .join = path_join_round, .diag = &diag,
            }, &mesh);
            expect_eq(diag.worst, path_limit_over);
            expect((diag.flags & path_limit_flag_overlap) != 0);
        }

        // Huge coordinates near 1e308 where req_sl + req_el could overflow double.
        locus_cleanup(path_free) struct path huge = {0};
        path_push(&huge, make_pt(-1e307, 0.0));
        path_push(&huge, make_pt(1e307, 0.0));
        path_push(&huge, make_pt(1e307, 1e307));
        path_push(&huge, make_pt(-1e307, 1e307));
        locus_cleanup(mesh_free) struct mesh mesh = {0};
        locus_cleanup(path_extrude_diag_free) struct path_extrude_diag diag = {0};
        path_extrude(&huge, (struct path_extrude_opts) {
            .width = 1e307, .tile_len = 1e307, .join = path_join_miter, .diag = &diag,
        }, &mesh);
        for (size_t i = 0; i < mesh.verts.len; ++i)
            expect(pt_finite(mesh_vert_pt(mesh.verts.v[i])));
    }

    // 6. Stress 1 Row C acute Z-bend under Miter falls back to Bevel on clipped acute
    //    corners so the middle arms never collapse into a void, and triangle taper emits
    //    32 smooth slices for subpixel-smooth interior bordered textures.
    {
        static const struct pt zbend[] = {
            { 0.0, 0.5 }, { 4.375, 0.5 }, { 3.125, 1.95 },
            { 4.58, 1.95 }, { 3.33, 3.4 }, { 0.0, 3.4 },
        };
        locus_cleanup(path_free) struct path p = {0};
        path_add_pts(&p, zbend, array_len(zbend));

        locus_cleanup(mesh_free) struct mesh m_miter = {0}, m_bevel = {0};
        locus_cleanup(path_extrude_diag_free) struct path_extrude_diag diag = {0};
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 1.5, .tile_len = 1.0, .join = path_join_miter, .diag = &diag,
        }, &m_miter);
        path_extrude(&p, (struct path_extrude_opts) {
            .width = 1.5, .tile_len = 1.0, .join = path_join_bevel,
        }, &m_bevel);
        path_check_mesh_valid(test_loc_here(), &m_miter, true);
        expect_eq(diag.worst, path_limit_over);
        expect((diag.flags & path_limit_flag_miter_limit) != 0);
        // Must have comparable solid coverage to Bevel (no collapsed void).
        expect_ge(path_signed_area(&m_miter), 0.90 * path_signed_area(&m_bevel));

        // Centered triangle taper emits 2 projective triangles (tip + base_l/base_m/base_r = 4 verts).
        locus_cleanup(path_free) struct path tap = {0};
        path_push(&tap, make_pt(0.0, 0.0));
        path_push(&tap, make_pt(4.0, 0.0));
        locus_cleanup(mesh_free) struct mesh m_tap = {0};
        path_extrude(&tap, (struct path_extrude_opts) {
            .width = 1.0, .tile_len = 1.0,
            .start = { .style = path_end_triangle, .mode = path_taper_last_seg },
        }, &m_tap);
        path_check_mesh_valid(test_loc_here(), &m_tap, true);
        expect(m_tap.proj_v);
        expect_eq(m_tap.verts.len, 4U);
        expect_eq(m_tap.elems.len, 6U);
        expect_near(m_tap.verts.v[0].q, 0.0f, 1e-6f);
        expect_near(m_tap.verts.v[1].q, 1.0f, 1e-6f);
        expect_near(path_signed_area(&m_tap), 2.0, 1e-6);

        // AFL++ regression: sub-ULP triangle taper width (4.26e-14 at |coord| = 1e5) must
        // never invert slice triangles via independent pt_lerp rounding across slices.
        locus_cleanup(path_free) struct path sub_ulp = {0};
        path_push(&sub_ulp, make_pt(-205.88235294117652, -205.8823529411755));
        path_push(&sub_ulp, make_pt(-100000.0, 100000.0));
        path_push(&sub_ulp, make_pt(-499.99999254531326, 17.64705963003621));
        path_push(&sub_ulp, make_pt(1e-6, -1e-6));
        path_extrude(&sub_ulp, (struct path_extrude_opts) {
            .width = 4.2632564145606011e-14,
            .join = path_join_miter,
            .start = { .style = path_end_triangle, .mode = path_taper_last_seg },
        }, &m_tap);
        path_check_mesh_valid(test_loc_here(), &m_tap, true);
        expect_ge(path_signed_area(&m_tap), -1e-9);
    }

    // Smooth Catmull-Rom curve with h/R < 0.70 must not trigger spurious
    // tight-bend warnings at adaptive 2:1 subdivision depth seams across tolerances.
    {
        static const struct pt knots[] = {
            { 11.978938876361589,  7.084877929322964 },
            { 10.283029414918117,  8.005733662286682 },
            { 10.119493152510042,  9.834314768864140 },
            { 10.564488710354857, 12.345361130988447 },
            { 11.851797288405926, 14.141236060862163 },
            { 12.153758559800622, 16.461570041052980 },
        };
        static constexpr double tols[] = { 0.0015, 0.003, 0.006, 0.008 };
        double width = 302.0 / 256.0;
        for (size_t ti = 0; ti < array_len(tols); ++ti) {
            locus_cleanup(path_free) struct path cr = {0};
            curve_catmull_rom(&cr.pts, knots, array_len(knots), false, tols[ti]);
            locus_cleanup(mesh_free) struct mesh m_cr = {0};
            locus_cleanup(path_extrude_diag_free) struct path_extrude_diag d_cr = {0};
            path_extrude(&cr, (struct path_extrude_opts) {
                .width = width, .join = path_join_round, .tol = tols[ti], .diag = &d_cr,
            }, &m_cr);
            path_check_mesh_valid(test_loc_here(), &m_cr, true);
            expect_eq(d_cr.worst, path_limit_ok);
        }

        // Sharp U-turn polyline (two 90-deg corners on a 1.2-cell bridge, width=1.0)
        // still triggers tight_inner warning.
        locus_cleanup(path_free) struct path ut = {0};
        path_push(&ut, make_pt(0.0, 0.0));
        path_push(&ut, make_pt(5.0, 0.0));
        path_push(&ut, make_pt(5.0, 1.2));
        path_push(&ut, make_pt(0.0, 1.2));
        locus_cleanup(mesh_free) struct mesh m_ut = {0};
        locus_cleanup(path_extrude_diag_free) struct path_extrude_diag d_ut = {0};
        path_extrude(&ut, (struct path_extrude_opts) {
            .width = 1.0, .join = path_join_round, .diag = &d_ut,
        }, &m_ut);
        expect_eq(d_ut.worst, path_limit_warn);
        expect((d_ut.flags & path_limit_flag_tight_inner) != 0);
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
    test_case(path_extrude_flip_v),
    test_case(path_extrude_taper_fade),
    test_case(path_extrude_taper_triangle),
    test_case(path_extrude_corner_uv_and_inner_width),
    test_fuzz_case(path_fuzz),
};
