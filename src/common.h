/* common.h
   Rémi Attab (remi.attab@gmail.com), 04 Sep 2017
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once

#include <float.h>
#include <math.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <limits.h>
#include <stdbit.h>
#include <stdckdint.h>
#include <endian.h>
#include <linux/limits.h>


// -----------------------------------------------------------------------------
// compiler
// -----------------------------------------------------------------------------

#define likely(x)    __builtin_expect(x, 1)
#define unlikely(x)  __builtin_expect(x, 0)

#define locus_atomic _Atomic
#define locus_alloc(free_fn) [[nodiscard, gnu::malloc(free_fn, 1)]]
#define locus_cleanup(fn) [[gnu::cleanup(fn)]]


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
        typeof(_ptr) uptr = (_ptr);                   \
        typeof_unqual(*uptr) uval = (_val);           \
        typeof_unqual(*uptr) utmp = *uptr;            \
        *uptr = uval;                                 \
        utmp;                                         \
    })
#define locus_xchg(_ptr, _val) \
    locus_xchg_impl((_ptr), (_val), locus_unique(ptr), locus_unique(val), locus_unique(tmp))


// -----------------------------------------------------------------------------
// endian
// -----------------------------------------------------------------------------

inline uint32_t read_u32_le(const void *p)
{
    uint32_t v = 0;
    memcpy(&v, p, sizeof(v));
    return le32toh(v);
}

inline uint64_t read_u64_le(const void *p)
{
    uint64_t v = 0;
    memcpy(&v, p, sizeof(v));
    return le64toh(v);
}

inline uint32_t read_u32_be(const void *p)
{
    uint32_t v = 0;
    memcpy(&v, p, sizeof(v));
    return be32toh(v);
}

inline uint64_t read_u64_be(const void *p)
{
    uint64_t v = 0;
    memcpy(&v, p, sizeof(v));
    return be64toh(v);
}


// -----------------------------------------------------------------------------
// float
// -----------------------------------------------------------------------------

inline bool f32_is_pos(float x)
{
    return x > 0.0f && isfinite(x);
}

inline bool f64_is_pos(double x)
{
    return x > 0.0 && isfinite(x);
}

inline float f32_finite_or(float x, float fallback)
{
    return isfinite(x) ? x : fallback;
}

inline double f64_finite_or(double x, double fallback)
{
    return isfinite(x) ? x : fallback;
}

inline float f32_pos_or(float x, float fallback)
{
    return f32_is_pos(x) ? x : fallback;
}

inline double f64_pos_or(double x, double fallback)
{
    return f64_is_pos(x) ? x : fallback;
}

inline bool f64_near_rel(double a, double b, double rel)
{
    return fabs(a - b) <= rel * fmax(1.0, fmax(fabs(a), fabs(b)));
}

inline bool f64_all_finite_n(const double *vals, size_t n)
{
    for (size_t i = 0; i < n; ++i)
        if (!isfinite(vals[i])) return false;
    return true;
}

#define f64_all_finite_impl(uarr, ...)            \
    ({                                            \
        const double uarr[] = { __VA_ARGS__ };    \
        f64_all_finite_n(uarr, array_len(uarr));  \
    })
#define f64_all_finite(...) \
    f64_all_finite_impl(locus_unique(arr), __VA_ARGS__)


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

bool locus_verbose(void);
void locus_set_verbose(bool verbose);

#define dbg(_str_)                                                      \
    do {                                                                \
        if (locus_verbose())                                            \
            fprintf(stderr, "%s:%u: " _str_ "\n", __FILE__, __LINE__);  \
    } while (false)

#define dbgf(_fmt_, ...)                                                \
    do {                                                                \
        if (locus_verbose())                                            \
            fprintf(stderr, "%s:%u: " _fmt_ "\n", __FILE__, __LINE__, __VA_ARGS__); \
    } while (false)


