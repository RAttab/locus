/* assets.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// internal types & helpers
// -----------------------------------------------------------------------------

struct assets_scan_job
{
    struct worker *worker;
    struct assets_scan_ctx ctx;
    struct assets_cfg cfg;
    struct strbuf cache_dir;
    struct strbuf prev_idx_path;
    struct strbuf prev_blob;
    struct assets_catalog result;
    bool ok;
};

struct assets_db
{
    struct strbuf cfg_path;
    struct strbuf cache_dir;
    struct strbuf default_root;
    struct assets_cfg cfg;
    struct assets_catalog catalog;
    struct assets_cache cache;
    struct assets_scan_job *scan;
    struct assets_progress last_scan;
    uint32_t gen;
};

static void assets_resolve_opt_path(
        struct str opt, struct str fallback_rel, bool allow_fallback, struct strbuf *out)
{
    strbuf_clear(out);
    if (!str_empty(opt)) {
        if (!path_expand_home(out, opt)) strbuf_set(out, opt);
        return;
    }
    if (!allow_fallback) return;

    struct str home = path_home();
    if (!str_empty(home)) path_join(out, home, fallback_rel);
}

static bool assets_db_persist_cfg(const struct assets_db *db)
{
    if (strbuf_empty(&db->cfg_path)) return true;
    return assets_cfg_save(&db->cfg, strbuf_str(&db->cfg_path));
}

static void assets_scan_job_free(struct assets_scan_job *job)
{
    if (!job) return;
    worker_free(job->worker);
    assets_cfg_free(&job->cfg);
    strbuf_free(&job->cache_dir);
    strbuf_free(&job->prev_idx_path);
    strbuf_free(&job->prev_blob);
    assets_catalog_free(&job->result);
    mem_free(job);
}

static bool assets_build_catalog(
        const struct assets_catalog_builder *b,
        struct str cache_dir,
        struct assets_catalog *out)
{
    if (!str_empty(cache_dir)) {
        locus_cleanup(strbuf_free) struct strbuf idx_path = {0};
        path_join(&idx_path, cache_dir, str_lit("assets.idx"));
        if (assets_idx_save(b, strbuf_str(&idx_path))
         && assets_idx_open(strbuf_str(&idx_path), out))
            return true;
    }

    locus_cleanup(strbuf_free) struct strbuf blob = {0};
    if (!assets_idx_encode(b, &blob)) return false;
    return assets_idx_open_mem(blob.str, blob.len, out);
}

static bool assets_scan_worker_cancelled(void *ctx)
{
    return worker_cancelled((const struct worker *) ctx);
}

static void assets_scan_worker(struct worker *w, void *raw)
{
    struct assets_scan_job *job = raw;
    job->ctx.cancelled = assets_scan_worker_cancelled;
    job->ctx.cancel_ctx = w;

    locus_cleanup(assets_catalog_free) struct assets_catalog prev = {0};
    if (!strbuf_empty(&job->prev_idx_path))
        (void) assets_idx_open(strbuf_str(&job->prev_idx_path), &prev);
    else if (!strbuf_empty(&job->prev_blob))
        (void) assets_idx_open_mem(job->prev_blob.str, job->prev_blob.len, &prev);

    locus_cleanup(assets_catalog_builder_free) struct assets_catalog_builder b = {0};
    bool ok = assets_scan_build(&job->cfg, prev.entries_len ? &prev : nullptr, &job->ctx, &b);
    if (ok) ok = assets_build_catalog(&b, strbuf_str(&job->cache_dir), &job->result);
    job->ok = ok;
}

static void assets_clone_scan_cfg(
        struct assets_cfg *dst, const struct assets_cfg *src)
{
    *dst = (struct assets_cfg) { .tile_size = src->tile_size };
    arr_reserve(&dst->roots, src->roots.len);
    for (size_t i = 0; i < src->roots.len; ++i) {
        const struct assets_root_cfg *r = &src->roots.v[i];
        arr_push(&dst->roots, (struct assets_root_cfg) {
            .id = strbuf_clone(&r->id),
            .path = strbuf_clone(&r->path),
            .default_kind = r->default_kind,
            .enabled = r->enabled,
            .implicit = r->implicit,
        });
    }
}

static void assets_record_scan_stats(
        struct assets_progress *dst, const struct assets_scan_ctx *ctx,
        enum assets_scan_state state)
{
    *dst = (struct assets_progress) {
        .state = state,
        .sources_done = atomic_load_explicit(&ctx->sources_done, memory_order_relaxed),
        .sources_total = atomic_load_explicit(&ctx->sources_total, memory_order_relaxed),
        .assets_done = atomic_load_explicit(&ctx->assets_done, memory_order_relaxed),
        .packs_error = atomic_load_explicit(&ctx->packs_error, memory_order_relaxed),
    };
}


// -----------------------------------------------------------------------------
// db lifecycle, polling, & scanning
// -----------------------------------------------------------------------------

struct assets_db *assets_db_alloc(struct assets_db_opts opts)
{
    struct assets_db *db = mem_alloc_t(db);
    db->gen = 1U;

    bool allow_defaults = !opts.no_default_root;
    assets_resolve_opt_path(
            opts.cfg_path, str_lit(".locus/assets.cfg"), allow_defaults, &db->cfg_path);
    assets_resolve_opt_path(
            opts.cache_dir, str_lit(".locus/cache"), allow_defaults, &db->cache_dir);
    assets_resolve_opt_path(
            opts.default_root, str_lit(".locus/assets"), allow_defaults, &db->default_root);

    assets_cfg_init(&db->cfg, strbuf_str(&db->default_root));
    if (!strbuf_empty(&db->cfg_path) && file_exists(strbuf_str(&db->cfg_path)))
        (void) assets_cfg_load(&db->cfg, strbuf_str(&db->cfg_path));

    if (!strbuf_empty(&db->cache_dir)) {
        locus_cleanup(strbuf_free) struct strbuf idx_path = {0};
        path_join(&idx_path, strbuf_str(&db->cache_dir), str_lit("assets.idx"));
        if (file_exists(strbuf_str(&idx_path)))
            (void) assets_idx_open(strbuf_str(&idx_path), &db->catalog);
    }

    assets_catalog_apply_cfg(&db->catalog, &db->cfg);
    assets_cache_init(
            &db->cache, strbuf_str(&db->cache_dir),
            opts.gpu_thumb_cap, opts.gpu_preview_cap);
    return db;
}

void assets_db_free(struct assets_db *db)
{
    if (!db) return;
    assets_scan_job_free(db->scan);
    db->scan = nullptr;
    assets_cache_free(&db->cache);
    assets_catalog_free(&db->catalog);
    assets_cfg_free(&db->cfg);
    strbuf_free(&db->cfg_path);
    strbuf_free(&db->cache_dir);
    strbuf_free(&db->default_root);
    mem_free(db);
}

bool assets_db_poll(struct assets_db *db)
{
    assert(db);
    assets_cache_poll(&db->cache);

    if (!db->scan || !worker_done(db->scan->worker)) return false;

    struct assets_scan_job *job = db->scan;
    db->scan = nullptr;
    worker_join(job->worker);
    job->worker = nullptr;

    assets_record_scan_stats(
            &db->last_scan, &job->ctx,
            job->ok ? assets_scan_idle : assets_scan_error);

    bool swapped = false;
    if (job->ok) {
        assets_catalog_free(&db->catalog);
        db->catalog = job->result;
        job->result = (struct assets_catalog) {0};
        assets_catalog_apply_cfg(&db->catalog, &db->cfg);
        db->gen++;
        swapped = true;
    }

    assets_scan_job_free(job);
    return swapped;
}

uint32_t assets_db_gen(const struct assets_db *db)
{
    assert(db);
    return db->gen;
}

void assets_db_scan_async(struct assets_db *db)
{
    assert(db);
    if (db->scan) {
        assets_scan_job_free(db->scan);
        db->scan = nullptr;
    }

    struct assets_scan_job *job = mem_alloc_t(job);
    assets_clone_scan_cfg(&job->cfg, &db->cfg);
    if (!strbuf_empty(&db->cache_dir))
        strbuf_set(&job->cache_dir, strbuf_str(&db->cache_dir));

    if (db->catalog.entries_len > 0) {
        if (!mfile_is_nil(db->catalog.map) && !strbuf_empty(&db->cache_dir))
            path_join(&job->prev_idx_path, strbuf_str(&db->cache_dir), str_lit("assets.idx"));
        else if (!strbuf_empty(&db->catalog.owned))
            job->prev_blob = strbuf_clone(&db->catalog.owned);
    }

    db->scan = job;
    job->worker = worker_spawn(assets_scan_worker, job);
}

bool assets_db_scan_sync(struct assets_db *db)
{
    assert(db);
    if (db->scan) {
        assets_scan_job_free(db->scan);
        db->scan = nullptr;
    }

    struct assets_scan_ctx ctx = {0};
    locus_cleanup(assets_catalog_builder_free) struct assets_catalog_builder b = {0};
    const struct assets_catalog *prev = db->catalog.entries_len ? &db->catalog : nullptr;

    bool ok = assets_scan_build(&db->cfg, prev, &ctx, &b);
    struct assets_catalog next = {0};
    if (ok) ok = assets_build_catalog(&b, strbuf_str(&db->cache_dir), &next);

    assets_record_scan_stats(
            &db->last_scan, &ctx, ok ? assets_scan_idle : assets_scan_error);

    if (!ok) {
        assets_catalog_free(&next);
        return false;
    }

    assets_catalog_free(&db->catalog);
    db->catalog = next;
    assets_catalog_apply_cfg(&db->catalog, &db->cfg);
    db->gen++;
    return true;
}

struct assets_progress assets_db_progress(const struct assets_db *db)
{
    assert(db);
    struct assets_progress p = {0};
    if (db->scan) assets_record_scan_stats(&p, &db->scan->ctx, assets_scan_running);
    else p = db->last_scan;

    assets_cache_progress(&db->cache, &p.thumbs_done, &p.thumbs_total);
    return p;
}


// -----------------------------------------------------------------------------
// query & metadata
// -----------------------------------------------------------------------------

void assets_query(
        const struct assets_db *db, struct assets_query_opts opts, struct assets_query_res *out)
{
    assert(db && out);
    assets_catalog_query(&db->catalog, &db->cfg, opts, out);
}

bool assets_db_info(
        const struct assets_db *db, asset_id id, struct assets_info *out)
{
    assert(db && out);
    *out = (struct assets_info) {0};
    const struct assets_entry_rec *e = assets_catalog_find(&db->catalog, id);
    if (!e) return false;

    const struct assets_pack_rec *p = &db->catalog.packs[e->pack_ix];
    *out = (struct assets_info) {
        .id = e->id,
        .uri = assets_catalog_str(&db->catalog, e->uri),
        .name = assets_catalog_str(&db->catalog, e->name),
        .rel_path = assets_catalog_str(&db->catalog, e->rel_path),
        .pack_id = assets_catalog_str(&db->catalog, p->pack_id),
        .pack_name = assets_catalog_str(&db->catalog, p->name),
        .pack_author = assets_catalog_str(&db->catalog, p->author),
        .w = e->w,
        .h = e->h,
        .kind = e->kind,
        .flags = e->flags,
        .favorite = hset_test(db->cfg.favorites, e->id),
        .color_override = {
            .enabled = p->color_enabled != 0,
            .min_redness = p->color_min_redness,
            .red_tolerance = p->color_red_tolerance,
            .min_saturation = p->color_min_saturation,
        },
    };
    return true;
}

static bool assets_entry_has_tag(
        const struct assets_catalog *cat, const struct assets_entry_rec *e, struct str tag)
{
    for (uint32_t i = 0; i < e->tag_len; ++i) {
        struct str ct = assets_catalog_str(cat, cat->tags[cat->asset_tags[e->tag_off + i]]);
        if (str_eq_ci(ct, tag)) return true;
    }
    return false;
}

size_t assets_db_asset_tags(
        const struct assets_db *db, asset_id id,
        struct str *out, size_t cap, bool *user_flags_out)
{
    assert(db);
    assert(out || !cap);
    const struct assets_entry_rec *e = assets_catalog_find(&db->catalog, id);
    if (!e) return 0;

    size_t total = 0;
    for (uint32_t i = 0; i < e->tag_len; ++i) {
        struct str t = assets_catalog_str(
                &db->catalog, db->catalog.tags[db->catalog.asset_tags[e->tag_off + i]]);
        if (total < cap) {
            out[total] = t;
            if (user_flags_out) user_flags_out[total] = false;
        }
        total++;
    }

    struct htable_ret r = htable_get(&db->cfg.user_tag_map, id);
    if (!r.ok) return total;

    const struct assets_user_tag_cfg *ut = &db->cfg.user_tags.v[r.value - 1U];
    for (size_t i = 0; i < ut->tags.len; ++i) {
        struct str t = strbuf_str(&ut->tags.v[i]);
        if (assets_entry_has_tag(&db->catalog, e, t)) continue;
        if (total < cap) {
            out[total] = t;
            if (user_flags_out) user_flags_out[total] = true;
        }
        total++;
    }
    return total;
}

size_t assets_db_links(
        const struct assets_db *db, asset_id id, struct assets_link *out, size_t cap)
{
    assert(db);
    assert(out || !cap);
    const struct assets_entry_rec *e = assets_catalog_find(&db->catalog, id);
    if (!e) return 0;

    size_t copy_n = locus_min((size_t) e->link_len, cap);
    if (copy_n)
        memcpy(out, &db->catalog.links[e->link_off], copy_n * sizeof(*out));
    return e->link_len;
}

size_t assets_db_pack_count(const struct assets_db *db)
{
    assert(db);
    return db->catalog.packs_len;
}

bool assets_db_pack_at(
        const struct assets_db *db, size_t ix, struct assets_pack_info *out)
{
    assert(db && out);
    *out = (struct assets_pack_info) {0};
    if (ix >= db->catalog.packs_len) return false;

    const struct assets_pack_rec *p = &db->catalog.packs[ix];
    *out = (struct assets_pack_info) {
        .pack_id = assets_catalog_str(&db->catalog, p->pack_id),
        .name = assets_catalog_str(&db->catalog, p->name),
        .author = assets_catalog_str(&db->catalog, p->author),
        .version = assets_catalog_str(&db->catalog, p->version),
        .disk_path = assets_catalog_str(&db->catalog, p->disk_path),
        .entry_count = p->entry_count,
        .is_pack_file = p->is_pack_file != 0,
        .disabled = db->catalog.pack_disabled.len > ix && db->catalog.pack_disabled.v[ix] != 0,
    };
    return true;
}

size_t assets_db_tag_count(const struct assets_db *db)
{
    assert(db);
    return db->catalog.tags_len;
}

struct str assets_db_tag_at(const struct assets_db *db, size_t ix)
{
    assert(db);
    if (ix >= db->catalog.tags_len) return str_nil();
    return assets_catalog_str(&db->catalog, db->catalog.tags[ix]);
}


// -----------------------------------------------------------------------------
// config & user mutations
// -----------------------------------------------------------------------------

const struct assets_cfg *assets_db_cfg(const struct assets_db *db)
{
    assert(db);
    return &db->cfg;
}

static void assets_norm_root_path(struct str raw, struct strbuf *out)
{
    locus_cleanup(strbuf_free) struct strbuf exp = {0};
    if (!path_expand_home(&exp, raw)) strbuf_set(&exp, raw);
    path_normalize(out, strbuf_str(&exp));
}

static void assets_make_root_id(
        const struct assets_cfg *cfg, struct str path, struct strbuf *out)
{
    strbuf_clear(out);
    struct str base = path_base(path);
    for (size_t i = 0; i < base.len; ++i) {
        char c = str_lower_case(base.str[i]);
        if (str_is_alnum(c) || c == '_' || c == '-') strbuf_push(out, c);
        else if (c == ' ' || c == '.') strbuf_push(out, '_');
    }
    if (strbuf_empty(out)) strbuf_set(out, str_lit("root"));
    if (assets_cfg_find_root(cfg, strbuf_str(out)) == SIZE_MAX) return;

    locus_cleanup(strbuf_free) struct strbuf stem = strbuf_clone(out);
    for (uint32_t suffix = 2U; ; ++suffix) {
        strbuf_setf(out, "%.*s_%u", str_fmt_n(strbuf_str(&stem), 64), suffix);
        if (assets_cfg_find_root(cfg, strbuf_str(out)) == SIZE_MAX) return;
    }
}

bool assets_db_add_root(
        struct assets_db *db, struct str path, enum asset_kind default_kind)
{
    assert(db);
    if (!path_is_valid(path) || default_kind >= asset_kind_len) return false;
    enum asset_kind kind = default_kind ? default_kind : asset_kind_object;

    locus_cleanup(strbuf_free) struct strbuf norm_new = {0};
    assets_norm_root_path(path, &norm_new);

    for (size_t i = 0; i < db->cfg.roots.len; ++i) {
        locus_cleanup(strbuf_free) struct strbuf norm_cur = {0};
        assets_norm_root_path(strbuf_str(&db->cfg.roots.v[i].path), &norm_cur);
        if (str_eq(strbuf_str(&norm_new), strbuf_str(&norm_cur))) {
            db->cfg.roots.v[i].default_kind = kind;
            db->cfg.roots.v[i].enabled = true;
            db->gen++;
            return assets_db_persist_cfg(db);
        }
    }

    struct assets_root_cfg root = {
        .path = strbuf_from(path),
        .default_kind = kind,
        .enabled = true,
        .implicit = false,
    };
    assets_make_root_id(&db->cfg, strbuf_str(&norm_new), &root.id);
    arr_push(&db->cfg.roots, root);
    db->gen++;
    return assets_db_persist_cfg(db);
}

bool assets_db_remove_root(struct assets_db *db, struct str id)
{
    assert(db);
    size_t ix = assets_cfg_find_root(&db->cfg, id);
    if (ix == SIZE_MAX || db->cfg.roots.v[ix].implicit) return false;

    assets_root_cfg_free(&db->cfg.roots.v[ix]);
    arr_erase(&db->cfg.roots, ix);
    db->gen++;
    return assets_db_persist_cfg(db);
}

bool assets_db_set_root_kind(
        struct assets_db *db, struct str id, enum asset_kind kind)
{
    assert(db);
    if (kind >= asset_kind_len) return false;
    size_t ix = assets_cfg_find_root(&db->cfg, id);
    if (ix == SIZE_MAX) return false;

    db->cfg.roots.v[ix].default_kind = kind ? kind : asset_kind_object;
    db->gen++;
    return assets_db_persist_cfg(db);
}

bool assets_db_set_pack_disabled(
        struct assets_db *db, struct str pack_id, bool disabled)
{
    assert(db);
    if (str_empty(pack_id)) return false;
    assets_cfg_set_pack_disabled(&db->cfg, pack_id, disabled);
    assets_catalog_apply_cfg(&db->catalog, &db->cfg);
    db->gen++;
    return assets_db_persist_cfg(db);
}

bool assets_db_toggle_favorite(struct assets_db *db, asset_id id)
{
    assert(db);
    const struct assets_entry_rec *e = assets_catalog_find(&db->catalog, id);
    if (!e) return false;

    bool fav = assets_cfg_toggle_favorite(
            &db->cfg, id, assets_catalog_str(&db->catalog, e->uri));
    (void) assets_db_persist_cfg(db);
    db->gen++;
    return fav;
}

bool assets_db_set_user_tags(
        struct assets_db *db, asset_id id, const struct str *tags, size_t len)
{
    assert(db);
    const struct assets_entry_rec *e = assets_catalog_find(&db->catalog, id);
    if (!e) return false;

    assets_cfg_set_user_tags(
            &db->cfg, id, assets_catalog_str(&db->catalog, e->uri), tags, len);
    db->gen++;
    return assets_db_persist_cfg(db);
}

void assets_db_set_tile_size(struct assets_db *db, unit tile_size)
{
    assert(db);
    if (tile_size < 0) return;
    db->cfg.tile_size = tile_size;
    (void) assets_db_persist_cfg(db);
    db->gen++;
}


// -----------------------------------------------------------------------------
// GPU texture caches
// -----------------------------------------------------------------------------

static struct assets_tex assets_db_tex_get(
        struct assets_db *db, asset_id id, bool is_preview, uint32_t viewport_gen)
{
    assert(db);
    struct assets_tex tex = {0};
    if (assets_cache_get_lru(&db->cache, id, is_preview, viewport_gen, &tex))
        return tex;

    const struct assets_entry_rec *e = assets_catalog_find(&db->catalog, id);
    if (!e) return (struct assets_tex) {0};

    assets_cache_enqueue(
            &db->cache, id, assets_catalog_str(&db->catalog, e->disk_path),
            e->pck_off, e->pck_size, (e->flags & asset_flag_from_pack) != 0,
            is_preview, viewport_gen);
    return (struct assets_tex) { .tex = 0, .pending = true };
}

struct assets_tex assets_db_thumb_get(
        struct assets_db *db, asset_id id, uint32_t viewport_gen)
{
    return assets_db_tex_get(db, id, false, viewport_gen);
}

struct assets_tex assets_db_preview_get(struct assets_db *db, asset_id id)
{
    return assets_db_tex_get(db, id, true, 0U);
}

bool assets_db_decode_thumb_sync(
        struct assets_db *db, asset_id id, struct image *out)
{
    assert(db && out);
    *out = (struct image) {0};
    const struct assets_entry_rec *e = assets_catalog_find(&db->catalog, id);
    if (!e) return false;

    return assets_cache_decode_thumb_sync(
            strbuf_str(&db->cache_dir), id,
            assets_catalog_str(&db->catalog, e->disk_path),
            e->pck_off, e->pck_size, (e->flags & asset_flag_from_pack) != 0, out);
}
