/* str_test.c
   Rémi Attab (remi.attab@gmail.com), 29 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// strbuf
// -----------------------------------------------------------------------------

static void str_strbuf(void)
{
    struct strbuf buf = {0};
    strbuf_alloc(&buf, 64);

    require_not_null(buf.str);
    expect_eq(buf.len, 0U);
    expect_eq(buf.cap, 64U);
    expect_eq(strbuf_len(&buf), 64U);
    expect_eq(strbuf_it(&buf), buf.str);

    const char *s1 = strbuf_fmt(&buf, "hello %d", 42);
    expect_str_eq(s1, "hello 42");
    expect_eq(s1, buf.str);
    expect_eq(buf.len, 9U);
    expect_eq(strbuf_len(&buf), 55U);

    const char *s2 = strbuf_scaled(&buf, 2500);
    expect_str_eq(s2, "  2K");
    expect_str_eq(s1, "hello 42");
    expect_eq(buf.len, 14U);

    const char *s3 = strbuf_scaled_f(&buf, 1500.0);
    expect_str_eq(s3, "  1.50K");
    expect_eq(buf.len, 22U);

    expect_eq(strbuf_reset(&buf), &buf);
    expect_eq(buf.len, 0U);
    expect_eq(strbuf_len(&buf), 64U);

    const char *s4 = strbuf_fmt(&buf, "reset");
    expect_str_eq(s4, "reset");
    expect_eq(s4, buf.str);
    expect_eq(buf.len, 6U);

    strbuf_free(&buf);
    expect_null(buf.str);
    expect_eq(buf.len, 0U);
    expect_eq(buf.cap, 0U);
}


// -----------------------------------------------------------------------------
// predicates & search
// -----------------------------------------------------------------------------

static void str_predicates(void)
{
    expect(str_starts_with("foobar", "foo"));
    expect(str_starts_with("foobar", ""));
    expect(str_starts_with("", ""));
    expect(!str_starts_with("foo", "foobar"));
    expect(!str_starts_with("foobar", "bar"));

    expect(str_ends_with("foobar", "bar"));
    expect(str_ends_with("foobar", ""));
    expect(str_ends_with("", ""));
    expect(!str_ends_with("bar", "foobar"));
    expect(!str_ends_with("foobar", "foo"));

    expect_eq(str_find("hello world", 11, "world", 5), 6U);
    expect_eq(str_find("hello world", 11, "hello", 5), 0U);
    expect_eq(str_find("hello world", 11, "xyz", 3), 11U);
    expect_eq(str_find("hi", 2, "hello", 5), 2U);
    expect_eq(str_find("", 0, "a", 1), 0U);

    for (uint8_t i = 0; i < 16; ++i) {
        char c = str_hexchar(i);
        expect_eq_f(str_charhex(c), i, "hex roundtrip i=%u c='%c'", i, c);
        if (i >= 10)
            expect_eq_f(str_charhex('a' + (i - 10)), i, "lower hex i=%u", i);
    }
    expect_eq(str_hexchar(0xAB), 'B');
    expect_eq(str_charhex('g'), 0xFFU);
    expect_eq(str_charhex('/'), 0xFFU);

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

    expect(str_is_space(' '));
    expect(str_is_space('\t'));
    expect(str_is_space('\n'));
    expect(str_is_space('\0'));
    expect(!str_is_space('!'));
    expect(!str_is_space((char) 0x7F));
    expect(!str_is_space((char) 0x80));
    expect(!str_is_space((char) 0xFF));

    expect_eq(str_skip_spaces("   \t\nabc", 8), 5U);
    expect_eq(str_skip_spaces("abc", 3), 0U);
    expect_eq(str_skip_spaces("   ", 3), 3U);
    expect_eq(str_skip_spaces(nullptr, 0), 0U);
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

static void str_utoa_utox(void)
{
    str_check_utoa_case(test_loc_here(), 0, 1, "0");
    str_check_utoa_case(test_loc_here(), 0, 5, "00000");
    str_check_utoa_case(test_loc_here(), 42, 4, "0042");
    str_check_utoa_case(test_loc_here(), 12345, 3, "345");
    str_check_utoa_case(test_loc_here(), UINT64_MAX, 20, "18446744073709551615");

    str_check_utox_case(test_loc_here(), 0, 1, "0");
    str_check_utox_case(test_loc_here(), 0, 4, "0000");
    str_check_utox_case(test_loc_here(), 0x1aF, 4, "01AF");
    str_check_utox_case(test_loc_here(), 0x1234, 2, "34");
    str_check_utox_case(test_loc_here(), UINT64_MAX, 16, "FFFFFFFFFFFFFFFF");
}

static void str_check_atod_case(
        struct test_loc loc,
        const char *src,
        size_t len,
        size_t exp_read,
        int64_t exp_val)
{
    test_scope_push(loc, "src=\"%s\" len=%zu", src ? src : "(null)", len);
    int64_t dst = -999;
    size_t read = str_atod(src, len, &dst);
    expect_eq(read, exp_read);
    expect_eq(dst, exp_val);
    test_scope_pop();
}

static void str_check_atox_case(
        struct test_loc loc,
        const char *src,
        size_t len,
        size_t exp_read,
        uint64_t exp_val)
{
    test_scope_push(loc, "src=\"%s\" len=%zu", src ? src : "(null)", len);
    uint64_t dst = 0xDEAD;
    size_t read = str_atox(src, len, &dst);
    expect_eq(read, exp_read);
    expect_eq(dst, exp_val);
    test_scope_pop();
}

static void str_check_atou_case(
        struct test_loc loc,
        const char *src,
        size_t len,
        size_t exp_read,
        uint64_t exp_val)
{
    test_scope_push(loc, "src=\"%s\" len=%zu", src ? src : "(null)", len);
    uint64_t dst = 0xDEAD;
    size_t read = str_atou(src, len, &dst);
    expect_eq(read, exp_read);
    expect_eq(dst, exp_val);
    test_scope_pop();
}

static void str_ato_parsers(void)
{
    str_check_atod_case(test_loc_here(), "", 0, 0, 0);
    str_check_atod_case(test_loc_here(), nullptr, 0, 0, 0);
    str_check_atod_case(test_loc_here(), "0", 1, 1, 0);
    str_check_atod_case(test_loc_here(), "-0", 2, 2, 0);
    str_check_atod_case(test_loc_here(), "12345", 5, 5, 12345);
    str_check_atod_case(test_loc_here(), "-42xyz", 6, 3, -42);
    str_check_atod_case(test_loc_here(), "-", 1, 0, 0);
    str_check_atod_case(test_loc_here(), "-abc", 4, 0, 0);
    str_check_atod_case(test_loc_here(), "abc", 3, 0, 0);
    str_check_atod_case(test_loc_here(), "9223372036854775807", 19, 19, INT64_MAX);
    str_check_atod_case(test_loc_here(), "-9223372036854775808", 20, 20, INT64_MIN);

    str_check_atox_case(test_loc_here(), "", 0, 0, 0);
    str_check_atox_case(test_loc_here(), nullptr, 0, 0, 0);
    str_check_atox_case(test_loc_here(), "0", 1, 1, 0);
    str_check_atox_case(test_loc_here(), "deadbeef", 8, 8, 0xdeadbeefULL);
    str_check_atox_case(test_loc_here(), "DEADBEEF", 8, 8, 0xdeadbeefULL);
    str_check_atox_case(test_loc_here(), "0x1a", 4, 4, 0x1aULL);
    str_check_atox_case(test_loc_here(), "0x0", 3, 3, 0ULL);
    str_check_atox_case(test_loc_here(), "0x", 2, 0, 0ULL);
    str_check_atox_case(test_loc_here(), "0xzz", 4, 0, 0ULL);
    str_check_atox_case(test_loc_here(), "0x1a2b", 4, 4, 0x1aULL);
    str_check_atox_case(test_loc_here(), "zz", 2, 0, 0ULL);
    str_check_atox_case(test_loc_here(), "0xffffffffffffffff", 18, 18, UINT64_MAX);

    str_check_atou_case(test_loc_here(), "", 0, 0, 0);
    str_check_atou_case(test_loc_here(), nullptr, 0, 0, 0);
    str_check_atou_case(test_loc_here(), "0", 1, 1, 0);
    str_check_atou_case(test_loc_here(), "9876", 4, 4, 9876);
    str_check_atou_case(test_loc_here(), "123abc", 6, 3, 123);
    str_check_atou_case(test_loc_here(), "-5", 2, 0, 0);
    str_check_atou_case(test_loc_here(), "abc", 3, 0, 0);
    str_check_atou_case(test_loc_here(), "0x1a", 4, 4, 0x1aULL);
    str_check_atou_case(test_loc_here(), "0xdeadbeef!", 11, 10, 0xdeadbeefULL);
    str_check_atou_case(test_loc_here(), "0x0", 3, 3, 0ULL);
    str_check_atou_case(test_loc_here(), "0x", 2, 0, 0ULL);
    str_check_atou_case(test_loc_here(), "0xzz", 4, 0, 0ULL);
    str_check_atou_case(test_loc_here(), "18446744073709551615", 20, 20, UINT64_MAX);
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

static void str_scaled_fmt(void)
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
}


// -----------------------------------------------------------------------------
// keycode & rowcol
// -----------------------------------------------------------------------------

static void str_check_keycode_shift_case(
        struct test_loc loc, unsigned char in, unsigned char exp)
{
    test_scope_push(loc, "in=%u ('%c')", in, (in >= ' ' && in <= '~') ? in : '.');
    expect_eq((unsigned char) str_keycode_shift(in), exp);
    test_scope_pop();
}

static void str_keycode_shift_ops(void)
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

static void str_rowcol(void)
{
    struct rowcol rc = rowcol("", 0);
    expect_eq(rc.row, 0U);
    expect_eq(rc.col, 0U);

    rc = rowcol("hello", 5);
    expect_eq(rc.row, 0U);
    expect_eq(rc.col, 5U);

    rc = rowcol("a\nbc", 4);
    expect_eq(rc.row, 1U);
    expect_eq(rc.col, 2U);

    rc = rowcol("a\nb\n", 4);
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
