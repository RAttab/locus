/* area_render_test.c
   Rémi Attab (remi.attab@gmail.com), 21 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// area ring curve editing, wall snap & portal placement tests
// -----------------------------------------------------------------------------

static map_id area_test_add_rect(map_id lvl_id, struct pt a, struct pt b)
{
    struct map_area area = map_area_default();
    struct map_curve ring = {0};
    if (!expect(map_area_shape_rect(a, b, &ring))) return map_id_nil;
    if (!expect_ne(map_area_add_ring(&area, &ring), map_area_ring_nil)) {
        map_curve_free(&ring);
        return map_id_nil;
    }
    map_curve_free(&ring);
    map_id id = session_add_area(lvl_id, &area);
    map_area_free(&area);
    return id;
}

static void t_editor_area_curve_edit_and_wall_snap(void)
{
    editor_test_begin();
    editor_set_tool_ops(session_tool_path, &editor_curve_spy_ops);
    chrome_workspace_set_tool(session_tool_path, false);
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(8.0, 8.0));
    engine_step();

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);
    require_not_null(editor_curve_spy);
    struct editor_curve_edit *ce = &editor_curve_spy->ce;

    // 1. Bind a 3-vertex closed Area ring -> >= 3 vertex guard blocks deletion,
    //    inserting a 4th vertex succeeds, and deleting returns to 3.
    struct map_area tri = map_area_default();
    struct map_curve tri_c = { .closed = true };
    map_curve_push(&tri_c, make_pt(4.0, 4.0));
    map_curve_push(&tri_c, make_pt(8.0, 4.0));
    map_curve_push(&tri_c, make_pt(6.0, 8.0));
    uint32_t r1 = map_area_add_ring(&tri, &tri_c);
    map_curve_free(&tri_c);
    require(expect_ne(r1, map_area_ring_nil));

    struct map_curve hole_c = { .closed = true };
    map_curve_push(&hole_c, make_pt(5.5, 5.0));
    map_curve_push(&hole_c, make_pt(6.5, 5.0));
    map_curve_push(&hole_c, make_pt(6.0, 6.0));
    uint32_t r2 = map_area_add_ring(&tri, &hole_c);
    map_curve_free(&hole_c);
    require(expect_ne(r2, map_area_ring_nil));

    map_id area_id = session_add_area(lvl->id, &tri);
    map_area_free(&tri);
    require(expect_ne(area_id, map_id_nil));

    expect(editor_curve_bind_area_ring(ce, area_id, r1));
    expect_eq(ce->mode, editor_curve_edit);
    expect_eq(ce->entity_id, area_id);
    expect_eq(ce->ring_id, r1);
    expect_eq(editor_curve_edit_entity(), area_id);
    expect_eq(editor_curve_edit_ring(), r1);
    expect(ui_scope_is_active(chrome_scope_editor_curve_edit));

    // Delete on 3-vertex Area ring is blocked.
    ce->active = (struct editor_curve_hit) { .kind = editor_curve_hit_vert, .vert_ix = 0 };
    expect(!editor_curve_del_selected_vert(ce));
    expect_eq(map_area_ring_find_c(map_area_get_c(m, area_id), r1)->curve.pts.len, 3U);

    // Double-click segment 0 off-midpoint inserts vertex 4, then Delete drops back to 3.
    editor_curve_dblclick_at(editor_world_to_screen(make_pt(5.0, 4.0)));
    expect_eq(map_area_ring_find_c(map_area_get_c(m, area_id), r1)->curve.pts.len, 4U);
    expect(editor_curve_del_selected_vert(ce));
    expect_eq(map_area_ring_find_c(map_area_get_c(m, area_id), r1)->curve.pts.len, 3U);

    // Vertex drag on Area ring updates ring curve and self-snaps only skip active ring.
    struct editor_snap_pt sp_sib = editor_snap_curve_pt(
            m, make_pt(5.52, 5.02), area_id, 0, 64.0);
    expect(sp_sib.snapped_vert);
    expect_near(sp_sib.world.x, 5.5, 1e-9);
    expect_near(sp_sib.world.y, 5.0, 1e-9);

    struct pos v1_px = editor_world_to_screen(make_pt(8.0, 4.0));
    editor_drag_at(ev_button_left, v1_px, editor_world_to_screen(make_pt(9.0, 4.0)), ev_mods_nil);
    expect_near(map_area_ring_find_c(map_area_get_c(m, area_id), r1)->curve.pts.v[1].pos.x,
            9.0, 1e-6);

    editor_curve_clear(ce);
    expect(!ui_scope_is_active(chrome_scope_editor_curve_edit));
    editor_set_tool_ops(session_tool_path, nullptr);

    // 2. editor_find_wall_snap() snaps to Area Wall ops (ignoring Floor/Path ops & locked layers),
    //    and Portal tool places a portal hosted on that Area Wall op ring.
    map_id rect_area = area_test_add_rect(lvl->id, make_pt(10.0, 2.0), make_pt(14.0, 6.0));
    require(expect_ne(rect_area, map_id_nil));
    uint32_t rect_ring = map_area_get_c(m, rect_area)->rings.v[0].id;

    struct map_area_op fop = map_area_op_default(map_area_op_floor);
    map_id fop_id = session_add_area_op(rect_area, lvl->active_layer, &fop);
    map_area_op_free(&fop);
    require(expect_ne(fop_id, map_id_nil));

    // Snap misses when only Floor op exists.
    struct editor_wall_snap snap = {0};
    expect(!editor_find_wall_snap(m, make_pt(12.0, 2.05), 0.5, &snap));

    // Add Wall op -> editor_find_wall_snap returns wop_id and rect_ring.
    struct map_area_op wop = map_area_op_default(map_area_op_wall);
    map_id wop_id = session_add_area_op(rect_area, lvl->active_layer, &wop);
    map_area_op_free(&wop);
    require(expect_ne(wop_id, map_id_nil));

    expect(editor_find_wall_snap(m, make_pt(12.0, 2.05), 0.5, &snap));
    expect_eq(snap.wall_id, wop_id);
    expect_eq(snap.ring_id, rect_ring);
    expect_near(snap.smp.pos.x, 12.0, 1e-6);
    expect_near(snap.smp.pos.y, 2.0, 1e-6);

    // Locked layer excludes Area Wall op from wall snap.
    expect(session_set_layer_locked(lvl->active_layer, true));
    expect(!editor_find_wall_snap(m, make_pt(12.0, 2.05), 0.5, &snap));
    expect(session_set_layer_locked(lvl->active_layer, false));

    // Overlapping Wall ops on the same ring tie-break to the topmost render-order wall.
    struct map_area_op wop2 = map_area_op_default(map_area_op_wall);
    map_id wop2_id = session_add_area_op(rect_area, lvl->active_layer, &wop2);
    map_area_op_free(&wop2);
    require(expect_ne(wop2_id, map_id_nil));
    expect(editor_find_wall_snap(m, make_pt(12.0, 2.05), 0.5, &snap));
    expect_eq(snap.wall_id, wop2_id);

    // Portal tool places a portal onto the topmost Area Wall op ring.
    chrome_workspace_set_tool(session_tool_portal, false);
    engine_step();
    tools_test_click_pos(editor_world_to_screen(make_pt(12.0, 2.0)), ev_mods_nil, 1);
    require(expect_eq(lvl->portals.len, 1U));
    expect_eq(lvl->portals.v[0].host.id, wop2_id);
    expect_eq(lvl->portals.v[0].host.ring, rect_ring);

    editor_test_end();
}


// -----------------------------------------------------------------------------
// headless GL area rendering tests
// -----------------------------------------------------------------------------

static void area_test_write_tex(
        const char *root, const char *rel, uint32_t sz, struct rgba col)
{
    locus_cleanup(strbuf_free) struct strbuf p = {0};
    path_join(&p, make_str_cstr(root), make_str_cstr(rel));
    require(dir_create_all(path_parent(strbuf_str(&p))));

    locus_cleanup(image_free) struct image img = image_new(sz, sz);
    for (size_t i = 0; i < (size_t) sz * (size_t) sz; ++i)
        img.px[i] = col;
    locus_cleanup(image_buf_free) struct image_buf png = image_encode(
            &img, (struct image_opts) { .format = image_format_png, .lossless = true });
    require(png.data);
    test_write_file(test_loc_here(), strbuf_cstr(&p), png.data, png.len);
}

static void t_editor_area_cache_map_swap_and_asset_dims(void);

static void t_editor_area_headless_render(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_area_render_XXXXXX");
    require(tmp.ok);

    char root[PATH_MAX] = {0}, cfg[PATH_MAX] = {0}, cache[PATH_MAX] = {0};
    test_join_path(root, sizeof(root), tmp.path, "root");
    test_join_path(cfg, sizeof(cfg), tmp.path, "assets.cfg");
    test_join_path(cache, sizeof(cache), tmp.path, "cache");

    area_test_write_tex(root, "textures/terrain/wood_floor.png", 32, make_rgba(40, 170, 60, 255));
    area_test_write_tex(root, "textures/paths/floor_border.png", 32, make_rgba(220, 180, 40, 255));
    area_test_write_tex(root, "textures/walls/stone_wall.png", 32, make_rgba(210, 50, 50, 255));
    area_test_write_tex(root, "textures/paths/trim_path.png", 32, make_rgba(50, 120, 220, 255));
    area_test_write_tex(root, "textures/objects/crate.png", 256, make_rgba(220, 50, 220, 255));

    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(800, 600),
        .no_msaa = true,
    });
    test_stderr_clear();

    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = make_str_cstr(cfg),
        .cache_dir = make_str_cstr(cache),
        .default_root = make_str_cstr(root),
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));
    session_set_assets_db(db);

    editor_test_drain_tex(db, "fs:default/textures/terrain/wood_floor.png");
    editor_test_drain_tex(db, "fs:default/textures/paths/floor_border.png");
    editor_test_drain_tex(db, "fs:default/textures/walls/stone_wall.png");
    editor_test_drain_tex(db, "fs:default/textures/paths/trim_path.png");
    editor_test_drain_tex(db, "fs:default/textures/objects/crate.png");

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    session_set_grid(false);
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(7.5, 6.0));
    chrome_workspace_set_tool(session_tool_wall, false);
    engine_step();

    struct rect canvas = chrome_elem_rect(chrome_view_editor, str_lit("canvas"));
    locus_cleanup(image_free) struct image img_blank = engine_capture();

    // 1. Empty Area renders wireframe + wash in Area/Select tools, hidden in Wall tool.
    map_id empty_id = area_test_add_rect(lvl->id, make_pt(2.0, 2.0), make_pt(6.0, 5.0));
    require(expect_ne(empty_id, map_id_nil));
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    locus_cleanup(image_free) struct image img_wall_tool = engine_capture();
    expect(!editor_rects_differ(&img_blank, &img_wall_tool, canvas));

    chrome_workspace_set_tool(session_tool_area, false);
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    locus_cleanup(image_free) struct image img_area_tool = engine_capture();
    expect(editor_rects_differ(&img_blank, &img_area_tool, canvas));

    chrome_workspace_set_tool(session_tool_select, false);
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    locus_cleanup(image_free) struct image img_sel_tool = engine_capture();
    expect(editor_rects_differ(&img_blank, &img_sel_tool, canvas));

    // 2. Add Floor (+ border), Wall (+ hosted portal cutting wall), Path, and Scatter ops.
    struct map_area_op fop = map_area_op_default(map_area_op_floor);
    map_asset_ref_set(&fop.floor.asset,
            str_lit("fs:default/textures/terrain/wood_floor.png"), 32, 32);
    fop.floor.border.enabled = true;
    fop.floor.border.scale = 2.0;
    map_asset_ref_set(&fop.floor.border.asset,
            str_lit("fs:default/textures/paths/floor_border.png"), 32, 32);
    map_id fop_id = session_add_area_op(empty_id, lvl->active_layer, &fop);
    map_area_op_free(&fop);
    require(expect_ne(fop_id, map_id_nil));

    // Path op on a second area.
    map_id path_area = area_test_add_rect(lvl->id, make_pt(7.0, 2.0), make_pt(10.0, 5.0));
    require(expect_ne(path_area, map_id_nil));
    struct map_area_op pop = map_area_op_default(map_area_op_path);
    pop.path.scale = 1.5;
    map_asset_ref_set(&pop.path.asset,
            str_lit("fs:default/textures/paths/trim_path.png"), 32, 32);
    map_id pop_id = session_add_area_op(path_area, lvl->active_layer, &pop);
    map_area_op_free(&pop);
    require(expect_ne(pop_id, map_id_nil));

    // Wall op + hosted portal cutting wall on a third area.
    map_id wall_area = area_test_add_rect(lvl->id, make_pt(2.0, 7.0), make_pt(8.0, 10.0));
    require(expect_ne(wall_area, map_id_nil));
    struct map_area_op wop = map_area_op_default(map_area_op_wall);
    wop.wall.scale = 2.0;
    map_asset_ref_set(&wop.wall.asset,
            str_lit("fs:default/textures/walls/stone_wall.png"), 32, 32);
    map_id wop_id = session_add_area_op(wall_area, lvl->active_layer, &wop);
    map_area_op_free(&wop);
    require(expect_ne(wop_id, map_id_nil));

    uint32_t wall_ring = map_area_get_c(m, wall_area)->rings.v[0].id;
    struct map_portal ptl = map_portal_default();
    ptl.host.id = wop_id;
    ptl.host.ring = wall_ring;
    ptl.host.seg.ix = 0;
    ptl.host.seg.t = 0.5;
    ptl.cut.enabled = true;
    require(expect_ne(session_add_portal(lvl->active_layer, &ptl), map_id_nil));
    map_portal_free(&ptl);

    // Scatter op on a fourth area (high density so crates reliably populate interior).
    map_id scat_area = area_test_add_rect(lvl->id, make_pt(9.0, 6.0), make_pt(13.0, 10.0));
    require(expect_ne(scat_area, map_id_nil));
    struct map_area_op sop = map_area_op_default(map_area_op_scatter);
    sop.scatter.density = 4.0;
    sop.scatter.scale.min = 1.0;
    sop.scatter.scale.max = 1.0;
    struct map_scatter_entry se = { .weight = 1.0 };
    map_asset_ref_set(&se.asset,
            str_lit("fs:default/textures/objects/crate.png"), 256, 256);
    arr_push(&sop.scatter.palette, se);
    map_id sop_id = session_add_area_op(scat_area, lvl->active_layer, &sop);
    map_area_op_free(&sop);
    require(expect_ne(sop_id, map_id_nil));

    session_select_clear();
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    locus_cleanup(image_free) struct image img_ops = engine_capture();

    // Probe Floor interior (4, 3.5) -> green wood_floor; Border (2, 3.5) -> yellow floor_border;
    // Path edge (7, 3.5) -> blue trim_path; Wall edge (3.0, 7.0) -> red stone_wall;
    // Wall portal gap (5.0, 7.0) -> portal fill (not red wall).
    struct pos fl_p = editor_world_to_screen(make_pt(4.0, 3.5));
    struct rgba fl_px = *image_at(&img_ops, (uint32_t) fl_p.x, (uint32_t) fl_p.y);
    expect_gt(fl_px.g, 130);
    expect_lt(fl_px.r, 80);

    struct pos br_p = editor_world_to_screen(make_pt(2.0, 3.5));
    struct rgba br_px = *image_at(&img_ops, (uint32_t) br_p.x, (uint32_t) br_p.y);
    expect_gt(br_px.r, 170);
    expect_gt(br_px.g, 140);

    struct pos pa_p = editor_world_to_screen(make_pt(7.0, 3.5));
    struct rgba pa_px = *image_at(&img_ops, (uint32_t) pa_p.x, (uint32_t) pa_p.y);
    expect_gt(pa_px.b, 170);
    expect_lt(pa_px.r, 90);

    struct pos wa_p = editor_world_to_screen(make_pt(3.0, 7.0));
    struct rgba wa_px = *image_at(&img_ops, (uint32_t) wa_p.x, (uint32_t) wa_p.y);
    expect_gt(wa_px.r, 160);
    expect_lt(wa_px.g, 80);

    struct pos pg_p = editor_world_to_screen(make_pt(5.0, 7.0));
    struct rgba pg_px = *image_at(&img_ops, (uint32_t) pg_p.x, (uint32_t) pg_p.y);
    expect_lt(pg_px.r, 100);

    // Scatter region contains magenta crate pixels (r > 160, b > 160, g < 90).
    struct pos s0 = editor_world_to_screen(make_pt(9.0, 6.0));
    struct pos s1 = editor_world_to_screen(make_pt(13.0, 10.0));
    int sy0 = locus_bound(s0.y, 0, (int) img_ops.h - 1);
    int sy1 = locus_bound(s1.y, 0, (int) img_ops.h - 1);
    int sx0 = locus_bound(s0.x, 0, (int) img_ops.w - 1);
    int sx1 = locus_bound(s1.x, 0, (int) img_ops.w - 1);
    bool found_crate = false;
    for (int y = sy0; y <= sy1 && !found_crate; y += 4) {
        for (int x = sx0; x <= sx1; x += 4) {
            struct rgba px = *image_at(&img_ops, (uint32_t) x, (uint32_t) y);
            if (px.r > 160 && px.b > 160 && px.g < 90) { found_crate = true; break; }
        }
    }
    expect(found_crate);

    // 3. Highlight Tint wash (empty selection highlights active layer; selecting area highlights only it).
    session_set_highlight_active(true);
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    locus_cleanup(image_free) struct image img_hi_all = engine_capture();
    expect(editor_rects_differ(&img_ops, &img_hi_all, canvas));

    session_select_set(&empty_id, 1);
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    locus_cleanup(image_free) struct image img_hi_sel = engine_capture();
    struct rgba hi_fl_px = *image_at(&img_hi_sel, (uint32_t) fl_p.x, (uint32_t) fl_p.y);
    struct rgba hi_pa_px = *image_at(&img_hi_sel, (uint32_t) pa_p.x, (uint32_t) pa_p.y);
    expect(!rgba_eq(hi_fl_px, fl_px));
    expect(rgba_eq(hi_pa_px, pa_px));
    session_select_clear();
    session_set_highlight_active(false);

    // 4. Live-audition pick preview for Floor op & Scatter palette, then cancel.
    area_test_write_tex(root, "textures/terrain/alt_floor.png", 32, make_rgba(200, 120, 40, 255));
    expect(assets_db_scan_sync(db));
    editor_test_drain_tex(db, "fs:default/textures/terrain/alt_floor.png");
    expect(chrome_workspace_begin_area_op_pick(fop_id, asset_kind_floor));
    expect(session_pick_preview_asset(assets_uri_id(str_lit("fs:default/textures/terrain/alt_floor.png"))));
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    locus_cleanup(image_free) struct image img_pick_fl = engine_capture();
    struct rgba pfl_px = *image_at(&img_pick_fl, (uint32_t) fl_p.x, (uint32_t) fl_p.y);
    expect_gt(pfl_px.r, 150);
    expect_lt(pfl_px.b, 80);
    session_pick_cancel();
    engine_step();
    locus_cleanup(image_free) struct image img_pick_cancel = engine_capture();
    struct rgba rfl_px = *image_at(&img_pick_cancel, (uint32_t) fl_p.x, (uint32_t) fl_p.y);
    expect_gt(rfl_px.g, 130);
    expect_lt(rfl_px.r, 80);

    map_id empty_scat_area = area_test_add_rect(lvl->id, make_pt(10.0, 2.5), make_pt(13.5, 5.5));
    require(expect_ne(empty_scat_area, map_id_nil));
    struct map_area_op esop = map_area_op_default(map_area_op_scatter);
    esop.scatter.density = 4.0;
    esop.scatter.scale.min = 1.0;
    esop.scatter.scale.max = 1.0;
    map_id esop_id = session_add_area_op(empty_scat_area, lvl->active_layer, &esop);
    map_area_op_free(&esop);
    require(expect_ne(esop_id, map_id_nil));
    expect(chrome_workspace_begin_scatter_palette_pick(esop_id));
    expect(session_pick_toggle_asset(assets_uri_id(str_lit("fs:default/textures/objects/crate.png"))));
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    locus_cleanup(image_free) struct image img_pick_scat = engine_capture();
    struct pos es0 = editor_world_to_screen(make_pt(10.0, 2.5));
    struct pos es1 = editor_world_to_screen(make_pt(13.5, 5.5));
    int esy0 = locus_bound(es0.y, 0, (int) img_pick_scat.h - 1);
    int esy1 = locus_bound(es1.y, 0, (int) img_pick_scat.h - 1);
    int esx0 = locus_bound(es0.x, 0, (int) img_pick_scat.w - 1);
    int esx1 = locus_bound(es1.x, 0, (int) img_pick_scat.w - 1);
    bool found_pick_crate = false;
    for (int y = esy0; y <= esy1 && !found_pick_crate; y += 4) {
        for (int x = esx0; x <= esx1; x += 4) {
            struct rgba px = *image_at(&img_pick_scat, (uint32_t) x, (uint32_t) y);
            if (px.r > 160 && px.b > 160 && px.g < 90) { found_pick_crate = true; break; }
        }
    }
    expect(found_pick_crate);
    session_pick_cancel();

    // 5. Curve edit render of crossing sibling rings in Area renders without GL errors.
    editor_set_tool_ops(session_tool_path, &editor_curve_spy_ops);
    chrome_workspace_set_tool(session_tool_path, false);
    struct map_area cross_a = map_area_default();
    struct map_curve cr0 = {0}, cr1 = {0};
    require(map_area_shape_rect(make_pt(2.0, 2.0), make_pt(5.0, 5.0), &cr0));
    require(map_area_shape_rect(make_pt(4.0, 3.0), make_pt(7.0, 6.0), &cr1));
    uint32_t cr_id0 = map_area_add_ring(&cross_a, &cr0);
    require(expect_ne(map_area_add_ring(&cross_a, &cr1), map_area_ring_nil));
    map_curve_free(&cr0);
    map_curve_free(&cr1);
    map_id cross_id = session_add_area(lvl->id, &cross_a);
    map_area_free(&cross_a);
    require(expect_ne(cross_id, map_id_nil));
    require_not_null(editor_curve_spy);
    expect(editor_curve_bind_area_ring(&editor_curve_spy->ce, cross_id, cr_id0));
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    editor_curve_clear(&editor_curve_spy->ce);
    editor_set_tool_ops(session_tool_path, nullptr);

    // 6. In [Pick] mode on a selected Area, untargeted rings render neutral muted grey (not cyan).
    chrome_workspace_set_tool(session_tool_area, false);
    session_select_set(&path_area, 1);
    expect(session_set_area_op_target(pop_id, map_area_target_pick, nullptr, 0, str_lit("Clear Targets")));
    engine_step();
    chrome_workspace_set_area_pick(true);
    ev_inject_mouse(make_pos(0, 0), true);
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    locus_cleanup(image_free) struct image img_pick_ring = engine_capture();

    struct pos ring_edge = editor_world_to_screen(make_pt(8.5, 2.0));
    bool saw_ring_stroke = false;
    bool saw_cyan_leak = false;
    for (int dy = -2; dy <= 2; ++dy) {
        struct rgba px = *image_at(&img_pick_ring, (uint32_t) ring_edge.x, (uint32_t) (ring_edge.y + dy));
        if (px.r > 60 || px.g > 60 || px.b > 60) {
            saw_ring_stroke = true;
            if ((int) px.b > (int) px.r + 35) saw_cyan_leak = true;
        }
    }
    expect(saw_ring_stroke);
    expect(!saw_cyan_leak);
    chrome_workspace_set_area_pick(false);

    // 7. Adding >16 area extrusions across mesh cache realloc boundaries (8 -> 16 -> 32)
    //    must never invalidate the Area geometry pointer during rendering.
    map_id stress_area = area_test_add_rect(lvl->id, make_pt(1.0, 6.0), make_pt(4.0, 9.0));
    require(expect_ne(stress_area, map_id_nil));
    const enum map_area_op_kind kinds[4] = {
        map_area_op_floor, map_area_op_wall, map_area_op_path, map_area_op_scatter,
    };
    for (size_t i = 0; i < 18; ++i) {
        struct map_area_op xop = map_area_op_default(kinds[i % 4]);
        map_id xop_id = session_add_area_op(stress_area, lvl->active_layer, &xop);
        map_area_op_free(&xop);
        require(expect_ne(xop_id, map_id_nil));
        engine_step();
    }
    expect_eq(glad_glGetError(), editor_gl_no_error);

    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
    t_editor_area_cache_map_swap_and_asset_dims();
}

static void t_editor_area_cache_map_swap_and_asset_dims(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_area_dims_XXXXXX");
    require(tmp.ok);

    char root[PATH_MAX] = {0}, cfg[PATH_MAX] = {0}, cache[PATH_MAX] = {0};
    test_join_path(root, sizeof(root), tmp.path, "root");
    test_join_path(cfg, sizeof(cfg), tmp.path, "assets.cfg");
    test_join_path(cache, sizeof(cache), tmp.path, "cache");
    area_test_write_tex(root, "textures/paths/wide.png", 512, make_rgba(220, 40, 40, 255));
    area_test_write_tex(root, "textures/portals/wide_door.png", 512, make_rgba(40, 80, 220, 255));
    area_test_write_tex(root, "textures/terrain/wide_floor.png", 256, make_rgba(40, 180, 70, 255));
    area_test_write_tex(root, "objects/props/wide_scat.png", 256, make_rgba(220, 200, 40, 255));

    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(800, 600),
        .no_msaa = true,
    });
    test_stderr_clear();

    struct editor *ed = chrome_state(chrome_view_editor);
    require_not_null(ed);

    // 1. Finding 4: editor_cache_area_geom syncs c->last_map on map swap even with colliding (id, gen).
    struct map *ma = map_alloc((struct map_opts) {0});
    struct map *mb = map_alloc((struct map_opts) {0});
    require_not_null(ma);
    require_not_null(mb);

    struct map_area aa = map_area_default();
    struct map_curve ra = {0};
    require(map_area_shape_rect(make_pt(1.0, 1.0), make_pt(3.0, 3.0), &ra));
    require(expect_ne(map_area_add_ring(&aa, &ra), map_area_ring_nil));
    map_curve_free(&ra);
    map_id aa_id = map_add_area(ma, ma->active_level, &aa);
    map_area_free(&aa);
    require(expect_ne(aa_id, map_id_nil));

    struct map_area ab = map_area_default();
    struct map_curve rb = {0};
    require(map_area_shape_rect(make_pt(9.0, 9.0), make_pt(13.0, 13.0), &rb));
    require(expect_ne(map_area_add_ring(&ab, &rb), map_area_ring_nil));
    map_curve_free(&rb);
    map_id ab_id = map_add_area(mb, mb->active_level, &ab);
    map_area_free(&ab);
    require(expect_ne(ab_id, map_id_nil));

    const struct map_area *area_a = map_area_get_c(ma, aa_id);
    const struct map_area *area_b = map_area_get_c(mb, ab_id);
    require_not_null(area_a);
    require_not_null(area_b);
    expect_eq(area_a->id, area_b->id);
    expect_eq(area_a->gen, area_b->gen);

    const struct map_area_geom *ga = editor_cache_area_geom(
            ed, ma, area_a, editor_curve_canvas_tol);
    require_not_null(ga);
    expect_near(ga->bounds.x0, 1.0, 1e-6);
    expect_near(ga->bounds.x1, 3.0, 1e-6);

    const struct map_area_geom *gb = editor_cache_area_geom(
            ed, mb, area_b, editor_curve_canvas_tol);
    require_not_null(gb);
    expect_near(gb->bounds.x0, 9.0, 1e-6);
    expect_near(gb->bounds.x1, 13.0, 1e-6);
    map_free(ma);
    map_free(mb);

    // 2. Finding 5: editor_ref_fill_dims applied before build/cutout and cache invalidates on dims resolution.
    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = make_str_cstr(cfg),
        .cache_dir = make_str_cstr(cache),
        .default_root = make_str_cstr(root),
    });
    require_not_null(db);
    session_set_assets_db(db);

    struct map *m = session_map();
    require_not_null(m);
    if (m->grid.w < 16 || m->grid.h < 16)
        require(session_resize_map(0, 0, 16 - m->grid.w, 16 - m->grid.h));
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    struct map_path path = map_path_default();
    map_curve_push(&path.curve, make_pt(2.0, 2.0));
    map_curve_push(&path.curve, make_pt(10.0, 2.0));
    map_asset_ref_set(&path.style.asset, str_lit("fs:default/textures/paths/wide.png"), 0, 0);
    map_id path_id = session_add_path(lvl->active_layer, &path);
    map_path_free(&path);
    require(expect_ne(path_id, map_id_nil));

    struct map_wall wall = map_wall_default();
    map_curve_push(&wall.curve, make_pt(2.0, 6.0));
    map_curve_push(&wall.curve, make_pt(10.0, 6.0));
    map_asset_ref_set(&wall.style.asset, str_lit("fs:default/textures/paths/wide.png"), 0, 0);
    map_id wall_id = session_add_wall(lvl->active_layer, &wall);
    map_wall_free(&wall);
    require(expect_ne(wall_id, map_id_nil));

    struct map_portal ptl = map_portal_default();
    ptl.host.id = wall_id;
    ptl.host.seg = (struct map_seg_pos) { .ix = 0, .t = 0.5 };
    ptl.cut.enabled = true;
    map_asset_ref_set(&ptl.asset, str_lit("fs:default/textures/portals/wide_door.png"), 0, 0);
    require(expect_ne(session_add_portal(lvl->active_layer, &ptl), map_id_nil));
    map_portal_free(&ptl);

    map_id area_id = area_test_add_rect(lvl->id, make_pt(2.0, 9.0), make_pt(10.0, 12.0));
    require(expect_ne(area_id, map_id_nil));
    struct map_area_op afop = map_area_op_default(map_area_op_floor);
    map_asset_ref_set(&afop.floor.asset, str_lit("fs:default/textures/terrain/wide_floor.png"), 0, 0);
    map_id afop_id = session_add_area_op(area_id, lvl->active_layer, &afop);
    map_area_op_free(&afop);
    require(expect_ne(afop_id, map_id_nil));

    struct map_area_op apop = map_area_op_default(map_area_op_path);
    map_asset_ref_set(&apop.path.asset, str_lit("fs:default/textures/paths/wide.png"), 0, 0);
    map_id apop_id = session_add_area_op(area_id, lvl->active_layer, &apop);
    map_area_op_free(&apop);
    require(expect_ne(apop_id, map_id_nil));

    struct map_area_op asop = map_area_op_default(map_area_op_scatter);
    asop.scatter.density = 2.0;
    struct map_scatter_entry se = { .weight = 1.0 };
    map_asset_ref_set(&se.asset, str_lit("fs:default/objects/props/wide_scat.png"), 0, 0);
    arr_push(&asop.scatter.palette, se);
    map_id asop_id = session_add_area_op(area_id, lvl->active_layer, &asop);
    map_area_op_free(&asop);
    require(expect_ne(asop_id, map_id_nil));

    session_set_zoom(1.0);
    session_set_cam_center(make_pt(6.0, 7.0));
    session_set_grid(false);
    session_set_lighting(false);
    engine_step();

    // Before scan: fallback width = 0.25 -> (6.0, 2.5) is outside path; fallback portal = 1.0
    // -> wall at (5.25, 6.0) is NOT cut out. After scan: 512px -> 2.0 cells wide -> covered/cut.
    struct pos path_off = editor_world_to_screen(make_pt(6.0, 2.5));
    struct pos wall_cut = editor_world_to_screen(make_pt(5.25, 6.0));
    locus_cleanup(image_free) struct image img0 = engine_capture();
    struct rgba p0 = *image_at(&img0, (uint32_t) path_off.x, (uint32_t) path_off.y);
    struct rgba w0 = *image_at(&img0, (uint32_t) wall_cut.x, (uint32_t) wall_cut.y);
    expect_lt(p0.r, 90);
    expect_gt(w0.r, 140);

    // Scan assets in-place (without emitting session_topic_catalog) -> db_gen + dims invalidate cache.
    require(assets_db_scan_sync(db));
    editor_test_drain_tex(db, "fs:default/textures/paths/wide.png");
    editor_test_drain_tex(db, "fs:default/textures/portals/wide_door.png");
    editor_test_drain_tex(db, "fs:default/textures/terrain/wide_floor.png");
    editor_test_drain_tex(db, "fs:default/objects/props/wide_scat.png");
    engine_step();

    locus_cleanup(image_free) struct image img1 = engine_capture();
    struct rgba p1 = *image_at(&img1, (uint32_t) path_off.x, (uint32_t) path_off.y);
    struct rgba w1 = *image_at(&img1, (uint32_t) wall_cut.x, (uint32_t) wall_cut.y);
    expect_gt(p1.r, 150);
    expect_lt(w1.r, 90);

    // Verify AreaOp cache entries also picked up resolved (256, 256) dims.
    struct htable_ret hr_f = htable_get(&ed->cache.index, afop_id);
    struct htable_ret hr_p = htable_get(&ed->cache.index, apop_id);
    struct htable_ret hr_s = htable_get(&ed->cache.index, asop_id);
    require(hr_f.ok && hr_p.ok && hr_s.ok);
    expect_ne(ed->cache.entries.v[hr_f.value - 1U].gen.dims, 0ULL);
    expect_ne(ed->cache.entries.v[hr_p.value - 1U].gen.dims, 0ULL);
    expect_ne(ed->cache.entries.v[hr_s.value - 1U].gen.dims, 0ULL);

    expect_eq(glad_glGetError(), editor_gl_no_error);
    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
}
