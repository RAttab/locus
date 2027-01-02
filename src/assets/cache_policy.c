/* cache_policy.c
   Rémi Attab (remi.attab@gmail.com), 30 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// policy resolution & selective eviction
// -----------------------------------------------------------------------------

static size_t cache_resolve_canvas_bytes(size_t explicit_bytes, bool *out_auto)
{
    constexpr size_t min_bytes = (size_t) assets_gpu_canvas_min_mb * 1024ULL * 1024ULL;
    constexpr size_t max_bytes = (size_t) assets_gpu_canvas_max_mb * 1024ULL * 1024ULL;
    if (explicit_bytes > 0) {
        if (out_auto) *out_auto = false;
        return locus_min(explicit_bytes, max_bytes);
    }
    if (out_auto) *out_auto = true;
    uint32_t auto_mb = engine_has_gl()
        ? engine_gpu_profile().auto_cache_mb
        : assets_gpu_canvas_def_mb;
    size_t auto_bytes = (size_t) auto_mb * 1024ULL * 1024ULL;
    return locus_bound(auto_bytes, min_bytes, max_bytes);
}

static size_t cache_resolve_thumb_bytes(const struct assets_cache *c)
{
    if (c->policy.override.thumb > 0) return c->policy.override.thumb;
    return locus_bound(
            c->lru.canvas.bytes.budget / 16ULL,
            assets_gpu_thumb_min_bytes,
            assets_gpu_thumb_max_bytes);
}

static uint32_t cache_resolve_canvas_max_px(uint32_t max_px)
{
    uint32_t px = max_px;
    if (px == 0) {
        enum engine_gpu_tier tier = engine_gpu_profile().tier;
        switch (tier)
        {
        case engine_gpu_tier_medium: { px = assets_canvas_max_px_medium; break; }
        case engine_gpu_tier_low:    { px = assets_canvas_max_px_low; break; }
        case engine_gpu_tier_high:
        case engine_gpu_tier_nil:
        default:                     { px = assets_canvas_max_px_high; break; }
        }
    }
    if (engine_has_gl()) {
        uint32_t hw_max = engine_gpu_profile().max_tex_px;
        if (hw_max > 0) px = locus_min(px, hw_max);
    }
    return locus_max(px, 1U);
}

static bool cache_pred_not_full_res(const struct cache_lru_node *n, void *)
{
    return !n->full_res;
}

static bool cache_pred_exceeds_px(const struct cache_lru_node *n, void *ctx)
{
    uint32_t max_px = *(const uint32_t *) ctx;
    return n->w > max_px || n->h > max_px;
}


// -----------------------------------------------------------------------------
// live GPU policy, stats, & export scope
// -----------------------------------------------------------------------------

static void assets_cache_set_gpu_policy(
        struct assets_cache *c, uint32_t budget_mb, uint32_t canvas_max_px)
{
    size_t explicit_bytes = 0;
    if (budget_mb > 0) {
        uint32_t clamped = locus_bound(
                budget_mb, assets_gpu_canvas_min_mb, assets_gpu_canvas_max_mb);
        explicit_bytes = (size_t) clamped * 1024ULL * 1024ULL;
    }
    c->lru.canvas.bytes.budget = cache_resolve_canvas_bytes(
            explicit_bytes, &c->policy.auto_budget);
    c->lru.thumbs.bytes.budget = cache_resolve_thumb_bytes(c);

    uint32_t prev_max_px = c->policy.canvas_max_px;
    uint32_t next_max_px = cache_resolve_canvas_max_px(canvas_max_px);
    c->policy.canvas_max_px = next_max_px;

    if (next_max_px > prev_max_px) {
        cache_lru_evict_if(
                &c->lru.canvas, cache_pred_not_full_res, nullptr,
                &c->tex_gen[cache_tier_canvas]);
    }
    else if (next_max_px < prev_max_px) {
        cache_lru_evict_if(
                &c->lru.canvas, cache_pred_exceeds_px, &next_max_px,
                &c->tex_gen[cache_tier_canvas]);
    }

    cache_lru_trim_protected(&c->lru.canvas, UINT64_MAX, &c->tex_gen[cache_tier_canvas]);
    cache_lru_trim_protected(&c->lru.thumbs, UINT64_MAX, &c->tex_gen[cache_tier_thumb]);
    c->working_set.over_budget = (c->lru.canvas.bytes.budget > 0 &&
            c->working_set.last > c->lru.canvas.bytes.budget);
}

static void assets_cache_set_canvas_budget(struct assets_cache *c, size_t bytes)
{
    c->lru.canvas.bytes.budget = cache_resolve_canvas_bytes(
            bytes, &c->policy.auto_budget);
    c->lru.thumbs.bytes.budget = cache_resolve_thumb_bytes(c);
    cache_lru_trim_protected(&c->lru.canvas, UINT64_MAX, &c->tex_gen[cache_tier_canvas]);
    cache_lru_trim_protected(&c->lru.thumbs, UINT64_MAX, &c->tex_gen[cache_tier_thumb]);
    c->working_set.over_budget = (c->lru.canvas.bytes.budget > 0 &&
            c->working_set.last > c->lru.canvas.bytes.budget);
}

static struct assets_gpu_stats assets_cache_gpu_stats(const struct assets_cache *c)
{
    return (struct assets_gpu_stats) {
        .canvas = {
            .used = c->lru.canvas.bytes.used,
            .budget = c->lru.canvas.bytes.budget,
            .working_set = c->working_set.last,
            .count = (uint32_t) c->lru.canvas.len,
        },
        .thumbs = {
            .used = c->lru.thumbs.bytes.used,
            .budget = c->lru.thumbs.bytes.budget,
            .count = (uint32_t) c->lru.thumbs.len,
        },
        .previews = {
            .used = c->lru.previews.bytes.used,
            .budget = c->lru.previews.bytes.budget,
            .count = (uint32_t) c->lru.previews.len,
        },
        .canvas_max_px = c->policy.canvas_max_px,
        .auto_budget = c->policy.auto_budget,
        .over_budget = c->working_set.over_budget,
    };
}

static void assets_cache_export_begin(struct assets_cache *c)
{
    c->export.depth++;
    c->export.lru.bytes.budget = locus_max(
            c->lru.canvas.bytes.budget, 512ULL << 20);
    c->export.frame_gen++;
    cache_lru_trim_protected(&c->export.lru, c->export.frame_gen, nullptr);
}

static void assets_cache_export_end(struct assets_cache *c)
{
    if (!c || !c->export.depth) return;
    c->export.depth--;
    if (c->export.depth == 0U)
        cache_lru_free(&c->export.lru, nullptr);
}

static bool assets_cache_in_export(const struct assets_cache *c)
{
    return c->export.depth > 0U;
}

static bool assets_cache_export_get(
        struct assets_cache *c, asset_id id, struct assets_tex *out)
{
    if (cache_lru_peek(&c->lru.canvas, id, true, out))
        return true;
    return cache_lru_get(&c->export.lru, id, c->export.frame_gen, nullptr, out);
}

static struct assets_tex assets_cache_export_decode(
        struct assets_cache *c, const struct cache_src *src)
{
    uint32_t max_px = engine_has_gl()
        ? engine_gpu_profile().max_tex_px
        : image_dim_max;
    if (!max_px) max_px = image_dim_max;

    bool full_res = false;
    locus_cleanup(image_free) struct image img =
        cache_decode_scaled(src, max_px, max_px, &full_res);
    if (image_is_nil(img)) return (struct assets_tex) {0};

    struct render_tex_alloc_opts uopts = cache_upload_opts(cache_tier_canvas, src->kind);
    uopts.vram_cat = engine_vram_offscreen_fbos;
    uint32_t tex = render_tex_alloc(&img, uopts);
    if (!tex) return (struct assets_tex) {0};

    uint32_t w = img.w;
    uint32_t h = img.h;
    struct cache_lru_entry ent = {
        .id = src->id, .tex = tex, .w = w, .h = h, .full_res = full_res,
    };
    cache_lru_put(
            &c->export.lru, ent,
            c->export.frame_gen, c->export.frame_gen, nullptr);
    return (struct assets_tex) {
        .tex = tex,
        .uv = uv_top_down(),
        .w = w,
        .h = h,
        .pending = false,
    };
}
