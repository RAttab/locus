/* light_cache.c
   Rémi Attab (remi.attab@gmail.com), 30 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// World-space tiled static lightmap cache: dyadic zoom-LOD hysteresis,
// 1-based LRU slot management, multi-LOD parent/child protection, regional &
// ray-corridor invalidation, and progressive GPU-EMA time-slicing.


// -----------------------------------------------------------------------------
// lru & slot acquisition
// -----------------------------------------------------------------------------

static void light_cache_lru_unlink(struct render_light_cache *c, uint32_t slot_1)
{
    struct light_cache_slot *s = &c->slots[slot_1 - 1U];
    if (s->lru.prev) c->slots[s->lru.prev - 1U].lru.next = s->lru.next;
    else if (c->lru.head == slot_1) c->lru.head = s->lru.next;

    if (s->lru.next) c->slots[s->lru.next - 1U].lru.prev = s->lru.prev;
    else if (c->lru.tail == slot_1) c->lru.tail = s->lru.prev;

    s->lru.prev = 0;
    s->lru.next = 0;
}

static void light_cache_lru_push_head(struct render_light_cache *c, uint32_t slot_1)
{
    struct light_cache_slot *s = &c->slots[slot_1 - 1U];
    s->lru.prev = 0;
    s->lru.next = c->lru.head;
    if (c->lru.head) c->slots[c->lru.head - 1U].lru.prev = slot_1;
    c->lru.head = slot_1;
    if (!c->lru.tail) c->lru.tail = slot_1;
}

static void light_cache_lru_touch(
        struct render_light_cache *c, struct light_cache_slot *s)
{
    uint32_t slot_1 = (uint32_t) (s - c->slots) + 1U;
    if (c->lru.head == slot_1) return;
    light_cache_lru_unlink(c, slot_1);
    light_cache_lru_push_head(c, slot_1);
}

static struct light_cache_slot *light_cache_acquire_slot(
        struct render_light_cache *c, int32_t k, int32_t tx, int32_t ty)
{
    struct light_cache_slot *existing = light_cache_lookup(c, k, tx, ty);
    if (existing) {
        light_cache_lru_touch(c, existing);
        return existing;
    }

    uint32_t pick_1 = 0;
    if (c->resident_count < c->pool.cap) {
        for (uint32_t i = 0; i < c->pool.cap; ++i) {
            if (!c->slots[i].occupied) {
                pick_1 = i + 1U;
                c->resident_count++;
                break;
            }
        }
    }
    else {
        uint64_t seq = c->state.frame_seq;
        uint64_t best_frame = UINT64_MAX;
        for (uint32_t cur = c->lru.tail; cur; cur = c->slots[cur - 1U].lru.prev) {
            const struct light_cache_slot *cs = &c->slots[cur - 1U];
            if (cs->frame.active == seq || cs->frame.fallback == seq) continue;
            uint64_t f = locus_max(cs->frame.active, cs->frame.fallback);
            if (!pick_1 || f < best_frame) {
                pick_1 = cur;
                best_frame = f;
            }
        }
        if (!pick_1) {
            for (uint32_t cur = c->lru.tail; cur; cur = c->slots[cur - 1U].lru.prev) {
                if (c->slots[cur - 1U].frame.active != seq) {
                    pick_1 = cur;
                    break;
                }
            }
        }
        if (!pick_1) return nullptr;

        struct light_cache_slot *evict = &c->slots[pick_1 - 1U];
        (void) htable_del(&c->index, light_cache_key(evict->k, evict->tx, evict->ty));
        light_cache_lru_unlink(c, pick_1);
    }

    struct light_cache_slot *s = &c->slots[pick_1 - 1U];
    s->k = k;
    s->tx = tx;
    s->ty = ty;
    s->layer = pick_1 - 1U;
    s->occupied = true;
    s->valid = false;
    s->dirty = true;
    s->frame = (typeof(s->frame)) { .active = c->state.frame_seq, .fallback = 0ULL };
    struct htable_ret pr = htable_put(&c->index, light_cache_key(k, tx, ty), pick_1);
    assert(pr.ok);
    light_cache_lru_push_head(c, pick_1);
    return s;
}


// -----------------------------------------------------------------------------
// lifecycle & domain setters
// -----------------------------------------------------------------------------

static struct render_light_opts light_cache_sanitize_quality(
        struct render_light_opts q)
{
    q.viewport = make_dim(
            (unit) render_light_tile_full_px, (unit) render_light_tile_full_px);
    q.world_area = make_render_proj(0.0, 0.0, 1.0, 1.0);
    q.noise_offset = (typeof(q.noise_offset)) { 0.0f, 0.0f };
    return light_sanitize_opts(q);
}

void render_light_cache_free(struct render_light_cache *c)
{
    if (!c) return;
    light_cache_gl_free(c);
    arr_free(&c->walls);
    arr_free(&c->statics);
    arr_free(&c->dyns);
    arr_free(&c->todo);
    htable_free(&c->index);
    mem_free(c->slots);
    mem_free(c);
}

struct render_light_cache *render_light_cache_alloc(
        struct render_light_cache_opts opts)
{
    struct render_light_cache *c = mem_alloc_t(c);
    c->base_ppc = locus_bound(f32_pos_or(opts.base_ppc, 64.0f), 4.0f, 512.0f);
    c->overscan = f32_pos_or(opts.overscan, 0.0f);
    c->quality = light_cache_sanitize_quality(opts.quality);
    c->env = light_sanitize_env((struct render_light_env) {0});
    c->budget.cpu = opts.cpu_budget;
    c->budget.gpu = opts.gpu_budget;
    c->budget.est_gpu_ns = engine_gl_info().is_software ? 4000000.0 : 400000.0;

    light_cache_gl_init(c, opts.max_layers);
    c->slots = mem_array_alloc_t(*c->slots, c->pool.cap);
    return c;
}

void render_light_cache_set_quality(
        struct render_light_cache *c, struct render_light_cache_opts opts)
{
    assert(c);
    float next_base = locus_bound(
            f32_pos_or(opts.base_ppc, c->base_ppc), 4.0f, 512.0f);
    float next_overscan = f32_pos_or(opts.overscan, 0.0f);
    struct render_light_opts q = light_cache_sanitize_quality(opts.quality);

    bool base_diff = fabsf(next_base - c->base_ppc) > 1e-6f;
    bool ov_diff = fabsf(next_overscan - c->overscan) > 1e-6f;
    bool scale_diff = fabsf(q.scale - c->quality.scale) > 1e-6f;
    bool h_diff = ov_diff
        || fabsf(q.alpha_cut - c->quality.alpha_cut) > 1e-6f
        || q.disable_obj_shadows != c->quality.disable_obj_shadows
        || q.crisp_obj_alpha != c->quality.crisp_obj_alpha;
    bool bake_diff = base_diff || h_diff
        || q.disable_contact_ao != c->quality.disable_contact_ao
        || q.hard_wall_shadows != c->quality.hard_wall_shadows
        || q.soft_obj_shadows != c->quality.soft_obj_shadows
        || q.denoise_shadows != c->quality.denoise_shadows
        || q.fast_ao != c->quality.fast_ao
        || q.max_march_steps != c->quality.max_march_steps
        || q.roof_sun_taps != c->quality.roof_sun_taps
        || q.max_transit_steps != c->quality.max_transit_steps;

    if (!bake_diff && !scale_diff) return;

    c->base_ppc = next_base;
    c->overscan = next_overscan;
    c->quality = q;
    if (base_diff) c->lod.has_k = false;
    if (scale_diff || h_diff || bake_diff) c->dyn.dirty_quality = true;
    if (h_diff || scale_diff) c->dyn.dirty_heights = true;
    if (h_diff || scale_diff || base_diff) c->batch.heights_valid = false;
    if (bake_diff) render_light_cache_invalidate_all(c, h_diff);
}

void render_light_cache_set_env(
        struct render_light_cache *c, struct render_light_env env)
{
    assert(c);
    struct render_light_env clean = light_sanitize_env(env);
    uint64_t roof_id = render_target_id(clean.roof_mask);
    uint64_t roof_rt_gen = render_target_gen(clean.roof_mask);
    if (light_env_eq(&clean, &c->env) &&
        roof_id == c->roof.id &&
        roof_rt_gen == c->roof.rt_gen)
    {
        return;
    }

    c->env = clean;
    c->roof.id = roof_id;
    c->roof.rt_gen = roof_rt_gen;
    c->baker.dirty.env = true;
    c->dyn.dirty_env = true;
    render_light_cache_invalidate_all(c, false);
}

void render_light_cache_set_budget(
        struct render_light_cache *c, sys_ts cpu_budget, sys_ts gpu_budget)
{
    assert(c);
    c->budget.cpu = cpu_budget;
    c->budget.gpu = gpu_budget;
}

void render_light_cache_walls_clear(struct render_light_cache *c)
{
    assert(c);
    arr_clear(&c->walls);
    c->baker.dirty.walls = true;
    c->batch.walls_dirty = true;
    c->dyn.dirty_walls = true;
}

void render_light_cache_wall(
        struct render_light_cache *c, struct render_light_wall wall)
{
    assert(c);
    struct render_light_wall clean = {0};
    if (!light_sanitize_wall(wall, &clean)) return;
    arr_push(&c->walls, clean);
    c->baker.dirty.walls = true;
    c->batch.walls_dirty = true;
    c->dyn.dirty_walls = true;
}

void render_light_cache_srcs_clear(struct render_light_cache *c)
{
    assert(c);
    arr_clear(&c->statics);
    c->baker.dirty.statics = true;
    c->batch.srcs_dirty = true;
}

void render_light_cache_add(
        struct render_light_cache *c, struct render_light_src src)
{
    assert(c);
    struct render_light_src clean = {0};
    if (!light_sanitize_src(src, &clean)) return;
    arr_push(&c->statics, clean);
    c->baker.dirty.statics = true;
    c->batch.srcs_dirty = true;
}

void render_light_cache_dyn_clear(struct render_light_cache *c)
{
    assert(c);
    arr_clear(&c->dyns);
    c->dyn.dirty_lights = true;
}

void render_light_cache_dyn_add(
        struct render_light_cache *c, struct render_light_src src)
{
    assert(c);
    struct render_light_src clean = {0};
    if (!light_sanitize_src(src, &clean)) return;
    arr_push(&c->dyns, clean);
    c->dyn.dirty_lights = true;
}


// -----------------------------------------------------------------------------
// invalidation
// -----------------------------------------------------------------------------

void render_light_cache_invalidate_all(
        struct render_light_cache *c, bool dirty_dyn_heights)
{
    assert(c);
    for (uint32_t i = 0; i < c->pool.cap; ++i) {
        if (c->slots[i].occupied) c->slots[i].dirty = true;
    }
    if (dirty_dyn_heights) {
        c->dyn.dirty_heights = true;
        c->batch.heights_valid = false;
    }
}

void render_light_cache_invalidate_box(
        struct render_light_cache *c, struct bbox world_box, bool dirty_dyn_heights)
{
    assert(c);
    if (!bbox_valid(world_box) || bbox_empty(world_box)) return;

    bool pad_overscan = dirty_dyn_heights
        && !c->quality.disable_obj_shadows
        && c->overscan > 0.0f;

    for (uint32_t i = 0; i < c->pool.cap; ++i) {
        struct light_cache_slot *s = &c->slots[i];
        if (!s->occupied || s->dirty) continue;
        struct bbox sbox = light_cache_tile_pad_box(c->base_ppc, s->k, s->tx, s->ty);
        if (pad_overscan) {
            double pad = (double) c->overscan + 1.0 / light_cache_ppc(c->base_ppc, s->k);
            sbox = bbox_pad(sbox, pad);
        }
        if (bbox_intersects(sbox, world_box)) s->dirty = true;
    }

    if (dirty_dyn_heights) {
        if (!c->dyn.height.has) {
            c->dyn.dirty_heights = true;
        }
        else {
            struct bbox dbox = {0};
            if (c->dyn.rl) {
                struct render_proj dpa = render_light_pad_area(c->dyn.rl);
                dbox = make_bbox(dpa.x, dpa.y, dpa.x + dpa.w, dpa.y + dpa.h);
            }
            else {
                dbox = bbox_pad(
                        make_bbox(
                                c->dyn.height.world.x, c->dyn.height.world.y,
                                c->dyn.height.world.x + c->dyn.height.world.w,
                                c->dyn.height.world.y + c->dyn.height.world.h),
                        (double) c->overscan);
            }
            if (bbox_intersects(dbox, world_box))
                c->dyn.dirty_heights = true;
        }

        if (c->batch.rl && c->batch.heights_valid) {
            struct render_proj bpa = render_light_pad_area(c->batch.rl);
            struct bbox bpad = make_bbox(
                    bpa.x, bpa.y, bpa.x + bpa.w, bpa.y + bpa.h);
            if (bbox_intersects(bpad, world_box))
                c->batch.heights_valid = false;
        }
    }
}

static inline void light_cache_proj_range(
        struct bbox b, struct pt axis, double *out_min, double *out_max)
{
    double x_lo = (axis.x >= 0.0) ? b.x0 : b.x1;
    double x_hi = (axis.x >= 0.0) ? b.x1 : b.x0;
    double y_lo = (axis.y >= 0.0) ? b.y0 : b.y1;
    double y_hi = (axis.y >= 0.0) ? b.y1 : b.y0;
    *out_min = x_lo * axis.x + y_lo * axis.y;
    *out_max = x_hi * axis.x + y_hi * axis.y;
}

void render_light_cache_invalidate_ray_corridor(
        struct render_light_cache *c,
        struct bbox origin_box,
        struct pt dir_unit,
        double pen_slope,
        struct bbox clip_bounds)
{
    assert(c);
    if (!bbox_valid(origin_box) || bbox_empty(origin_box) || !pt_finite(dir_unit))
        return;

    double len = pt_len(dir_unit);
    if (!f64_is_pos(len)) return;
    struct pt d = make_pt(dir_unit.x / len, dir_unit.y / len);
    struct pt n = make_pt(-d.y, d.x);
    double slope = f64_pos_or(pen_slope, 0.0);
    bool has_clip = bbox_valid(clip_bounds) && !bbox_empty(clip_bounds);

    double u0_min = 0.0, u0_max = 0.0;
    double v0_min = 0.0, v0_max = 0.0;
    light_cache_proj_range(origin_box, d, &u0_min, &u0_max);
    light_cache_proj_range(origin_box, n, &v0_min, &v0_max);

    if (has_clip) {
        double uc_min = 0.0, uc_max = 0.0;
        light_cache_proj_range(clip_bounds, d, &uc_min, &uc_max);
        if (uc_max < u0_min - 1e-4) return;
    }

    for (uint32_t i = 0; i < c->pool.cap; ++i) {
        struct light_cache_slot *s = &c->slots[i];
        if (!s->occupied || s->dirty) continue;
        struct bbox sbox = light_cache_tile_pad_box(c->base_ppc, s->k, s->tx, s->ty);
        if (has_clip && !bbox_intersects(sbox, clip_bounds)) continue;

        double ut_min = 0.0, ut_max = 0.0;
        double vt_min = 0.0, vt_max = 0.0;
        light_cache_proj_range(sbox, d, &ut_min, &ut_max);
        if (ut_max < u0_min - 1e-4) continue;

        light_cache_proj_range(sbox, n, &vt_min, &vt_max);
        double s_dist = fmax(0.0, ut_max - u0_min);
        double half_pad = s_dist * slope + 1e-2;
        if (vt_max < v0_min - half_pad || vt_min > v0_max + half_pad)
            continue;

        s->dirty = true;
    }
}


// -----------------------------------------------------------------------------
// progressive solve & fallback protection
// -----------------------------------------------------------------------------

static void light_cache_update_lod(
        struct render_light_cache *c, float target_ppc, struct render_proj world_area)
{
    double eff_ppc = f64_pos_or((double) target_ppc, (double) c->base_ppc);
    double f = log2(eff_ppc / (double) c->base_ppc);
    int32_t k = c->lod.k;
    if (!c->lod.has_k || f < (double) k - 0.65 || f > (double) k + 0.65)
        k = locus_bound((int32_t) llround(f), light_cache_min_lod, light_cache_max_lod);

    // Step LOD down if visible tiles exceed pool capacity so zooming out or
    // enlarging the viewport cannot thrash/saturate the tile pool.
    while (k > light_cache_min_lod) {
        struct light_cache_bounds tb = light_cache_tile_bounds(c->base_ppc, k, world_area);
        int64_t nx = (int64_t) tb.tx1 - (int64_t) tb.tx0 + 1LL;
        int64_t ny = (int64_t) tb.ty1 - (int64_t) tb.ty0 + 1LL;
        if (nx <= (int64_t) c->pool.cap && ny <= (int64_t) c->pool.cap &&
            nx * ny <= (int64_t) c->pool.cap)
        {
            break;
        }
        k--;
    }

    c->lod.k = k;
    c->lod.has_k = true;
}

static void light_cache_sample_gpu_ema(struct render_light_cache *c)
{
    bool any = false;
    for (size_t i = 0; i < array_len(c->budget.ring); ++i) {
        if (c->budget.ring[i].baked > 0U && c->budget.ring[i].seq > 0ULL) {
            any = true;
            break;
        }
    }
    if (!any) return;

    const struct engine_perf_frame *hist[16] = {0};
    size_t n = engine_perf_history(hist, array_len(hist), true);
    if (!n) return;

    uint64_t cur_seq = engine_perf_cur_seq();
    for (size_t i = 0; i < array_len(c->budget.ring); ++i) {
        auto slot = &c->budget.ring[i];
        if (!slot->baked || !slot->seq) continue;

        const struct engine_perf_frame *match = nullptr;
        for (size_t j = n; j > 0; --j) {
            if (hist[j - 1U]->seq == slot->seq) {
                match = hist[j - 1U];
                break;
            }
        }
        if (!match) {
            if (cur_seq > slot->seq + engine_perf_hist_cap) {
                slot->seq = 0ULL;
                slot->baked = 0U;
            }
            continue;
        }

        uint64_t gpu_ns =
            match->stage.gpu_ns[engine_perf_stage_light_heights] +
            match->stage.gpu_ns[engine_perf_stage_light_ao] +
            match->stage.gpu_ns[engine_perf_stage_light_accum] +
            match->stage.gpu_ns[engine_perf_stage_light_denoise];
        if (!gpu_ns) gpu_ns = match->total.gpu_ns;
        if (gpu_ns > 0ULL) {
            double per_tile = locus_bound(
                    (double) gpu_ns / (double) slot->baked,
                    50000.0, 100000000.0);
            c->budget.est_gpu_ns = 0.75 * c->budget.est_gpu_ns + 0.25 * per_tile;
        }
        slot->seq = 0ULL;
        slot->baked = 0U;
    }
}

static void light_cache_protect_fallbacks(
        struct render_light_cache *c, int32_t k, int32_t tx, int32_t ty)
{
    for (int32_t dk = 1; k - dk >= light_cache_min_lod; ++dk) {
        int32_t atx = light_cache_floor_div_pow2(tx, dk);
        int32_t aty = light_cache_floor_div_pow2(ty, dk);
        struct light_cache_slot *anc = light_cache_lookup(c, k - dk, atx, aty);
        if (anc && anc->valid) {
            anc->frame.fallback = c->state.frame_seq;
            light_cache_lru_touch(c, anc);
            return;
        }
    }

    if (k + 1 <= light_cache_max_lod) {
        for (int32_t cy = 0; cy < 2; ++cy) {
            for (int32_t cx = 0; cx < 2; ++cx) {
                struct light_cache_slot *ch = light_cache_lookup(
                        c, k + 1, tx * 2 + cx, ty * 2 + cy);
                if (ch && ch->valid) {
                    ch->frame.fallback = c->state.frame_seq;
                    light_cache_lru_touch(c, ch);
                }
            }
        }
    }
}

static int light_cache_cmp_todo(const void *a, const void *b)
{
    const struct light_cache_todo *ta = a;
    const struct light_cache_todo *tb = b;
    if (ta->dist2 < tb->dist2) return -1;
    if (ta->dist2 > tb->dist2) return 1;
    if (ta->ty != tb->ty) return (ta->ty < tb->ty) ? -1 : 1;
    if (ta->tx != tb->tx) return (ta->tx < tb->tx) ? -1 : 1;
    return 0;
}

static void light_cache_visit_tile(
        struct render_light_cache *c, int32_t k, double w, struct pt focus,
        int32_t tx, int32_t ty)
{
    struct light_cache_slot *s = light_cache_lookup(c, k, tx, ty);
    if (s) {
        s->frame.active = c->state.frame_seq;
        light_cache_lru_touch(c, s);
        if (s->valid && !s->dirty) return;
    }
    else {
        light_cache_protect_fallbacks(c, k, tx, ty);
    }

    struct pt ctr = make_pt(((double) tx + 0.5) * w, ((double) ty + 0.5) * w);
    arr_push(&c->todo, ((struct light_cache_todo) {
        .tx = tx,
        .ty = ty,
        .dist2 = pt_dist2(ctr, focus),
    }));
}

static void light_cache_collect_todo(
        struct render_light_cache *c, int32_t k, double w, struct pt focus,
        struct render_proj world_area)
{
    struct light_cache_bounds tb = light_cache_tile_bounds(c->base_ppc, k, world_area);
    int64_t nx = (int64_t) tb.tx1 - (int64_t) tb.tx0 + 1LL;
    int64_t ny = (int64_t) tb.ty1 - (int64_t) tb.ty0 + 1LL;
    bool oversub = (nx > (int64_t) c->pool.cap) || (ny > (int64_t) c->pool.cap)
        || (nx * ny > (int64_t) c->pool.cap);

    arr_clear(&c->todo);
    if (!oversub) {
        for (int32_t ty = tb.ty0; ty <= tb.ty1; ++ty) {
            for (int32_t tx = tb.tx0; tx <= tb.tx1; ++tx)
                light_cache_visit_tile(c, k, w, focus, tx, ty);
        }
    }
    else {
        int32_t cx = locus_bound(
                light_cache_clamp_tile_coord(focus.x / w), tb.tx0, tb.tx1);
        int32_t cy = locus_bound(
                light_cache_clamp_tile_coord(focus.y / w), tb.ty0, tb.ty1);
        int32_t r = 0;
        while (r < (int32_t) c->pool.cap) {
            int32_t wx0 = (int32_t) locus_max((int64_t) tb.tx0, (int64_t) cx - r);
            int32_t wx1 = (int32_t) locus_min((int64_t) tb.tx1, (int64_t) cx + r);
            int32_t wy0 = (int32_t) locus_max((int64_t) tb.ty0, (int64_t) cy - r);
            int32_t wy1 = (int32_t) locus_min((int64_t) tb.ty1, (int64_t) cy + r);
            int64_t wx = (int64_t) wx1 - (int64_t) wx0 + 1LL;
            int64_t wy = (int64_t) wy1 - (int64_t) wy0 + 1LL;
            if (wx * wy >= (int64_t) c->pool.cap) break;
            r++;
        }
        int32_t r_search = (int32_t) ceil((double) r * 1.5) + 1;
        int32_t sx0 = (int32_t) locus_max((int64_t) tb.tx0, (int64_t) cx - r_search);
        int32_t sx1 = (int32_t) locus_min((int64_t) tb.tx1, (int64_t) cx + r_search);
        int32_t sy0 = (int32_t) locus_max((int64_t) tb.ty0, (int64_t) cy - r_search);
        int32_t sy1 = (int32_t) locus_min((int64_t) tb.ty1, (int64_t) cy + r_search);

        arr(struct light_cache_todo) cands = {0};
        for (int32_t ty = sy0; ty <= sy1; ++ty) {
            for (int32_t tx = sx0; tx <= sx1; ++tx) {
                struct pt ctr = make_pt(((double) tx + 0.5) * w, ((double) ty + 0.5) * w);
                arr_push(&cands, ((struct light_cache_todo) {
                    .tx = tx,
                    .ty = ty,
                    .dist2 = pt_dist2(ctr, focus),
                }));
            }
        }
        if (cands.len > 1U)
            qsort(cands.v, cands.len, sizeof(cands.v[0]), light_cache_cmp_todo);
        size_t keep = locus_min(cands.len, (size_t) c->pool.cap);
        for (size_t i = 0; i < keep; ++i)
            light_cache_visit_tile(c, k, w, focus, cands.v[i].tx, cands.v[i].ty);
        arr_free(&cands);
    }

    if (c->todo.len > 1U)
        qsort(c->todo.v, c->todo.len, sizeof(c->todo.v[0]), light_cache_cmp_todo);
}

static bool light_cache_can_batch(
        const struct render_light_cache *c,
        bool sync_mode,
        struct light_cache_bounds *out_tb)
{
    if (!engine_has_gl()) return false;
    if (c->todo.len < 2U) return false;
    if (!sync_mode && c->todo.len < 4U) return false;
    if (c->todo.len > c->pool.cap) return false;

    if (!sync_mode) {
        if (c->budget.cpu > 0 && c->budget.cpu < 100000ULL) return false;
        if (c->budget.gpu > 0 && c->budget.est_gpu_ns > (double) c->budget.gpu)
            return false;
        bool est_allows = (c->budget.gpu > 0)
            && ((double) c->todo.len * c->budget.est_gpu_ns <= (double) c->budget.gpu);
        if (c->todo.len > 8U && !est_allows) return false;
    }

    int32_t tx0 = c->todo.v[0].tx;
    int32_t tx1 = tx0;
    int32_t ty0 = c->todo.v[0].ty;
    int32_t ty1 = ty0;
    for (size_t i = 1; i < c->todo.len; ++i) {
        tx0 = locus_min(tx0, c->todo.v[i].tx);
        tx1 = locus_max(tx1, c->todo.v[i].tx);
        ty0 = locus_min(ty0, c->todo.v[i].ty);
        ty1 = locus_max(ty1, c->todo.v[i].ty);
    }

    int64_t nx64 = (int64_t) tx1 - (int64_t) tx0 + 1LL;
    int64_t ny64 = (int64_t) ty1 - (int64_t) ty0 + 1LL;
    if (nx64 < 1LL || ny64 < 1LL || nx64 > 15LL || ny64 > 15LL) return false;

    int64_t vp_w = nx64 * (int64_t) render_light_tile_inner_px
        + 2LL * (int64_t) render_light_tile_gutter_px;
    int64_t vp_h = ny64 * (int64_t) render_light_tile_inner_px
        + 2LL * (int64_t) render_light_tile_gutter_px;
    if (vp_w > 4096LL || vp_h > 4096LL) return false;
    if (c->todo.len * 2U < (size_t) nx64 * (size_t) ny64) return false;

    // Ensure enough free or evictable pool layers exist for every queued tile.
    size_t need = 0;
    for (size_t i = 0; i < c->todo.len; ++i) {
        if (!light_cache_lookup(c, c->lod.k, c->todo.v[i].tx, c->todo.v[i].ty))
            need++;
    }
    size_t avail = (size_t) (c->pool.cap - c->resident_count);
    for (uint32_t i = 0; i < c->pool.cap && avail < need; ++i) {
        const struct light_cache_slot *s = &c->slots[i];
        if (s->occupied && s->frame.active != c->state.frame_seq) avail++;
    }
    if (need > avail) return false;

    *out_tb = (struct light_cache_bounds) {
        .tx0 = tx0, .ty0 = ty0, .tx1 = tx1, .ty1 = ty1,
    };
    return true;
}

static uint32_t light_cache_solve_batch(
        struct render_light_cache *c,
        int32_t k,
        struct light_cache_bounds tb,
        render_light_stamp_fn stamp_fn,
        void *stamp_ctx)
{
    light_cache_gl_sync_batch(c, k, tb, stamp_fn, stamp_ctx);
    render_light_solve(c->batch.rl);

    uint32_t baked = 0;
    for (size_t i = 0; i < c->todo.len; ++i) {
        const struct light_cache_todo *td = &c->todo.v[i];
        struct light_cache_slot *s = light_cache_acquire_slot(c, k, td->tx, td->ty);
        if (!s) break;

        light_cache_gl_copy_batch_tile(c, s->layer, td->tx - tb.tx0, tb.ty1 - td->ty);
        s->valid = true;
        s->dirty = false;
        s->frame.active = c->state.frame_seq;
        light_cache_lru_touch(c, s);
        c->state.baked_count++;
        baked++;
    }
    return baked;
}

static bool light_cache_has_evictable_capacity(
        const struct render_light_cache *c, const struct light_cache_todo *next)
{
    if (c->resident_count < c->pool.cap) return true;
    if (next && light_cache_lookup(c, c->lod.k, next->tx, next->ty)) return true;
    for (uint32_t i = 0; i < c->pool.cap; ++i) {
        if (c->slots[i].occupied && c->slots[i].frame.active != c->state.frame_seq)
            return true;
    }
    return false;
}

void render_light_cache_solve(
        struct render_light_cache *c,
        struct render_light_cache_view view,
        render_light_stamp_fn stamp_fn,
        void *stamp_ctx)
{
    assert(c);
    assert(view.viewport.w > 0 && view.viewport.h > 0);
    assert(f64_all_finite(view.world_area.x, view.world_area.y));
    assert(f64_is_pos(view.world_area.w) && f64_is_pos(view.world_area.h));

    c->state.frame_seq++;
    c->state.view = view;
    light_cache_sample_gpu_ema(c);
    light_cache_update_lod(c, view.target_ppc, view.world_area);

    int32_t k = c->lod.k;
    double w = light_cache_tile_span(c->base_ppc, k);
    double g = light_cache_gutter_span(c->base_ppc, k);
    struct pt focus = pt_finite(view.focus_world)
        ? view.focus_world
        : make_pt(
                view.world_area.x + 0.5 * view.world_area.w,
                view.world_area.y + 0.5 * view.world_area.h);

    light_cache_collect_todo(c, k, w, focus, view.world_area);

    sys_ts t0 = sys_now();
    bool sync_mode = (c->budget.cpu == 0 && c->budget.gpu == 0);
    bool saturated = false;
    uint32_t baked = 0;
    struct light_cache_bounds batch_tb = {0};

    if (light_cache_can_batch(c, sync_mode, &batch_tb)) {
        baked = light_cache_solve_batch(c, k, batch_tb, stamp_fn, stamp_ctx);
        if (baked < c->todo.len &&
            light_cache_has_evictable_capacity(c, &c->todo.v[baked]))
        {
            c->state.pending = c->todo.len - baked;
        }
        else {
            c->state.pending = 0U;
        }
        arr_clear(&c->todo);
    }
    else {
        for (size_t i = 0; i < c->todo.len; ++i) {
            if (!sync_mode && baked > 0U) {
                sys_ts elapsed = sys_now() - t0;
                if (c->budget.cpu > 0 && elapsed >= c->budget.cpu) break;
                if (c->budget.gpu > 0 &&
                    (double) baked * c->budget.est_gpu_ns >= (double) c->budget.gpu)
                    break;
            }

            const struct light_cache_todo *td = &c->todo.v[i];
            struct light_cache_slot *s = light_cache_acquire_slot(c, k, td->tx, td->ty);
            if (!s) {
                saturated = true;
                break;
            }

            struct render_proj pad_world = make_render_proj(
                    (double) td->tx * w - g, (double) td->ty * w - g,
                    w + 2.0 * g, w + 2.0 * g);
            light_cache_gl_sync_baker(c, pad_world, td->tx, td->ty);
            render_light_objs_clear(c->baker.rl);
            if (stamp_fn && !c->quality.disable_obj_shadows)
                stamp_fn(c->baker.rl, render_light_pad_area(c->baker.rl), stamp_ctx);
            render_light_solve(c->baker.rl);
            light_cache_gl_copy_layer(c, s->layer);

            s->valid = true;
            s->dirty = false;
            s->frame.active = c->state.frame_seq;
            light_cache_lru_touch(c, s);
            c->state.baked_count++;
            baked++;
        }
        if (!saturated && baked < c->todo.len &&
            light_cache_has_evictable_capacity(c, &c->todo.v[baked]))
        {
            c->state.pending = c->todo.len - baked;
        }
        else {
            c->state.pending = 0U;
        }
    }
    if (c->state.pending > 0U) engine_redraw();

    if (baked > 0U) {
        uint64_t seq = engine_perf_cur_seq();
        if (seq > 0ULL) {
            auto slot = &c->budget.ring[seq % array_len(c->budget.ring)];
            if (slot->seq == seq) slot->baked += baked;
            else *slot = (typeof(*slot)) { .seq = seq, .baked = baked };
        }
    }

    light_cache_gl_solve_dyn(c, view, stamp_fn, stamp_ctx);
}


// -----------------------------------------------------------------------------
// diagnostic getters
// -----------------------------------------------------------------------------

size_t render_light_cache_pending(const struct render_light_cache *c)
{
    assert(c);
    return c->state.pending;
}

uint64_t render_light_cache_baked_count(const struct render_light_cache *c)
{
    assert(c);
    return c->state.baked_count;
}

int32_t render_light_cache_lod(const struct render_light_cache *c)
{
    assert(c);
    return c->lod.has_k ? c->lod.k : 0;
}

uint32_t render_light_cache_resident_count(const struct render_light_cache *c)
{
    assert(c);
    return c->resident_count;
}
