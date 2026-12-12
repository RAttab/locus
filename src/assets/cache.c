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

struct cache_req
{
    asset_id id;
    struct strbuf disk_path;
    uint64_t pck_off;
    uint64_t pck_size;
    bool from_pack;
    bool is_preview;
    uint32_t viewport_gen;
};

struct cache_ready
{
    asset_id id;
    bool is_preview;
    uint32_t viewport_gen;
    struct image img;
};

struct cache_req_q
{
    arr(struct cache_req) items;
    size_t head;
};

struct cache_ready_q
{
    arr(struct cache_ready) items;
    size_t head;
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
    struct strbuf cache_dir;
    struct cache_lru thumbs;
    struct cache_lru previews;

    pthread_t workers[cache_workers_count];
    size_t workers_started;
    pthread_mutex_t mu;
    pthread_cond_t cv;
    bool sync_init;
    bool stop;

    uint32_t main_viewport_gen; // Main-thread shadow of viewport_gen
    uint32_t viewport_gen;      // Guarded by mu
    locus_atomic uint32_t thumbs_done;
    locus_atomic uint32_t thumbs_total;

    struct cache_req_q preview_q;
    struct cache_req_q thumb_q;
    struct cache_ready_q ready_q;

    struct htable inflight_thumb; // asset_id -> (uint64_t) viewport_gen + 1
    struct hset *inflight_preview;
};


// -----------------------------------------------------------------------------
// disk cache & CPU decode
// -----------------------------------------------------------------------------

static bool cache_thumb_path(struct str cache_dir, asset_id id, struct strbuf *out)
{
    strbuf_clear(out);
    if (str_empty(cache_dir) || id == asset_id_nil) return false;

    path_join(out, cache_dir, str_lit("thumbs"));
    strbuf_fmt(out, "/%02x/%016llx.webp",
            (unsigned) ((id >> 56) & 0xFFU), (unsigned long long) id);
    return true;
}

static bool cache_read_source(
        struct str disk_path, uint64_t pck_off, uint64_t pck_size, bool from_pack,
        struct strbuf *out)
{
    strbuf_clear(out);
    if (str_empty(disk_path)) return false;
    if (!from_pack) return file_read_all(disk_path, file_read_default_max, out);

    struct file_info finfo = {0};
    int fd = file_open_read(disk_path, &finfo);
    if (fd < 0) return false;

    bool ok = false;
    if (pck_size <= finfo.size && pck_off <= finfo.size - pck_size) {
        struct assets_pck_entry pe = { .off = pck_off, .size = pck_size };
        ok = assets_pck_extract_fd(fd, &pe, file_read_default_max, out);
    }
    file_close(fd);
    return ok;
}

static void cache_save_thumb_webp(struct str cache_path, const struct image *thumb)
{
    if (str_empty(cache_path) || !thumb || image_is_nil(*thumb)) return;

    struct image_buf webp = image_encode(thumb, (struct image_opts) {
        .format = image_format_webp,
        .quality = cache_webp_quality,
    });
    if (webp.data && webp.len && dir_create_all(path_parent(cache_path)))
        (void) file_write_atomic(cache_path, webp.data, webp.len, false);
    image_buf_free(&webp);
}

static struct image cache_decode_scaled(
        struct str disk_path, uint64_t pck_off, uint64_t pck_size,
        bool from_pack, uint32_t max_px)
{
    locus_cleanup(strbuf_free) struct strbuf raw = {0};
    if (!cache_read_source(disk_path, pck_off, pck_size, from_pack, &raw))
        return (struct image) {0};

    locus_cleanup(image_free) struct image src = image_decode(raw.str, raw.len);
    if (image_is_nil(src)) return (struct image) {0};

    return image_downscale(&src, max_px, max_px);
}

static struct image cache_decode_thumb(
        struct str cache_dir, asset_id id, struct str disk_path,
        uint64_t pck_off, uint64_t pck_size, bool from_pack)
{
    locus_cleanup(strbuf_free) struct strbuf cpath = {0};
    if (cache_thumb_path(cache_dir, id, &cpath) && file_exists(strbuf_str(&cpath))) {
        struct image cached = image_load(strbuf_str(&cpath));
        if (!image_is_nil(cached)) return cached;
    }

    struct image thumb = cache_decode_scaled(
            disk_path, pck_off, pck_size, from_pack, assets_thumb_px);
    if (!image_is_nil(thumb) && !strbuf_empty(&cpath))
        cache_save_thumb_webp(strbuf_str(&cpath), &thumb);
    return thumb;
}

