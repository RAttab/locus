/* object_tool_test.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void obj_test_write_png_color(
        const char *path, uint32_t w, uint32_t h, struct rgba col)
{
    locus_cleanup(image_free) struct image img = image_new(w, h);
    for (size_t i = 0; i < (size_t) w * h; ++i) img.px[i] = col;
    locus_cleanup(image_buf_free) struct image_buf png = image_encode(
            &img, (struct image_opts) { .format = image_format_png, .lossless = true });
    require(png.data);
    test_write_file(test_loc_here(), path, png.data, png.len);
}

static void obj_test_write_prefab(const char *path, const struct map_bundle *b)
{
    locus_cleanup(image_free) struct image thumb = image_new(16, 16);
    for (size_t i = 0; i < 16U * 16U; ++i)
        thumb.px[i] = make_rgba(120, 140, 160, 255);
    locus_cleanup(image_buf_free) struct image_buf webp = image_encode(
            &thumb, (struct image_opts) { .format = image_format_webp, .lossless = true });
    require(webp.data);
    require(io_prefab_save(make_str_cstr(path), b, webp.data, webp.len));
}

static void obj_test_make_db(
        const struct test_tmp_dir *tmp,
        bool make_prefab,
        struct assets_db **out_db,
        asset_id *out_crate,
        asset_id *out_red,
        asset_id *out_prefab)
{
    char root[PATH_MAX] = {0}, cfg[PATH_MAX] = {0}, cache[PATH_MAX] = {0};
    char prefabs[PATH_MAX] = {0}, dir_obj[PATH_MAX] = {0}, dir_col[PATH_MAX] = {0};
    char crate_png[PATH_MAX] = {0}, red_png[PATH_MAX] = {0}, p_path[PATH_MAX] = {0};
    test_join_path(root, sizeof(root), tmp->path, "root");
    test_join_path(cfg, sizeof(cfg), tmp->path, "assets.cfg");
    test_join_path(cache, sizeof(cache), tmp->path, "cache");
    test_join_path(prefabs, sizeof(prefabs), tmp->path, "prefabs");
    test_join_path(dir_obj, sizeof(dir_obj), root, "objects/props");
    test_join_path(dir_col, sizeof(dir_col), root, "objects/colorable");
    test_join_path(crate_png, sizeof(crate_png), dir_obj, "crate.png");
    test_join_path(red_png, sizeof(red_png), dir_col, "banner.png");
    test_join_path(p_path, sizeof(p_path), prefabs, "tavern_set.prefab");

    require(dir_create_all(make_str_cstr(dir_obj)));
    require(dir_create_all(make_str_cstr(dir_col)));
    require(dir_create_all(make_str_cstr(prefabs)));

    obj_test_write_png_color(crate_png, 128, 128, make_rgba(140, 100, 70, 255));
    obj_test_write_png_color(red_png, 128, 128, make_rgba(230, 30, 30, 255));

    if (make_prefab) {
        struct map_bundle b = {
            .name = strbuf_from(str_lit("Tavern Set")),
            .dim = { 4.0, 2.0 },
        };
        struct map_bundle_item o1 = {
            .local_id = 1,
            .kind = map_kind_object,
            .object = map_object_default(),
        };
        o1.object.pos = make_pt(-1.0, 0.0);
        map_asset_ref_set(&o1.object.asset, str_lit("fs:default/objects/props/crate.png"), 128, 128);
        arr_push(&b.items, o1);

        struct map_bundle_item o2 = {
            .local_id = 2,
            .kind = map_kind_object,
            .object = map_object_default(),
        };
        o2.object.pos = make_pt(1.0, 0.0);
        o2.object.custom_color = make_rgba(40, 120, 230, 255);
        map_asset_ref_set(&o2.object.asset, str_lit("fs:default/objects/colorable/banner.png"), 128, 128);
        arr_push(&b.items, o2);

        obj_test_write_prefab(p_path, &b);
        map_bundle_free(&b);
    }

    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = make_str_cstr(cfg),
        .cache_dir = make_str_cstr(cache),
        .default_root = make_str_cstr(root),
        .prefabs_dir = make_str_cstr(prefabs),
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));

    if (out_db)     *out_db     = db;
    if (out_crate)  *out_crate  = assets_uri_id(str_lit("fs:default/objects/props/crate.png"));
    if (out_red)    *out_red    = assets_uri_id(str_lit("fs:default/objects/colorable/banner.png"));
    if (out_prefab) *out_prefab = assets_uri_id(str_lit("prefab:tavern_set"));
}

static void obj_test_pump_tex(struct assets_db *db, asset_id aid)
{
    for (int i = 0; i < 200; ++i) {
        (void) assets_db_poll(db);
        if (assets_db_tex_get(db, aid).tex != 0U && !assets_db_tex_get(db, aid).pending)
            break;
        engine_step();
        sys_sleep_until(sys_now() + 2U * sys_msec);
    }
    require(expect_ne(assets_db_tex_get(db, aid).tex, 0U));
}


// -----------------------------------------------------------------------------
// Object (O) tool workflow: stamp, drag aim/scale, wheel, flip, custom_color,
// variation & reroll, stamp set cycling, prefab stamping & inspector
// -----------------------------------------------------------------------------

static void t_editor_object_tool_workflow(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_obj_tool_XXXXXX");
    require(tmp.ok);

    tools_test_full_begin();
    struct assets_db *db = nullptr;
    asset_id id_crate = asset_id_nil, id_red = asset_id_nil, id_prefab = asset_id_nil;
    obj_test_make_db(&tmp, true, &db, &id_crate, &id_red, &id_prefab);
    require_not_null(db);
    session_set_assets_db(db);

    session_set_zoom(1.0);
    session_set_cam_center(make_pt(8.0, 8.0));
    chrome_workspace_set_tool(session_tool_object, true);
    engine_step();

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    // 1. Color controls: Tint always shown on objects; Custom Color also shown for colorable assets.
    session_set_selected_asset(id_crate);
    engine_step();
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.tint"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.custom_color"))));

    session_set_selected_asset(id_red);
    engine_step();
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.tint"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.custom_color"))));

    // 2. Click stamp, Flip (F / Shift+F), Wheel (+/-15 deg), Shift+Wheel (+/-1 deg), Alt+Wheel (+/-0.1x).
    struct pos c_pos = editor_world_to_screen(make_pt(4.0, 4.0));
    tools_test_click_pos(c_pos, ev_mods_nil, 1);
    require(expect_eq(lvl->objects.len, 1U));
    const struct map_object *o0 = &lvl->objects.v[0];
    expect_near(o0->pos.x, 4.0, 1e-9);
    expect_near(o0->pos.y, 4.0, 1e-9);
    expect_near(o0->scale, 1.0, 1e-9);
    expect_near(o0->angle, 0.0, 1e-9);
    expect(!o0->flip.x && !o0->flip.y);
    expect_eq(o0->custom_color.a, 255);

    ev_inject_mouse(c_pos, true);
    engine_step();
    editor_test_press_key('f', ev_mods_nil);
    editor_test_press_key('f', ev_mods_shift);
    editor_scroll_at(c_pos, 1.0, ev_mods_nil);   // +15 deg
    editor_scroll_at(c_pos, 2.0, ev_mods_shift); // +2 deg -> 17 deg
    editor_scroll_at(c_pos, 5.0, ev_mods_alt);   // +0.5x -> 1.5x

    tools_test_click_pos(editor_world_to_screen(make_pt(6.0, 4.0)), ev_mods_nil, 1);
    require(expect_eq(lvl->objects.len, 2U));
    const struct map_object *o1 = &lvl->objects.v[1];
    expect(o1->flip.x && o1->flip.y);
    expect_near(o1->angle, 17.0 * (M_PI / 180.0), 1e-6);
    expect_near(o1->scale, 1.5, 1e-6);

    // 3. Drag aim/scale (> 4px) snaps to 15 deg major angles when Grid Snap is ON.
    session_set_snap(true);
    struct pos drag_a = editor_world_to_screen(make_pt(8.0, 8.0));
    struct pos drag_b = editor_world_to_screen(make_pt(10.0, 9.8)); // atan2(1.8, 2.0) ~ 42 deg -> snaps to 45 deg
    editor_drag_at(ev_button_left, drag_a, drag_b, ev_mods_nil);
    require(expect_eq(lvl->objects.len, 3U));
    const struct map_object *o2 = &lvl->objects.v[2];
    expect_near(o2->pos.x, 8.0, 1e-9);
    expect_near(o2->pos.y, 8.0, 1e-9);
    expect_near(o2->angle, M_PI / 4.0, 1e-6);
    expect_gt(o2->scale, 1.5);

    // 4. Variation mode (explicit switch works even for 1 asset, hides single controls, R rerolls).
    editor_test_press_key('f', ev_mods_nil);
    editor_test_press_key('f', ev_mods_shift);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.mode_single"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.mode_variation"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.var_scale_min"))));

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "object.mode_variation", ev_mods_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.asset"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.scale"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.set_pal_del_0"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.set_pal_weight_0"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.var_scale_min"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.var_tint"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.var_custom_color"))));

    editor_test_press_key('r', ev_mods_nil);
    tools_test_click_pos(editor_world_to_screen(make_pt(5.0, 6.0)), ev_mods_nil, 1);
    require(expect_eq(lvl->objects.len, 4U));
    expect(lvl->objects.v[3].angle != 0.0 || lvl->objects.v[3].scale != 1.0);
    editor_test_press_key('r', ev_mods_nil);
    tools_test_click_pos(editor_world_to_screen(make_pt(5.5, 6.0)), ev_mods_nil, 1);
    require(expect_eq(lvl->objects.len, 5U));
    expect(lvl->objects.v[4].angle != lvl->objects.v[3].angle ||
           lvl->objects.v[4].scale != lvl->objects.v[3].scale);

    // Clicking already-active Variation stays in Variation; switching back to Single restores
    // single-item controls, and clicking already-active Single stays checked.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "object.mode_variation", ev_mods_nil);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.var_scale_min"))));
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "object.mode_single", ev_mods_nil);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.asset"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.scale"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.var_scale_min"))));
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "object.mode_single", ev_mods_nil);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.asset"))));

    // 5. Multi-asset Stamp Set auto-enters Variation mode: Sequential hides weights, Random shows
    //    shared weighted palette rows, removing down to 1 stays in Variation, and Clear returns to Single.
    const asset_id pair[2] = { id_crate, id_red };
    session_stamp_set_set(pair, 2);
    engine_step();
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.asset"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.scale"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.set_count"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.set_order"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.set_pal_del_0"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.set_pal_del_1"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.set_pal_weight_0"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.var_tint"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.var_custom_color"))));

    tools_test_click_pos(editor_world_to_screen(make_pt(4.0, 2.0)), ev_mods_nil, 1);
    tools_test_click_pos(editor_world_to_screen(make_pt(5.0, 2.0)), ev_mods_nil, 1);
    tools_test_click_pos(editor_world_to_screen(make_pt(6.0, 2.0)), ev_mods_nil, 1);
    require(expect_eq(lvl->objects.len, 8U));
    expect_eq(lvl->objects.v[5].asset.asset_id, id_crate);
    expect_eq(lvl->objects.v[6].asset.asset_id, id_red);
    expect_eq(lvl->objects.v[7].asset.asset_id, id_crate);

    // Switching Order to Random reveals weight sliders; zeroing weight on entry 0 picks only id_red.
    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "object.set_order", 1);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.set_pal_weight_0"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.set_pal_weight_1"))));
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "object.set_pal_weight_0", "0.0");
    for (int i = 0; i < 6; ++i) {
        tools_test_click_pos(editor_world_to_screen(make_pt(4.0 + 0.25 * i, 9.0)), ev_mods_nil, 1);
        expect_eq(lvl->objects.v[lvl->objects.len - 1U].asset.asset_id, id_red);
    }

    // Restore weight on entry 0; verify Random mode produces both assets.
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "object.set_pal_weight_0", "1.0");
    bool seen_c = false, seen_r = false;
    for (int i = 0; i < 16; ++i) {
        tools_test_click_pos(editor_world_to_screen(make_pt(4.0 + 0.25 * i, 10.0)), ev_mods_nil, 1);
        asset_id aid = lvl->objects.v[lvl->objects.len - 1U].asset.asset_id;
        if (aid == id_crate) seen_c = true;
        if (aid == id_red) seen_r = true;
    }
    expect(seen_c && seen_r);

    // Removing entry 0 via set_pal_del_0 shrinks set to 1 item and stays in Variation mode;
    // removing the final item (1 -> 0) stays in Variation mode showing the empty palette hint.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "object.set_pal_del_0", ev_mods_nil);
    size_t set_len = 99;
    const asset_id *rem_ids = session_stamp_set_ids(&set_len);
    require(expect_eq(set_len, 1U));
    expect_eq(rem_ids[0], id_red);
    expect_eq(session_selected_asset(), id_red);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.asset"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.var_scale_min"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.set_pal_weight_0"))));

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "object.set_pal_del_0", ev_mods_nil);
    set_len = 99;
    (void) session_stamp_set_ids(&set_len);
    expect_eq(set_len, 0U);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.asset"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.set_pal_empty"))));

    // Single-item stamp set (e.g. Ctrl+Click from prefab/empty) enters Variation cleanly.
    session_set_selected_asset(id_prefab);
    engine_step();
    session_stamp_set_set(&id_crate, 1);
    engine_step();
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.asset"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.var_scale_min"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.set_pal_del_0"))));

    // Re-add pair and clear stamp set via UI button -> returns to Single mode.
    session_stamp_set_set(pair, 2);
    engine_step();
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "object.set_clear", ev_mods_nil);
    set_len = 99;
    (void) session_stamp_set_ids(&set_len);
    expect_eq(set_len, 0U);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.asset"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.set_count"))));

    // 6. Prefab -> Stamp Set -> Clear round-trip: re-selecting prefab returns cleanly to Single mode,
    //    hides Tint & Custom Color, and stamping prefab produces a map_group with 2 objects.
    session_set_selected_asset(id_prefab);
    engine_step();
    session_stamp_set_set(pair, 2);
    engine_step();
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "object.set_clear", ev_mods_nil);
    engine_step();
    session_set_selected_asset(id_prefab);
    engine_step();
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.custom_color"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.tint"))));

    size_t obj_before = lvl->objects.len;
    size_t grp_before = lvl->groups.len;
    tools_test_click_pos(editor_world_to_screen(make_pt(7.0, 5.0)), ev_mods_nil, 1);
    expect_eq(lvl->groups.len, grp_before + 1U);
    expect_eq(lvl->objects.len, obj_before + 2U);
    expect_eq(session_select_count(), 1U);
    expect_eq(map_id_kind(session_select_ids()[0]), map_kind_group);

    // 7. Select Inspector delegation for map_kind_object: no mode switch / Variation pane,
    //    only direct object properties + undo/redo.
    map_id insp_id = lvl->objects.v[0].id;
    chrome_workspace_set_tool(session_tool_select, true);
    session_select_set(&insp_id, 1);
    engine_step();
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_inspector", ev_mods_nil);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.scale"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.mode_single"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.mode_variation"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.edit_set"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.var_scale_min"))));

    tools_test_set_slider(test_loc_here(), chrome_view_tool, "object.scale", "2.5");
    expect_near(map_object_get_c(m, insp_id)->scale, 2.5, 1e-6);
    session_undo();
    expect_near(map_object_get_c(m, insp_id)->scale, 1.0, 1e-6);
    session_redo();
    expect_near(map_object_get_c(m, insp_id)->scale, 2.5, 1e-6);

    // F and Shift+F flip selected object(s) directly in Select mode with undo/redo.
    bool orig_fx = map_object_get_c(m, insp_id)->flip.x;
    bool orig_fy = map_object_get_c(m, insp_id)->flip.y;
    editor_test_press_key('f', ev_mods_nil);
    expect_eq(map_object_get_c(m, insp_id)->flip.x, (bool) (!orig_fx));
    expect_eq(map_object_get_c(m, insp_id)->flip.y, orig_fy);
    editor_test_press_key('f', ev_mods_shift);
    expect_eq(map_object_get_c(m, insp_id)->flip.y, (bool) (!orig_fy));
    session_undo();
    expect_eq(map_object_get_c(m, insp_id)->flip.y, orig_fy);
    session_undo();
    expect_eq(map_object_get_c(m, insp_id)->flip.x, orig_fx);

    // 8. Variation symmetric [-180, 180] rotation & drag-scale clamping to [Scale Min, Scale Max].
    chrome_workspace_set_tool(session_tool_object, true);
    session_set_selected_asset(id_crate);
    engine_step();
    engine_step();
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "object.mode_variation", ev_mods_nil);
    require(expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("object.var_scale_min")))));
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "object.var_scale_min", "1.0");
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "object.var_scale_max", "1.0");
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "object.var_rot_min", "-15");
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "object.var_rot_max", "15");
    double max_rad = 15.0 * (M_PI / 180.0) + 1e-6;
    bool seen_neg = false, seen_pos = false;
    for (int i = 0; i < 16; ++i) {
        size_t before = lvl->objects.len;
        tools_test_click_pos(editor_world_to_screen(make_pt(4.0 + 0.15 * i, 8.0)), ev_mods_nil, 1);
        require(expect_eq(lvl->objects.len, before + 1U));
        const struct map_object *o = &lvl->objects.v[lvl->objects.len - 1U];
        expect_near(o->scale, 1.0, 1e-6);
        double ang = (o->angle > M_PI) ? (o->angle - 2.0 * M_PI) : o->angle;
        expect_ge(ang, -max_rad);
        expect_le(ang, max_rad);
        if (ang < -1e-4) seen_neg = true;
        if (ang > 1e-4) seen_pos = true;
    }
    expect(seen_neg && seen_pos);

    // Dragging in Variation mode with Scale locked to [1.0, 1.0] keeps scale == 1.0 (not 0.27).
    size_t before_drag = lvl->objects.len;
    struct pos dp0 = editor_world_to_screen(make_pt(7.0, 8.0));
    editor_drag_at(ev_button_left, dp0, make_pos(dp0.x + 18, dp0.y + 4), ev_mods_nil);
    require(expect_eq(lvl->objects.len, before_drag + 1U));
    expect_near(lvl->objects.v[lvl->objects.len - 1U].scale, 1.0, 1e-6);

    // 9. Locked / hidden active layer warns and skips stamp; Esc returns to Select when idle.
    size_t obj_pre_lock = lvl->objects.len;
    expect(session_set_layer_locked(lvl->active_layer, true));
    test_stderr_clear();
    tools_test_click_pos(editor_world_to_screen(make_pt(5.0, 5.0)), ev_mods_nil, 1);
    expect_eq(lvl->objects.len, obj_pre_lock);
    expect_gt(test_stderr_read(nullptr, 0), 0U);
    expect(session_set_layer_locked(lvl->active_layer, false));

    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect_eq(session_tool(), session_tool_select);

    editor_test_end();
}


// -----------------------------------------------------------------------------
// Area Scatter Custom Color & Bake UI
// -----------------------------------------------------------------------------

static void t_editor_area_scatter_color_and_bake(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_scatter_bake_XXXXXX");
    require(tmp.ok);

    tools_test_full_begin();
    struct assets_db *db = nullptr;
    asset_id id_crate = asset_id_nil, id_red = asset_id_nil;
    obj_test_make_db(&tmp, false, &db, &id_crate, &id_red, nullptr);
    require_not_null(db);
    session_set_assets_db(db);

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    struct map_area area = map_area_default();
    struct map_curve ring = {0};
    require(map_area_shape_rect(make_pt(2.0, 2.0), make_pt(8.0, 8.0), &ring));
    expect_ne(map_area_add_ring(&area, &ring), map_area_ring_nil);
    map_curve_free(&ring);
    map_id aid = session_add_area(lvl->id, &area);
    map_area_free(&area);
    require(expect_ne(aid, map_id_nil));

    struct map_area_op sop = map_area_op_default(map_area_op_scatter);
    struct map_scatter_entry e = { .weight = 1.0 };
    map_asset_ref_set(&e.asset, str_lit("fs:default/objects/props/crate.png"), 128, 128);
    arr_push(&sop.scatter.palette, e);
    sop.scatter.density = 1.0;
    map_id sop_id = session_add_area_op(aid, lvl->active_layer, &sop);
    map_area_op_free(&sop);
    require(expect_ne(sop_id, map_id_nil));

    chrome_workspace_set_tool(session_tool_select, true);
    session_select_set(&aid, 1);
    engine_step();
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_inspector", ev_mods_nil);

    struct pos tp_pos = {0};
    require(chrome_elem_pos(chrome_view_tool, str_lit("panel"), &tp_pos));
    editor_scroll_at(tp_pos, -12.0, ev_mods_nil);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.scatter_tint"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.scatter_custom_color"))));
    editor_scroll_at(tp_pos, 12.0, ev_mods_nil);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.op_bake"))));

    // Adding a colorable palette entry reveals Custom Color alongside Tint.
    struct map_area_op next_op = map_area_op_clone(map_area_op_get_c(m, sop_id, nullptr));
    struct map_scatter_entry e2 = { .weight = 1.0 };
    map_asset_ref_set(&e2.asset, str_lit("fs:default/objects/colorable/banner.png"), 128, 128);
    arr_push(&next_op.scatter.palette, e2);
    expect(session_set_area_op_props(sop_id, &next_op, str_lit("Add Colorable"), 0));
    map_area_op_free(&next_op);
    engine_step();
    editor_scroll_at(tp_pos, -12.0, ev_mods_nil);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.scatter_tint"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.scatter_custom_color"))));
    editor_scroll_at(tp_pos, 12.0, ev_mods_nil);

    // Clicking Bake detaches Scatter op into a map_group of objects and selects it.
    test_stderr_clear();
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.op_bake", ev_mods_nil);
    expect_null(map_area_op_get_c(m, sop_id, nullptr));
    expect_gt(lvl->objects.len, 0U);
    expect_eq(lvl->groups.len, 1U);
    expect_eq(session_select_count(), 1U);
    expect_eq(map_id_kind(session_select_ids()[0]), map_kind_group);
    expect_gt(test_stderr_read(nullptr, 0), 0U);

    editor_test_end();
}


// -----------------------------------------------------------------------------
// Headless GL rendering: object recolor, text SDF + dim sync + box/halo/non-print,
// scatter recolor, and offscreen editor_render_bundle_thumb
// -----------------------------------------------------------------------------

static void t_editor_objects_and_text_headless_render(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_obj_gl_XXXXXX");
    require(tmp.ok);

    // Non-GL fallback for editor_render_bundle_thumb returns nil image cleanly.
    struct map_bundle non_gl_b = { .dim = { 2.0, 2.0 } };
    struct map_bundle_item bi = {
        .local_id = 1, .kind = map_kind_object, .object = map_object_default(),
    };
    arr_push(&non_gl_b.items, bi);
    locus_cleanup(image_free) struct image nil_thumb = editor_render_bundle_thumb(&non_gl_b, 64);
    expect(image_is_nil(nil_thumb));
    map_bundle_free(&non_gl_b);

    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(800, 600),
        .no_msaa = true,
    });
    char cfg_file[512];
    snprintf(cfg_file, sizeof(cfg_file), "%s/locus.cfg", tmp.path);
    session_set_cfg_path(make_str_cstr(cfg_file));
    test_stderr_clear();

    struct assets_db *db = nullptr;
    asset_id id_crate = asset_id_nil, id_red = asset_id_nil, id_prefab = asset_id_nil;
    obj_test_make_db(&tmp, true, &db, &id_crate, &id_red, &id_prefab);
    require_not_null(db);
    session_set_assets_db(db);
    obj_test_pump_tex(db, id_crate);
    obj_test_pump_tex(db, id_red);

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(6.0, 6.0));
    engine_step();

    struct rect canvas = chrome_elem_rect(chrome_view_editor, str_lit("canvas"));
    locus_cleanup(image_free) struct image img_empty = engine_capture();

    // 1. Colorable object recolor: red source recolored to blue produces distinct pixels.
    struct map_object obj = map_object_default();
    map_asset_ref_set(&obj.asset, str_lit("fs:default/objects/colorable/banner.png"), 128, 128);
    obj.pos = make_pt(6.0, 6.0);
    obj.custom_color = rgba_nil();
    map_id oid = session_add_object(lvl->active_layer, &obj);
    map_object_free(&obj);
    require(expect_ne(oid, map_id_nil));
    engine_step();
    locus_cleanup(image_free) struct image img_red = engine_capture();
    expect(editor_rects_differ(&img_empty, &img_red, canvas));

    struct map_object recolored = map_object_clone(map_object_get_c(m, oid));
    recolored.custom_color = make_rgba(30, 90, 230, 255);
    expect(session_set_objects_props(&oid, 1, &recolored, str_lit("Recolor"), 0));
    map_object_free(&recolored);
    engine_step();
    locus_cleanup(image_free) struct image img_blue = engine_capture();
    expect(editor_rects_differ(&img_red, &img_blue, canvas));

    // 2. Text entity: SDF rendering, box + halo, non-printable frame, and session_sync_text_dim().
    struct map_text txt = map_text_default();
    strbuf_set_cstr(&txt.text, "Tavern\nCellar");
    txt.pos = make_pt(6.0, 3.0);
    txt.font.size = 0.75;
    txt.box.enabled = true;
    struct map_layer_def np_def = {
        .name = strbuf_from(str_lit("Notes")),
        .shadow_h = INFINITY,
        .visible = true,
        .printable = false,
    };
    map_id np_layer = session_add_layer(lvl->id, &np_def, lvl->layers.len);
    map_layer_def_free(&np_def);
    require(expect_ne(np_layer, map_id_nil));
    map_id tid = session_add_text(np_layer, &txt);
    map_text_free(&txt);
    require(expect_ne(tid, map_id_nil));
    engine_step();

    const struct map_text *tsync = map_text_get_c(m, tid);
    require_not_null(tsync);
    expect_gt(tsync->cached_dim.w, 0.0);
    expect_gt(tsync->cached_dim.h, 0.0);
    locus_cleanup(image_free) struct image img_text = engine_capture();
    expect(editor_rects_differ(&img_blue, &img_text, canvas));

    // Disabling nonprint_outline preference drops the outset dashed frame around GM Notes text.
    struct map_prefs_cfg np_off = *session_prefs();
    np_off.nonprint_outline = false;
    expect(session_apply_prefs((struct session_prefs_update) { .prefs = &np_off }));
    engine_step();
    locus_cleanup(image_free) struct image img_text_no_np = engine_capture();
    expect(editor_rects_differ(&img_text, &img_text_no_np, canvas));
    np_off.nonprint_outline = true;
    expect(session_apply_prefs((struct session_prefs_update) { .prefs = &np_off }));
    engine_step();

    // 3. Highlight Tint wash on selected text/object renders without GL errors.
    session_set_highlight_active(true);
    session_select_set(&oid, 1);
    engine_step();
    locus_cleanup(image_free) struct image img_hi = engine_capture();
    expect(editor_rects_differ(&img_text, &img_hi, canvas));
    expect_eq(glad_glGetError(), editor_gl_no_error);
    session_set_highlight_active(false);
    session_select_clear();

    // 4. Offscreen editor_render_bundle_thumb renders non-empty sRGB pixels.
    struct assets_info pinfo = {0};
    require(assets_db_info(db, id_prefab, &pinfo));
    locus_cleanup(map_bundle_free) struct map_bundle loaded = {0};
    require(io_prefab_load(pinfo.disk_path, &loaded));

    locus_cleanup(image_free) struct image bthumb = editor_render_bundle_thumb(&loaded, 128);
    expect(!image_is_nil(bthumb));
    expect_eq(bthumb.w, 128U);
    expect_eq(bthumb.h, 128U);
    uint32_t non_zero = 0;
    for (size_t i = 0; i < 128U * 128U; ++i) {
        if (bthumb.px[i].a > 0) non_zero++;
    }
    expect_gt(non_zero, 100U);
    expect_eq(glad_glGetError(), editor_gl_no_error);

    // 5. Area Scatter recoloring updates rendered canvas pixels.
    struct map_area area = map_area_default();
    struct map_curve ring = {0};
    require(map_area_shape_rect(make_pt(2.0, 2.0), make_pt(10.0, 10.0), &ring));
    expect_ne(map_area_add_ring(&area, &ring), map_area_ring_nil);
    map_curve_free(&ring);
    map_id aid = session_add_area(lvl->id, &area);
    map_area_free(&area);
    struct map_area_op sop = map_area_op_default(map_area_op_scatter);
    struct map_scatter_entry se = { .weight = 1.0 };
    map_asset_ref_set(&se.asset, str_lit("fs:default/objects/colorable/banner.png"), 128, 128);
    arr_push(&sop.scatter.palette, se);
    sop.scatter.density = 1.0;
    map_id sop_id = session_add_area_op(aid, lvl->active_layer, &sop);
    map_area_op_free(&sop);
    engine_step();
    locus_cleanup(image_free) struct image img_sc_red = engine_capture();

    struct map_area_op sop_blue = map_area_op_clone(map_area_op_get_c(m, sop_id, nullptr));
    sop_blue.scatter.custom_color = make_rgba(40, 200, 90, 255);
    expect(session_set_area_op_props(sop_id, &sop_blue, str_lit("Scatter Recolor"), 0));
    map_area_op_free(&sop_blue);
    engine_step();
    locus_cleanup(image_free) struct image img_sc_green = engine_capture();
    expect(editor_rects_differ(&img_sc_red, &img_sc_green, canvas));
    expect_eq(glad_glGetError(), editor_gl_no_error);

    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
}

static void t_editor_missing_asset_placeholders(void)
{
    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(800, 600),
        .no_msaa = true,
    });
    test_stderr_clear();

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(6.0, 6.0));
    session_set_grid(false);
    engine_step();

    struct rect canvas = chrome_elem_rect(chrome_view_editor, str_lit("canvas"));
    locus_cleanup(image_free) struct image img_empty = engine_capture();

    // Missing bg, object, portal, path, wall, and area floor render amber placeholders
    // without mutating ref->uri, ref->w, or ref->h.
    expect(session_set_level_bg(
            lvl->id, str_lit("fs:lost/bg.png"), 256, 256, 1.0, rgba_white(), false, 0));

    struct map_object obj = map_object_default();
    obj.pos = make_pt(6.0, 6.0);
    map_asset_ref_set(&obj.asset, str_lit("fs:lost/crate.png"), 128, 128);
    map_id oid = session_add_object(lvl->active_layer, &obj);
    map_object_free(&obj);
    require(expect_ne(oid, map_id_nil));

    struct map_portal ptl = map_portal_default();
    ptl.pos = make_pt(4.0, 6.0);
    map_asset_ref_set(&ptl.asset, str_lit("fs:lost/door.png"), 128, 64);
    map_id pid = session_add_portal(lvl->active_layer, &ptl);
    map_portal_free(&ptl);
    require(expect_ne(pid, map_id_nil));

    struct map_path path = map_path_default();
    arr_push(&path.curve.pts, ((struct map_curve_pt) { .pos = make_pt(2.0, 3.0) }));
    arr_push(&path.curve.pts, ((struct map_curve_pt) { .pos = make_pt(8.0, 3.0) }));
    arr_resize(&path.curve.segs, 2);
    map_asset_ref_set(&path.style.asset, str_lit("fs:lost/trail.png"), 128, 64);
    map_id path_id = session_add_path(lvl->active_layer, &path);
    map_path_free(&path);
    require(expect_ne(path_id, map_id_nil));

    struct map_wall wall = map_wall_default();
    arr_push(&wall.curve.pts, ((struct map_curve_pt) { .pos = make_pt(2.0, 8.0) }));
    arr_push(&wall.curve.pts, ((struct map_curve_pt) { .pos = make_pt(8.0, 8.0) }));
    arr_resize(&wall.curve.segs, 2);
    map_asset_ref_set(&wall.style.asset, str_lit("fs:lost/stone.png"), 128, 32);
    map_id wid = session_add_wall(lvl->active_layer, &wall);
    map_wall_free(&wall);
    require(expect_ne(wid, map_id_nil));

    struct map_area area = map_area_default();
    struct map_curve ring = {0};
    require(map_area_shape_rect(make_pt(8.5, 4.5), make_pt(10.5, 6.5), &ring));
    expect_ne(map_area_add_ring(&area, &ring), map_area_ring_nil);
    map_curve_free(&ring);
    map_id aid = session_add_area(lvl->id, &area);
    map_area_free(&area);
    struct map_area_op op = map_area_op_default(map_area_op_floor);
    map_asset_ref_set(&op.floor.asset, str_lit("fs:lost/floor.png"), 128, 128);
    map_id op_id = session_add_area_op(aid, lvl->active_layer, &op);
    map_area_op_free(&op);
    require(expect_ne(op_id, map_id_nil));

    engine_step();
    locus_cleanup(image_free) struct image img_missing = engine_capture();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    expect(editor_rects_differ(&img_empty, &img_missing, canvas));

    const struct map_object *o_after = map_object_get_c(m, oid);
    require_not_null(o_after);
    expect(editor_asset_is_missing(&o_after->asset));
    expect_str_eq(strbuf_cstr(&o_after->asset.uri), "fs:lost/crate.png");
    expect_eq(o_after->asset.w, 128U);
    expect_eq(o_after->asset.h, 128U);

    // Non-missing empty ref returns false.
    struct map_asset_ref empty_ref = {0};
    expect(!editor_asset_is_missing(&empty_ref));

    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
}
