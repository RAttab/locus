/* path.c
   Rémi Attab (remi.attab@gmail.com), 04 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Polyline storage and triangle-ribbon stroke extrusion in Locus's top-down Y+
// frame (+X right, +Y down). Left unit normal n_left = (dy, -dx)/len points
// 90 deg CCW (outward on CW rings).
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
    if (src->pts.len) arr_append(&dst.pts, src->pts.v, src->pts.len);
    return dst;
}

void path_push(struct path *path, struct pt2 pt)
{
    if (!path || !pt2_finite(pt)) return;
    arr_push(&path->pts, pt);
}

void path_add_pts(struct path *path, const struct pt2 *pts, size_t len)
{
    if (!path || !pts || !len) return;
    arr_reserve(&path->pts, path->pts.len + len);
    for (size_t i = 0; i < len; ++i)
        if (pt2_finite(pts[i])) arr_push(&path->pts, pts[i]);
}

void path_bulge_to(struct path *path, struct pt2 end, double bulge, double tol)
{
    if (!path || !pt2_finite(end) || !isfinite(bulge) || !isfinite(tol)) return;
    if (!path->pts.len) { arr_push(&path->pts, end); return; }
    curve_bulge_to(&path->pts, *arr_last(&path->pts), end, bulge, tol);
}

void path_quad_to(struct path *path, struct pt2 p1, struct pt2 p2, double tol)
{
    if (!path || !pt2_finite(p1) || !pt2_finite(p2) || !isfinite(tol)) return;
    if (!path->pts.len) { arr_push(&path->pts, p2); return; }
    curve_quad_to(&path->pts, *arr_last(&path->pts), p1, p2, tol);
}

void path_cubic_to(
        struct path *path, struct pt2 c1, struct pt2 c2, struct pt2 p3, double tol)
{
    if (!path || !pt2_finite(c1) || !pt2_finite(c2) || !pt2_finite(p3) || !isfinite(tol))
        return;
    if (!path->pts.len) { arr_push(&path->pts, p3); return; }
    curve_cubic_to(&path->pts, *arr_last(&path->pts), c1, c2, p3, tol);
}

void path_catmull_rom(
        struct path *path, const struct pt2 *pts, size_t len, bool closed, double tol)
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
        if (!pt2_finite(path->pts.v[i])) return 0.0;

    double total = 0.0;
    for (size_t i = 1; i < path->pts.len; ++i)
        total += pt2_dist(path->pts.v[i - 1], path->pts.v[i]);
    if (path->closed)
        total += pt2_dist(path->pts.v[path->pts.len - 1], path->pts.v[0]);
    return isfinite(total) ? total : 0.0;
}

struct rect2 path_bounds(const struct path *path)
{
    if (!path) return rect2_nil();
    return rect2_from_pts(path->pts.v, path->pts.len);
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
    struct pt2 p0, p1;
    struct pt2 dir, norm;
    struct pt2 start_l, start_r;
    struct pt2 end_l, end_r;
    double len;
    double start_used_l, start_used_r;
    double end_used_l, end_used_r;
    float u_start, u_end;
};

typedef arr(struct path_seg) path_seg_arr;

struct path_extrude_ctx
{
    struct path_mesh *out;
    double width;
    double miter_limit;
    double tol;
    double tile_len;
    double off_l, off_r;
    float center_v, center_edge;
    enum path_join join;
    enum path_cap cap;
    bool overflow;
};

void path_mesh_free(struct path_mesh *mesh)
{
    if (!mesh) return;
    arr_free(&mesh->verts);
    arr_free(&mesh->elems);
}

void path_mesh_clear(struct path_mesh *mesh)
{
    if (!mesh) return;
    arr_clear(&mesh->verts);
    arr_clear(&mesh->elems);
}

static bool path_has_budget(struct path_extrude_ctx *ctx, size_t extra_verts)
{
    if (ctx->overflow || extra_verts > path_max_verts ||
        ctx->out->verts.len > path_max_verts - extra_verts) {
        ctx->overflow = true;
        return false;
    }
    return true;
}

static uint32_t path_emit_vert(
        struct path_extrude_ctx *ctx, struct pt2 p, float u, float v, float edge)
{
    if (!pt2_finite(p) || !isfinite(u) || !isfinite(v) || !isfinite(edge)) {
        ctx->overflow = true;
        return 0;
    }
    uint32_t idx = (uint32_t) ctx->out->verts.len;
    arr_push(&ctx->out->verts, (struct path_vert) {
        .x = p.x, .y = p.y, .u = u, .v = v, .edge = edge,
    });
    return idx;
}

static void path_emit_tri(
        struct path_extrude_ctx *ctx, uint32_t a, uint32_t b, uint32_t c)
{
    if (ctx->overflow) return;
    arr_push(&ctx->out->elems, a);
    arr_push(&ctx->out->elems, b);
    arr_push(&ctx->out->elems, c);
}

static size_t path_arc_steps(
        double radius, double sweep, double tol, size_t min_steps, size_t max_steps)
{
    if (radius <= 0.0 || !isfinite(radius) || sweep <= 0.0) return min_steps;
    double ratio = tol / radius;
    if (ratio >= 2.0) return min_steps;

    double step_angle = 2.0 * asin(sqrt(0.5 * ratio));
    if (step_angle <= 0.0 || !isfinite(step_angle)) return max_steps;

    double raw = ceil(sweep / step_angle);
    if (!isfinite(raw) || raw >= (double) max_steps) return max_steps;
    return locus_bound((size_t) raw, min_steps, max_steps);
}

static struct path_extrude_opts path_norm_opts(struct path_extrude_opts opts)
{
    if (!isfinite(opts.miter_limit) || opts.miter_limit <= 0.0)
        opts.miter_limit = 4.0;
    if (!isfinite(opts.tol) || opts.tol <= 0.0)
        opts.tol = locus_min(geom_default_tol, opts.width * 0.05);
    if (!isfinite(opts.tol) || opts.tol <= 0.0)
        opts.tol = geom_default_tol;
    if (!isfinite(opts.tile_len) || opts.tile_len <= 0.0)
        opts.tile_len = opts.width;
    return opts;
}

// Maps stroke alignment into signed offsets along +n_left (left, v=0, edge=-1)
// and -n_left (right, v=1, edge=+1), plus centerline pivot (center_v, center_edge).
static void path_init_ctx(
        struct path_extrude_ctx *ctx, struct path_mesh *out, struct path_extrude_opts opts)
{
    *ctx = (struct path_extrude_ctx) {
        .out = out,
        .width = opts.width,
        .miter_limit = opts.miter_limit,
        .tol = opts.tol,
        .tile_len = opts.tile_len,
        .join = opts.join,
        .cap = opts.cap,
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

static void path_extrude_single(struct path_extrude_ctx *ctx, struct pt2 p0)
{
    double r = 0.5 * ctx->width;
    if (ctx->cap == path_cap_square) {
        if (!path_has_budget(ctx, 4)) return;
        float u1 = (float) (ctx->width / ctx->tile_len);
        uint32_t v0 = path_emit_vert(ctx, make_pt2(p0.x - r, p0.y - r), 0.0f, 0.0f, -1.0f);
        uint32_t v1 = path_emit_vert(ctx, make_pt2(p0.x + r, p0.y - r), u1, 0.0f, -1.0f);
        uint32_t v2 = path_emit_vert(ctx, make_pt2(p0.x + r, p0.y + r), u1, 1.0f, +1.0f);
        uint32_t v3 = path_emit_vert(ctx, make_pt2(p0.x - r, p0.y + r), 0.0f, 1.0f, +1.0f);
        path_emit_tri(ctx, v0, v1, v2);
        path_emit_tri(ctx, v0, v2, v3);
        return;
    }

    if (ctx->cap == path_cap_round) {
        size_t steps = path_arc_steps(
                r, 2.0 * M_PI, ctx->tol, curve_ellipse_min, path_arc_max_steps);
        if (!path_has_budget(ctx, steps + 1)) return;

        uint32_t c_idx = path_emit_vert(ctx, p0, 0.5f, 0.5f, 0.0f);
        uint32_t rim_base = (uint32_t) ctx->out->verts.len;
        double step_a = (2.0 * M_PI) / (double) steps;
        for (size_t i = 0; i < steps; ++i) {
            double a = (double) i * step_a;
            double ca = cos(a);
            double sa = sin(a);
            struct pt2 rp = make_pt2(p0.x + r * ca, p0.y + r * sa);
            path_emit_vert(
                    ctx, rp, (float) (0.5 + 0.5 * ca), (float) (0.5 + 0.5 * sa), +1.0f);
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
        struct pt2 p, struct pt2 dir, struct pt2 norm, float u_base, bool is_end)
{
    double r = 0.5 * ctx->width;
    struct pt2 center = pt2_add(p, pt2_scale(norm, 0.5 * (ctx->off_l + ctx->off_r)));
    size_t steps = path_arc_steps(
            r, M_PI, ctx->tol, path_cap_min_steps, path_arc_max_steps);
    if (!path_has_budget(ctx, steps + 2)) return;

    uint32_t c_idx = path_emit_vert(ctx, center, u_base, 0.5f, 0.0f);
    double a0 = atan2(norm.y, norm.x);
    double delta = is_end ? M_PI : -M_PI;

    uint32_t prev_rim = 0;
    for (size_t i = 0; i <= steps; ++i) {
        double a = a0 + delta * ((double) i / (double) steps);
        struct pt2 rp = make_pt2(center.x + r * cos(a), center.y + r * sin(a));
        struct pt2 rel = pt2_sub(rp, center);
        float u = u_base + (float) (pt2_dot(rel, dir) / ctx->tile_len);
        float v = (float) (0.5 - 0.5 * (pt2_dot(rel, norm) / r));
        uint32_t r_idx = path_emit_vert(ctx, rp, u, v, +1.0f);
        if (i > 0) {
            if (is_end) path_emit_tri(ctx, c_idx, prev_rim, r_idx);
            else path_emit_tri(ctx, c_idx, r_idx, prev_rim);
        }
        prev_rim = r_idx;
    }
}

// 180-deg hairpin reversal round fan: symmetric end cap when centered, or a
// semicircular fan around P on the active side when one-sided.
static void path_extrude_reversal_round(
        struct path_extrude_ctx *ctx,
        struct pt2 p, struct pt2 dir1, struct pt2 norm1, float u_join)
{
    if (ctx->off_l > 0.0 && ctx->off_r < 0.0) {
        path_extrude_round_cap(ctx, p, dir1, norm1, u_join, true);
        return;
    }

    double off = ctx->off_l > 0.0 ? ctx->off_l : ctx->off_r;
    double r = fabs(off);
    if (r <= 0.0) return;

    size_t steps = path_arc_steps(
            r, M_PI, ctx->tol, path_cap_min_steps, path_arc_max_steps);
    if (!path_has_budget(ctx, steps + 2)) return;

    bool is_left = (ctx->off_l > 0.0);
    float rim_edge = is_left ? -1.0f : +1.0f;
    float rim_v = is_left ? 0.0f : 1.0f;
    struct pt2 start_dir = is_left ? norm1 : pt2_scale(norm1, -1.0);
    double a0 = atan2(start_dir.y, start_dir.x);
    double delta = is_left ? M_PI : -M_PI;

    uint32_t c_idx = path_emit_vert(ctx, p, u_join, ctx->center_v, ctx->center_edge);
    uint32_t prev_rim = 0;
    for (size_t i = 0; i <= steps; ++i) {
        double a = a0 + delta * ((double) i / (double) steps);
        struct pt2 rp = make_pt2(p.x + r * cos(a), p.y + r * sin(a));
        uint32_t r_idx = path_emit_vert(ctx, rp, u_join, rim_v, rim_edge);
        if (i > 0) {
            if (is_left) path_emit_tri(ctx, c_idx, prev_rim, r_idx);
            else path_emit_tri(ctx, c_idx, r_idx, prev_rim);
        }
        prev_rim = r_idx;
    }
}

// Outer circular arc fan for round joins. When the inner miter wasn't clamped
// to P, bridge m_in across P to both outer rail endpoints before fanning out.
// See algos/paths.html (2. Corner Joins (Miter, Bevel & Round) + Miter Limit).
static void path_extrude_round_join(
        struct path_extrude_ctx *ctx,
        struct pt2 p, struct pt2 n1, struct pt2 n2,
        struct pt2 m_in, bool inner_clamped,
        struct pt2 out1, struct pt2 out2,
        double off_out, double off_in, bool left_outer, float u_join)
{
    double r_arc = fabs(off_out);
    if (r_arc <= 0.0) return;

    struct pt2 dir1 = left_outer ? n1 : pt2_scale(n1, -1.0);
    struct pt2 dir2 = left_outer ? n2 : pt2_scale(n2, -1.0);
    double a0 = atan2(dir1.y, dir1.x);
    double a1 = atan2(dir2.y, dir2.x);
    double delta = a1 - a0;
    if (left_outer && delta < 0.0) delta += 2.0 * M_PI;
    else if (!left_outer && delta > 0.0) delta -= 2.0 * M_PI;

    size_t steps = path_arc_steps(
            r_arc, fabs(delta), ctx->tol, 1U, path_arc_max_steps);
    if (!path_has_budget(ctx, steps + 4)) return;

    float out_edge = left_outer ? -1.0f : +1.0f;
    float in_edge = left_outer ? +1.0f : -1.0f;
    float out_v = left_outer ? 0.0f : 1.0f;
    float in_v = left_outer ? 1.0f : 0.0f;

    uint32_t p_idx = path_emit_vert(ctx, p, u_join, ctx->center_v, ctx->center_edge);
    uint32_t o1_idx = path_emit_vert(ctx, out1, u_join, out_v, out_edge);
    uint32_t o2_idx = path_emit_vert(ctx, out2, u_join, out_v, out_edge);

    if (!inner_clamped && off_in != 0.0) {
        uint32_t mi_idx = path_emit_vert(ctx, m_in, u_join, in_v, in_edge);
        if (left_outer) {
            path_emit_tri(ctx, mi_idx, o1_idx, p_idx);
            path_emit_tri(ctx, mi_idx, p_idx, o2_idx);
        }
        else {
            path_emit_tri(ctx, mi_idx, p_idx, o1_idx);
            path_emit_tri(ctx, mi_idx, o2_idx, p_idx);
        }
    }

    uint32_t prev_rim = o1_idx;
    for (size_t s = 1; s < steps; ++s) {
        double a = a0 + delta * ((double) s / (double) steps);
        struct pt2 rp = make_pt2(p.x + r_arc * cos(a), p.y + r_arc * sin(a));
        uint32_t r_idx = path_emit_vert(ctx, rp, u_join, out_v, out_edge);
        if (left_outer) path_emit_tri(ctx, p_idx, prev_rim, r_idx);
        else path_emit_tri(ctx, p_idx, r_idx, prev_rim);
        prev_rim = r_idx;
    }

    if (left_outer) path_emit_tri(ctx, p_idx, prev_rim, o2_idx);
    else path_emit_tri(ctx, p_idx, o2_idx, prev_rim);
}

// Resolves segment-to-segment corner join at P: adjusts adjacent quads' inner
// corners, emits miter/bevel/round outer geometry, and prevents inner foldover.
// See algos/paths.html (2. Corner Joins (Miter, Bevel & Round) + Miter Limit).
static void path_extrude_join(
        struct path_extrude_ctx *ctx,
        struct path_seg *prev, struct path_seg *next, struct pt2 p, float u_join)
{
    struct pt2 t1 = prev->dir;
    struct pt2 t2 = next->dir;
    struct pt2 n1 = prev->norm;
    struct pt2 n2 = next->norm;
    double cross_t = pt2_cross(t1, t2);
    double dot_t = pt2_dot(t1, t2);

    // Nearly straight forward continuation: abutting quad edges are already flush.
    if (fabs(cross_t) <= path_collinear_eps && dot_t > 0.0) return;

    if (dot_t <= -1.0 + path_collinear_eps) {
        if (ctx->join == path_join_round)
            path_extrude_reversal_round(ctx, p, t1, n1, u_join);
        return;
    }

    // Bisector m = normalize(n1 + n2); miter distance from P is off / dot(m, n1),
    // where 1 / denom = 1 / cos(bend/2) is the miter-to-half-width ratio.
    // In Y-down, cross_t > 0 turns right so the left side (+off_l) is outer.
    struct pt2 m = pt2_norm(pt2_add(n1, n2));
    double denom = pt2_dot(m, n1);
    bool left_outer = (cross_t > 0.0);
    double off_out = left_outer ? ctx->off_l : ctx->off_r;
    double off_in = left_outer ? ctx->off_r : ctx->off_l;

    // Inner-corner fold clamp: if the inner miter point overshoots either
    // adjacent segment's remaining rail length, clamp to P so segment quads
    // cannot bowtie/invert.
    struct pt2 m_in = p;
    bool inner_clamped = true;
    if (denom > path_denom_eps && off_in != 0.0) {
        struct pt2 cand = pt2_add(p, pt2_scale(m, off_in / denom));
        double d_back = pt2_dot(pt2_sub(p, cand), t1);
        double d_fwd = pt2_dot(pt2_sub(cand, p), t2);
        double avail_prev = prev->len - (left_outer ? prev->start_used_r : prev->start_used_l);
        double avail_next = next->len - (left_outer ? next->end_used_r : next->end_used_l);
        if (pt2_finite(cand) && d_back >= 0.0 && d_fwd >= 0.0 &&
                d_back <= avail_prev && d_fwd <= avail_next) {
            m_in = cand;
            inner_clamped = false;
            if (left_outer) {
                prev->end_used_r = d_back;
                next->start_used_r = d_fwd;
            }
            else {
                prev->end_used_l = d_back;
                next->start_used_l = d_fwd;
            }
        }
    }

    if (left_outer) {
        prev->end_r = m_in;
        next->start_r = m_in;
    }
    else {
        prev->end_l = m_in;
        next->start_l = m_in;
    }

    enum path_join eff_join = ctx->join;
    struct pt2 m_out = p;
    if (eff_join == path_join_miter) {
        if (denom <= path_denom_eps || (1.0 / denom) > ctx->miter_limit)
            eff_join = path_join_bevel;
        else if (off_out != 0.0) {
            m_out = pt2_add(p, pt2_scale(m, off_out / denom));
            if (!pt2_finite(m_out)) eff_join = path_join_bevel;
        }
    }

    if (eff_join == path_join_miter) {
        if (left_outer) {
            prev->end_l = m_out;
            next->start_l = m_out;
        }
        else {
            prev->end_r = m_out;
            next->start_r = m_out;
        }
        return;
    }

    struct pt2 out1 = pt2_add(p, pt2_scale(n1, off_out));
    struct pt2 out2 = pt2_add(p, pt2_scale(n2, off_out));
    if (fabs(off_out) <= 0.0) return;

    if (eff_join == path_join_bevel) {
        if (!path_has_budget(ctx, 3)) return;
        float out_edge = left_outer ? -1.0f : +1.0f;
        float in_edge = left_outer ? +1.0f : -1.0f;
        float out_v = left_outer ? 0.0f : 1.0f;
        float in_v = left_outer ? 1.0f : 0.0f;
        uint32_t mi = path_emit_vert(ctx, m_in, u_join, in_v, in_edge);
        uint32_t o1 = path_emit_vert(ctx, out1, u_join, out_v, out_edge);
        uint32_t o2 = path_emit_vert(ctx, out2, u_join, out_v, out_edge);
        if (left_outer) path_emit_tri(ctx, mi, o1, o2);
        else path_emit_tri(ctx, mi, o2, o1);
        return;
    }

    if (eff_join == path_join_round) {
        path_extrude_round_join(
                ctx, p, n1, n2, m_in, inner_clamped, out1, out2,
                off_out, off_in, left_outer, u_join);
    }
}

// Builds initial unjoined per-segment quads with left normal n_left = (dy, -dx)/len
// and cumulative arc-length repeating UVs (u = s / tile_len along centerline).
// See algos/paths.html (3. End Caps, Closed Loops & Arc-Length Repeating UVs).
static bool path_extrude_build_segs(
        struct path_extrude_ctx *ctx,
        const struct pt2 *pts, size_t n, bool closed,
        path_seg_arr *segs)
{
    size_t seg_count = closed ? n : n - 1;
    arr_reserve(segs, seg_count);

    double s_acc = 0.0;
    for (size_t i = 0; i < seg_count; ++i) {
        struct pt2 a = pts[i];
        struct pt2 b = pts[(i + 1) % n];
        double seg_len = pt2_dist(a, b);
        if (!f64_is_pos(seg_len)) return false;

        double s_next = s_acc + seg_len;
        if (!isfinite(s_next)) return false;

        struct pt2 dir = pt2_norm(pt2_sub(b, a));
        struct pt2 norm = pt2_perp_left(dir);
        float u0 = (float) (s_acc / ctx->tile_len);
        float u1 = (float) (s_next / ctx->tile_len);
        if (!isfinite(u0) || !isfinite(u1)) return false;

        struct pt2 dl = pt2_scale(norm, ctx->off_l);
        struct pt2 dr = pt2_scale(norm, ctx->off_r);
        arr_push(segs, (struct path_seg) {
            .p0 = a, .p1 = b,
            .dir = dir, .norm = norm,
            .start_l = pt2_add(a, dl), .start_r = pt2_add(a, dr),
            .end_l = pt2_add(b, dl), .end_r = pt2_add(b, dr),
            .len = seg_len,
            .u_start = u0, .u_end = u1,
        });
        s_acc = s_next;
    }
    return true;
}

// Ribbon extrusion pipeline shared by open paths and closed poly rings:
//   1. Collapse duplicate/sub-eps points (and wrap duplicates if closed).
//   2. Build unjoined segment quads + arc-length UVs.
//   3. Apply open-path end caps (butt, square, round) or wrap-seam join if closed.
//   4. Resolve corner joins (updating quad corners + emitting bevel/round wedges).
//   5. Emit each segment quad as 2 triangles (v=0/edge=-1 left, v=1/edge=+1 right).
// Rolls back out atomically on vertex-budget or non-finite overflow.
static void path_extrude_ring_append(
        const struct pt2 *pts, size_t len, bool closed,
        struct path_mesh *out, struct path_extrude_opts opts)
{
    if (!out || !pts || !len || !f64_is_pos(opts.width)) return;
    for (size_t i = 0; i < len; ++i)
        if (!pt2_finite(pts[i])) return;

    opts = path_norm_opts(opts);
    double dup_eps = 1e-12 * locus_max(1.0, opts.width);

    locus_cleanup(arr_cleanup) pt2_arr clean = {0};
    arr_reserve(&clean, len);
    for (size_t i = 0; i < len; ++i) {
        if (!clean.len) { arr_push(&clean, pts[i]); continue; }
        struct pt2 prev = *arr_last(&clean);
        if (!pt2_eq(prev, pts[i]) && pt2_dist(prev, pts[i]) > dup_eps)
            arr_push(&clean, pts[i]);
    }
    if (closed) {
        while (clean.len > 1) {
            struct pt2 last = *arr_last(&clean);
            if (!pt2_eq(last, clean.v[0]) && pt2_dist(last, clean.v[0]) > dup_eps)
                break;
            clean.len--;
        }
    }
    if (!clean.len) return;

    size_t base_verts = out->verts.len;
    size_t base_elems = out->elems.len;

    struct path_extrude_ctx ctx = {0};
    path_init_ctx(&ctx, out, opts);

    if (clean.len == 1) {
        if (!closed) path_extrude_single(&ctx, clean.v[0]);
        if (ctx.overflow) {
            out->verts.len = base_verts;
            out->elems.len = base_elems;
        }
        return;
    }

    locus_cleanup(arr_cleanup) path_seg_arr segs = {0};
    if (!path_extrude_build_segs(&ctx, clean.v, clean.len, closed, &segs))
        return;

    if (!closed) {
        struct path_seg *first = &segs.v[0];
        struct path_seg *last = &segs.v[segs.len - 1];
        if (ctx.cap == path_cap_square) {
            struct pt2 ext0 = pt2_scale(first->dir, -0.5 * ctx.width);
            struct pt2 ext1 = pt2_scale(last->dir, +0.5 * ctx.width);
            float du = (float) ((0.5 * ctx.width) / ctx.tile_len);
            first->start_l = pt2_add(first->start_l, ext0);
            first->start_r = pt2_add(first->start_r, ext0);
            first->u_start -= du;
            last->end_l = pt2_add(last->end_l, ext1);
            last->end_r = pt2_add(last->end_r, ext1);
            last->u_end += du;
        }
        else if (ctx.cap == path_cap_round) {
            path_extrude_round_cap(
                    &ctx, first->p0, first->dir, first->norm, first->u_start, false);
            if (!ctx.overflow) {
                path_extrude_round_cap(
                        &ctx, last->p1, last->dir, last->norm, last->u_end, true);
            }
        }
    }

    // Closed loops bridge (segs[n-1], segs[0]) at i == 0; open paths join i >= 1.
    for (size_t i = closed ? 0 : 1; i < segs.len && !ctx.overflow; ++i) {
        size_t prev_idx = (i == 0) ? (segs.len - 1) : (i - 1);
        struct path_seg *prev = &segs.v[prev_idx];
        struct path_seg *next = &segs.v[i];
        path_extrude_join(&ctx, prev, next, next->p0, next->u_start);
    }

    for (size_t i = 0; i < segs.len && !ctx.overflow; ++i) {
        if (!path_has_budget(&ctx, 4)) break;
        const struct path_seg *seg = &segs.v[i];
        uint32_t v0 = path_emit_vert(&ctx, seg->start_l, seg->u_start, 0.0f, -1.0f);
        uint32_t v1 = path_emit_vert(&ctx, seg->end_l, seg->u_end, 0.0f, -1.0f);
        uint32_t v2 = path_emit_vert(&ctx, seg->end_r, seg->u_end, 1.0f, +1.0f);
        uint32_t v3 = path_emit_vert(&ctx, seg->start_r, seg->u_start, 1.0f, +1.0f);
        // Flip quad diagonal when an outer miter + clamped inner corner makes v1 or v3 reflex.
        double a0 = pt2_orient(seg->start_l, seg->end_l, seg->end_r);
        double a1 = pt2_orient(seg->start_l, seg->end_r, seg->start_r);
        if (a0 < 0.0 || a1 < 0.0) {
            double b0 = pt2_orient(seg->start_l, seg->end_l, seg->start_r);
            double b1 = pt2_orient(seg->end_l, seg->end_r, seg->start_r);
            if (b0 >= 0.0 && b1 >= 0.0) {
                path_emit_tri(&ctx, v0, v1, v3);
                path_emit_tri(&ctx, v1, v2, v3);
                continue;
            }
        }
        path_emit_tri(&ctx, v0, v1, v2);
        path_emit_tri(&ctx, v0, v2, v3);
    }

    if (ctx.overflow) {
        out->verts.len = base_verts;
        out->elems.len = base_elems;
    }
}

void path_extrude(
        const struct path *path, struct path_mesh *out, struct path_extrude_opts opts)
{
    if (!out) return;
    path_mesh_clear(out);
    if (!path || !path->pts.len) return;
    path_extrude_ring_append(path->pts.v, path->pts.len, path->closed, out, opts);
}