static struct image cache_decode_preview(
        struct str disk_path, uint64_t pck_off, uint64_t pck_size, bool from_pack)
{
    return cache_decode_scaled(
            disk_path, pck_off, pck_size, from_pack, assets_preview_max_px);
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
    if (!lru->cap) { render_tex_free(tex); return; }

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
// priority queues & worker threads
// -----------------------------------------------------------------------------

static void cache_req_free(struct cache_req *r)
{
    strbuf_free(&r->disk_path);
    *r = (struct cache_req) {0};
}

static bool cache_req_q_empty(const struct cache_req_q *q)
{
    return q->head >= q->items.len;
}

static void cache_req_q_push(struct cache_req_q *q, struct cache_req req)
{
    arr_push(&q->items, req);
}

static void cache_q_compact(void *v, size_t *len, size_t *head, size_t elem_sz)
{
    if (*head == *len) { *len = 0; *head = 0; return; }
    if (*head >= 32U && *head * 2U >= *len) {
        size_t rem = *len - *head;
        memmove(v, (char *) v + (*head * elem_sz), rem * elem_sz);
        *len = rem;
        *head = 0;
    }
}

static bool cache_req_q_pop(struct cache_req_q *q, struct cache_req *out)
{
    if (cache_req_q_empty(q)) return false;
    *out = q->items.v[q->head++];
    cache_q_compact(q->items.v, &q->items.len, &q->head, sizeof(*q->items.v));
    return true;
}

static void cache_req_q_free(struct cache_req_q *q)
{
    for (size_t i = q->head; i < q->items.len; ++i)
        cache_req_free(&q->items.v[i]);
    arr_free(&q->items);
    q->head = 0;
}

static void cache_clear_inflight_thumb(
        struct assets_cache *c, asset_id id, uint32_t vgen)
{
    struct htable_ret r = htable_get(&c->inflight_thumb, id);
    if (r.ok && r.value == (uint64_t) vgen + 1U)
        (void) htable_del(&c->inflight_thumb, id);
}

static void cache_clear_inflight(
        struct assets_cache *c, asset_id id, bool is_preview, uint32_t vgen)
{
    if (is_preview) (void) hset_del(c->inflight_preview, id);
    else cache_clear_inflight_thumb(c, id, vgen);
}

static void cache_req_q_purge_stale(
        struct assets_cache *c, uint32_t vgen)
{
    size_t write = 0;
    for (size_t i = c->thumb_q.head; i < c->thumb_q.items.len; ++i) {
        struct cache_req *r = &c->thumb_q.items.v[i];
        if (r->viewport_gen != vgen) {
            cache_clear_inflight_thumb(c, r->id, r->viewport_gen);
            cache_req_free(r);
            continue;
        }
        if (write != i) c->thumb_q.items.v[write] = *r;
        write++;
    }
    c->thumb_q.items.len = write;
    c->thumb_q.head = 0;
}

static bool cache_ready_q_empty(const struct cache_ready_q *q)
{
    return q->head >= q->items.len;
}

static bool cache_ready_q_pop(struct cache_ready_q *q, struct cache_ready *out)
{
    if (cache_ready_q_empty(q)) return false;
    *out = q->items.v[q->head++];
    cache_q_compact(q->items.v, &q->items.len, &q->head, sizeof(*q->items.v));
    return true;
}

static void cache_ready_q_free(struct cache_ready_q *q)
{
    for (size_t i = q->head; i < q->items.len; ++i)
        image_free(&q->items.v[i].img);
    arr_free(&q->items);
    q->head = 0;
}

static void cache_set_viewport_gen_locked(struct assets_cache *c, uint32_t vgen)
{
    if (vgen == c->viewport_gen) return;
    c->viewport_gen = vgen;
    atomic_store_explicit(&c->thumbs_done, 0U, memory_order_relaxed);
    atomic_store_explicit(&c->thumbs_total, 0U, memory_order_relaxed);
    cache_req_q_purge_stale(c, vgen);
}

static bool cache_worker_next_job(struct assets_cache *c, struct cache_req *job)
{
    for (;;) {
        while (!c->stop && cache_req_q_empty(&c->preview_q) && cache_req_q_empty(&c->thumb_q))
            pthread_cond_wait(&c->cv, &c->mu);
        if (c->stop) return false;

        if (cache_req_q_pop(&c->preview_q, job)) return true;
        if (!cache_req_q_pop(&c->thumb_q, job)) continue;

        if (job->viewport_gen != c->viewport_gen) {
            cache_clear_inflight_thumb(c, job->id, job->viewport_gen);
            cache_req_free(job);
            continue;
        }
        return true;
    }
}

static void cache_worker_finish(
        struct assets_cache *c, const struct cache_req *job, struct image img)
{
    pthread_mutex_lock(&c->mu);
    if (c->stop) {
        pthread_mutex_unlock(&c->mu);
        image_free(&img);
        return;
    }

