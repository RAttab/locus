/* vec_test.c
   Rémi Attab (remi.attab@gmail.com), 29 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "test.h"
#include "utils/vec.h"
#include "utils/save.h"
#include "utils/rng.h"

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

struct vec_sort_ctx
{
    uint64_t xor_mask;
    bool desc;
    size_t calls;
};


// -----------------------------------------------------------------------------
// typed suite template
// -----------------------------------------------------------------------------

#define define_vec_checks(name, type, max_val)                                  \
    static void check_##name##_empty_and_zero_cap(void)                         \
    {                                                                           \
        struct name *nil = nullptr;                                             \
        expect_eq(name##_len(nil), 0ULL);                                       \
        expect_eq(name##_cap(nil), 0ULL);                                       \
        expect_null(name##_copy(nil));                                          \
        expect(name##_eq(nil, nil));                                            \
        name##_sort(nil);                                                       \
        name##_sort_fn(nil, nullptr, nullptr);                                  \
        name##_free(nil);                                                       \
                                                                                \
        /* reserve(0) followed by append() must grow instead of 0 * 2 = 0. */   \
        struct name *z = name##_reserve(0);                                     \
        require_not_null(z);                                                    \
        expect_eq(name##_len(z), 0ULL);                                         \
        expect_eq(name##_cap(z), 0ULL);                                         \
        expect(name##_eq(z, nil));                                              \
        expect(name##_eq(nil, z));                                              \
                                                                                \
        struct name *z_copy = name##_copy(z);                                   \
        require_not_null(z_copy);                                               \
        expect_ne(z_copy, z);                                                   \
        expect_eq(name##_len(z_copy), 0ULL);                                    \
        expect_eq(name##_cap(z_copy), 0ULL);                                    \
        expect(name##_eq(z, z_copy));                                           \
        name##_free(z_copy);                                                    \
                                                                                \
        name##_sort(z);                                                         \
        z = name##_append(z, (type) 42);                                        \
        require_not_null(z);                                                    \
        expect_eq(name##_len(z), 1ULL);                                         \
        expect_ge(name##_cap(z), 1ULL);                                         \
        expect_eq(z->vals[0], (type) 42);                                       \
                                                                                \
        z = name##_append(z, (type) 99);                                        \
        expect_eq(name##_len(z), 2ULL);                                         \
        expect_ge(name##_cap(z), 2ULL);                                         \
        expect_eq(z->vals[0], (type) 42);                                       \
        expect_eq(z->vals[1], (type) 99);                                       \
                                                                                \
        name##_free(z);                                                         \
                                                                                \
        /* grow(nullptr, 0) -> append() also grows cleanly. */                  \
        struct name *gz = name##_grow(nullptr, 0);                              \
        require_not_null(gz);                                                   \
        expect_eq(name##_cap(gz), 0ULL);                                        \
        gz = name##_append(gz, (type) 7);                                       \
        expect_eq(name##_len(gz), 1ULL);                                        \
        expect_ge(name##_cap(gz), 1ULL);                                        \
        expect_eq(gz->vals[0], (type) 7);                                       \
        name##_free(gz);                                                        \
                                                                                \
        /* append(nullptr, val) creates cap >= 1, len == 1. */                  \
        struct name *a = name##_append(nullptr, (type) 13);                     \
        require_not_null(a);                                                    \
        expect_eq(name##_len(a), 1ULL);                                         \
        expect_ge(name##_cap(a), 1ULL);                                         \
        expect_eq(a->vals[0], (type) 13);                                       \
        name##_free(a);                                                         \
    }                                                                           \
                                                                                \
    static void check_##name##_grow_and_append(void)                            \
    {                                                                           \
        struct name *v = name##_grow(nullptr, 4);                               \
        require_not_null(v);                                                    \
        expect_eq(name##_len(v), 0ULL);                                         \
        expect_eq(name##_cap(v), 4ULL);                                         \
                                                                                \
        for (size_t i = 0; i < 4; ++i)                                          \
            v = name##_append(v, (type) (i + 10));                              \
        expect_eq(name##_len(v), 4ULL);                                         \
        expect_eq(name##_cap(v), 4ULL);                                         \
                                                                                \
        /* Shrinking/same grow is a no-op returning the same pointer. */        \
        struct name *same = name##_grow(v, 2);                                  \
        expect_eq(same, v);                                                     \
        expect_eq(name##_cap(v), 4ULL);                                         \
        same = name##_grow(v, 4);                                               \
        expect_eq(same, v);                                                     \
                                                                                \
        /* Growing preserves elements and zeros new capacity slots. */          \
        v = name##_grow(v, 10);                                                 \
        require_not_null(v);                                                    \
        expect_eq(name##_len(v), 4ULL);                                         \
        expect_eq(name##_cap(v), 10ULL);                                        \
        for (size_t i = 0; i < 4; ++i)                                          \
            expect_eq_f(v->vals[i], (type) (i + 10), "i=%zu", i);               \
        for (size_t i = 4; i < 10; ++i)                                         \
            expect_eq_f(v->vals[i], (type) 0, "zero tail i=%zu", i);            \
                                                                                \
        /* Cascade appends beyond cap. */                                       \
        constexpr size_t total = 200;                                           \
        for (size_t i = 4; i < total; ++i)                                      \
            v = name##_append(v, (type) ((i * 7 + 3) & (max_val)));             \
        expect_eq(name##_len(v), total);                                        \
        expect_ge(name##_cap(v), total);                                        \
                                                                                \
        for (size_t i = 0; i < 4; ++i)                                          \
            expect_eq_f(v->vals[i], (type) (i + 10), "head i=%zu", i);          \
        for (size_t i = 4; i < total; ++i) {                                    \
            type exp = (type) ((i * 7 + 3) & (max_val));                        \
            expect_eq_f(v->vals[i], exp, "tail i=%zu", i);                      \
        }                                                                       \
                                                                                \
        name##_free(v);                                                         \
    }                                                                           \
                                                                                \
    static void check_##name##_copy_and_eq(void)                                \
    {                                                                           \
        struct name *a = name##_reserve(8);                                     \
        require_not_null(a);                                                    \
        for (size_t i = 0; i < 5; ++i)                                          \
            a = name##_append(a, (type) (i * 11 + 1));                          \
                                                                                \
        struct name *b = name##_copy(a);                                        \
        require_not_null(b);                                                    \
        expect_ne(a, b);                                                        \
        expect_eq(name##_len(b), 5ULL);                                         \
        expect_eq(name##_cap(b), 8ULL);                                         \
        expect(name##_eq(a, b));                                                \
        expect(name##_eq(a, a));                                                \
        expect(!name##_eq(a, nullptr));                                         \
        expect(!name##_eq(nullptr, a));                                         \
                                                                                \
        /* Different cap, identical len and vals => equal. */                   \
        struct name *c = name##_reserve(32);                                    \
        for (size_t i = 0; i < 5; ++i)                                          \
            c = name##_append(c, (type) (i * 11 + 1));                          \
        expect(name##_eq(a, c));                                                \
                                                                                \
        /* Different values at head, middle, tail => not equal. */              \
        b->vals[0] ^= 1;                                                        \
        expect(!name##_eq(a, b));                                               \
        b->vals[0] ^= 1;                                                        \
        b->vals[2] ^= 1;                                                        \
        expect(!name##_eq(a, b));                                               \
        b->vals[2] ^= 1;                                                        \
        b->vals[4] ^= 1;                                                        \
        expect(!name##_eq(a, b));                                               \
        b->vals[4] ^= 1;                                                        \
        expect(name##_eq(a, b));                                                \
                                                                                \
        /* Different len => not equal. */                                       \
        b = name##_append(b, 0);                                                \
        expect(!name##_eq(a, b));                                               \
        expect(!name##_eq(b, a));                                               \
                                                                                \
        name##_free(c);                                                         \
        name##_free(b);                                                         \
        name##_free(a);                                                         \
    }                                                                           \
                                                                                \
    static int name##_test_cmp_ctx(const void *l, const void *r, void *raw)     \
    {                                                                           \
        struct vec_sort_ctx *ctx = raw;                                         \
        ctx->calls++;                                                           \
        type lhs = *((const type *) l) ^ (type) ctx->xor_mask;                  \
        type rhs = *((const type *) r) ^ (type) ctx->xor_mask;                  \
        int ord = lhs == rhs ? 0 : (lhs < rhs ? -1 : 1);                        \
        return ctx->desc ? -ord : ord;                                          \
    }                                                                           \
                                                                                \
    static void check_##name##_sort(void)                                       \
    {                                                                           \
        /* Empty and single-element sorts are safe. */                          \
        struct name *s1 = name##_append(nullptr, (type) 77);                    \
        name##_sort(s1);                                                        \
        expect_eq(s1->vals[0], (type) 77);                                      \
        struct vec_sort_ctx ctx = { .xor_mask = 0, .desc = true, .calls = 0 };  \
        name##_sort_fn(s1, name##_test_cmp_ctx, &ctx);                          \
        expect_eq(ctx.calls, 0ULL);                                             \
        name##_free(s1);                                                        \
                                                                                \
        /* Extreme values + duplicates test overflow-free comparator. */        \
        static constexpr type extremes[] = {                                    \
            (max_val), 0, (type) ((max_val) / 2), 1, (max_val),                 \
            (type) ((max_val) - 1), 0, (type) ((max_val) / 2 + 1),              \
        };                                                                      \
        struct name *v = nullptr;                                               \
        for (size_t i = 0; i < array_len(extremes); ++i)                        \
            v = name##_append(v, extremes[i]);                                  \
        name##_sort(v);                                                         \
        for (size_t i = 1; i < name##_len(v); ++i)                              \
            expect_le_f(v->vals[i - 1], v->vals[i], "i=%zu", i);                \
                                                                                \
        /* Deterministic RNG multi-element sort + sort_fn with ctx. */          \
        struct rng rng = rng_make(0);                                           \
        name##_free(v);                                                         \
        v = nullptr;                                                            \
        constexpr size_t n = 64;                                                \
        for (size_t i = 0; i < n; ++i)                                          \
            v = name##_append(v, (type) rng_step(&rng));                        \
                                                                                \
        name##_sort(v);                                                         \
        for (size_t i = 1; i < n; ++i)                                          \
            expect_le_f(v->vals[i - 1], v->vals[i], "asc i=%zu", i);            \
                                                                                \
        ctx = (struct vec_sort_ctx) {                                           \
            .xor_mask = (type) 0x5a5a5a5a5a5a5a5aULL,                           \
            .desc = true,                                                       \
            .calls = 0,                                                         \
        };                                                                      \
        name##_sort_fn(v, name##_test_cmp_ctx, &ctx);                           \
        expect_gt(ctx.calls, 0ULL);                                             \
        for (size_t i = 1; i < n; ++i) {                                        \
            type prev = v->vals[i - 1] ^ (type) ctx.xor_mask;                   \
            type curr = v->vals[i] ^ (type) ctx.xor_mask;                       \
            expect_ge_f(prev, curr, "desc xor i=%zu", i);                       \
        }                                                                       \
                                                                                \
        name##_free(v);                                                         \
    }

define_vec_checks(vec16, uint16_t, UINT16_MAX)
define_vec_checks(vec32, uint32_t, UINT32_MAX)
define_vec_checks(vec64, uint64_t, UINT64_MAX)


// -----------------------------------------------------------------------------
// save / load
// -----------------------------------------------------------------------------

#define define_vec_save_check(name, type, max_val)                              \
    static void check_##name##_save_load(void)                                  \
    {                                                                           \
        struct save *save = save_mem_new();                                     \
        require_not_null(save);                                                 \
                                                                                \
        /* 1. nullptr round-trip, including overwriting a non-null target. */   \
        save_mem_reset(save);                                                   \
        save_write_##name(save, nullptr);                                       \
        save_mem_reset(save);                                                   \
        struct name *loaded = name##_append(nullptr, (type) 123);               \
        expect(save_read_##name(save, &loaded));                                \
        expect_null(loaded);                                                    \
                                                                                \
        /* 2. reserve(0) empty vector round-trip. */                            \
        struct name *z = name##_reserve(0);                                     \
        save_mem_reset(save);                                                   \
        save_write_##name(save, z);                                             \
        save_mem_reset(save);                                                   \
        expect(save_read_##name(save, &loaded));                                \
        expect(name##_eq(loaded, z));                                           \
        name##_free(z);                                                         \
        name##_free(loaded);                                                    \
        loaded = nullptr;                                                       \
                                                                                \
        /* 3. Reserved but len == 0. */                                         \
        struct name *res = name##_reserve(6);                                   \
        save_mem_reset(save);                                                   \
        save_write_##name(save, res);                                           \
        save_mem_reset(save);                                                   \
        expect(save_read_##name(save, &loaded));                                \
        require_not_null(loaded);                                               \
        expect_eq(name##_len(loaded), 0ULL);                                    \
        expect_eq(name##_cap(loaded), 6ULL);                                    \
        name##_free(res);                                                       \
                                                                                \
        /* 4. Single element into existing loaded vec. */                       \
        struct name *one = name##_append(nullptr, (type) (max_val));            \
        save_mem_reset(save);                                                   \
        save_write_##name(save, one);                                           \
        save_mem_reset(save);                                                   \
        expect(save_read_##name(save, &loaded));                                \
        expect(name##_eq(loaded, one));                                         \
        name##_free(one);                                                       \
                                                                                \
        /* 5. Multi-element round-trip. */                                      \
        struct name *many = nullptr;                                            \
        for (size_t i = 0; i < 100; ++i)                                        \
            many = name##_append(many, (type) (i * 97 + 13));                   \
        save_mem_reset(save);                                                   \
        save_write_##name(save, many);                                          \
        save_mem_reset(save);                                                   \
        expect(save_read_##name(save, &loaded));                                \
        expect(name##_eq(loaded, many));                                        \
        expect_eq(name##_cap(loaded), name##_cap(many));                        \
                                                                                \
        /* 6. Corrupted start magic. */                                         \
        uint8_t *bytes = save_bytes(save);                                      \
        uint8_t orig_start = bytes[0];                                          \
        bytes[0] ^= 0x55;                                                       \
        save_mem_reset(save);                                                   \
        struct name *bad = nullptr;                                             \
        int saved_err = suppress_stderr_begin();                                \
        bool ok_start = save_read_##name(save, &bad);                           \
        suppress_stderr_end(saved_err);                                         \
        expect(!ok_start);                                                      \
        expect_null(bad);                                                       \
        bytes[0] = orig_start;                                                  \
                                                                                \
        /* 7. Corrupted trailing magic. */                                      \
        size_t end_off = save_len(save) - 1;                                    \
        uint8_t orig_end = bytes[end_off];                                      \
        bytes[end_off] ^= 0x55;                                                 \
        save_mem_reset(save);                                                   \
        saved_err = suppress_stderr_begin();                                    \
        bool ok_end = save_read_##name(save, &bad);                             \
        suppress_stderr_end(saved_err);                                         \
        expect(!ok_end);                                                        \
        name##_free(bad);                                                       \
        bad = nullptr;                                                          \
        bytes[end_off] = orig_end;                                              \
                                                                                \
        name##_free(many);                                                      \
        name##_free(loaded);                                                    \
        save_mem_free(save);                                                    \
    }

define_vec_save_check(vec32, uint32_t, UINT32_MAX)
define_vec_save_check(vec64, uint64_t, UINT64_MAX)


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

int main(int argc, char **argv)
{
    static const struct test_case tests[] = {
        test_case(check_vec16_empty_and_zero_cap),
        test_case(check_vec16_grow_and_append),
        test_case(check_vec16_copy_and_eq),
        test_case(check_vec16_sort),
        test_case(check_vec32_empty_and_zero_cap),
        test_case(check_vec32_grow_and_append),
        test_case(check_vec32_copy_and_eq),
        test_case(check_vec32_sort),
        test_case(check_vec32_save_load),
        test_case(check_vec64_empty_and_zero_cap),
        test_case(check_vec64_grow_and_append),
        test_case(check_vec64_copy_and_eq),
        test_case(check_vec64_sort),
        test_case(check_vec64_save_load),
    };

    return test_main(argc, argv, tests, array_len(tests));
}
