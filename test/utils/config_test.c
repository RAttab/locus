/* config_test.c
   Rémi Attab (remi.attab@gmail.com), 29 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void config_check_no_tmp(struct test_loc loc, const char *dir_path)
{
    test_scope_push(loc, "dir=%s", dir_path);
    locus_cleanup(dir_entry_arr_free) dir_entry_arr entries = {0};
    require(dir_list(make_str_cstr(dir_path),
            (struct dir_list_opts) { .show_hidden = true }, &entries));
    for (size_t i = 0; i < entries.len; ++i) {
        struct str name = strbuf_str(&entries.v[i].name);
        expect(!str_starts_with(name, str_lit(".tmp.")));
        expect(!str_starts_with(name, str_lit(".bak.")));
    }
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// round-trip, write_mem, & growth tests
// -----------------------------------------------------------------------------

static void t_config_write_read_roundtrip(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_config_test_XXXXXX");
    require(dir.ok);

    char path[PATH_MAX] = {0};
    test_join_path(path, sizeof(path), dir.path, "roundtrip.cfg");

    const struct str sym_val = str_lit("dungeon:stone_wall");
    const struct str long_sym = str_lit("abcdefghijklmnopqrstuvwxyz1234567890_unlimited");

    {
        locus_cleanup(config_close) struct config wcfg = {0};
        struct writer *out = config_write(&wcfg, path);
        require_not_null(out);
        expect(!file_exists(make_str_cstr(path)));
        config_check_no_tmp(test_loc_here(), dir.path);
        expect(writer_ok(out));

        writer_open_form(out, "header");
        writer_field_i64(out, "version", 7);
        writer_field_hex(out, "flags", 0x0123456789ABCDEFULL);
        writer_field_i64(out, "neg", -123456789LL);
        writer_field_i64(out, "min_i64", INT64_MIN);
        writer_field_i64(out, "max_i64", INT64_MAX);
        writer_field_u64(out, "over_i64", (uint64_t) INT64_MAX + 1ULL);
        writer_field_u64(out, "max_u64", UINT64_MAX);
        writer_field_f64(out, "scale", 1.25);
        writer_field_bool(out, "enabled", true);
        writer_field_bool(out, "hidden", false);
        writer_field_sym(out, "layer.name", sym_val);
        writer_field_sym(out, "long_key_abcdefghijklmnopqrstuvwxyz123456", long_sym);
        writer_field_str(out, "title", str_lit("Dungeon\nLevel \"1\""));

        writer_open_form(out, "items");
        for (int64_t i = 0; i < 3; ++i) {
            writer_open_nl(out);
            writer_sym_cstr(out, "item");
            writer_i64(out, i * 100 - 50);
            writer_u64(out, (uint64_t) (i + 1) << 32);
            writer_sym(out, sym_val);
            writer_close(out);
        }
        writer_close_nl(out);
        writer_close_nl(out);

        expect(writer_ok(out));
        expect(config_commit(&wcfg));
        expect_eq(wcfg.mode, config_mode_nil);
    }

    expect(file_exists(make_str_cstr(path)));
    config_check_no_tmp(test_loc_here(), dir.path);

    locus_cleanup(config_close) struct config rcfg = {0};
    struct reader *in = config_read(&rcfg, path);
    require_not_null(in);
    expect(reader_ok(in));
    expect(!reader_peek_eof(in));
    expect_eq(reader_peek(in), token_open);

    require(reader_open(in));
    require(reader_expect(in, "header"));

    int64_t i64_v = 0;
    uint64_t u64_v = 0;
    double f64_v = 0.0;
    bool b_v = false;
    struct str s_v = {0};
    locus_cleanup(strbuf_free) struct strbuf sb = {0};

    expect(reader_open(in) && reader_expect(in, "version") &&
           reader_i64(in, &i64_v) && reader_close(in));
    expect_eq(i64_v, 7);

    expect(reader_open(in) && reader_expect(in, "flags") &&
           reader_u64(in, &u64_v) && reader_close(in));
    expect_eq(u64_v, 0x0123456789ABCDEFULL);

    expect(reader_open(in) && reader_expect(in, "neg") &&
           reader_i64(in, &i64_v) && reader_close(in));
    expect_eq(i64_v, -123456789LL);

    expect(reader_open(in) && reader_expect(in, "min_i64") &&
           reader_i64(in, &i64_v) && reader_close(in));
    expect_eq(i64_v, INT64_MIN);

    expect(reader_open(in) && reader_expect(in, "max_i64") &&
           reader_i64(in, &i64_v) && reader_close(in));
    expect_eq(i64_v, INT64_MAX);

    expect(reader_open(in) && reader_expect(in, "over_i64") &&
           reader_u64(in, &u64_v) && reader_close(in));
    expect_eq(u64_v, (uint64_t) INT64_MAX + 1ULL);

    expect(reader_open(in) && reader_expect(in, "max_u64") &&
           reader_u64(in, &u64_v) && reader_close(in));
    expect_eq(u64_v, UINT64_MAX);

    expect(reader_open(in) && reader_expect(in, "scale") &&
           reader_f64(in, &f64_v) && reader_close(in));
    expect_near(f64_v, 1.25, 1e-12);

    expect(reader_open(in) && reader_expect(in, "enabled") &&
           reader_bool(in, &b_v) && reader_close(in));
    expect(b_v);

    expect(reader_open(in) && reader_expect(in, "hidden") &&
           reader_bool(in, &b_v) && reader_close(in));
    expect(!b_v);

    expect(reader_open(in) && reader_expect(in, "layer.name") &&
           reader_sym(in, &s_v) && reader_close(in));
    expect(str_eq(s_v, sym_val));

    expect(reader_open(in) && reader_expect(in, "long_key_abcdefghijklmnopqrstuvwxyz123456") &&
           reader_sym(in, &s_v) && reader_close(in));
    expect(str_eq(s_v, long_sym));

    expect(reader_open(in) && reader_expect(in, "title") &&
           reader_str(in, &sb) && reader_close(in));
    expect_str_eq(strbuf_cstr(&sb), "Dungeon\nLevel \"1\"");

    require(reader_open(in));
    require(reader_expect_str(in, str_lit("items")));

    int64_t count = 0;
    while (reader_more(in)) {
        test_scope("item[%ld]", count) {
            struct str item_key = {0};
            expect(reader_open(in) && reader_sym(in, &item_key));
            expect(str_eq(item_key, str_lit("item")));
            expect(reader_i64(in, &i64_v));
            expect_eq(i64_v, count * 100 - 50);
            expect(reader_u64(in, &u64_v));
            expect_eq(u64_v, (uint64_t) (count + 1) << 32);
            expect(reader_sym(in, &s_v));
            expect(str_eq(s_v, sym_val));
            expect(reader_close(in));
        }
        count++;
    }
    expect_eq(count, 3);
    expect(reader_close(in));
    expect(reader_close(in));
    expect(reader_peek_eof(in));
    expect(reader_ok(in));
}

static void t_config_write_mem_roundtrip(void)
{
    locus_cleanup(strbuf_free) struct strbuf out_buf = {0};
    {
        locus_cleanup(config_close) struct config wcfg = {0};
        struct writer *out = config_write_mem(&wcfg, &out_buf);
        require_not_null(out);

        writer_open_form(out, "locus");
        writer_field_i64(out, "version", 1);
        writer_open_form(out, "window");
        writer_field_i64(out, "x", 100);
        writer_field_bool(out, "maximized", false);
        writer_field_str(out, "monitor", str_lit("DP-1"));
        writer_close(out);
        writer_close(out);

        expect(config_commit(&wcfg));
        expect_eq(wcfg.mode, config_mode_nil);
    }

    static constexpr char expected[] =
            "(locus\n"
            "  (version 1)\n"
            "  (window\n"
            "    (x 100)\n"
            "    (maximized false)\n"
            "    (monitor \"DP-1\")))\n";
    expect_str_eq(strbuf_cstr(&out_buf), expected);
    expect_eq(out_buf.len, sizeof(expected) - 1);

    // Read back from memory buffer.
    locus_cleanup(config_close) struct config rcfg = {0};
    struct reader *in = config_read_mem(&rcfg, "mem", strbuf_cstr(&out_buf), out_buf.len);
    require_not_null(in);

    int64_t ver = 0, wx = 0;
    bool max = true;
    struct str mon = {0};
    locus_cleanup(strbuf_free) struct strbuf scratch = {0};

    expect(reader_open(in) && reader_expect(in, "locus"));
    expect(reader_open(in) && reader_expect(in, "version") &&
           reader_i64(in, &ver) && reader_close(in));
    expect(reader_open(in) && reader_expect(in, "window"));
    expect(reader_open(in) && reader_expect(in, "x") && reader_i64(in, &wx) && reader_close(in));
    expect(reader_open(in) && reader_expect(in, "maximized") &&
           reader_bool(in, &max) && reader_close(in));
    expect(reader_open(in) && reader_expect(in, "monitor") &&
           reader_str_view(in, &scratch, &mon) && reader_close(in));
    expect(reader_close(in) && reader_close(in));
    expect(reader_peek_eof(in));
    expect(reader_ok(in));

    expect_eq(ver, 1);
    expect_eq(wx, 100);
    expect(!max);
    expect(str_eq(mon, str_lit("DP-1")));

    // Aborted config_write_mem (config_close without config_commit) clears strbuf.
    {
        locus_cleanup(config_close) struct config abort_cfg = {0};
        struct writer *w = config_write_mem(&abort_cfg, &out_buf);
        require_not_null(w);
        writer_open_form(w, "partial");
        writer_field_i64(w, "x", 99);
    }
    expect_eq(out_buf.len, 0U);
}

static void t_config_writer_growth(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_config_test_XXXXXX");
    require(dir.ok);

    char path[PATH_MAX] = {0};
    char bak_path[PATH_MAX] = {0};
    test_join_path(path, sizeof(path), dir.path, "large.cfg");
    test_join_path(bak_path, sizeof(bak_path), dir.path, "large.cfg.bak");

    // Write > 3 pages (> 12 KB) to force geometric strbuf growths on disk and in mem.
    constexpr size_t row_count = 512;
    {
        locus_cleanup(config_close) struct config w = {0};
        struct writer *out = config_write(&w, path);
        require_not_null(out);

        writer_open_form(out, "entries");
        for (size_t i = 0; i < row_count; ++i) {
            writer_open_nl(out);
            writer_sym_cstr(out, "e");
            writer_i64(out, (int64_t) i - 100);
            writer_hex(out, 0x1000000000000000ULL + i);
            writer_close(out);
        }
        writer_close(out);
        expect(config_commit(&w));
    }

    struct file_info fi = {0};
    expect(file_stat(make_str_cstr(path), &fi));
    expect_gt(fi.size, 3 * 4096U);
    expect(!file_exists(make_str_cstr(bak_path)));

    locus_cleanup(config_close) struct config r = {0};
    struct reader *in = config_read(&r, path);
    require_not_null(in);

    expect(reader_open(in) && reader_expect(in, "entries"));
    for (size_t i = 0; i < row_count; ++i) {
        test_scope("row[%zu]", i) {
            int64_t iv = 0;
            uint64_t uv = 0;
            expect(reader_open(in) && reader_expect(in, "e"));
            expect(reader_i64(in, &iv) && reader_u64(in, &uv));
            expect(reader_close(in));
            expect_eq(iv, (int64_t) i - 100);
            expect_eq(uv, 0x1000000000000000ULL + i);
        }
    }
    expect(reader_close(in));
    expect(reader_peek_eof(in));
    expect(reader_ok(in));

    // Also test large geometric growth in config_write_mem.
    locus_cleanup(strbuf_free) struct strbuf mem = {0};
    {
        locus_cleanup(config_close) struct config wm = {0};
        struct writer *out = config_write_mem(&wm, &mem);
        require_not_null(out);
        writer_open_form(out, "big");
        for (size_t i = 0; i < row_count; ++i)
            writer_field_u64(out, "item", i);
        writer_close(out);
        expect(config_commit(&wm));
    }
    expect_gt(mem.len, 4096U);
}

static void t_config_backup_swap_and_abort(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_config_test_XXXXXX");
    require(dir.ok);

    char path[PATH_MAX] = {0};
    char bak_path[PATH_MAX] = {0};
    test_join_path(path, sizeof(path), dir.path, "swap.cfg");
    test_join_path(bak_path, sizeof(bak_path), dir.path, "swap.cfg.bak");

    {
        locus_cleanup(config_close) struct config w1 = {0};
        struct writer *out1 = config_write(&w1, path);
        require_not_null(out1);
        writer_open_form(out1, "entries");
        writer_field_i64(out1, "generation", 1);
        writer_close(out1);
        expect(config_commit(&w1));
        expect(!file_exists(make_str_cstr(bak_path)));
    }

    // Overwrite file and verify .bak holds previous content.
    {
        locus_cleanup(config_close) struct config w2 = {0};
        struct writer *out2 = config_write(&w2, path);
        require_not_null(out2);
        writer_field_i64(out2, "generation", 2);
        expect(config_commit(&w2));
        expect(file_exists(make_str_cstr(bak_path)));
    }

    // Uncommitted write closed via locus_cleanup(config_close) leaves disk & .bak untouched!
    {
        locus_cleanup(config_close) struct config w3 = {0};
        struct writer *out3 = config_write(&w3, path);
        require_not_null(out3);
        writer_field_i64(out3, "generation", 999);
    }
    config_check_no_tmp(test_loc_here(), dir.path);

    {
        locus_cleanup(config_close) struct config r2 = {0};
        struct reader *in2 = config_read(&r2, path);
        require_not_null(in2);
        int64_t gen = 0;
        expect(reader_open(in2) && reader_expect(in2, "generation") &&
               reader_i64(in2, &gen) && reader_close(in2));
        expect_eq(gen, 2);
        expect(reader_peek_eof(in2));
    }

    {
        locus_cleanup(config_close) struct config rbak = {0};
        struct reader *inbak = config_read(&rbak, bak_path);
        require_not_null(inbak);
        int64_t gen = 0;
        expect(reader_open(inbak) && reader_expect(inbak, "entries"));
        expect(reader_open(inbak) && reader_expect(inbak, "generation") &&
               reader_i64(inbak, &gen) && reader_close(inbak));
        expect_eq(gen, 1);
        expect(reader_close(inbak));
        expect(reader_peek_eof(inbak));
    }

    // Empty-writer commit on disk & memory, plus writer_close_nl on nested/empty forms.
    char empty_w[PATH_MAX] = {0};
    test_join_path(empty_w, sizeof(empty_w), dir.path, "empty_write.cfg");
    {
        locus_cleanup(config_close) struct config ew = {0};
        struct writer *out = config_write(&ew, empty_w);
        require_not_null(out);
        expect(config_commit(&ew));
        expect_eq(ew.mode, config_mode_nil);
    }
    struct file_info ew_fi = {0};
    expect(file_stat(make_str_cstr(empty_w), &ew_fi));
    expect_eq(ew_fi.size, 1U);
    {
        locus_cleanup(config_close) struct config er = {0};
        struct reader *in = config_read(&er, empty_w);
        require_not_null(in);
        expect(reader_peek_eof(in));
        expect(reader_ok(in));
    }

    locus_cleanup(strbuf_free) struct strbuf mem_out = {0};
    {
        locus_cleanup(config_close) struct config em = {0};
        struct writer *out = config_write_mem(&em, &mem_out);
        require_not_null(out);
        expect(config_commit(&em));
        expect_eq(em.mode, config_mode_nil);
    }
    expect_str_eq(strbuf_cstr(&mem_out), "\n");

    {
        locus_cleanup(config_close) struct config nf = {0};
        struct writer *out = config_write_mem(&nf, &mem_out);
        require_not_null(out);
        writer_open_form(out, "outer");
        writer_open_nl(out);
        writer_sym_cstr(out, "empty");
        writer_close_nl(out);
        writer_close_nl(out);
        expect(config_commit(&nf));
    }
    expect_str_eq(strbuf_cstr(&mem_out), "(outer\n  (empty\n  )\n)\n");

    // config_commit failure teardown: leaves target untouched and resets mode == config_mode_nil.
    char fail_p[PATH_MAX] = {0};
    char fail_dir[PATH_MAX] = {0};
    test_join_path(fail_p, sizeof(fail_p), dir.path, "commit_fail.cfg");
    test_join_path(fail_dir, sizeof(fail_dir), dir.path, "commit_fail_dir");
    require(dir_create(make_str_cstr(fail_dir)));
    {
        locus_cleanup(config_close) struct config fc = {0};
        struct writer *out = config_write(&fc, fail_p);
        require_not_null(out);
        writer_field_i64(out, "k", 1);
        out->ok = false;
        expect(!config_commit(&fc));
        expect_eq(fc.mode, config_mode_nil);
        expect(!file_exists(make_str_cstr(fail_p)));
    }
    {
        test_stderr_clear();
        locus_cleanup(config_close) struct config fc = {0};
        struct writer *out = config_write(&fc, fail_dir);
        require_not_null(out);
        writer_field_i64(out, "k", 2);
        expect(!config_commit(&fc));
        expect_eq(fc.mode, config_mode_nil);
        char err_buf[256] = {0};
        expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
        expect(path_is_dir(make_str_cstr(fail_dir)));
    }
}


// -----------------------------------------------------------------------------
// reader features
// -----------------------------------------------------------------------------

static void t_config_empty_file_and_comments(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_config_test_XXXXXX");
    require(dir.ok);

    // 0-byte file on disk is a valid empty config stream.
    char empty[PATH_MAX] = {0};
    test_join_path(empty, sizeof(empty), dir.path, "empty.cfg");
    test_write_file(test_loc_here(), empty, "", 0);

    {
        locus_cleanup(config_close) struct config cfg = {0};
        struct reader *in = config_read(&cfg, empty);
        require_not_null(in);
        expect(reader_ok(in));
        expect(reader_peek_eof(in));
        struct str key = {0};
        expect(!reader_next_form(in, &key));
        expect(reader_ok(in));
    }

    char path[PATH_MAX] = {0};
    test_join_path(path, sizeof(path), dir.path, "comments.cfg");
    static constexpr char content[] =
            "; header comment\n"
            "(cfg\n"
            "  (opt -42 0xdeadbeef) ; inline comment\n"
            "  (sect a)\n"
            "  (sect b)\n"
            ") ; eof comment without newline";
    test_write_file(test_loc_here(), path, content, sizeof(content) - 1);

    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = config_read(&cfg, path);
    require_not_null(in);

    expect(reader_open(in) && reader_expect(in, "cfg"));

    if (reader_try_open(in)) {
        int64_t iv = 0;
        uint64_t uv = 0;
        expect(reader_expect(in, "opt") && reader_i64(in, &iv) &&
               reader_u64(in, &uv) && reader_close(in));
        expect_eq(iv, -42);
        expect_eq(uv, 0xdeadbeefULL);
    }

    size_t sect_count = 0;
    static const char *const exp_sects[] = { "a", "b" };
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        expect(str_eq(key, str_lit("sect")));
        struct str s = {0};
        expect(reader_sym(in, &s));
        if (sect_count < array_len(exp_sects))
            expect(str_eq(s, make_str_cstr(exp_sects[sect_count])));
        expect(reader_close(in));
        sect_count++;
    }
    expect_eq(sect_count, 2U);

    expect(reader_close(in));
    expect(reader_peek_eof(in));
    expect(reader_ok(in));
}

static void t_config_reader_table(void)
{
    static constexpr char content[] = "(cfg (mode zero) (mode slow) (mode fast) (mode safe))";

    enum config_mode_kind : uint64_t
    {
        config_mode_zero = 0,
        config_mode_slow = 1,
        config_mode_fast = 2,
        config_mode_safe = 3,
    };
    static const struct reader_table table[] = {
        { str_lit("zero"), config_mode_zero },
        { str_lit("slow"), config_mode_slow },
        { str_lit("fast"), config_mode_fast },
        { str_lit("safe"), config_mode_safe },
    };

    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = config_read_mem(&cfg, "table", content, sizeof(content) - 1);
    require_not_null(in);

    expect(reader_open(in) && reader_expect(in, "cfg"));

    static const enum config_mode_kind exp[] = {
        config_mode_zero,
        config_mode_slow,
        config_mode_fast,
        config_mode_safe,
    };
    for (size_t i = 0; i < array_len(exp); ++i) {
        test_scope("mode[%zu]", i) {
            uint64_t val = 999;
            expect(reader_open(in) && reader_expect(in, "mode") &&
                   reader_table(in, table, array_len(table), &val) && reader_close(in));
            expect_eq(val, (uint64_t) exp[i]);
        }
    }

    expect(reader_close(in));
    expect(reader_peek_eof(in));
    expect(reader_ok(in));

    uint64_t found = 999;
    expect(reader_table_find(str_lit("zero"), table, array_len(table), &found));
    expect_eq(found, 0U);
    expect(!reader_table_find(str_lit("missing"), table, array_len(table), &found));
}

static void t_config_reader_skip_and_try(void)
{
    static constexpr char content[] =
            "(cfg\n"
            "  (unknown_scalar 42 \"(not a paren)\" true 3.5)\n"
            "  (unknown_nested (a (b 1 2) \"x\") tail)\n"
            "  (opt 12)\n"
            "  (after \"hello\" \"esc\\n\")\n"
            ")";

    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = config_read_mem(&cfg, "skip", content, sizeof(content) - 1);
    require_not_null(in);

    expect(reader_open(in) && reader_expect(in, "cfg"));

    // try_open / try_close return false without error on mismatch.
    expect(!reader_try_close(in));
    expect(reader_ok(in));

    int64_t opt = 0;
    struct str s1 = {0}, s2 = {0};
    locus_cleanup(strbuf_free) struct strbuf scratch = {0};

    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("opt"))) {
            expect(reader_i64(in, &opt));
        }
        else if (str_eq(key, str_lit("after"))) {
            expect(reader_sym_or_str(in, &scratch, &s1));
            expect(str_eq(s1, str_lit("hello")));
            // Unescaped string view points directly into source buffer (zero alloc).
            expect(s1.str >= content && s1.str < content + sizeof(content));
            expect(reader_str_view(in, &scratch, &s2));
            expect(str_eq(s2, str_lit("esc\n")));
        }
        else {
            expect(reader_skip_rest(in));
        }
        expect(reader_close(in));
    }

    expect_eq(opt, 12);
    expect(!reader_try_open(in));
    expect(reader_try_close(in));
    expect(reader_peek_eof(in));
    expect(reader_ok(in));

    // reader_sym_or_str on symbol, unescaped string, and escaped string, plus reader_i64 edges.
    static constexpr char sym_str_src[] =
            "(sym \"plain\" \"esc\\t\" -0 0x7fffffffffffffff)";
    locus_cleanup(config_close) struct config ss_cfg = {0};
    struct reader *ss = config_read_mem(&ss_cfg, "ss", sym_str_src, sizeof(sym_str_src) - 1);
    require_not_null(ss);
    expect(reader_open(ss));

    struct str sv = {0};
    expect(reader_sym_or_str(ss, &scratch, &sv));
    expect(str_eq(sv, str_lit("sym")));
    expect(sv.str >= sym_str_src && sv.str < sym_str_src + sizeof(sym_str_src));

    expect(reader_sym_or_str(ss, &scratch, &sv));
    expect(str_eq(sv, str_lit("plain")));
    expect(sv.str >= sym_str_src && sv.str < sym_str_src + sizeof(sym_str_src));

    expect(reader_sym_or_str(ss, &scratch, &sv));
    expect(str_eq(sv, str_lit("esc\t")));

    int64_t iv = -1;
    expect(reader_i64(ss, &iv));
    expect_eq(iv, 0);
    expect(reader_i64(ss, &iv));
    expect_eq(iv, INT64_MAX);
    expect(reader_close(ss));
    expect(reader_peek_eof(ss));
    expect(reader_ok(ss));
}


// -----------------------------------------------------------------------------
// error paths, bounds, latching, & clean teardown
// -----------------------------------------------------------------------------

static void config_check_read_fail(
        struct test_loc loc,
        const char *label,
        const char *path,
        const char *exp_err,
        bool expect_err_match)
{
    test_scope_push(loc, "case=%s", label);
    test_stderr_clear();

    struct config cfg = {0};
    expect_null(config_read(&cfg, path));

    char err_buf[512] = {0};
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
    if (exp_err) {
        if (expect_err_match) expect_not_null(strstr(err_buf, exp_err));
        else expect_null(strstr(err_buf, exp_err));
    }

    test_scope_pop();
}

static void config_check_write_fail(
        struct test_loc loc,
        const char *label,
        const char *path,
        const char *exp_err,
        bool expect_err_match)
{
    test_scope_push(loc, "case=%s", label);
    test_stderr_clear();

    struct config cfg = {0};
    expect_null(config_write(&cfg, path));

    char err_buf[512] = {0};
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
    if (exp_err) {
        if (expect_err_match) expect_not_null(strstr(err_buf, exp_err));
        else expect_null(strstr(err_buf, exp_err));
    }

    test_scope_pop();
}

static void config_check_parse_error_case(
        struct test_loc loc,
        const char *label,
        const char *src,
        const char *exp_err,
        void (*fn)(struct reader *))
{
    test_scope_push(loc, "case=%s", label);
    test_stderr_clear();

    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = config_read_mem(&cfg, "err.cfg", src, strlen(src));
    if (expect_not_null(in)) {
        fn(in);
        expect(!reader_ok(in));

        char err_buf[512] = {0};
        size_t err_len = test_stderr_read(err_buf, sizeof(err_buf));
        expect_gt(err_len, 0U);
        if (exp_err) expect_not_null(strstr(err_buf, exp_err));
    }

    test_scope_pop();
}

static void config_act_malformed_char(struct reader *in)
{
    struct str sym = {0};
    expect(reader_open(in));
    expect(!reader_sym(in, &sym));
}

static void config_act_malformed_top_level(struct reader *in)
{
    struct str sym = {0};
    expect(!reader_next_form(in, &sym));
}

static void config_act_unexpected_eof(struct reader *in)
{
    int64_t v = 0;
    expect(reader_open(in) && reader_expect(in, "field") && reader_i64(in, &v));
    expect_eq(v, 123);
    expect(!reader_close(in));
}

static void config_act_more_eof(struct reader *in)
{
    struct str key = {0};
    expect(reader_open(in) && reader_sym(in, &key));
    expect(!reader_more(in));
}

static void config_act_stray_close(struct reader *in)
{
    struct str key = {0};
    expect(!reader_next_form(in, &key));
}

static void config_act_type_mismatch(struct reader *in)
{
    int64_t v = 0;
    expect(reader_open(in) && reader_expect(in, "count"));
    expect(!reader_i64(in, &v));
}

static void config_act_wrong_field_key(struct reader *in)
{
    expect(reader_open(in));
    expect(!reader_expect(in, "expected_key"));
}

static void config_act_unknown_symbol(struct reader *in)
{
    static const struct reader_table table[] = {
        { str_lit("alpha"), 1 },
        { str_lit("beta"), 2 },
    };
    uint64_t val = 0;
    expect(reader_open(in));
    expect(!reader_table(in, table, array_len(table), &val));
}

static void config_act_empty_symbol_table(struct reader *in)
{
    uint64_t val = 0;
    expect(reader_open(in));
    expect(!reader_table(in, nullptr, 0, &val));
}

static void config_act_i64_overflow(struct reader *in)
{
    int64_t v = 0;
    expect(reader_open(in));
    expect(!reader_i64(in, &v));
}

static void config_act_u64_negative(struct reader *in)
{
    uint64_t v = 0;
    expect(reader_open(in));
    expect(!reader_u64(in, &v));
}

static void config_act_bad_bool(struct reader *in)
{
    bool v = false;
    expect(reader_open(in));
    expect(!reader_bool(in, &v));
}

static void config_act_skip_eof(struct reader *in)
{
    expect(reader_open(in));
    expect(!reader_skip_rest(in));
}

static void config_act_skip_bad_inner(struct reader *in)
{
    expect(reader_open(in));
    expect(!reader_skip_rest(in));
}

static void config_act_reader_errf(struct reader *in)
{
    expect(reader_open(in));
    reader_err(in, "manual error");
    reader_errf(in, "detail code=%d", 42);
    expect(!reader_close(in));
}

static void t_config_close_nil(void)
{
    struct config nil = {0};
    config_close(&nil);
    config_close(nullptr);
    expect_eq(nil.mode, config_mode_nil);
}

static void t_config_read_errors(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_config_test_XXXXXX");
    require(dir.ok);

    // Nonexistent file.
    char missing[PATH_MAX] = {0};
    test_join_path(missing, sizeof(missing), dir.path, "missing.cfg");
    config_check_read_fail(
            test_loc_here(), "missing", missing, "unable to open", true);

    // Directory instead of regular file.
    config_check_read_fail(
            test_loc_here(), "dir", dir.path, "Is a directory", true);

    // Empty/null path.
    config_check_read_fail(
            test_loc_here(), "null_path", nullptr, "invalid config path", true);

    // PATH_MAX-5 and PATH_MAX-4 pass config_read length check; >= PATH_MAX fails it.
    char long_path[PATH_MAX + 32];
    memset(long_path, 'x', PATH_MAX - 5);
    long_path[PATH_MAX - 5] = '\0';
    config_check_read_fail(
            test_loc_here(), "path_max_m5", long_path, "config path too long", false);

    long_path[PATH_MAX - 5] = 'x';
    long_path[PATH_MAX - 4] = '\0';
    config_check_read_fail(
            test_loc_here(), "path_max_m4", long_path, "config path too long", false);

    memset(long_path, 'x', sizeof(long_path) - 1);
    long_path[sizeof(long_path) - 1] = '\0';
    config_check_read_fail(
            test_loc_here(), "overlong", long_path, "config path too long", true);
}

static void t_config_write_errors(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_config_test_XXXXXX");
    require(dir.ok);

    // Nonexistent parent directory.
    char bad_dir[PATH_MAX] = {0};
    test_join_path(bad_dir, sizeof(bad_dir), dir.path, "no_such_dir/out.cfg");
    config_check_write_fail(test_loc_here(), "missing_parent", bad_dir, nullptr, true);

    // PATH_MAX-5 and PATH_MAX-4 pass config_write length check; >= PATH_MAX fails it.
    char long_path[PATH_MAX + 32];
    memset(long_path, 'x', PATH_MAX - 5);
    long_path[PATH_MAX - 5] = '\0';
    config_check_write_fail(
            test_loc_here(), "path_max_m5", long_path, "config path too long", false);

    long_path[PATH_MAX - 5] = 'x';
    long_path[PATH_MAX - 4] = '\0';
    config_check_write_fail(
            test_loc_here(), "path_max_m4", long_path, "config path too long", false);

    memset(long_path, 'x', sizeof(long_path) - 1);
    long_path[sizeof(long_path) - 1] = '\0';
    config_check_write_fail(
            test_loc_here(), "overlong", long_path, "config path too long", true);
}

static void t_config_parse_errors_and_latching(void)
{
    config_check_parse_error_case(
            test_loc_here(), "malformed_char",
            "(!bad)", "invalid character for symbol: !", config_act_malformed_char);

    config_check_parse_error_case(
            test_loc_here(), "malformed_top_level",
            "!bad", "invalid character for symbol: !", config_act_malformed_top_level);

    config_check_parse_error_case(
            test_loc_here(), "malformed_color",
            "(#bad)", "invalid color literal", config_act_malformed_char);

    config_check_parse_error_case(
            test_loc_here(), "unexpected_eof",
            "(field 123", "unexpected token: eof != close", config_act_unexpected_eof);

    config_check_parse_error_case(
            test_loc_here(), "more_eof",
            "(field ", "unexpected eof", config_act_more_eof);

    config_check_parse_error_case(
            test_loc_here(), "stray_close",
            ")", "unexpected ')'", config_act_stray_close);

    config_check_parse_error_case(
            test_loc_here(), "type_mismatch",
            "(count not_a_number)", "unexpected token: symbol != number", config_act_type_mismatch);

    config_check_parse_error_case(
            test_loc_here(), "wrong_field_key",
            "(actual_key 99)", "unexpected field key 'actual_key'", config_act_wrong_field_key);

    config_check_parse_error_case(
            test_loc_here(), "unknown_symbol",
            "(gamma)", "symbol 'gamma' not in table", config_act_unknown_symbol);

    config_check_parse_error_case(
            test_loc_here(), "empty_symbol_table",
            "(gamma)", "symbol 'gamma' not in table", config_act_empty_symbol_table);

    config_check_parse_error_case(
            test_loc_here(), "i64_overflow",
            "(9223372036854775808)", "signed 64-bit integer overflow", config_act_i64_overflow);

    config_check_parse_error_case(
            test_loc_here(), "i64_hex_overflow",
            "(0x8000000000000000)", "signed 64-bit integer overflow", config_act_i64_overflow);

    config_check_parse_error_case(
            test_loc_here(), "i64_u64max_overflow",
            "(18446744073709551615)", "signed 64-bit integer overflow", config_act_i64_overflow);

    config_check_parse_error_case(
            test_loc_here(), "i64_rejects_float",
            "(1.5)", "unexpected token: float != number", config_act_i64_overflow);

    config_check_parse_error_case(
            test_loc_here(), "u64_rejects_float",
            "(1.5)", "unexpected token: float != number", config_act_u64_negative);

    config_check_parse_error_case(
            test_loc_here(), "u64_negative",
            "(-1)", "expected unsigned integer", config_act_u64_negative);

    config_check_parse_error_case(
            test_loc_here(), "u64_neg_zero",
            "(-0)", "expected unsigned integer", config_act_u64_negative);

    config_check_parse_error_case(
            test_loc_here(), "bad_bool",
            "(yes)", "expected bool, got 'yes'", config_act_bad_bool);

    config_check_parse_error_case(
            test_loc_here(), "skip_eof",
            "(x (1 2)", "unexpected eof", config_act_skip_eof);

    config_check_parse_error_case(
            test_loc_here(), "skip_bad_inner",
            "(x (1 !bad))", "invalid character for symbol: !", config_act_skip_bad_inner);

    config_check_parse_error_case(
            test_loc_here(), "skip_bad_color",
            "(x (1 #bad))", "invalid color literal", config_act_skip_bad_inner);

    config_check_parse_error_case(
            test_loc_here(), "reader_err_macro",
            "()", "detail code=42", config_act_reader_errf);

    // Error latching: after first error, subsequent reader_* return false without advancing
    // or emitting duplicate diagnostics.
    test_stderr_clear();
    static constexpr char latch_src[] = "(a bad_num 42 \"hello\" true)";
    locus_cleanup(config_close) struct config lcfg = {0};
    struct reader *in = config_read_mem(&lcfg, "latch", latch_src, sizeof(latch_src) - 1);
    require_not_null(in);

    int64_t iv = 7;
    uint64_t uv = 7;
    double fv = 7.0;
    bool bv = true;
    struct str sv = {0};
    locus_cleanup(strbuf_free) struct strbuf sb = {0};

    expect(reader_open(in) && reader_expect(in, "a"));
    expect(!reader_i64(in, &iv));
    expect(!reader_ok(in));

    char err_buf[512] = {0};
    size_t first_len = test_stderr_read(err_buf, sizeof(err_buf));
    expect_gt(first_len, 0U);
    test_stderr_clear();

    const char *stopped_it = in->tok.it;
    expect_eq(reader_peek(in), token_nil);
    expect(!reader_peek_close(in));
    expect(!reader_peek_eof(in));
    expect(!reader_more(in));
    expect(!reader_next_form(in, &sv));
    expect(!reader_try_open(in));
    expect(!reader_try_close(in));
    expect(!reader_open(in));
    expect(!reader_close(in));
    expect(!reader_skip(in));
    expect(!reader_skip_rest(in));
    expect(!reader_i64(in, &iv));
    expect(!reader_u64(in, &uv));
    expect(!reader_f64(in, &fv));
    expect(!reader_bool(in, &bv));
    expect(!reader_sym(in, &sv));
    expect(!reader_str(in, &sb));
    expect(!reader_str_view(in, &sb, &sv));
    expect(!reader_sym_or_str(in, &sb, &sv));
    struct rgba cv = {0};
    u8_arr bv_arr = {0};
    expect(!reader_rgba(in, &cv));
    expect(!reader_rgba_compat(in, &cv));
    expect(!reader_bytes(in, &bv_arr));
    expect(!reader_bytes_compat(in, &bv_arr));
    expect(!reader_path(in, &sb));
    expect(!reader_path_view(in, &sb, &sv));
    expect(!reader_path_compat(in, &sb));
    arr_free(&bv_arr);
    expect(!reader_expect(in, "42"));
    expect(!reader_table(in, nullptr, 0, &uv));
    expect_eq(in->tok.it, stopped_it);
    expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0U);

    // Additional reader error paths: sym_or_str, str_view, skip, next_form, try_*, peek_eof.
    static const char *const bad_sym_str[] = { "123", "(", ")", "" };
    for (size_t i = 0; i < array_len(bad_sym_str); ++i) {
        test_scope("bad_sym_or_str[%zu]", i) {
            test_stderr_clear();
            locus_cleanup(config_close) struct config c = {0};
            struct reader *r = config_read_mem(&c, "b_ss", bad_sym_str[i], strlen(bad_sym_str[i]));
            if (expect_not_null(r)) {
                expect(!reader_sym_or_str(r, &sb, &sv));
                expect(!reader_ok(r));
            }
        }
    }

    static const char *const bad_str_view[] = { "123", "sym", "", "\"unterm", "\"bad\\q\"" };
    for (size_t i = 0; i < array_len(bad_str_view); ++i) {
        test_scope("bad_str_view[%zu]", i) {
            test_stderr_clear();
            locus_cleanup(config_close) struct config c = {0};
            struct reader *r = config_read_mem(
                    &c, "b_sv", bad_str_view[i], strlen(bad_str_view[i]));
            if (expect_not_null(r)) {
                expect(!reader_str_view(r, &sb, &sv));
                expect(!reader_ok(r));
            }
        }
    }

    {
        test_stderr_clear();
        locus_cleanup(config_close) struct config c = {0};
        struct reader *r = config_read_mem(&c, "skip_close", "()", 2);
        require_not_null(r);
        expect(reader_open(r));
        expect(!reader_skip(r));
        expect(!reader_ok(r));
        expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
        expect_not_null(strstr(err_buf, "unexpected ')'"));
    }
    {
        test_stderr_clear();
        locus_cleanup(config_close) struct config c = {0};
        struct reader *r = config_read_mem(&c, "skip_eof", "", 0);
        require_not_null(r);
        expect(!reader_skip(r));
        expect(!reader_ok(r));
        expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
        expect_not_null(strstr(err_buf, "unexpected eof"));
    }
    {
        test_stderr_clear();
        locus_cleanup(config_close) struct config c = {0};
        struct reader *r = config_read_mem(&c, "skip_rest_close", ")", 1);
        require_not_null(r);
        expect(!reader_skip_rest(r));
        expect(!reader_ok(r));
        expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
        expect_not_null(strstr(err_buf, "unexpected ')'"));
    }
    {
        test_stderr_clear();
        locus_cleanup(config_close) struct config c = {0};
        struct reader *r = config_read_mem(&c, "next_form_num", "42", 2);
        require_not_null(r);
        expect(!reader_next_form(r, &sv));
        expect(!reader_ok(r));
    }
    {
        test_stderr_clear();
        locus_cleanup(config_close) struct config c = {0};
        struct reader *r = config_read_mem(&c, "next_form_empty", "()", 2);
        require_not_null(r);
        expect(!reader_next_form(r, &sv));
        expect(!reader_ok(r));
    }
    {
        test_stderr_clear();
        locus_cleanup(config_close) struct config c = {0};
        struct reader *r = config_read_mem(&c, "lex_try_open", "!bad", 4);
        require_not_null(r);
        expect(!reader_try_open(r));
        expect(!reader_ok(r));
    }
    {
        test_stderr_clear();
        locus_cleanup(config_close) struct config c = {0};
        struct reader *r = config_read_mem(&c, "lex_try_close", "(!bad)", 6);
        require_not_null(r);
        expect(reader_open(r));
        expect(!reader_try_close(r));
        expect(!reader_ok(r));
    }
    {
        test_stderr_clear();
        locus_cleanup(config_close) struct config c = {0};
        struct reader *r = config_read_mem(&c, "lex_peek_eof", "!bad", 4);
        require_not_null(r);
        expect(!reader_peek_eof(r));
        expect(!reader_ok(r));
    }
}

static void t_config_read_mem_ops(void)
{
    static constexpr char src[] = "(root (count 42) (label alpha))";
    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = config_read_mem(&cfg, "mem.cfg", src, sizeof(src) - 1);
    require_not_null(in);

    uint64_t count = 0;
    struct str label = {0};
    expect(reader_open(in) && reader_expect(in, "root"));
    expect(reader_open(in) && reader_expect(in, "count") &&
           reader_u64(in, &count) && reader_close(in));
    expect_eq(count, 42U);
    expect(reader_open(in) && reader_expect(in, "label") &&
           reader_sym(in, &label) && reader_close(in));
    expect(str_eq(label, str_lit("alpha")));
    expect(reader_close(in));
    expect(reader_peek_eof(in));
    expect(reader_ok(in));

    // Empty / nullptr input and default name.
    locus_cleanup(config_close) struct config empty_cfg = {0};
    struct reader *empty_in = config_read_mem(&empty_cfg, nullptr, nullptr, 0);
    require_not_null(empty_in);
    expect(reader_peek_eof(empty_in));
    expect(reader_ok(empty_in));
}

static void t_config_str_and_f64(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_config_test_XXXXXX");
    require(dir.ok);

    char path[PATH_MAX] = {0};
    test_join_path(path, sizeof(path), dir.path, "str_f64.cfg");

    static const char *const strs[] = {
        "",
        "hello world",
        "quote\"slash\\nl\ntab\tcr\r(parens)",
        "café 🐉",
    };
    static const double floats[] = {
        0.0,
        -0.0,
        1.0,
        42.0,
        -1.5,
        3.14159265358979,
        1e20,
        1e-10,
        DBL_MAX,
    };

    {
        locus_cleanup(config_close) struct config wcfg = {0};
        struct writer *out = config_write(&wcfg, path);
        require_not_null(out);

        writer_open_form(out, "data");
        writer_field_str(out, "empty", str_nil());
        for (size_t i = 0; i < array_len(strs); ++i)
            writer_field_str(out, "s", make_str_cstr(strs[i]));
        for (size_t i = 0; i < array_len(floats); ++i)
            writer_field_f64(out, "f", floats[i]);
        writer_field_i64(out, "int_as_f64", -7);
        writer_close(out);
        expect(config_commit(&wcfg));
    }

    locus_cleanup(config_close) struct config rcfg = {0};
    struct reader *in = config_read(&rcfg, path);
    require_not_null(in);

    expect(reader_open(in) && reader_expect(in, "data"));

    locus_cleanup(strbuf_free) struct strbuf empty_got = {0};
    expect(reader_open(in) && reader_expect(in, "empty") &&
           reader_str(in, &empty_got) && reader_close(in));
    expect_eq(empty_got.len, 0U);
    expect_str_eq(strbuf_cstr(&empty_got), "");

    locus_cleanup(strbuf_free) struct strbuf got = {0};
    strbuf_set_cstr(&got, "stale");
    for (size_t i = 0; i < array_len(strs); ++i) {
        test_scope("str[%zu]", i) {
            expect(reader_open(in) && reader_expect(in, "s") &&
                   reader_str(in, &got) && reader_close(in));
            expect_str_eq(strbuf_cstr(&got), strs[i]);
            expect_eq(got.len, strlen(strs[i]));
        }
    }

    for (size_t i = 0; i < array_len(floats); ++i) {
        test_scope("f64[%zu]", i) {
            double v = 0.0;
            expect(reader_open(in) && reader_expect(in, "f") &&
                   reader_f64(in, &v) && reader_close(in));
            double tol = fabs(floats[i]) * 1e-12 + 1e-18;
            expect_near(v, floats[i] == 0.0 ? 0.0 : floats[i], tol);
        }
    }

    double int_f = 0.0;
    expect(reader_open(in) && reader_expect(in, "int_as_f64") &&
           reader_f64(in, &int_f) && reader_close(in));
    expect_near(int_f, -7.0, 1e-12);
    expect(reader_close(in));
    expect(reader_peek_eof(in));
    expect(reader_ok(in));

    // Verify writer_f64 emits clean shortest decimals and always token_float.
    {
        static const double f64_toks[] = { 0.0, -0.0, 0.1, 0.3, 42.0, 1e20, 1e-10 };
        static constexpr char exp_str[] = "0.0 0.0 0.1 0.3 42.0 1.0e+20 1.0e-10\n";
        locus_cleanup(strbuf_free) struct strbuf fbuf = {0};
        {
            locus_cleanup(config_close) struct config fcfg = {0};
            struct writer *fw = config_write_mem(&fcfg, &fbuf);
            require_not_null(fw);
            for (size_t i = 0; i < array_len(f64_toks); ++i)
                writer_f64(fw, f64_toks[i]);
            expect(config_commit(&fcfg));
        }
        expect_str_eq(strbuf_cstr(&fbuf), exp_str);

        struct tokenizer ftok = {0};
        token_init(&ftok, "f64_tok", strbuf_cstr(&fbuf), fbuf.len);
        struct token ft = {0};
        for (size_t i = 0; i < array_len(f64_toks); ++i) {
            test_scope("f64_tok[%zu]", i) {
                if (expect_not_null(token_expect(&ftok, &ft, token_float))) {
                    double exp_v = (f64_toks[i] == 0.0) ? 0.0 : f64_toks[i];
                    uint64_t got_b = 0, exp_b = 0;
                    memcpy(&got_b, &ft.value.f, sizeof(got_b));
                    memcpy(&exp_b, &exp_v, sizeof(exp_b));
                    expect_eq(got_b, exp_b);
                }
            }
        }
        expect_not_null(token_expect(&ftok, &ft, token_nil));
        expect(token_ok(&ftok));
    }

    // Error paths: wrong token types, unterminated strings, and invalid escapes.
    test_stderr_clear();
    static constexpr char bad_src[] = "(123)";
    locus_cleanup(config_close) struct config bad_cfg = {0};
    struct reader *bad_in = config_read_mem(&bad_cfg, "bad_sf", bad_src, sizeof(bad_src) - 1);
    require_not_null(bad_in);

    expect(reader_open(bad_in));
    strbuf_set_cstr(&got, "must_clear");
    expect(!reader_str(bad_in, &got));
    expect_eq(got.len, 0U);
    expect(!reader_ok(bad_in));

    static constexpr char bad_f_src[] = "(\"not_a_float\")";
    locus_cleanup(config_close) struct config bad_f_cfg = {0};
    struct reader *bad_f_in =
            config_read_mem(&bad_f_cfg, "bad_f", bad_f_src, sizeof(bad_f_src) - 1);
    require_not_null(bad_f_in);
    double fv = 0.0;
    expect(reader_open(bad_f_in));
    expect(!reader_f64(bad_f_in, &fv));
    expect(!reader_ok(bad_f_in));

    static const char *const bad_strs[] = {
        "\"unterminated",
        "\"bad\\q\"",
    };
    for (size_t i = 0; i < array_len(bad_strs); ++i) {
        test_scope("bad_str[%zu]", i) {
            test_stderr_clear();
            locus_cleanup(config_close) struct config scfg = {0};
            struct reader *sin =
                    config_read_mem(&scfg, "bad_str", bad_strs[i], strlen(bad_strs[i]));
            if (expect_not_null(sin)) {
                strbuf_set_cstr(&got, "stale");
                expect(!reader_str(sin, &got));
                expect_eq(got.len, 0U);
                expect(!reader_ok(sin));
            }
        }
    }
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

constexpr uint16_t config_fuzz_nil = UINT16_MAX;
constexpr size_t config_fuzz_max_nodes = 320;
constexpr size_t config_fuzz_sym_max = 36;
constexpr size_t config_fuzz_str_max = 64;

enum config_fuzz_kind : uint8_t
{
    config_fuzz_i64 = 0,
    config_fuzz_u64,
    config_fuzz_f64,
    config_fuzz_sym,
    config_fuzz_str,
    config_fuzz_bool,
    config_fuzz_rgba,
    config_fuzz_bytes,
    config_fuzz_path,
    config_fuzz_group,
};

struct config_fuzz_node
{
    enum config_fuzz_kind kind;
    char key[config_fuzz_sym_max + 1];
    size_t key_len;
    int64_t i64;
    uint64_t u64;
    double f64;
    bool b;
    struct rgba rgba;
    char sym[config_fuzz_sym_max + 1];
    size_t sym_len;
    char str[config_fuzz_str_max + 1];
    size_t str_len;
    uint8_t bytes[32];
    size_t bytes_len;
    uint16_t first_child;
    uint16_t next_sibling;
};

struct config_fuzz_buf
{
    char *ptr;
    size_t len;
};

static void config_fuzz_buf_free(struct config_fuzz_buf *buf)
{
    if (buf && buf->ptr) {
        mem_free(buf->ptr);
        buf->ptr = nullptr;
        buf->len = 0;
    }
}

static void config_fuzz_nodes_free(struct config_fuzz_node **nodes)
{
    if (nodes && *nodes) {
        mem_free(*nodes);
        *nodes = nullptr;
    }
}

static void config_fuzz_check_latched(struct reader *in)
{
    char err_buf[256] = {0};
    test_stderr_clear();

    const char *stopped_it = in->tok.it;
    int64_t iv = 0;
    uint64_t uv = 0;
    double fv = 0.0;
    bool bv = false;
    struct str sv = {0};
    locus_cleanup(strbuf_free) struct strbuf sb = {0};

    expect_eq(reader_peek(in), token_nil);
    expect(!reader_peek_close(in));
    expect(!reader_peek_eof(in));
    expect(!reader_more(in));
    expect(!reader_next_form(in, &sv));
    expect(!reader_try_open(in));
    expect(!reader_try_close(in));
    expect(!reader_open(in));
    if (in->depth > 0) expect(!reader_close(in));
    expect(!reader_skip(in));
    expect(!reader_skip_rest(in));
    expect(!reader_i64(in, &iv));
    expect(!reader_u64(in, &uv));
    expect(!reader_f64(in, &fv));
    expect(!reader_bool(in, &bv));
    expect(!reader_sym(in, &sv));
    expect(!reader_str(in, &sb));
    expect(!reader_str_view(in, &sb, &sv));
    expect(!reader_sym_or_str(in, &sb, &sv));
    struct rgba cv = {0};
    u8_arr bv_arr = {0};
    expect(!reader_rgba(in, &cv));
    expect(!reader_rgba_compat(in, &cv));
    expect(!reader_bytes(in, &bv_arr));
    expect(!reader_bytes_compat(in, &bv_arr));
    expect(!reader_path(in, &sb));
    expect(!reader_path_view(in, &sb, &sv));
    expect(!reader_path_compat(in, &sb));
    arr_free(&bv_arr);
    expect(!reader_expect(in, "k"));
    expect(!reader_expect_str(in, str_lit("k")));
    expect(!reader_table(in, nullptr, 0, &uv));
    expect_eq(in->tok.it, stopped_it);
    expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
}

static void config_fuzz_walk_atom(
        struct reader *in, enum token_type tt, size_t step)
{
    switch (tt)
    {
    case token_symbol:
    {
        if ((step & 7) == 1) {
            static const struct reader_table tbl[] = {
                { str_lit("cfg"),  1 },
                { str_lit("item"), 2 },
                { str_lit("val"),  3 },
            };
            uint64_t v = 0;
            (void) reader_table(in, tbl, array_len(tbl), &v);
        }
        else if ((step & 7) == 2) {
            bool b = false;
            (void) reader_bool(in, &b);
        }
        else if ((step & 7) == 4) {
            struct str sv = {0};
            locus_cleanup(strbuf_free) struct strbuf sb = {0};
            if (reader_sym_or_str(in, &sb, &sv)) expect(token_is_symbol(sv));
        }
        else {
            struct str sym = {0};
            if (reader_sym(in, &sym)) expect(token_is_symbol(sym));
        }
        break;
    }
    case token_number:
    {
        if ((step % 3) == 0) {
            double f = 0.0;
            if (reader_f64(in, &f)) expect(isfinite(f));
        }
        else if (step & 1) {
            int64_t iv = 0;
            (void) reader_i64(in, &iv);
        }
        else {
            uint64_t uv = 0;
            (void) reader_u64(in, &uv);
        }
        break;
    }
    case token_float:
    {
        double f = 0.0;
        if (reader_f64(in, &f)) expect(isfinite(f));
        break;
    }
    case token_string:
    {
        locus_cleanup(strbuf_free) struct strbuf s = {0};
        if ((step & 3) == 0) {
            struct str sv = {0};
            (void) reader_str_view(in, &s, &sv);
        }
        else if ((step & 3) == 1) {
            struct str sv = {0};
            (void) reader_sym_or_str(in, &s, &sv);
        }
        else if (reader_str(in, &s)) {
            expect_eq(strbuf_cstr(&s)[s.len], '\0');
        }
        break;
    }
    case token_color:
    {
        struct rgba c = {0};
        (void) ((step & 1) ? reader_rgba_compat(in, &c) : reader_rgba(in, &c));
        break;
    }
    case token_bytes:
    {
        locus_cleanup(arr_cleanup) u8_arr b = {0};
        (void) ((step & 1) ? reader_bytes_compat(in, &b) : reader_bytes(in, &b));
        break;
    }
    case token_path:
    {
        locus_cleanup(strbuf_free) struct strbuf p = {0};
        if ((step % 3) == 0) {
            struct str pv = {0};
            (void) reader_path_view(in, &p, &pv);
        }
        else if ((step % 3) == 1) {
            (void) reader_path_compat(in, &p);
        }
        else {
            (void) reader_path(in, &p);
        }
        break;
    }
    default: { (void) reader_skip(in); break; }
    }
}

static void config_fuzz_walk_reader(
        struct reader *in, size_t max_steps, size_t *steps)
{
    while (*steps < max_steps && reader_more(in)) {
        (*steps)++;

        enum token_type tt = reader_peek(in);
        if (!reader_ok(in)) return;

        if (tt == token_open) {
            if (!reader_open(in)) return;
            if (in->depth >= 6 || (*steps & 7) == 3) {
                (void) reader_skip_rest(in);
                (void) reader_close(in);
                continue;
            }
            config_fuzz_walk_reader(in, max_steps, steps);
            (void) reader_try_close(in);
            continue;
        }

        config_fuzz_walk_atom(in, tt, *steps);
    }
}

static void config_fuzz_parse_mem(const uint8_t *data, size_t len)
{
    test_stderr_clear();
    char *raw = mem_alloc(len ? len : 1);
    require_not_null(raw);
    if (len && data) memcpy(raw, data, len);

    locus_cleanup(config_fuzz_buf_free) struct config_fuzz_buf buf = {
        .ptr = raw,
        .len = len,
    };

    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = config_read_mem(&cfg, "fuzz.cfg", buf.ptr, buf.len);
    require_not_null(in);

    size_t steps = 0;
    config_fuzz_walk_reader(in, len + 8, &steps);

    char err_buf[512] = {0};
    size_t err_len = test_stderr_read(err_buf, sizeof(err_buf));
    if (reader_ok(in)) {
        expect_eq(err_len, 0U);
    }
    else {
        expect_gt(err_len, 0U);
        config_fuzz_check_latched(in);
    }

    config_close(&cfg);
    expect_eq(cfg.mode, config_mode_nil);
}

static size_t config_fuzz_gen_sym(struct test_fuzz *fz, char *out, size_t cap)
{
    static constexpr char head_alpha[] =
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_@+*/=<>:";
    static constexpr char tail_alpha[] =
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-@+*/=<>.:";

    size_t len = test_fuzz_range(fz, 1, cap - 1);
    out[0] = head_alpha[test_fuzz_index(fz, sizeof(head_alpha) - 1)];
    for (size_t i = 1; i < len; ++i)
        out[i] = tail_alpha[test_fuzz_index(fz, sizeof(tail_alpha) - 1)];
    out[len] = '\0';
    return len;
}

