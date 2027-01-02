/* select_objects_test.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static map_id sel_test_add_obj(
        map_id layer_id, double x, double y, const char *name, const char *uri)
{
    struct map_object obj = map_object_default();
    if (name) strbuf_set_cstr(&obj.name, name);
    if (uri) map_asset_ref_set(&obj.asset, make_str_cstr(uri), 128, 128);
    obj.pos = make_pt(x, y);
    map_id id = session_add_object(layer_id, &obj);
    map_object_free(&obj);
    return id;
}

static map_id sel_test_add_text(map_id layer_id, double x, double y, const char *body)
{
    struct map_text txt = map_text_default();
    strbuf_set_cstr(&txt.text, body);
    txt.pos = make_pt(x, y);
    txt.cached_dim.w = 2.0;
    txt.cached_dim.h = 0.8;
    map_id id = session_add_text(layer_id, &txt);
    map_text_free(&txt);
    return id;
}


// -----------------------------------------------------------------------------
// 1. 7-bit Filters, Groups Tree Hierarchy, Ctrl+G/Shift+G & Isolation
// -----------------------------------------------------------------------------

static void t_editor_select_filters_groups_tree_and_isolation(void)
{
    tools_test_full_begin();
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(8.0, 8.0));
    chrome_workspace_set_tool(session_tool_select, true);
    engine_step();

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    map_id lyr_a = lvl->active_layer;
    map_id lyr_b = editor_test_add_layer(lvl->id, "Upper Props", lvl->layers.len);
    require(expect_ne(lyr_b, map_id_nil));
    expect(session_set_active_layer(lyr_a));

    map_id o_a = sel_test_add_obj(lyr_a, 3.0, 3.0, "Oak Barrel", nullptr);
    map_id o_b = sel_test_add_obj(lyr_b, 4.0, 3.0, "Upper Crate", nullptr);
    map_id o_free = sel_test_add_obj(lyr_a, 10.0, 3.0, "Loose Stool", nullptr);
    map_id t_a = sel_test_add_text(lyr_a, 3.0, 6.0, "Tavern Sign");
    map_id t_free = sel_test_add_text(lyr_a, 10.0, 6.0, "Hall Label");

    struct map_wall w = map_wall_default();
    strbuf_set_cstr(&w.name, "Stone Wall");
    map_curve_push(&w.curve, make_pt(2.0, 10.0));
    map_curve_push(&w.curve, make_pt(6.0, 10.0));
    map_id wid = session_add_wall(lyr_a, &w);
    map_wall_free(&w);
    engine_step();

    // 1. All 7 kind filters: Alt+Click Object / Text solos; canvas & tree respect them.
    struct ui_panel *tp = ui_focus_panel();
    if (!tp) {
        tools_test_click_elem(test_loc_here(), chrome_view_tool, "panel", ev_mods_nil);
        tp = ui_focus_panel();
    }
    require_not_null(tp);
    struct ui_tree *tree = (struct ui_tree *) ui_layout_find_id(
            &tp->layout, str_lit("select.select_tree"));
    require_not_null(tree);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.filter_object", ev_mods_alt);
    expect_ne(ui_tree_user(tree, o_free), ui_tree_node_nil);
    expect_eq(ui_tree_user(tree, t_free), ui_tree_node_nil);
    expect_eq(ui_tree_user(tree, wid), ui_tree_node_nil);
    tools_test_click_pos(editor_world_to_screen(make_pt(10.0, 6.0)), ev_mods_nil, 1);
    expect_eq(session_select_count(), 0U);
    tools_test_click_pos(editor_world_to_screen(make_pt(10.0, 3.0)), ev_mods_nil, 1);
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], o_free);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.filter_text", ev_mods_alt);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_objects", ev_mods_nil);
    expect_eq(ui_tree_user(tree, o_free), ui_tree_node_nil);
    expect_ne(ui_tree_user(tree, t_free), ui_tree_node_nil);
    tools_test_click_pos(editor_world_to_screen(make_pt(10.0, 6.0)), ev_mods_nil, 1);
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], t_free);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.filter_reset", ev_mods_nil);
    session_select_clear();
    engine_step();

    // 2. Group creation via Ctrl+G, nested child group, rename via Group Inspector,
    //    and Groups tree hierarchy (without duplicating grouped items in Layers).
    const map_id inner_ids[2] = { o_a, o_b };
    session_select_set(inner_ids, 2);
    engine_step();
    editor_test_press_key('g', ev_mods_ctrl);
    require(expect_eq(session_select_count(), 1U));
    map_id child_gid = session_select_ids()[0];
    expect_eq(map_id_kind(child_gid), map_kind_group);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("select.group_name"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("select.group_ungroup"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("select.group_save_prefab"))));

    struct ui_label *gm_lbl = (struct ui_label *) ui_layout_find_id(
            &tp->layout, str_lit("select.group_members"));
    require_not_null(gm_lbl);
    expect_str_eq(ui_str_str(&gm_lbl->str).str, "2 items across 2 layers");

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.group_name", ev_mods_nil);
    editor_test_press_key('a', ev_mods_ctrl);
    tools_test_type_str("Inner Cluster");
    editor_test_press_key(ev_key_return, ev_mods_nil);
    expect_str_eq(strbuf_cstr(&map_group_get_c(m, child_gid)->name), "Inner Cluster");

    const map_id outer_ids[2] = { child_gid, t_a };
    session_select_set(outer_ids, 2);
    engine_step();
    editor_test_press_key('g', ev_mods_ctrl);
    require(expect_eq(session_select_count(), 1U));
    map_id parent_gid = session_select_ids()[0];
    expect_eq(map_id_kind(parent_gid), map_kind_group);
    expect(session_rename_group(parent_gid, str_lit("Tavern Corner")));

    // Groups filter solo hides non-groups; Reset restores all; Groups tree shows hierarchy.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_objects", ev_mods_nil);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.filter_group", ev_mods_alt);
    expect_ne(ui_tree_user(tree, parent_gid), ui_tree_node_nil);
    expect_eq(ui_tree_user(tree, o_free), ui_tree_node_nil);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.filter_reset", ev_mods_nil);

    ui_tree_node n_pg = ui_tree_user(tree, parent_gid);
    ui_tree_node n_cg = ui_tree_user(tree, child_gid);
    ui_tree_node n_oa = ui_tree_user(tree, o_a);
    ui_tree_node n_ob = ui_tree_user(tree, o_b);
    ui_tree_node n_ta = ui_tree_user(tree, t_a);
    require(n_pg != ui_tree_node_nil && n_cg != ui_tree_node_nil &&
            n_oa != ui_tree_node_nil && n_ob != ui_tree_node_nil &&
            n_ta != ui_tree_node_nil);
    ui_tree_node n_grp_hdr = ui_tree_at(tree, n_pg)->parent;
    require(n_grp_hdr != ui_tree_node_nil);
    expect_str_eq(strbuf_cstr(&ui_tree_at(tree, n_grp_hdr)->str), "Groups");
    expect_eq(ui_tree_at(tree, n_cg)->parent, n_pg);
    expect_eq(ui_tree_at(tree, n_oa)->parent, n_cg);
    expect_eq(ui_tree_at(tree, n_ob)->parent, n_cg);
    expect_eq(ui_tree_at(tree, n_ta)->parent, n_pg);
    expect_gt(ui_tree_at(tree, n_oa)->meta.len, 0U);

    // Direct member click in Groups tree selects leaf o_a immediately.
    struct rect tr_r = chrome_elem_rect(chrome_view_tool, str_lit("select.select_tree"));
    tools_test_click_pos(tools_test_tree_row_pos(tr_r, n_oa), ev_mods_nil, 1);
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], o_a);

    // 3. Nested Group Edit Isolation:
    //    Click o_a on canvas -> picks top group parent_gid;
    //    Double-click parent_gid -> enters isolation (editor.group_edit scope);
    //    Clicking outside item fails & pops stack; re-enter -> double-click child_gid -> Esc pops one level at a time.
    session_select_clear();
    tools_test_click_pos(editor_world_to_screen(make_pt(3.0, 3.0)), ev_mods_nil, 1);
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], parent_gid);

    tools_test_dblclick_pos(editor_world_to_screen(make_pt(3.0, 3.0)), ev_mods_nil);
    expect(chrome_workspace_group_edit());
    expect(ui_scope_is_active(chrome_scope_editor_group_edit));
    expect_eq(session_select_count(), 0U);

    // Outside item (o_free) cannot be picked during isolation.
    tools_test_click_pos(editor_world_to_screen(make_pt(10.0, 3.0)), ev_mods_nil, 1);
    expect_eq(session_select_count(), 0U);

    // Clicking empty space pops isolation.
    tools_test_click_pos(editor_world_to_screen(make_pt(12.0, 12.0)), ev_mods_nil, 1);
    expect(!chrome_workspace_group_edit());
    expect(!ui_scope_is_active(chrome_scope_editor_group_edit));

    // Re-enter parent_gid, click direct child t_a, then double-click child_gid -> pick o_b.
    tools_test_dblclick_pos(editor_world_to_screen(make_pt(3.0, 6.0)), ev_mods_nil);
    expect(chrome_workspace_group_edit());
    tools_test_click_pos(editor_world_to_screen(make_pt(3.0, 6.0)), ev_mods_nil, 1);
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], t_a);

    tools_test_click_pos(editor_world_to_screen(make_pt(3.0, 3.0)), ev_mods_nil, 1);
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], child_gid);

    tools_test_dblclick_pos(editor_world_to_screen(make_pt(3.0, 3.0)), ev_mods_nil);
    expect(chrome_workspace_group_edit());
    expect_eq(session_select_count(), 0U);
    tools_test_click_pos(editor_world_to_screen(make_pt(4.0, 3.0)), ev_mods_nil, 1);
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], o_b);

    // 1st Esc pops child_gid back to parent_gid; Ctrl+A inside isolation selects direct children only;
    // 2nd Esc exits parent_gid.
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect(chrome_workspace_group_edit());
    expect_eq(session_select_count(), 0U);
    editor_test_press_key('a', ev_mods_ctrl);
    expect_eq(session_select_count(), 2U);
    expect(session_is_selected(child_gid));
    expect(session_is_selected(t_a));
    expect(!session_is_selected(o_free));
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!chrome_workspace_group_edit());
    expect(!ui_scope_is_active(chrome_scope_editor_group_edit));

    // Group Inspector foc_group_name must clear when switching G1 -> non-group -> G2.
    map_id g1_a = sel_test_add_obj(lvl->active_layer, 12.0, 10.0, "G1A", nullptr);
    map_id g1_b = sel_test_add_obj(lvl->active_layer, 13.0, 10.0, "G1B", nullptr);
    map_id g2_a = sel_test_add_obj(lvl->active_layer, 12.0, 12.0, "G2A", nullptr);
    map_id g2_b = sel_test_add_obj(lvl->active_layer, 13.0, 12.0, "G2B", nullptr);
    const map_id g1_ids[2] = { g1_a, g1_b };
    const map_id g2_ids[2] = { g2_a, g2_b };
    session_select_set(g1_ids, 2);
    map_id g1_id = session_group_selection(str_lit("Group One"), map_id_nil);
    session_select_set(g2_ids, 2);
    map_id g2_id = session_group_selection(str_lit("Group Two"), map_id_nil);
    require(g1_id != map_id_nil && g2_id != map_id_nil);

    session_select_set(&g1_id, 1);
    engine_step();
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_inspector", ev_mods_nil);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.group_name", ev_mods_nil);
    session_select_set(&o_free, 1);
    engine_step();
    session_select_set(&g2_id, 1);
    engine_step();
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.group_name", ev_mods_nil);
    editor_test_press_key('a', ev_mods_ctrl);
    tools_test_type_str("Group Two Renamed");
    editor_test_press_key(ev_key_return, ev_mods_nil);
    expect_str_eq(strbuf_cstr(&map_group_get_c(m, g1_id)->name), "Group One");
    expect_str_eq(strbuf_cstr(&map_group_get_c(m, g2_id)->name), "Group Two Renamed");

    // Shift+double-click must NOT enter group or text edit mode.
    session_select_clear();
    engine_step();
    struct pos g1_pos = editor_world_to_screen(make_pt(12.0, 10.0));
    ev_inject_mouse(g1_pos, true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_shift, 2);
    engine_step();
    ev_inject_button_clicks(ev_button_left, ev_state_up, ev_mods_shift, 2);
    engine_step();
    expect(!chrome_workspace_group_edit());

    // 4. Ungroup via Ctrl+Shift+G & Inspector Ungroup button.
    session_select_set(&parent_gid, 1);
    engine_step();
    editor_test_press_key('g', ev_mods_ctrl | ev_mods_shift);
    expect_null(map_group_get_c(m, parent_gid));
    expect_eq(session_select_count(), 2U);

    session_select_set(&child_gid, 1);
    engine_step();
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.group_ungroup", ev_mods_nil);
    expect_null(map_group_get_c(m, child_gid));
    expect_eq(session_select_count(), 2U);

    // 5. select_prune_group_stack() prunes reparented nested group at i > 0.
    map_id rn_a = sel_test_add_obj(lvl->active_layer, 5.0, 12.0, "RNa", nullptr);
    map_id rn_b = sel_test_add_obj(lvl->active_layer, 6.0, 12.0, "RNb", nullptr);
    session_select_set(&rn_a, 1);
    map_id rn_child = session_group_selection(str_lit("RN Child"), map_id_nil);
    const map_id rn_outer_ids[2] = { rn_child, rn_b };
    session_select_set(rn_outer_ids, 2);
    map_id rn_parent = session_group_selection(str_lit("RN Parent"), map_id_nil);
    require(rn_child != map_id_nil && rn_parent != map_id_nil);
    session_select_clear();
    engine_step();

    tools_test_dblclick_pos(editor_world_to_screen(make_pt(6.0, 12.0)), ev_mods_nil);
    expect(chrome_workspace_group_edit());
    tools_test_dblclick_pos(editor_world_to_screen(make_pt(5.0, 12.0)), ev_mods_nil);
    expect(chrome_workspace_group_edit());

    struct map_group *pg_mut = map_group_get(m, rn_parent);
    struct map_group *cg_mut = map_group_get(m, rn_child);
    require(pg_mut && cg_mut);
    for (size_t i = 0; i < pg_mut->members.len; ++i) {
        if (pg_mut->members.v[i] == rn_child) {
            arr_erase(&pg_mut->members, i);
            break;
        }
    }
    cg_mut->group_id = map_id_nil;
    // Emit session_topic_selection (with non-empty -> empty or layer toggle) so select_tool_sync prunes.
    session_select_set(&rn_a, 1);
    engine_step();
    session_select_clear();
    engine_step();
    expect(chrome_workspace_group_edit());
    editor_test_press_key('a', ev_mods_ctrl);
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], rn_b);
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!chrome_workspace_group_edit());

    editor_test_end();
}


// -----------------------------------------------------------------------------
// 2. OBB Transform Gizmo (Center/Alt Scale, Shift Rotate, Undo) & Z-Order
// -----------------------------------------------------------------------------

static void t_editor_select_obb_gizmo_and_zorder(void)
{
    editor_test_begin();
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(8.0, 8.0));
    chrome_workspace_set_tool(session_tool_select, true);
    engine_step();

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    // Object with 128x128 asset -> natural dim 0.5x0.5 (hw = 0.25, hh = 0.25).
    map_id oid = sel_test_add_obj(lvl->active_layer, 6.0, 6.0, "Crate", "fs:mock/crate.png");
    const struct map_object *obj = map_object_get_c(m, oid);
    require_not_null(obj);
    session_select_set(&oid, 1);
    engine_step();

    // 1. Corner drag uniform scale around center: (6.25, 6.25) -> (6.50, 6.50) doubles scale to 2.0x.
    struct pos corner_br = editor_world_to_screen(make_pt(6.25, 6.25));
    struct pos corner_br_2x = editor_world_to_screen(make_pt(6.50, 6.50));
    editor_drag_at(ev_button_left, corner_br, corner_br_2x, ev_mods_nil);
    obj = map_object_get_c(m, oid);
    expect_near(obj->scale, 2.0, 1e-3);
    expect_near(obj->pos.x, 6.0, 1e-6);
    expect_near(obj->pos.y, 6.0, 1e-6);

    // Single-step undo restores scale = 1.0.
    session_undo();
    obj = map_object_get_c(m, oid);
    expect_near(obj->scale, 1.0, 1e-6);

    // 2. Alt+Corner drag scales around opposite corner (5.75, 5.75):
    //    dragging (6.25, 6.25) -> (6.75, 6.75) doubles scale to 2.0x and shifts center to (6.25, 6.25).
    struct pos corner_br_alt = editor_world_to_screen(make_pt(6.75, 6.75));
    editor_drag_at(ev_button_left, corner_br, corner_br_alt, ev_mods_alt);
    obj = map_object_get_c(m, oid);
    expect_near(obj->scale, 2.0, 1e-3);
    expect_near(obj->pos.x, 6.25, 1e-3);
    expect_near(obj->pos.y, 6.25, 1e-3);
    session_undo();
    obj = map_object_get_c(m, oid);
    expect_near(obj->scale, 1.0, 1e-6);
    expect_near(obj->pos.x, 6.0, 1e-6);

    // 3. Rotation stem handle drag snaps to 15 deg major angles when Grid Snap is ON;
    //    Shift momentarily disables snap for free rotation.
    //    Top edge at y = 6.0 - 0.25 = 5.75; stem is 22px above -> y = 5.75 - 22/64.
    session_set_snap(true);
    struct pos rot_handle = editor_world_to_screen(make_pt(6.0, 5.75 - 22.0 / 64.0));
    // Drag to ~(7.0, 5.9) -> ~84 deg clockwise from -90 -> snaps to +90 deg!
    struct pos rot_target = editor_world_to_screen(make_pt(7.0, 5.9));
    editor_drag_at(ev_button_left, rot_handle, rot_target, ev_mods_nil);
    obj = map_object_get_c(m, oid);
    expect_near(obj->angle, M_PI_2, 1e-6);
    session_undo();
    expect_near(map_object_get_c(m, oid)->angle, 0.0, 1e-6);

    // Off-grid starting angle (7 deg) snaps onto exact absolute 90 deg (not 97 deg) when snap is ON.
    struct map_object tilted = map_object_clone(map_object_get_c(m, oid));
    tilted.angle = 7.0 * (M_PI / 180.0);
    require(expect(session_set_objects_props(&oid, 1, &tilted, str_lit("Tilt"), 0)));
    map_object_free(&tilted);
    engine_step();
    struct pt top_u = make_pt(sin(7.0 * (M_PI / 180.0)), -cos(7.0 * (M_PI / 180.0)));
    struct pos tilt_rot = editor_world_to_screen(
            pt_add(make_pt(6.0, 6.0), pt_scale(top_u, 0.25 + 22.0 / 64.0)));
    editor_drag_at(ev_button_left, tilt_rot, rot_target, ev_mods_nil);
    expect_near(map_object_get_c(m, oid)->angle, M_PI_2, 1e-6);
    session_undo();
    session_undo();
    expect_near(map_object_get_c(m, oid)->angle, 0.0, 1e-6);

    // Holding Shift with Grid Snap ON bypasses 15 deg snap (free ~84 deg rotation).
    editor_drag_at(ev_button_left, rot_handle, rot_target, ev_mods_shift);
    double free_ang = map_object_get_c(m, oid)->angle;
    expect_gt(free_ang, 1.35);
    expect_lt(free_ang, M_PI_2 - 0.05);
    session_undo();

    // 4. Gizmo also operates on text, freestanding portal, and groups; skips locked entities.
    map_id tid = sel_test_add_text(lvl->active_layer, 9.0, 6.0, "Room Title");
    session_select_set(&tid, 1);
    engine_step();
    struct pos txt_rot = editor_world_to_screen(make_pt(9.0, 5.6 - 22.0 / 64.0));
    editor_drag_at(ev_button_left, txt_rot, editor_world_to_screen(make_pt(10.0, 6.0)), ev_mods_nil);
    expect_near(map_text_get_c(m, tid)->angle, M_PI_2, 1e-6);

    struct map_portal fp = map_portal_default();
    fp.pos = make_pt(12.0, 6.0);
    map_id fpid = session_add_portal(lvl->active_layer, &fp);
    map_portal_free(&fp);
    session_select_set(&fpid, 1);
    engine_step();
    struct pos ptl_corner = editor_world_to_screen(make_pt(12.5, 6.125));
    editor_drag_at(ev_button_left, ptl_corner, editor_world_to_screen(make_pt(13.0, 6.25)), ev_mods_nil);
    expect_near(map_portal_get_c(m, fpid)->scale, 2.0, 1e-2);

    // Clamped text gizmo scale must not drift on drag-back after hitting map_text_max_size.
    session_set_zoom(0.15);
    session_set_cam_center(make_pt(8.0, 8.0));
    struct map_text big_t = map_text_default();
    strbuf_set_cstr(&big_t.text, "Clamp");
    big_t.pos = make_pt(6.0, 6.0);
    big_t.font.size = 16.0;
    map_id big_tid = session_add_text(lvl->active_layer, &big_t);
    map_text_free(&big_t);
    require(expect_ne(big_tid, map_id_nil));
    session_select_set(&big_tid, 1);
    engine_step();

    double tw = 0.0, th = 0.0;
    require(map_text_box_size(map_text_get_c(m, big_tid), &tw, &th));
    double hx = 0.5 * tw, hy = 0.5 * th;
    // Drag bottom-right corner to 4.0x (clamps to 2.0x = 32.0), then back to 2.5x
    // (must remain 32.0 without shrinking!), then back to 1.5x (24.0).
    ev_inject_mouse(editor_world_to_screen(make_pt(6.0 + hx, 6.0 + hy)), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(editor_world_to_screen(make_pt(6.0 + 4.0 * hx, 6.0 + 4.0 * hy)), true);
    engine_step();
    expect_near(map_text_get_c(m, big_tid)->font.size, 32.0, 1e-3);
    ev_inject_mouse(editor_world_to_screen(make_pt(6.0 + 2.5 * hx, 6.0 + 2.5 * hy)), true);
    engine_step();
    expect_near(map_text_get_c(m, big_tid)->font.size, 32.0, 1e-3);
    ev_inject_mouse(editor_world_to_screen(make_pt(6.0 + 1.5 * hx, 6.0 + 1.5 * hy)), true);
    engine_step();
    expect_near(map_text_get_c(m, big_tid)->font.size, 24.0, 0.1);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    session_set_zoom(1.0);

    // Locked layer disables OBB gizmo.
    expect(session_set_layer_locked(lvl->active_layer, true));
    engine_step();
    editor_drag_at(ev_button_left, editor_world_to_screen(make_pt(13.0, 6.25)),
                   editor_world_to_screen(make_pt(14.0, 6.50)), ev_mods_nil);
    expect_near(map_portal_get_c(m, fpid)->scale, 2.0, 1e-2);
    expect(session_set_layer_locked(lvl->active_layer, false));

    // 5. Intra-layer Z-order commands (], [, Ctrl+], Ctrl+[) & Inspector Z-order buttons.
    map_id o0 = sel_test_add_obj(lvl->active_layer, 4.0, 10.0, "Bottom", nullptr);
    map_id o1 = sel_test_add_obj(lvl->active_layer, 4.0, 10.0, "Middle", nullptr);
    map_id o2 = sel_test_add_obj(lvl->active_layer, 4.0, 10.0, "Top", nullptr);
    const struct map_layer *lyr = map_active_layer(m);
    size_t base_ix = lyr->items.len - 3U;
    expect_eq(lyr->items.v[base_ix + 0], o0);
    expect_eq(lyr->items.v[base_ix + 1], o1);
    expect_eq(lyr->items.v[base_ix + 2], o2);

    // Canvas pick hits topmost (o2).
    tools_test_click_pos(editor_world_to_screen(make_pt(4.0, 10.0)), ev_mods_nil, 1);
    expect_eq(session_select_ids()[0], o2);

    // '[' sends o2 backward -> o0, o2, o1.
    editor_test_press_key('[', ev_mods_nil);
    expect_eq(lyr->items.v[base_ix + 0], o0);
    expect_eq(lyr->items.v[base_ix + 1], o2);
    expect_eq(lyr->items.v[base_ix + 2], o1);

    // 'Ctrl+]' brings o0 to front -> o2, o1, o0; canvas pick now hits o0!
    session_select_set(&o0, 1);
    engine_step();
    editor_test_press_key(']', ev_mods_ctrl);
    expect_eq(lyr->items.v[base_ix + 0], o2);
    expect_eq(lyr->items.v[base_ix + 1], o1);
    expect_eq(lyr->items.v[base_ix + 2], o0);
    tools_test_click_pos(editor_world_to_screen(make_pt(4.0, 10.0)), ev_mods_nil, 1);
    expect_eq(session_select_ids()[0], o0);

    // Inspector Z-order buttons: z_back sends o0 to layer index 0 -> o0 at front-of-back [0],
    // then z_forward brings o2 forward past o1.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_inspector", ev_mods_nil);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.z_back", ev_mods_nil);
    expect_eq(lyr->items.v[0], o0);
    expect_eq(lyr->items.v[lyr->items.len - 2U], o2);
    expect_eq(lyr->items.v[lyr->items.len - 1U], o1);

    session_select_set(&o2, 1);
    engine_step();
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.z_forward", ev_mods_nil);
    expect_eq(lyr->items.v[0], o0);
    expect_eq(lyr->items.v[lyr->items.len - 2U], o1);
    expect_eq(lyr->items.v[lyr->items.len - 1U], o2);

    session_undo();
    expect_eq(lyr->items.v[lyr->items.len - 2U], o2);
    expect_eq(lyr->items.v[lyr->items.len - 1U], o1);

    editor_test_end();
}


// -----------------------------------------------------------------------------
// 3. Universal Clipboard (Ctrl+C/X/V/D) & Save as Prefab Modal
// -----------------------------------------------------------------------------

static void t_editor_clipboard_and_save_prefab(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_prefab_modal_XXXXXX");
    require(tmp.ok);

    char root[PATH_MAX] = {0}, cfg[PATH_MAX] = {0}, cache[PATH_MAX] = {0};
    char prefabs[PATH_MAX] = {0}, dir_obj[PATH_MAX] = {0}, crate_png[PATH_MAX] = {0};
    test_join_path(root, sizeof(root), tmp.path, "root");
    test_join_path(cfg, sizeof(cfg), tmp.path, "assets.cfg");
    test_join_path(cache, sizeof(cache), tmp.path, "cache");
    test_join_path(prefabs, sizeof(prefabs), tmp.path, "prefabs");
    test_join_path(dir_obj, sizeof(dir_obj), root, "objects/props");
    test_join_path(crate_png, sizeof(crate_png), dir_obj, "crate.png");
    require(dir_create_all(make_str_cstr(dir_obj)));
    require(dir_create_all(make_str_cstr(prefabs)));
    obj_test_write_png_color(crate_png, 128, 128, make_rgba(150, 100, 70, 255));

    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(1280, 800),
        .no_msaa = true,
    });

    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = make_str_cstr(cfg),
        .cache_dir = make_str_cstr(cache),
        .default_root = make_str_cstr(root),
        .prefabs_dir = make_str_cstr(prefabs),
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

    // Build mixed entities: Area, Wall + hosted Portal, Path, Group(2 Objects), Text.
    struct map_area a = map_area_default();
    struct map_curve rc = { .closed = true };
    map_curve_push(&rc, make_pt(2.0, 2.0));
    map_curve_push(&rc, make_pt(4.0, 2.0));
    map_curve_push(&rc, make_pt(4.0, 4.0));
    map_curve_push(&rc, make_pt(2.0, 4.0));
    (void) map_area_add_ring(&a, &rc);
    map_curve_free(&rc);
    map_id aid = session_add_area(lvl->id, &a);
    map_area_free(&a);

    struct map_wall w = map_wall_default();
    map_curve_push(&w.curve, make_pt(2.0, 6.0));
    map_curve_push(&w.curve, make_pt(6.0, 6.0));
    map_id wid = session_add_wall(lvl->active_layer, &w);
    map_wall_free(&w);

    struct map_portal ptl = map_portal_default();
    ptl.host.id = wid;
    ptl.host.seg.ix = 0;
    ptl.host.seg.t = 0.5;
    map_id pid_portal = session_add_portal(lvl->active_layer, &ptl);
    map_portal_free(&ptl);

    struct map_path p = map_path_default();
    map_curve_push(&p.curve, make_pt(2.0, 8.0));
    map_curve_push(&p.curve, make_pt(5.0, 8.0));
    map_id pid_path = session_add_path(lvl->active_layer, &p);
    map_path_free(&p);

    map_id o1 = sel_test_add_obj(
            lvl->active_layer, 3.0, 10.0, "Crate 1", "fs:default/objects/props/crate.png");
    map_id o2 = sel_test_add_obj(
            lvl->active_layer, 5.0, 10.0, "Crate 2", "fs:default/objects/props/crate.png");
    map_id tid = sel_test_add_text(lvl->active_layer, 4.0, 11.5, "Guard Post");

    const map_id grp_members[2] = { o1, o2 };
    session_select_set(grp_members, 2);
    map_id gid = session_group_selection(str_lit("Crates"), map_id_nil);
    require(expect_ne(gid, map_id_nil));
    engine_step();

    // 1. Text-input focus guard: Ctrl+C/X/V/D while ui_input is focused must NOT mutate map.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.search", ev_mods_nil);
    tools_test_type_str("Crate");
    expect(ui_focus_is_text_input());
    editor_test_press_key('c', ev_mods_ctrl);
    expect(!session_clipboard_has_data());
    editor_test_press_key('d', ev_mods_ctrl);
    expect_eq(lvl->objects.len, 2U);
    editor_test_press_key('x', ev_mods_ctrl);
    expect_eq(lvl->objects.len, 2U);
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    editor_test_press_key('a', ev_mods_ctrl);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.search", ev_mods_nil);
    editor_test_press_key('a', ev_mods_ctrl);
    editor_test_press_key(ev_key_backspace, ev_mods_nil);
    editor_test_press_key(ev_key_escape, ev_mods_nil);

    // 2. Universal Ctrl+C / Ctrl+V at snapped canvas cursor across all 6 entity classes.
    const map_id all_sel[6] = { aid, wid, pid_portal, pid_path, gid, tid };
    session_select_set(all_sel, 6);
    engine_step();
    editor_test_press_key('c', ev_mods_ctrl);
    expect(session_clipboard_has_data());

    ev_inject_mouse(editor_world_to_screen(make_pt(12.0, 10.0)), true);
    engine_step();
    editor_test_press_key('v', ev_mods_ctrl);
    expect_eq(lvl->areas.len, 2U);
    expect_eq(lvl->walls.len, 2U);
    expect_eq(lvl->portals.len, 2U);
    expect_eq(lvl->paths.len, 2U);
    expect_eq(lvl->objects.len, 4U);
    expect_eq(lvl->groups.len, 2U);
    expect_eq(lvl->texts.len, 2U);
    expect_eq(lvl->portals.v[1].host.id, lvl->walls.v[1].id);

    // 3. Ctrl+D duplicates selection; Ctrl+X cuts and Ctrl+V pastes back.
    session_select_set(&tid, 1);
    engine_step();
    editor_test_press_key('d', ev_mods_ctrl);
    expect_eq(lvl->texts.len, 3U);
    map_id dup_tid = lvl->texts.v[2].id;
    expect_near(lvl->texts.v[2].pos.x, 4.5, 1e-9);

    session_select_set(&dup_tid, 1);
    engine_step();
    editor_test_press_key('x', ev_mods_ctrl);
    expect_eq(lvl->texts.len, 2U);
    ev_inject_mouse(editor_world_to_screen(make_pt(11.0, 4.0)), true);
    engine_step();
    editor_test_press_key('v', ev_mods_ctrl);
    expect_eq(lvl->texts.len, 3U);

    // 4. Save as Prefab... modal -> writes into isolated temp prefabs_dir, encodes WebP thumb,
    //    rescans assets_db, and stamps via Object (O) tool.
    session_select_set(&gid, 1);
    engine_step();
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_inspector", ev_mods_nil);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.group_save_prefab", ev_mods_nil);

    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("prefab_save_modal"))));
    expect(ui_focus_is_text_input());
    editor_test_press_key('a', ev_mods_ctrl);
    tools_test_type_str("Guard Post");

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "prefab_tags", ev_mods_nil);
    tools_test_type_str("tavern, wood");
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "prefab_save_ok", ev_mods_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("prefab_save_modal"))));

    char saved_path[PATH_MAX] = {0};
    test_join_path(saved_path, sizeof(saved_path), prefabs, "guard_post.prefab");
    require(expect(file_exists(make_str_cstr(saved_path))));

    locus_cleanup(strbuf_free) struct strbuf prefab_src = {0};
    require(file_read_all(make_str_cstr(saved_path), 1U << 20, &prefab_src));
    locus_cleanup(arr_cleanup) u8_arr webp = {0};
    expect(io_prefab_read_thumb_mem(str_lit("guard_post"), strbuf_str(&prefab_src), &webp));
    expect_gt(webp.len, 0U);

    asset_id pid_prefab = assets_uri_id(str_lit("prefab:guard_post"));
    struct assets_info pinfo = {0};
    require(expect(assets_db_info(db, pid_prefab, &pinfo)));
    expect_eq(pinfo.kind, asset_kind_prefab);
    expect(str_eq(pinfo.name, str_lit("Guard Post")));
    expect(assets_db_has_tag(db, pid_prefab, str_lit("tavern")));
    expect(assets_db_has_tag(db, pid_prefab, str_lit("wood")));

    chrome_workspace_set_tool(session_tool_object, true);
    session_set_selected_asset(pid_prefab);
    engine_step();
    size_t grps_before = lvl->groups.len;
    size_t objs_before = lvl->objects.len;
    tools_test_click_pos(editor_world_to_screen(make_pt(10.0, 8.0)), ev_mods_nil, 1);
    expect_eq(lvl->groups.len, grps_before + 1U);
    expect_eq(lvl->objects.len, objs_before + 2U);

    // 5. Slug collision appends _2 without overwriting existing guard_post.prefab.
    chrome_workspace_set_tool(session_tool_select, true);
    session_select_set(&gid, 1);
    engine_step();
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_inspector", ev_mods_nil);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.group_save_prefab", ev_mods_nil);
    editor_test_press_key('a', ev_mods_ctrl);
    tools_test_type_str("Guard Post!");
    editor_test_press_key(ev_key_return, ev_mods_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("prefab_save_modal"))));

    char saved_path_2[PATH_MAX] = {0};
    test_join_path(saved_path_2, sizeof(saved_path_2), prefabs, "guard_post_2.prefab");
    require(expect(file_exists(make_str_cstr(saved_path))));
    require(expect(file_exists(make_str_cstr(saved_path_2))));
    expect(assets_db_info(db, pid_prefab, &pinfo));
    expect(str_eq(pinfo.name, str_lit("Guard Post")));
    asset_id pid_prefab_2 = assets_uri_id(str_lit("prefab:guard_post_2"));
    expect(assets_db_info(db, pid_prefab_2, &pinfo));
    expect(str_eq(pinfo.name, str_lit("Guard Post!")));

    // 6. Select -> Items: async thumbnail arrival (tex_gen bump + engine_step())
    //    and post-drag edit_gen catch-up on mouse release / drag cancel.
    char mug_png[PATH_MAX] = {0};
    test_join_path(mug_png, sizeof(mug_png), dir_obj, "mug.png");
    obj_test_write_png_color(mug_png, 128, 128, make_rgba(80, 140, 200, 255));
    require(assets_db_scan_sync(db));
    require(assets_db_thumb_cache_clear(db));

    chrome_workspace_set_tool(session_tool_select, false);
    chrome_show(chrome_view_tool);
    session_select_clear();
    engine_step();
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_objects", ev_mods_nil);
    engine_step();

    struct ui_panel *tp = ui_focus_panel();
    if (!tp) {
        tools_test_click_elem(test_loc_here(), chrome_view_tool, "panel", ev_mods_nil);
        tp = ui_focus_panel();
    }
    require_not_null(tp);
    struct ui_tree *tree = (struct ui_tree *) ui_layout_find_id(
            &tp->layout, str_lit("select.select_tree"));
    require_not_null(tree);

    uint64_t tgen0 = assets_db_tex_gen(db);
    map_id mug_id = sel_test_add_obj(
            lvl->active_layer, 9.0, 10.0, "Mug", "fs:default/objects/props/mug.png");
    require(expect_ne(mug_id, map_id_nil));
    engine_step();

    ui_tree_node n_mug = ui_tree_node_nil;
    for (int step = 0; step < 200; ++step) {
        n_mug = ui_tree_user(tree, mug_id);
        if (n_mug != ui_tree_node_nil && ui_tree_at(tree, n_mug)->thumb.tex != 0U)
            break;
        engine_step();
        sys_sleep_until(sys_now() + 2U * sys_msec);
    }
    require(expect_ne(n_mug, ui_tree_node_nil));
    expect_ne(ui_tree_at(tree, n_mug)->thumb.tex, 0U);
    expect_gt(assets_db_tex_gen(db), tgen0);

    struct map_wall wd = map_wall_default();
    strbuf_set_cstr(&wd.name, "Drag Wall");
    map_curve_push(&wd.curve, make_pt(2.0, 13.0));
    map_curve_push(&wd.curve, make_pt(4.0, 13.0));
    map_curve_push(&wd.curve, make_pt(6.0, 13.0));
    map_id w_drag_id = session_add_wall(lvl->active_layer, &wd);
    map_wall_free(&wd);
    require(expect_ne(w_drag_id, map_id_nil));

    session_set_cam_center(make_pt(6.0, 10.0));
    engine_step();
    tools_test_dblclick_pos(editor_world_to_screen(make_pt(4.0, 13.0)), ev_mods_nil);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_objects", ev_mods_nil);
    engine_step();
    ui_tree_node n_wd = ui_tree_user(tree, w_drag_id);
    require(expect_ne(n_wd, ui_tree_node_nil));
    expect_eq(ui_tree_at(tree, n_wd)->badge.id, icon_nil);

    struct pos v2_pos = editor_world_to_screen(make_pt(6.0, 13.0));
    struct pos fold_pos = editor_world_to_screen(make_pt(2.5, 13.0));
    ev_inject_mouse(v2_pos, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(fold_pos, true);
    engine_step();
    n_wd = ui_tree_user(tree, w_drag_id);
    require(expect_ne(n_wd, ui_tree_node_nil));
    expect_eq(ui_tree_at(tree, n_wd)->badge.id, icon_nil);

    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    n_wd = ui_tree_user(tree, w_drag_id);
    require(expect_ne(n_wd, ui_tree_node_nil));
    expect_eq(ui_tree_at(tree, n_wd)->badge.id, icon_warn);

    session_undo();
    engine_step();
    n_wd = ui_tree_user(tree, w_drag_id);
    require(expect_ne(n_wd, ui_tree_node_nil));
    expect_eq(ui_tree_at(tree, n_wd)->badge.id, icon_nil);

    tools_test_dblclick_pos(editor_world_to_screen(make_pt(4.0, 13.0)), ev_mods_nil);
    require(expect_eq(editor_curve_edit_entity(), w_drag_id));
    ev_inject_mouse(v2_pos, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(fold_pos, true);
    engine_step();
    n_wd = ui_tree_user(tree, w_drag_id);
    require(expect_ne(n_wd, ui_tree_node_nil));
    expect_eq(ui_tree_at(tree, n_wd)->badge.id, icon_nil);

    editor_test_press_key(ev_key_escape, ev_mods_nil);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    n_wd = ui_tree_user(tree, w_drag_id);
    require(expect_ne(n_wd, ui_tree_node_nil));
    expect_eq(ui_tree_at(tree, n_wd)->badge.id, icon_warn);

    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
}


// -----------------------------------------------------------------------------
// 4. Items Tree Drag-and-Drop (Intra-Layer Z-Order & Cross-Layer)
// -----------------------------------------------------------------------------

static size_t sel_test_tree_vis_row(const struct ui_tree *tree, uint64_t user)
{
    size_t row = 0;
    for (ui_tree_node it = 0; it != ui_tree_node_nil; ) {
        if (tree->nodes.v[it].user == user) return row;
        const struct ui_tree_node *n = &tree->nodes.v[it];
        it++;
        if (!n->open) {
            while (it < tree->nodes.len && tree->nodes.v[it].depth > n->depth) it++;
        }
        if (it >= tree->nodes.len) break;
        row++;
    }
    return SIZE_MAX;
}

static void sel_test_tree_drag(
        struct rect tree_r, size_t src_row, size_t dst_row, unit dst_y_off)
{
    struct rect vp = ui_rect_inset(tree_r, ui_st.tree.pad);
    unit row_h = ui_st.tree.row.h;
    struct pos p_src = make_pos(vp.x + vp.w / 2, vp.y + (unit) src_row * row_h + row_h / 2);
    struct pos p_dst = make_pos(vp.x + vp.w / 2, vp.y + (unit) dst_row * row_h + dst_y_off);

    ev_inject_mouse(p_src, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(p_dst, true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
}

static void t_editor_select_tree_drag_drop(void)
{
    tools_test_full_begin();
    chrome_workspace_set_tool(session_tool_select, true);
    engine_step();

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    map_id lyr_a = lvl->active_layer;
    map_id lyr_b = editor_test_add_layer(lvl->id, "Upper Items", lvl->layers.len);
    require(expect_ne(lyr_b, map_id_nil));
    expect(session_set_active_layer(lyr_a));

    map_id a0 = sel_test_add_obj(lyr_a, 2.0, 2.0, "Alpha", nullptr);
    map_id a1 = sel_test_add_obj(lyr_a, 4.0, 2.0, "Beta", nullptr);
    map_id a2 = sel_test_add_obj(lyr_a, 6.0, 2.0, "Gamma", nullptr);
    map_id b0 = sel_test_add_obj(lyr_b, 8.0, 2.0, "Delta", nullptr);
    require(a0 && a1 && a2 && b0);
    engine_step();

    struct ui_panel *tp = ui_focus_panel();
    if (!tp) {
        tools_test_click_elem(test_loc_here(), chrome_view_tool, "panel", ev_mods_nil);
        tp = ui_focus_panel();
    }
    require_not_null(tp);
    struct ui_tree *tree = (struct ui_tree *) ui_layout_find_id(
            &tp->layout, str_lit("select.select_tree"));
    require_not_null(tree);

    const struct map_layer *la = map_layer_c(m, lyr_a, nullptr);
    const struct map_layer *lb = map_layer_c(m, lyr_b, nullptr);
    require(la && lb);
    require(la->items.len == 3U && la->items.v[0] == a0 && la->items.v[1] == a1 && la->items.v[2] == a2);

    // Tree lists items top-to-bottom: a2 above a1 above a0.
    size_t r_a0 = sel_test_tree_vis_row(tree, a0);
    size_t r_a1 = sel_test_tree_vis_row(tree, a1);
    size_t r_a2 = sel_test_tree_vis_row(tree, a2);
    require(r_a2 < r_a1 && r_a1 < r_a0);

    struct rect tr_r = chrome_elem_rect(chrome_view_tool, str_lit("select.select_tree"));
    unit row_h = tree->row_h;

    // 1. Same-layer drag a0 (bottom) before a2 (top) -> [a1, a2, a0], 1-step undo.
    size_t h0 = hist_count(session_hist());
    sel_test_tree_drag(tr_r, r_a0, r_a2, 2);
    expect_eq(hist_count(session_hist()), h0 + 1U);
    expect_eq(la->items.v[0], a1);
    expect_eq(la->items.v[1], a2);
    expect_eq(la->items.v[2], a0);

    session_undo();
    engine_step();
    expect_eq(la->items.v[0], a0);
    expect_eq(la->items.v[1], a1);
    expect_eq(la->items.v[2], a2);

    // 2. Same-layer drag a2 (top) after a1 -> [a0, a2, a1].
    sel_test_tree_drag(tr_r, sel_test_tree_vis_row(tree, a2), sel_test_tree_vis_row(tree, a1), row_h - 2);
    expect_eq(la->items.v[0], a0);
    expect_eq(la->items.v[1], a2);
    expect_eq(la->items.v[2], a1);

    // 3. Cross-layer drag a2 onto lyr_b row -> moves a2 to top of lyr_b, 1-step undo.
    size_t h2 = hist_count(session_hist());
    sel_test_tree_drag(tr_r, sel_test_tree_vis_row(tree, a2), sel_test_tree_vis_row(tree, lyr_b), row_h / 2);
    expect_eq(hist_count(session_hist()), h2 + 1U);
    expect_eq(map_entity_layer_id(m, a2), lyr_b);
    expect_eq(lb->items.len, 2U);
    expect_eq(lb->items.v[0], b0);
    expect_eq(lb->items.v[1], a2);

    session_undo();
    engine_step();
    expect_eq(map_entity_layer_id(m, a2), lyr_a);
    expect_eq(lb->items.len, 1U);

    // 4. Cross-layer drag b0 before a1 on lyr_a -> moves to exact Z-order slot above a1 in 1 undo step!
    size_t h3 = hist_count(session_hist());
    sel_test_tree_drag(tr_r, sel_test_tree_vis_row(tree, b0), sel_test_tree_vis_row(tree, a1), 2);
    expect_eq(hist_count(session_hist()), h3 + 1U);
    expect_eq(map_entity_layer_id(m, b0), lyr_a);
    expect_eq(lb->items.len, 0U);
    require(expect_eq(la->items.len, 4U));
    expect_eq(la->items.v[0], a0);
    expect_eq(la->items.v[1], a2);
    expect_eq(la->items.v[2], a1);
    expect_eq(la->items.v[3], b0);

    session_undo();
    engine_step();
    expect_eq(map_entity_layer_id(m, b0), lyr_b);
    expect_eq(lb->items.len, 1U);
    expect_eq(la->items.len, 3U);

    // 5. Multi-select drag [a1, a0] (selected in reverse Z-order) after b0 -> preserves [a0, a1] bottom-to-top!
    const map_id msel[2] = { a1, a0 };
    session_select_set(msel, 2);
    engine_step();
    sel_test_tree_drag(tr_r, sel_test_tree_vis_row(tree, a0), sel_test_tree_vis_row(tree, b0), row_h - 2);
    expect_eq(map_entity_layer_id(m, a0), lyr_b);
    expect_eq(map_entity_layer_id(m, a1), lyr_b);
    require(expect_eq(lb->items.len, 3U));
    expect_eq(lb->items.v[0], a0);
    expect_eq(lb->items.v[1], a1);
    expect_eq(lb->items.v[2], b0);

    // 6. Drag onto a locked target layer logs a warning and leaves items untouched.
    expect(session_set_layer_locked(lyr_a, true));
    engine_step();
    test_stderr_clear();
    sel_test_tree_drag(tr_r, sel_test_tree_vis_row(tree, b0), sel_test_tree_vis_row(tree, lyr_a), row_h / 2);
    expect_eq(map_entity_layer_id(m, b0), lyr_b);
    expect_gt(test_stderr_read(nullptr, 0), 0U);

    // 7. Dragging a locked selected row must not move other selected unlocked items.
    const map_id locked_sel[2] = { a2, b0 };
    session_select_set(locked_sel, 2);
    engine_step();
    size_t r_locked_a2 = sel_test_tree_vis_row(tree, a2);
    size_t r_dst_a0 = sel_test_tree_vis_row(tree, a0);
    require(expect_ne(r_locked_a2, SIZE_MAX));
    require(expect_ne(r_dst_a0, SIZE_MAX));
    sel_test_tree_drag(tr_r, r_locked_a2, r_dst_a0, 2);
    expect_eq(map_entity_layer_id(m, a2), lyr_a);
    expect_eq(map_entity_layer_id(m, b0), lyr_b);
    require(expect_eq(lb->items.len, 3U));
    expect_eq(lb->items.v[0], a0);
    expect_eq(lb->items.v[1], a1);
    expect_eq(lb->items.v[2], b0);
    expect(session_set_layer_locked(lyr_a, false));

    // 8. Dragging a non-movable selected row (light) must not move other selected unlocked items.
    struct map_light pt_light = map_light_default(map_light_point);
    pt_light.pos = make_pt(5.0, 5.0);
    map_id lid = session_add_light(lvl->id, &pt_light);
    map_light_free(&pt_light);
    require(expect_ne(lid, map_id_nil));
    const map_id light_sel[2] = { lid, b0 };
    session_select_set(light_sel, 2);
    engine_step();
    size_t r_lid = sel_test_tree_vis_row(tree, lid);
    size_t r_lyr_a = sel_test_tree_vis_row(tree, lyr_a);
    require(expect_ne(r_lid, SIZE_MAX));
    require(expect_ne(r_lyr_a, SIZE_MAX));
    sel_test_tree_drag(tr_r, r_lid, r_lyr_a, row_h / 2);
    expect_eq(map_entity_layer_id(m, b0), lyr_b);
    require(expect_eq(la->items.len, 1U));
    expect_eq(la->items.v[0], a2);
    require(expect_eq(lb->items.len, 3U));
    expect_eq(lb->items.v[0], a0);
    expect_eq(lb->items.v[1], a1);
    expect_eq(lb->items.v[2], b0);

    editor_test_end();
}


// -----------------------------------------------------------------------------
// 5. Tab-cycling smoke test across all editor tool drawers & prefab modal
// -----------------------------------------------------------------------------

static void editor_focus_panel_title(struct test_loc loc, enum chrome_view view)
{
    test_scope_push(loc, "focus_panel=%s", chrome_view_str(view));
    struct rect pr = chrome_elem_rect(view, str_lit("panel"));
    require(expect_gt(pr.w, 0));
    require(expect_gt(pr.h, 0));
    ev_inject_mouse(make_pos(pr.x + 16, pr.y + 12), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    require_not_null(ui_focus_panel());
    test_scope_pop();
}

static void editor_check_tab_cycle(
        struct test_loc loc, const char *label, size_t min_expected, size_t *opt_out_count)
{
    test_scope_push(loc, "tab_cycle=%s", label);
    struct ui_panel *fp = ui_focus_panel();
    require_not_null(fp);
    expect(fp->visible);

    if (!ui_focus_element())
        editor_test_press_key(ev_key_tab, ev_mods_nil);

    struct ui_widget *first = ui_focus_element();
    require_not_null(first);
    expect_eq(ui_focus_panel(), fp);
    expect(ui_widget_valid(first));
    expect(ui_widget_active(first));
    expect(!first->disabled);
    expect(first->tabbable);
    expect_eq(first->panel, fp);

    locus_cleanup(arr_cleanup) arr(struct ui_widget *) fwd = {0};
    arr_push(&fwd, first);

    constexpr size_t cap = 128;
    bool wrapped = false;
    for (size_t step = 0; step < cap; ++step) {
        editor_test_press_key(ev_key_tab, ev_mods_nil);
        struct ui_widget *cur = ui_focus_element();
        require_not_null(cur);
        expect_eq(ui_focus_panel(), fp);
        expect(ui_widget_valid(cur));
        expect(ui_widget_active(cur));
        expect(!cur->disabled);
        expect(cur->tabbable);
        expect_eq(cur->panel, fp);

        if (cur == first) {
            wrapped = true;
            break;
        }
        for (size_t i = 0; i < fwd.len; ++i)
            expect_ne(cur, fwd.v[i]);
        arr_push(&fwd, cur);
    }
    require(expect(wrapped));
    expect_ge(fwd.len, min_expected);

    // Reverse Shift+Tab must walk the exact same ring backwards and land on first.
    for (size_t k = 0; k < fwd.len; ++k) {
        editor_test_press_key(ev_key_tab, ev_mods_shift);
        expect_eq(ui_focus_panel(), fp);
        expect_eq(ui_focus_element(), fwd.v[fwd.len - 1U - k]);
    }

    if (opt_out_count) *opt_out_count = fwd.len;
    test_scope_pop();
}

static void t_editor_tab_cycle_smoke(void)
{
    tools_test_full_begin();
    chrome_workspace_set_tool(session_tool_select, true);
    engine_step();

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);
    map_id lyr = lvl->active_layer;

    // Select (Items tab): expanded Filters (default) vs collapsed Filters.
    editor_focus_panel_title(test_loc_here(), chrome_view_tool);
    size_t n_sel_expanded = 0, n_sel_collapsed = 0;
    editor_check_tab_cycle(test_loc_here(), "select.items.expanded", 10, &n_sel_expanded);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.filter_sec", ev_mods_nil);
    editor_focus_panel_title(test_loc_here(), chrome_view_tool);
    editor_check_tab_cycle(test_loc_here(), "select.items.collapsed", 4, &n_sel_collapsed);
    expect_lt(n_sel_collapsed, n_sel_expanded);

    // Select (Inspector tab): Object, Text, Group + Save as Prefab modal.
    map_id oid = sel_test_add_obj(lyr, 4.0, 4.0, "Chair", nullptr);
    map_id tid = sel_test_add_text(lyr, 6.0, 4.0, "Note");
    require(expect_ne(oid, map_id_nil));
    require(expect_ne(tid, map_id_nil));

    session_select_set(&oid, 1);
    engine_step();
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_inspector", ev_mods_nil);
    editor_focus_panel_title(test_loc_here(), chrome_view_tool);
    editor_check_tab_cycle(test_loc_here(), "select.inspector.object", 8, nullptr);

    session_select_set(&tid, 1);
    engine_step();
    editor_focus_panel_title(test_loc_here(), chrome_view_tool);
    editor_check_tab_cycle(test_loc_here(), "select.inspector.text", 10, nullptr);

    const map_id gmembers[2] = { oid, tid };
    session_select_set(gmembers, 2);
    map_id gid = session_group_selection(str_lit("Desk Set"), map_id_nil);
    require(expect_ne(gid, map_id_nil));
    session_select_set(&gid, 1);
    engine_step();
    editor_focus_panel_title(test_loc_here(), chrome_view_tool);
    editor_check_tab_cycle(test_loc_here(), "select.inspector.group", 6, nullptr);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.group_save_prefab", ev_mods_nil);
    require(expect(ui_overlay_has_modal()));
    editor_check_tab_cycle(test_loc_here(), "prefab_save_modal", 4, nullptr);
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    require(expect(!ui_overlay_has_modal()));
    session_select_clear();

    // Creation tools: Area, Path, Wall, Portal.
    static const struct { enum session_tool tool; const char *name; size_t min_n; } tools[] = {
        { session_tool_area,   "area",   6 },
        { session_tool_path,   "path",   6 },
        { session_tool_wall,   "wall",   6 },
        { session_tool_portal, "portal", 6 },
    };
    for (size_t i = 0; i < array_len(tools); ++i) {
        chrome_workspace_set_tool(tools[i].tool, true);
        engine_step();
        editor_focus_panel_title(test_loc_here(), chrome_view_tool);
        editor_check_tab_cycle(test_loc_here(), tools[i].name, tools[i].min_n, nullptr);
    }

    // Object tool: Single mode vs Variation mode.
    chrome_workspace_set_tool(session_tool_object, true);
    engine_step();
    editor_focus_panel_title(test_loc_here(), chrome_view_tool);
    editor_check_tab_cycle(test_loc_here(), "object.single", 5, nullptr);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "object.mode_variation", ev_mods_nil);
    editor_focus_panel_title(test_loc_here(), chrome_view_tool);
    editor_check_tab_cycle(test_loc_here(), "object.variation", 8, nullptr);

    // Text tool: default vs Box expanded.
    chrome_workspace_set_tool(session_tool_text, true);
    engine_step();
    editor_focus_panel_title(test_loc_here(), chrome_view_tool);
    size_t n_text_base = 0, n_text_box = 0;
    editor_check_tab_cycle(test_loc_here(), "text.base", 8, &n_text_base);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "text.text_box", ev_mods_nil);
    editor_focus_panel_title(test_loc_here(), chrome_view_tool);
    editor_check_tab_cycle(test_loc_here(), "text.box", 12, &n_text_box);
    expect_gt(n_text_box, n_text_base);

    editor_test_end();
}

static void t_editor_select_portal_hosts_start_open(void)
{
    editor_test_begin();
    chrome_workspace_set_tool(session_tool_brush, true);
    engine_step();

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    // 1. Standalone wall hosting a portal.
    struct map_wall w = map_wall_default();
    map_curve_push(&w.curve, make_pt(2.0, 2.0));
    map_curve_push(&w.curve, make_pt(6.0, 2.0));
    map_id wid = session_add_wall(lvl->active_layer, &w);
    map_wall_free(&w);
    require(expect_ne(wid, map_id_nil));

    struct map_portal pw = map_portal_default();
    pw.host.id = wid;
    pw.host.seg = (struct map_seg_pos) { .ix = 0, .t = 0.5 };
    map_id pid_w = session_add_portal(lvl->active_layer, &pw);
    map_portal_free(&pw);
    require(expect_ne(pid_w, map_id_nil));

    // 2. Area with wall op hosting a portal.
    struct map_area area = map_area_default();
    struct map_curve rc = { .closed = true };
    map_curve_push(&rc, make_pt(2.0, 5.0));
    map_curve_push(&rc, make_pt(6.0, 5.0));
    map_curve_push(&rc, make_pt(6.0, 8.0));
    map_curve_push(&rc, make_pt(2.0, 8.0));
    uint32_t ring_id = map_area_add_ring(&area, &rc);
    map_curve_free(&rc);
    require(expect_ne(ring_id, map_area_ring_nil));
    map_id aid = session_add_area(lvl->id, &area);
    map_area_free(&area);
    require(expect_ne(aid, map_id_nil));

    struct map_area_op wop = map_area_op_default(map_area_op_wall);
    map_id op_id = session_add_area_op(aid, lvl->active_layer, &wop);
    map_area_op_free(&wop);
    require(expect_ne(op_id, map_id_nil));

    struct map_portal pop = map_portal_default();
    pop.host.id = op_id;
    pop.host.ring = ring_id;
    pop.host.seg = (struct map_seg_pos) { .ix = 0, .t = 0.5 };
    map_id pid_op = session_add_portal(lvl->active_layer, &pop);
    map_portal_free(&pop);
    require(expect_ne(pid_op, map_id_nil));

    // First open of Select -> Items must start with both portal-hosting nodes expanded.
    session_select_clear();
    chrome_workspace_set_tool(session_tool_select, true);
    engine_step();

    editor_focus_panel_title(test_loc_here(), chrome_view_tool);
    struct ui_panel *tp = ui_focus_panel();
    require_not_null(tp);
    struct ui_tree *tree = (struct ui_tree *) ui_layout_find_id(
            &tp->layout, str_lit("select.select_tree"));
    require_not_null(tree);

    ui_tree_node n_wall = ui_tree_user(tree, wid);
    ui_tree_node n_pw = ui_tree_user(tree, pid_w);
    ui_tree_node n_op = ui_tree_user(tree, op_id);
    ui_tree_node n_pop = ui_tree_user(tree, pid_op);
    require(expect_ne(n_wall, ui_tree_node_nil));
    require(expect_ne(n_pw, ui_tree_node_nil));
    require(expect_ne(n_op, ui_tree_node_nil));
    require(expect_ne(n_pop, ui_tree_node_nil));

    expect(!ui_tree_at(tree, n_wall)->leaf);
    expect(ui_tree_at(tree, n_wall)->open);
    expect_eq(ui_tree_at(tree, n_pw)->parent, n_wall);

    expect(!ui_tree_at(tree, n_op)->leaf);
    expect(ui_tree_at(tree, n_op)->open);
    expect_eq(ui_tree_at(tree, n_pop)->parent, n_op);

    editor_test_end();
}
