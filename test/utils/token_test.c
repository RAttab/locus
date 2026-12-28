/* token_test.c
   Rémi Attab (remi.attab@gmail.com), 29 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

struct token_exact_buf
{
    char *ptr;
    size_t len;
};

static void token_exact_buf_free(struct token_exact_buf *buf)
{
    if (buf && buf->ptr) {
        mem_free(buf->ptr);
        buf->ptr = nullptr;
        buf->len = 0;
    }
}

static struct token_exact_buf token_exact_buf_make(const char *src, size_t len)
{
    char *ptr = mem_alloc(len ? len : 1);
    if (ptr && len) memcpy(ptr, src, len);
    return (struct token_exact_buf) { .ptr = ptr, .len = len };
}

#define token_exact_buf_lit(lit) token_exact_buf_make((lit), sizeof(lit) - 1)

static void token_check_next(
        struct test_loc loc,
        struct tokenizer *tok,
        enum token_type exp_type,
        uint32_t exp_row,
        uint32_t exp_col,
        uint32_t exp_pos)
{
    test_scope_push(loc, "exp_type=%s row=%u col=%u",
            token_type_str(exp_type), exp_row, exp_col);

    struct token t = {0};
    expect_eq(token_next(tok, &t), &t);
    expect_eq(t.type, exp_type);
    expect_eq(t.row, exp_row);
    expect_eq(t.col, exp_col);
    expect_eq(t.pos, exp_pos);

    test_scope_pop();
}

struct token_err_capture
{
    size_t count;
    size_t last_row;
    size_t last_col;
    char last_msg[256];
};

static void token_capture_err_fn(void *ctx, const struct tokenizer *tok, const char *msg)
{
    struct token_err_capture *cap = ctx;
    cap->count++;
    cap->last_row = tok->row;
    cap->last_col = tok->col;
    snprintf(cap->last_msg, sizeof(cap->last_msg), "%s", msg ? msg : "");
}


// -----------------------------------------------------------------------------
// type names, empty, & comments
// -----------------------------------------------------------------------------

static void t_token_type_str(void)
{
    expect_str_eq(token_type_str(token_nil), "eof");
    expect_str_eq(token_type_str(token_open), "open");
    expect_str_eq(token_type_str(token_close), "close");
    expect_str_eq(token_type_str(token_symbol), "symbol");
    expect_str_eq(token_type_str(token_number), "number");
    expect_str_eq(token_type_str(token_float), "float");
    expect_str_eq(token_type_str(token_string), "string");
    expect_str_eq(token_type_str(token_color), "color");
    expect_str_eq(token_type_str(token_bytes), "bytes");
    expect_str_eq(token_type_str(token_path), "path");
    expect_str_eq(token_type_str(token_comment), "comment");
}

static void t_token_empty_and_whitespace(void)
{
    {
        struct tokenizer tok = {0};
        token_init(&tok, "empty_null", nullptr, 0);
        expect(token_ok(&tok));
        expect(token_eof(&tok));
        expect_eq(token_inc(&tok), 0);

        token_check_next(test_loc_here(), &tok, token_nil, 0, 0, 0);
        expect(token_eof(&tok));
        expect(token_ok(&tok));
    }

    {
        locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
                token_exact_buf_lit("  \t\n \r ");
        require_not_null(buf.ptr);

        struct tokenizer tok = {0};
        token_init(&tok, "ws", buf.ptr, buf.len);
        token_check_next(test_loc_here(), &tok, token_nil, 1, 3, 7);
        expect(token_eof(&tok));
        expect(token_ok(&tok));
    }
}

static void t_token_comments(void)
{
    {
        locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
                token_exact_buf_lit("; first\n  ; eof comment");
        require_not_null(buf.ptr);

        struct tokenizer tok = {0};
        token_init(&tok, "cmt_skip", buf.ptr, buf.len);
        token_check_next(test_loc_here(), &tok, token_nil, 1, 15, 23);
        expect(token_eof(&tok));
    }

    {
        locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
                token_exact_buf_lit("; c1\n; c2");
        require_not_null(buf.ptr);

        struct tokenizer tok = {0};
        token_init(&tok, "cmt_keep", buf.ptr, buf.len);
        token_comments(&tok, true);

        struct token t = {0};
        require_not_null(token_expect(&tok, &t, token_comment));
        expect_eq(t.row, 0U);
        expect_eq(t.col, 0U);
        expect(str_eq(t.value.s, str_lit("; c1")));

        require_not_null(token_expect(&tok, &t, token_comment));
        expect_eq(t.row, 1U);
        expect_eq(t.col, 0U);
        expect(str_eq(t.value.s, str_lit("; c2")));

        token_check_next(test_loc_here(), &tok, token_nil, 1, 4, 9);
        expect(token_eof(&tok));
        expect(token_ok(&tok));
    }
}


// -----------------------------------------------------------------------------
// symbols, numbers, floats, & strings
// -----------------------------------------------------------------------------

static void t_token_sym_predicates(void)
{
    static constexpr char valid_chars[] = "azAZ09@_-*/=<>.:+";
    for (size_t i = 0; i < sizeof(valid_chars) - 1; ++i)
        expect(token_sym_char(valid_chars[i]));

    static constexpr char invalid_chars[] = "#$!?()\"; \t\n";
    for (size_t i = 0; i < sizeof(invalid_chars) - 1; ++i)
        expect(!token_sym_char(invalid_chars[i]));

    static const char *const valid_syms[] = {
        "-", ".", "..", ".foo", "--flag", "->", "-foo", "-.5",
        "window.width", "ui:toolbar", "v1.0", "dungeon:stone_wall",
        "@a+b/c=1<2>3*", "abcdefghijklmnopqrstuvwxyz0123456789_long",
    };
    for (size_t i = 0; i < array_len(valid_syms); ++i) {
        test_scope("valid_sym[%zu]", i) {
            expect(token_is_symbol(make_str_cstr(valid_syms[i])));
        }
    }

    static const char *const invalid_syms[] = {
        "", "0", "9a", "-1", "-0", ".5", ".0", "a#b", "a$b", "a!b", "a?b", "a b",
    };
    for (size_t i = 0; i < array_len(invalid_syms); ++i) {
        test_scope("invalid_sym[%zu]", i) {
            expect(!token_is_symbol(make_str_cstr(invalid_syms[i])));
        }
    }
}

static void t_token_lex_symbols(void)
{
    static const char src[] =
            "( . .. .foo - --flag -> (-) window.width ui:toolbar v1.0 "
            "dungeon:stone_wall sym_a @a+b/c=1<2>3* "
            "abcdefghijklmnopqrstuvwxyz1234567890_unlimited)";
    locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
            token_exact_buf_make(src, sizeof(src) - 1);
    require_not_null(buf.ptr);

    struct tokenizer tok = {0};
    token_init(&tok, "syms", buf.ptr, buf.len);

    struct token t = {0};
    require_not_null(token_expect(&tok, &t, token_open));

    static const char *const exp_syms[] = {
        ".", "..", ".foo", "-", "--flag", "->",
    };
    for (size_t i = 0; i < array_len(exp_syms); ++i) {
        test_scope("sym1[%zu]", i) {
            if (expect_not_null(token_expect(&tok, &t, token_symbol)))
                expect(str_eq(t.value.s, make_str_cstr(exp_syms[i])));
        }
    }

    require_not_null(token_expect(&tok, &t, token_open));
    require_not_null(token_expect(&tok, &t, token_symbol));
    expect(str_eq(t.value.s, str_lit("-")));
    require_not_null(token_expect(&tok, &t, token_close));

    static const char *const exp_syms2[] = {
        "window.width", "ui:toolbar", "v1.0", "dungeon:stone_wall",
        "sym_a", "@a+b/c=1<2>3*",
        "abcdefghijklmnopqrstuvwxyz1234567890_unlimited",
    };
    for (size_t i = 0; i < array_len(exp_syms2); ++i) {
        test_scope("sym2[%zu]", i) {
            if (expect_not_null(token_expect(&tok, &t, token_symbol)))
                expect(str_eq(t.value.s, make_str_cstr(exp_syms2[i])));
        }
    }

    require_not_null(token_expect(&tok, &t, token_close));
    require_not_null(token_expect(&tok, &t, token_nil));
    expect(token_ok(&tok));
}

