/* pck.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// header & entry parsing
// -----------------------------------------------------------------------------

constexpr uint32_t pck_magic = 0x43504447U; // "GDPC"
constexpr uint32_t pck_flag_encrypted = 1U;

static bool pck_parse_header(
        struct mread *r, struct assets_pck *pck, uint32_t *count_out)
{
    uint32_t magic = 0, version = 0;
    if (!mread_u32_le(r, &magic) || magic != pck_magic) return false;
    if (!mread_u32_le(r, &version) || (version != 1U && version != 2U))
        return false;

    pck->version = version;
    pck->file.size = r->len;
    if (!mread_u32_le(r, &pck->godot.major) ||
        !mread_u32_le(r, &pck->godot.minor) ||
        !mread_u32_le(r, &pck->godot.patch))
        return false;

    if (version == 2U) {
        if (!mread_u32_le(r, &pck->flags) || (pck->flags & pck_flag_encrypted))
            return false;
        if (!mread_u64_le(r, &pck->file.base)) return false;
    }

    // 16 reserved u32 fields followed by file_count.
    return mread_skip(r, 16U * sizeof(uint32_t)) &&
        mread_u32_le(r, count_out);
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

static inline bool assets_str_has_ctrl(struct str s)
{
    for (size_t i = 0; i < s.len; ++i) {
        if ((unsigned char) s.str[i] < 0x20) return true;
    }
    return false;
}

static bool pck_normalize_path(struct str raw, struct str *out)
{
    size_t len = raw.len;
    while (len > 0 && raw.str[len - 1] == '\0') len--;
    if (!len) return false;

    struct str s = make_str(raw.str, len);
    if (assets_str_has_ctrl(s)) return false;

    s = assets_pck_strip_scheme(s);
    if (!s.len || pck_has_dotdot_segment(s)) return false;

    *out = s;
    return true;
}

static bool pck_parse_entry(struct mread *r, struct assets_pck *pck)
{
    uint32_t raw_len = 0;
    if (!mread_u32_le(r, &raw_len) || !raw_len || raw_len > assets_pck_path_max)
        return false;

    struct str raw_path = {0};
    uint64_t raw_off = 0, size = 0;
    uint8_t md5[16] = {0};
    uint32_t flags = 0;
    if (!mread_str(r, raw_len, &raw_path) ||
        !mread_u64_le(r, &raw_off) ||
        !mread_u64_le(r, &size) ||
        !mread_bytes(r, md5, sizeof(md5)))
        return false;
    if (pck->version == 2U && !mread_u32_le(r, &flags))
        return false;

    // Framing is consumed and cursor is aligned to the next entry; skip bad
    // entries individually instead of failing the entire pack.
    struct str path = {0};
    uint64_t off = raw_off;
    bool valid = pck_normalize_path(raw_path, &path)
        && !(flags & pck_flag_encrypted)
        && (pck->version != 2U || !ckd_add(&off, pck->file.base, raw_off))
        && off <= pck->file.size
        && size <= pck->file.size - off;
    if (!valid) {
        pck->skipped++;
        return true;
    }

    struct assets_pck_entry *entry = arr_add(&pck->entries);
    entry->path = path;
    entry->data = size ? (r->base + off) : nullptr;
    entry->off = off;
    entry->size = size;
    memcpy(entry->md5, md5, sizeof(entry->md5));
    return true;
}

static bool pck_parse(struct mread r, struct assets_pck *out)
{
    uint32_t file_count = 0;
    if (!pck_parse_header(&r, out, &file_count)) goto fail;

    uint64_t min_entry = (out->version == 2U) ? 41U : 37U;
    if ((uint64_t) file_count > mread_rem(&r) / min_entry) goto fail;

    if (file_count) arr_reserve(&out->entries, file_count);
    for (uint32_t i = 0; i < file_count; ++i)
        if (!pck_parse_entry(&r, out)) goto fail;

    return true;

fail:
    assets_pck_close(out);
    return false;
}


// -----------------------------------------------------------------------------
// public API
// -----------------------------------------------------------------------------

bool assets_pck_open(struct str path, struct assets_pck *out)
{
    assert(out);
    assets_pck_close(out);
    if (!mfile_open_opt(path, false, &out->map)) return false;
    return pck_parse(mread_file(out->map), out);
}

bool assets_pck_read_mem(const void *data, size_t len, struct assets_pck *out)
{
    assert(out);
    assets_pck_close(out);
    if (!data || !len) return false;
    return pck_parse(mread_mem(data, len), out);
}

void assets_pck_close(struct assets_pck *pck)
{
    if (!pck) return;
    arr_free(&pck->entries);
    mfile_close(&pck->map);
    *pck = (struct assets_pck) {0};
}

const struct assets_pck_entry *assets_pck_find(
        const struct assets_pck *pck, struct str path)
{
    assert(pck);
    path = assets_pck_strip_scheme(path);
    if (!path.len) return nullptr;

    for (size_t i = 0; i < pck->entries.len; ++i) {
        const struct assets_pck_entry *e = &pck->entries.v[i];
        if (str_eq(e->path, path))
            return e;
    }
    return nullptr;
}
