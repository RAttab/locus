/* common.h
   Rémi Attab (remi.attab@gmail.com), 04 Sep 2017
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once

#include <math.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <limits.h>
#include <stdbit.h>
#include <stdckdint.h>
#include <linux/limits.h>


// -----------------------------------------------------------------------------
// compiler
// -----------------------------------------------------------------------------

#define locus_unused        __attribute__((__unused__))
#define locus_packed        __attribute__((__packed__))
#define locus_aligned(x)    __attribute__((__aligned__ (x)))
#define locus_printf(x,y)   __attribute__((format(printf, x, y)))
#define locus_always_inline __attribute__((always_inline))

#define likely(x)    __builtin_expect(x, 1)
#define unlikely(x)  __builtin_expect(x, 0)

#define locus_atomic _Atomic


constexpr size_t sys_cache_line_len = 64;
constexpr size_t sys_page_len = 4096;


// -----------------------------------------------------------------------------
// macro utils
// -----------------------------------------------------------------------------

#define array_len(arr) (sizeof((arr)) / sizeof((arr)[0]))

#define locus_concat_impl(x, y) x##y
#define locus_concat(x, y) locus_concat_impl(x, y)
#define locus_unique(name) locus_concat(_locus_##name##_, __COUNTER__)
#define locus_pad(n) uint8_t locus_concat(_pad_, __COUNTER__) [n]

#define locus_max_impl(_x, _y, ux, uy)          \
    ({                                          \
        typeof(_x) ux = (_x);                   \
        typeof(_y) uy = (_y);                   \
        ux >= uy ? ux : uy;                     \
    })
#define locus_max(_x, _y) \
    locus_max_impl((_x), (_y), locus_unique(x), locus_unique(y))

#define locus_min_impl(_x, _y, ux, uy)          \
    ({                                          \
        typeof(_x) ux = (_x);                   \
        typeof(_y) uy = (_y);                   \
        ux <= uy ? ux : uy;                     \
    })
#define locus_min(_x, _y) \
    locus_min_impl((_x), (_y), locus_unique(x), locus_unique(y))

#define locus_bound_impl(_val, _lo, _hi, uval, ulo, uhi) \
    ({                                                   \
        typeof(_val) uval = (_val);                      \
        typeof(_lo) ulo = (_lo);                         \
        typeof(_hi) uhi = (_hi);                         \
        uval < ulo ? ulo : (uval > uhi ? uhi : uval);    \
    })
#define locus_bound(_val, _lo, _hi) \
    locus_bound_impl((_val), (_lo), (_hi), locus_unique(val), locus_unique(lo), locus_unique(hi))

#define locus_xchg_impl(_ptr, _val, uptr, uval, utmp) \
    ({                                                \
        typeof(_val) uval = (_val);                   \
        typeof(_ptr) uptr = (_ptr);                   \
                                                      \
        typeof(uval) utmp = *uptr;                    \
        *uptr = uval;                                 \
        utmp;                                         \
    })
#define locus_xchg(_ptr, _val) \
    locus_xchg_impl((_ptr), (_val), locus_unique(ptr), locus_unique(val), locus_unique(tmp))


// -----------------------------------------------------------------------------
// mem
// -----------------------------------------------------------------------------

inline void mem_free(void *ptr) { free(ptr); }


#define mem_alloc_t(ptr) \
    ({ mem_alloc(sizeof(*ptr)); })

[[nodiscard, gnu::malloc, gnu::alloc_size(1)]]
inline void *mem_alloc(size_t len)
{
    return calloc(1, len);
}

[[nodiscard, gnu::alloc_size(3)]]
inline void *mem_realloc(void *ptr, size_t old, size_t new)
{
    ptr = realloc(ptr, new);
    if (likely(ptr && new > old)) memset(ptr + old, 0, new - old);
    return ptr;
}


#define mem_array_alloc_t(elem, count) \
    ({ mem_array_alloc(sizeof(elem), (count)); })
#define mem_array_realloc_t(ptr, old, new) \
    ({ mem_array_realloc(ptr, sizeof(*ptr), (old), (new)); })

#define mem_array_len_grow_impl(_ptr, init, uptr, uold) \
    ({                                                  \
        typeof(_ptr) uptr = (_ptr);                     \
        typeof(*uptr) uold = *uptr;                     \
        *uptr = uold ? uold * 2 : (init);               \
        uold;                                           \
    })
#define mem_array_len_grow(_ptr, init) \
    mem_array_len_grow_impl((_ptr), (init), locus_unique(ptr), locus_unique(old))

[[nodiscard, gnu::malloc, gnu::alloc_size(2, 1)]]
inline void *mem_array_alloc(size_t elem, size_t count)
{
    size_t len = 0;
    if (unlikely(ckd_mul(&len, count, elem))) abort();
    return calloc(1, len);
}

[[nodiscard, gnu::alloc_size(4, 2)]]
inline void *mem_array_realloc(void *ptr, size_t elem, size_t old, size_t new)
{
    size_t len = 0;
    if (unlikely(ckd_mul(&len, new, elem))) abort();

    ptr = realloc(ptr, len);
    if (likely(ptr && new > old))
        memset(ptr + (old * elem), 0, (new - old) * elem);
    return ptr;
}


#define mem_struct_alloc_t(ptr, elem, count) \
    ({ mem_struct_alloc(sizeof(*ptr), sizeof(elem), (count)); })
#define mem_struct_realloc_t(ptr, elem, old, new) \
    ({ mem_struct_realloc((ptr), sizeof(*ptr), sizeof(elem), (old), (new)); })

[[nodiscard, gnu::malloc]]
inline void *mem_struct_alloc(size_t head, size_t elem, size_t count)
{
    size_t len = 0;
    if (unlikely(ckd_mul(&len, count, elem) || ckd_add(&len, head, len)))
        abort();
    return calloc(1, len);
}

[[nodiscard]]
inline void *mem_struct_realloc(
        void *ptr, size_t head, size_t elem, size_t old, size_t new)
{
    size_t len = 0;
    if (unlikely(ckd_mul(&len, new, elem) || ckd_add(&len, head, len)))
        abort();

    ptr = realloc(ptr, len);
    if (likely(ptr && new > old))
        memset(ptr + head + (old * elem), 0, (new - old) * elem);
    return ptr;
}


// -----------------------------------------------------------------------------
// log
// -----------------------------------------------------------------------------

#define dbg(_str_)                                                      \
    do {                                                                \
        fprintf(stderr, "%s:%u: " _str_ "\n", __FILE__, __LINE__);      \
    } while (false)

#define dbgf(_fmt_, ...)                                                \
    do {                                                                \
        fprintf(stderr, "%s:%u: " _fmt_ "\n", __FILE__, __LINE__, __VA_ARGS__); \
    } while (false)