static void t_token_lex_numbers(void)
{
    static const char src[] =
            "0 42 -42 -0 9223372036854775807 -9223372036854775808 "
            "9223372036854775808 18446744073709551615 "
            "0x0 0x1aF 0xdeadbeef 0xffffffffffffffff";
    locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
            token_exact_buf_make(src, sizeof(src) - 1);
    require_not_null(buf.ptr);

    struct tokenizer tok = {0};
    token_init(&tok, "nums", buf.ptr, buf.len);

    static const struct {
        enum token_flags flags;
        int64_t i;
        uint64_t u;
    } exp_nums[] = {
        { token_flag_nil, 0, 0 },
        { token_flag_nil, 42, 42 },
        { token_flag_neg, -42, 0 },
        { token_flag_neg, 0, 0 },
        { token_flag_nil, INT64_MAX, (uint64_t) INT64_MAX },
        { token_flag_neg, INT64_MIN, 0 },
        { token_flag_nil, 0, (uint64_t) INT64_MAX + 1ULL },
        { token_flag_nil, 0, UINT64_MAX },
        { token_flag_hex, 0, 0 },
        { token_flag_hex, 0x1aF, 0x1aF },
        { token_flag_hex, 0xdeadbeefLL, 0xdeadbeefULL },
        { token_flag_hex, 0, UINT64_MAX },
    };

    struct token t = {0};
    for (size_t i = 0; i < array_len(exp_nums); ++i) {
        test_scope("num[%zu]", i) {
            if (expect_not_null(token_expect(&tok, &t, token_number))) {
                expect_eq(t.flags, exp_nums[i].flags);
                if (exp_nums[i].flags & token_flag_neg)
                    expect_eq(t.value.i, exp_nums[i].i);
                else
                    expect_eq(t.value.u, exp_nums[i].u);
            }
        }
    }

    require_not_null(token_expect(&tok, &t, token_nil));
    expect(token_ok(&tok));
}

static void t_token_lex_floats(void)
{
    static const char src[] =
            "0.0 -0.5 .5 123. 123.456 1.5e2 1.5e-2 -1.5e-2 1.0E+3 1.5e-500 "
            "0e0 -0. .0e1 1e-5 -.5";
    locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
            token_exact_buf_make(src, sizeof(src) - 1);
    require_not_null(buf.ptr);

    struct tokenizer tok = {0};
    token_init(&tok, "floats", buf.ptr, buf.len);

    struct token t = {0};
    static const double exp_floats[] = {
        0.0, -0.5, 0.5, 123.0, 123.456, 150.0, 0.015, -0.015, 1000.0, 0.0,
        0.0, 0.0, 0.0, 1e-5,
    };
    for (size_t i = 0; i < array_len(exp_floats); ++i) {
        test_scope("float[%zu]", i) {
            if (expect_not_null(token_expect(&tok, &t, token_float))) {
                expect_near(t.value.f, exp_floats[i], 1e-12);
                if (i == 11) expect(signbit(t.value.f));
            }
        }
    }

    // "-.5" starts with '-' followed by '.', so it lexes as a symbol.
    require_not_null(token_expect(&tok, &t, token_symbol));
    expect(str_eq(t.value.s, str_lit("-.5")));

    require_not_null(token_expect(&tok, &t, token_nil));
    expect(token_ok(&tok));
}

static void t_token_lex_strings_and_unescape(void)
{
    static const char src[] =
            "\"\" \"hello world\" \"a\\\"b\\\\c\\n\\t\\r\" \"(parens ; semi)\"";
    locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
            token_exact_buf_make(src, sizeof(src) - 1);
    require_not_null(buf.ptr);

    struct tokenizer tok = {0};
    token_init(&tok, "strings", buf.ptr, buf.len);

    static const struct {
        const char *raw;
        const char *decoded;
        enum token_flags flags;
    } exp[] = {
        { "",                  "",                 token_flag_nil },
        { "hello world",       "hello world",      token_flag_nil },
        { "a\\\"b\\\\c\\n\\t\\r", "a\"b\\c\n\t\r", token_flag_escaped },
        { "(parens ; semi)",   "(parens ; semi)",  token_flag_nil },
    };

    locus_cleanup(strbuf_free) struct strbuf sb = {0};
    struct token t = {0};
    for (size_t i = 0; i < array_len(exp); ++i) {
        test_scope("str[%zu]", i) {
            if (expect_not_null(token_expect(&tok, &t, token_string))) {
                expect_eq(t.flags, exp[i].flags);
                expect(str_eq(t.value.s, make_str_cstr(exp[i].raw)));

                strbuf_set_cstr(&sb, "stale");
                token_str(&t, &sb);
                expect_str_eq(strbuf_cstr(&sb), exp[i].decoded);
                expect_eq(sb.len, strlen(exp[i].decoded));
            }
        }
    }

    // Direct token_unescape checks (empty, plain span, mixed escapes).
    token_unescape(str_lit(""), &sb);
    expect_eq(sb.len, 0U);
    token_unescape(str_lit("plain"), &sb);
    expect_str_eq(strbuf_cstr(&sb), "plain");
    token_unescape(str_lit("x\\n\\t\\r\\\"\\\\y"), &sb);
    expect_str_eq(strbuf_cstr(&sb), "x\n\t\r\"\\y");

    require_not_null(token_expect(&tok, &t, token_nil));
    expect(token_ok(&tok));

    // Embedded NUL inside a string literal and as whitespace between symbols.
    {
        static constexpr char nul_str[] = "\"a\0b\"";
        locus_cleanup(token_exact_buf_free) struct token_exact_buf nbuf =
                token_exact_buf_make(nul_str, sizeof(nul_str) - 1);
        require_not_null(nbuf.ptr);

        struct tokenizer ntok = {0};
        token_init(&ntok, "nul_str", nbuf.ptr, nbuf.len);
        require_not_null(token_expect(&ntok, &t, token_string));
        expect_eq(t.value.s.len, 3U);
        token_str(&t, &sb);
        expect_eq(sb.len, 3U);
        expect_mem_eq(sb.str, "a\0b", 3);
        require_not_null(token_expect(&ntok, &t, token_nil));
        expect(token_ok(&ntok));
    }

    {
        static constexpr char nul_ws[] = "a\0b";
        locus_cleanup(token_exact_buf_free) struct token_exact_buf wbuf =
                token_exact_buf_make(nul_ws, sizeof(nul_ws) - 1);
        require_not_null(wbuf.ptr);

        struct tokenizer wtok = {0};
        token_init(&wtok, "nul_ws", wbuf.ptr, wbuf.len);
        require_not_null(token_expect(&wtok, &t, token_symbol));
        expect(str_eq(t.value.s, str_lit("a")));
        require_not_null(token_expect(&wtok, &t, token_symbol));
        expect(str_eq(t.value.s, str_lit("b")));
        require_not_null(token_expect(&wtok, &t, token_nil));
        expect(token_ok(&wtok));
    }
}


// -----------------------------------------------------------------------------
// exact EOF edge cases & delimiter-bounded errors
// -----------------------------------------------------------------------------

static void token_check_exact_eof_valid_case(
        struct test_loc loc,
        const char *src,
        size_t len,
        enum token_type exp_type,
        int64_t exp_i,
        uint64_t exp_u,
        const char *exp_s)
{
    test_scope_push(loc, "type=%s len=%zu", token_type_str(exp_type), len);

    locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
            token_exact_buf_make(src, len);
    if (!expect_not_null(buf.ptr)) goto out;

    struct tokenizer tok = {0};
    token_init(&tok, "eof_ok", buf.ptr, buf.len);

    struct token t = {0};
    expect_eq(token_next(&tok, &t), &t);
    expect_eq(t.type, exp_type);
    if (exp_type == token_number) {
        if (t.flags & token_flag_neg) expect_eq(t.value.i, exp_i);
        else expect_eq(t.value.u, exp_u);
    }
    if (exp_s)
        expect(str_eq(t.value.s, make_str_cstr(exp_s)));

    expect_eq(token_next(&tok, &t)->type, token_nil);
    expect(token_eof(&tok));
    expect(token_ok(&tok));

  out:
    test_scope_pop();
}

static void token_check_exact_eof_error_case(
        struct test_loc loc,
        const char *src,
        size_t len,
        const char *exp_err)
{
    test_scope_push(loc, "len=%zu exp_err=\"%s\"", len, exp_err);
    test_stderr_clear();

    locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
            token_exact_buf_make(src, len);
    if (!expect_not_null(buf.ptr)) goto out;

    struct tokenizer tok = {0};
    token_init(&tok, "eof_err", buf.ptr, buf.len);

    struct token t = {0};
    expect_eq(token_next(&tok, &t)->type, token_nil);
    expect(!token_ok(&tok));

    char err_buf[256] = {0};
    size_t err_len = test_stderr_read(err_buf, sizeof(err_buf));
    expect_gt(err_len, 0U);
    expect_not_null(strstr(err_buf, exp_err));

  out:
    test_scope_pop();
}

