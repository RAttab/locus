/* bvh_query.c
   Rémi Attab (remi.attab@gmail.com), 14 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Zero-allocation stack queries (point, AABB, radius, nearest) over struct bvh.
// See algos/bvh.html.


// -----------------------------------------------------------------------------
// spatial queries
// -----------------------------------------------------------------------------

// Quarter-scaled box distance (<= 0.5 * sqrt(2) * DBL_MAX) is strictly finite
// for all finite double boxes and points, breaking +Inf ties deterministically.
static inline double bvh_box_dist_q(struct bbox r, struct pt p)
{
    double dx_q = p.x < r.x0 ? (0.25 * r.x0 - 0.25 * p.x) : (p.x > r.x1 ? (0.25 * p.x - 0.25 * r.x1) : 0.0);
    double dy_q = p.y < r.y0 ? (0.25 * r.y0 - 0.25 * p.y) : (p.y > r.y1 ? (0.25 * p.y - 0.25 * r.y1) : 0.0);
    return hypot(dx_q, dy_q);
}

// Overflow- and underflow-safe box-within-radius check: exact zero tests dx/dy,
// huge overflowing deltas use quarter-scaled distance, normal r2 (>= DBL_MIN)
// uses dx^2 + dy^2 <= r2, and subnormal/overflowed r2 scales by 1/radius.
static inline bool bvh_box_within_r(
        struct bbox r, struct pt p, double radius, double r2)
{
    struct pt d = bbox_delta(r, p);
    if (radius == 0.0) return d.x == 0.0 && d.y == 0.0;
    if (!isfinite(d.x) || !isfinite(d.y))
        return bvh_box_dist_q(r, p) <= 0.25 * radius;
    if (d.x > radius || d.y > radius) return false;
    if (isfinite(r2) && r2 >= DBL_MIN) return d.x * d.x + d.y * d.y <= r2;
    if (isinf(radius)) return true;

    double sx = d.x / radius;
    double sy = d.y / radius;
    return sx * sx + sy * sy <= 1.0;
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
    double best_d;
    double best_dq;
    double best_d2;
    bvh_node best_node;
    struct bbox best_box;
    uint64_t best_val;
};

static inline bool bvh_near_cand_ok(
        const struct bvh_near_state *s, struct bbox box, double d2)
{
    if (!isfinite(s->best_d2)) {
        if (isfinite(d2) || isinf(s->best_dq)) return true;
        return bvh_box_dist_q(box, s->p) <= s->best_dq;
    }
    if (s->best_d2 < DBL_MIN) {
        if (d2 >= 4.0 * DBL_MIN) return false;
        return bbox_dist(box, s->p) <= s->best_d;
    }
    return d2 <= s->best_d2;
}

static inline bool bvh_near_left_first(
        struct bbox bl, double dl, struct bbox br, double dr, struct pt p)
{
    if (dl != dr) return dl < dr;
    if (!isfinite(dl)) return bvh_box_dist_q(bl, p) <= bvh_box_dist_q(br, p);
    if (dl < DBL_MIN) return bbox_dist(bl, p) <= bbox_dist(br, p);
    return true;
}

static void bvh_near_push_children(
        const struct bvh *b, const struct bvh_near_state *s,
        const struct bvh_node_data *n, struct bvh_near_item *stack, size_t *sp)
{
    bvh_node l = n->left;
    bvh_node r = n->right;
    struct bbox bl = b->pool.v[l].box;
    struct bbox br = b->pool.v[r].box;
    double dl = bbox_dist2(bl, s->p);
    double dr = bbox_dist2(br, s->p);
    bool ok_l = bvh_near_cand_ok(s, bl, dl);
    bool ok_r = bvh_near_cand_ok(s, br, dr);

    assert(*sp + 2 <= bvh_stack_cap);
    if (bvh_near_left_first(bl, dl, br, dr, s->p)) {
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

    double d = (d2 < DBL_MIN || s->best_d2 < DBL_MIN) ? bbox_dist(n->tight, s->p) : INFINITY;
    double dq = isfinite(d2) ? INFINITY : bvh_box_dist_q(n->tight, s->p);

    bool better = !s->found;
    if (s->found) {
        if (!isfinite(s->best_d2))
            better = isfinite(d2) || dq < s->best_dq;
        else if (s->best_d2 < DBL_MIN)
            better = d < s->best_d;
        else
            better = d2 < s->best_d2;
    }
    if (!better) return;

    s->found = true;
    s->best_d2 = d2;
    s->best_d = d;
    s->best_dq = dq;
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
        .best_d = unbounded ? INFINITY : max_dist,
        .best_dq = unbounded ? INFINITY : (0.25 * max_dist),
        .best_d2 = unbounded ? INFINITY : (max_dist * max_dist),
    };

    double root_d2 = bbox_dist2(b->pool.v[b->root].box, p);
    if (!bvh_near_cand_ok(&s, b->pool.v[b->root].box, root_d2)) return false;

    struct bvh_near_item stack[bvh_stack_cap];
    size_t sp = 0;
    stack[sp++] = (struct bvh_near_item) { b->root, root_d2 };

    while (sp > 0) {
        struct bvh_near_item it = stack[--sp];
        const struct bvh_node_data *n = &b->pool.v[it.node];
        if (!bvh_near_cand_ok(&s, n->box, it.d2)) continue;

        if (n->height == 0) {
            bvh_near_visit_leaf(&s, it.node, n);
            if (s.found && s.best_d2 == 0.0 && s.best_d == 0.0) break;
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
