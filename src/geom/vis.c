/* vis.c
   Rémi Attab (remi.attab@gmail.com), 06 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Phase 2 angular-sweep visibility polygon builder in Y-down (+X right, +Y down)
// coordinates using an active AVL tree (utils/avlx.h), batch-by-ray event
// processing, and exact 113-bit ordering predicates.
//
// References:
// - Lee (1978), "Proximity and Reachability in the Plane"; Asano (1985),
//   "An efficient algorithm for finding the visibility polygon for a polygonal
//   region with holes", Trans. IEICE E68(9) (O(n log n) angular sweep).
//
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

static inline int vis_half128(struct pt u, vis_f128 vx, vis_f128 vy)
{
    vis_f128 c = (vis_f128) u.x * vy - (vis_f128) u.y * vx;
    if (c > 0) return 0;
    if (c < 0) return 1;
    vis_f128 d = (vis_f128) u.x * vx + (vis_f128) u.y * vy;
    return (d > 0) ? 0 : 1;
}

static inline int vis_cmp_turn(
        struct pt u,
        struct vis_seg_w sa,
        struct vis_seg_w sb,
        uint32_t ia,
        uint32_t ib,
        bool rev)
{
    vis_f128 ax = (vis_f128) sa.b.x - (vis_f128) sa.a.x;
    vis_f128 ay = (vis_f128) sa.b.y - (vis_f128) sa.a.y;
    vis_f128 bx = (vis_f128) sb.b.x - (vis_f128) sb.a.x;
    vis_f128 by = (vis_f128) sb.b.y - (vis_f128) sb.a.y;
    int ha = vis_half128(u, ax, ay);
    int hb = vis_half128(u, bx, by);
    int cmp = 0;
    if (ha != hb) cmp = (ha > hb) ? -1 : 1;
    else {
        vis_f128 c = ax * by - ay * bx;
        if (c > 0) cmp = 1;
        else if (c < 0) cmp = -1;
    }
    if (cmp != 0) return rev ? -cmp : cmp;
    return vis_cmp_u32(ia, ib);
}

// Compares active wall ray distances t_i = (A_i x (B_i - A_i)) / (u x (B_i - A_i))
// by cross-multiplying numerators and denominators in 113-bit precision.
// At u_min (at_umin) or on equal ray-distance ties (diff == 0), uses
// (B_a - A_a) x (B_b - A_b) to pick the edge bending closer to origin past ray u
// (algos/lighting.html, Sec. 2.3).
static int vis_tree_cmp_vals(
        const uint32_t *a,
        const uint32_t *b,
        const struct vis_sweep_ctx *ctx)
{
    uint32_t ia = *a;
    uint32_t ib = *b;
    if (ia == ib) return 0;

    struct vis_seg_w sa = ctx->segs[ia];
    struct vis_seg_w sb = ctx->segs[ib];
    if (!ctx->at_umin && pt_eq(sa.a, sb.a))
        return vis_cmp_turn(ctx->u, sa, sb, ia, ib, false);

    if (ctx->at_umin) {
        struct pt pa = sa.end_at_umin ? sa.b : sa.a;
        struct pt pb = sb.end_at_umin ? sb.b : sb.a;
        vis_f128 da = vis_dot128(ctx->u, pa);
        vis_f128 db = vis_dot128(ctx->u, pb);
        if (da < db) return -1;
        if (da > db) return 1;
        if (sa.end_at_umin != sb.end_at_umin)
            return sa.end_at_umin ? -1 : 1;
        return vis_cmp_turn(ctx->u, sa, sb, ia, ib, sa.end_at_umin);
    }

    vis_f128 num_a = vis_cross128(sa.a, sa.b);
    vis_f128 den_a = vis_cross_sub128(ctx->u, sa.b, sa.a);
    vis_f128 num_b = vis_cross128(sb.a, sb.b);
    vis_f128 den_b = vis_cross_sub128(ctx->u, sb.b, sb.a);

    // Defensive fallback if an endpoint near +u_min yielded den <= 0.
    if (den_a <= 0 || den_b <= 0) {
        vis_f128 uu = vis_dot128(ctx->u, ctx->u);
        vis_f128 ta = (den_a > 0) ? (num_a / den_a) : (vis_dot128(sa.a, ctx->u) / uu);
        vis_f128 tb = (den_b > 0) ? (num_b / den_b) : (vis_dot128(sb.a, ctx->u) / uu);
        if (ta < tb) return -1;
        if (ta > tb) return 1;
        return vis_cmp_turn(ctx->u, sa, sb, ia, ib, false);
    }

    vis_f128 diff = num_a * den_b - num_b * den_a;
    if (diff < 0) return -1;
    if (diff > 0) return 1;
    return vis_cmp_turn(ctx->u, sa, sb, ia, ib, false);
}

// Computes where ray u intersects segment s via alpha = (s.a x u) / (u x (s.b - s.a)),
// snapping exact endpoint rays directly to preserve shared corners (algos/lighting.html, Sec. 2.3).
static struct pt vis_ray_hit(struct pt u, uint8_t ray_tag, struct vis_seg_w s)
{
    if (ray_tag == 0 && s.a_is_zero && vis_cross128(u, s.a) == 0) return s.a;
    if (ray_tag == 2 && s.b_is_2pi && vis_cross128(u, s.b) == 0) return s.b;
    if (ray_tag == 1) {
        if (!s.a_is_zero && vis_dot128(s.a, u) > 0 && vis_cross128(s.a, u) == 0)
            return s.a;
        if (!s.b_is_2pi && vis_dot128(s.b, u) > 0 && vis_cross128(s.b, u) == 0)
            return s.b;
    }

    vis_f128 den = vis_cross_sub128(u, s.b, s.a);
    if (den <= 0) return s.a;
    return vis_lerp128_clamped(s.a, s.b, vis_cross128(s.a, u) / den);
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
    return vis_cmp_u32(a->seg, b->seg);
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
        struct pt ray_u,
        uint8_t ray_tag)
{
    for (size_t k = b0; k < b1; ++k) {
        if (!evs[k].is_end) continue;
        uint32_t sid = evs[k].seg;
        vis_tree_erase(tree, segs->v[sid].node);
        segs->v[sid].node = vis_tree_nil;
    }

    struct vis_sweep_ctx ctx = { .segs = segs->v, .u = ray_u, .at_umin = (ray_tag == 0) };
    for (size_t k = b0; k < b1; ++k) {
        if (evs[k].is_end) continue;
        uint32_t sid = evs[k].seg;
        segs->v[sid].node = vis_tree_insert(tree, sid, &ctx);
    }
}

static bool vis_emit_batch_verts(
        struct pt ray_u,
        uint8_t ray_tag,
        uint32_t w_prev,
        uint32_t w_next,
        const vis_seg_w_arr *segs,
        pt_arr *raw_pts)
{
    if (ray_tag == 0) {
        if (w_next == UINT32_MAX) return false;
        arr_push(raw_pts, vis_ray_hit(ray_u, 0, segs->v[w_next]));
        return true;
    }
    if (ray_tag == 2) {
        if (w_prev != UINT32_MAX)
            arr_push(raw_pts, vis_ray_hit(ray_u, 2, segs->v[w_prev]));
        return true;
    }
    if (w_prev != w_next) {
        if (w_prev != UINT32_MAX)
            arr_push(raw_pts, vis_ray_hit(ray_u, 1, segs->v[w_prev]));
        if (w_next != UINT32_MAX)
            arr_push(raw_pts, vis_ray_hit(ray_u, 1, segs->v[w_next]));
    }
    return true;
}

// Sweeps all angular batches CW from +u_min (Lee 1978; Asano 1985), updating
// the active tree for every collinear event before querying min(T) so shared
// corners never leak spikes. Cone sweeps stop at u_max and append origin (0,0)
// (algos/lighting.html, Sec. 2.2 & 2.4).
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
        uint32_t w_prev = n_prev ? *vis_tree_cval(&tree, n_prev) : UINT32_MAX;

        struct pt ray_u = (e0.ray_tag != 1) ? u_min : e0.v;
        vis_apply_batch(&tree, segs, evs.v, idx, b1, ray_u, e0.ray_tag);

        uint32_t n_next = vis_tree_first(&tree);
        uint32_t w_next = n_next ? *vis_tree_cval(&tree, n_next) : UINT32_MAX;

        if (!vis_emit_batch_verts(
                ray_u, e0.ray_tag, w_prev, w_next, segs, raw_pts)) {
            return false;
        }
        idx = b1;
    }

    if (use_cone) {
        uint32_t n_end = vis_tree_first(&tree);
        if (!n_end) return false;
        uint32_t w_end = *vis_tree_cval(&tree, n_end);
        arr_push(raw_pts, vis_ray_hit(u_max, 1, segs->v[w_end]));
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
    return cr * cr <= (vis_f128) vis_collinear_sin2_eps * l2_ab * l2_bc;
}

static bool vis_pts_close(struct pt a, struct pt b, vis_f128 eps2)
{
    vis_f128 dx = (vis_f128) b.x - (vis_f128) a.x;
    vis_f128 dy = (vis_f128) b.y - (vis_f128) a.y;
    return (dx * dx + dy * dy) <= eps2;
}

// Dropping intermediate vertex b in a -> b -> c must keep chord a -> c
// strictly CW around origin (never flipping across origin) and limit
// triangle-area perturbation relative to (origin, a, c) and (origin, a, b, c).
static bool vis_ring_preserves_star(
        struct pt origin, struct pt a, struct pt b, struct pt c)
{
    struct pt ar = pt_sub(a, origin);
    struct pt br = pt_sub(b, origin);
    struct pt cr = pt_sub(c, origin);
    vis_f128 area_ac = vis_cross128(ar, cr);
    if (area_ac <= 0) return false;

    vis_f128 dev = vis_orient128(ar, br, cr);
    if (dev < 0) dev = -dev;
    if (dev * 100 > area_ac) return false;

    vis_f128 sum = vis_cross128(ar, br) + vis_cross128(br, cr);
    return sum > 0 && dev * 100 <= sum;
}

static bool vis_ring_can_strip(
        struct pt origin, struct pt a, struct pt b, struct pt c)
{
    return vis_pts_collinear_fwd(a, b, c) && vis_ring_preserves_star(origin, a, b, c);
}

static bool vis_ring_can_dedup(
        struct pt origin, struct pt a, struct pt b, struct pt next, bool has_next)
{
    if (pt_eq(a, b)) return true;
    return has_next && vis_ring_preserves_star(origin, a, b, next);
}

static bool vis_ring_dedup_close(
        pt_arr *pts, vis_f128 eps2, bool *keep_apex, struct pt origin)
{
    if (pts->len < 2) return false;
    bool changed = false;
    bool apex_mode = *keep_apex;
    size_t end = apex_mode ? (pts->len - 1) : pts->len;
    struct pt apex = pts->v[pts->len - 1];

    size_t w = 0;
    for (size_t i = 0; i < end; ++i) {
        if (w > 0 && vis_pts_close(pts->v[w - 1], pts->v[i], eps2)) {
            bool has_next = !apex_mode || (i + 1 < end);
            struct pt next = (i + 1 < end) ? pts->v[i + 1] : pts->v[0];
            if (vis_ring_can_dedup(origin, pts->v[w - 1], pts->v[i], next, has_next)) {
                changed = true;
                continue;
            }
        }
        pts->v[w++] = pts->v[i];
    }

    if (apex_mode) {
        // Never collapse distinct cone-boundary ray hits onto apex by eps2: doing so
        // swings the adjacent wall edge onto origin and drops the covered cone wedge.
        while (w > 0 && pt_eq(pts->v[w - 1], apex)) {
            w--;
            changed = true;
        }
        pts->len = w;
        while (pts->len > 0 && pt_eq(pts->v[0], apex)) {
            arr_erase(pts, 0);
            changed = true;
        }
        // When both cone-boundary hits quantize onto the exact same non-origin
        // world vertex P, unwrap the zero-area P -> apex -> P pinch.
        if (pts->len >= 2 && pt_eq(pts->v[0], pts->v[pts->len - 1])) {
            *keep_apex = false;
            pts->len--;
            return true;
        }
        arr_push(pts, apex);
        return changed;
    }

    while (w >= 2 && vis_pts_close(pts->v[w - 1], pts->v[0], eps2)) {
        bool same = pt_eq(pts->v[w - 1], pts->v[0]);
        if (!same && !(w >= 3 && vis_ring_preserves_star(
                origin, pts->v[w - 2], pts->v[w - 1], pts->v[0]))) {
            break;
        }
        w--;
        changed = true;
    }
    pts->len = w;
    return changed;
}

static bool vis_ring_strip_collinear(pt_arr *pts, bool keep_apex, struct pt origin)
{
    if (pts->len < 3) return false;

    bool changed = false;
    size_t n = keep_apex ? (pts->len - 1) : pts->len;
    size_t w = 1;
    for (size_t i = 1; i + 1 < n; ++i) {
        if (vis_ring_can_strip(origin, pts->v[w - 1], pts->v[i], pts->v[i + 1])) {
            changed = true;
            continue;
        }
        pts->v[w++] = pts->v[i];
    }
    if (n > 1) pts->v[w++] = pts->v[n - 1];
    if (keep_apex) pts->v[w++] = pts->v[pts->len - 1];
    pts->len = w;

    if (keep_apex) return changed;

    if (pts->len >= 3 &&
        vis_ring_can_strip(origin, pts->v[pts->len - 2], pts->v[pts->len - 1], pts->v[0])) {
        pts->len--;
        changed = true;
    }
    if (pts->len >= 3 &&
        vis_ring_can_strip(origin, pts->v[pts->len - 1], pts->v[0], pts->v[1])) {
        arr_erase(pts, 0);
        changed = true;
    }
    return changed;
}

static void vis_simplify_ring(
        pt_arr *pts, double merge_eps, bool *keep_apex, struct pt origin)
{
    if (pts->len < 3) return;

    vis_f128 eps2 = 0;
    if (merge_eps > 0.0) {
        double max_coord = 0.0;
        for (size_t i = 0; i < pts->len; ++i) {
            max_coord = locus_max(max_coord, fabs(pts->v[i].x - origin.x));
            max_coord = locus_max(max_coord, fabs(pts->v[i].y - origin.y));
        }
        vis_f128 eps = (vis_f128) merge_eps * (vis_f128) (max_coord > 0.0 ? max_coord : 1.0);
        eps2 = eps * eps;
    }

    while (pts->len >= 3) {
        bool changed = vis_ring_dedup_close(pts, eps2, keep_apex, origin);
        if (pts->len < 3) break;
        changed |= vis_ring_strip_collinear(pts, *keep_apex, origin);
        if (!changed) break;
    }
}

static inline bool vis_tiny_cone(bool use_cone, struct vis_opts opts)
{
    return use_cone && opts.spread < vis_min_cone_spread;
}

static bool vis_finalize_poly(
        struct pt origin,
        struct vis_opts opts,
        bool use_cone,
        pt_arr *pts,
        struct poly *out)
{
    bool apex_open = use_cone;
    vis_simplify_ring(pts, vis_ring_merge_eps, &apex_open, pt_nil());
    if (pts->len < 3) {
        poly_clear(out);
        return vis_tiny_cone(use_cone, opts);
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

    // Re-dedup exact world duplicates and boundary-collinear points introduced by
    // adding large origins (e.g. 1e9) or clamping onto opts.bounds, preserving
    // the spotlight cone apex at origin so 180-degree cones never drift off origin.
    // If world-space quantization collapses the polygon to zero representable
    // area, return true with an empty output polygon (same contract as tiny cones).
    vis_simplify_ring(pts, 0.0, &apex_open, origin);
    if (pts->len < 3) {
        poly_clear(out);
        return true;
    }

    double area = geom_ring_area_stride(pts->v, sizeof(pts->v[0]), pts->len);
    if (!(area > 0.0)) {
        poly_clear(out);
        return true;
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

    if (vis_tiny_cone(use_cone, opts) ||
        (use_cone && opts.spread < 0.5 * M_PI && vis_cross128(u_min, u_max) <= 0)) {
        return true;
    }

    locus_cleanup(arr_cleanup) vis_seg_w_arr work = {0};
    if (!vis_prepare_segments(origin, segs, len, opts, u_min, &work))
        return false;

    locus_cleanup(arr_cleanup) pt_arr raw_pts = {0};
    if (!vis_run_sweep(&work, use_cone, u_min, u_max, &raw_pts))
        return vis_tiny_cone(use_cone, opts);

    return vis_finalize_poly(origin, opts, use_cone, &raw_pts, out);
}