static void t_token_exact_eof_edges(void)
{
    token_check_exact_eof_valid_case(test_loc_here(), "(", 1, token_open, 0, 0, nullptr);
    token_check_exact_eof_valid_case(test_loc_here(), ")", 1, token_close, 0, 0, nullptr);
    token_check_exact_eof_valid_case(test_loc_here(), ".", 1, token_symbol, 0, 0, ".");
    token_check_exact_eof_valid_case(test_loc_here(), "-", 1, token_symbol, 0, 0, "-");
    token_check_exact_eof_valid_case(test_loc_here(), "..", 2, token_symbol, 0, 0, "..");
    token_check_exact_eof_valid_case(test_loc_here(), ".foo", 4, token_symbol, 0, 0, ".foo");
    token_check_exact_eof_valid_case(test_loc_here(), "foo", 3, token_symbol, 0, 0, "foo");
    token_check_exact_eof_valid_case(test_loc_here(), "123", 3, token_number, 0, 123, nullptr);
    token_check_exact_eof_valid_case(test_loc_here(), "-7", 2, token_number, -7, 0, nullptr);
    token_check_exact_eof_valid_case(test_loc_here(), "0xab", 4, token_number, 0, 0xab, nullptr);
    token_check_exact_eof_valid_case(test_loc_here(), "1.5", 3, token_float, 0, 0, nullptr);
    token_check_exact_eof_valid_case(test_loc_here(), ".5", 2, token_float, 0, 0, nullptr);
    token_check_exact_eof_valid_case(test_loc_here(), "\"ok\"", 4, token_string, 0, 0, "ok");
    token_check_exact_eof_valid_case(test_loc_here(), "\"\"", 2, token_string, 0, 0, "");
    token_check_exact_eof_valid_case(test_loc_here(), "#112233", 7, token_color, 0, 0, nullptr);
    token_check_exact_eof_valid_case(test_loc_here(), "#11223344", 9, token_color, 0, 0, nullptr);
    token_check_exact_eof_valid_case(test_loc_here(), "%\"\"", 3, token_bytes, 0, 0, "");
    token_check_exact_eof_valid_case(test_loc_here(), "%\"Zg==\"", 7, token_bytes, 0, 0, "Zg==");
    token_check_exact_eof_valid_case(test_loc_here(), "$\"\"", 3, token_path, 0, 0, "");
    token_check_exact_eof_valid_case(test_loc_here(), "$\"a/b\"", 6, token_path, 0, 0, "a/b");
    token_check_exact_eof_valid_case(test_loc_here(), "$\"a\\\\\\\"b\"", 9, token_path, 0, 0, "a\\\\\\\"b");

    // Delimiter-bounded malformed number & float literals.
    token_check_exact_eof_error_case(test_loc_here(), "123px", 5, "invalid number literal");
    token_check_exact_eof_error_case(test_loc_here(), "-1x", 3, "invalid number literal");
    token_check_exact_eof_error_case(test_loc_here(), "1-2", 3, "invalid number literal");
    token_check_exact_eof_error_case(test_loc_here(), "1-2.5", 5, "invalid float literal");
    token_check_exact_eof_error_case(test_loc_here(), "0x", 2, "invalid number literal");
    token_check_exact_eof_error_case(test_loc_here(), "0x0xdead", 8, "invalid number literal");
    token_check_exact_eof_error_case(test_loc_here(), "0x1.5", 5, "invalid number literal");
    token_check_exact_eof_error_case(test_loc_here(), "-0x1", 4, "invalid number literal");
    token_check_exact_eof_error_case(test_loc_here(), "0x1p2", 5, "invalid number literal");
    token_check_exact_eof_error_case(test_loc_here(), "0X1p2", 5, "invalid number literal");
    token_check_exact_eof_error_case(test_loc_here(), "-0x1p2", 6, "invalid number literal");
    token_check_exact_eof_error_case(test_loc_here(), "0x1.5p2", 7, "invalid number literal");
    token_check_exact_eof_error_case(test_loc_here(), "0X10", 4, "invalid number literal");
    token_check_exact_eof_error_case(
            test_loc_here(), "18446744073709551616", 20, "invalid number literal");
    token_check_exact_eof_error_case(
            test_loc_here(), "0x10000000000000000", 19, "invalid number literal");
    token_check_exact_eof_error_case(
            test_loc_here(), "999999999999999999999", 21, "invalid number literal");
    token_check_exact_eof_error_case(
            test_loc_here(), "-9223372036854775809", 20, "invalid number literal");

    token_check_exact_eof_error_case(test_loc_here(), "1e", 2, "invalid float literal");
    token_check_exact_eof_error_case(test_loc_here(), "1e+", 3, "invalid float literal");
    token_check_exact_eof_error_case(test_loc_here(), "1e-", 3, "invalid float literal");
    token_check_exact_eof_error_case(test_loc_here(), "1.5e", 4, "invalid float literal");
    token_check_exact_eof_error_case(test_loc_here(), "1.5e+", 5, "invalid float literal");
    token_check_exact_eof_error_case(test_loc_here(), "1.5efoo", 7, "invalid float literal");
    token_check_exact_eof_error_case(test_loc_here(), "1.foo", 5, "invalid float literal");
    token_check_exact_eof_error_case(test_loc_here(), "1.0e500", 7, "invalid float literal");
    token_check_exact_eof_error_case(test_loc_here(), "-1.0e500", 8, "invalid float literal");

    char long_float[140];
    long_float[0] = '1';
    long_float[1] = '.';
    memset(long_float + 2, '0', sizeof(long_float) - 2);
    token_check_exact_eof_valid_case(
            test_loc_here(), long_float, sizeof(long_float), token_float, 0, 0, nullptr);

    token_check_exact_eof_error_case(test_loc_here(), "\"", 1, "unterminated string");
    token_check_exact_eof_error_case(test_loc_here(), "\"abc", 4, "unterminated string");
    token_check_exact_eof_error_case(test_loc_here(), "\"abc\\", 5, "unterminated string");
    token_check_exact_eof_error_case(test_loc_here(), "\"abc\\\"", 6, "unterminated string");
    token_check_exact_eof_error_case(
            test_loc_here(), "\"line1\nline2\"", 13, "unterminated string");
    token_check_exact_eof_error_case(
            test_loc_here(), "\"bad\\q\"", 7, "invalid string escape: \\q");

    token_check_exact_eof_error_case(test_loc_here(), "#", 1, "invalid color literal");
    token_check_exact_eof_error_case(test_loc_here(), "#12345", 6, "invalid color literal");
    token_check_exact_eof_error_case(test_loc_here(), "#112233\"x\"", 10, "invalid color literal");
    token_check_exact_eof_error_case(test_loc_here(), "%", 1, "expected '\"' after '%'");
    token_check_exact_eof_error_case(test_loc_here(), "%a", 2, "expected '\"' after '%'");
    token_check_exact_eof_error_case(test_loc_here(), "%\"", 2, "unterminated bytes literal");
    token_check_exact_eof_error_case(test_loc_here(), "%\"abc", 5, "unterminated bytes literal");
    token_check_exact_eof_error_case(test_loc_here(), "%\"!\"", 4, "invalid character '!' in bytes literal");
    token_check_exact_eof_error_case(test_loc_here(), "$", 1, "expected '\"' after '$'");
    token_check_exact_eof_error_case(test_loc_here(), "$a", 2, "expected '\"' after '$'");
    token_check_exact_eof_error_case(test_loc_here(), "$\"", 2, "unterminated path");
    token_check_exact_eof_error_case(test_loc_here(), "$\"abc", 5, "unterminated path");
    token_check_exact_eof_error_case(test_loc_here(), "$\"a\tb\"", 6, "invalid control char in path");
    token_check_exact_eof_error_case(test_loc_here(), "$\"a\nb\"", 6, "unterminated path");
    token_check_exact_eof_error_case(test_loc_here(), "$\"a\\n\"", 6, "invalid path escape: \\n");
    token_check_exact_eof_error_case(test_loc_here(), "$\"a\\", 4, "unterminated path");

    // Unclosed parens reaching trailing spaces or comment at exact EOF.
    {
        locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
                token_exact_buf_lit("(unclosed   ");
        require_not_null(buf.ptr);
        struct tokenizer tok = {0};
        token_init(&tok, "unclosed_ws", buf.ptr, buf.len);
        struct token t = {0};
        require_not_null(token_expect(&tok, &t, token_open));
        expect(!token_goto_close(&tok, &t));
        expect(token_eof(&tok));
    }

    {
        locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
                token_exact_buf_lit("(unclosed ; cmt");
        require_not_null(buf.ptr);
        struct tokenizer tok = {0};
        token_init(&tok, "unclosed_cmt", buf.ptr, buf.len);
        struct token t = {0};
        require_not_null(token_expect(&tok, &t, token_open));
        expect(!token_goto_close(&tok, &t));
        expect(token_eof(&tok));
    }

    // Delimiter-adjacent tokens at exact EOF without trailing whitespace.
    {
        static const struct {
            const char *src;
            size_t len;
            enum token_type types[8];
        } cases[] = {
            { "(123)",       5, { token_open, token_number, token_close, token_nil } },
            { "123\"str\"",   8, { token_number, token_string, token_nil } },
            { "123;cmt",     7, { token_number, token_nil } },
            { "foo\"bar\"",   8, { token_symbol, token_string, token_nil } },
            { "(a)(b)",      6, { token_open, token_symbol, token_close, token_open,
                                  token_symbol, token_close, token_nil } },
        };

        for (size_t i = 0; i < array_len(cases); ++i) {
            test_scope("adj[%zu]", i) {
                locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
                        token_exact_buf_make(cases[i].src, cases[i].len);
                if (expect_not_null(buf.ptr)) {
                    struct tokenizer tok = {0};
                    token_init(&tok, "adj", buf.ptr, buf.len);
                    struct token t = {0};
                    for (size_t j = 0; j < array_len(cases[i].types); ++j) {
                        expect_eq(token_next(&tok, &t)->type, cases[i].types[j]);
                        if (cases[i].types[j] == token_nil) break;
                    }
                    expect(token_eof(&tok));
                    expect(token_ok(&tok));
                }
            }
        }

        // With comments enabled, "123;cmt" yields token_number then token_comment.
        locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
                token_exact_buf_lit("123;cmt");
        require_not_null(buf.ptr);
        struct tokenizer tok = {0};
        token_init(&tok, "adj_cmt", buf.ptr, buf.len);
        token_comments(&tok, true);
        struct token t = {0};
        require_not_null(token_expect(&tok, &t, token_number));
        expect_eq(t.value.u, 123U);
        require_not_null(token_expect(&tok, &t, token_comment));
        expect(str_eq(t.value.s, str_lit(";cmt")));
        require_not_null(token_expect(&tok, &t, token_nil));
        expect(token_ok(&tok));
    }
}


