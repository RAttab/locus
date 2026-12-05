/* avl_test.c
   Rémi Attab (remi.attab@gmail.com), 05 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void avl_u64_check_val(
        struct test_loc loc, const struct avl_u64 *t, uint32_t u, uint64_t exp)
{
    test_scope_push(loc, "u=%u", u);
    const uint64_t *p = avl_u64_cval(t, u);
    expect_not_null(p);
    if (p) expect_eq(*p, exp);
    test_scope_pop();
}

static void avl_u64_verify_node(
        const struct avl_u64 *t,
        uint32_t u,
        uint32_t exp_parent,
        const struct avl_u64_ctx *ctx,
        uint32_t *visited,
        int8_t *out_h)
{
    const struct avl_u64_node *n = avl_u64_cnode(t, u);
    require_not_null(n);
    expect_eq_f(n->parent, exp_parent, "u=%u", u);
    expect_lt_f(*visited, t->len, "cycle at u=%u", u);
    if (*visited >= t->len) {
        *out_h = 0;
        return;
    }
    (*visited)++;

    int8_t hl = 0;
    int8_t hr = 0;
    if (n->left) {
        const struct avl_u64_node *nl = avl_u64_cnode(t, n->left);
        if (nl) expect_le_f(avl_u64_cmp(&nl->val, &n->val, ctx), 0, "left bst u=%u", u);
        avl_u64_verify_node(t, n->left, u, ctx, visited, &hl);
    }
    if (n->right) {
        const struct avl_u64_node *nr = avl_u64_cnode(t, n->right);
        if (nr) expect_ge_f(avl_u64_cmp(&nr->val, &n->val, ctx), 0, "right bst u=%u", u);
        avl_u64_verify_node(t, n->right, u, ctx, visited, &hr);
    }

    int8_t exp_h = (int8_t) (1 + locus_max(hl, hr));
    expect_eq_f(n->height, exp_h, "height u=%u", u);
    int bf = (int) hl - (int) hr;
    expect_ge_f(bf, -1, "bf u=%u", u);
    expect_le_f(bf, 1, "bf u=%u", u);
    *out_h = exp_h;
}

static void avl_u64_check_invariants(
        struct test_loc loc, const struct avl_u64 *t, const struct avl_u64_ctx *ctx)
{
    test_scope_push(loc, "len=%u", t->len);

    if (!t->len) {
        expect_eq(t->root, avl_u64_nil);
        expect_eq(avl_u64_first(t), 0u);
        expect_eq(avl_u64_last(t), 0u);
        test_scope_pop();
        return;
    }

    expect_ne(t->root, 0u);
    uint32_t visited = 0;
    int8_t h = 0;
    if (t->root) avl_u64_verify_node(t, t->root, 0, ctx, &visited, &h);
    expect_eq(visited, t->len);

    // Forward and backward cursor walk must visit t->len sorted nodes.
    uint32_t fwd = 0;
    uint32_t prev = 0;
    for (uint32_t u = avl_u64_first(t); u; u = avl_u64_next(t, u)) {
        if (prev) {
            expect_le(avl_u64_cmp(avl_u64_cval(t, prev), avl_u64_cval(t, u), ctx), 0);
            expect_eq(avl_u64_prev(t, u), prev);
        }
        prev = u;
        fwd++;
        if (fwd > t->len) break;
    }
    expect_eq(fwd, t->len);
    expect_eq(prev, avl_u64_last(t));

    uint32_t bwd = 0;
    uint32_t next = 0;
    for (uint32_t u = avl_u64_last(t); u; u = avl_u64_prev(t, u)) {
        if (next) expect_eq(avl_u64_next(t, u), next);
        next = u;
        bwd++;
        if (bwd > t->len) break;
    }
    expect_eq(bwd, t->len);
    expect_eq(next, avl_u64_first(t));

    test_scope_pop();
}

static void avl_aug_verify_node(
        const struct avl_aug *t,
        uint32_t u,
        uint32_t exp_parent,
        uint32_t *visited,
        int8_t *out_h,
        int64_t *out_sum,
        uint32_t *out_count)
{
    const struct avl_aug_node *n = avl_aug_cnode(t, u);
    require_not_null(n);
    expect_eq_f(n->parent, exp_parent, "u=%u", u);
    expect_lt_f(*visited, t->len, "cycle at u=%u", u);
    if (*visited >= t->len) {
        *out_h = 0;
        *out_sum = 0;
        *out_count = 0;
        return;
    }
    (*visited)++;

    int8_t hl = 0;
    int8_t hr = 0;
    int64_t sl = 0;
    int64_t sr = 0;
    uint32_t cl = 0;
    uint32_t cr = 0;

    if (n->left) {
        const struct avl_aug_node *nl = avl_aug_cnode(t, n->left);
        if (nl) expect_le_f(avl_aug_cmp(&nl->val, &n->val, 0), 0, "left bst u=%u", u);
        avl_aug_verify_node(t, n->left, u, visited, &hl, &sl, &cl);
    }
    if (n->right) {
        const struct avl_aug_node *nr = avl_aug_cnode(t, n->right);
        if (nr) expect_ge_f(avl_aug_cmp(&nr->val, &n->val, 0), 0, "right bst u=%u", u);
        avl_aug_verify_node(t, n->right, u, visited, &hr, &sr, &cr);
    }

    int8_t exp_h = (int8_t) (1 + locus_max(hl, hr));
    int64_t exp_sum = n->val.weight + sl + sr;
    uint32_t exp_count = 1u + cl + cr;

    expect_eq_f(n->height, exp_h, "height u=%u", u);
    expect_eq_f(n->val.sub_sum, exp_sum, "sub_sum u=%u", u);
    expect_eq_f(n->val.sub_count, exp_count, "sub_count u=%u", u);

    int bf = (int) hl - (int) hr;
    expect_ge_f(bf, -1, "bf u=%u", u);
    expect_le_f(bf, 1, "bf u=%u", u);

    *out_h = exp_h;
    *out_sum = exp_sum;
    *out_count = exp_count;
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_avl_empty_and_lifecycle(void)
{
    struct avl_u64 t = {0};
    struct avl_u64_ctx ctx = { .desc = false };

    expect_eq(t.root, avl_u64_nil);
    expect_eq(t.free_head, 0u);
    expect_eq(t.len, 0u);
    expect_eq(t.pool.len, 0ULL);
    expect_eq(t.pool.cap, 0ULL);

    expect_null(avl_u64_node(&t, 0));
    expect_null(avl_u64_cnode(&t, 0));
    expect_null(avl_u64_val(&t, 0));
    expect_null(avl_u64_cval(&t, 0));
    expect_eq(avl_u64_first(&t), 0u);
    expect_eq(avl_u64_last(&t), 0u);
    expect_eq(avl_u64_prev(&t, 0), 0u);
    expect_eq(avl_u64_next(&t, 0), 0u);

    uint64_t key = 42;
    expect_eq(avl_u64_lower_bound(&t, &key, &ctx), 0u);

    // No-op operations on empty / nil handles.
    avl_u64_erase(&t, 0);
    avl_u64_update_up(&t, 0);
    avl_u64_clear(&t);
    avl_u64_free(&t);
    avl_u64_free(&t);

    // Populate, clear (retaining capacity), repopulate, then double-free.
    for (uint64_t i = 0; i < 32; ++i) {
        uint32_t u = avl_u64_insert(&t, i * 3, &ctx);
        expect_ne(u, 0u);
    }
    expect_eq(t.len, 32u);
    size_t cap_before_clear = t.pool.cap;
    expect_ge(cap_before_clear, 32ULL);

    avl_u64_clear(&t);
    expect_eq(t.root, 0u);
    expect_eq(t.free_head, 0u);
    expect_eq(t.len, 0u);
    expect_eq(t.pool.len, 0ULL);
    expect_eq(t.pool.cap, cap_before_clear);
    avl_u64_check_invariants(test_loc_here(), &t, &ctx);

    uint32_t u1 = avl_u64_insert(&t, 99, &ctx);
    expect_eq(u1, 1u);
    expect_eq(t.pool.cap, cap_before_clear);
    avl_u64_check_invariants(test_loc_here(), &t, &ctx);

    avl_u64_free(&t);
    expect_eq(t.root, 0u);
    expect_eq(t.len, 0u);
    expect_null(t.pool.v);
    avl_u64_free(&t);
}

static void avl_check_rotation_triple(
        struct test_loc loc, uint64_t a, uint64_t b, uint64_t c)
{
    test_scope_push(loc, "seq=(%lu,%lu,%lu)", a, b, c);
    struct avl_u64 t = {0};
    struct avl_u64_ctx ctx = { .desc = false };

    uint32_t ha = avl_u64_insert(&t, a, &ctx);
    uint32_t hb = avl_u64_insert(&t, b, &ctx);
    uint32_t hc = avl_u64_insert(&t, c, &ctx);

    avl_u64_check_invariants(test_loc_here(), &t, &ctx);
    expect_eq(t.len, 3u);
    const struct avl_u64_node *rn = avl_u64_cnode(&t, t.root);
    require_not_null(rn);
    expect_eq(rn->height, 2);

    // Every handle still points to its original value after rebalancing.
    avl_u64_check_val(test_loc_here(), &t, ha, a);
    avl_u64_check_val(test_loc_here(), &t, hb, b);
    avl_u64_check_val(test_loc_here(), &t, hc, c);

    uint32_t first = avl_u64_first(&t);
    uint32_t mid = avl_u64_next(&t, first);
    uint32_t last = avl_u64_next(&t, mid);
    expect_eq(t.root, mid);
    avl_u64_check_val(test_loc_here(), &t, first, 10ULL);
    avl_u64_check_val(test_loc_here(), &t, mid, 20ULL);
    avl_u64_check_val(test_loc_here(), &t, last, 30ULL);
    expect_eq(avl_u64_last(&t), last);
    expect_eq(avl_u64_next(&t, last), 0u);
    expect_eq(avl_u64_prev(&t, first), 0u);

    avl_u64_free(&t);
    test_scope_pop();
}

static void t_avl_rotations_and_order(void)
{
    // LL, RR, LR, RL single/double rotations.
    avl_check_rotation_triple(test_loc_here(), 30, 20, 10);
    avl_check_rotation_triple(test_loc_here(), 10, 20, 30);
    avl_check_rotation_triple(test_loc_here(), 30, 10, 20);
    avl_check_rotation_triple(test_loc_here(), 10, 30, 20);

    // Ascending & descending sequential inserts + lower_bound + ctx flip.
    for (int dir = 0; dir < 2; ++dir) {
        struct avl_u64 t = {0};
        struct avl_u64_ctx ctx = { .desc = (dir == 1) };
        uint32_t handles[64] = {0};

        for (uint64_t i = 0; i < 64; ++i) {
            uint64_t val = (dir == 0) ? (i * 2 + 2) : ((63 - i) * 2 + 2);
            handles[i] = avl_u64_insert(&t, val, &ctx);
        }
        avl_u64_check_invariants(test_loc_here(), &t, &ctx);

        for (uint64_t i = 0; i < 64; ++i) {
            uint64_t exp = (dir == 0) ? (i * 2 + 2) : ((63 - i) * 2 + 2);
            avl_u64_check_val(test_loc_here(), &t, handles[i], exp);
        }

        if (!ctx.desc) {
            uint64_t below = 1;
            uint64_t exact = 20;
            uint64_t gap = 21;
            uint64_t above = 200;
            avl_u64_check_val(test_loc_here(), &t, avl_u64_lower_bound(&t, &below, &ctx), 2ULL);
            avl_u64_check_val(test_loc_here(), &t, avl_u64_lower_bound(&t, &exact, &ctx), 20ULL);
            avl_u64_check_val(test_loc_here(), &t, avl_u64_lower_bound(&t, &gap, &ctx), 22ULL);
            expect_eq(avl_u64_lower_bound(&t, &above, &ctx), 0u);
        }

        avl_u64_free(&t);
    }

    // Duplicate keys: lower_bound returns leftmost duplicate, next visits all.
    struct avl_u64 dup = {0};
    struct avl_u64_ctx ctx = { .desc = false };
    uint32_t d0 = avl_u64_insert(&dup, 5, &ctx);
    uint32_t d1 = avl_u64_insert(&dup, 10, &ctx);
    uint32_t d2 = avl_u64_insert(&dup, 10, &ctx);
    uint32_t d3 = avl_u64_insert(&dup, 20, &ctx);
    uint32_t d4 = avl_u64_insert(&dup, 10, &ctx);
    uint32_t d5 = avl_u64_insert(&dup, 10, &ctx);
    avl_u64_check_invariants(test_loc_here(), &dup, &ctx);

    uint64_t k10 = 10;
    uint32_t lb = avl_u64_lower_bound(&dup, &k10, &ctx);
    expect_eq(lb, avl_u64_next(&dup, d0));
    avl_u64_check_val(test_loc_here(), &dup, lb, 10ULL);

    uint32_t seen[4] = {0};
    uint32_t cur = lb;
    for (size_t i = 0; i < 4; ++i) {
        expect_ne(cur, 0u);
        if (cur) avl_u64_check_val(test_loc_here(), &dup, cur, 10ULL);
        seen[i] = cur;
        cur = avl_u64_next(&dup, cur);
    }
    expect_eq(cur, d3);
    // All four duplicate handles are distinct and match d1, d2, d4, d5.
    for (size_t i = 0; i < 4; ++i) {
        expect(seen[i] == d1 || seen[i] == d2 || seen[i] == d4 || seen[i] == d5);
        for (size_t j = i + 1; j < 4; ++j)
            expect_ne(seen[i], seen[j]);
    }

    avl_u64_free(&dup);
}

static void t_avl_erase_2child_handle_stability(void)
{
    struct avl_u64_ctx ctx = { .desc = false };

    // Case 1: Erase root with adjacent successor (s == u->right, s->right != 0).
    {
        struct avl_u64 t = {0};
        uint32_t h20 = avl_u64_insert(&t, 20, &ctx);
        uint32_t h10 = avl_u64_insert(&t, 10, &ctx);
        uint32_t h30 = avl_u64_insert(&t, 30, &ctx);
        uint32_t h05 = avl_u64_insert(&t, 5, &ctx);
        uint32_t h35 = avl_u64_insert(&t, 35, &ctx);
        require(t.root == h20);
        const struct avl_u64_node *n20 = avl_u64_cnode(&t, h20);
        const struct avl_u64_node *n30 = avl_u64_cnode(&t, h30);
        require_not_null(n20);
        require_not_null(n30);
        require(n20->right == h30);
        require(n30->left == 0u);

        avl_u64_erase(&t, h20);
        avl_u64_check_invariants(test_loc_here(), &t, &ctx);
        expect_eq(t.len, 4u);
        expect_eq(t.root, h30);
        avl_u64_check_val(test_loc_here(), &t, h10, 10ULL);
        avl_u64_check_val(test_loc_here(), &t, h30, 30ULL);
        avl_u64_check_val(test_loc_here(), &t, h05, 5ULL);
        avl_u64_check_val(test_loc_here(), &t, h35, 35ULL);

        // Freelist slot from h20 is reused without growing pool.len.
        size_t pool_len = t.pool.len;
        uint32_t h25 = avl_u64_insert(&t, 25, &ctx);
        expect_eq(h25, h20);
        expect_eq(t.pool.len, pool_len);
        avl_u64_check_invariants(test_loc_here(), &t, &ctx);

        avl_u64_free(&t);
    }

    // Case 2: Erase root with deep successor (s != u->right) that also has s->right != 0.
    {
        struct avl_u64 t = {0};
        uint64_t keys[] = { 40, 20, 60, 10, 30, 50, 70, 5, 45, 55, 65, 80, 47 };
        uint32_t h[array_len(keys)] = {0};
        for (size_t i = 0; i < array_len(keys); ++i)
            h[i] = avl_u64_insert(&t, keys[i], &ctx);

        require(t.root == h[0]);
        // Successor of 40 is 45 (h[8]), whose parent is 50 (h[5]) and right is 47 (h[12]).
        const struct avl_u64_node *n0 = avl_u64_cnode(&t, h[0]);
        const struct avl_u64_node *n8 = avl_u64_cnode(&t, h[8]);
        require_not_null(n0);
        require_not_null(n8);
        require(n0->right != h[8]);
        require(n8->right == h[12]);

        avl_u64_erase(&t, h[0]);
        avl_u64_check_invariants(test_loc_here(), &t, &ctx);
        expect_eq(t.len, array_len(keys) - 1);
        expect_eq(t.root, h[8]);

        for (size_t i = 1; i < array_len(keys); ++i)
            avl_u64_check_val(test_loc_here(), &t, h[i], keys[i]);

        // Also erase non-root 2-child node h[1] (20, deep or adjacent).
        avl_u64_erase(&t, h[1]);
        avl_u64_check_invariants(test_loc_here(), &t, &ctx);
        for (size_t i = 2; i < array_len(keys); ++i)
            avl_u64_check_val(test_loc_here(), &t, h[i], keys[i]);

        avl_u64_free(&t);
    }

    // Case 3: Erase non-root 2-child node with deep successor triggering rotation.
    {
        struct avl_u64 t = {0};
        uint64_t keys[] = { 100, 50, 150, 25, 75, 125, 175, 60, 80, 110, 140, 160, 200, 65 };
        uint32_t h[array_len(keys)] = {0};
        for (size_t i = 0; i < array_len(keys); ++i)
            h[i] = avl_u64_insert(&t, keys[i], &ctx);

        // Erase 50 (h[1]), whose successor is 60 (h[7]) with right child 65 (h[13]).
        avl_u64_erase(&t, h[1]);
        avl_u64_check_invariants(test_loc_here(), &t, &ctx);
        for (size_t i = 0; i < array_len(keys); ++i) {
            if (i == 1) continue;
            avl_u64_check_val(test_loc_here(), &t, h[i], keys[i]);
        }

        avl_u64_free(&t);
    }
}

static void t_avl_erase_root_cases(void)
{
    struct avl_u64_ctx ctx = { .desc = false };

    // Sole node of a 1-node tree: clears root/len and reuses slot 1.
    {
        struct avl_u64 t = {0};
        uint32_t h1 = avl_u64_insert(&t, 10, &ctx);
        expect_eq(h1, 1u);
        expect_eq(t.root, 1u);
        expect_eq(t.len, 1u);

        avl_u64_erase(&t, h1);
        avl_u64_check_invariants(test_loc_here(), &t, &ctx);
        expect_eq(t.root, 0u);
        expect_eq(t.len, 0u);

        size_t pool_len = t.pool.len;
        uint32_t h2 = avl_u64_insert(&t, 20, &ctx);
        expect_eq(h2, 1u);
        expect_eq(t.pool.len, pool_len);
        expect_eq(t.root, 1u);
        expect_eq(t.len, 1u);
        avl_u64_check_val(test_loc_here(), &t, h2, 20ULL);
        avl_u64_check_invariants(test_loc_here(), &t, &ctx);

        avl_u64_free(&t);
    }

    // 1-child root with left-only child.
    {
        struct avl_u64 t = {0};
        uint32_t h20 = avl_u64_insert(&t, 20, &ctx);
        uint32_t h10 = avl_u64_insert(&t, 10, &ctx);
        const struct avl_u64_node *r = avl_u64_cnode(&t, h20);
        require_not_null(r);
        require(t.root == h20 && r->left == h10 && r->right == 0u);

        avl_u64_erase(&t, h20);
        avl_u64_check_invariants(test_loc_here(), &t, &ctx);
        expect_eq(t.root, h10);
        expect_eq(t.len, 1u);
        const struct avl_u64_node *n = avl_u64_cnode(&t, h10);
        require_not_null(n);
        expect_eq(n->parent, 0u);
        expect_eq(n->height, 1);
        avl_u64_check_val(test_loc_here(), &t, h10, 10ULL);

        size_t pool_len = t.pool.len;
        uint32_t hr = avl_u64_insert(&t, 30, &ctx);
        expect_eq(hr, h20);
        expect_eq(t.pool.len, pool_len);
        avl_u64_check_invariants(test_loc_here(), &t, &ctx);

        avl_u64_free(&t);
    }

    // 1-child root with right-only child.
    {
        struct avl_u64 t = {0};
        uint32_t h10 = avl_u64_insert(&t, 10, &ctx);
        uint32_t h20 = avl_u64_insert(&t, 20, &ctx);
        const struct avl_u64_node *r = avl_u64_cnode(&t, h10);
        require_not_null(r);
        require(t.root == h10 && r->left == 0u && r->right == h20);

        avl_u64_erase(&t, h10);
        avl_u64_check_invariants(test_loc_here(), &t, &ctx);
        expect_eq(t.root, h20);
        expect_eq(t.len, 1u);
        const struct avl_u64_node *n = avl_u64_cnode(&t, h20);
        require_not_null(n);
        expect_eq(n->parent, 0u);
        expect_eq(n->height, 1);
        avl_u64_check_val(test_loc_here(), &t, h20, 20ULL);

        size_t pool_len = t.pool.len;
        uint32_t hr = avl_u64_insert(&t, 5, &ctx);
        expect_eq(hr, h10);
        expect_eq(t.pool.len, pool_len);
        avl_u64_check_invariants(test_loc_here(), &t, &ctx);

        avl_u64_free(&t);
    }
}

static void t_avl_augmented_and_update_up(void)
{
    struct avl_aug t = {0};
    static const struct { int64_t key; int64_t weight; } items[] = {
        { 50, 10 }, { 20, -3 }, { 80, 25 }, { 10, 4 }, { 30, 7 },
        { 70, -8 }, { 90, 12 }, { 60, 15 }, { 75, 2 },
    };
    uint32_t handles[array_len(items)] = {0};

    int64_t total_sum = 0;
    for (size_t i = 0; i < array_len(items); ++i) {
        handles[i] = avl_aug_insert(&t, (struct avl_aug_val) {
            .key = items[i].key,
            .weight = items[i].weight,
            .seq = (uint32_t) (i + 1),
        }, 0);
        total_sum += items[i].weight;

        uint32_t visited = 0;
        int8_t h = 0;
        int64_t sum = 0;
        uint32_t cnt = 0;
        avl_aug_verify_node(&t, t.root, 0, &visited, &h, &sum, &cnt);
        expect_eq(visited, (uint32_t) (i + 1));
        expect_eq(sum, total_sum);
        expect_eq(cnt, (uint32_t) (i + 1));
    }

    // Mutate a deep leaf's weight and propagate via update_up.
    struct avl_aug_val *leaf = avl_aug_val(&t, handles[7]); // key 60
    require_not_null(leaf);
    leaf->weight += 100;
    total_sum += 100;
    avl_aug_update_up(&t, handles[7]);

    uint32_t visited = 0;
    int8_t h = 0;
    int64_t sum = 0;
    uint32_t cnt = 0;
    avl_aug_verify_node(&t, t.root, 0, &visited, &h, &sum, &cnt);
    expect_eq(sum, total_sum);
    expect_eq(cnt, (uint32_t) array_len(items));

    // Erase root (50, handles[0]) and a 1-child/0-child node, checking aug each time.
    avl_aug_erase(&t, handles[0]);
    total_sum -= items[0].weight;
    visited = 0;
    avl_aug_verify_node(&t, t.root, 0, &visited, &h, &sum, &cnt);
    expect_eq(visited, t.len);
    expect_eq(sum, total_sum);
    expect_eq(cnt, (uint32_t) array_len(items) - 1);

    avl_aug_erase(&t, handles[5]); // 70
    total_sum -= items[5].weight;
    visited = 0;
    avl_aug_verify_node(&t, t.root, 0, &visited, &h, &sum, &cnt);
    expect_eq(visited, t.len);
    expect_eq(sum, total_sum);
    expect_eq(cnt, (uint32_t) array_len(items) - 2);

    avl_aug_free(&t);
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

constexpr size_t avl_fuzz_cap = 128;

struct avl_fuzz_entry
{
    uint32_t handle;
    int64_t key;
    int64_t weight;
    uint32_t seq;
};

struct avl_fuzz_state
{
    struct avl_aug tree;
    struct avl_fuzz_entry entries[avl_fuzz_cap];
    size_t n_live;
    uint32_t next_seq;
};

static void avl_fuzz_dfs_inorder(
        const struct avl_aug *t,
        uint32_t u,
        uint32_t *order,
        size_t *n_order)
{
    if (!u) return;
    const struct avl_aug_node *n = avl_aug_cnode(t, u);
    if (!n) return;
    avl_fuzz_dfs_inorder(t, n->left, order, n_order);
    if (*n_order < avl_fuzz_cap) order[(*n_order)++] = u;
    avl_fuzz_dfs_inorder(t, n->right, order, n_order);
}

static void avl_fuzz_check_invariants(struct test_loc loc, struct avl_fuzz_state *s)
{
    test_scope_push(loc, "len=%u live=%zu", s->tree.len, s->n_live);
    expect_eq(s->tree.len, (uint32_t) s->n_live);

    if (!s->n_live) {
        expect_eq(s->tree.root, 0u);
        expect_eq(avl_aug_first(&s->tree), 0u);
        expect_eq(avl_aug_last(&s->tree), 0u);
        test_scope_pop();
        return;
    }

    int64_t model_sum = 0;
    for (size_t i = 0; i < s->n_live; ++i) {
        const struct avl_aug_val *v = avl_aug_cval(&s->tree, s->entries[i].handle);
        require_not_null(v);
        expect_eq_f(v->key, s->entries[i].key, "handle=%u key", s->entries[i].handle);
        expect_eq_f(v->weight, s->entries[i].weight, "handle=%u weight", s->entries[i].handle);
        expect_eq_f(v->seq, s->entries[i].seq, "handle=%u seq", s->entries[i].handle);
        model_sum += s->entries[i].weight;
    }

    uint32_t visited = 0;
    int8_t h = 0;
    int64_t sum = 0;
    uint32_t cnt = 0;
    avl_aug_verify_node(&s->tree, s->tree.root, 0, &visited, &h, &sum, &cnt);
    expect_eq(visited, (uint32_t) s->n_live);
    expect_eq(sum, model_sum);
    expect_eq(cnt, (uint32_t) s->n_live);

    uint32_t dfs[avl_fuzz_cap] = {0};
    size_t n_dfs = 0;
    avl_fuzz_dfs_inorder(&s->tree, s->tree.root, dfs, &n_dfs);
    expect_eq(n_dfs, s->n_live);

    // Check next/prev cursors match DFS inorder.
    uint32_t cur = avl_aug_first(&s->tree);
    for (size_t i = 0; i < n_dfs; ++i) {
        expect_eq_f(cur, dfs[i], "fwd i=%zu", i);
        cur = avl_aug_next(&s->tree, cur);
    }
    expect_eq(cur, 0u);

    cur = avl_aug_last(&s->tree);
    for (size_t i = n_dfs; i > 0; --i) {
        expect_eq_f(cur, dfs[i - 1], "bwd i=%zu", i - 1);
        cur = avl_aug_prev(&s->tree, cur);
    }
    expect_eq(cur, 0u);

    test_scope_pop();
}

static int64_t avl_fuzz_draw_key(struct test_fuzz *fz)
{
    if (test_fuzz_chance(fz, 1, 4)) return test_fuzz_edge_i64(fz);
    if (test_fuzz_chance(fz, 1, 2)) return test_fuzz_irange(fz, -16, 16);
    return test_fuzz_irange(fz, -10000, 10000);
}

static void avl_fuzz_op_insert(struct test_fuzz *fz, struct avl_fuzz_state *s)
{
    if (s->n_live >= avl_fuzz_cap) return;

    int64_t key = avl_fuzz_draw_key(fz);
    int64_t weight = test_fuzz_irange(fz, -1000000, 1000000);
    uint32_t seq = ++s->next_seq;

    uint32_t u = avl_aug_insert(&s->tree, (struct avl_aug_val) {
        .key = key,
        .weight = weight,
        .seq = seq,
    }, 0);
    require(u != 0u);

    s->entries[s->n_live++] = (struct avl_fuzz_entry) {
        .handle = u,
        .key = key,
        .weight = weight,
        .seq = seq,
    };
}

static void avl_fuzz_op_erase(struct test_fuzz *fz, struct avl_fuzz_state *s)
{
    if (!s->n_live) {
        avl_aug_erase(&s->tree, 0);
        return;
    }

    size_t idx = test_fuzz_index(fz, s->n_live);
    uint32_t u = s->entries[idx].handle;
    avl_aug_erase(&s->tree, u);
    s->entries[idx] = s->entries[--s->n_live];
}

static void avl_fuzz_op_lower_bound(struct test_fuzz *fz, struct avl_fuzz_state *s)
{
    int64_t qkey = 0;
    if (s->n_live && test_fuzz_bool(fz)) {
        int64_t base = s->entries[test_fuzz_index(fz, s->n_live)].key;
        int64_t delta = test_fuzz_irange(fz, -1, 1);
        if (!ckd_add(&qkey, base, delta)) { /* qkey updated */ }
        else qkey = base;
    }
    else {
        qkey = avl_fuzz_draw_key(fz);
    }

    struct avl_aug_val key = { .key = qkey };
    uint32_t got = avl_aug_lower_bound(&s->tree, &key, 0);

    // Find leftmost node >= qkey via cursor scan as oracle.
    uint32_t exp = 0;
    for (uint32_t u = avl_aug_first(&s->tree); u; u = avl_aug_next(&s->tree, u)) {
        const struct avl_aug_val *v = avl_aug_cval(&s->tree, u);
        if (v && v->key >= qkey) {
            exp = u;
            break;
        }
    }
    expect_eq(got, exp);
}

