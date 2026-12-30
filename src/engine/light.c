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
};
static_assert(sizeof(struct light_height_vert) == 16);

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
    } cache;

    arr(struct render_light_wall) walls;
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
        uint32_t static_cnt;
        uint32_t dyn_cnt;
    } gpu;

    struct
    {
        arr(struct light_height_vert) verts;
        arr(uint32_t) elems;
    } h_mesh;
    struct mesh scratch;

    struct
    {
        GLuint tex, fbo, mip_fbo;
        GLsizei levels;
    } height;

    struct { GLuint tex, fbo; } ao, accum, static_lm;
    struct
    {
        struct { GLuint tex, fbo; } scratch, out;
    } denoise;
    size_t vram_tex_bytes;

    struct
    {
        struct { GLuint id; size_t cap; } walls, wall_idx, lights;
    } ssbo;

    struct
    {
        GLuint vao;
        struct { GLuint id; size_t cap; } vbo, ebo;
    } hgeom;

    // OpenGL 4.5 Core requires a non-zero VAO bound even for VBO-less gl_VertexID / SSBO draws.
    GLuint fs_vao;

    struct
    {
        struct { GLint pad_rect, mode, params; } height;
        struct { GLint src_size, dst_size; } mip;
        struct { GLint light_vp, world_rect, pad_rect, ao_params, wall_count, has_objs; } ao;
        struct
        {
            GLint pass_mode, world_rect, pad_rect, flags, march_cfg;
            struct { GLint rect, h; } roof;
            struct { GLint base, vp; } light;
            struct { GLint out, in; } amb;
            struct { GLint col, dir, slice; } sun;
        } accum;
        struct
        {
            GLint light_vp, dir, world_rect, pad_rect, roof_rect, flags, radius;
        } denoise;
    } locs;
};

static void light_gl_init(struct render_light *rl);
static void light_gl_free(struct render_light *rl);
static void light_gl_init_targets(struct render_light *rl);
static void light_gl_destroy_targets(struct render_light *rl);
static void light_gl_ensure_static_lm(struct render_light *rl);
static void light_gl_upload_buf(GLuint buf, size_t *cap, const void *data, size_t bytes);
static void light_gl_clear_height(struct render_light *rl);
static void light_gl_stamp_height(
        struct render_light *rl, GLuint tex, enum light_height_mode mode,
        float height, float opacity);
static void light_gl_build_mips(struct render_light *rl);
static void light_gl_run_ao(struct render_light *rl);
static void light_gl_run_static(struct render_light *rl);
static void light_gl_copy_tex(struct render_light *rl, GLuint src_tex, GLuint dst_tex);
static void light_gl_run_dyn(struct render_light *rl);
static void light_gl_run_denoise(struct render_light *rl);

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
    arr_free(&rl->walls);
    arr_free(&rl->statics);
    arr_free(&rl->dyns);
    arr_free(&rl->gpu.walls);
    arr_free(&rl->gpu.wall_idx);
    arr_free(&rl->gpu.lights);
    arr_free(&rl->gpu.light_cookie_tex);
    arr_free(&rl->gpu.sort_idx);
    arr_free(&rl->h_mesh.verts);
    arr_free(&rl->h_mesh.elems);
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
    bool ao_changed = (next.disable_contact_ao != rl->opts.disable_contact_ao);
    bool pass_changed = (next.disable_obj_shadows != rl->opts.disable_obj_shadows ||
                         next.hard_wall_shadows != rl->opts.hard_wall_shadows ||
                         next.soft_obj_shadows != rl->opts.soft_obj_shadows ||
                         next.max_march_steps != rl->opts.max_march_steps);
    bool denoise_changed = (next.denoise_shadows != rl->opts.denoise_shadows);

    rl->opts = next;

    if (res_changed) {
        light_gl_destroy_targets(rl);
        light_gl_init_targets(rl);
        rl->cache.has_objs = false;
        light_dirty_all(rl);
        return;
    }

    if (ao_changed) rl->dirty.ao = true;
    if (ao_changed || pass_changed) light_dirty_static(rl);
    if (denoise_changed && rl->opts.denoise_shadows) rl->dirty.denoise = true;
}


// -----------------------------------------------------------------------------
// domain submission
// -----------------------------------------------------------------------------

