/* index.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// hash & alignment helpers
// -----------------------------------------------------------------------------

constexpr size_t assets_idx_align = 8;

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
        struct assets_range sec, size_t elem_size)
{
    if (!is_aligned(sec.off, assets_idx_align)) return false;
    if (sec.off < *cursor || sec.off > file_len) return false;

    size_t bytes = 0;
    if (ckd_mul(&bytes, (size_t) sec.len, elem_size)) return false;
    if (bytes > file_len - sec.off) return false;

    size_t aligned = 0;
    if (!align_up(sec.off + bytes, assets_idx_align, &aligned)) return false;
    *cursor = aligned;
    return true;
}

static bool assets_idx_bind_sections(
        const uint8_t *base, size_t len, struct assets_catalog *cat)
{
    struct assets_idx_hdr hdr = {0};
    if (!base || len < sizeof(hdr) || !is_aligned_ptr(base, assets_idx_align))
        return false;

    memcpy(&hdr, base, sizeof(hdr));
    if (hdr.magic != assets_idx_magic || hdr.version != assets_idx_version) return false;
    if (hdr.file_size != (uint64_t) len) return false;
    if (hdr.payload_hash != assets_idx_compute_hash(&hdr, base, len)) return false;

    size_t cursor = sizeof(hdr);
    if (!assets_idx_check_sec(len, &cursor, hdr.sources, sizeof(*cat->sources.v))
     || !assets_idx_check_sec(len, &cursor, hdr.packs, sizeof(*cat->packs.v))
     || !assets_idx_check_sec(len, &cursor, hdr.entries, sizeof(*cat->entries.v))
     || !assets_idx_check_sec(len, &cursor, hdr.tags, sizeof(*cat->tags.v))
     || !assets_idx_check_sec(len, &cursor, hdr.asset_tags, sizeof(*cat->asset_tags.v))
     || !assets_idx_check_sec(len, &cursor, hdr.links, sizeof(*cat->links.v))
     || !assets_idx_check_sec(len, &cursor, hdr.pool, 1U))
        return false;

    cat->sources.v = hdr.sources.len ? (const struct assets_source_stamp *) (base + hdr.sources.off) : nullptr;
    cat->sources.len = hdr.sources.len;
    
    cat->packs.v = hdr.packs.len ? (const struct assets_pack_rec *) (base + hdr.packs.off) : nullptr;
    cat->packs.len = hdr.packs.len;
    
    cat->entries.v = hdr.entries.len ? (const struct assets_entry_rec *) (base + hdr.entries.off) : nullptr;
    cat->entries.len = hdr.entries.len;
    
    cat->tags.v = hdr.tags.len ? (const struct assets_str_ref *) (base + hdr.tags.off) : nullptr;
    cat->tags.len = hdr.tags.len;
    
    cat->asset_tags.v = hdr.asset_tags.len ? (const uint32_t *) (base + hdr.asset_tags.off) : nullptr;
    cat->asset_tags.len = hdr.asset_tags.len;
    
    cat->links.v = hdr.links.len ? (const struct assets_link *) (base + hdr.links.off) : nullptr;
    cat->links.len = hdr.links.len;
    
    cat->pool = hdr.pool.len ? make_str((const char *) (base + hdr.pool.off), hdr.pool.len) : str_nil();
    return true;
}

static bool assets_idx_validate_tables(const struct assets_catalog *cat, size_t *tag_refs_out)
{
    uint32_t pool_len = (uint32_t) cat->pool.len;
    for (uint32_t i = 0; i < cat->tags.len; ++i) {
        if (!assets_idx_valid_ref(cat->tags.v[i], pool_len)) return false;
    }

    for (uint32_t i = 0; i < cat->packs.len; ++i) {
        const struct assets_pack_rec *p = &cat->packs.v[i];
        if (!assets_idx_valid_ref(p->pack_id, pool_len)
         || !assets_idx_valid_ref(p->name, pool_len)
         || !assets_idx_valid_ref(p->author, pool_len)
         || !assets_idx_valid_ref(p->version, pool_len)
         || !assets_idx_valid_ref(p->disk_path, pool_len))
            return false;
        if (assets_str_has_ctrl(assets_catalog_str(cat, p->pack_id))) return false;
        if (!isfinite(p->color.min_redness)
         || !isfinite(p->color.red_tolerance)
         || !isfinite(p->color.min_saturation))
            return false;
        if (p->entry_count > cat->entries.len) return false;
    }

    for (uint32_t i = 0; i < cat->sources.len; ++i) {
        const struct assets_source_stamp *s = &cat->sources.v[i];
        if (!assets_idx_valid_ref(s->path, pool_len)) return false;
        if (s->pack_ix >= cat->packs.len) return false;
        if (s->entries.start > cat->entries.len || s->entries.count > cat->entries.len - s->entries.start)
            return false;
    }

    for (uint32_t i = 0; i < cat->links.len; ++i) {
        if (cat->links.v[i].target == asset_id_nil || cat->links.v[i].kind >= asset_link_len)
            return false;
    }

    for (uint32_t i = 0; i < cat->asset_tags.len; ++i) {
        if (cat->asset_tags.v[i] >= cat->tags.len) return false;
    }

    locus_cleanup(arr_cleanup) arr(uint32_t) pack_counts = {0};
    if (cat->packs.len) arr_resize(&pack_counts, cat->packs.len);
    locus_cleanup(arr_cleanup) arr(uint32_t) tag_seen = {0};
    if (cat->tags.len) arr_resize(&tag_seen, cat->tags.len);

    size_t total_tag_refs = 0;
    for (uint32_t i = 0; i < cat->entries.len; ++i) {
        const struct assets_entry_rec *e = &cat->entries.v[i];
        if (e->id == asset_id_nil) return false;
        if (!assets_idx_valid_ref(e->uri, pool_len)
         || !assets_idx_valid_ref(e->name, pool_len)
         || !assets_idx_valid_ref(e->rel_path, pool_len)
         || !assets_idx_valid_ref(e->disk_path, pool_len))
            return false;
        if (assets_str_has_ctrl(assets_catalog_str(cat, e->uri))) return false;
        if (e->pack_ix >= cat->packs.len || e->kind >= asset_kind_len) return false;
        pack_counts.v[e->pack_ix]++;

        if (e->tags.off > cat->asset_tags.len || e->tags.len > cat->asset_tags.len - e->tags.off)
            return false;
        if (ckd_add(&total_tag_refs, total_tag_refs, e->tags.len)
         || total_tag_refs > cat->asset_tags.len)
            return false;
        uint32_t stamp = i + 1U;
        for (uint32_t k = 0; k < e->tags.len; ++k) {
            uint32_t tid = cat->asset_tags.v[e->tags.off + k];
            if (tag_seen.v[tid] == stamp) return false;
            tag_seen.v[tid] = stamp;
        }
        if (e->links.off > cat->links.len || e->links.len > cat->links.len - e->links.off)
            return false;
    }

    for (uint32_t i = 0; i < cat->packs.len; ++i) {
        if (pack_counts.v[i] != cat->packs.v[i].entry_count) return false;
    }

    *tag_refs_out = total_tag_refs;
    return true;
}

static uint64_t assets_entry_name_meta(struct str name)
{
    uint64_t mask = 0;
    size_t cur_word = 0;
    size_t max_word = 0;
    for (size_t i = 0; i < name.len; ++i) {
        unsigned char c = (unsigned char) str_lower_case(name.str[i]);
        if (c >= 'a' && c <= 'z') {
            mask |= 1ULL << (c - 'a');
            cur_word++;
            if (cur_word > max_word) max_word = cur_word;
        }
        else if (c >= '0' && c <= '9') {
            mask |= 1ULL << (26U + (c - '0'));
            cur_word++;
            if (cur_word > max_word) max_word = cur_word;
        }
        else {
            cur_word = 0;
        }
    }
    uint8_t max_u8 = (uint8_t) locus_min(max_word, (size_t) UINT8_MAX);
    return mask | ((uint64_t) max_u8 << 56);
}

static bool assets_idx_build_indexes(struct assets_catalog *cat, size_t total_tag_refs)
{
    if (cat->entries.len) {
        htable_reserve(&cat->by_id, cat->entries.len);
        arr_resize(&cat->search_meta, cat->entries.len);
    }
    for (uint32_t i = 0; i < cat->entries.len; ++i) {
        const struct assets_entry_rec *e = &cat->entries.v[i];
        if (!htable_put(&cat->by_id, e->id, (uint64_t) i + 1U).ok) return false;
        cat->search_meta.v[i] = (struct assets_search_meta) {
            .name_mask = assets_entry_name_meta(assets_catalog_str(cat, e->name)),
            .rel_mask = str_alnum_mask_ci(assets_catalog_str(cat, e->rel_path)),
        };
    }

    if (cat->packs.len) htable_reserve(&cat->pack_idx.by_id, cat->packs.len);
    for (uint32_t i = 0; i < cat->packs.len; ++i) {
        struct str pid = assets_catalog_str(cat, cat->packs.v[i].pack_id);
        if (!htable_put(&cat->pack_idx.by_id, str_hash_key(pid), (uint64_t) i + 1U).ok)
            cat->pack_idx.has_dups = true;
    }

    if (cat->tags.len) htable_reserve(&cat->tag_idx.by_name, cat->tags.len);
    for (uint32_t i = 0; i < cat->tags.len; ++i) {
        struct str tname = assets_catalog_str(cat, cat->tags.v[i]);
        (void) htable_put(&cat->tag_idx.by_name, str_hash_key_ci(tname), (uint64_t) i + 1U);
    }

    arr_resize(&cat->tag_idx.ranges, cat->tags.len);
    for (uint32_t i = 0; i < cat->entries.len; ++i) {
        const struct assets_entry_rec *e = &cat->entries.v[i];
        for (uint32_t k = 0; k < e->tags.len; ++k)
            cat->tag_idx.ranges.v[cat->asset_tags.v[e->tags.off + k]].len++;
    }

    uint32_t cursor = 0;
    for (uint32_t i = 0; i < cat->tags.len; ++i) {
        uint32_t count = cat->tag_idx.ranges.v[i].len;
        cat->tag_idx.ranges.v[i].off = cursor;
        cat->tag_idx.ranges.v[i].len = 0;
        cursor += count;
    }

    arr_resize(&cat->tag_idx.postings, total_tag_refs);
    for (uint32_t i = 0; i < cat->entries.len; ++i) {
        const struct assets_entry_rec *e = &cat->entries.v[i];
        for (uint32_t k = 0; k < e->tags.len; ++k) {
            struct assets_range *r = &cat->tag_idx.ranges.v[cat->asset_tags.v[e->tags.off + k]];
            cat->tag_idx.postings.v[r->off + r->len++] = i;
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
    arr_free(&cat->search_meta);
    htable_free(&cat->pack_idx.by_id);
    htable_free(&cat->tag_idx.by_name);
    arr_free(&cat->tag_idx.ranges);
    arr_free(&cat->tag_idx.postings);
    bits_free(&cat->pack_idx.disabled);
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
    bits_free(&cat->pack_idx.disabled);
    if (!cat->packs.len || !cfg || !cfg->disabled_packs.len) return;

    bits_grow(&cat->pack_idx.disabled, cat->packs.len);
    for (uint32_t i = 0; i < cat->packs.len; ++i) {
        struct str pid = assets_catalog_str(cat, cat->packs.v[i].pack_id);
        if (assets_cfg_is_pack_disabled(cfg, pid))
            bits_set(&cat->pack_idx.disabled, i);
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

    uint64_t key = str_hash_key_ci(tag);
    struct htable_ret r = htable_get(&b->tag_map, key);
    if (r.ok) return (uint32_t) (r.value - 1U);

    locus_cleanup(strbuf_free) struct strbuf lower = strbuf_from(tag);
    strbuf_to_lower(&lower);

    assert(b->tags.len < UINT32_MAX);
    uint32_t ix = (uint32_t) b->tags.len;
    struct assets_str_ref ref = assets_builder_add_str(b, strbuf_str(&lower));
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
    return &cat->entries.v[r.value - 1U];
}

// Pack/tag lookups rely on 64-bit wyhash uniqueness at Locus's scale (see utils/hash.h).
uint32_t assets_catalog_find_pack(
        const struct assets_catalog *cat, struct str pack_id)
{
    assert(cat);
    struct htable_ret r = htable_get(&cat->pack_idx.by_id, str_hash_key(pack_id));
    return r.ok ? (uint32_t) (r.value - 1U) : UINT32_MAX;
}

uint32_t assets_catalog_find_tag(
        const struct assets_catalog *cat, struct str tag)
{
    assert(cat);
    struct htable_ret r = htable_get(&cat->tag_idx.by_name, str_hash_key_ci(tag));
    return r.ok ? (uint32_t) (r.value - 1U) : UINT32_MAX;
}


// -----------------------------------------------------------------------------
// encode, save, & open
// -----------------------------------------------------------------------------

static bool assets_idx_plan_sec(
        size_t *cursor, size_t count, size_t elem_size,
        struct assets_range *out)
{
    if (count > UINT32_MAX || *cursor > UINT32_MAX) return false;
    size_t bytes = 0;
    if (ckd_mul(&bytes, count, elem_size)) return false;

    size_t end = 0;
    size_t next = 0;
    if (ckd_add(&end, *cursor, bytes) || !align_up(end, assets_idx_align, &next))
        return false;

    *out = (struct assets_range) { .off = (uint32_t) *cursor, .len = (uint32_t) count };
    *cursor = next;
    return true;
}

bool assets_idx_encode(
        const struct assets_catalog_builder *b, struct strbuf *out)
{
    assert(b && out);
    strbuf_clear(out);

    struct assets_idx_hdr hdr = {
        .magic = assets_idx_magic,
        .version = assets_idx_version,
    };
    size_t cursor = sizeof(hdr);

    if (!assets_idx_plan_sec(&cursor, b->sources.len, sizeof(*b->sources.v), &hdr.sources)
     || !assets_idx_plan_sec(&cursor, b->packs.len, sizeof(*b->packs.v), &hdr.packs)
     || !assets_idx_plan_sec(&cursor, b->entries.len, sizeof(*b->entries.v), &hdr.entries)
     || !assets_idx_plan_sec(&cursor, b->tags.len, sizeof(*b->tags.v), &hdr.tags)
     || !assets_idx_plan_sec(&cursor, b->asset_tags.len, sizeof(*b->asset_tags.v), &hdr.asset_tags)
     || !assets_idx_plan_sec(&cursor, b->links.len, sizeof(*b->links.v), &hdr.links)
     || !assets_idx_plan_sec(&cursor, b->pool.len, 1U, &hdr.pool))
        return false;

    hdr.file_size = (uint64_t) cursor;
    char *dst = strbuf_grow_tail(out, cursor);
    memset(dst, 0, cursor);

    if (b->sources.len)
        memcpy(dst + hdr.sources.off, b->sources.v, b->sources.len * sizeof(*b->sources.v));
    if (b->packs.len)
        memcpy(dst + hdr.packs.off, b->packs.v, b->packs.len * sizeof(*b->packs.v));
    if (b->entries.len)
        memcpy(dst + hdr.entries.off, b->entries.v, b->entries.len * sizeof(*b->entries.v));
    if (b->tags.len)
        memcpy(dst + hdr.tags.off, b->tags.v, b->tags.len * sizeof(*b->tags.v));
    if (b->asset_tags.len)
        memcpy(dst + hdr.asset_tags.off, b->asset_tags.v, b->asset_tags.len * sizeof(*b->asset_tags.v));
    if (b->links.len)
        memcpy(dst + hdr.links.off, b->links.v, b->links.len * sizeof(*b->links.v));
    if (b->pool.len)
        memcpy(dst + hdr.pool.off, b->pool.str, b->pool.len);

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
    if (!assets_idx_load_blob(out->map.ptr, out->map.len, out)) {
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
    struct assets_idx_hdr hdr = {0};
    if (!data || len < sizeof(hdr)) return false;

    memcpy(&hdr, data, sizeof(hdr));
    if (hdr.magic != assets_idx_magic || hdr.version != assets_idx_version) return false;
    if (hdr.file_size != (uint64_t) len) return false;

    strbuf_set(&out->owned, make_str(data, len));
    assert(is_aligned_ptr(out->owned.str, assets_idx_align));
    if (!assets_idx_load_blob((const uint8_t *) out->owned.str, out->owned.len, out)) {
        assets_catalog_free(out);
        return false;
    }
    return true;
}
