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

static void t_ring_basics(void)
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

static void t_ring_cap_reuse(void)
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

static void t_ring_growth(void)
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

static void t_ring_limits(void)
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

static void t_ring_save_50(void)
{
    ring_check_save_run(test_loc_here(), 100, 50);
}

static void t_ring_save_150(void)
{
    ring_check_save_run(test_loc_here(), 100, 150);
}

static void t_ring_save_delta_50(void)
{
    ring_check_save_delta_run(test_loc_here(), 100, 50);
}

static void t_ring_save_delta_150(void)
{
    ring_check_save_delta_run(test_loc_here(), 100, 150);
}

#define ring_fuzz_define(ring_t, val_t)                                     \
    static void ring_fuzz_check_model_##ring_t(                             \
            struct test_loc loc,                                            \
            const struct ring_t *r,                                         \
            const val_t *model,                                             \
            size_t m_tail,                                                  \
            size_t m_len,                                                   \
            size_t m_cap)                                                   \
    {                                                                       \
        test_scope_push(loc, #ring_t " len=%zu", m_len);                    \
        expect_not_null(r);                                                 \
        if (r) {                                                            \
            expect_eq(ring_t##_len(r), m_len);                              \
            expect_eq(ring_t##_empty(r), (bool) (m_len == 0));              \
            for (size_t i = 0; i < m_len; ++i) {                            \
                val_t got = r->vals[(r->tail + i) % r->cap];                \
                val_t exp = model[(m_tail + i) % m_cap];                    \
                expect_eq_f(got, exp, "idx=%zu", i);                        \
            }                                                               \
        }                                                                   \
        test_scope_pop();                                                   \
    }                                                                       \
                                                                            \
    static void ring_fuzz_check_eq_##ring_t(                                \
            struct test_loc loc,                                            \
            const struct ring_t *lhs,                                       \
            const struct ring_t *rhs)                                       \
    {                                                                       \
        test_scope_push(loc, #ring_t "_eq");                                \
        expect_not_null(lhs);                                               \
        expect_not_null(rhs);                                               \
        if (lhs && rhs) {                                                   \
            expect_eq(lhs->head, rhs->head);                                \
            expect_eq(lhs->tail, rhs->tail);                                \
            size_t len = ring_t##_len(lhs);                                 \
            expect_eq(ring_t##_len(rhs), len);                              \
            for (size_t i = 0; i < len; ++i) {                              \
                val_t lv = lhs->vals[(lhs->tail + i) % lhs->cap];           \
                val_t rv = rhs->vals[(rhs->tail + i) % rhs->cap];           \
                expect_eq_f(lv, rv, "idx=%zu", i);                          \
            }                                                               \
        }                                                                   \
        test_scope_pop();                                                   \
    }                                                                       \
                                                                            \
    static void ring_fuzz_run_##ring_t(                                     \
            struct test_fuzz *fz, struct save *save)                        \
    {                                                                       \
        static constexpr uint32_t op_weights[] = { 40, 30, 10, 10, 10 };    \
        static constexpr size_t model_cap = 256;                            \
                                                                            \
        size_t init_cap = 1ULL << test_fuzz_range(fz, 0, 5);                \
        struct ring_t *r = ring_t##_alloc(init_cap);                        \
        require_not_null(r);                                                \
                                                                            \
        ring_it seed_pos = 0;                                               \
        switch (test_fuzz_range(fz, 0, 2))                                  \
        {                                                                   \
        case 1: { seed_pos = UINT16_MAX - (ring_it) test_fuzz_range(fz, 0, 16); break; } \
        case 2: { seed_pos = UINT32_MAX - (ring_it) test_fuzz_range(fz, 0, 16); break; } \
        default: { break; }                                                 \
        }                                                                   \
        r->head = seed_pos;                                                 \
        r->tail = seed_pos;                                                 \
                                                                            \
        struct ring_t *delta_r = nullptr;                                   \
        struct ring_ack ack = {0};                                          \
                                                                            \
        val_t model[256] = {0};                                             \
        size_t m_head = 0;                                                  \
        size_t m_tail = 0;                                                  \
        size_t m_len = 0;                                                   \
                                                                            \
        size_t n_ops = (size_t) test_fuzz_range(fz, 16, 128);               \
        for (size_t step = 0; step < n_ops && !test_failed() && !test_fuzz_eof(fz); ++step) { \
            test_scope("step=%zu", step) {                                  \
                size_t op = test_fuzz_pick(fz, op_weights, array_len(op_weights)); \
                switch (op)                                                 \
                {                                                           \
                case 0: /* push */                                          \
                {                                                           \
                    if (m_len < model_cap) {                                \
                        val_t v = (val_t) (test_fuzz_bool(fz)               \
                                ? test_fuzz_edge_u64(fz)                    \
                                : test_fuzz_u64(fz));                       \
                        r = ring_t##_push(r, v);                            \
                        model[m_head % model_cap] = v;                      \
                        m_head++;                                           \
                        m_len++;                                            \
                    }                                                       \
                    break;                                                  \
                }                                                           \
                case 1: /* pop */                                           \
                {                                                           \
                    val_t got = ring_t##_pop(r);                            \
                    if (m_len == 0) {                                       \
                        expect_eq(got, (val_t) 0);                          \
                    }                                                       \
                    else {                                                  \
                        val_t exp = model[m_tail % model_cap];              \
                        m_tail++;                                           \
                        m_len--;                                            \
                        expect_eq(got, exp);                                \
                    }                                                       \
                    break;                                                  \
                }                                                           \
                case 2: /* peek */                                          \
                {                                                           \
                    val_t got = ring_t##_peek(r);                           \
                    val_t exp = m_len ? model[m_tail % model_cap] : 0;      \
                    expect_eq(got, exp);                                    \
                    break;                                                  \
                }                                                           \
                case 3: /* grow */                                          \
                {                                                           \
                    size_t target = (size_t) test_fuzz_range(fz, 0, 256);   \
                    size_t prev_cap = ring_t##_cap(r);                      \
                    r = ring_t##_grow(r, target);                           \
                    expect_ge(ring_t##_cap(r), prev_cap);                   \
                    expect_ge(ring_t##_cap(r), target ? target : 1ULL);     \
                    break;                                                  \
                }                                                           \
                default: /* save_delta / load_delta */                      \
                {                                                           \
                    save_mem_reset(save);                                   \
                    ring_t##_save_delta(r, save, &ack);                     \
                    size_t written = save_len(save);                        \
                    save_mem_reset(save);                                   \
                    if (expect(ring_t##_load_delta(&delta_r, save, &ack))) { \
                        expect_eq(save_len(save), written);                 \
                        ring_fuzz_check_eq_##ring_t(test_loc_here(), r, delta_r); \
                        ring_fuzz_check_model_##ring_t(                     \
                                test_loc_here(), delta_r,                   \
                                model, m_tail, m_len, model_cap);           \
                    }                                                       \
                    break;                                                  \
                }                                                           \
                }                                                           \
                expect_eq(ring_t##_len(r), m_len);                          \
                expect_eq(ring_t##_empty(r), (bool) (m_len == 0));          \
            }                                                               \
        }                                                                   \
                                                                            \
        ring_fuzz_check_model_##ring_t(                                     \
                test_loc_here(), r, model, m_tail, m_len, model_cap);       \
                                                                            \
        save_mem_reset(save);                                               \
        ring_t##_save(r, save);                                             \
        size_t full_written = save_len(save);                               \
        save_mem_reset(save);                                               \
        struct ring_t *loaded = ring_t##_load(save);                        \
        if (expect_not_null(loaded)) {                                      \
            expect_eq(save_len(save), full_written);                        \
            ring_fuzz_check_eq_##ring_t(test_loc_here(), r, loaded);        \
            ring_fuzz_check_model_##ring_t(                                 \
                    test_loc_here(), loaded, model, m_tail, m_len, model_cap); \
        }                                                                   \
                                                                            \
        save_mem_reset(save);                                               \
        ring_t##_save_delta(r, save, &ack);                                 \
        size_t delta_written = save_len(save);                              \
        save_mem_reset(save);                                               \
        if (expect(ring_t##_load_delta(&delta_r, save, &ack))) {            \
            expect_eq(save_len(save), delta_written);                       \
            ring_fuzz_check_eq_##ring_t(test_loc_here(), r, delta_r);       \
            ring_fuzz_check_model_##ring_t(                                 \
                    test_loc_here(), delta_r, model, m_tail, m_len, model_cap); \
        }                                                                   \
                                                                            \
        ring_t##_free(loaded);                                              \
        ring_t##_free(delta_r);                                             \
        ring_t##_free(r);                                                   \
    }

ring_fuzz_define(ring16, uint16_t)
ring_fuzz_define(ring32, uint32_t)
ring_fuzz_define(ring64, uint64_t)

static void t_ring_fuzz(void)
{
    struct save *save = save_mem_alloc();
    require_not_null(save);

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(128);
    while (test_fuzz_next(&fz)) {
        switch (test_fuzz_range(&fz, 0, 2))
        {
        case 0: { ring_fuzz_run_ring16(&fz, save); break; }
        case 1: { ring_fuzz_run_ring32(&fz, save); break; }
        default: { ring_fuzz_run_ring64(&fz, save); break; }
        }
    }

    save_mem_free(save);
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
    test_fuzz_case(ring_fuzz),
};

#undef ring_fuzz_define
#undef ring_check_same_impl
#undef ring_check_same
#undef ring_check_grew_impl
#undef ring_check_grew
