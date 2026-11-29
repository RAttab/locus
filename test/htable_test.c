/* htable_test.c
   Rémi Attab (remi.attab@gmail.com), 29 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "test.h"
#include "utils/htable.h"
#include "utils/hash.h"
#include "utils/rng.h"
#include "utils/save.h"

#include <fcntl.h>
#include <unistd.h>


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static int suppress_stderr_begin(void)
{
    fflush(stderr);
    int saved = dup(STDERR_FILENO);
    int null_fd = open("/dev/null", O_WRONLY);
    if (null_fd >= 0) {
        dup2(null_fd, STDERR_FILENO);
        close(null_fd);
    }
    return saved;
}

static void suppress_stderr_end(int saved)
{
    fflush(stderr);
    if (saved >= 0) {
        dup2(saved, STDERR_FILENO);
        close(saved);
    }
}

static void find_colliding_keys(
        uint64_t *out, size_t n, uint64_t mask, uint64_t match, uint64_t seed)
{
    size_t found = 0;
    for (uint64_t k = seed; found < n; ++k) {
        if (!k) continue;
        if ((hash_u64(k) & mask) == match)
            out[found++] = k;
    }
}

static void check_htable_model(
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


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void check_empty_and_lifecycle(void)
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
    htable_reset(&empty_clone);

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

    htable_reset(&ht);
    expect_eq(ht.len, 0ULL);
    expect_eq(ht.cap, 0ULL);
    expect_null(ht.table);
}

static void check_ops_and_del_value(void)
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
    expect_eq(r.value, 0ULL);
    expect_eq(ht.len, 1ULL);

    r = htable_put(&ht, 10, 999);
    expect(!r.ok);
    expect_eq(r.value, 0x123456789abcdef0ULL);

    // Missing xchg must not insert.
    r = htable_xchg(&ht, 20, 77);
    expect(!r.ok);
    expect_eq(ht.len, 1ULL);
    expect(!htable_get(&ht, 20).ok);

    // Delete must return old value (non-zero).
    r = htable_del(&ht, 10);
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

    htable_reset(&ht);
}

static void check_hole_reuse_and_no_duplicate(void)
{
    uint64_t keys[4] = {0};
    find_colliding_keys(keys, 4, 63, 0, 1);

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
    check_htable_model(test_loc_here(), &ht, exp_keys, exp_vals, present, 2);

    htable_reset(&ht);
}

static void check_window_saturation_cascade(void)
{
    uint64_t keys[9] = {0};
    find_colliding_keys(keys, 8, 127, 0, 1);
    find_colliding_keys(&keys[8], 1, 127, 64, 1);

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

    check_htable_model(test_loc_here(), &ht, keys, vals, present, 9);

    // Delete a mid-window entry and re-insert to verify post-cascade window.
    struct htable_ret r = htable_del(&ht, keys[3]);
    expect(r.ok);
    expect_eq(r.value, vals[3]);
    present[3] = false;
    check_htable_model(test_loc_here(), &ht, keys, vals, present, 9);

    vals[3] = 4444;
    present[3] = true;
    expect(htable_put(&ht, keys[3], vals[3]).ok);
    check_htable_model(test_loc_here(), &ht, keys, vals, present, 9);

    htable_reset(&ht);
}

static void check_churn_clone_and_eq(void)
{
    constexpr size_t n = 1024;
    uint64_t *keys = mem_array_alloc_t(*keys, n);
    uint64_t *vals = mem_array_alloc_t(*vals, n);
    bool *present = mem_array_alloc_t(*present, n);
    require_not_null(keys);
    require_not_null(vals);
    require_not_null(present);

    struct rng rng = rng_make(0);
    struct htable ht = {0};

    for (size_t i = 0; i < n; ++i) {
        uint64_t k = rng_step(&rng) | 1ULL;
        // Guarantee unique keys across the model array.
        while (htable_get(&ht, k).ok) k += 2;
        keys[i] = k;
        vals[i] = rng_step(&rng);
        present[i] = true;
        expect_f(htable_put(&ht, keys[i], vals[i]).ok, "insert i=%zu", i);
    }
    check_htable_model(test_loc_here(), &ht, keys, vals, present, n);

    struct htable clone = htable_clone(&ht);
    expect_eq(clone.len, ht.len);
    expect_eq(clone.cap, ht.cap);
    expect(htable_eq(&ht, &clone));
    expect(htable_eq(&clone, &ht));

    // Delete every second element in ht, leaving clone untouched.
    for (size_t i = 0; i < n; i += 2) {
        struct htable_ret r = htable_del(&ht, keys[i]);
        expect_f(r.ok, "del i=%zu", i);
        expect_eq_f(r.value, vals[i], "del val i=%zu", i);
        present[i] = false;
    }
    expect(!htable_eq(&ht, &clone));
    check_htable_model(test_loc_here(), &ht, keys, vals, present, n);

    // Clone still matches full original set.
    expect_eq(clone.len, n);
    for (size_t i = 0; i < n; ++i) {
        struct htable_ret r = htable_get(&clone, keys[i]);
        expect_f(r.ok, "clone key i=%zu", i);
        expect_eq_f(r.value, vals[i], "clone val i=%zu", i);
    }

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
    check_htable_model(test_loc_here(), &ht, keys, vals, present, n);

    // Rebuild into a larger-capacity table and confirm htable_eq ignores cap.
    struct htable big = {0};
    htable_reserve(&big, n * 4);
    for (size_t i = 0; i < n; ++i) {
        if (present[i]) expect(htable_put(&big, keys[i], vals[i]).ok);
    }
    expect_gt(big.cap, ht.cap);
    expect(htable_eq(&ht, &big));
    expect(htable_eq(&big, &ht));

    expect(htable_xchg(&big, keys[0], vals[0] + 1).ok);
    expect(!htable_eq(&ht, &big));

    htable_reset(&big);
    htable_reset(&clone);
    htable_reset(&ht);
    mem_free(present);
    mem_free(vals);
    mem_free(keys);
}

static void check_save_load(void)
{
    struct save *save = save_mem_new();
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
    find_colliding_keys(coll, 8, 127, 0, 1);
    find_colliding_keys(&coll[8], 1, 127, 64, 1);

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

    // 3. Corrupted opening magic fails cleanly without leaking.
    uint8_t *bytes = save_bytes(save);
    uint8_t orig_start = bytes[0];
    bytes[0] ^= 0x55;
    save_mem_reset(save);
    struct htable bad = {0};
    int saved_err = suppress_stderr_begin();
    bool ok_start = save_read_htable(save, &bad);
    suppress_stderr_end(saved_err);
    expect(!ok_start);
    expect_eq(bad.len, 0ULL);
    bytes[0] = orig_start;
    htable_reset(&bad);

    // 4. Corrupted trailing magic fails cleanly.
    uint8_t orig_end = bytes[written - 1];
    bytes[written - 1] ^= 0x55;
    save_mem_reset(save);
    saved_err = suppress_stderr_begin();
    bool ok_end = save_read_htable(save, &bad);
    suppress_stderr_end(saved_err);
    expect(!ok_end);
    bytes[written - 1] = orig_end;
    htable_reset(&bad);

    htable_reset(&src);
    htable_reset(&loaded);
    save_mem_free(save);
}


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

int main(int argc, char **argv)
{
    static const struct test_case tests[] = {
        test_case(check_empty_and_lifecycle),
        test_case(check_ops_and_del_value),
        test_case(check_hole_reuse_and_no_duplicate),
        test_case(check_window_saturation_cascade),
        test_case(check_churn_clone_and_eq),
        test_case(check_save_load),
    };

    return test_main(argc, argv, tests, array_len(tests));
}
