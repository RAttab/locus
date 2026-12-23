/* prefab_test.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void prefab_test_write_prefab(
        struct test_loc loc, struct str dir, const char *file_name, const char *bundle_name)
{
    struct map_bundle b = {
        .name = strbuf_from(make_str_cstr(bundle_name)),
        .dim = { 2.0, 2.0 },
    };
    struct map_bundle_item it = {
        .local_id = 1,
        .kind = map_kind_object,
        .object = map_object_default(),
    };
    map_asset_ref_set(&it.object.asset, str_lit("fs:default/objects/crate.png"), 64, 64);
    arr_push(&b.items, it);

    locus_cleanup(image_free) struct image thumb = image_new(16, 16);
    for (size_t i = 0; i < 16U * 16U; ++i)
        thumb.px[i] = make_rgba(140, 110, 80, 255);
    locus_cleanup(image_buf_free) struct image_buf webp = image_encode(
            &thumb, (struct image_opts) { .format = image_format_webp, .lossless = true });
    require(webp.data);

    locus_cleanup(strbuf_free) struct strbuf path = {0};
    path_join(&path, dir, make_str_cstr(file_name));
    require(dir_create_all(dir));
    require(map_prefab_save(strbuf_str(&path), &b, webp.data, webp.len));
    (void) loc;
    map_bundle_free(&b);
}

static void prefab_test_write_png(
        struct test_loc loc, struct str base, const char *rel, struct rgba col)
{
    locus_cleanup(image_free) struct image img = image_new(32, 32);
    for (size_t i = 0; i < 32U * 32U; ++i) img.px[i] = col;
    locus_cleanup(image_buf_free) struct image_buf png = image_encode(
            &img, (struct image_opts) { .format = image_format_png, .lossless = true });
    require(png.data);

    locus_cleanup(strbuf_free) struct strbuf p = {0};
    path_join(&p, base, make_str_cstr(rel));
    require(dir_create_all(path_parent(strbuf_str(&p))));
    test_write_file(loc, strbuf_cstr(&p), png.data, png.len);
}


// -----------------------------------------------------------------------------
// tests
// -----------------------------------------------------------------------------

static void t_assets_prefab_filter_delete_and_stamp_set(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_panels_prefab_XXXXXX");
    require(tmp.ok);

    struct str base = make_str_cstr(tmp.path);
    locus_cleanup(strbuf_free) struct strbuf cfg = {0};
    locus_cleanup(strbuf_free) struct strbuf cache = {0};
    locus_cleanup(strbuf_free) struct strbuf root = {0};
    locus_cleanup(strbuf_free) struct strbuf prefabs = {0};
    path_join(&cfg, base, str_lit("assets.cfg"));
    path_join(&cache, base, str_lit("cache"));
    path_join(&root, base, str_lit("root"));
    path_join(&prefabs, base, str_lit("prefabs"));
    require(dir_create_all(strbuf_str(&root)));
    require(dir_create_all(strbuf_str(&prefabs)));

    prefab_test_write_png(test_loc_here(), strbuf_str(&root),
            "objects/crate.png", make_rgba(140, 100, 60, 255));
    prefab_test_write_png(test_loc_here(), strbuf_str(&root),
            "objects/barrel.png", make_rgba(110, 80, 50, 255));
    prefab_test_write_png(test_loc_here(), strbuf_str(&root),
            "objects/torch.png", make_rgba(220, 150, 40, 255));
    prefab_test_write_prefab(
            test_loc_here(), strbuf_str(&prefabs), "camp.prefab", "Camp");

    panels_test_begin();

    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = strbuf_str(&cfg),
        .cache_dir = strbuf_str(&cache),
        .default_root = strbuf_str(&root),
        .prefabs_dir = strbuf_str(&prefabs),
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));
    session_set_assets_db(db);

    chrome_workspace_set_tool(session_tool_object, false);
    chrome_show(chrome_view_assets);
    engine_step();
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_search");

    struct ui_panel *ap = ui_focus_panel();
    require_not_null(ap);
    struct ui_tile_grid *grid = (struct ui_tile_grid *)
        ui_layout_find_id(&ap->layout, str_lit("assets_grid"));
    require_not_null(grid);

    asset_id id_crate = assets_uri_id(str_lit("fs:default/objects/crate.png"));
    asset_id id_barrel = assets_uri_id(str_lit("fs:default/objects/barrel.png"));
    asset_id id_torch = assets_uri_id(str_lit("fs:default/objects/torch.png"));
    asset_id id_camp = assets_uri_id(str_lit("prefab:camp"));
    expect_ne(id_camp, asset_id_nil);

    // 1. Single-row 8-icon kind bar fits inside minimum 280px drawer width without overflow/clipping.
    ui_panel_resize(ap, make_dim(280, ap->w.h));
    engine_step();
    struct rect ap_r = ap->w.r;
    struct rect r_all = chrome_elem_rect(chrome_view_assets, str_lit("assets_kind_all"));
    struct rect r_obj = chrome_elem_rect(chrome_view_assets, str_lit("assets_kind_obj"));
    struct rect r_pre = chrome_elem_rect(chrome_view_assets, str_lit("assets_kind_prefab"));
    struct rect r_flr = chrome_elem_rect(chrome_view_assets, str_lit("assets_kind_floor"));
    struct rect r_lgt = chrome_elem_rect(chrome_view_assets, str_lit("assets_kind_light"));
    expect_gt(r_pre.w, 0);
    expect_eq(r_obj.y, r_all.y);
    expect_eq(r_pre.y, r_all.y);
    expect_eq(r_flr.y, r_all.y);
    expect_eq(r_lgt.y, r_all.y);
    expect_lt(r_all.x, r_obj.x);
    expect_lt(r_flr.x, r_lgt.x);
    expect_le(r_lgt.x + r_lgt.w, ap_r.x + ap_r.w);

    // 2. Prefab filter button filters to prefabs only and updates title; tile_0 matches tile 0 rect.
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_kind_prefab");
    expect_eq(grid->count, 1U);
    struct ui_tile ptile = {0};
    require(grid->ops->tile_at(grid->ctx, 0, &ptile));
    expect_eq((asset_id) ptile.id, id_camp);
    expect_str_eq(ui_str_str(&ap->title).str, "Assets \xc2\xb7 Prefabs");

    struct rect t0_r = chrome_elem_rect(chrome_view_assets, str_lit("tile_0"));
    struct rect pr = ui_tile_grid_tile_rect(grid, 0);
    require(expect(!rect_is_nil(pr) && !rect_is_nil(t0_r)));
    expect(rect_eq(t0_r, pr));

    // 3. Delete Prefab... opens confirmation modal; Cancel keeps it; Delete failure logs error;
    //    Delete removes from disk & DB.
    session_set_selected_asset(id_camp);
    engine_step();

    struct pos pmid = make_pos(pr.x + pr.w / 2, pr.y + pr.h / 2);
    ev_inject_mouse(pmid, true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    engine_step();

    struct rect menu_r = chrome_elem_rect(chrome_view_assets, str_lit("menu"));
    require(expect_gt(menu_r.w, 0));
    // Items: Favorite (0), Edit Custom Tags... (1), sep, Delete Prefab... (2).
    unit del_y = menu_r.y + ui_st.menu.pad.h + ui_st.menu.row.h * 2 +
        ui_st.menu.sep.h + ui_st.menu.row.h / 2;
    ev_inject_mouse(make_pos(menu_r.x + menu_r.w / 2, del_y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();

    expect(ui_overlay_has_modal());
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "cancel");
    expect(!ui_overlay_has_modal());
    expect_eq(grid->count, 1U);
    expect_eq(session_selected_asset(), id_camp);

    // Unlinking a separate prefab before confirming Delete exercises assets_db_delete_prefab() failure log.
    prefab_test_write_prefab(
            test_loc_here(), strbuf_str(&prefabs), "ghost.prefab", "Ghost");
    require(assets_db_rescan_prefabs(db));
    engine_step();
    asset_id id_ghost = assets_uri_id(str_lit("prefab:ghost"));
    size_t ix_ghost = grid->ops->index_of(grid->ctx, id_ghost);
    require(ix_ghost != SIZE_MAX);
    struct rect gr = ui_tile_grid_tile_rect(grid, ix_ghost);
    struct pos gmid = make_pos(gr.x + gr.w / 2, gr.y + gr.h / 2);

    ev_inject_mouse(gmid, true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    engine_step();
    menu_r = chrome_elem_rect(chrome_view_assets, str_lit("menu"));
    del_y = menu_r.y + ui_st.menu.pad.h + ui_st.menu.row.h * 2 +
        ui_st.menu.sep.h + ui_st.menu.row.h / 2;
    ev_inject_mouse(make_pos(menu_r.x + menu_r.w / 2, del_y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();

    locus_cleanup(strbuf_free) struct strbuf ghost_path = {0};
    path_join(&ghost_path, strbuf_str(&prefabs), str_lit("ghost.prefab"));
    expect(file_remove(strbuf_str(&ghost_path)));
    test_stderr_clear();
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "ok");
    char err_buf[512] = {0};
    size_t err_n = test_stderr_read(err_buf, sizeof(err_buf));
    expect_gt(err_n, 0U);
    expect(str_contains_ci(make_str(err_buf, err_n), str_lit("Failed to delete prefab")));
    test_stderr_clear();

    // Now delete camp.prefab cleanly.
    require(assets_db_rescan_prefabs(db));
    engine_step();
    pr = ui_tile_grid_tile_rect(grid, 0);
    pmid = make_pos(pr.x + pr.w / 2, pr.y + pr.h / 2);

    ev_inject_mouse(pmid, true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    engine_step();
    menu_r = chrome_elem_rect(chrome_view_assets, str_lit("menu"));
    del_y = menu_r.y + ui_st.menu.pad.h + ui_st.menu.row.h * 2 +
        ui_st.menu.sep.h + ui_st.menu.row.h / 2;
    ev_inject_mouse(make_pos(menu_r.x + menu_r.w / 2, del_y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();

    test_stderr_clear();
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "ok");
    expect(!ui_overlay_has_modal());
    expect_eq(grid->count, 0U);
    expect_eq(session_selected_asset(), asset_id_nil);
    struct assets_info check_del = {0};
    expect(!assets_db_info(session_assets_db(), id_camp, &check_del));
    panels_test_check_stderr(test_loc_here(), true);

    // 4. Switch to Obj filter: plain click selects crate; Ctrl+Click barrel builds {crate, barrel};
    //    tile_at shows "In Set" + picked; Ctrl+Click crate removes crate; plain click torch clears set.
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_kind_obj");
    require(expect_eq(grid->count, 3U));

    size_t ix_crate = grid->ops->index_of(grid->ctx, id_crate);
    size_t ix_barrel = grid->ops->index_of(grid->ctx, id_barrel);
    size_t ix_torch = grid->ops->index_of(grid->ctx, id_torch);
    require(ix_crate != SIZE_MAX && ix_barrel != SIZE_MAX && ix_torch != SIZE_MAX);

    struct rect rc = ui_tile_grid_tile_rect(grid, ix_crate);
    ev_inject_mouse(make_pos(rc.x + rc.w / 2, rc.y + rc.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_eq(session_selected_asset(), id_crate);
    size_t set_len = 0;
    (void) session_stamp_set_ids(&set_len);
    expect_eq(set_len, 0U);

    struct rect rb = ui_tile_grid_tile_rect(grid, ix_barrel);
    ev_inject_mouse(make_pos(rb.x + rb.w / 2, rb.y + rb.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_ctrl);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_ctrl);
    engine_step();

    const asset_id *set_ids = session_stamp_set_ids(&set_len);
    require(expect_eq(set_len, 2U));
    expect_eq(set_ids[0], id_crate);
    expect_eq(set_ids[1], id_barrel);

    struct ui_tile tc = {0}, tb = {0};
    require(grid->ops->tile_at(grid->ctx, ix_crate, &tc));
    require(grid->ops->tile_at(grid->ctx, ix_barrel, &tb));
    expect(tc.picked && tb.picked);
    expect_str_eq(tc.tag.str, "In Set");
    expect_eq(tc.badges[0].icon, icon_check);

    // Ctrl+Click crate again removes it, leaving {barrel}.
    ev_inject_mouse(make_pos(rc.x + rc.w / 2, rc.y + rc.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_ctrl);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_ctrl);
    engine_step();
    set_ids = session_stamp_set_ids(&set_len);
    require(expect_eq(set_len, 1U));
    expect_eq(set_ids[0], id_barrel);

    // Plain click torch clears stamp set and selects torch.
    struct rect rt = ui_tile_grid_tile_rect(grid, ix_torch);
    ev_inject_mouse(make_pos(rt.x + rt.w / 2, rt.y + rt.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    (void) session_stamp_set_ids(&set_len);
    expect_eq(set_len, 0U);
    expect_eq(session_selected_asset(), id_torch);

    // 5. Stamp set warm-amber pick mode (session_pick_stamp_set): toggle & Esc cancel vs Enter apply.
    require(chrome_workspace_begin_stamp_set_pick());
    engine_step();
    expect(session_pick_active());
    expect_eq(session_pick_kind(), session_pick_stamp_set);

    ix_crate = grid->ops->index_of(grid->ctx, id_crate);
    ix_barrel = grid->ops->index_of(grid->ctx, id_barrel);
    require(ix_crate != SIZE_MAX && ix_barrel != SIZE_MAX);
    rc = ui_tile_grid_tile_rect(grid, ix_crate);
    rb = ui_tile_grid_tile_rect(grid, ix_barrel);
    require(expect(!rect_is_nil(rc) && !rect_is_nil(rb)));

    ev_inject_mouse(make_pos(rc.x + rc.w / 2, rc.y + rc.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect(session_pick_has_asset(id_crate));

    ev_inject_mouse(make_pos(rb.x + rb.w / 2, rb.y + rb.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect(session_pick_has_asset(id_barrel));

    panels_test_press_key(ev_key_return, ev_mods_nil);
    expect(!session_pick_active());
    set_ids = session_stamp_set_ids(&set_len);
    require(expect_eq(set_len, 2U));
    expect_eq(set_ids[0], id_crate);
    expect_eq(set_ids[1], id_barrel);

    panels_test_end();
}

static const struct test_case prefab_tests[] = {
    test_case(assets_prefab_filter_delete_and_stamp_set),
};
