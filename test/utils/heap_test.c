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

static void t_heap_save_load_empty(void)
{
    struct save *save = save_mem_alloc();
    require_not_null(save);

    struct heap src;
    heap_init(&src);

    save_mem_reset(save);
    heap_save(&src, save);
    save_mem_reset(save);

    // Loading empty over a pre-populated heap frees old pages cleanly.
    struct heap dst;
    heap_init(&dst);
    heap_new(&dst, 32);
    expect_gt(dst.len, 0U);

    expect(heap_load(&dst, save));
    expect_eq(dst.len, 0U);
    expect_eq(dst.cap, 0U);
    expect_null(dst.data);

    // Loaded empty heap can subsequently allocate normally.
    heap_ix ix = heap_new(&dst, 16);
    heap_write_pattern(&dst, ix, 16, 42);
    heap_check_pattern(test_loc_here(), &dst, ix, 16, 42);

    heap_free(&dst);
    heap_free(&src);
    save_mem_free(save);
}

static void t_heap_save_load_single(void)
{
    struct save *save = save_mem_alloc();
    require_not_null(save);

    struct heap single;
    heap_init(&single);
    heap_ix a = heap_new(&single, 8);
    heap_ix b = heap_new(&single, 24);
    heap_ix c = heap_new(&single, 64);
    heap_write_pattern(&single, a, 8, 1);
    heap_write_pattern(&single, b, 24, 2);
    heap_write_pattern(&single, c, 64, 3);

    save_mem_reset(save);
    heap_save(&single, save);
    save_mem_reset(save);

    struct heap loaded;
    heap_init(&loaded);
    expect(heap_load(&loaded, save));
    expect_eq(loaded.len, single.len);
    heap_check_pattern(test_loc_here(), &loaded, a, 8, 1);
    heap_check_pattern(test_loc_here(), &loaded, b, 24, 2);
    heap_check_pattern(test_loc_here(), &loaded, c, 64, 3);

    heap_free(&loaded);
    heap_free(&single);
    save_mem_free(save);
}

static void t_heap_save_load_multipage(void)
{
    struct save *save = save_mem_alloc();
    require_not_null(save);

    struct heap multi;
    heap_init(&multi);

    constexpr size_t sz = 64;
    constexpr size_t count = 10 * (sys_page_len / sz); // 640 slots (> 8 pages)
    heap_ix *ixs = mem_array_alloc_t(*ixs, count);
    require_not_null(ixs);

    for (size_t i = 0; i < count; ++i) {
        ixs[i] = heap_new(&multi, sz);
        heap_write_pattern(&multi, ixs[i], sz, i);
    }

    // Free every 3rd slot to create non-trivial free-list holes across pages.
    size_t freed_count = 0;
    for (size_t i = 0; i < count; i += 3) {
        heap_del(&multi, ixs[i], sz);
        freed_count++;
    }

    save_mem_reset(save);
    heap_save(&multi, save);
    save_mem_reset(save);

    // Load into already-populated `loaded` to test clean replacement.
    struct heap loaded;
    heap_init(&loaded);
    heap_new(&loaded, 32);
    expect(heap_load(&loaded, save));
    expect_eq(loaded.len, multi.len);
    expect_eq(loaded.cap, multi.len);

    for (size_t i = 0; i < count; ++i) {
        if (i % 3 == 0) continue;
        heap_check_pattern(test_loc_here(), &loaded, ixs[i], sz, i);
    }

    // Reusing freed holes in the loaded heap must not increase loaded.len.
    uint32_t saved_len = loaded.len;
    for (size_t i = 0; i < freed_count; ++i) {
        heap_ix hole = heap_new(&loaded, sz);
        expect_eq(loaded.len, saved_len);
        heap_write_pattern(&loaded, hole, sz, 9000 + i);
    }

    // Surviving allocations remain untouched, and further growth triggers mremap.
    for (size_t i = 0; i < count; ++i) {
        if (i % 3 == 0) continue;
        heap_check_pattern(test_loc_here(), &loaded, ixs[i], sz, i);
    }

    heap_ix extra[100] = {0};
    for (size_t i = 0; i < array_len(extra); ++i) {
        extra[i] = heap_new(&loaded, sz);
        heap_write_pattern(&loaded, extra[i], sz, 20000 + i);
    }
    expect_gt(loaded.len, saved_len);
    for (size_t i = 0; i < array_len(extra); ++i)
        heap_check_pattern(test_loc_here(), &loaded, extra[i], sz, 20000 + i);

    mem_free(ixs);
    heap_free(&loaded);
    heap_free(&multi);
    save_mem_free(save);
}

