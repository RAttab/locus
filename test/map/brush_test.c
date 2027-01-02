/* brush_test.c
   Rémi Attab (remi.attab@gmail.com), 28 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void brush_test_cleanup_map(struct map **m)
{
    map_free(*m);
}

static void brush_test_cleanup_hist(struct hist_tree **h)
{
    hist_free(*h);
}

static struct map_brush_dab brush_test_make_dab(
        enum map_brush_mode mode, double radius, double softness,
        double strength, double noise)
{
    return (struct map_brush_dab) {
        .mode = mode,
        .radius = radius,
        .softness = softness,
        .strength = strength,
        .noise = noise,
    };
}

static void brush_test_fill_chunk(struct map_brush_chunk *c, uint8_t base)
{
    for (size_t i = 0; i < map_brush_chunk_bytes; ++i)
        c->px[i] = (uint8_t) ((base + (i * 17U)) % 251U + 1U);
    (void) map_brush_chunk_recount(c);
}

static void brush_test_check_delta_roundtrip(
        struct test_loc loc, const struct map_brush *before,
        const struct map_brush *after, const struct map_brush_delta *delta)
{
    test_scope_push(loc, "delta_chunks=%zu", delta->chunks.len);
    locus_cleanup(map_brush_free) struct map_brush work = map_brush_clone(after);
    expect(map_brush_delta_apply(&work, delta));
    expect(map_brush_valid(&work));
    expect(map_brush_eq(&work, before));

    expect(map_brush_delta_apply(&work, delta));
    expect(map_brush_valid(&work));
    expect(map_brush_eq(&work, after));
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// unit tests: lifecycle, chunks, & border sampling
// -----------------------------------------------------------------------------

static void t_brush_lifecycle_and_eq(void)
{
    locus_cleanup(map_brush_free) struct map_brush def = map_brush_default();
    expect_near(def.scale, 1.0, 0.0);
    expect_near(def.angle, 0.0, 0.0);
    expect(rgba_eq(def.tint, rgba_white()));
    expect_eq(def.origin.x, 0);
    expect_eq(def.origin.y, 0);
    expect_eq(def.chunks.len, 0UL);
    expect(map_brush_valid(&def));
    expect(!bbox_valid(map_brush_bounds(&def)));

    // Free is null- and zero-safe.
    map_brush_free(nullptr);
    map_brush_free(&def);
    map_brush_free(&def);

    // Order-independent equality & ignore id/layer_id/gen.
    locus_cleanup(map_brush_free) struct map_brush a = map_brush_default();
    locus_cleanup(map_brush_free) struct map_brush b = map_brush_default();
    strbuf_set(&a.name, str_lit("Moss"));
    strbuf_set(&b.name, str_lit("Moss"));
    map_asset_ref_set(&a.asset, str_lit("pack://terrain/moss.png"), 512, 512);
    map_asset_ref_set(&b.asset, str_lit("pack://terrain/moss.png"), 512, 512);
    a.origin = (typeof(a.origin)) { 4, -7 };
    b.origin = (typeof(b.origin)) { 4, -7 };
    a.scale = 1.5;
    b.scale = 1.5;
    a.angle = 0.75;
    b.angle = 0.75;
    a.tint = make_rgba(0xAA, 0xBB, 0xCC, 0xDD);
    b.tint = make_rgba(0xAA, 0xBB, 0xCC, 0xDD);

    a.id = make_map_id(map_kind_brush, 1);
    b.id = make_map_id(map_kind_brush, 99);
    a.layer_id = make_map_id(map_kind_layer, 2);
    b.layer_id = make_map_id(map_kind_layer, 88);
    a.gen = 12;
    b.gen = 77;

    struct map_brush_chunk *ac0 = map_brush_chunk_ensure(&a, -2, 3);
    struct map_brush_chunk *ac1 = map_brush_chunk_ensure(&a, 5, -1);
    struct map_brush_chunk *bc1 = map_brush_chunk_ensure(&b, 5, -1);
    struct map_brush_chunk *bc0 = map_brush_chunk_ensure(&b, -2, 3);
    require(ac0 && ac1 && bc0 && bc1);
    brush_test_fill_chunk(ac0, 11);
    brush_test_fill_chunk(ac1, 73);
    brush_test_fill_chunk(bc0, 11);
    brush_test_fill_chunk(bc1, 73);
    ac0->gen = 5;
    bc0->gen = 999;

    expect(map_brush_valid(&a));
    expect(map_brush_valid(&b));
    expect(map_brush_eq(&a, &b));

    locus_cleanup(map_brush_free) struct map_brush c = map_brush_clone(&a);
    expect(map_brush_valid(&c));
    expect(map_brush_eq(&a, &c));
    expect_eq(c.id, a.id);
    expect_eq(c.layer_id, a.layer_id);
    expect_eq(c.gen, a.gen);

    // Mutations break equality.
    c.chunks.v[0]->px[100] ^= 1;
    (void) map_brush_chunk_recount(c.chunks.v[0]);
    expect(!map_brush_eq(&a, &c));
    c.chunks.v[0]->px[100] ^= 1;
    (void) map_brush_chunk_recount(c.chunks.v[0]);
    expect(map_brush_eq(&a, &c));

    c.origin.x += 1;
    expect(!map_brush_eq(&a, &c));
    c.origin.x -= 1;
    c.scale = 2.0;
    expect(!map_brush_eq(&a, &c));
    c.scale = 1.5;
    strbuf_set(&c.name, str_lit("Sand"));
    expect(!map_brush_eq(&a, &c));

    // Invalid field checks.
    expect(!map_brush_valid(nullptr));
    c.scale = 0.0;
    expect(!map_brush_valid(&c));
    c.scale = -1.0;
    expect(!map_brush_valid(&c));
    c.scale = NAN;
    expect(!map_brush_valid(&c));
    c.scale = 1.5;
    c.angle = NAN;
    expect(!map_brush_valid(&c));
    c.angle = 0.75;
    c.asset.asset_id ^= 1;
    expect(!map_brush_valid(&c));
}

static void t_brush_chunks_and_border_sample(void)
{
    // Chunk key non-zero at extreme bounds and distinct across quadrants.
    uint64_t k_min = map_brush_chunk_key(-map_brush_chunk_limit, -map_brush_chunk_limit);
    uint64_t k_max = map_brush_chunk_key(
            map_brush_chunk_limit - 1, map_brush_chunk_limit - 1);
    uint64_t k_zero = map_brush_chunk_key(0, 0);
    expect_ne(k_min, 0ULL);
    expect_ne(k_max, 0ULL);
    expect_ne(k_zero, 0ULL);
    expect_ne(k_min, k_max);
    expect_ne(k_min, k_zero);

    locus_cleanup(map_brush_free) struct map_brush b = map_brush_default();
    b.origin = (typeof(b.origin)) { 10, -4 };

    // Out-of-limit coordinates rejected cleanly.
    expect_null(map_brush_chunk_get(&b, -map_brush_chunk_limit - 1, 0));
    expect_null(map_brush_chunk_get(&b, map_brush_chunk_limit, 0));
    expect_null(map_brush_chunk_ensure(&b, -map_brush_chunk_limit - 1, 0));
    expect_null(map_brush_chunk_ensure(&b, 0, map_brush_chunk_limit));

    // Create 3x3 grid around (0, 0) plus one extra empty chunk to test prune + swap-remove.
    for (int32_t cy = -1; cy <= 1; ++cy) {
        for (int32_t cx = -1; cx <= 1; ++cx) {
            struct map_brush_chunk *c = map_brush_chunk_ensure(&b, cx, cy);
            require_not_null(c);
            expect(map_brush_chunk_ensure(&b, cx, cy) == c);
            uint8_t tag = (uint8_t) ((cy + 2) * 10 + (cx + 2));
            memset(c->px, tag, sizeof(c->px));
            expect_eq(map_brush_chunk_recount(c), (uint32_t) map_brush_chunk_bytes);
        }
    }

    // Distinct corners in all 8 neighbors so 66x66 border sampling checks exact corner pixels.
    map_brush_chunk_get(&b, -1, -1)->px[63 * 64 + 63] = 201;
    map_brush_chunk_get(&b,  0, -1)->px[63 * 64 + 17] = 202;
    map_brush_chunk_get(&b,  1, -1)->px[63 * 64 + 0]  = 203;
    map_brush_chunk_get(&b, -1,  0)->px[29 * 64 + 63] = 204;
    map_brush_chunk_get(&b,  1,  0)->px[41 * 64 + 0]  = 205;
    map_brush_chunk_get(&b, -1,  1)->px[0 * 64 + 63]  = 206;
    map_brush_chunk_get(&b,  0,  1)->px[0 * 64 + 52]  = 207;
    map_brush_chunk_get(&b,  1,  1)->px[0 * 64 + 0]   = 208;

    const struct map_brush_chunk *center = map_brush_chunk_get_c(&b, 0, 0);
    require_not_null(center);

    uint8_t pad[66 * 66];
    map_brush_sample_border(&b, center, pad);
    expect_eq(pad[0], 201);
    expect_eq(pad[0 * 66 + 18], 202);
    expect_eq(pad[65], 203);
    expect_eq(pad[30 * 66 + 0], 204);
    expect_eq(pad[42 * 66 + 65], 205);
    expect_eq(pad[65 * 66 + 0], 206);
    expect_eq(pad[65 * 66 + 53], 207);
    expect_eq(pad[65 * 66 + 65], 208);
    expect_eq(pad[1 * 66 + 1], center->px[0]);
    expect_eq(pad[64 * 66 + 64], center->px[63 * 64 + 63]);

    // Missing neighbors sample as 0.
    const struct map_brush_chunk *tl = map_brush_chunk_get_c(&b, -1, -1);
    require_not_null(tl);
    map_brush_sample_border(&b, tl, pad);
    expect_eq(pad[0], 0);
    expect_eq(pad[0 * 66 + 32], 0);
    expect_eq(pad[32 * 66 + 0], 0);
    expect_eq(pad[65 * 66 + 65], center->px[0]);

    // Prune empty chunks & verify swap-remove keeps index valid.
    struct map_brush_chunk *c_mid = map_brush_chunk_get(&b, 0, 0);
    memset(c_mid->px, 0, sizeof(c_mid->px));
    expect_eq(map_brush_chunk_recount(c_mid), 0U);

    // SWAR count_nz edge byte patterns (0x01, 0x7F, 0x80, 0xFF) & full-chunk boundary.
    static const uint8_t swar_bytes[] = { 0x01, 0x7F, 0x80, 0xFF };
    for (size_t s = 0; s < array_len(swar_bytes); ++s) {
        memset(c_mid->px, swar_bytes[s], sizeof(c_mid->px));
        expect_eq(map_brush_chunk_recount(c_mid), (uint32_t) map_brush_chunk_bytes);
        c_mid->px[0] = 0;
        c_mid->px[7] = 0;
        c_mid->px[64] = 0;
        c_mid->px[map_brush_chunk_bytes - 1U] = 0;
        expect_eq(map_brush_chunk_recount(c_mid), (uint32_t) map_brush_chunk_bytes - 4U);
    }
    memset(c_mid->px, 0, sizeof(c_mid->px));
    c_mid->px[1] = 0x80;
    c_mid->px[128] = 0x01;
    c_mid->px[4095] = 0x7F;
    expect_eq(map_brush_chunk_recount(c_mid), 3U);
    memset(c_mid->px, 0, sizeof(c_mid->px));
    expect_eq(map_brush_chunk_recount(c_mid), 0U);
    expect_eq(map_brush_prune_empty(&b), 1UL);
    expect_null(map_brush_chunk_get(&b, 0, 0));
    expect_eq(b.chunks.len, 8UL);
    expect(map_brush_valid(&b));

    // Bounds check with non-zero origin.
    struct bbox cbb = map_brush_chunk_bounds(&b, map_brush_chunk_get_c(&b, -1, -1));
    expect_near(cbb.x0, 8.0, 0.0);
    expect_near(cbb.y0, -6.0, 0.0);
    expect_near(cbb.x1, 10.0, 0.0);
    expect_near(cbb.y1, -4.0, 0.0);

    struct bbox bbb = map_brush_bounds(&b);
    expect_near(bbb.x0, 8.0, 0.0);
    expect_near(bbb.y0, -6.0, 0.0);
    expect_near(bbb.x1, 14.0, 0.0);
    expect_near(bbb.y1, 0.0, 0.0);

    // Enforce map_brush_max_chunks limit.
    locus_cleanup(map_brush_free) struct map_brush full = map_brush_default();
    for (size_t i = 0; i < map_brush_max_chunks; ++i) {
        int32_t cx = (int32_t) (i & 127U);
        int32_t cy = (int32_t) (i >> 7);
        struct map_brush_chunk *fc = map_brush_chunk_ensure(&full, cx, cy);
        require_not_null(fc);
        fc->px[0] = 1;
        fc->non_zero = 1;
    }
    expect_eq(full.chunks.len, map_brush_max_chunks);
    expect_null(map_brush_chunk_ensure(&full, -1, -1));
    expect(map_brush_valid(&full));
}


// -----------------------------------------------------------------------------
// unit tests: dab paint, erase, smooth, stroke_seg, noise, & delta
// -----------------------------------------------------------------------------

static void t_brush_dab_paint_erase_smooth(void)
{
    locus_cleanup(map_brush_free) struct map_brush b = map_brush_default();

    // Invalid dab inputs fail cleanly without mutating brush.
    struct map_brush_dab bad = brush_test_make_dab(map_brush_paint, 0.05, 0.5, 1.0, 0.0);
    expect(!map_brush_dab_apply(&b, nullptr, make_pt(0.0, 0.0), &bad));
    bad.radius = 20.0;
    expect(!map_brush_dab_apply(&b, nullptr, make_pt(0.0, 0.0), &bad));
    bad.radius = 1.0;
    bad.strength = 1.5;
    expect(!map_brush_dab_apply(&b, nullptr, make_pt(0.0, 0.0), &bad));
    bad.strength = 1.0;
    bad.mode = map_brush_mode_len;
    expect(!map_brush_dab_apply(&b, nullptr, make_pt(0.0, 0.0), &bad));
    expect(!map_brush_dab_apply(&b, nullptr, make_pt(NAN, 0.0), &bad));
    expect_eq(b.chunks.len, 0UL);

    // Paint dab centered on chunk corner (2.0, 2.0) hits all 4 adjacent chunks.
    struct map_brush_dab paint_dab =
            brush_test_make_dab(map_brush_paint, 0.8, 0.5, 1.0, 0.0);
    expect(map_brush_dab_apply(&b, nullptr, make_pt(2.0, 2.0), &paint_dab));
    expect(map_brush_valid(&b));
    expect_eq(b.chunks.len, 4UL);
    expect_not_null(map_brush_chunk_get(&b, 0, 0));
    expect_not_null(map_brush_chunk_get(&b, 1, 0));
    expect_not_null(map_brush_chunk_get(&b, 0, 1));
    expect_not_null(map_brush_chunk_get(&b, 1, 1));
    // All 4 corner pixels adjacent to (2.0, 2.0) reach 255 symmetrically.
    expect_eq(map_brush_chunk_get(&b, 0, 0)->px[63 * 64 + 63], 255);
    expect_eq(map_brush_chunk_get(&b, 1, 0)->px[63 * 64 + 0], 255);
    expect_eq(map_brush_chunk_get(&b, 0, 1)->px[0 * 64 + 63], 255);
    expect_eq(map_brush_chunk_get(&b, 1, 1)->px[0 * 64 + 0], 255);

    // Erase dab completely clears those 4 chunks and prunes them.
    struct map_brush_dab erase_dab =
            brush_test_make_dab(map_brush_erase, 1.2, 0.0, 1.0, 0.0);
    expect(map_brush_dab_apply(&b, nullptr, make_pt(2.0, 2.0), &erase_dab));
    expect_eq(b.chunks.len, 0UL);
    expect(map_brush_valid(&b));

    // Low-strength progress guarantee: paint builds to 255, erase returns to 0.
    locus_cleanup(map_brush_free) struct map_brush prog = map_brush_default();
    struct map_brush_dab low_p = brush_test_make_dab(map_brush_paint, 0.3, 0.0, 0.001, 0.0);
    struct map_brush_dab low_e = brush_test_make_dab(map_brush_erase, 0.3, 0.0, 0.001, 0.0);
    for (int i = 0; i < 256; ++i)
        expect(map_brush_dab_apply(&prog, nullptr, make_pt(1.0, 1.0), &low_p));
    expect_eq(map_brush_chunk_get(&prog, 0, 0)->px[32 * 64 + 32], 255);
    for (int i = 0; i < 256; ++i)
        expect(map_brush_dab_apply(&prog, nullptr, make_pt(1.0, 1.0), &low_e));
    expect_eq(prog.chunks.len, 0UL);

    // Smooth mode: bleeds across chunk boundary (0,0) -> (1,0) and preserves solid interior.
    locus_cleanup(map_brush_free) struct map_brush sm = map_brush_default();
    struct map_brush_chunk *sm0 = map_brush_chunk_ensure(&sm, 0, 0);
    require_not_null(sm0);
    memset(sm0->px, 255, sizeof(sm0->px));
    (void) map_brush_chunk_recount(sm0);

    struct map_brush_dab smooth_dab =
            brush_test_make_dab(map_brush_smooth, 0.8, 0.0, 1.0, 0.0);
    expect(map_brush_dab_apply(&sm, nullptr, make_pt(2.0, 1.0), &smooth_dab));
    expect(map_brush_valid(&sm));
    // Solid interior (well inside (0,0) away from x=2.0) stays 255.
    expect_eq(map_brush_chunk_get(&sm, 0, 0)->px[32 * 64 + 50], 255);
    // Boundary edge of (0,0) softened below 255, and (1,0) x=0..1 bled above 0.
    expect_lt(map_brush_chunk_get(&sm, 0, 0)->px[32 * 64 + 63], 255);
    const struct map_brush_chunk *sm1 = map_brush_chunk_get_c(&sm, 1, 0);
    require_not_null(sm1);
    expect_gt(sm1->px[32 * 64 + 0], 0);
    expect_gt(sm1->px[32 * 64 + 1], 0);
    // Order independence across boundary: symmetric rows above/below y=1.0 match identically.
    expect_eq(sm1->px[31 * 64 + 0], sm1->px[32 * 64 + 0]);
}

static void t_brush_stroke_spacing_and_noise(void)
{
    // Continuous stroke_seg spacing invariance: single long segment vs fine uneven subsegments.
    struct map_brush_dab dab = brush_test_make_dab(map_brush_paint, 0.75, 0.6, 0.45, 0.25);

    locus_cleanup(map_brush_free) struct map_brush b_single = map_brush_default();
    locus_cleanup(map_brush_free) struct map_brush b_split = map_brush_default();

    struct pt start = make_pt(0.5, 0.5);
    struct pt end = make_pt(6.5, 2.5);
    expect(map_brush_dab_apply(&b_single, nullptr, start, &dab));
    expect(map_brush_dab_apply(&b_split, nullptr, start, &dab));

    double acc_single = 0.0;
    expect(map_brush_stroke_seg(&b_single, nullptr, start, end, &dab, &acc_single));

    static constexpr double fracs[] = {
        0.02, 0.05, 0.11, 0.12, 0.29, 0.31, 0.58, 0.71, 0.73, 0.94, 1.0,
    };
    double acc_split = 0.0;
    struct pt prev = start;
    for (size_t i = 0; i < array_len(fracs); ++i) {
        struct pt cur = pt_lerp(start, end, fracs[i]);
        expect(map_brush_stroke_seg(&b_split, nullptr, prev, cur, &dab, &acc_split));
        prev = cur;
    }

    expect_near(acc_split, acc_single, 1e-12);
    expect(map_brush_eq(&b_single, &b_split));

    // Noise-edge determinism & origin-invariance.
    struct map_brush_dab noisy = brush_test_make_dab(map_brush_paint, 1.2, 0.3, 1.0, 0.9);
    locus_cleanup(map_brush_free) struct map_brush n0 = map_brush_default();
    locus_cleanup(map_brush_free) struct map_brush n1 = map_brush_default();
    n1.origin = (typeof(n1.origin)) { 137, -89 };

    expect(map_brush_dab_apply(&n0, nullptr, make_pt(1.5, 1.5), &noisy));
    expect(map_brush_dab_apply(&n1, nullptr, make_pt(138.5, -87.5), &noisy));
    n1.origin = n0.origin;
    expect(map_brush_eq(&n0, &n1));

    // Noise breaks radial symmetry (four cardinal offsets around center differ).
    const struct map_brush_chunk *nc = map_brush_chunk_get_c(&n0, 0, 0);
    require_not_null(nc);
    int diffs = 0;
    for (uint32_t r = 34; r <= 48; ++r) {
        uint8_t east = nc->px[48 * 64 + (48 + r - 32)];
        uint8_t west = nc->px[48 * 64 + (48 - (r - 32) - 1)];
        if (east != west) diffs++;
    }
    expect_gt(diffs, 0);
}

static void t_brush_delta_and_rollback(void)
{
    locus_cleanup(map_brush_free) struct map_brush b = map_brush_default();
    struct map_brush_chunk *c0 = map_brush_chunk_ensure(&b, 0, 0);
    require_not_null(c0);
    brush_test_fill_chunk(c0, 33);

    locus_cleanup(map_brush_free) struct map_brush pre = map_brush_clone(&b);

    // Stroke paints new chunk (1, 0) and modifies existing chunk (0, 0).
    locus_cleanup(map_brush_stroke_free) struct map_brush_stroke stroke = {0};
    struct map_brush_dab dab = brush_test_make_dab(map_brush_paint, 1.0, 0.5, 0.8, 0.3);
    expect(map_brush_dab_apply(&b, &stroke, make_pt(2.0, 1.0), &dab));
    double acc = 0.0;
    expect(map_brush_stroke_seg(&b, &stroke, make_pt(2.0, 1.0), make_pt(4.5, 1.5), &dab, &acc));
    expect(!map_brush_eq(&b, &pre));

    // Rollback restores exact pre-stroke state and drops newly created chunks.
    map_brush_stroke_rollback(&b, &stroke);
    expect(map_brush_valid(&b));
    expect(map_brush_eq(&b, &pre));
    expect_eq(b.chunks.len, 1UL);
    map_brush_stroke_free(&stroke);

    // Re-run stroke + add an erase that empties a chunk -> finish produces self-inverse delta.
    expect(map_brush_dab_apply(&b, &stroke, make_pt(2.2, 1.0), &dab));
    expect(map_brush_stroke_seg(&b, &stroke, make_pt(2.2, 1.0), make_pt(5.0, 1.0), &dab, &acc));
    locus_cleanup(map_brush_free) struct map_brush post = map_brush_clone(&b);

    locus_cleanup(map_brush_delta_free) struct map_brush_delta delta = {0};
    expect(map_brush_stroke_finish(&b, &stroke, &delta));
    expect(!map_brush_delta_empty(&delta));
    expect_gt(map_brush_delta_bytes(&delta), sizeof(delta));
    brush_test_check_delta_roundtrip(test_loc_here(), &pre, &post, &delta);

    // Malformed RLE rejected without mutating brush.
    struct map_brush_delta bad_delta = {0};
    struct map_brush_chunk_delta bad_cd = { .cx = 0, .cy = 0 };
    arr_push(&bad_cd.rle, 0x85); // Claims 6 literal bytes, provides 0
    arr_push(&bad_delta.chunks, bad_cd);
    expect(!map_brush_delta_apply(&b, &bad_delta));
    expect(map_brush_eq(&b, &post));
    map_brush_delta_free(&bad_delta);
}


// -----------------------------------------------------------------------------
// unit tests: document integration, resize, & validation
// -----------------------------------------------------------------------------

static void t_brush_regressions(void)
{
    // 1. map_entity_sync_spatial rejects map_kind_brush safely (both 0 walls & wall present).
    {
        locus_cleanup(brush_test_cleanup_map) struct map *m = map_alloc((struct map_opts) {
            .name = str_lit("SyncSpatial"),
        });
        require_not_null(m);
        expect(map_active_layer_c(m) == map_active_layer(m));

        map_id lyr0 = map_active_layer_c(m)->id;
        locus_cleanup(map_brush_free) struct map_brush bsrc = map_brush_default();
        map_id bid = map_add_brush(m, lyr0, &bsrc);
        require(expect_ne(bid, map_id_nil));
        expect(!map_entity_sync_spatial(m, bid));

        locus_cleanup(map_wall_free) struct map_wall w = map_wall_default();
        map_curve_push(&w.curve, make_pt(1.0, 1.0));
        map_curve_push(&w.curve, make_pt(5.0, 1.0));
        map_id wid = map_add_wall(m, lyr0, &w);
        require(expect_ne(wid, map_id_nil));
        struct bbox wbb = map_entity_bounds(m, wid);
        expect(!map_entity_sync_spatial(m, bid));
        expect(bbox_eq(map_entity_bounds(m, wid), wbb));
        expect(map_validate(m));
    }

    // 2. Monotonic chunk gen never repeats after prune + re-create.
    {
        locus_cleanup(map_brush_free) struct map_brush b = map_brush_default();
        struct map_brush_chunk *c = map_brush_chunk_ensure(&b, 0, 0);
        require_not_null(c);
        uint64_t g0 = c->gen;
        expect_ne(g0, 0ULL);
        c->non_zero = 0;
        expect_eq(map_brush_prune_empty(&b), 1UL);

        struct map_brush_chunk *c2 = map_brush_chunk_ensure(&b, 0, 0);
        require_not_null(c2);
        expect_gt(c2->gen, g0);

        struct map_brush_dab dab = brush_test_make_dab(map_brush_paint, 0.5, 0.5, 1.0, 0.0);
        uint64_t g_pre = c2->gen;
        expect(map_brush_dab_apply(&b, nullptr, make_pt(1.0, 1.0), &dab));
        expect_gt(c2->gen, g_pre);

        locus_cleanup(map_brush_free) struct map_brush cloned = map_brush_clone(&b);
        expect_eq(cloned.chunks.v[0]->gen, c2->gen);
        expect(map_brush_dab_apply(&cloned, nullptr, make_pt(0.5, 0.5), &dab));
        expect_gt(cloned.chunks.v[0]->gen, c2->gen);
    }

    // 3. map_brush_stroke_seg with len = 1e18 and segments outside +/-limit terminates cleanly.
    {
        locus_cleanup(map_brush_free) struct map_brush b = map_brush_default();
        struct map_brush_dab dab = brush_test_make_dab(map_brush_paint, 0.5, 0.5, 1.0, 0.0);
        double acc = 0.0;

        // Huge segment crossing origin -> rejected immediately without hanging.
        expect(!map_brush_stroke_seg(&b, nullptr, make_pt(0.0, 0.0), make_pt(1e18, 0.0), &dab, &acc));
        expect(map_brush_valid(&b));

        // Segments outside +/-map_brush_chunk_limit -> clipped cleanly as no-op.
        double far = (double) map_brush_chunk_limit * (double) map_brush_chunk_cells + 1000.0;
        expect(map_brush_stroke_seg(&b, nullptr, make_pt(far, 0.0), make_pt(far + 10.0, 0.0), &dab, &acc));
        expect(map_brush_stroke_seg(&b, nullptr, make_pt(far, 0.0), make_pt(far + 1e18, 0.0), &dab, &acc));
        expect_eq(b.chunks.len, 0UL);
        expect(map_brush_valid(&b));
    }

    // 4. map_brush_dab_smooth at map_brush_max_chunks stays atomic & valid.
    {
        locus_cleanup(map_brush_free) struct map_brush full = map_brush_default();
        for (size_t i = 0; i < map_brush_max_chunks; ++i) {
            int32_t cx = (int32_t) (i & 127U);
            int32_t cy = (int32_t) (i >> 7);
            struct map_brush_chunk *fc = map_brush_chunk_ensure(&full, cx, cy);
            require_not_null(fc);
            memset(fc->px, 255, sizeof(fc->px));
            fc->non_zero = (uint32_t) map_brush_chunk_bytes;
        }
        struct map_brush_dab smooth = brush_test_make_dab(map_brush_smooth, 0.8, 0.0, 1.0, 0.0);
        // Straddles boundary between (0, 0) and missing (-1, 0): cannot allocate (-1, 0).
        expect(!map_brush_dab_apply(&full, nullptr, make_pt(0.0, 1.0), &smooth));
        expect_eq(full.chunks.len, map_brush_max_chunks);
        expect_null(map_brush_chunk_get_c(&full, -1, 0));
        expect_eq(map_brush_chunk_get_c(&full, 0, 0)->px[32 * 64 + 0], 255);
        expect(map_brush_valid(&full));

        // 4b. Chunk-swapping stroke at map_brush_max_chunks: erase (0, 0) and paint (-1, 0)
        // stays at 16384 chunks and its XOR+RLE delta undoes/redoes cleanly (self-inverse).
        locus_cleanup(map_brush_free) struct map_brush pre_swap = map_brush_clone(&full);
        locus_cleanup(map_brush_stroke_free) struct map_brush_stroke swap_s = {0};
        struct map_brush_dab erase_all = brush_test_make_dab(map_brush_erase, 2.0, 0.0, 1.0, 0.0);
        struct map_brush_dab paint_one = brush_test_make_dab(map_brush_paint, 0.4, 0.0, 1.0, 0.0);
        expect(map_brush_dab_apply(&full, &swap_s, make_pt(1.0, 1.0), &erase_all));
        expect_null(map_brush_chunk_get_c(&full, 0, 0));
        expect_eq(full.chunks.len, map_brush_max_chunks - 1);
        expect(map_brush_dab_apply(&full, &swap_s, make_pt(-1.0, 1.0), &paint_one));
        expect_not_null(map_brush_chunk_get_c(&full, -1, 0));
        expect_eq(full.chunks.len, map_brush_max_chunks);

        locus_cleanup(map_brush_free) struct map_brush post_swap = map_brush_clone(&full);
        locus_cleanup(map_brush_delta_free) struct map_brush_delta swap_d = {0};
        require(map_brush_stroke_finish(&full, &swap_s, &swap_d));
        expect(map_brush_delta_apply(&full, &swap_d));
        expect(map_brush_eq(&full, &pre_swap));
        expect(map_brush_delta_apply(&full, &swap_d));
        expect(map_brush_eq(&full, &post_swap));

        // 4c. Paint dab straddling 2 missing chunks at map_brush_max_chunks - 1 fails atomically.
        expect(map_brush_dab_apply(&full, nullptr, make_pt(-1.0, 1.0), &erase_all));
        expect_eq(full.chunks.len, map_brush_max_chunks - 1);
        struct map_brush_dab straddle = brush_test_make_dab(map_brush_paint, 0.8, 0.0, 1.0, 0.0);
        expect(!map_brush_dab_apply(&full, nullptr, make_pt(-2.0, -1.0), &straddle));
        expect_eq(full.chunks.len, map_brush_max_chunks - 1);
        expect_null(map_brush_chunk_get_c(&full, -1, -1));
        expect_null(map_brush_chunk_get_c(&full, -2, -1));
        expect(map_brush_valid(&full));
    }

    // 5. map_brush_delta_apply rejects duplicate (cx, cy) and ignores all-zero missing chunk.
    {
        locus_cleanup(map_brush_free) struct map_brush b = map_brush_default();
        struct map_brush_delta dup = {0};
        for (int i = 0; i < 2; ++i) {
            // Encode 4096 bytes: 1 literal (0xFF) + 4095 zeros (31 * 128 + 127).
            struct map_brush_chunk_delta cd = { .cx = 0, .cy = 0 };
            arr_push(&cd.rle, 0x80);
            arr_push(&cd.rle, 0xFF);
            for (int r = 0; r < 31; ++r) arr_push(&cd.rle, 127);
            arr_push(&cd.rle, 126);
            arr_push(&dup.chunks, cd);
        }
        expect(!map_brush_delta_apply(&b, &dup));
        expect_eq(b.chunks.len, 0UL);
        map_brush_delta_free(&dup);

        // Missing chunk with all-zero delta neither allocates nor bumps gen.
        struct map_brush_delta zero_d = {0};
        struct map_brush_chunk_delta zcd = { .cx = 3, .cy = 4 };
        for (int r = 0; r < 32; ++r) arr_push(&zcd.rle, 127);
        arr_push(&zero_d.chunks, zcd);
        uint64_t gen_before = b.gen;
        expect(map_brush_delta_apply(&b, &zero_d));
        expect_eq(b.chunks.len, 0UL);
        expect_eq(b.gen, gen_before);
        map_brush_delta_free(&zero_d);
    }

    // 6. geom_noise_fbm2 edge cases: +/-1e308, NaN, +/-Inf, subnormals, -0.0.
    {
        static constexpr double vals[] = {
            1e308, -1e308, DBL_TRUE_MIN, -DBL_TRUE_MIN, -0.0, 0.0,
        };
        for (size_t i = 0; i < array_len(vals); ++i) {
            double v = geom_noise_fbm2(vals[i], -vals[i]);
            expect(isfinite(v));
            expect_ge(v, -1.0);
            expect_le(v, 1.0);
        }
        expect_near(geom_noise_fbm2(NAN, 0.0), 0.0, 0.0);
        expect_near(geom_noise_fbm2(0.0, INFINITY), 0.0, 0.0);
        expect_near(geom_noise_fbm2(-INFINITY, 1.0), 0.0, 0.0);
    }

    // 7. map_entity_bump_gen never rewinds br->gen backward when br->gen > m->edit_gen.
    {
        locus_cleanup(brush_test_cleanup_map) struct map *m = map_alloc((struct map_opts) {
            .name = str_lit("BumpGen"),
        });
        require_not_null(m);
        map_id lyr0 = map_active_layer_c(m)->id;
        locus_cleanup(map_brush_free) struct map_brush src = map_brush_default();
        map_id bid = map_add_brush(m, lyr0, &src);
        require(expect_ne(bid, map_id_nil));

        struct map_brush *br = map_brush_get(m, bid);
        require_not_null(br);
        struct map_brush_dab dab = brush_test_make_dab(map_brush_paint, 0.5, 0.5, 1.0, 0.0);
        for (int i = 0; i < 8; ++i)
            expect(map_brush_dab_apply(br, nullptr, make_pt(1.0 + 0.1 * i, 1.0), &dab));
        require(expect_gt(br->gen, m->edit_gen));

        uint64_t gen_before = br->gen;
        map_entity_bump_gen(m, bid);
        expect_gt(br->gen, gen_before);
        expect_eq(m->edit_gen, br->gen);
    }
}

static void t_brush_document_and_resize(void)
{
    locus_cleanup(brush_test_cleanup_map) struct map *m = map_alloc((struct map_opts) {
        .name = str_lit("Terrain"),
        .grid = map_grid_from_preset(map_preset_vtt_small),
    });
    require_not_null(m);
    locus_cleanup(brush_test_cleanup_hist) struct hist_tree *hist =
            hist_alloc((struct hist_opts) { .root_label = str_lit("Init") });
    require_not_null(hist);

    struct map_level *lvl = map_active_level(m);
    map_id lyr0 = lvl->layers.v[0].id;
    map_id lyr1 = lvl->layers.v[1].id;

    locus_cleanup(map_brush_free) struct map_brush src = map_brush_default();
    strbuf_set(&src.name, str_lit("Grass"));
    map_asset_ref_set(&src.asset, str_lit("pack://terrain/grass.png"), 512, 512);
    src.origin = (typeof(src.origin)) { 3, -2 };
    struct map_brush_dab dab = brush_test_make_dab(map_brush_paint, 0.8, 0.4, 1.0, 0.0);
    expect(map_brush_dab_apply(&src, nullptr, make_pt(4.0, -1.0), &dab));

    map_id bid = map_add_brush(m, lyr0, &src);
    expect_ne(bid, map_id_nil);
    expect_eq(map_entity_kind(m, bid), map_kind_brush);
    expect(map_entity_valid(m, bid));
    expect_eq(map_entity_level_id(m, bid), lvl->id);
    expect_eq(map_entity_layer_id(m, bid), lyr0);
    expect_not_null(map_entity_asset_c(m, bid));
    expect(bbox_valid(map_entity_bounds(m, bid)));
    expect_eq(lvl->spatial.len, 0U); // Never inserted into spatial BVH
    expect(!map_kind_groupable(map_kind_brush));
    expect(map_validate(m));

    // Empty brush & empty group return invalid bounds (not bbox_nil()).
    locus_cleanup(map_brush_free) struct map_brush empty_src = map_brush_default();
    map_id empty_bid = map_add_brush(m, lyr0, &empty_src);
    require(expect_ne(empty_bid, map_id_nil));
    expect(!bbox_valid(map_brush_bounds(&empty_src)));
    expect(!bbox_valid(map_entity_bounds(m, empty_bid)));
    map_id empty_gid = map_add_group(m, lvl->id, str_lit("Empty"), map_id_nil, nullptr, 0);
    require(expect_ne(empty_gid, map_id_nil));
    expect(!bbox_valid(map_group_bounds(m, empty_gid)));
    expect(!bbox_valid(map_entity_bounds(m, empty_gid)));
    expect(map_del_entity(m, empty_bid));
    expect(map_del_entity(m, empty_gid));

    // Bundle capture excludes brushes.
    locus_cleanup(map_bundle_free) struct map_bundle bundle = {0};
    expect(!map_bundle_capture(m, &bid, 1, false, &bundle));

    // Z-order alongside another layer item.
    locus_cleanup(map_path_free) struct map_path p = map_path_default();
    map_curve_push(&p.curve, make_pt(0.0, 0.0));
    map_curve_push(&p.curve, make_pt(2.0, 0.0));
    map_id pid = map_add_path(m, lyr0, &p);
    expect_ne(pid, map_id_nil);
    expect(map_layer_reorder_items(m, lyr0, &bid, 1, map_zorder_front));
    expect_eq(map_layer(m, lyr0, nullptr)->items.v[1], bid);
    expect(map_validate(m));

    // Move layer on same level succeeds; cross-level move fails.
    expect(map_entity_set_layer(m, bid, lyr1));
    expect_eq(map_entity_layer_id(m, bid), lyr1);
    map_id lvl2 = map_add_level(m, str_lit("Upper"), SIZE_MAX);
    require(lvl2 != map_id_nil);
    map_id lvl2_lyr = map_level(m, lvl2)->layers.v[0].id;
    expect(!map_entity_set_layer(m, bid, lvl2_lyr));
    expect(map_validate(m));

    // O(1) map_resize + map_hist_resize bit-exact undo of origin.
    struct map_brush *b_mut = map_brush_get(m, bid);
    require_not_null(b_mut);
    uint64_t gen_before = b_mut->gen;
    struct bbox bb_before = map_brush_bounds(b_mut);

    expect_ne(map_hist_resize(m, hist, 100, -50, 10, 70), hist_id_nil);
    expect_eq(b_mut->origin.x, 103);
    expect_eq(b_mut->origin.y, -52);
    expect_eq(b_mut->gen, gen_before); // Chunks untouched -> O(1)
    struct bbox bb_after = map_brush_bounds(b_mut);
    expect_near(bb_after.x0, bb_before.x0 + 100.0, 0.0);
    expect_near(bb_after.y0, bb_before.y0 - 50.0, 0.0);
    expect(map_validate(m));

    expect(hist_undo(hist, m));
    expect_eq(b_mut->origin.x, 3);
    expect_eq(b_mut->origin.y, -2);
    expect(map_validate(m));
    expect(hist_redo(hist, m));
    expect_eq(b_mut->origin.x, 103);
    expect_eq(b_mut->origin.y, -52);
    expect(map_validate(m));

    // Delete + restore brush.
    locus_cleanup(map_brush_free) struct map_brush saved = map_brush_clone(b_mut);
    expect(map_del_entity(m, bid));
    expect_null(map_brush_get(m, bid));
    expect(map_validate(m));
    expect(map_restore_brush(m, &saved));
    expect_not_null(map_brush_get(m, bid));
    expect(map_validate(m));

    // Detach + restore level containing brush.
    locus_cleanup(map_level_free) struct map_level det = {0};
    size_t det_ix = 0;
    expect(map_detach_level(m, lvl->id, &det, &det_ix));
    expect_null(map_brush_get(m, bid));
    expect(map_validate(m));
    expect(map_restore_level(m, &det, det_ix));
    expect_not_null(map_brush_get(m, bid));
    expect(map_validate(m));

    // Deleting layer cascades brush deletion.
    expect(map_del_layer(m, lyr1));
    expect_null(map_brush_get(m, bid));
    expect(map_validate(m));
}

static void t_brush_validate_failures(void)
{
    locus_cleanup(brush_test_cleanup_map) struct map *m = map_alloc((struct map_opts) {
        .name = str_lit("Validate"),
    });
    require_not_null(m);
    struct map_level *lvl = map_active_level(m);
    map_id lyr0 = lvl->layers.v[0].id;

    locus_cleanup(map_brush_free) struct map_brush src = map_brush_default();
    struct map_brush_chunk *sc = map_brush_chunk_ensure(&src, 0, 0);
    require_not_null(sc);
    sc->px[0] = 42;
    sc->non_zero = 1;

    map_id bid = map_add_brush(m, lyr0, &src);
    require(bid != map_id_nil);
    expect(map_validate(m));

    struct map_brush *br = map_brush_get(m, bid);
    require_not_null(br);

    // 1. Invalid scale.
    br->scale = 0.0;
    expect(!map_validate(m));
    br->scale = 1.0;
    expect(map_validate(m));

    // 2. Zero-nonzero chunk.
    uint32_t orig_nz = br->chunks.v[0]->non_zero;
    br->chunks.v[0]->non_zero = 0;
    expect(!map_validate(m));
    br->chunks.v[0]->non_zero = orig_nz;
    expect(map_validate(m));

    // 3. Broken chunk_index.
    uint64_t key = map_brush_chunk_key(0, 0);
    (void) htable_xchg(&br->chunk_index, key, 2ULL);
    expect(!map_validate(m));
    (void) htable_xchg(&br->chunk_index, key, 1ULL);
    expect(map_validate(m));

    // 4. Missing from layer->items.
    map_id saved_item = lvl->layers.v[0].items.v[0];
    arr_clear(&lvl->layers.v[0].items);
    expect(!map_validate(m));
    arr_push(&lvl->layers.v[0].items, saved_item);
    expect(map_validate(m));

    // 5. Mistakenly inserted into spatial BVH (both live and stale/bogus brush IDs).
    bvh_node bad_node = bvh_insert(&lvl->spatial, make_bbox(0, 0, 2, 2), bid);
    expect(!map_validate(m));
    bvh_remove(&lvl->spatial, bad_node);
    expect(map_validate(m));

    map_id bogus_bid = make_map_id(map_kind_brush, 999999U);
    bvh_node bogus_node = bvh_insert(&lvl->spatial, make_bbox(0, 0, 2, 2), bogus_bid);
    expect(!map_validate(m));
    bvh_remove(&lvl->spatial, bogus_node);
    expect(map_validate(m));
}

static void t_brush_smooth_uniform_and_separable(void)
{
    // 1. Uniform solid-255 3x3 chunk neighborhood skips smooth without mutating gen or pixels.
    locus_cleanup(map_brush_free) struct map_brush uni = map_brush_default();
    for (int32_t cy = -1; cy <= 1; ++cy) {
        for (int32_t cx = -1; cx <= 1; ++cx) {
            struct map_brush_chunk *c = map_brush_chunk_ensure(&uni, cx, cy);
            require_not_null(c);
            memset(c->px, 255, sizeof(c->px));
            (void) map_brush_chunk_recount(c);
        }
    }
    uint64_t uni_gen = uni.gen;
    uint64_t mid_gen = map_brush_chunk_get_c(&uni, 0, 0)->gen;
    struct map_brush_dab sm_in = brush_test_make_dab(map_brush_smooth, 0.5, 0.0, 1.0, 0.0);
    expect(map_brush_dab_apply(&uni, nullptr, make_pt(1.0, 1.0), &sm_in));
    expect_eq(uni.gen, uni_gen);
    expect_eq(map_brush_chunk_get_c(&uni, 0, 0)->gen, mid_gen);

    // 2. Separable 2-pass [1, 4, 6, 4, 1] Gaussian parity on impulse + cross-chunk edge.
    locus_cleanup(map_brush_free) struct map_brush b = map_brush_default();
    struct map_brush_chunk *c0 = map_brush_chunk_ensure(&b, 0, 0);
    require_not_null(c0);
    c0->px[32 * 64 + 32] = 200;
    c0->px[32 * 64 + 63] = 255;
    (void) map_brush_chunk_recount(c0);

    struct map_brush_dab sm = brush_test_make_dab(map_brush_smooth, 1.5, 0.0, 1.0, 0.0);
    expect(map_brush_dab_apply(&b, nullptr, make_pt(1.5, 1.0), &sm));

    // Impulse at (32, 32): center weight 36/256 -> (200 * 36 + 128) >> 8 = 28.
    // Neighbor (33, 32): weight 24/256 -> (200 * 24 + 128) >> 8 = 19.
    // Diagonal (33, 33): weight 16/256 -> (200 * 16 + 128) >> 8 = 13.
    const struct map_brush_chunk *c0_after = map_brush_chunk_get_c(&b, 0, 0);
    const struct map_brush_chunk *c1_after = map_brush_chunk_get_c(&b, 1, 0);
    require(c0_after && c1_after);
    expect_eq(c0_after->px[32 * 64 + 32], (uint8_t) ((200U * 36U + 128U) >> 8));
    expect_eq(c0_after->px[32 * 64 + 33], (uint8_t) ((200U * 24U + 128U) >> 8));
    expect_eq(c0_after->px[33 * 64 + 33], (uint8_t) ((200U * 16U + 128U) >> 8));
    // Cross-chunk bleed into (1, 0) at x=0 and x=1 from (0,0) x=63 (255).
    expect_eq(c1_after->px[32 * 64 + 0], (uint8_t) ((255U * 24U + 128U) >> 8));
    expect_eq(c1_after->px[32 * 64 + 1], (uint8_t) ((255U * 6U + 128U) >> 8));

    // 3. All-255 neighbor chunk (-1, 0) next to unallocated (nullptr) center chunk (0, 0):
    //    smoothing inside (0, 0) allocates the center chunk and bleeds in from (-1, 0).
    locus_cleanup(map_brush_free) struct map_brush nb = map_brush_default();
    struct map_brush_chunk *nb_left = map_brush_chunk_ensure(&nb, -1, 0);
    require_not_null(nb_left);
    memset(nb_left->px, 255, sizeof(nb_left->px));
    (void) map_brush_chunk_recount(nb_left);
    require(expect_null(map_brush_chunk_get_c(&nb, 0, 0)));

    struct map_brush_dab sm_nb = brush_test_make_dab(map_brush_smooth, 0.5, 0.0, 1.0, 0.0);
    expect(map_brush_dab_apply(&nb, nullptr, make_pt(0.05, 1.0), &sm_nb));
    const struct map_brush_chunk *nb_mid = map_brush_chunk_get_c(&nb, 0, 0);
    require_not_null(nb_mid);
    expect_eq(nb_mid->px[32 * 64 + 0], 80);
    expect_eq(nb_mid->px[32 * 64 + 1], 16);
    expect(map_brush_valid(&nb));
}


// -----------------------------------------------------------------------------
// fuzz test
// -----------------------------------------------------------------------------

struct brush_fuzz_delta_pair
{
    struct map_brush_delta delta;
    struct map_brush before;
    struct map_brush after;
};

struct brush_fuzz_state
{
    struct map *m;
    struct hist_tree *hist;
    map_id brush_id;
    arr(struct brush_fuzz_delta_pair) deltas;
};

static void brush_fuzz_state_free(struct brush_fuzz_state *s)
{
    for (size_t i = 0; i < s->deltas.len; ++i) {
        map_brush_delta_free(&s->deltas.v[i].delta);
        map_brush_free(&s->deltas.v[i].before);
        map_brush_free(&s->deltas.v[i].after);
    }
    arr_free(&s->deltas);
    hist_free(s->hist);
    map_free(s->m);
    *s = (struct brush_fuzz_state) {0};
}

static struct map_brush_dab brush_fuzz_rand_dab(struct test_fuzz *fz)
{
    enum map_brush_mode mode =
            (enum map_brush_mode) test_fuzz_range(fz, 0, map_brush_mode_len - 1);
    return (struct map_brush_dab) {
        .mode = mode,
        .radius = test_fuzz_f64(fz, map_brush_min_radius, 1.5),
        .softness = test_fuzz_f64(fz, 0.0, 1.0),
        .strength = test_fuzz_f64(fz, 0.0, 1.0),
        .noise = test_fuzz_chance(fz, 1, 2) ? test_fuzz_f64(fz, 0.0, 1.0) : 0.0,
    };
}

static void brush_fuzz_op_stroke(struct test_fuzz *fz, struct brush_fuzz_state *s)
{
    struct map_brush *br = map_brush_get(s->m, s->brush_id);
    if (!br) return;

    locus_cleanup(map_brush_free) struct map_brush pre = map_brush_clone(br);
    locus_cleanup(map_brush_stroke_free) struct map_brush_stroke stroke = {0};

    struct map_brush_dab dab = brush_fuzz_rand_dab(fz);
    double ox = (double) br->origin.x;
    double oy = (double) br->origin.y;
    struct pt p0 = make_pt(
            ox + test_fuzz_f64(fz, -6.0, 6.0),
            oy + test_fuzz_f64(fz, -6.0, 6.0));
    expect(map_brush_dab_apply(br, &stroke, p0, &dab));

    double acc = 0.0;
    size_t segs = (size_t) test_fuzz_range(fz, 0, 2);
    for (size_t i = 0; i < segs; ++i) {
        struct pt p1 = make_pt(
                ox + test_fuzz_f64(fz, -6.0, 6.0),
                oy + test_fuzz_f64(fz, -6.0, 6.0));
        expect(map_brush_stroke_seg(br, &stroke, p0, p1, &dab, &acc));
        p0 = p1;
    }

    if (test_fuzz_chance(fz, 1, 5)) {
        map_brush_stroke_rollback(br, &stroke);
        expect(map_brush_eq(br, &pre));
        return;
    }

    struct map_brush_delta delta = {0};
    expect(map_brush_stroke_finish(br, &stroke, &delta));
    if (map_brush_delta_empty(&delta)) {
        expect(map_brush_eq(br, &pre));
        map_brush_delta_free(&delta);
        return;
    }

    // Verify self-inverse round-trip immediately, and also keep recent deltas for replay.
    brush_test_check_delta_roundtrip(test_loc_here(), &pre, br, &delta);
    if (s->deltas.len >= 8) {
        map_brush_delta_free(&s->deltas.v[0].delta);
        map_brush_free(&s->deltas.v[0].before);
        map_brush_free(&s->deltas.v[0].after);
        arr_erase(&s->deltas, 0);
    }
    arr_push(&s->deltas, ((struct brush_fuzz_delta_pair) {
        .delta = delta,
        .before = map_brush_clone(&pre),
        .after = map_brush_clone(br),
    }));
}

static void brush_fuzz_op_delta_replay(struct test_fuzz *fz, struct brush_fuzz_state *s)
{
    if (!s->deltas.len) return;
    struct map_brush *br = map_brush_get(s->m, s->brush_id);
    if (!br) return;

    size_t ix = test_fuzz_index(fz, s->deltas.len);
    const struct map_brush_delta *d = &s->deltas.v[ix].delta;
    locus_cleanup(map_brush_free) struct map_brush snap = map_brush_clone(br);

    expect(map_brush_delta_apply(br, d));
    expect(map_brush_valid(br));
    expect(map_brush_delta_apply(br, d));
    expect(map_brush_eq(br, &snap));
}

static void brush_fuzz_op_resize(struct test_fuzz *fz, struct brush_fuzz_state *s)
{
    int32_t dl = (int32_t) test_fuzz_irange(fz, -4, 8);
    int32_t dt = (int32_t) test_fuzz_irange(fz, -4, 8);
    int32_t dr = (int32_t) test_fuzz_irange(fz, -4, 8);
    int32_t db = (int32_t) test_fuzz_irange(fz, -4, 8);

    struct map_brush *br = map_brush_get(s->m, s->brush_id);
    int32_t old_ox = br ? br->origin.x : 0;
    int32_t old_oy = br ? br->origin.y : 0;

    if (map_hist_resize(s->m, s->hist, dl, dt, dr, db) == hist_id_nil) return;
    if (br) {
        expect_eq(br->origin.x, old_ox + dl);
        expect_eq(br->origin.y, old_oy + dt);
    }
    if (test_fuzz_chance(fz, 1, 2)) {
        expect(hist_undo(s->hist, s->m));
        if (br) {
            expect_eq(br->origin.x, old_ox);
            expect_eq(br->origin.y, old_oy);
        }
    }
}

static void brush_fuzz_op_layer(struct test_fuzz *fz, struct brush_fuzz_state *s)
{
    struct map_level *lvl = map_active_level(s->m);
    if (!lvl || lvl->layers.len < 2) return;
    size_t lix = test_fuzz_index(fz, lvl->layers.len);
    expect(map_entity_set_layer(s->m, s->brush_id, lvl->layers.v[lix].id));
}

static void brush_fuzz_check_invariants(
        struct test_loc loc, struct brush_fuzz_state *s)
{
    test_scope_push(loc, "brush_id=%llu", (unsigned long long) s->brush_id);
    expect(map_validate(s->m));
    const struct map_brush *br = map_brush_get_c(s->m, s->brush_id);
    expect_not_null(br);
    if (br) expect(map_brush_valid(br));
    char err_buf[256];
    expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0UL);
    test_scope_pop();
}

static void t_map_brush_fuzz(void)
{
    static const test_fuzz_op_t(struct brush_fuzz_state) ops[] = {
        { 5, "stroke", brush_fuzz_op_stroke },
        { 2, "delta_replay", brush_fuzz_op_delta_replay },
        { 2, "resize", brush_fuzz_op_resize },
        { 1, "layer", brush_fuzz_op_layer },
    };

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(32);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        locus_cleanup(brush_fuzz_state_free) struct brush_fuzz_state s = {
            .m = map_alloc((struct map_opts) {
                .name = str_lit("Fuzz"),
                .grid = map_grid_from_preset(map_preset_vtt_small),
            }),
            .hist = hist_alloc((struct hist_opts) { .root_label = str_lit("Init") }),
        };
        require(s.m && s.hist);

        locus_cleanup(map_brush_free) struct map_brush init = map_brush_default();
        s.brush_id = map_add_brush(s.m, map_active_layer(s.m)->id, &init);
        require(s.brush_id != map_id_nil);

        test_fuzz_steps(&fz, &s, ops, 8, 20, brush_fuzz_check_invariants);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case brush_tests[] = {
    test_case(brush_lifecycle_and_eq),
    test_case(brush_chunks_and_border_sample),
    test_case(brush_dab_paint_erase_smooth),
    test_case(brush_stroke_spacing_and_noise),
    test_case(brush_delta_and_rollback),
    test_case(brush_document_and_resize),
    test_case(brush_validate_failures),
    test_case(brush_regressions),
    test_case(brush_smooth_uniform_and_separable),
    test_fuzz_case(map_brush_fuzz),
};
