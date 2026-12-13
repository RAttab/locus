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

static void t_bits_u64_pop(void)
{
    expect_eq(u64_pop(0ULL), 0ULL);
    expect_eq(u64_pop(1ULL), 1ULL);
    expect_eq(u64_pop(1ULL << 63), 1ULL);
    expect_eq(u64_pop(0x5555555555555555ULL), 32ULL);
    expect_eq(u64_pop(0xdeadbeefcafebabeULL), 46ULL);
    expect_eq(u64_pop(UINT64_MAX), 64ULL);
}

static void t_bits_clz(void)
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

static void t_bits_u64_log2(void)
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

static void t_bits_u64_ctz(void)
{
    expect_eq(u64_ctz(0ULL), 64ULL);
    expect_eq(u64_ctz(1ULL), 0ULL);
    expect_eq(u64_ctz(8ULL), 3ULL);
    expect_eq(u64_ctz(1ULL << 63), 63ULL);
    expect_eq(u64_ctz(UINT64_MAX), 0ULL);
}

static void t_bits_u64_top_bot(void)
{
    expect_eq(u64_top(0ULL), 0U);
    expect_eq(u64_bot(0ULL), 0U);
    expect_eq(u64_top(0x123456789abcdef0ULL), 0x12345678U);
    expect_eq(u64_bot(0x123456789abcdef0ULL), 0x9abcdef0U);
    expect_eq(u64_top(UINT64_MAX), UINT32_MAX);
    expect_eq(u64_bot(UINT64_MAX), UINT32_MAX);
}

static void t_bits_ceil_div(void)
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

static void t_bits_i64_clamp(void)
{
    expect_eq(i64_clamp(-10, -5, 5), -5);
    expect_eq(i64_clamp(0, -5, 5), 0);
    expect_eq(i64_clamp(10, -5, 5), 5);
    expect_eq(i64_clamp(-5, -5, 5), -5);
    expect_eq(i64_clamp(5, -5, 5), 5);
}

static void t_bits_align(void)
{
    expect(is_aligned(0, 1));
    expect(is_aligned(7, 1));
    expect(is_aligned(0, 8));
    expect(!is_aligned(1, 8));
    expect(!is_aligned(7, 8));
    expect(is_aligned(8, 8));
    expect(is_aligned(64, 64));
    expect(!is_aligned(63, 64));

    alignas(16) uint8_t buf[32] = {0};
    expect(is_aligned_ptr(buf, 1));
    expect(is_aligned_ptr(buf, 8));
    expect(is_aligned_ptr(buf, 16));
    expect(!is_aligned_ptr(buf + 1, 8));
    expect(!is_aligned_ptr(buf + 4, 8));
    expect(is_aligned_ptr(buf + 8, 8));
    expect(!is_aligned_ptr(buf + 8, 16));
    expect(is_aligned_ptr(buf + 16, 16));

    size_t out = 0;
    expect(align_up(0, 8, &out));
    expect_eq(out, 0ULL);
    expect(align_up(1, 8, &out));
    expect_eq(out, 8ULL);
    expect(align_up(8, 8, &out));
    expect_eq(out, 8ULL);
    expect(align_up(9, 8, &out));
    expect_eq(out, 16ULL);
    expect(align_up(13, 1, &out));
    expect_eq(out, 13ULL);
    expect(align_up(SIZE_MAX - 7U, 8, &out));
    expect_eq(out, SIZE_MAX - 7U);
    expect(!align_up(SIZE_MAX - 6U, 8, &out));
    expect(!align_up(SIZE_MAX, 8, &out));
}

static void t_bits_align_cache(void)
{
    expect_eq(align_cache(0), 0ULL);
    expect_eq(align_cache(1), 64ULL);
    expect_eq(align_cache(63), 64ULL);
    expect_eq(align_cache(64), 64ULL);
    expect_eq(align_cache(65), 128ULL);
    expect_eq(align_cache(128), 128ULL);
    expect_eq(align_cache(129), 192ULL);
}

static void t_bits_saturate_add(void)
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

    expect_eq(u64_saturate_add(0, 0), 0ULL);
    expect_eq(u64_saturate_add(42, 58), 100ULL);
    expect_eq(u64_saturate_add(UINT64_MAX - 10ULL, 10), UINT64_MAX);
    expect_eq(u64_saturate_add(UINT64_MAX - 10ULL, 11), UINT64_MAX);
    expect_eq(u64_saturate_add(UINT64_MAX, 0), UINT64_MAX);
    expect_eq(u64_saturate_add(UINT64_MAX, UINT64_MAX), UINT64_MAX);
}


