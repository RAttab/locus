/* htable_test.c
   Rémi Attab (remi.attab@gmail.com), 29 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void htable_check_model(
        struct test_loc loc,
        const struct htable *ht,
        const uint64_t *keys,
        const uint64_t *vals,
        const bool *present,
        size_t n)
{
    test_scope_push(loc, "n=%zu", n);

    size_t exp_len = 0;
    for (size_t i = 0; i < n; ++i) {
        struct htable_ret ret = htable_get(ht, keys[i]);
        if (present[i]) {
            exp_len++;
            expect_f(ret.ok, "missing key=%lx idx=%zu", keys[i], i);
            if (ret.ok) expect_eq_f(ret.value, vals[i], "key=%lx", keys[i]);
        }
        else {
            expect_f(!ret.ok, "unexpected key=%lx idx=%zu", keys[i], i);
        }
    }

    expect_eq(ht->len, exp_len);

    size_t iter_count = 0;
    for (const struct htable_bucket *it = htable_next(ht, nullptr);
         it; it = htable_next(ht, it))
    {
        iter_count++;
        bool matched = false;
        for (size_t i = 0; i < n; ++i) {
            if (present[i] && keys[i] == it->key) {
                expect_eq_f(it->value, vals[i], "iter key=%lx", it->key);
                matched = true;
                break;
            }
        }
        expect_f(matched, "iter unknown key=%lx", it->key);
    }
    expect_eq(iter_count, exp_len);

    test_scope_pop();
}

static void htable_fill_rng(
        struct htable *ht, uint64_t *keys, uint64_t *vals, bool *present, size_t n)
{
    struct rng rng = make_rng(0);
    for (size_t i = 0; i < n; ++i) {
        uint64_t k = rng_step(&rng) | 1ULL;
        // Guarantee unique keys across the model array.
        while (htable_get(ht, k).ok) k += 2;
        keys[i] = k;
        vals[i] = rng_step(&rng);
        present[i] = true;
        expect_f(htable_put(ht, keys[i], vals[i]).ok, "insert i=%zu", i);
    }
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_htable_empty_and_lifecycle(void)
{
    struct htable ht = {0};
    expect_eq(ht.len, 0ULL);
    expect_eq(ht.cap, 0ULL);
    expect_null(ht.table);

    expect(!htable_get(&ht, 1).ok);
    expect(!htable_xchg(&ht, 1, 99).ok);
    expect(!htable_del(&ht, 1).ok);
    expect_eq(ht.cap, 0ULL);
    expect_null(ht.table);
    expect_null(htable_next(&ht, nullptr));

    htable_clear(&ht);
    expect_eq(ht.len, 0ULL);
    expect_eq(ht.cap, 0ULL);

    struct htable empty_clone = htable_clone(&ht);
    expect_eq(empty_clone.len, 0ULL);
    expect_eq(empty_clone.cap, 0ULL);
    expect_null(empty_clone.table);
    expect(htable_eq(&ht, &empty_clone));
    htable_free(&empty_clone);

    htable_reserve(&ht, 0);
    expect_eq(ht.cap, 0ULL);
    expect_null(ht.table);

    htable_reserve(&ht, 4);
    expect_eq(ht.len, 0ULL);
    expect_eq(ht.cap, 8ULL);
    expect_not_null(ht.table);

    htable_reserve(&ht, 2);
    expect_eq(ht.cap, 8ULL);

    htable_reserve(&ht, 5);
    expect_eq(ht.cap, 16ULL);

    expect(htable_put(&ht, 42, 100).ok);
    expect_eq(ht.len, 1ULL);

    htable_clear(&ht);
    expect_eq(ht.len, 0ULL);
    expect_eq(ht.cap, 16ULL);
    expect(!htable_get(&ht, 42).ok);
    expect_null(htable_next(&ht, nullptr));

    expect(htable_put(&ht, 42, 200).ok);
    struct htable_ret got = htable_get(&ht, 42);
    expect(got.ok);
    expect_eq(got.value, 200ULL);

    htable_free(&ht);
    expect_eq(ht.len, 0ULL);
    expect_eq(ht.cap, 0ULL);
    expect_null(ht.table);
}

static void t_htable_put_get(void)
{
    struct htable ht = {0};

    // Value 0 is valid; key 0 is reserved.
    struct htable_ret r = htable_put(&ht, 10, 0);
    expect(r.ok);
    r = htable_get(&ht, 10);
    expect(r.ok);
    expect_eq(r.value, 0ULL);

    // Duplicate put must fail and return existing value without overwriting.
    r = htable_put(&ht, 10, 555);
    expect(!r.ok);
    expect_eq(r.value, 0ULL);
    expect_eq(ht.len, 1ULL);

    r = htable_xchg(&ht, 10, 0x123456789abcdef0ULL);
    expect(r.ok);
    r = htable_put(&ht, 10, 999);
    expect(!r.ok);
    expect_eq(r.value, 0x123456789abcdef0ULL);

    expect(!htable_get(&ht, 20).ok);
    htable_free(&ht);
}

static void t_htable_xchg(void)
{
    struct htable ht = {0};

    expect(htable_put(&ht, 10, 0).ok);

    struct htable_ret r = htable_xchg(&ht, 10, 0x123456789abcdef0ULL);
    expect(r.ok);
    expect_eq(r.value, 0ULL);
    expect_eq(ht.len, 1ULL);

    r = htable_get(&ht, 10);
    expect(r.ok);
    expect_eq(r.value, 0x123456789abcdef0ULL);

    // Missing xchg must not insert.
    r = htable_xchg(&ht, 20, 77);
    expect(!r.ok);
    expect_eq(ht.len, 1ULL);
    expect(!htable_get(&ht, 20).ok);

    htable_free(&ht);
}

static void t_htable_del(void)
{
    struct htable ht = {0};
    expect(htable_put(&ht, 10, 0x123456789abcdef0ULL).ok);

    // Delete must return old value (non-zero).
    struct htable_ret r = htable_del(&ht, 10);
    expect(r.ok);
    expect_eq(r.value, 0x123456789abcdef0ULL);
    expect_eq(ht.len, 0ULL);
    expect(!htable_get(&ht, 10).ok);

    // Second delete fails.
    r = htable_del(&ht, 10);
    expect(!r.ok);

    // Re-inserting deleted key succeeds.
    r = htable_put(&ht, 10, 321);
    expect(r.ok);
    expect_eq(ht.len, 1ULL);
    r = htable_get(&ht, 10);
    expect(r.ok);
    expect_eq(r.value, 321ULL);

    htable_free(&ht);
}

static void t_htable_hole_reuse_and_no_duplicate(void)
{
    uint64_t keys[4] = {0};
    utils_find_colliding_keys(keys, 4, 63, 0, 1);

    struct htable ht = {0};
    expect(htable_put(&ht, keys[0], 100).ok);
    expect(htable_put(&ht, keys[1], 101).ok);
    expect(htable_put(&ht, keys[2], 102).ok);
    expect_eq(ht.len, 3ULL);
    expect_eq(ht.cap, 8ULL);

    // Delete first key in the colliding probe window to leave a hole at offset 0.
    struct htable_ret r = htable_del(&ht, keys[0]);
    expect(r.ok);
    expect_eq(r.value, 100ULL);
    expect_eq(ht.len, 2ULL);

    // Keys behind the hole must remain reachable and must not duplicate on put.
    r = htable_get(&ht, keys[1]);
    expect(r.ok);
    expect_eq(r.value, 101ULL);

    r = htable_xchg(&ht, keys[2], 202);
    expect(r.ok);
    expect_eq(r.value, 102ULL);

    r = htable_put(&ht, keys[2], 999);
    expect(!r.ok);
    expect_eq(r.value, 202ULL);
    expect_eq(ht.len, 2ULL);

    // Deleting keys[2] once must completely remove it.
    r = htable_del(&ht, keys[2]);
    expect(r.ok);
    expect_eq(r.value, 202ULL);
    expect(!htable_get(&ht, keys[2]).ok);
    expect_eq(ht.len, 1ULL);

    // Re-inserting into the hole works cleanly.
    expect(htable_put(&ht, keys[3], 103).ok);
    expect_eq(ht.len, 2ULL);

    const uint64_t exp_keys[] = { keys[1], keys[3] };
    const uint64_t exp_vals[] = { 101, 103 };
    const bool present[] = { true, true };
    htable_check_model(test_loc_here(), &ht, exp_keys, exp_vals, present, 2);

    htable_free(&ht);
}

static void t_htable_window_saturation_cascade(void)
{
    uint64_t keys[9] = {0};
    utils_find_colliding_keys(keys, 8, 127, 0, 1);
    utils_find_colliding_keys(&keys[8], 1, 127, 64, 1);

    struct htable ht = {0};
    bool present[9] = {0};
    uint64_t vals[9] = {0};

    // Fill all 8 slots of the probe window at cap == 8.
    for (size_t i = 0; i < 8; ++i) {
        vals[i] = (i + 1) * 111;
        present[i] = true;
        expect_f(htable_put(&ht, keys[i], vals[i]).ok, "i=%zu", i);
    }
    expect_eq(ht.len, 8ULL);
    expect_eq(ht.cap, 8ULL);

    // 9th key shares (hash & 63) == 0, forcing cascade: 8 -> 16 -> 32 -> 64 -> 128.
    vals[8] = 999;
    present[8] = true;
    expect(htable_put(&ht, keys[8], vals[8]).ok);
    expect_eq(ht.len, 9ULL);
    expect_eq(ht.cap, 128ULL);

    htable_check_model(test_loc_here(), &ht, keys, vals, present, 9);

    // Delete a mid-window entry and re-insert to verify post-cascade window.
    struct htable_ret r = htable_del(&ht, keys[3]);
    expect(r.ok);
    expect_eq(r.value, vals[3]);
    present[3] = false;
    htable_check_model(test_loc_here(), &ht, keys, vals, present, 9);

    vals[3] = 4444;
    present[3] = true;
    expect(htable_put(&ht, keys[3], vals[3]).ok);
    htable_check_model(test_loc_here(), &ht, keys, vals, present, 9);

    htable_free(&ht);
}

static void t_htable_clone(void)
{
    constexpr size_t n = 256;
    uint64_t *keys = mem_array_alloc_t(*keys, n);
    uint64_t *vals = mem_array_alloc_t(*vals, n);
    bool *present = mem_array_alloc_t(*present, n);
    require_not_null(keys);
    require_not_null(vals);
    require_not_null(present);

    struct htable ht = {0};
    htable_fill_rng(&ht, keys, vals, present, n);

    struct htable clone = htable_clone(&ht);
    expect_eq(clone.len, ht.len);
    expect_eq(clone.cap, ht.cap);
    expect(htable_eq(&ht, &clone));
    expect(htable_eq(&clone, &ht));

    // Delete every second element in ht, leaving clone untouched.
    for (size_t i = 0; i < n; i += 2) {
        expect_f(htable_del(&ht, keys[i]).ok, "del i=%zu", i);
        present[i] = false;
    }
    expect(!htable_eq(&ht, &clone));

    // Clone still matches full original set.
    expect_eq(clone.len, n);
    for (size_t i = 0; i < n; ++i) {
        struct htable_ret r = htable_get(&clone, keys[i]);
        expect_f(r.ok, "clone key i=%zu", i);
        expect_eq_f(r.value, vals[i], "clone val i=%zu", i);
    }

    htable_free(&clone);
    htable_free(&ht);
    mem_free(present);
    mem_free(vals);
    mem_free(keys);
}

static void t_htable_eq(void)
{
    constexpr size_t n = 256;
    uint64_t *keys = mem_array_alloc_t(*keys, n);
    uint64_t *vals = mem_array_alloc_t(*vals, n);
    bool *present = mem_array_alloc_t(*present, n);
    require_not_null(keys);
    require_not_null(vals);
    require_not_null(present);

    struct htable ht = {0};
    htable_fill_rng(&ht, keys, vals, present, n);

    // Rebuild into a larger-capacity table and confirm htable_eq ignores cap.
    struct htable big = {0};
    htable_reserve(&big, n * 4);
    for (size_t i = 0; i < n; ++i)
        expect(htable_put(&big, keys[i], vals[i]).ok);
    expect_gt(big.cap, ht.cap);
    expect(htable_eq(&ht, &big));
    expect(htable_eq(&big, &ht));

    expect(htable_xchg(&big, keys[0], vals[0] + 1).ok);
    expect(!htable_eq(&ht, &big));

    expect(htable_del(&big, keys[0]).ok);
    expect(!htable_eq(&ht, &big));
    expect(!htable_eq(&big, &ht));

    htable_free(&big);
    htable_free(&ht);
    mem_free(present);
    mem_free(vals);
    mem_free(keys);
}

static void t_htable_churn(void)
{
    constexpr size_t n = 1024;
    uint64_t *keys = mem_array_alloc_t(*keys, n);
    uint64_t *vals = mem_array_alloc_t(*vals, n);
    bool *present = mem_array_alloc_t(*present, n);
    require_not_null(keys);
    require_not_null(vals);
    require_not_null(present);

    struct htable ht = {0};
    htable_fill_rng(&ht, keys, vals, present, n);
    htable_check_model(test_loc_here(), &ht, keys, vals, present, n);

    for (size_t i = 0; i < n; i += 2) {
        struct htable_ret r = htable_del(&ht, keys[i]);
        expect_f(r.ok, "del i=%zu", i);
        expect_eq_f(r.value, vals[i], "del val i=%zu", i);
        present[i] = false;
    }
    htable_check_model(test_loc_here(), &ht, keys, vals, present, n);

    // Exchange and re-insert deleted keys with new values.
    for (size_t i = 1; i < n; i += 2) {
        uint64_t next_v = vals[i] ^ 0xabcdef0123456789ULL;
        struct htable_ret r = htable_xchg(&ht, keys[i], next_v);
        expect_f(r.ok, "xchg i=%zu", i);
        expect_eq_f(r.value, vals[i], "xchg old i=%zu", i);
        vals[i] = next_v;
    }
    for (size_t i = 0; i < n; i += 4) {
        vals[i] = i * 31 + 7;
        present[i] = true;
        expect_f(htable_put(&ht, keys[i], vals[i]).ok, "reinsert i=%zu", i);
    }
    htable_check_model(test_loc_here(), &ht, keys, vals, present, n);

    htable_free(&ht);
    mem_free(present);
    mem_free(vals);
    mem_free(keys);
}

constexpr size_t htable_fuzz_keys_cap = 192;

struct htable_fuzz_state
{
    uint64_t keys[htable_fuzz_keys_cap];
    uint64_t vals[htable_fuzz_keys_cap];
    bool present[htable_fuzz_keys_cap];
    struct htable ht;
    size_t len;
    size_t step;
    bool need_check;
};

static bool htable_fuzz_has_key(const uint64_t *keys, size_t n, uint64_t k)
{
    for (size_t i = 0; i < n; ++i)
        if (keys[i] == k) return true;
    return false;
}

static void htable_fuzz_init_keys(
        struct test_fuzz *fz, uint64_t keys[htable_fuzz_keys_cap])
{
    uint64_t m0 = test_fuzz_range(fz, 0, 63);
    uint64_t s0 = test_fuzz_range(fz, 1, 4096);
    utils_find_colliding_keys(keys, 32, 63, m0, s0);

    size_t pos = 32;
    uint64_t m1 = test_fuzz_range(fz, 0, 127);
    uint64_t cand = test_fuzz_range(fz, 1, 4096);
    while (pos < 48) {
        if (cand && (hash_u64(cand) & 127) == m1 && !htable_fuzz_has_key(keys, pos, cand))
            keys[pos++] = cand;
        cand++;
    }

    for (size_t i = pos; i < htable_fuzz_keys_cap; ++i) {
        uint64_t k = test_fuzz_bool(fz) ? test_fuzz_edge_u64(fz) : test_fuzz_u64(fz);
        while (!k || htable_fuzz_has_key(keys, i, k))
            k++;
        keys[i] = k;
    }
}

static void htable_fuzz_check_invariants(
        struct test_loc loc, struct htable_fuzz_state *s)
{
    test_scope_push(loc, "step=%zu len=%zu", s->step, s->len);
    expect_eq(s->ht.len, s->len);
    if (s->need_check || (s->step % 8) == 0) {
        s->need_check = false;
        htable_check_model(loc, &s->ht, s->keys, s->vals, s->present, htable_fuzz_keys_cap);
    }
    s->step++;
    test_scope_pop();
}

static void htable_fuzz_op_put(struct test_fuzz *fz, struct htable_fuzz_state *s)
{
    size_t idx = test_fuzz_index(fz, htable_fuzz_keys_cap);
    uint64_t val = test_fuzz_bool(fz) ? test_fuzz_edge_u64(fz) : test_fuzz_u64(fz);
    struct htable_ret r = htable_put(&s->ht, s->keys[idx], val);
    if (s->present[idx]) {
        expect(!r.ok);
        expect_eq(r.value, s->vals[idx]);
        return;
    }
    expect(r.ok);
    s->present[idx] = true;
    s->vals[idx] = val;
    s->len++;
}

static void htable_fuzz_op_get(struct test_fuzz *fz, struct htable_fuzz_state *s)
{
    size_t idx = test_fuzz_index(fz, htable_fuzz_keys_cap);
    struct htable_ret r = htable_get(&s->ht, s->keys[idx]);
    expect_eq(r.ok, s->present[idx]);
    if (s->present[idx]) expect_eq(r.value, s->vals[idx]);
}

static void htable_fuzz_op_xchg(struct test_fuzz *fz, struct htable_fuzz_state *s)
{
    size_t idx = test_fuzz_index(fz, htable_fuzz_keys_cap);
    uint64_t val = test_fuzz_bool(fz) ? test_fuzz_edge_u64(fz) : test_fuzz_u64(fz);
    struct htable_ret r = htable_xchg(&s->ht, s->keys[idx], val);
    expect_eq(r.ok, s->present[idx]);
    if (s->present[idx]) {
        expect_eq(r.value, s->vals[idx]);
        s->vals[idx] = val;
    }
}

static void htable_fuzz_op_del(struct test_fuzz *fz, struct htable_fuzz_state *s)
{
    size_t idx = test_fuzz_index(fz, htable_fuzz_keys_cap);
    struct htable_ret r = htable_del(&s->ht, s->keys[idx]);
    expect_eq(r.ok, s->present[idx]);
    if (s->present[idx]) {
        expect_eq(r.value, s->vals[idx]);
        s->present[idx] = false;
        s->vals[idx] = 0;
        s->len--;
    }
    s->need_check = true;
}

static void htable_fuzz_op_reserve(struct test_fuzz *fz, struct htable_fuzz_state *s)
{
    size_t items = (size_t) test_fuzz_range(fz, 0, 256);
    size_t prev_cap = s->ht.cap;
    htable_reserve(&s->ht, items);
    expect_ge(s->ht.cap, prev_cap);
    if (items > 0) expect_ge(s->ht.cap, items * 2);
    s->need_check = true;
}

static void htable_fuzz_op_clear(struct test_fuzz *, struct htable_fuzz_state *s)
{
    size_t prev_cap = s->ht.cap;
    htable_clear(&s->ht);
    expect_eq(s->ht.cap, prev_cap);
    expect_eq(s->ht.len, 0ULL);
    expect_null(htable_next(&s->ht, nullptr));
    memset(s->present, 0, sizeof(s->present));
    memset(s->vals, 0, sizeof(s->vals));
    s->len = 0;
}

static void htable_fuzz_check_clone_and_eq(const struct htable_fuzz_state *s)
{
    htable_check_model(test_loc_here(), &s->ht, s->keys, s->vals, s->present, htable_fuzz_keys_cap);

    struct htable clone = htable_clone(&s->ht);
    expect_eq(clone.len, s->ht.len);
    expect_eq(clone.cap, s->ht.cap);
    expect(htable_eq(&s->ht, &clone));
    expect(htable_eq(&clone, &s->ht));
    htable_check_model(test_loc_here(), &clone, s->keys, s->vals, s->present, htable_fuzz_keys_cap);

    size_t first_live = htable_fuzz_keys_cap;
    for (size_t i = 0; i < htable_fuzz_keys_cap; ++i) {
        if (s->present[i]) { first_live = i; break; }
    }

    // Build alt in reverse order with larger cap to test order/cap independence.
    struct htable alt = {0};
    htable_reserve(&alt, s->ht.cap + 64);
    for (size_t i = htable_fuzz_keys_cap; i-- > 0; ) {
        if (s->present[i]) expect(htable_put(&alt, s->keys[i], s->vals[i]).ok);
    }
    expect_gt(alt.cap, s->ht.cap);
    expect(htable_eq(&s->ht, &alt));
    expect(htable_eq(&alt, &s->ht));

    if (first_live < htable_fuzz_keys_cap) {
        expect(htable_xchg(&alt, s->keys[first_live], s->vals[first_live] + 1).ok);
        expect(!htable_eq(&s->ht, &alt));
        expect(!htable_eq(&alt, &s->ht));

        expect(htable_xchg(&clone, s->keys[first_live], s->vals[first_live] + 1).ok);
        expect(!htable_eq(&s->ht, &clone));
        expect(htable_del(&clone, s->keys[first_live]).ok);
    }
    (void) htable_put(&clone, s->keys[0], 0xdeadbeefULL);
    htable_check_model(test_loc_here(), &s->ht, s->keys, s->vals, s->present, htable_fuzz_keys_cap);

    struct htable empty = {0};
    htable_clear(&clone);
    expect(htable_eq(&empty, &clone));
    expect(htable_eq(&clone, &empty));
    if (s->ht.len > 0) expect(!htable_eq(&s->ht, &clone));

    htable_free(&alt);
    htable_free(&clone);
}

static void htable_fuzz_check_freed(struct test_loc loc, struct htable *ht)
{
    test_scope_push(loc, "htable_free");
    for (int pass = 0; pass < 2; ++pass) {
        htable_free(ht);
        expect_eq(ht->len, 0ULL);
        expect_eq(ht->cap, 0ULL);
        expect_null(ht->table);
    }
    test_scope_pop();
}

static void t_htable_fuzz(void)
{
    static const test_fuzz_op_t(struct htable_fuzz_state) ops[] = {
        { 35, "put", htable_fuzz_op_put },
        { 20, "get", htable_fuzz_op_get },
        { 15, "xchg", htable_fuzz_op_xchg },
        { 20, "del", htable_fuzz_op_del },
        { 5, "reserve", htable_fuzz_op_reserve },
        { 5, "clear", htable_fuzz_op_clear },
    };

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(128);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();

        struct htable_fuzz_state s = {0};
        htable_fuzz_init_keys(&fz, s.keys);

        test_fuzz_steps(&fz, &s, ops, 16, 128, htable_fuzz_check_invariants);
        htable_fuzz_check_clone_and_eq(&s);
        htable_fuzz_check_freed(test_loc_here(), &s.ht);

        char err[128] = {0};
        expect_eq(test_stderr_read(err, sizeof(err)), 0ULL);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------


static const struct test_case htable_tests[] = {
    test_case(htable_empty_and_lifecycle),
    test_case(htable_put_get),
    test_case(htable_xchg),
    test_case(htable_del),
    test_case(htable_hole_reuse_and_no_duplicate),
    test_case(htable_window_saturation_cascade),
    test_case(htable_clone),
    test_case(htable_eq),
    test_case(htable_churn),
    test_fuzz_case(htable_fuzz),
};
