/* chrome_test.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void chrome_click_pos(struct pos p)
{
    ev_inject_mouse(p, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
}

static void chrome_replace_input(enum ux_view view, const char *elem, const char *text)
{
    ux_test_click_elem(test_loc_here(), view, elem);
    ux_test_press_key('a', ev_mods_ctrl);
    for (size_t i = 0; text[i]; ++i)
        ev_inject_text((uint32_t) (unsigned char) text[i]);
    engine_step();
}

static struct ui_panel *chrome_panel(enum ux_view view)
{
    (void) view;
    return ui_focus_panel();
}


// -----------------------------------------------------------------------------
// ux_rail
// -----------------------------------------------------------------------------

static void t_chrome_rail_menu_tools_and_compact(void)
{
    ux_test_begin();
    engine_step();

    // 1. Locus menu opens anchored to rail.menu; disabled items stay open; Shortcuts opens modal.
    ux_test_click_elem(test_loc_here(), ux_view_rail, "menu");
    struct rect menu_r = ux_elem_rect(ux_view_rail, str_lit("locus_menu"));
    require(expect_gt(menu_r.w, 0));
    expect_eq(menu_r.x, ui_rail_w);

    unit y_open = menu_r.y + ui_st.menu.pad.h + ui_st.menu.row_h + ui_st.menu.row_h / 2;
    chrome_click_pos(make_pos(menu_r.x + menu_r.w / 2, y_open));
    expect(!rect_is_nil(ux_elem_rect(ux_view_rail, str_lit("locus_menu"))));

    unit y_sc = menu_r.y + ui_st.menu.pad.h + 6 * ui_st.menu.row_h + 2 * ui_st.menu.sep_h +
                ui_st.menu.row_h / 2;
    chrome_click_pos(make_pos(menu_r.x + menu_r.w / 2, y_sc));
    expect(rect_is_nil(ux_elem_rect(ux_view_rail, str_lit("locus_menu"))));
    expect(ux_shortcuts_is_open());
    ux_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!ux_shortcuts_is_open());

    // 2. Clicking tool buttons updates active tool, opens/toggles ux_view_tool,
    //    and clears drawer input focus (assets_search).
    ux_test_click_elem(test_loc_here(), ux_view_rail, "tool_wall");
    expect_eq(ux_editor_tool(), ux_tool_wall);
    expect_eq(ux_slot(ux_slot_left), ux_view_tool);
    expect_eq(ux_slot(ux_slot_right), ux_view_assets);

    ux_test_click_elem(test_loc_here(), ux_view_assets, "assets_search");
    expect(ui_focus_is_text_input());

    ux_test_click_elem(test_loc_here(), ux_view_rail, "tool_area");
    expect_eq(ux_editor_tool(), ux_tool_area);
    expect(!ui_focus_is_text_input());

    // Clicking active tool again toggles ux_view_tool closed, then open.
    ux_test_click_elem(test_loc_here(), ux_view_rail, "tool_area");
    expect_eq(ux_slot(ux_slot_left), ux_view_nil);
    ux_test_click_elem(test_loc_here(), ux_view_rail, "tool_area");
    expect_eq(ux_slot(ux_slot_left), ux_view_tool);

    // 3. Bottom drawer_assets button toggles Assets drawer cleanly.
    ux_test_click_elem(test_loc_here(), ux_view_rail, "drawer_assets");
    expect_eq(ux_slot(ux_slot_right), ux_view_nil);
    ux_test_click_elem(test_loc_here(), ux_view_rail, "drawer_assets");
    expect_eq(ux_slot(ux_slot_right), ux_view_assets);

    // 4. Compact height adaptation at 640x400 fits all 14 buttons without clipping.
    engine_test_resize(make_rect(0, 0, 640, 400));
    engine_step();
    struct rect rail_r = ux_elem_rect(ux_view_rail, str_lit("panel"));
    expect_eq(rail_r.h, 400 - ui_status_h);

    static const char *const all_btns[] = {
        "menu", "tool_select", "tool_area", "tool_brush", "tool_path",
        "tool_wall", "tool_portal", "tool_object", "tool_text", "tool_light",
        "drawer_map", "drawer_scene", "drawer_history", "drawer_assets",
    };
    for (size_t i = 0; i < array_len(all_btns); ++i) {
        struct rect br = ux_elem_rect(ux_view_rail, make_str_cstr(all_btns[i]));
        expect_ge(br.h, 20);
        expect_gt(br.w, 0);
        expect_ge(br.y, rail_r.y);
        expect_le(br.y + br.h, rail_r.y + rail_r.h);
    }

    ux_test_end();
}


// -----------------------------------------------------------------------------
// ux_status
// -----------------------------------------------------------------------------

static void t_chrome_status_popovers_hints_log_and_zoom(void)
{
    ux_test_begin();
    engine_step();

    // 1. Level popover: add level 2 ("Upper"), open popover, switch back to L1 & verify close.
    struct map *m = ux_editor_map();
    require_not_null(m);
    map_id lvl1 = m->levels.v[0].id;
    map_id lvl2 = ux_editor_add_level(str_lit("Upper"), 1);
    require(lvl2 != map_id_nil);
    expect_eq(m->active_level, lvl2);
    engine_step();

    ux_test_click_elem(test_loc_here(), ux_view_status, "status_level");
    struct rect lvl_pop = ux_elem_rect(ux_view_status, str_lit("level_popover"));
    require(expect_gt(lvl_pop.w, 0));

    unit y_l1 = lvl_pop.y + ui_pad_menu.h + ui_row_h + ui_row_h / 2;
    chrome_click_pos(make_pos(lvl_pop.x + lvl_pop.w / 2, y_l1));
    expect_eq(m->active_level, lvl1);
    expect(rect_is_nil(ux_elem_rect(ux_view_status, str_lit("level_popover"))));

    // 2. Layer popover: eye/lock keep popover open; row body activates & closes; outside click dismisses.
    const struct map_level *l1 = map_active_level_c(m);
    require_not_null(l1);
    size_t n_layers = l1->layers.len;
    require(expect_ge(n_layers, 3U));
    size_t top_doc_ix = n_layers - 1U;
    size_t second_doc_ix = n_layers - 2U;
    map_id top_layer_id = l1->layers.v[top_doc_ix].id;
    map_id second_layer_id = l1->layers.v[second_doc_ix].id;
    bool orig_vis = l1->layers.v[top_doc_ix].visible;
    bool orig_lock = l1->layers.v[top_doc_ix].locked;

    ux_test_click_elem(test_loc_here(), ux_view_status, "status_layer");
    struct rect lay_pop = ux_elem_rect(ux_view_status, str_lit("layer_popover"));
    require(expect_gt(lay_pop.w, 0));

    unit icon_sz = ui_row_h - 4;
    unit lock_x = lay_pop.x + lay_pop.w - ui_pad_menu.w - ui_gap_sm - icon_sz / 2;
    unit eye_x = lock_x - ui_gap_xs - icon_sz;
    unit row0_y = lay_pop.y + ui_pad_menu.h + ui_row_h / 2;

    chrome_click_pos(make_pos(eye_x, row0_y));
    expect(!rect_is_nil(ux_elem_rect(ux_view_status, str_lit("layer_popover"))));
    expect_eq(map_layer_c(m, top_layer_id, nullptr)->visible, (bool) !orig_vis);

    chrome_click_pos(make_pos(lock_x, row0_y));
    expect(!rect_is_nil(ux_elem_rect(ux_view_status, str_lit("layer_popover"))));
    expect_eq(map_layer_c(m, top_layer_id, nullptr)->locked, (bool) !orig_lock);

    unit row1_y = row0_y + ui_row_h;
    chrome_click_pos(make_pos(lay_pop.x + ui_pad_menu.w + 24, row1_y));
    expect(rect_is_nil(ux_elem_rect(ux_view_status, str_lit("layer_popover"))));
    expect_eq(l1->active_layer, second_layer_id);

    // Outside click dismisses open layer popover without mutating active layer.
    ux_test_click_elem(test_loc_here(), ux_view_status, "status_layer");
    expect(!rect_is_nil(ux_elem_rect(ux_view_status, str_lit("layer_popover"))));
    struct rect canvas = ux_elem_rect(ux_view_editor, str_lit("canvas"));
    chrome_click_pos(make_pos(canvas.x + canvas.w / 2, canvas.y + 40));
    expect(rect_is_nil(ux_elem_rect(ux_view_status, str_lit("layer_popover"))));

    // 3. Live Hints track active tool and ruler scope.
    ux_editor_set_tool(ux_tool_wall, false);
    ui_cmd_t hints[8] = {0};
    size_t nh = ui_cmd_active_hints(hints, array_len(hints));
    expect_ge(nh, 1U);
    expect_eq(hints[0], ux_cmd_wall_hint_draw);

    ux_editor_set_ruler(true);
    nh = ui_cmd_active_hints(hints, array_len(hints));
    expect_ge(nh, 1U);
    expect_eq(hints[0], ux_cmd_ruler_hint_drag);
    ux_editor_set_ruler(false);

    // 4. ux_status_log timed override, wake deadline, click-to-dismiss, and TTL expiration.
    (void) engine_test_take_wake();
    sys_ts t0 = sys_now();
    ux_log(st_warn, "Check layer warning");
    expect(ux_status_log_active());
    sys_ts wake = engine_test_take_wake();
    expect_ge(wake, t0 + 5 * sys_sec);
    ux_test_click_elem(test_loc_here(), ux_view_status, "center");
    expect(!ux_status_log_active());

    ux_status_log_ttl(st_error, str_lit("Brief error"), 25 * sys_msec);
    expect(ux_status_log_active());
    sys_sleep_until(sys_now() + 35 * sys_msec);
    engine_step();
    expect(!ux_status_log_active());

    // 5. Zoom menu selection.
    ux_test_click_elem(test_loc_here(), ux_view_status, "status_zoom");
    struct rect zm = ux_elem_rect(ux_view_status, str_lit("menu"));
    require(expect_gt(zm.w, 0));
    unit y_200 = zm.y + ui_st.menu.pad.h + 4 * ui_st.menu.row_h + ui_st.menu.sep_h +
                 ui_st.menu.row_h / 2;
    chrome_click_pos(make_pos(zm.x + zm.w / 2, y_200));
    expect_near(ux_editor_zoom(), 2.0, 0.001);

    // 6. All 6 status toggle buttons toggle editor flags.
    bool snap0 = ux_editor_snap();
    bool grid0 = ux_editor_grid();
    bool light0 = ux_editor_lighting();
    bool ruler0 = ux_editor_ruler();
    bool coords0 = ux_editor_coords_on_cursor();
    bool hi0 = ux_editor_highlight_active();

    ux_test_click_elem(test_loc_here(), ux_view_status, "status_snap");
    ux_test_click_elem(test_loc_here(), ux_view_status, "status_grid");
    ux_test_click_elem(test_loc_here(), ux_view_status, "status_light");
    ux_test_click_elem(test_loc_here(), ux_view_status, "status_ruler");
    ux_test_click_elem(test_loc_here(), ux_view_status, "status_coords_tog");
    ux_test_click_elem(test_loc_here(), ux_view_status, "status_highlight");

    expect_eq(ux_editor_snap(), (bool) !snap0);
    expect_eq(ux_editor_grid(), (bool) !grid0);
    expect_eq(ux_editor_lighting(), (bool) !light0);
    expect_eq(ux_editor_ruler(), (bool) !ruler0);
    expect_eq(ux_editor_coords_on_cursor(), (bool) !coords0);
    expect_eq(ux_editor_highlight_active(), (bool) !hi0);

    ux_test_end();
}


// -----------------------------------------------------------------------------
// new_map & prefs modals
// -----------------------------------------------------------------------------

static void t_chrome_new_map_modal(void)
{
    ux_test_begin();
    engine_step();

    // Edit current map first so old history has an undoable step; Create resets to a fresh history tree.
    expect(ux_editor_set_map_name(str_lit("Old Dirty Map")));
    expect(hist_can_undo(ux_editor_hist()));

    // Open New Map via Locus menu -> New.
    ux_test_click_elem(test_loc_here(), ux_view_rail, "menu");
    struct rect menu_r = ux_elem_rect(ux_view_rail, str_lit("locus_menu"));
    require(expect_gt(menu_r.w, 0));
    chrome_click_pos(make_pos(menu_r.x + menu_r.w / 2, menu_r.y + ui_st.menu.pad.h + ui_st.menu.row_h / 2));
    require(expect(!rect_is_nil(ux_elem_rect(ux_view_editor, str_lit("new_map")))));

    struct ui_panel *mp = chrome_panel(ux_view_editor);
    require_not_null(mp);
    struct ui_input *in_w = (struct ui_input *) ui_layout_find_id(&mp->layout, str_lit("new_map_w"));
    struct ui_input *in_h = (struct ui_input *) ui_layout_find_id(&mp->layout, str_lit("new_map_h"));
    struct ui_input *in_ppi = (struct ui_input *) ui_layout_find_id(&mp->layout, str_lit("new_map_ppi"));
    struct ui_button *btn_create = (struct ui_button *) ui_layout_find_id(&mp->layout, str_lit("new_map_create"));
    struct ui_label *lbl_sum = (struct ui_label *) ui_layout_find_id(&mp->layout, str_lit("new_map_summary"));
    require_not_null(in_w);
    require_not_null(in_h);
    require_not_null(in_ppi);
    require_not_null(btn_create);
    require_not_null(lbl_sum);

    // Select last preset (VTT Dungeon 48x32 @ 100 PPI = item index 12).
    ux_test_click_elem(test_loc_here(), ux_view_editor, "new_map_preset");
    struct rect dd_r = ux_elem_rect(ux_view_editor, str_lit("menu"));
    require(expect_gt(dd_r.w, 0));
    unit y_dungeon = dd_r.y + ui_st.menu.pad.h + 12 * ui_st.menu.row_h + ui_st.menu.row_h / 2;
    chrome_click_pos(make_pos(dd_r.x + dd_r.w / 2, y_dungeon));
    expect_str_eq(strbuf_cstr(&in_w->buf), "48");
    expect_str_eq(strbuf_cstr(&in_h->buf), "32");
    expect_str_eq(strbuf_cstr(&in_ppi->buf), "100");
    expect(!btn_create->w.disabled);

    // Oversized pixel dimension (4000 * 100 > 32768) shows validation error & disables Create.
    chrome_replace_input(ux_view_editor, "new_map_w", "4000");
    expect(btn_create->w.disabled);
    expect_eq(lbl_sum->s, &ui_st.label.error);

    // Valid custom inputs + name -> Create resets map and history tree.
    chrome_replace_input(ux_view_editor, "new_map_w", "24");
    chrome_replace_input(ux_view_editor, "new_map_h", "16");
    chrome_replace_input(ux_view_editor, "new_map_name", "Dungeon Keep");
    expect(!btn_create->w.disabled);
    ux_test_click_elem(test_loc_here(), ux_view_editor, "new_map_create");

    expect(rect_is_nil(ux_elem_rect(ux_view_editor, str_lit("new_map"))));
    const struct map *m = ux_editor_map();
    expect_str_eq(strbuf_cstr(&m->name), "Dungeon Keep");
    expect_eq(m->grid.w, 24U);
    expect_eq(m->grid.h, 16U);
    expect(!hist_can_undo(ux_editor_hist()));
    expect_eq(hist_count(ux_editor_hist()), 1U);

    ux_test_end();
}

static void t_chrome_prefs_modal(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_chrome_prefs_XXXXXX");
    require(tmp.ok);

    char cfg_file[PATH_MAX] = {0};
    test_join_path(cfg_file, sizeof(cfg_file), tmp.path, "locus.cfg");

    ux_test_begin();
    ux_editor_set_cfg_path(make_str_cstr(cfg_file));
    engine_step();

    // Open Preferences via Locus menu.
    ux_test_click_elem(test_loc_here(), ux_view_rail, "menu");
    struct rect menu_r = ux_elem_rect(ux_view_rail, str_lit("locus_menu"));
    require(expect_gt(menu_r.w, 0));
    unit y_prefs = menu_r.y + ui_st.menu.pad.h + 5 * ui_st.menu.row_h + 2 * ui_st.menu.sep_h +
                   ui_st.menu.row_h / 2;
    chrome_click_pos(make_pos(menu_r.x + menu_r.w / 2, y_prefs));
    require(expect(!rect_is_nil(ux_elem_rect(ux_view_editor, str_lit("prefs")))));

    // Edit Map Defaults: PPI -> 140, Cell Scale -> 10.
    chrome_replace_input(ux_view_editor, "prefs_ppi", "140");
    chrome_replace_input(ux_view_editor, "prefs_cell_scale", "10");

    // Switch to Default Layers tab.
    ux_test_click_elem(test_loc_here(), ux_view_editor, "prefs_tab_layers");
    require(expect(!rect_is_nil(ux_elem_rect(ux_view_editor, str_lit("prefs_layers_list")))));

    struct ui_panel *mp = chrome_panel(ux_view_editor);
    require_not_null(mp);
    struct ui_list *list = (struct ui_list *) ui_layout_find_id(&mp->layout, str_lit("prefs_layers_list"));
    require_not_null(list);
    expect_eq(list->entries.len, 10U);

    // Add layer -> 11, rename -> "Fog", toggle infinite, move down/up, delete -> 10, reset -> 10, add -> 11.
    ux_test_click_elem(test_loc_here(), ux_view_editor, "prefs_layer_add");
    expect_eq(list->entries.len, 11U);
    chrome_replace_input(ux_view_editor, "prefs_layer_name", "Fog");
    ux_test_click_elem(test_loc_here(), ux_view_editor, "prefs_layer_inf");
    ux_test_click_elem(test_loc_here(), ux_view_editor, "prefs_layer_down");
    ux_test_click_elem(test_loc_here(), ux_view_editor, "prefs_layer_up");
    ux_test_click_elem(test_loc_here(), ux_view_editor, "prefs_layer_del");
    expect_eq(list->entries.len, 10U);

    ux_test_click_elem(test_loc_here(), ux_view_editor, "prefs_layer_reset");
    expect_eq(list->entries.len, 10U);

    ux_test_click_elem(test_loc_here(), ux_view_editor, "prefs_layer_add");
    chrome_replace_input(ux_view_editor, "prefs_layer_name", "Secret Traps");
    ux_test_click_elem(test_loc_here(), ux_view_editor, "prefs_apply");
    expect(rect_is_nil(ux_elem_rect(ux_view_editor, str_lit("prefs"))));

    expect_eq(ux_editor_defaults()->ppi, 140U);
    expect_near(ux_editor_defaults()->cell_scale, 10.0, 0.001);
    expect_eq(ux_editor_default_layers()->len, 11U);

    // Verify saved config file reloads identically.
    struct map_defaults_cfg loaded_defs = {0};
    locus_cleanup(map_layer_def_arr_free) map_layer_def_arr loaded_layers = {0};
    expect(map_defaults_cfg_load(&loaded_defs, make_str_cstr(cfg_file)));
    expect(map_layer_cfg_load(&loaded_layers, make_str_cstr(cfg_file)));
    expect_eq(loaded_defs.ppi, 140U);
    expect_near(loaded_defs.cell_scale, 10.0, 0.001);
    expect_eq(loaded_layers.len, 11U);

    ux_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case chrome_tests[] = {
    test_case(chrome_rail_menu_tools_and_compact),
    test_case(chrome_status_popovers_hints_log_and_zoom),
    test_case(chrome_new_map_modal),
    test_case(chrome_prefs_modal),
};
