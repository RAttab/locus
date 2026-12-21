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

static void assets_scan_job_free(struct assets_scan_job *job)
{
    if (!job) return;
    assets_scan_cancel(&job->ctx);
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

static void assets_scan_worker(struct worker *, void *raw)
{
    struct assets_scan_job *job = raw;

    locus_cleanup(assets_catalog_free) struct assets_catalog prev = {0};
    if (!strbuf_empty(&job->prev_idx_path))
        (void) assets_idx_open(strbuf_str(&job->prev_idx_path), &prev);
    else if (!strbuf_empty(&job->prev_blob))
        (void) assets_idx_open_mem(job->prev_blob.str, job->prev_blob.len, &prev);

    locus_cleanup(assets_catalog_builder_free) struct assets_catalog_builder b = {0};
    bool ok = assets_scan_build(&job->cfg, prev.entries.len ? &prev : nullptr, &job->ctx, &b);
    if (ok) ok = assets_build_catalog(&b, strbuf_str(&job->cache_dir), &job->result);
    job->ok = ok;
}

static void assets_clone_scan_cfg(
        struct assets_cfg *dst, const struct assets_cfg *src)
{
    *dst = (struct assets_cfg) { .tile_size = src->tile_size };
    arr_reserve(&dst->roots, src->roots.len);
    for (size_t i = 0; i < src->roots.len; ++i)
        arr_push(&dst->roots, assets_root_cfg_clone(&src->roots.v[i]));
}

static void assets_db_cancel_scan(struct assets_db *db)
{
    if (!db->scan) return;
    assets_scan_job_free(db->scan);
    db->scan = nullptr;
}

static void assets_db_commit_catalog(
        struct assets_db *db, struct assets_catalog next)
{
    assets_catalog_free(&db->catalog);
    db->catalog = next;
    assets_catalog_apply_cfg(&db->catalog, &db->cfg);
    assets_cache_reset_failed(&db->cache);
    db->gen++;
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
            opts.gpu_thumb_cap, opts.gpu_preview_cap,
            opts.gpu_canvas_cap, opts.gpu_canvas_bytes);
    return db;
}

void assets_db_free(struct assets_db *db)
{
    if (!db) return;
    assets_db_cancel_scan(db);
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
        assets_db_commit_catalog(db, job->result);
        job->result = (struct assets_catalog) {0};
        swapped = true;
    }

    assets_scan_job_free(job);
    return swapped;
}

bool assets_db_pending(const struct assets_db *db)
{
    assert(db);
    return db->scan != nullptr || assets_cache_pending(&db->cache);
}

uint32_t assets_db_gen(const struct assets_db *db)
{
    assert(db);
    return db->gen;
}

void assets_db_scan_async(struct assets_db *db)
{
    assert(db);
    assets_db_cancel_scan(db);

    struct assets_scan_job *job = mem_alloc_t(job);
    assets_clone_scan_cfg(&job->cfg, &db->cfg);
    if (!strbuf_empty(&db->cache_dir))
        strbuf_set(&job->cache_dir, strbuf_str(&db->cache_dir));

    if (db->catalog.entries.len > 0) {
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
    assets_db_cancel_scan(db);

    struct assets_scan_ctx ctx = {0};
    locus_cleanup(assets_catalog_builder_free) struct assets_catalog_builder b = {0};
    const struct assets_catalog *prev = db->catalog.entries.len ? &db->catalog : nullptr;

    bool ok = assets_scan_build(&db->cfg, prev, &ctx, &b);
    struct assets_catalog next = {0};
    if (ok) ok = assets_build_catalog(&b, strbuf_str(&db->cache_dir), &next);

    assets_record_scan_stats(
            &db->last_scan, &ctx, ok ? assets_scan_idle : assets_scan_error);

    if (!ok) {
        assets_catalog_free(&next);
        return false;
    }

    assets_db_commit_catalog(db, next);
    return true;
}

struct assets_progress assets_db_progress(const struct assets_db *db)
{
    assert(db);
    struct assets_progress p = {0};
    if (db->scan) assets_record_scan_stats(&p, &db->scan->ctx, assets_scan_running);
    else p = db->last_scan;

    assets_cache_progress(&db->cache, &p.thumbs_done, &p.thumbs_total, &p.thumbs_gen);
    return p;
}


// -----------------------------------------------------------------------------
// GPU texture caches
// -----------------------------------------------------------------------------

static struct cache_src assets_db_cache_src(
        const struct assets_db *db, asset_id id, const struct assets_entry_rec *e)
{
    return (struct cache_src) {
        .id = id,
        .disk_path = assets_catalog_str(&db->catalog, e->disk_path),
        .pck_off = e->pck_off,
        .pck_size = e->pck_size,
        .kind = e->kind,
        .flags = e->flags,
        .w = e->w,
        .h = e->h,
    };
}

static struct assets_tex assets_db_lru_get(
        struct assets_db *db, asset_id id,
        enum assets_cache_tier tier, uint32_t viewport_gen)
{
    assert(db);
    struct assets_tex tex = {0};
    if (assets_cache_get_lru(&db->cache, id, tier, viewport_gen, &tex))
        return tex;

    const struct assets_entry_rec *e = assets_catalog_find(&db->catalog, id);
    if (!e) return (struct assets_tex) {0};

    struct cache_src src = assets_db_cache_src(db, id, e);
    bool pending = assets_cache_enqueue(&db->cache, &src, tier, viewport_gen);
    return (struct assets_tex) { .tex = 0, .pending = pending };
}

struct assets_tex assets_db_thumb_get(
        struct assets_db *db, asset_id id, uint32_t viewport_gen)
{
    return assets_db_lru_get(db, id, cache_tier_thumb, viewport_gen);
}

struct assets_tex assets_db_preview_get(struct assets_db *db, asset_id id)
{
    return assets_db_lru_get(db, id, cache_tier_preview, 0U);
}

struct assets_tex assets_db_tex_get(struct assets_db *db, asset_id id)
{
    struct assets_tex tex = assets_db_lru_get(db, id, cache_tier_canvas, 0U);
    if (tex.tex) return tex;

    struct assets_tex thumb = {0};
    if (cache_lru_get(&db->cache.thumbs, id, &thumb)) {
        thumb.pending = tex.pending;
        return thumb;
    }
    return tex;
}

void assets_db_set_canvas_budget(struct assets_db *db, size_t bytes)
{
    assert(db);
    assets_cache_set_canvas_budget(&db->cache, bytes);
}

bool assets_db_decode_thumb_sync(
        struct assets_db *db, asset_id id, struct image *out)
{
    assert(db && out);
    *out = (struct image) {0};
    const struct assets_entry_rec *e = assets_catalog_find(&db->catalog, id);
    if (!e) return false;

    struct cache_src src = assets_db_cache_src(db, id, e);
    bool saved = false;
    bool ok = assets_cache_decode_thumb_sync(
            strbuf_str(&db->cache_dir), &src, out, &saved);
    if (saved) atomic_fetch_add_explicit(&db->cache.thumbs_gen, 1U, memory_order_relaxed);
    return ok;
}

struct assets_cache_stats assets_db_thumb_cache_stats(const struct assets_db *db)
{
    assert(db);
    return assets_cache_stats(&db->cache);
}

bool assets_db_thumb_cache_clear(struct assets_db *db)
{
    assert(db);
    return assets_cache_clear_thumbs(&db->cache);
}
