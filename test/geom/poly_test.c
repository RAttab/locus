/* poly_test.c
   Rémi Attab (remi.attab@gmail.com), 04 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void poly_check_extrude_valid(
        struct test_loc loc, const struct mesh *mesh)
{
    test_scope_push(loc, "verts=%zu elems=%zu", mesh->verts.len, mesh->elems.len);
    expect_eq(mesh->elems.len % 3, 0U);
    if (mesh->elems.len > 0) expect(mesh->edge_aa);
    for (size_t i = 0; i < mesh->verts.len; ++i) {
        struct mesh_vert v = mesh->verts.v[i];
        expect(f64_all_finite(v.x, v.y, (double) v.u, (double) v.v, (double) v.edge));
    }
    for (size_t i = 0; i < mesh->elems.len; ++i)
        expect_lt(mesh->elems.v[i], mesh->verts.len);
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// lifecycle & builders
// -----------------------------------------------------------------------------

static void t_poly_lifecycle_and_clone(void)
{
    struct poly p = {0};
    expect_near(poly_signed_area(&p), 0.0, 0.0);
    expect_near(poly_area(&p), 0.0, 0.0);
    expect(bbox_is_nil(poly_bounds(&p)));
    expect(!poly_contains(&p, make_pt(0.0, 0.0)));

    poly_free(nullptr);
    poly_clear(nullptr);
    expect_eq(poly_clone(nullptr).verts.len, 0U);
    expect_eq(poly_clone(nullptr).rings.len, 0U);
    expect_near(poly_ring_signed_area(nullptr, 0), 0.0, 0.0);
    expect_near(poly_signed_area(nullptr), 0.0, 0.0);
    expect_near(poly_area(nullptr), 0.0, 0.0);
    expect(bbox_is_nil(poly_bounds(nullptr)));
    expect(!poly_contains(nullptr, make_pt(0.0, 0.0)));

    mesh_free(nullptr);
    mesh_clear(nullptr);

    poly_add_rect(&p, 0.0, 0.0, 100.0, 50.0, poly_ring_outer);
    expect_eq(p.rings.len, 1U);
    expect_eq(p.verts.len, 4U);

    locus_cleanup(poly_free) struct poly copy = poly_clone(&p);
    expect_eq(copy.rings.len, 1U);
    expect_eq(copy.verts.len, 4U);
    poly_add_rect(&copy, 10.0, 10.0, 20.0, 20.0, poly_ring_hole);
    expect_eq(copy.rings.len, 2U);
    expect_eq(p.rings.len, 1U);

    poly_clear(&p);
    expect_eq(p.rings.len, 0U);
    expect_eq(p.verts.len, 0U);
    expect_gt(p.verts.cap, 0U);
    poly_free(&p);
    expect_null(p.verts.v);
    expect_null(p.rings.v);

    struct mesh mesh = { .edge_aa = true };
    arr_push(&mesh.verts, (struct mesh_vert) { .x = 1.0, .y = 2.0 });
    arr_push(&mesh.elems, 0U);
    mesh_clear(&mesh);
    expect_eq(mesh.verts.len, 0U);
    expect_eq(mesh.elems.len, 0U);
    expect(!mesh.edge_aa);
    expect_gt(mesh.verts.cap, 0U);
    mesh_free(&mesh);
    expect_null(mesh.verts.v);
    expect_null(mesh.elems.v);
}

static void t_poly_builders(void)
{
    // Implicit ring on poly_push + explicit ring indices.
    {
        locus_cleanup(poly_free) struct poly p = {0};
        poly_push(&p, make_pt(NAN, 0.0));
        expect_eq(p.rings.len, 0U);

        poly_push(&p, make_pt(0.0, 0.0));
        poly_push(&p, make_pt(100.0, 0.0));
        poly_push(&p, make_pt(100.0, 100.0));
        expect_eq(p.rings.len, 1U);
        expect_eq(p.rings.v[0].role, poly_ring_auto);
        expect_eq(p.rings.v[0].off, 0U);
        expect_eq(p.rings.v[0].len, 3U);

        uint32_t r1 = poly_begin_ring(&p, poly_ring_hole);
        expect_eq(r1, 1U);
        expect_eq(p.rings.v[1].off, 3U);
        expect_eq(p.rings.v[1].len, 0U);

        // Curve builder on empty ring 1 must push endpoint, not chain from ring 0!
        poly_bulge_to(&p, make_pt(20.0, 20.0), 0.5, 0.25);
        expect_eq(p.rings.v[1].len, 1U);
        expect(pt_eq(p.verts.v[3], make_pt(20.0, 20.0)));
    }

    // Curve builders on poly match curve_*_to exactly.
    {
        locus_cleanup(poly_free) struct poly p = {0};
        locus_cleanup(arr_cleanup) pt_arr ref = {0};

        poly_begin_ring(&p, poly_ring_outer);
        poly_push(&p, make_pt(0.0, 0.0));
        poly_bulge_to(&p, make_pt(100.0, 0.0), 0.35, 0.25);
        poly_quad_to(&p, make_pt(140.0, 60.0), make_pt(100.0, 120.0), 0.25);
        poly_cubic_to(&p, make_pt(60.0, 160.0), make_pt(20.0, 80.0), make_pt(0.0, 120.0), 0.25);

        arr_push(&ref, make_pt(0.0, 0.0));
        curve_bulge_to(&ref, make_pt(0.0, 0.0), make_pt(100.0, 0.0), 0.35, 0.25);
        curve_quad_to(&ref, make_pt(100.0, 0.0), make_pt(140.0, 60.0),
                make_pt(100.0, 120.0), 0.25);
        curve_cubic_to(&ref, make_pt(100.0, 120.0), make_pt(60.0, 160.0),
                make_pt(20.0, 80.0), make_pt(0.0, 120.0), 0.25);

        expect_eq(p.rings.v[0].len, ref.len);
        require(p.verts.len == ref.len);
        for (size_t i = 0; i < ref.len; ++i)
            expect(pt_eq(p.verts.v[i], ref.v[i]));
    }

    // poly_catmull_rom on new ring after previous ring ending at pts[0] keeps pts[0].
    {
        static const struct pt ctrl[] = {
            { 100.0, 100.0 },
            { 200.0, 100.0 },
            { 200.0, 200.0 },
            { 100.0, 200.0 },
        };
        locus_cleanup(poly_free) struct poly p = {0};
        poly_begin_ring(&p, poly_ring_outer);
        poly_push(&p, make_pt(0.0, 0.0));
        poly_push(&p, make_pt(300.0, 0.0));
        poly_push(&p, make_pt(100.0, 100.0)); // Ends at ctrl[0]!

        poly_begin_ring(&p, poly_ring_hole);
        poly_catmull_rom(&p, ctrl, array_len(ctrl), true, 0.5);
        expect_gt(p.rings.v[1].len, 4U);
        expect(pt_eq(p.verts.v[p.rings.v[1].off], ctrl[0]));
    }

    // add_path, add_rect, add_ellipse, and invalid arg rejection.
    {
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_rect(&p, 0.0, 0.0, 0.0, 10.0, poly_ring_outer);
        poly_add_rect(&p, 0.0, 0.0, 10.0, -5.0, poly_ring_outer);
        poly_add_rect(&p, NAN, 0.0, 10.0, 10.0, poly_ring_outer);
        poly_add_ellipse(&p, make_pt(0.0, 0.0), -1.0, 10.0, 0.0, 0.25, poly_ring_outer);
        expect_eq(p.rings.len, 0U);

        locus_cleanup(path_free) struct path path = { .closed = true };
        path_push(&path, make_pt(0.0, 0.0));
        path_push(&path, make_pt(50.0, 0.0));
        path_push(&path, make_pt(50.0, 50.0));
        poly_add_path(&p, &path, poly_ring_outer);
        expect_eq(p.rings.len, 1U);
        expect_eq(p.rings.v[0].len, 3U);

        poly_add_ellipse(&p, make_pt(25.0, 25.0), 10.0, 5.0, 0.2, 0.25, poly_ring_hole);
        expect_eq(p.rings.len, 2U);
        expect_gt(p.rings.v[1].len, 8U);
        expect_gt(poly_ring_signed_area(&p, 1), 0.0); // curve_ellipse emits CW Y-down
    }
}


// -----------------------------------------------------------------------------
// queries & extrusion
// -----------------------------------------------------------------------------

static void t_poly_areas_and_bounds(void)
{
    // CW vs CCW signed area + huge offset precision.
    {
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_rect(&p, 0.0, 0.0, 100.0, 50.0, poly_ring_outer);
        expect_near(poly_ring_signed_area(&p, 0), 5000.0, 1e-9);
        expect_near(poly_ring_signed_area(&p, 1), 0.0, 0.0);

        static const struct pt ccw[] = {
            { 10.0, 10.0 },
            { 10.0, 30.0 },
            { 40.0, 30.0 },
            { 40.0, 10.0 },
        };
        poly_add_ring(&p, ccw, array_len(ccw), poly_ring_hole);
        expect_near(poly_ring_signed_area(&p, 1), -600.0, 1e-9);
        expect_near(poly_signed_area(&p), 4400.0, 1e-9);
        expect_near(poly_area(&p), 4400.0, 1e-9);

        // Manually injected non-finite vertex returns 0.0 signed area.
        p.verts.v[0].x = NAN;
        expect_near(poly_ring_signed_area(&p, 0), 0.0, 0.0);
    }

    // Huge 2^30 world coordinates: shoelace relative to verts[off] stays exact!
    {
        double base = (double) (1ULL << 30);
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_rect(&p, base, base, 100.0, 40.0, poly_ring_outer);
        expect_near(poly_ring_signed_area(&p, 0), 4000.0, 1e-6);
    }

    // Even-odd nesting: outer (100x100) + hole (60x60) + island (20x20) = 10000 - 3600 + 400 = 6800.
    {
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_rect(&p, 0.0, 0.0, 100.0, 100.0, poly_ring_auto);
        poly_add_rect(&p, 20.0, 20.0, 60.0, 60.0, poly_ring_auto);
        poly_add_rect(&p, 40.0, 40.0, 20.0, 20.0, poly_ring_auto);
        expect_near(poly_area(&p), 6800.0, 1e-9);

        struct bbox bb = poly_bounds(&p);
        expect_near(bb.x0, 0.0, 1e-12);
        expect_near(bb.y0, 0.0, 1e-12);
        expect_near(bb.x1, 100.0, 1e-12);
        expect_near(bb.y1, 100.0, 1e-12);
    }

    // Hole larger than outer clamps poly_area to 0.0.
    {
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_rect(&p, 0.0, 0.0, 10.0, 10.0, poly_ring_outer);
        poly_add_rect(&p, 0.0, 0.0, 50.0, 50.0, poly_ring_hole);
        expect_near(poly_area(&p), 0.0, 0.0);
    }

    // Empty ring with nullptr verts must not trigger UB on verts.v + r.off.
    {
        locus_cleanup(poly_free) struct poly p = {0};
        locus_cleanup(poly_free) struct poly out = {0};
        poly_begin_ring(&p, poly_ring_outer);
        require(p.verts.v == nullptr);
        expect(bbox_is_nil(poly_bounds(&p)));
        expect_near(poly_area(&p), 0.0, 0.0);
        expect(poly_clean(&p, &out));
        expect_eq(out.rings.len, 0U);
    }
}

static void t_poly_classify(void)
{
    // Null / empty / pre-populated out clearing.
    {
        locus_cleanup(arr_cleanup) poly_ring_meta_arr meta = {0};
        arr_push(&meta, ((struct poly_ring_meta) { .valid = true, .depth = 9 }));
        poly_classify(nullptr, &meta);
        expect_eq(meta.len, 0U);

        struct poly empty = {0};
        arr_push(&meta, ((struct poly_ring_meta) { .valid = true }));
        poly_classify(&empty, &meta);
        expect_eq(meta.len, 0U);
        poly_classify(&empty, nullptr);
    }

    // Single outer ring.
    {
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_rect(&p, 10.0, 20.0, 100.0, 50.0, poly_ring_auto);

        locus_cleanup(arr_cleanup) poly_ring_meta_arr meta = {0};
        poly_classify(&p, &meta);
        require(expect_eq(meta.len, 1U));
        expect(meta.v[0].valid);
        expect(!meta.v[0].is_hole);
        expect_eq(meta.v[0].depth, 0U);
        expect_eq(meta.v[0].parent, poly_ring_nil);
        expect_near(meta.v[0].signed_area, 5000.0, 1e-9);
        expect(bbox_eq(meta.v[0].bounds, make_bbox(10.0, 20.0, 110.0, 70.0)));
        expect(bbox_contains(meta.v[0].bounds, meta.v[0].interior));
        expect(poly_contains(&p, meta.v[0].interior));
    }

    // Outer + CCW hole (poly_ring_auto).
    {
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_rect(&p, 0.0, 0.0, 100.0, 100.0, poly_ring_auto);
        static const struct pt ccw[] = {
            { 20.0, 20.0 }, { 20.0, 80.0 }, { 80.0, 80.0 }, { 80.0, 20.0 },
        };
        poly_add_ring(&p, ccw, array_len(ccw), poly_ring_auto);

        locus_cleanup(arr_cleanup) poly_ring_meta_arr meta = {0};
        poly_classify(&p, &meta);
        require(expect_eq(meta.len, 2U));

        expect(meta.v[0].valid);
        expect(!meta.v[0].is_hole);
        expect_eq(meta.v[0].depth, 0U);
        expect_eq(meta.v[0].parent, poly_ring_nil);
        expect_near(meta.v[0].signed_area, 10000.0, 1e-9);

        expect(meta.v[1].valid);
        expect(meta.v[1].is_hole);
        expect_eq(meta.v[1].depth, 1U);
        expect_eq(meta.v[1].parent, 0U);
        expect_near(meta.v[1].signed_area, -3600.0, 1e-9);
        expect(bbox_contains(meta.v[1].bounds, meta.v[1].interior));
    }

    // Outer + hole + nested island-in-hole + hole-in-island (poly_ring_auto, out-of-order insertion).
    {
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_rect(&p, 45.0, 45.0, 10.0, 10.0, poly_ring_auto); // 0: hole in island (depth 3)
        poly_add_rect(&p, 0.0, 0.0, 100.0, 100.0, poly_ring_auto); // 1: outer (depth 0)
        poly_add_rect(&p, 40.0, 40.0, 20.0, 20.0, poly_ring_auto); // 2: island (depth 2)
        poly_add_rect(&p, 20.0, 20.0, 60.0, 60.0, poly_ring_auto); // 3: hole (depth 1)

        locus_cleanup(arr_cleanup) poly_ring_meta_arr meta = {0};
        poly_classify(&p, &meta);
        require(expect_eq(meta.len, 4U));

        expect(meta.v[1].valid && !meta.v[1].is_hole);
        expect_eq(meta.v[1].depth, 0U);
        expect_eq(meta.v[1].parent, poly_ring_nil);

        expect(meta.v[3].valid && meta.v[3].is_hole);
        expect_eq(meta.v[3].depth, 1U);
        expect_eq(meta.v[3].parent, 1U);

        expect(meta.v[2].valid && !meta.v[2].is_hole);
        expect_eq(meta.v[2].depth, 2U);
        expect_eq(meta.v[2].parent, poly_ring_nil);

        expect(meta.v[0].valid && meta.v[0].is_hole);
        expect_eq(meta.v[0].depth, 3U);
        expect_eq(meta.v[0].parent, 2U); // Smallest-area enclosing outer/island ring is 2, not 1
    }

    // Explicit roles override even-odd parity while preserving depth, parent, and invalid markers.
    {
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_rect(&p, 0.0, 0.0, 100.0, 100.0, poly_ring_outer);   // 0: outer (depth 0)
        poly_add_rect(&p, 10.0, 10.0, 30.0, 30.0, poly_ring_outer);  // 1: nested explicit outer (depth 1, !is_hole)
        poly_add_rect(&p, 50.0, 10.0, 40.0, 80.0, poly_ring_hole);   // 2: explicit hole (depth 1, parent 0)
        poly_add_rect(&p, 60.0, 20.0, 20.0, 20.0, poly_ring_outer);  // 3: explicit island (depth 2, !is_hole)
        poly_add_rect(&p, 200.0, 0.0, 30.0, 30.0, poly_ring_hole);   // 4: uncontained hole (depth 0, is_hole, nil parent)
        poly_begin_ring(&p, poly_ring_auto);                         // 5: empty/invalid ring
        poly_push(&p, make_pt(0.0, 0.0));
        poly_push(&p, make_pt(1.0, 0.0));

        locus_cleanup(arr_cleanup) poly_ring_meta_arr meta = {0};
        poly_classify(&p, &meta);
        require(expect_eq(meta.len, 6U));

        expect(meta.v[0].valid && !meta.v[0].is_hole && meta.v[0].depth == 0U);
        expect_eq(meta.v[0].parent, poly_ring_nil);

        expect(meta.v[1].valid && !meta.v[1].is_hole);
        expect_eq(meta.v[1].depth, 1U);
        expect_eq(meta.v[1].parent, poly_ring_nil);

        expect(meta.v[2].valid && meta.v[2].is_hole);
        expect_eq(meta.v[2].depth, 1U);
        expect_eq(meta.v[2].parent, 0U);

        expect(meta.v[3].valid && !meta.v[3].is_hole);
        expect_eq(meta.v[3].depth, 2U);
        expect_eq(meta.v[3].parent, poly_ring_nil);

        expect(meta.v[4].valid && meta.v[4].is_hole);
        expect_eq(meta.v[4].depth, 0U);
        expect_eq(meta.v[4].parent, poly_ring_nil);

        expect(!meta.v[5].valid);
        expect(!meta.v[5].is_hole);
        expect_eq(meta.v[5].depth, 0U);
        expect_eq(meta.v[5].parent, poly_ring_nil);
    }
}

static void t_poly_contains(void)
{
    // Nested outer -> hole -> island (auto roles).
    {
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_rect(&p, 0.0, 0.0, 100.0, 100.0, poly_ring_auto);
        poly_add_rect(&p, 20.0, 20.0, 60.0, 60.0, poly_ring_auto);
        poly_add_rect(&p, 40.0, 40.0, 20.0, 20.0, poly_ring_auto);

        expect(!poly_contains(&p, make_pt(-5.0, 50.0)));
        expect(!poly_contains(&p, make_pt(105.0, 50.0)));
        expect(poly_contains(&p, make_pt(10.0, 10.0)));
        expect(!poly_contains(&p, make_pt(30.0, 30.0)));  // Inside hole
        expect(poly_contains(&p, make_pt(50.0, 50.0)));   // Inside island
        expect(!poly_contains(&p, make_pt(NAN, 50.0)));
    }

    // Vertex-grazing horizontal ray: L-shape / notch vertex at y == 50.
    {
        static const struct pt shape[] = {
            { 0.0, 0.0 },
            { 100.0, 0.0 },
            { 100.0, 100.0 },
            { 50.0, 50.0 }, // Reflex vertex right on y == 50
            { 0.0, 100.0 },
        };
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_ring(&p, shape, array_len(shape), poly_ring_auto);

        expect(poly_contains(&p, make_pt(10.0, 50.0)));
        expect(poly_contains(&p, make_pt(90.0, 50.0)));
        expect(!poly_contains(&p, make_pt(-10.0, 50.0)));
        expect(!poly_contains(&p, make_pt(50.0, 80.0))); // Below reflex notch
    }

    // Explicit outer + hole + stray uncontained hole + island.
    {
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_rect(&p, 0.0, 0.0, 100.0, 100.0, poly_ring_outer);
        poly_add_rect(&p, 20.0, 20.0, 60.0, 60.0, poly_ring_hole);
        poly_add_rect(&p, 40.0, 40.0, 20.0, 20.0, poly_ring_outer);
        poly_add_rect(&p, 200.0, 0.0, 40.0, 40.0, poly_ring_hole); // Stray uncontained hole

        expect(poly_contains(&p, make_pt(10.0, 10.0)));
        expect(!poly_contains(&p, make_pt(30.0, 30.0)));
        expect(poly_contains(&p, make_pt(50.0, 50.0)));
        expect(!poly_contains(&p, make_pt(220.0, 20.0))); // Stray hole must NOT invert exterior
    }

    // Large diamonds (>= 1e155 and 1e308) must not overflow geom_ray_cross_x().
    {
        static const struct pt diamond_200[] = {
            { 0.0, -1e200 }, { 1e200, 0.0 }, { 0.0, 1e200 }, { -1e200, 0.0 },
        };
        locus_cleanup(poly_free) struct poly p200 = {0};
        poly_add_ring(&p200, diamond_200, array_len(diamond_200), poly_ring_outer);
        expect(poly_contains(&p200, make_pt(0.0, 5e199)));
        expect(poly_contains(&p200, make_pt(0.0, -5e199)));
        expect(poly_contains(&p200, make_pt(5e199, 0.0)));
        expect(!poly_contains(&p200, make_pt(1e200, 5e199)));
        expect(!poly_contains(&p200, make_pt(-1e200, 5e199)));

        static const struct pt diamond_308[] = {
            { 0.0, -1e308 }, { 1e308, 0.0 }, { 0.0, 1e308 }, { -1e308, 0.0 },
        };
        locus_cleanup(poly_free) struct poly p308 = {0};
        poly_add_ring(&p308, diamond_308, array_len(diamond_308), poly_ring_outer);
        expect(poly_contains(&p308, make_pt(0.0, 5e307)));
        expect(!poly_contains(&p308, make_pt(1e308, 5e307)));
    }
}

static void t_poly_extrude_rings(void)
{
    // Both outer and hole supplied CW (hole must auto-flip to CCW so align_left goes inward).
    locus_cleanup(poly_free) struct poly p = {0};
    poly_add_rect(&p, 0.0, 0.0, 100.0, 100.0, poly_ring_outer);
    poly_add_rect(&p, 25.0, 25.0, 50.0, 50.0, poly_ring_hole);

    locus_cleanup(mesh_free) struct mesh mesh = {0};
    arr_push(&mesh.verts, (struct mesh_vert) { .x = 999.0, .y = 999.0 }); // Must be cleared

    poly_extrude_rings(&p, (struct path_extrude_opts) {
        .width = 5.0,
        .align = path_align_left,
        .join = path_join_miter,
    }, &mesh);
    poly_check_extrude_valid(test_loc_here(), &mesh);
    expect_eq(mesh.elems.len, 48U); // 4 outer segs + 4 hole segs = 8 * 2 tris = 16 tris

    // Outer wall: [0..100]^2 outset by 5 -> [-5..105]^2.
    // Hole wall: [25..75]^2 inset into hole by 5 -> [30..70]^2 (strictly outside solid floor!).
    double min_x = 1e9, max_x = -1e9;
    bool saw_hole_inner_30 = false;
    bool saw_hole_wrong_20 = false;
    for (size_t i = 0; i < mesh.verts.len; ++i) {
        double x = mesh.verts.v[i].x;
        double y = mesh.verts.v[i].y;
        if (x < min_x) min_x = x;
        if (x > max_x) max_x = x;
        if (fabs(x - 30.0) < 1e-9 && fabs(y - 30.0) < 1e-9) saw_hole_inner_30 = true;
        if (fabs(x - 20.0) < 1e-9 && fabs(y - 20.0) < 1e-9) saw_hole_wrong_20 = true;
    }
    expect_near(min_x, -5.0, 1e-9);
    expect_near(max_x, 105.0, 1e-9);
    expect(saw_hole_inner_30);
    expect(!saw_hole_wrong_20);

    // Multi-ring + flipped-winding diagnostics: resets diag, sizes seg_level to
    // poly->verts.len, and un-reverses flipped hole chord indices.
    {
        locus_cleanup(poly_free) struct poly mp = {0};
        poly_add_rect(&mp, 0.0, 0.0, 200.0, 200.0, poly_ring_outer);
        static const struct pt cw_hole[] = {
            { 120.0, 20.0 }, // chord 0 (index 4): len 6 -> path_limit_over at width=10
            { 120.0, 26.0 }, // chord 1 (index 5): len ~105.6 -> ok
            { 20.0,  60.0 }, // chord 2 (index 6): len 40 -> ok
            { 20.0,  20.0 }, // chord 3 (index 7): len 100 -> ok
        };
        poly_add_ring(&mp, cw_hole, array_len(cw_hole), poly_ring_hole);

        locus_cleanup(path_extrude_diag_free) struct path_extrude_diag diag = {
            .worst = path_limit_over,
            .flags = path_limit_flag_overlap,
        };
        arr_push(&diag.seg_level, path_limit_over);

        // First verify reset on empty polygon clears stale diag fields.
        locus_cleanup(poly_free) struct poly empty = {0};
        poly_extrude_rings(&empty, (struct path_extrude_opts) {
            .width = 10.0, .diag = &diag,
        }, &mesh);
        expect_eq(diag.worst, path_limit_ok);
        expect_eq(diag.flags, path_limit_flag_none);
        expect_eq(diag.seg_level.len, 0U);

        // Re-dirty before extruding mp to verify reset + per-ring mapping.
        diag.worst = path_limit_over;
        diag.flags = path_limit_flag_overlap;
        arr_push(&diag.seg_level, path_limit_over);

        poly_extrude_rings(&mp, (struct path_extrude_opts) {
            .width = 10.0, .align = path_align_center, .join = path_join_miter, .diag = &diag,
        }, &mesh);
        poly_check_extrude_valid(test_loc_here(), &mesh);
        expect_eq(diag.worst, path_limit_over);
        expect_eq(diag.flags, path_limit_flag_tight_inner | path_limit_flag_overlap);
        require(expect_eq(diag.seg_level.len, 8U));
        for (size_t i = 0; i < 4; ++i)
            expect_eq(diag.seg_level.v[i], path_limit_ok);
        // Chord 0 (index 4, len 6) and its two miter neighbors (indices 5 & 7) hit over,
        // while opposite chord 2 (index 6) stays ok — verifying flipped-ring un-reversal.
        expect_eq(diag.seg_level.v[4], path_limit_over);
        expect_eq(diag.seg_level.v[5], path_limit_over);
        expect_eq(diag.seg_level.v[6], path_limit_ok);
        expect_eq(diag.seg_level.v[7], path_limit_over);
    }
}

static double poly_mesh_area(const struct mesh *mesh)
{
    double sum = 0.0;
    for (size_t i = 0; i + 2 < mesh->elems.len; i += 3) {
        struct pt a = mesh_vert_pt(mesh->verts.v[mesh->elems.v[i]]);
        struct pt b = mesh_vert_pt(mesh->verts.v[mesh->elems.v[i + 1]]);
        struct pt c = mesh_vert_pt(mesh->verts.v[mesh->elems.v[i + 2]]);
        sum += 0.5 * fabs(pt_orient(a, b, c));
    }
    return sum;
}

static void t_poly_many_rings(void)
{
    // > geom_ring_stack_cap (32) rings exercises heap fallback in geom_ring_buf_init().
    locus_cleanup(poly_free) struct poly p = {0};
    for (size_t i = 0; i < 20; ++i) {
        double x = (double) (i % 5) * 30.0;
        double y = (double) (i / 5) * 30.0;
        poly_add_rect(&p, x, y, 20.0, 20.0, poly_ring_auto);
        poly_add_rect(&p, x + 5.0, y + 5.0, 10.0, 10.0, poly_ring_auto);
    }
    expect_eq(p.rings.len, 40U);
    expect_near(poly_area(&p), 6000.0, 1e-6);

    locus_cleanup(mesh_free) struct mesh extrude = {0};
    poly_extrude_rings(&p, (struct path_extrude_opts) {
        .width = 2.0, .align = path_align_center, .join = path_join_miter,
    }, &extrude);
    poly_check_extrude_valid(test_loc_here(), &extrude);
    expect_eq(extrude.elems.len, 40U * 48U);

    locus_cleanup(mesh_free) struct mesh mesh = {0};
    expect(poly_triangulate(&p, &mesh));
    expect_eq(mesh.elems.len, 20U * 8U * 3U);
    expect_near(poly_mesh_area(&mesh), 6000.0, 1e-6);

    locus_cleanup(poly_free) struct poly b = {0};
    poly_add_rect(&b, 200.0, 0.0, 20.0, 20.0, poly_ring_auto);
    poly_add_rect(&b, 205.0, 5.0, 10.0, 10.0, poly_ring_auto);

    locus_cleanup(poly_free) struct poly out = {0};
    expect(poly_bool(&p, &b, poly_bool_union, &out));
    expect_eq(out.rings.len, 42U);
    expect_near(poly_area(&out), 6300.0, 1e-4);

    expect(poly_triangulate(&out, &mesh));
    expect_eq(mesh.elems.len, 21U * 8U * 3U);
    expect_near(poly_mesh_area(&mesh), 6300.0, 1e-4);
}


static void t_poly_pt_seg_dist(void)
{
    // Normal scale: interior projection, endpoints, on-segment, and degenerate segment.
    expect_near(geom_pt_seg_dist(make_pt(5.0, 3.0), make_pt(0.0, 0.0), make_pt(10.0, 0.0)), 3.0, 1e-12);
    expect_near(geom_pt_seg_dist(make_pt(-3.0, 4.0), make_pt(0.0, 0.0), make_pt(10.0, 0.0)), 5.0, 1e-12);
    expect_near(geom_pt_seg_dist(make_pt(13.0, -4.0), make_pt(0.0, 0.0), make_pt(10.0, 0.0)), 5.0, 1e-12);
    expect_near(geom_pt_seg_dist(make_pt(5.0, 0.0), make_pt(0.0, 0.0), make_pt(10.0, 0.0)), 0.0, 0.0);
    expect_near(geom_pt_seg_dist(make_pt(4.0, 0.0), make_pt(0.0, 0.0), make_pt(10.0, 0.0)), 0.0, 1e-12);
    expect_near(geom_pt_seg_dist(make_pt(3.0, 4.0), make_pt(0.0, 0.0), make_pt(0.0, 0.0)), 5.0, 1e-12);

    // Sub-1e-162 tiny scale (1e-200): must not underflow to 0.
    double tiny = 1e-200;
    double d_tiny = geom_pt_seg_dist(
            make_pt(0.5 * tiny, tiny), make_pt(0.0, 0.0), make_pt(tiny, 0.0));
    expect_near(d_tiny, tiny, 1e-212);
    double d_tiny_end = geom_pt_seg_dist(
            make_pt(-3.0 * tiny, 4.0 * tiny), make_pt(0.0, 0.0), make_pt(tiny, 0.0));
    expect_near(d_tiny_end, 5.0 * tiny, 1e-211);

    // Above-1.34e154 huge scale (1e155): must not overflow to INFINITY.
    double huge = 1e155;
    double d_huge = geom_pt_seg_dist(
            make_pt(0.5 * huge, huge), make_pt(0.0, 0.0), make_pt(huge, 0.0));
    expect_near(d_huge, huge, 1e143);
    double d_huge_end = geom_pt_seg_dist(
            make_pt(-3.0 * huge, 4.0 * huge), make_pt(0.0, 0.0), make_pt(huge, 0.0));
    expect_near(d_huge_end, 5.0 * huge, 1e144);

    // Non-finite inputs return NaN.
    expect(isnan(geom_pt_seg_dist(make_pt(NAN, 0.0), make_pt(0.0, 0.0), make_pt(1.0, 0.0))));
    expect(isnan(geom_pt_seg_dist(make_pt(0.0, 0.0), make_pt(INFINITY, 0.0), make_pt(1.0, 0.0))));
}

static void t_poly_sweep_and_roughen(void)
{
    // 1. geom_noise_fbm2: deterministic, bounded in [-1, 1], finite on extremes.
    {
        double a = geom_noise_fbm2(3.25, -7.5);
        double b = geom_noise_fbm2(3.25, -7.5);
        expect_near(a, b, 0.0);
        expect_ge(a, -1.0);
        expect_le(a, 1.0);
        expect_near(geom_noise_fbm2(NAN, 1.0), 0.0, 0.0);
        expect_near(geom_noise_fbm2(1.0, INFINITY), 0.0, 0.0);
        double huge = geom_noise_fbm2(1e308, -1e308);
        expect(isfinite(huge));
        expect_ge(huge, -1.0);
        expect_le(huge, 1.0);
    }

    // 2. Single-point disk sweep -> circle with area near pi * r^2.
    {
        struct pt c = make_pt(4.0, 5.0);
        locus_cleanup(poly_free) struct poly out = {0};
        require(poly_sweep_disk(&c, 1, 2.0, &out));
        expect_eq(out.rings.len, 1U);
        expect_near(poly_area(&out), M_PI * 4.0, 0.25);
        expect(poly_contains(&out, c));
        expect(!poly_contains(&out, make_pt(4.0, 7.2)));
    }

    // 3. Straight 2-point capsule sweep -> area near pi*r^2 + 2*r*L.
    {
        static const struct pt seg[] = { { 0.0, 0.0 }, { 6.0, 0.0 } };
        locus_cleanup(poly_free) struct poly out = {0};
        require(poly_sweep_disk(seg, 2, 1.0, &out));
        expect_eq(out.rings.len, 1U);
        expect_near(poly_area(&out), M_PI + 12.0, 0.25);
        expect(poly_contains(&out, make_pt(3.0, 0.5)));
        expect(!poly_contains(&out, make_pt(3.0, 1.2)));
    }

    // 4. Closed loop around a central pillar produces 1 outer ring + 1 hole ring.
    {
        static const struct pt loop[] = {
            { 0.0, 0.0 }, { 8.0, 0.0 }, { 8.0, 8.0 }, { 0.0, 8.0 }, { 0.0, 0.0 },
        };
        locus_cleanup(poly_free) struct poly out = {0};
        require(poly_sweep_disk(loop, array_len(loop), 1.0, &out));
        locus_cleanup(arr_cleanup) poly_ring_meta_arr meta = {0};
        poly_classify(&out, &meta);
        size_t outers = 0, holes = 0;
        for (size_t i = 0; i < meta.len; ++i) {
            if (!meta.v[i].valid) continue;
            if (meta.v[i].is_hole) holes++;
            else outers++;
        }
        expect_eq(outers, 1U);
        expect_eq(holes, 1U);
        expect(poly_contains(&out, make_pt(0.0, 4.0)));
        expect(!poly_contains(&out, make_pt(4.0, 4.0))); // Pillar hole
    }

    // 5. poly_roughen preserves holes, perturbs vertices, and supports in-place out == src.
    {
        locus_cleanup(poly_free) struct poly p = {0};
        poly_add_rect(&p, 0.0, 0.0, 20.0, 20.0, poly_ring_outer);
        poly_add_rect(&p, 7.0, 7.0, 6.0, 6.0, poly_ring_hole);
        double base_area = poly_area(&p);

        locus_cleanup(poly_free) struct poly clean = {0};
        require(poly_roughen(&p, (struct poly_roughen_opts) {
            .step = 1.0, .freq = 0.5, .amp = 0.0,
        }, &clean));
        expect_near(poly_area(&clean), base_area, 1e-6);

        require(poly_roughen(&p, (struct poly_roughen_opts) {
            .step = 0.5, .freq = 0.5, .amp = 0.4,
        }, &p));
        expect_gt(p.verts.len, 24U);
        expect(poly_contains(&p, make_pt(2.0, 2.0)));
        expect(!poly_contains(&p, make_pt(10.0, 10.0)));
        expect_gt(poly_area(&p), base_area * 0.8);
        expect_lt(poly_area(&p), base_area * 1.2);
    }

    // 6. Invalid, sub-ULP, and empty inputs behave consistently.
    {
        struct pt bad = make_pt(NAN, 0.0);
        locus_cleanup(poly_free) struct poly out = {0};
        expect(!poly_sweep_disk(nullptr, 1, 1.0, &out));
        expect(!poly_sweep_disk(&bad, 1, 1.0, &out));
        expect(!poly_sweep_disk(&bad, 1, 0.0, &out));

        // Sub-ULP radius at (1e6, 1e6) collapses all cap vertices onto endpoints -> reject zero-area ring.
        static const struct pt far_pt[] = { { 1e6, 1e6 }, { 1e6 + 10.0, 1e6 } };
        expect(!poly_sweep_disk(far_pt, 1, 1e-12, &out));
        expect_eq(out.rings.len, 0U);
        expect(!poly_sweep_disk(far_pt, 2, 1e-12, &out));
        expect_eq(out.rings.len, 0U);

        // Empty polygon returns true for both amp == 0 and amp > 0; NaN ring returns false for both.
        locus_cleanup(poly_free) struct poly empty = {0};
        expect(poly_roughen(&empty, (struct poly_roughen_opts) { 1.0, 1.0, 0.0 }, &out));
        expect_eq(out.rings.len, 0U);
        expect(poly_roughen(&empty, (struct poly_roughen_opts) { 1.0, 1.0, 0.2 }, &out));
        expect_eq(out.rings.len, 0U);

        locus_cleanup(poly_free) struct poly with_nan = {0};
        poly_add_rect(&with_nan, 0.0, 0.0, 10.0, 10.0, poly_ring_outer);
        poly_add_rect(&with_nan, 20.0, 0.0, 10.0, 10.0, poly_ring_outer);
        with_nan.verts.v[5].x = NAN;
        expect(!poly_roughen(&with_nan, (struct poly_roughen_opts) { 1.0, 1.0, 0.0 }, &out));
        expect(!poly_roughen(&with_nan, (struct poly_roughen_opts) { 1.0, 1.0, 0.2 }, &out));

        expect(!poly_roughen(nullptr, (struct poly_roughen_opts) { 1.0, 1.0, 0.2 }, &out));
        expect(!poly_roughen(&out, (struct poly_roughen_opts) { 0.0, 1.0, 0.2 }, &out));
        expect(!poly_roughen(&out, (struct poly_roughen_opts) { 1.0, 1.0, -0.1 }, &out));
    }
}

static void poly_test_count_hit(size_t ea, size_t eb, void *ctx)
{
    size_t *hits = ctx;
    (void) ea;
    (void) eb;
    (*hits)++;
}

static void t_poly_ring_predicates(void)
{
    static const struct pt sq0[] = {
        { 0.0, 0.0 }, { 10.0, 0.0 }, { 10.0, 10.0 }, { 0.0, 10.0 },
    };
    // Subdivided + rotated version of sq0 (same boundary, extra midpoint vertices).
    static const struct pt sq0_sub[] = {
        { 10.0, 0.0 }, { 10.0, 5.0 }, { 10.0, 10.0 }, { 0.0, 10.0 },
        { 0.0, 0.0 }, { 5.0, 0.0 },
    };
    // Adjacent square sharing edge x = 10 on y in [2, 8].
    static const struct pt sq_adj[] = {
        { 10.0, 2.0 }, { 20.0, 2.0 }, { 20.0, 8.0 }, { 10.0, 8.0 },
    };
    // Overlapping square crossing sq0 on two edges (4 edge intersections total? 2 crossings).
    static const struct pt sq_cross[] = {
        { 5.0, 5.0 }, { 15.0, 5.0 }, { 15.0, 15.0 }, { 5.0, 15.0 },
    };
    // Disjoint square.
    static const struct pt sq_far[] = {
        { 30.0, 0.0 }, { 40.0, 0.0 }, { 40.0, 10.0 }, { 30.0, 10.0 },
    };

    // 1. poly_ring_dist: on boundary, interior, exterior, and invalid inputs.
    expect_near(poly_ring_dist(sq0, 4, make_pt(5.0, 0.0)), 0.0, 1e-12);
    expect_near(poly_ring_dist(sq0, 4, make_pt(3.0, 4.0)), 3.0, 1e-12);
    expect_near(poly_ring_dist(sq0, 4, make_pt(13.0, 14.0)), 5.0, 1e-12);
    expect(isinf(poly_ring_dist(nullptr, 4, make_pt(0.0, 0.0))));
    expect(isinf(poly_ring_dist(sq0, 1, make_pt(0.0, 0.0))));
    expect(isinf(poly_ring_dist(sq0, 4, make_pt(NAN, 0.0))));

    // 2. poly_rings_intersect & poly_ring_intersects_poly.
    struct poly_ring_view v0 = make_poly_ring_view(sq0, 4, bbox_nil());
    struct poly_ring_view v_cross = make_poly_ring_view(sq_cross, 4, bbox_nil());
    struct poly_ring_view v_far = make_poly_ring_view(sq_far, 4, bbox_nil());
    struct poly_ring_view v_adj = make_poly_ring_view(sq_adj, 4, bbox_nil());

    expect(poly_rings_intersect(v0, v_cross, nullptr, nullptr));
    expect(!poly_rings_intersect(v0, v_far, nullptr, nullptr));
    size_t hits = 0;
    expect(poly_rings_intersect(v0, v_cross, poly_test_count_hit, &hits));
    expect_eq(hits, 2U);

    locus_cleanup(poly_free) struct poly p = {0};
    poly_add_ring(&p, sq_far, 4, poly_ring_outer);
    locus_cleanup(arr_cleanup) poly_ring_meta_arr meta = {0};
    poly_classify(&p, &meta);
    expect(!poly_ring_intersects_poly(v0, &p, &meta));
    poly_add_ring(&p, sq_cross, 4, poly_ring_outer);
    poly_classify(&p, &meta);
    expect(poly_ring_intersects_poly(v0, &p, &meta));
    expect(poly_ring_intersects_poly(v0, &p, nullptr));

    // 3. poly_rings_share_edge: collinear shared edge vs staggered vs crossing-only vs disjoint.
    expect(poly_rings_share_edge(v0, v_adj, 1e-4));
    expect(!poly_rings_share_edge(v0, v_cross, 1e-4));
    expect(!poly_rings_share_edge(v0, v_far, 1e-4));
    expect(!poly_rings_share_edge(v0, v_adj, -1.0));

    // Staggered collinear shared boundary edges (< 2/3 full-edge overlap).
    static const struct pt sq_stag[] = {
        { 10.0, 5.0 }, { 20.0, 5.0 }, { 20.0, 15.0 }, { 10.0, 15.0 },
    };
    static const struct pt sq_stag_tiny[] = {
        { 10.0, 9.0 }, { 20.0, 9.0 }, { 20.0, 19.0 }, { 10.0, 19.0 },
    };
    static const struct pt sq_corner[] = {
        { 10.0, 10.0 }, { 20.0, 10.0 }, { 20.0, 20.0 }, { 10.0, 20.0 },
    };
    static const struct pt sq_gap[] = {
        { 10.1, 5.0 }, { 20.1, 5.0 }, { 20.1, 15.0 }, { 10.1, 15.0 },
    };
    struct poly_ring_view v_stag = make_poly_ring_view(sq_stag, 4, bbox_nil());
    struct poly_ring_view v_tiny = make_poly_ring_view(sq_stag_tiny, 4, bbox_nil());
    struct poly_ring_view v_corner = make_poly_ring_view(sq_corner, 4, bbox_nil());
    struct poly_ring_view v_gap = make_poly_ring_view(sq_gap, 4, bbox_nil());
    expect(poly_rings_share_edge(v0, v_stag, 1e-4));
    expect(poly_rings_share_edge(v_stag, v0, 1e-4));
    expect(poly_rings_share_edge(v0, v_tiny, 1e-4));
    expect(!poly_rings_share_edge(v0, v_corner, 1e-4));
    expect(!poly_rings_share_edge(v0, v_gap, 1e-4));

    // 4. poly_rings_match: subdivided + rotated identical ring matches; shifted/different fails.
    struct poly_ring_view v0_sub = make_poly_ring_view(sq0_sub, array_len(sq0_sub), bbox_nil());
    expect(poly_rings_match(v0, v0_sub, 1e-4));
    expect(!poly_rings_match(v0, v_adj, 1e-4));
    expect(!poly_rings_match(v0, v_cross, 1e-4));

    // Identical bbox but carved notch (different area & interior edge) must NOT match.
    static const struct pt sq_notched[] = {
        { 0.0, 0.0 }, { 10.0, 0.0 }, { 10.0, 10.0 }, { 5.0, 10.0 },
        { 5.0, 5.0 }, { 0.0, 10.0 },
    };
    struct poly_ring_view v_notch = make_poly_ring_view(
            sq_notched, array_len(sq_notched), bbox_nil());
    expect(!poly_rings_match(v0, v_notch, 1e-4));

    // Symmetry: adding a zero-area interior diagonal chord must fail in BOTH argument orders.
    static const struct pt sq_chord[] = {
        { 0.0, 0.0 }, { 10.0, 0.0 }, { 10.0, 10.0 }, { 0.0, 10.0 },
        { 0.0, 0.0 }, { 10.0, 10.0 }, { 0.0, 0.0 },
    };
    struct poly_ring_view v_chord = make_poly_ring_view(
            sq_chord, array_len(sq_chord), bbox_nil());
    expect(!poly_rings_match(v0, v_chord, 1e-4));
    expect(!poly_rings_match(v_chord, v0, 1e-4));

    // Non-finite ring vertex returns INFINITY from poly_ring_dist and false from share_edge/match.
    static const struct pt ring_nan[] = {
        { 2.0, 0.0 }, { 8.0, 0.0 }, { NAN, NAN },
    };
    expect(isinf(poly_ring_dist(ring_nan, 3, make_pt(5.0, 0.0))));
    struct poly_ring_view v_nan = make_poly_ring_view(ring_nan, 3, bbox_nil());
    expect(!poly_rings_share_edge(v0, v_nan, 1e-4));
    expect(!poly_rings_match(v0, v_nan, 1e-4));

    // Extreme ±1e308 coordinates: share_edge stays overflow-safe; area-overflow rings reject match.
    static const struct pt huge_a[] = {
        { -1e308, 0.0 }, { 1e308, 0.0 }, { 1e308, 10.0 }, { -1e308, 10.0 },
    };
    static const struct pt huge_b[] = {
        { -1e308, 0.0 }, { 1e308, 0.0 }, { 1e308, -10.0 }, { -1e308, -10.0 },
    };
    struct poly_ring_view vh_a = make_poly_ring_view(huge_a, 4, bbox_nil());
    struct poly_ring_view vh_b = make_poly_ring_view(huge_b, 4, bbox_nil());
    expect(poly_rings_share_edge(vh_a, vh_b, 1e-4));
    expect(!poly_rings_match(vh_a, vh_a, 1e-4));
}

static void t_poly_edge_dist(void)
{
    // Empty, nullptr, degenerate, and non-finite inputs return INFINITY.
    locus_cleanup(poly_free) struct poly empty = {0};
    expect(isinf(poly_edge_dist(nullptr, nullptr, make_pt(0.0, 0.0))));
    expect(isinf(poly_edge_dist(&empty, nullptr, make_pt(0.0, 0.0))));

    poly_begin_ring(&empty, poly_ring_outer);
    poly_push(&empty, make_pt(5.0, 5.0));
    expect(isinf(poly_edge_dist(&empty, nullptr, make_pt(5.0, 5.0))));

    // Multi-ring polygon with outer square [0, 20]^2 and hole [6, 14]^2.
    locus_cleanup(poly_free) struct poly p = {0};
    poly_add_rect(&p, 0.0, 0.0, 20.0, 20.0, poly_ring_outer);
    poly_add_rect(&p, 6.0, 6.0, 8.0, 8.0, poly_ring_hole);
    // Disjoint second island far away to exercise bbox pruning.
    poly_add_rect(&p, 100.0, 0.0, 10.0, 10.0, poly_ring_outer);

    struct bbox ring_bbs[3] = {
        bbox_from_pts(p.verts.v + p.rings.v[0].off, p.rings.v[0].len),
        bbox_from_pts(p.verts.v + p.rings.v[1].off, p.rings.v[1].len),
        bbox_from_pts(p.verts.v + p.rings.v[2].off, p.rings.v[2].len),
    };

    static const struct {
        struct pt q;
        double exp;
    } cases[] = {
        { { -3.0, 4.0 }, 3.0 },   // exterior to outer
        { { 2.0, 10.0 }, 2.0 },   // interior near outer
        { { 5.0, 10.0 }, 1.0 },   // interior near hole
        { { 10.0, 10.0 }, 4.0 },  // inside hole
        { { 14.0, 10.0 }, 0.0 },  // on hole edge
        { { 0.0, 0.0 }, 0.0 },    // on outer vertex
        { { 103.0, 5.0 }, 3.0 },  // inside far island
    };
    for (size_t i = 0; i < array_len(cases); ++i) {
        expect_near(poly_edge_dist(&p, nullptr, cases[i].q), cases[i].exp, 1e-12);
        expect_near(poly_edge_dist(&p, ring_bbs, cases[i].q), cases[i].exp, 1e-12);
    }

    expect(isinf(poly_edge_dist(&p, ring_bbs, make_pt(NAN, 0.0))));

    // Ring containing non-finite vertex is skipped safely.
    locus_cleanup(poly_free) struct poly with_nan = {0};
    poly_add_rect(&with_nan, 0.0, 0.0, 10.0, 10.0, poly_ring_outer);
    with_nan.verts.v[1].x = NAN;
    expect(isinf(poly_edge_dist(&with_nan, nullptr, make_pt(5.0, 5.0))));
}

// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case poly_tests[] = {
    test_case(poly_lifecycle_and_clone),
    test_case(poly_builders),
    test_case(poly_areas_and_bounds),
    test_case(poly_classify),
    test_case(poly_contains),
    test_case(poly_extrude_rings),
    test_case(poly_many_rings),
    test_case(poly_pt_seg_dist),
    test_case(poly_sweep_and_roughen),
    test_case(poly_ring_predicates),
    test_case(poly_edge_dist),
};
