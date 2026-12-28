/* hset.c
   Rémi Attab (remi.attab@gmail.com), 17 Aug 2021
   FreeBSD-style copyright and disclaimer apply
*/




// -----------------------------------------------------------------------------
// config
// -----------------------------------------------------------------------------

constexpr size_t hset_window = 8;


// -----------------------------------------------------------------------------
// hset
// -----------------------------------------------------------------------------

void hset_free(struct hset *hs)
{
    mem_free(hs);
}

static bool set_put(struct hset *set, size_t cap, uint64_t key)
{
    assert(key);
    uint64_t hash = hash_u64(key);

    for (size_t i = 0; i < hset_window; ++i) {
        uint64_t *bucket = &set->set[(hash + i) % cap];
        if (*bucket) continue;

        *bucket = key;
        return true;
    }

    return false;
}

static size_t hset_double_cap(size_t cap)
{
    size_t next = 0;
    if (unlikely(ckd_mul(&next, cap, (size_t) 2)))
        failf("hset capacity overflow: cap=%zu", cap);
    return next;
}

static struct hset *hset_resize(struct hset *hs, size_t cap)
{
    if (hs && cap <= hs->cap) return hs;

    size_t new_cap = hset_window;
    if (hs && hs->cap > hset_window) new_cap = hs->cap;
    while (new_cap < cap) new_cap = hset_double_cap(new_cap);

    struct hset *new = mem_struct_alloc_t(new, new->set[0], new_cap);
    new->cap = new_cap;
    if (!hs) return new;

    new->len = hs->len;
    for (uint64_t *it = hs->set; it < hs->set + hs->cap; it++) {
        if (!*it) continue;
        if (!set_put(new, new_cap, *it)) {
            mem_free(new);
            return hset_resize(hs, hset_double_cap(new_cap));
        }
    }

    mem_free(hs);
    return new;
}

struct hset *hset_alloc(size_t len)
{
    return hset_resize(nullptr, hset_double_cap(len));
}

void hset_clear(struct hset *set)
{
    if (!set) return;

    memset(set->set, 0, set->cap * sizeof(set->set[0]));
    set->len = 0;
}

struct hset *hset_clone(const struct hset *src)
{
    if (!src) return nullptr;

    struct hset *dst = mem_struct_alloc_t(dst, dst->set[0], src->cap);
    memcpy(dst, src, sizeof(*dst) + src->cap * sizeof(dst->set[0]));
    return dst;
}


// -----------------------------------------------------------------------------
// ops
// -----------------------------------------------------------------------------


bool hset_test(const struct hset *hs, uint64_t key)
{
    assert(key);
    if (!hs) return false;

    const uint64_t hash = hash_u64(key);
    for (size_t i = 0; i < hset_window; ++i) {
        const uint64_t *bucket = &hs->set[(hash + i) % hs->cap];
        if (*bucket == key) return true;
    }

    return false;
}


struct hset *hset_put(struct hset *hs, uint64_t key)
{
    assert(key);
    if (!hs) hs = hset_resize(hs, hset_window);

    const uint64_t hash = hash_u64(key);
    uint64_t *empty = nullptr;

    for (size_t i = 0; i < hset_window; ++i) {
        uint64_t *bucket = &hs->set[(hash + i) % hs->cap];
        if (*bucket == key) return hs;
        if (!*bucket && !empty) empty = bucket;
    }

    if (empty) {
        *empty = key;
        hs->len++;
        return hs;
    }

    return hset_put(hset_resize(hs, hset_double_cap(hs->cap)), key);
}


bool hset_del(struct hset *hs, uint64_t key)
{
    assert(key);
    if (!hs) return false;

    const uint64_t hash = hash_u64(key);
    for (size_t i = 0; i < hset_window; ++i) {
        uint64_t *bucket = &hs->set[(hash + i) % hs->cap];
        if (*bucket != key) continue;

        hs->len--;
        *bucket = 0;
        return true;
    }

    return false;
}


const uint64_t *hset_next(const struct hset *hs, const uint64_t *it)
{
    if (!hs) return nullptr;

    size_t i = 0;
    if (it) i = (it - hs->set) + 1;

    for (; i < hs->cap; ++i) {
        it = &hs->set[i];
        if (*it) return it;
    }

    return nullptr;
}


// -----------------------------------------------------------------------------
// math
// -----------------------------------------------------------------------------

bool hset_eq(const struct hset *lhs, const struct hset *rhs)
{
    size_t lhs_len = lhs ? lhs->len : 0;
    size_t rhs_len = rhs ? rhs->len : 0;
    if (lhs_len != rhs_len) return false;
    if (!lhs_len) return true;

    for (hset_it it = hset_next(lhs, nullptr); it; it = hset_next(lhs, it))
        if (!hset_test(rhs, *it)) return false;

    return true;
}

struct hset *hset_diff(const struct hset *lhs, const struct hset *rhs)
{
    struct hset *ret = nullptr;
    for (hset_it it = hset_next(lhs, nullptr); it; it = hset_next(lhs, it)) {
        if (!hset_test(rhs, *it)) ret = hset_put(ret, *it);
    }
    return ret;
}

struct hset *hset_union(const struct hset *lhs, const struct hset *rhs)
{
    struct hset *ret = hset_clone(lhs);
    for (hset_it it = hset_next(rhs, nullptr); it; it = hset_next(rhs, it))
        ret = hset_put(ret, *it);
    return ret;

}

struct hset *hset_intersect(const struct hset *lhs, const struct hset *rhs)
{
    struct hset *ret = nullptr;
    for (hset_it it = hset_next(lhs, nullptr); it; it = hset_next(lhs, it)) {
        if (hset_test(rhs, *it)) ret = hset_put(ret, *it);
    }
    return ret;
}


// -----------------------------------------------------------------------------
// misc
// -----------------------------------------------------------------------------

size_t hset_str(const struct hset *hs, char *str, size_t len)
{
    size_t pos = 0;
    int n = snprintf(str, len, "{ ");
    if (n > 0) pos += (size_t) n;

    for (hset_it it = hset_next(hs, nullptr); it; it = hset_next(hs, it)) {
        char *dst = pos < len ? str + pos : nullptr;
        size_t rem = pos < len ? len - pos : 0;
        n = snprintf(dst, rem, "%lx ", *it);
        if (n > 0) pos += (size_t) n;
    }

    char *dst = pos < len ? str + pos : nullptr;
    size_t rem = pos < len ? len - pos : 0;
    n = snprintf(dst, rem, "}");
    if (n > 0) pos += (size_t) n;

    return pos;
}
