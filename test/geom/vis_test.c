/* vis_test.c
   Rémi Attab (remi.attab@gmail.com), 06 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// brute-force ray-cast & geometric invariant oracle
// -----------------------------------------------------------------------------

static size_t vis_test_arc_steps(double r, double tol)
{
    if (tol <= 0.0) tol = geom_default_tol;
    double ratio = tol / r;
    if (!isfinite(ratio) || ratio >= 2.0) return curve_ellipse_min;
    double step = 4.0 * asin(sqrt(0.5 * ratio));
    if (step <= 0.0 || !isfinite(step)) return curve_ellipse_max;
    double raw = ceil((2.0 * M_PI) / step);
    if (!isfinite(raw) || raw >= (double) curve_ellipse_max) return curve_ellipse_max;
    return locus_bound((size_t) raw, curve_ellipse_min, curve_ellipse_max);
}

static bool vis_test_ray_seg(
        struct pt origin, struct pt dir, struct pt a, struct pt b, double *out_t)
{
    struct pt ar = pt_sub(a, origin);
    struct pt br = pt_sub(b, origin);
    _Float128 ax = (_Float128) ar.x;
    _Float128 ay = (_Float128) ar.y;
    _Float128 bx = (_Float128) br.x;
    _Float128 by = (_Float128) br.y;
    _Float128 v2x = bx - ax;
    _Float128 v2y = by - ay;
    _Float128 len2 = v2x * v2x + v2y * v2y;
    if (len2 == 0) return false;

    _Float128 denom = (_Float128) dir.x * v2y - (_Float128) dir.y * v2x;
    if (denom == 0) return false;

    _Float128 t1 = (ax * v2y - ay * v2x) / denom;
    _Float128 t2 = (ax * (_Float128) dir.y - ay * (_Float128) dir.x) / denom;
    if (t1 <= 0 || t2 < -1e-12 || t2 > 1 + 1e-12) return false;
    *out_t = (double) t1;
    return true;
}

static double vis_test_norm_angle(double a)
{
    double two_pi = 2.0 * M_PI;
    a = fmod(a, two_pi);
    if (a < 0.0) a += two_pi;
    return a;
}

static bool vis_test_angle_in_cone(double a, double dir, double spread)
{
    double d = vis_test_norm_angle(a - dir);
    if (d > M_PI) d -= 2.0 * M_PI;
    return fabs(d) <= spread + 1e-9;
}

static bool vis_test_ray_near_endpoint(
        struct pt origin,
        struct pt dir,
        const struct vis_seg *segs,
        size_t len,
        const struct pt *poly_pts,
        size_t poly_len)
{
    double a_dir = atan2(dir.y, dir.x);
    for (size_t i = 0; i < len; ++i) {
        struct pt p[2] = { segs[i].a, segs[i].b };
        for (size_t k = 0; k < 2; ++k) {
            struct pt d = pt_sub(p[k], origin);
            if (pt_len2(d) <= 1e-18) continue;
            double da = fabs(vis_test_norm_angle(atan2(d.y, d.x) - a_dir));
            if (da > M_PI) da = 2.0 * M_PI - da;
            if (da < 1e-5) return true;
        }
    }
    for (size_t i = 0; i < poly_len; ++i) {
        struct pt d = pt_sub(poly_pts[i], origin);
        if (pt_len2(d) <= 1e-18) continue;
        double da = fabs(vis_test_norm_angle(atan2(d.y, d.x) - a_dir));
        if (da > M_PI) da = 2.0 * M_PI - da;
        if (da < 1e-5) return true;
    }
    return false;
}

static void vis_test_append_enclosure(
        struct pt origin, struct vis_opts opts, vis_seg_arr *all)
{
    if (opts.max_radius > 0.0) {
        size_t steps = vis_test_arc_steps(opts.max_radius, opts.tol);
        double step_a = (2.0 * M_PI) / (double) steps;
        struct pt first = pt_polar(origin, opts.max_radius, 0.0);
        struct pt prev = first;
        for (size_t i = 1; i < steps; ++i) {
            struct pt cur = pt_polar(origin, opts.max_radius, (double) i * step_a);
            vis_seg_add(all, prev, cur);
            prev = cur;
        }
        vis_seg_add(all, prev, first);
    }

    if (bbox_finite(opts.bounds) &&
        origin.x > opts.bounds.x0 && origin.x < opts.bounds.x1 &&
        origin.y > opts.bounds.y0 && origin.y < opts.bounds.y1) {
        struct pt c0 = make_pt(opts.bounds.x0, opts.bounds.y0);
        struct pt c1 = make_pt(opts.bounds.x1, opts.bounds.y0);
        struct pt c2 = make_pt(opts.bounds.x1, opts.bounds.y1);
        struct pt c3 = make_pt(opts.bounds.x0, opts.bounds.y1);
        vis_seg_add(all, c0, c1);
        vis_seg_add(all, c1, c2);
        vis_seg_add(all, c2, c3);
        vis_seg_add(all, c3, c0);
    }
}

static void vis_check_poly_valid(
        struct test_loc loc,
        struct pt origin,
        const struct vis_seg *segs,
        size_t len,
        struct vis_opts opts,
        const struct poly *out,
        bool check_rays)
{
    test_scope_push(loc, "len=%zu verts=%zu", len, out->verts.len);

    expect_eq(out->rings.len, 1U);
    if (out->rings.len != 1) { test_scope_pop(); return; }

    struct poly_ring r = out->rings.v[0];
    expect_eq(r.role, poly_ring_outer);
    expect_ge(r.len, 3U);
    expect_eq(r.off + r.len, out->verts.len);

    for (uint32_t i = 0; i < r.len; ++i)
        expect_f(pt_finite(out->verts.v[r.off + i]), "non-finite vert %u", i);

    double area = poly_ring_signed_area(out, 0);
    expect_gt(area, 0.0);

    bool use_cone = (opts.spread > 0.0 && opts.spread < M_PI);
    bool check_bounds = bbox_finite(opts.bounds) &&
        origin.x > opts.bounds.x0 && origin.x < opts.bounds.x1 &&
        origin.y > opts.bounds.y0 && origin.y < opts.bounds.y1;

    double eps = 1e-7 * fmax(1.0, opts.max_radius > 0.0 ? opts.max_radius :
            fmax(bbox_w(opts.bounds), bbox_h(opts.bounds)));

    const struct pt *pts = out->verts.v + r.off;
    for (uint32_t i = 0; i < r.len; ++i) {
        struct pt a = pts[i];
        struct pt b = pts[(i + 1 == r.len) ? 0 : (i + 1)];
        expect_gt(pt_dist(a, b), 0.0);

        if (opts.max_radius > 0.0)
            expect_le(pt_dist(origin, a), opts.max_radius + eps);
        if (check_bounds) {
            expect_ge(a.x, opts.bounds.x0 - eps);
            expect_le(a.x, opts.bounds.x1 + eps);
            expect_ge(a.y, opts.bounds.y0 - eps);
            expect_le(a.y, opts.bounds.y1 + eps);
        }

        if (!use_cone) {
            expect_ge(pt_orient(origin, a, b), -eps * fmax(1.0, pt_dist(origin, a)));
        }
        else if (pt_dist(origin, a) > 1e-9 && pt_dist(origin, b) > 1e-9) {
            expect_ge(pt_orient(origin, a, b), -eps * fmax(1.0, pt_dist(origin, a)));
        }
    }

    // Triangulation compatibility & area consistency.
    {
        locus_cleanup(mesh_free) struct mesh mesh = {0};
        bool tri_ok = poly_triangulate(out, &mesh);
        expect(tri_ok);
        if (tri_ok) {
            expect_gt(mesh.elems.len, 0U);
            double tri_area = 0.0;
            for (size_t i = 0; i + 2 < mesh.elems.len; i += 3) {
                struct pt a = mesh_vert_pt(mesh.verts.v[mesh.elems.v[i]]);
                struct pt b = mesh_vert_pt(mesh.verts.v[mesh.elems.v[i + 1]]);
                struct pt c = mesh_vert_pt(mesh.verts.v[mesh.elems.v[i + 2]]);
                tri_area += 0.5 * fabs(pt_orient(a, b, c));
            }
            expect_near(tri_area, area, fmax(1e-6, area * 1e-7));
        }
    }

    if (check_rays) {
        locus_cleanup(arr_cleanup) vis_seg_arr all = {0};
        if (len) arr_append(&all, segs, len);
        vis_test_append_enclosure(origin, opts, &all);

        // Cast rays through edge midpoints and uniform directions around origin.
        for (uint32_t i = 0; i < r.len; ++i) {
            struct pt a = pts[i];
            struct pt b = pts[(i + 1 == r.len) ? 0 : (i + 1)];
            if (pt_dist(origin, a) <= 1e-9 || pt_dist(origin, b) <= 1e-9) continue;

            struct pt mid = pt_mid(a, b);
            struct pt dir = pt_norm(pt_sub(mid, origin));
            if (pt_is_nil(dir)) continue;

            double ang = atan2(dir.y, dir.x);
            if (use_cone && !vis_test_angle_in_cone(ang, opts.dir, opts.spread - 1e-5))
                continue;
            if (vis_test_ray_near_endpoint(origin, dir, all.v, all.len, pts, r.len))
                continue;

            double best_brute = INFINITY;
            for (size_t s = 0; s < all.len; ++s) {
                struct pt ar = pt_sub(all.v[s].a, origin);
                struct pt br = pt_sub(all.v[s].b, origin);
                _Float128 c = (_Float128) ar.x * (_Float128) br.y - (_Float128) ar.y * (_Float128) br.x;
                if (c == 0) continue;
                _Float128 dx = (_Float128) br.x - (_Float128) ar.x;
                _Float128 dy = (_Float128) br.y - (_Float128) ar.y;
                double max_c = locus_max(
                        locus_max(fabs(ar.x), fabs(ar.y)),
                        locus_max(fabs(br.x), fabs(br.y)));
                _Float128 tol = (_Float128) 0x1p-49 * (_Float128) max_c;
                if ((c * c) <= (tol * tol) * (dx * dx + dy * dy)) continue;
                double t = 0.0;
                if (vis_test_ray_seg(origin, dir, all.v[s].a, all.v[s].b, &t))
                    best_brute = fmin(best_brute, t);
            }

            double best_poly = INFINITY;
            size_t poly_hits = 0;
            for (uint32_t k = 0; k < r.len; ++k) {
                double t = 0.0;
                struct pt p0 = pts[k];
                struct pt p1 = pts[(k + 1 == r.len) ? 0 : (k + 1)];
                if (pt_dist(origin, p0) <= 1e-9 || pt_dist(origin, p1) <= 1e-9)
                    continue;
                if (vis_test_ray_seg(origin, dir, p0, p1, &t)) {
                    if (t <= 1e-9 &&
                        fabs(pt_orient(p0, p1, origin)) <= 1e-11 * pt_dist(p0, p1))
                        continue;
                    best_poly = fmin(best_poly, t);
                    poly_hits++;
                }
            }

            expect_eq(poly_hits, 1U);
            expect(isfinite(best_brute));
            expect_near(best_poly, best_brute, fmax(1e-6, best_brute * 1e-6));
        }
    }

    test_scope_pop();
}


// -----------------------------------------------------------------------------
// deterministic unit tests
// -----------------------------------------------------------------------------

static void t_vis_empty_and_enclosure(void)
{
    // Empty walls with bbox enclosure -> exact 4-vertex CW rectangle.
    {
        struct vis_opts opts = { .bounds = make_bbox(10.0, 20.0, 110.0, 80.0) };
        locus_cleanup(poly_free) struct poly out = {0};
        expect(vis_poly(make_pt(40.0, 50.0), nullptr, 0, opts, &out));
        vis_check_poly_valid(test_loc_here(), make_pt(40.0, 50.0), nullptr, 0, opts, &out, true);
        expect_eq(out.verts.len, 4U);
        expect_near(poly_area(&out), 100.0 * 60.0, 1e-9);
    }

    // Empty walls with max_radius circle enclosure -> regular CW polygon.
    {
        struct vis_opts opts = { .max_radius = 100.0, .tol = 0.25 };
        struct pt origin = make_pt(25.0, -15.0);
        locus_cleanup(poly_free) struct poly out = {0};
        expect(vis_poly(origin, nullptr, 0, opts, &out));
        vis_check_poly_valid(test_loc_here(), origin, nullptr, 0, opts, &out, true);

        size_t steps = vis_test_arc_steps(100.0, 0.25);
        expect_eq(out.verts.len, steps);
        double exp_area = 0.5 * (double) steps * 100.0 * 100.0 * sin((2.0 * M_PI) / (double) steps);
        expect_near(poly_area(&out), exp_area, 1e-6);
    }

    // Combined max_radius + bounds crossing each other -> clipped rounded square.
    {
        struct vis_opts opts = {
            .bounds = make_bbox(-50.0, -50.0, 50.0, 50.0),
            .max_radius = 60.0,
            .tol = 0.25,
        };
        locus_cleanup(poly_free) struct poly out = {0};
        expect(vis_poly(pt_nil(), nullptr, 0, opts, &out));
        vis_check_poly_valid(test_loc_here(), pt_nil(), nullptr, 0, opts, &out, true);
        expect_lt(poly_area(&out), 10000.0);
        expect_gt(poly_area(&out), 9000.0);
    }
}

static void t_vis_walls_corners_and_crossings(void)
{
    struct bbox box = make_bbox(-100.0, -100.0, 100.0, 100.0);
    struct vis_opts opts = { .bounds = box };

    // Single wall shadow: (50, -50) -> (50, 50) blocks entire right quadrant x > 50, |y| < x.
    // Lit area = 40000 - (trapezoid behind wall: bases 100 and 200, height 50 -> area 7500).
    {
        struct vis_seg segs[] = {
            { make_pt(50.0, -50.0), make_pt(50.0, 50.0) },
        };
        locus_cleanup(poly_free) struct poly out = {0};
        expect(vis_poly(pt_nil(), segs, array_len(segs), opts, &out));
        vis_check_poly_valid(test_loc_here(), pt_nil(), segs, array_len(segs), opts, &out, true);
        expect_near(poly_area(&out), 40000.0 - 7500.0, 1e-6);
        expect(poly_contains(&out, make_pt(25.0, 0.0)));
        expect(!poly_contains(&out, make_pt(75.0, 0.0)));
    }

    // Closed inner room inside larger bounds -> light stays strictly inside inner room.
    {
        vis_seg_arr segs = {0};
        locus_cleanup(arr_cleanup) vis_seg_arr cleanup = {0};
        vis_seg_add(&segs, make_pt(-20.0, -30.0), make_pt(40.0, -30.0));
        vis_seg_add(&segs, make_pt(40.0, -30.0), make_pt(40.0, 20.0));
        vis_seg_add(&segs, make_pt(40.0, 20.0), make_pt(-20.0, 20.0));
        vis_seg_add(&segs, make_pt(-20.0, 20.0), make_pt(-20.0, -30.0));
        cleanup = segs;

        locus_cleanup(poly_free) struct poly out = {0};
        expect(vis_poly(pt_nil(), cleanup.v, cleanup.len, opts, &out));
        vis_check_poly_valid(test_loc_here(), pt_nil(), cleanup.v, cleanup.len, opts, &out, true);
        expect_eq(out.verts.len, 4U);
        expect_near(poly_area(&out), 60.0 * 50.0, 1e-6);
        expect(!poly_contains(&out, make_pt(60.0, 0.0)));
    }

    // Shared corner sitting directly on +X ray (no light leak through joint).
    {
        struct vis_seg segs[] = {
            { make_pt(20.0, -30.0), make_pt(30.0, 0.0) },
            { make_pt(30.0, 0.0), make_pt(20.0, 30.0) },
        };
        locus_cleanup(poly_free) struct poly out = {0};
        expect(vis_poly(pt_nil(), segs, array_len(segs), opts, &out));
        vis_check_poly_valid(test_loc_here(), pt_nil(), segs, array_len(segs), opts, &out, true);
        expect(!poly_contains(&out, make_pt(50.0, 0.0)));
        expect(!poly_contains(&out, make_pt(80.0, 0.0)));
    }

    // Crossing X walls forming a V barrier facing origin.
    {
        struct vis_seg segs[] = {
            { make_pt(20.0, -40.0), make_pt(60.0, 40.0) },
            { make_pt(60.0, -40.0), make_pt(20.0, 40.0) },
        };
        locus_cleanup(poly_free) struct poly out = {0};
        expect(vis_poly(pt_nil(), segs, array_len(segs), opts, &out));
        vis_check_poly_valid(test_loc_here(), pt_nil(), segs, array_len(segs), opts, &out, true);
        expect(poly_contains(&out, make_pt(30.0, 0.0)));
        expect(!poly_contains(&out, make_pt(45.0, 0.0)));
    }

    // T-junction: vertical bar hits middle of horizontal bar and diagonal T-junction.
    {
        struct vis_seg segs[] = {
            { make_pt(20.0, -40.0), make_pt(20.0, 40.0) },
            { make_pt(20.0, 0.0), make_pt(80.0, 0.0) },
            { make_pt(-60.0, -40.0), make_pt(0.0, -40.0) },
            { make_pt(-30.0, -40.0), make_pt(-30.0, 10.0) },
        };
        locus_cleanup(poly_free) struct poly out = {0};
        expect(vis_poly(pt_nil(), segs, array_len(segs), opts, &out));
        vis_check_poly_valid(test_loc_here(), pt_nil(), segs, array_len(segs), opts, &out, true);
        expect(!poly_contains(&out, make_pt(50.0, 0.0)));
        expect(!poly_contains(&out, make_pt(-50.0, -60.0)));
    }

    // Overlapping & duplicate walls (reversed and partial overlaps) -> identical to merged span.
    {
        struct vis_seg segs[] = {
            { make_pt(30.0, -30.0), make_pt(30.0, 30.0) },
            { make_pt(30.0, 30.0), make_pt(30.0, -30.0) },
            { make_pt(30.0, -10.0), make_pt(30.0, 50.0) },
            { make_pt(30.0, -50.0), make_pt(30.0, 10.0) },
        };
        struct vis_seg ref[] = {
            { make_pt(30.0, -50.0), make_pt(30.0, 50.0) },
        };
        locus_cleanup(poly_free) struct poly out = {0};
        locus_cleanup(poly_free) struct poly expected = {0};
        expect(vis_poly(pt_nil(), segs, array_len(segs), opts, &out));
        expect(vis_poly(pt_nil(), ref, array_len(ref), opts, &expected));
        vis_check_poly_valid(test_loc_here(), pt_nil(), segs, array_len(segs), opts, &out, true);
        expect_near(poly_area(&out), poly_area(&expected), 1e-6);
    }
}

static void t_vis_degeneracies_and_origin_on_wall(void)
{
    struct vis_opts opts = { .bounds = make_bbox(-100.0, -100.0, 100.0, 100.0) };

    // Zero-length walls, collinear radial walls, and wall passing directly through origin.
    struct vis_seg segs[] = {
        { make_pt(10.0, 10.0), make_pt(10.0, 10.0) },    // zero length
        { make_pt(20.0, 0.0), make_pt(80.0, 0.0) },      // collinear radial (+X)
        { make_pt(-50.0, -50.0), make_pt(50.0, 50.0) },  // passes directly through origin!
        { make_pt(-60.0, 20.0), make_pt(-60.0, -20.0) }, // real blocker on left
    };
    struct vis_seg ref[] = {
        { make_pt(-60.0, 20.0), make_pt(-60.0, -20.0) },
    };

    locus_cleanup(poly_free) struct poly out = {0};
    locus_cleanup(poly_free) struct poly expected = {0};
    expect(vis_poly(pt_nil(), segs, array_len(segs), opts, &out));
    expect(vis_poly(pt_nil(), ref, array_len(ref), opts, &expected));
    vis_check_poly_valid(test_loc_here(), pt_nil(), segs, array_len(segs), opts, &out, true);
    expect_near(poly_area(&out), poly_area(&expected), 1e-6);
}

static void t_vis_spotlight_cones(void)
{
    struct bbox box = make_bbox(-100.0, -100.0, 100.0, 100.0);

    // 90-degree cone straddling +X (dir = 0, spread = pi/4) in empty box:
    // triangle (0,0) -> (100,-100) -> (100,100), area = 10000.
    {
        struct vis_opts opts = { .bounds = box, .dir = 0.0, .spread = 0.25 * M_PI };
        locus_cleanup(poly_free) struct poly out = {0};
        expect(vis_poly(pt_nil(), nullptr, 0, opts, &out));
        vis_check_poly_valid(test_loc_here(), pt_nil(), nullptr, 0, opts, &out, true);
        expect_eq(out.verts.len, 3U);
        expect_near(poly_area(&out), 10000.0, 1e-6);
    }

    // Narrow cone (spread = pi/12) with max_radius = 80 at arbitrary angle.
    {
        struct vis_opts opts = {
            .max_radius = 80.0,
            .dir = 1.2,
            .spread = M_PI / 12.0,
            .tol = 0.1,
        };
        struct vis_seg segs[] = {
            { make_pt(0.0, 30.0), make_pt(60.0, 30.0) },
        };
        locus_cleanup(poly_free) struct poly out = {0};
        expect(vis_poly(pt_nil(), segs, array_len(segs), opts, &out));
        vis_check_poly_valid(test_loc_here(), pt_nil(), segs, array_len(segs), opts, &out, true);
    }

    // Wide reflex cone (spread = 0.8 * pi) straddling +X via dir = 2*pi - 0.1.
    {
        struct vis_opts opts = {
            .bounds = box,
            .dir = 2.0 * M_PI - 0.1,
            .spread = 0.8 * M_PI,
        };
        struct vis_seg segs[] = {
            { make_pt(40.0, -40.0), make_pt(40.0, 40.0) },
            { make_pt(-50.0, -20.0), make_pt(-50.0, 30.0) },
        };
        locus_cleanup(poly_free) struct poly out = {0};
        expect(vis_poly(pt_nil(), segs, array_len(segs), opts, &out));
        vis_check_poly_valid(test_loc_here(), pt_nil(), segs, array_len(segs), opts, &out, true);
    }

    // 180-degree half-plane cone (dir = pi/2, spread = pi/2).
    {
        struct vis_opts opts = { .bounds = box, .dir = 0.5 * M_PI, .spread = 0.5 * M_PI };
        locus_cleanup(poly_free) struct poly out = {0};
        expect(vis_poly(pt_nil(), nullptr, 0, opts, &out));
        vis_check_poly_valid(test_loc_here(), pt_nil(), nullptr, 0, opts, &out, true);
        expect_near(poly_area(&out), 20000.0, 1e-6);
    }
}

static void t_vis_path_and_poly_helpers(void)
{
    locus_cleanup(arr_cleanup) vis_seg_arr segs = {0};

    // Curved open path wall.
    locus_cleanup(path_free) struct path wall = {0};
    path_push(&wall, make_pt(30.0, -40.0));
    path_quad_to(&wall, make_pt(70.0, 0.0), make_pt(30.0, 40.0), 0.25);
    vis_seg_add_path(&segs, &wall);

    // Closed pillar polygon to the left.
    locus_cleanup(poly_free) struct poly pillar = {0};
    poly_add_rect(&pillar, -60.0, -20.0, 20.0, 40.0, poly_ring_outer);
    vis_seg_add_poly(&segs, &pillar);

    struct vis_opts opts = { .bounds = make_bbox(-120.0, -120.0, 120.0, 120.0) };
    locus_cleanup(poly_free) struct poly out = {0};
    expect(vis_poly(pt_nil(), segs.v, segs.len, opts, &out));
    vis_check_poly_valid(test_loc_here(), pt_nil(), segs.v, segs.len, opts, &out, true);
    expect(poly_contains(&out, make_pt(40.0, 0.0)));
    expect(!poly_contains(&out, make_pt(90.0, 0.0)));
    expect(!poly_contains(&out, make_pt(-80.0, 0.0)));
}

static void t_vis_errors_and_split_budget(void)
{
    struct vis_opts ok_opts = { .bounds = make_bbox(0.0, 0.0, 100.0, 100.0) };
    struct pt ok_origin = make_pt(50.0, 50.0);

    locus_cleanup(poly_free) struct poly out = {0};

    // Pre-populate out to verify errors always leave out reset/empty.
    poly_add_rect(&out, 0.0, 0.0, 10.0, 10.0, poly_ring_outer);
    expect(!vis_poly(ok_origin, nullptr, 0, ok_opts, nullptr));

    expect(!vis_poly(make_pt(NAN, 50.0), nullptr, 0, ok_opts, &out));
    expect_eq(out.rings.len, 0U);

    poly_add_rect(&out, 0.0, 0.0, 10.0, 10.0, poly_ring_outer);
    expect(!vis_poly(ok_origin, nullptr, 1, ok_opts, &out));
    expect_eq(out.rings.len, 0U);

    // Non-finite segment endpoint.
    struct vis_seg bad_seg = { make_pt(10.0, 10.0), make_pt(INFINITY, 20.0) };
    expect(!vis_poly(ok_origin, &bad_seg, 1, ok_opts, &out));
    expect_eq(out.rings.len, 0U);

    // Invalid bounds when max_radius <= 0 (empty, origin on edge, origin outside).
    expect(!vis_poly(ok_origin, nullptr, 0, (struct vis_opts) { .bounds = bbox_nil() }, &out));
    expect(!vis_poly(make_pt(0.0, 50.0), nullptr, 0, ok_opts, &out));
    expect(!vis_poly(make_pt(-1.0, 50.0), nullptr, 0, ok_opts, &out));

    // Negative max_radius / spread, and non-finite opts fields.
    expect(!vis_poly(ok_origin, nullptr, 0, (struct vis_opts) {
        .bounds = ok_opts.bounds, .max_radius = -5.0,
    }, &out));
    expect(!vis_poly(ok_origin, nullptr, 0, (struct vis_opts) {
        .bounds = ok_opts.bounds, .spread = -0.1,
    }, &out));
    expect(!vis_poly(ok_origin, nullptr, 0, (struct vis_opts) {
        .bounds = ok_opts.bounds, .dir = NAN,
    }, &out));

    // Split-budget overflow: dense crossing grid (550 x 550 > 262,144 crossings).
    locus_cleanup(arr_cleanup) vis_seg_arr dense = {0};
    for (int i = 0; i < 550; ++i) {
        double v = -40.0 + (80.0 * (double) i) / 549.0;
        if (fabs(v) < 0.05) v += 0.2;
        vis_seg_add(&dense, make_pt(-45.0, v), make_pt(45.0, v));
        vis_seg_add(&dense, make_pt(v, -45.0), make_pt(v, 45.0));
    }
    poly_add_rect(&out, 0.0, 0.0, 10.0, 10.0, poly_ring_outer);
    expect(!vis_poly(pt_nil(), dense.v, dense.len, (struct vis_opts) {
        .bounds = make_bbox(-50.0, -50.0, 50.0, 50.0),
    }, &out));
    expect_eq(out.rings.len, 0U);
}


// -----------------------------------------------------------------------------
// fuzz (PRNG + AFL++/--input)
// -----------------------------------------------------------------------------

struct vis_fuzz_reader
{
    const uint8_t *data;
    size_t len, pos;
};

static uint8_t vis_fuzz_u8(struct vis_fuzz_reader *r)
{
    if (r->pos >= r->len) return 0;
    return r->data[r->pos++];
}

static int16_t vis_fuzz_i16(struct vis_fuzz_reader *r)
{
    uint16_t lo = vis_fuzz_u8(r);
    uint16_t hi = vis_fuzz_u8(r);
    return (int16_t) (lo | (hi << 8));
}

static void vis_fuzz_from_bytes(const uint8_t *data, size_t len, struct poly *out)
{
    struct vis_fuzz_reader r = { .data = data, .len = len };
    uint8_t flags = vis_fuzz_u8(&r);

    struct pt origin = make_pt(
            (double) vis_fuzz_i16(&r) * 0.01,
            (double) vis_fuzz_i16(&r) * 0.01);
    double half_w = 10.0 + (double) (vis_fuzz_u8(&r) % 200);
    double half_h = 10.0 + (double) (vis_fuzz_u8(&r) % 200);

    struct vis_opts opts = {0};
    if (flags & 1) opts.max_radius = 15.0 + (double) (vis_fuzz_u8(&r) % 200);
    if ((flags & 2) || !(flags & 1)) {
        opts.bounds = make_bbox(
                origin.x - half_w, origin.y - half_h,
                origin.x + half_w, origin.y + half_h);
    }
    if (flags & 4) {
        opts.dir = ((double) vis_fuzz_u8(&r) / 255.0) * 2.0 * M_PI;
        opts.spread = 0.05 + ((double) vis_fuzz_u8(&r) / 255.0) * (M_PI - 0.1);
    }
    opts.tol = (flags & 8) ? 0.5 : 0.25;

    size_t n_segs = vis_fuzz_u8(&r) % 24;
    locus_cleanup(arr_cleanup) vis_seg_arr segs = {0};
    for (size_t i = 0; i < n_segs; ++i) {
        double ax = origin.x + (double) vis_fuzz_i16(&r) * 0.01;
        double ay = origin.y + (double) vis_fuzz_i16(&r) * 0.01;
        double bx = origin.x + (double) vis_fuzz_i16(&r) * 0.01;
        double by = origin.y + (double) vis_fuzz_i16(&r) * 0.01;
        if (flags & 16) {
            ax = origin.x + round(ax - origin.x);
            ay = origin.y + round(ay - origin.y);
            bx = origin.x + round(bx - origin.x);
            by = origin.y + round(by - origin.y);
        }
        arr_push(&segs, ((struct vis_seg) { make_pt(ax, ay), make_pt(bx, by) }));
    }

    if (vis_poly(origin, segs.v, segs.len, opts, out) && out->rings.len > 0)
        vis_check_poly_valid(test_loc_here(), origin, segs.v, segs.len, opts, out, true);
}

static struct pt vis_fuzz_pt(struct test_fuzz *fz, struct pt origin, bool grid_mode)
{
    if (grid_mode) {
        return make_pt(
                origin.x + (double) (test_fuzz_irange(fz, -12, 12) * 10),
                origin.y + (double) (test_fuzz_irange(fz, -12, 12) * 10));
    }
    return make_pt(
            origin.x + test_fuzz_f64(fz, -150.0, 150.0),
            origin.y + test_fuzz_f64(fz, -150.0, 150.0));
}

static void vis_fuzz_prng_one(struct test_fuzz *fz, struct poly *out)
{
    bool bad_in = test_fuzz_chance(fz, 1, 32);
    bool grid_mode = test_fuzz_chance(fz, 1, 2);
    bool use_radius = test_fuzz_chance(fz, 1, 2);
    bool use_bounds = !use_radius || test_fuzz_chance(fz, 1, 2);
    bool use_cone = test_fuzz_chance(fz, 1, 3);

    struct pt origin = make_pt(
            test_fuzz_f64(fz, -200.0, 200.0),
            test_fuzz_f64(fz, -200.0, 200.0));

    struct vis_opts opts = {0};
    if (use_radius) opts.max_radius = test_fuzz_f64(fz, 20.0, 200.0);
    if (use_bounds) {
        opts.bounds = make_bbox(
                origin.x - test_fuzz_f64(fz, 30.0, 160.0),
                origin.y - test_fuzz_f64(fz, 30.0, 160.0),
                origin.x + test_fuzz_f64(fz, 30.0, 160.0),
                origin.y + test_fuzz_f64(fz, 30.0, 160.0));
    }
    if (use_cone) {
        opts.dir = test_fuzz_f64(fz, -M_PI, 2.0 * M_PI);
        opts.spread = test_fuzz_f64(fz, 0.05, M_PI - 0.05);
    }
    opts.tol = test_fuzz_chance(fz, 1, 2) ? 0.5 : 0.25;

    locus_cleanup(arr_cleanup) vis_seg_arr segs = {0};
    size_t n = test_fuzz_len(fz, 0, 20);
    struct pt prev = vis_fuzz_pt(fz, origin, grid_mode);

    for (size_t i = 0; i < n; ++i) {
        struct pt a = (i > 0 && test_fuzz_chance(fz, 1, 3))
            ? prev
            : vis_fuzz_pt(fz, origin, grid_mode);
        struct pt b = vis_fuzz_pt(fz, origin, grid_mode);

        // Occasionally inject wall through origin or radial/duplicate wall.
        if (test_fuzz_chance(fz, 1, 10))
            b = pt_sub(pt_scale(origin, 2.0), a);
        else if (test_fuzz_chance(fz, 1, 10) && segs.len > 0)
            a = segs.v[0].a;

        arr_push(&segs, ((struct vis_seg) { a, b }));
        prev = b;
    }

    if (bad_in) {
        if (segs.len > 0) segs.v[0].a.x = NAN;
        else opts.max_radius = -1.0;
    }

    bool ok = vis_poly(origin, segs.v, segs.len, opts, out);
    if (bad_in) {
        expect(!ok);
        expect_eq(out->rings.len, 0U);
        return;
    }

    if (ok && out->rings.len > 0)
        vis_check_poly_valid(test_loc_here(), origin, segs.v, segs.len, opts, out, true);
    else
        expect_eq(out->rings.len, 0U);
}

static void t_vis_fuzz(void)
{
    locus_cleanup(poly_free) struct poly out = {0};
    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(256);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        const uint8_t *raw = nullptr;
        size_t len = 0;
        if (test_fuzz_input(&fz, &raw, &len)) {
            vis_fuzz_from_bytes(raw, len, &out);
            continue;
        }
        vis_fuzz_prng_one(&fz, &out);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case vis_tests[] = {
    test_case(vis_empty_and_enclosure),
    test_case(vis_walls_corners_and_crossings),
    test_case(vis_degeneracies_and_origin_on_wall),
    test_case(vis_spotlight_cones),
    test_case(vis_path_and_poly_helpers),
    test_case(vis_errors_and_split_budget),
    test_fuzz_case(vis_fuzz),
};
