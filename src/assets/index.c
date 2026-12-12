/* index.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// hash & alignment helpers
// -----------------------------------------------------------------------------

static inline uint64_t assets_str_key(struct str s)
{
    hash_val h = str_hash(s);
    return h ? (uint64_t) h : 1ULL;
}

static inline uint64_t assets_str_key_lower(struct str s)
{
    hash_val h = hash_init();
    for (size_t i = 0; i < s.len; ++i) {
        uint8_t c = (uint8_t) str_lower_case(s.str[i]);
        h = (h ^ c) * 0x100000001B3ULL;
    }
    return h ? (uint64_t) h : 1ULL;
}

static inline bool assets_idx_align8(size_t val, size_t *out)
{
    size_t rem = val & 7U;
    size_t pad = rem ? (8U - rem) : 0U;
    return !ckd_add(out, val, pad);
}

static uint64_t assets_idx_compute_hash(
        const struct assets_idx_hdr *hdr, const uint8_t *buf, size_t len)
{
    struct assets_idx_hdr copy = *hdr;
    copy.payload_hash = 0;
    hash_val h = hash_bytes(hash_init(), &copy, sizeof(copy));
    if (len > sizeof(*hdr))
        h = hash_bytes(h, buf + sizeof(*hdr), len - sizeof(*hdr));
    return (uint64_t) h;
}

static inline bool assets_idx_valid_ref(struct assets_str_ref ref, uint32_t pool_len)
{
    return ref.off <= pool_len && ref.len <= pool_len - ref.off;
}


// -----------------------------------------------------------------------------
// validation & runtime index builders
// -----------------------------------------------------------------------------

static bool assets_idx_check_sec(
        size_t file_len, size_t *cursor,
        uint32_t off, uint32_t count, size_t elem_size)
{
    if ((off & 7U) != 0) return false;
    if (off < *cursor || off > file_len) return false;

    size_t bytes = 0;
    if (ckd_mul(&bytes, (size_t) count, elem_size)) return false;
    if (bytes > file_len - off) return false;

    size_t aligned = 0;
    if (!assets_idx_align8(off + bytes, &aligned)) return false;
    *cursor = aligned;
    return true;
}

static bool assets_idx_bind_sections(
        const uint8_t *base, size_t len, struct assets_catalog *cat)
{
    if (!base || len < sizeof(struct assets_idx_hdr) || ((uintptr_t) base & 7U) != 0)
        return false;

    struct assets_idx_hdr hdr = {0};
    memcpy(&hdr, base, sizeof(hdr));
    if (hdr.magic != assets_idx_magic || hdr.version != assets_idx_version) return false;
    if (hdr.file_size != (uint64_t) len) return false;
    if (hdr.payload_hash != assets_idx_compute_hash(&hdr, base, len)) return false;

    size_t cursor = sizeof(struct assets_idx_hdr);
    if (!assets_idx_check_sec(len, &cursor, hdr.sources_off, hdr.sources_len, sizeof(*cat->sources))
     || !assets_idx_check_sec(len, &cursor, hdr.packs_off, hdr.packs_len, sizeof(*cat->packs))
     || !assets_idx_check_sec(len, &cursor, hdr.entries_off, hdr.entries_len, sizeof(*cat->entries))
     || !assets_idx_check_sec(len, &cursor, hdr.tags_off, hdr.tags_len, sizeof(*cat->tags))
     || !assets_idx_check_sec(len, &cursor, hdr.asset_tags_off, hdr.asset_tags_len, sizeof(*cat->asset_tags))
     || !assets_idx_check_sec(len, &cursor, hdr.links_off, hdr.links_len, sizeof(*cat->links)))
        return false;

    if ((hdr.pool_off & 7U) != 0 || hdr.pool_off < cursor || hdr.pool_off > len)
        return false;
    if (hdr.pool_len > len - hdr.pool_off) return false;

    cat->sources = hdr.sources_len ? (const struct assets_source_stamp *) (base + hdr.sources_off) : nullptr;
    cat->sources_len = hdr.sources_len;
    cat->packs = hdr.packs_len ? (const struct assets_pack_rec *) (base + hdr.packs_off) : nullptr;
    cat->packs_len = hdr.packs_len;
    cat->entries = hdr.entries_len ? (const struct assets_entry_rec *) (base + hdr.entries_off) : nullptr;
    cat->entries_len = hdr.entries_len;
    cat->tags = hdr.tags_len ? (const struct assets_str_ref *) (base + hdr.tags_off) : nullptr;
    cat->tags_len = hdr.tags_len;
    cat->asset_tags = hdr.asset_tags_len ? (const uint32_t *) (base + hdr.asset_tags_off) : nullptr;
    cat->asset_tags_len = hdr.asset_tags_len;
    cat->links = hdr.links_len ? (const struct assets_link *) (base + hdr.links_off) : nullptr;
    cat->links_len = hdr.links_len;
    cat->pool = hdr.pool_len ? (const char *) (base + hdr.pool_off) : nullptr;
    cat->pool_len = hdr.pool_len;
    return true;
}

static bool assets_idx_validate_tables(const struct assets_catalog *cat, size_t *tag_refs_out)
{
    for (uint32_t i = 0; i < cat->tags_len; ++i) {
        if (!assets_idx_valid_ref(cat->tags[i], cat->pool_len)) return false;
    }

    for (uint32_t i = 0; i < cat->packs_len; ++i) {
        const struct assets_pack_rec *p = &cat->packs[i];
        if (!assets_idx_valid_ref(p->pack_id, cat->pool_len)
         || !assets_idx_valid_ref(p->name, cat->pool_len)
         || !assets_idx_valid_ref(p->author, cat->pool_len)
         || !assets_idx_valid_ref(p->version, cat->pool_len)
         || !assets_idx_valid_ref(p->disk_path, cat->pool_len))
            return false;
    }

    for (uint32_t i = 0; i < cat->sources_len; ++i) {
        const struct assets_source_stamp *s = &cat->sources[i];
        if (!assets_idx_valid_ref(s->path, cat->pool_len)) return false;
        if (s->pack_ix >= cat->packs_len) return false;
        if (s->entry_start > cat->entries_len || s->entry_count > cat->entries_len - s->entry_start)
            return false;
    }

    for (uint32_t i = 0; i < cat->links_len; ++i) {
        if (cat->links[i].target == asset_id_nil || cat->links[i].kind >= asset_link_len)
            return false;
    }

    for (uint32_t i = 0; i < cat->asset_tags_len; ++i) {
        if (cat->asset_tags[i] >= cat->tags_len) return false;
    }

    size_t total_tag_refs = 0;
    for (uint32_t i = 0; i < cat->entries_len; ++i) {
        const struct assets_entry_rec *e = &cat->entries[i];
        if (e->id == asset_id_nil) return false;
        if (!assets_idx_valid_ref(e->uri, cat->pool_len)
         || !assets_idx_valid_ref(e->name, cat->pool_len)
         || !assets_idx_valid_ref(e->rel_path, cat->pool_len)
         || !assets_idx_valid_ref(e->disk_path, cat->pool_len))
            return false;
        if (e->pack_ix >= cat->packs_len || e->kind >= asset_kind_len) return false;
        if (e->tag_off > cat->asset_tags_len || e->tag_len > cat->asset_tags_len - e->tag_off)
            return false;
        if (ckd_add(&total_tag_refs, total_tag_refs, e->tag_len)
         || total_tag_refs > cat->asset_tags_len)
            return false;
        if (e->link_off > cat->links_len || e->link_len > cat->links_len - e->link_off)
            return false;
    }

    *tag_refs_out = total_tag_refs;
    return true;
}

static bool assets_idx_build_indexes(struct assets_catalog *cat, size_t total_tag_refs)
{
    if (cat->entries_len) htable_reserve(&cat->by_id, cat->entries_len);
    for (uint32_t i = 0; i < cat->entries_len; ++i) {
        const struct assets_entry_rec *e = &cat->entries[i];
        if (!htable_put(&cat->by_id, e->id, (uint64_t) i + 1U).ok) return false;
        cat->kind_counts[e->kind]++;
    }

    if (cat->packs_len) htable_reserve(&cat->pack_by_id, cat->packs_len);
    for (uint32_t i = 0; i < cat->packs_len; ++i) {
        struct str pid = assets_catalog_str(cat, cat->packs[i].pack_id);
        (void) htable_put(&cat->pack_by_id, assets_str_key(pid), (uint64_t) i + 1U);
    }

    if (cat->tags_len) htable_reserve(&cat->tag_by_name, cat->tags_len);
    for (uint32_t i = 0; i < cat->tags_len; ++i) {
        struct str tname = assets_catalog_str(cat, cat->tags[i]);
        (void) htable_put(&cat->tag_by_name, assets_str_key_lower(tname), (uint64_t) i + 1U);
    }

    arr_resize(&cat->pack_disabled, cat->packs_len);
    arr_resize(&cat->tag_ranges, cat->tags_len);
    for (uint32_t i = 0; i < cat->entries_len; ++i) {
        const struct assets_entry_rec *e = &cat->entries[i];
        for (uint32_t k = 0; k < e->tag_len; ++k)
            cat->tag_ranges.v[cat->asset_tags[e->tag_off + k]].len++;
    }

    uint32_t cursor = 0;
    for (uint32_t i = 0; i < cat->tags_len; ++i) {
        uint32_t count = cat->tag_ranges.v[i].len;
        cat->tag_ranges.v[i].off = cursor;
        cat->tag_ranges.v[i].len = 0;
        cursor += count;
    }

    arr_resize(&cat->tag_postings, total_tag_refs);
    for (uint32_t i = 0; i < cat->entries_len; ++i) {
        const struct assets_entry_rec *e = &cat->entries[i];
        for (uint32_t k = 0; k < e->tag_len; ++k) {
            struct assets_range *r = &cat->tag_ranges.v[cat->asset_tags[e->tag_off + k]];
            cat->tag_postings.v[r->off + r->len++] = i;
        }
    }

    return true;
}

static bool assets_idx_load_blob(
        const uint8_t *base, size_t len, struct assets_catalog *cat)
{
    if (!assets_idx_bind_sections(base, len, cat)) return false;

    size_t total_tag_refs = 0;
    if (!assets_idx_validate_tables(cat, &total_tag_refs)) return false;
    return assets_idx_build_indexes(cat, total_tag_refs);
}


// -----------------------------------------------------------------------------
// lifecycle & builder helpers
// -----------------------------------------------------------------------------

void assets_catalog_free(struct assets_catalog *cat)
{
    if (!cat) return;

    mfile_close(&cat->map);
    strbuf_free(&cat->owned);
    htable_free(&cat->by_id);
    htable_free(&cat->pack_by_id);
    htable_free(&cat->tag_by_name);
    arr_free(&cat->tag_ranges);
    arr_free(&cat->tag_postings);
    arr_free(&cat->pack_disabled);
    *cat = (struct assets_catalog) {0};
}

void assets_catalog_builder_free(struct assets_catalog_builder *b)
{
    if (!b) return;

    arr_free(&b->sources);
    arr_free(&b->packs);
    arr_free(&b->entries);
    arr_free(&b->tags);
    arr_free(&b->asset_tags);
    arr_free(&b->links);
    strbuf_free(&b->pool);
    htable_free(&b->tag_map);
    *b = (struct assets_catalog_builder) {0};
}

void assets_catalog_apply_cfg(
        struct assets_catalog *cat, const struct assets_cfg *cfg)
{
    assert(cat);
    if (cat->pack_disabled.len != cat->packs_len)
        arr_resize(&cat->pack_disabled, cat->packs_len);

    for (uint32_t i = 0; i < cat->packs_len; ++i) {
        struct str pid = assets_catalog_str(cat, cat->packs[i].pack_id);
        cat->pack_disabled.v[i] =
            (cfg && assets_cfg_is_pack_disabled(cfg, pid)) ? 1U : 0U;
    }
}

struct assets_str_ref assets_builder_add_str(
        struct assets_catalog_builder *b, struct str s)
{
    assert(b);
    if (!s.len) return (struct assets_str_ref) {0};

    assert(b->pool.len <= UINT32_MAX && s.len <= UINT32_MAX - b->pool.len);
    uint32_t off = (uint32_t) b->pool.len;
    strbuf_append(&b->pool, s);
    return (struct assets_str_ref) { .off = off, .len = (uint32_t) s.len };
}

uint32_t assets_builder_intern_tag(
        struct assets_catalog_builder *b, struct str tag)
{
    assert(b);
    tag = str_trim(tag);
    if (!tag.len) return UINT32_MAX;

    locus_cleanup(strbuf_free) struct strbuf lower = strbuf_from(tag);
    strbuf_to_lower(&lower);
    struct str s = strbuf_str(&lower);

    uint64_t key = assets_str_key(s);
    struct htable_ret r = htable_get(&b->tag_map, key);
    if (r.ok) {
        uint32_t ix = (uint32_t) (r.value - 1U);
        struct assets_str_ref ref = b->tags.v[ix];
        if (str_eq(make_str(b->pool.str + ref.off, ref.len), s)) return ix;
        for (uint32_t i = 0; i < b->tags.len; ++i) {
            ref = b->tags.v[i];
            if (str_eq(make_str(b->pool.str + ref.off, ref.len), s)) return i;
        }
    }

    assert(b->tags.len < UINT32_MAX);
    uint32_t ix = (uint32_t) b->tags.len;
    struct assets_str_ref ref = assets_builder_add_str(b, s);
    arr_push(&b->tags, ref);
    (void) htable_put(&b->tag_map, key, (uint64_t) ix + 1U);
    return ix;
}


// -----------------------------------------------------------------------------
// lookup helpers
// -----------------------------------------------------------------------------

const struct assets_entry_rec *assets_catalog_find(
        const struct assets_catalog *cat, asset_id id)
{
    assert(cat);
    if (id == asset_id_nil) return nullptr;

    struct htable_ret r = htable_get(&cat->by_id, id);
    if (!r.ok) return nullptr;
    return &cat->entries[r.value - 1U];
}

uint32_t assets_catalog_find_pack(
        const struct assets_catalog *cat, struct str pack_id)
{
    assert(cat);
    struct htable_ret r = htable_get(&cat->pack_by_id, assets_str_key(pack_id));
    if (!r.ok) return UINT32_MAX;

    uint32_t ix = (uint32_t) (r.value - 1U);
    if (str_eq(assets_catalog_str(cat, cat->packs[ix].pack_id), pack_id))
        return ix;

    for (uint32_t i = 0; i < cat->packs_len; ++i) {
        if (str_eq(assets_catalog_str(cat, cat->packs[i].pack_id), pack_id))
            return i;
    }
    return UINT32_MAX;
}

uint32_t assets_catalog_find_tag(
        const struct assets_catalog *cat, struct str tag)
{
    assert(cat);
    struct htable_ret r = htable_get(&cat->tag_by_name, assets_str_key_lower(tag));
    if (!r.ok) return UINT32_MAX;

    uint32_t ix = (uint32_t) (r.value - 1U);
    if (str_eq_ci(assets_catalog_str(cat, cat->tags[ix]), tag))
        return ix;

    for (uint32_t i = 0; i < cat->tags_len; ++i) {
        if (str_eq_ci(assets_catalog_str(cat, cat->tags[i]), tag))
            return i;
    }
    return UINT32_MAX;
}


// -----------------------------------------------------------------------------
// encode, save, & open
// -----------------------------------------------------------------------------

static bool assets_idx_plan_sec(
        size_t *cursor, size_t count, size_t elem_size,
        uint32_t *off_out, uint32_t *len_out)
{
    if (count > UINT32_MAX || *cursor > UINT32_MAX) return false;
    size_t bytes = 0;
    if (ckd_mul(&bytes, count, elem_size)) return false;

    size_t end = 0;
    size_t next = 0;
    if (ckd_add(&end, *cursor, bytes) || !assets_idx_align8(end, &next))
        return false;

    *off_out = (uint32_t) *cursor;
    *len_out = (uint32_t) count;
    *cursor = next;
    return true;
}

bool assets_idx_encode(
        const struct assets_catalog_builder *b, struct strbuf *out)
{
    assert(b && out);
    strbuf_clear(out);

    size_t cursor = sizeof(struct assets_idx_hdr);
    struct assets_idx_hdr hdr = {
        .magic = assets_idx_magic,
        .version = assets_idx_version,
    };

    if (!assets_idx_plan_sec(&cursor, b->sources.len, sizeof(*b->sources.v), &hdr.sources_off, &hdr.sources_len)
     || !assets_idx_plan_sec(&cursor, b->packs.len, sizeof(*b->packs.v), &hdr.packs_off, &hdr.packs_len)
     || !assets_idx_plan_sec(&cursor, b->entries.len, sizeof(*b->entries.v), &hdr.entries_off, &hdr.entries_len)
     || !assets_idx_plan_sec(&cursor, b->tags.len, sizeof(*b->tags.v), &hdr.tags_off, &hdr.tags_len)
     || !assets_idx_plan_sec(&cursor, b->asset_tags.len, sizeof(*b->asset_tags.v), &hdr.asset_tags_off, &hdr.asset_tags_len)
     || !assets_idx_plan_sec(&cursor, b->links.len, sizeof(*b->links.v), &hdr.links_off, &hdr.links_len)
     || !assets_idx_plan_sec(&cursor, b->pool.len, 1U, &hdr.pool_off, &hdr.pool_len))
        return false;

    hdr.file_size = (uint64_t) cursor;
    char *dst = strbuf_grow_tail(out, cursor);
    memset(dst, 0, cursor);

    if (b->sources.len)
        memcpy(dst + hdr.sources_off, b->sources.v, b->sources.len * sizeof(*b->sources.v));
    if (b->packs.len)
        memcpy(dst + hdr.packs_off, b->packs.v, b->packs.len * sizeof(*b->packs.v));
    if (b->entries.len)
        memcpy(dst + hdr.entries_off, b->entries.v, b->entries.len * sizeof(*b->entries.v));
    if (b->tags.len)
        memcpy(dst + hdr.tags_off, b->tags.v, b->tags.len * sizeof(*b->tags.v));
    if (b->asset_tags.len)
        memcpy(dst + hdr.asset_tags_off, b->asset_tags.v, b->asset_tags.len * sizeof(*b->asset_tags.v));
    if (b->links.len)
        memcpy(dst + hdr.links_off, b->links.v, b->links.len * sizeof(*b->links.v));
    if (b->pool.len)
        memcpy(dst + hdr.pool_off, b->pool.str, b->pool.len);

    hdr.payload_hash = assets_idx_compute_hash(&hdr, (const uint8_t *) dst, cursor);
    memcpy(dst, &hdr, sizeof(hdr));
    strbuf_commit(out, cursor);
    return true;
}

bool assets_idx_save(
        const struct assets_catalog_builder *b, struct str path)
{
    assert(b);
    if (!path_is_valid(path)) {
        errno = EINVAL;
        return false;
    }

    if (!dir_create_all(path_parent(path))) return false;

    locus_cleanup(strbuf_free) struct strbuf buf = {0};
    if (!assets_idx_encode(b, &buf)) return false;

    return file_write_atomic(path, buf.str, buf.len, false);
}

bool assets_idx_open(struct str path, struct assets_catalog *out)
{
    assert(out);
    assets_catalog_free(out);
    if (!path_is_valid(path)) {
        errno = EINVAL;
        return false;
    }

    if (!mfile_open_opt(path, false, &out->map)) return false;
    if (!assets_idx_load_blob((const uint8_t *) out->map.ptr, out->map.len, out)) {
        assets_catalog_free(out);
        return false;
    }
    return true;
}

bool assets_idx_open_mem(
        const void *data, size_t len, struct assets_catalog *out)
{
    assert(out);
    assets_catalog_free(out);
    if (!data || len < sizeof(struct assets_idx_hdr)) return false;

    struct assets_idx_hdr hdr = {0};
    memcpy(&hdr, data, sizeof(hdr));
    if (hdr.magic != assets_idx_magic || hdr.version != assets_idx_version) return false;
    if (hdr.file_size != (uint64_t) len) return false;

    strbuf_set(&out->owned, make_str(data, len));
    assert(((uintptr_t) out->owned.str & 7U) == 0);
    if (!assets_idx_load_blob((const uint8_t *) out->owned.str, out->owned.len, out)) {
        assets_catalog_free(out);
        return false;
    }
    return true;
}
