/* path.c
   Rémi Attab (remi.attab@gmail.com), 04 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Polyline storage and triangle-ribbon stroke extrusion in Locus's top-down Y+
// frame (+X right, +Y down). Left unit normal n_left = (dy, -dx)/len points
// 90 deg CCW (outward on CW rings). Core extrusion structs, shared emitters,
// and top-level entrypoints live here; phase implementations live in
// path_prep.c, path_plan.c, and path_join.c.
//
// References:
// - W3C SVG 1.1 / SVG 2 Specification (Painting: Filling, Stroking and Marker
//   Symbols — miter/bevel/round joins, miter limit, butt/square/round caps).
// - Adobe Systems Inc. (1999), "PostScript Language Reference Manual" (3rd ed.)
//   (stroke path geometry & miter limit).
//
// See algos/paths.html & algos/ribbon_uv.html.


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
// extrusion data model & shared primitives
// -----------------------------------------------------------------------------

constexpr size_t path_max_verts = 1u << 20;
constexpr size_t path_arc_max_steps = 64;
constexpr size_t path_cap_min_steps = 4;
constexpr double path_collinear_eps = 1e-9;
constexpr double path_denom_eps = 1e-6;
constexpr double path_sharp_cos = 0.90; // ~25.8 deg bend: sharp corner vs smooth curve chord

struct path_seg
{
    struct pt dir, norm;
    double len;
    uint32_t src_seg;
    struct {
        struct pt p;
        double u, w;
        struct rgba col;
        bool sharp;
        struct {
            struct pt p;
            double used, budget;
            float v, edge;
        } l, r;
    } start, end;
};

typedef arr(struct path_seg) path_seg_arr;
typedef arr(uint32_t) path_u32_arr;

enum path_join_draw_kind : uint8_t
{
    path_join_draw_none = 0,
    path_join_draw_bevel,
    path_join_draw_round,
    path_join_draw_reversal,
};

struct path_join_draw
{
    enum path_join_draw_kind kind;
    size_t prev_ix, next_ix;
    struct pt p;
    struct rgba col;
    double u_base, du;
    double w_scale;
    struct {
        struct pt p;
        double off;
        float v, edge;
        bool clamped;
    } in;
    struct {
        struct pt p1, p2;
        double off;
        bool left;
    } out;
};

typedef arr(struct path_join_draw) path_join_draw_arr;

struct path_taper_attr
{
    double w;
    struct rgba col;
};

typedef arr(struct path_taper_attr) path_attr_arr;

struct path_diag_ring
{
    size_t off, len;
    bool flip;
};

struct path_extrude_ctx
{
    struct mesh *out;
    struct path_extrude_diag *diag;
    struct path_diag_ring ring_map;
    double width;
    double miter_limit;
    double tol;
    double tile_len;
    struct { double l, r; } off;
    struct { float v, edge; } center;
    struct { enum path_end_style start, end; } style;
    enum path_join join;
    enum path_cap cap;
    bool flip_v;
    bool overflow;
};

static void path_diag_reset(struct path_extrude_diag *diag)
{
    if (!diag) return;
    diag->worst = path_limit_ok;
    diag->flags = path_limit_flag_none;
    arr_clear(&diag->seg_level);
}

static void path_diag_mark(
        const struct path_extrude_ctx *ctx, uint32_t src_seg,
        enum path_limit_level lvl, enum path_limit_flags flag)
{
    if (!ctx->diag || lvl == path_limit_ok) return;
    if (lvl > ctx->diag->worst) ctx->diag->worst = lvl;
    ctx->diag->flags |= flag;
    if (src_seg >= ctx->ring_map.len) return;
    size_t seg = ctx->ring_map.flip
        ? ((src_seg + 1 < ctx->ring_map.len)
            ? (ctx->ring_map.len - 2 - src_seg) : (ctx->ring_map.len - 1))
        : src_seg;
    size_t ix = ctx->ring_map.off + seg;
    if (ix < ctx->diag->seg_level.len && lvl > ctx->diag->seg_level.v[ix])
        ctx->diag->seg_level.v[ix] = lvl;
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

static uint32_t path_emit_vert_col_q(
        struct path_extrude_ctx *ctx,
        struct pt p, float u, float v, float edge, float q, struct rgba col)
{
    if (!pt_finite(p) || !isfinite(u) || !isfinite(v) || !isfinite(edge) || !isfinite(q)) {
        ctx->overflow = true;
        return 0;
    }
    if (ctx->flip_v) v = 1.0f - v;
    uint32_t idx = (uint32_t) ctx->out->verts.len;
    arr_push(&ctx->out->verts, (struct mesh_vert) {
        .x = p.x, .y = p.y, .u = u, .v = v, .edge = edge, .q = q, .color = col,
    });
    return idx;
}

static uint32_t path_emit_vert_col(
        struct path_extrude_ctx *ctx,
        struct pt p, float u, float v, float edge, struct rgba col)
{
    return path_emit_vert_col_q(ctx, p, u, v, edge, 1.0f, col);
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

struct path_arc_fan
{
    struct pt center;
    double r;
    double a0;
    double delta;
    size_t steps;
    bool forward;
    struct { float start, end; } u;
    float v;
    float edge;
    struct rgba col;
    struct { uint32_t center, start, end; } idx;
};

// Emits a circular arc fan around center, interpolating u linearly from u.start
// to u.end across the sweep, optionally connecting pre-emitted idx.start /
// idx.end vertices (pass UINT32_MAX to emit endpoint rim verts).
static void path_emit_arc_fan(
        struct path_extrude_ctx *ctx, const struct path_arc_fan *fan)
{
    uint32_t prev_rim = fan->idx.start;
    size_t s_begin = (fan->idx.start == UINT32_MAX) ? 0 : 1;
    size_t s_limit = (fan->idx.end == UINT32_MAX) ? (fan->steps + 1) : fan->steps;
    for (size_t s = s_begin; s < s_limit; ++s) {
        double t = (double) s / (double) fan->steps;
        double a = fan->a0 + fan->delta * t;
        float u = fan->u.start + (fan->u.end - fan->u.start) * (float) t;
        uint32_t r_idx = path_emit_vert_col(
                ctx, pt_polar(fan->center, fan->r, a), u, fan->v, fan->edge, fan->col);
        if (prev_rim != UINT32_MAX)
            path_emit_tri_oriented(ctx, fan->forward, fan->idx.center, prev_rim, r_idx);
        prev_rim = r_idx;
    }
    if (fan->idx.end != UINT32_MAX && prev_rim != UINT32_MAX)
        path_emit_tri_oriented(ctx, fan->forward, fan->idx.center, prev_rim, fan->idx.end);
}

// Projects vertex u along seg->dir at sharp corners so tiled textures keep
// exact 1:1 world scale and perpendicular alignment independent of segment
// length, while smooth curve chords retain continuous ribbon UVs.
static float path_seg_u(
        const struct path_extrude_ctx *ctx, const struct path_seg *seg,
        struct pt q, struct pt anchor, double u_base, bool sharp)
{
    if (!sharp) return (float) u_base;
    double u = u_base + pt_dot(pt_sub(q, anchor), seg->dir) / ctx->tile_len;
    return isfinite(u) ? (float) u : (float) u_base;
}

// True when CW quad (v0, v1, v2, v3) has a valid non-negative diagonal
// ((v0, v2) or (v1, v3)), matching path_extrude_emit_seg_quad().
static bool path_quad_valid(
        struct pt v0, struct pt v1, struct pt v2, struct pt v3)
{
    double a0 = pt_orient(v0, v1, v2);
    double a1 = pt_orient(v0, v2, v3);
    if (a0 >= 0.0 && a1 >= 0.0) return true;
    double b0 = pt_orient(v0, v1, v3);
    double b1 = pt_orient(v1, v2, v3);
    return b0 >= 0.0 && b1 >= 0.0;
}

static struct path_extrude_opts path_norm_opts(struct path_extrude_opts opts)
{
    if (!f64_is_pos(opts.miter_limit)) opts.miter_limit = 4.0;
    if (!f64_is_pos(opts.tol))
        opts.tol = locus_min(geom_default_tol, opts.width * 0.05);
    // Re-check because subnormal width * 0.05 can underflow to 0.0, which would
    // otherwise cause geom_arc_steps() to clamp to min_steps.
    if (!f64_is_pos(opts.tol)) opts.tol = geom_default_tol;
    if (!f64_is_pos(opts.tile_len)) opts.tile_len = opts.width;
    return opts;
}

// Maps stroke alignment into signed offsets along +n_left (left, v=0, edge=-1)
// and -n_left (right, v=1, edge=+1), plus centerline pivot (center.v, center.edge).
static void path_init_ctx(
        struct path_extrude_ctx *ctx, bool closed,
        struct path_extrude_opts opts, struct path_diag_ring diag_ring,
        struct mesh *out)
{
    *ctx = (struct path_extrude_ctx) {
        .out = out,
        .diag = opts.diag,
        .ring_map = diag_ring,
        .width = opts.width,
        .miter_limit = opts.miter_limit,
        .tol = opts.tol,
        .tile_len = opts.tile_len,
        .style = {
            .start = closed ? path_end_none : opts.start.style,
            .end = closed ? path_end_none : opts.end.style,
        },
        .join = opts.join,
        .cap = opts.cap,
        .flip_v = opts.flip_v,
    };

    switch (opts.align)
    {
    case path_align_left: {
        ctx->off.l = opts.width;
        ctx->off.r = 0.0;
        ctx->center.v = 1.0f;
        ctx->center.edge = +1.0f;
        break;
    }
    case path_align_right: {
        ctx->off.l = 0.0;
        ctx->off.r = -opts.width;
        ctx->center.v = 0.0f;
        ctx->center.edge = -1.0f;
        break;
    }
    case path_align_center:
    default: {
        ctx->off.l = 0.5 * opts.width;
        ctx->off.r = -0.5 * opts.width;
        ctx->center.v = 0.5f;
        ctx->center.edge = 0.0f;
        break;
    }
    }
}


// -----------------------------------------------------------------------------
// segment quad & taper-triangle emission
// -----------------------------------------------------------------------------

struct path_quad_vert
{
    uint32_t idx;
    struct pt p;
};

static void path_extrude_emit_quad_tris(
        struct path_extrude_ctx *ctx, const struct path_quad_vert q[4])
{
    double a0 = pt_orient(q[0].p, q[1].p, q[2].p);
    double a1 = pt_orient(q[0].p, q[2].p, q[3].p);
    if (a0 < 0.0 || a1 < 0.0) {
        double b0 = pt_orient(q[0].p, q[1].p, q[3].p);
        double b1 = pt_orient(q[1].p, q[2].p, q[3].p);
        if (b0 >= 0.0 && b1 >= 0.0) {
            path_emit_tri(ctx, q[0].idx, q[1].idx, q[3].idx);
            path_emit_tri(ctx, q[1].idx, q[2].idx, q[3].idx);
            return;
        }
    }
    path_emit_tri(ctx, q[0].idx, q[1].idx, q[2].idx);
    path_emit_tri(ctx, q[0].idx, q[2].idx, q[3].idx);
}

// Emits a triangle-tapered end using projective v/edge weights (q = 0 at the
// tip, q = q_base at the base) so mesh.frag evaluates exact radial v in [0..1]
// and edge AA at any zoom with zero subdivision or sawtooth artifacts.
// Center-aligned tapers split at base_m to match the adjacent split quad with
// zero T-junction.
static void path_extrude_emit_taper_tri(
        struct path_extrude_ctx *ctx, const struct path_seg *seg, bool tip_at_start)
{
    auto tip = tip_at_start ? &seg->start : &seg->end;
    auto base = tip_at_start ? &seg->end : &seg->start;

    double o = tip_at_start
        ? pt_orient(tip->p, base->l.p, base->r.p)
        : pt_orient(base->l.p, tip->p, base->r.p);
    if (o < 0.0) return;

    struct pt base_m = pt_mid(base->l.p, base->r.p);
    bool split = (ctx->off.l > 0.0 && ctx->off.r < 0.0) && (tip_at_start
        ? (pt_orient(tip->p, base->l.p, base_m) >= 0.0 && pt_orient(tip->p, base_m, base->r.p) >= 0.0)
        : (pt_orient(base->l.p, tip->p, base_m) >= 0.0 && pt_orient(base_m, tip->p, base->r.p) >= 0.0));
    if (!path_has_budget(ctx, split ? 4U : 3U)) return;

    float u_l = path_seg_u(ctx, seg, base->l.p, base->p, base->u, base->sharp);
    float u_r = path_seg_u(ctx, seg, base->r.p, base->p, base->u, base->sharp);
    float q_base = (float) base->w;

    uint32_t tip_v = path_emit_vert_col_q(
            ctx, tip->p, (float) tip->u, ctx->center.v, ctx->center.edge, 0.0f, tip->col);
    uint32_t vl = path_emit_vert_col_q(
            ctx, base->l.p, u_l, base->l.v, base->l.edge, q_base, base->col);
    uint32_t vr = path_emit_vert_col_q(
            ctx, base->r.p, u_r, base->r.v, base->r.edge, q_base, base->col);

    if (split) {
        uint32_t vm = path_emit_vert_col_q(
                ctx, base_m, 0.5f * (u_l + u_r), 0.5f * (base->l.v + base->r.v),
                0.5f * (base->l.edge + base->r.edge), q_base, base->col);
        if (tip_at_start) {
            path_emit_tri(ctx, tip_v, vl, vm);
            path_emit_tri(ctx, tip_v, vm, vr);
        }
        else {
            path_emit_tri(ctx, vl, tip_v, vm);
            path_emit_tri(ctx, vm, tip_v, vr);
        }
        return;
    }

    if (tip_at_start) path_emit_tri(ctx, tip_v, vl, vr);
    else              path_emit_tri(ctx, vl, tip_v, vr);
}

// Emits a segment quad (or projective triangle taper). For Center-aligned
// full quads, splits along the centerline (v = 0.5) so affine triangle
// interpolation never kinks v = 0.5 on sharp trapezoidal miters.
// See algos/paths.html.
static void path_extrude_emit_seg_quad(
        struct path_extrude_ctx *ctx, const struct path_seg *seg)
{
    auto s = &seg->start;
    auto e = &seg->end;

    if (s->w <= 0.0 && e->w <= 0.0) return;
    if (s->w <= 0.0) { path_extrude_emit_taper_tri(ctx, seg, true); return; }
    if (e->w <= 0.0) { path_extrude_emit_taper_tri(ctx, seg, false); return; }

    float u_sl = path_seg_u(ctx, seg, s->l.p, s->p, s->u, s->sharp);
    float u_sr = path_seg_u(ctx, seg, s->r.p, s->p, s->u, s->sharp);
    float u_el = path_seg_u(ctx, seg, e->l.p, e->p, e->u, e->sharp);
    float u_er = path_seg_u(ctx, seg, e->r.p, e->p, e->u, e->sharp);
    float q_s = (float) s->w;
    float q_e = (float) e->w;

    if (ctx->off.l > 0.0 && ctx->off.r < 0.0) {
        struct pt mid0 = pt_mid(s->l.p, s->r.p);
        struct pt mid1 = pt_mid(e->l.p, e->r.p);
        if (path_quad_valid(s->l.p, e->l.p, mid1, mid0) &&
            path_quad_valid(mid0, mid1, e->r.p, s->r.p))
        {
            if (!path_has_budget(ctx, 6)) return;
            float u_c0 = path_seg_u(ctx, seg, mid0, s->p, s->u, s->sharp);
            float u_c1 = path_seg_u(ctx, seg, mid1, e->p, e->u, e->sharp);
            float v_c0 = 0.5f * (s->l.v + s->r.v);
            float v_c1 = 0.5f * (e->l.v + e->r.v);
            float e_c0 = 0.5f * (s->l.edge + s->r.edge);
            float e_c1 = 0.5f * (e->l.edge + e->r.edge);
            uint32_t v0 = path_emit_vert_col_q(ctx, s->l.p, u_sl, s->l.v, s->l.edge, q_s, s->col);
            uint32_t v1 = path_emit_vert_col_q(ctx, e->l.p, u_el, e->l.v, e->l.edge, q_e, e->col);
            uint32_t c0 = path_emit_vert_col_q(ctx, mid0,   u_c0, v_c0,   e_c0,      q_s, s->col);
            uint32_t c1 = path_emit_vert_col_q(ctx, mid1,   u_c1, v_c1,   e_c1,      q_e, e->col);
            uint32_t v2 = path_emit_vert_col_q(ctx, e->r.p, u_er, e->r.v, e->r.edge, q_e, e->col);
            uint32_t v3 = path_emit_vert_col_q(ctx, s->r.p, u_sr, s->r.v, s->r.edge, q_s, s->col);
            path_extrude_emit_quad_tris(ctx, (const struct path_quad_vert[4]) {
                { v0, s->l.p }, { v1, e->l.p }, { c1, mid1 }, { c0, mid0 },
            });
            path_extrude_emit_quad_tris(ctx, (const struct path_quad_vert[4]) {
                { c0, mid0 }, { c1, mid1 }, { v2, e->r.p }, { v3, s->r.p },
            });
            return;
        }
    }

    if (!path_has_budget(ctx, 4)) return;
    uint32_t v0 = path_emit_vert_col_q(ctx, s->l.p, u_sl, s->l.v, s->l.edge, q_s, s->col);
    uint32_t v1 = path_emit_vert_col_q(ctx, e->l.p, u_el, e->l.v, e->l.edge, q_e, e->col);
    uint32_t v2 = path_emit_vert_col_q(ctx, e->r.p, u_er, e->r.v, e->r.edge, q_e, e->col);
    uint32_t v3 = path_emit_vert_col_q(ctx, s->r.p, u_sr, s->r.v, s->r.edge, q_s, s->col);
    path_extrude_emit_quad_tris(ctx, (const struct path_quad_vert[4]) {
        { v0, s->l.p }, { v1, e->l.p }, { v2, e->r.p }, { v3, s->r.p },
    });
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
        if (ctx->style.start == path_end_triangle || ctx->style.end == path_end_triangle)
            ctx->out->proj_v = true;
    }
}


// -----------------------------------------------------------------------------
// extrusion pipeline entry points
// -----------------------------------------------------------------------------

// Phase entry points implemented in path_prep.c, path_plan.c, and path_join.c.
static void path_extrude_dedup_pts(
        const struct pt *pts, size_t len, bool closed, double dup_eps,
        pt_arr *clean, path_u32_arr *src_ix);
static bool path_extrude_prepare_taper(
        pt_arr *clean, path_u32_arr *src_ix,
        struct path_extrude_opts opts, double dup_eps, path_attr_arr *attrs);
static bool path_extrude_build_segs(
        struct path_extrude_ctx *ctx,
        const struct pt *pts, const uint32_t *src_ix, size_t n, bool closed,
        const struct path_taper_attr *attrs, path_seg_arr *segs);
static void path_extrude_apply_square_caps(
        const struct path_extrude_ctx *ctx, struct path_seg *segs, size_t seg_len);
static void path_extrude_plan_inner(
        const struct path_extrude_ctx *ctx, struct path_seg *segs, size_t n, bool closed);
static void path_extrude_check_overlap(
        const struct path_extrude_ctx *ctx,
        const struct path_seg *segs, size_t n, bool closed);
static void path_extrude_single(struct path_extrude_ctx *ctx, struct pt p0);
static void path_extrude_emit_round_cap_end(
        struct path_extrude_ctx *ctx, const struct path_seg *seg, bool is_end);
static double path_extrude_join(
        const struct path_extrude_ctx *ctx,
        struct path_seg *segs, size_t prev_ix, size_t next_ix,
        struct pt p, double u_join, struct path_join_draw *draw);
static void path_join_emit_draw(
        struct path_extrude_ctx *ctx, const struct path_seg *segs,
        const struct path_join_draw *d);

// Ribbon extrusion pipeline shared by open paths and closed poly rings:
// deduplicate points, build unjoined segment quads with arc-length UVs, apply
// open-path end caps, resolve corner joins, and emit segment quad triangles.
// Rolls back out atomically on vertex-budget or non-finite overflow.
static void path_extrude_ring_append(
        const struct pt *pts, size_t len, bool closed,
        struct path_extrude_opts opts, struct path_diag_ring diag_ring,
        struct mesh *out)
{
    if (!out || !pts || !len || !f64_is_pos(opts.width)) return;
    if (!geom_pts_finite(pts, len)) return;

    opts = path_norm_opts(opts);
    double dup_eps = 1e-12 * locus_max(1.0, opts.width);

    locus_cleanup(arr_cleanup) pt_arr clean = {0};
    locus_cleanup(arr_cleanup) path_u32_arr src_ix = {0};
    path_u32_arr *src_ptr = opts.diag ? &src_ix : nullptr;
    path_extrude_dedup_pts(pts, len, closed, dup_eps, &clean, src_ptr);
    if (!clean.len) return;

    if (opts.diag) {
        size_t in_segs = closed ? len : (len > 1 ? len - 1 : 0);
        size_t need = diag_ring.off + in_segs;
        if (in_segs && opts.diag->seg_level.len < need)
            arr_resize(&opts.diag->seg_level, need);
    }

    size_t base_verts = out->verts.len;
    size_t base_elems = out->elems.len;

    struct path_extrude_ctx ctx = {0};
    path_init_ctx(&ctx, closed, opts, diag_ring, out);

    if (clean.len == 1) {
        if (!closed) path_extrude_single(&ctx, clean.v[0]);
        path_extrude_finish(&ctx, base_verts, base_elems);
        return;
    }

    locus_cleanup(arr_cleanup) path_attr_arr attrs = {0};
    if (ctx.style.start != path_end_none || ctx.style.end != path_end_none) {
        if (!path_extrude_prepare_taper(&clean, src_ptr, opts, dup_eps, &attrs))
            return;
    }

    locus_cleanup(arr_cleanup) path_seg_arr segs = {0};
    if (!path_extrude_build_segs(&ctx, clean.v, src_ptr ? src_ix.v : nullptr, clean.len, closed, attrs.v, &segs))
        return;

    if (!closed) path_extrude_apply_square_caps(&ctx, segs.v, segs.len);
    path_extrude_plan_inner(&ctx, segs.v, segs.len, closed);
    path_extrude_check_overlap(&ctx, segs.v, segs.len, closed);

    // Resolve joins sequentially to finalize segment corners and cumulative u,
    // then emit caps, segments, and joins strictly in arc-length order so
    // self-overlapping ribbons never bury later join wedges under earlier quads.
    locus_cleanup(arr_cleanup) path_join_draw_arr joins = {0};
    arr_resize(&joins, segs.len);

    double u_off = 0.0;
    for (size_t i = 1; i < segs.len && !ctx.overflow; ++i) {
        u_off += path_extrude_join(
                &ctx, segs.v, i - 1, i, segs.v[i].start.p, segs.v[i - 1].end.u,
                &joins.v[i - 1]);
        if (!isfinite(u_off)) { ctx.overflow = true; break; }
        segs.v[i].start.u += u_off;
        segs.v[i].end.u += u_off;
    }
    if (closed && segs.len >= 2 && !ctx.overflow) {
        (void) path_extrude_join(
                &ctx, segs.v, segs.len - 1, 0, segs.v[0].start.p,
                segs.v[segs.len - 1].end.u, &joins.v[segs.len - 1]);
    }

    if (!closed && !ctx.overflow)
        path_extrude_emit_round_cap_end(&ctx, &segs.v[0], false);

    for (size_t i = 0; i < segs.len && !ctx.overflow; ++i) {
        path_extrude_emit_seg_quad(&ctx, &segs.v[i]);
        if (!ctx.overflow) path_join_emit_draw(&ctx, segs.v, &joins.v[i]);
    }

    if (!closed && !ctx.overflow)
        path_extrude_emit_round_cap_end(&ctx, &segs.v[segs.len - 1], true);

    path_extrude_finish(&ctx, base_verts, base_elems);
}

void path_extrude(
        const struct path *path, struct path_extrude_opts opts, struct mesh *out)
{
    path_diag_reset(opts.diag);
    if (!out) return;
    mesh_clear(out);
    if (!path || !path->pts.len) return;
    struct path_diag_ring diag_ring = { .off = 0, .len = path->pts.len };
    path_extrude_ring_append(
            path->pts.v, path->pts.len, path->closed, opts, diag_ring, out);
}
