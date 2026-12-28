/* script_test.c
   Rémi Attab (remi.attab@gmail.com), 02 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void script_check_fail_n(
        struct test_loc loc,
        const char *label,
        const char *src,
        size_t len,
        const char *exp_err)
{
    test_scope_push(loc, "case=%s", label);
    test_stderr_clear();

    expect(!chrome_script_run_mem(label, src, len, 0));

    char err_buf[512] = {0};
    size_t err_len = test_stderr_read(err_buf, sizeof(err_buf));
    expect_gt(err_len, 0U);
    if (exp_err) expect_not_null(strstr(err_buf, exp_err));

    test_scope_pop();
}

static void script_check_fail(
        struct test_loc loc,
        const char *label,
        const char *src,
        const char *exp_err)
{
    script_check_fail_n(loc, label, src, strlen(src), exp_err);
}


// -----------------------------------------------------------------------------
// mock mode tests
// -----------------------------------------------------------------------------

static void t_script_primitives_and_pos(void)
{
    chrome_ws_test_begin();

    // Empty memory script is a valid no-op, and nullptr script name defaults cleanly.
    expect(chrome_script_run_mem("empty", "", 0, 0));
    expect(chrome_script_run_mem("null_empty", nullptr, 0, 0));
    expect(chrome_script_run_mem(nullptr, "(frame)", 7, 0));

    // Pending primitives accumulate on the frame without stepping until (frame).
    static constexpr char src_pending[] =
            "; comment\n"
            "(mouse (pos rail.menu_btn (2 -1)))\n"
            "(button down left alt shift)\n"
            "(key down \"-\" ctrl)\n"
            "(key repeat escape)\n"
            "(text \"Hi!\\n\")\n"
            "(scroll (0.5 -1.5))\n";
    expect(chrome_script_run_mem("pending", src_pending, sizeof(src_pending) - 1, 0));

    struct pos open_pos = {0};
    require(chrome_elem_pos(chrome_view_rail, str_lit("menu_btn"), &open_pos));
    expect_eq(ev_mouse_pos().x, open_pos.x + 2);
    expect_eq(ev_mouse_pos().y, open_pos.y - 1);
    expect(ev_button_down(ev_button_left));

    const struct ev_key *k1 = ev_next_key(nullptr);
    require_not_null(k1);
    expect_eq(k1->c, (uint16_t) '-');
    expect_eq(k1->state, ev_state_down);
    expect_eq(k1->mods, ev_mods_ctrl);

    const struct ev_key *k2 = ev_next_key(k1);
    require_not_null(k2);
    expect_eq(k2->c, (uint16_t) ev_key_escape);
    expect_eq(k2->state, ev_state_repeat);
    expect_null(ev_next_key(k2));

    static const uint32_t exp_cps[] = { 'H', 'i', '!', '\n' };
    const struct ev_text *tx = nullptr;
    for (size_t i = 0; i < array_len(exp_cps); ++i) {
        tx = ev_next_text(tx);
        require_not_null(tx);
        expect_eq(tx->codepoint, exp_cps[i]);
    }
    expect_null(ev_next_text(tx));

    const struct ev_scroll *sc = ev_next_scroll(nullptr);
    require_not_null(sc);
    expect_near(sc->dx, 0.5, 1e-12);
    expect_near(sc->dy, -1.5, 1e-12);
    expect_null(ev_next_scroll(sc));

    // (frame) flushes queued events while button down state persists until up;
    // mouse.leave sets mouse.in = false so ev_mouse() returns nullptr.
    static constexpr char src_flush[] =
            "(frame 2)\n"
            "(button up left)\n"
            "(frame)\n"
            "(mouse.leave (15 25))\n";
    expect(chrome_script_run_mem("flush", src_flush, sizeof(src_flush) - 1, 0));
    expect(!ev_button_down(ev_button_left));
    expect_null(ev_mouse());
    expect_eq(ev_mouse_pos().x, 15);
    expect_eq(ev_mouse_pos().y, 25);

    // Omitting .elem defaults to panel; quoted target and click / press / drag sugar.
    static constexpr char src_panel_pos[] = "(mouse (pos rail))\n";
    expect(chrome_script_run_mem("panel_pos", src_panel_pos, sizeof(src_panel_pos) - 1, 0));
    struct pos panel_pos = {0};
    require(chrome_elem_pos(chrome_view_rail, str_lit("panel"), &panel_pos));
    expect_eq(ev_mouse_pos().x, panel_pos.x);
    expect_eq(ev_mouse_pos().y, panel_pos.y);

    static constexpr char src_sugar[] =
            "(click right (pos \"rail.tool_wall\") ctrl)\n"
            "(press return alt)\n"
            "(drag left (10 10) (50 30) 3)\n";
    expect(chrome_script_run_mem("sugar", src_sugar, sizeof(src_sugar) - 1, 0));
    expect_eq(ev_mouse_pos().x, 50);
    expect_eq(ev_mouse_pos().y, 30);
    expect(!ev_button_down(ev_button_left));
    expect(!ev_button_down(ev_button_right));
    expect_null(ev_next_key(nullptr));
    expect_null(ev_next_button(nullptr));
    expect_null(ev_next_text(nullptr));
    expect_null(ev_next_scroll(nullptr));

    // (chrome.*) visibility, toggle, flush-before-pos, & reset commands inside scripts.
    static constexpr char src_chrome[] =
            "(chrome.hide rail)\n"
            "(frame)\n";
    expect(chrome_script_run_mem("chrome_hide", src_chrome, sizeof(src_chrome) - 1, 0));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_rail, str_lit("panel"))));

    static constexpr char src_chrome_show_pos[] =
            "(chrome.show rail)\n"
            "(mouse (pos rail.menu_btn))\n";
    expect(chrome_script_run_mem("chrome_show_pos", src_chrome_show_pos, sizeof(src_chrome_show_pos) - 1, 0));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_rail, str_lit("panel"))));
    expect_eq(ev_mouse_pos().x, open_pos.x);
    expect_eq(ev_mouse_pos().y, open_pos.y);

    static constexpr char src_chrome_toggle[] = "(chrome.toggle rail)\n(frame)\n";
    expect(chrome_script_run_mem("chrome_toggle_off", src_chrome_toggle, sizeof(src_chrome_toggle) - 1, 0));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_rail, str_lit("panel"))));
    expect(chrome_script_run_mem("chrome_toggle_on", src_chrome_toggle, sizeof(src_chrome_toggle) - 1, 0));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_rail, str_lit("panel"))));

    static constexpr char src_chrome_reset[] =
            "(chrome.hide rail)\n"
            "(chrome.reset)\n"
            "(frame)\n";
    expect(chrome_script_run_mem("chrome_reset", src_chrome_reset, sizeof(src_chrome_reset) - 1, 0));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_rail, str_lit("panel"))));

    // Pending input events must flush before imperative (chrome.*) commands so a
    // prior release on rail.drawer_assets cannot retroactively undo (chrome.show light).
    static constexpr char src_chrome_event_order[] =
            "(mouse (pos rail.drawer_assets))\n"
            "(button up left)\n"
            "(chrome.show light)\n"
            "(mouse (pos light.sun))\n"
            "(chrome.reset)\n"
            "(frame)\n";
    expect(chrome_script_run_mem("chrome_event_order",
            src_chrome_event_order, sizeof(src_chrome_event_order) - 1, 0));
    expect_eq(chrome_slot(chrome_slot_back), chrome_view_editor);

    // Empty text, valid & invalid UTF-8 text, and space/symbol keys.
    static constexpr char src_text_key[] =
            "(frame)\n"
            "(text \"\")\n"
            "(text \"caf\xc3\xa9 \xf0\x9f\x90\x89\xff\xfe\")\n"
            "(key down \" \")\n"
            "(key down a)\n";
    expect(chrome_script_run_mem("text_key", src_text_key, sizeof(src_text_key) - 1, 0));
    static const uint32_t utf8_cps[] = {
        'c', 'a', 'f', 0x00E9, ' ', 0x1F409, str_utf8_replacement, str_utf8_replacement,
    };
    const struct ev_text *utx = nullptr;
    for (size_t i = 0; i < array_len(utf8_cps); ++i) {
        utx = ev_next_text(utx);
        require_not_null(utx);
        expect_eq(utx->codepoint, utf8_cps[i]);
    }
    expect_null(ev_next_text(utx));

    const struct ev_key *ks = ev_next_key(nullptr);
    require_not_null(ks);
    expect_eq(ks->c, (uint16_t) ' ');
    expect_eq(ks->state, ev_state_down);
    const struct ev_key *ka = ev_next_key(ks);
    require_not_null(ka);
    expect_eq(ka->c, (uint16_t) 'a');
    expect_eq(ka->state, ev_state_down);
    expect_null(ev_next_key(ka));

    // Extreme coordinate drag does not trigger signed/float-to-int UB.
    static constexpr char src_extreme_drag[] =
            "(drag left (-9223372036854775808 0) (9223372036854775807 0) 1)\n";
    expect(chrome_script_run_mem("extreme_drag", src_extreme_drag, sizeof(src_extreme_drag) - 1, 0));
    expect_eq(ev_mouse_pos().x, INT64_MAX);
    expect_eq(ev_mouse_pos().y, 0);

    // Extreme right-drag pan on editor canvas does not trigger int64_t overflow UB.
    static constexpr char src_extreme_pan[] =
            "(chrome.reset)\n"
            "(drag right (pos editor.canvas) (9223372036854775807 0))\n";
    expect(chrome_script_run_mem("extreme_pan", src_extreme_pan, sizeof(src_extreme_pan) - 1, 0));
    expect(pt_finite(session_cam_center()));

    chrome_test_end();
}

static void t_script_shortcuts_and_fn_keys(void)
{
    chrome_ws_test_begin();

    // f1..f12 parse in key and press forms.
    static constexpr char fn_keys[] =
            "(key down f1) (key down f2) (key down f3) (key down f4)\n"
            "(key down f5) (key down f6) (key down f7) (key down f8)\n"
            "(key down f9) (key down f10) (key down f11) (key down f12)\n";
    expect(chrome_script_run_mem("fn_keys", fn_keys, sizeof(fn_keys) - 1, 0));

    const struct ev_key *ev = nullptr;
    for (uint16_t k = ev_key_f1; k <= ev_key_f12; ++k) {
        ev = ev_next_key(ev);
        require_not_null(ev);
        expect_eq(ev->c, k);
        expect_eq(ev->state, ev_state_down);
    }
    expect_null(ev_next_key(ev));

    static constexpr char press_fn[] =
            "(press f1) (press f2) (press f3) (press f4)\n"
            "(press f5) (press f6) (press f7) (press f8)\n"
            "(press f9) (press f10) (press f11) (press f12)\n";
    expect(chrome_script_run_mem("press_fn", press_fn, sizeof(press_fn) - 1, 0));

    // Showing light and pressing '?' opens shortcuts modal and exposes
    // shortcuts.* elements for (pos shortcuts.*).
    static constexpr char chrome_sc[] =
            "(chrome.show light back)\n"
            "(press \"?\")\n"
            "(click left (pos shortcuts.tab_active))\n"
            "(click left (pos shortcuts.tab_conflicts))\n"
            "(click left (pos shortcuts.tab_all))\n"
            "(mouse (pos shortcuts.filter))\n"
            "(mouse (pos shortcuts.table))\n"
            "(mouse (pos shortcuts.summary))\n"
            "(mouse (pos shortcuts.modal))\n"
            "(mouse (pos shortcuts.tabs))\n";
    expect(chrome_script_run_mem("chrome_sc", chrome_sc, sizeof(chrome_sc) - 1, 0));
    expect_eq(chrome_slot(chrome_slot_back), chrome_view_light);
    expect(chrome_shortcuts_is_open());

    static constexpr char close_sc[] = "(click left (pos shortcuts.close))\n";
    expect(chrome_script_run_mem("close_sc", close_sc, sizeof(close_sc) - 1, 0));
    expect(!chrome_shortcuts_is_open());

    chrome_test_end();
}

static void t_script_file_and_stdin(void)
{
    chrome_test_begin();

    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_chrome_script_XXXXXX");
    require(dir.ok);

    char empty_path[PATH_MAX] = {0};
    test_join_path(empty_path, sizeof(empty_path), dir.path, "empty.cfg");
    test_write_file(test_loc_here(), empty_path, "", 0);
    expect(chrome_script_run_file(empty_path, 0));

    char script_path[PATH_MAX] = {0};
    test_join_path(script_path, sizeof(script_path), dir.path, "move.cfg");
    static constexpr char file_src[] = "(mouse (77 88)) (frame)";
    test_write_file(test_loc_here(), script_path, file_src, sizeof(file_src) - 1);
    expect(chrome_script_run_file(script_path, 0));
    expect_eq(ev_mouse_pos().x, 77);
    expect_eq(ev_mouse_pos().y, 88);

    // Pipe through STDIN_FILENO via "-" path.
    int pfd[2] = { -1, -1 };
    require(expect_eq(pipe(pfd), 0));
    int saved_stdin = dup(STDIN_FILENO);
    require(expect_ge(saved_stdin, 0));

    static constexpr char stdin_src[] = "(mouse (11 22))";
    ssize_t wr = write(pfd[1], stdin_src, sizeof(stdin_src) - 1);
    expect_eq(wr, (ssize_t) (sizeof(stdin_src) - 1));
    close(pfd[1]);

    require(expect_ge(dup2(pfd[0], STDIN_FILENO), 0));
    close(pfd[0]);
    expect(chrome_script_run_file("-", 0));
    expect_eq(ev_mouse_pos().x, 11);
    expect_eq(ev_mouse_pos().y, 22);

    require(expect_ge(dup2(saved_stdin, STDIN_FILENO), 0));
    close(saved_stdin);

    // Missing file, empty path, directory, and > 1 MiB scripts (disk & stdin) fail cleanly.
    test_stderr_clear();
    char missing_path[PATH_MAX] = {0};
    test_join_path(missing_path, sizeof(missing_path), dir.path, "missing.cfg");
    expect(!chrome_script_run_file(missing_path, 0));
    expect(!chrome_script_run_file(dir.path, 0));
    expect(!chrome_script_run_file(nullptr, 0));
    expect(!chrome_script_run_file("", 0));

    char big_path[PATH_MAX] = {0};
    test_join_path(big_path, sizeof(big_path), dir.path, "big.cfg");
    constexpr size_t over_max = (1U << 20) + 1;
    char *big_buf = mem_alloc(over_max);
    require_not_null(big_buf);
    memset(big_buf, ' ', over_max);
    test_write_file(test_loc_here(), big_path, big_buf, over_max);
    mem_free(big_buf);

    test_stderr_clear();
    expect(!chrome_script_run_file(big_path, 0));
    char err_buf[256] = {0};
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
    expect_not_null(strstr(err_buf, "exceeds"));

    int big_fd = open(big_path, O_RDONLY);
    require(expect_ge(big_fd, 0));
    int saved_stdin2 = dup(STDIN_FILENO);
    require(expect_ge(saved_stdin2, 0));
    require(expect_ge(dup2(big_fd, STDIN_FILENO), 0));
    close(big_fd);
    test_stderr_clear();
    expect(!chrome_script_run_file("-", 0));
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
    expect_not_null(strstr(err_buf, "exceeds"));
    require(expect_ge(dup2(saved_stdin2, STDIN_FILENO), 0));
    close(saved_stdin2);

    chrome_test_end();
}

static void t_script_errors(void)
{
    chrome_test_begin();

    script_check_fail(test_loc_here(), "unknown_cmd", "(bogus)", "unknown script command");
    script_check_fail(test_loc_here(), "extra_frame", "(frame 1 2)", "unexpected token");
    script_check_fail(test_loc_here(), "extra_chrome_reset", "(chrome.reset extra)", "unexpected token");
    script_check_fail(
            test_loc_here(), "extra_scroll", "(scroll (1.0 2.0) extra)", "unexpected token");
    script_check_fail(test_loc_here(), "extra_pos", "(mouse (1 2 3))", "unexpected token");
    script_check_fail(test_loc_here(), "bad_frame_0", "(frame 0)", "out of range");
    script_check_fail(test_loc_here(), "bad_frame_big", "(frame 10001)", "out of range");
    script_check_fail(
            test_loc_here(), "bad_drag_0", "(drag left (0 0) (10 10) 0)", "out of range");
    script_check_fail(
            test_loc_here(), "bad_drag_big", "(drag left (0 0) (10 10) 1001)", "out of range");
    script_check_fail(test_loc_here(), "bad_view", "(chrome.show nope)", "unknown chrome view");
    script_check_fail(test_loc_here(), "nil_view", "(chrome.show nil)", "unknown chrome view");
    script_check_fail(
            test_loc_here(), "bad_slot_for_view", "(chrome.show rail back)",
            "does not support slot");
    script_check_fail(
            test_loc_here(), "bad_pos_kw", "(mouse (bad rail.menu_btn))", "expected 'pos'");
    script_check_fail(
            test_loc_here(), "bad_pos_trailing_dot", "(mouse (pos rail.))",
            "empty chrome element");
    script_check_fail(
            test_loc_here(), "bad_pos_elem", "(mouse (pos rail.nope))",
            "unknown or hidden");
    script_check_fail(
            test_loc_here(), "pos_overflow",
            "(mouse (pos rail.menu_btn (9223372036854775807 0)))", "position offset overflow");
    script_check_fail(
            test_loc_here(), "hidden_pos",
            "(chrome.hide rail) (mouse (pos rail.menu_btn))", "unknown or hidden");
    script_check_fail(test_loc_here(), "trunc_frame", "(frame 1", "unexpected token");
    script_check_fail(test_loc_here(), "trunc_frame_eof", "(frame", "unexpected eof");
    script_check_fail(test_loc_here(), "stray_close", ")", "unexpected ')'");
    script_check_fail(test_loc_here(), "malformed_top", "!bad", "invalid character");
    script_check_fail(
            test_loc_here(), "trunc_pos", "(mouse (pos rail.menu_btn", "unexpected token");
    script_check_fail(
            test_loc_here(), "bad_btn_state", "(button hold left)", "symbol 'hold' not in table");
    script_check_fail(
            test_loc_here(), "bad_btn", "(button down thumb)", "symbol 'thumb' not in table");
    script_check_fail(
            test_loc_here(), "bad_mod", "(click left (1 2) hyper)", "symbol 'hyper' not in table");
    script_check_fail(test_loc_here(), "bad_key", "(key down nonexistent)", "unknown key");
    script_check_fail(test_loc_here(), "bad_key_str", "(key down \"ab\")", "invalid key string");
    script_check_fail(test_loc_here(), "bad_key_nl", "(key down \"\\n\")", "invalid key string");
    script_check_fail(test_loc_here(), "bad_key_del", "(key down \"\x7f\")", "invalid key string");
    script_check_fail(
            test_loc_here(), "shot_no_gl", "(shot \"out.png\")", "requires headless engine");
    script_check_fail(test_loc_here(), "shot_empty", "(shot \"\")", "invalid screenshot path");
    script_check_fail(test_loc_here(), "shot_dpi_0", "(shot \"out.png\" 0)", "out of range");
    script_check_fail(
            test_loc_here(), "shot_dpi_big", "(shot \"x.png\" 65536)", "out of range");
    static constexpr char shot_nul[] = "(shot \"x\0y.png\")";
    script_check_fail_n(
            test_loc_here(), "shot_nul", shot_nul, sizeof(shot_nul) - 1,
            "invalid screenshot path");
    script_check_fail(
            test_loc_here(), "load_missing", "(load \"/tmp/locus_nonexistent_map_xyz.locus\")",
            "failed to read .locus file");
    script_check_fail(
            test_loc_here(), "load_bad_ext", "(load \"/tmp/locus_unsupported.txt\")",
            "unsupported map format");
    script_check_fail(
            test_loc_here(), "load_empty", "(load \"\")", "invalid map path");
    script_check_fail(
            test_loc_here(), "save_empty", "(save \"\")", "invalid map path");

    // Stops on first error without executing subsequent commands.
    test_stderr_clear();
    expect(!chrome_script_run_mem("stop_first", "(bogus) (mouse (99 99))", 23, 0));
    expect_ne(ev_mouse_pos().x, 99);

    chrome_test_end();
}


// -----------------------------------------------------------------------------
// headless EGL screenshot test
// -----------------------------------------------------------------------------

static void t_script_headless_shots(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_chrome_shot_XXXXXX");
    require(dir.ok);

    chrome_ws_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(320, 200),
        .no_msaa = true,
    });

    char shot1[PATH_MAX] = {0};
    char shot2[PATH_MAX] = {0};
    char shot3[PATH_MAX] = {0};
    char shot4[PATH_MAX] = {0};
    test_join_path(shot1, sizeof(shot1), dir.path, "01_init.png");
    test_join_path(shot2, sizeof(shot2), dir.path, "02_hover.png");
    test_join_path(shot3, sizeof(shot3), dir.path, "03_hidden.png");
    test_join_path(shot4, sizeof(shot4), dir.path, "04_default_dpi.png");

    // Capture rail rect before hiding it.
    engine_step();
    struct rect r_open = chrome_elem_rect(chrome_view_rail, str_lit("menu_btn"));
    struct rect r_panel = chrome_elem_rect(chrome_view_rail, str_lit("panel"));
    expect_gt(r_open.w, 0);
    expect_gt(r_panel.w, 0);

    locus_cleanup(strbuf_free) struct strbuf script = {0};
    strbuf_fmt(&script,
            "(chrome.reset)\n"
            "(shot \"%s\")\n"
            "(mouse (pos rail.menu_btn))\n"
            "(shot \"%s\")\n"
            "(chrome.hide rail)\n"
            "(shot \"%s\" 300)\n",
            shot1, shot2, shot3);

    expect(chrome_script_run_mem("headless.cfg", strbuf_cstr(&script), script.len, 0));

    // Omitting dpi inherits default_dpi passed to chrome_script_run_mem().
    locus_cleanup(strbuf_free) struct strbuf dpi_script = {0};
    strbuf_fmt(&dpi_script, "(shot \"%s\")\n", shot4);
    expect(chrome_script_run_mem("dpi.cfg", strbuf_cstr(&dpi_script), dpi_script.len, 144));

    // Relative shots resolve under shot_dir (creating subdirs) and reject '..' traversal.
    struct chrome_script_opts rel_opts = { .shot_dir = make_str_cstr(dir.path) };
    static constexpr char rel_script[] = "(shot \"sub/05_rel.png\")\n";
    expect(chrome_script_run_mem_opts("rel.cfg", rel_script, sizeof(rel_script) - 1, rel_opts));

    test_stderr_clear();
    static constexpr char esc_script[] = "(shot \"../escape.png\")\n";
    expect(!chrome_script_run_mem_opts("esc.cfg", esc_script, sizeof(esc_script) - 1, rel_opts));
    char err_buf[256] = {0};
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
    expect_not_null(strstr(err_buf, "invalid screenshot path"));

    chrome_ws_test_headless_end();

    char shot5[PATH_MAX] = {0};
    test_join_path(shot5, sizeof(shot5), dir.path, "sub/05_rel.png");

    locus_cleanup(image_free) struct image img1 = image_load(make_str_cstr(shot1));
    locus_cleanup(image_free) struct image img2 = image_load(make_str_cstr(shot2));
    locus_cleanup(image_free) struct image img3 = image_load(make_str_cstr(shot3));
    locus_cleanup(image_free) struct image img4 = image_load(make_str_cstr(shot4));
    locus_cleanup(image_free) struct image img5 = image_load(make_str_cstr(shot5));

    require(!image_is_nil(img1));
    require(!image_is_nil(img2));
    require(!image_is_nil(img3));
    require(!image_is_nil(img4));
    require(!image_is_nil(img5));

    expect_eq(img1.w, 320U);
    expect_eq(img1.h, 200U);
    expect_eq(img3.dpi.x, 300U);
    expect_eq(img3.dpi.y, 300U);
    expect_eq(img4.dpi.x, 144U);
    expect_eq(img4.dpi.y, 144U);
    expect_eq(img5.w, 320U);
    expect_eq(img5.h, 200U);

    // Isolated chrome_opts.assets_dir scans synchronously and chrome_drain_assets()
    // settles pending thumbnail/canvas decodes before screenshot capture.
    char assets_root[PATH_MAX] = {0};
    char paths_dir[PATH_MAX] = {0};
    char asset_png[PATH_MAX] = {0};
    test_join_path(assets_root, sizeof(assets_root), dir.path, "assets");
    test_join_path(paths_dir, sizeof(paths_dir), assets_root, "textures/paths");
    test_join_path(asset_png, sizeof(asset_png), paths_dir, "stone_path.png");
    require(dir_create_all(make_str_cstr(paths_dir)));
    locus_cleanup(image_free) struct image tile = image_new(16, 16);
    for (uint32_t y = 0; y < 16; ++y)
        for (uint32_t x = 0; x < 16; ++x)
            *image_at(&tile, x, y) = make_rgba(180, 120, 60, 255);
    require(image_save(&tile, make_str_cstr(asset_png)));

    require(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(320, 200),
        .no_msaa = true,
    }));
    chrome_init((struct chrome_opts) { .assets_dir = make_str_cstr(assets_root) });
    panels_register();
    editor_register();
    chrome_reset();
    engine_set_host(chrome_test_host());

    struct assets_query_res qres = {0};
    assets_query(session_assets_db(), (struct assets_query_opts) { .kind = asset_kind_path }, &qres);
    expect_eq(assets_db_result_count(&qres), 1U);
    asset_id aid = assets_db_result_id(&qres, 0);
    assets_query_res_free(&qres);

    // Request a thumbnail decode, then let (shot ...) auto-drain it to completion.
    (void) assets_db_thumb_get(session_assets_db(), aid, 1U);
    static constexpr char drain_script[] = "(shot \"sub/06_drained.png\")\n";
    expect(chrome_script_run_mem_opts(
            "drain.cfg", drain_script, sizeof(drain_script) - 1, rel_opts));
    expect(!assets_db_pending(session_assets_db()));
    struct assets_tex ready = assets_db_thumb_get(session_assets_db(), aid, 1U);
    expect(!ready.pending);
    expect_ne(ready.tex, 0U);

    engine_set_host((struct engine_host) {0});
    chrome_close();
    engine_close();

    // Hover changes pixels inside the 'menu' button, while background stays identical.
    expect(chrome_test_rects_differ(&img1, &img2, r_open));
    expect(!chrome_test_rects_differ(&img1, &img2, make_rect(100, 50, 120, 80)));

    // Hiding the rail changes pixels in the rail panel and exposes editor well.
    expect(chrome_test_rects_differ(&img1, &img3, r_panel));
    struct rgba bg = *image_at(&img3, (uint32_t) (r_open.x + 2), (uint32_t) (r_open.y + 2));
    expect_eq(bg.r, ui_st.bg.well.r);
    expect_eq(bg.g, ui_st.bg.well.g);
    expect_eq(bg.b, ui_st.bg.well.b);
    expect_eq(bg.a, 255U);
}

static void t_script_save_and_load_roundtrip(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_chrome_save_load_XXXXXX");
    require(dir.ok);

    chrome_ws_test_begin();
    expect(session_set_map_name(str_lit("Scripted Dungeon")));
    map_id lvl2 = session_add_level(str_lit("Crypt"), 1);
    require(lvl2 != map_id_nil);

    char map_path[PATH_MAX] = {0};
    test_join_path(map_path, sizeof(map_path), dir.path, "round trip.locus");

    locus_cleanup(strbuf_free) struct strbuf save_src = {0};
    strbuf_fmt(&save_src, "(save $\"%s\")\n", map_path);
    expect(chrome_script_run_mem("save_map", strbuf_cstr(&save_src), save_src.len, 0));
    expect(file_exists(make_str_cstr(map_path)));

    // Mutate current map, then reload via (load "...") and verify state is restored.
    expect(session_set_map_name(str_lit("Overwritten")));
    expect_str_eq(strbuf_cstr(&session_map()->name), "Overwritten");

    locus_cleanup(strbuf_free) struct strbuf load_src = {0};
    strbuf_fmt(&load_src, "(load \"%s\")\n(frame)\n", map_path);
    expect(chrome_script_run_mem("load_map", strbuf_cstr(&load_src), load_src.len, 0));
    expect_str_eq(strbuf_cstr(&session_map()->name), "Scripted Dungeon");
    expect_eq(session_map()->levels.len, 2U);
    expect(!session_dirty());

    chrome_test_end();
}

// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

static void script_fuzz_one(
        struct chrome_ws_asset_fixture *ff,
        const uint8_t *data, size_t len, uint32_t default_dpi)
{
    chrome_reset();
    chrome_ws_asset_fixture_reset(ff, false);
    ev_inject_reset();
    test_stderr_clear();

    char *buf = mem_alloc(len ? len : 1);
    require_not_null(buf);
    if (len && data) memcpy(buf, data, len);

    bool ok = chrome_script_run_mem_opts("fuzz.cfg", buf, len, (struct chrome_script_opts) {
        .default_dpi = default_dpi,
        .disable_io = true,
    });
    mem_free(buf);

    chrome_test_check_stderr(test_loc_here(), ok);

    engine_step();
    chrome_test_check_state(test_loc_here());

    chrome_reset();
    session_set_assets_db(nullptr);
    ev_inject_reset();
    chrome_test_check_reset(test_loc_here());
}

static void t_script_fuzz(void)
{
    static const char *const corpus[] = {
        "(mouse (10 20))",
        "(mouse (pos rail.menu_btn (1 -1)))",
        "(mouse (pos rail))",
        "(mouse.leave (5 5))",
        "(button down left alt)",
        "(key down escape ctrl)",
        "(text \"abc\\n\")",
        "(scroll (0.5 -1.5))",
        "(chrome.hide rail) (chrome.show rail)",
        "(chrome.toggle showcase) (chrome.toggle light) (frame)",
        "(chrome.show showcase left) (chrome.show light back) (chrome.reset) (frame)",
        "(chrome.show showcase left) (click left (pos showcase.apply)) (press tab) (frame)",
        "(chrome.show showcase left) (click left (pos showcase.tab_lists)) (mouse (pos showcase.list)) (scroll (0 -2))",
        "(chrome.show showcase left) (click left (pos showcase.falloff)) (press escape)",
        "(chrome.show showcase left) (click left (pos showcase.tab_dialogs)) (click left (pos showcase.open_confirm)) (press escape)",
        "(chrome.show light back) (click left (pos light.sun)) (drag left (pos light.canvas (-20 -10)) (pos light.canvas (20 10)) 2)",
        "; comment line\n(click left (pos \"rail.drawer_assets\")) ; inline comment\n(mouse (pos \"assets.assets_search\" (2 -1)))",
        "(shot \"out.png\" 150)",
        "(click left (pos rail.tool_wall))",
        "(press space shift)",
        "(drag left (0 0) (20 20) 2)",
        "(frame 2)",
    };

    static constexpr uint32_t dpi_opts[] = { 0, 96, 150, 300 };

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(256);
    locus_cleanup(chrome_ws_asset_fixture_close) struct chrome_ws_asset_fixture ff = {0};
    chrome_ws_test_begin();
    while (test_fuzz_next(&fz)) {
        // Periodically reset font atlas state across PRNG iterations; skip in
        // AFL/input mode so per-input execution remains deterministic.
        if (fz.mode == test_fuzz_mode_prng && fz.iter > 0 && (fz.iter % 64) == 0) {
            chrome_test_end();
            chrome_ws_test_begin();
        }

        const uint8_t *in = nullptr;
        size_t len = 0;
        if (test_fuzz_input(&fz, &in, &len)) {
            // Bound input size so multi-KB (text "...") strings cannot force dozens of
            // redundant software-rendered frames inside AFL++'s per-exec timeout.
            if (len > 2048U) len = 2048U;
            script_fuzz_one(&ff, in, len, 0);
            continue;
        }

        uint8_t buf[512] = {0};
        if (test_fuzz_bool(&fz)) {
            const char *seed = corpus[test_fuzz_index(&fz, array_len(corpus))];
            len = strlen(seed);
            memcpy(buf, seed, len);
            len = test_fuzz_mutate(&fz, buf, len, sizeof(buf));
        }
        else {
            len = test_fuzz_len(&fz, 0, sizeof(buf));
            test_fuzz_bytes(&fz, buf, len);
        }

        uint32_t default_dpi = dpi_opts[test_fuzz_index(&fz, array_len(dpi_opts))];
        script_fuzz_one(&ff, buf, len, default_dpi);
    }

    chrome_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case script_tests[] = {
    test_case(script_primitives_and_pos),
    test_case(script_shortcuts_and_fn_keys),
    test_case(script_file_and_stdin),
    test_case(script_errors),
    test_case(script_headless_shots),
    test_case(script_save_and_load_roundtrip),
    test_fuzz_case(script_fuzz),
};
