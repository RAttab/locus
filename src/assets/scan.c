/* scan.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// incremental prev lookup & cached pack copy
// -----------------------------------------------------------------------------

static void scan_prev_build(struct scan_state *st)
{
    const struct assets_catalog *prev = st->prev;
    if (!prev || !prev->sources_len) return;

    htable_reserve(&st->prev_packs, prev->sources_len);
    htable_reserve(&st->prev_loose, prev->sources_len);

    for (uint32_t i = 0; i < prev->sources_len; ++i) {
        const struct assets_source_stamp *s = &prev->sources[i];
        struct str p = assets_catalog_str(prev, s->path);
        if (!p.len) continue;
        struct htable *dst = s->is_pack_file ? &st->prev_packs : &st->prev_loose;
        (void) htable_put(dst, assets_uri_id(p), (uint64_t) i + 1U);
    }
}

static const struct assets_source_stamp *scan_find_prev_source(
        const struct scan_state *st, struct str path, bool is_pack)
{
    const struct assets_catalog *prev = st->prev;
    if (!prev || !prev->sources_len || !path.len) return nullptr;

    const struct htable *ht = is_pack ? &st->prev_packs : &st->prev_loose;
    struct htable_ret r = htable_get(ht, assets_uri_id(path));
    if (!r.ok) return nullptr;

    uint32_t ix = (uint32_t) (r.value - 1U);
    const struct assets_source_stamp *s = &prev->sources[ix];
    if ((bool) s->is_pack_file == is_pack
     && str_eq(assets_catalog_str(prev, s->path), path))
        return s;

    for (uint32_t i = 0; i < prev->sources_len; ++i) {
        s = &prev->sources[i];
        if ((bool) s->is_pack_file == is_pack
         && str_eq(assets_catalog_str(prev, s->path), path))
            return s;
    }
    return nullptr;
}

static void scan_copy_cached_entry(
        struct scan_state *st, const struct assets_entry_rec *pe, uint32_t new_pack_ix)
{
    const struct assets_catalog *prev = st->prev;
    struct assets_catalog_builder *out = st->out;

    uint32_t tag_off = (uint32_t) out->asset_tags.len;
    uint32_t tag_len = 0;
    for (uint32_t k = 0; k < pe->tag_len; ++k) {
        struct str t = assets_catalog_str(prev, prev->tags[prev->asset_tags[pe->tag_off + k]]);
        uint32_t tix = assets_builder_intern_tag(out, t);
        if (tix != UINT32_MAX) {
            arr_push(&out->asset_tags, tix);
            tag_len++;
        }
    }

    uint32_t link_off = (uint32_t) out->links.len;
    if (pe->link_len)
        arr_append(&out->links, &prev->links[pe->link_off], pe->link_len);

    struct assets_entry_rec rec = {
        .id = pe->id,
        .uri = assets_builder_add_str(out, assets_catalog_str(prev, pe->uri)),
        .name = assets_builder_add_str(out, assets_catalog_str(prev, pe->name)),
        .rel_path = assets_builder_add_str(out, assets_catalog_str(prev, pe->rel_path)),
        .disk_path = assets_builder_add_str(out, assets_catalog_str(prev, pe->disk_path)),
        .pck_off = pe->pck_off,
        .pck_size = pe->pck_size,
        .pack_ix = new_pack_ix,
        .w = pe->w,
        .h = pe->h,
        .tag_off = tag_off,
        .tag_len = tag_len,
        .link_off = pe->link_len ? link_off : 0U,
        .link_len = pe->link_len,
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
    const struct assets_pack_rec *pp = &prev->packs[ps->pack_ix];

    uint32_t pack_ix = (uint32_t) out->packs.len;
    struct assets_pack_rec pack = {
        .pack_id = assets_builder_add_str(out, assets_catalog_str(prev, pp->pack_id)),
        .name = assets_builder_add_str(out, assets_catalog_str(prev, pp->name)),
        .author = assets_builder_add_str(out, assets_catalog_str(prev, pp->author)),
        .version = assets_builder_add_str(out, assets_catalog_str(prev, pp->version)),
        .disk_path = assets_builder_add_str(out, assets_catalog_str(prev, pp->disk_path)),
        .color_min_redness = pp->color_min_redness,
        .color_red_tolerance = pp->color_red_tolerance,
        .color_min_saturation = pp->color_min_saturation,
        .root_ix = root_ix,
        .color_enabled = pp->color_enabled,
        .is_pack_file = 1U,
    };

    uint32_t entry_start = (uint32_t) out->entries.len;
    uint32_t copied = 0;
    for (uint32_t i = 0; i < ps->entry_count; ++i) {
        const struct assets_entry_rec *pe = &prev->entries[ps->entry_start + i];
        if (hset_test(st->seen_ids, pe->id)) continue;
        st->seen_ids = hset_put(st->seen_ids, pe->id);
        scan_copy_cached_entry(st, pe, pack_ix);
        copied++;
    }

    pack.entry_count = copied;
    arr_push(&out->packs, pack);
    arr_push(&out->sources, (struct assets_source_stamp) {
        .path = assets_builder_add_str(out, assets_catalog_str(prev, ps->path)),
        .size = ps->size,
        .mtime = ps->mtime,
        .pack_ix = pack_ix,
        .entry_start = entry_start,
        .entry_count = copied,
        .is_pack_file = 1U,
    });

    scan_add_sources_done(st->ctx, 1U);
    scan_add_assets_done(st->ctx, copied);
}


// -----------------------------------------------------------------------------
// pack entry emission
// -----------------------------------------------------------------------------

typedef arr(uint32_t) scan_u32_arr;

struct scan_entry_args
{
    asset_id id;
    struct str uri, rel, disk_path;
    uint64_t pck_off, pck_size;
    uint32_t pack_ix, w, h, tag_off, tag_len;
    enum asset_kind kind;
    enum asset_flags flags;
};

static uint32_t scan_emit_entry(struct scan_state *st, struct scan_entry_args a)
{
    uint32_t entry_ix = (uint32_t) st->out->entries.len;
    arr_push(&st->out->entries, (struct assets_entry_rec) {
        .id = a.id,
        .uri = assets_builder_add_str(st->out, a.uri),
        .name = assets_builder_add_str(st->out, path_stem(a.rel)),
        .rel_path = assets_builder_add_str(st->out, a.rel),
        .disk_path = assets_builder_add_str(st->out, a.disk_path),
        .pck_off = a.pck_off,
        .pck_size = a.pck_size,
        .pack_ix = a.pack_ix,
        .w = a.w,
        .h = a.h,
        .tag_off = a.tag_off,
        .tag_len = a.tag_len,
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
        struct str t = make_str(meta->pool.str + pm->tags.v[i].off, pm->tags.v[i].len);
        scan_push_unique_tag(out, &added, t, tag_len_out);
    }
}

static bool scan_emit_pack_entries(
        struct scan_state *st, int fd, const struct assets_pck *pck,
        const struct scan_pack_hdr *hdr, const struct scan_pack_meta *meta,
        struct str disk_path, uint32_t pack_ix, uint32_t *added_out)
{
    struct str prefix = strbuf_str(&hdr->prefix);
    struct str pack_id = strbuf_str(&hdr->id);
    locus_cleanup(strbuf_free) struct strbuf rel = {0};
    locus_cleanup(strbuf_free) struct strbuf rel_lower = {0};
    locus_cleanup(strbuf_free) struct strbuf uri = {0};

    uint32_t added = 0;
    for (size_t i = 0; i < pck->entries.len; ++i) {
        if ((i & 63U) == 0 && scan_cancelled(st->ctx)) return false;

        const struct assets_pck_entry *pe = &pck->entries.v[i];
        scan_norm_dd_rel(assets_pck_entry_path(pck, pe), prefix, &rel);
        struct str r = strbuf_str(&rel);
        if (!scan_is_image_ext(r)) continue;

        enum asset_kind kind = asset_kind_nil;
        enum asset_flags flags = asset_flag_nil;
        if (!scan_classify_dd(r, &kind, &flags)) continue;

        strbuf_setf(&uri, "dd:%.*s/%.*s", str_fmt(pack_id), str_fmt(r));
        asset_id id = assets_uri_id(strbuf_str(&uri));
        if (hset_test(st->seen_ids, id)) continue;
        st->seen_ids = hset_put(st->seen_ids, id);

        strbuf_set(&rel_lower, r);
        strbuf_to_lower(&rel_lower);
        const struct scan_path_meta *pm = scan_meta_find(meta, strbuf_str(&rel_lower));
        if (pm && pm->colorable) flags |= asset_flag_colorable;
        flags |= asset_flag_from_pack;

        uint32_t w = 0, h = 0, tag_off = 0, tag_len = 0;
        scan_probe_fd(st, fd, pe->off, pe->size, &w, &h);
        scan_append_meta_tags(st->out, meta, pm, &tag_off, &tag_len);

        scan_emit_entry(st, (struct scan_entry_args) {
            .id = id, .uri = strbuf_str(&uri), .rel = r, .disk_path = disk_path,
            .pck_off = pe->off, .pck_size = pe->size, .pack_ix = pack_ix,
            .w = w, .h = h, .tag_off = tag_off, .tag_len = tag_len,
            .kind = kind, .flags = flags,
        });
        added++;
    }

    *added_out = added;
    return true;
}

static void scan_record_pack(
        struct scan_state *st, const struct scan_pack_hdr *hdr,
        struct str disk_path, uint64_t size, int64_t mtime,
        uint32_t root_ix, uint32_t pack_ix, uint32_t entry_start, uint32_t entry_count)
{
    assets_scan_link_range(st->out, entry_start, entry_count);
    arr_push(&st->out->packs, (struct assets_pack_rec) {
        .pack_id = assets_builder_add_str(st->out, strbuf_str(&hdr->id)),
        .name = assets_builder_add_str(st->out, strbuf_str(&hdr->name)),
        .author = assets_builder_add_str(st->out, strbuf_str(&hdr->author)),
        .version = assets_builder_add_str(st->out, strbuf_str(&hdr->version)),
        .disk_path = assets_builder_add_str(st->out, disk_path),
        .color_min_redness = hdr->color.min_redness,
        .color_red_tolerance = hdr->color.red_tolerance,
        .color_min_saturation = hdr->color.min_saturation,
        .root_ix = root_ix,
        .entry_count = entry_count,
        .color_enabled = hdr->color.enabled ? 1U : 0U,
        .is_pack_file = 1U,
    });
    arr_push(&st->out->sources, (struct assets_source_stamp) {
        .path = assets_builder_add_str(st->out, disk_path),
        .size = size,
        .mtime = mtime,
        .pack_ix = pack_ix,
        .entry_start = entry_start,
        .entry_count = entry_count,
        .is_pack_file = 1U,
    });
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
    int fd = file_open_read(disk_path, &finfo);
    locus_cleanup(assets_pck_free) struct assets_pck pck = {0};
    if (fd < 0 || !assets_pck_read_fd(fd, finfo.size, &pck)) {
        file_close(fd);
        scan_inc_packs_error(st->ctx);
        scan_add_sources_done(st->ctx, 1U);
        return true;
    }

    locus_cleanup(scan_pack_hdr_free) struct scan_pack_hdr hdr = {0};
    locus_cleanup(scan_pack_meta_free) struct scan_pack_meta meta = {0};
    scan_parse_pack_json(fd, &pck, disk_path, &hdr);
    scan_parse_dd_tags(fd, &pck, &hdr, &meta);
    scan_parse_dd_colorables(fd, &pck, &hdr, &meta);

    uint32_t pack_ix = (uint32_t) st->out->packs.len;
    uint32_t entry_start = (uint32_t) st->out->entries.len;
    uint32_t entry_count = 0;

    bool ok = scan_emit_pack_entries(
            st, fd, &pck, &hdr, &meta, disk_path, pack_ix, &entry_count);
    file_close(fd);
    if (!ok) return false;

    scan_record_pack(
            st, &hdr, disk_path, finfo.size, finfo.mtime,
            root_ix, pack_ix, entry_start, entry_count);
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
typedef arr(struct strbuf) scan_strbuf_arr;

struct scan_walk_ctx
{
    struct assets_scan_ctx *scan_ctx;
    uint32_t root_ix;
    scan_file_item_arr *packs;
    scan_file_item_arr *loose;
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
    if (path_has_ext(e->name, str_lit("dungeondraft_pack"))) dst = wc->packs;
    else if (scan_is_image_ext(e->name)) dst = wc->loose;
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
    if (ps && ps->size == item->size && ps->mtime == item->mtime && ps->entry_count == 1U) {
        const struct assets_entry_rec *pe = &st->prev->entries[ps->entry_start];
        *w_out = pe->w;
        *h_out = pe->h;
        return;
    }

    struct file_info finfo = {0};
    int fd = file_open_read(strbuf_str(&item->path), &finfo);
    scan_probe_fd(st, fd, 0, finfo.size, w_out, h_out);
    file_close(fd);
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

    for (size_t i = 0; i < count; ++i) {
        if (scan_cancelled(st->ctx)) return false;

        const struct scan_file_item *it = &items[i];
        struct str rel = strbuf_str(&it->rel_path);
        bool is_dd = false;
        enum asset_kind kind = fallback_kind;
        enum asset_flags flags = asset_flag_nil;
        if (!scan_classify_loose(rel, fallback_kind, &is_dd, &kind, &flags)) {
            scan_add_sources_done(st->ctx, 1U);
            continue;
        }

        strbuf_setf(&uri, "fs:%.*s/%.*s", str_fmt(root_id), str_fmt(rel));
        asset_id id = assets_uri_id(strbuf_str(&uri));
        if (hset_test(st->seen_ids, id)) {
            scan_add_sources_done(st->ctx, 1U);
            continue;
        }
        st->seen_ids = hset_put(st->seen_ids, id);
        pack_ix = scan_ensure_loose_pack(st, pack_ix, root_ix, root_id, root_disk_path);

        uint32_t w = 0, h = 0, tag_off = 0, tag_len = 0;
        scan_probe_loose_dims(st, it, &w, &h);
        if (!is_dd) scan_append_loose_tags(st->out, rel, &tag_off, &tag_len);

        uint32_t entry_ix = scan_emit_entry(st, (struct scan_entry_args) {
            .id = id, .uri = strbuf_str(&uri), .rel = rel,
            .disk_path = strbuf_str(&it->path), .pack_ix = pack_ix,
            .w = w, .h = h, .tag_off = tag_off, .tag_len = tag_len,
            .kind = kind, .flags = flags,
        });
        arr_push(&st->out->sources, (struct assets_source_stamp) {
            .path = assets_builder_add_str(st->out, strbuf_str(&it->path)),
            .size = it->size, .mtime = it->mtime, .pack_ix = pack_ix,
            .entry_start = entry_ix, .entry_count = 1U, .is_pack_file = 0U,
        });
        added++;
        scan_add_sources_done(st->ctx, 1U);
    }

    if (pack_ix != UINT32_MAX) {
        st->out->packs.v[pack_ix].entry_count = added;
        assets_scan_link_range(st->out, entry_start, added);
    }
    return true;
}


// -----------------------------------------------------------------------------
// public scan entrypoint
// -----------------------------------------------------------------------------

static void scan_init_ctx(struct assets_scan_ctx *ctx)
{
    if (!ctx) return;
    atomic_store_explicit(&ctx->sources_done, 0U, memory_order_relaxed);
    atomic_store_explicit(&ctx->sources_total, 0U, memory_order_relaxed);
    atomic_store_explicit(&ctx->assets_done, 0U, memory_order_relaxed);
    atomic_store_explicit(&ctx->packs_error, 0U, memory_order_relaxed);
}

static bool scan_collect_roots(
        const struct assets_cfg *cfg, struct assets_scan_ctx *ctx,
        scan_strbuf_arr *root_paths,
        scan_file_item_arr *packs, scan_file_item_arr *loose)
{
    arr_resize(root_paths, cfg->roots.len);
    for (size_t i = 0; i < cfg->roots.len; ++i) {
        if (scan_cancelled(ctx)) return false;

        const struct assets_root_cfg *r = &cfg->roots.v[i];
        if (!r->enabled) continue;

        locus_cleanup(strbuf_free) struct strbuf exp = {0};
        if (!path_expand_home(&exp, strbuf_str(&r->path))) continue;
        path_normalize(&root_paths->v[i], strbuf_str(&exp));

        struct str rdir = strbuf_str(&root_paths->v[i]);
        if (!path_is_dir(rdir)) continue;

        struct scan_walk_ctx wc = {
            .scan_ctx = ctx, .root_ix = (uint32_t) i,
            .packs = packs, .loose = loose,
        };
        (void) dir_walk(
                rdir, (struct dir_walk_opts) { .show_hidden = false },
                scan_walk_cb, &wc);
        if (scan_cancelled(ctx)) return false;
    }

    arr_sort(packs, scan_file_item_cmp);
    arr_sort(loose, scan_file_item_cmp);
    if (ctx) {
        uint32_t total = (uint32_t) (packs->len + loose->len);
        atomic_store_explicit(&ctx->sources_total, total, memory_order_relaxed);
    }
    return true;
}

static void scan_strbuf_arr_free(scan_strbuf_arr *a)
{
    for (size_t i = 0; i < a->len; ++i)
        strbuf_free(&a->v[i]);
    arr_free(a);
}

bool assets_scan_build(
        const struct assets_cfg *cfg,
        const struct assets_catalog *prev,
        struct assets_scan_ctx *ctx,
        struct assets_catalog_builder *out)
{
    assert(cfg && out);
    assets_catalog_builder_free(out);
    scan_init_ctx(ctx);

    locus_cleanup(scan_file_items_free) scan_file_item_arr packs = {0};
    locus_cleanup(scan_file_items_free) scan_file_item_arr loose = {0};
    locus_cleanup(scan_strbuf_arr_free) scan_strbuf_arr root_paths = {0};

    bool ok = scan_collect_roots(cfg, ctx, &root_paths, &packs, &loose);
    struct scan_state st = {
        .cfg = cfg, .prev = prev, .ctx = ctx, .out = out,
        .probe_buf = ok ? mem_alloc(scan_probe_bytes) : nullptr,
    };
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

    hset_free(st.seen_ids);
    htable_free(&st.prev_packs);
    htable_free(&st.prev_loose);
    mem_free(st.probe_buf);

    if (!ok) assets_catalog_builder_free(out);
    return ok;
}
