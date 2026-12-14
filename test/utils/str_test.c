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

static void t_str_osa_dist(void)
{
    expect_eq(str_osa_dist_ci(str_nil(), str_nil(), 2), 0U);
    expect_eq(str_osa_dist_ci(str_lit("abc"), str_nil(), 3), 3U);
    expect_eq(str_osa_dist_ci(str_lit("abc"), str_nil(), 2), 3U);
    expect_eq(str_osa_dist_ci(str_lit("Chair"), str_lit("chair"), 0), 0U);
    expect_eq(str_osa_dist_ci(str_lit("Chair"), str_lit("chari"), 0), 1U);

    // Insert, delete, substitute, and adjacent transposition all cost 1.
    expect_eq(str_osa_dist_ci(str_lit("chair"), str_lit("chari"), 1), 1U);
    expect_eq(str_osa_dist_ci(str_lit("brazier"), str_lit("brazeir"), 1), 1U);
    expect_eq(str_osa_dist_ci(str_lit("barrel"), str_lit("barel"), 1), 1U);
    expect_eq(str_osa_dist_ci(str_lit("barrel"), str_lit("barrell"), 1), 1U);
    expect_eq(str_osa_dist_ci(str_lit("torch"), str_lit("torck"), 1), 1U);
    expect_eq(str_osa_dist_ci(str_lit("taevrn"), str_lit("TAVERN"), 1), 1U);

    // Band cutoff returns max_dist + 1; OSA "ca" -> "abc" costs 3 (no editing a transposed pair).
    expect_eq(str_osa_dist_ci(str_lit("chair"), str_lit("table"), 2), 3U);
    expect_eq(str_osa_dist_ci(str_lit("ca"), str_lit("abc"), 2), 3U);
    expect_eq(str_osa_dist_ci(str_lit("ca"), str_lit("abc"), 3), 3U);

    // Heap path (> 65 chars) with transposition and substitution.
    char long_a[96];
    char long_b[96];
    for (size_t i = 0; i < 80; ++i) {
        long_a[i] = (char) ('a' + (i % 26));
        long_b[i] = long_a[i];
    }
    long_b[40] = long_a[41];
    long_b[41] = long_a[40];
    long_b[75] = 'z';
    expect_eq(str_osa_dist_ci(make_str(long_a, 80), make_str(long_b, 80), 2), 2U);
    expect_eq(str_osa_dist_ci(make_str(long_a, 80), make_str(long_b, 80), 1), 2U);

    // str_alnum_mask_ci lower bound: distinct missing alnum chars <= OSA distance.
    uint64_t m_chair = str_alnum_mask_ci(str_lit("Chair"));
    uint64_t m_chari = str_alnum_mask_ci(str_lit("chari"));
    uint64_t m_table = str_alnum_mask_ci(str_lit("table"));
    expect_eq(m_chair, m_chari);
    expect_eq(u64_pop(m_chair & ~m_table), 4ULL);
    expect_eq(u64_pop(str_alnum_mask_ci(str_lit("a0_z9-!"))), 4ULL);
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

    expect(str_contains_ci(str_lit("Hello World"), str_lit("LO wO")));
    expect(str_contains_ci(str_lit("Hello World"), str_lit("hello")));
    expect(str_contains_ci(str_lit("Hello World"), str_lit("WORLD")));
    expect(str_contains_ci(str_lit("hello"), str_nil()));
    expect(str_contains_ci(str_nil(), str_nil()));
    expect(!str_contains_ci(str_lit("hello"), str_lit("xyz")));
    expect(!str_contains_ci(str_lit("hi"), str_lit("HELLO")));
    expect(!str_contains_ci(str_nil(), str_lit("a")));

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
    expect_eq(str_hash_ci(str_nil()), hash_init());
    expect_eq(str_hash(str_lit("locus")), str_hash_lit("locus"));
    expect_ne(str_hash_lit("locus"), str_hash_lit("locut"));
    expect_ne(str_hash_seed(12345, str_lit("a")), str_hash(str_lit("a")));

    // Exercise every wyhash length regime (1..3, 4..16, 17..48, >48) and
    // verify str_hash_ci() is bit-identical to str_hash() on lowercase input
    // across both stack (<= 256) and heap (> 256) paths.
    static constexpr size_t lens[] = { 1, 2, 3, 4, 7, 8, 9, 15, 16, 17, 32, 48, 49, 96, 256, 257, 320 };
    char upper[320] = {0};
    char lower[320] = {0};
    for (size_t i = 0; i < sizeof(upper); ++i) {
        char base = (char) ('a' + (i % 26));
        lower[i] = base;
        upper[i] = (i & 1U) ? (char) (base - 'a' + 'A') : base;
    }

    for (size_t i = 0; i < array_len(lens); ++i) {
        size_t n = lens[i];
        struct str sl = make_str(lower, n);
        struct str su = make_str(upper, n);
        hash_val hl = str_hash(sl);
        expect_eq_f(str_hash_ci(su), hl, "len=%zu", n);
        expect_eq_f(str_hash_ci(sl), hl, "len=%zu", n);

        // Single-byte mutation at start and end must change the hash.
        char flip[320];
        memcpy(flip, lower, n);
        flip[n - 1] ^= 1;
        expect_ne_f(str_hash(make_str(flip, n)), hl, "tail flip len=%zu", n);
        flip[n - 1] ^= 1;
        flip[0] ^= 1;
        expect_ne_f(str_hash(make_str(flip, n)), hl, "head flip len=%zu", n);
    }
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

    expect(str_is_digit('0'));
    expect(str_is_digit('9'));
    expect(!str_is_digit('/'));
    expect(!str_is_digit(':'));
    expect(!str_is_digit('a'));

    expect(str_is_alpha('A'));
    expect(str_is_alpha('z'));
    expect(!str_is_alpha('0'));
    expect(!str_is_alpha('_'));

    expect(str_is_alnum('A'));
    expect(str_is_alnum('z'));
    expect(str_is_alnum('5'));
    expect(!str_is_alnum('!'));
    expect(!str_is_alnum('/'));
    expect(!str_is_alnum((char) 0x80));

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
    str_check_parse_f64_case(test_loc_here(), make_str(overlong, sizeof(overlong)), true, 1.0 / 0.9);

    str_check_parse_f64_case(test_loc_here(), str_lit("0"), true, 0.0);
    str_check_parse_f64_case(test_loc_here(), str_lit("+0"), true, 0.0);
    str_check_parse_f64_case(test_loc_here(), str_lit("-0.0"), true, 0.0);
    str_check_parse_f64_case(test_loc_here(), str_lit(".5"), true, 0.5);
    str_check_parse_f64_case(test_loc_here(), str_lit("1.5"), true, 1.5);
    str_check_parse_f64_case(test_loc_here(), str_lit("+1.5"), true, 1.5);
    str_check_parse_f64_case(test_loc_here(), str_lit("1e+20"), true, 1e+20);
    str_check_parse_f64_case(test_loc_here(), str_lit("-1.5e-2"), true, -0.015);
    str_check_parse_f64_case(test_loc_here(), str_lit("1e-500"), true, 0.0);
    str_check_parse_f64_case(test_loc_here(), str_lit("1,5"), false, 0.0);

    double neg_zero = 0.0;
    expect(str_parse_f64(str_lit("-0"), &neg_zero));
    expect(neg_zero == 0.0 && signbit(neg_zero) != 0);
}

