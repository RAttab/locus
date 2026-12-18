/* cmd_cfg_test.c
   Rémi Attab (remi.attab@gmail.com), 11 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static bool cmd_cfg_read_file_str(const char *path, struct strbuf *out)
{
    strbuf_clear(out);
    struct mfile mf = {0};
    if (!mfile_open_opt(make_str_cstr(path), true, &mf)) return false;
    if (mf.len) strbuf_append(out, mfile_str(mf));
    mfile_close(&mf);
    return true;
}

static void cmd_cfg_check_roundtrip_key(
        struct test_loc loc, ui_cmd_t cmd, uint16_t key, enum ev_mods mods)
{
    struct ui_shortcut sc = ui_shortcut_norm(make_ui_shortcut(key, mods));
    test_scope_push(loc, "key=%u mods=%u", sc.key, sc.mods);

    ui_cmd_reset_all_bindings();
    expect(ui_cmd_bind(cmd, sc));

    locus_cleanup(strbuf_free) struct strbuf saved = {0};
    expect(chrome_cmd_config_save_mem(&saved));
    expect_gt(saved.len, 0U);

    ui_cmd_reset_all_bindings();
    expect(chrome_cmd_config_load_mem("rt", saved.str, saved.len));
    expect(ui_shortcut_eq(ui_cmd_shortcut(cmd), sc));

    locus_cleanup(strbuf_free) struct strbuf saved2 = {0};
    expect(chrome_cmd_config_save_mem(&saved2));
    expect_eq(saved2.len, saved.len);
    expect_mem_eq(saved2.str, saved.str, saved.len);

    test_scope_pop();
}


// -----------------------------------------------------------------------------
// persistence tests
// -----------------------------------------------------------------------------

static void t_cmd_cfg_roundtrip_keys(void)
{
    chrome_test_begin();

    // Verify all printable ASCII (32..126) and special keys round-trip across modifiers.
    for (uint16_t k = 32; k <= 126; ++k) {
        enum ev_mods mods = (k == 'l' || k == 'L') ? ev_mods_ctrl : ev_mods_nil;
        cmd_cfg_check_roundtrip_key(test_loc_here(), chrome_cmd_view_light, k, mods);
    }

    static const uint16_t specials[] = {
        ev_key_space, ev_key_escape, ev_key_return, ev_key_tab,
        ev_key_backspace, ev_key_insert, ev_key_delete,
        ev_key_right, ev_key_left, ev_key_down, ev_key_up,
        ev_key_page_up, ev_key_page_down, ev_key_home, ev_key_end,
        ev_key_f1, ev_key_f2, ev_key_f3, ev_key_f4, ev_key_f5, ev_key_f6,
        ev_key_f7, ev_key_f8, ev_key_f9, ev_key_f10, ev_key_f11, ev_key_f12,
    };
    static const enum ev_mods mod_combos[] = {
        ev_mods_nil,
        ev_mods_ctrl,
        ev_mods_alt,
        ev_mods_shift,
        ev_mods_ctrl | ev_mods_alt,
        ev_mods_ctrl | ev_mods_shift,
        ev_mods_alt | ev_mods_shift,
        ev_mods_ctrl | ev_mods_alt | ev_mods_shift,
    };

    for (size_t si = 0; si < array_len(specials); ++si) {
        enum ev_mods mods = mod_combos[si % array_len(mod_combos)];
        cmd_cfg_check_roundtrip_key(test_loc_here(), chrome_cmd_view_light, specials[si], mods);
    }

    // Symbol and string forms + Shift+/ -> '?' canonicalization + unbind + delta-only.
    static constexpr char mixed_cfg[] =
        "(keybindings\n"
        "  (bind \"view.light\" shift \"/\")\n"
        "  (bind showcase.dup ctrl shift d)\n"
        "  (bind showcase.snap page_up)\n"
        "  (bind showcase.fwd page_down)\n"
        "  (unbind \"view.assets\"))\n";
    ui_cmd_reset_all_bindings();
    expect(chrome_cmd_config_load_mem("mixed", mixed_cfg, sizeof(mixed_cfg) - 1));
    expect(ui_shortcut_eq(ui_cmd_shortcut(chrome_cmd_view_light), make_ui_shortcut('?', ev_mods_nil)));
    expect(ui_shortcut_eq(ui_cmd_shortcut(chrome_cmd_showcase_dup),
            make_ui_shortcut('d', ev_mods_ctrl | ev_mods_shift)));
    expect(ui_shortcut_eq(ui_cmd_shortcut(chrome_cmd_showcase_snap),
            make_ui_shortcut(ev_key_page_up, ev_mods_nil)));
    expect(ui_shortcut_eq(ui_cmd_shortcut(chrome_cmd_showcase_fwd),
            make_ui_shortcut(ev_key_page_down, ev_mods_nil)));
    expect(ui_shortcut_is_nil(ui_cmd_shortcut(chrome_cmd_view_assets)));

    locus_cleanup(strbuf_free) struct strbuf saved = {0};
    expect(chrome_cmd_config_save_mem(&saved));
    expect_not_null(strstr(strbuf_cstr(&saved), "(bind \"view.light\" \"?\")"));
    expect_not_null(strstr(strbuf_cstr(&saved), "(bind \"showcase.dup\" ctrl shift d)"));
    expect_not_null(strstr(strbuf_cstr(&saved), "(bind \"showcase.snap\" page_up)"));
    expect_not_null(strstr(strbuf_cstr(&saved), "(bind \"showcase.fwd\" page_down)"));
    expect_not_null(strstr(strbuf_cstr(&saved), "(unbind \"view.assets\")"));
    expect_null(strstr(strbuf_cstr(&saved), "file.save"));
    expect_null(strstr(strbuf_cstr(&saved), "light.sun"));

    // Resetting all bindings back to defaults yields empty delta-only output.
    ui_cmd_reset_all_bindings();
    expect(chrome_cmd_config_save_mem(&saved));
    expect_eq(saved.len, 0U);

    chrome_test_end();
}

static void t_cmd_cfg_fixed_hint_and_conflicts(void)
{
    chrome_test_begin();

    static constexpr char src[] =
        "(keybindings\n"
        "  (bind \"file.save\" ctrl \"k\")\n"
        "  (unbind \"file.new\")\n"
        "  (bind \"light.move_torch\" \"m\")\n"
        "  (unbind \"light.move_torch\")\n"
        "  (bind \"view.light\" \"?\")\n"
        "  (bind \"showcase.snap\" ctrl \"d\"))\n";

    test_stderr_clear();
    expect(chrome_cmd_config_load_mem("fixed_hint", src, sizeof(src) - 1));

    char err[1024] = {0};
    expect_gt(test_stderr_read(err, sizeof(err)), 0U);
    expect_not_null(strstr(err, "<wrn> cannot bind fixed or hint command 'file.save'"));
    expect_not_null(strstr(err, "<wrn> cannot unbind fixed or hint command 'file.new'"));
    expect_not_null(strstr(err, "<wrn> cannot bind fixed or hint command 'light.move_torch'"));
    expect_not_null(strstr(err, "<wrn> cannot unbind fixed or hint command 'light.move_torch'"));
    expect_not_null(strstr(err, "<wrn> shortcut conflict"));

    expect(ui_shortcut_eq(ui_cmd_shortcut(chrome_cmd_file_save), make_ui_shortcut('s', ev_mods_ctrl)));
    expect(ui_shortcut_eq(ui_cmd_shortcut(chrome_cmd_file_new), make_ui_shortcut('n', ev_mods_ctrl)));
    expect(ui_shortcut_is_nil(ui_cmd_shortcut(chrome_cmd_light_move_torch)));
    expect(ui_shortcut_eq(ui_cmd_shortcut(chrome_cmd_view_light), make_ui_shortcut('?', ev_mods_nil)));
    expect(ui_shortcut_eq(ui_cmd_shortcut(chrome_cmd_showcase_snap),
            make_ui_shortcut('d', ev_mods_ctrl)));

    chrome_test_end();
}

static void t_cmd_cfg_pending_unknowns(void)
{
    chrome_test_begin();

    static constexpr char src[] =
        "(keybindings\n"
        "  (bind \"future.tool\" ctrl \"t\")\n"
        "  (unbind \"future.toggle\")\n"
        "  (bind \"future.fixed\" \"x\")\n"
        "  (bind \"view.light\" \"k\"))\n";
    expect(chrome_cmd_config_load_mem("pending", src, sizeof(src) - 1));

    // Unresolved entries are retained across save -> reset -> load.
    locus_cleanup(strbuf_free) struct strbuf saved = {0};
    expect(chrome_cmd_config_save_mem(&saved));
    expect_not_null(strstr(strbuf_cstr(&saved), "(bind \"future.tool\" ctrl t)"));
    expect_not_null(strstr(strbuf_cstr(&saved), "(unbind \"future.toggle\")"));
    expect_not_null(strstr(strbuf_cstr(&saved), "(bind \"view.light\" k)"));

    // Late registration applies and consumes pending entries.
    ui_cmd_t tool = chrome_cmd(
            .name = str_lit("future.tool"),
            .shortcut = make_ui_shortcut('q', ev_mods_nil));
    ui_cmd_t toggle = chrome_cmd(
            .name = str_lit("future.toggle"),
            .kind = ui_cmd_toggle,
            .shortcut = make_ui_shortcut('w', ev_mods_nil));

    expect(ui_shortcut_eq(ui_cmd_shortcut(tool), make_ui_shortcut('t', ev_mods_ctrl)));
    expect(ui_cmd_info(tool)->custom);
    expect(ui_shortcut_is_nil(ui_cmd_shortcut(toggle)));
    expect(ui_cmd_info(toggle)->custom);

    // Late fixed command rejects pending override with a warning and removes it.
    test_stderr_clear();
    ui_cmd_t fixed = chrome_cmd(
            .name = str_lit("future.fixed"),
            .flags = ui_cmd_flag_fixed,
            .shortcut = make_ui_shortcut('z', ev_mods_nil));
    char err[512] = {0};
    expect_gt(test_stderr_read(err, sizeof(err)), 0U);
    expect_not_null(strstr(err, "<wrn> cannot bind fixed or hint command 'future.fixed'"));
    expect(ui_shortcut_eq(ui_cmd_shortcut(fixed), make_ui_shortcut('z', ev_mods_nil)));

    expect(chrome_cmd_config_save_mem(&saved));
    expect_null(strstr(strbuf_cstr(&saved), "future.fixed"));

    // Late registration that creates a same-scope conflict logs <wrn>.
    static constexpr char late_conflict[] = "(keybindings (bind \"future.conflict\" ctrl \"s\"))\n";
    expect(chrome_cmd_config_load_mem("late_conflict", late_conflict, sizeof(late_conflict) - 1));
    test_stderr_clear();
    ui_cmd_t conflict_cmd = chrome_cmd(
            .name = str_lit("future.conflict"),
            .shortcut = make_ui_shortcut('q', ev_mods_nil));
    expect_gt(test_stderr_read(err, sizeof(err)), 0U);
    expect_not_null(strstr(err, "<wrn> shortcut conflict (Ctrl+S): 'future.conflict' and 'file.save'"));
    expect(ui_shortcut_eq(ui_cmd_shortcut(conflict_cmd), make_ui_shortcut('s', ev_mods_ctrl)));

    // chrome_cmd_close() clears any unconsumed pending entries.
    static constexpr char orphan[] = "(keybindings (bind \"never.registered\" \"p\"))\n";
    expect(chrome_cmd_config_load_mem("orphan", orphan, sizeof(orphan) - 1));
    chrome_cmd_init();
    expect(chrome_cmd_config_save_mem(&saved));
    expect_eq(saved.len, 0U);

    chrome_test_end();
}

static void t_cmd_cfg_disk_and_span_preserve(void)
{
    chrome_test_begin();

    locus_cleanup(strbuf_free) struct strbuf home_cfg = {0};
    if (getenv("HOME") && getenv("HOME")[0]) {
        expect(chrome_cmd_config_path(&home_cfg));
        expect(str_ends_with(strbuf_str(&home_cfg), str_lit("/.locus/locus.cfg")));
    }

    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_cmd_cfg_XXXXXX");
    require(dir.ok);

    locus_cleanup(strbuf_free) struct strbuf missing = {0};
    path_join(&missing, make_str_cstr(dir.path), str_lit("nested/config"));

    // Missing file returns true with zero stderr output.
    test_stderr_clear();
    expect(chrome_cmd_config_load(strbuf_cstr(&missing)));
    char err[512] = {0};
    expect_eq(test_stderr_read(err, sizeof(err)), 0U);

    // Saving when overrides are empty to a non-existent path succeeds without creating an empty file.
    expect(chrome_cmd_config_save(strbuf_cstr(&missing)));
    expect(!file_exists(strbuf_str(&missing)));

    // Directory and FIFO (non-regular) paths return false with diagnostic stderr.
    test_stderr_clear();
    expect(!chrome_cmd_config_load(dir.path));
    expect_gt(test_stderr_read(err, sizeof(err)), 0U);

    locus_cleanup(strbuf_free) struct strbuf fifo_path = {0};
    path_join(&fifo_path, make_str_cstr(dir.path), str_lit("cfg.fifo"));
    require(expect_eq(mkfifo(strbuf_cstr(&fifo_path), 0640), 0));
    test_stderr_clear();
    expect(!chrome_cmd_config_load(strbuf_cstr(&fifo_path)));
    expect_gt(test_stderr_read(err, sizeof(err)), 0U);

    // Pre-populated file with comments, unrelated forms, and an existing (keybindings ...).
    locus_cleanup(strbuf_free) struct strbuf cfg_path = {0};
    path_join(&cfg_path, make_str_cstr(dir.path), str_lit("config"));

    static constexpr char initial[] =
        "; User preferences\n"
        "(version 1)\n"
        "(window (x 120) (y 80))\n"
        "\n"
        "(keybindings\n"
        "  (bind \"view.light\" \"z\"))\n"
        "\n"
        "; Trailing note\n";
    test_write_file(test_loc_here(), strbuf_cstr(&cfg_path), initial, sizeof(initial) - 1);

    expect(chrome_cmd_config_load(strbuf_cstr(&cfg_path)));
    expect(ui_shortcut_eq(ui_cmd_shortcut(chrome_cmd_view_light), make_ui_shortcut('z', ev_mods_nil)));

    expect(ui_cmd_bind(chrome_cmd_view_light, make_ui_shortcut('l', ev_mods_ctrl | ev_mods_shift)));
    expect(ui_cmd_unbind(chrome_cmd_view_assets));

    expect(chrome_cmd_config_save(strbuf_cstr(&cfg_path)));
    locus_cleanup(strbuf_free) struct strbuf disk1 = {0};
    require(cmd_cfg_read_file_str(strbuf_cstr(&cfg_path), &disk1));

    const char *s1 = strbuf_cstr(&disk1);
    expect_not_null(strstr(s1, "; User preferences\n(version 1)\n(window (x 120) (y 80))\n"));
    expect_not_null(strstr(s1, "(bind \"view.light\" ctrl shift l)"));
    expect_not_null(strstr(s1, "(unbind \"view.assets\")"));
    expect_not_null(strstr(s1, "\n; Trailing note\n"));
    expect_null(strstr(s1, "\"z\""));

    // Second save must be byte-for-byte idempotent.
    expect(chrome_cmd_config_save(strbuf_cstr(&cfg_path)));
    locus_cleanup(strbuf_free) struct strbuf disk2 = {0};
    require(cmd_cfg_read_file_str(strbuf_cstr(&cfg_path), &disk2));
    expect_eq(disk2.len, disk1.len);
    expect_mem_eq(disk2.str, disk1.str, disk1.len);

    // Resetting all bindings drops (keybindings ...) while preserving comments and other forms.
    ui_cmd_reset_all_bindings();
    expect(chrome_cmd_config_save(strbuf_cstr(&cfg_path)));
    locus_cleanup(strbuf_free) struct strbuf disk3 = {0};
    require(cmd_cfg_read_file_str(strbuf_cstr(&cfg_path), &disk3));
    expect_null(strstr(strbuf_cstr(&disk3), "keybindings"));
    expect_str_eq(strbuf_cstr(&disk3),
            "; User preferences\n"
            "(version 1)\n"
            "(window (x 120) (y 80))\n"
            "\n"
            "; Trailing note\n");

    // Re-saving on a file without (keybindings ...) appends it cleanly on demand,
    // and saving to a missing nested subdir creates the parent directory.
    expect(ui_cmd_bind(chrome_cmd_view_light, make_ui_shortcut('k', ev_mods_nil)));
    expect(chrome_cmd_config_save(strbuf_cstr(&cfg_path)));
    expect(chrome_cmd_config_save(strbuf_cstr(&missing)));

    ui_cmd_reset_all_bindings();
    expect(chrome_cmd_config_load(strbuf_cstr(&missing)));
    expect(ui_shortcut_eq(ui_cmd_shortcut(chrome_cmd_view_light), make_ui_shortcut('k', ev_mods_nil)));

    // Consecutive same-line (keybindings ...) blocks collapse cleanly when overrides are cleared.
    ui_cmd_reset_all_bindings();
    static constexpr char sameline_mid[] =
        "(version 1)\n"
        "(keybindings (bind \"view.light\" \"z\"))   (keybindings (bind \"view.showcase\" \"x\"))\n"
        "; Trailing\n";
    test_write_file(test_loc_here(), strbuf_cstr(&cfg_path), sameline_mid, sizeof(sameline_mid) - 1);
    expect(chrome_cmd_config_save(strbuf_cstr(&cfg_path)));
    require(cmd_cfg_read_file_str(strbuf_cstr(&cfg_path), &disk3));
    expect_str_eq(strbuf_cstr(&disk3), "(version 1)\n; Trailing\n");

    static constexpr char sameline_top[] =
        "(keybindings (bind \"view.light\" \"z\")) (keybindings (bind \"view.showcase\" \"x\"))\n";
    test_write_file(test_loc_here(), strbuf_cstr(&cfg_path), sameline_top, sizeof(sameline_top) - 1);
    expect(chrome_cmd_config_save(strbuf_cstr(&cfg_path)));
    require(cmd_cfg_read_file_str(strbuf_cstr(&cfg_path), &disk3));
    expect_eq(disk3.len, 0U);

    chrome_test_end();
}

static void t_cmd_cfg_window_coexistence(void)
{
    chrome_test_begin();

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

    expect(ui_cmd_bind(chrome_cmd_view_light, make_ui_shortcut('k', ev_mods_ctrl)));
    expect(chrome_cmd_config_save(path));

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
    expect(chrome_cmd_config_load(path));
    expect(ui_shortcut_eq(ui_cmd_shortcut(chrome_cmd_view_light),
            make_ui_shortcut('k', ev_mods_ctrl)));

    // Clearing keybindings removes only (keybindings ...), preserving (window ...).
    ui_cmd_reset_all_bindings();
    expect(chrome_cmd_config_save(path));
    expect(engine_window_cfg_load(&wloaded, path_s));
    expect(str_eq(strbuf_str(&wloaded.monitor), str_lit("HDMI-A-1")));
    expect(rect_eq(wloaded.rect, make_rect(200, 150, 1500, 920)));
    expect(wloaded.maximized);

    chrome_test_end();
}

static void t_cmd_cfg_malformed(void)
{
    chrome_test_begin();

    // Syntax / type errors return false and leave existing bindings unchanged.
    expect(ui_cmd_bind(chrome_cmd_view_light, make_ui_shortcut('k', ev_mods_nil)));

    static const char *const bad_syntax[] = {
        "(keybindings (bind \"view.light\" \"m\")",
        "(keybindings (bind \"view.light",
        "keybindings",
        "(keybindings foo)",
        "(keybindings (bind \"view.light\" 123))",
        "(keybindings ))",
        "(other (nested \"ok\")",
    };

    for (size_t i = 0; i < array_len(bad_syntax); ++i) {
        test_scope("syntax_case=%zu", i) {
            test_stderr_clear();
            expect(!chrome_cmd_config_load_mem("bad_syntax", bad_syntax[i], strlen(bad_syntax[i])));
            char err[512] = {0};
            expect_gt(test_stderr_read(err, sizeof(err)), 0U);
            expect(ui_shortcut_eq(ui_cmd_shortcut(chrome_cmd_view_light),
                    make_ui_shortcut('k', ev_mods_nil)));
        }
    }

    // Recoverable entry errors log <wrn>, skip the bad entry, and apply valid siblings.
    static constexpr char bad_entries[] =
        "; leading comment\n"
        "(unknown_top (nested (inner 1)) \"quoted)\")\n"
        "(keybindings\n"
        "  (bind \"view.light\" super \"s\")\n"
        "  (bind \"view.light\" meta \"s\")\n"
        "  (bind \"view.light\" \"not_a_key\")\n"
        "  (bind)\n"
        "  (bind \"view.light\")\n"
        "  (bind \"view.light\" ctrl)\n"
        "  (bind \"view.light\" ctrl ctrl \"m\")\n"
        "  (bind \"view.light\" \"m\" \"extra\")\n"
        "  (unbind)\n"
        "  (unbind \"view.light\" \"extra\")\n"
        "  (bogus \"x\")\n"
        "  (bind \"view.light\" \"m\"))\n";

    test_stderr_clear();
    expect(chrome_cmd_config_load_mem("bad_entries", bad_entries, sizeof(bad_entries) - 1));
    char wrn[2048] = {0};
    expect_gt(test_stderr_read(wrn, sizeof(wrn)), 0U);
    expect_not_null(strstr(wrn, "unsupported modifier 'super'"));
    expect_not_null(strstr(wrn, "unsupported modifier 'meta'"));
    expect_not_null(strstr(wrn, "invalid key 'not_a_key'"));
    expect_not_null(strstr(wrn, "empty (bind)"));
    expect_not_null(strstr(wrn, "missing key"));
    expect_not_null(strstr(wrn, "duplicate modifier"));
    expect_not_null(strstr(wrn, "extra token"));
    expect_not_null(strstr(wrn, "empty (unbind)"));
    expect_not_null(strstr(wrn, "unexpected arguments in (unbind"));
    expect_not_null(strstr(wrn, "unknown keybindings entry"));
    expect(ui_shortcut_eq(ui_cmd_shortcut(chrome_cmd_view_light), make_ui_shortcut('m', ev_mods_nil)));

    // Over-long (>= 1024 B) and embedded-NUL command names in bind/unbind log <wrn>, skip,
    // do not pollute pending overrides, and leave valid sibling entries intact.
    locus_cleanup(strbuf_free) struct strbuf long_and_nul = {0};
    strbuf_append(&long_and_nul, str_lit("(keybindings\n  (bind \""));
    strbuf_append_n(&long_and_nul, 'a', 1100);
    strbuf_append(&long_and_nul, str_lit("\" \"k\")\n  (unbind \""));
    strbuf_append_n(&long_and_nul, 'b', 1100);
    strbuf_append(&long_and_nul, str_lit("\")\n  (bind \""));
    strbuf_append(&long_and_nul, make_str("bad\0cmd", 7));
    strbuf_append(&long_and_nul, str_lit("\" \"k\")\n  (unbind \""));
    strbuf_append(&long_and_nul, make_str("bad\0ub", 6));
    strbuf_append(&long_and_nul, str_lit("\")\n  (bind \"view.light\" \"j\"))\n"));

    test_stderr_clear();
    expect(chrome_cmd_config_load_mem("long_and_nul", long_and_nul.str, long_and_nul.len));
    expect_gt(test_stderr_read(wrn, sizeof(wrn)), 0U);
    expect_not_null(strstr(wrn, "invalid command name in (bind)"));
    expect_not_null(strstr(wrn, "invalid command name in (unbind)"));
    expect(ui_shortcut_eq(ui_cmd_shortcut(chrome_cmd_view_light), make_ui_shortcut('j', ev_mods_nil)));

    locus_cleanup(strbuf_free) struct strbuf saved_clean = {0};
    expect(chrome_cmd_config_save_mem(&saved_clean));
    expect_null(strstr(strbuf_cstr(&saved_clean), "aaaa"));
    expect_null(strstr(strbuf_cstr(&saved_clean), "bbbb"));
    expect_null(strstr(strbuf_cstr(&saved_clean), "bad"));

    chrome_test_end();
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

static void cmd_cfg_fuzz_write_synth(struct test_fuzz *fz, struct strbuf *out)
{
    static const char *const cmds[] = {
        "view.light", "view.showcase", "showcase.dup", "showcase.snap",
        "file.save", "light.move_torch", "future.unknown", "future.two",
    };
    static const char *const mods[] = { "ctrl", "alt", "shift", "super" };
    static const char *const specials[] = {
        "space", "escape", "return", "tab", "delete", "f1", "f12",
        "page_up", "page_down", "bogus",
    };

    locus_cleanup(config_close) struct config cfg = {0};
    struct writer *w = config_write_mem(&cfg, out);
    require_not_null(w);

    if (test_fuzz_bool(fz)) {
        writer_open_form(w, "window");
        writer_field_i64(w, "x", test_fuzz_irange(fz, 0, 800));
        writer_close(w);
    }

    writer_open_form(w, "keybindings");
    size_t count = test_fuzz_len(fz, 0, 8);
    for (size_t i = 0; i < count; ++i) {
        locus_cleanup(strbuf_free) struct strbuf name_buf = {0};
        if (test_fuzz_chance(fz, 1, 10)) {
            strbuf_append_n(&name_buf, 'x', (size_t) test_fuzz_irange(fz, 1024, 1100));
        }
        else if (test_fuzz_chance(fz, 1, 10)) {
            strbuf_append(&name_buf, make_str("nul\0cmd", 7));
        }
        else {
            strbuf_set_cstr(&name_buf, cmds[test_fuzz_index(fz, array_len(cmds))]);
        }
        struct str name = strbuf_str(&name_buf);

        writer_open_nl(w);
        if (test_fuzz_chance(fz, 1, 4)) {
            writer_sym_cstr(w, "unbind");
            writer_str(w, name);
            writer_close(w);
            continue;
        }

        writer_sym_cstr(w, "bind");
        writer_str(w, name);
        uint64_t mask = test_fuzz_range(fz, 0, 15);
        for (size_t m = 0; m < array_len(mods); ++m) {
            if (mask & (1ULL << m)) writer_sym_cstr(w, mods[m]);
        }

        if (test_fuzz_bool(fz)) {
            const char *sp = specials[test_fuzz_index(fz, array_len(specials))];
            if (test_fuzz_bool(fz)) writer_sym_cstr(w, sp);
            else writer_str(w, make_str_cstr(sp));
        }
        else {
            char c = (char) test_fuzz_range(fz, 32, 126);
            struct str ks = make_str(&c, 1);
            if (test_fuzz_bool(fz) && token_is_symbol(ks)) writer_sym(w, ks);
            else writer_str(w, ks);
        }
        writer_close(w);
    }
    writer_close(w);
    expect(config_commit(&cfg));
}

static void cmd_cfg_fuzz_check_one(const char *src, size_t len, const char *disk_path)
{
    chrome_cmd_init();
    bool ok = chrome_cmd_config_load_mem("fuzz", src, len);
    if (!ok) return;

    locus_cleanup(strbuf_free) struct strbuf saved1 = {0};
    expect(chrome_cmd_config_save_mem(&saved1));

    // Reloading serialized output must reproduce byte-identical output.
    chrome_cmd_init();
    expect(chrome_cmd_config_load_mem("rt", saved1.str, saved1.len));
    locus_cleanup(strbuf_free) struct strbuf saved2 = {0};
    expect(chrome_cmd_config_save_mem(&saved2));
    expect_eq(saved2.len, saved1.len);
    if (saved1.len) expect_mem_eq(saved2.str, saved1.str, saved1.len);

    if (disk_path) {
        static constexpr char disk_seed[] =
            "; fuzz header\n(version 1)\n"
            "(keybindings (bind \"view.light\" \"z\")) (keybindings (bind \"view.showcase\" \"x\"))\n";
        test_write_file(test_loc_here(), disk_path, disk_seed, sizeof(disk_seed) - 1);
        expect(chrome_cmd_config_save(disk_path));
        locus_cleanup(strbuf_free) struct strbuf d1 = {0};
        require(cmd_cfg_read_file_str(disk_path, &d1));
        expect_not_null(strstr(strbuf_cstr(&d1), "; fuzz header\n(version 1)\n"));

        expect(chrome_cmd_config_save(disk_path));
        locus_cleanup(strbuf_free) struct strbuf d2 = {0};
        require(cmd_cfg_read_file_str(disk_path, &d2));
        expect_eq(d2.len, d1.len);
        if (d1.len) expect_mem_eq(d2.str, d1.str, d1.len);
    }
}

static void t_cmd_cfg_fuzz(void)
{
    chrome_test_begin();

    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir = {0};
    locus_cleanup(strbuf_free) struct strbuf disk_path = {0};
    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(256);

    while (test_fuzz_next(&fz)) {
        test_stderr_clear();

        if (!dir.ok) {
            dir = test_tmp_dir_open("/tmp/locus_cmd_cfg_fuzz_XXXXXX");
            require(dir.ok);
            path_join(&disk_path, make_str_cstr(dir.path), str_lit("config"));
        }

        const uint8_t *in = nullptr;
        size_t len = 0;
        if (test_fuzz_input(&fz, &in, &len)) {
            cmd_cfg_fuzz_check_one((const char *) in, len, strbuf_cstr(&disk_path));
            continue;
        }

        if (test_fuzz_chance(&fz, 1, 2)) {
            locus_cleanup(strbuf_free) struct strbuf synth = {0};
            cmd_cfg_fuzz_write_synth(&fz, &synth);
            if (test_fuzz_chance(&fz, 1, 5) && synth.len > 0) {
                strbuf_reserve(&synth, synth.len + 16);
                synth.len = test_fuzz_mutate(
                        &fz, (uint8_t *) synth.str, synth.len, synth.cap - 1);
                synth.str[synth.len] = '\0';
            }
            cmd_cfg_fuzz_check_one(synth.str, synth.len, strbuf_cstr(&disk_path));
            continue;
        }

        char raw[256] = {0};
        len = test_fuzz_len(&fz, 0, sizeof(raw));
        test_fuzz_bytes(&fz, raw, len);
        cmd_cfg_fuzz_check_one(raw, len, strbuf_cstr(&disk_path));
    }

    chrome_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case cmd_cfg_tests[] = {
    test_case(cmd_cfg_roundtrip_keys),
    test_case(cmd_cfg_fixed_hint_and_conflicts),
    test_case(cmd_cfg_pending_unknowns),
    test_case(cmd_cfg_disk_and_span_preserve),
    test_case(cmd_cfg_window_coexistence),
    test_case(cmd_cfg_malformed),
    test_fuzz_case(cmd_cfg_fuzz),
};