// -----------------------------------------------------------------------------
// struct bits: lifecycle, ops, flip
// -----------------------------------------------------------------------------

static void t_bits_init_free(void)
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

static void t_bits_set_unset_del(void)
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

static void t_bits_clear(void)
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

static void t_bits_query(void)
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

static void t_bits_grow_and_put(void)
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

static void t_bits_flip_ops(void)
{
    static constexpr size_t lens[] = { 0, 1, 5, 7, 63, 64, 65, 100, 128, 200 };
    for (size_t i = 0; i < array_len(lens); ++i)
        bits_check_flip_case(test_loc_here(), lens[i]);
}

static void t_bits_copy(void)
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

static void t_bits_eq(void)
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

static void t_bits_intersect(void)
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

static void t_bits_minus(void)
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

static void t_bits_contains(void)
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

static void t_bits_hash(void)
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

static void t_bits_dump(void)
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

static constexpr size_t bits_fuzz_max_len = 260;

struct bits_fuzz_state
{
    struct bits sets[2];
    bool models[2][bits_fuzz_max_len];
    size_t lens[2];
    size_t step;
    hash_val hash_seed;
};

static void bits_fuzz_check_tail_zero(struct test_loc loc, const struct bits *b)
{
    test_scope_push(loc, "len=%zu", b->len);
    size_t rem = b->len % 64;
    if (rem) {
        uint64_t last = bits_array_c(b)[b->len / 64];
        expect_eq(last >> rem, 0ULL);
    }
    test_scope_pop();
}

static void bits_fuzz_check_hash_and_dump(
        struct test_loc loc, const struct bits *a, hash_val seed)
{
    test_scope_push(loc, "len=%zu", a->len);

    hash_val h1 = bits_hash(a, seed);
    expect_eq(bits_hash(a, seed), h1);

    struct bits tmp;
    bits_init(&tmp);
    bits_copy(&tmp, a);
    expect_eq(bits_hash(&tmp, seed), h1);

    bits_flip(&tmp);
    bits_fuzz_check_tail_zero(loc, &tmp);
    expect_eq(bits_count(&tmp), a->len - bits_count(a));
    bits_flip(&tmp);
    bits_fuzz_check_tail_zero(loc, &tmp);
    expect(bits_eq(&tmp, a));
    expect_eq(bits_hash(&tmp, seed), h1);

    expect(bits_contains(a, a));
    bits_intersect(&tmp, &tmp);
    expect_eq(tmp.len, a->len);
    expect(bits_eq(&tmp, a));
    bits_minus(&tmp, &tmp);
    expect_eq(tmp.len, a->len);
    expect_eq(bits_count(&tmp), 0ULL);
    bits_free(&tmp);

    char full[1280] = {0};
    size_t full_len = bits_dump(a, full, sizeof(full));
    expect_lt(full_len, sizeof(full));
    expect_eq(strnlen(full, sizeof(full)), full_len);
    expect_ge(full_len, 3ULL);
    expect(full[0] == '{' && full[1] == ' ' && full[full_len - 1] == '}');
    expect_eq(bits_dump(a, nullptr, 0), full_len);

    char c1[1] = { 'x' };
    expect_eq(bits_dump(a, c1, sizeof(c1)), full_len);
    expect_eq(c1[0], '\0');

    char c4[4] = {0};
    expect_eq(bits_dump(a, c4, sizeof(c4)), full_len);
    size_t copied = locus_min(full_len, sizeof(c4) - 1);
    expect_eq(strnlen(c4, sizeof(c4)), copied);
    expect_mem_eq(c4, full, copied);

    test_scope_pop();
}

static void bits_fuzz_check_bitops(struct test_loc loc, uint64_t x)
{
    test_scope_push(loc, "bitops x=0x%lx", x);

    size_t pop_ref = 0;
    for (size_t b = 0; b < 64; ++b)
        pop_ref += (x >> b) & 1ULL;
    expect_eq(u64_pop(x), pop_ref);
    expect_eq(u64_pop(x) + u64_pop(~x), 64ULL);

    uint32_t x32 = (uint32_t) x;
    size_t c32 = u32_clz(x32);
    if (!x32) expect_eq(c32, 32ULL);
    else {
        expect_lt(c32, 32ULL);
        expect_eq((x32 << c32) >> 31, 1U);
    }

    size_t c64 = u64_clz(x);
    if (!x) expect_eq(c64, 64ULL);
    else {
        expect_lt(c64, 64ULL);
        expect_eq((x << c64) >> 63, 1ULL);
    }

    size_t lg = u64_log2(x);
    if (x <= 1) expect_eq(lg, 0ULL);
    else {
        expect_eq(lg, 63ULL - c64);
        expect_eq(x >> lg, 1ULL);
    }

    size_t tz = u64_ctz(x);
    if (!x) expect_eq(tz, 64ULL);
    else {
        expect_lt(tz, 64ULL);
        expect_eq((x >> tz) & 1ULL, 1ULL);
        if (tz) expect_eq(x & ((1ULL << tz) - 1), 0ULL);
    }

    expect_eq((((uint64_t) u64_top(x)) << 32) | u64_bot(x), x);
    test_scope_pop();
}

