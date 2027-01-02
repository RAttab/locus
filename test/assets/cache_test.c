/* cache_test.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct image_buf cache_encode_solid(
        uint32_t w, uint32_t h, struct rgba c, enum image_format fmt)
{
    locus_cleanup(image_free) struct image img = image_new(w, h);
    for (size_t i = 0; i < (size_t) w * h; ++i) img.px[i] = c;
    return image_encode(&img, (struct image_opts) { .format = fmt, .lossless = true });
}

static void cache_write_img_file(
        struct test_loc loc, struct str base, const char *rel, const struct image_buf *img)
{
    locus_cleanup(strbuf_free) struct strbuf p = {0};
    path_join(&p, base, make_str_cstr(rel));
    require(dir_create_all(path_parent(strbuf_str(&p))));
    test_write_file(loc, strbuf_cstr(&p), img->data, img->len);
}

static void cache_sleep_ms(unsigned ms)
{
    sys_sleep_until(sys_now() + (uint64_t) ms * sys_msec);
}

static void cache_db_cleanup(struct assets_db **db)
{
    if (*db) assets_db_free(*db);
    *db = nullptr;
}

enum cache_wait_mode : uint8_t
{
    wait_mode_thumb = 0,
    wait_mode_preview,
    wait_mode_canvas,
};

static struct assets_tex cache_wait_mode(
        struct assets_db *db, asset_id id, enum cache_wait_mode mode, uint32_t vgen)
{
    struct assets_tex tex = {0};
    for (int i = 0; i < 1000; ++i) {
        (void) assets_db_poll(db);
        switch (mode) {
        case wait_mode_thumb:   tex = assets_db_thumb_get(db, id, vgen); break;
        case wait_mode_preview: tex = assets_db_preview_get(db, id); break;
        case wait_mode_canvas:  tex = assets_db_tex_get(db, id); break;
        }
        if (!tex.pending) return tex;
        cache_sleep_ms(2U);
    }
    return tex;
}

static struct assets_tex cache_wait_tex(
        struct assets_db *db, asset_id id, bool is_preview, uint32_t vgen)
{
    return cache_wait_mode(db, id, is_preview ? wait_mode_preview : wait_mode_thumb, vgen);
}

static struct assets_tex cache_wait_canvas(struct assets_db *db, asset_id id)
{
    return cache_wait_mode(db, id, wait_mode_canvas, 0U);
}


// -----------------------------------------------------------------------------
// tests: db lifecycle, persistence, & sync thumb cache
// -----------------------------------------------------------------------------

static void t_cache_db_lifecycle_and_persist(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_cache_db_XXXXXX");
    require(dir.ok);

    locus_cleanup(strbuf_free) struct strbuf cfg_path = {0};
    locus_cleanup(strbuf_free) struct strbuf cache_dir = {0};
    locus_cleanup(strbuf_free) struct strbuf root_dir = {0};
    path_join(&cfg_path, make_str_cstr(dir.path), str_lit("assets.cfg"));
    path_join(&cache_dir, make_str_cstr(dir.path), str_lit("cache"));
    path_join(&root_dir, make_str_cstr(dir.path), str_lit("library"));
    require(dir_create_all(strbuf_str(&root_dir)));

    locus_cleanup(image_buf_free) struct image_buf png16 =
            cache_encode_solid(16, 16, make_rgba(200, 80, 40, 255), image_format_png);
    require(png16.data);

    static const char pjson[] =
        "{ \"id\": \"core_pck\", \"name\": \"Core Pack\", \"author\": \"Mapper\", \"version\": \"1.0\","
        "  \"custom_color_overrides\": { \"enabled\": true, \"min_redness\": 0.25 } }";
    static const char ptags[] =
        "{ \"tags\": { \"Masonry\": [ \"textures/walls/stone_wall.png\" ] } }";
    const struct pck_test_item pitems[] = {
        { "res://pack.json", pjson, sizeof(pjson) - 1U },
        { "res://data/default.dungeondraft_tags", ptags, sizeof(ptags) - 1U },
        { "res://textures/walls/stone_wall.png", png16.data, png16.len },
        { "res://textures/walls/stone_wall_end.png", png16.data, png16.len },
    };

    locus_cleanup(strbuf_free) struct strbuf pck_path = {0};
    path_join(&pck_path, strbuf_str(&root_dir), str_lit("core.dungeondraft_pack"));
    pck_test_write_v1(test_loc_here(), strbuf_cstr(&pck_path), pitems, array_len(pitems));
    cache_write_img_file(test_loc_here(), strbuf_str(&root_dir), "props/table.png", &png16);

    struct assets_db_opts opts = {
        .cfg_path = strbuf_str(&cfg_path),
        .cache_dir = strbuf_str(&cache_dir),
        .no_default_root = true,
    };
    locus_cleanup(cache_db_cleanup) struct assets_db *db = assets_db_alloc(opts);
    require_not_null(db);
    uint32_t gen0 = assets_db_gen(db);

    require(assets_db_add_root(db, strbuf_str(&root_dir), asset_kind_object));
    expect_gt(assets_db_gen(db), gen0);
    expect(file_exists(strbuf_str(&cfg_path)));
    expect_eq(assets_db_cfg(db)->roots.len, 1U);
    struct str rid = strbuf_str(&assets_db_cfg(db)->roots.v[0].id);
    expect(assets_db_set_root_kind(db, rid, asset_kind_floor));
    expect_eq(assets_db_cfg(db)->roots.v[0].default_kind, asset_kind_floor);

    require(assets_db_scan_sync(db));
    struct assets_progress prog = assets_db_progress(db);
    expect_eq(prog.state, assets_scan_idle);
    expect_eq(prog.packs_error, 0U);
    expect_eq(assets_db_pack_count(db), 2U);
    expect_ge(assets_db_tag_count(db), 2U);

    locus_cleanup(assets_query_res_free) struct assets_query_res res = {0};
    assets_query(db, (struct assets_query_opts) {0}, &res);
    expect_eq(assets_db_result_count(&res), 2U);
    assets_query(db, (struct assets_query_opts) { .include_wall_ends = true }, &res);
    expect_eq(assets_db_result_count(&res), 3U);

    asset_id wall_id = assets_uri_id(str_lit("dd:core_pck/textures/walls/stone_wall.png"));
    asset_id end_id = assets_uri_id(str_lit("dd:core_pck/textures/walls/stone_wall_end.png"));
    struct assets_info info = {0};
    require(assets_db_info(db, wall_id, &info));
    expect(str_eq(info.name, str_lit("stone_wall")));
    expect(str_eq(info.pack.id, str_lit("core_pck")));
    expect(str_eq(info.pack.author, str_lit("Mapper")));
    expect_eq(info.w, 16U);
    expect_eq(info.h, 16U);
    expect(info.color_override.enabled);
    expect_near(info.color_override.min_redness, 0.25f, 1e-4f);

    struct assets_link links[4] = {0};
    expect_eq(assets_db_links(db, wall_id, links, array_len(links)), 1U);
    expect_eq(links[0].target, end_id);
    expect_eq(links[0].kind, asset_link_wall_end);

    expect(assets_db_toggle_favorite(db, wall_id));
    require(assets_db_info(db, wall_id, &info));
    expect(info.favorite);

    const struct str utags[] = { str_lit("masonry"), str_lit("custom_tag") };
    require(assets_db_set_user_tags(db, wall_id, utags, array_len(utags)));
    struct str out_tags[4] = {0};
    bool is_user[4] = {0};
    size_t ntags = assets_db_asset_tags(db, wall_id, out_tags, array_len(out_tags), is_user);
    expect_eq(ntags, 2U); // "masonry" deduplicated against catalog tag
    expect(str_eq_ci(out_tags[0], str_lit("masonry")));
    expect(!is_user[0]);
    expect(str_eq_ci(out_tags[1], str_lit("custom_tag")));
    expect(is_user[1]);

    assets_db_set_tile_size(db, 96);
    require(assets_db_set_pack_disabled(db, str_lit("core_pck"), true));
    assets_query(db, (struct assets_query_opts) {0}, &res);
    expect_eq(assets_db_result_count(&res), 1U); // only loose table.png active

    // Reopen fresh DB from persisted cfg + zero-copy assets.idx without rescanning.
    assets_db_free(db);
    db = nullptr;

    locus_cleanup(cache_db_cleanup) struct assets_db *db2 = assets_db_alloc(opts);
    require_not_null(db2);
    expect_eq(assets_db_cfg(db2)->tile_size, 96);
    expect_eq(assets_db_pack_count(db2), 2U);
    require(assets_db_info(db2, wall_id, &info));
    expect(info.favorite);
    expect_eq(assets_db_asset_tags(db2, wall_id, out_tags, array_len(out_tags), is_user), 2U);

    struct assets_pack_info pinfo = {0};
    bool found_core = false;
    for (size_t i = 0; i < assets_db_pack_count(db2); ++i) {
        require(assets_db_pack_at(db2, i, &pinfo));
        if (str_eq(pinfo.pack_id, str_lit("core_pck"))) {
            found_core = true;
            expect(pinfo.disabled);
        }
    }
    expect(found_core);

    assets_query(db2, (struct assets_query_opts) {0}, &res);
    expect_eq(assets_db_result_count(&res), 1U);

    struct str rid2 = strbuf_str(&assets_db_cfg(db2)->roots.v[0].id);
    expect(assets_db_remove_root(db2, rid2));
    expect(!assets_db_remove_root(db2, str_lit("nonexistent")));
}

static void t_cache_thumb_sync_and_webp_cache(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_cache_sync_XXXXXX");
    require(dir.ok);

    locus_cleanup(strbuf_free) struct strbuf cache_dir = {0};
    locus_cleanup(strbuf_free) struct strbuf root_dir = {0};
    path_join(&cache_dir, make_str_cstr(dir.path), str_lit("cache"));
    path_join(&root_dir, make_str_cstr(dir.path), str_lit("assets"));
    require(dir_create_all(strbuf_str(&root_dir)));

    locus_cleanup(image_buf_free) struct image_buf big =
            cache_encode_solid(256, 128, make_rgba(40, 140, 220, 255), image_format_png);
    locus_cleanup(image_buf_free) struct image_buf small =
            cache_encode_solid(32, 24, make_rgba(220, 180, 60, 255), image_format_png);
    locus_cleanup(image_buf_free) struct image_buf pck_img =
            cache_encode_solid(160, 80, make_rgba(80, 200, 90, 255), image_format_png);
    require(big.data && small.data && pck_img.data);

    cache_write_img_file(test_loc_here(), strbuf_str(&root_dir), "big.png", &big);
    cache_write_img_file(test_loc_here(), strbuf_str(&root_dir), "small.png", &small);

    static const char pjson[] = "{ \"id\": \"thumb_pck\" }";
    const struct pck_test_item pitems[] = {
        { "res://pack.json", pjson, sizeof(pjson) - 1U },
        { "res://textures/objects/packed.png", pck_img.data, pck_img.len },
    };
    locus_cleanup(strbuf_free) struct strbuf pck_path = {0};
    path_join(&pck_path, strbuf_str(&root_dir), str_lit("thumb.dungeondraft_pack"));
    pck_test_write_v1(test_loc_here(), strbuf_cstr(&pck_path), pitems, array_len(pitems));

    locus_cleanup(cache_db_cleanup) struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cache_dir = strbuf_str(&cache_dir),
        .no_default_root = true,
    });
    require_not_null(db);
    require(assets_db_add_root(db, strbuf_str(&root_dir), asset_kind_object));
    require(assets_db_scan_sync(db));

    struct str rid = strbuf_str(&assets_db_cfg(db)->roots.v[0].id);
    locus_cleanup(strbuf_free) struct strbuf big_uri = {0};
    locus_cleanup(strbuf_free) struct strbuf small_uri = {0};
    strbuf_setf(&big_uri, "fs:%.*s/big.png", str_fmt(rid));
    strbuf_setf(&small_uri, "fs:%.*s/small.png", str_fmt(rid));
    asset_id big_id = assets_uri_id(strbuf_str(&big_uri));
    asset_id small_id = assets_uri_id(strbuf_str(&small_uri));
    asset_id pck_id = assets_uri_id(str_lit("dd:thumb_pck/textures/objects/packed.png"));

    locus_cleanup(image_free) struct image img = {0};
    require(assets_db_decode_thumb_sync(db, big_id, &img));
    expect_eq(img.w, 128U);
    expect_eq(img.h, 64U);
    image_free(&img);

    char webp_rel[64] = {0};
    snprintf(webp_rel, sizeof(webp_rel), "thumbs/%02x/%016llx.webp",
            (unsigned) ((big_id >> 56) & 0xFFU), (unsigned long long) big_id);
    locus_cleanup(strbuf_free) struct strbuf webp_path = {0};
    path_join(&webp_path, strbuf_str(&cache_dir), make_str_cstr(webp_rel));
    expect(file_exists(strbuf_str(&webp_path)));

    // Small images keep native dimensions (no upscaling).
    require(assets_db_decode_thumb_sync(db, small_id, &img));
    expect_eq(img.w, 32U);
    expect_eq(img.h, 24U);
    image_free(&img);

    // PCK entry decodes and downscales cleanly.
    require(assets_db_decode_thumb_sync(db, pck_id, &img));
    expect_eq(img.w, 128U);
    expect_eq(img.h, 64U);
    image_free(&img);

    // Corrupt original source file; cache hit still serves sharded WebP without error.
    locus_cleanup(strbuf_free) struct strbuf big_path = {0};
    path_join(&big_path, strbuf_str(&root_dir), str_lit("big.png"));
    test_write_file(test_loc_here(), strbuf_cstr(&big_path), "GARBAGE", 7U);
    require(assets_db_decode_thumb_sync(db, big_id, &img));
    expect_eq(img.w, 128U);
    expect_eq(img.h, 64U);
    image_free(&img);

    expect(!assets_db_decode_thumb_sync(db, 123456789ULL, &img));
    expect(image_is_nil(img));

    // Wide wall/path strips decode up to 512x128 while wall_end companions stay 128x128,
    // and stale <=128px wall disk thumbs auto-upgrade seamlessly.
    locus_cleanup(image_buf_free) struct image_buf wide_wall =
            cache_encode_solid(1024, 128, make_rgba(160, 120, 90, 255), image_format_png);
    locus_cleanup(image_buf_free) struct image_buf wall_cap =
            cache_encode_solid(256, 256, make_rgba(90, 70, 50, 255), image_format_png);
    locus_cleanup(image_buf_free) struct image_buf stale_webp =
            cache_encode_solid(128, 16, make_rgba(200, 50, 50, 255), image_format_webp);
    require(wide_wall.data && wall_cap.data && stale_webp.data);

    locus_cleanup(strbuf_free) struct strbuf walls_dir = {0};
    path_join(&walls_dir, strbuf_str(&root_dir), str_lit("textures/walls"));
    require(dir_create_all(strbuf_str(&walls_dir)));
    cache_write_img_file(test_loc_here(), strbuf_str(&walls_dir), "brick_wall.png", &wide_wall);
    cache_write_img_file(test_loc_here(), strbuf_str(&walls_dir), "brick_wall_end.png", &wall_cap);
    require(assets_db_scan_sync(db));

    locus_cleanup(strbuf_free) struct strbuf wall_uri = {0};
    locus_cleanup(strbuf_free) struct strbuf cap_uri = {0};
    strbuf_setf(&wall_uri, "fs:%.*s/textures/walls/brick_wall.png", str_fmt(rid));
    strbuf_setf(&cap_uri, "fs:%.*s/textures/walls/brick_wall_end.png", str_fmt(rid));
    asset_id wall_id = assets_uri_id(strbuf_str(&wall_uri));
    asset_id cap_id = assets_uri_id(strbuf_str(&cap_uri));

    // Seed a stale 128x16 WebP on disk -> must auto-upgrade to 512x64 and rewrite disk cache.
    char wall_webp_rel[64] = {0};
    snprintf(wall_webp_rel, sizeof(wall_webp_rel), "thumbs/%02x/%016llx.webp",
            (unsigned) ((wall_id >> 56) & 0xFFU), (unsigned long long) wall_id);
    locus_cleanup(strbuf_free) struct strbuf wall_webp_path = {0};
    path_join(&wall_webp_path, strbuf_str(&cache_dir), make_str_cstr(wall_webp_rel));
    require(dir_create_all(path_parent(strbuf_str(&wall_webp_path))));
    test_write_file(test_loc_here(), strbuf_cstr(&wall_webp_path),
            (const char *) stale_webp.data, stale_webp.len);

    require(assets_db_decode_thumb_sync(db, wall_id, &img));
    expect_eq(img.w, 512U);
    expect_eq(img.h, 64U);
    image_free(&img);

    locus_cleanup(image_free) struct image on_disk = image_load(strbuf_str(&wall_webp_path));
    expect_eq(on_disk.w, 512U);
    expect_eq(on_disk.h, 64U);

    // Wall end cap keeps 128x128 cap.
    require(assets_db_decode_thumb_sync(db, cap_id, &img));
    expect_eq(img.w, 128U);
    expect_eq(img.h, 128U);
    image_free(&img);

    // If source is corrupt while a stale thumb exists on disk, gracefully serve the fallback.
    test_write_file(test_loc_here(), strbuf_cstr(&wall_webp_path),
            (const char *) stale_webp.data, stale_webp.len);
    locus_cleanup(strbuf_free) struct strbuf wall_src_path = {0};
    path_join(&wall_src_path, strbuf_str(&walls_dir), str_lit("brick_wall.png"));
    test_write_file(test_loc_here(), strbuf_cstr(&wall_src_path), "GARBAGE", 7U);
    require(assets_db_decode_thumb_sync(db, wall_id, &img));
    expect_eq(img.w, 128U);
    expect_eq(img.h, 16U);
    image_free(&img);
}


// -----------------------------------------------------------------------------
// tests: async scan, preview cap, GPU LRU eviction, & headless GL
// -----------------------------------------------------------------------------

static void t_cache_async_scan_preview_and_lru(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_cache_async_XXXXXX");
    require(dir.ok);

    locus_cleanup(strbuf_free) struct strbuf cache_dir = {0};
    locus_cleanup(strbuf_free) struct strbuf root_dir = {0};
    path_join(&cache_dir, make_str_cstr(dir.path), str_lit("cache"));
    path_join(&root_dir, make_str_cstr(dir.path), str_lit("assets"));
    require(dir_create_all(strbuf_str(&root_dir)));

    locus_cleanup(image_buf_free) struct image_buf img64 =
            cache_encode_solid(64, 64, make_rgba(120, 160, 200, 255), image_format_png);
    locus_cleanup(image_buf_free) struct image_buf huge =
            cache_encode_solid(2048, 1024, make_rgba(200, 100, 50, 255), image_format_png);
    require(img64.data && huge.data);

    const char *names[4] = { "a0.png", "a1.png", "a2.png", "huge.png" };
    cache_write_img_file(test_loc_here(), strbuf_str(&root_dir), names[0], &img64);
    cache_write_img_file(test_loc_here(), strbuf_str(&root_dir), names[1], &img64);
    cache_write_img_file(test_loc_here(), strbuf_str(&root_dir), names[2], &img64);
    cache_write_img_file(test_loc_here(), strbuf_str(&root_dir), names[3], &huge);

    engine_test_init(make_rect(0, 0, 128, 128));
    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cache_dir = strbuf_str(&cache_dir),
        .no_default_root = true,
        .gpu = { .thumb_bytes = 50000U, .preview_bytes = 50000U },
    });
    require_not_null(db);
    require(assets_db_add_root(db, strbuf_str(&root_dir), asset_kind_object));

    uint32_t gen_before = assets_db_gen(db);
    assets_db_scan_async(db);
    bool swapped = false;
    for (int i = 0; i < 1000; ++i) {
        if (assets_db_poll(db)) { swapped = true; break; }
        cache_sleep_ms(2U);
    }
    expect(swapped);
    expect_gt(assets_db_gen(db), gen_before);
    expect_eq(assets_db_progress(db).state, assets_scan_idle);

    asset_id ids[4] = {0};
    struct str rid = strbuf_str(&assets_db_cfg(db)->roots.v[0].id);
    for (size_t i = 0; i < array_len(ids); ++i) {
        locus_cleanup(strbuf_free) struct strbuf u = {0};
        strbuf_setf(&u, "fs:%.*s/%s", str_fmt(rid), names[i]);
        ids[i] = assets_uri_id(strbuf_str(&u));
    }

    // Oversized 2048x1024 preview downscales to 1024x512 and never writes thumb cache.
    struct assets_tex prev = assets_db_preview_get(db, ids[3]);
    expect(prev.pending);
    expect_eq(prev.tex, 0U);
    prev = cache_wait_tex(db, ids[3], true, 0U);
    expect(!prev.pending);
    expect_eq(prev.tex, 1U);
    expect_eq(prev.w, 1024U);
    expect_eq(prev.h, 512U);

    char prev_webp_rel[64] = {0};
    snprintf(prev_webp_rel, sizeof(prev_webp_rel), "thumbs/%02x/%016llx.webp",
            (unsigned) ((ids[3] >> 56) & 0xFFU), (unsigned long long) ids[3]);
    locus_cleanup(strbuf_free) struct strbuf prev_webp = {0};
    path_join(&prev_webp, strbuf_str(&cache_dir), make_str_cstr(prev_webp_rel));
    expect(!file_exists(strbuf_str(&prev_webp)));

    // Bounded LRU eviction with thumb_bytes = 50000 (2 * 21845 = 43690) + MRU touch ordering.
    struct assets_tex t0 = cache_wait_tex(db, ids[0], false, 1U);
    struct assets_tex t1 = cache_wait_tex(db, ids[1], false, 1U);
    expect(!t0.pending && t0.tex == 1U && t0.w == 64U);
    expect(!t1.pending && t1.tex == 1U && t1.w == 64U);

    // Touch ids[0] so ids[1] becomes LRU, then load ids[2] -> evicts ids[1].
    t0 = assets_db_thumb_get(db, ids[0], 1U);
    expect(!t0.pending);
    struct assets_tex t2 = cache_wait_tex(db, ids[2], false, 1U);
    expect(!t2.pending && t2.tex == 1U);

    expect(!assets_db_thumb_get(db, ids[0], 1U).pending); // MRU survived
    expect(assets_db_thumb_get(db, ids[1], 1U).pending);  // LRU evicted

    // Wait for ids[1] reload and verify viewport progress resets to 0/0.
    t1 = cache_wait_tex(db, ids[1], false, 1U);
    expect(!t1.pending);
    struct assets_progress p = assets_db_progress(db);
    expect_eq(p.thumbs.done, 0U);
    expect_eq(p.thumbs.total, 0U);

    // Viewport generation change drops stale jobs and resets progress counter.
    // LRU currently holds [ids[1], ids[0]], so ids[2] and ids[3] are misses.
    (void) assets_db_thumb_get(db, ids[2], 10U);
    (void) assets_db_thumb_get(db, ids[3], 10U);
    expect_eq(assets_db_progress(db).thumbs.total, 2U);
    (void) assets_db_thumb_get(db, ids[1], 11U);
    expect_eq(assets_db_progress(db).thumbs.total, 0U); // ids[1] is cached, stale vgen 10 purged
    (void) assets_db_thumb_get(db, ids[2], 11U);
    expect_eq(assets_db_progress(db).thumbs.total, 1U);
    expect(!cache_wait_tex(db, ids[2], false, 11U).pending);
    expect(assets_db_thumb_get(db, ids[3], 11U).pending); // ids[3] from vgen 10 was dropped

    // Teardown with active in-flight async scan + decode jobs must join cleanly.
    assets_db_scan_async(db);
    (void) assets_db_thumb_get(db, ids[3], 2U);
    (void) assets_db_preview_get(db, ids[0]);
    assets_db_free(db);
    engine_test_close();
}

static void t_cache_headless_gl_eviction(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_cache_gl_XXXXXX");
    require(dir.ok);

    locus_cleanup(strbuf_free) struct strbuf root_dir = {0};
    path_join(&root_dir, make_str_cstr(dir.path), str_lit("assets"));
    require(dir_create_all(strbuf_str(&root_dir)));

    locus_cleanup(image_buf_free) struct image_buf img16 =
            cache_encode_solid(16, 16, make_rgba(90, 200, 140, 255), image_format_png);
    require(img16.data);

    const char *names[3] = { "g0.png", "g1.png", "g2.png" };
    for (size_t i = 0; i < array_len(names); ++i)
        cache_write_img_file(test_loc_here(), strbuf_str(&root_dir), names[i], &img16);

    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
        .no_msaa = true,
    })));

    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .no_default_root = true,
        .gpu = { .thumb_bytes = 3000U },
    });
    require_not_null(db);
    require(assets_db_add_root(db, strbuf_str(&root_dir), asset_kind_object));
    require(assets_db_scan_sync(db));

    asset_id ids[3] = {0};
    struct str rid = strbuf_str(&assets_db_cfg(db)->roots.v[0].id);
    for (size_t i = 0; i < array_len(ids); ++i) {
        locus_cleanup(strbuf_free) struct strbuf u = {0};
        strbuf_setf(&u, "fs:%.*s/%s", str_fmt(rid), names[i]);
        ids[i] = assets_uri_id(strbuf_str(&u));
    }

    uint64_t tgen0 = assets_db_tex_gen(db);
    struct assets_tex t0 = cache_wait_tex(db, ids[0], false, 1U);
    uint64_t tgen1 = assets_db_tex_gen(db);
    expect_gt(tgen1, tgen0);
    struct assets_tex t1 = cache_wait_tex(db, ids[1], false, 1U);
    uint64_t tgen2 = assets_db_tex_gen(db);
    expect_gt(tgen2, tgen1);
    expect(!t0.pending && t0.tex != 0U);
    expect(!t1.pending && t1.tex != 0U);
    expect(glIsTexture(t0.tex) == GL_TRUE);
    expect(glIsTexture(t1.tex) == GL_TRUE);

    // Put + evict_tail on ids[2] advances tex_gen cleanly (put and eviction both bump tex_gen).
    struct assets_tex t2 = cache_wait_tex(db, ids[2], false, 1U);
    uint64_t tgen3 = assets_db_tex_gen(db);
    expect_gt(tgen3, tgen2 + 1U);
    expect(!t2.pending && t2.tex != 0U);
    expect(glIsTexture(t2.tex) == GL_TRUE);
    expect(glIsTexture(t0.tex) == GL_FALSE); // Evicted LRU GL texture deleted
    expect(glIsTexture(t1.tex) == GL_TRUE);

    // Thumb cache clear / LRU free also bumps tex_gen.
    expect(assets_db_thumb_cache_clear(db));
    expect_gt(assets_db_tex_gen(db), tgen3);

    assets_db_free(db);
    expect(glIsTexture(t1.tex) == GL_FALSE);
    expect(glIsTexture(t2.tex) == GL_FALSE);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_cache_failed_decode_no_spin_and_rescan_reset(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_cache_fail_XXXXXX");
    require(dir.ok);

    locus_cleanup(strbuf_free) struct strbuf root_dir = {0};
    path_join(&root_dir, make_str_cstr(dir.path), str_lit("assets"));
    require(dir_create_all(strbuf_str(&root_dir)));

    locus_cleanup(strbuf_free) struct strbuf bad_path = {0};
    path_join(&bad_path, strbuf_str(&root_dir), str_lit("broken.png"));
    test_write_file(test_loc_here(), strbuf_cstr(&bad_path), "NOT_A_VALID_PNG", 15U);

    engine_test_init(make_rect(0, 0, 128, 128));
    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .no_default_root = true,
    });
    require_not_null(db);
    require(assets_db_add_root(db, strbuf_str(&root_dir), asset_kind_object));
    require(assets_db_scan_sync(db));

    struct str rid = strbuf_str(&assets_db_cfg(db)->roots.v[0].id);
    locus_cleanup(strbuf_free) struct strbuf uri = {0};
    strbuf_setf(&uri, "fs:%.*s/broken.png", str_fmt(rid));
    asset_id bad_id = assets_uri_id(strbuf_str(&uri));

    // First request enqueues decode; worker fails and marks thumb failed.
    struct assets_tex t = assets_db_thumb_get(db, bad_id, 1U);
    expect(t.pending);
    expect_eq(t.tex, 0U);
    t = cache_wait_tex(db, bad_id, false, 1U);
    expect(!t.pending);
    expect_eq(t.tex, 0U);

    // Subsequent calls (even on a new viewport_gen) must not re-enqueue or spin.
    t = assets_db_thumb_get(db, bad_id, 1U);
    expect(!t.pending);
    expect_eq(t.tex, 0U);
    t = assets_db_thumb_get(db, bad_id, 2U);
    expect(!t.pending);
    expect_eq(t.tex, 0U);
    expect_eq(assets_db_progress(db).thumbs.total, 0U);

    // Preview & canvas decodes likewise settle to failed and do not re-enqueue.
    struct assets_tex p = assets_db_preview_get(db, bad_id);
    expect(p.pending);
    p = cache_wait_tex(db, bad_id, true, 0U);
    expect(!p.pending);
    expect_eq(p.tex, 0U);
    p = assets_db_preview_get(db, bad_id);
    expect(!p.pending);
    expect_eq(p.tex, 0U);

    struct assets_tex c = assets_db_tex_get(db, bad_id);
    expect(c.pending);
    c = cache_wait_canvas(db, bad_id);
    expect(!c.pending);
    expect_eq(c.tex, 0U);
    c = assets_db_tex_get(db, bad_id);
    expect(!c.pending);
    expect_eq(c.tex, 0U);

    // assets_db_tex_get(nil) cleanly returns empty non-pending tex.
    struct assets_tex nil_tex = assets_db_tex_get(db, asset_id_nil);
    expect(!nil_tex.pending);
    expect_eq(nil_tex.tex, 0U);

    // Repair the file and rescan: failed state resets so thumb, preview & canvas succeed.
    locus_cleanup(image_buf_free) struct image_buf good =
            cache_encode_solid(32, 32, make_rgba(60, 180, 90, 255), image_format_png);
    require(good.data);
    test_write_file(test_loc_here(), strbuf_cstr(&bad_path), good.data, good.len);
    require(assets_db_scan_sync(db));

    t = assets_db_thumb_get(db, bad_id, 3U);
    expect(t.pending);
    t = cache_wait_tex(db, bad_id, false, 3U);
    expect(!t.pending);
    expect_eq(t.tex, 1U);
    expect_eq(t.w, 32U);
    expect_eq(t.h, 32U);

    p = assets_db_preview_get(db, bad_id);
    expect(p.pending);
    p = cache_wait_tex(db, bad_id, true, 0U);
    expect(!p.pending);
    expect_eq(p.tex, 1U);
    expect_eq(p.w, 32U);
    expect_eq(p.h, 32U);

    c = assets_db_tex_get(db, bad_id);
    expect(c.pending);
    c = cache_wait_canvas(db, bad_id);
    expect(!c.pending);
    expect_eq(c.tex, 1U);
    expect_eq(c.w, 32U);
    expect_eq(c.h, 32U);

    assets_db_free(db);
    engine_test_close();
}

static void t_cache_stats_clear_and_pack_root_kind(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_cache_clr_XXXXXX");
    require(dir.ok);

    locus_cleanup(strbuf_free) struct strbuf root_dir = {0};
    locus_cleanup(strbuf_free) struct strbuf cache_dir = {0};
    locus_cleanup(strbuf_free) struct strbuf cfg_path = {0};
    path_join(&root_dir, make_str_cstr(dir.path), str_lit("assets"));
    path_join(&cache_dir, make_str_cstr(dir.path), str_lit("cache"));
    path_join(&cfg_path, make_str_cstr(dir.path), str_lit("assets.cfg"));
    require(dir_create_all(strbuf_str(&root_dir)));

    locus_cleanup(image_buf_free) struct image_buf png =
            cache_encode_solid(32, 32, make_rgba(90, 140, 220, 255), image_format_png);
    require(png.data);

    locus_cleanup(strbuf_free) struct strbuf img1 = {0};
    locus_cleanup(strbuf_free) struct strbuf img2 = {0};
    path_join(&img1, strbuf_str(&root_dir), str_lit("one.png"));
    path_join(&img2, strbuf_str(&root_dir), str_lit("two.png"));
    test_write_file(test_loc_here(), strbuf_cstr(&img1), png.data, png.len);
    test_write_file(test_loc_here(), strbuf_cstr(&img2), png.data, png.len);

    engine_test_init(make_rect(0, 0, 128, 128));
    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = strbuf_str(&cfg_path),
        .cache_dir = strbuf_str(&cache_dir),
        .no_default_root = true,
    });
    require_not_null(db);

    // Pack root kind (asset_kind_nil) is preserved by add/set_root_kind.
    require(assets_db_add_root(db, strbuf_str(&root_dir), asset_kind_nil));
    require(expect_eq(assets_db_cfg(db)->roots.len, 1U));
    expect_eq(assets_db_cfg(db)->roots.v[0].default_kind, asset_kind_nil);
    struct str rid = strbuf_str(&assets_db_cfg(db)->roots.v[0].id);
    require(assets_db_set_root_kind(db, rid, asset_kind_floor));
    expect_eq(assets_db_cfg(db)->roots.v[0].default_kind, asset_kind_floor);
    require(assets_db_set_root_kind(db, rid, asset_kind_nil));
    expect_eq(assets_db_cfg(db)->roots.v[0].default_kind, asset_kind_nil);

    require(assets_db_scan_sync(db));

    locus_cleanup(strbuf_free) struct strbuf idx_path = {0};
    path_join(&idx_path, strbuf_str(&cache_dir), str_lit("assets.idx"));
    require(file_exists(strbuf_str(&idx_path)));

    struct assets_cache_stats st = assets_db_thumb_cache_stats(db);
    expect_eq(st.files, 0U);
    expect_eq(st.bytes, 0ULL);

    // Decode two thumbnails via async worker -> populates both disk cache and GPU LRU.
    locus_cleanup(strbuf_free) struct strbuf u1 = {0};
    locus_cleanup(strbuf_free) struct strbuf u2 = {0};
    strbuf_setf(&u1, "fs:%.*s/one.png", str_fmt(rid));
    strbuf_setf(&u2, "fs:%.*s/two.png", str_fmt(rid));
    asset_id id1 = assets_uri_id(strbuf_str(&u1));
    asset_id id2 = assets_uri_id(strbuf_str(&u2));

    struct assets_tex t1 = cache_wait_tex(db, id1, false, 1U);
    struct assets_tex t2 = cache_wait_tex(db, id2, false, 1U);
    expect_eq(t1.tex, 1U);
    expect_eq(t2.tex, 1U);

    st = assets_db_thumb_cache_stats(db);
    expect_eq(st.files, 2U);
    expect_gt(st.bytes, 0ULL);

    // Clearing cache removes all disk thumbnails and GPU LRU entries while keeping assets.idx.
    expect(assets_db_thumb_cache_clear(db));
    expect(file_exists(strbuf_str(&idx_path)));

    st = assets_db_thumb_cache_stats(db);
    expect_eq(st.files, 0U);
    expect_eq(st.bytes, 0ULL);

    // Next thumb fetch misses GPU LRU (pending == true) and regenerates disk cache cleanly.
    t1 = assets_db_thumb_get(db, id1, 2U);
    expect(t1.pending);
    expect_eq(t1.tex, 0U);
    t1 = cache_wait_tex(db, id1, false, 2U);
    expect_eq(t1.tex, 1U);

    st = assets_db_thumb_cache_stats(db);
    expect_eq(st.files, 1U);
    expect_gt(st.bytes, 0ULL);

    assets_db_free(db);
    engine_test_close();
}

static void t_cache_viewport_gen_progress_stress(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_cache_vgen_XXXXXX");
    require(dir.ok);

    engine_test_init(make_rect(0, 0, 640, 480));
    locus_cleanup(strbuf_free) struct strbuf root_dir = {0};
    locus_cleanup(strbuf_free) struct strbuf cache_dir = {0};
    locus_cleanup(strbuf_free) struct strbuf cfg_path = {0};
    path_join(&root_dir, make_str_cstr(dir.path), str_lit("root"));
    path_join(&cache_dir, make_str_cstr(dir.path), str_lit("cache"));
    path_join(&cfg_path, make_str_cstr(dir.path), str_lit("assets.cfg"));
    require(dir_create_all(strbuf_str(&root_dir)));

    constexpr size_t n_imgs = 12;
    locus_cleanup(image_buf_free) struct image_buf png =
        cache_encode_solid(128, 128, make_rgba(80, 140, 200, 255), image_format_png);
    require(png.data && png.len);

    asset_id ids[n_imgs] = {0};
    for (size_t i = 0; i < n_imgs; ++i) {
        char fname[32] = {0};
        snprintf(fname, sizeof(fname), "tile_%02zu.png", i);
        locus_cleanup(strbuf_free) struct strbuf p = {0};
        path_join(&p, strbuf_str(&root_dir), make_str_cstr(fname));
        test_write_file(test_loc_here(), strbuf_cstr(&p), png.data, png.len);
    }

    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = strbuf_str(&cfg_path),
        .cache_dir = strbuf_str(&cache_dir),
        .default_root = strbuf_str(&root_dir),
        .no_default_root = false,
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));

    locus_cleanup(assets_query_res_free) struct assets_query_res qr = {0};
    assets_query(db, (struct assets_query_opts) {0}, &qr);
    require(expect_eq(assets_db_result_count(&qr), n_imgs));
    for (size_t i = 0; i < n_imgs; ++i)
        ids[i] = assets_db_result_id(&qr, i);

    // Rapidly advance viewport_gen across overlapping decode batches interleaved
    // with viewport_gen == 0U background thumb requests (e.g. Select tree / slots).
    for (uint32_t vgen = 1U; vgen <= 6U; ++vgen) {
        (void) assets_db_thumb_get(db, ids[0], 0U);
        for (size_t i = 0; i < n_imgs; ++i)
            (void) assets_db_thumb_get(db, ids[i], vgen);
        struct assets_progress pr = assets_db_progress(db);
        expect_le(pr.thumbs.done, pr.thumbs.total);
        (void) assets_db_poll(db);
    }

    // Drain final generation (vgen = 6) and confirm progress stays bounded and resets to 0/0.
    for (int iter = 0; iter < 1000; ++iter) {
        (void) assets_db_poll(db);
        struct assets_progress pr = assets_db_progress(db);
        expect_le(pr.thumbs.done, pr.thumbs.total);
        bool all_ready = true;
        for (size_t i = 0; i < n_imgs; ++i) {
            struct assets_tex t = assets_db_thumb_get(db, ids[i], 6U);
            if (!t.tex) all_ready = false;
        }
        if (all_ready && pr.thumbs.total == 0U && pr.thumbs.done == 0U) break;
        struct timespec ts = { .tv_nsec = 2000000L };
        nanosleep(&ts, nullptr);
    }

    struct assets_progress fin = assets_db_progress(db);
    expect_eq(fin.thumbs.done, 0U);
    expect_eq(fin.thumbs.total, 0U);
    expect_ne(assets_db_thumb_get(db, ids[0], 0U).tex, 0U);

    assets_db_free(db);
    engine_test_close();
}


static void t_cache_canvas_tex_and_fallback(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_cache_cnv_XXXXXX");
    require(dir.ok);

    locus_cleanup(strbuf_free) struct strbuf cache_dir = {0};
    locus_cleanup(strbuf_free) struct strbuf root_dir = {0};
    path_join(&cache_dir, make_str_cstr(dir.path), str_lit("cache"));
    path_join(&root_dir, make_str_cstr(dir.path), str_lit("assets"));
    require(dir_create_all(strbuf_str(&root_dir)));

    locus_cleanup(image_buf_free) struct image_buf strip =
            cache_encode_solid(2048, 128, make_rgba(120, 140, 160, 255), image_format_png);
    locus_cleanup(image_buf_free) struct image_buf over =
            cache_encode_solid(4200, 64, make_rgba(180, 90, 50, 255), image_format_png);
    locus_cleanup(image_buf_free) struct image_buf small =
            cache_encode_solid(256, 256, make_rgba(50, 160, 90, 255), image_format_png);
    require(strip.data && over.data && small.data);

    cache_write_img_file(test_loc_here(), strbuf_str(&root_dir), "strip.png", &strip);
    cache_write_img_file(test_loc_here(), strbuf_str(&root_dir), "over.png", &over);
    cache_write_img_file(test_loc_here(), strbuf_str(&root_dir), "small.png", &small);

    engine_test_init(make_rect(0, 0, 128, 128));
    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cache_dir = strbuf_str(&cache_dir),
        .no_default_root = true,
        .gpu = {
            .thumb_bytes = 100000U,
            .preview_bytes = 100000U,
            .canvas_bytes = 4000000U,
        },
    });
    require_not_null(db);
    require(assets_db_add_root(db, strbuf_str(&root_dir), asset_kind_wall));
    require(assets_db_scan_sync(db));

    struct str rid = strbuf_str(&assets_db_cfg(db)->roots.v[0].id);
    const char *names[3] = { "strip.png", "over.png", "small.png" };
    asset_id ids[3] = {0};
    for (size_t i = 0; i < array_len(ids); ++i) {
        locus_cleanup(strbuf_free) struct strbuf u = {0};
        strbuf_setf(&u, "fs:%.*s/%s", str_fmt(rid), names[i]);
        ids[i] = assets_uri_id(strbuf_str(&u));
    }

    // Pre-warm thumb for strip.png (512x32), then request canvas tex -> returns thumb with pending=true.
    struct assets_tex th = cache_wait_tex(db, ids[0], false, 5U);
    require(!th.pending && th.tex == 1U && th.w == 512U && th.h == 32U);

    // Secondary UI callers passing viewport_gen == 0 must NOT reset main_viewport_gen
    // (currently 5) or cancel in-flight main-browser thumb jobs.
    (void) assets_db_thumb_get(db, ids[1], 5U);
    expect_eq(assets_db_progress(db).thumbs.total, 1U);
    (void) assets_db_thumb_get(db, ids[2], 0U);
    expect_eq(assets_db_progress(db).thumbs.total, 1U);
    struct assets_tex th1 = cache_wait_tex(db, ids[1], false, 5U);
    expect(!th1.pending && th1.tex == 1U);
    struct assets_tex th2 = cache_wait_tex(db, ids[2], false, 0U);
    expect(!th2.pending && th2.tex == 1U);
    // Re-warm ids[0] since thumb_bytes = 100000 evicted it when ids[1] loaded.
    th = cache_wait_tex(db, ids[0], false, 5U);
    require(!th.pending && th.tex == 1U && th.w == 512U && th.h == 32U);

    struct assets_tex c0 = assets_db_tex_get(db, ids[0]);
    expect(c0.pending);
    expect_eq(c0.tex, 1U);
    expect_eq(c0.w, 512U);
    expect_eq(c0.h, 32U);
    expect_eq(assets_db_progress(db).thumbs.total, 0U); // Must not disturb viewport_gen

    // If canvas decode fails while a cached thumb exists, assets_db_tex_get settles
    // to !pending and continues returning the cached thumb without re-enqueuing.
    struct assets_tex th_small = cache_wait_tex(db, ids[2], false, 5U);
    require(!th_small.pending && th_small.tex == 1U);
    locus_cleanup(strbuf_free) struct strbuf small_path = {0};
    path_join(&small_path, strbuf_str(&root_dir), str_lit("small.png"));
    test_write_file(test_loc_here(), strbuf_cstr(&small_path), "CORRUPT", 7U);
    struct assets_tex c_fail = assets_db_tex_get(db, ids[2]);
    expect(c_fail.pending);
    expect_eq(c_fail.tex, th_small.tex);
    c_fail = cache_wait_canvas(db, ids[2]);
    expect(!c_fail.pending);
    expect_eq(c_fail.tex, th_small.tex);
    c_fail = assets_db_tex_get(db, ids[2]);
    expect(!c_fail.pending);
    expect_eq(c_fail.tex, th_small.tex);
    test_write_file(test_loc_here(), strbuf_cstr(&small_path), small.data, small.len);

    // Canvas LRU keeps native 2048x128 (<= 4096) and clamps 4200x64 -> 4096x62.
    c0 = cache_wait_canvas(db, ids[0]);
    expect(!c0.pending && c0.tex == 1U && c0.w == 2048U && c0.h == 128U);
    struct assets_tex c1 = cache_wait_canvas(db, ids[1]);
    expect(!c1.pending && c1.tex == 1U && c1.w == 4096U && c1.h == 62U);

    // Thumbs/previews LRUs remain independent of canvas LRU.
    expect(!cache_wait_tex(db, ids[2], false, 5U).pending);
    expect(!cache_wait_tex(db, ids[2], true, 0U).pending);
    expect(!assets_db_tex_get(db, ids[0]).pending);
    expect(!assets_db_tex_get(db, ids[1]).pending);

    // Thumb cache clear preserves canvas LRU entries.
    expect(assets_db_thumb_cache_clear(db));
    expect(!assets_db_tex_get(db, ids[0]).pending);
    expect(!assets_db_tex_get(db, ids[1]).pending);

    assets_db_free(db);
    engine_test_close();
}

static void t_cache_canvas_budget_eviction(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_cache_bud_XXXXXX");
    require(dir.ok);

    locus_cleanup(strbuf_free) struct strbuf root_dir = {0};
    path_join(&root_dir, make_str_cstr(dir.path), str_lit("assets"));
    require(dir_create_all(strbuf_str(&root_dir)));

    // 64x64 RGBA8 + mipmaps = (64 * 64 * 16) / 3 = 21845 bytes per texture.
    locus_cleanup(image_buf_free) struct image_buf img64 =
            cache_encode_solid(64, 64, make_rgba(80, 120, 200, 255), image_format_png);
    require(img64.data);

    const char *names[3] = { "b0.png", "b1.png", "b2.png" };
    for (size_t i = 0; i < array_len(names); ++i)
        cache_write_img_file(test_loc_here(), strbuf_str(&root_dir), names[i], &img64);

    engine_test_init(make_rect(0, 0, 128, 128));
    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .no_default_root = true,
        .gpu = {
            .canvas_bytes = 50000U, // Fits 2x 21845 = 43690, over budget on 3rd (65535).
        },
    });
    require_not_null(db);
    require(assets_db_add_root(db, strbuf_str(&root_dir), asset_kind_floor));
    require(assets_db_scan_sync(db));

    struct str rid = strbuf_str(&assets_db_cfg(db)->roots.v[0].id);
    asset_id ids[3] = {0};
    for (size_t i = 0; i < array_len(ids); ++i) {
        locus_cleanup(strbuf_free) struct strbuf u = {0};
        strbuf_setf(&u, "fs:%.*s/%s", str_fmt(rid), names[i]);
        ids[i] = assets_uri_id(strbuf_str(&u));
    }

    // Two-phase soft working-set protection:
    // Frame 1: decode & draw all 3 textures (> 50000 B budget). NONE are refused or evicted
    // during Frame 1, and frame_end() preserves 100% of Frame 1 while reporting over_budget.
    for (int i = 0; i < 1000; ++i) {
        (void) assets_db_poll(db);
        struct assets_tex t0 = assets_db_tex_get(db, ids[0]);
        struct assets_tex t1 = assets_db_tex_get(db, ids[1]);
        struct assets_tex t2 = assets_db_tex_get(db, ids[2]);
        assets_db_frame_end(db);
        if (!t0.pending && !t1.pending && !t2.pending) break;
        cache_sleep_ms(2U);
    }
    expect(!assets_db_tex_get(db, ids[0]).pending);
    expect(!assets_db_tex_get(db, ids[1]).pending);
    expect(!assets_db_tex_get(db, ids[2]).pending);
    assets_db_frame_end(db);

    struct assets_gpu_stats gst = assets_db_gpu_stats(db);
    expect_eq(gst.canvas.count, 3U);
    expect_eq(gst.canvas.used, 65535U);
    expect_eq(gst.canvas.working_set, 65535U);
    expect(gst.over_budget);
    expect(!assets_db_tex_get(db, ids[0]).pending);
    expect(!assets_db_tex_get(db, ids[1]).pending);
    expect(!assets_db_tex_get(db, ids[2]).pending);
    assets_db_frame_end(db);

    // Frame 2: pan away so only ids[2] is rendered -> frame_end() trims stale ids[0]
    // while keeping ids[1] + ids[2] (43690 <= 50000 B budget).
    expect(!assets_db_tex_get(db, ids[2]).pending);
    assets_db_frame_end(db);

    gst = assets_db_gpu_stats(db);
    expect_eq(gst.canvas.count, 2U);
    expect_eq(gst.canvas.used, 43690U);
    expect_eq(gst.canvas.working_set, 21845U);
    expect(!gst.over_budget);
    expect(!assets_db_tex_get(db, ids[2]).pending);
    expect(!assets_db_tex_get(db, ids[1]).pending);
    expect(assets_db_tex_get(db, ids[0]).pending);
    require(cache_wait_canvas(db, ids[0]).tex != 0U);

    // Raise budget to hold all 3 textures, verify all 3 hit, then shrink live.
    assets_db_set_canvas_budget(db, 70000U);
    require(!cache_wait_canvas(db, ids[2]).pending);
    expect(!assets_db_tex_get(db, ids[1]).pending);
    expect(!assets_db_tex_get(db, ids[2]).pending);
    expect(!assets_db_tex_get(db, ids[0]).pending); // Order LRU->MRU: [ids[1], ids[2], ids[0]]

    assets_db_set_canvas_budget(db, 45000U); // Immediately evicts ids[1]
    expect(assets_db_tex_get(db, ids[1]).pending);
    expect(!assets_db_tex_get(db, ids[2]).pending);
    expect(!assets_db_tex_get(db, ids[0]).pending);

    // Tiny budget <= 1 texture: single active-frame MRU texture still stays cached,
    // while explicit set_canvas_budget(1000) evicts down to 0 entries.
    expect(!cache_wait_canvas(db, ids[1]).pending); // Drain inflight ids[1] first
    assets_db_set_canvas_budget(db, 1000U);
    expect(assets_db_tex_get(db, ids[0]).pending);
    expect(!cache_wait_canvas(db, ids[0]).pending);
    expect(!assets_db_tex_get(db, ids[0]).pending); // Single oversize MRU retained
    assets_db_frame_end(db);
    expect(!cache_wait_canvas(db, ids[2]).pending);
    assets_db_frame_end(db);
    expect(assets_db_tex_get(db, ids[0]).pending);  // Stale entry evicted on frame_end

    // budget == 0 resolves Auto (512 MiB without GL); SIZE_MAX clamps to 8192 MiB.
    assets_db_set_canvas_budget(db, 0U);
    expect(assets_db_gpu_stats(db).auto_budget);
    require(!cache_wait_canvas(db, ids[0]).pending);
    require(!cache_wait_canvas(db, ids[1]).pending);
    expect(!assets_db_tex_get(db, ids[0]).pending);
    expect(!assets_db_tex_get(db, ids[1]).pending);
    expect(!assets_db_tex_get(db, ids[2]).pending);

    assets_db_set_canvas_budget(db, SIZE_MAX);
    expect(!assets_db_gpu_stats(db).auto_budget);
    expect(!assets_db_tex_get(db, ids[0]).pending);
    expect(!assets_db_tex_get(db, ids[1]).pending);
    expect(!assets_db_tex_get(db, ids[2]).pending);

    assets_db_free(db);
    engine_test_close();
}

static void t_cache_canvas_max_px_and_export_scope(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_cache_exp_XXXXXX");
    require(dir.ok);

    locus_cleanup(strbuf_free) struct strbuf root_dir = {0};
    path_join(&root_dir, make_str_cstr(dir.path), str_lit("assets"));
    require(dir_create_all(strbuf_str(&root_dir)));

    locus_cleanup(image_buf_free) struct image_buf p512 =
            cache_encode_solid(512, 512, make_rgba(80, 160, 220, 255), image_format_png);
    locus_cleanup(image_buf_free) struct image_buf p1536 =
            cache_encode_solid(1536, 1536, make_rgba(220, 140, 60, 255), image_format_png);
    locus_cleanup(image_buf_free) struct image_buf p2048 =
            cache_encode_solid(2048, 2048, make_rgba(60, 200, 90, 255), image_format_png);
    require(p512.data && p1536.data && p2048.data);

    cache_write_img_file(test_loc_here(), strbuf_str(&root_dir), "s512.png", &p512);
    cache_write_img_file(test_loc_here(), strbuf_str(&root_dir), "s1536.png", &p1536);
    cache_write_img_file(test_loc_here(), strbuf_str(&root_dir), "s2048.png", &p2048);

    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
        .no_msaa = true,
    })));

    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .no_default_root = true,
        .gpu = { .canvas_max_px = 1024U },
    });
    require_not_null(db);
    require(assets_db_add_root(db, strbuf_str(&root_dir), asset_kind_object));
    require(assets_db_scan_sync(db));

    struct str rid = strbuf_str(&assets_db_cfg(db)->roots.v[0].id);
    const char *names[3] = { "s512.png", "s1536.png", "s2048.png" };
    asset_id ids[3] = {0};
    for (size_t i = 0; i < array_len(ids); ++i) {
        locus_cleanup(strbuf_free) struct strbuf u = {0};
        strbuf_setf(&u, "fs:%.*s/%s", str_fmt(rid), names[i]);
        ids[i] = assets_uri_id(strbuf_str(&u));
    }

    // At max_px=1024: 512 is full_res; 2048 is clamped to 1024 (!full_res).
    struct assets_tex t512 = cache_wait_canvas(db, ids[0]);
    struct assets_tex t2048 = cache_wait_canvas(db, ids[2]);
    require(!t512.pending && t512.w == 512U && t512.h == 512U);
    require(!t2048.pending && t2048.w == 1024U && t2048.h == 1024U);
    expect_eq(assets_db_gpu_stats(db).canvas_max_px, 1024U);

    // Upgrade max_px 1024 -> 2048: full_res 512 survives; clamped 2048 is evicted & reloads at 2048.
    assets_db_set_gpu_policy(db, 0U, 2048U);
    expect_eq(assets_db_gpu_stats(db).canvas_max_px, 2048U);
    expect(!assets_db_tex_get(db, ids[0]).pending);
    expect(assets_db_tex_get(db, ids[2]).pending);
    t2048 = cache_wait_canvas(db, ids[2]);
    expect(!t2048.pending && t2048.w == 2048U && t2048.h == 2048U);

    // Downgrade max_px 2048 -> 1024: 512 survives; 2048 (> 1024) is evicted & reloads at 1024.
    assets_db_set_gpu_policy(db, 0U, 1024U);
    expect(!assets_db_tex_get(db, ids[0]).pending);
    expect(assets_db_tex_get(db, ids[2]).pending);
    t2048 = cache_wait_canvas(db, ids[2]);
    expect(!t2048.pending && t2048.w == 1024U && t2048.h == 1024U);
    assets_db_frame_end(db);

    // Stale in-flight drop: enqueue 1536 at max_px=1024, immediately switch to 2048, drain -> must not upload 1024.
    expect(assets_db_tex_get(db, ids[1]).pending);
    assets_db_set_gpu_policy(db, 0U, 2048U);
    while (assets_db_pending(db)) {
        (void) assets_db_poll(db);
        cache_sleep_ms(2U);
    }
    expect(assets_db_tex_get(db, ids[1]).pending); // Stale 1024 result dropped; now re-enqueued at 2048
    struct assets_tex t1536 = cache_wait_canvas(db, ids[1]);
    expect(!t1536.pending && t1536.w == 1536U && t1536.h == 1536U);

    // Reset to max_px=1024 so ids[0] (512, full_res) and ids[2] (1024, !full_res) are in lru.canvas,
    // and ids[1] (1536) is NOT in lru.canvas.
    assets_db_set_gpu_policy(db, 0U, 1024U);
    t2048 = cache_wait_canvas(db, ids[2]);
    require(!t2048.pending && t2048.w == 1024U);
    assets_db_frame_end(db);

    uint32_t live_512 = t512.tex;
    uint32_t live_1024 = t2048.tex;
    uint64_t tgen_before = assets_db_tex_gen(db);
    struct assets_gpu_stats before = assets_db_gpu_stats(db);
    expect_eq(before.canvas.count, 2U);

    // Scoped full-res export: reuses full_res 512 from lru.canvas, decodes 2048 & 1536 synchronously,
    // supports nested scope, and frees temporary export textures immediately on outer exit.
    uint32_t exp_2048 = 0, exp_1536 = 0;
    {
        assets_export_scope(db);
        struct assets_tex e512 = assets_db_tex_get(db, ids[0]);
        expect(!e512.pending && e512.tex == live_512 && e512.w == 512U);

        struct assets_tex e2048 = assets_db_tex_get(db, ids[2]);
        expect(!e2048.pending && e2048.tex != 0U && e2048.tex != live_1024);
        expect_eq(e2048.w, 2048U);
        expect_eq(e2048.h, 2048U);
        expect(glIsTexture(e2048.tex) == GL_TRUE);
        exp_2048 = e2048.tex;

        {
            assets_export_scope(db);
            struct assets_tex e1536 = assets_db_tex_get(db, ids[1]);
            expect(!e1536.pending && e1536.tex != 0U && e1536.w == 1536U && e1536.h == 1536U);
            expect(glIsTexture(e1536.tex) == GL_TRUE);
            exp_1536 = e1536.tex;
        }
        // Inner exit must keep export.lru alive while outer scope is active.
        expect(glIsTexture(exp_2048) == GL_TRUE);
        expect(glIsTexture(exp_1536) == GL_TRUE);
    }

    // Outer exit frees all temporary export GL textures immediately without touching lru.canvas.
    expect(glIsTexture(exp_2048) == GL_FALSE);
    expect(glIsTexture(exp_1536) == GL_FALSE);
    expect(glIsTexture(live_512) == GL_TRUE);
    expect(glIsTexture(live_1024) == GL_TRUE);

    struct assets_gpu_stats after = assets_db_gpu_stats(db);
    expect_eq(after.canvas.count, 2U);
    expect_eq(after.canvas.used, before.canvas.used);
    expect_eq(after.canvas.working_set, before.canvas.working_set);
    expect_eq(assets_db_tex_gen(db), tgen_before);

    assets_db_free(db);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_cache_canvas_headless_gl_wrap(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_cache_glw_XXXXXX");
    require(dir.ok);

    locus_cleanup(strbuf_free) struct strbuf root_dir = {0};
    path_join(&root_dir, make_str_cstr(dir.path), str_lit("assets"));
    require(dir_create_all(strbuf_str(&root_dir)));

    locus_cleanup(image_buf_free) struct image_buf img64 =
            cache_encode_solid(64, 64, make_rgba(140, 180, 90, 255), image_format_png);
    require(img64.data);

    struct {
        const char *rel;
        GLint wrap_s;
        GLint wrap_t;
    } cases[] = {
        { "textures/terrain/stone.png", GL_REPEAT, GL_REPEAT },
        { "textures/walls/brick.png", GL_REPEAT, GL_CLAMP_TO_EDGE },
        { "textures/paths/road.png", GL_REPEAT, GL_CLAMP_TO_EDGE },
        { "textures/objects/crate.png", GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE },
        { "textures/portals/door.png", GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE },
        { "textures/lights/torch.png", GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE },
    };
    for (size_t i = 0; i < array_len(cases); ++i)
        cache_write_img_file(test_loc_here(), strbuf_str(&root_dir), cases[i].rel, &img64);

    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
        .no_msaa = true,
    })));

    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .no_default_root = true,
        .gpu = { .canvas_bytes = 200000U },
    });
    require_not_null(db);
    require(assets_db_add_root(db, strbuf_str(&root_dir), asset_kind_object));
    require(assets_db_scan_sync(db));

    struct str rid = strbuf_str(&assets_db_cfg(db)->roots.v[0].id);
    asset_id ids[array_len(cases)] = {0};
    uint32_t gl_ids[array_len(cases)] = {0};
    for (size_t i = 0; i < array_len(cases); ++i) {
        locus_cleanup(strbuf_free) struct strbuf u = {0};
        strbuf_setf(&u, "fs:%.*s/%s", str_fmt(rid), cases[i].rel);
        ids[i] = assets_uri_id(strbuf_str(&u));

        // Thumbnail fallback used while canvas textures decode must match wrap modes
        // (especially GL_REPEAT on floor tiles so tiled polygons don't streak for 1 frame).
        struct assets_tex th = cache_wait_tex(db, ids[i], false, 1U);
        require(!th.pending && th.tex != 0U);
        GLint tws = 0, twt = 0;
        glBindTexture(GL_TEXTURE_2D, th.tex);
        glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, &tws);
        glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, &twt);
        glBindTexture(GL_TEXTURE_2D, 0);
        expect_eq(tws, cases[i].wrap_s);
        expect_eq(twt, cases[i].wrap_t);

        struct assets_tex tex = cache_wait_canvas(db, ids[i]);
        require(!tex.pending && tex.tex != 0U);
        expect(glIsTexture(tex.tex) == GL_TRUE);

        GLint ws = 0, wt = 0;
        glBindTexture(GL_TEXTURE_2D, tex.tex);
        glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, &ws);
        glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, &wt);
        glBindTexture(GL_TEXTURE_2D, 0);
        expect_eq(ws, cases[i].wrap_s);
        expect_eq(wt, cases[i].wrap_t);
        gl_ids[i] = tex.tex;
    }

    // Shrink live budget so only 2 MRU textures (portals/door, lights/torch) survive.
    assets_db_set_canvas_budget(db, 45000U);
    for (size_t i = 0; i < 4; ++i) expect(glIsTexture(gl_ids[i]) == GL_FALSE);
    for (size_t i = 4; i < 6; ++i) expect(glIsTexture(gl_ids[i]) == GL_TRUE);

    assets_db_free(db);
    for (size_t i = 4; i < 6; ++i) expect(glIsTexture(gl_ids[i]) == GL_FALSE);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}


static void t_cache_embeds_read_raw_and_find_by_rel(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_cache_embed_XXXXXX");
    require(dir.ok);

    locus_cleanup(strbuf_free) struct strbuf cfg_path = {0};
    locus_cleanup(strbuf_free) struct strbuf cache_dir = {0};
    locus_cleanup(strbuf_free) struct strbuf root_dir = {0};
    path_join(&cfg_path, make_str_cstr(dir.path), str_lit("assets.cfg"));
    path_join(&cache_dir, make_str_cstr(dir.path), str_lit("cache"));
    path_join(&root_dir, make_str_cstr(dir.path), str_lit("library"));
    require(dir_create_all(strbuf_str(&root_dir)));

    locus_cleanup(image_buf_free) struct image_buf png_red =
            cache_encode_solid(16, 16, make_rgba(200, 50, 50, 255), image_format_png);
    locus_cleanup(image_buf_free) struct image_buf png_green =
            cache_encode_solid(24, 24, make_rgba(40, 190, 60, 255), image_format_png);
    locus_cleanup(image_buf_free) struct image_buf png_blue =
            cache_encode_solid(32, 16, make_rgba(50, 80, 220, 255), image_format_png);
    require(png_red.data && png_green.data && png_blue.data);

    static const char pjson1[] = "{ \"id\": \"core_pck\", \"name\": \"Core\" }";
    static const char pjson2[] = "{ \"id\": \"dis_pck\", \"name\": \"Disabled\" }";
    const struct pck_test_item pitems1[] = {
        { "res://pack.json", pjson1, sizeof(pjson1) - 1U },
        { "res://textures/walls/stone_wall.png", png_red.data, png_red.len },
    };
    const struct pck_test_item pitems2[] = {
        { "res://pack.json", pjson2, sizeof(pjson2) - 1U },
        { "res://textures/terrain/hidden_floor.png", png_blue.data, png_blue.len },
    };

    locus_cleanup(strbuf_free) struct strbuf pck1 = {0};
    locus_cleanup(strbuf_free) struct strbuf pck2 = {0};
    path_join(&pck1, strbuf_str(&root_dir), str_lit("core.dungeondraft_pack"));
    path_join(&pck2, strbuf_str(&root_dir), str_lit("dis.dungeondraft_pack"));
    pck_test_write_v1(test_loc_here(), strbuf_cstr(&pck1), pitems1, array_len(pitems1));
    pck_test_write_v1(test_loc_here(), strbuf_cstr(&pck2), pitems2, array_len(pitems2));
    cache_write_img_file(test_loc_here(), strbuf_str(&root_dir), "props/table.png", &png_green);

    locus_cleanup(cache_db_cleanup) struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = strbuf_str(&cfg_path),
        .cache_dir = strbuf_str(&cache_dir),
        .no_default_root = true,
    });
    require_not_null(db);
    require(assets_db_add_root(db, strbuf_str(&root_dir), asset_kind_object));
    require(assets_db_scan_sync(db));
    require(assets_db_set_pack_disabled(db, str_lit("dis_pck"), true));

    // 1. assets_db_read_raw() for PCK, loose, and missing IDs.
    asset_id wall_id = assets_uri_id(str_lit("dd:core_pck/textures/walls/stone_wall.png"));
    struct str root_id = strbuf_str(&assets_db_cfg(db)->roots.v[0].id);
    locus_cleanup(strbuf_free) struct strbuf table_uri = {0};
    strbuf_setf(&table_uri, "fs:%.*s/props/table.png", str_fmt(root_id));
    asset_id table_id = assets_uri_id(strbuf_str(&table_uri));

    locus_cleanup(arr_cleanup) u8_arr raw = {0};
    expect(assets_db_read_raw(db, wall_id, &raw));
    expect_eq(raw.len, png_red.len);
    expect_eq(memcmp(raw.v, png_red.data, png_red.len), 0);

    expect(assets_db_read_raw(db, table_id, &raw));
    expect_eq(raw.len, png_green.len);
    expect_eq(memcmp(raw.v, png_green.data, png_green.len), 0);

    expect(!assets_db_read_raw(db, assets_uri_id(str_lit("dd:none/nope.png")), &raw));
    expect_eq(raw.len, 0U);

    // 2. assets_db_find_by_rel(): exact pack, fallback across active packs, skips disabled packs.
    struct assets_info info = {0};
    expect(assets_db_find_by_rel(
            db, str_lit("core_pck"), str_lit("TEXTURES/WALLS/STONE_WALL.PNG"), &info));
    expect_eq(info.id, wall_id);
    expect(assets_db_find_by_rel(
            db, str_lit("other_pack"), str_lit("textures/walls/stone_wall.png"), &info));
    expect_eq(info.id, wall_id);
    expect(assets_db_find_by_rel(db, str_nil(), str_lit("props/table.png"), &info));
    expect_eq(info.id, table_id);
    expect(!assets_db_find_by_rel(
            db, str_lit("dis_pck"), str_lit("textures/terrain/hidden_floor.png"), &info));

    // 3. Embedded fallback overlay + local catalog precedence + disk-free decode.
    struct assets_embed_link elink = {
        .kind = asset_link_material,
        .target_uri = str_lit("pack://custom/embed_border.png"),
    };
    const struct assets_embed_entry embeds[] = {
        {
            .uri = str_lit("dd:core_pck/textures/walls/stone_wall.png"),
            .kind = asset_kind_wall,
            .w = 999, .h = 999,
            .bytes = png_blue.data, .bytes_len = png_blue.len,
        },
        {
            .uri = str_lit("pack://custom/embed_floor.png"),
            .kind = asset_kind_floor,
            .flags = asset_flag_colorable,
            .w = 24, .h = 24,
            .color_override = { .enabled = true, .min_redness = 0.2f },
            .links = &elink, .links_len = 1,
            .bytes = png_green.data, .bytes_len = png_green.len,
        },
        {
            .uri = str_lit("pack://custom/embed_border.png"),
            .kind = asset_kind_path,
            .w = 32, .h = 16,
            .bytes = png_blue.data, .bytes_len = png_blue.len,
        },
    };
    uint32_t gen0 = assets_db_gen(db);
    assets_db_set_embeds(db, embeds, array_len(embeds));
    expect_gt(assets_db_gen(db), gen0);

    // Local catalog beats embed on colliding URI.
    expect(assets_db_info(db, wall_id, &info));
    expect_eq(info.w, 16U);
    expect(assets_db_read_raw(db, wall_id, &raw));
    expect_eq(raw.len, png_red.len);

    // Missing local URI resolves from embed store.
    asset_id emb_fl = assets_uri_id(str_lit("pack://custom/embed_floor.png"));
    asset_id emb_bd = assets_uri_id(str_lit("pack://custom/embed_border.png"));
    expect(assets_db_info(db, emb_fl, &info));
    expect_eq(info.kind, asset_kind_floor);
    expect_eq(info.flags, asset_flag_colorable);
    expect_eq(info.w, 24U);
    expect_eq(info.disk_path.len, 0U);
    expect(info.color_override.enabled);

    struct assets_link links_out[4] = {0};
    expect_eq(assets_db_links(db, emb_fl, links_out, 4), 1U);
    expect_eq(links_out[0].kind, asset_link_material);
    expect_eq(links_out[0].target, emb_bd);

    expect(assets_db_read_raw(db, emb_fl, &raw));
    expect_eq(raw.len, png_green.len);
    expect_eq(memcmp(raw.v, png_green.data, png_green.len), 0);

    // Embedded thumb/preview/canvas decode without writing to <cache_dir>/thumbs.
    struct assets_tex th = cache_wait_tex(db, emb_fl, false, 1U);
    expect(!th.pending && th.tex != 0U && th.w == 24U && th.h == 24U);
    struct assets_tex pv = cache_wait_tex(db, emb_fl, true, 0U);
    expect(!pv.pending && pv.tex != 0U);
    struct assets_tex cv = cache_wait_canvas(db, emb_fl);
    expect(!cv.pending && cv.tex != 0U);
    expect_eq(assets_db_thumb_cache_stats(db).files, 0U);

    // Clear embeds removes embedded entries and bumps gen.
    uint32_t gen1 = assets_db_gen(db);
    assets_db_clear_embeds(db);
    expect_gt(assets_db_gen(db), gen1);
    expect(!assets_db_info(db, emb_fl, &info));
    expect_eq(assets_db_tex_get(db, emb_fl).tex, 0U);

    // Zero-byte embeds are skipped and never appear in assets_db_info().
    const struct assets_embed_entry empty_embed = {
        .uri = str_lit("pack://custom/empty.png"),
        .kind = asset_kind_object,
        .w = 32, .h = 32,
        .bytes = png_blue.data, .bytes_len = 0,
    };
    assets_db_set_embeds(db, &empty_embed, 1U);
    expect(!assets_db_info(db, assets_uri_id(empty_embed.uri), &info));

    // Commit catalog evicts cached embed when local catalog supplies the same ID.
    locus_cleanup(strbuf_free) struct strbuf later_uri = {0};
    strbuf_setf(&later_uri, "fs:%.*s/later.png", str_fmt(root_id));
    asset_id later_id = assets_uri_id(strbuf_str(&later_uri));
    const struct assets_embed_entry later_embed = {
        .uri = strbuf_str(&later_uri),
        .kind = asset_kind_object,
        .w = 16, .h = 16,
        .bytes = png_red.data, .bytes_len = png_red.len,
    };
    assets_db_set_embeds(db, &later_embed, 1U);
    struct assets_tex lt1 = cache_wait_canvas(db, later_id);
    expect(!lt1.pending && lt1.tex != 0U && lt1.w == 16U && lt1.h == 16U);

    cache_write_img_file(test_loc_here(), strbuf_str(&root_dir), "later.png", &png_green);
    require(assets_db_scan_sync(db));
    expect(assets_db_info(db, later_id, &info));
    expect_eq(info.w, 24U);
    expect(assets_db_tex_get(db, later_id).pending);
    struct assets_tex lt2 = cache_wait_canvas(db, later_id);
    expect(!lt2.pending && lt2.tex != 0U && lt2.w == 24U && lt2.h == 24U);
    assets_db_clear_embeds(db);
}

static void t_cache_evict_after_vgen_bump(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_cache_vgen_evict_XXXXXX");
    require(dir.ok);

    locus_cleanup(strbuf_free) struct strbuf cache_dir = {0};
    locus_cleanup(strbuf_free) struct strbuf prefabs_dir = {0};
    locus_cleanup(strbuf_free) struct strbuf root_dir = {0};
    path_join(&cache_dir, make_str_cstr(dir.path), str_lit("cache"));
    path_join(&prefabs_dir, make_str_cstr(dir.path), str_lit("prefabs"));
    path_join(&root_dir, make_str_cstr(dir.path), str_lit("assets"));
    require(dir_create_all(strbuf_str(&prefabs_dir)));
    require(dir_create_all(strbuf_str(&root_dir)));

    locus_cleanup(image_buf_free) struct image_buf webp =
            cache_encode_solid(32, 32, make_rgba(200, 60, 80, 255), image_format_webp);
    locus_cleanup(image_buf_free) struct image_buf png =
            cache_encode_solid(32, 32, make_rgba(60, 140, 200, 255), image_format_png);
    require(webp.data && png.data);

    locus_cleanup(strbuf_free) struct strbuf b64 = {0};
    b64_encode(webp.data, webp.len, &b64);
    locus_cleanup(strbuf_free) struct strbuf pbody = {0};
    strbuf_fmt(&pbody,
            "(prefab\n"
            "  (version 1)\n"
            "  (name \"Evict Target\")\n"
            "  (dim 1.0000 1.0000)\n"
            "  (thumb %%\"%.*s\")\n"
            "  (items\n"
            "    (object (local-id 1) (group 0) (layer \"Mid Objects\") (name \"Box\")\n"
            "      (asset $\"fs:d/box.png\" 64 64) (pos 1.0 1.0) (angle 0.0) (scale 1.0)\n"
            "      (flip false false) (tint #FFFFFFFF))))\n",
            str_fmt(strbuf_str(&b64)));
    locus_cleanup(strbuf_free) struct strbuf pfile = {0};
    path_join(&pfile, strbuf_str(&prefabs_dir), str_lit("target.prefab"));
    test_write_file(test_loc_here(), strbuf_cstr(&pfile), pbody.str, pbody.len);
    cache_write_img_file(test_loc_here(), strbuf_str(&root_dir), "other.png", &png);

    engine_test_init(make_rect(0, 0, 128, 128));
    locus_cleanup(cache_db_cleanup) struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cache_dir = strbuf_str(&cache_dir),
        .prefabs_dir = strbuf_str(&prefabs_dir),
        .default_root = strbuf_str(&root_dir),
        .no_default_root = true,
    });
    require_not_null(db);
    require(assets_db_add_root(db, strbuf_str(&root_dir), asset_kind_object));
    require(assets_db_scan_sync(db));

    locus_cleanup(assets_query_res_free) struct assets_query_res qr = {0};
    assets_query(db, (struct assets_query_opts) { .kind = asset_kind_prefab }, &qr);
    require(expect_eq(assets_db_result_count(&qr), 1U));
    asset_id pid = assets_db_result_id(&qr, 0);

    struct str rid = strbuf_str(&assets_db_cfg(db)->roots.v[0].id);
    locus_cleanup(strbuf_free) struct strbuf other_uri = {0};
    strbuf_setf(&other_uri, "fs:%.*s/other.png", str_fmt(rid));
    asset_id oid = assets_uri_id(strbuf_str(&other_uri));

    // Enqueue prefab thumb decode at vgen=1, immediately bump vgen=2 (clearing inflight set),
    // then delete prefab (removing file + calling assets_cache_evict_id).
    expect(assets_db_thumb_get(db, pid, 1U).pending);
    expect(assets_db_thumb_get(db, oid, 2U).pending);
    expect(assets_db_delete_prefab(db, pid));

    char webp_rel[64] = {0};
    snprintf(webp_rel, sizeof(webp_rel), "thumbs/%02x/%016llx.webp",
            (unsigned) ((pid >> 56) & 0xFFU), (unsigned long long) pid);
    locus_cleanup(strbuf_free) struct strbuf thumb_path = {0};
    path_join(&thumb_path, strbuf_str(&cache_dir), make_str_cstr(webp_rel));
    expect(!file_exists(strbuf_str(&thumb_path)));

    // Drain any remaining worker activity and confirm stale worker did NOT write <id>.webp.
    for (int i = 0; i < 50; ++i) {
        (void) assets_db_poll(db);
        cache_sleep_ms(2U);
    }
    expect(!file_exists(strbuf_str(&thumb_path)));

    assets_db_free(db);
    db = nullptr;
    engine_test_close();
}

static void t_cache_canvas_tier_gen_and_pending(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_cache_cgen_XXXXXX");
    require(dir.ok);

    locus_cleanup(strbuf_free) struct strbuf cache_dir = {0};
    locus_cleanup(strbuf_free) struct strbuf root_dir = {0};
    path_join(&cache_dir, make_str_cstr(dir.path), str_lit("cache"));
    path_join(&root_dir, make_str_cstr(dir.path), str_lit("assets"));
    require(dir_create_all(strbuf_str(&root_dir)));

    locus_cleanup(image_buf_free) struct image_buf png =
            cache_encode_solid(32, 32, make_rgba(80, 180, 120, 255), image_format_png);
    require(png.data);
    cache_write_img_file(test_loc_here(), strbuf_str(&root_dir), "crate.png", &png);

    engine_test_init(make_rect(0, 0, 128, 128));
    locus_cleanup(cache_db_cleanup) struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cache_dir = strbuf_str(&cache_dir),
        .default_root = strbuf_str(&root_dir),
        .no_default_root = true,
    });
    require_not_null(db);
    require(assets_db_add_root(db, strbuf_str(&root_dir), asset_kind_object));
    require(assets_db_scan_sync(db));

    struct str rid = strbuf_str(&assets_db_cfg(db)->roots.v[0].id);
    locus_cleanup(strbuf_free) struct strbuf uri = {0};
    strbuf_setf(&uri, "fs:%.*s/crate.png", str_fmt(rid));
    asset_id id = assets_uri_id(strbuf_str(&uri));

    uint64_t tg0 = assets_db_tex_gen(db);
    uint64_t cg0 = assets_db_canvas_tex_gen(db);
    expect(!assets_db_pending(db));
    expect(!assets_db_canvas_pending(db));

    // Thumbnail request marks db pending, NOT canvas pending, and never bumps canvas_tex_gen.
    struct assets_tex th = assets_db_thumb_get(db, id, 1U);
    expect(th.pending);
    expect(assets_db_pending(db));
    expect(!assets_db_canvas_pending(db));

    for (int i = 0; i < 200 && assets_db_pending(db); ++i) {
        (void) assets_db_poll(db);
        cache_sleep_ms(2U);
    }
    expect(!assets_db_pending(db));
    expect_gt(assets_db_tex_gen(db), tg0);
    expect_eq(assets_db_canvas_tex_gen(db), cg0);

    // Canvas request marks canvas pending and bumps both tex_gen and canvas_tex_gen.
    uint64_t tg1 = assets_db_tex_gen(db);
    struct assets_tex cv = assets_db_tex_get(db, id);
    expect(cv.pending);
    expect(assets_db_canvas_pending(db));

    for (int i = 0; i < 200 && assets_db_canvas_pending(db); ++i) {
        (void) assets_db_poll(db);
        cache_sleep_ms(2U);
    }
    expect(!assets_db_canvas_pending(db));
    expect_gt(assets_db_canvas_tex_gen(db), cg0);
    expect_gt(assets_db_tex_gen(db), tg1);

    assets_db_free(db);
    db = nullptr;
    engine_test_close();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case cache_tests[] = {
    test_case(cache_db_lifecycle_and_persist),
    test_case(cache_thumb_sync_and_webp_cache),
    test_case(cache_async_scan_preview_and_lru),
    test_case(cache_headless_gl_eviction),
    test_case(cache_failed_decode_no_spin_and_rescan_reset),
    test_case(cache_stats_clear_and_pack_root_kind),
    test_case(cache_viewport_gen_progress_stress),
    test_case(cache_canvas_tex_and_fallback),
    test_case(cache_canvas_budget_eviction),
    test_case(cache_canvas_max_px_and_export_scope),
    test_case(cache_canvas_headless_gl_wrap),
    test_case(cache_embeds_read_raw_and_find_by_rel),
    test_case(cache_evict_after_vgen_bump),
    test_case(cache_canvas_tier_gen_and_pending),
};
