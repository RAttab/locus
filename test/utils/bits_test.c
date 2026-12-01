/* bits_test.c
   Rémi Attab (remi.attab@gmail.com), 29 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void bits_test_make_pattern(
        struct bits *bits, size_t len, size_t step, size_t off)
{
    bits_init(bits);
    bits_grow(bits, len);
    for (size_t i = off; i < len; i += step)
        bits_set(bits, i);
}

static void bits_check_model(
        struct test_loc loc,
        const struct bits *bits,
        const bool *exp,
        size_t len)
{
    test_scope_push(loc, "len=%zu", len);

    expect_eq(bits->len, len);
    expect_eq(bits_inline(bits), (bool) (len <= 64));

    size_t exp_count = 0;
    size_t exp_msb = len;
    for (size_t i = 0; i < len; ++i) {
        if (exp[i]) {
            exp_count++;
            exp_msb = i;
        }
        expect_eq_f(bits_test(bits, i), exp[i], "test idx=%zu", i);
        expect_eq_f(bits_has(bits, i), exp[i], "has idx=%zu", i);
    }

    expect(!bits_has(bits, len));
    expect(!bits_has(bits, len + 64));
    expect_eq(bits_count(bits), exp_count);
    expect_eq(bits_msb(bits), exp_msb);

    size_t seen = 0;
    size_t ix = bits_next(bits, 0);
    for (size_t i = 0; i < len; ++i) {
        if (!exp[i]) continue;
        expect_eq_f(ix, i, "next idx=%zu", i);
        seen++;
        ix = (ix < len) ? bits_next(bits, ix + 1) : len;
    }
    expect_eq(ix, len);
    expect_eq(seen, exp_count);
    expect_eq(bits_next(bits, len), len);

    test_scope_pop();
}


// -----------------------------------------------------------------------------
// bitops & math
// -----------------------------------------------------------------------------

static void bits_u64_pop(void)
{
    expect_eq(u64_pop(0ULL), 0ULL);
    expect_eq(u64_pop(1ULL), 1ULL);
    expect_eq(u64_pop(1ULL << 63), 1ULL);
    expect_eq(u64_pop(0x5555555555555555ULL), 32ULL);
    expect_eq(u64_pop(0xdeadbeefcafebabeULL), 46ULL);
    expect_eq(u64_pop(UINT64_MAX), 64ULL);
}

static void bits_clz(void)
{
    expect_eq(u32_clz(0U), 32ULL);
    expect_eq(u32_clz(1U), 31ULL);
    expect_eq(u32_clz(0x80000000U), 0ULL);
    expect_eq(u32_clz(0x00ff0000U), 8ULL);
    expect_eq(u32_clz(UINT32_MAX), 0ULL);

    expect_eq(u64_clz(0ULL), 64ULL);
    expect_eq(u64_clz(1ULL), 63ULL);
    expect_eq(u64_clz(1ULL << 63), 0ULL);
    expect_eq(u64_clz(0x0000ffff00000000ULL), 16ULL);
    expect_eq(u64_clz(UINT64_MAX), 0ULL);
}

static void bits_u64_log2(void)
{
    expect_eq(u64_log2(0ULL), 0ULL);
    expect_eq(u64_log2(1ULL), 0ULL);
    expect_eq(u64_log2(2ULL), 1ULL);
    expect_eq(u64_log2(3ULL), 1ULL);
    expect_eq(u64_log2(4ULL), 2ULL);
    expect_eq(u64_log2(63ULL), 5ULL);
    expect_eq(u64_log2(64ULL), 6ULL);
    expect_eq(u64_log2((1ULL << 63) - 1), 62ULL);
    expect_eq(u64_log2(1ULL << 63), 63ULL);
    expect_eq(u64_log2(UINT64_MAX), 63ULL);
}

static void bits_u64_ctz(void)
{
    expect_eq(u64_ctz(0ULL), 64ULL);
    expect_eq(u64_ctz(1ULL), 0ULL);
    expect_eq(u64_ctz(8ULL), 3ULL);
    expect_eq(u64_ctz(1ULL << 63), 63ULL);
    expect_eq(u64_ctz(UINT64_MAX), 0ULL);
}

static void bits_u64_top_bot(void)
{
    expect_eq(u64_top(0ULL), 0U);
    expect_eq(u64_bot(0ULL), 0U);
    expect_eq(u64_top(0x123456789abcdef0ULL), 0x12345678U);
    expect_eq(u64_bot(0x123456789abcdef0ULL), 0x9abcdef0U);
    expect_eq(u64_top(UINT64_MAX), UINT32_MAX);
    expect_eq(u64_bot(UINT64_MAX), UINT32_MAX);
}

static void bits_ceil_div(void)
{
    expect_eq(i64_ceil_div(0, 1), 0);
    expect_eq(i64_ceil_div(0, 64), 0);
    expect_eq(i64_ceil_div(0, -64), 0);
    expect_eq(i64_ceil_div(1, 64), 1);
    expect_eq(i64_ceil_div(64, 64), 1);
    expect_eq(i64_ceil_div(65, 64), 2);
    expect_eq(i64_ceil_div(-1, 4), 0);
    expect_eq(i64_ceil_div(-4, 4), -1);
    expect_eq(i64_ceil_div(-5, 4), -1);
    expect_eq(i64_ceil_div(5, -2), -2);
    expect_eq(i64_ceil_div(-5, -2), 3);
    expect_eq(i64_ceil_div(INT64_MAX, 1), INT64_MAX);
    expect_eq(i64_ceil_div(INT64_MAX, 2), (INT64_MAX / 2) + 1);
    expect_eq(i64_ceil_div(INT64_MIN, 2), INT64_MIN / 2);
    expect_eq(i64_ceil_div(INT64_MIN, -3), (INT64_MIN / -3) + 1);

    expect_eq(u64_ceil_div(0ULL, 1ULL), 0ULL);
    expect_eq(u64_ceil_div(0ULL, 64ULL), 0ULL);
    expect_eq(u64_ceil_div(0ULL, UINT64_MAX), 0ULL);
    expect_eq(u64_ceil_div(1ULL, 64ULL), 1ULL);
    expect_eq(u64_ceil_div(64ULL, 64ULL), 1ULL);
    expect_eq(u64_ceil_div(65ULL, 64ULL), 2ULL);
    expect_eq(u64_ceil_div(128ULL, 64ULL), 2ULL);
    expect_eq(u64_ceil_div(129ULL, 64ULL), 3ULL);
    expect_eq(u64_ceil_div(UINT64_MAX, 1ULL), UINT64_MAX);
    expect_eq(u64_ceil_div(UINT64_MAX, 2ULL), 1ULL << 63);
    expect_eq(u64_ceil_div(UINT64_MAX - 1, 2ULL), (1ULL << 63) - 1);
    expect_eq(u64_ceil_div(UINT64_MAX, UINT64_MAX), 1ULL);
    expect_gt(u64_ceil_div(UINT64_MAX, 1ULL), (uint64_t) INT64_MAX);
}

static void bits_i64_clamp(void)
{
    expect_eq(i64_clamp(-10, -5, 5), -5);
    expect_eq(i64_clamp(0, -5, 5), 0);
    expect_eq(i64_clamp(10, -5, 5), 5);
    expect_eq(i64_clamp(-5, -5, 5), -5);
    expect_eq(i64_clamp(5, -5, 5), 5);
}

static void bits_align_cache(void)
{
    expect_eq(align_cache(0), 0ULL);
    expect_eq(align_cache(1), 64ULL);
    expect_eq(align_cache(63), 64ULL);
    expect_eq(align_cache(64), 64ULL);
    expect_eq(align_cache(65), 128ULL);
    expect_eq(align_cache(128), 128ULL);
    expect_eq(align_cache(129), 192ULL);
}

static void bits_saturate_add(void)
{
    expect_eq(u8_saturate_add(0, 0), 0ULL);
    expect_eq(u8_saturate_add(200, 55), 255ULL);
    expect_eq(u8_saturate_add(200, 56), UINT8_MAX);
    expect_eq(u8_saturate_add(UINT64_MAX, 0), UINT8_MAX);
    expect_eq(u8_saturate_add(UINT64_MAX, UINT64_MAX), UINT8_MAX);

    expect_eq(u16_saturate_add(0, 0), 0ULL);
    expect_eq(u16_saturate_add(65500, 35), 65535ULL);
    expect_eq(u16_saturate_add(65500, 36), UINT16_MAX);
    expect_eq(u16_saturate_add(UINT64_MAX, 0), UINT16_MAX);
    expect_eq(u16_saturate_add(UINT64_MAX, UINT64_MAX), UINT16_MAX);

    expect_eq(u32_saturate_add(0, 0), 0ULL);
    expect_eq(u32_saturate_add(UINT32_MAX - 10ULL, 10), UINT32_MAX);
    expect_eq(u32_saturate_add(UINT32_MAX - 10ULL, 11), UINT32_MAX);
    expect_eq(u32_saturate_add(UINT64_MAX, 0), UINT32_MAX);
    expect_eq(u32_saturate_add(UINT64_MAX, UINT64_MAX), UINT32_MAX);
}


// -----------------------------------------------------------------------------
// struct bits: lifecycle, ops, flip
// -----------------------------------------------------------------------------

static void bits_init_free(void)
{
    static constexpr size_t lens[] = { 0, 1, 7, 63, 64, 65, 100, 128, 200 };

    for (size_t i = 0; i < array_len(lens); ++i) {
        size_t len = lens[i];
        test_scope("len=%zu", len) {
            struct bits bits;
            bits_init(&bits);
            expect_eq(bits.len, 0ULL);
            expect(bits_inline(&bits));

            bits_grow(&bits, len);
            expect_eq(bits.len, len);
            expect_eq(bits_inline(&bits), (bool) (len <= 64));

            bits_free(&bits);
            expect_eq(bits.len, 0ULL);
            expect(bits_inline(&bits));
            expect_eq(bits_count(&bits), 0ULL);
            expect_eq(bits_msb(&bits), 0ULL);
            expect_eq(bits_next(&bits, 0), 0ULL);

            bits_free(&bits);
        }
    }
}

static void bits_set_unset_del(void)
{
    static constexpr size_t lens[] = { 0, 1, 7, 63, 64, 65, 100, 128, 200 };

    for (size_t i = 0; i < array_len(lens); ++i) {
        size_t len = lens[i];
        bool exp[200] = { 0 };

        struct bits bits;
        bits_init(&bits);
        bits_grow(&bits, len);

        if (len > 0) {
            bits_set(&bits, 0);
            exp[0] = true;
            if (len > 1) {
                bits_set(&bits, len - 1);
                exp[len - 1] = true;
            }
            if (len > 64) {
                bits_set(&bits, 63);
                bits_set(&bits, 64);
                exp[63] = true;
                exp[64] = true;
            }
            bits_check_model(test_loc_here(), &bits, exp, len);

            bits_unset(&bits, 0);
            exp[0] = false;
            bits_del(&bits, len - 1);
            exp[len - 1] = false;
            bits_del(&bits, len + 10);
            bits_check_model(test_loc_here(), &bits, exp, len);
        }

        bits_free(&bits);
    }
}

static void bits_clear_test(void)
{
    static constexpr size_t lens[] = { 0, 1, 7, 63, 64, 65, 100, 128, 200 };

    for (size_t i = 0; i < array_len(lens); ++i) {
        size_t len = lens[i];
        bool exp[200] = { 0 };

        struct bits bits;
        bits_test_make_pattern(&bits, len, 3, 0);
        bits_clear(&bits);
        bits_check_model(test_loc_here(), &bits, exp, len);
        bits_free(&bits);
    }
}

static void bits_query(void)
{
    static constexpr size_t lens[] = { 0, 1, 7, 63, 64, 65, 100, 128, 200 };

    for (size_t i = 0; i < array_len(lens); ++i) {
        size_t len = lens[i];
        bool exp[200] = { 0 };

        struct bits bits;
        bits_init(&bits);
        bits_grow(&bits, len);
        bits_check_model(test_loc_here(), &bits, exp, len);

        for (size_t j = 1; j < len; j += 7) {
            bits_set(&bits, j);
            exp[j] = true;
        }
        bits_check_model(test_loc_here(), &bits, exp, len);

        bits_free(&bits);
    }
}

static void bits_grow_and_put(void)
{
    struct bits bits;
    bits_init(&bits);

    bits_put(&bits, 0);
    bits_put(&bits, 63);
    expect_eq(bits.len, 64ULL);
    expect(bits_inline(&bits));
    expect(bits_test(&bits, 0));
    expect(bits_test(&bits, 63));
    expect_eq(bits_count(&bits), 2ULL);

    bits_put(&bits, 64);
    expect_eq(bits.len, 65ULL);
    expect(!bits_inline(&bits));
    expect(bits_test(&bits, 0));
    expect(bits_test(&bits, 63));
    expect(bits_test(&bits, 64));
    expect_eq(bits_count(&bits), 3ULL);

    bits_grow(&bits, 10);
    expect_eq(bits.len, 65ULL);

    bits_grow(&bits, 200);
    expect_eq(bits.len, 200ULL);
    expect(bits_test(&bits, 0));
    expect(bits_test(&bits, 63));
    expect(bits_test(&bits, 64));
    for (size_t i = 65; i < 200; ++i)
        expect(!bits_test(&bits, i));

    bits_put(&bits, 199);
    expect_eq(bits_msb(&bits), 199ULL);
    expect_eq(bits_count(&bits), 4ULL);

    bits_free(&bits);
}

static void bits_check_flip_case(struct test_loc loc, size_t len)
{
    test_scope_push(loc, "len=%zu", len);

    bool exp_orig[200] = { 0 };
    bool exp_flip[200] = { 0 };
    struct bits bits;
    struct bits manual;
    bits_init(&bits);
    bits_init(&manual);
    bits_grow(&bits, len);
    bits_grow(&manual, len);

    for (size_t i = 0; i < len; ++i) {
        bool set = (i % 3 == 0) && (i != len - 1);
        exp_orig[i] = set;
        exp_flip[i] = !set;
        if (set) bits_set(&bits, i);
        else bits_set(&manual, i);
    }

    bits_flip(&bits);
    bits_check_model(loc, &bits, exp_flip, len);
    expect(bits_eq(&bits, &manual));
    expect_eq(bits_hash(&bits, 0), bits_hash(&manual, 0));

    bits_flip(&bits);
    bits_check_model(loc, &bits, exp_orig, len);

    bits_clear(&bits);
    bits_flip(&bits);
    for (size_t i = 0; i < len; ++i)
        exp_flip[i] = true;
    bits_check_model(loc, &bits, exp_flip, len);

    bits_flip(&bits);
    memset(exp_orig, 0, sizeof(exp_orig));
    bits_check_model(loc, &bits, exp_orig, len);

    bits_free(&manual);
    bits_free(&bits);
    test_scope_pop();
}

static void bits_flip_ops(void)
{
    static constexpr size_t lens[] = { 0, 1, 5, 7, 63, 64, 65, 100, 128, 200 };
    for (size_t i = 0; i < array_len(lens); ++i)
        bits_check_flip_case(test_loc_here(), lens[i]);
}

static void bits_copy_test(void)
{
    struct bits small_a, small_b, large_a, large_b, empty;
    bits_test_make_pattern(&small_a, 20, 3, 1);
    bits_test_make_pattern(&large_a, 150, 7, 2);
    bits_init(&small_b);
    bits_init(&large_b);
    bits_init(&empty);

    bits_copy(&small_b, &small_a);
    expect_eq(small_b.len, small_a.len);
    expect(bits_eq(&small_b, &small_a));

    bits_copy(&large_b, &large_a);
    expect_eq(large_b.len, large_a.len);
    expect(bits_eq(&large_b, &large_a));

    // Shrink heap -> inline without leaking or keeping stale high bits.
    bits_copy(&large_b, &small_a);
    expect_eq(large_b.len, small_a.len);
    expect(bits_inline(&large_b));
    expect(bits_eq(&large_b, &small_a));

    // Shrink heap -> empty.
    bits_copy(&large_b, &large_a);
    bits_copy(&large_b, &empty);
    expect_eq(large_b.len, 0ULL);
    expect(bits_eq(&large_b, &empty));

    // Self-copy is a safe no-op.
    bits_copy(&large_a, &large_a);
    expect_eq(large_a.len, 150ULL);
    expect(bits_test(&large_a, 2));

    bits_free(&empty);
    bits_free(&large_b);
    bits_free(&large_a);
    bits_free(&small_b);
    bits_free(&small_a);
}

static void bits_eq_test(void)
{
    struct bits small_a, small_b, large_a, large_b, empty, padded;
    bits_test_make_pattern(&small_a, 20, 3, 1);
    bits_test_make_pattern(&small_b, 20, 3, 1);
    bits_test_make_pattern(&large_a, 150, 7, 2);
    bits_test_make_pattern(&large_b, 150, 7, 2);
    bits_init(&empty);

    expect(bits_eq(&empty, &empty));
    expect(bits_eq(&small_a, &small_b));
    expect(bits_eq(&large_a, &large_b));
    expect(!bits_eq(&small_a, &large_a));
    expect(!bits_eq(&small_a, &empty));

    // Different lengths with identical set bits are equal.
    bits_init(&padded);
    bits_grow(&padded, 150);
    for (size_t i = 1; i < 20; i += 3)
        bits_set(&padded, i);
    expect(bits_eq(&small_a, &padded));
    bits_set(&padded, 140);
    expect(!bits_eq(&small_a, &padded));

    bits_free(&padded);
    bits_free(&empty);
    bits_free(&large_b);
    bits_free(&large_a);
    bits_free(&small_b);
    bits_free(&small_a);
}

static void bits_intersect_test(void)
{
    struct bits lhs, rhs, empty;
    bits_init(&empty);

    // Intersect when lhs is longer (heap) than rhs (inline).
    bits_test_make_pattern(&lhs, 160, 2, 0);
    bits_test_make_pattern(&rhs, 32, 3, 0);
    bits_intersect(&lhs, &rhs);
    for (size_t i = 0; i < 160; ++i)
        expect_eq_f(bits_test(&lhs, i), (bool) ((i < 32) && (i % 6 == 0)), "idx=%zu", i);
    expect_eq(bits_count(&lhs), 6ULL);

    // Intersect with empty zeros all bits.
    bits_intersect(&lhs, &empty);
    expect_eq(bits_count(&lhs), 0ULL);

    bits_free(&empty);
    bits_free(&rhs);
    bits_free(&lhs);
}

static void bits_minus_test(void)
{
    struct bits lhs, rhs;

    // Minus keeps lhs bits beyond rhs->len.
    bits_test_make_pattern(&lhs, 130, 1, 0);
    bits_test_make_pattern(&rhs, 70, 2, 0);
    bits_minus(&lhs, &rhs);
    for (size_t i = 0; i < 130; ++i) {
        bool exp = (i >= 70) || (i % 2 != 0);
        expect_eq_f(bits_test(&lhs, i), exp, "minus idx=%zu", i);
    }

    bits_free(&rhs);
    bits_free(&lhs);
}

static void bits_contains_test(void)
{
    struct bits lhs, rhs;
    bits_init(&lhs);
    bits_init(&rhs);
    bits_grow(&lhs, 40);
    bits_grow(&rhs, 150);

    bits_set(&lhs, 5);
    bits_set(&lhs, 25);
    bits_set(&rhs, 5);
    expect(bits_contains(&lhs, &rhs));

    bits_set(&rhs, 120);
    expect(!bits_contains(&lhs, &rhs));
    expect(!bits_contains(&rhs, &lhs));

    bits_free(&rhs);
    bits_free(&lhs);
}

static void bits_hash_test(void)
{
    struct bits a, b;
    bits_init(&a);
    bits_init(&b);

    bits_grow(&a, 100);
    bits_set(&a, 0);
    bits_set(&a, 10);
    bits_set(&a, 65);

    bits_copy(&b, &a);
    expect_eq(bits_hash(&a, 123), bits_hash(&b, 123));
    bits_set(&b, 66);
    expect_ne(bits_hash(&a, 123), bits_hash(&b, 123));

    bits_free(&b);
    bits_free(&a);
}

static void bits_dump_test(void)
{
    struct bits a;
    bits_init(&a);

    char buf[64];
    size_t n = bits_dump(&a, buf, sizeof(buf));
    expect_str_eq(buf, "{ }");
    expect_eq(n, 3ULL);

    bits_grow(&a, 100);
    bits_set(&a, 0);
    bits_set(&a, 10);
    bits_set(&a, 65);

    n = bits_dump(&a, buf, sizeof(buf));
    expect_str_eq(buf, "{ 00 0a 41 }");
    expect_eq(n, 12ULL);

    // Truncation-safe small buffer.
    char tiny[5];
    n = bits_dump(&a, tiny, sizeof(tiny));
    expect_eq(n, 12ULL);
    expect_str_eq(tiny, "{ 00");

    bits_free(&a);
}

static void bits_save_load(void)
{
    static constexpr size_t lens[] = { 0, 1, 7, 63, 64, 65, 100, 128, 200 };

    struct save *save = save_mem_alloc();
    require_not_null(save);

    for (size_t i = 0; i < array_len(lens); ++i) {
        size_t len = lens[i];
        test_scope("len=%zu", len) {
            struct bits src;
            bits_test_make_pattern(&src, len, 5, 1);

            save_mem_reset(save);
            bits_save(&src, save);
            save_mem_reset(save);

            // Pre-populate dst with a larger heap bitset to verify clean reset.
            struct bits dst;
            bits_test_make_pattern(&dst, 200, 1, 0);

            expect(bits_load(&dst, save));
            expect_eq(dst.len, src.len);
            expect(bits_eq(&dst, &src));
            expect_eq(bits_hash(&dst, 0), bits_hash(&src, 0));

            bits_free(&dst);
            bits_free(&src);
        }
    }

    // Sequential multi-bitset save/load framing check.
    struct bits s1, s2, l1, l2;
    bits_test_make_pattern(&s1, 33, 3, 0);
    bits_test_make_pattern(&s2, 130, 7, 2);
    bits_init(&l1);
    bits_init(&l2);

    save_mem_reset(save);
    bits_save(&s1, save);
    bits_save(&s2, save);
    size_t written = save_len(save);
    save_mem_reset(save);

    expect(bits_load(&l1, save));
    expect(bits_load(&l2, save));
    expect_eq(save_len(save), written);
    expect(bits_eq(&l1, &s1));
    expect(bits_eq(&l2, &s2));

    bits_free(&l2);
    bits_free(&l1);
    bits_free(&s2);
    bits_free(&s1);

    save_mem_free(save);
}

static void bits_load_bad_magic_trunc(void)
{
    struct save *save = save_mem_alloc();
    require_not_null(save);

    struct bits src;
    bits_test_make_pattern(&src, 100, 3, 1);

    save_mem_reset(save);
    bits_save(&src, save);
    size_t written = save_len(save);
    uint8_t *bytes = save_bytes(save);

    // Bad start magic resets pre-populated dst and returns false.
    uint8_t orig_start = bytes[0];
    bytes[0] ^= 0x55;
    save_mem_reset(save);
    struct bits dst;
    bits_test_make_pattern(&dst, 150, 2, 0);
    expect(!bits_load(&dst, save));
    expect_eq(dst.len, 0ULL);
    expect(bits_inline(&dst));
    bytes[0] = orig_start;

    // Bad trailing magic resets pre-populated dst and returns false.
    uint8_t orig_end = bytes[written - 1];
    bytes[written - 1] ^= 0x55;
    save_mem_reset(save);
    bits_grow(&dst, 150);
    bits_set(&dst, 100);
    expect(!bits_load(&dst, save));
    expect_eq(dst.len, 0ULL);
    expect(bits_inline(&dst));
    bytes[written - 1] = orig_end;

    // Truncated len, truncated payload, and missing trailing magic near EOF.
    uint8_t valid_copy[64] = {0};
    require(written <= sizeof(valid_copy));
    memcpy(valid_copy, bytes, written);

    const size_t trunc_tails[] = {
        5,              // start magic (1) + partial len (4)
        1 + 8 + 8,      // start magic + len + 1 of 2 words
        written - 1,    // full payload, missing trailing magic
    };
    for (size_t i = 0; i < array_len(trunc_tails); ++i) {
        size_t tail = trunc_tails[i];
        test_scope("trunc tail=%zu", tail) {
            save_mem_reset(save);
            size_t cap = save_cap(save);
            size_t pad = cap - tail;
            uint8_t *raw = save_bytes(save);
            memset(raw, 0, pad);
            memcpy(raw + pad, valid_copy, tail);
            save_read_skip(save, pad);

            bits_grow(&dst, 150);
            expect(!bits_load(&dst, save));
            expect_eq(dst.len, 0ULL);
            expect(bits_inline(&dst));
        }
    }

    bits_free(&dst);
    bits_free(&src);
    save_mem_free(save);
}

static void bits_load_bogus_and_dirty(void)
{
    struct save *save = save_mem_alloc();
    require_not_null(save);

    struct bits dst;
    bits_init(&dst);

    // Bogus huge lengths (overflow-prone and exceeding remaining bytes).
    static constexpr size_t bogus_lens[] = {
        UINT64_MAX,
        (1ULL << 61) + 1,
        1000000ULL,
    };
    for (size_t i = 0; i < array_len(bogus_lens); ++i) {
        test_scope("bogus_len=%zu", bogus_lens[i]) {
            save_mem_reset(save);
            save_write_magic(save, save_magic_bits);
            save_write_value(save, bogus_lens[i]);
            save_write_magic(save, save_magic_bits);
            save_mem_reset(save);

            bits_grow(&dst, 150);
            expect(!bits_load(&dst, save));
            expect_eq(dst.len, 0ULL);
            expect(bits_inline(&dst));
        }
    }

    // Dirty unused high bits in final word are masked on load (inline & heap).
    static constexpr size_t dirty_lens[] = { 7, 70 };
    for (size_t i = 0; i < array_len(dirty_lens); ++i) {
        size_t len = dirty_lens[i];
        test_scope("dirty_high len=%zu", len) {
            struct bits clean;
            bits_test_make_pattern(&clean, len, 2, 0);

            save_mem_reset(save);
            bits_save(&clean, save);
            size_t words = u64_ceil_div(len, 64);
            size_t last_word_off = 1 + sizeof(clean.len) + (words - 1) * sizeof(uint64_t);
            uint64_t dirty_word = 0;
            memcpy(&dirty_word, save_bytes(save) + last_word_off, sizeof(dirty_word));
            dirty_word |= ~0ULL << (len % 64);
            memcpy(save_bytes(save) + last_word_off, &dirty_word, sizeof(dirty_word));
            save_mem_reset(save);

            expect(bits_load(&dst, save));
            expect_eq(dst.len, clean.len);
            expect(bits_eq(&dst, &clean));
            expect_eq(bits_count(&dst), bits_count(&clean));
            expect_eq(bits_hash(&dst, 0), bits_hash(&clean, 0));
            expect_eq(bits_array_c(&dst)[words - 1] >> (len % 64), 0ULL);

            bits_free(&clean);
        }
    }

    bits_free(&dst);
    save_mem_free(save);
}

static size_t bits_fuzz_pick_len(struct test_fuzz *fz)
{
    static constexpr size_t edge_lens[] = {
        0, 1, 63, 64, 65, 128, 129, 192, 256, 260,
    };

    if (test_fuzz_bool(fz))
        return edge_lens[test_fuzz_index(fz, array_len(edge_lens))];
    return (size_t) test_fuzz_range(fz, 0, 260);
}

static bool bits_fuzz_model_eq(
        const bool *lhs, size_t lhs_len, const bool *rhs, size_t rhs_len)
{
    size_t max_len = locus_max(lhs_len, rhs_len);
    for (size_t i = 0; i < max_len; ++i) {
        bool lv = i < lhs_len ? lhs[i] : false;
        bool rv = i < rhs_len ? rhs[i] : false;
        if (lv != rv) return false;
    }
    return true;
}

static bool bits_fuzz_model_contains(
        const bool *lhs, size_t lhs_len, const bool *rhs, size_t rhs_len)
{
    for (size_t i = 0; i < rhs_len; ++i) {
        if (!rhs[i]) continue;
        if (i >= lhs_len || !lhs[i]) return false;
    }
    return true;
}

static void bits_fuzz_check_pair(
        struct test_loc loc,
        const struct bits *a, const bool *ma, size_t la,
        const struct bits *b, const bool *mb, size_t lb)
{
    test_scope_push(loc, "la=%zu lb=%zu", la, lb);

    bool eq = bits_fuzz_model_eq(ma, la, mb, lb);
    expect_eq(bits_eq(a, b), eq);
    expect_eq(bits_eq(b, a), eq);

    expect_eq(bits_contains(a, b), bits_fuzz_model_contains(ma, la, mb, lb));
    expect_eq(bits_contains(b, a), bits_fuzz_model_contains(mb, lb, ma, la));

    test_scope_pop();
}

static void bits_fuzz_check_save(
        struct test_loc loc,
        struct test_fuzz *fz,
        struct save *save,
        const struct bits *src,
        const bool *model,
        size_t len)
{
    test_scope_push(loc, "save len=%zu", len);

    save_mem_reset(save);
    bits_save(src, save);
    size_t written = save_len(save);
    save_mem_reset(save);

    struct bits loaded;
    bits_init(&loaded);
    if (test_fuzz_bool(fz)) {
        bits_grow(&loaded, 130);
        bits_set(&loaded, 129);
    }

    expect(bits_load(&loaded, save));
    expect_eq(save_len(save), written);
    expect_eq(loaded.len, src->len);
    expect(bits_eq(&loaded, src));
    expect_eq(bits_hash(&loaded, 0), bits_hash(src, 0));
    bits_check_model(test_loc_here(), &loaded, model, len);

    if (len % 64 != 0) {
        save_mem_reset(save);
        bits_save(src, save);

        size_t words = u64_ceil_div(len, 64);
        size_t last_off = 1 + sizeof(src->len) + (words - 1) * sizeof(uint64_t);
        uint8_t *bytes = save_bytes(save);
        uint64_t word = 0;
        memcpy(&word, bytes + last_off, sizeof(word));
        word |= (test_fuzz_u64(fz) | 1ULL) << (len % 64);
        memcpy(bytes + last_off, &word, sizeof(word));
        save_mem_reset(save);

        expect(bits_load(&loaded, save));
        expect_eq(loaded.len, src->len);
        expect(bits_eq(&loaded, src));
        expect_eq(bits_count(&loaded), bits_count(src));
        expect_eq(bits_hash(&loaded, 0), bits_hash(src, 0));
        expect_eq(bits_array_c(&loaded)[words - 1] >> (len % 64), 0ULL);
    }

    bits_free(&loaded);
    test_scope_pop();
}

static void bits_fuzz(void)
{
    static constexpr size_t max_len = 260;
    static constexpr uint32_t op_weights[] = { 10, 20, 15, 10, 10, 10, 5, 6, 7, 7 };

    struct save *save = save_mem_alloc();
    require_not_null(save);

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(256);
    while (test_fuzz_next(&fz)) {
        struct bits a, b;
        bits_init(&a);
        bits_init(&b);

        bool model_a[260] = {0};
        bool model_b[260] = {0};
        size_t len_a = bits_fuzz_pick_len(&fz);
        size_t len_b = bits_fuzz_pick_len(&fz);
        bits_grow(&a, len_a);
        bits_grow(&b, len_b);

        size_t n_ops = (size_t) test_fuzz_range(&fz, 16, 64);
        for (size_t step = 0; step < n_ops && !test_failed() && !test_fuzz_eof(&fz); ++step) {
            test_scope("step=%zu", step) {
                bool use_b = test_fuzz_bool(&fz);
                struct bits *dst = use_b ? &b : &a;
                const struct bits *src = use_b ? &a : &b;
                bool *dst_m = use_b ? model_b : model_a;
                const bool *src_m = use_b ? model_a : model_b;
                size_t *dst_len = use_b ? &len_b : &len_a;
                size_t src_len = use_b ? len_a : len_b;

                size_t op = test_fuzz_pick(&fz, op_weights, array_len(op_weights));
                switch (op)
                {
                case 0: // grow
                {
                    size_t new_len = bits_fuzz_pick_len(&fz);
                    bits_grow(dst, new_len);
                    if (new_len > *dst_len) *dst_len = new_len;
                    break;
                }
                case 1: // set
                {
                    if (*dst_len > 0) {
                        size_t idx = test_fuzz_index(&fz, *dst_len);
                        bits_set(dst, idx);
                        dst_m[idx] = true;
                    }
                    break;
                }
                case 2: // put
                {
                    size_t idx = test_fuzz_index(&fz, max_len);
                    bits_put(dst, idx);
                    if (idx >= *dst_len) *dst_len = idx + 1;
                    dst_m[idx] = true;
                    break;
                }
                case 3: // unset
                {
                    if (*dst_len > 0) {
                        size_t idx = test_fuzz_index(&fz, *dst_len);
                        bits_unset(dst, idx);
                        dst_m[idx] = false;
                    }
                    break;
                }
                case 4: // del
                {
                    size_t idx = test_fuzz_index(&fz, max_len);
                    bits_del(dst, idx);
                    if (idx < *dst_len) dst_m[idx] = false;
                    break;
                }
                case 5: // flip
                {
                    bits_flip(dst);
                    for (size_t i = 0; i < *dst_len; ++i)
                        dst_m[i] = !dst_m[i];
                    break;
                }
                case 6: // clear
                {
                    bits_clear(dst);
                    if (*dst_len > 0) memset(dst_m, 0, *dst_len);
                    break;
                }
                case 7: // copy
                {
                    if (test_fuzz_chance(&fz, 1, 8)) {
                        bits_copy(dst, dst);
                    }
                    else {
                        bits_copy(dst, src);
                        *dst_len = src_len;
                        memcpy(dst_m, src_m, sizeof(model_a));
                    }
                    break;
                }
                case 8: // intersect
                {
                    bits_intersect(dst, src);
                    for (size_t i = 0; i < *dst_len; ++i)
                        dst_m[i] = dst_m[i] && (i < src_len && src_m[i]);
                    break;
                }
                default: // minus
                {
                    bits_minus(dst, src);
                    for (size_t i = 0; i < *dst_len && i < src_len; ++i)
                        if (src_m[i]) dst_m[i] = false;
                    break;
                }
                }

                bits_check_model(test_loc_here(), dst, dst_m, *dst_len);
                bits_fuzz_check_pair(test_loc_here(), &a, model_a, len_a, &b, model_b, len_b);
            }
        }

        bits_check_model(test_loc_here(), &a, model_a, len_a);
        bits_check_model(test_loc_here(), &b, model_b, len_b);
        bits_fuzz_check_pair(test_loc_here(), &a, model_a, len_a, &b, model_b, len_b);
        bits_fuzz_check_save(test_loc_here(), &fz, save, &a, model_a, len_a);
        bits_fuzz_check_save(test_loc_here(), &fz, save, &b, model_b, len_b);

        bits_free(&b);
        bits_free(&a);
    }

    save_mem_free(save);
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

#define bits_named_case(_name, _fn) { .name = #_name, .fn = (_fn) }

static const struct test_case bits_tests[] = {
    test_case(bits_u64_pop),
    test_case(bits_clz),
    test_case(bits_u64_log2),
    test_case(bits_u64_ctz),
    test_case(bits_u64_top_bot),
    test_case(bits_ceil_div),
    test_case(bits_i64_clamp),
    test_case(bits_align_cache),
    test_case(bits_saturate_add),
    test_case(bits_init_free),
    test_case(bits_set_unset_del),
    bits_named_case(bits_clear, bits_clear_test),
    test_case(bits_query),
    test_case(bits_grow_and_put),
    test_case(bits_flip_ops),
    bits_named_case(bits_copy, bits_copy_test),
    bits_named_case(bits_eq, bits_eq_test),
    bits_named_case(bits_intersect, bits_intersect_test),
    bits_named_case(bits_minus, bits_minus_test),
    bits_named_case(bits_contains, bits_contains_test),
    bits_named_case(bits_hash, bits_hash_test),
    bits_named_case(bits_dump, bits_dump_test),
    test_case(bits_save_load),
    test_case(bits_load_bad_magic_trunc),
    test_case(bits_load_bogus_and_dirty),
    test_fuzz_case(bits_fuzz),
};

#undef bits_named_case
