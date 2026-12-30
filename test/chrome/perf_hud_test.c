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

    // Shift+F3 while hidden opens HUD immediately and enables Tier-2 profiling.
    chrome_test_press_key(ev_key_f3, ev_mods_shift);
    engine_step();
    expect(chrome_visible(chrome_view_perf_hud));
    expect(engine_perf_detailed());

    chrome_test_press_key(ev_key_f3, ev_mods_nil);
    engine_step();
    expect(!chrome_visible(chrome_view_perf_hud));
    expect(!engine_perf_detailed());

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
    expect_eq(compact_r.w, 268);

    // Check exposed element list.
    locus_cleanup(arr_cleanup) ui_id_arr ids = {0};
    chrome_elem_list(chrome_view_perf_hud, &ids);
    expect_eq(ids.len, 6U);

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

    // Click Expand -> width transitions from 268 to 344 and visuals change.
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

    // Click Reset Peaks, then Resume, then verify Shift+F3 toggles the Pause button state, then Collapse.
    struct rect pause_r = chrome_elem_rect(chrome_view_perf_hud, str_lit("pause"));
    require(expect_gt(pause_r.w, 0));
    chrome_test_click_elem(test_loc_here(), chrome_view_perf_hud, "reset");
    chrome_test_click_elem(test_loc_here(), chrome_view_perf_hud, "pause");
    ev_inject_mouse(outside_hud, true);
    engine_step();
    locus_cleanup(image_free) struct image img_resumed = engine_capture();

    chrome_test_press_key(ev_key_f3, ev_mods_shift);
    engine_step();
    locus_cleanup(image_free) struct image img_shift_paused = engine_capture();
    expect(chrome_test_rects_differ(&img_resumed, &img_shift_paused, pause_r));

    chrome_test_press_key(ev_key_f3, ev_mods_shift);
    engine_step();
    locus_cleanup(image_free) struct image img_shift_resumed = engine_capture();
    expect(chrome_test_rects_differ(&img_shift_paused, &img_shift_resumed, pause_r));

    chrome_test_click_elem(test_loc_here(), chrome_view_perf_hud, "expand");
    engine_step();
    expect_eq(chrome_elem_rect(chrome_view_perf_hud, str_lit("panel")).w, 268);

    // Verify F12 dump telemetry output.
    locus_cleanup(strbuf_free) struct strbuf dump = {0};
    chrome_perf_hud_dump(&dump);
    struct str ds = strbuf_str(&dump);
    expect(str_contains(ds, str_lit("perf: renderer=")));
    expect(str_contains(ds, str_lit("perf: frame=")));
    expect(str_contains(ds, str_lit("perf: stages_ms:")));
    expect(str_contains(ds, str_lit("perf: vram ")));
    expect(str_contains(ds, str_lit("perf: vram_cats:")));
    expect(str_contains(ds, str_lit("perf: gpu_cache=auto(")));
    expect(str_contains(ds, str_lit("lru_used=")));
    expect(str_contains(ds, str_lit("max_px=")));
    expect(str_contains(ds, str_lit("over_budget=")));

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

struct perf_hud_home_guard
{
    bool had_home;
    struct strbuf saved;
};

static void perf_hud_home_guard_restore(struct perf_hud_home_guard *g)
{
    if (g->had_home) setenv("HOME", strbuf_cstr(&g->saved), 1);
    else unsetenv("HOME");
    strbuf_free(&g->saved);
}