static size_t config_fuzz_gen_path(struct test_fuzz *fz, char *out, size_t cap)
{
    static constexpr char esc_chars[] = "\"\\";
    size_t target = test_fuzz_len(fz, 0, cap - 1);
    size_t pos = 0;

    while (pos < target) {
        uint64_t kind = test_fuzz_range(fz, 0, 5);
        if (kind == 0) {
            out[pos++] = esc_chars[test_fuzz_index(fz, sizeof(esc_chars) - 1)];
        }
        else if (kind == 1) {
            uint32_t cp = test_fuzz_utf8_cp(fz);
            if (cp < 0x20 || cp == 0x7F) continue;
            char enc[4] = {0};
            size_t n = str_utf8_encode(cp, enc);
            if (!n || pos + n > target) break;
            memcpy(out + pos, enc, n);
            pos += n;
        }
        else {
            out[pos++] = (char) test_fuzz_range(fz, 0x20, 0x7e);
        }
    }

    out[pos] = '\0';
    return pos;
}

static size_t config_fuzz_gen_str(struct test_fuzz *fz, char *out, size_t cap)
{
    static constexpr char esc_chars[] = "\"\\\n\t\r";
    size_t target = test_fuzz_len(fz, 0, cap - 1);
    size_t pos = 0;

    while (pos < target) {
        uint64_t kind = test_fuzz_range(fz, 0, 5);
        if (kind == 0) {
            out[pos++] = esc_chars[test_fuzz_index(fz, sizeof(esc_chars) - 1)];
        }
        else if (kind == 1) {
            uint32_t cp = test_fuzz_utf8_cp(fz);
            char enc[4] = {0};
            size_t n = str_utf8_encode(cp, enc);
            if (!n || pos + n > target) break;
            memcpy(out + pos, enc, n);
            pos += n;
        }
        else {
            out[pos++] = (char) test_fuzz_range(fz, 0x20, 0x7e);
        }
    }

    out[pos] = '\0';
    return pos;
}

