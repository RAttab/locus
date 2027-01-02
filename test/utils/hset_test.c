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

static void t_hset_alloc_clear_free(void)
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

static void t_hset_from_and_nil(void)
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

static void t_hset_hole_reuse_and_no_duplicate(void)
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

static void t_hset_window_saturation_cascade(void)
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

static void t_hset_sparse_clone(void)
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
    for (size_t i = 0; i < array_len(coll); ++i)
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

static void t_hset_eq(void)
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

static void t_hset_union(void)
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

static void t_hset_intersect(void)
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

static void t_hset_diff(void)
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

static void t_hset_algebra_identity(void)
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

static void t_hset_str_fmt(void)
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

constexpr size_t hset_fuzz_keys_cap = 192;

struct hset_fuzz_state
{
    uint64_t keys[hset_fuzz_keys_cap];
    struct hset *sets[2];
    bool present[2][hset_fuzz_keys_cap];
    size_t lens[2];
    size_t step;
    bool need_check;
};

static bool hset_fuzz_has_key(const uint64_t *keys, size_t n, uint64_t k)
{
    for (size_t i = 0; i < n; ++i)
        if (keys[i] == k) return true;
    return false;
}

static void hset_fuzz_init_keys(
        struct test_fuzz *fz, uint64_t keys[hset_fuzz_keys_cap])
{
    uint64_t m0 = test_fuzz_range(fz, 0, 63);
    uint64_t s0 = test_fuzz_range(fz, 1, 4096);
    utils_find_colliding_keys(keys, 32, 63, m0, s0);

    size_t pos = 32;
    uint64_t m1 = test_fuzz_range(fz, 0, 127);
    uint64_t cand = test_fuzz_range(fz, 1, 4096);
    while (pos < 48) {
        if (cand && (hash_u64(cand) & 127) == m1 && !hset_fuzz_has_key(keys, pos, cand))
            keys[pos++] = cand;
        cand++;
    }

    for (size_t i = pos; i < hset_fuzz_keys_cap; ++i) {
        uint64_t k = test_fuzz_bool(fz) ? test_fuzz_edge_u64(fz) : test_fuzz_u64(fz);
        while (!k || hset_fuzz_has_key(keys, i, k))
            k++;
        keys[i] = k;
    }
}

static void hset_fuzz_check_str(struct test_loc loc, const struct hset *hs)
{
    test_scope_push(loc, "len=%zu", hs ? hs->len : (size_t) 0);

    char full[4096] = {0};
    size_t full_len = hset_str(hs, full, sizeof(full));
    expect_lt(full_len, sizeof(full));
    expect_eq(strlen(full), full_len);
    expect_ge(full_len, 3ULL);
    expect_eq(full[0], '{');
    expect_eq(full[full_len - 1], '}');
    expect_eq(hset_str(hs, nullptr, 0), full_len);

    char b0[1] = { 'x' };
    expect_eq(hset_str(hs, b0, 0), full_len);
    expect_eq(b0[0], 'x');

    char b1[1] = { 'x' };
    expect_eq(hset_str(hs, b1, sizeof(b1)), full_len);
    expect_eq(b1[0], '\0');

    char b2[2] = {0};
    expect_eq(hset_str(hs, b2, sizeof(b2)), full_len);
    expect_str_eq(b2, "{");

    char tiny[12] = {0};
    size_t tiny_len = hset_str(hs, tiny, sizeof(tiny));
    expect_eq(tiny_len, full_len);
    size_t copied = locus_min(full_len, sizeof(tiny) - 1);
    expect_eq(strnlen(tiny, sizeof(tiny)), copied);
    expect_mem_eq(tiny, full, copied);

    test_scope_pop();
}

static size_t hset_fuzz_iter_count(const struct hset *hs)
{
    size_t n = 0;
    for (hset_it it = hset_next(hs, nullptr); it; it = hset_next(hs, it))
        n++;
    return n;
}

static void hset_fuzz_check_invariants(
        struct test_loc loc, struct hset_fuzz_state *s)
{
    test_scope_push(loc, "step=%zu", s->step);
    expect_eq(s->sets[0] ? s->sets[0]->len : 0ULL, s->lens[0]);
    expect_eq(s->sets[1] ? s->sets[1]->len : 0ULL, s->lens[1]);

    if (s->need_check || (s->step % 8) == 0) {
        s->need_check = false;
        hset_check_model(loc, s->sets[0], s->keys, s->present[0], hset_fuzz_keys_cap);
        hset_check_model(loc, s->sets[1], s->keys, s->present[1], hset_fuzz_keys_cap);
        bool model_eq = memcmp(s->present[0], s->present[1], sizeof(s->present[0])) == 0;
        expect_eq(hset_eq(s->sets[0], s->sets[1]), model_eq);
        expect_eq(hset_eq(s->sets[1], s->sets[0]), model_eq);
    }
    s->step++;
    test_scope_pop();
}

