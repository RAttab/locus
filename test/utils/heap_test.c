/* heap_test.c
   Rémi Attab (remi.attab@gmail.com), 29 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static uint8_t heap_pattern_byte(size_t tag, size_t off)
{
    return (uint8_t) ((tag * 131U + off * 17U + 0x5aU) & 0xffU);
}

static void heap_write_pattern(
        struct heap *heap, heap_ix ix, size_t size, size_t tag)
{
    uint8_t *dst = heap_ptr(heap, ix);
    for (size_t i = 0; i < size; ++i)
        dst[i] = heap_pattern_byte(tag, i);
}

static void heap_check_pattern(
        struct test_loc loc,
        struct heap *heap,
        heap_ix ix,
        size_t size,
        size_t tag)
{
    uint8_t exp[64] = {0};
    for (size_t i = 0; i < size; ++i)
        exp[i] = heap_pattern_byte(tag, i);

    const uint8_t *got = heap_ptr(heap, ix);
    test_scope_push(loc, "ix=%u size=%zu tag=%zu", ix, size, tag);
    expect_mem_eq(got, exp, size);
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_heap_empty_and_free(void)
{
    struct heap heap;
    heap_init(&heap);

    expect_eq(heap.len, 0U);
    expect_eq(heap.cap, 0U);
    expect_null(heap.data);
    for (size_t i = 0; i < array_len(heap.free); ++i)
        expect_eq_f(heap.free[i], UINT32_MAX, "free[%zu]", i);

    // Freeing an empty (never-mapped) heap and double-freeing must be safe.
    heap_free(&heap);
    heap_free(&heap);
    expect_eq(heap.len, 0U);
    expect_eq(heap.cap, 0U);
    expect_null(heap.data);
}

static void t_heap_size_classes(void)
{
    static constexpr size_t sizes[] = {
        1, 7, 8, 9, 15, 16, 17, 24, 25, 32, 33, 40, 41, 48, 49, 56, 57, 63, 64,
    };

    struct heap heap;
    heap_init(&heap);

    constexpr size_t rounds = 4;
    heap_ix ixs[rounds][array_len(sizes)] = {0};
    const uint8_t zeros[64] = {0};

    for (size_t r = 0; r < rounds; ++r) {
        for (size_t i = 0; i < array_len(sizes); ++i) {
            size_t sz = sizes[i];
            heap_ix ix = heap_new(&heap, sz);
            ixs[r][i] = ix;

            expect_eq_f(ix % 8U, 0U, "align sz=%zu", sz);
            expect_lt_f(ix, heap.len, "bounds sz=%zu", sz);

            void *ptr = heap_ptr(&heap, ix);
            expect_not_null(ptr);
            expect_eq_f(heap_index(&heap, ptr), ix, "round-trip sz=%zu", sz);
            expect_mem_eq_f(ptr, zeros, sz, "zero-init r=%zu sz=%zu", r, sz);

            heap_write_pattern(&heap, ix, sz, r * 100 + i);
        }
    }

    // Verify no slot overwrote any other slot across all size classes.
    for (size_t r = 0; r < rounds; ++r) {
        for (size_t i = 0; i < array_len(sizes); ++i)
            heap_check_pattern(test_loc_here(), &heap, ixs[r][i], sizes[i], r * 100 + i);
    }

    heap_free(&heap);
}

static void t_heap_unaligned_page_classes(void)
{
    // 4096 is not a multiple of 24, 40, 48, or 56; ensure page transitions work.
    static constexpr size_t odd_classes[] = { 24, 40, 48, 56 };

    for (size_t c = 0; c < array_len(odd_classes); ++c) {
        size_t sz = odd_classes[c];
        size_t per_page = sys_page_len / sz;
        size_t count = per_page * 2 + 5;

        test_scope("class=%zu count=%zu", sz, count) {
            struct heap heap;
            heap_init(&heap);

            heap_ix ixs[512] = {0};
            for (size_t i = 0; i < count; ++i) {
                ixs[i] = heap_new(&heap, sz);
                heap_write_pattern(&heap, ixs[i], sz, i);
            }

            expect_eq(heap.len, (uint32_t) (3 * sys_page_len));
            for (size_t i = 0; i < count; ++i)
                heap_check_pattern(test_loc_here(), &heap, ixs[i], sz, i);

            heap_free(&heap);
        }
    }
}

static void t_heap_mremap_growth(void)
{
    struct heap heap;
    heap_init(&heap);

    // 64 slots per 4096-byte page; initial mmap is 8 pages (512 slots).
    // Allocate 18 pages worth (1152 slots) to force at least two mremap calls.
    constexpr size_t sz = 64;
    constexpr size_t count = 18 * (sys_page_len / sz);

    heap_ix *ixs = mem_array_alloc_t(*ixs, count);
    require_not_null(ixs);

    uint32_t prev_cap = 0;
    size_t cap_grows = 0;

    for (size_t i = 0; i < count; ++i) {
        ixs[i] = heap_new(&heap, sz);
        if (heap.cap != prev_cap) {
            expect_gt(heap.cap, prev_cap);
            prev_cap = heap.cap;
            cap_grows++;
        }
        heap_write_pattern(&heap, ixs[i], sz, i);
    }

    expect_ge(cap_grows, 3ULL);
    expect_eq(heap.len, (uint32_t) (18 * sys_page_len));
    expect_ge(heap.cap, heap.len);

    // Every offset must remain valid and retain its exact payload post-mremap.
    for (size_t i = 0; i < count; ++i)
        heap_check_pattern(test_loc_here(), &heap, ixs[i], sz, i);

    mem_free(ixs);
    heap_free(&heap);
}

static void t_heap_freelist_reuse(void)
{
    static constexpr size_t classes[] = { 8, 16, 24, 32, 40, 48, 56, 64 };
    const uint8_t zeros[64] = {0};

    for (size_t c = 0; c < array_len(classes); ++c) {
        size_t sz = classes[c];
        size_t per_page = sys_page_len / sz;

        test_scope("class=%zu", sz) {
            struct heap heap;
            heap_init(&heap);

            heap_ix slots[512] = {0};
            for (size_t i = 0; i < per_page; ++i) {
                slots[i] = heap_new(&heap, sz);
                heap_write_pattern(&heap, slots[i], sz, i + 1);
            }

            uint32_t len_after_page = heap.len;
            expect_eq(len_after_page, (uint32_t) sys_page_len);

            // Free all slots in reverse so LIFO pop returns slots[0..per_page-1].
            for (size_t i = per_page; i > 0; --i)
                heap_del(&heap, slots[i - 1], sz);

            // Re-allocating must reuse every slot without growing heap.len.
            for (size_t i = 0; i < per_page; ++i) {
                heap_ix reused = heap_new(&heap, sz);
                expect_eq_f(reused, slots[i], "lifo reuse i=%zu", i);
                expect_eq_f(heap.len, len_after_page, "no growth i=%zu", i);
                expect_mem_eq_f(heap_ptr(&heap, reused), zeros, sz, "zeroed i=%zu", i);
                heap_write_pattern(&heap, reused, sz, i + 500);
            }

            for (size_t i = 0; i < per_page; ++i)
                heap_check_pattern(test_loc_here(), &heap, slots[i], sz, i + 500);

            heap_free(&heap);
        }
    }
}

struct heap_fuzz_slot
{
    heap_ix ix;
    uint8_t sz;
    uint8_t fill;
};

static size_t heap_fuzz_pick_size(struct test_fuzz *fz)
{
    static constexpr size_t odd_sizes[] = { 1, 8, 24, 40, 48, 56, 64 };
    if (test_fuzz_chance(fz, 3, 4))
        return odd_sizes[test_fuzz_index(fz, array_len(odd_sizes))];
    return (size_t) test_fuzz_range(fz, 1, 64);
}

static void heap_fuzz_fill_slot(struct heap *h, struct heap_fuzz_slot s)
{
    uint8_t *dst = heap_ptr(h, s.ix);
    for (size_t i = 0; i < s.sz; ++i)
        dst[i] = (uint8_t) (s.fill + i);
}

static void heap_fuzz_check_all(
        struct test_loc loc,
        struct heap *h,
        const struct heap_fuzz_slot *slots,
        size_t n)
{
    test_scope_push(loc, "live=%zu", n);

    for (size_t i = 0; i < n; ++i) {
        uint8_t exp[64] = {0};
        for (size_t b = 0; b < slots[i].sz; ++b)
            exp[b] = (uint8_t) (slots[i].fill + b);

        const uint8_t *got = heap_ptr(h, slots[i].ix);
        if (memcmp(got, exp, slots[i].sz) != 0) {
            expect_mem_eq_f(got, exp, slots[i].sz,
                    "slot=%zu ix=%u sz=%u fill=%u",
                    i, slots[i].ix, slots[i].sz, slots[i].fill);
        }
    }

    test_scope_pop();
}

static constexpr size_t heap_fuzz_max_live = 192;

struct heap_fuzz_state
{
    struct heap h;
    struct heap_fuzz_slot slots[heap_fuzz_max_live];
    size_t n_live;
    uint8_t next_fill;
};

static void heap_fuzz_op_alloc(struct test_fuzz *fz, struct heap_fuzz_state *s)
{
    static const uint8_t zeros[64] = {0};

    size_t sz = heap_fuzz_pick_size(fz);
    heap_ix ix = heap_new(&s->h, sz);

    expect_eq_f(ix % 8U, 0U, "align sz=%zu", sz);
    expect_lt_f(ix, s->h.len, "bounds sz=%zu", sz);

    void *ptr = heap_ptr(&s->h, ix);
    expect_not_null(ptr);
    expect_eq_f(heap_index(&s->h, ptr), ix, "index sz=%zu", sz);
    expect_mem_eq_f(ptr, zeros, sz, "zero sz=%zu", sz);

    struct heap_fuzz_slot slot = {
        .ix = ix,
        .sz = (uint8_t) sz,
        .fill = s->next_fill++,
    };
    heap_fuzz_fill_slot(&s->h, slot);
    s->slots[s->n_live++] = slot;

    heap_fuzz_check_all(test_loc_here(), &s->h, s->slots, s->n_live);
}

static void heap_fuzz_op_free(struct test_fuzz *fz, struct heap_fuzz_state *s)
{
    if (s->n_live == 0) return;

    size_t idx = test_fuzz_index(fz, s->n_live);
    heap_del(&s->h, s->slots[idx].ix, s->slots[idx].sz);
    s->slots[idx] = s->slots[--s->n_live];
    heap_fuzz_check_all(test_loc_here(), &s->h, s->slots, s->n_live);
}

static void t_heap_fuzz(void)
{
    static constexpr uint32_t op_weights[] = { 70, 30 };

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(32);
    while (test_fuzz_next(&fz)) {
        struct heap_fuzz_state s = { .next_fill = 1 };
        heap_init(&s.h);

        size_t n_ops = (size_t) test_fuzz_range(&fz, 96, 256);
        for (size_t step = 0; step < n_ops && !test_failed() && !test_fuzz_eof(&fz); ++step) {
            test_scope("step=%zu", step) {
                size_t op = test_fuzz_pick(&fz, op_weights, array_len(op_weights));
                if (s.n_live >= heap_fuzz_max_live && op == 0) op = 1;

                switch (op)
                {
                case 0: { heap_fuzz_op_alloc(&fz, &s); break; }
                default: { heap_fuzz_op_free(&fz, &s); break; }
                }
            }
        }

        heap_free(&s.h);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case heap_tests[] = {
    test_case(heap_empty_and_free),
    test_case(heap_size_classes),
    test_case(heap_unaligned_page_classes),
    test_case(heap_mremap_growth),
    test_case(heap_freelist_reuse),
    test_fuzz_case(heap_fuzz),
};