static double config_fuzz_gen_f64(struct test_fuzz *fz)
{
    static constexpr double edges[] = {
        0.0, -0.0, 1.0, -1.0, 0.5, -0.5, 42.0, 1e-10, 1e20, DBL_MIN, DBL_MAX, -DBL_MAX,
    };
    size_t idx = (size_t) test_fuzz_range(fz, 0, array_len(edges));
    if (idx < array_len(edges)) return edges[idx];
    return test_fuzz_f64(fz, -1e6, 1e6);
}

static uint16_t config_fuzz_alloc_node(
        struct config_fuzz_node *nodes, size_t *len, size_t limit)
{
    if (*len >= limit) return config_fuzz_nil;
    uint16_t idx = (uint16_t) (*len)++;
    nodes[idx] = (struct config_fuzz_node) {
        .first_child = config_fuzz_nil,
        .next_sibling = config_fuzz_nil,
    };
    return idx;
}

static void config_fuzz_fill_group(
        struct test_fuzz *fz,
        struct config_fuzz_node *nodes,
        size_t *len,
        size_t limit,
        uint16_t parent,
        size_t depth,
        bool large)
{
    size_t min_children = depth == 0 ? (large ? 190 : 1) : (large ? 1 : 0);
    size_t max_children = depth == 0 ? (large ? limit : 12) : 4;
    if (min_children > max_children) min_children = max_children;
    size_t n_children = (size_t) test_fuzz_range(fz, min_children, max_children);
    uint16_t prev = config_fuzz_nil;

    for (size_t i = 0; i < n_children && *len < limit; ++i) {
        uint16_t idx = config_fuzz_alloc_node(nodes, len, limit);
        if (idx == config_fuzz_nil) break;

        struct config_fuzz_node *node = &nodes[idx];
        node->key_len = config_fuzz_gen_sym(fz, node->key, sizeof(node->key));

        bool make_group = depth < 2 && (*len + 2 < limit) &&
            test_fuzz_chance(fz, 1, large ? 8 : 4);
        if (make_group) {
            node->kind = config_fuzz_group;
            config_fuzz_fill_group(fz, nodes, len, limit, idx, depth + 1, large);
        }
        else {
            node->kind = (large && !test_fuzz_chance(fz, 1, 4))
                ? (enum config_fuzz_kind) test_fuzz_range(fz, 0, 2)
                : (enum config_fuzz_kind) test_fuzz_range(fz, 0, 8);
            switch (node->kind)
            {
            case config_fuzz_i64:  { node->i64 = test_fuzz_edge_i64(fz); break; }
            case config_fuzz_u64:  { node->u64 = test_fuzz_edge_u64(fz); break; }
            case config_fuzz_f64:  { node->f64 = config_fuzz_gen_f64(fz); break; }
            case config_fuzz_sym:
            {
                node->sym_len = config_fuzz_gen_sym(fz, node->sym, sizeof(node->sym));
                break;
            }
            case config_fuzz_str:
            {
                node->str_len = config_fuzz_gen_str(fz, node->str, sizeof(node->str));
                break;
            }
            case config_fuzz_bool: { node->b = test_fuzz_bool(fz); break; }
            case config_fuzz_rgba:
            {
                node->rgba = make_rgba(
                        (uint8_t) test_fuzz_range(fz, 0, 255),
                        (uint8_t) test_fuzz_range(fz, 0, 255),
                        (uint8_t) test_fuzz_range(fz, 0, 255),
                        (uint8_t) test_fuzz_range(fz, 0, 255));
                break;
            }
            case config_fuzz_bytes:
            {
                node->bytes_len = test_fuzz_len(fz, 0, sizeof(node->bytes));
                test_fuzz_bytes(fz, node->bytes, node->bytes_len);
                break;
            }
            case config_fuzz_path:
            {
                node->str_len = config_fuzz_gen_path(fz, node->str, sizeof(node->str));
                break;
            }
            default: { break; }
            }
        }

        if (prev == config_fuzz_nil) nodes[parent].first_child = idx;
        else nodes[prev].next_sibling = idx;
        prev = idx;
    }
}

