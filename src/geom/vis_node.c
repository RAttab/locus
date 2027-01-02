/* vis_node.c
   Rémi Attab (remi.attab@gmail.com), 07 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Phase 1b iterative segment noding and hot-point Iterated Snap Rounding for
// CPU 2D visibility polygons: X-sweep crossing collection, scale-binade spatial
// hashing of canonical hot-point representatives, segment/split remapping,
// hot-pixel splitting, and top-level preparation driver.
//
// References:
// - Hobby (1999), "Practical Segment Intersection with Finite Precision Output",
//   CGTA 13(4); Halperin & Packer (2002), "Iterated Snap Rounding", CGTA 23(2).
//
// See algos/lighting.html (2.2 Phase 1 — Input Normalization, Enclosure & Noding).


// -----------------------------------------------------------------------------
// noding constants & hot-point structures
// -----------------------------------------------------------------------------

constexpr size_t vis_max_split_budget = 1u << 18;
constexpr size_t vis_max_node_passes = 32;
constexpr double vis_node_snap_eps = 0x1p-51;        // ~2 ULPs hot-pixel hit half-width
constexpr double vis_node_cluster_eps = 0x1p-49;     // ~8 ULPs = 4 * snap_eps cluster radius

struct vis_hot_pt
{
    struct pt p;
    uint32_t rep;
    uint8_t prio;
};
typedef arr(struct vis_hot_pt) vis_hot_arr;

struct vis_rep_grid
{
    pt_arr reps;
    arr(uint32_t) heads;
    arr(uint32_t) next;
    size_t mask;
};


// -----------------------------------------------------------------------------
// hot-point snap rounding & iterative noding
// -----------------------------------------------------------------------------

static int vis_cmp_pt_lex(const void *pa, const void *pb)
{
    return geom_cmp_pt(*(const struct pt *) pa, *(const struct pt *) pb);
}

static inline double vis_pt_snap_r(struct pt h)
{
    double s = vis_pt_scale(h);
    return (s < 0x1p-959) ? 0.0 : vis_node_snap_eps * s;
}

static inline double vis_seg_snap_bound_r(struct vis_seg_w s)
{
    return 2.0 * vis_node_snap_eps * vis_pt_max_coord(s.a, s.b);
}

static int vis_cmp_seg_snap_x(const void *pa, const void *pb, void *ctx)
{
    uint32_t ia = *(const uint32_t *) pa;
    uint32_t ib = *(const uint32_t *) pb;
    const struct vis_seg_w *segs = ctx;
    double xa = locus_min(segs[ia].a.x, segs[ia].b.x) - vis_seg_snap_bound_r(segs[ia]);
    double xb = locus_min(segs[ib].a.x, segs[ib].b.x) - vis_seg_snap_bound_r(segs[ib]);
    if (xa != xb) return (xa < xb) ? -1 : 1;
    return vis_cmp_u32(ia, ib);
}

static bool vis_seg_hits_hot_pt(struct vis_seg_w s, struct pt h, double r)
{
    if (pt_eq(h, s.a) || pt_eq(h, s.b)) return false;

    if (r <= 0.0) return false;
    if (h.x < locus_min(s.a.x, s.b.x) - r || h.x > locus_max(s.a.x, s.b.x) + r ||
        h.y < locus_min(s.a.y, s.b.y) - r || h.y > locus_max(s.a.y, s.b.y) + r) {
        return false;
    }

    double dx_d = s.b.x - s.a.x;
    double dy_d = s.b.y - s.a.y;
    double hx_d = h.x - s.a.x;
    double hy_d = h.y - s.a.y;
    double c_d = fabs(hx_d * dy_d - hy_d * dx_d);
    double bound_d = r * (fabs(dx_d) + fabs(dy_d));
    double err_c = 16.0 * DBL_EPSILON * (fabs(hx_d * dy_d) + fabs(hy_d * dx_d) + bound_d);
    if (isfinite(err_c) && err_c >= 0x1p-960 && c_d > bound_d + err_c)
        return false;

    vis_f128 dx = (vis_f128) s.b.x - (vis_f128) s.a.x;
    vis_f128 dy = (vis_f128) s.b.y - (vis_f128) s.a.y;
    vis_f128 hx = (vis_f128) h.x - (vis_f128) s.a.x;
    vis_f128 hy = (vis_f128) h.y - (vis_f128) s.a.y;
    vis_f128 dot_a = hx * dx + hy * dy;
    vis_f128 dot_b = ((vis_f128) s.b.x - (vis_f128) h.x) * dx +
                     ((vis_f128) s.b.y - (vis_f128) h.y) * dy;
    if (dot_a <= 0 || dot_b <= 0) return false;

    vis_f128 c = hx * dy - hy * dx;
    if (c < 0) c = -c;
    vis_f128 adx = (dx < 0) ? -dx : dx;
    vis_f128 ady = (dy < 0) ? -dy : dy;
    if (!(c < (vis_f128) r * (adx + ady))) return false;
    return vis_split_preserves_origin(s.a, s.b, h);
}

static bool vis_collect_pass_splits(
        const vis_seg_w_arr *segs,
        size_t split_budget,
        size_t total_splits,
        vis_split_arr *splits)
{
    locus_cleanup(arr_cleanup) arr(uint32_t) order = {0};
    arr_reserve(&order, segs->len);
    for (uint32_t i = 0; i < (uint32_t) segs->len; ++i)
        arr_push(&order, i);
    arr_sort_r(&order, vis_cmp_seg_min_x, segs->v);

    for (size_t ii = 0; ii < order.len; ++ii) {
        uint32_t i = order.v[ii];
        struct pt ai = segs->v[i].a, bi = segs->v[i].b;
        double max_xi = locus_max(ai.x, bi.x);
        double min_yi = locus_min(ai.y, bi.y);
        double max_yi = locus_max(ai.y, bi.y);

        for (size_t jj = ii + 1; jj < order.len; ++jj) {
            uint32_t j = order.v[jj];
            struct pt aj = segs->v[j].a, bj = segs->v[j].b;
            if (locus_min(aj.x, bj.x) > max_xi) break;
            if (max_yi < locus_min(aj.y, bj.y) || locus_max(aj.y, bj.y) < min_yi)
                continue;

            vis_cross_pair(segs->v, i, j, splits);
            if (total_splits + splits->len > split_budget) return false;
        }
    }
    return true;
}

static inline int vis_pt_binade(struct pt p)
{
    double s = vis_pt_scale(p);
    return (s < 0x1p-960) ? INT_MIN : ilogb(s);
}

static inline double vis_binade_cell(int b)
{
    return (b == INT_MIN) ? 0.0 : ldexp(1.0, b - 47);
}

static inline uint64_t vis_hash_cell(int b, int64_t ix, int64_t iy)
{
    uint64_t h = hash_u64((uint64_t) (uint32_t) b);
    h = hash_u64(h ^ (uint64_t) ix);
    return hash_u64(h ^ (uint64_t) iy);
}

static void vis_rep_grid_free(struct vis_rep_grid *g)
{
    arr_free(&g->reps);
    arr_free(&g->heads);
    arr_free(&g->next);
    g->mask = 0;
}

static void vis_rep_grid_init(struct vis_rep_grid *g, size_t expected)
{
    size_t want = locus_max((size_t) 16, expected * 2);
    size_t cap = stdc_bit_ceil(want);
    arr_resize(&g->heads, cap);
    arr_reserve(&g->reps, expected);
    arr_reserve(&g->next, expected);
    g->mask = cap - 1;
}

static void vis_grid_search_bucket(
        const struct vis_rep_grid *g,
        struct pt p,
        double sp,
        uint64_t slot,
        vis_f128 *best_d2,
        uint32_t *best_rep)
{
    for (uint32_t cur = g->heads.v[slot]; cur; cur = g->next.v[cur - 1]) {
        uint32_t rid = cur - 1;
        struct pt r = g->reps.v[rid];
        double smax = fmax(sp, vis_pt_scale(r));
        double rad_d = (smax < 0x1p-959) ? 0.0 : vis_node_cluster_eps * smax;
        double rx_d = fabs(p.x - r.x);
        double ry_d = fabs(p.y - r.y);
        double tol_d = 4.0 * DBL_EPSILON * (rx_d + ry_d + rad_d);
        if (isfinite(tol_d) && (rx_d + ry_d) >= 0x1p-960 &&
            (rx_d > rad_d + tol_d || ry_d > rad_d + tol_d)) {
            continue;
        }

        vis_f128 rad = (smax < 0x1p-959)
            ? 0
            : (vis_f128) vis_node_cluster_eps * (vis_f128) smax;
        vis_f128 rx = (vis_f128) p.x - (vis_f128) r.x;
        vis_f128 ry = (vis_f128) p.y - (vis_f128) r.y;
        vis_f128 d2 = rx * rx + ry * ry;
        if (d2 <= rad * rad && (d2 < *best_d2 || (d2 == *best_d2 && rid < *best_rep))) {
            *best_d2 = d2;
            *best_rep = rid;
        }
    }
}

static void vis_grid_search_binade(
        const struct vis_rep_grid *g,
        struct pt p,
        int b,
        vis_f128 *best_d2,
        uint32_t *best_rep)
{
    double sp = vis_pt_scale(p);
    if (b == INT_MIN) {
        uint64_t slot = vis_hash_cell(INT_MIN, 0, 0) & g->mask;
        vis_grid_search_bucket(g, p, sp, slot, best_d2, best_rep);
        return;
    }

    double cell = vis_binade_cell(b);
    int64_t ix0 = (int64_t) floor(p.x / cell);
    int64_t iy0 = (int64_t) floor(p.y / cell);
    for (int dx = -1; dx <= 1; ++dx) {
        for (int dy = -1; dy <= 1; ++dy) {
            uint64_t slot = vis_hash_cell(b, ix0 + dx, iy0 + dy) & g->mask;
            vis_grid_search_bucket(g, p, sp, slot, best_d2, best_rep);
        }
    }
}

static uint32_t vis_rep_grid_find(const struct vis_rep_grid *g, struct pt p)
{
    int b = vis_pt_binade(p);
    vis_f128 best_d2 = (vis_f128) INFINITY;
    uint32_t best_rep = UINT32_MAX;
    vis_grid_search_binade(g, p, b, &best_d2, &best_rep);
    if (b == INT_MIN) return best_rep;

    double s = vis_pt_scale(p);
    double lo = ldexp(1.0, b);
    double hi = ldexp(1.0, b + 1);
    if (b > -960 && s <= lo * (1.0 + 4.0 * vis_node_cluster_eps))
        vis_grid_search_binade(g, p, b - 1, &best_d2, &best_rep);
    if (s >= hi * (1.0 - 4.0 * vis_node_cluster_eps))
        vis_grid_search_binade(g, p, b + 1, &best_d2, &best_rep);
    return best_rep;
}

static uint32_t vis_rep_grid_insert(struct vis_rep_grid *g, struct pt p)
{
    uint32_t id = (uint32_t) g->reps.len;
    arr_push(&g->reps, p);

    int b = vis_pt_binade(p);
    int64_t ix = 0, iy = 0;
    if (b != INT_MIN) {
        double cell = vis_binade_cell(b);
        ix = (int64_t) floor(p.x / cell);
        iy = (int64_t) floor(p.y / cell);
    }
    uint64_t slot = vis_hash_cell(b, ix, iy) & g->mask;
    arr_push(&g->next, g->heads.v[slot]);
    g->heads.v[slot] = id + 1;
    return id;
}

static int vis_cmp_hot_lex(const void *pa, const void *pb)
{
    const struct vis_hot_pt *a = pa;
    const struct vis_hot_pt *b = pb;
    int c = geom_cmp_pt(a->p, b->p);
    if (c != 0) return c;
    return (b->prio > a->prio) - (b->prio < a->prio);
}

static int vis_cmp_hot_order(const void *pa, const void *pb, void *ctx)
{
    uint32_t ia = *(const uint32_t *) pa;
    uint32_t ib = *(const uint32_t *) pb;
    const struct vis_hot_pt *hot = ctx;
    if (hot[ia].prio != hot[ib].prio)
        return (hot[ib].prio > hot[ia].prio) - (hot[ib].prio < hot[ia].prio);
    return vis_cmp_u32(ia, ib);
}

static uint32_t vis_hot_lookup(const vis_hot_arr *hot, struct pt p)
{
    size_t lo = 0, hi = hot->len;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int c = geom_cmp_pt(hot->v[mid].p, p);
        if (c == 0) return hot->v[mid].rep;
        if (c < 0) lo = mid + 1;
        else hi = mid;
    }
    assert(false);
    return UINT32_MAX;
}

static inline uint8_t vis_hot_end_prio(
        struct vis_seg_w s, bool is_a, bool keep_orient)
{
    if (!keep_orient) return 1;
    bool anchored = is_a
        ? (s.a_is_zero && !s.end_at_umin)
        : (s.b_is_2pi || s.end_at_umin);
    return anchored ? 2 : 1;
}

// Clusters all segment endpoints and raw intersection points into pairwise
// disjoint canonical representatives separated by > vis_node_cluster_eps * scale
// so nearby floating-point intersections unify instead of drifting across passes.
static void vis_cluster_hot_pts(
        const vis_seg_w_arr *segs,
        const vis_split_arr *splits,
        bool keep_orient,
        vis_hot_arr *hot,
        pt_arr *reps)
{
    arr_clear(hot);
    arr_reserve(hot, segs->len * 2 + splits->len);
    for (size_t i = 0; i < segs->len; ++i) {
        struct vis_seg_w s = segs->v[i];
        arr_push(hot, ((struct vis_hot_pt) { .p = s.a, .prio = vis_hot_end_prio(s, true, keep_orient) }));
        arr_push(hot, ((struct vis_hot_pt) { .p = s.b, .prio = vis_hot_end_prio(s, false, keep_orient) }));
    }
    for (size_t k = 0; k < splits->len; ++k)
        arr_push(hot, ((struct vis_hot_pt) { .p = splits->v[k].p, .prio = 0 }));

    arr_sort(hot, vis_cmp_hot_lex);
    size_t write = 0;
    for (size_t i = 0; i < hot->len; ++i) {
        if (write > 0 && pt_eq(hot->v[write - 1].p, hot->v[i].p)) continue;
        hot->v[write++] = hot->v[i];
    }
    hot->len = write;

    locus_cleanup(arr_cleanup) arr(uint32_t) order = {0};
    arr_reserve(&order, hot->len);
    for (uint32_t i = 0; i < (uint32_t) hot->len; ++i)
        arr_push(&order, i);
    arr_sort_r(&order, vis_cmp_hot_order, hot->v);

    locus_cleanup(vis_rep_grid_free) struct vis_rep_grid grid = {0};
    vis_rep_grid_init(&grid, hot->len);
    for (size_t oi = 0; oi < order.len; ++oi) {
        uint32_t idx = order.v[oi];
        uint32_t rep = vis_rep_grid_find(&grid, hot->v[idx].p);
        if (rep == UINT32_MAX) rep = vis_rep_grid_insert(&grid, hot->v[idx].p);
        hot->v[idx].rep = rep;
    }

    arr_clear(reps);
    arr_append(reps, grid.reps.v, grid.reps.len);
}

static int vis_cmp_split_pt_seg(const void *pa, const void *pb)
{
    const struct vis_split *a = pa;
    const struct vis_split *b = pb;
    int c = geom_cmp_pt(a->p, b->p);
    return c ? c : vis_cmp_u32(a->seg, b->seg);
}

static inline bool vis_split_has_seg(
        const struct vis_split *splits, size_t lo, size_t hi, uint32_t seg)
{
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (splits[mid].seg == seg) return true;
        if (splits[mid].seg < seg) lo = mid + 1;
        else hi = mid;
    }
    return false;
}

// Restores +u_min boundary flags on segments attached to a +u_min cut cluster
// when a short stub collapsed or an endpoint snapped across rotated +u_min.
static void vis_propagate_umin_flags(
        struct pt u_min,
        const uint32_t *seg_ra,
        const uint32_t *seg_rb,
        const uint8_t *rep_umin,
        vis_seg_w_arr *snapped,
        bool *changed)
{
    for (size_t i = 0; i < snapped->len; ++i) {
        struct vis_seg_w *s = &snapped->v[i];
        if (s->end_at_umin) continue;
        uint8_t ua = rep_umin[seg_ra[i]];
        uint8_t ub = rep_umin[seg_rb[i]];
        if (!s->a_is_zero && !s->b_is_2pi && (ua & 1) &&
            vis_cross128(u_min, s->b) > 0) {
            s->a_is_zero = true;
            *changed = true;
        }
        if (!s->b_is_2pi && !s->a_is_zero && (ub & 2) &&
            vis_cross128(u_min, s->a) < 0) {
            s->b_is_2pi = true;
            *changed = true;
        }
    }
}

struct vis_snap_ctx
{
    struct pt u_min;
    bool keep_orient;
    const vis_seg_w_arr *segs;
    vis_seg_w_arr *snapped;
    vis_split_arr *splits;
    bool *changed;
};

static void vis_remap_segs_and_splits(
        const struct vis_snap_ctx *ctx, const vis_hot_arr *hot, const pt_arr *reps)
{
    locus_cleanup(arr_cleanup) arr(uint32_t) seg_map = {0};
    locus_cleanup(arr_cleanup) arr(uint32_t) seg_ra = {0};
    locus_cleanup(arr_cleanup) arr(uint32_t) seg_rb = {0};
    locus_cleanup(arr_cleanup) arr(uint8_t) rep_umin = {0};
    arr_reserve(&seg_map, ctx->segs->len);
    arr_clear(ctx->snapped);
    arr_reserve(ctx->snapped, ctx->segs->len);
    if (ctx->keep_orient) {
        arr_reserve(&seg_ra, ctx->segs->len);
        arr_reserve(&seg_rb, ctx->segs->len);
        arr_resize(&rep_umin, reps->len);
    }

    for (size_t i = 0; i < ctx->segs->len; ++i) {
        struct vis_seg_w s = ctx->segs->v[i];
        uint32_t ra_id = vis_hot_lookup(hot, s.a);
        uint32_t rb_id = vis_hot_lookup(hot, s.b);
        struct pt ra = reps->v[ra_id];
        struct pt rb = reps->v[rb_id];
        if (!pt_eq(ra, s.a) || !pt_eq(rb, s.b)) *ctx->changed = true;
        if (ctx->keep_orient) {
            if (s.a_is_zero && !s.end_at_umin) rep_umin.v[ra_id] |= 1;
            if (s.b_is_2pi) rep_umin.v[rb_id] |= 2;
            if (s.end_at_umin && (ra_id == rb_id || vis_cross128(ctx->u_min, rb) <= 0)) {
                rep_umin.v[rb_id] |= 1;
                *ctx->changed = true;
                arr_push(&seg_map, UINT32_MAX);
                continue;
            }
        }
        if (pt_eq(ra, rb)) {
            arr_push(&seg_map, UINT32_MAX);
            continue;
        }
        s.a = ra;
        s.b = rb;
        arr_push(&seg_map, (uint32_t) ctx->snapped->len);
        arr_push(ctx->snapped, s);
        if (ctx->keep_orient) {
            arr_push(&seg_ra, ra_id);
            arr_push(&seg_rb, rb_id);
        }
    }

    if (ctx->keep_orient) {
        vis_propagate_umin_flags(
                ctx->u_min, seg_ra.v, seg_rb.v, rep_umin.v, ctx->snapped, ctx->changed);
    }

    size_t write = 0;
    for (size_t k = 0; k < ctx->splits->len; ++k) {
        uint32_t si = seg_map.v[ctx->splits->v[k].seg];
        if (si == UINT32_MAX) continue;
        struct pt rp = reps->v[vis_hot_lookup(hot, ctx->splits->v[k].p)];
        struct vis_seg_w s = ctx->snapped->v[si];
        if (!vis_pt_strict_proj(s.a, s.b, rp)) continue;
        ctx->splits->v[write++] = (struct vis_split) { .seg = si, .p = rp };
    }
    ctx->splits->len = write;
    arr_sort(ctx->splits, vis_cmp_split_pt_seg);
    arr_unique(ctx->splits, vis_cmp_split_pt_seg);
}

struct vis_active_seg
{
    uint32_t sid;
    double x1, y0, y1;
};

// Stage 2 hot-point Iterated Snap Rounding (Hobby 1999; Halperin & Packer 2002):
// clusters hot points into disjoint canonical representatives, snaps endpoints
// and crossing splits onto them, and splits any segment entering a hot pixel.
static bool vis_snap_hot_pts(
        const struct vis_snap_ctx *ctx, size_t split_budget, size_t total_splits)
{
    vis_seg_w_arr *snapped = ctx->snapped;
    vis_split_arr *splits = ctx->splits;
    locus_cleanup(arr_cleanup) vis_hot_arr hot = {0};
    locus_cleanup(arr_cleanup) pt_arr reps = {0};
    vis_cluster_hot_pts(ctx->segs, splits, ctx->keep_orient, &hot, &reps);
    vis_remap_segs_and_splits(ctx, &hot, &reps);
    arr_sort(&reps, vis_cmp_pt_lex);

    size_t n0 = splits->len;
    locus_cleanup(arr_cleanup) arr(uint32_t) order = {0};
    locus_cleanup(arr_cleanup) arr(struct vis_active_seg) active = {0};
    arr_reserve(&order, snapped->len);
    for (uint32_t i = 0; i < (uint32_t) snapped->len; ++i)
        arr_push(&order, i);
    arr_sort_r(&order, vis_cmp_seg_snap_x, snapped->v);

    size_t seg_cur = 0, sp0 = 0;
    for (size_t hi = 0; hi < reps.len; ++hi) {
        struct pt h = reps.v[hi];
        while (sp0 < n0 && geom_cmp_pt(splits->v[sp0].p, h) < 0) sp0++;
        size_t sp1 = sp0;
        while (sp1 < n0 && pt_eq(splits->v[sp1].p, h)) sp1++;

        for (size_t a_i = 0; a_i < active.len; ) {
            if (active.v[a_i].x1 < h.x)
                active.v[a_i] = active.v[--active.len];
            else
                a_i++;
        }
        while (seg_cur < order.len) {
            uint32_t sid = order.v[seg_cur];
            struct vis_seg_w s = snapped->v[sid];
            double r = vis_seg_snap_bound_r(s);
            if (locus_min(s.a.x, s.b.x) - r > h.x) break;
            seg_cur++;
            double sx1 = locus_max(s.a.x, s.b.x) + r;
            if (sx1 >= h.x) {
                arr_push(&active, ((struct vis_active_seg) {
                    .sid = sid,
                    .x1 = sx1,
                    .y0 = locus_min(s.a.y, s.b.y),
                    .y1 = locus_max(s.a.y, s.b.y),
                }));
            }
        }

        double hr = vis_pt_snap_r(h);
        if (hr <= 0.0) continue;
        for (size_t a_i = 0; a_i < active.len; ++a_i) {
            struct vis_active_seg act = active.v[a_i];
            if (h.y < act.y0 - hr || h.y > act.y1 + hr) continue;
            if (vis_split_has_seg(splits->v, sp0, sp1, act.sid)) continue;
            if (!vis_seg_hits_hot_pt(snapped->v[act.sid], h, hr)) continue;
            arr_push(splits, ((struct vis_split) { .seg = act.sid, .p = h }));
            if (total_splits + splits->len > split_budget) return false;
        }
    }
    return true;
}

static bool vis_node_segments(
        struct pt u_min,
        vis_seg_w_arr *segs,
        size_t split_budget,
        size_t *total_splits,
        bool keep_orient)
{
    locus_cleanup(arr_cleanup) vis_split_arr splits = {0};
    locus_cleanup(arr_cleanup) vis_seg_w_arr snapped = {0};
    locus_cleanup(arr_cleanup) vis_seg_w_arr next = {0};
    locus_cleanup(arr_cleanup) pt_arr pts = {0};

    for (size_t pass = 0; pass < vis_max_node_passes; ++pass) {
        vis_dedup_segs(segs, keep_orient);
        if (segs->len <= 1) return true;

        arr_clear(&splits);
        if (!vis_collect_pass_splits(segs, split_budget, *total_splits, &splits))
            return false;
        if (!splits.len) return true;

        bool changed = false;
        struct vis_snap_ctx sc = {
            .u_min = u_min, .keep_orient = keep_orient,
            .segs = segs, .snapped = &snapped, .splits = &splits, .changed = &changed,
        };
        if (!vis_snap_hot_pts(&sc, split_budget, *total_splits)) {
            return false;
        }

        arr_sort(&splits, vis_cmp_split_seg);
        arr_clear(&next);
        struct vis_split_emit_ctx ec = {
            .u_min = u_min, .keep_orient = keep_orient, .pts = &pts, .next = &next,
        };
        size_t k = 0;
        for (uint32_t i = 0; i < (uint32_t) snapped.len; ++i) {
            size_t k0 = k;
            while (k < splits.len && splits.v[k].seg == i)
                k++;
            if (k == k0) vis_push_noded_piece(u_min, snapped.v[i], keep_orient, &next);
            else vis_apply_seg_splits(&ec, snapped.v[i], splits.v, k0, k);
        }

        if (!changed && !ec.applied) return true;
        *total_splits += ec.applied;
        if (*total_splits > split_budget) return false;
        arr_copy(segs, &next);
        if (segs->len > split_budget) return false;
    }

    return false;
}

static bool vis_seg_pair_crosses(
        const struct vis_seg_w *segs, uint32_t i, uint32_t j)
{
    struct pt a = segs[i].a, b = segs[i].b;
    struct pt c = segs[j].a, d = segs[j].b;

    if (locus_max(a.x, b.x) < locus_min(c.x, d.x) ||
        locus_max(c.x, d.x) < locus_min(a.x, b.x) ||
        locus_max(a.y, b.y) < locus_min(c.y, d.y) ||
        locus_max(c.y, d.y) < locus_min(a.y, b.y)) {
        return false;
    }

    if ((pt_eq(a, c) && pt_eq(b, d)) || (pt_eq(a, d) && pt_eq(b, c)))
        return false;

    int o1 = vis_orient_sign(a, b, c);
    int o2 = vis_orient_sign(a, b, d);
    int o3 = vis_orient_sign(c, d, a);
    int o4 = vis_orient_sign(c, d, b);

    bool opp12 = (o1 > 0 && o2 < 0) || (o1 < 0 && o2 > 0);
    bool opp34 = (o3 > 0 && o4 < 0) || (o3 < 0 && o4 > 0);
    if (opp12 && opp34) return true;

    return (o1 == 0 && vis_strict_seg_interior(a, b, c)) ||
           (o2 == 0 && vis_strict_seg_interior(a, b, d)) ||
           (o3 == 0 && vis_strict_seg_interior(c, d, a)) ||
           (o4 == 0 && vis_strict_seg_interior(c, d, b));
}

static bool vis_cuts_overlap_segs(
        const vis_seg_w_arr *segs, const struct vis_umin_cuts *cuts)
{
    if (!cuts->pts.len) return false;

    struct bbox cuts_bb = bbox_from_pt(cuts->pts.v[0]);
    double max_cut_r = vis_node_cluster_eps * vis_pt_scale(cuts->pts.v[0]);
    for (size_t k = 1; k < cuts->pts.len; ++k) {
        cuts_bb = bbox_expand(cuts_bb, cuts->pts.v[k]);
        max_cut_r = locus_max(max_cut_r, vis_node_cluster_eps * vis_pt_scale(cuts->pts.v[k]));
    }

    for (size_t i = 0; i < segs->len; ++i) {
        struct vis_seg_w s = segs->v[i];
        double sx0 = locus_min(s.a.x, s.b.x);
        double sx1 = locus_max(s.a.x, s.b.x);
        double sy0 = locus_min(s.a.y, s.b.y);
        double sy1 = locus_max(s.a.y, s.b.y);
        double pad = locus_max(max_cut_r, vis_seg_snap_bound_r(s));
        if (sx1 + pad < cuts_bb.x0 || sx0 - pad > cuts_bb.x1 ||
            sy1 + pad < cuts_bb.y0 || sy0 - pad > cuts_bb.y1)
            continue;

        for (size_t k = 0; k < cuts->pts.len; ++k) {
            struct pt p = cuts->pts.v[k];
            if (pt_eq(s.a, p) || pt_eq(s.b, p)) continue;
            double r = locus_max(
                    vis_node_cluster_eps * vis_pt_scale(p), vis_seg_snap_bound_r(s));
            if (p.x >= sx0 - r && p.x <= sx1 + r && p.y >= sy0 - r && p.y <= sy1 + r)
                return true;
        }
    }

    for (size_t k = 0; k < cuts->segs.len; ++k) {
        uint32_t ci = cuts->segs.v[k];
        for (size_t j = 0; j < segs->len; ++j) {
            if (j == ci) continue;
            if (vis_seg_pair_crosses(segs->v, ci, (uint32_t) j))
                return true;
        }
    }
    return false;
}

static bool vis_prepare_segments(
        struct pt origin,
        const struct vis_seg *in_segs,
        size_t len,
        struct vis_opts opts,
        struct pt u_min,
        vis_seg_w_arr *out_segs)
{
    locus_cleanup(arr_cleanup) vis_seg_w_arr raw = {0};
    arr_reserve(&raw, len + 64);

    if (!vis_add_enclosure(origin, opts, &raw)) return false;
    for (size_t i = 0; i < len; ++i) {
        struct pt a_rel = pt_sub(in_segs[i].a, origin);
        struct pt b_rel = pt_sub(in_segs[i].b, origin);
        if (!vis_push_rel_seg(a_rel, b_rel, &raw)) return false;
    }

    size_t n_init = raw.len;
    size_t split_budget = (n_init > 512)
        ? vis_max_split_budget
        : locus_min(n_init * n_init + 4096, vis_max_split_budget);
    size_t total_splits = 0;

    // Node in Euclidean space before +u_min splitting, then re-node out_segs
    // only if a +u_min cut vertex falls near another segment's snap box.
    if (!vis_node_segments(u_min, &raw, split_budget, &total_splits, false))
        return false;

    arr_clear(out_segs);
    arr_reserve(out_segs, raw.len + 8);
    locus_cleanup(vis_umin_cuts_free) struct vis_umin_cuts cuts = {0};
    for (size_t i = 0; i < raw.len; ++i)
        vis_emit_orient_split_umin(u_min, raw.v[i], &cuts, out_segs);

    if (vis_cuts_overlap_segs(out_segs, &cuts))
        return vis_node_segments(u_min, out_segs, split_budget, &total_splits, true);

    vis_dedup_segs(out_segs, true);
    return true;
}