static void bits_fuzz_check_math(
        struct test_loc loc, uint64_t x, uint64_t y, int64_t clamp_v)
{
    test_scope_push(loc, "math x=0x%lx y=0x%lx", x, y);

    uint64_t ud = y ? y : 1ULL;
    uint64_t uq = u64_ceil_div(x, ud);
    if (!x) {
        expect_eq(uq, 0ULL);
    }
    else {
        expect_ge(uq, 1ULL);
        if (uq - 1 <= UINT64_MAX / ud) expect_lt((uq - 1) * ud, x);
        uint64_t prod = 0;
        if (!ckd_mul(&prod, uq, ud)) {
            expect_ge(prod, x);
            expect_lt(prod - x, ud);
        }
    }

    int64_t ix = (int64_t) x;
    int64_t id = (int64_t) y;
    if (!id || (ix == INT64_MIN && id == -1)) id = 1;
    uint64_t ax = (ix >= 0) ? (uint64_t) ix : (0ULL - (uint64_t) ix);
    uint64_t ad = (id >= 0) ? (uint64_t) id : (0ULL - (uint64_t) id);
    int64_t exp_cd = 0;
    if (ix != 0) {
        exp_cd = ((ix > 0) == (id > 0))
            ? (int64_t) u64_ceil_div(ax, ad)
            : (int64_t) (0ULL - (ax / ad));
    }
    expect_eq(i64_ceil_div(ix, id), exp_cd);

    int64_t lo = (int64_t) x <= (int64_t) y ? (int64_t) x : (int64_t) y;
    int64_t hi = (int64_t) x <= (int64_t) y ? (int64_t) y : (int64_t) x;
    int64_t cl = i64_clamp(clamp_v, lo, hi);
    expect_ge(cl, lo);
    expect_le(cl, hi);
    if (clamp_v < lo) expect_eq(cl, lo);
    else if (clamp_v > hi) expect_eq(cl, hi);
    else expect_eq(cl, clamp_v);

    size_t sz = (x <= SIZE_MAX - 64) ? x : (SIZE_MAX - 64);
    size_t al = align_cache(sz);
    expect_eq(al % 64, 0ULL);
    expect_ge(al, sz);
    expect_lt(al - sz, 64ULL);

    uint64_t sum = 0;
    bool ov = ckd_add(&sum, x, y);
    expect_eq(u8_saturate_add(x, y), (ov || sum > UINT8_MAX) ? UINT8_MAX : (uint8_t) sum);
    expect_eq(u16_saturate_add(x, y), (ov || sum > UINT16_MAX) ? UINT16_MAX : (uint16_t) sum);
    expect_eq(u32_saturate_add(x, y), (ov || sum > UINT32_MAX) ? UINT32_MAX : (uint32_t) sum);
    expect_eq(u64_saturate_add(x, y), ov ? UINT64_MAX : sum);

    test_scope_pop();
}

static void bits_fuzz_check_scalars(struct test_fuzz *fz)
{
    uint64_t x = test_fuzz_bool(fz) ? test_fuzz_edge_u64(fz) : test_fuzz_u64(fz);
    uint64_t y = test_fuzz_bool(fz) ? test_fuzz_edge_u64(fz) : test_fuzz_u64(fz);
    int64_t v = test_fuzz_edge_i64(fz);
    bits_fuzz_check_bitops(test_loc_here(), x);
    bits_fuzz_check_math(test_loc_here(), x, y, v);

    uint64_t sx = test_fuzz_range(fz, 0, 1024);
    uint64_t sy = test_fuzz_range(fz, 1, 1024);
    bits_fuzz_check_bitops(test_loc_here(), sx);
    bits_fuzz_check_math(test_loc_here(), sx, sy, test_fuzz_irange(fz, -2048, 2048));
    expect_eq(align_cache(0), 0ULL);
}

