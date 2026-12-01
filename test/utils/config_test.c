/* config_test.c
   Rémi Attab (remi.attab@gmail.com), 29 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// round-trip & growth tests
// -----------------------------------------------------------------------------

static void t_config_write_read_roundtrip(void)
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

static void t_config_writer_growth(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_config_test_XXXXXX");
    require(dir.ok);

    char path[PATH_MAX] = {0};
    char bak_path[PATH_MAX] = {0};
    utils_join_path(path, sizeof(path), dir.path, "large.cfg");
    utils_join_path(bak_path, sizeof(bak_path), dir.path, "large.cfg.bak");

    // Write > 3 pages (> 12 KB) to force multiple mremap growths in writer_ensure.
    constexpr size_t row_count = 320;
    struct config w;
    struct writer *out = config_write(&w, path);
    require_not_null(out);

    writer_open(out);
    writer_symbol_str(out, "entries");
    for (size_t i = 0; i < row_count; ++i) {
        writer_open_nl(out);
        writer_symbol_str(out, "e");
        writer_word(out, (int64_t) i);
        writer_u64(out, 0x1000000000000000ULL + i);
        writer_close(out);
    }
    writer_close(out);
    expect(config_close(&w));
    expect_gt(file_len_p(path), 3 * sys_page_len);
    expect(!file_exists(bak_path));

    struct config r;
    struct reader *in = config_read(&r, path);
    require_not_null(in);

    reader_open(in);
    reader_symbol_str(in, "entries");
    for (size_t i = 0; i < row_count; ++i) {
        test_scope("row[%zu]", i) {
            reader_open(in);
            reader_symbol_str(in, "e");
            expect_eq(reader_word(in), (int64_t) i);
            expect_eq(reader_u64(in), 0x1000000000000000ULL + i);
            reader_close(in);
        }
    }
    reader_close(in);
    expect(reader_peek_eof(in));
    expect(config_close(&r));
}

static void t_config_backup_swap(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_config_test_XXXXXX");
    require(dir.ok);

    char path[PATH_MAX] = {0};
    char bak_path[PATH_MAX] = {0};
    utils_join_path(path, sizeof(path), dir.path, "swap.cfg");
    utils_join_path(bak_path, sizeof(bak_path), dir.path, "swap.cfg.bak");

    struct config w1;
    struct writer *out1 = config_write(&w1, path);
    require_not_null(out1);
    writer_open(out1);
    writer_symbol_str(out1, "entries");
    writer_field(out1, "generation", word, 1);
    writer_close(out1);
    expect(config_close(&w1));
    expect(!file_exists(bak_path));

    // Overwrite file and verify .bak holds previous content.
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
    expect(reader_peek_eof(in2));
    expect(config_close(&r2));

    struct config rbak;
    struct reader *inbak = config_read(&rbak, bak_path);
    require_not_null(inbak);
    reader_open(inbak);
    reader_symbol_str(inbak, "entries");
    expect_eq(reader_field(inbak, "generation", word), 1);
    reader_close(inbak);
    expect(reader_peek_eof(inbak));
    expect(config_close(&rbak));
}


// -----------------------------------------------------------------------------
// reader features
// -----------------------------------------------------------------------------

static void t_config_reader_comments(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_config_test_XXXXXX");
    require(dir.ok);

    char path[PATH_MAX] = {0};
    utils_join_path(path, sizeof(path), dir.path, "comments.cfg");

    static const char content[] =
            "; header comment\n"
            "(cfg\n"
            "  (opt -42 0xdeadbeef) ; inline comment\n"
            "  (sect a)\n"
            "  (sect b)\n"
            ") ; eof comment without newline";
    test_write_file(test_loc_here(), path, content, sizeof(content) - 1);

    struct config cfg;
    struct reader *in = config_read(&cfg, path);
    require_not_null(in);

    reader_open(in);
    reader_symbol_str(in, "cfg");

    // Optional field checked via reader_peek.
    if (reader_peek(in) == token_open) {
        reader_open(in);
        reader_symbol_str(in, "opt");
        expect_eq(reader_word(in), -42);
        expect_eq(reader_u64(in), 0xdeadbeefULL);
        reader_close(in);
    }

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

static void t_config_reader_symbol_table(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_config_test_XXXXXX");
    require(dir.ok);

    char path[PATH_MAX] = {0};
    utils_join_path(path, sizeof(path), dir.path, "table.cfg");

    static const char content[] = "(cfg (mode slow) (mode fast) (mode safe))";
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

    static const enum config_mode_kind exp[] = {
        config_mode_slow,
        config_mode_fast,
        config_mode_safe,
    };
    for (size_t i = 0; i < array_len(exp); ++i) {
        test_scope("mode[%zu]", i) {
            reader_open(in);
            reader_symbol_str(in, "mode");
            expect_eq(reader_symbol_table(in, table, array_len(table)), exp[i]);
            reader_close(in);
        }
    }

    reader_close(in);
    expect(reader_peek_eof(in));
    expect(config_close(&cfg));
}

static void t_config_reader_goto_close(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_config_test_XXXXXX");
    require(dir.ok);

    char path[PATH_MAX] = {0};
    utils_join_path(path, sizeof(path), dir.path, "goto_close.cfg");

    static const char content[] =
            "(cfg\n"
            "  (skip_block (inner 1 2) 3)\n"
            "  (after 42)\n"
            ")";
    test_write_file(test_loc_here(), path, content, sizeof(content) - 1);

    struct config cfg;
    struct reader *in = config_read(&cfg, path);
    require_not_null(in);

    reader_open(in);
    reader_symbol_str(in, "cfg");

    reader_open(in);
    reader_symbol_str(in, "skip_block");
    expect(reader_goto_close(in));

    expect_eq(reader_field(in, "after", word), 42);

    reader_close(in);
    expect(reader_peek_eof(in));
    expect(config_close(&cfg));
}

static void t_config_reader_until_close(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_config_test_XXXXXX");
    require(dir.ok);

    char path[PATH_MAX] = {0};
    utils_join_path(path, sizeof(path), dir.path, "until_close.cfg");

    static const char content[] =
            "(cfg\n"
            "  (raw   alpha (beta) gamma)\n"
            "  (empty_raw   )\n"
            ")";
    test_write_file(test_loc_here(), path, content, sizeof(content) - 1);

    struct config cfg;
    struct reader *in = config_read(&cfg, path);
    require_not_null(in);

    reader_open(in);
    reader_symbol_str(in, "cfg");

    // Captures raw span skipping leading spaces.
    reader_open(in);
    reader_symbol_str(in, "raw");
    char raw_buf[64] = {0};
    size_t raw_len = reader_until_close(in, raw_buf, sizeof(raw_buf));
    expect_eq(raw_len, strlen("alpha (beta) gamma"));
    expect_str_eq(raw_buf, "alpha (beta) gamma");

    // Empty span with cap=0 and dst=nullptr.
    reader_open(in);
    reader_symbol_str(in, "empty_raw");
    expect_eq(reader_until_close(in, nullptr, 0), 0U);

    reader_close(in);
    expect(reader_peek_eof(in));
    expect(config_close(&cfg));
}


// -----------------------------------------------------------------------------
// error paths & clean teardown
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

    struct config cfg;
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

    struct config cfg;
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

static void t_config_close_nil(void)
{
    struct config nil = {0};
    expect(config_close(&nil));
    expect_eq(nil.mode, config_mode_nil);
}

static void t_config_read_errors(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_config_test_XXXXXX");
    require(dir.ok);

    // Nonexistent file.
    char missing[PATH_MAX] = {0};
    utils_join_path(missing, sizeof(missing), dir.path, "missing.cfg");
    config_check_read_fail(
            test_loc_here(), "missing", missing, "unable to open config", true);

    // Empty file (0 bytes).
    char empty[PATH_MAX] = {0};
    utils_join_path(empty, sizeof(empty), dir.path, "empty.cfg");
    test_write_file(test_loc_here(), empty, "", 0);
    config_check_read_fail(
            test_loc_here(), "empty", empty, "unable to mmap empty config", true);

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
    utils_join_path(bad_dir, sizeof(bad_dir), dir.path, "no_such_dir/out.cfg");
    config_check_write_fail(test_loc_here(), "missing_parent", bad_dir, nullptr, true);

    // PATH_MAX-5 passes config_write length check; PATH_MAX-4 and >= PATH_MAX fail it.
    char long_path[PATH_MAX + 32];
    memset(long_path, 'x', PATH_MAX - 5);
    long_path[PATH_MAX - 5] = '\0';
    config_check_write_fail(
            test_loc_here(), "path_max_m5", long_path, "config path too long", false);

    long_path[PATH_MAX - 5] = 'x';
    long_path[PATH_MAX - 4] = '\0';
    config_check_write_fail(
            test_loc_here(), "path_max_m4", long_path, "config path too long", true);

    memset(long_path, 'x', sizeof(long_path) - 1);
    long_path[sizeof(long_path) - 1] = '\0';
    config_check_write_fail(
            test_loc_here(), "overlong", long_path, "config path too long", true);
}

static void t_config_parse_errors(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_config_test_XXXXXX");
    require(dir.ok);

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

static void t_config_read_mem_ops(void)
{
    static constexpr char src[] = "(root (count 42) (label alpha))";
    struct config cfg = {0};
    struct reader *in = config_read_mem(&cfg, "mem.cfg", src, sizeof(src) - 1);
    require_not_null(in);

    reader_open(in);
    reader_symbol_str(in, "root");
    expect_eq(reader_field(in, "count", u64), 42U);
    struct symbol label = reader_field(in, "label", symbol);
    expect_str_eq(label.c, "alpha");
    reader_close(in);
    expect(reader_peek_eof(in));
    expect(config_close(&cfg));

    // Empty / nullptr input and default name.
    struct config empty_cfg = {0};
    struct reader *empty_in = config_read_mem(&empty_cfg, nullptr, nullptr, 0);
    require_not_null(empty_in);
    expect(reader_peek_eof(empty_in));
    expect(config_close(&empty_cfg));

    // Parse error returns false from config_close without leaks.
    static constexpr char bad[] = "(count nope)";
    struct config bad_cfg = {0};
    struct reader *bad_in = config_read_mem(&bad_cfg, "bad.cfg", bad, sizeof(bad) - 1);
    require_not_null(bad_in);
    reader_open(bad_in);
    reader_symbol_str(bad_in, "count");
    expect_eq(reader_word(bad_in), 0);
    reader_close(bad_in);
    expect(!config_close(&bad_cfg));
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

constexpr uint16_t config_fuzz_nil = UINT16_MAX;
constexpr size_t config_fuzz_max_nodes = 320;

enum config_fuzz_kind : uint8_t
{
    config_fuzz_word = 0,
    config_fuzz_u64,
    config_fuzz_sym,
    config_fuzz_atom,
    config_fuzz_group,
};

struct config_fuzz_node
{
    enum config_fuzz_kind kind;
    struct symbol key;
    int64_t word;
    uint64_t u64;
    struct symbol sym;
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

static void config_fuzz_walk_reader(
        struct reader *in, size_t max_steps, size_t *steps, size_t depth)
{
    while (*steps < max_steps && !reader_peek_eof(in)) {
        (*steps)++;
        if (depth > 0 && reader_peek_close(in)) {
            reader_close(in);
            return;
        }

        enum token_type tt = reader_peek(in);
        switch (tt)
        {
        case token_open:
        {
            reader_open(in);
            if (depth >= 6) {
                (void) reader_goto_close(in);
                break;
            }
            if ((*steps & 15) == 13) {
                expect_eq(reader_until_close(in, nullptr, 0), 0U);
            }
            else if ((*steps & 7) == 5) {
                char raw[32] = {0};
                size_t n = reader_until_close(in, raw, sizeof(raw));
                expect_le(n, sizeof(raw));
            }
            else if ((*steps & 7) == 3) {
                (void) reader_goto_close(in);
            }
            else {
                config_fuzz_walk_reader(in, max_steps, steps, depth + 1);
            }
            break;
        }
        case token_close: { reader_close(in); break; }
        case token_symbol:
        {
            if ((*steps & 7) == 1) {
                struct reader_table tbl[] = {
                    { .str = "cfg", .value = 1 },
                    { .str = "item", .value = 2 },
                    { .str = "val", .value = 3 },
                };
                (void) reader_symbol_table(in, tbl, array_len(tbl));
            }
            else if ((*steps & 7) == 2) {
                (void) reader_symbol_hash(in);
            }
            else {
                struct symbol sym = reader_symbol(in);
                expect_le(sym.len, symbol_cap);
                if (sym.len < symbol_cap) expect_eq(sym.c[sym.len], '\0');
                expect_eq(sym.zero, '\0');
            }
            break;
        }
        case token_atom:
        {
            struct symbol asym = reader_atom_symbol(in);
            expect_le(asym.len, symbol_cap);
            if (asym.len < symbol_cap) expect_eq(asym.c[asym.len], '\0');
            expect_eq(asym.zero, '\0');
            break;
        }
        case token_number:
        {
            if (*steps & 1) (void) reader_word(in);
            else (void) reader_u64(in);
            break;
        }
        case token_nil:
        {
            if (token_eof(&in->tok)) return;
            (void) reader_symbol(in);
            break;
        }
        default:
        {
            (void) reader_symbol(in);
            break;
        }
        }
    }
}

static void config_fuzz_parse_mem(const uint8_t *data, size_t len)
{
    char *raw = mem_alloc(len ? len : 1);
    require_not_null(raw);
    if (len && data) memcpy(raw, data, len);

    locus_cleanup(config_fuzz_buf_free) struct config_fuzz_buf buf = {
        .ptr = raw,
        .len = len,
    };

    struct config cfg = {0};
    struct reader *in = config_read_mem(&cfg, "fuzz.cfg", buf.ptr, buf.len);
    require_not_null(in);

    size_t steps = 0;
    config_fuzz_walk_reader(in, len + 8, &steps, 0);
    (void) config_close(&cfg);
}

static struct symbol config_fuzz_gen_sym(struct test_fuzz *fz)
{
    static constexpr char head_alpha[] =
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_@+*/=<>";
    static constexpr char tail_alpha[] =
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-@+*/=<>";

    size_t len = test_fuzz_range(fz, 1, symbol_cap);
    char buf[symbol_cap + 1] = {0};
    buf[0] = head_alpha[test_fuzz_index(fz, sizeof(head_alpha) - 1)];
    for (size_t i = 1; i < len; ++i)
        buf[i] = tail_alpha[test_fuzz_index(fz, sizeof(tail_alpha) - 1)];
    return make_symbol_len(buf, len);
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
        node->key = config_fuzz_gen_sym(fz);

        bool make_group = depth < 2 && (*len + 2 < limit) &&
            test_fuzz_chance(fz, 1, large ? 8 : 4);
        if (make_group) {
            node->kind = config_fuzz_group;
            config_fuzz_fill_group(fz, nodes, len, limit, idx, depth + 1, large);
        }
        else {
            if (large && !test_fuzz_chance(fz, 1, 4))
                node->kind = (enum config_fuzz_kind) test_fuzz_range(fz, 0, 1);
            else
                node->kind = (enum config_fuzz_kind) test_fuzz_range(fz, 0, 3);
            switch (node->kind)
            {
            case config_fuzz_word: { node->word = test_fuzz_edge_i64(fz); break; }
            case config_fuzz_u64:  { node->u64 = test_fuzz_edge_u64(fz); break; }
            case config_fuzz_sym:  { node->sym = config_fuzz_gen_sym(fz); break; }
            case config_fuzz_atom: { node->sym = config_fuzz_gen_sym(fz); break; }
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
    nodes[root].key = make_symbol("root");
    config_fuzz_fill_group(fz, nodes, len, limit, root, 0, large);
}

static void config_fuzz_write_node(
        struct writer *out, const struct config_fuzz_node *nodes, uint16_t idx)
{
    const struct config_fuzz_node *node = &nodes[idx];
    writer_open_nl(out);
    writer_symbol(out, &node->key);

    switch (node->kind)
    {
    case config_fuzz_word: { writer_word(out, node->word); break; }
    case config_fuzz_u64:  { writer_u64(out, node->u64); break; }
    case config_fuzz_sym:  { writer_symbol(out, &node->sym); break; }
    case config_fuzz_atom: { writer_atom(out, &node->sym); break; }
    case config_fuzz_group:
    {
        for (uint16_t c = node->first_child; c != config_fuzz_nil; c = nodes[c].next_sibling)
            config_fuzz_write_node(out, nodes, c);
        break;
    }
    }

    writer_close(out);
}

static void config_fuzz_verify_node(
        struct reader *in, const struct config_fuzz_node *nodes, uint16_t idx)
{
    const struct config_fuzz_node *node = &nodes[idx];
    reader_open(in);

    struct symbol got_key = reader_symbol(in);
    expect(symbol_eq(&got_key, &node->key));

    switch (node->kind)
    {
    case config_fuzz_word:
    {
        expect_eq(reader_word(in), node->word);
        break;
    }
    case config_fuzz_u64:
    {
        expect_eq(reader_u64(in), node->u64);
        break;
    }
    case config_fuzz_sym:
    {
        struct symbol got = reader_symbol(in);
        expect(symbol_eq(&got, &node->sym));
        break;
    }
    case config_fuzz_atom:
    {
        struct symbol got = reader_atom_symbol(in);
        expect(symbol_eq(&got, &node->sym));
        break;
    }
    case config_fuzz_group:
    {
        for (uint16_t c = node->first_child; c != config_fuzz_nil; c = nodes[c].next_sibling) {
            expect(!reader_peek_close(in));
            config_fuzz_verify_node(in, nodes, c);
        }
        expect(reader_peek_close(in));
        break;
    }
    }

    reader_close(in);
}

static void config_fuzz_format_node(
        struct strbuf *sb, const struct config_fuzz_node *nodes, uint16_t idx)
{
    const struct config_fuzz_node *node = &nodes[idx];
    strbuf_push(sb, '(');
    strbuf_append(sb, symbol_str(&node->key));

    switch (node->kind)
    {
    case config_fuzz_word: { strbuf_fmt(sb, " %ld", node->word); break; }
    case config_fuzz_u64:  { strbuf_fmt(sb, " 0x%lX", node->u64); break; }
    case config_fuzz_sym:
    {
        strbuf_push(sb, ' ');
        strbuf_append(sb, symbol_str(&node->sym));
        break;
    }
    case config_fuzz_atom:
    {
        strbuf_append_cstr(sb, " !");
        strbuf_append(sb, symbol_str(&node->sym));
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
            utils_join_path(path, sizeof(path), dir.path, "fuzz.cfg");
            utils_join_path(bak_path, sizeof(bak_path), dir.path, "fuzz.cfg.bak");
        }
        if (!nodes) {
            nodes = mem_array_alloc_t(*nodes, config_fuzz_max_nodes);
            require_not_null(nodes);
        }

        bool do_disk = (fz.iter % 4) == 0;
        bool large = do_disk && (fz.iter % 8) == 0;

        size_t n_nodes = 0;
        config_fuzz_gen_tree(&fz, nodes, &n_nodes, large);

        // (a) In-memory fuzzing of valid, mutated, and raw random configs.
        locus_cleanup(strbuf_free) struct strbuf txt = {0};
        config_fuzz_format_node(&txt, nodes, 0);
        config_fuzz_parse_mem((const uint8_t *) strbuf_cstr(&txt), txt.len);

        uint8_t mut[2048] = {0};
        size_t mlen = locus_min(txt.len, sizeof(mut));
        if (mlen) memcpy(mut, txt.str, mlen);
        mlen = test_fuzz_mutate(&fz, mut, mlen, sizeof(mut));
        config_fuzz_parse_mem(mut, mlen);

        uint8_t rand_buf[256] = {0};
        size_t rlen = test_fuzz_len(&fz, 0, sizeof(rand_buf));
        test_fuzz_bytes(&fz, rand_buf, rlen);
        config_fuzz_parse_mem(rand_buf, rlen);

        // (b) Every 4th iteration: config_write -> config_read round-trip + growth + .bak swap.
        if (do_disk) {
            int64_t hdr_ver = test_fuzz_edge_i64(&fz);
            uint64_t hdr_flags = test_fuzz_edge_u64(&fz);
            struct symbol hdr_tag = config_fuzz_gen_sym(&fz);

            if (!file_exists(path)) {
                struct config seed_cfg = {0};
                struct writer *seed_out = config_write(&seed_cfg, path);
                require_not_null(seed_out);
                writer_field(seed_out, "seed", word, 1);
                expect(config_close(&seed_cfg));
            }

            struct config wcfg = {0};
            struct writer *out = config_write(&wcfg, path);
            require_not_null(out);

            writer_open(out);
            writer_symbol_str(out, "header");
            writer_field(out, "version", word, hdr_ver);
            writer_field(out, "flags", u64, hdr_flags);
            writer_field(out, "tag", symbol, &hdr_tag);
            config_fuzz_write_node(out, nodes, 0);
            writer_close(out);
            expect(config_close(&wcfg));

            expect(file_exists(path));
            expect(file_exists(bak_path));
            if (large) expect_gt(file_len_p(path), sys_page_len);

            struct config rcfg = {0};
            struct reader *rin = config_read(&rcfg, path);
            require_not_null(rin);

            reader_open(rin);
            reader_symbol_str(rin, "header");
            expect_eq(reader_field(rin, "version", word), hdr_ver);
            expect_eq(reader_field(rin, "flags", u64), hdr_flags);
            struct symbol got_tag = reader_field(rin, "tag", symbol);
            expect(symbol_eq(&got_tag, &hdr_tag));
            config_fuzz_verify_node(rin, nodes, 0);
            reader_close(rin);

            expect(reader_peek_eof(rin));
            expect(config_close(&rcfg));
        }
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case config_tests[] = {
    test_case(config_write_read_roundtrip),
    test_case(config_writer_growth),
    test_case(config_backup_swap),
    test_case(config_reader_comments),
    test_case(config_reader_symbol_table),
    test_case(config_reader_goto_close),
    test_case(config_reader_until_close),
    test_case(config_close_nil),
    test_case(config_read_errors),
    test_case(config_write_errors),
    test_case(config_parse_errors),
    test_case(config_read_mem_ops),
    test_fuzz_case(config_fuzz),
};
