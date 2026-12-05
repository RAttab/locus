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

size_t arr_raw_unique(
        void *data, size_t len, size_t elem,
        int (*cmp)(const void *, const void *))
{
    assert(elem > 0);
    assert(cmp);
    if (len < 2) return len;
    assert(data);

    uint8_t *bytes = data;
    size_t out = 1;
    for (size_t i = 1; i < len; ++i) {
        const uint8_t *prev = bytes + (out - 1) * elem;
        const uint8_t *cur = bytes + i * elem;
        if (cmp(prev, cur) != 0) {
            if (out != i) memcpy(bytes + out * elem, cur, elem);
            out++;
        }
    }
    return out;
}

void arr_raw_reverse(void *data, size_t len, size_t elem)
{
    assert(elem > 0);
    if (len < 2) return;
    assert(data);

    uint8_t tmp[256];
    uint8_t *bytes = data;
    for (size_t i = 0, j = len - 1; i < j; ++i, --j) {
        uint8_t *a = bytes + i * elem;
        uint8_t *b = bytes + j * elem;
        for (size_t off = 0; off < elem; ) {
            size_t chunk = locus_min(sizeof(tmp), elem - off);
            memcpy(tmp, a + off, chunk);
            memcpy(a + off, b + off, chunk);
            memcpy(b + off, tmp, chunk);
            off += chunk;
        }
    }
}

void arr_raw_erase(
        void *data, size_t len, size_t elem, size_t off, size_t count)
{
    assert(elem > 0);
    assert(off <= len && count <= len - off);
    if (!count) return;
    assert(data);

    size_t tail = len - (off + count);
    if (tail) {
        uint8_t *bytes = data;
        memmove(bytes + off * elem, bytes + (off + count) * elem, tail * elem);
    }
}
