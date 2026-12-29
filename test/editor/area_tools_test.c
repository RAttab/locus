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

    // 1. Default shape = Rect; drag (2,2)-(10,10) -> new Area created, selected, auto-switches to Union.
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
    expect_eq(editor_curve_edit_entity(), map_id_nil);
    expect_eq(area->rings.len, 1U);

    // 2. Auto-Union is already active after creating a new Area: switch to Ellipse ('E')
    //    and merge alcove on right without manually pressing '2'.
    editor_test_press_key('e', ev_mods_nil);
    editor_drag_at(ev_button_left,
            editor_world_to_screen(make_pt(8.0, 4.0)),
            editor_world_to_screen(make_pt(12.0, 8.0)), ev_mods_nil);
    area = map_area_get_c(m, aid);
    expect_eq(lvl->areas.len, 1U);
    expect_ge(map_area_bounds(area).x1, 11.5);

    // Switching back to New ('1') and clicking the outline binds curve handles; 'S' toggles auto-smooth.
    editor_test_press_key('1', ev_mods_nil);
    tools_test_click_pos(editor_world_to_screen(make_pt(5.0, 2.0)), ev_mods_nil, 1);
    expect_eq(editor_curve_edit_entity(), aid);
    bool init_cm = area->rings.v[0].curve.catmull_rom;
    editor_test_press_key('s', ev_mods_nil);
    area = map_area_get_c(m, aid);
    expect(area->rings.v[0].curve.catmull_rom == !init_cm);
    editor_test_press_key('s', ev_mods_nil);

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
    expect_eq(a2->ops.v[3].layer_id, map_level_find_layer_by_name(lvl, str_lit("Low Objects"), map_id_nil));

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
    char f_png[PATH_MAX] = {0}, b_png[PATH_MAX] = {0};
    char o1_png[PATH_MAX] = {0}, o2_png[PATH_MAX] = {0}, o3_png[PATH_MAX] = {0};
    test_join_path(root, sizeof(root), tmp.path, "root");
    test_join_path(cfg, sizeof(cfg), tmp.path, "assets.cfg");
    test_join_path(cache, sizeof(cache), tmp.path, "cache");
    test_join_path(dir_mat, sizeof(dir_mat), root, "textures/materials");
    test_join_path(dir_obj, sizeof(dir_obj), root, "textures/objects");
    test_join_path(f_png, sizeof(f_png), dir_mat, "slate_tile.png");
    test_join_path(b_png, sizeof(b_png), dir_mat, "slate_border.png");
    test_join_path(o1_png, sizeof(o1_png), dir_obj, "crate.png");
    test_join_path(o2_png, sizeof(o2_png), dir_obj, "barrel.png");
    test_join_path(o3_png, sizeof(o3_png), dir_obj, "chair.png");
    require(dir_create_all(make_str_cstr(dir_mat)));
    require(dir_create_all(make_str_cstr(dir_obj)));
    tools_test_write_png(f_png, make_rgba(80, 90, 100, 255));
    tools_test_write_png(b_png, make_rgba(120, 140, 110, 255));
    tools_test_write_png(o1_png, make_rgba(150, 100, 60, 255));
    tools_test_write_png(o2_png, make_rgba(130, 80, 50, 255));
    tools_test_write_png(o3_png, make_rgba(110, 75, 45, 255));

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

    // Add Floor, Wall, Path, Scatter -> auto-enters amber live-audition pick on each add!
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.add_floor", ev_mods_nil);
    area = map_area_get_c(m, aid);
    require(expect_eq(area->ops.len, 1U));
    expect(session_picking_area_op(area->ops.v[0].id));
    expect_eq(session_pick_kind(), session_pick_area_op);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.add_wall", ev_mods_nil);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.add_path", ev_mods_nil);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.add_scatter", ev_mods_nil);
    area = map_area_get_c(m, aid);
    require(expect_eq(area->ops.len, 4U));
    expect(session_picking_area_op(area->ops.v[3].id));
    expect_eq(session_pick_kind(), session_pick_scatter_palette);
    session_pick_cancel();
    engine_step();
    map_id floor_id = area->ops.v[0].id;
    map_id wall_id = area->ops.v[1].id;
    map_id path_id = area->ops.v[2].id;
    map_id scat_id = area->ops.v[3].id;

    // Move op[1] (Wall) up to index 0, then back down to index 1.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.op_up_1", ev_mods_nil);
    expect_eq(area->ops.v[0].id, wall_id);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.op_down_0", ev_mods_nil);
    expect_eq(area->ops.v[0].id, floor_id);

    // 1. Floor linked material border hidden when unlinked; auto-populates, toggles, scales, and flips.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.op_0", ev_mods_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.op_bake")))); // hidden for Floor
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.floor_border")))); // hidden when no linked border

    // Clicking the wide metadata area between op_1 and op_up_1 selects Wall, then back to Floor.
    struct rect op1_r = chrome_elem_rect(chrome_view_tool, str_lit("area.op_1"));
    struct rect up1_r = chrome_elem_rect(chrome_view_tool, str_lit("area.op_up_1"));
    require(expect_gt(up1_r.x, op1_r.x + op1_r.w + 4));
    tools_test_click_pos(make_pos(up1_r.x - 4, op1_r.y + op1_r.h / 2), ev_mods_nil, 1);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.op_bake"))));
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.op_0", ev_mods_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.op_bake"))));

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

    // 2. [All | Pick] cancels active asset audition pick, toggles Floor islands, and Esc exits cleanly.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.floor_asset", ev_mods_nil);
    expect(session_picking_area_op(floor_id));
    expect(session_pick_active());
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.op_target_pick", ev_mods_nil);
    expect(!session_pick_active());
    expect(chrome_workspace_area_pick());
    chrome_hide(chrome_view_assets);
    engine_step();
    tools_test_click_pos(editor_world_to_screen(make_pt(5.5, 5.0)), ev_mods_nil, 1);
    area = map_area_get_c(m, aid);
    expect_eq(area->ops.v[0].target.mode, map_area_target_pick);
    require(expect_eq(area->ops.v[0].target.ring_ids.len, 1U));
    expect_eq(area->ops.v[0].target.ring_ids.v[0], area->rings.v[1].id);
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!chrome_workspace_area_pick());

    // 3. Scatter palette pick, weight slider, entry remove, seed "0" clamping & Select tree "+2" label.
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
    expect_near(ui_slider_value(rmax_sl), 180.0, 1e-6);
    const struct ui_slider *rmin_sl = (const struct ui_slider *)
        ui_layout_find_id(&tp_scat->layout, str_lit("area.scatter_rot_min"));
    require_not_null(rmin_sl);
    expect_near(ui_slider_value(rmin_sl), -180.0, 1e-6);

    // Submitting "0" when seed is already 1 syncs the seed input back to "1".
    {
        struct map_area_op s_one = map_area_op_clone(&area->ops.v[3]);
        s_one.scatter.seed = 1ULL;
        expect(session_set_area_op_props(scat_id, &s_one, str_lit("Set Seed 1"), 0));
        map_area_op_free(&s_one);
        engine_step();
        tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.scatter_seed", ev_mods_nil);
        editor_test_press_key('a', ev_mods_ctrl);
        tools_test_type_str("0");
        editor_test_press_key(ev_key_return, ev_mods_nil);
        const struct ui_input *seed_in = (const struct ui_input *)
            ui_layout_find_id(&tp_scat->layout, str_lit("area.scatter_seed"));
        require_not_null(seed_in);
        expect_str_eq(strbuf_cstr(&seed_in->buf), "1");
    }

    uint64_t seed0 = area->ops.v[3].scatter.seed;
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.scatter_reroll", ev_mods_nil);
    expect_ne(area->ops.v[3].scatter.seed, seed0);

    // Keep Inside defaults to on; clicking toggles it off and undo restores it.
    expect(area->ops.v[3].scatter.contain);
    editor_scroll_at(tp_pos, -12.0, ev_mods_nil);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.scatter_contain", ev_mods_nil);
    editor_scroll_at(tp_pos, 12.0, ev_mods_nil);
    area = map_area_get_c(m, aid);
    expect(!area->ops.v[3].scatter.contain);
    session_undo();
    area = map_area_get_c(m, aid);
    expect(area->ops.v[3].scatter.contain);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.scatter_edit_palette", ev_mods_nil);
    expect(session_picking_area_op(scat_id));
    expect_eq(session_pick_kind(), session_pick_scatter_palette);
    asset_id c_aid = assets_uri_id(str_lit("fs:default/textures/objects/crate.png"));
    asset_id br_aid = assets_uri_id(str_lit("fs:default/textures/objects/barrel.png"));
    asset_id ch_aid = assets_uri_id(str_lit("fs:default/textures/objects/chair.png"));
    expect(session_pick_toggle_asset(c_aid));
    expect(session_pick_toggle_asset(br_aid));
    expect(session_pick_toggle_asset(ch_aid));
    expect(session_pick_apply());
    area = map_area_get_c(m, aid);
    require(expect_eq(area->ops.v[3].scatter.palette.len, 3U));

    // Multi-asset scatter op renders "<first_name> +2" in Select -> Objects, and count_lbl shows (+4 ops).
    chrome_workspace_set_tool(session_tool_select, true);
    engine_step();
    {
        struct ui_panel *tp_sel = ui_focus_panel();
        if (!tp_sel) {
            tools_test_click_elem(test_loc_here(), chrome_view_tool, "panel", ev_mods_nil);
            tp_sel = ui_focus_panel();
        }
        require_not_null(tp_sel);
        struct ui_tree *tree = (struct ui_tree *)
            ui_layout_find_id(&tp_sel->layout, str_lit("select.select_tree"));
        require_not_null(tree);
        ui_tree_node s_row = ui_tree_user(tree, scat_id);
        require(expect_ne(s_row, ui_tree_node_nil));
        expect_str_eq(strbuf_cstr(&tree->nodes.v[s_row].str), "crate +2");
        const struct ui_label *cnt_lbl = (const struct ui_label *)
            ui_layout_find_id(&tp_sel->layout, str_lit("select.objects_count"));
        require_not_null(cnt_lbl);
        expect(str_contains(ui_str_str(&cnt_lbl->str), str_lit("(+4 ops)")));

        // Verify Select All / Clear / count label stay strictly inside the drawer
        // even when resized down to min_w.
        unit prev_w = tp_sel->w.w;
        tp_sel->w.w = tp_sel->resize.min.w;
        engine_step();
        struct rect cnt_r = chrome_elem_rect(chrome_view_tool, str_lit("select.objects_count"));
        struct rect all_r = chrome_elem_rect(chrome_view_tool, str_lit("select.select_all"));
        struct rect clr_r = chrome_elem_rect(chrome_view_tool, str_lit("select.select_clear"));
        expect(!rect_is_nil(cnt_r));
        expect_ge(cnt_r.x, tp_sel->content.x);
        expect_le(cnt_r.x + cnt_r.w, tp_sel->content.x + tp_sel->content.w);
        expect_le(all_r.x + all_r.w, tp_sel->content.x + tp_sel->content.w);
        expect_le(clr_r.x + clr_r.w, tp_sel->content.x + tp_sel->content.w);
        tp_sel->w.w = prev_w;
        engine_step();
    }
    chrome_workspace_set_tool(session_tool_area, true);
    session_select_set(&aid, 1);
    engine_step();
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.op_3", ev_mods_nil);

    editor_scroll_at(tp_pos, -8.0, ev_mods_nil);
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "area.pal_weight_0", "2.5");
    expect_near(area->ops.v[3].scatter.palette.v[0].weight, 2.5, 1e-6);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.pal_del_0", ev_mods_nil);
    expect_eq(area->ops.v[3].scatter.palette.len, 2U);
    editor_scroll_at(tp_pos, 8.0, ev_mods_nil);

    // Deleting an op while auditioning its palette cancels active session_picking_area_op().
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.scatter_edit_palette", ev_mods_nil);
    expect(session_picking_area_op(scat_id));
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.op_del_3", ev_mods_nil);
    expect(!session_pick_active());
    expect_eq(area->ops.len, 3U);

    // 4. Detach / Bake cancels active session_picking_area_op() and selects baked entities.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.op_1", ev_mods_nil);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.op_bake"))));
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.wall_asset", ev_mods_nil);
    expect(session_picking_area_op(wall_id));
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.op_bake", ev_mods_nil);
    expect(!session_pick_active());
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
    ptl.host.seg.ix = 0;
    ptl.host.seg.t = 0.5;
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
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.bool_new")))); // New hidden in Inspector
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.shape_rect"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.bool_subtract"))));
    expect(!chrome_workspace_area_bool());
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.area_roofed"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.op_bake")))); // Wall op pre-focused!

    // In-place boolean Subtract via keyboard shortcuts (E + 3) directly from Select -> Inspector + Esc exit.
    expect(chrome_workspace_area_inspect());
    editor_test_press_key('e', ev_mods_nil);
    editor_test_press_key('3', ev_mods_nil);
    expect(chrome_workspace_area_bool());
    size_t rings_before_sub = map_area_get_c(m, aid)->rings.len;
    editor_drag_at(ev_button_left,
            editor_world_to_screen(make_pt(4.5, 4.5)),
            editor_world_to_screen(make_pt(5.5, 5.5)), ev_mods_nil);
    expect_eq(map_area_get_c(m, aid)->rings.len, rings_before_sub + 1U);
    expect_eq(session_tool(), session_tool_select);
    expect(chrome_workspace_area_bool());
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!chrome_workspace_area_bool());
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], aid);
    session_undo();
    expect_eq(map_area_get_c(m, aid)->rings.len, rings_before_sub);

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

    // 5. Double-clicking Area edge enters direct curve-handle edit on clicked ring, and 'S' toggles auto-smooth.
    tools_test_dblclick_pos(editor_world_to_screen(make_pt(5.0, 6.0)), ev_mods_nil);
    expect_eq(editor_curve_edit_entity(), aid);
    expect_eq(editor_curve_edit_ring(), ring_id);
    bool cm_before = map_area_get_c(m, aid)->rings.v[0].curve.catmull_rom;
    editor_test_press_key('s', ev_mods_nil);
    expect_eq(map_area_get_c(m, aid)->rings.v[0].curve.catmull_rom, (bool) !cm_before);
    editor_test_press_key('s', ev_mods_nil);
    expect_eq(map_area_get_c(m, aid)->rings.v[0].curve.catmull_rom, cm_before);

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

    // Create Area [2..8]x[2..8]; auto-switches to Union.
    editor_drag_at(ev_button_left,
            editor_world_to_screen(make_pt(2.0, 2.0)),
            editor_world_to_screen(make_pt(8.0, 8.0)), ev_mods_nil);
    require(expect_eq(lvl->areas.len, 1U));
    map_id aid = lvl->areas.v[0].id;
    expect_eq(editor_curve_edit_entity(), map_id_nil);

    // Clicking an edge in Union mode (even after adding/picking an extrusion) binds curve edit
    // without needing to deselect or switch back to New mode.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.add_floor", ev_mods_nil);
    if (session_pick_active()) session_pick_cancel();
    engine_step();

    struct pos edge_px = editor_world_to_screen(make_pt(5.0, 2.0));
    tools_test_click_pos(edge_px, ev_mods_nil, 1);
    expect_eq(session_select_count(), 1U);
    expect_eq(editor_curve_edit_entity(), aid);

    // Dragging from a snapped corner in Union mode (after Esc leaves curve edit) draws a Union
    // shape instead of hijacking the corner vertex.
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect_eq(editor_curve_edit_entity(), map_id_nil);
    expect_eq(session_select_count(), 1U);
    editor_drag_at(ev_button_left,
            editor_world_to_screen(make_pt(8.0, 2.0)),
            editor_world_to_screen(make_pt(10.0, 5.0)), ev_mods_nil);
    {
        struct bbox ub = map_curve_bounds(&map_area_get_c(m, aid)->rings.v[0].curve, 0.0);
        expect_near(ub.x1, 10.0, 0.25);
        expect_eq(editor_curve_edit_entity(), map_id_nil);
    }
    session_undo(); // undo union
    session_undo(); // undo add_floor
    engine_step();

    editor_test_press_key('1', ev_mods_nil);
    tools_test_click_pos(edge_px, ev_mods_nil, 1);
    expect_eq(editor_curve_edit_entity(), aid);

    // 1. Escape while hovering Area outline exits curve edit cleanly without hover auto-rebind.
    ev_inject_mouse(edge_px, true);
    engine_step();
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect_eq(editor_curve_edit_entity(), map_id_nil);
    engine_step();
    expect_eq(editor_curve_edit_entity(), map_id_nil);

    // Second Escape clears selection.
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect_eq(session_select_count(), 0U);

    // Single-click inside an existing Area in Area mode selects it without creating a duplicate.
    tools_test_click_pos(editor_world_to_screen(make_pt(5.0, 4.0)), ev_mods_nil, 1);
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], aid);
    expect_eq(lvl->areas.len, 1U);

    // In Union mode with nothing selected, clicking an Area selects it cleanly.
    session_select_clear();
    editor_test_press_key('2', ev_mods_nil);
    tools_test_click_pos(editor_world_to_screen(make_pt(5.0, 4.0)), ev_mods_nil, 1);
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], aid);
    expect_eq(lvl->areas.len, 1U);
    editor_test_press_key('1', ev_mods_nil);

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

    // 4. Mid-drag Escape and Right-Click cancel Rect drag cleanly without creating an Area.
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

    ev_inject_mouse(editor_world_to_screen(make_pt(10.0, 2.0)), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(editor_world_to_screen(make_pt(13.0, 5.0)), true);
    engine_step();
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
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
    ptl.host.seg.ix = 0;
    ptl.host.seg.t = 0.5;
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

    // 8. Stacking many extrusions caps the list height and auto-scrolls the new bottom row into view.
    chrome_workspace_set_tool(session_tool_area, true);
    session_select_set(&aid, 1);
    engine_step();
    for (size_t i = 0; i < 7; ++i)
        tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.add_wall", ev_mods_nil);
    expect_eq(map_area_get_c(m, aid)->ops.len, 8U);
    struct rect op0_r = chrome_elem_rect(chrome_view_tool, str_lit("area.op_0"));
    struct rect op7_r = chrome_elem_rect(chrome_view_tool, str_lit("area.op_7"));
    expect(rect_is_nil(op0_r));  // Scrolled off top of height-capped list
    expect(!rect_is_nil(op7_r)); // Newly added bottom op scrolled into view

    // 9. Direct select.tab_objects click while area_bool is active clears area_bool/area_inspect
    //    so subsequent canvas drags do not boolean-draw.
    session_select_set(&aid, 1);
    chrome_workspace_set_tool(session_tool_select, true);
    engine_step();
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_inspector", ev_mods_nil);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.bool_subtract", ev_mods_nil);
    expect(chrome_workspace_area_bool());
    expect(chrome_workspace_area_inspect());
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_objects", ev_mods_nil);
    expect(!chrome_workspace_area_bool());
    expect(!chrome_workspace_area_inspect());
    size_t rings_before = map_area_get_c(m, aid)->rings.len;
    editor_drag_at(ev_button_left,
            editor_world_to_screen(make_pt(3.5, 3.5)),
            editor_world_to_screen(make_pt(6.5, 6.5)), ev_mods_nil);
    expect_eq(map_area_get_c(m, aid)->rings.len, rings_before);
    session_undo(); // restore aid position to [2..8]x[2..8]
    expect(session_set_area_props(aid, strbuf_str(&map_area_get_c(m, aid)->name), !map_area_get_c(m, aid)->roofed));
    expect(session_set_area_props(aid, strbuf_str(&map_area_get_c(m, aid)->name), !map_area_get_c(m, aid)->roofed));
    engine_step();

    // 10. Mid-drag Ctrl+Z / Ctrl+Y during Select -> Inspector boolean drag cancels drag cleanly
    //     even when history cannot step (verifying select_tool_cancel_drag -> editor_area_bool_cancel_drag).
    session_select_set(&aid, 1);
    engine_step();
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_inspector", ev_mods_nil);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.bool_subtract", ev_mods_nil);
    expect(chrome_workspace_area_bool());
    ev_inject_mouse(editor_world_to_screen(make_pt(3.5, 3.5)), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(editor_world_to_screen(make_pt(6.5, 6.5)), true);
    engine_step();
    editor_test_press_key('z', ev_mods_ctrl);
    size_t rings_after_undo = map_area_get_c(m, aid)->rings.len;
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_eq(map_area_get_c(m, aid)->rings.len, rings_after_undo);
    editor_test_press_key('y', ev_mods_ctrl);
    engine_step();

    // At tip of history (redo is a no-op), mid-drag Ctrl+Y still cancels active boolean drag.
    expect(!hist_can_redo(session_hist()));
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "area.bool_subtract", ev_mods_nil);
    expect(chrome_workspace_area_bool());
    ev_inject_mouse(editor_world_to_screen(make_pt(3.5, 3.5)), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(editor_world_to_screen(make_pt(6.5, 6.5)), true);
    engine_step();
    editor_test_press_key('y', ev_mods_ctrl);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_eq(map_area_get_c(m, aid)->rings.len, rings_after_undo);

    // 11. Multi-Area selection in Select -> Inspector hides area_props and shows hint.
    {
        map_id both[2] = { aid, aid2 };
        session_select_set(both, 2);
        engine_step();
        tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_inspector", ev_mods_nil);
        expect(!chrome_workspace_area_inspect());
        expect(!chrome_workspace_area_bool());
        expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.area_roofed"))));
        expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.shape_rect"))));
        expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.empty_hint"))));
        struct ui_panel *tp_m = ui_focus_panel();
        require_not_null(tp_m);
        const struct ui_label *eh = (const struct ui_label *)
            ui_layout_find_id(&tp_m->layout, str_lit("area.empty_hint"));
        require_not_null(eh);
        expect_str_eq(ui_str_str(&eh->str).str, "Select a single Area to edit.");
    }

    // 12. Hidden Area rings do not capture vertex snaps.
    {
        struct editor_snap_pt sp_vis = editor_snap_curve_pt(
                m, make_pt(2.05, 2.05), map_id_nil, SIZE_MAX, 64.0);
        expect(sp_vis.snapped_vert);
        expect(session_set_layer_visible(wall_lyr, false));
        struct editor_snap_pt sp_hid = editor_snap_curve_pt(
                m, make_pt(2.05, 2.05), map_id_nil, SIZE_MAX, 64.0);
        expect(!sp_hid.snapped_vert);
        expect(session_set_layer_visible(wall_lyr, true));
    }

    // 13. Marquee with Layer filter skips Area whose filtered op is hidden even if another op is visible.
    {
        map_id floor_lyr = map_level_find_layer_by_name(lvl, str_lit("Floor"), map_id_nil);
        require(expect_ne(floor_lyr, map_id_nil));
        require(expect_ne(floor_lyr, wall_lyr));
        struct map_area_op fop = map_area_op_default(map_area_op_floor);
        require(expect_ne(session_add_area_op(aid, floor_lyr, &fop), map_id_nil));
        map_area_op_free(&fop);

        expect(session_set_active_layer(wall_lyr));
        expect(session_set_layer_visible(wall_lyr, false));
        tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_objects", ev_mods_nil);
        tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "select.filter_layer", 1); // Active Layer (Walls)
        session_select_clear();
        editor_drag_at(ev_button_left,
                editor_world_to_screen(make_pt(9.5, 9.5)),
                editor_world_to_screen(make_pt(2.5, 1.5)), ev_mods_nil);
        expect(!session_is_selected(aid));

        expect(session_set_layer_visible(wall_lyr, true));
        session_select_clear();
        editor_drag_at(ev_button_left,
                editor_world_to_screen(make_pt(9.5, 9.5)),
                editor_world_to_screen(make_pt(2.5, 1.5)), ev_mods_nil);
        expect(session_is_selected(aid));
        tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.filter_reset", ev_mods_nil);
    }

    editor_test_end();
}


