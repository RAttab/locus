/* bits.c
   Rémi Attab (remi.attab@gmail.com), 14 Sep 2022
   FreeBSD-style copyright and disclaimer apply
*/

#include "utils/bits.h"
#include "utils/hash.h"
#include "utils/save.h"


// -----------------------------------------------------------------------------
// extern
// -----------------------------------------------------------------------------

extern size_t u64_pop(uint64_t);
extern size_t u32_clz(uint32_t);
extern size_t u64_clz(uint64_t);
extern size_t u64_log2(uint64_t);
extern size_t u64_ctz(uint64_t);

extern uint32_t u64_top(uint64_t);
extern uint32_t u64_bot(uint64_t);
extern int64_t i64_ceil_div(int64_t, int64_t);
extern uint64_t u64_ceil_div(uint64_t, uint64_t);
extern int64_t i64_clamp(int64_t, int64_t, int64_t);
extern size_t align_cache(size_t);
extern uint8_t u8_saturate_add(uint64_t, uint64_t);
extern uint16_t u16_saturate_add(uint64_t, uint64_t);
extern uint32_t u32_saturate_add(uint64_t, uint64_t);

extern bool bits_inline(const struct bits *);
extern uint64_t *bits_array(struct bits *);
extern const uint64_t *bits_array_c(const struct bits *);
extern void bits_init(struct bits *);
extern void bits_free(struct bits *);
extern void bits_reset(struct bits *);
extern void bits_clear(struct bits *);
extern void bits_copy(struct bits *, const struct bits *);
extern bool bits_test(const struct bits *, size_t);
extern bool bits_has(const struct bits *, size_t);
extern void bits_set(struct bits *, size_t);
extern void bits_put(struct bits *, size_t);
extern void bits_unset(struct bits *, size_t);
extern void bits_del(struct bits *, size_t);
extern void bits_flip(struct bits *);
extern size_t bits_count(const struct bits *);
extern bool bits_eq(const struct bits *, const struct bits *);
extern void bits_intersect(struct bits *, const struct bits *);
extern void bits_minus(struct bits *, const struct bits *);
extern bool bits_contains(const struct bits *, const struct bits *);
extern size_t bits_msb(const struct bits *);
extern size_t bits_next(const struct bits *, size_t);


// -----------------------------------------------------------------------------
// bits
// -----------------------------------------------------------------------------

void bits_grow(struct bits *bits, size_t len)
{
    if (likely(len < bits->len)) return;
    if (likely(len <= 64)) { bits->len = len; return; }

    size_t new = u64_ceil_div(len, 64);
    size_t old = u64_ceil_div(bits->len, 64);
    if (likely(new <= old)) { bits->len = len; return; }

    if (!bits_inline(bits)) {
        bits->len = len;
        bits->bits = (uintptr_t) mem_array_realloc_t(bits_array(bits), old, new);
    }
    else {
        uint64_t copy = bits->bits;
        bits->bits = (uintptr_t) mem_array_alloc_t(bits->bits, new);

        bits->len = len;
        bits_array(bits)[0] = copy;
    }
}

bool bits_load(struct bits *bits, struct save *save)
{
    if (!save_read_magic(save, save_magic_bits)) goto fail;

    typeof(bits->len) len = 0;
    if (save_read(save, &len, sizeof(len)) != sizeof(len)) goto fail;

    size_t words = u64_ceil_div(len, 64);
    size_t bytes = 0;
    if (ckd_mul(&bytes, words, sizeof(uint64_t))) goto fail;
    if (bytes > save_cap(save) - save_len(save)) goto fail;

    bits_reset(bits);
    bits_grow(bits, len);

    uint64_t *arr = bits_array(bits);
    uint64_t *end = arr + words;
    if (bytes && save_read(save, arr, bytes) != bytes) goto fail;

    size_t rem = len % 64;
    if (rem) end[-1] &= (1ULL << rem) - 1;

    if (!save_read_magic(save, save_magic_bits)) goto fail;
    return true;

  fail:
    bits_reset(bits);
    return false;
}

void bits_save(const struct bits *bits, struct save *save)
{
    save_write_magic(save, save_magic_bits);

    save_write_value(save, bits->len);

    const uint64_t *end = bits_array_c(bits) + u64_ceil_div(bits->len, 64);
    for (const uint64_t *it = bits_array_c(bits); it < end; ++it)
        save_write_value(save, *it);

    save_write_magic(save, save_magic_bits);
}

hash_val bits_hash(const struct bits *bits, hash_val hash)
{
    hash = hash_value(hash, bits->len);

    const uint64_t *end = bits_array_c(bits) + u64_ceil_div(bits->len, 64);
    for (const uint64_t *it = bits_array_c(bits); it < end; ++it)
        hash = hash_value(hash, *it);

    return hash;

}

size_t bits_dump(const struct bits *bits, char *start, size_t len)
{
    size_t pos = 0;
    int n = snprintf(start, len, "{ ");
    if (n > 0) pos += (size_t) n;

    for (size_t ix = bits_next(bits, 0);
         ix < bits->len; ix = bits_next(bits, ix + 1))
    {
        char *dst = pos < len ? start + pos : nullptr;
        size_t rem = pos < len ? len - pos : 0;
        n = snprintf(dst, rem, "%02zx ", ix);
        if (n > 0) pos += (size_t) n;
    }

    char *dst = pos < len ? start + pos : nullptr;
    size_t rem = pos < len ? len - pos : 0;
    n = snprintf(dst, rem, "}");
    if (n > 0) pos += (size_t) n;

    return pos;
}
