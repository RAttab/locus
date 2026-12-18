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

static void tools_test_pick_dropdown(
        struct test_loc loc, enum chrome_view view, const char *elem, size_t item_ix)
{
    test_scope_push(loc, "dd=%s.%s[%zu]", chrome_view_str(view), elem, item_ix);
    tools_test_click_elem(loc, view, elem, ev_mods_nil);
    struct rect mr = chrome_elem_rect(view, str_lit("menu"));
    require(expect_gt(mr.w, 0));
    unit y = mr.y + ui_st.menu.pad.h + (unit) item_ix * ui_st.menu.row_h + ui_st.menu.row_h / 2;
    tools_test_click_pos(make_pos(mr.x + mr.w / 2, y), ev_mods_nil, 1);
    test_scope_pop();
}

static void tools_test_type_str(const char *s)
{
    for (const unsigned char *p = (const unsigned char *) s; *p; ++p)
        ev_inject_text((uint32_t) *p);
    engine_step();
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
    return make_pos(vp.x + vp.w / 2, vp.y + (unit) row_ix * ui_st.tree.row_h + ui_st.tree.row_h / 2);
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

    // Edit Width, Align, Start Fade / Last Segment, End Triangle -> updates live entity.
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "path.width", "1.5");
    expect_near(p->width, 1.5, 1e-9);

    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "path.align", 1); // Left
    expect_eq(p->align, path_align_left);

    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("path.start_len"))));
    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "path.start_style", 1); // Fade
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("path.start_len"))));
    expect_eq(p->start_end.style, path_end_fade);

    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "path.start_mode", 1); // Last Segment
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("path.start_len"))));
    expect_eq(p->start_end.mode, path_taper_last_seg);

    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "path.start_mode", 0); // Length
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("path.start_len"))));
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "path.start_len", "2.0");
    expect_near(p->start_end.len, 2.0, 1e-9);

    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "path.end_style", 2); // Triangle
    expect_eq(p->finish_end.style, path_end_triangle);

    // Undo / Redo reverts and restores property edits cleanly.
    session_undo();
    expect_eq(p->finish_end.style, path_end_none);
    session_redo();
    expect_eq(p->finish_end.style, path_end_triangle);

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
    test_join_path(root, sizeof(root), tmp.path, "root");
    test_join_path(cfg, sizeof(cfg), tmp.path, "assets.cfg");
    test_join_path(cache, sizeof(cache), tmp.path, "cache");
    test_join_path(dir_w, sizeof(dir_w), root, "textures/walls");
    test_join_path(wall_png, sizeof(wall_png), dir_w, "cobble_wall.png");
    test_join_path(end_png, sizeof(end_png), dir_w, "cobble_wall_end.png");
    require(dir_create_all(make_str_cstr(dir_w)));
    tools_test_write_png(wall_png, make_rgba(120, 120, 120, 255));
    tools_test_write_png(end_png, make_rgba(160, 160, 160, 255));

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
    expect_str_eq(strbuf_cstr(&w->asset.uri), "fs:default/textures/walls/cobble_wall.png");
    expect_str_eq(strbuf_cstr(&w->end_cap.uri), "fs:default/textures/walls/cobble_wall_end.png");
    expect_eq(editor_curve_edit_entity(), wid);

    // Flip, Align, Height, Light (Translucent reveals light_tint / light_opacity) + Undo/Redo.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "wall.flip", ev_mods_nil);
    expect(w->flip);
    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "wall.align", 1); // Left
    expect_eq(w->align, path_align_left);
    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "wall.height", 1); // Layer
    expect_eq(w->height_mode, map_wall_height_layer);

    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("wall.light_opacity"))));
    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "wall.light", 1); // Translucent
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("wall.light_opacity"))));
    expect_eq(w->light_mode, map_wall_light_translucent);
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "wall.light_opacity", "0.25");
    expect_near(w->light_opacity, 0.25, 1e-9);

    session_undo();
    expect_near(w->light_opacity, 0.5, 1e-9);
    session_redo();
    expect_near(w->light_opacity, 0.25, 1e-9);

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

    // Drag along wall from (6.0, 4.0) -> (7.5, 4.0) dynamically sets width = 2 * 1.5 = 3.0.
    editor_drag_at(
            ev_button_left,
            editor_world_to_screen(make_pt(6.0, 4.02)),
            editor_world_to_screen(make_pt(7.5, 4.02)),
            ev_mods_nil);
    require(expect_eq(lvl->portals.len, 1U));
    const struct map_portal *hosted = &lvl->portals.v[0];
    expect_eq(hosted->host_id, wid);
    expect_near(hosted->width, 3.0, 0.15);

    // Alt-click near wall places freestanding portal; wheel rotates; Alt+Wheel adjusts width; F flips.
    struct pos free_px = editor_world_to_screen(make_pt(6.0, 4.1));
    editor_scroll_at(free_px, 1.0, ev_mods_alt); // width 1.0 -> 1.1
    ev_inject_mouse(make_pos(free_px.x, free_px.y + 180), true);
    engine_step();
    editor_scroll_at(make_pos(free_px.x, free_px.y + 180), 1.0, ev_mods_nil); // +15 deg
    editor_scroll_at(make_pos(free_px.x, free_px.y + 180), 1.0, ev_mods_shift); // +1 deg
    editor_test_press_key('f', ev_mods_nil);

    tools_test_click_pos(editor_world_to_screen(make_pt(6.0, 8.0)), ev_mods_alt, 1);
    require(expect_eq(lvl->portals.len, 2U));
    const struct map_portal *fp = &lvl->portals.v[1];
    expect_eq(fp->host_id, map_id_nil);
    expect(fp->flipped);
    expect_near(fp->width, 1.1, 1e-9);
    expect_near(fp->angle, 16.0 * (M_PI / 180.0), 1e-6);

    // Light state dropdown Closed / Open / Window shows window_opacity only in Window state.
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("portal.window_opacity"))));
    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "portal.light", 2); // Window
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("portal.window_opacity"))));

    // Undo / Redo removes and restores freestanding portal.
    session_undo();
    expect_eq(lvl->portals.len, 1U);
    session_redo();
    expect_eq(lvl->portals.len, 2U);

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
    w1.thickness = 0.2;
    strbuf_set_cstr(&w1.name, "North Wall");
    map_asset_ref_set(&w1.asset, str_lit("fs:default/textures/walls/brick_a.png"), 16, 16);
    map_curve_push(&w1.curve, make_pt(2.0, 4.0));
    map_curve_push(&w1.curve, make_pt(8.0, 4.0));
    map_id wid1 = session_add_wall(lyr_a, &w1);
    map_wall_free(&w1);

    struct map_wall w2 = map_wall_default();
    w2.thickness = 0.4;
    w2.align = path_align_right;
    strbuf_set_cstr(&w2.name, "South Wall");
    map_curve_push(&w2.curve, make_pt(2.0, 6.0));
    map_curve_push(&w2.curve, make_pt(8.0, 6.0));
    map_id wid2 = session_add_wall(lyr_a, &w2);
    map_wall_free(&w2);

    struct map_wall w3 = map_wall_default();
    w3.thickness = 0.6;
    strbuf_set_cstr(&w3.name, "High Wall");
    map_curve_push(&w3.curve, make_pt(2.0, 8.0));
    map_curve_push(&w3.curve, make_pt(8.0, 8.0));
    map_id wid3 = session_add_wall(lyr_b, &w3);
    map_wall_free(&w3);

    struct map_portal ptl = map_portal_default();
    ptl.host_id = wid1;
    ptl.seg_ix = 0;
    ptl.seg_t = 0.5;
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
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("path.width")))); // delegated Path Inspector!

    // Clear search and select all 3 walls -> reused Wall Inspector batch edit preserves thickness!
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_objects", ev_mods_nil);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.search", ev_mods_nil);
    editor_test_press_key('a', ev_mods_ctrl);
    editor_test_press_key(ev_key_backspace, ev_mods_nil);

    const map_id three_walls[3] = { wid1, wid2, wid3 };
    session_select_set(three_walls, 3);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_inspector", ev_mods_nil);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("wall.align"))));

    // Edit Align -> Left across all 3 walls: preserves each wall's own thickness (0.2, 0.4, 0.6).
    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "wall.align", 1);
    expect_eq(map_wall_get_c(m, wid1)->align, path_align_left);
    expect_eq(map_wall_get_c(m, wid2)->align, path_align_left);
    expect_eq(map_wall_get_c(m, wid3)->align, path_align_left);
    expect_near(map_wall_get_c(m, wid1)->thickness, 0.2, 1e-9);
    expect_near(map_wall_get_c(m, wid2)->thickness, 0.4, 1e-9);
    expect_near(map_wall_get_c(m, wid3)->thickness, 0.6, 1e-9);

    // 3. Warm-amber live audition entity asset swap across all 3 walls via chrome_asset_slot.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "wall.asset", ev_mods_nil);
    expect(session_pick_active());
    expect_eq(session_pick_kind(), session_pick_entity);
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_assets);

    asset_id stone_aid = assets_uri_id(str_lit("fs:default/textures/walls/stone_b.png"));
    expect(session_pick_preview_asset(stone_aid));
    expect(session_pick_apply());
    expect_str_eq(strbuf_cstr(&map_wall_get_c(m, wid1)->asset.uri), "fs:default/textures/walls/stone_b.png");
    expect_str_eq(strbuf_cstr(&map_wall_get_c(m, wid2)->asset.uri), "fs:default/textures/walls/stone_b.png");
    expect_str_eq(strbuf_cstr(&map_wall_get_c(m, wid3)->asset.uri), "fs:default/textures/walls/stone_b.png");

    // 3b. Multi-wall closed/catmull toggle commits as 1 atomic undo step.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "wall.closed", ev_mods_nil);
    expect(map_wall_get_c(m, wid1)->curve.closed);
    expect(map_wall_get_c(m, wid2)->curve.closed);
    expect(map_wall_get_c(m, wid3)->curve.closed);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "wall.catmull_rom", ev_mods_nil);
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
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("wall.align"))));
    editor_test_press_key(ev_key_escape, ev_mods_nil); // unfocus search input
    session_select_set(three_walls, 3);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_inspector", ev_mods_nil);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("wall.align"))));

    // 4. Mixed selection -> breakdown chips narrow to Walls -> reused Wall Inspector.
    const map_id mixed[3] = { pid, wid1, d1 };
    session_select_set(mixed, 3);
    engine_step();
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("wall.align"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("select.chip_walls"))));
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.chip_walls", ev_mods_nil);
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], wid1);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("wall.align"))));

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
    ptl.host_id = wid1;
    ptl.seg_ix = 0;
    ptl.seg_t = 0.25;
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
    expect_eq(md1->host_id, wid1);
    expect_near(md1->seg_t, 0.25, 1e-9);

    // 2. Single hosted portal drag: slide on w1 -> re-anchor to w2 -> detach to freestanding.
    tools_test_click_pos(editor_world_to_screen(make_pt(4.5, 5.0)), ev_mods_nil, 1);
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], did);

    editor_drag_at(
            ev_button_left,
            editor_world_to_screen(make_pt(4.5, 5.0)),
            editor_world_to_screen(make_pt(6.0, 5.0)),
            ev_mods_nil);
    expect_eq(md1->host_id, wid1);
    expect_near(md1->seg_t, 0.5, 1e-6);

    editor_drag_at(
            ev_button_left,
            editor_world_to_screen(make_pt(6.0, 5.0)),
            editor_world_to_screen(make_pt(5.0, 8.0)),
            ev_mods_nil);
    expect_eq(md1->host_id, wid2);
    expect_near(md1->seg_t, 0.5, 1e-6);

    editor_drag_at(
            ev_button_left,
            editor_world_to_screen(make_pt(5.0, 8.0)),
            editor_world_to_screen(make_pt(5.0, 11.0)),
            ev_mods_nil);
    expect_eq(md1->host_id, map_id_nil);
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
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("wall.align"))));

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
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("wall.align"))));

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
            strbuf_cstr(&lvl->walls.v[2].asset.uri),
            "fs:default/textures/walls/slate_wall.png");

    // Re-opening chrome_view_tool while Select is on Inspector re-binds inspection cleanly.
    chrome_workspace_set_tool(session_tool_select, true);
    session_select_set(&wid, 1);
    engine_step();
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("wall.align"))));
    chrome_hide(chrome_view_tool);
    engine_step();
    chrome_show_slot(chrome_view_tool, chrome_slot_left);
    engine_step();
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("wall.align"))));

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
    tools_test_dblclick_pos(editor_world_to_screen(make_pt(4.0, 3.0)), ev_mods_nil);
    expect_eq(editor_curve_edit_entity(), wu_id);
    ev_inject_mouse(editor_world_to_screen(make_pt(6.0, 3.0)), true);
    engine_step();
    editor_test_press_key(ev_key_delete, ev_mods_nil);
    const struct map_wall *mwu = map_wall_get_c(m, wu_id);
    require_not_null(mwu);
    expect_eq(mwu->curve.pts.len, 2U);
    expect_eq(editor_curve_edit_entity(), wu_id);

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
    ev_inject_mouse(editor_world_to_screen(make_pt(12.0, 4.0)), true);
    engine_step();
    expect_near(mwu->curve.pts.v[1].pos.x, 11.0, 1e-9); // drag was canceled!
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();

    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect_eq(editor_curve_edit_entity(), map_id_nil);

    // 2b. Locking the active curve's layer before Delete must NOT delete a vertex.
    expect(session_curve_insert_vert(wu_id, 0, 0.5, nullptr));
    engine_step();
    struct pt mid_v = map_wall_get_c(m, wu_id)->curve.pts.v[1].pos;
    tools_test_dblclick_pos(editor_world_to_screen(make_pt(4.0, 3.0)), ev_mods_nil);
    expect_eq(editor_curve_edit_entity(), wu_id);
    ev_inject_mouse(editor_world_to_screen(mid_v), true);
    engine_step();
    size_t pts_before_lock = map_wall_get_c(m, wu_id)->curve.pts.len;
    expect_eq(pts_before_lock, 3U);
    expect(session_set_layer_locked(lyr_u, true));
    editor_test_press_key(ev_key_delete, ev_mods_nil);
    expect_eq(map_wall_get_c(m, wu_id)->curve.pts.len, pts_before_lock);
    expect_eq(editor_curve_edit_entity(), map_id_nil);
    expect(session_set_layer_locked(lyr_u, false));
    engine_step();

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
    expect(!map_wall_get_c(m, wl_id)->flip);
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
}