static uint64_t str_f64_bits(double v)
{
    uint64_t b = 0;
    memcpy(&b, &v, sizeof(b));
    return b;
}

static double str_f64_from_bits(uint64_t b)
{
    double v = 0.0;
    memcpy(&v, &b, sizeof(v));
    return v;
}

static void str_check_fmt_f64_case(
        struct test_loc loc, double val, const char *exp)
{
    test_scope_push(loc, "bits=0x%016lx exp=\"%s\"", str_f64_bits(val), exp);
    char buf[str_f64_cap] = {0};
    size_t n = str_fmt_f64(val, buf, sizeof(buf));
    expect_eq(n, strlen(exp));
    expect_str_eq(buf, exp);

    if (isfinite(val)) {
        double parsed = 0.0;
        expect(str_parse_f64(make_str(buf, n), &parsed));
        expect_eq(str_f64_bits(parsed), str_f64_bits(val));
    }
    test_scope_pop();
}

static void str_check_fmt_f64_roundtrip(struct test_loc loc, uint64_t bits)
{
    test_scope_push(loc, "bits=0x%016lx", bits);
    double val = str_f64_from_bits(bits);
    char buf[str_f64_cap] = {0};
    size_t n = str_fmt_f64(val, buf, sizeof(buf));
    expect_gt(n, 0U);
    expect_lt(n, sizeof(buf));
    expect_eq(buf[n], '\0');

    double parsed = 0.0;
    expect(str_parse_f64(make_str(buf, n), &parsed));
    expect_eq_f(str_f64_bits(parsed), bits, "buf=\"%s\"", buf);
    test_scope_pop();
}

static void t_str_fmt_f64(void)
{
    str_check_fmt_f64_case(test_loc_here(), 0.0, "0");
    str_check_fmt_f64_case(test_loc_here(), -0.0, "-0");
    str_check_fmt_f64_case(test_loc_here(), (double) NAN, "nan");
    str_check_fmt_f64_case(test_loc_here(), -(double) NAN, "nan");
    str_check_fmt_f64_case(test_loc_here(), (double) INFINITY, "inf");
    str_check_fmt_f64_case(test_loc_here(), -(double) INFINITY, "-inf");
    str_check_fmt_f64_case(test_loc_here(), 0.1, "0.1");
    str_check_fmt_f64_case(test_loc_here(), 0.2, "0.2");
    str_check_fmt_f64_case(test_loc_here(), 0.3, "0.3");
    str_check_fmt_f64_case(test_loc_here(), 0.1 + 0.2, "0.30000000000000004");
    str_check_fmt_f64_case(test_loc_here(), 1.5, "1.5");
    str_check_fmt_f64_case(test_loc_here(), 42.0, "42");
    str_check_fmt_f64_case(test_loc_here(), 0.0001, "0.0001");
    str_check_fmt_f64_case(test_loc_here(), 1e-5, "1e-5");
    str_check_fmt_f64_case(test_loc_here(), 1e-10, "1e-10");
    str_check_fmt_f64_case(test_loc_here(), 1e+20, "1e+20");
    str_check_fmt_f64_case(test_loc_here(), -1e+20, "-1e+20");
    str_check_fmt_f64_case(test_loc_here(), DBL_TRUE_MIN, "5e-324");
    str_check_fmt_f64_case(test_loc_here(), DBL_MIN, "2.2250738585072014e-308");
    str_check_fmt_f64_case(test_loc_here(), DBL_MAX, "1.7976931348623157e+308");
    str_check_fmt_f64_case(test_loc_here(), -DBL_MAX, "-1.7976931348623157e+308");

    // Largest subnormal, power-of-2 boundaries, powers of 10, and tie-to-even cases.
    static constexpr uint64_t edge_bits[] = {
        0x000fffffffffffffULL,
        0x3ff0000000000000ULL, // 1.0
        0x3fefffffffffffffULL, // 1.0 - 0.5 ULP (asymmetric mm_shift)
        0x4340000000000000ULL, // 2^53
        0x4340000000000001ULL, // 2^53 + 2
        0x0010000000000000ULL, // DBL_MIN
        0x7fefffffffffffffULL, // DBL_MAX
        0x48152d02c7e14af6ULL, // q=22 exact 5^23 boundary (m2=(5^23-1)/2, e2=77)
        0x48452d02c7e14af6ULL, // q=23 exact 5^23 boundary (e2=80)
        0x44b52d02c7e14af6ULL, // 1e23 tie-to-even boundary
        0x44b52d02c7e14af7ULL,
    };
    for (size_t i = 0; i < array_len(edge_bits); ++i) {
        str_check_fmt_f64_roundtrip(test_loc_here(), edge_bits[i]);
        str_check_fmt_f64_roundtrip(test_loc_here(), edge_bits[i] ^ (1ULL << 63));
    }

    static const double pow_vals[] = {
        ldexp(1.0, -1074), ldexp(1.0, -1022), ldexp(1.0, -52), ldexp(1.0, 0),
        ldexp(1.0, 53), ldexp(1.0, 1023),
        1e-300, 1e-100, 1e-10, 1e-4, 1e-3, 1.0, 1e15, 1e16, 1e17, 1e20, 1e100, 1e308,
    };
    for (size_t i = 0; i < array_len(pow_vals); ++i) {
        uint64_t b = str_f64_bits(pow_vals[i]);
        str_check_fmt_f64_roundtrip(test_loc_here(), b);
        if (b > 0) str_check_fmt_f64_roundtrip(test_loc_here(), b - 1ULL);
        if ((b >> 52) < 0x7FEULL) str_check_fmt_f64_roundtrip(test_loc_here(), b + 1ULL);
    }

    // Truncation len = 0..32 (including nullptr with len = 0).
    expect_eq(str_fmt_f64(1.0, nullptr, 0), 0U);
    static constexpr char trunc_exp[] = "-1.2345678901234567e+100";
    double trunc_val = -1.2345678901234567e+100;
    size_t full_len = sizeof(trunc_exp) - 1;
    for (size_t cap = 0; cap <= 32; ++cap) {
        char buf[33];
        memset(buf, 0x5A, sizeof(buf));
        size_t written = str_fmt_f64(trunc_val, buf, cap);
        if (cap == 0) {
            expect_eq(written, 0U);
            expect_eq(buf[0], 0x5A);
        }
        else {
            size_t exp_w = locus_min(full_len, cap - 1U);
            expect_eq(written, exp_w);
            expect_eq(buf[exp_w], '\0');
            if (exp_w) expect_mem_eq(buf, trunc_exp, exp_w);
        }
    }

    // strbuf_f64 returns pointer to appended float (matching strbuf_fmt / strbuf_scaled_f).
    locus_cleanup(strbuf_free) struct strbuf sb = {0};
    const char *f0 = strbuf_f64(&sb, 0.1);
    expect_eq(f0, sb.str);
    expect_str_eq(f0, "0.1");
    strbuf_push(&sb, ',');
    const char *f1 = strbuf_f64(&sb, -0.0);
    expect_eq(f1, sb.str + 4);
    expect_str_eq(f1, "-0");
    strbuf_push(&sb, ',');
    const char *f2 = strbuf_f64(&sb, 1e+20);
    expect_eq(f2, sb.str + 7);
    expect_str_eq(f2, "1e+20");
    expect_str_eq(strbuf_cstr(&sb), "0.1,-0,1e+20");
}

