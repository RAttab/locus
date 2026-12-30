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
    if (env.roof_mask && !render_proj_is_nil(env.roof_area)) {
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
// wall submission
// -----------------------------------------------------------------------------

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


// -----------------------------------------------------------------------------
// cpu culling & std430 packing
// -----------------------------------------------------------------------------

static double light_pt_seg_dist2(struct pt p, struct pt a, struct pt b)
{
    struct pt ab = pt_sub(b, a);
    double len2 = pt_len2(ab);
    double t = len2 > 0.0
        ? locus_bound(pt_dot(pt_sub(p, a), ab) / len2, 0.0, 1.0)
        : 0.0;
    return pt_dist2(p, pt_madd(a, ab, t));
}

static int light_cmp_u32(const void *a, const void *b)
{
    uint32_t ia = *(const uint32_t *) a;
    uint32_t ib = *(const uint32_t *) b;
    return (ia < ib) ? -1 : (ia > ib ? 1 : 0);
}

static void light_sort_u32_slice(uint32_t *v, size_t n)
{
    if (n <= 32) {
        for (size_t i = 1; i < n; ++i) {
            uint32_t key = v[i];
            size_t j = i;
            while (j > 0 && v[j - 1] > key) {
                v[j] = v[j - 1];
                --j;
            }
            v[j] = key;
        }
        return;
    }
    qsort(v, n, sizeof(v[0]), light_cmp_u32);
}

static void light_wall_grid_build(struct render_light *rl)
{
    rl->wall_grid.active = false;
    size_t n = rl->gpu.walls.len;
    if (n <= 64) return;

    uint32_t cell_cnt[256] = {0};
    double inv_cw = 16.0 / rl->opts.world_area.w;
    double inv_ch = 16.0 / rl->opts.world_area.h;

    for (size_t i = 0; i < n; ++i) {
        const struct gpu_wall *w = &rl->gpu.walls.v[i];
        int cx0 = locus_bound((int) floor(fmin((double) w->ab[0], (double) w->ab[2]) * inv_cw), 0, 15);
        int cy0 = locus_bound((int) floor(fmin((double) w->ab[1], (double) w->ab[3]) * inv_ch), 0, 15);
        int cx1 = locus_bound((int) floor(fmax((double) w->ab[0], (double) w->ab[2]) * inv_cw), 0, 15);
        int cy1 = locus_bound((int) floor(fmax((double) w->ab[1], (double) w->ab[3]) * inv_ch), 0, 15);
        for (int cy = cy0; cy <= cy1; ++cy) {
            for (int cx = cx0; cx <= cx1; ++cx)
                cell_cnt[cy * 16 + cx]++;
        }
    }

    uint32_t total = 0;
    uint32_t cell_write[256] = {0};
    for (uint32_t c = 0; c < 256u; ++c) {
        rl->wall_grid.cell[c].off = total;
        rl->wall_grid.cell[c].cnt = cell_cnt[c];
        cell_write[c] = total;
        total += cell_cnt[c];
    }

    arr_resize(&rl->wall_grid.idx, total);
    for (size_t i = 0; i < n; ++i) {
        const struct gpu_wall *w = &rl->gpu.walls.v[i];
        int cx0 = locus_bound((int) floor(fmin((double) w->ab[0], (double) w->ab[2]) * inv_cw), 0, 15);
        int cy0 = locus_bound((int) floor(fmin((double) w->ab[1], (double) w->ab[3]) * inv_ch), 0, 15);
        int cx1 = locus_bound((int) floor(fmax((double) w->ab[0], (double) w->ab[2]) * inv_cw), 0, 15);
        int cy1 = locus_bound((int) floor(fmax((double) w->ab[1], (double) w->ab[3]) * inv_ch), 0, 15);
        for (int cy = cy0; cy <= cy1; ++cy) {
            for (int cx = cx0; cx <= cx1; ++cx)
                rl->wall_grid.idx.v[cell_write[cy * 16 + cx]++] = (uint32_t) i;
        }
    }

    if (rl->wall_grid.seen.stamp.len < n) {
        arr_resize(&rl->wall_grid.seen.stamp, n);
        memset(rl->wall_grid.seen.stamp.v, 0,
               rl->wall_grid.seen.stamp.len * sizeof(rl->wall_grid.seen.stamp.v[0]));
        rl->wall_grid.seen.gen = 0;
    }
    rl->wall_grid.active = true;
}

static void light_pack_walls(struct render_light *rl)
{
    arr_clear(&rl->gpu.walls);
    double ox = rl->opts.world_area.x;
    double oy = rl->opts.world_area.y;

    for (size_t i = 0; i < rl->walls.len; ++i) {
        const struct render_light_wall *w = &rl->walls.v[i];
        float ax = (float) (w->a.x - ox);
        float ay = (float) (w->a.y - oy);
        float bx = (float) (w->b.x - ox);
        float by = (float) (w->b.y - oy);
        if (!f64_all_finite(ax, ay, bx, by)) continue;

        float tint[4] = {0};
        rgba_to_linear_premul(w->tint, tint);

        bool is_inf = isinf(w->height);
        arr_push(&rl->gpu.walls, ((struct gpu_wall) {
            .ab = { ax, ay, bx, by },
            .h_op_bleed = {
                is_inf ? 0.0f : w->height,
                w->opacity,
                w->bleed,
                is_inf ? (float) light_wall_flag_inf : 0.0f,
            },
            .tint = { tint[0], tint[1], tint[2], 0.0f },
        }));
    }

    light_wall_grid_build(rl);
}

static void light_cull_sun_walls(struct render_light *rl)
{
    rl->gpu.sun_walls.off = (uint32_t) rl->gpu.wall_idx.len;
    if (!rl->env.sun.on || !rl->gpu.walls.len) {
        rl->gpu.sun_walls.cnt = 0;
        return;
    }

    // Keep all walls that are not strictly downstream of the viewport away from the sun
    // and whose finite-height shadow AABB can reach world_area.
    double vx = (double) cosf(rl->env.sun.azimuth);
    double vy = (double) sinf(rl->env.sun.azimuth);
    struct pt d = make_pt(-vx, -vy);
    struct pt center = make_pt(
            0.5 * rl->opts.world_area.w, 0.5 * rl->opts.world_area.h);
    double half_diag = 0.5 * hypot(rl->opts.world_area.w, rl->opts.world_area.h);

    struct bbox world_rel = make_bbox(0.0, 0.0, rl->opts.world_area.w, rl->opts.world_area.h);
    double tan_elev = (double) tanf(rl->env.sun.elevation);
    float raw_pen = tanf(rl->env.sun.angular_radius);
    double pen_slope = (raw_pen > 1e-5f) ? (double) raw_pen : 0.0;
    double slope_min = fmax(tan_elev - pen_slope, 1e-4);

    for (size_t i = 0; i < rl->gpu.walls.len; ++i) {
        const struct gpu_wall *w = &rl->gpu.walls.v[i];
        double pa = pt_dot(pt_sub(make_pt(w->ab[0], w->ab[1]), center), d);
        double pb = pt_dot(pt_sub(make_pt(w->ab[2], w->ab[3]), center), d);
        if (locus_max(pa, pb) < -half_diag) continue;

        uint32_t flags = (uint32_t) w->h_op_bleed[3];
        if ((flags & light_wall_flag_inf) == 0u) {
            struct bbox w_box = make_bbox(
                    fmin((double) w->ab[0], (double) w->ab[2]),
                    fmin((double) w->ab[1], (double) w->ab[3]),
                    fmax((double) w->ab[0], (double) w->ab[2]),
                    fmax((double) w->ab[1], (double) w->ab[3]));
            double h_eff = fmax((double) w->h_op_bleed[0], (double) rl->env.roof_height);
            double s_max = h_eff / slope_min;
            struct bbox shadow_box = bbox_union(
                    w_box,
                    bbox_pad(bbox_shift(w_box, vx * s_max, vy * s_max),
                             s_max * pen_slope + 1e-2));
            if (!bbox_intersects(shadow_box, world_rel)) continue;
        }

        arr_push(&rl->gpu.wall_idx, (uint32_t) i);
    }

    rl->gpu.sun_walls.cnt = (uint32_t) rl->gpu.wall_idx.len - rl->gpu.sun_walls.off;
}

static void light_cull_ao_grid(struct render_light *rl)
{
    rl->gpu.ao.grid_base = 0;
    rl->gpu.ao.wall_cnt = 0;
    if (rl->opts.disable_contact_ao || !rl->gpu.walls.len ||
        rl->env.ao.radius <= 0.0f || rl->env.ao.strength <= 0.0f)
    {
        return;
    }

    double ww = rl->opts.world_area.w;
    double wh = rl->opts.world_area.h;
    double r_ao = fmax((double) rl->env.ao.radius, 1e-4);
    double pad = r_ao + fmax(1e-4, 1e-5 * fmax(ww, wh));
    double inv_cw = 16.0 / ww;
    double inv_ch = 16.0 / wh;

    arr_clear(&rl->gpu.sort_idx);
    uint32_t cell_cnt[256] = {0};

    for (size_t i = 0; i < rl->gpu.walls.len; ++i) {
        const struct gpu_wall *w = &rl->gpu.walls.v[i];
        double bx0 = fmin((double) w->ab[0], (double) w->ab[2]) - pad;
        double by0 = fmin((double) w->ab[1], (double) w->ab[3]) - pad;
        double bx1 = fmax((double) w->ab[0], (double) w->ab[2]) + pad;
        double by1 = fmax((double) w->ab[1], (double) w->ab[3]) + pad;
        if (bx1 < 0.0 || bx0 > ww || by1 < 0.0 || by0 > wh) continue;

        arr_push(&rl->gpu.sort_idx, (uint32_t) i);
        int cx0 = locus_bound((int) floor(bx0 * inv_cw), 0, 15);
        int cy0 = locus_bound((int) floor(by0 * inv_ch), 0, 15);
        int cx1 = locus_bound((int) floor(bx1 * inv_cw), 0, 15);
        int cy1 = locus_bound((int) floor(by1 * inv_ch), 0, 15);

        for (int cy = cy0; cy <= cy1; ++cy) {
            for (int cx = cx0; cx <= cx1; ++cx)
                cell_cnt[cy * 16 + cx]++;
        }
    }
    if (!rl->gpu.sort_idx.len) return;

    uint32_t base = (uint32_t) rl->gpu.wall_idx.len;
    rl->gpu.ao.grid_base = base;
    uint32_t cur = base + 512u;
    uint32_t cell_write[256] = {0};
    for (uint32_t c = 0; c < 256u; ++c) {
        cell_write[c] = cur;
        cur += cell_cnt[c];
    }

    arr_resize(&rl->gpu.wall_idx, cur);
    for (uint32_t c = 0; c < 256u; ++c) {
        rl->gpu.wall_idx.v[base + c * 2u] = cell_write[c];
        rl->gpu.wall_idx.v[base + c * 2u + 1u] = cell_cnt[c];
    }

    for (size_t i = 0; i < rl->gpu.sort_idx.len; ++i) {
        uint32_t wi = rl->gpu.sort_idx.v[i];
        const struct gpu_wall *w = &rl->gpu.walls.v[wi];
        double bx0 = fmin((double) w->ab[0], (double) w->ab[2]) - pad;
        double by0 = fmin((double) w->ab[1], (double) w->ab[3]) - pad;
        double bx1 = fmax((double) w->ab[0], (double) w->ab[2]) + pad;
        double by1 = fmax((double) w->ab[1], (double) w->ab[3]) + pad;

        int cx0 = locus_bound((int) floor(bx0 * inv_cw), 0, 15);
        int cy0 = locus_bound((int) floor(by0 * inv_ch), 0, 15);
        int cx1 = locus_bound((int) floor(bx1 * inv_cw), 0, 15);
        int cy1 = locus_bound((int) floor(by1 * inv_ch), 0, 15);

        for (int cy = cy0; cy <= cy1; ++cy) {
            for (int cx = cx0; cx <= cx1; ++cx)
                rl->gpu.wall_idx.v[cell_write[cy * 16 + cx]++] = wi;
        }
    }

    rl->gpu.ao.wall_cnt = (uint32_t) rl->gpu.sort_idx.len;
}

static void light_cull_pack_src(struct render_light *rl, const struct render_light_src *s)
{
    double ox = rl->opts.world_area.x;
    double oy = rl->opts.world_area.y;
    double lx = s->pos.x - ox;
    double ly = s->pos.y - oy;
    float fx = (float) lx;
    float fy = (float) ly;
    if (!f64_all_finite(fx, fy, s->radius)) return;

    double ww = rl->opts.world_area.w;
    double wh = rl->opts.world_area.h;

    bool visible = (lx + s->radius >= 0.0 && lx - s->radius <= ww &&
                    ly + s->radius >= 0.0 && ly - s->radius <= wh);
    if (!visible) return;

    uint32_t wall_off = (uint32_t) rl->gpu.wall_idx.len;
    if (rl->gpu.walls.len) {
        double r_cull = (double) s->radius + (double) s->source_radius;
        double r_cull2 = r_cull * r_cull;
        struct pt l_pt = make_pt(lx, ly);

        if (rl->wall_grid.active) {
            if (++rl->wall_grid.seen.gen == 0u) {
                memset(rl->wall_grid.seen.stamp.v, 0,
                       rl->wall_grid.seen.stamp.len * sizeof(rl->wall_grid.seen.stamp.v[0]));
                rl->wall_grid.seen.gen = 1u;
            }
            uint32_t gen = rl->wall_grid.seen.gen;
            double inv_cw = 16.0 / ww;
            double inv_ch = 16.0 / wh;
            int ux0 = locus_bound((int) floor((lx - r_cull) * inv_cw), 0, 15);
            int uy0 = locus_bound((int) floor((ly - r_cull) * inv_ch), 0, 15);
            int ux1 = locus_bound((int) floor((lx + r_cull) * inv_cw), 0, 15);
            int uy1 = locus_bound((int) floor((ly + r_cull) * inv_ch), 0, 15);

            for (int cy = uy0; cy <= uy1; ++cy) {
                for (int cx = ux0; cx <= ux1; ++cx) {
                    uint32_t off = rl->wall_grid.cell[cy * 16 + cx].off;
                    uint32_t cnt = rl->wall_grid.cell[cy * 16 + cx].cnt;
                    for (uint32_t k = 0; k < cnt; ++k) {
                        uint32_t wi = rl->wall_grid.idx.v[off + k];
                        if (rl->wall_grid.seen.stamp.v[wi] == gen) continue;
                        rl->wall_grid.seen.stamp.v[wi] = gen;
                        const struct gpu_wall *w = &rl->gpu.walls.v[wi];
                        double d2 = light_pt_seg_dist2(
                                l_pt, make_pt(w->ab[0], w->ab[1]), make_pt(w->ab[2], w->ab[3]));
                        if (d2 <= r_cull2)
                            arr_push(&rl->gpu.wall_idx, wi);
                    }
                }
            }
            size_t wall_cnt_sz = rl->gpu.wall_idx.len - wall_off;
            if (wall_cnt_sz > 1)
                light_sort_u32_slice(rl->gpu.wall_idx.v + wall_off, wall_cnt_sz);
        }
        else {
            for (size_t i = 0; i < rl->gpu.walls.len; ++i) {
                const struct gpu_wall *w = &rl->gpu.walls.v[i];
                double d2 = light_pt_seg_dist2(
                        l_pt, make_pt(w->ab[0], w->ab[1]), make_pt(w->ab[2], w->ab[3]));
                if (d2 <= r_cull2)
                    arr_push(&rl->gpu.wall_idx, (uint32_t) i);
            }
        }
    }
    uint32_t wall_cnt = (uint32_t) rl->gpu.wall_idx.len - wall_off;

    float c_lin[4] = {0}, e_lin[4] = {0};
    rgba_to_linear_premul(s->center, c_lin);
    rgba_to_linear_premul(s->edge, e_lin);
    float k = s->intensity;

    uint32_t soft_bits = 0u;
    static_assert(sizeof(soft_bits) == sizeof(s->band_soft));
    memcpy(&soft_bits, &s->band_soft, sizeof(soft_bits));

    arr_push(&rl->gpu.lights, ((struct gpu_light) {
        .pos_z_rs = { fx, fy, s->z, s->source_radius },
        .rad_core_k = { s->radius, s->core_radius, s->falloff, s->halo_falloff },
        .dir_spread_soft = { cosf(s->angle), sinf(s->angle), s->spread, s->cone_soft },
        .col = {
            .center = { c_lin[0] * k, c_lin[1] * k, c_lin[2] * k, 0.0f },
            .edge = { e_lin[0] * k, e_lin[1] * k, e_lin[2] * k, 0.0f },
        },
        .cookie_uv = { s->cookie.uv.u0, s->cookie.uv.v0, s->cookie.uv.u1, s->cookie.uv.v1 },
        .wall_slice = { wall_off, wall_cnt, (uint32_t) s->style_bands, soft_bits },
    }));
    arr_push(&rl->gpu.light_cookie_tex, s->cookie.tex);
}

struct light_sort_ctx
{
    const struct render_light_src *srcs;
};

static int light_cmp_cookie_idx(const void *a, const void *b, void *raw)
{
    uint32_t ia = *(const uint32_t *) a;
    uint32_t ib = *(const uint32_t *) b;
    const struct light_sort_ctx *ctx = raw;
    uint32_t ta = ctx->srcs[ia].cookie.tex;
    uint32_t tb = ctx->srcs[ib].cookie.tex;
    if (ta != tb) return (ta < tb) ? -1 : 1;
    return (ia < ib) ? -1 : (ia > ib ? 1 : 0);
}

static void light_cull_pack_list(
        struct render_light *rl, const struct render_light_src *srcs, size_t len)
{
    if (!len) return;

    arr_clear(&rl->gpu.sort_idx);
    arr_reserve(&rl->gpu.sort_idx, len);
    for (size_t i = 0; i < len; ++i)
        arr_push(&rl->gpu.sort_idx, (uint32_t) i);

    struct light_sort_ctx ctx = { .srcs = srcs };
    arr_sort_r(&rl->gpu.sort_idx, light_cmp_cookie_idx, &ctx);

    for (size_t i = 0; i < rl->gpu.sort_idx.len; ++i)
        light_cull_pack_src(rl, &srcs[rl->gpu.sort_idx.v[i]]);
}

static void light_cull_and_pack_all(struct render_light *rl)
{
    arr_clear(&rl->gpu.wall_idx);
    arr_clear(&rl->gpu.lights);
    arr_clear(&rl->gpu.light_cookie_tex);

    light_cull_sun_walls(rl);
    light_cull_pack_list(rl, rl->statics.v, rl->statics.len);
    rl->gpu.static_cnt = (uint32_t) rl->gpu.lights.len;
    light_cull_pack_list(rl, rl->dyns.v, rl->dyns.len);
    rl->gpu.dyn_cnt = (uint32_t) rl->gpu.lights.len - rl->gpu.static_cnt;
    light_cull_ao_grid(rl);
}
