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
    p.host.seg_ix = seg_ix;
    p.host.seg_t = seg_t;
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
    expect_eq(map_portal_get_c(m, hpid)->host.seg_ix, 1U);
    expect_near(map_portal_get_c(m, hpid)->host.seg_t, 1.0 / 3.0, 1e-9);

    // Delete inserted vertex -> remaps back to (0, 0.5).
    expect(session_area_ring_del_vert(aid0, ring0, ins_ix));
    expect_eq(map_area_get_c(m, aid0)->rings.v[0].curve.pts.len, 4U);
    expect_eq(map_portal_get_c(m, hpid)->host.seg_ix, 0U);
    expect_near(map_portal_get_c(m, hpid)->host.seg_t, 0.5, 1e-9);
    session_undo();
    expect_eq(map_portal_get_c(m, hpid)->host.seg_ix, 1U);
    session_undo();
    expect_eq(map_portal_get_c(m, hpid)->host.seg_ix, 0U);
    expect_near(map_portal_get_c(m, hpid)->host.seg_t, 0.5, 1e-9);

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

    // Direct helper check for session_resolve_floor_border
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

    // 3. Wall area_op pick: rejects wall_end, resolves end_cap, cancel leaves unchanged
    expect(session_pick_begin_area_op(wop_id, asset_kind_wall));
    expect_eq(session_assets_ctx(), session_assets_ctx_wall);
    expect(!session_pick_preview_asset(id_wall_end));
    expect(session_pick_preview_asset(id_wall));
    expect(session_pick_area_op_asset(wop_id, &live_a, &live_b));
    expect_eq(live_a.asset_id, id_wall);
    expect_eq(live_b.asset_id, id_wall_end);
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

    expect(!session_pick_toggle_asset(id_path)); // Non-object rejected
    expect(session_pick_toggle_asset(id_chair));
    expect(session_pick_toggle_asset(id_table));
    expect(session_pick_has_asset(id_chair));
    expect(session_pick_has_asset(id_table));
    size_t plen = 0;
    const struct map_scatter_entry *pal = session_pick_palette(&plen);
    require_not_null(pal);
    expect_eq(plen, 2U);

    // Toggle remove chair
    expect(session_pick_toggle_asset(id_chair));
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

    // Empty palette apply clears palette cleanly
    expect(session_pick_begin_scatter_palette(sop_id));
    expect(session_pick_toggle_asset(id_chair));
    expect(session_pick_toggle_asset(id_table));
    expect(session_pick_can_apply());
    expect(session_pick_apply());
    expect_eq(map_area_op_get_c(m, sop_id, nullptr)->scatter.palette.len, 0U);
    session_undo();
    expect_eq(map_area_op_get_c(m, sop_id, nullptr)->scatter.palette.len, 2U);

    // 5. Auto-cancel on target deletion, level switch, and tool switch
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

    expect(session_set_active_level(lvl0));
    expect(session_pick_begin_area_op(pop_id, asset_kind_path));
    expect(session_pick_active());
    expect(session_del_area_op(pop_id));
    expect(!session_pick_active());

    session_test_end(&log);
}
