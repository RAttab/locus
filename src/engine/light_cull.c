/* light_cull.c
   Rémi Attab (remi.attab@gmail.com), 06 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Parameter sanitization, path/poly wall flattening, CPU circle/sun wall culling,
// and std430 GPU buffer packing in world-area-relative coordinates.
// See algos/lighting.html (Sections 3, 6.2, 6.4).


// -----------------------------------------------------------------------------
// sanitization
// -----------------------------------------------------------------------------

static struct render_light_opts light_sanitize_opts(struct render_light_opts opts)
{
    assert(opts.viewport.w > 0 && opts.viewport.h > 0);
    assert(opts.viewport.w <= INT32_MAX && opts.viewport.h <= INT32_MAX);

    if (rect_is_nil(opts.world_area))
        opts.world_area = make_rect(0, 0, opts.viewport.w, opts.viewport.h);
    assert(opts.world_area.w > 0 && opts.world_area.h > 0);

    opts.scale = locus_bound(f32_pos_or(opts.scale, 1.0f), 0.05f, 2.0f);
    opts.overscan = (isfinite(opts.overscan) && opts.overscan > 0.0f) ? opts.overscan : 0.0f;
    opts.alpha_cut = locus_bound(f32_pos_or(opts.alpha_cut, 0.2f), 1e-4f, 1.0f);
    opts.max_march_steps = opts.max_march_steps ? opts.max_march_steps : 32;
    return opts;
}

static struct render_light_env light_sanitize_env(struct render_light_env env)
{
    env.ambient_intensity = f32_pos_or(env.ambient_intensity, 1.0f);
    env.sun_intensity = f32_pos_or(env.sun_intensity, 1.0f);
    env.sun_azimuth = f32_finite_or(env.sun_azimuth, 0.0f);
    env.sun_elevation = locus_bound(
            f32_pos_or(env.sun_elevation, 0.78539816f), 1e-3f, f32_pi * 0.5f);
    env.sun_angular_radius = (isfinite(env.sun_angular_radius) && env.sun_angular_radius > 0.0f)
        ? locus_min(env.sun_angular_radius, 0.5f)
        : 0.0f;
    env.ao_radius = f32_pos_or(env.ao_radius, 16.0f);
    env.ao_strength = f32_is_pos(env.ao_strength)
        ? locus_min(env.ao_strength, 1.0f)
        : 0.45f;
    return env;
}

static bool light_sanitize_wall(struct render_light_wall in, struct render_light_wall *out)
{
    if (!pt_finite(in.a) || !pt_finite(in.b)) return false;
    if (pt_dist2(in.a, in.b) <= 1e-10) return false;
    if (isnan(in.height)) return false;

    in.height = (in.height <= 0.0f || isinf(in.height)) ? INFINITY : in.height;
    in.opacity = (isfinite(in.opacity) && in.opacity > 0.0f)
        ? locus_min(in.opacity, 1.0f)
        : 1.0f;
    in.bleed = (isfinite(in.bleed) && in.bleed > 0.0f) ? in.bleed : 0.0f;
    *out = in;
    return true;
}

static bool light_sanitize_src(struct render_light_src in, struct render_light_src *out)
{
    if (!pt_finite(in.pos) || !f32_is_pos(in.radius)) return false;

    in.z = (isfinite(in.z) && in.z > 0.0f) ? in.z : 0.0f;
    in.core_radius = (f32_is_pos(in.core_radius) && in.core_radius < in.radius)
        ? in.core_radius
        : 0.0f;
    in.source_radius = (isfinite(in.source_radius) && in.source_radius > 0.0f)
        ? in.source_radius
        : 0.0f;
    in.falloff = f32_pos_or(in.falloff, 1.0f);
    in.halo_falloff = f32_pos_or(in.halo_falloff, 2.0f);
    in.angle = f32_finite_or(in.angle, 0.0f);
    in.spread = (isfinite(in.spread) && in.spread > 0.0f && in.spread < f32_pi)
        ? in.spread
        : 0.0f;
    in.cone_soft = (isfinite(in.cone_soft) && in.cone_soft > 0.0f)
        ? locus_min(in.cone_soft, in.spread)
        : 0.0f;
    if (rgba_is_nil(in.edge)) in.edge = in.center;
    in.intensity = f32_pos_or(in.intensity, 1.0f);
    *out = in;
    return true;
}


// -----------------------------------------------------------------------------
// wall submission
// -----------------------------------------------------------------------------

void render_light_wall(struct render_light *rl, struct render_light_wall wall)
{
    assert(rl);
    struct render_light_wall clean = {0};
    if (!light_sanitize_wall(wall, &clean)) return;

    arr_push(&rl->walls, clean);
    rl->dirty.walls = true;
    rl->dirty.ao = true;
    rl->dirty.static_pass = true;
    rl->dirty.final_pass = true;
    rl->cache.static_valid = false;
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


// -----------------------------------------------------------------------------
// cpu culling & std430 packing
// -----------------------------------------------------------------------------

static double light_pt_seg_dist2(
        double px, double py, double ax, double ay, double bx, double by)
{
    double abx = bx - ax;
    double aby = by - ay;
    double len2 = abx * abx + aby * aby;
    double t = len2 > 0.0
        ? locus_bound(((px - ax) * abx + (py - ay) * aby) / len2, 0.0, 1.0)
        : 0.0;
    double dx = px - (ax + abx * t);
    double dy = py - (ay + aby * t);
    return dx * dx + dy * dy;
}

static void light_pack_walls(struct render_light *rl)
{
    arr_clear(&rl->gpu_walls);
    double ox = (double) rl->opts.world_area.x;
    double oy = (double) rl->opts.world_area.y;

    for (size_t i = 0; i < rl->walls.len; ++i) {
        const struct render_light_wall *w = &rl->walls.v[i];
        float tint[4] = {0};
        rgba_to_linear_premul(w->tint, tint);

        bool is_inf = isinf(w->height);
        arr_push(&rl->gpu_walls, ((struct gpu_wall) {
            .ab = {
                (float) (w->a.x - ox), (float) (w->a.y - oy),
                (float) (w->b.x - ox), (float) (w->b.y - oy),
            },
            .h_op_bleed = {
                is_inf ? 0.0f : w->height,
                w->opacity,
                w->bleed,
                is_inf ? (float) light_wall_flag_inf : 0.0f,
            },
            .tint = { tint[0], tint[1], tint[2], 0.0f },
        }));
    }
}

static void light_cull_sun_walls(struct render_light *rl)
{
    rl->sun_wall_off = (uint32_t) rl->gpu_wall_idx.len;
    if (!rl->env.has_sun || !rl->gpu_walls.len) {
        rl->sun_wall_cnt = 0;
        return;
    }

    // Keep all walls that are not strictly downstream of the viewport away from the sun.
    double dx = -(double) cosf(rl->env.sun_azimuth);
    double dy = -(double) sinf(rl->env.sun_azimuth);
    double cx = 0.5 * (double) rl->opts.world_area.w;
    double cy = 0.5 * (double) rl->opts.world_area.h;
    double half_diag = 0.5 * hypot((double) rl->opts.world_area.w, (double) rl->opts.world_area.h);

    for (size_t i = 0; i < rl->gpu_walls.len; ++i) {
        const struct gpu_wall *w = &rl->gpu_walls.v[i];
        double pa = ((double) w->ab[0] - cx) * dx + ((double) w->ab[1] - cy) * dy;
        double pb = ((double) w->ab[2] - cx) * dx + ((double) w->ab[3] - cy) * dy;
        if (locus_max(pa, pb) < -half_diag) continue;
        arr_push(&rl->gpu_wall_idx, (uint32_t) i);
    }

    rl->sun_wall_cnt = (uint32_t) rl->gpu_wall_idx.len - rl->sun_wall_off;
}

static void light_cull_pack_src(struct render_light *rl, const struct render_light_src *s)
{
    double ox = (double) rl->opts.world_area.x;
    double oy = (double) rl->opts.world_area.y;
    double lx = s->pos.x - ox;
    double ly = s->pos.y - oy;
    double ww = (double) rl->opts.world_area.w;
    double wh = (double) rl->opts.world_area.h;

    uint32_t wall_off = (uint32_t) rl->gpu_wall_idx.len;
    bool visible = (lx + s->radius >= 0.0 && lx - s->radius <= ww &&
                    ly + s->radius >= 0.0 && ly - s->radius <= wh);

    if (visible && rl->gpu_walls.len) {
        double r_cull = (double) s->radius + (double) s->source_radius;
        double r_cull2 = r_cull * r_cull;
        for (size_t i = 0; i < rl->gpu_walls.len; ++i) {
            const struct gpu_wall *w = &rl->gpu_walls.v[i];
            double d2 = light_pt_seg_dist2(
                    lx, ly, w->ab[0], w->ab[1], w->ab[2], w->ab[3]);
            if (d2 <= r_cull2)
                arr_push(&rl->gpu_wall_idx, (uint32_t) i);
        }
    }
    uint32_t wall_cnt = (uint32_t) rl->gpu_wall_idx.len - wall_off;

    float c_lin[4] = {0}, e_lin[4] = {0};
    rgba_to_linear_premul(s->center, c_lin);
    rgba_to_linear_premul(s->edge, e_lin);
    float k = s->intensity;

    arr_push(&rl->gpu_lights, ((struct gpu_light) {
        .pos_z_rs = { (float) lx, (float) ly, s->z, s->source_radius },
        .rad_core_k = { s->radius, s->core_radius, s->falloff, s->halo_falloff },
        .dir_spread_soft = { cosf(s->angle), sinf(s->angle), s->spread, s->cone_soft },
        .col_center = { c_lin[0] * k, c_lin[1] * k, c_lin[2] * k, 0.0f },
        .col_edge = { e_lin[0] * k, e_lin[1] * k, e_lin[2] * k, 0.0f },
        .wall_slice = { wall_off, wall_cnt, 0u, 0u },
    }));
}

static void light_cull_and_pack_all(struct render_light *rl)
{
    arr_clear(&rl->gpu_wall_idx);
    arr_clear(&rl->gpu_lights);

    light_cull_sun_walls(rl);
    for (size_t i = 0; i < rl->statics.len; ++i)
        light_cull_pack_src(rl, &rl->statics.v[i]);
    for (size_t i = 0; i < rl->dyns.len; ++i)
        light_cull_pack_src(rl, &rl->dyns.v[i]);
}
