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

    expect(!ux_script_run_mem(label, src, len, 0));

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

static bool script_rects_differ(const struct image *a, const struct image *b, struct rect r)
{
    uint32_t x0 = (uint32_t) locus_max(r.x, (unit) 0);
    uint32_t y0 = (uint32_t) locus_max(r.y, (unit) 0);
    uint32_t x1 = (uint32_t) locus_min(r.x + r.w, (unit) a->w);
    uint32_t y1 = (uint32_t) locus_min(r.y + r.h, (unit) a->h);

    for (uint32_t y = y0; y < y1; ++y) {
        for (uint32_t x = x0; x < x1; ++x) {
            struct rgba pa = *image_at((struct image *) a, x, y);
            struct rgba pb = *image_at((struct image *) b, x, y);
            if (pa.r != pb.r || pa.g != pb.g || pa.b != pb.b || pa.a != pb.a)
                return true;
        }
    }
    return false;
}


// -----------------------------------------------------------------------------
// mock mode tests
// -----------------------------------------------------------------------------

static void t_script_primitives_and_pos(void)
{
    ux_test_begin();

    // Empty memory script is a valid no-op, and nullptr script name defaults cleanly.
    expect(ux_script_run_mem("empty", "", 0, 0));
    expect(ux_script_run_mem("null_empty", nullptr, 0, 0));
    expect(ux_script_run_mem(nullptr, "(frame)", 7, 0));

    // Pending primitives accumulate on the frame without stepping until (frame).
    static constexpr char src_pending[] =
            "; comment\n"
            "(mouse (pos toolbar.open (2 -1)))\n"
            "(button down left alt shift)\n"
            "(key down \"-\" ctrl)\n"
            "(key repeat escape)\n"
            "(text \"Hi!\\n\")\n"
            "(scroll (0.5 -1.5))\n";
    expect(ux_script_run_mem("pending", src_pending, sizeof(src_pending) - 1, 0));

    struct pos open_pos = {0};
    require(ux_elem_pos(ux_view_toolbar, str_lit("open"), &open_pos));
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
    expect(ux_script_run_mem("flush", src_flush, sizeof(src_flush) - 1, 0));
    expect(!ev_button_down(ev_button_left));
    expect_null(ev_mouse());
    expect_eq(ev_mouse_pos().x, 15);
    expect_eq(ev_mouse_pos().y, 25);

    // Omitting .elem defaults to panel; quoted target and click / press / drag sugar.
    static constexpr char src_panel_pos[] = "(mouse (pos toolbar))\n";
    expect(ux_script_run_mem("panel_pos", src_panel_pos, sizeof(src_panel_pos) - 1, 0));
    struct pos panel_pos = {0};
    require(ux_elem_pos(ux_view_toolbar, str_lit("panel"), &panel_pos));
    expect_eq(ev_mouse_pos().x, panel_pos.x);
    expect_eq(ev_mouse_pos().y, panel_pos.y);

    static constexpr char src_sugar[] =
            "(click right (pos \"toolbar.save\") ctrl)\n"
            "(press return alt)\n"
            "(drag left (10 10) (50 30) 3)\n";
    expect(ux_script_run_mem("sugar", src_sugar, sizeof(src_sugar) - 1, 0));
    expect_eq(ev_mouse_pos().x, 50);
    expect_eq(ev_mouse_pos().y, 30);
    expect(!ev_button_down(ev_button_left));
    expect(!ev_button_down(ev_button_right));
    expect_null(ev_next_key(nullptr));
    expect_null(ev_next_button(nullptr));
    expect_null(ev_next_text(nullptr));
    expect_null(ev_next_scroll(nullptr));

    // (ux.*) visibility, toggle, flush-before-pos, & reset commands inside scripts.
    static constexpr char src_ux[] =
            "(ux.hide toolbar)\n"
            "(frame)\n";
    expect(ux_script_run_mem("ux_hide", src_ux, sizeof(src_ux) - 1, 0));
    expect(rect_is_nil(ux_elem_rect(ux_view_toolbar, str_lit("panel"))));

    static constexpr char src_ux_show_pos[] =
            "(ux.show toolbar)\n"
            "(mouse (pos toolbar.open))\n";
    expect(ux_script_run_mem("ux_show_pos", src_ux_show_pos, sizeof(src_ux_show_pos) - 1, 0));
    expect(!rect_is_nil(ux_elem_rect(ux_view_toolbar, str_lit("panel"))));
    expect_eq(ev_mouse_pos().x, open_pos.x);
    expect_eq(ev_mouse_pos().y, open_pos.y);

    static constexpr char src_ux_toggle[] = "(ux.toggle toolbar)\n(frame)\n";
    expect(ux_script_run_mem("ux_toggle_off", src_ux_toggle, sizeof(src_ux_toggle) - 1, 0));
    expect(rect_is_nil(ux_elem_rect(ux_view_toolbar, str_lit("panel"))));
    expect(ux_script_run_mem("ux_toggle_on", src_ux_toggle, sizeof(src_ux_toggle) - 1, 0));
    expect(!rect_is_nil(ux_elem_rect(ux_view_toolbar, str_lit("panel"))));

    static constexpr char src_ux_reset[] =
            "(ux.hide toolbar)\n"
            "(ux.reset)\n"
            "(frame)\n";
    expect(ux_script_run_mem("ux_reset", src_ux_reset, sizeof(src_ux_reset) - 1, 0));
    expect(!rect_is_nil(ux_elem_rect(ux_view_toolbar, str_lit("panel"))));

    // Pending input events must flush before imperative (ux.*) commands so a
    // prior release on toolbar.light cannot retroactively undo (ux.show light).
    static constexpr char src_ux_event_order[] =
            "(mouse (pos toolbar.light))\n"
            "(button up left)\n"
            "(ux.show light)\n"
            "(mouse (pos light.sun))\n"
            "(ux.reset)\n"
            "(frame)\n";
    expect(ux_script_run_mem("ux_event_order",
            src_ux_event_order, sizeof(src_ux_event_order) - 1, 0));
    expect_eq(ux_slot(ux_slot_back), ux_view_nil);

    // Empty text, valid & invalid UTF-8 text, and space/symbol keys.
    static constexpr char src_text_key[] =
            "(frame)\n"
            "(text \"\")\n"
            "(text \"caf\xc3\xa9 \xf0\x9f\x90\x89\xff\xfe\")\n"
            "(key down \" \")\n"
            "(key down a)\n";
    expect(ux_script_run_mem("text_key", src_text_key, sizeof(src_text_key) - 1, 0));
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
    expect(ux_script_run_mem("extreme_drag", src_extreme_drag, sizeof(src_extreme_drag) - 1, 0));
    expect_eq(ev_mouse_pos().x, INT64_MAX);
    expect_eq(ev_mouse_pos().y, 0);

    ux_test_end();
}

