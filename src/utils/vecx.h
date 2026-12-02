/* vecx.h
   Rémi Attab (remi.attab@gmail.com), 02 Aug 2021
   FreeBSD-style copyright and disclaimer apply
*/

#ifndef vecx_type
# error "vecx_type must be declared when including vecx.h"
#endif

#ifndef vecx_name
# error "vecx_name must be declared when including vecx.h"
#endif

#define vecx_fn_concat(prefix, suffix) prefix ## _ ## suffix
#define vecx_fn_eval(prefix, suffix) vecx_fn_concat(prefix, suffix)
#define vecx_fn(name) vecx_fn_eval(vecx_name, name)


// -----------------------------------------------------------------------------
// vecx
// -----------------------------------------------------------------------------

struct [[gnu::packed]] vecx_name
{
    uint32_t len, cap;
    vecx_type vals[];
};

[[gnu::always_inline]] static inline
void vecx_fn(free) (struct vecx_name *vec) { mem_free(vec); }

[[gnu::always_inline]] static inline
size_t vecx_fn(len) (const struct vecx_name *vec) { return vec ? vec->len : 0; }

[[gnu::always_inline]] static inline
size_t vecx_fn(cap) (const struct vecx_name *vec) { return vec ? vec->cap : 0; }


// -----------------------------------------------------------------------------
// ops
// -----------------------------------------------------------------------------

[[nodiscard, gnu::malloc, gnu::always_inline]] static inline
struct vecx_name *vecx_fn(alloc) (size_t size)
{
    assert(size <= UINT32_MAX);
    struct vecx_name *vec = mem_struct_alloc_t(vec, vec->vals[0], size);
    vec->cap = size;
    return vec;
}

[[nodiscard, gnu::always_inline]] static inline
struct vecx_name *vecx_fn(grow) (struct vecx_name *vec, size_t size)
{
    if (!vec) return vecx_fn(alloc)(size);
    if (size <= vec->cap) return vec;

    assert(size <= UINT32_MAX);
    vec = mem_struct_realloc_t(vec, vec->vals[0], vec->cap, size);
    vec->cap = size;
    return vec;
}

[[nodiscard, gnu::always_inline]] static inline
struct vecx_name *vecx_fn(append) (struct vecx_name *vec, vecx_type val)
{
    if (unlikely(!vec)) vec = vecx_fn(alloc)(1);
    else if (unlikely(vec->len == vec->cap))
        vec = vecx_fn(grow)(vec, vec->cap ? (size_t) vec->cap * 2 : 1);

    vec->vals[vec->len] = val;
    vec->len++;
    return vec;
}

[[nodiscard, gnu::always_inline]] static inline
struct vecx_name *vecx_fn(clone) (const struct vecx_name *old)
{
    if (!old) return nullptr;
    struct vecx_name *new = vecx_fn(alloc)(old->cap);
    memcpy(new, old, sizeof(*old) + old->len * sizeof(old->vals[0]));
    return new;
}

#ifdef vecx_eq

// -----------------------------------------------------------------------------
// eq
// -----------------------------------------------------------------------------

[[gnu::always_inline]] static inline
bool vecx_fn(eq) (const struct vecx_name *lhs, const struct vecx_name *rhs)
{
    if (lhs == rhs) return true;
    size_t len = vecx_fn(len)(lhs);
    if (len != vecx_fn(len)(rhs)) return false;

    for (size_t i = 0; i < len; ++i)
        if (lhs->vals[i] != rhs->vals[i]) return false;
    return true;
}

#endif

#if defined(vecx_sort) || defined(vecx_sort_fn)

// -----------------------------------------------------------------------------
// sort
// -----------------------------------------------------------------------------

#endif

#ifdef vecx_sort

static inline int vecx_fn(sort_cmp) (const void *l, const void *r)
{
    vecx_type lhs = *((const vecx_type *) l);
    vecx_type rhs = *((const vecx_type *) r);
    return lhs == rhs ? 0 : (lhs < rhs ? -1 : 1);
}

[[gnu::always_inline]] static inline
void vecx_fn(sort) (struct vecx_name *vec)
{
    if (!vec || vec->len <= 1) return;
    qsort(vec->vals, vec->len, sizeof(vec->vals[0]), vecx_fn(sort_cmp));
}

#endif

#ifdef vecx_sort_fn

[[gnu::always_inline]] static inline
void vecx_fn(sort_fn) (
        struct vecx_name *vec,
        int (*fn) (const void *, const void *, void *),
        void *ctx)
{
    if (!vec || vec->len <= 1) return;
    qsort_r(vec->vals, vec->len, sizeof(vec->vals[0]), fn, ctx);
}

#endif


// -----------------------------------------------------------------------------
// footer
// -----------------------------------------------------------------------------

#undef vecx_fn_concat
#undef vecx_fn_eval
#undef vecx_fn

#undef vecx_sort_fn
#undef vecx_sort
#undef vecx_eq
#undef vecx_type
#undef vecx_name
