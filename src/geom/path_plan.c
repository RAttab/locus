/* path_plan.c
   Rémi Attab (remi.attab@gmail.com), 20 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Phase 2 ribbon geometry predicates, symmetric inner-rail budget allocation,
// and scale-invariant self-overlap limit diagnostics.
//
// See algos/ribbon_uv.html.


// -----------------------------------------------------------------------------
// quad & half-plane predicates
// -----------------------------------------------------------------------------

// Verifies that pt stays on the intended half-plane of seg (right_side: +cross)
// after P + delta, guarding against mixed-scale ULP rounding (|P.y| >> |P.x| >= |delta|)
// flipping pt across the centerline.
static bool path_pt_on_side(
        const struct path_seg *seg, struct pt pt, struct pt p, bool right_side)
{
    struct pt actual = pt_sub(pt, p);
    double c_dir = pt_cross(seg->dir, actual);
    double o_seg = pt_orient(seg->start.p, seg->end.p, pt);
    return right_side ? (c_dir >= 0.0 && o_seg >= 0.0) : (c_dir <= 0.0 && o_seg <= 0.0);
}

static bool path_tri_nonneg(
        bool left_outer, struct pt a, struct pt b, struct pt c)
{
    double o = pt_orient(a, b, c);
    return left_outer ? (o >= 0.0) : (o <= 0.0);
}

static bool path_seg_inner_quad_ok(
        const struct path_seg *seg, bool is_prev, bool left_outer, struct pt cand)
{
    if (is_prev) {
        return left_outer
            ? path_quad_valid(seg->start.l.p, seg->end.l.p, cand, seg->start.r.p)
            : path_quad_valid(seg->start.l.p, cand, seg->end.r.p, seg->start.r.p);
    }
    return left_outer
        ? path_quad_valid(seg->start.l.p, seg->end.l.p, seg->end.r.p, cand)
        : path_quad_valid(cand, seg->end.l.p, seg->end.r.p, seg->start.r.p);
}


// -----------------------------------------------------------------------------
// inner-rail budget planning
// -----------------------------------------------------------------------------

struct path_inner_side
{
    double req;  // Raw inner-miter pull-back needed to prevent quad inversion
    double warn; // Seam-compensated pull-back for smooth-curve tight-bend warnings
};

static void path_plan_rail_budget(
        const struct path_extrude_ctx *ctx, uint32_t src_seg,
        struct path_inner_side start, struct path_inner_side end,
        double lim, double warn_lim,
        double *bud_s, double *bud_e)
{
    double max_r = fmax(start.req, end.req);
    if (!(max_r > 0.0)) return;
    double sum = start.req + end.req;
    if (!isfinite(sum) || sum > lim) {
        double denom = (start.req / max_r) + (end.req / max_r);
        *bud_s = (start.req / max_r) * (lim / denom);
        *bud_e = (end.req / max_r) * (lim / denom);
        path_diag_mark(ctx, src_seg, path_limit_over, path_limit_flag_tight_inner);
    }
    else if (start.warn + end.warn > warn_lim) {
        path_diag_mark(ctx, src_seg, path_limit_warn, path_limit_flag_tight_inner);
    }
}

// Pre-allocates symmetric inner-rail budgets per segment so consecutive tight
// corners or short closed loops share available rail length proportionally
// instead of letting earlier joins greedily starve downstream corners.
static void path_extrude_plan_inner(
        const struct path_extrude_ctx *ctx, struct path_seg *segs, size_t n, bool closed)
{
    if (!(ctx->off.l > 0.0 && ctx->off.r < 0.0) || n < 2) return;

    struct path_inner_req { struct { struct path_inner_side l, r; } start, end; };
    locus_cleanup(arr_cleanup) arr(struct path_inner_req) req = {0};
    arr_resize(&req, n);

    // Shallow bends (dot > 0.85, < ~32 deg) on tessellated smooth curves span
    // 0.5 * (prev->len + next->len); normalize the warn pull-back against the
    // midpoint span when the neighbor is longer so 2:1 adaptive subdivision
    // depth transitions do not inflate tight-bend warnings by 1.25x.
    constexpr double path_smooth_join_dot = 0.85;

    size_t joins = closed ? n : (n - 1);
    for (size_t k = 0; k < joins; ++k) {
        size_t i_prev = k;
        size_t i_next = (k + 1) % n;
        const struct path_seg *prev = &segs[i_prev];
        const struct path_seg *next = &segs[i_next];
        if (next->start.w <= 0.0) continue;

        double cross_t = pt_cross(prev->dir, next->dir);
        double dot_t = pt_dot(prev->dir, next->dir);
        if ((fabs(cross_t) <= path_collinear_eps && dot_t > 0.0) ||
            dot_t <= -1.0 + path_collinear_eps)
            continue;

        struct pt m = pt_norm(pt_add(prev->norm, next->norm));
        double denom = pt_dot(m, prev->norm);
        if (denom <= path_denom_eps) continue;

        bool left_outer = (cross_t > 0.0);
        double off_in = (left_outer ? ctx->off.r : ctx->off.l) * next->start.w;
        struct pt delta = pt_scale(m, off_in / denom);
        if (!pt_finite(delta)) continue;

        double avg_len = 0.5 * prev->len + 0.5 * next->len;
        double d_back = -pt_dot(delta, prev->dir);
        double d_fwd = pt_dot(delta, next->dir);
        if (f64_is_pos(d_back)) {
            double w_back = (dot_t > path_smooth_join_dot && avg_len > prev->len)
                ? (d_back * (prev->len / avg_len)) : d_back;
            struct path_inner_side s = { .req = d_back, .warn = w_back };
            if (left_outer) req.v[i_prev].end.r = s;
            else            req.v[i_prev].end.l = s;
        }
        if (f64_is_pos(d_fwd)) {
            double w_fwd = (dot_t > path_smooth_join_dot && avg_len > next->len)
                ? (d_fwd * (next->len / avg_len)) : d_fwd;
            struct path_inner_side s = { .req = d_fwd, .warn = w_fwd };
            if (left_outer) req.v[i_next].start.r = s;
            else            req.v[i_next].start.l = s;
        }
    }

    for (size_t i = 0; i < n; ++i) {
        double lim = 0.99 * segs[i].len;
        double warn_lim = 0.70 * segs[i].len;
        path_plan_rail_budget(
                ctx, segs[i].src_seg, req.v[i].start.l, req.v[i].end.l, lim, warn_lim,
                &segs[i].start.l.budget, &segs[i].end.l.budget);
        path_plan_rail_budget(
                ctx, segs[i].src_seg, req.v[i].start.r, req.v[i].end.r, lim, warn_lim,
                &segs[i].start.r.budget, &segs[i].end.r.budget);
    }
}


// -----------------------------------------------------------------------------
// self-overlap diagnostics
// -----------------------------------------------------------------------------

static struct pt path_norm_rel(struct pt p, struct pt orig, double w)
{
    struct pt d = pt_sub(p, orig);
    if (!pt_finite(d))
        return (struct pt) { (p.x / w) - (orig.x / w), (p.y / w) - (orig.y / w) };
    return (struct pt) { d.x / w, d.y / w };
}

static double path_seg_dist2(struct pt a0, struct pt a1, struct pt b0, struct pt b1)
{
    if (geom_segs_intersect(a0, a1, b0, b1)) return 0.0;
    double d0 = geom_pt_seg_dist2(a0, b0, b1);
    double d1 = geom_pt_seg_dist2(a1, b0, b1);
    double d2 = geom_pt_seg_dist2(b0, a0, a1);
    double d3 = geom_pt_seg_dist2(b1, a0, a1);
    return fmin(fmin(d0, d1), fmin(d2, d3));
}

// Flags non-adjacent ribbon segments separated by more than width along arc
// length whose ribbon centerlines come closer than width (self-overlap) or
// approach contact (near-limit warning).
static void path_extrude_check_overlap(
        const struct path_extrude_ctx *ctx,
        const struct path_seg *segs, size_t n, bool closed)
{
    if (!ctx->diag || n < 3 || n > 512) return;
    double w = ctx->width;
    if (!f64_is_pos(w)) return;

    double mid_off = 0.5 * (ctx->off.l + ctx->off.r);
    constexpr double over_r2 = 0.92 * 0.92;
    constexpr double warn_r2 = 1.10 * 1.10;
    double warn_r = 1.10 * w;
    double arc_over_sep = 1.5 * w;
    double arc_warn_sep = 1.8 * w;

    locus_cleanup(arr_cleanup) geom_f64_arr s_mid = {0};
    locus_cleanup(arr_cleanup) pt_arr c0 = {0};
    locus_cleanup(arr_cleanup) pt_arr c1 = {0};
    arr_reserve(&s_mid, n);
    arr_reserve(&c0, n);
    arr_reserve(&c1, n);

    double total_len = 0.0;
    for (size_t i = 0; i < n; ++i) {
        arr_push(&s_mid, total_len + 0.5 * segs[i].len);
        total_len += segs[i].len;
        arr_push(&c0, mid_off != 0.0
                ? pt_madd(segs[i].start.p, segs[i].norm, mid_off) : segs[i].start.p);
        arr_push(&c1, mid_off != 0.0
                ? pt_madd(segs[i].end.p, segs[i].norm, mid_off) : segs[i].end.p);
    }

    for (size_t i = 0; i < n; ++i) {
        if (!pt_finite(c0.v[i]) || !pt_finite(c1.v[i])) continue;
        struct bbox bi = bbox_pad(
                make_bbox(fmin(c0.v[i].x, c1.v[i].x), fmin(c0.v[i].y, c1.v[i].y),
                          fmax(c0.v[i].x, c1.v[i].x), fmax(c0.v[i].y, c1.v[i].y)),
                warn_r);
        for (size_t j = i + 2; j < n; ++j) {
            if (closed && i == 0 && j + 1 == n) continue;
            if (!pt_finite(c0.v[j]) || !pt_finite(c1.v[j])) continue;
            double gap = (s_mid.v[j] - 0.5 * segs[j].len) - (s_mid.v[i] + 0.5 * segs[i].len);
            if (closed) {
                double wrap = total_len - (s_mid.v[j] + 0.5 * segs[j].len) +
                    (s_mid.v[i] - 0.5 * segs[i].len);
                gap = fmin(gap, wrap);
            }
            bool opposing = (pt_dot(segs[i].dir, segs[j].dir) < 0.0 &&
                             segs[i].len > 0.5 * w && segs[j].len > 0.5 * w);
            if (gap <= arc_over_sep && !opposing) continue;

            struct bbox bj = make_bbox(
                    fmin(c0.v[j].x, c1.v[j].x), fmin(c0.v[j].y, c1.v[j].y),
                    fmax(c0.v[j].x, c1.v[j].x), fmax(c0.v[j].y, c1.v[j].y));
            if (bbox_valid(bi) && bbox_valid(bj) && !bbox_intersects(bi, bj)) continue;

            struct pt orig = c0.v[i];
            struct pt a0 = { 0.0, 0.0 };
            struct pt a1 = path_norm_rel(c1.v[i], orig, w);
            struct pt b0 = path_norm_rel(c0.v[j], orig, w);
            struct pt b1 = path_norm_rel(c1.v[j], orig, w);
            if (!pt_finite(a1) || !pt_finite(b0) || !pt_finite(b1)) continue;

            double d2 = path_seg_dist2(a0, a1, b0, b1);
            if (d2 < over_r2) {
                path_diag_mark(ctx, segs[i].src_seg, path_limit_over, path_limit_flag_overlap);
                path_diag_mark(ctx, segs[j].src_seg, path_limit_over, path_limit_flag_overlap);
            }
            else if (d2 < warn_r2 && gap > arc_warn_sep) {
                path_diag_mark(ctx, segs[i].src_seg, path_limit_warn, path_limit_flag_overlap);
                path_diag_mark(ctx, segs[j].src_seg, path_limit_warn, path_limit_flag_overlap);
            }
        }
    }
}