static void hset_fuzz_op_put(struct test_fuzz *fz, struct hset_fuzz_state *s)
{
    size_t t = test_fuzz_bool(fz) ? 1 : 0;
    size_t idx = test_fuzz_index(fz, hset_fuzz_keys_cap);
    bool was = s->present[t][idx];
    size_t prev_cnt = was ? hset_fuzz_iter_count(s->sets[t]) : 0;

    s->sets[t] = hset_put(s->sets[t], s->keys[idx]);
    if (!was) {
        s->present[t][idx] = true;
        s->lens[t]++;
    }
    else {
        expect_eq(hset_fuzz_iter_count(s->sets[t]), prev_cnt);
    }
    expect(hset_test(s->sets[t], s->keys[idx]));
}

static void hset_fuzz_op_del(struct test_fuzz *fz, struct hset_fuzz_state *s)
{
    size_t t = test_fuzz_bool(fz) ? 1 : 0;
    size_t idx = test_fuzz_index(fz, hset_fuzz_keys_cap);
    bool got = hset_del(s->sets[t], s->keys[idx]);
    expect_eq(got, s->present[t][idx]);
    if (s->present[t][idx]) {
        s->present[t][idx] = false;
        s->lens[t]--;
    }
    expect(!hset_test(s->sets[t], s->keys[idx]));
    s->need_check = true;
}

static void hset_fuzz_op_test(struct test_fuzz *fz, struct hset_fuzz_state *s)
{
    size_t t = test_fuzz_bool(fz) ? 1 : 0;
    size_t idx = test_fuzz_index(fz, hset_fuzz_keys_cap);
    expect_eq(hset_test(s->sets[t], s->keys[idx]), s->present[t][idx]);
}

static void hset_fuzz_op_clear(struct test_fuzz *fz, struct hset_fuzz_state *s)
{
    size_t t = test_fuzz_bool(fz) ? 1 : 0;
    size_t prev_cap = s->sets[t] ? s->sets[t]->cap : 0;
    hset_clear(s->sets[t]);
    if (s->sets[t]) {
        expect_eq(s->sets[t]->cap, prev_cap);
        expect_eq(s->sets[t]->len, 0ULL);
    }
    memset(s->present[t], 0, sizeof(s->present[0]));
    s->lens[t] = 0;
    expect_null(hset_next(s->sets[t], nullptr));
}

static void hset_fuzz_op_clone(struct test_fuzz *fz, struct hset_fuzz_state *s)
{
    size_t t = test_fuzz_bool(fz) ? 1 : 0;
    struct hset *cloned = hset_clone(s->sets[t]);
    expect(hset_eq(cloned, s->sets[t]));
    expect(hset_eq(s->sets[t], cloned));
    hset_free(s->sets[t]);
    s->sets[t] = cloned;
}

static void hset_fuzz_check_identities(const struct hset *a, const struct hset *b)
{
    struct hset *u_ba = hset_union(b, a);
    struct hset *u_ab = hset_union(a, b);
    struct hset *i_ba = hset_intersect(b, a);
    struct hset *i_ab = hset_intersect(a, b);
    expect(hset_eq(u_ab, u_ba));
    expect(hset_eq(i_ab, i_ba));

    struct hset *u_aa = hset_union(a, a);
    struct hset *i_aa = hset_intersect(a, a);
    struct hset *d_aa = hset_diff(a, a);
    expect(hset_eq(u_aa, a));
    expect(hset_eq(i_aa, a));
    expect_null(d_aa);

    struct hset *u_an = hset_union(a, nullptr);
    struct hset *u_na = hset_union(nullptr, a);
    struct hset *d_an = hset_diff(a, nullptr);
    expect(hset_eq(u_an, a));
    expect(hset_eq(u_na, a));
    expect_null(hset_intersect(a, nullptr));
    expect_null(hset_intersect(nullptr, a));
    expect_null(hset_diff(nullptr, a));
    expect(hset_eq(d_an, a));

    hset_free(d_an);
    hset_free(u_na);
    hset_free(u_an);
    hset_free(d_aa);
    hset_free(i_aa);
    hset_free(u_aa);
    hset_free(i_ab);
    hset_free(i_ba);
    hset_free(u_ab);
    hset_free(u_ba);
}