void render_light_clear(struct render_light *rl)
{
    assert(rl);
    render_light_walls_clear(rl);
    render_light_objs_clear(rl);
    render_light_srcs_clear(rl);
    render_light_dyn_clear(rl);
}

static bool light_env_eq(
        const struct render_light_env *a, const struct render_light_env *b)
{
    return a->ambient.out.intensity == b->ambient.out.intensity
        && rgba_eq(a->ambient.out.color, b->ambient.out.color)
        && a->ambient.in.intensity == b->ambient.in.intensity
        && rgba_eq(a->ambient.in.color, b->ambient.in.color)
        && a->roof_mask == b->roof_mask
        && a->roof_gen == b->roof_gen
        && render_proj_eq(a->roof_area, b->roof_area)
        && a->roof_height == b->roof_height
        && a->sun.on == b->sun.on
        && rgba_eq(a->sun.color, b->sun.color)
        && a->sun.intensity == b->sun.intensity
        && a->sun.indoor_atten == b->sun.indoor_atten
        && a->sun.azimuth == b->sun.azimuth
        && a->sun.elevation == b->sun.elevation
        && a->sun.angular_radius == b->sun.angular_radius
        && a->ao.radius == b->ao.radius
        && a->ao.strength == b->ao.strength;
}

void render_light_set_env(struct render_light *rl, struct render_light_env env)
{
    assert(rl);
    struct render_light_env clean = light_sanitize_env(env);
    if (light_env_eq(&clean, &rl->env)) return;

    if (fabsf(clean.ao.radius - rl->env.ao.radius) > 1e-6f ||
        fabsf(clean.ao.strength - rl->env.ao.strength) > 1e-6f)
    {
        rl->dirty.ao = true;
    }

    rl->env = clean;
    light_dirty_static(rl);
}

void render_light_walls_clear(struct render_light *rl)
{
    assert(rl);
    arr_clear(&rl->walls);
    light_dirty_walls(rl);
}

void render_light_objs_clear(struct render_light *rl)
{
    assert(rl);
    light_gl_clear_height(rl);
    light_dirty_objs(rl, false);
}

static bool light_sanitize_height_op(float height, float opacity, float *out_h, float *out_op)
{
    if (!f32_is_pos(height) && !(isinf(height) && height > 0.0f)) return false;
    *out_h = locus_min(height, 65000.0f);
    *out_op = locus_bound(f32_finite_or(opacity, 0.0f), 0.0f, 1.0f);
    return true;
}

static bool light_fill_obj_quad(
        struct render_light *rl, struct render_proj dst, struct render_tex_opts tex_opts)
{
    double ox = rl->opts.world_area.x;
    double oy = rl->opts.world_area.y;
    double x0 = dst.x - ox;
    double y0 = dst.y - oy;
    double x1 = x0 + dst.w;
    double y1 = y0 + dst.h;

    struct pt corners[4] = {
        make_pt(x0, y0), make_pt(x1, y0), make_pt(x1, y1), make_pt(x0, y1),
    };

    float cos_a = 1.0f, sin_a = 0.0f;
    if (render_angle(tex_opts.angle, &cos_a, &sin_a)) {
        struct pt pivot = tex_opts.has_pivot
            ? make_pt((double) tex_opts.pivot.x - ox, (double) tex_opts.pivot.y - oy)
            : make_pt(0.5 * (x0 + x1), 0.5 * (y0 + y1));
        if (pt_finite(pivot)) {
            for (size_t i = 0; i < 4; ++i)
                corners[i] = pt_rot_around(corners[i], pivot, cos_a, sin_a);
        }
    }

    struct uv uv = uv_is_nil(tex_opts.uv) ? uv_top_down() : tex_opts.uv;
    if (!f64_all_finite(uv.u0, uv.v0, uv.u1, uv.v1)) return false;
    if (tex_opts.flip_x) uv.u0 = locus_xchg(&uv.u1, uv.u0);
    if (tex_opts.flip_y) uv.v0 = locus_xchg(&uv.v1, uv.v0);

    float u[4] = { uv.u0, uv.u1, uv.u1, uv.u0 };
    float v[4] = { uv.v0, uv.v0, uv.v1, uv.v1 };
    struct light_height_vert verts[4] = {0};
    for (size_t i = 0; i < 4; ++i) {
        float fx = (float) corners[i].x;
        float fy = (float) corners[i].y;
        if (!f64_all_finite(fx, fy)) return false;
        verts[i] = (struct light_height_vert) { .pos = { fx, fy }, .uv = { u[i], v[i] } };
    }