    if (!job->is_preview && job->viewport_gen != c->viewport_gen) {
        cache_clear_inflight_thumb(c, job->id, job->viewport_gen);
        pthread_mutex_unlock(&c->mu);
        image_free(&img);
        return;
    }

    if (!job->is_preview)
        atomic_fetch_add_explicit(&c->thumbs_done, 1U, memory_order_relaxed);

    if (image_is_nil(img)) {
        cache_clear_inflight(c, job->id, job->is_preview, job->viewport_gen);
        pthread_mutex_unlock(&c->mu);
        engine_redraw();
        return;
    }

    arr_push(&c->ready_q.items, (struct cache_ready) {
        .id = job->id,
        .is_preview = job->is_preview,
        .viewport_gen = job->viewport_gen,
        .img = img,
    });
    pthread_mutex_unlock(&c->mu);
    engine_redraw();
}

static void *cache_worker_main(void *arg)
{
    struct assets_cache *c = arg;
    struct str cache_dir = strbuf_str(&c->cache_dir);

    for (;;) {
        pthread_mutex_lock(&c->mu);
        struct cache_req job = {0};
        bool has_job = cache_worker_next_job(c, &job);
        pthread_mutex_unlock(&c->mu);
        if (!has_job) break;

        struct str disk_path = strbuf_str(&job.disk_path);
        struct image img = job.is_preview
            ? cache_decode_preview(disk_path, job.pck_off, job.pck_size, job.from_pack)
            : cache_decode_thumb(
                    cache_dir, job.id, disk_path, job.pck_off, job.pck_size, job.from_pack);
        cache_worker_finish(c, &job, img);
        cache_req_free(&job);
    }
    return nullptr;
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

    int err = pthread_mutex_init(&c->mu, nullptr);
    if (err) fail_posix(err, "unable to init assets cache mutex");
    err = pthread_cond_init(&c->cv, nullptr);
    if (err) fail_posix(err, "unable to init assets cache condvar");
    c->sync_init = true;
}

static void cache_ensure_workers_locked(struct assets_cache *c)
{
    if (c->workers_started) return;
    for (size_t i = 0; i < cache_workers_count; ++i) {
        int err = pthread_create(&c->workers[i], nullptr, &cache_worker_main, c);
        if (err) fail_posix(err, "unable to spawn assets decode worker");
        c->workers_started++;
    }
}

static void assets_cache_free(struct assets_cache *c)
{
    if (!c) return;

    if (c->workers_started) {
        pthread_mutex_lock(&c->mu);
        c->stop = true;
        pthread_cond_broadcast(&c->cv);
        pthread_mutex_unlock(&c->mu);

        for (size_t i = 0; i < c->workers_started; ++i) {
            int err = pthread_join(c->workers[i], nullptr);
            if (err) err_posix(err, "unable to join assets decode worker");
        }
    }

    cache_req_q_free(&c->preview_q);
    cache_req_q_free(&c->thumb_q);
    cache_ready_q_free(&c->ready_q);
    htable_free(&c->inflight_thumb);
    hset_free(c->inflight_preview);
    cache_lru_free(&c->thumbs);
    cache_lru_free(&c->previews);

    if (c->sync_init) {
        pthread_cond_destroy(&c->cv);
        pthread_mutex_destroy(&c->mu);
    }
    strbuf_free(&c->cache_dir);
    *c = (struct assets_cache) {0};
}

static void assets_cache_poll(struct assets_cache *c)
{
    struct cache_ready batch[cache_poll_batch_max] = {0};
    size_t count = 0;
    bool more = false;

    pthread_mutex_lock(&c->mu);
    while (count < cache_poll_batch_max) {
        struct cache_ready item = {0};
        if (!cache_ready_q_pop(&c->ready_q, &item)) break;

        if (!item.is_preview && item.viewport_gen != c->viewport_gen) {
            cache_clear_inflight_thumb(c, item.id, item.viewport_gen);
            image_free(&item.img);
            continue;
        }

        cache_clear_inflight(c, item.id, item.is_preview, item.viewport_gen);

        batch[count++] = item;
    }

    more = !cache_ready_q_empty(&c->ready_q);
    uint32_t done = atomic_load_explicit(&c->thumbs_done, memory_order_relaxed);
    uint32_t total = atomic_load_explicit(&c->thumbs_total, memory_order_relaxed);
    if (total > 0 && done >= total && !more) {
        atomic_store_explicit(&c->thumbs_done, 0U, memory_order_relaxed);
        atomic_store_explicit(&c->thumbs_total, 0U, memory_order_relaxed);
    }
    pthread_mutex_unlock(&c->mu);

    for (size_t i = 0; i < count; ++i) {
        uint32_t w = batch[i].img.w;
        uint32_t h = batch[i].img.h;
        uint32_t tex = render_tex_alloc(&batch[i].img, (struct render_tex_alloc_opts) {0});
        image_free(&batch[i].img);

        struct cache_lru *lru = batch[i].is_preview ? &c->previews : &c->thumbs;
        cache_lru_put(lru, batch[i].id, tex, w, h);
    }

    if (more) engine_redraw();
}

static bool assets_cache_get_lru(
        struct assets_cache *c, asset_id id, bool is_preview,
        uint32_t viewport_gen, struct assets_tex *out)
{
    if (!is_preview && viewport_gen != c->main_viewport_gen) {
        c->main_viewport_gen = viewport_gen;
        pthread_mutex_lock(&c->mu);
        cache_set_viewport_gen_locked(c, viewport_gen);
        pthread_mutex_unlock(&c->mu);
    }

    struct cache_lru *lru = is_preview ? &c->previews : &c->thumbs;
    return cache_lru_get(lru, id, out);
}

static void assets_cache_enqueue(
        struct assets_cache *c, asset_id id, struct str disk_path,
        uint64_t pck_off, uint64_t pck_size, bool from_pack,
        bool is_preview, uint32_t viewport_gen)
{
    if (id == asset_id_nil || str_empty(disk_path)) return;

    pthread_mutex_lock(&c->mu);
    if (is_preview) {
        if (hset_test(c->inflight_preview, id)) {
            pthread_mutex_unlock(&c->mu);
            return;
        }
        c->inflight_preview = hset_put(c->inflight_preview, id);
    }
    else {
        cache_set_viewport_gen_locked(c, viewport_gen);
        struct htable_ret r = htable_get(&c->inflight_thumb, id);
        if (r.ok && r.value == (uint64_t) viewport_gen + 1U) {
            pthread_mutex_unlock(&c->mu);
            return;
        }
        if (r.ok) (void) htable_xchg(&c->inflight_thumb, id, (uint64_t) viewport_gen + 1U);
        else (void) htable_put(&c->inflight_thumb, id, (uint64_t) viewport_gen + 1U);
        atomic_fetch_add_explicit(&c->thumbs_total, 1U, memory_order_relaxed);
    }

    struct cache_req req = {
        .id = id,
        .disk_path = strbuf_from(disk_path),
        .pck_off = pck_off,
        .pck_size = pck_size,
        .from_pack = from_pack,
        .is_preview = is_preview,
        .viewport_gen = viewport_gen,
    };
    cache_ensure_workers_locked(c);
    cache_req_q_push(is_preview ? &c->preview_q : &c->thumb_q, req);
    pthread_cond_signal(&c->cv);
    pthread_mutex_unlock(&c->mu);
}

static void assets_cache_progress(
        const struct assets_cache *c, uint32_t *done_out, uint32_t *total_out)
{
    *done_out = atomic_load_explicit(&c->thumbs_done, memory_order_relaxed);
    *total_out = atomic_load_explicit(&c->thumbs_total, memory_order_relaxed);
}

static bool assets_cache_decode_thumb_sync(
        struct str cache_dir, asset_id id, struct str disk_path,
        uint64_t pck_off, uint64_t pck_size, bool from_pack, struct image *out)
{
    assert(out);
    *out = cache_decode_thumb(cache_dir, id, disk_path, pck_off, pck_size, from_pack);
    return !image_is_nil(*out);
}
