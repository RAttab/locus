/* symbol_test.c
   Rémi Attab (remi.attab@gmail.com), 29 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// construct & normalize
// -----------------------------------------------------------------------------

static void symbol_make_and_str(void)
{
    struct symbol empty = make_symbol("");
    expect_eq(empty.len, 0U);
    expect_eq(empty.zero, 0);
    expect_eq(symbol_str(&empty).len, 0U);

    struct symbol null_sym = make_symbol(nullptr);
    expect_eq(null_sym.len, 0U);
    expect(symbol_eq(&empty, &null_sym));

    // Overlong C-string truncates to symbol_cap (30).
    struct symbol max30 = make_symbol("abcdefghijklmnopqrstuvwxyz1234567890");
    expect_eq(max30.len, symbol_cap);
    expect_eq(max30.zero, 0);
    expect_str_eq(max30.c, "abcdefghijklmnopqrstuvwxyz1234");

    // make_symbol_str and symbol_str roundtrip
    struct symbol from_str = make_symbol_str(str_lit("dungeon_layer"));
    expect_eq(from_str.len, 13U);
    expect_str_eq(from_str.c, "dungeon_layer");
    expect(str_eq(symbol_str(&from_str), str_lit("dungeon_layer")));

    // make_symbol_len with empty/nullptr and trailing NUL trimming
    struct symbol zero_len = make_symbol_len(nullptr, 0);
    expect_eq(zero_len.len, 0U);

    const char trailing_nul[] = { 'a', 'b', 'c', '\0', '\0' };
    struct symbol trimmed = make_symbol_len(trailing_nul, sizeof(trailing_nul));
    expect_eq(trimmed.len, 3U);
    expect_str_eq(trimmed.c, "abc");
    expect_eq(trimmed.c[3], 0);
    expect_eq(trimmed.c[4], 0);

    // All-NUL input must normalize to len=0 without uint8_t underflow.
    const char all_nul[6] = {0};
    struct symbol nul_only = make_symbol_len(all_nul, sizeof(all_nul));
    expect_eq(nul_only.len, 0U);
    expect_eq(nul_only.zero, 0);
    for (size_t i = 0; i < symbol_cap; ++i)
        expect_eq(nul_only.c[i], 0);

    // Embedded NUL is preserved when followed by non-NUL bytes.
    const char embedded_nul[] = { 'a', '\0', 'b' };
    struct symbol emb = make_symbol_len(embedded_nul, sizeof(embedded_nul));
    expect_eq(emb.len, 3U);
    expect_mem_eq(emb.c, embedded_nul, sizeof(embedded_nul));
}

static void symbol_concat_test(void)
{
    struct symbol cat = symbol_concat("oak_", "tree");
    expect_eq(cat.len, 8U);
    expect_str_eq(cat.c, "oak_tree");

    struct symbol cat_empty = symbol_concat("", "leaf");
    expect_eq(cat_empty.len, 4U);
    expect_str_eq(cat_empty.c, "leaf");
}

static void symbol_char_and_parse(void)
{
    expect(symbol_char('@'));
    expect(symbol_char('_'));
    expect(symbol_char('a'));
    expect(symbol_char('9'));
    expect(!symbol_char(' '));
    expect(!symbol_char('#'));

    struct symbol parsed = {0};
    expect_eq(symbol_parse(nullptr, 0, &parsed), 0);
    expect_eq(parsed.len, 0U);

    expect_eq(symbol_parse("   \t", 4, &parsed), 4);
    expect_eq(parsed.len, 0U);

    expect_eq(symbol_parse("   foo_123 rest", 15, &parsed), 10);
    expect_eq(parsed.len, 7U);
    expect_str_eq(parsed.c, "foo_123");

    const char *exact30 = "abcdefghijklmnopqrstuvwxyz1234";
    expect_eq(symbol_parse(exact30, symbol_cap, &parsed), (ssize_t) symbol_cap);
    expect_eq(parsed.len, symbol_cap);
    expect_str_eq(parsed.c, exact30);

    const char *too_long = "abcdefghijklmnopqrstuvwxyz12345";
    expect_eq(symbol_parse(too_long, 31, &parsed), -1);
}


// -----------------------------------------------------------------------------
// cmp, eq, & hash
// -----------------------------------------------------------------------------

static void symbol_check_cmp_pair(
        struct test_loc loc, const char *lhs, const char *rhs, int exp_sign)
{
    test_scope_push(loc, "lhs='%s' rhs='%s' exp=%d", lhs, rhs, exp_sign);
    struct symbol a = make_symbol(lhs);
    struct symbol b = make_symbol(rhs);
    int c = symbol_cmp(&a, &b);
    int rev = symbol_cmp(&b, &a);

    if (exp_sign < 0) {
        expect_lt(c, 0);
        expect_gt(rev, 0);
        expect(!symbol_eq(&a, &b));
    }
    else if (exp_sign > 0) {
        expect_gt(c, 0);
        expect_lt(rev, 0);
        expect(!symbol_eq(&a, &b));
    }
    else {
        expect_eq(c, 0);
        expect_eq(rev, 0);
        expect(symbol_eq(&a, &b));
    }
    test_scope_pop();
}

static void symbol_cmp_and_eq(void)
{
    symbol_check_cmp_pair(test_loc_here(), "", "", 0);
    symbol_check_cmp_pair(test_loc_here(), "abc", "abc", 0);
    symbol_check_cmp_pair(test_loc_here(), "", "a", -1);
    symbol_check_cmp_pair(test_loc_here(), "a", "", 1);
    symbol_check_cmp_pair(test_loc_here(), "ab", "abc", -1);
    symbol_check_cmp_pair(test_loc_here(), "abc", "ab", 1);
    symbol_check_cmp_pair(test_loc_here(), "alpha", "beta", -1);
    symbol_check_cmp_pair(test_loc_here(), "beta", "alpha", 1);
    symbol_check_cmp_pair(test_loc_here(), "\x80", "a", 1);
    symbol_check_cmp_pair(test_loc_here(),
            "abcdefghijklmnopqrstuvwxyz1234",
            "abcdefghijklmnopqrstuvwxyz1235", -1);
}

static void symbol_hash_test(void)
{
    // -Wshadow check: caller locals named `symbol` and `hash` must not collide.
    struct symbol symbol = make_symbol("foo");
    hash_val hash = symbol_hash_c("foo");
    expect_eq(hash, symbol_hash(&symbol));

    struct symbol s = make_symbol("dungeon");
    expect_eq(symbol_hash(&s), symbol_hash_c("dungeon"));
    expect_eq(symbol_hash(&s), str_hash_lit("dungeon"));
    expect_ne(symbol_hash(&s), symbol_hash_c("dungeom"));

    struct symbol empty = make_symbol("");
    expect_eq(symbol_hash(&empty), symbol_hash_c(""));
    expect_eq(symbol_hash(&empty), hash_init());
}


// -----------------------------------------------------------------------------
// save / load
// -----------------------------------------------------------------------------

static void symbol_check_load_fail(struct test_loc loc, const void *bytes, size_t len)
{
    test_scope_push(loc, "corrupt bytes len=%zu", len);
    struct save *save = save_mem_alloc();
    require_not_null(save);
    size_t cap = save_cap(save);
    require(len <= cap);
    size_t pad = cap - len;
    if (len) memcpy((uint8_t *) save_bytes(save) + pad, bytes, len);
    save_read_skip(save, pad);

    struct symbol sym = make_symbol("sentinel_value");
    test_stderr_clear();
    expect(!symbol_load(&sym, save));
    expect_eq(sym.len, 0U);
    expect_eq(sym.zero, 0);
    for (size_t i = 0; i < symbol_cap; ++i)
        expect_eq(sym.c[i], 0);

    save_mem_free(save);
    test_scope_pop();
}

static void symbol_save_load(void)
{
    struct save *save = save_mem_alloc();
    require_not_null(save);

    struct symbol empty = make_symbol("");
    struct symbol norm = make_symbol("oak_tree");
    struct symbol max30 = make_symbol("abcdefghijklmnopqrstuvwxyz1234");

    symbol_save(&empty, save);
    symbol_save(&norm, save);
    symbol_save(&max30, save);
    symbol_save(&norm, save);

    size_t written = save_len(save);
    save_mem_reset(save);

    struct symbol out = {0};
    expect(symbol_load(&out, save));
    expect(symbol_eq(&out, &empty));

    expect(symbol_load(&out, save));
    expect(symbol_eq(&out, &norm));

    expect(symbol_load(&out, save));
    expect(symbol_eq(&out, &max30));

    // Loading a shorter symbol into a dirty struct must zero stale trailing bytes.
    expect(symbol_load(&out, save));
    expect(symbol_eq(&out, &norm));
    expect_eq(out.zero, 0);
    for (size_t i = norm.len; i < symbol_cap; ++i)
        expect_eq(out.c[i], 0);

    expect_eq(save_len(save), written);
    save_mem_free(save);
}

static void symbol_load_corruption(void)
{
    symbol_check_load_fail(test_loc_here(), nullptr, 0);

    const uint8_t bad_magic[] = { save_magic_bits };
    symbol_check_load_fail(test_loc_here(), bad_magic, sizeof(bad_magic));

    const uint8_t trunc_len[] = { save_magic_symbol };
    symbol_check_load_fail(test_loc_here(), trunc_len, sizeof(trunc_len));

    const uint8_t len_over_cap[] = { save_magic_symbol, 31, 'a', 'b', 'c' };
    symbol_check_load_fail(test_loc_here(), len_over_cap, sizeof(len_over_cap));

    uint8_t full_over_cap[1 + 1 + 31 + 1] = { save_magic_symbol, 31 };
    memset(full_over_cap + 2, 'z', 31);
    full_over_cap[sizeof(full_over_cap) - 1] = save_magic_symbol;
    symbol_check_load_fail(test_loc_here(), full_over_cap, sizeof(full_over_cap));

    const uint8_t len_255[] = { save_magic_symbol, 255, 'x', 'y' };
    symbol_check_load_fail(test_loc_here(), len_255, sizeof(len_255));

    const uint8_t trunc_payload[] = { save_magic_symbol, 10, 'a', 'b', 'c' };
    symbol_check_load_fail(test_loc_here(), trunc_payload, sizeof(trunc_payload));

    const uint8_t missing_tail_magic[] = {
        save_magic_symbol, 2, 'o', 'k'
    };
    symbol_check_load_fail(test_loc_here(), missing_tail_magic, sizeof(missing_tail_magic));

    const uint8_t bad_tail_magic[] = {
        save_magic_symbol, 2, 'o', 'k', save_magic_str
    };
    symbol_check_load_fail(test_loc_here(), bad_tail_magic, sizeof(bad_tail_magic));
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

#define symbol_named_case(_name, _fn) { .name = #_name, .fn = (_fn) }

static const struct test_case symbol_tests[] = {
    test_case(symbol_make_and_str),
    symbol_named_case(symbol_concat, symbol_concat_test),
    test_case(symbol_char_and_parse),
    test_case(symbol_cmp_and_eq),
    symbol_named_case(symbol_hash, symbol_hash_test),
    test_case(symbol_save_load),
    test_case(symbol_load_corruption),
};

#undef symbol_named_case