static void bits_fuzz_check_invariants(
        struct test_loc loc, struct bits_fuzz_state *s)
{
    bits_check_model(loc, &s->sets[0], s->models[0], s->lens[0]);
    bits_check_model(loc, &s->sets[1], s->models[1], s->lens[1]);
    bits_fuzz_check_tail_zero(loc, &s->sets[0]);
    bits_fuzz_check_tail_zero(loc, &s->sets[1]);
    bits_fuzz_check_pair(loc,
                         &s->sets[0], s->models[0], s->lens[0],
                         &s->sets[1], s->models[1], s->lens[1]);

    if ((s->step % 8) == 0) {
        bits_fuzz_check_hash_and_dump(loc, &s->sets[0], s->hash_seed);
        bits_fuzz_check_hash_and_dump(loc, &s->sets[1], s->hash_seed);
    }
    s->step++;
}

static size_t bits_fuzz_pick_target(struct test_fuzz *fz)
{
    return test_fuzz_bool(fz) ? 1 : 0;
}

static void bits_fuzz_op_grow(struct test_fuzz *fz, struct bits_fuzz_state *s)
{
    size_t idx = bits_fuzz_pick_target(fz);
    struct bits *dst = &s->sets[idx];
    size_t new_len = bits_fuzz_pick_len(fz);
    size_t prev_len = dst->len;
    uint64_t prev_bits = dst->bits;

    bits_grow(dst, new_len);
    if (new_len <= prev_len) {
        expect_eq(dst->len, prev_len);
        expect_eq(dst->bits, prev_bits);
    }
    else {
        s->lens[idx] = new_len;
    }
}

static void bits_fuzz_op_set(struct test_fuzz *fz, struct bits_fuzz_state *s)
{
    size_t t = bits_fuzz_pick_target(fz);
    if (!s->lens[t]) return;
    size_t idx = test_fuzz_index(fz, s->lens[t]);
    bits_set(&s->sets[t], idx);
    s->models[t][idx] = true;
}

static void bits_fuzz_op_put(struct test_fuzz *fz, struct bits_fuzz_state *s)
{
    size_t t = bits_fuzz_pick_target(fz);
    size_t idx = test_fuzz_index(fz, bits_fuzz_max_len);
    bits_put(&s->sets[t], idx);
    if (idx >= s->lens[t]) s->lens[t] = idx + 1;
    s->models[t][idx] = true;
}

static void bits_fuzz_op_unset(struct test_fuzz *fz, struct bits_fuzz_state *s)
{
    size_t t = bits_fuzz_pick_target(fz);
    if (!s->lens[t]) return;
    size_t idx = test_fuzz_index(fz, s->lens[t]);
    bits_unset(&s->sets[t], idx);
    s->models[t][idx] = false;
}

static void bits_fuzz_op_del(struct test_fuzz *fz, struct bits_fuzz_state *s)
{
    size_t t = bits_fuzz_pick_target(fz);
    size_t idx = test_fuzz_index(fz, bits_fuzz_max_len);
    bits_del(&s->sets[t], idx);
    if (idx < s->lens[t]) s->models[t][idx] = false;
}

static void bits_fuzz_op_flip(struct test_fuzz *fz, struct bits_fuzz_state *s)
{
    size_t t = bits_fuzz_pick_target(fz);
    bits_flip(&s->sets[t]);
    for (size_t i = 0; i < s->lens[t]; ++i)
        s->models[t][i] = !s->models[t][i];
}

static void bits_fuzz_op_clear(struct test_fuzz *fz, struct bits_fuzz_state *s)
{
    size_t t = bits_fuzz_pick_target(fz);
    bits_clear(&s->sets[t]);
    if (s->lens[t] > 0) memset(s->models[t], 0, s->lens[t]);
}

static void bits_fuzz_op_copy(struct test_fuzz *fz, struct bits_fuzz_state *s)
{
    size_t t = bits_fuzz_pick_target(fz);
    size_t o = 1 - t;
    if (test_fuzz_chance(fz, 1, 8)) {
        bits_copy(&s->sets[t], &s->sets[t]);
        return;
    }
    bits_copy(&s->sets[t], &s->sets[o]);
    s->lens[t] = s->lens[o];
    memcpy(s->models[t], s->models[o], sizeof(s->models[0]));
}

