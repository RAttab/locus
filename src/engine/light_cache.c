/* light_cache.c
   Rémi Attab (remi.attab@gmail.com), 30 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// World-space tiled static lightmap cache: core state & tile coordinate math,
// 1-based LRU slot management, lifecycle, domain setters, and regional /
// ray-corridor invalidation.


// -----------------------------------------------------------------------------
// cache state & types
// -----------------------------------------------------------------------------

constexpr int32_t light_cache_min_lod = -3;
constexpr int32_t light_cache_max_lod = 3;
// Signed 30-bit range matching the packed (tx, ty) fields in light_cache_key().
constexpr int32_t light_cache_min_coord = -(1 << 29);
constexpr int32_t light_cache_max_coord = (1 << 29) - 1;

struct light_cache_slot
{
    int32_t k;
    int32_t tx, ty;
    uint32_t layer;
    struct { uint32_t prev, next; } lru;
    struct { uint64_t active, fallback; } frame;
    bool occupied;
    bool valid;
    bool dirty;
};

struct light_cache_todo
{
    int32_t tx, ty;
    double dist2;
};

struct light_cache_bounds
{
    int32_t tx0, ty0, tx1, ty1;
};

struct light_tile_coord
{
    int32_t k, tx, ty;
};

struct render_light_cache
{
    float base_ppc;
    float overscan;
    struct render_light_opts quality;
    struct render_light_env env;
    struct { uint64_t id, rt_gen; } roof;

    arr(struct render_light_wall) walls;
    arr(struct render_light_src) statics;
    arr(struct render_light_src) dyns;

    struct
    {
        struct render_light *rl;
        struct { bool walls, env, statics; } dirty;
    } baker;

    struct
    {
        struct render_light *rl;
        int8_t lod;
        int32_t tx0, ty0, nx, ny;
        uint32_t idle_frames;
        bool heights_valid;
        bool walls_dirty;
        bool srcs_dirty;
    } batch;

    struct
    {
        GLuint tex_arr;
        GLuint zero_tex;
        uint32_t cap;
        size_t vram_bytes;
    } pool;

    struct light_cache_slot *slots;
    uint32_t resident_count;
    struct htable index;
    struct { uint32_t head, tail; } lru;

    arr(struct light_cache_todo) todo;

    struct
    {
        sys_ts cpu, gpu;
        double est_gpu_ns;
        struct { uint64_t seq; uint32_t baked; } ring[4];
    } budget;

    struct
    {
        struct render_light *rl;
        struct { struct render_proj world; struct dim vp; bool has; } height;
        uint32_t idle_frames;
        bool dirty_heights;
        bool dirty_walls;
        bool dirty_env;
        bool dirty_quality;
        bool dirty_lights;
    } dyn;

    struct
    {
        int32_t k;
        float last_ppc;
        sys_ts zoom_ts;
        bool has_k;
        bool zooming;
    } lod;

    struct
    {
        struct render_light_cache_view view;
        uint64_t frame_seq;
        uint64_t baked_count;
        size_t pending;
    } state;
};

static void light_cache_gl_init(struct render_light_cache *c, uint32_t max_layers);
static void light_cache_gl_free(struct render_light_cache *c);


// -----------------------------------------------------------------------------
// shared geometry & lookup helpers
// -----------------------------------------------------------------------------

// Pack (k, tx, ty) into a non-zero 64-bit htable key:
//   [63:60] = k + 4 (1..7, guaranteeing key != 0 as required by htable)
//   [59:30] = tx (signed 30-bit)
//   [29:0]  = ty (signed 30-bit)
static inline uint64_t light_cache_key(int32_t k, int32_t tx, int32_t ty)
{
    assert(k >= light_cache_min_lod && k <= light_cache_max_lod);
    assert(tx >= light_cache_min_coord && tx <= light_cache_max_coord);
    assert(ty >= light_cache_min_coord && ty <= light_cache_max_coord);
    uint64_t k_bits = (uint64_t) (k + 4) << 60;
    uint64_t x_bits = ((uint64_t) tx & 0x3FFFFFFFULL) << 30;
    uint64_t y_bits = ((uint64_t) ty & 0x3FFFFFFFULL);
    return k_bits | x_bits | y_bits;
}

static inline double light_cache_ppc(float base_ppc, int32_t k)
{
    return (double) base_ppc * exp2((double) k);
}

static inline double light_cache_tile_span(float base_ppc, int32_t k)
{
    return (double) render_light_tile_inner_px / light_cache_ppc(base_ppc, k);
}

static inline double light_cache_gutter_span(float base_ppc, int32_t k)
{
    return (double) render_light_tile_gutter_px / light_cache_ppc(base_ppc, k);
}

static inline struct bbox light_cache_tile_inner_box(
        float base_ppc, int32_t k, int32_t tx, int32_t ty)
{
    double w = light_cache_tile_span(base_ppc, k);
    return make_bbox(
            (double) tx * w, (double) ty * w,
            (double) (tx + 1) * w, (double) (ty + 1) * w);
}

static inline struct bbox light_cache_tile_pad_box(
        float base_ppc, int32_t k, int32_t tx, int32_t ty)
{
    double w = light_cache_tile_span(base_ppc, k);
    double g = light_cache_gutter_span(base_ppc, k);
    return make_bbox(
            (double) tx * w - g, (double) ty * w - g,
            (double) (tx + 1) * w + g, (double) (ty + 1) * w + g);
}

// Floor division by 2^shift toward -infinity so negative child tile pairs map
// cleanly to their coarser parent (e.g. children {-2, -1} -> parent -1).
static inline int32_t light_cache_floor_div_pow2(int32_t v, int32_t shift)
{
    int64_t s = 1LL << shift;
    if (v >= 0) return (int32_t) ((int64_t) v / s);
    return (int32_t) (-((-(int64_t) v + s - 1LL) / s));
}

static struct light_cache_slot *light_cache_lookup(
        const struct render_light_cache *c, int32_t k, int32_t tx, int32_t ty)
{
    if (k < light_cache_min_lod || k > light_cache_max_lod) return nullptr;
    if (tx < light_cache_min_coord || tx > light_cache_max_coord) return nullptr;
    if (ty < light_cache_min_coord || ty > light_cache_max_coord) return nullptr;
    struct htable_ret r = htable_get(&c->index, light_cache_key(k, tx, ty));
    if (!r.ok) return nullptr;
    struct light_cache_slot *s = &c->slots[r.value - 1U];
    assert(s->occupied && s->k == k && s->tx == tx && s->ty == ty);
    return s;
}

static inline int32_t light_cache_clamp_tile_coord(double v)
{
    double f = floor(v);
    if (!isfinite(f)) f = (f > 0.0) ? 5e8 : ((f < 0.0) ? -5e8 : 0.0);
    return (int32_t) (int64_t) locus_bound(f, -5e8, 5e8);
}

static struct light_cache_bounds light_cache_tile_bounds(
        float base_ppc, int32_t k, struct render_proj area)
{
    double w = light_cache_tile_span(base_ppc, k);
    double eps = 1e-9 * w;
    int32_t tx0 = light_cache_clamp_tile_coord(area.x / w);
    int32_t ty0 = light_cache_clamp_tile_coord(area.y / w);
    int32_t tx1 = light_cache_clamp_tile_coord((area.x + area.w - eps) / w);
    int32_t ty1 = light_cache_clamp_tile_coord((area.y + area.h - eps) / w);
    if (tx1 < tx0) tx1 = tx0;
    if (ty1 < ty0) ty1 = ty0;
    return (struct light_cache_bounds) {
        .tx0 = tx0,
        .ty0 = ty0,
        .tx1 = tx1,
        .ty1 = ty1,
    };
}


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

// Two-pass LRU victim selection:
//   Pass 1: pick the stalest slot pinned by neither active nor fallback this frame.
//   Pass 2: only when baking an active visible tile (allow_evict_fallback), fall
//           back to evicting a current-frame fallback slot; idle prefetch passes
//           false so it can never evict fallback tiles and thrash.
static uint32_t light_cache_pick_victim(
        struct render_light_cache *c, bool allow_evict_fallback)
{
    uint64_t seq = c->state.frame_seq;
    uint64_t best_frame = UINT64_MAX;
    uint32_t pick_1 = 0;

    for (uint32_t cur = c->lru.tail; cur; cur = c->slots[cur - 1U].lru.prev) {
        const struct light_cache_slot *cs = &c->slots[cur - 1U];
        if (cs->frame.active == seq || cs->frame.fallback == seq) continue;
        uint64_t f = locus_max(cs->frame.active, cs->frame.fallback);
        if (!pick_1 || f < best_frame) {
            pick_1 = cur;
            best_frame = f;
        }
    }
    if (pick_1 || !allow_evict_fallback) return pick_1;

    for (uint32_t cur = c->lru.tail; cur; cur = c->slots[cur - 1U].lru.prev) {
        if (c->slots[cur - 1U].frame.active != seq) return cur;
    }
    return 0;
}

static struct light_cache_slot *light_cache_acquire_slot(
        struct render_light_cache *c, struct light_tile_coord tc,
        bool allow_evict_fallback)
{
    struct light_cache_slot *existing = light_cache_lookup(c, tc.k, tc.tx, tc.ty);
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
        pick_1 = light_cache_pick_victim(c, allow_evict_fallback);
        if (!pick_1) return nullptr;

        struct light_cache_slot *evict = &c->slots[pick_1 - 1U];
        (void) htable_del(&c->index, light_cache_key(evict->k, evict->tx, evict->ty));
        light_cache_lru_unlink(c, pick_1);
    }

    struct light_cache_slot *s = &c->slots[pick_1 - 1U];
    s->k = tc.k;
    s->tx = tc.tx;
    s->ty = tc.ty;
    s->layer = pick_1 - 1U;
    s->occupied = true;
    s->valid = false;
    s->dirty = true;
    s->frame = allow_evict_fallback
        ? (typeof(s->frame)) { .active = c->state.frame_seq, .fallback = 0ULL }
        : (typeof(s->frame)) { .active = 0ULL, .fallback = c->state.frame_seq };
    struct htable_ret pr = htable_put(&c->index, light_cache_key(tc.k, tc.tx, tc.ty), pick_1);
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

[[gnu::noipa]] struct render_light_cache *render_light_cache_alloc(
        struct render_light_cache_opts opts)
{
    struct render_light_cache *c = mem_alloc_t(c);
    c->base_ppc = locus_bound(
            f32_pos_or(opts.base_ppc, render_light_tile_base_ppc), 4.0f, 512.0f);
    c->overscan = f32_pos_or(opts.overscan, 0.0f);
    c->quality = light_cache_sanitize_quality(opts.quality);
    c->env = light_sanitize_env((struct render_light_env) {0});
    c->budget.cpu = opts.cpu_budget;
    c->budget.gpu = opts.gpu_budget;
    enum engine_gpu_tier hw_tier = engine_gpu_profile().tier;
    if (engine_gl_info().is_software || hw_tier == engine_gpu_tier_low)
        c->budget.est_gpu_ns = 4000000.0;
    else if (hw_tier == engine_gpu_tier_medium)
        c->budget.est_gpu_ns = 1200000.0;
    else
        c->budget.est_gpu_ns = 180000.0;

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
    if (base_diff) {
        c->lod.has_k = false;
        htable_clear(&c->index);
        memset(c->slots, 0, (size_t) c->pool.cap * sizeof(*c->slots));
        c->resident_count = 0;
        c->lru = (typeof(c->lru)) {0};
    }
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

    // Object height edits can cast shadows from the extra overscan ring baked
    // around each tile's height buffer (plus 1 texel for mip/bilinear filtering).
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

    if (!dirty_dyn_heights) return;

    if (c->batch.rl && c->batch.heights_valid) {
        struct render_proj bpa = render_light_pad_area(c->batch.rl);
        struct bbox bpad = make_bbox(
                bpa.x, bpa.y, bpa.x + bpa.w, bpa.y + bpa.h);
        if (bbox_intersects(bpad, world_box))
            c->batch.heights_valid = false;
    }

    if (!c->dyn.height.has) {
        c->dyn.dirty_heights = true;
        return;
    }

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

// Invalidate every cached tile intersected by a sun shadow corridor sweeping
// from origin_box along dir_unit, widening laterally by tan(angular_radius)
// (pen_slope). Tested via separating-axis projections onto ray axis d
// (downstream u >= u0_min) and its normal n (lateral penumbra half-width).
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
