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

struct bvh_heap_item
{
    double inh;
    bvh_node node;
};

struct bvh_heap
{
    struct bvh_heap_item *v;
    size_t len, cap;
    struct bvh_heap_item stack[bvh_stack_cap];
    arr(struct bvh_heap_item) dyn;
};

static inline void bvh_heap_free(struct bvh_heap *h)
{
    arr_free(&h->dyn);
}

static inline bool bvh_heap_less(struct bvh_heap_item a, struct bvh_heap_item b)
{
    return (a.inh != b.inh) ? (a.inh < b.inh) : (a.node < b.node);
}

static void bvh_heap_push(struct bvh_heap *h, struct bvh_heap_item item)
{
    if (unlikely(h->len == h->cap)) {
        size_t next_cap = h->cap * 2U;
        if (h->v == h->stack) {
            arr_reserve(&h->dyn, next_cap);
            memcpy(h->dyn.v, h->stack, h->len * sizeof(*h->v));
        }
        else {
            arr_reserve(&h->dyn, next_cap);
        }
        h->v = h->dyn.v;
        h->cap = h->dyn.cap;
    }

    size_t i = h->len++;
    while (i > 0) {
        size_t p = (i - 1U) / 2U;
        if (!bvh_heap_less(item, h->v[p])) break;
        h->v[i] = h->v[p];
        i = p;
    }
    h->v[i] = item;
}

static struct bvh_heap_item bvh_heap_pop(struct bvh_heap *h)
{
    struct bvh_heap_item top = h->v[0];
    struct bvh_heap_item last = h->v[--h->len];
    if (h->len == 0) return top;

    size_t i = 0;
    while (true) {
        size_t l = 2U * i + 1U;
        if (l >= h->len) break;
        size_t r = l + 1U;
        size_t best = (r < h->len && bvh_heap_less(h->v[r], h->v[l])) ? r : l;
        if (!bvh_heap_less(h->v[best], last)) break;
        h->v[i] = h->v[best];
        i = best;
    }
    h->v[i] = last;
    return top;
}