// -----------------------------------------------------------------------------
// peek, expect, & goto_close
// -----------------------------------------------------------------------------

static void t_token_peek(void)
{
    locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
            token_exact_buf_lit("(a b)");
    require_not_null(buf.ptr);

    struct tokenizer tok = {0};
    token_init(&tok, "peek", buf.ptr, buf.len);

    struct token peek = {0};
    expect_eq(token_peek(&tok, &peek), &peek);
    expect_eq(peek.type, token_open);
    expect_eq(tok.it, tok.base);
    expect_eq(tok.row, 0U);
    expect_eq(tok.col, 0U);

    struct token t = {0};
    expect_eq(token_next(&tok, &t)->type, token_open);
    expect_eq(token_peek(&tok, &peek)->type, token_symbol);
    expect(str_eq(peek.value.s, str_lit("a")));
    expect_eq(token_next(&tok, &t)->type, token_symbol);
    expect(str_eq(t.value.s, str_lit("a")));
    expect(token_ok(&tok));

    // Peeking a lex error latches tok->ok = false without advancing.
    test_stderr_clear();
    struct tokenizer err_tok = {0};
    token_init(&err_tok, "peek_err", "!bad", 4);
    expect_eq(token_peek(&err_tok, &peek)->type, token_nil);
    expect(!token_ok(&err_tok));
    expect_eq(err_tok.it, err_tok.base);
    expect_null(token_expect(&err_tok, &t, token_nil));
}

static void t_token_expect(void)
{
    locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
            token_exact_buf_lit("sym 42");
    require_not_null(buf.ptr);

    struct tokenizer tok = {0};
    token_init(&tok, "expect", buf.ptr, buf.len);

    struct token t = {0};
    require_not_null(token_expect(&tok, &t, token_symbol));
    expect(str_eq(t.value.s, str_lit("sym")));
    expect(token_ok(&tok));

    test_stderr_clear();
    expect_null(token_expect(&tok, &t, token_symbol));
    expect(!token_ok(&tok));

    char err_buf[256] = {0};
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
    expect_not_null(strstr(err_buf, "unexpected token: number != symbol"));

    // Latched errors stay latched: token_expect(..., token_nil) after lex error returns nullptr.
    test_stderr_clear();
    struct tokenizer lex_err = {0};
    token_init(&lex_err, "expect_err", "!bad", 4);
    expect_null(token_expect(&lex_err, &t, token_nil));
    expect(!token_ok(&lex_err));
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
    expect_not_null(strstr(err_buf, "invalid character for symbol: !"));

    test_stderr_clear();
    expect_null(token_expect(&lex_err, &t, token_nil));
    expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
}

static void t_token_goto_close(void)
{
    locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
            token_exact_buf_lit("(a (b ; (\n c) d) tail");
    require_not_null(buf.ptr);

    struct tokenizer tok = {0};
    token_init(&tok, "nav", buf.ptr, buf.len);

    struct token t = {0};
    require_not_null(token_expect(&tok, &t, token_open));
    expect(token_goto_close(&tok, &t));
    expect(!token_eof(&tok));

    require_not_null(token_expect(&tok, &t, token_symbol));
    expect(str_eq(t.value.s, str_lit("tail")));
    expect_eq(token_next(&tok, &t)->type, token_nil);
    expect(token_ok(&tok));

    // Closing ')' at the very last byte of the buffer must still return true.
    locus_cleanup(token_exact_buf_free) struct token_exact_buf buf_end =
            token_exact_buf_lit("(a)");
    require_not_null(buf_end.ptr);
    struct tokenizer tok_end = {0};
    token_init(&tok_end, "end_close", buf_end.ptr, buf_end.len);
    require_not_null(token_expect(&tok_end, &t, token_open));
    expect(token_goto_close(&tok_end, &t));
    expect(token_eof(&tok_end));

    // Calling token_goto_close on an already-closed token is a no-op returning true.
    struct tokenizer tok2 = {0};
    token_init(&tok2, "() next", "() next", 7);
    require_not_null(token_expect(&tok2, &t, token_open));
    require_not_null(token_expect(&tok2, &t, token_close));
    expect(token_goto_close(&tok2, &t));
    require_not_null(token_expect(&tok2, &t, token_symbol));
    expect(str_eq(t.value.s, str_lit("next")));

    // Parens inside quoted strings (including escaped quotes) must not skew depth.
    locus_cleanup(token_exact_buf_free) struct token_exact_buf buf3 =
            token_exact_buf_lit("(text \")(((\\\"\" \"(\") after");
    require_not_null(buf3.ptr);

    struct tokenizer tok3 = {0};
    token_init(&tok3, "str_parens", buf3.ptr, buf3.len);
    require_not_null(token_expect(&tok3, &t, token_open));
    expect(token_goto_close(&tok3, &t));
    require_not_null(token_expect(&tok3, &t, token_symbol));
    expect(str_eq(t.value.s, str_lit("after")));
    expect_eq(token_next(&tok3, &t)->type, token_nil);

    // Trailing backslash before newline in unterminated string must not swallow ')'.
    locus_cleanup(token_exact_buf_free) struct token_exact_buf buf4 =
            token_exact_buf_lit("(foo \"a\\\n) bar)");
    require_not_null(buf4.ptr);

    struct tokenizer tok4 = {0};
    token_init(&tok4, "unterm_nl", buf4.ptr, buf4.len);
    require_not_null(token_expect(&tok4, &t, token_open));
    expect(token_goto_close(&tok4, &t));
    require_not_null(token_expect(&tok4, &t, token_symbol));
    expect(str_eq(t.value.s, str_lit("bar")));
    require_not_null(token_expect(&tok4, &t, token_close));
    expect_eq(token_next(&tok4, &t)->type, token_nil);

    // Comments with parens must be skipped even if token_comments() is enabled.
    locus_cleanup(token_exact_buf_free) struct token_exact_buf buf5 =
            token_exact_buf_lit("(a ; )))\n) next");
    require_not_null(buf5.ptr);

    struct tokenizer tok5 = {0};
    token_init(&tok5, "cmt_close", buf5.ptr, buf5.len);
    token_comments(&tok5, true);
    require_not_null(token_expect(&tok5, &t, token_open));
    expect(token_goto_close(&tok5, &t));
    require_not_null(token_expect(&tok5, &t, token_symbol));
    expect(str_eq(t.value.s, str_lit("next")));

    // %"..." (including newlines and ')') and $"..." (with escapes/parens) must not skew depth.
    locus_cleanup(token_exact_buf_free) struct token_exact_buf buf6 =
            token_exact_buf_lit("(a %\"Zm9v\n)YmFy\" $\")(((\\\"\" (% a) ($ (b))) after");
    require_not_null(buf6.ptr);

    struct tokenizer tok6 = {0};
    token_init(&tok6, "typed_close", buf6.ptr, buf6.len);
    require_not_null(token_expect(&tok6, &t, token_open));
    expect(token_goto_close(&tok6, &t));
    require_not_null(token_expect(&tok6, &t, token_symbol));
    expect(str_eq(t.value.s, str_lit("after")));
    expect_eq(token_next(&tok6, &t)->type, token_nil);
}


// -----------------------------------------------------------------------------
// typed literals (color, bytes, path)
// -----------------------------------------------------------------------------

