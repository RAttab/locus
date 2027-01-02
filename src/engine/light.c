/* light.c
   Rémi Attab (remi.attab@gmail.com), 06 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Public lifecycle, height stamping, dirty-flag solve orchestration, and Pass 4
// HDR compositing for 2D lighting. See algos/lighting.html (Section 6.2).


// -----------------------------------------------------------------------------
// gpu layouts & state
// -----------------------------------------------------------------------------

constexpr uint32_t light_wall_flag_inf = 1u;

constexpr uint32_t light_accum_flag_roof      = 1u;
constexpr uint32_t light_accum_flag_no_objs   = 2u;
constexpr uint32_t light_accum_flag_hard_wall = 4u;
constexpr uint32_t light_accum_flag_cookie    = 8u;
constexpr uint32_t light_accum_flag_soft_objs = 16u;
constexpr uint32_t light_grid_dim             = 16u;
constexpr uint32_t light_grid_cells           = light_grid_dim * light_grid_dim;

enum light_pass_mode : int32_t
{
    light_pass_ambient = 0,
    light_pass_sun     = 1,
    light_pass_local   = 2,
};

enum light_height_mode : int32_t
{
    light_height_tex  = 0,
    light_height_poly = 1,
};

struct gpu_wall
{
    float ab[4];
    float h_op_bleed[4];
    float tint[4];
};
static_assert(sizeof(struct gpu_wall) == 48);

struct gpu_light
{
    float pos_z_rs[4];
    float rad_core_k[4];
    float dir_spread_soft[4];
    struct { float center[4], edge[4]; } col;
    float cookie_uv[4];
    uint32_t wall_slice[4];
};
static_assert(sizeof(struct gpu_light) == 112);

struct light_height_vert
{
    float pos[2];
    float uv[2];
    float h_op[2];
    int32_t mode;
    uint32_t pad;
};
static_assert(sizeof(struct light_height_vert) == 32);

struct light_height_cmd
{
    GLuint tex;
    uint32_t off;
    uint32_t cnt;
};

struct render_light_stream
{
    struct render_stream_buf buf;
    size_t off;
    size_t bytes;
};

struct render_light
{
    struct render_light_opts opts;
    struct render_light_env env;
    struct { struct dim light, height; } vp;
    struct render_proj pad_rect;

    struct
    {
        bool walls;
        bool mips;
        bool roof_mip;
        bool ao;
        bool static_pass;
        bool final_pass;
        bool denoise;
    } dirty;

    struct
    {
        bool static_valid;
        bool lightmap_is_static;
        bool has_objs;
        struct { uint64_t id, rt_gen; } roof;
    } cache;

    arr(struct render_light_wall) walls;
    struct
    {
        struct { uint32_t off, cnt; } cell[light_grid_cells];
        arr(uint32_t) idx;
        struct { arr(uint32_t) stamp; uint32_t gen; } seen;
        bool active;
    } wall_grid;
    arr(struct render_light_src) statics;
    arr(struct render_light_src) dyns;

    struct
    {
        arr(struct gpu_wall) walls;
        arr(uint32_t) wall_idx;
        arr(struct gpu_light) lights;
        arr(uint32_t) light_cookie_tex;
        arr(uint32_t) sort_idx;
        struct { uint32_t off, cnt; } sun_walls;
        struct { uint32_t grid_base, wall_cnt; } ao;
        uint32_t static_cnt;
        uint32_t dyn_cnt;
    } gpu;

    struct
    {
        arr(struct light_height_vert) verts;
        arr(uint32_t) elems;
        arr(struct light_height_cmd) cmds;
    } h_batch;
    struct mesh scratch;

    struct
    {
        GLuint tex, fbo, mip_fbo;
        GLsizei levels;
    } height;

    struct
    {
        struct { uint64_t id, gen; } rt;
        GLuint mask_tex;
        uint64_t gen;
        struct dim vp;
        GLuint tex, fbo;
        GLsizei levels;
        size_t vram_bytes;
    } roof_mip;

    struct { GLuint tex, fbo; } ao, accum, static_lm;
    struct
    {
        struct { GLuint tex, fbo; } scratch, out;
    } denoise;
    size_t vram_tex_bytes;

    struct
    {
        struct render_light_stream walls, wall_idx, lights;
    } ssbo;

    struct
    {
        GLuint vao;
        struct render_stream_buf vbo, ebo;
    } hgeom;

    // OpenGL 4.5 Core requires a non-zero VAO bound even for VBO-less gl_VertexID / SSBO draws.
    GLuint fs_vao;

    struct
    {
        struct { GLint pad_rect, alpha_cfg; } height;
        struct { GLint src_size, dst_size; } mip;
        struct { GLint src_size, dst_size, pass; } roof_mip;
        struct
        {
            GLint light_vp, world_rect, pad_rect, params;
            GLint wall_count, grid_base, has_objs, fast_ao, noise_offset;
        } ao;
        struct
        {
            GLint pass_mode, world_rect, pad_rect, flags, march_cfg;
            GLint height_vp, noise_offset;
            struct { GLint rect, h, vp, max_mip; } roof;
            struct { GLint base, vp; } light;
            struct { GLint out, in; } amb;
            struct { GLint col, dir, slice; } sun;
        } accum;
        struct
        {
            GLint light_vp, dir, world_rect, flags, radius;
            GLint spatial_w, pad_off, height_vp, mip_cfg;
            struct { GLint rect, vp; } roof;
        } denoise;
    } locs;
};

struct light_gl_saved
{
    GLint draw_fbo;
    GLint vp[4];
    bool scissor;
};

static struct light_gl_saved light_gl_save(void);
static void light_gl_restore(struct light_gl_saved *st);
static void light_gl_init(struct render_light *rl);
static void light_gl_free(struct render_light *rl);
static void light_gl_init_targets(struct render_light *rl);
static void light_gl_destroy_targets(struct render_light *rl);
static void light_gl_ensure_static_lm(struct render_light *rl);
static void light_gl_upload_stream(
        struct render_light_stream *s, const void *data, size_t bytes, size_t align);
static void light_gl_clear_fbo(GLuint fbo, float v);
static void light_gl_clear_height(struct render_light *rl);
static void light_gl_flush_heights_exec(struct render_light *rl);
static void light_gl_flush_heights(struct render_light *rl);
static bool light_gl_roof_mip_stale(const struct render_light *rl);
static void light_gl_build_roof_mips_exec(struct render_light *rl);
static void light_gl_build_mips_exec(struct render_light *rl);
static void light_gl_run_ao_exec(struct render_light *rl);
static void light_gl_run_static_exec(struct render_light *rl);
static void light_gl_copy_tex(struct render_light *rl, GLuint src_tex, GLuint dst_tex);
static void light_gl_run_dyn_exec(struct render_light *rl);
static void light_gl_run_denoise_exec(struct render_light *rl);

static struct render_light_opts light_sanitize_opts(struct render_light_opts opts);
static struct render_light_env light_sanitize_env(struct render_light_env env);
static bool light_sanitize_src(struct render_light_src in, struct render_light_src *out);
static void light_pack_walls(struct render_light *rl);
static void light_cull_and_pack_all(struct render_light *rl);


// -----------------------------------------------------------------------------
// lifecycle
// -----------------------------------------------------------------------------

static void light_dirty_static(struct render_light *rl)
{
    rl->dirty.static_pass = true;
    rl->dirty.final_pass = true;
    rl->dirty.denoise = true;
    rl->cache.static_valid = false;
}

static void light_dirty_walls(struct render_light *rl)
{
    rl->dirty.walls = true;
    rl->dirty.ao = true;
    light_dirty_static(rl);
}

static void light_dirty_objs(struct render_light *rl, bool has_objs)
{
    rl->cache.has_objs = has_objs;
    rl->dirty.mips = true;
    rl->dirty.ao = true;
    light_dirty_static(rl);
}

static void light_dirty_all(struct render_light *rl)
{
    rl->dirty.mips = true;
    rl->cache.lightmap_is_static = false;
    light_dirty_walls(rl);
}

void render_light_free(struct render_light *rl)
{
    if (!rl) return;

    light_gl_free(rl);
    arr_free(&rl->wall_grid.idx);
    arr_free(&rl->wall_grid.seen.stamp);
    arr_free(&rl->walls);
    arr_free(&rl->statics);
    arr_free(&rl->dyns);
    arr_free(&rl->gpu.walls);
    arr_free(&rl->gpu.wall_idx);
    arr_free(&rl->gpu.lights);
    arr_free(&rl->gpu.light_cookie_tex);
    arr_free(&rl->gpu.sort_idx);
    arr_free(&rl->h_batch.verts);
    arr_free(&rl->h_batch.elems);
    arr_free(&rl->h_batch.cmds);
    mesh_free(&rl->scratch);
    mem_free(rl);
}

struct render_light *render_light_alloc(struct render_light_opts opts)
{
    struct render_light *rl = mem_alloc_t(rl);
    rl->opts = light_sanitize_opts(opts);
    rl->env = light_sanitize_env((struct render_light_env) {0});
    light_gl_init(rl);
    light_dirty_all(rl);
    return rl;
}

void render_light_resize(
        struct render_light *rl, struct dim viewport, struct render_proj world_area)
{
    assert(rl);
    assert(viewport.w > 0 && viewport.h > 0);
    assert(viewport.w <= INT32_MAX && viewport.h <= INT32_MAX);

    if (render_proj_is_nil(world_area))
        world_area = make_render_proj(0.0, 0.0, (double) viewport.w, (double) viewport.h);
    assert(f64_all_finite(world_area.x, world_area.y));
    assert(f64_is_pos(world_area.w) && f64_is_pos(world_area.h));
    assert(f32_is_pos((float) world_area.w) && f32_is_pos((float) world_area.h));

    if (rl->opts.viewport.w == viewport.w &&
        rl->opts.viewport.h == viewport.h &&
        render_proj_eq(rl->opts.world_area, world_area))
    {
        return;
    }

    bool vp_changed = (rl->opts.viewport.w != viewport.w || rl->opts.viewport.h != viewport.h);
    bool area_dim_changed = !render_proj_dim_eq(rl->opts.world_area, world_area);

    rl->opts.viewport = viewport;
    rl->opts.world_area = world_area;

    if (vp_changed || area_dim_changed) {
        light_gl_destroy_targets(rl);
        light_gl_init_targets(rl);
    }
    else {
        light_gl_clear_height(rl);
    }

    arr_clear(&rl->h_batch.verts);
    arr_clear(&rl->h_batch.elems);
    arr_clear(&rl->h_batch.cmds);
    rl->cache.has_objs = false;
    light_dirty_all(rl);
}

struct dim render_light_height_viewport(const struct render_light *rl)
{
    assert(rl);
    return rl->vp.height;
}

struct render_proj render_light_pad_area(const struct render_light *rl)
{
    assert(rl);
    return make_render_proj(
            rl->opts.world_area.x + rl->pad_rect.x,
            rl->opts.world_area.y + rl->pad_rect.y,
            rl->pad_rect.w,
            rl->pad_rect.h);
}

void render_light_set_quality(struct render_light *rl, struct render_light_opts opts)
{
    assert(rl);

    struct render_light_opts next = opts;
    next.viewport = rl->opts.viewport;
    next.world_area = rl->opts.world_area;
    next = light_sanitize_opts(next);

    bool res_changed = (fabsf(next.scale - rl->opts.scale) > 1e-6f ||
                        fabsf(next.overscan - rl->opts.overscan) > 1e-6f);
    bool ao_changed = (next.disable_contact_ao != rl->opts.disable_contact_ao ||
                       next.fast_ao != rl->opts.fast_ao ||
                       next.noise_offset.x != rl->opts.noise_offset.x ||
                       next.noise_offset.y != rl->opts.noise_offset.y);
    bool pass_changed = (next.disable_obj_shadows != rl->opts.disable_obj_shadows ||
                         next.hard_wall_shadows != rl->opts.hard_wall_shadows ||
                         next.soft_obj_shadows != rl->opts.soft_obj_shadows ||
                         next.max_march_steps != rl->opts.max_march_steps ||
                         next.roof_sun_taps != rl->opts.roof_sun_taps ||
                         next.max_transit_steps != rl->opts.max_transit_steps);
    bool denoise_changed = (next.denoise_shadows != rl->opts.denoise_shadows);

    rl->opts = next;

    if (res_changed) {
        light_gl_destroy_targets(rl);
        light_gl_init_targets(rl);
        arr_clear(&rl->h_batch.verts);
        arr_clear(&rl->h_batch.elems);
        arr_clear(&rl->h_batch.cmds);
        rl->cache.has_objs = false;
        light_dirty_all(rl);
        return;
    }

    if (ao_changed) rl->dirty.ao = true;
    if (ao_changed || pass_changed) light_dirty_static(rl);
    if (denoise_changed && rl->opts.denoise_shadows) rl->dirty.denoise = true;
}


// -----------------------------------------------------------------------------
// solve & composite
// -----------------------------------------------------------------------------

static bool light_is_zero_static(const struct render_light *rl)
{
    return !rl->gpu.static_cnt
        && !rl->env.sun.on
        && !rl->env.roof_mask
        && rl->env.ambient.out.intensity <= 0.0f
        && rl->env.ambient.in.intensity <= 0.0f;
}

static void light_solve_final(struct render_light *rl)
{
    if (!rl->dirty.final_pass) return;

    if (rl->gpu.dyn_cnt) {
        if (light_is_zero_static(rl)) {
            if (engine_has_gl()) {
                engine_perf_scope(engine_perf_stage_light_accum, true);
                light_gl_clear_fbo(rl->accum.fbo, 0.0f);
            }
            rl->cache.static_valid = false;
        }
        else {
            light_gl_ensure_static_lm(rl);
            if (rl->cache.static_valid) {
                light_gl_copy_tex(rl, rl->static_lm.tex, rl->accum.tex);
            }
            else {
                light_gl_copy_tex(rl, rl->accum.tex, rl->static_lm.tex);
                rl->cache.static_valid = true;
            }
        }
        light_gl_run_dyn_exec(rl);
        rl->cache.lightmap_is_static = false;
        rl->dirty.denoise = true;
    }
    else if (!rl->cache.lightmap_is_static) {
        if (light_is_zero_static(rl)) {
            if (engine_has_gl()) {
                engine_perf_scope(engine_perf_stage_light_accum, true);
                light_gl_clear_fbo(rl->accum.fbo, 0.0f);
            }
        }
        else {
            assert(rl->cache.static_valid);
            light_gl_copy_tex(rl, rl->static_lm.tex, rl->accum.tex);
        }
        rl->cache.lightmap_is_static = true;
        rl->dirty.denoise = true;
    }
    rl->dirty.final_pass = false;
}

void render_light_solve(struct render_light *rl)
{
    assert(rl);
    if (!rl->cache.has_objs) rl->dirty.mips = false;
    bool need_heights = rl->h_batch.cmds.len > 0;
    bool need_roof_mip = rl->env.roof_mask && light_gl_roof_mip_stale(rl);
    bool need_mips = rl->dirty.mips && !rl->opts.disable_obj_shadows && rl->cache.has_objs;
    bool need_denoise = rl->opts.denoise_shadows && rl->dirty.denoise;
    if (!need_heights && !rl->dirty.walls && !need_roof_mip &&
        !need_mips && !rl->dirty.ao &&
        !rl->dirty.static_pass && !rl->dirty.final_pass && !need_denoise)
    {
        engine_perf_count_light_scene(
                (uint32_t) rl->gpu.walls.len, (uint32_t) rl->gpu.wall_idx.len,
                rl->gpu.static_cnt, rl->gpu.dyn_cnt);
        return;
    }

    if (need_roof_mip) light_dirty_static(rl);
    struct light_gl_saved saved = {0};
    bool has_gl = engine_has_gl();
    if (has_gl) saved = light_gl_save();

    if (need_heights)
        light_gl_flush_heights_exec(rl);

    if (rl->dirty.walls) {
        light_pack_walls(rl);
        light_gl_upload_stream(
                &rl->ssbo.walls,
                rl->gpu.walls.v, rl->gpu.walls.len * sizeof(rl->gpu.walls.v[0]),
                render.gl.ssbo_align);
        engine_perf_count_light_domain(engine_perf_light_walls);
        rl->dirty.walls = false;
    }

    if (need_roof_mip)
        light_gl_build_roof_mips_exec(rl);

    if (need_mips) {
        light_gl_build_mips_exec(rl);
        rl->dirty.mips = false;
    }

    if (rl->dirty.ao || rl->dirty.static_pass || rl->dirty.final_pass) {
        light_cull_and_pack_all(rl);
        light_gl_upload_stream(
                &rl->ssbo.wall_idx,
                rl->gpu.wall_idx.v, rl->gpu.wall_idx.len * sizeof(rl->gpu.wall_idx.v[0]),
                render.gl.ssbo_align);
        light_gl_upload_stream(
                &rl->ssbo.lights,
                rl->gpu.lights.v, rl->gpu.lights.len * sizeof(rl->gpu.lights.v[0]),
                render.gl.ssbo_align);
    }

    if (rl->dirty.ao) {
        light_gl_run_ao_exec(rl);
        rl->dirty.ao = false;
    }

    if (rl->dirty.static_pass) {
        light_gl_run_static_exec(rl);
        rl->dirty.static_pass = false;
        rl->cache.lightmap_is_static = true;
        rl->cache.static_valid = false;
        rl->dirty.denoise = true;
    }

    light_solve_final(rl);

    if (rl->opts.denoise_shadows && rl->dirty.denoise) {
        light_gl_run_denoise_exec(rl);
        rl->dirty.denoise = false;
    }

    if (has_gl) light_gl_restore(&saved);

    engine_perf_count_light_scene(
            (uint32_t) rl->gpu.walls.len, (uint32_t) rl->gpu.wall_idx.len,
            rl->gpu.static_cnt, rl->gpu.dyn_cnt);
}

uint32_t render_light_tex(const struct render_light *rl)
{
    assert(rl);
    if (rl->opts.denoise_shadows && rl->denoise.out.tex)
        return (uint32_t) rl->denoise.out.tex;
    return (uint32_t) rl->accum.tex;
}

static bool light_composite_begin(
        render_layer layer,
        struct rect dst,
        struct render_light_composite_opts opts,
        struct bbox *out_box,
        struct gpu_quad *out_hdr)
{
    if (dst.w <= 0 || dst.h <= 0) return false;

    if (!engine_has_gl()) {
        render_rect(layer, dst, (struct render_rect_opts) {
            .fill = make_rgba(40, 44, 50, 255),
        });
        return false;
    }

    struct render_xform xf = {0};
    if (!render_xform_init(render_proj_nil(), &xf)) return false;

    struct bbox box = render_xform_rect(&xf, dst);
    float bw = (float) (box.x1 - box.x0);
    float bh = (float) (box.y1 - box.y0);
    if (!f32_is_pos(bw) || !f32_is_pos(bh)) return false;

    float exposure = f32_pos_or(opts.exposure, 1.0f);
    float knee = f32_is_pos(opts.shoulder_knee)
        ? locus_min(opts.shoulder_knee, 1.0f) : 0.80f;
    float shadow_desat = isfinite(opts.shadow_desat)
        ? locus_bound(opts.shadow_desat, 0.0f, 1.0f) : 0.0f;
    float shadow_floor = isfinite(opts.shadow_floor)
        ? locus_bound(opts.shadow_floor, 0.0f, 0.5f) : 0.0f;
    uint32_t bands = (opts.scope != render_light_bands_lights && opts.style_bands >= 2U)
        ? (uint32_t) locus_min(opts.style_bands, (uint8_t) 6U) : 0u;
    uint32_t scope = (opts.scope == render_light_bands_indoors) ? 1u : 0u;
    float band_soft = isfinite(opts.band_soft)
        ? locus_bound(opts.band_soft, 0.0f, 1.0f) : 0.0f;
    uint32_t soft_u8 = (uint32_t) lroundf(band_soft * 255.0f);
    uint32_t band_meta = (bands & 0xFFu) | ((scope & 0xFFu) << 8u) | ((soft_u8 & 0xFFu) << 16u);

    uint32_t desat_bits = 0u, floor_bits = 0u;
    static_assert(sizeof(desat_bits) == sizeof(shadow_desat));
    memcpy(&desat_bits, &shadow_desat, sizeof(desat_bits));
    memcpy(&floor_bits, &shadow_floor, sizeof(floor_bits));

    // Keep aux1.xy = (1.0, 0.0) since quad.vert applies aux1.xy as (cos_a, sin_a)
    // vertex rotation; pack shadow grading floats into unused meta.xy bitfields.
    *out_box = box;
    *out_hdr = (struct gpu_quad) {
        .rect = { (float) box.x0, (float) box.y0, 1.0f / bw, 1.0f / bh },
        .aux1 = { 1.0f, 0.0f, exposure, knee },
        .meta = { desat_bits, floor_bits, render_quad_tex, band_meta },
    };
    return true;
}

void render_light_composite(
        render_layer layer,
        const struct render_light *rl,
        const struct render_target *albedo,
        struct rect dst,
        struct render_light_composite_opts opts)
{
    assert(rl);
    assert(albedo);
    assert(!render_target_is_active(albedo));

    struct bbox box = {0};
    struct gpu_quad hdr_quad = {0};
    if (!light_composite_begin(layer, dst, opts, &box, &hdr_quad)) return;

    struct pt center = bbox_center(box);
    struct pt half = bbox_half(box);
    constexpr uint32_t tile_layer_direct = 0xFFFFFFFEU;
    struct gpu_quad q = {
        .rect = { (float) center.x, (float) center.y, (float) half.x, (float) half.y },
        .aux0 = { 0.0f, 1.0f, 1.0f, 0.0f },
        .aux1 = { 1.0f, 0.0f, 0.0f, 0.0f },
        .meta = { tile_layer_direct, 0U, render_quad_tex, 0U },
    };
    render_push_light_composite(
            layer,
            (GLuint) render_target_tex(albedo),
            0U,
            (GLuint) render_light_tex(rl),
            &hdr_quad,
            &q,
            1U);
}
