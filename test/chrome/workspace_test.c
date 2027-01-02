/* workspace_test.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// chrome_rail
// -----------------------------------------------------------------------------

static void t_workspace_rail_menu_tools_and_compact(void)
{
    chrome_ws_test_begin();
    engine_step();

    // 1. Locus menu opens anchored to rail.menu_btn; Export opens Export modal; Shortcuts opens modal.
    chrome_test_click_elem(test_loc_here(), chrome_view_rail, "menu_btn");
    struct rect menu_r = chrome_elem_rect(chrome_view_rail, str_lit("menu"));
    require(expect_gt(menu_r.w, 0));
    expect_eq(menu_r.x, ui_rail_w);

    unit y_export = menu_r.y + ui_st.menu.pad.h + 5 * ui_st.menu.row.h + ui_st.menu.sep.h +
                    ui_st.menu.row.h / 2;
    test_chrome_click_pos(make_pos(menu_r.x + menu_r.w / 2, y_export));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_rail, str_lit("menu"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_export, str_lit("modal"))));
    chrome_test_press_key(ev_key_escape, ev_mods_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_export, str_lit("modal"))));

    chrome_test_click_elem(test_loc_here(), chrome_view_rail, "menu_btn");
    menu_r = chrome_elem_rect(chrome_view_rail, str_lit("menu"));
    require(expect_gt(menu_r.w, 0));
    unit y_sc = menu_r.y + ui_st.menu.pad.h + 7 * ui_st.menu.row.h + 2 * ui_st.menu.sep.h +
                ui_st.menu.row.h / 2;
    test_chrome_click_pos(make_pos(menu_r.x + menu_r.w / 2, y_sc));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_rail, str_lit("menu"))));
    expect(chrome_shortcuts_is_open());
    chrome_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!chrome_shortcuts_is_open());

    // 2. Clicking tool buttons updates active tool, opens/toggles chrome_view_tool,
    //    and clears drawer input focus (assets_search).
    chrome_test_click_elem(test_loc_here(), chrome_view_rail, "tool_wall");
    expect_eq(session_tool(), session_tool_wall);
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_tool);
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_assets);

    chrome_test_click_elem(test_loc_here(), chrome_view_assets, "assets_search");
    expect(ui_focus_is_text_input());

    chrome_test_click_elem(test_loc_here(), chrome_view_rail, "tool_area");
    expect_eq(session_tool(), session_tool_area);
    expect(!ui_focus_is_text_input());

    // Clicking active tool again toggles chrome_view_tool closed, then open.
    chrome_test_click_elem(test_loc_here(), chrome_view_rail, "tool_area");
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_nil);
    chrome_test_click_elem(test_loc_here(), chrome_view_rail, "tool_area");
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_tool);

    // 3. Bottom drawer_assets button toggles Assets drawer cleanly (Area hides Assets by default).
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_nil);
    chrome_test_click_elem(test_loc_here(), chrome_view_rail, "drawer_assets");
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_assets);
    chrome_test_click_elem(test_loc_here(), chrome_view_rail, "drawer_assets");
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_nil);

    // 4. Compact height adaptation at 640x400 fits all 14 buttons without clipping.
    engine_test_resize(make_rect(0, 0, 640, 400));
    engine_step();
    struct rect rail_r = chrome_elem_rect(chrome_view_rail, str_lit("panel"));
    expect_eq(rail_r.h, 400 - ui_status_h);

    static const char *const all_btns[] = {
        "menu_btn", "tool_select", "tool_area", "tool_brush", "tool_path",
        "tool_wall", "tool_portal", "tool_object", "tool_text", "tool_light",
        "drawer_map", "drawer_scene", "drawer_history", "drawer_assets",
    };
    for (size_t i = 0; i < array_len(all_btns); ++i) {
        struct rect br = chrome_elem_rect(chrome_view_rail, make_str_cstr(all_btns[i]));
        expect_ge(br.h, 20);
        expect_gt(br.w, 0);
        expect_ge(br.y, rail_r.y);
        expect_le(br.y + br.h, rail_r.y + rail_r.h);
    }

    chrome_test_end();
}


// -----------------------------------------------------------------------------
// chrome_status
// -----------------------------------------------------------------------------

static void t_workspace_status_popovers_hints_log_and_zoom(void)
{
    chrome_ws_test_begin();
    engine_step();

    // 1. Level popover: add level 2 ("Upper"), open popover, switch back to L1 & verify close.
    struct map *m = session_map();
    require_not_null(m);
    map_id lvl1 = m->levels.v[0].id;
    map_id lvl2 = session_add_level(str_lit("Upper"), 1);
    require(lvl2 != map_id_nil);
    expect_eq(m->active_level, lvl2);
    engine_step();

    chrome_test_click_elem(test_loc_here(), chrome_view_status, "status_level");
    struct rect lvl_pop = chrome_elem_rect(chrome_view_status, str_lit("level_popover"));
    require(expect_gt(lvl_pop.w, 0));

    unit y_l1 = lvl_pop.y + ui_pad_menu.h + ui_row_h + ui_row_h / 2;
    test_chrome_click_pos(make_pos(lvl_pop.x + lvl_pop.w / 2, y_l1));
    expect_eq(m->active_level, lvl1);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_status, str_lit("level_popover"))));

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

    chrome_test_click_elem(test_loc_here(), chrome_view_status, "status_layer");
    struct rect lay_pop = chrome_elem_rect(chrome_view_status, str_lit("layer_popover"));
    require(expect_gt(lay_pop.w, 0));

    unit icon_sz = ui_row_h - 4;
    unit lock_x = lay_pop.x + lay_pop.w - ui_pad_menu.w - ui_gap_sm - icon_sz / 2;
    unit eye_x = lock_x - ui_gap_xs - icon_sz;
    unit row0_y = lay_pop.y + ui_pad_menu.h + ui_row_h / 2;

    test_chrome_click_pos(make_pos(eye_x, row0_y));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_status, str_lit("layer_popover"))));
    expect_eq(map_layer_c(m, top_layer_id, nullptr)->visible, (bool) !orig_vis);

    test_chrome_click_pos(make_pos(lock_x, row0_y));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_status, str_lit("layer_popover"))));
    expect_eq(map_layer_c(m, top_layer_id, nullptr)->locked, (bool) !orig_lock);

    unit row1_y = row0_y + ui_row_h;
    test_chrome_click_pos(make_pos(lay_pop.x + ui_pad_menu.w + 24, row1_y));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_status, str_lit("layer_popover"))));
    expect_eq(l1->active_layer, second_layer_id);

    // Outside click dismisses open layer popover without mutating active layer.
    chrome_test_click_elem(test_loc_here(), chrome_view_status, "status_layer");
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_status, str_lit("layer_popover"))));
    struct rect canvas = chrome_elem_rect(chrome_view_editor, str_lit("canvas"));
    test_chrome_click_pos(make_pos(canvas.x + canvas.w / 2, canvas.y + 40));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_status, str_lit("layer_popover"))));

    // 3. Live Hints track active tool and ruler scope.
    chrome_workspace_set_tool(session_tool_wall, false);
    ui_cmd_t hints[8] = {0};
    size_t nh = ui_cmd_active_hints(hints, array_len(hints));
    expect_ge(nh, 1U);
    expect_eq(hints[0], chrome_cmd_wall_hint_draw);

    session_set_ruler(true);
    engine_step();
    nh = ui_cmd_active_hints(hints, array_len(hints));
    expect_ge(nh, 1U);
    expect_eq(hints[0], chrome_cmd_ruler_hint_drag);
    session_set_ruler(false);
    engine_step();

    // 4. Verbose log gating + chrome_status_log timed override, per-frame wake re-arm, click-to-dismiss, and TTL.
    expect(!locus_verbose());
    test_stderr_clear();
    dbg("suppressed debug");
    dbgf("suppressed debug %d", 1);
    chrome_log(st_info, "Suppressed info");
    expect(chrome_status_log_active());
    expect_eq(test_stderr_read(nullptr, 0), 0U);

    locus_set_verbose(true);
    expect(locus_verbose());
    test_stderr_clear();
    dbgf("visible debug %d", 7);
    chrome_log(st_info, "Visible info");
    char vlog[256] = {0};
    expect_gt(test_stderr_read(vlog, sizeof(vlog)), 0U);
    expect_not_null(strstr(vlog, "visible debug 7"));
    expect_not_null(strstr(vlog, "<inf> Visible info"));
    locus_set_verbose(false);

    (void) engine_test_take_wake();
    sys_ts t0 = sys_now();
    test_stderr_clear();
    chrome_log(st_warn, "Check layer warning");
    expect(chrome_status_log_active());
    char wlog[256] = {0};
    expect_gt(test_stderr_read(wlog, sizeof(wlog)), 0U);
    expect_not_null(strstr(wlog, "<wrn> Check layer warning"));
    sys_ts wake = engine_test_take_wake();
    expect_ge(wake, t0 + 5 * sys_sec);
    // An intervening frame resets engine.wake.next; status must re-arm its deadline while active.
    engine_step();
    expect(chrome_status_log_active());
    expect_eq(engine_test_take_wake(), wake);
    chrome_test_click_elem(test_loc_here(), chrome_view_status, "center");
    expect(!chrome_status_log_active());
    (void) engine_test_take_wake();
    engine_step();
    expect_eq(engine_test_take_wake(), 0U);

    chrome_status_log_ttl(st_error, str_lit("Brief error"), 25 * sys_msec);
    expect(chrome_status_log_active());
    sys_sleep_until(sys_now() + 35 * sys_msec);
    (void) engine_test_take_wake();
    engine_step();
    expect(!chrome_status_log_active());
    expect_eq(engine_test_take_wake(), 0U);

    // 5. Zoom menu selection.
    chrome_test_click_elem(test_loc_here(), chrome_view_status, "status_zoom");
    struct rect zm = chrome_elem_rect(chrome_view_status, str_lit("menu"));
    require(expect_gt(zm.w, 0));
    unit y_200 = zm.y + ui_st.menu.pad.h + 4 * ui_st.menu.row.h + ui_st.menu.sep.h +
                 ui_st.menu.row.h / 2;
    test_chrome_click_pos(make_pos(zm.x + zm.w / 2, y_200));
    expect_near(session_zoom(), 2.0, 0.001);

    // 6. All 6 status toggle buttons toggle session viewport flags.
    bool snap0 = session_snap();
    bool grid0 = session_grid();
    bool light0 = session_lighting();
    bool ruler0 = session_ruler();
    bool coords0 = session_coords_on_cursor();
    bool hi0 = session_highlight_active();

    chrome_test_click_elem(test_loc_here(), chrome_view_status, "status_snap");
    chrome_test_click_elem(test_loc_here(), chrome_view_status, "status_grid");
    chrome_test_click_elem(test_loc_here(), chrome_view_status, "status_light");
    chrome_test_click_elem(test_loc_here(), chrome_view_status, "status_ruler");
    chrome_test_click_elem(test_loc_here(), chrome_view_status, "status_coords_tog");
    chrome_test_click_elem(test_loc_here(), chrome_view_status, "status_highlight");

    expect_eq(session_snap(), (bool) !snap0);
    expect_eq(session_grid(), (bool) !grid0);
    expect_eq(session_lighting(), (bool) !light0);
    expect_eq(session_ruler(), (bool) !ruler0);
    expect_eq(session_coords_on_cursor(), (bool) !coords0);
    expect_eq(session_highlight_active(), (bool) !hi0);

    chrome_test_end();
}

static void workspace_scan_status_center(
        const struct image *img,
        struct rect center,
        unit *min_x_out,
        unit *max_x_out,
        size_t *bright_out,
        size_t *muted_out,
        size_t *amber_out)
{
    unit min_x = center.x + center.w;
    unit max_x = center.x - 1;
    size_t bright = 0, muted = 0, amber = 0;

    struct rgba bg = ui_st.bg.header;
    for (unit y = center.y + 1; y < center.y + center.h - 1; ++y) {
        if (y < 0 || (uint32_t) y >= img->h) continue;
        for (unit x = center.x; x < center.x + center.w; ++x) {
            if (x < 0 || (uint32_t) x >= img->w) continue;
            struct rgba p = img->px[(size_t) y * img->w + (size_t) x];
            int dr = abs((int) p.r - (int) bg.r);
            int dg = abs((int) p.g - (int) bg.g);
            int db = abs((int) p.b - (int) bg.b);
            if (dr <= 3 && dg <= 3 && db <= 3) continue;

            if (x < min_x) min_x = x;
            if (x > max_x) max_x = x;
            if (p.r >= 210 && p.g >= 210 && p.b >= 210) bright++;
            else if (abs((int) p.r - (int) ui_st.fg.muted.r) <= 24
                    && abs((int) p.g - (int) ui_st.fg.muted.g) <= 24
                    && abs((int) p.b - (int) ui_st.fg.muted.b) <= 24) muted++;
            if ((int) p.r > (int) p.b + 40 && p.r >= 100) amber++;
        }
    }

    *min_x_out = min_x;
    *max_x_out = max_x;
    *bright_out = bright;
    *muted_out = muted;
    *amber_out = amber;
}

static void t_workspace_status_hints_centered_and_icons(void)
{
    chrome_ws_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(1280, 800),
        .no_msaa = true,
    });
    chrome_reset();
    engine_step();
    engine_step();

    struct rect center = chrome_elem_rect(chrome_view_status, str_lit("center"));
    require(expect_gt(center.w, 400));

    // 1. Default Select hints render centered with bright shortcut glyphs/keycaps & muted actions.
    locus_cleanup(image_free) struct image img_sel = engine_capture();
    require(!image_is_nil(img_sel));
    unit min_x = 0, max_x = 0;
    size_t bright = 0, muted = 0, amber = 0;
    workspace_scan_status_center(&img_sel, center, &min_x, &max_x, &bright, &muted, &amber);
    expect_lt(min_x, max_x);
    unit left_pad = min_x - center.x;
    unit right_pad = (center.x + center.w - 1) - max_x;
    expect_gt(left_pad, ui_gap_sm);
    expect_le(labs(left_pad - right_pad), 6);
    expect_gt(bright, 40U);
    expect_gt(muted, 40U);
    expect_eq(amber, 0U);

    // 1b. Active curve-edit sub-scope renders dedicated centered hints, yields to
    //     ruler & asset pick, and clears cleanly when switching tools.
    expect(!ui_scope_is_active(chrome_scope_editor_curve_edit));
    chrome_workspace_set_curve_edit(true);
    engine_step();
    expect(ui_scope_is_active(chrome_scope_editor_curve_edit));
    locus_cleanup(image_free) struct image img_ce = engine_capture();
    require(!image_is_nil(img_ce));
    workspace_scan_status_center(&img_ce, center, &min_x, &max_x, &bright, &muted, &amber);
    expect_lt(min_x, max_x);
    left_pad = min_x - center.x;
    right_pad = (center.x + center.w - 1) - max_x;
    expect_le(labs(left_pad - right_pad), 6);
    expect_gt(bright, 40U);
    expect_gt(muted, 40U);
    expect_eq(amber, 0U);

    session_set_ruler(true);
    engine_step();
    expect(ui_scope_is_active(chrome_scope_editor_ruler));
    expect(!ui_scope_is_active(chrome_scope_editor_curve_edit));
    session_set_ruler(false);
    engine_step();
    expect(ui_scope_is_active(chrome_scope_editor_curve_edit));

    // 1c. area_pick suppresses curve_edit and renders exclusive centered hint (no draw/pan hints leaking).
    struct map *m = session_map();
    struct map_level *lvl = m ? map_active_level(m) : nullptr;
    require_not_null(lvl);
    struct map_area a = map_area_default();
    struct map_curve rc = {0};
    require(map_area_shape_rect(make_pt(1.0, 1.0), make_pt(4.0, 4.0), &rc));
    require(expect_ne(map_area_add_ring(&a, &rc), map_area_ring_nil));
    map_curve_free(&rc);
    map_id aid = session_add_area(lvl->id, &a);
    map_area_free(&a);
    require(expect_ne(aid, map_id_nil));
    struct map_area_op fop = map_area_op_default(map_area_op_floor);
    require(expect_ne(session_add_area_op(aid, lvl->active_layer, &fop), map_id_nil));
    map_area_op_free(&fop);

    chrome_workspace_set_tool(session_tool_area, false);
    session_select_set(&aid, 1);
    engine_step();
    chrome_workspace_set_curve_edit(true);
    chrome_workspace_set_area_pick(true);
    engine_step();
    expect(ui_scope_is_active(chrome_scope_editor_area_pick));
    expect(!ui_scope_is_active(chrome_scope_editor_curve_edit));
    locus_cleanup(image_free) struct image img_ap = engine_capture();
    require(!image_is_nil(img_ap));
    workspace_scan_status_center(&img_ap, center, &min_x, &max_x, &bright, &muted, &amber);
    expect_lt(min_x, max_x);
    left_pad = min_x - center.x;
    right_pad = (center.x + center.w - 1) - max_x;
    expect_le(labs(left_pad - right_pad), 6);
    expect_lt(max_x - min_x, 300);
    expect_gt(bright, 20U);
    expect_gt(muted, 20U);
    expect_eq(amber, 0U);
    chrome_workspace_set_area_pick(false);
    engine_step();
    expect(ui_scope_is_active(chrome_scope_editor_curve_edit));

    // 1d. Ruler hints take precedence over Area boolean hints when both are active.
    chrome_workspace_set_tool(session_tool_select, false);
    session_select_set(&aid, 1);
    engine_step();
    chrome_workspace_set_area_bool(true);
    engine_step();
    expect(chrome_workspace_area_bool());
    locus_cleanup(image_free) struct image img_ab = engine_capture();
    require(!image_is_nil(img_ab));

    session_set_ruler(true);
    engine_step();
    expect(chrome_workspace_area_bool());
    locus_cleanup(image_free) struct image img_ab_ruler = engine_capture();
    require(!image_is_nil(img_ab_ruler));

    chrome_workspace_set_area_bool(false);
    engine_step();
    locus_cleanup(image_free) struct image img_ruler_only = engine_capture();
    require(!image_is_nil(img_ruler_only));

    bool ab_vs_ruler_diff = false;
    bool ruler_matches = true;
    for (unit y = center.y + 1; y < center.y + center.h - 1; ++y) {
        for (unit x = center.x; x < center.x + center.w; ++x) {
            struct rgba pa = *image_at(&img_ab, (uint32_t) x, (uint32_t) y);
            struct rgba pb = *image_at(&img_ab_ruler, (uint32_t) x, (uint32_t) y);
            struct rgba pc = *image_at(&img_ruler_only, (uint32_t) x, (uint32_t) y);
            if (!rgba_eq(pa, pb)) ab_vs_ruler_diff = true;
            if (!rgba_eq(pb, pc)) ruler_matches = false;
        }
    }
    expect(ab_vs_ruler_diff);
    expect(ruler_matches);
    session_set_ruler(false);
    chrome_workspace_set_tool(session_tool_area, false);
    chrome_workspace_set_curve_edit(true);
    engine_step();

    // 2. Live-audition picking renders centered warm-amber shortcut badges & white action text.
    chrome_test_press_key('y', ev_mods_nil);
    engine_step();
    chrome_test_click_elem(test_loc_here(), chrome_view_scene, "scene_lvl_bg_pick");
    engine_step();
    expect(ui_scope_is_active(chrome_scope_editor_pick));
    expect(!ui_scope_is_active(chrome_scope_editor_curve_edit));
    center = chrome_elem_rect(chrome_view_status, str_lit("center"));

    locus_cleanup(image_free) struct image img_pick = engine_capture();
    require(!image_is_nil(img_pick));
    workspace_scan_status_center(&img_pick, center, &min_x, &max_x, &bright, &muted, &amber);
    expect_lt(min_x, max_x);
    left_pad = min_x - center.x;
    right_pad = (center.x + center.w - 1) - max_x;
    expect_gt(left_pad, 150);
    expect_le(labs(left_pad - right_pad), 6);
    expect_gt(amber, 40U);

    chrome_workspace_set_tool(session_tool_path, false);
    engine_step();
    expect(!ui_scope_is_active(chrome_scope_editor_curve_edit));

    // F12 debug dump is a no-op under headless/test/fuzz sessions (no files or stderr logs).
    chrome_test_press_key(ev_key_f12, ev_mods_nil);
    engine_step();

    chrome_test_check_stderr(test_loc_here(), true);
    chrome_ws_test_headless_end();
}

static void t_workspace_rail_checked_resync(void)
{
    chrome_ws_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(640, 480),
        .no_msaa = true,
    });
    chrome_reset();
    engine_step();

    // 1. Re-clicking an active tool button toggles chrome_view_tool closed while
    //    keeping the rail tool button rendered in its checked (accent) state.
    chrome_test_click_elem(test_loc_here(), chrome_view_rail, "tool_area");
    expect_eq(session_tool(), session_tool_area);
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_tool);
    ev_inject_mouse(make_pos(400, 240), true);
    engine_step();
    struct rect area_r = chrome_elem_rect(chrome_view_rail, str_lit("tool_area"));
    struct rect sel_r = chrome_elem_rect(chrome_view_rail, str_lit("tool_select"));
    require(expect_gt(area_r.w, 0));
    require(expect_gt(sel_r.w, 0));
    locus_cleanup(image_free) struct image img_active = engine_capture();
    require(!image_is_nil(img_active));
    struct rgba px_checked = *image_at(&img_active, (uint32_t) (area_r.x + 2), (uint32_t) (area_r.y + 2));
    struct rgba px_unchecked = *image_at(&img_active, (uint32_t) (sel_r.x + 2), (uint32_t) (sel_r.y + 2));
    expect(!rgba_eq(px_checked, px_unchecked));

    chrome_test_click_elem(test_loc_here(), chrome_view_rail, "tool_area");
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_nil);
    ev_inject_mouse(make_pos(400, 240), true);
    engine_step();
    locus_cleanup(image_free) struct image img_reclick = engine_capture();
    require(!image_is_nil(img_reclick));
    struct rgba px_after = *image_at(&img_reclick, (uint32_t) (area_r.x + 2), (uint32_t) (area_r.y + 2));
    expect(rgba_eq(px_after, px_checked));

    chrome_test_check_stderr(test_loc_here(), true);
    chrome_ws_test_headless_end();

    // 2. Clicking a drawer button when that drawer view is unregistered leaves it unchecked.
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(640, 480),
        .no_msaa = true,
    })));
    chrome_init((struct chrome_opts) {0});
    chrome_reset();
    engine_set_host(chrome_test_host());
    engine_step();

    struct rect map_r = chrome_elem_rect(chrome_view_rail, str_lit("drawer_map"));
    require(expect_gt(map_r.w, 0));
    ev_inject_mouse(make_pos(400, 240), true);
    engine_step();
    locus_cleanup(image_free) struct image img_before_unreg = engine_capture();
    require(!image_is_nil(img_before_unreg));

    chrome_test_click_elem(test_loc_here(), chrome_view_rail, "drawer_map");
    ev_inject_mouse(make_pos(400, 240), true);
    engine_step();
    locus_cleanup(image_free) struct image img_after_unreg = engine_capture();
    require(!image_is_nil(img_after_unreg));
    expect(rgba_eq(
            *image_at(&img_after_unreg, (uint32_t) (map_r.x + 2), (uint32_t) (map_r.y + 2)),
            *image_at(&img_before_unreg, (uint32_t) (map_r.x + 2), (uint32_t) (map_r.y + 2))));

    chrome_test_check_stderr(test_loc_here(), true);
    chrome_ws_test_headless_end();
}

static void t_workspace_tools_drawers_and_assets_context(void)
{
    chrome_ws_test_begin();
    locus_cleanup(chrome_ws_asset_fixture_close) struct chrome_ws_asset_fixture f = {0};
    chrome_ws_asset_fixture_reset(&f, true);
    engine_step();

    // Initial state: Select tool, left/right drawers closed, assets_pin_auto.
    expect_eq(session_tool(), session_tool_select);
    expect_eq(chrome_workspace_assets_pin(), chrome_assets_pin_auto);
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_nil);
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_nil);

    // Rail click opens chrome_view_tool and syncs label/shortcut; clicking active tool toggles closed.
    chrome_workspace_set_tool(session_tool_wall, true);
    engine_step();
    expect_eq(session_tool(), session_tool_wall);
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_tool);
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_assets);
    expect_eq(session_assets_ctx(), session_assets_ctx_wall);

    chrome_test_click_elem(test_loc_here(), chrome_view_tool, "panel");
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("wall.asset"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("wall.scale"))));

    chrome_workspace_set_tool(session_tool_wall, true);
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_nil);
    chrome_workspace_set_tool(session_tool_wall, true);
    engine_step();
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_tool);

    // Switching tool via keyboard keeps chrome_view_tool open and activates Brush + Area subtrees.
    chrome_test_press_key('b', ev_mods_nil);
    engine_step();
    expect_eq(session_tool(), session_tool_brush);
    expect_eq(session_assets_ctx(), session_assets_ctx_brush);
    chrome_test_click_elem(test_loc_here(), chrome_view_tool, "brush.mode_paint");
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("brush.mode_paint"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("brush.radius"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("brush.brush_asset"))));

    chrome_test_press_key('a', ev_mods_nil);
    engine_step();
    expect_eq(session_tool(), session_tool_area);
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_nil);
    chrome_test_click_elem(test_loc_here(), chrome_view_tool, "panel");
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.shape_rect"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.bool_new"))));

    // Switch to asset-backed Brush tool to verify per-tool filter profile & resize persistence.
    chrome_test_press_key('b', ev_mods_nil);
    engine_step();
    expect_eq(session_assets_ctx(), session_assets_ctx_brush);
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_assets);

    // Per-tool filter profile isolation & persistence + resized width preservation.
    chrome_test_click_elem(test_loc_here(), chrome_view_assets, "assets_search");
    test_chrome_type_str("cobble");
    chrome_test_press_key(ev_key_escape, ev_mods_nil);
    struct ui_panel *ap = ui_focus_panel();
    require_not_null(ap);
    struct ui_tile_grid *grid = (struct ui_tile_grid *)
        ui_layout_find_id(&ap->layout, str_lit("assets_grid"));
    require_not_null(grid);
    expect_eq(grid->count, 1U);

    struct rect ap_before = chrome_elem_rect(chrome_view_assets, str_lit("panel"));
    test_chrome_drag_at(
            ev_button_left,
            make_pos(ap_before.x, ap_before.y + ap_before.h / 2),
            make_pos(ap_before.x - 60, ap_before.y + ap_before.h / 2),
            ev_mods_nil);
    struct rect ap_resized = chrome_elem_rect(chrome_view_assets, str_lit("panel"));
    expect_eq(ap_resized.w, ap_before.w + 60);

    // Scrub fuzzy slider while still captured and switch tool immediately -> flushes cleanly.
    struct rect fz_r = chrome_elem_rect(chrome_view_assets, str_lit("assets_fuzzy"));
    require(expect_gt(fz_r.w, 0));
    ev_inject_mouse(make_pos(fz_r.x + 8, fz_r.y + fz_r.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(make_pos(fz_r.x + fz_r.w - 8, fz_r.y + fz_r.h / 2), true);
    engine_step();
    expect(ui_capture_any());
    struct ui_slider *fz_sl = (struct ui_slider *)
        ui_layout_find_id(&ap->layout, str_lit("assets_fuzzy"));
    require_not_null(fz_sl);
    double area_fuzzy = ui_slider_value(fz_sl);
    expect_gt(area_fuzzy, 80.0);
    chrome_workspace_set_tool(session_tool_wall, false);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();

    expect_eq(session_assets_ctx(), session_assets_ctx_wall);
    expect_eq(grid->count, 1U); // stone_wall (stone_wall_end hidden)
    expect_eq(chrome_elem_rect(chrome_view_assets, str_lit("panel")).w, ap_resized.w);

    // Switch to Select -> Assets auto-hides; back to Brush -> restores width & filters!
    chrome_test_press_key('v', ev_mods_nil);
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_nil);
    expect_eq(chrome_workspace_assets_pin(), chrome_assets_pin_auto);

    chrome_test_press_key('b', ev_mods_nil);
    engine_step();
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_assets);
    expect_eq(chrome_elem_rect(chrome_view_assets, str_lit("panel")).w, ap_resized.w);
    expect_eq(grid->count, 1U);
    expect_near(ui_slider_value(fz_sl), area_fuzzy, 1.0);

    // Pin closed ('x' while in asset-backed tool): stays closed across asset-backed tools.
    chrome_test_press_key('x', ev_mods_nil);
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_nil);
    expect_eq(chrome_workspace_assets_pin(), chrome_assets_pin_closed);
    chrome_test_press_key('w', ev_mods_nil);
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_nil);

    chrome_test_click_elem(test_loc_here(), chrome_view_rail, "drawer_assets");
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_assets);
    expect_eq(chrome_workspace_assets_pin(), chrome_assets_pin_auto);

    chrome_test_press_key('v', ev_mods_nil);
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_nil);
    chrome_test_press_key('x', ev_mods_nil);
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_assets);
    expect_eq(chrome_workspace_assets_pin(), chrome_assets_pin_open);

    chrome_test_press_key('t', ev_mods_nil);
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_assets);

    chrome_workspace_toggle_left(chrome_view_showcase);
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_showcase);
    chrome_workspace_toggle_left(chrome_view_showcase);
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_tool);

    // Level background pick opens Assets in "level_bg" context and commits bg on activation.
    const struct map *m = session_map();
    map_id lvl1 = m->levels.v[0].id;
    chrome_workspace_begin_level_bg_pick(lvl1);
    engine_step();
    expect_eq(session_picking_level_bg(), lvl1);
    expect_eq(session_assets_ctx(), session_assets_ctx_level_bg);
    expect_eq(grid->count, 1U);

    struct rect tile0 = ui_tile_grid_tile_rect(grid, 0);
    require(expect_gt(tile0.w, 0));
    ev_inject_mouse(make_pos(tile0.x + tile0.w / 2, tile0.y + tile0.h / 2), true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    ev_inject_button_clicks(ev_button_left, ev_state_up, ev_mods_nil, 2);
    engine_step();
    expect_eq(session_picking_level_bg(), map_id_nil);
    expect_str_eq(strbuf_cstr(&map_level_c(m, lvl1)->bg.asset.uri),
            "fs:default/textures/terrain/cobble_floor.png");

    // Generalized entity pick opens Assets in wall context, applies in 1 undo step, and restores.
    chrome_workspace_set_tool(session_tool_select, false);
    chrome_workspace_toggle_assets();
    engine_step();
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_nil);
    struct map_wall w_src = map_wall_default();
    map_curve_push(&w_src.curve, make_pt(1.0, 1.0));
    map_curve_push(&w_src.curve, make_pt(5.0, 1.0));
    map_id wid = session_add_wall(map_level_c(m, lvl1)->active_layer, &w_src);
    map_wall_free(&w_src);
    require(expect_ne(wid, map_id_nil));

    chrome_workspace_begin_entity_pick(&wid, 1, asset_kind_wall);
    engine_step();
    expect(session_pick_active());
    expect(session_picking_entity(wid));
    expect(ui_scope_is_active(chrome_scope_editor_pick));
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_assets);
    expect_eq(session_assets_ctx(), session_assets_ctx_wall);
    expect_str_eq(session_pick_target_label().str, "Wall");
    expect_eq(grid->count, 1U);

    struct rect wtile0 = ui_tile_grid_tile_rect(grid, 0);
    require(expect_gt(wtile0.w, 0));
    ev_inject_mouse(make_pos(wtile0.x + wtile0.w / 2, wtile0.y + wtile0.h / 2), true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    ev_inject_button_clicks(ev_button_left, ev_state_up, ev_mods_nil, 2);
    engine_step();
    expect(!session_pick_active());
    expect(!ui_scope_is_active(chrome_scope_editor_pick));
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_nil);
    expect_str_eq(strbuf_cstr(&map_wall_get_c(m, wid)->style.asset.uri),
            "fs:default/textures/walls/stone_wall.png");
    expect_str_eq(strbuf_cstr(&map_wall_get_c(m, wid)->style.end_cap.asset.uri),
            "fs:default/textures/walls/stone_wall_end.png");

    // Switching tools resets Assets selection & scroll, and 'F' never mutates an off-context asset.
    chrome_workspace_set_tool(session_tool_wall, false);
    engine_step();
    expect_eq(session_assets_ctx(), session_assets_ctx_wall);
    session_set_selected_asset(f.id_wall);
    engine_step();
    expect_eq(ui_tile_grid_selected(grid), f.id_wall);
    expect_eq(session_selected_asset(), f.id_wall);

    engine_test_resize(make_rect(0, 0, 1280, 260));
    engine_step();
    ui_tile_grid_set_tile_size(grid, 160);
    engine_step();
    struct rect gr = chrome_elem_rect(chrome_view_assets, str_lit("assets_grid"));
    ev_inject_mouse(make_pos(gr.x + gr.w / 2, gr.y + gr.h / 2), true);
    ev_inject_scroll(0.0, -4.0);
    engine_step();
    expect_gt(grid->scroll.y.off, 0);

    chrome_test_press_key('b', ev_mods_nil);
    engine_step();
    expect_eq(session_assets_ctx(), session_assets_ctx_brush);
    expect_eq(session_selected_asset(), asset_id_nil);
    expect_eq(ui_tile_grid_selected(grid), 0U);
    expect_eq(grid->scroll.y.off, 0);

    chrome_test_click_elem(test_loc_here(), chrome_view_assets, "panel");
    chrome_test_press_key('f', ev_mods_shift);
    struct assets_db *db = session_assets_db();
    struct assets_info info = {0};
    require(assets_db_info(db, f.id_wall, &info));
    expect(!info.favorite);
    require(assets_db_info(db, f.id_floor, &info));
    expect(!info.favorite);

    chrome_test_end();
}

static void t_workspace_area_pick_and_op_pick(void)
{
    static struct chrome_ws_asset_fixture f = {0};
    chrome_ws_test_begin();
    chrome_ws_asset_fixture_reset(&f, false);
    engine_step();

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    struct map_area area = map_area_default();
    struct map_curve ring = {0};
    require(map_area_shape_rect(make_pt(2.0, 2.0), make_pt(6.0, 6.0), &ring));
    require(expect_ne(map_area_add_ring(&area, &ring), map_area_ring_nil));
    map_curve_free(&ring);
    map_id aid = session_add_area(lvl->id, &area);
    map_area_free(&area);
    require(expect_ne(aid, map_id_nil));

    struct map_area_op fop = map_area_op_default(map_area_op_floor);
    map_id fop_id = session_add_area_op(aid, lvl->active_layer, &fop);
    map_area_op_free(&fop);
    struct map_area_op sop = map_area_op_default(map_area_op_scatter);
    map_id sop_id = session_add_area_op(aid, lvl->active_layer, &sop);
    map_area_op_free(&sop);
    require(expect_ne(fop_id, map_id_nil));
    require(expect_ne(sop_id, map_id_nil));

    // 1. area_pick scope pushes below editor.pick, suppresses curve_edit, and emits exclusive hint.
    chrome_workspace_set_tool(session_tool_area, false);
    expect(!chrome_workspace_area_pick());
    chrome_workspace_set_curve_edit(true);
    expect(ui_scope_is_active(chrome_scope_editor_curve_edit));
    chrome_workspace_set_area_pick(true);
    expect(chrome_workspace_area_pick());
    expect(ui_scope_is_active(chrome_scope_editor_area_pick));
    expect(!ui_scope_is_active(chrome_scope_editor_curve_edit));

    // Failed begin_area_op_pick / scatter_palette_pick never clobbers an active area_pick.
    expect(!chrome_workspace_begin_area_op_pick(map_id_nil, asset_kind_floor));
    expect(chrome_workspace_area_pick());
    expect(!chrome_workspace_begin_scatter_palette_pick(map_id_nil));
    expect(chrome_workspace_area_pick());

    // Beginning area_op pick cancels active area_pick, opens Assets, and pushes editor.pick.
    expect(chrome_workspace_begin_area_op_pick(fop_id, asset_kind_floor));
    expect(!chrome_workspace_area_pick());
    expect(!ui_scope_is_active(chrome_scope_editor_area_pick));
    expect(session_pick_active());
    expect(ui_scope_is_active(chrome_scope_editor_pick));
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_assets);
    session_pick_cancel();
    expect(ui_scope_is_active(chrome_scope_editor_curve_edit));
    chrome_workspace_set_curve_edit(false);

    chrome_workspace_set_area_pick(true);
    expect(chrome_workspace_begin_scatter_palette_pick(sop_id));
    expect(!chrome_workspace_area_pick());
    expect(session_pick_active());
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_assets);

    // Entering area_pick or area_bool cancels active asset audition pick.
    chrome_workspace_set_area_pick(true);
    expect(!session_pick_active());
    expect(chrome_workspace_area_pick());
    expect(chrome_workspace_begin_area_op_pick(fop_id, asset_kind_floor));
    expect(session_pick_active());
    chrome_workspace_set_area_bool(true);
    expect(!session_pick_active());
    expect(chrome_workspace_area_bool());
    chrome_workspace_set_area_bool(false);

    // chrome_workspace_reset() clears area_pick/area_bool/area_inspect and re-syncs scopes.
    chrome_workspace_set_tool(session_tool_select, false);
    chrome_workspace_set_area_inspect(true);
    chrome_workspace_set_area_bool(true);
    expect(chrome_workspace_area_inspect());
    expect(chrome_workspace_area_bool());
    expect(ui_scope_is_active(chrome_scope_editor_area));
    chrome_workspace_reset();
    expect(!chrome_workspace_area_pick());
    expect(!chrome_workspace_area_bool());
    expect(!chrome_workspace_area_inspect());
    expect(!ui_scope_is_active(chrome_scope_editor_area));

    // Switching tools clears area_pick automatically.
    chrome_workspace_set_tool(session_tool_area, false);
    chrome_workspace_set_area_pick(true);
    chrome_workspace_set_tool(session_tool_select, false);
    expect(!chrome_workspace_area_pick());
    expect(!ui_scope_is_active(chrome_scope_editor_area_pick));

    // Switching levels clears area_pick automatically.
    chrome_workspace_set_tool(session_tool_area, false);
    chrome_workspace_set_area_pick(true);
    map_id lvl2 = session_add_level(str_lit("Upper"), 1);
    require(expect_ne(lvl2, map_id_nil));
    expect(!chrome_workspace_area_pick());

    // Leaving editor clears area_pick automatically.
    chrome_workspace_set_area_pick(true);
    chrome_hide(chrome_view_editor);
    expect(!chrome_workspace_area_pick());

    // area_brush scope activates exclusive Circle Brush hints, yields to ruler, and clears on tool switch.
    chrome_show(chrome_view_editor);
    chrome_workspace_set_tool(session_tool_area, false);
    chrome_workspace_set_area_brush(true);
    expect(chrome_workspace_area_brush());
    expect(ui_scope_is_active(chrome_scope_editor_area_brush));
    {
        ui_cmd_t hints[8] = {0};
        size_t nh = ui_cmd_active_hints(hints, array_len(hints));
        require(expect_ge(nh, 2U));
        expect_eq(hints[0], chrome_cmd_area_brush_hint_draw);
        expect_eq(hints[1], chrome_cmd_area_brush_hint_size);
    }
    session_set_ruler(true);
    expect(!ui_scope_is_active(chrome_scope_editor_area_brush));
    session_set_ruler(false);
    expect(ui_scope_is_active(chrome_scope_editor_area_brush));
    chrome_workspace_set_tool(session_tool_select, false);
    expect(!chrome_workspace_area_brush());
    expect(!ui_scope_is_active(chrome_scope_editor_area_brush));

    chrome_ws_asset_fixture_close(&f);
    chrome_test_end();
}

static void t_workspace_lighting_tool_and_cookie_pick(void)
{
    chrome_ws_test_begin();
    locus_cleanup(chrome_ws_asset_fixture_close) struct chrome_ws_asset_fixture f = {0};
    chrome_ws_asset_fixture_reset(&f, true);
    engine_step();

    // 1. Entering Lighting (L) auto-enables session_lighting() and keeps Assets closed.
    expect(!session_lighting());
    expect(!session_tool_info(session_tool_light)->auto_open_assets);
    chrome_test_press_key('l', ev_mods_nil);
    engine_step();
    expect_eq(session_tool(), session_tool_light);
    expect(session_lighting());
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_nil);

    // 2. Updated editor.light hints are active.
    ui_cmd_t hints[8] = {0};
    size_t nh = ui_cmd_active_hints(hints, array_len(hints));
    expect_ge(nh, 2U);
    expect_eq(hints[0], chrome_cmd_editor_light_hint_place);
    expect_eq(hints[1], chrome_cmd_editor_light_hint_radius);

    // 3. Shift+L toggles Lighting manually without switching tools.
    chrome_test_press_key('l', ev_mods_shift);
    engine_step();
    expect(!session_lighting());
    expect_eq(session_tool(), session_tool_light);

    // 4. Pressing X in Lighting (L) opens Assets filtered to Lights (id_light), and X closes it.
    chrome_test_press_key('x', ev_mods_nil);
    engine_step();
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_assets);
    expect_eq(session_assets_ctx(), session_assets_ctx_light);
    expect_eq(session_assets_default_kind(), asset_kind_light);

    chrome_test_click_elem(test_loc_here(), chrome_view_assets, "panel");
    struct ui_panel *ap = ui_focus_panel();
    require_not_null(ap);
    struct ui_tile_grid *grid = (struct ui_tile_grid *)
        ui_layout_find_id(&ap->layout, str_lit("assets_grid"));
    require_not_null(grid);
    expect_eq(grid->count, 1U);

    chrome_test_press_key('x', ev_mods_nil);
    engine_step();
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_nil);

    // 5. Live-audition cookie pick for map_kind_light opens Assets filtered to Lights and commits.
    struct map *m = session_map();
    map_id lvl0 = m->active_level;
    struct map_light l_src = map_light_default(map_light_point);
    l_src.pos = make_pt(6.0, 6.0);
    map_id lid = session_add_light(lvl0, &l_src);
    map_light_free(&l_src);
    require(expect_ne(lid, map_id_nil));

    chrome_workspace_begin_entity_pick(&lid, 1, asset_kind_light);
    engine_step();
    expect(session_pick_active());
    expect(session_picking_entity(lid));
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_assets);
    expect_eq(session_assets_ctx(), session_assets_ctx_light);
    expect_str_eq(session_pick_target_label().str, "Light");
    expect_eq(grid->count, 1U);

    struct rect ltile0 = ui_tile_grid_tile_rect(grid, 0);
    require(expect_gt(ltile0.w, 0));
    ev_inject_mouse(make_pos(ltile0.x + ltile0.w / 2, ltile0.y + ltile0.h / 2), true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    ev_inject_button_clicks(ev_button_left, ev_state_up, ev_mods_nil, 2);
    engine_step();
    expect(!session_pick_active());
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_nil);
    expect_eq(map_light_get_c(m, lid)->cookie.asset_id, f.id_light);

    chrome_test_end();
}


struct ws_f12_spy
{
    uint32_t f12_seen;
    uint32_t ctrl_f12_seen;
};

struct ws_f12_modal
{
    struct ui_modal modal;
    struct ws_f12_spy spy;
};

static void ws_f12_scan_keys(struct ws_f12_spy *spy)
{
    ev_foreach_key(ev) {
        if (ev->state != ev_state_down || ev->c != ev_key_f12) continue;
        if (ev_mods_eq(ev->mods, ev_mods_nil)) spy->f12_seen++;
        else if (ev_mods_eq(ev->mods, ev_mods_ctrl)) spy->ctrl_f12_seen++;
    }
}

static void ws_f12_modal_event(struct ui_modal *m)
{
    struct ws_f12_modal *fm = (struct ws_f12_modal *) m;
    ws_f12_scan_keys(&fm->spy);
}

static void ws_f12_popup_event(void *ctx)
{
    ws_f12_scan_keys((struct ws_f12_spy *) ctx);
}

static void ws_f12_back_event(void *ctx)
{
    ws_f12_scan_keys((struct ws_f12_spy *) ctx);
}

static void t_workspace_f12_everywhere(void)
{
    chrome_test_begin();

    struct ws_f12_spy back_spy = {0};
    chrome_register(&(struct chrome_view_state) {
        .state = &back_spy,
        .view = chrome_view_editor,
        .slots = chrome_slot_back,
        .default_back = true,
        .fn.event = ws_f12_back_event,
    });
    chrome_reset();
    engine_step();

    // 1. Open modal: bare F12 is intercepted before ui_overlay_event() and leaves modal open;
    //    Ctrl+F12 still reaches the modal.
    static const struct ui_modal_ops modal_ops = { .event = ws_f12_modal_event };
    struct ws_f12_modal fm = {
        .modal = ui_modal_new((struct ui_modal_opts) {
            .title = "F12 Test Modal",
            .ops = &modal_ops,
            .closable = true,
        }),
    };
    require(ui_modal_open(&fm.modal));
    engine_step();

    chrome_test_press_key(ev_key_f12, ev_mods_nil);
    engine_step();
    expect(ui_modal_is_open(&fm.modal));
    expect_eq(fm.spy.f12_seen, 0U);
    expect_eq(back_spy.f12_seen, 0U);

    chrome_test_press_key(ev_key_f12, ev_mods_ctrl);
    engine_step();
    expect(ui_modal_is_open(&fm.modal));
    expect_eq(fm.spy.ctrl_f12_seen, 1U);

    ui_modal_free(&fm.modal);
    engine_step();

    // 2. Open non-modal popup overlay: bare F12 is intercepted before popup event and leaves it open.
    struct ws_f12_spy pop_spy = {0};
    static const struct ui_overlay_ops pop_ops = { .event = ws_f12_popup_event };
    require(ui_overlay_push(ui_overlay_popup, &pop_ops, &pop_spy, nullptr));

    chrome_test_press_key(ev_key_f12, ev_mods_nil);
    engine_step();
    expect(ui_overlay_has(&pop_spy));
    expect_eq(pop_spy.f12_seen, 0U);
    expect_eq(back_spy.f12_seen, 0U);

    chrome_test_press_key(ev_key_f12, ev_mods_ctrl);
    engine_step();
    expect(ui_overlay_has(&pop_spy));
    expect_eq(pop_spy.ctrl_f12_seen, 1U);

    ui_overlay_pop(&pop_spy);
    engine_step();

    // 3. Inline text-edit mode: bare F12 is intercepted even while ui_cmd_dispatch() is skipped.
    back_spy = (struct ws_f12_spy) {0};
    chrome_workspace_set_text_edit(true);
    engine_step();
    expect(ui_scope_is_active(chrome_scope_editor_text_edit));

    chrome_test_press_key(ev_key_f12, ev_mods_nil);
    engine_step();
    expect(chrome_workspace_text_edit());
    expect_eq(back_spy.f12_seen, 0U);

    chrome_test_press_key(ev_key_f12, ev_mods_ctrl);
    engine_step();
    expect_eq(back_spy.ctrl_f12_seen, 1U);

    chrome_workspace_set_text_edit(false);
    chrome_test_end();
}

static void t_workspace_status_popover_scroll(void)
{
    chrome_ws_test_begin();
    engine_step();

    struct map *m = session_map();
    require_not_null(m);
    map_id lvl1 = m->levels.v[0].id;
    for (size_t i = 2; i <= 20; ++i) {
        char name[32] = {0};
        snprintf(name, sizeof(name), "Level %zu", i);
        require(session_add_level(make_str_cstr(name), i - 1U) != map_id_nil);
    }
    engine_step();

    // 1. Level popover: wheel scroll & scrollbar thumb drag update scroll.y.off and reveal L1.
    chrome_test_click_elem(test_loc_here(), chrome_view_status, "status_level");
    struct rect lvl_pop = chrome_elem_rect(chrome_view_status, str_lit("level_popover"));
    require(expect_gt(lvl_pop.w, 0));
    expect_eq(chrome_status_pop_scroll_y(false), 0);

    ev_inject_mouse(make_pos(lvl_pop.x + lvl_pop.w / 2, lvl_pop.y + lvl_pop.h / 2), true);
    ev_inject_scroll(0.0, -2.0);
    engine_step();
    unit lvl_wheel = chrome_status_pop_scroll_y(false);
    expect_gt(lvl_wheel, 0);

    ev_inject_scroll(0.0, 2.0);
    engine_step();
    expect_eq(chrome_status_pop_scroll_y(false), 0);

    unit lvl_thumb_x = lvl_pop.x + lvl_pop.w - ui_pad_menu.w - ui_st.scroll.pad - ui_st.scroll.width / 2;
    test_chrome_drag_at(
            ev_button_left,
            make_pos(lvl_thumb_x, lvl_pop.y + ui_pad_menu.h + ui_st.scroll.min_thumb / 2),
            make_pos(lvl_thumb_x, lvl_pop.y + lvl_pop.h - ui_pad_menu.h - 2),
            ev_mods_nil);
    expect_gt(chrome_status_pop_scroll_y(false), lvl_wheel);

    test_chrome_click_pos(make_pos(
            lvl_pop.x + ui_pad_menu.w + 24,
            lvl_pop.y + lvl_pop.h - ui_pad_menu.h - ui_row_h / 2));
    expect_eq(m->active_level, lvl1);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_status, str_lit("level_popover"))));

    // 2. Layer popover: wheel scroll & scrollbar thumb drag update scroll.y.off and reveal bottom layer.
    const struct map_level *l1 = map_active_level_c(m);
    require_not_null(l1);
    map_id bottom_layer = l1->layers.v[0].id;
    for (size_t i = l1->layers.len; i < 20; ++i) {
        struct map_layer_def def = { .visible = true };
        strbuf_setf(&def.name, "Extra_%zu", i);
        require(session_add_layer(lvl1, &def, i) != map_id_nil);
        strbuf_free(&def.name);
    }
    engine_step();

    chrome_test_click_elem(test_loc_here(), chrome_view_status, "status_layer");
    struct rect lay_pop = chrome_elem_rect(chrome_view_status, str_lit("layer_popover"));
    require(expect_gt(lay_pop.w, 0));
    expect_eq(chrome_status_pop_scroll_y(true), 0);

    ev_inject_mouse(make_pos(lay_pop.x + lay_pop.w / 2, lay_pop.y + lay_pop.h / 2), true);
    ev_inject_scroll(0.0, -2.0);
    engine_step();
    unit lay_wheel = chrome_status_pop_scroll_y(true);
    expect_gt(lay_wheel, 0);

    ev_inject_scroll(0.0, 2.0);
    engine_step();
    expect_eq(chrome_status_pop_scroll_y(true), 0);

    unit lay_thumb_x = lay_pop.x + lay_pop.w - ui_pad_menu.w - ui_st.scroll.pad - ui_st.scroll.width / 2;
    test_chrome_drag_at(
            ev_button_left,
            make_pos(lay_thumb_x, lay_pop.y + ui_pad_menu.h + ui_st.scroll.min_thumb / 2),
            make_pos(lay_thumb_x, lay_pop.y + lay_pop.h - ui_pad_menu.h - 2),
            ev_mods_nil);
    expect_gt(chrome_status_pop_scroll_y(true), lay_wheel);

    test_chrome_click_pos(make_pos(
            lay_pop.x + ui_pad_menu.w + 24,
            lay_pop.y + lay_pop.h - ui_pad_menu.h - ui_row_h / 2));
    expect_eq(l1->active_layer, bottom_layer);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_status, str_lit("layer_popover"))));

    chrome_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case workspace_tests[] = {
    test_case(workspace_rail_menu_tools_and_compact),
    test_case(workspace_rail_checked_resync),
    test_case(workspace_status_popovers_hints_log_and_zoom),
    test_case(workspace_status_popover_scroll),
    test_case(workspace_status_hints_centered_and_icons),
    test_case(workspace_tools_drawers_and_assets_context),
    test_case(workspace_area_pick_and_op_pick),
    test_case(workspace_lighting_tool_and_cookie_pick),
    test_case(workspace_f12_everywhere),
};