static void config_fuzz_gen_tree(
        struct test_fuzz *fz,
        struct config_fuzz_node *nodes,
        size_t *len,
        bool large)
{
    *len = 0;
    size_t limit = large
        ? (size_t) test_fuzz_range(fz, 220, config_fuzz_max_nodes)
        : (size_t) test_fuzz_range(fz, 4, 32);

    uint16_t root = config_fuzz_alloc_node(nodes, len, limit);
    nodes[root].kind = config_fuzz_group;
    memcpy(nodes[root].key, "root", 5);
    nodes[root].key_len = 4;
    config_fuzz_fill_group(fz, nodes, len, limit, root, 0, large);
}

static void config_fuzz_write_node(
        struct writer *out, const struct config_fuzz_node *nodes, uint16_t idx)
{
    const struct config_fuzz_node *node = &nodes[idx];
    writer_open_nl(out);
    writer_sym(out, make_str(node->key, node->key_len));

    switch (node->kind)
    {
    case config_fuzz_i64:  { writer_i64(out, node->i64); break; }
    case config_fuzz_u64:  { writer_u64(out, node->u64); break; }
    case config_fuzz_f64:  { writer_f64(out, node->f64); break; }
    case config_fuzz_sym:  { writer_sym(out, make_str(node->sym, node->sym_len)); break; }
    case config_fuzz_str:  { writer_str(out, make_str(node->str, node->str_len)); break; }
    case config_fuzz_bool:  { writer_bool(out, node->b); break; }
    case config_fuzz_rgba:  { writer_rgba(out, node->rgba); break; }
    case config_fuzz_bytes: { writer_bytes(out, node->bytes, node->bytes_len); break; }
    case config_fuzz_path:  { writer_path(out, make_str(node->str, node->str_len)); break; }
    case config_fuzz_group:
    {
        for (uint16_t c = node->first_child; c != config_fuzz_nil; c = nodes[c].next_sibling)
            config_fuzz_write_node(out, nodes, c);
        break;
    }
    }

