/* areas_test.c
   Rémi Attab (remi.attab@gmail.com), 21 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct map_area session_test_make_rect_area(
        struct pt a, struct pt b, map_id floor_layer, map_id wall_layer)
{
    struct map_area area = map_area_default();
    strbuf_set_cstr(&area.name, "Hall");
    area.roofed = true;
    area.origin = a;

    struct map_curve rect = {0};
    bool ok = map_area_shape_rect(a, b, &rect);
    assert(ok);
    uint32_t rid = map_area_add_ring(&area, &rect);
    assert(rid != map_area_ring_nil);
    map_curve_free(&rect);

    if (floor_layer) {
        struct map_area_op fop = map_area_op_default(map_area_op_floor);
        fop.layer_id = floor_layer;
        map_asset_ref_set(&fop.floor.asset, str_lit("fs:d/floor.png"), 256, 256);
        arr_push(&area.ops, fop);
    }
    if (wall_layer) {
        struct map_area_op wop = map_area_op_default(map_area_op_wall);
        wop.layer_id = wall_layer;
        map_asset_ref_set(&wop.wall.asset, str_lit("fs:d/wall.png"), 256, 64);
        arr_push(&area.ops, wop);
    }
    return area;
}

static struct map_portal session_test_make_area_portal(
        map_id wall_op_id, uint32_t ring_id, uint32_t seg_ix, double seg_t, struct str uri)
{
    struct map_portal p = map_portal_default();
    p.host.id = wall_op_id;
    p.host.ring = ring_id;
    p.host.seg.ix = seg_ix;
    p.host.seg.t = seg_t;
    if (uri.len) map_asset_ref_set(&p.asset, uri, 64, 32);
    return p;
}

static bool session_test_layer_has_item(const struct map *m, map_id layer_id, map_id id)
{
    const struct map_layer *l = map_layer_c(m, layer_id, nullptr);
    if (!l) return false;
    for (size_t i = 0; i < l->items.len; ++i) {
        if (l->items.v[i] == id) return true;
    }
    return false;
}


// -----------------------------------------------------------------------------
// area CRUD, selection, curves, booleans & undo/redo
// -----------------------------------------------------------------------------

static void t_session_areas_crud_and_booleans(void)
{
    struct session_test_log log = {0};
    session_test_begin(&log, str_nil());

    struct map *m = session_map();
    map_id lvl0 = m->active_level;
    const struct map_level *lvl = map_level_c(m, lvl0);
    map_id lyr0 = lvl->layers.v[0].id;
    map_id lyr1 = lvl->layers.v[1].id;

    // 1. Add Area on lvl0 + selection (layer-independent!) + off-level rejection.
    struct map_area src = session_test_make_rect_area(
            make_pt(2.0, 2.0), make_pt(10.0, 8.0), lyr0, lyr1);
    map_id aid0 = session_add_area(lvl0, &src);
    map_area_free(&src);
    require(expect_ne(aid0, map_id_nil));
    expect(map_validate(m));

    const struct map_area *a0 = map_area_get_c(m, aid0);
    require_not_null(a0);
    expect_eq(a0->ops.len, 2U);
    uint32_t ring0 = a0->rings.v[0].id;
    map_id fop_id = a0->ops.v[0].id;
    map_id wop_id = a0->ops.v[1].id;

    // Add second level + area on lvl1 to verify active-level selection filtering.
    map_id lvl1 = session_add_level(str_lit("Upper"), 1);
    require(expect_ne(lvl1, map_id_nil));
    map_id lyr_up = map_level_c(m, lvl1)->active_layer;
    struct map_area src_up = session_test_make_rect_area(
            make_pt(0.0, 0.0), make_pt(4.0, 4.0), lyr_up, map_id_nil);
    map_id aid_up = session_add_area(lvl1, &src_up);
    map_area_free(&src_up);
    require(expect_ne(aid_up, map_id_nil));

    expect(session_set_active_level(lvl0));
    map_id sel_in[3] = { aid0, aid_up, lyr0 };
    session_select_set(sel_in, array_len(sel_in));
    expect_eq(session_select_count(), 1U);
    expect(session_is_selected(aid0));
    expect(!session_is_selected(aid_up));
    expect(!session_is_selected(lyr0));
    expect_eq(session_select_common_kind(), map_kind_area);

    // 2. Area props (name, roofed) + undo/redo.
    expect(session_set_area_props(aid0, str_lit("Great Hall"), false));
    expect_str_eq(strbuf_cstr(&map_area_get_c(m, aid0)->name), "Great Hall");
    expect(!map_area_get_c(m, aid0)->roofed);
    session_undo();
    expect_str_eq(strbuf_cstr(&map_area_get_c(m, aid0)->name), "Hall");
    expect(map_area_get_c(m, aid0)->roofed);
    session_redo();
    expect_str_eq(strbuf_cstr(&map_area_get_c(m, aid0)->name), "Great Hall");

    // 3. Hosted portal on wall_op + ring curve coalesced edit + vert insert/del remap.
    struct map_portal hp_src = session_test_make_area_portal(
            wop_id, ring0, 0, 0.5, str_lit("fs:d/door.png"));
    map_id hpid = session_add_portal(lyr0, &hp_src);
    map_portal_free(&hp_src);
    require(expect_ne(hpid, map_id_nil));
    expect_eq(map_portal_get_c(m, hpid)->layer_id, lyr1); // Synced to wop_id layer

    size_t h0 = hist_count(session_hist());
    struct map_curve rc1 = {0};
    struct map_curve rc2 = {0};
    require(map_area_shape_rect(make_pt(2.0, 2.0), make_pt(12.0, 8.0), &rc1));
    require(map_area_shape_rect(make_pt(2.0, 2.0), make_pt(14.0, 8.0), &rc2));
    expect(session_set_area_ring_curve(aid0, ring0, &rc1, str_lit("Resize Ring"), 501));
    expect(session_set_area_ring_curve(aid0, ring0, &rc2, str_lit("Resize Ring"), 501));
    map_curve_free(&rc1);
    map_curve_free(&rc2);
    expect_eq(hist_count(session_hist()), h0 + 1U);
    expect_near(map_area_get_c(m, aid0)->rings.v[0].curve.pts.v[1].pos.x, 14.0, 1e-9);
    session_undo();
    expect_near(map_area_get_c(m, aid0)->rings.v[0].curve.pts.v[1].pos.x, 10.0, 1e-9);
    session_redo();
    expect_near(map_area_get_c(m, aid0)->rings.v[0].curve.pts.v[1].pos.x, 14.0, 1e-9);

    // Insert vertex on seg 0 at t=0.25 -> portal at (0, 0.5) remaps to (1, 1/3).
    size_t ins_ix = 0;
    expect(session_area_ring_insert_vert(aid0, ring0, 0, 0.25, &ins_ix));
    expect_eq(ins_ix, 1U);
    expect_eq(map_area_get_c(m, aid0)->rings.v[0].curve.pts.len, 5U);
    expect_eq(map_portal_get_c(m, hpid)->host.seg.ix, 1U);
    expect_near(map_portal_get_c(m, hpid)->host.seg.t, 1.0 / 3.0, 1e-9);

    // Delete inserted vertex -> remaps back to (0, 0.5).
    expect(session_area_ring_del_vert(aid0, ring0, ins_ix));
    expect_eq(map_area_get_c(m, aid0)->rings.v[0].curve.pts.len, 4U);
    expect_eq(map_portal_get_c(m, hpid)->host.seg.ix, 0U);
    expect_near(map_portal_get_c(m, hpid)->host.seg.t, 0.5, 1e-9);
    session_undo();
    expect_eq(map_portal_get_c(m, hpid)->host.seg.ix, 1U);
    session_undo();
    expect_eq(map_portal_get_c(m, hpid)->host.seg.ix, 0U);
    expect_near(map_portal_get_c(m, hpid)->host.seg.t, 0.5, 1e-9);

    // Forbid deleting below 3 verts.
    expect(session_area_ring_del_vert(aid0, ring0, 3));
    expect_eq(map_area_get_c(m, aid0)->rings.v[0].curve.pts.len, 3U);
    expect(!session_area_ring_del_vert(aid0, ring0, 0));
    session_undo(); // Back to 4 verts
    expect_eq(map_area_get_c(m, aid0)->rings.v[0].curve.pts.len, 4U);

    // 4. Booleans: disjoint Union, inner Subtract hole, overlapping Subtract detaching portal, empty Subtract.
    struct map_curve isl2_c = {0};
    require(map_area_shape_rect(make_pt(20.0, 2.0), make_pt(26.0, 8.0), &isl2_c));
    expect_eq(session_area_apply_bool(aid0, &isl2_c, map_area_bool_union), map_area_bool_ok);
    map_curve_free(&isl2_c);
    expect_eq(map_area_get_c(m, aid0)->rings.len, 2U);
    expect(map_validate(m));

    struct map_curve hole_c = {0};
    require(map_area_shape_rect(make_pt(4.0, 4.0), make_pt(8.0, 6.0), &hole_c));
    expect_eq(session_area_apply_bool(aid0, &hole_c, map_area_bool_subtract), map_area_bool_ok);
    map_curve_free(&hole_c);
    expect_eq(map_area_get_c(m, aid0)->rings.len, 3U);
    expect(map_validate(m));

    // Cut away top edge of island 1 where hpid sits at (8, 2) -> hpid detaches to freestanding!
    struct map_curve cut_c = {0};
    require(map_area_shape_rect(make_pt(6.0, 1.0), make_pt(10.0, 4.0), &cut_c));
    expect_eq(session_area_apply_bool(aid0, &cut_c, map_area_bool_subtract), map_area_bool_ok);
    map_curve_free(&cut_c);
    const struct map_portal *hp_det = map_portal_get_c(m, hpid);
    require_not_null(hp_det);
    expect_eq(hp_det->host.id, map_id_nil);
    expect_eq(hp_det->host.ring, 0U);
    expect(session_test_layer_has_item(m, lyr1, hpid));
    expect(map_validate(m));

    // Undo restores exact pre-boolean rings AND re-attaches hpid out of lyr1->items!
    session_undo();
    const struct map_portal *hp_rest = map_portal_get_c(m, hpid);
    require_not_null(hp_rest);
    expect_eq(hp_rest->host.id, wop_id);
    expect_eq(hp_rest->host.ring, ring0);
    expect(!session_test_layer_has_item(m, lyr1, hpid));
    expect(map_validate(m));

    // Redo detaches again cleanly.
    session_redo();
    expect_eq(map_portal_get_c(m, hpid)->host.id, map_id_nil);
    expect(session_test_layer_has_item(m, lyr1, hpid));
    session_undo(); // Keep hpid hosted for subsequent tests

    // Empty subtract (subtracting everything) is rejected with zero mutation & no hist entry.
    size_t h_empty = hist_count(session_hist());
    struct map_curve wipe_c = {0};
    require(map_area_shape_rect(make_pt(0.0, 0.0), make_pt(30.0, 12.0), &wipe_c));
    expect_eq(session_area_apply_bool(aid0, &wipe_c, map_area_bool_subtract), map_area_bool_empty);
    map_curve_free(&wipe_c);
    expect_eq(hist_count(session_hist()), h_empty);
    expect_eq(map_area_get_c(m, aid0)->rings.len, 3U);

    // Avoid unused warning on fop_id
    expect_ne(fop_id, map_id_nil);

    session_test_end(&log);
}


// -----------------------------------------------------------------------------
// area op CRUD, target, reorder, detach, entity ops & del_layer
// -----------------------------------------------------------------------------

static void t_session_areas_ops_detach_and_layers(void)
{
    struct session_test_log log = {0};
    session_test_begin(&log, str_nil());

    struct map *m = session_map();
    map_id lvl0 = m->active_level;
    const struct map_level *lvl = map_level_c(m, lvl0);
    map_id lyr0 = lvl->layers.v[0].id;
    map_id lyr1 = lvl->layers.v[1].id;

    struct map_area src = session_test_make_rect_area(
            make_pt(2.0, 2.0), make_pt(8.0, 8.0), lyr0, lyr0);
    struct map_curve isl2 = {0};
    require(map_area_shape_rect(make_pt(12.0, 2.0), make_pt(18.0, 8.0), &isl2));
    uint32_t r2 = map_area_add_ring(&src, &isl2);
    map_curve_free(&isl2);

    map_id aid = session_add_area(lvl0, &src);
    map_area_free(&src);
    require(expect_ne(aid, map_id_nil));
    uint32_t r1 = map_area_get_c(m, aid)->rings.v[0].id;
    map_id fop_id = map_area_get_c(m, aid)->ops.v[0].id;
    map_id wop_id = map_area_get_c(m, aid)->ops.v[1].id;

    // Add path op + scatter op
    struct map_area_op pop_src = map_area_op_default(map_area_op_path);
    map_asset_ref_set(&pop_src.path.asset, str_lit("fs:d/path.png"), 256, 64);
    map_id pop_id = session_add_area_op(aid, lyr0, &pop_src);
    map_area_op_free(&pop_src);
    require(expect_ne(pop_id, map_id_nil));

    struct map_area_op sop_src = map_area_op_default(map_area_op_scatter);
    map_id sop_id = session_add_area_op(aid, lyr0, &sop_src);
    map_area_op_free(&sop_src);
    require(expect_ne(sop_id, map_id_nil));

    // Add hosted portal on wall_op
    struct map_portal hp_src = session_test_make_area_portal(
            wop_id, r1, 0, 0.5, str_lit("fs:d/door.png"));
    map_id hpid = session_add_portal(lyr0, &hp_src);
    map_portal_free(&hp_src);
    require(expect_ne(hpid, map_id_nil));

    // Coalescing op props edit
    size_t h_p0 = hist_count(session_hist());
    struct map_area_op w_val = map_area_op_clone(map_area_op_get_c(m, wop_id, nullptr));
    w_val.wall.scale = 1.5;
    expect(session_set_area_op_props(wop_id, &w_val, str_lit("Wall Scale"), 301));
    w_val.wall.scale = 2.0;
    expect(session_set_area_op_props(wop_id, &w_val, str_lit("Wall Scale"), 301));
    map_area_op_free(&w_val);
    expect_eq(hist_count(session_hist()), h_p0 + 1U);
    expect_near(map_area_op_get_c(m, wop_id, nullptr)->wall.scale, 2.0, 1e-9);

    // Target [All | Pick] edit + undo
    expect(session_set_area_op_target(wop_id, map_area_target_pick, &r1, 1, str_lit("Pick Ring")));
    expect_eq(map_area_op_get_c(m, wop_id, nullptr)->target.mode, map_area_target_pick);
    expect_eq(map_area_op_get_c(m, wop_id, nullptr)->target.ring_ids.len, 1U);
    expect(map_area_op_targets_ring(map_area_op_get_c(m, wop_id, nullptr), r1));
    expect(!map_area_op_targets_ring(map_area_op_get_c(m, wop_id, nullptr), r2));
    session_undo();
    expect_eq(map_area_op_get_c(m, wop_id, nullptr)->target.mode, map_area_target_all);

    // Reorder ops + undo
    expect(session_move_area_op(sop_id, 0));
    expect_eq(map_area_get_c(m, aid)->ops.v[0].id, sop_id);
    session_undo();
    expect_eq(map_area_get_c(m, aid)->ops.v[3].id, sop_id);

    // Layer move on area_op cascades hosted portals; skips map_kind_area cleanly
    map_id lmv_ids[] = { aid, wop_id };
    expect(session_set_entities_layer(lmv_ids, 2, lyr1));
    expect_eq(map_entity_layer_id(m, wop_id), lyr1);
    expect_eq(map_entity_layer_id(m, hpid), lyr1);
    session_undo();
    expect_eq(map_entity_layer_id(m, wop_id), lyr0);
    expect_eq(map_entity_layer_id(m, hpid), lyr0);

    // Detach returns false for floor & scatter
    expect(!session_detach_area_op(fop_id, nullptr));
    expect(!session_detach_area_op(sop_id, nullptr));

    // Detach wall_op -> creates 2 standalone walls on lyr0, re-anchors hpid to ring=0, deletes wop_id!
    map_id_arr baked_walls = {0};
    expect(session_detach_area_op(wop_id, &baked_walls));
    expect_eq(baked_walls.len, 2U);
    expect_null(map_area_op_get_c(m, wop_id, nullptr));
    expect_eq(map_portal_get_c(m, hpid)->host.id, baked_walls.v[0]);
    expect_eq(map_portal_get_c(m, hpid)->host.ring, 0U);
    expect(map_validate(m));
    arr_free(&baked_walls);

    // Undo detach restores wop_id + original portal host (host.id=wop_id, host.ring=r1) in 1 step!
    session_undo();
    expect_not_null(map_area_op_get_c(m, wop_id, nullptr));
    expect_eq(map_portal_get_c(m, hpid)->host.id, wop_id);
    expect_eq(map_portal_get_c(m, hpid)->host.ring, r1);
    expect(map_validate(m));

    // Detach path_op -> creates 2 standalone paths, deletes pop_id; undo restores pop_id!
    map_id_arr baked_paths = {0};
    expect(session_detach_area_op(pop_id, &baked_paths));
    expect_eq(baked_paths.len, 2U);
    expect_null(map_area_op_get_c(m, pop_id, nullptr));
    expect(map_validate(m));
    arr_free(&baked_paths);
    session_undo();
    expect_not_null(map_area_op_get_c(m, pop_id, nullptr));
    expect(map_validate(m));

    // session_del_area_op cascades hosted portal in 1 undo step and restores exact op_ix + portal!
    expect(session_del_area_op(wop_id));
    expect_null(map_area_op_get_c(m, wop_id, nullptr));
    expect_null(map_portal_get_c(m, hpid));
    expect(map_validate(m));
    session_undo();
    expect_eq(map_area_get_c(m, aid)->ops.v[1].id, wop_id);
    expect_not_null(map_portal_get_c(m, hpid));
    expect(map_validate(m));

    // session_move_entities on Area shifts origin + all rings with coalescing & bit-exact undo.
    struct pt orig0 = map_area_get_c(m, aid)->origin;
    struct pt r0_p0 = map_area_get_c(m, aid)->rings.v[0].curve.pts.v[0].pos;
    size_t h_m0 = hist_count(session_hist());
    expect(session_move_entities(&aid, 1, 1.5, -0.5, 401));
    expect(session_move_entities(&aid, 1, 0.5, 1.5, 401));
    expect_eq(hist_count(session_hist()), h_m0 + 1U);
    expect_near(map_area_get_c(m, aid)->origin.x, orig0.x + 2.0, 1e-9);
    expect_near(map_area_get_c(m, aid)->rings.v[0].curve.pts.v[0].pos.x, r0_p0.x + 2.0, 1e-9);
    expect(map_validate(m));
    session_undo();
    expect_eq(map_area_get_c(m, aid)->origin.x, orig0.x);
    expect_eq(map_area_get_c(m, aid)->rings.v[0].curve.pts.v[0].pos.x, r0_p0.x);

    // session_del_entities on Area deletes Area + ops + hosted portals; undo restores all!
    expect(session_del_entities(&aid, 1));
    expect_null(map_area_get_c(m, aid));
    expect_null(map_area_op_get_c(m, wop_id, nullptr));
    expect_null(map_portal_get_c(m, hpid));
    expect(map_validate(m));
    session_undo();
    expect_not_null(map_area_get_c(m, aid));
    expect_not_null(map_area_op_get_c(m, wop_id, nullptr));
    expect_not_null(map_portal_get_c(m, hpid));
    expect(map_validate(m));

    // Reorder ops so aid has interleaved layers [wop(lyr0), fop(lyr1), pop(lyr0), sop(lyr0)],
    // then delete lyr0 -> keeps parent Area + fop_id alive, deletes wop/pop/sop + hpid,
    // and undo restores exact interleaved op_ix order & hpid!
    expect(session_move_area_op(wop_id, 0));
    expect(session_set_entities_layer(&fop_id, 1, lyr1));
    expect(session_del_layer(lyr0));
    expect_null(map_layer_c(m, lyr0, nullptr));
    expect_not_null(map_area_get_c(m, aid));
    expect_eq(map_area_get_c(m, aid)->ops.len, 1U);
    expect_eq(map_area_get_c(m, aid)->ops.v[0].id, fop_id);
    expect_null(map_portal_get_c(m, hpid));
    expect(map_validate(m));

    session_undo();
    expect_not_null(map_layer_c(m, lyr0, nullptr));
    expect_eq(map_area_get_c(m, aid)->ops.len, 4U);
    expect_eq(map_area_get_c(m, aid)->ops.v[0].id, wop_id);
    expect_eq(map_area_get_c(m, aid)->ops.v[1].id, fop_id);
    expect_eq(map_area_get_c(m, aid)->ops.v[2].id, pop_id);
    expect_eq(map_area_get_c(m, aid)->ops.v[3].id, sop_id);
    expect_not_null(map_portal_get_c(m, hpid));
    expect_eq(map_portal_get_c(m, hpid)->host.id, wop_id);
    expect(map_validate(m));

    session_test_end(&log);
}


// -----------------------------------------------------------------------------
// live-audition pick modes for area_op & scatter_palette
// -----------------------------------------------------------------------------

static void t_session_areas_pick_modes(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_session_area_pick_XXXXXX");
    require(tmp.ok);

    locus_cleanup(strbuf_free) struct strbuf cfg_p = {0};
    locus_cleanup(strbuf_free) struct strbuf cache_p = {0};
    locus_cleanup(strbuf_free) struct strbuf root_p = {0};
    path_join(&cfg_p, make_str_cstr(tmp.path), str_lit("assets.cfg"));
    path_join(&cache_p, make_str_cstr(tmp.path), str_lit("cache"));
    path_join(&root_p, make_str_cstr(tmp.path), str_lit("assets"));
    require(dir_create_all(strbuf_str(&cache_p)));
    require(dir_create_all(strbuf_str(&root_p)));

    // Material floor + border pair, plain floor, wall + wall_end pair, path, and 2 objects.
    session_test_write_png(test_loc_here(), strbuf_str(&root_p),
            "textures/materials/marble_tile.png", make_rgba(200, 200, 210, 255));
    session_test_write_png(test_loc_here(), strbuf_str(&root_p),
            "textures/materials/marble_border.png", make_rgba(140, 140, 150, 255));
    session_test_write_png(test_loc_here(), strbuf_str(&root_p),
            "textures/terrain/dirt_floor.png", make_rgba(110, 90, 70, 255));
    session_test_write_png(test_loc_here(), strbuf_str(&root_p),
            "textures/walls/stone_wall.png", make_rgba(120, 120, 130, 255));
    session_test_write_png(test_loc_here(), strbuf_str(&root_p),
            "textures/walls/stone_wall_end.png", make_rgba(130, 130, 140, 255));
    session_test_write_png(test_loc_here(), strbuf_str(&root_p),
            "textures/paths/cobble.png", make_rgba(100, 100, 100, 255));
    session_test_write_png(test_loc_here(), strbuf_str(&root_p),
            "textures/objects/chair.png", make_rgba(150, 100, 50, 255));
    session_test_write_png(test_loc_here(), strbuf_str(&root_p),
            "textures/objects/table.png", make_rgba(160, 110, 60, 255));

    asset_id id_marble = assets_uri_id(str_lit("fs:default/textures/materials/marble_tile.png"));
    asset_id id_marble_border = assets_uri_id(str_lit("fs:default/textures/materials/marble_border.png"));
    asset_id id_dirt = assets_uri_id(str_lit("fs:default/textures/terrain/dirt_floor.png"));
    asset_id id_wall = assets_uri_id(str_lit("fs:default/textures/walls/stone_wall.png"));
    asset_id id_wall_end = assets_uri_id(str_lit("fs:default/textures/walls/stone_wall_end.png"));
    asset_id id_path = assets_uri_id(str_lit("fs:default/textures/paths/cobble.png"));
    asset_id id_chair = assets_uri_id(str_lit("fs:default/textures/objects/chair.png"));
    asset_id id_table = assets_uri_id(str_lit("fs:default/textures/objects/table.png"));

    struct session_test_log log = {0};
    session_test_begin(&log, str_nil());
    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = strbuf_str(&cfg_p),
        .cache_dir = strbuf_str(&cache_p),
        .default_root = strbuf_str(&root_p),
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));
    session_set_assets_db(db);

    // Direct helper check for session_resolve_floor_border & plain wall without wall_end
    session_test_write_png(test_loc_here(), strbuf_str(&root_p),
            "textures/walls/plain_wall.png", make_rgba(90, 90, 100, 255));
    require(assets_db_scan_sync(db));
    asset_id id_plain_wall = assets_uri_id(str_lit("fs:default/textures/walls/plain_wall.png"));

    struct map_asset_ref border_ref = {0};
    expect(session_resolve_floor_border(id_marble, &border_ref));
    expect_eq(border_ref.asset_id, id_marble_border);
    expect(!session_resolve_floor_border(id_dirt, &border_ref));
    expect_eq(border_ref.asset_id, 0ULL);
    map_asset_ref_free(&border_ref);

    struct map *m = session_map();
    map_id lvl0 = m->active_level;
    map_id lyr0 = map_level_c(m, lvl0)->active_layer;

    struct map_area area_src = session_test_make_rect_area(
            make_pt(1.0, 1.0), make_pt(6.0, 6.0), lyr0, lyr0);
    map_id aid = session_add_area(lvl0, &area_src);
    map_area_free(&area_src);
    require(expect_ne(aid, map_id_nil));
    map_id fop_id = map_area_get_c(m, aid)->ops.v[0].id;
    map_id wop_id = map_area_get_c(m, aid)->ops.v[1].id;

    struct map_area_op pop_src = map_area_op_default(map_area_op_path);
    map_id pop_id = session_add_area_op(aid, lyr0, &pop_src);
    map_area_op_free(&pop_src);
    struct map_area_op sop_src = map_area_op_default(map_area_op_scatter);
    map_id sop_id = session_add_area_op(aid, lyr0, &sop_src);
    map_area_op_free(&sop_src);

    // 1. Validation rejections for session_pick_begin_area_op & scatter
    expect(!session_pick_begin_area_op(fop_id, asset_kind_wall));
    expect(!session_pick_begin_area_op(sop_id, asset_kind_object));
    expect(!session_pick_begin_scatter_palette(fop_id));

    // 2. Floor area_op pick: live preview resolves material border, bumps pick.gen, apply = 1 undo step
    expect(session_pick_begin_area_op(fop_id, asset_kind_floor));
    expect_eq(session_pick_kind(), session_pick_area_op);
    expect(session_picking_area_op(fop_id));
    expect(!session_picking_area_op(wop_id));
    expect_eq(session_assets_ctx(), session_assets_ctx_area);

    uint64_t g0 = session_pick_gen();
    expect(!session_pick_preview_asset(id_wall)); // Wrong kind rejected
    expect(session_pick_preview_asset(id_marble));
    expect_gt(session_pick_gen(), g0);

    struct map_asset_ref live_a = {0};
    struct map_asset_ref live_b = {0};
    expect(session_pick_area_op_asset(fop_id, &live_a, &live_b));
    expect_eq(live_a.asset_id, id_marble);
    expect_eq(live_b.asset_id, id_marble_border);
    map_asset_ref_free(&live_a);
    map_asset_ref_free(&live_b);

    size_t h_f0 = hist_count(session_hist());
    expect(session_pick_apply());
    expect(!session_pick_active());
    expect_eq(hist_count(session_hist()), h_f0 + 1U);
    expect_eq(map_area_op_get_c(m, fop_id, nullptr)->floor.asset.asset_id, id_marble);
    expect_eq(map_area_op_get_c(m, fop_id, nullptr)->floor.border.asset.asset_id, id_marble_border);

    // Non-material floor clears stale border on preview & apply; undo restores marble + border!
    expect(session_pick_begin_area_op(fop_id, asset_kind_floor));
    expect(session_pick_preview_asset(id_dirt));
    expect(session_pick_area_op_asset(fop_id, &live_a, &live_b));
    expect_eq(live_a.asset_id, id_dirt);
    expect_eq(live_b.asset_id, 0ULL);
    map_asset_ref_free(&live_a);
    map_asset_ref_free(&live_b);
    expect(session_pick_apply());
    expect_eq(map_area_op_get_c(m, fop_id, nullptr)->floor.asset.asset_id, id_dirt);
    expect_eq(map_area_op_get_c(m, fop_id, nullptr)->floor.border.asset.asset_id, 0ULL);
    session_undo();
    expect_eq(map_area_op_get_c(m, fop_id, nullptr)->floor.asset.asset_id, id_marble);
    expect_eq(map_area_op_get_c(m, fop_id, nullptr)->floor.border.asset.asset_id, id_marble_border);

    // 3. Wall area_op pick: rejects wall_end, resolves end_cap, clears end_cap on plain wall, cancel leaves unchanged
    expect(session_pick_begin_area_op(wop_id, asset_kind_wall));
    expect_eq(session_assets_ctx(), session_assets_ctx_wall);
    expect(!session_pick_preview_asset(id_wall_end));
    expect(session_pick_preview_asset(id_wall));
    expect(session_pick_area_op_asset(wop_id, &live_a, &live_b));
    expect_eq(live_a.asset_id, id_wall);
    expect_eq(live_b.asset_id, id_wall_end);
    map_asset_ref_free(&live_a);
    map_asset_ref_free(&live_b);
    expect(session_pick_preview_asset(id_plain_wall));
    expect(session_pick_area_op_asset(wop_id, &live_a, &live_b));
    expect_eq(live_a.asset_id, id_plain_wall);
    expect_eq(live_b.asset_id, 0ULL);
    expect(strbuf_empty(&live_b.uri));
    map_asset_ref_free(&live_a);
    map_asset_ref_free(&live_b);
    session_pick_cancel();
    expect(!session_pick_active());
    expect_ne(map_area_op_get_c(m, wop_id, nullptr)->wall.asset.asset_id, id_wall);

    // Path area_op pick: apply
    expect(session_pick_begin_area_op(pop_id, asset_kind_path));
    expect(!session_pick_can_apply());
    expect(session_pick_preview_asset(id_path));
    expect(session_pick_can_apply());
    expect(session_pick_apply());
    expect_eq(map_area_op_get_c(m, pop_id, nullptr)->path.asset.asset_id, id_path);

    // 4. Scatter palette pick: toggle add/remove, cancel, apply 1 undo step, empty palette apply
    expect(session_pick_begin_scatter_palette(sop_id));
    expect_eq(session_pick_kind(), session_pick_scatter_palette);
    expect(session_picking_area_op(sop_id));
    expect_eq(session_assets_ctx(), session_assets_ctx_object);
    expect(session_pick_can_apply()); // Even when empty

    uint64_t sg0 = session_pick_gen();
    expect(!session_pick_toggle_asset(id_path)); // Non-object rejected
    expect_eq(session_pick_gen(), sg0);
    expect(session_pick_toggle_asset(id_chair));
    uint64_t sg1 = session_pick_gen();
    expect_gt(sg1, sg0);
    expect(session_pick_toggle_asset(id_table));
    expect_gt(session_pick_gen(), sg1);
    expect(session_pick_has_asset(id_chair));
    expect(session_pick_has_asset(id_table));
    size_t plen = 0;
    const struct map_scatter_entry *pal = session_pick_palette(&plen);
    require_not_null(pal);
    expect_eq(plen, 2U);

    // Toggle remove chair
    uint64_t sg2 = session_pick_gen();
    expect(session_pick_toggle_asset(id_chair));
    expect_gt(session_pick_gen(), sg2);
    expect(!session_pick_has_asset(id_chair));
    expect(session_pick_has_asset(id_table));
    pal = session_pick_palette(&plen);
    expect_eq(plen, 1U);

    // Cancel reverts without touching op
    session_pick_cancel();
    expect_eq(map_area_op_get_c(m, sop_id, nullptr)->scatter.palette.len, 0U);

    // Begin again, add both, apply -> 1 undo step!
    size_t h_s0 = hist_count(session_hist());
    expect(session_pick_begin_scatter_palette(sop_id));
    expect(session_pick_toggle_asset(id_chair));
    expect(session_pick_toggle_asset(id_table));
    expect(session_pick_apply());
    expect_eq(hist_count(session_hist()), h_s0 + 1U);
    expect_eq(map_area_op_get_c(m, sop_id, nullptr)->scatter.palette.len, 2U);

    // Preserve existing weights & allow toggling off stale/missing entries
    struct map_area_op sop_w = map_area_op_clone(map_area_op_get_c(m, sop_id, nullptr));
    require(expect_eq(sop_w.scatter.palette.len, 2U));
    sop_w.scatter.palette.v[0].weight = 3.5;
    struct map_scatter_entry stale_e = { .weight = 1.0 };
    struct str stale_uri = str_lit("fs:default/textures/objects/deleted_prop.png");
    map_asset_ref_set(&stale_e.asset, stale_uri, 32, 32);
    arr_push(&sop_w.scatter.palette, stale_e);
    expect(session_set_area_op_props(sop_id, &sop_w, str_lit("Weighted Palette"), 0));
    map_area_op_free(&sop_w);

    asset_id id_stale = assets_uri_id(stale_uri);
    asset_id id_missing = assets_uri_id(str_lit("fs:default/textures/objects/never_added.png"));
    expect(session_pick_begin_scatter_palette(sop_id));
    expect(session_pick_has_asset(id_stale));
    expect(!session_pick_toggle_asset(id_missing));
    expect(session_pick_toggle_asset(id_stale));
    expect(!session_pick_has_asset(id_stale));
    expect(session_pick_toggle_asset(id_table));
    expect(session_pick_apply());
    const struct map_area_op *sop_after = map_area_op_get_c(m, sop_id, nullptr);
    require(expect_eq(sop_after->scatter.palette.len, 1U));
    expect_eq(sop_after->scatter.palette.v[0].asset.asset_id, id_chair);
    expect_near(sop_after->scatter.palette.v[0].weight, 3.5, 1e-9);

    // 5. Auto-cancel on target deletion, level switch, off-level rejection, and tool switch
    expect(session_pick_begin_area_op(fop_id, asset_kind_floor));
    expect(session_pick_active());
    session_set_tool(session_tool_wall);
    expect(!session_pick_active());

    map_id lvl1 = session_add_level(str_lit("Upper"), 1);
    require(expect_ne(lvl1, map_id_nil));
    expect(session_set_active_level(lvl0));
    expect(session_pick_begin_scatter_palette(sop_id));
    expect(session_pick_active());
    expect(session_set_active_level(lvl1));
    expect(!session_pick_active());
    expect(!session_pick_begin_area_op(fop_id, asset_kind_floor));
    expect(!session_pick_begin_scatter_palette(sop_id));

    expect(session_set_active_level(lvl0));
    expect(session_pick_begin_area_op(pop_id, asset_kind_path));
    expect(session_pick_active());
    expect(session_del_area_op(pop_id));
    expect(!session_pick_active());

    // 6. session_pick_apply() preserves scatter palette draft on apply failure (invalid bounds)
    //    and clears pick state when the target op no longer exists.
    {
        struct image big_img = image_new(256, 256);
        for (uint32_t i = 0; i < 256U * 256U; ++i) big_img.px[i] = make_rgba(90, 120, 150, 255);
        locus_cleanup(image_buf_free) struct image_buf big_png =
            image_encode(&big_img, (struct image_opts) { .format = image_format_png });
        image_free(&big_img);
        require(big_png.data != nullptr && big_png.len > 0);
        locus_cleanup(strbuf_free) struct strbuf big_path = {0};
        path_join(&big_path, strbuf_str(&root_p), str_lit("textures/objects/huge_statue.png"));
        test_write_file(test_loc_here(), strbuf_cstr(&big_path), big_png.data, big_png.len);
        require(assets_db_scan_sync(db));
        asset_id id_big = assets_uri_id(str_lit("fs:default/textures/objects/huge_statue.png"));

        struct map_area_op sop_ovf = map_area_op_default(map_area_op_scatter);
        sop_ovf.scatter.scale.min = 1.0;
        sop_ovf.scatter.scale.max = 1.5e308;
        map_id sop_ovf_id = session_add_area_op(aid, lyr0, &sop_ovf);
        map_area_op_free(&sop_ovf);
        require(expect_ne(sop_ovf_id, map_id_nil));

        expect(session_pick_begin_scatter_palette(sop_ovf_id));
        expect(session_pick_toggle_asset(id_big));
        expect(session_pick_has_asset(id_big));

        // hypot(1.5e308, 1.5e308) overflows to Inf -> apply fails, draft stays intact!
        expect(!session_pick_apply());
        expect(session_pick_active());
        expect_eq(session_pick_kind(), session_pick_scatter_palette);
        expect(session_pick_has_asset(id_big));
        size_t draft_len = 0;
        expect_not_null(session_pick_palette(&draft_len));
        expect_eq(draft_len, 1U);
        expect_eq(map_area_op_get_c(m, sop_ovf_id, nullptr)->scatter.palette.len, 0U);

        // If target op disappears underneath, session_pick_apply() fails AND clears pick state.
        require(map_del_area_op(m, sop_ovf_id));
        expect(!session_pick_apply());
        expect(!session_pick_active());
    }

    session_test_end(&log);
}

static void t_session_areas_regressions(void)
{
    struct session_test_log log = {0};
    session_test_begin(&log, str_nil());

    struct map *m = session_map();
    map_id lvl0 = m->active_level;
    const struct map_level *lvl = map_level_c(m, lvl0);
    map_id lyr0 = lvl->layers.v[0].id;
    map_id lyr1 = lvl->layers.v[1].id;

    // 1. Empty pick-target (direct & via boolean subtract) + props sync + del/detach/undo.
    struct map_area src = session_test_make_rect_area(
            make_pt(2.0, 2.0), make_pt(8.0, 8.0), lyr0, lyr0);
    struct map_curve isl2_c = {0};
    require(map_area_shape_rect(make_pt(12.0, 2.0), make_pt(18.0, 8.0), &isl2_c));
    uint32_t r2 = map_area_add_ring(&src, &isl2_c);
    map_curve_free(&isl2_c);

    map_id aid = session_add_area(lvl0, &src);
    map_area_free(&src);
    require(expect_ne(aid, map_id_nil));
    uint32_t r1 = map_area_get_c(m, aid)->rings.v[0].id;
    map_id fop_id = map_area_get_c(m, aid)->ops.v[0].id;
    map_id wop_id = map_area_get_c(m, aid)->ops.v[1].id;

    // Direct empty pick-target on fop_id + props edit + del_area_op + undo
    expect(session_set_area_op_target(fop_id, map_area_target_pick, nullptr, 0, str_lit("Empty Pick")));
    expect(map_validate(m));
    struct map_area_op f_props = map_area_op_clone(map_area_op_get_c(m, fop_id, nullptr));
    f_props.floor.scale = 2.0;
    expect(session_set_area_op_props(fop_id, &f_props, str_lit("Empty Pick Props"), 0));
    map_area_op_free(&f_props);
    expect(map_validate(m));
    expect(session_del_area_op(fop_id));
    expect(map_validate(m));
    session_undo();
    expect(map_validate(m));

    // Target wop_id exclusively to r2, then subtract r2 via boolean -> empty pick-target!
    expect(session_set_area_op_target(wop_id, map_area_target_pick, &r2, 1, str_lit("Pick R2")));
    struct map_curve wipe_r2 = {0};
    require(map_area_shape_rect(make_pt(11.0, 1.0), make_pt(19.0, 9.0), &wipe_r2));
    expect_eq(session_area_apply_bool(aid, &wipe_r2, map_area_bool_subtract), map_area_bool_ok);
    map_curve_free(&wipe_r2);
    expect_eq(map_area_op_get_c(m, wop_id, nullptr)->target.ring_ids.len, 0U);
    expect(map_validate(m));

    // Detach empty-pick wall_op -> 0 baked walls, deletes wop_id cleanly; undo restores!
    map_id_arr baked_empty = {0};
    expect(session_detach_area_op(wop_id, &baked_empty));
    expect_eq(baked_empty.len, 0U);
    expect_null(map_area_op_get_c(m, wop_id, nullptr));
    expect(map_validate(m));
    arr_free(&baked_empty);
    session_undo();
    expect_not_null(map_area_op_get_c(m, wop_id, nullptr));
    expect(map_validate(m));

    // del_entities(area) and del_layer(lyr0) with empty-pick ops + undo
    expect(session_del_entities(&aid, 1));
    expect(map_validate(m));
    session_undo();
    expect(map_validate(m));

    expect(session_del_layer(lyr0));
    expect(map_validate(m));
    session_undo();
    expect(map_validate(m));

    // Undo back to clean all-target 2-island state before portal exclusion tests
    session_undo(); // bool subtract r2
    session_undo(); // Pick R2
    expect_eq(map_area_get_c(m, aid)->rings.len, 2U);

    // 2. Excluding a ring hosting a portal detaches portal cleanly to freestanding (+ undo/detach).
    struct map_portal p1_src = session_test_make_area_portal(
            wop_id, r1, 0, 0.5, str_lit("fs:d/door.png"));
    map_id p1_id = session_add_portal(lyr0, &p1_src);
    map_portal_free(&p1_src);
    require(expect_ne(p1_id, map_id_nil));

    // Exclude r1 by targeting only r2 via session_set_area_op_target()
    expect(session_set_area_op_target(wop_id, map_area_target_pick, &r2, 1, str_lit("Exclude R1")));
    const struct map_portal *p1_det = map_portal_get_c(m, p1_id);
    require_not_null(p1_det);
    expect_eq(p1_det->host.id, map_id_nil);
    expect_eq(p1_det->host.ring, 0U);
    expect(session_test_layer_has_item(m, lyr0, p1_id));
    expect(map_validate(m));

    // Undo restores hosted anchor on (wop_id, r1) and removes from layer->items
    session_undo();
    expect_eq(map_portal_get_c(m, p1_id)->host.id, wop_id);
    expect_eq(map_portal_get_c(m, p1_id)->host.ring, r1);
    expect(!session_test_layer_has_item(m, lyr0, p1_id));
    expect(map_validate(m));

    // Also test direct session_set_area_op_props() excluding r1 + subsequent detach_area_op()
    struct map_area_op w_excl = map_area_op_clone(map_area_op_get_c(m, wop_id, nullptr));
    w_excl.target.mode = map_area_target_pick;
    arr_clear(&w_excl.target.ring_ids);
    arr_push(&w_excl.target.ring_ids, r2);
    expect(session_set_area_op_props(wop_id, &w_excl, str_lit("Exclude via Props"), 0));
    map_area_op_free(&w_excl);
    expect_eq(map_portal_get_c(m, p1_id)->host.id, map_id_nil);
    expect(session_test_layer_has_item(m, lyr0, p1_id));
    expect(map_validate(m));

    map_id_arr det_walls = {0};
    expect(session_detach_area_op(wop_id, &det_walls));
    expect_eq(det_walls.len, 1U);
    arr_free(&det_walls);
    expect_not_null(map_portal_get_c(m, p1_id));
    expect_eq(map_portal_get_c(m, p1_id)->host.id, map_id_nil);
    expect(map_validate(m));
    session_undo(); // detach
    session_undo(); // Exclude via Props
    expect_eq(map_portal_get_c(m, p1_id)->host.id, wop_id);
    expect(map_validate(m));

    // 3. Mixed-level session_del_entities() rejected without mutating sess.map or hist.
    map_id lvl1 = session_add_level(str_lit("Upper"), 1);
    require(expect_ne(lvl1, map_id_nil));
    map_id lyr_up = map_level_c(m, lvl1)->active_layer;
    struct map_path up_path = map_path_default();
    map_curve_push(&up_path.curve, make_pt(1.0, 1.0));
    map_curve_push(&up_path.curve, make_pt(3.0, 1.0));
    map_id up_pid = session_add_path(lyr_up, &up_path);
    map_path_free(&up_path);
    require(expect_ne(up_pid, map_id_nil));
    expect(session_set_active_level(lvl0));

    size_t h_mix = hist_count(session_hist());
    map_id mix_ids[2] = { aid, up_pid };
    expect(!session_del_entities(mix_ids, 2));
    expect_eq(hist_count(session_hist()), h_mix);
    expect_not_null(map_area_get_c(m, aid));
    expect_not_null(map_path_get_c(m, up_pid));
    expect(map_validate(m));

    // 4. Boolean portal remap onto a different surviving ring_id + ring_curve OOB remap.
    // Union r1 [2..8]x[2..8] with [6..10]x[2..8] -> replaces r1 with new ring_id > r1,
    // while p1 at (5, 2) on top edge remaps onto that new ring_id!
    struct map_curve ext_c = {0};
    require(map_area_shape_rect(make_pt(6.0, 2.0), make_pt(10.0, 8.0), &ext_c));
    expect_eq(session_area_apply_bool(aid, &ext_c, map_area_bool_union), map_area_bool_ok);
    map_curve_free(&ext_c);
    uint32_t new_rid = map_portal_get_c(m, p1_id)->host.ring;
    expect_eq(map_portal_get_c(m, p1_id)->host.id, wop_id);
    expect_ne(new_rid, map_id_nil);
    expect_ne(new_rid, r1);
    expect(map_validate(m));

    // Insert a vertex on new_rid and move p1 onto the last segment (seg_ix=4), then replace
    // new_rid with a 4-segment rect via session_set_area_ring_curve() (only_oob=true).
    size_t ins_v = 0;
    expect(session_area_ring_insert_vert(aid, new_rid, 3, 0.5, &ins_v));
    struct map_portal p1_move = map_portal_clone(map_portal_get_c(m, p1_id));
    p1_move.host.seg.ix = 4;
    p1_move.host.seg.t = 0.5;
    expect(session_set_portals_props(&p1_id, 1, &p1_move, str_lit("Move Portal Seg"), 0));
    map_portal_free(&p1_move);
    expect_eq(map_portal_get_c(m, p1_id)->host.seg.ix, 4U);

    struct map_curve rect4 = {0};
    require(map_area_shape_rect(make_pt(2.0, 2.0), make_pt(10.0, 8.0), &rect4));
    expect(session_set_area_ring_curve(aid, new_rid, &rect4, str_lit("Shrink Segs"), 0));
    map_curve_free(&rect4);
    expect_lt(map_portal_get_c(m, p1_id)->host.seg.ix, 4U);
    expect(map_validate(m));
    session_undo();
    expect_eq(map_portal_get_c(m, p1_id)->host.seg.ix, 4U);
    expect(map_validate(m));

    // 5. session_del_layer() with multiple areas and cross-layer moved area_ops.
    struct map_area src2 = session_test_make_rect_area(
            make_pt(20.0, 2.0), make_pt(26.0, 8.0), lyr0, lyr1);
    map_id aid2 = session_add_area(lvl0, &src2);
    map_area_free(&src2);
    require(expect_ne(aid2, map_id_nil));
    map_id fop2_id = map_area_get_c(m, aid2)->ops.v[0].id;
    map_id wop2_id = map_area_get_c(m, aid2)->ops.v[1].id;

    // Move fop_id on area 1 to lyr1, keep wop_id on lyr0; area 2 has fop2(lyr0) & wop2(lyr1).
    expect(session_set_entities_layer(&fop_id, 1, lyr1));
    expect(session_del_layer(lyr0));
    expect_null(map_layer_c(m, lyr0, nullptr));
    expect_not_null(map_area_get_c(m, aid));
    expect_not_null(map_area_get_c(m, aid2));
    expect_eq(map_area_get_c(m, aid)->ops.len, 1U);
    expect_eq(map_area_get_c(m, aid)->ops.v[0].id, fop_id);
    expect_eq(map_area_get_c(m, aid2)->ops.len, 1U);
    expect_eq(map_area_get_c(m, aid2)->ops.v[0].id, wop2_id);
    expect_null(map_portal_get_c(m, p1_id));
    expect(map_validate(m));

    session_undo();
    expect_not_null(map_layer_c(m, lyr0, nullptr));
    expect_eq(map_area_get_c(m, aid)->ops.len, 2U);
    expect_eq(map_area_get_c(m, aid)->ops.v[0].id, fop_id);
    expect_eq(map_area_get_c(m, aid)->ops.v[1].id, wop_id);
    expect_eq(map_area_get_c(m, aid2)->ops.len, 2U);
    expect_eq(map_area_get_c(m, aid2)->ops.v[0].id, fop2_id);
    expect_eq(map_area_get_c(m, aid2)->ops.v[1].id, wop2_id);
    expect_not_null(map_portal_get_c(m, p1_id));
    expect(map_validate(m));

    // 6. session_move_entities() overflow rejection on wide op bounds & hosted portal bounds,
    //    plus session_set_area_op_props() rejecting wall style changes that overflow portal bounds.
    {
        struct map_path p_mv = map_path_default();
        map_curve_push(&p_mv.curve, make_pt(1.0, 1.0));
        map_curve_push(&p_mv.curve, make_pt(4.0, 1.0));
        map_id pmv_id = session_add_path(lyr0, &p_mv);
        map_path_free(&p_mv);
        require(expect_ne(pmv_id, map_id_nil));

        struct map_area wide_src = session_test_make_rect_area(
                make_pt(0.0, 0.0), make_pt(10.0, 10.0), map_id_nil, lyr0);
        map_asset_ref_set(&wide_src.ops.v[0].wall.asset, str_lit("fs:d/w.png"), 256, 256);
        wide_src.ops.v[0].wall.join = path_join_bevel;
        wide_src.ops.v[0].wall.scale = 1.0e308; // thickness = 1e308, pad = 0.5e308
        map_id aid_wide = session_add_area(lvl0, &wide_src);
        map_area_free(&wide_src);
        require(expect_ne(aid_wide, map_id_nil));

        // Shift by dx=1.5e308: area bounds finite, op bounds overflow (1.5e308 + 0.5e308 = Inf).
        size_t h_mv0 = hist_count(session_hist());
        map_id mv_ids[2] = { pmv_id, aid_wide };
        expect(!session_move_entities(mv_ids, 2, 1.5e308, 0.0, 0));
        expect_eq(hist_count(session_hist()), h_mv0);
        expect_near(map_path_get_c(m, pmv_id)->curve.pts.v[0].pos.x, 1.0, 1e-9);
        expect_near(map_area_get_c(m, aid_wide)->origin.x, 0.0, 1e-9);
        expect(map_validate(m));

        // Hosted portal bounds validation on shifted rings AND wall style edits.
        struct map_area ptl_area = session_test_make_rect_area(
                make_pt(0.0, 0.0), make_pt(10.0, 10.0), map_id_nil, lyr0);
        map_asset_ref_set(&ptl_area.ops.v[0].wall.asset, str_lit("fs:d/w.png"), 256, 256);
        ptl_area.ops.v[0].wall.join = path_join_bevel;
        ptl_area.ops.v[0].wall.scale = 1.0;
        map_id aid_ptl = session_add_area(lvl0, &ptl_area);
        map_area_free(&ptl_area);
        require(expect_ne(aid_ptl, map_id_nil));
        uint32_t rid_ptl = map_area_get_c(m, aid_ptl)->rings.v[0].id;
        map_id wop_ptl = map_area_get_c(m, aid_ptl)->ops.v[0].id;

        struct map_portal off_ptl = session_test_make_area_portal(wop_ptl, rid_ptl, 0, 0.5, str_nil());
        off_ptl.host.offset = -1.65e308; // seg 0 n_left=(0,-1) -> center.y = +1.65e308
        map_id off_pid = session_add_portal(lyr0, &off_ptl);
        map_portal_free(&off_ptl);
        require(expect_ne(off_pid, map_id_nil));

        // Moving area by dy=+0.4e308 keeps area/op bounds finite but overflows portal center.y!
        size_t h_mv1 = hist_count(session_hist());
        map_id mv_ptl_ids[2] = { pmv_id, aid_ptl };
        expect(!session_move_entities(mv_ptl_ids, 2, 0.0, 0.4e308, 0));
        expect_eq(hist_count(session_hist()), h_mv1);
        expect_near(map_path_get_c(m, pmv_id)->curve.pts.v[0].pos.y, 1.0, 1e-9);
        expect_near(map_area_get_c(m, aid_ptl)->origin.y, 0.0, 1e-9);
        expect(map_validate(m));

        // Widening wall style keeps op bounds finite (pad=0.25e308) but overflows untextured
        // portal bounds (1.65e308 + 0.25e308 = 1.90e308 = Inf)!
        struct map_area_op w_wide = map_area_op_clone(map_area_op_get_c(m, wop_ptl, nullptr));
        w_wide.wall.scale = 0.5e308;
        expect(!session_set_area_op_props(wop_ptl, &w_wide, str_lit("Overflow Wall"), 0));
        map_area_op_free(&w_wide);
        expect_near(map_area_op_get_c(m, wop_ptl, nullptr)->wall.scale, 1.0, 1e-9);
        expect(map_validate(m));
    }

    // 7. .size_bytes accounting on area & area-op history commands.
    {
        struct hist_tree *h = session_hist();
        struct hist_node_info info = {0};

        // Add area with named ops + URIs
        struct map_area sa = session_test_make_rect_area(
                make_pt(30.0, 2.0), make_pt(36.0, 8.0), lyr0, lyr0);
        strbuf_set_cstr(&sa.name, "Sanctuary of the Long Memory Name");
        map_id sa_id = session_add_area(lvl0, &sa);
        map_area_free(&sa);
        require(expect_ne(sa_id, map_id_nil));
        require(hist_node_info(h, hist_current(h), &info));
        expect_gt(info.mem_bytes, 400U);

        // Area props rename accounts for both prev and next names
        expect(session_set_area_props(sa_id, str_lit("Updated Sanctuary Name With Extra Bytes"), false));
        require(hist_node_info(h, hist_current(h), &info));
        expect_gt(info.mem_bytes, 100U);

        // Ring curve edit accounts for prev + next curve pts & segs
        uint32_t sa_r0 = map_area_get_c(m, sa_id)->rings.v[0].id;
        expect(session_area_ring_insert_vert(sa_id, sa_r0, 0, 0.5, nullptr));
        require(hist_node_info(h, hist_current(h), &info));
        expect_gt(info.mem_bytes, 300U);

        // Area boolean accounts for prev + next rings/targets/portals
        struct map_curve sa_u = {0};
        require(map_area_shape_rect(make_pt(34.0, 2.0), make_pt(40.0, 8.0), &sa_u));
        expect_eq(session_area_apply_bool(sa_id, &sa_u, map_area_bool_union), map_area_bool_ok);
        map_curve_free(&sa_u);
        require(hist_node_info(h, hist_current(h), &info));
        expect_gt(info.mem_bytes, 400U);

        // Add scatter op with 8 palette entries + long URIs
        struct map_area_op sop = map_area_op_default(map_area_op_scatter);
        for (int i = 0; i < 8; ++i) {
            struct map_scatter_entry e = { .weight = 1.0 };
            map_asset_ref_set(&e.asset,
                    str_lit("fs:default/textures/objects/long_scatter_prop_asset_name.png"), 64, 64);
            arr_push(&sop.scatter.palette, e);
        }
        map_id sop_id = session_add_area_op(sa_id, lyr0, &sop);
        require(expect_ne(sop_id, map_id_nil));
        require(hist_node_info(h, hist_current(h), &info));
        size_t add_op_bytes = info.mem_bytes;
        expect_gt(add_op_bytes, 700U);

        // Edit op props accounts for both prev and next scatter palettes
        sop.scatter.density = 2.0;
        expect(session_set_area_op_props(sop_id, &sop, str_lit("Scatter Density"), 0));
        map_area_op_free(&sop);
        require(hist_node_info(h, hist_current(h), &info));
        expect_gt(info.mem_bytes, add_op_bytes + 400U);

        // Delete op accounts for op + hosted portal
        map_id sa_wop = map_area_get_c(m, sa_id)->ops.v[1].id;
        uint32_t sa_r1 = map_area_get_c(m, sa_id)->rings.v[0].id;
        struct map_portal sa_p = session_test_make_area_portal(
                sa_wop, sa_r1, 0, 0.5, str_lit("fs:default/textures/portals/ornate_iron_gate.png"));
        strbuf_set_cstr(&sa_p.name, "North Gate Portal");
        require(expect_ne(session_add_portal(lyr0, &sa_p), map_id_nil));
        map_portal_free(&sa_p);
        expect(session_del_area_op(sa_wop));
        require(hist_node_info(h, hist_current(h), &info));
        expect_gt(info.mem_bytes, 300U);
    }

    // 8. Rollback consistency on partial failure in area bool, area op props, ring edit & move.
    {
        struct hist_tree *h = session_hist();

        // 8a. Area boolean rollback: restore area rings FIRST, then restore applied portals.
        struct map_area rb_src = session_test_make_rect_area(
                make_pt(50.0, 2.0), make_pt(60.0, 10.0), map_id_nil, lyr0);
        map_id rb_aid = session_add_area(lvl0, &rb_src);
        map_area_free(&rb_src);
        require(expect_ne(rb_aid, map_id_nil));
        uint32_t rb_r0 = map_area_get_c(m, rb_aid)->rings.v[0].id;
        map_id rb_wop = map_area_get_c(m, rb_aid)->ops.v[0].id;

        struct map_portal pa_s = session_test_make_area_portal(rb_wop, rb_r0, 0, 0.3, str_lit("fs:d/a.png"));
        struct map_portal pb_s = session_test_make_area_portal(rb_wop, rb_r0, 0, 0.7, str_lit("fs:d/b.png"));
        map_id pa_id = session_add_portal(lyr0, &pa_s);
        map_id pb_id = session_add_portal(lyr0, &pb_s);
        map_portal_free(&pa_s);
        map_portal_free(&pb_s);
        require(pa_id != map_id_nil && pb_id != map_id_nil);

        struct map_curve cut = {0};
        require(map_area_shape_rect(make_pt(51.0, 1.0), make_pt(59.0, 5.0), &cut));
        expect_eq(session_area_apply_bool(rb_aid, &cut, map_area_bool_subtract), map_area_bool_ok);
        map_curve_free(&cut);
        expect_eq(map_portal_get_c(m, pa_id)->host.id, map_id_nil);
        expect_eq(map_portal_get_c(m, pb_id)->host.id, map_id_nil);
        uint32_t post_bool_ring = map_area_get_c(m, rb_aid)->rings.v[0].id;

        // Remove pb_id directly so hist_undo applies area snap + pa_id, then fails on pb_id!
        require(map_del_entity(m, pb_id));
        expect(!hist_undo(h, m));
        expect_eq(map_area_get_c(m, rb_aid)->rings.v[0].id, post_bool_ring);
        expect_eq(map_portal_get_c(m, pa_id)->host.id, map_id_nil);
        expect(session_test_layer_has_item(m, lyr0, pa_id));
        expect(map_validate(m));

        // 8b. Area op props rollback: exclude ring hosting 2 portals, delete 2nd, undo fails cleanly.
        struct map_area op_src = session_test_make_rect_area(
                make_pt(70.0, 2.0), make_pt(76.0, 8.0), map_id_nil, lyr0);
        struct map_curve op_r2c = {0};
        require(map_area_shape_rect(make_pt(80.0, 2.0), make_pt(86.0, 8.0), &op_r2c));
        uint32_t op_r2 = map_area_add_ring(&op_src, &op_r2c);
        map_curve_free(&op_r2c);
        map_id op_aid = session_add_area(lvl0, &op_src);
        map_area_free(&op_src);
        require(expect_ne(op_aid, map_id_nil));
        uint32_t op_r1 = map_area_get_c(m, op_aid)->rings.v[0].id;
        map_id op_wop = map_area_get_c(m, op_aid)->ops.v[0].id;

        struct map_portal qa_s = session_test_make_area_portal(op_wop, op_r1, 0, 0.3, str_lit("fs:d/a.png"));
        struct map_portal qb_s = session_test_make_area_portal(op_wop, op_r1, 0, 0.7, str_lit("fs:d/b.png"));
        map_id qa_id = session_add_portal(lyr0, &qa_s);
        map_id qb_id = session_add_portal(lyr0, &qb_s);
        map_portal_free(&qa_s);
        map_portal_free(&qb_s);
        require(qa_id != map_id_nil && qb_id != map_id_nil);

        expect(session_set_area_op_target(op_wop, map_area_target_pick, &op_r2, 1, str_lit("Only R2")));
        expect_eq(map_portal_get_c(m, qa_id)->host.id, map_id_nil);
        expect_eq(map_portal_get_c(m, qb_id)->host.id, map_id_nil);
        require(map_del_entity(m, qb_id));
        expect(!hist_undo(h, m));
        expect_eq(map_area_op_get_c(m, op_wop, nullptr)->target.mode, map_area_target_pick);
        expect_eq(map_portal_get_c(m, qa_id)->host.id, map_id_nil);
        expect(session_test_layer_has_item(m, lyr0, qa_id));
        expect(map_validate(m));

        // 8c. Area ring edit rollback: insert vertex remapping 2 portals, delete 2nd, undo fails cleanly.
        struct map_portal ra_s = session_test_make_area_portal(op_wop, op_r2, 0, 0.6, str_lit("fs:d/a.png"));
        struct map_portal rb_s2 = session_test_make_area_portal(op_wop, op_r2, 0, 0.8, str_lit("fs:d/b.png"));
        map_id ra_id = session_add_portal(lyr0, &ra_s);
        map_id rb_id2 = session_add_portal(lyr0, &rb_s2);
        map_portal_free(&ra_s);
        map_portal_free(&rb_s2);
        require(ra_id != map_id_nil && rb_id2 != map_id_nil);

        expect(session_area_ring_insert_vert(op_aid, op_r2, 0, 0.25, nullptr));
        uint32_t post_seg = map_portal_get_c(m, ra_id)->host.seg.ix;
        double post_t = map_portal_get_c(m, ra_id)->host.seg.t;
        expect_eq(post_seg, 1U);
        require(map_del_entity(m, rb_id2));
        expect(!hist_undo(h, m));
        expect_eq(map_area_ring_find_c(map_area_get_c(m, op_aid), op_r2)->curve.pts.len, 5U);
        expect_eq(map_portal_get_c(m, ra_id)->host.seg.ix, post_seg);
        expect_near(map_portal_get_c(m, ra_id)->host.seg.t, post_t, 1e-12);
        expect(map_validate(m));

        // 8d. Move entities rollback: move 2 paths, delete 2nd, undo fails & rolls back 1st cleanly.
        struct map_path ma_p = map_path_default();
        map_curve_push(&ma_p.curve, make_pt(1.0, 2.0));
        map_curve_push(&ma_p.curve, make_pt(4.0, 2.0));
        map_id ma_id = session_add_path(lyr0, &ma_p);
        map_id mb_id = session_add_path(lyr0, &ma_p);
        map_path_free(&ma_p);
        require(ma_id != map_id_nil && mb_id != map_id_nil);

        map_id m2[2] = { ma_id, mb_id };
        expect(session_move_entities(m2, 2, 5.0, 3.0, 0));
        expect_near(map_path_get_c(m, ma_id)->curve.pts.v[0].pos.x, 6.0, 1e-9);
        require(map_del_entity(m, mb_id));
        expect(!hist_undo(h, m));
        expect_near(map_path_get_c(m, ma_id)->curve.pts.v[0].pos.x, 6.0, 1e-9);
        expect_near(map_path_get_c(m, ma_id)->curve.pts.v[0].pos.y, 5.0, 1e-9);
        expect(map_validate(m));
    }

    session_test_end(&log);
}


// -----------------------------------------------------------------------------
// multi-ring booleans & brush curves undo/redo
// -----------------------------------------------------------------------------

static void t_session_areas_bool_curves(void)
{
    struct session_test_log log = {0};
    session_test_begin(&log, str_nil());

    struct map *m = session_map();
    map_id lvl0 = m->active_level;
    const struct map_level *lvl = map_level_c(m, lvl0);
    map_id lyr0 = lvl->layers.v[0].id;
    map_id lyr1 = lvl->layers.v[1].id;

    // Build brushed donut operand: outer ~[2..18]^2 \ hole ~[6..14]^2
    struct pt loop_pts[5] = {
        { 4.0, 4.0 }, { 16.0, 4.0 }, { 16.0, 16.0 }, { 4.0, 16.0 }, { 4.0, 4.0 },
    };
    locus_cleanup(map_curve_arr_free) map_curve_arr donut = {0};
    require(map_area_shape_brush(loop_pts, 5, (struct map_area_brush_opts) {
        .radius = 1.5, .roughness = 0.0, .rdp_tol = 0.01,
    }, &donut));
    require(expect_eq(donut.len, 2UL));

    // 1. Pillar [8..12]^2 inside donut hole with hosted portal
    struct map_area pil_src = session_test_make_rect_area(
            make_pt(8.0, 8.0), make_pt(12.0, 12.0), lyr0, lyr1);
    map_id pil_id = session_add_area(lvl0, &pil_src);
    map_area_free(&pil_src);
    require(expect_ne(pil_id, map_id_nil));
    uint32_t r_pil = map_area_get_c(m, pil_id)->rings.v[0].id;
    map_id pil_wop = map_area_get_c(m, pil_id)->ops.v[1].id;

    struct map_portal p_pil_s = session_test_make_area_portal(
            pil_wop, r_pil, 0, 0.5, str_lit("fs:d/door.png"));
    map_id p_pil = session_add_portal(lyr0, &p_pil_s);
    map_portal_free(&p_pil_s);
    require(expect_ne(p_pil, map_id_nil));

    // Reject invalid inputs without pushing history
    size_t h0 = hist_count(session_hist());
    expect_eq(session_area_apply_bool_curves(pil_id, nullptr, 0, map_area_bool_union),
            map_area_bool_invalid);
    expect_eq(session_area_apply_bool_curves(pil_id, donut.v, 0, map_area_bool_union),
            map_area_bool_invalid);
    expect_eq(session_area_apply_bool_curves(map_id_nil, donut.v, donut.len, map_area_bool_union),
            map_area_bool_invalid);
    expect_eq(session_area_apply_bool_curves(pil_id, donut.v, donut.len, map_area_bool_intersect),
            map_area_bool_empty);
    expect_eq(hist_count(session_hist()), h0);

    // Union brushed donut around pillar -> 3 rings, portal preserved, undo/redo exact
    expect_eq(session_area_apply_bool_curves(pil_id, donut.v, donut.len, map_area_bool_union),
            map_area_bool_ok);
    expect_eq(map_area_get_c(m, pil_id)->rings.len, 3U);
    expect_eq(map_portal_get_c(m, p_pil)->host.id, pil_wop);
    expect_eq(map_portal_get_c(m, p_pil)->host.ring, r_pil);
    expect(map_validate(m));

    session_undo();
    expect_eq(map_area_get_c(m, pil_id)->rings.len, 1U);
    expect_eq(map_portal_get_c(m, p_pil)->host.ring, r_pil);
    expect(map_validate(m));

    session_redo();
    expect_eq(map_area_get_c(m, pil_id)->rings.len, 3U);
    expect(map_validate(m));

    // 2. Large hall [0..20]^2 with portal on top edge -> Subtract donut cavern -> 3 rings, undo/redo
    struct map_area hall_src = session_test_make_rect_area(
            make_pt(0.0, 0.0), make_pt(20.0, 20.0), lyr0, lyr1);
    map_id hall_id = session_add_area(lvl0, &hall_src);
    map_area_free(&hall_src);
    require(expect_ne(hall_id, map_id_nil));
    uint32_t r_hall = map_area_get_c(m, hall_id)->rings.v[0].id;
    map_id hall_wop = map_area_get_c(m, hall_id)->ops.v[1].id;

    struct map_portal p_hall_s = session_test_make_area_portal(
            hall_wop, r_hall, 0, 0.5, str_lit("fs:d/gate.png"));
    map_id p_hall = session_add_portal(lyr0, &p_hall_s);
    map_portal_free(&p_hall_s);
    require(expect_ne(p_hall, map_id_nil));

    expect_eq(session_area_apply_bool_curves(hall_id, donut.v, donut.len, map_area_bool_subtract),
            map_area_bool_ok);
    expect_eq(map_area_get_c(m, hall_id)->rings.len, 3U);
    expect_eq(map_portal_get_c(m, p_hall)->host.id, hall_wop);
    expect_eq(map_portal_get_c(m, p_hall)->host.ring, r_hall);
    expect(map_validate(m));

    // Subtracting donut again from hall \ donut has nothing left to carve (still 3 rings);
    // undo back to [0..20]^2 then Intersect with donut -> 2 rings & detaches outer gate portal!
    session_undo();
    expect_eq(map_area_get_c(m, hall_id)->rings.len, 1U);

    expect_eq(session_area_apply_bool_curves(hall_id, donut.v, donut.len, map_area_bool_intersect),
            map_area_bool_ok);
    expect_eq(map_area_get_c(m, hall_id)->rings.len, 2U);
    expect_eq(map_portal_get_c(m, p_hall)->host.id, map_id_nil);
    expect(session_test_layer_has_item(m, lyr1, p_hall));
    expect(map_validate(m));

    session_undo();
    expect_eq(map_area_get_c(m, hall_id)->rings.len, 1U);
    expect_eq(map_portal_get_c(m, p_hall)->host.id, hall_wop);
    expect_eq(map_portal_get_c(m, p_hall)->host.ring, r_hall);
    expect(!session_test_layer_has_item(m, lyr1, p_hall));
    expect(map_validate(m));

    session_redo();
    expect_eq(map_area_get_c(m, hall_id)->rings.len, 2U);
    expect_eq(map_portal_get_c(m, p_hall)->host.id, map_id_nil);
    expect(map_validate(m));

    session_test_end(&log);
}
