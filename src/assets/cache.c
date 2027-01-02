/* cache.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & internal types
// -----------------------------------------------------------------------------

constexpr size_t cache_workers_count = 2;
constexpr size_t cache_poll_batch_max = 8;

enum assets_cache_tier : uint8_t
{
    cache_tier_thumb = 0,
    cache_tier_preview,
    cache_tier_canvas,
    cache_tier_len,
};

struct cache_job
{
    asset_id id;
    struct strbuf disk_path;
    struct { uint64_t off, size; } pck;
    u8_arr embed_bytes;
    enum assets_cache_tier tier;
    enum asset_kind kind;
    enum asset_flags flags;
    uint32_t w, h;
    uint32_t max_px;
    uint32_t viewport_gen;
    bool is_embed;
};

struct cache_result
{
    asset_id id;
    enum assets_cache_tier tier;
    enum asset_kind kind;
    uint32_t max_px;
    uint32_t viewport_gen;
    bool full_res;
    struct image img;
};

struct assets_cache
{
    struct strbuf cache_dir; // Immutable after init; read-only on workers
    bool read_only;          // Immutable after init; skips disk writes on workers
    struct { struct cache_lru thumbs, previews, canvas; } lru;
    struct worker_pool *pool;

    struct { uint64_t gen; bool ended; } frame;
    struct { size_t cur, last; bool over_budget; } working_set;
    struct
    {
        struct { size_t thumb, preview; } override;
        uint32_t canvas_max_px;
        bool auto_budget;
    } policy;
    struct
    {
        uint32_t depth;
        uint64_t frame_gen;
        struct cache_lru lru;
    } export;

    uint64_t tex_gen[cache_tier_len]; // Per-tier GPU texture upload/eviction generations

    uint32_t main_viewport_gen;         // Main-thread viewport generation
    struct
    {
        locus_atomic uint64_t state;    // Packed (viewport_gen << 32) | thumbs_done
        uint32_t total;                 // Main-thread count for current viewport_gen
        locus_atomic uint32_t gen;      // Bumped on disk thumb writes & cache clears
    } thumbs;

    struct
    {
        uint64_t pushed;
        locus_atomic uint64_t finished;
    } jobs;

    // Main-thread-only tracking sets (no locking needed)
    struct
    {
        struct hset *tier[cache_tier_len];
        struct hset *thumb_bg; // viewport_gen == 0U thumb requests (survive viewport_gen bumps)
    } inflight;
    struct hset *failed[cache_tier_len];
};


// -----------------------------------------------------------------------------
// worker_pool callbacks & tracking helpers
// -----------------------------------------------------------------------------

static void cache_job_drop(void *raw, void *ctx)
{
    struct cache_job *job = raw;
    if (!job) return;
    struct assets_cache *c = ctx;
    strbuf_free(&job->disk_path);
    arr_free(&job->embed_bytes);
    mem_free(job);
    if (c) atomic_fetch_add_explicit(&c->jobs.finished, 1U, memory_order_release);
}

static void cache_result_drop(void *raw, void *)
{
    struct cache_result *res = raw;
    if (!res) return;
    image_free(&res->img);
    mem_free(res);
}

static bool cache_job_keep_vgen(void *raw, void *ctx)
{
    const struct cache_job *job = raw;
    uint32_t vgen = *(const uint32_t *) ctx;
    return job->viewport_gen == 0U || job->viewport_gen == vgen;
}

static inline uint64_t cache_thumbs_pack(uint32_t vgen, uint32_t done)
{
    return ((uint64_t) vgen << 32) | (uint64_t) done;
}

static struct image cache_worker_decode(
        struct assets_cache *c, const struct cache_job *job,
        bool *out_saved, bool *out_full_res)
{
    if (out_full_res) *out_full_res = false;
    struct cache_src src = {
        .id = job->id,
        .disk_path = strbuf_str(&job->disk_path),
        .pck = { .off = job->pck.off, .size = job->pck.size },
        .embed = { .ptr = job->embed_bytes.v, .len = job->embed_bytes.len },
        .kind = job->kind,
        .flags = job->flags,
        .w = job->w,
        .h = job->h,
        .is_embed = job->is_embed,
    };
    switch (job->tier)
    {
    case cache_tier_thumb: {
        return cache_decode_thumb(
                strbuf_str(&c->cache_dir), &src, c->read_only,
                &c->thumbs.state, job->viewport_gen, out_saved);
    }
    case cache_tier_preview: {
        uint32_t px = job->max_px ? job->max_px : assets_preview_max_px;
        return cache_decode_scaled(&src, px, px, out_full_res);
    }
    case cache_tier_canvas: {
        uint32_t px = job->max_px ? job->max_px : assets_canvas_max_px_high;
        return cache_decode_scaled(&src, px, px, out_full_res);
    }
    default: {
        assert(false);
        return (struct image) {0};
    }
    }
}

static void *cache_worker_run(void *raw, void *ctx)
{
    struct cache_job *job = raw;
    struct assets_cache *c = ctx;

    if (job->tier == cache_tier_thumb && job->viewport_gen != 0U
     && (uint32_t) (atomic_load_explicit(&c->thumbs.state, memory_order_acquire) >> 32)
        != job->viewport_gen) {
        cache_job_drop(job, c);
        return nullptr;
    }

    bool saved = false;
    bool full_res = false;
    struct image img = cache_worker_decode(c, job, &saved, &full_res);
    if (saved) atomic_fetch_add_explicit(&c->thumbs.gen, 1U, memory_order_relaxed);

    if (job->tier == cache_tier_thumb && job->viewport_gen != 0U) {
        uint64_t cur = atomic_load_explicit(&c->thumbs.state, memory_order_acquire);
        while (true) {
            if ((uint32_t) (cur >> 32) != job->viewport_gen) {
                image_free(&img);
                cache_job_drop(job, c);
                return nullptr;
            }
            uint64_t next = cache_thumbs_pack(
                    job->viewport_gen, u32_saturate_add((uint32_t) cur, 1U));
            if (atomic_compare_exchange_weak_explicit(
                        &c->thumbs.state, &cur, next,
                        memory_order_acq_rel, memory_order_acquire))
                break;
        }
    }

    struct cache_result *res = mem_alloc_t(res);
    *res = (struct cache_result) {
        .id = job->id,
        .tier = job->tier,
        .kind = job->kind,
        .max_px = job->max_px,
        .viewport_gen = job->viewport_gen,
        .full_res = full_res,
        .img = img,
    };
    cache_job_drop(job, c);
    return res;
}

static struct cache_lru *cache_lru_for(
        struct assets_cache *c, enum assets_cache_tier tier)
{
    switch (tier)
    {
    case cache_tier_thumb:   { return &c->lru.thumbs; }
    case cache_tier_preview: { return &c->lru.previews; }
    case cache_tier_canvas:  { return &c->lru.canvas; }
    default: { assert(false); return nullptr; }
    }
}

static struct render_tex_alloc_opts cache_upload_opts(
        enum assets_cache_tier tier, enum asset_kind kind)
{
    if (tier == cache_tier_preview) {
        return (struct render_tex_alloc_opts) {
            .vram_cat = engine_vram_assets_lru,
        };
    }
    switch (kind)
    {
    case asset_kind_floor: {
        return (struct render_tex_alloc_opts) {
            .wrap_x = render_wrap_repeat,
            .wrap_y = render_wrap_repeat,
            .vram_cat = engine_vram_assets_lru,
        };
    }
    case asset_kind_path:
    case asset_kind_wall: {
        return (struct render_tex_alloc_opts) {
            .wrap_x = render_wrap_repeat,
            .wrap_y = render_wrap_clamp,
            .vram_cat = engine_vram_assets_lru,
        };
    }
    default: {
        return (struct render_tex_alloc_opts) {
            .wrap_x = render_wrap_clamp,
            .wrap_y = render_wrap_clamp,
            .vram_cat = engine_vram_assets_lru,
        };
    }
    }
}

static void cache_set_viewport_gen(struct assets_cache *c, uint32_t vgen)
{
    if (vgen == 0U || vgen == c->main_viewport_gen) return;
    c->main_viewport_gen = vgen;
    atomic_store_explicit(&c->thumbs.state, cache_thumbs_pack(vgen, 0U), memory_order_release);
    c->thumbs.total = 0;
    hset_clear(c->inflight.tier[cache_tier_thumb]);
    worker_pool_filter(c->pool, worker_prio_normal, cache_job_keep_vgen, &vgen);
}

static void cache_clear_tracking(struct assets_cache *c)
{
    for (size_t i = 0; i < cache_tier_len; ++i) {
        hset_free(c->inflight.tier[i]);
        c->inflight.tier[i] = nullptr;
        hset_free(c->failed[i]);
        c->failed[i] = nullptr;
    }
    hset_free(c->inflight.thumb_bg);
    c->inflight.thumb_bg = nullptr;
    atomic_store_explicit(&c->thumbs.state,
            cache_thumbs_pack(c->main_viewport_gen, 0U), memory_order_release);
    c->thumbs.total = 0;
}


static size_t cache_resolve_canvas_bytes(size_t explicit_bytes, bool *out_auto);
static size_t cache_resolve_thumb_bytes(const struct assets_cache *c);
static uint32_t cache_resolve_canvas_max_px(uint32_t max_px);


// -----------------------------------------------------------------------------
// public cache lifecycle & entrypoints
// -----------------------------------------------------------------------------

static void assets_cache_init(
        struct assets_cache *c, struct str cache_dir,
        const struct assets_db_opts *opts)
{
    *c = (struct assets_cache) { .frame = { .gen = 1U, .ended = true } };
    if (!str_empty(cache_dir)) strbuf_set(&c->cache_dir, cache_dir);
    c->read_only = opts->read_only;
    c->policy.override.thumb = opts->gpu.thumb_bytes;
    c->policy.override.preview = opts->gpu.preview_bytes;
    c->lru.canvas.bytes.budget = cache_resolve_canvas_bytes(
            opts->gpu.canvas_bytes, &c->policy.auto_budget);
    c->lru.thumbs.bytes.budget = cache_resolve_thumb_bytes(c);
    c->lru.previews.bytes.budget = c->policy.override.preview
        ? c->policy.override.preview
        : assets_gpu_preview_bytes;
    c->policy.canvas_max_px = cache_resolve_canvas_max_px(opts->gpu.canvas_max_px);
    c->pool = worker_pool_alloc((struct worker_pool_opts) {
        .threads = cache_workers_count,
        .run = cache_worker_run,
        .drop_job = cache_job_drop,
        .drop_result = cache_result_drop,
        .ctx = c,
        .lazy = true,
    });
}

static void assets_cache_free(struct assets_cache *c)
{
    if (!c) return;

    worker_pool_free(c->pool);
    cache_clear_tracking(c);
    cache_lru_free(&c->lru.thumbs, &c->tex_gen[cache_tier_thumb]);
    cache_lru_free(&c->lru.previews, &c->tex_gen[cache_tier_preview]);
    cache_lru_free(&c->lru.canvas, &c->tex_gen[cache_tier_canvas]);
    cache_lru_free(&c->export.lru, nullptr);
    strbuf_free(&c->cache_dir);
    *c = (struct assets_cache) { .frame = { .gen = 1U, .ended = true } };
}

static void assets_cache_reset_failed(struct assets_cache *c)
{
    for (size_t i = 0; i < cache_tier_len; ++i) {
        hset_free(c->failed[i]);
        c->failed[i] = nullptr;
    }
}

static bool cache_id_inflight(const struct assets_cache *c, asset_id id)
{
    if (id == asset_id_nil) return false;
    if (c->inflight.thumb_bg && hset_test(c->inflight.thumb_bg, id)) return true;
    for (size_t i = 0; i < cache_tier_len; ++i) {
        if (c->inflight.tier[i] && hset_test(c->inflight.tier[i], id)) return true;
    }
    return false;
}

static void assets_cache_evict_mem(struct assets_cache *c, asset_id id)
{
    if (id == asset_id_nil) return;
    if (cache_id_inflight(c, id)) {
        worker_pool_stop(c->pool);
        cache_clear_tracking(c);
    }

    cache_lru_evict_id(&c->lru.thumbs, id, &c->tex_gen[cache_tier_thumb]);
    cache_lru_evict_id(&c->lru.previews, id, &c->tex_gen[cache_tier_preview]);
    cache_lru_evict_id(&c->lru.canvas, id, &c->tex_gen[cache_tier_canvas]);
    cache_lru_evict_id(&c->export.lru, id, nullptr);
    c->working_set.cur = 0;
    c->frame.gen++;
    c->frame.ended = true;
    for (size_t i = 0; i < cache_tier_len; ++i) {
        if (c->failed[i]) (void) hset_del(c->failed[i], id);
    }
}

static void assets_cache_evict_id(struct assets_cache *c, asset_id id)
{
    if (id == asset_id_nil) return;
    if (!cache_id_inflight(c, id) &&
        (worker_pool_pending(c->pool) > 0 ||
         c->jobs.pushed != atomic_load_explicit(&c->jobs.finished, memory_order_acquire)))
    {
        worker_pool_stop(c->pool);
        cache_clear_tracking(c);
    }
    assets_cache_evict_mem(c, id);

    locus_cleanup(strbuf_free) struct strbuf cpath = {0};
    if (!c->read_only && cache_thumb_path(strbuf_str(&c->cache_dir), id, &cpath) &&
        file_remove(strbuf_str(&cpath)))
    {
        atomic_fetch_add_explicit(&c->thumbs.gen, 1U, memory_order_relaxed);
    }
}

static bool assets_cache_pending(const struct assets_cache *c)
{
    if (c->inflight.thumb_bg && c->inflight.thumb_bg->len > 0) return true;
    for (size_t i = 0; i < cache_tier_len; ++i) {
        if (c->inflight.tier[i] && c->inflight.tier[i]->len > 0) return true;
    }
    return false;
}

static bool assets_cache_canvas_pending(const struct assets_cache *c)
{
    return c->inflight.tier[cache_tier_canvas]
        && c->inflight.tier[cache_tier_canvas]->len > 0;
}

static void assets_cache_frame_end(struct assets_cache *c)
{
    cache_lru_trim_protected(&c->lru.canvas, c->frame.gen, &c->tex_gen[cache_tier_canvas]);
    cache_lru_trim_protected(&c->lru.thumbs, c->frame.gen, &c->tex_gen[cache_tier_thumb]);
    cache_lru_trim_protected(&c->lru.previews, c->frame.gen, &c->tex_gen[cache_tier_preview]);
    c->working_set.last = c->working_set.cur;
    c->working_set.over_budget = (c->lru.canvas.bytes.budget > 0 &&
            c->working_set.last > c->lru.canvas.bytes.budget);
    c->working_set.cur = 0;
    c->frame.gen++;
    c->frame.ended = true;
}

static void assets_cache_poll(struct assets_cache *c)
{
    if (!c->frame.ended)
        c->frame.gen++;
    c->working_set.cur = 0;
    c->frame.ended = false;

    void *batch[cache_poll_batch_max] = {0};
    size_t count = worker_pool_poll(c->pool, batch, cache_poll_batch_max);
    uint64_t min_keep = (c->frame.gen > 1U) ? (c->frame.gen - 1U) : 0U;

    for (size_t i = 0; i < count; ++i) {
        struct cache_result *res = batch[i];
        if (res->tier == cache_tier_thumb && res->viewport_gen != 0U &&
            res->viewport_gen != c->main_viewport_gen)
        {
            cache_result_drop(res, nullptr);
            continue;
        }

        if (res->tier == cache_tier_thumb && res->viewport_gen == 0U)
            (void) hset_del(c->inflight.thumb_bg, res->id);
        else
            (void) hset_del(c->inflight.tier[res->tier], res->id);

        if (image_is_nil(res->img)) {
            assert(res->id != asset_id_nil);
            c->failed[res->tier] = hset_put(c->failed[res->tier], res->id);
            cache_result_drop(res, nullptr);
            continue;
        }

        if (res->tier == cache_tier_canvas &&
            res->max_px != c->policy.canvas_max_px &&
            !(res->full_res && res->img.w <= c->policy.canvas_max_px &&
              res->img.h <= c->policy.canvas_max_px))
        {
            cache_result_drop(res, nullptr);
            continue;
        }

        uint32_t w = res->img.w;
        uint32_t h = res->img.h;
        uint32_t tex = render_tex_alloc(&res->img, cache_upload_opts(res->tier, res->kind));
        if (tex) {
            struct cache_lru_entry ent = {
                .id = res->id, .tex = tex, .w = w, .h = h, .full_res = res->full_res,
            };
            cache_lru_put(
                    cache_lru_for(c, res->tier), ent,
                    c->frame.gen, min_keep, &c->tex_gen[res->tier]);
            c->tex_gen[res->tier]++;
        }
        else {
            c->failed[res->tier] = hset_put(c->failed[res->tier], res->id);
        }
        cache_result_drop(res, nullptr);
    }

    bool more = worker_pool_pending(c->pool) > 0;
    size_t inflight_n = c->inflight.tier[cache_tier_thumb]
        ? c->inflight.tier[cache_tier_thumb]->len : 0U;
    if (c->thumbs.total > 0 && inflight_n == 0U && !more) {
        atomic_store_explicit(&c->thumbs.state,
                cache_thumbs_pack(c->main_viewport_gen, 0U), memory_order_release);
        c->thumbs.total = 0;
    }
    if (count > 0 || more) engine_redraw();
}

static bool assets_cache_get_lru(
        struct assets_cache *c, asset_id id, enum assets_cache_tier tier,
        uint32_t viewport_gen, struct assets_tex *out)
{
    if (tier == cache_tier_thumb) cache_set_viewport_gen(c, viewport_gen);
    size_t *ws_bytes = (tier == cache_tier_canvas) ? &c->working_set.cur : nullptr;
    return cache_lru_get(cache_lru_for(c, tier), id, c->frame.gen, ws_bytes, out);
}

static bool assets_cache_thumb_fallback(
        struct assets_cache *c, asset_id id, struct assets_tex *out)
{
    return cache_lru_get(&c->lru.thumbs, id, c->frame.gen, nullptr, out);
}

static bool assets_cache_peek_tex(
        const struct assets_cache *c, asset_id id, struct assets_tex *out)
{
    if (c->export.depth > 0 && cache_lru_peek(&c->export.lru, id, false, out))
        return true;
    if (cache_lru_peek(&c->lru.canvas, id, false, out))
        return true;
    return cache_lru_peek(&c->lru.thumbs, id, false, out);
}

static bool assets_cache_enqueue(
        struct assets_cache *c, const struct cache_src *src,
        enum assets_cache_tier tier, uint32_t viewport_gen)
{
    if (!src || src->id == asset_id_nil) return false;
    if (!src->is_embed && str_empty(src->disk_path)) return false;
    if (src->is_embed && (!src->embed.ptr || !src->embed.len)) return false;
    if (hset_test(c->failed[tier], src->id)) return false;

    if (tier == cache_tier_thumb) {
        cache_set_viewport_gen(c, viewport_gen);
        if (hset_test(c->inflight.tier[cache_tier_thumb], src->id) ||
            hset_test(c->inflight.thumb_bg, src->id))
        {
            return true;
        }
        if (viewport_gen == 0U) {
            c->inflight.thumb_bg = hset_put(c->inflight.thumb_bg, src->id);
        }
        else {
            c->inflight.tier[cache_tier_thumb] = hset_put(c->inflight.tier[cache_tier_thumb], src->id);
            c->thumbs.total++;
        }
    }
    else {
        if (hset_test(c->inflight.tier[tier], src->id)) return true;
        c->inflight.tier[tier] = hset_put(c->inflight.tier[tier], src->id);
    }

    uint32_t max_px = (tier == cache_tier_canvas)
        ? c->policy.canvas_max_px
        : ((tier == cache_tier_preview) ? assets_preview_max_px : 0U);

    struct cache_job *job = mem_alloc_t(job);
    *job = (struct cache_job) {
        .id = src->id,
        .disk_path = src->is_embed ? (struct strbuf) {0} : strbuf_from(src->disk_path),
        .pck = { .off = src->pck.off, .size = src->pck.size },
        .tier = tier,
        .kind = src->kind,
        .flags = src->flags,
        .w = src->w,
        .h = src->h,
        .max_px = max_px,
        .viewport_gen = viewport_gen,
        .is_embed = src->is_embed,
    };
    if (src->is_embed) {
        arr_resize(&job->embed_bytes, src->embed.len);
        memcpy(job->embed_bytes.v, src->embed.ptr, src->embed.len);
    }
    enum worker_prio prio = (tier == cache_tier_thumb)
        ? worker_prio_normal : worker_prio_high;
    c->jobs.pushed++;
    worker_pool_push(c->pool, prio, job);
    return true;
}

static void assets_cache_progress(
        const struct assets_cache *c, struct assets_progress *out)
{
    uint64_t st = atomic_load_explicit(&c->thumbs.state, memory_order_acquire);
    out->thumbs.done = ((uint32_t) (st >> 32) == c->main_viewport_gen) ? (uint32_t) st : 0U;
    out->thumbs.total = c->thumbs.total;
    out->thumbs.gen = atomic_load_explicit(&c->thumbs.gen, memory_order_relaxed);
}

static struct assets_cache_stats assets_cache_stats(const struct assets_cache *c)
{
    return cache_disk_stats(strbuf_str(&c->cache_dir));
}

static bool assets_cache_clear_thumbs(struct assets_cache *c)
{
    worker_pool_stop(c->pool);
    cache_clear_tracking(c);

    size_t thumb_budget = c->lru.thumbs.bytes.budget;
    cache_lru_free(&c->lru.thumbs, &c->tex_gen[cache_tier_thumb]);
    c->lru.thumbs.bytes.budget = thumb_budget;

    bool ok = c->read_only || cache_disk_clear_thumbs(strbuf_str(&c->cache_dir));
    atomic_fetch_add_explicit(&c->thumbs.gen, 1U, memory_order_relaxed);
    return ok;
}

static bool assets_cache_decode_thumb_sync(
        struct str cache_dir, const struct cache_src *src,
        bool read_only, struct image *out, bool *out_saved)
{
    assert(out);
    *out = cache_decode_thumb(cache_dir, src, read_only, nullptr, 0U, out_saved);
    return !image_is_nil(*out);
}