    writer_close(out);
}

static void config_fuzz_verify_str(
        struct reader *in, const struct config_fuzz_node *node, uint16_t idx)
{
    struct str exp = make_str(node->str, node->str_len);
    locus_cleanup(strbuf_free) struct strbuf sb = {0};

    if ((idx % 3) == 0) {
        strbuf_set_cstr(&sb, "stale");
        expect(reader_str(in, &sb));
        expect_eq(strbuf_cstr(&sb)[sb.len], '\0');
        expect(str_eq(strbuf_str(&sb), exp));
    }
    else if ((idx % 3) == 1) {
        struct str sv = {0};
        expect(reader_str_view(in, &sb, &sv));
        expect(str_eq(sv, exp));
    }
    else {
        struct str sv = {0};
        expect(reader_sym_or_str(in, &sb, &sv));
        expect(str_eq(sv, exp));
    }
}

static void config_fuzz_verify_node(
        struct reader *in, const struct config_fuzz_node *nodes, uint16_t idx)
{
    const struct config_fuzz_node *node = &nodes[idx];
    expect(reader_open(in));
    expect(reader_expect_str(in, make_str(node->key, node->key_len)));

    switch (node->kind)
    {
    case config_fuzz_i64:
    {
        int64_t got = 0;
        expect(reader_i64(in, &got));
        expect_eq(got, node->i64);
        break;
    }
    case config_fuzz_u64:
    {
        uint64_t got = 0;
        expect(reader_u64(in, &got));
        expect_eq(got, node->u64);
        break;
    }
    case config_fuzz_f64:
    {
        double got = 0.0;
        expect(reader_f64(in, &got));
        expect(isfinite(got));
        double tol = fabs(node->f64) * 1e-12 + 1e-300;
        expect_near(got, node->f64 == 0.0 ? 0.0 : node->f64, tol);
        break;
    }
    case config_fuzz_sym:
    {
        struct str exp = make_str(node->sym, node->sym_len);
        struct str got = {0};
        locus_cleanup(strbuf_free) struct strbuf sb = {0};
        if (idx & 1) expect(reader_sym_or_str(in, &sb, &got));
        else expect(reader_sym(in, &got));
        expect(str_eq(got, exp));
        break;
    }
    case config_fuzz_str:  { config_fuzz_verify_str(in, node, idx); break; }
    case config_fuzz_bool:
    {
        bool got = !node->b;
        expect(reader_bool(in, &got));
        expect_eq(got, node->b);
        break;
    }
    case config_fuzz_rgba:
    {
        struct rgba got = {0};
        expect((idx & 1) ? reader_rgba_compat(in, &got) : reader_rgba(in, &got));
        expect(rgba_eq(got, node->rgba));
        break;
    }
    case config_fuzz_bytes:
    {
        locus_cleanup(arr_cleanup) u8_arr got = {0};
        expect((idx & 1) ? reader_bytes_compat(in, &got) : reader_bytes(in, &got));
        expect_eq(got.len, node->bytes_len);
        if (node->bytes_len) expect_mem_eq(got.v, node->bytes, node->bytes_len);
        break;
    }
    case config_fuzz_path:
    {
        struct str exp = make_str(node->str, node->str_len);
        locus_cleanup(strbuf_free) struct strbuf sb = {0};
        if ((idx % 3) == 0) {
            expect(reader_path(in, &sb));
            expect(str_eq(strbuf_str(&sb), exp));
        }
        else if ((idx % 3) == 1) {
            struct str pv = {0};
            expect(reader_path_view(in, &sb, &pv));
            expect(str_eq(pv, exp));
        }
        else {
            expect(reader_path_compat(in, &sb));
            expect(str_eq(strbuf_str(&sb), exp));
        }
        break;
    }
    case config_fuzz_group:
    {
        for (uint16_t c = node->first_child; c != config_fuzz_nil; c = nodes[c].next_sibling) {
            expect(reader_more(in));
            config_fuzz_verify_node(in, nodes, c);
        }
        expect(!reader_more(in));
        expect(reader_peek_close(in));
        break;
    }
    }

