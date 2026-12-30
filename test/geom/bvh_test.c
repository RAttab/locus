/* bvh_test.c
   Rémi Attab (remi.attab@gmail.com), 14 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

struct bvh_test_hit
{
    bvh_node node;
    struct bbox box;
    uint64_t val;
};

struct bvh_test_collect
{
    arr(struct bvh_test_hit) hits;
    size_t limit;
};

static bool bvh_test_collect_cb(
        bvh_node node, struct bbox box, uint64_t val, void *ctx)
{
    struct bvh_test_collect *c = ctx;
    arr_push(&c->hits, ((struct bvh_test_hit) {
        .node = node,
        .box = box,
        .val = val,
    }));
    return c->limit == 0 || c->hits.len < c->limit;
}

static int bvh_test_cmp_hit(const void *pa, const void *pb)
{
    const struct bvh_test_hit *a = pa;
    const struct bvh_test_hit *b = pb;
    if (a->node != b->node) return (a->node > b->node) - (a->node < b->node);
    return (a->val > b->val) - (a->val < b->val);
}

static void bvh_check_box_eq(
        struct test_loc loc, struct bbox got, struct bbox exp)
{
    test_scope_push(loc, "got=(%g,%g,%g,%g) exp=(%g,%g,%g,%g)",
            got.x0, got.y0, got.x1, got.y1, exp.x0, exp.y0, exp.x1, exp.y1);
    expect_near(got.x0, exp.x0, 0.0);
    expect_near(got.y0, exp.y0, 0.0);
    expect_near(got.x1, exp.x1, 0.0);
    expect_near(got.y1, exp.y1, 0.0);
    test_scope_pop();
}

static void bvh_check_hits_eq(
        struct test_loc loc,
        const struct bvh_test_hit *got, size_t got_len,
        const struct bvh_test_hit *exp, size_t exp_len)
{
    test_scope_push(loc, "got_len=%zu exp_len=%zu", got_len, exp_len);
    expect_eq(got_len, exp_len);
    size_t n = locus_min(got_len, exp_len);
    for (size_t i = 0; i < n; ++i) {
        expect_eq_f(got[i].node, exp[i].node, "ix=%zu", i);
        expect_eq_f(got[i].val, exp[i].val, "ix=%zu", i);
        bvh_check_box_eq(loc, got[i].box, exp[i].box);
    }
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// deterministic tests
// -----------------------------------------------------------------------------

static void t_bvh_empty_and_lifecycle(void)
{
    struct bvh b = {0};
    expect(bvh_empty(&b));
    expect_eq(bvh_len(&b), 0U);
    expect_eq(bvh_height(&b), -1);
    expect(!bvh_valid(&b, bvh_nil));
    expect(!bvh_valid(&b, 1));
    expect(bvh_validate(&b));
    expect(bvh_shift(&b, 10.0, -5.0));
    expect_eq(bvh_query_pt(&b, make_pt(0.0, 0.0), nullptr, nullptr), 0UL);
    expect_eq(bvh_query_bbox(&b, make_bbox(-1, -1, 1, 1), nullptr, nullptr), 0UL);
    expect_eq(bvh_query_radius(&b, make_pt(0.0, 0.0), 10.0, nullptr, nullptr), 0UL);

    struct bvh_hit out = { .node = 99, .box = make_bbox(1, 2, 3, 4), .val = 77, .dist2 = 123.0 };
    expect(!bvh_query_nearest(&b, make_pt(0, 0), INFINITY, &out));
    expect_eq(out.node, bvh_nil);
    expect(bbox_is_nil(out.box));
    expect_eq(out.val, 0ULL);
    expect_near(out.dist2, 0.0, 0.0);

    bvh_clear(&b);
    expect(bvh_validate(&b));
    bvh_free(&b);
    bvh_free(&b);
    bvh_free(nullptr);

    bvh_init(&b);
    expect_near(b.fat_pad, bvh_default_fat_pad, 0.0);
    expect(bvh_validate(&b));
    bvh_free(&b);

    bvh_init_opts(&b, (struct bvh_opts) { .fat_pad = -2.0 });
    expect_near(b.fat_pad, 0.0, 0.0);
    bvh_init_opts(&b, (struct bvh_opts) { .fat_pad = NAN });
    expect_near(b.fat_pad, 0.0, 0.0);
    bvh_init_opts(&b, (struct bvh_opts) { .fat_pad = INFINITY });
    expect_near(b.fat_pad, 0.0, 0.0);
    bvh_init_opts(&b, (struct bvh_opts) { .fat_pad = 1.5 });
    expect_near(b.fat_pad, 1.5, 0.0);
    bvh_free(&b);
}

static void t_bvh_insert_and_edges(void)
{
    locus_cleanup(bvh_free) struct bvh b = {0};
    bvh_init(&b);

    expect_eq(bvh_insert(&b, make_bbox(5, 0, 1, 1), 1), bvh_nil);
    expect_eq(bvh_insert(&b, make_bbox(0, 5, 1, 1), 2), bvh_nil);
    expect_eq(bvh_insert(&b, make_bbox(NAN, 0, 1, 1), 3), bvh_nil);
    expect_eq(bvh_insert(&b, make_bbox(0, 0, INFINITY, 1), 4), bvh_nil);
    expect(bvh_empty(&b));
    expect(bvh_validate(&b));

    // Degenerate point and zero-thickness horizontal/vertical segment boxes.
    bvh_node pt_n = bvh_insert(&b, make_bbox(3.0, 4.0, 3.0, 4.0), 10);
    bvh_node h_n = bvh_insert(&b, make_bbox(10.0, 2.0, 20.0, 2.0), 20);
    bvh_node v_n = bvh_insert(&b, make_bbox(-5.0, -3.0, -5.0, 7.0), 30);
    expect(bvh_valid(&b, pt_n));
    expect(bvh_valid(&b, h_n));
    expect(bvh_valid(&b, v_n));
    expect_eq(bvh_len(&b), 3U);
    expect_eq(bvh_val(&b, pt_n), 10ULL);
    bvh_check_box_eq(test_loc_here(), bvh_bbox(&b, h_n), make_bbox(10.0, 2.0, 20.0, 2.0));
    expect(bvh_validate(&b));

    // Stress balanced height across 256 insertions.
    for (uint64_t i = 0; i < 256; ++i) {
        double x = (double) ((i * 37) % 100);
        double y = (double) ((i * 53) % 100);
        bvh_node n = bvh_insert(&b, make_bbox(x, y, x + 2.0, y + 3.0), 100 + i);
        expect(bvh_valid(&b, n));
    }
    expect_eq(bvh_len(&b), 259U);
    expect_le(bvh_height(&b), 12);
    expect(bvh_validate(&b));
}

static void t_bvh_update_fat_and_tight(void)
{
    locus_cleanup(bvh_free) struct bvh b = {0};
    bvh_init(&b);

    struct bbox r0 = make_bbox(10.0, 10.0, 14.0, 14.0);
    bvh_node n = bvh_insert(&b, r0, 42);
    expect(bvh_valid(&b, n));

    // Micro-move inside fat_pad=0.25 margin updates in O(1) without reinsert.
    struct bbox r1 = make_bbox(10.1, 10.1, 14.1, 14.1);
    expect(!bvh_update(&b, n, r1));
    bvh_check_box_eq(test_loc_here(), bvh_bbox(&b, n), r1);
    expect(bvh_validate(&b));

    // Queries test strictly against leaf->tight (zero fat-margin false positives).
    expect_eq(bvh_query_pt(&b, make_pt(9.8, 12.0), nullptr, nullptr), 0UL);
    expect_eq(bvh_query_pt(&b, make_pt(10.05, 12.0), nullptr, nullptr), 0UL);
    expect_eq(bvh_query_pt(&b, make_pt(10.1, 12.0), nullptr, nullptr), 1UL);
    expect_eq(bvh_query_bbox(&b, make_bbox(9.8, 9.8, 10.05, 12.0), nullptr, nullptr), 0UL);
    expect_eq(bvh_query_radius(&b, make_pt(9.9, 12.0), 0.15, nullptr, nullptr), 0UL);
    expect_eq(bvh_query_radius(&b, make_pt(9.9, 12.0), 0.25, nullptr, nullptr), 1UL);
    expect(!bvh_query_nearest(&b, make_pt(9.9, 12.0), 0.0, nullptr));

    // Macro jump outside fat margin triggers reinsert + 2.0*disp velocity margin.
    struct bbox r2 = make_bbox(20.0, 10.0, 24.0, 14.0);
    expect(bvh_update(&b, n, r2));
    expect(bvh_valid(&b, n));
    bvh_check_box_eq(test_loc_here(), bvh_bbox(&b, n), r2);
    // Next move in the same direction lands inside the predicted velocity box.
    struct bbox r3 = make_bbox(28.0, 10.0, 32.0, 14.0);
    expect(!bvh_update(&b, n, r3));
    expect(bvh_validate(&b));

    // Invalid update leaves the node untouched.
    expect(!bvh_update(&b, n, make_bbox(5.0, 0.0, 1.0, 1.0)));
    expect(!bvh_update(&b, n, make_bbox(NAN, 0.0, 1.0, 1.0)));
    bvh_check_box_eq(test_loc_here(), bvh_bbox(&b, n), r3);

    // Shrink bloat triggers reinsert even when contained in fat box.
    bvh_node big = bvh_insert(&b, make_bbox(0.0, 0.0, 100.0, 100.0), 99);
    expect(bvh_update(&b, big, make_bbox(10.0, 10.0, 11.0, 11.0)));
    expect(bvh_update(&b, big, make_bbox(10.5, 10.5, 10.5, 10.5)));
    // Zero-area point fat margin (8*fat_pad) permits tiny move without bloat reinsert.
    expect(!bvh_update(&b, big, make_bbox(10.55, 10.55, 10.55, 10.55)));
    expect(bvh_validate(&b));

    // Extreme coordinate jump stays finite and valid.
    bvh_node ext = bvh_insert(&b, make_bbox(-1e308, -1e308, -1e308 + 1e300, -1e308 + 1e300), 5);
    expect(ext != bvh_nil);
    expect(bvh_update(&b, ext, make_bbox(1e308 - 1e300, 1e308 - 1e300, 1e308, 1e308)));
    expect(bvh_validate(&b));
}

static void t_bvh_shift_cases(void)
{
    locus_cleanup(bvh_free) struct bvh b = {0};
    bvh_init(&b);

    bvh_node a = bvh_insert(&b, make_bbox(0.0, 0.0, 2.0, 3.0), 1);
    bvh_node c = bvh_insert(&b, make_bbox(10.0, -5.0, 12.0, -1.0), 2);
    expect(!bvh_shift(&b, NAN, 1.0));
    expect(!bvh_shift(&b, 1.0, INFINITY));
    expect(!bvh_shift(&b, -INFINITY, 0.0));
    bvh_check_box_eq(test_loc_here(), bvh_bbox(&b, a), make_bbox(0.0, 0.0, 2.0, 3.0));

    expect(bvh_shift(&b, 5.0, -2.0));
    bvh_check_box_eq(test_loc_here(), bvh_bbox(&b, a), make_bbox(5.0, -2.0, 7.0, 1.0));
    bvh_check_box_eq(test_loc_here(), bvh_bbox(&b, c), make_bbox(15.0, -7.0, 17.0, -3.0));
    expect_eq(bvh_query_pt(&b, make_pt(6.0, -1.0), nullptr, nullptr), 1UL);
    expect(bvh_validate(&b));

    // Atomic rejection on overflow: `a` remains at shifted position even though
    // shifting `a` alone would not overflow.
    bvh_node hi = bvh_insert(&b, make_bbox(1e308, 0.0, 1e308, 1.0), 3);
    expect(hi != bvh_nil);
    expect(!bvh_shift(&b, 1e308, 0.0));
    bvh_check_box_eq(test_loc_here(), bvh_bbox(&b, a), make_bbox(5.0, -2.0, 7.0, 1.0));
    bvh_check_box_eq(test_loc_here(), bvh_bbox(&b, hi), make_bbox(1e308, 0.0, 1e308, 1.0));
    expect(bvh_validate(&b));
}

static void t_bvh_queries_and_nearest(void)
{
    locus_cleanup(bvh_free) struct bvh b = {0};
    bvh_init(&b);

    bvh_node n1 = bvh_insert(&b, make_bbox(0.0, 0.0, 4.0, 4.0), 101);
    bvh_node n2 = bvh_insert(&b, make_bbox(2.0, 2.0, 6.0, 6.0), 102);
    bvh_node n3 = bvh_insert(&b, make_bbox(10.0, 0.0, 12.0, 2.0), 103);
    bvh_node n4 = bvh_insert(&b, make_bbox(20.0, 20.0, 22.0, 22.0), 104);
    (void) n4;

    expect_eq(bvh_query_pt(&b, make_pt(NAN, 0.0), nullptr, nullptr), 0UL);
    expect_eq(bvh_query_pt(&b, make_pt(3.0, 3.0), nullptr, nullptr), 2UL);
    expect_eq(bvh_query_bbox(&b, make_bbox(5.0, 0.0, 1.0, 1.0), nullptr, nullptr), 0UL);
    expect_eq(bvh_query_bbox(&b, make_bbox(3.5, 3.5, 10.0, 3.5), nullptr, nullptr), 2UL);

    expect_eq(bvh_query_radius(&b, make_pt(3.0, 3.0), -1.0, nullptr, nullptr), 0UL);
    expect_eq(bvh_query_radius(&b, make_pt(3.0, 3.0), NAN, nullptr, nullptr), 0UL);
    expect_eq(bvh_query_radius(&b, make_pt(3.0, 3.0), 0.0, nullptr, nullptr), 2UL);
    expect_eq(bvh_query_radius(&b, make_pt(0.0, 0.0), INFINITY, nullptr, nullptr), 4UL);

    // Early-stop callback stops after visiting `limit` leaves across pt, bbox, radius.
    struct bvh_test_collect col = { .limit = 1 };
    expect_eq(bvh_query_pt(&b, make_pt(3.0, 3.0), bvh_test_collect_cb, &col), 1UL);
    expect_eq(col.hits.len, 1UL);
    arr_clear(&col.hits);
    expect_eq(bvh_query_bbox(&b, make_bbox(0.0, 0.0, 5.0, 5.0), bvh_test_collect_cb, &col), 1UL);
    expect_eq(col.hits.len, 1UL);
    arr_clear(&col.hits);
    expect_eq(bvh_query_radius(&b, make_pt(3.0, 3.0), 5.0, bvh_test_collect_cb, &col), 1UL);
    expect_eq(col.hits.len, 1UL);
    arr_free(&col.hits);

    // Nearest queries across max_dist modes and nullptr optional outs.
    struct bvh_hit out = {0};

    expect(bvh_query_nearest(&b, make_pt(3.0, 3.0), 0.0, &out));
    expect(out.node == n1 || out.node == n2);
    expect_near(out.dist2, 0.0, 0.0);

    expect(!bvh_query_nearest(&b, make_pt(8.0, 1.0), 0.0, &out));
    expect_eq(out.node, bvh_nil);
    expect_eq(out.val, 0ULL);

    expect(!bvh_query_nearest(&b, make_pt(8.0, 1.0), 1.99, nullptr));
    expect(bvh_query_nearest(&b, make_pt(8.0, 1.0), 2.0, &out));
    expect_eq(out.node, n3);
    expect_eq(out.val, 103ULL);
    expect_near(out.dist2, 4.0, 1e-12);

    expect(bvh_query_nearest(&b, make_pt(8.0, 1.0), -1.0, &out));
    expect_eq(out.node, n3);
    expect_near(out.dist2, 4.0, 1e-12);

    expect(!bvh_query_nearest(&b, make_pt(8.0, 1.0), NAN, &out));
    expect_eq(out.node, bvh_nil);
}

static void t_bvh_extreme_radius_and_nearest(void)
{
    // Subnormal r^2 underflow (r = 1e-200) and overflow (r = 1e200) in radius queries.
    {
        locus_cleanup(bvh_free) struct bvh b = {0};
        bvh_init_opts(&b, (struct bvh_opts) { .fat_pad = 0.0 });
        bvh_node origin = bvh_insert(&b, make_bbox(0.0, 0.0, 0.0, 0.0), 1);
        require(origin != bvh_nil);

        expect_eq(bvh_query_radius(&b, make_pt(0.8e-200, 0.8e-200), 1e-200, nullptr, nullptr), 0UL);
        expect_eq(bvh_query_radius(&b, make_pt(0.6e-200, 0.6e-200), 1e-200, nullptr, nullptr), 1UL);
        expect_eq(bvh_query_radius(&b, make_pt(0.8e200, 0.8e200), 1e200, nullptr, nullptr), 0UL);
        expect_eq(bvh_query_radius(&b, make_pt(0.6e200, 0.6e200), 1e200, nullptr, nullptr), 1UL);
    }

    // Distance^2 overflow (> sqrt(DBL_MAX)): 1e160 must beat 1e200 regardless of tree order.
    for (int order = 0; order < 2; ++order) {
        locus_cleanup(bvh_free) struct bvh b = {0};
        bvh_init_opts(&b, (struct bvh_opts) { .fat_pad = 0.0 });
        bvh_node n160 = bvh_nil, n200 = bvh_nil;
        if (order == 0) {
            n200 = bvh_insert(&b, make_bbox(1e200, 0.0, 1e200, 0.0), 200);
            n160 = bvh_insert(&b, make_bbox(1e160, 0.0, 1e160, 0.0), 160);
        }
        else {
            n160 = bvh_insert(&b, make_bbox(1e160, 0.0, 1e160, 0.0), 160);
            n200 = bvh_insert(&b, make_bbox(1e200, 0.0, 1e200, 0.0), 200);
        }
        (void) n200;

        struct bvh_hit got = {0};
        expect(bvh_query_nearest(&b, make_pt(0.0, 0.0), INFINITY, &got));
        expect_eq(got.node, n160);
        expect_eq(got.val, 160ULL);
        expect(isinf(got.dist2) && got.dist2 > 0.0);

        expect(bvh_query_nearest(&b, make_pt(0.0, 0.0), 1e180, &got));
        expect_eq(got.node, n160);
        expect(!bvh_query_nearest(&b, make_pt(0.0, 0.0), 1e150, &got));

        // Finite distance leaf always beats overflowed +INFINITY leaves.
        bvh_node nfin = bvh_insert(&b, make_bbox(10.0, 0.0, 10.0, 0.0), 10);
        expect(bvh_query_nearest(&b, make_pt(0.0, 0.0), INFINITY, &got));
        expect_eq(got.node, nfin);
        expect_near(got.dist2, 100.0, 1e-12);
    }

    // Subnormal r^2 boundary in bvh_query_radius (r = 2.7e-162 -> r^2 < DBL_MIN).
    {
        locus_cleanup(bvh_free) struct bvh b = {0};
        bvh_init_opts(&b, (struct bvh_opts) { .fat_pad = 0.0 });
        bvh_node origin = bvh_insert(&b, make_bbox(0.0, 0.0, 0.0, 0.0), 1);
        require(origin != bvh_nil);

        expect_eq(bvh_query_radius(&b, make_pt(1.9e-162, 1.9e-162), 2.7e-162, nullptr, nullptr), 1UL);
        expect_eq(bvh_query_radius(&b, make_pt(2.0e-162, 2.0e-162), 2.7e-162, nullptr, nullptr), 0UL);
    }

    // Subnormal d^2 == 0.0 underflow in bvh_query_nearest: 0.2e-200 beats 0.8e-200,
    // and exact containment (0.0) beats both without early-breaking on 0.8e-200.
    for (int order = 0; order < 2; ++order) {
        locus_cleanup(bvh_free) struct bvh b = {0};
        bvh_init_opts(&b, (struct bvh_opts) { .fat_pad = 0.0 });
        bvh_node n_far = bvh_nil, n_near = bvh_nil;
        if (order == 0) {
            n_far = bvh_insert(&b, make_bbox(0.8e-200, 0.0, 0.8e-200, 0.0), 8);
            n_near = bvh_insert(&b, make_bbox(0.2e-200, 0.0, 0.2e-200, 0.0), 2);
        }
        else {
            n_near = bvh_insert(&b, make_bbox(0.2e-200, 0.0, 0.2e-200, 0.0), 2);
            n_far = bvh_insert(&b, make_bbox(0.8e-200, 0.0, 0.8e-200, 0.0), 8);
        }
        (void) n_far;

        struct bvh_hit got = { .dist2 = 1.0 };
        expect(bvh_query_nearest(&b, make_pt(0.0, 0.0), INFINITY, &got));
        expect_eq(got.node, n_near);
        expect_eq(got.val, 2ULL);
        expect_near(got.dist2, 0.0, 0.0);

        bvh_node n_zero = bvh_insert(&b, make_bbox(0.0, 0.0, 0.0, 0.0), 99);
        expect(bvh_query_nearest(&b, make_pt(0.0, 0.0), INFINITY, &got));
        expect_eq(got.node, n_zero);
        expect_eq(got.val, 99ULL);
        expect_near(got.dist2, 0.0, 0.0);
    }

    // Huge opposite-sign dx overflow: p=(-1e308, 0) with leaves at +1e308 vs +1.5e308.
    for (int order = 0; order < 2; ++order) {
        locus_cleanup(bvh_free) struct bvh b = {0};
        bvh_init_opts(&b, (struct bvh_opts) { .fat_pad = 0.0 });
        bvh_node n1 = bvh_nil, n15 = bvh_nil;
        if (order == 0) {
            n15 = bvh_insert(&b, make_bbox(1.5e308, 0.0, 1.5e308, 0.0), 15);
            n1 = bvh_insert(&b, make_bbox(1.0e308, 0.0, 1.0e308, 0.0), 10);
        }
        else {
            n1 = bvh_insert(&b, make_bbox(1.0e308, 0.0, 1.0e308, 0.0), 10);
            n15 = bvh_insert(&b, make_bbox(1.5e308, 0.0, 1.5e308, 0.0), 15);
        }
        (void) n15;

        struct bvh_hit got = {0};
        expect(bvh_query_nearest(&b, make_pt(-1.0e308, 0.0), INFINITY, &got));
        expect_eq(got.node, n1);
        expect_eq(got.val, 10ULL);
        expect(isinf(got.dist2) && got.dist2 > 0.0);
        expect(!bvh_query_nearest(&b, make_pt(-1.0e308, 0.0), DBL_MAX, &got));
    }
}

static void t_bvh_clear_and_freelist(void)
{
    locus_cleanup(bvh_free) struct bvh b = {0};
    bvh_init(&b);

    bvh_node nodes[32] = {0};
    for (size_t i = 0; i < array_len(nodes); ++i)
        nodes[i] = bvh_insert(&b, make_bbox((double) i, 0.0, (double) i + 1.0, 1.0), i + 1);
    size_t pool_len_full = b.pool.len;

    for (size_t i = 0; i < array_len(nodes); i += 2) {
        bvh_remove(&b, nodes[i]);
        expect(!bvh_valid(&b, nodes[i]));
    }
    expect_eq(bvh_len(&b), 16U);
    expect(bvh_validate(&b));

    // Re-inserting 16 leaves reuses the freed leaf + internal pool slots.
    for (size_t i = 0; i < array_len(nodes); i += 2)
        nodes[i] = bvh_insert(&b, make_bbox((double) i, 2.0, (double) i + 1.0, 3.0), 100 + i);
    expect_eq(bvh_len(&b), 32U);
    expect_eq(b.pool.len, pool_len_full);
    expect(bvh_validate(&b));

    size_t cap_before = b.pool.cap;
    bvh_clear(&b);
    expect(bvh_empty(&b));
    expect_eq(b.root, bvh_nil);
    expect_eq(b.free_head, bvh_nil);
    expect_eq(b.pool.cap, cap_before);
    expect(bvh_validate(&b));

    // Re-inserting up to the prior count requires zero pool reallocations.
    for (size_t i = 0; i < array_len(nodes); ++i)
        nodes[i] = bvh_insert(&b, make_bbox(0.0, (double) i, 1.0, (double) i + 1.0), i + 1);
    expect_eq(b.pool.cap, cap_before);
    expect(bvh_validate(&b));

    // bvh_validate() rejects duplicate children (left == right) on an internal node.
    locus_cleanup(bvh_free) struct bvh dup = {0};
    bvh_init(&dup);
    bvh_node l = bvh_insert(&dup, make_bbox(0.0, 0.0, 1.0, 1.0), 1);
    bvh_node r = bvh_insert(&dup, make_bbox(4.0, 0.0, 5.0, 1.0), 2);
    require(l != bvh_nil && r != bvh_nil);
    expect(bvh_validate(&dup));

    bvh_node orig_right = dup.pool.v[dup.root].right;
    struct bbox orig_box = dup.pool.v[dup.root].box;
    dup.pool.v[dup.root].right = dup.pool.v[dup.root].left;
    dup.pool.v[dup.root].box = dup.pool.v[dup.pool.v[dup.root].left].box;
    expect(!bvh_validate(&dup));
    dup.pool.v[dup.root].right = orig_right;
    dup.pool.v[dup.root].box = orig_box;
    expect(bvh_validate(&dup));
}

static void t_bvh_bulk_and_reserve(void)
{
    // bvh_reserve pre-sizes pool without allocating pool[0] prematurely.
    locus_cleanup(bvh_free) struct bvh res = {0};
    bvh_init(&res);
    bvh_reserve(&res, 0);
    expect_eq(res.pool.cap, 0UL);
    bvh_reserve(&res, 64);
    expect_ge(res.pool.cap, 129UL);
    expect_eq(res.pool.len, 0UL);
    expect(bvh_validate(&res));

    size_t cap_reserved = res.pool.cap;
    for (uint64_t i = 0; i < 64; ++i) {
        double x = (double) i * 2.0;
        expect_ne(bvh_insert(&res, make_bbox(x, 0.0, x + 1.0, 1.0), i + 1U), bvh_nil);
    }
    expect_eq(res.pool.cap, cap_reserved);
    expect(bvh_validate(&res));

    // Empty and 1-item bulk builds.
    locus_cleanup(bvh_free) struct bvh bulk = {0};
    bvh_init(&bulk);
    bvh_build_bulk(&bulk, nullptr, 0, nullptr);
    expect(bvh_empty(&bulk));
    expect(bvh_validate(&bulk));

    struct bvh_bulk_item one = { .box = make_bbox(1.0, 2.0, 3.0, 4.0), .val = 77U };
    bvh_node one_node = bvh_nil;
    bvh_build_bulk(&bulk, &one, 1, &one_node);
    expect_eq(bvh_len(&bulk), 1U);
    expect_eq(bvh_height(&bulk), 0);
    expect(bvh_valid(&bulk, one_node));
    expect_eq(bvh_val(&bulk, one_node), 77U);
    expect(bvh_validate(&bulk));

    // Identical-centroid stress (200 boxes) + invalid boxes skipped cleanly.
    struct bvh_bulk_item same[202] = {0};
    bvh_node same_nodes[202] = {0};
    same[0] = (struct bvh_bulk_item) { .box = make_bbox(5.0, 0.0, 1.0, 1.0), .val = 999U };
    for (size_t i = 1; i <= 200; ++i)
        same[i] = (struct bvh_bulk_item) { .box = make_bbox(10.0, 10.0, 12.0, 12.0), .val = i };
    same[201] = (struct bvh_bulk_item) { .box = make_bbox(NAN, 0.0, 1.0, 1.0), .val = 1000U };
    bvh_build_bulk(&bulk, same, array_len(same), same_nodes);
    expect_eq(same_nodes[0], bvh_nil);
    expect_eq(same_nodes[201], bvh_nil);
    expect_eq(bvh_len(&bulk), 200U);
    expect_le(bvh_height(&bulk), 8);
    expect(bvh_validate(&bulk));
    for (size_t i = 1; i <= 200; ++i) {
        expect(bvh_valid(&bulk, same_nodes[i]));
        expect_eq(bvh_val(&bulk, same_nodes[i]), i);
    }

    // Query parity vs incremental bvh_insert across 300 mixed boxes.
    constexpr size_t n = 300;
    struct bvh_bulk_item items[n] = {0};
    bvh_node nodes[n] = {0};
    locus_cleanup(bvh_free) struct bvh inc = {0};
    bvh_init(&inc);
    struct rng rng = make_rng(0xBADC0FFEULL);
    for (size_t i = 0; i < n; ++i) {
        double x = rng_f64(&rng) * 100.0 - 50.0;
        double y = rng_f64(&rng) * 100.0 - 50.0;
        double w = rng_f64(&rng) * 8.0;
        double h = rng_f64(&rng) * 8.0;
        items[i] = (struct bvh_bulk_item) {
            .box = make_bbox(x, y, x + w, y + h),
            .val = (uint64_t) (i + 1U),
        };
        expect_ne(bvh_insert(&inc, items[i].box, items[i].val), bvh_nil);
    }

    bvh_build_bulk(&bulk, items, n, nodes);
    expect_eq(bvh_len(&bulk), (uint32_t) n);
    expect(bvh_validate(&bulk));
    for (size_t i = 0; i < n; ++i) {
        expect(bvh_valid(&bulk, nodes[i]));
        expect_eq(bvh_val(&bulk, nodes[i]), items[i].val);
        bvh_check_box_eq(test_loc_here(), bvh_bbox(&bulk, nodes[i]), items[i].box);
    }

    for (int q = 0; q < 20; ++q) {
        struct pt qp = make_pt(rng_f64(&rng) * 110.0 - 55.0, rng_f64(&rng) * 110.0 - 55.0);
        struct bbox qb = make_bbox(qp.x, qp.y, qp.x + 15.0, qp.y + 12.0);
        expect_eq(bvh_query_pt(&bulk, qp, nullptr, nullptr),
                  bvh_query_pt(&inc, qp, nullptr, nullptr));
        expect_eq(bvh_query_bbox(&bulk, qb, nullptr, nullptr),
                  bvh_query_bbox(&inc, qb, nullptr, nullptr));
        expect_eq(bvh_query_radius(&bulk, qp, 12.5, nullptr, nullptr),
                  bvh_query_radius(&inc, qp, 12.5, nullptr, nullptr));

        struct bvh_hit hb = {0}, hi = {0};
        expect_eq(bvh_query_nearest(&bulk, qp, 30.0, &hb),
                  bvh_query_nearest(&inc, qp, 30.0, &hi));
        if (hb.node != bvh_nil) expect_near(hb.dist2, hi.dist2, 0.0);
    }

    // Post-bulk dynamic update, remove, and insert keep tree valid and queryable.
    struct bbox moved_micro = bbox_shift(items[0].box, 0.05, 0.05);
    expect(!bvh_update(&bulk, nodes[0], moved_micro));
    bvh_check_box_eq(test_loc_here(), bvh_bbox(&bulk, nodes[0]), moved_micro);

    struct bbox moved_macro = make_bbox(500.0, 500.0, 502.0, 502.0);
    expect(bvh_update(&bulk, nodes[1], moved_macro));
    bvh_check_box_eq(test_loc_here(), bvh_bbox(&bulk, nodes[1]), moved_macro);
    expect_eq(bvh_query_pt(&bulk, make_pt(501.0, 501.0), nullptr, nullptr), 1UL);

    bvh_remove(&bulk, nodes[2]);
    expect(!bvh_valid(&bulk, nodes[2]));
    expect_eq(bvh_len(&bulk), (uint32_t) (n - 1U));
    expect(bvh_validate(&bulk));

    bvh_node added = bvh_insert(&bulk, make_bbox(-500.0, -500.0, -498.0, -498.0), 9999U);
    expect(bvh_valid(&bulk, added));
    expect_eq(bvh_len(&bulk), (uint32_t) n);
    expect_eq(bvh_query_pt(&bulk, make_pt(-499.0, -499.0), nullptr, nullptr), 1UL);
    expect(bvh_validate(&bulk));
}


// -----------------------------------------------------------------------------
// fuzz oracle
// -----------------------------------------------------------------------------

struct bvh_fuzz_entry
{
    bvh_node node;
    struct bbox box;
    uint64_t val;
};

struct bvh_fuzz_state
{
    struct bvh bvh;
    arr(struct bvh_fuzz_entry) oracle;
    uint64_t next_val;
};

static struct bbox bvh_fuzz_rand_box(struct test_fuzz *fz)
{
    double x = test_fuzz_f64(fz, -200.0, 200.0);
    double y = test_fuzz_f64(fz, -200.0, 200.0);
    double w = test_fuzz_chance(fz, 1, 8) ? 0.0 : test_fuzz_f64(fz, 0.01, 25.0);
    double h = test_fuzz_chance(fz, 1, 8) ? 0.0 : test_fuzz_f64(fz, 0.01, 25.0);
    return make_bbox(x, y, x + w, y + h);
}

static void bvh_fuzz_check_invariants(
        struct test_loc loc, struct bvh_fuzz_state *s)
{
    test_scope_push(loc, "len=%u oracle=%zu", bvh_len(&s->bvh), s->oracle.len);
    expect(bvh_validate(&s->bvh));
    expect_eq(bvh_len(&s->bvh), (uint32_t) s->oracle.len);
    for (size_t i = 0; i < s->oracle.len; ++i) {
        struct bvh_fuzz_entry e = s->oracle.v[i];
        expect(bvh_valid(&s->bvh, e.node));
        expect_eq(bvh_val(&s->bvh, e.node), e.val);
        bvh_check_box_eq(loc, bvh_bbox(&s->bvh, e.node), e.box);
    }
    test_scope_pop();
}

static void bvh_fuzz_op_insert(struct test_fuzz *fz, struct bvh_fuzz_state *s)
{
    if (s->oracle.len >= 192) return;
    struct bbox box = bvh_fuzz_rand_box(fz);
    uint64_t val = ++s->next_val;
    bvh_node n = bvh_insert(&s->bvh, box, val);
    require(n != bvh_nil);
    arr_push(&s->oracle, ((struct bvh_fuzz_entry) { n, box, val }));
}

static void bvh_fuzz_op_update_micro(struct test_fuzz *fz, struct bvh_fuzz_state *s)
{
    if (!s->oracle.len) return;
    size_t ix = test_fuzz_index(fz, s->oracle.len);
    struct bvh_fuzz_entry *e = &s->oracle.v[ix];
    double dx = test_fuzz_f64(fz, -0.15, 0.15);
    double dy = test_fuzz_f64(fz, -0.15, 0.15);
    struct bbox nb = bbox_shift(e->box, dx, dy);
    (void) bvh_update(&s->bvh, e->node, nb);
    e->box = nb;
}

static void bvh_fuzz_op_update_macro(struct test_fuzz *fz, struct bvh_fuzz_state *s)
{
    if (!s->oracle.len) return;
    size_t ix = test_fuzz_index(fz, s->oracle.len);
    struct bvh_fuzz_entry *e = &s->oracle.v[ix];
    struct bbox nb = bvh_fuzz_rand_box(fz);
    (void) bvh_update(&s->bvh, e->node, nb);
    e->box = nb;
}

static void bvh_fuzz_op_remove(struct test_fuzz *fz, struct bvh_fuzz_state *s)
{
    if (!s->oracle.len) return;
    size_t ix = test_fuzz_index(fz, s->oracle.len);
    bvh_node removed = s->oracle.v[ix].node;
    bvh_remove(&s->bvh, removed);
    arr_erase(&s->oracle, ix);
    expect(!bvh_valid(&s->bvh, removed));
}

static void bvh_fuzz_op_shift(struct test_fuzz *fz, struct bvh_fuzz_state *s)
{
    double dx = test_fuzz_f64(fz, -50.0, 50.0);
    double dy = test_fuzz_f64(fz, -50.0, 50.0);
    expect(bvh_shift(&s->bvh, dx, dy));
    for (size_t i = 0; i < s->oracle.len; ++i)
        s->oracle.v[i].box = bbox_shift(s->oracle.v[i].box, dx, dy);
}

static void bvh_fuzz_op_query_pt(struct test_fuzz *fz, struct bvh_fuzz_state *s)
{
    struct pt p = make_pt(test_fuzz_f64(fz, -220.0, 220.0), test_fuzz_f64(fz, -220.0, 220.0));
    if (s->oracle.len > 0 && test_fuzz_chance(fz, 1, 2)) {
        struct bbox r = s->oracle.v[test_fuzz_index(fz, s->oracle.len)].box;
        p = bbox_center(r);
    }

    struct bvh_test_collect got = {0};
    locus_cleanup(arr_cleanup) arr(struct bvh_test_hit) exp = {0};
    size_t count = bvh_query_pt(&s->bvh, p, bvh_test_collect_cb, &got);
    expect_eq(count, got.hits.len);

    for (size_t i = 0; i < s->oracle.len; ++i) {
        struct bvh_fuzz_entry e = s->oracle.v[i];
        if (bbox_contains(e.box, p))
            arr_push(&exp, ((struct bvh_test_hit) { e.node, e.box, e.val }));
    }

    arr_sort(&got.hits, bvh_test_cmp_hit);
    arr_sort(&exp, bvh_test_cmp_hit);
    bvh_check_hits_eq(test_loc_here(), got.hits.v, got.hits.len, exp.v, exp.len);
    arr_free(&got.hits);

    if (exp.len >= 2) {
        struct bvh_test_collect stop = { .limit = 1 };
        expect_eq(bvh_query_pt(&s->bvh, p, bvh_test_collect_cb, &stop), 1UL);
        arr_free(&stop.hits);
    }
}

static void bvh_fuzz_op_query_bbox(struct test_fuzz *fz, struct bvh_fuzz_state *s)
{
    struct bbox area = bvh_fuzz_rand_box(fz);
    struct bvh_test_collect got = {0};
    locus_cleanup(arr_cleanup) arr(struct bvh_test_hit) exp = {0};
    size_t count = bvh_query_bbox(&s->bvh, area, bvh_test_collect_cb, &got);
    expect_eq(count, got.hits.len);

    for (size_t i = 0; i < s->oracle.len; ++i) {
        struct bvh_fuzz_entry e = s->oracle.v[i];
        if (bbox_intersects(e.box, area))
            arr_push(&exp, ((struct bvh_test_hit) { e.node, e.box, e.val }));
    }

    arr_sort(&got.hits, bvh_test_cmp_hit);
    arr_sort(&exp, bvh_test_cmp_hit);
    bvh_check_hits_eq(test_loc_here(), got.hits.v, got.hits.len, exp.v, exp.len);
    arr_free(&got.hits);

    if (exp.len >= 2) {
        struct bvh_test_collect stop = { .limit = 1 };
        expect_eq(bvh_query_bbox(&s->bvh, area, bvh_test_collect_cb, &stop), 1UL);
        arr_free(&stop.hits);
    }
}

static void bvh_fuzz_op_query_radius(struct test_fuzz *fz, struct bvh_fuzz_state *s)
{
    struct pt c = make_pt(test_fuzz_f64(fz, -220.0, 220.0), test_fuzz_f64(fz, -220.0, 220.0));
    double r = test_fuzz_chance(fz, 1, 6) ? 0.0 : test_fuzz_f64(fz, 0.1, 60.0);
    double r2 = r * r;

    struct bvh_test_collect got = {0};
    locus_cleanup(arr_cleanup) arr(struct bvh_test_hit) exp = {0};
    size_t count = bvh_query_radius(&s->bvh, c, r, bvh_test_collect_cb, &got);
    expect_eq(count, got.hits.len);

    for (size_t i = 0; i < s->oracle.len; ++i) {
        struct bvh_fuzz_entry e = s->oracle.v[i];
        if (bbox_dist2(e.box, c) <= r2)
            arr_push(&exp, ((struct bvh_test_hit) { e.node, e.box, e.val }));
    }

    arr_sort(&got.hits, bvh_test_cmp_hit);
    arr_sort(&exp, bvh_test_cmp_hit);
    bvh_check_hits_eq(test_loc_here(), got.hits.v, got.hits.len, exp.v, exp.len);
    arr_free(&got.hits);

    if (exp.len >= 2) {
        struct bvh_test_collect stop = { .limit = 1 };
        expect_eq(bvh_query_radius(&s->bvh, c, r, bvh_test_collect_cb, &stop), 1UL);
        arr_free(&stop.hits);
    }
}

static void bvh_fuzz_op_query_nearest(struct test_fuzz *fz, struct bvh_fuzz_state *s)
{
    struct pt p = make_pt(test_fuzz_f64(fz, -220.0, 220.0), test_fuzz_f64(fz, -220.0, 220.0));
    double max_d = test_fuzz_chance(fz, 1, 5) ? INFINITY :
                   (test_fuzz_chance(fz, 1, 5) ? -1.0 :
                   (test_fuzz_chance(fz, 1, 3) ? 0.0 : test_fuzz_f64(fz, 0.1, 80.0)));
    double limit2 = (max_d < 0.0 || isinf(max_d)) ? INFINITY : (max_d * max_d);

    bool exp_found = false;
    double exp_d2 = limit2;
    for (size_t i = 0; i < s->oracle.len; ++i) {
        double d2 = bbox_dist2(s->oracle.v[i].box, p);
        if (d2 <= limit2 && (!exp_found || d2 < exp_d2)) {
            exp_found = true;
            exp_d2 = d2;
        }
    }

    struct bvh_hit got = {0};
    bool got_found = bvh_query_nearest(&s->bvh, p, max_d, &got);
    expect_eq(got_found, exp_found);
    if (exp_found && got_found) {
        expect_near(got.dist2, exp_d2, 1e-12 * locus_max(1.0, exp_d2));
        expect(bvh_valid(&s->bvh, got.node));
        expect_eq(bvh_val(&s->bvh, got.node), got.val);
        bvh_check_box_eq(test_loc_here(), got.box, bvh_bbox(&s->bvh, got.node));
    }
}

static void bvh_fuzz_op_clear(struct test_fuzz *, struct bvh_fuzz_state *s)
{
    bvh_clear(&s->bvh);
    arr_clear(&s->oracle);
    expect(bvh_empty(&s->bvh));
    expect_eq(bvh_height(&s->bvh), -1);
}

static void bvh_fuzz_op_extreme(struct test_fuzz *fz, struct bvh_fuzz_state *)
{
    locus_cleanup(bvh_free) struct bvh b = {0};
    bvh_init_opts(&b, (struct bvh_opts) { .fat_pad = 0.0 });

    bool subnormal = test_fuzz_bool(fz);
    double scale = subnormal ? 1e-200 : pow(10.0, (double) test_fuzz_range(fz, 160, 300));
    struct pt q = make_pt(
            test_fuzz_f64(fz, -1.0, 1.0) * scale,
            test_fuzz_f64(fz, -1.0, 1.0) * scale);

    struct bbox boxes[8] = {0};
    double best_d = INFINITY;
    size_t count = (size_t) test_fuzz_range(fz, 2, 8);
    for (size_t i = 0; i < count; ++i) {
        double x = test_fuzz_f64(fz, -2.0, 2.0) * scale;
        double y = test_fuzz_f64(fz, -2.0, 2.0) * scale;
        boxes[i] = make_bbox(x, y, x, y);
        bvh_node n = bvh_insert(&b, boxes[i], i + 1);
        require(n != bvh_nil);

        double d = bbox_dist(boxes[i], q);
        if (d < best_d) best_d = d;
    }

    struct bvh_hit hit = {0};
    expect(bvh_query_nearest(&b, q, -1.0, &hit));
    expect(bvh_valid(&b, hit.node));
    expect_eq(bbox_dist(hit.box, q), best_d);

    double rad = test_fuzz_f64(fz, 0.1, 2.5) * scale;
    struct bvh_test_collect got = {0};
    size_t hits = bvh_query_radius(&b, q, rad, bvh_test_collect_cb, &got);
    expect_eq(hits, got.hits.len);
    // Allow 1-ULP boundary tolerance on huge/subnormal scaled radius comparisons.
    size_t exp_lo = 0, exp_hi = 0;
    for (size_t i = 0; i < count; ++i) {
        double d = bbox_dist(boxes[i], q);
        if (d < rad * (1.0 - 1e-12)) exp_lo++;
        if (d <= rad * (1.0 + 1e-12)) exp_hi++;
    }
    expect(hits >= exp_lo && hits <= exp_hi);
    arr_free(&got.hits);
}

static void t_bvh_fuzz(void)
{
    static const test_fuzz_op_t(struct bvh_fuzz_state) ops[] = {
        { 4, "insert",        bvh_fuzz_op_insert },
        { 3, "update_micro",  bvh_fuzz_op_update_micro },
        { 3, "update_macro",  bvh_fuzz_op_update_macro },
        { 2, "remove",        bvh_fuzz_op_remove },
        { 1, "shift",         bvh_fuzz_op_shift },
        { 1, "clear",         bvh_fuzz_op_clear },
        { 2, "query_pt",      bvh_fuzz_op_query_pt },
        { 2, "query_bbox",    bvh_fuzz_op_query_bbox },
        { 2, "query_radius",  bvh_fuzz_op_query_radius },
        { 2, "query_nearest", bvh_fuzz_op_query_nearest },
        { 1, "extreme",       bvh_fuzz_op_extreme },
    };

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(64);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        struct bvh_fuzz_state s = {0};
        uint64_t mode = test_fuzz_range(&fz, 0, 2);
        if (mode == 1) bvh_init(&s.bvh);
        else if (mode == 2) bvh_init_opts(&s.bvh, (struct bvh_opts) { .fat_pad = 1.5 });

        test_fuzz_steps(&fz, &s, ops, 24, 96, bvh_fuzz_check_invariants);
        bvh_free(&s.bvh);
        arr_free(&s.oracle);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case bvh_tests[] = {
    test_case(bvh_empty_and_lifecycle),
    test_case(bvh_insert_and_edges),
    test_case(bvh_update_fat_and_tight),
    test_case(bvh_shift_cases),
    test_case(bvh_queries_and_nearest),
    test_case(bvh_extreme_radius_and_nearest),
    test_case(bvh_clear_and_freelist),
    test_case(bvh_bulk_and_reserve),
    test_fuzz_case(bvh_fuzz),
};
