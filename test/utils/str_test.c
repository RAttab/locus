/* str_test.c
   Rémi Attab (remi.attab@gmail.com), 29 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// str helpers
// -----------------------------------------------------------------------------

static void str_expect_str_eq(
        struct test_loc loc, struct str got, const char *exp, size_t exp_len)
{
    test_scope_push(loc, "got.len=%zu exp_len=%zu", got.len, exp_len);
    expect_eq(got.len, exp_len);
    if (exp_len) {
        require_not_null(got.str);
        expect_mem_eq(got.str, exp, exp_len);
    }
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// construction, slices, trimming, comparison, search, & hash
// -----------------------------------------------------------------------------

static void t_str_make(void)
{
    struct str nil = str_nil();
    expect(str_is_nil(nil));
    expect(str_empty(nil));
    expect_null(nil.str);
    expect_eq(nil.len, 0U);

    struct str lit = str_lit("hello");
    expect(!str_is_nil(lit));
    expect(!str_empty(lit));
    str_expect_str_eq(test_loc_here(), lit, "hello", 5);

    expect(str_is_nil(make_str(nullptr, 0)));
    expect(str_is_nil(make_str_cstr(nullptr)));
    expect(str_is_nil(make_str_cstr_n(nullptr, 10)));
    str_expect_str_eq(test_loc_here(), make_str_cstr("abc"), "abc", 3);
    str_expect_str_eq(test_loc_here(), make_str_cstr_n("abcdef", 3), "abc", 3);
    str_expect_str_eq(test_loc_here(), make_str_cstr_n("ab", 10), "ab", 2);
}

static void t_str_slice_sub(void)
{
    struct str nil = str_nil();
    struct str s = str_lit("0123456789");

    str_expect_str_eq(test_loc_here(), str_slice(s, 2, 6), "2345", 4);
    str_expect_str_eq(test_loc_here(), str_slice(s, 6, 2), "", 0);
    str_expect_str_eq(test_loc_here(), str_slice(s, 8, 99), "89", 2);
    str_expect_str_eq(test_loc_here(), str_slice(s, 50, 99), "", 0);
    expect(str_is_nil(str_slice(nil, 0, 5)));

    str_expect_str_eq(test_loc_here(), str_sub(s, 3, 4), "3456", 4);
    str_expect_str_eq(test_loc_here(), str_sub(s, 7, 100), "789", 3);
    str_expect_str_eq(test_loc_here(), str_sub(s, 50, 5), "", 0);
    expect(str_is_nil(str_sub(nil, 0, 5)));
}

static void t_str_head_tail_drop(void)
{
    struct str s = str_lit("0123456789");

    str_expect_str_eq(test_loc_here(), str_head(s, 3), "012", 3);
    str_expect_str_eq(test_loc_here(), str_head(s, 0), "", 0);
    str_expect_str_eq(test_loc_here(), str_head(s, 99), "0123456789", 10);

    str_expect_str_eq(test_loc_here(), str_tail(s, 3), "789", 3);
    str_expect_str_eq(test_loc_here(), str_tail(s, 0), "", 0);
    str_expect_str_eq(test_loc_here(), str_tail(s, 99), "0123456789", 10);

    str_expect_str_eq(test_loc_here(), str_drop_head(s, 4), "456789", 6);
    str_expect_str_eq(test_loc_here(), str_drop_head(s, 99), "", 0);
    str_expect_str_eq(test_loc_here(), str_drop_tail(s, 4), "012345", 6);
    str_expect_str_eq(test_loc_here(), str_drop_tail(s, 99), "", 0);
}

static void t_str_trim(void)
{
    struct str nil = str_nil();
    struct str ws = str_lit(" \t\n hello world \r\n ");

    str_expect_str_eq(test_loc_here(), str_trim_left(ws), "hello world \r\n ", 15);
    str_expect_str_eq(test_loc_here(), str_trim_right(ws), " \t\n hello world", 15);
    str_expect_str_eq(test_loc_here(), str_trim(ws), "hello world", 11);
    str_expect_str_eq(test_loc_here(), str_trim(str_lit("   \t\n  ")), "", 0);
    str_expect_str_eq(test_loc_here(), str_trim(str_lit("abc")), "abc", 3);
    expect(str_is_nil(str_trim(nil)));
}

static void t_str_cmp_eq(void)
{
    expect_eq(str_cmp(str_lit("abc"), str_lit("abc")), 0);
    expect_lt(str_cmp(str_lit("ab"), str_lit("abc")), 0);
    expect_gt(str_cmp(str_lit("abc"), str_lit("ab")), 0);
    expect_lt(str_cmp(str_lit("abc"), str_lit("abd")), 0);
    expect_gt(str_cmp(str_lit("abd"), str_lit("abc")), 0);
    expect_eq(str_cmp(str_nil(), str_lit("")), 0);
    expect_lt(str_cmp(str_nil(), str_lit("a")), 0);
    expect_gt(str_cmp(str_lit("a"), str_nil()), 0);

    // Unsigned byte comparison (0x80 > 'a').
    const char hi[] = { (char) 0x80 };
    expect_gt(str_cmp(make_str(hi, 1), str_lit("a")), 0);

    expect(str_eq(str_lit("abc"), str_lit("abc")));
    expect(!str_eq(str_lit("abc"), str_lit("abd")));
    expect(!str_eq(str_lit("ab"), str_lit("abc")));
    expect(str_eq(str_nil(), str_lit("")));

    expect_eq(str_cmp_ci(str_lit("HeLLo"), str_lit("hEllO")), 0);
    expect_lt(str_cmp_ci(str_lit("ab"), str_lit("ABC")), 0);
    expect_gt(str_cmp_ci(str_lit("abD"), str_lit("ABc")), 0);
    expect(str_eq_ci(str_lit("FooBar_1"), str_lit("foobar_1")));
    expect(!str_eq_ci(str_lit("Foo"), str_lit("Bar")));
    expect(!str_eq_ci(str_lit("Foo"), str_lit("Foos")));
}

static void t_str_prefix_suffix(void)
{
    expect(str_starts_with(str_lit("foobar"), str_lit("foo")));
    expect(str_starts_with(str_lit("foobar"), str_lit("")));
    expect(str_starts_with(str_nil(), str_nil()));
    expect(!str_starts_with(str_lit("foo"), str_lit("foobar")));
    expect(!str_starts_with(str_lit("foobar"), str_lit("bar")));

    expect(str_ends_with(str_lit("foobar"), str_lit("bar")));
    expect(str_ends_with(str_lit("foobar"), str_lit("")));
    expect(str_ends_with(str_nil(), str_nil()));
    expect(!str_ends_with(str_lit("bar"), str_lit("foobar")));
    expect(!str_ends_with(str_lit("foobar"), str_lit("foo")));
}

static void t_str_find_contains(void)
{
    expect_eq(str_find(str_lit("hello world"), str_lit("world")), 6U);
    expect_eq(str_find(str_lit("hello world"), str_lit("hello")), 0U);
    expect_eq(str_find(str_lit("hello world"), str_lit("xyz")), 11U);
    expect_eq(str_find(str_lit("hi"), str_lit("hello")), 2U);
    expect_eq(str_find(str_nil(), str_lit("a")), 0U);
    expect_eq(str_find(str_lit("abc"), str_nil()), 0U);

    expect(str_contains(str_lit("hello world"), str_lit("lo wo")));
    expect(str_contains(str_lit("hello"), str_nil()));
    expect(str_contains(str_nil(), str_nil()));
    expect(!str_contains(str_lit("hello"), str_lit("xyz")));
    expect(!str_contains(str_nil(), str_lit("a")));

    expect_eq(str_find_char(str_lit("abcbc"), 'b'), 1U);
    expect_eq(str_find_char(str_lit("abcbc"), 'z'), 5U);
    expect_eq(str_find_char(str_nil(), 'a'), 0U);

    expect_eq(str_rfind_char(str_lit("abcbc"), 'b'), 3U);
    expect_eq(str_rfind_char(str_lit("abcbc"), 'z'), 5U);
    expect_eq(str_rfind_char(str_nil(), 'a'), 0U);

    expect_eq(str_skip_spaces(str_lit("   \t\nabc")), 5U);
    expect_eq(str_skip_spaces(str_lit("abc")), 0U);
    expect_eq(str_skip_spaces(str_lit("   ")), 3U);
    expect_eq(str_skip_spaces(str_nil()), 0U);
}

static void t_str_hash(void)
{
    expect_eq(str_hash(str_nil()), hash_init());
    expect_eq(str_hash(str_lit("locus")), str_hash_lit("locus"));
    expect_ne(str_hash_lit("locus"), str_hash_lit("locut"));
    expect_ne(str_hash_seed(12345, str_lit("a")), str_hash(str_lit("a")));
}

static void t_str_cut(void)
{
    struct str_split cut = str_cut_char(str_lit("a:b:c"), ':');
    expect(cut.ok);
    str_expect_str_eq(test_loc_here(), cut.head, "a", 1);
    str_expect_str_eq(test_loc_here(), cut.tail, "b:c", 3);

    cut = str_rcut_char(str_lit("/dir/sub/file.txt"), '/');
    expect(cut.ok);
    str_expect_str_eq(test_loc_here(), cut.head, "/dir/sub", 8);
    str_expect_str_eq(test_loc_here(), cut.tail, "file.txt", 8);

    cut = str_rcut_char(str_lit("/root"), '/');
    expect(cut.ok);
    expect_eq(cut.head.len, 0U);
    str_expect_str_eq(test_loc_here(), cut.tail, "root", 4);

    cut = str_cut_char(str_lit("plain"), ':');
    expect(!cut.ok);
    str_expect_str_eq(test_loc_here(), cut.head, "plain", 5);
    expect(str_empty(cut.tail));

    cut = str_cut_str(str_lit("one--two--three"), str_lit("--"));
    expect(cut.ok);
    str_expect_str_eq(test_loc_here(), cut.head, "one", 3);
    str_expect_str_eq(test_loc_here(), cut.tail, "two--three", 10);

    cut = str_cut_str(str_lit("one"), str_nil());
    expect(!cut.ok);
    str_expect_str_eq(test_loc_here(), cut.head, "one", 3);
}

static void t_str_next_line(void)
{
    struct str it = str_lit("alpha\r\nbeta\n\ngamma");
    struct str line = {0};
    expect(str_next_line(&it, &line));
    str_expect_str_eq(test_loc_here(), line, "alpha", 5);
    expect(str_next_line(&it, &line));
    str_expect_str_eq(test_loc_here(), line, "beta", 4);
    expect(str_next_line(&it, &line));
    expect_eq(line.len, 0U);
    expect(str_next_line(&it, &line));
    str_expect_str_eq(test_loc_here(), line, "gamma", 5);
    expect(!str_next_line(&it, &line));

    it = str_lit("last\n");
    expect(str_next_line(&it, &line));
    str_expect_str_eq(test_loc_here(), line, "last", 4);
    expect(!str_next_line(&it, &line));

    it = str_nil();
    expect(!str_next_line(&it, &line));
}

static void t_str_next_token(void)
{
    struct str it = str_lit("  one   two\tthree  ");
    struct str tok = {0};
    expect(str_next_token(&it, ' ', &tok));
    str_expect_str_eq(test_loc_here(), tok, "one", 3);
    expect(str_next_token(&it, ' ', &tok));
    str_expect_str_eq(test_loc_here(), tok, "two\tthree", 9);
    expect(!str_next_token(&it, ' ', &tok));

    it = str_lit(",,,");
    expect(!str_next_token(&it, ',', &tok));
    it = str_nil();
    expect(!str_next_token(&it, ',', &tok));
}

static void t_str_hex(void)
{
    for (uint8_t i = 0; i < 16; ++i) {
        char c = str_hexchar(i);
        expect_eq_f(str_charhex(c), i, "hex roundtrip i=%u c='%c'", i, c);
        if (i >= 10)
            expect_eq_f(str_charhex((char) ('a' + (i - 10))), i, "lower hex i=%u", i);
    }
    expect_eq(str_hexchar(0xAB), 'B');
    expect_eq(str_charhex('g'), 0xFFU);
    expect_eq(str_charhex('/'), 0xFFU);
}

static void t_str_char_predicates(void)
{
    expect(str_is_number('-'));
    expect(str_is_number('x'));
    expect(str_is_number('0'));
    expect(str_is_number('9'));
    expect(str_is_number('a'));
    expect(str_is_number('F'));
    expect(!str_is_number('g'));
    expect(!str_is_number('+'));

    expect(str_is_vowel('a'));
    expect(str_is_vowel('Y'));
    expect(!str_is_vowel('b'));
    expect(!str_is_vowel('Z'));

    expect(str_is_upper_case('A'));
    expect(str_is_upper_case('Z'));
    expect(!str_is_upper_case('a'));
    expect(str_is_lower_case('a'));
    expect(str_is_lower_case('z'));
    expect(!str_is_lower_case('A'));

    expect(str_is_space(' '));
    expect(str_is_space('\t'));
    expect(str_is_space('\n'));
    expect(str_is_space('\0'));
    expect(!str_is_space('!'));
    expect(!str_is_space((char) 0x7F));
    expect(!str_is_space((char) 0x80));
    expect(!str_is_space((char) 0xFF));

    expect(str_is_ctrl('\0'));
    expect(str_is_ctrl('\t'));
    expect(str_is_ctrl('\n'));
    expect(str_is_ctrl(0x1F));
    expect(str_is_ctrl(0x7F));
    expect(!str_is_ctrl(' '));
    expect(!str_is_ctrl('~'));
    expect(!str_is_ctrl(0x80));
    expect(!str_is_ctrl(0x00E9));
}

static void t_str_case(void)
{
    expect_eq(str_upper_case('m'), 'M');
    expect_eq(str_upper_case('M'), 'M');
    expect_eq(str_upper_case('5'), '5');
    expect_eq(str_lower_case('M'), 'm');
    expect_eq(str_lower_case('m'), 'm');
    expect_eq(str_lower_case('5'), '5');

    char buf[] = "Hello, World! 123";
    str_to_upper_case(buf, sizeof(buf) - 1);
    expect_str_eq(buf, "HELLO, WORLD! 123");
    str_to_lower_case(buf, sizeof(buf) - 1);
    expect_str_eq(buf, "hello, world! 123");
}


// -----------------------------------------------------------------------------
// strbuf
// -----------------------------------------------------------------------------

static void str_vfmt_helper(struct strbuf *buf, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    (void) strbuf_vfmt(buf, fmt, args);
    va_end(args);
}

static void str_vsetf_helper(struct strbuf *buf, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    (void) strbuf_vsetf(buf, fmt, args);
    va_end(args);
}

static void t_str_strbuf_lifecycle(void)
{
    // {0} valid empty invariants
    struct strbuf empty = {0};
    expect_eq(strbuf_len(&empty), 0U);
    expect_eq(strbuf_cap(&empty), 0U);
    expect(strbuf_empty(&empty));
    expect_str_eq(strbuf_cstr(&empty), "");
    expect_eq(strbuf_str(&empty).len, 0U);
    expect_eq(strbuf_clear(&empty), &empty);
    expect_null(empty.str);
    strbuf_free(&empty);
    strbuf_free(nullptr);

    locus_cleanup(strbuf_free) struct strbuf buf = {0};
    strbuf_init(&buf, 8);
    require_not_null(buf.str);
    expect_eq(strbuf_cap(&buf), 8U);
    expect_eq(strbuf_len(&buf), 0U);
    expect_str_eq(strbuf_cstr(&buf), "");

    strbuf_set_cstr(&buf, "Hello");
    locus_cleanup(strbuf_free) struct strbuf cloned = strbuf_clone(&buf);
    expect_str_eq(strbuf_cstr(&cloned), "Hello");
    expect_ne(cloned.str, buf.str);

    locus_cleanup(strbuf_free) struct strbuf from_nil = strbuf_from(str_nil());
    expect(strbuf_empty(&from_nil));
    expect_null(from_nil.str);
    locus_cleanup(strbuf_free) struct strbuf from_lit = strbuf_from(str_lit("from"));
    expect_str_eq(strbuf_cstr(&from_lit), "from");
}

static void t_str_strbuf_grow_trunc(void)
{
    locus_cleanup(strbuf_free) struct strbuf buf = {0};
    strbuf_init(&buf, 8);

    strbuf_reserve(&buf, 4);
    expect_eq(strbuf_cap(&buf), 8U);
    strbuf_reserve(&buf, 16);
    expect_eq(strbuf_cap(&buf), 16U);

    char *tail = strbuf_grow_tail(&buf, 3);
    memcpy(tail, "abc", 3);
    strbuf_commit(&buf, 3);
    expect_eq(buf.len, 3U);
    expect_str_eq(strbuf_cstr(&buf), "abc");

    strbuf_push(&buf, '!');
    strbuf_append_n(&buf, '.', 3);
    strbuf_trunc(&buf, 100);
    expect_eq(buf.len, 7U);
    strbuf_trunc(&buf, 4);
    expect_eq(buf.len, 4U);
    expect_str_eq(strbuf_cstr(&buf), "abc!");

    expect_eq(strbuf_clear(&buf), &buf);
    expect_eq(buf.len, 0U);
    expect_ge(buf.cap, 16U);
    expect_str_eq(strbuf_cstr(&buf), "");
}

static void t_str_strbuf_push_append(void)
{
    locus_cleanup(strbuf_free) struct strbuf buf = {0};
    strbuf_set_cstr(&buf, "Hello");
    strbuf_append_cstr(&buf, " World");
    expect_str_eq(strbuf_cstr(&buf), "Hello World");

    strbuf_push(&buf, '!');
    expect_str_eq(strbuf_cstr(&buf), "Hello World!");

    strbuf_append_n(&buf, '.', 3);
    expect_str_eq(strbuf_cstr(&buf), "Hello World!...");
}

static void t_str_strbuf_set_case(void)
{
    locus_cleanup(strbuf_free) struct strbuf buf = {0};
    strbuf_set_cstr(&buf, "Hello World");

    locus_cleanup(strbuf_free) struct strbuf cloned = strbuf_clone(&buf);
    strbuf_to_upper(&cloned);
    expect_str_eq(strbuf_cstr(&cloned), "HELLO WORLD");
    expect_str_eq(strbuf_cstr(&buf), "Hello World");
    strbuf_to_lower(&cloned);
    expect_str_eq(strbuf_cstr(&cloned), "hello world");

    // In-place strbuf_set slice.
    strbuf_set(&buf, str_lit("  hello world  "));
    strbuf_set(&buf, str_trim(strbuf_str(&buf)));
    expect_str_eq(strbuf_cstr(&buf), "hello world");
}

static void t_str_strbuf_insert_erase(void)
{
    locus_cleanup(strbuf_free) struct strbuf buf = {0};
    strbuf_set(&buf, str_lit("ad"));
    strbuf_insert(&buf, 1, str_lit("bc"));
    expect_str_eq(strbuf_cstr(&buf), "abcd");
    strbuf_insert_char(&buf, 0, '[');
    strbuf_insert_char(&buf, buf.len, ']');
    expect_str_eq(strbuf_cstr(&buf), "[abcd]");
    strbuf_erase(&buf, 2, 2);
    expect_str_eq(strbuf_cstr(&buf), "[ad]");

    // strbuf_erase on {0}.
    struct strbuf zero_erase = {0};
    strbuf_erase(&zero_erase, 0, 0);
    strbuf_erase(&zero_erase, 0, 10);
    expect_eq(zero_erase.len, 0U);
    expect_null(zero_erase.str);
}

static void t_str_strbuf_replace(void)
{
    locus_cleanup(strbuf_free) struct strbuf buf = {0};
    strbuf_set(&buf, str_lit("[ad]"));
    strbuf_replace(&buf, 1, 2, str_lit("replacement_string_longer_than_before"));
    expect_str_eq(strbuf_cstr(&buf), "[replacement_string_longer_than_before]");
    strbuf_replace(&buf, 1, 37, str_lit("x"));
    expect_str_eq(strbuf_cstr(&buf), "[x]");

    // Boundary cases
    strbuf_set(&buf, str_lit("ab"));
    strbuf_replace(&buf, buf.len, 5, str_lit("cd"));
    expect_str_eq(strbuf_cstr(&buf), "abcd");
    strbuf_replace(&buf, 2, 100, str_lit("XY"));
    expect_str_eq(strbuf_cstr(&buf), "abXY");
    strbuf_replace(&buf, 1, 2, str_lit("12"));
    expect_str_eq(strbuf_cstr(&buf), "a12Y");
    strbuf_set(&buf, str_lit("abcdef"));
    strbuf_replace(&buf, 1, 3, str_lit("X"));
    expect_str_eq(strbuf_cstr(&buf), "aXef");
}

static void t_str_strbuf_fmt_setf(void)
{
    // fmt / vfmt / setf / vsetf (including on {0} and growing > cap)
    locus_cleanup(strbuf_free) struct strbuf fmtb = {0};
    expect_str_eq(strbuf_fmt(&fmtb, "%s", ""), "");
    expect_null(fmtb.str);
    const char *p1 = strbuf_fmt(&fmtb, "n=%d", 7);
    expect_str_eq(p1, "n=7");
    const char *p2 = strbuf_fmt(&fmtb, " str=%s", "0123456789abcdef0123456789abcdef");
    expect_str_eq(p2, " str=0123456789abcdef0123456789abcdef");
    expect_str_eq(strbuf_cstr(&fmtb), "n=7 str=0123456789abcdef0123456789abcdef");

    strbuf_setf(&fmtb, "short:%u", 1U);
    expect_str_eq(strbuf_cstr(&fmtb), "short:1");
    str_vfmt_helper(&fmtb, "+%s", "tail");
    expect_str_eq(strbuf_cstr(&fmtb), "short:1+tail");
    str_vsetf_helper(&fmtb, "re=%d", 99);
    expect_str_eq(strbuf_cstr(&fmtb), "re=99");

    // strbuf_vfmt exact capacity boundary (len == avail - 1 vs len == avail)
    locus_cleanup(strbuf_free) struct strbuf capb = {0};
    strbuf_init(&capb, 16);
    strbuf_set(&capb, str_lit("12345"));
    str_vfmt_helper(&capb, "%s", "abcdefghij");
    expect_eq(capb.len, 15U);
    expect_eq(capb.cap, 16U);
    expect_str_eq(strbuf_cstr(&capb), "12345abcdefghij");

    strbuf_trunc(&capb, 5);
    str_vfmt_helper(&capb, "%s", "abcdefghijk");
    expect_eq(capb.len, 16U);
    expect_gt(capb.cap, 16U);
    expect_str_eq(strbuf_cstr(&capb), "12345abcdefghijk");

    // Self-referencing fmt/setf (short <256B and long >256B)
    locus_cleanup(strbuf_free) struct strbuf alias = {0};
    strbuf_set(&alias, str_lit("hello world"));

    const char *pf_short = strbuf_fmt(&alias, " %s!", strbuf_cstr(&alias));
    expect_str_eq(pf_short, " hello world!");
    expect_str_eq(strbuf_cstr(&alias), "hello world hello world!");

    const char *ps_short = strbuf_setf(&alias, "[%s]", strbuf_cstr(&alias));
    expect_str_eq(ps_short, "[hello world hello world!]");
    expect_str_eq(strbuf_cstr(&alias), "[hello world hello world!]");
    expect_str_eq(strbuf_setf(&alias, "%s", ""), "");
    expect_eq(alias.len, 0U);

    strbuf_clear(&alias);
    strbuf_append_n(&alias, 'X', 300);
    const char *pf_long = strbuf_fmt(&alias, "+%s", strbuf_cstr(&alias));
    expect_eq(alias.len, 601U);
    expect_eq(pf_long, alias.str + 300);
    expect_eq(pf_long[0], '+');
    expect_eq(pf_long[1], 'X');
    expect_eq(pf_long[300], 'X');
    expect_eq(pf_long[301], '\0');

    const char *ps_long = strbuf_setf(&alias, "[%s]", strbuf_cstr(&alias));
    expect_eq(alias.len, 603U);
    expect_eq(ps_long, alias.str);
    expect_eq(ps_long[0], '[');
    expect_eq(ps_long[301], '+');
    expect_eq(ps_long[602], ']');
    expect_eq(ps_long[603], '\0');
}


// -----------------------------------------------------------------------------
// save / load
// -----------------------------------------------------------------------------

static void str_check_load_fail(struct test_loc loc, const void *bytes, size_t len)
{
    test_scope_push(loc, "corrupt bytes len=%zu", len);
    struct save *save = save_mem_alloc();
    require_not_null(save);
    size_t cap = save_cap(save);
    require(len <= cap);
    size_t pad = cap - len;
    if (len) memcpy((uint8_t *) save_bytes(save) + pad, bytes, len);
    save_read_skip(save, pad);

    locus_cleanup(strbuf_free) struct strbuf out = strbuf_from(str_lit("keep"));
    test_stderr_clear();
    expect(!strbuf_load(&out, save));
    expect_eq(out.len, 0U);
    expect_str_eq(strbuf_cstr(&out), "");
    save_mem_free(save);
    test_scope_pop();
}

static void t_str_save_load(void)
{
    struct save *save = save_mem_alloc();
    require_not_null(save);

    locus_cleanup(strbuf_free) struct strbuf big = {0};
    strbuf_append_n(&big, 'A', 5000);
    const char embedded[] = { 'x', '\0', 'y', 'z' };
    struct str bin = make_str(embedded, sizeof(embedded));

    str_save(str_nil(), save);
    str_save(str_lit("hello"), save);
    strbuf_save(&big, save);
    str_save(bin, save);

    size_t written = save_len(save);
    save_mem_reset(save);

    locus_cleanup(strbuf_free) struct strbuf out = {0};
    expect(strbuf_load(&out, save));
    expect_eq(out.len, 0U);
    expect_str_eq(strbuf_cstr(&out), "");

    expect(strbuf_load(&out, save));
    expect_str_eq(strbuf_cstr(&out), "hello");

    expect(strbuf_load(&out, save));
    expect_eq(out.len, 5000U);
    expect_eq(out.str[0], 'A');
    expect_eq(out.str[4999], 'A');
    expect_eq(out.str[5000], '\0');

    expect(strbuf_load(&out, save));
    expect_eq(out.len, sizeof(embedded));
    expect_mem_eq(out.str, embedded, sizeof(embedded));
    expect_eq(save_len(save), written);
    save_mem_free(save);
}

static void t_str_load_corruption(void)
{
    str_check_load_fail(test_loc_here(), nullptr, 0);

    const uint8_t bad_magic[] = { save_magic_vec32 };
    str_check_load_fail(test_loc_here(), bad_magic, sizeof(bad_magic));

    const uint8_t trunc_len[] = { save_magic_str, 0x05, 0x00 };
    str_check_load_fail(test_loc_here(), trunc_len, sizeof(trunc_len));

    const uint8_t huge_len[] = { save_magic_str, 0xFF, 0xFF, 0xFF, 0xFF, 'a', 'b' };
    str_check_load_fail(test_loc_here(), huge_len, sizeof(huge_len));

    const uint8_t trunc_payload[] = { save_magic_str, 0x04, 0x00, 0x00, 0x00, 'a', 'b' };
    str_check_load_fail(test_loc_here(), trunc_payload, sizeof(trunc_payload));

    const uint8_t missing_tail_magic[] = {
        save_magic_str, 0x02, 0x00, 0x00, 0x00, 'a', 'b'
    };
    str_check_load_fail(test_loc_here(), missing_tail_magic, sizeof(missing_tail_magic));

    const uint8_t empty_missing_tail_magic[] = {
        save_magic_str, 0x00, 0x00, 0x00, 0x00
    };
    str_check_load_fail(test_loc_here(), empty_missing_tail_magic, sizeof(empty_missing_tail_magic));

    const uint8_t bad_tail_magic[] = {
        save_magic_str, 0x02, 0x00, 0x00, 0x00, 'a', 'b', save_magic_bits
    };
    str_check_load_fail(test_loc_here(), bad_tail_magic, sizeof(bad_tail_magic));
}


// -----------------------------------------------------------------------------
// integer formatting & parsing
// -----------------------------------------------------------------------------

static void str_check_utoa_case(
        struct test_loc loc, uint64_t val, size_t width, const char *exp)
{
    test_scope_push(loc, "val=%lu width=%zu", val, width);
    char dst[32] = {0};
    size_t n = str_utoa(val, dst, width);
    expect_eq(n, width);
    expect_str_eq(dst, exp);
    test_scope_pop();
}

static void str_check_utox_case(
        struct test_loc loc, uint64_t val, size_t width, const char *exp)
{
    test_scope_push(loc, "val=0x%lx width=%zu", val, width);
    char dst[32] = {0};
    size_t n = str_utox(val, dst, width);
    expect_eq(n, width);
    expect_str_eq(dst, exp);
    test_scope_pop();
}

static void t_str_utoa(void)
{
    str_check_utoa_case(test_loc_here(), 0, 1, "0");
    str_check_utoa_case(test_loc_here(), 0, 5, "00000");
    str_check_utoa_case(test_loc_here(), 42, 4, "0042");
    str_check_utoa_case(test_loc_here(), 12345, 3, "345");
    str_check_utoa_case(test_loc_here(), UINT64_MAX, 20, "18446744073709551615");
    expect_eq(str_utoa(123, nullptr, 0), 0U);

    locus_cleanup(strbuf_free) struct strbuf buf = {0};
    strbuf_utoa(&buf, 42, 0);
    strbuf_push(&buf, ',');
    strbuf_utoa(&buf, 42, 4);
    expect_str_eq(strbuf_cstr(&buf), "42,0042");
}

static void t_str_utox(void)
{
    str_check_utox_case(test_loc_here(), 0, 1, "0");
    str_check_utox_case(test_loc_here(), 0, 4, "0000");
    str_check_utox_case(test_loc_here(), 0x1aF, 4, "01AF");
    str_check_utox_case(test_loc_here(), 0x1234, 2, "34");
    str_check_utox_case(test_loc_here(), UINT64_MAX, 16, "FFFFFFFFFFFFFFFF");
    expect_eq(str_utox(123, nullptr, 0), 0U);

    locus_cleanup(strbuf_free) struct strbuf buf = {0};
    strbuf_utox(&buf, 0x1aF, 0);
    strbuf_push(&buf, ',');
    strbuf_utox(&buf, 0x1aF, 4);
    expect_str_eq(strbuf_cstr(&buf), "1AF,01AF");
}

static void str_check_atod_case(
        struct test_loc loc, struct str src, size_t exp_read, int64_t exp_val)
{
    test_scope_push(loc, "len=%zu", src.len);
    int64_t dst = -999;
    size_t read = str_atod(src, &dst);
    expect_eq(read, exp_read);
    expect_eq(dst, exp_val);
    test_scope_pop();
}

static void str_check_atox_case(
        struct test_loc loc, struct str src, size_t exp_read, uint64_t exp_val)
{
    test_scope_push(loc, "len=%zu", src.len);
    uint64_t dst = 0xDEAD;
    size_t read = str_atox(src, &dst);
    expect_eq(read, exp_read);
    expect_eq(dst, exp_val);
    test_scope_pop();
}

static void str_check_atou_case(
        struct test_loc loc, struct str src, size_t exp_read, uint64_t exp_val)
{
    test_scope_push(loc, "len=%zu", src.len);
    uint64_t dst = 0xDEAD;
    size_t read = str_atou(src, &dst);
    expect_eq(read, exp_read);
    expect_eq(dst, exp_val);
    test_scope_pop();
}

static void str_check_parse_i64_case(
        struct test_loc loc, struct str src, bool exp_ok, int64_t exp_val)
{
    test_scope_push(loc, "len=%zu exp_ok=%d", src.len, exp_ok);
    int64_t dst = -777;
    expect_eq(str_parse_i64(src, &dst), exp_ok);
    expect_eq(dst, exp_ok ? exp_val : 0);
    test_scope_pop();
}

static void str_check_parse_u64_case(
        struct test_loc loc, struct str src, bool exp_ok, uint64_t exp_val)
{
    test_scope_push(loc, "len=%zu exp_ok=%d", src.len, exp_ok);
    uint64_t dst = 0xDEAD;
    expect_eq(str_parse_u64(src, &dst), exp_ok);
    expect_eq(dst, exp_ok ? exp_val : 0ULL);
    test_scope_pop();
}

static void str_check_parse_hex_case(
        struct test_loc loc, struct str src, bool exp_ok, uint64_t exp_val)
{
    test_scope_push(loc, "len=%zu exp_ok=%d", src.len, exp_ok);
    uint64_t dst = 0xDEAD;
    expect_eq(str_parse_hex(src, &dst), exp_ok);
    expect_eq(dst, exp_ok ? exp_val : 0ULL);
    test_scope_pop();
}

static void t_str_atod(void)
{
    str_check_atod_case(test_loc_here(), str_lit(""), 0, 0);
    str_check_atod_case(test_loc_here(), str_nil(), 0, 0);
    str_check_atod_case(test_loc_here(), str_lit("0"), 1, 0);
    str_check_atod_case(test_loc_here(), str_lit("-0"), 2, 0);
    str_check_atod_case(test_loc_here(), str_lit("12345"), 5, 12345);
    str_check_atod_case(test_loc_here(), str_lit("-42xyz"), 3, -42);
    str_check_atod_case(test_loc_here(), str_lit("-"), 0, 0);
    str_check_atod_case(test_loc_here(), str_lit("-abc"), 0, 0);
    str_check_atod_case(test_loc_here(), str_lit("abc"), 0, 0);
    str_check_atod_case(test_loc_here(), str_lit("9223372036854775807"), 19, INT64_MAX);
    str_check_atod_case(test_loc_here(), str_lit("-9223372036854775808"), 20, INT64_MIN);
}

static void t_str_atox(void)
{
    str_check_atox_case(test_loc_here(), str_lit(""), 0, 0);
    str_check_atox_case(test_loc_here(), str_nil(), 0, 0);
    str_check_atox_case(test_loc_here(), str_lit("0"), 1, 0);
    str_check_atox_case(test_loc_here(), str_lit("deadbeef"), 8, 0xdeadbeefULL);
    str_check_atox_case(test_loc_here(), str_lit("DEADBEEF"), 8, 0xdeadbeefULL);
    str_check_atox_case(test_loc_here(), str_lit("0x1a"), 4, 0x1aULL);
    str_check_atox_case(test_loc_here(), str_lit("0x0"), 3, 0ULL);
    str_check_atox_case(test_loc_here(), str_lit("0x"), 0, 0ULL);
    str_check_atox_case(test_loc_here(), str_lit("0xzz"), 0, 0ULL);
    str_check_atox_case(test_loc_here(), str_head(str_lit("0x1a2b"), 4), 4, 0x1aULL);
    str_check_atox_case(test_loc_here(), str_lit("zz"), 0, 0ULL);
    str_check_atox_case(test_loc_here(), str_lit("0xffffffffffffffff"), 18, UINT64_MAX);
}

static void t_str_atou(void)
{
    str_check_atou_case(test_loc_here(), str_lit(""), 0, 0);
    str_check_atou_case(test_loc_here(), str_nil(), 0, 0);
    str_check_atou_case(test_loc_here(), str_lit("0"), 1, 0);
    str_check_atou_case(test_loc_here(), str_lit("9876"), 4, 9876);
    str_check_atou_case(test_loc_here(), str_lit("123abc"), 3, 123);
    str_check_atou_case(test_loc_here(), str_lit("-5"), 0, 0);
    str_check_atou_case(test_loc_here(), str_lit("abc"), 0, 0);
    str_check_atou_case(test_loc_here(), str_lit("0x1a"), 4, 0x1aULL);
    str_check_atou_case(test_loc_here(), str_lit("0xdeadbeef!"), 10, 0xdeadbeefULL);
    str_check_atou_case(test_loc_here(), str_lit("0x0"), 3, 0ULL);
    str_check_atou_case(test_loc_here(), str_lit("0x"), 0, 0ULL);
    str_check_atou_case(test_loc_here(), str_lit("0xzz"), 0, 0ULL);
    str_check_atou_case(test_loc_here(), str_lit("18446744073709551615"), 20, UINT64_MAX);
}

static void t_str_parse_i64(void)
{
    str_check_parse_i64_case(test_loc_here(), str_nil(), false, 0);
    str_check_parse_i64_case(test_loc_here(), str_lit(""), false, 0);
    str_check_parse_i64_case(test_loc_here(), str_lit("-"), false, 0);
    str_check_parse_i64_case(test_loc_here(), str_lit("+"), false, 0);
    str_check_parse_i64_case(test_loc_here(), str_lit("+42"), false, 0);
    str_check_parse_i64_case(test_loc_here(), str_lit("- 1"), false, 0);
    str_check_parse_i64_case(test_loc_here(), str_lit("0x10"), false, 0);
    str_check_parse_i64_case(test_loc_here(), str_lit("0"), true, 0);
    str_check_parse_i64_case(test_loc_here(), str_lit("-0"), true, 0);
    str_check_parse_i64_case(test_loc_here(), str_lit("0042"), true, 42);
    str_check_parse_i64_case(test_loc_here(), str_lit("-00"), true, 0);
    str_check_parse_i64_case(test_loc_here(), str_lit("-42"), true, -42);
    str_check_parse_i64_case(test_loc_here(), str_lit("42x"), false, 0);
    str_check_parse_i64_case(test_loc_here(), str_lit(" 42"), false, 0);
    str_check_parse_i64_case(test_loc_here(), str_lit("9223372036854775807"), true, INT64_MAX);
    str_check_parse_i64_case(test_loc_here(), str_lit("9223372036854775808"), false, 0);
    str_check_parse_i64_case(test_loc_here(), str_lit("-9223372036854775808"), true, INT64_MIN);
    str_check_parse_i64_case(test_loc_here(), str_lit("-9223372036854775809"), false, 0);
}

static void t_str_parse_u64(void)
{
    str_check_parse_u64_case(test_loc_here(), str_nil(), false, 0);
    str_check_parse_u64_case(test_loc_here(), str_lit(""), false, 0);
    str_check_parse_u64_case(test_loc_here(), str_lit("+"), false, 0);
    str_check_parse_u64_case(test_loc_here(), str_lit("+1"), false, 0);
    str_check_parse_u64_case(test_loc_here(), str_lit(" 42"), false, 0);
    str_check_parse_u64_case(test_loc_here(), str_lit("42 "), false, 0);
    str_check_parse_u64_case(test_loc_here(), str_lit("0X1a"), false, 0);
    str_check_parse_u64_case(test_loc_here(), str_lit("0"), true, 0);
    str_check_parse_u64_case(test_loc_here(), str_lit("12345"), true, 12345);
    str_check_parse_u64_case(test_loc_here(), str_lit("123abc"), false, 0);
    str_check_parse_u64_case(test_loc_here(), str_lit("-1"), false, 0);
    str_check_parse_u64_case(test_loc_here(), str_lit("0x1a"), true, 0x1aULL);
    str_check_parse_u64_case(test_loc_here(), str_lit("0x"), false, 0);
    str_check_parse_u64_case(test_loc_here(), str_lit("0x1ag"), false, 0);
    str_check_parse_u64_case(test_loc_here(), str_lit("18446744073709551615"), true, UINT64_MAX);
    str_check_parse_u64_case(test_loc_here(), str_lit("18446744073709551616"), false, 0);
    str_check_parse_u64_case(test_loc_here(), str_lit("99999999999999999999"), false, 0);
}

static void t_str_parse_hex(void)
{
    str_check_parse_hex_case(test_loc_here(), str_nil(), false, 0);
    str_check_parse_hex_case(test_loc_here(), str_lit(""), false, 0);
    str_check_parse_hex_case(test_loc_here(), str_lit("-1"), false, 0);
    str_check_parse_hex_case(test_loc_here(), str_lit(" 1a"), false, 0);
    str_check_parse_hex_case(test_loc_here(), str_lit("0X1a"), false, 0);
    str_check_parse_hex_case(test_loc_here(), str_lit("0x"), false, 0);
    str_check_parse_hex_case(test_loc_here(), str_lit("0x0"), true, 0);
    str_check_parse_hex_case(test_loc_here(), str_lit("deadBEEF"), true, 0xdeadbeefULL);
    str_check_parse_hex_case(test_loc_here(), str_lit("0xdeadBEEF"), true, 0xdeadbeefULL);
    str_check_parse_hex_case(test_loc_here(), str_lit("0xdead!"), false, 0);
    str_check_parse_hex_case(test_loc_here(), str_lit("0x00000000000000001"), true, 1ULL);
    str_check_parse_hex_case(test_loc_here(), str_lit("0xffffffffffffffff"), true, UINT64_MAX);
    str_check_parse_hex_case(test_loc_here(), str_lit("0x10000000000000000"), false, 0);
    str_check_parse_hex_case(test_loc_here(), str_lit("10000000000000000"), false, 0);
}

static void str_check_parse_f64_case(
        struct test_loc loc, struct str src, bool exp_ok, double exp_val)
{
    test_scope_push(loc, "src=\"%.*s\"", (int) src.len, src.str ? src.str : "");
    double dst = 123.456;
    expect_eq(str_parse_f64(src, &dst), exp_ok);
    if (exp_ok) expect_near(dst, exp_val, 1e-12);
    else expect_near(dst, 0.0, 0.0);
    test_scope_pop();
}

static void t_str_parse_f64(void)
{
    str_check_parse_f64_case(test_loc_here(), str_nil(), false, 0.0);
    str_check_parse_f64_case(test_loc_here(), str_lit(""), false, 0.0);
    str_check_parse_f64_case(test_loc_here(), str_lit(" 1.5"), false, 0.0);
    str_check_parse_f64_case(test_loc_here(), str_lit("1.5 "), false, 0.0);
    str_check_parse_f64_case(test_loc_here(), str_lit("1.5px"), false, 0.0);
    str_check_parse_f64_case(test_loc_here(), str_lit("0x1p2"), false, 0.0);
    str_check_parse_f64_case(test_loc_here(), str_lit("-0X1.5p0"), false, 0.0);
    str_check_parse_f64_case(test_loc_here(), str_lit("nan"), false, 0.0);
    str_check_parse_f64_case(test_loc_here(), str_lit("inf"), false, 0.0);
    str_check_parse_f64_case(test_loc_here(), str_lit("-inf"), false, 0.0);
    str_check_parse_f64_case(test_loc_here(), str_lit("1e500"), false, 0.0);
    str_check_parse_f64_case(test_loc_here(), make_str("1.5\0x", 5), false, 0.0);

    char overlong[129];
    memset(overlong, '1', sizeof(overlong));
    overlong[1] = '.';
    str_check_parse_f64_case(test_loc_here(), make_str(overlong, sizeof(overlong)), false, 0.0);

    str_check_parse_f64_case(test_loc_here(), str_lit("0"), true, 0.0);
    str_check_parse_f64_case(test_loc_here(), str_lit("-0.0"), true, 0.0);
    str_check_parse_f64_case(test_loc_here(), str_lit(".5"), true, 0.5);
    str_check_parse_f64_case(test_loc_here(), str_lit("1.5"), true, 1.5);
    str_check_parse_f64_case(test_loc_here(), str_lit("-1.5e-2"), true, -0.015);
    str_check_parse_f64_case(test_loc_here(), str_lit("1e-500"), true, 0.0);
}


// -----------------------------------------------------------------------------
// scaled formatting
// -----------------------------------------------------------------------------

static void str_check_scaled_case(struct test_loc loc, uint64_t val, const char *exp)
{
    test_scope_push(loc, "val=%lu", val);
    char dst[16] = {0};
    size_t n = str_scaled(val, dst, sizeof(dst));
    expect_eq(n, str_scaled_len);
    expect_str_eq(dst, exp);
    for (size_t i = 0; i < str_scaled_len; ++i)
        expect_f(dst[i] >= ' ' && dst[i] <= '~', "non-printable dst[%zu]=0x%02x", i, (uint8_t) dst[i]);
    test_scope_pop();
}

static void str_check_scaled_f_case(struct test_loc loc, double val, const char *exp)
{
    test_scope_push(loc, "val=%g", val);
    char dst[32] = {0};
    size_t n = str_scaled_f(val, dst, sizeof(dst));
    expect_eq(n, strlen(exp));
    expect_str_eq(dst, exp);
    test_scope_pop();
}

static void t_str_scaled(void)
{
    str_check_scaled_case(test_loc_here(), 0ULL, "  0 ");
    str_check_scaled_case(test_loc_here(), 7ULL, "  7 ");
    str_check_scaled_case(test_loc_here(), 42ULL, " 42 ");
    str_check_scaled_case(test_loc_here(), 999ULL, "999 ");
    str_check_scaled_case(test_loc_here(), 1000ULL, "  1K");
    str_check_scaled_case(test_loc_here(), 12345ULL, " 12K");
    str_check_scaled_case(test_loc_here(), 999999ULL, "999K");
    str_check_scaled_case(test_loc_here(), 1000000ULL, "  1M");
    str_check_scaled_case(test_loc_here(), 1000000000ULL, "  1G");
    str_check_scaled_case(test_loc_here(), 1000000000000ULL, "  1?");
    str_check_scaled_case(test_loc_here(), 1000000000000000ULL, "  1?");
    str_check_scaled_case(test_loc_here(), 1000000000000000000ULL, "  1?");
    str_check_scaled_case(test_loc_here(), (uint64_t) INT64_MAX, "  9?");
    str_check_scaled_case(test_loc_here(), (uint64_t) INT64_MIN, "  9?");
    str_check_scaled_case(test_loc_here(), UINT64_MAX, " 18?");

    locus_cleanup(strbuf_free) struct strbuf buf = {0};
    expect_str_eq(strbuf_scaled(&buf, 2500), "  2K");
}

static void t_str_scaled_f(void)
{
    str_check_scaled_f_case(test_loc_here(), 0.0, "  0.00 ");
    str_check_scaled_f_case(test_loc_here(), 1e-18, "  1.00?");
    str_check_scaled_f_case(test_loc_here(), 1e-9, "  1.00n");
    str_check_scaled_f_case(test_loc_here(), 1e-6, "  1.00u");
    str_check_scaled_f_case(test_loc_here(), 1e-3, "  1.00m");
    str_check_scaled_f_case(test_loc_here(), 0.5, "500.00m");
    str_check_scaled_f_case(test_loc_here(), 1.0, "  1.00 ");
    str_check_scaled_f_case(test_loc_here(), 1500.0, "  1.50K");
    str_check_scaled_f_case(test_loc_here(), 1e6, "  1.00M");
    str_check_scaled_f_case(test_loc_here(), 1e9, "  1.00G");
    str_check_scaled_f_case(test_loc_here(), 1e12, "  1.00?");
    str_check_scaled_f_case(test_loc_here(), 1e15, "  1.00?");
    str_check_scaled_f_case(test_loc_here(), INFINITY, "   inf?");

    // Clamping on truncation in str_scaled_f
    char small[4] = {0};
    expect_eq(str_scaled_f(1500.0, nullptr, 0), 0U);
    expect_eq(str_scaled_f(1500.0, small, 1), 0U);
    expect_str_eq(small, "");
    expect_eq(str_scaled_f(1500.0, small, sizeof(small)), 3U);
    expect_str_eq(small, "  1");

    locus_cleanup(strbuf_free) struct strbuf buf = {0};
    expect_str_eq(strbuf_scaled_f(&buf, 1500.0), "  1.50K");
}


// -----------------------------------------------------------------------------
// keycode, rowcol, & utf8
// -----------------------------------------------------------------------------

static void str_check_keycode_shift_case(
        struct test_loc loc, unsigned char in, unsigned char exp)
{
    test_scope_push(loc, "in=%u ('%c')", in, (in >= ' ' && in <= '~') ? in : '.');
    expect_eq((unsigned char) str_keycode_shift(in), exp);
    test_scope_pop();
}

static void t_str_keycode_shift_ops(void)
{
    for (unsigned char c = 'a'; c <= 'z'; ++c)
        str_check_keycode_shift_case(test_loc_here(), c, (unsigned char) (c - 'a' + 'A'));

    for (unsigned char c = 'A'; c <= 'Z'; ++c)
        str_check_keycode_shift_case(test_loc_here(), c, c);

    str_check_keycode_shift_case(test_loc_here(), '1', '!');
    str_check_keycode_shift_case(test_loc_here(), '2', '@');
    str_check_keycode_shift_case(test_loc_here(), '3', '#');
    str_check_keycode_shift_case(test_loc_here(), '4', '$');
    str_check_keycode_shift_case(test_loc_here(), '5', '%');
    str_check_keycode_shift_case(test_loc_here(), '6', '^');
    str_check_keycode_shift_case(test_loc_here(), '7', '&');
    str_check_keycode_shift_case(test_loc_here(), '8', '*');
    str_check_keycode_shift_case(test_loc_here(), '9', '(');
    str_check_keycode_shift_case(test_loc_here(), '0', ')');
    str_check_keycode_shift_case(test_loc_here(), '`', '~');
    str_check_keycode_shift_case(test_loc_here(), '-', '_');
    str_check_keycode_shift_case(test_loc_here(), '=', '+');
    str_check_keycode_shift_case(test_loc_here(), '[', '{');
    str_check_keycode_shift_case(test_loc_here(), ']', '}');
    str_check_keycode_shift_case(test_loc_here(), ';', ':');
    str_check_keycode_shift_case(test_loc_here(), ',', '<');
    str_check_keycode_shift_case(test_loc_here(), '.', '>');
    str_check_keycode_shift_case(test_loc_here(), '/', '?');
    str_check_keycode_shift_case(test_loc_here(), '\\', '|');
    str_check_keycode_shift_case(test_loc_here(), '\'', '\"');

    str_check_keycode_shift_case(test_loc_here(), 0, 0);
    str_check_keycode_shift_case(test_loc_here(), ' ', ' ');
    str_check_keycode_shift_case(test_loc_here(), '{', '{');
    str_check_keycode_shift_case(test_loc_here(), 127, 127);
    str_check_keycode_shift_case(test_loc_here(), 200, 200);
    str_check_keycode_shift_case(test_loc_here(), 255, 255);
}

static void t_str_rowcol(void)
{
    struct rowcol rc = rowcol_from_str(str_nil());
    expect_eq(rc.row, 0U);
    expect_eq(rc.col, 0U);

    rc = rowcol_from_str(str_lit(""));
    expect_eq(rc.row, 0U);
    expect_eq(rc.col, 0U);

    rc = rowcol_from_str(str_lit("hello"));
    expect_eq(rc.row, 0U);
    expect_eq(rc.col, 5U);

    rc = rowcol_from_str(str_lit("a\nbc"));
    expect_eq(rc.row, 1U);
    expect_eq(rc.col, 2U);

    rc = rowcol_from_str(str_lit("a\nb\n"));
    expect_eq(rc.row, 2U);
    expect_eq(rc.col, 0U);

    struct rowcol sum1 = rowcol_add(make_rowcol(2, 5), make_rowcol(0, 3));
    expect_eq(sum1.row, 2U);
    expect_eq(sum1.col, 8U);

    struct rowcol sum2 = rowcol_add(make_rowcol(2, 5), make_rowcol(1, 3));
    expect_eq(sum2.row, 3U);
    expect_eq(sum2.col, 3U);

    expect_eq(rowcol_cmp(make_rowcol(1, 2), make_rowcol(1, 2)), 0);
    expect_lt(rowcol_cmp(make_rowcol(1, 2), make_rowcol(1, 3)), 0);
    expect_gt(rowcol_cmp(make_rowcol(1, 3), make_rowcol(1, 2)), 0);
    expect_lt(rowcol_cmp(make_rowcol(1, 9), make_rowcol(2, 0)), 0);
    expect_gt(rowcol_cmp(make_rowcol(2, 0), make_rowcol(1, 9)), 0);
}

static void t_str_utf8_codec(void)
{
    // Round-trip 1-, 2-, 3-, and 4-byte codepoints.
    static const struct { uint32_t cp; size_t len; } valid[] = {
        { 'A', 1 },
        { 0x00E9, 2 },    // 'é'
        { 0x20AC, 3 },    // '€'
        { 0x1F600, 4 },   // '😀'
        { 0x10FFFF, 4 },
    };

    for (size_t i = 0; i < array_len(valid); ++i) {
        char buf[4] = {0};
        size_t len = str_utf8_encode(valid[i].cp, buf);
        expect_eq(len, valid[i].len);

        const char *it = buf;
        expect_eq(str_utf8_decode(&it, buf + len), valid[i].cp);
        expect_eq(it, buf + len);
    }

    // Invalid codepoints rejected by encoder.
    char buf[4] = {0};
    expect_eq(str_utf8_encode(0xD800, buf), 0U);
    expect_eq(str_utf8_encode(0xDFFF, buf), 0U);
    expect_eq(str_utf8_encode(0x110000, buf), 0U);

    // Invalid sequences yield replacement char without stalling.
    const struct str bad[] = {
        str_lit("\x80"),
        str_lit("\xC0\xAF"),
        str_lit("\xE2\x80"),
        str_lit("\xED\xA0\x80"),
        str_lit("\xF4\x90\x80\x80"),
    };
    for (size_t i = 0; i < array_len(bad); ++i) {
        const char *it = bad[i].str;
        expect_eq(str_utf8_decode(&it, bad[i].str + bad[i].len), str_utf8_replacement);
        expect_eq(it, bad[i].str + 1);
    }
}

static void t_str_utf8_step(void)
{
    // Boundary stepping across "aé€😀": offsets 0, 1, 3, 6, 10.
    const struct str s = str_lit("a\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80");
    expect_eq(str_utf8_next(s, 0), 1U);
    expect_eq(str_utf8_next(s, 1), 3U);
    expect_eq(str_utf8_next(s, 3), 6U);
    expect_eq(str_utf8_next(s, 6), 10U);
    expect_eq(str_utf8_next(s, 10), 10U);

    expect_eq(str_utf8_prev(s, 10), 6U);
    expect_eq(str_utf8_prev(s, 6), 3U);
    expect_eq(str_utf8_prev(s, 3), 1U);
    expect_eq(str_utf8_prev(s, 1), 0U);
    expect_eq(str_utf8_prev(s, 0), 0U);
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

struct str_exact_buf
{
    char *ptr;
    size_t len;
};

static void str_exact_buf_free(struct str_exact_buf *buf)
{
    if (buf && buf->ptr) {
        mem_free(buf->ptr);
        buf->ptr = nullptr;
        buf->len = 0;
    }
}

static struct str_exact_buf str_exact_buf_make(const void *src, size_t len)
{
    char *ptr = mem_alloc(len ? len : 1);
    if (ptr && len && src) memcpy(ptr, src, len);
    return (struct str_exact_buf) { .ptr = ptr, .len = len };
}

static void str_save_cleanup(struct save **save)
{
    if (save && *save) {
        save_mem_free(*save);
        *save = nullptr;
    }
}

static void str_fuzz_check_bounds(struct str base, struct str res)
{
    expect_le(res.len, base.len);
    if (base.str) {
        expect_ge((uintptr_t) res.str, (uintptr_t) base.str);
        expect_le((uintptr_t) res.str + res.len, (uintptr_t) base.str + base.len);
    }
}

static void str_fuzz_check_num_parsers(struct str sub)
{
    int64_t dv = 0;
    size_t dr = str_atod(sub, &dv);
    expect_le(dr, sub.len);
    if (!dr) expect_eq(dv, 0);

    uint64_t uv = 0;
    size_t ur = str_atou(sub, &uv);
    expect_le(ur, sub.len);
    if (!ur) expect_eq(uv, 0ULL);

    uint64_t xv = 0;
    size_t xr = str_atox(sub, &xv);
    expect_le(xr, sub.len);
    if (!xr) expect_eq(xv, 0ULL);

    int64_t pi = 0;
    if (str_parse_i64(sub, &pi)) {
        char tmp[32] = {0};
        int n = snprintf(tmp, sizeof(tmp), "%ld", pi);
        expect_gt(n, 0);
        int64_t pi2 = 0;
        expect(str_parse_i64(make_str(tmp, (size_t) n), &pi2));
        expect_eq(pi2, pi);
    }
    else {
        expect_eq(pi, 0);
    }

    uint64_t pu = 0;
    if (str_parse_u64(sub, &pu)) {
        char tmp[32] = {0};
        expect_eq(str_utoa(pu, tmp, 20), 20U);
        uint64_t pu2 = 0;
        expect(str_parse_u64(make_str(tmp, 20), &pu2));
        expect_eq(pu2, pu);
    }
    else {
        expect_eq(pu, 0ULL);
    }

    uint64_t px = 0;
    if (str_parse_hex(sub, &px)) {
        char tmp[32] = {0};
        expect_eq(str_utox(px, tmp, 16), 16U);
        uint64_t px2 = 0;
        expect(str_parse_hex(make_str(tmp, 16), &px2));
        expect_eq(px2, px);
    }
    else {
        expect_eq(px, 0ULL);
    }
}

static void str_fuzz_check_slice_and_cmp(struct str s, size_t p0, size_t p1)
{
    size_t len = s.len;
    size_t mid = len / 2;

    str_fuzz_check_bounds(s, str_slice(s, p0, p1));
    str_fuzz_check_bounds(s, str_slice(s, p1, p0));
    str_fuzz_check_bounds(s, str_slice(s, 0, len + 7));
    str_fuzz_check_bounds(s, str_slice(s, len + 3, len + 9));
    str_fuzz_check_bounds(s, str_sub(s, p0, p1));
    str_fuzz_check_bounds(s, str_sub(s, len + 5, 10));
    str_fuzz_check_bounds(s, str_head(s, p0));
    str_fuzz_check_bounds(s, str_head(s, len + 5));
    str_fuzz_check_bounds(s, str_tail(s, p0));
    str_fuzz_check_bounds(s, str_tail(s, len + 5));
    str_fuzz_check_bounds(s, str_drop_head(s, p0));
    str_fuzz_check_bounds(s, str_drop_head(s, len + 5));
    str_fuzz_check_bounds(s, str_drop_tail(s, p0));
    str_fuzz_check_bounds(s, str_drop_tail(s, len + 5));
    str_fuzz_check_bounds(s, str_trim_left(s));
    str_fuzz_check_bounds(s, str_trim_right(s));
    str_fuzz_check_bounds(s, str_trim(s));

    expect(str_eq(str_slice(s, 0, len), s));
    expect_eq(str_head(s, p0).len + str_drop_head(s, p0).len, len);
    expect_eq(str_tail(s, p0).len + str_drop_tail(s, p0).len, len);
    expect(str_starts_with(s, str_head(s, p0)));
    expect(str_ends_with(s, str_tail(s, p0)));
    expect(str_eq(str_trim(s), str_trim_left(str_trim_right(s))));

    expect_eq(str_cmp(s, s), 0);
    expect_eq(str_cmp_ci(s, s), 0);
    expect(str_eq(s, s));
    expect(str_eq_ci(s, s));

    struct str pref = str_head(s, mid);
    struct str suff = str_drop_head(s, mid);
    expect_eq(str_cmp(pref, suff), -str_cmp(suff, pref));
    expect_eq(str_cmp_ci(pref, suff), -str_cmp_ci(suff, pref));
    expect_le(str_cmp(pref, s), 0);
    expect(str_contains(s, pref));
    expect(str_contains(s, suff));
    expect_le(str_find(s, suff), mid);

    struct str split_a = str_head(s, p0);
    struct str split_b = str_drop_head(s, p0);
    expect_eq(str_cmp(split_a, split_b), -str_cmp(split_b, split_a));
    expect_eq(str_cmp_ci(split_a, split_b), -str_cmp_ci(split_b, split_a));
}

static void str_fuzz_check_split_and_iter(struct str s, char lead)
{
    const char delims[] = { ' ', '\n', lead };
    for (size_t i = 0; i < array_len(delims); ++i) {
        char delim = delims[i];

        struct str_split cut = str_cut_char(s, delim);
        if (cut.ok) {
            str_fuzz_check_bounds(s, cut.head);
            str_fuzz_check_bounds(s, cut.tail);
            expect_eq(cut.head.len + 1 + cut.tail.len, s.len);
            expect_eq(s.str[cut.head.len], delim);
            expect_eq(str_find_char(cut.head, delim), cut.head.len);
        }
        else {
            expect(str_eq(cut.head, s));
            expect(str_empty(cut.tail));
        }

        struct str_split rcut = str_rcut_char(s, delim);
        if (rcut.ok) {
            str_fuzz_check_bounds(s, rcut.head);
            str_fuzz_check_bounds(s, rcut.tail);
            expect_eq(rcut.head.len + 1 + rcut.tail.len, s.len);
            expect_eq(s.str[rcut.head.len], delim);
            expect_eq(str_rfind_char(rcut.tail, delim), rcut.tail.len);
        }
        else {
            expect(str_eq(rcut.head, s));
            expect(str_empty(rcut.tail));
        }
    }

    struct str line_it = s;
    struct str line = {0};
    size_t line_steps = 0;
    while (true) {
        size_t prev_len = line_it.len;
        if (!str_next_line(&line_it, &line)) break;
        line_steps++;
        expect_le(line_steps, s.len + 1);
        expect_lt(line_it.len, prev_len);
        str_fuzz_check_bounds(s, line);
        expect_eq(str_find_char(line, '\n'), line.len);
        if (line_steps > s.len + 1) break;
    }
    expect(str_empty(line_it));

    const char tok_delims[] = { ' ', s.len ? lead : ',' };
    for (size_t i = 0; i < array_len(tok_delims); ++i) {
        char delim = tok_delims[i];
        struct str tok_it = s;
        struct str tok = {0};
        size_t tok_steps = 0;
        while (true) {
            size_t prev_len = tok_it.len;
            if (!str_next_token(&tok_it, delim, &tok)) break;
            tok_steps++;
            expect_le(tok_steps, s.len + 1);
            expect_gt(tok.len, 0U);
            expect_lt(tok_it.len, prev_len);
            str_fuzz_check_bounds(s, tok);
            expect_eq(str_find_char(tok, delim), tok.len);
            if (tok_steps > s.len + 1) break;
        }
        expect(str_empty(tok_it));
    }
}

static void str_fuzz_check_utf8(struct str s)
{
    const char *it = s.str;
    const char *end = s.str + s.len;
    size_t utf_steps = 0;
    while (it < end) {
        const char *prev = it;
        uint32_t cp = str_utf8_decode(&it, end);
        utf_steps++;
        expect_gt((uintptr_t) it, (uintptr_t) prev);
        expect_le((uintptr_t) it, (uintptr_t) end);
        expect_le(cp, 0x10FFFFU);
        expect(!(cp >= 0xD800U && cp <= 0xDFFFU));

        char enc[4] = {0};
        size_t enc_len = str_utf8_encode(cp, enc);
        expect_ge(enc_len, 1U);
        expect_le(enc_len, 4U);
        const char *eit = enc;
        expect_eq(str_utf8_decode(&eit, enc + enc_len), cp);
        expect_eq(eit, enc + enc_len);

        if (utf_steps > s.len) break;
    }

    size_t pos = 0;
    size_t fwd_steps = 0;
    while (pos < s.len) {
        size_t nxt = str_utf8_next(s, pos);
        fwd_steps++;
        expect_gt(nxt, pos);
        expect_le(nxt, s.len);
        pos = nxt;
        if (fwd_steps > s.len) break;
    }
    expect_eq(str_utf8_next(s, s.len), s.len);
    expect_eq(str_utf8_next(s, s.len + 7), s.len);

    pos = s.len;
    size_t back_steps = 0;
    while (pos > 0) {
        size_t prv = str_utf8_prev(s, pos);
        back_steps++;
        expect_lt(prv, pos);
        pos = prv;
        if (back_steps > s.len) break;
    }
    expect_eq(str_utf8_prev(s, 0), 0U);
    expect_le(str_utf8_prev(s, s.len + 7), s.len);
}

static void str_fuzz_check_strbuf(struct str s, size_t p0, size_t p1, char fill)
{
    size_t mid = s.len / 2;

    locus_cleanup(strbuf_free) struct strbuf sb = {0};
    strbuf_set(&sb, s);
    expect_eq(sb.len, s.len);
    expect_eq(strbuf_cstr(&sb)[sb.len], '\0');
    if (s.len) expect_mem_eq(sb.str, s.str, s.len);

    strbuf_append_n(&sb, fill, s.len % 17);
    expect_eq(strbuf_cstr(&sb)[sb.len], '\0');

    size_t ins_pos = sb.len ? (p0 % (sb.len + 1)) : 0;
    strbuf_insert(&sb, ins_pos, str_head(s, locus_min(s.len, (size_t) 7)));
    expect_eq(strbuf_cstr(&sb)[sb.len], '\0');

    size_t era_pos = sb.len ? (p1 % (sb.len + 1)) : 0;
    strbuf_erase(&sb, era_pos, 5);
    expect_eq(strbuf_cstr(&sb)[sb.len], '\0');

    size_t rep_pos = sb.len ? (mid % (sb.len + 1)) : 0;
    strbuf_replace(&sb, rep_pos, 3, str_tail(s, locus_min(s.len, (size_t) 5)));
    expect_eq(strbuf_cstr(&sb)[sb.len], '\0');

    strbuf_to_upper(&sb);
    expect_eq(strbuf_cstr(&sb)[sb.len], '\0');
    strbuf_to_lower(&sb);
    expect_eq(strbuf_cstr(&sb)[sb.len], '\0');
    strbuf_trunc(&sb, sb.len / 2);
    expect_eq(strbuf_cstr(&sb)[sb.len], '\0');

    locus_cleanup(str_save_cleanup) struct save *save = save_mem_alloc();
    require_not_null(save);
    str_save(s, save);
    save_mem_reset(save);

    locus_cleanup(strbuf_free) struct strbuf loaded = {0};
    expect(strbuf_load(&loaded, save));
    expect_eq(loaded.len, s.len);
    expect_eq(strbuf_cstr(&loaded)[loaded.len], '\0');
    if (s.len) expect_mem_eq(loaded.str, s.str, s.len);
}

static void str_fuzz_one(const uint8_t *data, size_t len)
{
    locus_cleanup(str_exact_buf_free) struct str_exact_buf exact =
            str_exact_buf_make(data, len);
    require_not_null(exact.ptr);

    struct str s = make_str(exact.ptr, len);
    size_t p0 = len ? (data[0] % (len + 1)) : 0;
    size_t p1 = len > 1 ? (data[len - 1] % (len + 1)) : len;
    char lead = len ? (char) data[0] : ':';

    str_fuzz_check_slice_and_cmp(s, p0, p1);
    str_fuzz_check_split_and_iter(s, lead);
    str_fuzz_check_num_parsers(s);
    if (p0 > 0 && p0 < len) str_fuzz_check_num_parsers(str_drop_head(s, p0));
    str_fuzz_check_utf8(s);
    str_fuzz_check_strbuf(s, p0, p1, len ? (char) data[0] : 'a');
}

static void str_fuzz_scaled(struct test_fuzz *fz)
{
    uint64_t uval = test_fuzz_edge_u64(fz);
    char num_buf[32] = {0};
    expect_eq(str_utoa(uval, num_buf, 20), 20U);
    uint64_t parsed_u = 0;
    expect(str_parse_u64(make_str(num_buf, 20), &parsed_u));
    expect_eq(parsed_u, uval);

    expect_eq(str_utox(uval, num_buf, 16), 16U);
    uint64_t parsed_x = 0;
    expect(str_parse_hex(make_str(num_buf, 16), &parsed_x));
    expect_eq(parsed_x, uval);

    int64_t ival = test_fuzz_edge_i64(fz);
    int sn = snprintf(num_buf, sizeof(num_buf), "%ld", ival);
    expect_gt(sn, 0);
    int64_t parsed_i = 0;
    expect(str_parse_i64(make_str(num_buf, (size_t) sn), &parsed_i));
    expect_eq(parsed_i, ival);

    char sc_buf[16] = {0};
    expect_eq(str_scaled(uval, sc_buf, sizeof(sc_buf)), str_scaled_len);
    for (size_t i = 0; i < str_scaled_len; ++i)
        expect(sc_buf[i] >= ' ' && sc_buf[i] <= '~');

    double fval = test_fuzz_bool(fz)
        ? test_fuzz_f64(fz, 0.0, 1e12)
        : test_fuzz_f64(fz, 0.0, 1e-6);
    char sf_buf[32] = {0};
    size_t sfn = str_scaled_f(fval, sf_buf, sizeof(sf_buf));
    expect_gt(sfn, 0U);
    expect_lt(sfn, sizeof(sf_buf));
    expect_eq(sf_buf[sfn], '\0');
}

static size_t str_fuzz_gen_input(struct test_fuzz *fz, uint8_t *buf, size_t cap)
{
    size_t len = 0;
    switch (test_fuzz_range(fz, 0, 5))
    {
    case 0:
    {
        len = test_fuzz_len(fz, 0, cap);
        test_fuzz_bytes(fz, buf, len);
        break;
    }
    case 1:
    {
        len = test_fuzz_len(fz, 0, cap);
        for (size_t i = 0; i < len; ++i) {
            uint64_t kind = test_fuzz_range(fz, 0, 3);
            if (kind == 0) buf[i] = 0x00;
            else if (kind == 1) buf[i] = (uint8_t) test_fuzz_range(fz, 0x80, 0xFF);
            else buf[i] = (uint8_t) test_fuzz_range(fz, 0x01, 0x7F);
        }
        break;
    }
    case 2:
    {
        static constexpr char num_alpha[] = "-0123456789abcdefABCDEFxX+ ";
        len = test_fuzz_cstr(fz, (char *) buf, cap, num_alpha);
        break;
    }
    case 3:
    {
        static constexpr char ws_alpha[] = " \t\r\n,:;/\\ab01";
        len = test_fuzz_cstr(fz, (char *) buf, cap, ws_alpha);
        if (len > 0 && test_fuzz_bool(fz))
            buf[test_fuzz_index(fz, len)] = '\0';
        break;
    }
    case 4:
    {
        len = test_fuzz_utf8(fz, (char *) buf, cap, true);
        break;
    }
    default:
    {
        len = test_fuzz_utf8(fz, (char *) buf, cap, true);
        len = test_fuzz_mutate(fz, buf, len, cap);
        break;
    }
    }
    return len;
}

static void t_str_fuzz(void)
{
    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(256);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();

        const uint8_t *in = nullptr;
        size_t len = 0;
        if (test_fuzz_input(&fz, &in, &len)) {
            str_fuzz_one(in, len);
            continue;
        }

        str_fuzz_scaled(&fz);

        uint8_t buf[512] = {0};
        len = str_fuzz_gen_input(&fz, buf, sizeof(buf));
        str_fuzz_one(buf, len);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------


static const struct test_case str_tests[] = {
    test_case(str_make),
    test_case(str_slice_sub),
    test_case(str_head_tail_drop),
    test_case(str_trim),
    test_case(str_cmp_eq),
    test_case(str_prefix_suffix),
    test_case(str_find_contains),
    test_case(str_hash),
    test_case(str_cut),
    test_case(str_next_line),
    test_case(str_next_token),
    test_case(str_hex),
    test_case(str_char_predicates),
    test_case(str_case),
    test_case(str_strbuf_lifecycle),
    test_case(str_strbuf_grow_trunc),
    test_case(str_strbuf_push_append),
    test_case(str_strbuf_set_case),
    test_case(str_strbuf_insert_erase),
    test_case(str_strbuf_replace),
    test_case(str_strbuf_fmt_setf),
    test_case(str_save_load),
    test_case(str_load_corruption),
    test_case(str_utoa),
    test_case(str_utox),
    test_case(str_atod),
    test_case(str_atox),
    test_case(str_atou),
    test_case(str_parse_i64),
    test_case(str_parse_u64),
    test_case(str_parse_hex),
    test_case(str_parse_f64),
    test_case(str_scaled),
    test_case(str_scaled_f),
    test_case(str_keycode_shift_ops),
    test_case(str_rowcol),
    test_case(str_utf8_codec),
    test_case(str_utf8_step),
    test_fuzz_case(str_fuzz),
};
