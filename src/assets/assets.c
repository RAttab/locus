/* assets.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// id & enum helpers
// -----------------------------------------------------------------------------

asset_id assets_uri_id(struct str uri)
{
    return (asset_id) str_hash_key(uri);
}

struct str asset_kind_str(enum asset_kind kind)
{
    switch (kind)
    {
    case asset_kind_nil:    { return str_lit("nil"); }
    case asset_kind_object: { return str_lit("object"); }
    case asset_kind_floor:  { return str_lit("floor"); }
    case asset_kind_path:   { return str_lit("path"); }
    case asset_kind_wall:   { return str_lit("wall"); }
    case asset_kind_portal: { return str_lit("portal"); }
    case asset_kind_light:  { return str_lit("light"); }
    case asset_kind_prefab: { return str_lit("prefab"); }
    default:                { return str_lit("?"); }
    }
}

struct str asset_kind_label(enum asset_kind kind)
{
    switch (kind)
    {
    case asset_kind_nil:    { return str_lit("All"); }
    case asset_kind_object: { return str_lit("Object"); }
    case asset_kind_floor:  { return str_lit("Floor"); }
    case asset_kind_path:   { return str_lit("Path"); }
    case asset_kind_wall:   { return str_lit("Wall"); }
    case asset_kind_portal: { return str_lit("Portal"); }
    case asset_kind_light:  { return str_lit("Light"); }
    case asset_kind_prefab: { return str_lit("Prefab"); }
    default:                { return str_lit("?"); }
    }
}

enum asset_kind asset_kind_parse(struct str s)
{
    if (!s.len) return asset_kind_nil;
    for (enum asset_kind kind = 1; kind < asset_kind_len; ++kind) {
        if (str_eq_ci(s, asset_kind_str(kind)))
            return kind;
    }
    return asset_kind_nil;
}

struct str asset_link_kind_str(enum asset_link_kind kind)
{
    switch (kind)
    {
    case asset_link_nil:      { return str_lit("nil"); }
    case asset_link_wall_end: { return str_lit("wall_end"); }
    case asset_link_cave:     { return str_lit("cave"); }
    case asset_link_material: { return str_lit("material"); }
    default:                  { return str_lit("?"); }
    }
}


// -----------------------------------------------------------------------------
// internal types & helpers
// -----------------------------------------------------------------------------

constexpr sys_ts cfg_flush_delay = 500 * sys_msec;

struct assets_scan_job
{
    struct worker *worker;
    struct assets_scan_ctx ctx;
    struct assets_cfg cfg;
    struct strbuf cache_dir;
    struct strbuf prefabs_dir;
    struct { struct strbuf idx_path, blob; } prev;
    struct assets_catalog result;
    bool read_only;
    bool ok;
};

struct assets_embed_item
{
    asset_id id;
    struct strbuf uri;
    struct strbuf name;
    enum asset_kind kind;
    enum asset_flags flags;
    uint32_t w, h;
    struct assets_color_override color_override;
    arr(struct assets_link) links;
    u8_arr bytes;
};

struct assets_embed_store
{
    arr(struct assets_embed_item) items;
    struct htable by_id;
};

struct assets_db
{
    struct { struct strbuf cfg, cache, default_root, prefabs; } paths;
    struct assets_cfg cfg;
    struct assets_catalog catalog;
    struct assets_embed_store embeds;
    struct assets_cache cache;
    struct assets_scan_job *scan;
    struct assets_progress last_scan;
    uint32_t gen;
    bool read_only;
    struct { bool dirty; sys_ts dirty_ts; } flush;
};

static void assets_embed_store_free(struct assets_embed_store *);
static const struct assets_embed_item *assets_embed_find(
        const struct assets_embed_store *, asset_id);
static struct cache_src assets_embed_cache_src(const struct assets_embed_item *);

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
    strbuf_free(&job->prefabs_dir);
    strbuf_free(&job->prev.idx_path);
    strbuf_free(&job->prev.blob);
    assets_catalog_free(&job->result);
    mem_free(job);
}

static bool assets_build_catalog(
        const struct assets_catalog_builder *b,
        struct str cache_dir,
        bool read_only,
        struct assets_catalog *out)
{
    if (!read_only && !str_empty(cache_dir)) {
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
    if (!strbuf_empty(&job->prev.idx_path))
        (void) assets_idx_open(strbuf_str(&job->prev.idx_path), &prev);
    else if (!strbuf_empty(&job->prev.blob))
        (void) assets_idx_open_mem(job->prev.blob.str, job->prev.blob.len, &prev);

    locus_cleanup(assets_catalog_builder_free) struct assets_catalog_builder b = {0};
    bool ok = assets_scan_build(
            &job->cfg, strbuf_str(&job->prefabs_dir),
            prev.entries.len ? &prev : nullptr, &job->ctx, &b);
    if (ok) {
        ok = assets_build_catalog(
                &b, strbuf_str(&job->cache_dir), job->read_only, &job->result);
    }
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
    assets_catalog_apply_cfg(&next, &db->cfg);
    for (size_t i = 0; i < db->embeds.items.len; ++i) {
        asset_id id = db->embeds.items.v[i].id;
        bool had_old = assets_catalog_find(&db->catalog, id) != nullptr;
        bool has_new = assets_catalog_find(&next, id) != nullptr;
        if (had_old || has_new)
            assets_cache_evict_mem(&db->cache, id);
    }
    assets_catalog_free(&db->catalog);
    db->catalog = next;
    assets_cache_reset_failed(&db->cache);
    db->gen++;
}

static void assets_record_scan_stats(
        struct assets_progress *dst, const struct assets_scan_ctx *ctx,
        enum assets_scan_state state)
{
    *dst = (struct assets_progress) {
        .state = state,
        .sources = {
            .done = atomic_load_explicit(&ctx->sources.done, memory_order_relaxed),
            .total = atomic_load_explicit(&ctx->sources.total, memory_order_relaxed),
        },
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
    db->read_only = opts.read_only;

    bool allow_defaults = !opts.no_default_root;
    assets_resolve_opt_path(
            opts.cfg_path, str_lit(".locus/assets.cfg"), allow_defaults, &db->paths.cfg);
    assets_resolve_opt_path(
            opts.cache_dir, str_lit(".locus/cache"), allow_defaults, &db->paths.cache);
    assets_resolve_opt_path(
            opts.default_root, str_lit(".locus/assets"), allow_defaults, &db->paths.default_root);
    assets_resolve_opt_path(
            opts.prefabs_dir, str_lit(".locus/prefabs"), allow_defaults, &db->paths.prefabs);

    assets_cfg_init(&db->cfg, strbuf_str(&db->paths.default_root));
    if (!strbuf_empty(&db->paths.cfg) && file_exists(strbuf_str(&db->paths.cfg)))
        (void) assets_cfg_load(&db->cfg, strbuf_str(&db->paths.cfg));

    if (!strbuf_empty(&db->paths.cache)) {
        locus_cleanup(strbuf_free) struct strbuf idx_path = {0};
        path_join(&idx_path, strbuf_str(&db->paths.cache), str_lit("assets.idx"));
        if (file_exists(strbuf_str(&idx_path)))
            (void) assets_idx_open(strbuf_str(&idx_path), &db->catalog);
    }

    assets_catalog_apply_cfg(&db->catalog, &db->cfg);
    assets_cache_init(&db->cache, strbuf_str(&db->paths.cache), &opts);
    return db;
}

void assets_db_free(struct assets_db *db)
{
    if (!db) return;
    assets_db_cancel_scan(db);
    assets_db_flush_cfg(db);
    assets_cache_free(&db->cache);
    assets_embed_store_free(&db->embeds);
    assets_catalog_free(&db->catalog);
    assets_cfg_free(&db->cfg);
    strbuf_free(&db->paths.cfg);
    strbuf_free(&db->paths.cache);
    strbuf_free(&db->paths.default_root);
    strbuf_free(&db->paths.prefabs);
    mem_free(db);
}

bool assets_db_poll(struct assets_db *db)
{
    assert(db);
    assets_cache_poll(&db->cache);

    if (db->flush.dirty &&
        !engine_wake_pending(db->flush.dirty_ts, cfg_flush_delay, sys_now()))
    {
        assets_db_flush_cfg(db);
    }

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

void assets_db_frame_end(struct assets_db *db)
{
    assert(db);
    assets_cache_frame_end(&db->cache);
}

bool assets_db_pending(const struct assets_db *db)
{
    assert(db);
    return db->scan != nullptr || assets_cache_pending(&db->cache);
}

bool assets_db_canvas_pending(const struct assets_db *db)
{
    assert(db);
    return assets_cache_canvas_pending(&db->cache);
}

uint32_t assets_db_gen(const struct assets_db *db)
{
    assert(db);
    return db->gen;
}

uint64_t assets_db_tex_gen(const struct assets_db *db)
{
    assert(db);
    return db->cache.tex_gen[cache_tier_thumb]
         + db->cache.tex_gen[cache_tier_preview]
         + db->cache.tex_gen[cache_tier_canvas];
}

uint64_t assets_db_canvas_tex_gen(const struct assets_db *db)
{
    assert(db);
    return db->cache.tex_gen[cache_tier_canvas];
}

struct str assets_db_prefabs_dir(const struct assets_db *db)
{
    assert(db);
    return strbuf_str(&db->paths.prefabs);
}

void assets_db_scan_async(struct assets_db *db)
{
    assert(db);
    assets_db_cancel_scan(db);

    struct assets_scan_job *job = mem_alloc_t(job);
    job->read_only = db->read_only;
    assets_clone_scan_cfg(&job->cfg, &db->cfg);
    if (!strbuf_empty(&db->paths.cache))
        strbuf_set(&job->cache_dir, strbuf_str(&db->paths.cache));
    if (!strbuf_empty(&db->paths.prefabs))
        strbuf_set(&job->prefabs_dir, strbuf_str(&db->paths.prefabs));

    if (db->catalog.entries.len > 0) {
        if (!mfile_is_nil(db->catalog.map) && !strbuf_empty(&db->paths.cache))
            path_join(&job->prev.idx_path, strbuf_str(&db->paths.cache), str_lit("assets.idx"));
        else if (!strbuf_empty(&db->catalog.owned))
            job->prev.blob = strbuf_clone(&db->catalog.owned);
    }

    db->scan = job;
    job->worker = worker_spawn(assets_scan_worker, job);
}

static bool assets_db_scan_sync_with(struct assets_db *db, bool force_prefabs)
{
    assert(db);
    assets_db_cancel_scan(db);

    struct assets_scan_ctx ctx = { .force_prefabs = force_prefabs };
    locus_cleanup(assets_catalog_builder_free) struct assets_catalog_builder b = {0};
    const struct assets_catalog *prev = db->catalog.entries.len ? &db->catalog : nullptr;

    bool ok = assets_scan_build(
            &db->cfg, strbuf_str(&db->paths.prefabs), prev, &ctx, &b);
    struct assets_catalog next = {0};
    if (ok) {
        ok = assets_build_catalog(
                &b, strbuf_str(&db->paths.cache), db->read_only, &next);
    }

    assets_record_scan_stats(
            &db->last_scan, &ctx, ok ? assets_scan_idle : assets_scan_error);

    if (!ok) {
        assets_catalog_free(&next);
        return false;
    }

    assets_db_commit_catalog(db, next);
    return true;
}

bool assets_db_scan_sync(struct assets_db *db)
{
    return assets_db_scan_sync_with(db, false);
}

static void assets_db_evict_prefabs(struct assets_db *db)
{
    for (uint32_t i = 0; i < db->catalog.entries.len; ++i) {
        const struct assets_entry_rec *e = &db->catalog.entries.v[i];
        if (e->kind == asset_kind_prefab)
            assets_cache_evict_id(&db->cache, e->id);
    }
}

bool assets_db_rescan_prefabs(struct assets_db *db)
{
    assert(db);
    assets_db_evict_prefabs(db);
    if (!assets_db_scan_sync_with(db, true)) return false;
    assets_db_evict_prefabs(db);
    return true;
}

bool assets_db_delete_prefab(struct assets_db *db, asset_id id)
{
    assert(db);
    if (db->read_only || id == asset_id_nil || strbuf_empty(&db->paths.prefabs))
        return false;

    const struct assets_entry_rec *e = assets_catalog_find(&db->catalog, id);
    if (!e || e->kind != asset_kind_prefab) return false;

    locus_cleanup(strbuf_free) struct strbuf disk_path =
        strbuf_from(assets_catalog_str(&db->catalog, e->disk_path));
    if (!path_has_ext(strbuf_str(&disk_path), str_lit("prefab"))) return false;

    locus_cleanup(strbuf_free) struct strbuf real_prefabs = {0};
    locus_cleanup(strbuf_free) struct strbuf real_disk = {0};
    if (!path_realpath(&real_prefabs, strbuf_str(&db->paths.prefabs)) ||
        !path_realpath(&real_disk, strbuf_str(&disk_path)))
        return false;
    if (!path_has_ext(strbuf_str(&real_disk), str_lit("prefab"))) return false;

    locus_cleanup(strbuf_free) struct strbuf rel = {0};
    if (!path_rel(&rel, strbuf_str(&real_prefabs), strbuf_str(&real_disk)))
        return false;

    struct str rs = strbuf_str(&rel);
    if (!rs.len || str_eq(rs, str_lit(".")) || str_eq(rs, str_lit("..")) ||
        str_starts_with(rs, str_lit("../")) || path_is_abs(rs))
        return false;

    if (!file_remove(strbuf_str(&disk_path))) return false;
    assets_cache_evict_id(&db->cache, id);
    return assets_db_rescan_prefabs(db);
}

struct assets_progress assets_db_progress(const struct assets_db *db)
{
    assert(db);
    struct assets_progress p = {0};
    if (db->scan) assets_record_scan_stats(&p, &db->scan->ctx, assets_scan_running);
    else p = db->last_scan;

    assets_cache_progress(&db->cache, &p);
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
        .pck = { .off = e->pck.off, .size = e->pck.size },
        .kind = e->kind,
        .flags = e->flags,
        .w = e->w,
        .h = e->h,
    };
}

static bool assets_db_resolve_src(
        const struct assets_db *db, asset_id id, struct cache_src *out)
{
    const struct assets_entry_rec *e = assets_catalog_find(&db->catalog, id);
    if (e) {
        *out = assets_db_cache_src(db, id, e);
        return true;
    }

    const struct assets_embed_item *em = assets_embed_find(&db->embeds, id);
    if (!em || !em->bytes.len) return false;
    *out = assets_embed_cache_src(em);
    return true;
}

static struct assets_tex assets_db_lru_get(
        struct assets_db *db, asset_id id,
        enum assets_cache_tier tier, uint32_t viewport_gen)
{
    assert(db);
    struct assets_tex tex = {0};
    if (assets_cache_get_lru(&db->cache, id, tier, viewport_gen, &tex))
        return tex;

    struct cache_src src = {0};
    if (!assets_db_resolve_src(db, id, &src))
        return (struct assets_tex) {0};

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
    assert(db);
    if (assets_cache_in_export(&db->cache)) {
        struct assets_tex tex = {0};
        if (assets_cache_export_get(&db->cache, id, &tex))
            return tex;
        struct cache_src src = {0};
        if (!assets_db_resolve_src(db, id, &src))
            return (struct assets_tex) {0};
        return assets_cache_export_decode(&db->cache, &src);
    }

    struct assets_tex tex = assets_db_lru_get(db, id, cache_tier_canvas, 0U);
    if (tex.tex) return tex;

    struct assets_tex thumb = {0};
    if (assets_cache_thumb_fallback(&db->cache, id, &thumb)) {
        thumb.pending = tex.pending;
        return thumb;
    }
    return tex;
}

struct assets_tex assets_db_tex_peek(const struct assets_db *db, asset_id id)
{
    assert(db);
    struct assets_tex tex = {0};
    if (assets_cache_peek_tex(&db->cache, id, &tex))
        return tex;
    return (struct assets_tex) {0};
}

void assets_db_set_gpu_policy(
        struct assets_db *db, uint32_t budget_mb, uint32_t canvas_max_px)
{
    assert(db);
    assets_cache_set_gpu_policy(&db->cache, budget_mb, canvas_max_px);
}

void assets_db_set_canvas_budget(struct assets_db *db, size_t bytes)
{
    assert(db);
    assets_cache_set_canvas_budget(&db->cache, bytes);
}

struct assets_gpu_stats assets_db_gpu_stats(const struct assets_db *db)
{
    assert(db);
    return assets_cache_gpu_stats(&db->cache);
}

struct assets_export_guard assets_db_export_begin(struct assets_db *db)
{
    if (!db) return (struct assets_export_guard) {0};
    assets_cache_export_begin(&db->cache);
    return (struct assets_export_guard) { .db = db };
}

void assets_db_export_end(struct assets_export_guard *guard)
{
    if (!guard || !guard->db) return;
    assets_cache_export_end(&guard->db->cache);
    guard->db = nullptr;
}

bool assets_db_decode_thumb_sync(
        struct assets_db *db, asset_id id, struct image *out)
{
    assert(db && out);
    *out = (struct image) {0};
    struct cache_src src = {0};
    if (!assets_db_resolve_src(db, id, &src))
        return false;

    bool saved = false;
    bool ok = assets_cache_decode_thumb_sync(
            strbuf_str(&db->paths.cache), &src, db->read_only, out, &saved);
    if (saved) atomic_fetch_add_explicit(&db->cache.thumbs.gen, 1U, memory_order_relaxed);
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