static void t_script_file_and_stdin(void)
{
    ux_test_begin();

    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_ux_script_XXXXXX");
    require(dir.ok);

    char empty_path[PATH_MAX] = {0};
    test_join_path(empty_path, sizeof(empty_path), dir.path, "empty.cfg");
    test_write_file(test_loc_here(), empty_path, "", 0);
    expect(ux_script_run_file(empty_path, 0));

    char script_path[PATH_MAX] = {0};
    test_join_path(script_path, sizeof(script_path), dir.path, "move.cfg");
    static constexpr char file_src[] = "(mouse (77 88)) (frame)";
    test_write_file(test_loc_here(), script_path, file_src, sizeof(file_src) - 1);
    expect(ux_script_run_file(script_path, 0));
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
    expect(ux_script_run_file("-", 0));
    expect_eq(ev_mouse_pos().x, 11);
    expect_eq(ev_mouse_pos().y, 22);

    require(expect_ge(dup2(saved_stdin, STDIN_FILENO), 0));
    close(saved_stdin);

    // Missing file, empty path, directory, and > 1 MiB scripts (disk & stdin) fail cleanly.
    test_stderr_clear();
    char missing_path[PATH_MAX] = {0};
    test_join_path(missing_path, sizeof(missing_path), dir.path, "missing.cfg");
    expect(!ux_script_run_file(missing_path, 0));
    expect(!ux_script_run_file(dir.path, 0));
    expect(!ux_script_run_file(nullptr, 0));
    expect(!ux_script_run_file("", 0));

    char big_path[PATH_MAX] = {0};
    test_join_path(big_path, sizeof(big_path), dir.path, "big.cfg");
    constexpr size_t over_max = (1U << 20) + 1;
    char *big_buf = mem_alloc(over_max);
    require_not_null(big_buf);
    memset(big_buf, ' ', over_max);
    test_write_file(test_loc_here(), big_path, big_buf, over_max);
    mem_free(big_buf);

    test_stderr_clear();
    expect(!ux_script_run_file(big_path, 0));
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
    expect(!ux_script_run_file("-", 0));
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
    expect_not_null(strstr(err_buf, "exceeds"));
    require(expect_ge(dup2(saved_stdin2, STDIN_FILENO), 0));
    close(saved_stdin2);

    ux_test_end();
}

