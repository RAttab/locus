/* area_test.c
   Rémi Attab (remi.attab@gmail.com), 21 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void area_cleanup_map(struct map **m)
{
    map_free(*m);
}

static void area_cleanup_hist(struct hist_tree **h)
{
    hist_free(*h);
}

static void area_cleanup_paths(map_path_arr *arr)
{
    if (!arr) return;
    for (size_t i = 0; i < arr->len; ++i)
        map_path_free(&arr->v[i]);
    arr_free(arr);
}

static struct map_curve area_make_rect(double x0, double y0, double x1, double y1)
{
    struct map_curve c = {0};
    bool ok = map_area_shape_rect(make_pt(x0, y0), make_pt(x1, y1), &c);
    assert(ok);
    return c;
}

static struct map_area area_make_box(double x0, double y0, double x1, double y1)
{
    struct map_area a = map_area_default();
    locus_cleanup(map_curve_free) struct map_curve c = area_make_rect(x0, y0, x1, y1);
    uint32_t rid = map_area_add_ring(&a, &c);
    assert(rid != map_area_ring_nil);
    a.origin = make_pt(x0, y0);
    return a;
}

static void area_check_mesh_finite(struct test_loc loc, const struct mesh *m)
{
    test_scope_push(loc, "verts=%zu elems=%zu", m->verts.len, m->elems.len);
    expect(m->elems.len % 3 == 0);
    for (size_t i = 0; i < m->verts.len; ++i) {
        expect(isfinite(m->verts.v[i].x) && isfinite(m->verts.v[i].y));
        expect(isfinite(m->verts.v[i].u) && isfinite(m->verts.v[i].v));
    }
    for (size_t i = 0; i < m->elems.len; ++i)
        expect_lt(m->elems.v[i], (uint32_t) m->verts.len);
    test_scope_pop();
}

static double area_mesh_signed_tri_sum(const struct mesh *m)
{
    double sum = 0.0;
    for (size_t i = 0; i + 2 < m->elems.len; i += 3) {
        struct pt a = mesh_vert_pt(m->verts.v[m->elems.v[i]]);
        struct pt b = mesh_vert_pt(m->verts.v[m->elems.v[i + 1]]);
        struct pt c = mesh_vert_pt(m->verts.v[m->elems.v[i + 2]]);
        sum += 0.5 * pt_orient(a, b, c);
    }
    return sum;
}

static struct map_portal area_make_hosted_portal(
        map_id host_id, uint32_t ring_id, uint32_t seg_ix, double seg_t)
{
    struct map_portal p = map_portal_default();
    map_asset_ref_set(&p.asset, str_lit("pack://portals/door.png"), 256, 64);
    p.host.id = host_id;
    p.host.ring = ring_id;
    p.host.seg.ix = seg_ix;
    p.host.seg.t = seg_t;
    return p;
}


// -----------------------------------------------------------------------------
// lifecycle, validation, & ops
// -----------------------------------------------------------------------------

static void t_area_lifecycle_and_ops(void)
{
    locus_cleanup(map_area_free) struct map_area a = map_area_default();
    expect_eq(a.next_ring_id, 1U);
    expect(!map_area_valid(&a)); // Empty rings invalid

    locus_cleanup(map_curve_free) struct map_curve rect = area_make_rect(2.0, 3.0, 10.0, 9.0);
    uint32_t r1 = map_area_add_ring(&a, &rect);
    expect_eq(r1, 1U);
    expect_eq(a.next_ring_id, 2U);
    expect(map_area_valid(&a));
    expect_eq(map_area_ring_index(&a, r1), 0UL);
    expect_eq(map_area_ring_index(&a, 99U), SIZE_MAX);
    expect_not_null(map_area_ring_find(&a, r1));
    expect_null(map_area_ring_find_c(&a, 99U));

    struct map_area_op fop = map_area_op_default(map_area_op_floor);
    map_asset_ref_set(&fop.floor.asset, str_lit("pack://floors/stone.png"), 256, 256);
    map_asset_ref_set(&fop.floor.border.asset, str_lit("pack://paths/border.png"), 256, 128);
    expect_near(fop.floor.scale, 1.0, 0.0);
    expect(fop.floor.border.enabled);
    expect_near(fop.floor.border.scale, 1.0, 0.0);
    expect(map_area_op_valid(&fop));
    arr_push(&a.ops, fop);

    struct map_area_op wop = map_area_op_default(map_area_op_wall);
    map_asset_ref_set(&wop.wall.asset, str_lit("pack://walls/brick.png"), 256, 64);
    expect(map_area_op_valid(&wop));
    arr_push(&a.ops, wop);

    struct map_area_op pop = map_area_op_default(map_area_op_path);
    map_asset_ref_set(&pop.path.asset, str_lit("pack://paths/trim.png"), 256, 128);
    expect(map_area_op_valid(&pop));
    arr_push(&a.ops, pop);

    struct map_area_op sop = map_area_op_default(map_area_op_scatter);
    struct map_scatter_entry se = { .weight = 2.0 };
    map_asset_ref_set(&se.asset, str_lit("pack://objects/pebble.png"), 128, 128);
    arr_push(&sop.scatter.palette, se);
    sop.scatter.margin = -0.5;
    expect(map_area_op_valid(&sop));
    arr_push(&a.ops, sop);

    // Clone & Eq
    locus_cleanup(map_area_free) struct map_area b = map_area_clone(&a);
    expect(map_area_eq(&a, &b));
    expect(map_area_valid(&b));

    // Bounds padding checks across all 4 op kinds
    struct bbox ab = map_area_bounds(&a);
    expect_near(ab.x0, 2.0, 1e-9);
    expect_near(ab.y0, 3.0, 1e-9);
    expect_near(ab.x1, 10.0, 1e-9);
    expect_near(ab.y1, 9.0, 1e-9);

    struct bbox fb = map_area_op_bounds(&a, &a.ops.v[0]);
    expect_near(fb.x0, 2.0 - 0.25, 1e-9); // border 128/256 * 0.5 = 0.25
    a.ops.v[0].floor.border.enabled = false;
    struct bbox fb_nob = map_area_op_bounds(&a, &a.ops.v[0]);
    expect_near(fb_nob.x0, 2.0, 1e-9);
    a.ops.v[0].floor.border.enabled = true;

    struct bbox wb = map_area_op_bounds(&a, &a.ops.v[1]);
    expect_near(wb.x0, 2.0 - 0.125 * 4.0, 1e-9); // 0.5 * (64/256) * miter 4.0

    struct bbox sb = map_area_op_bounds(&a, &a.ops.v[3]);
    double hd = 0.5 * hypot(0.5 * 1.15, 0.5 * 1.15);
    expect(a.ops.v[3].scatter.contain);
    expect_near(sb.x0, 2.0 - fmin(hd, 0.5 * M_SQRT2), 1e-9);
    a.ops.v[3].scatter.margin = 0.0;
    struct bbox sb_flush = map_area_op_bounds(&a, &a.ops.v[3]);
    expect_near(sb_flush.x0, 2.0, 1e-9);
    a.ops.v[3].scatter.margin = -0.5;
    a.ops.v[3].scatter.contain = false;
    struct bbox sb_free = map_area_op_bounds(&a, &a.ops.v[3]);
    expect_near(sb_free.x0, 2.0 - (0.5 + hd), 1e-9);
    expect(!map_area_eq(&a, &b));
    a.ops.v[3].scatter.contain = true;
    expect(map_area_eq(&a, &b));

    // Target toggle & Pick
    expect(map_area_op_targets_ring(&a.ops.v[0], r1));
    a.ops.v[0].target.mode = map_area_target_pick;
    expect(!map_area_op_targets_ring(&a.ops.v[0], r1));
    map_area_op_toggle_target(&a.ops.v[0], r1);
    expect(map_area_op_targets_ring(&a.ops.v[0], r1));
    map_area_op_toggle_target(&a.ops.v[0], r1);
    expect(!map_area_op_targets_ring(&a.ops.v[0], r1));
    struct bbox fb_empty_pick = map_area_op_bounds(&a, &a.ops.v[0]);
    expect(bbox_eq(fb_empty_pick, fb));

    // Floor/Scatter Pick conservatively unions all rings so protruding has_error holes stay inside BVH.
    locus_cleanup(map_area_free) struct map_area h_area = area_make_box(0.0, 0.0, 10.0, 10.0);
    locus_cleanup(map_curve_free) struct map_curve protrude = area_make_rect(6.0, 2.0, 16.0, 8.0);
    (void) map_area_add_ring(&h_area, &protrude);
    struct map_area_op hfop = map_area_op_default(map_area_op_floor);
    hfop.target.mode = map_area_target_pick;
    map_area_op_toggle_target(&hfop, 1U);
    struct bbox hfb = map_area_op_bounds(&h_area, &hfop);
    expect_ge(hfb.x1, 16.0 - 1e-9);
    map_area_op_free(&hfop);

    // Overflowing pad returns an explicitly invalid bbox (not bbox_nil() which passes bbox_valid).
    locus_cleanup(map_area_free) struct map_area ovf_area = area_make_box(1e308, 0.0, 1.1e308, 1.0);
    struct map_area_op ovf = map_area_op_default(map_area_op_scatter);
    ovf.scatter.contain = false;
    ovf.scatter.margin = -1e308;
    expect(!bbox_valid(map_area_op_bounds(&ovf_area, &ovf)));
    map_area_op_free(&ovf);

    // Shift
    expect(map_area_shift(&b, 4.0, -2.0));
    expect_near(b.origin.x, 4.0, 1e-9);
    expect_near(b.origin.y, -2.0, 1e-9);
    struct bbox bb = map_area_bounds(&b);
    expect_near(bb.x0, 6.0, 1e-9);
    expect_near(bb.y0, 1.0, 1e-9);
    expect(!map_area_shift(&b, NAN, 0.0));

    // Invalid mutations
    b.ops.v[0].floor.scale = 0.0;
    expect(!map_area_valid(&b));
    b.ops.v[0].floor.scale = 1.0;
    b.ops.v[3].scatter.seed = 0;
    expect(!map_area_valid(&b));
    b.ops.v[3].scatter.seed = 1;
    b.ops.v[3].scatter.density = 32.0;
    expect(!map_area_valid(&b));
    b.ops.v[3].scatter.density = 0.5;
    b.ops.v[3].scatter.rot.min = -DBL_MAX;
    b.ops.v[3].scatter.rot.max = DBL_MAX;
    expect(!map_area_op_valid(&b.ops.v[3]));
    b.ops.v[3].scatter.rot.min = 0.0;
    b.ops.v[3].scatter.rot.max = 2.0 * M_PI;
    b.ops.v[3].scatter.scale.max = DBL_MAX;
    b.ops.v[3].scatter.palette.v[0].asset.w = 512;
    expect(!map_area_op_valid(&b.ops.v[3]));
    b.ops.v[3].scatter.palette.v[0].asset.w = 128;
    b.ops.v[3].scatter.scale.max = 1.15;
    b.ops.v[3].scatter.margin = -DBL_MAX;
    expect(map_area_op_valid(&b.ops.v[3]));
    b.ops.v[3].scatter.margin = -0.5;
    b.rings.v[0].id = 0;
    expect(!map_area_valid(&b));

    // Atomic map_area_shift on overflow failure (ring 0 untouched, bit-identical)
    locus_cleanup(map_area_free) struct map_area sh = area_make_box(0.1, 0.2, 5.3, 6.4);
    locus_cleanup(map_curve_free) struct map_curve far_r =
        area_make_rect(DBL_MAX - 1e300, 0.0, DBL_MAX, 10.0);
    expect_ne(map_area_add_ring(&sh, &far_r), map_area_ring_nil);
    struct pt orig_snap = sh.origin;
    struct pt r0_p0_snap = sh.rings.v[0].curve.pts.v[0].pos;
    expect(!map_area_shift(&sh, 1e308, 0.0));
    expect_mem_eq(&sh.origin, &orig_snap, sizeof(orig_snap));
    expect_mem_eq(&sh.rings.v[0].curve.pts.v[0].pos, &r0_p0_snap, sizeof(r0_p0_snap));
}


// -----------------------------------------------------------------------------
// shapes, geom eval, & hit testing
// -----------------------------------------------------------------------------

static void t_area_shapes_and_eval(void)
{
    // Rect (reversed corners still produce CW Y-down)
    locus_cleanup(map_curve_free) struct map_curve rect = {0};
    expect(map_area_shape_rect(make_pt(10, 8), make_pt(2, 2), &rect));
    expect(rect.closed && !rect.catmull_rom && rect.pts.len == 4);

    // Degenerate rects rejected
    expect(!map_area_shape_rect(make_pt(2, 2), make_pt(2, 8), &rect));
    expect(!map_area_shape_rect(make_pt(2, 2), make_pt(8, 2), &rect));
    expect(!map_area_shape_rect(make_pt(NAN, 2), make_pt(8, 8), &rect));

    // 4-cubic-arc Ellipse
    locus_cleanup(map_curve_free) struct map_curve ell = {0};
    expect(map_area_shape_ellipse(make_pt(0, 0), make_pt(10, 6), &ell));
    expect(ell.closed && ell.pts.len == 4);
    for (size_t i = 0; i < 4; ++i) {
        expect(ell.pts.v[i].smooth);
        expect_eq(ell.segs.v[i].kind, map_seg_cubic);
    }

    // Verify flattened ellipse matches (x-5)^2/25 + (y-3)^2/9 ~= 1
    locus_cleanup(map_curve_flat_free) struct map_curve_flat eflat = {0};
    expect(map_curve_flatten(&ell, 0.01, &eflat));
    for (size_t i = 0; i < eflat.pts.len; ++i) {
        struct pt p = eflat.pts.v[i];
        double d = ((p.x - 5.0) * (p.x - 5.0)) / 25.0 + ((p.y - 3.0) * (p.y - 3.0)) / 9.0;
        expect_near(d, 1.0, 0.01);
    }
    expect(!map_area_shape_ellipse(make_pt(5, 0), make_pt(5, 6), &ell));

    // Freehand (CCW input -> forced CW, closed + catmull_rom, collinear rejected)
    struct pt ccw_pts[8] = {
        { 0, 0 }, { 0, 5 }, { 0, 10 }, { 5, 10 },
        { 10, 10 }, { 10, 5 }, { 10, 0 }, { 5, 0 },
    };
    locus_cleanup(map_curve_free) struct map_curve fh = {0};
    expect(map_area_shape_freehand(ccw_pts, 8, 0.1, &fh));
    expect(fh.closed && fh.catmull_rom);
    expect_ge(fh.pts.len, 4UL);
    struct pt col_pts[3] = { { 0, 0 }, { 5, 0 }, { 10, 0 } };
    expect(!map_area_shape_freehand(col_pts, 3, 0.1, &fh));

    // Multi-ring hierarchy: outer (0..20) + hole (4..16) + island-in-hole (7..13)
    locus_cleanup(map_area_free) struct map_area a = area_make_box(0, 0, 20, 20);
    locus_cleanup(map_curve_free) struct map_curve hole = area_make_rect(4, 4, 16, 16);
    locus_cleanup(map_curve_free) struct map_curve isl2 = area_make_rect(7, 7, 13, 13);
    uint32_t r_hole = map_area_add_ring(&a, &hole);
    uint32_t r_isl2 = map_area_add_ring(&a, &isl2);

    locus_cleanup(map_area_geom_free) struct map_area_geom geom = {0};
    expect(map_area_eval_geom(&a, 0.02, &geom));
    expect(!geom.has_error);
    require(expect_eq(geom.rings.len, 3UL));
    expect_eq(geom.rings.v[0].depth, 0U);
    expect(!geom.rings.v[0].is_hole);
    expect_eq(geom.rings.v[0].island_id, 1U);
    expect_eq(geom.rings.v[1].depth, 1U);
    expect(geom.rings.v[1].is_hole);
    expect_eq(geom.rings.v[1].island_id, 1U);
    expect_eq(geom.rings.v[2].depth, 2U);
    expect(!geom.rings.v[2].is_hole);
    expect_eq(geom.rings.v[2].island_id, r_isl2);

    // Hit island (deepest containing island)
    uint32_t hit_isl = 0;
    expect(map_area_hit_island(&geom, make_pt(2, 2), &hit_isl));
    expect_eq(hit_isl, 1U);
    expect(!map_area_hit_island(&geom, make_pt(5, 5), &hit_isl)); // Inside hole bay
    expect(map_area_hit_island(&geom, make_pt(10, 10), &hit_isl));
    expect_eq(hit_isl, r_isl2);

    // Hit outline & op_contains
    uint32_t hit_ring = 0;
    struct map_curve_sample smp = {0};
    expect(map_area_hit_outline(&geom, make_pt(4.02, 10.0), 0.1, &hit_ring, &smp));
    expect_eq(hit_ring, r_hole);

    struct map_area_op wop = map_area_op_default(map_area_op_wall);
    map_asset_ref_set(&wop.wall.asset, str_lit("pack://w.png"), 256, 256); // Thick 1.0 -> hw 0.5
    wop.target.mode = map_area_target_pick;
    map_area_op_toggle_target(&wop, r_hole);
    expect(map_area_op_contains(&geom, &wop, make_pt(4.3, 10.0), 0.05));
    expect(!map_area_op_contains(&geom, &wop, make_pt(0.0, 10.0), 0.05));

    // Huge tol >= 1.34e154 must NOT match far finite points via INFINITY <= INFINITY.
    expect(!map_area_hit_outline(&geom, make_pt(1e200, 0.0), 1e155, &hit_ring, nullptr));
    expect(map_area_hit_outline(&geom, make_pt(0.5e155, 5.0), 1e155, &hit_ring, nullptr));
    expect(!map_area_op_contains(&geom, &wop, make_pt(1e200, 0.0), 1e155));
    expect(map_area_op_contains(&geom, &wop, make_pt(0.5e155, 5.0), 1e155));

    // Huge box where query is inside bbox (bbox_dist == 0) but far from edges (> tol):
    locus_cleanup(map_area_free) struct map_area huge_box = area_make_box(0.0, 0.0, 1e200, 1e200);
    locus_cleanup(map_area_geom_free) struct map_area_geom hgeom = {0};
    expect(map_area_eval_geom(&huge_box, 1e196, &hgeom));
    struct map_area_op w_all = map_area_op_default(map_area_op_wall);
    map_asset_ref_set(&w_all.wall.asset, str_lit("pack://w.png"), 256, 256);
    expect(!map_area_hit_outline(&hgeom, make_pt(5e199, 5e199), 1e155, &hit_ring, nullptr));
    expect(!map_area_op_contains(&hgeom, &w_all, make_pt(5e199, 5e199), 1e155));
    map_area_op_free(&w_all);
    map_area_op_free(&wop);

    // Roof poly extracts all islands + holes
    locus_cleanup(poly_free) struct poly rpoly = {0};
    expect(map_area_roof_poly(&geom, &rpoly));
    expect_eq(rpoly.rings.len, 3UL);
    expect_near(poly_area(&rpoly), 400.0 - 144.0 + 36.0, 1e-6);

    // Cross-ring intersection + bowtie self-intersection detection & poly_clean fallback
    locus_cleanup(map_area_free) struct map_area bad = area_make_box(0, 0, 10, 10);
    locus_cleanup(map_curve_free) struct map_curve cross = area_make_rect(5, 5, 15, 15);
    (void) map_area_add_ring(&bad, &cross);
    expect(map_area_eval_geom(&bad, 0.02, &geom));
    expect(geom.has_error);
    expect_gt(geom.rings.v[0].cross_hits.len, 0UL);
    expect_gt(geom.rings.v[1].cross_hits.len, 0UL);

    struct map_area_op fop = map_area_op_default(map_area_op_floor);
    locus_cleanup(mesh_free) struct mesh ffill = {0};
    expect(map_area_build_floor(&bad, &geom, &fop, 0.02, &ffill, nullptr));
    expect_near(area_mesh_signed_tri_sum(&ffill), 175.0, 1e-4);
    map_area_op_free(&fop);

    // map_area_hit_island skips invalid bowtie ring
    locus_cleanup(map_area_free) struct map_area bow = map_area_default();
    struct map_curve bow_c = { .closed = true };
    map_curve_push(&bow_c, make_pt(0, 0));
    map_curve_push(&bow_c, make_pt(10, 10));
    map_curve_push(&bow_c, make_pt(10, 0));
    map_curve_push(&bow_c, make_pt(0, 10));
    expect_ne(map_area_add_ring(&bow, &bow_c), map_area_ring_nil);
    map_curve_free(&bow_c);
    expect(map_area_eval_geom(&bow, 0.02, &geom));
    expect(geom.has_error);
    expect(!geom.meta.v[0].valid);
    expect(!map_area_hit_island(&geom, make_pt(2.0, 5.0), &hit_isl));
}


// -----------------------------------------------------------------------------
// booleans: fast-paths, pick inheritance, & portal preservation
// -----------------------------------------------------------------------------

static void t_area_booleans(void)
{
    // Base area: ellipse island 1 (0..10 x 0..10) + rect island 2 (20..30 x 0..10)
    locus_cleanup(map_area_free) struct map_area src = map_area_default();
    locus_cleanup(map_curve_free) struct map_curve ell = {0};
    expect(map_area_shape_ellipse(make_pt(0, 0), make_pt(10, 10), &ell));
    uint32_t r_ell = map_area_add_ring(&src, &ell);
    locus_cleanup(map_curve_free) struct map_curve r2c = area_make_rect(20, 0, 30, 10);
    uint32_t r_rect = map_area_add_ring(&src, &r2c);

    struct map_area_op fop = map_area_op_default(map_area_op_floor);
    fop.id = make_map_id(map_kind_area_op, 10);
    fop.target.mode = map_area_target_pick;
    map_area_op_toggle_target(&fop, r_rect); // Picks ONLY rect island 2
    arr_push(&src.ops, fop);

    struct map_area_op wop = map_area_op_default(map_area_op_wall);
    wop.id = make_map_id(map_kind_area_op, 11);
    map_asset_ref_set(&wop.wall.asset, str_lit("pack://w.png"), 256, 64);
    arr_push(&src.ops, wop);

    // Three portals on wall_op:
    // p1 on untouched ellipse r_ell; p2 on r_rect left edge (20,5) -> re-anchors when shifted by 0.1;
    // p3 on r_rect right edge (30,5) -> cut away when subtracted by (24..32)
    struct map_portal p1 = area_make_hosted_portal(wop.id, r_ell, 0, 0.5);
    p1.id = make_map_id(map_kind_portal, 20);
    struct map_portal p2 = area_make_hosted_portal(wop.id, r_rect, 3, 0.5);
    p2.id = make_map_id(map_kind_portal, 21);
    struct map_portal p3 = area_make_hosted_portal(wop.id, r_rect, 1, 0.5);
    p3.id = make_map_id(map_kind_portal, 22);
    const struct map_portal *portals[3] = { &p1, &p2, &p3 };

    // 1. Disjoint Union preserves exact cubic ellipse + ring_ids + Pick + portals
    locus_cleanup(map_curve_free) struct map_curve disj = area_make_rect(40, 0, 48, 8);
    locus_cleanup(map_area_bool_result_free) struct map_area_bool_result res = {0};
    expect(map_area_apply_bool(&src, &disj, map_area_bool_union, portals, 3, 0.02, &res));
    expect_eq(res.status, map_area_bool_ok);
    expect_eq(res.next.rings.len, 3UL);
    expect_eq(res.next.rings.v[0].id, r_ell);
    expect_eq(res.next.rings.v[0].curve.segs.v[0].kind, map_seg_cubic);
    expect_eq(res.next.rings.v[1].id, r_rect);
    expect_eq(res.next.ops.v[0].target.ring_ids.len, 1UL);
    expect_eq(res.next.ops.v[0].target.ring_ids.v[0], r_rect);
    require(expect_eq(res.portal_maps.len, 3UL));
    expect(!res.portal_maps.v[0].detached && res.portal_maps.v[0].host.ring == r_ell);
    expect(!res.portal_maps.v[1].detached && res.portal_maps.v[1].host.ring == r_rect);

    // 2. Strictly-contained Subtract hole fast-path preserves exact parametric cubic curve
    locus_cleanup(map_curve_free) struct map_curve inner_ell = {0};
    expect(map_area_shape_ellipse(make_pt(22, 2), make_pt(28, 8), &inner_ell));
    expect(map_area_apply_bool(
            &src, &inner_ell, map_area_bool_subtract, portals, 3, 0.02, &res));
    expect_eq(res.status, map_area_bool_ok);
    expect_eq(res.next.rings.len, 3UL);
    expect_eq(res.next.rings.v[0].id, r_ell);
    expect_eq(res.next.rings.v[1].id, r_rect);
    expect_eq(res.next.rings.v[2].curve.segs.v[0].kind, map_seg_cubic); // Exact cubic hole!
    locus_cleanup(map_area_geom_free) struct map_area_geom g2 = {0};
    expect(map_area_eval_geom(&res.next, 0.02, &g2));
    expect(g2.rings.v[2].is_hole);

    // 3. Overlapping Subtract on r_rect: keeps r_ell verbatim, inherits Pick to rebuilt piece,
    //    re-anchors p2 (edge at x=20 -> 20.15 within 0.25), detaches p3 (at x=30, cut away)
    locus_cleanup(map_curve_free) struct map_curve cut = area_make_rect(19, -1, 20.15, 11);
    locus_cleanup(map_curve_free) struct map_curve cut2 = area_make_rect(25, -1, 32, 11);
    locus_cleanup(map_area_bool_result_free) struct map_area_bool_result mid = {0};
    expect(map_area_apply_bool(&src, &cut, map_area_bool_subtract, portals, 3, 0.02, &mid));
    expect_eq(mid.next.rings.v[0].id, r_ell);
    expect_ne(mid.next.rings.v[1].id, r_rect);
    // Pick inherited onto rebuilt rect piece
    expect_eq(mid.next.ops.v[0].target.ring_ids.len, 1UL);
    expect_eq(mid.next.ops.v[0].target.ring_ids.v[0], mid.next.rings.v[1].id);
    // p1 untouched, p2 re-anchored near (20.15, 5), p3 still at x=30
    expect(!mid.portal_maps.v[0].detached && mid.portal_maps.v[0].host.ring == r_ell);
    expect(!mid.portal_maps.v[1].detached && mid.portal_maps.v[1].host.ring == mid.next.rings.v[1].id);

    // Apply remaps to portals, then run second cut removing x >= 25 (destroys p3's edge at x=30)
    p2.host.ring = mid.portal_maps.v[1].host.ring;
    p2.host.seg.ix = mid.portal_maps.v[1].host.seg.ix;
    p2.host.seg.t = mid.portal_maps.v[1].host.seg.t;
    expect(!mid.portal_maps.v[2].detached);
    p3.host.ring = mid.portal_maps.v[2].host.ring;
    p3.host.seg.ix = mid.portal_maps.v[2].host.seg.ix;
    p3.host.seg.t = mid.portal_maps.v[2].host.seg.t;
    expect(map_area_apply_bool(&mid.next, &cut2, map_area_bool_subtract, portals, 3, 0.02, &res));
    expect(!res.portal_maps.v[0].detached && res.portal_maps.v[0].host.ring == r_ell);
    expect(res.portal_maps.v[2].detached);
    expect_near(res.portal_maps.v[2].detach.pos.x, 30.0, 1e-6);
    expect_near(res.portal_maps.v[2].detach.pos.y, 5.0, 1e-6);

    // 4. Intersect disjoint -> map_area_bool_empty
    expect(!map_area_apply_bool(&src, &disj, map_area_bool_intersect, nullptr, 0, 0.02, &res));
    expect_eq(res.status, map_area_bool_empty);

    map_portal_free(&p1);
    map_portal_free(&p2);
    map_portal_free(&p3);
}

static void t_area_bool_regressions(void)
{
    locus_cleanup(map_area_bool_result_free) struct map_area_bool_result res = {0};

    // 1. Sub-grid Union operand inside large rect must NOT punch an accidental hole
    {
        locus_cleanup(map_area_free) struct map_area big = area_make_box(0.0, 0.0, 1e6, 1e6);
        locus_cleanup(map_curve_free) struct map_curve tiny =
            area_make_rect(5e5, 5e5, 5e5 + 1e-5, 5e5 + 1e-5);
        expect(map_area_apply_bool(&big, &tiny, map_area_bool_union, nullptr, 0, 0.02, &res));
        expect_eq(res.status, map_area_bool_ok);
        expect_eq(res.next.rings.len, 1UL);
        expect_eq(res.next.rings.v[0].id, 1U);
    }

    // 2. Self-intersecting asymmetric bowtie operand rejected as map_area_bool_invalid
    {
        locus_cleanup(map_area_free) struct map_area box = area_make_box(0, 0, 10, 10);
        locus_cleanup(map_curve_free) struct map_curve bow = { .closed = true };
        map_curve_push(&bow, make_pt(1, 1));
        map_curve_push(&bow, make_pt(9, 9));
        map_curve_push(&bow, make_pt(9, 1));
        map_curve_push(&bow, make_pt(1, 6));
        expect(!map_area_apply_bool(&box, &bow, map_area_bool_union, nullptr, 0, 0.02, &res));
        expect_eq(res.status, map_area_bool_invalid);
    }

    // 3. Subtract inside overlapping outer rings (has_error): no duplicate holes
    {
        locus_cleanup(map_area_free) struct map_area ov = area_make_box(0, 0, 10, 10);
        locus_cleanup(map_curve_free) struct map_curve r2 = area_make_rect(4, 0, 14, 10);
        expect_ne(map_area_add_ring(&ov, &r2), map_area_ring_nil);
        locus_cleanup(map_curve_free) struct map_curve sub = area_make_rect(5, 2, 9, 8);
        expect(map_area_apply_bool(&ov, &sub, map_area_bool_subtract, nullptr, 0, 0.02, &res));
        expect_eq(res.status, map_area_bool_ok);
        locus_cleanup(map_area_geom_free) struct map_area_geom g = {0};
        expect(map_area_eval_geom(&res.next, 0.02, &g));
        size_t holes = 0;
        for (size_t i = 0; i < g.rings.len; ++i) {
            if (g.rings.v[i].is_hole) holes++;
        }
        expect_eq(holes, 1UL);
    }

    // 4. next_ring_id == UINT32_MAX overflow across disjoint union, fast-path sub, and emit_poly
    {
        locus_cleanup(map_area_free) struct map_area maxid = area_make_box(0, 0, 10, 10);
        maxid.next_ring_id = UINT32_MAX;
        locus_cleanup(map_curve_free) struct map_curve disj = area_make_rect(20, 0, 30, 10);
        locus_cleanup(map_curve_free) struct map_curve inner = area_make_rect(2, 2, 8, 8);
        locus_cleanup(map_curve_free) struct map_curve notch = area_make_rect(5, -1, 12, 11);

        expect(!map_area_apply_bool(&maxid, &disj, map_area_bool_union, nullptr, 0, 0.02, &res));
        expect_eq(res.status, map_area_bool_overflow);
        expect(!map_area_apply_bool(&maxid, &inner, map_area_bool_subtract, nullptr, 0, 0.02, &res));
        expect_eq(res.status, map_area_bool_overflow);
        expect(!map_area_apply_bool(&maxid, &notch, map_area_bool_subtract, nullptr, 0, 0.02, &res));
        expect_eq(res.status, map_area_bool_overflow);
    }

    // 5. Huge wall.scale portal detach without best_d2 overflow
    {
        locus_cleanup(map_area_free) struct map_area far_a = area_make_box(0.0, 0.0, 1e150, 1e150);
        locus_cleanup(map_curve_free) struct map_curve far_r2 =
            area_make_rect(5e154, 0.0, 6e154, 1e150);
        uint32_t r2 = map_area_add_ring(&far_a, &far_r2);
        struct map_area_op wop = map_area_op_default(map_area_op_wall);
        wop.id = make_map_id(map_kind_area_op, 80);
        map_asset_ref_set(&wop.wall.asset, str_lit("pack://w.png"), 256, 256);
        wop.wall.scale = 2e154; // max_dist^2 overflows double; dist to r1 = 4e154 > max_dist
        arr_push(&far_a.ops, wop);

        struct map_portal p = area_make_hosted_portal(wop.id, r2, 1, 0.5);
        p.id = make_map_id(map_kind_portal, 81);
        const struct map_portal *ptrs[1] = { &p };

        locus_cleanup(map_curve_free) struct map_curve wipe =
            area_make_rect(4.5e154, -0.5e150, 6.5e154, 1.5e150);
        expect(map_area_apply_bool(&far_a, &wipe, map_area_bool_subtract, ptrs, 1, 1e147, &res));
        require(expect_eq(res.portal_maps.len, 1UL));
        expect(res.portal_maps.v[0].detached);
        map_portal_free(&p);
    }

    // 5b. Huge wall.scale portal re-anchor when 1.34e154 < dist <= max_dist (must NOT detach)
    {
        locus_cleanup(map_area_free) struct map_area far_a = area_make_box(0.0, 0.0, 1e150, 1e150);
        locus_cleanup(map_curve_free) struct map_curve far_r2 =
            area_make_rect(2e154, 0.0, 2e154 + 1e150, 1e150);
        uint32_t r2 = map_area_add_ring(&far_a, &far_r2);
        struct map_area_op wop = map_area_op_default(map_area_op_wall);
        wop.id = make_map_id(map_kind_area_op, 82);
        map_asset_ref_set(&wop.wall.asset, str_lit("pack://w.png"), 256, 256);
        wop.wall.scale = 3e154; // max_dist = 3e154; dist from (2e154, 0.5e150) to r1 ~= 2e154
        arr_push(&far_a.ops, wop);

        struct map_portal p = area_make_hosted_portal(wop.id, r2, 3, 0.5);
        p.id = make_map_id(map_kind_portal, 83);
        const struct map_portal *ptrs[1] = { &p };

        locus_cleanup(map_curve_free) struct map_curve wipe =
            area_make_rect(1.9e154, -0.5e150, 2.1e154, 1.5e150);
        expect(map_area_apply_bool(&far_a, &wipe, map_area_bool_subtract, ptrs, 1, 1e147, &res));
        require(expect_eq(res.portal_maps.len, 1UL));
        expect(!res.portal_maps.v[0].detached);
        expect_eq(res.portal_maps.v[0].host.ring, 1U);
        map_portal_free(&p);
    }

    // 6. Island-merging Union with Pick inherits merged ring
    {
        locus_cleanup(map_area_free) struct map_area two = area_make_box(0, 0, 10, 10);
        locus_cleanup(map_curve_free) struct map_curve r2c = area_make_rect(20, 0, 30, 10);
        uint32_t r2 = map_area_add_ring(&two, &r2c);
        (void) r2;
        struct map_area_op fop = map_area_op_default(map_area_op_floor);
        fop.target.mode = map_area_target_pick;
        map_area_op_toggle_target(&fop, 1U);
        arr_push(&two.ops, fop);

        locus_cleanup(map_curve_free) struct map_curve bridge = area_make_rect(8, 2, 22, 8);
        expect(map_area_apply_bool(&two, &bridge, map_area_bool_union, nullptr, 0, 0.02, &res));
        expect_eq(res.next.rings.len, 1UL);
        require(expect_eq(res.next.ops.v[0].target.ring_ids.len, 1UL));
        expect_eq(res.next.ops.v[0].target.ring_ids.v[0], res.next.rings.v[0].id);
    }

    // 7. Union inside hole creates depth-2 island; Subtract enclosing hole merges cleanly
    {
        locus_cleanup(map_area_free) struct map_area holed = area_make_box(0, 0, 20, 20);
        locus_cleanup(map_curve_free) struct map_curve hole = area_make_rect(4, 4, 16, 16);
        expect_ne(map_area_add_ring(&holed, &hole), map_area_ring_nil);

        locus_cleanup(map_curve_free) struct map_curve isl = area_make_rect(7, 7, 13, 13);
        expect(map_area_apply_bool(&holed, &isl, map_area_bool_union, nullptr, 0, 0.02, &res));
        locus_cleanup(map_area_geom_free) struct map_area_geom g = {0};
        expect(map_area_eval_geom(&res.next, 0.02, &g));
        require(expect_eq(g.rings.len, 3UL));
        expect_eq(g.rings.v[2].depth, 2U);
        expect(!g.rings.v[2].is_hole);

        // Subtract enclosing existing hole (7..13) with (4..16) on a box with hole (7..13)
        locus_cleanup(map_area_free) struct map_area h2 = area_make_box(0, 0, 20, 20);
        expect_ne(map_area_add_ring(&h2, &isl), map_area_ring_nil);
        expect(map_area_apply_bool(&h2, &hole, map_area_bool_subtract, nullptr, 0, 0.02, &res));
        expect(map_area_eval_geom(&res.next, 0.02, &g));
        expect_eq(g.rings.len, 2UL);
        expect(!g.rings.v[0].is_hole && g.rings.v[1].is_hole);
    }

    // 8. Intersect splitting C-shaped island + portal remap & detach
    {
        locus_cleanup(map_area_free) struct map_area c_area = area_make_box(0, 0, 10, 10);
        locus_cleanup(map_curve_free) struct map_curve notch = area_make_rect(3, 3, 12, 7);
        expect(map_area_apply_bool(&c_area, &notch, map_area_bool_subtract, nullptr, 0, 0.02, &res));
        require(expect_eq(res.next.rings.len, 1UL));
        uint32_t c_ring = res.next.rings.v[0].id;

        struct map_area_op wop = map_area_op_default(map_area_op_wall);
        wop.id = make_map_id(map_kind_area_op, 90);
        map_asset_ref_set(&wop.wall.asset, str_lit("pack://w.png"), 256, 64);
        arr_push(&res.next.ops, wop);

        // Find top edge (y ~= 0, x ~= 7) and left edge (x ~= 0, y ~= 5) seg indices
        const struct map_curve *cv = &res.next.rings.v[0].curve;
        uint32_t top_seg = UINT32_MAX, left_seg = UINT32_MAX;
        for (uint32_t s = 0; s < (uint32_t) cv->pts.len; ++s) {
            struct pt a = cv->pts.v[s].pos;
            struct pt b = cv->pts.v[(s + 1) % cv->pts.len].pos;
            if (fabs(a.y) < 1e-6 && fabs(b.y) < 1e-6) top_seg = s;
            if (fabs(a.x) < 1e-6 && fabs(b.x) < 1e-6) left_seg = s;
        }
        require(expect_ne(top_seg, UINT32_MAX));
        require(expect_ne(left_seg, UINT32_MAX));

        struct map_portal p_top = area_make_hosted_portal(wop.id, c_ring, top_seg, 0.5);
        p_top.id = make_map_id(map_kind_portal, 91);
        struct map_portal p_left = area_make_hosted_portal(wop.id, c_ring, left_seg, 0.5);
        p_left.id = make_map_id(map_kind_portal, 92);
        const struct map_portal *ptrs[2] = { &p_top, &p_left };

        locus_cleanup(map_curve_free) struct map_curve split = area_make_rect(4, 0, 10, 10);
        locus_cleanup(map_area_bool_result_free) struct map_area_bool_result split_res = {0};
        expect(map_area_apply_bool(
                &res.next, &split, map_area_bool_intersect, ptrs, 2, 0.02, &split_res));
        expect_eq(split_res.next.rings.len, 2UL);
        require(expect_eq(split_res.portal_maps.len, 2UL));
        expect(!split_res.portal_maps.v[0].detached);
        expect(split_res.portal_maps.v[1].detached);

        map_portal_free(&p_top);
        map_portal_free(&p_left);
    }

    // 9. Per-ring Pick target consistency: untouched holes preserve exact ring_id + curve,
    //    outer/hole Pick walls never cross-contaminate, and brand-new holes are only in All ops.
    {
        locus_cleanup(map_area_free) struct map_area a = area_make_box(0, 0, 20, 20);
        uint32_t r_outer = a.rings.v[0].id;
        locus_cleanup(map_curve_free) struct map_curve ell_hole = {0};
        expect(map_area_shape_ellipse(make_pt(6, 6), make_pt(12, 12), &ell_hole));
        uint32_t r_hole = map_area_add_ring(&a, &ell_hole);

        struct map_area_op w_outer = map_area_op_default(map_area_op_wall);
        w_outer.target.mode = map_area_target_pick;
        map_area_op_toggle_target(&w_outer, r_outer);
        arr_push(&a.ops, w_outer);

        struct map_area_op w_hole = map_area_op_default(map_area_op_wall);
        w_hole.target.mode = map_area_target_pick;
        map_area_op_toggle_target(&w_hole, r_hole);
        arr_push(&a.ops, w_hole);

        struct map_area_op w_all = map_area_op_default(map_area_op_wall);
        arr_push(&a.ops, w_all);

        struct map_area_op f_outer = map_area_op_default(map_area_op_floor);
        f_outer.target.mode = map_area_target_pick;
        map_area_op_toggle_target(&f_outer, r_outer);
        arr_push(&a.ops, f_outer);

        // 9a. Union alcove onto outer wall (untouched circular hole stays verbatim!)
        locus_cleanup(map_curve_free) struct map_curve alcove = area_make_rect(18, 4, 26, 14);
        locus_cleanup(map_area_bool_result_free) struct map_area_bool_result r1 = {0};
        expect(map_area_apply_bool(&a, &alcove, map_area_bool_union, nullptr, 0, 0.02, &r1));
        require(expect_eq(r1.next.rings.len, 2UL));

        const struct map_area_ring *hole_after = map_area_ring_find_c(&r1.next, r_hole);
        require_not_null(hole_after);
        expect_eq(hole_after->curve.segs.v[0].kind, map_seg_cubic); // Smooth curve preserved!

        uint32_t new_outer = (r1.next.rings.v[0].id == r_hole)
            ? r1.next.rings.v[1].id : r1.next.rings.v[0].id;
        expect_ne(new_outer, r_outer);

        // w_outer tracks ONLY new_outer; w_hole tracks ONLY r_hole; f_outer tracks ONLY new_outer.
        require(expect_eq(r1.next.ops.v[0].target.ring_ids.len, 1UL));
        expect_eq(r1.next.ops.v[0].target.ring_ids.v[0], new_outer);
        require(expect_eq(r1.next.ops.v[1].target.ring_ids.len, 1UL));
        expect_eq(r1.next.ops.v[1].target.ring_ids.v[0], r_hole);
        expect_eq(r1.next.ops.v[2].target.mode, map_area_target_all);
        require(expect_eq(r1.next.ops.v[3].target.ring_ids.len, 1UL));
        expect_eq(r1.next.ops.v[3].target.ring_ids.v[0], new_outer);

        // 9b. Subtract brand-new hole inside island -> NOT picked by w_outer or w_hole!
        locus_cleanup(map_curve_free) struct map_curve hole2 = area_make_rect(14, 14, 17, 17);
        locus_cleanup(map_area_bool_result_free) struct map_area_bool_result r2 = {0};
        expect(map_area_apply_bool(&r1.next, &hole2, map_area_bool_subtract, nullptr, 0, 0.02, &r2));
        require(expect_eq(r2.next.rings.len, 3UL));
        require(expect_eq(r2.next.ops.v[0].target.ring_ids.len, 1UL));
        expect_eq(r2.next.ops.v[0].target.ring_ids.v[0], new_outer);
        require(expect_eq(r2.next.ops.v[1].target.ring_ids.len, 1UL));
        expect_eq(r2.next.ops.v[1].target.ring_ids.v[0], r_hole);

        // 9c. Enlarge picked hole r_hole via Subtract -> outer preserved, w_hole tracks enlarged hole.
        locus_cleanup(map_curve_free) struct map_curve big_hole = area_make_rect(4, 4, 13, 13);
        locus_cleanup(map_area_bool_result_free) struct map_area_bool_result r3 = {0};
        expect(map_area_apply_bool(&r2.next, &big_hole, map_area_bool_subtract, nullptr, 0, 0.02, &r3));
        require(expect_eq(r3.next.rings.len, 3UL));
        expect_not_null(map_area_ring_find_c(&r3.next, new_outer));
        require(expect_eq(r3.next.ops.v[0].target.ring_ids.len, 1UL));
        expect_eq(r3.next.ops.v[0].target.ring_ids.v[0], new_outer);
        require(expect_eq(r3.next.ops.v[1].target.ring_ids.len, 1UL));
        uint32_t big_hole_id = r3.next.ops.v[1].target.ring_ids.v[0];
        expect_ne(big_hole_id, new_outer);
        expect_ne(big_hole_id, r_hole);

        // 9d. Union filling in the picked hole completely -> w_hole drops to 0 (never jumps to outer).
        locus_cleanup(map_curve_free) struct map_curve fill_hole = area_make_rect(3, 3, 13.5, 13.5);
        locus_cleanup(map_area_bool_result_free) struct map_area_bool_result r4 = {0};
        expect(map_area_apply_bool(&r3.next, &fill_hole, map_area_bool_union, nullptr, 0, 0.02, &r4));
        require(expect_eq(r4.next.rings.len, 2UL));
        require(expect_eq(r4.next.ops.v[0].target.ring_ids.len, 1UL));
        expect_eq(r4.next.ops.v[0].target.ring_ids.v[0], new_outer);
        expect_eq(r4.next.ops.v[1].target.ring_ids.len, 0UL);
    }

    // 10. Sub-1e-4 boolean trim must NOT silently preserve the unmodified source ring,
    //     while untouched elliptic islands/holes still preserve exact ring_id + cubic curve.
    {
        locus_cleanup(map_area_free) struct map_area box = area_make_box(0.0, 0.0, 10.0, 10.0);
        locus_cleanup(map_curve_free) struct map_curve trim =
            area_make_rect(9.99995, 0.0, 10.0, 10.0);
        expect(map_area_apply_bool(&box, &trim, map_area_bool_subtract, nullptr, 0, 0.02, &res));
        expect_eq(res.status, map_area_bool_ok);
        require(expect_eq(res.next.rings.len, 1UL));
        expect_ne(res.next.rings.v[0].id, 1U);
        struct bbox bb = map_area_bounds(&res.next);
        expect_near(bb.x1, 9.99995, 1e-6);

        // Sub-1e-4 Union enclosing box by 5e-5 also emits expanded boundary (not old box).
        locus_cleanup(map_curve_free) struct map_curve grow =
            area_make_rect(-5e-5, -5e-5, 10.00005, 10.00005);
        expect(map_area_apply_bool(&box, &grow, map_area_bool_union, nullptr, 0, 0.02, &res));
        expect_eq(res.status, map_area_bool_ok);
        require(expect_eq(res.next.rings.len, 1UL));
        expect_ne(res.next.rings.v[0].id, 1U);
        expect_near(map_area_bounds(&res.next).x1, 10.00005, 1e-6);

        // Sub-1e-4 Intersect strictly inside box by 5e-5 trims boundary (not old box).
        locus_cleanup(map_curve_free) struct map_curve shrink =
            area_make_rect(5e-5, 5e-5, 9.99995, 9.99995);
        expect(map_area_apply_bool(&box, &shrink, map_area_bool_intersect, nullptr, 0, 0.02, &res));
        expect_eq(res.status, map_area_bool_ok);
        require(expect_eq(res.next.rings.len, 1UL));
        expect_ne(res.next.rings.v[0].id, 1U);
        expect_near(map_area_bounds(&res.next).x1, 9.99995, 1e-6);

        // Intersect completely enclosing an elliptic island preserves exact ring_id + cubic curve.
        locus_cleanup(map_area_free) struct map_area ea = map_area_default();
        locus_cleanup(map_curve_free) struct map_curve ec = {0};
        expect(map_area_shape_ellipse(make_pt(2.0, 2.0), make_pt(8.0, 8.0), &ec));
        uint32_t re = map_area_add_ring(&ea, &ec);
        locus_cleanup(map_curve_free) struct map_curve outer_clip =
            area_make_rect(0.0, 0.0, 10.0, 10.0);
        expect(map_area_apply_bool(&ea, &outer_clip, map_area_bool_intersect, nullptr, 0, 0.02, &res));
        require(expect_eq(res.next.rings.len, 1UL));
        expect_eq(res.next.rings.v[0].id, re);
        expect_eq(res.next.rings.v[0].curve.segs.v[0].kind, map_seg_cubic);
    }

    // 11. Duplicate coincident source rings on has_error area preserve R1 and map R2 -> R1
    //     so Pick-mode wall & floor ops targeting R2 keep their target.
    {
        locus_cleanup(map_area_free) struct map_area dup = area_make_box(0.0, 0.0, 10.0, 10.0);
        locus_cleanup(map_curve_free) struct map_curve r2c = area_make_rect(0.0, 0.0, 10.0, 10.0);
        uint32_t r1 = dup.rings.v[0].id;
        uint32_t r2 = map_area_add_ring(&dup, &r2c);

        struct map_area_op w_r2 = map_area_op_default(map_area_op_wall);
        w_r2.target.mode = map_area_target_pick;
        map_area_op_toggle_target(&w_r2, r2);
        arr_push(&dup.ops, w_r2);

        struct map_area_op f_r2 = map_area_op_default(map_area_op_floor);
        f_r2.target.mode = map_area_target_pick;
        map_area_op_toggle_target(&f_r2, r2);
        arr_push(&dup.ops, f_r2);

        locus_cleanup(map_curve_free) struct map_curve hole = area_make_rect(3.0, 3.0, 7.0, 7.0);
        expect(map_area_apply_bool(&dup, &hole, map_area_bool_subtract, nullptr, 0, 0.02, &res));
        expect_eq(res.status, map_area_bool_ok);
        require(expect_eq(res.next.rings.len, 2UL));
        expect_not_null(map_area_ring_find_c(&res.next, r1));
        require(expect_eq(res.next.ops.v[0].target.ring_ids.len, 1UL));
        expect_eq(res.next.ops.v[0].target.ring_ids.v[0], r1);
        require(expect_eq(res.next.ops.v[1].target.ring_ids.len, 1UL));
        expect_eq(res.next.ops.v[1].target.ring_ids.v[0], r1);
    }
}


// -----------------------------------------------------------------------------
// circle brush shape & multi-ring booleans
// -----------------------------------------------------------------------------

static double area_ring_radial_span(
        const struct map_curve *c, struct pt center, double *out_area)
{
    double r_min = INFINITY;
    double r_max = 0.0;
    locus_cleanup(poly_free) struct poly p = {0};
    (void) poly_begin_ring(&p, poly_ring_auto);
    for (size_t i = 0; i < c->pts.len; ++i) {
        double d = pt_dist(c->pts.v[i].pos, center);
        if (d < r_min) r_min = d;
        if (d > r_max) r_max = d;
        poly_push(&p, c->pts.v[i].pos);
    }
    if (out_area) *out_area = poly_ring_signed_area(&p, 0);
    return r_max - r_min;
}

static void area_check_brush_geom(
        struct test_loc loc, const map_curve_arr *rings, struct map_area_geom *out_geom)
{
    test_scope_push(loc, "rings=%zu", rings->len);
    require(expect_gt(rings->len, 0UL));
    locus_cleanup(map_area_free) struct map_area a = map_area_default();
    for (size_t i = 0; i < rings->len; ++i) {
        expect(rings->v[i].closed);
        expect_ge(rings->v[i].pts.len, 3UL);
        expect(map_curve_valid(&rings->v[i]));
        expect_ne(map_area_add_ring(&a, &rings->v[i]), map_area_ring_nil);
    }
    expect(map_area_valid(&a));
    expect(map_area_eval_geom(&a, 0.02, out_geom));
    expect(!out_geom->has_error);
    test_scope_pop();
}

static void t_area_shape_brush(void)
{
    locus_cleanup(map_curve_arr_free) map_curve_arr rings = {0};
    locus_cleanup(map_area_geom_free) struct map_area_geom geom = {0};

    // 1. Single-click circle stamp (len == 1) + Catmull-Rom flag + radius/roughness clamping
    struct pt stamp_pt = make_pt(5.0, 5.0);
    expect(map_area_shape_brush(&stamp_pt, 1, (struct map_area_brush_opts) {
        .radius = 2.0,
        .roughness = 0.0,
        .rdp_tol = 0.0,
        .catmull_rom = false,
    }, &rings));
    require(expect_eq(rings.len, 1UL));
    expect(!rings.v[0].catmull_rom);
    double stamp_area = 0.0;
    double smooth_span = area_ring_radial_span(&rings.v[0], stamp_pt, &stamp_area);
    expect_near(stamp_area, M_PI * 4.0, 0.2);
    expect_lt(smooth_span, 0.02);
    area_check_brush_geom(test_loc_here(), &rings, &geom);

    expect(map_area_shape_brush(&stamp_pt, 1, (struct map_area_brush_opts) {
        .radius = 0.01, // Clamps to map_brush_min_radius (0.1)
        .roughness = -2.0, // Clamps to 0.0
        .rdp_tol = 0.0,
        .catmull_rom = true,
    }, &rings));
    require(expect_eq(rings.len, 1UL));
    expect(rings.v[0].catmull_rom);
    double min_area = 0.0;
    (void) area_ring_radial_span(&rings.v[0], stamp_pt, &min_area);
    expect_near(min_area, M_PI * map_brush_min_radius * map_brush_min_radius, 0.01);

    expect(map_area_shape_brush(&stamp_pt, 1, (struct map_area_brush_opts) {
        .radius = 50.0, // Clamps to map_brush_max_radius (16.0)
        .roughness = 0.0,
        .rdp_tol = 0.0,
    }, &rings));
    require(expect_eq(rings.len, 1UL));
    double max_area = 0.0;
    (void) area_ring_radial_span(&rings.v[0], stamp_pt, &max_area);
    expect_near(max_area, M_PI * map_brush_max_radius * map_brush_max_radius, 8.0);

    // 2. Multi-segment L-shape & dense S-curve corridor (with duplicate points)
    struct pt l_pts[5] = {
        { 0.0, 0.0 }, { 0.0, 0.0 }, { 10.0, 0.0 }, { 10.0 + 1e-12, 0.0 }, { 10.0, 10.0 },
    };
    expect(map_area_shape_brush(l_pts, 5, (struct map_area_brush_opts) {
        .radius = 1.5,
        .roughness = 0.0,
        .rdp_tol = 0.02,
        .catmull_rom = false,
    }, &rings));
    require(expect_eq(rings.len, 1UL));
    area_check_brush_geom(test_loc_here(), &rings, &geom);
    uint32_t isl = map_area_ring_nil;
    expect(map_area_hit_island(&geom, make_pt(0.0, 0.0), &isl));
    expect(map_area_hit_island(&geom, make_pt(10.0, 0.0), &isl));
    expect(map_area_hit_island(&geom, make_pt(10.0, 10.0), &isl));
    expect(!map_area_hit_island(&geom, make_pt(2.0, 8.0), &isl));

    struct pt s_pts[40];
    for (size_t i = 0; i < 40; ++i) {
        double t = (double) i / 39.0;
        s_pts[i] = make_pt(t * 20.0, 4.0 * sin(t * 2.0 * M_PI));
    }
    expect(map_area_shape_brush(s_pts, 40, (struct map_area_brush_opts) {
        .radius = 1.0,
        .roughness = 0.0,
        .rdp_tol = 0.02,
        .catmull_rom = true,
    }, &rings));
    require(expect_eq(rings.len, 1UL));
    expect(rings.v[0].catmull_rom);
    area_check_brush_geom(test_loc_here(), &rings, &geom);

    // 3. Closed loop around an unbrushed center produces 2 rings (1 outer CW + 1 hole CCW)
    struct pt loop_pts[5] = {
        { 4.0, 4.0 }, { 16.0, 4.0 }, { 16.0, 16.0 }, { 4.0, 16.0 }, { 4.0, 4.0 },
    };
    expect(map_area_shape_brush(loop_pts, 5, (struct map_area_brush_opts) {
        .radius = 1.5,
        .roughness = 0.0,
        .rdp_tol = 0.01,
    }, &rings));
    require(expect_eq(rings.len, 2UL));
    area_check_brush_geom(test_loc_here(), &rings, &geom);
    require(expect_eq(geom.rings.len, 2UL));
    size_t outer_cnt = 0, hole_cnt = 0;
    for (size_t i = 0; i < geom.rings.len; ++i) {
        if (geom.rings.v[i].is_hole) {
            hole_cnt++;
            expect_lt(geom.meta.v[i].signed_area, 0.0);
        }
        else {
            outer_cnt++;
            expect_gt(geom.meta.v[i].signed_area, 0.0);
        }
    }
    expect_eq(outer_cnt, 1UL);
    expect_eq(hole_cnt, 1UL);
    expect(!map_area_hit_island(&geom, make_pt(10.0, 10.0), &isl)); // Unbrushed hole center
    expect(map_area_hit_island(&geom, make_pt(4.0, 10.0), &isl));
    expect(map_area_hit_island(&geom, make_pt(16.0, 10.0), &isl));

    // 4. Rocky roughness (0.0 vs 0.5 vs 1.0): deterministic, zero self-intersections, larger variance
    locus_cleanup(map_curve_arr_free) map_curve_arr rough_a = {0};
    locus_cleanup(map_curve_arr_free) map_curve_arr rough_b = {0};
    locus_cleanup(map_curve_arr_free) map_curve_arr rough_hi = {0};

    expect(map_area_shape_brush(&stamp_pt, 1, (struct map_area_brush_opts) {
        .radius = 2.0, .roughness = 0.5, .rdp_tol = 0.0,
    }, &rough_a));
    expect(map_area_shape_brush(&stamp_pt, 1, (struct map_area_brush_opts) {
        .radius = 2.0, .roughness = 0.5, .rdp_tol = 0.0,
    }, &rough_b));
    require(expect_eq(rough_a.len, rough_b.len));
    for (size_t i = 0; i < rough_a.len; ++i)
        expect(map_curve_eq(&rough_a.v[i], &rough_b.v[i]));

    expect(map_area_shape_brush(&stamp_pt, 1, (struct map_area_brush_opts) {
        .radius = 2.0, .roughness = 1.0, .rdp_tol = 0.0,
    }, &rough_hi));

    double mid_span = area_ring_radial_span(&rough_a.v[0], stamp_pt, nullptr);
    double hi_span = area_ring_radial_span(&rough_hi.v[0], stamp_pt, nullptr);
    expect_gt(mid_span, smooth_span + 0.05);
    expect_gt(hi_span, mid_span);
    area_check_brush_geom(test_loc_here(), &rough_a, &geom);
    area_check_brush_geom(test_loc_here(), &rough_hi, &geom);

    // Roughness = 1.0 on closed loop with hole stays clean (!geom.has_error)
    expect(map_area_shape_brush(loop_pts, 5, (struct map_area_brush_opts) {
        .radius = 1.5, .roughness = 1.0, .rdp_tol = 0.01,
    }, &rings));
    expect_eq(rings.len, 2UL);
    area_check_brush_geom(test_loc_here(), &rings, &geom);

    // Roughness clamping: 5.0 matches 1.0
    expect(map_area_shape_brush(&stamp_pt, 1, (struct map_area_brush_opts) {
        .radius = 2.0, .roughness = 5.0, .rdp_tol = 0.0,
    }, &rough_b));
    require(expect_eq(rough_b.len, rough_hi.len));
    for (size_t i = 0; i < rough_b.len; ++i)
        expect(map_curve_eq(&rough_b.v[i], &rough_hi.v[i]));

    // 5. Invalid inputs clear pre-populated out_rings and return false
    expect(!map_area_shape_brush(loop_pts, 5, (struct map_area_brush_opts) {
        .radius = 1.0,
    }, nullptr));

    expect_gt(rings.len, 0UL);
    expect(!map_area_shape_brush(nullptr, 1, (struct map_area_brush_opts) {
        .radius = 1.0,
    }, &rings));
    expect_eq(rings.len, 0UL);

    expect(map_area_shape_brush(&stamp_pt, 1, (struct map_area_brush_opts) { .radius = 1.0 }, &rings));
    expect(!map_area_shape_brush(loop_pts, 0, (struct map_area_brush_opts) { .radius = 1.0 }, &rings));
    expect_eq(rings.len, 0UL);

    static const double bad_radii[] = { 0.0, -0.5, NAN, INFINITY, -INFINITY };
    for (size_t i = 0; i < array_len(bad_radii); ++i) {
        expect(!map_area_shape_brush(&stamp_pt, 1, (struct map_area_brush_opts) {
            .radius = bad_radii[i],
        }, &rings));
        expect_eq(rings.len, 0UL);
    }

    expect(!map_area_shape_brush(&stamp_pt, 1, (struct map_area_brush_opts) {
        .radius = 1.0, .roughness = NAN,
    }, &rings));
    expect(!map_area_shape_brush(&stamp_pt, 1, (struct map_area_brush_opts) {
        .radius = 1.0, .rdp_tol = -0.1,
    }, &rings));
    expect(!map_area_shape_brush(&stamp_pt, 1, (struct map_area_brush_opts) {
        .radius = 1.0, .rdp_tol = INFINITY,
    }, &rings));

    struct pt bad_pts[2] = { { 1.0, 2.0 }, { NAN, 3.0 } };
    expect(!map_area_shape_brush(bad_pts, 2, (struct map_area_brush_opts) {
        .radius = 1.0,
    }, &rings));
    bad_pts[1] = make_pt(2.0, INFINITY);
    expect(!map_area_shape_brush(bad_pts, 2, (struct map_area_brush_opts) {
        .radius = 1.0,
    }, &rings));
    expect_eq(rings.len, 0UL);

    // 6. Extreme span (0, 0) -> (1e20, 0) with roughness = 0.5 avoids float-cast-overflow UB.
    struct pt huge_pts[2] = { { 0.0, 0.0 }, { 1e20, 0.0 } };
    if (map_area_shape_brush(huge_pts, 2, (struct map_area_brush_opts) {
        .radius = 1.0, .roughness = 0.5, .rdp_tol = 0.02,
    }, &rings)) {
        area_check_brush_geom(test_loc_here(), &rings, &geom);
    }
    else {
        expect_eq(rings.len, 0UL);
    }

    // 7. Tight loop with large rdp_tol = 0.5 stays clean (!geom.has_error).
    struct pt tight_pts[5] = {
        { 0.0, 0.0 }, { 3.0, 0.0 }, { 3.0, 3.0 }, { 0.0, 3.0 }, { 0.0, 0.0 },
    };
    for (int cm = 0; cm <= 1; ++cm) {
        if (map_area_shape_brush(tight_pts, 5, (struct map_area_brush_opts) {
            .radius = 0.8, .roughness = 0.5, .rdp_tol = 0.5, .catmull_rom = (cm != 0),
        }, &rings)) {
            area_check_brush_geom(test_loc_here(), &rings, &geom);
        }
    }

    // 8. AFL reproducer: high-roughness pinch-off sliver must be filtered so
    //    emitted rings never kiss at a shared vertex (!geom.has_error).
    struct pt afl_pinch[5] = {
        { 6.5842288120480763, -7.778881050304725 },
        { 8.4861605763503771, -5.8769202659908579 },
        { 3.4861605764228525, -10.876915504452398 },
        { -0.92560412741452502, -15.876915485898611 },
        { 1.0945654855370517, -10.877059112219083 },
    };
    require(map_area_shape_brush(afl_pinch, 5, (struct map_area_brush_opts) {
        .radius = 2.1357001028506102,
        .roughness = 0.91764705899116339,
        .rdp_tol = 0.00079588762157757446,
        .catmull_rom = false,
    }, &rings));
    area_check_brush_geom(test_loc_here(), &rings, &geom);
}

static void t_area_bool_multi_ring(void)
{
    // Build a brushed donut operand (outer ~[2..18]^2 \ hole ~[6..14]^2)
    struct pt loop_pts[5] = {
        { 4.0, 4.0 }, { 16.0, 4.0 }, { 16.0, 16.0 }, { 4.0, 16.0 }, { 4.0, 4.0 },
    };
    locus_cleanup(map_curve_arr_free) map_curve_arr donut = {0};
    require(map_area_shape_brush(loop_pts, 5, (struct map_area_brush_opts) {
        .radius = 1.5, .roughness = 0.0, .rdp_tol = 0.01,
    }, &donut));
    require(expect_eq(donut.len, 2UL));

    locus_cleanup(map_area_bool_result_free) struct map_area_bool_result res = {0};
    locus_cleanup(map_area_geom_free) struct map_area_geom geom = {0};
    uint32_t hit = map_area_ring_nil;

    // 1. New area directly from brushed donut
    {
        locus_cleanup(map_area_free) struct map_area fresh = map_area_default();
        for (size_t i = 0; i < donut.len; ++i)
            expect_ne(map_area_add_ring(&fresh, &donut.v[i]), map_area_ring_nil);
        expect(map_area_valid(&fresh));
        expect(map_area_eval_geom(&fresh, 0.02, &geom));
        expect(!geom.has_error);
        expect_eq(geom.rings.len, 2UL);
    }

    // 2. Pillar [8..12]^2 strictly inside donut hole with Pick floor + wall + portal:
    //    Union & Subtract both preserve pillar + portal + Pick verbatim!
    {
        locus_cleanup(map_area_free) struct map_area pillar = area_make_box(8.0, 8.0, 12.0, 12.0);
        uint32_t r_pil = pillar.rings.v[0].id;

        struct map_area_op fop = map_area_op_default(map_area_op_floor);
        fop.target.mode = map_area_target_pick;
        map_area_op_toggle_target(&fop, r_pil);
        arr_push(&pillar.ops, fop);

        struct map_area_op wop = map_area_op_default(map_area_op_wall);
        wop.id = make_map_id(map_kind_area_op, 120);
        map_asset_ref_set(&wop.wall.asset, str_lit("pack://w.png"), 256, 64);
        arr_push(&pillar.ops, wop);

        struct map_portal p = area_make_hosted_portal(wop.id, r_pil, 0, 0.5);
        p.id = make_map_id(map_kind_portal, 121);
        const struct map_portal *ptrs[1] = { &p };

        // 2a. Union donut around pillar -> 3 rings (pillar depth-2 island + donut outer + donut hole)
        expect(map_area_apply_bool_curves(
                &pillar, donut.v, donut.len, map_area_bool_union, ptrs, 1, 0.02, &res));
        expect_eq(res.status, map_area_bool_ok);
        expect_eq(res.next.rings.len, 3UL);
        expect_not_null(map_area_ring_find_c(&res.next, r_pil));
        require(expect_eq(res.next.ops.v[0].target.ring_ids.len, 1UL));
        expect_eq(res.next.ops.v[0].target.ring_ids.v[0], r_pil);
        require(expect_eq(res.portal_maps.len, 1UL));
        expect(!res.portal_maps.v[0].detached);
        expect_eq(res.portal_maps.v[0].host.ring, r_pil);
        expect(map_area_eval_geom(&res.next, 0.02, &geom));
        expect(!geom.has_error);
        expect(map_area_hit_island(&geom, make_pt(10.0, 10.0), &hit)); // Pillar
        expect(!map_area_hit_island(&geom, make_pt(7.0, 10.0), &hit)); // Donut hole gap
        expect(map_area_hit_island(&geom, make_pt(4.0, 10.0), &hit));  // Donut solid ring

        // 2b. Subtract donut around pillar -> pillar survives untouched
        expect(map_area_apply_bool_curves(
                &pillar, donut.v, donut.len, map_area_bool_subtract, ptrs, 1, 0.02, &res));
        expect_eq(res.status, map_area_bool_ok);
        require(expect_eq(res.next.rings.len, 1UL));
        expect_eq(res.next.rings.v[0].id, r_pil);
        require(expect_eq(res.portal_maps.len, 1UL));
        expect(!res.portal_maps.v[0].detached);
        expect_eq(res.portal_maps.v[0].host.ring, r_pil);

        // 2c. Intersect donut with pillar inside hole -> map_area_bool_empty
        expect(!map_area_apply_bool_curves(
                &pillar, donut.v, donut.len, map_area_bool_intersect, ptrs, 1, 0.02, &res));
        expect_eq(res.status, map_area_bool_empty);

        map_portal_free(&p);
    }

    // 3. Punching a donut-shaped cavern inside a larger area [0..20]^2 via Subtract:
    //    Outer [0..20]^2 + portal preserved verbatim; donut hole + inner island created;
    //    Pick floor inherits onto surviving inner island while Pick wall stays on outer.
    {
        locus_cleanup(map_area_free) struct map_area hall = area_make_box(0.0, 0.0, 20.0, 20.0);
        uint32_t r_hall = hall.rings.v[0].id;

        struct map_area_op fop = map_area_op_default(map_area_op_floor);
        fop.target.mode = map_area_target_pick;
        map_area_op_toggle_target(&fop, r_hall);
        arr_push(&hall.ops, fop);

        struct map_area_op wop = map_area_op_default(map_area_op_wall);
        wop.id = make_map_id(map_kind_area_op, 130);
        wop.target.mode = map_area_target_pick;
        map_area_op_toggle_target(&wop, r_hall);
        map_asset_ref_set(&wop.wall.asset, str_lit("pack://w.png"), 256, 64);
        arr_push(&hall.ops, wop);

        struct map_portal p = area_make_hosted_portal(wop.id, r_hall, 0, 0.5);
        p.id = make_map_id(map_kind_portal, 131);
        const struct map_portal *ptrs[1] = { &p };

        expect(map_area_apply_bool_curves(
                &hall, donut.v, donut.len, map_area_bool_subtract, ptrs, 1, 0.02, &res));
        expect_eq(res.status, map_area_bool_ok);
        require(expect_eq(res.next.rings.len, 3UL));
        expect_not_null(map_area_ring_find_c(&res.next, r_hall));
        expect(map_area_eval_geom(&res.next, 0.02, &geom));
        expect(!geom.has_error);
        expect(map_area_hit_island(&geom, make_pt(1.0, 1.0), &hit));
        expect_eq(hit, r_hall);
        expect(!map_area_hit_island(&geom, make_pt(4.0, 10.0), &hit));  // Carved donut channel
        expect(map_area_hit_island(&geom, make_pt(10.0, 10.0), &hit)); // Island in donut center
        expect_ne(hit, r_hall);

        // Pick floor targets both r_hall and center island; Pick wall stays only on r_hall
        expect_eq(res.next.ops.v[0].target.ring_ids.len, 2UL);
        require(expect_eq(res.next.ops.v[1].target.ring_ids.len, 1UL));
        expect_eq(res.next.ops.v[1].target.ring_ids.v[0], r_hall);
        expect(!res.portal_maps.v[0].detached);
        expect_eq(res.portal_maps.v[0].host.ring, r_hall);

        // Intersect [0..20]^2 with donut -> produces the 2-ring donut
        expect(map_area_apply_bool_curves(
                &hall, donut.v, donut.len, map_area_bool_intersect, nullptr, 0, 0.02, &res));
        expect_eq(res.status, map_area_bool_ok);
        require(expect_eq(res.next.rings.len, 2UL));
        expect(map_area_eval_geom(&res.next, 0.02, &geom));
        expect(!geom.has_error);
        expect(!map_area_hit_island(&geom, make_pt(1.0, 1.0), &hit));
        expect(map_area_hit_island(&geom, make_pt(4.0, 10.0), &hit));
        expect(!map_area_hit_island(&geom, make_pt(10.0, 10.0), &hit));

        map_portal_free(&p);
    }

    // 4. Overlapping multi-curve operands cleaned via poly_clean() + invalid operand rejection
    {
        locus_cleanup(map_area_free) struct map_area base = area_make_box(0.0, 0.0, 4.0, 4.0);
        struct map_curve ov[2] = {
            area_make_rect(2.0, 0.0, 8.0, 4.0),
            area_make_rect(6.0, 0.0, 12.0, 4.0),
        };
        expect(map_area_apply_bool_curves(
                &base, ov, 2, map_area_bool_union, nullptr, 0, 0.02, &res));
        expect_eq(res.status, map_area_bool_ok);
        expect_eq(res.next.rings.len, 1UL);
        struct bbox bb = map_area_bounds(&res.next);
        expect_near(bb.x0, 0.0, 1e-6);
        expect_near(bb.x1, 12.0, 1e-6);

        // Invalid calls rejected cleanly
        expect(!map_area_apply_bool_curves(
                &base, nullptr, 0, map_area_bool_union, nullptr, 0, 0.02, &res));
        expect_eq(res.status, map_area_bool_invalid);
        expect(!map_area_apply_bool_curves(
                &base, ov, 0, map_area_bool_union, nullptr, 0, 0.02, &res));
        expect_eq(res.status, map_area_bool_invalid);

        ov[1].closed = false;
        expect(!map_area_apply_bool_curves(
                &base, ov, 2, map_area_bool_union, nullptr, 0, 0.02, &res));
        expect_eq(res.status, map_area_bool_invalid);

        map_curve_free(&ov[0]);
        map_curve_free(&ov[1]);
    }

    // 5. 2-ring union (disjoint rect inside donut hole + rect touching outer edge)
    //    must NOT falsely inherit Pick-mode floor onto the hole island.
    {
        locus_cleanup(map_area_free) struct map_area dn = map_area_default();
        for (size_t i = 0; i < donut.len; ++i)
            expect_ne(map_area_add_ring(&dn, &donut.v[i]), map_area_ring_nil);
        expect(map_area_eval_geom(&dn, 0.02, &geom));
        uint32_t r_outer = geom.rings.v[0].is_hole ? dn.rings.v[1].id : dn.rings.v[0].id;

        struct map_area_op fop = map_area_op_default(map_area_op_floor);
        fop.target.mode = map_area_target_pick;
        map_area_op_toggle_target(&fop, r_outer);
        arr_push(&dn.ops, fop);

        struct map_curve ops2[2] = {
            area_make_rect(8.0, 8.0, 12.0, 12.0),
            area_make_rect(16.0, 4.0, 22.0, 14.0),
        };
        expect(map_area_apply_bool_curves(
                &dn, ops2, 2, map_area_bool_union, nullptr, 0, 0.02, &res));
        expect_eq(res.status, map_area_bool_ok);
        expect(map_area_eval_geom(&res.next, 0.02, &geom));
        expect(!geom.has_error);

        uint32_t hole_isl = map_area_ring_nil;
        uint32_t outer_isl = map_area_ring_nil;
        expect(map_area_hit_island(&geom, make_pt(10.0, 10.0), &hole_isl));
        expect(map_area_hit_island(&geom, make_pt(20.0, 9.0), &outer_isl));
        expect_ne(hole_isl, outer_isl);
        expect(map_area_op_targets_ring(&res.next.ops.v[0], outer_isl));
        expect(!map_area_op_targets_ring(&res.next.ops.v[0], hole_isl));

        map_curve_free(&ops2[0]);
        map_curve_free(&ops2[1]);
    }

    // 6. Intersecting an off-center hole region inside a multi-ring area preserves
    //    Pick-mode floor lineage even when comp_int lies outside the output ring.
    {
        locus_cleanup(map_area_free) struct map_area src_h = area_make_box(0.0, 0.0, 20.0, 20.0);
        locus_cleanup(map_curve_free) struct map_curve h_ring = area_make_rect(12.0, 12.0, 18.0, 18.0);
        expect_ne(map_area_add_ring(&src_h, &h_ring), map_area_ring_nil);
        uint32_t r_outer = src_h.rings.v[0].id;

        struct map_area_op fop = map_area_op_default(map_area_op_floor);
        fop.target.mode = map_area_target_pick;
        map_area_op_toggle_target(&fop, r_outer);
        arr_push(&src_h.ops, fop);

        locus_cleanup(map_curve_free) struct map_curve b_op = area_make_rect(11.0, 11.0, 19.0, 19.0);
        expect(map_area_apply_bool_curves(
                &src_h, &b_op, 1, map_area_bool_intersect, nullptr, 0, 0.02, &res));
        expect_eq(res.status, map_area_bool_ok);
        expect(map_area_eval_geom(&res.next, 0.02, &geom));
        expect(!geom.has_error);

        uint32_t isl = map_area_ring_nil;
        expect(map_area_hit_island(&geom, make_pt(11.5, 15.0), &isl));
        expect(map_area_op_targets_ring(&res.next.ops.v[0], isl));
    }
}


// -----------------------------------------------------------------------------
// extruders & bake
// -----------------------------------------------------------------------------

static void t_area_extruders_and_bake(void)
{
    locus_cleanup(map_area_free) struct map_area a = area_make_box(2, 4, 12, 14);
    locus_cleanup(map_curve_free) struct map_curve hole = area_make_rect(5, 7, 9, 11);
    uint32_t r_hole = map_area_add_ring(&a, &hole);
    a.origin = make_pt(2, 4);

    locus_cleanup(map_area_geom_free) struct map_area_geom geom = {0};
    expect(map_area_eval_geom(&a, 0.02, &geom));

    // Floor + rotated origin-anchored UVs + linked border ribbon on outer & hole
    struct map_area_op fop = map_area_op_default(map_area_op_floor);
    map_asset_ref_set(&fop.floor.asset, str_lit("pack://floors/tile.png"), 256, 256);
    fop.floor.rotation = M_PI * 0.5;
    map_asset_ref_set(&fop.floor.border.asset, str_lit("pack://paths/trim.png"), 256, 128);
    fop.floor.border.enabled = true;

    locus_cleanup(mesh_free) struct mesh fill = {0};
    locus_cleanup(mesh_free) struct mesh border = {0};
    expect(map_area_build_floor(&a, &geom, &fop, 0.02, &fill, &border));
    area_check_mesh_finite(test_loc_here(), &fill);
    area_check_mesh_finite(test_loc_here(), &border);
    expect_near(area_mesh_signed_tri_sum(&fill), 100.0 - 16.0, 1e-4);
    expect_gt(border.elems.len, 0UL);
    expect(border.edge_aa);

    // Check origin vertex (2, 4) has UV (0, 0) regardless of rotation
    bool saw_origin_uv = false;
    for (size_t i = 0; i < fill.verts.len; ++i) {
        if (pt_dist(mesh_vert_pt(fill.verts.v[i]), a.origin) < 1e-9) {
            expect_near(fill.verts.v[i].u, 0.0f, 1e-6f);
            expect_near(fill.verts.v[i].v, 0.0f, 1e-6f);
            saw_origin_uv = true;
        }
    }
    expect(saw_origin_uv);

    // Border flip mirrors V -> 1 - V
    fop.floor.border.flip = true;
    locus_cleanup(mesh_free) struct mesh border_flip = {0};
    expect(map_area_build_floor(&a, &geom, &fop, 0.02, &fill, &border_flip));
    require(expect_eq(border_flip.verts.len, border.verts.len));
    for (size_t i = 0; i < border.verts.len; ++i)
        expect_near(border_flip.verts.v[i].v, 1.0f - border.verts.v[i].v, 1e-6f);
    map_area_op_free(&fop);

    // Wall split + portal cutouts + jamb caps + light extraction
    struct map_area_op wop = map_area_op_default(map_area_op_wall);
    wop.id = make_map_id(map_kind_area_op, 50);
    map_asset_ref_set(&wop.wall.asset, str_lit("pack://walls/stone.png"), 256, 64);
    struct map_portal p = area_make_hosted_portal(wop.id, 1, 0, 0.5);
    p.id = make_map_id(map_kind_portal, 51);
    p.light.state = map_portal_window;
    const struct map_portal *ptrs[1] = { &p };

    locus_cleanup(mesh_free) struct mesh wmesh = {0};
    locus_cleanup(arr_cleanup) map_wall_cap_arr wcaps = {0};
    expect(map_area_build_wall(&a, &geom, &wop, ptrs, 1, 0.02, &wmesh, &wcaps));
    area_check_mesh_finite(test_loc_here(), &wmesh);
    expect_gt(wmesh.elems.len, 0UL);
    expect_eq(wcaps.len, 2UL); // Open cut on ring 1 -> 2 jamb caps; ring 2 closed loop -> 0 caps

    locus_cleanup(arr_cleanup) map_light_wall_arr lights = {0};
    map_area_wall_extract_lights(&a, &wop, 2.0, ptrs, 1, 0.02, &lights);
    expect_gt(lights.len, 0UL);

    // Bake wall + portal remap
    locus_cleanup(map_area_bake_wall_result_free) struct map_area_bake_wall_result wbake = {0};
    expect(map_area_bake_wall(&a, &wop, ptrs, 1, &wbake));
    expect_eq(wbake.walls.len, 2UL);
    require(expect_eq(wbake.portals.len, 1UL));
    expect_eq(wbake.portals.v[0].portal_id, p.id);
    expect_eq(wbake.portals.v[0].wall_ix, 0U);
    expect_eq(wbake.portals.v[0].seg.ix, 0U);
    expect_near(wbake.portals.v[0].seg.t, 0.5, 0.0);
    map_area_op_free(&wop);
    map_portal_free(&p);

    // Path extrude & bake (Pick only r_hole)
    struct map_area_op pop = map_area_op_default(map_area_op_path);
    pop.target.mode = map_area_target_pick;
    map_area_op_toggle_target(&pop, r_hole);
    map_asset_ref_set(&pop.path.asset, str_lit("pack://paths/trim.png"), 256, 64);

    locus_cleanup(mesh_free) struct mesh pmesh = {0};
    expect(map_area_build_path(&a, &geom, &pop, 0.02, &pmesh));
    area_check_mesh_finite(test_loc_here(), &pmesh);
    expect_gt(pmesh.elems.len, 0UL);

    locus_cleanup(area_cleanup_paths) map_path_arr pbake = {0};
    expect(map_area_bake_path(&a, &pop, &pbake));
    expect_eq(pbake.len, 1UL);
    expect_eq(pbake.v[0].curve.pts.len, 4UL);
    map_area_op_free(&pop);

    // Degenerate 3-collinear-point floor ring skips border extrusion cleanly
    {
        locus_cleanup(map_area_free) struct map_area degen = map_area_default();
        locus_cleanup(map_curve_free) struct map_curve col = { .closed = true };
        map_curve_push(&col, make_pt(0.0, 0.0));
        map_curve_push(&col, make_pt(5.0, 0.0));
        map_curve_push(&col, make_pt(10.0, 0.0));
        expect_ne(map_area_add_ring(&degen, &col), map_area_ring_nil);

        locus_cleanup(map_area_geom_free) struct map_area_geom dgeom = {0};
        expect(map_area_eval_geom(&degen, 0.02, &dgeom));

        struct map_area_op dfop = map_area_op_default(map_area_op_floor);
        map_asset_ref_set(&dfop.floor.asset, str_lit("pack://floors/tile.png"), 256, 256);
        map_asset_ref_set(&dfop.floor.border.asset, str_lit("pack://paths/trim.png"), 256, 128);
        dfop.floor.border.enabled = true;

        expect(map_area_build_floor(&degen, &dgeom, &dfop, 0.02, &fill, &border));
        expect_eq(fill.elems.len, 0UL);
        expect_eq(border.elems.len, 0UL);
        map_area_op_free(&dfop);
    }
}


// -----------------------------------------------------------------------------
// scatter
// -----------------------------------------------------------------------------

static void t_area_scatter(void)
{
    locus_cleanup(map_area_free) struct map_area a = area_make_box(0, 0, 12, 12);
    locus_cleanup(map_area_geom_free) struct map_area_geom geom = {0};
    expect(map_area_eval_geom(&a, 0.02, &geom));

    struct map_area_op sop = map_area_op_default(map_area_op_scatter);
    struct map_scatter_entry e0 = { .weight = 9.0 };
    struct map_scatter_entry e1 = { .weight = 1.0 };
    struct map_scatter_entry e2 = { .weight = 0.0 };
    map_asset_ref_set(&e0.asset, str_lit("pack://obj/a.png"), 128, 128);
    map_asset_ref_set(&e1.asset, str_lit("pack://obj/b.png"), 128, 128);
    map_asset_ref_set(&e2.asset, str_lit("pack://obj/c.png"), 128, 128);
    arr_push(&sop.scatter.palette, e0);
    arr_push(&sop.scatter.palette, e1);
    arr_push(&sop.scatter.palette, e2);
    sop.scatter.density = 2.0;
    sop.scatter.flip.h = true;
    sop.scatter.flip.v = true;

    locus_cleanup(arr_cleanup) map_area_scatter_item_arr items1 = {0};
    locus_cleanup(arr_cleanup) map_area_scatter_item_arr items2 = {0};
    expect(map_area_build_scatter(&a, &geom, &sop, &items1));
    expect(map_area_build_scatter(&a, &geom, &sop, &items2));
    require(expect_gt(items1.len, 20UL));
    expect_eq(items1.len, items2.len);

    // Determinism + weighted palette check (zero-weight entry 2 never picked)
    size_t c0 = 0, c1 = 0;
    for (size_t i = 0; i < items1.len; ++i) {
        expect(pt_eq(items1.v[i].pos, items2.v[i].pos));
        expect_eq(items1.v[i].asset_ix, items2.v[i].asset_ix);
        expect_ne(items1.v[i].asset_ix, 2U);
        if (items1.v[i].asset_ix == 0) c0++;
        else c1++;
    }
    expect_gt(c0, c1);

    // Origin-shift invariance: moving Area by (dx, dy) shifts every item identically
    locus_cleanup(map_area_free) struct map_area shifted = map_area_clone(&a);
    expect(map_area_shift(&shifted, 13.5, -7.25));
    locus_cleanup(map_area_geom_free) struct map_area_geom sgeom = {0};
    expect(map_area_eval_geom(&shifted, 0.02, &sgeom));
    locus_cleanup(arr_cleanup) map_area_scatter_item_arr sitems = {0};
    expect(map_area_build_scatter(&shifted, &sgeom, &sop, &sitems));
    require(expect_eq(sitems.len, items1.len));
    for (size_t i = 0; i < items1.len; ++i) {
        expect_near(sitems.v[i].pos.x, items1.v[i].pos.x + 13.5, 1e-9);
        expect_near(sitems.v[i].pos.y, items1.v[i].pos.y - 7.25, 1e-9);
        expect_eq(sitems.v[i].asset_ix, items1.v[i].asset_ix);
        expect_near(sitems.v[i].angle, items1.v[i].angle, 1e-12);
    }

    // Wall-reshape stability: expanding right & bottom keeps deep interior items locked
    locus_cleanup(map_area_free) struct map_area grown = area_make_box(0, 0, 20, 20);
    locus_cleanup(map_area_geom_free) struct map_area_geom ggeom = {0};
    expect(map_area_eval_geom(&grown, 0.02, &ggeom));
    locus_cleanup(arr_cleanup) map_area_scatter_item_arr gitems = {0};
    expect(map_area_build_scatter(&grown, &ggeom, &sop, &gitems));
    for (size_t i = 0; i < items1.len; ++i) {
        struct pt p = items1.v[i].pos;
        if (p.x >= 2.0 && p.x <= 10.0 && p.y >= 2.0 && p.y <= 10.0) {
            bool found = false;
            for (size_t j = 0; j < gitems.len; ++j) {
                if (pt_dist(gitems.v[j].pos, p) < 1e-12) { found = true; break; }
            }
            expect(found);
        }
    }

    // Positive inset margin keeps all items >= margin inside (center-based mode)
    sop.scatter.contain = false;
    sop.scatter.margin = 2.0;
    expect(map_area_build_scatter(&a, &geom, &sop, &items1));
    expect_gt(items1.len, 0UL);
    for (size_t i = 0; i < items1.len; ++i) {
        struct pt p = items1.v[i].pos;
        expect_ge(p.x, 2.0 - 1e-9);
        expect_le(p.x, 10.0 + 1e-9);
        expect_ge(p.y, 2.0 - 1e-9);
        expect_le(p.y, 10.0 + 1e-9);
    }

    // Negative overhang margin produces items outside [0..12]^2 within margin
    sop.scatter.margin = -2.0;
    expect(map_area_build_scatter(&a, &geom, &sop, &items1));
    bool saw_outside = false;
    for (size_t i = 0; i < items1.len; ++i) {
        struct pt p = items1.v[i].pos;
        expect_ge(p.x, -2.0 - 1e-9);
        expect_le(p.x, 14.0 + 1e-9);
        if (p.x < 0.0 || p.x > 12.0 || p.y < 0.0 || p.y > 12.0) saw_outside = true;
    }
    expect(saw_outside);

    // Huge area + max density safety cap
    locus_cleanup(map_area_free) struct map_area huge = area_make_box(0, 0, 1000, 1000);
    locus_cleanup(map_area_geom_free) struct map_area_geom hgeom = {0};
    expect(map_area_eval_geom(&huge, 0.02, &hgeom));
    sop.scatter.margin = 0.0;
    sop.scatter.density = map_area_scatter_max_density;
    expect(map_area_build_scatter(&huge, &hgeom, &sop, &items1));
    expect_le(items1.len, map_area_scatter_max_items);

    // Extreme margin = -DBL_MAX returns cleanly with 0 items (no UB)
    sop.scatter.margin = -DBL_MAX;
    expect(map_area_build_scatter(&a, &geom, &sop, &items1));
    expect_eq(items1.len, 0UL);
    sop.scatter.margin = 0.0;

    // Large area->origin = (-1e20, 0) returns cleanly without float-cast-overflow UB
    locus_cleanup(map_area_free) struct map_area big_orig = area_make_box(0, 0, 12, 12);
    big_orig.origin = make_pt(-1e20, 0.0);
    expect(map_area_build_scatter(&big_orig, &geom, &sop, &items1));
    expect_eq(items1.len, 0UL);

    // Wide span (0..1e100) stays within caps & finite
    locus_cleanup(map_area_free) struct map_area wide = area_make_box(0.0, 0.0, 1e100, 1e100);
    locus_cleanup(map_area_geom_free) struct map_area_geom wgeom = {0};
    expect(map_area_eval_geom(&wide, 1e96, &wgeom));
    expect(map_area_build_scatter(&wide, &wgeom, &sop, &items1));
    expect_le(items1.len, map_area_scatter_max_items);
    for (size_t i = 0; i < items1.len; ++i) {
        expect(pt_finite(items1.v[i].pos));
        expect(isfinite(items1.v[i].angle) && isfinite(items1.v[i].scale));
    }

    // Thin strip 1e5 x 1 spans full X extent without cutting off partway through row 0
    locus_cleanup(map_area_free) struct map_area strip = area_make_box(0.0, 0.0, 1e5, 1.0);
    locus_cleanup(map_area_geom_free) struct map_area_geom stgeom = {0};
    expect(map_area_eval_geom(&strip, 0.02, &stgeom));
    sop.scatter.density = 1.0;
    expect(map_area_build_scatter(&strip, &stgeom, &sop, &items1));
    expect_gt(items1.len, 10UL);
    double max_x = 0.0;
    for (size_t i = 0; i < items1.len; ++i) {
        if (items1.v[i].pos.x > max_x) max_x = items1.v[i].pos.x;
    }
    expect_gt(max_x, 8e4);

    // Holes with 0, positive, and negative margins
    locus_cleanup(map_area_free) struct map_area holed = area_make_box(0, 0, 20, 20);
    locus_cleanup(map_curve_free) struct map_curve hole = area_make_rect(6, 6, 14, 14);
    expect_ne(map_area_add_ring(&holed, &hole), map_area_ring_nil);
    locus_cleanup(map_area_geom_free) struct map_area_geom hlgeom = {0};
    expect(map_area_eval_geom(&holed, 0.02, &hlgeom));

    sop.scatter.density = 2.0;
    sop.scatter.margin = 0.0;
    expect(map_area_build_scatter(&holed, &hlgeom, &sop, &items1));
    expect_gt(items1.len, 0UL);
    for (size_t i = 0; i < items1.len; ++i) {
        struct pt p = items1.v[i].pos;
        expect(!(p.x > 6.0 && p.x < 14.0 && p.y > 6.0 && p.y < 14.0));
    }

    sop.scatter.margin = 1.0;
    expect(map_area_build_scatter(&holed, &hlgeom, &sop, &items1));
    expect_gt(items1.len, 0UL);
    struct bbox hole_bb = make_bbox(6.0, 6.0, 14.0, 14.0);
    for (size_t i = 0; i < items1.len; ++i) {
        struct pt p = items1.v[i].pos;
        expect(!(p.x >= 6.0 && p.x <= 14.0 && p.y >= 6.0 && p.y <= 14.0));
        expect_ge(bbox_dist(hole_bb, p), 1.0 - 1e-9);
    }

    sop.scatter.margin = -1.0;
    expect(map_area_build_scatter(&holed, &hlgeom, &sop, &items1));
    bool saw_in_hole_rim = false;
    for (size_t i = 0; i < items1.len; ++i) {
        struct pt p = items1.v[i].pos;
        expect(!(p.x > 7.0 + 1e-9 && p.x < 13.0 - 1e-9 &&
                 p.y > 7.0 + 1e-9 && p.y < 13.0 - 1e-9));
        if (p.x > 6.0 && p.x < 14.0 && p.y > 6.0 && p.y < 14.0)
            saw_in_hole_rim = true;
    }
    expect(saw_in_hole_rim);

    // Multi-island Pick + flip.{x, y} coverage
    locus_cleanup(map_area_free) struct map_area two_isl = area_make_box(0, 0, 10, 10);
    locus_cleanup(map_curve_free) struct map_curve isl2c = area_make_rect(20, 0, 30, 10);
    uint32_t r_isl2 = map_area_add_ring(&two_isl, &isl2c);
    locus_cleanup(map_area_geom_free) struct map_area_geom tigeom = {0};
    expect(map_area_eval_geom(&two_isl, 0.02, &tigeom));
    sop.scatter.margin = 0.0;
    sop.scatter.density = 2.0;
    sop.target.mode = map_area_target_pick;
    map_area_op_toggle_target(&sop, r_isl2);
    expect(map_area_build_scatter(&two_isl, &tigeom, &sop, &items1));
    expect_gt(items1.len, 0UL);
    bool saw_fx = false, saw_fy = false;
    for (size_t i = 0; i < items1.len; ++i) {
        expect_ge(items1.v[i].pos.x, 20.0);
        expect_le(items1.v[i].pos.x, 30.0);
        if (items1.v[i].flip.x) saw_fx = true;
        if (items1.v[i].flip.y) saw_fy = true;
    }
    expect(saw_fx && saw_fy);

    // Extreme linear margins: +1e155, -1e155, and sub-1e-162 (1e-200)
    {
        sop.target.mode = map_area_target_all;
        arr_clear(&sop.target.ring_ids);
        sop.scatter.density = 1.0;
        sop.scatter.spread = 0.0;

        // +1e155 inset on [0..1e156]^2: every item must be >= 1e155 from all edges.
        locus_cleanup(map_area_free) struct map_area big_in =
            area_make_box(0.0, 0.0, 1e156, 1e156);
        locus_cleanup(map_area_geom_free) struct map_area_geom big_in_g = {0};
        expect(map_area_eval_geom(&big_in, 1e152, &big_in_g));
        sop.scatter.margin = 1e155;
        expect(map_area_build_scatter(&big_in, &big_in_g, &sop, &items1));
        expect_gt(items1.len, 0UL);
        for (size_t i = 0; i < items1.len; ++i) {
            struct pt p = items1.v[i].pos;
            expect_ge(p.x, 1e155 * (1.0 - 1e-9));
            expect_le(p.x, 9e155 * (1.0 + 1e-9));
            expect_ge(p.y, 1e155 * (1.0 - 1e-9));
            expect_le(p.y, 9e155 * (1.0 + 1e-9));
        }

        // -1e155 overhang on [0..1e155]^2: accepts outside items in (1.34e154..1e155]
        // and rejects outside corner items > 1e155 away.
        locus_cleanup(map_area_free) struct map_area big_out =
            area_make_box(0.0, 0.0, 1e155, 1e155);
        locus_cleanup(map_area_geom_free) struct map_area_geom big_out_g = {0};
        expect(map_area_eval_geom(&big_out, 1e151, &big_out_g));
        sop.scatter.margin = -1e155;
        expect(map_area_build_scatter(&big_out, &big_out_g, &sop, &items1));
        expect_gt(items1.len, 0UL);
        struct bbox big_out_bb = make_bbox(0.0, 0.0, 1e155, 1e155);
        bool saw_far_out = false;
        for (size_t i = 0; i < items1.len; ++i) {
            double bd = bbox_dist(big_out_bb, items1.v[i].pos);
            expect_le(bd, 1e155 * (1.0 + 1e-9));
            if (bd > 2e154) saw_far_out = true;
        }
        expect(saw_far_out);

        // 1e-200 inset/overhang at origin: (0, 0) lies exactly 0.5e-200 or 2e-200 from x-edge.
        // With spread = 0, density = 1 (step = 1), origin = (-0.5, -0.5), cell (0, 0) lands on (0, 0).
        locus_cleanup(map_area_free) struct map_area tiny_in =
            area_make_box(-0.5e-200, -10.0, 10.0, 10.0);
        tiny_in.origin = make_pt(-0.5, -0.5);
        locus_cleanup(map_area_geom_free) struct map_area_geom tiny_in_g = {0};
        expect(map_area_eval_geom(&tiny_in, 0.02, &tiny_in_g));
        sop.scatter.margin = 1e-200;
        expect(map_area_build_scatter(&tiny_in, &tiny_in_g, &sop, &items1));
        for (size_t i = 0; i < items1.len; ++i)
            expect(!(fabs(items1.v[i].pos.x) == 0.0 && fabs(items1.v[i].pos.y) == 0.0));

        locus_cleanup(map_area_free) struct map_area tiny_out_rej =
            area_make_box(2e-200, -10.0, 10.0, 10.0);
        tiny_out_rej.origin = make_pt(-0.5, -0.5);
        locus_cleanup(map_area_geom_free) struct map_area_geom tiny_out_rej_g = {0};
        expect(map_area_eval_geom(&tiny_out_rej, 0.02, &tiny_out_rej_g));
        sop.scatter.margin = -1e-200;
        expect(map_area_build_scatter(&tiny_out_rej, &tiny_out_rej_g, &sop, &items1));
        for (size_t i = 0; i < items1.len; ++i)
            expect(!(fabs(items1.v[i].pos.x) == 0.0 && fabs(items1.v[i].pos.y) == 0.0));

        locus_cleanup(map_area_free) struct map_area tiny_out_acc =
            area_make_box(0.5e-200, -10.0, 10.0, 10.0);
        tiny_out_acc.origin = make_pt(-0.5, -0.5);
        locus_cleanup(map_area_geom_free) struct map_area_geom tiny_out_acc_g = {0};
        expect(map_area_eval_geom(&tiny_out_acc, 0.02, &tiny_out_acc_g));
        sop.scatter.margin = -1e-200;
        expect(map_area_build_scatter(&tiny_out_acc, &tiny_out_acc_g, &sop, &items1));
        bool saw_origin = false;
        for (size_t i = 0; i < items1.len; ++i) {
            if (fabs(items1.v[i].pos.x) == 0.0 && fabs(items1.v[i].pos.y) == 0.0)
                saw_origin = true;
        }
        expect(saw_origin);
    }

    map_area_op_free(&sop);
}

static void t_area_scatter_contain(void)
{
    // 1. Mixed palette sizes (0.25x0.25 vs 2.0x2.0) on [0..12]^2: every rotated
    // corner stays strictly inside; small items reach close to walls while large items stay inset.
    locus_cleanup(map_area_free) struct map_area a = area_make_box(0.0, 0.0, 12.0, 12.0);
    locus_cleanup(map_area_geom_free) struct map_area_geom geom = {0};
    expect(map_area_eval_geom(&a, 0.02, &geom));

    struct map_area_op sop = map_area_op_default(map_area_op_scatter);
    expect(sop.scatter.contain);
    struct map_scatter_entry small_e = { .weight = 1.0 };
    struct map_scatter_entry large_e = { .weight = 1.0 };
    map_asset_ref_set(&small_e.asset, str_lit("pack://obj/pebble.png"), 64, 64);
    map_asset_ref_set(&large_e.asset, str_lit("pack://obj/boulder.png"), 512, 512);
    arr_push(&sop.scatter.palette, small_e);
    arr_push(&sop.scatter.palette, large_e);
    sop.scatter.density = 3.0;
    sop.scatter.scale.min = 1.0;
    sop.scatter.scale.max = 1.0;

    locus_cleanup(arr_cleanup) map_area_scatter_item_arr items = {0};
    expect(map_area_build_scatter(&a, &geom, &sop, &items));
    expect_gt(items.len, 20UL);

    bool saw_small_near_edge = false;
    bool saw_large = false;
    for (size_t i = 0; i < items.len; ++i) {
        const struct map_area_scatter_item *it = &items.v[i];
        const struct map_asset_ref *ar = &sop.scatter.palette.v[it->asset_ix].asset;
        double hw = 0.5 * map_asset_natural_dim(ar->w, 1.0) * it->scale;
        double hh = 0.5 * map_asset_natural_dim(ar->h, 1.0) * it->scale;
        double c = cos(it->angle);
        double s = sin(it->angle);
        double ex = fabs(c) * hw + fabs(s) * hh;
        double ey = fabs(s) * hw + fabs(c) * hh;
        expect_ge(it->pos.x - ex, -1e-9);
        expect_le(it->pos.x + ex, 12.0 + 1e-9);
        expect_ge(it->pos.y - ey, -1e-9);
        expect_le(it->pos.y + ey, 12.0 + 1e-9);
        if (it->asset_ix == 0 &&
            (it->pos.x < 0.8 || it->pos.x > 11.2 || it->pos.y < 0.8 || it->pos.y > 11.2))
            saw_small_near_edge = true;
        if (it->asset_ix == 1) saw_large = true;
    }
    expect(saw_small_near_edge);
    expect(saw_large);

    // 2. Rotated long/thin prop (4.0 x 0.5) in a 6.0 x 1.2 horizontal corridor:
    // fits at angle=0, rejected at angle=pi/2.
    locus_cleanup(map_area_free) struct map_area corr = area_make_box(0.0, 0.0, 6.0, 1.2);
    locus_cleanup(map_area_geom_free) struct map_area_geom cgeom = {0};
    expect(map_area_eval_geom(&corr, 0.02, &cgeom));

    struct map_area_op long_op = map_area_op_default(map_area_op_scatter);
    struct map_scatter_entry beam = { .weight = 1.0 };
    map_asset_ref_set(&beam.asset, str_lit("pack://obj/beam.png"), 1024, 128);
    arr_push(&long_op.scatter.palette, beam);
    long_op.scatter.density = 4.0;
    long_op.scatter.scale.min = 1.0;
    long_op.scatter.scale.max = 1.0;
    long_op.scatter.rot.min = 0.0;
    long_op.scatter.rot.max = 0.0;
    expect(map_area_build_scatter(&corr, &cgeom, &long_op, &items));
    expect_gt(items.len, 0UL);
    for (size_t i = 0; i < items.len; ++i) {
        expect_ge(items.v[i].pos.x, 2.0 - 1e-9);
        expect_le(items.v[i].pos.x, 4.0 + 1e-9);
        expect_ge(items.v[i].pos.y, 0.25 - 1e-9);
        expect_le(items.v[i].pos.y, 0.95 + 1e-9);
    }

    long_op.scatter.rot.min = 0.5 * M_PI;
    long_op.scatter.rot.max = 0.5 * M_PI;
    expect(map_area_build_scatter(&corr, &cgeom, &long_op, &items));
    expect_eq(items.len, 0UL);

    // 3. Single-axis collapse under negative margin: 4.0 x 0.5 beam at angle=0 with
    // margin=-0.5 -> ehw=1.5, ehh=0.0 fits inside a narrow 6.0 x 0.3 slit.
    locus_cleanup(map_area_free) struct map_area slit = area_make_box(0.0, 0.0, 6.0, 0.3);
    locus_cleanup(map_area_geom_free) struct map_area_geom slgeom = {0};
    expect(map_area_eval_geom(&slit, 0.02, &slgeom));
    long_op.scatter.rot.min = 0.0;
    long_op.scatter.rot.max = 0.0;
    long_op.scatter.margin = 0.0;
    expect(map_area_build_scatter(&slit, &slgeom, &long_op, &items));
    expect_eq(items.len, 0UL);
    long_op.scatter.margin = -0.5;
    expect(map_area_build_scatter(&slit, &slgeom, &long_op, &items));
    expect_gt(items.len, 0UL);
    for (size_t i = 0; i < items.len; ++i) {
        expect_ge(items.v[i].pos.x, 1.5 - 1e-9);
        expect_le(items.v[i].pos.x, 4.5 + 1e-9);
        expect_ge(items.v[i].pos.y, 0.0);
        expect_le(items.v[i].pos.y, 0.3);
    }
    map_area_op_free(&long_op);

    // 4. Small hole strictly inside a large 4x4 prop's OBB must reject the placement.
    locus_cleanup(map_area_free) struct map_area holed = area_make_box(0.0, 0.0, 10.0, 10.0);
    locus_cleanup(map_curve_free) struct map_curve hole = area_make_rect(4.75, 4.75, 5.25, 5.25);
    expect_ne(map_area_add_ring(&holed, &hole), map_area_ring_nil);
    holed.origin = make_pt(4.5, 4.5); // spread=0, density=1 -> cell (0,0) lands on (5.0, 5.0)
    locus_cleanup(map_area_geom_free) struct map_area_geom hgeom = {0};
    expect(map_area_eval_geom(&holed, 0.02, &hgeom));

    struct map_area_op big_op = map_area_op_default(map_area_op_scatter);
    struct map_scatter_entry huge_e = { .weight = 1.0 };
    map_asset_ref_set(&huge_e.asset, str_lit("pack://obj/table.png"), 1024, 1024); // 4x4
    arr_push(&big_op.scatter.palette, huge_e);
    big_op.scatter.density = 1.0;
    big_op.scatter.spread = 0.0;
    big_op.scatter.scale.min = 1.0;
    big_op.scatter.scale.max = 1.0;
    big_op.scatter.rot.min = 0.0;
    big_op.scatter.rot.max = 0.0;
    expect(map_area_build_scatter(&holed, &hgeom, &big_op, &items));
    for (size_t i = 0; i < items.len; ++i) {
        // Any 4x4 axis-aligned box touching [4.75..5.25]^2 must have been rejected.
        struct bbox ib = make_bbox(
                items.v[i].pos.x - 2.0, items.v[i].pos.y - 2.0,
                items.v[i].pos.x + 2.0, items.v[i].pos.y + 2.0);
        expect(!bbox_intersects(ib, make_bbox(4.75, 4.75, 5.25, 5.25)));
    }
    map_area_op_free(&big_op);

    // 5. Concave L-shape: reflex corner (5, 5) poking into an OBB edge rejects the item.
    locus_cleanup(map_area_free) struct map_area lshape = map_area_default();
    locus_cleanup(map_curve_free) struct map_curve lcurve = { .closed = true };
    struct pt lpts[] = {
        { 0.0, 0.0 }, { 10.0, 0.0 }, { 10.0, 5.0 },
        { 5.0, 5.0 }, { 5.0, 10.0 }, { 0.0, 10.0 },
    };
    for (size_t i = 0; i < array_len(lpts); ++i) {
        arr_push(&lcurve.pts, ((struct map_curve_pt) { .pos = lpts[i] }));
        arr_push(&lcurve.segs, ((struct map_curve_seg) { .kind = map_seg_line }));
    }
    expect_ne(map_area_add_ring(&lshape, &lcurve), map_area_ring_nil);
    locus_cleanup(map_area_geom_free) struct map_area_geom lgeom = {0};
    expect(map_area_eval_geom(&lshape, 0.02, &lgeom));

    struct map_area_op l_op = map_area_op_default(map_area_op_scatter);
    struct map_scatter_entry sq2 = { .weight = 1.0 };
    map_asset_ref_set(&sq2.asset, str_lit("pack://obj/crate2.png"), 512, 512); // 2x2
    arr_push(&l_op.scatter.palette, sq2);
    l_op.scatter.density = 3.0;
    l_op.scatter.scale.min = 1.0;
    l_op.scatter.scale.max = 1.0;
    l_op.scatter.rot.min = 0.0;
    l_op.scatter.rot.max = 0.0;
    expect(map_area_build_scatter(&lshape, &lgeom, &l_op, &items));
    expect_gt(items.len, 0UL);
    struct bbox cutout = make_bbox(5.0, 5.0, 10.0, 10.0);
    for (size_t i = 0; i < items.len; ++i) {
        struct bbox ib = make_bbox(
                items.v[i].pos.x - 1.0, items.v[i].pos.y - 1.0,
                items.v[i].pos.x + 1.0, items.v[i].pos.y + 1.0);
        // No 2x2 box may enter the [5..10]^2 notch.
        expect(!(ib.x1 > cutout.x0 + 1e-9 && ib.y1 > cutout.y0 + 1e-9));
    }

    // 6. Positive and negative margin composition with contain=true (2x2 prop on [0..12]^2):
    // +0.5 margin -> effective half-extent 1.5; -0.4 margin -> effective half-extent 0.6 (overlap allowed, center stays inside).
    l_op.scatter.margin = 0.5;
    expect(map_area_build_scatter(&a, &geom, &l_op, &items));
    expect_gt(items.len, 0UL);
    for (size_t i = 0; i < items.len; ++i) {
        expect_ge(items.v[i].pos.x, 1.5 - 1e-9);
        expect_le(items.v[i].pos.x, 10.5 + 1e-9);
        expect_ge(items.v[i].pos.y, 1.5 - 1e-9);
        expect_le(items.v[i].pos.y, 10.5 + 1e-9);
    }

    l_op.scatter.margin = -0.4;
    expect(map_area_build_scatter(&a, &geom, &l_op, &items));
    expect_gt(items.len, 0UL);
    bool saw_overlap_band = false;
    for (size_t i = 0; i < items.len; ++i) {
        struct pt p = items.v[i].pos;
        expect_ge(p.x, 0.6 - 1e-9);
        expect_le(p.x, 11.4 + 1e-9);
        expect_ge(p.y, 0.6 - 1e-9);
        expect_le(p.y, 11.4 + 1e-9);
        if (p.x < 1.0 || p.x > 11.0 || p.y < 1.0 || p.y > 11.0)
            saw_overlap_band = true;
    }
    expect(saw_overlap_band);

    // 7. Extreme margins under contain=true: +DBL_MAX -> 0 items, -DBL_MAX -> centers inside cleanly.
    l_op.scatter.margin = DBL_MAX;
    expect(map_area_build_scatter(&a, &geom, &l_op, &items));
    expect_eq(items.len, 0UL);

    l_op.scatter.margin = -DBL_MAX;
    expect(map_area_build_scatter(&a, &geom, &l_op, &items));
    expect_gt(items.len, 0UL);
    for (size_t i = 0; i < items.len; ++i) {
        expect_ge(items.v[i].pos.x, 0.0);
        expect_le(items.v[i].pos.x, 12.0);
        expect_ge(items.v[i].pos.y, 0.0);
        expect_le(items.v[i].pos.y, 12.0);
    }

    map_area_op_free(&l_op);
    map_area_op_free(&sop);
}


// -----------------------------------------------------------------------------
// map document integration & resize undo
// -----------------------------------------------------------------------------

static void t_area_document_integration(void)
{
    locus_cleanup(area_cleanup_map) struct map *m = map_alloc((struct map_opts) {
        .name = str_lit("AreaDoc"),
    });
    require_not_null(m);
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    map_id lyr_floor = map_level_find_layer_by_name(lvl, str_lit("floor"), lvl->active_layer);
    map_id lyr_walls = map_level_find_layer_by_name(lvl, str_lit("WALLS"), lvl->active_layer);
    expect_ne(lyr_floor, lyr_walls);
    expect_eq(map_level_find_layer_by_name(lvl, str_lit("nonexistent"), lyr_floor), lyr_floor);

    locus_cleanup(map_area_free) struct map_area tmp_area = area_make_box(4, 4, 16, 12);
    map_id area_id = map_add_area(m, lvl->id, &tmp_area);
    expect_ne(area_id, map_id_nil);
    expect_eq(map_entity_kind(m, area_id), map_kind_area);
    expect_eq(map_entity_level_id(m, area_id), lvl->id);
    expect_eq(map_entity_layer_id(m, area_id), map_id_nil);

    struct map_area_op fop = map_area_op_default(map_area_op_floor);
    map_asset_ref_set(&fop.floor.asset, str_lit("pack://f.png"), 256, 256);
    map_id fop_id = map_add_area_op(m, area_id, lyr_floor, &fop);
    map_area_op_free(&fop);
    expect_ne(fop_id, map_id_nil);
    expect_eq(map_entity_kind(m, fop_id), map_kind_area_op);
    expect_eq(map_entity_layer_id(m, fop_id), lyr_floor);
    expect_eq(map_entity_level_id(m, fop_id), lvl->id);

    struct map_area_op wop = map_area_op_default(map_area_op_wall);
    map_asset_ref_set(&wop.wall.asset, str_lit("pack://w.png"), 256, 64);
    map_id wop_id = map_add_area_op(m, area_id, lyr_walls, &wop);
    map_id wop2_id = map_add_area_op(m, area_id, lyr_walls, &wop);
    map_area_op_free(&wop);
    expect_ne(wop_id, map_id_nil);
    expect_ne(wop2_id, map_id_nil);

    // Move op and check layer->items relative order
    expect(map_area_op_move(m, wop2_id, 1));
    const struct map_layer *wl = map_layer_c(m, lyr_walls, nullptr);
    require(expect_eq(wl->items.len, 2UL));
    expect_eq(wl->items.v[0], wop2_id);
    expect_eq(wl->items.v[1], wop_id);
    expect(map_validate(m));

    // Hosted portal on wall_op prevents op/area deletion
    struct map_portal p = area_make_hosted_portal(wop_id, 1U, 0, 0.5);
    map_id pid = map_add_portal(m, lyr_floor, &p);
    map_portal_free(&p);
    expect_ne(pid, map_id_nil);
    expect_eq(map_entity_layer_id(m, pid), lyr_walls);
    expect(!map_del_area_op(m, wop_id));
    expect(!map_del_entity(m, area_id));

    locus_cleanup(arr_cleanup) map_portal_ref_arr pcollect = {0};
    map_host_portals_collect(m, wop_id, 1U, &pcollect);
    expect_eq(pcollect.len, 1UL);
    map_area_portals_collect(m, area_id, &pcollect);
    expect_eq(pcollect.len, 1UL);

    // Light extraction includes wall_ops and hosted portals
    locus_cleanup(arr_cleanup) map_light_wall_arr lights = {0};
    map_level_extract_lights(lvl, true, 0.02, &lights);
    expect_gt(lights.len, 0UL);

    // Set layer on wall_op cascades hosted portal layer_id
    expect(map_entity_set_layer(m, wop_id, lyr_floor));
    expect_eq(map_entity_layer_id(m, wop_id), lyr_floor);
    expect_eq(map_entity_layer_id(m, pid), lyr_floor);
    expect(map_validate(m));

    // Deleting layer removes only that layer's ops + portals, keeping parent Area intact
    expect(map_del_layer(m, lyr_floor));
    expect_not_null(map_area_get(m, area_id));
    expect_null(map_area_op_get(m, fop_id, nullptr));
    expect_null(map_area_op_get(m, wop_id, nullptr));
    expect_null(map_portal_get(m, pid));
    expect_not_null(map_area_op_get(m, wop2_id, nullptr));
    expect(map_validate(m));

    // Bit-exact map_hist_resize() on area->origin & ring curves
    struct map_area *area = map_area_get(m, area_id);
    struct pt orig_before = area->origin;
    struct pt v0_before = area->rings.v[0].curve.pts.v[0].pos;
    locus_cleanup(area_cleanup_hist) struct hist_tree *hist = hist_alloc((struct hist_opts) {0});
    hist_id hid = map_hist_resize(m, hist, 3, -2, 0, 0);
    expect_ne(hid, hist_id_nil);
    expect_near(area->origin.x, orig_before.x + 3.0, 0.0);
    expect_near(area->origin.y, orig_before.y - 2.0, 0.0);
    expect_near(area->rings.v[0].curve.pts.v[0].pos.x, v0_before.x + 3.0, 0.0);
    expect(map_validate(m));

    expect(hist_undo(hist, m));
    expect_mem_eq(&area->origin, &orig_before, sizeof(orig_before));
    expect_mem_eq(&area->rings.v[0].curve.pts.v[0].pos, &v0_before, sizeof(v0_before));
    expect(map_validate(m));

    // Restore deleted op / area path, empty pick restore, & interleaved op move
    struct map_area_op empty_pick = map_area_op_default(map_area_op_floor);
    empty_pick.target.mode = map_area_target_pick; // Empty ring_ids
    map_asset_ref_set(&empty_pick.floor.asset, str_lit("pack://f2.png"), 256, 256);
    map_id ep_id = map_add_area_op(m, area_id, lyr_walls, &empty_pick);
    map_area_op_free(&empty_pick);
    expect_ne(ep_id, map_id_nil);
    struct map_area_op ep_snap = map_area_op_clone(map_area_op_get_c(m, ep_id, nullptr));
    expect(map_del_area_op(m, ep_id));
    expect_null(map_area_op_get(m, ep_id, nullptr));
    expect(map_restore_area_op(m, area_id, &ep_snap));
    map_area_op_free(&ep_snap);
    expect_not_null(map_area_op_get(m, ep_id, nullptr));
    expect(map_validate(m));

    // map_area_op_move across interleaved layers
    map_id lyr_paths = map_level_find_layer_by_name(lvl, str_lit("paths"), lvl->active_layer);
    struct map_area_op pop_mv = map_area_op_default(map_area_op_path);
    map_asset_ref_set(&pop_mv.path.asset, str_lit("pack://p.png"), 256, 64);
    map_id pop_id = map_add_area_op(m, area_id, lyr_paths, &pop_mv);
    map_area_op_free(&pop_mv);
    expect_ne(pop_id, map_id_nil);
    // Current ops on area: [wop2_id (walls), ep_id (walls), pop_id (paths)]; move ep_id past pop_id
    expect(map_area_op_move(m, ep_id, 2));
    expect_eq(area->ops.v[2].id, ep_id);
    const struct map_layer *wl2 = map_layer_c(m, lyr_walls, nullptr);
    expect_eq(wl2->items.v[0], wop2_id);
    expect_eq(wl2->items.v[1], ep_id);
    expect(map_validate(m));

    // map_resolve_portal_host & map_validate reject portal on untargeted ring (and freestanding)
    struct map_portal free_p = map_portal_default();
    free_p.layer_id = lyr_walls;
    struct map_wall host_tmp = {0};
    const struct map_wall *host_ptr = nullptr;
    expect(!map_resolve_portal_host(m, &free_p, &host_tmp, &host_ptr));
    map_portal_free(&free_p);

    struct map_area_op *wop2_mut = map_area_op_get(m, wop2_id, nullptr);
    wop2_mut->target.mode = map_area_target_pick; // Untargets ring 1
    struct map_portal bad_p = area_make_hosted_portal(wop2_id, 1U, 0, 0.5);
    expect(!map_resolve_portal_host(m, &bad_p, &host_tmp, &host_ptr));
    expect_eq(map_add_portal(m, lyr_walls, &bad_p), map_id_nil);
    map_area_op_toggle_target(wop2_mut, 1U);
    map_id good_pid = map_add_portal(m, lyr_walls, &bad_p);
    map_portal_free(&bad_p);
    expect_ne(good_pid, map_id_nil);
    expect(map_validate(m));
    map_area_op_toggle_target(wop2_mut, 1U); // Untarget ring 1 while portal is hosted!
    expect(!map_validate(m));
    map_area_op_toggle_target(wop2_mut, 1U);
    expect(map_validate(m));
    expect(map_del_entity(m, good_pid));

    // Bit-exact map_hist_resize() on cubic c1/c2 handles of area ellipse ring
    locus_cleanup(map_area_free) struct map_area ell_a = map_area_default();
    locus_cleanup(map_curve_free) struct map_curve ell_c = {0};
    expect(map_area_shape_ellipse(make_pt(1.25, 2.5), make_pt(9.75, 8.5), &ell_c));
    expect_ne(map_area_add_ring(&ell_a, &ell_c), map_area_ring_nil);
    map_id ell_id = map_add_area(m, lvl->id, &ell_a);
    expect_ne(ell_id, map_id_nil);
    struct map_area *ell_live = map_area_get(m, ell_id);
    struct pt c1_before = ell_live->rings.v[0].curve.segs.v[0].c1;
    struct pt c2_before = ell_live->rings.v[0].curve.segs.v[0].c2;
    expect_ne(map_hist_resize(m, hist, 5, -3, 0, 0), hist_id_nil);
    expect(hist_undo(hist, m));
    expect_mem_eq(&ell_live->rings.v[0].curve.segs.v[0].c1, &c1_before, sizeof(c1_before));
    expect_mem_eq(&ell_live->rings.v[0].curve.segs.v[0].c2, &c2_before, sizeof(c2_before));
    expect(map_validate(m));

    // Restore deleted area round-trip
    struct map_area area_snap = map_area_clone(map_area_get_c(m, area_id));
    expect(map_del_entity(m, area_id));
    expect_null(map_area_get(m, area_id));
    expect(map_validate(m));
    expect(map_restore_area(m, lvl->id, &area_snap));
    map_area_free(&area_snap);
    expect_not_null(map_area_get(m, area_id));
    expect(map_validate(m));

    expect(map_del_entity(m, area_id));
    expect_null(map_area_get(m, area_id));
    expect(map_validate(m));
}


// -----------------------------------------------------------------------------
// fuzz: stateful area operations & geometry invariants
// -----------------------------------------------------------------------------

struct area_fuzz_state
{
    struct map *m;
    struct hist_tree *hist;
    map_id level_id;
    map_id layers[3];
};

static struct map_area *area_fuzz_pick_area(
        struct test_fuzz *fz, struct area_fuzz_state *s)
{
    struct map_level *lvl = map_level(s->m, s->level_id);
    if (!lvl || !lvl->areas.len) return nullptr;
    return &lvl->areas.v[test_fuzz_index(fz, lvl->areas.len)];
}

static bool area_fuzz_rand_shape(
        struct test_fuzz *fz, double x, double y, double w, double h,
        struct map_curve *out)
{
    uint32_t kind = test_fuzz_u32(fz) % 3;
    if (kind == 0)
        return map_area_shape_rect(make_pt(x, y), make_pt(x + w, y + h), out);
    if (kind == 1)
        return map_area_shape_ellipse(make_pt(x, y), make_pt(x + w, y + h), out);

    struct pt pts[6];
    double cx = x + 0.5 * w;
    double cy = y + 0.5 * h;
    bool ccw = test_fuzz_bool(fz);
    for (size_t i = 0; i < 6; ++i) {
        double a = ((ccw ? -1.0 : 1.0) * (double) i * (2.0 * M_PI)) / 6.0;
        double rad_x = 0.5 * w * test_fuzz_f64(fz, 0.4, 1.0);
        double rad_y = 0.5 * h * test_fuzz_f64(fz, 0.4, 1.0);
        pts[i] = make_pt(cx + cos(a) * rad_x, cy + sin(a) * rad_y);
    }
    return map_area_shape_freehand(pts, 6, 0.05, out);
}

static void area_fuzz_op_add_area(struct test_fuzz *fz, struct area_fuzz_state *s)
{
    struct map_level *lvl = map_level(s->m, s->level_id);
    if (!lvl || lvl->areas.len >= 4) return;

    double x = test_fuzz_f64(fz, -20.0, 20.0);
    double y = test_fuzz_f64(fz, -20.0, 20.0);
    double w = test_fuzz_f64(fz, 2.0, 14.0);
    double h = test_fuzz_f64(fz, 2.0, 14.0);
    locus_cleanup(map_curve_free) struct map_curve c = {0};
    if (!area_fuzz_rand_shape(fz, x, y, w, h, &c)) return;

    locus_cleanup(map_area_free) struct map_area a = map_area_default();
    a.origin = make_pt(x, y);
    (void) map_area_add_ring(&a, &c);
    expect_ne(map_add_area(s->m, s->level_id, &a), map_id_nil);
}

static void area_fuzz_op_del_area(struct test_fuzz *fz, struct area_fuzz_state *s)
{
    struct map_area *a = area_fuzz_pick_area(fz, s);
    if (!a) return;

    locus_cleanup(arr_cleanup) map_portal_ref_arr portals = {0};
    map_area_portals_collect(s->m, a->id, &portals);
    bool deleted = map_del_entity(s->m, a->id);
    if (portals.len > 0) expect(!deleted);
    else expect(deleted);
}

static void area_fuzz_op_bool(struct test_fuzz *fz, struct area_fuzz_state *s)
{
    struct map_area *a = area_fuzz_pick_area(fz, s);
    if (!a || a->rings.len >= 8) return;

    struct bbox ab = map_area_bounds(a);
    double cx = test_fuzz_f64(fz, ab.x0 - 3.0, ab.x1 + 3.0);
    double cy = test_fuzz_f64(fz, ab.y0 - 3.0, ab.y1 + 3.0);
    double w = test_fuzz_f64(fz, 1.5, 10.0);
    double h = test_fuzz_f64(fz, 1.5, 10.0);

    locus_cleanup(map_curve_arr_free) map_curve_arr op_rings = {0};
    if (test_fuzz_chance(fz, 1, 3)) {
        size_t n_pts = test_fuzz_range(fz, 1, 6);
        struct pt stroke[6];
        for (size_t i = 0; i < n_pts; ++i) {
            stroke[i] = make_pt(
                    test_fuzz_f64(fz, cx, cx + w),
                    test_fuzz_f64(fz, cy, cy + h));
        }
        struct map_area_brush_opts bopts = {
            .radius = test_fuzz_f64(fz, 0.3, 2.0),
            .roughness = test_fuzz_chance(fz, 1, 2) ? test_fuzz_f64(fz, 0.0, 1.0) : 0.0,
            .rdp_tol = test_fuzz_f64(fz, 0.0, 0.04),
            .catmull_rom = false,
        };
        if (!map_area_shape_brush(stroke, n_pts, bopts, &op_rings)) return;
    }
    else {
        struct map_curve op_c = {0};
        if (!area_fuzz_rand_shape(fz, cx, cy, w, h, &op_c)) return;
        arr_push(&op_rings, op_c);
    }

    enum map_area_bool_op bop = (enum map_area_bool_op) test_fuzz_range(fz, 0, 2);
    locus_cleanup(arr_cleanup) map_portal_ref_arr hosted = {0};
    map_area_portals_collect(s->m, a->id, &hosted);

    locus_cleanup(map_area_bool_result_free) struct map_area_bool_result res = {0};
    if (!map_area_apply_bool_curves(
            a, op_rings.v, op_rings.len, bop, hosted.v, hosted.len, 0.05, &res))
    {
        expect(res.status == map_area_bool_empty || res.status == map_area_bool_overflow);
        return;
    }

    // Apply rebuilt rings & target updates, plus portal remaps
    for (size_t i = 0; i < a->rings.len; ++i)
        map_curve_free(&a->rings.v[i].curve);
    arr_clear(&a->rings);
    for (size_t i = 0; i < res.next.rings.len; ++i) {
        arr_push(&a->rings, ((struct map_area_ring) {
            .id = res.next.rings.v[i].id,
            .curve = map_curve_clone(&res.next.rings.v[i].curve),
        }));
    }
    a->next_ring_id = res.next.next_ring_id;
    for (size_t i = 0; i < a->ops.len; ++i)
        arr_copy(&a->ops.v[i].target.ring_ids, &res.next.ops.v[i].target.ring_ids);

    for (size_t i = 0; i < res.portal_maps.len; ++i) {
        const struct map_area_portal_remap *pm = &res.portal_maps.v[i];
        struct map_portal *ptl = map_portal_get(s->m, pm->portal_id);
        if (!ptl) continue;
        if (pm->detached) {
            // Detach to freestanding cleanly via remove/re-add or update host=0 + layer->items
            struct map_portal copy = map_portal_clone(ptl);
            copy.host.id = map_id_nil;
            copy.host.ring = 0;
            copy.host.seg.ix = 0;
            copy.host.seg.t = 0.0;
            copy.pos = pm->detach.pos;
            copy.angle = pm->detach.angle;
            map_id lyr = copy.layer_id;
            expect(map_del_entity(s->m, ptl->id));
            expect_ne(map_add_portal(s->m, lyr, &copy), map_id_nil);
            map_portal_free(&copy);
        }
        else {
            ptl->host.ring = pm->host.ring;
            ptl->host.seg.ix = pm->host.seg.ix;
            ptl->host.seg.t = pm->host.seg.t;
        }
    }
    expect(map_entity_sync_spatial(s->m, a->id));
}

static void area_fuzz_op_edit_curve(struct test_fuzz *fz, struct area_fuzz_state *s)
{
    struct map_area *a = area_fuzz_pick_area(fz, s);
    if (!a || !a->rings.len) return;
    struct map_area_ring *ring = &a->rings.v[test_fuzz_index(fz, a->rings.len)];
    size_t v_ix = test_fuzz_index(fz, ring->curve.pts.len);
    struct pt cur = ring->curve.pts.v[v_ix].pos;
    struct pt next = make_pt(
            cur.x + test_fuzz_f64(fz, -2.0, 2.0),
            cur.y + test_fuzz_f64(fz, -2.0, 2.0));
    map_curve_move_vert(&ring->curve, v_ix, next);
    expect(map_entity_sync_spatial(s->m, a->id));
}

static void area_fuzz_op_add_op(struct test_fuzz *fz, struct area_fuzz_state *s)
{
    struct map_area *a = area_fuzz_pick_area(fz, s);
    if (!a || a->ops.len >= 6) return;

    enum map_area_op_kind kind = (enum map_area_op_kind) test_fuzz_range(fz, 0, 3);
    struct map_area_op op = map_area_op_default(kind);
    if (kind == map_area_op_floor) {
        map_asset_ref_set(&op.floor.asset, str_lit("pack://f.png"), 256, 256);
        op.floor.scale = test_fuzz_f64(fz, 0.5, 2.5);
        op.floor.rotation = test_fuzz_f64(fz, -M_PI, M_PI);
        op.floor.border.enabled = test_fuzz_bool(fz);
        op.floor.border.flip = test_fuzz_bool(fz);
        op.floor.border.scale = test_fuzz_f64(fz, 0.5, 2.0);
        if (test_fuzz_bool(fz))
            map_asset_ref_set(&op.floor.border.asset, str_lit("pack://b.png"), 256, 64);
    }
    else if (kind == map_area_op_wall) {
        map_asset_ref_set(&op.wall.asset, str_lit("pack://w.png"), 256, 64);
        op.wall.scale = test_fuzz_f64(fz, 0.5, 2.0);
        op.wall.flip = test_fuzz_bool(fz);
        op.wall.join = (enum path_join) test_fuzz_range(fz, 0, 2);
    }
    else if (kind == map_area_op_path) {
        map_asset_ref_set(&op.path.asset, str_lit("pack://p.png"), 256, 64);
        op.path.scale = test_fuzz_f64(fz, 0.5, 2.0);
        op.path.flip = test_fuzz_bool(fz);
    }
    else {
        struct map_scatter_entry se = { .weight = 1.0 };
        map_asset_ref_set(&se.asset, str_lit("pack://o.png"), 128, 128);
        arr_push(&op.scatter.palette, se);
        op.scatter.density = test_fuzz_f64(fz, 0.25, 4.0);
        op.scatter.spread = test_fuzz_f64(fz, 0.0, 1.0);
        op.scatter.margin = test_fuzz_f64(fz, -1.0, 1.0);
        op.scatter.scale.min = test_fuzz_f64(fz, 0.5, 1.0);
        op.scatter.scale.max = op.scatter.scale.min + test_fuzz_f64(fz, 0.0, 1.0);
        op.scatter.flip.h = test_fuzz_bool(fz);
        op.scatter.flip.v = test_fuzz_bool(fz);
        op.scatter.contain = test_fuzz_bool(fz);
    }

    map_id lyr = s->layers[test_fuzz_index(fz, 3)];
    expect_ne(map_add_area_op(s->m, a->id, lyr, &op), map_id_nil);
    map_area_op_free(&op);
}

static void area_fuzz_op_toggle_and_move(struct test_fuzz *fz, struct area_fuzz_state *s)
{
    struct map_area *a = area_fuzz_pick_area(fz, s);
    if (!a || !a->ops.len || !a->rings.len) return;
    struct map_area_op *op = &a->ops.v[test_fuzz_index(fz, a->ops.len)];

    uint32_t op_choice = test_fuzz_u32(fz) % 4;
    if (op_choice == 0) {
        op->target.mode = (op->target.mode == map_area_target_all)
            ? map_area_target_pick : map_area_target_all;
        uint32_t rid = a->rings.v[test_fuzz_index(fz, a->rings.len)].id;
        map_area_op_toggle_target(op, rid);
        if (op->kind == map_area_op_wall && op->target.mode == map_area_target_pick) {
            locus_cleanup(arr_cleanup) map_portal_ref_arr hp = {0};
            map_host_portals_collect(s->m, op->id, 0, &hp);
            for (size_t k = 0; k < hp.len; ++k) {
                if (!map_area_op_targets_ring(op, hp.v[k]->host.ring))
                    map_area_op_toggle_target(op, hp.v[k]->host.ring);
            }
        }
        expect(map_entity_sync_spatial(s->m, op->id));
    }
    else if (op_choice == 1) {
        size_t to_ix = test_fuzz_index(fz, a->ops.len);
        expect(map_area_op_move(s->m, op->id, to_ix));
    }
    else if (op_choice == 2) {
        map_id lyr = s->layers[test_fuzz_index(fz, 3)];
        expect(map_entity_set_layer(s->m, op->id, lyr));
    }
    else {
        locus_cleanup(arr_cleanup) map_portal_ref_arr hp = {0};
        map_host_portals_collect(s->m, op->id, 0, &hp);
        bool del = map_del_area_op(s->m, op->id);
        if (hp.len > 0) expect(!del);
        else expect(del);
    }
}

static void area_fuzz_op_portal(struct test_fuzz *fz, struct area_fuzz_state *s)
{
    struct map_area *a = area_fuzz_pick_area(fz, s);
    if (!a || !a->rings.len) return;

    if (test_fuzz_bool(fz)) {
        for (size_t i = 0; i < a->ops.len; ++i) {
            if (a->ops.v[i].kind != map_area_op_wall) continue;
            uint32_t ring_id = a->rings.v[test_fuzz_index(fz, a->rings.len)].id;
            const struct map_area_ring *r = map_area_ring_find_c(a, ring_id);
            uint32_t seg_ix = (uint32_t) test_fuzz_index(fz, map_curve_seg_count(&r->curve));
            struct map_portal p = area_make_hosted_portal(
                    a->ops.v[i].id, ring_id, seg_ix, test_fuzz_f64(fz, 0.0, 1.0));
            map_id pid = map_add_portal(s->m, s->layers[0], &p);
            if (map_area_op_targets_ring(&a->ops.v[i], ring_id))
                expect_ne(pid, map_id_nil);
            else
                expect_eq(pid, map_id_nil);
            map_portal_free(&p);
            break;
        }
    }
    else {
        struct map_level *lvl = map_level(s->m, s->level_id);
        if (lvl && lvl->portals.len > 0) {
            map_id pid = lvl->portals.v[test_fuzz_index(fz, lvl->portals.len)].id;
            expect(map_del_entity(s->m, pid));
        }
    }
}

static void area_fuzz_op_resize(struct test_fuzz *fz, struct area_fuzz_state *s)
{
    int32_t dl = (int32_t) test_fuzz_irange(fz, -2, 2);
    int32_t dt = (int32_t) test_fuzz_irange(fz, -2, 2);
    hist_id hid = map_hist_resize(s->m, s->hist, dl, dt, 0, 0);
    if (hid != hist_id_nil && test_fuzz_bool(fz))
        expect(hist_undo(s->hist, s->m));
}

static void area_fuzz_check_invariants(struct test_loc loc, struct area_fuzz_state *s)
{
    test_scope_push(loc, "areas_fuzz");
    expect(map_validate(s->m));

    char err_buf[256] = {0};
    expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0UL);

    struct map_level *lvl = map_level(s->m, s->level_id);
    if (lvl) {
        locus_cleanup(mesh_free) struct mesh mesh = {0};
        locus_cleanup(mesh_free) struct mesh border = {0};
        locus_cleanup(arr_cleanup) map_wall_cap_arr caps = {0};
        locus_cleanup(arr_cleanup) map_area_scatter_item_arr items = {0};

        for (size_t ai = 0; ai < lvl->areas.len; ++ai) {
            const struct map_area *a = &lvl->areas.v[ai];
            locus_cleanup(map_area_geom_free) struct map_area_geom geom = {0};
            expect(map_area_eval_geom(a, 0.05, &geom));

            for (size_t i = 0; i < a->ops.len; ++i) {
                const struct map_area_op *op = &a->ops.v[i];
                if (op->kind == map_area_op_floor) {
                    expect(map_area_build_floor(a, &geom, op, 0.05, &mesh, &border));
                    area_check_mesh_finite(test_loc_here(), &mesh);
                    area_check_mesh_finite(test_loc_here(), &border);
                }
                else if (op->kind == map_area_op_wall) {
                    locus_cleanup(arr_cleanup) map_portal_ref_arr hp = {0};
                    map_host_portals_collect(s->m, op->id, 0, &hp);
                    expect(map_area_build_wall(a, &geom, op, hp.v, hp.len, 0.05, &mesh, &caps));
                    area_check_mesh_finite(test_loc_here(), &mesh);
                }
                else if (op->kind == map_area_op_path) {
                    expect(map_area_build_path(a, &geom, op, 0.05, &mesh));
                    area_check_mesh_finite(test_loc_here(), &mesh);
                }
                else {
                    expect(map_area_build_scatter(a, &geom, op, &items));
                    expect_le(items.len, map_area_scatter_max_items);
                    for (size_t k = 0; k < items.len; ++k) {
                        expect(pt_finite(items.v[k].pos));
                        expect(isfinite(items.v[k].angle) && isfinite(items.v[k].scale));
                    }
                }
            }
        }
    }
    test_scope_pop();
}

static void t_map_area_fuzz(void)
{
    static const test_fuzz_op_t(struct area_fuzz_state) ops[] = {
        { 3, "add_area", area_fuzz_op_add_area },
        { 1, "del_area", area_fuzz_op_del_area },
        { 4, "bool", area_fuzz_op_bool },
        { 3, "edit_curve", area_fuzz_op_edit_curve },
        { 4, "add_op", area_fuzz_op_add_op },
        { 4, "toggle_move", area_fuzz_op_toggle_and_move },
        { 3, "portal", area_fuzz_op_portal },
        { 2, "resize", area_fuzz_op_resize },
    };

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(64);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        struct area_fuzz_state s = {
            .m = map_alloc((struct map_opts) { .name = str_lit("AreaFuzz") }),
            .hist = hist_alloc((struct hist_opts) {0}),
        };
        require_not_null(s.m);
        require_not_null(s.hist);
        struct map_level *lvl = map_active_level(s.m);
        s.level_id = lvl->id;
        s.layers[0] = lvl->layers.v[0].id;
        s.layers[1] = lvl->layers.v[lvl->layers.len > 1 ? 1 : 0].id;
        s.layers[2] = lvl->layers.v[lvl->layers.len > 2 ? 2 : 0].id;

        test_fuzz_steps(&fz, &s, ops, 12, 28, area_fuzz_check_invariants);

        hist_free(s.hist);
        map_free(s.m);
    }
}

static void t_map_area_brush_fuzz(void)
{
    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(64);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();

        size_t n_pts = test_fuzz_range(&fz, 1, 10);
        struct pt stroke[10];
        struct pt cur = make_pt(
                test_fuzz_f64(&fz, -12.0, 12.0),
                test_fuzz_f64(&fz, -12.0, 12.0));
        for (size_t i = 0; i < n_pts; ++i) {
            if (i > 0 && test_fuzz_chance(&fz, 1, 8)) {
                stroke[i] = stroke[i - 1];
                continue;
            }
            if (i > 0) {
                cur = make_pt(
                        cur.x + test_fuzz_f64(&fz, -5.0, 5.0),
                        cur.y + test_fuzz_f64(&fz, -5.0, 5.0));
            }
            stroke[i] = cur;
        }
        if (n_pts >= 4 && test_fuzz_bool(&fz)) stroke[n_pts - 1] = stroke[0];

        struct map_area_brush_opts opts = {
            .radius = test_fuzz_f64(&fz, map_brush_min_radius, 3.0),
            .roughness = test_fuzz_chance(&fz, 1, 2) ? test_fuzz_f64(&fz, 0.0, 1.0) : 0.0,
            .rdp_tol = test_fuzz_f64(&fz, 0.0, 0.03),
            .catmull_rom = false,
        };

        locus_cleanup(map_curve_arr_free) map_curve_arr r1 = {0};
        locus_cleanup(map_curve_arr_free) map_curve_arr r2 = {0};
        if (!map_area_shape_brush(stroke, n_pts, opts, &r1)) continue;
        expect(map_area_shape_brush(stroke, n_pts, opts, &r2));
        expect_eq(r1.len, r2.len);

        locus_cleanup(map_area_free) struct map_area brushed = map_area_default();
        for (size_t i = 0; i < r1.len; ++i) {
            expect(map_curve_eq(&r1.v[i], &r2.v[i]));
            expect(r1.v[i].closed && r1.v[i].pts.len >= 3 && map_curve_valid(&r1.v[i]));
            expect_ne(map_area_add_ring(&brushed, &r1.v[i]), map_area_ring_nil);
        }

        locus_cleanup(map_area_geom_free) struct map_area_geom geom = {0};
        expect(map_area_eval_geom(&brushed, 0.02, &geom));
        expect(!geom.has_error);

        // Apply multi-ring boolean against a base box
        locus_cleanup(map_area_free) struct map_area base = area_make_box(-8.0, -8.0, 8.0, 8.0);
        enum map_area_bool_op bop = (enum map_area_bool_op) test_fuzz_range(&fz, 0, 2);
        locus_cleanup(map_area_bool_result_free) struct map_area_bool_result res = {0};
        if (map_area_apply_bool_curves(&base, r1.v, r1.len, bop, nullptr, 0, 0.02, &res)) {
            expect_eq(res.status, map_area_bool_ok);
            expect(map_area_valid(&res.next));
            locus_cleanup(map_area_geom_free) struct map_area_geom rgeom = {0};
            expect(map_area_eval_geom(&res.next, 0.02, &rgeom));
        }
        else {
            expect(res.status == map_area_bool_empty || res.status == map_area_bool_overflow);
        }

        char err_buf[128] = {0};
        expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0UL);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case area_tests[] = {
    test_case(area_lifecycle_and_ops),
    test_case(area_shapes_and_eval),
    test_case(area_shape_brush),
    test_case(area_booleans),
    test_case(area_bool_regressions),
    test_case(area_bool_multi_ring),
    test_case(area_extruders_and_bake),
    test_case(area_scatter),
    test_case(area_scatter_contain),
    test_case(area_document_integration),
    test_fuzz_case(map_area_fuzz),
    test_fuzz_case(map_area_brush_fuzz),
};
