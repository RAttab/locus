/* avlx.h
   Rémi Attab (remi.attab@gmail.com), 05 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#ifndef avlx_name
# error "avlx_name must be declared when including avlx.h"
#endif

#ifndef avlx_type
# error "avlx_type must be declared when including avlx.h"
#endif

#ifndef avlx_ctx
# error "avlx_ctx must be declared when including avlx.h"
#endif

#ifndef avlx_cmp
# error "avlx_cmp must be declared when including avlx.h"
#endif

#ifndef avlx_linkage
# define avlx_linkage static
#endif

#define avlx_cat_(prefix, suffix) prefix ## _ ## suffix
#define avlx_cat(prefix, suffix) avlx_cat_(prefix, suffix)
#define avlx_fn(name) avlx_cat(avlx_name, name)


// -----------------------------------------------------------------------------
// avlx
// -----------------------------------------------------------------------------

[[maybe_unused]] constexpr uint32_t avlx_fn(nil) = 0;

struct avlx_fn(node)
{
    avlx_type val;
    uint32_t left, right, parent;
    int8_t height;
};

struct avlx_name
{
    arr(struct avlx_fn(node)) pool;
    uint32_t root;
    uint32_t free_head;
    uint32_t len;
};


// -----------------------------------------------------------------------------
// lifecycle & accessors
// -----------------------------------------------------------------------------

[[maybe_unused]] avlx_linkage void avlx_fn(free)(struct avlx_name *t)
{
    assert(t);
    arr_free(&t->pool);
    *t = (struct avlx_name) {0};
}

[[maybe_unused]] avlx_linkage void avlx_fn(clear)(struct avlx_name *t)
{
    assert(t);
    arr_clear(&t->pool);
    t->root = 0;
    t->free_head = 0;
    t->len = 0;
}

[[maybe_unused]] avlx_linkage struct avlx_fn(node) *avlx_fn(node)(
        struct avlx_name *t, uint32_t u)
{
    assert(t);
    if (!u) return nullptr;
    assert(u <= t->pool.len && t->pool.v[u - 1].height > 0);
    return &t->pool.v[u - 1];
}

[[maybe_unused]] avlx_linkage const struct avlx_fn(node) *avlx_fn(cnode)(
        const struct avlx_name *t, uint32_t u)
{
    assert(t);
    if (!u) return nullptr;
    assert(u <= t->pool.len && t->pool.v[u - 1].height > 0);
    return &t->pool.v[u - 1];
}

[[maybe_unused]] avlx_linkage avlx_type *avlx_fn(val)(
        struct avlx_name *t, uint32_t u)
{
    struct avlx_fn(node) *n = avlx_fn(node)(t, u);
    return n ? &n->val : nullptr;
}

[[maybe_unused]] avlx_linkage const avlx_type *avlx_fn(cval)(
        const struct avlx_name *t, uint32_t u)
{
    const struct avlx_fn(node) *n = avlx_fn(cnode)(t, u);
    return n ? &n->val : nullptr;
}


// -----------------------------------------------------------------------------
// pool & tree helpers
// -----------------------------------------------------------------------------

[[maybe_unused]] static int8_t avlx_fn(height)(
        const struct avlx_name *t, uint32_t u)
{
    return u ? t->pool.v[u - 1].height : 0;
}

[[maybe_unused]] static void avlx_fn(update)(
        struct avlx_name *t, uint32_t u)
{
    struct avlx_fn(node) *n = &t->pool.v[u - 1];
    int8_t hl = avlx_fn(height)(t, n->left);
    int8_t hr = avlx_fn(height)(t, n->right);
    n->height = (int8_t) (1 + locus_max(hl, hr));
#ifdef avlx_aug
    struct avlx_fn(node) *nl = avlx_fn(node)(t, n->left);
    struct avlx_fn(node) *nr = avlx_fn(node)(t, n->right);
    avlx_aug(n, nl, nr);
#endif
}

[[maybe_unused]] static uint32_t avlx_fn(slot_take)(
        struct avlx_name *t, avlx_type val, uint32_t parent)
{
    uint32_t u = 0;
    if (t->free_head) {
        u = t->free_head;
        t->free_head = t->pool.v[u - 1].parent;
    }
    else {
        assert(t->pool.len < UINT32_MAX);
        (void) arr_add(&t->pool);
        u = (uint32_t) t->pool.len;
    }

    t->pool.v[u - 1] = (struct avlx_fn(node)) {
        .val = val,
        .parent = parent,
        .height = 1,
    };
    return u;
}

[[maybe_unused]] static void avlx_fn(release)(
        struct avlx_name *t, uint32_t u)
{
    // Reuse parent to chain released slots into the freelist; height=0 marks inactive.
    t->pool.v[u - 1] = (struct avlx_fn(node)) { .parent = t->free_head };
    t->free_head = u;
}

// Left rotation around x: promotes y = x->right, moves b = y->left to x->right.
[[maybe_unused]] static uint32_t avlx_fn(rot_left)(
        struct avlx_name *t, uint32_t x)
{
    struct avlx_fn(node) *v = t->pool.v;
    uint32_t y = v[x - 1].right;
    assert(y);
    uint32_t b = v[y - 1].left;
    uint32_t p = v[x - 1].parent;

    v[y - 1].left = x;
    v[x - 1].parent = y;
    v[x - 1].right = b;
    if (b) v[b - 1].parent = x;

    v[y - 1].parent = p;
    if (!p) t->root = y;
    else if (v[p - 1].left == x) v[p - 1].left = y;
    else v[p - 1].right = y;

    avlx_fn(update)(t, x);
    avlx_fn(update)(t, y);
    return y;
}

// Right rotation around y: promotes x = y->left, moves b = x->right to y->left.
[[maybe_unused]] static uint32_t avlx_fn(rot_right)(
        struct avlx_name *t, uint32_t y)
{
    struct avlx_fn(node) *v = t->pool.v;
    uint32_t x = v[y - 1].left;
    assert(x);
    uint32_t b = v[x - 1].right;
    uint32_t p = v[y - 1].parent;

    v[x - 1].right = y;
    v[y - 1].parent = x;
    v[y - 1].left = b;
    if (b) v[b - 1].parent = y;

    v[x - 1].parent = p;
    if (!p) t->root = x;
    else if (v[p - 1].left == y) v[p - 1].left = x;
    else v[p - 1].right = x;

    avlx_fn(update)(t, y);
    avlx_fn(update)(t, x);
    return x;
}

[[maybe_unused]] static void avlx_fn(rebalance)(
        struct avlx_name *t, uint32_t cur)
{
    while (cur) {
        avlx_fn(update)(t, cur);
        struct avlx_fn(node) *v = t->pool.v;
        int bf = (int) avlx_fn(height)(t, v[cur - 1].left) -
                 (int) avlx_fn(height)(t, v[cur - 1].right);

        if (bf > 1) {
            uint32_t l = v[cur - 1].left;
            if (avlx_fn(height)(t, v[l - 1].left) < avlx_fn(height)(t, v[l - 1].right))
                avlx_fn(rot_left)(t, l);
            cur = avlx_fn(rot_right)(t, cur);
        }
        else if (bf < -1) {
            uint32_t r = v[cur - 1].right;
            if (avlx_fn(height)(t, v[r - 1].right) < avlx_fn(height)(t, v[r - 1].left))
                avlx_fn(rot_right)(t, r);
            cur = avlx_fn(rot_left)(t, cur);
        }

        cur = t->pool.v[cur - 1].parent;
    }
}

// Replaces 2-child node u with its inorder successor s by relinking pointers
// instead of copying payloads, keeping every surviving node handle invariant.
// Returns the lowest ancestor whose subtree height/augmentation changed.
[[maybe_unused]] static uint32_t avlx_fn(swap_2child)(
        struct avlx_name *t, uint32_t u)
{
    struct avlx_fn(node) *v = t->pool.v;
    uint32_t up = v[u - 1].parent;
    uint32_t ul = v[u - 1].left;
    uint32_t ur = v[u - 1].right;

    uint32_t s = ur;
    while (v[s - 1].left)
        s = v[s - 1].left;

    uint32_t sp = v[s - 1].parent;
    uint32_t sr = v[s - 1].right;
    uint32_t rebal = s;

    // When s is deeper than u->right, splice s out of (sp, sr) and adopt ur.
    if (s != ur) {
        v[sp - 1].left = sr;
        if (sr) v[sr - 1].parent = sp;
        v[s - 1].right = ur;
        v[ur - 1].parent = s;
        rebal = sp;
    }

    // Splice s into u's parent and left-child slots.
    v[s - 1].parent = up;
    if (!up) t->root = s;
    else if (v[up - 1].left == u) v[up - 1].left = s;
    else v[up - 1].right = s;

    v[s - 1].left = ul;
    v[ul - 1].parent = s;
    return rebal;
}


// -----------------------------------------------------------------------------
// navigation & query
// -----------------------------------------------------------------------------

[[maybe_unused]] avlx_linkage uint32_t avlx_fn(first)(const struct avlx_name *t)
{
    assert(t);
    uint32_t cur = t->root;
    if (!cur) return 0;
    while (t->pool.v[cur - 1].left)
        cur = t->pool.v[cur - 1].left;
    return cur;
}

[[maybe_unused]] avlx_linkage uint32_t avlx_fn(last)(const struct avlx_name *t)
{
    assert(t);
    uint32_t cur = t->root;
    if (!cur) return 0;
    while (t->pool.v[cur - 1].right)
        cur = t->pool.v[cur - 1].right;
    return cur;
}

[[maybe_unused]] avlx_linkage uint32_t avlx_fn(next)(
        const struct avlx_name *t, uint32_t u)
{
    assert(t);
    if (!u) return 0;
    assert(u <= t->pool.len && t->pool.v[u - 1].height > 0);

    const struct avlx_fn(node) *v = t->pool.v;
    if (v[u - 1].right) {
        uint32_t cur = v[u - 1].right;
        while (v[cur - 1].left)
            cur = v[cur - 1].left;
        return cur;
    }

    uint32_t cur = u;
    uint32_t p = v[cur - 1].parent;
    while (p && cur == v[p - 1].right) {
        cur = p;
        p = v[cur - 1].parent;
    }
    return p;
}

[[maybe_unused]] avlx_linkage uint32_t avlx_fn(prev)(
        const struct avlx_name *t, uint32_t u)
{
    assert(t);
    if (!u) return 0;
    assert(u <= t->pool.len && t->pool.v[u - 1].height > 0);

    const struct avlx_fn(node) *v = t->pool.v;
    if (v[u - 1].left) {
        uint32_t cur = v[u - 1].left;
        while (v[cur - 1].right)
            cur = v[cur - 1].right;
        return cur;
    }

    uint32_t cur = u;
    uint32_t p = v[cur - 1].parent;
    while (p && cur == v[p - 1].left) {
        cur = p;
        p = v[cur - 1].parent;
    }
    return p;
}

[[maybe_unused]] avlx_linkage uint32_t avlx_fn(lower_bound)(
        const struct avlx_name *t, const avlx_type *key, avlx_ctx ctx)
{
    assert(t && key);
    (void) ctx;

    uint32_t cur = t->root;
    uint32_t best = 0;
    while (cur) {
        const struct avlx_fn(node) *n = &t->pool.v[cur - 1];
        if (avlx_cmp(&n->val, key, ctx) >= 0) {
            best = cur;
            cur = n->left;
        }
        else cur = n->right;
    }
    return best;
}


// -----------------------------------------------------------------------------
// mutation
// -----------------------------------------------------------------------------

[[maybe_unused]] avlx_linkage uint32_t avlx_fn(insert)(
        struct avlx_name *t, avlx_type val, avlx_ctx ctx)
{
    assert(t);
    (void) ctx;

    uint32_t cur = t->root;
    uint32_t parent = 0;
    bool go_left = false;

    while (cur) {
        parent = cur;
        const struct avlx_fn(node) *n = &t->pool.v[cur - 1];
        if (avlx_cmp(&val, &n->val, ctx) < 0) {
            go_left = true;
            cur = n->left;
        }
        else {
            go_left = false;
            cur = n->right;
        }
    }

    uint32_t u = avlx_fn(slot_take)(t, val, parent);
    if (!parent) t->root = u;
    else if (go_left) t->pool.v[parent - 1].left = u;
    else t->pool.v[parent - 1].right = u;

    t->len++;
    avlx_fn(update)(t, u);
    avlx_fn(rebalance)(t, parent);
    return u;
}

[[maybe_unused]] avlx_linkage void avlx_fn(erase)(
        struct avlx_name *t, uint32_t u)
{
    assert(t);
    if (!u) return;
    assert(u <= t->pool.len && t->len > 0 && t->pool.v[u - 1].height > 0);

    struct avlx_fn(node) *v = t->pool.v;
    uint32_t rebal = 0;

    if (v[u - 1].left && v[u - 1].right) {
        rebal = avlx_fn(swap_2child)(t, u);
    }
    else {
        uint32_t child = v[u - 1].left ? v[u - 1].left : v[u - 1].right;
        uint32_t p = v[u - 1].parent;
        if (child) v[child - 1].parent = p;
        if (!p) t->root = child;
        else if (v[p - 1].left == u) v[p - 1].left = child;
        else v[p - 1].right = child;
        rebal = p;
    }

    avlx_fn(release)(t, u);
    t->len--;
    avlx_fn(rebalance)(t, rebal);
}

[[maybe_unused]] avlx_linkage void avlx_fn(update_up)(
        struct avlx_name *t, uint32_t u)
{
    assert(t);
    while (u) {
        assert(u <= t->pool.len && t->pool.v[u - 1].height > 0);
        avlx_fn(update)(t, u);
        u = t->pool.v[u - 1].parent;
    }
}


// -----------------------------------------------------------------------------
// footer
// -----------------------------------------------------------------------------

#undef avlx_cat_
#undef avlx_cat
#undef avlx_fn

#undef avlx_linkage
#undef avlx_aug
#undef avlx_cmp
#undef avlx_ctx
#undef avlx_type
#undef avlx_name