static void t_script_errors(void)
{
    ux_test_begin();

    script_check_fail(test_loc_here(), "unknown_cmd", "(bogus)", "unknown script command");
    script_check_fail(test_loc_here(), "extra_frame", "(frame 1 2)", "unexpected token");
    script_check_fail(test_loc_here(), "extra_ux_reset", "(ux.reset extra)", "unexpected token");
    script_check_fail(
            test_loc_here(), "extra_scroll", "(scroll (1.0 2.0) extra)", "unexpected token");
    script_check_fail(test_loc_here(), "extra_pos", "(mouse (1 2 3))", "unexpected token");
    script_check_fail(test_loc_here(), "bad_frame_0", "(frame 0)", "out of range");
    script_check_fail(test_loc_here(), "bad_frame_big", "(frame 10001)", "out of range");
    script_check_fail(
            test_loc_here(), "bad_drag_0", "(drag left (0 0) (10 10) 0)", "out of range");
    script_check_fail(
            test_loc_here(), "bad_drag_big", "(drag left (0 0) (10 10) 1001)", "out of range");
    script_check_fail(test_loc_here(), "bad_view", "(ux.show nope)", "unknown ux view");
    script_check_fail(test_loc_here(), "unreg_view", "(ux.show editor)", "not registered");
    script_check_fail(
            test_loc_here(), "bad_slot_for_view", "(ux.show toolbar back)",
            "does not support slot");
    script_check_fail(
            test_loc_here(), "bad_pos_kw", "(mouse (bad toolbar.open))", "expected 'pos'");
    script_check_fail(
            test_loc_here(), "bad_pos_trailing_dot", "(mouse (pos toolbar.))",
            "empty ux element");
    script_check_fail(
            test_loc_here(), "bad_pos_elem", "(mouse (pos toolbar.nope))",
            "unknown or hidden");
    script_check_fail(
            test_loc_here(), "pos_overflow",
            "(mouse (pos toolbar.open (9223372036854775807 0)))", "position offset overflow");
    script_check_fail(
            test_loc_here(), "hidden_pos",
            "(ux.hide toolbar) (mouse (pos toolbar.open))", "unknown or hidden");
    script_check_fail(test_loc_here(), "trunc_frame", "(frame 1", "unexpected token");
    script_check_fail(test_loc_here(), "trunc_frame_eof", "(frame", "unexpected eof");
    script_check_fail(test_loc_here(), "stray_close", ")", "unexpected ')'");
    script_check_fail(test_loc_here(), "malformed_top", "#bad", "invalid character");
    script_check_fail(
            test_loc_here(), "trunc_pos", "(mouse (pos toolbar.open", "unexpected token");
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
            test_loc_here(), "load_unimpl", "(load \"map.locus\")", "not implemented yet");

    // Stops on first error without executing subsequent commands.
    test_stderr_clear();
    expect(!ux_script_run_mem("stop_first", "(bogus) (mouse (99 99))", 23, 0));
    expect_ne(ev_mouse_pos().x, 99);

    ux_test_end();
}


// -----------------------------------------------------------------------------
// headless EGL screenshot test
// -----------------------------------------------------------------------------

static void t_script_headless_shots(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_ux_shot_XXXXXX");
    require(dir.ok);

    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(320, 200),
        .no_msaa = true,
    })));

    char shot1[PATH_MAX] = {0};
    char shot2[PATH_MAX] = {0};
    char shot3[PATH_MAX] = {0};
    char shot4[PATH_MAX] = {0};
    test_join_path(shot1, sizeof(shot1), dir.path, "01_init.png");
    test_join_path(shot2, sizeof(shot2), dir.path, "02_hover.png");
    test_join_path(shot3, sizeof(shot3), dir.path, "03_hidden.png");
    test_join_path(shot4, sizeof(shot4), dir.path, "04_default_dpi.png");

    // Capture toolbar rect before hiding it.
    engine_step();
    struct rect r_open = ux_elem_rect(ux_view_toolbar, str_lit("open"));
    struct rect r_panel = ux_elem_rect(ux_view_toolbar, str_lit("panel"));
    expect_gt(r_open.w, 0);
    expect_gt(r_panel.w, 0);

    locus_cleanup(strbuf_free) struct strbuf script = {0};
    strbuf_fmt(&script,
            "(ux.reset)\n"
            "(shot \"%s\")\n"
            "(mouse (pos toolbar.open))\n"
            "(shot \"%s\")\n"
            "(ux.hide toolbar)\n"
            "(shot \"%s\" 300)\n",
            shot1, shot2, shot3);

    expect(ux_script_run_mem("headless.cfg", strbuf_cstr(&script), script.len, 0));

    // Omitting dpi inherits default_dpi passed to ux_script_run_mem().
    locus_cleanup(strbuf_free) struct strbuf dpi_script = {0};
    strbuf_fmt(&dpi_script, "(shot \"%s\")\n", shot4);
    expect(ux_script_run_mem("dpi.cfg", strbuf_cstr(&dpi_script), dpi_script.len, 144));

    engine_close();

    locus_cleanup(image_free) struct image img1 = image_load(shot1);
    locus_cleanup(image_free) struct image img2 = image_load(shot2);
    locus_cleanup(image_free) struct image img3 = image_load(shot3);
    locus_cleanup(image_free) struct image img4 = image_load(shot4);

    require(!image_is_nil(img1));
    require(!image_is_nil(img2));
    require(!image_is_nil(img3));
    require(!image_is_nil(img4));

    expect_eq(img1.w, 320U);
    expect_eq(img1.h, 200U);
    expect_eq(img3.dpi_x, 300U);
    expect_eq(img3.dpi_y, 300U);
    expect_eq(img4.dpi_x, 144U);
    expect_eq(img4.dpi_y, 144U);

    // Hover changes pixels inside the 'open' button, while background stays identical.
    expect(script_rects_differ(&img1, &img2, r_open));
    expect(!script_rects_differ(&img1, &img2, make_rect(0, 100, 320, 100)));

    // Hiding the toolbar changes pixels in the toolbar panel and leaves it black.
    expect(script_rects_differ(&img1, &img3, r_panel));
    struct rgba bg = *image_at(&img3, (uint32_t) (r_open.x + 2), (uint32_t) (r_open.y + 2));
    expect_eq(bg.r, 0U);
    expect_eq(bg.g, 0U);
    expect_eq(bg.b, 0U);
    expect_eq(bg.a, 255U);
}