// Branch-and-bound best-first search minimizing SAH quarter-perimeter insertion cost.
static bvh_node bvh_best_sibling(const struct bvh *b, struct bbox leaf_box)
{
    const struct bvh_node_data *v = b->pool.v;
    double leaf_q = bvh_qperim(leaf_box);
    bvh_node best = b->root;
    double root_uq = bvh_qperim(bbox_union(v[best].box, leaf_box));
    double best_cost = root_uq;
    if (v[best].height == 0) return best;

    double root_inh = root_uq - bvh_qperim(v[best].box);
    if (!(leaf_q + root_inh < best_cost)) return best;

    locus_cleanup(bvh_heap_free) struct bvh_heap heap = {
        .cap = bvh_stack_cap,
    };
    heap.v = heap.stack;
    bvh_heap_push(&heap, (struct bvh_heap_item) { .inh = root_inh, .node = best });

    while (heap.len > 0) {
        struct bvh_heap_item cur = bvh_heap_pop(&heap);
        if (!(leaf_q + cur.inh < best_cost)) break;

        const struct bvh_node_data *n = &v[cur.node];
        bvh_node c[2] = { n->left, n->right };
        double u_q[2] = {
            bvh_qperim(bbox_union(v[c[0]].box, leaf_box)),
            bvh_qperim(bbox_union(v[c[1]].box, leaf_box)),
        };
        double cost[2] = { u_q[0] + cur.inh, u_q[1] + cur.inh };

        for (size_t k = 0; k < 2; ++k) {
            if (cost[k] < best_cost) {
                best_cost = cost[k];
                best = c[k];
            }
        }
        for (size_t k = 0; k < 2; ++k) {
            if (v[c[k]].height == 0) continue;
            double c_inh = cur.inh + (u_q[k] - bvh_qperim(v[c[k]].box));
            if (leaf_q + c_inh < best_cost)
                bvh_heap_push(&heap, (struct bvh_heap_item) { .inh = c_inh, .node = c[k] });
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

void bvh_reserve(struct bvh *b, size_t leaf_cap)
{
    assert(b);
    if (leaf_cap == 0) return;
    size_t need = 0;
    assert(!ckd_mul(&need, leaf_cap, 2U) && !ckd_add(&need, need, 1U));
    assert(need <= UINT32_MAX);
    arr_reserve(&b->pool, need);
}

struct bvh_bulk_work
{
    struct pt center;
    uint32_t orig_ix;
};

static inline bool bvh_bulk_less(
        struct bvh_bulk_work a, struct bvh_bulk_work b, bool use_x)
{
    double va = use_x ? a.center.x : a.center.y;
    double vb = use_x ? b.center.x : b.center.y;
    if (va != vb) return va < vb;
    return a.orig_ix < b.orig_ix;
}

static void bvh_bulk_nth(struct bvh_bulk_work *w, size_t n, size_t k, bool use_x)
{
    size_t lo = 0;
    size_t hi = n - 1U;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2U;
        if (bvh_bulk_less(w[mid], w[lo], use_x)) w[mid] = locus_xchg(&w[lo], w[mid]);
        if (bvh_bulk_less(w[hi], w[lo], use_x))  w[hi] = locus_xchg(&w[lo], w[hi]);
        if (bvh_bulk_less(w[hi], w[mid], use_x)) w[hi] = locus_xchg(&w[mid], w[hi]);

        struct bvh_bulk_work pivot = w[mid];
        size_t i = lo;
        size_t j = hi;
        while (true) {
            while (bvh_bulk_less(w[i], pivot, use_x)) i++;
            while (bvh_bulk_less(pivot, w[j], use_x)) j--;
            if (i >= j) break;
            w[i] = locus_xchg(&w[j], w[i]);
            i++;
            j--;
        }
        if (k <= j) hi = j;
        else lo = j + 1U;
    }
}

static bvh_node bvh_build_bulk_rec(
        struct bvh *b, struct bvh_bulk_work *w, size_t n,
        const struct bvh_bulk_item *items, bvh_node parent, bvh_node *opt_out_nodes)
{
    if (n == 1U) {
        bvh_node u = bvh_alloc_node(b);
        uint32_t ix = w[0].orig_ix;
        struct bbox box = items[ix].box;
        b->pool.v[u] = (struct bvh_node_data) {
            .box = bvh_fatten(box, b->fat_pad, pt_nil()),
            .parent = parent,
            .height = 0,
            .tight = box,
            .val = items[ix].val,
        };
        if (opt_out_nodes) opt_out_nodes[ix] = u;
        return u;
    }

    double min_x = w[0].center.x, max_x = min_x;
    double min_y = w[0].center.y, max_y = min_y;
    for (size_t i = 1; i < n; ++i) {
        min_x = locus_min(min_x, w[i].center.x);
        max_x = locus_max(max_x, w[i].center.x);
        min_y = locus_min(min_y, w[i].center.y);
        max_y = locus_max(max_y, w[i].center.y);
    }
    bool use_x = (0.5 * max_x - 0.5 * min_x) >= (0.5 * max_y - 0.5 * min_y);
    size_t mid = n / 2U;
    bvh_bulk_nth(w, n, mid, use_x);

    bvh_node u = bvh_alloc_node(b);
    b->pool.v[u].parent = parent;
    bvh_node l = bvh_build_bulk_rec(b, w, mid, items, u, opt_out_nodes);
    bvh_node r = bvh_build_bulk_rec(b, w + mid, n - mid, items, u, opt_out_nodes);
    b->pool.v[u].left = l;
    b->pool.v[u].right = r;
    bvh_node_sync(b, u);
    return u;
}

void bvh_build_bulk(
        struct bvh *b, const struct bvh_bulk_item *items, size_t len,
        bvh_node *opt_out_nodes)
{
    assert(b && isfinite(b->fat_pad) && b->fat_pad >= 0.0);
    assert(len <= UINT32_MAX);
    assert(!len || items);

    bvh_clear(b);
    if (!len) return;

    if (opt_out_nodes) {
        for (size_t i = 0; i < len; ++i)
            opt_out_nodes[i] = bvh_nil;
    }

    locus_cleanup(arr_cleanup) arr(struct bvh_bulk_work) work = {0};
    arr_reserve(&work, len);
    for (size_t i = 0; i < len; ++i) {
        if (!bbox_valid(items[i].box)) continue;
        arr_push(&work, ((struct bvh_bulk_work) {
            .center = bbox_center(items[i].box),
            .orig_ix = (uint32_t) i,
        }));
    }
    if (!work.len) return;

    bvh_reserve(b, work.len);
    b->root = bvh_build_bulk_rec(b, work.v, work.len, items, bvh_nil, opt_out_nodes);
    b->len = (uint32_t) work.len;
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
    if (n->left == bvh_nil || n->right == bvh_nil || n->left == n->right) return false;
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
    struct
    {
        double d;
        double dq;
        double d2;
        bvh_node node;
        struct bbox box;
        uint64_t val;
    } best;
};

static inline bool bvh_near_cand_ok(
        const struct bvh_near_state *s, struct bbox box, double d2)
{
    if (!isfinite(s->best.d2)) {
        if (isfinite(d2) || isinf(s->best.dq)) return true;
        return bvh_box_dist_q(box, s->p) <= s->best.dq;
    }
    if (s->best.d2 < DBL_MIN) {
        if (d2 >= 4.0 * DBL_MIN) return false;
        return bbox_dist(box, s->p) <= s->best.d;
    }
    return d2 <= s->best.d2;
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

    double d = (d2 < DBL_MIN || s->best.d2 < DBL_MIN) ? bbox_dist(n->tight, s->p) : INFINITY;
    double dq = isfinite(d2) ? INFINITY : bvh_box_dist_q(n->tight, s->p);

    bool better = !s->found;
    if (s->found) {
        if (!isfinite(s->best.d2))
            better = isfinite(d2) || dq < s->best.dq;
        else if (s->best.d2 < DBL_MIN)
            better = d < s->best.d;
        else
            better = d2 < s->best.d2;
    }
    if (!better) return;

    s->found = true;
    s->best = (typeof(s->best)) {
        .d = d,
        .dq = dq,
        .d2 = d2,
        .node = node,
        .box = n->tight,
        .val = n->val,
    };
}

bool bvh_query_nearest(
        const struct bvh *b, struct pt p, double max_dist, struct bvh_hit *out)
{
    assert(b);
    if (out) *out = (struct bvh_hit) { .node = bvh_nil, .box = bbox_nil() };

    if (b->root == bvh_nil || !pt_finite(p) || isnan(max_dist)) return false;

    bool unbounded = (max_dist < 0.0 || isinf(max_dist));
    struct bvh_near_state s = {
        .p = p,
        .best = {
            .d = unbounded ? INFINITY : max_dist,
            .dq = unbounded ? INFINITY : (0.25 * max_dist),
            .d2 = unbounded ? INFINITY : (max_dist * max_dist),
        },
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
            if (s.found && s.best.d2 == 0.0 && s.best.d == 0.0) break;
            continue;
        }
        bvh_near_push_children(b, &s, n, stack, &sp);
    }

    if (!s.found) return false;
    if (out) {
        *out = (struct bvh_hit) {
            .node = s.best.node,
            .box = s.best.box,
            .val = s.best.val,
            .dist2 = s.best.d2,
        };
    }
    return true;
}
