/* light_oracle_test.c
   Rémi Attab (remi.attab@gmail.com), 24 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// exact 3D CPU reference raytracer oracle & GPU helpers
// -----------------------------------------------------------------------------

struct light_oracle_wall
{
    struct pt a, b;
    float height;
    float opacity;
    float tint[3]; // [linear RGB] transmittance (0 = opaque)
    bool infinite;
};

struct light_oracle_roof
{
    double x0, y0, x1, y1;
    float height;
    bool active;
};

struct light_oracle_scene
{
    const struct light_oracle_wall *walls;
    size_t walls_len;
    struct light_oracle_roof roof;
};

struct light_oracle_diff
{
    double rmse;
    int max_err;
    uint32_t max_x, max_y;
    struct rgba max_gpu, max_cpu;
    size_t compared;
    size_t over_thresh;
};

static float light_oracle_srgb_to_lin(uint8_t u)
{
    float s = (float) u / 255.0f;
    return (s <= 0.04045f) ? (s / 12.92f) : powf((s + 0.055f) / 1.055f, 2.4f);
}

static uint8_t light_oracle_lin_to_srgb(float lin)
{
    float c = locus_bound(lin, 0.0f, 1.0f);
    float s = (c <= 0.0031308f) ? (12.92f * c) : (1.055f * powf(c, 1.0f / 2.4f) - 0.055f);
    return (uint8_t) locus_bound(lroundf(s * 255.0f), 0L, 255L);
}

static bool light_oracle_in_roof(const struct light_oracle_roof *r, double x, double y)
{
    return r->active && x >= r->x0 && x <= r->x1 && y >= r->y0 && y <= r->y1;
}

static double light_oracle_seg_dist2(struct pt p, struct pt a, struct pt b)
{
    double dx = b.x - a.x, dy = b.y - a.y;
    double len2 = dx * dx + dy * dy;
    double t = (len2 > 1e-12)
        ? locus_bound(((p.x - a.x) * dx + (p.y - a.y) * dy) / len2, 0.0, 1.0) : 0.0;
    double qx = a.x + t * dx - p.x;
    double qy = a.y + t * dy - p.y;
    return qx * qx + qy * qy;
}

// Returns true if pixel p lies within `margin` of a wall segment or roof edge where
// 1-px rasterization / bilinear roof-mask AA can shift an exact step by one pixel.
static bool light_oracle_near_edge(
        const struct light_oracle_scene *sc, struct pt p, double margin)
{
    double m2 = margin * margin;
    for (size_t i = 0; i < sc->walls_len; ++i) {
        if (light_oracle_seg_dist2(p, sc->walls[i].a, sc->walls[i].b) <= m2)
            return true;
    }
    if (sc->roof.active) {
        bool near_x = (fabs(p.x - sc->roof.x0) <= margin || fabs(p.x - sc->roof.x1) <= margin)
            && p.y >= sc->roof.y0 - margin && p.y <= sc->roof.y1 + margin;
        bool near_y = (fabs(p.y - sc->roof.y0) <= margin || fabs(p.y - sc->roof.y1) <= margin)
            && p.x >= sc->roof.x0 - margin && p.x <= sc->roof.x1 + margin;
        if (near_x || near_y) return true;
    }
    return false;
}

// Intersects 2D ray p + s * dir (s in (0, max_s)) with segment [a, b].
static bool light_oracle_ray_seg(
        struct pt p, struct pt dir, double max_s, struct pt a, struct pt b, double *out_s)
{
    double ex = b.x - a.x, ey = b.y - a.y;
    double denom = dir.x * ey - dir.y * ex;
    if (fabs(denom) <= 1e-12) return false;
    double ox = a.x - p.x, oy = a.y - p.y;
    double s = (ox * ey - oy * ex) / denom;
    double u = (ox * dir.y - oy * dir.x) / denom;
    if (s <= 1e-6 || s >= max_s || u < -1e-6 || u > 1.0 + 1e-6) return false;
    *out_s = s;
    return true;
}

// Tests whether segment p + s * dir (s in [0, max_s]) intersects axis-aligned roof box.
static bool light_oracle_ray_hits_roof_vol(
        const struct light_oracle_roof *r, struct pt p, struct pt dir, double max_s)
{
    if (!r->active || max_s <= 1e-6) return false;
    double s_lo = 0.0, s_hi = max_s;
    if (fabs(dir.x) > 1e-9) {
        double t0 = (r->x0 - p.x) / dir.x;
        double t1 = (r->x1 - p.x) / dir.x;
        s_lo = locus_max(s_lo, locus_min(t0, t1));
        s_hi = locus_min(s_hi, locus_max(t0, t1));
    }
    else if (p.x < r->x0 || p.x > r->x1) {
        return false;
    }
    if (fabs(dir.y) > 1e-9) {
        double t0 = (r->y0 - p.y) / dir.y;
        double t1 = (r->y1 - p.y) / dir.y;
        s_lo = locus_max(s_lo, locus_min(t0, t1));
        s_hi = locus_min(s_hi, locus_max(t0, t1));
    }
    else if (p.y < r->y0 || p.y > r->y1) {
        return false;
    }
    return s_hi > s_lo + 1e-4;
}

// Exact 3D single-ray transmittance for a ray from (p, z=0) in horizontal unit direction
// `dir` with vertical slope `dz/ds = slope` up to horizontal distance `max_s`.
static void light_oracle_trace_ray(
        const struct light_oracle_scene *sc,
        struct pt p, struct pt dir, double slope, double max_s, bool check_roof,
        float out_rgb[3])
{
    out_rgb[0] = out_rgb[1] = out_rgb[2] = 1.0f;

    if (check_roof && sc->roof.active && sc->roof.height > 0.0f && slope > 1e-6) {
        double s_r = (double) sc->roof.height / slope;
        if (s_r < max_s && light_oracle_in_roof(&sc->roof, p.x + dir.x * s_r, p.y + dir.y * s_r)) {
            out_rgb[0] = out_rgb[1] = out_rgb[2] = 0.0f;
            return;
        }
    }

    for (size_t i = 0; i < sc->walls_len; ++i) {
        const struct light_oracle_wall *w = &sc->walls[i];
        double s_w = 0.0;
        if (!light_oracle_ray_seg(p, dir, max_s, w->a, w->b, &s_w)) continue;
        if (!w->infinite) {
            double z_hit = s_w * slope;
            if (z_hit > (double) w->height) continue;
        }
        for (int c = 0; c < 3; ++c)
            out_rgb[c] *= (1.0f - w->opacity) + w->opacity * w->tint[c];
        if (out_rgb[0] <= 1e-5f && out_rgb[1] <= 1e-5f && out_rgb[2] <= 1e-5f) {
            out_rgb[0] = out_rgb[1] = out_rgb[2] = 0.0f;
            return;
        }
    }
}

// Renders exact 3D CPU reference sun + ambient image (64x64) with 5x5 disc sampling.
static struct image light_oracle_render_sun(
        struct dim vp, const struct light_oracle_scene *sc, const struct render_light_env *env)
{
    struct image img = image_new((uint32_t) vp.w, (uint32_t) vp.h);
    double dx = -(double) cosf(env->sun.azimuth);
    double dy = -(double) sinf(env->sun.azimuth);
    double px = -dy, py = dx;
    double slope0 = (double) tanf(env->sun.elevation);
    double pen = (double) tanf(env->sun.angular_radius);
    int grid = (pen > 1e-5) ? 5 : 1;

    float amb_out[3] = {
        light_oracle_srgb_to_lin(env->ambient.out.color.r) * env->ambient.out.intensity,
        light_oracle_srgb_to_lin(env->ambient.out.color.g) * env->ambient.out.intensity,
        light_oracle_srgb_to_lin(env->ambient.out.color.b) * env->ambient.out.intensity,
    };
    float amb_in[3] = {
        light_oracle_srgb_to_lin(env->ambient.in.color.r) * env->ambient.in.intensity,
        light_oracle_srgb_to_lin(env->ambient.in.color.g) * env->ambient.in.intensity,
        light_oracle_srgb_to_lin(env->ambient.in.color.b) * env->ambient.in.intensity,
    };
    float sun_col[3] = {
        light_oracle_srgb_to_lin(env->sun.color.r) * env->sun.intensity,
        light_oracle_srgb_to_lin(env->sun.color.g) * env->sun.intensity,
        light_oracle_srgb_to_lin(env->sun.color.b) * env->sun.intensity,
    };

    for (uint32_t y = 0; y < (uint32_t) vp.h; ++y) {
        for (uint32_t x = 0; x < (uint32_t) vp.w; ++x) {
            struct pt p = make_pt((double) x + 0.5, (double) y + 0.5);
            bool in_roof = light_oracle_in_roof(&sc->roof, p.x, p.y);
            float lin[3] = {
                in_roof ? amb_in[0] : amb_out[0],
                in_roof ? amb_in[1] : amb_out[1],
                in_roof ? amb_in[2] : amb_out[2],
            };

            if (env->sun.on && env->sun.intensity > 0.0f) {
                float acc[3] = {0};
                int samples = 0;
                for (int gy = 0; gy < grid; ++gy) {
                    for (int gx = 0; gx < grid; ++gx) {
                        double u = (grid == 1) ? 0.0 : (-1.0 + 2.0 * ((double) gx + 0.5) / (double) grid);
                        double v = (grid == 1) ? 0.0 : (-1.0 + 2.0 * ((double) gy + 0.5) / (double) grid);
                        if (grid > 1 && (u * u + v * v) > 1.0) continue;

                        double rdx = dx + px * (u * pen);
                        double rdy = dy + py * (u * pen);
                        double inv = 1.0 / hypot(rdx, rdy);
                        struct pt rdir = make_pt(rdx * inv, rdy * inv);
                        double rslope = locus_max(slope0 + v * pen, 1e-4);

                        float t[3] = {0};
                        if (sc->roof.active && sc->roof.height <= 0.0f) {
                            if (in_roof) { samples++; continue; }
                            light_oracle_trace_ray(sc, p, rdir, rslope, 1e9, false, t);
                        }
                        else {
                            light_oracle_trace_ray(sc, p, rdir, rslope, 1e9, true, t);
                            float sky = 1.0f;
                            if (sc->roof.active && sc->roof.height > 0.0f) {
                                double s_r = (double) sc->roof.height / rslope;
                                bool transit = in_roof
                                    || light_oracle_ray_hits_roof_vol(&sc->roof, p, rdir, s_r);
                                if (transit) sky = 1.0f - env->sun.indoor_atten;
                            }
                            for (int c = 0; c < 3; ++c) t[c] *= sky;
                        }
                        for (int c = 0; c < 3; ++c) acc[c] += t[c];
                        samples++;
                    }
                }
                if (samples > 0) {
                    float inv_n = 1.0f / (float) samples;
                    for (int c = 0; c < 3; ++c) lin[c] += sun_col[c] * acc[c] * inv_n;
                }
            }

            *image_at(&img, x, y) = make_rgba(
                    light_oracle_lin_to_srgb(lin[0]),
                    light_oracle_lin_to_srgb(lin[1]),
                    light_oracle_lin_to_srgb(lin[2]), 255);
        }
    }
    return img;
}

// Renders exact 3D CPU reference local point/spotlight image (64x64).
static struct image light_oracle_render_local(
        struct dim vp, const struct light_oracle_scene *sc,
        const struct render_light_src *src, bool hard_walls)
{
    struct image img = image_new((uint32_t) vp.w, (uint32_t) vp.h);
    float col_c[3] = {
        light_oracle_srgb_to_lin(src->center.r) * src->intensity,
        light_oracle_srgb_to_lin(src->center.g) * src->intensity,
        light_oracle_srgb_to_lin(src->center.b) * src->intensity,
    };
    float col_e[3] = {
        light_oracle_srgb_to_lin(src->edge.r) * src->intensity,
        light_oracle_srgb_to_lin(src->edge.g) * src->intensity,
        light_oracle_srgb_to_lin(src->edge.b) * src->intensity,
    };
    float r_out = src->radius;
    float r_core = src->core_radius;
    float k_core = (src->falloff > 0.0f) ? src->falloff : 1.0f;
    float k_halo = (src->halo_falloff > 0.0f) ? src->halo_falloff : 1.0f;
    double ldx = cos((double) src->angle), ldy = sin((double) src->angle);
    int samples_1d = (!hard_walls && src->source_radius > 0.05f) ? 9 : 1;

    for (uint32_t y = 0; y < (uint32_t) vp.h; ++y) {
        for (uint32_t x = 0; x < (uint32_t) vp.w; ++x) {
            struct pt p = make_pt((double) x + 0.5, (double) y + 0.5);
            double tx = src->pos.x - p.x, ty = src->pos.y - p.y;
            double d = hypot(tx, ty);
            float lin[3] = {0};

            if (d < (double) r_out) {
                float rad[3] = {0};
                if (r_core > 0.0f) {
                    if (d <= (double) r_core) {
                        float t = powf(locus_bound(1.0f - (float) d / r_core, 0.0f, 1.0f), k_core);
                        for (int c = 0; c < 3; ++c) rad[c] = col_e[c] + (col_c[c] - col_e[c]) * t;
                    }
                    else {
                        float span = locus_max(r_out - r_core, 1e-4f);
                        float t = powf(locus_bound(1.0f - ((float) d - r_core) / span, 0.0f, 1.0f), k_halo);
                        for (int c = 0; c < 3; ++c) rad[c] = col_e[c] * t;
                    }
                }
                else {
                    float t = powf(locus_bound(1.0f - (float) d / locus_max(r_out, 1e-4f), 0.0f, 1.0f), k_core);
                    for (int c = 0; c < 3; ++c) rad[c] = col_c[c] * t;
                }

                float cone = 1.0f;
                if (src->spread > 0.0f && d > 1e-4) {
                    double dot_v = locus_bound((-tx * ldx - ty * ldy) / d, -1.0, 1.0);
                    double gamma = acos(dot_v);
                    if (src->cone_soft <= 1e-5f) {
                        cone = (gamma <= (double) src->spread) ? 1.0f : 0.0f;
                    }
                    else {
                        double lo = locus_max((double) src->spread - (double) src->cone_soft, 0.0);
                        double t = locus_bound((gamma - lo) / ((double) src->spread - lo), 0.0, 1.0);
                        cone = (float) (1.0 - t * t * (3.0 - 2.0 * t));
                    }
                }

                if (cone > 0.0f) {
                    if (d <= 1e-4) {
                        for (int c = 0; c < 3; ++c) lin[c] = rad[c] * cone;
                    }
                    else {
                        double ux = tx / d, uy = ty / d;
                        double px = -uy, py = ux;
                        float acc[3] = {0};
                        for (int k = 0; k < samples_1d; ++k) {
                            double u = (samples_1d == 1)
                                ? 0.0 : (-1.0 + 2.0 * ((double) k + 0.5) / (double) samples_1d);
                            double lx = src->pos.x + px * u * (double) src->source_radius;
                            double ly = src->pos.y + py * u * (double) src->source_radius;
                            double rx = lx - p.x, ry = ly - p.y;
                            double rd = hypot(rx, ry);
                            double slope = (double) src->z / locus_max(rd, 1e-4);
                            float t[3] = {0};
                            light_oracle_trace_ray(
                                    sc, p, make_pt(rx / rd, ry / rd), slope, rd, false, t);
                            for (int c = 0; c < 3; ++c) acc[c] += t[c];
                        }
                        float inv_n = cone / (float) samples_1d;
                        for (int c = 0; c < 3; ++c) lin[c] = rad[c] * acc[c] * inv_n;
                    }
                }
            }

            *image_at(&img, x, y) = make_rgba(
                    light_oracle_lin_to_srgb(lin[0]),
                    light_oracle_lin_to_srgb(lin[1]),
                    light_oracle_lin_to_srgb(lin[2]), 255);
        }
    }
    return img;
}

static struct render_target *light_oracle_make_albedo(struct dim vp)
{
    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = vp,
        .area = make_rect(0, 0, vp.w, vp.h),
        .scale = { 1.0f, 1.0f },
        .fmt = render_target_fmt_srgb8,
    });
    if (!expect_not_null(rt)) return nullptr;
    render_target_begin(rt, rgba_white());
    render_target_end();
    return rt;
}

static struct render_target *light_oracle_make_roof(
        struct dim vp, const struct light_oracle_roof *r)
{
    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = vp,
        .area = make_rect(0, 0, vp.w, vp.h),
        .scale = { 1.0f, 1.0f },
        .fmt = render_target_fmt_r8,
    });
    if (!expect_not_null(rt)) return nullptr;
    render_target_begin(rt, rgba_black());
    if (r->active) {
        render_layer l = render_layer_push(1);
        render_rect(l, make_rect(
                (unit) llround(r->x0), (unit) llround(r->y0),
                (unit) llround(r->x1 - r->x0), (unit) llround(r->y1 - r->y0)),
                (struct render_rect_opts) { .fill = rgba_white() });
        render_layer_pop();
    }
    render_target_end();
    return rt;
}

static void light_oracle_upload_walls(
        struct render_light *rl, const struct light_oracle_wall *walls, size_t n)
{
    render_light_walls_clear(rl);
    for (size_t i = 0; i < n; ++i) {
        const struct light_oracle_wall *w = &walls[i];
        struct rgba tint = make_rgba(
                light_oracle_lin_to_srgb(w->tint[0]),
                light_oracle_lin_to_srgb(w->tint[1]),
                light_oracle_lin_to_srgb(w->tint[2]), 255);
        render_light_wall(rl, (struct render_light_wall) {
            .a = w->a,
            .b = w->b,
            .height = w->infinite ? INFINITY : w->height,
            .opacity = w->opacity,
            .tint = tint,
        });
    }
}

static struct image light_oracle_solve_read(
        struct dim vp, struct render_light *rl, struct render_target *albedo,
        struct render_light_composite_opts comp)
{
    render_light_solve(rl);
    struct render_target *out = render_target_alloc((struct render_target_opts) {
        .viewport = vp,
        .area = make_rect(0, 0, vp.w, vp.h),
        .scale = { 1.0f, 1.0f },
        .fmt = render_target_fmt_srgb8,
    });
    if (!expect_not_null(out)) return (struct image) {0};
    render_target_begin(out, rgba_black());
    render_layer l = render_layer_push(1);
    render_light_composite(l, rl, albedo, make_rect(0, 0, vp.w, vp.h), comp);
    render_layer_pop();
    render_target_end();
    struct image img = render_target_read(out);
    render_target_free(out);
    return img;
}

static struct light_oracle_diff light_oracle_compare(
        const struct light_oracle_scene *sc,
        const struct image *gpu,
        const struct image *cpu,
        double edge_margin,
        int leak_thresh)
{
    struct light_oracle_diff d = {0};
    double sq_sum = 0.0;
    for (uint32_t y = 1; y + 1 < gpu->h; ++y) {
        for (uint32_t x = 1; x + 1 < gpu->w; ++x) {
            struct pt p = make_pt((double) x + 0.5, (double) y + 0.5);
            if (light_oracle_near_edge(sc, p, edge_margin)) continue;

            struct rgba g = *image_at((struct image *) gpu, x, y);
            struct rgba c = *image_at((struct image *) cpu, x, y);
            int er = abs((int) g.r - (int) c.r);
            int eg = abs((int) g.g - (int) c.g);
            int eb = abs((int) g.b - (int) c.b);
            int em = locus_max(er, locus_max(eg, eb));

            sq_sum += (double) (er * er + eg * eg + eb * eb) / 3.0;
            d.compared++;
            if (em > leak_thresh) d.over_thresh++;
            if (em > d.max_err) {
                d.max_err = em;
                d.max_x = x;
                d.max_y = y;
                d.max_gpu = g;
                d.max_cpu = c;
            }
        }
    }
    if (d.compared > 0) d.rmse = sqrt(sq_sum / (double) d.compared);
    return d;
}

static void light_oracle_check_diff(
        struct test_loc loc, const char *label,
        const struct light_oracle_diff *d, double max_rmse, size_t max_leaks)
{
    test_scope_push(
            loc, "%s rmse=%.2f max=%d at (%u,%u) gpu=(%u,%u,%u) cpu=(%u,%u,%u) over=%zu/%zu",
            label, d->rmse, d->max_err, d->max_x, d->max_y,
            d->max_gpu.r, d->max_gpu.g, d->max_gpu.b,
            d->max_cpu.r, d->max_cpu.g, d->max_cpu.b,
            d->over_thresh, d->compared);
    expect_gt(d->compared, 0U);
    expect_le(d->rmse, max_rmse);
    expect_le(d->over_thresh, max_leaks);
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// 1. Differential 3D CPU raytracer oracle: directional sun + roofs + walls
// -----------------------------------------------------------------------------

static void t_light_oracle_cpu_raytracer_sun(void)
{
    const struct dim vp = make_dim(64, 64);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_oracle_make_albedo(vp);
    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = make_render_proj(0.0, 0.0, 64.0, 64.0),
        .disable_contact_ao = true,
        .disable_obj_shadows = true,
    });
    require_not_null(rl);

    const struct render_light_composite_opts comp = { .shoulder_knee = 1.0f };

    // Scene A: Roofed room [16..48]^2 with north open window, south open window,
    // and cyan stained-glass west window under oblique low sun (indoor_atten = 0.0).
    const struct light_oracle_wall walls_a[] = {
        { .a = make_pt(16, 16), .b = make_pt(26, 16), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(34, 16), .b = make_pt(48, 16), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(48, 16), .b = make_pt(48, 48), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(16, 48), .b = make_pt(28, 48), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(36, 48), .b = make_pt(48, 48), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(16, 16), .b = make_pt(16, 26), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(16, 26), .b = make_pt(16, 36), .height = 14.0f, .opacity = 1.0f,
          .tint = { 0.0f, 0.85f, 1.0f } },
        { .a = make_pt(16, 36), .b = make_pt(16, 48), .height = 14.0f, .opacity = 1.0f },
    };
    const struct light_oracle_scene sc_a = {
        .walls = walls_a, .walls_len = array_len(walls_a),
        .roof = { .x0 = 16.0, .y0 = 16.0, .x1 = 48.0, .y1 = 48.0, .height = 14.0f, .active = true },
    };
    struct render_target *roof_a = light_oracle_make_roof(vp, &sc_a.roof);
    light_oracle_upload_walls(rl, sc_a.walls, sc_a.walls_len);

    struct render_light_env env = {
        .ambient = {
            .out = { .color = rgba_white(), .intensity = 0.05f },
            .in  = { .color = rgba_white(), .intensity = 0.02f },
        },
        .roof_mask = roof_a,
        .roof_area = make_render_proj(0.0, 0.0, 64.0, 64.0),
        .roof_height = sc_a.roof.height,
        .sun = {
            .on = true, .color = rgba_white(), .intensity = 0.9f,
            .azimuth = 0.58f, .elevation = 0.52f, .angular_radius = 0.04f,
            .indoor_atten = 0.0f,
        },
    };
    render_light_set_env(rl, env);
    locus_cleanup(image_free) struct image gpu_a = light_oracle_solve_read(vp, rl, albedo, comp);
    locus_cleanup(image_free) struct image cpu_a = light_oracle_render_sun(vp, &sc_a, &env);
    struct light_oracle_diff da = light_oracle_compare(&sc_a, &gpu_a, &cpu_a, 1.5, 48);
    light_oracle_check_diff(test_loc_here(), "sun_scene_a_oblique_windows", &da, 9.0, 12U);

    // Scene B: Aligned SW corner windows with indoor_atten = 1.0 (Indoor = 0):
    // must match CPU oracle with zero indoor light and zero outdoor pass-through.
    const struct light_oracle_wall walls_b[] = {
        { .a = make_pt(16, 16), .b = make_pt(48, 16), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(48, 16), .b = make_pt(48, 48), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(16, 16), .b = make_pt(16, 36), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(16, 44), .b = make_pt(16, 48), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(16, 48), .b = make_pt(22, 48), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(30, 48), .b = make_pt(48, 48), .height = 14.0f, .opacity = 1.0f },
    };
    const struct light_oracle_scene sc_b = {
        .walls = walls_b, .walls_len = array_len(walls_b),
        .roof = sc_a.roof,
    };
    light_oracle_upload_walls(rl, sc_b.walls, sc_b.walls_len);
    env.sun.azimuth = 0.62f;
    env.sun.elevation = 0.42f;
    env.sun.angular_radius = 0.03f;
    env.sun.indoor_atten = 1.0f;
    render_light_set_env(rl, env);
    locus_cleanup(image_free) struct image gpu_b = light_oracle_solve_read(vp, rl, albedo, comp);
    locus_cleanup(image_free) struct image cpu_b = light_oracle_render_sun(vp, &sc_b, &env);
    struct light_oracle_diff db = light_oracle_compare(&sc_b, &gpu_b, &cpu_b, 1.5, 48);
    light_oracle_check_diff(test_loc_here(), "sun_scene_b_corner_indoor0", &db, 8.0, 8U);

    // Scene C: Hard sun (ang = 0) on unroofed finite-height L-wall (exact hard shadows).
    const struct light_oracle_wall walls_c[] = {
        { .a = make_pt(18, 20), .b = make_pt(44, 20), .height = 10.0f, .opacity = 1.0f },
        { .a = make_pt(18, 20), .b = make_pt(18, 44), .height = 10.0f, .opacity = 1.0f },
    };
    const struct light_oracle_scene sc_c = {
        .walls = walls_c, .walls_len = array_len(walls_c),
        .roof = { .active = false },
    };
    light_oracle_upload_walls(rl, sc_c.walls, sc_c.walls_len);
    env.roof_mask = nullptr;
    env.roof_height = 0.0f;
    env.sun.azimuth = 0.72f;
    env.sun.elevation = 0.60f;
    env.sun.angular_radius = 0.0f;
    env.sun.indoor_atten = 0.0f;
    render_light_set_env(rl, env);
    locus_cleanup(image_free) struct image gpu_c = light_oracle_solve_read(vp, rl, albedo, comp);
    locus_cleanup(image_free) struct image cpu_c = light_oracle_render_sun(vp, &sc_c, &env);
    struct light_oracle_diff dc = light_oracle_compare(&sc_c, &gpu_c, &cpu_c, 1.5, 48);
    light_oracle_check_diff(test_loc_here(), "sun_scene_c_hard_lwall", &dc, 7.0, 8U);

    render_target_free(roof_a);
    render_light_free(rl);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}


// -----------------------------------------------------------------------------
// 2. Differential 3D CPU raytracer oracle: local point & spotlights
// -----------------------------------------------------------------------------

static void t_light_oracle_cpu_raytracer_local(void)
{
    const struct dim vp = make_dim(64, 64);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_oracle_make_albedo(vp);
    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = make_render_proj(0.0, 0.0, 64.0, 64.0),
        .disable_contact_ao = true,
        .disable_obj_shadows = true,
    });
    require_not_null(rl);

    // Wall partition with an open doorway [22..28] and an amber tinted window [34..42].
    const struct light_oracle_wall walls[] = {
        { .a = make_pt(30, 8),  .b = make_pt(30, 22), .height = 12.0f, .opacity = 1.0f },
        { .a = make_pt(30, 28), .b = make_pt(30, 34), .height = 12.0f, .opacity = 1.0f },
        { .a = make_pt(30, 34), .b = make_pt(30, 42), .height = 12.0f, .opacity = 0.85f,
          .tint = { 1.0f, 0.25f, 0.0f } },
        { .a = make_pt(30, 42), .b = make_pt(30, 56), .height = 12.0f, .opacity = 1.0f },
    };
    const struct light_oracle_scene sc = { .walls = walls, .walls_len = array_len(walls) };
    light_oracle_upload_walls(rl, sc.walls, sc.walls_len);

    render_light_set_env(rl, (struct render_light_env) {
        .ambient = {
            .out = { .color = rgba_black(), .intensity = 0.0f },
            .in  = { .color = rgba_black(), .intensity = 0.0f },
        },
    });
    const struct render_light_composite_opts comp = { .shoulder_knee = 1.0f };

    // Point light with soft penumbra (hard_wall_shadows = false) and finite wall height.
    const struct render_light_src pt_src = {
        .pos = make_pt(16.0, 32.0),
        .z = 8.0f,
        .radius = 44.0f,
        .core_radius = 12.0f,
        .falloff = 1.5f,
        .halo_falloff = 1.2f,
        .source_radius = 1.8f,
        .center = rgba_white(),
        .edge = make_rgba(200, 180, 150, 255),
        .intensity = 0.95f,
    };
    render_light_add(rl, pt_src);
    locus_cleanup(image_free) struct image gpu_soft = light_oracle_solve_read(vp, rl, albedo, comp);
    locus_cleanup(image_free) struct image cpu_soft = light_oracle_render_local(vp, &sc, &pt_src, false);
    struct light_oracle_diff ds = light_oracle_compare(&sc, &gpu_soft, &cpu_soft, 1.5, 48);
    light_oracle_check_diff(test_loc_here(), "local_point_soft", &ds, 10.0, 12U);

    // Spotlight with hard walls (hard_wall_shadows = true).
    render_light_set_quality(rl, (struct render_light_opts) {
        .disable_contact_ao = true,
        .disable_obj_shadows = true,
        .hard_wall_shadows = true,
    });
    const struct render_light_src spot_src = {
        .pos = make_pt(14.0, 26.0),
        .z = 6.0f,
        .radius = 46.0f,
        .falloff = 1.2f,
        .source_radius = 0.5f,
        .angle = 0.25f,
        .spread = 0.70f,
        .cone_soft = 0.18f,
        .center = make_rgba(240, 220, 200, 255),
        .intensity = 0.95f,
    };
    render_light_srcs_clear(rl);
    render_light_add(rl, spot_src);
    locus_cleanup(image_free) struct image gpu_spot = light_oracle_solve_read(vp, rl, albedo, comp);
    locus_cleanup(image_free) struct image cpu_spot = light_oracle_render_local(vp, &sc, &spot_src, true);
    struct light_oracle_diff dp = light_oracle_compare(&sc, &gpu_spot, &cpu_spot, 1.5, 48);
    light_oracle_check_diff(test_loc_here(), "local_spot_hard", &dp, 8.0, 8U);

    render_light_free(rl);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}


// -----------------------------------------------------------------------------
// 3. Whole-image physical & mathematical invariants across oblique angles
// -----------------------------------------------------------------------------

static void t_light_oracle_whole_image_invariants(void)
{
    const struct dim vp = make_dim(64, 64);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_oracle_make_albedo(vp);
    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = make_render_proj(0.0, 0.0, 64.0, 64.0),
        .disable_contact_ao = true,
        .disable_obj_shadows = true,
    });
    require_not_null(rl);

    const struct light_oracle_roof room_roof = {
        .x0 = 16.0, .y0 = 16.0, .x1 = 48.0, .y1 = 48.0, .height = 14.0f, .active = true,
    };
    struct render_target *roof = light_oracle_make_roof(vp, &room_roof);
    const struct render_light_composite_opts comp = { .shoulder_knee = 1.0f };

    // A. Watertight closed roofed room: ZERO light leak at EVERY interior pixel
    //    across 6 oblique azimuths, 2 elevations, hard & soft walls, indoor_atten=0.
    const struct light_oracle_wall closed_walls[] = {
        { .a = make_pt(16, 16), .b = make_pt(48, 16), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(48, 16), .b = make_pt(48, 48), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(48, 48), .b = make_pt(16, 48), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(16, 48), .b = make_pt(16, 16), .height = 14.0f, .opacity = 1.0f },
    };
    light_oracle_upload_walls(rl, closed_walls, array_len(closed_walls));

    static const float az_list[] = { 0.31f, 0.55f, 1.13f, 2.09f, 3.71f, 5.17f };
    static const float el_list[] = { 0.40f, 0.85f };
    for (size_t ai = 0; ai < array_len(az_list); ++ai) {
        for (size_t ei = 0; ei < array_len(el_list); ++ei) {
            bool hard = ((ai + ei) & 1U) != 0U;
            render_light_set_quality(rl, (struct render_light_opts) {
                .disable_contact_ao = true,
                .disable_obj_shadows = true,
                .hard_wall_shadows = hard,
            });
            render_light_set_env(rl, (struct render_light_env) {
                .roof_mask = roof,
                .roof_area = make_render_proj(0.0, 0.0, 64.0, 64.0),
                .roof_height = 14.0f,
                .sun = {
                    .on = true, .color = rgba_white(), .intensity = 1.0f,
                    .azimuth = az_list[ai], .elevation = el_list[ei],
                    .angular_radius = 0.07f, .indoor_atten = 0.0f,
                },
            });
            locus_cleanup(image_free) struct image img =
                    light_oracle_solve_read(vp, rl, albedo, comp);
            int max_in = 0;
            uint32_t lx = 0, ly = 0;
            for (uint32_t y = 18; y <= 46; ++y) {
                for (uint32_t x = 18; x <= 46; ++x) {
                    int v = image_at(&img, x, y)->r;
                    if (v > max_in) { max_in = v; lx = x; ly = y; }
                }
            }
            test_scope_push(
                    test_loc_here(), "watertight az=%.2f el=%.2f hard=%d leak=%d at (%u,%u)",
                    (double) az_list[ai], (double) el_list[ei], (int) hard, max_in, lx, ly);
            expect_le(max_in, 2);
            test_scope_pop();
        }
    }

    // B. Single shadowed south window (solid north/east/west walls): ZERO sun leak
    //    anywhere in the shadowed exterior wake south of y=48 (even at indoor_atten=0).
    const struct light_oracle_wall one_win_walls[] = {
        { .a = make_pt(16, 16), .b = make_pt(48, 16), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(48, 16), .b = make_pt(48, 48), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(16, 16), .b = make_pt(16, 48), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(16, 48), .b = make_pt(26, 48), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(34, 48), .b = make_pt(48, 48), .height = 14.0f, .opacity = 1.0f },
    };
    light_oracle_upload_walls(rl, one_win_walls, array_len(one_win_walls));
    render_light_set_quality(rl, (struct render_light_opts) {
        .disable_contact_ao = true, .disable_obj_shadows = true,
    });
    // az=0.55 -> d_hat=(-0.853,-0.522); elev=0.52 -> s_roof=24.4 (dx=20.8, dy=12.7).
    // Shadow wake behind south wall y=48 for x in [28..48], y in [49..58] must stay pitch black.
    render_light_set_env(rl, (struct render_light_env) {
        .roof_mask = roof,
        .roof_area = make_render_proj(0.0, 0.0, 64.0, 64.0),
        .roof_height = 14.0f,
        .sun = {
            .on = true, .color = rgba_white(), .intensity = 1.0f,
            .azimuth = 0.55f, .elevation = 0.52f, .angular_radius = 0.07f,
            .indoor_atten = 0.0f,
        },
    });
    locus_cleanup(image_free) struct image wake_img =
            light_oracle_solve_read(vp, rl, albedo, comp);
    int wake_max = 0;
    uint32_t wx = 0, wy = 0;
    double sw_slope = tan(0.55); // SW corner (16,48) shadow boundary slope dy/dx
    // Stay >= 3 px inside the SW corner & south roof shadow edge (y_roof_edge = 48 + 12.76 = 60.8).
    for (uint32_t y = 50; y <= 57; ++y) {
        for (uint32_t x = 24; x <= 56; ++x) {
            // Stay >= 3 px inside the SW corner & south-roof shadow wake (outside soft corner penumbra).
            double corner_y = 48.0 + ((double) x - 16.0) * sw_slope - 3.0;
            if ((double) y >= corner_y) continue;
            if (x > 48 && (double) y < 48.0 + ((double) x - 48.0) * sw_slope + 3.0) continue;
            int v = image_at(&wake_img, x, y)->r;
            if (v > wake_max) { wake_max = v; wx = x; wy = y; }
        }
    }
    test_scope_push(test_loc_here(), "shadowed_window_wake max=%d at (%u,%u)", wake_max, wx, wy);
    expect_le(wake_max, 2);
    test_scope_pop();

    // C. Chroma purity under pure-red stained glass flanked by opaque walls:
    //    g <= 2 && b <= 2 at EVERY pixel behind the wall in BOTH soft and hard modes.
    const struct light_oracle_wall red_glass_walls[] = {
        { .a = make_pt(30, 0),  .b = make_pt(30, 26), .height = 16.0f, .opacity = 1.0f },
        { .a = make_pt(30, 26), .b = make_pt(30, 38), .height = 16.0f, .opacity = 1.0f,
          .tint = { 1.0f, 0.0f, 0.0f } },
        { .a = make_pt(30, 38), .b = make_pt(30, 64), .height = 16.0f, .opacity = 1.0f },
    };
    light_oracle_upload_walls(rl, red_glass_walls, array_len(red_glass_walls));
    render_light_set_env(rl, (struct render_light_env) {0});
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(14.0, 32.0), .z = 6.0f, .radius = 52.0f,
        .falloff = 1.0f, .source_radius = 2.5f, .center = rgba_white(), .intensity = 1.0f,
    });
    for (int hard = 0; hard <= 1; ++hard) {
        render_light_set_quality(rl, (struct render_light_opts) {
            .disable_contact_ao = true, .disable_obj_shadows = true,
            .hard_wall_shadows = (hard != 0),
        });
        locus_cleanup(image_free) struct image chroma =
                light_oracle_solve_read(vp, rl, albedo, comp);
        int max_r = 0, max_gb = 0;
        uint32_t bx = 0, by = 0;
        for (uint32_t y = 2; y < 62; ++y) {
            for (uint32_t x = 32; x < 62; ++x) {
                struct rgba px = *image_at(&chroma, x, y);
                if (px.r > max_r) max_r = px.r;
                int gb = locus_max((int) px.g, (int) px.b);
                if (gb > max_gb) { max_gb = gb; bx = x; by = y; }
            }
        }
        test_scope_push(
                test_loc_here(), "chroma_purity hard=%d max_r=%d max_gb=%d at (%u,%u)",
                hard, max_r, max_gb, bx, by);
        expect_gt(max_r, 150);
        expect_le(max_gb, 2);
        test_scope_pop();
    }

    // D. Whole-image monotonicity: increasing indoor_atten (0 -> 0.5 -> 1.0) on aligned
    //    corner windows can NEVER brighten any pixel anywhere in the image.
    render_light_srcs_clear(rl);
    const struct light_oracle_wall mono_walls[] = {
        { .a = make_pt(16, 16), .b = make_pt(48, 16), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(48, 16), .b = make_pt(48, 48), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(16, 16), .b = make_pt(16, 36), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(16, 44), .b = make_pt(16, 48), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(16, 48), .b = make_pt(22, 48), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(30, 48), .b = make_pt(48, 48), .height = 14.0f, .opacity = 1.0f },
    };
    light_oracle_upload_walls(rl, mono_walls, array_len(mono_walls));
    render_light_set_quality(rl, (struct render_light_opts) {
        .disable_contact_ao = true, .disable_obj_shadows = true,
    });

    struct render_light_env menv = {
        .roof_mask = roof,
        .roof_area = make_render_proj(0.0, 0.0, 64.0, 64.0),
        .roof_height = 14.0f,
        .sun = {
            .on = true, .color = rgba_white(), .intensity = 1.0f,
            .azimuth = 0.62f, .elevation = 0.42f, .angular_radius = 0.04f,
            .indoor_atten = 0.0f,
        },
    };
    render_light_set_env(rl, menv);
    locus_cleanup(image_free) struct image m0 = light_oracle_solve_read(vp, rl, albedo, comp);
    menv.sun.indoor_atten = 0.5f;
    render_light_set_env(rl, menv);
    locus_cleanup(image_free) struct image m5 = light_oracle_solve_read(vp, rl, albedo, comp);
    menv.sun.indoor_atten = 1.0f;
    render_light_set_env(rl, menv);
    locus_cleanup(image_free) struct image m1 = light_oracle_solve_read(vp, rl, albedo, comp);

    int worst_inc = 0;
    for (uint32_t y = 0; y < 64; ++y) {
        for (uint32_t x = 0; x < 64; ++x) {
            int r0 = image_at(&m0, x, y)->r;
            int r5 = image_at(&m5, x, y)->r;
            int r1 = image_at(&m1, x, y)->r;
            worst_inc = locus_max(worst_inc, locus_max(r5 - r0, r1 - r5));
        }
    }
    expect_le(worst_inc, 2);
    // Open sunny NW grass stays invariant across all indoor_atten values.
    expect_le(abs((int) image_at(&m0, 4, 4)->r - (int) image_at(&m1, 4, 4)->r), 2);
    expect_gt(image_at(&m1, 4, 4)->r, 220);

    render_target_free(roof);
    render_light_free(rl);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}


// -----------------------------------------------------------------------------
// 4. Pairwise option-matrix covering all lighting knobs + HDR NaN/Inf audit
// -----------------------------------------------------------------------------

static void t_light_oracle_pairwise_matrix(void)
{
    const struct dim vp = make_dim(64, 64);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_oracle_make_albedo(vp);
    const struct light_oracle_roof rbox = {
        .x0 = 12.0, .y0 = 12.0, .x1 = 40.0, .y1 = 44.0, .height = 14.0f, .active = true,
    };
    struct render_target *roof = light_oracle_make_roof(vp, &rbox);

    struct render_target *obj_rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(16, 16), .fmt = render_target_fmt_srgb8, .samples = 0,
    });
    require_not_null(obj_rt);
    render_target_begin(obj_rt, rgba_white());
    render_target_end();

    const struct light_oracle_wall walls[] = {
        { .a = make_pt(12, 12), .b = make_pt(40, 12), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(40, 12), .b = make_pt(40, 24), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(40, 24), .b = make_pt(40, 34), .height = 14.0f, .opacity = 0.7f,
          .tint = { 0.3f, 0.8f, 1.0f } },
        { .a = make_pt(40, 34), .b = make_pt(40, 44), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(12, 44), .b = make_pt(40, 44), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(12, 12), .b = make_pt(12, 44), .height = 14.0f, .opacity = 1.0f },
    };

    // 16-row pairwise covering array over all major render_light quality/env/composite knobs.
    struct matrix_row
    {
        bool hard_walls, soft_objs, denoise, no_ao, sun_on;
        float roof_h, indoor_atten, scale, band_soft, desat, floor_lift;
        uint8_t bands, src_bands;
        enum render_light_band_scope scope;
    };
    static const struct matrix_row rows[] = {
        { false, false, false, false, false,  0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.00f, 0, 0, render_light_bands_all     },
        { false, false, true,  true,  true,  14.0f, 0.0f, 0.5f, 0.8f, 0.4f, 0.05f, 4, 3, render_light_bands_indoors },
        { false, true,  false, true,  true,  14.0f, 0.6f, 1.0f, 0.4f, 0.0f, 0.05f, 3, 0, render_light_bands_lights  },
        { false, true,  true,  false, false,  0.0f, 1.0f, 0.5f, 0.0f, 0.5f, 0.00f, 0, 4, render_light_bands_all     },
        { true,  false, false, true,  true,   0.0f, 1.0f, 0.5f, 0.8f, 0.5f, 0.00f, 4, 0, render_light_bands_indoors },
        { true,  false, true,  false, false, 14.0f, 0.6f, 1.0f, 0.0f, 0.0f, 0.05f, 0, 3, render_light_bands_lights  },
        { true,  true,  false, false, false, 14.0f, 0.0f, 0.5f, 0.4f, 0.4f, 0.05f, 3, 4, render_light_bands_all     },
        { true,  true,  true,  true,  true,   0.0f, 0.6f, 1.0f, 0.8f, 0.0f, 0.00f, 4, 3, render_light_bands_indoors },
        { false, true,  true,  false, true,  14.0f, 1.0f, 1.0f, 0.0f, 0.4f, 0.05f, 4, 0, render_light_bands_all     },
        { true,  false, false, true,  false, 14.0f, 0.0f, 1.0f, 0.4f, 0.5f, 0.00f, 0, 4, render_light_bands_indoors },
        { false, false, true,  true,  false, 14.0f, 0.6f, 0.5f, 0.8f, 0.0f, 0.05f, 3, 3, render_light_bands_lights  },
        { true,  true,  false, false, true,   0.0f, 0.0f, 1.0f, 0.8f, 0.4f, 0.00f, 0, 0, render_light_bands_lights  },
        { false, true,  false, true,  false,  0.0f, 1.0f, 1.0f, 0.0f, 0.5f, 0.05f, 4, 3, render_light_bands_indoors },
        { true,  false, true,  false, true,  14.0f, 1.0f, 0.5f, 0.4f, 0.0f, 0.05f, 3, 0, render_light_bands_all     },
        { true,  true,  true,  false, true,  14.0f, 0.6f, 0.5f, 0.0f, 0.5f, 0.00f, 0, 4, render_light_bands_indoors },
        { false, false, false, true,  true,  14.0f, 0.0f, 1.0f, 0.8f, 0.4f, 0.05f, 4, 4, render_light_bands_lights  },
    };

    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = make_render_proj(0.0, 0.0, 64.0, 64.0),
    });
    require_not_null(rl);
    light_oracle_upload_walls(rl, walls, array_len(walls));
    render_light_obj_layer(rl, obj_rt, make_render_proj(22.0, 24.0, 6.0, 6.0), 6.0f, 1.0f);
    render_light_obj_layer(rl, obj_rt, make_render_proj(48.0, 30.0, 6.0, 6.0), 8.0f, 1.0f);

    float *hdr = mem_alloc(64U * 64U * 4U * sizeof(*hdr));

    for (size_t i = 0; i < array_len(rows); ++i) {
        const struct matrix_row *r = &rows[i];
        test_scope_push(
                test_loc_here(), "row=%zu hard=%d soft_obj=%d denoise=%d sun=%d bands=%u scope=%u",
                i, (int) r->hard_walls, (int) r->soft_objs, (int) r->denoise,
                (int) r->sun_on, (unsigned) r->bands, (unsigned) r->scope);

        render_light_set_quality(rl, (struct render_light_opts) {
            .scale = r->scale,
            .hard_wall_shadows = r->hard_walls,
            .soft_obj_shadows = r->soft_objs,
            .denoise_shadows = r->denoise,
            .disable_contact_ao = r->no_ao,
        });
        render_light_set_env(rl, (struct render_light_env) {
            .ambient = {
                .out = { .color = make_rgba(120, 140, 170, 255), .intensity = 0.25f },
                .in  = { .color = make_rgba(60, 70, 90, 255), .intensity = 0.12f },
            },
            .roof_mask = roof,
            .roof_area = make_render_proj(0.0, 0.0, 64.0, 64.0),
            .roof_height = r->roof_h,
            .sun = {
                .on = r->sun_on,
                .color = make_rgba(255, 235, 200, 255),
                .intensity = 1.1f,
                .indoor_atten = r->indoor_atten,
                .azimuth = 0.58f,
                .elevation = 0.55f,
                .angular_radius = 0.05f,
            },
        });
        render_light_srcs_clear(rl);
        render_light_add(rl, (struct render_light_src) {
            .pos = make_pt(28.0, 28.0), .z = 10.0f, .radius = 30.0f,
            .core_radius = 8.0f, .falloff = 1.4f, .halo_falloff = 1.2f,
            .source_radius = 1.5f,
            .center = make_rgba(255, 190, 110, 255),
            .edge = make_rgba(240, 110, 60, 255),
            .intensity = 1.6f,
            .style_bands = r->src_bands,
            .band_soft = r->band_soft,
        });
        render_light_add(rl, (struct render_light_src) {
            .pos = make_pt(52.0, 22.0), .z = 10.0f, .radius = 28.0f,
            .falloff = 1.2f, .source_radius = 1.2f,
            .angle = 2.6f, .spread = 0.7f, .cone_soft = 0.2f,
            .center = make_rgba(110, 200, 255, 255),
            .intensity = 1.4f,
        });

        locus_cleanup(image_free) struct image img = light_oracle_solve_read(
                vp, rl, albedo, (struct render_light_composite_opts) {
                    .exposure = 1.0f,
                    .shoulder_knee = 0.8f,
                    .shadow_desat = r->desat,
                    .shadow_floor = r->floor_lift,
                    .band_soft = r->band_soft,
                    .style_bands = r->bands,
                    .scope = r->scope,
                });
        expect_eq(glGetError(), (GLenum) GL_NO_ERROR);

        // Audit raw GL_RGBA16F HDR lightmap for NaN, Inf, or negative values.
        GLint aw = 0, ah = 0;
        glGetTextureLevelParameteriv(rl->accum.tex, 0, GL_TEXTURE_WIDTH, &aw);
        glGetTextureLevelParameteriv(rl->accum.tex, 0, GL_TEXTURE_HEIGHT, &ah);
        require(expect_gt(aw, 0));
        require(expect_gt(ah, 0));
        require(expect_le((size_t) aw * (size_t) ah, 64U * 64U));
        glGetTextureImage(
                rl->accum.tex, 0, GL_RGBA, GL_FLOAT,
                (GLsizei) ((size_t) aw * (size_t) ah * 4U * sizeof(float)), hdr);

        size_t bad_hdr = 0;
        for (size_t k = 0; k < (size_t) aw * (size_t) ah * 4U; ++k) {
            if (!isfinite(hdr[k]) || hdr[k] < -1e-4f) bad_hdr++;
        }
        expect_eq(bad_hdr, 0U);

        // Composited scene must stay opaque and non-blank.
        uint8_t max_luma = 0;
        size_t bad_alpha = 0;
        for (uint32_t y = 0; y < 64; ++y) {
            for (uint32_t x = 0; x < 64; ++x) {
                struct rgba px = *image_at(&img, x, y);
                if (px.a != 255) bad_alpha++;
                uint8_t m = locus_max(px.r, locus_max(px.g, px.b));
                if (m > max_luma) max_luma = m;
            }
        }
        expect_eq(bad_alpha, 0U);
        expect_gt(max_luma, 100U);

        test_scope_pop();
    }

    mem_free(hdr);
    render_target_free(obj_rt);
    render_target_free(roof);
    render_light_free(rl);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case light_oracle_tests[] = {
    test_case(light_oracle_cpu_raytracer_sun),
    test_case(light_oracle_cpu_raytracer_local),
    test_case(light_oracle_whole_image_invariants),
    test_case(light_oracle_pairwise_matrix),
};
