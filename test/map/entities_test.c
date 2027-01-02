/* entities_test.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void ent_cleanup_map(struct map **m)
{
    map_free(*m);
}

static void ent_cleanup_hist(struct hist_tree **h)
{
    hist_free(*h);
}

static struct map_curve ent_make_line_curve(const struct pt *pts, size_t len, bool closed)
{
    struct map_curve c = { .closed = closed };
    for (size_t i = 0; i < len; ++i)
        map_curve_push(&c, pts[i]);
    return c;
}

// -----------------------------------------------------------------------------
// path tests
// -----------------------------------------------------------------------------

static void t_map_path_mesh(void)
{
    locus_cleanup(map_path_free) struct map_path p = map_path_default();
    expect_near(p.style.scale, 1.0, 0.0);
    expect_near(map_path_width(&p), map_path_fallback_width, 0.0);
    expect_near(p.style.miter_limit, 4.0, 0.0);
    expect(!p.style.flip);
    expect_eq(p.style.join, path_join_round);
    expect(rgba_eq(p.style.tint, rgba_white()));
    expect(!map_path_valid(&p)); // Empty curve

    const struct pt pts[3] = { { 0, 0 }, { 4, 0 }, { 8, 2 } };
    p.curve = ent_make_line_curve(pts, 3, false);
    p.curve.segs.v[0].kind = map_seg_cubic;
    p.curve.segs.v[0].c1 = make_pt(1.0, 2.0);
    p.curve.segs.v[0].c2 = make_pt(3.0, -2.0);
    p.curve.segs.v[1].kind = map_seg_quad;
    p.curve.segs.v[1].c1 = make_pt(6.0, 3.0);

    map_asset_ref_set(&p.style.asset, str_lit("pack://paths/cobble.png"), 256, 128);
    expect_near(map_path_width(&p), 0.5, 1e-9); // Natural 128/256 * 1.0 = 0.5
    p.style.scale = 1.0; // Natural tile_len = (256/256) * 1.0 = 1.0
    p.style.ends.start = (struct path_end_opts) {
        .style = path_end_fade,
        .mode = path_taper_last_seg,
    };
    p.style.ends.end = (struct path_end_opts) {
        .style = path_end_triangle,
        .mode = path_taper_last_seg,
    };
    expect(map_path_valid(&p));

    locus_cleanup(mesh_free) struct mesh mesh = {0};
    locus_cleanup(map_curve_flat_free) struct map_curve_flat flat = {0};
    expect(map_path_build_mesh(&p, 0.02, &mesh, &flat));
    map_test_check_mesh_finite(test_loc_here(), &mesh);
    expect(mesh.edge_aa);
    expect_gt(mesh.elems.len, 0UL);
    expect_eq(flat.seg.s0.len, 2UL);

    // Verify natural aspect tile_len = 1.0 => max u >= flat.total_len (includes round-join outer arcs).
    float max_u = 0.0f;
    for (size_t i = 0; i < mesh.verts.len; ++i) {
        if (mesh.verts.v[i].u > max_u) max_u = mesh.verts.v[i].u;
    }
    expect_ge(max_u, (float) flat.total_len - 1e-2f);
    expect_lt(max_u, (float) flat.total_len + 2.0f);

    // Verify start fade covers entire first curved segment (u < seg0_len has alpha < 255).
    double seg0_len = flat.seg.s1.v[0] - flat.seg.s0.v[0];
    bool saw_faded_mid = false;
    bool saw_full_after = false;
    for (size_t i = 0; i < mesh.verts.len; ++i) {
        const struct mesh_vert *v = &mesh.verts.v[i];
        if (v->u > 0.2f && v->u < (float) seg0_len - 0.2f && v->color.a < 255)
            saw_faded_mid = true;
        if (v->u > (float) seg0_len + 0.1f && v->u < max_u - 0.1f) {
            if (rgba_is_nil(v->color) || v->color.a == 255) saw_full_after = true;
        }
    }
    expect(saw_faded_mid);
    expect(saw_full_after);

    // Finish triangle taper pinches finish endpoint vertices down to (8, 2).
    bool saw_pinched_end = false;
    for (size_t i = 0; i < mesh.verts.len; ++i) {
        if (fabs(mesh.verts.v[i].u - max_u) < 1e-3 &&
            pt_dist(mesh_vert_pt(mesh.verts.v[i]), make_pt(8, 2)) < 1e-6)
        {
            saw_pinched_end = true;
        }
    }
    expect(saw_pinched_end);

    // Flipping mirrors v -> 1 - v identically across every mesh vertex.
    p.style.flip = true;
    locus_cleanup(mesh_free) struct mesh flipped = {0};
    expect(map_path_build_mesh(&p, 0.02, &flipped, nullptr));
    require(expect_eq(flipped.verts.len, mesh.verts.len));
    for (size_t i = 0; i < mesh.verts.len; ++i)
        expect_near(flipped.verts.v[i].v, 1.0f - mesh.verts.v[i].v, 1e-6f);
    p.style.flip = false;

    // Bounds contain every mesh vertex.
    struct bbox pb = map_path_bounds(&p);
    expect(bbox_valid(pb));
    for (size_t i = 0; i < mesh.verts.len; ++i)
        expect(bbox_contains(pb, mesh_vert_pt(mesh.verts.v[i])));

    // Clone & invalid mutations + scale doubling doubles natural width and tile_len.
    locus_cleanup(map_path_free) struct map_path cp = map_path_clone(&p);
    expect(map_path_valid(&cp));
    cp.style.scale = 2.0;
    expect_near(map_path_width(&cp), 1.0, 1e-9);
    cp.style.scale = 0.0;
    expect(!map_path_valid(&cp));
    expect(!map_path_build_mesh(&cp, 0.02, &mesh, nullptr));
    cp.style.scale = -1.0;
    expect(!map_path_valid(&cp));
    cp.style.scale = DBL_TRUE_MIN;
    expect(!map_path_valid(&cp));
    cp.style.asset.w = 512;
    cp.style.scale = DBL_MAX;
    expect(!map_path_valid(&cp));
}


// -----------------------------------------------------------------------------
// wall splitting, seam stitching & caps
// -----------------------------------------------------------------------------

static void t_map_wall_split_and_caps(void)
{
    locus_cleanup(map_wall_free) struct map_wall w = map_wall_default();
    w.id = make_map_id(map_kind_wall, 1);
    const struct pt open_pts[2] = { { 0, 0 }, { 10, 0 } };
    w.curve = ent_make_line_curve(open_pts, 2, false);
    expect(map_wall_valid(&w));

    locus_cleanup(mesh_free) struct mesh mesh = {0};
    locus_cleanup(arr_cleanup) map_wall_cap_arr caps = {0};

    // 0 portals on open wall -> 1 run, 2 caps.
    expect(map_wall_build_split(&w, nullptr, 0, 0.02, (struct map_wall_out) { .mesh = &mesh, .caps = &caps }));
    map_test_check_mesh_finite(test_loc_here(), &mesh);
    expect(mesh.edge_aa);
    expect_eq(caps.len, 2UL);
    expect(caps.v[0].start_cap && !caps.v[1].start_cap);
    expect_near(caps.v[0].pos.x, 0.0, 1e-9);
    expect_near(caps.v[1].pos.x, 10.0, 1e-9);
    expect_near(fabs(caps.v[0].angle), f64_pi, 1e-9);
    expect_near(caps.v[1].angle, 0.0, 1e-9);

    // Flip mirrors V across the centered wall while caps stay on the centerline (y == 0).
    for (int f = 0; f < 2; ++f) {
        w.style.flip = (f != 0);
        expect(map_wall_build_split(&w, nullptr, 0, 0.02, (struct map_wall_out) { .mesh = &mesh, .caps = &caps }));
        expect_eq(caps.len, 2UL);
        expect_near(caps.v[0].pos.y, 0.0, 1e-9);
        expect_near(caps.v[1].pos.y, 0.0, 1e-9);
        // On +X segment (n_left = -Y), unflipped puts v=0 at min y and v=1 at max y;
        // flipped swaps v=1 to min y and v=0 to max y.
        float exp_v_top = w.style.flip ? 1.0f : 0.0f;
        float exp_v_bot = w.style.flip ? 0.0f : 1.0f;
        for (size_t vi = 0; vi < mesh.verts.len; ++vi) {
            const struct mesh_vert *mv = &mesh.verts.v[vi];
            if (mv->y < -1e-9) expect_near(mv->v, exp_v_top, 1e-6);
            else if (mv->y > 1e-9) expect_near(mv->v, exp_v_bot, 1e-6);
            else expect_near(mv->v, 0.5f, 1e-6);
        }
    }
    w.style.flip = false;

    // 2 overlapping portals -> merged into 1 gap -> 2 runs, 4 caps.
    locus_cleanup(map_portal_free) struct map_portal p1 = map_portal_default();
    locus_cleanup(map_portal_free) struct map_portal p2 = map_portal_default();
    p1.host.id = w.id;
    p1.host.seg.ix = 0;
    p1.host.seg.t = 0.3;
    p1.scale = 2.0; // Untextured fallback width 1.0 * 2.0 = 2.0 -> [2, 4]
    p2.host.id = w.id;
    p2.host.seg.ix = 0;
    p2.host.seg.t = 0.45;
    p2.scale = 2.0; // [3.5, 5.5] -> merged [2, 5.5]
    const struct map_portal *ptrs[2] = { &p1, &p2 };
    expect(map_wall_build_split(&w, ptrs, 2, 0.02, (struct map_wall_out) { .mesh = &mesh, .caps = &caps }));
    map_test_check_mesh_finite(test_loc_here(), &mesh);
    expect_eq(caps.len, 4UL);
    expect_near(caps.v[1].pos.x, 2.0, 1e-9);
    expect_near(caps.v[2].pos.x, 5.5, 1e-9);

    // Portal covering whole wall -> empty mesh, 0 caps.
    p1.host.seg.t = 0.5;
    p1.scale = 20.0;
    expect(map_wall_build_split(&w, &ptrs[0], 1, 0.02, (struct map_wall_out) { .mesh = &mesh, .caps = &caps }));
    expect_eq(mesh.elems.len, 0UL);
    expect_eq(caps.len, 0UL);

    // Closed square loop (0,0)->(4,0)->(4,4)->(0,4), perimeter L = 16.
    locus_cleanup(map_wall_free) struct map_wall loop = map_wall_default();
    loop.id = make_map_id(map_kind_wall, 2);
    const struct pt sq[4] = { { 0, 0 }, { 4, 0 }, { 4, 4 }, { 0, 4 } };
    loop.curve = ent_make_line_curve(sq, 4, true);

    // 0 portals on closed loop -> 1 closed loop, 0 end caps.
    expect(map_wall_build_split(&loop, nullptr, 0, 0.02, (struct map_wall_out) { .mesh = &mesh, .caps = &caps }));
    map_test_check_mesh_finite(test_loc_here(), &mesh);
    expect_gt(mesh.elems.len, 0UL);
    expect_eq(caps.len, 0UL);

    // 1 portal on seg 1 -> seam-stitched across vertex 0=(0,0) -> ONLY 2 caps, 0 caps at (0,0).
    p1.host.id = loop.id;
    p1.host.seg.ix = 1;
    p1.host.seg.t = 0.5; // arc s = 6.0, cutout [5.0, 7.0]
    p1.scale = 2.0;
    expect(map_wall_build_split(&loop, &ptrs[0], 1, 0.02, (struct map_wall_out) { .mesh = &mesh, .caps = &caps }));
    map_test_check_mesh_finite(test_loc_here(), &mesh);
    expect_eq(caps.len, 2UL);
    // Watertight single-run miter join around (0,0) -> 5 centerline-split trapezoidal segments = 60 indices,
    // plus miter vertex (-0.125, -0.125).
    expect_eq(mesh.elems.len, 60UL);
    bool has_seam_miter = false;
    for (size_t i = 0; i < mesh.verts.len; ++i) {
        if (pt_dist(mesh_vert_pt(mesh.verts.v[i]), make_pt(-0.125, -0.125)) < 1e-9)
            has_seam_miter = true;
    }
    expect(has_seam_miter);
    for (size_t i = 0; i < caps.len; ++i)
        expect_gt(pt_dist(caps.v[i].pos, make_pt(0, 0)), 1.0);
    expect_near(caps.v[0].pos.x, 4.0, 1e-9);
    expect_near(caps.v[0].pos.y, 3.0, 1e-9);
    expect_near(caps.v[1].pos.x, 4.0, 1e-9);
    expect_near(caps.v[1].pos.y, 1.0, 1e-9);

    // Portal straddling vertex 0 -> cuts [15, 16] and [0, 1] -> 1 open run [1, 15], 2 caps.
    p1.host.seg.ix = 0;
    p1.host.seg.t = 0.0;
    p1.scale = 2.0;
    expect(map_wall_build_split(&loop, &ptrs[0], 1, 0.02, (struct map_wall_out) { .mesh = &mesh, .caps = &caps }));
    map_test_check_mesh_finite(test_loc_here(), &mesh);
    expect_eq(caps.len, 2UL);
    expect_near(caps.v[0].pos.x, 1.0, 1e-9);
    expect_near(caps.v[0].pos.y, 0.0, 1e-9);
    expect_near(caps.v[1].pos.x, 0.0, 1e-9);
    expect_near(caps.v[1].pos.y, 1.0, 1e-9);

    // 2 portals away from seam -> stitched run across (0,0) + middle run -> 4 caps.
    p1.host.seg.ix = 1;
    p1.host.seg.t = 0.5;
    p1.scale = 2.0;
    p2.host.id = loop.id;
    p2.host.seg.ix = 3;
    p2.host.seg.t = 0.5;
    p2.scale = 2.0;
    expect(map_wall_build_split(&loop, ptrs, 2, 0.02, (struct map_wall_out) { .mesh = &mesh, .caps = &caps }));
    expect_eq(caps.len, 4UL);
    for (size_t i = 0; i < caps.len; ++i)
        expect_gt(pt_dist(caps.v[i].pos, make_pt(0, 0)), 0.5);

    loop.style.end_cap.enabled = false;
    expect(map_wall_build_split(&loop, ptrs, 2, 0.02, (struct map_wall_out) { .mesh = &mesh, .caps = &caps }));
    expect_eq(caps.len, 0UL);
}


// -----------------------------------------------------------------------------
// lights & portal poses / remapping
// -----------------------------------------------------------------------------

static void t_map_wall_and_portal_lights(void)
{
    locus_cleanup(map_wall_free) struct map_wall w = map_wall_default();
    w.id = make_map_id(map_kind_wall, 10);
    const struct pt pts[2] = { { 0, 0 }, { 10, 0 } };
    w.curve = ent_make_line_curve(pts, 2, false);

    locus_cleanup(map_portal_free) struct map_portal p = map_portal_default();
    p.host.id = w.id;
    p.host.seg.ix = 0;
    p.host.seg.t = 0.5;
    p.scale = 2.0; // [4, 6]
    const struct map_portal *ptrs[1] = { &p };

    locus_cleanup(arr_cleanup) map_light_wall_arr lights = {0};

    // Default wall height is Layer + Open portal -> 2 solid segments at layer height, gap [4, 6] unobstructed.
    expect_eq(w.style.light.height, map_wall_height_layer);
    p.light.state = map_portal_open;
    map_wall_extract_lights(&w, 3.0, ptrs, 1, 0.02, &lights);
    expect_eq(lights.len, 2UL);
    expect_near(lights.v[0].height, 3.0f, 1e-6);
    expect_near(lights.v[0].a.x, 0.0, 1e-9);
    expect_near(lights.v[0].b.x, 4.0, 1e-9);
    expect_near(lights.v[1].a.x, 6.0, 1e-9);
    expect_near(lights.v[1].b.x, 10.0, 1e-9);
    expect_near(lights.v[0].opacity, 1.0f, 1e-6);

    // Infinite wall height + Open portal -> infinite height segments.
    arr_clear(&lights);
    w.style.light.height = map_wall_height_infinite;
    map_wall_extract_lights(&w, 3.0, ptrs, 1, 0.02, &lights);
    expect_eq(lights.len, 2UL);
    expect(isinf(lights.v[0].height));

    // Layer height + Closed portal -> emits opaque portal segment [4, 6] at layer_shadow_h.
    arr_clear(&lights);
    w.style.light.height = map_wall_height_layer;
    p.light.state = map_portal_closed;
    map_wall_extract_lights(&w, 2.5, ptrs, 1, 0.02, &lights);
    expect_eq(lights.len, 3UL);
    expect_near(lights.v[2].height, 2.5f, 1e-6);
    expect_near(lights.v[2].a.x, 4.0, 1e-9);
    expect_near(lights.v[2].b.x, 6.0, 1e-9);
    expect_near(lights.v[2].opacity, 1.0f, 1e-6);
    expect(rgba_eq(lights.v[2].tint, make_rgba(0, 0, 0, 255)));

    // Translucent wall + Window portal.
    arr_clear(&lights);
    w.style.light.mode = map_wall_light_translucent;
    w.style.light.tint = make_rgba(0x11, 0x22, 0x33, 0xFF);
    w.style.light.opacity = 0.4;
    p.light.state = map_portal_window;
    p.light.tint = make_rgba(0xAA, 0xBB, 0xCC, 0xFF);
    p.light.opacity = 0.35;
    map_wall_extract_lights(&w, 2.5, ptrs, 1, 0.02, &lights);
    expect_eq(lights.len, 3UL);
    expect(rgba_eq(lights.v[0].tint, w.style.light.tint));
    expect_near(lights.v[0].opacity, 0.4f, 1e-6);
    expect(rgba_eq(lights.v[2].tint, p.light.tint));
    expect_near(lights.v[2].opacity, 0.35f, 1e-6);

    // Wall light_mode_none still emits closed portal occluder.
    arr_clear(&lights);
    w.style.light.mode = map_wall_light_none;
    p.light.state = map_portal_closed;
    map_wall_extract_lights(&w, 2.5, ptrs, 1, 0.02, &lights);
    expect_eq(lights.len, 1UL);
    expect_near(lights.v[0].a.x, 4.0, 1e-9);
    expect_near(lights.v[0].b.x, 6.0, 1e-9);

    // Freestanding portal lights.
    locus_cleanup(map_portal_free) struct map_portal free_p = map_portal_default();
    free_p.pos = make_pt(5.0, 5.0);
    free_p.angle = 0.0;
    free_p.scale = 2.0;

    arr_clear(&lights);
    free_p.light.state = map_portal_open;
    map_portal_extract_freestanding_light(&free_p, 2.0, &lights);
    expect_eq(lights.len, 0UL);

    free_p.light.state = map_portal_closed;
    map_portal_extract_freestanding_light(&free_p, 2.0, &lights);
    expect_eq(lights.len, 1UL);
    expect_near(lights.v[0].a.x, 4.0, 1e-9);
    expect_near(lights.v[0].b.x, 6.0, 1e-9);
    expect_near(lights.v[0].height, 2.0f, 1e-6);

    arr_clear(&lights);
    free_p.light.state = map_portal_window;
    free_p.light.opacity = 0.25;
    map_portal_extract_freestanding_light(&free_p, INFINITY, &lights);
    expect_eq(lights.len, 1UL);
    expect(isinf(lights.v[0].height));
    expect_near(lights.v[0].opacity, 0.25f, 1e-6);

    // Invalid / zero / subnormal (< FLT_TRUE_MIN) layer_shadow_h must not become INFINITY.
    static constexpr double bad_hs[] = { 0.0, -2.5, 1e-50, NAN };
    w.style.light.mode = map_wall_light_opaque;
    w.style.light.height = map_wall_height_layer;
    p.light.state = map_portal_closed;
    free_p.light.state = map_portal_closed;
    for (size_t i = 0; i < array_len(bad_hs); ++i) {
        arr_clear(&lights);
        map_wall_extract_lights(&w, bad_hs[i], ptrs, 1, 0.02, &lights);
        expect_eq(lights.len, 0UL);
        map_portal_extract_freestanding_light(&free_p, bad_hs[i], &lights);
        expect_eq(lights.len, 0UL);
    }

    // Infinite wall height ignores layer_shadow_h.
    arr_clear(&lights);
    w.style.light.height = map_wall_height_infinite;
    map_wall_extract_lights(&w, 0.0, ptrs, 1, 0.02, &lights);
    expect_eq(lights.len, 3UL);
    expect(isinf(lights.v[0].height));

    // Portal with cut_wall == false skips visual split (and interior caps) while still splitting lights.
    locus_cleanup(mesh_free) struct mesh mesh = {0};
    locus_cleanup(arr_cleanup) map_wall_cap_arr caps = {0};
    p.cut.enabled = false;
    p.light.state = map_portal_open;
    w.style.light.mode = map_wall_light_opaque;
    w.style.light.height = map_wall_height_infinite;
    w.style.end_cap.enabled = true;
    expect(map_wall_build_split(&w, ptrs, 1, 0.02, (struct map_wall_out) { .mesh = &mesh, .caps = &caps }));
    expect_eq(caps.len, 2UL); // Only the 2 outer endpoints; no interior portal cut caps.
    arr_clear(&lights);
    map_wall_extract_lights(&w, 0.0, ptrs, 1, 0.02, &lights);
    expect_eq(lights.len, 2UL); // Open portal still splits light occluder into 2 segments.

    // cut_scale shrinks/widens only the visual wall cutout without changing portal width.
    p.cut.enabled = true;
    p.cut.scale = 0.5;
    expect(map_wall_build_split(&w, ptrs, 1, 0.02, (struct map_wall_out) { .mesh = &mesh, .caps = &caps }));
    expect_eq(caps.len, 4UL);
    expect_near(caps.v[1].pos.x, 4.5, 1e-6); // 5.0 - 0.5*(2.0*0.5)
    expect_near(caps.v[2].pos.x, 5.5, 1e-6); // 5.0 + 0.5*(2.0*0.5)

    // Regression: portal-split wall at large coordinate producing a 1-point sliver run
    // after a flagged run must not OOB or crash in map_curve_flat_merge_diag().
    {
        locus_cleanup(map_wall_free) struct map_wall bw = map_wall_default();
        bw.id = make_map_id(map_kind_wall, 99);
        bw.style.scale = 4.0;
        bw.style.join = path_join_miter;
        map_curve_push(&bw.curve, make_pt(1e10, 0.0));
        map_curve_push(&bw.curve, make_pt(1e10 + 4.0, 0.0));
        map_curve_push(&bw.curve, make_pt(1e10, 0.1));
        map_curve_push(&bw.curve, make_pt(1e10 + 10.0, 0.1));

        locus_cleanup(map_portal_free) struct map_portal bp = map_portal_default();
        bp.host.id = bw.id;
        bp.host.seg.ix = 2;
        bp.host.seg.t = 0.9999999999;
        bp.scale = 0.2;
        bp.cut.enabled = true;
        const struct map_portal *bptrs[1] = { &bp };

        locus_cleanup(map_curve_flat_free) struct map_curve_flat bflat = {0};
        expect(map_wall_build_split(&bw, bptrs, 1, 0.02, (struct map_wall_out) { .mesh = &mesh, .caps = &caps, .flat = &bflat }));
        map_test_check_mesh_finite(test_loc_here(), &mesh);
    }

    // Subnormal opacity (< FLT_TRUE_MIN) underflowing float must emit 0 lights.
    arr_clear(&lights);
    w.style.light.height = map_wall_height_layer;
    w.style.light.mode = map_wall_light_translucent;
    w.style.light.opacity = 1e-50;
    p.light.state = map_portal_window;
    p.light.opacity = 1e-50;
    map_wall_extract_lights(&w, 2.5, ptrs, 1, 0.02, &lights);
    expect_eq(lights.len, 0UL);

    free_p.light.state = map_portal_window;
    free_p.light.opacity = 1e-50;
    map_portal_extract_freestanding_light(&free_p, 2.5, &lights);
    expect_eq(lights.len, 0UL);
}

static void t_map_portal_pose_and_remap(void)
{
    // Freestanding pose + natural 256 px/cell dimensions scaled uniformly.
    locus_cleanup(map_portal_free) struct map_portal fp = map_portal_default();
    fp.pos = make_pt(3.0, 4.0);
    fp.angle = 0.5;
    fp.scale = 2.0;
    map_asset_ref_set(&fp.asset, str_lit("pack://portals/door.png"), 256, 64);

    struct map_portal_pose pose = {0};
    expect(map_portal_pose_eval(&fp, nullptr, nullptr, &pose));
    expect(!pose.anchored);
    expect_near(pose.center.x, 3.0, 0.0);
    expect_near(pose.center.y, 4.0, 0.0);
    expect_near(pose.width, 2.0, 1e-9);     // (256/256) * 2.0
    expect_near(pose.thickness, 0.5, 1e-9); // (64/256) * 2.0

    // Hosted pose anchored on centered wall spine (natural wall thickness 512/256 * 0.2 = 0.4).
    locus_cleanup(map_wall_free) struct map_wall w = map_wall_default();
    w.id = make_map_id(map_kind_wall, 5);
    const struct pt pts[3] = { { 0, 0 }, { 10, 0 }, { 20, 0 } };
    w.curve = ent_make_line_curve(pts, 3, false);
    map_asset_ref_set(&w.style.asset, str_lit("pack://walls/stone.png"), 1024, 512);
    w.style.scale = 0.2; // Natural 2.0 * 0.2 = 0.4
    expect_near(map_wall_thickness(&w), 0.4, 1e-9);

    locus_cleanup(map_portal_free) struct map_portal hp = map_portal_default();
    hp.host.id = w.id;
    hp.host.seg.ix = 0;
    hp.host.seg.t = 0.4; // world (4, 0)
    hp.scale = 1.0;

    // Untextured hosted portal falls back to host wall thickness; textured preserves natural aspect.
    expect(map_portal_pose_eval(&hp, &w, nullptr, &pose));
    expect(pose.anchored);
    expect_near(pose.base_center.x, 4.0, 1e-9);
    expect_near(pose.base_center.y, 0.0, 1e-9);
    expect_near(pose.center.x, 4.0, 1e-9);
    expect_near(pose.center.y, 0.0, 1e-9);
    expect_near(pose.width, 1.0, 1e-9);
    expect_near(pose.thickness, 0.4, 1e-9);
    expect_near(pose.angle, 0.0, 1e-9);

    // wall_offset shifts hosted center laterally along host normal (0, -1).
    hp.host.offset = 0.5;
    expect(map_portal_pose_eval(&hp, &w, nullptr, &pose));
    expect_near(pose.center.x, 4.0, 1e-9);
    expect_near(pose.center.y, -0.5, 1e-9);
    hp.host.offset = 0.0;

    map_asset_ref_set(&hp.asset, str_lit("pack://portals/double_door.png"), 512, 128);
    expect(map_portal_pose_eval(&hp, &w, nullptr, &pose));
    expect_near(pose.width, 2.0, 1e-9);     // 512/256
    expect_near(pose.thickness, 0.5, 1e-9); // 128/256 (preserved natural aspect, independent of host 0.4)
    map_asset_ref_clear(&hp.asset);

    // Insert vertex on seg 0 at t=0.6 -> hp on left half stays at (4, 0).
    size_t ins_ix = 0;
    expect(map_curve_insert_vert(&w.curve, 0, 0.6, &ins_ix));
    map_portal_remap_insert(&hp, 0, 0.6);
    expect(map_portal_pose_eval(&hp, &w, nullptr, &pose));
    expect_eq(hp.host.seg.ix, 0U);
    expect_near(pose.base_center.x, 4.0, 1e-9);

    // Delete inserted vertex -> remap_delete restores position near (4, 0).
    struct pt old_pos = pose.base_center;
    expect(map_curve_del_vert(&w.curve, ins_ix));
    locus_cleanup(map_curve_flat_free) struct map_curve_flat flat = {0};
    expect(map_curve_flatten(&w.curve, 0.02, &flat));
    map_portal_remap_delete(&hp, &flat, old_pos);
    expect(map_portal_pose_eval(&hp, &w, &flat, &pose));
    expect_near(pose.base_center.x, 4.0, 1e-6);

    // Closed-loop hosted portal with width >= total_len must not flip 180 deg.
    {
        locus_cleanup(map_wall_free) struct map_wall loop = map_wall_default();
        loop.id = make_map_id(map_kind_wall, 11);
        const struct pt sq[4] = { { 0, 0 }, { 4, 0 }, { 4, 4 }, { 0, 4 } };
        loop.curve = ent_make_line_curve(sq, 4, true);

        locus_cleanup(map_portal_free) struct map_portal lp = map_portal_default();
        lp.host.id = loop.id;
        lp.host.seg.ix = 0;
        lp.host.seg.t = 0.5;
        lp.scale = 24.0; // > perimeter 16.0
        expect(map_portal_pose_eval(&lp, &loop, nullptr, &pose));
        expect_near(pose.angle, 0.0, 1e-9);
    }

    // map_portal_remap_insert guards NaN and clamps out-of-range split_t to [0, 1].
    {
        locus_cleanup(map_portal_free) struct map_portal rp = map_portal_default();
        rp.host.id = w.id;
        rp.host.seg.ix = 0;
        rp.host.seg.t = 0.4;
        map_portal_remap_insert(&rp, 0, NAN);
        expect_eq(rp.host.seg.ix, 0U);
        expect_near(rp.host.seg.t, 0.4, 0.0);

        map_portal_remap_insert(&rp, 0, -0.5); // Clamps to 0.0 -> right half
        expect_eq(rp.host.seg.ix, 1U);
        expect_near(rp.host.seg.t, 0.4, 1e-9);

        rp.host.seg.ix = 0;
        rp.host.seg.t = 0.4;
        map_portal_remap_insert(&rp, 0, 1.5); // Clamps to 1.0 -> left half
        expect_eq(rp.host.seg.ix, 0U);
        expect_near(rp.host.seg.t, 0.4, 1e-9);
    }

    // Hosted portal whose lateral offset pushes center to non-finite returns false;
    // freestanding portal light extraction guards overflowing endpoints.
    {
        locus_cleanup(map_wall_free) struct map_wall ew = map_wall_default();
        ew.id = make_map_id(map_kind_wall, 12);
        const struct pt epts[2] = { { 1e308, 0.0 }, { 1e308, 10.0 } };
        ew.curve = ent_make_line_curve(epts, 2, false);

        locus_cleanup(map_portal_free) struct map_portal ep = map_portal_default();
        ep.host.id = ew.id;
        ep.host.seg.t = 0.5;
        ep.host.offset = 1e308;
        expect(!map_portal_pose_eval(&ep, &ew, nullptr, &pose));

        locus_cleanup(map_portal_free) struct map_portal fp_ovf = map_portal_default();
        fp_ovf.pos = make_pt(1.2e308, 0.0);
        fp_ovf.scale = 1.5e308;
        fp_ovf.light.state = map_portal_closed;
        expect(!map_portal_valid(&fp_ovf));
        locus_cleanup(arr_cleanup) map_light_wall_arr plights = {0};
        map_portal_extract_freestanding_light(&fp_ovf, 2.0, &plights);
        expect_eq(plights.len, 0UL);
    }
}


// -----------------------------------------------------------------------------
// map entity CRUD, resize & prefs config
// -----------------------------------------------------------------------------

static void t_map_entities_crud_and_resize(void)
{
    locus_cleanup(ent_cleanup_map) struct map *m = map_alloc((struct map_opts) {
        .name = str_lit("Dungeon"),
        .grid = map_grid_from_preset(map_preset_vtt_small),
    });
    require_not_null(m);
    locus_cleanup(ent_cleanup_hist) struct hist_tree *hist =
            hist_alloc((struct hist_opts) { .root_label = str_lit("Init") });
    require_not_null(hist);

    struct map_level *lvl = map_active_level(m);
    map_id lyr0 = lvl->layers.v[0].id;
    map_id lyr1 = lvl->layers.v[1].id;
    map_id lyr_noprint = lvl->layers.v[lvl->layers.len - 1].id;

    // Add path, walls, hosted portal, and freestanding portal.
    locus_cleanup(map_path_free) struct map_path p_src = map_path_default();
    const struct pt p_pts[2] = { { 1e-12, -1e-12 }, { 5.0 + 1e-12, 2.0 - 1e-12 } };
    p_src.curve = ent_make_line_curve(p_pts, 2, false);
    p_src.curve.segs.v[0].kind = map_seg_cubic;
    p_src.curve.segs.v[0].c1 = make_pt(1.5 + 1e-12, 3.0 - 1e-12);
    p_src.curve.segs.v[0].c2 = make_pt(3.5 - 1e-12, -1.0 + 1e-12);
    map_id pid = map_add_path(m, lyr0, &p_src);
    expect_ne(pid, map_id_nil);

    locus_cleanup(map_wall_free) struct map_wall w_src = map_wall_default();
    w_src.style.light.height = map_wall_height_infinite;
    const struct pt w_pts[2] = { { 1.0, 1.0 }, { 9.0, 1.0 } };
    w_src.curve = ent_make_line_curve(w_pts, 2, false);
    map_id wid1 = map_add_wall(m, lyr0, &w_src);
    map_id wid2 = map_add_wall(m, lyr_noprint, &w_src);
    expect(wid1 != map_id_nil && wid2 != map_id_nil);

    locus_cleanup(map_portal_free) struct map_portal hp_src = map_portal_default();
    hp_src.host.id = wid1;
    hp_src.host.seg.ix = 0;
    hp_src.host.seg.t = 0.5;
    map_id hpid = map_add_portal(m, lyr1, &hp_src); // Synced to host lyr0
    expect_ne(hpid, map_id_nil);
    expect_eq(map_entity_layer_id(m, hpid), lyr0);

    locus_cleanup(map_portal_free) struct map_portal fp_src = map_portal_default();
    fp_src.pos = make_pt(2.0 + 1e-12, 7.0 - 1e-12);
    map_id fpid = map_add_portal(m, lyr0, &fp_src);
    expect_ne(fpid, map_id_nil);

    expect(map_entity_valid(m, pid));
    expect_eq(map_entity_kind(m, wid1), map_kind_wall);
    expect(!map_entity_valid(m, lyr0));
    expect_not_null(map_entity_curve(m, pid));
    expect_not_null(map_entity_curve_c(m, wid1));
    expect_null(map_entity_curve_c(m, hpid));
    expect_not_null(map_entity_asset_c(m, pid));
    expect_not_null(map_entity_asset_c(m, wid1));
    expect_not_null(map_entity_asset_c(m, hpid));
    expect_null(map_entity_asset_c(m, lyr0));
    expect(map_validate(m));

    // Collect anchored portals.
    locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};
    map_wall_portals_collect(m, wid1, &anchored);
    expect_eq(anchored.len, 1UL);
    expect_eq(anchored.v[0]->id, hpid);

    // Deleting wall with anchored portal fails; deleting hosted portal rejects layer move.
    expect(!map_del_entity(m, wid1));
    expect(!map_entity_set_layer(m, hpid, lyr1));

    // Moving wall to lyr1 cascades hosted portal's layer_id.
    expect(map_entity_set_layer(m, wid1, lyr1));
    expect_eq(map_entity_layer_id(m, wid1), lyr1);
    expect_eq(map_entity_layer_id(m, hpid), lyr1);
    expect(map_validate(m));

    // Printable vs all light extraction.
    locus_cleanup(arr_cleanup) map_light_wall_arr lvl_lights = {0};
    map_level_extract_lights(lvl, false, 0.02, &lvl_lights);
    size_t all_lights = lvl_lights.len;
    map_level_extract_lights(lvl, true, 0.02, &lvl_lights);
    expect_lt(lvl_lights.len, all_lights);

    // Bit-exact map_hist_resize() undo for curves & freestanding portals.
    struct pt orig_p0 = map_path_get_c(m, pid)->curve.pts.v[0].pos;
    struct pt orig_c1 = map_path_get_c(m, pid)->curve.segs.v[0].c1;
    struct pt orig_fp = map_portal_get_c(m, fpid)->pos;

    expect_ne(map_hist_resize(m, hist, 1000, 500, 10, 20), hist_id_nil);
    expect_near(map_portal_get_c(m, fpid)->pos.x, 1002.0, 1e-9);
    expect(map_validate(m));

    expect(hist_undo(hist, m));
    struct pt got_p0 = map_path_get_c(m, pid)->curve.pts.v[0].pos;
    struct pt got_c1 = map_path_get_c(m, pid)->curve.segs.v[0].c1;
    struct pt got_fp = map_portal_get_c(m, fpid)->pos;
    expect_mem_eq(&got_p0, &orig_p0, sizeof(orig_p0));
    expect_mem_eq(&got_c1, &orig_c1, sizeof(orig_c1));
    expect_mem_eq(&got_fp, &orig_fp, sizeof(orig_fp));
    expect(map_validate(m));

    // Sync spatial updates wall + anchored portal BVH bounds.
    struct map_wall *w1_mut = map_wall_get(m, wid1);
    require_not_null(w1_mut);
    map_curve_move_vert(&w1_mut->curve, 1, make_pt(15.0, 4.0));
    expect(map_entity_sync_spatial(m, wid1));
    expect(map_validate(m));
    struct bbox p_bvh = bvh_bbox(&lvl->spatial, map_portal_get_c(m, hpid)->spatial_node);
    struct bbox p_exp = map_portal_bounds(map_portal_get_c(m, hpid), w1_mut);
    expect_mem_eq(&p_bvh, &p_exp, sizeof(p_exp));

    // Sync spatial on hosted portal bumps host->cut_gen and updates portal BVH bounds.
    uint64_t cg_before = w1_mut->cut_gen;
    struct map_portal *hp_mut = map_portal_get(m, hpid);
    require_not_null(hp_mut);
    hp_mut->host.seg.t = 0.25;
    expect(map_entity_sync_spatial(m, hpid));
    expect_gt(w1_mut->cut_gen, cg_before);
    p_bvh = bvh_bbox(&lvl->spatial, hp_mut->spatial_node);
    p_exp = map_portal_bounds(hp_mut, w1_mut);
    expect_mem_eq(&p_bvh, &p_exp, sizeof(p_exp));

    // Swap-remove reindex check across multiple walls.
    map_id wid3 = map_add_wall(m, lyr0, &w_src);
    expect_ne(wid3, map_id_nil);
    expect(map_del_entity(m, wid2));
    expect_null(map_wall_get(m, wid2));
    expect_not_null(map_wall_get(m, wid1));
    expect_not_null(map_wall_get(m, wid3));
    expect(map_validate(m));

    // Detach and restore a level containing path, wall, and portals.
    map_id extra_lvl = map_add_level(m, str_lit("Upper"), SIZE_MAX);
    require(extra_lvl != map_id_nil);
    map_id extra_lyr = map_level(m, extra_lvl)->layers.v[0].id;
    map_id ew = map_add_wall(m, extra_lyr, &w_src);
    hp_src.host.id = ew;
    map_id ehp = map_add_portal(m, extra_lyr, &hp_src);
    expect(ew != map_id_nil && ehp != map_id_nil);
    locus_cleanup(map_level_free) struct map_level det_lvl = {0};
    size_t det_ix = 0;
    expect(map_detach_level(m, extra_lvl, &det_lvl, &det_ix));
    expect_null(map_wall_get(m, ew));
    expect_null(map_portal_get(m, ehp));
    expect(map_validate(m));
    expect(map_restore_level(m, &det_lvl, det_ix));
    expect_not_null(map_wall_get(m, ew));
    expect_not_null(map_portal_get(m, ehp));
    expect(map_validate(m));
    expect(map_del_level(m, extra_lvl));

    // Delete + restore hosted portal, then delete wall, then delete layer.
    locus_cleanup(map_portal_free) struct map_portal saved_hp =
            map_portal_clone(map_portal_get_c(m, hpid));
    expect(map_del_entity(m, hpid));
    expect(map_restore_portal(m, &saved_hp));
    expect(map_validate(m));

    expect(map_del_layer(m, lyr1)); // Cascades wid1 + hpid cleanly
    expect_null(map_wall_get(m, wid1));
    expect_null(map_portal_get(m, hpid));
    expect(map_validate(m));
}

static void t_map_prefs_cfg(void)
{
    struct map_prefs_cfg cfg = {0};
    map_prefs_cfg_default(&cfg);
    expect(rgba_eq(cfg.highlight_tint, map_default_highlight_tint));
    expect_eq(cfg.gpu_cache_mb, map_prefs_gpu_cache_auto_mb);
    expect_eq(cfg.autosave_sec, map_prefs_autosave_def_sec);
    expect_eq(cfg.light_quality, map_light_quality_auto);
    expect_eq(cfg.draft_mode, map_draft_auto);

    // Default saves (gpu-cache-mb auto) and reloads as 0 (auto), case-insensitively.
    locus_cleanup(strbuf_free) struct strbuf auto_saved = {0};
    expect(map_prefs_cfg_save_mem(&cfg, &auto_saved));
    expect(str_contains(strbuf_str(&auto_saved), str_lit("(gpu-cache-mb auto)")));
    struct map_prefs_cfg auto_loaded = {0};
    expect(map_prefs_cfg_load_mem(&auto_loaded, str_lit("<auto>"), strbuf_str(&auto_saved)));
    expect_eq(auto_loaded.gpu_cache_mb, map_prefs_gpu_cache_auto_mb);
    expect(map_prefs_cfg_load_mem(&auto_loaded, str_lit("<auto_ci>"),
            str_lit("(prefs (gpu-cache-mb AUTO))\n")));
    expect_eq(auto_loaded.gpu_cache_mb, map_prefs_gpu_cache_auto_mb);
    expect(map_prefs_cfg_load_mem(&auto_loaded, str_lit("<legacy>"),
            str_lit("(prefs (gpu-cache-mb 512))\n")));
    expect_eq(auto_loaded.gpu_cache_mb, 512U);
    test_stderr_clear();
    expect(!map_prefs_cfg_load_mem(&auto_loaded, str_lit("<bad_gpu>"),
            str_lit("(prefs (gpu-cache-mb bogus))\n")));
    test_stderr_clear();

    // Save/load round-trip and clamping.
    cfg.highlight_tint = make_rgba(0x12, 0x34, 0x56, 0x78);
    cfg.gpu_cache_mb = 16384; // Clamped to 8192
    cfg.autosave_sec = 300;
    cfg.light_quality = map_light_quality_medium;
    cfg.draft_mode = map_draft_on;
    locus_cleanup(strbuf_free) struct strbuf saved = {0};
    expect(map_prefs_cfg_save_mem(&cfg, &saved));
    expect(str_contains(strbuf_str(&saved), str_lit("#12345678")));
    expect(str_contains(strbuf_str(&saved), str_lit("(gpu-cache-mb 8192)")));
    expect(str_contains(strbuf_str(&saved), str_lit("(autosave-sec 300)")));
    expect(str_contains(strbuf_str(&saved), str_lit("(light-quality medium)")));
    expect(str_contains(strbuf_str(&saved), str_lit("(draft-mode on)")));
    expect(!str_contains(strbuf_str(&saved), str_lit("light-scale")));

    struct map_prefs_cfg loaded = {0};
    expect(map_prefs_cfg_load_mem(&loaded, str_lit("<mem>"), strbuf_str(&saved)));
    expect(rgba_eq(loaded.highlight_tint, cfg.highlight_tint));
    expect_eq(loaded.gpu_cache_mb, 8192U);
    expect_eq(loaded.autosave_sec, 300U);
    expect_eq(loaded.light_quality, map_light_quality_medium);
    expect_eq(loaded.draft_mode, map_draft_on);

    // Autosave off (0) and snapping of arbitrary values.
    expect(map_prefs_cfg_load_mem(&loaded, str_lit("<as_off>"),
            str_lit("(prefs (autosave-sec 0))\n")));
    expect_eq(loaded.autosave_sec, 0U);
    expect(map_prefs_cfg_load_mem(&loaded, str_lit("<as_snap>"),
            str_lit("(prefs (autosave-sec 40))\n")));
    expect_eq(loaded.autosave_sec, 30U);
    expect(map_prefs_cfg_load_mem(&loaded, str_lit("<as_max>"),
            str_lit("(prefs (autosave-sec 99999))\n")));
    expect_eq(loaded.autosave_sec, map_prefs_autosave_max_sec);

    // Missing (prefs ...) returns true with defaults; unknown fields ignored.
    expect(map_prefs_cfg_load_mem(&loaded, str_lit("<other>"),
            str_lit("(window (w 800))\n(prefs (gpu-cache-mb 16) (unknown 42))\n")));
    expect_eq(loaded.gpu_cache_mb, map_prefs_gpu_cache_min_mb);
    expect_eq(loaded.autosave_sec, map_prefs_autosave_def_sec);
    expect_eq(loaded.light_quality, map_light_quality_auto);
    expect_eq(loaded.draft_mode, map_draft_auto);
    expect(rgba_eq(loaded.highlight_tint, map_default_highlight_tint));

    // Malformed hex fails and resets to defaults.
    test_stderr_clear();
    expect(!map_prefs_cfg_load_mem(&loaded, str_lit("<bad>"),
            str_lit("(prefs (highlight-tint \"nope\"))")));
    expect(rgba_eq(loaded.highlight_tint, map_default_highlight_tint));
    test_stderr_clear();

    // File splice preserves unrelated forms.
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("locus_prefs_XXXXXX");
    require(dir.ok);
    char cfg_path[PATH_MAX];
    test_join_path(cfg_path, sizeof(cfg_path), dir.path, "locus.cfg");
    struct str path_str = make_str_cstr(cfg_path);
    struct str seed = str_lit("(window (w 1024))\n");
    expect(file_write_atomic(path_str, seed.str, seed.len, true));

    expect(map_prefs_cfg_save(&cfg, path_str));
    locus_cleanup(strbuf_free) struct strbuf disk = {0};
    expect(file_read_all(path_str, 65536, &disk));
    expect(str_contains(strbuf_str(&disk), str_lit("(window (w 1024))")));
    expect(map_prefs_cfg_load(&loaded, path_str));
    expect_eq(loaded.gpu_cache_mb, 8192U);
    expect_eq(loaded.autosave_sec, 300U);
    expect_eq(loaded.light_quality, map_light_quality_medium);
    expect_eq(loaded.draft_mode, map_draft_on);
}


// -----------------------------------------------------------------------------
// fuzz: map_wall_split_fuzz
// -----------------------------------------------------------------------------

static void t_map_wall_split_fuzz(void)
{
    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(64);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();

        locus_cleanup(ent_cleanup_map) struct map *m = map_alloc((struct map_opts) {0});
        require_not_null(m);
        map_id lyr_id = map_active_level(m)->layers.v[0].id;

        locus_cleanup(map_wall_free) struct map_wall w = map_wall_default();
        w.curve.closed = test_fuzz_bool(&fz);
        w.curve.catmull_rom = test_fuzz_chance(&fz, 1, 4);
        w.style.join = (enum path_join) test_fuzz_range(&fz, 0, path_join_round);
        w.style.light.height = test_fuzz_bool(&fz)
            ? map_wall_height_layer : map_wall_height_infinite;
        w.style.flip = test_fuzz_bool(&fz);
        w.style.end_cap.enabled = test_fuzz_bool(&fz);
        w.style.light.mode = (enum map_wall_light) test_fuzz_range(&fz, 0, map_wall_light_none);
        w.style.scale = test_fuzz_f64(&fz, 0.2, 4.0);

        if (w.style.light.height == map_wall_height_layer) {
            double h_choices[] = { 0.0, 1.5, 3.0, INFINITY };
            expect(map_layer_set_height(m, lyr_id,
                    h_choices[test_fuzz_index(&fz, array_len(h_choices))]));
        }

        size_t n_pts = test_fuzz_range(&fz, 2, 8);
        for (size_t i = 0; i < n_pts; ++i) {
            double ang = (2.0 * f64_pi * (double) i) / (double) n_pts;
            double rad = test_fuzz_f64(&fz, 2.0, 12.0);
            struct pt pt = w.curve.closed
                ? make_pt(rad * cos(ang), rad * sin(ang))
                : make_pt((double) i * 3.0 + test_fuzz_f64(&fz, -0.5, 0.5),
                          test_fuzz_f64(&fz, -3.0, 3.0));
            map_curve_push(&w.curve, pt);
        }

        size_t segs = map_curve_seg_count(&w.curve);
        if (!w.curve.catmull_rom) {
            for (size_t s = 0; s < segs; ++s) {
                uint64_t kind = test_fuzz_range(&fz, 0, 5);
                if (kind == 1) {
                    map_curve_set_bulge(&w.curve, (uint32_t) s, test_fuzz_f64(&fz, -0.6, 0.6));
                }
                else if (kind == 2) {
                    struct pt a = w.curve.pts.v[s].pos;
                    struct pt b = w.curve.pts.v[(s + 1) % w.curve.pts.len].pos;
                    w.curve.segs.v[s] = (struct map_curve_seg) {
                        .kind = map_seg_quad,
                        .c1 = pt_add(pt_mid(a, b),
                                make_pt(test_fuzz_f64(&fz, -1.5, 1.5),
                                        test_fuzz_f64(&fz, -1.5, 1.5))),
                    };
                }
                else if (kind == 3) {
                    struct pt a = w.curve.pts.v[s].pos;
                    struct pt b = w.curve.pts.v[(s + 1) % w.curve.pts.len].pos;
                    w.curve.segs.v[s] = (struct map_curve_seg) {
                        .kind = map_seg_cubic,
                        .c1 = pt_add(pt_lerp(a, b, 1.0 / 3.0),
                                make_pt(test_fuzz_f64(&fz, -1.0, 1.0),
                                        test_fuzz_f64(&fz, -1.0, 1.0))),
                        .c2 = pt_add(pt_lerp(a, b, 2.0 / 3.0),
                                make_pt(test_fuzz_f64(&fz, -1.0, 1.0),
                                        test_fuzz_f64(&fz, -1.0, 1.0))),
                    };
                }
            }
            if (test_fuzz_bool(&fz))
                map_curve_set_fillet(&w.curve, test_fuzz_index(&fz, w.curve.pts.len), 0.25);
        }

        map_id wid = map_add_wall(m, lyr_id, &w);
        require(expect_ne(wid, map_id_nil));

        size_t n_portals = test_fuzz_range(&fz, 0, 8);
        for (size_t i = 0; i < n_portals; ++i) {
            locus_cleanup(map_portal_free) struct map_portal p = map_portal_default();
            p.host.id = wid;
            p.host.seg.ix = (uint32_t) test_fuzz_index(&fz, segs);
            p.host.seg.t = test_fuzz_f64(&fz, 0.0, 1.0);
            p.scale = test_fuzz_chance(&fz, 1, 5)
                ? test_fuzz_f64(&fz, 20.0, 100.0)
                : test_fuzz_f64(&fz, 0.1, 4.0);
            p.light.state = (enum map_portal_light) test_fuzz_range(&fz, 0, map_portal_window);
            require(expect_ne(map_add_portal(m, lyr_id, &p), map_id_nil));
        }

        // Exercise vertex insert/delete remapping on hosted portals.
        struct map_wall *mw = map_wall_get(m, wid);
        if (test_fuzz_bool(&fz) && segs > 0) {
            uint32_t ins_seg = (uint32_t) test_fuzz_index(&fz, segs);
            double split_t = test_fuzz_f64(&fz, 0.1, 0.9);
            size_t ins_vert = 0;
            if (map_curve_insert_vert(&mw->curve, ins_seg, split_t, &ins_vert)) {
                for (size_t i = 0; i < map_active_level(m)->portals.len; ++i)
                    map_portal_remap_insert(&map_active_level(m)->portals.v[i], ins_seg, split_t);
            }
        }
        if (test_fuzz_bool(&fz) && mw->curve.pts.len > 3) {
            locus_cleanup(map_curve_flat_free) struct map_curve_flat old_flat = {0};
            expect(map_curve_flatten(&mw->curve, 0.02, &old_flat));
            size_t del_ix = test_fuzz_index(&fz, mw->curve.pts.len);

            locus_cleanup(arr_cleanup) pt_arr old_pts = {0};
            struct map_level *lvl = map_active_level(m);
            for (size_t i = 0; i < lvl->portals.len; ++i) {
                struct map_portal_pose pose = {0};
                expect(map_portal_pose_eval(&lvl->portals.v[i], mw, &old_flat, &pose));
                arr_push(&old_pts, pose.base_center);
            }

            if (map_curve_del_vert(&mw->curve, del_ix)) {
                locus_cleanup(map_curve_flat_free) struct map_curve_flat new_flat = {0};
                expect(map_curve_flatten(&mw->curve, 0.02, &new_flat));
                for (size_t i = 0; i < lvl->portals.len; ++i)
                    map_portal_remap_delete(&lvl->portals.v[i], &new_flat, old_pts.v[i]);
            }
        }

        expect(map_entity_sync_spatial(m, wid));
        expect(map_validate(m));

        locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};
        map_wall_portals_collect(m, wid, &anchored);

        locus_cleanup(mesh_free) struct mesh mesh = {0};
        locus_cleanup(arr_cleanup) map_wall_cap_arr caps = {0};
        locus_cleanup(map_curve_flat_free) struct map_curve_flat flat = {0};
        expect(map_wall_build_split(mw, anchored.v, anchored.len, 0.02, (struct map_wall_out) { .mesh = &mesh, .caps = &caps, .flat = &flat }));
        map_test_check_mesh_finite(test_loc_here(), &mesh);

        for (size_t i = 0; i < caps.len; ++i) {
            expect(pt_finite(caps.v[i].pos));
            expect(isfinite(caps.v[i].angle));
        }

        for (size_t i = 0; i < anchored.len; ++i) {
            struct map_portal_pose pose = {0};
            expect(map_portal_pose_eval(anchored.v[i], mw, &flat, &pose));
            expect(pt_finite(pose.center) && isfinite(pose.angle));
            expect(bbox_valid(map_portal_bounds(anchored.v[i], mw)));
        }

        locus_cleanup(arr_cleanup) map_light_wall_arr lights = {0};
        map_level_extract_lights(map_active_level(m), false, 0.02, &lights);
        for (size_t i = 0; i < lights.len; ++i) {
            expect(pt_finite(lights.v[i].a) && pt_finite(lights.v[i].b));
            expect(lights.v[i].height > 0.0f);
            expect(lights.v[i].opacity > 0.0f && lights.v[i].opacity <= 1.0f);
        }

        char err[128] = {0};
        expect_eq(test_stderr_read(err, sizeof(err)), 0U);
    }
}

static void t_map_value_eq_and_curve_bounds(void)
{
    // map_asset_ref_eq
    locus_cleanup(map_asset_ref_free) struct map_asset_ref r0 = {0};
    locus_cleanup(map_asset_ref_free) struct map_asset_ref r1 = {0};
    map_asset_ref_set(&r0, str_lit("fs:default/textures/walls/stone.png"), 512, 64);
    map_asset_ref_copy(&r1, &r0);
    expect(map_asset_ref_eq(&r0, &r1));
    r1.w = 256;
    expect(!map_asset_ref_eq(&r0, &r1));
    map_asset_ref_set(&r1, str_lit("fs:default/textures/walls/brick.png"), 512, 64);
    expect(!map_asset_ref_eq(&r0, &r1));

    // map_grid_eq
    struct map_grid g0 = map_grid_default();
    struct map_grid g1 = g0;
    expect(map_grid_eq(&g0, &g1));
    g1.snap.div = map_snap_half;
    expect(!map_grid_eq(&g0, &g1));
    g1 = g0;
    g1.cell.scale = 10.0;
    expect(!map_grid_eq(&g0, &g1));

    // map_path_style_* and map_path_eq (ignores id/layer_id/spatial_node, checks value fields).
    locus_cleanup(map_path_style_free) struct map_path_style ps0 = map_path_style_default();
    expect(map_path_style_valid(&ps0));
    expect(!map_path_style_valid(nullptr));
    map_path_style_free(nullptr);
    locus_cleanup(map_path_style_free) struct map_path_style ps1 = map_path_style_clone(&ps0);
    expect(map_path_style_eq(&ps0, &ps1));
    ps1.ends.start.style = path_end_fade;
    expect(!map_path_style_eq(&ps0, &ps1));

    locus_cleanup(map_path_free) struct map_path p0 = map_path_default();
    map_curve_push(&p0.curve, make_pt(0.0, 0.0));
    map_curve_push(&p0.curve, make_pt(4.0, 0.0));
    locus_cleanup(map_path_free) struct map_path p1 = map_path_clone(&p0);
    p1.id = make_map_id(map_kind_path, 99);
    p1.layer_id = make_map_id(map_kind_layer, 7);
    expect(map_path_eq(&p0, &p1));
    p1.style.ends.start.style = path_end_fade;
    expect(!map_path_eq(&p0, &p1));

    // map_wall_style_* and map_wall_eq (ignores id/layer_id/spatial_node, checks value fields).
    locus_cleanup(map_wall_style_free) struct map_wall_style ws0 = map_wall_style_default();
    expect(map_wall_style_valid(&ws0));
    expect(!map_wall_style_valid(nullptr));
    map_wall_style_free(nullptr);
    locus_cleanup(map_wall_style_free) struct map_wall_style ws1 = map_wall_style_clone(&ws0);
    expect(map_wall_style_eq(&ws0, &ws1));
    ws1.end_cap.enabled = false;
    expect(!map_wall_style_eq(&ws0, &ws1));

    locus_cleanup(map_wall_free) struct map_wall w0 = map_wall_default();
    map_curve_push(&w0.curve, make_pt(0.0, 0.0));
    map_curve_push(&w0.curve, make_pt(6.0, 0.0));
    locus_cleanup(map_wall_free) struct map_wall w1 = map_wall_clone(&w0);
    w1.id = make_map_id(map_kind_wall, 42);
    expect(map_wall_eq(&w0, &w1));
    w1.style.end_cap.enabled = false;
    expect(!map_wall_eq(&w0, &w1));

    // map_portal_eq checks layer_id & host anchor, ignores id/spatial_node.
    locus_cleanup(map_portal_free) struct map_portal d0 = map_portal_default();
    d0.layer_id = make_map_id(map_kind_layer, 1);
    d0.pos = make_pt(2.0, 3.0);
    locus_cleanup(map_portal_free) struct map_portal d1 = map_portal_clone(&d0);
    d1.id = make_map_id(map_kind_portal, 11);
    expect(map_portal_eq(&d0, &d1));
    d1.layer_id = make_map_id(map_kind_layer, 2);
    expect(!map_portal_eq(&d0, &d1));
    d1.layer_id = d0.layer_id;
    d1.cut.enabled = false;
    expect(!map_portal_eq(&d0, &d1));

    // map_entity_curve_bounds_ok
    locus_cleanup(ent_cleanup_map) struct map *m = map_alloc((struct map_opts) {0});
    require_not_null(m);
    map_id lyr_id = map_active_level(m)->layers.v[0].id;
    map_id pid = map_add_path(m, lyr_id, &p0);
    map_id wid = map_add_wall(m, lyr_id, &w0);
    map_id did = map_add_portal(m, lyr_id, &d0);
    require(pid && wid && did);

    expect(map_entity_curve_bounds_ok(m, pid, &p0.curve));
    expect(map_entity_curve_bounds_ok(m, wid, &w0.curve));
    expect(!map_entity_curve_bounds_ok(m, did, &p0.curve));
    expect(!map_entity_curve_bounds_ok(m, map_id_nil, &p0.curve));

    locus_cleanup(map_curve_free) struct map_curve bad = {0};
    map_curve_push(&bad, make_pt(0.0, 0.0));
    expect(!map_entity_curve_bounds_ok(m, pid, &bad));

    // Derived-width/depth underflow & overflow reject in map_{wall,portal}_valid.
    locus_cleanup(map_wall_free) struct map_wall w2 = map_wall_clone(&w0);
    w2.style.scale = DBL_TRUE_MIN;
    expect(!map_wall_valid(&w2));
    w2.style.asset.w = 512;
    w2.style.asset.h = 512;
    w2.style.scale = DBL_MAX;
    expect(!map_wall_valid(&w2));

    locus_cleanup(map_portal_free) struct map_portal d2 = map_portal_clone(&d0);
    d2.scale = DBL_TRUE_MIN;
    expect(!map_portal_valid(&d2));
    d2.scale = 2.0 * DBL_TRUE_MIN; // 0.5 * depth underflows to 0
    expect(!map_portal_valid(&d2));
    d2.cut.scale = 2.0;
    d2.scale = DBL_MAX;
    expect(!map_portal_valid(&d2));
    d2.scale = 1.5e308;
    d2.pos = make_pt(1.2e308, 0.0);
    expect(!map_portal_valid(&d2));

    // Invalid path & wall bounds return explicitly invalid bbox (not bbox_nil()).
    locus_cleanup(map_path_free) struct map_path bad_p = map_path_default();
    expect(!bbox_valid(map_path_bounds(&bad_p)));
    locus_cleanup(map_wall_free) struct map_wall bad_w = map_wall_default();
    expect(!bbox_valid(map_wall_bounds(&bad_w)));

    // map_entity_curve_bounds_ok matches map_path_bounds for round/bevel joins
    // (must NOT apply miter_limit multiplier when join != path_join_miter).
    locus_cleanup(map_path_free) struct map_path rp = map_path_default();
    rp.style.join = path_join_round;
    rp.style.scale = 1e304;
    rp.style.miter_limit = 1e6;
    map_curve_push(&rp.curve, make_pt(0.0, 0.0));
    map_curve_push(&rp.curve, make_pt(4.0, 0.0));
    expect(map_path_valid(&rp));
    expect(bbox_valid(map_path_bounds(&rp)));
    map_id rpid = map_add_path(m, lyr_id, &rp);
    require(expect_ne(rpid, map_id_nil));
    expect(map_entity_curve_bounds_ok(m, rpid, &rp.curve));
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case entities_tests[] = {
    test_case(map_path_mesh),
    test_case(map_wall_split_and_caps),
    test_case(map_wall_and_portal_lights),
    test_case(map_portal_pose_and_remap),
    test_case(map_entities_crud_and_resize),
    test_case(map_prefs_cfg),
    test_case(map_value_eq_and_curve_bounds),
    test_fuzz_case(map_wall_split_fuzz),
};
