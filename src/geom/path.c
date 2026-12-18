/* path.c
   Rémi Attab (remi.attab@gmail.com), 04 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Polyline storage and triangle-ribbon stroke extrusion in Locus's top-down Y+
// frame (+X right, +Y down). Left unit normal n_left = (dy, -dx)/len points
// 90 deg CCW (outward on CW rings).
//
// References:
// - W3C SVG 1.1 / SVG 2 Specification (Painting: Filling, Stroking and Marker
//   Symbols — miter/bevel/round joins, miter limit, butt/square/round caps).
// - Adobe Systems Inc. (1999), "PostScript Language Reference Manual" (3rd ed.)
//   (stroke path geometry & miter limit).
//
// See algos/paths.html (1. Extruding a Polyline into a Triangle Ribbon (v_edge ∈ [−1, +1])).


// -----------------------------------------------------------------------------
// path
// -----------------------------------------------------------------------------

void path_free(struct path *path)
{
    if (!path) return;
    arr_free(&path->pts);
    path->closed = false;
}

void path_clear(struct path *path)
{
    if (!path) return;
    arr_clear(&path->pts);
    path->closed = false;
}

struct path path_clone(const struct path *src)
{
    if (!src) return (struct path) {0};
    struct path dst = { .closed = src->closed };
    arr_copy(&dst.pts, &src->pts);
    return dst;
}

void path_push(struct path *path, struct pt pt)
{
    if (!path || !pt_finite(pt)) return;
    arr_push(&path->pts, pt);
}

void path_add_pts(struct path *path, const struct pt *pts, size_t len)
{
    if (!path || !pts || !len) return;
    arr_reserve(&path->pts, path->pts.len + len);
    for (size_t i = 0; i < len; ++i)
        if (pt_finite(pts[i])) arr_push(&path->pts, pts[i]);
}

void path_bulge_to(struct path *path, struct pt end, double bulge, double tol)
{
    if (!path || !pt_finite(end) || !isfinite(bulge) || !isfinite(tol)) return;
    if (!path->pts.len) { arr_push(&path->pts, end); return; }
    curve_bulge_to(&path->pts, *arr_last(&path->pts), end, bulge, tol);
}

void path_quad_to(struct path *path, struct pt p1, struct pt p2, double tol)
{
    if (!path || !pt_finite(p1) || !pt_finite(p2) || !isfinite(tol)) return;
    if (!path->pts.len) { arr_push(&path->pts, p2); return; }
    curve_quad_to(&path->pts, *arr_last(&path->pts), p1, p2, tol);
}

void path_cubic_to(
        struct path *path, struct pt c1, struct pt c2, struct pt p3, double tol)
{
    if (!path || !pt_finite(c1) || !pt_finite(c2) || !pt_finite(p3) || !isfinite(tol))
        return;
    if (!path->pts.len) { arr_push(&path->pts, p3); return; }
    curve_cubic_to(&path->pts, *arr_last(&path->pts), c1, c2, p3, tol);
}

void path_catmull_rom(
        struct path *path, const struct pt *pts, size_t len, bool closed, double tol)
{
    if (!path || !pts || !len || !isfinite(tol)) return;
    bool was_empty = (path->pts.len == 0);
    size_t before = path->pts.len;
    curve_catmull_rom(&path->pts, pts, len, closed, tol);
    if (was_empty && path->pts.len > before) path->closed = closed;
}

double path_length(const struct path *path)
{
    if (!path || path->pts.len < 2) return 0.0;
    for (size_t i = 0; i < path->pts.len; ++i)
        if (!pt_finite(path->pts.v[i])) return 0.0;

    double total = 0.0;
    for (size_t i = 1; i < path->pts.len; ++i)
        total += pt_dist(path->pts.v[i - 1], path->pts.v[i]);
    if (path->closed)
        total += pt_dist(path->pts.v[path->pts.len - 1], path->pts.v[0]);
    return isfinite(total) ? total : 0.0;
}

struct bbox path_bounds(const struct path *path)
{
    if (!path) return bbox_nil();
    return bbox_from_pts(path->pts.v, path->pts.len);
}


// -----------------------------------------------------------------------------
// extrude
// -----------------------------------------------------------------------------

constexpr size_t path_max_verts = 1u << 20;
constexpr size_t path_arc_max_steps = 64;
constexpr size_t path_cap_min_steps = 4;
constexpr double path_collinear_eps = 1e-9;
constexpr double path_denom_eps = 1e-6;

struct path_seg
{
    struct pt p0, p1;
    struct pt dir, norm;
    struct pt start_l, start_r;
    struct pt end_l, end_r;
    double len;
    double start_used_l, start_used_r;
    double end_used_l, end_used_r;
    double start_w, end_w;
    struct rgba start_col, end_col;
    float u_start, u_end;
};

typedef arr(struct path_seg) path_seg_arr;

struct path_taper_attr
{
    double w;
    struct rgba col;
};

typedef arr(struct path_taper_attr) path_attr_arr;

struct path_extrude_ctx
{
    struct mesh *out;
    double width;
    double miter_limit;
    double tol;
    double tile_len;
    double off_l, off_r;
    float center_v, center_edge;
    enum path_join join;
    enum path_cap cap;
    enum path_end_style start_style, end_style;
    bool flip_v;
    bool overflow;
};

static bool path_has_budget(struct path_extrude_ctx *ctx, size_t extra_verts)
{
    if (ctx->overflow || extra_verts > path_max_verts ||
        ctx->out->verts.len > path_max_verts - extra_verts) {
        ctx->overflow = true;
        return false;
    }
    return true;
}

static uint32_t path_emit_vert_col(
        struct path_extrude_ctx *ctx,
        struct pt p, float u, float v, float edge, struct rgba col)
{
    if (!pt_finite(p) || !isfinite(u) || !isfinite(v) || !isfinite(edge)) {
        ctx->overflow = true;
        return 0;
    }
    if (ctx->flip_v) v = 1.0f - v;
    uint32_t idx = (uint32_t) ctx->out->verts.len;
    arr_push(&ctx->out->verts, (struct mesh_vert) {
        .x = p.x, .y = p.y, .u = u, .v = v, .edge = edge, .color = col,
    });
    return idx;
}

static uint32_t path_emit_vert(
        struct path_extrude_ctx *ctx, struct pt p, float u, float v, float edge)
{
    return path_emit_vert_col(ctx, p, u, v, edge, rgba_nil());
}

static void path_emit_tri(
        struct path_extrude_ctx *ctx, uint32_t a, uint32_t b, uint32_t c)
{
    if (ctx->overflow) return;
    arr_push(&ctx->out->elems, a);
    arr_push(&ctx->out->elems, b);
    arr_push(&ctx->out->elems, c);
}

static void path_rail_attrs(bool is_left, float *out_v, float *out_edge)
{
    *out_v = is_left ? 0.0f : 1.0f;
    *out_edge = is_left ? -1.0f : +1.0f;
}

static void path_emit_tri_oriented(
        struct path_extrude_ctx *ctx, bool forward,
        uint32_t a, uint32_t b, uint32_t c)
{
    if (forward) path_emit_tri(ctx, a, b, c);
    else path_emit_tri(ctx, a, c, b);
}

// Emits a circular arc fan around center, optionally connecting pre-emitted
// start_idx / end_idx vertices (pass UINT32_MAX to emit endpoint rim verts).
static void path_emit_arc_fan(
        struct path_extrude_ctx *ctx, struct pt center, double r,
        double a0, double delta, size_t steps, bool forward,
        float u, float v, float edge, struct rgba col,
        uint32_t center_idx, uint32_t start_idx, uint32_t end_idx)
{
    uint32_t prev_rim = start_idx;
    size_t s_begin = (start_idx == UINT32_MAX) ? 0 : 1;
    size_t s_limit = (end_idx == UINT32_MAX) ? (steps + 1) : steps;
    for (size_t s = s_begin; s < s_limit; ++s) {
        double a = a0 + delta * ((double) s / (double) steps);
        uint32_t r_idx = path_emit_vert_col(
                ctx, pt_polar(center, r, a), u, v, edge, col);
        if (prev_rim != UINT32_MAX)
            path_emit_tri_oriented(ctx, forward, center_idx, prev_rim, r_idx);
        prev_rim = r_idx;
    }
    if (end_idx != UINT32_MAX && prev_rim != UINT32_MAX)
        path_emit_tri_oriented(ctx, forward, center_idx, prev_rim, end_idx);
}

static struct path_extrude_opts path_norm_opts(struct path_extrude_opts opts)
{
    if (!isfinite(opts.miter_limit) || opts.miter_limit <= 0.0)
        opts.miter_limit = 4.0;
    if (!isfinite(opts.tol) || opts.tol <= 0.0)
        opts.tol = locus_min(geom_default_tol, opts.width * 0.05);
    // Re-check because subnormal width * 0.05 can underflow to 0.0, which would
    // otherwise cause geom_arc_steps() to clamp to min_steps.
    if (!isfinite(opts.tol) || opts.tol <= 0.0)
        opts.tol = geom_default_tol;
    if (!isfinite(opts.tile_len) || opts.tile_len <= 0.0)
        opts.tile_len = opts.width;
    return opts;
}

// Maps stroke alignment into signed offsets along +n_left (left, v=0, edge=-1)
// and -n_left (right, v=1, edge=+1), plus centerline pivot (center_v, center_edge).
static void path_init_ctx(
        struct path_extrude_ctx *ctx, struct mesh *out,
        bool closed, struct path_extrude_opts opts)
{
    *ctx = (struct path_extrude_ctx) {
        .out = out,
        .width = opts.width,
        .miter_limit = opts.miter_limit,
        .tol = opts.tol,
        .tile_len = opts.tile_len,
        .join = opts.join,
        .cap = opts.cap,
        .start_style = closed ? path_end_none : opts.start.style,
        .end_style = closed ? path_end_none : opts.end.style,
        .flip_v = opts.flip_v,
    };

    switch (opts.align)
    {
    case path_align_left: {
        ctx->off_l = opts.width;
        ctx->off_r = 0.0;
        ctx->center_v = 1.0f;
        ctx->center_edge = +1.0f;
        break;
    }
    case path_align_right: {
        ctx->off_l = 0.0;
        ctx->off_r = -opts.width;
        ctx->center_v = 0.0f;
        ctx->center_edge = -1.0f;
        break;
    }
    case path_align_center:
    default: {
        ctx->off_l = 0.5 * opts.width;
        ctx->off_r = -0.5 * opts.width;
        ctx->center_v = 0.5f;
        ctx->center_edge = 0.0f;
        break;
    }
    }
}

static void path_extrude_single(struct path_extrude_ctx *ctx, struct pt p0)
{
    if (ctx->start_style != path_end_none || ctx->end_style != path_end_none)
        return;

    double r = 0.5 * ctx->width;
    if (ctx->cap == path_cap_square) {
        if (!path_has_budget(ctx, 4)) return;
        float u1 = (float) (ctx->width / ctx->tile_len);
        uint32_t v0 = path_emit_vert(ctx, make_pt(p0.x - r, p0.y - r), 0.0f, 0.0f, -1.0f);
        uint32_t v1 = path_emit_vert(ctx, make_pt(p0.x + r, p0.y - r), u1, 0.0f, -1.0f);
        uint32_t v2 = path_emit_vert(ctx, make_pt(p0.x + r, p0.y + r), u1, 1.0f, +1.0f);
        uint32_t v3 = path_emit_vert(ctx, make_pt(p0.x - r, p0.y + r), 0.0f, 1.0f, +1.0f);
        path_emit_tri(ctx, v0, v1, v2);
        path_emit_tri(ctx, v0, v2, v3);
        return;
    }

    if (ctx->cap == path_cap_round) {
        size_t steps = geom_arc_steps(
                r, 2.0 * M_PI, ctx->tol, curve_ellipse_min, path_arc_max_steps);
        if (!path_has_budget(ctx, steps + 1)) return;

        uint32_t c_idx = path_emit_vert(ctx, p0, 0.5f, 0.5f, 0.0f);
        uint32_t rim_base = (uint32_t) ctx->out->verts.len;
        double step_a = (2.0 * M_PI) / (double) steps;
        for (size_t i = 0; i < steps; ++i) {
            double a = (double) i * step_a;
            struct pt dir_r = make_pt(cos(a), sin(a));
            struct pt rp = pt_madd(p0, dir_r, r);
            path_emit_vert(
                    ctx, rp, (float) (0.5 + 0.5 * dir_r.x), (float) (0.5 + 0.5 * dir_r.y), +1.0f);
        }
        for (size_t i = 0; i < steps; ++i) {
            uint32_t a = rim_base + (uint32_t) i;
            uint32_t b = rim_base + (uint32_t) ((i + 1) % steps);
            path_emit_tri(ctx, c_idx, a, b);
        }
    }
}

// Round cap centered at the stroke midpoint (handles asymmetric path_align).
// See algos/paths.html (3. End Caps, Closed Loops & Arc-Length Repeating UVs).
static void path_extrude_round_cap(
        struct path_extrude_ctx *ctx,
        struct pt p, struct pt dir, struct pt norm, float u_base,
        double w_scale, struct rgba col, bool is_end)
{
    double r = 0.5 * ctx->width * w_scale;
    if (r <= 0.0) return;

    struct pt center = pt_madd(p, norm, 0.5 * (ctx->off_l + ctx->off_r) * w_scale);
    size_t steps = geom_arc_steps(
            r, M_PI, ctx->tol, path_cap_min_steps, path_arc_max_steps);
    if (!path_has_budget(ctx, steps + 2)) return;

    uint32_t c_idx = path_emit_vert_col(ctx, center, u_base, 0.5f, 0.0f, col);
    double a0 = atan2(norm.y, norm.x);
    double delta = is_end ? M_PI : -M_PI;

    uint32_t prev_rim = 0;
    for (size_t i = 0; i <= steps; ++i) {
        double a = a0 + delta * ((double) i / (double) steps);
        // Evaluate local cap offset dir_r directly from angle instead of subtracting
        // center back from rp, avoiding catastrophic cancellation when |center| >> r.
        // 0.5 - 0.5 * dot(dir_r, norm) maps +norm (left edge, dot=+1) to v=0 and
        // -norm (right edge, dot=-1) to v=1.
        struct pt dir_r = make_pt(cos(a), sin(a));
        struct pt rp = pt_madd(center, dir_r, r);
        float u = u_base + (float) ((r * pt_dot(dir_r, dir)) / ctx->tile_len);
        float v = (float) (0.5 - 0.5 * locus_bound(pt_dot(dir_r, norm), -1.0, 1.0));
        uint32_t r_idx = path_emit_vert_col(ctx, rp, u, v, +1.0f, col);
        if (i > 0) path_emit_tri_oriented(ctx, is_end, c_idx, prev_rim, r_idx);
        prev_rim = r_idx;
    }
}

// 180-deg hairpin reversal round fan: symmetric end cap when centered, or a
// semicircular fan around P on the active side when one-sided.
static void path_extrude_reversal_round(
        struct path_extrude_ctx *ctx,
        struct pt p, struct pt dir1, struct pt norm1, float u_join,
        double w_scale, struct rgba col)
{
    if (ctx->off_l > 0.0 && ctx->off_r < 0.0) {
        path_extrude_round_cap(ctx, p, dir1, norm1, u_join, w_scale, col, true);
        return;
    }

    double r = fabs(ctx->off_l > 0.0 ? ctx->off_l : ctx->off_r) * w_scale;
    if (r <= 0.0) return;

    size_t steps = geom_arc_steps(
            r, M_PI, ctx->tol, path_cap_min_steps, path_arc_max_steps);
    if (!path_has_budget(ctx, steps + 2)) return;

    bool is_left = (ctx->off_l > 0.0);
    float rim_v, rim_edge;
    path_rail_attrs(is_left, &rim_v, &rim_edge);
    struct pt start_dir = is_left ? norm1 : pt_scale(norm1, -1.0);
    double a0 = atan2(start_dir.y, start_dir.x);
    double delta = is_left ? M_PI : -M_PI;

    uint32_t c_idx = path_emit_vert_col(
            ctx, p, u_join, ctx->center_v, ctx->center_edge, col);
    path_emit_arc_fan(
            ctx, p, r, a0, delta, steps, is_left,
            u_join, rim_v, rim_edge, col, c_idx, UINT32_MAX, UINT32_MAX);
}

// Outer circular arc fan for round joins. When the inner miter wasn't clamped
// to P, bridge m_in across P to both outer rail endpoints before fanning out.
// See algos/paths.html (2. Corner Joins (Miter, Bevel & Round) + Miter Limit).
static void path_extrude_round_join(
        struct path_extrude_ctx *ctx,
        struct pt p, struct pt n1, struct pt n2,
        struct pt m_in, bool inner_clamped,
        struct pt out1, struct pt out2,
        double off_out, double off_in, bool left_outer,
        float u_join, struct rgba col)
{
    double r_arc = fabs(off_out);
    if (r_arc <= 0.0) return;

    struct pt dir1 = left_outer ? n1 : pt_scale(n1, -1.0);
    struct pt dir2 = left_outer ? n2 : pt_scale(n2, -1.0);
    double a0 = atan2(dir1.y, dir1.x);
    double delta = atan2(dir2.y, dir2.x) - a0;
    if (left_outer && delta < 0.0) delta += 2.0 * M_PI;
    else if (!left_outer && delta > 0.0) delta -= 2.0 * M_PI;

    size_t min_steps = (fabs(delta) > 0.5 * M_PI) ? 2U : 1U;
    size_t steps = geom_arc_steps(
            r_arc, fabs(delta), ctx->tol, min_steps, path_arc_max_steps);
    if (!path_has_budget(ctx, steps + 4)) return;

    float out_v, out_edge, in_v, in_edge;
    path_rail_attrs(left_outer, &out_v, &out_edge);
    path_rail_attrs(!left_outer, &in_v, &in_edge);

    uint32_t p_idx = path_emit_vert_col(
            ctx, p, u_join, ctx->center_v, ctx->center_edge, col);
    uint32_t o1_idx = path_emit_vert_col(ctx, out1, u_join, out_v, out_edge, col);
    uint32_t o2_idx = path_emit_vert_col(ctx, out2, u_join, out_v, out_edge, col);

    if (!inner_clamped && off_in != 0.0) {
        uint32_t mi_idx = path_emit_vert_col(ctx, m_in, u_join, in_v, in_edge, col);
        path_emit_tri_oriented(ctx, left_outer, mi_idx, o1_idx, p_idx);
        path_emit_tri_oriented(ctx, left_outer, mi_idx, p_idx, o2_idx);
    }

    path_emit_arc_fan(
            ctx, p, r_arc, a0, delta, steps, left_outer,
            u_join, out_v, out_edge, col, p_idx, o1_idx, o2_idx);
}

// Verifies that pt stays on the intended half-plane of seg (right_side: +cross)
// after P + delta, guarding against mixed-scale ULP rounding (|P.y| >> |P.x| >= |delta|)
// flipping pt across the centerline.
static bool path_pt_on_side(
        const struct path_seg *seg, struct pt pt, struct pt p, bool right_side)
{
    struct pt actual = pt_sub(pt, p);
    double c_dir = pt_cross(seg->dir, actual);
    double o_seg = pt_orient(seg->p0, seg->p1, pt);
    return right_side ? (c_dir >= 0.0 && o_seg >= 0.0) : (c_dir <= 0.0 && o_seg <= 0.0);
}

static bool path_tri_nonneg(
        bool left_outer, struct pt a, struct pt b, struct pt c)
{
    double o = pt_orient(a, b, c);
    return left_outer ? (o >= 0.0) : (o <= 0.0);
}

static void path_join_reset_inner(
        struct path_seg *prev, struct path_seg *next,
        struct pt p, bool left_outer, struct pt *out_m_in)
{
    if (left_outer) {
        prev->end_r = p;
        next->start_r = p;
        prev->end_used_r = 0.0;
        next->start_used_r = 0.0;
    }
    else {
        prev->end_l = p;
        next->start_l = p;
        prev->end_used_l = 0.0;
        next->start_used_l = 0.0;
    }
    *out_m_in = p;
}

static bool path_join_valid_outer_miter(
        const struct path_seg *prev, const struct path_seg *next,
        struct pt p, struct pt m_out, bool left_outer)
{
    if (!pt_finite(m_out)) return false;
    struct pt actual = pt_sub(m_out, p);
    if (pt_dot(actual, prev->dir) < 0.0 || pt_dot(actual, next->dir) > 0.0)
        return false;
    // Prevent outer-rail reversal/bowtie spikes when adjacent chords are shorter
    // than the miter projection.
    struct pt prev_start_out = left_outer ? prev->start_l : prev->start_r;
    struct pt next_end_out = left_outer ? next->end_l : next->end_r;
    if (pt_dot(pt_sub(m_out, prev_start_out), prev->dir) < 0.0 ||
        pt_dot(pt_sub(next_end_out, m_out), next->dir) < 0.0)
        return false;
    return path_pt_on_side(prev, m_out, p, !left_outer) &&
           path_pt_on_side(next, m_out, p, !left_outer);
}

// Computes the inner miter corner and clamps it to P if its projection back
// along prev (d_back) or forward along next (d_fwd) would exceed the remaining
// unconsumed rail length, preventing inner-rail foldover/bowties on tight U-bends.
static bool path_join_clamp_inner(
        struct path_seg *prev, struct path_seg *next,
        struct pt p, struct pt m, double denom,
        double off_in, bool left_outer, struct pt *out_m_in)
{
    path_join_reset_inner(prev, next, p, left_outer, out_m_in);

    if (denom <= path_denom_eps || off_in == 0.0) return true;

    // Compute projection deltas before adding P so |P| >> |delta| cannot cancel,
    // then verify the rounded cand stays inside [0, avail] and on the inner side.
    struct pt delta = pt_scale(m, off_in / denom);
    struct pt cand = pt_add(p, delta);
    if (!pt_finite(cand) || pt_eq(cand, p)) return true;

    double d_back = -pt_dot(delta, prev->dir);
    double d_fwd = pt_dot(delta, next->dir);
    struct pt actual = pt_sub(cand, p);
    double act_back = -pt_dot(actual, prev->dir);
    double act_fwd = pt_dot(actual, next->dir);
    double avail_prev = prev->len - (left_outer ? prev->start_used_r : prev->start_used_l);
    double avail_next = next->len - (left_outer ? next->end_used_r : next->end_used_l);
    if (!(d_back >= 0.0 && d_fwd >= 0.0 && d_back <= avail_prev && d_fwd <= avail_next) ||
        !(act_back >= 0.0 && act_fwd >= 0.0 && act_back <= avail_prev && act_fwd <= avail_next) ||
        !path_pt_on_side(prev, cand, p, left_outer) ||
        !path_pt_on_side(next, cand, p, left_outer))
        return true;

    if (left_outer) {
        prev->end_r = cand;
        next->start_r = cand;
        prev->end_used_r = act_back;
        next->start_used_r = act_fwd;
    }
    else {
        prev->end_l = cand;
        next->start_l = cand;
        prev->end_used_l = act_back;
        next->start_used_l = act_fwd;
    }
    *out_m_in = cand;
    return false;
}

static void path_join_emit_bevel(
        struct path_extrude_ctx *ctx,
        struct pt m_in, struct pt out1, struct pt out2,
        bool left_outer, float u_join, struct rgba col)
{
    if (!path_has_budget(ctx, 3)) return;
    float out_v, out_edge, in_v, in_edge;
    path_rail_attrs(left_outer, &out_v, &out_edge);
    path_rail_attrs(!left_outer, &in_v, &in_edge);

    uint32_t mi = path_emit_vert_col(ctx, m_in, u_join, in_v, in_edge, col);
    uint32_t o1 = path_emit_vert_col(ctx, out1, u_join, out_v, out_edge, col);
    uint32_t o2 = path_emit_vert_col(ctx, out2, u_join, out_v, out_edge, col);
    path_emit_tri_oriented(ctx, left_outer, mi, o1, o2);
}

static bool path_join_try_miter(
        const struct path_extrude_ctx *ctx,
        struct path_seg *prev, struct path_seg *next,
        struct pt p, struct pt m, double denom,
        double off_out, bool left_outer)
{
    if (denom <= path_denom_eps || (1.0 / denom) > ctx->miter_limit)
        return false;

    struct pt m_out = pt_madd(p, m, off_out / denom);
    if (!path_join_valid_outer_miter(prev, next, p, m_out, left_outer))
        return false;

    if (left_outer) {
        prev->end_l = m_out;
        next->start_l = m_out;
    }
    else {
        prev->end_r = m_out;
        next->start_r = m_out;
    }
    return true;
}

static void path_join_emit_outer(
        struct path_extrude_ctx *ctx,
        struct path_seg *prev, struct path_seg *next,
        struct pt p, struct pt m_in, bool inner_clamped,
        double off_out, double off_in, bool left_outer,
        enum path_join eff_join, float u_join, struct rgba col)
{
    struct pt n1 = prev->norm, n2 = next->norm;
    struct pt out1 = pt_madd(p, n1, off_out);
    struct pt out2 = pt_madd(p, n2, off_out);

    if (eff_join == path_join_bevel) {
        if (!inner_clamped && !path_tri_nonneg(left_outer, m_in, out1, out2))
            path_join_reset_inner(prev, next, p, left_outer, &m_in);
        if (path_tri_nonneg(left_outer, m_in, out1, out2))
            path_join_emit_bevel(ctx, m_in, out1, out2, left_outer, u_join, col);
        return;
    }

    if (eff_join == path_join_round) {
        if (!inner_clamped &&
            (!path_tri_nonneg(left_outer, m_in, out1, p) ||
             !path_tri_nonneg(left_outer, m_in, p, out2))) {
            path_join_reset_inner(prev, next, p, left_outer, &m_in);
            inner_clamped = true;
        }
        path_extrude_round_join(
                ctx, p, n1, n2, m_in, inner_clamped, out1, out2,
                off_out, off_in, left_outer, u_join, col);
    }
}

// Resolves segment-to-segment corner join at P: adjusts adjacent quads' inner
// corners, emits miter/bevel/round outer geometry, and prevents inner foldover.
// See algos/paths.html (2. Corner Joins (Miter, Bevel & Round) + Miter Limit).
static void path_extrude_join(
        struct path_extrude_ctx *ctx,
        struct path_seg *prev, struct path_seg *next, struct pt p, float u_join)
{
    double w_scale = next->start_w;
    if (w_scale <= 0.0) return;

    struct rgba col = next->start_col;
    double cross_t = pt_cross(prev->dir, next->dir);
    double dot_t = pt_dot(prev->dir, next->dir);

    // Nearly straight forward continuation: abutting quad edges are already flush.
    if (fabs(cross_t) <= path_collinear_eps && dot_t > 0.0) return;

    if (dot_t <= -1.0 + path_collinear_eps) {
        if (ctx->join == path_join_round)
            path_extrude_reversal_round(
                    ctx, p, prev->dir, prev->norm, u_join, w_scale, col);
        return;
    }

    // Bisector m = normalize(n1 + n2); miter distance from P is off / dot(m, n1),
    // where 1 / denom = 1 / cos(bend/2) is the miter-to-half-width ratio.
    // In Y-down, cross_t > 0 turns right so the left side (+off_l) is outer.
    struct pt m = pt_norm(pt_add(prev->norm, next->norm));
    double denom = pt_dot(m, prev->norm);
    bool left_outer = (cross_t > 0.0);
    double off_out = (left_outer ? ctx->off_l : ctx->off_r) * w_scale;
    double off_in = (left_outer ? ctx->off_r : ctx->off_l) * w_scale;

    struct pt m_in;
    bool inner_clamped = path_join_clamp_inner(
            prev, next, p, m, denom, off_in, left_outer, &m_in);
    if (off_out == 0.0) return;

    enum path_join eff_join = ctx->join;
    if (eff_join == path_join_miter) {
        if (path_join_try_miter(ctx, prev, next, p, m, denom, off_out, left_outer))
            return;
        eff_join = path_join_bevel;
    }

    path_join_emit_outer(
            ctx, prev, next, p, m_in, inner_clamped,
            off_out, off_in, left_outer, eff_join, u_join, col);
}

static double path_taper_resolve_len(
        struct path_end_opts end_opts, double width, struct pt a, struct pt b)
{
    if (end_opts.style == path_end_none) return 0.0;
    if (end_opts.mode == path_taper_last_seg) return pt_dist(a, b);
    return (end_opts.len > 0.0 && isfinite(end_opts.len))
        ? end_opts.len
        : 0.5 * width;
}

static double path_taper_factor(
        enum path_end_style style, double dist, double taper_len,
        double dup_eps, bool is_endpoint)
{
    if (style == path_end_none || taper_len <= 0.0) return 1.0;
    if (is_endpoint) return 0.0;
    if (dist >= taper_len || fabs(dist - taper_len) <= dup_eps) return 1.0;
    return locus_bound(dist / taper_len, 0.0, 1.0);
}

static void path_taper_split_pts(
        pt_arr *clean, double len_s, double len_e, double total_len, double dup_eps)
{
    bool has_s = (len_s > 0.0 && len_s < total_len);
    bool has_e = (len_e > 0.0 && len_e < total_len);
    if (!has_s && !has_e) return;

    locus_cleanup(arr_cleanup) geom_f64_arr suf = {0};
    arr_reserve(&suf, clean->len);
    suf.len = clean->len;
    suf.v[clean->len - 1] = 0.0;
    for (size_t i = clean->len - 1; i-- > 0;)
        suf.v[i] = suf.v[i + 1] + pt_dist(clean->v[i], clean->v[i + 1]);

    pt_arr split = {0};
    arr_reserve(&split, clean->len + 2);
    struct pt prev = clean->v[0];
    arr_push(&split, prev);

    double s_acc = 0.0;
    for (size_t i = 0; i + 1 < clean->len; ++i) {
        struct pt a = clean->v[i];
        struct pt b = clean->v[i + 1];
        double seg_len = pt_dist(a, b);
        double s_next = s_acc + seg_len;
        double e_next = suf.v[i + 1];
        double e_acc = suf.v[i];

        if (seg_len > dup_eps) {
            bool do_s = has_s && len_s > s_acc && len_s < s_next;
            bool do_e = has_e && len_e > e_next && len_e < e_acc;
            double t_s = do_s ? ((len_s - s_acc) / seg_len) : 0.0;
            if (do_s) {
                struct pt qs = pt_lerp(a, b, t_s);
                if (pt_dist(prev, qs) > dup_eps && pt_dist(qs, b) > dup_eps) {
                    arr_push(&split, qs);
                    prev = qs;
                }
            }
            if (do_e && (!has_s || s_next > len_s)) {
                double u_e = (len_e - e_next) / seg_len;
                if (!do_s || t_s + u_e < 1.0) {
                    struct pt qe = pt_lerp(b, a, u_e);
                    if (pt_dist(prev, qe) > dup_eps && pt_dist(qe, b) > dup_eps) {
                        arr_push(&split, qe);
                        prev = qe;
                    }
                }
            }
        }
        if (pt_dist(prev, b) > dup_eps) {
            arr_push(&split, b);
            prev = b;
        }
        s_acc = s_next;
    }

    if (clean->len == 2 && split.len == 2 && len_s > 0.0 && len_e > 0.0) {
        struct pt a = clean->v[0];
        struct pt b = clean->v[1];
        struct pt mid = pt_mid(a, b);
        if (f64_is_pos(pt_dist(a, mid)) && f64_is_pos(pt_dist(mid, b))) {
            split.len = 0;
            arr_push(&split, a);
            arr_push(&split, mid);
            arr_push(&split, b);
        }
    }

    arr_free(clean);
    *clean = split;
}

static bool path_extrude_prepare_taper(
        pt_arr *clean, struct path_extrude_opts opts, double dup_eps, path_attr_arr *attrs)
{
    double total_len = 0.0;
    for (size_t i = 1; i < clean->len; ++i)
        total_len += pt_dist(clean->v[i - 1], clean->v[i]);
    if (!f64_is_pos(total_len)) return false;

    double len_s = path_taper_resolve_len(
            opts.start, opts.width, clean->v[0], clean->v[1]);
    double len_e = path_taper_resolve_len(
            opts.end, opts.width, clean->v[clean->len - 2], clean->v[clean->len - 1]);

    bool both_active = (len_s > 0.0 && len_e > 0.0);
    if (both_active && (len_s >= total_len || len_e > total_len - len_s)) {
        double max_l = fmax(len_s, len_e);
        double rs = len_s / max_l;
        double re = len_e / max_l;
        double inv = 1.0 / (rs + re);
        len_s = total_len * (rs * inv);
        len_e = fmax(0.0, total_len - len_s);
    }
    else {
        if (len_s > total_len) len_s = total_len;
        if (len_e > total_len) len_e = total_len;
    }

    // Keep overlapping or tiny dual tapers on a single segment splittable so the
    // interior peak vertex survives deduplication and triangle+triangle never
    // collapses to zero area.
    if (clean->len == 2 && both_active) {
        struct bbox bb = bbox_from_pts(clean->v, clean->len);
        double min_step = fmax(
                2.0 * dup_eps, 8.0 * DBL_EPSILON * fmax(1.0, bbox_max_abs(bb)));
        if (total_len > 2.0 * min_step) {
            if (len_s < min_step) len_s = min_step;
            if (len_e < min_step) len_e = min_step;
            if (len_s > total_len - len_e) {
                if (len_s > len_e) len_s = total_len - len_e;
                else len_e = total_len - len_s;
            }
        }
        if (len_s <= 0.0 || len_e <= 0.0 || len_s >= total_len || len_e >= total_len) {
            len_s = 0.5 * total_len;
            len_e = total_len - len_s;
        }
    }

    path_taper_split_pts(clean, len_s, len_e, total_len, dup_eps);

    locus_cleanup(arr_cleanup) geom_f64_arr suf = {0};
    arr_reserve(&suf, clean->len);
    suf.len = clean->len;
    suf.v[clean->len - 1] = 0.0;
    for (size_t i = clean->len - 1; i-- > 0;)
        suf.v[i] = suf.v[i + 1] + pt_dist(clean->v[i], clean->v[i + 1]);

    arr_reserve(attrs, clean->len);
    double s = 0.0;
    for (size_t k = 0; k < clean->len; ++k) {
        if (k > 0) s += pt_dist(clean->v[k - 1], clean->v[k]);
        double fs = path_taper_factor(opts.start.style, s, len_s, dup_eps, k == 0);
        double fe = path_taper_factor(
                opts.end.style, suf.v[k], len_e, dup_eps, k + 1 == clean->len);

        double w = 1.0;
        if (opts.start.style == path_end_triangle) w *= fs;
        if (opts.end.style == path_end_triangle) w *= fe;

        double af = 1.0;
        if (opts.start.style == path_end_fade) af *= fs;
        if (opts.end.style == path_end_fade) af *= fe;
        struct rgba col = (af < 1.0)
            ? make_rgba(255, 255, 255, (uint8_t) llround(af * 255.0))
            : rgba_nil();

        arr_push(attrs, (struct path_taper_attr) { .w = w, .col = col });
    }
    return true;
}

// Builds initial unjoined per-segment quads with left normal n_left = (dy, -dx)/len
// and cumulative arc-length repeating UVs (u = s / tile_len along centerline).
// See algos/paths.html (3. End Caps, Closed Loops & Arc-Length Repeating UVs).
static bool path_extrude_build_segs(
        struct path_extrude_ctx *ctx,
        const struct pt *pts, size_t n, bool closed,
        const struct path_taper_attr *attrs,
        path_seg_arr *segs)
{
    size_t seg_count = closed ? n : n - 1;
    arr_reserve(segs, seg_count);

    double s_acc = 0.0;
    for (size_t i = 0; i < seg_count; ++i) {
        size_t j = (i + 1) % n;
        struct pt a = pts[i];
        struct pt b = pts[j];
        double seg_len = pt_dist(a, b);
        if (!f64_is_pos(seg_len)) return false;

        double s_next = s_acc + seg_len;
        if (!isfinite(s_next)) return false;

        struct pt dir = pt_norm(pt_sub(b, a));
        struct pt norm = pt_perp_left(dir);
        float u0 = (float) (s_acc / ctx->tile_len);
        float u1 = (float) (s_next / ctx->tile_len);
        if (!isfinite(u0) || !isfinite(u1)) return false;

        struct path_taper_attr a0 = attrs
            ? attrs[i] : (struct path_taper_attr) { .w = 1.0, .col = rgba_nil() };
        struct path_taper_attr a1 = attrs
            ? attrs[j] : (struct path_taper_attr) { .w = 1.0, .col = rgba_nil() };

        struct pt sl = (a0.w == 0.0) ? a : pt_madd(a, norm, ctx->off_l * a0.w);
        struct pt sr = (a0.w == 0.0) ? a : pt_madd(a, norm, ctx->off_r * a0.w);
        struct pt el = (a1.w == 0.0) ? b : pt_madd(b, norm, ctx->off_l * a1.w);
        struct pt er = (a1.w == 0.0) ? b : pt_madd(b, norm, ctx->off_r * a1.w);

        arr_push(segs, (struct path_seg) {
            .p0 = a, .p1 = b,
            .dir = dir, .norm = norm,
            .start_l = sl, .start_r = sr,
            .end_l = el, .end_r = er,
            .len = seg_len,
            .start_w = a0.w, .end_w = a1.w,
            .start_col = a0.col, .end_col = a1.col,
            .u_start = u0, .u_end = u1,
        });
        s_acc = s_next;
    }
    return true;
}

static void path_extrude_dedup_pts(
        const struct pt *pts, size_t len, bool closed, double dup_eps, pt_arr *clean)
{
    arr_reserve(clean, len);
    for (size_t i = 0; i < len; ++i) {
        if (!clean->len) { arr_push(clean, pts[i]); continue; }
        struct pt prev = *arr_last(clean);
        if (!pt_eq(prev, pts[i]) && pt_dist(prev, pts[i]) > dup_eps)
            arr_push(clean, pts[i]);
    }
    if (!closed) return;
    while (clean->len > 1) {
        struct pt last = *arr_last(clean);
        if (!pt_eq(last, clean->v[0]) && pt_dist(last, clean->v[0]) > dup_eps)
            break;
        clean->len--;
    }
}

static void path_extrude_apply_caps(
        struct path_extrude_ctx *ctx, struct path_seg *segs, size_t seg_len)
{
    struct path_seg *first = &segs[0];
    struct path_seg *last = &segs[seg_len - 1];
    enum path_cap cap_s = (ctx->start_style != path_end_none) ? path_cap_butt : ctx->cap;
    enum path_cap cap_e = (ctx->end_style != path_end_none) ? path_cap_butt : ctx->cap;

    double hw = 0.5 * ctx->width;
    float du = (float) (hw / ctx->tile_len);
    if (cap_s == path_cap_square) {
        first->start_l = pt_madd(first->start_l, first->dir, -hw);
        first->start_r = pt_madd(first->start_r, first->dir, -hw);
        first->u_start -= du;
    }
    else if (cap_s == path_cap_round) {
        path_extrude_round_cap(
                ctx, first->p0, first->dir, first->norm, first->u_start,
                first->start_w, first->start_col, false);
    }

    if (ctx->overflow) return;
    if (cap_e == path_cap_square) {
        last->end_l = pt_madd(last->end_l, last->dir, +hw);
        last->end_r = pt_madd(last->end_r, last->dir, +hw);
        last->u_end += du;
    }
    else if (cap_e == path_cap_round) {
        path_extrude_round_cap(
                ctx, last->p1, last->dir, last->norm, last->u_end,
                last->end_w, last->end_col, true);
    }
}

// Emits a segment quad as 2 CW triangles. When an outer miter + clamped inner
// corner makes v1 or v3 reflex, the default (v0, v2) diagonal crosses outside
// the concave quad and produces a negative-area triangle; flip to (v1, v3) when
// both split triangles stay non-negative CW. See algos/paths.html.
static void path_extrude_emit_seg_quad(
        struct path_extrude_ctx *ctx, const struct path_seg *seg)
{
    if (!path_has_budget(ctx, 4)) return;
    uint32_t v0 = path_emit_vert_col(
            ctx, seg->start_l, seg->u_start, 0.0f, -1.0f, seg->start_col);
    uint32_t v1 = path_emit_vert_col(
            ctx, seg->end_l, seg->u_end, 0.0f, -1.0f, seg->end_col);
    uint32_t v2 = path_emit_vert_col(
            ctx, seg->end_r, seg->u_end, 1.0f, +1.0f, seg->end_col);
    uint32_t v3 = path_emit_vert_col(
            ctx, seg->start_r, seg->u_start, 1.0f, +1.0f, seg->start_col);

    double a0 = pt_orient(seg->start_l, seg->end_l, seg->end_r);
    double a1 = pt_orient(seg->start_l, seg->end_r, seg->start_r);
    if (a0 < 0.0 || a1 < 0.0) {
        double b0 = pt_orient(seg->start_l, seg->end_l, seg->start_r);
        double b1 = pt_orient(seg->end_l, seg->end_r, seg->start_r);
        if (b0 >= 0.0 && b1 >= 0.0) {
            path_emit_tri(ctx, v0, v1, v3);
            path_emit_tri(ctx, v1, v2, v3);
            return;
        }
    }
    path_emit_tri(ctx, v0, v1, v2);
    path_emit_tri(ctx, v0, v2, v3);
}

static void path_extrude_finish(
        struct path_extrude_ctx *ctx, size_t base_verts, size_t base_elems)
{
    if (ctx->overflow) {
        ctx->out->verts.len = base_verts;
        ctx->out->elems.len = base_elems;
    }
    else if (ctx->out->elems.len > base_elems) {
        ctx->out->edge_aa = true;
    }
}

// Ribbon extrusion pipeline shared by open paths and closed poly rings:
// deduplicate points, build unjoined segment quads with arc-length UVs, apply
// open-path end caps, resolve corner joins, and emit segment quad triangles.
// Rolls back out atomically on vertex-budget or non-finite overflow.
static void path_extrude_ring_append(
        const struct pt *pts, size_t len, bool closed,
        struct mesh *out, struct path_extrude_opts opts)
{
    if (!out || !pts || !len || !f64_is_pos(opts.width)) return;
    if (!geom_pts_finite(pts, len)) return;

    opts = path_norm_opts(opts);
    double dup_eps = 1e-12 * locus_max(1.0, opts.width);

    locus_cleanup(arr_cleanup) pt_arr clean = {0};
    path_extrude_dedup_pts(pts, len, closed, dup_eps, &clean);
    if (!clean.len) return;

    size_t base_verts = out->verts.len;
    size_t base_elems = out->elems.len;

    struct path_extrude_ctx ctx = {0};
    path_init_ctx(&ctx, out, closed, opts);

    if (clean.len == 1) {
        if (!closed) path_extrude_single(&ctx, clean.v[0]);
        path_extrude_finish(&ctx, base_verts, base_elems);
        return;
    }

    locus_cleanup(arr_cleanup) path_attr_arr attrs = {0};
    if (ctx.start_style != path_end_none || ctx.end_style != path_end_none) {
        if (!path_extrude_prepare_taper(&clean, opts, dup_eps, &attrs))
            return;
    }

    locus_cleanup(arr_cleanup) path_seg_arr segs = {0};
    if (!path_extrude_build_segs(&ctx, clean.v, clean.len, closed, attrs.v, &segs))
        return;

    if (!closed) path_extrude_apply_caps(&ctx, segs.v, segs.len);

    // Closed loops bridge (segs[n-1], segs[0]) at i == 0; open paths join i >= 1.
    for (size_t i = closed ? 0 : 1; i < segs.len && !ctx.overflow; ++i) {
        size_t prev_idx = (i == 0) ? (segs.len - 1) : (i - 1);
        struct path_seg *prev = &segs.v[prev_idx];
        struct path_seg *next = &segs.v[i];
        path_extrude_join(&ctx, prev, next, next->p0, next->u_start);
    }

    for (size_t i = 0; i < segs.len && !ctx.overflow; ++i)
        path_extrude_emit_seg_quad(&ctx, &segs.v[i]);

    path_extrude_finish(&ctx, base_verts, base_elems);
}

void path_extrude(
        const struct path *path, struct mesh *out, struct path_extrude_opts opts)
{
    if (!out) return;
    mesh_clear(out);
    if (!path || !path->pts.len) return;
    path_extrude_ring_append(path->pts.v, path->pts.len, path->closed, out, opts);
}
