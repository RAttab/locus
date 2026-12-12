/* cache_test.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

struct cache_pck_entry
{
    const char *path;
    const void *data;
    size_t size;
};

static void cache_push_u32(struct strbuf *b, uint32_t v)
{
    uint8_t raw[4] = {
        (uint8_t) (v & 0xFFU),
        (uint8_t) ((v >> 8) & 0xFFU),
        (uint8_t) ((v >> 16) & 0xFFU),
        (uint8_t) ((v >> 24) & 0xFFU),
    };
    strbuf_append(b, make_str((const char *) raw, sizeof(raw)));
}

static void cache_push_u64(struct strbuf *b, uint64_t v)
{
    cache_push_u32(b, (uint32_t) (v & 0xFFFFFFFFU));
    cache_push_u32(b, (uint32_t) (v >> 32));
}

static void cache_write_pck(
        struct test_loc loc, const char *path,
        const struct cache_pck_entry *items, size_t n)
{
    locus_cleanup(strbuf_free) struct strbuf raw = {0};
    cache_push_u32(&raw, 0x43504447U);
    cache_push_u32(&raw, 1U);
    cache_push_u32(&raw, 3U);
    cache_push_u32(&raw, 5U);
    cache_push_u32(&raw, 0U);
    for (size_t i = 0; i < 16; ++i) cache_push_u32(&raw, 0U);
    cache_push_u32(&raw, (uint32_t) n);

    size_t table_len = 0U;
    for (size_t i = 0; i < n; ++i) {
        size_t slen = strlen(items[i].path);
        size_t rem = slen % 4U;
        size_t plen = slen + (rem ? (4U - rem) : 0U);
        table_len += 4U + plen + 32U;
    }

    uint64_t cursor = 88U + (uint64_t) table_len;
    for (size_t i = 0; i < n; ++i) {
        size_t slen = strlen(items[i].path);
        size_t rem = slen % 4U;
        size_t plen = slen + (rem ? (4U - rem) : 0U);
        cache_push_u32(&raw, (uint32_t) plen);
        strbuf_append(&raw, make_str(items[i].path, slen));
        if (plen > slen) strbuf_append_n(&raw, '\0', plen - slen);
        cache_push_u64(&raw, cursor);
        cache_push_u64(&raw, (uint64_t) items[i].size);
        strbuf_append_n(&raw, '\0', 16U);
        cursor += (uint64_t) items[i].size;
    }

    for (size_t i = 0; i < n; ++i) {
        if (items[i].size && items[i].data)
            strbuf_append(&raw, make_str(items[i].data, items[i].size));
    }

    test_write_file(loc, path, raw.str, raw.len);
}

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
    struct timespec ts = {
        .tv_sec = ms / 1000U,
        .tv_nsec = (long) (ms % 1000U) * 1000000L,
    };
    nanosleep(&ts, nullptr);
}

static void cache_db_cleanup(struct assets_db **db)
{
    if (*db) assets_db_free(*db);
    *db = nullptr;
}

static struct assets_tex cache_wait_tex(
        struct assets_db *db, asset_id id, bool is_preview, uint32_t vgen)
{
    struct assets_tex tex = {0};
    for (int i = 0; i < 1000; ++i) {
        (void) assets_db_poll(db);
        tex = is_preview
            ? assets_db_preview_get(db, id)
            : assets_db_thumb_get(db, id, vgen);
        if (!tex.pending) return tex;
        cache_sleep_ms(2U);
    }
    return tex;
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
    const struct cache_pck_entry pitems[] = {
        { "res://pack.json", pjson, sizeof(pjson) - 1U },
        { "res://data/default.dungeondraft_tags", ptags, sizeof(ptags) - 1U },
        { "res://textures/walls/stone_wall.png", png16.data, png16.len },
        { "res://textures/walls/stone_wall_end.png", png16.data, png16.len },
    };

    locus_cleanup(strbuf_free) struct strbuf pck_path = {0};
    path_join(&pck_path, strbuf_str(&root_dir), str_lit("core.dungeondraft_pack"));
    cache_write_pck(test_loc_here(), strbuf_cstr(&pck_path), pitems, array_len(pitems));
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
    expect_eq(assets_db_result_count(&res), 3U);

    asset_id wall_id = assets_uri_id(str_lit("dd:core_pck/textures/walls/stone_wall.png"));
    asset_id end_id = assets_uri_id(str_lit("dd:core_pck/textures/walls/stone_wall_end.png"));
    struct assets_info info = {0};
    require(assets_db_info(db, wall_id, &info));
    expect(str_eq(info.name, str_lit("stone_wall")));
    expect(str_eq(info.pack_id, str_lit("core_pck")));
    expect(str_eq(info.pack_author, str_lit("Mapper")));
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
    const struct cache_pck_entry pitems[] = {
        { "res://pack.json", pjson, sizeof(pjson) - 1U },
        { "res://textures/objects/packed.png", pck_img.data, pck_img.len },
    };
    locus_cleanup(strbuf_free) struct strbuf pck_path = {0};
    path_join(&pck_path, strbuf_str(&root_dir), str_lit("thumb.dungeondraft_pack"));
    cache_write_pck(test_loc_here(), strbuf_cstr(&pck_path), pitems, array_len(pitems));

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
            cache_encode_solid(1024, 512, make_rgba(200, 100, 50, 255), image_format_png);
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
        .gpu_thumb_cap = 2,
        .gpu_preview_cap = 2,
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
    for (size_t i = 0; i < 4; ++i) {
        locus_cleanup(strbuf_free) struct strbuf u = {0};
        strbuf_setf(&u, "fs:%.*s/%s", str_fmt(rid), names[i]);
        ids[i] = assets_uri_id(strbuf_str(&u));
    }

    // Oversized 1024x512 preview downscales to 512x256 and never writes thumb cache.
    struct assets_tex prev = assets_db_preview_get(db, ids[3]);
    expect(prev.pending);
    expect_eq(prev.tex, 0U);
    prev = cache_wait_tex(db, ids[3], true, 0U);
    expect(!prev.pending);
    expect_eq(prev.tex, 1U);
    expect_eq(prev.w, 512U);
    expect_eq(prev.h, 256U);

    char prev_webp_rel[64] = {0};
    snprintf(prev_webp_rel, sizeof(prev_webp_rel), "thumbs/%02x/%016llx.webp",
            (unsigned) ((ids[3] >> 56) & 0xFFU), (unsigned long long) ids[3]);
    locus_cleanup(strbuf_free) struct strbuf prev_webp = {0};
    path_join(&prev_webp, strbuf_str(&cache_dir), make_str_cstr(prev_webp_rel));
    expect(!file_exists(strbuf_str(&prev_webp)));

    // Bounded LRU eviction with gpu_thumb_cap = 2 + MRU touch ordering.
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
    expect_eq(p.thumbs_done, 0U);
    expect_eq(p.thumbs_total, 0U);

    // Viewport generation change drops stale jobs and resets progress counter.
    // LRU currently holds [ids[1], ids[0]], so ids[2] and ids[3] are misses.
    (void) assets_db_thumb_get(db, ids[2], 10U);
    (void) assets_db_thumb_get(db, ids[3], 10U);
    expect_eq(assets_db_progress(db).thumbs_total, 2U);
    (void) assets_db_thumb_get(db, ids[1], 11U);
    expect_eq(assets_db_progress(db).thumbs_total, 0U); // ids[1] is cached, stale vgen 10 purged
    (void) assets_db_thumb_get(db, ids[2], 11U);
    expect_eq(assets_db_progress(db).thumbs_total, 1U);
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
    for (size_t i = 0; i < 3; ++i)
        cache_write_img_file(test_loc_here(), strbuf_str(&root_dir), names[i], &img16);

    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
        .no_msaa = true,
    })));

    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .no_default_root = true,
        .gpu_thumb_cap = 2,
    });
    require_not_null(db);
    require(assets_db_add_root(db, strbuf_str(&root_dir), asset_kind_object));
    require(assets_db_scan_sync(db));

    asset_id ids[3] = {0};
    struct str rid = strbuf_str(&assets_db_cfg(db)->roots.v[0].id);
    for (size_t i = 0; i < 3; ++i) {
        locus_cleanup(strbuf_free) struct strbuf u = {0};
        strbuf_setf(&u, "fs:%.*s/%s", str_fmt(rid), names[i]);
        ids[i] = assets_uri_id(strbuf_str(&u));
    }

    struct assets_tex t0 = cache_wait_tex(db, ids[0], false, 1U);
    struct assets_tex t1 = cache_wait_tex(db, ids[1], false, 1U);
    expect(!t0.pending && t0.tex != 0U);
    expect(!t1.pending && t1.tex != 0U);
    expect(glIsTexture(t0.tex) == GL_TRUE);
    expect(glIsTexture(t1.tex) == GL_TRUE);

    struct assets_tex t2 = cache_wait_tex(db, ids[2], false, 1U);
    expect(!t2.pending && t2.tex != 0U);
    expect(glIsTexture(t2.tex) == GL_TRUE);
    expect(glIsTexture(t0.tex) == GL_FALSE); // Evicted LRU GL texture deleted
    expect(glIsTexture(t1.tex) == GL_TRUE);

    assets_db_free(db);
    expect(glIsTexture(t1.tex) == GL_FALSE);
    expect(glIsTexture(t2.tex) == GL_FALSE);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case cache_tests[] = {
    test_case(cache_db_lifecycle_and_persist),
    test_case(cache_thumb_sync_and_webp_cache),
    test_case(cache_async_scan_preview_and_lru),
    test_case(cache_headless_gl_eviction),
};
