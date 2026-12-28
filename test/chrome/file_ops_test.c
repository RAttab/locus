/* file_ops_test.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void file_ops_click_elem(struct test_loc loc, const char *elem)
{
    test_scope_push(loc, "file_elem=%s", elem);
    struct rect r = chrome_file_elem(make_str_cstr(elem));
    require(expect_gt(r.w, 0));
    require(expect_gt(r.h, 0));
    struct pos p = make_pos(r.x + r.w / 2, r.y + r.h / 2);
    ev_inject_mouse(p, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// session_cfg round-trip, recent dedup/cap & capture/apply
// -----------------------------------------------------------------------------

static void t_file_ops_session_cfg_roundtrip_and_recent(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_chrome_scfg_XXXXXX");
    require(dir.ok);

    // 1. Recent list deduplicates, promotes to index 0, and caps at 8.
    locus_cleanup(chrome_session_cfg_free) struct chrome_session_cfg cfg = {0};
    for (int i = 0; i < 10; ++i) {
        char buf[PATH_MAX] = {0};
        snprintf(buf, sizeof(buf), "%s/map %02d.locus", dir.path, i);
        chrome_session_cfg_push_recent(&cfg, make_str_cstr(buf));
    }
    expect_eq(cfg.recent.len, chrome_recent_max);

    char promoted[PATH_MAX] = {0};
    test_join_path(promoted, sizeof(promoted), dir.path, "map 04.locus");
    chrome_session_cfg_push_recent(&cfg, make_str_cstr(promoted));
    expect_eq(cfg.recent.len, chrome_recent_max);
    expect_str_eq(strbuf_cstr(&cfg.recent.v[0]), promoted);

    // 2. Save & load round-trip via mem and config_splice_form().
    strbuf_set(&cfg.last_map, make_str_cstr(promoted));
    cfg.cam = (typeof(cfg.cam)) { .x = 12.5, .y = 7.25, .zoom = 1.5, .valid = true };
    cfg.active_level_seq = 42;
    cfg.active_layer_seq = 99;
    cfg.tool = session_tool_wall;
    cfg.left_view = chrome_view_scene;
    cfg.left_w = 290;
    cfg.right_view = chrome_view_assets;
    cfg.right_w = 340;
    cfg.toggles = (typeof(cfg.toggles)) {
        .snap = false, .grid = true, .lighting = true,
        .ruler = false, .coords = true, .hi = true, .has_toggles = true,
    };
    arr_push(&cfg.sections, ((struct chrome_section_cfg) {
        .id = strbuf_from(str_lit("map_sec_resize")), .open = true,
    }));
    arr_push(&cfg.sections, ((struct chrome_section_cfg) {
        .id = strbuf_from(str_lit("map_sec_grid")), .open = false,
    }));

    locus_cleanup(strbuf_free) struct strbuf mem = {0};
    expect(chrome_session_cfg_save_mem(&cfg, &mem));

    locus_cleanup(chrome_session_cfg_free) struct chrome_session_cfg loaded = {0};
    expect(chrome_session_cfg_load_mem(&loaded, str_lit("mem.cfg"), strbuf_str(&mem)));
    expect_str_eq(strbuf_cstr(&loaded.last_map), promoted);
    expect(loaded.cam.valid);
    expect_near(loaded.cam.x, 12.5, 1e-9);
    expect_near(loaded.cam.y, 7.25, 1e-9);
    expect_near(loaded.cam.zoom, 1.5, 1e-9);
    expect_eq(loaded.active_level_seq, 42ULL);
    expect_eq(loaded.active_layer_seq, 99ULL);
    expect_eq(loaded.tool, session_tool_wall);
    expect_eq(loaded.left_view, chrome_view_scene);
    expect_eq(loaded.left_w, 290);
    expect_eq(loaded.right_view, chrome_view_assets);
    expect_eq(loaded.right_w, 340);
    expect(loaded.toggles.has_toggles);
    expect(!loaded.toggles.snap);
    expect(loaded.toggles.grid);
    expect(loaded.toggles.lighting);
    expect(!loaded.toggles.ruler);
    expect(loaded.toggles.coords);
    expect(loaded.toggles.hi);
    expect_eq(loaded.sections.len, 2U);
    expect_str_eq(strbuf_cstr(&loaded.sections.v[0].id), "map_sec_resize");
    expect(loaded.sections.v[0].open);
    expect_str_eq(strbuf_cstr(&loaded.sections.v[1].id), "map_sec_grid");
    expect(!loaded.sections.v[1].open);
    expect_eq(loaded.recent.len, chrome_recent_max);
    expect_str_eq(strbuf_cstr(&loaded.recent.v[0]), promoted);

    char cfg_path[PATH_MAX] = {0};
    test_join_path(cfg_path, sizeof(cfg_path), dir.path, "locus.cfg");
    static constexpr char seed_cfg[] =
        "; keep me\n"
        "(window (w 1280) (h 800))\n";
    test_write_file(test_loc_here(), cfg_path, seed_cfg, sizeof(seed_cfg) - 1);
    expect(chrome_session_cfg_save(&cfg, make_str_cstr(cfg_path)));

    locus_cleanup(strbuf_free) struct strbuf disk_txt = {0};
    expect(file_read_all(make_str_cstr(cfg_path), 1U << 16, &disk_txt));
    expect_not_null(strstr(strbuf_cstr(&disk_txt), "; keep me"));
    expect_not_null(strstr(strbuf_cstr(&disk_txt), "(window (w 1280) (h 800))"));

    locus_cleanup(chrome_session_cfg_free) struct chrome_session_cfg from_disk = {0};
    expect(chrome_session_cfg_load(&from_disk, make_str_cstr(cfg_path)));
    expect_str_eq(strbuf_cstr(&from_disk.last_map), promoted);
    expect_eq(from_disk.recent.len, chrome_recent_max);

    // 3. Live capture -> save map -> reset -> apply restores map, level, layer, cam, drawers.
    chrome_ws_test_begin();
    engine_step();

    map_id lvl2 = session_add_level(str_lit("Upper"), 1);
    require(lvl2 != map_id_nil);
    const struct map_level *l2 = map_level_c(session_map(), lvl2);
    require_not_null(l2);
    require(expect_ge(l2->layers.len, 2U));
    map_id lyr_id = l2->layers.v[1].id;
    expect(session_set_active_layer(lyr_id));
    session_set_cam_center(make_pt(4.5, 6.25));
    session_set_zoom(1.25);
    session_set_snap(false);
    session_set_coords_on_cursor(true);
    chrome_workspace_set_tool(session_tool_path, false);
    chrome_show_slot(chrome_view_scene, chrome_slot_left);
    engine_step();
    struct rect sc_r0 = chrome_elem_rect(chrome_view_scene, str_lit("panel"));
    require(expect_gt(sc_r0.w, 0));
    ev_inject_mouse(make_pos(sc_r0.x + sc_r0.w, sc_r0.y + sc_r0.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(make_pos(sc_r0.x + sc_r0.w + 40, sc_r0.y + sc_r0.h / 2), true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    unit expected_left_w = chrome_elem_rect(chrome_view_scene, str_lit("panel")).w;
    expect_eq(expected_left_w, sc_r0.w + 40);

    // Toggle collapsible drawer sections (direct Map panel + nested Light tool sublayout).
    chrome_show_slot(chrome_view_map, chrome_slot_left);
    engine_step();
    chrome_test_click_elem(test_loc_here(), chrome_view_map, "panel");
    struct ui_panel *map_p = ui_focus_panel();
    require_not_null(map_p);
    struct ui_section *sec_resize = ui_section_from_widget(
            ui_layout_find_id(&map_p->layout, str_lit("map_sec_resize")));
    struct ui_section *sec_grid = ui_section_from_widget(
            ui_layout_find_id(&map_p->layout, str_lit("map_sec_grid")));
    require_not_null(sec_resize);
    require_not_null(sec_grid);

    chrome_show_slot(chrome_view_tool, chrome_slot_left);
    engine_step();
    chrome_test_click_elem(test_loc_here(), chrome_view_tool, "panel");
    struct ui_panel *tool_p = ui_focus_panel();
    require_not_null(tool_p);
    struct ui_section *sec_sun = ui_section_from_widget(
            ui_layout_find_id(&tool_p->layout, str_lit("light.light_sec_sun")));
    require_not_null(sec_sun);

    expect(!ui_section_open(sec_resize));
    expect(ui_section_open(sec_grid));
    expect(!ui_section_open(sec_sun));
    ui_section_set_open(sec_resize, true);
    ui_section_set_open(sec_grid, false);
    ui_section_set_open(sec_sun, true);

    chrome_show_slot(chrome_view_scene, chrome_slot_left);
    engine_step();

    char map_file[PATH_MAX] = {0};
    test_join_path(map_file, sizeof(map_file), dir.path, "saved session.locus");
    expect(session_save_locus(make_str_cstr(map_file), false, nullptr, 0, nullptr));
    chrome_recent_push(make_str_cstr(map_file));

    locus_cleanup(chrome_session_cfg_free) struct chrome_session_cfg captured = {0};
    chrome_session_cfg_capture(&captured);
    expect_str_eq(strbuf_cstr(&captured.last_map), map_file);
    expect_eq(captured.active_level_seq, map_id_seq(lvl2));
    expect_eq(captured.active_layer_seq, map_id_seq(lyr_id));
    expect_eq(captured.tool, session_tool_path);
    expect_eq(captured.left_view, chrome_view_scene);
    expect_eq(captured.left_w, expected_left_w);
    expect_eq(captured.right_view, chrome_view_assets);

    // Reset workspace to blank defaults, then apply captured session config.
    session_reset_map(nullptr);
    chrome_reset();
    expect_eq(session_map()->levels.len, 1U);

    // Applying an empty config resets sections back to their defaults.
    locus_cleanup(chrome_session_cfg_free) struct chrome_session_cfg blank = {0};
    chrome_session_cfg_apply(&blank, false);
    expect(!ui_section_open(sec_resize));
    expect(ui_section_open(sec_grid));
    expect(!ui_section_open(sec_sun));

    chrome_session_cfg_apply(&captured, true);
    engine_step();
    expect(ui_section_open(sec_resize));
    expect(!ui_section_open(sec_grid));
    expect(ui_section_open(sec_sun));
    expect_str_eq(session_file_path().str, map_file);
    expect_eq(session_map()->levels.len, 2U);
    expect_eq(map_id_seq(session_map()->active_level), captured.active_level_seq);
    expect_eq(map_id_seq(map_active_level_c(session_map())->active_layer), captured.active_layer_seq);
    expect_near(session_cam_center().x, 4.5, 1e-9);
    expect_near(session_cam_center().y, 6.25, 1e-9);
    expect_near(session_zoom(), 1.25, 1e-9);
    expect(!session_snap());
    expect(session_coords_on_cursor());
    expect_eq(session_tool(), session_tool_path);
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_scene);
    expect_eq(chrome_elem_rect(chrome_view_scene, str_lit("panel")).w, expected_left_w);
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_assets);

    // Missing last_map logs a gentle warning and stays on current/default map without failing.
    session_reset_map(nullptr);
    expect(file_remove(make_str_cstr(map_file)));
    test_stderr_clear();
    chrome_session_cfg_apply(&captured, true);
    expect_eq(session_map()->levels.len, 1U);
    chrome_test_check_stderr(test_loc_here(), true);

    chrome_test_end();
}


// -----------------------------------------------------------------------------
// autosave & crash recovery
// -----------------------------------------------------------------------------

static void t_file_ops_autosave_lifecycle(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_chrome_as_XXXXXX");
    require(dir.ok);

    chrome_ws_test_begin();
    engine_step();

    // Disabled by default in headless/test mode without explicit override.
    expect(!chrome_autosave_has_recovery());

    char as_dir[PATH_MAX] = {0};
    test_join_path(as_dir, sizeof(as_dir), dir.path, "autosave");
    chrome_autosave_set_dir(make_str_cstr(as_dir));
    expect(!chrome_autosave_has_recovery());

    // Mark clean first, then edit -> 30s idle debounce arms engine_wake_at().
    hist_mark_saved(session_hist());
    sys_ts t0 = 1000 * sys_sec;
    chrome_autosave_tick_at(t0);
    expect(!chrome_autosave_has_recovery());

    expect(session_set_map_name(str_lit("Autosaved Keep")));
    session_set_file_path(str_lit("/tmp/original_map.locus"));
    session_set_portable(true);

    (void) engine_test_take_wake();
    chrome_autosave_tick_at(t0);
    expect_eq(engine_test_take_wake(), t0 + 30 * sys_sec);
    expect(!chrome_autosave_has_recovery());

    chrome_autosave_tick_at(t0 + 15 * sys_sec);
    expect_eq(engine_test_take_wake(), t0 + 30 * sys_sec);
    expect(!chrome_autosave_has_recovery());

    chrome_autosave_tick_at(t0 + 30 * sys_sec);
    expect(chrome_autosave_has_recovery());

    // Clear and test 120s periodic cap under continuous edits every 15s.
    chrome_autosave_clear();
    expect(!chrome_autosave_has_recovery());
    for (int i = 0; i < 8; ++i) {
        char name_buf[32] = {0};
        snprintf(name_buf, sizeof(name_buf), "Edit %d", i);
        expect(session_set_map_name(make_str_cstr(name_buf)));
        chrome_autosave_tick_at(t0 + (sys_ts) i * 15 * sys_sec);
        expect(!chrome_autosave_has_recovery());
    }
    expect(session_set_map_name(str_lit("Edit Cap")));
    chrome_autosave_tick_at(t0 + 120 * sys_sec);
    expect(chrome_autosave_has_recovery());

    // Recover restores map, source path, portable flag, keeps dirty, and retains files.
    session_reset_map(nullptr);
    hist_mark_saved(session_hist());
    expect(!session_dirty());
    expect(chrome_autosave_recover());
    expect_str_eq(strbuf_cstr(&session_map()->name), "Edit Cap");
    expect_str_eq(session_file_path().str, "/tmp/original_map.locus");
    expect(session_is_portable());
    expect(session_dirty());
    expect(chrome_autosave_has_recovery());

    // Recovery modal UI: Discard removes recovery files; Recover restores again.
    chrome_autosave_prompt_recovery();
    expect(!rect_is_nil(chrome_file_modal_rect()));
    file_ops_click_elem(test_loc_here(), "discard");
    expect(rect_is_nil(chrome_file_modal_rect()));
    expect(!chrome_autosave_has_recovery());

    // Autosave creates no .bak, triggers on portable toggle without a history entry,
    // and preserves per-map export options on recovery.
    char as_locus[PATH_MAX] = {0};
    char as_bak[PATH_MAX] = {0};
    char saved_map[PATH_MAX] = {0};
    test_join_path(as_locus, sizeof(as_locus), as_dir, "recovery.locus");
    test_join_path(as_bak, sizeof(as_bak), as_dir, "recovery.locus.bak");
    test_join_path(saved_map, sizeof(saved_map), dir.path, "as_base.locus");
    expect(session_save_locus(make_str_cstr(saved_map), false, nullptr, 0, nullptr));
    expect(!session_dirty());
    chrome_autosave_clear();
    (void) engine_test_take_wake();
    session_set_portable(true);
    expect(session_dirty());
    chrome_autosave_tick_at(t0);
    expect_eq(engine_test_take_wake(), t0 + 30 * sys_sec);
    chrome_autosave_tick_at(t0 + 30 * sys_sec);
    expect(chrome_autosave_has_recovery());
    expect(!file_exists(make_str_cstr(as_bak)));

    struct io_print_opts eopts = io_print_opts_default();
    eopts.format = image_format_jpeg;
    eopts.quality = 73;
    eopts.ppi = 180;
    session_set_map_export_opts(&eopts, str_lit("Custom Recover"));
    expect(chrome_autosave_write_now());
    expect(!file_exists(make_str_cstr(as_bak)));

    expect(file_remove(make_str_cstr(as_locus)));
    session_set_portable(false);
    (void) engine_test_take_wake();
    chrome_autosave_tick_at(t0 + 40 * sys_sec);
    expect_eq(engine_test_take_wake(), t0 + 70 * sys_sec);
    chrome_autosave_tick_at(t0 + 70 * sys_sec);
    expect(chrome_autosave_has_recovery());

    session_reset_map(nullptr);
    hist_mark_saved(session_hist());
    expect(chrome_autosave_recover());
    struct io_print_opts got_opts = {0};
    struct str got_preset = str_nil();
    expect(session_map_export_opts(&got_opts, &got_preset));
    expect_str_eq(got_preset.str, "Custom Recover");
    expect(io_print_opts_eq(&got_opts, &eopts));
    expect(!session_is_portable());
    chrome_autosave_clear();

    // Failure backoff: when write fails, retry_at backs off +30s instead of retrying every frame.
    char bad_as[PATH_MAX] = {0};
    test_join_path(bad_as, sizeof(bad_as), dir.path, "as_blocker");
    test_write_file(test_loc_here(), bad_as, "x", 1);
    chrome_autosave_set_dir(make_str_cstr(bad_as));
    expect(session_set_map_name(str_lit("Backoff Edit")));
    chrome_autosave_tick_at(t0);
    expect_eq(engine_test_take_wake(), t0 + 30 * sys_sec);
    chrome_autosave_tick_at(t0 + 30 * sys_sec);
    expect_eq(engine_test_take_wake(), t0 + 60 * sys_sec);
    chrome_autosave_tick_at(t0 + 31 * sys_sec);
    expect_eq(engine_test_take_wake(), t0 + 60 * sys_sec);

    // Atomic meta pair: if recovery.meta write fails, orphaned recovery.locus is removed.
    char atomic_as[PATH_MAX] = {0};
    test_join_path(atomic_as, sizeof(atomic_as), dir.path, "as_atomic");
    char atomic_meta[PATH_MAX] = {0};
    test_join_path(atomic_meta, sizeof(atomic_meta), atomic_as, "recovery.meta");
    char atomic_locus[PATH_MAX] = {0};
    test_join_path(atomic_locus, sizeof(atomic_locus), atomic_as, "recovery.locus");
    require(dir_create_all(make_str_cstr(atomic_meta)));
    chrome_autosave_set_dir(make_str_cstr(atomic_as));
    expect(!chrome_autosave_write_now());
    expect(!file_exists(make_str_cstr(atomic_locus)));
    (void) dir_remove(make_str_cstr(atomic_meta));

    // Malformed recovery.meta frees partially parsed source before returning false.
    expect(chrome_autosave_write_now());
    static constexpr char bad_meta[] =
        "(autosave (source \"/bogus/partial.locus\") (portable notabool))\n";
    test_write_file(test_loc_here(), atomic_meta, bad_meta, sizeof(bad_meta) - 1);
    session_reset_map(nullptr);
    expect(chrome_autosave_recover());
    expect(str_empty(session_file_path()));
    chrome_autosave_clear();

    // Configurable frequency (60s -> 15s idle / 60s cap) and disabling (0 = off).
    chrome_autosave_clear();
    struct map_prefs_cfg fast_as = *session_prefs();
    fast_as.autosave_sec = 60;
    expect(session_apply_prefs((struct session_prefs_update) { .prefs = &fast_as }));
    expect_eq(session_autosave_sec(), 60U);

    expect(session_set_map_name(str_lit("Fast Autosave")));
    (void) engine_test_take_wake();
    chrome_autosave_tick_at(t0);
    expect_eq(engine_test_take_wake(), t0 + 15 * sys_sec);
    expect(!chrome_autosave_has_recovery());
    chrome_autosave_tick_at(t0 + 15 * sys_sec);
    expect(chrome_autosave_has_recovery());

    // Disabling autosave clears existing recovery files and suppresses writes/wakes.
    struct map_prefs_cfg off_as = *session_prefs();
    off_as.autosave_sec = 0;
    expect(session_apply_prefs((struct session_prefs_update) { .prefs = &off_as }));
    expect_eq(session_autosave_sec(), 0U);
    expect(!chrome_autosave_has_recovery());
    expect(!chrome_autosave_write_now());

    expect(session_set_map_name(str_lit("No Autosave")));
    (void) engine_test_take_wake();
    chrome_autosave_tick_at(t0 + 200 * sys_sec);
    expect_eq(engine_test_take_wake(), 0ULL);
    expect(!chrome_autosave_has_recovery());
    chrome_autosave_tick_at(t0 + 600 * sys_sec);
    expect(!chrome_autosave_has_recovery());

    // Re-enabling autosave resumes scheduling on an already-dirty map.
    struct map_prefs_cfg def_as = *session_prefs();
    def_as.autosave_sec = map_prefs_autosave_def_sec;
    expect(session_apply_prefs((struct session_prefs_update) { .prefs = &def_as }));
    (void) engine_test_take_wake();
    chrome_autosave_tick_at(t0 + 700 * sys_sec);
    expect_eq(engine_test_take_wake(), t0 + 730 * sys_sec);
    chrome_autosave_tick_at(t0 + 730 * sys_sec);
    expect(chrome_autosave_has_recovery());
    chrome_autosave_clear();

    // CLI map launch with existing unrecovered autosave preserves recovery & prompts recovery modal.
    expect(session_set_map_name(str_lit("Crash Work")));
    expect(chrome_autosave_write_now());
    expect(chrome_autosave_has_recovery());

    char cli_map[PATH_MAX] = {0};
    test_join_path(cli_map, sizeof(cli_map), dir.path, "cli_arg.locus");
    session_reset_map(nullptr);
    expect(session_set_map_name(str_lit("CLI Launch Map")));
    expect(session_save_locus(make_str_cstr(cli_map), false, nullptr, 0, nullptr));

    session_reset_map(nullptr);
    hist_mark_saved(session_hist());
    chrome_workspace_startup(make_str_cstr(cli_map));
    engine_step();
    expect_str_eq(strbuf_cstr(&session_map()->name), "CLI Launch Map");
    expect(chrome_autosave_has_recovery());
    expect(!rect_is_nil(chrome_file_modal_rect()));
    expect(!chrome_close_req(nullptr));
    file_ops_click_elem(test_loc_here(), "discard");
    expect(!chrome_autosave_has_recovery());
    expect_str_eq(strbuf_cstr(&session_map()->name), "CLI Launch Map");

    chrome_test_end();
}


// -----------------------------------------------------------------------------
// dirty guard, close_req, save thumb, & rail recent menu
// -----------------------------------------------------------------------------

static void t_file_ops_dirty_guard_and_save_open(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_chrome_dirty_XXXXXX");
    require(dir.ok);

    chrome_ws_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(640, 480),
        .no_msaa = true,
    });
    chrome_set_level_renderer(editor_render_level_image, nullptr);
    engine_step();

    // 1. Clean map closes immediately; dirty map returns false and opens dirty dialog.
    hist_mark_saved(session_hist());
    expect(!session_dirty());
    expect(chrome_close_req(nullptr));

    expect(session_set_map_name(str_lit("Unsaved Fortress")));
    expect(session_dirty());
    expect(!chrome_close_req(nullptr));
    engine_step();
    expect(!rect_is_nil(chrome_file_modal_rect()));

    // Cancel aborts quit and preserves dirty state.
    file_ops_click_elem(test_loc_here(), "cancel");
    expect(rect_is_nil(chrome_file_modal_rect()));
    expect(session_dirty());
    expect(!engine_should_quit());
    expect(!chrome_close_req(nullptr));
    engine_step();

    // Discard clears dirty and triggers quit.
    file_ops_click_elem(test_loc_here(), "discard");
    expect(!session_dirty());
    expect(engine_should_quit());
    expect(chrome_close_req(nullptr));

    chrome_ws_test_headless_end();

    // 2. Save with WebP thumbnail + dirty guard Save -> pending New Map + Recent Files menu.
    chrome_ws_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(640, 480),
        .no_msaa = true,
    });
    chrome_set_level_renderer(editor_render_level_image, nullptr);
    engine_step();

    char map_path[PATH_MAX] = {0};
    test_join_path(map_path, sizeof(map_path), dir.path, "thumb_test.locus");
    session_set_file_path(make_str_cstr(map_path));
    session_set_portable(true);
    expect(session_set_map_name(str_lit("Thumb Citadel")));
    expect(chrome_file_save_interactive(false));
    expect(!session_dirty());
    expect(file_exists(make_str_cstr(map_path)));
    expect_eq(chrome_recent_files()->len, 1U);

    // Dirty guard Save -> pending New Map.
    expect(session_set_map_name(str_lit("Thumb Citadel v2")));
    chrome_file_request_new();
    engine_step();
    file_ops_click_elem(test_loc_here(), "ok");
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_new_map, str_lit("modal"))));
    chrome_test_press_key(ev_key_escape, ev_mods_nil);

    // Rail ≡ menu Recent Files submenu shows basename, full-path tooltip, opens, and clears.
    chrome_test_click_elem(test_loc_here(), chrome_view_rail, "menu_btn");
    struct rect menu_r = chrome_elem_rect(chrome_view_rail, str_lit("menu"));
    require(expect_gt(menu_r.w, 0));
    unit y_recent = menu_r.y + ui_st.menu.pad.h + 2 * ui_st.menu.row.h + ui_st.menu.row.h / 2;
    ev_inject_mouse(make_pos(menu_r.x + menu_r.w / 2, y_recent), true);
    engine_step();
    struct rect sub_r = ui_menu_rect(1);
    require(expect_gt(sub_r.w, 0));
    unit y_item0 = sub_r.y + ui_st.menu.pad.h + ui_st.menu.row.h / 2;
    ev_inject_mouse(make_pos(sub_r.x + sub_r.w / 2, y_item0), true);
    engine_step();
    expect(ui_tooltip_active());
    expect_str_eq(ui_tooltip_str().str, map_path);

    // Click Clear Recent (row 1 + 1 sep) -> recent list becomes empty -> disabled "No recent maps".
    unit y_clear = sub_r.y + ui_st.menu.pad.h + ui_st.menu.row.h + ui_st.menu.sep.h +
                   ui_st.menu.row.h / 2;
    ev_inject_mouse(make_pos(sub_r.x + sub_r.w / 2, y_clear), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_eq(chrome_recent_files()->len, 0U);

    chrome_test_click_elem(test_loc_here(), chrome_view_rail, "menu_btn");
    menu_r = chrome_elem_rect(chrome_view_rail, str_lit("menu"));
    y_recent = menu_r.y + ui_st.menu.pad.h + 2 * ui_st.menu.row.h + ui_st.menu.row.h / 2;
    ev_inject_mouse(make_pos(menu_r.x + menu_r.w / 2, y_recent), true);
    engine_step();
    sub_r = ui_menu_rect(1);
    require(expect_gt(sub_r.w, 0));
    y_item0 = sub_r.y + ui_st.menu.pad.h + ui_st.menu.row.h / 2;
    ev_inject_mouse(make_pos(sub_r.x + sub_r.w / 2, y_item0), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect(!rect_is_nil(ui_menu_rect(1))); // disabled "No recent maps" keeps menu open
    chrome_test_press_key(ev_key_escape, ev_mods_nil);

    // Verify invalid Dungeondraft open logs error cleanly and returns false.
    char dd_path[PATH_MAX] = {0};
    test_join_path(dd_path, sizeof(dd_path), dir.path, "cave.dungeondraft_map");
    test_write_file(test_loc_here(), dd_path, "{}", 2);
    expect(!chrome_file_open_path(make_str_cstr(dd_path)));
    expect(chrome_status_log_active());
    test_stderr_clear();

    // Verify valid Dungeondraft open imports untitled/dirty map and logs warnings.
    static const char dd_valid[] =
        "{\"world\":{\"format\":3,\"width\":12,\"height\":10,"
        "\"levels\":{\"0\":{\"label\":\"Ground\",\"terrain\":{\"enabled\":true}}}}}";
    char dd_ok_path[PATH_MAX] = {0};
    test_join_path(dd_ok_path, sizeof(dd_ok_path), dir.path, "valid_keep.dungeondraft_map");
    test_write_file(test_loc_here(), dd_ok_path, dd_valid, sizeof(dd_valid) - 1);
    expect(chrome_file_open_path(make_str_cstr(dd_ok_path)));
    expect(session_dirty());
    expect(str_empty(session_file_path()));
    expect_str_eq(strbuf_cstr(&session_map()->name), "valid_keep");
    expect(chrome_status_log_active());
    chrome_test_check_stderr(test_loc_here(), true);

    // Guard chrome_file_can_close_now() when save_dlg is open for non-quit pending action.
    session_reset_map(nullptr);
    expect(session_set_map_name(str_lit("Save Guard Map")));
    expect(session_dirty());
    chrome_file_request_new();
    engine_step();
    file_ops_click_elem(test_loc_here(), "ok");
    engine_step();
    expect(!rect_is_nil(chrome_file_elem(str_lit("file_dialog"))));
    expect(!chrome_close_req(nullptr));
    engine_step();
    expect(!rect_is_nil(chrome_file_elem(str_lit("file_dialog"))));
    expect(rect_is_nil(chrome_file_elem(str_lit("ok"))));
    expect(!engine_should_quit());
    file_ops_click_elem(test_loc_here(), "file_dialog.cancel");
    expect(rect_is_nil(chrome_file_elem(str_lit("file_dialog"))));

    // New -> Discard -> Cancel and Open Recent (missing file) -> Discard preserve dirty & autosave.
    char dirty_as[PATH_MAX] = {0};
    test_join_path(dirty_as, sizeof(dirty_as), dir.path, "dirty_as");
    chrome_autosave_set_dir(make_str_cstr(dirty_as));
    expect(chrome_autosave_write_now());
    expect(chrome_autosave_has_recovery());

    chrome_file_request_new();
    engine_step();
    file_ops_click_elem(test_loc_here(), "discard");
    engine_step();
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_new_map, str_lit("modal"))));
    chrome_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_cancel");
    engine_step();
    expect(session_dirty());
    expect(chrome_autosave_has_recovery());

    char missing_recent[PATH_MAX] = {0};
    test_join_path(missing_recent, sizeof(missing_recent), dir.path, "does_not_exist.locus");
    chrome_file_request_open_recent(make_str_cstr(missing_recent));
    engine_step();
    file_ops_click_elem(test_loc_here(), "discard");
    engine_step();
    expect(session_dirty());
    expect(chrome_autosave_has_recovery());
    test_stderr_clear();

    chrome_ws_test_headless_end();
}


// -----------------------------------------------------------------------------
// file dialog preview callback
// -----------------------------------------------------------------------------

static void t_file_ops_preview_probe(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_chrome_prev_XXXXXX");
    require(dir.ok);

    chrome_ws_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(320, 240),
        .no_msaa = true,
    });
    chrome_set_level_renderer(editor_render_level_image, nullptr);
    engine_step();

    char locus_path[PATH_MAX] = {0};
    test_join_path(locus_path, sizeof(locus_path), dir.path, "preview_keep.locus");
    session_set_file_path(make_str_cstr(locus_path));
    session_set_portable(true);
    expect(session_set_map_name(str_lit("Preview Keep")));
    expect(chrome_file_save_interactive(false));

    struct ui_file_preview prev = {0};
    expect(chrome_file_preview_load(nullptr, make_str_cstr(locus_path), &prev));
    expect(!image_is_nil(prev.img));
    expect_le(prev.img.w, io_locus_thumb_px);
    expect_le(prev.img.h, io_locus_thumb_px);
    expect_str_eq(strbuf_cstr(&prev.title), "Preview Keep");
    expect_not_null(strstr(strbuf_cstr(&prev.subtitle), "Square"));
    expect_not_null(strstr(strbuf_cstr(&prev.subtitle), "PPI"));
    expect_not_null(strstr(strbuf_cstr(&prev.subtitle), "1 level"));
    expect_str_eq(strbuf_cstr(&prev.badge), "Portable");
    ui_file_preview_free(&prev);

    // Non-portable .locus reports "Locus" badge.
    session_set_portable(false);
    expect(chrome_file_save_interactive(false));
    expect(chrome_file_preview_load(nullptr, make_str_cstr(locus_path), &prev));
    expect_str_eq(strbuf_cstr(&prev.badge), "Locus");
    ui_file_preview_free(&prev);

    // .dungeondraft_map synthetic JSON probe.
    char dd_path[PATH_MAX] = {0};
    test_join_path(dd_path, sizeof(dd_path), dir.path, "sunless_citadel.dungeondraft_map");
    static constexpr char dd_json[] =
        "{\"world\":{\"format\":3,\"width\":40,\"height\":30,\"levels\":{\"0\":{},\"1\":{}}}}";
    test_write_file(test_loc_here(), dd_path, dd_json, sizeof(dd_json) - 1);

    expect(chrome_file_preview_load(nullptr, make_str_cstr(dd_path), &prev));
    expect(image_is_nil(prev.img));
    expect_str_eq(strbuf_cstr(&prev.title), "sunless_citadel");
    expect_str_eq(strbuf_cstr(&prev.subtitle), "40x30 \xc2\xb7 2 levels");
    expect_str_eq(strbuf_cstr(&prev.badge), "Dungeondraft");
    ui_file_preview_free(&prev);

    // .png falls through (returns false so ui_file_dialog built-in handles it).
    char png_path[PATH_MAX] = {0};
    test_join_path(png_path, sizeof(png_path), dir.path, "tile.png");
    expect(!chrome_file_preview_load(nullptr, make_str_cstr(png_path), &prev));
    ui_file_preview_free(&prev);

    // Window close request over an open modal must still drive dirty.dlg and quit cleanly.
    expect(session_set_map_name(str_lit("Dirty Over BgModal")));
    struct ui_modal bg_modal = ui_modal(.title = "BgModal", .size = make_dim(200, 120));
    ui_modal_open(&bg_modal);
    engine_step();
    expect(!chrome_close_req(nullptr));
    engine_step();
    expect(!rect_is_nil(chrome_file_elem(str_lit("discard"))));
    file_ops_click_elem(test_loc_here(), "discard");
    engine_step();
    expect(engine_should_quit());
    ui_modal_free(&bg_modal);

    // Wide 2048x512 map produces a thumbnail with ~4:1 aspect ratio (dst_w / dst_h >= 3.5).
    struct map_grid wide_g = map_grid_default();
    wide_g.w = 2048;
    wide_g.h = 512;
    wide_g.ppi = map_grid_min_ppi;
    session_reset_map(map_alloc((struct map_opts) {
        .name = str_lit("Wide Map"),
        .grid = wide_g,
    }));
    locus_cleanup(arr_cleanup) u8_arr wide_thumb = {0};
    require(chrome_render_map_thumb(io_locus_thumb_px, &wide_thumb));
    struct image_info wide_info = {0};
    require(image_probe(wide_thumb.v, wide_thumb.len, &wide_info));
    expect_le(wide_info.w, io_locus_thumb_px);
    expect_gt(wide_info.h, 0U);
    expect_ge((double) wide_info.w / (double) wide_info.h, 3.5);

    chrome_ws_test_headless_end();
}

static void t_file_ops_review_regressions(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_chrome_rev_XXXXXX");
    require(dir.ok);

    chrome_ws_test_begin();
    engine_step();

    // 1. Save As with dot in stem ("castle.v2") appends default_ext ".locus".
    char save_dir[PATH_MAX] = {0};
    test_join_path(save_dir, sizeof(save_dir), dir.path, "maps");
    require(dir_create_all(make_str_cstr(save_dir)));
    struct ui_file_filter filt = { "Locus Maps (*.locus)", ".locus" };
    struct ui_file_dialog *dlg = ui_file_dialog_alloc(
            .mode = ui_file_save,
            .default_ext = ".locus",
            .filters = &filt,
            .filters_len = 1);
    ui_file_dialog_open(dlg, save_dir, "castle.v2");
    engine_step();
    struct rect ok_r = ui_file_dialog_elem(dlg, str_lit("ok"));
    require(!rect_is_nil(ok_r));
    ev_inject_mouse(make_pos(ok_r.x + ok_r.w / 2, ok_r.y + ok_r.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_eq(ui_file_dialog_event(dlg), ui_dialog_ok);
    expect(path_has_ext(ui_file_dialog_path(dlg), str_lit(".locus")));
    expect(str_ends_with(ui_file_dialog_path(dlg), str_lit("castle.v2.locus")));
    ui_file_dialog_free(dlg);

    // 2. Startup chrome_session_cfg_apply() with last_map does not clobber locus.cfg
    //    with pre-apply workspace defaults.
    char cfg_file[PATH_MAX] = {0};
    char map_file[PATH_MAX] = {0};
    test_join_path(cfg_file, sizeof(cfg_file), dir.path, "locus.cfg");
    test_join_path(map_file, sizeof(map_file), save_dir, "saved.locus");
    session_set_cfg_path(make_str_cstr(cfg_file));
    expect(session_set_map_name(str_lit("Saved Startup Map")));
    expect(session_save_locus(make_str_cstr(map_file), false, nullptr, 0, nullptr));

    locus_cleanup(chrome_session_cfg_free) struct chrome_session_cfg cfg = {0};
    strbuf_set_cstr(&cfg.last_map, map_file);
    cfg.left_view = chrome_view_scene;
    cfg.left_w = 340;
    cfg.cam = (typeof(cfg.cam)) { .x = 9.0, .y = 7.0, .zoom = 1.75, .valid = true };
    expect(chrome_session_cfg_save(&cfg, make_str_cstr(cfg_file)));

    session_reset_map(nullptr);
    chrome_reset();
    chrome_session_cfg_apply(&cfg, true);
    engine_step();

    locus_cleanup(chrome_session_cfg_free) struct chrome_session_cfg on_disk = {0};
    expect(chrome_session_cfg_load(&on_disk, make_str_cstr(cfg_file)));
    expect_eq(on_disk.left_view, chrome_view_scene);
    expect_eq(on_disk.left_w, 340);
    expect_near(on_disk.cam.zoom, 1.75, 1e-6);

    chrome_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case file_ops_tests[] = {
    test_case(file_ops_session_cfg_roundtrip_and_recent),
    test_case(file_ops_autosave_lifecycle),
    test_case(file_ops_dirty_guard_and_save_open),
    test_case(file_ops_preview_probe),
    test_case(file_ops_review_regressions),
};
