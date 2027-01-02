/* vis.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

static inline bool vis_tiny_cone(bool use_cone, struct vis_opts opts)
{
    return use_cone && opts.spread < vis_min_cone_spread;
}

struct vis_world_pt { struct pt rel, w; };
typedef arr(struct vis_world_pt) vis_world_pt_arr;

static inline vis_f128 vis_world_rel_cross(
        struct pt origin,
        struct pt wa,
        struct pt wb,
        vis_f128 *out_dot,
        vis_f128 *out_l2)
{
    vis_f128 ax = (vis_f128) wa.x - (vis_f128) origin.x;
    vis_f128 ay = (vis_f128) wa.y - (vis_f128) origin.y;
    vis_f128 bx = (vis_f128) wb.x - (vis_f128) origin.x;
    vis_f128 by = (vis_f128) wb.y - (vis_f128) origin.y;
    if (out_dot) *out_dot = ax * bx + ay * by;
    if (out_l2) *out_l2 = (ax * ax + ay * ay) * (bx * bx + by * by);
    return ax * by - ay * bx;
}

static inline bool vis_world_pair_ok(
        struct pt origin, struct pt wa, struct pt wb, bool *out_cross_pos)
{
    vis_f128 d = 0, l2 = 0;
    vis_f128 c = vis_world_rel_cross(origin, wa, wb, &d, &l2);
    if (out_cross_pos) *out_cross_pos = (c > 0);
    if (c > 0) return true;
    // Allow sub-eps angular rounding noise along forward radial wall steps (d > 0).
    return (d > 0) && (c * c) <= (vis_f128) vis_collinear_sin2_eps * l2;
}

static inline bool vis_world_edge_ok(
        const vis_world_pt_arr *wpts,
        size_t i,
        size_t j,
        bool apex_open,
        struct pt origin)
{
    if (apex_open && (i + 1 == wpts->len || j + 1 == wpts->len)) return true;
    return vis_world_pair_ok(origin, wpts->v[i].w, wpts->v[j].w, nullptr);
}

static vis_f128 vis_world_ring_area(const vis_world_pt_arr *wpts, struct pt origin)
{
    vis_f128 sum = 0;
    for (size_t i = 0; i < wpts->len; ++i) {
        size_t j = (i + 1 == wpts->len) ? 0 : (i + 1);
        sum += vis_world_rel_cross(origin, wpts->v[i].w, wpts->v[j].w, nullptr, nullptr);
    }
    return 0.5 * sum;
}

static void vis_world_dedup_close(
        vis_world_pt_arr *wpts, bool *apex_open, struct pt origin)
{
    if (wpts->len < 2) return;
    bool apex_mode = *apex_open;
    size_t end = apex_mode ? (wpts->len - 1) : wpts->len;
    struct vis_world_pt apex = wpts->v[wpts->len - 1];

    size_t w = 0;
    for (size_t i = 0; i < end; ++i) {
        if (w > 0 && pt_eq(wpts->v[w - 1].w, wpts->v[i].w)) continue;
        wpts->v[w++] = wpts->v[i];
    }

    if (apex_mode) {
        while (w > 0 && pt_eq(wpts->v[w - 1].w, origin)) w--;
        wpts->len = w;
        while (wpts->len > 0 && pt_eq(wpts->v[0].w, origin))
            arr_erase(wpts, 0);
        if (wpts->len >= 2 && pt_eq(wpts->v[0].w, wpts->v[wpts->len - 1].w)) {
            *apex_open = false;
            wpts->len--;
            return;
        }
        arr_push(wpts, apex);
        return;
    }

    while (w >= 2 && pt_eq(wpts->v[w - 1].w, wpts->v[0].w)) w--;
    wpts->len = w;
}

struct vis_dp_cost
{
    uint32_t bad;
    uint32_t dup;
    uint32_t non_pos;
    vis_f128 err2;
};

struct vis_dp_cands
{
    struct pt w[9];
    vis_f128 err2[9];
    uint8_t len;
};

struct vis_dp_step
{
    struct vis_dp_cost cost[9];
    uint8_t prev[9];
};

typedef arr(struct vis_dp_cands) vis_dp_cands_arr;
typedef arr(struct vis_dp_step) vis_dp_step_arr;
typedef arr(uint8_t) vis_u8_arr;

static inline bool vis_dp_cost_lt(struct vis_dp_cost a, struct vis_dp_cost b)
{
    if (a.bad != b.bad) return a.bad < b.bad;
    if (a.dup != b.dup) return a.dup < b.dup;
    if (a.non_pos != b.non_pos) return a.non_pos < b.non_pos;
    return a.err2 < b.err2;
}

static inline void vis_dp_edge_cost(
        struct pt origin, struct pt p, struct pt q, struct vis_dp_cost *cost)
{
    bool cpos = false;
    if (!vis_world_pair_ok(origin, p, q, &cpos)) cost->bad++;
    if (pt_eq(p, q)) cost->dup++;
    if (!cpos) cost->non_pos++;
}

static void vis_dp_build_cands(
        struct vis_world_pt wp,
        struct pt origin,
        struct vis_opts opts,
        bool clamp_bounds,
        struct vis_dp_cands *out)
{
    out->len = 0;
    struct pt w0 = wp.w;
    double xs[3] = { nextafter(w0.x, -INFINITY), w0.x, nextafter(w0.x, INFINITY) };
    double ys[3] = { nextafter(w0.y, -INFINITY), w0.y, nextafter(w0.y, INFINITY) };
    vis_f128 ex = (vis_f128) origin.x + (vis_f128) wp.rel.x;
    vis_f128 ey = (vis_f128) origin.y + (vis_f128) wp.rel.y;

    for (size_t ix = 0; ix < array_len(xs); ++ix) {
        for (size_t iy = 0; iy < array_len(ys); ++iy) {
            struct pt q = make_pt(xs[ix], ys[iy]);
            if (!pt_finite(q) || pt_eq(q, origin)) continue;
            if (clamp_bounds &&
                (q.x < opts.bounds.x0 || q.x > opts.bounds.x1 ||
                 q.y < opts.bounds.y0 || q.y > opts.bounds.y1)) {
                continue;
            }
            vis_f128 dx = (vis_f128) q.x - ex;
            vis_f128 dy = (vis_f128) q.y - ey;
            out->w[out->len] = q;
            out->err2[out->len] = dx * dx + dy * dy;
            out->len++;
        }
    }
}

struct vis_dp_bound
{
    bool has;
    struct pt pt;
};

static struct vis_dp_cost vis_dp_best_prev(
        struct pt origin,
        const struct vis_dp_cands *prev_c, const struct vis_dp_step *prev_dp,
        struct pt w, vis_f128 err2, struct vis_dp_bound right, uint8_t *out_prev)
{
    bool have = false;
    struct vis_dp_cost best = {0};
    uint8_t best_p = 0;
    for (uint8_t p = 0; p < prev_c->len; ++p) {
        struct vis_dp_cost cand = prev_dp->cost[p];
        cand.err2 += err2;
        vis_dp_edge_cost(origin, prev_c->w[p], w, &cand);
        if (right.has) vis_dp_edge_cost(origin, w, right.pt, &cand);
        if (!have || vis_dp_cost_lt(cand, best)) {
            have = true;
            best = cand;
            best_p = p;
        }
    }
    *out_prev = best_p;
    return best;
}

static bool vis_dp_solve_chain(
        struct pt origin,
        const struct vis_dp_cands *cands,
        size_t len,
        struct vis_dp_bound left,
        struct vis_dp_bound right,
        vis_dp_step_arr *dp,
        uint8_t *choices,
        struct vis_dp_cost *out_cost)
{
    assert(len > 0);
    if (cands[0].len == 0) return false;
    arr_resize(dp, len);

    for (uint8_t c = 0; c < cands[0].len; ++c) {
        struct vis_dp_cost cost = { .err2 = cands[0].err2[c] };
        if (left.has) vis_dp_edge_cost(origin, left.pt, cands[0].w[c], &cost);
        if (len == 1 && right.has)
            vis_dp_edge_cost(origin, cands[0].w[c], right.pt, &cost);
        dp->v[0].cost[c] = cost;
        dp->v[0].prev[c] = 0;
    }

    for (size_t t = 1; t < len; ++t) {
        if (cands[t].len == 0) return false;
        struct vis_dp_bound r_bound = (t + 1 == len) ? right : (struct vis_dp_bound) {0};
        for (uint8_t c = 0; c < cands[t].len; ++c) {
            dp->v[t].cost[c] = vis_dp_best_prev(
                    origin, &cands[t - 1], &dp->v[t - 1],
                    cands[t].w[c], cands[t].err2[c], r_bound, &dp->v[t].prev[c]);
        }
    }

    uint8_t best_end = 0;
    for (uint8_t c = 1; c < cands[len - 1].len; ++c) {
        if (vis_dp_cost_lt(dp->v[len - 1].cost[c], dp->v[len - 1].cost[best_end]))
            best_end = c;
    }
    *out_cost = dp->v[len - 1].cost[best_end];

    uint8_t cur = best_end;
    for (size_t t = len; t-- > 0; ) {
        choices[t] = cur;
        cur = dp->v[t].prev[cur];
    }
    return true;
}

static size_t vis_world_find_bad_edge(
        const vis_world_pt_arr *wpts, bool apex_open, struct pt origin)
{
    for (size_t i = 0; i < wpts->len; ++i) {
        size_t j = (i + 1 == wpts->len) ? 0 : (i + 1);
        if (!vis_world_edge_ok(wpts, i, j, apex_open, origin)) return i;
    }
    return SIZE_MAX;
}

struct vis_dp_win
{
    size_t l;
    size_t len;
    size_t mod;
    struct vis_dp_bound left, right;
    uint32_t cur_bad;
};

static struct vis_dp_win vis_world_window_bounds(
        const vis_world_pt_arr *wpts, bool apex_open, struct pt origin, size_t b0, size_t pad)
{
    size_t n = wpts->len;
    size_t m = apex_open ? (n - 1) : n;
    struct vis_dp_win win = { .mod = m };

    if (apex_open) {
        size_t l = (b0 > pad) ? (b0 - pad) : 0;
        size_t r = locus_min(b0 + 1 + pad, m - 1);
        while (l > 0 && !vis_world_edge_ok(wpts, l - 1, l, true, origin)) l--;
        while (r + 1 < m && !vis_world_edge_ok(wpts, r, r + 1, true, origin)) r++;
        win.l = l;
        win.len = r - l + 1;
        win.left.has = (l > 0);
        win.right.has = (r + 1 < m);
        if (win.left.has) win.left.pt = wpts->v[l - 1].w;
        if (win.right.has) win.right.pt = wpts->v[r + 1].w;
    }
    else {
        size_t l = (b0 + m - (pad % m)) % m;
        size_t len = locus_min(2 + 2 * pad, m);
        while (len < m && !vis_world_edge_ok(wpts, (l + m - 1) % m, l, false, origin)) {
            l = (l + m - 1) % m;
            len++;
        }
        while (len < m &&
               !vis_world_edge_ok(wpts, (l + len - 1) % m, (l + len) % m, false, origin)) {
            len++;
        }
        win.l = l;
        win.len = len;
        if (len < m) {
            win.left = (typeof(win.left)) { .has = true, .pt = wpts->v[(l + m - 1) % m].w };
            win.right = (typeof(win.right)) { .has = true, .pt = wpts->v[(l + len) % m].w };
        }
    }

    if (win.left.has && !vis_world_pair_ok(origin, win.left.pt, wpts->v[win.l].w, nullptr))
        win.cur_bad++;
    for (size_t t = 0; t + 1 < win.len; ++t) {
        size_t i = (win.l + t) % m;
        size_t j = (win.l + t + 1) % m;
        if (!vis_world_pair_ok(origin, wpts->v[i].w, wpts->v[j].w, nullptr))
            win.cur_bad++;
    }
    if (win.right.has &&
        !vis_world_pair_ok(origin, wpts->v[(win.l + win.len - 1) % m].w, win.right.pt, nullptr)) {
        win.cur_bad++;
    }
    if (!apex_open && win.len == m &&
        !vis_world_pair_ok(origin, wpts->v[(win.l + m - 1) % m].w, wpts->v[win.l].w, nullptr)) {
        win.cur_bad++;
    }
    return win;
}

static bool vis_dp_solve_cycle(
        struct pt origin,
        const vis_dp_cands_arr *cands,
        vis_dp_step_arr *dp,
        vis_u8_arr *choices,
        vis_u8_arr *best_choices,
        struct vis_dp_cost *out_cost)
{
    size_t len = cands->len;
    if (cands->v[0].len == 0) return false;

    bool have = false;
    for (uint8_t c0 = 0; c0 < cands->v[0].len; ++c0) {
        struct vis_dp_cost tail_cost = {0};
        struct vis_dp_bound anchor = { .has = true, .pt = cands->v[0].w[c0] };
        if (!vis_dp_solve_chain(
                    origin, cands->v + 1, len - 1, anchor, anchor,
                    dp, choices->v + 1, &tail_cost)) {
            return false;
        }
        tail_cost.err2 += cands->v[0].err2[c0];
        choices->v[0] = c0;
        if (!have || vis_dp_cost_lt(tail_cost, *out_cost)) {
            have = true;
            *out_cost = tail_cost;
            memcpy(best_choices->v, choices->v, len);
        }
    }
    return have;
}

struct vis_world_repair_ctx
{
    struct pt origin;
    struct vis_opts opts;
    bool clamp_bounds;
    vis_world_pt_arr *wpts;
    bool *apex_open;
    vis_dp_cands_arr *cands;
    vis_dp_step_arr *dp;
    vis_u8_arr *choices;
    vis_u8_arr *best_choices;
};

static bool vis_world_repair_window(
        struct vis_world_repair_ctx *rc,
        size_t b0, size_t pad, bool allow_partial, bool *out_applied)
{
    *out_applied = false;
    struct vis_dp_win win = vis_world_window_bounds(
            rc->wpts, *rc->apex_open, rc->origin, b0, pad);

    arr_resize(rc->cands, win.len);
    arr_resize(rc->choices, win.len);
    arr_resize(rc->best_choices, win.len);
    for (size_t t = 0; t < win.len; ++t) {
        vis_dp_build_cands(
                rc->wpts->v[(win.l + t) % win.mod],
                rc->origin, rc->opts, rc->clamp_bounds, &rc->cands->v[t]);
    }

    struct vis_dp_cost best_cost = {0};
    bool ok = (!*rc->apex_open && win.len == win.mod)
        ? vis_dp_solve_cycle(
                rc->origin, rc->cands, rc->dp, rc->choices, rc->best_choices, &best_cost)
        : vis_dp_solve_chain(
                rc->origin, rc->cands->v, win.len, win.left, win.right,
                rc->dp, rc->best_choices->v, &best_cost);
    if (!ok) return false;
    if (best_cost.bad > 0 && (!allow_partial || best_cost.bad >= win.cur_bad))
        return true;

    for (size_t t = 0; t < win.len; ++t)
        rc->wpts->v[(win.l + t) % win.mod].w = rc->cands->v[t].w[rc->best_choices->v[t]];

    size_t n = rc->wpts->len;
    bool pinched = *rc->apex_open && n >= 3 && pt_eq(rc->wpts->v[0].w, rc->wpts->v[n - 2].w);
    if (best_cost.dup > 0 || pinched)
        vis_world_dedup_close(rc->wpts, rc->apex_open, rc->origin);

    *out_applied = true;
    return true;
}

// Restores the CW star-shaped invariant in world coordinates after 0.5-ULP
// rounding on origin + rel shifts vertices across origin-collinear rays or
// creates backward edges. Solves expanding-window Viterbi DP over 1-ULP grid
// neighbors (minimizing bad edges, duplicates, collinear steps, and 113-bit
// quantization error).
static bool vis_world_repair(
        struct pt origin,
        struct vis_opts opts,
        bool clamp_bounds,
        vis_world_pt_arr *wpts,
        bool *apex_open)
{
    static constexpr size_t pads[] = { 0, 1, 2, 4, 8, 16 };
    locus_cleanup(arr_cleanup) vis_dp_cands_arr cands = {0};
    locus_cleanup(arr_cleanup) vis_dp_step_arr dp = {0};
    locus_cleanup(arr_cleanup) vis_u8_arr choices = {0};
    locus_cleanup(arr_cleanup) vis_u8_arr best_choices = {0};
    struct vis_world_repair_ctx rc = {
        .origin = origin, .opts = opts, .clamp_bounds = clamp_bounds,
        .wpts = wpts, .apex_open = apex_open,
        .cands = &cands, .dp = &dp, .choices = &choices, .best_choices = &best_choices,
    };

    size_t max_iters = 2 * wpts->len + 16;
    for (size_t iter = 0; iter < max_iters; ++iter) {
        if (wpts->len < 3) return false;
        size_t b0 = vis_world_find_bad_edge(wpts, *apex_open, origin);
        if (b0 == SIZE_MAX) return true;

        bool applied = false;
        for (size_t pi = 0; pi < array_len(pads); ++pi) {
            bool allow_partial = (pi + 1 == array_len(pads));
            if (!vis_world_repair_window(&rc, b0, pads[pi], allow_partial, &applied))
                return false;
            if (applied) break;
        }
        if (!applied) return false;
    }

    return vis_world_find_bad_edge(wpts, *apex_open, origin) == SIZE_MAX;
}

static bool vis_ring_world_valid(const pt_arr *pts, bool apex_open, struct pt origin)
{
    for (size_t i = 0; i < pts->len; ++i) {
        size_t j = (i + 1 == pts->len) ? 0 : (i + 1);
        if (apex_open && (i + 1 == pts->len || j + 1 == pts->len)) continue;
        if (!vis_world_pair_ok(origin, pts->v[i], pts->v[j], nullptr)) return false;
    }
    return true;
}

static bool vis_world_build_pts(
        struct pt origin,
        struct vis_opts opts,
        bool clamp_bounds,
        const pt_arr *pts,
        vis_world_pt_arr *wpts)
{
    arr_reserve(wpts, pts->len);
    for (size_t i = 0; i < pts->len; ++i) {
        struct pt rel = pts->v[i];
        struct pt w = pt_add(origin, rel);
        if (!pt_finite(w)) return false;
        if (clamp_bounds) {
            w.x = locus_bound(w.x, opts.bounds.x0, opts.bounds.x1);
            w.y = locus_bound(w.y, opts.bounds.y0, opts.bounds.y1);
        }
        arr_push(wpts, ((struct vis_world_pt) { .rel = rel, .w = w }));
    }
    return true;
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
    locus_cleanup(arr_cleanup) vis_world_pt_arr wpts = {0};
    if (!vis_world_build_pts(origin, opts, clamp_bounds, pts, &wpts)) {
        poly_clear(out);
        return false;
    }

    // Re-dedup world duplicates and collapsed cone pinches first; if quantized
    // world area is already non-positive (e.g. sub-ULP wedge), collapse cleanly
    // instead of repairing empty geometry into positive area.
    vis_world_dedup_close(&wpts, &apex_open, origin);
    if (wpts.len < 3 || !(vis_world_ring_area(&wpts, origin) > 0)) {
        poly_clear(out);
        return true;
    }

    if (!vis_world_repair(origin, opts, clamp_bounds, &wpts, &apex_open)) {
        poly_clear(out);
        return true;
    }

    pts->len = 0;
    for (size_t i = 0; i < wpts.len; ++i)
        arr_push(pts, wpts.v[i].w);

    vis_simplify_ring(pts, 0.0, &apex_open, origin);
    if (pts->len < 3 || !vis_ring_world_valid(pts, apex_open, origin)) {
        poly_clear(out);
        return true;
    }

    wpts.len = 0;
    for (size_t i = 0; i < pts->len; ++i)
        arr_push(&wpts, ((struct vis_world_pt) { .w = pts->v[i] }));
    struct bbox bb = bbox_from_pts(pts->v, pts->len);
    vis_f128 bw = (vis_f128) bb.x1 - (vis_f128) bb.x0;
    vis_f128 bh = (vis_f128) bb.y1 - (vis_f128) bb.y0;
    vis_f128 span = bw >= bh ? bw : bh;
    vis_f128 area = vis_world_ring_area(&wpts, origin);
    if (!(area > 0) || !(span > 0) || area <= (vis_f128) vis_min_norm_area * span * span) {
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

    struct vis_cone cone = {0};
    if (!vis_validate_inputs(origin, segs, len, opts, &cone))
        return false;

    if (vis_tiny_cone(cone.active, opts) ||
        (cone.active && opts.spread < 0.5 * M_PI && vis_cross128(cone.umin, cone.umax) <= 0)) {
        return true;
    }

    locus_cleanup(arr_cleanup) vis_seg_w_arr work = {0};
    if (!vis_prepare_segments(origin, segs, len, opts, cone.umin, &work))
        return false;

    locus_cleanup(arr_cleanup) pt_arr raw_pts = {0};
    if (!vis_run_sweep(&work, cone.active, cone.umin, cone.umax, &raw_pts))
        return vis_tiny_cone(cone.active, opts);

    return vis_finalize_poly(origin, opts, cone.active, &raw_pts, out);
}