static void t_script_light_headless(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_ux_light_XXXXXX");
    require(dir.ok);

    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(1280, 800),
        .no_msaa = true,
    })));

    char shot1[PATH_MAX] = {0};
    char shot2[PATH_MAX] = {0};
    char shot3[PATH_MAX] = {0};
    char shot4[PATH_MAX] = {0};
    test_join_path(shot1, sizeof(shot1), dir.path, "01_default.png");
    test_join_path(shot2, sizeof(shot2), dir.path, "02_drag.png");
    test_join_path(shot3, sizeof(shot3), dir.path, "03_no_roof.png");
    test_join_path(shot4, sizeof(shot4), dir.path, "04_night_vis.png");

    static constexpr char show_src[] = "(ux.reset)\n(ux.show light)\n(frame)\n";
    expect(ux_script_run_mem("light_show", show_src, sizeof(show_src) - 1, 0));

    struct rect r_canvas = ux_elem_rect(ux_view_light, str_lit("canvas"));
    struct rect r_sun = ux_elem_rect(ux_view_light, str_lit("sun"));
    struct rect r_roof = ux_elem_rect(ux_view_light, str_lit("roof"));
    struct rect r_scale = ux_elem_rect(ux_view_light, str_lit("scale"));
    struct rect r_vis = ux_elem_rect(ux_view_light, str_lit("vis"));
    struct rect r_status = ux_elem_rect(ux_view_light, str_lit("status"));
    expect_gt(r_canvas.w, 0);
    expect_gt(r_sun.w, 0);
    expect_gt(r_roof.w, 0);
    expect_gt(r_scale.w, 0);
    expect_gt(r_vis.w, 0);
    expect_gt(r_status.w, 0);

    locus_cleanup(strbuf_free) struct strbuf script = {0};
    strbuf_fmt(&script,
            "(shot \"%s\")\n"
            "(drag left (pos light.canvas (-180 -20)) (pos light.canvas (100 30)) 3)\n"
            "(shot \"%s\")\n"
            "(click left (pos light.roof))\n"
            "(mouse (pos light.canvas))\n"
            "(shot \"%s\")\n"
            "(click left (pos light.sun))\n"
            "(click left (pos light.vis))\n"
            "(click left (pos light.scale))\n"
            "(mouse (pos light.canvas))\n"
            "(shot \"%s\")\n",
            shot1, shot2, shot3, shot4);

    expect(ux_script_run_mem("light_headless", strbuf_cstr(&script), script.len, 0));
    engine_close();

    locus_cleanup(image_free) struct image img1 = image_load(shot1);
    locus_cleanup(image_free) struct image img2 = image_load(shot2);
    locus_cleanup(image_free) struct image img3 = image_load(shot3);
    locus_cleanup(image_free) struct image img4 = image_load(shot4);

    require(!image_is_nil(img1));
    require(!image_is_nil(img2));
    require(!image_is_nil(img3));
    require(!image_is_nil(img4));

    expect_eq(img1.w, 1280U);
    expect_eq(img1.h, 800U);

    // Dragging the torch updates both the rendered lit canvas and torch status text.
    expect(script_rects_differ(&img1, &img2, r_canvas));
    expect(script_rects_differ(&img1, &img2, r_status));

    // Toggling roof off lets outdoor ambient/sun into the tavern interior and updates the roof button.
    uint32_t tx = (uint32_t) (r_canvas.x + (r_canvas.w * 78) / 100);
    uint32_t ty = (uint32_t) (r_canvas.y + (r_canvas.h * 22) / 100);
    struct rgba roof_on_px = *image_at(&img2, tx, ty);
    struct rgba roof_off_px = *image_at(&img3, tx, ty);
    expect_gt((int) roof_off_px.b, (int) roof_on_px.b + 10);

    uint32_t gx = (uint32_t) (r_canvas.x + (r_canvas.w * 50) / 100);
    uint32_t gy = (uint32_t) (r_canvas.y + (r_canvas.h * 34) / 100);
    struct rgba glass_on = *image_at(&img2, gx, gy);
    struct rgba glass_off = *image_at(&img3, gx, gy);
    expect_gt((int) glass_off.g, (int) glass_on.g + 20);
    expect(script_rects_differ(&img2, &img3, r_roof));

    // Toggling sun off darkens outdoor lawn, vis on draws overlay, and scale button updates.
    struct rgba lawn_sun = *image_at(
            &img3, (uint32_t) (r_canvas.x + 24), (uint32_t) (r_canvas.y + 24));
    struct rgba lawn_night = *image_at(
            &img4, (uint32_t) (r_canvas.x + 24), (uint32_t) (r_canvas.y + 24));
    expect_gt((int) lawn_sun.g, (int) lawn_night.g + 40);
    expect(script_rects_differ(&img3, &img4, r_canvas));
    expect(script_rects_differ(&img3, &img4, r_sun));
    expect(script_rects_differ(&img3, &img4, r_vis));
    expect(script_rects_differ(&img3, &img4, r_scale));
}

