/* bool_chain.c
   Rémi Attab (remi.attab@gmail.com), 05 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// phase 3: contour chaining & ring extraction
// -----------------------------------------------------------------------------

constexpr uint32_t bool_nil = UINT32_MAX;

static int bool_cmp_dir_seg(const void *pa, const void *pb)
{
    const struct bool_dir_seg *a = pa;
    const struct bool_dir_seg *b = pb;
    int cu = bool_pt_cmp(a->u, b->u);
    if (cu != 0) return cu;
    return bool_pt_cmp(a->v, b->v);
}

static size_t bool_find_outgoing_start(const bool_dir_arr *edges, struct bool_pt u)
{
    size_t lo = 0, hi = edges->len;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (bool_pt_cmp(edges->v[mid].u, u) < 0) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

// Ranks outgoing turn direction into 4 CCW sectors from incoming backward ray
// back = prev - cur:
//   0: (0, 180) CCW, 1: straight (180), 2: (180, 360) CCW, 3: U-turn (0).
// Kept edges keep solid interior on the right in Y-down, so minimal CCW angle
// from back hugs each solid/hole contour without crossing at pinch corners.
// See algos/booleans.html.
static int bool_turn_bucket(int64_t bx, int64_t by, int64_t dx, int64_t dy)
{
    bool_i128 c = bool_cross_i128(bx, by, dx, dy);
    if (c < 0) return 0;
    if (c == 0) return (bool_dot_i128(bx, by, dx, dy) < 0) ? 1 : 3;
    return 2;
}

static bool bool_turn_better(
        struct bool_pt back, struct bool_pt cand, struct bool_pt best)
{
    int bc = bool_turn_bucket(back.x, back.y, cand.x, cand.y);
    int bb = bool_turn_bucket(back.x, back.y, best.x, best.y);
    if (bc != bb) return bc < bb;

    bool_i128 c = bool_cross_i128(cand.x, cand.y, best.x, best.y);
    if (c != 0) return c < 0;

    bool_i128 lc = bool_dot_i128(cand.x, cand.y, cand.x, cand.y);
    bool_i128 lb = bool_dot_i128(best.x, best.y, best.x, best.y);
    return lc < lb;
}

static size_t bool_pick_next_edge(
        const bool_dir_arr *edges, struct bool_pt prev_u, struct bool_pt cur_v)
{
    size_t start = bool_find_outgoing_start(edges, cur_v);
    struct bool_pt back = { prev_u.x - cur_v.x, prev_u.y - cur_v.y };
    size_t best_idx = SIZE_MAX;
    struct bool_pt best_dir = {0};

    for (size_t i = start; i < edges->len && bool_pt_eq(edges->v[i].u, cur_v); ++i) {
        if (edges->v[i].used) continue;
        struct bool_pt dir = {
            edges->v[i].v.x - cur_v.x,
            edges->v[i].v.y - cur_v.y,
        };
        if (best_idx == SIZE_MAX || bool_turn_better(back, dir, best_dir)) {
            best_idx = i;
            best_dir = dir;
        }
    }
    return best_idx;
}

struct bool_ring_pt
{
    struct bool_pt pt;
    bool pinch;
};
typedef arr(struct bool_ring_pt) bool_rpt_arr;

static void bool_ring_dedup_pts(bool_rpt_arr *scratch, bool *changed)
{
    size_t n = scratch->len;
    size_t w = 0;
    for (size_t i = 0; i < n; ++i) {
        struct bool_ring_pt rp = scratch->v[i];
        if (w > 0 && bool_pt_eq(scratch->v[w - 1].pt, rp.pt)) {
            scratch->v[w - 1].pinch |= rp.pinch;
            *changed = true;
            continue;
        }
        scratch->v[w++] = rp;
    }
    while (w >= 2 && bool_pt_eq(scratch->v[w - 1].pt, scratch->v[0].pt)) {
        scratch->v[0].pinch |= scratch->v[w - 1].pinch;
        w--;
        *changed = true;
    }
    scratch->len = w;
}

static void bool_ring_strip_collinear(bool_rpt_arr *scratch, bool *changed)
{
    size_t w = scratch->len;
    size_t out_n = 0;
    for (size_t i = 0; i < w; ++i) {
        struct bool_ring_pt prev = (out_n > 0) ? scratch->v[out_n - 1] : scratch->v[w - 1];
        struct bool_ring_pt cur = scratch->v[i];
        struct bool_ring_pt next = (i + 1 < w) ? scratch->v[i + 1] : scratch->v[0];
        if (bool_pt_eq(prev.pt, cur.pt) || bool_pt_eq(cur.pt, next.pt)) {
            *changed = true;
            continue;
        }
        if (bool_orient_i128(prev.pt, cur.pt, next.pt) == 0) {
            // Always collapse 180-deg spikes; preserve smooth collinear pinch vertices.
            bool is_spike = bool_dot_i128(
                    prev.pt.x - cur.pt.x, prev.pt.y - cur.pt.y,
                    next.pt.x - cur.pt.x, next.pt.y - cur.pt.y) > 0;
            if (is_spike || !cur.pinch) {
                *changed = true;
                continue;
            }
        }
        scratch->v[out_n++] = cur;
    }
    scratch->len = out_n;
}

static inline struct pt bool_grid_delta(
        struct pt v, struct pt o, struct bool_grid grid)
{
    struct pt d = pt_sub(v, o);
    if (pt_finite(d))
        return make_pt(bool_grid_scale(d.x, grid), bool_grid_scale(d.y, grid));
    return make_pt(
            bool_grid_scale(v.x, grid) - bool_grid_scale(o.x, grid),
            bool_grid_scale(v.y, grid) - bool_grid_scale(o.y, grid));
}

static double bool_unquantized_area2(
        const struct pt *pts, size_t len, struct bool_grid grid)
{
    if (len < 3 || !pt_finite(pts[0]) || !pt_finite(pts[1])) return 0.0;
    struct pt o = pts[0];
    struct pt prev = bool_grid_delta(pts[1], o, grid);
    double sum = 0.0;
    for (size_t i = 1; i + 1 < len; ++i) {
        if (!pt_finite(pts[i + 1])) return 0.0;
        struct pt cur = bool_grid_delta(pts[i + 1], o, grid);
        sum += pt_cross(prev, cur);
        prev = cur;
    }
    return sum;
}

static void bool_emit_simple_ring(
        const struct bool_ring_pt *pts, size_t len,
        struct bool_grid grid,
        bool_rpt_arr *scratch,
        struct poly *out)
{
    if (len < 3) return;

    arr_clear(scratch);
    arr_append(scratch, pts, len);

    bool changed = true;
    while (changed && scratch->len >= 3) {
        changed = false;
        bool_ring_dedup_pts(scratch, &changed);
        if (scratch->len < 3) break;
        bool_ring_strip_collinear(scratch, &changed);
    }
    if (scratch->len < 3) return;

    bool_i128 area2 = bool_qring_area2_stride(
            &scratch->v[0].pt, sizeof(scratch->v[0]), scratch->len);
    if (area2 == 0) return;

    enum poly_ring_role role = (area2 > 0) ? poly_ring_outer : poly_ring_hole;
    size_t prev_verts = out->verts.len;
    poly_begin_ring(out, role);
    size_t idx = out->rings.len - 1;
    arr_reserve(&out->verts, prev_verts + scratch->len);
    for (size_t i = 0; i < scratch->len; ++i)
        arr_push(&out->verts, bool_unquantize_pt(scratch->v[i].pt, grid));
    out->rings.v[idx].len = (uint32_t) scratch->len;

    // Guard against sub-ULP grid slivers whose exact integer area2 is non-zero
    // but collapses to 0 or flips sign after double unquantization.
    // Evaluate in grid-scaled coordinates so spans >= 1.34e154 do not overflow.
    double sa2 = bool_unquantized_area2(
            out->verts.v + prev_verts, scratch->len, grid);
    if (!isfinite(sa2) || (area2 > 0 && sa2 <= 0.0) || (area2 < 0 && sa2 >= 0.0)) {
        out->rings.len--;
        out->verts.len = prev_verts;
    }
}

struct bool_loop_node
{
    struct bool_pt pt;
    uint32_t vid;
    bool pinch;
};
typedef arr(struct bool_loop_node) bool_loop_arr;

static uint32_t bool_assign_vert_ids(bool_dir_arr *edges, struct bits *is_pinch)
{
    uint32_t vert_count = 0;
    for (size_t i = 0; i < edges->len; ) {
        struct bool_pt u = edges->v[i].u;
        size_t start = i;
        while (i < edges->len && bool_pt_eq(edges->v[i].u, u)) {
            edges->v[i].u_id = vert_count;
            i++;
        }
        if (i - start > 1) {
            if (!is_pinch->len) bits_grow(is_pinch, edges->len);
            bits_set(is_pinch, vert_count);
        }
        vert_count++;
    }
    return vert_count;
}

static void bool_extract_loop_cycle(
        bool_loop_arr *stk,
        size_t start_pos,
        bool_u32_arr *seen_pos,
        bool_rpt_arr *ring_buf)
{
    arr_clear(ring_buf);
    for (size_t k = start_pos; k < stk->len; ++k) {
        arr_push(ring_buf, ((struct bool_ring_pt) {
            .pt = stk->v[k].pt,
            .pinch = stk->v[k].pinch,
        }));
        if (k > start_pos && seen_pos) seen_pos->v[stk->v[k].vid] = bool_nil;
    }
}

struct bool_chain_ctx
{
    bool_dir_arr *edges;
    const struct bits *is_pinch;
    bool_u32_arr *seen_pos;
    bool_loop_arr *stk;
    bool_rpt_arr *ring_buf;
    bool_rpt_arr *strip_buf;
    struct bool_grid grid;
    struct poly *out;
};

static void bool_walk_contour(struct bool_chain_ctx *cc, size_t start_e)
{
    arr_clear(cc->stk);
    size_t cur_e = start_e;
    struct bool_pt start_u = cc->edges->v[cur_e].u;

    for (size_t steps = 0; steps < cc->edges->len; ++steps) {
        cc->edges->v[cur_e].used = true;
        struct bool_pt u = cc->edges->v[cur_e].u;
        struct bool_pt v = cc->edges->v[cur_e].v;
        uint32_t uid = cc->edges->v[cur_e].u_id;

        uint32_t prev_pos = cc->seen_pos->v[uid];
        if (prev_pos != bool_nil) {
            bool_extract_loop_cycle(cc->stk, prev_pos, cc->seen_pos, cc->ring_buf);
            cc->stk->len = prev_pos + 1;
            bool_emit_simple_ring(
                    cc->ring_buf->v, cc->ring_buf->len, cc->grid, cc->strip_buf, cc->out);
        }
        else {
            cc->seen_pos->v[uid] = (uint32_t) cc->stk->len;
            arr_push(cc->stk, ((struct bool_loop_node) {
                .pt = u, .vid = uid, .pinch = bits_has(cc->is_pinch, uid),
            }));
        }

        if (bool_pt_eq(v, start_u)) break;
        cur_e = bool_pick_next_edge(cc->edges, u, v);
        if (cur_e == SIZE_MAX) break;
    }

    if (cc->stk->len >= 3) {
        bool_extract_loop_cycle(cc->stk, 0, nullptr, cc->ring_buf);
        bool_emit_simple_ring(
                cc->ring_buf->v, cc->ring_buf->len, cc->grid, cc->strip_buf, cc->out);
    }
    for (size_t k = 0; k < cc->stk->len; ++k)
        cc->seen_pos->v[cc->stk->v[k].vid] = bool_nil;
}

// Walks directed half-edges into closed simple rings. Revisiting a vertex on
// stk extracts the inner cycle immediately (splitting figure-8 pinches); pinch
// tie-breaking uses bool_pick_next_edge() to stay on the sharpest interior turn.
// See algos/booleans.html (3. Phase 3 — Chaining Kept Segments into Clean struct poly Rings).
static void bool_chain_contours(
        bool_dir_arr *edges,
        struct bool_grid grid,
        struct poly *out)
{
    if (!edges->len) return;

    arr_sort(edges, bool_cmp_dir_seg);

    locus_cleanup(bits_free) struct bits is_pinch = {0};
    uint32_t vert_count = bool_assign_vert_ids(edges, &is_pinch);

    locus_cleanup(arr_cleanup) bool_u32_arr seen_pos = {0};
    arr_resize(&seen_pos, vert_count);
    for (uint32_t i = 0; i < vert_count; ++i) seen_pos.v[i] = bool_nil;

    locus_cleanup(arr_cleanup) bool_loop_arr stk = {0};
    locus_cleanup(arr_cleanup) bool_rpt_arr ring_buf = {0};
    locus_cleanup(arr_cleanup) bool_rpt_arr strip_buf = {0};
    struct bool_chain_ctx cc = {
        .edges = edges, .is_pinch = &is_pinch, .seen_pos = &seen_pos,
        .stk = &stk, .ring_buf = &ring_buf, .strip_buf = &strip_buf,
        .grid = grid, .out = out,
    };

    for (size_t start_e = 0; start_e < edges->len; ++start_e) {
        if (edges->v[start_e].used) continue;
        bool_walk_contour(&cc, start_e);
    }
}
