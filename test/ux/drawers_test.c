/* drawers_test.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void drawers_type_str(const char *s)
{
    for (const unsigned char *p = (const unsigned char *) s; *p; ++p)
        ev_inject_text((uint32_t) *p);
    engine_step();
}

static void drawers_replace_input(enum ux_view view, const char *elem, const char *text)
{
    ux_test_click_elem(test_loc_here(), view, elem);
    ux_test_press_key('a', ev_mods_ctrl);
    drawers_type_str(text);
}

static void drawers_pick_dropdown(
        struct test_loc loc, enum ux_view view, const char *elem, size_t item_ix)
{
    test_scope_push(loc, "dd=%s.%s[%zu]", ux_view_str(view), elem, item_ix);
    ux_test_click_elem(loc, view, elem);
    struct rect mr = ux_elem_rect(view, str_lit("menu"));
    require(expect_gt(mr.w, 0));
    unit y = mr.y + ui_st.menu.pad.h + (unit) item_ix * ui_st.menu.row_h + ui_st.menu.row_h / 2;
    ev_inject_mouse(make_pos(mr.x + mr.w / 2, y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    test_scope_pop();
}

static struct ui_widget *drawers_widget(enum ux_view view, const char *id)
{
    ux_test_click_elem(test_loc_here(), view, "panel");
    struct ui_panel *p = ui_focus_panel();
    if (!p) return nullptr;
    return ui_layout_find_id(&p->layout, make_str_cstr(id));
}


// -----------------------------------------------------------------------------
// Map (M) drawer
// -----------------------------------------------------------------------------

static void t_drawers_map_grid_and_resize(void)
{
    ux_test_begin();
    engine_step();

    ux_test_press_key('m', ev_mods_nil);
    engine_step();
    expect_eq(ux_slot(ux_slot_left), ux_view_map);

    struct map *m = ux_editor_map();
    require_not_null(m);
    struct ui_panel *mp = ui_focus_panel();
    require_not_null(mp);

    // Rename map on Return.
    drawers_replace_input(ux_view_map, "map_name", "Sunken Crypt");
    ux_test_press_key(ev_key_return, ev_mods_nil);
    expect_str_eq(strbuf_cstr(&m->name), "Sunken Crypt");

    // Invalid crop disables Apply and sets error preview; Reset restores deltas to 0.
    uint32_t w0 = m->grid.w, h0 = m->grid.h;
    drawers_replace_input(ux_view_map, "map_d_left", "-100");
    struct ui_button *btn_apply = (struct ui_button *) ui_layout_find_id(&mp->layout, str_lit("map_resize_apply"));
    struct ui_label *lbl_prev = (struct ui_label *) ui_layout_find_id(&mp->layout, str_lit("map_resize_preview"));
    require_not_null(btn_apply);
    require_not_null(lbl_prev);
    expect(btn_apply->w.disabled);
    expect_eq(lbl_prev->s, &ui_st.label.error);
    ux_test_click_elem(test_loc_here(), ux_view_map, "map_resize_apply");
    expect_eq(m->grid.w, w0);

    ux_test_click_elem(test_loc_here(), ux_view_map, "map_resize_reset");
    expect_eq(lbl_prev->s, &ui_st.label.mono_sm);

    // Valid 4-edge expand updates dimensions and resets deltas to 0.
    drawers_replace_input(ux_view_map, "map_d_left", "2");
    drawers_replace_input(ux_view_map, "map_d_top", "1");
    drawers_replace_input(ux_view_map, "map_d_right", "3");
    drawers_replace_input(ux_view_map, "map_d_bottom", "4");
    expect(!btn_apply->w.disabled);
    ux_test_click_elem(test_loc_here(), ux_view_map, "map_resize_apply");
    expect_eq(m->grid.w, w0 + 5U);
    expect_eq(m->grid.h, h0 + 5U);
    expect(btn_apply->w.disabled);
    expect(map_validate(m));
    struct ui_label *lbl_sum = (struct ui_label *) ui_layout_find_id(&mp->layout, str_lit("map_summary"));
    require_not_null(lbl_sum);
    char exp_sum[32] = {0};
    snprintf(exp_sum, sizeof(exp_sum), "%u \xc3\x97 %u", w0 + 5U, h0 + 5U);
    expect_not_null(strstr(ui_str_str(&lbl_sum->str).str, exp_sum));
    ux_test_check_state(test_loc_here());

    // Switch Square -> Hex (Pointy): map_snap_div hides and map_hex_* show.
    expect(!rect_is_nil(ux_elem_rect(ux_view_map, str_lit("map_snap_div"))));
    expect(rect_is_nil(ux_elem_rect(ux_view_map, str_lit("map_hex_center"))));

    drawers_pick_dropdown(test_loc_here(), ux_view_map, "map_grid_kind", 1);
    expect_eq(m->grid.kind, map_grid_hex_pointy);
    expect(rect_is_nil(ux_elem_rect(ux_view_map, str_lit("map_snap_div"))));
    expect(!rect_is_nil(ux_elem_rect(ux_view_map, str_lit("map_hex_center"))));
    expect(!rect_is_nil(ux_elem_rect(ux_view_map, str_lit("map_hex_vertex"))));
    expect(!rect_is_nil(ux_elem_rect(ux_view_map, str_lit("map_hex_edge"))));

    ux_test_click_elem(test_loc_here(), ux_view_map, "map_hex_vertex");
    expect(!(m->grid.hex_snap & map_hex_snap_vertex));

    // Switch back to Square and set snap division 1/2.
    drawers_pick_dropdown(test_loc_here(), ux_view_map, "map_grid_kind", 0);
    expect_eq(m->grid.kind, map_grid_square);
    expect(!rect_is_nil(ux_elem_rect(ux_view_map, str_lit("map_snap_div"))));
    expect(rect_is_nil(ux_elem_rect(ux_view_map, str_lit("map_hex_center"))));
    drawers_pick_dropdown(test_loc_here(), ux_view_map, "map_snap_div", 1);
    expect_eq(m->grid.snap_div, map_snap_half);

    // PPI, unit, cell scale, cell size 0.5", line style, Show Grid, color popover.
    drawers_replace_input(ux_view_map, "map_ppi", "150");
    ux_test_press_key(ev_key_return, ev_mods_nil);
    expect_eq(m->grid.ppi, 150U);

    drawers_pick_dropdown(test_loc_here(), ux_view_map, "map_unit", 1); // m
    expect_eq(m->grid.unit, map_unit_m);

    drawers_replace_input(ux_view_map, "map_cell_scale", "2.5");
    ux_test_press_key(ev_key_return, ev_mods_nil);
    expect_near(m->grid.cell_scale, 2.5, 1e-6);

    ux_test_click_elem(test_loc_here(), ux_view_map, "map_cell_in_half");
    expect_near(m->grid.cell_in, 0.5, 1e-6);

    drawers_pick_dropdown(test_loc_here(), ux_view_map, "map_line_style", 1); // Dashed
    expect_eq(m->grid.line, map_grid_line_dashed);

    ux_test_click_elem(test_loc_here(), ux_view_map, "map_grid_visible");
    expect(!m->grid.visible);

    ux_test_click_elem(test_loc_here(), ux_view_map, "color_swatch");
    expect(!rect_is_nil(ux_elem_rect(ux_view_map, str_lit("color_popover"))));
    ux_test_press_key(ev_key_escape, ev_mods_nil);
    expect(rect_is_nil(ux_elem_rect(ux_view_map, str_lit("color_popover"))));

    // Ctrl+Z / Ctrl+Y syncs widgets cleanly.
    ux_test_press_key('z', ev_mods_ctrl);
    engine_step();
    expect(m->grid.visible);
    struct ui_checkbox *cb_vis = (struct ui_checkbox *) ui_layout_find_id(&mp->layout, str_lit("map_grid_visible"));
    require_not_null(cb_vis);
    expect(ui_checkbox_checked(cb_vis));

    ux_test_press_key('y', ev_mods_ctrl);
    engine_step();
    expect(!m->grid.visible);
    expect(!ui_checkbox_checked(cb_vis));

    ux_test_end();
}


// -----------------------------------------------------------------------------
// Scene (Y) drawer
// -----------------------------------------------------------------------------

static void t_drawers_scene_levels_and_layers(void)
{
    ux_test_begin();
    locus_cleanup(assets_test_fixture_close) struct assets_test_fixture f = {0};
    assets_test_fixture_build(&f);
    assets_test_inject_fixture(&f, nullptr);
    engine_step();

    ux_test_press_key('y', ev_mods_nil);
    engine_step();
    expect_eq(ux_slot(ux_slot_left), ux_view_scene);

    struct map *m = ux_editor_map();
    require_not_null(m);
    struct ui_panel *sp = ui_focus_panel();
    require_not_null(sp);

    // Levels CRUD: initial 1 level disables del and blur_below.
    struct ui_button *lvl_del = (struct ui_button *) ui_layout_find_id(&sp->layout, str_lit("scene_lvl_del"));
    struct ui_checkbox *blur_cb = (struct ui_checkbox *) ui_layout_find_id(&sp->layout, str_lit("scene_lvl_blur_below"));
    require_not_null(lvl_del);
    require_not_null(blur_cb);
    expect(lvl_del->w.disabled);
    expect(blur_cb->w.disabled);

    ux_test_click_elem(test_loc_here(), ux_view_scene, "scene_lvl_add");
    expect_eq(m->levels.len, 2U);
    map_id lvl2_id = m->active_level;
    expect(!lvl_del->w.disabled);
    expect(!blur_cb->w.disabled);

    ux_test_click_elem(test_loc_here(), ux_view_scene, "scene_lvl_blur_below");
    expect(map_level_c(m, lvl2_id)->bg.blur_below);

    drawers_replace_input(ux_view_scene, "scene_lvl_name", "Upper");
    ux_test_press_key(ev_key_return, ev_mods_nil);
    expect_str_eq(strbuf_cstr(&map_level_c(m, lvl2_id)->name), "Upper");

    ux_test_click_elem(test_loc_here(), ux_view_scene, "scene_lvl_down");
    expect_eq(m->levels.v[0].id, lvl2_id);
    ux_test_click_elem(test_loc_here(), ux_view_scene, "scene_lvl_up");
    expect_eq(m->levels.v[1].id, lvl2_id);

    // Pick Floor opens Assets in "level_bg" context and shows scale/tint on pick.
    ux_test_click_elem(test_loc_here(), ux_view_scene, "scene_lvl_bg_pick");
    expect_eq(ux_editor_picking_level_bg(), lvl2_id);
    expect_eq(ux_slot(ux_slot_right), ux_view_assets);
    expect_str_eq(ux_assets_context().str, "level_bg");

    struct ui_tile_grid *agrid = (struct ui_tile_grid *) drawers_widget(ux_view_assets, "assets_grid");
    require_not_null(agrid);
    require(expect_ge(agrid->count, 1U));
    struct rect tile0 = ui_tile_grid_tile_rect(agrid, 0);
    ev_inject_mouse(make_pos(tile0.x + tile0.w / 2, tile0.y + tile0.h / 2), true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    ev_inject_button_clicks(ev_button_left, ev_state_up, ev_mods_nil, 2);
    engine_step();
    expect_eq(ux_editor_picking_level_bg(), map_id_nil);
    expect(!strbuf_empty(&map_level_c(m, lvl2_id)->bg.asset.uri));
    expect(!rect_is_nil(ux_elem_rect(ux_view_scene, str_lit("scene_lvl_bg_scale"))));
    expect(!rect_is_nil(ux_elem_rect(ux_view_scene, str_lit("scene_lvl_bg_tint"))));
    expect(rect_is_nil(ux_elem_rect(ux_view_scene, str_lit("scene_lvl_blur_below"))));
    ux_test_check_state(test_loc_here());

    struct rect bg_sc_r = ux_elem_rect(ux_view_scene, str_lit("scene_lvl_bg_scale"));
    ev_inject_mouse(make_pos(bg_sc_r.x + 8, bg_sc_r.y + bg_sc_r.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(make_pos(bg_sc_r.x + bg_sc_r.w - 8, bg_sc_r.y + bg_sc_r.h / 2), true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_gt(map_level_c(m, lvl2_id)->bg.scale, 1.0);

    ux_test_click_elem(test_loc_here(), ux_view_scene, "scene_lvl_bg_clear");
    expect(strbuf_empty(&map_level_c(m, lvl2_id)->bg.asset.uri));
    expect(!rect_is_nil(ux_elem_rect(ux_view_scene, str_lit("scene_lvl_blur_below"))));

    ux_test_click_elem(test_loc_here(), ux_view_scene, "scene_lvl_del");
    expect_eq(m->levels.len, 1U);

    // Outliner tree: virtual Areas group + Ctrl+F filter.
    struct ui_tree *tree = (struct ui_tree *) ui_layout_find_id(&sp->layout, str_lit("scene_tree"));
    require_not_null(tree);
    require(expect_ge(tree->nodes.len, 1U));
    expect_str_eq(strbuf_cstr(&tree->nodes.v[0].str), "Areas (0)");
    expect_eq(tree->nodes.v[0].icon, icon_polygon);
    uint64_t areas_user = tree->nodes.v[0].user;

    size_t full_nodes = tree->nodes.len;
    ux_test_click_elem(test_loc_here(), ux_view_scene, "panel");
    ux_test_press_key('f', ev_mods_ctrl);
    struct ui_input *flt = (struct ui_input *) ui_layout_find_id(&sp->layout, str_lit("scene_filter"));
    require_not_null(flt);
    expect_eq(ui_focus_element(), &flt->w);
    drawers_type_str("walls");
    expect_lt(tree->nodes.len, full_nodes);
    expect_ne(ui_tree_user(tree, areas_user), ui_tree_node_nil);

    ux_test_press_key('a', ev_mods_ctrl);
    ux_test_press_key(ev_key_backspace, ev_mods_nil);
    expect_eq(tree->nodes.len, full_nodes);

    // Layers CRUD + properties (height infinity toggle, slot, visible/locked/print).
    const struct map_level *lvl = map_active_level_c(m);
    size_t lyr_n0 = lvl->layers.len;
    ux_test_click_elem(test_loc_here(), ux_view_scene, "scene_lyr_add");
    expect_eq(lvl->layers.len, lyr_n0 + 1U);
    map_id added_lyr = lvl->active_layer;
    size_t add_ix = map_layer_index(lvl, added_lyr);
    require(add_ix > 0 && add_ix < lvl->layers.len);

    drawers_replace_input(ux_view_scene, "scene_lyr_name", "Secret");
    ux_test_press_key(ev_key_return, ev_mods_nil);
    expect_str_eq(strbuf_cstr(&map_layer_c(m, added_lyr, nullptr)->name), "Secret");

    ux_test_click_elem(test_loc_here(), ux_view_scene, "scene_lyr_down");
    expect_eq(map_layer_index(lvl, added_lyr), add_ix - 1U);
    ux_test_click_elem(test_loc_here(), ux_view_scene, "scene_lyr_up");
    expect_eq(map_layer_index(lvl, added_lyr), add_ix);

    ux_test_click_elem(test_loc_here(), ux_view_scene, "scene_lyr_inf");
    expect(isinf(map_layer_c(m, added_lyr, nullptr)->shadow_h));
    struct ui_slider *sl_h = (struct ui_slider *) ui_layout_find_id(&sp->layout, str_lit("scene_lyr_h"));
    require_not_null(sl_h);
    expect(sl_h->w.disabled);
    ux_test_click_elem(test_loc_here(), ux_view_scene, "scene_lyr_inf");
    expect(!sl_h->w.disabled);
    expect(!isinf(map_layer_c(m, added_lyr, nullptr)->shadow_h));

    drawers_pick_dropdown(test_loc_here(), ux_view_scene, "scene_lyr_slot", 1); // [1]
    expect_eq(map_layer_c(m, added_lyr, nullptr)->slot, 1U);

    ux_test_click_elem(test_loc_here(), ux_view_scene, "scene_lyr_vis");
    ux_test_click_elem(test_loc_here(), ux_view_scene, "scene_lyr_lock");
    ux_test_click_elem(test_loc_here(), ux_view_scene, "scene_lyr_print");
    const struct map_layer *al = map_layer_c(m, added_lyr, nullptr);
    expect(!al->visible);
    expect(al->locked);
    expect(!al->printable);

    ux_test_click_elem(test_loc_here(), ux_view_scene, "scene_lyr_del");
    expect_eq(lvl->layers.len, lyr_n0);

    // Defaults button opens Preferences modal.
    ux_test_click_elem(test_loc_here(), ux_view_scene, "scene_prefs");
    expect(!rect_is_nil(ux_elem_rect(ux_view_editor, str_lit("prefs"))));
    ux_test_press_key(ev_key_escape, ev_mods_nil);
    expect(rect_is_nil(ux_elem_rect(ux_view_editor, str_lit("prefs"))));

    ux_test_end();
}


// -----------------------------------------------------------------------------
// History (H) drawer
// -----------------------------------------------------------------------------

static void t_drawers_history_branching_and_bookmarks(void)
{
    ux_test_begin();
    engine_step();

    struct map *m = ux_editor_map();
    struct hist_tree *h = ux_editor_hist();
    require_not_null(m);
    require_not_null(h);

    expect(ux_editor_set_map_name(str_lit("Keep A")));
    map_id lvl2 = ux_editor_add_level(str_lit("L2"), 1);
    require(lvl2 != map_id_nil);
    expect(ux_editor_rename_level(lvl2, str_lit("Roof")));
    expect(ux_editor_set_layer_visible(m->levels.v[0].layers.v[0].id, false));
    hist_id branch_a_tip = hist_current(h);

    // Undo 2 steps and create a diverging branch ("Attic").
    ux_editor_undo();
    ux_editor_undo();
    expect(ux_editor_rename_level(lvl2, str_lit("Attic")));
    hist_id attic_id = hist_current(h);

    // Open History (H) drawer.
    ux_test_press_key('h', ev_mods_nil);
    engine_step();
    expect_eq(ux_slot(ux_slot_left), ux_view_history);

    struct ui_panel *hp = ui_focus_panel();
    require_not_null(hp);
    struct ui_input *bm_in = (struct ui_input *) ui_layout_find_id(&hp->layout, str_lit("hist_bm_input"));
    require_not_null(bm_in);

    // Verify graph exposes hist_graph and rows including branch_a_tip (on alternate lane).
    char node_elem[32] = {0};
    snprintf(node_elem, sizeof(node_elem), "hist_node.%llu", (unsigned long long) branch_a_tip);
    struct rect alt_r = ux_elem_rect(ux_view_history, make_str_cstr(node_elem));
    expect_gt(alt_r.w, 0);
    expect_gt(alt_r.h, 0);

    size_t alt_row = SIZE_MAX;
    locus_cleanup(arr_cleanup) ui_id_arr ids = {0};
    ux_elem_list(ux_view_history, &ids);
    size_t row_count = 0;
    for (size_t i = 0; i < ids.len; ++i) {
        if (strncmp(ids.v[i], "hist_row.", 9) != 0) continue;
        row_count++;
        if (rect_eq(ux_elem_rect(ux_view_history, make_str_cstr(ids.v[i])), alt_r))
            alt_row = (size_t) strtoull(ids.v[i] + 9, nullptr, 10);
    }
    expect_ge(row_count, 5U);
    require(alt_row != SIZE_MAX);

    // Bookmarks section starts hidden when 0 bookmarks.
    expect(rect_is_nil(ux_elem_rect(ux_view_history, str_lit("hist_bm_sec"))));
    expect(rect_is_nil(ux_elem_rect(ux_view_history, str_lit("hist_bookmarks"))));

    // Ctrl+B focuses hist_bm_input; adding a bookmark reveals Bookmarks section.
    ux_test_press_key('b', ev_mods_ctrl);
    expect_eq(ui_focus_element(), &bm_in->w);
    drawers_type_str("attic_bm");
    ux_test_press_key(ev_key_return, ev_mods_nil);
    expect_eq(hist_bookmark_count(h), 1U);
    expect(!rect_is_nil(ux_elem_rect(ux_view_history, str_lit("hist_bm_sec"))));
    expect(!rect_is_nil(ux_elem_rect(ux_view_history, str_lit("hist_bookmarks"))));
    ux_test_check_state(test_loc_here());

    // Click alternate branch row in graph to jump across branches.
    char row_elem[24] = {0};
    snprintf(row_elem, sizeof(row_elem), "hist_row.%zu", alt_row);
    ux_test_click_elem(test_loc_here(), ux_view_history, row_elem);
    expect_str_eq(strbuf_cstr(&map_level_c(m, lvl2)->name), "Roof");
    expect(!m->levels.v[0].layers.v[0].visible);

    // Click bookmark row in hist_bookmarks to jump back to Attic.
    struct rect bm_r = ux_elem_rect(ux_view_history, str_lit("hist_bookmarks"));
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
    expect(rect_is_nil(ux_elem_rect(ux_view_history, str_lit("hist_bm_sec"))));

    // Undo / Redo buttons work and right-click menu opens & closes cleanly.
    ux_test_click_elem(test_loc_here(), ux_view_history, "hist_undo");
    expect_str_eq(strbuf_cstr(&map_level_c(m, lvl2)->name), "L2");
    ux_test_click_elem(test_loc_here(), ux_view_history, "hist_redo");
    expect_str_eq(strbuf_cstr(&map_level_c(m, lvl2)->name), "Attic");

    struct pos rp = {0};
    require(ux_elem_pos(ux_view_history, str_lit("hist_row.0"), &rp));
    ev_inject_mouse(rp, true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    engine_step();
    expect(!rect_is_nil(ux_elem_rect(ux_view_history, str_lit("menu"))));
    ux_test_press_key(ev_key_escape, ev_mods_nil);
    expect(rect_is_nil(ux_elem_rect(ux_view_history, str_lit("menu"))));

    expect(map_validate(m));
    expect(hist_validate(h));

    ux_test_end();
}


// -----------------------------------------------------------------------------
// headless GL render smoke test
// -----------------------------------------------------------------------------

static void t_drawers_headless_render_smoke(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(1024, 720),
        .no_msaa = true,
    })));
    test_stderr_clear();

    struct map *m = ux_editor_map();
    require_not_null(m);
    expect(ux_editor_set_map_name(str_lit("Render Smoke")));
    map_id lvl2 = ux_editor_add_level(str_lit("Upper"), 1);
    require(lvl2 != map_id_nil);
    expect(ux_editor_rename_level(lvl2, str_lit("Roof")));
    ux_editor_undo();
    expect(ux_editor_rename_level(lvl2, str_lit("Attic")));
    ux_editor_add_bookmark(str_lit("branch_tip"));

    ux_test_press_key('m', ev_mods_nil);
    engine_step();
    struct rect map_r = ux_elem_rect(ux_view_map, str_lit("panel"));
    locus_cleanup(image_free) struct image img_map = engine_capture();
    require(!image_is_nil(img_map));
    expect_eq(glad_glGetError(), ux_gl_no_error);

    ux_test_press_key('y', ev_mods_nil);
    engine_step();
    locus_cleanup(image_free) struct image img_scene = engine_capture();
    require(!image_is_nil(img_scene));
    expect_eq(glad_glGetError(), ux_gl_no_error);
    expect(ux_test_rects_differ(&img_map, &img_scene, map_r));

    ux_test_press_key('h', ev_mods_nil);
    engine_step();
    locus_cleanup(image_free) struct image img_hist = engine_capture();
    require(!image_is_nil(img_hist));
    expect_eq(glad_glGetError(), ux_gl_no_error);
    expect(ux_test_rects_differ(&img_scene, &img_hist, map_r));

    ux_test_check_stderr(test_loc_here(), true);
    engine_close();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case drawers_tests[] = {
    test_case(drawers_map_grid_and_resize),
    test_case(drawers_scene_levels_and_layers),
    test_case(drawers_history_branching_and_bookmarks),
    test_case(drawers_headless_render_smoke),
};