static bool script_save_shot(const char *path)
{
    locus_cleanup(strbuf_free) struct strbuf cmd = {0};
    strbuf_fmt(&cmd, "(shot \"%s\")\n", path);
    return ux_script_run_mem("shot", strbuf_cstr(&cmd), cmd.len, 0);
}

static void t_script_showcase_headless(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_ux_showcase_XXXXXX");
    require(dir.ok);

    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(1280, 800),
        .no_msaa = true,
    })));

    char shot_insp[PATH_MAX] = {0};
    char shot_tip[PATH_MAX] = {0};
    char shot_ctrl[PATH_MAX] = {0};
    char shot_lists[PATH_MAX] = {0};
    char shot_split[PATH_MAX] = {0};
    char shot_dd[PATH_MAX] = {0};
    char shot_color[PATH_MAX] = {0};
    char shot_menu[PATH_MAX] = {0};
    char shot_dialogs[PATH_MAX] = {0};
    char shot_modal[PATH_MAX] = {0};
    char shot_fd[PATH_MAX] = {0};
    char shot_fd_menu[PATH_MAX] = {0};
    test_join_path(shot_insp, sizeof(shot_insp), dir.path, "01_inspector.png");
    test_join_path(shot_tip, sizeof(shot_tip), dir.path, "01b_tooltip.png");
    test_join_path(shot_ctrl, sizeof(shot_ctrl), dir.path, "01c_controls.png");
    test_join_path(shot_lists, sizeof(shot_lists), dir.path, "02_lists.png");
    test_join_path(shot_split, sizeof(shot_split), dir.path, "02b_split.png");
    test_join_path(shot_dd, sizeof(shot_dd), dir.path, "03_dropdown.png");
    test_join_path(shot_color, sizeof(shot_color), dir.path, "04_color.png");
    test_join_path(shot_menu, sizeof(shot_menu), dir.path, "05_menu.png");
    test_join_path(shot_dialogs, sizeof(shot_dialogs), dir.path, "06_dialogs.png");
    test_join_path(shot_modal, sizeof(shot_modal), dir.path, "07_modal.png");
    test_join_path(shot_fd, sizeof(shot_fd), dir.path, "08_file_dialog.png");
    test_join_path(shot_fd_menu, sizeof(shot_fd_menu), dir.path, "09_file_dialog_menu.png");

    static constexpr char init_src[] = "(ux.reset)\n(ux.show showcase left)\n(frame)\n";
    expect(ux_script_run_mem("sc_init", init_src, sizeof(init_src) - 1, 0));
    expect(script_save_shot(shot_insp));

    struct rect r_panel = ux_elem_rect(ux_view_showcase, str_lit("panel"));
    struct rect r_toolbar = ux_elem_rect(ux_view_toolbar, str_lit("panel"));
    struct rect r_shadows = ux_elem_rect(ux_view_showcase, str_lit("shadows"));
    struct rect r_progress = ux_elem_rect(ux_view_showcase, str_lit("progress"));
    struct rect r_radius = ux_elem_rect(ux_view_showcase, str_lit("radius"));
    expect_gt(r_panel.w, 0);
    expect_gt(r_toolbar.w, 0);
    expect_gt(r_shadows.w, 0);
    expect_gt(r_progress.w, 0);
    expect_gt(r_radius.w, 0);

    // 0a. Hovering Apply renders its tooltip.
    static constexpr char hover_tip[] = "(mouse (pos showcase.apply))\n(frame)\n";
    expect(ux_script_run_mem("sc_tip", hover_tip, sizeof(hover_tip) - 1, 0));
    expect(script_save_shot(shot_tip));

    // 0b. Toggling checkbox, progress busy mode, and scrubbing slider update their rects.
    static constexpr char tweak_ctrls[] =
            "(click left (pos showcase.shadows))\n"
            "(click left (pos showcase.busy))\n"
            "(drag left (pos showcase.radius) (pos showcase.radius (48 0)) 3)\n"
            "(mouse (0 0))\n"
            "(frame)\n";
    expect(ux_script_run_mem("sc_ctrl", tweak_ctrls, sizeof(tweak_ctrls) - 1, 0));
    expect(script_save_shot(shot_ctrl));

    // 1. Tab switch to Lists changes pixels inside showcase panel; splitter drag resizes panes.
    static constexpr char to_lists[] = "(click left (pos showcase.tab_lists))\n";
    expect(ux_script_run_mem("sc_lists", to_lists, sizeof(to_lists) - 1, 0));
    expect(script_save_shot(shot_lists));

    static constexpr char drag_split[] =
            "(drag left (pos showcase.split) (pos showcase.split (0 48)) 3)\n"
            "(mouse (0 0))\n"
            "(frame)\n";
    expect(ux_script_run_mem("sc_split", drag_split, sizeof(drag_split) - 1, 0));
    expect(script_save_shot(shot_split));

    // 2. Back to Inspector and open falloff dropdown menu.
    static constexpr char open_dd[] =
            "(click left (pos showcase.tab_inspector))\n"
            "(click left (pos showcase.falloff))\n";
    expect(ux_script_run_mem("sc_dd", open_dd, sizeof(open_dd) - 1, 0));
    struct rect r_dd = ux_elem_rect(ux_view_showcase, str_lit("menu"));
    expect_gt(r_dd.w, 0);
    expect_gt(r_dd.h, 0);
    expect(script_save_shot(shot_dd));

    // 3. Dismiss dropdown, open color popover.
    static constexpr char open_cp[] =
            "(press escape)\n"
            "(click left (pos showcase.color_swatch))\n";
    expect(ux_script_run_mem("sc_cp", open_cp, sizeof(open_cp) - 1, 0));
    struct rect r_cp = ux_elem_rect(ux_view_showcase, str_lit("color_popover"));
    expect_gt(r_cp.w, 0);
    expect_gt(r_cp.h, 0);
    expect(script_save_shot(shot_color));

    // 4. Dismiss color popover, open context menu via menu_btn.
    static constexpr char open_menu[] =
            "(press escape)\n"
            "(click left (pos showcase.menu_btn))\n";
    expect(ux_script_run_mem("sc_menu", open_menu, sizeof(open_menu) - 1, 0));
    struct rect r_menu = ux_elem_rect(ux_view_showcase, str_lit("menu"));
    expect_gt(r_menu.w, 0);
    expect_gt(r_menu.h, 0);
    expect(script_save_shot(shot_menu));

    // 5. Dismiss menu, switch to Dialogs tab, open Confirm modal.
    static constexpr char to_dialogs[] =
            "(press escape)\n"
            "(click left (pos showcase.tab_dialogs))\n";
    expect(ux_script_run_mem("sc_dialogs", to_dialogs, sizeof(to_dialogs) - 1, 0));
    expect(script_save_shot(shot_dialogs));

    static constexpr char open_modal[] = "(click left (pos showcase.open_confirm))\n";
    expect(ux_script_run_mem("sc_modal", open_modal, sizeof(open_modal) - 1, 0));
    struct rect r_modal = ux_elem_rect(ux_view_showcase, str_lit("modal"));
    expect_gt(r_modal.w, 0);
    expect_gt(r_modal.h, 0);
    expect(script_save_shot(shot_modal));

    // 6. Dismiss Confirm modal, open File Dialog and its filter dropdown.
    static constexpr char open_fd[] =
            "(press escape)\n"
            "(click left (pos showcase.open_file))\n";
    expect(ux_script_run_mem("sc_fd", open_fd, sizeof(open_fd) - 1, 0));
    struct rect r_fd = ux_elem_rect(ux_view_showcase, str_lit("file_dialog"));
    expect_gt(r_fd.w, 0);
    expect_gt(r_fd.h, 0);
    expect(script_save_shot(shot_fd));

    static constexpr char open_fd_menu[] =
            "(click left (pos showcase.file_dialog.filter))\n";
    expect(ux_script_run_mem("sc_fd_menu", open_fd_menu, sizeof(open_fd_menu) - 1, 0));
    struct rect r_fd_menu = ux_elem_rect(ux_view_showcase, str_lit("menu"));
    expect_gt(r_fd_menu.w, 0);
    expect_gt(r_fd_menu.h, 0);
    expect(script_save_shot(shot_fd_menu));

    engine_close();

    locus_cleanup(image_free) struct image img_insp = image_load(shot_insp);
    locus_cleanup(image_free) struct image img_tip = image_load(shot_tip);
    locus_cleanup(image_free) struct image img_ctrl = image_load(shot_ctrl);
    locus_cleanup(image_free) struct image img_lists = image_load(shot_lists);
    locus_cleanup(image_free) struct image img_split = image_load(shot_split);
    locus_cleanup(image_free) struct image img_dd = image_load(shot_dd);
    locus_cleanup(image_free) struct image img_color = image_load(shot_color);
    locus_cleanup(image_free) struct image img_menu = image_load(shot_menu);
    locus_cleanup(image_free) struct image img_dialogs = image_load(shot_dialogs);
    locus_cleanup(image_free) struct image img_modal = image_load(shot_modal);
    locus_cleanup(image_free) struct image img_fd = image_load(shot_fd);
    locus_cleanup(image_free) struct image img_fd_menu = image_load(shot_fd_menu);

    require(!image_is_nil(img_insp));
    require(!image_is_nil(img_tip));
    require(!image_is_nil(img_ctrl));
    require(!image_is_nil(img_lists));
    require(!image_is_nil(img_split));
    require(!image_is_nil(img_dd));
    require(!image_is_nil(img_color));
    require(!image_is_nil(img_menu));
    require(!image_is_nil(img_dialogs));
    require(!image_is_nil(img_modal));
    require(!image_is_nil(img_fd));
    require(!image_is_nil(img_fd_menu));

    expect(script_rects_differ(&img_insp, &img_tip, make_rect(0, 0, 1280, 800)));
    expect(script_rects_differ(&img_insp, &img_ctrl, r_shadows));
    expect(script_rects_differ(&img_insp, &img_ctrl, r_progress));
    expect(script_rects_differ(&img_insp, &img_ctrl, r_radius));
    expect(script_rects_differ(&img_insp, &img_lists, r_panel));
    expect(script_rects_differ(&img_lists, &img_split, r_panel));
    expect(script_rects_differ(&img_insp, &img_dd, r_dd));
    expect(script_rects_differ(&img_insp, &img_color, r_cp));
    expect(script_rects_differ(&img_insp, &img_menu, r_menu));
    expect(script_rects_differ(&img_dialogs, &img_modal, r_modal));
    expect(script_rects_differ(&img_dialogs, &img_fd, r_fd));
    expect(script_rects_differ(&img_fd, &img_fd_menu, r_fd_menu));

    // Confirm modal backdrop dims background regions outside r_modal (e.g. top-left toolbar).
    struct rgba before_px = *image_at(&img_dialogs, 12, 12);
    struct rgba dimmed_px = *image_at(&img_modal, 12, 12);
    expect(before_px.r > 0 || before_px.g > 0 || before_px.b > 0);
    expect_lt(dimmed_px.r, before_px.r);
    expect_lt(dimmed_px.g, before_px.g);
    expect_lt(dimmed_px.b, before_px.b);
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

