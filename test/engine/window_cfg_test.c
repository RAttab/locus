/* window_cfg_test.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void window_cfg_check_placement(
        struct test_loc loc,
        const struct engine_window_cfg *cfg,
        const struct engine_monitor_info *monitors,
        size_t len,
        bool supports_pos,
        struct rect exp_rect,
        bool exp_set_pos,
        bool exp_maximized)
{
    test_scope_push(loc, "supports_pos=%d exp=(%ld,%ld,%ld,%ld) set_pos=%d max=%d",
            supports_pos, exp_rect.x, exp_rect.y, exp_rect.w, exp_rect.h,
            exp_set_pos, exp_maximized);

    struct engine_window_placement pl =
            engine_window_resolve_placement(cfg, monitors, len, supports_pos);
    expect_eq(pl.rect.x, exp_rect.x);
    expect_eq(pl.rect.y, exp_rect.y);
    expect_eq(pl.rect.w, exp_rect.w);
    expect_eq(pl.rect.h, exp_rect.h);
    expect_eq(pl.set_pos, exp_set_pos);
    expect_eq(pl.maximized, exp_maximized);

    test_scope_pop();
}


// -----------------------------------------------------------------------------
// round-trip & coexistence
// -----------------------------------------------------------------------------

static void t_window_cfg_roundtrip_and_disk(void)
{
    locus_cleanup(strbuf_free) struct strbuf home_path = {0};
    if (getenv("HOME") && getenv("HOME")[0]) {
        expect(engine_config_path(&home_path));
        expect(str_ends_with(strbuf_str(&home_path), str_lit("/.locus/locus.cfg")));
    }

    locus_cleanup(engine_window_cfg_free) struct engine_window_cfg src = {
        .monitor = strbuf_from(str_lit("DP-1")),
        .rect = make_rect(120, 80, 1600, 960),
        .has_pos = true,
        .has_size = true,
        .maximized = true,
    };

    locus_cleanup(strbuf_free) struct strbuf mem = {0};
    expect(engine_window_cfg_save_mem(&src, &mem));
    static constexpr char expected[] =
            "(window\n"
            "  (monitor \"DP-1\")\n"
            "  (x 120)\n"
            "  (y 80)\n"
            "  (w 1600)\n"
            "  (h 960)\n"
            "  (maximized true))\n";
    expect_str_eq(strbuf_cstr(&mem), expected);

    locus_cleanup(engine_window_cfg_free) struct engine_window_cfg loaded = {0};
    expect(engine_window_cfg_load_mem(&loaded, str_lit("rt"), strbuf_str(&mem)));
    expect(str_eq(strbuf_str(&loaded.monitor), str_lit("DP-1")));
    expect(rect_eq(loaded.rect, make_rect(120, 80, 1600, 960)));
    expect(loaded.has_pos);
    expect(loaded.has_size);
    expect(loaded.maximized);

    // Omitting optional monitor/pos/size emits only present fields.
    locus_cleanup(engine_window_cfg_free) struct engine_window_cfg minimal = {
        .rect = make_rect(0, 0, 1024, 768),
        .has_size = true,
    };
    expect(engine_window_cfg_save_mem(&minimal, &mem));
    expect_str_eq(strbuf_cstr(&mem),
            "(window\n"
            "  (w 1024)\n"
            "  (h 768)\n"
            "  (maximized false))\n");
    expect(engine_window_cfg_load_mem(&loaded, str_lit("min"), strbuf_str(&mem)));
    expect_eq(loaded.monitor.len, 0U);
    expect(!loaded.has_pos);
    expect(loaded.has_size);
    expect_eq(loaded.rect.w, 1024);
    expect_eq(loaded.rect.h, 768);
    expect(!loaded.maximized);

    // Disk save preserves sibling (keybindings ...) form and comments.
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_window_cfg_XXXXXX");
    require(dir.ok);

    locus_cleanup(strbuf_free) struct strbuf cfg_path = {0};
    path_join(&cfg_path, make_str_cstr(dir.path), str_lit("config"));

    static constexpr char pre[] =
            "; User config\n"
            "(keybindings\n"
            "  (bind \"view.light\" \"k\"))\n"
            "\n"
            "; End note\n";
    test_write_file(test_loc_here(), strbuf_cstr(&cfg_path), pre, sizeof(pre) - 1);

    expect(engine_window_cfg_save(&src, strbuf_str(&cfg_path)));
    locus_cleanup(strbuf_free) struct strbuf disk = {0};
    require(file_read_all(strbuf_str(&cfg_path), 4096, &disk));
    expect_not_null(strstr(strbuf_cstr(&disk), "; User config\n(keybindings\n  (bind \"view.light\" \"k\"))\n"));
    expect_not_null(strstr(strbuf_cstr(&disk), "; End note\n(window\n"));

    expect(engine_window_cfg_load(&loaded, strbuf_str(&cfg_path)));
    expect(str_eq(strbuf_str(&loaded.monitor), str_lit("DP-1")));
    expect(rect_eq(loaded.rect, make_rect(120, 80, 1600, 960)));
    expect(loaded.has_pos && loaded.has_size && loaded.maximized);
}

static void t_window_cfg_keybindings_coexistence(void)
{
    engine_test_begin();
    ux_init();

    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_window_coex_XXXXXX");
    require(dir.ok);

    locus_cleanup(strbuf_free) struct strbuf cfg_path = {0};
    path_join(&cfg_path, make_str_cstr(dir.path), str_lit("nested/config"));
    struct str path_s = strbuf_str(&cfg_path);
    const char *path = strbuf_cstr(&cfg_path);

    // Save (window ...) first, then save (keybindings ...) to the same file.
    locus_cleanup(engine_window_cfg_free) struct engine_window_cfg wcfg = {
        .monitor = strbuf_from(str_lit("HDMI-A-1")),
        .rect = make_rect(40, 60, 1440, 900),
        .has_pos = true,
        .has_size = true,
        .maximized = false,
    };
    expect(engine_window_cfg_save(&wcfg, path_s));

    expect(ui_cmd_bind(ux_cmd_view_light, make_ui_shortcut('k', ev_mods_ctrl)));
    expect(ux_cmd_config_save(path));

    // Update (window ...) again and verify (keybindings ...) still survives.
    wcfg.rect = make_rect(200, 150, 1500, 920);
    wcfg.maximized = true;
    expect(engine_window_cfg_save(&wcfg, path_s));

    // Reload both independently and verify both survived intact.
    locus_cleanup(engine_window_cfg_free) struct engine_window_cfg wloaded = {0};
    expect(engine_window_cfg_load(&wloaded, path_s));
    expect(str_eq(strbuf_str(&wloaded.monitor), str_lit("HDMI-A-1")));
    expect(rect_eq(wloaded.rect, make_rect(200, 150, 1500, 920)));
    expect(wloaded.has_pos && wloaded.has_size && wloaded.maximized);

    ui_cmd_reset_all_bindings();
    expect(ux_cmd_config_load(path));
    expect(ui_shortcut_eq(ui_cmd_shortcut(ux_cmd_view_light),
            make_ui_shortcut('k', ev_mods_ctrl)));

    // Clearing keybindings removes only (keybindings ...), preserving (window ...).
    ui_cmd_reset_all_bindings();
    expect(ux_cmd_config_save(path));
    expect(engine_window_cfg_load(&wloaded, path_s));
    expect(str_eq(strbuf_str(&wloaded.monitor), str_lit("HDMI-A-1")));
    expect(rect_eq(wloaded.rect, make_rect(200, 150, 1500, 920)));
    expect(wloaded.maximized);

    ux_close();
    engine_test_end();
}


// -----------------------------------------------------------------------------
// placement & capture
// -----------------------------------------------------------------------------

static void t_window_cfg_resolve_placement(void)
{
    static const struct engine_monitor_info monitors[] = {
        { .name = str_lit("DP-1"),   .workarea = { 0, 0, 1920, 1040 },    .primary = true  },
        { .name = str_lit("HDMI-1"), .workarea = { 1920, 40, 1600, 900 }, .primary = false },
    };

    // 1. Restore on named secondary monitor.
    locus_cleanup(engine_window_cfg_free) struct engine_window_cfg cfg = {
        .monitor = strbuf_from(str_lit("HDMI-1")),
        .rect = make_rect(100, 50, 1200, 700),
        .has_pos = true,
        .has_size = true,
        .maximized = false,
    };
    window_cfg_check_placement(test_loc_here(), &cfg, monitors, array_len(monitors), true,
            make_rect(2020, 90, 1200, 700), true, false);

    // 2. Disconnected named monitor falls back to primary with safe clamping.
    strbuf_set(&cfg.monitor, str_lit("DP-99"));
    cfg.rect = make_rect(100, 50, 1200, 700);
    window_cfg_check_placement(test_loc_here(), &cfg, monitors, array_len(monitors), true,
            make_rect(100, 50, 1200, 700), true, false);

    // 3. Clamp oversized (w, h) and off-screen (x, y) inside monitor workarea.
    strbuf_set(&cfg.monitor, str_lit("HDMI-1"));
    cfg.rect = make_rect(9000, -500, 3840, 2160);
    window_cfg_check_placement(test_loc_here(), &cfg, monitors, array_len(monitors), true,
            make_rect(1920, 40, 1600, 900), true, false);

    cfg.rect = make_rect(1500, 800, 1000, 600);
    window_cfg_check_placement(test_loc_here(), &cfg, monitors, array_len(monitors), true,
            make_rect(1920 + 600, 40 + 300, 1000, 600), true, false);

    // Clamp undersized (w, h) up to 320x240 (or workarea if monitor is tiny).
    cfg.rect = make_rect(10, 20, 100, 80);
    window_cfg_check_placement(test_loc_here(), &cfg, monitors, array_len(monitors), true,
            make_rect(1930, 60, 320, 240), true, false);

    static const struct engine_monitor_info tiny[] = {
        { .name = str_lit("TINY"), .workarea = { 0, 0, 200, 150 }, .primary = true },
    };
    window_cfg_check_placement(test_loc_here(), &cfg, tiny, array_len(tiny), true,
            make_rect(0, 0, 200, 150), true, false);

    // 4. Matched non-primary without saved position centers on matched monitor.
    cfg.has_pos = false;
    cfg.rect = make_rect(0, 0, 1000, 600);
    window_cfg_check_placement(test_loc_here(), &cfg, monitors, array_len(monitors), true,
            make_rect(1920 + 300, 40 + 150, 1000, 600), true, false);

    // 5. Wayland (supports_pos = false) omits position and preserves size + maximized.
    cfg.has_pos = true;
    cfg.rect = make_rect(100, 50, 1200, 700);
    cfg.maximized = true;
    window_cfg_check_placement(test_loc_here(), &cfg, monitors, array_len(monitors), false,
            make_rect(1920, 40, 1200, 700), false, true);

    // 6. Empty cfg and empty monitor list fall back to 1280x800 without setting pos.
    locus_cleanup(engine_window_cfg_free) struct engine_window_cfg empty = {0};
    window_cfg_check_placement(test_loc_here(), &empty, monitors, array_len(monitors), true,
            make_rect(0, 0, 1280, 800), false, false);
    window_cfg_check_placement(test_loc_here(), &empty, nullptr, 0, true,
            make_rect(0, 0, 1280, 800), false, false);
}

static void t_window_cfg_capture(void)
{
    static const struct engine_monitor_info monitors[] = {
        { .name = str_lit("DP-1"),   .workarea = { 0, 0, 1920, 1040 },    .primary = true  },
        { .name = str_lit("HDMI-1"), .workarea = { 1920, 40, 1366, 768 }, .primary = false },
    };

    locus_cleanup(engine_window_cfg_free) struct engine_window_cfg out = {0};

    // 1. Windowed on primary monitor records monitor-relative coordinates.
    engine_window_capture_cfg(
            make_rect(150, 90, 1280, 800), true,
            make_rect(150, 90, 1280, 800), true,
            false, monitors, array_len(monitors), &out);
    expect(str_eq(strbuf_str(&out.monitor), str_lit("DP-1")));
    expect(rect_eq(out.rect, make_rect(150, 90, 1280, 800)));
    expect(out.has_pos && out.has_size && !out.maximized);

    // 2. Maximized after moving from DP-1 to smaller HDMI-1 preserves unmaximized size,
    //    records HDMI-1, and clamps relative restore position into HDMI-1 workarea.
    engine_window_capture_cfg(
            make_rect(600, 400, 1200, 700), true,
            make_rect(1920, 40, 1366, 768), true,
            true, monitors, array_len(monitors), &out);
    expect(str_eq(strbuf_str(&out.monitor), str_lit("HDMI-1")));
    expect(rect_eq(out.rect, make_rect(166, 68, 1200, 700)));
    expect(out.has_pos && out.has_size && out.maximized);

    // 3. Wayland (no position support) preserves size, primary monitor, and maximized state.
    engine_window_capture_cfg(
            make_rect(0, 0, 1440, 900), false,
            make_rect(0, 0, 1920, 1040), false,
            true, monitors, array_len(monitors), &out);
    expect(str_eq(strbuf_str(&out.monitor), str_lit("DP-1")));
    expect(!out.has_pos);
    expect(out.has_size);
    expect_eq(out.rect.w, 1440);
    expect_eq(out.rect.h, 900);
    expect(out.maximized);

    // 4. Iconified capture (has_current_pos=false) falls back to restore_rect monitor (HDMI-1).
    engine_window_capture_cfg(
            make_rect(2000, 100, 1200, 700), true,
            make_rect(0, 0, 0, 0), false,
            false, monitors, array_len(monitors), &out);
    expect(str_eq(strbuf_str(&out.monitor), str_lit("HDMI-1")));
    expect(rect_eq(out.rect, make_rect(80, 60, 1200, 700)));
    expect(out.has_pos && out.has_size);

    // 5. Large synthetic coordinates do not overflow signed int64_t in overlap area math.
    static const struct engine_monitor_info huge_mons[] = {
        { .name = str_lit("HUGE-1"), .workarea = { INT64_MAX - 1000, 0, 2000, INT64_MAX / 2 }, .primary = true },
        { .name = str_lit("HUGE-2"), .workarea = { 0, 0, 1920, 1080 }, .primary = false },
    };
    engine_window_capture_cfg(
            make_rect(INT64_MAX - 500, 0, 2000, INT64_MAX / 2), true,
            make_rect(INT64_MAX - 500, 0, 2000, INT64_MAX / 2), true,
            false, huge_mons, array_len(huge_mons), &out);
    expect(str_eq(strbuf_str(&out.monitor), str_lit("HUGE-1")));
}


// -----------------------------------------------------------------------------
// errors & edge cases
// -----------------------------------------------------------------------------

static void t_window_cfg_errors_and_unknowns(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_window_err_XXXXXX");
    require(dir.ok);

    // Missing file returns ok with empty zeroed cfg and silent stderr.
    locus_cleanup(strbuf_free) struct strbuf missing = {0};
    path_join(&missing, make_str_cstr(dir.path), str_lit("does_not_exist"));

    locus_cleanup(engine_window_cfg_free) struct engine_window_cfg cfg = {
        .monitor = strbuf_from(str_lit("STALE")),
        .has_pos = true,
        .has_size = true,
        .maximized = true,
    };

    test_stderr_clear();
    expect(engine_window_cfg_load(&cfg, strbuf_str(&missing)));
    char err_buf[512] = {0};
    expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
    expect_eq(cfg.monitor.len, 0U);
    expect(!cfg.has_pos && !cfg.has_size && !cfg.maximized);

    // Unknown keys inside (window ...) and unrelated top-level forms are skipped cleanly.
    static constexpr char with_unknowns[] =
            "(version 2)\n"
            "(window\n"
            "  (future_flag true)\n"
            "  (nested_ext (a 1) (b \"two\"))\n"
            "  (monitor \"eDP-1\")\n"
            "  (w 1280)\n"
            "  (h 720)\n"
            "  (maximized true))\n"
            "(keybindings (bind \"view.light\" \"l\"))\n";
    test_stderr_clear();
    expect(engine_window_cfg_load_mem(&cfg, str_lit("unk"), make_str(with_unknowns, sizeof(with_unknowns) - 1)));
    expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
    expect(str_eq(strbuf_str(&cfg.monitor), str_lit("eDP-1")));
    expect(!cfg.has_pos);
    expect(cfg.has_size);
    expect_eq(cfg.rect.w, 1280);
    expect_eq(cfg.rect.h, 720);
    expect(cfg.maximized);

    // Invalid sizes, wrong types, and syntax errors fail cleanly with stderr diagnostic.
    static const char *const bad_cases[] = {
        "(window (w 0) (h 800))",
        "(window (w -100) (h 800))",
        "(window (w 32769) (h 800))",
        "(window (w 800) (h 0))",
        "(window (w 800) (h -5))",
        "(window (w 800) (h 40000))",
        "(window (maximized 123))",
        "(window (x \"bad\"))",
        "(window (w 800",
        "not_a_form",
    };

    for (size_t i = 0; i < array_len(bad_cases); ++i) {
        test_scope("bad_case=%zu", i) {
            test_stderr_clear();
            expect(!engine_window_cfg_load_mem(
                    &cfg, str_lit("bad"), make_str_cstr(bad_cases[i])));
            expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
            expect(!cfg.has_pos && !cfg.has_size && !cfg.maximized);
        }
    }

    // Partial (x ...) without y or (w ...) without h must zero leaked axes.
    expect(engine_window_cfg_load_mem(
            &cfg, str_lit("partial_x"), str_lit("(window (x 100) (w 800) (h 600))")));
    expect(!cfg.has_pos);
    expect_eq(cfg.rect.x, 0);
    expect_eq(cfg.rect.y, 0);
    expect(cfg.has_size);
    expect_eq(cfg.rect.w, 800);
    expect_eq(cfg.rect.h, 600);

    expect(engine_window_cfg_load_mem(
            &cfg, str_lit("partial_yw"), str_lit("(window (y 200) (w 800))")));
    expect(!cfg.has_pos);
    expect_eq(cfg.rect.x, 0);
    expect_eq(cfg.rect.y, 0);
    expect(!cfg.has_size);
    expect_eq(cfg.rect.w, 0);
    expect_eq(cfg.rect.h, 0);

    // Non-regular path (directory) and empty path fail cleanly.
    test_stderr_clear();
    expect(!engine_window_cfg_load(&cfg, make_str_cstr(dir.path)));
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);

    test_stderr_clear();
    expect(!engine_window_cfg_load(&cfg, str_lit("")));
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);

    test_stderr_clear();
    expect(!engine_window_cfg_save(&cfg, str_lit("")));
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case window_cfg_tests[] = {
    test_case(window_cfg_roundtrip_and_disk),
    test_case(window_cfg_keybindings_coexistence),
    test_case(window_cfg_resolve_placement),
    test_case(window_cfg_capture),
    test_case(window_cfg_errors_and_unknowns),
};
