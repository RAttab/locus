/* heap_test.c
   Rémi Attab (remi.attab@gmail.com), 29 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "test.h"
#include "utils/heap.h"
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

static uint8_t pattern_byte(size_t tag, size_t off)
{
    return (uint8_t) ((tag * 131U + off * 17U + 0x5aU) & 0xffU);
}

static void write_pattern(struct heap *heap, heap_ix ix, size_t size, size_t tag)
{
    uint8_t *dst = heap_ptr(heap, ix);
    for (size_t i = 0; i < size; ++i)
        dst[i] = pattern_byte(tag, i);
}

static void check_pattern(
        struct test_loc loc,
        struct heap *heap,
        heap_ix ix,
        size_t size,
        size_t tag)
{
    uint8_t exp[64] = {0};
    for (size_t i = 0; i < size; ++i)
        exp[i] = pattern_byte(tag, i);

    const uint8_t *got = heap_ptr(heap, ix);
    test_scope_push(loc, "ix=%u size=%zu tag=%zu", ix, size, tag);
    expect_mem_eq(got, exp, size);
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void check_empty_and_free(void)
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

static void check_size_classes(void)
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

            write_pattern(&heap, ix, sz, r * 100 + i);
        }
    }

    // Verify no slot overwrote any other slot across all size classes.
    for (size_t r = 0; r < rounds; ++r) {
        for (size_t i = 0; i < array_len(sizes); ++i)
            check_pattern(test_loc_here(), &heap, ixs[r][i], sizes[i], r * 100 + i);
    }

    heap_free(&heap);
}

static void check_unaligned_page_classes(void)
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
                write_pattern(&heap, ixs[i], sz, i);
            }

            expect_eq(heap.len, (uint32_t) (3 * sys_page_len));
            for (size_t i = 0; i < count; ++i)
                check_pattern(test_loc_here(), &heap, ixs[i], sz, i);

            heap_free(&heap);
        }
    }
}

static void check_mremap_growth(void)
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
        write_pattern(&heap, ixs[i], sz, i);
    }

    expect_ge(cap_grows, 3ULL);
    expect_eq(heap.len, (uint32_t) (18 * sys_page_len));
    expect_ge(heap.cap, heap.len);

    // Every offset must remain valid and retain its exact payload post-mremap.
    for (size_t i = 0; i < count; ++i)
        check_pattern(test_loc_here(), &heap, ixs[i], sz, i);

    mem_free(ixs);
    heap_free(&heap);
}

static void check_freelist_reuse(void)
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
                write_pattern(&heap, slots[i], sz, i + 1);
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
                write_pattern(&heap, reused, sz, i + 500);
            }

            for (size_t i = 0; i < per_page; ++i)
                check_pattern(test_loc_here(), &heap, slots[i], sz, i + 500);

            heap_free(&heap);
        }
    }
}

static void check_save_load_empty(void)
{
    struct save *save = save_mem_new();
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
    write_pattern(&dst, ix, 16, 42);
    check_pattern(test_loc_here(), &dst, ix, 16, 42);

    heap_free(&dst);
    heap_free(&src);
    save_mem_free(save);
}

static void check_save_load_single_and_multipage(void)
{
    struct save *save = save_mem_new();
    require_not_null(save);

    // 1. Single page across multiple size classes.
    struct heap single;
    heap_init(&single);
    heap_ix a = heap_new(&single, 8);
    heap_ix b = heap_new(&single, 24);
    heap_ix c = heap_new(&single, 64);
    write_pattern(&single, a, 8, 1);
    write_pattern(&single, b, 24, 2);
    write_pattern(&single, c, 64, 3);

    save_mem_reset(save);
    heap_save(&single, save);
    save_mem_reset(save);

    struct heap loaded;
    heap_init(&loaded);
    expect(heap_load(&loaded, save));
    expect_eq(loaded.len, single.len);
    check_pattern(test_loc_here(), &loaded, a, 8, 1);
    check_pattern(test_loc_here(), &loaded, b, 24, 2);
    check_pattern(test_loc_here(), &loaded, c, 64, 3);
    heap_free(&single);

    // 2. Multi-page (mremap-grown) heap with freed holes.
    struct heap multi;
    heap_init(&multi);

    constexpr size_t sz = 64;
    constexpr size_t count = 10 * (sys_page_len / sz); // 640 slots (> 8 pages)
    heap_ix *ixs = mem_array_alloc_t(*ixs, count);
    require_not_null(ixs);

    for (size_t i = 0; i < count; ++i) {
        ixs[i] = heap_new(&multi, sz);
        write_pattern(&multi, ixs[i], sz, i);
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
    expect(heap_load(&loaded, save));
    expect_eq(loaded.len, multi.len);
    expect_eq(loaded.cap, multi.len);

    for (size_t i = 0; i < count; ++i) {
        if (i % 3 == 0) continue;
        check_pattern(test_loc_here(), &loaded, ixs[i], sz, i);
    }

    // Reusing freed holes in the loaded heap must not increase loaded.len.
    uint32_t saved_len = loaded.len;
    for (size_t i = 0; i < freed_count; ++i) {
        heap_ix hole = heap_new(&loaded, sz);
        expect_eq(loaded.len, saved_len);
        write_pattern(&loaded, hole, sz, 9000 + i);
    }

    // Surviving allocations remain untouched, and further growth triggers mremap.
    for (size_t i = 0; i < count; ++i) {
        if (i % 3 == 0) continue;
        check_pattern(test_loc_here(), &loaded, ixs[i], sz, i);
    }

    heap_ix extra[100] = {0};
    for (size_t i = 0; i < array_len(extra); ++i) {
        extra[i] = heap_new(&loaded, sz);
        write_pattern(&loaded, extra[i], sz, 20000 + i);
    }
    expect_gt(loaded.len, saved_len);
    for (size_t i = 0; i < array_len(extra); ++i)
        check_pattern(test_loc_here(), &loaded, extra[i], sz, 20000 + i);

    // 3. Corrupted start & trailing magic checks.
    uint8_t *bytes = save_bytes(save);
    uint8_t orig_start = bytes[0];
    bytes[0] ^= 0x55;
    save_mem_reset(save);
    struct heap bad;
    heap_init(&bad);
    int saved_err = suppress_stderr_begin();
    bool ok_start = heap_load(&bad, save);
    suppress_stderr_end(saved_err);
    expect(!ok_start);
    expect_null(bad.data);
    bytes[0] = orig_start;

    size_t end_off = save_len(save) - 1;
    uint8_t orig_end = bytes[end_off];
    bytes[end_off] ^= 0x55;
    save_mem_reset(save);
    saved_err = suppress_stderr_begin();
    bool ok_end = heap_load(&bad, save);
    suppress_stderr_end(saved_err);
    expect(!ok_end);
    expect_null(bad.data);
    expect_eq(bad.len, 0U);
    bytes[end_off] = orig_end;

    mem_free(ixs);
    heap_free(&bad);
    heap_free(&loaded);
    heap_free(&multi);
    save_mem_free(save);
}


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

int main(int argc, char **argv)
{
    static const struct test_case tests[] = {
        test_case(check_empty_and_free),
        test_case(check_size_classes),
        test_case(check_unaligned_page_classes),
        test_case(check_mremap_growth),
        test_case(check_freelist_reuse),
        test_case(check_save_load_empty),
        test_case(check_save_load_single_and_multipage),
    };

    return test_main(argc, argv, tests, array_len(tests));
}
