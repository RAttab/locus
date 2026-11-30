/* config_test.c
   Rémi Attab (remi.attab@gmail.com), 29 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// round-trip tests
// -----------------------------------------------------------------------------

static void config_roundtrip_fields_and_nesting(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_config_test_XXXXXX");
    require(dir.ok);

    char path[PATH_MAX] = {0};
    char tmp_path[PATH_MAX] = {0};
    utils_join_path(path, sizeof(path), dir.path, "roundtrip.cfg");
    utils_join_path(tmp_path, sizeof(tmp_path), dir.path, "roundtrip.cfg.tmp");

    const struct symbol sym_val = make_symbol("dungeon_layer");
    const struct symbol atom_val = make_symbol("oak_tree");
    const struct symbol max30_val = make_symbol("abcdefghijklmnopqrstuvwxyz1234");

    struct config wcfg;
    struct writer *out = config_write(&wcfg, path);
    require_not_null(out);
    expect(file_exists(tmp_path));

    writer_open(out);
    writer_symbol_str(out, "header");
    writer_field(out, "version", word, 7);
    writer_field(out, "flags", u64, 0x0123456789ABCDEFULL);
    writer_field(out, "neg", word, -123456789LL);
    writer_field(out, "min_i64", word, INT64_MIN);
    writer_field(out, "max_i64", word, INT64_MAX);
    writer_field(out, "max_u64", u64, UINT64_MAX);
    writer_field(out, "layer", symbol, &sym_val);
    writer_field(out, "kind", atom, &atom_val);
    writer_field(out, "abcdefghijklmnopqrstuvwxyz1234", symbol, &max30_val);

    writer_open_nl(out);
    writer_symbol_str(out, "items");
    for (int64_t i = 0; i < 3; ++i) {
        writer_open_nl(out);
        writer_symbol_str(out, "item");
        writer_word(out, i * 100);
        writer_u64(out, (uint64_t) (i + 1) << 32);
        writer_atom(out, &atom_val);
        writer_symbol(out, &sym_val);
        writer_close(out);
    }
    writer_line(out);
    writer_close(out);
    writer_close(out);

    expect(config_close(&wcfg));
    expect(config_close(&wcfg));
    expect_eq(wcfg.mode, config_mode_nil);
    expect(file_exists(path));
    expect(!file_exists(tmp_path));

    struct config rcfg;
    struct reader *in = config_read(&rcfg, path);
    require_not_null(in);

    expect(!reader_peek_eof(in));
    expect_eq(reader_peek(in), token_open);

    reader_open(in);
    reader_symbol_str(in, "header");

    expect_eq(reader_field(in, "version", word), 7);
    expect_eq(reader_field(in, "flags", u64), 0x0123456789ABCDEFULL);
    expect_eq(reader_field(in, "neg", word), -123456789LL);
    expect_eq(reader_field(in, "min_i64", word), INT64_MIN);
    expect_eq(reader_field(in, "max_i64", word), INT64_MAX);
    expect_eq(reader_field(in, "max_u64", u64), UINT64_MAX);

    struct symbol got_sym = reader_field(in, "layer", symbol);
    expect(symbol_eq(&got_sym, &sym_val));

    struct symbol got_atom = reader_field(in, "kind", atom_symbol);
    expect(symbol_eq(&got_atom, &atom_val));

    struct symbol got_max30 = reader_field(in, "abcdefghijklmnopqrstuvwxyz1234", symbol);
    expect(symbol_eq(&got_max30, &max30_val));

    reader_open(in);
    expect_eq(reader_symbol_hash(in), symbol_hash_c("items"));

    int64_t count = 0;
    while (!reader_peek_close(in)) {
        test_scope("item[%ld]", count) {
            reader_open(in);
            reader_expect(in, symbol_hash_c("item"));
            expect_eq(reader_word(in), count * 100);
            expect_eq(reader_u64(in), (uint64_t) (count + 1) << 32);

            struct symbol ia = reader_atom_symbol(in);
            expect(symbol_eq(&ia, &atom_val));

            struct symbol is = reader_symbol(in);
            expect(symbol_eq(&is, &sym_val));
            reader_close(in);
        }
        count++;
    }
    expect_eq(count, 3);
    reader_close(in);
    reader_close(in);
    expect(reader_peek_eof(in));

    expect(config_close(&rcfg));
    expect(config_close(&rcfg));
    expect_eq(rcfg.mode, config_mode_nil);
}


// -----------------------------------------------------------------------------
// growth & atomic backup swap
// -----------------------------------------------------------------------------

static void config_writer_growth_and_backup(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_config_test_XXXXXX");
    require(dir.ok);

    char path[PATH_MAX] = {0};
    char bak_path[PATH_MAX] = {0};
    utils_join_path(path, sizeof(path), dir.path, "large.cfg");
    utils_join_path(bak_path, sizeof(bak_path), dir.path, "large.cfg.bak");

    // 1. Write > 3 pages (> 12 KB) to force multiple mremap growths in writer_ensure.
    constexpr size_t row_count = 320;
    struct config w1;
    struct writer *out1 = config_write(&w1, path);
    require_not_null(out1);

    writer_open(out1);
    writer_symbol_str(out1, "entries");
    for (size_t i = 0; i < row_count; ++i) {
        writer_open_nl(out1);
        writer_symbol_str(out1, "e");
        writer_word(out1, (int64_t) i);
        writer_u64(out1, 0x1000000000000000ULL + i);
        writer_close(out1);
    }
    writer_close(out1);
    expect(config_close(&w1));
    expect_gt(file_len_p(path), 3 * sys_page_len);
    expect(!file_exists(bak_path));

    // Read back all entries.
    struct config r1;
    struct reader *in1 = config_read(&r1, path);
    require_not_null(in1);

    reader_open(in1);
    reader_symbol_str(in1, "entries");
    for (size_t i = 0; i < row_count; ++i) {
        test_scope("row[%zu]", i) {
            reader_open(in1);
            reader_symbol_str(in1, "e");
            expect_eq(reader_word(in1), (int64_t) i);
            expect_eq(reader_u64(in1), 0x1000000000000000ULL + i);
            reader_close(in1);
        }
    }
    reader_close(in1);
    expect(reader_peek_eof(in1));
    expect(config_close(&r1));

    // 2. Overwrite file and verify .bak holds previous content.
    struct config w2;
    struct writer *out2 = config_write(&w2, path);
    require_not_null(out2);
    writer_field(out2, "generation", word, 2);
    expect(config_close(&w2));
    expect(file_exists(bak_path));

    struct config r2;
    struct reader *in2 = config_read(&r2, path);
    require_not_null(in2);
    expect_eq(reader_field(in2, "generation", word), 2);
    expect(config_close(&r2));

    struct config rbak;
    struct reader *inbak = config_read(&rbak, bak_path);
    require_not_null(inbak);
    reader_open(inbak);
    reader_symbol_str(inbak, "entries");
    expect(reader_goto_close(inbak));
    expect(reader_peek_eof(inbak));
    expect(config_close(&rbak));
}


// -----------------------------------------------------------------------------
// tables, comments, optional fields, & skip/until_close
// -----------------------------------------------------------------------------

static void config_tables_comments_and_skip(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_config_test_XXXXXX");
    require(dir.ok);

    char path[PATH_MAX] = {0};
    utils_join_path(path, sizeof(path), dir.path, "hand.cfg");

    static const char content[] =
            "; header comment\n"
            "(cfg\n"
            "  (mode fast) ; inline comment\n"
            "  (opt -42 0xdeadbeef)\n"
            "  (skip_block (inner 1 2) 3)\n"
            "  (raw   alpha (beta) gamma)\n"
            "  (empty_raw   )\n"
            "  (sect a)\n"
            "  (sect b)\n"
            ") ; eof comment without newline";
    test_write_file(test_loc_here(), path, content, sizeof(content) - 1);

    enum config_mode_kind : uint64_t
    {
        config_mode_slow = 1,
        config_mode_fast = 2,
        config_mode_safe = 3,
    };
    struct reader_table table[] = {
        { .str = "slow", .value = config_mode_slow },
        { .str = "fast", .value = config_mode_fast },
        { .str = "safe", .value = config_mode_safe },
    };

    struct config cfg;
    struct reader *in = config_read(&cfg, path);
    require_not_null(in);

    reader_open(in);
    reader_symbol_str(in, "cfg");

    // symbol_table
    reader_open(in);
    reader_symbol_str(in, "mode");
    expect_eq(reader_symbol_table(in, table, array_len(table)), config_mode_fast);
    reader_close(in);

    // optional field checked via reader_peek
    if (reader_peek(in) == token_open) {
        reader_open(in);
        reader_symbol_str(in, "opt");
        expect_eq(reader_word(in), -42);
        expect_eq(reader_u64(in), 0xdeadbeefULL);
        reader_close(in);
    }

    // reader_goto_close skips nested block
    reader_open(in);
    reader_symbol_str(in, "skip_block");
    expect(reader_goto_close(in));

    // reader_until_close captures raw span (skipping leading spaces)
    reader_open(in);
    reader_symbol_str(in, "raw");
    char raw_buf[64] = {0};
    size_t raw_len = reader_until_close(in, raw_buf, sizeof(raw_buf));
    expect_eq(raw_len, strlen("alpha (beta) gamma"));
    expect_str_eq(raw_buf, "alpha (beta) gamma");

    // reader_until_close on empty span with cap=0 and dst=nullptr
    reader_open(in);
    reader_symbol_str(in, "empty_raw");
    expect_eq(reader_until_close(in, nullptr, 0), 0U);

    // repeated sections
    size_t sect_count = 0;
    static const char *const exp_sects[] = { "a", "b" };
    while (!reader_peek_close(in)) {
        reader_open(in);
        reader_symbol_str(in, "sect");
        struct symbol s = reader_symbol(in);
        if (sect_count < array_len(exp_sects))
            expect_str_eq(s.c, exp_sects[sect_count]);
        reader_close(in);
        sect_count++;
    }
    expect_eq(sect_count, 2U);

    reader_close(in);
    expect(reader_peek_eof(in));
    expect(config_close(&cfg));
}


// -----------------------------------------------------------------------------
// error paths & clean teardown
// -----------------------------------------------------------------------------

static void config_check_parse_error_case(
        struct test_loc loc,
        const char *label,
        const char *path,
        const char *src,
        const char *exp_err,
        void (*fn)(struct reader *))
{
    test_scope_push(loc, "case=%s", label);
    test_write_file(loc, path, src, strlen(src));

    test_stderr_clear();
    struct config cfg;
    struct reader *in = config_read(&cfg, path);
    if (!expect_not_null(in)) goto out;

    fn(in);
    expect(!config_close(&cfg));

    char err_buf[512] = {0};
    size_t err_len = test_stderr_read(err_buf, sizeof(err_buf));
    expect_gt(err_len, 0U);
    if (exp_err) expect_not_null(strstr(err_buf, exp_err));

  out:
    test_scope_pop();
}

static void config_act_malformed_char(struct reader *in)
{
    reader_open(in);
    (void) reader_symbol(in);
}

static void config_act_bare_dollar(struct reader *in)
{
    reader_open(in);
    (void) reader_word(in);
}

static void config_act_unexpected_eof(struct reader *in)
{
    reader_open(in);
    reader_symbol_str(in, "field");
    expect_eq(reader_word(in), 123);
    reader_close(in);
}

static void config_act_type_mismatch(struct reader *in)
{
    reader_open(in);
    reader_symbol_str(in, "count");
    expect_eq(reader_word(in), 0);
    reader_close(in);
}

static void config_act_wrong_field_key(struct reader *in)
{
    expect_eq(reader_field(in, "expected_key", word), 99);
}

static void config_act_unknown_symbol(struct reader *in)
{
    struct reader_table table[] = {
        { .str = "alpha", .value = 1 },
        { .str = "beta", .value = 2 },
    };
    reader_open(in);
    expect_eq(reader_symbol_table(in, table, array_len(table)), 0U);
    reader_close(in);
}

static void config_act_empty_symbol_table(struct reader *in)
{
    reader_open(in);
    expect_eq(reader_symbol_table(in, nullptr, 0), 0U);
    reader_close(in);
}

static void config_act_reader_errf(struct reader *in)
{
    reader_open(in);
    reader_err(in, "manual error");
    reader_errf(in, "detail code=%d", 42);
    reader_close(in);
}

static void config_errors_and_cleanup(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_config_test_XXXXXX");
    require(dir.ok);

    char err_buf[512] = {0};

    // 0. config_close on {0} is a safe no-op.
    {
        struct config nil = {0};
        expect(config_close(&nil));
        expect_eq(nil.mode, config_mode_nil);
    }

    // 1. Nonexistent file.
    {
        char missing[PATH_MAX] = {0};
        utils_join_path(missing, sizeof(missing), dir.path, "missing.cfg");
        test_stderr_clear();
        struct config cfg;
        expect_null(config_read(&cfg, missing));
        expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
        expect_not_null(strstr(err_buf, "unable to open config"));
    }

    // 2. Empty file (0 bytes).
    {
        char empty[PATH_MAX] = {0};
        utils_join_path(empty, sizeof(empty), dir.path, "empty.cfg");
        test_write_file(test_loc_here(), empty, "", 0);
        test_stderr_clear();
        struct config cfg;
        expect_null(config_read(&cfg, empty));
        expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
        expect_not_null(strstr(err_buf, "unable to mmap empty config"));
    }

    // 3. Nonexistent parent directory on config_write.
    {
        char bad_dir[PATH_MAX] = {0};
        utils_join_path(bad_dir, sizeof(bad_dir), dir.path, "no_such_dir/out.cfg");
        test_stderr_clear();
        struct config cfg;
        expect_null(config_write(&cfg, bad_dir));
        expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
    }

    // 4. Overlong path & exact PATH_MAX-5 / PATH_MAX-4 boundaries on config_read and config_write.
    {
        char long_path[PATH_MAX + 32];
        memset(long_path, 'x', PATH_MAX - 5);
        long_path[PATH_MAX - 5] = '\0';

        // PATH_MAX - 5 passes config_write length check (fails open) and config_read length check.
        test_stderr_clear();
        struct config wcfg;
        expect_null(config_write(&wcfg, long_path));
        expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
        expect_null(strstr(err_buf, "config path too long"));

        test_stderr_clear();
        struct config rcfg;
        expect_null(config_read(&rcfg, long_path));
        expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
        expect_null(strstr(err_buf, "config path too long"));

        // PATH_MAX - 4 fails config_write length check, but still passes config_read length check.
        long_path[PATH_MAX - 5] = 'x';
        long_path[PATH_MAX - 4] = '\0';

        test_stderr_clear();
        expect_null(config_write(&wcfg, long_path));
        expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
        expect_not_null(strstr(err_buf, "config path too long"));

        test_stderr_clear();
        expect_null(config_read(&rcfg, long_path));
        expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
        expect_null(strstr(err_buf, "config path too long"));

        // >= PATH_MAX fails config_read length check too.
        memset(long_path, 'x', sizeof(long_path) - 1);
        long_path[sizeof(long_path) - 1] = '\0';

        test_stderr_clear();
        expect_null(config_read(&rcfg, long_path));
        expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
        expect_not_null(strstr(err_buf, "config path too long"));

        test_stderr_clear();
        expect_null(config_write(&wcfg, long_path));
        expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
        expect_not_null(strstr(err_buf, "config path too long"));
    }

    // 5. Parse / validation errors (must return false on config_close, zero leaks).
    char err_path[PATH_MAX] = {0};
    utils_join_path(err_path, sizeof(err_path), dir.path, "err.cfg");

    config_check_parse_error_case(
            test_loc_here(), "malformed_char", err_path,
            "(#bad)", "invalid character for symbol: #", config_act_malformed_char);

    config_check_parse_error_case(
            test_loc_here(), "bare_dollar_eof", err_path,
            "($", "invalid register value: eof", config_act_bare_dollar);

    config_check_parse_error_case(
            test_loc_here(), "unexpected_eof", err_path,
            "(field 123", "unexpected token: eof != close", config_act_unexpected_eof);

    config_check_parse_error_case(
            test_loc_here(), "type_mismatch", err_path,
            "(count not_a_number)", "unexpected token: symbol != number", config_act_type_mismatch);

    config_check_parse_error_case(
            test_loc_here(), "wrong_field_key", err_path,
            "(actual_key 99)", "unexpected field key 'actual_key'", config_act_wrong_field_key);

    config_check_parse_error_case(
            test_loc_here(), "unknown_symbol", err_path,
            "(gamma)", "symbol 'gamma' not in table", config_act_unknown_symbol);

    config_check_parse_error_case(
            test_loc_here(), "empty_symbol_table", err_path,
            "(gamma)", "symbol 'gamma' not in table", config_act_empty_symbol_table);

    config_check_parse_error_case(
            test_loc_here(), "reader_err_macro", err_path,
            "()", "detail code=42", config_act_reader_errf);
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case config_tests[] = {
    test_case(config_roundtrip_fields_and_nesting),
    test_case(config_writer_growth_and_backup),
    test_case(config_tables_comments_and_skip),
    test_case(config_errors_and_cleanup),
};