static void avl_fuzz_op_update_up(struct test_fuzz *fz, struct avl_fuzz_state *s)
{
    if (!s->n_live) {
        avl_aug_update_up(&s->tree, 0);
        return;
    }

    size_t idx = test_fuzz_index(fz, s->n_live);
    int64_t nw = test_fuzz_irange(fz, -1000000, 1000000);
    s->entries[idx].weight = nw;
    struct avl_aug_val *v = avl_aug_val(&s->tree, s->entries[idx].handle);
    require_not_null(v);
    v->weight = nw;
    avl_aug_update_up(&s->tree, s->entries[idx].handle);
}

static void avl_fuzz_op_clear(struct test_fuzz *, struct avl_fuzz_state *s)
{
    avl_aug_clear(&s->tree);
    s->n_live = 0;
}

static void t_avl_fuzz(void)
{
    static const test_fuzz_op_t(struct avl_fuzz_state) ops[] = {
        { 45, "insert", avl_fuzz_op_insert },
        { 30, "erase", avl_fuzz_op_erase },
        { 12, "lower_bound", avl_fuzz_op_lower_bound },
        { 10, "update_up", avl_fuzz_op_update_up },
        { 3, "clear", avl_fuzz_op_clear },
    };

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(256);
    while (test_fuzz_next(&fz)) {
        struct avl_fuzz_state s = {0};
        test_fuzz_steps(&fz, &s, ops, 16, 192, avl_fuzz_check_invariants);
        avl_aug_free(&s.tree);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case avl_tests[] = {
    test_case(avl_empty_and_lifecycle),
    test_case(avl_rotations_and_order),
    test_case(avl_erase_root_cases),
    test_case(avl_erase_2child_handle_stability),
    test_case(avl_augmented_and_update_up),
    test_fuzz_case(avl_fuzz),
};
