/* pck.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// binary reader & endian helpers
// -----------------------------------------------------------------------------

constexpr uint32_t pck_magic = 0x43504447U; // "GDPC"
constexpr uint32_t pck_flag_encrypted = 1U;
constexpr size_t pck_buf_cap = (size_t) 64 << 10;

struct pck_reader
{
    int fd;
    const uint8_t *mem;
    uint64_t file_size;
    uint64_t pos;
    uint8_t *buf;
    size_t buf_off;
    size_t buf_len;
};

static inline uint32_t pck_read_u32_le(const uint8_t p[4])
{
    return (uint32_t) p[0]
        | ((uint32_t) p[1] << 8)
        | ((uint32_t) p[2] << 16)
        | ((uint32_t) p[3] << 24);
}

static inline uint64_t pck_read_u64_le(const uint8_t p[8])
{
    return (uint64_t) p[0]
        | ((uint64_t) p[1] << 8)
        | ((uint64_t) p[2] << 16)
        | ((uint64_t) p[3] << 24)
        | ((uint64_t) p[4] << 32)
        | ((uint64_t) p[5] << 40)
        | ((uint64_t) p[6] << 48)
        | ((uint64_t) p[7] << 56);
}

static void pck_reader_free(struct pck_reader *r)
{
    mem_free(r->buf);
    *r = (struct pck_reader) { .fd = -1 };
}

static struct pck_reader pck_reader_mem(const void *data, size_t len)
{
    return (struct pck_reader) {
        .fd = -1,
        .mem = data,
        .file_size = len,
    };
}

static struct pck_reader pck_reader_fd(int fd, uint64_t file_size)
{
    return (struct pck_reader) {
        .fd = fd,
        .file_size = file_size,
        .buf = mem_alloc(pck_buf_cap),
    };
}

static bool pck_reader_read(struct pck_reader *r, void *dst, size_t len)
{
    if (len > r->file_size - r->pos) return false;
    if (!len) return true;

    if (r->mem) {
        memcpy(dst, r->mem + r->pos, len);
        r->pos += len;
        return true;
    }

    uint8_t *out = dst;
    while (len > 0) {
        if (r->buf_off < r->buf_len) {
            size_t chunk = locus_min(len, r->buf_len - r->buf_off);
            memcpy(out, r->buf + r->buf_off, chunk);
            out += chunk;
            r->buf_off += chunk;
            r->pos += chunk;
            len -= chunk;
            continue;
        }
        if (len >= pck_buf_cap) {
            if (!file_read_range_fd(r->fd, r->pos, out, len)) return false;
            r->pos += len;
            return true;
        }

        size_t avail = (size_t) locus_min((uint64_t) pck_buf_cap, r->file_size - r->pos);
        if (!file_read_range_fd(r->fd, r->pos, r->buf, avail)) return false;
        r->buf_off = 0;
        r->buf_len = avail;
    }

    return true;
}


// -----------------------------------------------------------------------------
// header & entry parsing
// -----------------------------------------------------------------------------

static bool pck_parse_header(
        struct pck_reader *r, struct assets_pck *pck, uint32_t *count_out)
{
    uint8_t head[20] = {0};
    if (!pck_reader_read(r, head, sizeof(head))) return false;
    if (pck_read_u32_le(head + 0) != pck_magic) return false;

    uint32_t version = pck_read_u32_le(head + 4);
    if (version != 1U && version != 2U) return false;

    pck->version = version;
    pck->godot_major = pck_read_u32_le(head + 8);
    pck->godot_minor = pck_read_u32_le(head + 12);
    pck->godot_patch = pck_read_u32_le(head + 16);
    pck->file_size = r->file_size;

    if (version == 1U) {
        uint8_t tail[68] = {0}; // 16 reserved u32 + file_count
        if (!pck_reader_read(r, tail, sizeof(tail))) return false;
        *count_out = pck_read_u32_le(tail + 64);
        return true;
    }

    uint8_t tail[80] = {0}; // flags + file_base + 16 reserved u32 + file_count
    if (!pck_reader_read(r, tail, sizeof(tail))) return false;

    uint32_t flags = pck_read_u32_le(tail + 0);
    if (flags & pck_flag_encrypted) return false;

    pck->flags = flags;
    pck->file_base = pck_read_u64_le(tail + 4);
    *count_out = pck_read_u32_le(tail + 76);
    return true;
}

static bool pck_has_dotdot_segment(struct str s)
{
    size_t i = 0;
    while (i < s.len) {
        size_t start = i;
        while (i < s.len && s.str[i] != '/' && s.str[i] != '\\') i++;
        if (i - start == 2 && s.str[start] == '.' && s.str[start + 1] == '.')
            return true;
        if (i < s.len) i++;
    }
    return false;
}

static bool pck_normalize_path(const char *raw, uint32_t raw_len, struct str *out)
{
    size_t len = raw_len;
    while (len > 0 && raw[len - 1] == '\0') len--;
    if (!len) return false;

    struct str s = make_str(raw, len);
    if (str_has_char(s, '\0')) return false;

    while (str_starts_with(s, str_lit("res://")))
        s = str_strip_prefix(s, str_lit("res://"));
    if (!s.len || pck_has_dotdot_segment(s)) return false;

    *out = s;
    return true;
}

static bool pck_parse_entry(struct pck_reader *r, struct assets_pck *pck)
{
    uint8_t len_buf[4] = {0};
    if (!pck_reader_read(r, len_buf, sizeof(len_buf))) return false;

    uint32_t raw_len = pck_read_u32_le(len_buf);
    if (!raw_len || raw_len > assets_pck_path_max) return false;

    char raw_path[assets_pck_path_max] = {0};
    if (!pck_reader_read(r, raw_path, raw_len)) return false;

    struct str path = {0};
    if (!pck_normalize_path(raw_path, raw_len, &path)) return false;

    uint8_t meta[36] = {0}; // off(8) + size(8) + md5(16) + optional v2 flags(4)
    size_t meta_len = (pck->version == 2U) ? 36U : 32U;
    if (!pck_reader_read(r, meta, meta_len)) return false;

    if (pck->version == 2U && (pck_read_u32_le(meta + 32) & pck_flag_encrypted))
        return false;

    uint64_t raw_off = pck_read_u64_le(meta + 0);
    uint64_t size = pck_read_u64_le(meta + 8);
    uint64_t off = raw_off;
    if (pck->version == 2U && ckd_add(&off, pck->file_base, raw_off))
        return false;
    if (off > pck->file_size || size > pck->file_size - off)
        return false;

    if (pck->pool.len > UINT32_MAX - path.len - 1U) return false;
    uint32_t pool_off = (uint32_t) pck->pool.len;
    strbuf_append(&pck->pool, path);
    strbuf_push(&pck->pool, '\0');

    struct assets_pck_entry *entry = arr_add(&pck->entries);
    entry->path_off = pool_off;
    entry->path_len = (uint32_t) path.len;
    entry->off = off;
    entry->size = size;
    memcpy(entry->md5, meta + 16, sizeof(entry->md5));
    return true;
}

static bool pck_read_impl(struct pck_reader *r, struct assets_pck *out)
{
    uint32_t file_count = 0;
    if (!pck_parse_header(r, out, &file_count)) goto fail;

    uint64_t rem = r->file_size - r->pos;
    uint64_t min_entry = (out->version == 2U) ? 41U : 37U;
    if ((uint64_t) file_count > rem / min_entry) goto fail;

    if (file_count) arr_reserve(&out->entries, file_count);
    for (uint32_t i = 0; i < file_count; ++i)
        if (!pck_parse_entry(r, out)) goto fail;

    return true;

fail:
    assets_pck_free(out);
    return false;
}


// -----------------------------------------------------------------------------
// public API
// -----------------------------------------------------------------------------

bool assets_pck_read_fd(int fd, uint64_t file_size, struct assets_pck *out)
{
    assert(out);
    assets_pck_free(out);
    if (fd < 0) return false;

    locus_cleanup(pck_reader_free) struct pck_reader r = pck_reader_fd(fd, file_size);
    if (!r.buf) return false;
    return pck_read_impl(&r, out);
}

bool assets_pck_read_mem(const void *data, size_t len, struct assets_pck *out)
{
    assert(out);
    assets_pck_free(out);
    if (!data || !len) return false;

    struct pck_reader r = pck_reader_mem(data, len);
    return pck_read_impl(&r, out);
}

void assets_pck_free(struct assets_pck *pck)
{
    if (!pck) return;
    arr_free(&pck->entries);
    strbuf_free(&pck->pool);
    *pck = (struct assets_pck) {0};
}

struct str assets_pck_entry_path(
        const struct assets_pck *pck, const struct assets_pck_entry *entry)
{
    assert(pck && entry);
    if (!entry->path_len) return str_nil();
    assert((uint64_t) entry->path_off + entry->path_len <= pck->pool.len);
    return make_str(pck->pool.str + entry->path_off, entry->path_len);
}

const struct assets_pck_entry *assets_pck_find(
        const struct assets_pck *pck, struct str path)
{
    assert(pck);
    while (str_starts_with(path, str_lit("res://")))
        path = str_strip_prefix(path, str_lit("res://"));
    if (!path.len) return nullptr;

    for (size_t i = 0; i < pck->entries.len; ++i) {
        const struct assets_pck_entry *e = &pck->entries.v[i];
        if (str_eq(assets_pck_entry_path(pck, e), path))
            return e;
    }
    return nullptr;
}

bool assets_pck_extract_fd(
        int fd, const struct assets_pck_entry *entry, size_t max_bytes, struct strbuf *out)
{
    assert(entry && out);
    strbuf_clear(out);
    if (fd < 0) return false;

    if (entry->size > max_bytes || entry->size > SIZE_MAX - 1U) {
        errno = EFBIG;
        return false;
    }

    size_t sz = (size_t) entry->size;
    if (!sz) {
        strbuf_reserve(out, 1);
        return true;
    }

    char *dst = strbuf_grow_tail(out, sz);
    if (!file_read_range_fd(fd, entry->off, dst, sz)) {
        strbuf_clear(out);
        return false;
    }

    strbuf_commit(out, sz);
    return true;
}