static void t_perf_hud_mount_user_assets_opts(void)
{
    const char *prev_home = getenv("HOME");
    locus_cleanup(perf_hud_home_guard_restore) struct perf_hud_home_guard home_guard = {
        .had_home = prev_home != nullptr,
        .saved = prev_home ? strbuf_from(make_str_cstr(prev_home)) : (struct strbuf) {0},
    };

    struct test_tmp_dir tmp = test_tmp_dir_open("/tmp/locus_perf_hud_home_XXXXXX");
    require(tmp.ok);
    require(setenv("HOME", tmp.path, 1) == 0);

    locus_cleanup(strbuf_free) struct strbuf locus_dir = {0};
    locus_cleanup(strbuf_free) struct strbuf assets_dir = {0};
    locus_cleanup(strbuf_free) struct strbuf cache_dir = {0};
    locus_cleanup(strbuf_free) struct strbuf cfg_path = {0};
    locus_cleanup(strbuf_free) struct strbuf idx_path = {0};
    locus_cleanup(strbuf_free) struct strbuf thumbs_dir = {0};
    path_join(&locus_dir, make_str_cstr(tmp.path), str_lit(".locus"));
    path_join(&assets_dir, strbuf_str(&locus_dir), str_lit("assets"));
    path_join(&cache_dir, strbuf_str(&locus_dir), str_lit("cache"));
    path_join(&cfg_path, strbuf_str(&locus_dir), str_lit("assets.cfg"));
    path_join(&idx_path, strbuf_str(&cache_dir), str_lit("assets.idx"));
    path_join(&thumbs_dir, strbuf_str(&cache_dir), str_lit("thumbs"));

    test_chrome_write_png(test_loc_here(), strbuf_str(&assets_dir),
            "textures/terrain/cobble.png", 24, make_rgba(120, 120, 130, 255));

    // Seed ~/.locus/cache/assets.idx via an explicit seed DB, then remove assets.cfg
    // so we can verify read-only mount neither creates assets.cfg nor mutates cache/.
    struct assets_db *seed = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = strbuf_str(&cfg_path),
        .cache_dir = strbuf_str(&cache_dir),
        .default_root = strbuf_str(&assets_dir),
    });
    require_not_null(seed);
    require(assets_db_scan_sync(seed));
    assets_db_free(seed);
    if (file_exists(strbuf_str(&cfg_path)))
        (void) file_remove(strbuf_str(&cfg_path));
    require(!file_exists(strbuf_str(&cfg_path)));
    require(file_exists(strbuf_str(&idx_path)));

    locus_cleanup(strbuf_free) struct strbuf idx_before = {0};
    require(file_read_all(strbuf_str(&idx_path), 1U << 20, &idx_before));
    struct file_info fi_before = {0};
    require(file_stat(strbuf_str(&idx_path), &fi_before));

    // 1. mount_user_assets = false isolates from ~/.locus.
    engine_test_init(make_rect(0, 0, 800, 600));
    ev_inject_reset();
    chrome_init((struct chrome_opts) {
        .user_cfg = false,
        .mount_user_assets = false,
    });
    chrome_reset();
    engine_set_host(chrome_test_host());
    engine_step();
    {
        struct assets_query_res res = {0};
        assets_query(session_assets_db(), (struct assets_query_opts) {0}, &res);
        expect_eq(res.ids.len, 0U);
        assets_query_res_free(&res);
    }
    chrome_test_end();

    // 2. mount_user_assets = true loads ~/.locus/cache/assets.idx strictly read-only.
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
    struct assets_db *db = session_assets_db();
    require_not_null(db);

    struct assets_query_res res = {0};
    assets_query(db, (struct assets_query_opts) {0}, &res);
    require(expect_eq(res.ids.len, 1U));
    asset_id id = res.ids.v[0];
    assets_query_res_free(&res);

    // Exercise config, thumbnail decode, cache clear, and rescan mutations; none may touch disk.
    (void) assets_db_toggle_favorite(db, id);
    (void) assets_db_set_pack_disabled(db, str_lit("default"), true);
    (void) assets_db_set_pack_disabled(db, str_lit("default"), false);
    struct assets_ui_cfg ucfg = { .favorites_only = true };
    assets_db_set_ui_profile(db, str_lit("area"), &ucfg);
    locus_cleanup(image_free) struct image thumb = {0};
    expect(assets_db_decode_thumb_sync(db, id, &thumb));
    expect(!image_is_nil(thumb));
    expect(assets_db_thumb_cache_clear(db));
    expect(assets_db_scan_sync(db));

    chrome_test_end();

    expect(!file_exists(strbuf_str(&cfg_path)));
    expect(!path_is_dir(strbuf_str(&thumbs_dir)));
    locus_cleanup(strbuf_free) struct strbuf idx_after = {0};
    require(file_read_all(strbuf_str(&idx_path), 1U << 20, &idx_after));
    struct file_info fi_after = {0};
    require(file_stat(strbuf_str(&idx_path), &fi_after));
    expect(str_eq(strbuf_str(&idx_before), strbuf_str(&idx_after)));
    expect_eq(fi_after.mtime, fi_before.mtime);

    test_tmp_dir_close(&tmp);
}

