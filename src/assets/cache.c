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

struct cache_job
{
    asset_id id;
    struct strbuf disk_path;
    uint64_t pck_off;
    uint64_t pck_size;
    bool from_pack;
    bool is_preview;
    uint32_t viewport_gen;
};

struct cache_result
{
    asset_id id;
    bool is_preview;
    uint32_t viewport_gen;
    struct image img;
};

struct cache_lru_node
{
    asset_id id;
    uint32_t tex;
    uint32_t w, h;
    struct cache_lru_node *prev;
    struct cache_lru_node *next;
};

struct cache_lru
{
    size_t cap;
    size_t len;
    struct cache_lru_node *head; // MRU
    struct cache_lru_node *tail; // LRU
    struct htable map;           // asset_id -> (uint64_t)(uintptr_t) node
};

struct assets_cache
{
    struct strbuf cache_dir; // Immutable after init; read-only on workers
    struct cache_lru thumbs;
    struct cache_lru previews;
    struct worker_pool *pool;

    uint32_t main_viewport_gen;         // Main-thread viewport generation
    locus_atomic uint64_t thumbs_state; // Packed (viewport_gen << 32) | thumbs_done
    uint32_t thumbs_total;              // Main-thread count for current viewport_gen
    locus_atomic uint32_t thumbs_gen;   // Bumped on disk thumb writes & cache clears

