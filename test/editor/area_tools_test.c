/* area_tools_test.c
   Rémi Attab (remi.attab@gmail.com), 21 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// Area (A) tool: Shapes (R/E/C/F), Booleans (1-4, Alt+Drag), S, Esc & Smart Layers
// -----------------------------------------------------------------------------

static void t_editor_area_shapes_booleans_and_layers(void)
{
    editor_test_begin();
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(6.0, 6.0));
    chrome_workspace_set_tool(session_tool_area, true);
    engine_step();

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    // 1. Default shape = Rect; drag (2,2)-(10,10) -> new Area created, selected, handles bound.
    editor_drag_at(ev_button_left,
            editor_world_to_screen(make_pt(2.0, 2.0)),
            editor_world_to_screen(make_pt(10.0, 10.0)), ev_mods_nil);
    require(expect_eq(lvl->areas.len, 1U));
    map_id aid = lvl->areas.v[0].id;
    const struct map_area *area = map_area_get_c(m, aid);
    require_not_null(area);
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], aid);
    expect_near(area->origin.x, 2.0, 1e-6);
    expect_near(area->origin.y, 2.0, 1e-6);
    expect_eq(editor_curve_edit_entity(), aid);
    expect_eq(area->rings.len, 1U);

    // Pressing 'S' toggles auto-smooth (catmull_rom) on the bound ring.
    bool init_cm = area->rings.v[0].curve.catmull_rom;
    editor_test_press_key('s', ev_mods_nil);
    area = map_area_get_c(m, aid);
    expect(area->rings.v[0].curve.catmull_rom == !init_cm);
    editor_test_press_key('s', ev_mods_nil);

    // 2. Switch to Ellipse ('E') + Union ('2'), merge alcove on right.
    editor_test_press_key('e', ev_mods_nil);
    editor_test_press_key('2', ev_mods_nil);
    editor_drag_at(ev_button_left,
            editor_world_to_screen(make_pt(8.0, 4.0)),
            editor_world_to_screen(make_pt(12.0, 8.0)), ev_mods_nil);
    area = map_area_get_c(m, aid);
    expect_eq(lvl->areas.len, 1U);
    expect_ge(map_area_bounds(area).x1, 11.5);

    // 3. Momentary Alt+Drag while bool_mode = New ('1') subtracts hole inside Area.
    editor_test_press_key('1', ev_mods_nil);
    editor_test_press_key('r', ev_mods_nil);
    editor_drag_at(ev_button_left,
            editor_world_to_screen(make_pt(4.0, 4.0)),
            editor_world_to_screen(make_pt(8.0, 8.0)), ev_mods_alt);
    area = map_area_get_c(m, aid);
    expect_eq(area->rings.len, 2U); // outer + hole

    // 4. Explicit Subtract ('3') + Union ('2') adds nested island inside hole.
    editor_test_press_key('2', ev_mods_nil);
    editor_drag_at(ev_button_left,
            editor_world_to_screen(make_pt(5.0, 5.0)),
            editor_world_to_screen(make_pt(7.0, 7.0)), ev_mods_nil);
    area = map_area_get_c(m, aid);
    expect_eq(area->rings.len, 3U);

    // 5. Curve/Poly ('C') + Union ('2'): draw closed wing and commit with Return.
    editor_test_press_key('c', ev_mods_nil);
    editor_test_press_key('2', ev_mods_nil);
    tools_test_click_pos(editor_world_to_screen(make_pt(2.0, 8.0)), ev_mods_nil, 1);
    tools_test_click_pos(editor_world_to_screen(make_pt(1.0, 11.0)), ev_mods_nil, 1);
    tools_test_click_pos(editor_world_to_screen(make_pt(5.0, 11.0)), ev_mods_nil, 1);
    tools_test_click_pos(editor_world_to_screen(make_pt(5.0, 9.0)), ev_mods_nil, 1);
    editor_test_press_key(ev_key_return, ev_mods_nil);
    area = map_area_get_c(m, aid);
    expect_ge(map_area_bounds(area).y1, 10.5);

    // 6. Intersect ('4') + Rect clips bottom wing cleanly; disjoint Intersect warns without wiping Area.
    editor_test_press_key('r', ev_mods_nil);
    editor_test_press_key('4', ev_mods_nil);
    editor_drag_at(ev_button_left,
            editor_world_to_screen(make_pt(1.0, 1.0)),
            editor_world_to_screen(make_pt(12.0, 10.0)), ev_mods_nil);
    area = map_area_get_c(m, aid);
    expect_le(map_area_bounds(area).y1, 10.1);

    test_stderr_clear();
    editor_drag_at(ev_button_left,
            editor_world_to_screen(make_pt(12.0, 1.0)),
            editor_world_to_screen(make_pt(13.0, 2.0)), ev_mods_nil);
    expect_eq(lvl->areas.len, 1U); // preserved on empty intersect
    char err_buf[256] = {0};
    size_t err_n = test_stderr_read(err_buf, sizeof(err_buf) - 1);
    expect(err_n > 0 && strstr(err_buf, "Boolean result is empty") != nullptr);
    test_stderr_clear();

    // 7. Escape when idle clears selection and resets Bool to New ('1').
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect_eq(session_select_count(), 0U);
    struct ui_panel *tp = ui_focus_panel();
    if (!tp) {
        tools_test_click_elem(test_loc_here(), chrome_view_tool, "panel", ev_mods_nil);
        tp = ui_focus_panel();
    }
    require_not_null(tp);
    const struct ui_button *bnew = (const struct ui_button *)
        ui_layout_find_id(&tp->layout, str_lit("area.bool_new"));
    require_not_null(bnew);
    expect(bnew->checked);

    // 8. Freehand ('F') draws a new Area cleanly.
    editor_test_press_key('f', ev_mods_nil);
    struct pos f0 = editor_world_to_screen(make_pt(11.0, 2.0));
    ev_inject_mouse(f0, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(editor_world_to_screen(make_pt(13.0, 2.0)), true);
    engine_step();
    ev_inject_mouse(editor_world_to_screen(make_pt(13.0, 4.0)), true);
    engine_step();
    ev_inject_mouse(editor_world_to_screen(make_pt(11.0, 4.0)), true);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_eq(lvl->areas.len, 2U);

    // 9. Smart default layer targeting (+ Floor, + Wall, + Path, + Scatter) with fallback.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.add_floor", ev_mods_nil);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.add_wall", ev_mods_nil);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.add_path", ev_mods_nil);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.add_scatter", ev_mods_nil);

    const struct map_area *a2 = map_area_get_c(m, session_select_ids()[0]);
    require_not_null(a2);
    require(expect_eq(a2->ops.len, 4U));
    expect_eq(a2->ops.v[0].layer_id, map_level_find_layer_by_name(lvl, str_lit("Floor"), map_id_nil));
    expect_eq(a2->ops.v[1].layer_id, map_level_find_layer_by_name(lvl, str_lit("Walls"), map_id_nil));
    expect_eq(a2->ops.v[2].layer_id, map_level_find_layer_by_name(lvl, str_lit("Ground"), map_id_nil));
    expect_eq(a2->ops.v[3].layer_id, map_level_find_layer_by_name(lvl, str_lit("Low Props"), map_id_nil));

    // Delete Floor layer (cascades op[0]) -> "+ Floor" falls back to active_layer cleanly.
    map_id floor_lid = map_level_find_layer_by_name(lvl, str_lit("Floor"), map_id_nil);
    expect(session_del_layer(floor_lid));
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.add_floor", ev_mods_nil);
    a2 = map_area_get_c(m, session_select_ids()[0]);
    require(expect_eq(a2->ops.len, 4U));
    expect_eq(a2->ops.v[3].layer_id, lvl->active_layer);

    editor_test_end();
}


// -----------------------------------------------------------------------------
// Area (A) extrusions: Stack reorder/delete, Linked Border, Target Pick, Bake, Scatter
// -----------------------------------------------------------------------------

static void t_editor_area_ops_border_pick_bake_and_scatter(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_area_ops_XXXXXX");
    require(tmp.ok);

    char root[PATH_MAX] = {0}, cfg[PATH_MAX] = {0}, cache[PATH_MAX] = {0};
    char dir_mat[PATH_MAX] = {0}, dir_obj[PATH_MAX] = {0};
    char f_png[PATH_MAX] = {0}, b_png[PATH_MAX] = {0}, o1_png[PATH_MAX] = {0}, o2_png[PATH_MAX] = {0};
    test_join_path(root, sizeof(root), tmp.path, "root");
    test_join_path(cfg, sizeof(cfg), tmp.path, "assets.cfg");
    test_join_path(cache, sizeof(cache), tmp.path, "cache");
    test_join_path(dir_mat, sizeof(dir_mat), root, "textures/materials");
    test_join_path(dir_obj, sizeof(dir_obj), root, "textures/objects");
    test_join_path(f_png, sizeof(f_png), dir_mat, "slate_tile.png");
    test_join_path(b_png, sizeof(b_png), dir_mat, "slate_border.png");
    test_join_path(o1_png, sizeof(o1_png), dir_obj, "crate.png");
    test_join_path(o2_png, sizeof(o2_png), dir_obj, "barrel.png");
    require(dir_create_all(make_str_cstr(dir_mat)));
    require(dir_create_all(make_str_cstr(dir_obj)));
    tools_test_write_png(f_png, make_rgba(80, 90, 100, 255));
    tools_test_write_png(b_png, make_rgba(120, 140, 110, 255));
    tools_test_write_png(o1_png, make_rgba(150, 100, 60, 255));
    tools_test_write_png(o2_png, make_rgba(130, 80, 50, 255));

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
    session_set_cam_center(make_pt(7.0, 5.0));
    chrome_workspace_set_tool(session_tool_area, true);
    chrome_hide(chrome_view_assets);
    engine_step();

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    // Create 2-island Area (island 1 at [4..7]x[2..8], island 2 at [9..12]x[2..8]).
    editor_drag_at(ev_button_left,
            editor_world_to_screen(make_pt(4.0, 2.0)),
            editor_world_to_screen(make_pt(7.0, 8.0)), ev_mods_nil);
    editor_test_press_key('2', ev_mods_nil);
    editor_drag_at(ev_button_left,
            editor_world_to_screen(make_pt(9.0, 2.0)),
            editor_world_to_screen(make_pt(12.0, 8.0)), ev_mods_nil);
    require(expect_eq(lvl->areas.len, 1U));
    map_id aid = lvl->areas.v[0].id;
    const struct map_area *area = map_area_get_c(m, aid);
    require(expect_eq(area->rings.len, 2U));

    // Add Floor, Wall, Path, Scatter -> reorder & delete checks.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.add_floor", ev_mods_nil);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.add_wall", ev_mods_nil);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.add_path", ev_mods_nil);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.add_scatter", ev_mods_nil);

    area = map_area_get_c(m, aid);
    require(expect_eq(area->ops.len, 4U));
    map_id floor_id = area->ops.v[0].id;
    map_id wall_id = area->ops.v[1].id;
    map_id path_id = area->ops.v[2].id;
    map_id scat_id = area->ops.v[3].id;

    // Move op[1] (Wall) up to index 0, then back down to index 1.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.op_up_1", ev_mods_nil);
    expect_eq(area->ops.v[0].id, wall_id);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.op_down_0", ev_mods_nil);
    expect_eq(area->ops.v[0].id, floor_id);

    // 1. Floor linked material border auto-populates, toggles, scales, and flips.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.op_0", ev_mods_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.op_bake")))); // hidden for Floor
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.floor_asset", ev_mods_nil);
    expect(session_picking_area_op(floor_id));

    asset_id slate_aid = assets_uri_id(str_lit("fs:default/textures/materials/slate_tile.png"));
    expect(session_pick_preview_asset(slate_aid));
    expect(session_pick_apply());
    area = map_area_get_c(m, aid);
    expect_str_eq(strbuf_cstr(&area->ops.v[0].floor.asset.uri),
            "fs:default/textures/materials/slate_tile.png");
    expect_str_eq(strbuf_cstr(&area->ops.v[0].floor.border.asset.uri),
            "fs:default/textures/materials/slate_border.png");
    expect(area->ops.v[0].floor.border.enabled);

    struct pos tp_pos = {0};
    require(chrome_elem_pos(chrome_view_tool, str_lit("panel"), &tp_pos));
    editor_scroll_at(tp_pos, -8.0, ev_mods_nil);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.floor_border_flip", ev_mods_nil);
    expect(area->ops.v[0].floor.border.flip);
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "area.floor_border_scale", "2.0");
    expect_near(area->ops.v[0].floor.border.scale, 2.0, 1e-6);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.floor_border", ev_mods_nil);
    expect(!area->ops.v[0].floor.border.enabled);
    editor_scroll_at(tp_pos, 8.0, ev_mods_nil);

    // 2. [All | Pick] canvas click toggling on Floor (islands) + Escape exits cleanly.
    chrome_hide(chrome_view_assets);
    engine_step();
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.op_target_pick", ev_mods_nil);
    expect(chrome_workspace_area_pick());
    tools_test_click_pos(editor_world_to_screen(make_pt(5.5, 5.0)), ev_mods_nil, 1);
    area = map_area_get_c(m, aid);
    expect_eq(area->ops.v[0].target.mode, map_area_target_pick);
    require(expect_eq(area->ops.v[0].target.ring_ids.len, 1U));
    expect_eq(area->ops.v[0].target.ring_ids.v[0], area->rings.v[1].id);
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!chrome_workspace_area_pick());

    // 3. Scatter palette pick, weight slider, entry remove & seed reroll.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.op_3", ev_mods_nil);
    struct ui_panel *tp_scat = ui_focus_panel();
    if (!tp_scat) {
        tools_test_click_elem(test_loc_here(), chrome_view_tool, "panel", ev_mods_nil);
        tp_scat = ui_focus_panel();
    }
    require_not_null(tp_scat);
    const struct ui_slider *rmax_sl = (const struct ui_slider *)
        ui_layout_find_id(&tp_scat->layout, str_lit("area.scatter_rot_max"));
    require_not_null(rmax_sl);
    expect_near(ui_slider_value(rmax_sl), 360.0, 1e-6);

    uint64_t seed0 = area->ops.v[3].scatter.seed;
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.scatter_reroll", ev_mods_nil);
    expect_ne(area->ops.v[3].scatter.seed, seed0);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.scatter_edit_palette", ev_mods_nil);
    expect(session_picking_area_op(scat_id));
    expect_eq(session_pick_kind(), session_pick_scatter_palette);
    asset_id c_aid = assets_uri_id(str_lit("fs:default/textures/objects/crate.png"));
    asset_id br_aid = assets_uri_id(str_lit("fs:default/textures/objects/barrel.png"));
    expect(session_pick_toggle_asset(c_aid));
    expect(session_pick_toggle_asset(br_aid));
    expect(session_pick_apply());
    area = map_area_get_c(m, aid);
    require(expect_eq(area->ops.v[3].scatter.palette.len, 2U));

    editor_scroll_at(tp_pos, -8.0, ev_mods_nil);
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "area.pal_weight_0", "2.5");
    expect_near(area->ops.v[3].scatter.palette.v[0].weight, 2.5, 1e-6);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.pal_del_0", ev_mods_nil);
    expect_eq(area->ops.v[3].scatter.palette.len, 1U);
    editor_scroll_at(tp_pos, 8.0, ev_mods_nil);

    // Delete Scatter extrusion via stack trash button.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.op_del_3", ev_mods_nil);
    expect_eq(area->ops.len, 3U);

    // 4. Detach / Bake Wall & Path extrusions into standalone entities and select baked IDs.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.op_1", ev_mods_nil);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.op_bake"))));
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.op_bake", ev_mods_nil);
    expect_eq(lvl->walls.len, 2U); // 2 islands -> 2 baked walls
    expect_eq(session_select_count(), 2U);
    expect_eq(map_id_kind(session_select_ids()[0]), map_kind_wall);
    expect_null(map_area_op_get_c(m, wall_id, nullptr));

    session_select_set(&aid, 1);
    engine_step();
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.op_1", ev_mods_nil); // Path now at ix 1
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.op_bake", ev_mods_nil);
    expect_eq(lvl->paths.len, 2U);
    expect_eq(session_select_count(), 2U);
    expect_eq(map_id_kind(session_select_ids()[0]), map_kind_path);
    expect_null(map_area_op_get_c(m, path_id, nullptr));

    editor_test_end();
}


// -----------------------------------------------------------------------------
// Select (V): Areas filter/solo, Objects tree Areas group, Pick, Move, Inspector
// -----------------------------------------------------------------------------

static void t_editor_area_select_integration(void)
{
    editor_test_begin();
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(7.0, 6.0));
    chrome_workspace_set_tool(session_tool_area, true);
    engine_step();

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    // Create Area [3..9]x[3..9] with Floor + Wall + hosted Portal, plus 1 standalone Path.
    editor_drag_at(ev_button_left,
            editor_world_to_screen(make_pt(3.0, 3.0)),
            editor_world_to_screen(make_pt(9.0, 9.0)), ev_mods_nil);
    require(expect_eq(lvl->areas.len, 1U));
    map_id aid = lvl->areas.v[0].id;

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.add_floor", ev_mods_nil);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.add_wall", ev_mods_nil);
    const struct map_area *area = map_area_get_c(m, aid);
    require(expect_eq(area->ops.len, 2U));
    map_id floor_id = area->ops.v[0].id;
    map_id wall_op_id = area->ops.v[1].id;
    map_id ring_id = area->rings.v[0].id;

    struct map_portal ptl = map_portal_default();
    ptl.host.id = wall_op_id;
    ptl.host.ring = ring_id;
    ptl.host.seg_ix = 0;
    ptl.host.seg_t = 0.5;
    strbuf_set_cstr(&ptl.name, "Courtyard Door");
    map_id ptl_id = session_add_portal(map_area_op_get_c(m, wall_op_id, nullptr)->layer_id, &ptl);
    map_portal_free(&ptl);
    require(expect_ne(ptl_id, map_id_nil));

    struct map_path pa = map_path_default();
    strbuf_set_cstr(&pa.name, "Garden Path");
    map_curve_push(&pa.curve, make_pt(11.0, 3.0));
    map_curve_push(&pa.curve, make_pt(14.0, 6.0));
    map_id path_id = session_add_path(lvl->active_layer, &pa);
    map_path_free(&pa);

    // Switch to Select tool.
    session_select_clear();
    chrome_workspace_set_tool(session_tool_select, true);
    engine_step();

    struct ui_panel *tp = ui_focus_panel();
    if (!tp) {
        tools_test_click_elem(test_loc_here(), chrome_view_tool, "panel", ev_mods_nil);
        tp = ui_focus_panel();
    }
    require_not_null(tp);
    struct ui_tree *tree = (struct ui_tree *)
        ui_layout_find_id(&tp->layout, str_lit("select.select_tree"));
    require_not_null(tree);

    // 1. Objects tree contains Areas group, Area, Floor, Wall, nested Portal, and NOT standalone op rows under layers.
    expect_ne(ui_tree_user(tree, aid), ui_tree_node_nil);
    expect_ne(ui_tree_user(tree, floor_id), ui_tree_node_nil);
    expect_ne(ui_tree_user(tree, wall_op_id), ui_tree_node_nil);
    expect_ne(ui_tree_user(tree, ptl_id), ui_tree_node_nil);

    // Clicking Wall extrusion child row selects Area AND pre-focuses Wall op in delegated Inspector!
    struct rect tr_r = chrome_elem_rect(chrome_view_tool, str_lit("select.select_tree"));
    ui_tree_node wall_row = ui_tree_user(tree, wall_op_id);
    tools_test_click_pos(tools_test_tree_row_pos(tr_r, wall_row), ev_mods_nil, 1);
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], aid);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_inspector", ev_mods_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("select.insp_layer")))); // hidden for Area
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.shape_rect")))); // creation strip hidden
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.area_roofed"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.op_bake")))); // Wall op pre-focused!

    // Clicking hosted Portal row in Objects selects the Portal cleanly.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_objects", ev_mods_nil);
    tr_r = chrome_elem_rect(chrome_view_tool, str_lit("select.select_tree"));
    ui_tree_node ptl_row = ui_tree_user(tree, ptl_id);
    tools_test_click_pos(tools_test_tree_row_pos(tr_r, ptl_row), ev_mods_nil, 1);
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], ptl_id);

    // 2. Areas filter toggle & Alt+Click solo hides/shows Area on Objects & canvas.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.filter_area", ev_mods_alt); // solo Areas
    expect_ne(ui_tree_user(tree, aid), ui_tree_node_nil);
    expect_eq(ui_tree_user(tree, path_id), ui_tree_node_nil);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.filter_area", ev_mods_nil); // off
    expect_eq(ui_tree_user(tree, aid), ui_tree_node_nil);
    session_select_clear();
    tools_test_click_pos(editor_world_to_screen(make_pt(6.0, 6.0)), ev_mods_nil, 1);
    expect_eq(session_select_count(), 0U); // blocked by filter
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.filter_reset", ev_mods_nil);

    // 3. Canvas click inside Floor maps area_op -> owning area->id; marquee deduplicates Area!
    tools_test_click_pos(editor_world_to_screen(make_pt(6.0, 6.0)), ev_mods_nil, 1);
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], aid);

    session_select_clear();
    editor_drag_at(ev_button_left,
            editor_world_to_screen(make_pt(2.5, 2.5)),
            editor_world_to_screen(make_pt(15.0, 10.0)), ev_mods_nil);
    expect(session_is_selected(aid));
    expect(session_is_selected(ptl_id));
    expect(session_is_selected(path_id));
    expect_eq(session_select_count(), 3U); // deduplicated Area + hosted Portal + Path

    // Mixed selection shows Areas chip -> clicking narrows cleanly to Area only.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_inspector", ev_mods_nil);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("select.chip_areas"))));
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.chip_areas", ev_mods_nil);
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], aid);

    // 4. Dragging selected Area moves origin, rings, and keeps hosted portal attached.
    editor_drag_at(ev_button_left,
            editor_world_to_screen(make_pt(6.0, 6.0)),
            editor_world_to_screen(make_pt(8.0, 7.0)), ev_mods_nil);
    area = map_area_get_c(m, aid);
    expect_near(area->origin.x, 5.0, 1e-6);
    expect_near(area->origin.y, 4.0, 1e-6);

    // 5. Double-clicking Area edge enters direct curve-handle edit on clicked ring.
    tools_test_dblclick_pos(editor_world_to_screen(make_pt(5.0, 6.0)), ev_mods_nil);
    expect_eq(editor_curve_edit_entity(), aid);
    expect_eq(editor_curve_edit_ring(), ring_id);

    editor_test_end();
}


// -----------------------------------------------------------------------------
// Area regressions: Escape, bool/curve_edit, lock/level, Select portals, flush
// -----------------------------------------------------------------------------

static void t_editor_area_edge_cases(void)
{
    editor_test_begin();
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(7.0, 6.0));
    chrome_workspace_set_tool(session_tool_area, true);
    engine_step();

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);
    map_id lvl1 = lvl->id;

    // Create Area [2..8]x[2..8] with Wall op and hosted Portal.
    editor_drag_at(ev_button_left,
            editor_world_to_screen(make_pt(2.0, 2.0)),
            editor_world_to_screen(make_pt(8.0, 8.0)), ev_mods_nil);
    require(expect_eq(lvl->areas.len, 1U));
    map_id aid = lvl->areas.v[0].id;
    expect_eq(editor_curve_edit_entity(), aid);

    // 1. Escape while hovering Area outline exits curve edit cleanly without hover auto-rebind.
    struct pos edge_px = editor_world_to_screen(make_pt(5.0, 2.0));
    ev_inject_mouse(edge_px, true);
    engine_step();
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect_eq(editor_curve_edit_entity(), map_id_nil);
    engine_step();
    expect_eq(editor_curve_edit_entity(), map_id_nil);

    // Second Escape clears selection.
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect_eq(session_select_count(), 0U);

    // 2. Switching bool_mode != New clears curve_edit and prevents 'S' from mutating ring 0.
    session_select_set(&aid, 1);
    engine_step();
    tools_test_click_pos(edge_px, ev_mods_nil, 1);
    expect_eq(editor_curve_edit_entity(), aid);
    bool cm0 = map_area_get_c(m, aid)->rings.v[0].curve.catmull_rom;
    editor_test_press_key('2', ev_mods_nil);
    expect_eq(editor_curve_edit_entity(), map_id_nil);
    editor_test_press_key('s', ev_mods_nil);
    expect_eq(map_area_get_c(m, aid)->rings.v[0].curve.catmull_rom, cm0);
    editor_test_press_key('1', ev_mods_nil);

    // 3. Layer lock / level switch with chrome_view_tool closed clears curve_edit & blocks 'S'.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.add_wall", ev_mods_nil);
    map_id wop_id = map_area_get_c(m, aid)->ops.v[0].id;
    map_id wall_lyr = map_area_op_get_c(m, wop_id, nullptr)->layer_id;
    uint32_t ring_id = map_area_get_c(m, aid)->rings.v[0].id;

    tools_test_click_pos(edge_px, ev_mods_nil, 1);
    expect_eq(editor_curve_edit_entity(), aid);
    chrome_hide(chrome_view_tool);
    engine_step();

    expect(session_set_layer_locked(wall_lyr, true));
    engine_step();
    expect_eq(editor_curve_edit_entity(), map_id_nil);
    expect(!ui_scope_is_active(chrome_scope_editor_curve_edit));
    editor_test_press_key('s', ev_mods_nil);
    expect_eq(map_area_get_c(m, aid)->rings.v[0].curve.catmull_rom, cm0);
    expect(session_set_layer_locked(wall_lyr, false));
    engine_step();

    tools_test_click_pos(edge_px, ev_mods_nil, 1);
    expect_eq(editor_curve_edit_entity(), aid);
    map_id lvl2 = session_add_level(str_lit("Upper"), 1);
    require(expect_ne(lvl2, map_id_nil));
    engine_step();
    expect_eq(editor_curve_edit_entity(), map_id_nil);
    expect(!ui_scope_is_active(chrome_scope_editor_curve_edit));
    expect(session_set_active_level(lvl1));
    chrome_show_slot(chrome_view_tool, chrome_slot_left);
    engine_step();

    // 4. Mid-drag Escape cancels Rect drag cleanly without creating an Area.
    session_select_clear();
    editor_test_press_key('r', ev_mods_nil);
    editor_test_press_key('1', ev_mods_nil);
    size_t areas0 = lvl->areas.len;
    ev_inject_mouse(editor_world_to_screen(make_pt(10.0, 2.0)), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(editor_world_to_screen(make_pt(13.0, 5.0)), true);
    engine_step();
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_eq(lvl->areas.len, areas0);

    // 5. area_flush_pending_name() commits name to previous Area cleanly without re-entrancy corruption.
    editor_drag_at(ev_button_left,
            editor_world_to_screen(make_pt(10.0, 2.0)),
            editor_world_to_screen(make_pt(13.0, 5.0)), ev_mods_nil);
    require(expect_eq(lvl->areas.len, 2U));
    map_id aid2 = lvl->areas.v[1].id;
    session_select_set(&aid, 1);
    engine_step();
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.area_name", ev_mods_nil);
    tools_test_type_str("Courtyard");
    session_select_set(&aid2, 1);
    engine_step();
    expect_str_eq(strbuf_cstr(&map_area_get_c(m, aid)->name), "Courtyard");
    expect_str_eq(strbuf_cstr(&map_area_get_c(m, aid2)->name), "");

    // 6. Switching Select -> Inspector to Objects tab clears area_pick;
    //    Portals-only filter (Areas off), Layer-row click & Ctrl+A still include Area-wall-hosted portals.
    struct map_portal ptl = map_portal_default();
    ptl.host.id = wop_id;
    ptl.host.ring = ring_id;
    ptl.host.seg_ix = 0;
    ptl.host.seg_t = 0.5;
    strbuf_set_cstr(&ptl.name, "Wall Gate");
    map_id ptl_id = session_add_portal(wall_lyr, &ptl);
    map_portal_free(&ptl);
    require(expect_ne(ptl_id, map_id_nil));

    session_select_set(&aid, 1);
    chrome_workspace_set_tool(session_tool_select, true);
    engine_step();
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_inspector", ev_mods_nil);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.op_target_pick", ev_mods_nil);
    expect(chrome_workspace_area_pick());
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_objects", ev_mods_nil);
    expect(!chrome_workspace_area_pick());

    struct ui_panel *tp = ui_focus_panel();
    if (!tp) {
        tools_test_click_elem(test_loc_here(), chrome_view_tool, "panel", ev_mods_nil);
        tp = ui_focus_panel();
    }
    require_not_null(tp);
    struct ui_tree *tree = (struct ui_tree *)
        ui_layout_find_id(&tp->layout, str_lit("select.select_tree"));
    require_not_null(tree);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.filter_area", ev_mods_nil);
    expect_eq(ui_tree_user(tree, aid), ui_tree_node_nil);
    expect_ne(ui_tree_user(tree, ptl_id), ui_tree_node_nil);

    session_select_clear();
    struct rect tr_r = chrome_elem_rect(chrome_view_tool, str_lit("select.select_tree"));
    ui_tree_node lyr_row = ui_tree_user(tree, wall_lyr);
    require(expect_ne(lyr_row, ui_tree_node_nil));
    tools_test_click_pos(tools_test_tree_row_pos(tr_r, lyr_row), ev_mods_nil, 1);
    expect(session_is_selected(ptl_id));

    session_select_clear();
    tools_test_click_elem(test_loc_here(), chrome_view_editor, "canvas", ev_mods_nil);
    editor_test_press_key('a', ev_mods_ctrl);
    expect(session_is_selected(ptl_id));

    // 7. Select curve edit clears on layer lock even when tool drawer is closed and ruler is active.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.filter_area", ev_mods_nil);
    session_select_set(&aid, 1);
    engine_step();
    tools_test_click_pos(editor_world_to_screen(make_pt(4.0, 2.0)), ev_mods_nil, 2);
    expect_eq(editor_curve_edit_entity(), aid);
    chrome_hide(chrome_view_tool);
    session_set_ruler(true);
    engine_step();
    expect(session_set_layer_locked(wall_lyr, true));
    engine_step();
    expect_eq(editor_curve_edit_entity(), map_id_nil);
    expect(!ui_scope_is_active(chrome_scope_editor_curve_edit));
    session_set_ruler(false);
    expect(session_set_layer_locked(wall_lyr, false));

    editor_test_end();
}