static void t_token_lex_color(void)
{
    static const char src[] =
            "#000000 #ffffff #FF00FF #aB12cD34 (#112233) #44556677;cmt\n#8899AA";
    locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
            token_exact_buf_make(src, sizeof(src) - 1);
    require_not_null(buf.ptr);

    struct tokenizer tok = {0};
    token_init(&tok, "colors", buf.ptr, buf.len);

    struct token t = {0};
    require_not_null(token_expect(&tok, &t, token_color));
    expect(rgba_eq(t.value.rgba, make_rgba(0x00, 0x00, 0x00, 0xFF)));
    require_not_null(token_expect(&tok, &t, token_color));
    expect(rgba_eq(t.value.rgba, make_rgba(0xFF, 0xFF, 0xFF, 0xFF)));
    require_not_null(token_expect(&tok, &t, token_color));
    expect(rgba_eq(t.value.rgba, make_rgba(0xFF, 0x00, 0xFF, 0xFF)));
    require_not_null(token_expect(&tok, &t, token_color));
    expect(rgba_eq(t.value.rgba, make_rgba(0xAB, 0x12, 0xCD, 0x34)));
    require_not_null(token_expect(&tok, &t, token_open));
    require_not_null(token_expect(&tok, &t, token_color));
    expect(rgba_eq(t.value.rgba, make_rgba(0x11, 0x22, 0x33, 0xFF)));
    require_not_null(token_expect(&tok, &t, token_close));
    require_not_null(token_expect(&tok, &t, token_color));
    expect(rgba_eq(t.value.rgba, make_rgba(0x44, 0x55, 0x66, 0x77)));
    require_not_null(token_expect(&tok, &t, token_color));
    expect(rgba_eq(t.value.rgba, make_rgba(0x88, 0x99, 0xAA, 0xFF)));
    require_not_null(token_expect(&tok, &t, token_nil));
    expect(token_ok(&tok));

    static const char *const bad_colors[] = {
        "#", "#123", "#12345", "#1234567", "#123456789",
        "#GGGGGG", "#112233x", "#112233#445566", "#112233\"str\"",
    };
    for (size_t i = 0; i < array_len(bad_colors); ++i) {
        test_scope("bad_color[%zu]", i) {
            test_stderr_clear();
            struct tokenizer etok = {0};
            token_init(&etok, "bad_c", bad_colors[i], strlen(bad_colors[i]));
            expect_eq(token_next(&etok, &t)->type, token_nil);
            expect(!token_ok(&etok));
            char err_buf[256] = {0};
            expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
            expect_not_null(strstr(err_buf, "invalid color literal"));
        }
    }
}

static void t_token_lex_bytes(void)
{
    static const char src[] =
            "%\"\" %\"Zm9v\" %\"Zm9v\n  \t\rYmFy\" ok";
    locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
            token_exact_buf_make(src, sizeof(src) - 1);
    require_not_null(buf.ptr);

    struct tokenizer tok = {0};
    token_init(&tok, "bytes", buf.ptr, buf.len);

    struct token t = {0};
    require_not_null(token_expect(&tok, &t, token_bytes));
    expect_eq(t.value.s.len, 0U);

    require_not_null(token_expect(&tok, &t, token_bytes));
    expect(str_eq(t.value.s, str_lit("Zm9v")));
    expect(t.value.s.str >= buf.ptr && t.value.s.str < buf.ptr + buf.len);

    require_not_null(token_expect(&tok, &t, token_bytes));
    expect(str_eq(t.value.s, str_lit("Zm9v\n  \t\rYmFy")));

    require_not_null(token_expect(&tok, &t, token_symbol));
    expect_eq(t.row, 1U);
    expect_eq(t.col, 17U);
    expect(str_eq(t.value.s, str_lit("ok")));
    require_not_null(token_expect(&tok, &t, token_nil));
    expect(token_ok(&tok));

    // Embedded NUL and non-base64 chars inside %"" must error, and recover after closing ".
    static constexpr char bad_nul[] = "%\"a\0b\" ok";
    {
        test_stderr_clear();
        struct tokenizer ntok = {0};
        token_init(&ntok, "nul_bytes", bad_nul, sizeof(bad_nul) - 1);
        expect_eq(token_next(&ntok, &t)->type, token_nil);
        expect(!token_ok(&ntok));
        char err_buf[256] = {0};
        expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
        expect_not_null(strstr(err_buf, "invalid byte 0x00 in bytes literal"));
        expect_eq(token_next(&ntok, &t)->type, token_symbol);
        expect(str_eq(t.value.s, str_lit("ok")));
    }

    static const char *const bad_bytes[] = {
        "%", "%foo", "%(", "%\"unterm", "%\"bad!\"", "%\"a\\b\"", "%\"a\vb\"",
    };
    for (size_t i = 0; i < array_len(bad_bytes); ++i) {
        test_scope("bad_bytes[%zu]", i) {
            test_stderr_clear();
            struct tokenizer etok = {0};
            token_init(&etok, "bad_b", bad_bytes[i], strlen(bad_bytes[i]));
            expect_eq(token_next(&etok, &t)->type, token_nil);
            expect(!token_ok(&etok));
            char err_buf[256] = {0};
            expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
        }
    }
}

static void t_token_lex_path(void)
{
    static const char src[] =
            "$\"\" $\"assets/stone (1).png\" $\"C:\\\\dir\\\\\\\"file\\\"\" $\"café/🐉.png\"";
    locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
            token_exact_buf_make(src, sizeof(src) - 1);
    require_not_null(buf.ptr);

    struct tokenizer tok = {0};
    token_init(&tok, "paths", buf.ptr, buf.len);

    locus_cleanup(strbuf_free) struct strbuf sb = {0};
    struct token t = {0};

    require_not_null(token_expect(&tok, &t, token_path));
    expect_eq(t.flags, token_flag_nil);
    expect_eq(t.value.s.len, 0U);
    token_str(&t, &sb);
    expect_eq(sb.len, 0U);

    require_not_null(token_expect(&tok, &t, token_path));
    expect_eq(t.flags, token_flag_nil);
    expect(str_eq(t.value.s, str_lit("assets/stone (1).png")));
    expect(t.value.s.str >= buf.ptr && t.value.s.str < buf.ptr + buf.len);

    require_not_null(token_expect(&tok, &t, token_path));
    expect_eq(t.flags, token_flag_escaped);
    token_str(&t, &sb);
    expect_str_eq(strbuf_cstr(&sb), "C:\\dir\\\"file\"");

    require_not_null(token_expect(&tok, &t, token_path));
    expect_eq(t.flags, token_flag_nil);
    token_str(&t, &sb);
    expect_str_eq(strbuf_cstr(&sb), "café/🐉.png");

    require_not_null(token_expect(&tok, &t, token_nil));
    expect(token_ok(&tok));

    // Reject raw NUL, tab, CR, newline, and \n/\t/\r/\q escapes in path literals.
    static constexpr char bad_nul[] = "$\"a\0b\" ok";
    {
        test_stderr_clear();
        struct tokenizer ntok = {0};
        token_init(&ntok, "nul_path", bad_nul, sizeof(bad_nul) - 1);
        expect_eq(token_next(&ntok, &t)->type, token_nil);
        expect(!token_ok(&ntok));
        char err_buf[256] = {0};
        expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
        expect_not_null(strstr(err_buf, "invalid control char in path"));
        expect_eq(token_next(&ntok, &t)->type, token_symbol);
        expect(str_eq(t.value.s, str_lit("ok")));
    }

    static const char *const bad_paths[] = {
        "$", "$foo", "$\"unterm", "$\"a\nb\"", "$\"a\tb\"", "$\"a\rb\"",
        "$\"a\x1f\"", "$\"a\\n\"", "$\"a\\t\"", "$\"a\\r\"", "$\"a\\q\"", "$\"a\\\nb\"",
    };
    for (size_t i = 0; i < array_len(bad_paths); ++i) {
        test_scope("bad_path[%zu]", i) {
            test_stderr_clear();
            struct tokenizer etok = {0};
            token_init(&etok, "bad_p", bad_paths[i], strlen(bad_paths[i]));
            expect_eq(token_next(&etok, &t)->type, token_nil);
            expect(!token_ok(&etok));
            char err_buf[256] = {0};
            expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
        }
    }
}


// -----------------------------------------------------------------------------
// row:col tracking & error diagnostics
// -----------------------------------------------------------------------------

static void t_token_rowcol(void)
{
    // Verify row:col tracking across spaces, tabs (width 8), comments, and newlines.
    locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
            token_exact_buf_lit("a\tb\n  ; comment\n\tc");
    require_not_null(buf.ptr);

    struct tokenizer tok = {0};
    token_init(&tok, "rowcol", buf.ptr, buf.len);

    token_check_next(test_loc_here(), &tok, token_symbol, 0, 0, 0);
    token_check_next(test_loc_here(), &tok, token_symbol, 0, 9, 2);
    token_check_next(test_loc_here(), &tok, token_symbol, 2, 8, 17);
    token_check_next(test_loc_here(), &tok, token_nil, 2, 9, 18);
}

