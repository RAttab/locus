/* cache.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & internal types
// -----------------------------------------------------------------------------

constexpr size_t cache_workers_count = 2;
constexpr size_t cache_poll_batch_max = 8;
constexpr uint8_t cache_webp_quality = 85;

enum assets_cache_tier : uint8_t
{
    cache_tier_thumb = 0,
    cache_tier_preview,
    cache_tier_canvas,
    cache_tier_len,
};

struct cache_src
{
    asset_id id;
    struct str disk_path;
    struct { uint64_t off, size; } pck;
    struct { const uint8_t *ptr; size_t len; } embed;
    enum asset_kind kind;
    enum asset_flags flags;
    uint32_t w, h;
    bool is_embed;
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
    uint32_t viewport_gen;
    bool is_embed;
};

struct cache_result
{
    asset_id id;
    enum assets_cache_tier tier;
    enum asset_kind kind;
    uint32_t viewport_gen;
    struct image img;
};

struct cache_lru_node
{
    asset_id id;
    uint32_t tex;
    uint32_t w, h;
    size_t bytes;
    uint64_t last_frame;
    struct cache_lru_node *prev;
    struct cache_lru_node *next;
};

struct cache_lru
{
    size_t cap;
    size_t len;
    struct { size_t used, budget; } bytes;
    struct cache_lru_node *head; // MRU
    struct cache_lru_node *tail; // LRU
    struct htable map;           // asset_id -> (uint64_t)(uintptr_t) node
};

struct assets_cache
{
    struct strbuf cache_dir; // Immutable after init; read-only on workers
    bool read_only;          // Immutable after init; skips disk writes on workers
    struct { struct cache_lru thumbs, previews, canvas; } lru;
    struct worker_pool *pool;

    struct
    {
        uint64_t gen;
        struct { size_t cur, prev; } bytes;
        bool blocked;
    } canvas_frame;
    uint64_t tex_gen; // Incremented on GPU texture upload completion

    uint32_t main_viewport_gen;         // Main-thread viewport generation
    struct
    {
        locus_atomic uint64_t state;    // Packed (viewport_gen << 32) | thumbs_done
        uint32_t total;                 // Main-thread count for current viewport_gen
        locus_atomic uint32_t gen;      // Bumped on disk thumb writes & cache clears
    } thumbs;

    // Main-thread-only tracking sets (no locking needed)
    struct
    {
        struct hset *tier[cache_tier_len];
        struct hset *thumb_bg; // viewport_gen == 0U thumb requests (survive viewport_gen bumps)
    } inflight;
    struct hset *failed[cache_tier_len];
};


// -----------------------------------------------------------------------------
// disk cache & CPU decode
// -----------------------------------------------------------------------------

static bool cache_thumbs_dir(struct str cache_dir, struct strbuf *out)
{
    strbuf_clear(out);
    if (str_empty(cache_dir)) return false;
    path_join(out, cache_dir, str_lit("thumbs"));
    return true;
}

static bool cache_thumb_path(struct str cache_dir, asset_id id, struct strbuf *out)
{
    if (id == asset_id_nil || !cache_thumbs_dir(cache_dir, out)) {
        strbuf_clear(out);
        return false;
    }
    strbuf_fmt(out, "/%02x/%016llx.webp",
            (unsigned) ((id >> 56) & 0xFFU), (unsigned long long) id);
    return true;
}

static bool cache_save_thumb_webp(struct str cache_path, const struct image *thumb)
{
    if (str_empty(cache_path) || !thumb || image_is_nil(*thumb)) return false;

    bool saved = false;
    struct image_buf webp = image_encode(thumb, (struct image_opts) {
        .format = image_format_webp,
        .quality = cache_webp_quality,
    });
    if (webp.data && webp.len && dir_create_all(path_parent(cache_path)))
        saved = file_write_atomic(cache_path, webp.data, webp.len, false);
    image_buf_free(&webp);
    return saved;
}

static void cache_thumb_bounds(
        enum asset_kind kind, enum asset_flags flags,
        uint32_t *out_w, uint32_t *out_h)
{
    bool strip = (kind == asset_kind_path) ||
        (kind == asset_kind_wall && !(flags & asset_flag_wall_end));
    *out_w = strip ? assets_thumb_strip_w : assets_thumb_px;
    *out_h = assets_thumb_px;
}

static struct image cache_decode_scaled(
        const struct cache_src *src, uint32_t max_w, uint32_t max_h)
{
    locus_cleanup(image_free) struct image img = {0};
    if (src->is_embed) {
        if (!src->embed.ptr || !src->embed.len) return (struct image) {0};
        img = image_decode(src->embed.ptr, src->embed.len);
    }
    else {
        if (str_empty(src->disk_path)) return (struct image) {0};
        locus_cleanup(mfile_close) struct mfile mf = mfile_open(src->disk_path);
        if (mfile_is_nil(mf)) return (struct image) {0};

        if (src->kind == asset_kind_prefab) {
            locus_cleanup(arr_cleanup) u8_arr webp = {0};
            if (!assets_prefab_read_thumb_mem(src->disk_path, mfile_str(mf), &webp) || !webp.len)
                return (struct image) {0};
            img = image_decode(webp.v, webp.len);
        }
        else {
            const void *data = mf.ptr;
            size_t len = mf.len;
            if (src->flags & asset_flag_from_pack) {
                if (src->pck.size > mf.len || src->pck.off > mf.len - src->pck.size ||
                    src->pck.size > file_read_default_max)
                    return (struct image) {0};
                data = mf.ptr + src->pck.off;
                len = (size_t) src->pck.size;
            }
            img = image_decode(data, len);
        }
    }

    if (image_is_nil(img)) return (struct image) {0};
    if (img.w <= max_w && img.h <= max_h) {
        struct image out = img;
        img = (struct image) {0};
        return out;
    }

    return image_downscale(&img, max_w, max_h);
}

static struct image cache_decode_thumb(
        struct str cache_dir, const struct cache_src *src,
        bool read_only, bool *out_saved)
{
    if (out_saved) *out_saved = false;
    uint32_t max_w = assets_thumb_px, max_h = assets_thumb_px;
    cache_thumb_bounds(src->kind, src->flags, &max_w, &max_h);

    if (src->is_embed)
        return cache_decode_scaled(src, max_w, max_h);

    uint32_t want_w = 0, want_h = 0;
    if (src->w > 0 && src->h > 0)
        image_fit_size(src->w, src->h, max_w, max_h, &want_w, &want_h);

    locus_cleanup(strbuf_free) struct strbuf cpath = {0};
    struct image fallback = {0};
    if (cache_thumb_path(cache_dir, src->id, &cpath) && file_exists(strbuf_str(&cpath))) {
        struct image cached = image_load(strbuf_str(&cpath));
        if (!image_is_nil(cached)) {
            bool stale = (want_w > assets_thumb_px && cached.w < want_w);
            if (!stale) return cached;
            fallback = cached;
        }
    }

    struct image thumb = cache_decode_scaled(src, max_w, max_h);
    if (image_is_nil(thumb)) return fallback;

    image_free(&fallback);
    if (!read_only && !strbuf_empty(&cpath)) {
        bool saved = cache_save_thumb_webp(strbuf_str(&cpath), &thumb);
        if (out_saved) *out_saved = saved;
    }
    return thumb;
}

static enum dir_walk_ctrl cache_stats_walk(const struct dir_walk_entry *e, void *raw)
{
    struct assets_cache_stats *st = raw;
    if (e->info.is_file && !e->info.is_symlink) {
        st->files++;
        st->bytes = u64_saturate_add(st->bytes, e->info.size);
    }
    return dir_walk_continue;
}

static struct assets_cache_stats cache_disk_stats(struct str cache_dir)
{
    struct assets_cache_stats st = {0};
    locus_cleanup(strbuf_free) struct strbuf thumbs_dir = {0};
    if (!cache_thumbs_dir(cache_dir, &thumbs_dir)) return st;
    if (!path_is_dir(strbuf_str(&thumbs_dir))) return st;

    struct dir_walk_opts opts = { .show_hidden = true, .max_depth = 4 };
    (void) dir_walk(strbuf_str(&thumbs_dir), opts, cache_stats_walk, &st);
    return st;
}

struct cache_clear_lists
{
    strbuf_arr files;
    strbuf_arr dirs;
};

static enum dir_walk_ctrl cache_clear_walk(const struct dir_walk_entry *e, void *raw)
{
    struct cache_clear_lists *lists = raw;
    strbuf_arr *dst = (e->info.is_dir && !e->info.is_symlink) ? &lists->dirs : &lists->files;
    arr_push(dst, strbuf_from(e->path));
    return dir_walk_continue;
}

static bool cache_disk_clear_thumbs(struct str cache_dir)
{
    locus_cleanup(strbuf_free) struct strbuf thumbs_dir = {0};
    if (!cache_thumbs_dir(cache_dir, &thumbs_dir)) return true;
    if (!path_is_dir(strbuf_str(&thumbs_dir))) return true;

    struct cache_clear_lists lists = {0};
    struct dir_walk_opts opts = { .show_hidden = true, .max_depth = 4 };
    bool ok = dir_walk(strbuf_str(&thumbs_dir), opts, cache_clear_walk, &lists);

    for (size_t i = 0; i < lists.files.len; ++i) {
        if (!file_remove(strbuf_str(&lists.files.v[i])) && errno != ENOENT)
            ok = false;
    }
    for (size_t i = lists.dirs.len; i-- > 0; ) {
        if (!dir_remove(strbuf_str(&lists.dirs.v[i])) && errno != ENOENT)
            ok = false;
    }
    if (!dir_remove(strbuf_str(&thumbs_dir)) && errno != ENOENT)
        ok = false;

    strbuf_arr_free(&lists.files);
    strbuf_arr_free(&lists.dirs);
    return ok;
}


// -----------------------------------------------------------------------------
// bounded GPU LRU cache (main thread only)
// -----------------------------------------------------------------------------

static void cache_lru_unlink(struct cache_lru *lru, struct cache_lru_node *n)
{
    if (n->prev) n->prev->next = n->next;
    else lru->head = n->next;

    if (n->next) n->next->prev = n->prev;
    else lru->tail = n->prev;

    n->prev = nullptr;
    n->next = nullptr;
}

static void cache_lru_push_front(struct cache_lru *lru, struct cache_lru_node *n)
{
    n->prev = nullptr;
    n->next = lru->head;
    if (lru->head) lru->head->prev = n;
    else lru->tail = n;
    lru->head = n;
}

static void cache_lru_touch(struct cache_lru *lru, struct cache_lru_node *n)
{
    if (n == lru->head) return;
    cache_lru_unlink(lru, n);
    cache_lru_push_front(lru, n);
}

static void cache_lru_free(struct cache_lru *lru, uint64_t *tex_gen)
{
    struct cache_lru_node *it = lru->head;
    bool had_entries = (it != nullptr);
    while (it) {
        struct cache_lru_node *next = it->next;
        render_tex_free(it->tex);
        mem_free(it);
        it = next;
    }
    htable_free(&lru->map);
    *lru = (struct cache_lru) {0};
    if (had_entries && tex_gen) (*tex_gen)++;
}

static bool cache_lru_get(
        struct cache_lru *lru, asset_id id, uint64_t frame_gen,
        size_t *opt_frame_bytes, struct assets_tex *out)
{
    if (id == asset_id_nil) return false;
    struct htable_ret r = htable_get(&lru->map, id);
    if (!r.ok) return false;

    struct cache_lru_node *n = (struct cache_lru_node *) (uintptr_t) r.value;
    cache_lru_touch(lru, n);
    if (opt_frame_bytes && frame_gen && n->last_frame != frame_gen) {
        n->last_frame = frame_gen;
        *opt_frame_bytes += n->bytes;
    }

    *out = (struct assets_tex) {
        .tex = n->tex,
        .uv = uv_top_down(),
        .w = n->w,
        .h = n->h,
        .pending = false,
    };
    return true;
}

static size_t cache_tex_bytes(uint32_t w, uint32_t h)
{
    // RGBA8 base level + full mip pyramid (~4/3x), always >= 1 byte.
    uint64_t bytes = ((uint64_t) w * h * 4ULL * 4ULL) / 3ULL;
    return (size_t) locus_max(bytes, (uint64_t) 1ULL);
}

static void cache_lru_evict_tail(struct cache_lru *lru, uint64_t *tex_gen)
{
    struct cache_lru_node *victim = lru->tail;
    assert(victim);
    cache_lru_unlink(lru, victim);
    (void) htable_del(&lru->map, victim->id);
    render_tex_free(victim->tex);
    assert(lru->bytes.used >= victim->bytes);
    lru->bytes.used -= victim->bytes;
    lru->len--;
    mem_free(victim);
    if (tex_gen) (*tex_gen)++;
}

static void cache_lru_evict_id(
        struct cache_lru *lru, asset_id id, uint64_t *tex_gen)
{
    if (id == asset_id_nil) return;
    struct htable_ret r = htable_get(&lru->map, id);
    if (!r.ok) return;

    struct cache_lru_node *n = (struct cache_lru_node *) (uintptr_t) r.value;
    cache_lru_unlink(lru, n);
    (void) htable_del(&lru->map, id);
    render_tex_free(n->tex);
    assert(lru->bytes.used >= n->bytes);
    lru->bytes.used -= n->bytes;
    lru->len--;
    mem_free(n);
    if (tex_gen) (*tex_gen)++;
}

static void cache_lru_trim(
        struct cache_lru *lru, size_t min_len, uint64_t *tex_gen)
{
    while (lru->tail && lru->len > min_len &&
           (lru->len > lru->cap ||
            (lru->bytes.budget > 0 && lru->bytes.used > lru->bytes.budget)))
    {
        cache_lru_evict_tail(lru, tex_gen);
    }
}

static void cache_lru_put(
        struct cache_lru *lru, asset_id id, uint32_t tex, uint32_t w, uint32_t h,
        uint64_t *tex_gen)
{
    if (!tex) return;
    assert(lru->cap > 0);

    size_t bytes = cache_tex_bytes(w, h);
    struct htable_ret r = htable_get(&lru->map, id);
    if (r.ok) {
        struct cache_lru_node *n = (struct cache_lru_node *) (uintptr_t) r.value;
        render_tex_free(n->tex);
        assert(lru->bytes.used >= n->bytes);
        lru->bytes.used -= n->bytes;
        n->tex = tex;
        n->w = w;
        n->h = h;
        n->bytes = bytes;
        lru->bytes.used += bytes;
        cache_lru_touch(lru, n);
        cache_lru_trim(lru, 1U, tex_gen);
        return;
    }

    struct cache_lru_node *n = mem_alloc_t(n);
    n->id = id;
    n->tex = tex;
    n->w = w;
    n->h = h;
    n->bytes = bytes;
    cache_lru_push_front(lru, n);
    (void) htable_put(&lru->map, id, (uint64_t) (uintptr_t) n);
    lru->bytes.used += bytes;
    lru->len++;
    cache_lru_trim(lru, 1U, tex_gen);
}


// -----------------------------------------------------------------------------
// worker_pool callbacks & tracking helpers
// -----------------------------------------------------------------------------

static void cache_job_drop(void *raw, void *)
{
    struct cache_job *job = raw;
    if (!job) return;
    strbuf_free(&job->disk_path);
    arr_free(&job->embed_bytes);
    mem_free(job);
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
        struct assets_cache *c, const struct cache_job *job, bool *saved_out)
{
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
    switch (job->tier) {
    case cache_tier_thumb:
        return cache_decode_thumb(strbuf_str(&c->cache_dir), &src, c->read_only, saved_out);
    case cache_tier_preview:
        return cache_decode_scaled(&src, assets_preview_max_px, assets_preview_max_px);
    case cache_tier_canvas:
        return cache_decode_scaled(&src, assets_canvas_max_px, assets_canvas_max_px);
    default:
        assert(false);
        return (struct image) {0};
    }
}

static void *cache_worker_run(void *raw, void *ctx)
{
    struct cache_job *job = raw;
    struct assets_cache *c = ctx;

    if (job->tier == cache_tier_thumb && job->viewport_gen != 0U
     && (uint32_t) (atomic_load_explicit(&c->thumbs.state, memory_order_acquire) >> 32)
        != job->viewport_gen) {
        cache_job_drop(job, nullptr);
        return nullptr;
    }

    bool saved = false;
    struct image img = cache_worker_decode(c, job, &saved);
    if (saved) atomic_fetch_add_explicit(&c->thumbs.gen, 1U, memory_order_relaxed);

    if (job->tier == cache_tier_thumb && job->viewport_gen != 0U) {
        uint64_t cur = atomic_load_explicit(&c->thumbs.state, memory_order_acquire);
        while (true) {
            if ((uint32_t) (cur >> 32) != job->viewport_gen) {
                image_free(&img);
                cache_job_drop(job, nullptr);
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
        .viewport_gen = job->viewport_gen,
        .img = img,
    };
    cache_job_drop(job, nullptr);
    return res;
}

static struct cache_lru *cache_lru_for(
        struct assets_cache *c, enum assets_cache_tier tier)
{
    switch (tier) {
    case cache_tier_thumb:   return &c->lru.thumbs;
    case cache_tier_preview: return &c->lru.previews;
    case cache_tier_canvas:  return &c->lru.canvas;
    default: assert(false);  return nullptr;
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
    switch (kind) {
    case asset_kind_floor:
        return (struct render_tex_alloc_opts) {
            .wrap_x = render_wrap_repeat,
            .wrap_y = render_wrap_repeat,
            .vram_cat = engine_vram_assets_lru,
        };
    case asset_kind_path:
    case asset_kind_wall:
        return (struct render_tex_alloc_opts) {
            .wrap_x = render_wrap_repeat,
            .wrap_y = render_wrap_clamp,
            .vram_cat = engine_vram_assets_lru,
        };
    default:
        return (struct render_tex_alloc_opts) {
            .wrap_x = render_wrap_clamp,
            .wrap_y = render_wrap_clamp,
            .vram_cat = engine_vram_assets_lru,
        };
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


// -----------------------------------------------------------------------------
// public cache lifecycle & entrypoints
// -----------------------------------------------------------------------------

static size_t cache_clamp_canvas_budget(size_t bytes)
{
    constexpr size_t max_bytes = (size_t) assets_gpu_canvas_max_mb * 1024ULL * 1024ULL;
    return bytes ? locus_min(bytes, max_bytes) : assets_gpu_canvas_bytes;
}

static void assets_cache_init(
        struct assets_cache *c, struct str cache_dir,
        const struct assets_db_opts *opts)
{
    *c = (struct assets_cache) { .canvas_frame = { .gen = 1U } };
    if (!str_empty(cache_dir)) strbuf_set(&c->cache_dir, cache_dir);
    c->read_only = opts->read_only;
    c->lru.thumbs.cap = opts->gpu.thumb_cap ? opts->gpu.thumb_cap : assets_gpu_thumb_cap;
    c->lru.previews.cap = opts->gpu.preview_cap ? opts->gpu.preview_cap : assets_gpu_preview_cap;
    c->lru.canvas.cap = opts->gpu.canvas_cap ? opts->gpu.canvas_cap : assets_gpu_canvas_cap;
    c->lru.canvas.bytes.budget = cache_clamp_canvas_budget(opts->gpu.canvas_bytes);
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
    cache_lru_free(&c->lru.thumbs, &c->tex_gen);
    cache_lru_free(&c->lru.previews, &c->tex_gen);
    cache_lru_free(&c->lru.canvas, &c->tex_gen);
    strbuf_free(&c->cache_dir);
    *c = (struct assets_cache) { .canvas_frame = { .gen = 1U } };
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

    cache_lru_evict_id(&c->lru.thumbs, id, &c->tex_gen);
    cache_lru_evict_id(&c->lru.previews, id, &c->tex_gen);
    cache_lru_evict_id(&c->lru.canvas, id, &c->tex_gen);
    c->canvas_frame.bytes = (typeof(c->canvas_frame.bytes)) {0};
    c->canvas_frame.blocked = false;
    c->canvas_frame.gen++;
    for (size_t i = 0; i < cache_tier_len; ++i) {
        if (c->failed[i]) (void) hset_del(c->failed[i], id);
    }
}

static void assets_cache_evict_id(struct assets_cache *c, asset_id id)
{
    if (id == asset_id_nil) return;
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

static void assets_cache_frame_end(struct assets_cache *c)
{
    // If a canvas enqueue was blocked by prev-frame bytes that did not recur
    // this frame (e.g. panning away from prior textures), request one redraw
    // so the next frame polls with the lower working set.
    if (c->canvas_frame.blocked && c->canvas_frame.bytes.cur < c->canvas_frame.bytes.prev)
        engine_redraw();
    c->canvas_frame.blocked = false;
}

static void assets_cache_poll(struct assets_cache *c)
{
    c->canvas_frame.blocked = false;
    c->canvas_frame.bytes.prev = c->canvas_frame.bytes.cur;
    c->canvas_frame.bytes.cur = 0;
    c->canvas_frame.gen++;

    void *batch[cache_poll_batch_max] = {0};
    size_t count = worker_pool_poll(c->pool, batch, cache_poll_batch_max);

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

        uint32_t w = res->img.w;
        uint32_t h = res->img.h;
        uint32_t tex = render_tex_alloc(&res->img, cache_upload_opts(res->tier, res->kind));
        if (tex) {
            cache_lru_put(cache_lru_for(c, res->tier), res->id, tex, w, h, &c->tex_gen);
            c->tex_gen++;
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
    if (tier == cache_tier_canvas) {
        return cache_lru_get(
                &c->lru.canvas, id, c->canvas_frame.gen,
                &c->canvas_frame.bytes.cur, out);
    }
    return cache_lru_get(cache_lru_for(c, tier), id, 0U, nullptr, out);
}

static size_t cache_canvas_est_bytes(const struct cache_src *src)
{
    if (!src || !src->w || !src->h) return 0U;
    uint32_t w = 0, h = 0;
    image_fit_size(src->w, src->h, assets_canvas_max_px, assets_canvas_max_px, &w, &h);
    return (w && h) ? cache_tex_bytes(w, h) : 0U;
}

static bool assets_cache_enqueue(
        struct assets_cache *c, const struct cache_src *src,
        enum assets_cache_tier tier, uint32_t viewport_gen)
{
    if (!src || src->id == asset_id_nil) return false;
    if (!src->is_embed && str_empty(src->disk_path)) return false;
    if (src->is_embed && (!src->embed.ptr || !src->embed.len)) return false;
    if (hset_test(c->failed[tier], src->id)) return false;

    if (tier == cache_tier_canvas && c->lru.canvas.bytes.budget > 0 && c->lru.canvas.len >= 2U) {
        size_t est = cache_canvas_est_bytes(src);
        size_t cur = c->canvas_frame.bytes.cur;
        size_t prev = c->canvas_frame.bytes.prev;
        if (est > 0 && (cur > 0 || prev > 0) &&
            locus_max(cur, prev) + est > c->lru.canvas.bytes.budget)
        {
            if (prev > cur) c->canvas_frame.blocked = true;
            return false;
        }
    }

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
        .viewport_gen = viewport_gen,
        .is_embed = src->is_embed,
    };
    if (src->is_embed) {
        arr_resize(&job->embed_bytes, src->embed.len);
        memcpy(job->embed_bytes.v, src->embed.ptr, src->embed.len);
    }
    enum worker_prio prio = (tier == cache_tier_thumb)
        ? worker_prio_normal : worker_prio_high;
    worker_pool_push(c->pool, prio, job);
    return true;
}

static void assets_cache_set_canvas_budget(struct assets_cache *c, size_t bytes)
{
    c->lru.canvas.bytes.budget = cache_clamp_canvas_budget(bytes);
    c->canvas_frame.bytes = (typeof(c->canvas_frame.bytes)) {0};
    c->canvas_frame.blocked = false;
    cache_lru_trim(&c->lru.canvas, 0U, &c->tex_gen);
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

    size_t thumb_cap = c->lru.thumbs.cap;
    cache_lru_free(&c->lru.thumbs, &c->tex_gen);
    c->lru.thumbs.cap = thumb_cap;

    bool ok = c->read_only || cache_disk_clear_thumbs(strbuf_str(&c->cache_dir));
    atomic_fetch_add_explicit(&c->thumbs.gen, 1U, memory_order_relaxed);
    return ok;
}

static bool assets_cache_decode_thumb_sync(
        struct str cache_dir, const struct cache_src *src,
        bool read_only, struct image *out, bool *out_saved)
{
    assert(out);
    *out = cache_decode_thumb(cache_dir, src, read_only, out_saved);
    return !image_is_nil(*out);
}
