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

static void token_ctx_cleanup(struct token_ctx **ctx)
{
    if (ctx && *ctx) {
        token_ctx_free(*ctx);
        *ctx = nullptr;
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
        uint32_t exp_pos,
        uint32_t exp_len)
{
    test_scope_push(loc, "exp_type=%s row=%u col=%u",
            token_type_str(exp_type), exp_row, exp_col);

    struct token t = {0};
    expect_eq(token_next(tok, &t), &t);
    expect_eq(t.type, exp_type);
    expect_eq(t.row, exp_row);
    expect_eq(t.col, exp_col);
    expect_eq(t.pos, exp_pos);
    expect_eq(t.len, exp_len);

    test_scope_pop();
}


// -----------------------------------------------------------------------------
// type names, empty, & comments
// -----------------------------------------------------------------------------

static void token_type_str_test(void)
{
    expect_str_eq(token_type_str(token_nil), "eof");
    expect_str_eq(token_type_str(token_open), "open");
    expect_str_eq(token_type_str(token_close), "close");
    expect_str_eq(token_type_str(token_atom), "atom");
    expect_str_eq(token_type_str(token_atom_make), "atom_make");
    expect_str_eq(token_type_str(token_symbol), "symbol");
    expect_str_eq(token_type_str(token_number), "number");
    expect_str_eq(token_type_str(token_reg), "register");
    expect_str_eq(token_type_str(token_sep), "separator");
    expect_str_eq(token_type_str(token_comment), "comment");
}

static void token_empty_and_whitespace(void)
{
    {
        locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
                token_exact_buf_make("", 0);
        require_not_null(buf.ptr);

        struct tokenizer tok = {0};
        token_init(&tok, buf.ptr, buf.len, nullptr, nullptr);
        expect(token_eof(&tok));
        expect_eq(token_inc(&tok), 0);

        token_check_next(test_loc_here(), &tok, token_nil, 0, 0, 0, 0);
        expect(token_eof(&tok));
    }

    {
        locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
                token_exact_buf_lit("  \t\n \r ");
        require_not_null(buf.ptr);

        struct tokenizer tok = {0};
        token_init(&tok, buf.ptr, buf.len, nullptr, nullptr);
        token_check_next(test_loc_here(), &tok, token_nil, 1, 3, 7, 0);
        expect(token_eof(&tok));
    }
}

static void token_comments_test(void)
{
    {
        locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
                token_exact_buf_lit("; first\n  ; eof comment");
        require_not_null(buf.ptr);

        struct tokenizer tok = {0};
        token_init(&tok, buf.ptr, buf.len, nullptr, nullptr);
        token_check_next(test_loc_here(), &tok, token_nil, 1, 15, 23, 0);
        expect(token_eof(&tok));
    }

    {
        locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
                token_exact_buf_lit("; c1\n; c2");
        require_not_null(buf.ptr);

        struct tokenizer tok = {0};
        token_init(&tok, buf.ptr, buf.len, nullptr, nullptr);
        token_comments(&tok, true);

        token_check_next(test_loc_here(), &tok, token_comment, 0, 0, 0, 4);
        token_check_next(test_loc_here(), &tok, token_comment, 1, 0, 5, 4);
        token_check_next(test_loc_here(), &tok, token_nil, 1, 4, 9, 0);
        expect(token_eof(&tok));
    }
}


// -----------------------------------------------------------------------------
// lexing values
// -----------------------------------------------------------------------------

static void token_lex_symbols_atoms(void)
{
    static const char src[] =
            "( . sym_a @a+b/c=1<2>3* - !atom_x ?make_y "
            "abcdefghijklmnopqrstuvwxyz1234)";
    locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
            token_exact_buf_make(src, sizeof(src) - 1);
    require_not_null(buf.ptr);

    struct tokenizer tok = {0};
    locus_cleanup(token_ctx_cleanup) struct token_ctx *ctx =
            token_ctx_alloc(&tok, "syms", buf.ptr, buf.len);
    require_not_null(ctx);

    struct token t = {0};

    require_not_null(token_expect(&tok, &t, token_open));
    expect_eq(t.len, 1U);

    require_not_null(token_expect(&tok, &t, token_sep));
    expect_eq(t.len, 1U);

    require_not_null(token_expect(&tok, &t, token_symbol));
    expect_str_eq(t.value.s.c, "sym_a");
    expect_eq(t.len, 5U);

    require_not_null(token_expect(&tok, &t, token_symbol));
    expect_str_eq(t.value.s.c, "@a+b/c=1<2>3*");

    require_not_null(token_expect(&tok, &t, token_symbol));
    expect_str_eq(t.value.s.c, "-");
    expect_eq(t.len, 1U);

    require_not_null(token_expect(&tok, &t, token_atom));
    expect_str_eq(t.value.s.c, "atom_x");
    expect_eq(t.len, 7U);

    require_not_null(token_expect(&tok, &t, token_atom_make));
    expect_str_eq(t.value.s.c, "make_y");
    expect_eq(t.len, 7U);

    require_not_null(token_expect(&tok, &t, token_symbol));
    expect_eq(t.len, 30U);
    expect_str_eq(t.value.s.c, "abcdefghijklmnopqrstuvwxyz1234");

    require_not_null(token_expect(&tok, &t, token_close));
    require_not_null(token_expect(&tok, &t, token_nil));

    expect(token_ctx_ok(ctx));
}

static void token_lex_numbers_regs(void)
{
    static const char src[] =
            "$0 $1 $2 $3 "
            "0 42 -42 -0 9223372036854775807 -9223372036854775808 "
            "0x0 0x1aF 0xdeadbeef 0xffffffffffffffff";
    locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
            token_exact_buf_make(src, sizeof(src) - 1);
    require_not_null(buf.ptr);

    struct tokenizer tok = {0};
    locus_cleanup(token_ctx_cleanup) struct token_ctx *ctx =
            token_ctx_alloc(&tok, "nums", buf.ptr, buf.len);
    require_not_null(ctx);

    struct token t = {0};

    for (int64_t r = 0; r < 4; ++r) {
        require_not_null(token_expect(&tok, &t, token_reg));
        expect_eq(t.len, 2U);
        expect_eq(t.value.w, r);
    }

    static const int64_t exp_nums[] = {
        0,
        42,
        -42,
        0,
        INT64_MAX,
        INT64_MIN,
        0,
        0x1aF,
        (int64_t) 0xdeadbeefULL,
        (int64_t) UINT64_MAX,
    };
    for (size_t i = 0; i < array_len(exp_nums); ++i) {
        test_scope("num[%zu]", i) {
            expect_not_null(token_expect(&tok, &t, token_number));
            expect_eq(t.value.w, exp_nums[i]);
        }
    }

    require_not_null(token_expect(&tok, &t, token_nil));
    expect(token_ctx_ok(ctx));
}


// -----------------------------------------------------------------------------
// exact EOF edge cases (unterminated heap buffers for ASan 1-byte OOB detection)
// -----------------------------------------------------------------------------

static void token_check_exact_eof_valid_case(
        struct test_loc loc,
        const char *src,
        size_t len,
        enum token_type exp_type,
        uint32_t exp_len,
        int64_t exp_w,
        const char *exp_sym)
{
    test_scope_push(loc, "type=%s len=%zu", token_type_str(exp_type), len);

    locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
            token_exact_buf_make(src, len);
    locus_cleanup(token_ctx_cleanup) struct token_ctx *ctx = nullptr;
    if (!expect_not_null(buf.ptr)) goto out;

    struct tokenizer tok = {0};
    ctx = token_ctx_alloc(&tok, "eof_ok", buf.ptr, buf.len);
    if (!expect_not_null(ctx)) goto out;

    struct token t = {0};
    expect_eq(token_next(&tok, &t), &t);
    expect_eq(t.type, exp_type);
    expect_eq(t.len, exp_len);
    if (exp_type == token_number || exp_type == token_reg)
        expect_eq(t.value.w, exp_w);
    if (exp_sym)
        expect_str_eq(t.value.s.c, exp_sym);

    expect_eq(token_next(&tok, &t)->type, token_nil);
    expect(token_eof(&tok));
    expect(token_ctx_ok(ctx));

  out:
    test_scope_pop();
}

static void token_check_exact_eof_error_case(
        struct test_loc loc,
        const char *src,
        size_t len,
        enum token_type exp_type,
        const char *exp_err)
{
    test_scope_push(loc, "len=%zu exp_err=\"%s\"", len, exp_err);
    test_stderr_clear();

    locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
            token_exact_buf_make(src, len);
    locus_cleanup(token_ctx_cleanup) struct token_ctx *ctx = nullptr;
    if (!expect_not_null(buf.ptr)) goto out;

    struct tokenizer tok = {0};
    ctx = token_ctx_alloc(&tok, "eof_err", buf.ptr, buf.len);
    if (!expect_not_null(ctx)) goto out;

    struct token t = {0};
    expect_eq(token_next(&tok, &t)->type, exp_type);
    expect(!token_ctx_ok(ctx));

    char err_buf[256] = {0};
    size_t err_len = test_stderr_read(err_buf, sizeof(err_buf));
    expect_gt(err_len, 0U);
    expect_not_null(strstr(err_buf, exp_err));

  out:
    test_scope_pop();
}

static void token_exact_eof_edges(void)
{
    token_check_exact_eof_valid_case(test_loc_here(), "(", 1, token_open, 1, 0, nullptr);
    token_check_exact_eof_valid_case(test_loc_here(), ")", 1, token_close, 1, 0, nullptr);
    token_check_exact_eof_valid_case(test_loc_here(), ".", 1, token_sep, 1, 0, nullptr);
    token_check_exact_eof_valid_case(test_loc_here(), "!", 1, token_atom, 1, 0, "");
    token_check_exact_eof_valid_case(test_loc_here(), "?", 1, token_atom_make, 1, 0, "");
    token_check_exact_eof_valid_case(test_loc_here(), "!a", 2, token_atom, 2, 0, "a");
    token_check_exact_eof_valid_case(test_loc_here(), "?b", 2, token_atom_make, 2, 0, "b");
    token_check_exact_eof_valid_case(test_loc_here(), "foo", 3, token_symbol, 3, 0, "foo");
    token_check_exact_eof_valid_case(test_loc_here(), "123", 3, token_number, 3, 123, nullptr);
    token_check_exact_eof_valid_case(test_loc_here(), "-7", 2, token_number, 2, -7, nullptr);
    token_check_exact_eof_valid_case(test_loc_here(), "0xab", 4, token_number, 4, 0xab, nullptr);
    token_check_exact_eof_valid_case(test_loc_here(), "$3", 2, token_reg, 2, 3, nullptr);

    token_check_exact_eof_error_case(test_loc_here(), "$", 1, token_nil, "invalid register value: eof");
    token_check_exact_eof_error_case(test_loc_here(), "-", 1, token_number, "number was truncated");
    token_check_exact_eof_error_case(test_loc_here(), "0x", 2, token_number, "number was truncated");
    token_check_exact_eof_error_case(test_loc_here(), "0x0xdead", 8, token_number, "number was truncated");
    token_check_exact_eof_error_case(test_loc_here(), "0x0x1", 5, token_number, "number was truncated");

    // Unclosed parens reaching trailing spaces or comment at exact EOF.
    {
        locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
                token_exact_buf_lit("(unclosed   ");
        require_not_null(buf.ptr);
        struct tokenizer tok = {0};
        token_init(&tok, buf.ptr, buf.len, nullptr, nullptr);
        struct token t = {0};
        require_not_null(token_expect(&tok, &t, token_open));
        token_goto_close(&tok, &t);
        expect(token_eof(&tok));
    }

    {
        locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
                token_exact_buf_lit("(unclosed ; cmt");
        require_not_null(buf.ptr);
        struct tokenizer tok = {0};
        token_init(&tok, buf.ptr, buf.len, nullptr, nullptr);
        struct token t = {0};
        require_not_null(token_expect(&tok, &t, token_open));
        token_goto_close(&tok, &t);
        expect(token_eof(&tok));
    }
}


// -----------------------------------------------------------------------------
// peek, expect, & goto_close
// -----------------------------------------------------------------------------

static void token_peek_test(void)
{
    locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
            token_exact_buf_lit("(a b)");
    require_not_null(buf.ptr);

    struct tokenizer tok = {0};
    locus_cleanup(token_ctx_cleanup) struct token_ctx *ctx =
            token_ctx_alloc(&tok, "peek", buf.ptr, buf.len);
    require_not_null(ctx);

    struct token peek = {0};
    expect_eq(token_peek(&tok, &peek), &peek);
    expect_eq(peek.type, token_open);
    expect_eq(tok.it, tok.base);
    expect_eq(tok.row, 0U);
    expect_eq(tok.col, 0U);

    struct token t = {0};
    expect_eq(token_next(&tok, &t)->type, token_open);
    expect_eq(token_peek(&tok, &peek)->type, token_symbol);
    expect_str_eq(peek.value.s.c, "a");
    expect_eq(token_next(&tok, &t)->type, token_symbol);
    expect_str_eq(t.value.s.c, "a");
    expect(token_ctx_ok(ctx));
}

static void token_expect_test(void)
{
    locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
            token_exact_buf_lit("sym 42");
    require_not_null(buf.ptr);

    struct tokenizer tok = {0};
    locus_cleanup(token_ctx_cleanup) struct token_ctx *ctx =
            token_ctx_alloc(&tok, "expect", buf.ptr, buf.len);
    require_not_null(ctx);

    struct token t = {0};
    require_not_null(token_expect(&tok, &t, token_symbol));
    expect_str_eq(t.value.s.c, "sym");
    expect(token_ctx_ok(ctx));

    test_stderr_clear();
    expect_null(token_expect(&tok, &t, token_symbol));
    expect(!token_ctx_ok(ctx));

    char err_buf[256] = {0};
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
    expect_not_null(strstr(err_buf, "unexpected token: number != symbol"));
}

static void token_goto_close_test(void)
{
    locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
            token_exact_buf_lit("(a (b ; (\n c) d) tail");
    require_not_null(buf.ptr);

    struct tokenizer tok = {0};
    locus_cleanup(token_ctx_cleanup) struct token_ctx *ctx =
            token_ctx_alloc(&tok, "nav", buf.ptr, buf.len);
    require_not_null(ctx);

    struct token t = {0};
    require_not_null(token_expect(&tok, &t, token_open));
    token_goto_close(&tok, &t);
    expect(!token_eof(&tok));

    require_not_null(token_expect(&tok, &t, token_symbol));
    expect_str_eq(t.value.s.c, "tail");
    expect_eq(token_next(&tok, &t)->type, token_nil);
    expect(token_ctx_ok(ctx));

    // Calling token_goto_close on an already-closed token is a no-op.
    struct tokenizer tok2 = {0};
    token_init(&tok2, "() next", 7, nullptr, nullptr);
    require_not_null(token_expect(&tok2, &t, token_open));
    require_not_null(token_expect(&tok2, &t, token_close));
    token_goto_close(&tok2, &t);
    require_not_null(token_expect(&tok2, &t, token_symbol));
    expect_str_eq(t.value.s.c, "next");
}


// -----------------------------------------------------------------------------
// row:col tracking & error diagnostics
// -----------------------------------------------------------------------------

static void token_rowcol(void)
{
    // Verify row:col tracking across spaces, tabs (width 8), comments, and newlines.
    locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
            token_exact_buf_lit("a\tb\n  ; comment\n\tc");
    require_not_null(buf.ptr);

    struct tokenizer tok = {0};
    token_init(&tok, buf.ptr, buf.len, nullptr, nullptr);

    token_check_next(test_loc_here(), &tok, token_symbol, 0, 0, 0, 1);
    token_check_next(test_loc_here(), &tok, token_symbol, 0, 9, 2, 1);
    token_check_next(test_loc_here(), &tok, token_symbol, 2, 8, 17, 1);
    token_check_next(test_loc_here(), &tok, token_nil, 2, 9, 18, 0);
}

static void token_errors_and_ctx(void)
{
    // Invalid character skips token and reports 1-based row:col on stderr.
    {
        test_stderr_clear();
        locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
                token_exact_buf_lit("\n\t#bad ok");
        require_not_null(buf.ptr);

        struct tokenizer tok = {0};
        locus_cleanup(token_ctx_cleanup) struct token_ctx *ctx =
                token_ctx_alloc(&tok, "err.cfg", buf.ptr, buf.len);
        require_not_null(ctx);

        struct token t = {0};
        expect_eq(token_next(&tok, &t)->type, token_nil);
        expect(!token_ctx_ok(ctx));

        char err_buf[256] = {0};
        expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
        expect_not_null(strstr(err_buf, "err.cfg:2:9: invalid character for symbol: #"));

        require_not_null(token_expect(&tok, &t, token_symbol));
        expect_str_eq(t.value.s.c, "ok");
    }

    // Overlong symbol, bad registers, truncated numbers, and expect mismatch.
    {
        test_stderr_clear();
        locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
                token_exact_buf_lit("abcdefghijklmnopqrstuvwxyz12345 $9 1-2 0x-1 sym");
        require_not_null(buf.ptr);

        struct tokenizer tok = {0};
        locus_cleanup(token_ctx_cleanup) struct token_ctx *ctx =
                token_ctx_alloc(&tok, "bad.cfg", buf.ptr, buf.len);
        require_not_null(ctx);

        struct token t = {0};
        expect_eq(token_next(&tok, &t)->type, token_symbol);
        expect_eq(t.len, 31U);
        expect_eq(t.value.s.len, 30U);

        expect_eq(token_next(&tok, &t)->type, token_reg);
        expect_eq(t.value.w, 0);

        expect_eq(token_next(&tok, &t)->type, token_number);
        expect_eq(token_next(&tok, &t)->type, token_number);

        expect_null(token_expect(&tok, &t, token_number));
        expect(!token_ctx_ok(ctx));

        char err_buf[512] = {0};
        expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
        expect_not_null(strstr(err_buf, "symbol is too long"));
        expect_not_null(strstr(err_buf, "invalid register value: 9"));
        expect_not_null(strstr(err_buf, "number was truncated"));
        expect_not_null(strstr(err_buf, "unexpected token: symbol != number"));
    }

    // Long file name (>256 bytes) in token_ctx_err must clamp safely without overflow.
    {
        test_stderr_clear();
        char long_name[300];
        memset(long_name, 'a', sizeof(long_name) - 1);
        long_name[sizeof(long_name) - 1] = '\0';

        struct tokenizer tok = {0};
        locus_cleanup(token_ctx_cleanup) struct token_ctx *ctx =
                token_ctx_alloc(&tok, long_name, "!", 1);
        require_not_null(ctx);

        struct token t = {0};
        expect_null(token_expect(&tok, &t, token_number));
        expect(!token_ctx_ok(ctx));

        char err_buf[512] = {0};
        size_t n = test_stderr_read(err_buf, sizeof(err_buf));
        expect_gt(n, 0U);
        expect_le(n, 256U);

        token_ctx_free(ctx);
        ctx = nullptr;
        token_ctx_free(nullptr);
    }
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

static void token_fuzz_one(const uint8_t *data, size_t len, bool comments)
{
    locus_cleanup(token_exact_buf_free) struct token_exact_buf buf =
            token_exact_buf_make((const char *) data, len);
    require_not_null(buf.ptr);

    struct tokenizer tok = {0};
    locus_cleanup(token_ctx_cleanup) struct token_ctx *ctx =
            token_ctx_alloc(&tok, "fuzz.cfg", buf.ptr, buf.len);
    require_not_null(ctx);
    token_comments(&tok, comments);

    uint32_t prev_row = 0;
    uint32_t prev_col = 0;
    size_t steps = 0;

    while (steps <= len + 1) {
        struct token peek = {0};
        struct token next = {0};
        expect_eq(token_peek(&tok, &peek), &peek);
        expect_eq(token_next(&tok, &next), &next);
        steps++;

        expect_eq(peek.type, next.type);
        expect_eq(peek.pos, next.pos);
        expect_eq(peek.len, next.len);
        expect_eq(peek.row, next.row);
        expect_eq(peek.col, next.col);

        expect_le((size_t) next.pos, len);
        expect_le((size_t) next.len, len - (size_t) next.pos);
        expect(next.row > prev_row || (next.row == prev_row && next.col >= prev_col));
        prev_row = next.row;
        prev_col = next.col;

        switch (next.type)
        {
        case token_symbol:
        case token_atom:
        case token_atom_make:
        {
            expect_le(next.value.s.len, symbol_cap);
            if (next.value.s.len < symbol_cap)
                expect_eq(next.value.s.c[next.value.s.len], '\0');
            expect_eq(next.value.s.zero, '\0');
            break;
        }
        case token_reg:
        {
            expect_ge(next.value.w, 0);
            expect_le(next.value.w, 3);
            break;
        }
        case token_comment:
        {
            expect(comments);
            break;
        }
        case token_open:
        {
            if (((next.pos + steps) & 3) == 0) {
                token_goto_close(&tok, &next);
                expect(tok.row > prev_row ||
                       (tok.row == prev_row && tok.col >= prev_col));
                prev_row = (uint32_t) tok.row;
                prev_col = (uint32_t) tok.col;
            }
            break;
        }
        default: { break; }
        }

        if (next.type == token_nil && token_eof(&tok)) break;
    }

    expect_le(steps, len + 1);
    expect(token_eof(&tok));
}

static void token_fuzz(void)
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

        uint8_t buf[512] = {0};
        bool comments = test_fuzz_bool(&fz);
        if (test_fuzz_bool(&fz)) {
            len = test_fuzz_len(&fz, 0, sizeof(buf));
            test_fuzz_bytes(&fz, buf, len);
        }
        else {
            static constexpr char alpha[] =
                    "()!?$.;\n\t\r -0123456789abcdefABCDEFxX_@+*/=<>";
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

#define token_named_case(_name, _fn) { .name = #_name, .fn = (_fn) }

static const struct test_case token_tests[] = {
    token_named_case(token_type_str, token_type_str_test),
    test_case(token_empty_and_whitespace),
    token_named_case(token_comments, token_comments_test),
    test_case(token_lex_symbols_atoms),
    test_case(token_lex_numbers_regs),
    test_case(token_exact_eof_edges),
    token_named_case(token_peek, token_peek_test),
    token_named_case(token_expect, token_expect_test),
    token_named_case(token_goto_close, token_goto_close_test),
    test_case(token_rowcol),
    test_case(token_errors_and_ctx),
    test_fuzz_case(token_fuzz),
};

#undef token_exact_buf_lit
#undef token_named_case
