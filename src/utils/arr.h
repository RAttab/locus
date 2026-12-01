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
