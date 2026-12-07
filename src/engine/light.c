/* light.c
   Rémi Attab (remi.attab@gmail.com), 06 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Public lifecycle, height stamping, dirty-flag solve orchestration, and Pass 4
// HDR compositing for 2D lighting. See algos/lighting.html (Section 6.2).


// -----------------------------------------------------------------------------
// lifecycle
// -----------------------------------------------------------------------------

static void light_dirty_all(struct render_light *rl)
{
    rl->dirty.walls = true;
    rl->dirty.mips = true;
    rl->dirty.ao = true;
    rl->dirty.static_pass = true;
    rl->dirty.final_pass = true;
    rl->cache.static_valid = false;
    rl->cache.lightmap_is_static = false;
}

void render_light_free(struct render_light *rl)
{
    if (!rl) return;

    light_gl_free(rl);
    arr_free(&rl->walls);
    arr_free(&rl->statics);
    arr_free(&rl->dyns);
    arr_free(&rl->gpu_walls);
    arr_free(&rl->gpu_wall_idx);
    arr_free(&rl->gpu_lights);
    arr_free(&rl->h_verts);
    arr_free(&rl->h_elems);
    mesh_free(&rl->scratch);
    mem_free(rl);
}

struct render_light *render_light_alloc(struct render_light_opts opts)
{
    assert(engine_has_gl());

    struct render_light *rl = mem_alloc_t(rl);
    rl->opts = light_sanitize_opts(opts);
    rl->env = light_sanitize_env((struct render_light_env) {0});
    light_gl_init(rl);
    light_dirty_all(rl);
    return rl;
}

void render_light_resize(
        struct render_light *rl, struct dim viewport, struct rect world_area)
{
    assert(rl);
    assert(viewport.w > 0 && viewport.h > 0);

    if (rect_is_nil(world_area))
        world_area = make_rect(0, 0, viewport.w, viewport.h);
    assert(world_area.w > 0 && world_area.h > 0);

    if (rl->opts.viewport.w == viewport.w &&
        rl->opts.viewport.h == viewport.h &&
        rect_eq(rl->opts.world_area, world_area))
    {
        return;
    }

    bool vp_changed = (rl->opts.viewport.w != viewport.w || rl->opts.viewport.h != viewport.h);
    bool area_dim_changed = (rl->opts.world_area.w != world_area.w || rl->opts.world_area.h != world_area.h);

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

void render_light_set_quality(struct render_light *rl, struct render_light_opts opts)
{
    assert(rl);

    struct render_light_opts next = {
        .viewport = rl->opts.viewport,
        .world_area = rl->opts.world_area,
        .scale = opts.scale,
        .overscan = opts.overscan,
        .alpha_cut = opts.alpha_cut,
        .disable_obj_shadows = opts.disable_obj_shadows,
        .disable_contact_ao = opts.disable_contact_ao,
        .hard_wall_shadows = opts.hard_wall_shadows,
        .max_march_steps = opts.max_march_steps,
    };
    next = light_sanitize_opts(next);

    bool res_changed = (fabsf(next.scale - rl->opts.scale) > 1e-6f ||
                        fabsf(next.overscan - rl->opts.overscan) > 1e-6f);
    bool ao_changed = (next.disable_contact_ao != rl->opts.disable_contact_ao);
    bool pass_changed = (next.disable_obj_shadows != rl->opts.disable_obj_shadows ||
                         next.hard_wall_shadows != rl->opts.hard_wall_shadows ||
                         next.max_march_steps != rl->opts.max_march_steps);

    rl->opts = next;

    if (res_changed) {
        light_gl_destroy_targets(rl);
        light_gl_init_targets(rl);
        rl->cache.has_objs = false;
        light_dirty_all(rl);
        return;
    }

    if (ao_changed) rl->dirty.ao = true;
    if (ao_changed || pass_changed) {
        rl->dirty.static_pass = true;
        rl->dirty.final_pass = true;
        rl->cache.static_valid = false;
    }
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

void render_light_set_env(struct render_light *rl, struct render_light_env env)
{
    assert(rl);
    struct render_light_env clean = light_sanitize_env(env);
    if (fabsf(clean.ao_radius - rl->env.ao_radius) > 1e-6f ||
        fabsf(clean.ao_strength - rl->env.ao_strength) > 1e-6f)
    {
        rl->dirty.ao = true;
    }

    rl->env = clean;
    rl->dirty.static_pass = true;
    rl->dirty.final_pass = true;
    rl->cache.static_valid = false;
}

void render_light_walls_clear(struct render_light *rl)
{
    assert(rl);
    arr_clear(&rl->walls);
    rl->dirty.walls = true;
    rl->dirty.ao = true;
    rl->dirty.static_pass = true;
    rl->dirty.final_pass = true;
    rl->cache.static_valid = false;
}

void render_light_objs_clear(struct render_light *rl)
{
    assert(rl);
    light_gl_clear_height(rl);
    rl->cache.has_objs = false;
    rl->dirty.mips = true;
    rl->dirty.ao = true;
    rl->dirty.static_pass = true;
    rl->dirty.final_pass = true;
    rl->cache.static_valid = false;
}

static bool light_sanitize_height_op(float height, float opacity, float *out_h, float *out_op)
{
    if (!f32_is_pos(height)) return false;
    *out_h = locus_min(height, 65000.0f);
    *out_op = isfinite(opacity) ? locus_bound(opacity, 0.0f, 1.0f) : 0.0f;
    return true;
}

void render_light_obj_tex(
        struct render_light *rl,
        uint32_t tex,
        struct rect dst,
        struct render_tex_opts tex_opts,
        float height,
        float opacity)
{
    assert(rl);
    assert(tex);
    if (dst.w <= 0 || dst.h <= 0) return;

    float h = 0.0f, op = 0.0f;
    if (!light_sanitize_height_op(height, opacity, &h, &op)) return;

    double ox = (double) rl->opts.world_area.x;
    double oy = (double) rl->opts.world_area.y;
    double x0 = (double) dst.x - ox;
    double y0 = (double) dst.y - oy;
    double x1 = x0 + (double) dst.w;
    double y1 = y0 + (double) dst.h;

    struct pt corners[4] = {
        make_pt(x0, y0),
        make_pt(x1, y0),
        make_pt(x1, y1),
        make_pt(x0, y1),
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
    if (!f64_all_finite(uv.u0, uv.v0, uv.u1, uv.v1)) return;
    if (tex_opts.flip_x) uv.u0 = locus_xchg(&uv.u1, uv.u0);
    if (tex_opts.flip_y) uv.v0 = locus_xchg(&uv.v1, uv.v0);

    arr_clear(&rl->h_verts);
    arr_clear(&rl->h_elems);
    arr_push(&rl->h_verts, ((struct light_height_vert) {
        .pos = { (float) corners[0].x, (float) corners[0].y }, .uv = { uv.u0, uv.v0 },
    }));
    arr_push(&rl->h_verts, ((struct light_height_vert) {
        .pos = { (float) corners[1].x, (float) corners[1].y }, .uv = { uv.u1, uv.v0 },
    }));
    arr_push(&rl->h_verts, ((struct light_height_vert) {
        .pos = { (float) corners[2].x, (float) corners[2].y }, .uv = { uv.u1, uv.v1 },
    }));
    arr_push(&rl->h_verts, ((struct light_height_vert) {
        .pos = { (float) corners[3].x, (float) corners[3].y }, .uv = { uv.u0, uv.v1 },
    }));

    static constexpr uint32_t quad_idx[6] = { 0, 1, 2, 0, 2, 3 };
    for (size_t i = 0; i < 6; ++i) arr_push(&rl->h_elems, quad_idx[i]);

    light_gl_stamp_height(rl, (GLuint) tex, 0, h, op);
    rl->cache.has_objs = true;
    rl->dirty.mips = true;
    rl->dirty.ao = true;
    rl->dirty.static_pass = true;
    rl->dirty.final_pass = true;
    rl->cache.static_valid = false;
}

void render_light_obj_poly(
        struct render_light *rl, const struct poly *poly, float height, float opacity)
{
    assert(rl);
    if (!poly || !poly->rings.len) return;

    float h = 0.0f, op = 0.0f;
    if (!light_sanitize_height_op(height, opacity, &h, &op)) return;
    if (!poly_triangulate(poly, &rl->scratch)) return;

    double ox = (double) rl->opts.world_area.x;
    double oy = (double) rl->opts.world_area.y;

    arr_clear(&rl->h_verts);
    arr_clear(&rl->h_elems);
    for (size_t i = 0; i < rl->scratch.verts.len; ++i) {
        const struct mesh_vert *v = &rl->scratch.verts.v[i];
        arr_push(&rl->h_verts, ((struct light_height_vert) {
            .pos = { (float) (v->x - ox), (float) (v->y - oy) },
            .uv = { 0.0f, 0.0f },
        }));
    }
    for (size_t i = 0; i < rl->scratch.elems.len; ++i)
        arr_push(&rl->h_elems, rl->scratch.elems.v[i]);

    light_gl_stamp_height(rl, 0, 1, h, op);
    rl->cache.has_objs = true;
    rl->dirty.mips = true;
    rl->dirty.ao = true;
    rl->dirty.static_pass = true;
    rl->dirty.final_pass = true;
    rl->cache.static_valid = false;
}

void render_light_obj_layer(
        struct render_light *rl,
        const struct render_target *rgba_layer,
        float height,
        float opacity)
{
    assert(rl);
    assert(rgba_layer);
    assert(!render_target_is_active(rgba_layer));

    struct rect dst = render_target_area(rgba_layer);
    uint32_t tex = render_target_tex(rgba_layer);
    render_light_obj_tex(
            rl, tex, dst, (struct render_tex_opts) { .uv = uv_fbo() }, height, opacity);
}

void render_light_srcs_clear(struct render_light *rl)
{
    assert(rl);
    arr_clear(&rl->statics);
    rl->dirty.static_pass = true;
    rl->dirty.final_pass = true;
    rl->cache.static_valid = false;
}

void render_light_add(struct render_light *rl, struct render_light_src src)
{
    assert(rl);
    struct render_light_src clean = {0};
    if (!light_sanitize_src(src, &clean)) return;

    arr_push(&rl->statics, clean);
    rl->dirty.static_pass = true;
    rl->dirty.final_pass = true;
    rl->cache.static_valid = false;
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

void render_light_solve(struct render_light *rl)
{
    assert(rl);
    if (!rl->dirty.walls && !rl->dirty.mips && !rl->dirty.ao &&
        !rl->dirty.static_pass && !rl->dirty.final_pass)
    {
        return;
    }

    if (rl->dirty.walls) {
        light_pack_walls(rl);
        light_gl_upload_buf(
                rl->ssbo.walls, &rl->ssbo.walls_cap,
                rl->gpu_walls.v, rl->gpu_walls.len * sizeof(rl->gpu_walls.v[0]));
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
                rl->ssbo.wall_idx, &rl->ssbo.wall_idx_cap,
                rl->gpu_wall_idx.v, rl->gpu_wall_idx.len * sizeof(rl->gpu_wall_idx.v[0]));
        light_gl_upload_buf(
                rl->ssbo.lights, &rl->ssbo.lights_cap,
                rl->gpu_lights.v, rl->gpu_lights.len * sizeof(rl->gpu_lights.v[0]));
    }

    if (rl->dirty.static_pass) {
        light_gl_run_static(rl);
        rl->dirty.static_pass = false;
        rl->cache.lightmap_is_static = true;
        rl->cache.static_valid = false;
    }

    if (rl->dirty.final_pass) {
        if (rl->dyns.len) {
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
        }
        else if (!rl->cache.lightmap_is_static) {
            assert(rl->cache.static_valid);
            light_gl_copy_tex(rl, rl->static_lm.tex, rl->accum.tex);
            rl->cache.lightmap_is_static = true;
        }
        rl->dirty.final_pass = false;
    }
}

uint32_t render_light_tex(const struct render_light *rl)
{
    assert(rl);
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

    struct render_xform xf = {0};
    if (!render_xform_init(render_proj_nil(), &xf)) return;

    struct bbox box = render_xform_rect(&xf, dst);
    struct pt center = bbox_center(box);
    struct pt half = bbox_half(box);

    float exposure = f32_pos_or(opts.exposure, 1.0f);
    float knee = f32_is_pos(opts.shoulder_knee)
        ? locus_min(opts.shoulder_knee, 1.0f)
        : 0.80f;
    struct uv uv = uv_fbo();

    struct gpu_quad q = {
        .rect = { (float) center.x, (float) center.y, (float) half.x, (float) half.y },
        .aux0 = { uv.u0, uv.v0, uv.u1, uv.v1 },
        .aux1 = { 1.0f, 0.0f, exposure, knee },
        .meta = { rgba_pack(rgba_white()), 0u, render_quad_tex, 0u },
    };
    render_push_quad_ex(
            layer, render_cmd_light_composite, render_blend_over,
            (GLuint) render_target_tex(albedo), (GLuint) rl->accum.tex, &q);
}