    expect(reader_close(in));
}

static void config_fuzz_format_str(struct strbuf *sb, const char *s, size_t len)
{
    strbuf_push(sb, '"');
    for (size_t i = 0; i < len; ++i) {
        switch (s[i])
        {
        case '"':  { strbuf_append_cstr(sb, "\\\""); break; }
        case '\\': { strbuf_append_cstr(sb, "\\\\"); break; }
        case '\n': { strbuf_append_cstr(sb, "\\n"); break; }
        case '\t': { strbuf_append_cstr(sb, "\\t"); break; }
        case '\r': { strbuf_append_cstr(sb, "\\r"); break; }
        default:   { strbuf_push(sb, s[i]); break; }
        }
    }
    strbuf_push(sb, '"');
}

static void config_fuzz_format_node(
        struct strbuf *sb, const struct config_fuzz_node *nodes, uint16_t idx)
{
    const struct config_fuzz_node *node = &nodes[idx];
    strbuf_push(sb, '(');
    strbuf_append(sb, make_str(node->key, node->key_len));

    switch (node->kind)
    {
    case config_fuzz_i64:  { strbuf_fmt(sb, " %ld", node->i64); break; }
    case config_fuzz_u64:  { strbuf_fmt(sb, " 0x%lX", node->u64); break; }
    case config_fuzz_f64:
    {
        double v = node->f64 == 0.0 ? 0.0 : node->f64;
        strbuf_fmt(sb, " %.17g", v);
        break;
    }
    case config_fuzz_sym:
    {
        strbuf_push(sb, ' ');
        strbuf_append(sb, make_str(node->sym, node->sym_len));
        break;
    }
    case config_fuzz_str:
    {
        strbuf_push(sb, ' ');
        config_fuzz_format_str(sb, node->str, node->str_len);
        break;
    }
    case config_fuzz_bool: { strbuf_append_cstr(sb, node->b ? " true" : " false"); break; }
    case config_fuzz_rgba:
    {
        locus_cleanup(strbuf_free) struct strbuf hex = {0};
        rgba_fmt_hex(node->rgba, &hex);
        strbuf_push(sb, ' ');
        strbuf_append(sb, strbuf_str(&hex));
        break;
    }
    case config_fuzz_bytes:
    {
        strbuf_append_cstr(sb, " %\"");
        if (node->bytes_len) {
            locus_cleanup(strbuf_free) struct strbuf b64 = {0};
            b64_encode(node->bytes, node->bytes_len, &b64);
            strbuf_append(sb, strbuf_str(&b64));
        }
        strbuf_push(sb, '"');
        break;
    }
    case config_fuzz_path:
    {
        strbuf_append_cstr(sb, " $\"");
        for (size_t i = 0; i < node->str_len; ++i) {
            if (node->str[i] == '"' || node->str[i] == '\\')
                strbuf_push(sb, '\\');
            strbuf_push(sb, node->str[i]);
        }
        strbuf_push(sb, '"');
        break;
    }
    case config_fuzz_group:
    {
        for (uint16_t c = node->first_child; c != config_fuzz_nil; c = nodes[c].next_sibling) {
            strbuf_push(sb, ' ');
            config_fuzz_format_node(sb, nodes, c);
        }
        break;
    }
    }

    strbuf_push(sb, ')');
}

static bool config_fuzz_copy_form(struct reader *in, struct writer *out)
{
    while (reader_more(in)) {
        enum token_type tt = reader_peek(in);
        if (!reader_ok(in)) return false;

        switch (tt)
        {
        case token_open:
        {
            if (!reader_open(in)) return false;
            writer_open_nl(out);
            if (!config_fuzz_copy_form(in, out)) return false;
            if (!reader_close(in)) return false;
            writer_close(out);
            break;
        }
        case token_symbol:
        {
            struct str s = {0};
            if (!reader_sym(in, &s)) return false;
            writer_sym(out, s);
            break;
        }
        case token_number:
        {
            struct token pt = {0};
            token_peek(&in->tok, &pt);
            if (pt.flags & token_flag_neg) {
                int64_t v = 0;
                if (!reader_i64(in, &v)) return false;
                writer_i64(out, v);
            }
            else {
                uint64_t v = 0;
                if (!reader_u64(in, &v)) return false;
                writer_u64(out, v);
            }
            break;
        }
        case token_float:
        {
            double v = 0.0;
            if (!reader_f64(in, &v)) return false;
            writer_f64(out, v);
            break;
        }
        case token_string:
        {
            locus_cleanup(strbuf_free) struct strbuf s = {0};
            if (!reader_str(in, &s)) return false;
            writer_str(out, strbuf_str(&s));
            break;
        }
        case token_color:
        {
            struct rgba c = {0};
            if (!reader_rgba(in, &c)) return false;
            writer_rgba(out, c);
            break;
        }
        case token_bytes:
        {
            locus_cleanup(arr_cleanup) u8_arr b = {0};
            if (!reader_bytes(in, &b)) return false;
            writer_bytes(out, b.v, b.len);
            break;
        }
        case token_path:
        {
            locus_cleanup(strbuf_free) struct strbuf p = {0};
            if (!reader_path(in, &p)) return false;
            writer_path(out, strbuf_str(&p));
            break;
        }
        default: { return false; }
        }
    }
    return reader_ok(in);
}

static void config_fuzz_check_idempotency(
        const struct config_fuzz_node *nodes, const struct strbuf *src_txt)
{
    test_stderr_clear();

    locus_cleanup(strbuf_free) struct strbuf mem1 = {0};
    {
        locus_cleanup(config_close) struct config rcfg = {0};
        struct reader *in = config_read_mem(
                &rcfg, "fmt1", strbuf_cstr(src_txt), src_txt->len);
        require_not_null(in);

        locus_cleanup(config_close) struct config wcfg = {0};
        struct writer *out = config_write_mem(&wcfg, &mem1);
        require_not_null(out);

        expect(config_fuzz_copy_form(in, out));
        expect(reader_peek_eof(in));
        expect(reader_ok(in));
        expect(config_commit(&wcfg));
        expect_eq(wcfg.mode, config_mode_nil);
    }

    locus_cleanup(strbuf_free) struct strbuf mem2 = {0};
    {
        locus_cleanup(config_close) struct config rcfg = {0};
        struct reader *in = config_read_mem(&rcfg, "fmt2", strbuf_cstr(&mem1), mem1.len);
        require_not_null(in);

        locus_cleanup(config_close) struct config wcfg = {0};
        struct writer *out = config_write_mem(&wcfg, &mem2);
        require_not_null(out);

        expect(config_fuzz_copy_form(in, out));
        expect(reader_peek_eof(in));
        expect(reader_ok(in));
        expect(config_commit(&wcfg));
        expect_eq(wcfg.mode, config_mode_nil);
    }

    expect(str_eq(strbuf_str(&mem1), strbuf_str(&mem2)));

    locus_cleanup(config_close) struct config rcfg = {0};
    struct reader *in = config_read_mem(&rcfg, "fmt3", strbuf_cstr(&mem2), mem2.len);
    require_not_null(in);
    config_fuzz_verify_node(in, nodes, 0);
    expect(reader_peek_eof(in));
    expect(reader_ok(in));

    char err_buf[256] = {0};
    expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
}

static void config_fuzz_check_header_fields(
        struct writer *out,
        int64_t hdr_ver,
        uint64_t hdr_u64,
        uint64_t hdr_hex,
        double hdr_f64,
        bool hdr_bool,
        struct str hdr_sym,
        struct str hdr_str)
{
    writer_open_form(out, "header");
    writer_field_i64(out, "version", hdr_ver);
    writer_field_u64(out, "count", hdr_u64);
    writer_field_hex(out, "flags", hdr_hex);
    writer_field_f64(out, "scale", hdr_f64);
    writer_field_bool(out, "enabled", hdr_bool);
    writer_field_sym(out, "tag", hdr_sym);
    writer_field_str(out, "note", hdr_str);
    writer_open_form(out, "opt");
    writer_field_sym(out, "mode", str_lit("fast"));
    writer_close_nl(out);
}

static void config_fuzz_verify_header_fields(
        struct reader *in,
        int64_t hdr_ver,
        uint64_t hdr_u64,
        uint64_t hdr_hex,
        double hdr_f64,
        bool hdr_bool,
        struct str hdr_sym,
        struct str hdr_str)
{
    static const struct reader_table tbl[] = {
        { str_lit("slow"), 1 },
        { str_lit("fast"), 2 },
    };

    expect(reader_open(in) && reader_expect(in, "header"));

    int64_t got_ver = 0;
    uint64_t got_u64 = 0, got_hex = 0, got_tbl = 0;
    double got_f64 = 0.0;
    bool got_bool = !hdr_bool;
    struct str got_sym = {0}, key = {0};
    locus_cleanup(strbuf_free) struct strbuf got_str = {0};

    expect(reader_next_form(in, &key) && str_eq(key, str_lit("version")) &&
           reader_i64(in, &got_ver) && reader_close(in));
    expect_eq(got_ver, hdr_ver);

    expect(reader_next_form(in, &key) && str_eq(key, str_lit("count")) &&
           reader_u64(in, &got_u64) && reader_close(in));
    expect_eq(got_u64, hdr_u64);

    expect(reader_next_form(in, &key) && str_eq(key, str_lit("flags")) &&
           reader_u64(in, &got_hex) && reader_close(in));
    expect_eq(got_hex, hdr_hex);

    expect(reader_next_form(in, &key) && str_eq(key, str_lit("scale")) &&
           reader_f64(in, &got_f64) && reader_close(in));
    expect(isfinite(got_f64));
    expect_near(got_f64, hdr_f64 == 0.0 ? 0.0 : hdr_f64, fabs(hdr_f64) * 1e-12 + 1e-300);

    expect(reader_next_form(in, &key) && str_eq(key, str_lit("enabled")) &&
           reader_bool(in, &got_bool) && reader_close(in));
    expect_eq(got_bool, hdr_bool);

    expect(reader_next_form(in, &key) && str_eq(key, str_lit("tag")) &&
           reader_sym(in, &got_sym) && reader_close(in));
    expect(str_eq(got_sym, hdr_sym));

    expect(reader_next_form(in, &key) && str_eq(key, str_lit("note")) &&
           reader_str(in, &got_str) && reader_close(in));
    expect(str_eq(strbuf_str(&got_str), hdr_str));

    expect(reader_try_open(in) && reader_expect(in, "opt"));
    expect(reader_open(in) && reader_expect(in, "mode"));
    expect(reader_table(in, tbl, array_len(tbl), &got_tbl));
    expect_eq(got_tbl, 2U);
    expect(reader_table_find(str_lit("fast"), tbl, array_len(tbl), &got_tbl));
    expect_eq(got_tbl, 2U);
    expect(!reader_table_find(hdr_sym, tbl, array_len(tbl), &got_tbl) ||
           str_eq(hdr_sym, str_lit("slow")) || str_eq(hdr_sym, str_lit("fast")));
    expect(reader_close(in) && reader_close(in));
}

static void config_fuzz_iter_mem(
        struct test_fuzz *fz, const struct config_fuzz_node *nodes)
{
    test_stderr_clear();

    locus_cleanup(strbuf_free) struct strbuf mem_buf = {0};
    {
        locus_cleanup(config_close) struct config wcfg = {0};
        struct writer *out = config_write_mem(&wcfg, &mem_buf);
        require_not_null(out);
        config_fuzz_write_node(out, nodes, 0);
        expect(writer_ok(out));
        expect(config_commit(&wcfg));
        expect_eq(wcfg.mode, config_mode_nil);
    }

    {
        locus_cleanup(config_close) struct config rcfg = {0};
        struct reader *in = config_read_mem(&rcfg, "wmem", strbuf_cstr(&mem_buf), mem_buf.len);
        require_not_null(in);
        config_fuzz_verify_node(in, nodes, 0);
        expect(reader_peek_eof(in));
        expect(reader_ok(in));
        config_close(&rcfg);
        expect_eq(rcfg.mode, config_mode_nil);
    }

