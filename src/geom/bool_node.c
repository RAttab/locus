/* bool_node.c
   Rémi Attab (remi.attab@gmail.com), 05 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Phase 1 Euclidean X-sweep noding and two-stage hot-pixel Iterated Snap
// Rounding (ISR) on [-2^30, +2^30] integer coordinates.
//
// References:
// - Hobby (1999), "Practical Segment Intersection with Finite Precision Output",
//   CGTA 13(4); Halperin & Packer (2002), "Iterated Snap Rounding", CGTA 23(2)
//   (two-stage hot-pixel ISR).
// - Bentley & Ottmann (1979), "Algorithms for Reporting and Counting Geometric
//   Intersections", IEEE Trans. Comput. C-28(9) (X-sweep intersection reporting).
//
// See algos/booleans.html (1. Phase 1 — Two-Stage Hot-Pixel Snap Rounding (Noding)).


// -----------------------------------------------------------------------------
// phase 1: two-stage hot-pixel snap rounding (noding)
// -----------------------------------------------------------------------------

constexpr size_t bool_max_noding_passes = 64;

struct bool_split
{
    uint32_t seg;
    struct bool_pt pt;
};
typedef arr(struct bool_split) bool_split_arr;

static inline int64_t bool_round_div_i128(bool_i128 num, bool_i128 den)
{
    assert(den > 0);
    if (num >= 0) return (int64_t) ((num + (den / 2)) / den);
    return (int64_t) -(((-num) + (den / 2)) / den);
}

static int bool_cmp_pt_qsort(const void *pa, const void *pb)
{
    return bool_pt_cmp(*(const struct bool_pt *) pa, *(const struct bool_pt *) pb);
}

static int bool_cmp_seg_idx_x(const void *pa, const void *pb, void *ctx)
{
    uint32_t ia = *(const uint32_t *) pa;
    uint32_t ib = *(const uint32_t *) pb;
    const struct bool_seg *segs = ctx;
    int c = bool_cmp_seg_lex(&segs[ia], &segs[ib]);
    if (c != 0) return c;
    return (ia > ib) - (ia < ib);
}

static void bool_record_split_pt(
        const struct bool_seg *segs,
        uint32_t seg_id,
        struct bool_pt xpt,
        bool_split_arr *pending)
{
    struct bool_seg s = segs[seg_id];
    if (bool_pt_eq(xpt, s.p0) || bool_pt_eq(xpt, s.p1)) return;
    arr_push(pending, ((struct bool_split) { .seg = seg_id, .pt = xpt }));
}

static void bool_cross_vert_pair(
        const struct bool_seg *segs,
        uint32_t a_id,
        uint32_t b_id,
        int64_t a_min_y,
        int64_t a_max_y,
        bool_pt_arr *hot_pts,
        bool_split_arr *pending)
{
    struct bool_seg a = segs[a_id];
    struct bool_seg b = segs[b_id];
    int64_t x_s = b.p0.x;
    if (a.p0.x >= x_s || a.p1.x <= x_s) return;

    int64_t dx = a.p1.x - a.p0.x;
    int64_t dy = a.p1.y - a.p0.y;
    bool_i128 num = (bool_i128) a.p0.y * dx + (bool_i128) dy * (x_s - a.p0.x);
    if (num < (bool_i128) b.p0.y * dx || num > (bool_i128) b.p1.y * dx) return;

    int64_t y_int = bool_round_div_i128(num, dx);
    y_int = i64_clamp(y_int, b.p0.y, b.p1.y);
    y_int = i64_clamp(y_int, a_min_y, a_max_y);
    struct bool_pt xpt = { .x = x_s, .y = y_int };
    arr_push(hot_pts, xpt);
    bool_record_split_pt(segs, a_id, xpt, pending);
    bool_record_split_pt(segs, b_id, xpt, pending);
}

static void bool_cross_sloped_pair(
        const struct bool_seg *segs,
        uint32_t a_id,
        uint32_t b_id,
        int64_t min_y,
        int64_t max_y,
        bool_pt_arr *hot_pts,
        bool_split_arr *pending)
{
    struct bool_seg a = segs[a_id];
    struct bool_seg b = segs[b_id];
    int64_t rx = a.p1.x - a.p0.x;
    int64_t ry = a.p1.y - a.p0.y;
    int64_t sx = b.p1.x - b.p0.x;
    int64_t sy = b.p1.y - b.p0.y;

    bool_i128 denom = bool_cross_i128(rx, ry, sx, sy);
    if (denom == 0) return;

    int64_t qpx = b.p0.x - a.p0.x;
    int64_t qpy = b.p0.y - a.p0.y;
    bool_i128 t_num = bool_cross_i128(qpx, qpy, sx, sy);
    bool_i128 u_num = bool_cross_i128(qpx, qpy, rx, ry);
    if (denom < 0) {
        denom = -denom;
        t_num = -t_num;
        u_num = -u_num;
    }

    if (t_num < 0 || t_num > denom || u_num < 0 || u_num > denom) return;
    if ((t_num == 0 || t_num == denom) && (u_num == 0 || u_num == denom)) return;

    struct bool_pt xpt = {
        .x = a.p0.x + bool_round_div_i128(t_num * rx, denom),
        .y = a.p0.y + bool_round_div_i128(t_num * ry, denom),
    };
    xpt.x = i64_clamp(xpt.x, locus_max(a.p0.x, b.p0.x), locus_min(a.p1.x, b.p1.x));
    xpt.y = i64_clamp(xpt.y, min_y, max_y);
    arr_push(hot_pts, xpt);
    bool_record_split_pt(segs, a_id, xpt, pending);
    bool_record_split_pt(segs, b_id, xpt, pending);
}

// Exact __int128 intersection test between an active non-vertical segment a
// (dx > 0, spanning past b.p0.x) and segment b. Records integer-rounded crossing
// points into hot_pts and pending without mutating any segments mid-sweep.
// See algos/booleans.html (1. Phase 1 — Two-Stage Hot-Pixel Snap Rounding (Noding)).
static void bool_stage1_cross_pair(
        const struct bool_seg *segs,
        uint32_t a_id,
        uint32_t b_id,
        bool_pt_arr *hot_pts,
        bool_split_arr *pending)
{
    struct bool_seg a = segs[a_id];
    struct bool_seg b = segs[b_id];
    int64_t a_min_y = locus_min(a.p0.y, a.p1.y);
    int64_t a_max_y = locus_max(a.p0.y, a.p1.y);
    int64_t b_min_y = locus_min(b.p0.y, b.p1.y);
    int64_t b_max_y = locus_max(b.p0.y, b.p1.y);

    if (a.p1.x < b.p0.x || b.p1.x < a.p0.x || a_max_y < b_min_y || b_max_y < a_min_y)
        return;

    if (b.p0.x == b.p1.x) {
        bool_cross_vert_pair(segs, a_id, b_id, a_min_y, a_max_y, hot_pts, pending);
        return;
    }
    bool_cross_sloped_pair(
            segs, a_id, b_id,
            locus_max(a_min_y, b_min_y), locus_min(a_max_y, b_max_y),
            hot_pts, pending);
}

// Tests whether segment s traverses the open unit hot-pixel square centered at
// h: (2*h.x - 1, 2*h.x + 1) x (2*h.y - 1, 2*h.y + 1) in doubled integer coords.
// Strict inequalities keep touching/endpoint grazings out of neighboring pixels,
// preventing midpoint-bend leapfrog avalanches across passes.
static bool bool_seg_hits_hot_pixel(struct bool_seg s, struct bool_pt h)
{
    if (bool_pt_eq(h, s.p0) || bool_pt_eq(h, s.p1)) return false;

    if (s.p0.x == s.p1.x)
        return s.p0.x == h.x && s.p0.y < h.y && h.y < s.p1.y;

    int64_t s_y0 = locus_min(s.p0.y, s.p1.y);
    int64_t s_y1 = locus_max(s.p0.y, s.p1.y);
    if (h.y < s_y0 || h.y > s_y1) return false;

    int64_t x_lo = locus_max(2 * s.p0.x, 2 * h.x - 1);
    int64_t x_hi = locus_min(2 * s.p1.x, 2 * h.x + 1);
    if (x_lo >= x_hi) return false;

    int64_t dx = s.p1.x - s.p0.x;
    int64_t dy = s.p1.y - s.p0.y;
    bool_i128 num_lo = (bool_i128) 2 * s.p0.y * dx + (bool_i128) dy * (x_lo - 2 * s.p0.x);
    bool_i128 num_hi = (bool_i128) 2 * s.p0.y * dx + (bool_i128) dy * (x_hi - 2 * s.p0.x);
    bool_i128 y_min = (num_lo < num_hi) ? num_lo : num_hi;
    bool_i128 y_max = (num_lo > num_hi) ? num_lo : num_hi;
    bool_i128 box_y0 = (bool_i128) (2 * h.y - 1) * dx;
    bool_i128 box_y1 = (bool_i128) (2 * h.y + 1) * dx;
    return y_max > box_y0 && y_min < box_y1;
}

// Orders splits per segment by non-decreasing x (breaking vertical ties in sign(dy))
// so sub-segments stay left-to-right monotonic and never flip winding deltas.
static int bool_cmp_split_by_seg(const void *pa, const void *pb, void *ctx)
{
    const struct bool_split *a = pa;
    const struct bool_split *b = pb;
    if (a->seg != b->seg) return (a->seg < b->seg) ? -1 : 1;
    if (a->pt.x != b->pt.x) return (a->pt.x < b->pt.x) ? -1 : 1;

    const struct bool_seg *segs = ctx;
    int64_t dy = segs[a->seg].p1.y - segs[a->seg].p0.y;
    if (a->pt.y == b->pt.y) return 0;
    if (dy >= 0) return (a->pt.y < b->pt.y) ? -1 : 1;
    return (a->pt.y > b->pt.y) ? -1 : 1;
}

static bool bool_slice_seg_splits(
        bool_seg_arr *segs,
        const struct bool_split *splits_v,
        size_t i,
        size_t j,
        bool *need_resweep,
        size_t *splits,
        size_t split_budget)
{
    uint32_t sid = splits_v[i].seg;
    struct bool_seg s = segs->v[sid];
    if (s.dead) return true;

    struct bool_pt cur = s.p0;
    bool seg_cut = false;
    for (size_t k = i; k < j; ++k) {
        struct bool_pt nxt = splits_v[k].pt;
        if (bool_pt_eq(nxt, cur) || bool_pt_eq(nxt, s.p1)) continue;
        if (!seg_cut) {
            segs->v[sid].dead = true;
            seg_cut = true;
        }
        (*splits)++;
        if (*splits > split_budget) return false;
        arr_push(segs, bool_make_canon_seg(cur, nxt, s.da, s.db));
        cur = nxt;
    }
    if (seg_cut) {
        if (!bool_pt_eq(cur, s.p1))
            arr_push(segs, bool_make_canon_seg(cur, s.p1, s.da, s.db));
        *need_resweep = true;
    }
    return true;
}

static bool bool_apply_pending_splits(
        bool_seg_arr *segs,
        bool_split_arr *pending,
        bool *need_resweep,
        size_t *splits,
        size_t split_budget)
{
    if (!pending->len) return true;

    arr_sort_r(pending, bool_cmp_split_by_seg, segs->v);

    size_t i = 0;
    while (i < pending->len) {
        uint32_t sid = pending->v[i].seg;
        size_t j = i + 1;
        while (j < pending->len && pending->v[j].seg == sid) j++;
        if (!bool_slice_seg_splits(
                    segs, pending->v, i, j, need_resweep, splits, split_budget))
            return false;
        i = j;
    }

    arr_clear(pending);
    return true;
}

static void bool_collect_crossings(
        const bool_seg_arr *segs,
        const bool_u32_arr *order,
        bool_u32_arr *active,
        bool_pt_arr *hot_pts,
        bool_split_arr *pending)
{
    arr_clear(active);
    for (size_t i = 0; i < order->len; ++i) {
        uint32_t s_id = order->v[i];
        struct bool_seg s = segs->v[s_id];
        int64_t x_s = s.p0.x;

        for (size_t a_i = 0; a_i < active->len; ) {
            if (segs->v[active->v[a_i]].p1.x <= x_s)
                active->v[a_i] = active->v[--active->len];
            else
                a_i++;
        }

        for (size_t a_i = 0; a_i < active->len; ++a_i)
            bool_stage1_cross_pair(segs->v, active->v[a_i], s_id, hot_pts, pending);

        if (s.p0.x < s.p1.x) arr_push(active, s_id);
    }
}

static void bool_snap_hot_pixels(
        const bool_seg_arr *segs,
        const bool_u32_arr *order,
        const bool_pt_arr *hot_pts,
        bool_u32_arr *active,
        bool_split_arr *pending)
{
    arr_clear(active);
    size_t seg_cur = 0;
    for (size_t hi = 0; hi < hot_pts->len; ++hi) {
        struct bool_pt h = hot_pts->v[hi];
        for (size_t a_i = 0; a_i < active->len; ) {
            if (segs->v[active->v[a_i]].p1.x < h.x)
                active->v[a_i] = active->v[--active->len];
            else
                a_i++;
        }
        while (seg_cur < order->len && segs->v[order->v[seg_cur]].p0.x <= h.x) {
            uint32_t sid = order->v[seg_cur++];
            if (segs->v[sid].p1.x >= h.x) arr_push(active, sid);
        }
        for (size_t a_i = 0; a_i < active->len; ++a_i) {
            uint32_t sid = active->v[a_i];
            if (bool_seg_hits_hot_pixel(segs->v[sid], h))
                arr_push(pending, ((struct bool_split) { .seg = sid, .pt = h }));
        }
    }
}

// Two-stage Hot-Pixel Snap Rounding (Hobby-Halperin-Packer ISR):
//   Stage 1: Collect all segment endpoints + exact pairwise crossings into hot_pts
//            and pending without mutating active segments mid-sweep (eliminating
//            midpoint-bend leapfrog avalanches).
//   Stage 2: Sort/deduplicate hot_pts and snap every edge traversing any open
//            1x1 hot pixel in batch, then slice monotonically along x.
static bool bool_noding_pass(
        bool_seg_arr *segs,
        bool *need_resweep,
        size_t *splits,
        size_t split_budget)
{
    *need_resweep = false;
    if (!segs->len) return true;

    size_t n = segs->len;
    locus_cleanup(arr_cleanup) bool_u32_arr order = {0};
    locus_cleanup(arr_cleanup) bool_u32_arr active = {0};
    locus_cleanup(arr_cleanup) bool_pt_arr hot_pts = {0};
    locus_cleanup(arr_cleanup) bool_split_arr pending = {0};

    arr_reserve(&order, n);
    arr_reserve(&hot_pts, n * 2);
    for (uint32_t i = 0; i < (uint32_t) n; ++i) {
        arr_push(&order, i);
        arr_push(&hot_pts, segs->v[i].p0);
        arr_push(&hot_pts, segs->v[i].p1);
    }
    arr_sort_r(&order, bool_cmp_seg_idx_x, segs->v);

    bool_collect_crossings(segs, &order, &active, &hot_pts, &pending);
    arr_sort(&hot_pts, bool_cmp_pt_qsort);
    arr_unique(&hot_pts, bool_cmp_pt_qsort);
    bool_snap_hot_pixels(segs, &order, &hot_pts, &active, &pending);

    return bool_apply_pending_splits(segs, &pending, need_resweep, splits, split_budget);
}

// Repeats noding + deduplication until snap-rounding introduces zero slope
// perturbations (need_resweep == false), bounded by pass and split limits.
static bool bool_node_all(bool_seg_arr *segs, size_t split_budget)
{
    size_t splits = 0;
    bool need_resweep = false;
    for (size_t pass = 0; pass < bool_max_noding_passes; ++pass) {
        bool_compact_dedup_segs(segs);
        if (!segs->len) return true;

        need_resweep = false;
        if (!bool_noding_pass(segs, &need_resweep, &splits, split_budget))
            return false;
        if (!need_resweep) break;
    }

    if (need_resweep) return false;
    bool_compact_dedup_segs(segs);
    return true;
}
