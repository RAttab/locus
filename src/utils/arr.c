/* arr.c
   Rémi Attab (remi.attab@gmail.com), 01 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// inline externs
// -----------------------------------------------------------------------------

extern inline bool arr_raw_aliases(
        const void *data, size_t cap, size_t elem, const void *ptr);
extern inline void arr_cleanup(void *raw);


// -----------------------------------------------------------------------------
// arr
// -----------------------------------------------------------------------------

static size_t arr_next_cap(size_t old, size_t need, size_t floor)
{
    assert(need > old);
    size_t doubled = floor;
    if (old && ckd_mul(&doubled, old, (size_t) 2)) return need;
    return locus_max(doubled, need);
}

void *arr_raw_reserve(
        void *data, size_t *cap, size_t elem, size_t need, size_t floor)
{
    assert(cap);
    assert(elem > 0);
    assert(data || !*cap);

    size_t old = *cap;
    if (likely(need <= old)) return data;

    size_t next = arr_next_cap(old, need, floor);
    void *ptr = mem_array_realloc(data, elem, old, next);
    if (unlikely(!ptr))
        failf_errno("arr_raw_reserve(%zu -> %zu x %zu)", old, next, elem);

    *cap = next;
    return ptr;
}

void *arr_raw_grow(
        void *data, size_t len, size_t *cap, size_t elem, size_t extra, size_t floor)
{
    assert(cap);
    assert(elem > 0);
    assert(data || !*cap);
    assert(len <= *cap);

    if (likely(extra <= *cap - len)) return data;

    size_t need = 0;
    if (unlikely(ckd_add(&need, len, extra)))
        failf("arr_raw_grow overflow: len=%zu extra=%zu", len, extra);

    return arr_raw_reserve(data, cap, elem, need, floor);
}
