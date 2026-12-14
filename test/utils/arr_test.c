/* arr_test.c
   Rémi Attab (remi.attab@gmail.com), 01 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

struct arr_test_pair
{
    uint32_t a;
    uint64_t b;
};

typedef arr(struct arr_test_pair) arr_test_pairs;

static void arr_test_push_pair(arr_test_pairs *list, uint32_t a, uint64_t b)
{
    arr_push(list, { .a = a, .b = b });
}

static size_t arr_test_sum_a(const arr_test_pairs *list)
{
    if (arr_empty(list)) return 0;

    const struct arr_test_pair *first = arr_at(list, 0);
    const struct arr_test_pair *last = arr_last(list);
    const struct arr_test_pair *end = arr_end(list);
    expect_eq(last + 1, end);

    size_t sum = 0;
    for (const struct arr_test_pair *it = first; it != end; ++it)
        sum += it->a;
    return sum;
}

static void arr_test_check_zero_bytes(
        struct test_loc loc, const void *ptr, size_t len)
{
    test_scope_push(loc, "len=%zu", len);
    require_not_null(ptr);
    const uint8_t *bytes = ptr;
    for (size_t i = 0; i < len; ++i)
        expect_eq_f(bytes[i], 0U, "non-zero byte at offset %zu", i);
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// tests
// -----------------------------------------------------------------------------

static void t_arr_empty(void)
{
    arr(uint32_t) a = {0};

    expect(arr_empty(&a));
    expect_null(a.v);
    expect_eq(a.len, 0U);
    expect_eq(a.cap, 0U);
    expect_null(arr_last(&a));
    expect_null(arr_end(&a));

    arr_push(&a, 1U);
    expect(!arr_empty(&a));
    arr_pop(&a);
    expect(arr_empty(&a));

    arr_free(&a);
}

static void t_arr_reserve(void)
{
    arr(uint64_t) a = {0};

    arr_reserve(&a, 0);
    expect_null(a.v);
    expect_eq(a.cap, 0U);

    // First reserve uses exact cap (floor = 0) and zero-initializes.
    arr_reserve(&a, 5);
    require_not_null(a.v);
    expect_eq(a.len, 0U);
    expect_eq(a.cap, 5U);
    arr_test_check_zero_bytes(test_loc_here(), a.v, 5 * sizeof(uint64_t));

    for (uint64_t i = 0; i < 5; ++i)
        arr_push(&a, 100 + i);

    uint64_t *old_v = a.v;
    arr_reserve(&a, 3);
    arr_reserve(&a, 5);
    expect_eq(a.v, old_v);
    expect_eq(a.cap, 5U);

    // Subsequent reserve doubles: max(5 * 2, 6) == 10.
    arr_reserve(&a, 6);
    expect_eq(a.cap, 10U);
    expect_eq(a.len, 5U);
    for (uint64_t i = 0; i < 5; ++i)
        expect_eq(a.v[i], 100 + i);
    arr_test_check_zero_bytes(test_loc_here(), a.v + 5, 5 * sizeof(uint64_t));

    // Reserve exceeding 2x uses need directly: max(10 * 2, 50) == 50.
    arr_reserve(&a, 50);
    expect_eq(a.cap, 50U);
    for (uint64_t i = 0; i < 5; ++i)
        expect_eq(a.v[i], 100 + i);
    arr_test_check_zero_bytes(test_loc_here(), a.v + 5, 45 * sizeof(uint64_t));

    arr_free(&a);
}

static void t_arr_grow(void)
{
    arr(struct arr_test_pair) a = {0};

    expect_null(arr_grow(&a, 0));
    expect_null(a.v);
    expect_eq(a.len, 0U);
    expect_eq(a.cap, 0U);

    // Initial grow uses floor = arr_init_cap (8) and does not bump len.
    struct arr_test_pair *tail = arr_grow(&a, 1);
    require_not_null(tail);
    expect_eq(tail, a.v);
    expect_eq(a.len, 0U);
    expect_eq(a.cap, arr_init_cap);
    arr_test_check_zero_bytes(
            test_loc_here(), a.v, arr_init_cap * sizeof(struct arr_test_pair));

    // Ignored arr_grow also works cleanly without warnings.
    arr_grow(&a, 3);
    expect_eq(a.len, 0U);
    expect_eq(a.cap, arr_init_cap);

    for (uint32_t i = 0; i < arr_init_cap; ++i)
        arr_push(&a, { .a = i + 1, .b = (uint64_t) (i + 1) * 10 });
    expect_eq(a.len, arr_init_cap);
    expect_eq(a.cap, arr_init_cap);

    // Zero-size grow on a full non-empty array must not reallocate.
    struct arr_test_pair *base = a.v;
    expect_eq(arr_grow(&a, 0), base + arr_init_cap);
    expect_eq(a.v, base);
    expect_eq(a.cap, arr_init_cap);

    // Next grow doubles from 8 to 16 without bumping len.
    tail = arr_grow(&a, 1);
    require_not_null(tail);
    expect_eq(a.len, arr_init_cap);
    expect_eq(a.cap, arr_init_cap * 2);
    expect_eq(tail, a.v + a.len);
    arr_test_check_zero_bytes(
            test_loc_here(), tail, arr_init_cap * sizeof(struct arr_test_pair));

    // Large grow exceeds 2x (need = 8 + 40 = 48 > 32).
    tail = arr_grow(&a, 40);
    require_not_null(tail);
    expect_eq(a.len, arr_init_cap);
    expect_eq(a.cap, 48U);
    expect_eq(tail, a.v + a.len);
    arr_test_check_zero_bytes(
            test_loc_here(), a.v + 8, 40 * sizeof(struct arr_test_pair));

    arr_free(&a);
}

static void t_arr_add(void)
{
    arr(struct arr_test_pair) a = {0};

    // arr_add increments len and returns zeroed slots.
    for (uint32_t i = 0; i < arr_init_cap; ++i) {
        struct arr_test_pair *slot = arr_add(&a);
        require_not_null(slot);
        expect_eq(slot->a, 0U);
        expect_eq(slot->b, 0ULL);
        slot->a = i + 1;
        slot->b = (uint64_t) (i + 1) * 10;
    }
    expect_eq(a.len, arr_init_cap);
    expect_eq(a.cap, arr_init_cap);
    arr_free(&a);

    // Reserve below arr_init_cap (2) followed by arr_add past 2 doubles 2 -> 4.
    arr(uint64_t) b = {0};
    arr_reserve(&b, 2);
    expect_eq(b.cap, 2U);
    *arr_add(&b) = 11;
    *arr_add(&b) = 22;
    expect_eq(b.len, 2U);
    expect_eq(b.cap, 2U);

    uint64_t *third = arr_add(&b);
    require_not_null(third);
    expect_eq(b.len, 3U);
    expect_eq(b.cap, 4U);
    expect_eq(*third, 0ULL);
    expect_eq(b.v[0], 11ULL);
    expect_eq(b.v[1], 22ULL);
    arr_free(&b);
}

static void t_arr_push(void)
{
    arr(int) scalars = {0};

    // Ignored, captured, and nested arr_pop return values for scalars.
    arr_push(&scalars, 10);
    int *sp = arr_push(&scalars, 20);
    require_not_null(sp);
    expect_eq(*sp, 20);
    int *re_sp = arr_push(&scalars, arr_pop(&scalars));
    require_not_null(re_sp);
    expect_eq(scalars.len, 2U);
    expect_eq(*re_sp, 20);
    expect_eq(scalars.v[0], 10);
    expect_eq(scalars.v[1], 20);
    arr_free(&scalars);

    arr(struct arr_test_pair) pairs = {0};

    // Designated initializers (bare and explicit compound literal).
    arr_push(&pairs, { .a = 1, .b = 100 });
    auto p1 = arr_push(&pairs, { .a = 2, .b = 200 });
    require_not_null(p1);
    expect_eq(p1->a, 2U);
    expect_eq(p1->b, 200ULL);
    arr_push(&pairs, (struct arr_test_pair) { .a = 3, .b = 300 });

    for (uint32_t i = 4; i <= arr_init_cap; ++i)
        arr_push(&pairs, { .a = i, .b = (uint64_t) i * 100 });
    expect_eq(pairs.len, arr_init_cap);
    expect_eq(pairs.cap, arr_init_cap);

    // Self-push via *arr_at(&pairs, 0) across reallocation boundary (8 -> 16).
    arr_push(&pairs, *arr_at(&pairs, 0));
    expect_eq(pairs.len, arr_init_cap + 1);
    expect_eq(pairs.cap, arr_init_cap * 2);
    expect_eq(pairs.v[arr_init_cap].a, 1U);
    expect_eq(pairs.v[arr_init_cap].b, 100ULL);

    // Fill to 16 and self-push via *arr_last(&pairs) across realloc (16 -> 32).
    while (pairs.len + 1 < pairs.cap)
        arr_push(&pairs, { .a = 99, .b = 999 });
    arr_push(&pairs, { .a = 77, .b = 777 });
    assert(pairs.len > 0);

    auto p2 = arr_push(&pairs, *arr_last(&pairs));
    require_not_null(p2);
    expect_eq(pairs.len, 17U);
    expect_eq(pairs.cap, 32U);
    expect_eq(p2, &pairs.v[16]);
    expect_eq(p2->a, 77U);
    expect_eq(p2->b, 777ULL);

    // Fill to 32 and self-push via pairs.v[1] with captured pointer (32 -> 64).
    while (pairs.len < pairs.cap)
        arr_push(&pairs, { .a = 88, .b = 888 });

    auto p3 = arr_push(&pairs, pairs.v[1]);
    require_not_null(p3);
    expect_eq(pairs.len, 33U);
    expect_eq(pairs.cap, 64U);
    expect_eq(p3, &pairs.v[32]);
    expect_eq(p3->a, 2U);
    expect_eq(p3->b, 200ULL);

    arr_free(&pairs);
}

static void t_arr_append(void)
{
    arr(uint32_t) a = {0};
    const uint32_t src1[] = { 1, 2, 3 };
    const uint32_t src2[] = { 4, 5, 6, 7, 8, 9, 10 };

    // Zero-count append on empty array performs no alloc.
    expect_null(arr_append(&a, nullptr, 0));
    expect_null(arr_append(&a, src1, 0));
    expect_null(a.v);
    expect_eq(a.len, 0U);
    expect_eq(a.cap, 0U);

    // Zero-size append on a full non-empty array must not reallocate.
    arr_reserve(&a, 2);
    require_not_null(a.v);
    uint32_t *base = a.v;
    arr_push(&a, 10U);
    arr_push(&a, 20U);
    expect_eq(arr_append(&a, nullptr, 0), base + 2);
    expect_eq(a.v, base);
    expect_eq(a.len, 2U);
    expect_eq(a.cap, 2U);
    arr_free(&a);

    // Ignored return value.
    arr_append(&a, src1, array_len(src1));
    expect_eq(a.len, 3U);
    expect_eq(a.cap, arr_init_cap);

    // Captured return value across reallocation boundary (3 + 7 = 10 > 8 -> 16).
    uint32_t *dst = arr_append(&a, src2, array_len(src2));
    require_not_null(dst);
    expect_eq(dst, a.v + 3);
    expect_eq(a.len, 10U);
    expect_eq(a.cap, 16U);

    for (uint32_t i = 0; i < 10; ++i)
        expect_eq_f(a.v[i], i + 1, "index %u", i);

    // Zero-count append on non-empty array.
    arr_append(&a, src1, 0);
    expect_eq(a.len, 10U);
    expect_eq(arr_append(&a, nullptr, 0), a.v + 10);

    arr_free(&a);
}

static void t_arr_at_last_end(void)
{
    arr(int) a = {0};
    expect_null(arr_last(&a));
    expect_null(arr_end(&a));

    const int vals[] = { 10, 20, 30, 40, 50 };
    arr_append(&a, vals, array_len(vals));

    int *last = arr_last(&a);
    expect_eq(last, &a.v[4]);
    require_not_null(last);
    expect_eq(*last, 50);
    expect_eq(arr_at(&a, 0), &a.v[0]);
    expect_eq(*arr_at(&a, 2), 30);
    expect_eq(arr_end(&a), a.v + a.len);

    *arr_at(&a, 1) = 25;
    expect_eq(a.v[1], 25);

    arr_clear(&a);
    expect_null(arr_last(&a));
    expect_eq(arr_end(&a), a.v);

    arr_free(&a);
}

static void t_arr_trunc(void)
{
    arr(int) a = {0};
    arr_trunc(&a, 0);
    arr_trunc(&a, 5);
    expect_eq(a.len, 0U);
    expect_null(a.v);

    const int vals[] = { 10, 20, 30, 40, 50 };
    arr_append(&a, vals, array_len(vals));

    // Truncate above and equal to len are no-ops.
    arr_trunc(&a, 100);
    expect_eq(a.len, 5U);
    arr_trunc(&a, 5);
    expect_eq(a.len, 5U);

    // Truncate below len keeps cap and prefix.
    size_t cap = a.cap;
    arr_trunc(&a, 3);
    expect_eq(a.len, 3U);
    expect_eq(a.cap, cap);
    expect_eq(arr_end(&a), a.v + 3);
    int *last = arr_last(&a);
    require_not_null(last);
    expect_eq(*last, 30);
    expect_eq(a.v[0], 10);
    expect_eq(a.v[1], 20);

    arr_free(&a);
}

static void t_arr_pop(void)
{
    arr(int) a = {0};
    const int vals[] = { 10, 25, 30 };
    arr_append(&a, vals, array_len(vals));

    expect_eq(arr_pop(&a), 30);
    expect_eq(a.len, 2U);
    expect_eq(arr_pop(&a), 25);
    expect_eq(a.len, 1U);
    expect_eq(arr_pop(&a), 10);
    expect(arr_empty(&a));
    expect_null(arr_last(&a));
    expect_eq(arr_end(&a), a.v);

    arr_free(&a);
}

static void t_arr_clear_free(void)
{
    arr(struct arr_test_pair) a = {0};

    arr_clear(&a);
    expect(arr_empty(&a));
    expect_null(a.v);

    arr_free(&a);
    arr_free(&a);
    expect_null(a.v);
    expect_eq(a.len, 0U);
    expect_eq(a.cap, 0U);

    arr_reserve(&a, 48);
    arr_push(&a, { .a = 1, .b = 10 });
    arr_push(&a, { .a = 2, .b = 20 });

    // arr_clear keeps cap and does not wipe pooled bytes.
    arr_clear(&a);
    expect(arr_empty(&a));
    expect_eq(a.cap, 48U);
    expect_eq(a.v[0].a, 1U);
    expect_eq(a.v[0].b, 10ULL);

    arr_free(&a);
    expect_null(a.v);
    expect_eq(a.len, 0U);
    expect_eq(a.cap, 0U);
}

static void t_arr_typedef_cleanup(void)
{
    arr_test_pairs manual = {0};
    arr_test_push_pair(&manual, 7, 70);
    expect_eq(manual.len, 1U);
    arr_cleanup(&manual);
    expect_null(manual.v);
    expect_eq(manual.len, 0U);
    expect_eq(manual.cap, 0U);

    const arr_test_pairs empty_const = {0};
    expect(arr_empty(&empty_const));
    expect_null(arr_last(&empty_const));
    expect_null(arr_end(&empty_const));
    expect_eq(arr_test_sum_a(&empty_const), 0U);

    {
        locus_cleanup(arr_cleanup) arr_test_pairs scoped = {0};
        for (uint32_t i = 1; i <= 12; ++i)
            arr_test_push_pair(&scoped, i, i * 2);

        expect_eq(scoped.len, 12U);
        expect_eq(arr_test_sum_a(&scoped), 78U);
    }
}

static void t_arr_raw_reserve(void)
{
    // arr_raw_reserve with non-default floor.
    void *buf = nullptr;
    size_t cap = 0;
    buf = arr_raw_reserve(buf, &cap, 32, 1, 4);
    require_not_null(buf);
    expect_eq(cap, 4U);
    arr_test_check_zero_bytes(test_loc_here(), buf, 4 * 32);

    // No-op when need <= cap.
    expect_eq(arr_raw_reserve(buf, &cap, 32, 4, 4), buf);
    expect_eq(cap, 4U);

    // Growth beyond 2x uses need directly.
    buf = arr_raw_reserve(buf, &cap, 32, 20, 16);
    require_not_null(buf);
    expect_eq(cap, 20U);
    arr_test_check_zero_bytes(test_loc_here(), buf, 20 * 32);
    mem_free(buf);
}

static void t_arr_raw_grow(void)
{
    // arr_raw_grow with runtime stride (64 bytes) and custom floor (4).
    void *buf = nullptr;
    size_t cap = 0;
    size_t len = 0;
    buf = arr_raw_grow(buf, len, &cap, 64, 3, 4);
    require_not_null(buf);
    expect_eq(cap, 4U);
    arr_test_check_zero_bytes(test_loc_here(), buf, 4 * 64);

    memset(buf, 0xA5, 4 * 64);
    len = 4;
    buf = arr_raw_grow(buf, len, &cap, 64, 2, 4);
    require_not_null(buf);
    expect_eq(cap, 8U);
    arr_test_check_zero_bytes(test_loc_here(), (uint8_t *) buf + 4 * 64, 4 * 64);
    mem_free(buf);
}

static void t_arr_raw_aliases(void)
{
    // arr_raw_aliases boundary checks (enclosing buffer keeps all offsets in-bounds).
    uint8_t backing[10 * 64] = {0};
    const uint8_t *base = backing + 64;
    expect(!arr_raw_aliases(nullptr, 8, 64, base));
    expect(!arr_raw_aliases(base, 0, 64, base));
    expect(!arr_raw_aliases(base, 8, 0, base));
    expect(!arr_raw_aliases(base, 8, 64, nullptr));
    expect(!arr_raw_aliases(base, 8, 64, base - 1));
    expect(arr_raw_aliases(base, 8, 64, base));
    expect(arr_raw_aliases(base, 8, 64, base + 1));
    expect(arr_raw_aliases(base, 8, 64, base + 63));
    expect(arr_raw_aliases(base, 8, 64, base + 64));
    expect(arr_raw_aliases(base, 8, 64, base + 8 * 64 - 1));
    expect(!arr_raw_aliases(base, 8, 64, base + 8 * 64));
    expect(!arr_raw_aliases(base, 8, 64, base + 8 * 64 + 64));
}

static void t_arr_single_eval(void)
{
    arr(int) pool[2] = {0};
    int a_calls = 0;
    int arg_calls = 0;
    const int extra[] = { 7, 8 };

    expect(arr_empty((a_calls++, &pool[0])));
    expect_eq(a_calls, 1);

    arr_reserve((a_calls++, &pool[0]), (size_t) (arg_calls++, 2));
    expect_eq(a_calls, 2);
    expect_eq(arg_calls, 1);

    arr_grow((a_calls++, &pool[0]), (size_t) (arg_calls++, 2));
    expect_eq(a_calls, 3);
    expect_eq(arg_calls, 2);

    *arr_add((a_calls++, &pool[0])) = 1;
    expect_eq(a_calls, 4);

    arr_push((a_calls++, &pool[0]), (arg_calls++, 2));
    expect_eq(a_calls, 5);
    expect_eq(arg_calls, 3);

    arr_append((a_calls++, &pool[0]), extra, (size_t) (arg_calls++, 2));
    expect_eq(a_calls, 6);
    expect_eq(arg_calls, 4);

    int *last = arr_last((a_calls++, &pool[0]));
    require_not_null(last);
    expect_eq(*last, 8);
    expect_eq(a_calls, 7);

    expect_eq(*arr_at((a_calls++, &pool[0]), (size_t) (arg_calls++, 1)), 2);
    expect_eq(a_calls, 8);
    expect_eq(arg_calls, 5);

    expect_eq(arr_end((a_calls++, &pool[0])), pool[0].v + 4);
    expect_eq(a_calls, 9);

    expect_eq(arr_pop((a_calls++, &pool[0])), 8);
    expect_eq(a_calls, 10);

    arr_trunc((a_calls++, &pool[0]), (size_t) (arg_calls++, 1));
    expect_eq(a_calls, 11);
    expect_eq(arg_calls, 6);
    expect_eq(pool[0].len, 1U);

    arr_clear((a_calls++, &pool[0]));
    expect_eq(a_calls, 12);
    expect_eq(pool[0].len, 0U);

    arr_free((a_calls++, &pool[0]));
    expect_eq(a_calls, 13);
    expect_null(pool[0].v);

    arr_insert((a_calls++, &pool[0]), (size_t) (arg_calls++, 0), (arg_calls++, 42));
    expect_eq(a_calls, 14);
    expect_eq(arg_calls, 8);
    expect_eq(pool[0].v[0], 42);

    arr_push(&pool[0], 99);
    arr_move((a_calls++, &pool[0]), (size_t) (arg_calls++, 0), (size_t) (arg_calls++, 1));
    expect_eq(a_calls, 15);
    expect_eq(arg_calls, 10);
    expect_eq(pool[0].v[0], 99);
    expect_eq(pool[0].v[1], 42);
    arr_free(&pool[0]);
}


static int arr_test_cmp_u32(const void *pa, const void *pb)
{
    uint32_t a = *(const uint32_t *) pa;
    uint32_t b = *(const uint32_t *) pb;
    return (a > b) - (a < b);
}

static int arr_test_cmp_u32_dir(const void *pa, const void *pb, void *ctx)
{
    int dir = *(const int *) ctx;
    return dir * arr_test_cmp_u32(pa, pb);
}

static int arr_test_cmp_pair(const void *pa, const void *pb)
{
    const struct arr_test_pair *a = pa;
    const struct arr_test_pair *b = pb;
    if (a->a != b->a) return (a->a > b->a) - (a->a < b->a);
    return (a->b > b->b) - (a->b < b->b);
}

static void t_arr_sort_and_unique(void)
{
    // Empty and 1-element arrays stay untouched without null-pointer qsort UB.
    {
        locus_cleanup(arr_cleanup) arr(uint32_t) a = {0};
        int desc = -1;
        arr_sort(&a, arr_test_cmp_u32);
        arr_sort_r(&a, arr_test_cmp_u32_dir, &desc);
        arr_unique(&a, arr_test_cmp_u32);
        expect_eq(a.len, 0U);

        arr_push(&a, 42U);
        arr_sort(&a, arr_test_cmp_u32);
        arr_unique(&a, arr_test_cmp_u32);
        expect_eq(a.len, 1U);
        expect_eq(a.v[0], 42U);
    }

    // Scalar sort, reverse context sort_r, and unique compaction.
    {
        locus_cleanup(arr_cleanup) arr(uint32_t) a = {0};
        const uint32_t vals[] = { 5, 1, 3, 1, 5, 5, 2, 3 };
        arr_append(&a, vals, array_len(vals));

        int desc = -1;
        arr_sort_r(&a, arr_test_cmp_u32_dir, &desc);
        expect_eq(a.v[0], 5U);
        expect_eq(a.v[a.len - 1], 1U);

        arr_sort(&a, arr_test_cmp_u32);
        arr_unique(&a, arr_test_cmp_u32);
        const uint32_t exp[] = { 1, 2, 3, 5 };
        require(expect_eq(a.len, array_len(exp)));
        for (size_t i = 0; i < array_len(exp); ++i)
            expect_eq(a.v[i], exp[i]);

        // All-equal array collapses to length 1.
        arr_clear(&a);
        for (size_t i = 0; i < 6; ++i) arr_push(&a, 7U);
        arr_unique(&a, arr_test_cmp_u32);
        expect_eq(a.len, 1U);
        expect_eq(a.v[0], 7U);
    }

    // Struct sort + unique preserves first occurrence of each distinct element.
    {
        locus_cleanup(arr_cleanup) arr_test_pairs p = {0};
        arr_test_push_pair(&p, 2, 20);
        arr_test_push_pair(&p, 1, 10);
        arr_test_push_pair(&p, 2, 20);
        arr_test_push_pair(&p, 1, 30);
        arr_test_push_pair(&p, 1, 10);

        arr_sort(&p, arr_test_cmp_pair);
        arr_unique(&p, arr_test_cmp_pair);
        require(expect_eq(p.len, 3U));
        expect_eq(p.v[0].a, 1U); expect_eq(p.v[0].b, 10U);
        expect_eq(p.v[1].a, 1U); expect_eq(p.v[1].b, 30U);
        expect_eq(p.v[2].a, 2U); expect_eq(p.v[2].b, 20U);
    }
}

static void t_arr_reverse(void)
{
    // Empty and 1-element arrays/slices stay untouched without null-pointer UB.
    {
        locus_cleanup(arr_cleanup) arr(uint32_t) a = {0};
        arr_reverse(&a);
        arr_reverse_slice(&a, 0, 0);
        expect_null(a.v);
        expect_eq(a.len, 0U);

        arr_push(&a, 42U);
        arr_reverse(&a);
        arr_reverse_slice(&a, 0, 1);
        arr_reverse_slice(&a, 1, 0);
        expect_eq(a.len, 1U);
        expect_eq(a.v[0], 42U);
    }

    // Whole-array reverse for even and odd lengths.
    {
        locus_cleanup(arr_cleanup) arr(uint32_t) a = {0};
        const uint32_t even[] = { 1, 2, 3, 4 };
        arr_append(&a, even, array_len(even));
        arr_reverse(&a);
        const uint32_t exp_even[] = { 4, 3, 2, 1 };
        for (size_t i = 0; i < array_len(exp_even); ++i)
            expect_eq(a.v[i], exp_even[i]);

        arr_push(&a, 0U);
        arr_reverse(&a);
        const uint32_t exp_odd[] = { 0, 1, 2, 3, 4 };
        for (size_t i = 0; i < array_len(exp_odd); ++i)
            expect_eq(a.v[i], exp_odd[i]);
    }

    // Slice reverse preserves neighbors across prefix, middle, suffix, and empty slices.
    {
        locus_cleanup(arr_cleanup) arr(uint32_t) a = {0};
        const uint32_t init[] = { 10, 20, 30, 40, 50, 60 };
        arr_append(&a, init, array_len(init));

        arr_reverse_slice(&a, 1, 4);
        const uint32_t exp_mid[] = { 10, 50, 40, 30, 20, 60 };
        for (size_t i = 0; i < array_len(exp_mid); ++i)
            expect_eq(a.v[i], exp_mid[i]);

        arr_reverse_slice(&a, 0, 2);
        arr_reverse_slice(&a, 4, 2);
        arr_reverse_slice(&a, 3, 1);
        arr_reverse_slice(&a, 6, 0);
        const uint32_t exp_edges[] = { 50, 10, 40, 30, 60, 20 };
        for (size_t i = 0; i < array_len(exp_edges); ++i)
            expect_eq(a.v[i], exp_edges[i]);
    }

    // Large struct (> 256-byte chunk buffer) exercises multi-chunk swap.
    {
        struct big_elem { uint32_t tag; uint8_t pad[300]; uint32_t tail; };
        locus_cleanup(arr_cleanup) arr(struct big_elem) b = {0};
        for (uint32_t i = 0; i < 5; ++i) {
            struct big_elem e = { .tag = i + 1, .tail = (i + 1) * 100 };
            memset(e.pad, (int) (0xA0 + i), sizeof(e.pad));
            arr_push(&b, e);
        }

        arr_reverse(&b);
        for (uint32_t i = 0; i < 5; ++i) {
            uint32_t orig = 4 - i;
            expect_eq(b.v[i].tag, orig + 1);
            expect_eq(b.v[i].tail, (orig + 1) * 100);
            expect_eq(b.v[i].pad[0], (uint8_t) (0xA0 + orig));
            expect_eq(b.v[i].pad[sizeof(b.v[i].pad) - 1], (uint8_t) (0xA0 + orig));
        }
    }
}

static void t_arr_resize(void)
{
    locus_cleanup(arr_cleanup) arr(uint32_t) a = {0};

    // Resizing empty array to 0 performs no allocation.
    arr_resize(&a, 0);
    expect_null(a.v);
    expect_eq(a.len, 0U);
    expect_eq(a.cap, 0U);

    // Growing zero-initializes all new elements.
    arr_resize(&a, 5);
    require_not_null(a.v);
    expect_eq(a.len, 5U);
    expect_eq(a.cap, 5U);
    for (size_t i = 0; i < 5; ++i) expect_eq(a.v[i], 0U);

    for (uint32_t i = 0; i < 5; ++i) a.v[i] = i + 10;

    // Shrinking preserves surviving prefix and capacity.
    arr_resize(&a, 2);
    expect_eq(a.len, 2U);
    expect_eq(a.cap, 5U);
    expect_eq(a.v[0], 10U);
    expect_eq(a.v[1], 11U);

    // Growing back within existing capacity zeroes stale tail slots.
    arr_resize(&a, 5);
    expect_eq(a.len, 5U);
    expect_eq(a.cap, 5U);
    expect_eq(a.v[0], 10U);
    expect_eq(a.v[1], 11U);
    expect_eq(a.v[2], 0U);
    expect_eq(a.v[3], 0U);
    expect_eq(a.v[4], 0U);

    // Growing past capacity preserves prefix and zeroes new tail.
    arr_resize(&a, 12);
    expect_eq(a.len, 12U);
    expect_ge(a.cap, 12U);
    expect_eq(a.v[0], 10U);
    expect_eq(a.v[1], 11U);
    for (size_t i = 2; i < 12; ++i) expect_eq(a.v[i], 0U);
}

static void t_arr_erase(void)
{
    // Empty zero-length erase does not allocate or fault.
    {
        locus_cleanup(arr_cleanup) arr(uint32_t) a = {0};
        arr_erase_slice(&a, 0, 0);
        expect_null(a.v);
        expect_eq(a.len, 0U);
    }

    // Single-element erase and slice erases at start, middle, end, and full.
    {
        locus_cleanup(arr_cleanup) arr(uint32_t) a = {0};
        const uint32_t init[] = { 10, 20, 30, 40, 50, 60, 70 };
        arr_append(&a, init, array_len(init));

        arr_erase(&a, 0);
        arr_erase(&a, a.len - 1);
        arr_erase_slice(&a, 1, 2);
        arr_erase_slice(&a, 1, 0);
        arr_erase_slice(&a, a.len, 0);

        const uint32_t exp[] = { 20, 50, 60 };
        require(expect_eq(a.len, array_len(exp)));
        for (size_t i = 0; i < array_len(exp); ++i)
            expect_eq(a.v[i], exp[i]);

        arr_erase_slice(&a, 0, a.len);
        expect_eq(a.len, 0U);
    }
}

static void t_arr_copy(void)
{
    locus_cleanup(arr_cleanup) arr(uint32_t) src = {0};
    locus_cleanup(arr_cleanup) arr(uint32_t) dst = {0};

    // Empty -> empty performs no allocation.
    arr_copy(&dst, &src);
    expect_null(dst.v);
    expect_eq(dst.len, 0U);

    // Populated -> empty copies all elements into independent storage.
    const uint32_t vals[] = { 1, 2, 3, 4 };
    arr_append(&src, vals, array_len(vals));
    arr_copy(&dst, &src);
    require(expect_eq(dst.len, array_len(vals)));
    expect_ne(dst.v, src.v);
    for (size_t i = 0; i < array_len(vals); ++i)
        expect_eq(dst.v[i], vals[i]);

    // Overwriting longer dst with shorter src replaces contents cleanly.
    arr_trunc(&src, 2);
    src.v[0] = 99;
    arr_copy(&dst, &src);
    require(expect_eq(dst.len, 2U));
    expect_eq(dst.v[0], 99U);
    expect_eq(dst.v[1], 2U);

    // Self-copy is a safe no-op.
    arr_copy(&dst, &dst);
    require(expect_eq(dst.len, 2U));
    expect_eq(dst.v[0], 99U);
    expect_eq(dst.v[1], 2U);

    // Copying from empty clears dst without freeing its buffer.
    arr_clear(&src);
    arr_copy(&dst, &src);
    expect_eq(dst.len, 0U);
    expect_not_null(dst.v);
}

static void t_arr_insert(void)
{
    locus_cleanup(arr_cleanup) arr(uint32_t) a = {0};

    // Insert at 0 into empty array returns element pointer.
    uint32_t *p0 = arr_insert(&a, 0, 20U);
    require_not_null(p0);
    expect_eq(p0, &a.v[0]);
    expect_eq(*p0, 20U);
    expect_eq(a.len, 1U);

    // Insert at front, middle, and end.
    arr_insert(&a, 0, 10U);
    arr_insert(&a, 2, 40U);
    arr_insert(&a, 2, 30U);
    const uint32_t exp1[] = { 10, 20, 30, 40 };
    require(expect_eq(a.len, array_len(exp1)));
    for (size_t i = 0; i < array_len(exp1); ++i)
        expect_eq(a.v[i], exp1[i]);

    // Self-insert across reallocation boundary (cap 8 -> 16).
    while (a.len < a.cap) arr_push(&a, 50U + (uint32_t) a.len);
    size_t old_cap = a.cap;
    uint32_t want = a.v[1];
    uint32_t *p_self = arr_insert(&a, 0, *arr_at(&a, 1));
    require_not_null(p_self);
    expect_gt(a.cap, old_cap);
    expect_eq(p_self, &a.v[0]);
    expect_eq(*p_self, want);
    expect_eq(a.v[1], 10U);
}

static void t_arr_move(void)
{
    locus_cleanup(arr_cleanup) arr(uint32_t) a = {0};
    arr_push(&a, 10U);
    arr_move(&a, 0, 0);
    expect_eq(a.v[0], 10U);

    const uint32_t init[] = { 20, 30, 40, 50 };
    arr_append(&a, init, array_len(init));

    // Same-index move is a no-op.
    arr_move(&a, 2, 2);
    expect_eq(a.v[2], 30U);

    // Move forward: 1 -> 3: {10, 20, 30, 40, 50} -> {10, 30, 40, 20, 50}.
    arr_move(&a, 1, 3);
    const uint32_t exp_fwd[] = { 10, 30, 40, 20, 50 };
    for (size_t i = 0; i < array_len(exp_fwd); ++i)
        expect_eq(a.v[i], exp_fwd[i]);

    // Move backward: 4 -> 0: {10, 30, 40, 20, 50} -> {50, 10, 30, 40, 20}.
    arr_move(&a, 4, 0);
    const uint32_t exp_bwd[] = { 50, 10, 30, 40, 20 };
    for (size_t i = 0; i < array_len(exp_bwd); ++i)
        expect_eq(a.v[i], exp_bwd[i]);
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------


static const struct test_case arr_tests[] = {
    test_case(arr_empty),
    test_case(arr_reserve),
    test_case(arr_grow),
    test_case(arr_add),
    test_case(arr_push),
    test_case(arr_append),
    test_case(arr_at_last_end),
    test_case(arr_trunc),
    test_case(arr_pop),
    test_case(arr_clear_free),
    test_case(arr_typedef_cleanup),
    test_case(arr_raw_reserve),
    test_case(arr_raw_grow),
    test_case(arr_raw_aliases),
    test_case(arr_single_eval),
    test_case(arr_sort_and_unique),
    test_case(arr_reverse),
    test_case(arr_resize),
    test_case(arr_erase),
    test_case(arr_copy),
    test_case(arr_insert),
    test_case(arr_move),
};
