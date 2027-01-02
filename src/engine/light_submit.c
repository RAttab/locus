/* light_submit.c
   Rémi Attab (remi.attab@gmail.com), 06 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Parameter sanitization and domain submission APIs for 2D lighting
// (environment, walls, batched Pass 1 object heights, static/dynamic local
// light sources). See algos/lighting.html.


// -----------------------------------------------------------------------------
// sanitization
// -----------------------------------------------------------------------------

constexpr double light_min_wall_len2 = 1e-10;

static struct render_light_opts light_sanitize_opts(struct render_light_opts opts)
{
    assert(opts.viewport.w > 0 && opts.viewport.h > 0);
    assert(opts.viewport.w <= INT32_MAX && opts.viewport.h <= INT32_MAX);

    if (render_proj_is_nil(opts.world_area))
        opts.world_area = make_render_proj(0.0, 0.0, (double) opts.viewport.w, (double) opts.viewport.h);
    assert(f64_all_finite(opts.world_area.x, opts.world_area.y));
    assert(f64_is_pos(opts.world_area.w) && f64_is_pos(opts.world_area.h));
    assert(f32_is_pos((float) opts.world_area.w) && f32_is_pos((float) opts.world_area.h));

    opts.scale = locus_bound(f32_pos_or(opts.scale, 1.0f), 0.05f, 2.0f);
    opts.overscan = f32_pos_or(opts.overscan, 0.0f);
    opts.alpha_cut = locus_bound(f32_pos_or(opts.alpha_cut, 0.2f), 1e-4f, 1.0f);
    opts.max_march_steps = opts.max_march_steps ? opts.max_march_steps : 64;
    opts.roof_sun_taps = opts.roof_sun_taps ? locus_min(opts.roof_sun_taps, (uint8_t) 64U) : 32U;
    opts.max_transit_steps = opts.max_transit_steps ? locus_min(opts.max_transit_steps, (uint8_t) 128U) : 128U;
    opts.noise_offset.x = f32_finite_or(opts.noise_offset.x, 0.0f);
    opts.noise_offset.y = f32_finite_or(opts.noise_offset.y, 0.0f);
    return opts;
}

static float light_sanitize_amb_intensity(float v)
{
    return (isfinite(v) && v > 0.0f) ? v : 0.0f;
}

static struct render_light_env light_sanitize_env(struct render_light_env env)
{
    env.ambient.out.intensity = light_sanitize_amb_intensity(env.ambient.out.intensity);
    env.ambient.in.intensity = light_sanitize_amb_intensity(env.ambient.in.intensity);
    if (env.roof_mask) {
        if (render_proj_is_nil(env.roof_area))
            env.roof_area = render_proj_rect(render_target_area(env.roof_mask));
        assert(f64_all_finite(env.roof_area.x, env.roof_area.y));
        assert(f64_is_pos(env.roof_area.w) && f64_is_pos(env.roof_area.h));
        assert(f32_is_pos((float) env.roof_area.w) && f32_is_pos((float) env.roof_area.h));
    }
    env.roof_height = (isfinite(env.roof_height) && env.roof_height > 0.0f)
        ? locus_min(env.roof_height, 65000.0f) : 0.0f;
    env.sun.intensity = (isfinite(env.sun.intensity) && env.sun.intensity > 0.0f)
        ? env.sun.intensity : 0.0f;
    env.sun.indoor_atten = isfinite(env.sun.indoor_atten)
        ? locus_bound(env.sun.indoor_atten, 0.0f, 1.0f) : 0.0f;
    env.sun.azimuth = f32_finite_or(env.sun.azimuth, 0.0f);
    // Clamp strictly below pi/2 because f32_pi * 0.5f rounds above pi/2 in float32 (negative tanf).
    env.sun.elevation = locus_bound(
            f32_pos_or(env.sun.elevation, f32_pi * 0.25f), 1e-3f, 1.5707f);
    env.sun.angular_radius = f32_is_pos(env.sun.angular_radius)
        ? locus_min(env.sun.angular_radius, 0.85f)
        : 0.0f;
    env.ao.radius = (isfinite(env.ao.radius) && env.ao.radius > 0.0f)
        ? locus_min(env.ao.radius, 65000.0f) : 0.0f;
    env.ao.strength = (isfinite(env.ao.strength) && env.ao.strength > 0.0f)
        ? locus_min(env.ao.strength, 1.0f) : 0.0f;
    return env;
}

static bool light_sanitize_wall(struct render_light_wall in, struct render_light_wall *out)
{
    if (!pt_finite(in.a) || !pt_finite(in.b)) return false;
    if (pt_dist2(in.a, in.b) <= light_min_wall_len2) return false;
    if (isnan(in.height)) return false;

    in.height = (in.height <= 0.0f || isinf(in.height)) ? INFINITY : in.height;
    in.opacity = f32_is_pos(in.opacity) ? locus_min(in.opacity, 1.0f) : 1.0f;
    in.bleed = f32_pos_or(in.bleed, 0.0f);
    *out = in;
    return true;
}

static bool light_sanitize_src(struct render_light_src in, struct render_light_src *out)
{
    if (!pt_finite(in.pos) || !f32_is_pos(in.radius)) return false;

    in.z = locus_min(f32_pos_or(in.z, 0.0f), 65000.0f);
    in.core_radius = (f32_is_pos(in.core_radius) && in.core_radius < in.radius)
        ? in.core_radius
        : 0.0f;
    in.source_radius = locus_min(f32_pos_or(in.source_radius, 0.0f), 65000.0f);
    in.falloff = f32_pos_or(in.falloff, 1.0f);
    in.halo_falloff = f32_pos_or(in.halo_falloff, 2.0f);
    in.angle = f32_finite_or(in.angle, 0.0f);
    in.spread = (f32_is_pos(in.spread) && in.spread < f32_pi)
        ? in.spread
        : 0.0f;
    in.cone_soft = f32_is_pos(in.cone_soft)
        ? locus_min(in.cone_soft, in.spread)
        : 0.0f;
    if (rgba_is_nil(in.edge)) in.edge = in.center;
    in.intensity = f32_pos_or(in.intensity, 1.0f);
    in.style_bands = (in.style_bands >= 2U) ? locus_min(in.style_bands, (uint8_t) 6U) : 0U;
    in.band_soft = isfinite(in.band_soft) ? locus_bound(in.band_soft, 0.0f, 1.0f) : 0.0f;
    if (in.cookie.tex) {
        if (uv_is_nil(in.cookie.uv)) in.cookie.uv = uv_top_down();
        if (!f64_all_finite(in.cookie.uv.u0, in.cookie.uv.v0, in.cookie.uv.u1, in.cookie.uv.v1))
            return false;
    }
    else {
        in.cookie.uv = uv_nil();
    }
    *out = in;
    return true;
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
    uint64_t roof_id = render_target_id(clean.roof_mask);
    uint64_t roof_rt_gen = render_target_gen(clean.roof_mask);
    if (light_env_eq(&clean, &rl->env) &&
        roof_id == rl->cache.roof.id &&
        roof_rt_gen == rl->cache.roof.rt_gen)
    {
        return;
    }

    if (fabsf(clean.ao.radius - rl->env.ao.radius) > 1e-6f ||
        fabsf(clean.ao.strength - rl->env.ao.strength) > 1e-6f)
    {
        rl->dirty.ao = true;
    }
    if (clean.roof_mask != rl->env.roof_mask || clean.roof_gen != rl->env.roof_gen ||
        roof_id != rl->cache.roof.id || roof_rt_gen != rl->cache.roof.rt_gen)
    {
        rl->dirty.roof_mip = true;
    }

    rl->env = clean;
    rl->cache.roof.id = roof_id;
    rl->cache.roof.rt_gen = roof_rt_gen;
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
    arr_clear(&rl->h_batch.verts);
    arr_clear(&rl->h_batch.elems);
    arr_clear(&rl->h_batch.cmds);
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

static void light_batch_push_cmd(struct render_light *rl, GLuint tex, uint32_t elem_off, uint32_t cnt)
{
    if (!cnt) return;
    struct light_height_cmd *last = arr_last(&rl->h_batch.cmds);
    if (last && last->tex == tex) {
        last->cnt += cnt;
        return;
    }
    arr_push(&rl->h_batch.cmds, ((struct light_height_cmd) {
        .tex = tex,
        .off = elem_off,
        .cnt = cnt,
    }));
}

static bool light_batch_obj_quad(
        struct render_light *rl, GLuint tex, struct render_proj dst,
        struct render_tex_opts tex_opts, float height, float opacity)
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
            for (size_t i = 0; i < array_len(corners); ++i)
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
    for (size_t i = 0; i < array_len(verts); ++i) {
        float fx = (float) corners[i].x;
        float fy = (float) corners[i].y;
        if (!f64_all_finite(fx, fy)) return false;
        verts[i] = (struct light_height_vert) {
            .pos = { fx, fy },
            .uv = { u[i], v[i] },
            .h_op = { height, opacity },
            .mode = light_height_tex,
        };
    }

    static constexpr uint32_t quad_idx[6] = { 0, 1, 2, 0, 2, 3 };
    uint32_t base_v = (uint32_t) rl->h_batch.verts.len;
    uint32_t elem_off = (uint32_t) rl->h_batch.elems.len;
    arr_append(&rl->h_batch.verts, verts, array_len(verts));
    for (size_t i = 0; i < array_len(quad_idx); ++i)
        arr_push(&rl->h_batch.elems, base_v + quad_idx[i]);
    light_batch_push_cmd(rl, tex, elem_off, (uint32_t) array_len(quad_idx));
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
    if (!light_batch_obj_quad(rl, (GLuint) tex, dst, tex_opts, h, op)) return;

    light_dirty_objs(rl, true);
}

void render_light_obj_poly(
        struct render_light *rl, const struct poly *poly, float height, float opacity)
{
    assert(rl);
    if (!poly || !poly->rings.len) return;

    float h = 0.0f, op = 0.0f;
    if (!light_sanitize_height_op(height, opacity, &h, &op)) return;
    if (!poly_triangulate(poly, &rl->scratch) ||
        !rl->scratch.verts.len || !rl->scratch.elems.len)
    {
        return;
    }

    double ox = rl->opts.world_area.x;
    double oy = rl->opts.world_area.y;

    uint32_t base_v = (uint32_t) rl->h_batch.verts.len;
    arr_reserve(&rl->h_batch.verts, base_v + rl->scratch.verts.len);
    for (size_t i = 0; i < rl->scratch.verts.len; ++i) {
        const struct mesh_vert *v = &rl->scratch.verts.v[i];
        float fx = (float) (v->x - ox);
        float fy = (float) (v->y - oy);
        if (!f64_all_finite(fx, fy)) {
            arr_trunc(&rl->h_batch.verts, base_v);
            return;
        }
        arr_push(&rl->h_batch.verts, ((struct light_height_vert) {
            .pos = { fx, fy },
            .uv = { 0.0f, 0.0f },
            .h_op = { h, op },
            .mode = light_height_poly,
        }));
    }

    uint32_t elem_off = (uint32_t) rl->h_batch.elems.len;
    arr_reserve(&rl->h_batch.elems, elem_off + rl->scratch.elems.len);
    for (size_t i = 0; i < rl->scratch.elems.len; ++i)
        arr_push(&rl->h_batch.elems, base_v + rl->scratch.elems.v[i]);
    light_batch_push_cmd(rl, 0, elem_off, (uint32_t) rl->scratch.elems.len);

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
    light_gl_flush_heights(rl);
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

void render_light_wall(struct render_light *rl, struct render_light_wall wall)
{
    assert(rl);
    struct render_light_wall clean = {0};
    if (!light_sanitize_wall(wall, &clean)) return;

    arr_push(&rl->walls, clean);
    light_dirty_walls(rl);
}

void render_light_wall_path(
        struct render_light *rl, const struct path *path, struct render_light_wall style)
{
    assert(rl);
    if (!path || path->pts.len < 2) return;

    for (size_t i = 0; i + 1 < path->pts.len; ++i) {
        style.a = path->pts.v[i];
        style.b = path->pts.v[i + 1];
        render_light_wall(rl, style);
    }

    if (path->closed && path->pts.len >= 3) {
        style.a = path->pts.v[path->pts.len - 1];
        style.b = path->pts.v[0];
        render_light_wall(rl, style);
    }
}

void render_light_wall_poly(
        struct render_light *rl, const struct poly *poly, struct render_light_wall style)
{
    assert(rl);
    if (!poly || !poly->rings.len) return;

    for (size_t r = 0; r < poly->rings.len; ++r) {
        struct poly_ring ring = poly->rings.v[r];
        if (ring.len < 2) continue;

        for (uint32_t i = 0; i < ring.len; ++i) {
            uint32_t j = (i + 1) % ring.len;
            style.a = poly->verts.v[ring.off + i];
            style.b = poly->verts.v[ring.off + j];
            render_light_wall(rl, style);
        }
    }
}