static void t_perf_hud_overlap_isolation(void)
{
    chrome_ws_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(340, 480),
        .no_msaa = true,
    });
    engine_step();

    // Open Scene on the left (w=250, x=[38..288]) and F3 HUD (w=268, x=[64..332]) so
    // HUD's pause button and Scene's right resize grip both fall inside the overlap.
    chrome_show_slot(chrome_view_scene, chrome_slot_left);
    chrome_test_press_key(ev_key_f3, ev_mods_nil);
    for (int i = 0; i < 6; ++i) engine_step();

    struct rect scene_r = chrome_elem_rect(chrome_view_scene, str_lit("panel"));
    struct rect hud_r = chrome_elem_rect(chrome_view_perf_hud, str_lit("panel"));
    struct rect pause_r = chrome_elem_rect(chrome_view_perf_hud, str_lit("pause"));
    require(expect_gt(scene_r.w, 0));
    require(expect_gt(hud_r.w, 0));
    require(expect(rect_intersects(scene_r, hud_r)));
    struct pos pause_pos = make_pos(pause_r.x + pause_r.w / 2, pause_r.y + pause_r.h / 2);
    require(expect(rect_contains(scene_r, pause_pos)));

    // Hovering pause button over overlapping Scene preserves HUD tooltip and clears cursor_panel.
    ev_inject_mouse(pause_pos, true);
    engine_step();
    expect(ui_tooltip_active());
    expect(str_eq(ui_tooltip_str(), str_lit("Pause & Inspect")));
    expect_null(chrome_cursor_panel());

    // Hovering Scene's right resize grip inside HUD must not trigger hresize or cursor_panel.
    struct pos grip_pos = make_pos(scene_r.x + scene_r.w - 1, hud_r.y + hud_r.h / 2);
    require(expect(rect_contains(hud_r, grip_pos)));
    ev_inject_mouse(grip_pos, true);
    engine_step();
    expect_ne(engine_test_cursor(), engine_cursor_hresize);
    expect_null(chrome_cursor_panel());

    chrome_ws_test_headless_end();
}

static void t_perf_hud_paused_reset_peaks(void)
{
    chrome_ws_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(1280, 800),
        .no_msaa = true,
    });
    engine_step();

    chrome_test_press_key(ev_key_f3, ev_mods_nil);
    chrome_test_click_elem(test_loc_here(), chrome_view_perf_hud, "expand");
    chrome_hide(chrome_view_tool);
    engine_step();

    struct rect exp_r = chrome_elem_rect(chrome_view_perf_hud, str_lit("panel"));
    require(expect_eq(exp_r.w, 344));

    // Pause first so hud->last_seen_seq freezes, then place a static light while paused
    // and return to Select tool so subsequent idle frames have zero lighting pass work.
    chrome_test_click_elem(test_loc_here(), chrome_view_perf_hud, "pause");
    chrome_test_press_key('l', ev_mods_nil);
    chrome_hide(chrome_view_tool);
    struct rect canvas_r = session_canvas_rect();
    ev_inject_mouse(make_pos(canvas_r.x + 120, canvas_r.y + canvas_r.h / 2), true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    engine_step();
    ev_inject_button_clicks(ev_button_left, ev_state_up, ev_mods_nil, 2);
    engine_step();
    chrome_test_press_key('v', ev_mods_nil);
    chrome_hide(chrome_view_tool);
    for (int i = 0; i < 4; ++i) engine_step();

    // Reset Peaks while Paused, then Resume.
    chrome_test_click_elem(test_loc_here(), chrome_view_perf_hud, "reset");
    chrome_test_click_elem(test_loc_here(), chrome_view_perf_hud, "pause");
    engine_step();

    // Lighting stage rows (Light: Heights .. Light: Denoise) in the Peak column must stay
    // at 0.0 (no backfill from the pre-reset light-placement frame), matching a fresh reset.
    struct rect stage_peak_col = make_rect(exp_r.x + exp_r.w - 54, exp_r.y + 242, 48, 68);
    locus_cleanup(image_free) struct image img_resumed = engine_capture();

    chrome_test_click_elem(test_loc_here(), chrome_view_perf_hud, "reset");
    engine_step();
    locus_cleanup(image_free) struct image img_fresh_reset = engine_capture();
    expect(!chrome_test_rects_differ(&img_resumed, &img_fresh_reset, stage_peak_col));

    chrome_ws_test_headless_end();
}

