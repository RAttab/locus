/* vis_test.c
   Rémi Attab (remi.attab@gmail.com), 06 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// brute-force ray-cast & geometric invariant oracle
// -----------------------------------------------------------------------------

static bool vis_test_ray_seg(
        struct pt origin, struct pt dir, struct pt a, struct pt b, double *out_t)
{
    _Float128 ax = (_Float128) a.x - (_Float128) origin.x;
    _Float128 ay = (_Float128) a.y - (_Float128) origin.y;
    _Float128 bx = (_Float128) b.x - (_Float128) origin.x;
    _Float128 by = (_Float128) b.y - (_Float128) origin.y;
    _Float128 v2x = bx - ax;
    _Float128 v2y = by - ay;
    _Float128 len2 = v2x * v2x + v2y * v2y;
    if (len2 == 0) return false;

    _Float128 denom = (_Float128) dir.x * v2y - (_Float128) dir.y * v2x;
    if (denom == 0) return false;

    _Float128 t1 = (ax * v2y - ay * v2x) / denom;
    _Float128 t2 = (ax * (_Float128) dir.y - ay * (_Float128) dir.x) / denom;
    if (t1 <= 0 || t2 < -1e-24 || t2 > 1 + 1e-24) return false;
    *out_t = (double) t1;
    return true;
}

static double vis_test_norm_angle(double a)
{
    double two_pi = 2.0 * M_PI;
    a = fmod(a, two_pi);
    if (a < 0.0) a += two_pi;
    return a;
}

static bool vis_test_angle_in_cone(double a, double dir, double spread)
{
    double d = vis_test_norm_angle(a - dir);
    if (d > M_PI) d -= 2.0 * M_PI;
    return fabs(d) <= spread + 1e-9;
}

static bool vis_test_ray_near_endpoint(
        struct pt origin,
        struct pt dir,
        const struct vis_seg *segs,
        size_t len,
        const struct pt *poly_pts,
        size_t poly_len)
{
    double a_dir = atan2(dir.y, dir.x);
    for (size_t i = 0; i < len; ++i) {
        struct pt p[2] = { segs[i].a, segs[i].b };
        for (size_t k = 0; k < 2; ++k) {
            struct pt d = pt_sub(p[k], origin);
            if (pt_len2(d) <= 1e-18) continue;
            double da = fabs(vis_test_norm_angle(atan2(d.y, d.x) - a_dir));
            if (da > M_PI) da = 2.0 * M_PI - da;
            if (da < 1e-5) return true;
        }
    }
    for (size_t i = 0; i < poly_len; ++i) {
        struct pt d = pt_sub(poly_pts[i], origin);
        if (pt_len2(d) <= 1e-18) continue;
        double da = fabs(vis_test_norm_angle(atan2(d.y, d.x) - a_dir));
        if (da > M_PI) da = 2.0 * M_PI - da;
        if (da < 1e-5) return true;
    }
    return false;
}

static void vis_test_append_enclosure(
        struct pt origin, struct vis_opts opts, vis_seg_arr *all)
{
    locus_cleanup(poly_free) struct poly enc = {0};
    if (opts.max_radius > 0.0) {
        poly_add_ellipse(
                &enc, origin, opts.max_radius, opts.max_radius,
                0.0, opts.tol, poly_ring_outer);
    }
    if (bbox_finite(opts.bounds) &&
        origin.x > opts.bounds.x0 && origin.x < opts.bounds.x1 &&
        origin.y > opts.bounds.y0 && origin.y < opts.bounds.y1) {
        poly_add_rect(
                &enc, opts.bounds.x0, opts.bounds.y0,
                bbox_w(opts.bounds), bbox_h(opts.bounds), poly_ring_outer);
    }
    vis_seg_add_poly(all, &enc);
}

static double vis_test_brute_ray(
        struct pt origin,
        struct pt dir,
        const struct vis_seg *segs,
        size_t len)
{
    double best = INFINITY;
    for (size_t s = 0; s < len; ++s) {
        struct pt ar = pt_sub(segs[s].a, origin);
        struct pt br = pt_sub(segs[s].b, origin);
        _Float128 c = (_Float128) ar.x * (_Float128) br.y - (_Float128) ar.y * (_Float128) br.x;
        if (c == 0) continue;
        _Float128 dx = (_Float128) br.x - (_Float128) ar.x;
        _Float128 dy = (_Float128) br.y - (_Float128) ar.y;
        double max_c = locus_max(
                locus_max(fabs(ar.x), fabs(ar.y)),
                locus_max(fabs(br.x), fabs(br.y)));
        _Float128 tol = (_Float128) 0x1p-49 * (_Float128) max_c;
        if ((c * c) <= (tol * tol) * (dx * dx + dy * dy)) continue;
        double t = 0.0;
        if (vis_test_ray_seg(origin, dir, segs[s].a, segs[s].b, &t))
            best = fmin(best, t);
    }
    return best;
}

static double vis_test_origin_ulp_rad(struct pt origin)
{
    double ux = fmax(
            fabs(nextafter(origin.x, INFINITY) - origin.x),
            fabs(origin.x - nextafter(origin.x, -INFINITY)));
    double uy = fmax(
            fabs(nextafter(origin.y, INFINITY) - origin.y),
            fabs(origin.y - nextafter(origin.y, -INFINITY)));
    return hypot(ux, uy);
}

static bool vis_test_world_collapsed_ray(
        struct pt origin,
        double ang,
        const struct vis_seg *segs,
        size_t len,
        struct vis_opts opts,
        bool check_bounds,
        struct pt *out_hit)
{
    struct pt dir = make_pt(cos(ang), sin(ang));
    double best_t = vis_test_brute_ray(origin, dir, segs, len);
    if (!isfinite(best_t)) return false;

    struct pt p = pt_madd(origin, dir, best_t);
    if (check_bounds) {
        p.x = locus_bound(p.x, opts.bounds.x0, opts.bounds.x1);
        p.y = locus_bound(p.y, opts.bounds.y0, opts.bounds.y1);
    }
    *out_hit = p;
    return true;
}

static double vis_test_ring_area(const struct pt *pts, size_t n, struct pt origin)
{
    double sum = 0.0;
    for (size_t i = 0; i < n; ++i) {
        struct pt a = pt_sub(pts[i], origin);
        struct pt b = pt_sub(pts[(i + 1 == n) ? 0 : (i + 1)], origin);
        sum += pt_cross(a, b);
    }
    return 0.5 * sum;
}

struct vis_probe_ctx
{
    struct pt origin;
    const struct vis_seg *all;
    size_t all_len;
    struct vis_opts opts;
    bool use_cone;
    bool check_bounds;
    struct pt chord_a;
    struct pt chord_b;
    struct pt opp_dir;
    bool line_mode;
    bool collect_only;
    bool opp_only;
    double ulp_tol;
};

static bool vis_test_probe_ep_rays(
        const struct vis_probe_ctx *ctx, struct pt ep, struct pt *farthest)
{
    struct pt d = pt_sub(ep, ctx->origin);
    if (pt_len2(d) <= 1e-18) return true;

    double best_r2 = farthest ? pt_dist2(ctx->origin, *farthest) : 0.0;
    double base_a = atan2(d.y, d.x);
    static constexpr double offs[] = { -1e-6, 0.0, 1e-6 };
    for (size_t oi = 0; oi < array_len(offs); ++oi) {
        double a = base_a + offs[oi];
        if (ctx->use_cone && !vis_test_angle_in_cone(a, ctx->opts.dir, ctx->opts.spread))
            continue;
        struct pt hit = {0};
        if (!vis_test_world_collapsed_ray(
                    ctx->origin, a, ctx->all, ctx->all_len, ctx->opts, ctx->check_bounds, &hit)) {
            return false;
        }
        if (farthest &&
            (!ctx->opp_only || pt_dot(pt_sub(hit, ctx->origin), ctx->opp_dir) <= 0.0)) {
            double r2 = pt_dist2(ctx->origin, hit);
            if (r2 > best_r2) {
                best_r2 = r2;
                *farthest = hit;
            }
        }
        if (ctx->collect_only) continue;
        double dist = ctx->line_mode
            ? geom_test_pt_seg_dist(hit, ctx->chord_a, ctx->chord_b)
            : pt_dist(ctx->chord_a, hit);
        if (dist > ctx->ulp_tol) return false;
    }
    return true;
}

static bool vis_test_probe_endpoints(
        const struct vis_probe_ctx *ctx,
        const struct vis_seg *segs,
        size_t len,
        struct pt *farthest)
{
    for (size_t s = 0; s < len; ++s) {
        if (!vis_test_probe_ep_rays(ctx, segs[s].a, farthest) ||
            !vis_test_probe_ep_rays(ctx, segs[s].b, farthest)) {
            return false;
        }
    }
    return true;
}

static bool vis_test_slit_sides_collapsed(
        const struct vis_probe_ctx *ctx, struct pt farthest)
{
    double r_far = pt_dist(ctx->origin, farthest);
    if (r_far <= 2.0 * ctx->ulp_tol) return true;

    double ang_far = atan2(farthest.y - ctx->origin.y, farthest.x - ctx->origin.x);
    double d_ang = fmin(0.25 * M_PI, (2.0 * ctx->ulp_tol) / r_far);
    static constexpr double signs[2] = { -1.0, 1.0 };
    for (size_t i = 0; i < array_len(signs); ++i) {
        double a = ang_far + signs[i] * d_ang;
        if (ctx->use_cone && !vis_test_angle_in_cone(a, ctx->opts.dir, ctx->opts.spread))
            continue;
        struct pt hit = {0};
        if (!vis_test_world_collapsed_ray(
                    ctx->origin, a, ctx->all, ctx->all_len, ctx->opts, ctx->check_bounds, &hit)) {
            return false;
        }
        if (geom_test_pt_seg_dist(hit, ctx->chord_a, ctx->chord_b) > ctx->ulp_tol)
            return false;
        if (r_far > 8.0 * ctx->ulp_tol && pt_dist(ctx->origin, hit) > 0.6 * r_far)
            return false;
    }
    return true;
}

static bool vis_test_sliver_world_collapsed(
        struct vis_probe_ctx *ctx,
        const struct pt *hits,
        size_t n_rays,
        const struct vis_seg *segs,
        size_t len,
        struct pt farthest)
{
    ctx->collect_only = true;
    if (!vis_test_probe_endpoints(ctx, segs, len, &farthest))
        return false;

    double far_r = pt_dist(ctx->origin, farthest);
    struct pt opp = ctx->origin;
    if (far_r > ctx->ulp_tol) {
        ctx->opp_only = true;
        ctx->opp_dir = pt_sub(farthest, ctx->origin);
        double opp_r2 = 0.0;
        for (size_t i = 0; i < n_rays; ++i) {
            if (pt_dot(pt_sub(hits[i], ctx->origin), ctx->opp_dir) > 0.0) continue;
            double r2 = pt_dist2(ctx->origin, hits[i]);
            if (r2 > opp_r2) { opp_r2 = r2; opp = hits[i]; }
        }
        if (!vis_test_probe_endpoints(ctx, segs, len, &opp))
            return false;
        ctx->opp_only = false;
    }

    double opp_r = pt_dist(ctx->origin, opp);
    bool narrow_chord = ctx->use_cone && ctx->opts.spread < 0.5 * M_PI &&
            pt_dist(hits[0], hits[n_rays - 1]) > ctx->ulp_tol &&
            opp_r <= ctx->ulp_tol &&
            far_r <= fmax(
                    pt_dist(ctx->origin, hits[0]),
                    pt_dist(ctx->origin, hits[n_rays - 1])) + ctx->ulp_tol;
    if (narrow_chord) {
        ctx->chord_a = hits[0];
        ctx->chord_b = hits[n_rays - 1];
    }
    else {
        if (far_r <= ctx->ulp_tol) return false;
        ctx->chord_a = opp;
        ctx->chord_b = farthest;
        if (geom_test_pt_seg_dist(ctx->origin, ctx->chord_a, ctx->chord_b) > ctx->ulp_tol)
            return false;
    }

    ctx->line_mode = true;
    ctx->collect_only = false;
    for (size_t i = 0; i < n_rays; ++i) {
        if (geom_test_pt_seg_dist(hits[i], ctx->chord_a, ctx->chord_b) > ctx->ulp_tol)
            return false;
    }
    if (!vis_test_probe_endpoints(ctx, segs, len, nullptr))
        return false;

    // Allow 1-ULP pt_madd jitter perpendicular to [chord_a, chord_b] on zero-width chords.
    double chord_len = pt_dist(ctx->chord_a, ctx->chord_b);
    double area_eps = 0.5 * ctx->ulp_tol * fmax(0.25 * ctx->ulp_tol, chord_len);
    struct pt wedge[3] = { ctx->chord_a, ctx->chord_b, ctx->origin };
    if (vis_test_ring_area(hits, n_rays + 1, ctx->origin) > area_eps ||
        vis_test_ring_area(wedge, array_len(wedge), ctx->origin) > area_eps) {
        return false;
    }

    if (pt_dist(ctx->chord_a, ctx->origin) <= ctx->ulp_tol ||
        pt_dist(ctx->chord_b, ctx->origin) <= ctx->ulp_tol ||
        !ctx->use_cone || ctx->opts.spread >= 0.5 * M_PI || opp_r > ctx->ulp_tol) {
        if (!vis_test_slit_sides_collapsed(ctx, farthest)) return false;
        if (opp_r > 2.0 * ctx->ulp_tol && !vis_test_slit_sides_collapsed(ctx, opp))
            return false;
    }
    return true;
}

static bool vis_test_world_collapsed(
        struct pt origin,
        const struct vis_seg *segs,
        size_t len,
        struct vis_opts opts,
        bool use_cone)
{
    if (use_cone && opts.spread < 1e-12) return true;

    locus_cleanup(arr_cleanup) vis_seg_arr all = {0};
    if (len) arr_append(&all, segs, len);
    vis_test_append_enclosure(origin, opts, &all);

    bool check_bounds = bbox_finite(opts.bounds) &&
        origin.x > opts.bounds.x0 && origin.x < opts.bounds.x1 &&
        origin.y > opts.bounds.y0 && origin.y < opts.bounds.y1;

    double origin_scale = fmax(1.0, fmax(fabs(origin.x), fabs(origin.y)));
    double ulp_tol = 4.0 * DBL_EPSILON * origin_scale;
    struct pt ref = origin;
    bool have_ref = !use_cone;
    bool pt_collapsed = true;
    struct pt farthest = origin;
    double farthest_r2 = 0.0;

    constexpr size_t n_rays = 32;
    struct pt hits[n_rays + 1];
    for (size_t i = 0; i < n_rays; ++i) {
        double a = use_cone
            ? (opts.dir - opts.spread + (2.0 * opts.spread * (double) i) / (double) (n_rays - 1))
            : ((2.0 * M_PI * (double) i) / (double) n_rays);
        if (!vis_test_world_collapsed_ray(
                    origin, a, all.v, all.len, opts, check_bounds, &hits[i])) {
            return false;
        }
        if (!have_ref) { ref = hits[i]; have_ref = true; }
        if (pt_dist(ref, hits[i]) > ulp_tol) pt_collapsed = false;
        double r2 = pt_dist2(origin, hits[i]);
        if (r2 > farthest_r2) { farthest_r2 = r2; farthest = hits[i]; }
    }
    hits[n_rays] = origin;

    struct vis_probe_ctx ctx = {
        .origin = origin,
        .all = all.v,
        .all_len = all.len,
        .opts = opts,
        .use_cone = use_cone,
        .check_bounds = check_bounds,
        .chord_a = ref,
        .chord_b = ref,
        .ulp_tol = ulp_tol,
    };
    if (pt_collapsed && vis_test_probe_endpoints(&ctx, segs, len, nullptr))
        return true;

    return vis_test_sliver_world_collapsed(&ctx, hits, n_rays, segs, len, farthest);
}

static bool vis_test_ray_seg_graze(
        struct pt origin,
        struct pt dir,
        struct pt a,
        struct pt b,
        double ulp_rad,
        double *out_t)
{
    _Float128 ax = (_Float128) a.x - (_Float128) origin.x;
    _Float128 ay = (_Float128) a.y - (_Float128) origin.y;
    _Float128 bx = (_Float128) b.x - (_Float128) origin.x;
    _Float128 by = (_Float128) b.y - (_Float128) origin.y;
    _Float128 v2x = bx - ax;
    _Float128 v2y = by - ay;
    _Float128 denom = (_Float128) dir.x * v2y - (_Float128) dir.y * v2x;
    if (denom <= 0) return false;

    _Float128 dot_a = (-ax) * v2x + (-ay) * v2y;
    _Float128 dot_b = bx * v2x + by * v2y;
    if (dot_a <= 0 || dot_b <= 0) return false;

    _Float128 t2 = (ax * (_Float128) dir.y - ay * (_Float128) dir.x) / denom;
    if (t2 < -1e-24 || t2 > 1 + 1e-24) return false;

    _Float128 o = ax * v2y - ay * v2x;
    _Float128 t1 = o / denom;
    if (t1 > 0 || -t1 > (_Float128) ulp_rad * 1e5) return false;

    _Float128 len = (_Float128) hypot((double) v2x, (double) v2y);
    _Float128 abs_o = (o < 0) ? -o : o;
    if (abs_o > (_Float128) ulp_rad * len) return false;

    *out_t = 0.0;
    return true;
}

static void vis_test_record_hit(
        double t, uint32_t edge, double *best_t, uint32_t *best_edge, size_t *hits)
{
    if (t < *best_t) {
        *best_t = t;
        *best_edge = edge;
    }
    (*hits)++;
}

static size_t vis_test_ray_poly(
        struct pt origin,
        struct pt dir,
        const struct pt *pts,
        uint32_t len,
        double coord_eps,
        uint32_t target_idx,
        double *out_best_t,
        uint32_t *out_hit_edge)
{
    double best_poly = INFINITY;
    uint32_t hit_edge = UINT32_MAX;
    size_t poly_hits = 0;
    double best_graze = INFINITY;
    uint32_t graze_edge = UINT32_MAX;
    size_t graze_hits = 0;
    double t_eps = fmax(1e-9, 1000.0 * coord_eps);
    double ulp_rad = vis_test_origin_ulp_rad(origin);

    for (uint32_t k = 0; k < len; ++k) {
        double t = 0.0;
        struct pt p0 = pts[k];
        struct pt p1 = pts[(k + 1 == len) ? 0 : (k + 1)];
        if (pt_eq(p0, origin) || pt_eq(p1, origin)) continue;
        if (!vis_test_ray_seg(origin, dir, p0, p1, &t)) {
            if (k != target_idx &&
                vis_test_ray_seg_graze(origin, dir, p0, p1, ulp_rad, &t)) {
                vis_test_record_hit(t, k, &best_graze, &graze_edge, &graze_hits);
            }
            continue;
        }

        struct pt d01 = pt_sub(p1, p0);
        bool origin_between =
            pt_dot(pt_sub(origin, p0), d01) > 0.0 &&
            pt_dot(pt_sub(p1, origin), d01) > 0.0;
        if (k != target_idx && t <= t_eps && origin_between &&
            fabs(pt_orient(p0, p1, origin)) <= coord_eps * pt_dist(p0, p1)) {
            vis_test_record_hit(t, k, &best_graze, &graze_edge, &graze_hits);
            continue;
        }
        vis_test_record_hit(t, k, &best_poly, &hit_edge, &poly_hits);
    }

    if (poly_hits == 0 && target_idx == UINT32_MAX && graze_hits > 0) {
        *out_best_t = best_graze;
        *out_hit_edge = graze_edge;
        return graze_hits;
    }

    *out_best_t = best_poly;
    *out_hit_edge = hit_edge;
    return poly_hits;
}

static bool vis_test_near_ring_edge(
        const struct pt *pts, uint32_t len, struct pt q, double eps)
{
    for (uint32_t i = 0; i < len; ++i) {
        struct pt a = pts[i];
        struct pt b = pts[(i + 1 == len) ? 0 : (i + 1)];
        if (geom_test_pt_seg_dist(q, a, b) <= eps) return true;
    }
    return false;
}

static bool vis_test_near_cone_edge(double ang, struct vis_opts opts, double ang_eps)
{
    double b0 = vis_test_norm_angle(ang - (opts.dir - opts.spread));
    if (b0 > M_PI) b0 = 2.0 * M_PI - b0;
    double b1 = vis_test_norm_angle(ang - (opts.dir + opts.spread));
    if (b1 > M_PI) b1 = 2.0 * M_PI - b1;
    return b0 < ang_eps || b1 < ang_eps;
}

static double vis_test_min_vert_dist(struct pt origin, const struct pt *pts, uint32_t len)
{
    double best = INFINITY;
    for (uint32_t i = 0; i < len; ++i) {
        if (pt_eq(pts[i], origin)) continue;
        best = fmin(best, pt_dist(origin, pts[i]));
    }
    return isfinite(best) ? best : 0.0;
}

static bool vis_test_eff_cone(struct vis_opts opts)
{
    if (!(opts.spread > 0.0 && opts.spread < M_PI)) return false;
    struct pt u0 = make_pt(cos(opts.dir - opts.spread), sin(opts.dir - opts.spread));
    struct pt u1 = make_pt(cos(opts.dir + opts.spread), sin(opts.dir + opts.spread));
    _Float128 c = (_Float128) u0.x * (_Float128) u1.y - (_Float128) u0.y * (_Float128) u1.x;
    _Float128 d = (_Float128) u0.x * (_Float128) u1.x + (_Float128) u0.y * (_Float128) u1.y;
    return !(opts.spread > 0.5 * M_PI && d > 0 && c >= -(_Float128) 1e-12);
}

struct vis_test_ray_ctx
{
    struct pt origin;
    const struct vis_seg *all_segs;
    size_t all_len;
    struct vis_opts opts;
    const struct poly *out;
    const struct pt *pts;
    uint32_t r_len;
    bool use_cone;
    bool has_apex;
    double span;
    double eps;
    double coord_eps;
    double origin_scale;
};

static void vis_test_check_ray_match(
        const struct vis_test_ray_ctx *rc, struct pt dir,
        uint32_t target_idx, bool check_contains)
{
    double best_brute = vis_test_brute_ray(rc->origin, dir, rc->all_segs, rc->all_len);
    double best_poly = INFINITY;
    uint32_t hit_edge = UINT32_MAX;
    size_t poly_hits = vis_test_ray_poly(
            rc->origin, dir, rc->pts, rc->r_len, rc->coord_eps,
            target_idx, &best_poly, &hit_edge);

    expect_eq(poly_hits, 1U);
    expect(isfinite(best_brute));
    if (poly_hits != 1U || !isfinite(best_brute) || hit_edge >= rc->r_len) return;

    struct pt ea = rc->pts[hit_edge];
    struct pt eb = rc->pts[(hit_edge + 1 == rc->r_len) ? 0 : (hit_edge + 1)];
    double ab_len = pt_dist(ea, eb);
    double sin_inc = ab_len > 0.0
        ? fabs(pt_cross(dir, pt_sub(eb, ea))) / ab_len : 1.0;
    double quant_eps = (4.0 * DBL_EPSILON * rc->origin_scale) / fmax(sin_inc, 1e-5);
    expect_near(best_poly, best_brute,
            fmax(fmax(1e-6, best_brute * 1e-6), fmax(rc->eps, quant_eps)));

    if (!check_contains) return;
    if (best_brute > 4.0 * rc->eps) {
        struct pt q_in = pt_madd(rc->origin, dir, 0.5 * best_brute);
        if (!vis_test_near_ring_edge(rc->pts, rc->r_len, q_in, rc->eps))
            expect(poly_contains(rc->out, q_in));
    }
    struct pt q_behind = pt_madd(
            rc->origin, dir, best_brute + fmax(4.0 * rc->eps, 0.25 * best_brute));
    if (pt_finite(q_behind) && !vis_test_near_ring_edge(rc->pts, rc->r_len, q_behind, rc->eps))
        expect(!poly_contains(rc->out, q_behind));
}

static bool vis_test_ray_in_cw_sector(struct pt dir, struct pt a, struct pt b)
{
    _Float128 ca = (_Float128) a.x * (_Float128) b.y - (_Float128) a.y * (_Float128) b.x;
    _Float128 c1 = (_Float128) a.x * (_Float128) dir.y - (_Float128) a.y * (_Float128) dir.x;
    _Float128 c2 = (_Float128) dir.x * (_Float128) b.y - (_Float128) dir.y * (_Float128) b.x;
    if (ca > 0) return c1 >= 0 && c2 >= 0;
    if (ca == 0) {
        _Float128 ab_dot = (_Float128) a.x * (_Float128) b.x +
                (_Float128) a.y * (_Float128) b.y;
        _Float128 ad_dot = (_Float128) a.x * (_Float128) dir.x +
                (_Float128) a.y * (_Float128) dir.y;
        return (ab_dot >= 0) ? (c1 == 0 && ad_dot > 0) : (c1 >= 0);
    }
    return !(c2 < 0 && c1 < 0);
}

static bool vis_test_ray_collapses_half_ulp(struct pt origin, struct pt dir, double t)
{
    if (pt_eq(pt_madd(origin, dir, t), origin)) return true;
    double dx = dir.x * t;
    double dy = dir.y * t;
    double hx = 0.5 * fabs(
            nextafter(origin.x, dx >= 0.0 ? INFINITY : -INFINITY) - origin.x);
    double hy = 0.5 * fabs(
            nextafter(origin.y, dy >= 0.0 ? INFINITY : -INFINITY) - origin.y);
    // Allow the closed 0.5-ULP tie boundary: at an odd-LSB origin, double
    // rounding of a noded split point can push a boundary-wall intercept from
    // 0.5*ulp + eps (rounding UP to origin + 1 ULP) below 0.5*ulp (onto origin).
    return fabs(dx) <= hx && fabs(dy) <= hy;
}

static bool vis_test_collapsed_cone_edge(
        struct pt origin,
        struct pt dir,
        struct pt b_rel,
        double bound_ang,
        bool is_umin,
        const struct vis_seg *all_segs,
        size_t all_len)
{
    struct pt u_bound = make_pt(cos(bound_ang), sin(bound_ang));
    double t_bound = vis_test_brute_ray(origin, u_bound, all_segs, all_len);
    if (!isfinite(t_bound) || !vis_test_ray_collapses_half_ulp(origin, u_bound, t_bound))
        return false;
    return is_umin
        ? vis_test_ray_in_cw_sector(dir, u_bound, b_rel)
        : vis_test_ray_in_cw_sector(dir, b_rel, u_bound);
}

// Checks whether a missing polygon hit lies inside a sub-ULP world-quantized
// sector where a cone boundary hit or interior corner rounded onto origin.
static bool vis_test_ray_in_collapsed_edge(
        const struct vis_test_ray_ctx *rc, struct pt dir, double best_brute)
{
    double best_poly = INFINITY;
    uint32_t hit_edge = UINT32_MAX;
    if (vis_test_ray_poly(
                rc->origin, dir, rc->pts, rc->r_len, rc->coord_eps,
                UINT32_MAX, &best_poly, &hit_edge) != 0) {
        return false;
    }

    struct pt h_rel = make_pt(dir.x * best_brute, dir.y * best_brute);
    double rad = vis_test_origin_ulp_rad(rc->origin);

    for (uint32_t k = 0; k < rc->r_len; ++k) {
        struct pt p0 = rc->pts[k];
        struct pt p1 = rc->pts[(k + 1 == rc->r_len) ? 0 : (k + 1)];
        bool eq0 = pt_eq(p0, rc->origin);
        bool eq1 = pt_eq(p1, rc->origin);
        if (eq0 == eq1) continue;

        struct pt b_rel = eq0 ? pt_sub(p1, rc->origin) : pt_sub(p0, rc->origin);
        if (pt_is_nil(b_rel)) continue;
        if (geom_test_pt_seg_dist(h_rel, pt_nil(), b_rel) > rad) continue;

        if (rc->use_cone && k == rc->r_len - 1) {
            if (vis_test_collapsed_cone_edge(
                        rc->origin, dir, b_rel, rc->opts.dir - rc->opts.spread,
                        true, rc->all_segs, rc->all_len)) {
                return true;
            }
            continue;
        }
        if (rc->use_cone && k == rc->r_len - 2) {
            if (vis_test_collapsed_cone_edge(
                        rc->origin, dir, b_rel, rc->opts.dir + rc->opts.spread,
                        false, rc->all_segs, rc->all_len)) {
                return true;
            }
            continue;
        }

        struct pt prev = rc->pts[(k == 0) ? (rc->r_len - 1) : (k - 1)];
        struct pt next = rc->pts[(k + 2) % rc->r_len];
        struct pt a_rel = eq0 ? pt_sub(prev, rc->origin) : b_rel;
        struct pt c_rel = eq0 ? b_rel : pt_sub(next, rc->origin);
        if (vis_test_ray_in_cw_sector(dir, a_rel, c_rel)) return true;
    }
    return false;
}

static void vis_test_check_sweep_rays(
        struct test_loc loc, const struct vis_test_ray_ctx *rc)
{
    test_scope_push(loc, "verts=%u", rc->r_len);
    double min_d = vis_test_min_vert_dist(rc->origin, rc->pts, rc->r_len);
    double cone_eps = fmax(1e-5, rc->coord_eps / fmax(min_d, rc->coord_eps));
    double phase = rc->pts[0].x * 0.13 + rc->pts[0].y * 0.07;
    constexpr size_t n_ang = 32;
    for (size_t i = 0; i < n_ang; ++i) {
        double ang = (i < 16)
            ? ((2.0 * M_PI * (double) i) / 16.0)
            : (i < 24)
            ? vis_test_norm_angle((double) (i - 15) * 2.39996322972865332 + phase)
            : (rc->use_cone
                ? (rc->opts.dir - rc->opts.spread + (2.0 * rc->opts.spread * (double) (i - 23)) / 9.0)
                : vis_test_norm_angle((double) i * 1.6180339887498949 + phase));
        struct pt dir = make_pt(cos(ang), sin(ang));
        if (vis_test_ray_near_endpoint(rc->origin, dir, rc->all_segs, rc->all_len, rc->pts, rc->r_len))
            continue;
        if (rc->use_cone && vis_test_near_cone_edge(ang, rc->opts, cone_eps)) continue;

        bool in_cone = !rc->use_cone || vis_test_angle_in_cone(ang, rc->opts.dir, rc->opts.spread);
        if (!in_cone) {
            double best_poly = INFINITY;
            uint32_t hit_edge = UINT32_MAX;
            size_t poly_hits = vis_test_ray_poly(
                    rc->origin, dir, rc->pts, rc->r_len, rc->coord_eps,
                    UINT32_MAX, &best_poly, &hit_edge);
            if (rc->has_apex) {
                expect_eq(poly_hits, 0U);
            }
            else if (poly_hits != 0U) {
                // Reflex cone unwrapped onto a shared vertex P (!has_apex): rays inside
                // the collapsed excluded wedge can hit the unwrapped wall edge once.
                vis_test_check_ray_match(rc, dir, UINT32_MAX, false);
            }
            struct pt q_out = pt_madd(rc->origin, dir, 0.5 * fmax(1.0, rc->span));
            if (!vis_test_near_ring_edge(rc->pts, rc->r_len, q_out, rc->eps))
                expect(!poly_contains(rc->out, q_out));
            continue;
        }

        double best_brute = vis_test_brute_ray(rc->origin, dir, rc->all_segs, rc->all_len);
        if (isfinite(best_brute) && pt_eq(pt_madd(rc->origin, dir, best_brute), rc->origin))
            continue;
        if (isfinite(best_brute) && vis_test_ray_in_collapsed_edge(rc, dir, best_brute))
            continue;

        vis_test_check_ray_match(rc, dir, UINT32_MAX, true);
    }
    test_scope_pop();
}

static void vis_test_check_edge_rays(const struct vis_test_ray_ctx *rc)
{
    for (uint32_t i = 0; i < rc->r_len; ++i) {
        struct pt a = rc->pts[i];
        struct pt b = rc->pts[(i + 1 == rc->r_len) ? 0 : (i + 1)];
        if (pt_dist(rc->origin, a) <= 1e-9 || pt_dist(rc->origin, b) <= 1e-9) continue;
        if (fabs(pt_orient(rc->origin, a, b)) <= rc->coord_eps * pt_dist(a, b)) continue;

        long double mx = 0.5L * (((long double) a.x - (long double) rc->origin.x) +
                                 ((long double) b.x - (long double) rc->origin.x));
        long double my = 0.5L * (((long double) a.y - (long double) rc->origin.y) +
                                 ((long double) b.y - (long double) rc->origin.y));
        long double ml = hypotl(mx, my);
        struct pt dir = (ml > 0.0L && isfinite((double) ml))
            ? make_pt((double) (mx / ml), (double) (my / ml)) : pt_nil();
        if (pt_is_nil(dir)) continue;

        double ang = atan2(dir.y, dir.x);
        if (rc->use_cone && !vis_test_angle_in_cone(ang, rc->opts.dir, rc->opts.spread - 1e-5))
            continue;
        if (vis_test_ray_near_endpoint(rc->origin, dir, rc->all_segs, rc->all_len, rc->pts, rc->r_len))
            continue;

        vis_test_check_ray_match(rc, dir, i, false);
    }
}

static void vis_check_tri_and_clean(
        const struct poly *out, double area, double span, double coord_eps)
{
    locus_cleanup(mesh_free) struct mesh mesh = {0};
    bool tri_ok = poly_triangulate(out, &mesh);
    expect(tri_ok);
    if (tri_ok) {
        expect_gt(mesh.elems.len, 0U);
        double tri_area = 0.0;
        for (size_t i = 0; i + 2 < mesh.elems.len; i += 3) {
            struct pt a = mesh_vert_pt(mesh.verts.v[mesh.elems.v[i]]);
            struct pt b = mesh_vert_pt(mesh.verts.v[mesh.elems.v[i + 1]]);
            struct pt c = mesh_vert_pt(mesh.verts.v[mesh.elems.v[i + 2]]);
            tri_area += 0.5 * fabs(pt_orient(a, b, c));
        }
        expect_near(tri_area, area, fmax(1e-6, area * 1e-7));
    }

    locus_cleanup(poly_free) struct poly clean = {0};
    expect(poly_clean(out, &clean));
    double clean_eps = fmax(1e-4, fmax(area * 1e-4, coord_eps * fmax(1.0, span)));
    expect_near(poly_area(&clean), area, clean_eps);
}

static bool vis_test_cone_wedge_collapsed(
        struct pt origin,
        const struct vis_seg *segs,
        size_t len,
        struct vis_opts opts,
        bool check_bounds)
{
    locus_cleanup(arr_cleanup) vis_seg_arr all = {0};
    if (len) arr_append(&all, segs, len);
    vis_test_append_enclosure(origin, opts, &all);

    struct pt h0 = {0}, h1 = {0};
    if (!vis_test_world_collapsed_ray(
                origin, opts.dir - opts.spread, all.v, all.len, opts, check_bounds, &h0) ||
        !vis_test_world_collapsed_ray(
                origin, opts.dir + opts.spread, all.v, all.len, opts, check_bounds, &h1)) {
        return false;
    }
    return !pt_eq(h0, origin) && pt_dist(h0, h1) <= vis_test_origin_ulp_rad(origin);
}

static void vis_check_poly_valid(
        struct test_loc loc,
        struct pt origin,
        const struct vis_seg *segs,
        size_t len,
        struct vis_opts opts,
        const struct poly *out,
        bool check_rays)
{
    test_scope_push(loc, "len=%zu verts=%zu", len, out->verts.len);

    expect_eq(out->rings.len, 1U);
    if (out->rings.len != 1) { test_scope_pop(); return; }

    struct poly_ring r = out->rings.v[0];
    expect_eq(r.role, poly_ring_outer);
    expect_ge(r.len, 3U);
    expect_eq(r.off + r.len, out->verts.len);

    for (uint32_t i = 0; i < r.len; ++i)
        expect_f(pt_finite(out->verts.v[r.off + i]), "non-finite vert %u", i);

    double area = poly_ring_signed_area(out, 0);
    expect_gt(area, 0.0);

    bool use_cone = vis_test_eff_cone(opts);
    bool check_bounds = bbox_finite(opts.bounds) &&
        origin.x > opts.bounds.x0 && origin.x < opts.bounds.x1 &&
        origin.y > opts.bounds.y0 && origin.y < opts.bounds.y1;

    double origin_scale = fmax(1.0, fmax(fabs(origin.x), fabs(origin.y)));
    double span = opts.max_radius > 0.0
        ? opts.max_radius
        : fmax(bbox_w(opts.bounds), bbox_h(opts.bounds));
    double coord_eps = 16.0 * DBL_EPSILON * origin_scale;
    double eps = fmax(1e-7 * fmax(1.0, span), coord_eps);

    const struct pt *pts = out->verts.v + r.off;
    bool has_apex = false;
    for (uint32_t i = 0; i < r.len; ++i) {
        struct pt a = pts[i];
        struct pt b = pts[(i + 1 == r.len) ? 0 : (i + 1)];
        expect(!pt_eq(a, b));
        expect_gt(pt_dist(a, b), 0.0);
        if (pt_eq(a, origin)) has_apex = true;

        if (opts.max_radius > 0.0) expect_le(pt_dist(origin, a), opts.max_radius + eps);
        if (check_bounds) {
            expect_ge(a.x, opts.bounds.x0 - eps);
            expect_le(a.x, opts.bounds.x1 + eps);
            expect_ge(a.y, opts.bounds.y0 - eps);
            expect_le(a.y, opts.bounds.y1 + eps);
        }

        if (!use_cone || (pt_dist(origin, a) > 1e-9 && pt_dist(origin, b) > 1e-9))
            expect_ge(pt_orient(origin, a, b), -eps * fmax(1.0, pt_dist(origin, a)));
    }
    if (use_cone && opts.spread < M_PI - 1e-6 && !has_apex)
        expect(vis_test_cone_wedge_collapsed(origin, segs, len, opts, check_bounds));

    vis_check_tri_and_clean(out, area, span, coord_eps);

    if (check_rays) {
        locus_cleanup(arr_cleanup) vis_seg_arr all = {0};
        if (len) arr_append(&all, segs, len);
        vis_test_append_enclosure(origin, opts, &all);

        struct vis_test_ray_ctx rc = {
            .origin = origin,
            .all_segs = all.v,
            .all_len = all.len,
            .opts = opts,
            .out = out,
            .pts = pts,
            .r_len = r.len,
            .use_cone = use_cone,
            .has_apex = has_apex,
            .span = span,
            .eps = eps,
            .coord_eps = coord_eps,
            .origin_scale = origin_scale,
        };
        vis_test_check_edge_rays(&rc);
        vis_test_check_sweep_rays(test_loc_here(), &rc);
    }

    test_scope_pop();
}


// -----------------------------------------------------------------------------
// deterministic unit tests
// -----------------------------------------------------------------------------

static void t_vis_empty_and_enclosure(void)
{
    // Empty walls with bbox enclosure -> exact 4-vertex CW rectangle.
    {
        struct vis_opts opts = { .bounds = make_bbox(10.0, 20.0, 110.0, 80.0) };
        locus_cleanup(poly_free) struct poly out = {0};
        expect(vis_poly(make_pt(40.0, 50.0), nullptr, 0, opts, &out));
        vis_check_poly_valid(test_loc_here(), make_pt(40.0, 50.0), nullptr, 0, opts, &out, true);
        expect_eq(out.verts.len, 4U);
        expect_near(poly_area(&out), 100.0 * 60.0, 1e-9);
    }

    // Empty walls with max_radius circle enclosure -> regular CW polygon.
    {
        struct vis_opts opts = { .max_radius = 100.0, .tol = 0.25 };
        struct pt origin = make_pt(25.0, -15.0);
        locus_cleanup(poly_free) struct poly out = {0};
        locus_cleanup(poly_free) struct poly ref = {0};
        poly_add_ellipse(&ref, origin, 100.0, 100.0, 0.0, 0.25, poly_ring_outer);

        expect(vis_poly(origin, nullptr, 0, opts, &out));
        vis_check_poly_valid(test_loc_here(), origin, nullptr, 0, opts, &out, true);
        expect_eq(out.verts.len, ref.verts.len);
        expect_near(poly_area(&out), poly_area(&ref), 1e-6);
    }

    // Combined max_radius + bounds crossing each other -> clipped rounded square.
    {
        struct vis_opts opts = {
            .bounds = make_bbox(-50.0, -50.0, 50.0, 50.0),
            .max_radius = 60.0,
            .tol = 0.25,
        };
        locus_cleanup(poly_free) struct poly out = {0};
        expect(vis_poly(pt_nil(), nullptr, 0, opts, &out));
        vis_check_poly_valid(test_loc_here(), pt_nil(), nullptr, 0, opts, &out, true);
        expect_lt(poly_area(&out), 10000.0);
        expect_gt(poly_area(&out), 9000.0);
    }
}

static void t_vis_walls_corners_and_crossings(void)
{
    struct bbox box = make_bbox(-100.0, -100.0, 100.0, 100.0);
    struct vis_opts opts = { .bounds = box };

    // Single wall shadow: (50, -50) -> (50, 50) blocks entire right quadrant x > 50, |y| < x.
    // Lit area = 40000 - (trapezoid behind wall: bases 100 and 200, height 50 -> area 7500).
    {
        struct vis_seg segs[] = {
            { make_pt(50.0, -50.0), make_pt(50.0, 50.0) },
        };
        locus_cleanup(poly_free) struct poly out = {0};
        expect(vis_poly(pt_nil(), segs, array_len(segs), opts, &out));
        vis_check_poly_valid(test_loc_here(), pt_nil(), segs, array_len(segs), opts, &out, true);
        expect_near(poly_area(&out), 40000.0 - 7500.0, 1e-6);
        expect(poly_contains(&out, make_pt(25.0, 0.0)));
        expect(!poly_contains(&out, make_pt(75.0, 0.0)));
    }

    // Closed inner room inside larger bounds -> light stays strictly inside inner room.
    {
        locus_cleanup(poly_free) struct poly room = {0};
        poly_add_rect(&room, -20.0, -30.0, 60.0, 50.0, poly_ring_outer);
        locus_cleanup(arr_cleanup) vis_seg_arr segs = {0};
        vis_seg_add_poly(&segs, &room);

        locus_cleanup(poly_free) struct poly out = {0};
        expect(vis_poly(pt_nil(), segs.v, segs.len, opts, &out));
        vis_check_poly_valid(test_loc_here(), pt_nil(), segs.v, segs.len, opts, &out, true);
        expect_eq(out.verts.len, 4U);
        expect_near(poly_area(&out), 60.0 * 50.0, 1e-6);
        expect(!poly_contains(&out, make_pt(60.0, 0.0)));
    }

    // Shared corner sitting directly on +X ray (no light leak through joint).
    {
        struct vis_seg segs[] = {
            { make_pt(20.0, -30.0), make_pt(30.0, 0.0) },
            { make_pt(30.0, 0.0), make_pt(20.0, 30.0) },
        };
        locus_cleanup(poly_free) struct poly out = {0};
        expect(vis_poly(pt_nil(), segs, array_len(segs), opts, &out));
        vis_check_poly_valid(test_loc_here(), pt_nil(), segs, array_len(segs), opts, &out, true);
        expect(!poly_contains(&out, make_pt(50.0, 0.0)));
        expect(!poly_contains(&out, make_pt(80.0, 0.0)));
    }

    // Crossing X walls forming a V barrier facing origin.
    {
        struct vis_seg segs[] = {
            { make_pt(20.0, -40.0), make_pt(60.0, 40.0) },
            { make_pt(60.0, -40.0), make_pt(20.0, 40.0) },
        };
        locus_cleanup(poly_free) struct poly out = {0};
        expect(vis_poly(pt_nil(), segs, array_len(segs), opts, &out));
        vis_check_poly_valid(test_loc_here(), pt_nil(), segs, array_len(segs), opts, &out, true);
        expect(poly_contains(&out, make_pt(30.0, 0.0)));
        expect(!poly_contains(&out, make_pt(45.0, 0.0)));
    }

    // T-junction: vertical bar hits middle of horizontal bar and diagonal T-junction.
    {
        struct vis_seg segs[] = {
            { make_pt(20.0, -40.0), make_pt(20.0, 40.0) },
            { make_pt(20.0, 0.0), make_pt(80.0, 0.0) },
            { make_pt(-60.0, -40.0), make_pt(0.0, -40.0) },
            { make_pt(-30.0, -40.0), make_pt(-30.0, 10.0) },
        };
        locus_cleanup(poly_free) struct poly out = {0};
        expect(vis_poly(pt_nil(), segs, array_len(segs), opts, &out));
        vis_check_poly_valid(test_loc_here(), pt_nil(), segs, array_len(segs), opts, &out, true);
        expect(!poly_contains(&out, make_pt(50.0, 0.0)));
        expect(!poly_contains(&out, make_pt(-50.0, -60.0)));
    }

    // Overlapping & duplicate walls (reversed and partial overlaps) -> identical to merged span.
    {
        struct vis_seg segs[] = {
            { make_pt(30.0, -30.0), make_pt(30.0, 30.0) },
            { make_pt(30.0, 30.0), make_pt(30.0, -30.0) },
            { make_pt(30.0, -10.0), make_pt(30.0, 50.0) },
            { make_pt(30.0, -50.0), make_pt(30.0, 10.0) },
        };
        struct vis_seg ref[] = {
            { make_pt(30.0, -50.0), make_pt(30.0, 50.0) },
        };
        locus_cleanup(poly_free) struct poly out = {0};
        locus_cleanup(poly_free) struct poly expected = {0};
        expect(vis_poly(pt_nil(), segs, array_len(segs), opts, &out));
        expect(vis_poly(pt_nil(), ref, array_len(ref), opts, &expected));
        vis_check_poly_valid(test_loc_here(), pt_nil(), segs, array_len(segs), opts, &out, true);
        expect_near(poly_area(&out), poly_area(&expected), 1e-6);
    }
}

static void t_vis_degeneracies_and_origin_on_wall(void)
{
    struct vis_opts opts = { .bounds = make_bbox(-100.0, -100.0, 100.0, 100.0) };

    // Zero-length walls, collinear radial walls, and wall passing directly through origin.
    struct vis_seg segs[] = {
        { make_pt(10.0, 10.0), make_pt(10.0, 10.0) },    // zero length
        { make_pt(20.0, 0.0), make_pt(80.0, 0.0) },      // collinear radial (+X)
        { make_pt(-50.0, -50.0), make_pt(50.0, 50.0) },  // passes directly through origin!
        { make_pt(-60.0, 20.0), make_pt(-60.0, -20.0) }, // real blocker on left
    };
    struct vis_seg ref[] = {
        { make_pt(-60.0, 20.0), make_pt(-60.0, -20.0) },
    };

    locus_cleanup(poly_free) struct poly out = {0};
    locus_cleanup(poly_free) struct poly expected = {0};
    expect(vis_poly(pt_nil(), segs, array_len(segs), opts, &out));
    expect(vis_poly(pt_nil(), ref, array_len(ref), opts, &expected));
    vis_check_poly_valid(test_loc_here(), pt_nil(), segs, array_len(segs), opts, &out, true);
    expect_near(poly_area(&out), poly_area(&expected), 1e-6);
}

static void t_vis_spotlight_cones(void)
{
    struct bbox box = make_bbox(-100.0, -100.0, 100.0, 100.0);

    // 90-degree cone straddling +X (dir = 0, spread = pi/4) in empty box:
    // triangle (0,0) -> (100,-100) -> (100,100), area = 10000.
    {
        struct vis_opts opts = { .bounds = box, .dir = 0.0, .spread = 0.25 * M_PI };
        locus_cleanup(poly_free) struct poly out = {0};
        expect(vis_poly(pt_nil(), nullptr, 0, opts, &out));
        vis_check_poly_valid(test_loc_here(), pt_nil(), nullptr, 0, opts, &out, true);
        expect_eq(out.verts.len, 3U);
        expect_near(poly_area(&out), 10000.0, 1e-6);
    }

    // Narrow cone (spread = pi/12) with max_radius = 80 at arbitrary angle.
    {
        struct vis_opts opts = {
            .max_radius = 80.0,
            .dir = 1.2,
            .spread = M_PI / 12.0,
            .tol = 0.1,
        };
        struct vis_seg segs[] = {
            { make_pt(0.0, 30.0), make_pt(60.0, 30.0) },
        };
        locus_cleanup(poly_free) struct poly out = {0};
        expect(vis_poly(pt_nil(), segs, array_len(segs), opts, &out));
        vis_check_poly_valid(test_loc_here(), pt_nil(), segs, array_len(segs), opts, &out, true);
    }

    // Wide reflex cone (spread = 0.8 * pi) straddling +X via dir = 2*pi - 0.1.
    {
        struct vis_opts opts = {
            .bounds = box,
            .dir = 2.0 * M_PI - 0.1,
            .spread = 0.8 * M_PI,
        };
        struct vis_seg segs[] = {
            { make_pt(40.0, -40.0), make_pt(40.0, 40.0) },
            { make_pt(-50.0, -20.0), make_pt(-50.0, 30.0) },
        };
        locus_cleanup(poly_free) struct poly out = {0};
        expect(vis_poly(pt_nil(), segs, array_len(segs), opts, &out));
        vis_check_poly_valid(test_loc_here(), pt_nil(), segs, array_len(segs), opts, &out, true);
    }

    // 180-degree half-plane cone (dir = pi/2, spread = pi/2).
    {
        struct vis_opts opts = { .bounds = box, .dir = 0.5 * M_PI, .spread = 0.5 * M_PI };
        locus_cleanup(poly_free) struct poly out = {0};
        expect(vis_poly(pt_nil(), nullptr, 0, opts, &out));
        vis_check_poly_valid(test_loc_here(), pt_nil(), nullptr, 0, opts, &out, true);
        expect_near(poly_area(&out), 20000.0, 1e-6);
    }
}

static void t_vis_path_and_poly_helpers(void)
{
    locus_cleanup(arr_cleanup) vis_seg_arr segs = {0};

    // Curved open path wall.
    locus_cleanup(path_free) struct path wall = {0};
    path_push(&wall, make_pt(30.0, -40.0));
    path_quad_to(&wall, make_pt(70.0, 0.0), make_pt(30.0, 40.0), 0.25);
    vis_seg_add_path(&segs, &wall);

    // Closed pillar polygon to the left.
    locus_cleanup(poly_free) struct poly pillar = {0};
    poly_add_rect(&pillar, -60.0, -20.0, 20.0, 40.0, poly_ring_outer);
    vis_seg_add_poly(&segs, &pillar);

    struct vis_opts opts = { .bounds = make_bbox(-120.0, -120.0, 120.0, 120.0) };
    locus_cleanup(poly_free) struct poly out = {0};
    expect(vis_poly(pt_nil(), segs.v, segs.len, opts, &out));
    vis_check_poly_valid(test_loc_here(), pt_nil(), segs.v, segs.len, opts, &out, true);
    expect(poly_contains(&out, make_pt(40.0, 0.0)));
    expect(!poly_contains(&out, make_pt(90.0, 0.0)));
    expect(!poly_contains(&out, make_pt(-80.0, 0.0)));
}

static void t_vis_regressions(void)
{
    // Nearly-radial crossing segments and 1-ULP collinear-cluster crossings that
    // previously risked looping 32 passes in noding before failing.
    {
        struct vis_opts opts = { .bounds = make_bbox(-200.0, -200.0, 200.0, 200.0) };
        struct vis_seg segs[] = {
            { make_pt(10.0, 1.0), make_pt(100.0, 10.0 + 1e-11) },
            { make_pt(50.0, 5.0 - 1e-11), make_pt(60.0, 6.0 + 2e-11) },
            { make_pt(10.0, 1.0), make_pt(10.01, 1.001 + 2e-14) },
            { make_pt(10.005, 0.99), make_pt(10.005, 1.01) },
        };
        locus_cleanup(poly_free) struct poly out = {0};
        expect(vis_poly(pt_nil(), segs, array_len(segs), opts, &out));
        vis_check_poly_valid(test_loc_here(), pt_nil(), segs, array_len(segs), opts, &out, true);

        // Iter-4440 regression: two 1-ULP-separated collinear rays crossed by a
        // third edge must snap within ULPs rather than leapfrogging 32 passes.
        struct pt orig4440 = make_pt(-194.10687209493241, 51.781097088272787);
        struct vis_seg segs4440[] = {
            { make_pt(-264.10687209493244, -48.218902911727213), make_pt(-84.106872094932413, 41.781097088272787) },
            { make_pt(-164.10687209493241, 1.7810970882727872), make_pt(-264.10687209493244, -48.218902911727213) },
            { make_pt(-234.10687209493241, -48.218902911727213), make_pt(-144.10687209493241, 71.781097088272787) },
        };
        struct vis_opts opts4440 = { .bounds = make_bbox(-360.0, -110.0, -30.0, 210.0) };
        expect(vis_poly(orig4440, segs4440, array_len(segs4440), opts4440, &out));
        vis_check_poly_valid(test_loc_here(), orig4440, segs4440, array_len(segs4440), opts4440, &out, true);
    }

    // Cone u_min non-axis-aligned crossing wall and enclosure vertex alignment:
    // noded purely in Euclidean space before u_min splitting leaves zero sliver gap.
    {
        struct vis_opts opts = {
            .bounds = make_bbox(-100.0, -100.0, 100.0, 100.0),
            .dir = 0.7,
            .spread = 0.4,
        };
        double a_min = opts.dir - opts.spread;
        struct pt on_ray = pt_polar(pt_nil(), 45.0, a_min);
        struct vis_seg segs[] = {
            // Wall crossing u_min strictly, intersected by a second wall just past u_min.
            { pt_polar(pt_nil(), 35.0, a_min - 0.15), pt_polar(pt_nil(), 40.0, a_min + 0.25) },
            { make_pt(on_ray.x - 10.0, on_ray.y - 20.0), make_pt(on_ray.x + 15.0, on_ray.y + 20.0) },
        };
        locus_cleanup(poly_free) struct poly out = {0};
        expect(vis_poly(pt_nil(), segs, array_len(segs), opts, &out));
        vis_check_poly_valid(test_loc_here(), pt_nil(), segs, array_len(segs), opts, &out, true);
        expect(!poly_contains(&out, pt_polar(pt_nil(), 80.0, a_min + 1e-4)));
    }

    // Cone u_min landing directly on a max_radius enclosure circle vertex.
    {
        double r = 100.0;
        double tol = 0.25;
        locus_cleanup(poly_free) struct poly circle = {0};
        poly_add_ellipse(&circle, pt_nil(), r, r, 0.0, tol, poly_ring_outer);
        size_t steps = circle.verts.len;
        double a_min = (2.0 * M_PI / (double) steps) * 3.0;
        struct vis_opts opts = {
            .max_radius = r,
            .dir = a_min + 0.5,
            .spread = 0.5,
            .tol = tol,
        };
        locus_cleanup(poly_free) struct poly out = {0};
        expect(vis_poly(pt_nil(), nullptr, 0, opts, &out));
        vis_check_poly_valid(test_loc_here(), pt_nil(), nullptr, 0, opts, &out, true);
    }

    // Large origin (1e9, 1e9) with max_radius = 10 (plus tight wall & fine tol):
    // post-translation dedup ensures zero consecutive duplicate vertices in out.
    {
        struct pt origin = make_pt(1e9, 1e9);
        struct vis_opts opts = { .max_radius = 10.0, .tol = 0.25 };
        locus_cleanup(poly_free) struct poly out = {0};
        expect(vis_poly(origin, nullptr, 0, opts, &out));
        vis_check_poly_valid(test_loc_here(), origin, nullptr, 0, opts, &out, true);

        // Wall crossing the circle within half a world-space ULP of vertex (10, 0)
        // stays distinct in origin-relative space and collapses only after +origin.
        struct vis_seg segs[] = {
            { make_pt(1e9 + 5.0, 1e9 - 5.0), make_pt(1e9 + 15.0, 1e9 + 5.0 + 0x1p-23) },
        };
        expect(vis_poly(origin, segs, array_len(segs), opts, &out));
        vis_check_poly_valid(test_loc_here(), origin, segs, array_len(segs), opts, &out, true);
    }
}

static void t_vis_reg_half_cones(void)
{
    // 180-degree cones with perturbed max_radius dir and close_edge bounds:
    // apex must remain exact at origin across both simplification passes.
    struct vis_opts circle_opts = {
        .max_radius = 80.0,
        .dir = -M_PI + 2.6e-13,
        .spread = 0.5 * M_PI,
        .tol = 0.25,
    };
    struct pt c_orig = make_pt(-62.5, 200.0);
    locus_cleanup(poly_free) struct poly out = {0};
    expect(vis_poly(c_orig, nullptr, 0, circle_opts, &out));
    vis_check_poly_valid(test_loc_here(), c_orig, nullptr, 0, circle_opts, &out, true);

    struct pt b_orig = make_pt(87.622231128453109, 98.039544809098345);
    struct vis_opts box_opts = {
        .bounds = make_bbox(b_orig.x - 1e-4, -47.0, 121.0, 194.0),
        .max_radius = 112.8,
        .dir = -M_PI,
        .spread = 0.5 * M_PI,
        .tol = 0.25,
    };
    expect(vis_poly(b_orig, nullptr, 0, box_opts, &out));
    vis_check_poly_valid(test_loc_here(), b_orig, nullptr, 0, box_opts, &out, true);

    bool has_apex = false;
    for (size_t i = 0; i < out.verts.len; ++i)
        if (pt_eq(out.verts.v[i], b_orig)) has_apex = true;
    expect(has_apex);

    // Just-over-180 reflex cone must not be confused with a 360 wrap-around.
    struct vis_opts just_over = {
        .max_radius = 100.0,
        .dir = 0.0,
        .spread = 0.5 * M_PI + 1e-13,
        .tol = 0.25,
    };
    expect(vis_poly(pt_nil(), nullptr, 0, just_over, &out));
    vis_check_poly_valid(test_loc_here(), pt_nil(), nullptr, 0, just_over, &out, true);
    expect_lt(poly_area(&out), 20000.0);
}

static void t_vis_reg_sweep_ties(void)
{
    locus_cleanup(poly_free) struct poly out = {0};

    // 1-ULP-shifted overlapping segments crossed near +X (u_min = (1, 0)):
    // exact vis_on_umin + at_umin projection ordering avoids backward slope flip.
    struct pt orig_umin = make_pt(-116.86274509803924, -116.85626011268768);
    struct vis_seg segs_umin[] = {
        { make_pt(-216.86274509803923, -206.85626011268766), make_pt(-16.862745098039241, -46.856260112687679) },
        { make_pt(-16.862745098039241, -46.856260112687679), make_pt(-166.86274509803923, -166.85626011268766) },
        { make_pt(-106.86274509803924, -106.85626011268768), make_pt(-86.862745098039241, -186.85626011268766) },
        { make_pt(-16.862745098039241, -186.85626011268766), make_pt(-216.86274509803923, -46.856260112687693) },
        { make_pt(-86.862745098039241, -86.856260112687679), make_pt(-146.86274509803923, -26.856260112687679) },
    };
    struct vis_opts opts_umin = {
        .bounds = make_bbox(-174.0, -174.0, -30.0, 18.0),
    };
    expect(vis_poly(orig_umin, segs_umin, array_len(segs_umin), opts_umin, &out));
    vis_check_poly_valid(
            test_loc_here(), orig_umin, segs_umin, array_len(segs_umin), opts_umin, &out, true);

    // Equal ray-distance tie (diff == 0) with !pt_eq(sa.a, sb.a) at interior ray
    // (-50, -50) relative: turn tie-breaker orders closer wall ahead of segment ID.
    struct pt orig_tie = make_pt(-116.86274509803924, -116.86274509803924);
    struct vis_seg segs_tie[] = {
        { make_pt(-216.86274509803923, -206.86274509803923), make_pt(-16.862745098039241, -46.862745098039241) },
        { make_pt(-16.862745098039241, -46.862745098039241), make_pt(-166.86274509803923, -166.86274509803923) },
        { make_pt(-166.86274509803923, -166.86274509803923), make_pt(-86.862745098039241, -96.862745098039241) },
        { make_pt(-216.86274509803923, -126.86274509803924), make_pt(-16.862745098039255, -106.86274509803924) },
    };
    struct vis_opts opts_tie = {
        .bounds = make_bbox(-173.8759431508096, -173.88235294117649, -29.971827855297207, 18.127489276489868),
    };
    expect(vis_poly(orig_tie, segs_tie, array_len(segs_tie), opts_tie, &out));
    vis_check_poly_valid(
            test_loc_here(), orig_tie, segs_tie, array_len(segs_tie), opts_tie, &out, true);
}

static void t_vis_reg_axis_noding(void)
{
    // Nearly-coincident shifted segments crossed near x = 0 (y ~ -10):
    // coordinate snapping must scale by max pair extent, not near-zero x.
    struct pt origin = make_pt(-116.86274509803924, -116.86276819483909);
    struct vis_seg segs[] = {
        { make_pt(-216.86274509803923, -206.86276819483908), make_pt(-16.862745098039241, -46.862768194839092) },
        { make_pt(-16.862745098039241, -46.862768194839092), make_pt(-166.86274509803923, -166.86276819483908) },
        { make_pt(-146.86274509803923, -186.86276819483908), make_pt(-106.86274509803924, -106.86276819483909) },
    };
    struct vis_opts opts = {
        .bounds = make_bbox(-182.0, -174.0, -30.0, 18.0),
    };
    locus_cleanup(poly_free) struct poly out = {0};
    expect(vis_poly(origin, segs, array_len(segs), opts, &out));
    vis_check_poly_valid(test_loc_here(), origin, segs, array_len(segs), opts, &out, true);

    // Rotated cone near-u_min walls where one starts slightly further in u_min but
    // bends past the closer wall near +u_min.
    double a0 = 0.2;
    double ca = cos(a0), sa = sin(a0);
    double b_x = 12.5 + 2e-15;
    struct vis_seg rot[] = {
        { make_pt(12.5 * ca - 1e-15 * sa, 12.5 * sa + 1e-15 * ca),
          make_pt(40.0 * ca - 10.0 * sa, 40.0 * sa + 10.0 * ca) },
        { make_pt(b_x * ca - 2e-15 * sa, b_x * sa + 2e-15 * ca),
          make_pt(12.5 * ca - 10.0 * sa, 12.5 * sa + 10.0 * ca) },
    };
    struct vis_opts rot_opts = {
        .bounds = make_bbox(-50.0, -50.0, 50.0, 50.0),
        .dir = a0 + 0.5,
        .spread = 0.5,
    };
    expect(vis_poly(pt_nil(), rot, array_len(rot), rot_opts, &out));
    vis_check_poly_valid(test_loc_here(), pt_nil(), rot, array_len(rot), rot_opts, &out, true);
}

static void vis_check_reg_case(
        struct test_loc loc,
        struct pt origin,
        const struct vis_seg *segs,
        size_t len,
        struct vis_opts opts)
{
    locus_cleanup(poly_free) struct poly out = {0};
    expect(vis_poly(origin, segs, len, opts, &out));
    vis_check_poly_valid(loc, origin, segs, len, opts, &out, true);
}

static void t_vis_reg_post_umin_noding(void)
{
    // AFL++ round 2 (id:000000): segment straddling +X splits at p_cut where
    // 0.5-ULP rounding intersects an adjacent crossing edge; post-u_min noding
    // resolves the crossing while preserving CW orientation flags.
    struct pt origin = make_pt(-193.76704197303926, -116.86274509803924);
    struct vis_opts opts = {
        .bounds = make_bbox(
                -250.78024001162149, -173.2690352094086,
                -106.87612473029722, -82.784375957885132),
    };
    struct vis_seg segs[] = {
        { make_pt(-313.76704197303923, -236.86274509803923), make_pt(-73.767041973039284, 3.1372549019607447) },
        { make_pt(-73.767041973039284, 3.1372549019607447), make_pt(-243.76704197303926, -236.86274509803923) },
        { make_pt(-163.76704197303926, -106.86274509803924), make_pt(-263.76704197303923, -66.862745098039241) },
        { make_pt(-263.76704197303923, -66.862745098039241), make_pt(-263.76704197303923, -106.86274509803924) },
        { make_pt(-93.767041973039255, -46.862745098039241), make_pt(-313.76704197303923, -146.86274509803923) },
        { make_pt(-293.76704197303923, -186.86274509803923), make_pt(-163.76704197303926, -106.86274509803924) },
        { make_pt(-113.76704197303926, -66.862745098039241), make_pt(-263.76704197303923, -186.86274509803923) },
    };
    vis_check_reg_case(test_loc_here(), origin, segs, array_len(segs), opts);
}

static void t_vis_reg_ring_simplify(void)
{
    // AFL++ round 2 (id:000008): collinear strip around wrap must not drop a
    // wall vertex between distant circle corners and flip the chord across origin.
    struct pt orig8 = make_pt(192.76615977068832, 123.04687433499515);
    struct vis_opts opts8 = { .max_radius = 194.08660288935235, .tol = 0.25 };
    struct vis_seg segs8[] = {
        { make_pt(223.94263035892371, 154.21156537150998), make_pt(223.94263035892359, 154.22334492323043) },
        { make_pt(67.472051064326195, -2.2472434851801211), make_pt(67.471997805825652, -2.256112483206266) },
        { make_pt(141.58968918245301, 71.87040374696528), make_pt(141.58968918245301, 71.870403746759834) },
        { make_pt(141.58968918245301, 71.870403746759834), make_pt(223.94263035892359, 154.22334492323307) },
        { make_pt(67.472042122953241, 154.22334492323043), make_pt(318.06027741842342, 91.870403746759877) },
        { make_pt(318.06027741842342, 91.870403746759877), make_pt(67.472042122953212, 154.22334492323043) },
        { make_pt(67.472042122953212, 154.22334492323043), make_pt(318.06027741842342, 91.870403746759877) },
    };
    vis_check_reg_case(test_loc_here(), orig8, segs8, array_len(segs8), opts8);

    // AFL++ round 2 (id:000007): circle-wall intersections ~5e-11 apart must not
    // collapse under vis_ring_merge_eps (0x1p-49, not 1e-12) and skew near-origin hits.
    struct pt orig7 = make_pt(-187.50727772931168, 123.04687433499515);
    struct vis_opts opts7 = { .max_radius = 78.21157969059584, .tol = 0.25 };
    struct vis_seg segs7[] = {
        { make_pt(-333.57351143258364, 146.1334706632683), make_pt(-156.33080714107641, 154.33320802259863) },
        { make_pt(-156.33080714107533, 154.22334492323043), make_pt(-312.8013953762341, -2.2472433120663311) },
        { make_pt(-312.80139537637052, -5.1516549036531387), make_pt(-76.338993032620522, -2.2472433120636879) },
        { make_pt(-76.338993032620522, -2.2472433120636879), make_pt(-298.67556242600284, 248.34099198205399) },
        { make_pt(-298.67556242600284, 248.34099198205399), make_pt(-76.338993032620522, -2.2472433120636879) },
        { make_pt(-76.338993032620522, -2.2472433120636879), make_pt(-298.67556242600284, 248.34099198205399) },
        { make_pt(-298.67556242600284, 248.34099198205399), make_pt(-76.338993032620522, -2.2472433120636879) },
    };
    vis_check_reg_case(test_loc_here(), orig7, segs7, array_len(segs7), opts7);
}

static void t_vis_reg_oracle_graze(void)
{
    // AFL++ round 2 (id:000022): wall passing ~7.42e-13 (> coord_eps) from origin
    // must still validate cleanly when testing its midpoint ray in the test oracle.
    struct pt origin = make_pt(162.45137008955055, 199.99999933499515);
    struct vis_opts opts = { .max_radius = 18.428921568049631, .tol = 0.5 };
    struct vis_seg segs[] = {
        { make_pt(193.62784067799058, 231.16469037150998), make_pt(106.20144161412274, 148.82352874628907) },
        { make_pt(37.157261383188427, 74.852365889819879), make_pt(119.5101936189623, 157.05882286440874) },
        { make_pt(119.5101936189623, 157.05882286440874), make_pt(220.68666420719759, 258.23529345264217) },
        { make_pt(220.68666420719759, 258.23529345264217), make_pt(74.657252087493575, 128.06281528115767) },
        { make_pt(74.657252087493575, 128.06281528115767), make_pt(111.27489950131523, 148.82352874675985) },
        { make_pt(111.27489950131523, 148.82352874675985), make_pt(213.62784067778585, 251.17646992323046) },
    };
    vis_check_reg_case(test_loc_here(), origin, segs, array_len(segs), opts);
}

static void t_vis_reg_hairline_slivers(void)
{
    // AFL++ round 2 (id:000027): valid hairline sliver corridor narrower than
    // normalized tri_orient_tol (1e-13) escalates to exact zero-tol earcut
    // instead of hitting vertex-drop fallback.
    struct pt orig27 = make_pt(192.76615977068832, 123.04687433499515);
    struct vis_opts opts27 = { .max_radius = 194.08660288935235, .tol = 0.25 };
    struct vis_seg segs27[] = {
        { make_pt(223.94263035912834, 154.21156537150998), make_pt(141.58968918245301, 71.870403746289057) },
        { make_pt(67.472051064326195, -2.2472434851801211), make_pt(149.82498330010009, 80.105697864409564) },
        { make_pt(149.82498330010009, 80.105697864406906), make_pt(67.471997805825652, -2.2561124832080992) },
        { make_pt(141.58968918245301, 71.87040374696528), make_pt(194.53086565304125, 124.81158021734808) },
        { make_pt(194.53086565304125, 124.81158021734808), make_pt(141.58968918245301, 71.870353258119565) },
        { make_pt(141.58968918245301, 71.870353258119565), make_pt(243.94263035892362, 174.22339541187074) },
        { make_pt(243.94263035892362, 174.22339541187074), make_pt(141.58968918245301, 71.870353258119565) },
    };
    vis_check_reg_case(test_loc_here(), orig27, segs27, array_len(segs27), opts27);

    // Sub-vis_min_cone_spread cone (< 1e-12): returns true with empty polygon
    // rather than an untriangulable sub-tri_dup_eps 3-vertex needle.
    struct vis_opts tiny = {
        .bounds = make_bbox(0.0, 0.0, 200.0, 200.0),
        .dir = -2.1,
        .spread = 5e-14,
    };
    locus_cleanup(poly_free) struct poly out = {0};
    expect(vis_poly(make_pt(100.0, 100.0), nullptr, 0, tiny, &out));
    expect_eq(out.rings.len, 0U);
}

static void t_vis_reg_snap_noding(void)
{
    // AFL++ round 3 (id:000009): ULP-separated overlapping slope-4/5 segments
    // crossed by transverse edges must unify via Stage 2 hot-point snapping
    // rather than ping-ponging across 32 noding passes.
    struct pt origin = make_pt(-116.86274509803924, -116.86274509803924);
    struct vis_opts opts = {
        .bounds = make_bbox(
                -173.8759431508096, -173.88235287813544,
                -29.970464101024746, 18.127489276489868),
    };
    struct vis_seg segs[] = {
        { make_pt(-216.86274509803923, -206.86274509803923), make_pt(-16.862745098039241, -46.862745098039241) },
        { make_pt(-16.862745098039241, -46.862745098039241), make_pt(-166.86274509803923, -166.86274509803923) },
        { make_pt(-216.86274509803923, -206.86274509803923), make_pt(-66.862745098039241, -86.862745098039241) },
        { make_pt(-66.862745098039255, -86.862745098039255), make_pt(-166.86274509803923, -166.86274509803923) },
        { make_pt(-66.862745098039255, -66.862745098039255), make_pt(-166.86274509803923, -226.86274509803923) },
        { make_pt(-166.86274509803923, -226.86274509803923), make_pt(-66.862745098039255, -6.8627450980392553) },
    };
    vis_check_reg_case(test_loc_here(), origin, segs, array_len(segs), opts);
}

static void t_vis_reg_cone_world_collapse(void)
{
    // AFL++ round 3 (id:000002 / id:000018): spotlight cones whose visible
    // wedge collapses below world-space double ULP resolution (either a wall
    // < 0.5 ULP from a 1e9 origin or a narrow cone hitting a close wall so both
    // rays round to one world point) must return true with an empty polygon.
    locus_cleanup(poly_free) struct poly out = {0};

    struct pt orig_big = make_pt(1e9, 1e9);
    struct vis_seg seg_big[] = {
        { make_pt(999999948.82352936, 999999948.82352948), make_pt(1000000001.7647059, 1000000001.7647059) },
    };
    struct vis_opts opts_big = {
        .max_radius = 80.039215686274488,
        .dir = 2.5847486041709304,
        .spread = 0.14319205847851857,
        .tol = 0.25,
    };
    expect(vis_poly(orig_big, seg_big, array_len(seg_big), opts_big, &out));
    expect_eq(out.rings.len, 0U);
    expect(vis_test_world_collapsed(orig_big, seg_big, array_len(seg_big), opts_big, true));

    struct pt orig_close = make_pt(192.7661597706844, 123.04687433499515);
    struct vis_seg seg_close[] = {
        { make_pt(141.58968918244909, 71.870403799352303), make_pt(194.53086565303732, 124.81158021516529) },
    };
    struct vis_opts opts_close = {
        .max_radius = 194.08660288935235,
        .dir = 0.22175947409243646,
        .spread = 1.0018754424471942e-06,
        .tol = 0.25,
    };
    expect(vis_poly(orig_close, seg_close, array_len(seg_close), opts_close, &out));
    expect_eq(out.rings.len, 0U);
    expect(vis_test_world_collapsed(orig_close, seg_close, array_len(seg_close), opts_close, true));
}

static void t_vis_reg_hairline_tri_dup(void)
{
    // AFL++ round 3 (id:000013 / id:000015): valid hairline corridor polygons
    // with normalized area (~1e-13 >> tri_area_eps) and ~1e-13 normalized short
    // edges must not collapse under tri_dup_eps during triangulation sanitization.
    struct pt orig = make_pt(192.76615977068712, 123.04687433499515);
    struct vis_opts opts13 = { .max_radius = 15.984787047260319, .tol = 0.25 };
    struct vis_seg segs13[] = {
        { make_pt(223.94263035912715, 154.21156537150998), make_pt(141.58968918245182, 71.870403746289057) },
        { make_pt(67.472051064325001, -2.1007591101801211), make_pt(149.82498330009889, 80.105697864408739) },
        { make_pt(149.82498330009889, 80.105697864408739), make_pt(251.00145388833417, 181.2821684526422) },
        { make_pt(251.00145388833417, 181.2821684526422), make_pt(134.53086565304008, 64.811580217348109) },
        { make_pt(134.53086565304008, 64.811580217348109), make_pt(141.58968918245182, 71.870403746755244) },
    };
    vis_check_reg_case(test_loc_here(), orig, segs13, array_len(segs13), opts13);

    struct vis_opts opts15 = { .max_radius = 194.08659368788531, .tol = 0.25 };
    struct vis_seg segs15[] = {
        { make_pt(223.94263035912715, 249.51746257028924), make_pt(141.58968918245182, 71.870403746289085) },
        { make_pt(67.472051064325001, -2.1007591101801211), make_pt(149.82498330009889, 80.105697864408739) },
        { make_pt(149.82498330009889, 80.105697864408739), make_pt(251.00145388833417, 181.2821684526422) },
        { make_pt(251.00145388833417, 181.2821684526422), make_pt(134.53086565304008, 64.811580217348109) },
        { make_pt(134.53086565304008, 64.811580217348109), make_pt(141.58968918245182, 71.870403746755244) },
        { make_pt(141.58968918245182, 71.870403746755244), make_pt(251.00145388833417, 181.28216845264254) },
        { make_pt(251.00145388833417, 181.28216845264254), make_pt(134.53086565304008, 64.811580217347768) },
    };
    vis_check_reg_case(test_loc_here(), orig, segs15, array_len(segs15), opts15);
}

static void t_vis_reg_hairline_strict_ear(void)
{
    // AFL++ round 3 (id:000000): hairline sliver stalled under padded Pass 0
    // must escalate to exact strict ear clipping before tri_cure_local_intersections
    // so 1-ULP double normalization noise cannot trigger a false crossing triangle.
    struct pt orig = make_pt(192.76615977068832, 123.04687433499515);
    struct vis_opts opts = { .max_radius = 194.08660288935235, .tol = 0.25 };
    struct vis_seg segs[] = {
        { make_pt(223.94263035912834, 154.21156537150998), make_pt(141.59426681917176, 71.870403746289057) },
        { make_pt(67.472051064325157, -2.2472434851801211), make_pt(149.82498330010009, 80.105697864409564) },
        { make_pt(149.82498330010009, 80.105697864406906), make_pt(67.471997805825652, -2.2561124832080992) },
        { make_pt(141.58968918245301, 71.87040374696528), make_pt(67.460696764874001, 124.81158021734808) },
        { make_pt(67.460696764874001, 124.81158021734808), make_pt(141.58967018347249, 71.870353258123373) },
        { make_pt(141.58967018347249, 71.870353258123373), make_pt(243.94264935790414, 174.22339541186693) },
        { make_pt(243.94264935790414, 174.22339541186693), make_pt(141.58967018347249, 71.870353258123373) },
    };
    vis_check_reg_case(test_loc_here(), orig, segs, array_len(segs), opts);

    // Direct minimal 7-vertex simple CW polygon extracted from id:000000 whose
    // padded Pass 0 loop stalls while 1-ULP double normalization flips a sign
    // on an adjacent edge: strict ear clipping must run before crossing cure.
    struct pt ring7[] = {
        make_pt(329.89921791051592, 260.12811884908092),
        make_pt(-1.1819213877159314, 125.77829012071726),
        make_pt(141.58968918245301, 71.87040374696528),
        make_pt(141.58965181322446, 71.87036637773673),
        make_pt(149.82498330010009, 80.105697864409564),
        make_pt(149.82498330010009, 80.105697864406906),
        make_pt(141.59426681917176, 71.870403746289057),
    };
    locus_cleanup(poly_free) struct poly poly7 = {0};
    poly_add_ring(&poly7, ring7, array_len(ring7), poly_ring_outer);
    double area7 = poly_area(&poly7);
    vis_check_tri_and_clean(&poly7, area7, 350.0, 16.0 * DBL_EPSILON * 350.0);
}

static void t_vis_reg_large_origin_sub_ulp_cone(void)
{
    // AFL++ round 4 (id:000000 / id:000003): narrow spotlight cone at large
    // world origin hitting a close wall so the two cone endpoints lie 1 ULP
    // apart in world space; midpoint oracle ray must evaluate relative to origin.
    struct pt orig0 = make_pt(981864818.29752707, 981864818.29752707);
    struct vis_opts opts0 = {
        .max_radius = 105.0000888283344,
        .dir = 0.22175947409243646,
        .spread = 0.0015618617968150878,
        .tol = 0.5,
    };
    struct vis_seg segs0[] = {
        { make_pt(981864767.12107432, 981864767.12105644), make_pt(981864820.06223297, 981864820.06220663) },
    };
    vis_check_reg_case(test_loc_here(), orig0, segs0, array_len(segs0), opts0);

    struct pt orig3 = make_pt(14083238.08557847, 14083238.08557847);
    struct vis_opts opts3 = {
        .max_radius = 105.0000888283344,
        .dir = 0.22175947189805933,
        .spread = 0.0015618617968150878,
        .tol = 0.5,
    };
    struct vis_seg segs3[] = {
        { make_pt(14083186.909125762, 14083186.909107881), make_pt(14083239.850284351, 14083239.850284548) },
    };
    vis_check_reg_case(test_loc_here(), orig3, segs3, array_len(segs3), opts3);
}

static void t_vis_reg_hot_cluster_converge(void)
{
    // AFL++ round 4 (id:000004 / id:000021): 4-way crossing near (50/3, 10/3)
    // relative with 1-ULP perturbed endpoints produces multiple distinct split
    // points inside one hot cluster; Iterated Snap Rounding must cluster them
    // into a single canonical representative rather than zig-zagging 32 passes.
    struct pt orig4 = make_pt(-116.86274509803924, -116.86274509803924);
    struct vis_opts opts4 = {
        .bounds = make_bbox(
                -173.8759431508096, -173.88235287813544,
                -29.971828097441076, 18.540086932739868),
    };
    struct vis_seg segs4[] = {
        { make_pt(-216.86274509803923, -206.86274509803923), make_pt(-16.862745098039241, -46.862745098039241) },
        { make_pt(-16.862745098039241, -46.862745098039241), make_pt(-166.86274509803923, -166.86274509803923) },
        { make_pt(-66.862745098039255, -56.862745098039255), make_pt(-166.86274509803923, -226.86274509803923) },
        { make_pt(-106.86274509803924, -106.86274509803924), make_pt(-26.862745098039241, -186.86274509803923) },
    };
    vis_check_reg_case(test_loc_here(), orig4, segs4, array_len(segs4), opts4);

    // 1-ULP shifted cluster at (-50/3, -70/3) relative (id:000021).
    struct pt orig21 = make_pt(-199.97951133578434, -57.254934840129323);
    struct vis_opts opts21 = {
        .bounds = make_bbox(
                -326.84225622966301, -184.11767993816852,
                -109.37774284228038, 77.735299534399786),
    };
    struct vis_seg segs21[] = {
        { make_pt(-299.97951133578431, -147.25493484012932), make_pt(-99.979511335784338, 12.745065159870677) },
        { make_pt(-99.979511335784338, 12.745065159870677), make_pt(-249.97951133578434, -107.25493484012932) },
        { make_pt(-169.97951133578434, -127.25493484012932), make_pt(-249.97951133578434, -47.254934840129323) },
        { make_pt(-269.97951133578431, -147.25493484012932), make_pt(-189.97951133578434, -47.254934840129323) },
    };
    vis_check_reg_case(test_loc_here(), orig21, segs21, array_len(segs21), opts21);

    // Rotated cone straddling u_min with a multi-segment cluster crossing at u_min.
    double a_min = 0.35;
    double ca = cos(a_min), sa = sin(a_min);
    struct pt p_u = make_pt(30.0 * ca, 30.0 * sa);
    struct vis_opts opts_umin = {
        .bounds = make_bbox(-100.0, -100.0, 100.0, 100.0),
        .dir = a_min + 0.5,
        .spread = 0.5,
    };
    struct vis_seg segs_umin[] = {
        { make_pt(p_u.x - 10.0 * sa, p_u.y + 10.0 * ca),
          make_pt(p_u.x + 12.0 * sa, p_u.y - 12.0 * ca) },
        { make_pt(p_u.x - 10.0 * ca - 5.0 * sa, p_u.y - 10.0 * sa + 5.0 * ca + 1e-15),
          make_pt(p_u.x + 10.0 * ca + 5.0 * sa, p_u.y + 10.0 * sa - 5.0 * ca) },
        { make_pt(p_u.x - 5.0 * ca - 8.0 * sa, p_u.y - 5.0 * sa + 8.0 * ca),
          make_pt(p_u.x + 5.0 * ca + 8.0 * sa + 1e-15, p_u.y + 5.0 * sa - 8.0 * ca) },
    };
    vis_check_reg_case(test_loc_here(), pt_nil(), segs_umin, array_len(segs_umin), opts_umin);
}

static void t_vis_reg_umin_dedup_flags(void)
{
    // AFL++ round 5 (id:000000): len=0 combined circle + bounds enclosure under
    // rotated spotlight cone (a_min = 3*pi/4) where a circle chord endpoint
    // sits <= 0.5 ULP past u_min; vis_dedup_segs() must not merge the [a, 2*pi]
    // and [0, b] pieces sharing (a, b) into one full-circle spanning segment.
    struct pt orig0 = make_pt(-55.692401960781723, -120.28523837234464);
    struct vis_opts opts0 = {
        .bounds = make_bbox(
                -112.71200980421824, -157.00818290882728,
                -25.692401960781723, -90.285238372344494),
        .max_radius = 77.803921568627445,
        .dir = 3.9269908169872414,
        .spread = 1.5707963267948966,
        .tol = 0.25,
    };
    vis_check_reg_case(test_loc_here(), orig0, nullptr, 0, opts0);

    // AFL++ round 5 (id:000001): max_radius-only enclosure with crossing walls
    // under rotated cone (a_min = 3*pi/4) triggering post-u_min dedup with a
    // <= 0.5-ULP end_at_umin circle chord.
    struct pt orig1 = make_pt(-187.4621108174324, -191.86274509797104);
    struct vis_opts opts1 = {
        .max_radius = 12.945602238649922,
        .dir = 3.9269908169872414,
        .spread = 1.5707963267948966,
        .tol = 0.25,
    };
    struct vis_seg segs1[] = {
        { make_pt(-147.4621108174324, -311.86274509797101), make_pt(-307.4621108174324, -81.862745097971043) },
        { make_pt(-87.462110817432404, -161.86274509797104), make_pt(-287.4621108174324, -221.86274509797104) },
    };
    vis_check_reg_case(test_loc_here(), orig1, segs1, array_len(segs1), opts1);
}

static void t_vis_reg_umin_cluster_snap(void)
{
    // AFL++ round 5 (id:000045, minimized to 1 wall): wall crosses bounds edge
    // ~1 ULP past rotated u_min (3*pi/4); post-u_min hot-point clustering snaps
    // the intersection onto p_cut and collapses the [0, intersection] stub, so
    // outgoing segments must inherit a_is_zero rather than leaking a sub-ULP gap.
    struct pt orig45 = make_pt(164.79134547822696, -187.52956464833468);
    struct vis_opts opts45 = {
        .bounds = make_bbox(
                107.77174690466074, -217.52956504810751,
                259.80479705445987, -157.52956464833468),
        .max_radius = 188.12508905012567,
        .dir = 3.9269908169872414,
        .spread = 1.5707963267948966,
        .tol = 0.25,
    };
    struct vis_seg segs45[] = {
        { make_pt(194.79134547822696, -167.52956464833468), make_pt(74.791345478226958, -147.52956464833468) },
    };
    vis_check_reg_case(test_loc_here(), orig45, segs45, array_len(segs45), opts45);

    // Same corner cluster with an extra crossing near u_min that flips cluster
    // representative selection onto the p_cut sitting <= 0.5 ULP before u_min:
    // outgoing edges must inherit a_is_zero without re-splitting in a 32-pass loop.
    struct vis_seg segs45_rev[] = {
        { make_pt(194.79134547822696, -167.52956464833468), make_pt(74.791345478226958, -147.52956464833468) },
        { make_pt(184.79134547822696, -157.52956464833468), make_pt(104.79134547822696, -157.52956464833468) },
    };
    vis_check_reg_case(test_loc_here(), orig45, segs45_rev, array_len(segs45_rev), opts45);
}

static void t_vis_reg_apex_close_hit(void)
{
    // AFL++ round 1 (vis_fuzz id:000001): diagonal wall ~2.1e-14 from origin
    // produces a valid u_max cone-boundary hit within eps2 of origin while
    // max_coord = 50; vis_ring_dedup_close() must compare against apex with
    // pt_eq() rather than eps2 so the covered cone sector is not deleted.
    struct pt orig = make_pt(-199.80920282356882, -140.46820849178604);
    struct vis_opts opts = {
        .bounds = make_bbox(
                -234.0310141796063, -140.4852035633844,
                -150.98504151842178, -110.40619940944592),
        .dir = 0.22175948143820357,
        .spread = 2.3162847222639682,
        .tol = 0.5,
    };
    struct vis_seg segs[] = {
        { make_pt(-169.80920282356882, -110.46820849178604),
          make_pt(-191.68420282356885, -132.34320849178604) },
        { make_pt(-191.68420282356885, -132.34320849178604),
          make_pt(-207.30920282356885, -147.96820849178604) },
        { make_pt(-207.30920282356885, -147.96820849178604),
          make_pt(-216.68420282356885, -157.34320849178604) },
        { make_pt(-216.68420282356885, -157.34320849178604),
          make_pt(-219.80920282356885, -160.46820849178604) },
        { make_pt(-219.80920282356885, -160.46820849178604),
          make_pt(-216.68420282356885, -157.34320849178604) },
        { make_pt(-216.68420282356885, -157.34320849178604),
          make_pt(-207.30920282356885, -147.96820849178604) },
        { make_pt(-207.30920282356885, -147.96820849178604),
          make_pt(-191.68420282356885, -132.34320849178604) },
        { make_pt(-191.68420282356885, -132.34320849178604),
          make_pt(-169.80920282356882, -110.46820849178604) },
        { make_pt(-189.80920282356882, -110.46820849178604),
          make_pt(-159.80920282356882, -110.46820849178604) },
        { make_pt(-159.80920282356882, -110.46820849178604),
          make_pt(-159.80920282356882, -80.468208491786044) },
        { make_pt(-159.80920282356882, -80.468208491786044),
          make_pt(-189.80920282356882, -80.468208491786044) },
        { make_pt(-189.80920282356882, -80.468208491786044),
          make_pt(-189.80920282356882, -110.46820849178604) },
    };
    vis_check_reg_case(test_loc_here(), orig, segs, array_len(segs), opts);
}

static void t_vis_reg_world_ulp_grazing(void)
{
    // AFL++ round 2 (id:000027): full 360 sweep with wall < 0.5 ULP from a 1e9
    // origin snaps onto origin (t1 == 0) in world space while exact brute rays
    // hit +0.2 ULP ahead; vis_test_ray_poly() must count outward t1 <= 0 grazes.
    struct pt orig27 = make_pt(1e9, -1e9);
    struct vis_opts opts27 = { .max_radius = 72.658088235294116, .tol = 0.5 };
    struct vis_seg segs27[] = {
        { make_pt(1000000150.0, -999999850.0),
          make_pt(999999977.03857672, -1000000028.0883789) },
        { make_pt(999999977.03857672, -1000000028.0883789),
          make_pt(999999977.05882359, -1000000022.9411764) },
        { make_pt(999999977.05882359, -1000000022.9411764),
          make_pt(1000000150.0, -999999850.00000024) },
        { make_pt(1000000033.3087449, -999999850.0),
          make_pt(1000000014.5588236, -1000000022.9411764) },
        { make_pt(1000000014.5588236, -1000000022.9411764),
          make_pt(999999977.05882359, -1000000022.9411764) },
    };
    vis_check_reg_case(test_loc_here(), orig27, segs27, array_len(segs27), opts27);

    // AFL++ round 2 (id:000029): reflex spotlight cone whose u_min and u_max
    // hits both quantize onto the same non-origin world vertex P; vis_poly()
    // must unwrap the P -> apex -> P pinch into a simple 4-vertex ring.
    struct pt orig29 = make_pt(1e9, 1e9);
    struct vis_opts opts29 = {
        .max_radius = 90.470588040902825,
        .dir = 0.85007801210991296,
        .spread = 3.1373515947662636,
        .tol = 0.5,
    };
    struct vis_seg segs29[] = {
        { make_pt(999999977.05882359, 999999977.05882359),
          make_pt(1000000150.0, 1000000149.9999998) },
        { make_pt(999999977.05882359, 999999971.87500215),
          make_pt(1000000007.0588236, 999999971.87500215) },
        { make_pt(1000000007.0588236, 999999971.87500215),
          make_pt(1000000007.0588236, 1000000001.8750021) },
        { make_pt(1000000007.0588236, 1000000001.8750021),
          make_pt(999999977.05882359, 1000000001.8750021) },
        { make_pt(999999977.05882359, 1000000001.8750021),
          make_pt(999999977.05882359, 999999971.87500215) },
    };
    locus_cleanup(poly_free) struct poly out29 = {0};
    expect(vis_poly(orig29, segs29, array_len(segs29), opts29, &out29));
    vis_check_poly_valid(
            test_loc_here(), orig29, segs29, array_len(segs29), opts29, &out29, true);
    expect_eq(out29.verts.len, 4U);
    for (size_t i = 0; i < out29.verts.len; ++i) {
        expect(!pt_eq(out29.verts.v[i], orig29));
        for (size_t j = i + 1; j < out29.verts.len; ++j)
            expect(!pt_eq(out29.verts.v[i], out29.verts.v[j]));
    }
}

static void t_vis_reg_world_ulp_collapse(void)
{
    // AFL++ round 2 (id:000021): cone-boundary hit < 0.5 ULP from -1e9 origin
    // quantizes onto origin while oblique rays in the collapsed sector hit at ~1e-7.
    struct pt orig21 = make_pt(-1e9, -1e9);
    struct vis_opts opts21 = {
        .max_radius = 141.88235294117757,
        .dir = -0.6891769626398303,
        .spread = 3.1355205129359485,
        .tol = 0.25,
    };
    struct vis_seg segs21[] = {
        { make_pt(-1000000019.7825712, -1000000020.4417509),
          make_pt(-999999983.05161417, -1000000020.5882353) },
        { make_pt(-999999983.05161417, -1000000020.5882353),
          make_pt(-999999857.05882359, -999999857.05882299) },
        { make_pt(-1000000020.5882353, -1000000019.4585772),
          make_pt(-1000000113.9705882, -999999933.78850365) },
        { make_pt(-1000000113.9705882, -999999933.78850365),
          make_pt(-1000000020.5882353, -1000000020.5925487) },
        { make_pt(-999999857.05882359, -999999857.05882299),
          make_pt(-1000000020.5882353, -1000000020.5882353) },
    };
    vis_check_reg_case(test_loc_here(), orig21, segs21, array_len(segs21), opts21);

    // AFL++ round 2 (id:000062): cone wedge bounded by wall 0.466 ULP from
    // -1e9 origin inverts to negative area (-7.1e-15) upon world quantization
    // so vis_poly() returns empty and vis_test_world_collapsed() must accept it.
    struct pt orig62 = make_pt(-1e9, -1e9);
    struct vis_opts opts62 = {
        .bounds = make_bbox(
                -1000000032.2622206, -1000000046.2667978,
                -999999913.92299438, -999999942.98037612),
        .dir = -2.5513900581270543,
        .spread = 0.15061183837789882,
        .tol = 0.25,
    };
    struct vis_seg segs62[] = {
        { make_pt(-999999851.80147099, -999999851.80147064),
          make_pt(-1000000041.7647059, -1000000041.7647059) },
        { make_pt(-1000000010.6292161, -1000000011.1764705),
          make_pt(-999999855.44097793, -1000000011.1764706) },
    };
    locus_cleanup(poly_free) struct poly out62 = {0};
    expect(vis_poly(orig62, segs62, array_len(segs62), opts62, &out62));
    expect_eq(out62.rings.len, 0U);
    expect(vis_test_world_collapsed(orig62, segs62, array_len(segs62), opts62, true));

    // AFL++ vis_fuzz (id:000004): minimized 3-segment cone at odd-LSB origin
    // 0x1.cc7716e3f971dp+28 (ulp = 0x1p-24). Seg 1 (0.354 ULP from origin)
    // crosses +u_min at 0.5*ulp + 1.8e-24 (rounding UP to origin + 1 ULP on the
    // un-split segment), while splitting seg 1 at the nearest-double crossing
    // with seg 0 shifts the +u_min intercept by -2.265e-16 across the 0.5-ULP
    // tie so raw_pts[0] rounds down onto origin and is stripped cleanly.
    struct pt orig_tie = make_pt(482832750.24839956, 482832750.24839956);
    struct vis_opts opts_tie = {
        .bounds = make_bbox(
                482832657.66947031, 482832619.81583053,
                482832880.67977208, 482832866.91506624),
        .dir = M_PI,
        .spread = 0.5 * M_PI,
        .tol = 0.5,
    };
    struct vis_seg segs_tie[] = {
        { make_pt(482832745.43035614, 482832745.43207216),
          make_pt(482832744.95428193, 482832744.95413888) },
        { make_pt(482832755.54251719, 482832755.54251719),
          make_pt(482832744.95428193, 482832744.95428199) },
        { make_pt(482832796.71898776, 482832796.71898776),
          make_pt(482832606.1307525, 482832606.13075238) },
    };
    vis_check_reg_case(test_loc_here(), orig_tie, segs_tie, array_len(segs_tie), opts_tie);
    expect(vis_test_ray_collapses_half_ulp(orig_tie, make_pt(0.0, 1.0), 0x1p-25));
    expect(!vis_test_ray_collapses_half_ulp(orig_tie, make_pt(0.0, 1.0), 0x1p-24));
}

static void t_vis_reg_world_quant_star(void)
{
    // id:000115: wall corner near x == y quantizes onto the origin-apex diagonal,
    // turning a star wall edge into an apex-crossing bowtie + radial step flip.
    struct pt orig115 = make_pt(-1e9, -1e9);
    struct vis_opts opts115 = {
        .bounds = make_bbox(
                -1000000034.0546, -1000000157.6355636,
                -999999969.9840827, -999999935.45291173),
        .dir = 2.6414759690354055,
        .spread = 1.9073843373475441,
        .tol = 0.5,
    };
    struct vis_seg segs115[] = {
        { make_pt(-1000000042.9384587, -999999859.37259614),
          make_pt(-1000000071.0661764, -1000000144.8045893) },
        { make_pt(-1000000020.5882353, -1000000020.5882353),
          make_pt(-999999857.05882347, -999999857.05882323) },
        { make_pt(-1000000149.9632679, -999999855.45639157),
          make_pt(-999999892.12770462, -1000000070.2759501) },
        { make_pt(-999999859.33694279, -999999855.43823242),
          make_pt(-1000000046.1559947, -999999941.75709462) },
        { make_pt(-1000000046.1559947, -999999941.75709462),
          make_pt(-1000000020.5882353, -999999968.34745514) },
        { make_pt(-999999864.82868135, -999999992.46323812),
          make_pt(-1000000042.9412253, -999999863.56619561) },
        { make_pt(-1000000042.9412253, -999999863.56619561),
          make_pt(-1000000020.5882353, -1000000020.5882355) },
        { make_pt(-1000000140.6462544, -1000000020.6086283),
          make_pt(-999999859.35374558, -999999979.39137173) },
    };
    vis_check_reg_case(test_loc_here(), orig115, segs115, array_len(segs115), opts115);

    // id:000106: reflex cone u_min/u_max hits quantize onto shared diagonal point
    // whose 0.5-ULP rounding flips both adjacent edges CCW relative to -1e9 origin.
    struct pt orig106 = make_pt(-1e9, -1e9);
    struct vis_opts opts106 = {
        .bounds = make_bbox(
                -1000000034.0546, -1000000157.6355636,
                -999999965.96919012, -999999840.0031116),
        .dir = 0.90399743900747431,
        .spread = 3.1373515947662636,
        .tol = 0.5,
    };
    struct vis_seg segs106[] = {
        { make_pt(-1000000042.9411767, -999999859.37259614),
          make_pt(-1000000071.0661764, -1000000144.8045893) },
        { make_pt(-1000000020.5882353, -1000000020.5882353),
          make_pt(-999999857.0588237, -999999857.05882323) },
        { make_pt(-999999857.0588237, -999999857.05882323),
          make_pt(-1000000022.9411764, -1000000022.9411765) },
        { make_pt(-1000000022.9411764, -1000000022.9411765),
          make_pt(-999999977.05882359, -999999977.05882347) },
        { make_pt(-1000000022.9411503, -999999854.68750012),
          make_pt(-1000000025.8087776, -1000000022.9411764) },
        { make_pt(-1000000149.9998573, -999999908.99672449),
          make_pt(-999999850.00014269, -1000000091.0032755) },
    };
    vis_check_reg_case(test_loc_here(), orig106, segs106, array_len(segs106), opts106);

    // id:000111: single u_min boundary vertex rounds onto diagonal x == y,
    // flipping edge v0 -> v1 backward across the excluded cone wedge.
    struct pt orig111 = make_pt(-1e9, -1e9);
    struct vis_opts opts111 = {
        .bounds = make_bbox(
                -1000000034.0546, -1000000157.6355636,
                -999999965.96919012, -999999966.73406863),
        .dir = 0.054119244158302493,
        .spread = 2.4076070507311833,
        .tol = 0.25,
    };
    struct vis_seg segs111[] = {
        { make_pt(-1000000043.0510397, -1000000149.9997135),
          make_pt(-1000000020.5882353, -1000000020.5882902) },
        { make_pt(-1000000020.588315, -999999857.05882359),
          make_pt(-999999857.0588237, -999999857.05882323) },
        { make_pt(-999999857.0588237, -999999857.05882323),
          make_pt(-1000000022.9411764, -1000000022.9411765) },
        { make_pt(-1000000043.0510397, -1000000149.9997135),
          make_pt(-1000000140.6249995, -1000000020.608628) },
        { make_pt(-1000000150.0, -1000000149.9999994),
          make_pt(-999999850.0, -999999850.0000006) },
    };
    vis_check_reg_case(test_loc_here(), orig111, segs111, array_len(segs111), opts111);

    // Sub-epsilon forward radial wall jump (|c|/d ~ 7e-17 rad < vis_collinear_sin2_eps)
    // where world exponent is smaller than relative exponent must not trigger collapse.
    struct pt orig_rad = make_pt(46.508395506165499, -63.049143818280044);
    struct vis_opts opts_rad = {
        .bounds = make_bbox(
                -21.499630772125784, -219.30448719147594,
                185.69729173140169, 81.02587130945804),
        .tol = 0.25,
    };
    struct vis_seg segs_rad[] = {
        { make_pt(128.1759942714632, 11.273338684459645),
          make_pt(-17.318925074356471, 10.172655616666503) },
        { make_pt(151.94968327440691, -82.279408123678792),
          make_pt(99.124644453852568, -172.70944259581151) },
        { make_pt(82.377083914008068, -190.9494061685611),
          make_pt(-58.544599868485847, -99.23987473710838) },
        { make_pt(-58.544599868485847, -99.23987473710838),
          make_pt(-97.257461183191083, -67.881303377286486) },
        { make_pt(188.22845708542619, -9.5296793081617466),
          make_pt(69.476724511975164, 12.349734134600396) },
        { make_pt(-51.548863530499361, -67.838695586962388),
          make_pt(-4.6568571295839831, 53.772828377476486) },
        { make_pt(-4.6568571295839831, 53.772828377476486),
          make_pt(94.778031515846664, -25.619419782779659) },
        { make_pt(54.016329288595557, -142.0820628262899),
          make_pt(145.26383143487675, -84.191083598241846) },
        { make_pt(-84.74351840324718, 44.164496225436579),
          make_pt(-62.37246076875681, -26.337244014216054) },
    };
    vis_check_reg_case(
            test_loc_here(), orig_rad, segs_rad, array_len(segs_rad), opts_rad);
}

static void t_vis_reg_reflex_collapsed_wedge(void)
{
    // id:000063: normal-scale reflex cone whose excluded wedge collapses onto a
    // shared vertex P (!has_apex); excluded-sector sweep rays hit the unwrapped
    // wall edge once at best_brute while distant points remain outside the ring.
    struct pt orig63 = make_pt(-114.4531251168786, -190.25154076359127);
    struct vis_opts opts63 = {
        .bounds = make_bbox(
                -147.09773296001714, -247.27554981369872,
                31.001532267262178, -189.25154076359763),
        .dir = 6.2831853071795845,
        .spread = 3.1382919783111856,
        .tol = 0.25,
    };
    struct vis_seg segs63[] = {
        { make_pt(-83.2687558613639, -241.42801135182657),
          make_pt(31.355698412533172, -213.19271723467597) },
        { make_pt(31.355698412533172, -213.19271723467597),
          make_pt(-137.39430158746686, -213.19271723417953) },
        { make_pt(-137.39430158746686, -213.19271723417953),
          make_pt(-137.39430158746686, -213.19271723418015) },
        { make_pt(-137.39430158746686, -213.19271723418015),
          make_pt(-91.511948646290335, -167.31036429300238) },
        { make_pt(-91.511948646290335, -167.31036429300238),
          make_pt(-137.39430158746686, -213.19271723417953) },
        { make_pt(-137.39430158746686, -213.19271723417953),
          make_pt(-91.511948646290335, -167.310364293003) },
    };
    vis_check_reg_case(test_loc_here(), orig63, segs63, array_len(segs63), opts63);
}

static void t_vis_reg_world_slit_collapse(void)
{
    // id:000079: narrow diagonal sliver collapse where 1-ULP pt_madd jitter
    // gives tiny positive ring area (~2e-13) within jitter tolerance.
    struct pt orig79 = make_pt(-1e9, -1e9);
    struct vis_opts opts79 = {
        .bounds = make_bbox(
                -1000000034.0546, -1000000157.6355636,
                -999999969.9840827, -999999966.73406863),
        .dir = 2.9993623568984651,
        .spread = 0.922453951409967,
        .tol = 0.5,
    };
    struct vis_seg segs79[] = {
        { make_pt(-1000000042.9411767, -999999859.37259614),
          make_pt(-1000000071.0661764, -1000000143.8524408) },
        { make_pt(-1000000020.5882353, -1000000020.5882353),
          make_pt(-999999857.05882347, -999999857.05882323) },
        { make_pt(-1000000042.9260944, -1000000149.999885),
          make_pt(-999999957.07390559, -999999850.00011504) },
    };
    locus_cleanup(poly_free) struct poly out79 = {0};
    expect(vis_poly(orig79, segs79, array_len(segs79), opts79, &out79));
    expect_eq(out79.rings.len, 0U);
    expect(vis_test_world_collapsed(orig79, segs79, array_len(segs79), opts79, true));

    // id:000101 & id:000109: narrow and reflex-cone sub-ULP slits extending to
    // distant bounds collapse to zero world area.
    struct pt orig101 = make_pt(-1e9, -1e9);
    struct vis_opts opts101 = {
        .bounds = make_bbox(
                -1000000085.0567069, -1000000076.3867378,
                -999999923.06618476, -999999913.92156863),
        .dir = 1.2783474012926979,
        .spread = 1.4738887133752649,
        .tol = 0.5,
    };
    struct vis_seg segs101[] = {
        { make_pt(-1000000020.5992552, -999999954.52733099),
          make_pt(-1000000020.5882353, -1000000020.6171316) },
        { make_pt(-1000000042.9411767, -999999859.37259614),
          make_pt(-1000000071.0661764, -1000000144.8045893) },
        { make_pt(-1000000020.5882353, -1000000020.5882353),
          make_pt(-999999857.0588237, -999999857.05882323) },
        { make_pt(-999999857.0588237, -999999857.05882323),
          make_pt(-1000000022.9411764, -1000000022.9411765) },
        { make_pt(-1000000020.5992552, -999999954.52733099),
          make_pt(-1000000140.6249995, -1000000020.608628) },
    };
    locus_cleanup(poly_free) struct poly out101 = {0};
    expect(vis_poly(orig101, segs101, array_len(segs101), opts101, &out101));
    expect_eq(out101.rings.len, 0U);
    expect(vis_test_world_collapsed(orig101, segs101, array_len(segs101), opts101, true));

    struct pt orig109 = make_pt(-1e9, -1e9);
    struct vis_opts opts109 = {
        .bounds = make_bbox(
                -1000000034.0546, -1000000157.6355636,
                -999999965.96919012, -999999893.60906863),
        .dir = 0.054119244158302493,
        .spread = 1.8959719583670802,
        .tol = 0.25,
    };
    struct vis_seg segs109[] = {
        { make_pt(-1000000042.9411767, -999999968.82352924),
          make_pt(-1000000071.0661764, -1000000144.8045893) },
        { make_pt(-1000000020.5882353, -1000000020.5882353),
          make_pt(-999999857.0588237, -999999857.05882323) },
        { make_pt(-999999857.0588237, -999999857.05882323),
          make_pt(-1000000022.9411764, -1000000022.9411765) },
        { make_pt(-1000000042.9411767, -999999968.82352924),
          make_pt(-1000000140.6249995, -1000000020.608628) },
        { make_pt(-1000000150.0, -1000000149.9999994),
          make_pt(-999999850.0, -999999850.0000006) },
    };
    locus_cleanup(poly_free) struct poly out109 = {0};
    expect(vis_poly(orig109, segs109, array_len(segs109), opts109, &out109));
    expect_eq(out109.rings.len, 0U);
    expect(vis_test_world_collapsed(orig109, segs109, array_len(segs109), opts109, true));

    // Genuine visible corridors (wedge or narrow parallel slit > 2*ulp_tol wide)
    // must never be flagged as world-collapsed.
    struct vis_opts open_opts = {
        .bounds = make_bbox(-1000000050.0, -1000000050.0, -999999950.0, -999999950.0),
        .dir = 0.0,
        .spread = 0.005,
    };
    expect(!vis_test_world_collapsed(orig109, nullptr, 0, open_opts, true));

    struct vis_seg slit_open[] = {
        { make_pt(-1000000000.0 - 1e-7, -1000000000.0 - 60.0),
          make_pt(-1000000000.0 - 1e-7, -1000000000.0 - 1.2e-6) },
        { make_pt(-1000000000.0 - 1e-7, -1000000000.0 - 1.2e-6),
          make_pt(-999999950.0, -1000000000.0 - 1.2e-6) },
        { make_pt(-1000000000.0 - 1e-7, -1000000000.0 + 60.0),
          make_pt(-1000000000.0 - 1e-7, -1000000000.0 + 1.2e-6) },
        { make_pt(-1000000000.0 - 1e-7, -1000000000.0 + 1.2e-6),
          make_pt(-999999950.0, -1000000000.0 + 1.2e-6) },
    };
    struct vis_opts slit_open_opts = {
        .bounds = make_bbox(-1000000050.0, -1000000050.0, -999999950.0, -999999950.0),
        .dir = 0.0,
        .spread = 0.5,
    };
    expect(!vis_test_world_collapsed(
            orig109, slit_open, array_len(slit_open), slit_open_opts, true));

    // id:000118 & id:000122: bidirectional collinear slits through origin along x == y
    // where hits extend in opposite directions on the same line with < 1 ULP width.
    struct pt orig118 = make_pt(-1e9, -1e9);
    struct vis_opts opts118 = {
        .bounds = make_bbox(
                -1000000034.0546, -1000000157.6355636,
                -999999965.96919012, -999999942.35906863),
        .dir = 0.34857908721421271,
        .spread = 2.6927592626940213,
        .tol = 0.25,
    };
    struct vis_seg segs118[] = {
        { make_pt(-1000000020.5882353, -999999985.45902193),
          make_pt(-1000000071.0661764, -999999908.99672449) },
        { make_pt(-1000000020.5882353, -1000000020.5882353),
          make_pt(-999999857.0588237, -999999857.05882323) },
        { make_pt(-999999857.0588237, -999999857.05882323),
          make_pt(-1000000022.9411764, -1000000022.9411765) },
        { make_pt(-1000000022.9411764, -1000000022.9411765),
          make_pt(-1000000022.946061, -1000000046.1424351) },
        { make_pt(-1000000150.0, -1000000149.9999994),
          make_pt(-999999850.0, -999999850.0000006) },
    };
    locus_cleanup(poly_free) struct poly out118 = {0};
    expect(vis_poly(orig118, segs118, array_len(segs118), opts118, &out118));
    expect_eq(out118.rings.len, 0U);
    expect(vis_test_world_collapsed(orig118, segs118, array_len(segs118), opts118, true));

    struct pt orig122 = make_pt(-1e9, -1e9);
    struct vis_opts opts122 = {
        .bounds = make_bbox(
                -1000000034.0546, -1000000157.6355636,
                -999999965.96919012, -999999966.73406863),
        .dir = -1.9625253912882428,
        .spread = 2.9961716034974888,
        .tol = 0.25,
    };
    struct vis_seg segs122[] = {
        { make_pt(-1000000042.9411767, -999999859.37259614),
          make_pt(-1000000071.0661764, -1000000144.8045893) },
        { make_pt(-1000000020.5882353, -1000000020.5882353),
          make_pt(-999999857.0588237, -999999857.05882323) },
        { make_pt(-999999857.0588237, -999999857.05882323),
          make_pt(-1000000022.9411764, -1000000022.9411765) },
        { make_pt(-1000000042.9411767, -999999859.37259614),
          make_pt(-1000000020.5882356, -1000000022.9411764) },
        { make_pt(-1000000020.5882356, -1000000022.9411764),
          make_pt(-999999979.41176438, -999999977.05882359) },
    };
    locus_cleanup(poly_free) struct poly out122 = {0};
    expect(vis_poly(orig122, segs122, array_len(segs122), opts122, &out122));
    expect_eq(out122.rings.len, 0U);
    expect(vis_test_world_collapsed(orig122, segs122, array_len(segs122), opts122, true));

    // Bidirectional 2.4e-6-wide open horizontal corridor must not be flagged collapsed.
    struct vis_seg slit_bidir_open[] = {
        { make_pt(-1000000050.0, -1000000000.0 - 1.2e-6),
          make_pt(-999999950.0, -1000000000.0 - 1.2e-6) },
        { make_pt(-1000000050.0, -1000000000.0 + 1.2e-6),
          make_pt(-999999950.0, -1000000000.0 + 1.2e-6) },
    };
    struct vis_opts bidir_open_opts = {
        .bounds = make_bbox(-1000000050.0, -1000000050.0, -999999950.0, -999999950.0),
    };
    expect(!vis_test_world_collapsed(
            orig122, slit_bidir_open, array_len(slit_bidir_open), bidir_open_opts, false));

    // id:000125: 1-ULP wide radial needle at 1e9 origin with world area ~ 1e-17 * span^2
    // (< tri_area_eps = 1e-15) collapses cleanly instead of failing poly_triangulate.
    struct pt orig125 = make_pt(-1e9, -1e9);
    struct vis_opts opts125 = {
        .bounds = make_bbox(
                -1000000030.0079691, -1000000157.6355636,
                -999999965.96919012, -999999966.73406863),
        .dir = 0.054433830062067923,
        .spread = 1.6472088873337278,
        .tol = 0.25,
    };
    struct vis_seg segs125[] = {
        { make_pt(-1000000042.9411767, -999999859.37259614),
          make_pt(-1000000071.0661764, -1000000140.6251431) },
        { make_pt(-1000000020.5882353, -1000000020.5882353),
          make_pt(-999999857.0588237, -999999857.05882323) },
        { make_pt(-999999857.0588237, -999999857.05882323),
          make_pt(-1000000022.9411764, -1000000022.9411765) },
        { make_pt(-1000000127.5646255, -1000000042.9411776),
          make_pt(-1000000051.1764706, -1000000125.1589786) },
        { make_pt(-1000000131.2712735, -1000000042.9411764),
          make_pt(-999999968.82351041, -999999971.83909464) },
    };
    locus_cleanup(poly_free) struct poly out125 = {0};
    expect(vis_poly(orig125, segs125, array_len(segs125), opts125, &out125));
    expect_eq(out125.rings.len, 0U);
    expect(vis_test_world_collapsed(orig125, segs125, array_len(segs125), opts125, true));
}

static void t_vis_reg_world_chain_repair(void)
{
    // AFL++ id:000000 / id:000001: 1-ULP needle along x == y relative to (1e9, -1e9)
    // where a depth-jump hit inverts by < 1 ULP behind the needle tip and
    // fixing it requires shifting two adjacent vertices across a new_bad plateau.
    struct pt orig0 = make_pt(1e9, -1e9);
    struct vis_opts opts0 = {
        .max_radius = 146.5625,
        .dir = 0.22628060132169336,
        .spread = 3.1370773586719367,
        .tol = 0.25,
    };
    struct vis_seg segs0[] = {
        { make_pt(1000000062.9411764, -999999937.0588237),
          make_pt(1000000093.602941, -999999906.3970592) },
        { make_pt(1000000093.602941, -999999906.3970592),
          make_pt(1000000103.8235294, -999999896.17647099) },
        { make_pt(1000000103.8235294, -999999896.17647099),
          make_pt(1000000093.602941, -999999906.39705908) },
        { make_pt(1000000093.602941, -999999906.39705908),
          make_pt(1000000062.9411764, -999999937.05882359) },
    };
    vis_check_reg_case(test_loc_here(), orig0, segs0, array_len(segs0), opts0);

    // AFL++ id:000002 / id:000003: shallow crossing pocket packed inside a 1-ULP
    // angular bracket near (-5.3, -5.3) relative to (1e9, -1e9); world quantization
    // flips an interior pair so chained 1-ULP DP shifts must propagate outward.
    struct vis_opts opts2 = {
        .max_radius = 181.33939297589546,
        .dir = 0.22628060131394223,
        .spread = 3.1370773586719367,
        .tol = 0.25,
    };
    struct vis_seg segs2[] = {
        { make_pt(999999994.70588231, -1000000005.2942612),
          make_pt(999999994.70588231, -1000000005.2942607) },
        { make_pt(999999994.70588231, -1000000005.2942612),
          make_pt(999999859.38779378, -1000000149.9840591) },
        { make_pt(999999859.38779378, -1000000149.9840591),
          make_pt(1000000140.6122062, -999999850.0159409) },
        { make_pt(999999994.70588231, -1000000004.7082424),
          make_pt(999999994.689942, -1000000005.2941177) },
        { make_pt(999999994.689942, -1000000005.2941177),
          make_pt(999999855.88235259, -1000000140.6433914) },
        { make_pt(999999994.70588231, -1000000005.2942612),
          make_pt(999999927.64705884, -1000000072.3529193) },
        { make_pt(999999855.88235295, -1000000144.1176471),
          make_pt(999999994.70588231, -1000000005.2942606) },
        { make_pt(999999994.70588231, -1000000005.2942606),
          make_pt(999999994.70589578, -1000000005.2940389) },
        { make_pt(999999994.70589578, -1000000005.2940389),
          make_pt(1000000005.2941042, -999999994.70596111) },
    };
    vis_check_reg_case(test_loc_here(), orig0, segs2, array_len(segs2), opts2);

    // Same 1-ULP needle and pocket under full 360-degree sweeps (!apex_open).
    struct vis_opts opts0_full = { .max_radius = opts0.max_radius, .tol = opts0.tol };
    vis_check_reg_case(test_loc_here(), orig0, segs0, array_len(segs0), opts0_full);

    struct vis_opts opts2_box = {
        .bounds = make_bbox(1e9 - 180.0, -1e9 - 180.0, 1e9 + 180.0, -1e9 + 180.0),
    };
    vis_check_reg_case(test_loc_here(), orig0, segs2, array_len(segs2), opts2_box);
}

static void t_vis_reg_cross_snap_origin(void)
{
    // AFL++ round 3 (id:000000): diagonal wall ~1.14e-14 from (1e9, -1e9) origin
    // crosses a long horizontal wall 3.22e-14 from its antipodal endpoint P = -B.
    // Snapping the crossing to P at the far endpoint's coordinate scale pulled
    // P -> B onto origin (P x B == 0), dropping the entire half-plane wall.
    struct pt orig_r3 = make_pt(1e9, -1e9);
    struct vis_opts opts_r3 = {
        .max_radius = 36.069018487577125,
        .dir = -3.14159265358975,
        .spread = 3.1344917124133227,
        .tol = 0.25,
    };
    struct vis_seg segs_r3_min[] = {
        { make_pt(1000000115.7752182, -1000000005.2941177),
          make_pt(999999994.70588219, -1000000005.2941173) },
        { make_pt(1000000005.2941178, -999999994.70588267),
          make_pt(999999994.70588183, -1000000005.2941177) },
    };
    vis_check_reg_case(
            test_loc_here(), orig_r3, segs_r3_min, array_len(segs_r3_min), opts_r3);

    // Same geometry at normal origin (0, 0) with a far-away endpoint (1e5) that
    // previously inflated snap tolerance across origin and flipped P -> B.
    struct vis_opts opts_far = { .bounds = make_bbox(-20.0, -20.0, 20.0, 20.0) };
    struct vis_seg segs_far[] = {
        { make_pt(-5.0, -5.0 - 2e-11), make_pt(5.0, 5.0) },
        { make_pt(-5.0, -5.0 + 2e-11), make_pt(1e5, -5.0) },
    };
    vis_check_reg_case(
            test_loc_here(), pt_nil(), segs_far, array_len(segs_far), opts_far);

    // Post-noding sub-segments spanning across origin (d_O dipped slightly below
    // vis_origin_collinear_eps via crossing snap, hot-pixel snap, or endpoint
    // clustering) must never be dropped by vis_emit_orient_split_umin().
    struct vis_seg segs_cross_snap[] = {
        { make_pt(-10.0, 1.80e-14), make_pt(10.0, 1.80e-14) },
        { make_pt(5.0, 1.00e-14), make_pt(5.0, 10.0) },
    };
    vis_check_reg_case(
            test_loc_here(), pt_nil(), segs_cross_snap, array_len(segs_cross_snap), opts_far);

    struct vis_seg segs_hot_snap[] = {
        { make_pt(-10.0, 1.80e-14), make_pt(10.0, 1.80e-14) },
        { make_pt(5.0, 1.60e-14), make_pt(5.0, 10.0) },
    };
    vis_check_reg_case(
            test_loc_here(), pt_nil(), segs_hot_snap, array_len(segs_hot_snap), opts_far);

    struct vis_seg segs_cluster_remap[] = {
        { make_pt(-10.0, 1.80e-14), make_pt(10.0, 1.80e-14) },
        { make_pt(-10.0, 1.00e-14), make_pt(-10.0, 10.0) },
        { make_pt(10.0, 1.00e-14), make_pt(10.0, 10.0) },
        { make_pt(0.0, -10.0), make_pt(0.0, 10.0) },
    };
    vis_check_reg_case(
            test_loc_here(), pt_nil(), segs_cluster_remap, array_len(segs_cluster_remap), opts_far);

    // Hot-point snap in vis_seg_hits_hot_pt() must not pull a near-origin wall
    // onto a nearby hot point on the opposite side of origin (0, 0).
    struct vis_seg segs_hot_across[] = {
        { make_pt(-10.0, 1.80e-14), make_pt(10.0, 1.80e-14) },
        { make_pt(-10.0, 0.20e-14), make_pt(-10.0, 10.0) },
        { make_pt(10.0, 0.20e-14), make_pt(10.0, 10.0) },
        { make_pt(10.0 - 1e-15, -10.0), make_pt(10.0 - 1e-15, 10.0) },
        { make_pt(9.0, -0.19e-14), make_pt(9.0, -10.0) },
    };
    vis_check_reg_case(
            test_loc_here(), pt_nil(), segs_hot_across, array_len(segs_hot_across), opts_far);
}

static void t_vis_regressions_afl(void)
{
    t_vis_reg_half_cones();
    t_vis_reg_sweep_ties();
    t_vis_reg_axis_noding();
    t_vis_reg_post_umin_noding();
    t_vis_reg_ring_simplify();
    t_vis_reg_oracle_graze();
    t_vis_reg_hairline_slivers();
    t_vis_reg_snap_noding();
    t_vis_reg_cone_world_collapse();
    t_vis_reg_hairline_tri_dup();
    t_vis_reg_hairline_strict_ear();
    t_vis_reg_large_origin_sub_ulp_cone();
    t_vis_reg_hot_cluster_converge();
    t_vis_reg_umin_dedup_flags();
    t_vis_reg_umin_cluster_snap();
    t_vis_reg_apex_close_hit();
    t_vis_reg_world_ulp_grazing();
    t_vis_reg_world_ulp_collapse();
    t_vis_reg_world_quant_star();
    t_vis_reg_reflex_collapsed_wedge();
    t_vis_reg_world_slit_collapse();
    t_vis_reg_world_chain_repair();
    t_vis_reg_cross_snap_origin();
}

static void t_vis_errors_and_split_budget(void)
{
    struct vis_opts ok_opts = { .bounds = make_bbox(0.0, 0.0, 100.0, 100.0) };
    struct pt ok_origin = make_pt(50.0, 50.0);

    locus_cleanup(poly_free) struct poly out = {0};

    // Pre-populate out to verify errors always leave out reset/empty.
    poly_add_rect(&out, 0.0, 0.0, 10.0, 10.0, poly_ring_outer);
    expect(!vis_poly(ok_origin, nullptr, 0, ok_opts, nullptr));

    expect(!vis_poly(make_pt(NAN, 50.0), nullptr, 0, ok_opts, &out));
    expect_eq(out.rings.len, 0U);

    poly_add_rect(&out, 0.0, 0.0, 10.0, 10.0, poly_ring_outer);
    expect(!vis_poly(ok_origin, nullptr, 1, ok_opts, &out));
    expect_eq(out.rings.len, 0U);

    // Non-finite segment endpoint.
    struct vis_seg bad_seg = { make_pt(10.0, 10.0), make_pt(INFINITY, 20.0) };
    expect(!vis_poly(ok_origin, &bad_seg, 1, ok_opts, &out));
    expect_eq(out.rings.len, 0U);

    // Invalid bounds when max_radius <= 0 (empty, origin on edge, origin outside).
    expect(!vis_poly(ok_origin, nullptr, 0, (struct vis_opts) { .bounds = bbox_nil() }, &out));
    expect(!vis_poly(make_pt(0.0, 50.0), nullptr, 0, ok_opts, &out));
    expect(!vis_poly(make_pt(-1.0, 50.0), nullptr, 0, ok_opts, &out));

    // Negative max_radius / spread, and non-finite opts fields.
    expect(!vis_poly(ok_origin, nullptr, 0, (struct vis_opts) {
        .bounds = ok_opts.bounds, .max_radius = -5.0,
    }, &out));
    expect(!vis_poly(ok_origin, nullptr, 0, (struct vis_opts) {
        .bounds = ok_opts.bounds, .spread = -0.1,
    }, &out));
    expect(!vis_poly(ok_origin, nullptr, 0, (struct vis_opts) {
        .bounds = ok_opts.bounds, .dir = NAN,
    }, &out));

    // Split-budget overflow: dense crossing grid (550 x 550 > 262,144 crossings).
    locus_cleanup(arr_cleanup) vis_seg_arr dense = {0};
    for (int i = 0; i < 550; ++i) {
        double v = -40.0 + (80.0 * (double) i) / 549.0;
        if (fabs(v) < 0.05) v += 0.2;
        vis_seg_add(&dense, make_pt(-45.0, v), make_pt(45.0, v));
        vis_seg_add(&dense, make_pt(v, -45.0), make_pt(v, 45.0));
    }
    poly_add_rect(&out, 0.0, 0.0, 10.0, 10.0, poly_ring_outer);
    expect(!vis_poly(pt_nil(), dense.v, dense.len, (struct vis_opts) {
        .bounds = make_bbox(-50.0, -50.0, 50.0, 50.0),
    }, &out));
    expect_eq(out.rings.len, 0U);
}


// -----------------------------------------------------------------------------
// fuzz (PRNG + AFL++/--input)
// -----------------------------------------------------------------------------

static double vis_fuzz_bad_f64(struct test_fuzz *fz)
{
    static constexpr double bad[] = { NAN, INFINITY, -INFINITY };
    return bad[test_fuzz_index(fz, array_len(bad))];
}

static struct pt vis_fuzz_pt(struct test_fuzz *fz, struct pt origin, bool grid_mode)
{
    if (grid_mode) {
        return make_pt(
                origin.x + (double) (test_fuzz_irange(fz, -12, 12) * 10),
                origin.y + (double) (test_fuzz_irange(fz, -12, 12) * 10));
    }
    return make_pt(
            origin.x + test_fuzz_f64(fz, -150.0, 150.0),
            origin.y + test_fuzz_f64(fz, -150.0, 150.0));
}

static void vis_fuzz_build_segs(
        struct test_fuzz *fz, struct pt origin, bool grid_mode, vis_seg_arr *segs)
{
    if (test_fuzz_chance(fz, 1, 5)) {
        locus_cleanup(path_free) struct path path = {0};
        path.closed = test_fuzz_bool(fz);
        path_push(&path, vis_fuzz_pt(fz, origin, grid_mode));
        if (test_fuzz_bool(fz))
            path_quad_to(&path, vis_fuzz_pt(fz, origin, grid_mode),
                    vis_fuzz_pt(fz, origin, grid_mode), 4.0);
        else
            path_push(&path, vis_fuzz_pt(fz, origin, grid_mode));
        vis_seg_add_path(segs, &path);

        locus_cleanup(poly_free) struct poly box = {0};
        struct pt c = vis_fuzz_pt(fz, origin, grid_mode);
        poly_add_rect(&box, c.x, c.y, 30.0, 30.0, poly_ring_outer);
        vis_seg_add_poly(segs, &box);
        return;
    }

    size_t n = test_fuzz_len(fz, 0, 24);
    struct pt prev = vis_fuzz_pt(fz, origin, grid_mode);
    for (size_t i = 0; i < n; ++i) {
        struct pt a = (i > 0 && test_fuzz_chance(fz, 1, 3))
            ? prev
            : vis_fuzz_pt(fz, origin, grid_mode);
        struct pt b = vis_fuzz_pt(fz, origin, grid_mode);
        if (test_fuzz_chance(fz, 1, 10))
            b = pt_sub(pt_scale(origin, 2.0), a);
        else if (test_fuzz_chance(fz, 1, 10) && segs->len > 0)
            a = segs->v[0].a;

        if (test_fuzz_bool(fz)) vis_seg_add(segs, a, b);
        else arr_push(segs, ((struct vis_seg) { a, b }));
        prev = b;
    }
}

static void vis_fuzz_inject_bad(
        struct test_fuzz *fz,
        struct pt *origin,
        struct vis_opts *opts,
        vis_seg_arr *segs,
        const struct vis_seg **out_ptr,
        size_t *out_len)
{
    switch (test_fuzz_range(fz, 0, 8))
    {
    case 0: { origin->x = vis_fuzz_bad_f64(fz); break; }
    case 1:
    {
        opts->max_radius = 0.0;
        opts->bounds = make_bbox(origin->x + 10.0, origin->y - 50.0,
                origin->x + 100.0, origin->y + 50.0);
        break;
    }
    case 2: { opts->spread = 0.5; opts->dir = vis_fuzz_bad_f64(fz); break; }
    case 3: { opts->spread = test_fuzz_bool(fz) ? -0.1 : vis_fuzz_bad_f64(fz); break; }
    case 4: { opts->tol = vis_fuzz_bad_f64(fz); break; }
    case 5: { opts->max_radius = test_fuzz_bool(fz) ? -1.0 : vis_fuzz_bad_f64(fz); break; }
    case 6: { opts->bounds.x0 = vis_fuzz_bad_f64(fz); break; }
    case 7: { *out_ptr = nullptr; *out_len = 1; break; }
    default:
    {
        if (segs->len > 0) segs->v[0].a.x = vis_fuzz_bad_f64(fz);
        else origin->y = vis_fuzz_bad_f64(fz);
        break;
    }
    }
}

static struct vis_opts vis_fuzz_opts(
        struct test_fuzz *fz, struct pt origin, bool large_origin)
{
    bool close_edge = test_fuzz_chance(fz, 1, 5);
    bool use_radius = test_fuzz_bool(fz);
    bool use_bounds = !use_radius || test_fuzz_bool(fz);
    bool use_cone = test_fuzz_bool(fz);

    struct vis_opts opts = {0};
    if (use_radius) opts.max_radius = test_fuzz_f64(fz, 10.0, 200.0);
    if (use_bounds) {
        double x0 = origin.x - test_fuzz_f64(fz, 30.0, 160.0);
        double y0 = origin.y - test_fuzz_f64(fz, 30.0, 160.0);
        double x1 = origin.x + test_fuzz_f64(fz, 30.0, 160.0);
        double y1 = origin.y + test_fuzz_f64(fz, 30.0, 160.0);
        if (close_edge) {
            double d = large_origin
                ? test_fuzz_f64(fz, 0.05, 1.0)
                : test_fuzz_f64(fz, 1e-4, 1.0);
            switch (test_fuzz_range(fz, 0, 3)) {
            case 0: { x0 = origin.x - d; break; }
            case 1: { x1 = origin.x + d; break; }
            case 2: { y0 = origin.y - d; break; }
            default: { y1 = origin.y + d; break; }
            }
        }
        opts.bounds = make_bbox(x0, y0, x1, y1);
    }
    if (use_cone) {
        opts.dir = test_fuzz_f64(fz, -M_PI, 2.0 * M_PI);
        switch (test_fuzz_range(fz, 0, 5)) {
        case 0: { opts.spread = 0.5 * M_PI; break; }
        case 1:
        {
            opts.spread = large_origin
                ? test_fuzz_f64(fz, 1e-3, 1e-2)
                : test_fuzz_f64(fz, 1e-6, 1e-2);
            break;
        }
        case 2: { opts.spread = test_fuzz_f64(fz, 1e-15, 5e-13); break; }
        case 3: { opts.spread = M_PI - test_fuzz_f64(fz, 1e-5, 1e-2); break; }
        default: { opts.spread = test_fuzz_f64(fz, 0.05, M_PI - 0.05); break; }
        }
    }
    opts.tol = test_fuzz_bool(fz) ? 0.5 : 0.25;
    return opts;
}

static void vis_fuzz_one(struct test_fuzz *fz, struct poly *out)
{
    bool bad_in = test_fuzz_chance(fz, 1, 16);
    bool large_origin = test_fuzz_chance(fz, 1, 4);
    bool grid_mode = test_fuzz_bool(fz);

    struct pt origin = pt_nil();
    if (large_origin) {
        double scale = test_fuzz_chance(fz, 1, 2) ? 1e9 : test_fuzz_f64(fz, 1e6, 1e9);
        origin = make_pt(
                test_fuzz_bool(fz) ? scale : -scale,
                test_fuzz_bool(fz) ? scale : -scale);
    }
    else {
        origin = make_pt(
                test_fuzz_f64(fz, -200.0, 200.0),
                test_fuzz_f64(fz, -200.0, 200.0));
    }

    struct vis_opts opts = vis_fuzz_opts(fz, origin, large_origin);
    locus_cleanup(arr_cleanup) vis_seg_arr segs = {0};
    vis_fuzz_build_segs(fz, origin, grid_mode, &segs);

    const struct vis_seg *seg_ptr = segs.v;
    size_t seg_len = segs.len;
    if (bad_in) vis_fuzz_inject_bad(fz, &origin, &opts, &segs, &seg_ptr, &seg_len);

    expect(!vis_poly(origin, seg_ptr, seg_len, opts, nullptr));

    // Pre-populate out so failure or world-collapse must leave out empty.
    poly_clear(out);
    poly_add_rect(out, 0.0, 0.0, 10.0, 10.0, poly_ring_outer);

    bool ok = vis_poly(origin, seg_ptr, seg_len, opts, out);
    if (bad_in) {
        expect(!ok);
        expect_eq(out->rings.len, 0U);
        return;
    }

    expect(ok);
    if (!ok) { expect_eq(out->rings.len, 0U); return; }

    if (out->rings.len == 0) {
        expect(vis_test_world_collapsed(
                origin, seg_ptr, seg_len, opts, vis_test_eff_cone(opts)));
        return;
    }

    vis_check_poly_valid(test_loc_here(), origin, seg_ptr, seg_len, opts, out, true);
}

static void t_vis_bounds_1e160(void)
{
    struct bbox box = make_bbox(-1e160, -1e160, 1e160, 1e160);
    struct vis_opts opts = { .bounds = box };
    locus_cleanup(poly_free) struct poly out = {0};

    // span * span overflows double (4e320), so vis_finalize_poly must compute
    // span and signed area in vis_f128 instead of collapsing the valid square.
    expect(vis_poly(pt_nil(), nullptr, 0, opts, &out));
    expect_eq(out.rings.len, 1U);
    if (out.rings.len != 1U) return;
    expect_eq(out.rings.v[0].role, poly_ring_outer);
    expect_eq(out.verts.len, 4U);
    for (size_t i = 0; i < out.verts.len; ++i) {
        struct pt v = out.verts.v[i];
        expect_f(pt_finite(v), "non-finite vert %zu", i);
        expect_f(fabs(v.x) == 1e160 && fabs(v.y) == 1e160,
                "unexpected corner %zu: (%g, %g)", i, v.x, v.y);
    }
}

static void t_vis_predicate_fallback_and_cut_snap(void)
{
    struct vis_opts opts = { .bounds = make_bbox(-50.0, -50.0, 50.0, 50.0) };

    // 1. Near-collinear segments within double filter uncertainty (1e-16) force
    //    _Float128 fallback in vis_orient_sign / vis_cross_sign / vis_tree_cmp_vals.
    struct vis_seg near_col[] = {
        { make_pt(10.0, -5.0), make_pt(10.0, 5.0) },
        { make_pt(10.0 + 1e-16, -2.0), make_pt(10.0 + 2e-16, 4.0) },
        { make_pt(20.0, 0.0), make_pt(20.0, 1e-15) },
        { make_pt(-10.0, -10.0), make_pt(-10.0, 10.0) },
    };
    vis_check_reg_case(test_loc_here(), pt_nil(), near_col, array_len(near_col), opts);

    // 2. +u_min cut vertex landing inside another segment's snap box triggers
    //    the conditional second noding pass and preserves star-shaped output.
    struct vis_seg cut_snap[] = {
        { make_pt(10.0, -5.0), make_pt(10.0, 5.0) },
        { make_pt(10.0 + 1e-16, 0.0), make_pt(15.0, 4.0) },
        { make_pt(10.0 - 1e-16, -4.0), make_pt(10.0 - 1e-16, 4.0) },
    };
    vis_check_reg_case(test_loc_here(), pt_nil(), cut_snap, array_len(cut_snap), opts);

    // 3. Large-coordinate (1e8) near-coincident vertices exercise vis_grid_search_bucket
    //    and vis_seg_hits_hot_pt double fast-reject + _Float128 fallback.
    struct pt big_o = make_pt(1e8, -1e8);
    struct vis_opts big_opts = {
        .bounds = make_bbox(big_o.x - 40.0, big_o.y - 40.0, big_o.x + 40.0, big_o.y + 40.0),
    };
    struct vis_seg big_segs[] = {
        { make_pt(big_o.x + 8.0, big_o.y - 5.0), make_pt(big_o.x + 8.0, big_o.y + 5.0) },
        { make_pt(big_o.x + 8.0 + 1e-7, big_o.y - 3.0), make_pt(big_o.x + 16.0, big_o.y + 3.0) },
        { make_pt(big_o.x - 8.0, big_o.y - 6.0), make_pt(big_o.x - 8.0, big_o.y + 6.0) },
    };
    vis_check_reg_case(test_loc_here(), big_o, big_segs, array_len(big_segs), big_opts);

    // 4. Post-+u_min chord-tilt crossing far from p_cut: splitting segs[0] at y=0
    //    shifts p_cut by ~0.5 ULP so (p_cut, s.b) crosses segs[1] near y=-40;
    //    vis_cuts_overlap_segs() must detect the split sub-segment crossing and
    //    run post-u_min noding so visibility never leaks past x ~ 10.0.
    {
        struct vis_opts tilt_opts = {
            .bounds = make_bbox(-200.0, -200.0, 200.0, 200.0),
        };
        struct vis_seg tilt_segs[] = {
            { make_pt(10.0, -100.0), make_pt(10.0 + 3.0 * 0x1p-49, 100.0) },
            { make_pt(10.0 + 1.0 * 0x1p-49, -40.0), make_pt(50.0, -35.0) },
        };
        vis_check_reg_case(
                test_loc_here(), pt_nil(), tilt_segs, array_len(tilt_segs), tilt_opts);

        locus_cleanup(poly_free) struct poly tilt_out = {0};
        expect(vis_poly(pt_nil(), tilt_segs, array_len(tilt_segs), tilt_opts, &tilt_out));
        expect_eq(tilt_out.rings.len, 1U);
        for (size_t i = 0; i < tilt_out.verts.len; ++i) {
            struct pt v = tilt_out.verts.v[i];
            if (v.y >= -45.0 && v.y <= -30.0)
                expect_f(v.x <= 10.001, "leaked past x~10 at (%g, %g)", v.x, v.y);
        }
        expect(!poly_contains(&tilt_out, make_pt(25.0, -38.0)));
    }

    // 5. Subnormal numerator magnitudes (m_na, m_nb < 0x1p-960) paired with a
    //    large event ray u ~ 0x1p900 must bypass the double filter in
    //    vis_tree_cmp_vals() and order via exact 113-bit arithmetic.
    {
        double s = 0x1p-535;
        struct pt front_end = make_pt((0.5 + 0x1p-8) * s, (1.25 - 0x1p-8) * s);
        struct pt back_start = make_pt((0.875 + 0x1p-9) * s, (0.875 + 0x1p-9) * s);
        struct vis_opts sub_opts = {
            .bounds = make_bbox(-0x1p900, -0x1p900, 0x1p900, 0x1p900),
        };
        struct vis_seg sub_segs[] = {
            { make_pt((1.5 + 0x1p-8) * s, (0.25 + 0x1p-8) * s), front_end },
            { back_start, make_pt(0.25 * s, 2.0 * s) },
        };
        locus_cleanup(poly_free) struct poly sub_out = {0};
        expect(vis_poly(pt_nil(), sub_segs, array_len(sub_segs), sub_opts, &sub_out));
        expect_eq(sub_out.rings.len, 1U);

        bool saw_front_end = false;
        bool saw_back_start = false;
        for (size_t i = 0; i < sub_out.verts.len; ++i) {
            if (pt_eq(sub_out.verts.v[i], front_end)) saw_front_end = true;
            if (pt_eq(sub_out.verts.v[i], back_start)) saw_back_start = true;
        }
        expect(saw_front_end);
        expect(!saw_back_start);
    }
}

static void t_vis_fuzz(void)
{
    locus_cleanup(poly_free) struct poly out = {0};
    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(256);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        vis_fuzz_one(&fz, &out);
        char err[128] = {0};
        expect_eq(test_stderr_read(err, sizeof(err)), 0U);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case vis_tests[] = {
    test_case(vis_empty_and_enclosure),
    test_case(vis_walls_corners_and_crossings),
    test_case(vis_degeneracies_and_origin_on_wall),
    test_case(vis_spotlight_cones),
    test_case(vis_path_and_poly_helpers),
    test_case(vis_regressions),
    test_case(vis_regressions_afl),
    test_case(vis_errors_and_split_budget),
    test_case(vis_bounds_1e160),
    test_case(vis_predicate_fallback_and_cut_snap),
    test_fuzz_case(vis_fuzz),
};
