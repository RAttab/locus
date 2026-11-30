/* save.c
   Rémi Attab (remi.attab@gmail.com), 01 Jul 2021
   FreeBSD-style copyright and disclaimer apply
*/

#include "utils/save.h"
#include "utils/str.h"
#include "utils/vec.h"
#include "utils/err.h"

// -----------------------------------------------------------------------------
// save
// -----------------------------------------------------------------------------

static constexpr uint64_t save_magic_top = 0xFF2E5355434F4CFF; // \xffLOCUS.\xff
static constexpr uint64_t save_magic_seal = 0xFF4C4F4355532EFF; // \xff.SUCOL\xff
static constexpr size_t save_chunks = 10 * sys_page_len;

typedef void (*save_grow_fn) (struct save *, size_t len);

struct save_prof
{
    size_t depth;
    struct { enum save_magic magic; size_t it; } stack[16];
    size_t bytes[save_magic_len];
};

struct save
{
    void *base, *end, *it;
    save_grow_fn grow;
    struct save_prof *prof;
};

static void save_free(struct save *save)
{
    mem_free(save->prof);
    save->prof = nullptr;
}

bool save_eof(struct save *save)
{
    return save_len(save) == save_cap(save);
}

size_t save_cap(struct save *save)
{
    return save->end - save->base;
}

size_t save_len(struct save *save)
{
    return save->it - save->base;
}

void *save_bytes(struct save *save)
{
    return save->base;
}


// -----------------------------------------------------------------------------
// implementations
// -----------------------------------------------------------------------------

#include "utils/save_mem.c"
#include "utils/save_file.c"


// -----------------------------------------------------------------------------
// read/write
// -----------------------------------------------------------------------------

size_t save_write(struct save *save, const void *src, size_t len)
{
    size_t avail = save->end - save->it;
    if (unlikely(len > avail)) {
        if (save->grow) save->grow(save, len);
        else len = avail;
    }
    if (unlikely(!len)) return 0;

    memcpy(save->it, src, len);
    save->it += len;
    return len;
}

size_t save_read(struct save *save, void *dst, size_t len)
{
    size_t avail = save->end - save->it;
    if (unlikely(len > avail)) len = avail;
    if (unlikely(!len)) return 0;

    assert(save_len(save) + len <= save_cap(save));
    memcpy(dst, save->it, len);
    save->it += len;
    return len;
}

size_t save_read_skip(struct save *save, size_t len)
{
    size_t avail = save->end - save->it;
    if (unlikely(len > avail)) len = avail;

    assert(save_len(save) + len <= save_cap(save));
    save->it += len;
    return len;
}

size_t save_copy(struct save *dst, struct save *src, size_t len)
{
    size_t avail = src->end - src->it;
    if (unlikely(len > avail)) len = avail;

    size_t bytes = save_write(dst, src->it, len);
    save_read_skip(src, bytes);
    return bytes;
}


void save_write_magic(struct save *save, enum save_magic value)
{
    save_write(save, &value, sizeof(value));

    if (unlikely(save->prof != nullptr)) {
        struct save_prof *prof = save->prof;
        const size_t it = save_len(save);

        if (prof->depth && prof->stack[prof->depth - 1].magic == value) {
            const size_t prev = prof->depth - 1;
            prof->bytes[value] += it - prof->stack[prev].it;
            prof->depth--;
        }
        else {
            assert(prof->depth < array_len(prof->stack));
            prof->stack[prof->depth].magic = value;
            prof->stack[prof->depth].it = it - 1;
            prof->depth++;
        }
    }
}

bool save_read_magic(struct save *save, enum save_magic exp)
{
    enum save_magic value = save_magic_nil;
    if (save_read(save, &value, sizeof(value)) != sizeof(value)) {
        errf("eof while reading magic %x", (unsigned) exp);
        return false;
    }
    if (likely(value == exp)) return true;

    errf("invalid magic %x != %x", (unsigned) value, (unsigned) exp);
    return false;
}


void save_write_htable(struct save *save, const struct htable *ht)
{
    save_write_magic(save, save_magic_htable);
    save_write_value(save, (uint64_t) ht->len);

    for (const struct htable_bucket *it = htable_next(ht, nullptr);
         it; it = htable_next(ht, it))
    {
        save_write_value(save, it->key);
        save_write_value(save, it->value);
    }

    save_write_magic(save, save_magic_htable);
}

bool save_read_htable(struct save *save, struct htable *ht)
{
    if (!save_read_magic(save, save_magic_htable)) return false;

    uint64_t len = 0;
    if (save_read(save, &len, sizeof(len)) != sizeof(len)) return false;
    if (len > (save_cap(save) - save_len(save)) / (2 * sizeof(uint64_t)))
        return false;

    htable_reset(ht);
    htable_reserve(ht, len);

    for (size_t i = 0; i < len; ++i) {
        struct htable_bucket bucket = {0};
        if (save_read(save, &bucket.key, sizeof(bucket.key)) != sizeof(bucket.key))
            goto fail;
        if (save_read(save, &bucket.value, sizeof(bucket.value)) != sizeof(bucket.value))
            goto fail;
        if (!bucket.key) goto fail;

        struct htable_ret ret = htable_put(ht, bucket.key, bucket.value);
        if (!ret.ok) goto fail;
    }

    if (!save_read_magic(save, save_magic_htable)) goto fail;
    return true;

  fail:
    htable_reset(ht);
    return false;
}