static void t_perf_hud_modal_steals_capture(void)
{
    chrome_ws_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(1280, 800),
        .no_msaa = true,
    });
    engine_step();

    chrome_test_press_key(ev_key_f3, ev_mods_nil);
    chrome_hide(chrome_view_tool);
    engine_step();

    struct rect panel_r = chrome_elem_rect(chrome_view_perf_hud, str_lit("panel"));
    require(expect_eq(panel_r.w, 268));
    struct pos exp_p = {0};
    require(expect(chrome_elem_pos(chrome_view_perf_hud, str_lit("expand"), &exp_p)));

    // Press left button on Expand, then open Shortcuts modal mid-click (stealing capture).
    ev_inject_mouse(exp_p, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();

    chrome_test_press_key('?', ev_mods_nil);
    require(expect(ui_overlay_has_modal()));

    // Release while modal is open, then dismiss modal with Escape.
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    chrome_test_press_key(ev_key_escape, ev_mods_nil);
    require(expect(!ui_overlay_has_modal()));

    // A fresh drag starting on canvas and ending over Expand must NOT trigger a phantom click.
    struct rect canvas_r = session_canvas_rect();
    ev_inject_mouse(make_pos(canvas_r.x + 80, canvas_r.y + 80), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(exp_p, true);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();

    expect_eq(chrome_elem_rect(chrome_view_perf_hud, str_lit("panel")).w, 268);

    chrome_ws_test_headless_end();
}

static void t_perf_hud_record_shortcut_and_button(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
        test_tmp_dir_open("locus_hud_rec_XXXXXX");
    require(expect(dir.ok));

    locus_cleanup(strbuf_free) struct strbuf out_p = {0};
    strbuf_setf(&out_p, "%s/live.json", dir.path);
    engine_perf_rec_set_out(strbuf_str(&out_p));

    chrome_ws_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(1280, 800),
        .no_msaa = true,
    });
    engine_step();

    // Ctrl+Shift+F3 starts recording even while the Perf HUD is hidden.
    expect(!chrome_visible(chrome_view_perf_hud));
    expect(!engine_perf_rec_active());
    chrome_test_press_key(ev_key_f3, ev_mods_ctrl | ev_mods_shift);
    expect(engine_perf_rec_active());
    expect(engine_perf_detailed());

    for (int i = 0; i < 4; ++i) engine_step();

    // Open HUD via F3, verify Record button is exposed, and click it to stop & save.
    chrome_test_press_key(ev_key_f3, ev_mods_nil);
    engine_step();
    struct rect rec_r = chrome_elem_rect(chrome_view_perf_hud, str_lit("record"));
    require(expect_gt(rec_r.w, 0));

    chrome_test_click_elem(test_loc_here(), chrome_view_perf_hud, "record");
    engine_step();
    expect(!engine_perf_rec_active());
    expect(file_exists(strbuf_str(&out_p)));

    locus_cleanup(strbuf_free) struct strbuf dump = {0};
    chrome_perf_hud_dump(&dump);
    expect(str_contains(strbuf_str(&dump), str_lit("quality=")));
    expect(str_contains(strbuf_str(&dump), str_lit("draft=")));
    expect(str_contains(strbuf_str(&dump), str_lit("eff_scale=")));

    chrome_ws_test_headless_end();
    engine_perf_rec_set_out(str_nil());
}