static void t_heap_load_corruption(void)
{
    struct save *save = save_mem_alloc();
    require_not_null(save);

    struct heap src;
    heap_init(&src);
    heap_ix a = heap_new(&src, 16);
    heap_write_pattern(&src, a, 16, 1);

    save_mem_reset(save);
    heap_save(&src, save);
    size_t written = save_len(save);

    // Corrupted start & trailing magic checks.
    uint8_t *bytes = save_bytes(save);
    uint8_t orig_start = bytes[0];
    bytes[0] ^= 0x55;
    save_mem_reset(save);
    struct heap bad;
    heap_init(&bad);
    expect(!heap_load(&bad, save));
    expect_null(bad.data);
    bytes[0] = orig_start;

    size_t end_off = written - 1;
    uint8_t orig_end = bytes[end_off];
    bytes[end_off] ^= 0x55;
    save_mem_reset(save);
    expect(!heap_load(&bad, save));
    expect_null(bad.data);
    expect_eq(bad.len, 0U);
    bytes[end_off] = orig_end;

    heap_free(&bad);
    heap_free(&src);
    save_mem_free(save);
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

static void t_heap_fuzz(void)
{
    static constexpr size_t max_live = 192;
    static constexpr uint32_t op_weights[] = { 65, 25, 10 };
    static const uint8_t zeros[64] = {0};

    struct save *save = save_mem_alloc();
    require_not_null(save);

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(32);
    while (test_fuzz_next(&fz)) {
        struct heap h;
        heap_init(&h);

        struct heap_fuzz_slot slots[192] = {0};
        size_t n_live = 0;
        uint8_t next_fill = 1;

        size_t n_ops = (size_t) test_fuzz_range(&fz, 96, 256);
        for (size_t step = 0; step < n_ops && !test_failed() && !test_fuzz_eof(&fz); ++step) {
            test_scope("step=%zu", step) {
                size_t op = test_fuzz_pick(&fz, op_weights, array_len(op_weights));
                if (n_live >= max_live && op == 0) op = 1;

                switch (op)
                {
                case 0: // new
                {
                    size_t sz = heap_fuzz_pick_size(&fz);
                    heap_ix ix = heap_new(&h, sz);

                    expect_eq_f(ix % 8U, 0U, "align sz=%zu", sz);
                    expect_lt_f(ix, h.len, "bounds sz=%zu", sz);

                    void *ptr = heap_ptr(&h, ix);
                    expect_not_null(ptr);
                    expect_eq_f(heap_index(&h, ptr), ix, "index sz=%zu", sz);
                    expect_mem_eq_f(ptr, zeros, sz, "zero sz=%zu", sz);

                    struct heap_fuzz_slot s = {
                        .ix = ix,
                        .sz = (uint8_t) sz,
                        .fill = next_fill++,
                    };
                    heap_fuzz_fill_slot(&h, s);
                    slots[n_live++] = s;

                    heap_fuzz_check_all(test_loc_here(), &h, slots, n_live);
                    break;
                }
                case 1: // del
                {
                    if (n_live > 0) {
                        size_t idx = test_fuzz_index(&fz, n_live);
                        heap_del(&h, slots[idx].ix, slots[idx].sz);
                        slots[idx] = slots[--n_live];
                        heap_fuzz_check_all(test_loc_here(), &h, slots, n_live);
                    }
                    break;
                }
                default: // save/load round-trip
                {
                    save_mem_reset(save);
                    heap_save(&h, save);
                    size_t written = save_len(save);
                    save_mem_reset(save);

                    struct heap loaded;
                    heap_init(&loaded);
                    if (expect(heap_load(&loaded, save))) {
                        expect_eq(save_len(save), written);
                        expect_eq(loaded.len, h.len);
                        heap_fuzz_check_all(test_loc_here(), &loaded, slots, n_live);
                        heap_free(&h);
                        h = loaded;
                    }
                    else {
                        heap_free(&loaded);
                    }
                    break;
                }
                }
            }
        }

        save_mem_reset(save);
        heap_save(&h, save);
        size_t written = save_len(save);
        save_mem_reset(save);

        struct heap loaded;
        heap_init(&loaded);
        if (expect(heap_load(&loaded, save))) {
            expect_eq(save_len(save), written);
            expect_eq(loaded.len, h.len);
            heap_fuzz_check_all(test_loc_here(), &loaded, slots, n_live);

            // Verify post-load alloc/del remain valid (including mremap growth).
            if (n_live > 0) {
                heap_del(&loaded, slots[n_live - 1].ix, slots[n_live - 1].sz);
                n_live--;
            }
            size_t extra_sz = heap_fuzz_pick_size(&fz);
            heap_ix extra_ix = heap_new(&loaded, extra_sz);
            expect_eq(extra_ix % 8U, 0U);
            expect_lt(extra_ix, loaded.len);
            void *extra_ptr = heap_ptr(&loaded, extra_ix);
            expect_eq(heap_index(&loaded, extra_ptr), extra_ix);
            expect_mem_eq(extra_ptr, zeros, extra_sz);
            if (n_live < max_live) {
                struct heap_fuzz_slot s = {
                    .ix = extra_ix,
                    .sz = (uint8_t) extra_sz,
                    .fill = next_fill,
                };
                heap_fuzz_fill_slot(&loaded, s);
                slots[n_live++] = s;
            }
            heap_fuzz_check_all(test_loc_here(), &loaded, slots, n_live);
        }

        heap_free(&loaded);
        heap_free(&h);
    }

    save_mem_free(save);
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
    test_case(heap_save_load_empty),
    test_case(heap_save_load_single),
    test_case(heap_save_load_multipage),
    test_case(heap_load_corruption),
    test_fuzz_case(heap_fuzz),
};
