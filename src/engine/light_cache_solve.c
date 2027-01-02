/* light_cache_solve.c
   Rémi Attab (remi.attab@gmail.com), 31 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Progressive scheduling for render_light_cache: dyadic zoom-LOD hysteresis,
// GPU-EMA budget estimation, multi-LOD fallback protection, rectangular batch
// selection/baking, and tiered idle prefetch.


// -----------------------------------------------------------------------------
// lod hysteresis & gpu-ema budget tracking
// -----------------------------------------------------------------------------

constexpr sys_ts light_cache_zoom_settle_ns = 150ULL * sys_msec;
constexpr uint32_t light_cache_batch_idle_frames = 60U;

static int32_t light_cache_defer_zoom_lod(
        struct render_light_cache *c,
        double eff_ppc, int32_t k_want, bool defer_lod, sys_ts now)
{
    if (!defer_lod || !c->lod.has_k) {
        c->lod.zooming = false;
        return k_want;
    }

    float prev_ppc = c->lod.last_ppc;
    if (prev_ppc > 0.0f &&
        fabsf((float) eff_ppc - prev_ppc) > 1e-3f * fmaxf((float) eff_ppc, 1.0f))
    {
        c->lod.zoom_ts = now;
        c->lod.zooming = true;
    }
    if (!c->lod.zooming) return k_want;

    if (now >= c->lod.zoom_ts && (now - c->lod.zoom_ts) < light_cache_zoom_settle_ns) {
        if (k_want != c->lod.k)
            (void) engine_wake_pending(c->lod.zoom_ts, light_cache_zoom_settle_ns, now);
        return c->lod.k;
    }

    c->lod.zooming = false;
    return k_want;
}

static void light_cache_update_lod(
        struct render_light_cache *c,
        float target_ppc,
        struct render_proj world_area,
        bool defer_lod,
        sys_ts now)
{
    // +-0.65-octave hysteresis deadband (> 0.5) prevents rapid LOD ping-pong
    // when hovering near a half-octave zoom boundary.
    double eff_ppc = f64_pos_or((double) target_ppc, (double) c->base_ppc);
    double f = log2(eff_ppc / (double) c->base_ppc);
    int32_t k_want = c->lod.k;
    if (!c->lod.has_k || f < (double) k_want - 0.65 || f > (double) k_want + 0.65)
        k_want = locus_bound((int32_t) llround(f), light_cache_min_lod, light_cache_max_lod);

    int32_t k = light_cache_defer_zoom_lod(c, eff_ppc, k_want, defer_lod, now);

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
    c->lod.last_ppc = (float) eff_ppc;
    c->lod.has_k = true;
}

// Reconcile recently baked frames against completed asynchronous GL timer
// queries in engine_perf_history(), updating the per-tile GPU bake time EMA
// (75% history / 25% new sample, clamped to 50 us..100 ms).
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


// -----------------------------------------------------------------------------
// fallback protection & dirty todo collection
// -----------------------------------------------------------------------------

// Pin any coarser ancestor or finer children (up to depth 2, matching
// light_cache_emit_tile()'s k+1 / k+2 fallback) that will be displayed while
// missing tile `tc` bakes across budgeted frames. Without marking
// frame.fallback, light_cache_pick_victim() could evict those old-LOD tiles
// mid-zoom and punch ambient-colored holes into the viewport.
static void light_cache_protect_children(
        struct render_light_cache *c, struct light_tile_coord tc, int32_t depth)
{
    if (tc.k + 1 > light_cache_max_lod || depth <= 0) return;
    for (int32_t cy = 0; cy < 2; ++cy) {
        for (int32_t cx = 0; cx < 2; ++cx) {
            struct light_tile_coord child = { tc.k + 1, tc.tx * 2 + cx, tc.ty * 2 + cy };
            struct light_cache_slot *ch =
                light_cache_lookup(c, child.k, child.tx, child.ty);
            if (ch && ch->valid) {
                ch->frame.fallback = c->state.frame_seq;
                light_cache_lru_touch(c, ch);
            }
            else if (depth > 1) {
                light_cache_protect_children(c, child, depth - 1);
            }
        }
    }
}

static void light_cache_protect_fallbacks(
        struct render_light_cache *c, struct light_tile_coord tc)
{
    for (int32_t dk = 1; tc.k - dk >= light_cache_min_lod; ++dk) {
        int32_t atx = light_cache_floor_div_pow2(tc.tx, dk);
        int32_t aty = light_cache_floor_div_pow2(tc.ty, dk);
        struct light_cache_slot *anc = light_cache_lookup(c, tc.k - dk, atx, aty);
        if (anc && anc->valid) {
            anc->frame.fallback = c->state.frame_seq;
            light_cache_lru_touch(c, anc);
            return;
        }
    }

    light_cache_protect_children(c, tc, 2);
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
        struct render_light_cache *c, struct light_tile_coord tc,
        double w, struct pt focus)
{
    struct light_cache_slot *s = light_cache_lookup(c, tc.k, tc.tx, tc.ty);
    if (s) {
        s->frame.active = c->state.frame_seq;
        light_cache_lru_touch(c, s);
        if (s->valid && !s->dirty) return;
    }
    else {
        light_cache_protect_fallbacks(c, tc);
    }

    struct pt ctr = make_pt(((double) tc.tx + 0.5) * w, ((double) tc.ty + 0.5) * w);
    arr_push(&c->todo, ((struct light_cache_todo) {
        .tx = tc.tx,
        .ty = tc.ty,
        .dist2 = pt_dist2(ctr, focus),
    }));
}

static struct light_cache_bounds light_cache_clamp_window(
        struct light_cache_bounds tb, int32_t cx, int32_t cy, int32_t r)
{
    return (struct light_cache_bounds) {
        .tx0 = (int32_t) locus_max((int64_t) tb.tx0, (int64_t) cx - r),
        .tx1 = (int32_t) locus_min((int64_t) tb.tx1, (int64_t) cx + r),
        .ty0 = (int32_t) locus_max((int64_t) tb.ty0, (int64_t) cy - r),
        .ty1 = (int32_t) locus_min((int64_t) tb.ty1, (int64_t) cy + r),
    };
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
                light_cache_visit_tile(c, (struct light_tile_coord) { k, tx, ty }, w, focus);
        }
    }
    else {
        // Viewport covers more tiles than the pool can hold: find the smallest
        // square tile window around focus containing >= pool.cap tiles, then
        // widen by 1.5x so the candidate box covers the full circular
        // (Euclidean) disk of the closest pool.cap tiles without clipping
        // along the axes, before sorting by dist2 and keeping pool.cap tiles.
        int32_t cx = locus_bound(
                light_cache_clamp_tile_coord(focus.x / w), tb.tx0, tb.tx1);
        int32_t cy = locus_bound(
                light_cache_clamp_tile_coord(focus.y / w), tb.ty0, tb.ty1);
        int32_t r = 0;
        while (r < (int32_t) c->pool.cap) {
            struct light_cache_bounds win = light_cache_clamp_window(tb, cx, cy, r);
            int64_t wx = (int64_t) win.tx1 - (int64_t) win.tx0 + 1LL;
            int64_t wy = (int64_t) win.ty1 - (int64_t) win.ty0 + 1LL;
            if (wx * wy >= (int64_t) c->pool.cap) break;
            r++;
        }
        int32_t r_search = (int32_t) ceil((double) r * 1.5) + 1;
        struct light_cache_bounds sr = light_cache_clamp_window(tb, cx, cy, r_search);

        arr(struct light_cache_todo) cands = {0};
        for (int32_t ty = sr.ty0; ty <= sr.ty1; ++ty) {
            for (int32_t tx = sr.tx0; tx <= sr.tx1; ++tx) {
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
        for (size_t i = 0; i < keep; ++i) {
            struct light_tile_coord tc = { k, cands.v[i].tx, cands.v[i].ty };
            light_cache_visit_tile(c, tc, w, focus);
        }
        arr_free(&cands);
    }

    if (c->todo.len > 1U)
        qsort(c->todo.v, c->todo.len, sizeof(c->todo.v[0]), light_cache_cmp_todo);
}


// -----------------------------------------------------------------------------
// batch selection & baking
// -----------------------------------------------------------------------------

struct light_bake_ctx
{
    struct render_light_cache *c;
    int32_t k;
    struct { render_light_stamp_fn fn; void *ctx; } stamp;
    bool as_active;
};

static size_t light_cache_avail_slots(
        const struct render_light_cache *c, bool keep_fallbacks)
{
    size_t avail = (size_t) (c->pool.cap - c->resident_count);
    for (uint32_t i = 0; i < c->pool.cap; ++i) {
        const struct light_cache_slot *s = &c->slots[i];
        if (!s->occupied || s->frame.active == c->state.frame_seq) continue;
        if (keep_fallbacks && s->frame.fallback == c->state.frame_seq) continue;
        avail++;
    }
    return avail;
}

static bool light_cache_batch_bounds_ok(
        const struct render_light_cache *c,
        int32_t k,
        struct light_cache_bounds tb,
        size_t avail,
        size_t *out_covered)
{
    // Cap batch FBO to 4096px (<= 15x15 tiles) and require >= 50% dirty fill
    // density so sparse/L-shaped dirty sets don't waste GPU work baking mostly
    // clean interior tiles.
    int64_t nx64 = (int64_t) tb.tx1 - (int64_t) tb.tx0 + 1LL;
    int64_t ny64 = (int64_t) tb.ty1 - (int64_t) tb.ty0 + 1LL;
    if (nx64 < 1LL || ny64 < 1LL || nx64 > 15LL || ny64 > 15LL) return false;

    int64_t vp_w = nx64 * (int64_t) render_light_tile_inner_px
        + 2LL * (int64_t) render_light_tile_gutter_px;
    int64_t vp_h = ny64 * (int64_t) render_light_tile_inner_px
        + 2LL * (int64_t) render_light_tile_gutter_px;
    if (vp_w > 4096LL || vp_h > 4096LL) return false;

    size_t covered = 0;
    size_t need = 0;
    for (size_t i = 0; i < c->todo.len; ++i) {
        const struct light_cache_todo *td = &c->todo.v[i];
        if (td->tx < tb.tx0 || td->tx > tb.tx1 || td->ty < tb.ty0 || td->ty > tb.ty1)
            continue;
        covered++;
        if (!light_cache_lookup(c, k, td->tx, td->ty))
            need++;
    }
    if (covered < 2U || need > avail) return false;
    if (covered * 2U < (size_t) nx64 * (size_t) ny64) return false;
    if (out_covered) *out_covered = covered;
    return true;
}

static size_t light_cache_rem_gpu_tiles(
        const struct render_light_cache *c, bool sync_mode, uint32_t baked_so_far)
{
    if (sync_mode || !c->budget.gpu) return c->pool.cap;
    double used_ns = (double) baked_so_far * c->budget.est_gpu_ns;
    double rem_ns = (double) c->budget.gpu - used_ns;
    if (rem_ns < c->budget.est_gpu_ns) return 0U;
    double raw = floor(rem_ns / locus_max(c->budget.est_gpu_ns, 50000.0));
    return (size_t) locus_bound(raw, 1.0, (double) c->pool.cap);
}

static bool light_cache_select_batch(
        const struct render_light_cache *c,
        int32_t k,
        bool sync_mode,
        size_t max_tiles,
        bool keep_fallbacks,
        struct light_cache_bounds *out_tb)
{
    if (!engine_has_gl()) return false;
    if (c->todo.len < 2U || max_tiles < 2U) return false;
    if (!sync_mode && c->budget.cpu > 0 && c->budget.cpu < 100000ULL) return false;

    size_t avail = light_cache_avail_slots(c, keep_fallbacks);

    // Fast path: bake the entire dirty todo bounding box atomically when it fits.
    if (c->todo.len <= max_tiles) {
        struct light_cache_bounds full = {
            .tx0 = c->todo.v[0].tx, .tx1 = c->todo.v[0].tx,
            .ty0 = c->todo.v[0].ty, .ty1 = c->todo.v[0].ty,
        };
        for (size_t i = 1; i < c->todo.len; ++i) {
            full.tx0 = locus_min(full.tx0, c->todo.v[i].tx);
            full.tx1 = locus_max(full.tx1, c->todo.v[i].tx);
            full.ty0 = locus_min(full.ty0, c->todo.v[i].ty);
            full.ty1 = locus_max(full.ty1, c->todo.v[i].ty);
        }
        if (light_cache_batch_bounds_ok(c, k, full, avail, nullptr)) {
            *out_tb = full;
            return true;
        }
    }

    // Sub-batch path: greedily expand a focus-centered contiguous rectangle up to
    // max_tiles so slow GPUs, L-shaped pans, and zoom-out rings still amortize height stamping.
    struct light_cache_bounds cur = {
        .tx0 = c->todo.v[0].tx, .tx1 = c->todo.v[0].tx,
        .ty0 = c->todo.v[0].ty, .ty1 = c->todo.v[0].ty,
    };
    bool have_best = false;
    struct light_cache_bounds best = cur;
    size_t best_cov = 0;

    for (size_t i = 1; i < c->todo.len; ++i) {
        struct light_cache_bounds next = {
            .tx0 = locus_min(cur.tx0, c->todo.v[i].tx),
            .tx1 = locus_max(cur.tx1, c->todo.v[i].tx),
            .ty0 = locus_min(cur.ty0, c->todo.v[i].ty),
            .ty1 = locus_max(cur.ty1, c->todo.v[i].ty),
        };
        int64_t nx64 = (int64_t) next.tx1 - (int64_t) next.tx0 + 1LL;
        int64_t ny64 = (int64_t) next.ty1 - (int64_t) next.ty0 + 1LL;
        if (nx64 > 15LL || ny64 > 15LL || (size_t) (nx64 * ny64) > max_tiles)
            continue;
        size_t cov = 0;
        if (!light_cache_batch_bounds_ok(c, k, next, avail, &cov)) continue;
        cur = next;
        if (cov > best_cov) {
            best = cur;
            best_cov = cov;
            have_best = true;
        }
    }

    if (!have_best) return false;
    *out_tb = best;
    return true;
}

static uint32_t light_cache_solve_batch(
        const struct light_bake_ctx *bk,
        struct light_cache_bounds tb,
        bool *out_saturated)
{
    struct render_light_cache *c = bk->c;
    light_cache_gl_sync_batch(c, bk->k, tb, bk->stamp.fn, bk->stamp.ctx);
    render_light_solve(c->batch.rl);
    c->batch.idle_frames = 0U;

    uint32_t baked = 0;
    for (size_t i = 0; i < c->todo.len; ++i) {
        const struct light_cache_todo *td = &c->todo.v[i];
        if (td->tx < tb.tx0 || td->tx > tb.tx1 || td->ty < tb.ty0 || td->ty > tb.ty1)
            continue;
        struct light_tile_coord tc = { bk->k, td->tx, td->ty };
        struct light_cache_slot *s = light_cache_acquire_slot(c, tc, bk->as_active);
        if (!s) {
            if (out_saturated) *out_saturated = true;
            break;
        }

        light_cache_gl_copy_batch_tile(c, s->layer, td->tx - tb.tx0, tb.ty1 - td->ty);
        s->valid = true;
        s->dirty = false;
        if (bk->as_active) s->frame.active = c->state.frame_seq;
        else               s->frame.fallback = c->state.frame_seq;
        light_cache_lru_touch(c, s);
        c->state.baked_count++;
        baked++;
    }
    return baked;
}

static void light_cache_compact_todo(
        struct render_light_cache *c, struct light_cache_bounds tb)
{
    size_t dst = 0;
    for (size_t i = 0; i < c->todo.len; ++i) {
        const struct light_cache_todo *td = &c->todo.v[i];
        if (td->tx >= tb.tx0 && td->tx <= tb.tx1 && td->ty >= tb.ty0 && td->ty <= tb.ty1)
            continue;
        c->todo.v[dst++] = *td;
    }
    arr_trunc(&c->todo, dst);
}

static bool light_cache_bake_one(
        const struct light_bake_ctx *bk, const struct light_cache_todo *td)
{
    struct render_light_cache *c = bk->c;
    struct light_tile_coord tc = { bk->k, td->tx, td->ty };
    struct light_cache_slot *s = light_cache_acquire_slot(c, tc, bk->as_active);
    if (!s) return false;

    double w = light_cache_tile_span(c->base_ppc, bk->k);
    double g = light_cache_gutter_span(c->base_ppc, bk->k);
    struct render_proj pad_world = make_render_proj(
            (double) td->tx * w - g, (double) td->ty * w - g,
            w + 2.0 * g, w + 2.0 * g);
    light_cache_gl_sync_baker(c, pad_world, td->tx, td->ty);
    render_light_objs_clear(c->baker.rl);
    if (bk->stamp.fn && !c->quality.disable_obj_shadows)
        bk->stamp.fn(c->baker.rl, render_light_pad_area(c->baker.rl), bk->stamp.ctx);
    render_light_solve(c->baker.rl);
    light_cache_gl_copy_layer(c, s->layer);

    s->valid = true;
    s->dirty = false;
    if (bk->as_active) s->frame.active = c->state.frame_seq;
    else               s->frame.fallback = c->state.frame_seq;
    light_cache_lru_touch(c, s);
    c->state.baked_count++;
    return true;
}


// -----------------------------------------------------------------------------
// tiered idle prefetch & solve entry point
// -----------------------------------------------------------------------------

static bool light_cache_collect_prefetch_tier(
        struct render_light_cache *c,
        int32_t k,
        struct light_cache_bounds tb,
        bool skip_inner,
        struct light_cache_bounds inner_tb,
        struct pt focus,
        size_t max_tier_tiles)
{
    int64_t nx = (int64_t) tb.tx1 - (int64_t) tb.tx0 + 1LL;
    int64_t ny = (int64_t) tb.ty1 - (int64_t) tb.ty0 + 1LL;
    if (nx <= 0LL || ny <= 0LL || nx > (int64_t) max_tier_tiles || ny > (int64_t) max_tier_tiles)
        return false;
    if (!skip_inner && nx * ny > (int64_t) max_tier_tiles) return false;

    double w = light_cache_tile_span(c->base_ppc, k);
    arr_clear(&c->todo);
    for (int32_t ty = tb.ty0; ty <= tb.ty1; ++ty) {
        for (int32_t tx = tb.tx0; tx <= tb.tx1; ++tx) {
            if (skip_inner &&
                tx >= inner_tb.tx0 && tx <= inner_tb.tx1 &&
                ty >= inner_tb.ty0 && ty <= inner_tb.ty1)
            {
                continue;
            }
            struct light_cache_slot *s = light_cache_lookup(c, k, tx, ty);
            if (s && s->valid && !s->dirty) {
                s->frame.fallback = c->state.frame_seq;
                light_cache_lru_touch(c, s);
                continue;
            }
            struct pt ctr = make_pt(((double) tx + 0.5) * w, ((double) ty + 0.5) * w);
            arr_push(&c->todo, ((struct light_cache_todo) {
                .tx = tx,
                .ty = ty,
                .dist2 = pt_dist2(ctr, focus),
            }));
        }
    }
    if (!c->todo.len) return false;
    if (c->todo.len > 1U)
        qsort(c->todo.v, c->todo.len, sizeof(c->todo.v[0]), light_cache_cmp_todo);
    return true;
}

static struct render_proj light_cache_clamp_proj(
        struct render_proj area, struct bbox clip)
{
    if (!bbox_valid(clip) || bbox_empty(clip)) return area;
    double x0 = fmax(area.x, clip.x0);
    double y0 = fmax(area.y, clip.y0);
    double x1 = fmin(area.x + area.w, clip.x1);
    double y1 = fmin(area.y + area.h, clip.y1);
    if (x1 <= x0 || y1 <= y0) return render_proj_nil();
    return make_render_proj(x0, y0, x1 - x0, y1 - y0);
}

static bool light_cache_pick_prefetch_tier(
        struct render_light_cache *c,
        struct render_light_cache_view view,
        struct pt focus,
        int32_t *out_k)
{
    int32_t k = c->lod.k;
    bool has_clip = bbox_valid(view.prefetch.bounds) && !bbox_empty(view.prefetch.bounds);

    // Tier A: coarse overview at k - 2 covering the map (or 3x viewport) so rapid
    // zoom-out and fast cross-map pans always have lit Tier-2 fallback tiles.
    if (k - 2 >= light_cache_min_lod) {
        int32_t ko = k - 2;
        struct render_proj ov_area = has_clip
            ? make_render_proj(
                    view.prefetch.bounds.x0, view.prefetch.bounds.y0,
                    view.prefetch.bounds.x1 - view.prefetch.bounds.x0,
                    view.prefetch.bounds.y1 - view.prefetch.bounds.y0)
            : make_render_proj(
                    view.world_area.x - view.world_area.w,
                    view.world_area.y - view.world_area.h,
                    view.world_area.w * 3.0, view.world_area.h * 3.0);
        struct light_cache_bounds ov_tb = light_cache_tile_bounds(c->base_ppc, ko, ov_area);
        size_t ov_cap = locus_max((size_t) c->pool.cap / 6U, 4U);
        if (light_cache_collect_prefetch_tier(c, ko, ov_tb, false, ov_tb, focus, ov_cap)) {
            *out_k = ko;
            return true;
        }
    }

    // Tier B: coarse parent ring at k - 1 padded by 1 coarse tile around viewport.
    if (k - 1 >= light_cache_min_lod) {
        int32_t kp = k - 1;
        double wp = light_cache_tile_span(c->base_ppc, kp);
        struct render_proj p_area = light_cache_clamp_proj(make_render_proj(
                view.world_area.x - wp, view.world_area.y - wp,
                view.world_area.w + 2.0 * wp, view.world_area.h + 2.0 * wp),
                view.prefetch.bounds);
        if (!render_proj_is_nil(p_area)) {
            struct light_cache_bounds p_tb = light_cache_tile_bounds(c->base_ppc, kp, p_area);
            size_t p_cap = locus_max((size_t) c->pool.cap / 4U, 8U);
            if (light_cache_collect_prefetch_tier(c, kp, p_tb, false, p_tb, focus, p_cap)) {
                *out_k = kp;
                return true;
            }
        }
    }

    // Tier C: 1-tile border ring at current LOD k so panning hits already-warm edges.
    double wk = light_cache_tile_span(c->base_ppc, k);
    struct light_cache_bounds vis_tb = light_cache_tile_bounds(c->base_ppc, k, view.world_area);
    struct render_proj b_area = light_cache_clamp_proj(make_render_proj(
            (double) (vis_tb.tx0 - 1) * wk, (double) (vis_tb.ty0 - 1) * wk,
            (double) (vis_tb.tx1 - vis_tb.tx0 + 3) * wk,
            (double) (vis_tb.ty1 - vis_tb.ty0 + 3) * wk),
            view.prefetch.bounds);
    if (render_proj_is_nil(b_area)) return false;
    struct light_cache_bounds b_tb = light_cache_tile_bounds(c->base_ppc, k, b_area);
    if (!light_cache_collect_prefetch_tier(c, k, b_tb, true, vis_tb, focus, c->pool.cap))
        return false;
    *out_k = k;
    return true;
}

static uint32_t light_cache_prefetch_idle(
        struct render_light_cache *c,
        struct render_light_cache_view view,
        struct pt focus,
        render_light_stamp_fn stamp_fn,
        void *stamp_ctx,
        bool *out_more)
{
    // Leave pool headroom so idle prefetch never evicts active visible tiles or
    // existing coarse fallback ancestors.
    size_t avail = light_cache_avail_slots(c, true);
    if (avail == 0U) return 0U;

    int32_t pf_k = c->lod.k;
    if (!light_cache_pick_prefetch_tier(c, view, focus, &pf_k)) return 0U;

    // Recompute headroom AFTER Tiers A/B/C mark resident fallback tiles so
    // idle prefetch never evicts a valid tier tile and thrashes endlessly.
    avail = light_cache_avail_slots(c, true);
    if (avail == 0U) {
        arr_clear(&c->todo);
        return 0U;
    }

    // Bake at most 1 small background chunk (<= 4 tiles, <= avail) per idle frame.
    size_t pf_max = locus_min((size_t) 4U, avail);
    if (c->budget.gpu > 0) {
        double third_gpu = (double) c->budget.gpu * 0.35;
        size_t gpu_cap = (size_t) locus_bound(
                floor(third_gpu / locus_max(c->budget.est_gpu_ns, 50000.0)),
                1.0, (double) pf_max);
        pf_max = locus_min(pf_max, gpu_cap);
    }

    struct light_bake_ctx bk = {
        .c = c, .k = pf_k, .stamp = { stamp_fn, stamp_ctx }, .as_active = false,
    };
    uint32_t baked = 0;
    bool sat = false;
    struct light_cache_bounds pf_tb = {0};
    if (pf_max >= 2U && light_cache_select_batch(c, pf_k, false, pf_max, true, &pf_tb)) {
        baked = light_cache_solve_batch(&bk, pf_tb, &sat);
    }
    else if (avail > 0U && light_cache_bake_one(&bk, &c->todo.v[0])) {
        baked = 1U;
    }

    if (out_more && !sat && baked > 0U) {
        bool rem_in_tier = (c->todo.len > baked);
        bool more_tiers = (pf_k < c->lod.k);
        *out_more = (rem_in_tier || more_tiers) && (light_cache_avail_slots(c, true) > 0U);
    }
    arr_clear(&c->todo);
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

static uint32_t light_cache_solve_active_todo(
        const struct light_bake_ctx *bk, bool sync_mode, sys_ts t0, bool *out_saturated)
{
    struct render_light_cache *c = bk->c;
    uint32_t baked = 0;
    bool saturated = false;

    while (c->todo.len > 0U && !saturated) {
        if (!sync_mode && baked > 0U) {
            sys_ts elapsed = sys_now() - t0;
            if (c->budget.cpu > 0 && elapsed >= c->budget.cpu) break;
            if (c->budget.gpu > 0 &&
                (double) baked * c->budget.est_gpu_ns >= (double) c->budget.gpu)
            {
                break;
            }
        }

        size_t rem_tiles = light_cache_rem_gpu_tiles(c, sync_mode, baked);
        struct light_cache_bounds batch_tb = {0};
        if (rem_tiles >= 2U &&
            light_cache_select_batch(c, bk->k, sync_mode, rem_tiles, false, &batch_tb))
        {
            baked += light_cache_solve_batch(bk, batch_tb, &saturated);
            light_cache_compact_todo(c, batch_tb);
            continue;
        }

        if (!light_cache_bake_one(bk, &c->todo.v[0])) {
            saturated = true;
            break;
        }
        baked++;
        // Remove baked head tile preserving focus-distance order.
        if (c->todo.len > 1U) {
            memmove(&c->todo.v[0], &c->todo.v[1],
                    (c->todo.len - 1U) * sizeof(c->todo.v[0]));
        }
        arr_trunc(&c->todo, c->todo.len - 1U);
    }

    *out_saturated = saturated;
    return baked;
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
    sys_ts t0 = sys_now();
    bool sync_mode = (c->budget.cpu == 0 && c->budget.gpu == 0);
    light_cache_sample_gpu_ema(c);
    light_cache_update_lod(c, view.target_ppc, view.world_area, view.defer_lod && !sync_mode, t0);

    int32_t k = c->lod.k;
    double w = light_cache_tile_span(c->base_ppc, k);
    struct pt focus = pt_finite(view.focus_world)
        ? view.focus_world
        : make_pt(
                view.world_area.x + 0.5 * view.world_area.w,
                view.world_area.y + 0.5 * view.world_area.h);

    light_cache_collect_todo(c, k, w, focus, view.world_area);

    struct light_bake_ctx bk = {
        .c = c, .k = k, .stamp = { stamp_fn, stamp_ctx }, .as_active = true,
    };
    bool saturated = false;
    uint32_t baked = light_cache_solve_active_todo(&bk, sync_mode, t0, &saturated);

    if (!saturated && c->todo.len > 0U &&
        light_cache_has_evictable_capacity(c, &c->todo.v[0]))
    {
        c->state.pending = c->todo.len;
    }
    else {
        c->state.pending = 0U;
    }
    arr_clear(&c->todo);

    bool prefetch_more = false;
    if (view.prefetch.idle && !sync_mode && !c->lod.zooming &&
        c->dyns.len == 0U && baked == 0U && c->state.pending == 0U)
    {
        baked += light_cache_prefetch_idle(
                c, view, focus, stamp_fn, stamp_ctx, &prefetch_more);
    }

    if (c->state.pending > 0U || prefetch_more) engine_redraw();

    if (baked == 0U && c->batch.rl) {
        if (++c->batch.idle_frames >= light_cache_batch_idle_frames) {
            render_light_free(c->batch.rl);
            c->batch = (typeof(c->batch)) {0};
        }
    }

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
