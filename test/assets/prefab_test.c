/* prefab_test.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static bool prefab_test_has_tag(
        const struct assets_catalog *cat, const struct assets_entry_rec *e, struct str tag)
{
    for (uint32_t i = 0; i < e->tags.len; ++i) {
        if (str_eq_ci(assets_catalog_entry_tag(cat, e, i), tag)) return true;
    }
    return false;
}

static void prefab_test_write(
        struct test_loc loc, struct str dir, const char *filename,
        const char *name, const char *tags_sexpr,
        double dim_w, double dim_h,
        const struct image_buf *opt_webp)
{
    locus_cleanup(strbuf_free) struct strbuf b64 = {0};
    if (opt_webp && opt_webp->data && opt_webp->len)
        b64_encode(opt_webp->data, opt_webp->len, &b64);

    locus_cleanup(strbuf_free) struct strbuf body = {0};
    strbuf_fmt(&body,
            "(prefab\n"
            "  (version 1)\n");
    if (name)
        strbuf_fmt(&body, "  (name \"%s\")\n", name);
    if (tags_sexpr)
        strbuf_fmt(&body, "  (tags %s)\n", tags_sexpr);
    strbuf_fmt(&body, "  (dim %.4f %.4f)\n", dim_w, dim_h);
    if (!strbuf_empty(&b64))
        strbuf_fmt(&body, "  (thumb \"%.*s\")\n", str_fmt(strbuf_str(&b64)));
    strbuf_append(&body, str_lit(
            "  (items\n"
            "    (object (local-id 1) (group 0) (layer \"Mid Objects\") (name \"Table\")\n"
            "      (asset \"fs:d/table.png\" 256 256) (pos 1.0 2.0) (angle 0.0) (scale 1.0)\n"
            "      (flip false false) (tint \"#ffffffff\") (custom-color \"#00000000\"))))\n"));

    locus_cleanup(strbuf_free) struct strbuf full = {0};
    path_join(&full, dir, make_str_cstr(filename));
    require(dir_create_all(path_parent(strbuf_str(&full))));
    test_write_file(loc, strbuf_cstr(&full), body.str, body.len);
}


// -----------------------------------------------------------------------------
// tests: prefab scan, incremental reuse, query, thumb decode, rescan & delete
// -----------------------------------------------------------------------------

static void t_prefab_scan_and_incremental(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_prefab_scan_XXXXXX");
    require(dir.ok);

    struct str tmp = make_str_cstr(dir.path);
    locus_cleanup(strbuf_free) struct strbuf prefabs_dir = {0};
    path_join(&prefabs_dir, tmp, str_lit("prefabs"));
    require(dir_create_all(strbuf_str(&prefabs_dir)));

    locus_cleanup(image_buf_free) struct image_buf webp_a =
            cache_encode_solid(32, 32, make_rgba(220, 40, 40, 255), image_format_webp);
    require(webp_a.data);

    prefab_test_write(
            test_loc_here(), strbuf_str(&prefabs_dir), "tavern_booth.prefab",
            "Tavern Booth", "\"tavern\" \"furniture\"", 2.5, 1.5, &webp_a);
    prefab_test_write(
            test_loc_here(), strbuf_str(&prefabs_dir), "campfire.prefab",
            "", "\"outdoor\" \"fire\"", 0.0, 200.0, nullptr);
    locus_cleanup(strbuf_free) struct strbuf bad_path = {0};
    path_join(&bad_path, strbuf_str(&prefabs_dir), str_lit("broken.prefab"));
    test_write_file(test_loc_here(), strbuf_cstr(&bad_path), "(prefab (version 99))", 21);

    struct assets_cfg cfg = {0};
    assets_cfg_init(&cfg, str_nil());

    struct assets_scan_ctx sctx = {0};
    locus_cleanup(assets_catalog_builder_free) struct assets_catalog_builder b1 = {0};
    require(assets_scan_build(&cfg, strbuf_str(&prefabs_dir), nullptr, &sctx, &b1));
    expect_eq(sctx.sources.total, 3U);
    expect_eq(sctx.sources.done, 3U);
    expect_eq(sctx.assets_done, 2U);

    locus_cleanup(strbuf_free) struct strbuf blob1 = {0};
    require(assets_idx_encode(&b1, &blob1));
    locus_cleanup(assets_catalog_free) struct assets_catalog cat1 = {0};
    require(assets_idx_open_mem(blob1.str, blob1.len, &cat1));

    require(expect_eq(cat1.packs.len, 1U));
    expect(str_eq(assets_catalog_str(&cat1, cat1.packs.v[0].pack_id), str_lit("prefabs")));
    expect(str_eq(assets_catalog_str(&cat1, cat1.packs.v[0].name), str_lit("Prefabs")));
    expect_eq(cat1.packs.v[0].is_pack_file, 0U);
    expect_eq(cat1.packs.v[0].entry_count, 2U);

    asset_id id_booth = assets_uri_id(str_lit("prefab:tavern_booth"));
    const struct assets_entry_rec *eb = assets_catalog_find(&cat1, id_booth);
    require_not_null(eb);
    expect_eq(eb->kind, asset_kind_prefab);
    expect(str_eq(assets_catalog_str(&cat1, eb->name), str_lit("Tavern Booth")));
    expect(str_eq(assets_catalog_str(&cat1, eb->rel_path), str_lit("tavern_booth.prefab")));
    expect_eq(eb->w, 640U);
    expect_eq(eb->h, 384U);
    expect_eq(eb->tags.len, 2U);
    expect(prefab_test_has_tag(&cat1, eb, str_lit("tavern")));
    expect(prefab_test_has_tag(&cat1, eb, str_lit("furniture")));

    // Empty name falls back to <stem>; dim clamps to [1..32768].
    asset_id id_camp = assets_uri_id(str_lit("prefab:campfire"));
    const struct assets_entry_rec *ec = assets_catalog_find(&cat1, id_camp);
    require_not_null(ec);
    expect(str_eq(assets_catalog_str(&cat1, ec->name), str_lit("campfire")));
    expect_eq(ec->w, 1U);
    expect_eq(ec->h, 32768U);

    // Incremental rescan reuses unchanged entries verbatim (including name, dims, tags).
    locus_cleanup(assets_catalog_builder_free) struct assets_catalog_builder b2 = {0};
    require(assets_scan_build(&cfg, strbuf_str(&prefabs_dir), &cat1, nullptr, &b2));
    locus_cleanup(strbuf_free) struct strbuf blob2 = {0};
    require(assets_idx_encode(&b2, &blob2));
    locus_cleanup(assets_catalog_free) struct assets_catalog cat2 = {0};
    require(assets_idx_open_mem(blob2.str, blob2.len, &cat2));

    const struct assets_entry_rec *eb2 = assets_catalog_find(&cat2, id_booth);
    require_not_null(eb2);
    expect(str_eq(assets_catalog_str(&cat2, eb2->name), str_lit("Tavern Booth")));
    expect_eq(eb2->w, 640U);
    expect_eq(eb2->h, 384U);
    expect(prefab_test_has_tag(&cat2, eb2, str_lit("tavern")));

    assets_cfg_free(&cfg);
}

static void t_prefab_db_thumb_query_rescan_delete(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_prefab_db_XXXXXX");
    require(dir.ok);

    struct str tmp = make_str_cstr(dir.path);
    locus_cleanup(strbuf_free) struct strbuf cfg_path = {0};
    locus_cleanup(strbuf_free) struct strbuf cache_dir = {0};
    locus_cleanup(strbuf_free) struct strbuf root_dir = {0};
    locus_cleanup(strbuf_free) struct strbuf prefabs_dir = {0};
    path_join(&cfg_path, tmp, str_lit("assets.cfg"));
    path_join(&cache_dir, tmp, str_lit("cache"));
    path_join(&root_dir, tmp, str_lit("library"));
    path_join(&prefabs_dir, tmp, str_lit("prefabs"));
    require(dir_create_all(strbuf_str(&root_dir)));
    require(dir_create_all(strbuf_str(&prefabs_dir)));

    locus_cleanup(image_buf_free) struct image_buf loose_png =
            cache_encode_solid(16, 16, make_rgba(80, 120, 200, 255), image_format_png);
    locus_cleanup(image_buf_free) struct image_buf webp_red =
            cache_encode_solid(32, 32, make_rgba(220, 30, 30, 255), image_format_webp);
    locus_cleanup(image_buf_free) struct image_buf webp_green =
            cache_encode_solid(32, 32, make_rgba(30, 210, 40, 255), image_format_webp);
    require(loose_png.data && webp_red.data && webp_green.data);

    cache_write_img_file(test_loc_here(), strbuf_str(&root_dir), "crate.png", &loose_png);
    prefab_test_write(
            test_loc_here(), strbuf_str(&prefabs_dir), "altar.prefab",
            "Stone Altar", "\"temple\" \"stone\"", 2.0, 2.0, &webp_red);
    prefab_test_write(
            test_loc_here(), strbuf_str(&prefabs_dir), "nothumb.prefab",
            "Empty Thumb", "\"misc\"", 1.0, 1.0, nullptr);

    locus_cleanup(cache_db_cleanup) struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = strbuf_str(&cfg_path),
        .cache_dir = strbuf_str(&cache_dir),
        .default_root = strbuf_str(&root_dir),
        .prefabs_dir = strbuf_str(&prefabs_dir),
        .no_default_root = true,
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));

    asset_id id_altar = assets_uri_id(str_lit("prefab:altar"));
    asset_id id_nothumb = assets_uri_id(str_lit("prefab:nothumb"));
    asset_id id_crate = assets_uri_id(str_lit("fs:default/crate.png"));

    // Query by kind, tag, pack & search text
    locus_cleanup(assets_query_res_free) struct assets_query_res res = {0};
    assets_query(db, (struct assets_query_opts) { .kind = asset_kind_prefab }, &res);
    expect_eq(assets_db_result_count(&res), 2U);

    assets_query(db, (struct assets_query_opts) {
        .kind = asset_kind_prefab,
        .text = str_lit("#temple @prefabs Altar"),
    }, &res);
    expect_eq(assets_db_result_count(&res), 1U);
    expect_eq(assets_db_result_id(&res, 0), id_altar);

    // assets_db_info populates disk_path
    struct assets_info info = {0};
    require(assets_db_info(db, id_altar, &info));
    expect_eq(info.kind, asset_kind_prefab);
    expect(str_ends_with(info.disk_path, str_lit("altar.prefab")));
    expect(file_exists(info.disk_path));

    // Sync & async embedded base64 WebP thumb decode
    locus_cleanup(image_free) struct image thumb = {0};
    require(assets_db_decode_thumb_sync(db, id_altar, &thumb));
    expect_eq(thumb.w, 32U);
    expect_eq(thumb.h, 32U);
    expect_gt(thumb.px[0].r, 180U);
    expect_lt(thumb.px[0].g, 80U);

    struct assets_tex tex = cache_wait_tex(db, id_altar, false, 1U);
    expect_ne(tex.tex, 0U);
    expect(!tex.pending);

    // Missing thumb fails cleanly without crashing
    locus_cleanup(image_free) struct image bad_thumb = {0};
    expect(!assets_db_decode_thumb_sync(db, id_nothumb, &bad_thumb));
    struct assets_tex no_tex = cache_wait_tex(db, id_nothumb, false, 1U);
    expect_eq(no_tex.tex, 0U);
    expect(!no_tex.pending);

    // Overwrite prefab with new green thumb & rescan -> stale disk/GPU thumb evicted
    prefab_test_write(
            test_loc_here(), strbuf_str(&prefabs_dir), "altar.prefab",
            "Emerald Altar", "\"temple\" \"jade\"", 3.0, 2.0, &webp_green);
    require(assets_db_rescan_prefabs(db));

    require(assets_db_info(db, id_altar, &info));
    expect(str_eq(info.name, str_lit("Emerald Altar")));
    expect_eq(info.w, 768U);
    expect(assets_db_has_tag(db, id_altar, str_lit("jade")));

    image_free(&thumb);
    require(assets_db_decode_thumb_sync(db, id_altar, &thumb));
    expect_gt(thumb.px[0].g, 170U);
    expect_lt(thumb.px[0].r, 80U);

    tex = cache_wait_tex(db, id_altar, false, 2U);
    expect_ne(tex.tex, 0U);
    expect(!tex.pending);

    // Delete validation & execution
    expect(!assets_db_delete_prefab(db, asset_id_nil));
    expect(!assets_db_delete_prefab(db, id_crate));
    locus_cleanup(strbuf_free) struct strbuf altar_disk = strbuf_from(info.disk_path);
    expect(assets_db_delete_prefab(db, id_altar));
    expect(!file_exists(strbuf_str(&altar_disk)));
    expect(!assets_db_info(db, id_altar, &info));
    expect(!assets_db_delete_prefab(db, id_altar));

    assets_query(db, (struct assets_query_opts) { .kind = asset_kind_prefab }, &res);
    expect_eq(assets_db_result_count(&res), 1U);
    expect_eq(assets_db_result_id(&res, 0), id_nothumb);
}

static void t_prefab_rescan_same_size_recreate_and_corrupt(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_prefab_reg_XXXXXX");
    require(dir.ok);

    struct str tmp = make_str_cstr(dir.path);
    locus_cleanup(strbuf_free) struct strbuf cfg_path = {0};
    locus_cleanup(strbuf_free) struct strbuf cache_dir = {0};
    locus_cleanup(strbuf_free) struct strbuf prefabs_dir = {0};
    path_join(&cfg_path, tmp, str_lit("assets.cfg"));
    path_join(&cache_dir, tmp, str_lit("cache"));
    path_join(&prefabs_dir, tmp, str_lit("prefabs"));
    require(dir_create_all(strbuf_str(&prefabs_dir)));

    locus_cleanup(image_buf_free) struct image_buf webp_red =
            cache_encode_solid(32, 32, make_rgba(220, 30, 30, 255), image_format_webp);
    locus_cleanup(image_buf_free) struct image_buf webp_green =
            cache_encode_solid(32, 32, make_rgba(30, 210, 40, 255), image_format_webp);
    require(webp_red.data && webp_green.data);

    locus_cleanup(cache_db_cleanup) struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = strbuf_str(&cfg_path),
        .cache_dir = strbuf_str(&cache_dir),
        .prefabs_dir = strbuf_str(&prefabs_dir),
        .no_default_root = true,
    });
    require_not_null(db);

    // 1. Same-size & same-mtime overwrite refreshes name/dim/tags via rescan_prefabs().
    prefab_test_write(
            test_loc_here(), strbuf_str(&prefabs_dir), "box.prefab",
            "Box Alpha", "\"alpha\"", 2.0, 2.0, nullptr);
    locus_cleanup(strbuf_free) struct strbuf box_path = {0};
    path_join(&box_path, strbuf_str(&prefabs_dir), str_lit("box.prefab"));
    struct stat st_first = {0};
    require(expect_eq(stat(strbuf_cstr(&box_path), &st_first), 0));

    require(assets_db_scan_sync(db));
    asset_id id_box = assets_uri_id(str_lit("prefab:box"));
    struct assets_info info = {0};
    require(assets_db_info(db, id_box, &info));
    expect(str_eq(info.name, str_lit("Box Alpha")));
    expect_eq(info.w, 512U);
    expect(assets_db_has_tag(db, id_box, str_lit("alpha")));

    prefab_test_write(
            test_loc_here(), strbuf_str(&prefabs_dir), "box.prefab",
            "Box Omega", "\"omega\"", 3.0, 3.0, nullptr);
    struct stat st_second = {0};
    require(expect_eq(stat(strbuf_cstr(&box_path), &st_second), 0));
    expect_eq(st_second.st_size, st_first.st_size);
    struct timespec times[2] = { st_first.st_atim, st_first.st_mtim };
    require(expect_eq(utimensat(AT_FDCWD, strbuf_cstr(&box_path), times, 0), 0));

    require(assets_db_rescan_prefabs(db));
    require(assets_db_info(db, id_box, &info));
    expect(str_eq(info.name, str_lit("Box Omega")));
    expect_eq(info.w, 768U);
    expect_eq(info.h, 768U);
    expect(assets_db_has_tag(db, id_box, str_lit("omega")));
    expect(!assets_db_has_tag(db, id_box, str_lit("alpha")));

    // 2. External delete -> scan -> recreate same slug -> rescan evicts orphaned disk thumb.
    prefab_test_write(
            test_loc_here(), strbuf_str(&prefabs_dir), "recreate.prefab",
            "Recreated", "\"test\"", 1.0, 1.0, &webp_red);
    require(assets_db_scan_sync(db));
    asset_id id_rec = assets_uri_id(str_lit("prefab:recreate"));

    locus_cleanup(image_free) struct image thumb = {0};
    require(assets_db_decode_thumb_sync(db, id_rec, &thumb));
    expect_gt(thumb.px[0].r, 180U);
    expect_lt(thumb.px[0].g, 80U);
    struct assets_tex tex = cache_wait_tex(db, id_rec, false, 1U);
    expect_ne(tex.tex, 0U);

    locus_cleanup(strbuf_free) struct strbuf rec_path = {0};
    path_join(&rec_path, strbuf_str(&prefabs_dir), str_lit("recreate.prefab"));
    require(file_remove(strbuf_str(&rec_path)));
    require(assets_db_scan_sync(db));
    expect(!assets_db_info(db, id_rec, &info));

    prefab_test_write(
            test_loc_here(), strbuf_str(&prefabs_dir), "recreate.prefab",
            "Recreated", "\"test\"", 1.0, 1.0, &webp_green);
    require(assets_db_rescan_prefabs(db));

    image_free(&thumb);
    require(assets_db_decode_thumb_sync(db, id_rec, &thumb));
    expect_gt(thumb.px[0].g, 170U);
    expect_lt(thumb.px[0].r, 80U);
    tex = cache_wait_tex(db, id_rec, false, 2U);
    expect_ne(tex.tex, 0U);

    // 3. Corrupt .prefab cases & second empty (thumb "") fail silently with zero stderr.
    locus_cleanup(strbuf_free) struct strbuf b64_red = {0};
    b64_encode(webp_red.data, webp_red.len, &b64_red);

    locus_cleanup(strbuf_free) struct strbuf dbl_thumb = {0};
    strbuf_fmt(&dbl_thumb,
            "(prefab (version 1) (name \"Dbl\") (dim 1.0 1.0)"
            " (thumb \"%.*s\") (thumb \"\"))",
            str_fmt(strbuf_str(&b64_red)));

    locus_cleanup(strbuf_free) struct strbuf typed_thumb = {0};
    strbuf_fmt(&typed_thumb,
            "(prefab (version 1) (name \"Typed\") (dim 1.0 1.0) (thumb %%\"%.*s\"))",
            str_fmt(strbuf_str(&b64_red)));

    static const char nul_name[] = "(prefab (version 1) (name \"Bad\0Name\") (dim 1.0 1.0))";
    static const char nul_tag[] =
        "(prefab (version 1) (name \"NulTag\") (tags \"ok\" \"ba\0d\") (dim 1.0 1.0))";

    struct { const char *file; const char *data; size_t len; } cases[] = {
        { "typed_thumb.prefab", strbuf_cstr(&typed_thumb), typed_thumb.len },
        { "bad_b64.prefab", "(prefab (version 1) (name \"BadB64\") (dim 1.0 1.0) (thumb \"!!!bad!!!\"))", 0 },
        { "dbl_thumb.prefab", strbuf_cstr(&dbl_thumb), dbl_thumb.len },
        { "neg_dim.prefab", "(prefab (version 1) (name \"Neg\") (dim -1.0 2.0))", 0 },
        { "nan_dim.prefab", "(prefab (version 1) (name \"Nan\") (dim nan 2.0))", 0 },
        { "inf_dim.prefab", "(prefab (version 1) (name \"Inf\") (dim 1.0 inf))", 0 },
        { "nul_name.prefab", nul_name, sizeof(nul_name) - 1U },
        { "nul_tag.prefab", nul_tag, sizeof(nul_tag) - 1U },
        { "trunc.prefab", "(prefab (version 1) (name \"Trunc\") (dim 1.0", 0 },
        { "trail.prefab", "(prefab (version 1) (name \"Trail\") (dim 1.0 1.0)) extra", 0 },
        { "bad_esc.prefab", "(prefab (version 1) (name \"\\q\") (dim 1.0 1.0))", 0 },
    };

    for (size_t i = 0; i < array_len(cases); ++i) {
        locus_cleanup(strbuf_free) struct strbuf p = {0};
        path_join(&p, strbuf_str(&prefabs_dir), make_str_cstr(cases[i].file));
        size_t len = cases[i].len ? cases[i].len : strlen(cases[i].data);
        test_write_file(test_loc_here(), strbuf_cstr(&p), cases[i].data, len);
    }

    char err[256] = {0};
    test_stderr_clear();
    require(assets_db_rescan_prefabs(db));

    expect(!assets_db_info(db, assets_uri_id(str_lit("prefab:neg_dim")), &info));
    expect(!assets_db_info(db, assets_uri_id(str_lit("prefab:nan_dim")), &info));
    expect(!assets_db_info(db, assets_uri_id(str_lit("prefab:inf_dim")), &info));
    expect(!assets_db_info(db, assets_uri_id(str_lit("prefab:nul_name")), &info));
    expect(!assets_db_info(db, assets_uri_id(str_lit("prefab:trunc")), &info));
    expect(!assets_db_info(db, assets_uri_id(str_lit("prefab:trail")), &info));
    expect(!assets_db_info(db, assets_uri_id(str_lit("prefab:bad_esc")), &info));

    asset_id id_nultag = assets_uri_id(str_lit("prefab:nul_tag"));
    require(assets_db_info(db, id_nultag, &info));
    expect(assets_db_has_tag(db, id_nultag, str_lit("ok")));
    struct str tag_out[4] = {0};
    expect_eq(assets_db_asset_tags(db, id_nultag, tag_out, 4, nullptr), 1U);

    image_free(&thumb);
    require(assets_db_decode_thumb_sync(db, assets_uri_id(str_lit("prefab:typed_thumb")), &thumb));
    expect_eq(thumb.w, 32U);
    expect_eq(thumb.h, 32U);
    expect_gt(thumb.px[0].r, 180U);
    expect_lt(thumb.px[0].g, 80U);

    image_free(&thumb);
    expect(!assets_db_decode_thumb_sync(db, assets_uri_id(str_lit("prefab:bad_b64")), &thumb));
    expect(!assets_db_decode_thumb_sync(db, assets_uri_id(str_lit("prefab:dbl_thumb")), &thumb));
    expect_eq(cache_wait_tex(db, assets_uri_id(str_lit("prefab:bad_b64")), false, 3U).tex, 0U);
    expect_eq(cache_wait_tex(db, assets_uri_id(str_lit("prefab:dbl_thumb")), false, 4U).tex, 0U);
    expect_eq(test_stderr_read(err, sizeof(err)), 0U);
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case prefab_tests[] = {
    test_case(prefab_scan_and_incremental),
    test_case(prefab_db_thumb_query_rescan_delete),
    test_case(prefab_rescan_same_size_recreate_and_corrupt),
};
