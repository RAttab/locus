/* scan.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// scan state, progress, & dimension probing
// -----------------------------------------------------------------------------

// Read at most 64 KiB when probing image dimensions without full pixel decode
// (covers standard PNG/WebP/JPEG headers; oversized EXIF/ICC prefixes leave dims 0).
constexpr size_t scan_probe_bytes = 65536U;

struct scan_state
{
    const struct assets_cfg *cfg;
    const struct assets_catalog *prev;
    struct assets_scan_ctx *ctx;
    struct assets_catalog_builder *out;
    struct hset *seen_ids;
    struct htable prev_sources;
};

static inline bool scan_cancelled(const struct assets_scan_ctx *ctx)
{
    return ctx && atomic_load_explicit(&ctx->cancelled, memory_order_relaxed);
}

static inline void scan_add_sources_done(struct assets_scan_ctx *ctx, uint32_t n)
{
    if (ctx && n) atomic_fetch_add_explicit(&ctx->sources.done, n, memory_order_relaxed);
}

static inline void scan_add_assets_done(struct assets_scan_ctx *ctx, uint32_t n)
{
    if (ctx && n) atomic_fetch_add_explicit(&ctx->assets_done, n, memory_order_relaxed);
}

static inline void scan_inc_packs_error(struct assets_scan_ctx *ctx)
{
    if (ctx) atomic_fetch_add_explicit(&ctx->packs_error, 1U, memory_order_relaxed);
}

static void scan_probe_mem(
        const void *data, uint64_t size, uint32_t *w_out, uint32_t *h_out)
{
    *w_out = 0;
    *h_out = 0;
    if (!data || !size) return;

    size_t len = (size_t) locus_min(size, (uint64_t) scan_probe_bytes);
    struct image_info info = {0};
    if (!image_probe(data, len, &info)) return;
    *w_out = info.w;
    *h_out = info.h;
}


// -----------------------------------------------------------------------------
// incremental prev lookup & cached pack copy
// -----------------------------------------------------------------------------

static void scan_prev_build(struct scan_state *st)
{
    const struct assets_catalog *prev = st->prev;
    if (!prev || !prev->sources.len) return;

    htable_reserve(&st->prev_sources, prev->sources.len);
    for (uint32_t i = 0; i < prev->sources.len; ++i) {
        const struct assets_source_stamp *s = &prev->sources.v[i];
        struct str p = assets_catalog_str(prev, s->path);
        if (!p.len) continue;
        (void) htable_put(&st->prev_sources, str_hash_key(p), (uint64_t) i + 1U);
    }
}

// Relies on 64-bit wyhash uniqueness at Locus's scale (see utils/hash.h).
static const struct assets_source_stamp *scan_find_prev_source(
        const struct scan_state *st, struct str path, bool is_pack)
{
    const struct assets_catalog *prev = st->prev;
    if (!prev || !prev->sources.len || !path.len) return nullptr;

    struct htable_ret r = htable_get(&st->prev_sources, str_hash_key(path));
    if (!r.ok) return nullptr;

    uint32_t ix = (uint32_t) (r.value - 1U);
    const struct assets_source_stamp *s = &prev->sources.v[ix];
    return ((bool) s->is_pack_file == is_pack) ? s : nullptr;
}

static void scan_copy_cached_entry(
        struct scan_state *st, const struct assets_entry_rec *pe, uint32_t new_pack_ix)
{
    const struct assets_catalog *prev = st->prev;
    struct assets_catalog_builder *out = st->out;

    uint32_t tag_off = (uint32_t) out->asset_tags.len;
    uint32_t tag_len = 0;
    for (uint32_t k = 0; k < pe->tags.len; ++k) {
        uint32_t tix = assets_builder_intern_tag(out, assets_catalog_entry_tag(prev, pe, k));
        if (tix != UINT32_MAX) {
            arr_push(&out->asset_tags, tix);
            tag_len++;
        }
    }

    uint32_t link_off = (uint32_t) out->links.len;
    if (pe->links.len)
        arr_append(&out->links, &prev->links.v[pe->links.off], pe->links.len);

    struct assets_entry_rec rec = {
        .id = pe->id,
        .uri = assets_builder_add_str(out, assets_catalog_str(prev, pe->uri)),
        .name = assets_builder_add_str(out, assets_catalog_str(prev, pe->name)),
        .rel_path = assets_builder_add_str(out, assets_catalog_str(prev, pe->rel_path)),
        .disk_path = assets_builder_add_str(out, assets_catalog_str(prev, pe->disk_path)),
        .pck = pe->pck,
        .pack_ix = new_pack_ix,
        .w = pe->w,
        .h = pe->h,
        .tags = { .off = tag_off, .len = tag_len },
        .links = { .off = pe->links.len ? link_off : 0U, .len = pe->links.len },
        .kind = pe->kind,
        .flags = pe->flags,
    };
    arr_push(&out->entries, rec);
}

static void scan_copy_cached_pack(
        struct scan_state *st, const struct assets_source_stamp *ps, uint32_t root_ix)
{
    const struct assets_catalog *prev = st->prev;
    struct assets_catalog_builder *out = st->out;
    const struct assets_pack_rec *pp = &prev->packs.v[ps->pack_ix];

    uint32_t pack_ix = (uint32_t) out->packs.len;
    struct assets_pack_rec pack = {
        .pack_id = assets_builder_add_str(out, assets_catalog_str(prev, pp->pack_id)),
        .name = assets_builder_add_str(out, assets_catalog_str(prev, pp->name)),
        .author = assets_builder_add_str(out, assets_catalog_str(prev, pp->author)),
        .version = assets_builder_add_str(out, assets_catalog_str(prev, pp->version)),
        .disk_path = assets_builder_add_str(out, assets_catalog_str(prev, pp->disk_path)),
        .color = pp->color,
        .root_ix = root_ix,
        .has_color = pp->has_color,
        .is_pack_file = 1U,
    };

    uint32_t entry_start = (uint32_t) out->entries.len;
    uint32_t copied = 0;
    for (uint32_t i = 0; i < ps->entries.count; ++i) {
        const struct assets_entry_rec *pe = &prev->entries.v[ps->entries.start + i];
        if (hset_test(st->seen_ids, pe->id)) continue;
        st->seen_ids = hset_put(st->seen_ids, pe->id);
        scan_copy_cached_entry(st, pe, pack_ix);
        copied++;
    }

    pack.entry_count = copied;
    arr_push(&out->packs, pack);
    // Omit source stamp when shadowed so removing the shadowing pack triggers a full rescan.
    if (copied == ps->entries.count) {
        arr_push(&out->sources, (struct assets_source_stamp) {
            .path = assets_builder_add_str(out, assets_catalog_str(prev, ps->path)),
            .size = ps->size,
            .mtime = ps->mtime,
            .pack_ix = pack_ix,
            .entries = { .start = entry_start, .count = copied },
            .is_pack_file = 1U,
        });
    }

    scan_add_sources_done(st->ctx, 1U);
    scan_add_assets_done(st->ctx, copied);
}


// -----------------------------------------------------------------------------
// pack entry emission
// -----------------------------------------------------------------------------

typedef arr(uint32_t) scan_u32_arr;

struct scan_pack_emit_res
{
    uint32_t added;
    bool shadowed;
};

static inline void scan_hset_cleanup(struct hset **s)
{
    hset_free(*s);
    *s = nullptr;
}

struct scan_entry_args
{
    asset_id id;
    struct str uri, name, rel, disk_path;
    struct { uint64_t off, size; } pck;
    uint32_t pack_ix, w, h;
    struct { uint32_t off, len; } tag;
    enum asset_kind kind;
    enum asset_flags flags;
};

static void scan_build_uri(
        struct strbuf *dst, struct str scheme, struct str scope, struct str rel)
{
    strbuf_set(dst, scheme);
    strbuf_append(dst, scope);
    strbuf_push(dst, '/');
    strbuf_append(dst, rel);
}

static uint32_t scan_emit_entry(struct scan_state *st, struct scan_entry_args a)
{
    struct str name = a.name.len ? a.name : path_stem(a.rel);
    uint32_t entry_ix = (uint32_t) st->out->entries.len;
    arr_push(&st->out->entries, (struct assets_entry_rec) {
        .id = a.id,
        .uri = assets_builder_add_str(st->out, a.uri),
        .name = assets_builder_add_str(st->out, name),
        .rel_path = assets_builder_add_str(st->out, a.rel),
        .disk_path = assets_builder_add_str(st->out, a.disk_path),
        .pck = { .off = a.pck.off, .size = a.pck.size },
        .pack_ix = a.pack_ix,
        .w = a.w,
        .h = a.h,
        .tags = { .off = a.tag.off, .len = a.tag.len },
        .kind = a.kind,
        .flags = a.flags,
    });
    scan_add_assets_done(st->ctx, 1U);
    return entry_ix;
}

static void scan_push_unique_tag(
        struct assets_catalog_builder *out, scan_u32_arr *added,
        struct str tag, uint32_t *tag_len_out)
{
    uint32_t tix = assets_builder_intern_tag(out, tag);
    if (tix == UINT32_MAX) return;
    for (size_t j = 0; j < added->len; ++j) {
        if (added->v[j] == tix) return;
    }
    arr_push(added, tix);
    arr_push(&out->asset_tags, tix);
    (*tag_len_out)++;
}

static void scan_append_meta_tags(
        struct assets_catalog_builder *out,
        const struct scan_pack_meta *meta, const struct scan_path_meta *pm,
        uint32_t *tag_off_out, uint32_t *tag_len_out)
{
    *tag_off_out = (uint32_t) out->asset_tags.len;
    *tag_len_out = 0;
    if (!pm) return;

    locus_cleanup(arr_cleanup) scan_u32_arr added = {0};
    for (size_t i = 0; i < pm->tags.len; ++i) {
        struct str t = assets_pool_str(strbuf_str(&meta->pool), pm->tags.v[i]);
        scan_push_unique_tag(out, &added, t, tag_len_out);
    }
}

static bool scan_emit_pack_entries(
        struct scan_state *st, const struct assets_pck *pck,
        const struct scan_pack_hdr *hdr, const struct scan_pack_meta *meta,
        struct str disk_path, uint32_t pack_ix, struct scan_pack_emit_res *out)
{
    *out = (struct scan_pack_emit_res) {0};
    struct str prefix = strbuf_str(&hdr->prefix);
    struct str pack_id = strbuf_str(&hdr->id);
    locus_cleanup(strbuf_free) struct strbuf rel = {0};
    locus_cleanup(strbuf_free) struct strbuf rel_lower = {0};
    locus_cleanup(strbuf_free) struct strbuf uri = {0};
    locus_cleanup(scan_hset_cleanup) struct hset *pack_seen = nullptr;

    for (size_t i = 0; i < pck->entries.len; ++i) {
        if ((i & 63U) == 0 && scan_cancelled(st->ctx)) return false;

        const struct assets_pck_entry *pe = &pck->entries.v[i];
        scan_norm_dd_rel(pe->path, prefix, &rel);
        struct str r = strbuf_str(&rel);
        if (image_detect_ext(r) == image_format_nil) continue;

        enum asset_kind kind = asset_kind_nil;
        enum asset_flags flags = asset_flag_nil;
        if (!scan_classify_dd(r, &kind, &flags)) continue;

        scan_build_uri(&uri, str_lit("dd:"), pack_id, r);
        struct str u = strbuf_str(&uri);
        if (assets_str_has_ctrl(u)) continue;

        asset_id id = assets_uri_id(u);
        if (hset_test(st->seen_ids, id)) {
            if (!hset_test(pack_seen, id)) out->shadowed = true;
            continue;
        }
        st->seen_ids = hset_put(st->seen_ids, id);
        pack_seen = hset_put(pack_seen, id);

        strbuf_set(&rel_lower, r);
        strbuf_to_lower(&rel_lower);
        const struct scan_path_meta *pm = scan_meta_find(meta, strbuf_str(&rel_lower));
        if (pm && pm->colorable) flags |= asset_flag_colorable;
        flags |= asset_flag_from_pack;

        uint32_t w = 0, h = 0, tag_off = 0, tag_len = 0;
        scan_probe_mem(pe->data, pe->size, &w, &h);
        scan_append_meta_tags(st->out, meta, pm, &tag_off, &tag_len);

        scan_emit_entry(st, (struct scan_entry_args) {
            .id = id, .uri = u, .rel = r, .disk_path = disk_path,
            .pck = { .off = pe->off, .size = pe->size }, .pack_ix = pack_ix,
            .w = w, .h = h, .tag = { .off = tag_off, .len = tag_len },
            .kind = kind, .flags = flags,
        });
        out->added++;
    }

    return true;
}

struct scan_pack_record
{
    const struct scan_pack_hdr *hdr;
    struct str disk_path;
    uint64_t size;
    int64_t mtime;
    uint32_t root_ix;
    uint32_t pack_ix;
    struct { uint32_t start, count; } entries;
    bool shadowed;
};

static void scan_record_pack(struct scan_state *st, const struct scan_pack_record *rec)
{
    assets_scan_link_range(st->out, rec->entries.start, rec->entries.count);
    arr_push(&st->out->packs, (struct assets_pack_rec) {
        .pack_id = assets_builder_add_str(st->out, strbuf_str(&rec->hdr->id)),
        .name = assets_builder_add_str(st->out, strbuf_str(&rec->hdr->name)),
        .author = assets_builder_add_str(st->out, strbuf_str(&rec->hdr->author)),
        .version = assets_builder_add_str(st->out, strbuf_str(&rec->hdr->version)),
        .disk_path = assets_builder_add_str(st->out, rec->disk_path),
        .color = {
            .min_redness = rec->hdr->color.min_redness,
            .red_tolerance = rec->hdr->color.red_tolerance,
            .min_saturation = rec->hdr->color.min_saturation,
        },
        .root_ix = rec->root_ix,
        .entry_count = rec->entries.count,
        .has_color = rec->hdr->color.enabled ? 1U : 0U,
        .is_pack_file = 1U,
    });
    if (!rec->shadowed) {
        arr_push(&st->out->sources, (struct assets_source_stamp) {
            .path = assets_builder_add_str(st->out, rec->disk_path),
            .size = rec->size,
            .mtime = rec->mtime,
            .pack_ix = rec->pack_ix,
            .entries = { .start = rec->entries.start, .count = rec->entries.count },
            .is_pack_file = 1U,
        });
    }
    scan_add_sources_done(st->ctx, 1U);
}

static bool scan_process_pack(
        struct scan_state *st, struct str disk_path, uint32_t root_ix,
        uint64_t walk_size, int64_t walk_mtime)
{
    if (scan_cancelled(st->ctx)) return false;

    const struct assets_source_stamp *ps = scan_find_prev_source(st, disk_path, true);
    if (ps && ps->size == walk_size && ps->mtime == walk_mtime) {
        scan_copy_cached_pack(st, ps, root_ix);
        return true;
    }

    struct file_info finfo = {0};
    locus_cleanup(assets_pck_close) struct assets_pck pck = {0};
    if (!file_stat(disk_path, &finfo) || !assets_pck_open(disk_path, &pck)) {
        scan_inc_packs_error(st->ctx);
        scan_add_sources_done(st->ctx, 1U);
        return true;
    }

    locus_cleanup(scan_pack_hdr_free) struct scan_pack_hdr hdr = {0};
    locus_cleanup(scan_pack_meta_free) struct scan_pack_meta meta = {0};
    if (!scan_parse_pack_json(&pck, disk_path, &hdr)) {
        scan_inc_packs_error(st->ctx);
        scan_add_sources_done(st->ctx, 1U);
        return true;
    }
    scan_parse_dd_meta(&pck, &hdr, &meta);

    uint32_t pack_ix = (uint32_t) st->out->packs.len;
    uint32_t entry_start = (uint32_t) st->out->entries.len;
    struct scan_pack_emit_res emit = {0};

    bool ok = scan_emit_pack_entries(
            st, &pck, &hdr, &meta, disk_path, pack_ix, &emit);
    if (!ok) return false;

    scan_record_pack(st, &(struct scan_pack_record) {
        .hdr = &hdr, .disk_path = disk_path,
        .size = finfo.size, .mtime = finfo.mtime,
        .root_ix = root_ix, .pack_ix = pack_ix,
        .entries = { .start = entry_start, .count = emit.added },
        .shadowed = emit.shadowed,
    });
    return true;
}


// -----------------------------------------------------------------------------
// loose file scanning & dir_walk collection
// -----------------------------------------------------------------------------

struct scan_file_item
{
    uint32_t root_ix;
    struct strbuf path;
    struct strbuf rel_path;
    uint64_t size;
    int64_t mtime;
};

typedef arr(struct scan_file_item) scan_file_item_arr;

struct scan_walk_ctx
{
    struct assets_scan_ctx *scan_ctx;
    uint32_t root_ix;
    scan_file_item_arr *packs;
    scan_file_item_arr *loose;
    scan_file_item_arr *prefabs;
};

static void scan_file_items_free(scan_file_item_arr *items)
{
    for (size_t i = 0; i < items->len; ++i) {
        strbuf_free(&items->v[i].path);
        strbuf_free(&items->v[i].rel_path);
    }
    arr_free(items);
}

static int scan_file_item_cmp(const void *a_raw, const void *b_raw)
{
    const struct scan_file_item *a = a_raw;
    const struct scan_file_item *b = b_raw;
    if (a->root_ix != b->root_ix) return (a->root_ix > b->root_ix) - (a->root_ix < b->root_ix);
    return str_cmp(strbuf_str(&a->rel_path), strbuf_str(&b->rel_path));
}

static enum dir_walk_ctrl scan_walk_cb(const struct dir_walk_entry *e, void *raw)
{
    struct scan_walk_ctx *wc = raw;
    if (scan_cancelled(wc->scan_ctx)) return dir_walk_stop;
    if (e->info.is_dir || !e->info.is_file) return dir_walk_continue;

    scan_file_item_arr *dst = nullptr;
    if (wc->prefabs) {
        if (path_has_ext(e->name, str_lit("prefab"))) dst = wc->prefabs;
    }
    else if (path_has_ext(e->name, str_lit("dungeondraft_pack"))) {
        dst = wc->packs;
    }
    else if (image_detect_ext(e->name) != image_format_nil) {
        dst = wc->loose;
    }
    if (!dst) return dir_walk_continue;

    struct scan_file_item item = {
        .root_ix = wc->root_ix,
        .path = strbuf_from(e->path),
        .rel_path = strbuf_from(e->rel_path),
        .size = e->info.size,
        .mtime = e->info.mtime,
    };
    arr_push(dst, item);
    return dir_walk_continue;
}

static void scan_append_loose_tags(
        struct assets_catalog_builder *out, struct str rel,
        uint32_t *tag_off_out, uint32_t *tag_len_out)
{
    *tag_off_out = (uint32_t) out->asset_tags.len;
    *tag_len_out = 0;

    struct str parent = path_parent(rel);
    if (str_eq(parent, str_lit("."))) return;

    locus_cleanup(arr_cleanup) scan_u32_arr added = {0};
    struct str it = parent, seg = {0};
    while (str_next_token(&it, '/', &seg))
        scan_push_unique_tag(out, &added, seg, tag_len_out);
}

static void scan_probe_loose_dims(
        struct scan_state *st, const struct scan_file_item *item,
        uint32_t *w_out, uint32_t *h_out)
{
    const struct assets_source_stamp *ps =
        scan_find_prev_source(st, strbuf_str(&item->path), false);
    if (ps && ps->size == item->size && ps->mtime == item->mtime && ps->entries.count == 1U) {
        const struct assets_entry_rec *pe = &st->prev->entries.v[ps->entries.start];
        *w_out = pe->w;
        *h_out = pe->h;
        return;
    }

    locus_cleanup(mfile_close) struct mfile mf = mfile_open(strbuf_str(&item->path));
    scan_probe_mem(mf.ptr, mf.len, w_out, h_out);
}

static bool scan_classify_loose(
        struct str rel, enum asset_kind fallback_kind,
        bool *is_dd_out, enum asset_kind *kind_out, enum asset_flags *flags_out)
{
    bool is_dd = str_starts_with_ci(rel, str_lit("textures/"));
    *is_dd_out = is_dd;
    if (is_dd) return scan_classify_dd(rel, kind_out, flags_out);
    if (scan_has_seg_ci(rel, str_lit("thumbnails"))) return false;

    *kind_out = fallback_kind;
    *flags_out = scan_path_is_colorable(rel) ? asset_flag_colorable : asset_flag_nil;
    return true;
}

static uint32_t scan_ensure_loose_pack(
        struct scan_state *st, uint32_t pack_ix, uint32_t root_ix,
        struct str root_id, struct str root_disk_path)
{
    if (pack_ix != UINT32_MAX) return pack_ix;
    uint32_t ix = (uint32_t) st->out->packs.len;
    arr_push(&st->out->packs, (struct assets_pack_rec) {
        .pack_id = assets_builder_add_str(st->out, root_id),
        .name = assets_builder_add_str(st->out, root_id),
        .author = assets_builder_add_str(st->out, str_lit("Local")),
        .disk_path = assets_builder_add_str(st->out, root_disk_path),
        .root_ix = root_ix,
        .is_pack_file = 0U,
    });
    return ix;
}

struct scan_loose_root_ctx
{
    uint32_t ix;
    struct str id;
    struct str disk_path;
    enum asset_kind fallback_kind;
    uint32_t *pack_ix;
    struct strbuf *uri;
};

static bool scan_process_loose_item(
        struct scan_state *st, const struct scan_file_item *it,
        const struct scan_loose_root_ctx *root)
{
    struct str rel = strbuf_str(&it->rel_path);
    bool is_dd = false;
    enum asset_kind kind = root->fallback_kind;
    enum asset_flags flags = asset_flag_nil;
    if (!scan_classify_loose(rel, root->fallback_kind, &is_dd, &kind, &flags)) {
        scan_add_sources_done(st->ctx, 1U);
        return false;
    }

    scan_build_uri(root->uri, str_lit("fs:"), root->id, rel);
    struct str u = strbuf_str(root->uri);
    if (assets_str_has_ctrl(u)) {
        scan_add_sources_done(st->ctx, 1U);
        return false;
    }
    asset_id id = assets_uri_id(u);
    if (hset_test(st->seen_ids, id)) {
        scan_add_sources_done(st->ctx, 1U);
        return false;
    }
    st->seen_ids = hset_put(st->seen_ids, id);
    *root->pack_ix = scan_ensure_loose_pack(
            st, *root->pack_ix, root->ix, root->id, root->disk_path);

    uint32_t w = 0, h = 0, tag_off = 0, tag_len = 0;
    scan_probe_loose_dims(st, it, &w, &h);
    if (!is_dd) scan_append_loose_tags(st->out, rel, &tag_off, &tag_len);

    uint32_t entry_ix = scan_emit_entry(st, (struct scan_entry_args) {
        .id = id, .uri = strbuf_str(root->uri), .rel = rel,
        .disk_path = strbuf_str(&it->path), .pack_ix = *root->pack_ix,
        .w = w, .h = h, .tag = { .off = tag_off, .len = tag_len },
        .kind = kind, .flags = flags,
    });
    arr_push(&st->out->sources, (struct assets_source_stamp) {
        .path = assets_builder_add_str(st->out, strbuf_str(&it->path)),
        .size = it->size, .mtime = it->mtime, .pack_ix = *root->pack_ix,
        .entries = { .start = entry_ix, .count = 1U }, .is_pack_file = 0U,
    });
    scan_add_sources_done(st->ctx, 1U);
    return true;
}

static bool scan_process_loose_root(
        struct scan_state *st, const struct scan_file_item *items, size_t count,
        uint32_t root_ix, struct str root_disk_path)
{
    const struct assets_root_cfg *rcfg = &st->cfg->roots.v[root_ix];
    struct str root_id = strbuf_str(&rcfg->id);
    enum asset_kind fallback_kind = rcfg->default_kind
        ? rcfg->default_kind : asset_kind_object;

    uint32_t pack_ix = UINT32_MAX;
    uint32_t entry_start = (uint32_t) st->out->entries.len;
    uint32_t added = 0;
    locus_cleanup(strbuf_free) struct strbuf uri = {0};
    struct scan_loose_root_ctx root = {
        .ix = root_ix, .id = root_id, .disk_path = root_disk_path,
        .fallback_kind = fallback_kind, .pack_ix = &pack_ix, .uri = &uri,
    };

    for (size_t i = 0; i < count; ++i) {
        if (scan_cancelled(st->ctx)) return false;
        if (scan_process_loose_item(st, &items[i], &root)) added++;
    }

    if (pack_ix != UINT32_MAX) {
        st->out->packs.v[pack_ix].entry_count = added;
        assets_scan_link_range(st->out, entry_start, added);
    }
    return true;
}


// -----------------------------------------------------------------------------
// prefab scanning
// -----------------------------------------------------------------------------

static uint32_t scan_ensure_prefab_pack(
        struct scan_state *st, uint32_t pack_ix, struct str prefabs_dir)
{
    if (pack_ix != UINT32_MAX) return pack_ix;
    uint32_t ix = (uint32_t) st->out->packs.len;
    arr_push(&st->out->packs, (struct assets_pack_rec) {
        .pack_id = assets_builder_add_str(st->out, str_lit("prefabs")),
        .name = assets_builder_add_str(st->out, str_lit("Prefabs")),
        .disk_path = assets_builder_add_str(st->out, prefabs_dir),
        .root_ix = UINT32_MAX,
        .is_pack_file = 0U,
    });
    return ix;
}

static bool scan_try_cached_prefab(
        struct scan_state *st, const struct scan_file_item *it,
        struct str prefabs_dir, uint32_t *pack_ix, bool *handled)
{
    *handled = false;
    struct str disk_path = strbuf_str(&it->path);
    const struct assets_source_stamp *ps = scan_find_prev_source(st, disk_path, false);
    if (!ps || ps->size != it->size || ps->mtime != it->mtime || ps->entries.count != 1U)
        return false;

    const struct assets_entry_rec *pe = &st->prev->entries.v[ps->entries.start];
    if (pe->kind != asset_kind_prefab) return false;

    *handled = true;
    if (hset_test(st->seen_ids, pe->id)) {
        scan_add_sources_done(st->ctx, 1U);
        return false;
    }

    st->seen_ids = hset_put(st->seen_ids, pe->id);
    *pack_ix = scan_ensure_prefab_pack(st, *pack_ix, prefabs_dir);
    uint32_t entry_ix = (uint32_t) st->out->entries.len;
    scan_copy_cached_entry(st, pe, *pack_ix);
    arr_push(&st->out->sources, (struct assets_source_stamp) {
        .path = assets_builder_add_str(st->out, disk_path),
        .size = it->size, .mtime = it->mtime, .pack_ix = *pack_ix,
        .entries = { .start = entry_ix, .count = 1U }, .is_pack_file = 0U,
    });
    scan_add_assets_done(st->ctx, 1U);
    scan_add_sources_done(st->ctx, 1U);
    return true;
}

static void scan_append_prefab_tags(
        struct assets_catalog_builder *out, const strbuf_arr *tags,
        uint32_t *tag_off_out, uint32_t *tag_len_out)
{
    *tag_off_out = (uint32_t) out->asset_tags.len;
    *tag_len_out = 0;
    if (!tags->len) return;

    locus_cleanup(arr_cleanup) scan_u32_arr added = {0};
    for (size_t i = 0; i < tags->len; ++i)
        scan_push_unique_tag(out, &added, strbuf_str(&tags->v[i]), tag_len_out);
}

static bool scan_process_prefab_item(
        struct scan_state *st, const struct scan_file_item *it,
        struct str prefabs_dir, uint32_t *pack_ix, struct strbuf *uri)
{
    bool cached = false;
    bool added = !(st->ctx && st->ctx->force_prefabs)
        && scan_try_cached_prefab(st, it, prefabs_dir, pack_ix, &cached);
    if (cached) return added;

    struct str disk_path = strbuf_str(&it->path);
    locus_cleanup(mfile_close) struct mfile mf = mfile_open(disk_path);
    locus_cleanup(scan_prefab_meta_free) struct scan_prefab_meta meta = {0};
    if (mfile_is_nil(mf) || !scan_prefab_probe_mem(disk_path, mfile_str(mf), &meta)) {
        scan_add_sources_done(st->ctx, 1U);
        return false;
    }

    struct str rel = strbuf_str(&it->rel_path);
    struct str stem = path_stem(rel);
    strbuf_set(uri, str_lit("prefab:"));
    strbuf_append(uri, stem);
    struct str u = strbuf_str(uri);
    if (assets_str_has_ctrl(u)) {
        scan_add_sources_done(st->ctx, 1U);
        return false;
    }
    asset_id id = assets_uri_id(u);
    if (hset_test(st->seen_ids, id)) {
        scan_add_sources_done(st->ctx, 1U);
        return false;
    }

    st->seen_ids = hset_put(st->seen_ids, id);
    *pack_ix = scan_ensure_prefab_pack(st, *pack_ix, prefabs_dir);

    uint32_t tag_off = 0, tag_len = 0;
    scan_append_prefab_tags(st->out, &meta.tags, &tag_off, &tag_len);
    struct str name = strbuf_empty(&meta.name) ? stem : strbuf_str(&meta.name);
    uint32_t entry_ix = scan_emit_entry(st, (struct scan_entry_args) {
        .id = id, .uri = strbuf_str(uri), .name = name, .rel = rel,
        .disk_path = disk_path, .pack_ix = *pack_ix,
        .w = scan_prefab_dim_px(meta.dim.w), .h = scan_prefab_dim_px(meta.dim.h),
        .tag = { .off = tag_off, .len = tag_len },
        .kind = asset_kind_prefab, .flags = asset_flag_nil,
    });
    arr_push(&st->out->sources, (struct assets_source_stamp) {
        .path = assets_builder_add_str(st->out, disk_path),
        .size = it->size, .mtime = it->mtime, .pack_ix = *pack_ix,
        .entries = { .start = entry_ix, .count = 1U }, .is_pack_file = 0U,
    });
    scan_add_sources_done(st->ctx, 1U);
    return true;
}

static bool scan_process_prefabs(
        struct scan_state *st, const struct scan_file_item *items, size_t count,
        struct str prefabs_dir)
{
    uint32_t pack_ix = UINT32_MAX;
    uint32_t added = 0;
    locus_cleanup(strbuf_free) struct strbuf uri = {0};

    for (size_t i = 0; i < count; ++i) {
        if (scan_cancelled(st->ctx)) return false;
        if (scan_process_prefab_item(st, &items[i], prefabs_dir, &pack_ix, &uri))
            added++;
    }
    if (pack_ix != UINT32_MAX)
        st->out->packs.v[pack_ix].entry_count = added;
    return true;
}


// -----------------------------------------------------------------------------
// public scan entrypoint
// -----------------------------------------------------------------------------

void assets_scan_cancel(struct assets_scan_ctx *ctx)
{
    if (!ctx) return;
    atomic_store_explicit(&ctx->cancelled, true, memory_order_relaxed);
}

static void scan_init_ctx(struct assets_scan_ctx *ctx)
{
    if (!ctx) return;
    atomic_store_explicit(&ctx->sources.done, 0U, memory_order_relaxed);
    atomic_store_explicit(&ctx->sources.total, 0U, memory_order_relaxed);
    atomic_store_explicit(&ctx->assets_done, 0U, memory_order_relaxed);
    atomic_store_explicit(&ctx->packs_error, 0U, memory_order_relaxed);
}

struct scan_roots_out
{
    strbuf_arr *root_paths;
    struct strbuf *norm_prefabs;
    scan_file_item_arr *packs;
    scan_file_item_arr *loose;
    scan_file_item_arr *prefabs;
};

static bool scan_collect_prefabs(
        struct str prefabs_dir, struct assets_scan_ctx *ctx,
        struct scan_roots_out *out)
{
    if (str_empty(prefabs_dir)) return true;
    if (!assets_norm_root_path(prefabs_dir, out->norm_prefabs)) return true;

    struct str pdir = strbuf_str(out->norm_prefabs);
    if (!path_is_dir(pdir)) return true;

    struct scan_walk_ctx wc = {
        .scan_ctx = ctx, .root_ix = UINT32_MAX,
        .prefabs = out->prefabs,
    };
    (void) dir_walk(
            pdir, (struct dir_walk_opts) { .show_hidden = false, .max_depth = 1U },
            scan_walk_cb, &wc);
    return !scan_cancelled(ctx);
}

static bool scan_collect_roots(
        const struct assets_cfg *cfg, struct str prefabs_dir,
        struct assets_scan_ctx *ctx, struct scan_roots_out *out)
{
    arr_resize(out->root_paths, cfg->roots.len);
    for (size_t i = 0; i < cfg->roots.len; ++i) {
        if (scan_cancelled(ctx)) return false;

        const struct assets_root_cfg *r = &cfg->roots.v[i];
        if (!r->enabled) continue;

        if (!assets_norm_root_path(strbuf_str(&r->path), &out->root_paths->v[i])) continue;

        struct str rdir = strbuf_str(&out->root_paths->v[i]);
        if (!path_is_dir(rdir)) continue;

        struct scan_walk_ctx wc = {
            .scan_ctx = ctx, .root_ix = (uint32_t) i,
            .packs = out->packs, .loose = out->loose,
        };
        (void) dir_walk(
                rdir, (struct dir_walk_opts) { .show_hidden = false },
                scan_walk_cb, &wc);
        if (scan_cancelled(ctx)) return false;
    }

    if (!scan_collect_prefabs(prefabs_dir, ctx, out)) return false;

    arr_sort(out->packs, scan_file_item_cmp);
    arr_sort(out->loose, scan_file_item_cmp);
    arr_sort(out->prefabs, scan_file_item_cmp);
    if (ctx) {
        uint32_t total = (uint32_t) (out->packs->len + out->loose->len + out->prefabs->len);
        atomic_store_explicit(&ctx->sources.total, total, memory_order_relaxed);
    }
    return true;
}

bool assets_scan_build(
        const struct assets_cfg *cfg,
        struct str prefabs_dir,
        const struct assets_catalog *prev,
        struct assets_scan_ctx *ctx,
        struct assets_catalog_builder *out)
{
    assert(cfg && out);
    assets_catalog_builder_free(out);
    scan_init_ctx(ctx);

    locus_cleanup(scan_file_items_free) scan_file_item_arr packs = {0};
    locus_cleanup(scan_file_items_free) scan_file_item_arr loose = {0};
    locus_cleanup(scan_file_items_free) scan_file_item_arr prefabs = {0};
    locus_cleanup(strbuf_arr_free) strbuf_arr root_paths = {0};
    locus_cleanup(strbuf_free) struct strbuf norm_prefabs = {0};

    bool ok = scan_collect_roots(cfg, prefabs_dir, ctx, &(struct scan_roots_out) {
        .root_paths = &root_paths, .norm_prefabs = &norm_prefabs,
        .packs = &packs, .loose = &loose, .prefabs = &prefabs,
    });
    struct scan_state st = { .cfg = cfg, .prev = prev, .ctx = ctx, .out = out };
    if (ok) scan_prev_build(&st);

    for (size_t i = 0; ok && i < packs.len; ++i) {
        ok = scan_process_pack(
                &st, strbuf_str(&packs.v[i].path), packs.v[i].root_ix,
                packs.v[i].size, packs.v[i].mtime);
    }

    size_t pos = 0;
    while (ok && pos < loose.len) {
        uint32_t rix = loose.v[pos].root_ix;
        size_t end = pos + 1U;
        while (end < loose.len && loose.v[end].root_ix == rix) end++;
        ok = scan_process_loose_root(
                &st, &loose.v[pos], end - pos, rix, strbuf_str(&root_paths.v[rix]));
        pos = end;
    }

    if (ok && prefabs.len > 0)
        ok = scan_process_prefabs(&st, prefabs.v, prefabs.len, strbuf_str(&norm_prefabs));

    hset_free(st.seen_ids);
    htable_free(&st.prev_sources);

    if (!ok) assets_catalog_builder_free(out);
    return ok;
}
