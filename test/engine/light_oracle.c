/* light_oracle.c
   Rémi Attab (remi.attab@gmail.com), 24 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Exact 3D CPU reference raytracer oracle, GPU scene upload helpers,
// differential comparison metrics, and failure triptych writer shared by
// light_oracle_test.c and light_oracle_deep_test.c.
// See algos/raytracing.html.


// -----------------------------------------------------------------------------
// types & scene geometry
// -----------------------------------------------------------------------------

struct light_oracle_wall
{
    struct pt a, b;
    float height;
    float opacity;
    float tint[3]; // [linear RGB] transmittance (0 = opaque)
    bool infinite;
};

enum light_oracle_obj_kind : uint8_t
{
    light_oracle_obj_box = 0,
    light_oracle_obj_cyl,
};

struct light_oracle_obj
{
    enum light_oracle_obj_kind kind;
    double x0, y0, x1, y1; // box: [x0, x1] x [y0, y1]; cyl: center (x0, y0), radius x1
    float height;
};

struct light_oracle_rect
{
    double x0, y0, x1, y1;
};

struct light_oracle_roof
{
    double x0, y0, x1, y1;
    struct light_oracle_rect extra[3]; // Optional additional rects for L/T/U roofs
    size_t extra_len;
    float height;
    bool active;
};

struct light_oracle_scene
{
    const struct light_oracle_wall *walls;
    size_t walls_len;
    const struct light_oracle_obj *objs;
    size_t objs_len;
    struct light_oracle_roof roof;
};

struct light_oracle_render_opts
{
    struct dim vp;
    struct render_proj world_area; // nil -> (0, 0, vp.w, vp.h)
    double roof_tex_world;         // world size of 1 roof texel (<= 0 -> auto)
    size_t sun_samples;            // 0 -> 21 (fast), e.g. 208 (deep)
    size_t local_u;                // 0 -> 9 (fast), e.g. 32 (deep)
    size_t local_v;                // 0 -> 3 (fast), e.g. 8 (deep)
    bool hard_walls;
    bool soft_objs;
    bool parallel;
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

struct light_oracle_deep_diff
{
    struct light_oracle_diff raw;
    struct light_oracle_diff box;
    int grad_excess;
    uint32_t grad_x, grad_y;
    int grad_gpu, grad_cpu;
};

static inline void light_oracle_scale_rgb(struct rgba c, float scale, float out[3])
{
    out[0] = srgb_u8_to_linear(c.r) * scale;
    out[1] = srgb_u8_to_linear(c.g) * scale;
    out[2] = srgb_u8_to_linear(c.b) * scale;
}

static inline int light_oracle_rgb_max_diff(struct rgba a, struct rgba b)
{
    int er = abs((int) a.r - (int) b.r);
    int eg = abs((int) a.g - (int) b.g);
    int eb = abs((int) a.b - (int) b.b);
    return locus_max(er, locus_max(eg, eb));
}

static inline size_t light_oracle_roof_count(const struct light_oracle_roof *r)
{
    return r->active ? (1U + r->extra_len) : 0U;
}

static inline struct light_oracle_rect light_oracle_roof_rect(
        const struct light_oracle_roof *r, size_t idx)
{
    if (idx == 0U) return (struct light_oracle_rect) { r->x0, r->y0, r->x1, r->y1 };
    return r->extra[idx - 1U];
}

static bool light_oracle_in_roof(const struct light_oracle_roof *r, double x, double y)
{
    size_t n = light_oracle_roof_count(r);
    for (size_t i = 0; i < n; ++i) {
        struct light_oracle_rect rc = light_oracle_roof_rect(r, i);
        if (x >= rc.x0 && x <= rc.x1 && y >= rc.y0 && y <= rc.y1) return true;
    }
    return false;
}

static double light_oracle_obj_z_recv(const struct light_oracle_scene *sc, struct pt p)
{
    double z = 0.0;
    for (size_t i = 0; i < sc->objs_len; ++i) {
        const struct light_oracle_obj *o = &sc->objs[i];
        bool inside = false;
        if (o->kind == light_oracle_obj_box) {
            inside = (p.x >= o->x0 && p.x <= o->x1 && p.y >= o->y0 && p.y <= o->y1);
        }
        else {
            double dx = p.x - o->x0, dy = p.y - o->y0;
            inside = (dx * dx + dy * dy) <= (o->x1 * o->x1);
        }
        if (inside && (double) o->height > z) z = (double) o->height;
    }
    return z;
}

static bool light_oracle_near_rect(
        struct light_oracle_rect rc, struct pt p, double margin)
{
    bool near_x = (fabs(p.x - rc.x0) <= margin || fabs(p.x - rc.x1) <= margin)
        && p.y >= rc.y0 - margin && p.y <= rc.y1 + margin;
    bool near_y = (fabs(p.y - rc.y0) <= margin || fabs(p.y - rc.y1) <= margin)
        && p.x >= rc.x0 - margin && p.x <= rc.x1 + margin;
    return near_x || near_y;
}

// Returns true if pixel p lies within `margin` [world] of a wall segment, roof edge,
// or 3D object silhouette where 1-px rasterization / bilinear AA can shift a hard step.
static bool light_oracle_near_edge(
        const struct light_oracle_scene *sc, struct pt p, double margin)
{
    double m2 = margin * margin;
    for (size_t i = 0; i < sc->walls_len; ++i) {
        if (geom_pt_seg_dist2(p, sc->walls[i].a, sc->walls[i].b) <= m2)
            return true;
    }
    size_t nr = light_oracle_roof_count(&sc->roof);
    for (size_t i = 0; i < nr; ++i) {
        if (light_oracle_near_rect(light_oracle_roof_rect(&sc->roof, i), p, margin))
            return true;
    }
    for (size_t i = 0; i < sc->objs_len; ++i) {
        const struct light_oracle_obj *o = &sc->objs[i];
        if (o->kind == light_oracle_obj_box) {
            struct light_oracle_rect rc = { o->x0, o->y0, o->x1, o->y1 };
            if (light_oracle_near_rect(rc, p, margin)) return true;
        }
        else {
            double dist = hypot(p.x - o->x0, p.y - o->y0);
            if (fabs(dist - o->x1) <= margin) return true;
        }
    }
    return false;
}

// -----------------------------------------------------------------------------
// 3D ray intersections & QMC tracing
// -----------------------------------------------------------------------------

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
    if (s <= 1e-6 || s >= max_s || u < 0.0 || u > 1.0) return false;
    *out_s = s;
    return true;
}

// Intersects 2D ray p + s * dir with axis-aligned box [x0, x1] x [y0, y1] over [s_min, s_max].
static bool light_oracle_ray_box_slab(
        struct light_oracle_rect rc, struct pt p, struct pt dir,
        double s_min, double s_max, double *out_lo, double *out_hi)
{
    double s_lo = s_min, s_hi = s_max;
    if (fabs(dir.x) > 1e-9) {
        double t0 = (rc.x0 - p.x) / dir.x;
        double t1 = (rc.x1 - p.x) / dir.x;
        s_lo = locus_max(s_lo, locus_min(t0, t1));
        s_hi = locus_min(s_hi, locus_max(t0, t1));
    }
    else if (p.x < rc.x0 || p.x > rc.x1) {
        return false;
    }
    if (fabs(dir.y) > 1e-9) {
        double t0 = (rc.y0 - p.y) / dir.y;
        double t1 = (rc.y1 - p.y) / dir.y;
        s_lo = locus_max(s_lo, locus_min(t0, t1));
        s_hi = locus_min(s_hi, locus_max(t0, t1));
    }
    else if (p.y < rc.y0 || p.y > rc.y1) {
        return false;
    }
    if (s_hi <= s_lo + 1e-5) return false;
    if (out_lo) *out_lo = s_lo;
    if (out_hi) *out_hi = s_hi;
    return true;
}

// Tests whether segment p + s * dir (s in [0, max_s]) intersects any roof box.
static bool light_oracle_ray_hits_roof_vol(
        const struct light_oracle_roof *r, struct pt p, struct pt dir, double max_s)
{
    if (!r->active || max_s <= 1e-6) return false;
    size_t n = light_oracle_roof_count(r);
    for (size_t i = 0; i < n; ++i) {
        if (light_oracle_ray_box_slab(
                light_oracle_roof_rect(r, i), p, dir, 0.0, max_s, nullptr, nullptr))
        {
            return true;
        }
    }
    return false;
}

struct light_oracle_ray
{
    struct pt p;
    double z_recv;
    struct pt dir;
    struct pt wdir;
    struct pt odir;
    double slope;
    double max_s;
    double roof_back;
    bool check_roof;
};

// Tests whether a 3D ray from (p, z_recv) along horizontal unit direction `odir` with
// vertical slope `dz/ds = slope` hits any 3D box/cylinder object before `max_s`.
static bool light_oracle_ray_hits_objs(
        const struct light_oracle_scene *sc, const struct light_oracle_ray *ray)
{
    double eps_z = 1e-3 + 1e-3 * ray->z_recv;
    for (size_t i = 0; i < sc->objs_len; ++i) {
        const struct light_oracle_obj *o = &sc->objs[i];
        double s_lo = 0.0, s_hi = 0.0;
        if (o->kind == light_oracle_obj_box) {
            struct light_oracle_rect rc = { o->x0, o->y0, o->x1, o->y1 };
            if (!light_oracle_ray_box_slab(rc, ray->p, ray->odir, 1e-5, ray->max_s, &s_lo, &s_hi))
                continue;
        }
        else {
            double fx = ray->p.x - o->x0, fy = ray->p.y - o->y0;
            double b = fx * ray->odir.x + fy * ray->odir.y;
            double c = fx * fx + fy * fy - o->x1 * o->x1;
            double disc = b * b - c;
            if (disc <= 0.0) continue;
            double sq = sqrt(disc);
            s_lo = locus_max(-b - sq, 1e-5);
            s_hi = locus_min(-b + sq, ray->max_s);
            if (s_hi <= s_lo + 1e-5) continue;
        }
        // Skip self-shadowing when starting on top of this object (matches z_recv + eps_z).
        if (s_lo <= 2e-5 && ray->z_recv + eps_z >= (double) o->height) continue;
        double z_lo = ray->z_recv + s_lo * ray->slope;
        double z_hi = ray->z_recv + s_hi * ray->slope;
        if (locus_min(z_lo, z_hi) < (double) o->height - eps_z) return true;
    }
    return false;
}

// Exact 3D single-ray transmittance for a ray from (p, z_recv) along horizontal unit
// directions `dir` (roof) / `wdir` (walls) / `odir` (objects) with vertical slope `slope`.
static void light_oracle_trace_ray_ex(
        const struct light_oracle_scene *sc,
        const struct light_oracle_ray *ray, float out_rgb[3])
{
    out_rgb[0] = out_rgb[1] = out_rgb[2] = 1.0f;

    double s_r = 0.0;
    bool has_roof_plane = ray->check_roof && sc->roof.active && sc->roof.height > 0.0f &&
        ray->z_recv < (double) sc->roof.height && ray->slope > 1e-6;
    if (has_roof_plane) {
        s_r = ((double) sc->roof.height - ray->z_recv) / ray->slope;
        if (s_r < ray->max_s &&
            light_oracle_in_roof(&sc->roof, ray->p.x + ray->dir.x * s_r, ray->p.y + ray->dir.y * s_r))
        {
            out_rgb[0] = out_rgb[1] = out_rgb[2] = 0.0f;
            return;
        }
    }

    if (sc->objs_len > 0 && light_oracle_ray_hits_objs(sc, ray)) {
        out_rgb[0] = out_rgb[1] = out_rgb[2] = 0.0f;
        return;
    }

    for (size_t i = 0; i < sc->walls_len; ++i) {
        const struct light_oracle_wall *w = &sc->walls[i];
        double s_w = 0.0;
        if (!light_oracle_ray_seg(ray->p, ray->wdir, ray->max_s, w->a, w->b, &s_w)) continue;
        if (!w->infinite) {
            double z_hit = ray->z_recv + s_w * ray->slope;
            if (z_hit > (double) w->height) {
                // When hard_walls splits roof dir != wall wdir, a ray from under a roof
                // can cross the wall at s_w slightly past s_r along wdir while missing
                // the roof edge along dir; keep the roof-wall junction watertight.
                double s_in = fmax(s_w - ray->roof_back, 0.0);
                bool split_seal = has_roof_plane
                    && (ray->dir.x != ray->wdir.x || ray->dir.y != ray->wdir.y)
                    && w->height >= sc->roof.height - 1e-3f
                    && light_oracle_in_roof(&sc->roof, ray->p.x, ray->p.y)
                    && light_oracle_in_roof(
                            &sc->roof, ray->p.x + ray->wdir.x * s_in, ray->p.y + ray->wdir.y * s_in);
                if (!split_seal) continue;
            }
        }
        for (int c = 0; c < 3; ++c)
            out_rgb[c] *= (1.0f - w->opacity) + w->opacity * w->tint[c];
        if (out_rgb[0] <= 1e-5f && out_rgb[1] <= 1e-5f && out_rgb[2] <= 1e-5f) {
            out_rgb[0] = out_rgb[1] = out_rgb[2] = 0.0f;
            return;
        }
    }
}

// Maps [0, 1]^2 low-discrepancy sample (sx, sy) onto unit disc via Shirley-Chiu map.
static struct pt light_oracle_qmc_disc(size_t k)
{
    // 2D R2 low-discrepancy sequence (plastic constant g^3 = g + 1).
    static constexpr double a1 = 0.75487766624669276005;
    static constexpr double a2 = 0.56984029099805326591;
    double sx = fmod(0.5 + a1 * (double) (k + 1U), 1.0);
    double sy = fmod(0.5 + a2 * (double) (k + 1U), 1.0);
    double a = 2.0 * sx - 1.0;
    double b = 2.0 * sy - 1.0;
    if (fabs(a) < 1e-9 && fabs(b) < 1e-9) return make_pt(0.0, 0.0);
    double r = 0.0, phi = 0.0;
    if (fabs(a) > fabs(b)) {
        r = a;
        phi = (f64_pi * 0.25) * (b / a);
    }
    else {
        r = b;
        phi = (f64_pi * 0.5) - (f64_pi * 0.25) * (a / b);
    }
    return make_pt(r * cos(phi), r * sin(phi));
}

struct light_oracle_render_ctx
{
    const struct light_oracle_scene *sc;
    const struct render_light_env *env;
    const struct render_light_src *srcs;
    size_t srcs_len;
    struct light_oracle_render_opts opts;
    struct render_proj world_area;
    double delta_px;
    double roof_tex_world;
    const struct pt *sun_disc;
    size_t sun_n;
    float amb_out[3];
    float amb_in[3];
    float sun_col[3];
    struct image *out_img;
    atomic_uint next_row;
};

static void light_oracle_eval_sun_px(
        const struct light_oracle_render_ctx *rc,
        struct pt p, double z_recv, bool in_roof, float lin[3])
{
    const struct render_light_env *env = rc->env;
    if (!env || !env->sun.on || env->sun.intensity <= 0.0f) return;

    double dx = -(double) cosf(env->sun.azimuth);
    double dy = -(double) sinf(env->sun.azimuth);
    struct pt cdir = make_pt(dx, dy);
    double px = -dy, py = dx;
    double slope0 = (double) tanf(env->sun.elevation);
    double pen = (double) tanf(env->sun.angular_radius);
    size_t n = (pen > 1e-5) ? rc->sun_n : 1U;
    double roof_back = 3.0 * rc->roof_tex_world;

    float acc[3] = {0};
    for (size_t k = 0; k < n; ++k) {
        double u = (n == 1U) ? 0.0 : rc->sun_disc[k].x;
        double v = (n == 1U) ? 0.0 : rc->sun_disc[k].y;

        double rdx = dx + px * (u * pen);
        double rdy = dy + py * (u * pen);
        double inv = 1.0 / hypot(rdx, rdy);
        struct pt rdir = make_pt(rdx * inv, rdy * inv);
        struct pt wdir = rc->opts.hard_walls ? cdir : rdir;
        struct pt odir = rc->opts.soft_objs ? rdir : cdir;
        double rslope = locus_max(slope0 + v * pen, 1e-4);

        struct light_oracle_ray ray = {
            .p = p, .z_recv = z_recv, .dir = rdir, .wdir = wdir, .odir = odir,
            .slope = rslope, .max_s = 1e9, .roof_back = roof_back,
        };
        float t[3] = {0};
        if (rc->sc->roof.active && rc->sc->roof.height <= 0.0f) {
            if (in_roof) continue;
            light_oracle_trace_ray_ex(rc->sc, &ray, t);
        }
        else {
            ray.check_roof = true;
            light_oracle_trace_ray_ex(rc->sc, &ray, t);
            float sky = 1.0f;
            if (rc->sc->roof.active && rc->sc->roof.height > 0.0f &&
                z_recv < (double) rc->sc->roof.height)
            {
                double s_r = ((double) rc->sc->roof.height - z_recv) / rslope;
                double margin = locus_max(s_r * pen, roof_back);
                bool transit = in_roof
                    || light_oracle_ray_hits_roof_vol(
                            &rc->sc->roof, p, rdir, locus_max(s_r - margin, 0.0));
                if (transit) sky = 1.0f - env->sun.indoor_atten;
            }
            for (size_t c = 0; c < array_len(t); ++c) t[c] *= sky;
        }
        for (size_t c = 0; c < array_len(acc); ++c) acc[c] += t[c];
    }

    float inv_n = 1.0f / (float) n;
    for (size_t c = 0; c < array_len(acc); ++c) lin[c] += rc->sun_col[c] * acc[c] * inv_n;
}

static float light_oracle_eval_local_rad_cone(
        const struct render_light_src *src, double tx, double ty, double d,
        float out_rad[3])
{
    float col_c[3] = {0}, col_e[3] = {0};
    light_oracle_scale_rgb(src->center, src->intensity, col_c);
    light_oracle_scale_rgb(src->edge, src->intensity, col_e);
    float r_out = src->radius;
    float r_core = src->core_radius;
    float k_core = (src->falloff > 0.0f) ? src->falloff : 1.0f;
    float k_halo = (src->halo_falloff > 0.0f) ? src->halo_falloff : 1.0f;

    if (r_core > 0.0f) {
        if (d <= (double) r_core) {
            float t = powf(locus_bound(1.0f - (float) d / r_core, 0.0f, 1.0f), k_core);
            for (size_t c = 0; c < array_len(col_c); ++c)
                out_rad[c] = col_e[c] + (col_c[c] - col_e[c]) * t;
        }
        else {
            float span = locus_max(r_out - r_core, 1e-4f);
            float t = powf(locus_bound(1.0f - ((float) d - r_core) / span, 0.0f, 1.0f), k_halo);
            for (size_t c = 0; c < array_len(col_e); ++c) out_rad[c] = col_e[c] * t;
        }
    }
    else {
        float t = powf(locus_bound(1.0f - (float) d / locus_max(r_out, 1e-4f), 0.0f, 1.0f), k_core);
        for (size_t c = 0; c < array_len(col_c); ++c) out_rad[c] = col_c[c] * t;
    }

    if (src->spread <= 0.0f || d <= 1e-4) return 1.0f;
    double ldx = cos((double) src->angle), ldy = sin((double) src->angle);
    double dot_v = locus_bound((-tx * ldx - ty * ldy) / d, -1.0, 1.0);
    double gamma = acos(dot_v);
    if (src->cone_soft <= 1e-5f)
        return (gamma <= (double) src->spread) ? 1.0f : 0.0f;
    double lo = locus_max((double) src->spread - (double) src->cone_soft, 0.0);
    double t = locus_bound((gamma - lo) / ((double) src->spread - lo), 0.0, 1.0);
    return (float) (1.0 - t * t * (3.0 - 2.0 * t));
}

static void light_oracle_eval_local_px(
        const struct light_oracle_render_ctx *rc,
        const struct render_light_src *src,
        struct pt p, double z_recv, float lin[3])
{
    double tx = src->pos.x - p.x, ty = src->pos.y - p.y;
    double d = hypot(tx, ty);
    if (d >= (double) src->radius) return;

    float rad[3] = {0};
    float cone = light_oracle_eval_local_rad_cone(src, tx, ty, d, rad);
    if (cone <= 0.0f) return;

    if (d <= 1e-4) {
        for (size_t c = 0; c < array_len(rad); ++c) lin[c] += rad[c] * cone;
        return;
    }

    double min_r = 0.5 * rc->delta_px;
    double r_eff = rc->opts.hard_walls
        ? (double) src->source_radius : locus_max((double) src->source_radius, min_r);
    size_t nu_cfg = rc->opts.local_u ? rc->opts.local_u : 9U;
    size_t nv_cfg = rc->opts.local_v ? rc->opts.local_v : 3U;
    bool use_u_wall = !rc->opts.hard_walls && r_eff > 1e-5;
    double r_obj_eff = locus_min((double) src->source_radius, 0.70 * d);
    bool use_u_obj = rc->opts.soft_objs && r_obj_eff > 1e-5;
    bool use_u = use_u_wall || use_u_obj;
    bool use_v = r_eff > 1e-5;
    size_t n_samples = 1U;
    if (use_u && use_v) n_samples = nu_cfg * nv_cfg;
    else if (use_v) n_samples = locus_max(nv_cfg * 8U, 48U);
    else if (use_u) n_samples = nu_cfg;

    double ux = tx / d, uy = ty / d;
    struct pt cdir = make_pt(ux, uy);
    double px = -uy, py = ux;
    float acc[3] = {0};

    // Sample a circular bulb cross-section via R2 QMC + Shirley-Chiu disc mapping
    // (spherical bulb vertical density matches GPU smooth_occ() and eliminates banding).
    for (size_t k = 0; k < n_samples; ++k) {
        struct pt uv = (n_samples > 1U) ? light_oracle_qmc_disc(k) : make_pt(0.0, 0.0);
        double u_w = use_u_wall ? uv.x : 0.0;
        double u_o = use_u_obj ? uv.x : 0.0;
        double v = use_v ? uv.y : 0.0;

        double lx = src->pos.x + px * u_w * r_eff;
        double ly = src->pos.y + py * u_w * r_eff;
        double rx = lx - p.x, ry = ly - p.y;
        double rd = hypot(rx, ry);
        struct pt rdir = make_pt(rx / rd, ry / rd);

        struct pt odir = cdir;
        if (use_u_obj) {
            double ox = (src->pos.x + px * u_o * r_obj_eff) - p.x;
            double oy = (src->pos.y + py * u_o * r_obj_eff) - p.y;
            double od = hypot(ox, oy);
            odir = make_pt(ox / od, oy / od);
        }

        double z_s = locus_max((double) src->z + v * r_eff, 0.0);
        double slope = (z_s - z_recv) / locus_max(rd, 1e-4);
        struct light_oracle_ray ray = {
            .p = p, .z_recv = z_recv, .dir = rdir, .wdir = rdir, .odir = odir,
            .slope = slope, .max_s = rd,
        };
        float t[3] = {0};
        light_oracle_trace_ray_ex(rc->sc, &ray, t);
        for (size_t c = 0; c < array_len(acc); ++c) acc[c] += t[c];
    }

    float inv_n = cone / (float) n_samples;
    for (size_t c = 0; c < array_len(rad); ++c) lin[c] += rad[c] * acc[c] * inv_n;
}

static void light_oracle_render_rows(struct worker *, void *raw)
{
    struct light_oracle_render_ctx *rc = raw;
    const uint32_t w = (uint32_t) rc->opts.vp.w;
    const uint32_t h = (uint32_t) rc->opts.vp.h;
    const double sx = rc->world_area.w / (double) w;
    const double sy = rc->world_area.h / (double) h;

    for (;;) {
        uint32_t y = atomic_fetch_add_explicit(&rc->next_row, 1U, memory_order_relaxed);
        if (y >= h) break;
        double py = rc->world_area.y + ((double) y + 0.5) * sy;

        for (uint32_t x = 0; x < w; ++x) {
            struct pt p = make_pt(rc->world_area.x + ((double) x + 0.5) * sx, py);
            bool in_roof = light_oracle_in_roof(&rc->sc->roof, p.x, p.y);
            double z_recv = light_oracle_obj_z_recv(rc->sc, p);

            float lin[3] = {
                in_roof ? rc->amb_in[0] : rc->amb_out[0],
                in_roof ? rc->amb_in[1] : rc->amb_out[1],
                in_roof ? rc->amb_in[2] : rc->amb_out[2],
            };

            light_oracle_eval_sun_px(rc, p, z_recv, in_roof, lin);
            for (size_t i = 0; i < rc->srcs_len; ++i)
                light_oracle_eval_local_px(rc, &rc->srcs[i], p, z_recv, lin);

            *image_at(rc->out_img, x, y) = make_rgba(
                    linear_to_srgb_u8(lin[0]),
                    linear_to_srgb_u8(lin[1]),
                    linear_to_srgb_u8(lin[2]), 255);
        }
    }
}

static size_t light_oracle_thread_count(bool parallel)
{
    if (!parallel) return 1U;
    size_t max_t = locus_bound(worker_cpu_count(), 1U, 16U);
    const char *env_t = getenv("LOCUS_ORACLE_THREADS");
    if (env_t && env_t[0]) {
        char *end = nullptr;
        long req = strtol(env_t, &end, 10);
        if (end != env_t && *end == '\0' && req >= 1L)
            max_t = locus_min(max_t, (size_t) req);
    }
    return max_t;
}

// Unified multi-threaded QMC 3D CPU reference renderer (ambient + sun + N local lights + 3D objects).
static struct image light_oracle_render_scene(
        const struct light_oracle_scene *sc,
        const struct render_light_env *env,
        const struct render_light_src *srcs,
        size_t srcs_len,
        struct light_oracle_render_opts opts)
{
    struct image img = image_new((uint32_t) opts.vp.w, (uint32_t) opts.vp.h);
    struct render_proj wa = render_proj_is_nil(opts.world_area)
        ? make_render_proj(0.0, 0.0, (double) opts.vp.w, (double) opts.vp.h)
        : opts.world_area;
    double px_w = wa.w / (double) opts.vp.w;
    double px_h = wa.h / (double) opts.vp.h;
    size_t sun_n = opts.sun_samples ? opts.sun_samples : 21U;

    struct pt *disc = mem_alloc(sun_n * sizeof(*disc));
    for (size_t k = 0; k < sun_n; ++k) disc[k] = light_oracle_qmc_disc(k);

    struct light_oracle_render_ctx rc = {
        .sc = sc,
        .env = env,
        .srcs = srcs,
        .srcs_len = srcs_len,
        .opts = opts,
        .world_area = wa,
        .delta_px = locus_min(px_w, px_h),
        .roof_tex_world = (opts.roof_tex_world > 0.0) ? opts.roof_tex_world : locus_max(px_w, px_h),
        .sun_disc = disc,
        .sun_n = sun_n,
        .out_img = &img,
    };
    if (env) {
        light_oracle_scale_rgb(env->ambient.out.color, env->ambient.out.intensity, rc.amb_out);
        light_oracle_scale_rgb(env->ambient.in.color, env->ambient.in.intensity, rc.amb_in);
        light_oracle_scale_rgb(env->sun.color, env->sun.intensity, rc.sun_col);
    }

    size_t n_threads = light_oracle_thread_count(opts.parallel);
    if (n_threads <= 1U) {
        light_oracle_render_rows(nullptr, &rc);
    }
    else {
        struct worker *ws[16] = {0};
        for (size_t i = 0; i < n_threads; ++i)
            ws[i] = worker_spawn(light_oracle_render_rows, &rc);
        for (size_t i = 0; i < n_threads; ++i)
            worker_join(ws[i]);
    }

    mem_free(disc);
    return img;
}

// Fast-tier wrappers preserved for deterministic unit tests and 48x48 PRNG fuzzer.
static struct image light_oracle_render_sun(
        struct dim vp, const struct light_oracle_scene *sc,
        const struct render_light_env *env, bool hard_walls)
{
    return light_oracle_render_scene(sc, env, nullptr, 0U, (struct light_oracle_render_opts) {
        .vp = vp,
        .sun_samples = 24U,
        .hard_walls = hard_walls,
    });
}

static struct image light_oracle_render_local(
        struct dim vp, const struct light_oracle_scene *sc,
        const struct render_light_src *src, bool hard_walls)
{
    return light_oracle_render_scene(sc, nullptr, src, 1U, (struct light_oracle_render_opts) {
        .vp = vp,
        .local_u = 9U,
        .local_v = 3U,
        .hard_walls = hard_walls,
    });
}

// -----------------------------------------------------------------------------
// GPU scene helpers
// -----------------------------------------------------------------------------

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

static struct render_target *light_oracle_make_roof_world(
        struct dim roof_vp, struct render_proj roof_area, const struct light_oracle_roof *r)
{
    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = roof_vp,
        .area = make_rect(0, 0, roof_vp.w, roof_vp.h),
        .scale = { 1.0f, 1.0f },
        .fmt = render_target_fmt_r8,
    });
    if (!expect_not_null(rt)) return nullptr;
    render_target_begin(rt, rgba_black());
    size_t n = light_oracle_roof_count(r);
    if (n > 0) {
        double sx = (double) roof_vp.w / roof_area.w;
        double sy = (double) roof_vp.h / roof_area.h;
        render_layer l = render_layer_push(1);
        for (size_t i = 0; i < n; ++i) {
            struct light_oracle_rect rc = light_oracle_roof_rect(r, i);
            unit x0 = (unit) llround((rc.x0 - roof_area.x) * sx);
            unit y0 = (unit) llround((rc.y0 - roof_area.y) * sy);
            unit x1 = (unit) llround((rc.x1 - roof_area.x) * sx);
            unit y1 = (unit) llround((rc.y1 - roof_area.y) * sy);
            if (x1 > x0 && y1 > y0) {
                render_rect(l, make_rect(x0, y0, x1 - x0, y1 - y0),
                        (struct render_rect_opts) { .fill = rgba_white() });
            }
        }
        render_layer_pop();
    }
    render_target_end();
    return rt;
}

static struct render_target *light_oracle_make_roof(
        struct dim vp, const struct light_oracle_roof *r)
{
    return light_oracle_make_roof_world(
            vp, make_render_proj(0.0, 0.0, (double) vp.w, (double) vp.h), r);
}

static void light_oracle_upload_walls(
        struct render_light *rl, const struct light_oracle_wall *walls, size_t n)
{
    render_light_walls_clear(rl);
    for (size_t i = 0; i < n; ++i) {
        const struct light_oracle_wall *w = &walls[i];
        struct rgba tint = make_rgba(
                linear_to_srgb_u8(w->tint[0]),
                linear_to_srgb_u8(w->tint[1]),
                linear_to_srgb_u8(w->tint[2]), 255);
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

static void light_oracle_check_hdr(
        struct test_loc loc, struct render_light *rl, struct dim max_vp, float *scratch)
{
    test_scope_push(loc, "hdr_audit max_vp=%ldx%ld", (long) max_vp.w, (long) max_vp.h);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);

    GLuint lm_tex = render_light_tex(rl);
    GLint aw = 0, ah = 0;
    glGetTextureLevelParameteriv(lm_tex, 0, GL_TEXTURE_WIDTH, &aw);
    glGetTextureLevelParameteriv(lm_tex, 0, GL_TEXTURE_HEIGHT, &ah);
    size_t max_px = (size_t) max_vp.w * (size_t) max_vp.h;
    if (expect_gt(aw, 0) && expect_gt(ah, 0) &&
        expect_le((size_t) aw * (size_t) ah, max_px))
    {
        size_t n = (size_t) aw * (size_t) ah * 4U;
        float *buf = scratch ? scratch : mem_alloc(n * sizeof(*buf));
        glGetTextureImage(lm_tex, 0, GL_RGBA, GL_FLOAT, (GLsizei) (n * sizeof(float)), buf);
        size_t bad = 0;
        for (size_t k = 0; k < n; ++k) {
            if (!isfinite(buf[k]) || buf[k] < -1e-4f) bad++;
        }
        if (!scratch) mem_free(buf);
        expect_eq(bad, 0U);
    }
    test_scope_pop();
}

// -----------------------------------------------------------------------------
// comparison metrics & failure triptychs
// -----------------------------------------------------------------------------

static void light_oracle_diff_acc(
        uint32_t x, uint32_t y, struct rgba g, struct rgba c, int leak_thresh,
        struct light_oracle_diff *out_d, double *out_sq)
{
    int er = abs((int) g.r - (int) c.r);
    int eg = abs((int) g.g - (int) c.g);
    int eb = abs((int) g.b - (int) c.b);
    int em = locus_max(er, locus_max(eg, eb));

    *out_sq += (double) (er * er + eg * eg + eb * eb) / 3.0;
    out_d->compared++;
    if (em > leak_thresh) out_d->over_thresh++;
    if (em > out_d->max_err) {
        out_d->max_err = em;
        out_d->max_x = x;
        out_d->max_y = y;
        out_d->max_gpu = g;
        out_d->max_cpu = c;
    }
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
            light_oracle_diff_acc(x, y, g, c, leak_thresh, &d, &sq_sum);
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

static struct rgba light_oracle_heat_color(int err)
{
    // 8x amplified heatmap: black (0) -> amber (16) -> bright red (32+).
    int v = locus_bound(err * 8, 0, 255);
    uint8_t r = (uint8_t) v;
    uint8_t g = (uint8_t) ((v > 128) ? ((255 - v) * 2) : (v / 2));
    uint8_t b = (uint8_t) ((v < 64) ? (v / 2) : 0);
    return make_rgba(r, g, b, 255);
}

struct light_oracle_triptych_opts
{
    const char *label;
    const struct light_oracle_scene *sc;
    struct render_proj world_area;
    double edge_margin_px;
    const struct image *gpu;
    const struct image *cpu;
    uint32_t mark_x;
    uint32_t mark_y;
};

static void light_oracle_save_triptych(
        const struct light_oracle_triptych_opts *o, char *out_path, size_t out_cap)
{
    (void) dir_create_all(str_lit("build/oracle"));
    snprintf(out_path, out_cap, "build/oracle/%s.png", o->label);

    const uint32_t w = o->gpu->w, h = o->gpu->h, gap = 2;
    const double sx = o->world_area.w / (double) w;
    const double sy = o->world_area.h / (double) h;
    const double margin_w = o->edge_margin_px * locus_max(sx, sy);

    locus_cleanup(image_free) struct image tri = image_new(w * 3U + gap * 2U, h);
    struct rgba div_c = make_rgba(48, 60, 82, 255);
    for (uint32_t y = 0; y < h; ++y) {
        double py = o->world_area.y + ((double) y + 0.5) * sy;
        for (uint32_t x = 0; x < w; ++x) {
            struct rgba g = *image_at((struct image *) o->gpu, x, y);
            struct rgba c = *image_at((struct image *) o->cpu, x, y);
            *image_at(&tri, x, y) = g;
            *image_at(&tri, w + gap + x, y) = c;

            struct pt p = make_pt(o->world_area.x + ((double) x + 0.5) * sx, py);
            struct rgba hm;
            if (light_oracle_near_edge(o->sc, p, margin_w)) {
                hm = make_rgba(16, 26, 44, 255);
            }
            else {
                hm = light_oracle_heat_color(light_oracle_rgb_max_diff(g, c));
            }
            *image_at(&tri, (w + gap) * 2U + x, y) = hm;
        }
        for (uint32_t d = 0; d < gap; ++d) {
            *image_at(&tri, w + d, y) = div_c;
            *image_at(&tri, w * 2U + gap + d, y) = div_c;
        }
    }

    // Mark worst pixel with a small cyan crosshair on the heatmap panel.
    for (int d = -4; d <= 4; ++d) {
        if (d == 0) continue;
        int hx = (int) o->mark_x + d;
        int hy = (int) o->mark_y + d;
        if (hx >= 0 && (uint32_t) hx < w)
            *image_at(&tri, (w + gap) * 2U + (uint32_t) hx, o->mark_y) = make_rgba(56, 224, 255, 255);
        if (hy >= 0 && (uint32_t) hy < h)
            *image_at(&tri, (w + gap) * 2U + o->mark_x, (uint32_t) hy) = make_rgba(56, 224, 255, 255);
    }

    (void) image_save(&tri, make_str_cstr(out_path));
}

struct light_oracle_deep_gate
{
    double edge_margin_px;
    int raw_leak_thresh;
    double raw_max_rmse;
    size_t raw_max_leaks;
    int box_leak_thresh;
    double box_max_rmse;
    size_t box_max_leaks;
    int grad_max_excess; // <= 0 disables directional gradient check
};

struct light_oracle_deep_bufs
{
    uint32_t w, h;
    uint8_t *valid;
    uint8_t *bvalid;
    uint8_t *box_g;
    uint8_t *box_c;
};

static bool light_oracle_box3_mean(
        const struct image *gpu, const struct image *cpu,
        const struct light_oracle_deep_bufs *bufs, uint32_t x, uint32_t y,
        struct rgba *out_g, struct rgba *out_c)
{
    int gr = 0, gg = 0, gb = 0;
    int cr = 0, cg = 0, cb = 0;
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            uint32_t nx = (uint32_t) ((int) x + dx);
            uint32_t ny = (uint32_t) ((int) y + dy);
            if (!bufs->valid[(size_t) ny * bufs->w + nx]) return false;
            struct rgba g = *image_at((struct image *) gpu, nx, ny);
            struct rgba c = *image_at((struct image *) cpu, nx, ny);
            gr += g.r; gg += g.g; gb += g.b;
            cr += c.r; cg += c.g; cb += c.b;
        }
    }
    *out_g = make_rgba(
            (uint8_t) ((gr + 4) / 9), (uint8_t) ((gg + 4) / 9),
            (uint8_t) ((gb + 4) / 9), 255);
    *out_c = make_rgba(
            (uint8_t) ((cr + 4) / 9), (uint8_t) ((cg + 4) / 9),
            (uint8_t) ((cb + 4) / 9), 255);
    return true;
}

// 3x3 box-filtered mean comparison averages out zero-mean IGN dither to expose
// tiny systematic bias, center-tap cliffs, and sub-cell staircases.
static struct light_oracle_diff light_oracle_compare_box3(
        const struct image *gpu,
        const struct image *cpu,
        int leak_thresh,
        struct light_oracle_deep_bufs *bufs)
{
    struct light_oracle_diff out = {0};
    double box_sq = 0.0;
    const uint32_t w = bufs->w, h = bufs->h;

    for (uint32_t y = 2; y + 2 < h; ++y) {
        for (uint32_t x = 2; x + 2 < w; ++x) {
            struct rgba mg = {0}, mc = {0};
            if (!light_oracle_box3_mean(gpu, cpu, bufs, x, y, &mg, &mc)) continue;
            size_t idx = (size_t) y * w + x;
            bufs->bvalid[idx] = 1;
            bufs->box_g[idx * 3U + 0] = mg.r;
            bufs->box_g[idx * 3U + 1] = mg.g;
            bufs->box_g[idx * 3U + 2] = mg.b;
            bufs->box_c[idx * 3U + 0] = mc.r;
            bufs->box_c[idx * 3U + 1] = mc.g;
            bufs->box_c[idx * 3U + 2] = mc.b;
            light_oracle_diff_acc(x, y, mg, mc, leak_thresh, &out, &box_sq);
        }
    }
    if (out.compared > 0) out.rmse = sqrt(box_sq / (double) out.compared);
    return out;
}

// Directional smoothness check: catches sharp artificial cliffs/staircases inside
// smooth penumbras where |delta_gpu| >> |delta_cpu| over a 2-px stride.
static void light_oracle_compare_grad(
        const struct light_oracle_deep_bufs *bufs,
        struct light_oracle_deep_diff *out)
{
    const uint32_t w = bufs->w, h = bufs->h;
    static const int dirs[2][2] = { { 2, 0 }, { 0, 2 } };
    for (uint32_t y = 3; y + 3 < h; ++y) {
        for (uint32_t x = 3; x + 3 < w; ++x) {
            size_t i0 = (size_t) y * w + x;
            if (!bufs->bvalid[i0]) continue;
            for (size_t di = 0; di < 2; ++di) {
                uint32_t x1 = (uint32_t) ((int) x + dirs[di][0]);
                uint32_t y1 = (uint32_t) ((int) y + dirs[di][1]);
                uint32_t xm = (uint32_t) ((int) x + dirs[di][0] / 2);
                uint32_t ym = (uint32_t) ((int) y + dirs[di][1] / 2);
                size_t i1 = (size_t) y1 * w + x1;
                size_t im = (size_t) ym * w + xm;
                if (!bufs->bvalid[i1] || !bufs->bvalid[im]) continue;

                int dg = 0, dc = 0;
                for (size_t c = 0; c < 3; ++c) {
                    dg = locus_max(dg, abs((int) bufs->box_g[i1 * 3U + c] - (int) bufs->box_g[i0 * 3U + c]));
                    dc = locus_max(dc, abs((int) bufs->box_c[i1 * 3U + c] - (int) bufs->box_c[i0 * 3U + c]));
                }
                int excess = dg - dc;
                if (excess > out->grad_excess) {
                    out->grad_excess = excess;
                    out->grad_x = x;
                    out->grad_y = y;
                    out->grad_gpu = dg;
                    out->grad_cpu = dc;
                }
            }
        }
    }
}

static struct light_oracle_deep_diff light_oracle_compare_deep(
        const struct light_oracle_scene *sc,
        struct render_proj world_area,
        const struct image *gpu,
        const struct image *cpu,
        struct light_oracle_deep_gate gate)
{
    struct light_oracle_deep_diff out = {0};
    const uint32_t w = gpu->w, h = gpu->h;
    const double sx = world_area.w / (double) w;
    const double sy = world_area.h / (double) h;
    const double margin_w = gate.edge_margin_px * locus_max(sx, sy);

    struct light_oracle_deep_bufs bufs = {
        .w = w,
        .h = h,
        .valid = mem_alloc((size_t) w * (size_t) h),
        .bvalid = mem_alloc((size_t) w * (size_t) h),
        .box_g = mem_alloc((size_t) w * (size_t) h * 3U),
        .box_c = mem_alloc((size_t) w * (size_t) h * 3U),
    };
    double raw_sq = 0.0;

    for (uint32_t y = 1; y + 1 < h; ++y) {
        double py = world_area.y + ((double) y + 0.5) * sy;
        for (uint32_t x = 1; x + 1 < w; ++x) {
            struct pt p = make_pt(world_area.x + ((double) x + 0.5) * sx, py);
            if (light_oracle_near_edge(sc, p, margin_w)) continue;
            bufs.valid[(size_t) y * w + x] = 1;

            struct rgba g = *image_at((struct image *) gpu, x, y);
            struct rgba c = *image_at((struct image *) cpu, x, y);
            light_oracle_diff_acc(x, y, g, c, gate.raw_leak_thresh, &out.raw, &raw_sq);
        }
    }
    if (out.raw.compared > 0) out.raw.rmse = sqrt(raw_sq / (double) out.raw.compared);

    out.box = light_oracle_compare_box3(gpu, cpu, gate.box_leak_thresh, &bufs);
    if (gate.grad_max_excess > 0)
        light_oracle_compare_grad(&bufs, &out);

    mem_free(bufs.bvalid);
    mem_free(bufs.box_c);
    mem_free(bufs.box_g);
    mem_free(bufs.valid);
    return out;
}

static void light_oracle_check_deep(
        struct test_loc loc,
        const char *label,
        const struct light_oracle_scene *sc,
        struct render_proj world_area,
        const struct image *gpu,
        const struct image *cpu,
        struct light_oracle_deep_gate gate)
{
    struct light_oracle_deep_diff d =
            light_oracle_compare_deep(sc, world_area, gpu, cpu, gate);
    bool will_fail = d.raw.compared == 0U || d.box.compared == 0U
        || d.raw.rmse > gate.raw_max_rmse || d.raw.over_thresh > gate.raw_max_leaks
        || d.box.rmse > gate.box_max_rmse || d.box.over_thresh > gate.box_max_leaks
        || (gate.grad_max_excess > 0 && d.grad_excess > gate.grad_max_excess);

    char dump[256] = {0};
    if (will_fail) {
        uint32_t mx = (d.box.over_thresh > gate.box_max_leaks || d.box.rmse > gate.box_max_rmse)
            ? d.box.max_x : d.raw.max_x;
        uint32_t my = (d.box.over_thresh > gate.box_max_leaks || d.box.rmse > gate.box_max_rmse)
            ? d.box.max_y : d.raw.max_y;
        light_oracle_save_triptych(&(struct light_oracle_triptych_opts) {
            .label = label, .sc = sc, .world_area = world_area,
            .edge_margin_px = gate.edge_margin_px,
            .gpu = gpu, .cpu = cpu, .mark_x = mx, .mark_y = my,
        }, dump, sizeof(dump));
    }

    test_scope_push(
            loc,
            "%s raw(rmse=%.2f max=%d@(%u,%u) over=%zu) "
            "box3(rmse=%.2f max=%d@(%u,%u) over=%zu) "
            "grad(exc=%d gpu=%d cpu=%d@(%u,%u))%s%s",
            label,
            d.raw.rmse, d.raw.max_err, d.raw.max_x, d.raw.max_y, d.raw.over_thresh,
            d.box.rmse, d.box.max_err, d.box.max_x, d.box.max_y, d.box.over_thresh,
            d.grad_excess, d.grad_gpu, d.grad_cpu, d.grad_x, d.grad_y,
            dump[0] ? " dump=" : "", dump);
    expect_gt(d.raw.compared, 0U);
    expect_gt(d.box.compared, 0U);
    expect_le(d.raw.rmse, gate.raw_max_rmse);
    expect_le(d.raw.over_thresh, gate.raw_max_leaks);
    expect_le(d.box.rmse, gate.box_max_rmse);
    expect_le(d.box.over_thresh, gate.box_max_leaks);
    if (gate.grad_max_excess > 0)
        expect_le(d.grad_excess, gate.grad_max_excess);
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// shared fuzz scene helpers
// -----------------------------------------------------------------------------

struct light_oracle_fuzz_walls
{
    struct light_oracle_wall v[16];
    size_t len;
};

static void light_oracle_fuzz_rand_tint(struct test_fuzz *fz, float out_tint[3])
{
    static const uint8_t palette[][3] = {
        { 255,  60,  40 },
        {  40, 220, 255 },
        { 255, 190,  40 },
        {  90, 255, 120 },
        { 180,  90, 255 },
    };
    const uint8_t *rgb = palette[test_fuzz_index(fz, array_len(palette))];
    for (int c = 0; c < 3; ++c) out_tint[c] = srgb_u8_to_linear(rgb[c]);
}