static void script_fuzz_check_ux(struct test_loc loc)
{
    test_scope_push(loc, "post_script_ux");

    expect_eq(ux_slot(ux_slot_right), ux_view_nil);
    enum ux_view left = ux_slot(ux_slot_left);
    enum ux_view back = ux_slot(ux_slot_back);
    expect(left == ux_view_nil || left == ux_view_showcase);
    expect(back == ux_view_nil || back == ux_view_light);

    static constexpr enum ux_view views[] = {
        ux_view_toolbar, ux_view_showcase, ux_view_light,
    };
    ui_id_arr ids = {0};
    for (size_t vi = 0; vi < array_len(views); ++vi) {
        arr_clear(&ids);
        ux_elem_list(views[vi], &ids);
        for (size_t i = 0; i < ids.len; ++i) {
            struct str id = make_str_cstr(ids.v[i]);
            struct rect r = ux_elem_rect(views[vi], id);
            expect_gt(r.w, 0);
            expect_gt(r.h, 0);
            struct pos p = {0};
            expect(ux_elem_pos(views[vi], id, &p));
            expect_eq(p.x, r.x + r.w / 2);
            expect_eq(p.y, r.y + r.h / 2);
        }
    }
    arr_free(&ids);

    expect(rect_is_nil(ux_elem_rect(ux_view_nil, str_lit("panel"))));
    expect(rect_is_nil(ux_elem_rect(ux_view_len, str_lit("panel"))));

    if (ui_overlay_has_modal()) expect(ui_overlay_active());

    const struct ui_panel *fp = ui_focus_panel();
    if (fp) {
        expect(ui_widget_valid(&fp->w));
        expect(fp->visible);
    }

    const struct ui_widget *fe = ui_focus_element();
    if (fe) {
        expect(ui_widget_valid(fe));
        expect(ui_widget_active(fe));
        if (fe->panel) expect(fe->panel->visible);
    }

    const struct ui_widget *cap = ui_capture_widget();
    expect_eq(ui_capture_any(), (bool) (cap != nullptr));
    if (cap) {
        expect(ui_widget_valid(cap));
        expect(ui_widget_active(cap));
        if (cap->panel) {
            expect(cap->panel->visible);
            expect(!ui_overlay_blocks_panel(cap->panel));
        }
    }

    test_scope_pop();
}

