/* bvh_query.c
   Rémi Attab (remi.attab@gmail.com), 14 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Zero-allocation stack queries (point, AABB, radius, nearest) over struct bvh.
// See algos/bvh.html.


// -----------------------------------------------------------------------------
// spatial queries
// -----------------------------------------------------------------------------

// Overflow- and underflow-safe box-within-radius check: exact zero uses direct
// dx/dy comparison, finite non-zero r2 uses dx^2 + dy^2 <= r2, and r2 == 0
// (subnormal underflow) or +Inf scales by 1/radius.
static inline bool bvh_box_within_r(
        struct bbox r, struct pt p, double radius, double r2)
{
    double dx = p.x < r.x0 ? (r.x0 - p.x) : (p.x > r.x1 ? (p.x - r.x1) : 0.0);
    double dy = p.y < r.y0 ? (r.y0 - p.y) : (p.y > r.y1 ? (p.y - r.y1) : 0.0);
    if (radius == 0.0) return dx == 0.0 && dy == 0.0;
    if (dx > radius || dy > radius) return false;
    if (isfinite(r2) && r2 > 0.0) return dx * dx + dy * dy <= r2;
    if (isinf(radius)) return true;

    double sx = dx / radius;
    double sy = dy / radius;
    return sx * sx + sy * sy <= 1.0;
}

static inline double bvh_box_dist(struct bbox r, struct pt p)
{
    double dx = p.x < r.x0 ? (r.x0 - p.x) : (p.x > r.x1 ? (p.x - r.x1) : 0.0);
    double dy = p.y < r.y0 ? (r.y0 - p.y) : (p.y > r.y1 ? (p.y - r.y1) : 0.0);
    return hypot(dx, dy);
}

enum bvh_query_kind : uint8_t
{
    bvh_query_kind_pt = 0,
    bvh_query_kind_bbox,
    bvh_query_kind_radius,
};

struct bvh_query_spec
{
    enum bvh_query_kind kind;
    struct pt pt;
    struct bbox area;
    double radius;
    double r2;
};

static inline bool bvh_query_match(
        struct bbox box, const struct bvh_query_spec *q)
{
    switch (q->kind)
    {
    case bvh_query_kind_pt: { return bbox_contains(box, q->pt); }
    case bvh_query_kind_bbox: { return bbox_intersects(box, q->area); }
    case bvh_query_kind_radius: { return bvh_box_within_r(box, q->pt, q->radius, q->r2); }
    default: { assert(false); return false; }
    }
}

static size_t bvh_query_dfs(
        const struct bvh *b, const struct bvh_query_spec *q,
        bvh_visit_fn cb, void *ctx)
{
    bvh_node stack[bvh_stack_cap];
    size_t sp = 0;
    stack[sp++] = b->root;

    size_t hits = 0;
    while (sp > 0) {
        bvh_node u = stack[--sp];
        const struct bvh_node_data *n = &b->pool.v[u];
        if (!bvh_query_match(n->box, q)) continue;

        if (n->height == 0) {
            if (!bvh_query_match(n->tight, q)) continue;
            hits++;
            if (cb && !cb(u, n->tight, n->val, ctx)) break;
        }
        else {
            assert(sp + 2 <= bvh_stack_cap);
            stack[sp++] = n->right;
            stack[sp++] = n->left;
        }
    }

    return hits;
}

size_t bvh_query_pt(const struct bvh *b, struct pt p, bvh_visit_fn cb, void *ctx)
{
    assert(b);
    if (b->root == bvh_nil || !pt_finite(p)) return 0;
    struct bvh_query_spec q = { .kind = bvh_query_kind_pt, .pt = p };
    return bvh_query_dfs(b, &q, cb, ctx);
}

size_t bvh_query_bbox(
        const struct bvh *b, struct bbox area, bvh_visit_fn cb, void *ctx)
{
    assert(b);
    if (b->root == bvh_nil || !bbox_valid(area)) return 0;
    struct bvh_query_spec q = { .kind = bvh_query_kind_bbox, .area = area };
    return bvh_query_dfs(b, &q, cb, ctx);
}

size_t bvh_query_radius(
        const struct bvh *b, struct pt center, double radius,
        bvh_visit_fn cb, void *ctx)
{
    assert(b);
    if (b->root == bvh_nil || !pt_finite(center) || isnan(radius) || radius < 0.0)
        return 0;
    struct bvh_query_spec q = {
        .kind = bvh_query_kind_radius,
        .pt = center,
        .radius = radius,
        .r2 = radius * radius,
    };
    return bvh_query_dfs(b, &q, cb, ctx);
}


// -----------------------------------------------------------------------------
// nearest-neighbor query
// -----------------------------------------------------------------------------

struct bvh_near_item { bvh_node node; double d2; };

struct bvh_near_state
{
    struct pt p;
    bool found;
    bool unbounded;
    double max_d;
    double limit_d2;
    double best_d;
    double best_d2;
    bvh_node best_node;
    struct bbox best_box;
    uint64_t best_val;
};

static inline bool bvh_near_cand_ok(
        const struct bvh_near_state *s, struct bbox box, double d2)
{
    if (d2 > s->best_d2) return false;
    if (!s->found) {
        return s->unbounded
            ? true
            : bvh_box_within_r(box, s->p, s->max_d, s->limit_d2);
    }
    if (isfinite(s->best_d2) || isfinite(d2)) return true;
    return bvh_box_dist(box, s->p) <= s->best_d;
}

static void bvh_near_push_children(
        const struct bvh *b, const struct bvh_near_state *s,
        const struct bvh_node_data *n, struct bvh_near_item *stack, size_t *sp)
{
    bvh_node l = n->left;
    bvh_node r = n->right;
    double dl = bbox_dist2(b->pool.v[l].box, s->p);
    double dr = bbox_dist2(b->pool.v[r].box, s->p);
    bool ok_l = bvh_near_cand_ok(s, b->pool.v[l].box, dl);
    bool ok_r = bvh_near_cand_ok(s, b->pool.v[r].box, dr);

    assert(*sp + 2 <= bvh_stack_cap);
    if (dl <= dr) {
        if (ok_r) stack[(*sp)++] = (struct bvh_near_item) { r, dr };
        if (ok_l) stack[(*sp)++] = (struct bvh_near_item) { l, dl };
    }
    else {
        if (ok_l) stack[(*sp)++] = (struct bvh_near_item) { l, dl };
        if (ok_r) stack[(*sp)++] = (struct bvh_near_item) { r, dr };
    }
}

static void bvh_near_visit_leaf(
        struct bvh_near_state *s, bvh_node node,
        const struct bvh_node_data *n)
{
    double d2 = bbox_dist2(n->tight, s->p);
    if (!bvh_near_cand_ok(s, n->tight, d2)) return;

    double d = isfinite(d2) ? 0.0 : bvh_box_dist(n->tight, s->p);
    bool better = !s->found || (isfinite(d2)
        ? (!isfinite(s->best_d2) || d2 < s->best_d2)
        : (!isfinite(s->best_d2) && d < s->best_d));
    if (!better) return;

    s->found = true;
    s->best_d2 = d2;
    s->best_d = d;
    s->best_node = node;
    s->best_box = n->tight;
    s->best_val = n->val;
}

bool bvh_query_nearest(
        const struct bvh *b, struct pt p, double max_dist,
        bvh_node *out_node, struct bbox *out_box, uint64_t *out_val, double *out_dist2)
{
    assert(b);
    if (out_node) *out_node = bvh_nil;
    if (out_box) *out_box = bbox_nil();
    if (out_val) *out_val = 0;
    if (out_dist2) *out_dist2 = 0.0;

    if (b->root == bvh_nil || !pt_finite(p) || isnan(max_dist)) return false;

    bool unbounded = (max_dist < 0.0 || isinf(max_dist));
    struct bvh_near_state s = {
        .p = p,
        .unbounded = unbounded,
        .max_d = unbounded ? INFINITY : max_dist,
        .limit_d2 = unbounded ? INFINITY : (max_dist * max_dist),
        .best_d = unbounded ? INFINITY : max_dist,
        .best_d2 = unbounded ? INFINITY : (max_dist * max_dist),
    };

    double root_d2 = bbox_dist2(b->pool.v[b->root].box, p);
    if (!bvh_near_cand_ok(&s, b->pool.v[b->root].box, root_d2)) return false;

    struct bvh_near_item stack[bvh_stack_cap];
    size_t sp = 0;
    stack[sp++] = (struct bvh_near_item) { b->root, root_d2 };

    while (sp > 0) {
        struct bvh_near_item it = stack[--sp];
        if (it.d2 > s.best_d2) continue;

        const struct bvh_node_data *n = &b->pool.v[it.node];
        if (n->height == 0) {
            bvh_near_visit_leaf(&s, it.node, n);
            if (s.found && s.best_d2 == 0.0) break;
            continue;
        }
        bvh_near_push_children(b, &s, n, stack, &sp);
    }

    if (!s.found) return false;
    if (out_node) *out_node = s.best_node;
    if (out_box) *out_box = s.best_box;
    if (out_val) *out_val = s.best_val;
    if (out_dist2) *out_dist2 = s.best_d2;
    return true;
}
