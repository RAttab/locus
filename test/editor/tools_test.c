/* tools_test.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void tools_test_click_pos(struct pos p, enum ev_mods mods, uint8_t clicks)
{
    ev_inject_mouse(p, true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, mods, clicks);
    engine_step();
    ev_inject_button_clicks(ev_button_left, ev_state_up, mods, clicks);
    engine_step();
}

static void tools_test_dblclick_pos(struct pos p, enum ev_mods mods)
{
    tools_test_click_pos(p, mods, 1);
    tools_test_click_pos(p, mods, 2);
}

static void tools_test_click_elem(
        struct test_loc loc, enum chrome_view view, const char *elem, enum ev_mods mods)
{
    test_scope_push(loc, "click=%s.%s", chrome_view_str(view), elem);
    struct pos p = {0};
    require(chrome_elem_pos(view, make_str_cstr(elem), &p));
    tools_test_click_pos(p, mods, 1);
    test_scope_pop();
}

static inline void tools_test_pick_dropdown(
        struct test_loc loc, enum chrome_view view, const char *elem, size_t item_ix)
{
    test_chrome_pick_dropdown(loc, view, elem, item_ix);
}

static inline void tools_test_type_str(const char *s)
{
    test_chrome_type_str(s);
}

static void tools_test_set_slider(
        struct test_loc loc, enum chrome_view view, const char *elem, const char *val)
{
    tools_test_click_elem(loc, view, elem, ev_mods_nil);
    tools_test_type_str(val);
    editor_test_press_key(ev_key_return, ev_mods_nil);
}

static struct pos tools_test_tree_row_pos(struct rect tree_r, size_t row_ix)
{
    struct rect vp = ui_rect_inset(tree_r, ui_st.tree.pad);
    return make_pos(vp.x + vp.w / 2, vp.y + (unit) row_ix * ui_st.tree.row.h + ui_st.tree.row.h / 2);
}

static void tools_test_full_begin(void)
{
    engine_test_init(make_rect(0, 0, 1280, 800));
    ev_inject_reset();
    chrome_init((struct chrome_opts) {0});
    panels_register();
    editor_register();
    chrome_reset();
    engine_set_host(editor_test_host());
}

static void tools_test_write_png(const char *path, struct rgba col)
{
    locus_cleanup(image_free) struct image img = image_new(16, 16);
    for (size_t i = 0; i < 16U * 16U; ++i) img.px[i] = col;
    locus_cleanup(image_buf_free) struct image_buf png = image_encode(
            &img, (struct image_opts) { .format = image_format_png, .lossless = true });
    require(png.data);
    test_write_file(test_loc_here(), path, png.data, png.len);
}


// -----------------------------------------------------------------------------
// Path (P) tool test
// -----------------------------------------------------------------------------

static void t_editor_path_tool_workflow(void)
{
    editor_test_begin();
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(8.0, 8.0));
    chrome_workspace_set_tool(session_tool_path, true);
    engine_step();

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    // Draw a 3-point path and finish with Return -> committed, selected, live handles bound.
    tools_test_click_pos(editor_world_to_screen(make_pt(4.0, 4.0)), ev_mods_nil, 1);
    tools_test_click_pos(editor_world_to_screen(make_pt(8.0, 4.0)), ev_mods_nil, 1);
    tools_test_click_pos(editor_world_to_screen(make_pt(8.0, 8.0)), ev_mods_nil, 1);
    editor_test_press_key(ev_key_return, ev_mods_nil);

    require(expect_eq(lvl->paths.len, 1U));
    map_id pid = lvl->paths.v[0].id;
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], pid);
    expect_eq(editor_curve_edit_entity(), pid);

    // Post-finish live handle drag moves middle vertex from (8, 4) -> (9, 4).
    editor_drag_at(
            ev_button_left,
            editor_world_to_screen(make_pt(8.0, 4.0)),
            editor_world_to_screen(make_pt(9.0, 4.0)),
            ev_mods_nil);
    const struct map_path *p = map_path_get_c(m, pid);
    require_not_null(p);
    expect_near(p->curve.pts.v[1].pos.x, 9.0, 1e-9);

    // Edit Scale, Flip, Start Fade / Last Segment, End Triangle -> updates live entity.
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "path.scale", "1.5");
    expect_near(p->style.scale, 1.5, 1e-9);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "path.flip", ev_mods_nil);
    expect(p->style.flip);
    editor_test_press_key('f', ev_mods_nil);
    expect(!p->style.flip);

    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("path.start_len"))));
    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "path.start_style", 1); // Fade
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("path.start_len"))));
    expect_eq(p->style.ends.start.style, path_end_fade);

    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "path.start_mode", 1); // Last Segment
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("path.start_len"))));
    expect_eq(p->style.ends.start.mode, path_taper_last_seg);

    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "path.start_mode", 0); // Length
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("path.start_len"))));
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "path.start_len", "2.0");
    expect_near(p->style.ends.start.len, 2.0, 1e-9);

    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "path.end_style", 2); // Triangle
    expect_eq(p->style.ends.end.style, path_end_triangle);

    // Undo / Redo reverts and restores property edits cleanly.
    session_undo();
    expect_eq(p->style.ends.end.style, path_end_none);
    session_redo();
    expect_eq(p->style.ends.end.style, path_end_triangle);

    // Shared pinned Layer dropdown in tool_panel updates active layer and moves just-drawn path;
    // hovering menu items across frames must not dismiss the open dropdown via cursor sync.
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("tool_layer"))));
    require(expect_ge(lvl->layers.len, 2U));
    map_id target_lyr = lvl->layers.v[lvl->layers.len - 2U].id;
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "tool_layer", ev_mods_nil);
    struct rect lyr_mr = chrome_elem_rect(chrome_view_tool, str_lit("menu"));
    require(expect_gt(lyr_mr.w, 0));
    unit row0_y = lyr_mr.y + ui_st.menu.pad.h + ui_st.menu.row.h / 2;
    unit row1_y = row0_y + ui_st.menu.row.h;
    ev_inject_mouse(make_pos(lyr_mr.x + lyr_mr.w / 2, row0_y), true);
    engine_step();
    struct rect after_row0 = chrome_elem_rect(chrome_view_tool, str_lit("menu"));
    require(expect_gt(after_row0.w, 0));
    ev_inject_mouse(make_pos(lyr_mr.x + lyr_mr.w / 2, row1_y), true);
    engine_step();
    struct rect after_row1 = chrome_elem_rect(chrome_view_tool, str_lit("menu"));
    require(expect_gt(after_row1.w, 0));
    tools_test_click_pos(make_pos(lyr_mr.x + lyr_mr.w / 2, row1_y), ev_mods_nil, 1);
    expect_eq(lvl->active_layer, target_lyr);
    expect_eq(p->layer_id, target_lyr);

    static const enum session_tool shown_tools[] = {
        session_tool_brush, session_tool_path, session_tool_wall,
        session_tool_portal, session_tool_object, session_tool_text,
    };
    for (size_t i = 0; i < array_len(shown_tools); ++i) {
        chrome_workspace_set_tool(shown_tools[i], true);
        engine_step();
        expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("tool_layer"))));
    }
    static const enum session_tool hidden_tools[] = {
        session_tool_select, session_tool_area, session_tool_light,
    };
    for (size_t i = 0; i < array_len(hidden_tools); ++i) {
        chrome_workspace_set_tool(hidden_tools[i], true);
        engine_step();
        expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("tool_layer"))));
    }

    chrome_workspace_set_tool(session_tool_select, true);
    engine_step();
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_inspector", ev_mods_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("tool_layer"))));
    chrome_workspace_set_tool(session_tool_path, true);
    engine_step();
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("tool_layer"))));

    // Locked active layer prevents committing a new path.
    expect(session_set_layer_locked(lvl->active_layer, true));
    tools_test_click_pos(editor_world_to_screen(make_pt(5.0, 6.0)), ev_mods_nil, 1);
    tools_test_click_pos(editor_world_to_screen(make_pt(7.0, 6.0)), ev_mods_nil, 1);
    editor_test_press_key(ev_key_return, ev_mods_nil);
    expect_eq(lvl->paths.len, 1U);

    editor_test_end();
}


// -----------------------------------------------------------------------------
// Wall (W) tool test
// -----------------------------------------------------------------------------

static void t_editor_wall_tool_workflow(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_tools_wall_XXXXXX");
    require(tmp.ok);

    char root[PATH_MAX] = {0}, cfg[PATH_MAX] = {0}, cache[PATH_MAX] = {0};
    char dir_w[PATH_MAX] = {0}, wall_png[PATH_MAX] = {0}, end_png[PATH_MAX] = {0};
    char wall2_png[PATH_MAX] = {0};
    test_join_path(root, sizeof(root), tmp.path, "root");
    test_join_path(cfg, sizeof(cfg), tmp.path, "assets.cfg");
    test_join_path(cache, sizeof(cache), tmp.path, "cache");
    test_join_path(dir_w, sizeof(dir_w), root, "textures/walls");
    test_join_path(wall_png, sizeof(wall_png), dir_w, "cobble_wall.png");
    test_join_path(end_png, sizeof(end_png), dir_w, "cobble_wall_end.png");
    test_join_path(wall2_png, sizeof(wall2_png), dir_w, "brick_wall.png");
    require(dir_create_all(make_str_cstr(dir_w)));
    tools_test_write_png(wall_png, make_rgba(120, 120, 120, 255));
    tools_test_write_png(end_png, make_rgba(160, 160, 160, 255));
    tools_test_write_png(wall2_png, make_rgba(180, 90, 70, 255));

    tools_test_full_begin();
    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = make_str_cstr(cfg),
        .cache_dir = make_str_cstr(cache),
        .default_root = make_str_cstr(root),
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));
    session_set_assets_db(db);

    session_set_zoom(1.0);
    session_set_cam_center(make_pt(8.0, 8.0));
    chrome_workspace_set_tool(session_tool_wall, true);
    engine_step();

    // Selecting wall asset auto-resolves linked wall_end companion.
    asset_id wall_aid = assets_uri_id(str_lit("fs:default/textures/walls/cobble_wall.png"));
    session_set_selected_asset(wall_aid);
    engine_step();

    // Draw wall and double-click finish -> committed with end_cap resolved.
    tools_test_click_pos(editor_world_to_screen(make_pt(4.0, 5.0)), ev_mods_nil, 1);
    struct pos w_end_px = editor_world_to_screen(make_pt(10.0, 5.0));
    tools_test_click_pos(w_end_px, ev_mods_nil, 1);
    tools_test_click_pos(w_end_px, ev_mods_nil, 2);

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require(expect_eq(lvl->walls.len, 1U));
    map_id wid = lvl->walls.v[0].id;
    const struct map_wall *w = map_wall_get_c(m, wid);
    require_not_null(w);
    expect_str_eq(strbuf_cstr(&w->style.asset.uri), "fs:default/textures/walls/cobble_wall.png");
    expect_str_eq(strbuf_cstr(&w->style.end_cap.asset.uri), "fs:default/textures/walls/cobble_wall_end.png");
    expect_eq(editor_curve_edit_entity(), wid);

    // Flip, Join, Height, Light (Translucent reveals light_tint / light_opacity) + Undo/Redo.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "wall.flip", ev_mods_nil);
    expect(w->style.flip);
    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "wall.join", 2); // Round
    expect_eq(w->style.join, path_join_round);
    expect_eq(w->style.light.height, map_wall_height_layer);
    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "wall.height", 0); // Infinite
    expect_eq(w->style.light.height, map_wall_height_infinite);
    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "wall.height", 1); // Layer
    expect_eq(w->style.light.height, map_wall_height_layer);

    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("wall.light_opacity"))));
    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "wall.light", 1); // Translucent
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("wall.light_opacity"))));
    expect_eq(w->style.light.mode, map_wall_light_translucent);
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "wall.light_opacity", "0.25");
    expect_near(w->style.light.opacity, 0.25, 1e-9);

    session_undo();
    expect_near(w->style.light.opacity, 0.5, 1e-9);
    session_redo();
    expect_near(w->style.light.opacity, 0.25, 1e-9);

    // Clean straight wall hides wall.limit; sharp hairpin in Wall tool reveals wall.limit.
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("wall.limit"))));
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "wall.join", 0); // Miter
    tools_test_click_pos(editor_world_to_screen(make_pt(4.0, 8.0)), ev_mods_nil, 1);
    tools_test_click_pos(editor_world_to_screen(make_pt(11.0, 8.0)), ev_mods_nil, 1);
    tools_test_click_pos(editor_world_to_screen(make_pt(4.0, 9.0)), ev_mods_nil, 1);
    editor_test_press_key(ev_key_return, ev_mods_nil);
    engine_step();
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("wall.limit"))));
    expect_ne(editor_curve_edit_entity(), map_id_nil);

    // Selecting a new wall asset exits post-draw curve edit back to idle (ready to snap/draw).
    asset_id wall2_aid = assets_uri_id(str_lit("fs:default/textures/walls/brick_wall.png"));
    session_set_selected_asset(wall2_aid);
    engine_step();
    expect_eq(editor_curve_edit_entity(), map_id_nil);

    editor_test_end();
}


// -----------------------------------------------------------------------------
// Portal (D) tool test
// -----------------------------------------------------------------------------

static void t_editor_portal_tool_workflow(void)
{
    editor_test_begin();
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(8.0, 8.0));

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    struct map_wall w = map_wall_default();
    map_curve_push(&w.curve, make_pt(2.0, 4.0));
    map_curve_push(&w.curve, make_pt(12.0, 4.0));
    map_id wid = session_add_wall(lvl->active_layer, &w);
    map_wall_free(&w);
    require(expect_ne(wid, map_id_nil));

    chrome_workspace_set_tool(session_tool_portal, true);
    engine_step();

    // Drag along wall from (6.0, 4.0) -> (7.5, 4.0) dynamically sets scale = 2 * 1.5 / 1.0 = 3.0.
    editor_drag_at(
            ev_button_left,
            editor_world_to_screen(make_pt(6.0, 4.02)),
            editor_world_to_screen(make_pt(7.5, 4.02)),
            ev_mods_nil);
    require(expect_eq(lvl->portals.len, 1U));
    const struct map_portal *hosted = &lvl->portals.v[0];
    expect_eq(hosted->host.id, wid);
    expect_near(hosted->scale, 3.0, 0.15);
    expect_near(map_portal_width(hosted), 3.0, 0.15);

    // Alt+Wheel adjusts scale while staying snapped to the wall (Alt does not unsnap).
    struct pos near_wall_px = editor_world_to_screen(make_pt(6.0, 4.1));
    editor_scroll_at(near_wall_px, 1.0, ev_mods_alt); // scale 1.0 -> 1.1
    tools_test_click_pos(near_wall_px, ev_mods_alt, 1);
    require(expect_eq(lvl->portals.len, 2U));
    expect_eq(lvl->portals.v[1].host.id, wid);
    expect_near(lvl->portals.v[1].scale, 1.1, 1e-9);
    session_undo();
    expect_eq(lvl->portals.len, 1U);

    // S toggles freestanding mode (Snap to Walls off): click near wall places freestanding;
    // wheel rotates (+15 deg, Shift +1 deg) and F flips.
    editor_test_press_key('s', ev_mods_nil);
    editor_scroll_at(near_wall_px, 1.0, ev_mods_nil);   // +15 deg
    editor_scroll_at(near_wall_px, 1.0, ev_mods_shift); // +1 deg
    editor_test_press_key('f', ev_mods_nil);

    tools_test_click_pos(near_wall_px, ev_mods_nil, 1);
    require(expect_eq(lvl->portals.len, 2U));
    const struct map_portal *fp = &lvl->portals.v[1];
    expect_eq(fp->host.id, map_id_nil);
    expect(fp->flipped);
    expect_near(fp->scale, 1.1, 1e-9);
    expect_near(fp->angle, 16.0 * (M_PI / 180.0), 1e-6);

    // Light state dropdown Closed / Open / Window shows window_opacity only in Window state.
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("portal.window_opacity"))));
    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "portal.light", 2); // Window
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("portal.window_opacity"))));

    // Angle slider in Portal tool sets default rotation for freestanding portals.
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "portal.angle", "90");
    tools_test_click_pos(editor_world_to_screen(make_pt(9.0, 8.0)), ev_mods_nil, 1);
    editor_test_press_key('s', ev_mods_nil); // restore Snap to Walls on
    require(expect_eq(lvl->portals.len, 3U));
    map_id fp2_id = lvl->portals.v[2].id;
    expect_near(lvl->portals.v[2].angle, 90.0 * (M_PI / 180.0), 1e-6);

    // Inspector edits freestanding portal angle and disables Angle for wall-hosted portals.
    map_id hosted_id = lvl->portals.v[0].id;
    chrome_workspace_set_tool(session_tool_select, true);
    session_select_set(&fp2_id, 1);
    engine_step();
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_inspector", ev_mods_nil);
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "portal.angle", "135");
    const struct map_portal *fp2 = map_portal_get_c(m, fp2_id);
    require_not_null(fp2);
    expect_near(fp2->angle, 135.0 * (M_PI / 180.0), 1e-6);

    session_select_set(&hosted_id, 1);
    engine_step();
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "portal.angle", "45");
    const struct map_portal *hp = map_portal_get_c(m, hosted_id);
    require_not_null(hp);
    expect_near(hp->angle, 0.0, 1e-6);

    // Undo / Redo reverts and reapplies freestanding portal angle edit.
    session_undo();
    fp2 = map_portal_get_c(m, fp2_id);
    require_not_null(fp2);
    expect_near(fp2->angle, 90.0 * (M_PI / 180.0), 1e-6);
    session_redo();
    fp2 = map_portal_get_c(m, fp2_id);
    require_not_null(fp2);
    expect_near(fp2->angle, 135.0 * (M_PI / 180.0), 1e-6);

    editor_test_end();
}


// -----------------------------------------------------------------------------
// Select (V): Filters, Objects Tree, Dual-Subtree Inspector & Live Pick
// -----------------------------------------------------------------------------

static void t_editor_select_filters_tree_and_inspector(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_tools_sel_XXXXXX");
    require(tmp.ok);

    char root[PATH_MAX] = {0}, cfg[PATH_MAX] = {0}, cache[PATH_MAX] = {0};
    char dir_w[PATH_MAX] = {0}, w1_png[PATH_MAX] = {0}, w2_png[PATH_MAX] = {0};
    test_join_path(root, sizeof(root), tmp.path, "root");
    test_join_path(cfg, sizeof(cfg), tmp.path, "assets.cfg");
    test_join_path(cache, sizeof(cache), tmp.path, "cache");
    test_join_path(dir_w, sizeof(dir_w), root, "textures/walls");
    test_join_path(w1_png, sizeof(w1_png), dir_w, "brick_a.png");
    test_join_path(w2_png, sizeof(w2_png), dir_w, "stone_b.png");
    require(dir_create_all(make_str_cstr(dir_w)));
    tools_test_write_png(w1_png, make_rgba(140, 80, 70, 255));
    tools_test_write_png(w2_png, make_rgba(100, 100, 110, 255));

    tools_test_full_begin();
    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = make_str_cstr(cfg),
        .cache_dir = make_str_cstr(cache),
        .default_root = make_str_cstr(root),
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));
    session_set_assets_db(db);

    session_set_zoom(1.0);
    session_set_cam_center(make_pt(4.0, 6.0));
    chrome_workspace_set_tool(session_tool_select, true);
    engine_step();

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);
    map_id lyr_a = lvl->active_layer;
    map_id lyr_b = editor_test_add_layer(lvl->id, "Upper Walls", lvl->layers.len);
    require(expect_ne(lyr_b, map_id_nil));
    expect(session_set_active_layer(lyr_a));

    // Create 1 Path (lyr_a), 3 Walls (distinct thicknesses 0.2, 0.4, 0.6), and 1 Portal hosted on w1.
    struct map_path pa = map_path_default();
    strbuf_set_cstr(&pa.name, "Cobble Road");
    map_curve_push(&pa.curve, make_pt(2.0, 2.0));
    map_curve_push(&pa.curve, make_pt(6.0, 2.0));
    map_id pid = session_add_path(lyr_a, &pa);
    map_path_free(&pa);

    struct map_wall w1 = map_wall_default();
    w1.style.scale = 0.8;
    strbuf_set_cstr(&w1.name, "North Wall");
    map_asset_ref_set(&w1.style.asset, str_lit("fs:default/textures/walls/brick_a.png"), 64, 64);
    map_curve_push(&w1.curve, make_pt(2.0, 4.0));
    map_curve_push(&w1.curve, make_pt(8.0, 4.0));
    map_id wid1 = session_add_wall(lyr_a, &w1);
    map_wall_free(&w1);

    struct map_wall w2 = map_wall_default();
    w2.style.scale = 1.6;
    w2.style.join = path_join_round;
    strbuf_set_cstr(&w2.name, "South Wall");
    map_curve_push(&w2.curve, make_pt(2.0, 6.0));
    map_curve_push(&w2.curve, make_pt(8.0, 6.0));
    map_id wid2 = session_add_wall(lyr_a, &w2);
    map_wall_free(&w2);

    struct map_wall w3 = map_wall_default();
    w3.style.scale = 2.4;
    strbuf_set_cstr(&w3.name, "High Wall");
    map_curve_push(&w3.curve, make_pt(2.0, 8.0));
    map_curve_push(&w3.curve, make_pt(8.0, 8.0));
    map_id wid3 = session_add_wall(lyr_b, &w3);
    map_wall_free(&w3);

    struct map_portal ptl = map_portal_default();
    ptl.host.id = wid1;
    ptl.host.seg.ix = 0;
    ptl.host.seg.t = 0.5;
    strbuf_set_cstr(&ptl.name, "Oak Door");
    map_id d1 = session_add_portal(lyr_a, &ptl);
    map_portal_free(&ptl);
    engine_step();

    // 1. Kind filter + Alt+Click solo + Layer scope filters both Objects tree & canvas pick.
    struct ui_panel *tp = ui_focus_panel();
    if (!tp) {
        tools_test_click_elem(test_loc_here(), chrome_view_tool, "panel", ev_mods_nil);
        tp = ui_focus_panel();
    }
    require_not_null(tp);
    struct ui_tree *tree = (struct ui_tree *) ui_layout_find_id(&tp->layout, str_lit("select.select_tree"));
    require_not_null(tree);

    // Shift+Click solos Wall; Shift+Click again restores all kinds.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.filter_wall", ev_mods_shift);
    expect_eq(ui_tree_user(tree, pid), ui_tree_node_nil);
    expect_ne(ui_tree_user(tree, wid1), ui_tree_node_nil);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.filter_wall", ev_mods_shift);
    expect_ne(ui_tree_user(tree, pid), ui_tree_node_nil);
    expect_ne(ui_tree_user(tree, wid1), ui_tree_node_nil);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.filter_wall", ev_mods_alt); // solo Wall
    expect_eq(ui_tree_user(tree, pid), ui_tree_node_nil);
    expect_ne(ui_tree_user(tree, wid1), ui_tree_node_nil);
    // Clicking path on canvas is blocked by Wall-only filter.
    tools_test_click_pos(editor_world_to_screen(make_pt(4.0, 2.0)), ev_mods_nil, 1);
    expect_eq(session_select_count(), 0U);

    // Alt+Click filter_wall again restores all kinds; Layer scope Active Layer hides wid3.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.filter_wall", ev_mods_alt);
    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "select.filter_layer", 1); // Active Layer
    expect_eq(ui_tree_user(tree, wid3), ui_tree_node_nil);
    tools_test_click_pos(editor_world_to_screen(make_pt(4.0, 8.0)), ev_mods_nil, 1);
    expect_eq(session_select_count(), 0U);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.filter_reset", ev_mods_nil);
    expect_ne(ui_tree_user(tree, wid3), ui_tree_node_nil);

    // 2. Objects tree: Layer bulk-select, Ctrl+Click, Shift+Click range, search & 2x-click inspect.
    struct rect tr_r = chrome_elem_rect(chrome_view_tool, str_lit("select.select_tree"));
    // Row 0 is top layer (Upper Walls), Row 1 is High Wall (wid3).
    tools_test_click_pos(tools_test_tree_row_pos(tr_r, 0), ev_mods_nil, 1); // Layer bulk-select Upper Walls -> wid3
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], wid3);

    // Click wid1, Shift+Click wid2 -> range-selects across visible rows; stays on Objects tab!
    ui_tree_node n_w1 = ui_tree_user(tree, wid1);
    ui_tree_node n_w2 = ui_tree_user(tree, wid2);
    require(n_w1 != ui_tree_node_nil && n_w2 != ui_tree_node_nil);
    tools_test_click_pos(tools_test_tree_row_pos(tr_r, n_w1), ev_mods_nil, 1);
    expect_eq(session_select_count(), 1U);
    tools_test_click_pos(tools_test_tree_row_pos(tr_r, n_w2), ev_mods_shift, 1);
    expect_ge(session_select_count(), 2U);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("select.select_tree")))); // stayed on Objects

    // Ctrl+Click wid3 adds it cleanly.
    tools_test_click_pos(tools_test_tree_row_pos(tr_r, 1), ev_mods_ctrl, 1);
    expect(session_is_selected(wid3));

    // Search filters tree; real 2-click double-click jumps to Inspector, hides Objects, and centers camera.
    session_center_on(make_pt(8.0, 8.0));
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.search", ev_mods_nil);
    tools_test_type_str("Cobble");
    expect_ne(ui_tree_user(tree, pid), ui_tree_node_nil);
    expect_eq(ui_tree_user(tree, wid1), ui_tree_node_nil);
    tools_test_dblclick_pos(tools_test_tree_row_pos(tr_r, 1), ev_mods_nil); // 2x-click Cobble Road
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("select.select_tree")))); // Objects hidden!
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("select.insp_summary")))); // Inspector shown!
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("path.scale")))); // delegated Path Inspector!

    // Clear search and select all 3 walls -> reused Wall Inspector batch edit preserves thickness!
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_objects", ev_mods_nil);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.search", ev_mods_nil);
    editor_test_press_key('a', ev_mods_ctrl);
    editor_test_press_key(ev_key_backspace, ev_mods_nil);

    const map_id three_walls[3] = { wid1, wid2, wid3 };
    session_select_set(three_walls, 3);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_inspector", ev_mods_nil);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("wall.join"))));

    // Edit Join -> Bevel across all 3 walls: preserves each wall's own scale (0.8, 1.6, 2.4).
    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "wall.join", 1);
    expect_eq(map_wall_get_c(m, wid1)->style.join, path_join_bevel);
    expect_eq(map_wall_get_c(m, wid2)->style.join, path_join_bevel);
    expect_eq(map_wall_get_c(m, wid3)->style.join, path_join_bevel);
    expect_near(map_wall_get_c(m, wid1)->style.scale, 0.8, 1e-9);
    expect_near(map_wall_get_c(m, wid2)->style.scale, 1.6, 1e-9);
    expect_near(map_wall_get_c(m, wid3)->style.scale, 2.4, 1e-9);

    // 3. Warm-amber live audition entity asset swap across all 3 walls via chrome_asset_slot.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "wall.asset", ev_mods_nil);
    expect(session_pick_active());
    expect_eq(session_pick_kind(), session_pick_entity);
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_assets);

    asset_id stone_aid = assets_uri_id(str_lit("fs:default/textures/walls/stone_b.png"));
    expect(session_pick_preview_asset(stone_aid));
    expect(session_pick_apply());
    expect_str_eq(strbuf_cstr(&map_wall_get_c(m, wid1)->style.asset.uri), "fs:default/textures/walls/stone_b.png");
    expect_str_eq(strbuf_cstr(&map_wall_get_c(m, wid2)->style.asset.uri), "fs:default/textures/walls/stone_b.png");
    expect_str_eq(strbuf_cstr(&map_wall_get_c(m, wid3)->style.asset.uri), "fs:default/textures/walls/stone_b.png");

    // 3b. Multi-wall closed/auto-smooth toggle commits as 1 atomic undo step.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "wall.closed", ev_mods_nil);
    expect(map_wall_get_c(m, wid1)->curve.closed);
    expect(map_wall_get_c(m, wid2)->curve.closed);
    expect(map_wall_get_c(m, wid3)->curve.closed);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "wall.auto_smooth", ev_mods_nil);
    expect(map_wall_get_c(m, wid1)->curve.catmull_rom);
    expect(map_wall_get_c(m, wid2)->curve.catmull_rom);
    expect(map_wall_get_c(m, wid3)->curve.catmull_rom);

    session_undo();
    expect(!map_wall_get_c(m, wid1)->curve.catmull_rom);
    expect(!map_wall_get_c(m, wid2)->curve.catmull_rom);
    expect(!map_wall_get_c(m, wid3)->curve.catmull_rom);
    session_undo();
    expect(!map_wall_get_c(m, wid1)->curve.closed);
    expect(!map_wall_get_c(m, wid2)->curve.closed);
    expect(!map_wall_get_c(m, wid3)->curve.closed);

    // 3c. Ctrl+F from Inspector switches to Objects and hides delegated Wall Inspector cleanly.
    editor_test_press_key('f', ev_mods_ctrl);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("select.select_tree"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("wall.join"))));
    editor_test_press_key(ev_key_escape, ev_mods_nil); // unfocus search input
    session_select_set(three_walls, 3);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_inspector", ev_mods_nil);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("wall.join"))));

    // 4. Mixed selection -> breakdown chips narrow to Walls -> reused Wall Inspector.
    const map_id mixed[3] = { pid, wid1, d1 };
    session_select_set(mixed, 3);
    engine_step();
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("wall.join"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("select.chip_walls"))));
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.chip_walls", ev_mods_nil);
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], wid1);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("wall.join"))));

    // 5. Layer move dropdown + Delete cascade (deleting wid1 removes hosted d1 too).
    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "select.insp_layer", 0); // Upper Walls (top)
    expect_eq(map_entity_layer_id(m, wid1), lyr_b);
    expect_eq(map_entity_layer_id(m, d1), lyr_b);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.insp_delete", ev_mods_nil);
    expect_null(map_wall_get_c(m, wid1));
    expect_null(map_portal_get_c(m, d1));
    expect_eq(session_select_count(), 0U);

    editor_test_end();
}


// -----------------------------------------------------------------------------
// Select (V): Marquee, Move (no double-move), Portal Slide/Detach & Node Edit
// -----------------------------------------------------------------------------

static void t_editor_select_canvas_interactions(void)
{
    editor_test_begin();
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(4.0, 6.0));
    chrome_workspace_set_tool(session_tool_select, true);
    engine_step();

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    struct map_wall w1 = map_wall_default();
    map_curve_push(&w1.curve, make_pt(2.0, 4.0));
    map_curve_push(&w1.curve, make_pt(8.0, 4.0));
    map_id wid1 = session_add_wall(lvl->active_layer, &w1);
    map_wall_free(&w1);

    struct map_wall w2 = map_wall_default();
    map_curve_push(&w2.curve, make_pt(2.0, 8.0));
    map_curve_push(&w2.curve, make_pt(8.0, 8.0));
    map_id wid2 = session_add_wall(lvl->active_layer, &w2);
    map_wall_free(&w2);

    struct map_portal ptl = map_portal_default();
    ptl.host.id = wid1;
    ptl.host.seg.ix = 0;
    ptl.host.seg.t = 0.25;
    map_id did = session_add_portal(lvl->active_layer, &ptl);
    map_portal_free(&ptl);
    engine_step();

    // 1. Marquee drag selects w1 + hosted d1 together; drag-move translates w1 WITHOUT double-moving d1.
    editor_drag_at(
            ev_button_left,
            editor_world_to_screen(make_pt(1.5, 3.5)),
            editor_world_to_screen(make_pt(8.5, 4.5)),
            ev_mods_nil);
    expect(session_is_selected(wid1));
    expect(session_is_selected(did));
    expect(!session_is_selected(wid2));

    editor_drag_at(
            ev_button_left,
            editor_world_to_screen(make_pt(6.0, 4.0)),
            editor_world_to_screen(make_pt(7.0, 5.0)),
            ev_mods_nil);
    const struct map_wall *mw1 = map_wall_get_c(m, wid1);
    const struct map_portal *md1 = map_portal_get_c(m, did);
    expect_near(mw1->curve.pts.v[0].pos.x, 3.0, 1e-9);
    expect_near(mw1->curve.pts.v[0].pos.y, 5.0, 1e-9);
    expect_eq(md1->host.id, wid1);
    expect_near(md1->host.seg.t, 0.25, 1e-9);

    // 2. Single hosted portal drag: slide on w1 -> re-anchor to w2 -> detach to freestanding.
    tools_test_click_pos(editor_world_to_screen(make_pt(4.5, 5.0)), ev_mods_nil, 1);
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], did);

    editor_drag_at(
            ev_button_left,
            editor_world_to_screen(make_pt(4.5, 5.0)),
            editor_world_to_screen(make_pt(6.0, 5.0)),
            ev_mods_nil);
    expect_eq(md1->host.id, wid1);
    expect_near(md1->host.seg.t, 0.5, 1e-6);

    editor_drag_at(
            ev_button_left,
            editor_world_to_screen(make_pt(6.0, 5.0)),
            editor_world_to_screen(make_pt(5.0, 8.0)),
            ev_mods_nil);
    expect_eq(md1->host.id, wid2);
    expect_near(md1->host.seg.t, 0.5, 1e-6);

    editor_drag_at(
            ev_button_left,
            editor_world_to_screen(make_pt(5.0, 8.0)),
            editor_world_to_screen(make_pt(5.0, 11.0)),
            ev_mods_nil);
    expect_eq(md1->host.id, map_id_nil);
    expect_near(md1->pos.y, 11.0, 1e-9);

    // 3. Real 2-click double-click wall enters curve node edit -> drag vertex -> Esc exits node edit.
    tools_test_dblclick_pos(editor_world_to_screen(make_pt(6.0, 8.0)), ev_mods_nil);
    expect_eq(editor_curve_edit_entity(), wid2);
    editor_drag_at(
            ev_button_left,
            editor_world_to_screen(make_pt(8.0, 8.0)),
            editor_world_to_screen(make_pt(9.0, 8.0)),
            ev_mods_nil);
    expect_near(map_wall_get_c(m, wid2)->curve.pts.v[1].pos.x, 9.0, 1e-9);

    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect_eq(editor_curve_edit_entity(), map_id_nil);
    expect_eq(session_select_count(), 1U);

    // Arrow key nudge moves selected entity; Delete removes it; Ctrl+A selects all remaining.
    editor_test_press_key(ev_key_right, ev_mods_nil);
    expect_near(map_wall_get_c(m, wid2)->curve.pts.v[1].pos.x, 10.0, 1e-9);
    editor_test_press_key(ev_key_delete, ev_mods_nil);
    expect_null(map_wall_get_c(m, wid2));

    editor_test_press_key('a', ev_mods_ctrl);
    expect_eq(session_select_count(), 2U); // wid1 + detached portal md1

    editor_test_end();
}


// -----------------------------------------------------------------------------
// Regression Tests: Drawer Hide/Switch, Select Curve Edit, Locks & Mid-Drag Undo
// -----------------------------------------------------------------------------

static void t_editor_drawer_hide_reset_and_hidden_asset_sync(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_tools_hide_XXXXXX");
    require(tmp.ok);

    char root[PATH_MAX] = {0}, cfg[PATH_MAX] = {0}, cache[PATH_MAX] = {0};
    char dir_w[PATH_MAX] = {0}, w_png[PATH_MAX] = {0};
    test_join_path(root, sizeof(root), tmp.path, "root");
    test_join_path(cfg, sizeof(cfg), tmp.path, "assets.cfg");
    test_join_path(cache, sizeof(cache), tmp.path, "cache");
    test_join_path(dir_w, sizeof(dir_w), root, "textures/walls");
    test_join_path(w_png, sizeof(w_png), dir_w, "slate_wall.png");
    require(dir_create_all(make_str_cstr(dir_w)));
    tools_test_write_png(w_png, make_rgba(90, 95, 105, 255));

    tools_test_full_begin();
    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = make_str_cstr(cfg),
        .cache_dir = make_str_cstr(cache),
        .default_root = make_str_cstr(root),
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));
    session_set_assets_db(db);

    session_set_zoom(1.0);
    session_set_cam_center(make_pt(8.0, 8.0));
    chrome_workspace_set_tool(session_tool_select, true);
    engine_step();

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    struct map_wall w = map_wall_default();
    map_curve_push(&w.curve, make_pt(2.0, 2.0));
    map_curve_push(&w.curve, make_pt(6.0, 2.0));
    map_id wid = session_add_wall(lvl->active_layer, &w);
    map_wall_free(&w);
    require(expect_ne(wid, map_id_nil));
    engine_step();

    // 1. Inspect wall in Select -> Inspector (wall_tool->inspecting = true).
    session_select_set(&wid, 1);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_inspector", ev_mods_nil);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("wall.join"))));

    // Same-frame tool switch (W) + canvas click must immediately start drawing (not stuck inspecting).
    struct pos draw_p0 = editor_world_to_screen(make_pt(3.0, 10.0));
    ev_inject_key('w', ev_state_down, ev_mods_nil);
    ev_inject_key('w', ev_state_up, ev_mods_nil);
    ev_inject_mouse(draw_p0, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    tools_test_click_pos(editor_world_to_screen(make_pt(7.0, 10.0)), ev_mods_nil, 1);
    editor_test_press_key(ev_key_return, ev_mods_nil);
    expect_eq(lvl->walls.len, 2U);

    // 2. Return to Select -> Inspector on wid, replace chrome_view_tool with Scene, switch to Wall
    //    without reopening tool drawer, pick a wall asset while hidden/replaced, then draw -> defaults.asset updated!
    chrome_workspace_set_tool(session_tool_select, true);
    session_select_set(&wid, 1);
    engine_step();
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("wall.join"))));

    chrome_show_slot(chrome_view_scene, chrome_slot_left);
    engine_step();
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_scene);

    chrome_workspace_set_tool(session_tool_wall, false);
    engine_step();
    expect_eq(session_tool(), session_tool_wall);
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_scene);

    asset_id wall_aid = assets_uri_id(str_lit("fs:default/textures/walls/slate_wall.png"));
    session_set_selected_asset(wall_aid);
    engine_step();

    tools_test_click_pos(editor_world_to_screen(make_pt(3.0, 12.0)), ev_mods_nil, 1);
    tools_test_click_pos(editor_world_to_screen(make_pt(8.0, 12.0)), ev_mods_nil, 1);
    editor_test_press_key(ev_key_return, ev_mods_nil);
    require(expect_eq(lvl->walls.len, 3U));
    expect_str_eq(
            strbuf_cstr(&lvl->walls.v[2].style.asset.uri),
            "fs:default/textures/walls/slate_wall.png");

    // Re-opening chrome_view_tool while Select is on Inspector re-binds inspection cleanly.
    chrome_workspace_set_tool(session_tool_select, true);
    session_select_set(&wid, 1);
    engine_step();
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("wall.join"))));
    chrome_hide(chrome_view_tool);
    engine_step();
    chrome_show_slot(chrome_view_tool, chrome_slot_left);
    engine_step();
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("wall.join"))));

    editor_test_end();
}

static void t_editor_select_curve_edit_cmds_and_locked(void)
{
    tools_test_full_begin();
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(6.0, 6.0));
    chrome_workspace_set_tool(session_tool_select, true);
    engine_step();

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    map_id lyr_u = lvl->active_layer;
    map_id lyr_l = editor_test_add_layer(lvl->id, "Locked Layer", lvl->layers.len);
    require(expect_ne(lyr_l, map_id_nil));
    expect(session_set_active_layer(lyr_u));

    // 3-point unlocked wall + locked wall.
    struct map_wall wu = map_wall_default();
    map_curve_push(&wu.curve, make_pt(2.0, 3.0));
    map_curve_push(&wu.curve, make_pt(6.0, 3.0));
    map_curve_push(&wu.curve, make_pt(10.0, 3.0));
    map_id wu_id = session_add_wall(lyr_u, &wu);
    map_wall_free(&wu);

    struct map_wall wl = map_wall_default();
    strbuf_set_cstr(&wl.name, "Locked Wall");
    map_curve_push(&wl.curve, make_pt(2.0, 7.0));
    map_curve_push(&wl.curve, make_pt(8.0, 7.0));
    map_id wl_id = session_add_wall(lyr_l, &wl);
    map_wall_free(&wl);
    expect(session_set_layer_locked(lyr_l, true));
    engine_step();

    // 1. Delete during Select curve node edit deletes hovered vertex (NOT entity).
    expect(!ui_scope_is_active(chrome_scope_editor_curve_edit));
    tools_test_dblclick_pos(editor_world_to_screen(make_pt(4.0, 3.0)), ev_mods_nil);
    expect_eq(editor_curve_edit_entity(), wu_id);
    expect(ui_scope_is_active(chrome_scope_editor_curve_edit));
    ui_cmd_t ce_hints[8] = {0};
    size_t ce_hints_n = ui_cmd_active_hints(ce_hints, array_len(ce_hints));
    require(expect_ge(ce_hints_n, 2U));
    expect_eq(ce_hints[0], chrome_cmd_curve_edit_hint_pts);
    expect_eq(ce_hints[1], chrome_cmd_curve_edit_hint_curve);
    ev_inject_mouse(editor_world_to_screen(make_pt(6.0, 3.0)), true);
    engine_step();
    editor_test_press_key(ev_key_delete, ev_mods_nil);
    const struct map_wall *mwu = map_wall_get_c(m, wu_id);
    require_not_null(mwu);
    expect_eq(mwu->curve.pts.len, 2U);
    expect_eq(editor_curve_edit_entity(), wu_id);
    expect(ui_scope_is_active(chrome_scope_editor_curve_edit));

    // 2. 1st Escape cancels active vertex drag; 2nd Escape exits curve edit.
    struct pos v1_px = editor_world_to_screen(make_pt(10.0, 3.0));
    ev_inject_mouse(v1_px, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(editor_world_to_screen(make_pt(11.0, 3.0)), true);
    engine_step();
    expect_near(mwu->curve.pts.v[1].pos.x, 11.0, 1e-9);

    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect_eq(editor_curve_edit_entity(), wu_id); // still in curve edit!
    expect(ui_scope_is_active(chrome_scope_editor_curve_edit));
    ev_inject_mouse(editor_world_to_screen(make_pt(12.0, 4.0)), true);
    engine_step();
    expect_near(mwu->curve.pts.v[1].pos.x, 11.0, 1e-9); // drag was canceled!
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();

    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect_eq(editor_curve_edit_entity(), map_id_nil);
    expect(!ui_scope_is_active(chrome_scope_editor_curve_edit));

    // 2b. Locking the active curve's layer before Delete must NOT delete a vertex.
    expect(session_curve_insert_vert(wu_id, 0, 0.5, nullptr));
    engine_step();
    struct pt mid_v = map_wall_get_c(m, wu_id)->curve.pts.v[1].pos;
    tools_test_dblclick_pos(editor_world_to_screen(make_pt(4.0, 3.0)), ev_mods_nil);
    expect_eq(editor_curve_edit_entity(), wu_id);
    expect(ui_scope_is_active(chrome_scope_editor_curve_edit));
    ev_inject_mouse(editor_world_to_screen(mid_v), true);
    engine_step();
    size_t pts_before_lock = map_wall_get_c(m, wu_id)->curve.pts.len;
    expect_eq(pts_before_lock, 3U);
    expect(session_set_layer_locked(lyr_u, true));
    editor_test_press_key(ev_key_delete, ev_mods_nil);
    expect_eq(map_wall_get_c(m, wu_id)->curve.pts.len, pts_before_lock);
    expect_eq(editor_curve_edit_entity(), map_id_nil);
    expect(!ui_scope_is_active(chrome_scope_editor_curve_edit));
    expect(session_set_layer_locked(lyr_u, false));
    engine_step();

    // 2c. Non-canvas selection change (e.g. Select Objects tree click) clears stale curve-edit mode.
    tools_test_dblclick_pos(editor_world_to_screen(make_pt(4.0, 3.0)), ev_mods_nil);
    expect_eq(editor_curve_edit_entity(), wu_id);
    expect(ui_scope_is_active(chrome_scope_editor_curve_edit));
    session_select_set(&wl_id, 1);
    engine_step();
    expect_eq(editor_curve_edit_entity(), map_id_nil);
    expect(!ui_scope_is_active(chrome_scope_editor_curve_edit));

    // 3. Locked-layer guards: locked wall cannot be deleted, nudged, edited, reparented, or picked.
    session_select_set(&wl_id, 1);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_inspector", ev_mods_nil);
    struct ui_panel *tp = ui_focus_panel();
    if (!tp) {
        tools_test_click_elem(test_loc_here(), chrome_view_tool, "panel", ev_mods_nil);
        tp = ui_focus_panel();
    }
    require_not_null(tp);
    const struct ui_widget *w_del = ui_layout_find_id(&tp->layout, str_lit("select.insp_delete"));
    const struct ui_widget *w_lyr = ui_layout_find_id(&tp->layout, str_lit("select.insp_layer"));
    const struct ui_widget *w_asset = ui_layout_find_id(&tp->layout, str_lit("wall.asset"));
    const struct ui_widget *w_flip = ui_layout_find_id(&tp->layout, str_lit("wall.flip"));
    require(w_del && w_lyr && w_asset && w_flip);
    expect(w_del->disabled);
    expect(w_lyr->disabled);
    expect(w_asset->disabled);
    expect(w_flip->disabled);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "wall.asset", ev_mods_nil);
    expect(!session_pick_active());
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "wall.flip", ev_mods_nil);
    expect(!map_wall_get_c(m, wl_id)->style.flip);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.insp_delete", ev_mods_nil);
    expect_not_null(map_wall_get_c(m, wl_id));

    editor_test_press_key(ev_key_right, ev_mods_nil);
    expect_near(map_wall_get_c(m, wl_id)->curve.pts.v[0].pos.x, 2.0, 1e-9);
    editor_test_press_key(ev_key_delete, ev_mods_nil);
    expect_not_null(map_wall_get_c(m, wl_id));

    // Mixed unlocked + locked selection: Shift+Range skips locked; Delete deletes ONLY unlocked wall.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_objects", ev_mods_nil);
    struct ui_tree *tree = (struct ui_tree *) ui_layout_find_id(&tp->layout, str_lit("select.select_tree"));
    require_not_null(tree);
    ui_tree_node n_u = ui_tree_user(tree, wu_id);
    ui_tree_node n_l = ui_tree_user(tree, wl_id);
    require(n_u != ui_tree_node_nil && n_l != ui_tree_node_nil);
    struct rect tr_r = chrome_elem_rect(chrome_view_tool, str_lit("select.select_tree"));
    tools_test_click_pos(tools_test_tree_row_pos(tr_r, n_u), ev_mods_nil, 1);
    tools_test_click_pos(tools_test_tree_row_pos(tr_r, n_l), ev_mods_shift, 1);
    expect(session_is_selected(wu_id));
    expect(!session_is_selected(wl_id));

    const map_id both[2] = { wu_id, wl_id };
    session_select_set(both, 2);
    engine_step();
    editor_test_press_key(ev_key_delete, ev_mods_nil);
    expect_null(map_wall_get_c(m, wu_id));
    expect_not_null(map_wall_get_c(m, wl_id));

    editor_test_end();
}

static void t_editor_ruler_toggle_and_pan_cancel_drags(void);

static void t_editor_mid_drag_undo_cancels_drags(void)
{
    editor_test_begin();
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(6.0, 6.0));
    chrome_workspace_set_tool(session_tool_select, true);
    engine_step();

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    struct map_wall w = map_wall_default();
    map_curve_push(&w.curve, make_pt(2.0, 4.0));
    map_curve_push(&w.curve, make_pt(8.0, 4.0));
    map_id wid = session_add_wall(lvl->active_layer, &w);
    map_wall_free(&w);
    require(expect_ne(wid, map_id_nil));
    engine_step();

    // 1. Mid-drag Ctrl+Z in Select move drag cancels drag and reverts wall cleanly.
    const struct map_wall *mw = map_wall_get_c(m, wid);
    ev_inject_mouse(editor_world_to_screen(make_pt(5.0, 4.0)), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(editor_world_to_screen(make_pt(6.0, 5.0)), true);
    engine_step();
    expect_near(mw->curve.pts.v[0].pos.x, 3.0, 1e-9);

    editor_test_press_key('z', ev_mods_ctrl);
    expect_near(mw->curve.pts.v[0].pos.x, 2.0, 1e-9);
    ev_inject_mouse(editor_world_to_screen(make_pt(8.0, 7.0)), true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_near(mw->curve.pts.v[0].pos.x, 2.0, 1e-9);

    // 2. Mid-drag Ctrl+Z in Select curve_edit cancels drag cleanly.
    tools_test_dblclick_pos(editor_world_to_screen(make_pt(5.0, 4.0)), ev_mods_nil);
    expect_eq(editor_curve_edit_entity(), wid);
    ev_inject_mouse(editor_world_to_screen(make_pt(8.0, 4.0)), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(editor_world_to_screen(make_pt(10.0, 4.0)), true);
    engine_step();
    expect_near(mw->curve.pts.v[1].pos.x, 10.0, 1e-9);

    editor_test_press_key('z', ev_mods_ctrl);
    expect_near(mw->curve.pts.v[1].pos.x, 8.0, 1e-9);
    ev_inject_mouse(editor_world_to_screen(make_pt(11.0, 5.0)), true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_near(mw->curve.pts.v[1].pos.x, 8.0, 1e-9);
    editor_test_press_key(ev_key_escape, ev_mods_nil);

    // 3. Mid-drag Ctrl+Z in Portal wall-snap drag cancels drag and does not add portal on release.
    chrome_workspace_set_tool(session_tool_portal, false);
    engine_step();
    ev_inject_mouse(editor_world_to_screen(make_pt(5.0, 4.02)), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(editor_world_to_screen(make_pt(6.5, 4.02)), true);
    engine_step();

    editor_test_press_key('z', ev_mods_ctrl);
    ev_inject_mouse(editor_world_to_screen(make_pt(7.0, 4.02)), true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_eq(lvl->portals.len, 0U);

    editor_test_end();
    t_editor_ruler_toggle_and_pan_cancel_drags();
}


// -----------------------------------------------------------------------------
// Tool Toggle Shortcuts (Wall F/E/C/S, Path C/S, Portal F/S) & Draw Defaults
// -----------------------------------------------------------------------------

static void t_editor_tool_toggle_shortcuts(void)
{
    editor_test_begin();
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(6.0, 6.0));

    struct map *m = session_map();
    const struct map_level *lvl = map_active_level_c(m);
    require_not_null(lvl);

    // 1. Wall tool: pre-draw shortcuts F/E/C/S apply to defaults & newly drawn wall.
    chrome_workspace_set_tool(session_tool_wall, true);
    engine_step();
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("wall.auto_smooth"))));

    editor_test_press_key('f', ev_mods_nil); // flip -> true
    editor_test_press_key('e', ev_mods_nil); // end_caps -> false
    editor_test_press_key('c', ev_mods_nil); // closed -> true
    editor_test_press_key('s', ev_mods_nil); // auto_smooth -> true

    tools_test_click_pos(editor_world_to_screen(make_pt(2.0, 2.0)), ev_mods_nil, 1);
    tools_test_click_pos(editor_world_to_screen(make_pt(6.0, 2.0)), ev_mods_nil, 1);
    tools_test_click_pos(editor_world_to_screen(make_pt(6.0, 5.0)), ev_mods_nil, 1);
    editor_test_press_key(ev_key_return, ev_mods_nil);
    require(expect_eq(lvl->walls.len, 1U));

    map_id wid = lvl->walls.v[0].id;
    const struct map_wall *mw = map_wall_get_c(m, wid);
    require_not_null(mw);
    expect(mw->style.flip);
    expect(!mw->style.end_cap.enabled);
    expect(mw->curve.closed);
    expect(mw->curve.catmull_rom);

    // Post-draw edit mode with tool panel CLOSED: shortcuts still toggle & commit to entity.
    chrome_hide(chrome_view_tool);
    engine_step();
    editor_test_press_key('f', ev_mods_nil);
    editor_test_press_key('e', ev_mods_nil);
    editor_test_press_key('c', ev_mods_nil);
    editor_test_press_key('s', ev_mods_nil);

    mw = map_wall_get_c(m, wid);
    expect(!mw->style.flip);
    expect(mw->style.end_cap.enabled);
    expect(!mw->curve.closed);
    expect(!mw->curve.catmull_rom);

    // Undo while panel hidden, then press S again -> sync guard prevents stale checkbox state.
    editor_test_press_key('z', ev_mods_ctrl);
    expect(map_wall_get_c(m, wid)->curve.catmull_rom);
    editor_test_press_key('s', ev_mods_nil);
    expect(!map_wall_get_c(m, wid)->curve.catmull_rom);

    // 2. Path tool: toggle C/S mid-draw (panel open) and post-draw (panel closed).
    chrome_workspace_set_tool(session_tool_path, true);
    engine_step();
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("path.auto_smooth"))));

    tools_test_click_pos(editor_world_to_screen(make_pt(2.0, 8.0)), ev_mods_nil, 1);
    tools_test_click_pos(editor_world_to_screen(make_pt(5.0, 8.0)), ev_mods_nil, 1);
    editor_test_press_key('c', ev_mods_nil);
    editor_test_press_key('s', ev_mods_nil);
    tools_test_click_pos(editor_world_to_screen(make_pt(5.0, 10.0)), ev_mods_nil, 1);
    editor_test_press_key(ev_key_return, ev_mods_nil);
    require(expect_eq(lvl->paths.len, 1U));

    map_id pid = lvl->paths.v[0].id;
    const struct map_path *mp = map_path_get_c(m, pid);
    require_not_null(mp);
    expect(mp->curve.closed);
    expect(mp->curve.catmull_rom);

    // Closed path disables Start/End style dropdowns (clicking them must not open a menu).
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "path.start_style", ev_mods_nil);
    expect(!ui_menu_is_open(nullptr));
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "path.end_style", ev_mods_nil);
    expect(!ui_menu_is_open(nullptr));

    chrome_hide(chrome_view_tool);
    engine_step();
    editor_test_press_key('c', ev_mods_nil);
    editor_test_press_key('s', ev_mods_nil);
    mp = map_path_get_c(m, pid);
    expect(!mp->curve.closed);
    expect(!mp->curve.catmull_rom);

    // 3. Portal tool: F flips and S disables Snap to Walls (both open & closed panel).
    chrome_workspace_set_tool(session_tool_portal, true);
    engine_step();
    editor_test_press_key('f', ev_mods_nil); // flip -> true
    editor_test_press_key('s', ev_mods_nil); // snap_to_walls -> false

    // Click right on wall wid (4.0, 2.0): because snap_to_walls is off, portal is freestanding.
    tools_test_click_pos(editor_world_to_screen(make_pt(4.0, 2.0)), ev_mods_nil, 1);
    require(expect_eq(lvl->portals.len, 1U));
    expect_eq(lvl->portals.v[0].host.id, map_id_nil);
    expect(lvl->portals.v[0].flipped);

    // Hide tool panel, press S (snap -> true), F (flip -> false), C (cut_wall -> false),
    // click wall -> hosted, unflipped, cut_wall == false (no visual cutout).
    chrome_hide(chrome_view_tool);
    engine_step();
    editor_test_press_key('s', ev_mods_nil);
    editor_test_press_key('f', ev_mods_nil);
    editor_test_press_key('c', ev_mods_nil);
    tools_test_click_pos(editor_world_to_screen(make_pt(4.0, 2.0)), ev_mods_nil, 1);
    require(expect_eq(lvl->portals.len, 2U));
    expect_eq(lvl->portals.v[1].host.id, wid);
    expect(!lvl->portals.v[1].flipped);
    expect(!lvl->portals.v[1].cut.enabled);

    // 4. Idle Esc exits creation tools (Portal, Wall, Path) back to Select (V).
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect_eq(session_tool(), session_tool_select);

    chrome_workspace_set_tool(session_tool_wall, false);
    engine_step();
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect_eq(session_tool(), session_tool_select);

    chrome_workspace_set_tool(session_tool_path, false);
    engine_step();
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect_eq(session_tool(), session_tool_select);

    // 5. Live tint preview: dragging inside open wall.tint popover updates entity immediately.
    chrome_show_slot(chrome_view_tool, chrome_slot_left);
    session_select_set(&wid, 1);
    engine_step();
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_inspector", ev_mods_nil);
    struct rgba tint_before = map_wall_get_c(m, wid)->style.tint;
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "wall.tint.swatch", ev_mods_nil);
    require(expect(ui_color_is_open(nullptr)));

    struct rect pop = ui_color_popover_rect();
    require(expect(!rect_is_nil(pop)));
    struct pos sv_a = make_pos(pop.x + pop.w / 2, pop.y + 40);
    struct pos sv_b = make_pos(pop.x + pop.w - 20, pop.y + 80);
    ev_inject_mouse(sv_a, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    expect(ui_color_is_open(nullptr));
    struct rgba tint_live_1 = map_wall_get_c(m, wid)->style.tint;
    expect(!rgba_eq(tint_live_1, tint_before));

    ev_inject_mouse(sv_b, true);
    engine_step();
    expect(ui_color_is_open(nullptr));
    struct rgba tint_live_2 = map_wall_get_c(m, wid)->style.tint;
    expect(!rgba_eq(tint_live_2, tint_live_1));

    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!ui_color_is_open(nullptr));

    // Coalesced drag reverts in 1 atomic undo step.
    session_undo();
    expect(rgba_eq(map_wall_get_c(m, wid)->style.tint, tint_before));

    // 6. Closing a drawn path with a pulled cubic handle preserves map_seg_cubic.
    chrome_workspace_set_tool(session_tool_path, true);
    engine_step();
    struct pos p0_px = editor_world_to_screen(make_pt(2.0, 5.0));
    struct pos p1_px = editor_world_to_screen(make_pt(6.0, 5.0));
    struct pos p2_px = editor_world_to_screen(make_pt(4.0, 8.0));
    struct pos p2_pull = editor_world_to_screen(make_pt(2.5, 8.0));
    tools_test_click_pos(p0_px, ev_mods_nil, 1);
    tools_test_click_pos(p1_px, ev_mods_nil, 1);
    ev_inject_mouse(p2_px, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(p2_pull, true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    // Hover back onto p0 to trigger close_hover, then click to close.
    ev_inject_mouse(p0_px, true);
    engine_step();
    tools_test_click_pos(p0_px, ev_mods_nil, 1);
    require(expect_eq(lvl->paths.len, 2U));
    const struct map_path *closed_p = &lvl->paths.v[1];
    expect(closed_p->curve.closed);
    require(expect_eq(closed_p->curve.pts.len, 3U));
    expect_eq(closed_p->curve.segs.v[2].kind, map_seg_cubic);

    // 7. Undo deleting an actively-edited curve entity + cancel_drag clears edit mode cleanly.
    map_id closed_id = closed_p->id;
    expect_eq(editor_curve_edit_entity(), closed_id);
    session_undo(); // deletes closed_id
    expect_null(map_path_get_c(m, closed_id));
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect_eq(editor_curve_edit_entity(), map_id_nil);

    // 8. Select move drag: failed move step (e.g. locked layer mid-drag) must not
    //    advance drag.applied, so subsequent moves stay aligned with cursor delta.
    chrome_workspace_set_tool(session_tool_select, true);
    engine_step();
    map_id lyr_id = lvl->active_layer;
    struct map_path mp_drag = map_path_default();
    map_curve_push(&mp_drag.curve, make_pt(2.0, 8.0));
    map_curve_push(&mp_drag.curve, make_pt(4.0, 8.0));
    map_id drag_pid = session_add_path(lyr_id, &mp_drag);
    map_path_free(&mp_drag);
    require(expect_ne(drag_pid, map_id_nil));
    session_select_set(&drag_pid, 1);
    engine_step();

    struct pos d0 = editor_world_to_screen(make_pt(3.0, 8.0));
    struct pos d1 = editor_world_to_screen(make_pt(4.0, 8.0)); // +1
    struct pos d2 = editor_world_to_screen(make_pt(8.0, 8.0)); // +5 (while locked -> fails)
    struct pos d3 = editor_world_to_screen(make_pt(5.0, 8.0)); // +2 (unlocked -> +2 total)
    ev_inject_mouse(d0, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(d1, true);
    engine_step();
    expect_near(map_path_get_c(m, drag_pid)->curve.pts.v[0].pos.x, 3.0, 1e-6);

    map_active_layer(m)->locked = true;
    ev_inject_mouse(d2, true);
    engine_step();
    expect_near(map_path_get_c(m, drag_pid)->curve.pts.v[0].pos.x, 3.0, 1e-6);

    map_active_layer(m)->locked = false;
    ev_inject_mouse(d3, true);
    engine_step();
    expect_near(map_path_get_c(m, drag_pid)->curve.pts.v[0].pos.x, 4.0, 1e-6);

    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();

    editor_test_end();
}

static void t_editor_portal_object_asset(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_editor_portal_obj_XXXXXX");
    require(dir.ok);

    locus_cleanup(strbuf_free) struct strbuf cfg_p = {0};
    locus_cleanup(strbuf_free) struct strbuf cache_p = {0};
    locus_cleanup(strbuf_free) struct strbuf root_p = {0};
    path_join(&cfg_p, make_str_cstr(dir.path), str_lit("assets.cfg"));
    path_join(&cache_p, make_str_cstr(dir.path), str_lit("cache"));
    path_join(&root_p, make_str_cstr(dir.path), str_lit("assets"));
    require(dir_create_all(strbuf_str(&cache_p)));
    require(dir_create_all(strbuf_str(&root_p)));

    struct image img = image_new(256, 64);
    for (size_t i = 0; i < (size_t) img.w * img.h; ++i)
        img.px[i] = make_rgba(180, 120, 70, 255);
    locus_cleanup(image_buf_free) struct image_buf png =
            image_encode(&img, (struct image_opts) { .format = image_format_png });
    image_free(&img);
    require(png.data && png.len);

    const char *rels[] = {
        "textures/portals/oak_door.png",
        "textures/objects/stone_arch.png",
        "textures/walls/brick_wall.png",
    };
    for (size_t i = 0; i < array_len(rels); ++i) {
        locus_cleanup(strbuf_free) struct strbuf p = {0};
        path_join(&p, strbuf_str(&root_p), make_str_cstr(rels[i]));
        require(dir_create_all(path_parent(strbuf_str(&p))));
        test_write_file(test_loc_here(), strbuf_cstr(&p), png.data, png.len);
    }

    asset_id id_door = assets_uri_id(str_lit("fs:default/textures/portals/oak_door.png"));
    asset_id id_arch = assets_uri_id(str_lit("fs:default/textures/objects/stone_arch.png"));
    asset_id id_wall = assets_uri_id(str_lit("fs:default/textures/walls/brick_wall.png"));

    editor_test_begin();
    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = strbuf_str(&cfg_p),
        .cache_dir = strbuf_str(&cache_p),
        .default_root = strbuf_str(&root_p),
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));
    session_set_assets_db(db);

    session_set_zoom(1.0);
    session_set_cam_center(make_pt(8.0, 8.0));

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    struct map_wall w = map_wall_default();
    map_curve_push(&w.curve, make_pt(2.0, 4.0));
    map_curve_push(&w.curve, make_pt(12.0, 4.0));
    map_id wid = session_add_wall(lvl->active_layer, &w);
    map_wall_free(&w);
    require(expect_ne(wid, map_id_nil));

    // Portal tool accepts regular object assets as well as portal assets, and ignores walls.
    chrome_workspace_set_tool(session_tool_portal, true);
    engine_step();

    session_set_selected_asset(id_arch);
    engine_step();
    // Selecting a wall asset must be ignored by the Portal tool (keeps id_arch).
    session_set_selected_asset(id_wall);
    engine_step();

    tools_test_click_pos(editor_world_to_screen(make_pt(5.0, 4.02)), ev_mods_nil, 1);
    require(expect_eq(lvl->portals.len, 1U));
    expect_eq(lvl->portals.v[0].host.id, wid);
    expect_eq(lvl->portals.v[0].asset.asset_id, id_arch);
    expect(lvl->portals.v[0].cut.enabled);

    // Selecting a normal portal asset still works, and swapping it to an object via pick works too.
    session_set_selected_asset(id_door);
    engine_step();
    tools_test_click_pos(editor_world_to_screen(make_pt(9.0, 4.02)), ev_mods_nil, 1);
    require(expect_eq(lvl->portals.len, 2U));
    map_id p2_id = lvl->portals.v[1].id;
    expect_eq(lvl->portals.v[1].asset.asset_id, id_door);

    require(session_pick_begin_entities(&p2_id, 1, asset_kind_portal));
    expect(session_pick_preview_asset(id_arch));
    expect(session_pick_apply());
    expect_eq(map_portal_get_c(m, p2_id)->asset.asset_id, id_arch);

    editor_test_end();
}

static void t_editor_curve_edit_level_switch(void)
{
    editor_test_begin();
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(8.0, 8.0));

    struct map *m = session_map();
    require_not_null(m);
    map_id lvl1_id = m->active_level;
    map_id lvl2_id = session_add_level(str_lit("Upper"), 1);
    require(expect_ne(lvl2_id, map_id_nil));
    expect(session_set_active_level(lvl1_id));

    // 1. Path curve-edit binding clears on PgUp (panel open) and edits do not mutate lvl1.
    chrome_workspace_set_tool(session_tool_path, true);
    engine_step();
    tools_test_click_pos(editor_world_to_screen(make_pt(3.0, 4.0)), ev_mods_nil, 1);
    tools_test_click_pos(editor_world_to_screen(make_pt(9.0, 4.0)), ev_mods_nil, 1);
    editor_test_press_key(ev_key_return, ev_mods_nil);

    const struct map_level *lvl1 = map_level_c(m, lvl1_id);
    require_not_null(lvl1);
    require(expect_eq(lvl1->paths.len, 1U));
    map_id pid = lvl1->paths.v[0].id;
    expect_eq(editor_curve_edit_entity(), pid);

    editor_test_press_key(ev_key_page_up, ev_mods_nil);
    expect_eq(m->active_level, lvl2_id);
    expect_eq(editor_curve_edit_entity(), map_id_nil);

    tools_test_set_slider(test_loc_here(), chrome_view_tool, "path.scale", "2.0");
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "path.flip", ev_mods_nil);
    const struct map_path *mp = map_path_get_c(m, pid);
    require_not_null(mp);
    expect_near(mp->style.scale, 1.0, 1e-9);
    expect(!mp->style.flip);

    editor_test_press_key(ev_key_page_down, ev_mods_nil);
    expect_eq(m->active_level, lvl1_id);
    expect_eq(editor_curve_edit_entity(), map_id_nil);

    // 2. Wall curve-edit binding clears on PgUp (panel open) and edits do not mutate lvl1.
    chrome_workspace_set_tool(session_tool_wall, true);
    engine_step();
    tools_test_click_pos(editor_world_to_screen(make_pt(3.0, 7.0)), ev_mods_nil, 1);
    tools_test_click_pos(editor_world_to_screen(make_pt(9.0, 7.0)), ev_mods_nil, 1);
    editor_test_press_key(ev_key_return, ev_mods_nil);

    require(expect_eq(lvl1->walls.len, 1U));
    map_id wid = lvl1->walls.v[0].id;
    expect_eq(editor_curve_edit_entity(), wid);

    editor_test_press_key(ev_key_page_up, ev_mods_nil);
    expect_eq(m->active_level, lvl2_id);
    expect_eq(editor_curve_edit_entity(), map_id_nil);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "wall.flip", ev_mods_nil);
    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "wall.join", 2);
    const struct map_wall *mw = map_wall_get_c(m, wid);
    require_not_null(mw);
    expect(!mw->style.flip);
    expect_eq(mw->style.join, path_join_miter);

    // 3. Wall curve-edit binding also clears when switching levels with the tool drawer hidden.
    editor_test_press_key(ev_key_page_down, ev_mods_nil);
    expect_eq(m->active_level, lvl1_id);
    tools_test_click_pos(editor_world_to_screen(make_pt(3.0, 10.0)), ev_mods_nil, 1);
    tools_test_click_pos(editor_world_to_screen(make_pt(9.0, 10.0)), ev_mods_nil, 1);
    editor_test_press_key(ev_key_return, ev_mods_nil);
    require(expect_eq(lvl1->walls.len, 2U));
    map_id wid2 = lvl1->walls.v[1].id;
    bool wid2_flip = map_wall_get_c(m, wid2)->style.flip;
    expect_eq(editor_curve_edit_entity(), wid2);

    chrome_hide(chrome_view_tool);
    engine_step();
    editor_test_press_key(ev_key_page_up, ev_mods_nil);
    expect_eq(m->active_level, lvl2_id);
    expect_eq(editor_curve_edit_entity(), map_id_nil);

    editor_test_press_key('f', ev_mods_nil);
    expect_eq(map_wall_get_c(m, wid2)->style.flip, wid2_flip);

    editor_test_end();
}

static void t_editor_ruler_toggle_and_pan_cancel_drags(void)
{
    editor_test_begin();
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(6.0, 6.0));
    chrome_workspace_set_tool(session_tool_select, true);
    engine_step();

    struct editor *ed = chrome_state(chrome_view_editor);
    require_not_null(ed);
    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    // 1. Enabling Ruler mid-drag (via 'u' -> chrome_cmd_editor_toggle_ruler) cancels active Select drag.
    struct map_wall w = map_wall_default();
    map_curve_push(&w.curve, make_pt(2.0, 5.0));
    map_curve_push(&w.curve, make_pt(8.0, 5.0));
    map_id wid = session_add_wall(lvl->active_layer, &w);
    map_wall_free(&w);
    require(expect_ne(wid, map_id_nil));
    engine_step();

    const struct map_wall *mw = map_wall_get_c(m, wid);
    ev_inject_mouse(editor_world_to_screen(make_pt(5.0, 5.0)), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(editor_world_to_screen(make_pt(6.0, 6.0)), true);
    engine_step();
    expect_near(mw->curve.pts.v[0].pos.x, 3.0, 1e-9);

    editor_test_press_key('u', ev_mods_nil);
    expect(session_ruler());
    expect_near(mw->curve.pts.v[0].pos.x, 3.0, 1e-9);
    ev_inject_mouse(editor_world_to_screen(make_pt(7.0, 7.0)), true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_near(mw->curve.pts.v[0].pos.x, 3.0, 1e-9);

    editor_test_press_key('u', ev_mods_nil);
    expect(!session_ruler());

    // 2. Right-button pan transitioning past threshold cancels active tool drag while keeping pan.
    struct pt cam0 = session_cam_center();
    struct pos drag_p0 = editor_world_to_screen(make_pt(6.0, 6.0));
    struct pos drag_p1 = editor_world_to_screen(make_pt(7.0, 7.0));
    ev_inject_mouse(drag_p0, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(drag_p1, true);
    engine_step();
    expect_near(mw->curve.pts.v[0].pos.x, 4.0, 1e-9);

    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(make_pos(drag_p1.x + 24, drag_p1.y), true);
    engine_step();
    expect(ed->pan.active);
    expect_lt(session_cam_center().x, cam0.x - 0.1);
    expect_near(mw->curve.pts.v[0].pos.x, 4.0, 1e-9);

    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect(!ed->pan.active);
    expect_near(mw->curve.pts.v[0].pos.x, 4.0, 1e-9);

    // 3. Right-button pan transitioning past threshold cancels active ruler drag while keeping pan.
    editor_test_press_key('u', ev_mods_nil);
    expect(session_ruler());
    ev_inject_mouse(drag_p0, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    expect(ed->ruler_drag.active);

    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(make_pos(drag_p0.x + 24, drag_p0.y), true);
    engine_step();
    expect(ed->pan.active);
    expect(!ed->ruler_drag.active);

    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    editor_test_press_key('u', ev_mods_nil);
    expect(!session_ruler());

    // 4. Ctrl+A mid-drag in Select tool is ignored and does not pull unselected entities into drag.
    struct map_wall w2 = map_wall_default();
    map_curve_push(&w2.curve, make_pt(2.0, 2.0));
    map_curve_push(&w2.curve, make_pt(8.0, 2.0));
    map_id wid2 = session_add_wall(lvl->active_layer, &w2);
    map_wall_free(&w2);
    require(expect_ne(wid2, map_id_nil));
    session_select_set(&wid, 1);
    session_set_cam_center(make_pt(6.0, 6.0));
    engine_step();

    const struct map_wall *mw2 = map_wall_get_c(m, wid2);
    struct pos p_w1 = editor_world_to_screen(make_pt(7.0, 7.0));
    ev_inject_mouse(p_w1, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(editor_world_to_screen(make_pt(8.0, 7.0)), true);
    engine_step();
    editor_test_press_key('a', ev_mods_ctrl);
    expect_eq(session_select_count(), 1U);
    ev_inject_mouse(editor_world_to_screen(make_pt(9.0, 7.0)), true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_near(mw2->curve.pts.v[0].pos.x, 2.0, 1e-9);

    // 5. Right-button pan cancels active text_edit.dragging flag.
    ed->text_edit.dragging = true;
    struct pos tp0 = editor_world_to_screen(make_pt(6.0, 6.0));
    ev_inject_mouse(tp0, true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(make_pos(tp0.x + 24, tp0.y), true);
    engine_step();
    expect(ed->pan.active);
    expect(!ed->text_edit.dragging);
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    engine_step();

    // 6. Exiting Area ring pick mode via Escape syncs [All | Pick] buttons cleanly.
    struct map_area ma = map_area_default();
    struct map_curve mc = {0};
    require(map_area_shape_rect(make_pt(1.0, 1.0), make_pt(4.0, 4.0), &mc));
    require(expect_ne(map_area_add_ring(&ma, &mc), map_area_ring_nil));
    map_curve_free(&mc);
    map_id area_id = session_add_area(lvl->id, &ma);
    map_area_free(&ma);
    require(expect_ne(area_id, map_id_nil));
    struct map_area_op fop = map_area_op_default(map_area_op_floor);
    map_id fop_id = session_add_area_op(area_id, lvl->active_layer, &fop);
    map_area_op_free(&fop);
    require(expect_ne(fop_id, map_id_nil));
    session_select_set(&area_id, 1);
    chrome_workspace_set_tool(session_tool_area, true);
    engine_step();
    struct rect pick_r = chrome_elem_rect(chrome_view_tool, str_lit("op_target_pick"));
    require(expect(!rect_is_nil(pick_r)));
    ev_inject_mouse(make_pos(pick_r.x + pick_r.w / 2, pick_r.y + pick_r.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect(chrome_workspace_area_pick());
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!chrome_workspace_area_pick());
    // Clicking Pick again works immediately because [All | Pick] synced back to All.
    ev_inject_mouse(make_pos(pick_r.x + pick_r.w / 2, pick_r.y + pick_r.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect(chrome_workspace_area_pick());
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!chrome_workspace_area_pick());

    editor_test_end();
}