// -----------------------------------------------------------------------------
// Area Circle Brush (Shift+B): UI, wheel, single-click, 2-ring loop, Alt+Sub, Select
// -----------------------------------------------------------------------------

static void t_editor_area_circle_brush(void)
{
    editor_test_begin();
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(8.0, 6.0));
    chrome_workspace_set_tool(session_tool_area, true);
    engine_step();

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    struct ui_panel *tp = ui_focus_panel();
    if (!tp) {
        tools_test_click_elem(test_loc_here(), chrome_view_tool, "panel", ev_mods_nil);
        tp = ui_focus_panel();
    }
    require_not_null(tp);

    // 1. Brush sliders hidden for Rect; Shift+B switches to Circle Brush and reveals sliders.
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.brush_radius"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.brush_roughness"))));

    editor_test_press_key('b', ev_mods_shift);
    struct ui_button *b_brush = (struct ui_button *)
        ui_layout_find_id(&tp->layout, str_lit("area.shape_brush"));
    require_not_null(b_brush);
    expect(ui_button_checked(b_brush));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.brush_radius"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.brush_roughness"))));

    // 2. Wheel controls: bare = Radius (no zoom), Shift = Roughness, Ctrl = Zoom (no Radius change).
    struct rect cv = chrome_elem_rect(chrome_view_editor, str_lit("canvas"));
    struct pos mid = make_pos(cv.x + cv.w / 2, cv.y + cv.h / 2);
    struct ui_slider *s_rad = (struct ui_slider *)
        ui_layout_find_id(&tp->layout, str_lit("area.brush_radius"));
    struct ui_slider *s_rough = (struct ui_slider *)
        ui_layout_find_id(&tp->layout, str_lit("area.brush_roughness"));
    require(s_rad && s_rough);

    double r0 = ui_slider_value(s_rad);
    editor_scroll_at(mid, 1.0, ev_mods_nil);
    expect_near(ui_slider_value(s_rad), r0 * 1.12, 1e-6);
    expect_near(session_zoom(), 1.0, 1e-9);
    editor_scroll_at(mid, -1.0, ev_mods_nil);
    expect_near(ui_slider_value(s_rad), r0, 1e-6);

    double rg0 = ui_slider_value(s_rough);
    editor_scroll_at(mid, 2.0, ev_mods_shift);
    expect_near(ui_slider_value(s_rough), rg0 + 10.0, 1e-6);
    editor_scroll_at(mid, -2.0, ev_mods_shift);
    expect_near(ui_slider_value(s_rough), rg0, 1e-6);

    editor_scroll_at(mid, 1.0, ev_mods_ctrl);
    expect_gt(session_zoom(), 1.0);
    expect_near(ui_slider_value(s_rad), r0, 1e-9);
    session_set_zoom(1.0);

    editor_scroll_at(mid, NAN, ev_mods_nil);
    expect(isfinite(ui_slider_value(s_rad)));
    expect_near(ui_slider_value(s_rad), r0, 1e-9);
    editor_scroll_at(mid, NAN, ev_mods_shift);
    expect(isfinite(ui_slider_value(s_rough)));
    expect_near(ui_slider_value(s_rough), rg0, 1e-9);

    // 3. Single click in New mode stamps a smooth circular Area.
    tools_test_click_pos(editor_world_to_screen(make_pt(3.0, 3.0)), ev_mods_nil, 1);
    require(expect_eq(lvl->areas.len, 1U));
    const struct map_area *a1 = &lvl->areas.v[0];
    map_id a1_id = a1->id;
    expect_eq(a1->rings.len, 1U);
    expect(a1->rings.v[0].curve.catmull_rom);
    struct bbox b1 = map_area_bounds(a1);
    expect_near(b1.x0, 2.0, 0.35);
    expect_near(b1.x1, 4.0, 0.35);

    // Hovering an active area's outline in Circle Brush mode still adjusts radius via wheel.
    editor_test_press_key('1', ev_mods_nil);
    struct pos outline_px = editor_world_to_screen(make_pt(4.0, 3.0));
    tools_test_click_pos(outline_px, ev_mods_nil, 1);
    expect_eq(editor_curve_edit_entity(), a1_id);
    editor_scroll_at(outline_px, 1.0, ev_mods_nil);
    expect_near(ui_slider_value(s_rad), r0 * 1.12, 1e-6);
    expect_near(session_zoom(), 1.0, 1e-9);
    editor_scroll_at(outline_px, -1.0, ev_mods_nil);
    expect_near(ui_slider_value(s_rad), r0, 1e-6);
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect_eq(editor_curve_edit_entity(), map_id_nil);

    // Mid-drag Escape cancels Circle Brush stroke cleanly without creating an Area.
    editor_test_press_key('1', ev_mods_nil);
    ev_inject_mouse(editor_world_to_screen(make_pt(3.0, 6.0)), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(editor_world_to_screen(make_pt(5.0, 6.0)), true);
    engine_step();
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_eq(lvl->areas.len, 1U);

    // Toggling 'S' mid-drag updates the brush smooth mode & committed curve cleanly.
    editor_test_press_key('1', ev_mods_nil);
    ev_inject_mouse(editor_world_to_screen(make_pt(3.0, 9.0)), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(editor_world_to_screen(make_pt(4.5, 9.0)), true);
    engine_step();
    editor_test_press_key('s', ev_mods_nil);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    require(expect_eq(lvl->areas.len, 2U));
    expect(!lvl->areas.v[1].rings.v[0].curve.catmull_rom);
    editor_test_press_key('s', ev_mods_nil);

    // 4. Dragging a closed loop around a center in New mode creates a 2-ring Area (outer + hole).
    editor_test_press_key('1', ev_mods_nil);
    static const struct pt loop_pts[5] = {
        { 7.0, 3.0 }, { 12.0, 3.0 }, { 12.0, 8.0 }, { 7.0, 8.0 }, { 7.0, 3.0 },
    };
    ev_inject_mouse(editor_world_to_screen(loop_pts[0]), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    for (size_t i = 1; i < array_len(loop_pts); ++i) {
        ev_inject_mouse(editor_world_to_screen(loop_pts[i]), true);
        engine_step();
    }
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();

    require(expect_eq(lvl->areas.len, 3U));
    map_id loop_aid = lvl->areas.v[2].id;
    const struct map_area *loop_a = map_area_get_c(m, loop_aid);
    require_not_null(loop_a);
    require(expect_eq(loop_a->rings.len, 2U));

    // 5. Momentary Alt+Drag (Subtract) carves an interior hole into a solid Area.
    session_set_cam_center(make_pt(10.0, 6.0));
    engine_step();
    editor_test_press_key('r', ev_mods_nil);
    editor_test_press_key('1', ev_mods_nil);
    editor_drag_at(ev_button_left,
            editor_world_to_screen(make_pt(11.5, 2.5)),
            editor_world_to_screen(make_pt(15.5, 8.5)), ev_mods_nil);
    require(expect_eq(lvl->areas.len, 4U));
    map_id box_aid = lvl->areas.v[3].id;
    editor_test_press_key('b', ev_mods_shift);
    editor_test_press_key('1', ev_mods_nil);
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "area.brush_radius", "0.60");
    ev_inject_mouse(editor_world_to_screen(make_pt(13.2, 5.5)), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_alt);
    engine_step();
    ev_inject_mouse(editor_world_to_screen(make_pt(13.8, 5.5)), true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_alt);
    engine_step();
    expect_eq(map_area_get_c(m, box_aid)->rings.len, 2U);

    // 6. Select -> Area Inspector in-place Union & Subtract with Circle Brush.
    chrome_workspace_set_tool(session_tool_select, true);
    session_select_set(&box_aid, 1);
    engine_step();
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_inspector", ev_mods_nil);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.shape_brush"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.brush_radius"))));

    // Union lobe on right edge (x1 grows past 16.5).
    editor_test_press_key('2', ev_mods_nil);
    expect(chrome_workspace_area_bool());
    ev_inject_mouse(editor_world_to_screen(make_pt(15.2, 5.5)), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(editor_world_to_screen(make_pt(16.3, 5.5)), true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_gt(map_area_bounds(map_area_get_c(m, box_aid)).x1, 16.5);

    // Subtract second hole inside box_aid -> rings increases to 3.
    editor_test_press_key('3', ev_mods_nil);
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "area.brush_radius", "0.45");
    tools_test_click_pos(editor_world_to_screen(make_pt(12.5, 3.6)), ev_mods_nil, 1);
    expect_eq(map_area_get_c(m, box_aid)->rings.len, 3U);

    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!chrome_workspace_area_bool());
    expect_eq(session_tool(), session_tool_select);

    editor_test_end();

    // 7. Headless GL check: toggling 'S' mid-drag immediately updates live Circle Brush preview.
    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(480, 360),
        .no_msaa = true,
    });
    chrome_hide(chrome_view_tool);
    session_set_grid(false);
    session_set_lighting(false);
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(5.0, 4.0));
    chrome_workspace_set_tool(session_tool_area, false);
    editor_test_press_key('b', ev_mods_shift);
    engine_step();

    ev_inject_mouse(editor_world_to_screen(make_pt(3.5, 4.0)), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(editor_world_to_screen(make_pt(6.5, 4.0)), true);
    engine_step();
    locus_cleanup(image_free) struct image pv_smooth = engine_capture();

    editor_test_press_key('s', ev_mods_nil);
    locus_cleanup(image_free) struct image pv_poly = engine_capture();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();

    bool preview_changed = false;
    for (uint32_t y = 0; y < pv_smooth.h && !preview_changed; ++y) {
        for (uint32_t x = 0; x < pv_smooth.w; ++x) {
            if (!rgba_eq(*image_at(&pv_smooth, x, y), *image_at(&pv_poly, x, y))) {
                preview_changed = true;
                break;
            }
        }
    }
    expect(preview_changed);
    expect_eq(glad_glGetError(), editor_gl_no_error);
    editor_test_headless_end();
}