    static constexpr uint32_t quad_idx[6] = { 0, 1, 2, 0, 2, 3 };
    arr_clear(&rl->h_mesh.verts);
    arr_clear(&rl->h_mesh.elems);
    arr_append(&rl->h_mesh.verts, verts, array_len(verts));
    arr_append(&rl->h_mesh.elems, quad_idx, array_len(quad_idx));
    return true;
}

void render_light_obj_tex(
        struct render_light *rl,
        uint32_t tex,
        struct render_proj dst,
        struct render_tex_opts tex_opts,
        float height,
        float opacity)
{
    assert(rl);
    assert(tex);
    if (!f64_all_finite(dst.x, dst.y) || !f64_is_pos(dst.w) || !f64_is_pos(dst.h))
        return;

    float h = 0.0f, op = 0.0f;
    if (!light_sanitize_height_op(height, opacity, &h, &op)) return;
    if (!light_fill_obj_quad(rl, dst, tex_opts)) return;

    light_gl_stamp_height(rl, (GLuint) tex, light_height_tex, h, op);
    light_dirty_objs(rl, true);
}

void render_light_obj_poly(
        struct render_light *rl, const struct poly *poly, float height, float opacity)
{
    assert(rl);
    if (!poly || !poly->rings.len) return;

    float h = 0.0f, op = 0.0f;
    if (!light_sanitize_height_op(height, opacity, &h, &op)) return;
    if (!poly_triangulate(poly, &rl->scratch)) return;

    double ox = rl->opts.world_area.x;
    double oy = rl->opts.world_area.y;

    arr_clear(&rl->h_mesh.verts);
    arr_reserve(&rl->h_mesh.verts, rl->scratch.verts.len);
    for (size_t i = 0; i < rl->scratch.verts.len; ++i) {
        const struct mesh_vert *v = &rl->scratch.verts.v[i];
        float fx = (float) (v->x - ox);
        float fy = (float) (v->y - oy);
        if (!f64_all_finite(fx, fy)) {
            arr_clear(&rl->h_mesh.verts);
            return;
        }
        arr_push(&rl->h_mesh.verts, ((struct light_height_vert) {
            .pos = { fx, fy },
            .uv = { 0.0f, 0.0f },
        }));
    }
    arr_copy(&rl->h_mesh.elems, &rl->scratch.elems);

    light_gl_stamp_height(rl, 0, light_height_poly, h, op);
    light_dirty_objs(rl, true);
}

void render_light_obj_layer(
        struct render_light *rl,
        const struct render_target *rgba_layer,
        struct render_proj dst,
        float height,
        float opacity)
{
    assert(rl);
    assert(rgba_layer);
    assert(!render_target_is_active(rgba_layer));

    if (render_proj_is_nil(dst))
        dst = render_proj_rect(render_target_area(rgba_layer));
    uint32_t tex = render_target_tex(rgba_layer);
    render_light_obj_tex(
            rl, tex, dst, (struct render_tex_opts) { .uv = uv_fbo() }, height, opacity);
}

void render_light_srcs_clear(struct render_light *rl)
{
    assert(rl);
    arr_clear(&rl->statics);
    light_dirty_static(rl);
}

void render_light_add(struct render_light *rl, struct render_light_src src)
{
    assert(rl);
    struct render_light_src clean = {0};
    if (!light_sanitize_src(src, &clean)) return;

    arr_push(&rl->statics, clean);
    light_dirty_static(rl);
}

void render_light_dyn_clear(struct render_light *rl)
{
    assert(rl);
    arr_clear(&rl->dyns);
    rl->dirty.final_pass = true;
}

void render_light_dyn_add(struct render_light *rl, struct render_light_src src)
{
    assert(rl);
    struct render_light_src clean = {0};
    if (!light_sanitize_src(src, &clean)) return;

    arr_push(&rl->dyns, clean);
    rl->dirty.final_pass = true;
}


// -----------------------------------------------------------------------------
// solve & composite
// -----------------------------------------------------------------------------

