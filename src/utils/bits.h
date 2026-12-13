/* bits.h
   Rémi Attab (remi.attab@gmail.com), 29 Nov 2020
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// bitops
// -----------------------------------------------------------------------------

inline size_t u64_pop(uint64_t x) { return stdc_count_ones(x); }

inline size_t u32_clz(uint32_t x) { return stdc_leading_zeros(x); }
inline size_t u64_clz(uint64_t x) { return stdc_leading_zeros(x); }
inline size_t u64_log2(uint64_t x) { return likely(x) ? stdc_bit_width(x) - 1 : 0; }

inline size_t u64_ctz(uint64_t x) { return stdc_trailing_zeros(x); }


// -----------------------------------------------------------------------------
// math
// -----------------------------------------------------------------------------

constexpr double f64_pi = 3.1415926535897932384626433;
constexpr float f32_pi = 3.1415926535897932384626433F;

inline uint32_t u64_top(uint64_t x) { return x >> 32; }
inline uint32_t u64_bot(uint64_t x) { return x << 32 >> 32; }

inline int64_t i64_ceil_div(int64_t x, int64_t d)
{
    assert(d);
    assert(x != INT64_MIN || d != -1);

    int64_t q = x / d;
    int64_t r = x % d;
    return q + (r != 0 && ((x > 0) == (d > 0)));
}

inline uint64_t u64_ceil_div(uint64_t x, uint64_t d)
{
    assert(d);
    return x ? ((x - 1) / d) + 1 : 0;
}

inline int64_t i64_clamp(int64_t x, int64_t min, int64_t max)
{
    return locus_min(locus_max(x, min), max);
}

inline bool is_aligned(size_t val, size_t align)
{
    assert(stdc_has_single_bit(align));
    return (val & (align - 1U)) == 0;
}

inline bool is_aligned_ptr(const void *ptr, size_t align)
{
    return is_aligned((uintptr_t) ptr, align);
}

inline bool align_up(size_t val, size_t align, size_t *out)
{
    assert(stdc_has_single_bit(align));
    size_t rem = val & (align - 1U);
    size_t pad = rem ? (align - rem) : 0U;
    return !ckd_add(out, val, pad);
}

inline size_t align_cache(size_t sz)
{
    return sz ? ((((sz - 1) >> 6) + 1) << 6) : 0;
}

inline uint8_t u8_saturate_add(uint64_t val, uint64_t add)
{
    uint8_t out = 0;
    return ckd_add(&out, val, add) ? UINT8_MAX : out;
}

inline uint16_t u16_saturate_add(uint64_t val, uint64_t add)
{
    uint16_t out = 0;
    return ckd_add(&out, val, add) ? UINT16_MAX : out;
}

inline uint32_t u32_saturate_add(uint64_t val, uint64_t add)
{
    uint32_t out = 0;
    return ckd_add(&out, val, add) ? UINT32_MAX : out;
}

inline uint64_t u64_saturate_add(uint64_t val, uint64_t add)
{
    uint64_t out = 0;
    return ckd_add(&out, val, add) ? UINT64_MAX : out;
}


// -----------------------------------------------------------------------------
// bits
// -----------------------------------------------------------------------------

struct [[gnu::packed]] bits
{
    size_t len;
    uint64_t bits;
};

static_assert(sizeof(struct bits) == 16);


inline bool bits_inline(const struct bits *bits)
{
    return bits->len <= 64;
}

inline uint64_t *bits_array(struct bits *bits)
{
    return bits_inline(bits) ? &bits->bits : (uint64_t *) bits->bits;
}

inline const uint64_t *bits_array_c(const struct bits *bits)
{
    return bits_inline(bits) ? &bits->bits : (const uint64_t *) bits->bits;
}


inline void bits_init(struct bits *bits)
{
    bits->len = 0;
    bits->bits = 0;
}

inline void bits_free(struct bits *bits)
{
    if (!bits_inline(bits)) mem_free(bits_array(bits));
    bits->len = 0;
    bits->bits = 0;
}

void bits_grow(struct bits *, size_t);
hash_val bits_hash(const struct bits *, hash_val);

size_t bits_dump(const struct bits *bits, char *dst, size_t len);

inline void bits_clear(struct bits *bits)
{
    memset(bits_array(bits), 0, u64_ceil_div(bits->len, 64) * 8);
}

inline void bits_copy(struct bits *dst, const struct bits *src)
{
    if (unlikely(dst == src)) return;
    if (dst->len > src->len) bits_free(dst);
    bits_grow(dst, src->len);
    memcpy(bits_array(dst), bits_array_c(src), u64_ceil_div(src->len, 64) * 8);
}

inline bool bits_test(const struct bits *bits, size_t index)
{
    assert(index < bits->len);
    return bits_array_c(bits)[index / 64] & 1ULL << (index % 64);
}

inline bool bits_has(const struct bits *bits, size_t index)
{
    if (index >= bits->len) return false;
    return bits_array_c(bits)[index / 64] & 1ULL << (index % 64);
}

inline void bits_set(struct bits *bits, size_t index)
{
    assert(index < bits->len);
    bits_array(bits)[index / 64] |= 1ULL << (index % 64);
}

inline void bits_put(struct bits *bits, size_t index)
{
    if (unlikely(index >= bits->len)) bits_grow(bits, index + 1);
    bits_array(bits)[index / 64] |= 1ULL << (index % 64);
}

inline void bits_unset(struct bits *bits, size_t index)
{
    assert(index < bits->len);
    bits_array(bits)[index / 64] &= ~(1ULL << (index % 64));
}

inline void bits_del(struct bits *bits, size_t index)
{
    if (unlikely(index >= bits->len)) return;
    bits_array(bits)[index / 64] &= ~(1ULL << (index % 64));
}

inline void bits_flip(struct bits *bits)
{
    uint64_t *arr = bits_array(bits);
    uint64_t *end = arr + u64_ceil_div(bits->len, 64);
    for (uint64_t *it = arr; it < end; ++it)
        *it = ~*it;

    size_t rem = bits->len % 64;
    if (rem) end[-1] &= (1ULL << rem) - 1;
}

inline size_t bits_count(const struct bits *bits)
{
    size_t sum = 0;
    const uint64_t *it = bits_array_c(bits);
    const uint64_t *end = it + u64_ceil_div(bits->len, 64);
    for (; it < end; ++it) sum += u64_pop(*it);
    return sum;
}

inline bool bits_eq(const struct bits *lhs, const struct bits *rhs)
{
    const uint64_t *l = bits_array_c(lhs);
    const uint64_t *le = bits_array_c(lhs) + u64_ceil_div(lhs->len, 64);

    const uint64_t *r = bits_array_c(rhs);
    const uint64_t *re = bits_array_c(rhs) + u64_ceil_div(rhs->len, 64);

    for (; l < le && r < re; l++, r++)
        if (*l != *r) return false;
    for (; l < le; ++l) if (*l) return false;
    for (; r < re; ++r) if (*r) return false;
    return true;
}

inline void bits_intersect(struct bits *lhs, const struct bits *rhs)
{
    size_t min_words = u64_ceil_div(locus_min(lhs->len, rhs->len), 64);
    size_t lhs_words = u64_ceil_div(lhs->len, 64);
    uint64_t *dst = bits_array(lhs);
    const uint64_t *src = bits_array_c(rhs);

    for (size_t i = 0; i < min_words; ++i) dst[i] &= src[i];
    for (size_t i = min_words; i < lhs_words; ++i) dst[i] = 0;
}

inline void bits_minus(struct bits *lhs, const struct bits *rhs)
{
    size_t end = u64_ceil_div(locus_min(lhs->len, rhs->len), 64);
    for (size_t i = 0; i < end; ++i) {
        uint64_t *dst = bits_array(lhs) + i;
        *dst &= ~(*dst & bits_array_c(rhs)[i]);
    }
}

inline bool bits_contains(const struct bits *lhs, const struct bits *rhs)
{
    const uint64_t *l = bits_array_c(lhs);
    const uint64_t *r = bits_array_c(rhs);

    size_t len = u64_ceil_div(locus_min(lhs->len, rhs->len), 64);
    for (size_t i = 0; i < len; ++i, ++l, ++r)
        if ((*l & *r) != *r) return false;

    size_t max = u64_ceil_div(rhs->len, 64);
    for (size_t i = len; i < max; ++i, ++r)
        if (*r) return false;

    return true;
}

inline size_t bits_msb(const struct bits *bits)
{
    if (!bits->len) return 0;

    const uint64_t *arr = bits_array_c(bits);
    for (size_t i = u64_ceil_div(bits->len, 64); i-- > 0; ) {
        size_t ix = u64_clz(arr[i]);
        if (ix < 64) return (i * 64) + (63 - ix);
    }

    return bits->len;
}

inline size_t bits_next(const struct bits *bits, size_t start)
{
    assert(start <= bits->len);
    if (start == bits->len) return bits->len;

    uint64_t mask = ~((1ULL << (start % 64)) - 1);
    const uint64_t *it = bits_array_c(bits) + (start / 64);
    const uint64_t *end = bits_array_c(bits) + u64_ceil_div(bits->len, 64);

    for (size_t i = start / 64; it < end; i++, it++) {
        size_t bit = u64_ctz(*it & mask);
        if (bit < 64) return i * 64 + bit;
        mask = -1ULL;
    }

    return bits->len;
}
