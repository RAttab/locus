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

static void htable_empty_and_lifecycle(void)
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

static void htable_put_get(void)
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

static void htable_xchg_test(void)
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

static void htable_del_test(void)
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

static void htable_hole_reuse_and_no_duplicate(void)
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

static void htable_window_saturation_cascade(void)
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

static void htable_clone_test(void)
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

static void htable_eq_test(void)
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

static void htable_churn(void)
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

static void htable_save_load(void)
{
    struct save *save = save_mem_alloc();
    require_not_null(save);

    // 1. Empty table round-trip overwrites a populated destination.
    struct htable empty = {0};
    struct htable loaded = {0};
    expect(htable_put(&loaded, 99, 88).ok);

    save_mem_reset(save);
    save_write_htable(save, &empty);
    save_mem_reset(save);
    expect(save_read_htable(save, &loaded));
    expect_eq(loaded.len, 0ULL);
    expect_eq(loaded.cap, 0ULL);
    expect_null(loaded.table);
    expect(htable_eq(&empty, &loaded));

    // 2. Populated + post-churn + colliding keys round-trip.
    struct htable src = {0};
    uint64_t coll[9] = {0};
    utils_find_colliding_keys(coll, 8, 127, 0, 1);
    utils_find_colliding_keys(&coll[8], 1, 127, 64, 1);

    for (size_t i = 0; i < 9; ++i)
        expect(htable_put(&src, coll[i], i * 17).ok);
    for (uint64_t k = 100; k < 300; ++k)
        expect(htable_put(&src, k, k ^ 0x55555555ULL).ok);
    for (uint64_t k = 100; k < 200; k += 2)
        expect(htable_del(&src, k).ok);

    save_mem_reset(save);
    save_write_htable(save, &src);
    size_t written = save_len(save);
    save_mem_reset(save);

    expect(save_read_htable(save, &loaded));
    expect_eq(save_len(save), written);
    expect(htable_eq(&src, &loaded));
    expect(htable_eq(&loaded, &src));

    htable_free(&src);
    htable_free(&loaded);
    save_mem_free(save);
}

static void htable_load_corruption(void)
{
    struct save *save = save_mem_alloc();
    require_not_null(save);

    struct htable src = {0};
    expect(htable_put(&src, 10, 100).ok);
    expect(htable_put(&src, 20, 200).ok);

    save_mem_reset(save);
    save_write_htable(save, &src);
    size_t written = save_len(save);

    // 1. Corrupted opening magic fails cleanly without leaking.
    uint8_t *bytes = save_bytes(save);
    uint8_t orig_start = bytes[0];
    bytes[0] ^= 0x55;
    save_mem_reset(save);
    struct htable bad = {0};
    expect(!save_read_htable(save, &bad));
    expect_eq(bad.len, 0ULL);
    bytes[0] = orig_start;
    htable_free(&bad);

    // 2. Corrupted trailing magic fails cleanly.
    uint8_t orig_end = bytes[written - 1];
    bytes[written - 1] ^= 0x55;
    save_mem_reset(save);
    expect(!save_read_htable(save, &bad));
    expect_eq(bad.len, 0ULL);
    expect_null(bad.table);
    bytes[written - 1] = orig_end;

    // 3. Duplicate keys in a corrupt stream fail cleanly without asserting.
    save_mem_reset(save);
    save_write_magic(save, save_magic_htable);
    save_write_value(save, (uint64_t) 2);
    save_write_value(save, (uint64_t) 42);
    save_write_value(save, (uint64_t) 100);
    save_write_value(save, (uint64_t) 42);
    save_write_value(save, (uint64_t) 200);
    save_write_magic(save, save_magic_htable);
    save_mem_reset(save);
    expect(!save_read_htable(save, &bad));
    expect_eq(bad.len, 0ULL);
    expect_null(bad.table);

    htable_free(&bad);
    htable_free(&src);
    save_mem_free(save);
}