static void t_str_f64_locale(void)
{
    static const char *const comma_locales[] = {
        "de_DE.UTF-8", "de_DE.utf8", "fr_FR.UTF-8", "fr_FR.utf8",
    };
    locale_t loc = (locale_t) 0;
    for (size_t i = 0; i < array_len(comma_locales); ++i) {
        loc = newlocale(LC_NUMERIC_MASK, comma_locales[i], (locale_t) 0);
        if (loc != (locale_t) 0) break;
    }
    if (loc == (locale_t) 0) return;

    locale_t prev = uselocale(loc);

    char buf[str_f64_cap] = {0};
    expect_eq(str_fmt_f64(1.5, buf, sizeof(buf)), 3U);
    expect_str_eq(buf, "1.5");
    expect_eq(str_fmt_f64(0.1, buf, sizeof(buf)), 3U);
    expect_str_eq(buf, "0.1");

    double parsed = 0.0;
    expect(str_parse_f64(str_lit("1.5"), &parsed));
    expect_eq(str_f64_bits(parsed), str_f64_bits(1.5));
    expect(!str_parse_f64(str_lit("1,5"), &parsed));
    expect_eq(str_f64_bits(parsed), 0ULL);

    locus_cleanup(strbuf_free) struct strbuf cfg_buf = {0};
    {
        locus_cleanup(config_close) struct config wcfg = {0};
        struct writer *w = config_write_mem(&wcfg, &cfg_buf);
        if (expect_not_null(w)) {
            writer_f64(w, 0.1);
            writer_f64(w, 42.0);
            expect(config_commit(&wcfg));
        }
    }
    expect_str_eq(strbuf_cstr(&cfg_buf), "0.1 42.0\n");

    uselocale(prev);
    freelocale(loc);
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

static void t_str_utf8_trunc(void)
{
    expect(str_is_nil(str_utf8_trunc(str_nil(), 8)));
    str_expect_str_eq(test_loc_here(), str_utf8_trunc(str_lit("abcdef"), 3), "abc", 3);
    str_expect_str_eq(test_loc_here(), str_utf8_trunc(str_lit("abcdef"), 6), "abcdef", 6);
    str_expect_str_eq(test_loc_here(), str_utf8_trunc(str_lit("abcdef"), 10), "abcdef", 6);
    str_expect_str_eq(test_loc_here(), str_utf8_trunc(str_lit("abcdef"), 0), "", 0);

    // Multi-byte boundaries across "aé€😀" (offsets 0, 1, 3, 6, 10).
    const struct str s = str_lit("a\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80");
    str_expect_str_eq(test_loc_here(), str_utf8_trunc(s, 0), "", 0);
    str_expect_str_eq(test_loc_here(), str_utf8_trunc(s, 1), "a", 1);
    str_expect_str_eq(test_loc_here(), str_utf8_trunc(s, 2), "a", 1);
    str_expect_str_eq(test_loc_here(), str_utf8_trunc(s, 3), "a\xC3\xA9", 3);
    str_expect_str_eq(test_loc_here(), str_utf8_trunc(s, 4), "a\xC3\xA9", 3);
    str_expect_str_eq(test_loc_here(), str_utf8_trunc(s, 5), "a\xC3\xA9", 3);
    str_expect_str_eq(test_loc_here(), str_utf8_trunc(s, 6), "a\xC3\xA9\xE2\x82\xAC", 6);
    str_expect_str_eq(test_loc_here(), str_utf8_trunc(s, 7), "a\xC3\xA9\xE2\x82\xAC", 6);
    str_expect_str_eq(test_loc_here(), str_utf8_trunc(s, 8), "a\xC3\xA9\xE2\x82\xAC", 6);
    str_expect_str_eq(test_loc_here(), str_utf8_trunc(s, 9), "a\xC3\xA9\xE2\x82\xAC", 6);
    str_expect_str_eq(test_loc_here(), str_utf8_trunc(s, 10), s.str, 10);

    // Leading 2-byte char truncated below its length yields empty string, not broken byte.
    str_expect_str_eq(test_loc_here(), str_utf8_trunc(str_lit("\xC3\xA9"), 1), "", 0);

    // Leading stray continuation bytes and stray continuations after valid prefix.
    const struct str stray = str_lit("\x80\x80\x80");
    str_expect_str_eq(test_loc_here(), str_utf8_trunc(stray, 0), "", 0);
    str_expect_str_eq(test_loc_here(), str_utf8_trunc(stray, 2), "\x80\x80", 2);
    str_expect_str_eq(test_loc_here(), str_utf8_trunc(str_lit("ab\x80"), 2), "ab", 2);
    str_expect_str_eq(test_loc_here(), str_utf8_trunc(str_lit("a\x80\x80"), 2), "a\x80", 2);
    str_expect_str_eq(test_loc_here(), str_utf8_trunc(str_lit("\xC3\xA9\x80"), 2), "\xC3\xA9", 2);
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
        expect_eq(dr, sub.len);
        expect_eq(dv, pi);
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
        expect_eq(ur, sub.len);
        expect_eq(uv, pu);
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
        expect_eq(xr, sub.len);
        expect_eq(xv, px);
        char tmp[32] = {0};
        expect_eq(str_utox(px, tmp, 16), 16U);
        uint64_t px2 = 0;
        expect(str_parse_hex(make_str(tmp, 16), &px2));
        expect_eq(px2, px);
    }
    else {
        expect_eq(px, 0ULL);
    }

    double pf = 0.0;
    if (str_parse_f64(sub, &pf)) {
        expect(isfinite(pf));
        char tmp[64] = {0};
        int n = snprintf(tmp, sizeof(tmp), "%.17g", pf);
        expect_gt(n, 0);
        double pf2 = 0.0;
        expect(str_parse_f64(make_str(tmp, (size_t) n), &pf2));
        expect(isfinite(pf2));
        expect_eq(pf2, pf);
    }
    else {
        expect(pf == 0.0 && !signbit(pf));
    }
}

