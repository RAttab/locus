/* ring_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Jul 2021
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

#define ring_check_same_impl(old, _new, unew)   \
    ({                                          \
        typeof(_new) unew = (_new);             \
        expect_eq(*(old), unew);                \
        *(old) = unew;                          \
        unew;                                   \
    })

#define ring_check_same(old, _new) \
    ring_check_same_impl((old), (_new), locus_unique(new))

#define ring_check_grew_impl(old, _new, unew)   \
    ({                                          \
        typeof(_new) unew = (_new);             \
        expect_ne(*(old), unew);                \
        *(old) = unew;                          \
        unew;                                   \
    })

#define ring_check_grew(old, _new) \
    ring_check_grew_impl((old), (_new), locus_unique(new))

static bool ring_check_eq(
        struct test_loc loc,
        const struct ring32 *lhs,
        const struct ring32 *rhs)
{
    bool ok = false;
    test_scope_push(loc, "ring_check_eq");

    if (!expect_not_null(lhs) || !expect_not_null(rhs)) goto out;
    if (!expect_eq(lhs->head, rhs->head)) goto out;
    if (!expect_eq(lhs->tail, rhs->tail)) goto out;

    size_t len = ring32_len(lhs);
    for (size_t i = 0; i < len; ++i) {
        uint32_t lv = lhs->vals[(lhs->tail + i) % lhs->cap];
        uint32_t rv = rhs->vals[(rhs->tail + i) % rhs->cap];
        if (!expect_eq_f(lv, rv, "idx=%zu", i)) goto out;
    }

    ok = true;
  out:
    test_scope_pop();
    return ok;
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void ring_basics(void)
{
    struct ring32 *ring = ring32_alloc(0);
    require_not_null(ring);
    struct ring32 *old = ring;

    expect_eq(ring32_len(ring), 0);
    expect(ring32_empty(ring));
    expect_eq(ring32_peek(ring), 0);
    expect_eq(ring32_pop(ring), 0);

    ring = ring_check_same(&old, ring32_push(ring, 1));
    expect_eq(ring32_len(ring), 1);
    expect(!ring32_empty(ring));

    ring = ring_check_grew(&old, ring32_push(ring, 2));
    ring = ring_check_grew(&old, ring32_push(ring, 3));
    ring = ring_check_same(&old, ring32_push(ring, 4));
    expect_eq(ring32_len(ring), 4);

    expect_eq(ring32_peek(ring), 1);
    expect_eq(ring32_pop(ring), 1);
    expect_eq(ring32_len(ring), 3);
    expect(!ring32_empty(ring));

    expect_eq(ring32_pop(ring), 2);
    expect_eq(ring32_pop(ring), 3);
    expect_eq(ring32_pop(ring), 4);
    expect_eq(ring32_len(ring), 0);
    expect(ring32_empty(ring));

    ring32_free(ring);
}

static void ring_cap_reuse(void)
{
    struct ring32 *ring = ring32_alloc(4);
    require_not_null(ring);
    struct ring32 *old = ring;

    for (size_t attempt = 0; attempt < 3; ++attempt) {
        test_scope("attempt=%zu", attempt) {
            for (size_t i = 0; i < ring32_cap(ring); ++i)
                ring = ring_check_same(&old, ring32_push(ring, i));

            for (size_t i = 0; i < ring32_cap(ring); ++i)
                expect_eq_f(ring32_pop(ring), i, "i=%zu", i);
        }
    }

    ring32_free(ring);
}

static void ring_growth(void)
{
    struct ring32 *ring = ring32_alloc(1);
    require_not_null(ring);
    struct ring32 *old = ring;

    ring = ring_check_same(&old, ring32_push(ring, 1));
    expect_eq(ring32_pop(ring), 1);

    ring = ring_check_same(&old, ring32_push(ring, 2));
    ring = ring_check_grew(&old, ring32_push(ring, 3));
    expect_eq(ring->head, 3);
    expect_eq(ring->tail, 1);
    expect_eq(ring32_pop(ring), 2);
    expect_eq(ring32_pop(ring), 3);

    ring32_free(ring);
}

static void ring_limits(void)
{
    constexpr size_t n = 4;

    struct ring32 *ring = ring32_alloc(n);
    require_not_null(ring);
    struct ring32 *old = ring;

    expect_eq(ring->head, ring->tail);
    ring->head = UINT16_MAX - (n / 2);
    ring->tail = ring->head;

    for (size_t i = 0; i < n; ++i)
        ring = ring_check_same(&old, ring32_push(ring, i));
    expect_eq(ring32_len(ring), n);
    expect(!ring32_empty(ring));

    for (size_t i = 0; i < n; ++i)
        expect_eq_f(ring32_pop(ring), i, "i=%zu", i);
    expect_eq(ring32_len(ring), 0);
    expect(ring32_empty(ring));

    ring32_free(ring);
}

static void ring_check_save_run(struct test_loc loc, size_t init, size_t churn)
{
    struct save *save = save_mem_alloc();
    require_not_null(save);

    ring_it val = 1;
    struct ring32 *base = ring32_alloc(init);
    if (!expect_not_null(base)) { save_mem_free(save); return; }
    while (val < init) base = ring32_push(base, val++);

    struct ring32 *ring = nullptr;

    test_scope("caller=%s:%u init=%zu churn=%zu", loc.file, loc.line, init, churn) {
        for (size_t it = 0; it < (ring_cap * 2) / churn; ++it) {
            bool iter_ok = true;
            test_scope("it=%zu", it) {
                save_mem_reset(save);
                ring32_save(base, save);
                save_mem_reset(save);

                ring32_free(ring);
                ring = ring32_load(save);
                if (!expect_not_null(ring)) iter_ok = false;
                else if (!ring_check_eq(test_loc_here(), base, ring)) iter_ok = false;

                for (size_t i = 0; i < churn; ++i) base = ring32_push(base, val++);
                for (size_t i = 0; i < churn; ++i) ring32_pop(base);
            }
            if (!iter_ok) break;
        }
    }

    save_mem_free(save);
    ring32_free(base);
    ring32_free(ring);
}

static void ring_check_save_delta_run(struct test_loc loc, size_t init, size_t churn)
{
    struct save *save = save_mem_alloc();
    require_not_null(save);

    ring_it val = 1;
    struct ring32 *base = ring32_alloc(init);
    if (!expect_not_null(base)) { save_mem_free(save); return; }
    while (val < init) base = ring32_push(base, val++);

    struct ring_ack ack = {0};
    struct ring32 *ring = nullptr;

    test_scope("caller=%s:%u init=%zu churn=%zu", loc.file, loc.line, init, churn) {
        for (size_t it = 0; it < (ring_cap * 2) / churn; ++it) {
            bool iter_ok = true;
            test_scope("it=%zu", it) {
                save_mem_reset(save);
                ring32_save_delta(base, save, &ack);
                save_mem_reset(save);

                if (!expect(ring32_load_delta(&ring, save, &ack))) iter_ok = false;
                else if (!ring_check_eq(test_loc_here(), base, ring)) iter_ok = false;

                for (size_t i = 0; i < churn; ++i) base = ring32_push(base, val++);
                for (size_t i = 0; i < churn; ++i) ring32_pop(base);
            }
            if (!iter_ok) break;
        }
    }

    save_mem_free(save);
    ring32_free(base);
    ring32_free(ring);
}

static void ring_save_50(void)
{
    ring_check_save_run(test_loc_here(), 100, 50);
}

static void ring_save_150(void)
{
    ring_check_save_run(test_loc_here(), 100, 150);
}

static void ring_save_delta_50(void)
{
    ring_check_save_delta_run(test_loc_here(), 100, 50);
}

static void ring_save_delta_150(void)
{
    ring_check_save_delta_run(test_loc_here(), 100, 150);
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case ring_tests[] = {
    test_case(ring_basics),
    test_case(ring_cap_reuse),
    test_case(ring_growth),
    test_case(ring_limits),
    test_case(ring_save_50),
    test_case(ring_save_150),
    test_case(ring_save_delta_50),
    test_case(ring_save_delta_150),
};

#undef ring_check_same_impl
#undef ring_check_same
#undef ring_check_grew_impl
#undef ring_check_grew