static void light_solve_final(struct render_light *rl)
{
    if (!rl->dirty.final_pass) return;

    if (rl->gpu.dyn_cnt) {
        light_gl_ensure_static_lm(rl);
        if (rl->cache.static_valid) {
            light_gl_copy_tex(rl, rl->static_lm.tex, rl->accum.tex);
        }
        else {
            light_gl_copy_tex(rl, rl->accum.tex, rl->static_lm.tex);
            rl->cache.static_valid = true;
        }
        light_gl_run_dyn(rl);
        rl->cache.lightmap_is_static = false;
        rl->dirty.denoise = true;
    }
    else if (!rl->cache.lightmap_is_static) {
        assert(rl->cache.static_valid);
        light_gl_copy_tex(rl, rl->static_lm.tex, rl->accum.tex);
        rl->cache.lightmap_is_static = true;
        rl->dirty.denoise = true;
    }
    rl->dirty.final_pass = false;
}

void render_light_solve(struct render_light *rl)
{
    assert(rl);
    bool need_denoise = rl->opts.denoise_shadows && rl->dirty.denoise;
    if (!rl->dirty.walls && !rl->dirty.mips && !rl->dirty.ao &&
        !rl->dirty.static_pass && !rl->dirty.final_pass && !need_denoise)
    {
        engine_perf_count_light_scene(
                (uint32_t) rl->gpu.walls.len, (uint32_t) rl->gpu.wall_idx.len,
                rl->gpu.static_cnt, rl->gpu.dyn_cnt);
        return;
    }

    if (rl->dirty.walls) {
        light_pack_walls(rl);
        light_gl_upload_buf(
                rl->ssbo.walls.id, &rl->ssbo.walls.cap,
                rl->gpu.walls.v, rl->gpu.walls.len * sizeof(rl->gpu.walls.v[0]));
        engine_perf_count_light_domain(engine_perf_light_walls);
        rl->dirty.walls = false;
    }

    if (rl->dirty.mips && !rl->opts.disable_obj_shadows && rl->cache.has_objs) {
        light_gl_build_mips(rl);
        rl->dirty.mips = false;
    }
    else if (!rl->cache.has_objs) {
        rl->dirty.mips = false;
    }

    if (rl->dirty.ao) {
        light_gl_run_ao(rl);
        rl->dirty.ao = false;
    }

    if (rl->dirty.static_pass || rl->dirty.final_pass) {
        light_cull_and_pack_all(rl);
        light_gl_upload_buf(
                rl->ssbo.wall_idx.id, &rl->ssbo.wall_idx.cap,
                rl->gpu.wall_idx.v, rl->gpu.wall_idx.len * sizeof(rl->gpu.wall_idx.v[0]));
        light_gl_upload_buf(
                rl->ssbo.lights.id, &rl->ssbo.lights.cap,
                rl->gpu.lights.v, rl->gpu.lights.len * sizeof(rl->gpu.lights.v[0]));
    }

    if (rl->dirty.static_pass) {
        light_gl_run_static(rl);
        rl->dirty.static_pass = false;
        rl->cache.lightmap_is_static = true;
        rl->cache.static_valid = false;
        rl->dirty.denoise = true;
    }

    light_solve_final(rl);

    if (rl->opts.denoise_shadows && rl->dirty.denoise) {
        light_gl_run_denoise(rl);
        rl->dirty.denoise = false;
    }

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
    struct pt center = bbox_center(box);
    struct pt half = bbox_half(box);

    float exposure = f32_pos_or(opts.exposure, 1.0f);
    float knee = f32_is_pos(opts.shoulder_knee)
        ? locus_min(opts.shoulder_knee, 1.0f)
        : 0.80f;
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
    struct uv uv = uv_fbo();

    // Keep aux1.xy = (1.0, 0.0) since quad.vert applies aux1.xy as (cos_a, sin_a)
    // vertex rotation; pack shadow grading floats into unused meta.xy bitfields.
    struct gpu_quad q = {
        .rect = { (float) center.x, (float) center.y, (float) half.x, (float) half.y },
        .aux0 = { uv.u0, uv.v0, uv.u1, uv.v1 },
        .aux1 = { 1.0f, 0.0f, exposure, knee },
        .meta = { desat_bits, floor_bits, render_quad_tex, band_meta },
    };
    render_push_quad_ex(
            layer, render_cmd_light_composite, render_blend_over,
            (GLuint) render_target_tex(albedo), (GLuint) render_light_tex(rl), &q);
}
