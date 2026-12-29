/* perf_hud_test.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// toggles, detailed mode, & rail menu
// -----------------------------------------------------------------------------

static void t_perf_hud_toggles_and_detailed_lifecycle(void)
{
    chrome_ws_test_begin();
    engine_step();

    expect(!chrome_visible(chrome_view_perf_hud));
    expect(!engine_perf_detailed());
    expect(rect_is_nil(chrome_elem_rect(chrome_view_perf_hud, str_lit("panel"))));

    // F3 opens HUD and enables Tier-2 detailed profiling.
    chrome_test_press_key(ev_key_f3, ev_mods_nil);
    engine_step();
    expect(chrome_visible(chrome_view_perf_hud));
    expect(engine_perf_detailed());
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_perf_hud, str_lit("panel"))));

    // F3 again hides HUD and clears Tier-2 detailed profiling.
    chrome_test_press_key(ev_key_f3, ev_mods_nil);
    engine_step();
    expect(!chrome_visible(chrome_view_perf_hud));
    expect(!engine_perf_detailed());
    expect(rect_is_nil(chrome_elem_rect(chrome_view_perf_hud, str_lit("panel"))));

    // Rail menu row 8 toggles perf_hud and reflects checked state.
    chrome_test_click_elem(test_loc_here(), chrome_view_rail, "menu_btn");
    struct rect menu_r = chrome_elem_rect(chrome_view_rail, str_lit("menu"));
    require(expect_gt(menu_r.w, 0));
    unit y_hud = menu_r.y + ui_st.menu.pad.h + 8 * ui_st.menu.row.h + 2 * ui_st.menu.sep.h +
                 ui_st.menu.row.h / 2;
    test_chrome_click_pos(make_pos(menu_r.x + menu_r.w / 2, y_hud));
    engine_step();
    expect(chrome_visible(chrome_view_perf_hud));
    expect(engine_perf_detailed());

    // chrome_reset() hides HUD and clears detailed profiling.
    chrome_reset();
    engine_step();
    expect(!chrome_visible(chrome_view_perf_hud));
    expect(!engine_perf_detailed());

    // Re-open HUD and verify chrome_close() clears engine_perf_detailed() even without hide().
    chrome_show(chrome_view_perf_hud);
    engine_step();
    expect(chrome_visible(chrome_view_perf_hud));
    expect(engine_perf_detailed());

    chrome_test_end();
    expect(!engine_perf_detailed());
}


// -----------------------------------------------------------------------------
// expand, pause/inspect, reset, occlusion, & right-drawer shift
// -----------------------------------------------------------------------------

static void t_perf_hud_interactions_and_layout(void)
{
    chrome_ws_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(1280, 800),
        .no_msaa = true,
    });
    engine_step();

    // Open HUD via F3 and step frames so history has ready entries.
    chrome_test_press_key(ev_key_f3, ev_mods_nil);
    for (int i = 0; i < 12; ++i) engine_step();

    struct rect compact_r = chrome_elem_rect(chrome_view_perf_hud, str_lit("panel"));
    require(expect_gt(compact_r.w, 0));
    expect_eq(compact_r.w, 248);

    // Check exposed element list.
    locus_cleanup(arr_cleanup) ui_id_arr ids = {0};
    chrome_elem_list(chrome_view_perf_hud, &ids);
    expect_eq(ids.len, 5U);

    // Occlusion inside HUD vs outside HUD, and clicks over HUD do not leak to canvas.
    struct pos in_hud = make_pos(compact_r.x + 12, compact_r.y + 12);
    struct pos outside_hud = make_pos(compact_r.x - 40, compact_r.y + 40);
    expect(chrome_point_occluded(in_hud));
    expect(!chrome_point_occluded(outside_hud));

    session_set_tool(session_tool_light);
    chrome_hide(chrome_view_tool);
    engine_step();
    size_t hist_before = hist_count(session_hist());
    ev_inject_mouse(in_hud, true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    engine_step();
    ev_inject_button_clicks(ev_button_left, ev_state_up, ev_mods_nil, 2);
    engine_step();
    expect_eq(session_select_count(), 0U);
    expect_eq(hist_count(session_hist()), hist_before);
    session_set_tool(session_tool_select);
    engine_step();

    // Opening Assets on right shifts HUD left so it never overlaps Assets.
    chrome_show_slot(chrome_view_assets, chrome_slot_right);
    engine_step();
    struct rect assets_r = chrome_elem_rect(chrome_view_assets, str_lit("panel"));
    struct rect shifted_r = chrome_elem_rect(chrome_view_perf_hud, str_lit("panel"));
    require(expect_gt(assets_r.w, 0));
    expect_le(shifted_r.x + shifted_r.w, assets_r.x);
    expect_lt(shifted_r.x, compact_r.x);
    chrome_hide(chrome_view_assets);
    engine_step();

    // Click Expand -> width transitions from 248 to 344 and visuals change.
    locus_cleanup(image_free) struct image img_compact = engine_capture();
    chrome_test_click_elem(test_loc_here(), chrome_view_perf_hud, "expand");
    engine_step();
    struct rect exp_r = chrome_elem_rect(chrome_view_perf_hud, str_lit("panel"));
    expect_eq(exp_r.w, 344);
    expect_gt(exp_r.h, compact_r.h);
    locus_cleanup(image_free) struct image img_expanded = engine_capture();
    expect(chrome_test_rects_differ(&img_compact, &img_expanded, exp_r));

    // Click Pause -> enters paused mode and freezes ring; hovering different bars
    // changes the selected spike bar and expanded breakdown visuals.
    chrome_test_click_elem(test_loc_here(), chrome_view_perf_hud, "pause");
    engine_step();
    struct rect hist_r = chrome_elem_rect(chrome_view_perf_hud, str_lit("histogram"));
    require(expect_gt(hist_r.w, 0));

    unit bar_y = hist_r.y + hist_r.h - 12;
    ev_inject_mouse(make_pos(hist_r.x + hist_r.w - 6, bar_y), true);
    engine_step();
    locus_cleanup(image_free) struct image img_bar_newest = engine_capture();
    expect(chrome_test_rects_differ(&img_expanded, &img_bar_newest, exp_r));

    ev_inject_mouse(make_pos(hist_r.x + hist_r.w - 24, bar_y), true);
    engine_step();
    locus_cleanup(image_free) struct image img_bar_older = engine_capture();
    expect(chrome_test_rects_differ(&img_bar_newest, &img_bar_older, exp_r));

    // Click Reset Peaks, then Resume, then Collapse.
    chrome_test_click_elem(test_loc_here(), chrome_view_perf_hud, "reset");
    chrome_test_click_elem(test_loc_here(), chrome_view_perf_hud, "pause");
    chrome_test_click_elem(test_loc_here(), chrome_view_perf_hud, "expand");
    engine_step();
    expect_eq(chrome_elem_rect(chrome_view_perf_hud, str_lit("panel")).w, 248);

    // Verify F12 dump telemetry output.
    locus_cleanup(strbuf_free) struct strbuf dump = {0};
    chrome_perf_hud_dump(&dump);
    struct str ds = strbuf_str(&dump);
    expect(str_contains(ds, str_lit("perf: renderer=")));
    expect(str_contains(ds, str_lit("perf: frame=")));
    expect(str_contains(ds, str_lit("perf: stages_ms:")));
    expect(str_contains(ds, str_lit("perf: vram ")));
    expect(str_contains(ds, str_lit("perf: vram_cats:")));

    chrome_ws_test_headless_end();
}

static void t_perf_hud_tiny_window_clamping(void)
{
    // Tiny window clamping (200x150) — zero crash, zero overflow outside canvas.
    chrome_ws_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(200, 150),
        .no_msaa = true,
    });
    engine_step();

    chrome_test_press_key(ev_key_f3, ev_mods_nil);
    engine_step();
    struct rect tiny_hud = chrome_elem_rect(chrome_view_perf_hud, str_lit("panel"));
    expect_gt(tiny_hud.w, 0);
    expect_gt(tiny_hud.h, 0);
    expect_ge(tiny_hud.x, ui_rail_w);
    expect_le(tiny_hud.x + tiny_hud.w, 200);
    expect_le(tiny_hud.y + tiny_hud.h, 150 - ui_status_h);

    chrome_test_click_elem(test_loc_here(), chrome_view_perf_hud, "expand");
    engine_step();
    struct rect tiny_exp = chrome_elem_rect(chrome_view_perf_hud, str_lit("panel"));
    expect_ge(tiny_exp.x, ui_rail_w);
    expect_le(tiny_exp.x + tiny_exp.w, 200);
    expect_le(tiny_exp.y + tiny_exp.h, 150 - ui_status_h);
    expect_eq(glad_glGetError(), chrome_gl_no_error);

    chrome_ws_test_headless_end();
}

static void t_perf_hud_mount_user_assets_opts(void)
{
    engine_test_init(make_rect(0, 0, 800, 600));
    ev_inject_reset();
    chrome_init((struct chrome_opts) {
        .user_cfg = false,
        .mount_user_assets = true,
    });
    chrome_reset();
    engine_set_host(chrome_test_host());
    engine_step();

    expect(!chrome_is_user_cfg());
    expect_not_null(session_assets_db());

    chrome_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case perf_hud_tests[] = {
    test_case(perf_hud_toggles_and_detailed_lifecycle),
    test_case(perf_hud_interactions_and_layout),
    test_case(perf_hud_tiny_window_clamping),
    test_case(perf_hud_mount_user_assets_opts),
};