static void bits_fuzz_op_intersect(struct test_fuzz *fz, struct bits_fuzz_state *s)
{
    size_t t = bits_fuzz_pick_target(fz);
    size_t o = 1 - t;
    if (test_fuzz_chance(fz, 1, 8)) {
        bits_intersect(&s->sets[t], &s->sets[t]);
        return;
    }
    bits_intersect(&s->sets[t], &s->sets[o]);
    for (size_t i = 0; i < s->lens[t]; ++i)
        s->models[t][i] = s->models[t][i] && (i < s->lens[o] && s->models[o][i]);
}

static void bits_fuzz_op_minus(struct test_fuzz *fz, struct bits_fuzz_state *s)
{
    size_t t = bits_fuzz_pick_target(fz);
    size_t o = 1 - t;
    if (test_fuzz_chance(fz, 1, 8)) {
        bits_minus(&s->sets[t], &s->sets[t]);
        if (s->lens[t] > 0) memset(s->models[t], 0, s->lens[t]);
        return;
    }
    bits_minus(&s->sets[t], &s->sets[o]);
    for (size_t i = 0; i < s->lens[t] && i < s->lens[o]; ++i)
        if (s->models[o][i]) s->models[t][i] = false;
}

static void bits_fuzz_check_freed_and_reuse(
        struct test_loc loc, struct bits *b)
{
    test_scope_push(loc, "free_reuse");
    for (int pass = 0; pass < 2; ++pass) {
        bits_free(b);
        expect_eq(b->len, 0ULL);
        expect_eq(b->bits, 0ULL);
        expect(bits_inline(b));
        expect_eq(bits_count(b), 0ULL);
    }
    bits_put(b, 70);
    expect_eq(b->len, 71ULL);
    expect(!bits_inline(b));
    expect(bits_test(b, 70));
    bits_free(b);
    expect_eq(b->len, 0ULL);
    expect_eq(b->bits, 0ULL);
    expect(bits_inline(b));
    test_scope_pop();
}

static void t_bits_fuzz(void)
{
    static const test_fuzz_op_t(struct bits_fuzz_state) ops[] = {
        { 10, "grow", bits_fuzz_op_grow },
        { 20, "set", bits_fuzz_op_set },
        { 15, "put", bits_fuzz_op_put },
        { 10, "unset", bits_fuzz_op_unset },
        { 10, "del", bits_fuzz_op_del },
        { 10, "flip", bits_fuzz_op_flip },
        { 5, "clear", bits_fuzz_op_clear },
        { 6, "copy", bits_fuzz_op_copy },
        { 7, "intersect", bits_fuzz_op_intersect },
        { 7, "minus", bits_fuzz_op_minus },
    };

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(256);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        bits_fuzz_check_scalars(&fz);

        struct bits_fuzz_state s = { .hash_seed = test_fuzz_u64(&fz) };
        bits_init(&s.sets[0]);
        bits_init(&s.sets[1]);

        s.lens[0] = bits_fuzz_pick_len(&fz);
        s.lens[1] = bits_fuzz_pick_len(&fz);
        bits_grow(&s.sets[0], s.lens[0]);
        bits_grow(&s.sets[1], s.lens[1]);

        test_fuzz_steps(&fz, &s, ops, 16, 64, bits_fuzz_check_invariants);

        bits_fuzz_check_hash_and_dump(test_loc_here(), &s.sets[0], s.hash_seed);
        bits_fuzz_check_hash_and_dump(test_loc_here(), &s.sets[1], s.hash_seed);
        bits_fuzz_check_freed_and_reuse(test_loc_here(), &s.sets[1]);
        bits_fuzz_check_freed_and_reuse(test_loc_here(), &s.sets[0]);

        char err[128] = {0};
        expect_eq(test_stderr_read(err, sizeof(err)), 0ULL);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------


static const struct test_case bits_tests[] = {
    test_case(bits_u64_pop),
    test_case(bits_clz),
    test_case(bits_u64_log2),
    test_case(bits_u64_ctz),
    test_case(bits_u64_top_bot),
    test_case(bits_ceil_div),
    test_case(bits_i64_clamp),
    test_case(bits_align),
    test_case(bits_align_cache),
    test_case(bits_saturate_add),
    test_case(bits_init_free),
    test_case(bits_set_unset_del),
    test_case(bits_clear),
    test_case(bits_query),
    test_case(bits_grow_and_put),
    test_case(bits_flip_ops),
    test_case(bits_copy),
    test_case(bits_eq),
    test_case(bits_intersect),
    test_case(bits_minus),
    test_case(bits_contains),
    test_case(bits_hash),
    test_case(bits_dump),
    test_fuzz_case(bits_fuzz),
};