static void t_perf_hud_vram_over_budget_notice(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_hud_vram_XXXXXX");
    require(expect(tmp.ok));

    locus_cleanup(strbuf_free) struct strbuf root_dir = {0};
    path_join(&root_dir, make_str_cstr(tmp.path), str_lit("assets"));
    test_chrome_write_png(test_loc_here(), strbuf_str(&root_dir),
            "objects/props/crate.png", 64, make_rgba(180, 120, 60, 255));

    chrome_ws_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(800, 600),
        .no_msaa = true,
    });
    struct assets_db *db = session_assets_db();
    require_not_null(db);
    require(assets_db_add_root(db, strbuf_str(&root_dir), asset_kind_object));
    require(assets_db_scan_sync(db));

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    struct str rid = strbuf_str(&assets_db_cfg(db)->roots.v[0].id);
    locus_cleanup(strbuf_free) struct strbuf uri = {0};
    strbuf_setf(&uri, "fs:%.*s/objects/props/crate.png", str_fmt(rid));
    asset_id aid = assets_uri_id(strbuf_str(&uri));

    struct map_object obj = map_object_default();
    obj.pos = make_pt(m->grid.w * 0.5, m->grid.h * 0.5);
    map_asset_ref_set(&obj.asset, strbuf_str(&uri), 64, 64);
    require(expect_ne(session_add_object(lvl->active_layer, &obj), map_id_nil));
    map_object_free(&obj);

    // Pre-decode canvas texture so it draws immediately during engine_step().
    (void) assets_db_tex_get(db, aid);
    chrome_drain_assets();
    expect(!assets_db_tex_get(db, aid).pending);

    // Shrink budget below single 64x64 texture (21845 B), trigger enqueue, and wait
    // for upload via assets_db_poll() so the next 2 rendered frames are deterministic.
    assets_db_set_canvas_budget(db, 10000U);
    engine_step();
    sys_ts deadline = sys_now() + 5 * sys_sec;
    while (assets_db_pending(db) && sys_now() < deadline) {
        sys_sleep_until(sys_now() + 2 * sys_msec);
        (void) assets_db_poll(db);
    }
    expect_eq(assets_db_gpu_stats(db).canvas.count, 1U);
    expect(!chrome_status_log_active());

    // Frame 1 over budget: no warning yet (requires 2 consecutive frames).
    test_stderr_clear();
    engine_step();
    expect(assets_db_gpu_stats(db).over_budget);
    expect(!chrome_status_log_active());

    // Frame 2 consecutive over budget: emits one non-blocking st_warn notice.
    engine_step();
    expect(chrome_status_log_active());
    char wlog[512] = {0};
    expect_gt(test_stderr_read(wlog, sizeof(wlog)), 0U);
    expect_not_null(strstr(wlog, "Visible textures"));
    expect_not_null(strstr(wlog, "exceed"));

    // Dismiss and step frame 3: does not spam again under unchanged budget.
    chrome_test_click_elem(test_loc_here(), chrome_view_status, "center");
    expect(!chrome_status_log_active());
    test_stderr_clear();
    engine_step();
    expect(!chrome_status_log_active());

    // Budget change re-arms notice: 1st frame silent, 2nd consecutive frame warns once.
    assets_db_set_canvas_budget(db, 12000U);
    engine_step();
    deadline = sys_now() + 5 * sys_sec;
    while (assets_db_pending(db) && sys_now() < deadline) {
        sys_sleep_until(sys_now() + 2 * sys_msec);
        (void) assets_db_poll(db);
    }
    engine_step();
    expect(!chrome_status_log_active());
    engine_step();
    expect(chrome_status_log_active());

    // Explicit MiB budget reflects in perf_hud_dump().
    struct map_prefs_cfg prefs = *session_prefs();
    prefs.gpu_cache_mb = 256;
    expect(session_apply_prefs((struct session_prefs_update) { .prefs = &prefs }));
    locus_cleanup(strbuf_free) struct strbuf dump = {0};
    chrome_perf_hud_dump(&dump);
    expect(str_contains(strbuf_str(&dump), str_lit("perf: gpu_cache=256MiB")));

    chrome_ws_test_headless_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case perf_hud_tests[] = {
    test_case(perf_hud_toggles_and_detailed_lifecycle),
    test_case(perf_hud_interactions_and_layout),
    test_case(perf_hud_tiny_window_clamping),
    test_case(perf_hud_mount_user_assets_opts),
    test_case(perf_hud_overlap_isolation),
    test_case(perf_hud_paused_reset_peaks),
    test_case(perf_hud_modal_steals_capture),
    test_case(perf_hud_record_shortcut_and_button),
    test_case(perf_hud_vram_over_budget_notice),
};
