/* path_join.c
   Rémi Attab (remi.attab@gmail.com), 20 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Phase 3 stroke end caps (single-point & round), 180-deg reversal rounds,
// inner-corner clamping & miter trimming, and miter/bevel/round join planning
// and emission.
//
// See algos/paths.html & algos/ribbon_uv.html.


// -----------------------------------------------------------------------------
// single-point & round caps
// -----------------------------------------------------------------------------

static void path_extrude_single(struct path_extrude_ctx *ctx, struct pt p0)
{
    if (ctx->style.start != path_end_none || ctx->style.end != path_end_none)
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

    struct pt center = pt_madd(p, norm, 0.5 * (ctx->off.l + ctx->off.r) * w_scale);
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

static void path_extrude_emit_round_cap_end(
        struct path_extrude_ctx *ctx, const struct path_seg *seg, bool is_end)
{
    enum path_end_style st = is_end ? ctx->style.end : ctx->style.start;
    if (st != path_end_none || ctx->cap != path_cap_round) return;
    auto e = is_end ? &seg->end : &seg->start;
    path_extrude_round_cap(
            ctx, e->p, seg->dir, seg->norm, (float) e->u, e->w, e->col, is_end);
}

// 180-deg hairpin reversal round fan: symmetric end cap when centered, or a
// semicircular fan around P on the active side when one-sided.
static void path_extrude_reversal_round(
        struct path_extrude_ctx *ctx,
        struct pt p, struct pt dir1, struct pt norm1, float u_join,
        double w_scale, struct rgba col)
{
    if (ctx->off.l > 0.0 && ctx->off.r < 0.0) {
        path_extrude_round_cap(ctx, p, dir1, norm1, u_join, w_scale, col, true);
        return;
    }

    double r = fabs(ctx->off.l > 0.0 ? ctx->off.l : ctx->off.r) * w_scale;
    if (r <= 0.0) return;

    size_t steps = geom_arc_steps(
            r, M_PI, ctx->tol, path_cap_min_steps, path_arc_max_steps);
    if (!path_has_budget(ctx, steps + 2)) return;

    bool is_left = (ctx->off.l > 0.0);
    float rim_v, rim_edge;
    path_rail_attrs(is_left, &rim_v, &rim_edge);
    struct pt start_dir = is_left ? norm1 : pt_scale(norm1, -1.0);
    double a0 = atan2(start_dir.y, start_dir.x);
    double delta = is_left ? M_PI : -M_PI;

    uint32_t c_idx = path_emit_vert_col(
            ctx, p, u_join, ctx->center.v, ctx->center.edge, col);
    float du = (float) ((0.5 * M_PI * r) / ctx->tile_len);
    if (!isfinite(du)) du = 0.0f;
    path_emit_arc_fan(ctx, &(struct path_arc_fan) {
        .center = p, .r = r, .a0 = a0, .delta = delta, .steps = steps,
        .forward = is_left, .u = { u_join - du, u_join + du },
        .v = rim_v, .edge = rim_edge, .col = col,
        .idx = { c_idx, UINT32_MAX, UINT32_MAX },
    });
}


// -----------------------------------------------------------------------------
// join inner clamping & outer emitters
// -----------------------------------------------------------------------------

static double path_join_outer_delta(struct pt n1, struct pt n2, bool left_outer)
{
    struct pt dir1 = left_outer ? n1 : pt_scale(n1, -1.0);
    struct pt dir2 = left_outer ? n2 : pt_scale(n2, -1.0);
    double a0 = atan2(dir1.y, dir1.x);
    double delta = atan2(dir2.y, dir2.x) - a0;
    if (left_outer && delta < 0.0) delta += 2.0 * M_PI;
    else if (!left_outer && delta > 0.0) delta -= 2.0 * M_PI;
    return delta;
}

static double path_join_du(const struct path_extrude_ctx *ctx, double outer_len)
{
    if (!f64_is_pos(ctx->tile_len) || !f64_is_pos(outer_len)) return 0.0;
    double du = outer_len / ctx->tile_len;
    return isfinite(du) ? du : 0.0;
}

// Emits the two interior connector wedges (m_in, out1, P) and (m_in, P, out2)
// shared by Round and Bevel joins when an inner miter m_in was placed. Splits
// each wedge at mid = pt_mid(m_in, out) to match the segment quad's centerline
// vertex (preventing 1px T-junction cracks), and carries each host segment's
// exact projected u gradient so sharp hairpins never stretch texture across cutouts.
static void path_join_emit_inner_wedges(
        struct path_extrude_ctx *ctx,
        const struct path_seg *prev, const struct path_seg *next,
        const struct path_join_draw *d,
        uint32_t o1_idx, uint32_t o2_idx)
{
    float out_v, out_edge;
    path_rail_attrs(d->out.left, &out_v, &out_edge);

    float u_a = (float) d->u_base;
    float u_b = (float) (d->u_base + d->du);
    float u_in1 = path_seg_u(ctx, prev, d->in.p, d->p, d->u_base, prev->end.sharp);
    float u_in2 = path_seg_u(ctx, next, d->in.p, d->p, d->u_base + d->du, next->start.sharp);

    struct pt mid1 = pt_mid(d->in.p, d->out.p1);
    struct pt mid2 = pt_mid(d->in.p, d->out.p2);
    float mv = 0.5f * (d->in.v + out_v);
    float me = 0.5f * (d->in.edge + out_edge);
    float u_m1 = 0.5f * (u_in1 + u_a);
    float u_m2 = 0.5f * (u_in2 + u_b);

    uint32_t mi1 = path_emit_vert_col(ctx, d->in.p, u_in1, d->in.v, d->in.edge, d->col);
    uint32_t md1 = path_emit_vert_col(ctx, mid1,    u_m1,  mv,      me,         d->col);
    uint32_t p1  = path_emit_vert_col(ctx, d->p,    u_a,   ctx->center.v, ctx->center.edge, d->col);
    uint32_t mi2 = path_emit_vert_col(ctx, d->in.p, u_in2, d->in.v, d->in.edge, d->col);
    uint32_t md2 = path_emit_vert_col(ctx, mid2,    u_m2,  mv,      me,         d->col);
    uint32_t p2  = path_emit_vert_col(ctx, d->p,    u_b,   ctx->center.v, ctx->center.edge, d->col);

    path_emit_tri_oriented(ctx, d->out.left, mi1, md1, p1);
    path_emit_tri_oriented(ctx, d->out.left, md1, o1_idx, p1);
    path_emit_tri_oriented(ctx, d->out.left, mi2, p2, md2);
    path_emit_tri_oriented(ctx, d->out.left, md2, p2, o2_idx);
}

struct path_join_base
{
    uint32_t p, o1, o2;
    float u_a, u_b;
    struct { float v, edge; } out;
};

static struct path_join_base path_join_emit_base(
        struct path_extrude_ctx *ctx,
        const struct path_seg *prev, const struct path_seg *next,
        const struct path_join_draw *d)
{
    struct path_join_base b = {
        .u_a = (float) d->u_base,
        .u_b = (float) (d->u_base + d->du),
    };
    float u_mid = (float) (d->u_base + 0.5 * d->du);
    path_rail_attrs(d->out.left, &b.out.v, &b.out.edge);

    b.p = path_emit_vert_col(ctx, d->p, u_mid, ctx->center.v, ctx->center.edge, d->col);
    b.o1 = path_emit_vert_col(ctx, d->out.p1, b.u_a, b.out.v, b.out.edge, d->col);
    b.o2 = path_emit_vert_col(ctx, d->out.p2, b.u_b, b.out.v, b.out.edge, d->col);

    if (!d->in.clamped && d->in.off != 0.0 && !pt_eq(d->in.p, d->p))
        path_join_emit_inner_wedges(ctx, prev, next, d, b.o1, b.o2);
    return b;
}

// Outer circular arc fan for round joins. Advances u forward across the outer
// arc by r_arc * |delta| / tile_len instead of stealing u from adjacent
// segments, keeping every straight segment at exact 1:1 unstretched scale with
// zero cross-rail shear. See algos/paths.html.
static void path_extrude_round_join(
        struct path_extrude_ctx *ctx,
        const struct path_seg *prev, const struct path_seg *next,
        const struct path_join_draw *d)
{
    double r_arc = fabs(d->out.off);
    if (r_arc <= 0.0) return;

    struct pt n1 = prev->norm, n2 = next->norm;
    struct pt dir1 = d->out.left ? n1 : pt_scale(n1, -1.0);
    double a0 = atan2(dir1.y, dir1.x);
    double delta = path_join_outer_delta(n1, n2, d->out.left);

    size_t min_steps = (fabs(delta) > 0.5 * M_PI) ? 2U : 1U;
    size_t steps = geom_arc_steps(
            r_arc, fabs(delta), ctx->tol, min_steps, path_arc_max_steps);
    if (!path_has_budget(ctx, steps + 9)) return;

    struct path_join_base b = path_join_emit_base(ctx, prev, next, d);
    path_emit_arc_fan(ctx, &(struct path_arc_fan) {
        .center = d->p, .r = r_arc, .a0 = a0, .delta = delta, .steps = steps,
        .forward = d->out.left, .u = { b.u_a, b.u_b },
        .v = b.out.v, .edge = b.out.edge, .col = d->col,
        .idx = { b.p, b.o1, b.o2 },
    });
}

static void path_seg_set_inner(
        struct path_seg *seg, bool is_prev, bool left_outer,
        struct pt pt, float v, float edge, double used)
{
    auto e = is_prev ? &seg->end : &seg->start;
    auto rail = left_outer ? &e->r : &e->l;
    rail->p = pt;
    rail->v = v;
    rail->edge = edge;
    rail->used = used;
}

// Resets adjacent inner rail endpoints to their full unjoined offsets so tight
// corners and short segments never pinch centered ribbons to half width (pulling
// v = 0.5 off the centerline) or collapse one-sided Left/Right segments to zero.
static void path_join_reset_inner(
        struct path_seg *prev, struct path_seg *next,
        struct pt p, double off_in, bool left_outer, struct pt *out_m_in)
{
    struct pt in1 = (off_in == 0.0) ? p : pt_madd(p, prev->norm, off_in);
    struct pt in2 = (off_in == 0.0) ? p : pt_madd(p, next->norm, off_in);
    float bv, be;
    path_rail_attrs(!left_outer, &bv, &be);
    path_seg_set_inner(prev, true, left_outer, in1, bv, be, 0.0);
    path_seg_set_inner(next, false, left_outer, in2, bv, be, 0.0);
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
    struct pt prev_start_out = left_outer ? prev->start.l.p : prev->start.r.p;
    struct pt next_end_out = left_outer ? next->end.l.p : next->end.r.p;
    if (pt_dot(pt_sub(m_out, prev_start_out), prev->dir) < 0.0 ||
        pt_dot(pt_sub(next_end_out, m_out), next->dir) < 0.0)
        return false;
    if (!path_pt_on_side(prev, m_out, p, !left_outer) ||
        !path_pt_on_side(next, m_out, p, !left_outer))
        return false;
    bool prev_ok = left_outer
        ? path_quad_valid(prev->start.l.p, m_out, prev->end.r.p, prev->start.r.p)
        : path_quad_valid(prev->start.l.p, prev->end.l.p, m_out, prev->start.r.p);
    bool next_ok = left_outer
        ? path_quad_valid(m_out, next->end.l.p, next->end.r.p, next->start.r.p)
        : path_quad_valid(next->start.l.p, next->end.l.p, next->end.r.p, m_out);
    return prev_ok && next_ok;
}

struct path_join_bisector
{
    struct pt m;
    double denom;
};

// When an outer miter succeeds but the shared inner miter exceeded one side's
// available rail length, trim each inner rail independently up to 99% of its
// remaining budget so sharp corners neither overshoot nor collapse to zero area.
static void path_join_trim_miter_inner(
        struct path_seg *prev, struct path_seg *next,
        struct pt p, struct path_join_bisector bis,
        double off_in, bool left_outer)
{
    if (bis.denom <= path_denom_eps || off_in == 0.0) return;

    struct pt delta = pt_scale(bis.m, off_in / bis.denom);
    if (!pt_finite(delta)) return;

    double d_back = -pt_dot(delta, prev->dir);
    double d_fwd = pt_dot(delta, next->dir);
    double avail_prev = prev->len - (left_outer ? prev->start.r.used : prev->start.l.used);
    double avail_next = next->len - (left_outer ? next->end.r.used : next->end.l.used);

    float bv, be;
    path_rail_attrs(!left_outer, &bv, &be);
    if (d_back > 0.0 && avail_prev > 0.0) {
        double back = fmin(d_back, 0.99 * avail_prev);
        struct pt in1 = pt_madd(pt_madd(p, prev->norm, off_in), prev->dir, -back);
        if (pt_finite(in1) && path_pt_on_side(prev, in1, p, left_outer) &&
            path_seg_inner_quad_ok(prev, true, left_outer, in1))
        {
            path_seg_set_inner(prev, true, left_outer, in1, bv, be, back);
        }
    }
    if (d_fwd > 0.0 && avail_next > 0.0) {
        double fwd = fmin(d_fwd, 0.99 * avail_next);
        struct pt in2 = pt_madd(pt_madd(p, next->norm, off_in), next->dir, fwd);
        if (pt_finite(in2) && path_pt_on_side(next, in2, p, left_outer) &&
            path_seg_inner_quad_ok(next, false, left_outer, in2))
        {
            path_seg_set_inner(next, false, left_outer, in2, bv, be, fwd);
        }
    }
}

struct path_join_rem
{
    double prev;
    double next;
};

static bool path_join_clip_inner_prop(
        const struct path_extrude_ctx *ctx,
        struct path_seg *prev, struct path_seg *next,
        struct path_join_bisector bis, struct path_join_rem rem,
        double scale_r, struct path_join_draw *draw, double *out_scale)
{
    bool left_outer = draw->out.left;
    for (int tries = 0; tries < 8; ++tries) {
        double s = (tries == 7) ? 0.0 : scale_r;
        struct pt cand_r = (s > 1e-6)
            ? pt_add(draw->p, pt_scale(bis.m, (draw->in.off * s) / bis.denom))
            : draw->p;
        if (!pt_finite(cand_r)) { scale_r *= 0.5; continue; }

        double rb = -pt_dot(pt_sub(cand_r, draw->p), prev->dir);
        double rf = pt_dot(pt_sub(cand_r, draw->p), next->dir);
        if (rb >= -1e-9 && rf >= -1e-9 &&
            rb <= rem.prev + 1e-9 && rf <= rem.next + 1e-9 &&
            path_seg_inner_quad_ok(prev, true, left_outer, cand_r) &&
            path_seg_inner_quad_ok(next, false, left_outer, cand_r))
        {
            float ve = ctx->center.v + (draw->in.v - ctx->center.v) * (float) s;
            float ee = ctx->center.edge + (draw->in.edge - ctx->center.edge) * (float) s;
            path_seg_set_inner(prev, true, left_outer, cand_r, ve, ee, fmax(0.0, rb));
            path_seg_set_inner(next, false, left_outer, cand_r, ve, ee, fmax(0.0, rf));
            draw->in.p = cand_r;
            draw->in.v = ve;
            draw->in.edge = ee;
            *out_scale = s;
            return true;
        }
        scale_r *= 0.5;
    }
    return false;
}

// Computes the inner miter corner into draw->in. On centered ribbons where the
// ideal inner miter exceeds either segment's symmetric rail budget, clips the
// shared inner corner proportionally with matching (v_eff, edge_eff).
static double path_join_clamp_inner(
        const struct path_extrude_ctx *ctx,
        struct path_seg *prev, struct path_seg *next,
        struct path_join_bisector bis, struct path_join_draw *draw)
{
    bool left_outer = draw->out.left;
    double off_in = draw->in.off;
    path_join_reset_inner(prev, next, draw->p, off_in, left_outer, &draw->in.p);
    path_rail_attrs(!left_outer, &draw->in.v, &draw->in.edge);
    draw->in.clamped = true;

    if (bis.denom <= path_denom_eps || off_in == 0.0) return 0.0;

    // Compute projection deltas before adding P so |P| >> |delta| cannot cancel,
    // then verify the rounded cand stays inside [0, avail] and on the inner side.
    struct pt delta = pt_scale(bis.m, off_in / bis.denom);
    struct pt cand = pt_add(draw->p, delta);
    if (!pt_finite(cand) || pt_eq(cand, draw->p)) return 0.0;

    double d_back = -pt_dot(delta, prev->dir);
    double d_fwd = pt_dot(delta, next->dir);
    struct pt actual = pt_sub(cand, draw->p);
    double act_back = -pt_dot(actual, prev->dir);
    double act_fwd = pt_dot(actual, next->dir);
    struct path_join_rem rem = {
        .prev = prev->len - (left_outer ? prev->start.r.used : prev->start.l.used),
        .next = next->len - (left_outer ? next->end.r.used : next->end.l.used),
    };
    double bud_prev = left_outer ? prev->end.r.budget : prev->end.l.budget;
    double bud_next = left_outer ? next->start.r.budget : next->start.l.budget;
    double avail_prev = fmin(rem.prev, bud_prev);
    double avail_next = fmin(rem.next, bud_next);
    bool full_ok =
        (d_back >= 0.0 && d_fwd >= 0.0 && d_back <= avail_prev && d_fwd <= avail_next) &&
        (act_back >= 0.0 && act_fwd >= 0.0 && act_back <= avail_prev && act_fwd <= avail_next) &&
        path_pt_on_side(prev, cand, draw->p, left_outer) &&
        path_pt_on_side(next, cand, draw->p, left_outer);
    if (full_ok &&
        path_seg_inner_quad_ok(prev, true, left_outer, cand) &&
        path_seg_inner_quad_ok(next, false, left_outer, cand))
    {
        path_seg_set_inner(prev, true, left_outer, cand, draw->in.v, draw->in.edge, act_back);
        path_seg_set_inner(next, false, left_outer, cand, draw->in.v, draw->in.edge, act_fwd);
        draw->in.p = cand;
        draw->in.clamped = false;
        return 1.0;
    }

    // Full inner miter did not fit: mark tight-inner over-limit before proportional clip.
    path_diag_mark(ctx, prev->src_seg, path_limit_over, path_limit_flag_tight_inner);
    path_diag_mark(ctx, next->src_seg, path_limit_over, path_limit_flag_tight_inner);

    double scale = 0.0;
    if (ctx->off.l > 0.0 && ctx->off.r < 0.0 && d_back > 1e-12) {
        double max_d = fmin(fmax(0.0, avail_prev), fmax(0.0, avail_next));
        double scale_r = full_ok ? 0.5 : locus_bound(max_d / d_back, 0.0, 1.0);
        if (path_join_clip_inner_prop(
                ctx, prev, next, bis, rem, scale_r, draw, &scale))
        {
            draw->in.clamped = false;
        }
    }
    return scale;
}

static void path_join_emit_bevel(
        struct path_extrude_ctx *ctx,
        const struct path_seg *prev, const struct path_seg *next,
        const struct path_join_draw *d)
{
    bool emit_wedges = (!d->in.clamped && d->in.off != 0.0 && !pt_eq(d->in.p, d->p));
    if (!path_has_budget(ctx, emit_wedges ? 9U : 3U)) return;

    struct path_join_base b = path_join_emit_base(ctx, prev, next, d);
    path_emit_tri_oriented(ctx, d->out.left, b.p, b.o1, b.o2);
}

static bool path_join_try_miter(
        const struct path_extrude_ctx *ctx,
        struct path_seg *prev, struct path_seg *next,
        struct pt p, struct path_join_bisector bis,
        double off_out, bool left_outer)
{
    if (bis.denom <= path_denom_eps || (1.0 / bis.denom) > ctx->miter_limit)
        return false;

    struct pt m_out = pt_madd(p, bis.m, off_out / bis.denom);
    if (!path_join_valid_outer_miter(prev, next, p, m_out, left_outer))
        return false;

    if ((1.0 / bis.denom) > 0.75 * ctx->miter_limit) {
        path_diag_mark(ctx, prev->src_seg, path_limit_warn, path_limit_flag_miter_limit);
        path_diag_mark(ctx, next->src_seg, path_limit_warn, path_limit_flag_miter_limit);
    }

    if (left_outer) {
        prev->end.l.p = m_out;
        next->start.l.p = m_out;
    }
    else {
        prev->end.r.p = m_out;
        next->start.r.p = m_out;
    }
    return true;
}

static double path_join_plan_outer(
        const struct path_extrude_ctx *ctx,
        struct path_seg *prev, struct path_seg *next,
        enum path_join eff_join, struct path_join_draw *draw)
{
    if (eff_join != path_join_bevel && eff_join != path_join_round) return 0.0;

    bool left_outer = draw->out.left;
    struct pt out1 = pt_madd(draw->p, prev->norm, draw->out.off);
    struct pt out2 = pt_madd(draw->p, next->norm, draw->out.off);

    if (!draw->in.clamped &&
        (!path_tri_nonneg(left_outer, draw->in.p, out1, draw->p) ||
         !path_tri_nonneg(left_outer, draw->in.p, draw->p, out2)))
    {
        path_join_reset_inner(prev, next, draw->p, draw->in.off, left_outer, &draw->in.p);
        draw->in.clamped = true;
    }

    if (eff_join == path_join_bevel) {
        if (!path_tri_nonneg(left_outer, draw->p, out1, out2)) return 0.0;
        draw->kind = path_join_draw_bevel;
        draw->du = path_join_du(ctx, pt_dist(out1, out2));
    }
    else {
        double r_arc = fabs(draw->out.off);
        if (r_arc <= 0.0) return 0.0;
        double delta = path_join_outer_delta(prev->norm, next->norm, left_outer);
        draw->kind = path_join_draw_round;
        draw->du = path_join_du(ctx, r_arc * fabs(delta));
    }

    draw->out.p1 = out1;
    draw->out.p2 = out2;
    return draw->du;
}

static void path_join_emit_draw(
        struct path_extrude_ctx *ctx, const struct path_seg *segs,
        const struct path_join_draw *d)
{
    if (d->kind == path_join_draw_none) return;
    const struct path_seg *prev = &segs[d->prev_ix];
    const struct path_seg *next = &segs[d->next_ix];

    if (d->kind == path_join_draw_reversal) {
        path_extrude_reversal_round(
                ctx, d->p, prev->dir, prev->norm,
                (float) d->u_base, d->w_scale, d->col);
    }
    else if (d->kind == path_join_draw_bevel) {
        path_join_emit_bevel(ctx, prev, next, d);
    }
    else if (d->kind == path_join_draw_round) {
        path_extrude_round_join(ctx, prev, next, d);
    }
}

// Resolves segment-to-segment corner join at P: adjusts adjacent quads' inner
// corners, records deferred bevel/round outer geometry for in-order emission,
// and prevents inner foldover. Returns the u advance consumed by the join.
// See algos/paths.html (2. Corner Joins (Miter, Bevel & Round) + Miter Limit).
static double path_extrude_join(
        const struct path_extrude_ctx *ctx,
        struct path_seg *segs, size_t prev_ix, size_t next_ix,
        struct pt p, double u_join, struct path_join_draw *draw)
{
    *draw = (struct path_join_draw) {0};
    struct path_seg *prev = &segs[prev_ix];
    struct path_seg *next = &segs[next_ix];

    double w_scale = next->start.w;
    if (w_scale <= 0.0) return 0.0;

    struct rgba col = next->start.col;
    double cross_t = pt_cross(prev->dir, next->dir);
    double dot_t = pt_dot(prev->dir, next->dir);

    // Nearly straight forward continuation: abutting quad edges are already flush.
    if (fabs(cross_t) <= path_collinear_eps && dot_t > 0.0) return 0.0;

    if (dot_t < path_sharp_cos) {
        prev->end.sharp = true;
        next->start.sharp = true;
    }

    if (dot_t <= -1.0 + path_collinear_eps) {
        path_diag_mark(ctx, prev->src_seg, path_limit_over, path_limit_flag_overlap);
        path_diag_mark(ctx, next->src_seg, path_limit_over, path_limit_flag_overlap);
        if (ctx->join == path_join_round) {
            *draw = (struct path_join_draw) {
                .kind = path_join_draw_reversal,
                .prev_ix = prev_ix, .next_ix = next_ix,
                .p = p, .u_base = u_join, .w_scale = w_scale, .col = col,
            };
        }
        return 0.0;
    }

    // Bisector m = normalize(n1 + n2); miter distance from P is off / dot(m, n1),
    // where 1 / denom = 1 / cos(bend/2) is the miter-to-half-width ratio.
    // In Y-down, cross_t > 0 turns right so the left side (+off_l) is outer.
    struct pt m = pt_norm(pt_add(prev->norm, next->norm));
    struct path_join_bisector bis = { .m = m, .denom = pt_dot(m, prev->norm) };
    bool left_outer = (cross_t > 0.0);
    double off_out = (left_outer ? ctx->off.l : ctx->off.r) * w_scale;
    double off_in = (left_outer ? ctx->off.r : ctx->off.l) * w_scale;

    *draw = (struct path_join_draw) {
        .prev_ix = prev_ix, .next_ix = next_ix,
        .p = p, .col = col, .u_base = u_join,
        .in = { .off = off_in },
        .out = { .off = off_out, .left = left_outer },
    };
    double inner_scale = path_join_clamp_inner(ctx, prev, next, bis, draw);
    if (off_out == 0.0) { *draw = (struct path_join_draw) {0}; return 0.0; }

    enum path_join eff_join = ctx->join;
    if (eff_join == path_join_miter) {
        // Reject miter on acute bends (> ~96 deg) whose short arms aggressively
        // clipped the inner rail: extending the outer spike across a collapsed
        // inner corner shears the connecting segment into a void.
        bool acute_clipped = (ctx->off.l > 0.0 && ctx->off.r < 0.0 &&
                              bis.denom > path_denom_eps && (1.0 / bis.denom) > 1.5 &&
                              (draw->in.clamped || inner_scale < 0.5));
        if (!acute_clipped &&
            path_join_try_miter(ctx, prev, next, p, bis, off_out, left_outer))
        {
            if (draw->in.clamped)
                path_join_trim_miter_inner(prev, next, p, bis, off_in, left_outer);
            *draw = (struct path_join_draw) {0};
            return 0.0;
        }
        path_diag_mark(ctx, prev->src_seg, path_limit_over, path_limit_flag_miter_limit);
        path_diag_mark(ctx, next->src_seg, path_limit_over, path_limit_flag_miter_limit);
        eff_join = path_join_bevel;
    }

    return path_join_plan_outer(ctx, prev, next, eff_join, draw);
}