static void t_token_errors_and_sink(void)
{
    // Invalid character skips to delimiter and reports 1-based row:col on stderr.
    {
        test_stderr_clear();
        locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
                token_exact_buf_lit("\n\t!bad ok");
        require_not_null(buf.ptr);

        struct tokenizer tok = {0};
        token_init(&tok, "err.cfg", buf.ptr, buf.len);

        struct token t = {0};
        expect_eq(token_next(&tok, &t)->type, token_nil);
        expect(!token_ok(&tok));

        char err_buf[256] = {0};
        expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
        expect_not_null(strstr(err_buf, "err.cfg:2:9: invalid character for symbol: !"));

        // token_next continues lexing after lex error while token_expect stays latched.
        expect_eq(token_next(&tok, &t)->type, token_symbol);
        expect(str_eq(t.value.s, str_lit("ok")));
        expect(!token_ok(&tok));
        expect_null(token_expect(&tok, &t, token_nil));
    }

    // Invalid color literal skips to delimiter and recovers to "ok".
    {
        test_stderr_clear();
        static constexpr char bad_col[] = "\n\t#bad ok";
        struct tokenizer tok = {0};
        token_init(&tok, "col.cfg", bad_col, sizeof(bad_col) - 1);

        struct token t = {0};
        expect_eq(token_next(&tok, &t)->type, token_nil);
        expect(!token_ok(&tok));

        char err_buf[256] = {0};
        expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
        expect_not_null(strstr(err_buf, "invalid color literal: '#bad'"));

        expect_eq(token_next(&tok, &t)->type, token_symbol);
        expect(str_eq(t.value.s, str_lit("ok")));
    }

    // Bad string escape skips past closing quote and allows token_next to recover "ok".
    {
        test_stderr_clear();
        static constexpr char bad_esc[] = "\"bad\\q\" ok";
        struct tokenizer tok = {0};
        token_init(&tok, "esc.cfg", bad_esc, sizeof(bad_esc) - 1);

        struct token t = {0};
        expect_eq(token_next(&tok, &t)->type, token_nil);
        expect(!token_ok(&tok));

        char err_buf[256] = {0};
        expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
        expect_not_null(strstr(err_buf, "invalid string escape: \\q"));

        expect_eq(token_next(&tok, &t)->type, token_symbol);
        expect(str_eq(t.value.s, str_lit("ok")));
        expect_eq(token_next(&tok, &t)->type, token_nil);
    }

    // Custom error sink captures errors without writing to stderr.
    {
        test_stderr_clear();
        struct token_err_capture cap = {0};
        struct tokenizer tok = {0};
        token_init_err(&tok, "sink.cfg", "123px", 5, token_capture_err_fn, &cap);

        struct token t = {0};
        expect_eq(token_next(&tok, &t)->type, token_nil);
        expect(!token_ok(&tok));
        expect_eq(cap.count, 1U);
        expect_not_null(strstr(cap.last_msg, "invalid number literal"));

        char err_buf[128] = {0};
        expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
    }

    // Null error sink latches token_ok == false silently.
    {
        test_stderr_clear();
        struct tokenizer tok = {0};
        token_init_err(&tok, "quiet.cfg", "\"unterm", 7, nullptr, nullptr);

        struct token t = {0};
        expect_eq(token_next(&tok, &t)->type, token_nil);
        expect(!token_ok(&tok));

        char err_buf[128] = {0};
        expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
    }

    // Long file name (>256 bytes) in token_default_err must clamp safely without overflow.
    {
        test_stderr_clear();
        char long_name[300];
        memset(long_name, 'a', sizeof(long_name) - 1);
        long_name[sizeof(long_name) - 1] = '\0';

        struct tokenizer tok = {0};
        token_init(&tok, long_name, "#", 1);

        struct token t = {0};
        expect_null(token_expect(&tok, &t, token_number));
        expect(!token_ok(&tok));

        char err_buf[512] = {0};
        size_t n = test_stderr_read(err_buf, sizeof(err_buf));
        expect_gt(n, 0U);
        expect_le(n, 256U);
    }
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

static void token_fuzz_ref_advance(
        const char *src, size_t *pos, uint32_t *row, uint32_t *col, size_t target)
{
    while (*pos < target) {
        char c = src[*pos];
        if (c == '\n') { (*row)++; *col = 0; }
        else { *col += (c == '\t' ? 8U : 1U); }
        (*pos)++;
    }
}

static bool token_fuzz_ref_goto_close(
        const char *src, size_t len, size_t *pos)
{
    size_t depth = 1;
    while (depth && *pos < len) {
        while (*pos < len && str_is_space(src[*pos])) (*pos)++;
        if (*pos >= len) break;

        if (src[*pos] == ';') {
            while (*pos < len && src[*pos] != '\n') (*pos)++;
            continue;
        }
        if (src[*pos] == '"') {
            (*pos)++;
            while (*pos < len && src[*pos] != '"' && src[*pos] != '\n') {
                if (src[*pos] == '\\') {
                    (*pos)++;
                    if (*pos >= len || src[*pos] == '\n') break;
                }
                (*pos)++;
            }
            if (*pos < len && src[*pos] == '"') (*pos)++;
            continue;
        }
        if (src[*pos] == '%') {
            (*pos)++;
            if (*pos < len && src[*pos] == '"') {
                (*pos)++;
                while (*pos < len && src[*pos] != '"') (*pos)++;
                if (*pos < len && src[*pos] == '"') (*pos)++;
            }
            continue;
        }
        if (src[*pos] == '$') {
            (*pos)++;
            if (*pos < len && src[*pos] == '"') {
                (*pos)++;
                while (*pos < len && src[*pos] != '"' && src[*pos] != '\n') {
                    if (src[*pos] == '\\') {
                        (*pos)++;
                        if (*pos >= len || src[*pos] == '\n') break;
                    }
                    (*pos)++;
                }
                if (*pos < len && src[*pos] == '"') (*pos)++;
            }
            continue;
        }
        if (src[*pos] == '(') depth++;
        else if (src[*pos] == ')') depth--;
        (*pos)++;
    }
    return depth == 0;
}

static void token_fuzz_check_peek_eq(
        const struct token *peek, const struct token *next)
{
    expect_eq(peek->type, next->type);
    expect_eq(peek->flags, next->flags);
    expect_eq(peek->pos, next->pos);
    expect_eq(peek->row, next->row);
    expect_eq(peek->col, next->col);

    switch (next->type)
    {
    case token_symbol:
    case token_string:
    case token_bytes:
    case token_path:
    case token_comment:
    {
        expect_eq(peek->value.s.str, next->value.s.str);
        expect(str_eq(peek->value.s, next->value.s));
        break;
    }
    case token_color:
    {
        expect(rgba_eq(peek->value.rgba, next->value.rgba));
        break;
    }
    case token_number:
    {
        if (next->flags & token_flag_neg) expect_eq(peek->value.i, next->value.i);
        else expect_eq(peek->value.u, next->value.u);
        break;
    }
    case token_float:
    {
        expect_eq(memcmp(&peek->value.f, &next->value.f, sizeof(double)), 0);
        break;
    }
    default: { break; }
    }
}

static void token_fuzz_check_number(const struct token *t, struct str raw)
{
    if (t->flags & token_flag_neg) {
        expect_eq(t->flags, token_flag_neg);
        expect_gt(raw.len, 0U);
        expect_eq(raw.str[0], '-');
        int64_t ref_i = 0;
        expect(str_parse_i64(raw, &ref_i));
        expect_eq(t->value.i, ref_i);
        return;
    }

    bool is_hex = raw.len >= 2 && raw.str[0] == '0' && raw.str[1] == 'x';
    expect_eq((bool) ((t->flags & token_flag_hex) != 0), is_hex);
    expect_eq(t->flags & ~token_flag_hex, 0U);

    uint64_t ref_u = 0;
    expect(str_parse_u64(raw, &ref_u));
    expect_eq(t->value.u, ref_u);
}

static void token_fuzz_check_token(
        struct tokenizer *tok,
        const struct token *next,
        const char *base,
        size_t len,
        bool comments,
        struct strbuf *sb)
{
    expect(token_type_str(next->type)[0] != '\0');

    switch (next->type)
    {
    case token_symbol:
    {
        expect(token_is_symbol(next->value.s));
        expect_ge((uintptr_t) next->value.s.str, (uintptr_t) base);
        expect_le((uintptr_t) next->value.s.str + next->value.s.len, (uintptr_t) base + len);
        break;
    }
    case token_number:
    {
        struct str raw = make_str(base + next->pos, (size_t) (tok->it - (base + next->pos)));
        token_fuzz_check_number(next, raw);
        break;
    }
    case token_float:
    {
        expect_eq(next->flags, token_flag_nil);
        expect(isfinite(next->value.f));
        struct str raw = make_str(base + next->pos, (size_t) (tok->it - (base + next->pos)));
        double ref_f = 0.0;
        expect(str_parse_f64(raw, &ref_f));
        expect_eq(memcmp(&ref_f, &next->value.f, sizeof(double)), 0);
        break;
    }
    case token_string:
    {
        expect_ge((uintptr_t) next->value.s.str, (uintptr_t) base + 1);
        expect_le((uintptr_t) next->value.s.str + next->value.s.len + 1, (uintptr_t) base + len);
        expect_eq(*(next->value.s.str - 1), '"');
        expect_eq(next->value.s.str[next->value.s.len], '"');
        token_str(next, sb);
        expect_le(sb->len, next->value.s.len);
        expect_eq(strbuf_cstr(sb)[sb->len], '\0');
        bool has_bs = str_has_char(next->value.s, '\\');
        expect_eq((bool) ((next->flags & token_flag_escaped) != 0), has_bs);
        if (!has_bs) expect(str_eq(strbuf_str(sb), next->value.s));
        break;
    }
    case token_color:
    {
        expect_eq(next->flags, token_flag_nil);
        expect_ge((size_t) (tok->it - (base + next->pos)), 7U);
        expect(token_eof(tok) || str_is_space(*tok->it) ||
               *tok->it == '(' || *tok->it == ')' || *tok->it == ';');
        break;
    }
    case token_bytes:
    {
        expect_eq(next->flags, token_flag_nil);
        expect_ge((uintptr_t) next->value.s.str, (uintptr_t) base + 2);
        expect_le((uintptr_t) next->value.s.str + next->value.s.len + 1, (uintptr_t) base + len);
        expect_eq(*(next->value.s.str - 2), '%');
        expect_eq(*(next->value.s.str - 1), '"');
        expect_eq(next->value.s.str[next->value.s.len], '"');
        break;
    }
    case token_path:
    {
        expect_ge((uintptr_t) next->value.s.str, (uintptr_t) base + 2);
        expect_le((uintptr_t) next->value.s.str + next->value.s.len + 1, (uintptr_t) base + len);
        expect_eq(*(next->value.s.str - 2), '$');
        expect_eq(*(next->value.s.str - 1), '"');
        expect_eq(next->value.s.str[next->value.s.len], '"');
        token_str(next, sb);
        for (size_t i = 0; i < sb->len; ++i)
            expect_ge((unsigned char) sb->str[i], 0x20U);
        bool has_bs = str_has_char(next->value.s, '\\');
        expect_eq((bool) ((next->flags & token_flag_escaped) != 0), has_bs);
        if (!has_bs) expect(str_eq(strbuf_str(sb), next->value.s));
        break;
    }
    case token_comment:
    {
        expect(comments);
        expect_ge(next->value.s.len, 1U);
        expect_eq(next->value.s.str[0], ';');
        break;
    }
    case token_close:
    {
        const char *bit = tok->it;
        size_t brow = tok->row, bcol = tok->col;
        expect(token_goto_close(tok, next));
        expect_eq(tok->it, bit);
        expect_eq(tok->row, brow);
        expect_eq(tok->col, bcol);
        break;
    }
    default: { break; }
    }
}

static void token_fuzz_check_sinks(const char *src, size_t len, bool comments)
{
    test_stderr_clear();
    struct token_err_capture cap = {0};
    struct tokenizer ctok = {0};
    token_init_err(&ctok, "cap.cfg", src, len, token_capture_err_fn, &cap);
    token_comments(&ctok, comments);

    struct token t = {0};
    for (size_t i = 0; i <= len + 1; ++i) {
        if (token_next(&ctok, &t)->type == token_nil && token_eof(&ctok)) break;
    }
    bool cok = token_ok(&ctok);
    expect_eq((bool) (cap.count > 0U), (bool) (!cok));
    char err_buf[128] = {0};
    expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0U);

    struct tokenizer ntok = {0};
    token_init_err(&ntok, "null.cfg", src, len, nullptr, nullptr);
    token_comments(&ntok, comments);
    for (size_t i = 0; i <= len + 1; ++i) {
        if (token_next(&ntok, &t)->type == token_nil && token_eof(&ntok)) break;
    }
    expect_eq(token_ok(&ntok), cok);
    expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0U);

    struct tokenizer itok = {0};
    token_init_err(&itok, "inc.cfg", src, len, nullptr, nullptr);
    size_t rpos = 0;
    uint32_t rrow = 0, rcol = 0;
    for (size_t i = 0; i < len; ++i) {
        char next_c = token_inc(&itok);
        char exp_c = (i + 1 < len) ? src[i + 1] : 0;
        expect_eq(next_c, exp_c);
        token_fuzz_ref_advance(src, &rpos, &rrow, &rcol, i + 1);
        expect_eq(itok.row, (size_t) rrow);
        expect_eq(itok.col, (size_t) rcol);
    }
    expect_eq(token_inc(&itok), 0);
    expect(token_eof(&itok));
}

