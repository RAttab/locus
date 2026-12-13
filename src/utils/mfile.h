/* mfile.h
   Rémi Attab (remi.attab@gmail.com), 13 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// mfile (read-only memory-mapped regular file)
// -----------------------------------------------------------------------------

struct mfile
{
    const uint8_t *ptr;
    size_t len;
};

[[nodiscard]] static inline bool mfile_is_nil(struct mfile file)
{
    return !file.ptr || !file.len;
}

[[nodiscard]] static inline struct str mfile_str(struct mfile file)
{
    return make_str((const char *) file.ptr, file.len);
}

[[nodiscard]] bool mfile_open_opt(
        struct str path, bool allow_empty, struct mfile *out);
[[nodiscard]] struct mfile mfile_open(struct str path);
void mfile_close(struct mfile *);


// -----------------------------------------------------------------------------
// mread (bounds-checked binary cursor over mfile or memory)
// -----------------------------------------------------------------------------

struct mread
{
    const uint8_t *base;
    size_t len;
    size_t pos;
};

[[nodiscard]] static inline struct mread mread_mem(const void *data, size_t len)
{
    return (struct mread) { .base = data, .len = data ? len : 0 };
}

[[nodiscard]] static inline struct mread mread_file(struct mfile file)
{
    return mread_mem(file.ptr, file.len);
}

[[nodiscard]] static inline size_t mread_rem(const struct mread *r)
{
    return r->len - r->pos;
}

[[nodiscard]] static inline bool mread_skip(struct mread *r, size_t n)
{
    if (n > r->len - r->pos) return false;
    r->pos += n;
    return true;
}

[[nodiscard]] static inline const uint8_t *mread_ptr(struct mread *r, size_t n)
{
    if (n > r->len - r->pos) return nullptr;
    const uint8_t *p = r->base + r->pos;
    r->pos += n;
    return p;
}

[[nodiscard]] static inline bool mread_bytes(
        struct mread *r, void *dst, size_t n)
{
    const uint8_t *p = mread_ptr(r, n);
    if (!p) return false;
    if (n) memcpy(dst, p, n);
    return true;
}

[[nodiscard]] static inline bool mread_str(
        struct mread *r, size_t n, struct str *out)
{
    const uint8_t *p = mread_ptr(r, n);
    if (!p) return false;
    *out = make_str((const char *) p, n);
    return true;
}

[[nodiscard]] static inline bool mread_u32_le(struct mread *r, uint32_t *out)
{
    const uint8_t *p = mread_ptr(r, sizeof(*out));
    if (!p) return false;
    *out = read_u32_le(p);
    return true;
}

[[nodiscard]] static inline bool mread_u64_le(struct mread *r, uint64_t *out)
{
    const uint8_t *p = mread_ptr(r, sizeof(*out));
    if (!p) return false;
    *out = read_u64_le(p);
    return true;
}

[[nodiscard]] static inline bool mread_u32_be(struct mread *r, uint32_t *out)
{
    const uint8_t *p = mread_ptr(r, sizeof(*out));
    if (!p) return false;
    *out = read_u32_be(p);
    return true;
}

[[nodiscard]] static inline bool mread_u64_be(struct mread *r, uint64_t *out)
{
    const uint8_t *p = mread_ptr(r, sizeof(*out));
    if (!p) return false;
    *out = read_u64_be(p);
    return true;
}
