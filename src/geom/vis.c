/* vis.c
   Rémi Attab (remi.attab@gmail.com), 06 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Phase 2 angular-sweep visibility polygon builder in Y-down (+X right, +Y down)
// coordinates using an active AVL tree (utils/avlx.h), batch-by-ray event
// processing, and exact 128-bit ordering predicates.
// See algos/lighting.html (2. CPU 2D Angular-Sweep Visibility Polygons).


// -----------------------------------------------------------------------------
// segment builders
// -----------------------------------------------------------------------------

void vis_seg_add(vis_seg_arr *segs, struct pt a, struct pt b)
{
    if (!segs || !pt_finite(a) || !pt_finite(b) || pt_eq(a, b)) return;
    arr_push(segs, ((struct vis_seg) { .a = a, .b = b }));
}

void vis_seg_add_path(vis_seg_arr *segs, const struct path *path)
{
    if (!segs || !path || path->pts.len < 2) return;
    for (size_t i = 0; i + 1 < path->pts.len; ++i)
        vis_seg_add(segs, path->pts.v[i], path->pts.v[i + 1]);
    if (path->closed)
        vis_seg_add(segs, path->pts.v[path->pts.len - 1], path->pts.v[0]);
}

void vis_seg_add_poly(vis_seg_arr *segs, const struct poly *poly)
{
    if (!segs || !poly || !poly->rings.len) return;
    for (size_t r_idx = 0; r_idx < poly->rings.len; ++r_idx) {
        struct poly_ring r = geom_poly_ring(poly, (uint32_t) r_idx);
        if (r.len < 2) continue;
        for (uint32_t j = 0; j < r.len; ++j) {
            struct pt a = poly->verts.v[r.off + j];
            struct pt b = poly->verts.v[r.off + ((j + 1 == r.len) ? 0 : (j + 1))];
            vis_seg_add(segs, a, b);
        }
    }
}


// -----------------------------------------------------------------------------
// active tree comparator & ray intersection
// -----------------------------------------------------------------------------

static int vis_tree_cmp_vals(
        const struct vis_tree_val *a,
        const struct vis_tree_val *b,
        const struct vis_sweep_ctx *ctx)
{
    if (a->seg == b->seg) return 0;

    struct vis_seg_w sa = ctx->segs[a->seg];
    struct vis_seg_w sb = ctx->segs[b->seg];

    if (pt_eq(sa.a, sb.a)) {
        vis_f128 c = vis_orient128(sa.a, sa.b, sb.b);
        if (c > 0) return 1;
        if (c < 0) return -1;
        return (a->seg > b->seg) - (a->seg < b->seg);
    }

    vis_f128 num_a = vis_cross128(sa.a, sa.b);
    vis_f128 den_a = vis_cross_sub128(ctx->u, sa.b, sa.a);
    vis_f128 num_b = vis_cross128(sb.a, sb.b);
    vis_f128 den_b = vis_cross_sub128(ctx->u, sb.b, sb.a);

    // Defensive fallback if an endpoint split at u_min left a near-parallel sliver.
    if (den_a <= 0 || den_b <= 0) {
        vis_f128 uu = vis_dot128(ctx->u, ctx->u);
        vis_f128 ta = (den_a > 0) ? (num_a / den_a) : (vis_dot128(sa.a, ctx->u) / uu);
        vis_f128 tb = (den_b > 0) ? (num_b / den_b) : (vis_dot128(sb.a, ctx->u) / uu);
        if (ta < tb) return -1;
        if (ta > tb) return 1;
        return (a->seg > b->seg) - (a->seg < b->seg);
    }

    vis_f128 diff = num_a * den_b - num_b * den_a;
    if (diff < 0) return -1;
    if (diff > 0) return 1;
    return (a->seg > b->seg) - (a->seg < b->seg);
}

static struct pt vis_ray_hit(
        struct pt u, uint8_t ray_tag, struct vis_seg_w s, struct pt u_min)
{
    if (ray_tag == 0 && s.a_is_zero) return s.a;
    if (ray_tag == 2 && s.b_is_2pi) return s.b;
    if (ray_tag == 1) {
        int hu = vis_half(u, u_min);
        if (!s.a_is_zero && vis_half(s.a, u_min) == hu && vis_cross128(s.a, u) == 0)
            return s.a;
        if (!s.b_is_2pi && vis_half(s.b, u_min) == hu && vis_cross128(s.b, u) == 0)
            return s.b;
    }

    vis_f128 den = vis_cross_sub128(u, s.b, s.a);
    if (den <= 0) return s.a;

    vis_f128 alpha = vis_cross128(s.a, u) / den;
    if (alpha < 0) alpha = 0;
    if (alpha > 1) alpha = 1;

    double x0 = locus_min(s.a.x, s.b.x);
    double x1 = locus_max(s.a.x, s.b.x);
    double y0 = locus_min(s.a.y, s.b.y);
    double y1 = locus_max(s.a.y, s.b.y);

    vis_f128 dx = (vis_f128) s.b.x - (vis_f128) s.a.x;
    vis_f128 dy = (vis_f128) s.b.y - (vis_f128) s.a.y;
    return make_pt(
            locus_bound((double) ((vis_f128) s.a.x + alpha * dx), x0, x1),
            locus_bound((double) ((vis_f128) s.a.y + alpha * dy), y0, y1));
}


// -----------------------------------------------------------------------------
// angular event sorting & batch sweep
// -----------------------------------------------------------------------------

struct vis_ev
{
    struct pt v;
    uint32_t seg;
    uint8_t ray_tag; // 0 = u_min start, 1 = (0, 2pi), 2 = u_min end (2pi)
    bool is_end;
};
typedef arr(struct vis_ev) vis_ev_arr;

static int vis_cmp_ev(const void *pa, const void *pb, void *ctx)
{
    const struct vis_ev *a = pa;
    const struct vis_ev *b = pb;
    const struct pt *u_min = ctx;

    if (a->ray_tag != b->ray_tag) return (a->ray_tag < b->ray_tag) ? -1 : 1;
    if (a->ray_tag == 1) {
        int c = vis_cmp_ray(a->v, b->v, *u_min);
        if (c != 0) return c;
    }
    if (a->is_end != b->is_end) return a->is_end ? -1 : 1;
    return (a->seg > b->seg) - (a->seg < b->seg);
}

static inline bool vis_ev_same_ray(
        struct vis_ev a, struct vis_ev b, struct pt u_min)
{
    if (a.ray_tag != b.ray_tag) return false;
    if (a.ray_tag != 1) return true;
    return vis_cmp_ray(a.v, b.v, u_min) == 0;
}

static void vis_build_events(const vis_seg_w_arr *segs, vis_ev_arr *evs)
{
    arr_reserve(evs, segs->len * 2);
    for (uint32_t i = 0; i < (uint32_t) segs->len; ++i) {
        struct vis_seg_w s = segs->v[i];
        arr_push(evs, ((struct vis_ev) {
            .v = s.a, .seg = i, .ray_tag = s.a_is_zero ? 0 : 1, .is_end = false,
        }));
        arr_push(evs, ((struct vis_ev) {
            .v = s.b, .seg = i, .ray_tag = s.b_is_2pi ? 2 : 1, .is_end = true,
        }));
    }
}

static void vis_apply_batch(
        struct vis_tree *tree,
        vis_seg_w_arr *segs,
        const struct vis_ev *evs,
        size_t b0,
        size_t b1,
        struct pt ray_u)
{
    for (size_t k = b0; k < b1; ++k) {
        if (!evs[k].is_end) continue;
        uint32_t sid = evs[k].seg;
        vis_tree_erase(tree, segs->v[sid].node);
        segs->v[sid].node = vis_tree_nil;
    }

    struct vis_sweep_ctx ctx = { .segs = segs->v, .u = ray_u };
    for (size_t k = b0; k < b1; ++k) {
        if (evs[k].is_end) continue;
        uint32_t sid = evs[k].seg;
        struct vis_tree_val val = { .seg = sid };
        segs->v[sid].node = vis_tree_insert(tree, val, &ctx);
    }
}

static bool vis_emit_batch_verts(
        struct pt ray_u,
        uint8_t ray_tag,
        uint32_t w_prev,
        uint32_t w_next,
        const vis_seg_w_arr *segs,
        struct pt u_min,
        pt_arr *raw_pts)
{
    if (ray_tag == 0) {
        if (w_next == UINT32_MAX) return false;
        arr_push(raw_pts, vis_ray_hit(u_min, 0, segs->v[w_next], u_min));
        return true;
    }
    if (ray_tag == 2) {
        if (w_prev != UINT32_MAX)
            arr_push(raw_pts, vis_ray_hit(u_min, 2, segs->v[w_prev], u_min));
        return true;
    }
    if (w_prev != w_next) {
        if (w_prev != UINT32_MAX)
            arr_push(raw_pts, vis_ray_hit(ray_u, 1, segs->v[w_prev], u_min));
        if (w_next != UINT32_MAX)
            arr_push(raw_pts, vis_ray_hit(ray_u, 1, segs->v[w_next], u_min));
    }
    return true;
}

static bool vis_run_sweep(
        vis_seg_w_arr *segs,
        bool use_cone,
        struct pt u_min,
        struct pt u_max,
        pt_arr *raw_pts)
{
    if (!segs->len) return false;

    locus_cleanup(arr_cleanup) vis_ev_arr evs = {0};
    vis_build_events(segs, &evs);
    arr_sort_r(&evs, vis_cmp_ev, &u_min);

    locus_cleanup(vis_tree_free) struct vis_tree tree = {0};
    size_t idx = 0;
    while (idx < evs.len) {
        struct vis_ev e0 = evs.v[idx];
        if (use_cone &&
            (e0.ray_tag == 2 ||
             (e0.ray_tag == 1 && vis_cmp_ray(e0.v, u_max, u_min) >= 0))) {
            break;
        }

        size_t b1 = idx + 1;
        while (b1 < evs.len && vis_ev_same_ray(e0, evs.v[b1], u_min))
            b1++;

        uint32_t n_prev = vis_tree_first(&tree);
        uint32_t w_prev = n_prev ? vis_tree_cval(&tree, n_prev)->seg : UINT32_MAX;

        struct pt ray_u = (e0.ray_tag != 1) ? u_min : e0.v;
        vis_apply_batch(&tree, segs, evs.v, idx, b1, ray_u);

        uint32_t n_next = vis_tree_first(&tree);
        uint32_t w_next = n_next ? vis_tree_cval(&tree, n_next)->seg : UINT32_MAX;

        if (!vis_emit_batch_verts(
                ray_u, e0.ray_tag, w_prev, w_next, segs, u_min, raw_pts)) {
            return false;
        }
        idx = b1;
    }

    if (use_cone) {
        uint32_t n_end = vis_tree_first(&tree);
        if (!n_end) return false;
        uint32_t w_end = vis_tree_cval(&tree, n_end)->seg;
        arr_push(raw_pts, vis_ray_hit(u_max, 1, segs->v[w_end], u_min));
        arr_push(raw_pts, pt_nil());
    }
    return raw_pts->len >= 3;
}


// -----------------------------------------------------------------------------
// output ring simplification & entrypoint
// -----------------------------------------------------------------------------

static bool vis_pts_collinear_fwd(struct pt a, struct pt b, struct pt c)
{
    vis_f128 abx = (vis_f128) b.x - (vis_f128) a.x;
    vis_f128 aby = (vis_f128) b.y - (vis_f128) a.y;
    vis_f128 bcx = (vis_f128) c.x - (vis_f128) b.x;
    vis_f128 bcy = (vis_f128) c.y - (vis_f128) b.y;

    vis_f128 dot = abx * bcx + aby * bcy;
    if (dot <= 0) return false;

    vis_f128 cr = abx * bcy - aby * bcx;
    vis_f128 l2_ab = abx * abx + aby * aby;
    vis_f128 l2_bc = bcx * bcx + bcy * bcy;
    return cr * cr <= (vis_f128) 1e-24 * l2_ab * l2_bc;
}

static bool vis_pts_close(struct pt a, struct pt b, vis_f128 eps2)
{
    vis_f128 dx = (vis_f128) b.x - (vis_f128) a.x;
    vis_f128 dy = (vis_f128) b.y - (vis_f128) a.y;
    return (dx * dx + dy * dy) <= eps2;
}

static void vis_simplify_ring(pt_arr *pts)
{
    if (pts->len < 3) return;

    double max_coord = 0.0;
    for (size_t i = 0; i < pts->len; ++i) {
        max_coord = locus_max(max_coord, fabs(pts->v[i].x));
        max_coord = locus_max(max_coord, fabs(pts->v[i].y));
    }
    vis_f128 eps = (vis_f128) 1e-12 * (vis_f128) (max_coord > 0.0 ? max_coord : 1.0);
    vis_f128 eps2 = eps * eps;

    bool changed = true;
    while (changed && pts->len >= 3) {
        changed = false;
        size_t w = 0;
        for (size_t i = 0; i < pts->len; ++i) {
            if (w > 0 && vis_pts_close(pts->v[w - 1], pts->v[i], eps2)) {
                changed = true;
                continue;
            }
            pts->v[w++] = pts->v[i];
        }
        while (w >= 2 && vis_pts_close(pts->v[w - 1], pts->v[0], eps2)) {
            w--;
            changed = true;
        }
        pts->len = w;
        if (pts->len < 3) break;

        size_t n = pts->len;
        w = 1;
        for (size_t i = 1; i + 1 < n; ++i) {
            if (vis_pts_collinear_fwd(pts->v[w - 1], pts->v[i], pts->v[i + 1])) {
                changed = true;
                continue;
            }
            pts->v[w++] = pts->v[i];
        }
        pts->v[w++] = pts->v[n - 1];
        pts->len = w;

        if (pts->len >= 3 && vis_pts_collinear_fwd(pts->v[pts->len - 2], pts->v[pts->len - 1], pts->v[0])) {
            pts->len--;
            changed = true;
        }
        if (pts->len >= 3 && vis_pts_collinear_fwd(pts->v[pts->len - 1], pts->v[0], pts->v[1])) {
            arr_erase(pts, 0);
            changed = true;
        }
    }
}

static bool vis_finalize_poly(
        struct pt origin,
        struct vis_opts opts,
        bool use_cone,
        pt_arr *pts,
        struct poly *out)
{
    vis_simplify_ring(pts);
    if (pts->len < 3) {
        poly_clear(out);
        return use_cone && opts.spread < 1e-12;
    }

    bool clamp_bounds = vis_bbox_strict_contains(opts.bounds, origin);
    for (size_t i = 0; i < pts->len; ++i) {
        struct pt p = pt_add(origin, pts->v[i]);
        if (!pt_finite(p)) {
            poly_clear(out);
            return false;
        }
        if (clamp_bounds) {
            p.x = locus_bound(p.x, opts.bounds.x0, opts.bounds.x1);
            p.y = locus_bound(p.y, opts.bounds.y0, opts.bounds.y1);
        }
        pts->v[i] = p;
    }

    double area = geom_ring_area_stride(pts->v, sizeof(pts->v[0]), pts->len);
    if (!(area > 0.0)) {
        poly_clear(out);
        return use_cone && opts.spread < 1e-12;
    }

    poly_clear(out);
    poly_add_ring(out, pts->v, pts->len, poly_ring_outer);
    return true;
}

bool vis_poly(
        struct pt origin,
        const struct vis_seg *segs,
        size_t len,
        struct vis_opts opts,
        struct poly *out)
{
    if (!out) return false;
    poly_clear(out);

    bool use_cone = false;
    struct pt u_min = pt_nil(), u_max = pt_nil();
    if (!vis_validate_inputs(origin, segs, len, opts, &use_cone, &u_min, &u_max))
        return false;

    if (use_cone && opts.spread < 0.5 * M_PI && vis_cross128(u_min, u_max) <= 0)
        return true;

    locus_cleanup(arr_cleanup) vis_seg_w_arr work = {0};
    if (!vis_prepare_segments(origin, segs, len, opts, u_min, &work))
        return false;

    locus_cleanup(arr_cleanup) pt_arr raw_pts = {0};
    if (!vis_run_sweep(&work, use_cone, u_min, u_max, &raw_pts)) {
        return use_cone && opts.spread < 1e-12;
    }

    return vis_finalize_poly(origin, opts, use_cone, &raw_pts, out);
}