static void token_fuzz_one(const uint8_t *data, size_t len, bool comments)
{
    test_stderr_clear();
    locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
            token_exact_buf_make((const char *) data, len);
    require_not_null(buf.ptr);

    struct tokenizer tok = {0};
    token_init(&tok, "fuzz.cfg", buf.ptr, buf.len);
    token_comments(&tok, comments);

    locus_cleanup(strbuf_free) struct strbuf sb = {0};
    uint32_t ref_row = 0, ref_col = 0;
    size_t ref_pos = 0, steps = 0;

    while (steps <= len + 1) {
        const char *bit = tok.it;
        size_t brow = tok.row, bcol = tok.col;
        struct token peek = {0}, next = {0};
        expect_eq(token_peek(&tok, &peek), &peek);
        expect_eq(tok.it, bit);
        expect_eq(tok.row, brow);
        expect_eq(tok.col, bcol);

        expect_eq(token_next(&tok, &next), &next);
        steps++;
        token_fuzz_check_peek_eq(&peek, &next);

        expect_le((size_t) next.pos, len);
        token_fuzz_ref_advance(buf.ptr, &ref_pos, &ref_row, &ref_col, next.pos);
        expect_eq(next.row, ref_row);
        expect_eq(next.col, ref_col);

        token_fuzz_check_token(&tok, &next, buf.ptr, len, comments, &sb);
        if (next.type == token_open && ((next.pos + steps) & 3) == 0) {
            size_t ref_end = (size_t) (tok.it - buf.ptr);
            bool ref_closed = token_fuzz_ref_goto_close(buf.ptr, len, &ref_end);
            bool closed = token_goto_close(&tok, &next);
            expect_eq(closed, ref_closed);
            expect_eq((size_t) (tok.it - buf.ptr), ref_end);
            if (!closed) expect(token_eof(&tok));
            token_fuzz_ref_advance(buf.ptr, &ref_pos, &ref_row, &ref_col, ref_end);
            expect_eq(tok.row, (size_t) ref_row);
            expect_eq(tok.col, (size_t) ref_col);
        }

        if (next.type == token_nil && token_eof(&tok)) break;
    }

    token_fuzz_ref_advance(buf.ptr, &ref_pos, &ref_row, &ref_col, len);
    expect_eq(tok.row, (size_t) ref_row);
    expect_eq(tok.col, (size_t) ref_col);
    expect_le(steps, len + 1);
    expect(token_eof(&tok));

    char err_buf[256] = {0};
    size_t err_len = test_stderr_read(err_buf, sizeof(err_buf));
    bool ok = token_ok(&tok);
    expect_eq(ok, (bool) (err_len == 0U));
    if (!ok) {
        test_stderr_clear();
        struct token tmp = {0};
        expect_null(token_expect(&tok, &tmp, token_nil));
        expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
    }

    if (len <= 128) token_fuzz_check_sinks(buf.ptr, len, comments);
}

constexpr size_t token_fuzz_stream_cap = 24;

struct token_fuzz_item
{
    enum token_type type;
    enum token_flags flags;
    int64_t i;
    uint64_t u;
    double f;
    struct rgba rgba;
    char text[48];
    size_t text_len;
};

static void token_fuzz_gen_sym(struct test_fuzz *fz, struct token_fuzz_item *it)
{
    static constexpr char head[] =
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_@+-*/=<>:";
    static constexpr char tail[] =
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_@+-*/=<>.:";
    size_t len = test_fuzz_range(fz, 1, 20);
    it->text[0] = head[test_fuzz_index(fz, sizeof(head) - 1)];
    if (it->text[0] == '-' || it->text[0] == '.') it->text[0] = 's';
    for (size_t i = 1; i < len; ++i)
        it->text[i] = tail[test_fuzz_index(fz, sizeof(tail) - 1)];
    it->text[len] = '\0';
    it->text_len = len;
}