static void htable_fuzz_fill_keys(struct test_fuzz *fz, uint64_t keys[64])
{
    // Share (hash & 63) across 24 keys to trigger window=8 cascade growth.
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

static void htable_fuzz(void)
{
    static constexpr uint32_t op_weights[] = { 35, 20, 15, 20, 5, 5 };

    struct save *save = save_mem_alloc();
    require_not_null(save);

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(128);
    while (test_fuzz_next(&fz)) {
        uint64_t keys[64] = {0};
        uint64_t vals[64] = {0};
        bool present[64] = {0};
        htable_fuzz_fill_keys(&fz, keys);

        struct htable ht = {0};
        size_t model_len = 0;
        size_t n_ops = (size_t) test_fuzz_range(&fz, 16, 96);

        for (size_t step = 0; step < n_ops && !test_failed() && !test_fuzz_eof(&fz); ++step) {
            test_scope("step=%zu", step) {
                size_t op = test_fuzz_pick(&fz, op_weights, array_len(op_weights));
                switch (op)
                {
                case 0: // put
                {
                    size_t idx = test_fuzz_index(&fz, array_len(keys));
                    uint64_t val = test_fuzz_bool(&fz)
                            ? test_fuzz_edge_u64(&fz)
                            : test_fuzz_u64(&fz);
                    struct htable_ret r = htable_put(&ht, keys[idx], val);
                    if (present[idx]) {
                        expect(!r.ok);
                        expect_eq(r.value, vals[idx]);
                    }
                    else {
                        expect(r.ok);
                        present[idx] = true;
                        vals[idx] = val;
                        model_len++;
                    }
                    break;
                }
                case 1: // get
                {
                    size_t idx = test_fuzz_index(&fz, array_len(keys));
                    struct htable_ret r = htable_get(&ht, keys[idx]);
                    if (present[idx]) {
                        expect(r.ok);
                        expect_eq(r.value, vals[idx]);
                    }
                    else {
                        expect(!r.ok);
                    }
                    break;
                }
                case 2: // xchg
                {
                    size_t idx = test_fuzz_index(&fz, array_len(keys));
                    uint64_t val = test_fuzz_bool(&fz)
                            ? test_fuzz_edge_u64(&fz)
                            : test_fuzz_u64(&fz);
                    struct htable_ret r = htable_xchg(&ht, keys[idx], val);
                    if (present[idx]) {
                        expect(r.ok);
                        expect_eq(r.value, vals[idx]);
                        vals[idx] = val;
                    }
                    else {
                        expect(!r.ok);
                    }
                    break;
                }
                case 3: // del
                {
                    size_t idx = test_fuzz_index(&fz, array_len(keys));
                    struct htable_ret r = htable_del(&ht, keys[idx]);
                    if (present[idx]) {
                        expect(r.ok);
                        expect_eq(r.value, vals[idx]);
                        present[idx] = false;
                        vals[idx] = 0;
                        model_len--;
                    }
                    else {
                        expect(!r.ok);
                    }
                    break;
                }
                case 4: // reserve
                {
                    size_t items = (size_t) test_fuzz_range(&fz, 0, 128);
                    size_t prev_cap = ht.cap;
                    htable_reserve(&ht, items);
                    expect_ge(ht.cap, prev_cap);
                    break;
                }
                default: // clear
                {
                    htable_clear(&ht);
                    memset(present, 0, sizeof(present));
                    memset(vals, 0, sizeof(vals));
                    model_len = 0;
                    expect_eq(ht.len, 0ULL);
                    expect_null(htable_next(&ht, nullptr));
                    break;
                }
                }
                expect_eq(ht.len, model_len);
            }
        }

        htable_check_model(test_loc_here(), &ht, keys, vals, present, array_len(keys));

        struct htable clone = htable_clone(&ht);
        expect_eq(clone.len, ht.len);
        expect_eq(clone.cap, ht.cap);
        expect(htable_eq(&ht, &clone));
        expect(htable_eq(&clone, &ht));
        htable_check_model(test_loc_here(), &clone, keys, vals, present, array_len(keys));
        if (ht.len > 0) {
            htable_clear(&clone);
            expect(!htable_eq(&ht, &clone));
        }

        save_mem_reset(save);
        save_write_htable(save, &ht);
        size_t written = save_len(save);
        save_mem_reset(save);

        struct htable loaded = {0};
        expect(save_read_htable(save, &loaded));
        expect_eq(save_len(save), written);
        expect(htable_eq(&ht, &loaded));
        expect(htable_eq(&loaded, &ht));
        htable_check_model(test_loc_here(), &loaded, keys, vals, present, array_len(keys));

        htable_free(&loaded);
        htable_free(&clone);
        htable_free(&ht);
    }

    save_mem_free(save);
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

#define htable_named_case(_name, _fn) { .name = #_name, .fn = (_fn) }

static const struct test_case htable_tests[] = {
    test_case(htable_empty_and_lifecycle),
    test_case(htable_put_get),
    htable_named_case(htable_xchg, htable_xchg_test),
    htable_named_case(htable_del, htable_del_test),
    test_case(htable_hole_reuse_and_no_duplicate),
    test_case(htable_window_saturation_cascade),
    htable_named_case(htable_clone, htable_clone_test),
    htable_named_case(htable_eq, htable_eq_test),
    test_case(htable_churn),
    test_case(htable_save_load),
    test_case(htable_load_corruption),
    test_fuzz_case(htable_fuzz),
};

#undef htable_named_case
