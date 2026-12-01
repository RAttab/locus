/* hset_test.c
   Rémi Attab (remi.attab@gmail.com), 29 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void hset_check_model(
        struct test_loc loc,
        const struct hset *hs,
        const uint64_t *keys,
        const bool *present,
        size_t n)
{
    test_scope_push(loc, "n=%zu", n);

    size_t exp_len = 0;
    for (size_t i = 0; i < n; ++i) {
        if (present[i]) {
            exp_len++;
            expect_f(hset_test(hs, keys[i]), "missing key=%lx idx=%zu", keys[i], i);
        }
        else {
            expect_f(!hset_test(hs, keys[i]), "unexpected key=%lx idx=%zu", keys[i], i);
        }
    }

    expect_eq(hs ? hs->len : 0ULL, exp_len);

    size_t iter_count = 0;
    for (hset_it it = hset_next(hs, nullptr); it; it = hset_next(hs, it)) {
        iter_count++;
        bool matched = false;
        for (size_t i = 0; i < n; ++i) {
            if (present[i] && keys[i] == *it) {
                matched = true;
                break;
            }
        }
        expect_f(matched, "iter unknown key=%lx", *it);
    }
    expect_eq(iter_count, exp_len);

    test_scope_pop();
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void hset_alloc_clear_free(void)
{
    struct hset *nil = nullptr;

    // put(nullptr, key) allocates initial window.
    struct hset *hs = hset_put(nullptr, 42);
    require_not_null(hs);
    expect_eq(hs->len, 1ULL);
    expect_eq(hs->cap, 8ULL);
    expect(hset_test(hs, 42));
    hset_free(hs);

    // alloc(0) and alloc(len).
    struct hset *z = hset_alloc(0);
    require_not_null(z);
    expect_eq(z->len, 0ULL);
    expect_eq(z->cap, 8ULL);
    expect(hset_eq(z, nil));
    expect(hset_eq(nil, z));
    hset_free(z);

    struct hset *r = hset_alloc(5);
    require_not_null(r);
    expect_eq(r->len, 0ULL);
    expect_eq(r->cap, 16ULL);
    r = hset_put(r, 7);
    r = hset_put(r, 9);
    expect_eq(r->len, 2ULL);

    hset_clear(r);
    expect_eq(r->len, 0ULL);
    expect_eq(r->cap, 16ULL);
    expect(!hset_test(r, 7));
    expect(!hset_test(r, 9));
    expect_null(hset_next(r, nullptr));
    expect(hset_eq(r, nil));

    r = hset_put(r, 11);
    expect_eq(r->len, 1ULL);
    expect(hset_test(r, 11));
    hset_free(r);
    hset_free(nullptr);
}

static void hset_from_and_nil(void)
{
    struct hset *nil = nullptr;
    expect(!hset_test(nil, 1));
    expect(!hset_del(nil, 1));
    expect_null(hset_next(nil, nullptr));
    expect_null(hset_clone(nil));
    hset_clear(nil);
    hset_free(nullptr);

    char buf[32] = {0};
    expect_eq(hset_str(nil, buf, sizeof(buf)), 3ULL);
    expect_str_eq(buf, "{ }");

    struct hset *lit = hset_from(10, 20, 30);
    require_not_null(lit);
    expect_eq(lit->len, 3ULL);
    expect(hset_test(lit, 10));
    expect(hset_test(lit, 20));
    expect(hset_test(lit, 30));
    expect(!hset_test(lit, 40));
    hset_free(lit);
}

static void hset_hole_reuse_and_no_duplicate(void)
{
    uint64_t keys[4] = {0};
    utils_find_colliding_keys(keys, 4, 63, 0, 1);

    struct hset *hs = nullptr;
    hs = hset_put(hs, keys[0]);
    hs = hset_put(hs, keys[1]);
    hs = hset_put(hs, keys[2]);
    require_not_null(hs);
    expect_eq(hs->len, 3ULL);
    expect_eq(hs->cap, 8ULL);

    // Delete first slot to create a hole ahead of keys[1] and keys[2].
    expect(hset_del(hs, keys[0]));
    expect(!hset_del(hs, keys[0]));
    expect_eq(hs->len, 2ULL);
    expect(hset_test(hs, keys[1]));
    expect(hset_test(hs, keys[2]));

    // Re-putting keys[2] must recognize existing key behind the hole.
    hs = hset_put(hs, keys[2]);
    expect_eq(hs->len, 2ULL);

    // Deleting keys[2] once must completely remove it.
    expect(hset_del(hs, keys[2]));
    expect(!hset_test(hs, keys[2]));
    expect_eq(hs->len, 1ULL);

    // Reusing the hole with a fresh key succeeds.
    hs = hset_put(hs, keys[3]);
    expect_eq(hs->len, 2ULL);

    const uint64_t exp_keys[] = { keys[1], keys[3] };
    const bool present[] = { true, true };
    hset_check_model(test_loc_here(), hs, exp_keys, present, 2);

    hset_free(hs);
}

static void hset_window_saturation_cascade(void)
{
    uint64_t keys[9] = {0};
    utils_find_colliding_keys(keys, 8, 127, 0, 1);
    utils_find_colliding_keys(&keys[8], 1, 127, 64, 1);

    struct hset *hs = nullptr;
    bool present[9] = {0};

    for (size_t i = 0; i < 8; ++i) {
        hs = hset_put(hs, keys[i]);
        present[i] = true;
    }
    require_not_null(hs);
    expect_eq(hs->len, 8ULL);
    expect_eq(hs->cap, 8ULL);

    // 9th key shares (hash & 63) == 0, cascading 8 -> 16 -> 32 -> 64 -> 128.
    hs = hset_put(hs, keys[8]);
    present[8] = true;
    expect_eq(hs->len, 9ULL);
    expect_eq(hs->cap, 128ULL);

    hset_check_model(test_loc_here(), hs, keys, present, 9);
    hset_free(hs);
}

static void hset_sparse_clone(void)
{
    // Case 1: Large growth followed by heavy deletions so src->cap >> src->len.
    struct hset *src = nullptr;
    constexpr size_t total = 200;
    for (size_t i = 1; i <= total; ++i)
        src = hset_put(src, i * 13ULL);
    require_not_null(src);
    expect_ge(src->cap, 256ULL);
    expect_eq(src->len, total);

    for (size_t i = 4; i <= total; ++i)
        expect_f(hset_del(src, i * 13ULL), "del i=%zu", i);
    expect_eq(src->len, 3ULL);
    expect_ge(src->cap, 256ULL);

    struct hset *clone = hset_clone(src);
    require_not_null(clone);
    expect_ne(clone, src);
    expect_eq(clone->cap, src->cap);
    expect_eq(clone->len, src->len);
    expect(hset_eq(src, clone));
    expect(hset_eq(clone, src));

    expect(hset_test(clone, 13ULL));
    expect(hset_test(clone, 26ULL));
    expect(hset_test(clone, 39ULL));

    // Mutating clone leaves src untouched.
    expect(hset_del(clone, 26ULL));
    clone = hset_put(clone, 999999ULL);
    expect(hset_test(src, 26ULL));
    expect(!hset_test(src, 999999ULL));
    expect(!hset_eq(src, clone));

    hset_free(clone);
    hset_free(src);

    // Case 2: Cascaded sparse collision set (cap == 128, len == 2).
    uint64_t coll[9] = {0};
    utils_find_colliding_keys(coll, 8, 127, 0, 1);
    utils_find_colliding_keys(&coll[8], 1, 127, 64, 1);

    struct hset *casc = nullptr;
    for (size_t i = 0; i < 9; ++i)
        casc = hset_put(casc, coll[i]);
    for (size_t i = 0; i < 7; ++i)
        expect(hset_del(casc, coll[i]));
    expect_eq(casc->len, 2ULL);
    expect_eq(casc->cap, 128ULL);

    struct hset *casc_clone = hset_clone(casc);
    require_not_null(casc_clone);
    expect_eq(casc_clone->cap, casc->cap);
    expect_eq(casc_clone->len, casc->len);
    expect(hset_eq(casc, casc_clone));
    expect(hset_test(casc_clone, coll[7]));
    expect(hset_test(casc_clone, coll[8]));

    hset_free(casc_clone);
    hset_free(casc);
}

static void hset_eq_test(void)
{
    struct hset *nil = nullptr;
    struct hset *empty = hset_alloc(8);
    struct hset *a = hset_from(1, 2, 3, 4);
    struct hset *b = hset_from(3, 4, 5, 6);

    expect(hset_eq(nil, nil));
    expect(hset_eq(nil, empty));
    expect(hset_eq(empty, nil));
    expect(!hset_eq(a, nil));
    expect(!hset_eq(nil, a));
    expect(!hset_eq(a, b));

    struct hset *a_big = hset_alloc(64);
    for (uint64_t k = 4; k >= 1; --k)
        a_big = hset_put(a_big, k);
    expect_gt(a_big->cap, a->cap);
    expect(hset_eq(a, a_big));
    expect(hset_eq(a_big, a));

    hset_free(a_big);
    hset_free(b);
    hset_free(a);
    hset_free(empty);
}

static void hset_union_test(void)
{
    struct hset *nil = nullptr;
    struct hset *a = hset_from(1, 2, 3, 4);
    struct hset *b = hset_from(3, 4, 5, 6);

    expect_null(hset_union(nil, nil));

    struct hset *u_nl = hset_union(nil, a);
    expect(hset_eq(u_nl, a));
    struct hset *u_rn = hset_union(a, nil);
    expect(hset_eq(u_rn, a));

    struct hset *u_ab = hset_union(a, b);
    struct hset *exp_u = hset_from(1, 2, 3, 4, 5, 6);
    expect(hset_eq(u_ab, exp_u));

    hset_free(exp_u);
    hset_free(u_ab);
    hset_free(u_rn);
    hset_free(u_nl);
    hset_free(b);
    hset_free(a);
}

static void hset_intersect_test(void)
{
    struct hset *nil = nullptr;
    struct hset *a = hset_from(1, 2, 3, 4);
    struct hset *b = hset_from(3, 4, 5, 6);
    struct hset *c = hset_from(7, 8);

    expect_null(hset_intersect(nil, a));
    expect_null(hset_intersect(a, nil));
    expect_null(hset_intersect(a, c));

    struct hset *i_ab = hset_intersect(a, b);
    struct hset *exp_i = hset_from(3, 4);
    expect(hset_eq(i_ab, exp_i));

    hset_free(exp_i);
    hset_free(i_ab);
    hset_free(c);
    hset_free(b);
    hset_free(a);
}

static void hset_diff_test(void)
{
    struct hset *nil = nullptr;
    struct hset *empty = hset_alloc(8);
    struct hset *a = hset_from(1, 2, 3, 4);
    struct hset *b = hset_from(3, 4, 5, 6);

    expect_null(hset_diff(nil, a));
    struct hset *d_self = hset_diff(a, a);
    expect_null(d_self);
    expect(hset_eq(d_self, empty));

    struct hset *d_an = hset_diff(a, nil);
    expect(hset_eq(d_an, a));

    struct hset *d_ab = hset_diff(a, b);
    struct hset *exp_d_ab = hset_from(1, 2);
    expect(hset_eq(d_ab, exp_d_ab));

    struct hset *d_ba = hset_diff(b, a);
    struct hset *exp_d_ba = hset_from(5, 6);
    expect(hset_eq(d_ba, exp_d_ba));

    hset_free(exp_d_ba);
    hset_free(d_ba);
    hset_free(exp_d_ab);
    hset_free(d_ab);
    hset_free(d_an);
    hset_free(b);
    hset_free(a);
    hset_free(empty);
}

static void hset_algebra_identity(void)
{
    struct hset *a = hset_from(1, 2, 3, 4);
    struct hset *b = hset_from(3, 4, 5, 6);
    struct hset *d_ab = hset_diff(a, b);
    struct hset *i_ab = hset_intersect(a, b);
    struct hset *reconstructed = hset_union(d_ab, i_ab);
    expect(hset_eq(reconstructed, a));

    hset_free(reconstructed);
    hset_free(i_ab);
    hset_free(d_ab);
    hset_free(b);
    hset_free(a);

    // Deterministic RNG churn algebra check.
    struct rng rng = make_rng(0);
    struct hset *ra = nullptr;
    struct hset *rb = nullptr;
    for (size_t i = 0; i < 120; ++i) {
        ra = hset_put(ra, (rng_step(&rng) % 100) + 1);
        rb = hset_put(rb, (rng_step(&rng) % 100) + 1);
    }
    struct hset *r_u = hset_union(ra, rb);
    struct hset *r_i = hset_intersect(ra, rb);
    struct hset *r_da = hset_diff(ra, rb);
    struct hset *r_db = hset_diff(rb, ra);
    struct hset *r_re_a = hset_union(r_da, r_i);
    struct hset *r_re_b = hset_union(r_db, r_i);
    struct hset *r_re_u = hset_union(r_re_a, r_re_b);
    expect(hset_eq(r_re_a, ra));
    expect(hset_eq(r_re_b, rb));
    expect(hset_eq(r_re_u, r_u));
    expect_eq(r_da ? r_da->len : 0ULL, ra->len - (r_i ? r_i->len : 0ULL));

    hset_free(r_re_u);
    hset_free(r_re_b);
    hset_free(r_re_a);
    hset_free(r_db);
    hset_free(r_da);
    hset_free(r_i);
    hset_free(r_u);
    hset_free(rb);
    hset_free(ra);
}

static void hset_str_fmt(void)
{
    struct hset *hs = hset_from(0x1a);
    require_not_null(hs);

    char buf[32] = {0};
    size_t n = hset_str(hs, buf, sizeof(buf));
    expect_eq(n, 6ULL);
    expect_str_eq(buf, "{ 1a }");

    // Truncation-safe small buffer and zero-length measurement.
    char tiny[4] = {0};
    size_t m = hset_str(hs, tiny, sizeof(tiny));
    expect_eq(m, 6ULL);
    expect_str_eq(tiny, "{ 1");

    expect_eq(hset_str(hs, nullptr, 0), 6ULL);

    hset_free(hs);
}

static void hset_fuzz_fill_keys(struct test_fuzz *fz, uint64_t keys[64])
{
    uint64_t match = test_fuzz_range(fz, 0, 63);
    uint64_t seed = test_fuzz_range(fz, 1, 4096);
    utils_find_colliding_keys(keys, 24, 63, match, seed);

    for (size_t i = 24; i < 64; ++i) {
        uint64_t k = test_fuzz_bool(fz) ? test_fuzz_edge_u64(fz) : test_fuzz_u64(fz);
        for (;;) {
            if (!k) k = 1;
            bool dup = false;
            for (size_t j = 0; j < i; ++j) {
                if (keys[j] == k) { dup = true; break; }
            }
            if (!dup) break;
            k++;
        }
        keys[i] = k;
    }
}

static void hset_fuzz_check_str(struct test_loc loc, const struct hset *hs)
{
    test_scope_push(loc, "len=%zu", hs ? hs->len : (size_t) 0);

    char full[1280] = {0};
    size_t full_len = hset_str(hs, full, sizeof(full));
    expect_lt(full_len, sizeof(full));
    expect_eq(strlen(full), full_len);
    expect_ge(full_len, 3ULL);
    expect_eq(full[0], '{');
    expect_eq(full[full_len - 1], '}');
    expect_eq(hset_str(hs, nullptr, 0), full_len);

    char tiny[12] = {0};
    size_t tiny_len = hset_str(hs, tiny, sizeof(tiny));
    expect_eq(tiny_len, full_len);
    size_t copied = locus_min(full_len, sizeof(tiny) - 1);
    expect_eq(strnlen(tiny, sizeof(tiny)), copied);
    expect_mem_eq(tiny, full, copied);

    test_scope_pop();
}

static void hset_fuzz(void)
{
    static constexpr uint32_t op_weights[] = { 35, 25, 20, 10, 10 };

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(128);
    while (test_fuzz_next(&fz)) {
        uint64_t keys[64] = {0};
        hset_fuzz_fill_keys(&fz, keys);

        struct hset *a = nullptr;
        struct hset *b = nullptr;
        bool present_a[64] = {0};
        bool present_b[64] = {0};
        size_t len_a = 0;
        size_t len_b = 0;

        size_t n_ops = (size_t) test_fuzz_range(&fz, 16, 96);
        for (size_t step = 0; step < n_ops && !test_failed() && !test_fuzz_eof(&fz); ++step) {
            test_scope("step=%zu", step) {
                bool use_b = test_fuzz_bool(&fz);
                struct hset **set = use_b ? &b : &a;
                bool *present = use_b ? present_b : present_a;
                size_t *len = use_b ? &len_b : &len_a;

                size_t op = test_fuzz_pick(&fz, op_weights, array_len(op_weights));
                switch (op)
                {
                case 0: // put
                {
                    size_t idx = test_fuzz_index(&fz, array_len(keys));
                    *set = hset_put(*set, keys[idx]);
                    if (!present[idx]) {
                        present[idx] = true;
                        (*len)++;
                    }
                    expect(hset_test(*set, keys[idx]));
                    break;
                }
                case 1: // del
                {
                    size_t idx = test_fuzz_index(&fz, array_len(keys));
                    bool got = hset_del(*set, keys[idx]);
                    expect_eq(got, present[idx]);
                    if (present[idx]) {
                        present[idx] = false;
                        (*len)--;
                    }
                    expect(!hset_test(*set, keys[idx]));
                    break;
                }
                case 2: // test
                {
                    size_t idx = test_fuzz_index(&fz, array_len(keys));
                    expect_eq(hset_test(*set, keys[idx]), present[idx]);
                    break;
                }
                case 3: // clear
                {
                    hset_clear(*set);
                    memset(present, 0, sizeof(present_a));
                    *len = 0;
                    expect_null(hset_next(*set, nullptr));
                    break;
                }
                default: // clone
                {
                    struct hset *cloned = hset_clone(*set);
                    expect(hset_eq(cloned, *set));
                    expect(hset_eq(*set, cloned));
                    hset_free(*set);
                    *set = cloned;
                    break;
                }
                }
                expect_eq(*set ? (*set)->len : 0ULL, *len);
            }
        }

        hset_check_model(test_loc_here(), a, keys, present_a, array_len(keys));
        hset_check_model(test_loc_here(), b, keys, present_b, array_len(keys));

        bool model_eq = memcmp(present_a, present_b, sizeof(present_a)) == 0;
        expect_eq(hset_eq(a, b), model_eq);
        expect_eq(hset_eq(b, a), model_eq);

        bool model_u[64] = {0};
        bool model_i[64] = {0};
        bool model_da[64] = {0};
        bool model_db[64] = {0};
        for (size_t i = 0; i < array_len(keys); ++i) {
            model_u[i] = present_a[i] || present_b[i];
            model_i[i] = present_a[i] && present_b[i];
            model_da[i] = present_a[i] && !present_b[i];
            model_db[i] = present_b[i] && !present_a[i];
        }

        struct hset *u_ab = hset_union(a, b);
        struct hset *i_ab = hset_intersect(a, b);
        struct hset *d_ab = hset_diff(a, b);
        struct hset *d_ba = hset_diff(b, a);
        hset_check_model(test_loc_here(), u_ab, keys, model_u, array_len(keys));
        hset_check_model(test_loc_here(), i_ab, keys, model_i, array_len(keys));
        hset_check_model(test_loc_here(), d_ab, keys, model_da, array_len(keys));
        hset_check_model(test_loc_here(), d_ba, keys, model_db, array_len(keys));

        struct hset *re_a = hset_union(d_ab, i_ab);
        expect(hset_eq(re_a, a));
        expect(hset_eq(a, re_a));

        hset_fuzz_check_str(test_loc_here(), a);
        hset_fuzz_check_str(test_loc_here(), b);

        hset_free(re_a);
        hset_free(d_ba);
        hset_free(d_ab);
        hset_free(i_ab);
        hset_free(u_ab);
        hset_free(b);
        hset_free(a);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

#define hset_named_case(_name, _fn) { .name = #_name, .fn = (_fn) }

static const struct test_case hset_tests[] = {
    test_case(hset_alloc_clear_free),
    test_case(hset_from_and_nil),
    test_case(hset_hole_reuse_and_no_duplicate),
    test_case(hset_window_saturation_cascade),
    test_case(hset_sparse_clone),
    hset_named_case(hset_eq, hset_eq_test),
    hset_named_case(hset_union, hset_union_test),
    hset_named_case(hset_intersect, hset_intersect_test),
    hset_named_case(hset_diff, hset_diff_test),
    test_case(hset_algebra_identity),
    test_case(hset_str_fmt),
    test_fuzz_case(hset_fuzz),
};

#undef hset_named_case