static void str_fuzz_check_cmp_and_find(struct str a, struct str b)
{
    int c = str_cmp(a, b);
    expect_eq(str_eq(a, b), (bool) (c == 0));
    expect_eq(c, -str_cmp(b, a));

    locus_cleanup(strbuf_free) struct strbuf la = strbuf_from(a);
    locus_cleanup(strbuf_free) struct strbuf lb = strbuf_from(b);
    strbuf_to_lower(&la);
    strbuf_to_lower(&lb);

    int ci = str_cmp_ci(a, b);
    expect_eq(ci, str_cmp(strbuf_str(&la), strbuf_str(&lb)));
    expect_eq(ci, -str_cmp_ci(b, a));
    expect_eq(str_eq_ci(a, b), (bool) (ci == 0));

    size_t idx = str_find(a, b);
    expect_le(idx, a.len);
    expect_eq(str_contains(a, b), (bool) (!b.len || idx < a.len));
    if (idx < a.len && b.len) {
        expect(str_starts_with(str_drop_head(a, idx), b));
        for (size_t i = 0; i < idx; ++i)
            expect(!str_starts_with(str_drop_head(a, i), b));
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

    size_t sp = str_skip_spaces(s);
    expect_le(sp, len);
    expect(str_eq(str_drop_head(s, sp), str_trim_left(s)));
    for (size_t i = 0; i < sp; ++i) expect(str_is_space(s.str[i]));
    if (sp < len) expect(!str_is_space(s.str[sp]));

    char tc = len ? s.str[0] : ' ';
    struct str tlc = str_trim_left_char(s, tc);
    struct str trc = str_trim_right_char(s, tc);
    str_fuzz_check_bounds(s, tlc);
    str_fuzz_check_bounds(s, trc);
    expect(str_eq(str_trim_left_char(tlc, tc), tlc));
    expect(str_eq(str_trim_right_char(trc, tc), trc));
    if (tlc.len) expect_ne(tlc.str[0], tc);
    if (trc.len) expect_ne(trc.str[trc.len - 1], tc);

    struct str pref = str_head(s, mid);
    struct str suff = str_drop_head(s, mid);
    expect(str_eq(str_strip_prefix(s, pref), suff));
    expect(str_eq(str_strip_suffix(s, suff), pref));
    expect(str_eq(str_strip_prefix(s, str_lit("\x01\xFF")),
                  str_starts_with(s, str_lit("\x01\xFF")) ? str_drop_head(s, 2) : s));

    str_fuzz_check_cmp_and_find(s, s);
    str_fuzz_check_cmp_and_find(pref, suff);
    str_fuzz_check_cmp_and_find(s, str_head(s, p0));
    str_fuzz_check_cmp_and_find(s, str_sub(s, p0, p1 % 7));
}

static void str_fuzz_check_hash_rowcol(struct str s, size_t p0, char lead)
{
    expect_eq(str_hash(s), str_hash_seed(hash_init(), s));
    expect_eq(str_hash(s), str_hash(s));
    expect_eq(str_hash_seed(0x9e3779b97f4a7c15ULL, s),
              str_hash_seed(0x9e3779b97f4a7c15ULL, s));
    expect_eq(str_has_char(s, lead), (bool) (str_find_char(s, lead) < s.len));

    locus_cleanup(strbuf_free) struct strbuf cpy = strbuf_from(s);
    expect_eq(str_hash(strbuf_str(&cpy)), str_hash(s));
    if (s.len) {
        size_t cstr_len = strnlen(strbuf_cstr(&cpy), cpy.len);
        size_t lim = p0 < cpy.len ? p0 : cpy.len + 5;
        struct str mn = make_str_cstr_n(strbuf_cstr(&cpy), lim);
        expect_eq(mn.len, locus_min(cstr_len, lim));
        if (mn.len) expect_mem_eq(mn.str, cpy.str, mn.len);
    }
    expect(str_is_nil(make_str_cstr_n(nullptr, 16)));

    char shifted = str_keycode_shift((unsigned char) lead);
    if (lead >= 'a' && lead <= 'z') expect_eq(shifted, lead - 'a' + 'A');

    if (s.len < UINT16_MAX) {
        struct rowcol full = rowcol_from_str(s);
        struct rowcol a = rowcol_from_str(str_head(s, p0));
        struct rowcol b = rowcol_from_str(str_drop_head(s, p0));
        struct rowcol sum = rowcol_add(a, b);
        expect_eq(full.row, sum.row);
        expect_eq(full.col, sum.col);
        expect_eq(rowcol_cmp(full, full), 0);
        expect_eq(rowcol_cmp(a, b), -rowcol_cmp(b, a));
    }
}

static void str_fuzz_check_cut(struct str s, char delim, struct str sdelim)
{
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

    struct str_split scut = str_cut_str(s, sdelim);
    if (scut.ok) {
        str_fuzz_check_bounds(s, scut.head);
        str_fuzz_check_bounds(s, scut.tail);
        expect_eq(scut.head.len + sdelim.len + scut.tail.len, s.len);
        expect_eq(str_find(s, sdelim), scut.head.len);
        expect_mem_eq(s.str + scut.head.len, sdelim.str, sdelim.len);
    }
    else {
        expect(str_eq(scut.head, s));
        expect(str_empty(scut.tail));
    }
}

static void str_fuzz_check_split_and_iter(struct str s, char lead)
{
    const char delims[] = { ' ', '\n', lead };
    for (size_t i = 0; i < array_len(delims); ++i)
        str_fuzz_check_cut(s, delims[i], str_sub(s, i, 2));

    struct str line_it = s;
    struct str line = {0};
    locus_cleanup(strbuf_free) struct strbuf recon = {0};
    while (str_next_line(&line_it, &line)) {
        str_fuzz_check_bounds(s, line);
        expect_eq(str_find_char(line, '\n'), line.len);
        strbuf_append(&recon, line);
        const char *after = line.str + line.len;
        size_t rem = (size_t) ((s.str + s.len) - after);
        if (rem >= 2 && after[0] == '\r' && after[1] == '\n') strbuf_append_cstr(&recon, "\r\n");
        else if (rem >= 1 && after[0] == '\n') strbuf_push(&recon, '\n');
    }
    expect(str_empty(line_it));
    expect(str_eq(strbuf_str(&recon), s));

    const char tok_delims[] = { ' ', s.len ? lead : ',' };
    for (size_t i = 0; i < array_len(tok_delims); ++i) {
        char delim = tok_delims[i];
        struct str tok_it = s;
        struct str tok = {0};
        const char *cursor = s.str;
        while (str_next_token(&tok_it, delim, &tok)) {
            expect_gt(tok.len, 0U);
            str_fuzz_check_bounds(s, tok);
            expect_eq(str_find_char(tok, delim), tok.len);
            for (; cursor < tok.str; ++cursor) expect_eq(*cursor, delim);
            cursor = tok.str + tok.len;
        }
        expect(str_empty(tok_it));
        for (; cursor < s.str + s.len; ++cursor) expect_eq(*cursor, delim);
    }
}

static void str_fuzz_check_utf8(struct str s)
{
    const char *it = s.str;
    const char *end = s.str + s.len;
    size_t utf_steps = 0;
    bool all_valid = true;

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
        expect_eq(enc_len, str_utf8_len(cp));
        expect_ge(enc_len, 1U);
        expect_le(enc_len, 4U);
        const char *eit = enc;
        expect_eq(str_utf8_decode(&eit, enc + enc_len), cp);
        expect_eq(eit, enc + enc_len);

        if ((size_t) (it - prev) != enc_len || memcmp(prev, enc, enc_len) != 0)
            all_valid = false;
        if (utf_steps > s.len) break;
    }

    size_t pos = 0;
    while (pos < s.len) {
        size_t nxt = str_utf8_next(s, pos);
        expect_gt(nxt, pos);
        expect_le(nxt, s.len);
        if (all_valid) {
            const char *dec_it = s.str + pos;
            (void) str_utf8_decode(&dec_it, end);
            expect_eq(nxt, (size_t) (dec_it - s.str));
            expect_eq(str_utf8_prev(s, nxt), pos);
        }
        pos = nxt;
    }
    expect_eq(str_utf8_next(s, s.len), s.len);
    expect_eq(str_utf8_next(s, s.len + 7), s.len);
    expect_eq(str_utf8_prev(s, 0), 0U);
    expect_le(str_utf8_prev(s, s.len + 7), s.len);
}