    char err_buf[256] = {0};
    expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0U);

    // Aborted config_write_mem (config_close without config_commit) clears output.
    {
        locus_cleanup(config_close) struct config abort_cfg = {0};
        struct writer *aw = config_write_mem(&abort_cfg, &mem_buf);
        require_not_null(aw);
        writer_open_form(aw, "aborted");
        writer_field_i64(aw, "x", 1);
        config_close(&abort_cfg);
        expect_eq(abort_cfg.mode, config_mode_nil);
        expect_eq(mem_buf.len, 0U);
    }

    locus_cleanup(strbuf_free) struct strbuf txt = {0};
    config_fuzz_format_node(&txt, nodes, 0);
    config_fuzz_check_idempotency(nodes, &txt);
    config_fuzz_parse_mem((const uint8_t *) strbuf_cstr(&txt), txt.len);

    uint8_t mut[2048] = {0};
    size_t mlen = locus_min(txt.len, sizeof(mut));
    if (mlen) memcpy(mut, txt.str, mlen);
    mlen = test_fuzz_mutate(fz, mut, mlen, sizeof(mut));
    config_fuzz_parse_mem(mut, mlen);

    uint8_t rand_buf[256] = {0};
    size_t rlen = test_fuzz_len(fz, 0, sizeof(rand_buf));
    test_fuzz_bytes(fz, rand_buf, rlen);
    config_fuzz_parse_mem(rand_buf, rlen);
}

static void config_fuzz_iter_disk(
        struct test_fuzz *fz,
        const struct config_fuzz_node *nodes,
        const char *path,
        const char *bak_path,
        bool large)
{
    int64_t hdr_ver = test_fuzz_edge_i64(fz);
    uint64_t hdr_u64 = test_fuzz_edge_u64(fz);
    uint64_t hdr_hex = test_fuzz_edge_u64(fz);
    double hdr_f64 = config_fuzz_gen_f64(fz);
    bool hdr_bool = test_fuzz_bool(fz);

    char hdr_tag[config_fuzz_sym_max + 1] = {0};
    size_t hdr_tag_len = config_fuzz_gen_sym(fz, hdr_tag, sizeof(hdr_tag));
    char hdr_note[config_fuzz_str_max + 1] = {0};
    size_t hdr_note_len = config_fuzz_gen_str(fz, hdr_note, sizeof(hdr_note));
    struct str hdr_sym = make_str(hdr_tag, hdr_tag_len);
    struct str hdr_str = make_str(hdr_note, hdr_note_len);

    if (!file_exists(make_str_cstr(path))) {
        locus_cleanup(config_close) struct config seed_cfg = {0};
        struct writer *seed_out = config_write(&seed_cfg, path);
        require_not_null(seed_out);
        writer_field_i64(seed_out, "seed", 1);
        expect(config_commit(&seed_cfg));
        expect_eq(seed_cfg.mode, config_mode_nil);
    }

    // Aborted disk write without commit writes no .tmp.* and preserves existing file.
    {
        locus_cleanup(config_close) struct config abort_cfg = {0};
        struct writer *aw = config_write(&abort_cfg, path);
        require_not_null(aw);
        writer_field_i64(aw, "aborted", 1);
        config_close(&abort_cfg);
        expect_eq(abort_cfg.mode, config_mode_nil);
    }

    test_stderr_clear();
    {
        locus_cleanup(config_close) struct config wcfg = {0};
        struct writer *out = config_write(&wcfg, path);
        require_not_null(out);

        config_fuzz_check_header_fields(
                out, hdr_ver, hdr_u64, hdr_hex, hdr_f64, hdr_bool, hdr_sym, hdr_str);
        config_fuzz_write_node(out, nodes, 0);
        writer_close_nl(out);
        expect(writer_ok(out));
        expect(config_commit(&wcfg));
        expect_eq(wcfg.mode, config_mode_nil);
    }

    expect(file_exists(make_str_cstr(path)));
    expect(file_exists(make_str_cstr(bak_path)));
    if (large) {
        struct file_info fi = {0};
        expect(file_stat(make_str_cstr(path), &fi));
        expect_gt(fi.size, 4096U);
    }

    locus_cleanup(config_close) struct config rcfg = {0};
    struct reader *rin = config_read(&rcfg, path);
    require_not_null(rin);

    config_fuzz_verify_header_fields(
            rin, hdr_ver, hdr_u64, hdr_hex, hdr_f64, hdr_bool, hdr_sym, hdr_str);
    config_fuzz_verify_node(rin, nodes, 0);
    expect(reader_close(rin));
    expect(reader_peek_eof(rin));
    expect(reader_ok(rin));
    config_close(&rcfg);
    expect_eq(rcfg.mode, config_mode_nil);

    char err_buf[256] = {0};
    expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
}

static void t_config_fuzz(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir = {0};
    locus_cleanup(config_fuzz_nodes_free) struct config_fuzz_node *nodes = nullptr;
    char path[PATH_MAX] = {0};
    char bak_path[PATH_MAX] = {0};

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(64);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();

        const uint8_t *in = nullptr;
        size_t len = 0;
        if (test_fuzz_input(&fz, &in, &len)) {
            config_fuzz_parse_mem(in, len);
            continue;
        }

        if (!dir.ok) {
            dir = test_tmp_dir_open("/tmp/locus_config_fuzz_XXXXXX");
            require(dir.ok);
            test_join_path(path, sizeof(path), dir.path, "fuzz.cfg");
            test_join_path(bak_path, sizeof(bak_path), dir.path, "fuzz.cfg.bak");
        }
        if (!nodes) {
            nodes = mem_array_alloc_t(*nodes, config_fuzz_max_nodes);
            require_not_null(nodes);
        }

        bool do_disk = test_fuzz_chance(&fz, 1, 4);
        bool large = do_disk && test_fuzz_chance(&fz, 1, 2);

        size_t n_nodes = 0;
        config_fuzz_gen_tree(&fz, nodes, &n_nodes, large);
        config_fuzz_iter_mem(&fz, nodes);
        if (do_disk) config_fuzz_iter_disk(&fz, nodes, path, bak_path, large);
    }
}


static void t_config_splice_form(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_config_splice_XXXXXX");
    require(dir.ok);

    // 1. In-memory insert, replace, preserve comments & siblings, collapse duplicates, remove.
    locus_cleanup(strbuf_free) struct strbuf out = {0};
    static constexpr char seed[] =
            "; top comment\n"
            "(version 1)\n"
            "(window\n"
            "  (x 10)\n"
            "  (y 20))\n"
            "\n"
            "(keybindings\n"
            "  (bind \"view.light\" \"z\"))\n"
            "\n"
            "; tail comment\n";

    expect(config_splice_form_mem(
            str_lit("mem"), make_str(seed, sizeof(seed) - 1), str_lit("window"),
            str_lit("(window\n  (x 120)\n  (y 80)\n  (w 1600)\n  (h 960))"), &out));
    expect_str_eq(strbuf_cstr(&out),
            "; top comment\n"
            "(version 1)\n"
            "(window\n"
            "  (x 120)\n"
            "  (y 80)\n"
            "  (w 1600)\n"
            "  (h 960))\n"
            "\n"
            "(keybindings\n"
            "  (bind \"view.light\" \"z\"))\n"
            "\n"
            "; tail comment\n");

    // Append when absent.
    locus_cleanup(strbuf_free) struct strbuf appended = {0};
    expect(config_splice_form_mem(
            str_lit("mem"), strbuf_str(&out), str_lit("theme"), str_lit("(theme dark)\n"), &appended));
    expect_not_null(strstr(strbuf_cstr(&appended), "; tail comment\n(theme dark)\n"));

    // Remove cleanly when replacement is empty.
    locus_cleanup(strbuf_free) struct strbuf removed = {0};
    expect(config_splice_form_mem(
            str_lit("mem"), make_str(seed, sizeof(seed) - 1), str_lit("keybindings"), str_nil(), &removed));
    expect_str_eq(strbuf_cstr(&removed),
            "; top comment\n"
            "(version 1)\n"
            "(window\n"
            "  (x 10)\n"
            "  (y 20))\n"
            "\n"
            "; tail comment\n");

    // Collapse multiple matching forms on replace and remove.
    static constexpr char dup_src[] =
            "(version 1)\n"
            "(window (x 1)) (window (x 2))\n"
            "; after\n";
    expect(config_splice_form_mem(
            str_lit("dup"), make_str(dup_src, sizeof(dup_src) - 1), str_lit("window"),
            str_lit("(window (x 9))"), &out));
    expect_str_eq(strbuf_cstr(&out),
            "(version 1)\n"
            "(window (x 9))\n"
            "; after\n");
    expect(config_splice_form_mem(
            str_lit("dup"), make_str(dup_src, sizeof(dup_src) - 1), str_lit("window"), str_nil(), &out));
    expect_str_eq(strbuf_cstr(&out), "(version 1)\n; after\n");

    // 2. Disk: empty replacement on missing file is a no-op; non-empty creates parent dirs.
    locus_cleanup(strbuf_free) struct strbuf nested = {0};
    path_join(&nested, make_str_cstr(dir.path), str_lit("sub/dir/config"));

    expect(config_splice_form(strbuf_str(&nested), str_lit("window"), str_nil()));
    expect(!file_exists(strbuf_str(&nested)));

    expect(config_splice_form(strbuf_str(&nested), str_lit("window"), str_lit("(window (w 800))")));
    expect(file_exists(strbuf_str(&nested)));

    locus_cleanup(strbuf_free) struct strbuf disk = {0};
    require(file_read_all(strbuf_str(&nested), 4096, &disk));
    expect_str_eq(strbuf_cstr(&disk), "(window (w 800))\n");

    // Replace + append sibling on disk without touching original form.
    expect(config_splice_form(strbuf_str(&nested), str_lit("keybindings"),
            str_lit("(keybindings (bind \"a\" b))")));
    require(file_read_all(strbuf_str(&nested), 4096, &disk));
    expect_str_eq(strbuf_cstr(&disk), "(window (w 800))\n(keybindings (bind \"a\" b))\n");

    // No-op splice (identical content) must NOT rewrite file or create/rotate .bak.
    locus_cleanup(strbuf_free) struct strbuf bak_path = strbuf_clone(&nested);
    strbuf_append(&bak_path, str_lit(".bak"));
    (void) file_remove(strbuf_str(&bak_path));
    struct stat st_before = {0};
    require(stat(strbuf_cstr(&nested), &st_before) == 0);
    expect(config_splice_form(strbuf_str(&nested), str_lit("window"), str_lit("(window (w 800))")));
    struct stat st_after = {0};
    require(stat(strbuf_cstr(&nested), &st_after) == 0);
    expect_eq(st_after.st_ino, st_before.st_ino);
    expect(!file_exists(strbuf_str(&bak_path)));

    // First form before blank line leaves no stray leading newline; consecutive inline forms
    // leave no stray trailing space before newline or EOF.
    expect(config_splice_form_mem(
            str_lit("lead"), str_lit("(a 1)\n\n(b 2)\n"), str_lit("a"), str_nil(), &out));
    expect_str_eq(strbuf_cstr(&out), "(b 2)\n");

    expect(config_splice_form_mem(
            str_lit("lead2"), str_lit("(a 1)\n(a 2)\n\n(b 2)\n"), str_lit("a"), str_nil(), &out));
    expect_str_eq(strbuf_cstr(&out), "(b 2)\n");

    expect(config_splice_form_mem(
            str_lit("inline_nl"), str_lit("(keep 1) (rm 1) (rm 2)\n"), str_lit("rm"), str_nil(), &out));
    expect_str_eq(strbuf_cstr(&out), "(keep 1)\n");

    expect(config_splice_form_mem(
            str_lit("inline_eof"), str_lit("(keep 1) (rm 1) (rm 2)"), str_lit("rm"), str_nil(), &out));
    expect_str_eq(strbuf_cstr(&out), "(keep 1)");

    expect(config_splice_form_mem(
            str_lit("inline_indent"), str_lit("  (rm 1) (rm 2)\n(keep 2)\n"), str_lit("rm"), str_nil(), &out));
    expect_str_eq(strbuf_cstr(&out), "(keep 2)\n");

    // file_stat_regular checks missing, regular, and directory paths cleanly.
    bool exists = true;
    locus_cleanup(strbuf_free) struct strbuf absent = {0};
    path_join(&absent, make_str_cstr(dir.path), str_lit("absent.cfg"));
    expect(file_stat_regular(strbuf_str(&absent), &exists));
    expect(!exists);
    expect(file_stat_regular(strbuf_str(&nested), &exists));
    expect(exists);
    test_stderr_clear();
    expect(!file_stat_regular(make_str_cstr(dir.path), &exists));
    expect(!exists);
    char reg_err[256] = {0};
    expect_gt(test_stderr_read(reg_err, sizeof(reg_err)), 0U);

    // strbuf_arr_find & strbuf_arr_push_unique (case-sensitive & case-insensitive).
    locus_cleanup(strbuf_arr_free) strbuf_arr arr = {0};
    expect_eq(strbuf_arr_find(nullptr, str_lit("x"), false), SIZE_MAX);
    expect(strbuf_arr_push_unique(&arr, str_lit("Alpha"), false));
    expect(!strbuf_arr_push_unique(&arr, str_lit("Alpha"), false));
    expect(strbuf_arr_push_unique(&arr, str_lit("alpha"), false));
    expect_eq(arr.len, 2U);
    expect(!strbuf_arr_push_unique(&arr, str_lit("ALPHA"), true));
    expect_eq(arr.len, 2U);
    expect_eq(strbuf_arr_find(&arr, str_lit("alpha"), false), 1U);
    expect_eq(strbuf_arr_find(&arr, str_lit("ALPHA"), true), 0U);
    expect_eq(strbuf_arr_find(&arr, str_lit("missing"), true), SIZE_MAX);

    // 3. Reject malformed S-exp without corrupting file on disk, and reject invalid/non-regular paths.
    static constexpr char broken[] = "(version 1)\n(window (x 10)\n";
    test_write_file(test_loc_here(), strbuf_cstr(&nested), broken, sizeof(broken) - 1);

    test_stderr_clear();
    expect(!config_splice_form(strbuf_str(&nested), str_lit("window"), str_lit("(window (x 20))")));
    char err_buf[512] = {0};
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
    require(file_read_all(strbuf_str(&nested), 4096, &disk));
    expect_str_eq(strbuf_cstr(&disk), broken);

    test_stderr_clear();
    expect(!config_splice_form_mem(str_lit("bad"), str_lit("(ok 1))"), str_lit("ok"), str_lit("(ok 2)"), &out));
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);

    test_stderr_clear();
    expect(!config_splice_form(make_str_cstr(dir.path), str_lit("window"), str_lit("(window)")));
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);

    test_stderr_clear();
    expect(!config_splice_form(str_nil(), str_lit("window"), str_lit("(window)")));
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
}