static void script_fuzz_check_reset(struct test_loc loc)
{
    test_scope_push(loc, "post_reset");
    expect(!ui_overlay_active());
    expect(!ui_overlay_has_modal());
    expect(!ui_capture_any());
    expect(!ui_tooltip_active());
    expect_eq(ux_slot(ux_slot_left), ux_view_nil);
    expect_eq(ux_slot(ux_slot_right), ux_view_nil);
    expect_eq(ux_slot(ux_slot_back), ux_view_nil);
    expect(!ev_button_down(ev_button_left));
    expect(!ev_button_down(ev_button_right));
    expect(!ev_button_down(ev_button_middle));
    test_scope_pop();
}

static void script_fuzz_check_stderr(struct test_loc loc, bool ok)
{
    size_t cap = test_stderr_read(nullptr, 0);

    test_scope_push(loc, "stderr ok=%d", ok);
    if (!ok) {
        expect_gt(cap, 0U);
        test_scope_pop();
        return;
    }

    if (cap) {
        char *err_buf = mem_array_alloc_t(char, cap + 1);
        size_t err_len = test_stderr_read(err_buf, cap + 1);
        if (err_len > cap) {
            free(err_buf);
            cap = err_len;
            err_buf = mem_array_alloc_t(char, cap + 1);
            err_len = test_stderr_read(err_buf, cap + 1);
        }

        struct str it = make_str(err_buf, locus_min(err_len, cap));
        struct str line = {0};
        while (str_next_line(&it, &line)) {
            expect_f((str_contains(line, str_lit("[gl:")) &&
                            str_contains(line, str_lit(":info]"))) ||
                            str_starts_with(line, str_lit("<inf> ")),
                    "unexpected stderr on ok script: %.*s", (int) line.len, line.str);
        }
        free(err_buf);
    }
    test_scope_pop();
}