    // Main-thread-only tracking sets (no locking needed)
    struct hset *inflight_thumb;
    struct hset *inflight_preview;
    struct hset *failed_thumb;
    struct hset *failed_preview;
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

static struct image cache_decode_scaled(
        struct str disk_path, uint64_t pck_off, uint64_t pck_size,
        bool from_pack, uint32_t max_px)
{
    if (str_empty(disk_path)) return (struct image) {0};
    locus_cleanup(mfile_close) struct mfile mf = mfile_open(disk_path);
    if (mfile_is_nil(mf)) return (struct image) {0};

    const void *data = mf.ptr;
    size_t len = mf.len;
    if (from_pack) {
        if (pck_size > mf.len || pck_off > mf.len - pck_size ||
            pck_size > file_read_default_max)
            return (struct image) {0};
        data = mf.ptr + pck_off;
        len = (size_t) pck_size;
    }

    locus_cleanup(image_free) struct image src = image_decode(data, len);
    if (image_is_nil(src)) return (struct image) {0};

    return image_downscale(&src, max_px, max_px);
}

static struct image cache_decode_thumb(
        struct str cache_dir, asset_id id, struct str disk_path,
        uint64_t pck_off, uint64_t pck_size, bool from_pack, bool *saved_out)
{
    if (saved_out) *saved_out = false;
    locus_cleanup(strbuf_free) struct strbuf cpath = {0};
    if (cache_thumb_path(cache_dir, id, &cpath) && file_exists(strbuf_str(&cpath))) {
        struct image cached = image_load(strbuf_str(&cpath));
        if (!image_is_nil(cached)) return cached;
    }

    struct image thumb = cache_decode_scaled(
            disk_path, pck_off, pck_size, from_pack, assets_thumb_px);
    if (!image_is_nil(thumb) && !strbuf_empty(&cpath)) {
        bool saved = cache_save_thumb_webp(strbuf_str(&cpath), &thumb);
        if (saved_out) *saved_out = saved;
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

static void cache_lru_free(struct cache_lru *lru)
{
    struct cache_lru_node *it = lru->head;
    while (it) {
        struct cache_lru_node *next = it->next;
        render_tex_free(it->tex);
        mem_free(it);
        it = next;
    }
    htable_free(&lru->map);
    *lru = (struct cache_lru) {0};
}

static bool cache_lru_get(struct cache_lru *lru, asset_id id, struct assets_tex *out)
{
    if (id == asset_id_nil) return false;
    struct htable_ret r = htable_get(&lru->map, id);
    if (!r.ok) return false;

    struct cache_lru_node *n = (struct cache_lru_node *) (uintptr_t) r.value;
    cache_lru_touch(lru, n);

    *out = (struct assets_tex) {
        .tex = n->tex,
        .uv = uv_top_down(),
        .w = n->w,
        .h = n->h,
        .pending = false,
    };
    return true;
}

static void cache_lru_put(
        struct cache_lru *lru, asset_id id, uint32_t tex, uint32_t w, uint32_t h)
{
    if (!tex) return;
    assert(lru->cap > 0);

    struct htable_ret r = htable_get(&lru->map, id);
    if (r.ok) {
        struct cache_lru_node *n = (struct cache_lru_node *) (uintptr_t) r.value;
        render_tex_free(n->tex);
        n->tex = tex;
        n->w = w;
        n->h = h;
        cache_lru_touch(lru, n);
        return;
    }

    while (lru->len >= lru->cap && lru->tail) {
        struct cache_lru_node *victim = lru->tail;
        cache_lru_unlink(lru, victim);
        (void) htable_del(&lru->map, victim->id);
        render_tex_free(victim->tex);
        mem_free(victim);
        lru->len--;
    }

    struct cache_lru_node *n = mem_alloc_t(n);
    n->id = id;
    n->tex = tex;
    n->w = w;
    n->h = h;
    cache_lru_push_front(lru, n);
    (void) htable_put(&lru->map, id, (uint64_t) (uintptr_t) n);
    lru->len++;
}


// -----------------------------------------------------------------------------
// worker_pool callbacks & tracking helpers
// -----------------------------------------------------------------------------

static void cache_job_drop(void *raw, void *)
{
    struct cache_job *job = raw;
    if (!job) return;
    strbuf_free(&job->disk_path);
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
    return job->viewport_gen == vgen;
}

static inline uint64_t cache_thumbs_pack(uint32_t vgen, uint32_t done)
{
    return ((uint64_t) vgen << 32) | (uint64_t) done;
}

static void *cache_worker_run(void *raw, void *ctx)
{
    struct cache_job *job = raw;
    struct assets_cache *c = ctx;

    if (!job->is_preview
     && (uint32_t) (atomic_load_explicit(&c->thumbs_state, memory_order_acquire) >> 32)
        != job->viewport_gen) {
        cache_job_drop(job, nullptr);
        return nullptr;
    }

    struct str disk_path = strbuf_str(&job->disk_path);
    bool saved = false;
    struct image img = job->is_preview
        ? cache_decode_scaled(
                disk_path, job->pck_off, job->pck_size, job->from_pack,
                assets_preview_max_px)
        : cache_decode_thumb(
                strbuf_str(&c->cache_dir), job->id, disk_path,
                job->pck_off, job->pck_size, job->from_pack, &saved);
    if (saved) atomic_fetch_add_explicit(&c->thumbs_gen, 1U, memory_order_relaxed);

    if (!job->is_preview) {
        uint64_t cur = atomic_load_explicit(&c->thumbs_state, memory_order_acquire);
        while (true) {
            if ((uint32_t) (cur >> 32) != job->viewport_gen) {
                image_free(&img);
                cache_job_drop(job, nullptr);
                return nullptr;
            }
            uint64_t next = cache_thumbs_pack(
                    job->viewport_gen, u32_saturate_add((uint32_t) cur, 1U));
            if (atomic_compare_exchange_weak_explicit(
                        &c->thumbs_state, &cur, next,
                        memory_order_acq_rel, memory_order_acquire))
                break;
        }
    }

    struct cache_result *res = mem_alloc_t(res);
    *res = (struct cache_result) {
        .id = job->id,
        .is_preview = job->is_preview,
        .viewport_gen = job->viewport_gen,
        .img = img,
    };
    cache_job_drop(job, nullptr);
    return res;
}

static void cache_clear_inflight(struct assets_cache *c, asset_id id, bool is_preview)
{
    (void) hset_del(is_preview ? c->inflight_preview : c->inflight_thumb, id);
}

static void cache_set_viewport_gen(struct assets_cache *c, uint32_t vgen)
{
    if (vgen == c->main_viewport_gen) return;
    c->main_viewport_gen = vgen;
    atomic_store_explicit(&c->thumbs_state, cache_thumbs_pack(vgen, 0U), memory_order_release);
    c->thumbs_total = 0;
    hset_clear(c->inflight_thumb);
    worker_pool_filter(c->pool, worker_prio_normal, cache_job_keep_vgen, &vgen);
}

static void cache_clear_tracking(struct assets_cache *c)
{
    hset_free(c->inflight_thumb);
    c->inflight_thumb = nullptr;
    hset_free(c->inflight_preview);
    c->inflight_preview = nullptr;
    hset_free(c->failed_thumb);
    c->failed_thumb = nullptr;
    hset_free(c->failed_preview);
    c->failed_preview = nullptr;
    atomic_store_explicit(&c->thumbs_state,
            cache_thumbs_pack(c->main_viewport_gen, 0U), memory_order_release);
    c->thumbs_total = 0;
}


// -----------------------------------------------------------------------------
// public cache lifecycle & entrypoints
// -----------------------------------------------------------------------------

static void assets_cache_init(
        struct assets_cache *c, struct str cache_dir,
        size_t thumb_cap, size_t preview_cap)
{
    *c = (struct assets_cache) {0};
    if (!str_empty(cache_dir)) strbuf_set(&c->cache_dir, cache_dir);
    c->thumbs.cap = thumb_cap ? thumb_cap : assets_gpu_thumb_cap;
    c->previews.cap = preview_cap ? preview_cap : assets_gpu_preview_cap;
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
    cache_lru_free(&c->thumbs);
    cache_lru_free(&c->previews);
    strbuf_free(&c->cache_dir);
    *c = (struct assets_cache) {0};
}

static void assets_cache_reset_failed(struct assets_cache *c)
{
    hset_free(c->failed_thumb);
    c->failed_thumb = nullptr;
    hset_free(c->failed_preview);
    c->failed_preview = nullptr;
}

static void assets_cache_poll(struct assets_cache *c)
{
    void *batch[cache_poll_batch_max] = {0};
    size_t count = worker_pool_poll(c->pool, batch, cache_poll_batch_max);

    for (size_t i = 0; i < count; ++i) {
        struct cache_result *res = batch[i];
        if (!res->is_preview && res->viewport_gen != c->main_viewport_gen) {
            cache_result_drop(res, nullptr);
            continue;
        }

        cache_clear_inflight(c, res->id, res->is_preview);

        if (image_is_nil(res->img)) {
            assert(res->id != asset_id_nil);
            if (res->is_preview) c->failed_preview = hset_put(c->failed_preview, res->id);
            else c->failed_thumb = hset_put(c->failed_thumb, res->id);
            cache_result_drop(res, nullptr);
            continue;
        }

        uint32_t w = res->img.w;
        uint32_t h = res->img.h;
        uint32_t tex = render_tex_alloc(&res->img, (struct render_tex_alloc_opts) {0});
        struct cache_lru *lru = res->is_preview ? &c->previews : &c->thumbs;
        cache_lru_put(lru, res->id, tex, w, h);
        cache_result_drop(res, nullptr);
    }

    bool more = worker_pool_pending(c->pool) > 0;
    size_t inflight_n = c->inflight_thumb ? c->inflight_thumb->len : 0U;
    if (c->thumbs_total > 0 && inflight_n == 0U && !more) {
        atomic_store_explicit(&c->thumbs_state,
                cache_thumbs_pack(c->main_viewport_gen, 0U), memory_order_release);
        c->thumbs_total = 0;
    }
    if (more) engine_redraw();
}

static bool assets_cache_get_lru(
        struct assets_cache *c, asset_id id, bool is_preview,
        uint32_t viewport_gen, struct assets_tex *out)
{
    if (!is_preview) cache_set_viewport_gen(c, viewport_gen);

    struct cache_lru *lru = is_preview ? &c->previews : &c->thumbs;
    return cache_lru_get(lru, id, out);
}

static bool assets_cache_enqueue(
        struct assets_cache *c, asset_id id, struct str disk_path,
        uint64_t pck_off, uint64_t pck_size, bool from_pack,
        bool is_preview, uint32_t viewport_gen)
{
    if (id == asset_id_nil || str_empty(disk_path)) return false;
    if (hset_test(is_preview ? c->failed_preview : c->failed_thumb, id))
        return false;

    if (is_preview) {
        if (hset_test(c->inflight_preview, id)) return true;
        c->inflight_preview = hset_put(c->inflight_preview, id);
    }
    else {
        cache_set_viewport_gen(c, viewport_gen);
        if (hset_test(c->inflight_thumb, id)) return true;
        c->inflight_thumb = hset_put(c->inflight_thumb, id);
        c->thumbs_total++;
    }

    struct cache_job *job = mem_alloc_t(job);
    *job = (struct cache_job) {
        .id = id,
        .disk_path = strbuf_from(disk_path),
        .pck_off = pck_off,
        .pck_size = pck_size,
        .from_pack = from_pack,
        .is_preview = is_preview,
        .viewport_gen = viewport_gen,
    };
    worker_pool_push(c->pool, is_preview ? worker_prio_high : worker_prio_normal, job);
    return true;
}

static void assets_cache_progress(
        const struct assets_cache *c,
        uint32_t *done_out, uint32_t *total_out, uint32_t *gen_out)
{
    uint64_t st = atomic_load_explicit(&c->thumbs_state, memory_order_acquire);
    *done_out = ((uint32_t) (st >> 32) == c->main_viewport_gen) ? (uint32_t) st : 0U;
    *total_out = c->thumbs_total;
    *gen_out = atomic_load_explicit(&c->thumbs_gen, memory_order_relaxed);
}

static struct assets_cache_stats assets_cache_stats(const struct assets_cache *c)
{
    return cache_disk_stats(strbuf_str(&c->cache_dir));
}

static bool assets_cache_clear_thumbs(struct assets_cache *c)
{
    worker_pool_stop(c->pool);
    cache_clear_tracking(c);

    size_t thumb_cap = c->thumbs.cap;
    cache_lru_free(&c->thumbs);
    c->thumbs.cap = thumb_cap;

    bool ok = cache_disk_clear_thumbs(strbuf_str(&c->cache_dir));
    atomic_fetch_add_explicit(&c->thumbs_gen, 1U, memory_order_relaxed);
    return ok;
}

static bool assets_cache_decode_thumb_sync(
        struct str cache_dir, asset_id id, struct str disk_path,
        uint64_t pck_off, uint64_t pck_size, bool from_pack,
        struct image *out, bool *saved_out)
{
    assert(out);
    *out = cache_decode_thumb(
            cache_dir, id, disk_path, pck_off, pck_size, from_pack, saved_out);
    return !image_is_nil(*out);
}
