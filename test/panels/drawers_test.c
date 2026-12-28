/* drawers_test.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void drawers_click_pos(struct pos p)
{
    ev_inject_mouse(p, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
}

static void drawers_drag_pos(struct pos a, struct pos b)
{
    ev_inject_mouse(a, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(b, true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
}

static void drawers_type_str(const char *s)
{
    for (const unsigned char *p = (const unsigned char *) s; *p; ++p)
        ev_inject_text((uint32_t) *p);
    engine_step();
}

static void drawers_replace_input(enum chrome_view view, const char *elem, const char *text)
{
    panels_test_click_elem(test_loc_here(), view, elem);
    panels_test_press_key('a', ev_mods_ctrl);
    drawers_type_str(text);
}

static void drawers_pick_dropdown(
        struct test_loc loc, enum chrome_view view, const char *elem, size_t item_ix)
{
    test_scope_push(loc, "dd=%s.%s[%zu]", chrome_view_str(view), elem, item_ix);
    panels_test_click_elem(loc, view, elem);
    struct rect mr = chrome_elem_rect(view, str_lit("menu"));
    require(expect_gt(mr.w, 0));
    unit y = mr.y + ui_st.menu.pad.h + (unit) item_ix * ui_st.menu.row.h + ui_st.menu.row.h / 2;
    ev_inject_mouse(make_pos(mr.x + mr.w / 2, y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    test_scope_pop();
}

static struct ui_widget *drawers_widget(enum chrome_view view, const char *id)
{
    panels_test_click_elem(test_loc_here(), view, "panel");
    struct ui_panel *p = ui_focus_panel();
    if (!p) return nullptr;
    return ui_layout_find_id(&p->layout, make_str_cstr(id));
}


// -----------------------------------------------------------------------------
// Map (M) drawer
// -----------------------------------------------------------------------------

static void t_drawers_map_grid_and_resize(void)
{
    panels_test_begin();
    engine_step();

    panels_test_press_key('m', ev_mods_nil);
    engine_step();
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_map);
    expect_null(ui_focus_panel());

    struct map *m = session_map();
    require_not_null(m);
    struct rect map_pr = chrome_elem_rect(chrome_view_map, str_lit("panel"));
    require(expect_gt(map_pr.w, 0));
    ev_inject_mouse(make_pos(map_pr.x + 16, map_pr.y + 12), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    struct ui_panel *mp = ui_focus_panel();
    require_not_null(mp);

    // Rename map on Return.
    drawers_replace_input(chrome_view_map, "map_name", "Sunken Crypt");
    panels_test_press_key(ev_key_return, ev_mods_nil);
    expect_str_eq(strbuf_cstr(&m->name), "Sunken Crypt");

    // Toggle Embed assets (portable) checkbox and verify sync with session_is_portable().
    struct ui_checkbox *chk_port = (struct ui_checkbox *) ui_layout_find_id(
            &mp->layout, str_lit("map_portable"));
    require_not_null(chk_port);
    expect(!session_is_portable());
    expect(!ui_checkbox_checked(chk_port));
    panels_test_click_elem(test_loc_here(), chrome_view_map, "map_portable");
    expect(session_is_portable());
    expect(ui_checkbox_checked(chk_port));
    session_set_portable(false);
    engine_step();
    expect(!ui_checkbox_checked(chk_port));

    // Grid & Scale sits above Expand / Crop; Expand / Crop starts collapsed until toggled.
    struct rect sec_grid_r = chrome_elem_rect(chrome_view_map, str_lit("map_sec_grid"));
    struct rect sec_resize_r = chrome_elem_rect(chrome_view_map, str_lit("map_sec_resize"));
    require(!rect_is_nil(sec_grid_r) && !rect_is_nil(sec_resize_r));
    expect_lt(sec_grid_r.y, sec_resize_r.y);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_map, str_lit("map_d_left"))));
    panels_test_click_elem(test_loc_here(), chrome_view_map, "map_sec_resize");
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_map, str_lit("map_d_left"))));

    // Invalid crop disables Apply and sets error preview; Reset restores deltas to 0.
    uint32_t w0 = m->grid.w, h0 = m->grid.h;
    drawers_replace_input(chrome_view_map, "map_d_left", "-100");
    struct ui_button *btn_apply = (struct ui_button *) ui_layout_find_id(&mp->layout, str_lit("map_resize_apply"));
    struct ui_label *lbl_prev = (struct ui_label *) ui_layout_find_id(&mp->layout, str_lit("map_resize_preview"));
    require_not_null(btn_apply);
    require_not_null(lbl_prev);
    expect(btn_apply->w.disabled);
    expect_eq(lbl_prev->s, &ui_st.label.error);
    panels_test_click_elem(test_loc_here(), chrome_view_map, "map_resize_apply");
    expect_eq(m->grid.w, w0);

    panels_test_click_elem(test_loc_here(), chrome_view_map, "map_resize_reset");
    expect_eq(lbl_prev->s, &ui_st.label.mono_sm);

    // Valid 4-edge expand updates dimensions and resets deltas to 0.
    drawers_replace_input(chrome_view_map, "map_d_left", "2");
    drawers_replace_input(chrome_view_map, "map_d_top", "1");
    drawers_replace_input(chrome_view_map, "map_d_right", "3");
    drawers_replace_input(chrome_view_map, "map_d_bottom", "4");
    expect(!btn_apply->w.disabled);
    panels_test_click_elem(test_loc_here(), chrome_view_map, "map_resize_apply");
    expect_eq(m->grid.w, w0 + 5U);
    expect_eq(m->grid.h, h0 + 5U);
    expect(btn_apply->w.disabled);
    expect(map_validate(m));
    struct ui_label *lbl_sum = (struct ui_label *) ui_layout_find_id(&mp->layout, str_lit("map_summary"));
    require_not_null(lbl_sum);
    char exp_sum[32] = {0};
    snprintf(exp_sum, sizeof(exp_sum), "%u\xc3\x97%u cells", w0 + 5U, h0 + 5U);
    expect_not_null(strstr(ui_str_str(&lbl_sum->str).str, exp_sum));
    panels_test_check_state(test_loc_here());

    // Switch Square -> Hex (Pointy): map_snap_div hides and map_hex_* show.
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_map, str_lit("map_snap_div"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_map, str_lit("map_hex_center"))));

    drawers_pick_dropdown(test_loc_here(), chrome_view_map, "map_grid_kind", 1);
    expect_eq(m->grid.kind, map_grid_hex_pointy);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_map, str_lit("map_snap_div"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_map, str_lit("map_hex_center"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_map, str_lit("map_hex_vertex"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_map, str_lit("map_hex_edge"))));

    panels_test_click_elem(test_loc_here(), chrome_view_map, "map_hex_vertex");
    expect(!(m->grid.snap.hex & map_hex_snap_vertex));

    // Switch back to Square and set snap division 1/2.
    drawers_pick_dropdown(test_loc_here(), chrome_view_map, "map_grid_kind", 0);
    expect_eq(m->grid.kind, map_grid_square);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_map, str_lit("map_snap_div"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_map, str_lit("map_hex_center"))));
    drawers_pick_dropdown(test_loc_here(), chrome_view_map, "map_snap_div", 1);
    expect_eq(m->grid.snap.div, map_snap_half);

    // PPI chip & input, unit, cell scale, cell size 0.5", line style, Show Grid, color popover.
    panels_test_click_elem(test_loc_here(), chrome_view_map, "map_ppi_150");
    expect_eq(m->grid.ppi, 150U);

    drawers_pick_dropdown(test_loc_here(), chrome_view_map, "map_unit", 1); // m
    expect_eq(m->grid.unit, map_unit_m);
    expect_near(m->grid.cell.scale, 1.524, 1e-6);

    drawers_replace_input(chrome_view_map, "map_cell_scale", "2.5");
    panels_test_press_key(ev_key_return, ev_mods_nil);
    expect_near(m->grid.cell.scale, 2.5, 1e-6);

    panels_test_click_elem(test_loc_here(), chrome_view_map, "map_cell_in_half");
    expect_near(m->grid.cell.in, 0.5, 1e-6);

    drawers_pick_dropdown(test_loc_here(), chrome_view_map, "map_line_style", 1); // Dashed
    expect_eq(m->grid.line, map_grid_line_dashed);

    panels_test_click_elem(test_loc_here(), chrome_view_map, "map_grid_visible");
    expect(!m->grid.visible);

    panels_test_click_elem(test_loc_here(), chrome_view_map, "map_grid_color.swatch");
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_map, str_lit("map_grid_color.popover"))));
    panels_test_press_key(ev_key_escape, ev_mods_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_map, str_lit("map_grid_color.popover"))));

    // Ctrl+Z / Ctrl+Y syncs widgets cleanly.
    panels_test_press_key('z', ev_mods_ctrl);
    engine_step();
    expect(m->grid.visible);
    struct ui_checkbox *cb_vis = (struct ui_checkbox *) ui_layout_find_id(&mp->layout, str_lit("map_grid_visible"));
    require_not_null(cb_vis);
    expect(ui_checkbox_checked(cb_vis));

    panels_test_press_key('y', ev_mods_ctrl);
    engine_step();
    expect(!m->grid.visible);
    expect(!ui_checkbox_checked(cb_vis));

    panels_test_end();
}


// -----------------------------------------------------------------------------
// Scene (Y) drawer
// -----------------------------------------------------------------------------

static void t_drawers_scene_levels_and_layers(void)
{
    panels_test_begin();
    locus_cleanup(assets_test_fixture_close) struct assets_test_fixture f = {0};
    assets_test_fixture_build(&f);
    assets_test_inject_fixture(&f, nullptr);
    engine_step();

    panels_test_press_key('y', ev_mods_nil);
    engine_step();
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_scene);
    expect_null(ui_focus_panel());

    struct map *m = session_map();
    require_not_null(m);
    panels_test_click_elem(test_loc_here(), chrome_view_scene, "panel");
    struct ui_panel *sp = ui_focus_panel();
    require_not_null(sp);

    // Levels CRUD: initial 1 level disables del and blur_below.
    struct ui_button *lvl_del = (struct ui_button *) ui_layout_find_id(&sp->layout, str_lit("scene_lvl_del"));
    struct ui_checkbox *blur_cb = (struct ui_checkbox *) ui_layout_find_id(&sp->layout, str_lit("scene_lvl_blur_below"));
    require_not_null(lvl_del);
    require_not_null(blur_cb);
    expect(lvl_del->w.disabled);
    expect(blur_cb->w.disabled);

    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lvl_add");
    expect_eq(m->levels.len, 2U);
    map_id lvl2_id = m->active_level;
    expect(!lvl_del->w.disabled);
    expect(!blur_cb->w.disabled);

    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lvl_blur_below");
    expect(map_level_c(m, lvl2_id)->bg.blur_below);

    drawers_replace_input(chrome_view_scene, "scene_lvl_name", "Upper");
    panels_test_press_key(ev_key_return, ev_mods_nil);
    expect_str_eq(strbuf_cstr(&map_level_c(m, lvl2_id)->name), "Upper");

    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lvl_down");
    expect_eq(m->levels.v[0].id, lvl2_id);
    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lvl_up");
    expect_eq(m->levels.v[1].id, lvl2_id);

    // Drag-and-drop reorders levels directly in scene_levels (both down and up).
    {
        struct ui_list *lvl_list = (struct ui_list *) ui_layout_find_id(
                &sp->layout, str_lit("scene_levels"));
        struct rect lr = chrome_elem_rect(chrome_view_scene, str_lit("scene_levels"));
        require_not_null(lvl_list);
        require(lr.w > 0 && lr.h > 0 && lvl_list->entries.len == 2U);
        map_id lvl1_id = m->levels.v[0].id;
        unit dx = lr.x + lr.w / 2;
        unit y0 = lr.y + lvl_list->s->pad.h - lvl_list->scroll.y.off;

        // Drag row 0 (lvl2, doc_ix 1) below row 1 (lvl1, doc_ix 0).
        drawers_drag_pos(
                make_pos(dx, y0 + lvl_list->row_h / 2),
                make_pos(dx, y0 + 2 * lvl_list->row_h - 2));
        expect_eq(m->levels.v[0].id, lvl2_id);
        expect_eq(m->levels.v[1].id, lvl1_id);

        // Drag row 1 (lvl2, doc_ix 0) back above row 0 (lvl1, doc_ix 1).
        drawers_drag_pos(
                make_pos(dx, y0 + lvl_list->row_h + lvl_list->row_h / 2),
                make_pos(dx, y0 + 2));
        expect_eq(m->levels.v[0].id, lvl1_id);
        expect_eq(m->levels.v[1].id, lvl2_id);

        // Undo reverts level drag reorder cleanly.
        session_undo();
        expect_eq(m->levels.v[0].id, lvl2_id);
        session_undo();
        expect_eq(m->levels.v[1].id, lvl2_id);
    }

    // Pick Floor opens Assets in "level_bg" context and shows scale/tint on pick.
    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lvl_bg_pick");
    expect_eq(session_picking_level_bg(), lvl2_id);
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_assets);
    expect_eq(session_assets_ctx(), session_assets_ctx_level_bg);

    struct ui_tile_grid *agrid = (struct ui_tile_grid *) drawers_widget(chrome_view_assets, "assets_grid");
    require_not_null(agrid);
    require(expect_ge(agrid->count, 1U));
    struct rect tile0 = ui_tile_grid_tile_rect(agrid, 0);
    ev_inject_mouse(make_pos(tile0.x + tile0.w / 2, tile0.y + tile0.h / 2), true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    ev_inject_button_clicks(ev_button_left, ev_state_up, ev_mods_nil, 2);
    engine_step();
    expect_eq(session_picking_level_bg(), map_id_nil);
    expect(!strbuf_empty(&map_level_c(m, lvl2_id)->bg.asset.uri));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_scene, str_lit("scene_lvl_bg_scale"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_scene, str_lit("scene_lvl_bg_tint"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_scene, str_lit("scene_lvl_blur_below"))));
    panels_test_check_state(test_loc_here());

    struct rect bg_sc_r = chrome_elem_rect(chrome_view_scene, str_lit("scene_lvl_bg_scale"));
    ev_inject_mouse(make_pos(bg_sc_r.x + 8, bg_sc_r.y + bg_sc_r.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(make_pos(bg_sc_r.x + bg_sc_r.w - 8, bg_sc_r.y + bg_sc_r.h / 2), true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_gt(map_level_c(m, lvl2_id)->bg.scale, 1.0);

    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lvl_bg_tint.swatch");
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_scene, str_lit("scene_lvl_bg_tint.popover"))));
    panels_test_press_key(ev_key_escape, ev_mods_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_scene, str_lit("scene_lvl_bg_tint.popover"))));

    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lvl_bg_clear");
    expect(strbuf_empty(&map_level_c(m, lvl2_id)->bg.asset.uri));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_scene, str_lit("scene_lvl_blur_below"))));

    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lvl_del");
    expect_eq(m->levels.len, 1U);

    // Outliner tree: layers + Ctrl+F filter.
    struct ui_tree *tree = (struct ui_tree *) ui_layout_find_id(&sp->layout, str_lit("scene_tree"));
    require_not_null(tree);
    require(expect_ge(tree->nodes.len, 2U));

    size_t full_nodes = tree->nodes.len;
    panels_test_click_elem(test_loc_here(), chrome_view_scene, "panel");
    panels_test_press_key('f', ev_mods_ctrl);
    struct ui_input *flt = (struct ui_input *) ui_layout_find_id(&sp->layout, str_lit("scene_filter"));
    require_not_null(flt);
    expect_eq(ui_focus_element(), &flt->w);
    drawers_type_str("walls");
    expect_lt(tree->nodes.len, full_nodes);
    expect_ge(tree->nodes.len, 1U);

    panels_test_press_key('a', ev_mods_ctrl);
    panels_test_press_key(ev_key_backspace, ev_mods_nil);
    expect_eq(tree->nodes.len, full_nodes);

    // Layers CRUD + properties (height infinity toggle, slot, visible/locked/print).
    const struct map_level *lvl = map_active_level_c(m);
    size_t lyr_n0 = lvl->layers.len;
    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lyr_add");
    expect_eq(lvl->layers.len, lyr_n0 + 1U);
    map_id added_lyr = lvl->active_layer;
    size_t add_ix = map_layer_index(lvl, added_lyr);
    require(add_ix > 0 && add_ix < lvl->layers.len);

    drawers_replace_input(chrome_view_scene, "scene_lyr_name", "Secret");
    panels_test_press_key(ev_key_return, ev_mods_nil);
    expect_str_eq(strbuf_cstr(&map_layer_c(m, added_lyr, nullptr)->name), "Secret");

    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lyr_down");
    expect_eq(map_layer_index(lvl, added_lyr), add_ix - 1U);
    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lyr_up");
    expect_eq(map_layer_index(lvl, added_lyr), add_ix);

    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lyr_inf");
    expect(isinf(map_layer_c(m, added_lyr, nullptr)->shadow_h));
    ui_tree_node added_node = ui_tree_user(tree, added_lyr);
    require(added_node != ui_tree_node_nil);
    expect_str_eq(strbuf_cstr(&tree->nodes.v[added_node].meta), "\xe2\x88\x9e");
    struct ui_slider *sl_h = (struct ui_slider *) ui_layout_find_id(&sp->layout, str_lit("scene_lyr_h"));
    require_not_null(sl_h);
    expect(sl_h->w.disabled);
    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lyr_inf");
    expect(!sl_h->w.disabled);
    expect(!isinf(map_layer_c(m, added_lyr, nullptr)->shadow_h));
    added_node = ui_tree_user(tree, added_lyr);
    require(added_node != ui_tree_node_nil);
    expect_eq(tree->nodes.v[added_node].meta.len, 0U);

    drawers_pick_dropdown(test_loc_here(), chrome_view_scene, "scene_lyr_slot", 1); // [1]
    expect_eq(map_layer_c(m, added_lyr, nullptr)->slot, 1U);

    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lyr_vis");
    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lyr_lock");
    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lyr_print");
    const struct map_layer *al = map_layer_c(m, added_lyr, nullptr);
    expect(!al->visible);
    expect(al->locked);
    expect(!al->printable);

    // Clicking the eyeball icon directly in the layers tree toggles visibility
    // without changing the active layer selection.
    struct rect tree_r = chrome_elem_rect(chrome_view_scene, str_lit("scene_tree"));
    require(tree_r.w > 0 && tree_r.h > 0 && tree->nodes.len >= 3U);
    size_t target_row = 1U;
    if (tree->nodes.v[target_row].user == added_lyr) target_row = 2U;
    map_id other_lyr = (map_id) tree->nodes.v[target_row].user;
    expect_ne(other_lyr, added_lyr);
    bool other_vis0 = map_layer_c(m, other_lyr, nullptr)->visible;
    unit eye_x = tree_r.x + tree->s->pad.w + ui_gap_md + ui_icon_sm + ui_gap_sm + ui_icon_sm / 2;
    unit eye_y = tree_r.y + tree->s->pad.h + (unit) target_row * tree->row_h + tree->row_h / 2 - tree->scroll.y.off;
    drawers_click_pos(make_pos(eye_x, eye_y));
    expect_eq(lvl->active_layer, added_lyr);
    expect_eq(map_layer_c(m, other_lyr, nullptr)->visible, (bool) !other_vis0);
    expect_eq(tree->nodes.v[target_row].icon.left.id, other_vis0 ? icon_eye_off : icon_eye);
    expect_eq(tree->nodes.v[target_row].icon.left.muted, other_vis0);
    drawers_click_pos(make_pos(eye_x, eye_y));
    expect_eq(lvl->active_layer, added_lyr);
    expect_eq(map_layer_c(m, other_lyr, nullptr)->visible, other_vis0);
    expect_eq(tree->nodes.v[target_row].icon.left.id, other_vis0 ? icon_eye : icon_eye_off);

    // Drag-and-drop reorders layers directly in the scene tree (both up and down).
    {
        size_t ln = lvl->layers.len;
        map_id top_id = (map_id) tree->nodes.v[0].user;
        map_id mid_id = (map_id) tree->nodes.v[1].user;
        map_id bot_id = (map_id) tree->nodes.v[2].user;
        unit drag_x = tree_r.x + tree_r.w / 2;
        unit row0_y = tree_r.y + tree->s->pad.h - tree->scroll.y.off;

        // Drag row 2 above row 0 (top quarter -> ui_tree_drop_before).
        drawers_drag_pos(
                make_pos(drag_x, row0_y + 2 * tree->row_h + tree->row_h / 2),
                make_pos(drag_x, row0_y + 2));
        expect_eq(lvl->layers.v[ln - 1U].id, bot_id);
        expect_eq(lvl->layers.v[ln - 2U].id, top_id);
        expect_eq(lvl->layers.v[ln - 3U].id, mid_id);

        // Drag row 0 back below row 2 (bottom quarter -> ui_tree_drop_after).
        drawers_drag_pos(
                make_pos(drag_x, row0_y + tree->row_h / 2),
                make_pos(drag_x, row0_y + 3 * tree->row_h - 2));
        expect_eq(lvl->layers.v[ln - 1U].id, top_id);
        expect_eq(lvl->layers.v[ln - 2U].id, mid_id);
        expect_eq(lvl->layers.v[ln - 3U].id, bot_id);

        // Undo reverts drag reorder cleanly.
        session_undo();
        expect_eq(lvl->layers.v[ln - 1U].id, bot_id);
        session_undo();
        expect_eq(lvl->layers.v[ln - 1U].id, top_id);
    }

    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lyr_del");
    expect_eq(lvl->layers.len, lyr_n0);

    // Defaults button opens Preferences modal.
    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_prefs");
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_prefs, str_lit("modal"))));
    panels_test_press_key(ev_key_escape, ev_mods_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_prefs, str_lit("modal"))));

    panels_test_end();
}


// -----------------------------------------------------------------------------
// History (H) drawer
// -----------------------------------------------------------------------------

static void t_drawers_history_branching_and_bookmarks(void)
{
    panels_test_begin();
    engine_step();

    struct map *m = session_map();
    struct hist_tree *h = session_hist();
    require_not_null(m);
    require_not_null(h);

    expect(session_set_map_name(str_lit("Keep A")));
    map_id lvl2 = session_add_level(str_lit("L2"), 1);
    require(lvl2 != map_id_nil);
    expect(session_rename_level(lvl2, str_lit("Roof")));
    expect(session_set_layer_visible(m->levels.v[0].layers.v[0].id, false));
    hist_id branch_a_tip = hist_current(h);

    // Undo 2 steps and create a diverging branch ("Attic").
    session_undo();
    session_undo();
    expect(session_rename_level(lvl2, str_lit("Attic")));
    hist_id attic_id = hist_current(h);

    // Open History (H) drawer.
    panels_test_press_key('h', ev_mods_nil);
    engine_step();
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_history);
    expect_null(ui_focus_panel());

    panels_test_click_elem(test_loc_here(), chrome_view_history, "panel");
    struct ui_panel *hp = ui_focus_panel();
    require_not_null(hp);
    struct ui_input *bm_in = (struct ui_input *) ui_layout_find_id(&hp->layout, str_lit("hist_bm_input"));
    require_not_null(bm_in);

    // Verify graph exposes hist_graph and rows including branch_a_tip (on alternate lane).
    char node_elem[32] = {0};
    snprintf(node_elem, sizeof(node_elem), "hist_node.%llu", (unsigned long long) branch_a_tip);
    struct rect alt_r = chrome_elem_rect(chrome_view_history, make_str_cstr(node_elem));
    expect_gt(alt_r.w, 0);
    expect_gt(alt_r.h, 0);

    size_t alt_row = SIZE_MAX;
    locus_cleanup(arr_cleanup) ui_id_arr ids = {0};
    chrome_elem_list(chrome_view_history, &ids);
    size_t row_count = 0;
    for (size_t i = 0; i < ids.len; ++i) {
        if (strncmp(ids.v[i], "hist_row.", 9) != 0) continue;
        row_count++;
        if (rect_eq(chrome_elem_rect(chrome_view_history, make_str_cstr(ids.v[i])), alt_r))
            alt_row = (size_t) strtoull(ids.v[i] + 9, nullptr, 10);
    }
    expect_ge(row_count, 5U);
    require(alt_row != SIZE_MAX);

    // Bookmarks section starts hidden when 0 bookmarks.
    expect(rect_is_nil(chrome_elem_rect(chrome_view_history, str_lit("hist_bm_sec"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_history, str_lit("hist_bookmarks"))));

    // Ctrl+B focuses hist_bm_input; adding a bookmark reveals Bookmarks section.
    panels_test_press_key('b', ev_mods_ctrl);
    expect_eq(ui_focus_element(), &bm_in->w);
    drawers_type_str("attic_bm");
    panels_test_press_key(ev_key_return, ev_mods_nil);
    expect_eq(hist_bookmark_count(h), 1U);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_history, str_lit("hist_bm_sec"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_history, str_lit("hist_bookmarks"))));
    panels_test_check_state(test_loc_here());

    // Click alternate branch row in graph to jump across branches.
    char row_elem[24] = {0};
    snprintf(row_elem, sizeof(row_elem), "hist_row.%zu", alt_row);
    panels_test_click_elem(test_loc_here(), chrome_view_history, row_elem);
    expect_str_eq(strbuf_cstr(&map_level_c(m, lvl2)->name), "Roof");
    expect(!m->levels.v[0].layers.v[0].visible);

    // Click bookmark row in hist_bookmarks to jump back to Attic.
    struct rect bm_r = chrome_elem_rect(chrome_view_history, str_lit("hist_bookmarks"));
    ev_inject_mouse(make_pos(bm_r.x + 24, bm_r.y + ui_pad_well.h + ui_row_h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_eq(hist_current(h), attic_id);
    expect_str_eq(strbuf_cstr(&map_level_c(m, lvl2)->name), "Attic");

    // Click trash icon on bookmark row to delete bookmark and hide section again.
    ev_inject_mouse(make_pos(bm_r.x + bm_r.w - ui_pad_well.w - ui_gap_md - 4,
                             bm_r.y + ui_pad_well.h + ui_row_h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_eq(hist_bookmark_count(h), 0U);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_history, str_lit("hist_bm_sec"))));

    // Undo / Redo buttons work and right-click menu opens & closes cleanly.
    panels_test_click_elem(test_loc_here(), chrome_view_history, "hist_undo");
    expect_str_eq(strbuf_cstr(&map_level_c(m, lvl2)->name), "L2");
    panels_test_click_elem(test_loc_here(), chrome_view_history, "hist_redo");
    expect_str_eq(strbuf_cstr(&map_level_c(m, lvl2)->name), "Attic");

    struct pos rp = {0};
    require(chrome_elem_pos(chrome_view_history, str_lit("hist_row.0"), &rp));
    ev_inject_mouse(rp, true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    engine_step();
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_history, str_lit("menu"))));
    panels_test_press_key(ev_key_escape, ev_mods_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_history, str_lit("menu"))));

    // Arrow/Home/End keys step along active spine without branch ping-pong; Left/Right switch siblings.
    expect_eq(hist_current(h), attic_id);
    panels_test_press_key(ev_key_down, ev_mods_nil);
    expect_str_eq(strbuf_cstr(&map_level_c(m, lvl2)->name), "L2");
    panels_test_press_key(ev_key_up, ev_mods_nil);
    expect_eq(hist_current(h), attic_id);

    panels_test_press_key(ev_key_right, ev_mods_nil);
    expect_str_eq(strbuf_cstr(&map_level_c(m, lvl2)->name), "Roof");
    panels_test_press_key(ev_key_left, ev_mods_nil);
    expect_eq(hist_current(h), attic_id);

    panels_test_press_key(ev_key_end, ev_mods_nil);
    expect_eq(hist_current(h), hist_root(h));
    panels_test_press_key(ev_key_home, ev_mods_nil);
    expect_eq(hist_current(h), attic_id);

    // Focused bookmark text input does not lose arrow keys to graph; clicking graph restores arrow nav.
    panels_test_press_key('b', ev_mods_ctrl);
    expect_eq(ui_focus_element(), &bm_in->w);
    panels_test_press_key(ev_key_down, ev_mods_nil);
    expect_eq(hist_current(h), attic_id);
    panels_test_click_elem(test_loc_here(), chrome_view_history, "hist_row.0");
    panels_test_press_key(ev_key_down, ev_mods_nil);
    expect_str_eq(strbuf_cstr(&map_level_c(m, lvl2)->name), "L2");

    // 3-branch sibling Left/Right visual lane order + PageUp/PageDown along active spine.
    // From L2 (parent of Roof and Attic), add a 3rd newest sibling branch "Tower":
    // Chronological hist_children order is [Roof (oldest), Attic (middle), Tower (newest)].
    // Visual lane order while on Tower is [Tower (lane 0), Attic (lane 1), Roof (lane 2)].
    expect_str_eq(strbuf_cstr(&map_level_c(m, lvl2)->name), "L2");
    expect(session_rename_level(lvl2, str_lit("Tower")));
    engine_step();
    hist_id tower_id = hist_current(h);
    expect_ne(tower_id, attic_id);

    // Right from Tower (lane 0) must step to Attic (lane 1), NOT Roof (lane 2)!
    panels_test_press_key(ev_key_right, ev_mods_nil);
    expect_eq(hist_current(h), attic_id);
    expect_str_eq(strbuf_cstr(&map_level_c(m, lvl2)->name), "Attic");

    // Return to Tower, then Left from Tower (lane 0) must wrap to Roof (lane 2)!
    session_jump_hist(tower_id);
    engine_step();
    panels_test_press_key(ev_key_left, ev_mods_nil);
    expect_str_eq(strbuf_cstr(&map_level_c(m, lvl2)->name), "Roof");

    // PageDown / PageUp step along active spine by viewport page_rows.
    session_jump_hist(tower_id);
    map_id lyr0 = m->levels.v[0].layers.v[0].id;
    for (int i = 0; i < 45; ++i)
        require(session_set_layer_visible(lyr0, (i & 1) != 0));
    engine_step();
    hist_id long_tip = hist_current(h);
    struct hist_node_info tip_info = {0};
    require(hist_node_info(h, long_tip, &tip_info));

    panels_test_press_key(ev_key_page_down, ev_mods_nil);
    hist_id after_pgdn = hist_current(h);
    struct hist_node_info pgdn_info = {0};
    require(hist_node_info(h, after_pgdn, &pgdn_info));
    expect_lt(pgdn_info.depth, tip_info.depth - 1U);
    expect_gt(pgdn_info.depth, 0U);

    panels_test_press_key(ev_key_page_up, ev_mods_nil);
    expect_eq(hist_current(h), long_tip);

    expect(map_validate(m));
    expect(hist_validate(h));

    panels_test_end();
}


// -----------------------------------------------------------------------------
// headless GL render smoke test
// -----------------------------------------------------------------------------

static void t_drawers_headless_render_smoke(void)
{
    panels_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(1024, 720),
        .no_msaa = true,
    });
    test_stderr_clear();

    struct map *m = session_map();
    require_not_null(m);
    expect(session_set_map_name(str_lit("Render Smoke")));
    map_id lvl2 = session_add_level(str_lit("Upper"), 1);
    require(lvl2 != map_id_nil);
    expect(session_rename_level(lvl2, str_lit("Roof")));
    session_undo();
    expect(session_rename_level(lvl2, str_lit("Attic")));
    session_add_bookmark(str_lit("branch_tip"));

    panels_test_press_key('m', ev_mods_nil);
    engine_step();
    struct rect map_r = chrome_elem_rect(chrome_view_map, str_lit("panel"));
    locus_cleanup(image_free) struct image img_map = engine_capture();
    require(!image_is_nil(img_map));
    expect_eq(glad_glGetError(), panels_gl_no_error);

    panels_test_press_key('y', ev_mods_nil);
    engine_step();
    locus_cleanup(image_free) struct image img_scene = engine_capture();
    require(!image_is_nil(img_scene));
    expect_eq(glad_glGetError(), panels_gl_no_error);
    expect(panels_test_rects_differ(&img_map, &img_scene, map_r));

    panels_test_press_key('h', ev_mods_nil);
    engine_step();
    locus_cleanup(image_free) struct image img_hist = engine_capture();
    require(!image_is_nil(img_hist));
    expect_eq(glad_glGetError(), panels_gl_no_error);
    expect(panels_test_rects_differ(&img_scene, &img_hist, map_r));

    panels_test_check_stderr(test_loc_here(), true);
    panels_test_headless_end();
}


// -----------------------------------------------------------------------------
// regression tests (Pass-1b)
// -----------------------------------------------------------------------------

static void t_drawers_map_regressions(void)
{
    panels_test_begin();
    engine_step();

    panels_test_press_key('m', ev_mods_nil);
    engine_step();
    struct rect map_pr = chrome_elem_rect(chrome_view_map, str_lit("panel"));
    require(expect_gt(map_pr.w, 0));
    drawers_click_pos(make_pos(map_pr.x + 16, map_pr.y + 12));
    struct ui_panel *mp = ui_focus_panel();
    require_not_null(mp);
    struct map *m = session_map();
    struct hist_tree *h = session_hist();
    require_not_null(m);
    require_not_null(h);

    struct ui_input *in_cell_in = (struct ui_input *) ui_layout_find_id(&mp->layout, str_lit("map_cell_in"));
    struct ui_input *in_scale = (struct ui_input *) ui_layout_find_id(&mp->layout, str_lit("map_cell_scale"));
    struct ui_input *in_ppi = (struct ui_input *) ui_layout_find_id(&mp->layout, str_lit("map_ppi"));
    struct ui_button *btn_apply = (struct ui_button *) ui_layout_find_id(&mp->layout, str_lit("map_resize_apply"));
    struct ui_label *lbl_prev = (struct ui_label *) ui_layout_find_id(&mp->layout, str_lit("map_resize_preview"));
    require_not_null(in_cell_in);
    require_not_null(in_scale);
    require_not_null(in_ppi);
    require_not_null(btn_apply);
    require_not_null(lbl_prev);

    // 1. Clicking 0.5" / 1.0" presets while map_cell_in is focused commits & syncs without revert.
    drawers_replace_input(chrome_view_map, "map_cell_in", "2.5");
    expect_eq(ui_focus_element(), &in_cell_in->w);
    panels_test_click_elem(test_loc_here(), chrome_view_map, "map_cell_in_half");
    expect_near(m->grid.cell.in, 0.5, 1e-9);
    expect_str_eq(strbuf_cstr(&in_cell_in->buf), "0.5");
    expect_ne(ui_focus_element(), &in_cell_in->w);

    drawers_replace_input(chrome_view_map, "map_cell_in", "3");
    expect_eq(ui_focus_element(), &in_cell_in->w);
    panels_test_click_elem(test_loc_here(), chrome_view_map, "map_cell_in_1");
    expect_near(m->grid.cell.in, 1.0, 1e-9);
    expect_str_eq(strbuf_cstr(&in_cell_in->buf), "1");
    expect_ne(ui_focus_element(), &in_cell_in->w);

    // 1b. Clicking an already-active preset stays checked; rejected preset stays synced.
    struct ui_button *btn_c1 = (struct ui_button *) ui_layout_find_id(
            &mp->layout, str_lit("map_cell_in_1"));
    struct ui_button *btn_chalf = (struct ui_button *) ui_layout_find_id(
            &mp->layout, str_lit("map_cell_in_half"));
    require_not_null(btn_c1);
    require_not_null(btn_chalf);
    expect(btn_c1->checked);
    expect(!btn_chalf->checked);
    panels_test_click_elem(test_loc_here(), chrome_view_map, "map_cell_in_1");
    expect(btn_c1->checked);
    expect(!btn_chalf->checked);

    struct map_grid g_wide = m->grid;
    g_wide.ppi = 16;
    g_wide.cell.in = 0.5;
    expect(session_set_grid_props(&g_wide, 0));
    expect(session_resize_map(0, 0, (int32_t) (4096U - m->grid.w), 0));
    engine_step();
    expect(!btn_c1->checked);
    expect(btn_chalf->checked);
    panels_test_click_elem(test_loc_here(), chrome_view_map, "map_cell_in_1"); // 4096 * 16 * 1.0 = 65536 > 32768
    expect_near(m->grid.cell.in, 0.5, 1e-9);
    expect(!btn_c1->checked);
    expect(btn_chalf->checked);
    session_undo();
    session_undo();
    engine_step();
    expect_near(m->grid.cell.in, 1.0, 1e-9);
    expect(btn_c1->checked);
    expect(!btn_chalf->checked);

    // 2. Focusing map_cell_scale with "1.23456" does NOT truncate or push spurious undo.
    drawers_replace_input(chrome_view_map, "map_cell_scale", "1.23456");
    panels_test_press_key(ev_key_return, ev_mods_nil);
    expect_near(m->grid.cell.scale, 1.23456, 1e-9);
    expect_str_eq(strbuf_cstr(&in_scale->buf), "1.23456");

    panels_test_press_key(ev_key_escape, ev_mods_nil);
    size_t hcnt0 = hist_count(h);
    panels_test_click_elem(test_loc_here(), chrome_view_map, "map_cell_scale");
    expect_eq(ui_focus_element(), &in_scale->w);
    engine_step();
    engine_step();
    engine_step();
    expect_eq(hist_count(h), hcnt0);
    expect_near(m->grid.cell.scale, 1.23456, 1e-9);
    expect_str_eq(strbuf_cstr(&in_scale->buf), "1.23456");
    panels_test_press_key(ev_key_escape, ev_mods_nil);

    // 3. ppi / cell_in > 32768 px rejected cleanly (20 * 300 * 10 = 60000 > 32768).
    drawers_replace_input(chrome_view_map, "map_cell_in", "10");
    panels_test_press_key(ev_key_return, ev_mods_nil);
    expect_near(m->grid.cell.in, 1.0, 1e-9);
    expect_str_eq(strbuf_cstr(&in_cell_in->buf), "1");

    drawers_replace_input(chrome_view_map, "map_cell_in", "2");
    panels_test_press_key(ev_key_return, ev_mods_nil);
    expect_near(m->grid.cell.in, 2.0, 1e-9);
    drawers_replace_input(chrome_view_map, "map_ppi", "1000"); // 20 * 1000 * 2 = 40000 > 32768
    panels_test_press_key(ev_key_return, ev_mods_nil);
    expect_eq(m->grid.ppi, 300U);
    expect_str_eq(strbuf_cstr(&in_ppi->buf), "300");

    // 4. "+-5" double sign rejected; resize distinguishes > 32768 px vs < 1 px.
    panels_test_click_elem(test_loc_here(), chrome_view_map, "map_sec_resize");
    drawers_replace_input(chrome_view_map, "map_d_left", "+-5");
    expect(btn_apply->w.disabled);
    expect_eq(lbl_prev->s, &ui_st.label.error);
    expect_not_null(strstr(ui_str_str(&lbl_prev->str).str, "Invalid delta"));
    panels_test_click_elem(test_loc_here(), chrome_view_map, "map_resize_reset");

    drawers_replace_input(chrome_view_map, "map_d_right", "200");
    expect(btn_apply->w.disabled);
    expect_not_null(strstr(ui_str_str(&lbl_prev->str).str, "32768"));
    panels_test_click_elem(test_loc_here(), chrome_view_map, "map_resize_reset");

    drawers_replace_input(chrome_view_map, "map_ppi", "16");
    panels_test_press_key(ev_key_return, ev_mods_nil);
    drawers_replace_input(chrome_view_map, "map_cell_in", "0.01");
    panels_test_press_key(ev_key_return, ev_mods_nil);
    char crop_to_one[16] = {0};
    snprintf(crop_to_one, sizeof(crop_to_one), "-%u", m->grid.w - 1U);
    drawers_replace_input(chrome_view_map, "map_d_left", crop_to_one);
    expect(btn_apply->w.disabled);
    expect_not_null(strstr(ui_str_str(&lbl_prev->str).str, "< 1"));

    // 5. Hiding Map drawer while editing map_name commits rename and clears was_focused.
    struct ui_input *in_map_name = (struct ui_input *) ui_layout_find_id(&mp->layout, str_lit("map_name"));
    require_not_null(in_map_name);
    drawers_replace_input(chrome_view_map, "map_name", "HiddenMapName");
    expect_eq(ui_focus_element(), &in_map_name->w);
    chrome_hide(chrome_view_map);
    expect_str_eq(strbuf_cstr(&m->name), "HiddenMapName");
    expect(!in_map_name->was_focused);
    expect_ne(ui_focus_element(), &in_map_name->w);

    panels_test_end();
}

static void t_drawers_scene_regressions(void)
{
    panels_test_begin();
    hist_mark_saved(session_hist());
    engine_step();

    panels_test_press_key('y', ev_mods_nil);
    engine_step();
    panels_test_click_elem(test_loc_here(), chrome_view_scene, "panel");
    struct ui_panel *sp = ui_focus_panel();
    require_not_null(sp);
    struct map *m = session_map();
    require_not_null(m);

    struct ui_input *lvl_in = (struct ui_input *) ui_layout_find_id(&sp->layout, str_lit("scene_lvl_name"));
    struct ui_input *lyr_in = (struct ui_input *) ui_layout_find_id(&sp->layout, str_lit("scene_lyr_name"));
    struct ui_tree *tree = (struct ui_tree *) ui_layout_find_id(&sp->layout, str_lit("scene_tree"));
    require_not_null(lvl_in);
    require_not_null(lyr_in);
    require_not_null(tree);

    // 1. Level blur-commit renames original level (not newly clicked level) and syncs name input.
    map_id lvl1 = m->levels.v[0].id;
    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lvl_add");
    map_id lvl2 = m->active_level;
    require(expect_ne(lvl2, lvl1));

    drawers_replace_input(chrome_view_scene, "scene_lvl_name", "UpperKeep");
    expect_eq(ui_focus_element(), &lvl_in->w);
    struct rect lvls_r = chrome_elem_rect(chrome_view_scene, str_lit("scene_levels"));
    // Row 0 is top level (lvl2), Row 1 is lvl1.
    drawers_click_pos(make_pos(lvls_r.x + 24, lvls_r.y + ui_pad_well.h + ui_row_h + ui_row_h / 2));
    expect_eq(m->active_level, lvl1);
    expect_str_eq(strbuf_cstr(&map_level_c(m, lvl2)->name), "UpperKeep");
    expect_str_eq(strbuf_cstr(&map_level_c(m, lvl1)->name), "Level 1");
    expect_str_eq(strbuf_cstr(&lvl_in->buf), "Level 1");

    // 2. + and Trash sync scene_lvl_name cleanly even when scene_lvl_name was focused.
    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lvl_name");
    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lvl_add");
    map_id lvl3 = m->active_level;
    expect_str_eq(strbuf_cstr(&lvl_in->buf), strbuf_cstr(&map_level_c(m, lvl3)->name));
    expect_ne(ui_focus_element(), &lvl_in->w);
    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lvl_del");
    expect_str_eq(strbuf_cstr(&lvl_in->buf),
            strbuf_cstr(&map_level_c(m, m->active_level)->name));

    // 3. scene_lvl_bg_pick toggles OFF when clicked again.
    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lvl_bg_pick");
    expect_eq(session_picking_level_bg(), m->active_level);
    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lvl_bg_pick");
    expect_eq(session_picking_level_bg(), map_id_nil);

    // 4. Layer blur-commit renames original layer (not newly clicked layer) and +/Trash syncs.
    const struct map_level *lvl = map_active_level_c(m);
    require_not_null(lvl);
    require(expect_ge(lvl->layers.len, 2U));
    struct rect tree_r = chrome_elem_rect(chrome_view_scene, str_lit("scene_tree"));
    map_id top_lyr = lvl->layers.v[lvl->layers.len - 1U].id;
    map_id sec_lyr = lvl->layers.v[lvl->layers.len - 2U].id;
    expect(session_set_active_layer(top_lyr));
    engine_step();
    struct strbuf sec_orig = strbuf_clone(&map_layer_c(m, sec_lyr, nullptr)->name);

    drawers_replace_input(chrome_view_scene, "scene_lyr_name", "RenamedTop");
    expect_eq(ui_focus_element(), &lyr_in->w);
    // Row 0 is top_lyr, Row 1 is sec_lyr.
    drawers_click_pos(make_pos(tree_r.x + 24, tree_r.y + ui_pad_well.h + ui_row_h + ui_row_h / 2));
    expect_eq(lvl->active_layer, sec_lyr);
    expect_str_eq(strbuf_cstr(&map_layer_c(m, top_lyr, nullptr)->name), "RenamedTop");
    expect_str_eq(strbuf_cstr(&map_layer_c(m, sec_lyr, nullptr)->name), strbuf_cstr(&sec_orig));
    expect_str_eq(strbuf_cstr(&lyr_in->buf), strbuf_cstr(&sec_orig));
    strbuf_free(&sec_orig);

    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lyr_add");
    expect_str_eq(strbuf_cstr(&lyr_in->buf),
            strbuf_cstr(&map_layer_c(m, lvl->active_layer, nullptr)->name));
    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lyr_del");
    expect_str_eq(strbuf_cstr(&lyr_in->buf),
            strbuf_cstr(&map_layer_c(m, lvl->active_layer, nullptr)->name));

    // 5. Editing scene_lyr_name then clicking scene_lvl_add commits the rename
    //    on the original level instead of silently reverting it.
    map_id orig_lvl_id = m->active_level;
    map_id orig_lyr_id = map_active_level_c(m)->active_layer;
    drawers_replace_input(chrome_view_scene, "scene_lyr_name", "KeepName");
    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lvl_add");
    expect_ne(m->active_level, orig_lvl_id);
    expect_str_eq(strbuf_cstr(&map_layer_c(m, orig_lyr_id, nullptr)->name), "KeepName");

    // 6. Editing scene_lyr_name and clicking a different level row in scene_levels
    //    renames original level's layer and leaves the newly activated level's layer untouched.
    map_id cur_lvl_id = m->active_level;
    map_id cur_lyr_id = map_active_level_c(m)->active_layer;
    map_id prev_lvl_id = orig_lvl_id;
    map_id prev_lyr_id = map_level_c(m, prev_lvl_id)->active_layer;
    struct strbuf prev_lyr_name0 = strbuf_clone(&map_layer_c(m, prev_lyr_id, nullptr)->name);
    struct ui_list *lvl_list = (struct ui_list *) ui_layout_find_id(&sp->layout, str_lit("scene_levels"));
    require_not_null(lvl_list);
    size_t prev_vis_ix = SIZE_MAX;
    for (size_t i = 0; i < lvl_list->entries.len; ++i) {
        if (lvl_list->entries.v[i].user == prev_lvl_id) { prev_vis_ix = i; break; }
    }
    require(prev_vis_ix != SIZE_MAX);

    drawers_replace_input(chrome_view_scene, "scene_lyr_name", "LayerOnCurLvl");
    expect_eq(ui_focus_element(), &lyr_in->w);
    lvls_r = chrome_elem_rect(chrome_view_scene, str_lit("scene_levels"));
    drawers_click_pos(make_pos(
            lvls_r.x + 24,
            lvls_r.y + ui_pad_well.h + (unit) prev_vis_ix * lvl_list->row_h - lvl_list->scroll.y.off + lvl_list->row_h / 2));
    expect_eq(m->active_level, prev_lvl_id);
    expect_str_eq(strbuf_cstr(&map_layer_c(m, cur_lyr_id, nullptr)->name), "LayerOnCurLvl");
    expect_str_eq(strbuf_cstr(&map_layer_c(m, prev_lyr_id, nullptr)->name), strbuf_cstr(&prev_lyr_name0));
    expect_str_eq(strbuf_cstr(&lyr_in->buf), strbuf_cstr(&prev_lyr_name0));
    strbuf_free(&prev_lyr_name0);
    (void) cur_lvl_id;

    // 7. Alt+2 external layer switch while editing scene_lyr_name commits to owning layer
    //    and deactivates input cleanly without corrupting slot-2 layer.
    const struct map_level *act_lvl = map_active_level_c(m);
    require_not_null(act_lvl);
    map_id slot2_lyr = map_id_nil;
    for (size_t i = 0; i < act_lvl->layers.len; ++i) {
        if (act_lvl->layers.v[i].slot == 2U) { slot2_lyr = act_lvl->layers.v[i].id; break; }
    }
    if (slot2_lyr == map_id_nil || slot2_lyr == act_lvl->active_layer) {
        map_id slot1_lyr = act_lvl->layers.v[0].id;
        expect(session_set_active_layer(slot1_lyr));
        if (slot2_lyr == map_id_nil) {
            expect(session_set_layer_slot(act_lvl->layers.v[1].id, 2U));
            slot2_lyr = act_lvl->layers.v[1].id;
        }
        engine_step();
    }
    map_id owned_lyr = act_lvl->active_layer;
    struct strbuf slot2_name0 = strbuf_clone(&map_layer_c(m, slot2_lyr, nullptr)->name);
    drawers_replace_input(chrome_view_scene, "scene_lyr_name", "AltSwitchOwned");
    expect_eq(ui_focus_element(), &lyr_in->w);
    panels_test_press_key('2', ev_mods_alt);
    engine_step();
    expect_eq(act_lvl->active_layer, slot2_lyr);
    expect_str_eq(strbuf_cstr(&map_layer_c(m, owned_lyr, nullptr)->name), "AltSwitchOwned");
    expect_str_eq(strbuf_cstr(&map_layer_c(m, slot2_lyr, nullptr)->name), strbuf_cstr(&slot2_name0));
    expect_str_eq(strbuf_cstr(&lyr_in->buf), strbuf_cstr(&slot2_name0));
    expect(!lyr_in->was_focused);
    strbuf_free(&slot2_name0);

    // 8. Drawer hide while editing scene_lvl_name or scene_lyr_name commits rename and clears was_focused.
    map_id hide_lvl = m->active_level;
    drawers_replace_input(chrome_view_scene, "scene_lvl_name", "HiddenLvlName");
    chrome_hide(chrome_view_scene);
    expect_str_eq(strbuf_cstr(&map_level_c(m, hide_lvl)->name), "HiddenLvlName");
    expect(!lvl_in->was_focused);

    chrome_show(chrome_view_scene);
    engine_step();
    map_id hide_lyr = map_active_level_c(m)->active_layer;
    drawers_replace_input(chrome_view_scene, "scene_lyr_name", "HiddenLyrName");
    chrome_hide(chrome_view_scene);
    expect_str_eq(strbuf_cstr(&map_layer_c(m, hide_lyr, nullptr)->name), "HiddenLyrName");
    expect(!lyr_in->was_focused);

    // 9. Overflowing scene_levels and scene_tree scroll newly activated/added items into view.
    chrome_show(chrome_view_scene);
    engine_step();
    for (int i = 0; i < 8; ++i)
        require(session_add_level(str_lit("Extra Lvl"), 0) != map_id_nil);
    engine_step();
    expect_gt(ui_scroll_max_y(&lvl_list->scroll), 0);

    ui_scroll_to(&lvl_list->scroll, 0, ui_scroll_max_y(&lvl_list->scroll));
    expect_gt(lvl_list->scroll.y.off, 0);
    map_id top_lvl = m->levels.v[m->levels.len - 1U].id;
    expect(session_set_active_level(top_lvl));
    engine_step();
    expect_eq(lvl_list->scroll.y.off, 0);

    // Switch back to bottom-most level -> scrolls down to keep bottom row visible.
    map_id bot_lvl = m->levels.v[0].id;
    expect(session_set_active_level(bot_lvl));
    engine_step();
    unit bot_lvl_y = (unit) (m->levels.len - 1U) * lvl_list->row_h;
    expect_gt(lvl_list->scroll.y.off, 0);
    expect_le(lvl_list->scroll.y.off, bot_lvl_y);
    expect_ge(lvl_list->scroll.y.off + lvl_list->scroll.y.view, bot_lvl_y + lvl_list->row_h);

    const struct map_level *tl = map_active_level_c(m);
    for (int i = 0; i < 16; ++i) {
        struct map_layer_def ldef = {
            .name = strbuf_from(str_lit("Extra Layer")),
            .visible = true,
            .printable = true,
        };
        require(session_add_layer(tl->id, &ldef, 0) != map_id_nil);
        map_layer_def_free(&ldef);
    }
    engine_step();
    expect_gt(ui_scroll_max_y(&tree->scroll), 0);

    map_id top_lyr2 = tl->layers.v[tl->layers.len - 1U].id;
    expect(session_set_active_layer(top_lyr2));
    engine_step();
    ui_scroll_to(&tree->scroll, 0, 0);
    map_id bot_lyr = tl->layers.v[0].id;
    expect(session_set_active_layer(bot_lyr));
    engine_step();
    ui_tree_node bot_node = ui_tree_user(tree, bot_lyr);
    require(bot_node != ui_tree_node_nil);
    unit bot_lyr_y = (unit) bot_node * tree->row_h;
    expect_gt(tree->scroll.y.off, 0);
    expect_le(tree->scroll.y.off, bot_lyr_y);
    expect_ge(tree->scroll.y.off + tree->scroll.y.view, bot_lyr_y + tree->row_h);

    panels_test_end();
}

static void t_drawers_history_deep_and_menu(void)
{
    panels_test_begin();
    engine_step();

    struct map *m = session_map();
    struct hist_tree *h = session_hist();
    require_not_null(m);
    require_not_null(h);

    map_id lyr0 = m->levels.v[0].layers.v[0].id;
    for (int i = 0; i < 2500; ++i)
        require(session_set_layer_visible(lyr0, (i & 1) != 0));
    expect_eq(hist_count(h), 2501U);

    panels_test_press_key('h', ev_mods_nil);
    engine_step();
    panels_test_click_elem(test_loc_here(), chrome_view_history, "panel");
    struct ui_panel *hp = ui_focus_panel();
    require_not_null(hp);
    struct ui_list *bm_list = (struct ui_list *) ui_layout_find_id(&hp->layout, str_lit("hist_bookmarks"));
    require_not_null(bm_list);

    // Deep iterative graph walk produces all 2501 rows cleanly without stack overflow.
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_history, str_lit("hist_graph"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_history, str_lit("hist_row.0"))));
    expect(hist_validate(h));

    // Context menu on row 1 (parent of tip): "Jump to State", "Bookmark...", "Remove Bookmarks".
    hist_id tip_id = hist_current(h);
    struct pos rp1 = {0};
    require(chrome_elem_pos(chrome_view_history, str_lit("hist_row.1"), &rp1));
    ev_inject_mouse(rp1, true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    engine_step();

    struct rect mr = chrome_elem_rect(chrome_view_history, str_lit("menu"));
    require(expect_gt(mr.w, 0));
    drawers_click_pos(make_pos(mr.x + mr.w / 2, mr.y + ui_st.menu.pad.h + ui_st.menu.row.h / 2));
    hist_id jumped = hist_current(h);
    expect_ne(jumped, tip_id);

    // Bookmark row 0 (tip_id) via context menu -> "Bookmark..." -> Return.
    struct pos rp0 = {0};
    require(chrome_elem_pos(chrome_view_history, str_lit("hist_row.0"), &rp0));
    ev_inject_mouse(rp0, true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    engine_step();

    mr = chrome_elem_rect(chrome_view_history, str_lit("menu"));
    require(expect_gt(mr.w, 0));
    drawers_click_pos(make_pos(mr.x + mr.w / 2, mr.y + ui_st.menu.pad.h + ui_st.menu.row.h + ui_st.menu.row.h / 2));
    drawers_type_str("tip_ctx");
    panels_test_press_key(ev_key_return, ev_mods_nil);
    expect_eq(hist_bookmark_count(h), 1U);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_history, str_lit("hist_bm_sec"))));

    // Remove bookmark via context menu -> "Remove Bookmarks" and verify empty list reset.
    require(chrome_elem_pos(chrome_view_history, str_lit("hist_row.0"), &rp0));
    ev_inject_mouse(rp0, true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    engine_step();

    mr = chrome_elem_rect(chrome_view_history, str_lit("menu"));
    require(expect_gt(mr.w, 0));
    drawers_click_pos(make_pos(mr.x + mr.w / 2, mr.y + ui_st.menu.pad.h + 2 * ui_st.menu.row.h + ui_st.menu.row.h / 2));
    expect_eq(hist_bookmark_count(h), 0U);
    expect_eq(ui_list_selected(bm_list), 0U);
    expect_eq(bm_list->scroll.y.off, 0);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_history, str_lit("hist_bm_sec"))));

    panels_test_end();
}

static void t_drawers_scene_new_map_stale_rename(void)
{
    panels_test_begin();
    hist_mark_saved(session_hist());
    engine_step();

    panels_test_press_key('y', ev_mods_nil);
    engine_step();
    panels_test_click_elem(test_loc_here(), chrome_view_scene, "panel");
    struct ui_panel *sp = ui_focus_panel();
    require_not_null(sp);
    struct ui_input *lyr_in = (struct ui_input *) ui_layout_find_id(&sp->layout, str_lit("scene_lyr_name"));
    require_not_null(lyr_in);

    const struct map_level *cur_lvl = map_active_level_c(session_map());
    require_not_null(cur_lvl);
    map_id floor_id = map_id_nil;
    for (size_t i = 0; i < cur_lvl->layers.len; ++i) {
        if (str_eq(strbuf_str(&cur_lvl->layers.v[i].name), str_lit("Floor"))) {
            floor_id = cur_lvl->layers.v[i].id;
            break;
        }
    }
    require(floor_id != map_id_nil);
    expect(session_set_active_layer(floor_id));
    engine_step();

    drawers_replace_input(chrome_view_scene, "scene_lyr_name", "CorruptedFloor");
    expect_eq(ui_focus_element(), &lyr_in->w);
    expect(lyr_in->was_focused);

    panels_test_press_key('n', ev_mods_ctrl);
    engine_step();
    require(!rect_is_nil(chrome_elem_rect(chrome_view_new_map, str_lit("modal"))));
    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_create");
    engine_step();
    expect(rect_is_nil(chrome_elem_rect(chrome_view_new_map, str_lit("modal"))));

    const struct map *new_m = session_map();
    const struct map_level *new_lvl = map_active_level_c(new_m);
    require_not_null(new_lvl);
    bool found_floor = false;
    for (size_t i = 0; i < new_lvl->layers.len; ++i) {
        if (str_eq(strbuf_str(&new_lvl->layers.v[i].name), str_lit("Floor")))
            found_floor = true;
    }
    expect(found_floor);
    expect_eq(hist_count(session_hist()), 1U);
    expect(!hist_can_undo(session_hist()));
    expect(!lyr_in->was_focused);
    expect_null(ui_focus_element());

    panels_test_end();
}

static void t_drawers_history_scroll_current_into_view(void)
{
    panels_test_begin();
    engine_step();

    struct map *m = session_map();
    struct hist_tree *h = session_hist();
    require_not_null(m);
    require_not_null(h);

    map_id lyr0 = m->levels.v[0].layers.v[0].id;
    for (int i = 0; i < 60; ++i)
        require(session_set_layer_visible(lyr0, (i & 1) != 0));
    hist_id tip_id = hist_current(h);
    for (int i = 0; i < 50; ++i)
        session_undo();

    hist_id cur_id = hist_current(h);
    char cur_elem[32] = {0};
    snprintf(cur_elem, sizeof(cur_elem), "hist_node.%llu", (unsigned long long) cur_id);

    // 1. On first open, current_row below the initial viewport scrolls into view.
    panels_test_press_key('h', ev_mods_nil);
    engine_step();
    struct rect cur_r = chrome_elem_rect(chrome_view_history, make_str_cstr(cur_elem));
    expect_gt(cur_r.w, 0);
    expect_eq(cur_r.h, ui_row_h);

    // 2. While open, jump to top tip, grow the tree, then undo past the viewport -> scrolls into view.
    session_jump_hist(tip_id);
    engine_step();
    expect(rect_is_nil(chrome_elem_rect(chrome_view_history, make_str_cstr(cur_elem))));
    expect_eq(chrome_elem_rect(chrome_view_history, str_lit("hist_row.0")).h, ui_row_h);

    for (int i = 0; i < 40; ++i)
        require(session_set_layer_visible(lyr0, (i & 1) != 0));
    for (int i = 0; i < 60; ++i)
        session_undo();
    engine_step();

    cur_id = hist_current(h);
    snprintf(cur_elem, sizeof(cur_elem), "hist_node.%llu", (unsigned long long) cur_id);
    cur_r = chrome_elem_rect(chrome_view_history, make_str_cstr(cur_elem));
    expect_gt(cur_r.w, 0);
    expect_eq(cur_r.h, ui_row_h);

    panels_test_end();
}

static void t_drawers_scene_floor_audition(void)
{
    panels_test_begin();
    locus_cleanup(assets_test_fixture_close) struct assets_test_fixture f = {0};
    assets_test_fixture_build(&f);

    // Add a second floor texture so we can audition & arrow-step between two floors.
    locus_cleanup(image_buf_free) struct image_buf png_wood =
            assets_test_encode_png(128, 128, make_rgba(140, 100, 70, 255));
    require(png_wood.data != nullptr);
    assets_test_write_img(test_loc_here(), strbuf_str(&f.root_main),
            "textures/terrain/wood_floor.png", &png_wood);
    assets_test_inject_fixture(&f, nullptr);
    engine_step();

    panels_test_press_key('y', ev_mods_nil);
    engine_step();
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_scene);

    struct map *m = session_map();
    struct hist_tree *h = session_hist();
    require_not_null(m);
    require_not_null(h);
    map_id lvl1 = m->active_level;
    size_t h0 = hist_count(h);

    // 1. Start picking on a Transparent level: amber pick banner visible, Apply disabled.
    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lvl_bg_pick");
    expect_eq(session_picking_level_bg(), lvl1);
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_assets);
    expect(session_pick_active());
    expect(ui_scope_is_active(chrome_scope_editor_pick));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("assets_pick_target"))));
    struct ui_button *apply_btn = (struct ui_button *) drawers_widget(chrome_view_assets, "assets_pick_apply");
    struct chrome_asset_slot *slot = (struct chrome_asset_slot *) drawers_widget(chrome_view_scene, "scene_lvl_bg_pick");
    require_not_null(apply_btn);
    require_not_null(slot);
    expect(apply_btn->w.disabled);
    expect_eq(slot->mode, chrome_asset_slot_picking);

    // 2. Single-click tile 0: previews live WITHOUT closing Assets or mutating map/history.
    struct ui_tile_grid *agrid = (struct ui_tile_grid *) drawers_widget(chrome_view_assets, "assets_grid");
    require_not_null(agrid);
    require(expect_ge(agrid->count, 2U));
    struct rect tile0 = ui_tile_grid_tile_rect(agrid, 0);
    drawers_click_pos(make_pos(tile0.x + tile0.w / 2, tile0.y + tile0.h / 2));

    expect_eq(session_picking_level_bg(), lvl1);
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_assets);
    expect(!apply_btn->w.disabled);
    expect(strbuf_empty(&map_level_c(m, lvl1)->bg.asset.uri));
    expect_eq(hist_count(h), h0);

    struct session_pick_preview prev = {0};
    expect(session_pick_level_bg_preview(lvl1, &prev));
    expect(prev.has_asset);
    asset_id first_id = prev.asset_id;
    expect_ne(first_id, asset_id_nil);

    // Scale/Tint controls appear live on a Transparent level while auditioning.
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_scene, str_lit("scene_lvl_bg_scale"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_scene, str_lit("scene_lvl_bg_tint"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_scene, str_lit("scene_lvl_blur_below"))));

    // Floating hover preview popover is suppressed while auditioning, tooltip is set instead.
    ev_inject_mouse(make_pos(tile0.x + tile0.w / 2, tile0.y + tile0.h / 2), true);
    engine_step();
    expect(rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("preview_popover"))));
    expect(ui_tooltip_active());

    // 3. Arrow key steps to the second floor and updates preview live.
    panels_test_press_key(ev_key_right, ev_mods_nil);
    expect(session_pick_level_bg_preview(lvl1, &prev));
    expect_ne(prev.asset_id, first_id);
    asset_id second_id = prev.asset_id;

    // 4. Draft Scale edit updates preview WITHOUT mutating map or history.
    struct rect sc_r = chrome_elem_rect(chrome_view_scene, str_lit("scene_lvl_bg_scale"));
    ev_inject_mouse(make_pos(sc_r.x + 8, sc_r.y + sc_r.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(make_pos(sc_r.x + sc_r.w - 8, sc_r.y + sc_r.h / 2), true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect(session_pick_level_bg_preview(lvl1, &prev));
    expect_gt(prev.scale, 1.0);
    expect_near(map_level_c(m, lvl1)->bg.scale, 1.0, 1e-6);
    expect_eq(hist_count(h), h0);

    // 5. Esc in Assets search blurs search first; second Esc cancels & reverts cleanly.
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_search");
    expect(ui_focus_is_text_input());
    panels_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!ui_focus_is_text_input());
    expect_eq(session_picking_level_bg(), lvl1);

    panels_test_press_key(ev_key_escape, ev_mods_nil);
    expect_eq(session_picking_level_bg(), map_id_nil);
    expect(!session_pick_active());
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_nil);
    expect(strbuf_empty(&map_level_c(m, lvl1)->bg.asset.uri));
    expect_near(map_level_c(m, lvl1)->bg.scale, 1.0, 1e-6);
    expect_eq(hist_count(h), h0);
    expect_eq(slot->mode, chrome_asset_slot_idle);

    // 6. Audition + draft scale + click Apply commits floor & scale as 1 single undo step.
    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lvl_bg_pick");
    tile0 = ui_tile_grid_tile_rect(agrid, 0);
    drawers_click_pos(make_pos(tile0.x + tile0.w / 2, tile0.y + tile0.h / 2));
    sc_r = chrome_elem_rect(chrome_view_scene, str_lit("scene_lvl_bg_scale"));
    ev_inject_mouse(make_pos(sc_r.x + 8, sc_r.y + sc_r.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(make_pos(sc_r.x + sc_r.w - 8, sc_r.y + sc_r.h / 2), true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();

    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_pick_apply");
    expect_eq(session_picking_level_bg(), map_id_nil);
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_nil);
    expect(!strbuf_empty(&map_level_c(m, lvl1)->bg.asset.uri));
    expect_gt(map_level_c(m, lvl1)->bg.scale, 1.0);
    expect_eq(hist_count(h), h0 + 1U);

    // Ctrl+Z undoes BOTH floor and scale in 1 step; Ctrl+Y restores both.
    panels_test_press_key('z', ev_mods_ctrl);
    engine_step();
    expect(strbuf_empty(&map_level_c(m, lvl1)->bg.asset.uri));
    expect_near(map_level_c(m, lvl1)->bg.scale, 1.0, 1e-6);
    panels_test_press_key('y', ev_mods_ctrl);
    engine_step();
    expect(!strbuf_empty(&map_level_c(m, lvl1)->bg.asset.uri));
    expect_gt(map_level_c(m, lvl1)->bg.scale, 1.0);

    // 7. Re-picking pre-selects current floor; implicit exits (Cancel, X, tool switch) revert.
    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lvl_bg_pick");
    expect_eq(ui_tile_grid_selected(agrid), first_id);
    struct rect tile1 = ui_tile_grid_tile_rect(agrid, 1);
    drawers_click_pos(make_pos(tile1.x + tile1.w / 2, tile1.y + tile1.h / 2));
    expect(session_pick_level_bg_preview(lvl1, &prev));
    expect_eq(prev.asset_id, second_id);

    // Switching to Brush tool (B) reverts unconfirmed pick and switches Assets to "brush" context.
    panels_test_press_key('b', ev_mods_nil);
    engine_step();
    expect_eq(session_picking_level_bg(), map_id_nil);
    expect(!session_pick_active());
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_assets);
    expect_eq(session_assets_ctx(), session_assets_ctx_brush);
    expect_eq(assets_uri_id(strbuf_str(&map_level_c(m, lvl1)->bg.asset.uri)), first_id);

    // 8. Clicking Cancel while on Brush restores Assets back to Brush context (stays open!).
    panels_test_press_key('y', ev_mods_nil);
    engine_step();
    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lvl_bg_pick");
    expect_eq(session_assets_ctx(), session_assets_ctx_level_bg);
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_pick_cancel");
    expect_eq(session_picking_level_bg(), map_id_nil);
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_assets);
    expect_eq(session_assets_ctx(), session_assets_ctx_brush);

    // 9. Enter on unfocused canvas applies the previewed floor.
    panels_test_press_key('v', ev_mods_nil);
    panels_test_press_key('y', ev_mods_nil);
    engine_step();
    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lvl_bg_pick");
    tile1 = ui_tile_grid_tile_rect(agrid, 1);
    drawers_click_pos(make_pos(tile1.x + tile1.w / 2, tile1.y + tile1.h / 2));
    panels_test_click_elem(test_loc_here(), chrome_view_editor, "canvas");
    panels_test_press_key(ev_key_return, ev_mods_nil);
    expect_eq(session_picking_level_bg(), map_id_nil);
    expect_eq(assets_uri_id(strbuf_str(&map_level_c(m, lvl1)->bg.asset.uri)), second_id);

    // 10. Double-click on a tile commits directly; Clear (x) during pick cancels & clears floor.
    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lvl_bg_pick");
    tile0 = ui_tile_grid_tile_rect(agrid, 0);
    struct pos t0_mid = make_pos(tile0.x + tile0.w / 2, tile0.y + tile0.h / 2);
    drawers_click_pos(t0_mid);
    drawers_click_pos(t0_mid);
    expect_eq(session_picking_level_bg(), map_id_nil);
    expect_eq(assets_uri_id(strbuf_str(&map_level_c(m, lvl1)->bg.asset.uri)), first_id);

    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lvl_bg_pick");
    expect(session_pick_active());
    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lvl_bg_clear");
    expect_eq(session_picking_level_bg(), map_id_nil);
    expect(!session_pick_active());
    expect(strbuf_empty(&map_level_c(m, lvl1)->bg.asset.uri));

    panels_test_check_state(test_loc_here());
    panels_test_end();
}


// -----------------------------------------------------------------------------
// Tab-cycling smoke test across all panels drawers & modals
// -----------------------------------------------------------------------------

static void drawers_focus_panel_title(struct test_loc loc, enum chrome_view view)
{
    test_scope_push(loc, "focus_panel=%s", chrome_view_str(view));
    struct rect pr = chrome_elem_rect(view, str_lit("panel"));
    require(expect_gt(pr.w, 0));
    require(expect_gt(pr.h, 0));
    drawers_click_pos(make_pos(pr.x + 16, pr.y + 12));
    require_not_null(ui_focus_panel());
    test_scope_pop();
}

static void drawers_check_tab_cycle(
        struct test_loc loc, const char *label, size_t min_expected)
{
    test_scope_push(loc, "tab_cycle=%s", label);
    struct ui_panel *fp = ui_focus_panel();
    require_not_null(fp);
    expect(fp->visible);

    if (!ui_focus_element())
        panels_test_press_key(ev_key_tab, ev_mods_nil);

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
        panels_test_press_key(ev_key_tab, ev_mods_nil);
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

    for (size_t k = 0; k < fwd.len; ++k) {
        panels_test_press_key(ev_key_tab, ev_mods_shift);
        expect_eq(ui_focus_panel(), fp);
        expect_eq(ui_focus_element(), fwd.v[fwd.len - 1U - k]);
    }

    test_scope_pop();
}

static void t_drawers_tab_cycle_smoke(void)
{
    panels_test_begin();
    engine_step();
    expect(session_set_map_name(str_lit("Tab Smoke Map")));
    engine_step();

    // All dockable drawers.
    static const struct { enum chrome_view view; const char *name; size_t min_n; } drawers[] = {
        { chrome_view_map,      "map",      8 },
        { chrome_view_scene,    "scene",    6 },
        { chrome_view_history,  "history",  3 },
        { chrome_view_assets,   "assets",   8 },
        { chrome_view_showcase, "showcase", 8 },
    };
    for (size_t i = 0; i < array_len(drawers); ++i) {
        chrome_show(drawers[i].view);
        engine_step();
        drawers_focus_panel_title(test_loc_here(), drawers[i].view);
        drawers_check_tab_cycle(test_loc_here(), drawers[i].name, drawers[i].min_n);
        chrome_hide(drawers[i].view);
        engine_step();
    }

    // New Map modal: Print mode and Grid mode.
    chrome_show(chrome_view_new_map);
    engine_step();
    require(expect(ui_overlay_has_modal()));
    drawers_check_tab_cycle(test_loc_here(), "new_map.print", 8);
    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_mode_grid");
    drawers_check_tab_cycle(test_loc_here(), "new_map.grid", 8);
    panels_test_press_key(ev_key_escape, ev_mods_nil);
    require(expect(!ui_overlay_has_modal()));

    // Preferences modal: General, Map Presets, Default Layers, and Lighting Presets tabs.
    chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_general);
    engine_step();
    require(expect(ui_overlay_has_modal()));
    drawers_check_tab_cycle(test_loc_here(), "prefs.general", 6);
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_tab_presets");
    drawers_check_tab_cycle(test_loc_here(), "prefs.presets", 5);
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_tab_layers");
    drawers_check_tab_cycle(test_loc_here(), "prefs.layers", 5);
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_tab_lights");
    drawers_check_tab_cycle(test_loc_here(), "prefs.lights", 5);
    panels_test_press_key(ev_key_escape, ev_mods_nil);
    require(expect(!ui_overlay_has_modal()));

    // Shortcuts modal.
    chrome_show(chrome_view_shortcuts);
    engine_step();
    require(expect(ui_overlay_has_modal()));
    drawers_check_tab_cycle(test_loc_here(), "shortcuts", 2);
    panels_test_press_key(ev_key_escape, ev_mods_nil);
    require(expect(!ui_overlay_has_modal()));

    panels_test_check_state(test_loc_here());
    panels_test_end();
}


static void t_drawers_scene_missing_assets_banner(void)
{
    panels_test_begin();
    engine_step();

    panels_test_press_key('y', ev_mods_nil);
    engine_step();
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_scene);

    // Hidden when no missing assets exist.
    expect(rect_is_nil(chrome_elem_rect(chrome_view_scene, str_lit("scene_missing_sec"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_scene, str_lit("scene_missing_list"))));

    // Add entities with missing assets.
    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    struct map_object obj = map_object_default();
    obj.pos = make_pt(4.0, 4.0);
    map_asset_ref_set(&obj.asset, str_lit("fs:lost/missing_chair.png"), 64, 64);
    map_id obj_id = session_add_object(lvl->active_layer, &obj);
    map_object_free(&obj);
    require(expect_ne(obj_id, map_id_nil));

    struct map_path p = map_path_default();
    arr_push(&p.curve.pts, ((struct map_curve_pt) { .pos = make_pt(1.0, 1.0) }));
    arr_push(&p.curve.pts, ((struct map_curve_pt) { .pos = make_pt(3.0, 1.0) }));
    arr_resize(&p.curve.segs, 2);
    map_asset_ref_set(&p.style.asset, str_lit("fs:lost/missing_road.png"), 128, 64);
    map_id path_id = session_add_path(lvl->active_layer, &p);
    map_path_free(&p);
    require(expect_ne(path_id, map_id_nil));

    engine_step();
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_scene, str_lit("scene_missing_sec"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_scene, str_lit("scene_missing_summary"))));
    struct rect list_r = chrome_elem_rect(chrome_view_scene, str_lit("scene_missing_list"));
    expect(!rect_is_nil(list_r));

    // Switch to another tool, then click row 0 ("missing_chair.png") -> selects obj_id + Select tool.
    chrome_workspace_set_tool(session_tool_object, false);
    engine_step();
    drawers_click_pos(make_pos(list_r.x + 24, list_r.y + ui_pad_well.h + ui_row_h / 2));
    expect_eq(session_tool(), session_tool_select);
    require(expect_eq(session_select_count(), 1U));
    expect_eq(session_select_ids()[0], obj_id);

    // Collapsing section hides list; expanding reveals it again.
    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_missing_sec");
    expect(rect_is_nil(chrome_elem_rect(chrome_view_scene, str_lit("scene_missing_list"))));
    panels_test_click_elem(test_loc_here(), chrome_view_scene, "scene_missing_sec");
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_scene, str_lit("scene_missing_list"))));

    // Deleting missing entities automatically hides the banner.
    const map_id del_ids[2] = { obj_id, path_id };
    expect(session_del_entities(del_ids, 2));
    engine_step();
    expect(rect_is_nil(chrome_elem_rect(chrome_view_scene, str_lit("scene_missing_sec"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_scene, str_lit("scene_missing_list"))));

    panels_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case drawers_tests[] = {
    test_case(drawers_map_grid_and_resize),
    test_case(drawers_scene_levels_and_layers),
    test_case(drawers_scene_floor_audition),
    test_case(drawers_scene_missing_assets_banner),
    test_case(drawers_history_branching_and_bookmarks),
    test_case(drawers_headless_render_smoke),
    test_case(drawers_map_regressions),
    test_case(drawers_scene_regressions),
    test_case(drawers_scene_new_map_stale_rename),
    test_case(drawers_history_deep_and_menu),
    test_case(drawers_history_scroll_current_into_view),
    test_case(drawers_tab_cycle_smoke),
};
