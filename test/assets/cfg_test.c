/* cfg_test.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void cfg_check_user_tags_sync(
        struct test_loc loc, const struct assets_cfg *cfg)
{
    test_scope_push(loc, "user_tags=%zu", cfg->user_tags.len);
    expect_eq(cfg->user_tag_map.len, cfg->user_tags.len);
    for (size_t i = 0; i < cfg->user_tags.len; ++i) {
        const struct assets_user_tag_cfg *u = &cfg->user_tags.v[i];
        struct htable_ret r = htable_get(&cfg->user_tag_map, u->id);
        expect(r.ok);
        expect_eq(r.value, i + 1U);
    }
    test_scope_pop();
}

static void cfg_check_invalid_mem(
        struct test_loc loc, const char *label, const char *src)
{
    test_scope_push(loc, "case=%s", label);
    test_stderr_clear();

    locus_cleanup(assets_cfg_free) struct assets_cfg cfg = {0};
    assets_cfg_init(&cfg, str_lit("/tmp/orig_root"));
    cfg.tile_size = 72;

    expect(!assets_cfg_load_mem(&cfg, make_str_cstr(label), make_str_cstr(src)));
    expect_eq(cfg.tile_size, 72);
    expect_eq(cfg.roots.len, 1U);
    expect(str_eq(strbuf_str(&cfg.roots.v[0].path), str_lit("/tmp/orig_root")));
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// tests
// -----------------------------------------------------------------------------

static void t_cfg_roundtrip_mem_and_disk(void)
{
    locus_cleanup(assets_cfg_free) struct assets_cfg cfg = {0};
    assets_cfg_init(&cfg, str_lit("/tmp/locus_default_assets"));
    expect_eq(cfg.roots.len, 1U);
    require(cfg.roots.len == 1U);
    expect(cfg.roots.v[0].implicit);
    expect(cfg.roots.v[0].enabled);

    cfg.tile_size = 96;
    struct assets_root_cfg extra = {
        .id = strbuf_from(str_lit("2mt")),
        .path = strbuf_from(str_lit("/data/2mt_packs")),
        .default_kind = asset_kind_floor,
        .enabled = false,
        .implicit = false,
    };
    arr_push(&cfg.roots, extra);

    assets_cfg_set_pack_disabled(&cfg, str_lit("pack_alpha"), true);
    assets_cfg_set_pack_disabled(&cfg, str_lit("pack_beta"), true);

    struct str fav1 = str_lit("dd:pack_alpha/textures/objects/chair.png");
    struct str fav2 = str_lit("fs:2mt/floors/stone.png");
    expect(assets_cfg_toggle_favorite(&cfg, assets_uri_id(fav1), fav1));
    expect(assets_cfg_toggle_favorite(&cfg, assets_uri_id(fav2), fav2));

    const struct str tags1[] = { str_lit("wood"), str_lit("furniture") };
    const struct str tags2[] = { str_lit("stone") };
    assets_cfg_set_user_tags(&cfg, assets_uri_id(fav1), fav1, tags1, array_len(tags1));
    assets_cfg_set_user_tags(&cfg, assets_uri_id(fav2), fav2, tags2, array_len(tags2));
    cfg_check_user_tags_sync(test_loc_here(), &cfg);

    // Memory save -> load round-trip
    locus_cleanup(strbuf_free) struct strbuf saved = {0};
    require(assets_cfg_save_mem(&cfg, &saved));

    locus_cleanup(assets_cfg_free) struct assets_cfg loaded = {0};
    assets_cfg_init(&loaded, str_lit("/tmp/locus_default_assets"));
    require(assets_cfg_load_mem(&loaded, str_lit("mem"), strbuf_str(&saved)));

    expect_eq(loaded.tile_size, 96);
    expect_eq(loaded.roots.len, 2U);
    require(loaded.roots.len == 2U);
    expect(str_eq(strbuf_str(&loaded.roots.v[0].id), str_lit("default")));
    expect(loaded.roots.v[0].implicit);
    expect(loaded.roots.v[0].enabled);
    expect(str_eq(strbuf_str(&loaded.roots.v[1].id), str_lit("2mt")));
    expect_eq(loaded.roots.v[1].default_kind, asset_kind_floor);
    expect(!loaded.roots.v[1].enabled);
    expect(!loaded.roots.v[1].implicit);

    expect(assets_cfg_is_pack_disabled(&loaded, str_lit("pack_alpha")));
    expect(assets_cfg_is_pack_disabled(&loaded, str_lit("pack_beta")));
    expect(!assets_cfg_is_pack_disabled(&loaded, str_lit("pack_gamma")));

    expect_eq(loaded.favorite_uris.len, 2U);
    expect(hset_test(loaded.favorites, assets_uri_id(fav1)));
    expect(hset_test(loaded.favorites, assets_uri_id(fav2)));

    cfg_check_user_tags_sync(test_loc_here(), &loaded);
    expect_eq(loaded.user_tags.len, 2U);
    require(loaded.user_tags.len == 2U);
    expect_eq(loaded.user_tags.v[0].tags.len, 2U);
    expect(str_eq(strbuf_str(&loaded.user_tags.v[0].tags.v[0]), str_lit("wood")));
    expect(str_eq(strbuf_str(&loaded.user_tags.v[0].tags.v[1]), str_lit("furniture")));

    // Disk save (nested dir creation) -> disk load round-trip
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_cfg_XXXXXX");
    require(dir.ok);

    locus_cleanup(strbuf_free) struct strbuf cfg_path = {0};
    path_join(&cfg_path, make_str_cstr(dir.path), str_lit("sub/nested/assets.cfg"));
    require(assets_cfg_save(&cfg, strbuf_str(&cfg_path)));
    expect(file_exists(strbuf_str(&cfg_path)));

    locus_cleanup(assets_cfg_free) struct assets_cfg disk = {0};
    assets_cfg_init(&disk, str_lit("/tmp/locus_default_assets"));
    require(assets_cfg_load(&disk, strbuf_str(&cfg_path)));
    expect_eq(disk.tile_size, 96);
    expect_eq(disk.roots.len, 2U);
    expect(assets_cfg_is_pack_disabled(&disk, str_lit("pack_alpha")));
    expect(hset_test(disk.favorites, assets_uri_id(fav2)));
    cfg_check_user_tags_sync(test_loc_here(), &disk);
}

static void t_cfg_mutations_and_default_root(void)
{
    locus_cleanup(assets_cfg_free) struct assets_cfg cfg = {0};
    assets_cfg_init(&cfg, str_lit("/tmp/implicit_root"));

    // Loading a config that omits "default" preserves implicit default_root.
    const char *minimal =
        "(assets\n"
        "  (version 1)\n"
        "  (tile_size 64)\n"
        "  (roots (root (id \"custom\") (path \"/opt/assets\") (kind wall) (enabled true)))\n"
        ")\n";
    require(assets_cfg_load_mem(&cfg, str_lit("minimal"), make_str_cstr(minimal)));
    expect_eq(cfg.roots.len, 2U);
    require(cfg.roots.len == 2U);
    expect(str_eq(strbuf_str(&cfg.roots.v[0].id), str_lit("default")));
    expect(cfg.roots.v[0].implicit);
    expect(str_eq(strbuf_str(&cfg.roots.v[1].id), str_lit("custom")));
    expect(!cfg.roots.v[1].implicit);

    // Disabled packs add/remove
    assets_cfg_set_pack_disabled(&cfg, str_lit("p1"), true);
    assets_cfg_set_pack_disabled(&cfg, str_lit("p1"), true);
    expect_eq(cfg.disabled_packs.len, 1U);
    expect(assets_cfg_is_pack_disabled(&cfg, str_lit("p1")));
    assets_cfg_set_pack_disabled(&cfg, str_lit("p1"), false);
    expect_eq(cfg.disabled_packs.len, 0U);
    expect(!assets_cfg_is_pack_disabled(&cfg, str_lit("p1")));

    // Favorites toggle on -> off -> on
    struct str uri = str_lit("dd:p1/a.png");
    asset_id id = assets_uri_id(uri);
    expect(assets_cfg_toggle_favorite(&cfg, id, uri));
    expect(hset_test(cfg.favorites, id));
    expect_eq(cfg.favorite_uris.len, 1U);
    expect(!assets_cfg_toggle_favorite(&cfg, id, uri));
    expect(!hset_test(cfg.favorites, id));
    expect_eq(cfg.favorite_uris.len, 0U);
    expect(assets_cfg_toggle_favorite(&cfg, id, uri));
    expect(hset_test(cfg.favorites, id));

    // User tags CRUD: insert 3, update middle, delete first -> indices re-synced
    struct str u0 = str_lit("dd:p1/0.png");
    struct str u1 = str_lit("dd:p1/1.png");
    struct str u2 = str_lit("dd:p1/2.png");
    const struct str t0[] = { str_lit(" a "), str_lit(""), str_lit("a"), str_lit("b") };
    const struct str t1[] = { str_lit("c") };
    const struct str t2[] = { str_lit("d") };
    assets_cfg_set_user_tags(&cfg, assets_uri_id(u0), u0, t0, array_len(t0));
    assets_cfg_set_user_tags(&cfg, assets_uri_id(u1), u1, t1, array_len(t1));
    assets_cfg_set_user_tags(&cfg, assets_uri_id(u2), u2, t2, array_len(t2));
    expect_eq(cfg.user_tags.len, 3U);
    require(cfg.user_tags.len == 3U);
    expect_eq(cfg.user_tags.v[0].tags.len, 2U); // trimmed & deduplicated
    cfg_check_user_tags_sync(test_loc_here(), &cfg);

    // Update u1
    const struct str t1_new[] = { str_lit("c2"), str_lit("c3") };
    assets_cfg_set_user_tags(&cfg, assets_uri_id(u1), u1, t1_new, array_len(t1_new));
    expect_eq(cfg.user_tags.len, 3U);
    expect_eq(cfg.user_tags.v[1].tags.len, 2U);
    cfg_check_user_tags_sync(test_loc_here(), &cfg);

    // Delete u0 (shifts u1, u2 and updates user_tag_map)
    assets_cfg_set_user_tags(&cfg, assets_uri_id(u0), u0, nullptr, 0);
    expect_eq(cfg.user_tags.len, 2U);
    expect(!htable_get(&cfg.user_tag_map, assets_uri_id(u0)).ok);
    cfg_check_user_tags_sync(test_loc_here(), &cfg);
}

static void t_cfg_unknown_and_malformed(void)
{
    const char *fwd =
        "(other_section (x 1 2))\n"
        "(assets\n"
        "  (version 1)\n"
        "  (future_flag true (nested 42 \"abc\"))\n"
        "  (tile_size 80)\n"
        "  (roots\n"
        "    (future_root_meta 123)\n"
        "    (root (id \"r1\") (path \"/tmp/r1\") (kind portal) (enabled false) (unknown_field 99)))\n"
        "  (user_tags\n"
        "    (unknown_item 1)\n"
        "    (asset \"dd:r1/door.png\" \"door\" \"wood\")))\n";

    locus_cleanup(assets_cfg_free) struct assets_cfg cfg = {0};
    assets_cfg_init(&cfg, str_nil());
    require(assets_cfg_load_mem(&cfg, str_lit("fwd"), make_str_cstr(fwd)));
    expect_eq(cfg.tile_size, 80);
    expect_eq(cfg.roots.len, 1U);
    require(cfg.roots.len == 1U);
    expect_eq(cfg.roots.v[0].default_kind, asset_kind_portal);
    expect(!cfg.roots.v[0].enabled);
    expect_eq(cfg.user_tags.len, 1U);
    require(cfg.user_tags.len == 1U);
    expect_eq(cfg.user_tags.v[0].tags.len, 2U);

    cfg_check_invalid_mem(test_loc_here(), "unclosed", "(assets (version 1)");
    cfg_check_invalid_mem(test_loc_here(), "extra_close", "(assets (version 1)))");
    cfg_check_invalid_mem(test_loc_here(), "bare_atom", "assets");
    cfg_check_invalid_mem(test_loc_here(), "bad_version_0", "(assets (version 0))");
    cfg_check_invalid_mem(test_loc_here(), "bad_version_2", "(assets (version 2))");
    cfg_check_invalid_mem(test_loc_here(), "neg_tile_size", "(assets (tile_size -5))");
    cfg_check_invalid_mem(test_loc_here(), "bad_kind", "(assets (roots (root (id \"a\") (path \"/a\") (kind bogus))))");
    cfg_check_invalid_mem(test_loc_here(), "empty_root_id", "(assets (roots (root (id \"\") (path \"/a\"))))");
    cfg_check_invalid_mem(test_loc_here(), "missing_root_path", "(assets (roots (root (id \"a\"))))");
    cfg_check_invalid_mem(test_loc_here(), "bad_disabled", "(assets (disabled_packs 123))");
    cfg_check_invalid_mem(test_loc_here(), "bad_favorites", "(assets (favorites 123))");
    cfg_check_invalid_mem(test_loc_here(), "empty_user_tag_uri", "(assets (user_tags (asset \"\" \"t\")))");
    cfg_check_invalid_mem(test_loc_here(), "empty_asset_form", "(assets (user_tags (asset)))");

    test_stderr_clear();
    expect(!assets_cfg_load(&cfg, str_lit("/tmp/nonexistent_locus_cfg_12345.cfg")));
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case cfg_tests[] = {
    test_case(cfg_roundtrip_mem_and_disk),
    test_case(cfg_mutations_and_default_root),
    test_case(cfg_unknown_and_malformed),
};