static void script_fuzz_one(const uint8_t *data, size_t len, uint32_t default_dpi)
{
    ux_reset();
    ev_inject_reset();
    test_stderr_clear();

    char *buf = mem_alloc(len ? len : 1);
    require_not_null(buf);
    if (len && data) memcpy(buf, data, len);

    bool ok = ux_script_run_mem("fuzz.cfg", buf, len, default_dpi);
    mem_free(buf);

    script_fuzz_check_stderr(test_loc_here(), ok);

    engine_step();
    script_fuzz_check_ux(test_loc_here());

    ux_reset();
    ev_inject_reset();
    script_fuzz_check_reset(test_loc_here());
}

static void t_script_fuzz(void)
{
    ux_test_begin();

    static const char *const corpus[] = {
        "(mouse (10 20))",
        "(mouse (pos toolbar.open (1 -1)))",
        "(mouse (pos toolbar))",
        "(mouse.leave (5 5))",
        "(button down left alt)",
        "(key down escape ctrl)",
        "(text \"abc\\n\")",
        "(scroll (0.5 -1.5))",
        "(ux.hide toolbar) (ux.show toolbar)",
        "(ux.toggle showcase) (ux.toggle light) (frame)",
        "(ux.show showcase left) (ux.show light back) (ux.reset) (frame)",
        "(ux.show showcase left) (click left (pos showcase.apply)) (press tab) (frame)",
        "(ux.show showcase left) (click left (pos showcase.tab_lists)) (mouse (pos showcase.list)) (scroll (0 -2))",
        "(ux.show showcase left) (click left (pos showcase.falloff)) (press escape)",
        "(ux.show showcase left) (click left (pos showcase.tab_dialogs)) (click left (pos showcase.open_confirm)) (press escape)",
        "(ux.show light back) (click left (pos light.sun)) (drag left (pos light.canvas (-20 -10)) (pos light.canvas (20 10)) 2)",
        "; comment line\n(click left (pos \"toolbar.showcase\")) ; inline comment\n(mouse (pos \"showcase.name\" (2 -1)))",
        "(shot \"out.png\" 150)",
        "(click left (pos toolbar.save))",
        "(press space shift)",
        "(drag left (0 0) (20 20) 2)",
        "(frame 2)",
    };

    static constexpr uint32_t dpi_opts[] = { 0, 96, 150, 300 };

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(256);
    while (test_fuzz_next(&fz)) {
        // Periodically reset font atlas state across persistent AFL iterations.
        if (fz.iter > 0 && (fz.iter % 64) == 0) {
            ux_test_end();
            ux_test_begin();
        }

        const uint8_t *in = nullptr;
        size_t len = 0;
        if (test_fuzz_input(&fz, &in, &len)) {
            script_fuzz_one(in, len, 0);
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
        script_fuzz_one(buf, len, default_dpi);
    }

    ux_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case script_tests[] = {
    test_case(script_primitives_and_pos),
    test_case(script_file_and_stdin),
    test_case(script_errors),
    test_case(script_headless_shots),
    test_case(script_light_headless),
    test_case(script_showcase_headless),
    test_fuzz_case(script_fuzz),
};
