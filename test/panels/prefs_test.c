/* prefs_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// general tab: quality dropdown & draft mode toggle round-trip
// -----------------------------------------------------------------------------

static void prefs_test_pick_quality(size_t index)
{
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_light_quality");
    struct rect menu_r = chrome_elem_rect(chrome_view_prefs, str_lit("menu"));
    require(expect_gt(menu_r.w, 0));
    test_chrome_click_pos(make_pos(
            menu_r.x + menu_r.w / 2,
            menu_r.y + ui_st.menu.pad.h + (unit) index * ui_st.menu.row.h +
            ui_st.menu.row.h / 2));
}

static void t_prefs_general_quality_and_draft(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("locus_prefs_ui_XXXXXX");
    require(expect(tmp.ok));

    char cfg_file[PATH_MAX] = {0};
    test_join_path(cfg_file, sizeof(cfg_file), tmp.path, "locus.cfg");

    panels_test_begin();
    session_set_cfg_path(make_str_cstr(cfg_file));
    engine_step();

    expect_eq(session_light_quality(), map_light_quality_auto);
    expect_eq(session_draft_mode(), map_draft_auto);

    chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_general);
    engine_step();
    require(expect(!rect_is_nil(chrome_elem_rect(chrome_view_prefs, str_lit("prefs_light_quality")))));
    require(expect(!rect_is_nil(chrome_elem_rect(chrome_view_prefs, str_lit("prefs_draft_auto")))));
    require(expect(!rect_is_nil(chrome_elem_rect(chrome_view_prefs, str_lit("prefs_draft_on")))));
    require(expect(!rect_is_nil(chrome_elem_rect(chrome_view_prefs, str_lit("prefs_draft_off")))));

    // Select High (index 1) + Draft On -> Apply -> persisted & reloaded.
    prefs_test_pick_quality(1U);
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_draft_on");
    expect_eq(session_light_quality(), map_light_quality_auto);
    expect_eq(session_draft_mode(), map_draft_auto);
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_apply");
    expect_eq(session_light_quality(), map_light_quality_high);
    expect_eq(session_draft_mode(), map_draft_on);

    // Cycle Medium (index 2), Low (index 3) + Draft Off, Auto (index 0) + Draft Auto.
    chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_general);
    engine_step();
    prefs_test_pick_quality(3U);
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_draft_off");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_apply");
    expect_eq(session_light_quality(), map_light_quality_low);
    expect_eq(session_draft_mode(), map_draft_off);

    // Cancel preserves previously applied quality & draft.
    chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_general);
    engine_step();
    prefs_test_pick_quality(0U);
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_draft_auto");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_cancel");
    expect_eq(session_light_quality(), map_light_quality_low);
    expect_eq(session_draft_mode(), map_draft_off);

    // Reload from disk matches persisted values.
    struct map_prefs_cfg loaded = {0};
    expect(map_prefs_cfg_load(&loaded, make_str_cstr(cfg_file)));
    expect_eq(loaded.light_quality, map_light_quality_low);
    expect_eq(loaded.draft_mode, map_draft_off);

    panels_test_end();
}


static void t_prefs_general_gpu_cache_auto_and_slider(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("locus_prefs_cache_XXXXXX");
    require(expect(tmp.ok));

    char cfg_file[PATH_MAX] = {0};
    test_join_path(cfg_file, sizeof(cfg_file), tmp.path, "locus.cfg");

    panels_test_begin();
    session_set_cfg_path(make_str_cstr(cfg_file));
    engine_step();

    expect_eq(session_gpu_cache_mb(), map_prefs_gpu_cache_auto_mb);

    chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_general);
    engine_step();

    struct ui_panel *p = ui_focus_panel();
    require_not_null(p);
    struct ui_button *auto_btn =
        (struct ui_button *) ui_layout_find_id(&p->layout, str_lit("prefs_gpu_cache_auto"));
    struct ui_slider *slider =
        (struct ui_slider *) ui_layout_find_id(&p->layout, str_lit("prefs_gpu_cache"));
    require_not_null(auto_btn);
    require_not_null(slider);

    uint32_t expected_auto = map_prefs_clamp_gpu_mb(engine_gpu_profile().auto_cache_mb);
    expect(ui_button_checked(auto_btn));
    expect_eq(ui_slider_u32(slider), expected_auto);

    // Moving slider sets explicit MiB and unchecks Auto.
    struct rect sr = chrome_elem_rect(chrome_view_prefs, str_lit("prefs_gpu_cache"));
    require(expect_gt(sr.w, 0));
    ev_inject_mouse(make_pos(sr.x + 8, sr.y + sr.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(make_pos(sr.x + sr.w - 12, sr.y + sr.h / 2), true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();

    uint32_t picked = ui_slider_u32(slider);
    expect_gt(picked, expected_auto);
    expect(!ui_button_checked(auto_btn));
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_apply");
    expect_eq(session_gpu_cache_mb(), picked);

    // Reopen, click Auto -> checks Auto, snaps slider to auto_cache_mb, persists (gpu-cache-mb auto).
    chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_general);
    engine_step();
    p = ui_focus_panel();
    require_not_null(p);
    auto_btn = (struct ui_button *) ui_layout_find_id(&p->layout, str_lit("prefs_gpu_cache_auto"));
    slider = (struct ui_slider *) ui_layout_find_id(&p->layout, str_lit("prefs_gpu_cache"));
    require_not_null(auto_btn);
    require_not_null(slider);
    expect(!ui_button_checked(auto_btn));
    expect_eq(ui_slider_u32(slider), picked);

    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_gpu_cache_auto");
    expect(ui_button_checked(auto_btn));
    expect_eq(ui_slider_u32(slider), expected_auto);
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_apply");
    expect_eq(session_gpu_cache_mb(), map_prefs_gpu_cache_auto_mb);

    struct map_prefs_cfg loaded = {0};
    expect(map_prefs_cfg_load(&loaded, make_str_cstr(cfg_file)));
    expect_eq(loaded.gpu_cache_mb, map_prefs_gpu_cache_auto_mb);

    panels_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case prefs_tests[] = {
    test_case(prefs_general_quality_and_draft),
    test_case(prefs_general_gpu_cache_auto_and_slider),
};