static void token_fuzz_emit_item(
        struct test_fuzz *fz, struct strbuf *out, const struct token_fuzz_item *it)
{
    switch (it->type)
    {
    case token_open:    { strbuf_push(out, '('); break; }
    case token_close:   { strbuf_push(out, ')'); break; }
    case token_symbol:  { strbuf_append(out, make_str(it->text, it->text_len)); break; }
    case token_number:
    {
        if (it->flags & token_flag_neg) strbuf_fmt(out, "%ld", it->i);
        else if (it->flags & token_flag_hex) strbuf_fmt(out, "0x%lx", it->u);
        else strbuf_fmt(out, "%lu", it->u);
        break;
    }
    case token_float:
    {
        char buf[64] = {0};
        int n = snprintf(buf, sizeof(buf), "%.17g", it->f);
        if (!memchr(buf, '.', (size_t) n) && !memchr(buf, 'e', (size_t) n))
            strbuf_fmt(out, "%s.0", buf);
        else
            strbuf_append(out, make_str(buf, (size_t) n));
        break;
    }
    case token_string:
    {
        strbuf_push(out, '"');
        for (size_t i = 0; i < it->text_len; ++i) {
            switch (it->text[i])
            {
            case '"':  { strbuf_append_cstr(out, "\\\""); break; }
            case '\\': { strbuf_append_cstr(out, "\\\\"); break; }
            case '\n': { strbuf_append_cstr(out, "\\n"); break; }
            case '\t': { strbuf_append_cstr(out, "\\t"); break; }
            case '\r': { strbuf_append_cstr(out, "\\r"); break; }
            default:   { strbuf_push(out, it->text[i]); break; }
            }
        }
        strbuf_push(out, '"');
        break;
    }
    case token_color:
    {
        locus_cleanup(strbuf_free) struct strbuf hex = {0};
        rgba_fmt_hex(it->rgba, &hex);
        strbuf_append(out, strbuf_str(&hex));
        break;
    }
    case token_bytes:
    {
        strbuf_append_cstr(out, "%\"");
        strbuf_append(out, make_str(it->text, it->text_len));
        strbuf_push(out, '"');
        break;
    }
    case token_path:
    {
        strbuf_append_cstr(out, "$\"");
        for (size_t i = 0; i < it->text_len; ++i) {
            if (it->text[i] == '"' || it->text[i] == '\\')
                strbuf_push(out, '\\');
            strbuf_push(out, it->text[i]);
        }
        strbuf_push(out, '"');
        break;
    }
    case token_comment:
    {
        strbuf_append(out, make_str(it->text, it->text_len));
        strbuf_push(out, '\n');
        return;
    }
    default: { break; }
    }

    static constexpr char ws[] = " \t\n";
    strbuf_push(out, ws[test_fuzz_index(fz, sizeof(ws) - 1)]);
}

static size_t token_fuzz_build_stream(
        struct test_fuzz *fz, struct token_fuzz_item *items, struct strbuf *out)
{
    size_t n = (size_t) test_fuzz_range(fz, 1, token_fuzz_stream_cap - 4);
    size_t count = 0, depth = 0;

    for (size_t i = 0; i < n && count < token_fuzz_stream_cap - 4; ++i) {
        struct token_fuzz_item *it = &items[count++];
        *it = (struct token_fuzz_item) {0};
        uint64_t kind = test_fuzz_range(fz, 0, 9);
        if (kind == 0 && depth < 3) { it->type = token_open; depth++; }
        else if (kind == 1 && depth > 0) { it->type = token_close; depth--; }
        else if (kind == 2) { it->type = token_symbol; token_fuzz_gen_sym(fz, it); }
        else if (kind == 3) {
            it->type = token_number;
            if (test_fuzz_bool(fz)) {
                it->flags = token_flag_neg;
                int64_t v = test_fuzz_edge_i64(fz);
                it->i = v < 0 ? v : -(v == 0 ? 1 : v);
            }
            else {
                it->flags = test_fuzz_bool(fz) ? token_flag_hex : token_flag_nil;
                it->u = test_fuzz_edge_u64(fz);
            }
        }
        else if (kind == 4) {
            it->type = token_float;
            it->f = test_fuzz_f64(fz, -1e6, 1e6);
        }
        else if (kind == 5) {
            it->type = token_string;
            static constexpr char esc[] = "\"\\\n\t\rabcXYZ ";
            it->text_len = test_fuzz_cstr(fz, it->text, sizeof(it->text), esc);
            for (size_t k = 0; k < it->text_len; ++k) {
                char c = it->text[k];
                if (c == '"' || c == '\\' || c == '\n' || c == '\t' || c == '\r') {
                    it->flags = token_flag_escaped;
                    break;
                }
            }
        }
        else if (kind == 6) {
            it->type = token_color;
            it->rgba = make_rgba(
                    (uint8_t) test_fuzz_range(fz, 0, 255),
                    (uint8_t) test_fuzz_range(fz, 0, 255),
                    (uint8_t) test_fuzz_range(fz, 0, 255),
                    (uint8_t) test_fuzz_range(fz, 0, 255));
        }
        else if (kind == 7) {
            it->type = token_bytes;
            static constexpr char b64c[] =
                    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/= \n\t";
            it->text_len = test_fuzz_cstr(fz, it->text, sizeof(it->text), b64c);
        }
        else if (kind == 8) {
            it->type = token_path;
            static constexpr char pathc[] = "\"\\abc/123._ ";
            it->text_len = test_fuzz_cstr(fz, it->text, sizeof(it->text), pathc);
            for (size_t k = 0; k < it->text_len; ++k) {
                if (it->text[k] == '"' || it->text[k] == '\\') {
                    it->flags = token_flag_escaped;
                    break;
                }
            }
        }
        else {
            it->type = token_comment;
            memcpy(it->text, "; cmt", 6);
            it->text_len = 5;
        }
        token_fuzz_emit_item(fz, out, it);
    }

    while (depth-- > 0 && count < token_fuzz_stream_cap) {
        items[count] = (struct token_fuzz_item) { .type = token_close };
        token_fuzz_emit_item(fz, out, &items[count]);
        count++;
    }
    return count;
}

static void token_fuzz_verify_stream(
        const struct token_fuzz_item *items,
        size_t count,
        const struct strbuf *src,
        bool comments)
{
    test_stderr_clear();
    struct tokenizer tok = {0};
    token_init(&tok, "stream.cfg", strbuf_cstr(src), src->len);
    token_comments(&tok, comments);

    locus_cleanup(strbuf_free) struct strbuf sb = {0};
    struct token t = {0};

    for (size_t i = 0; i < count; ++i) {
        const struct token_fuzz_item *exp = &items[i];
        if (!comments && exp->type == token_comment) continue;

        require_not_null(token_expect(&tok, &t, exp->type));
        expect_eq(t.flags, exp->flags);
        if (exp->type == token_symbol || exp->type == token_comment ||
            exp->type == token_bytes)
        {
            expect(str_eq(t.value.s, make_str(exp->text, exp->text_len)));
        }
        else if (exp->type == token_number) {
            if (exp->flags & token_flag_neg) expect_eq(t.value.i, exp->i);
            else expect_eq(t.value.u, exp->u);
        }
        else if (exp->type == token_float) {
            double tol = fabs(exp->f) * 1e-12 + 1e-300;
            expect_near(t.value.f, exp->f, tol);
        }
        else if (exp->type == token_color) {
            expect(rgba_eq(t.value.rgba, exp->rgba));
        }
        else if (exp->type == token_string || exp->type == token_path) {
            token_str(&t, &sb);
            expect(str_eq(strbuf_str(&sb), make_str(exp->text, exp->text_len)));
        }
    }

    require_not_null(token_expect(&tok, &t, token_nil));
    expect(token_eof(&tok));
    expect(token_ok(&tok));
    char err_buf[256] = {0};
    expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
}

static void token_fuzz_roundtrip(struct test_fuzz *fz)
{
    struct token_fuzz_item items[token_fuzz_stream_cap] = {0};
    locus_cleanup(strbuf_free) struct strbuf out = {0};
    size_t count = token_fuzz_build_stream(fz, items, &out);
    token_fuzz_verify_stream(items, count, &out, true);
    token_fuzz_verify_stream(items, count, &out, false);
}

static void t_token_fuzz(void)
{
    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(256);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();

        const uint8_t *in = nullptr;
        size_t len = 0;
        if (test_fuzz_input(&fz, &in, &len)) {
            token_fuzz_one(in, len, (len > 0 && (in[0] & 1)));
            continue;
        }

        token_fuzz_roundtrip(&fz);

        uint8_t buf[512] = {0};
        bool comments = test_fuzz_bool(&fz);
        if (test_fuzz_bool(&fz)) {
            len = test_fuzz_len(&fz, 0, sizeof(buf));
            test_fuzz_bytes(&fz, buf, len);
        }
        else {
            static constexpr char alpha[] =
                    "().:;#%$\"\\\n\t\r -0123456789abcdefABCDEFxX_@+*/=<>";
            len = test_fuzz_cstr(&fz, (char *) buf, sizeof(buf), alpha);
            if (test_fuzz_bool(&fz))
                len = test_fuzz_mutate(&fz, buf, len, sizeof(buf));
        }

        token_fuzz_one(buf, len, comments);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case token_tests[] = {
    test_case(token_type_str),
    test_case(token_empty_and_whitespace),
    test_case(token_comments),
    test_case(token_sym_predicates),
    test_case(token_lex_symbols),
    test_case(token_lex_numbers),
    test_case(token_lex_floats),
    test_case(token_lex_strings_and_unescape),
    test_case(token_exact_eof_edges),
    test_case(token_peek),
    test_case(token_expect),
    test_case(token_goto_close),
    test_case(token_lex_color),
    test_case(token_lex_bytes),
    test_case(token_lex_path),
    test_case(token_rowcol),
    test_case(token_errors_and_sink),
    test_fuzz_case(token_fuzz),
};

#undef token_exact_buf_lit
