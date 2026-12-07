/* bool_sweep.c
   Rémi Attab (remi.attab@gmail.com), 05 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Phase 2 static plane-sweep winding classification over fully noded segments
// using an augmented AVL tree and exact 128-bit rational predicates.
//
// References:
// - Martínez, Rueda & Feito (2009), "A new algorithm for computing Boolean
//   operations on polygons", Computers & Geosciences 35(6); Martínez et al.
//   (2013), Advances in Engineering Software 64 (plane-sweep winding labeling).
// - Bentley & Ottmann (1979), "Algorithms for Reporting and Counting Geometric
//   Intersections", IEEE Trans. Comput. C-28(9) (X-sweep event structure).
//
// See algos/booleans.html (2. Phase 2 — Static Augmented-AVL Sweep & Boolean Classification).


// -----------------------------------------------------------------------------
// phase 2: boolean classification sweep
// -----------------------------------------------------------------------------

enum bool_ev_kind : uint8_t
{
    bool_ev_right = 0, // Removals at x_s first
    bool_ev_vert,      // Vertical segments at x_s
    bool_ev_left,      // Insertions at x_s
};

struct bool_ev
{
    int64_t x, y;
    uint32_t seg;
    enum bool_ev_kind kind;
};
typedef arr(struct bool_ev) bool_ev_arr;

// Output directed half-edges emitted by Phase 2 and chained in Phase 3.
struct bool_dir_seg
{
    struct bool_pt u, v;
    uint32_t u_id;
    bool used;
};
typedef arr(struct bool_dir_seg) bool_dir_arr;

// Exact rational y(x_s) comparison between non-vertical active segments:
//   y_a(x_s) = (a.p0.y * dx_a + dy_a * (x_s - a.p0.x)) / dx_a
// Cross-multiplying by positive dx_a * dx_b avoids division/rounding: with
// coords in [-2^30, +2^30], |dx| <= 2^31 and |num_a| <= 2^62, so
// |num_a * dx_b| <= 2^93 << 2^126 (signed __int128 max). Ties break by exact
// slope dy_a * dx_b - dy_b * dx_a. See algos/booleans.html.
static int bool_seg_cmp(struct bool_seg a, struct bool_seg b, int64_t x_s)
{
    int64_t dx_a = a.p1.x - a.p0.x;
    int64_t dy_a = a.p1.y - a.p0.y;
    int64_t dx_b = b.p1.x - b.p0.x;
    int64_t dy_b = b.p1.y - b.p0.y;
    assert(dx_a > 0 && dx_b > 0);

    bool_i128 num_a = (bool_i128) a.p0.y * dx_a + (bool_i128) dy_a * (x_s - a.p0.x);
    bool_i128 num_b = (bool_i128) b.p0.y * dx_b + (bool_i128) dy_b * (x_s - b.p0.x);
    bool_i128 diff = num_a * dx_b - num_b * dx_a;
    if (diff != 0) return (diff < 0) ? -1 : 1;

    bool_i128 slope = (bool_i128) dy_a * dx_b - (bool_i128) dy_b * dx_a;
    if (slope != 0) return (slope < 0) ? -1 : 1;
    return 0;
}

static int bool_tree_cmp_vals(
        const struct bool_tree_val *a,
        const struct bool_tree_val *b,
        const struct bool_sweep_ctx *ctx)
{
    return bool_seg_cmp(ctx->segs[a->seg], ctx->segs[b->seg], ctx->x_s);
}

static void bool_tree_aug_vals(
        struct bool_tree_val *v,
        const struct bool_tree_val *l,
        const struct bool_tree_val *r)
{
    v->sub_da = v->da + (l ? l->sub_da : 0) + (r ? r->sub_da : 0);
    v->sub_db = v->db + (l ? l->sub_db : 0) + (r ? r->sub_db : 0);
}

// Sums winding deltas strictly above node u (smaller Y in Y-down) in O(log n)
// using augmented subtree totals sub_da/sub_db.
static void bool_tree_above_wind(
        const struct bool_tree *t, uint32_t u, int32_t *out_a, int32_t *out_b)
{
    assert(u != bool_tree_nil);
    const struct bool_tree_node *n = bool_tree_cnode(t, u);
    assert(n);
    const struct bool_tree_node *nl = bool_tree_cnode(t, n->left);
    int32_t wa = nl ? nl->val.sub_da : 0;
    int32_t wb = nl ? nl->val.sub_db : 0;

    uint32_t cur = u;
    uint32_t p = n->parent;
    while (p != bool_tree_nil) {
        const struct bool_tree_node *pn = bool_tree_cnode(t, p);
        assert(pn);
        if (cur == pn->right) {
            const struct bool_tree_node *pnl = bool_tree_cnode(t, pn->left);
            wa += pn->val.da + (pnl ? pnl->val.sub_da : 0);
            wb += pn->val.db + (pnl ? pnl->val.sub_db : 0);
        }
        cur = p;
        p = pn->parent;
    }

    *out_a = wa;
    *out_b = wb;
}

// Queries cumulative winding strictly above half-integer 2*y_mid (y_mid2) at x_s
// for vertical segment left/right classification in O(log n).
static void bool_tree_wind_at_y2(
        const struct bool_tree *t, const struct bool_seg *segs,
        int64_t x_s, int64_t y_mid2, int32_t *out_a, int32_t *out_b)
{
    int32_t wa = 0;
    int32_t wb = 0;
    uint32_t cur = t->root;

    while (cur != bool_tree_nil) {
        const struct bool_tree_node *n = bool_tree_cnode(t, cur);
        assert(n);
        struct bool_seg e = segs[n->val.seg];
        int64_t dx = e.p1.x - e.p0.x;
        int64_t dy = e.p1.y - e.p0.y;
        bool_i128 num2 = (bool_i128) 2 *
            ((bool_i128) e.p0.y * dx + (bool_i128) dy * (x_s - e.p0.x));

        if (num2 < (bool_i128) y_mid2 * dx) {
            const struct bool_tree_node *nl = bool_tree_cnode(t, n->left);
            wa += n->val.da + (nl ? nl->val.sub_da : 0);
            wb += n->val.db + (nl ? nl->val.sub_db : 0);
            cur = n->right;
        }
        else cur = n->left;
    }

    *out_a = wa;
    *out_b = wb;
}

// Boolean membership truth table evaluated on both sides of each noded edge.
// For poly_clean(), B is empty (in_b == false) and union keeps edges separating
// winding > 0 from winding <= 0.
// See algos/booleans.html (2. Phase 2 — Static Augmented-AVL Sweep & Boolean Classification).
static inline bool bool_eval(enum poly_bool_op op, bool in_a, bool in_b)
{
    switch (op)
    {
    case poly_bool_union:     { return in_a || in_b; }
    case poly_bool_intersect: { return in_a && in_b; }
    case poly_bool_diff:      { return in_a && !in_b; }
    case poly_bool_xor:       { return in_a != in_b; }
    default:                  { assert(false); return false; }
    }
}

static int bool_cmp_ev_static(const void *pa, const void *pb)
{
    const struct bool_ev *a = pa;
    const struct bool_ev *b = pb;
    if (a->x != b->x) return (a->x < b->x) ? -1 : 1;
    if (a->kind != b->kind) return (a->kind < b->kind) ? -1 : 1;
    if (a->y != b->y) return (a->y < b->y) ? -1 : 1;
    return (a->seg > b->seg) - (a->seg < b->seg);
}

struct bool_vert_probe
{
    uint32_t seg;
    int32_t left_a, left_b;
};
typedef arr(struct bool_vert_probe) bool_vprobe_arr;

static void bool_build_sweep_events(const bool_seg_arr *segs, bool_ev_arr *evs)
{
    arr_reserve(evs, segs->len * 2);
    for (uint32_t i = 0; i < (uint32_t) segs->len; ++i) {
        struct bool_seg s = segs->v[i];
        if (s.p0.x == s.p1.x) {
            arr_push(evs, ((struct bool_ev) {
                .x = s.p0.x, .y = s.p0.y, .seg = i, .kind = bool_ev_vert,
            }));
        }
        else {
            arr_push(evs, ((struct bool_ev) {
                .x = s.p0.x, .y = s.p0.y, .seg = i, .kind = bool_ev_left,
            }));
            arr_push(evs, ((struct bool_ev) {
                .x = s.p1.x, .y = s.p1.y, .seg = i, .kind = bool_ev_right,
            }));
        }
    }
    arr_sort(evs, bool_cmp_ev_static);
}

static size_t bool_probe_vert_left(
        const struct bool_tree *tree,
        const struct bool_seg *segs,
        const bool_ev_arr *evs,
        size_t vert_start,
        int64_t x_s,
        bool_vprobe_arr *vprobes)
{
    size_t i = vert_start;
    while (i < evs->len && evs->v[i].x == x_s && evs->v[i].kind == bool_ev_vert) {
        uint32_t sid = evs->v[i].seg;
        struct bool_seg v = segs[sid];
        int32_t la = 0, lb = 0;
        bool_tree_wind_at_y2(tree, segs, x_s, v.p0.y + v.p1.y, &la, &lb);
        arr_push(vprobes, ((struct bool_vert_probe) {
            .seg = sid, .left_a = la, .left_b = lb,
        }));
        i++;
    }
    return i;
}

static void bool_classify_sloped_batch(
        const struct bool_tree *tree,
        const struct bool_seg *segs,
        const bool_u32_arr *inserted,
        enum poly_bool_op op,
        bool_dir_arr *out_edges)
{
    for (size_t i = 0; i < inserted->len; ++i) {
        struct bool_seg s = segs[inserted->v[i]];
        int32_t above_a = 0, above_b = 0;
        bool_tree_above_wind(tree, s.s_node, &above_a, &above_b);

        bool solid_above = bool_eval(op, above_a > 0, above_b > 0);
        bool solid_below = bool_eval(op, (above_a + s.da) > 0, (above_b + s.db) > 0);
        if (solid_above == solid_below) continue;

        struct bool_dir_seg ds = solid_below
            ? (struct bool_dir_seg) { .u = s.p0, .v = s.p1 }
            : (struct bool_dir_seg) { .u = s.p1, .v = s.p0 };
        arr_push(out_edges, ds);
    }
}

static void bool_classify_vert_batch(
        const struct bool_tree *tree,
        const struct bool_seg *segs,
        const bool_vprobe_arr *vprobes,
        int64_t x_s,
        enum poly_bool_op op,
        bool_dir_arr *out_edges)
{
    for (size_t i = 0; i < vprobes->len; ++i) {
        struct bool_vert_probe vp = vprobes->v[i];
        struct bool_seg v = segs[vp.seg];
        int32_t ra = 0, rb = 0;
        bool_tree_wind_at_y2(tree, segs, x_s, v.p0.y + v.p1.y, &ra, &rb);

        bool solid_left = bool_eval(op, vp.left_a > 0, vp.left_b > 0);
        bool solid_right = bool_eval(op, ra > 0, rb > 0);
        if (solid_left == solid_right) continue;

        struct bool_dir_seg ds = solid_left
            ? (struct bool_dir_seg) { .u = v.p0, .v = v.p1 }
            : (struct bool_dir_seg) { .u = v.p1, .v = v.p0 };
        arr_push(out_edges, ds);
    }
}

// Phase 2 static sweep over fully noded segments:
//   - Non-vertical edges compare solid(above) vs. solid(below = above + d);
//     solid_below -> p0 -> p1 (CW top edge), solid_above -> p1 -> p0 (CW bottom / CCW hole).
//   - Vertical edges probe winding just left of x_s (before removals) vs. just
//     right of x_s (after insertions); solid_left -> p0 -> p1 (downward CW right edge).
static void bool_classify_sweep(
        bool_seg_arr *segs,
        enum poly_bool_op op,
        bool_dir_arr *out_edges)
{
    if (!segs->len) return;

    locus_cleanup(arr_cleanup) bool_ev_arr evs = {0};
    bool_build_sweep_events(segs, &evs);

    locus_cleanup(bool_tree_free) struct bool_tree tree = {0};
    locus_cleanup(arr_cleanup) bool_vprobe_arr vprobes = {0};
    locus_cleanup(arr_cleanup) bool_u32_arr inserted = {0};

    size_t idx = 0;
    while (idx < evs.len) {
        int64_t x_s = evs.v[idx].x;
        arr_clear(&vprobes);
        arr_clear(&inserted);

        size_t right_end = idx;
        while (right_end < evs.len && evs.v[right_end].x == x_s &&
               evs.v[right_end].kind == bool_ev_right)
            right_end++;

        // Sample vertical left-side windings before erasing segments ending at x_s.
        size_t vert_end = bool_probe_vert_left(&tree, segs->v, &evs, right_end, x_s, &vprobes);

        for (; idx < right_end; ++idx) {
            uint32_t sid = evs.v[idx].seg;
            bool_tree_erase(&tree, segs->v[sid].s_node);
            segs->v[sid].s_node = bool_tree_nil;
        }
        idx = vert_end;

        struct bool_sweep_ctx ctx = { .segs = segs->v, .x_s = x_s };
        while (idx < evs.len && evs.v[idx].x == x_s) {
            uint32_t sid = evs.v[idx++].seg;
            struct bool_tree_val val = {
                .seg = sid, .da = segs->v[sid].da, .db = segs->v[sid].db,
            };
            segs->v[sid].s_node = bool_tree_insert(&tree, val, &ctx);
            arr_push(&inserted, sid);
        }

        bool_classify_sloped_batch(&tree, segs->v, &inserted, op, out_edges);
        bool_classify_vert_batch(&tree, segs->v, &vprobes, x_s, op, out_edges);
    }
}
