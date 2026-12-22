/* arr.h
   Rémi Attab (remi.attab@gmail.com), 01 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// arr
// -----------------------------------------------------------------------------

constexpr size_t arr_init_cap = 8;

[[nodiscard]] void *arr_raw_reserve(
        void *data, size_t *cap, size_t elem, size_t need, size_t floor);
[[nodiscard]] void *arr_raw_grow(
        void *data, size_t len, size_t *cap, size_t elem, size_t extra, size_t floor);
size_t arr_raw_unique(
        void *data, size_t len, size_t elem,
        int (*cmp)(const void *, const void *));
void arr_raw_reverse(void *data, size_t len, size_t elem);
void arr_raw_erase(
        void *data, size_t len, size_t elem, size_t off, size_t count);

[[nodiscard]] inline bool arr_raw_aliases(
        const void *data, size_t cap, size_t elem, const void *ptr)
{
    if (!data || !cap || !elem || !ptr) return false;
    uintptr_t base = (uintptr_t) data;
    uintptr_t addr = (uintptr_t) ptr;
    return addr >= base && (addr - base) / elem < cap;
}

inline void arr_cleanup(void *raw)
{
    assert(raw);
    struct { void *v; size_t len, cap; } empty = {0};
    void *v = nullptr;
    memcpy(&v, raw, sizeof(v));
    mem_free(v);
    memcpy(raw, &empty, sizeof(empty));
}


// -----------------------------------------------------------------------------
// macros
// -----------------------------------------------------------------------------

#define arr(T) struct { T *v; size_t len, cap; }
typedef arr(uint8_t) u8_arr;

#define arr_empty(_a) ((_a)->len == 0)

#define arr_clear(_a)                           \
    do {                                        \
        (_a)->len = 0;                          \
    } while (false)

#define arr_trunc_impl(_a, _len, ua, ulen)      \
    do {                                        \
        typeof(_a) ua = (_a);                   \
        size_t ulen = (_len);                   \
        if (ulen < ua->len) ua->len = ulen;     \
    } while (false)
#define arr_trunc(_a, _len) \
    arr_trunc_impl((_a), (_len), locus_unique(a), locus_unique(len))

#define arr_free_impl(_a, ua)                   \
    do {                                        \
        typeof(_a) ua = (_a);                   \
        mem_free(ua->v);                        \
        *ua = (typeof(*ua)) {0};                \
    } while (false)
#define arr_free(_a) \
    arr_free_impl((_a), locus_unique(a))

#define arr_reserve_impl(_a, _cap, ua, ucap)                            \
    do {                                                                \
        typeof(_a) ua = (_a);                                           \
        size_t ucap = (_cap);                                           \
        static_assert(alignof(typeof(*ua->v)) <= alignof(max_align_t)); \
        if (unlikely(ucap > ua->cap)) {                                 \
            ua->v = arr_raw_reserve(                                    \
                    ua->v, &ua->cap, sizeof(*ua->v), ucap, 0);          \
        }                                                               \
    } while (false)
#define arr_reserve(_a, _cap) \
    arr_reserve_impl((_a), (_cap), locus_unique(a), locus_unique(cap))

#define arr_grow_impl(_a, _extra, ua, uextra)                           \
    ({                                                                  \
        typeof(_a) ua = (_a);                                           \
        size_t uextra = (_extra);                                       \
        static_assert(alignof(typeof(*ua->v)) <= alignof(max_align_t)); \
        assert(ua->len <= ua->cap);                                     \
        if (unlikely(uextra > ua->cap - ua->len)) {                     \
            ua->v = arr_raw_grow(                                       \
                    ua->v, ua->len, &ua->cap, sizeof(*ua->v),           \
                    uextra, arr_init_cap);                              \
        }                                                               \
        ua->v ? ua->v + ua->len : nullptr;                              \
    })
#define arr_grow(_a, _extra) \
    arr_grow_impl((_a), (_extra), locus_unique(a), locus_unique(extra))

#define arr_add_impl(_a, ua, uslot)             \
    ({                                          \
        typeof(_a) ua = (_a);                   \
        typeof(ua->v) uslot = arr_grow(ua, 1);  \
        assert(uslot);                          \
        ua->len++;                              \
        uslot;                                  \
    })
#define arr_add(_a) \
    arr_add_impl((_a), locus_unique(a), locus_unique(slot))

#define arr_push_impl(_a, ua, uval, uslot, ...) \
    ({                                          \
        typeof(_a) ua = (_a);                   \
        typeof(*ua->v) uval = __VA_ARGS__;      \
        typeof(ua->v) uslot = arr_add(ua);      \
        *uslot = uval;                          \
        uslot;                                  \
    })
#define arr_push(_a, ...) \
    arr_push_impl((_a), locus_unique(a), locus_unique(val), locus_unique(slot), __VA_ARGS__)

#define arr_insert_impl(_a, _ix, ua, uix, uval, ...)                    \
    ({                                                                  \
        typeof(_a) ua = (_a);                                           \
        size_t uix = (_ix);                                             \
        typeof(*ua->v) uval = __VA_ARGS__;                              \
        assert(uix <= ua->len);                                         \
        (void) arr_grow(ua, 1);                                         \
        if (uix < ua->len) {                                            \
            memmove(&ua->v[uix + 1], &ua->v[uix],                       \
                    (ua->len - uix) * sizeof(uval));                    \
        }                                                               \
        ua->v[uix] = uval;                                              \
        ua->len++;                                                      \
        &ua->v[uix];                                                    \
    })
#define arr_insert(_a, _ix, ...)                                        \
    arr_insert_impl(                                                    \
            (_a), (_ix),                                                \
            locus_unique(a), locus_unique(ix), locus_unique(val),       \
            __VA_ARGS__)

#define arr_move_impl(_a, _from, _to, ua, ufrom, uto, utmp)             \
    do {                                                                \
        typeof(_a) ua = (_a);                                           \
        size_t ufrom = (_from);                                         \
        size_t uto = (_to);                                             \
        assert(ufrom < ua->len && uto < ua->len);                       \
        if (ufrom == uto) break;                                        \
        typeof(*ua->v) utmp = ua->v[ufrom];                             \
        if (ufrom < uto) {                                              \
            memmove(&ua->v[ufrom], &ua->v[ufrom + 1],                   \
                    (uto - ufrom) * sizeof(utmp));                      \
        }                                                               \
        else {                                                          \
            memmove(&ua->v[uto + 1], &ua->v[uto],                       \
                    (ufrom - uto) * sizeof(utmp));                      \
        }                                                               \
        ua->v[uto] = utmp;                                              \
    } while (false)
#define arr_move(_a, _from, _to)                                        \
    arr_move_impl(                                                      \
            (_a), (_from), (_to),                                       \
            locus_unique(a), locus_unique(from), locus_unique(to), locus_unique(tmp))

#define arr_append_impl(_a, _src, _n, ua, usrc, un, udst)               \
    ({                                                                  \
        typeof(_a) ua = (_a);                                           \
        const typeof(*ua->v) *usrc = (_src);                            \
        size_t un = (_n);                                               \
        assert(!un || (usrc && !arr_raw_aliases(                        \
                ua->v, ua->cap, sizeof(*ua->v), usrc)));                \
        typeof(ua->v) udst = arr_grow(ua, un);                          \
        if (un) {                                                       \
            assert(udst);                                               \
            memcpy(udst, usrc, un * sizeof(*ua->v));                    \
            ua->len += un;                                              \
        }                                                               \
        udst;                                                           \
    })
#define arr_append(_a, _src, _n)                                                \
    arr_append_impl(                                                            \
            (_a), (_src), (_n),                                                 \
            locus_unique(a), locus_unique(src), locus_unique(n), locus_unique(dst))

#define arr_pop_impl(_a, ua)                    \
    ({                                          \
        typeof(_a) ua = (_a);                   \
        assert(ua->len);                        \
        ua->v[--ua->len];                       \
    })
#define arr_pop(_a) \
    arr_pop_impl((_a), locus_unique(a))

#define arr_last_impl(_a, ua)                       \
    ({                                              \
        typeof(_a) ua = (_a);                       \
        ua->len ? &ua->v[ua->len - 1] : nullptr;    \
    })
#define arr_last(_a) \
    arr_last_impl((_a), locus_unique(a))

#define arr_at_impl(_a, _ix, ua, uix)           \
    ({                                          \
        typeof(_a) ua = (_a);                   \
        size_t uix = (_ix);                     \
        assert(uix < ua->len);                  \
        &ua->v[uix];                            \
    })
#define arr_at(_a, _ix) \
    arr_at_impl((_a), (_ix), locus_unique(a), locus_unique(ix))

#define arr_end_impl(_a, ua)                    \
    ({                                          \
        typeof(_a) ua = (_a);                   \
        ua->v ? ua->v + ua->len : nullptr;      \
    })
#define arr_end(_a) \
    arr_end_impl((_a), locus_unique(a))

#define arr_sort_impl(_a, _cmp, ua, ucmp)                       \
    do {                                                        \
        typeof(_a) ua = (_a);                                   \
        int (*ucmp)(const void *, const void *) = (_cmp);       \
        if (ua->len > 1) qsort(ua->v, ua->len, sizeof(*ua->v), ucmp); \
    } while (false)
#define arr_sort(_a, _cmp) \
    arr_sort_impl((_a), (_cmp), locus_unique(a), locus_unique(cmp))

#define arr_sort_r_impl(_a, _cmp, _ctx, ua, ucmp, uctx)         \
    do {                                                        \
        typeof(_a) ua = (_a);                                   \
        int (*ucmp)(const void *, const void *, void *) = (_cmp); \
        void *uctx = (_ctx);                                    \
        if (ua->len > 1) qsort_r(ua->v, ua->len, sizeof(*ua->v), ucmp, uctx); \
    } while (false)
#define arr_sort_r(_a, _cmp, _ctx) \
    arr_sort_r_impl((_a), (_cmp), (_ctx), locus_unique(a), locus_unique(cmp), locus_unique(ctx))

// Compacts consecutive equal elements (cmp(a, b) == 0) in a sorted arr in-place.
#define arr_unique_impl(_a, _cmp, ua, ucmp)                     \
    do {                                                        \
        typeof(_a) ua = (_a);                                   \
        int (*ucmp)(const void *, const void *) = (_cmp);       \
        ua->len = arr_raw_unique(ua->v, ua->len, sizeof(*ua->v), ucmp); \
    } while (false)
#define arr_unique(_a, _cmp) \
    arr_unique_impl((_a), (_cmp), locus_unique(a), locus_unique(cmp))

#define arr_reverse_slice_impl(_a, _off, _len, ua, uoff, ulen)          \
    do {                                                                \
        typeof(_a) ua = (_a);                                           \
        size_t uoff = (_off);                                           \
        size_t ulen = (_len);                                           \
        assert(uoff <= ua->len && ulen <= ua->len - uoff);              \
        if (ulen > 1) arr_raw_reverse(ua->v + uoff, ulen, sizeof(*ua->v)); \
    } while (false)
#define arr_reverse_slice(_a, _off, _len)                               \
    arr_reverse_slice_impl(                                             \
            (_a), (_off), (_len),                                       \
            locus_unique(a), locus_unique(off), locus_unique(len))

#define arr_reverse_impl(_a, ua)                                        \
    do {                                                                \
        typeof(_a) ua = (_a);                                           \
        if (ua->len > 1) arr_raw_reverse(ua->v, ua->len, sizeof(*ua->v)); \
    } while (false)
#define arr_reverse(_a) \
    arr_reverse_impl((_a), locus_unique(a))

#define arr_resize_impl(_a, _len, ua, ulen)                             \
    do {                                                                \
        typeof(_a) ua = (_a);                                           \
        size_t ulen = (_len);                                           \
        if (ulen > ua->len) {                                           \
            arr_reserve(ua, ulen);                                      \
            assert(ua->v);                                              \
            memset(ua->v + ua->len, 0, (ulen - ua->len) * sizeof(*ua->v)); \
        }                                                               \
        ua->len = ulen;                                                 \
    } while (false)
#define arr_resize(_a, _len) \
    arr_resize_impl((_a), (_len), locus_unique(a), locus_unique(len))

#define arr_erase_slice_impl(_a, _off, _len, ua, uoff, ulen)            \
    do {                                                                \
        typeof(_a) ua = (_a);                                           \
        size_t uoff = (_off);                                           \
        size_t ulen = (_len);                                           \
        arr_raw_erase(ua->v, ua->len, sizeof(*ua->v), uoff, ulen);      \
        ua->len -= ulen;                                                \
    } while (false)
#define arr_erase_slice(_a, _off, _len)                                 \
    arr_erase_slice_impl(                                               \
            (_a), (_off), (_len),                                       \
            locus_unique(a), locus_unique(off), locus_unique(len))

#define arr_erase(_a, _ix) arr_erase_slice((_a), (_ix), 1)

#define arr_copy_impl(_dst, _src, udst, usrc)                           \
    do {                                                                \
        typeof(_dst) udst = (_dst);                                     \
        typeof(_src) usrc = (_src);                                     \
        if (unlikely((const void *) udst == (const void *) usrc)) break;\
        udst->len = 0;                                                  \
        (void) arr_append(udst, usrc->v, usrc->len);                    \
    } while (false)
#define arr_copy(_dst, _src) \
    arr_copy_impl((_dst), (_src), locus_unique(dst), locus_unique(src))