void save_write_vec32(struct save *save, const struct vec32 *vec)
{
    save_write_magic(save, save_magic_vec32);

    if (!vec) {
        save_write_value(save, (typeof(vec->len)) 0);
        save_write_value(save, (typeof(vec->cap)) 0);
    }
    else {
        save_write_value(save, vec->len);
        save_write_value(save, vec->cap);
        if (vec->len)
            save_write(save, vec->vals, vec->len * sizeof(vec->vals[0]));
    }

    save_write_magic(save, save_magic_vec32);
}

bool save_read_vec32(struct save *save, struct vec32 **ret)
{
    if (!save_read_magic(save, save_magic_vec32)) return false;

    struct vec32 *vec = *ret;
    typeof(vec->len) len = 0;
    typeof(vec->cap) cap = 0;
    if (save_read(save, &len, sizeof(len)) != sizeof(len)) goto fail;
    if (save_read(save, &cap, sizeof(cap)) != sizeof(cap)) goto fail;
    if (len > cap) goto fail;

    if (cap) {
        size_t bytes = (size_t) len * sizeof(vec->vals[0]);
        if (bytes > save_cap(save) - save_len(save)) goto fail;
        if (cap > locus_max((size_t) len * 2, save_cap(save))) goto fail;

        vec = vec32_grow(vec, cap);
        vec->len = len;
        if (len && save_read(save, vec->vals, bytes) != bytes) goto fail;
    }
    else if (vec) {
        vec32_free(vec);
        vec = nullptr;
    }

    if (!save_read_magic(save, save_magic_vec32)) goto fail;
    *ret = vec;
    return true;

  fail:
    vec32_free(vec);
    *ret = nullptr;
    return false;
}


void save_write_vec64(struct save *save, const struct vec64 *vec)
{
    save_write_magic(save, save_magic_vec64);

    if (!vec) {
        save_write_value(save, (typeof(vec->len)) 0);
        save_write_value(save, (typeof(vec->cap)) 0);
    }
    else {
        save_write_value(save, vec->len);
        save_write_value(save, vec->cap);
        if (vec->len)
            save_write(save, vec->vals, vec->len * sizeof(vec->vals[0]));
    }

    save_write_magic(save, save_magic_vec64);
}

bool save_read_vec64(struct save *save, struct vec64 **ret)
{
    if (!save_read_magic(save, save_magic_vec64)) return false;

    struct vec64 *vec = *ret;
    typeof(vec->len) len = 0;
    typeof(vec->cap) cap = 0;
    if (save_read(save, &len, sizeof(len)) != sizeof(len)) goto fail;
    if (save_read(save, &cap, sizeof(cap)) != sizeof(cap)) goto fail;
    if (len > cap) goto fail;

    if (cap) {
        size_t bytes = (size_t) len * sizeof(vec->vals[0]);
        if (bytes > save_cap(save) - save_len(save)) goto fail;
        if (cap > locus_max((size_t) len * 2, save_cap(save))) goto fail;

        vec = vec64_grow(vec, cap);
        vec->len = len;
        if (len && save_read(save, vec->vals, bytes) != bytes) goto fail;
    }
    else if (vec) {
        vec64_free(vec);
        vec = nullptr;
    }

    if (!save_read_magic(save, save_magic_vec64)) goto fail;
    *ret = vec;
    return true;

  fail:
    vec64_free(vec);
    *ret = nullptr;
    return false;
}


// -----------------------------------------------------------------------------
// prof
// -----------------------------------------------------------------------------

void save_prof(struct save *save)
{
    if (!save->prof) save->prof = mem_alloc_t(save->prof);
    else {
        memset(save->prof->bytes, 0, sizeof(save->prof->bytes));
        save->prof->depth = 0;
    }
}

void save_prof_dump(struct save *save)
{
    if (!save->prof) return;
    struct save_prof *prof = save->prof;

    [[gnu::cleanup(strbuf_free)]] struct strbuf out = {0};
    strbuf_fmt(&out, "save: {total:");
    strbuf_scaled(&out, save_len(save));

    for (enum save_magic magic = 0; magic < save_magic_len; ++magic) {
        if (!prof->bytes[magic]) continue;

        const char *str = "";
        switch (magic)
        {
        case save_magic_vec32:  { str = "vc3"; break; }
        case save_magic_vec64:  { str = "vec"; break; }
        case save_magic_ring16: { str = "rg1"; break; }
        case save_magic_ring32: { str = "rg3"; break; }
        case save_magic_ring64: { str = "rg6"; break; }
        case save_magic_htable: { str = " ht"; break; }
        case save_magic_symbol: { str = "sym"; break; }
        case save_magic_heap:   { str = " hp"; break; }
        case save_magic_bits:   { str = "bit"; break; }
        case save_magic_str:    { str = "str"; break; }
        default: { assert(false); }
        }

        strbuf_fmt(&out, "} {%s:", str);
        strbuf_scaled(&out, prof->bytes[magic]);
    }

    strbuf_append(&out, str_lit("}\n"));
    fprintf(stderr, "%s", strbuf_cstr(&out));

    mem_free(save->prof);
    save->prof = nullptr;
}