struct str_fuzz_shadow
{
    char *buf;
    size_t len;
    size_t cap;
};

static void str_fuzz_shadow_free(struct str_fuzz_shadow *sh)
{
    if (sh && sh->buf) {
        mem_free(sh->buf);
        *sh = (struct str_fuzz_shadow) {0};
    }
}

static void str_fuzz_shadow_replace(
        struct str_fuzz_shadow *sh, size_t pos, size_t len, const char *src, size_t rlen)
{
    if (len > sh->len - pos) len = sh->len - pos;
    size_t tail = sh->len - (pos + len);
    size_t need = pos + rlen + tail + 1;
    if (need > sh->cap) {
        size_t ncap = sh->cap ? sh->cap : 32;
        while (ncap < need) ncap *= 2;
        sh->buf = mem_realloc(sh->buf, sh->cap, ncap);
        sh->cap = ncap;
    }
    if (tail && rlen != len)
        memmove(sh->buf + pos + rlen, sh->buf + pos + len, tail);
    if (rlen) memmove(sh->buf + pos, src, rlen);
    sh->len = pos + rlen + tail;
    sh->buf[sh->len] = '\0';
}

static void str_fuzz_shadow_verify(
        struct test_loc loc, const struct strbuf *sb, const struct str_fuzz_shadow *sh)
{
    test_scope_push(loc, "sb.len=%zu sh.len=%zu", sb->len, sh->len);
    expect_eq(sb->len, sh->len);
    expect_eq(strbuf_empty(sb), (bool) (sh->len == 0));
    expect_eq(strbuf_cstr(sb)[sb->len], '\0');
    if (sh->len) {
        require_not_null(sb->str);
        expect_mem_eq(sb->str, sh->buf, sh->len);
    }
    test_scope_pop();
}

static void str_fuzz_check_strbuf_utf8_and_fmt(
        struct strbuf *sb, struct str_fuzz_shadow *sh, uint32_t cp, size_t p0)
{
    char utf[4] = {0};
    size_t ulen = str_utf8_encode(cp, utf);
    expect_eq(strbuf_push_utf8(sb, cp), ulen);
    str_fuzz_shadow_replace(sh, sh->len, 0, utf, ulen);
    str_fuzz_shadow_verify(test_loc_here(), sb, sh);

    size_t ipos = sb->len ? (p0 % (sb->len + 1)) : 0;
    expect_eq(strbuf_insert_utf8(sb, ipos, cp), ulen);
    str_fuzz_shadow_replace(sh, ipos, 0, utf, ulen);
    str_fuzz_shadow_verify(test_loc_here(), sb, sh);
    expect_eq(strbuf_push_utf8(sb, 0xD800U), 0U);
    expect_eq(strbuf_insert_utf8(sb, 0, 0x110000U), 0U);

    char tmp[1024] = {0};
    const char *sh_cstr = sh->buf ? sh->buf : "";
    int fn = snprintf(tmp, sizeof(tmp), "+%.*s", 200, sh_cstr);
    expect_ge(fn, 0);
    (void) strbuf_fmt(sb, "+%.*s", 200, strbuf_cstr(sb));
    str_fuzz_shadow_replace(sh, sh->len, 0, tmp, locus_min((size_t) fn, sizeof(tmp) - 1));
    str_fuzz_shadow_verify(test_loc_here(), sb, sh);

    sh_cstr = sh->buf ? sh->buf : "";
    int sn = snprintf(tmp, sizeof(tmp), "[%.*s:%zu]", 200, sh_cstr, sh->len);
    expect_ge(sn, 0);
    (void) strbuf_setf(sb, "[%.*s:%zu]", 200, strbuf_cstr(sb), sb->len);
    str_fuzz_shadow_replace(sh, 0, sh->len, tmp, locus_min((size_t) sn, sizeof(tmp) - 1));
    str_fuzz_shadow_verify(test_loc_here(), sb, sh);
}

