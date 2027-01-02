/* cache_lru.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// byte-budgeted GPU LRU cache (main thread only)
// -----------------------------------------------------------------------------

struct cache_lru_node
{
    asset_id id;
    uint32_t tex;
    uint32_t w, h;
    size_t bytes;
    struct { uint64_t last, ws; } frame;
    bool full_res;
    struct cache_lru_node *prev;
    struct cache_lru_node *next;
};

struct cache_lru
{
    size_t len;
    struct { size_t used, budget; } bytes;
    struct cache_lru_node *head; // MRU
    struct cache_lru_node *tail; // LRU
    struct htable map;           // asset_id -> (uint64_t)(uintptr_t) node
};

static size_t cache_tex_bytes(uint32_t w, uint32_t h)
{
    // RGBA8 base level + full mip pyramid (~4/3x), always >= 1 byte.
    uint64_t bytes = ((uint64_t) w * h * 4ULL * 4ULL) / 3ULL;
    return (size_t) locus_max(bytes, (uint64_t) 1ULL);
}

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

static void cache_lru_evict_node(
        struct cache_lru *lru, struct cache_lru_node *n, uint64_t *tex_gen)
{
    assert(n);
    cache_lru_unlink(lru, n);
    (void) htable_del(&lru->map, n->id);
    render_tex_free(n->tex);
    assert(lru->bytes.used >= n->bytes);
    lru->bytes.used -= n->bytes;
    lru->len--;
    mem_free(n);
    if (tex_gen) (*tex_gen)++;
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

static bool cache_lru_peek(
        const struct cache_lru *lru, asset_id id,
        bool require_full_res, struct assets_tex *out)
{
    if (id == asset_id_nil) return false;
    struct htable_ret r = htable_get(&lru->map, id);
    if (!r.ok) return false;

    const struct cache_lru_node *n = (const struct cache_lru_node *) (uintptr_t) r.value;
    if (require_full_res && !n->full_res) return false;
    *out = (struct assets_tex) {
        .tex = n->tex,
        .uv = uv_top_down(),
        .w = n->w,
        .h = n->h,
        .pending = false,
    };
    return true;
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
    if (frame_gen) {
        n->frame.last = frame_gen;
        if (opt_frame_bytes && n->frame.ws != frame_gen) {
            n->frame.ws = frame_gen;
            *opt_frame_bytes += n->bytes;
        }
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

static void cache_lru_evict_id(
        struct cache_lru *lru, asset_id id, uint64_t *tex_gen)
{
    if (id == asset_id_nil) return;
    struct htable_ret r = htable_get(&lru->map, id);
    if (!r.ok) return;
    cache_lru_evict_node(lru, (struct cache_lru_node *) (uintptr_t) r.value, tex_gen);
}

static void cache_lru_evict_if(
        struct cache_lru *lru,
        bool (*pred)(const struct cache_lru_node *, void *),
        void *ctx, uint64_t *tex_gen)
{
    struct cache_lru_node *it = lru->head;
    while (it) {
        struct cache_lru_node *next = it->next;
        if (pred(it, ctx)) cache_lru_evict_node(lru, it, tex_gen);
        it = next;
    }
}

static void cache_lru_trim_protected(
        struct cache_lru *lru, uint64_t min_keep_frame, uint64_t *tex_gen)
{
    if (!lru->bytes.budget) return;
    while (lru->tail && lru->bytes.used > lru->bytes.budget &&
           lru->tail->frame.last < min_keep_frame)
    {
        cache_lru_evict_node(lru, lru->tail, tex_gen);
    }
}

struct cache_lru_entry
{
    asset_id id;
    uint32_t tex;
    uint32_t w, h;
    bool full_res;
};

static void cache_lru_put(
        struct cache_lru *lru, struct cache_lru_entry e,
        uint64_t frame_gen, uint64_t min_keep_frame, uint64_t *out_tex_gen)
{
    if (!e.tex) return;

    size_t bytes = cache_tex_bytes(e.w, e.h);
    struct htable_ret r = htable_get(&lru->map, e.id);
    if (r.ok) {
        struct cache_lru_node *n = (struct cache_lru_node *) (uintptr_t) r.value;
        render_tex_free(n->tex);
        assert(lru->bytes.used >= n->bytes);
        lru->bytes.used -= n->bytes;
        n->tex = e.tex;
        n->w = e.w;
        n->h = e.h;
        n->bytes = bytes;
        n->full_res = e.full_res;
        n->frame.last = frame_gen;
        lru->bytes.used += bytes;
        cache_lru_touch(lru, n);
        cache_lru_trim_protected(lru, min_keep_frame, out_tex_gen);
        return;
    }

    struct cache_lru_node *n = mem_alloc_t(n);
    n->id = e.id;
    n->tex = e.tex;
    n->w = e.w;
    n->h = e.h;
    n->bytes = bytes;
    n->full_res = e.full_res;
    n->frame.last = frame_gen;
    cache_lru_push_front(lru, n);
    (void) htable_put(&lru->map, e.id, (uint64_t) (uintptr_t) n);
    lru->bytes.used += bytes;
    lru->len++;
    cache_lru_trim_protected(lru, min_keep_frame, out_tex_gen);
}
