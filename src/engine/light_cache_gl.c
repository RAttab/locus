/* light_cache_gl.c
   Rémi Attab (remi.attab@gmail.com), 30 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// OpenGL 4.5 GL_TEXTURE_2D_ARRAY pool, shared 272x272 baker, stationary-height
// dynamic light overlay, and batched 1-draw tiled composite for render_light_cache.


// -----------------------------------------------------------------------------
// cache state & types
// -----------------------------------------------------------------------------

constexpr int32_t light_cache_min_lod = -3;
constexpr int32_t light_cache_max_lod = 3;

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
        bool dirty_heights;
        bool dirty_walls;
        bool dirty_env;
        bool dirty_quality;
        bool dirty_lights;
    } dyn;

    struct { int32_t k; bool has_k; } lod;

    struct
    {
        struct render_light_cache_view view;
        uint64_t frame_seq;
        uint64_t baked_count;
        size_t pending;
    } state;
};


// -----------------------------------------------------------------------------
// shared geometry & lookup helpers
// -----------------------------------------------------------------------------

static inline uint64_t light_cache_key(int32_t k, int32_t tx, int32_t ty)
{
    assert(k >= light_cache_min_lod && k <= light_cache_max_lod);
    uint64_t k_bits = (uint64_t) (k + 4) << 60;
    uint64_t x_bits = ((uint64_t) (uint32_t) tx & 0x3FFFFFFFULL) << 30;
    uint64_t y_bits = ((uint64_t) (uint32_t) ty & 0x3FFFFFFFULL);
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
    struct htable_ret r = htable_get(&c->index, light_cache_key(k, tx, ty));
    if (!r.ok) return nullptr;
    struct light_cache_slot *s = &c->slots[r.value - 1U];
    if (!s->occupied || s->k != k || s->tx != tx || s->ty != ty) return nullptr;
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
// gl pool, baker & dynamic overlay
// -----------------------------------------------------------------------------

static void light_cache_gl_init(struct render_light_cache *c, uint32_t max_layers)
{
    uint32_t cap = max_layers
        ? max_layers
        : (engine_gl_info().is_software ? 48U : 128U);
    if (!engine_has_gl()) {
        c->pool.cap = locus_max(cap, 1U);
        c->pool.tex_arr = 1U;
        c->pool.zero_tex = 1U;
        return;
    }

    GLint max_gl = 0;
    glGetIntegerv(GL_MAX_ARRAY_TEXTURE_LAYERS, &max_gl);
    uint32_t hw_cap = (max_gl > 0) ? (uint32_t) max_gl : 256U;
    c->pool.cap = locus_bound(cap, 1U, hw_cap);

    GLsizei full_px = (GLsizei) render_light_tile_full_px;
    glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, &c->pool.tex_arr);
    glTextureStorage3D(
            c->pool.tex_arr, 1, GL_RGBA16F, full_px, full_px, (GLsizei) c->pool.cap);
    glTextureParameteri(c->pool.tex_arr, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(c->pool.tex_arr, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(c->pool.tex_arr, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(c->pool.tex_arr, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    c->pool.zero_tex = render_gl_make_tex(GL_RGBA16F, 1, 1, 1, GL_NEAREST, GL_NEAREST);
    float zeros[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    glClearTexImage(c->pool.zero_tex, 0, GL_RGBA, GL_FLOAT, zeros);

    uint64_t arr_bytes = (uint64_t) full_px * (uint64_t) full_px
        * (uint64_t) c->pool.cap * 8ULL;
    c->pool.vram_bytes = (size_t) (arr_bytes + 8ULL);
    perf_vram_add(engine_vram_lighting_rts, c->pool.vram_bytes);
}

static void light_cache_gl_free(struct render_light_cache *c)
{
    render_light_free(c->baker.rl);
    c->baker.rl = nullptr;
    render_light_free(c->batch.rl);
    c->batch = (typeof(c->batch)) {0};
    render_light_free(c->dyn.rl);
    c->dyn.rl = nullptr;

    if (engine_has_gl()) {
        if (c->pool.vram_bytes)
            perf_vram_sub(engine_vram_lighting_rts, c->pool.vram_bytes);
        if (c->pool.tex_arr) glDeleteTextures(1, &c->pool.tex_arr);
        if (c->pool.zero_tex) glDeleteTextures(1, &c->pool.zero_tex);
    }
    c->pool = (typeof(c->pool)) {0};
}

static void light_cache_gl_copy_layer(struct render_light_cache *c, uint32_t layer)
{
    if (!engine_has_gl() || !c->baker.rl) return;
    assert(layer < c->pool.cap);

    GLuint src_tex = (GLuint) render_light_tex(c->baker.rl);
    GLsizei full_px = (GLsizei) render_light_tile_full_px;
    glCopyImageSubData(
            src_tex, GL_TEXTURE_2D, 0, 0, 0, 0,
            c->pool.tex_arr, GL_TEXTURE_2D_ARRAY, 0, 0, 0, (GLint) layer,
            full_px, full_px, 1);
}

static void light_cache_gl_copy_batch_tile(
        struct render_light_cache *c, uint32_t layer, int32_t dx, int32_t dy_fbo)
{
    if (!engine_has_gl() || !c->batch.rl) return;
    assert(layer < c->pool.cap);
    assert(dx >= 0 && dy_fbo >= 0);

    GLuint src_tex = (GLuint) render_light_tex(c->batch.rl);
    GLsizei full_px = (GLsizei) render_light_tile_full_px;
    GLint src_x = (GLint) dx * (GLint) render_light_tile_inner_px;
    GLint src_y = (GLint) dy_fbo * (GLint) render_light_tile_inner_px;
    glCopyImageSubData(
            src_tex, GL_TEXTURE_2D, 0, src_x, src_y, 0,
            c->pool.tex_arr, GL_TEXTURE_2D_ARRAY, 0, 0, 0, (GLint) layer,
            full_px, full_px, 1);
}

static void light_cache_gl_sync_walls(
        const struct render_light_cache *c, struct render_light *rl)
{
    render_light_walls_clear(rl);
    for (size_t i = 0; i < c->walls.len; ++i)
        render_light_wall(rl, c->walls.v[i]);
}

static void light_cache_gl_sync_statics(
        const struct render_light_cache *c, struct render_light *rl)
{
    render_light_srcs_clear(rl);
    for (size_t i = 0; i < c->statics.len; ++i)
        render_light_add(rl, c->statics.v[i]);
}

static struct render_light_opts light_cache_gl_bake_opts(
        const struct render_light_cache *c,
        struct dim vp,
        struct render_proj world_area,
        int32_t tx0,
        int32_t ty1)
{
    struct render_light_opts bopts = c->quality;
    bopts.viewport = vp;
    bopts.world_area = world_area;
    bopts.scale = 1.0f;
    bopts.overscan = c->overscan;
    int64_t nox = (int64_t) tx0 * (int64_t) render_light_tile_inner_px
        - (int64_t) render_light_tile_gutter_px;
    int64_t noy = -((int64_t) ty1 + 1LL) * (int64_t) render_light_tile_inner_px
        - (int64_t) render_light_tile_gutter_px;
    bopts.noise_offset.x = (float) nox;
    bopts.noise_offset.y = (float) noy;
    return bopts;
}

static void light_cache_gl_sync_baker(
        struct render_light_cache *c, struct render_proj pad_world,
        int32_t tx, int32_t ty)
{
    struct render_light_opts bopts = light_cache_gl_bake_opts(
            c, make_dim((unit) render_light_tile_full_px, (unit) render_light_tile_full_px),
            pad_world, tx, ty);

    if (!c->baker.rl) {
        c->baker.rl = render_light_alloc(bopts);
        c->baker.dirty = (typeof(c->baker.dirty)) { true, true, true };
    }
    else {
        render_light_set_quality(c->baker.rl, bopts);
        render_light_resize(c->baker.rl, bopts.viewport, bopts.world_area);
    }

    if (c->baker.dirty.walls) {
        light_cache_gl_sync_walls(c, c->baker.rl);
        c->baker.dirty.walls = false;
    }
    if (c->baker.dirty.env) {
        render_light_set_env(c->baker.rl, c->env);
        c->baker.dirty.env = false;
    }
    if (c->baker.dirty.statics) {
        light_cache_gl_sync_statics(c, c->baker.rl);
        c->baker.dirty.statics = false;
    }
}

static void light_cache_gl_sync_batch(
        struct render_light_cache *c,
        int32_t k,
        struct light_cache_bounds tb,
        render_light_stamp_fn stamp_fn,
        void *stamp_ctx)
{
    int32_t nx = tb.tx1 - tb.tx0 + 1, ny = tb.ty1 - tb.ty0 + 1;
    int32_t vp_w = nx * (int32_t) render_light_tile_inner_px
        + 2 * (int32_t) render_light_tile_gutter_px;
    int32_t vp_h = ny * (int32_t) render_light_tile_inner_px
        + 2 * (int32_t) render_light_tile_gutter_px;
    double ppc = light_cache_ppc(c->base_ppc, k);
    double w = light_cache_tile_span(c->base_ppc, k);
    double g = light_cache_gutter_span(c->base_ppc, k);
    struct render_proj world_area = make_render_proj(
            (double) tb.tx0 * w - g, (double) tb.ty0 * w - g,
            (double) vp_w / ppc, (double) vp_h / ppc);
    struct render_light_opts bopts = light_cache_gl_bake_opts(
            c, make_dim((unit) vp_w, (unit) vp_h), world_area, tb.tx0, tb.ty1);

    bool fresh = !c->batch.rl;
    if (fresh) {
        c->batch.rl = render_light_alloc(bopts);
    }
    else if (c->batch.lod != (int8_t) k ||
             c->batch.tx0 != tb.tx0 || c->batch.ty0 != tb.ty0 ||
             c->batch.nx != nx || c->batch.ny != ny ||
             !render_proj_eq(c->batch.rl->opts.world_area, bopts.world_area))
    {
        render_light_set_quality(c->batch.rl, bopts);
        render_light_resize(c->batch.rl, bopts.viewport, bopts.world_area);
        fresh = true;
    }
    else {
        render_light_set_quality(c->batch.rl, bopts);
    }

    if (fresh) {
        c->batch.lod = (int8_t) k;
        c->batch.tx0 = tb.tx0;
        c->batch.ty0 = tb.ty0;
        c->batch.nx = nx;
        c->batch.ny = ny;
        c->batch.heights_valid = false;
        c->batch.walls_dirty = true;
        c->batch.srcs_dirty = true;
    }

    render_light_set_env(c->batch.rl, c->env);
    if (c->batch.walls_dirty) {
        light_cache_gl_sync_walls(c, c->batch.rl);
        c->batch.walls_dirty = false;
    }
    if (c->batch.srcs_dirty) {
        light_cache_gl_sync_statics(c, c->batch.rl);
        c->batch.srcs_dirty = false;
    }
    if (!c->batch.heights_valid) {
        if (!c->quality.disable_obj_shadows) {
            if (!fresh) render_light_objs_clear(c->batch.rl);
            if (stamp_fn)
                stamp_fn(c->batch.rl, render_light_pad_area(c->batch.rl), stamp_ctx);
            c->batch.heights_valid = true;
        }
        else if (!fresh && c->batch.rl->cache.has_objs) {
            render_light_objs_clear(c->batch.rl);
        }
    }
}

static void light_cache_gl_solve_dyn(
        struct render_light_cache *c,
        struct render_light_cache_view view,
        render_light_stamp_fn stamp_fn,
        void *stamp_ctx)
{
    if (!c->dyns.len) {
        if (c->dyn.rl && c->dyn.dirty_lights) {
            render_light_dyn_clear(c->dyn.rl);
            c->dyn.dirty_lights = false;
        }
        return;
    }

    struct render_light_opts dopts = c->quality;
    dopts.viewport = view.viewport;
    dopts.world_area = view.world_area;
    dopts.overscan = c->overscan;
    dopts.disable_contact_ao = true;
    dopts.noise_offset = (typeof(dopts.noise_offset)) { 0.0f, 0.0f };

    struct render_light_env denv = c->env;
    denv.ambient.out.intensity = 0.0f;
    denv.ambient.in.intensity = 0.0f;
    denv.sun.on = false;
    denv.ao.radius = 0.0f;
    denv.ao.strength = 0.0f;

    bool resized = false;
    if (!c->dyn.rl) {
        c->dyn.rl = render_light_alloc(dopts);
        c->dyn.dirty_walls = true;
        c->dyn.dirty_env = true;
        c->dyn.dirty_lights = true;
        c->dyn.dirty_heights = true;
        c->dyn.dirty_quality = false;
        resized = true;
    }
    else {
        if (c->dyn.dirty_quality) {
            if (fabsf(dopts.scale - c->dyn.rl->opts.scale) > 1e-6f ||
                fabsf(dopts.overscan - c->dyn.rl->opts.overscan) > 1e-6f)
                c->dyn.dirty_heights = true;
            render_light_set_quality(c->dyn.rl, dopts);
            c->dyn.dirty_quality = false;
        }
        if (c->dyn.rl->opts.viewport.w != view.viewport.w ||
            c->dyn.rl->opts.viewport.h != view.viewport.h ||
            !render_proj_eq(c->dyn.rl->opts.world_area, view.world_area))
        {
            render_light_resize(c->dyn.rl, view.viewport, view.world_area);
            resized = true;
        }
    }

    if (c->dyn.dirty_walls) {
        light_cache_gl_sync_walls(c, c->dyn.rl);
        c->dyn.dirty_walls = false;
    }
    if (c->dyn.dirty_env) {
        render_light_set_env(c->dyn.rl, denv);
        c->dyn.dirty_env = false;
    }
    if (c->dyn.dirty_lights) {
        render_light_dyn_clear(c->dyn.rl);
        for (size_t i = 0; i < c->dyns.len; ++i)
            render_light_dyn_add(c->dyn.rl, c->dyns.v[i]);
        c->dyn.dirty_lights = false;
    }

    bool view_changed = resized
        || !c->dyn.height.has
        || c->dyn.height.vp.w != view.viewport.w
        || c->dyn.height.vp.h != view.viewport.h
        || !render_proj_eq(c->dyn.height.world, view.world_area);
    if (c->dyn.dirty_heights || view_changed) {
        render_light_objs_clear(c->dyn.rl);
        if (stamp_fn && !c->quality.disable_obj_shadows)
            stamp_fn(c->dyn.rl, render_light_pad_area(c->dyn.rl), stamp_ctx);
        c->dyn.dirty_heights = false;
        c->dyn.height.has = true;
        c->dyn.height.world = view.world_area;
        c->dyn.height.vp = view.viewport;
    }

    render_light_solve(c->dyn.rl);
}

static GLuint light_cache_gl_dyn_tex(const struct render_light_cache *c)
{
    if (c->dyns.len && c->dyn.rl)
        return (GLuint) render_light_tex(c->dyn.rl);
    return c->pool.zero_tex;
}


// -----------------------------------------------------------------------------
// batched 1-draw composite
// -----------------------------------------------------------------------------

struct light_cache_comp_ctx
{
    const struct render_light_cache *c;
    struct render_proj world_area;
    struct bbox box;
    float amb_rgb[3];
    arr(struct gpu_quad) quads;
};

static void light_cache_comp_ctx_free(struct light_cache_comp_ctx *cc)
{
    arr_free(&cc->quads);
}

static void light_cache_push_quad(
        struct light_cache_comp_ctx *cc,
        struct bbox w_clip,
        struct bbox tile_box,
        uint32_t layer_or_fallback)
{
    double vw = cc->world_area.w;
    double vh = cc->world_area.h;
    double bx0 = cc->box.x0;
    double by0 = cc->box.y0;
    double bx1 = cc->box.x1;
    double by1 = cc->box.y1;
    double bw = bx1 - bx0;
    double bh = by1 - by0;

    // Snap tile edges to integer screen pixels so binary32 center +- half_size
    // stays exact across shared tile boundaries (eliminating 1-ULP seam cracks).
    double raw_sx0 = bx0 + ((w_clip.x0 - cc->world_area.x) / vw) * bw;
    double raw_sx1 = bx0 + ((w_clip.x1 - cc->world_area.x) / vw) * bw;
    double raw_sy0 = by0 + ((w_clip.y0 - cc->world_area.y) / vh) * bh;
    double raw_sy1 = by0 + ((w_clip.y1 - cc->world_area.y) / vh) * bh;

    double sx0 = locus_bound(round(raw_sx0), bx0, bx1);
    double sx1 = locus_bound(round(raw_sx1), bx0, bx1);
    double sy0 = locus_bound(round(raw_sy0), by0, by1);
    double sy1 = locus_bound(round(raw_sy1), by0, by1);
    if (sx1 <= sx0 || sy1 <= sy0) return;

    float cx = (float) (0.5 * (sx0 + sx1));
    float cy = (float) (0.5 * (sy0 + sy1));
    float hw = (float) (0.5 * (sx1 - sx0));
    float hh = (float) (0.5 * (sy1 - sy0));
    if (!f32_is_pos(hw) || !f32_is_pos(hh)) return;

    struct gpu_quad q = {
        .rect = { cx, cy, hw, hh },
        .aux1 = { 1.0f, 0.0f, 0.0f, 0.0f },
        .meta = { layer_or_fallback, 0U, render_quad_tex, 0U },
    };

    if (layer_or_fallback == UINT32_MAX) {
        q.aux0[0] = cc->amb_rgb[0];
        q.aux0[1] = cc->amb_rgb[1];
        q.aux0[2] = cc->amb_rgb[2];
        q.aux0[3] = 0.0f;
    }
    else {
        double wx0 = cc->world_area.x + ((sx0 - bx0) / bw) * vw;
        double wx1 = cc->world_area.x + ((sx1 - bx0) / bw) * vw;
        double wy0 = cc->world_area.y + ((sy0 - by0) / bh) * vh;
        double wy1 = cc->world_area.y + ((sy1 - by0) / bh) * vh;
        double tw = tile_box.x1 - tile_box.x0;
        double th = tile_box.y1 - tile_box.y0;
        double rx0 = (wx0 - tile_box.x0) / tw;
        double ry0 = (wy0 - tile_box.y0) / th;
        double rx1 = (wx1 - tile_box.x0) / tw;
        double ry1 = (wy1 - tile_box.y0) / th;
        float inv_full = 1.0f / (float) render_light_tile_full_px;
        float g = (float) render_light_tile_gutter_px;
        float inner = (float) render_light_tile_inner_px;
        float uv_lo = 0.5f * inv_full;
        float uv_hi = ((float) render_light_tile_full_px - 0.5f) * inv_full;
        q.aux0[0] = locus_bound((g + inner * (float) rx0) * inv_full, uv_lo, uv_hi);
        q.aux0[1] = locus_bound((g + inner - inner * (float) ry0) * inv_full, uv_lo, uv_hi);
        q.aux0[2] = locus_bound((g + inner * (float) rx1) * inv_full, uv_lo, uv_hi);
        q.aux0[3] = locus_bound((g + inner - inner * (float) ry1) * inv_full, uv_lo, uv_hi);
    }

    arr_push(&cc->quads, q);
}

static bool light_cache_emit_children(
        struct light_cache_comp_ctx *cc, int32_t k, int32_t tx, int32_t ty, struct bbox w_clip)
{
    if (k + 1 > light_cache_max_lod) return false;
    const struct render_light_cache *c = cc->c;
    bool any_child = false;
    const struct light_cache_slot *ch[4] = {0};
    for (int32_t i = 0; i < 4; ++i) {
        ch[i] = light_cache_lookup(c, k + 1, tx * 2 + (i & 1), ty * 2 + (i >> 1));
        if (ch[i] && ch[i]->valid) any_child = true;
    }
    if (!any_child) return false;

    for (int32_t i = 0; i < 4; ++i) {
        struct bbox cbox = light_cache_tile_inner_box(
                c->base_ppc, k + 1, tx * 2 + (i & 1), ty * 2 + (i >> 1));
        struct bbox c_clip = make_bbox(
                fmax(w_clip.x0, cbox.x0), fmax(w_clip.y0, cbox.y0),
                fmin(w_clip.x1, cbox.x1), fmin(w_clip.y1, cbox.y1));
        if (bbox_empty(c_clip)) continue;
        uint32_t lyr = (ch[i] && ch[i]->valid) ? ch[i]->layer : UINT32_MAX;
        light_cache_push_quad(cc, c_clip, cbox, lyr);
    }
    return true;
}

static void light_cache_emit_tile(
        struct light_cache_comp_ctx *cc, int32_t k, int32_t tx, int32_t ty, struct bbox w_clip)
{
    const struct render_light_cache *c = cc->c;
    struct bbox inner = light_cache_tile_inner_box(c->base_ppc, k, tx, ty);

    // Tier 1: exact tile (clean or stale).
    const struct light_cache_slot *s = light_cache_lookup(c, k, tx, ty);
    if (s && s->valid) {
        light_cache_push_quad(cc, w_clip, inner, s->layer);
        return;
    }

    // Tier 2: nearest valid ancestor.
    for (int32_t dk = 1; k - dk >= light_cache_min_lod; ++dk) {
        int32_t ak = k - dk;
        int32_t atx = light_cache_floor_div_pow2(tx, dk);
        int32_t aty = light_cache_floor_div_pow2(ty, dk);
        const struct light_cache_slot *anc = light_cache_lookup(c, ak, atx, aty);
        if (anc && anc->valid) {
            struct bbox anc_box = light_cache_tile_inner_box(c->base_ppc, ak, atx, aty);
            light_cache_push_quad(cc, w_clip, anc_box, anc->layer);
            return;
        }
    }

    // Tier 3: valid 2x2 children at k + 1, falling back per quadrant to Tier 4.
    if (light_cache_emit_children(cc, k, tx, ty, w_clip)) return;

    // Tier 4: fallback ambient color.
    light_cache_push_quad(cc, w_clip, inner, UINT32_MAX);
}

static void light_cache_emit_visible(struct light_cache_comp_ctx *cc)
{
    const struct render_light_cache *c = cc->c;
    if (!c->lod.has_k ||
        !f64_is_pos(cc->world_area.w) ||
        !f64_is_pos(cc->world_area.h))
    {
        struct bbox full_box = make_bbox(0.0, 0.0, 1.0, 1.0);
        cc->world_area = make_render_proj(0.0, 0.0, 1.0, 1.0);
        light_cache_push_quad(cc, full_box, full_box, UINT32_MAX);
        return;
    }

    int32_t k = c->lod.k;
    struct light_cache_bounds tb = light_cache_tile_bounds(c->base_ppc, k, cc->world_area);
    struct bbox view_box = make_bbox(
            cc->world_area.x, cc->world_area.y,
            cc->world_area.x + cc->world_area.w,
            cc->world_area.y + cc->world_area.h);

    int64_t nx = (int64_t) tb.tx1 - (int64_t) tb.tx0 + 1LL;
    int64_t ny = (int64_t) tb.ty1 - (int64_t) tb.ty0 + 1LL;
    if (nx <= 0LL || ny <= 0LL || nx > 4096LL || ny > 4096LL || nx * ny > 4096LL) {
        light_cache_push_quad(cc, view_box, view_box, UINT32_MAX);
        return;
    }

    for (int32_t ty = tb.ty0; ty <= tb.ty1; ++ty) {
        for (int32_t tx = tb.tx0; tx <= tb.tx1; ++tx) {
            struct bbox inner = light_cache_tile_inner_box(c->base_ppc, k, tx, ty);
            struct bbox w_clip = make_bbox(
                    fmax(view_box.x0, inner.x0), fmax(view_box.y0, inner.y0),
                    fmin(view_box.x1, inner.x1), fmin(view_box.y1, inner.y1));
            if (!bbox_empty(w_clip))
                light_cache_emit_tile(cc, k, tx, ty, w_clip);
        }
    }
}

void render_light_cache_composite(
        render_layer layer,
        const struct render_light_cache *c,
        const struct render_target *albedo,
        struct rect dst,
        struct render_light_composite_opts opts)
{
    assert(c);
    assert(albedo);
    assert(!render_target_is_active(albedo));
    if (dst.w <= 0 || dst.h <= 0) return;

    if (!engine_has_gl()) {
        render_rect(layer, dst, (struct render_rect_opts) {
            .fill = make_rgba(40, 44, 50, 255),
        });
        return;
    }

    struct render_xform xf = {0};
    if (!render_xform_init(render_proj_nil(), &xf)) return;

    struct bbox box = render_xform_rect(&xf, dst);
    float bw = (float) (box.x1 - box.x0);
    float bh = (float) (box.y1 - box.y0);
    if (!f32_is_pos(bw) || !f32_is_pos(bh)) return;

    struct gpu_quad hdr_quad = {0};
    light_composite_pack_quad(
            opts, (float) box.x0, (float) box.y0, 1.0f / bw, 1.0f / bh, uv_nil(), &hdr_quad);

    float amb_lin[4] = {0};
    rgba_to_linear_premul(c->env.ambient.out.color, amb_lin);
    float ai = c->env.ambient.out.intensity;

    locus_cleanup(light_cache_comp_ctx_free) struct light_cache_comp_ctx cc = {
        .c = c,
        .world_area = c->state.view.world_area,
        .box = box,
        .amb_rgb = { amb_lin[0] * ai, amb_lin[1] * ai, amb_lin[2] * ai },
    };
    light_cache_emit_visible(&cc);

    render_push_light_tiles(
            layer,
            (GLuint) render_target_tex(albedo),
            c->pool.tex_arr,
            light_cache_gl_dyn_tex(c),
            &hdr_quad,
            cc.quads.v,
            cc.quads.len);
}