static void str_fuzz_check_strbuf(struct str s, size_t p0, size_t p1, char fill)
{
    locus_cleanup(strbuf_free) struct strbuf from = strbuf_from(s);
    expect_eq(from.len, s.len);
    if (s.len) expect_mem_eq(from.str, s.str, s.len);
    strbuf_free(&from);
    expect_eq(from.len, 0U);
    expect_eq(from.cap, 0U);
    expect_null(from.str);

    locus_cleanup(strbuf_free) struct strbuf sb = {0};
    locus_cleanup(str_fuzz_shadow_free) struct str_fuzz_shadow sh = {0};

    strbuf_set(&sb, s);
    str_fuzz_shadow_replace(&sh, 0, 0, s.str, s.len);
    str_fuzz_shadow_verify(test_loc_here(), &sb, &sh);

    strbuf_push(&sb, fill);
    str_fuzz_shadow_replace(&sh, sh.len, 0, &fill, 1);
    str_fuzz_shadow_verify(test_loc_here(), &sb, &sh);

    struct str head = str_head(s, locus_min(s.len, (size_t) 9));
    strbuf_append(&sb, head);
    str_fuzz_shadow_replace(&sh, sh.len, 0, head.str, head.len);
    str_fuzz_shadow_verify(test_loc_here(), &sb, &sh);

    size_t nfill = s.len % 17;
    strbuf_append_n(&sb, fill, nfill);
    char fill_buf[16];
    memset(fill_buf, (unsigned char) fill, nfill);
    str_fuzz_shadow_replace(&sh, sh.len, 0, fill_buf, nfill);
    str_fuzz_shadow_verify(test_loc_here(), &sb, &sh);

    size_t ins_pos = sb.len ? (p0 % (sb.len + 1)) : 0;
    strbuf_insert(&sb, ins_pos, str_head(s, locus_min(s.len, (size_t) 7)));
    str_fuzz_shadow_replace(&sh, ins_pos, 0, s.str, locus_min(s.len, (size_t) 7));
    str_fuzz_shadow_verify(test_loc_here(), &sb, &sh);

    strbuf_insert_char(&sb, ins_pos, fill);
    str_fuzz_shadow_replace(&sh, ins_pos, 0, &fill, 1);
    str_fuzz_shadow_verify(test_loc_here(), &sb, &sh);

    size_t era_pos = sb.len ? (p1 % (sb.len + 1)) : 0;
    strbuf_erase(&sb, era_pos, 5);
    str_fuzz_shadow_replace(&sh, era_pos, 5, nullptr, 0);
    str_fuzz_shadow_verify(test_loc_here(), &sb, &sh);

    struct str tail = str_tail(s, locus_min(s.len, (size_t) 5));
    size_t rep_pos = sb.len ? ((s.len / 2) % (sb.len + 1)) : 0;
    strbuf_replace(&sb, rep_pos, 3, tail);
    str_fuzz_shadow_replace(&sh, rep_pos, 3, tail.str, tail.len);
    str_fuzz_shadow_verify(test_loc_here(), &sb, &sh);

    locus_cleanup(strbuf_free) struct strbuf unalias_tmp = {0};
    struct str alias = str_sub(strbuf_str(&sb), p0 % (sb.len + 1), 6);
    expect_eq(strbuf_aliases(&sb, alias.str), (bool) (sb.str != nullptr));
    expect(!strbuf_aliases(&sb, "external"));
    struct str unaliased = strbuf_unalias(&sb, alias, &unalias_tmp);
    expect(str_eq(unaliased, alias));
    if (alias.len) expect(!strbuf_aliases(&sb, unaliased.str));
    strbuf_append(&sb, unaliased);
    str_fuzz_shadow_replace(&sh, sh.len, 0, unaliased.str, unaliased.len);
    str_fuzz_shadow_verify(test_loc_here(), &sb, &sh);

    memcpy(strbuf_grow_tail(&sb, 4), "tail", 4);
    strbuf_commit(&sb, 4);
    str_fuzz_shadow_replace(&sh, sh.len, 0, "tail", 4);
    str_fuzz_shadow_verify(test_loc_here(), &sb, &sh);

    str_fuzz_check_strbuf_utf8_and_fmt(&sb, &sh, 0x20ACU, p0);

    locus_cleanup(strbuf_free) struct strbuf cloned = strbuf_clone(&sb);
    str_fuzz_shadow_verify(test_loc_here(), &cloned, &sh);
    if (sb.len) expect_ne(cloned.str, sb.str);
    strbuf_free(&cloned);

    strbuf_push(&sb, 'Z');
    str_fuzz_shadow_replace(&sh, sh.len, 0, "Z", 1);
    strbuf_to_lower(&sb);
    str_to_lower_case(sh.buf, sh.len);
    str_fuzz_shadow_verify(test_loc_here(), &sb, &sh);

    strbuf_to_upper(&sb);
    str_to_upper_case(sh.buf, sh.len);
    str_fuzz_shadow_verify(test_loc_here(), &sb, &sh);

    strbuf_trunc(&sb, sb.len / 2);
    sh.len = sh.len / 2;
    sh.buf[sh.len] = '\0';
    str_fuzz_shadow_verify(test_loc_here(), &sb, &sh);

    (void) strbuf_clear(&sb);
    sh.len = 0;
    sh.buf[0] = '\0';
    str_fuzz_shadow_verify(test_loc_here(), &sb, &sh);

    strbuf_free(&sb);
    expect_eq(sb.len, 0U);
    expect_eq(sb.cap, 0U);
    expect_null(sb.str);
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
    str_fuzz_check_hash_rowcol(s, p0, lead);
    str_fuzz_check_split_and_iter(s, lead);
    str_fuzz_check_num_parsers(s);
    if (p0 > 0 && p0 < len) str_fuzz_check_num_parsers(str_drop_head(s, p0));
    str_fuzz_check_utf8(s);
    str_fuzz_check_strbuf(s, p0, p1, len ? (char) data[0] : 'a');
}

static void str_fuzz_scaled(struct test_fuzz *fz)
{
    uint64_t uval = test_fuzz_edge_u64(fz);
    char num_buf[64] = {0};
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

    static constexpr double f_edges[] = {
        0.0, -0.0, 1.0, -1.0, DBL_MIN, DBL_MAX, -DBL_MAX, 1e-308, 1e308,
    };
    size_t fidx = (size_t) test_fuzz_range(fz, 0, array_len(f_edges));
    double f_in = fidx < array_len(f_edges)
        ? f_edges[fidx]
        : test_fuzz_f64(fz, -1e12, 1e12);
    int fn = snprintf(num_buf, sizeof(num_buf), "%.17g", f_in);
    expect_gt(fn, 0);
    double parsed_f = 0.0;
    expect(str_parse_f64(make_str(num_buf, (size_t) fn), &parsed_f));
    expect(isfinite(parsed_f));
    expect_eq(parsed_f, f_in);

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
        static constexpr char num_alpha[] = "-0123456789abcdefABCDEFxX+.eEinfnaN ";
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
            char err_buf[256] = {0};
            expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
            continue;
        }

        str_fuzz_scaled(&fz);

        uint8_t buf[512] = {0};
        len = str_fuzz_gen_input(&fz, buf, sizeof(buf));
        str_fuzz_one(buf, len);

        char err_buf[256] = {0};
        expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
    }
}


