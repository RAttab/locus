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

constexpr size_t ring_fuzz_model_cap = 256;

#define ring_fuzz_define(ring_t, val_t)                                     \
    struct ring_fuzz_state_##ring_t                                         \
    {                                                                       \
        struct ring_t *r;                                                   \
        val_t model[ring_fuzz_model_cap];                                   \
        size_t m_head;                                                      \
        size_t m_tail;                                                      \
        size_t m_len;                                                       \
        size_t step;                                                        \
        bool need_check;                                                    \
    };                                                                      \
                                                                            \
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
    static void ring_fuzz_check_invariants_##ring_t(                        \
            struct test_loc loc, struct ring_fuzz_state_##ring_t *s)        \
    {                                                                       \
        test_scope_push(loc, #ring_t " step=%zu", s->step);                 \
        if (expect_not_null(s->r)) {                                        \
            size_t cap = ring_t##_cap(s->r);                                \
            expect(cap >= 1 && (cap & (cap - 1)) == 0);                     \
            expect_eq(ring_delta(s->r->tail, s->r->head), s->m_len);        \
            expect_eq(ring_t##_len(s->r), s->m_len);                        \
            expect_eq(ring_t##_empty(s->r), (bool) (s->m_len == 0));        \
            if (s->need_check || (s->step % 8) == 0) {                      \
                s->need_check = false;                                      \
                ring_fuzz_check_model_##ring_t(                             \
                        loc, s->r, s->model, s->m_tail, s->m_len,           \
                        ring_fuzz_model_cap);                               \
            }                                                               \
        }                                                                   \
        s->step++;                                                          \
        test_scope_pop();                                                   \
    }                                                                       \
                                                                            \
    static void ring_fuzz_op_push_##ring_t(                                 \
            struct test_fuzz *fz, struct ring_fuzz_state_##ring_t *s)       \
    {                                                                       \
        if (s->m_len >= ring_fuzz_model_cap) return;                        \
        val_t v = test_fuzz_chance(fz, 1, 8) ? (val_t) 0                    \
                : (val_t) (test_fuzz_bool(fz)                               \
                        ? test_fuzz_edge_u64(fz)                            \
                        : test_fuzz_u64(fz));                               \
        s->r = ring_t##_push(s->r, v);                                      \
        s->model[s->m_head % ring_fuzz_model_cap] = v;                      \
        s->m_head++;                                                        \
        s->m_len++;                                                         \
    }                                                                       \
                                                                            \
    static void ring_fuzz_op_pop_##ring_t(                                  \
            struct test_fuzz *, struct ring_fuzz_state_##ring_t *s)         \
    {                                                                       \
        if (s->m_len == 0) {                                                \
            expect_eq(ring_t##_pop(s->r), (val_t) 0);                       \
            expect_eq(ring_t##_len(s->r), 0ULL);                            \
            return;                                                         \
        }                                                                   \
        size_t slot = s->r->tail % s->r->cap;                               \
        val_t got = ring_t##_pop(s->r);                                     \
        val_t exp = s->model[s->m_tail % ring_fuzz_model_cap];              \
        expect_eq(got, exp);                                                \
        expect_eq(s->r->vals[slot], (val_t) 0);                             \
        s->m_tail++;                                                        \
        s->m_len--;                                                         \
    }                                                                       \
                                                                            \
    static void ring_fuzz_op_peek_##ring_t(                                 \
            struct test_fuzz *, struct ring_fuzz_state_##ring_t *s)         \
    {                                                                       \
        val_t exp = s->m_len ? s->model[s->m_tail % ring_fuzz_model_cap] : 0; \
        ring_it h = s->r->head;                                             \
        ring_it t = s->r->tail;                                             \
        expect_eq(ring_t##_peek(s->r), exp);                                \
        expect_eq(ring_t##_peek(s->r), exp);                                \
        expect_eq(s->r->head, h);                                           \
        expect_eq(s->r->tail, t);                                           \
    }                                                                       \
                                                                            \
    static void ring_fuzz_op_grow_##ring_t(                                 \
            struct test_fuzz *fz, struct ring_fuzz_state_##ring_t *s)       \
    {                                                                       \
        size_t target = (size_t) test_fuzz_range(fz, 0, 256);               \
        size_t prev_cap = ring_t##_cap(s->r);                               \
        struct ring_t *prev_r = s->r;                                       \
        val_t before_peek = ring_t##_peek(s->r);                            \
        s->r = ring_t##_grow(s->r, target);                                 \
        if (target <= prev_cap) expect_eq(s->r, prev_r);                    \
        expect_ge(ring_t##_cap(s->r), prev_cap);                            \
        expect_ge(ring_t##_cap(s->r), target ? target : 1ULL);              \
        expect_eq(ring_t##_peek(s->r), before_peek);                        \
        s->need_check = true;                                               \
    }                                                                       \
                                                                            \
    static void ring_fuzz_check_nullptr_##ring_t(                           \
            struct test_loc loc, size_t n)                                  \
    {                                                                       \
        test_scope_push(loc, #ring_t " nullptr n=%zu", n);                  \
        expect_eq(ring_t##_len(nullptr), 0ULL);                             \
        expect_eq(ring_t##_cap(nullptr), 0ULL);                             \
        ring_t##_free(nullptr);                                             \
        struct ring_t *gn = ring_t##_grow(nullptr, n);                      \
        if (expect_not_null(gn)) {                                          \
            expect_eq(ring_t##_len(gn), 0ULL);                              \
            expect(ring_t##_empty(gn));                                     \
            expect_ge(ring_t##_cap(gn), n ? n : 1ULL);                      \
            ring_t##_free(gn);                                              \
        }                                                                   \
        test_scope_pop();                                                   \
    }                                                                       \
                                                                            \
    static void ring_fuzz_drain_##ring_t(                                   \
            struct test_loc loc, struct ring_fuzz_state_##ring_t *s)        \
    {                                                                       \
        test_scope_push(loc, #ring_t " drain len=%zu", s->m_len);           \
        while (s->m_len > 0) {                                              \
            size_t slot = s->r->tail % s->r->cap;                           \
            val_t exp = s->model[s->m_tail % ring_fuzz_model_cap];          \
            expect(!ring_t##_empty(s->r));                                  \
            expect_eq(ring_t##_peek(s->r), exp);                            \
            expect_eq(ring_t##_pop(s->r), exp);                             \
            expect_eq(s->r->vals[slot], (val_t) 0);                         \
            s->m_tail++;                                                    \
            s->m_len--;                                                     \
            expect_eq(ring_t##_len(s->r), s->m_len);                        \
        }                                                                   \
        expect(ring_t##_empty(s->r));                                       \
        expect_eq(ring_t##_peek(s->r), (val_t) 0);                          \
        expect_eq(ring_t##_pop(s->r), (val_t) 0);                           \
        test_scope_pop();                                                   \
    }                                                                       \
                                                                            \
    static void ring_fuzz_run_##ring_t(struct test_fuzz *fz)                \
    {                                                                       \
        static const test_fuzz_op_t(struct ring_fuzz_state_##ring_t) ops[] = { \
            { 40, "push", ring_fuzz_op_push_##ring_t },                     \
            { 30, "pop", ring_fuzz_op_pop_##ring_t },                       \
            { 15, "peek", ring_fuzz_op_peek_##ring_t },                     \
            { 15, "grow", ring_fuzz_op_grow_##ring_t },                     \
        };                                                                  \
                                                                            \
        ring_fuzz_check_nullptr_##ring_t(                                   \
                test_loc_here(), (size_t) test_fuzz_range(fz, 0, 16));      \
                                                                            \
        size_t init_cap = 1ULL << test_fuzz_range(fz, 0, 5);                \
        struct ring_fuzz_state_##ring_t s = { .r = ring_t##_alloc(init_cap) }; \
        require_not_null(s.r);                                              \
                                                                            \
        ring_it seed_pos = 0;                                               \
        switch (test_fuzz_range(fz, 0, 2))                                  \
        {                                                                   \
        case 1: { seed_pos = UINT16_MAX - (ring_it) test_fuzz_range(fz, 0, 16); break; } \
        case 2: { seed_pos = UINT32_MAX - (ring_it) test_fuzz_range(fz, 0, 16); break; } \
        default: { break; }                                                 \
        }                                                                   \
        s.r->head = seed_pos;                                               \
        s.r->tail = seed_pos;                                               \
                                                                            \
        test_fuzz_steps(fz, &s, ops, 16, 128,                               \
                        ring_fuzz_check_invariants_##ring_t);               \
        ring_fuzz_check_model_##ring_t(                                     \
                test_loc_here(), s.r, s.model, s.m_tail, s.m_len,           \
                ring_fuzz_model_cap);                                       \
        ring_fuzz_drain_##ring_t(test_loc_here(), &s);                      \
        ring_t##_free(s.r);                                                 \
    }

ring_fuzz_define(ring16, uint16_t)
ring_fuzz_define(ring32, uint32_t)
ring_fuzz_define(ring64, uint64_t)

static void t_ring_fuzz(void)
{
    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(128);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        switch (test_fuzz_range(&fz, 0, 2))
        {
        case 0: { ring_fuzz_run_ring16(&fz); break; }
        case 1: { ring_fuzz_run_ring32(&fz); break; }
        default: { ring_fuzz_run_ring64(&fz); break; }
        }
        char err[128] = {0};
        expect_eq(test_stderr_read(err, sizeof(err)), 0ULL);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case ring_tests[] = {
    test_case(ring_basics),
    test_case(ring_cap_reuse),
    test_case(ring_growth),
    test_case(ring_limits),
    test_fuzz_case(ring_fuzz),
};

#undef ring_fuzz_define
#undef ring_check_same_impl
#undef ring_check_same
#undef ring_check_grew_impl
#undef ring_check_grew
