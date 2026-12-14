/* bvh.c
   Rémi Attab (remi.attab@gmail.com), 14 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Dynamic 2D AABB tree with fat/tight bounding boxes, SAH half-perimeter
// branch-and-bound insertion, and single-rotation AVL-like height balancing.
//
// References:
//   - Erin Catto, "Dynamic Bounding Volume Hierarchies", GDC 2019.
//   - J. Goldsmith & J. Salmon, "Automatic Creation of Object Hierarchies
//     for Ray Tracing", IEEE CG&A, 1987.
//
// See algos/bvh.html.


constexpr size_t bvh_stack_cap = 128;


// -----------------------------------------------------------------------------
// inline externs
// -----------------------------------------------------------------------------

extern inline uint32_t bvh_len(const struct bvh *);
extern inline bool bvh_empty(const struct bvh *);


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

// Quarter-perimeter (0.25 * (w + h)) never overflows to +Inf for any finite bbox
// while remaining strictly proportional to half-perimeter SAH cost.
static inline double bvh_qperim(struct bbox r)
{
    return (0.25 * r.x1 - 0.25 * r.x0) + (0.25 * r.y1 - 0.25 * r.y0);
}

static struct bbox bvh_fatten(struct bbox tight, double pad, struct pt disp)
{
    if (pad <= 0.0) return tight;

    double x0 = f64_finite_or(tight.x0 - pad, -DBL_MAX);
    double y0 = f64_finite_or(tight.y0 - pad, -DBL_MAX);
    double x1 = f64_finite_or(tight.x1 + pad, DBL_MAX);
    double y1 = f64_finite_or(tight.y1 + pad, DBL_MAX);

    double px = 2.0 * disp.x;
    double py = 2.0 * disp.y;
    if (isfinite(px)) {
        if (px < 0.0) x0 = f64_finite_or(x0 + px, -DBL_MAX);
        else x1 = f64_finite_or(x1 + px, DBL_MAX);
    }
    if (isfinite(py)) {
        if (py < 0.0) y0 = f64_finite_or(y0 + py, -DBL_MAX);
        else y1 = f64_finite_or(y1 + py, DBL_MAX);
    }

    return make_bbox(x0, y0, x1, y1);
}

static inline bool bvh_fat_bloated(struct bbox fat, struct bbox tight, double pad)
{
    // Quarter-perimeter q = P/8 = (w + h)/4; a padded point (w = h = 2*pad) has
    // P = 8*pad (q = pad), so 2*pad allows 2x slack for padding + velocity lookahead.
    return bvh_qperim(fat) > 4.0 * bvh_qperim(tight) + 2.0 * pad;
}


// -----------------------------------------------------------------------------
// pool & tree balancing
// -----------------------------------------------------------------------------

static bvh_node bvh_alloc_node(struct bvh *b)
{
    if (b->free_head != bvh_nil) {
        bvh_node u = b->free_head;
        assert(u < b->pool.len && b->pool.v[u].height == -1);
        b->free_head = b->pool.v[u].parent;
        b->pool.v[u] = (struct bvh_node_data) {0};
        return u;
    }

    // Reserve pool[0] lazily so {0} empty trees perform zero allocations.
    if (b->pool.len == 0) {
        struct bvh_node_data *nil = arr_add(&b->pool);
        nil->height = -1;
    }

    assert(b->pool.len < UINT32_MAX);
    bvh_node u = (bvh_node) b->pool.len;
    (void) arr_add(&b->pool);
    b->pool.v[u] = (struct bvh_node_data) {0};
    return u;
}

static void bvh_free_node(struct bvh *b, bvh_node u)
{
    assert(u != bvh_nil && u < b->pool.len);
    b->pool.v[u] = (struct bvh_node_data) {
        .parent = b->free_head,
        .height = -1,
    };
    b->free_head = u;
}

static void bvh_node_sync(struct bvh *b, bvh_node u)
{
    struct bvh_node_data *v = b->pool.v;
    bvh_node l = v[u].left;
    bvh_node r = v[u].right;
    assert(l != bvh_nil && r != bvh_nil);

    v[u].box = bbox_union(v[l].box, v[r].box);
    v[u].height = 1 + locus_max(v[l].height, v[r].height);
}

static void bvh_replace_child(
        struct bvh *b, bvh_node parent, bvh_node old_child, bvh_node new_child)
{
    if (parent == bvh_nil) b->root = new_child;
    else if (b->pool.v[parent].left == old_child) b->pool.v[parent].left = new_child;
    else {
        assert(b->pool.v[parent].right == old_child);
        b->pool.v[parent].right = new_child;
    }
}

// Single rotation promoting child `c` above `i`, keeping `c`'s taller
// grandchild directly under `c` so |h_L - h_R| <= 1 holds in one step.
static bvh_node bvh_rotate(struct bvh *b, bvh_node i, bool promote_right)
{
    struct bvh_node_data *v = b->pool.v;
    bvh_node c = promote_right ? v[i].right : v[i].left;
    bvh_node p = v[i].parent;
    bvh_node cl = v[c].left;
    bvh_node cr = v[c].right;

    bool keep_left = v[cl].height > v[cr].height;
    bvh_node stay = keep_left ? cl : cr;
    bvh_node move = keep_left ? cr : cl;

    v[c].parent = p;
    bvh_replace_child(b, p, i, c);

    v[i].parent = c;
    v[move].parent = i;

    if (promote_right) {
        v[i].right = move;
        v[c].left = i;
        v[c].right = stay;
    }
    else {
        v[i].left = move;
        v[c].right = i;
        v[c].left = stay;
    }

    bvh_node_sync(b, i);
    bvh_node_sync(b, c);
    return c;
}

static bvh_node bvh_balance(struct bvh *b, bvh_node i)
{
    struct bvh_node_data *v = b->pool.v;
    if (v[i].height < 2) return i;

    int32_t bal = v[v[i].right].height - v[v[i].left].height;
    if (bal > 1) return bvh_rotate(b, i, true);
    if (bal < -1) return bvh_rotate(b, i, false);
    return i;
}

static void bvh_sync_up(struct bvh *b, bvh_node cur)
{
    while (cur != bvh_nil) {
        bvh_node_sync(b, cur);
        cur = bvh_balance(b, cur);
        cur = b->pool.v[cur].parent;
    }
}

// Branch-and-bound DFS minimizing SAH quarter-perimeter insertion cost.
static bvh_node bvh_best_sibling(const struct bvh *b, struct bbox leaf_box)
{
    struct bvh_dfs_item
    {
        bvh_node node;
        double inherited;
    };

    struct bvh_dfs_item stack[bvh_stack_cap];
    size_t sp = 0;
    stack[sp++] = (struct bvh_dfs_item) { .node = b->root, .inherited = 0.0 };

    double leaf_q = bvh_qperim(leaf_box);
    double best_cost = INFINITY;
    bvh_node best = b->root;

    while (sp > 0) {
        struct bvh_dfs_item it = stack[--sp];
        if (leaf_q + it.inherited >= best_cost) continue;

        const struct bvh_node_data *n = &b->pool.v[it.node];
        double u_q = bvh_qperim(bbox_union(n->box, leaf_box));
        double cost = u_q + it.inherited;
        if (cost < best_cost) {
            best_cost = cost;
            best = it.node;
        }
        if (n->height == 0) continue;

        double child_inh = it.inherited + (u_q - bvh_qperim(n->box));
        if (leaf_q + child_inh >= best_cost) continue;

        // Push higher-cost child first so lower-cost branch is popped first.
        double l_q = bvh_qperim(bbox_union(b->pool.v[n->left].box, leaf_box));
        double r_q = bvh_qperim(bbox_union(b->pool.v[n->right].box, leaf_box));
        assert(sp + 2 <= bvh_stack_cap);
        if (l_q <= r_q) {
            stack[sp++] = (struct bvh_dfs_item) { n->right, child_inh };
            stack[sp++] = (struct bvh_dfs_item) { n->left, child_inh };
        }
        else {
            stack[sp++] = (struct bvh_dfs_item) { n->left, child_inh };
            stack[sp++] = (struct bvh_dfs_item) { n->right, child_inh };
        }
    }

    return best;
}

static void bvh_insert_leaf(struct bvh *b, bvh_node leaf)
{
    if (b->root == bvh_nil) {
        b->root = leaf;
        b->pool.v[leaf].parent = bvh_nil;
        return;
    }

    struct bbox leaf_box = b->pool.v[leaf].box;
    bvh_node sib = bvh_best_sibling(b, leaf_box);
    bvh_node parent = bvh_alloc_node(b);
    struct bvh_node_data *v = b->pool.v;

    bvh_node old_parent = v[sib].parent;
    v[parent].parent = old_parent;
    v[parent].left = sib;
    v[parent].right = leaf;
    v[sib].parent = parent;
    v[leaf].parent = parent;
    bvh_replace_child(b, old_parent, sib, parent);

    // If SAH selected an internal sibling of height >= 2, walk `parent` down
    // the shorter-child path so |h_L - h_R| <= 1 is preserved inductively.
    while (v[v[parent].left].height >= 2) {
        bvh_node s = v[parent].left;
        bvh_node a = v[s].left;
        bvh_node c = v[s].right;

        bool keep_a = v[a].height > v[c].height;
        if (v[a].height == v[c].height) {
            double da = bvh_qperim(bbox_union(v[a].box, leaf_box)) - bvh_qperim(v[a].box);
            double dc = bvh_qperim(bbox_union(v[c].box, leaf_box)) - bvh_qperim(v[c].box);
            keep_a = da >= dc;
        }

        bvh_node pair = keep_a ? c : a;
        v[s].parent = v[parent].parent;
        bvh_replace_child(b, v[parent].parent, parent, s);
        if (keep_a) v[s].right = parent;
        else v[s].left = parent;

        v[parent].parent = s;
        v[parent].left = pair;
        v[pair].parent = parent;
    }

    bvh_sync_up(b, parent);
}

static void bvh_remove_leaf(struct bvh *b, bvh_node leaf)
{
    if (leaf == b->root) {
        b->root = bvh_nil;
        return;
    }

    struct bvh_node_data *v = b->pool.v;
    bvh_node parent = v[leaf].parent;
    bvh_node grand = v[parent].parent;
    bvh_node sibling = (v[parent].left == leaf) ? v[parent].right : v[parent].left;

    bvh_replace_child(b, grand, parent, sibling);
    v[sibling].parent = grand;
    bvh_free_node(b, parent);

    if (grand != bvh_nil) bvh_sync_up(b, grand);
}


// -----------------------------------------------------------------------------
// lifecycle & mutation
// -----------------------------------------------------------------------------

void bvh_init(struct bvh *b)
{
    assert(b);
    *b = (struct bvh) { .fat_pad = bvh_default_fat_pad };
}

void bvh_init_opts(struct bvh *b, struct bvh_opts opts)
{
    assert(b);
    double pad = f64_is_pos(opts.fat_pad) ? opts.fat_pad : 0.0;
    *b = (struct bvh) { .fat_pad = pad };
}

void bvh_free(struct bvh *b)
{
    if (!b) return;
    arr_free(&b->pool);
    *b = (struct bvh) {0};
}

void bvh_clear(struct bvh *b)
{
    assert(b);
    arr_clear(&b->pool);
    b->root = bvh_nil;
    b->free_head = bvh_nil;
    b->len = 0;
}

int32_t bvh_height(const struct bvh *b)
{
    assert(b);
    return b->root != bvh_nil ? b->pool.v[b->root].height : -1;
}

bvh_node bvh_insert(struct bvh *b, struct bbox box, uint64_t val)
{
    assert(b && isfinite(b->fat_pad) && b->fat_pad >= 0.0);
    if (!bbox_valid(box)) return bvh_nil;

    bvh_node u = bvh_alloc_node(b);
    struct bvh_node_data *n = &b->pool.v[u];
    n->box = bvh_fatten(box, b->fat_pad, pt_nil());
    n->tight = box;
    n->val = val;
    n->height = 0;

    bvh_insert_leaf(b, u);
    b->len++;
    return u;
}

bool bvh_update(struct bvh *b, bvh_node node, struct bbox new_box)
{
    assert(b && bvh_valid(b, node) && isfinite(b->fat_pad) && b->fat_pad >= 0.0);
    if (!bbox_valid(new_box)) return false;

    double pad = b->fat_pad;
    struct bvh_node_data *leaf = &b->pool.v[node];
    if (bbox_contains_bbox(leaf->box, new_box) &&
        !bvh_fat_bloated(leaf->box, new_box, pad))
    {
        leaf->tight = new_box;
        return false;
    }

    struct pt disp = pt_sub(bbox_center(new_box), bbox_center(leaf->tight));
    struct bbox fat = bvh_fatten(new_box, pad, disp);
    uint64_t val = leaf->val;

    bvh_remove_leaf(b, node);
    b->pool.v[node] = (struct bvh_node_data) {
        .box = fat,
        .tight = new_box,
        .val = val,
        .height = 0,
    };
    bvh_insert_leaf(b, node);
    return true;
}

void bvh_remove(struct bvh *b, bvh_node node)
{
    assert(b && bvh_valid(b, node));
    bvh_remove_leaf(b, node);
    bvh_free_node(b, node);
    b->len--;
}

bool bvh_shift(struct bvh *b, double dx, double dy)
{
    assert(b);
    if (!f64_all_finite(dx, dy)) return false;
    if (b->len == 0 || (dx == 0.0 && dy == 0.0)) return true;

    for (size_t i = 1; i < b->pool.len; ++i) {
        const struct bvh_node_data *n = &b->pool.v[i];
        if (n->height >= 0 && !bbox_finite(bbox_shift(n->box, dx, dy)))
            return false;
    }

    for (size_t i = 1; i < b->pool.len; ++i) {
        struct bvh_node_data *n = &b->pool.v[i];
        if (n->height < 0) continue;
        n->box = bbox_shift(n->box, dx, dy);
        if (n->height == 0) n->tight = bbox_shift(n->tight, dx, dy);
    }

    return true;
}

bool bvh_valid(const struct bvh *b, bvh_node node)
{
    if (!b || node == bvh_nil || node >= b->pool.len) return false;
    return b->pool.v[node].height == 0;
}

struct bbox bvh_bbox(const struct bvh *b, bvh_node node)
{
    assert(bvh_valid(b, node));
    return b->pool.v[node].tight;
}

uint64_t bvh_val(const struct bvh *b, bvh_node node)
{
    assert(bvh_valid(b, node));
    return b->pool.v[node].val;
}


// -----------------------------------------------------------------------------
// validation
// -----------------------------------------------------------------------------

static bool bvh_validate_internal(
        const struct bvh *b, bvh_node u, const struct bvh_node_data *n)
{
    if (n->left == bvh_nil || n->right == bvh_nil) return false;
    if (n->left >= b->pool.len || n->right >= b->pool.len) return false;

    const struct bvh_node_data *l = &b->pool.v[n->left];
    const struct bvh_node_data *r = &b->pool.v[n->right];
    if (l->parent != u || r->parent != u) return false;
    if (l->height < 0 || r->height < 0) return false;
    if (abs(l->height - r->height) > 1) return false;
    if (n->height != 1 + locus_max(l->height, r->height)) return false;

    return bbox_eq(n->box, bbox_union(l->box, r->box));
}

static bool bvh_validate_tree(const struct bvh *b, size_t *out_active)
{
    if (b->root == bvh_nil) return b->len == 0;
    if (b->len == 0 || b->root >= b->pool.len) return false;
    if (b->pool.v[b->root].parent != bvh_nil) return false;

    bvh_node stack[bvh_stack_cap];
    size_t sp = 0;
    stack[sp++] = b->root;

    size_t active = 0;
    size_t leaves = 0;
    while (sp > 0) {
        bvh_node u = stack[--sp];
        if (u == bvh_nil || u >= b->pool.len) return false;

        const struct bvh_node_data *n = &b->pool.v[u];
        if (n->height < 0 || !bbox_valid(n->box)) return false;
        if (++active > b->pool.len - 1) return false;

        if (n->height == 0) {
            if (n->left != bvh_nil || n->right != bvh_nil) return false;
            if (!bbox_valid(n->tight) || !bbox_contains_bbox(n->box, n->tight))
                return false;
            leaves++;
        }
        else {
            if (!bvh_validate_internal(b, u, n)) return false;
            if (sp + 2 > bvh_stack_cap) return false;
            stack[sp++] = n->right;
            stack[sp++] = n->left;
        }
    }

    *out_active = active;
    return leaves == b->len;
}

static bool bvh_validate_freelist(const struct bvh *b, size_t *out_free)
{
    size_t free_count = 0;
    bvh_node cur = b->free_head;
    while (cur != bvh_nil) {
        if (cur >= b->pool.len || b->pool.v[cur].height != -1) return false;
        if (++free_count > b->pool.len - 1) return false;
        cur = b->pool.v[cur].parent;
    }
    *out_free = free_count;
    return true;
}

bool bvh_validate(const struct bvh *b)
{
    if (!b || !isfinite(b->fat_pad) || b->fat_pad < 0.0) return false;
    if (b->pool.len == 0)
        return b->root == bvh_nil && b->free_head == bvh_nil && b->len == 0;
    if (b->pool.v[0].height != -1) return false;

    size_t active = 0;
    size_t free_count = 0;
    if (!bvh_validate_tree(b, &active)) return false;
    if (!bvh_validate_freelist(b, &free_count)) return false;

    return active + free_count == b->pool.len - 1;
}