static void t_str_helpers_ext(void)
{
    // str_fmt / str_fmt_n
    locus_cleanup(strbuf_free) struct strbuf sb = {0};
    struct str nil = str_nil();
    struct str slice = str_head(str_lit("abcdef"), 4);
    strbuf_setf(&sb, "[%.*s|%.*s|%.*s]", str_fmt(nil), str_fmt(slice), str_fmt_n(slice, 2));
    expect_str_eq(strbuf_cstr(&sb), "[|abcd|ab]");

    // str_has_char (including embedded NUL)
    static constexpr char nul_s[] = { 'a', '\0', 'b' };
    struct str with_nul = make_str(nul_s, sizeof(nul_s));
    expect(str_has_char(with_nul, '\0'));
    expect(str_has_char(with_nul, 'b'));
    expect(!str_has_char(with_nul, 'z'));
    expect(!str_has_char(nil, '\0'));

    // str_trim_left_char / str_trim_right_char / str_strip_prefix / str_strip_suffix
    str_expect_str_eq(test_loc_here(), str_trim_left_char(str_lit("///abc/"), '/'), "abc/", 4);
    str_expect_str_eq(test_loc_here(), str_trim_right_char(str_lit("/abc///"), '/'), "/abc", 4);
    str_expect_str_eq(test_loc_here(), str_trim_right_char(str_lit("///"), '/'), "", 0);
    str_expect_str_eq(test_loc_here(), str_strip_prefix(str_lit("#FF00AA"), str_lit("#")), "FF00AA", 6);
    str_expect_str_eq(test_loc_here(), str_strip_prefix(str_lit("FF00AA"), str_lit("#")), "FF00AA", 6);
    str_expect_str_eq(test_loc_here(), str_strip_suffix(str_lit("map.locus"), str_lit(".locus")), "map", 3);
    str_expect_str_eq(test_loc_here(), str_strip_suffix(str_lit("map.txt"), str_lit(".locus")), "map.txt", 7);

    // strbuf_unalias
    locus_cleanup(strbuf_free) struct strbuf dst = strbuf_from(str_lit("hello world"));
    locus_cleanup(strbuf_free) struct strbuf copy = {0};
    struct str ext_s = str_lit("outside");
    struct str u1 = strbuf_unalias(&dst, ext_s, &copy);
    expect_eq(u1.str, ext_s.str);
    expect(strbuf_empty(&copy));

    struct str alias = str_tail(strbuf_str(&dst), 5);
    struct str u2 = strbuf_unalias(&dst, alias, &copy);
    expect_ne(u2.str, alias.str);
    strbuf_set_cstr(&dst, "overwritten completely with longer text");
    str_expect_str_eq(test_loc_here(), u2, "world", 5);

    // str_utf8_len / strbuf_push_utf8 / strbuf_insert_utf8
    expect_eq(str_utf8_len('A'), 1U);
    expect_eq(str_utf8_len(0x00E9), 2U);
    expect_eq(str_utf8_len(0x20AC), 3U);
    expect_eq(str_utf8_len(0x1F600), 4U);
    expect_eq(str_utf8_len(0xD800), 0U);
    expect_eq(str_utf8_len(0x110000), 0U);

    strbuf_clear(&sb);
    expect_eq(strbuf_push_utf8(&sb, 'A'), 1U);
    expect_eq(strbuf_push_utf8(&sb, 0x20AC), 3U);
    expect_eq(strbuf_push_utf8(&sb, 0xD800), 0U);
    expect_eq(strbuf_insert_utf8(&sb, 1, 0x00E9), 2U);
    expect_eq(strbuf_insert_utf8(&sb, 0, 0x110000), 0U);
    expect_str_eq(strbuf_cstr(&sb), "A\xC3\xA9\xE2\x82\xAC");

    // strbuf_arr_copy (deep copy, overwrite existing, self-copy, empty copy)
    locus_cleanup(strbuf_arr_free) strbuf_arr a1 = {0};
    locus_cleanup(strbuf_arr_free) strbuf_arr a2 = {0};
    arr_push(&a1, strbuf_from(str_lit("alpha")));
    arr_push(&a1, strbuf_from(str_lit("beta")));
    arr_push(&a2, strbuf_from(str_lit("stale")));

    strbuf_arr_copy(&a2, &a1);
    require(expect_eq(a2.len, 2U));
    expect_str_eq(strbuf_cstr(&a2.v[0]), "alpha");
    expect_str_eq(strbuf_cstr(&a2.v[1]), "beta");

    strbuf_set_cstr(&a1.v[0], "mutated");
    expect_str_eq(strbuf_cstr(&a2.v[0]), "alpha");

    strbuf_arr_copy(&a2, &a2);
    expect_eq(a2.len, 2U);
    expect_str_eq(strbuf_cstr(&a2.v[0]), "alpha");

    locus_cleanup(strbuf_arr_free) strbuf_arr empty = {0};
    strbuf_arr_copy(&a2, &empty);
    expect_eq(a2.len, 0U);

    // str_arr_find & str_arr_push_unique
    expect_eq(str_arr_find(nullptr, str_lit("x"), false), SIZE_MAX);
    locus_cleanup(arr_cleanup) str_arr sa = {0};
    expect_eq(str_arr_find(&sa, str_lit("Alpha"), false), SIZE_MAX);
    expect(str_arr_push_unique(&sa, str_lit("Alpha"), false));
    expect(!str_arr_push_unique(&sa, str_lit("Alpha"), false));
    expect(str_arr_push_unique(&sa, str_lit("alpha"), false));
    expect_eq(sa.len, 2U);
    expect_eq(str_arr_find(&sa, str_lit("Alpha"), false), 0U);
    expect_eq(str_arr_find(&sa, str_lit("alpha"), false), 1U);
    expect_eq(str_arr_find(&sa, str_lit("ALPHA"), false), SIZE_MAX);
    expect_eq(str_arr_find(&sa, str_lit("ALPHA"), true), 0U);
    expect(!str_arr_push_unique(&sa, str_lit("ALPHA"), true));
    expect(str_arr_push_unique(&sa, str_lit("Beta"), true));
    expect_eq(sa.len, 3U);
    expect_eq(str_arr_find(&sa, str_lit("beta"), true), 2U);
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------


struct str_f64_loc_guard
{
    locale_t cloc;
    locale_t prev;
    bool active;
};

static void str_f64_loc_guard_free(struct str_f64_loc_guard *g)
{
    if (g->active) {
        uselocale(g->prev);
        g->active = false;
    }
    if (g->cloc != (locale_t) 0) {
        freelocale(g->cloc);
        g->cloc = (locale_t) 0;
    }
}

static uint64_t str_f64_fuzz_gen_bits(struct test_fuzz *fz)
{
    if (test_fuzz_bool(fz)) return test_fuzz_u64(fz);

    static constexpr uint32_t edge_exps[] = {
        0, 1, 2, 1021, 1022, 1023, 1024, 1074, 1075, 1100, 1153, 1156, 2045, 2046, 2047,
    };
    static constexpr uint64_t edge_mants[] = {
        0ULL, 1ULL, 2ULL, 3ULL,
        (1ULL << 52) - 2ULL, (1ULL << 52) - 1ULL,
        (1ULL << 51), (1ULL << 51) + 1ULL,
        0x52d02c7e14af6ULL,
    };

    uint64_t sign = test_fuzz_bool(fz) ? (1ULL << 63) : 0ULL;
    uint32_t exp = test_fuzz_bool(fz)
        ? edge_exps[test_fuzz_index(fz, array_len(edge_exps))]
        : (uint32_t) test_fuzz_range(fz, 0, 2047);
    uint64_t mant = test_fuzz_bool(fz)
        ? edge_mants[test_fuzz_index(fz, array_len(edge_mants))]
        : (test_fuzz_u64(fz) & ((1ULL << 52) - 1ULL));
    return sign | ((uint64_t) exp << 52) | mant;
}

static void str_f64_fuzz_check_bits(uint64_t bits)
{
    double val = str_f64_from_bits(bits);
    char buf[str_f64_cap] = {0};
    size_t n = str_fmt_f64(val, buf, sizeof(buf));
    expect_gt(n, 0U);
    expect_lt(n, sizeof(buf));
    expect_eq(buf[n], '\0');

    locus_cleanup(strbuf_free) struct strbuf sb = {0};
    expect_str_eq(strbuf_f64(&sb, val), buf);

    double parsed = 0.0;
    if (!isfinite(val)) {
        if (isnan(val)) expect_str_eq(buf, "nan");
        else expect_str_eq(buf, signbit(val) ? "-inf" : "inf");
        expect(!str_parse_f64(make_str(buf, n), &parsed));
        return;
    }

    expect(str_parse_f64(make_str(buf, n), &parsed));
    expect_eq_f(str_f64_bits(parsed), bits, "bits=0x%016lx buf=\"%s\"", bits, buf);

    char gbuf[64] = {0};
    int gn = snprintf(gbuf, sizeof(gbuf), "%.17g", val);
    expect_gt(gn, 0);
    expect_le_f(n, (size_t) gn, "bits=0x%016lx ryu=\"%s\" g17=\"%s\"", bits, buf, gbuf);

    locus_cleanup(strbuf_free) struct strbuf cfg_buf = {0};
    {
        locus_cleanup(config_close) struct config wcfg = {0};
        struct writer *w = config_write_mem(&wcfg, &cfg_buf);
        if (expect_not_null(w)) {
            writer_f64(w, val);
            expect(config_commit(&wcfg));
        }
    }
    struct tokenizer tok = {0};
    token_init(&tok, "f64_fz", strbuf_cstr(&cfg_buf), cfg_buf.len);
    struct token t = {0};
    token_next(&tok, &t);
    expect_eq(t.type, token_float);
    if (t.type == token_float) {
        uint64_t exp_b = (val == 0.0) ? 0ULL : bits;
        expect_eq_f(str_f64_bits(t.value.f), exp_b, "cfg=\"%s\"", strbuf_cstr(&cfg_buf));
    }
    token_next(&tok, &t);
    expect_eq(t.type, token_nil);
    expect(token_ok(&tok));
}

static void str_f64_fuzz_check_raw(const uint8_t *in, size_t len)
{
    uint64_t bits = 0;
    size_t copy = locus_min(len, sizeof(bits));
    if (copy) memcpy(&bits, in, copy);
    str_f64_fuzz_check_bits(bits);

    double val = str_f64_from_bits(bits);
    char full[str_f64_cap] = {0};
    size_t full_n = str_fmt_f64(val, full, sizeof(full));
    for (size_t cap = 0; cap <= 32; ++cap) {
        char buf[33];
        memset(buf, 0x5A, sizeof(buf));
        size_t w = str_fmt_f64(val, cap ? buf : nullptr, cap);
        if (cap == 0) {
            expect_eq(w, 0U);
            expect_eq(buf[0], 0x5A);
        }
        else {
            size_t exp_w = locus_min(full_n, cap - 1U);
            expect_eq(w, exp_w);
            expect_eq(buf[exp_w], '\0');
            if (exp_w) expect_mem_eq(buf, full, exp_w);
        }
    }

    double parsed = -1.0;
    struct str raw = make_str((const char *) in, len);
    if (str_parse_f64(raw, &parsed)) {
        expect(isfinite(parsed));
        char rt_buf[str_f64_cap] = {0};
        size_t rt_n = str_fmt_f64(parsed, rt_buf, sizeof(rt_buf));
        double rt_val = 0.0;
        expect(str_parse_f64(make_str(rt_buf, rt_n), &rt_val));
        expect_eq(str_f64_bits(rt_val), str_f64_bits(parsed));
    }
    else {
        expect(parsed == 0.0 && !signbit(parsed));
    }
}

static void t_str_f64_fuzz(void)
{
    locus_cleanup(str_f64_loc_guard_free) struct str_f64_loc_guard lg = {
        .cloc = newlocale(LC_NUMERIC_MASK, "C", (locale_t) 0),
    };
    require(lg.cloc != (locale_t) 0);
    lg.prev = uselocale(lg.cloc);
    lg.active = true;

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(256);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        const uint8_t *in = nullptr;
        size_t len = 0;
        if (test_fuzz_input(&fz, &in, &len)) {
            str_f64_fuzz_check_raw(in, len);
            continue;
        }

        uint64_t bits = str_f64_fuzz_gen_bits(&fz);
        str_f64_fuzz_check_bits(bits);

        char err_buf[256] = {0};
        expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
    }
}

static const struct test_case str_tests[] = {
    test_case(str_make),
    test_case(str_slice_sub),
    test_case(str_head_tail_drop),
    test_case(str_trim),
    test_case(str_cmp_eq),
    test_case(str_prefix_suffix),
    test_case(str_find_contains),
    test_case(str_osa_dist),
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
    test_case(str_utoa),
    test_case(str_utox),
    test_case(str_atod),
    test_case(str_atox),
    test_case(str_atou),
    test_case(str_parse_i64),
    test_case(str_parse_u64),
    test_case(str_parse_hex),
    test_case(str_parse_f64),
    test_case(str_fmt_f64),
    test_case(str_f64_locale),
    test_case(str_scaled),
    test_case(str_scaled_f),
    test_case(str_keycode_shift_ops),
    test_case(str_rowcol),
    test_case(str_utf8_codec),
    test_case(str_utf8_step),
    test_case(str_utf8_trunc),
    test_case(str_helpers_ext),
    test_fuzz_case(str_fuzz),
    test_fuzz_case(str_f64_fuzz),
};