static void hset_fuzz_check_algebra(const struct hset_fuzz_state *s)
{
    const struct hset *a = s->sets[0];
    const struct hset *b = s->sets[1];
    const bool *present_a = s->present[0];
    const bool *present_b = s->present[1];

    hset_check_model(test_loc_here(), a, s->keys, present_a, hset_fuzz_keys_cap);
    hset_check_model(test_loc_here(), b, s->keys, present_b, hset_fuzz_keys_cap);

    bool model_eq = memcmp(present_a, present_b, sizeof(s->present[0])) == 0;
    expect_eq(hset_eq(a, b), model_eq);
    expect_eq(hset_eq(b, a), model_eq);

    bool model_u[hset_fuzz_keys_cap] = {0};
    bool model_i[hset_fuzz_keys_cap] = {0};
    bool model_da[hset_fuzz_keys_cap] = {0};
    bool model_db[hset_fuzz_keys_cap] = {0};
    for (size_t i = 0; i < hset_fuzz_keys_cap; ++i) {
        model_u[i] = present_a[i] || present_b[i];
        model_i[i] = present_a[i] && present_b[i];
        model_da[i] = present_a[i] && !present_b[i];
        model_db[i] = present_b[i] && !present_a[i];
    }

    struct hset *u_ab = hset_union(a, b);
    struct hset *i_ab = hset_intersect(a, b);
    struct hset *d_ab = hset_diff(a, b);
    struct hset *d_ba = hset_diff(b, a);
    hset_check_model(test_loc_here(), u_ab, s->keys, model_u, hset_fuzz_keys_cap);
    hset_check_model(test_loc_here(), i_ab, s->keys, model_i, hset_fuzz_keys_cap);
    hset_check_model(test_loc_here(), d_ab, s->keys, model_da, hset_fuzz_keys_cap);
    hset_check_model(test_loc_here(), d_ba, s->keys, model_db, hset_fuzz_keys_cap);

    struct hset *re_a = hset_union(d_ab, i_ab);
    expect(hset_eq(re_a, a));
    expect(hset_eq(a, re_a));

    hset_fuzz_check_identities(a, b);

    // Mutating derived/cloned sets leaves inputs a and b intact.
    struct hset *cl = hset_clone(a);
    cl = hset_put(cl, s->keys[0]);
    expect_eq(hset_del(cl, s->keys[1]), present_a[1]);
    u_ab = hset_put(u_ab, s->keys[2]);
    expect_eq(hset_del(i_ab, s->keys[0]), model_i[0]);
    d_ab = hset_put(d_ab, s->keys[3]);
    hset_check_model(test_loc_here(), a, s->keys, present_a, hset_fuzz_keys_cap);
    hset_check_model(test_loc_here(), b, s->keys, present_b, hset_fuzz_keys_cap);

    hset_fuzz_check_str(test_loc_here(), a);
    hset_fuzz_check_str(test_loc_here(), b);

    hset_free(cl);
    hset_free(re_a);
    hset_free(d_ba);
    hset_free(d_ab);
    hset_free(i_ab);
    hset_free(u_ab);
}

static struct hset *hset_fuzz_alloc_init(struct test_fuzz *fz)
{
    switch (test_fuzz_range(fz, 0, 3))
    {
    case 0: { return nullptr; }
    case 1: { return hset_alloc(0); }
    case 2: { return hset_alloc(1); }
    default: { return hset_alloc((size_t) test_fuzz_range(fz, 2, 64)); }
    }
}

static void t_hset_fuzz(void)
{
    static const test_fuzz_op_t(struct hset_fuzz_state) ops[] = {
        { 35, "put", hset_fuzz_op_put },
        { 25, "del", hset_fuzz_op_del },
        { 20, "test", hset_fuzz_op_test },
        { 10, "clear", hset_fuzz_op_clear },
        { 10, "clone", hset_fuzz_op_clone },
    };

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(128);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();

        struct hset_fuzz_state s = {0};
        hset_fuzz_init_keys(&fz, s.keys);
        s.sets[0] = hset_fuzz_alloc_init(&fz);
        s.sets[1] = hset_fuzz_alloc_init(&fz);

        test_fuzz_steps(&fz, &s, ops, 16, 128, hset_fuzz_check_invariants);
        hset_fuzz_check_algebra(&s);

        hset_free(s.sets[1]);
        hset_free(s.sets[0]);

        char err[128] = {0};
        expect_eq(test_stderr_read(err, sizeof(err)), 0ULL);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------


static const struct test_case hset_tests[] = {
    test_case(hset_alloc_clear_free),
    test_case(hset_from_and_nil),
    test_case(hset_hole_reuse_and_no_duplicate),
    test_case(hset_window_saturation_cascade),
    test_case(hset_sparse_clone),
    test_case(hset_eq),
    test_case(hset_union),
    test_case(hset_intersect),
    test_case(hset_diff),
    test_case(hset_algebra_identity),
    test_case(hset_str_fmt),
    test_fuzz_case(hset_fuzz),
};
