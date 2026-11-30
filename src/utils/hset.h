/* hset.h
   Rémi Attab (remi.attab@gmail.com), 17 Aug 2021
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// hset
// -----------------------------------------------------------------------------

struct hset
{
    size_t len, cap;
    uint64_t set[];
};

void hset_free(struct hset *);
[[nodiscard, gnu::malloc(hset_free, 1)]] struct hset *hset_alloc(size_t len);
void hset_clear(struct hset *);
[[nodiscard, gnu::malloc(hset_free, 1)]] struct hset *hset_clone(const struct hset *);

#define hset_from_impl(vals, hs, idx, ...)                      \
    ({                                                          \
        const uint64_t vals[] = { __VA_ARGS__ };                \
        struct hset *hs = hset_alloc(array_len(vals));          \
        for (size_t idx = 0; idx < array_len(vals); ++idx)      \
            hs = hset_put(hs, vals[idx]);                       \
        hs;                                                     \
    })

#define hset_from(...)                                          \
    hset_from_impl(                                             \
            locus_unique(vals), locus_unique(hs),               \
            locus_unique(idx), __VA_ARGS__)

bool hset_test(const struct hset *, uint64_t key);
[[nodiscard]] struct hset *hset_put(struct hset *, uint64_t key);
[[nodiscard]] bool hset_del(struct hset *, uint64_t key);

typedef const uint64_t *hset_it;
hset_it hset_next(const struct hset *, hset_it);

bool hset_eq(const struct hset *, const struct hset *);
[[nodiscard, gnu::malloc(hset_free, 1)]] struct hset *hset_diff(const struct hset *, const struct hset *);
[[nodiscard, gnu::malloc(hset_free, 1)]] struct hset *hset_union(const struct hset *, const struct hset *);
[[nodiscard, gnu::malloc(hset_free, 1)]] struct hset *hset_intersect(const struct hset *, const struct hset *);

size_t hset_str(const struct hset *, char *str, size_t len);