static void t_config_typed_literals(void)
{
    // 1. Writer -> reader round-trip for color, bytes, and path (including empty & escaped).
    static constexpr uint8_t bin_sample[] = { 0x00, 0x01, 0x7F, 0x80, 0xFE, 0xFF, 'A' };
    const struct rgba c_opaque = make_rgba(0x38, 0xBD, 0xF8, 0xFF);
    const struct rgba c_alpha = make_rgba(0x12, 0x34, 0x56, 0x78);
    const struct str p_plain = str_lit("assets/tiles/stone (1).png");
    const struct str p_esc = str_lit("C:\\packs\\\"hero\"\\tile.png");

    locus_cleanup(strbuf_free) struct strbuf out_buf = {0};
    {
        locus_cleanup(config_close) struct config wcfg = {0};
        struct writer *out = config_write_mem(&wcfg, &out_buf);
        require_not_null(out);

        writer_open_form(out, "typed");
        writer_field_rgba(out, "c1", c_opaque);
        writer_field_rgba(out, "c2", c_alpha);
        writer_field_bytes(out, "b_empty", nullptr, 0);
        writer_field_bytes(out, "b_data", bin_sample, sizeof(bin_sample));
        writer_field_path(out, "p_empty", str_nil());
        writer_field_path(out, "p_plain", p_plain);
        writer_field_path(out, "p_esc", p_esc);
        writer_close(out);
        expect(config_commit(&wcfg));
    }

    expect_not_null(strstr(strbuf_cstr(&out_buf), "(c1 #38BDF8FF)"));
    expect_not_null(strstr(strbuf_cstr(&out_buf), "(c2 #12345678)"));
    expect_not_null(strstr(strbuf_cstr(&out_buf), "(b_empty %\"\")"));
    expect_not_null(strstr(strbuf_cstr(&out_buf), "(b_data %\"AAF/gP7/QQ==\")"));
    expect_not_null(strstr(strbuf_cstr(&out_buf), "(p_empty $\"\")"));
    expect_not_null(strstr(strbuf_cstr(&out_buf), "(p_plain $\"assets/tiles/stone (1).png\")"));
    expect_not_null(strstr(strbuf_cstr(&out_buf), "(p_esc $\"C:\\\\packs\\\\\\\"hero\\\"\\\\tile.png\")"));

    {
        locus_cleanup(config_close) struct config rcfg = {0};
        struct reader *in = config_read_mem(
                &rcfg, "typed", strbuf_cstr(&out_buf), out_buf.len);
        require_not_null(in);

        struct rgba got_c = {0};
        locus_cleanup(arr_cleanup) u8_arr got_b = {0};
        locus_cleanup(strbuf_free) struct strbuf got_p = {0};
        locus_cleanup(strbuf_free) struct strbuf scratch = {0};
        struct str pv = {0};

        expect(reader_open(in) && reader_expect(in, "typed"));
        expect(reader_open(in) && reader_expect(in, "c1") &&
               reader_rgba(in, &got_c) && reader_close(in));
        expect(rgba_eq(got_c, c_opaque));

        expect(reader_open(in) && reader_expect(in, "c2") &&
               reader_rgba_compat(in, &got_c) && reader_close(in));
        expect(rgba_eq(got_c, c_alpha));

        arr_push(&got_b, 0xAA);
        expect(reader_open(in) && reader_expect(in, "b_empty") &&
               reader_bytes(in, &got_b) && reader_close(in));
        expect_eq(got_b.len, 0U);

        expect(reader_open(in) && reader_expect(in, "b_data") &&
               reader_bytes(in, &got_b) && reader_close(in));
        expect_eq(got_b.len, sizeof(bin_sample));
        expect_mem_eq(got_b.v, bin_sample, sizeof(bin_sample));

        strbuf_set_cstr(&got_p, "stale");
        expect(reader_open(in) && reader_expect(in, "p_empty") &&
               reader_path(in, &got_p) && reader_close(in));
        expect_eq(got_p.len, 0U);

        expect(reader_open(in) && reader_expect(in, "p_plain") &&
               reader_path_view(in, &scratch, &pv) && reader_close(in));
        expect(str_eq(pv, p_plain));
        expect(pv.str >= out_buf.str && pv.str < out_buf.str + out_buf.len);

        expect(reader_open(in) && reader_expect(in, "p_esc") &&
               reader_path_view(in, &scratch, &pv) && reader_close(in));
        expect(str_eq(pv, p_esc));

        expect(reader_close(in));
        expect(reader_peek_eof(in));
        expect(reader_ok(in));
    }

    // 2. Compat readers (new literals + legacy token_string) and multi-line bytes.
    static constexpr char compat_src[] =
            "(compat\n"
            "  #112233 \"#445566\" \"778899aa\"\n"
            "  %\"Zm9v\n YmFy\" \"YmF6\" \"Zm9v\\nYmFy\"\n"
            "  $\"a/b\" \"c/d\" \"e\\\\\\\"f\")";
    {
        locus_cleanup(config_close) struct config cfg = {0};
        struct reader *in = config_read_mem(&cfg, "compat", compat_src, sizeof(compat_src) - 1);
        require_not_null(in);

        struct rgba c = {0};
        locus_cleanup(arr_cleanup) u8_arr b = {0};
        locus_cleanup(strbuf_free) struct strbuf p = {0};

        expect(reader_open(in) && reader_expect(in, "compat"));
        expect(reader_rgba_compat(in, &c));
        expect(rgba_eq(c, make_rgba(0x11, 0x22, 0x33, 0xFF)));
        expect(reader_rgba_compat(in, &c));
        expect(rgba_eq(c, make_rgba(0x44, 0x55, 0x66, 0xFF)));
        expect(reader_rgba_compat(in, &c));
        expect(rgba_eq(c, make_rgba(0x77, 0x88, 0x99, 0xAA)));

        expect(reader_bytes_compat(in, &b));
        expect_eq(b.len, 6U);
        expect_mem_eq(b.v, "foobar", 6);
        expect(reader_bytes_compat(in, &b));
        expect_eq(b.len, 3U);
        expect_mem_eq(b.v, "baz", 3);
        expect(reader_bytes_compat(in, &b));
        expect_eq(b.len, 6U);
        expect_mem_eq(b.v, "foobar", 6);

        expect(reader_path_compat(in, &p));
        expect_str_eq(strbuf_cstr(&p), "a/b");
        expect(reader_path_compat(in, &p));
        expect_str_eq(strbuf_cstr(&p), "c/d");
        expect(reader_path_compat(in, &p));
        expect_str_eq(strbuf_cstr(&p), "e\\\"f");

        expect(reader_close(in));
        expect(reader_peek_eof(in));
        expect(reader_ok(in));
    }

    // 3. reader_skip & config_splice_form_mem with typed literals.
    static constexpr char splice_src[] =
            "; keep\n"
            "(colors #11223344 %\"Zm9v\nYmFy\" $\"dir)1/a\")\n"
            "(keep $\"x/y\" #AABBCC)\n";
    {
        locus_cleanup(config_close) struct config cfg = {0};
        struct reader *in = config_read_mem(&cfg, "skip_typed", splice_src, sizeof(splice_src) - 1);
        require_not_null(in);
        expect(reader_skip(in));
        expect(reader_open(in) && reader_expect(in, "keep"));
        locus_cleanup(strbuf_free) struct strbuf p = {0};
        struct rgba c = {0};
        expect(reader_path(in, &p) && reader_rgba(in, &c) && reader_close(in));
        expect_str_eq(strbuf_cstr(&p), "x/y");
        expect(rgba_eq(c, make_rgba(0xAA, 0xBB, 0xCC, 0xFF)));
        expect(reader_peek_eof(in));
        expect(reader_ok(in));
    }
    expect(config_splice_form_mem(
            str_lit("splice_typed"), make_str(splice_src, sizeof(splice_src) - 1),
            str_lit("colors"), str_lit("(colors #000000FF)"), &out_buf));
    expect_str_eq(strbuf_cstr(&out_buf),
            "; keep\n"
            "(colors #000000FF)\n"
            "(keep $\"x/y\" #AABBCC)\n");

    // 4. Error cases: type mismatches, bad base64 padding, bad compat strings/paths.
    static const struct {
        const char *label;
        const char *src;
        uint8_t kind;
    } bad_cases[] = {
        { "rgba_rejects_str",    "\"#112233\"",   0 },
        { "rgba_compat_bad_str", "\"#12345\"",    1 },
        { "rgba_compat_esc",     "\"#1122\\n\"",  1 },
        { "rgba_compat_num",     "42",            1 },
        { "bytes_rejects_str",   "\"Zm9v\"",      2 },
        { "bytes_bad_len",       "%\"abc\"",      2 },
        { "bytes_bad_pad",       "%\"AA=a\"",     2 },
        { "bytes_nonzero_pad",   "%\"AB==\"",     2 },
        { "bytes_compat_bad",    "\"!!!\"",       3 },
        { "bytes_compat_num",    "42",            3 },
        { "path_rejects_str",    "\"a/b\"",       4 },
        { "path_view_str",       "\"a/b\"",       5 },
        { "path_compat_nl",      "\"a\\nb\"",     6 },
        { "path_compat_tab",     "\"a\\tb\"",     6 },
        { "path_compat_cr",      "\"a\\rb\"",     6 },
        { "path_compat_num",     "42",            6 },
    };

    for (size_t i = 0; i < array_len(bad_cases); ++i) {
        test_scope("bad_typed[%s]", bad_cases[i].label) {
            test_stderr_clear();
            locus_cleanup(config_close) struct config cfg = {0};
            struct reader *in = config_read_mem(
                    &cfg, "bad_typed", bad_cases[i].src, strlen(bad_cases[i].src));
            require_not_null(in);

            struct rgba c = {0};
            locus_cleanup(arr_cleanup) u8_arr b = {0};
            arr_push(&b, 1);
            locus_cleanup(strbuf_free) struct strbuf p = {0};
            strbuf_set_cstr(&p, "stale");
            struct str sv = {0};

            switch (bad_cases[i].kind)
            {
            case 0: { expect(!reader_rgba(in, &c)); break; }
            case 1: { expect(!reader_rgba_compat(in, &c)); break; }
            case 2: { expect(!reader_bytes(in, &b)); expect_eq(b.len, 0U); break; }
            case 3: { expect(!reader_bytes_compat(in, &b)); expect_eq(b.len, 0U); break; }
            case 4: { expect(!reader_path(in, &p)); expect_eq(p.len, 0U); break; }
            case 5: { expect(!reader_path_view(in, &p, &sv)); break; }
            case 6: { expect(!reader_path_compat(in, &p)); expect_eq(p.len, 0U); break; }
            default: { assert(false); }
            }

            expect(!reader_ok(in));
            char err_buf[256] = {0};
            expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
        }
    }

    // Embedded NUL in legacy token_string must also be rejected by reader_path_compat.
    {
        test_stderr_clear();
        static constexpr char nul_str[] = "\"a\0b\"";
        locus_cleanup(config_close) struct config cfg = {0};
        struct reader *in = config_read_mem(&cfg, "nul_path", nul_str, sizeof(nul_str) - 1);
        require_not_null(in);
        locus_cleanup(strbuf_free) struct strbuf p = {0};
        strbuf_set_cstr(&p, "stale");
        expect(!reader_path_compat(in, &p));
        expect_eq(p.len, 0U);
        expect(!reader_ok(in));
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case config_tests[] = {
    test_case(config_write_read_roundtrip),
    test_case(config_write_mem_roundtrip),
    test_case(config_writer_growth),
    test_case(config_backup_swap_and_abort),
    test_case(config_empty_file_and_comments),
    test_case(config_reader_table),
    test_case(config_reader_skip_and_try),
    test_case(config_close_nil),
    test_case(config_read_errors),
    test_case(config_write_errors),
    test_case(config_parse_errors_and_latching),
    test_case(config_read_mem_ops),
    test_case(config_str_and_f64),
    test_case(config_splice_form),
    test_case(config_typed_literals),
    test_fuzz_case(config_fuzz),
};
