/* bool.c
   Rémi Attab (remi.attab@gmail.com), 04 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Martinez-Rueda-Feito 2D polygon boolean operations & self-intersection cleanup:
//   0. Quantize A and B onto a [-2^30, +2^30] integer grid and orient rings
//      (outer CW area2 > 0, hole CCW area2 < 0 in Y-down) into p0 < p1 segments.
//   1. Noding (bool_node_all): Bentley-Ottmann sweep + snap-rounding resweeps
//      until zero edge crossings or partial collinear overlaps remain.
//   2. Classification (bool_classify_sweep): static sweep over noded segments
//      accumulating per-polygon winding in an augmented AVL tree to evaluate
//      union / intersect / diff / xor (and poly_clean via self-union).
//   3. Contour chaining (bool_chain_contours): walk kept directed edges into
//      simple rings, resolving degree-4+ pinch corners via sharpest-turn order,
//      simplifying collinear vertices, and dropping sub-ULP slivers.
// See algos/booleans.html (Overview — 2D Polygon Boolean Operations (Union, Subtract, Intersect, XOR))
// and (4. Robustness: Coincident Grid Walls & Snap-Rounding).


// -----------------------------------------------------------------------------
// types & exact arithmetic
// -----------------------------------------------------------------------------

// Coordinates are quantized into [-2^30, +2^30] (~31-bit signed span) so edge
// deltas fit in int32_t-like range and 3-way cross-multiplied sweep predicates
// (num * dx <= ~2^93) fit comfortably in signed __int128 without overflow.
typedef __int128 bool_i128;

constexpr int64_t bool_grid_max = (int64_t) (1LL << 30);
constexpr uint32_t bool_nil = UINT32_MAX;
constexpr size_t bool_max_split_budget = 262144;
constexpr size_t bool_max_noding_passes = 64;

struct bool_pt
{
    int64_t x, y;
};

struct bool_seg
{
    struct bool_pt p0; // p0 < p1 in lexicographic (x, y) order
    struct bool_pt p1;
    int32_t da;        // +1 / -1 for poly A (0 for vertical or poly B)
    int32_t db;        // +1 / -1 for poly B (0 for vertical or poly A)
    uint32_t ver;
    uint32_t s_node;   // active AVL node index or bool_nil
    bool dead;
};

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
    uint32_t ver;
    enum bool_ev_kind kind;
};

struct bool_split
{
    uint32_t seg;
    struct bool_pt pt;
};

struct bool_dir_seg
{
    struct bool_pt u, v;
    uint32_t u_id;
    bool used;
};

struct bool_ring_tmp
{
    uint32_t off, len;
    enum poly_ring_role role;
    int64_t min_x, min_y, max_x, max_y;
    bool_i128 area2;
    bool_i128 abs_area2;
    double rep_x, rep_y;
    bool valid;
    bool is_hole;
};

typedef arr(struct bool_pt) bool_pt_arr;
typedef arr(struct bool_seg) bool_seg_arr;
typedef arr(struct bool_ev) bool_ev_arr;
typedef arr(struct bool_split) bool_split_arr;
typedef arr(struct bool_dir_seg) bool_dir_arr;
typedef arr(uint32_t) bool_u32_arr;
typedef arr(int64_t) bool_i64_arr;

static inline bool bool_pt_eq(struct bool_pt a, struct bool_pt b)
{
    return a.x == b.x && a.y == b.y;
}

static inline int bool_pt_cmp(struct bool_pt a, struct bool_pt b)
{
    if (a.x != b.x) return (a.x < b.x) ? -1 : 1;
    if (a.y != b.y) return (a.y < b.y) ? -1 : 1;
    return 0;
}

static inline bool_i128 bool_cross_i128(
        int64_t ax, int64_t ay, int64_t bx, int64_t by)
{
    return (bool_i128) ax * by - (bool_i128) ay * bx;
}

static inline bool_i128 bool_dot_i128(
        int64_t ax, int64_t ay, int64_t bx, int64_t by)
{
    return (bool_i128) ax * bx + (bool_i128) ay * by;
}

static inline bool_i128 bool_orient_i128(
        struct bool_pt a, struct bool_pt b, struct bool_pt c)
{
    return bool_cross_i128(b.x - a.x, b.y - a.y, c.x - a.x, c.y - a.y);
}

static inline int64_t bool_round_div_i128(bool_i128 num, bool_i128 den)
{
    assert(den > 0);
    if (num >= 0) return (int64_t) ((num + (den / 2)) / den);
    return (int64_t) -(((-num) + (den / 2)) / den);
}

// Canonicalizes segment endpoints so p0 < p1 (strictly left-to-right when dx > 0).
// Vertical segments carry da = db = 0 because they never cross an interior
// scanline x_s; their left/right windings are probed directly in Phase 2.
static struct bool_seg bool_make_canon_seg(
        struct bool_pt u, struct bool_pt v, int32_t da, int32_t db)
{
    if (bool_pt_cmp(u, v) > 0) {
        struct bool_pt tmp = u;
        u = v;
        v = tmp;
    }
    if (u.x == v.x) { da = 0; db = 0; }
    return (struct bool_seg) {
        .p0 = u,
        .p1 = v,
        .da = da,
        .db = db,
        .s_node = bool_nil,
    };
}


// -----------------------------------------------------------------------------
// active edge AVL tree
// -----------------------------------------------------------------------------

struct bool_snode
{
    uint32_t seg;
    uint32_t parent;
    uint32_t left;
    uint32_t right;
    int32_t height;
    int32_t da, db;
    int32_t sub_da, sub_db;
};
typedef arr(struct bool_snode) bool_snode_arr;

struct bool_tree
{
    bool_snode_arr nodes;
    uint32_t root;
    uint32_t free_head;
};

static void bool_tree_init(struct bool_tree *t)
{
    t->nodes = (bool_snode_arr) {0};
    t->root = bool_nil;
    t->free_head = bool_nil;
}

static void bool_tree_free(struct bool_tree *t)
{
    arr_free(&t->nodes);
    t->root = bool_nil;
    t->free_head = bool_nil;
}

// Exact rational y(x_s) comparison between non-vertical active segments:
//   y_a(x_s) = (a.p0.y * dx_a + dy_a * (x_s - a.p0.x)) / dx_a
// Cross-multiplying by positive dx_a * dx_b avoids division/rounding; ties at
// shared endpoints or crossings break by exact slope dy_a * dx_b - dy_b * dx_a.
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

static inline int32_t bool_tree_height(const struct bool_tree *t, uint32_t u)
{
    return (u == bool_nil) ? 0 : t->nodes.v[u].height;
}

static inline int32_t bool_tree_sub_da(const struct bool_tree *t, uint32_t u)
{
    return (u == bool_nil) ? 0 : t->nodes.v[u].sub_da;
}

static inline int32_t bool_tree_sub_db(const struct bool_tree *t, uint32_t u)
{
    return (u == bool_nil) ? 0 : t->nodes.v[u].sub_db;
}

static inline void bool_tree_update(struct bool_tree *t, uint32_t u)
{
    struct bool_snode *n = &t->nodes.v[u];
    int32_t hl = bool_tree_height(t, n->left);
    int32_t hr = bool_tree_height(t, n->right);
    n->height = 1 + locus_max(hl, hr);
    n->sub_da = n->da + bool_tree_sub_da(t, n->left) + bool_tree_sub_da(t, n->right);
    n->sub_db = n->db + bool_tree_sub_db(t, n->left) + bool_tree_sub_db(t, n->right);
}

static uint32_t bool_tree_alloc(
        struct bool_tree *t, uint32_t seg, int32_t da, int32_t db, uint32_t parent)
{
    uint32_t u = bool_nil;
    if (t->free_head != bool_nil) {
        u = t->free_head;
        t->free_head = t->nodes.v[u].left;
    }
    else {
        u = (uint32_t) t->nodes.len;
        arr_push(&t->nodes, (struct bool_snode) {0});
    }

    t->nodes.v[u] = (struct bool_snode) {
        .seg = seg,
        .parent = parent,
        .left = bool_nil,
        .right = bool_nil,
        .height = 1,
        .da = da,
        .db = db,
        .sub_da = da,
        .sub_db = db,
    };
    return u;
}

static void bool_tree_release(struct bool_tree *t, uint32_t u)
{
    t->nodes.v[u].left = t->free_head;
    t->nodes.v[u].right = bool_nil;
    t->nodes.v[u].parent = bool_nil;
    t->free_head = u;
}

static uint32_t bool_tree_rot_left(struct bool_tree *t, uint32_t x)
{
    struct bool_snode *v = t->nodes.v;
    uint32_t y = v[x].right;
    uint32_t b = v[y].left;
    uint32_t p = v[x].parent;

    v[y].left = x;
    v[x].parent = y;
    v[x].right = b;
    if (b != bool_nil) v[b].parent = x;

    v[y].parent = p;
    if (p == bool_nil) t->root = y;
    else if (v[p].left == x) v[p].left = y;
    else v[p].right = y;

    bool_tree_update(t, x);
    bool_tree_update(t, y);
    return y;
}

static uint32_t bool_tree_rot_right(struct bool_tree *t, uint32_t y)
{
    struct bool_snode *v = t->nodes.v;
    uint32_t x = v[y].left;
    uint32_t b = v[x].right;
    uint32_t p = v[y].parent;

    v[x].right = y;
    v[y].parent = x;
    v[y].left = b;
    if (b != bool_nil) v[b].parent = y;

    v[x].parent = p;
    if (p == bool_nil) t->root = x;
    else if (v[p].left == y) v[p].left = x;
    else v[p].right = x;

    bool_tree_update(t, y);
    bool_tree_update(t, x);
    return x;
}

static void bool_tree_rebalance(struct bool_tree *t, uint32_t cur)
{
    while (cur != bool_nil) {
        bool_tree_update(t, cur);
        int32_t bf = bool_tree_height(t, t->nodes.v[cur].left) -
                     bool_tree_height(t, t->nodes.v[cur].right);

        if (bf > 1) {
            uint32_t l = t->nodes.v[cur].left;
            if (bool_tree_height(t, t->nodes.v[l].left) <
                bool_tree_height(t, t->nodes.v[l].right)) {
                bool_tree_rot_left(t, l);
            }
            cur = bool_tree_rot_right(t, cur);
        }
        else if (bf < -1) {
            uint32_t r = t->nodes.v[cur].right;
            if (bool_tree_height(t, t->nodes.v[r].right) <
                bool_tree_height(t, t->nodes.v[r].left)) {
                bool_tree_rot_right(t, r);
            }
            cur = bool_tree_rot_left(t, cur);
        }

        cur = t->nodes.v[cur].parent;
    }
}

static uint32_t bool_tree_insert(
        struct bool_tree *t, struct bool_seg *segs, uint32_t seg_id, int64_t x_s)
{
    uint32_t cur = t->root;
    uint32_t parent = bool_nil;
    bool go_left = false;

    while (cur != bool_nil) {
        parent = cur;
        int c = bool_seg_cmp(segs[seg_id], segs[t->nodes.v[cur].seg], x_s);
        if (c < 0) {
            go_left = true;
            cur = t->nodes.v[cur].left;
        }
        else {
            go_left = false;
            cur = t->nodes.v[cur].right;
        }
    }

    uint32_t u = bool_tree_alloc(t, seg_id, segs[seg_id].da, segs[seg_id].db, parent);
    segs[seg_id].s_node = u;

    if (parent == bool_nil) t->root = u;
    else if (go_left) t->nodes.v[parent].left = u;
    else t->nodes.v[parent].right = u;

    bool_tree_rebalance(t, parent);
    return u;
}

static void bool_tree_erase(
        struct bool_tree *t, struct bool_seg *segs, uint32_t seg_id)
{
    uint32_t u = segs[seg_id].s_node;
    if (u == bool_nil) return;
    segs[seg_id].s_node = bool_nil;

    if (t->nodes.v[u].left != bool_nil && t->nodes.v[u].right != bool_nil) {
        uint32_t succ = t->nodes.v[u].right;
        while (t->nodes.v[succ].left != bool_nil)
            succ = t->nodes.v[succ].left;

        uint32_t succ_seg = t->nodes.v[succ].seg;
        t->nodes.v[u].seg = succ_seg;
        t->nodes.v[u].da = t->nodes.v[succ].da;
        t->nodes.v[u].db = t->nodes.v[succ].db;
        segs[succ_seg].s_node = u;
        u = succ;
    }

    uint32_t child = (t->nodes.v[u].left != bool_nil)
        ? t->nodes.v[u].left
        : t->nodes.v[u].right;
    uint32_t p = t->nodes.v[u].parent;

    if (child != bool_nil) t->nodes.v[child].parent = p;
    if (p == bool_nil) t->root = child;
    else if (t->nodes.v[p].left == u) t->nodes.v[p].left = child;
    else t->nodes.v[p].right = child;

    bool_tree_release(t, u);
    bool_tree_rebalance(t, p);
}

static uint32_t bool_tree_first(const struct bool_tree *t)
{
    uint32_t cur = t->root;
    while (cur != bool_nil && t->nodes.v[cur].left != bool_nil)
        cur = t->nodes.v[cur].left;
    return cur;
}

static uint32_t bool_tree_prev(const struct bool_tree *t, uint32_t u)
{
    if (u == bool_nil) return bool_nil;
    const struct bool_snode *v = t->nodes.v;

    if (v[u].left != bool_nil) {
        u = v[u].left;
        while (v[u].right != bool_nil) u = v[u].right;
        return u;
    }

    uint32_t p = v[u].parent;
    while (p != bool_nil && u == v[p].left) {
        u = p;
        p = v[p].parent;
    }
    return p;
}

static uint32_t bool_tree_next(const struct bool_tree *t, uint32_t u)
{
    if (u == bool_nil) return bool_nil;
    const struct bool_snode *v = t->nodes.v;

    if (v[u].right != bool_nil) {
        u = v[u].right;
        while (v[u].left != bool_nil) u = v[u].left;
        return u;
    }

    uint32_t p = v[u].parent;
    while (p != bool_nil && u == v[p].right) {
        u = p;
        p = v[p].parent;
    }
    return p;
}

static uint32_t bool_tree_lower_bound(
        const struct bool_tree *t, const struct bool_seg *segs,
        int64_t x_s, int64_t y_lo)
{
    uint32_t ans = bool_nil;
    uint32_t cur = t->root;
    while (cur != bool_nil) {
        struct bool_seg e = segs[t->nodes.v[cur].seg];
        int64_t dx = e.p1.x - e.p0.x;
        int64_t dy = e.p1.y - e.p0.y;
        bool_i128 num = (bool_i128) e.p0.y * dx + (bool_i128) dy * (x_s - e.p0.x);
        if (num >= (bool_i128) y_lo * dx) {
            ans = cur;
            cur = t->nodes.v[cur].left;
        }
        else {
            cur = t->nodes.v[cur].right;
        }
    }
    return ans;
}

// Sums winding deltas strictly above node u (smaller Y in Y-down) in O(log n)
// using augmented subtree totals sub_da/sub_db.
static void bool_tree_above_wind(
        const struct bool_tree *t, uint32_t u, int32_t *out_a, int32_t *out_b)
{
    int32_t wa = bool_tree_sub_da(t, t->nodes.v[u].left);
    int32_t wb = bool_tree_sub_db(t, t->nodes.v[u].left);

    uint32_t cur = u;
    uint32_t p = t->nodes.v[cur].parent;
    while (p != bool_nil) {
        if (cur == t->nodes.v[p].right) {
            wa += t->nodes.v[p].da + bool_tree_sub_da(t, t->nodes.v[p].left);
            wb += t->nodes.v[p].db + bool_tree_sub_db(t, t->nodes.v[p].left);
        }
        cur = p;
        p = t->nodes.v[cur].parent;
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

    while (cur != bool_nil) {
        struct bool_seg e = segs[t->nodes.v[cur].seg];
        int64_t dx = e.p1.x - e.p0.x;
        int64_t dy = e.p1.y - e.p0.y;
        bool_i128 num2 = (bool_i128) 2 * ((bool_i128) e.p0.y * dx + (bool_i128) dy * (x_s - e.p0.x));

        if (num2 < (bool_i128) y_mid2 * dx) {
            wa += t->nodes.v[cur].da + bool_tree_sub_da(t, t->nodes.v[cur].left);
            wb += t->nodes.v[cur].db + bool_tree_sub_db(t, t->nodes.v[cur].left);
            cur = t->nodes.v[cur].right;
        }
        else {
            cur = t->nodes.v[cur].left;
        }
    }

    *out_a = wa;
    *out_b = wb;
}


// -----------------------------------------------------------------------------
// input validation, quantization, & ring normalization
// -----------------------------------------------------------------------------

static bool bool_validate_poly(const struct poly *poly)
{
    if (!poly) return true;
    for (size_t i = 0; i < poly->rings.len; ++i) {
        if (!poly_ring_valid(poly, (uint32_t) i)) return false;
        struct poly_ring r = poly->rings.v[i];
        for (uint32_t j = 0; j < r.len; ++j) {
            if (!pt2_finite(poly->verts.v[r.off + j])) return false;
        }
    }
    return true;
}

static void bool_expand_poly_bounds(
        const struct poly *poly,
        bool *any, double *min_x, double *min_y, double *max_x, double *max_y)
{
    if (!poly) return;
    for (size_t i = 0; i < poly->rings.len; ++i) {
        struct poly_ring r = poly->rings.v[i];
        if (r.len < 3) continue;
        for (uint32_t j = 0; j < r.len; ++j) {
            struct pt2 p = poly->verts.v[r.off + j];
            if (!*any) {
                *min_x = *max_x = p.x;
                *min_y = *max_y = p.y;
                *any = true;
            }
            else {
                *min_x = locus_min(*min_x, p.x);
                *min_y = locus_min(*min_y, p.y);
                *max_x = locus_max(*max_x, p.x);
                *max_y = locus_max(*max_y, p.y);
            }
        }
    }
}

static inline struct bool_pt bool_quantize_pt(
        struct pt2 p, double cx, double cy, double half_span)
{
    double sx = ((p.x - cx) / half_span) * (double) bool_grid_max;
    double sy = ((p.y - cy) / half_span) * (double) bool_grid_max;
    return (struct bool_pt) {
        .x = i64_clamp(llround(sx), -bool_grid_max, bool_grid_max),
        .y = i64_clamp(llround(sy), -bool_grid_max, bool_grid_max),
    };
}

static inline struct pt2 bool_unquantize_pt(
        struct bool_pt p, double cx, double cy, double half_span)
{
    return make_pt2(
            cx + ((double) p.x / (double) bool_grid_max) * half_span,
            cy + ((double) p.y / (double) bool_grid_max) * half_span);
}

static bool_i128 bool_qring_area2(const struct bool_pt *pts, uint32_t len)
{
    if (len < 3) return 0;
    struct bool_pt o = pts[0];
    bool_i128 sum = 0;
    for (uint32_t i = 1; i + 1 < len; ++i) {
        sum += bool_cross_i128(
                pts[i].x - o.x, pts[i].y - o.y,
                pts[i + 1].x - o.x, pts[i + 1].y - o.y);
    }
    return sum;
}

static void bool_qring_interior_pt(
        const struct bool_pt *pts, uint32_t len, double *out_x, double *out_y)
{
    int64_t y_min = pts[0].y;
    for (uint32_t i = 1; i < len; ++i)
        if (pts[i].y < y_min) y_min = pts[i].y;

    int64_t y_next = INT64_MAX;
    for (uint32_t i = 0; i < len; ++i)
        if (pts[i].y > y_min && pts[i].y < y_next) y_next = pts[i].y;

    if (y_next == INT64_MAX) {
        *out_x = (double) pts[0].x;
        *out_y = (double) pts[0].y;
        return;
    }

    // Half-integer y_mid avoids hitting any integer vertex while staying inside [y_min, y_next].
    double y_mid = (double) y_min + 0.5;
    double stack_xs[poly_stack_rings] = {0};
    locus_cleanup(arr_cleanup) arr(double) heap_xs = {0};
    size_t count = 0;

    for (uint32_t j = 0, k = len - 1; j < len; k = j++) {
        struct bool_pt a = pts[k];
        struct bool_pt b = pts[j];
        if ((a.y > y_min) != (b.y > y_min)) {
            double x_int = (double) a.x +
                (y_mid - (double) a.y) * (double) (b.x - a.x) / (double) (b.y - a.y);
            if (!isfinite(x_int)) continue;
            if (heap_xs.len) {
                arr_push(&heap_xs, x_int);
            }
            else if (count < array_len(stack_xs)) {
                stack_xs[count++] = x_int;
            }
            else {
                arr_append(&heap_xs, stack_xs, count);
                arr_push(&heap_xs, x_int);
            }
        }
    }

    double *xs = heap_xs.len ? heap_xs.v : stack_xs;
    size_t n = heap_xs.len ? heap_xs.len : count;
    if (n < 2) {
        *out_x = (double) pts[0].x;
        *out_y = (double) pts[0].y;
        return;
    }

    poly_sort_f64(xs, n);
    for (size_t i = 0; i + 1 < n; i += 2) {
        if (xs[i + 1] > xs[i]) {
            *out_x = 0.5 * xs[i] + 0.5 * xs[i + 1];
            *out_y = y_mid;
            return;
        }
    }

    *out_x = (double) pts[0].x;
    *out_y = (double) pts[0].y;
}

static bool bool_qring_ray_contains(
        const struct bool_pt *pts, uint32_t len, double px, double py)
{
    bool inside = false;
    for (uint32_t j = 0, k = len - 1; j < len; k = j++) {
        double ay = (double) pts[k].y;
        double by = (double) pts[j].y;
        if ((ay > py) != (by > py)) {
            double x_int = (double) pts[k].x +
                (py - ay) * (double) (pts[j].x - pts[k].x) / (by - ay);
            if (px < x_int) inside = !inside;
        }
    }
    return inside;
}

static void bool_reverse_qpts(struct bool_pt *pts, uint32_t len)
{
    for (uint32_t a = 0, b = len - 1; a < b; ++a, --b) {
        struct bool_pt tmp = pts[a];
        pts[a] = pts[b];
        pts[b] = tmp;
    }
}

static void bool_emit_poly_segs(
        const struct poly *poly,
        int poly_idx,
        double cx, double cy, double half_span,
        bool_seg_arr *segs)
{
    if (!poly || !poly->rings.len) return;

    locus_cleanup(arr_cleanup) bool_pt_arr qpts = {0};
    locus_cleanup(arr_cleanup) arr(struct bool_ring_tmp) meta = {0};
    arr_reserve(&meta, poly->rings.len);

    for (size_t i = 0; i < poly->rings.len; ++i) {
        struct poly_ring r = poly->rings.v[i];
        if (r.len < 3) continue;

        size_t off = qpts.len;
        for (uint32_t j = 0; j < r.len; ++j) {
            struct bool_pt qp = bool_quantize_pt(poly->verts.v[r.off + j], cx, cy, half_span);
            if (qpts.len > off && bool_pt_eq(qpts.v[qpts.len - 1], qp)) continue;
            arr_push(&qpts, qp);
        }
        while (qpts.len > off + 1 && bool_pt_eq(qpts.v[qpts.len - 1], qpts.v[off]))
            qpts.len--;

        uint32_t len = (uint32_t) (qpts.len - off);
        if (len < 3) { qpts.len = off; continue; }

        bool_i128 area2 = bool_qring_area2(qpts.v + off, len);
        if (area2 == 0) { qpts.len = off; continue; }

        int64_t rx0 = qpts.v[off].x, rx1 = rx0;
        int64_t ry0 = qpts.v[off].y, ry1 = ry0;
        for (uint32_t j = 1; j < len; ++j) {
            struct bool_pt p = qpts.v[off + j];
            rx0 = locus_min(rx0, p.x);
            rx1 = locus_max(rx1, p.x);
            ry0 = locus_min(ry0, p.y);
            ry1 = locus_max(ry1, p.y);
        }

        double rep_x = 0.0, rep_y = 0.0;
        if (r.role == poly_ring_auto)
            bool_qring_interior_pt(qpts.v + off, len, &rep_x, &rep_y);

        arr_push(&meta, (struct bool_ring_tmp) {
            .off = (uint32_t) off,
            .len = len,
            .role = r.role,
            .min_x = rx0,
            .min_y = ry0,
            .max_x = rx1,
            .max_y = ry1,
            .area2 = area2,
            .abs_area2 = (area2 < 0) ? -area2 : area2,
            .rep_x = rep_x,
            .rep_y = rep_y,
            .valid = true,
        });
    }

    for (size_t i = 0; i < meta.len; ++i) {
        if (!meta.v[i].valid) continue;
        if (meta.v[i].role == poly_ring_outer) { meta.v[i].is_hole = false; continue; }
        if (meta.v[i].role == poly_ring_hole) { meta.v[i].is_hole = true; continue; }

        size_t depth = 0;
        for (size_t j = 0; j < meta.len; ++j) {
            if (j == i || !meta.v[j].valid) continue;
            if (meta.v[j].abs_area2 <= meta.v[i].abs_area2) continue;
            if (meta.v[i].rep_x < (double) meta.v[j].min_x ||
                meta.v[i].rep_x > (double) meta.v[j].max_x ||
                meta.v[i].rep_y < (double) meta.v[j].min_y ||
                meta.v[i].rep_y > (double) meta.v[j].max_y)
                continue;
            if (bool_qring_ray_contains(
                    qpts.v + meta.v[j].off, meta.v[j].len,
                    meta.v[i].rep_x, meta.v[i].rep_y))
                depth++;
        }
        meta.v[i].is_hole = (depth % 2) != 0;
    }

    for (size_t i = 0; i < meta.len; ++i) {
        struct bool_ring_tmp *rm = &meta.v[i];
        if (!rm->valid) continue;

        // Orient outer CW (area2 > 0) and holes CCW (area2 < 0).
        bool want_flip = rm->is_hole ? (rm->area2 > 0) : (rm->area2 < 0);
        if (want_flip) bool_reverse_qpts(qpts.v + rm->off, rm->len);

        const struct bool_pt *rp = qpts.v + rm->off;
        for (uint32_t j = 0; j < rm->len; ++j) {
            struct bool_pt u = rp[j];
            struct bool_pt v = rp[(j + 1 == rm->len) ? 0 : (j + 1)];
            if (bool_pt_eq(u, v)) continue;

            int32_t delta = (u.x == v.x) ? 0 : ((u.x < v.x) ? 1 : -1);
            int32_t da = (poly_idx == 0) ? delta : 0;
            int32_t db = (poly_idx == 1) ? delta : 0;
            arr_push(segs, bool_make_canon_seg(u, v, da, db));
        }
    }
}

static int bool_cmp_seg_lex(const void *pa, const void *pb)
{
    const struct bool_seg *a = pa;
    const struct bool_seg *b = pb;
    int c0 = bool_pt_cmp(a->p0, b->p0);
    if (c0 != 0) return c0;
    return bool_pt_cmp(a->p1, b->p1);
}

// Compacts dead/zero-length segments, sorts lexicographically by (p0, p1), and
// merges coincident edges by summing (da, db) so opposite-winding overlaps
// cancel out cleanly.
static void bool_compact_dedup_segs(bool_seg_arr *segs)
{
    size_t keep = 0;
    for (size_t i = 0; i < segs->len; ++i) {
        struct bool_seg s = segs->v[i];
        if (s.dead || bool_pt_eq(s.p0, s.p1)) continue;
        s.s_node = bool_nil;
        s.ver = 0;
        segs->v[keep++] = s;
    }
    segs->len = keep;
    if (!segs->len) return;

    qsort(segs->v, segs->len, sizeof(segs->v[0]), bool_cmp_seg_lex);

    size_t write = 0;
    for (size_t i = 0; i < segs->len; ) {
        struct bool_seg merged = segs->v[i];
        size_t j = i + 1;
        while (j < segs->len &&
               bool_pt_eq(merged.p0, segs->v[j].p0) &&
               bool_pt_eq(merged.p1, segs->v[j].p1)) {
            merged.da += segs->v[j].da;
            merged.db += segs->v[j].db;
            j++;
        }
        bool is_vert = (merged.p0.x == merged.p1.x);
        if (is_vert || merged.da != 0 || merged.db != 0)
            segs->v[write++] = merged;
        i = j;
    }
    segs->len = write;
}


// -----------------------------------------------------------------------------
// phase 1: sweep-line subdivision (noding)
// -----------------------------------------------------------------------------

static bool bool_ev_less(struct bool_ev a, struct bool_ev b)
{
    if (a.x != b.x) return a.x < b.x;
    if (a.kind != b.kind) return a.kind < b.kind;
    if (a.y != b.y) return a.y < b.y;
    return a.seg < b.seg;
}

static void bool_heap_push(bool_ev_arr *heap, struct bool_ev ev)
{
    size_t i = heap->len;
    arr_push(heap, ev);
    while (i > 0) {
        size_t p = (i - 1) / 2;
        if (!bool_ev_less(heap->v[i], heap->v[p])) break;
        struct bool_ev tmp = heap->v[i];
        heap->v[i] = heap->v[p];
        heap->v[p] = tmp;
        i = p;
    }
}

static struct bool_ev bool_heap_pop(bool_ev_arr *heap)
{
    struct bool_ev top = heap->v[0];
    heap->len--;
    if (heap->len > 0) {
        heap->v[0] = heap->v[heap->len];
        size_t i = 0;
        while (true) {
            size_t l = 2 * i + 1;
            size_t r = l + 1;
            size_t best = i;
            if (l < heap->len && bool_ev_less(heap->v[l], heap->v[best])) best = l;
            if (r < heap->len && bool_ev_less(heap->v[r], heap->v[best])) best = r;
            if (best == i) break;
            struct bool_ev tmp = heap->v[i];
            heap->v[i] = heap->v[best];
            heap->v[best] = tmp;
            i = best;
        }
    }
    return top;
}

static int bool_cmp_i64(const void *pa, const void *pb)
{
    int64_t a = *(const int64_t *) pa;
    int64_t b = *(const int64_t *) pb;
    return (a > b) - (a < b);
}

static size_t bool_dedup_i64(bool_i64_arr *vals)
{
    if (!vals->len) return 0;
    qsort(vals->v, vals->len, sizeof(vals->v[0]), bool_cmp_i64);
    size_t w = 1;
    for (size_t i = 1; i < vals->len; ++i) {
        if (vals->v[i] != vals->v[w - 1]) vals->v[w++] = vals->v[i];
    }
    vals->len = w;
    return w;
}

// Splits an active/future segment at intersection xpt > x_s immediately; if
// grid rounding perturbs slope (non_collinear), marks need_resweep and
// reinserts at x_s when needed so stale heap events skip via version mismatch.
static bool bool_split_future_seg(
        bool_seg_arr *segs,
        bool_ev_arr *heap,
        struct bool_tree *tree,
        uint32_t seg_id,
        struct bool_pt xpt,
        int64_t x_s,
        bool *need_resweep,
        size_t *splits,
        size_t split_budget)
{
    struct bool_seg s = segs->v[seg_id];
    if (s.dead || bool_pt_eq(xpt, s.p0) || bool_pt_eq(xpt, s.p1)) return true;

    (*splits)++;
    if (*splits > split_budget) return false;

    bool non_collinear = (bool_orient_i128(s.p0, xpt, s.p1) != 0);
    if (non_collinear) *need_resweep = true;

    bool need_reinsert = (s.p0.x == x_s && non_collinear && s.s_node != bool_nil);
    if (need_reinsert) bool_tree_erase(tree, segs->v, seg_id);

    segs->v[seg_id].p1 = xpt;
    segs->v[seg_id].ver++;
    uint32_t new_ver = segs->v[seg_id].ver;

    if (need_reinsert) bool_tree_insert(tree, segs->v, seg_id, x_s);

    bool_heap_push(heap, (struct bool_ev) {
        .x = xpt.x,
        .y = xpt.y,
        .seg = seg_id,
        .ver = new_ver,
        .kind = bool_ev_right,
    });

    struct bool_seg right = bool_make_canon_seg(xpt, s.p1, s.da, s.db);
    if (!bool_pt_eq(right.p0, right.p1)) {
        uint32_t r_id = (uint32_t) segs->len;
        arr_push(segs, right);
        if (right.p0.x == right.p1.x) {
            bool_heap_push(heap, (struct bool_ev) {
                .x = right.p0.x,
                .y = right.p0.y,
                .seg = r_id,
                .ver = 0,
                .kind = bool_ev_vert,
            });
        }
        else {
            bool_heap_push(heap, (struct bool_ev) {
                .x = right.p0.x,
                .y = right.p0.y,
                .seg = r_id,
                .ver = 0,
                .kind = bool_ev_left,
            });
            bool_heap_push(heap, (struct bool_ev) {
                .x = right.p1.x,
                .y = right.p1.y,
                .seg = r_id,
                .ver = 0,
                .kind = bool_ev_right,
            });
        }
    }

    return true;
}

static bool bool_record_split(
        bool_seg_arr *segs,
        bool_ev_arr *heap,
        struct bool_tree *tree,
        bool_split_arr *pending,
        uint32_t seg_id,
        struct bool_pt xpt,
        int64_t x_s,
        bool *need_resweep,
        size_t *splits,
        size_t split_budget)
{
    struct bool_seg s = segs->v[seg_id];
    if (s.dead || bool_pt_eq(xpt, s.p0) || bool_pt_eq(xpt, s.p1)) return true;

    if (xpt.x > x_s && s.p0.x < xpt.x) {
        return bool_split_future_seg(
                segs, heap, tree, seg_id, xpt, x_s, need_resweep, splits, split_budget);
    }

    (*splits)++;
    if (*splits > split_budget) return false;
    arr_push(pending, (struct bool_split) { .seg = seg_id, .pt = xpt });
    *need_resweep = true;
    return true;
}

// Exact intersection & collinear overlap test between active segments a and b.
// Intersections split both segments on the integer grid (clamped to overlap box);
// collinear overlaps split at interior endpoints so coincident sub-segments merge.
// See algos/booleans.html (1. Step 1 — Sweep Left-to-Right & Subdivide All Crossings).
static bool bool_check_pair(
        bool_seg_arr *segs,
        bool_ev_arr *heap,
        struct bool_tree *tree,
        bool_split_arr *pending,
        uint32_t a_id,
        uint32_t b_id,
        int64_t x_s,
        bool *need_resweep,
        size_t *splits,
        size_t split_budget)
{
    if (a_id == b_id || a_id == bool_nil || b_id == bool_nil) return true;
    struct bool_seg a = segs->v[a_id];
    struct bool_seg b = segs->v[b_id];
    if (a.dead || b.dead) return true;

    int64_t a_min_y = locus_min(a.p0.y, a.p1.y);
    int64_t a_max_y = locus_max(a.p0.y, a.p1.y);
    int64_t b_min_y = locus_min(b.p0.y, b.p1.y);
    int64_t b_max_y = locus_max(b.p0.y, b.p1.y);

    if (a.p1.x < b.p0.x || b.p1.x < a.p0.x || a_max_y < b_min_y || b_max_y < a_min_y)
        return true;

    int64_t rx = a.p1.x - a.p0.x;
    int64_t ry = a.p1.y - a.p0.y;
    int64_t sx = b.p1.x - b.p0.x;
    int64_t sy = b.p1.y - b.p0.y;
    int64_t qpx = b.p0.x - a.p0.x;
    int64_t qpy = b.p0.y - a.p0.y;

    bool_i128 denom = bool_cross_i128(rx, ry, sx, sy);
    if (denom == 0) {
        if (bool_cross_i128(qpx, qpy, rx, ry) != 0) return true;
        int64_t lo = locus_max(a.p0.x, b.p0.x);
        int64_t hi = locus_min(a.p1.x, b.p1.x);
        if (lo >= hi) return true;

        if (a.p0.x < b.p0.x && b.p0.x < a.p1.x) {
            if (!bool_record_split(
                    segs, heap, tree, pending, a_id, b.p0, x_s,
                    need_resweep, splits, split_budget))
                return false;
        }
        if (a.p0.x < b.p1.x && b.p1.x < a.p1.x) {
            if (!bool_record_split(
                    segs, heap, tree, pending, a_id, b.p1, x_s,
                    need_resweep, splits, split_budget))
                return false;
        }
        if (b.p0.x < a.p0.x && a.p0.x < b.p1.x) {
            if (!bool_record_split(
                    segs, heap, tree, pending, b_id, a.p0, x_s,
                    need_resweep, splits, split_budget))
                return false;
        }
        if (b.p0.x < a.p1.x && a.p1.x < b.p1.x) {
            if (!bool_record_split(
                    segs, heap, tree, pending, b_id, a.p1, x_s,
                    need_resweep, splits, split_budget))
                return false;
        }
        return true;
    }

    bool_i128 t_num = bool_cross_i128(qpx, qpy, sx, sy);
    bool_i128 u_num = bool_cross_i128(qpx, qpy, rx, ry);
    if (denom < 0) {
        denom = -denom;
        t_num = -t_num;
        u_num = -u_num;
    }

    if (t_num < 0 || t_num > denom || u_num < 0 || u_num > denom) return true;
    if ((t_num == 0 || t_num == denom) && (u_num == 0 || u_num == denom)) return true;

    struct bool_pt xpt = {
        .x = a.p0.x + bool_round_div_i128(t_num * rx, denom),
        .y = a.p0.y + bool_round_div_i128(t_num * ry, denom),
    };
    int64_t box_x0 = locus_max(a.p0.x, b.p0.x);
    int64_t box_x1 = locus_min(a.p1.x, b.p1.x);
    int64_t box_y0 = locus_max(a_min_y, b_min_y);
    int64_t box_y1 = locus_min(a_max_y, b_max_y);
    xpt.x = i64_clamp(xpt.x, box_x0, box_x1);
    xpt.y = i64_clamp(xpt.y, box_y0, box_y1);

    if (!bool_record_split(
            segs, heap, tree, pending, a_id, xpt, x_s, need_resweep, splits, split_budget))
        return false;
    if (!bool_record_split(
            segs, heap, tree, pending, b_id, xpt, x_s, need_resweep, splits, split_budget))
        return false;
    return true;
}

// Splits a continuing non-vertical segment passing through x_s at y_pt (due to
// a vertical segment crossing or another edge's endpoint touching its interior).
static bool bool_split_continuing_at_xs(
        bool_seg_arr *segs,
        bool_ev_arr *heap,
        struct bool_tree *tree,
        uint32_t seg_id,
        int64_t x_s,
        int64_t y_pt,
        bool insert_right_now,
        bool_u32_arr *vert_segs,
        bool_i64_arr *vert_ys,
        bool *need_resweep,
        size_t *splits,
        size_t split_budget)
{
    struct bool_seg s = segs->v[seg_id];
    if (s.dead || s.p0.x >= x_s || s.p1.x <= x_s) return true;

    struct bool_pt xpt = { .x = x_s, .y = y_pt };
    if (bool_pt_eq(xpt, s.p0) || bool_pt_eq(xpt, s.p1)) return true;

    (*splits)++;
    if (*splits > split_budget) return false;

    if (bool_orient_i128(s.p0, xpt, s.p1) != 0) *need_resweep = true;

    bool_tree_erase(tree, segs->v, seg_id);
    segs->v[seg_id].dead = true;
    segs->v[seg_id].ver++;

    struct bool_seg left = bool_make_canon_seg(s.p0, xpt, s.da, s.db);
    if (!bool_pt_eq(left.p0, left.p1)) arr_push(segs, left);

    struct bool_seg right = bool_make_canon_seg(xpt, s.p1, s.da, s.db);
    if (!bool_pt_eq(right.p0, right.p1)) {
        uint32_t r_id = (uint32_t) segs->len;
        arr_push(segs, right);

        if (right.p0.x == right.p1.x) {
            arr_push(vert_segs, r_id);
            arr_push(vert_ys, right.p0.y);
            arr_push(vert_ys, right.p1.y);
        }
        else if (insert_right_now) {
            bool_tree_insert(tree, segs->v, r_id, x_s);
            bool_heap_push(heap, (struct bool_ev) {
                .x = right.p1.x,
                .y = right.p1.y,
                .seg = r_id,
                .ver = 0,
                .kind = bool_ev_right,
            });
        }
        else {
            bool_heap_push(heap, (struct bool_ev) {
                .x = right.p0.x,
                .y = right.p0.y,
                .seg = r_id,
                .ver = 0,
                .kind = bool_ev_left,
            });
            bool_heap_push(heap, (struct bool_ev) {
                .x = right.p1.x,
                .y = right.p1.y,
                .seg = r_id,
                .ver = 0,
                .kind = bool_ev_right,
            });
        }
    }

    return true;
}

// Orders batched pending splits per segment by dot-product projection along
// (dx, dy) via qsort_r so slices advance monotonically from p0 to p1.
static int bool_cmp_split_by_seg(const void *pa, const void *pb, void *ctx)
{
    const struct bool_split *a = pa;
    const struct bool_split *b = pb;
    if (a->seg != b->seg) return (a->seg < b->seg) ? -1 : 1;

    const struct bool_seg *segs = ctx;
    struct bool_seg s = segs[a->seg];
    int64_t dx = s.p1.x - s.p0.x;
    int64_t dy = s.p1.y - s.p0.y;
    bool_i128 da = bool_dot_i128(a->pt.x - s.p0.x, a->pt.y - s.p0.y, dx, dy);
    bool_i128 db = bool_dot_i128(b->pt.x - s.p0.x, b->pt.y - s.p0.y, dx, dy);
    if (da != db) return (da < db) ? -1 : 1;
    return bool_pt_cmp(a->pt, b->pt);
}

static bool bool_apply_pending_splits(
        bool_seg_arr *segs,
        bool_split_arr *pending,
        size_t *splits,
        size_t split_budget)
{
    if (!pending->len) return true;

    qsort_r(pending->v, pending->len, sizeof(pending->v[0]),
            bool_cmp_split_by_seg, segs->v);

    size_t i = 0;
    while (i < pending->len) {
        uint32_t sid = pending->v[i].seg;
        size_t j = i + 1;
        while (j < pending->len && pending->v[j].seg == sid) j++;

        struct bool_seg s = segs->v[sid];
        if (!s.dead) {
            segs->v[sid].dead = true;
            struct bool_pt cur = s.p0;
            for (size_t k = i; k < j; ++k) {
                struct bool_pt nxt = pending->v[k].pt;
                if (bool_pt_eq(nxt, cur) || bool_pt_eq(nxt, s.p1)) continue;
                arr_push(segs, bool_make_canon_seg(cur, nxt, s.da, s.db));
                cur = nxt;
                if (*splits > split_budget) return false;
            }
            if (!bool_pt_eq(cur, s.p1))
                arr_push(segs, bool_make_canon_seg(cur, s.p1, s.da, s.db));
        }
        i = j;
    }

    arr_clear(pending);
    return true;
}

// Bentley-Ottmann noding sweep at x_s in strict order:
//   1. Removals (right)  2. Verticals (vert)  3. Insertions (left)
//   4. Continuing edges through endpoint y_pts  5. Vertical subdivides.
// Snap-rounded splits at/behind x_s queue into pending (need_resweep = true)
// and slice after the sweep.
static bool bool_noding_pass(
        bool_seg_arr *segs,
        bool *need_resweep,
        size_t *splits,
        size_t split_budget)
{
    *need_resweep = false;
    if (!segs->len) return true;

    locus_cleanup(arr_cleanup) bool_ev_arr heap = {0};
    arr_reserve(&heap, segs->len * 2);
    for (uint32_t i = 0; i < (uint32_t) segs->len; ++i) {
        struct bool_seg s = segs->v[i];
        if (s.p0.x == s.p1.x) {
            bool_heap_push(&heap, (struct bool_ev) {
                .x = s.p0.x, .y = s.p0.y, .seg = i, .ver = 0, .kind = bool_ev_vert,
            });
        }
        else {
            bool_heap_push(&heap, (struct bool_ev) {
                .x = s.p0.x, .y = s.p0.y, .seg = i, .ver = 0, .kind = bool_ev_left,
            });
            bool_heap_push(&heap, (struct bool_ev) {
                .x = s.p1.x, .y = s.p1.y, .seg = i, .ver = 0, .kind = bool_ev_right,
            });
        }
    }

    locus_cleanup(bool_tree_free) struct bool_tree tree;
    bool_tree_init(&tree);

    locus_cleanup(arr_cleanup) bool_split_arr pending = {0};
    locus_cleanup(arr_cleanup) bool_i64_arr y_pts = {0};
    locus_cleanup(arr_cleanup) bool_i64_arr vert_ys = {0};
    locus_cleanup(arr_cleanup) bool_u32_arr vert_segs = {0};
    locus_cleanup(arr_cleanup) bool_u32_arr hit_segs = {0};

    while (heap.len > 0) {
        int64_t x_s = heap.v[0].x;
        arr_clear(&y_pts);
        arr_clear(&vert_ys);
        arr_clear(&vert_segs);

        // 1. Removals at x_s.
        while (heap.len > 0 && heap.v[0].x == x_s && heap.v[0].kind == bool_ev_right) {
            struct bool_ev ev = bool_heap_pop(&heap);
            struct bool_seg s = segs->v[ev.seg];
            if (s.dead || ev.ver != s.ver || s.s_node == bool_nil) continue;

            arr_push(&y_pts, s.p1.y);
            uint32_t prev = bool_tree_prev(&tree, s.s_node);
            uint32_t next = bool_tree_next(&tree, s.s_node);
            uint32_t prev_seg = (prev != bool_nil) ? tree.nodes.v[prev].seg : bool_nil;
            uint32_t next_seg = (next != bool_nil) ? tree.nodes.v[next].seg : bool_nil;

            bool_tree_erase(&tree, segs->v, ev.seg);

            if (prev_seg != bool_nil && next_seg != bool_nil) {
                if (!bool_check_pair(
                        segs, &heap, &tree, &pending, prev_seg, next_seg,
                        x_s, need_resweep, splits, split_budget))
                    return false;
            }
        }

        // 2. Vertical segments at x_s.
        while (heap.len > 0 && heap.v[0].x == x_s && heap.v[0].kind == bool_ev_vert) {
            struct bool_ev ev = bool_heap_pop(&heap);
            struct bool_seg v = segs->v[ev.seg];
            if (v.dead || ev.ver != v.ver) continue;

            arr_push(&vert_segs, ev.seg);
            arr_push(&y_pts, v.p0.y);
            arr_push(&y_pts, v.p1.y);
            arr_push(&vert_ys, v.p0.y);
            arr_push(&vert_ys, v.p1.y);

            arr_clear(&hit_segs);
            // If an earlier snap-rounded split inverted active tree order, fall back
            // to an in-order scan without early break so no crossing is missed.
            uint32_t cur = *need_resweep
                ? bool_tree_first(&tree)
                : bool_tree_lower_bound(&tree, segs->v, x_s, v.p0.y);
            while (cur != bool_nil) {
                uint32_t h_id = tree.nodes.v[cur].seg;
                struct bool_seg h = segs->v[h_id];
                int64_t dx = h.p1.x - h.p0.x;
                int64_t dy = h.p1.y - h.p0.y;
                bool_i128 num = (bool_i128) h.p0.y * dx + (bool_i128) dy * (x_s - h.p0.x);
                if (num > (bool_i128) v.p1.y * dx) {
                    if (!*need_resweep) break;
                    cur = bool_tree_next(&tree, cur);
                    continue;
                }
                if (num >= (bool_i128) v.p0.y * dx) arr_push(&hit_segs, h_id);
                cur = bool_tree_next(&tree, cur);
            }

            for (size_t i = 0; i < hit_segs.len; ++i) {
                uint32_t h_id = hit_segs.v[i];
                struct bool_seg h = segs->v[h_id];
                if (h.dead || h.s_node == bool_nil) continue;

                int64_t dx = h.p1.x - h.p0.x;
                int64_t dy = h.p1.y - h.p0.y;
                bool_i128 num = (bool_i128) h.p0.y * dx + (bool_i128) dy * (x_s - h.p0.x);
                int64_t y_int = bool_round_div_i128(num, dx);
                y_int = i64_clamp(y_int, v.p0.y, v.p1.y);
                y_int = i64_clamp(
                        y_int,
                        locus_min(h.p0.y, h.p1.y),
                        locus_max(h.p0.y, h.p1.y));

                arr_push(&vert_ys, y_int);
                if (!bool_split_continuing_at_xs(
                        segs, &heap, &tree, h_id, x_s, y_int, false,
                        &vert_segs, &vert_ys, need_resweep, splits, split_budget))
                    return false;
            }
        }

        // 3. Insertions at x_s.
        while (heap.len > 0 && heap.v[0].x == x_s && heap.v[0].kind == bool_ev_left) {
            struct bool_ev ev = bool_heap_pop(&heap);
            struct bool_seg s = segs->v[ev.seg];
            if (s.dead || ev.ver != s.ver || s.s_node != bool_nil) continue;

            arr_push(&y_pts, s.p0.y);
            uint32_t u = bool_tree_insert(&tree, segs->v, ev.seg, x_s);

            uint32_t prev = bool_tree_prev(&tree, u);
            uint32_t prev_seg = (prev != bool_nil) ? tree.nodes.v[prev].seg : bool_nil;
            if (prev_seg != bool_nil) {
                if (!bool_check_pair(
                        segs, &heap, &tree, &pending, prev_seg, ev.seg,
                        x_s, need_resweep, splits, split_budget))
                    return false;
            }

            if (!segs->v[ev.seg].dead && segs->v[ev.seg].s_node != bool_nil) {
                uint32_t next = bool_tree_next(&tree, segs->v[ev.seg].s_node);
                uint32_t next_seg = (next != bool_nil) ? tree.nodes.v[next].seg : bool_nil;
                if (next_seg != bool_nil) {
                    if (!bool_check_pair(
                            segs, &heap, &tree, &pending, ev.seg, next_seg,
                            x_s, need_resweep, splits, split_budget))
                        return false;
                }
            }
        }

        // 4. Split any continuing non-vertical edge passing through an endpoint y_pt at x_s.
        bool_dedup_i64(&y_pts);
        for (size_t i = 0; i < y_pts.len; ++i) {
            int64_t yp = y_pts.v[i];
            arr_push(&vert_ys, yp);

            arr_clear(&hit_segs);
            uint32_t cur = *need_resweep
                ? bool_tree_first(&tree)
                : bool_tree_lower_bound(&tree, segs->v, x_s, yp);
            while (cur != bool_nil) {
                uint32_t h_id = tree.nodes.v[cur].seg;
                struct bool_seg h = segs->v[h_id];
                int64_t dx = h.p1.x - h.p0.x;
                int64_t dy = h.p1.y - h.p0.y;
                bool_i128 num = (bool_i128) h.p0.y * dx + (bool_i128) dy * (x_s - h.p0.x);
                if (num != (bool_i128) yp * dx) {
                    if (!*need_resweep) break;
                    cur = bool_tree_next(&tree, cur);
                    continue;
                }
                if (h.p0.x < x_s && h.p1.x > x_s) arr_push(&hit_segs, h_id);
                cur = bool_tree_next(&tree, cur);
            }

            for (size_t k = 0; k < hit_segs.len; ++k) {
                uint32_t h_id = hit_segs.v[k];
                if (!bool_split_continuing_at_xs(
                        segs, &heap, &tree, h_id, x_s, yp, true,
                        &vert_segs, &vert_ys, need_resweep, splits, split_budget))
                    return false;
            }
        }

        // 5. Split overlapping / intersected vertical segments at x_s.
        if (vert_segs.len > 0) {
            bool_dedup_i64(&vert_ys);
            for (size_t i = 0; i < vert_segs.len; ++i) {
                uint32_t v_id = vert_segs.v[i];
                struct bool_seg v = segs->v[v_id];
                if (v.dead) continue;

                bool has_interior = false;
                for (size_t k = 0; k < vert_ys.len; ++k) {
                    if (vert_ys.v[k] > v.p0.y && vert_ys.v[k] < v.p1.y) {
                        has_interior = true;
                        break;
                    }
                }
                if (!has_interior) continue;

                segs->v[v_id].dead = true;
                int64_t prev_y = v.p0.y;
                for (size_t k = 0; k < vert_ys.len; ++k) {
                    int64_t yk = vert_ys.v[k];
                    if (yk <= prev_y || yk > v.p1.y) continue;
                    (*splits)++;
                    if (*splits > split_budget) return false;
                    arr_push(segs, (struct bool_seg) {
                        .p0 = { x_s, prev_y },
                        .p1 = { x_s, yk },
                        .s_node = bool_nil,
                    });
                    prev_y = yk;
                }
                if (prev_y < v.p1.y) {
                    arr_push(segs, (struct bool_seg) {
                        .p0 = { x_s, prev_y },
                        .p1 = { x_s, v.p1.y },
                        .s_node = bool_nil,
                    });
                }
            }
        }
    }

    return bool_apply_pending_splits(segs, &pending, splits, split_budget);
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


// -----------------------------------------------------------------------------
// phase 2: boolean classification sweep
// -----------------------------------------------------------------------------

// Boolean membership truth table evaluated on both sides of each noded edge.
// For poly_clean(), B is empty (in_b == false) and union keeps edges separating
// winding > 0 from winding <= 0.
// See algos/booleans.html (2. Step 2 — Inside/Outside Flags & Boolean Selection Table).
static inline bool bool_eval(enum poly_bool_op op, bool in_a, bool in_b)
{
    switch (op)
    {
    case poly_bool_union:     return in_a || in_b;
    case poly_bool_intersect: return in_a && in_b;
    case poly_bool_diff:      return in_a && !in_b;
    case poly_bool_xor:       return in_a != in_b;
    default:                  return false;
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
    arr_reserve(&evs, segs->len * 2);
    for (uint32_t i = 0; i < (uint32_t) segs->len; ++i) {
        struct bool_seg s = segs->v[i];
        if (s.p0.x == s.p1.x) {
            arr_push(&evs, (struct bool_ev) {
                .x = s.p0.x, .y = s.p0.y, .seg = i, .kind = bool_ev_vert,
            });
        }
        else {
            arr_push(&evs, (struct bool_ev) {
                .x = s.p0.x, .y = s.p0.y, .seg = i, .kind = bool_ev_left,
            });
            arr_push(&evs, (struct bool_ev) {
                .x = s.p1.x, .y = s.p1.y, .seg = i, .kind = bool_ev_right,
            });
        }
    }

    qsort(evs.v, evs.len, sizeof(evs.v[0]), bool_cmp_ev_static);

    locus_cleanup(bool_tree_free) struct bool_tree tree;
    bool_tree_init(&tree);

    locus_cleanup(arr_cleanup) arr(struct bool_vert_probe) vprobes = {0};
    locus_cleanup(arr_cleanup) arr(uint32_t) inserted = {0};

    size_t idx = 0;
    while (idx < evs.len) {
        int64_t x_s = evs.v[idx].x;
        arr_clear(&vprobes);
        arr_clear(&inserted);

        // 1. Sample vertical left-side windings just before x_s (before erasing right-ends).
        size_t right_end = idx;
        while (right_end < evs.len && evs.v[right_end].x == x_s &&
               evs.v[right_end].kind == bool_ev_right)
            right_end++;

        size_t vert_idx = right_end;
        while (vert_idx < evs.len && evs.v[vert_idx].x == x_s &&
               evs.v[vert_idx].kind == bool_ev_vert) {
            uint32_t sid = evs.v[vert_idx].seg;
            struct bool_seg v = segs->v[sid];
            int32_t la = 0, lb = 0;
            bool_tree_wind_at_y2(&tree, segs->v, x_s, v.p0.y + v.p1.y, &la, &lb);
            arr_push(&vprobes, (struct bool_vert_probe) {
                .seg = sid, .left_a = la, .left_b = lb,
            });
            vert_idx++;
        }

        // 2. Erase segments ending at x_s.
        while (idx < right_end) {
            bool_tree_erase(&tree, segs->v, evs.v[idx].seg);
            idx++;
        }
        idx = vert_idx;

        // 3. Insert non-vertical segments starting at x_s.
        while (idx < evs.len && evs.v[idx].x == x_s) {
            uint32_t sid = evs.v[idx].seg;
            bool_tree_insert(&tree, segs->v, sid, x_s);
            arr_push(&inserted, sid);
            idx++;
        }

        // 4. Classify newly inserted non-vertical segments against active set at x_s + eps.
        for (size_t i = 0; i < inserted.len; ++i) {
            uint32_t sid = inserted.v[i];
            struct bool_seg s = segs->v[sid];
            int32_t above_a = 0, above_b = 0;
            bool_tree_above_wind(&tree, s.s_node, &above_a, &above_b);

            int32_t below_a = above_a + s.da;
            int32_t below_b = above_b + s.db;
            bool solid_above = bool_eval(op, above_a > 0, above_b > 0);
            bool solid_below = bool_eval(op, below_a > 0, below_b > 0);
            if (solid_above == solid_below) continue;

            struct bool_dir_seg ds = solid_below
                ? (struct bool_dir_seg) { .u = s.p0, .v = s.p1 }
                : (struct bool_dir_seg) { .u = s.p1, .v = s.p0 };
            arr_push(out_edges, ds);
        }

        // 5. Sample vertical right-side windings at x_s + eps and classify vertical segments.
        for (size_t i = 0; i < vprobes.len; ++i) {
            struct bool_vert_probe vp = vprobes.v[i];
            struct bool_seg v = segs->v[vp.seg];
            int32_t ra = 0, rb = 0;
            bool_tree_wind_at_y2(&tree, segs->v, x_s, v.p0.y + v.p1.y, &ra, &rb);

            bool solid_left = bool_eval(op, vp.left_a > 0, vp.left_b > 0);
            bool solid_right = bool_eval(op, ra > 0, rb > 0);
            if (solid_left == solid_right) continue;

            struct bool_dir_seg ds = solid_left
                ? (struct bool_dir_seg) { .u = v.p0, .v = v.p1 }
                : (struct bool_dir_seg) { .u = v.p1, .v = v.p0 };
            arr_push(out_edges, ds);
        }
    }
}


// -----------------------------------------------------------------------------
// phase 3: contour chaining & ring extraction
// -----------------------------------------------------------------------------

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

// Ranks outgoing turn direction from incoming backward ray (bx, by) = prev - cur
// in CCW order: (0, 180) CCW < 180 straight < (180, 360) CCW < 0 U-turn.
// Because kept edges keep solid interior on the right in Y-down, minimal CCW
// angle from back hugs each solid/hole contour without crossing at pinch corners.
static int bool_turn_bucket(int64_t bx, int64_t by, int64_t dx, int64_t dy)
{
    bool_i128 c = bool_cross_i128(bx, by, dx, dy);
    if (c < 0) return 0; // (0, 180 deg) CCW from back
    if (c == 0) {
        return (bool_dot_i128(bx, by, dx, dy) < 0) ? 1 : 3;
    }
    return 2;            // (180, 360 deg) CCW from back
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

static void bool_emit_simple_ring(
        const struct bool_ring_pt *pts, size_t len,
        double cx, double cy, double half_span,
        bool_rpt_arr *scratch,
        struct poly *out)
{
    if (len < 3) return;

    arr_clear(scratch);
    arr_append(scratch, pts, len);

    // Strip consecutive duplicates and exact collinear / spike vertices cleanly,
    // preserving pinch vertices shared with another surviving ring.
    bool changed = true;
    while (changed && scratch->len >= 3) {
        changed = false;
        size_t n = scratch->len;
        size_t w = 0;
        for (size_t i = 0; i < n; ++i) {
            struct bool_ring_pt rp = scratch->v[i];
            if (w > 0 && bool_pt_eq(scratch->v[w - 1].pt, rp.pt)) {
                scratch->v[w - 1].pinch |= rp.pinch;
                changed = true;
                continue;
            }
            scratch->v[w++] = rp;
        }
        while (w >= 2 && bool_pt_eq(scratch->v[w - 1].pt, scratch->v[0].pt)) {
            scratch->v[0].pinch |= scratch->v[w - 1].pinch;
            w--;
            changed = true;
        }
        scratch->len = w;
        if (w < 3) break;

        size_t out_n = 0;
        for (size_t i = 0; i < w; ++i) {
            struct bool_ring_pt prev = (out_n > 0)
                ? scratch->v[out_n - 1]
                : scratch->v[w - 1];
            struct bool_ring_pt cur = scratch->v[i];
            struct bool_ring_pt next = (i + 1 < w)
                ? scratch->v[i + 1]
                : scratch->v[0];
            if (bool_pt_eq(prev.pt, cur.pt) || bool_pt_eq(cur.pt, next.pt)) {
                changed = true;
                continue;
            }
            if (bool_orient_i128(prev.pt, cur.pt, next.pt) == 0) {
                // Always collapse 180-deg spikes; preserve smooth collinear pinch vertices.
                bool is_spike = bool_dot_i128(
                        prev.pt.x - cur.pt.x, prev.pt.y - cur.pt.y,
                        next.pt.x - cur.pt.x, next.pt.y - cur.pt.y) > 0;
                if (is_spike || !cur.pinch) {
                    changed = true;
                    continue;
                }
            }
            scratch->v[out_n++] = cur;
        }
        scratch->len = out_n;
    }

    if (scratch->len < 3) return;

    bool_i128 area2 = 0;
    struct bool_pt o = scratch->v[0].pt;
    for (size_t i = 1; i + 1 < scratch->len; ++i) {
        area2 += bool_cross_i128(
                scratch->v[i].pt.x - o.x, scratch->v[i].pt.y - o.y,
                scratch->v[i + 1].pt.x - o.x, scratch->v[i + 1].pt.y - o.y);
    }
    if (area2 == 0) return;

    enum poly_ring_role role = (area2 > 0) ? poly_ring_outer : poly_ring_hole;
    size_t prev_verts = out->verts.len;
    poly_begin_ring(out, role);
    size_t idx = out->rings.len - 1;
    arr_reserve(&out->verts, prev_verts + scratch->len);
    for (size_t i = 0; i < scratch->len; ++i) {
        arr_push(&out->verts, bool_unquantize_pt(scratch->v[i].pt, cx, cy, half_span));
    }
    out->rings.v[idx].len = (uint32_t) scratch->len;

    // Drop sub-ULP grid slivers whose unquantized double area collapses or flips sign.
    double sa = poly_ring_signed_area(out, (uint32_t) idx);
    if (!isfinite(sa) || (area2 > 0 && sa <= 0.0) || (area2 < 0 && sa >= 0.0)) {
        out->rings.len--;
        out->verts.len = prev_verts;
    }
}

// Walks directed half-edges into closed simple rings. Revisiting a vertex on
// stk extracts the inner cycle immediately (splitting figure-8 pinches); pinch
// tie-breaking uses bool_pick_next_edge() to stay on the sharpest interior turn.
// See algos/booleans.html (3. Step 3 — Chaining Kept Segments into Clean struct poly Rings).
static void bool_chain_contours(
        bool_dir_arr *edges,
        double cx, double cy, double half_span,
        struct poly *out)
{
    if (!edges->len) return;

    qsort(edges->v, edges->len, sizeof(edges->v[0]), bool_cmp_dir_seg);

    // Assign compact vertex IDs to every unique start vertex u and mark pinch vertices.
    locus_cleanup(arr_cleanup) arr(uint8_t) is_pinch = {0};
    uint32_t vert_count = 0;
    for (size_t i = 0; i < edges->len; ) {
        struct bool_pt u = edges->v[i].u;
        size_t start = i;
        while (i < edges->len && bool_pt_eq(edges->v[i].u, u)) {
            edges->v[i].u_id = vert_count;
            i++;
        }
        arr_push(&is_pinch, (uint8_t) ((i - start) > 1));
        vert_count++;
    }

    locus_cleanup(arr_cleanup) bool_u32_arr seen_pos = {0};
    arr_reserve(&seen_pos, vert_count);
    seen_pos.len = vert_count;
    for (uint32_t i = 0; i < vert_count; ++i) seen_pos.v[i] = bool_nil;

    struct loop_node { struct bool_pt pt; uint32_t vid; bool pinch; };
    locus_cleanup(arr_cleanup) arr(struct loop_node) stk = {0};
    locus_cleanup(arr_cleanup) bool_rpt_arr ring_buf = {0};
    locus_cleanup(arr_cleanup) bool_rpt_arr strip_buf = {0};

    for (size_t start_e = 0; start_e < edges->len; ++start_e) {
        if (edges->v[start_e].used) continue;

        arr_clear(&stk);
        size_t cur_e = start_e;
        struct bool_pt start_u = edges->v[cur_e].u;

        for (size_t steps = 0; steps < edges->len; ++steps) {
            edges->v[cur_e].used = true;
            struct bool_pt u = edges->v[cur_e].u;
            struct bool_pt v = edges->v[cur_e].v;
            uint32_t uid = edges->v[cur_e].u_id;

            uint32_t prev_pos = seen_pos.v[uid];
            if (prev_pos != bool_nil) {
                arr_clear(&ring_buf);
                for (size_t k = prev_pos; k < stk.len; ++k) {
                    arr_push(&ring_buf, ((struct bool_ring_pt) {
                        .pt = stk.v[k].pt,
                        .pinch = stk.v[k].pinch,
                    }));
                    if (k > prev_pos) seen_pos.v[stk.v[k].vid] = bool_nil;
                }
                stk.len = prev_pos + 1;
                bool_emit_simple_ring(
                        ring_buf.v, ring_buf.len, cx, cy, half_span, &strip_buf, out);
            }
            else {
                seen_pos.v[uid] = (uint32_t) stk.len;
                arr_push(&stk, ((struct loop_node) {
                    .pt = u, .vid = uid, .pinch = is_pinch.v[uid] != 0,
                }));
            }

            if (bool_pt_eq(v, start_u)) break;

            size_t next_e = bool_pick_next_edge(edges, u, v);
            if (next_e == SIZE_MAX) break;
            cur_e = next_e;
        }

        if (stk.len >= 3) {
            arr_clear(&ring_buf);
            for (size_t k = 0; k < stk.len; ++k) {
                arr_push(&ring_buf, ((struct bool_ring_pt) {
                    .pt = stk.v[k].pt,
                    .pinch = stk.v[k].pinch,
                }));
            }
            bool_emit_simple_ring(
                    ring_buf.v, ring_buf.len, cx, cy, half_span, &strip_buf, out);
        }

        for (size_t k = 0; k < stk.len; ++k)
            seen_pos.v[stk.v[k].vid] = bool_nil;
    }
}


// -----------------------------------------------------------------------------
// poly_bool & poly_clean
// -----------------------------------------------------------------------------

static bool poly_bool_exec(
        const struct poly *a, const struct poly *b, enum poly_bool_op op, struct poly *out)
{
    if (!out) return false;
    if (!bool_validate_poly(a) || !bool_validate_poly(b)) {
        poly_clear(out);
        return false;
    }

    bool a_empty = (!a || !a->rings.len);
    bool b_empty = (!b || !b->rings.len);
    if ((a_empty && b_empty) ||
        (op == poly_bool_intersect && (a_empty || b_empty)) ||
        (op == poly_bool_diff && a_empty)) {
        poly_clear(out);
        return true;
    }

    bool any = false;
    double min_x = 0.0, min_y = 0.0, max_x = 0.0, max_y = 0.0;
    bool_expand_poly_bounds(a, &any, &min_x, &min_y, &max_x, &max_y);
    bool_expand_poly_bounds(b, &any, &min_x, &min_y, &max_x, &max_y);
    if (!any) {
        poly_clear(out);
        return true;
    }

    double cx = 0.5 * min_x + 0.5 * max_x;
    double cy = 0.5 * min_y + 0.5 * max_y;
    double half_x = 0.5 * max_x - 0.5 * min_x;
    double half_y = 0.5 * max_y - 0.5 * min_y;
    double half_span = locus_max(half_x, half_y);
    if (!f64_is_pos(half_span) || !f64_all_finite(cx, cy, half_x, half_y)) {
        poly_clear(out);
        return true;
    }

    locus_cleanup(arr_cleanup) bool_seg_arr segs = {0};
    bool_emit_poly_segs(a, 0, cx, cy, half_span, &segs);
    bool_emit_poly_segs(b, 1, cx, cy, half_span, &segs);
    if (!segs.len) {
        poly_clear(out);
        return true;
    }

    size_t n_init = segs.len;
    size_t split_budget = (n_init > 512)
        ? bool_max_split_budget
        : locus_min(n_init * n_init + 4096, bool_max_split_budget);

    if (!bool_node_all(&segs, split_budget)) {
        poly_clear(out);
        return false;
    }

    locus_cleanup(arr_cleanup) bool_dir_arr dir_edges = {0};
    bool_classify_sweep(&segs, op, &dir_edges);

    locus_cleanup(poly_free) struct poly tmp = {0};
    bool_chain_contours(&dir_edges, cx, cy, half_span, &tmp);

    poly_free(out);
    *out = tmp;
    tmp = (struct poly) {0};
    return true;
}

bool poly_bool(
        const struct poly *a, const struct poly *b, enum poly_bool_op op, struct poly *out)
{
    return poly_bool_exec(a, b, op, out);
}

bool poly_clean(const struct poly *in, struct poly *out)
{
    return poly_bool_exec(in, nullptr, poly_bool_union, out);
}
