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
    test_scope_push(loc, "user_tags=%zu", cfg->user_tags.list.len);
    expect_eq(cfg->user_tags.map.len, cfg->user_tags.list.len);
    for (size_t i = 0; i < cfg->user_tags.list.len; ++i) {
        const struct assets_user_tag_cfg *u = &cfg->user_tags.list.v[i];
        struct htable_ret r = htable_get(&cfg->user_tags.map, u->id);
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

    expect(assets_cfg_toggle_favorite_pack(&cfg, str_lit("pack_alpha")));
    expect(assets_cfg_toggle_favorite_pack(&cfg, str_lit("Pack_Beta")));
    expect(assets_cfg_is_favorite_pack(&cfg, str_lit("pack_alpha")));
    expect(assets_cfg_is_favorite_pack(&cfg, str_lit("Pack_Beta")));
    expect(!assets_cfg_is_favorite_pack(&cfg, str_lit("pack_beta"))); // exact pack_id match
    expect(!assets_cfg_toggle_favorite_pack(&cfg, str_lit("")));

    expect(assets_cfg_toggle_favorite_tag(&cfg, str_lit("Stone")));
    expect(assets_cfg_toggle_favorite_tag(&cfg, str_lit("wood")));
    expect(assets_cfg_is_favorite_tag(&cfg, str_lit("stone")));
    expect(assets_cfg_is_favorite_tag(&cfg, str_lit("WOOD")));
    expect(!assets_cfg_is_favorite_tag(&cfg, str_lit("moss")));

    const struct str tags1[] = { str_lit("wood"), str_lit("furniture") };
    const struct str tags2[] = { str_lit("stone") };
    assets_cfg_set_user_tags(&cfg, assets_uri_id(fav1), fav1, tags1, array_len(tags1));
    assets_cfg_set_user_tags(&cfg, assets_uri_id(fav2), fav2, tags2, array_len(tags2));
    cfg_check_user_tags_sync(test_loc_here(), &cfg);

    // Memory save -> load round-trip
    locus_cleanup(strbuf_free) struct strbuf saved = {0};
    require(assets_cfg_save_mem(&cfg, &saved));
    expect(!str_contains(strbuf_str(&saved), str_lit("(ui")));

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

    expect_eq(loaded.fav.uris.len, 2U);
    expect(hset_test(loaded.fav.set, assets_uri_id(fav1)));
    expect(hset_test(loaded.fav.set, assets_uri_id(fav2)));

    expect_eq(loaded.fav.packs.len, 2U);
    expect(assets_cfg_is_favorite_pack(&loaded, str_lit("pack_alpha")));
    expect(assets_cfg_is_favorite_pack(&loaded, str_lit("Pack_Beta")));
    expect(!assets_cfg_is_favorite_pack(&loaded, str_lit("pack_beta")));
    expect(!assets_cfg_toggle_favorite_pack(&loaded, str_lit("pack_alpha")));
    expect(!assets_cfg_is_favorite_pack(&loaded, str_lit("pack_alpha")));
    expect_eq(loaded.fav.packs.len, 1U);

    expect_eq(loaded.fav.tags.len, 2U);
    expect(assets_cfg_is_favorite_tag(&loaded, str_lit("stone")));
    expect(assets_cfg_is_favorite_tag(&loaded, str_lit("wood")));
    expect(!assets_cfg_toggle_favorite_tag(&loaded, str_lit("STONE")));
    expect(!assets_cfg_is_favorite_tag(&loaded, str_lit("stone")));
    expect_eq(loaded.fav.tags.len, 1U);

    cfg_check_user_tags_sync(test_loc_here(), &loaded);
    expect_eq(loaded.user_tags.list.len, 2U);
    require(loaded.user_tags.list.len == 2U);
    expect_eq(loaded.user_tags.list.v[0].tags.len, 2U);
    expect(str_eq(strbuf_str(&loaded.user_tags.list.v[0].tags.v[0]), str_lit("wood")));
    expect(str_eq(strbuf_str(&loaded.user_tags.list.v[0].tags.v[1]), str_lit("furniture")));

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
    expect(assets_cfg_is_favorite_pack(&disk, str_lit("pack_alpha")));
    expect(assets_cfg_is_favorite_pack(&disk, str_lit("Pack_Beta")));
    expect(hset_test(disk.fav.set, assets_uri_id(fav2)));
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
    expect(hset_test(cfg.fav.set, id));
    expect_eq(cfg.fav.uris.len, 1U);
    expect(!assets_cfg_toggle_favorite(&cfg, id, uri));
    expect(!hset_test(cfg.fav.set, id));
    expect_eq(cfg.fav.uris.len, 0U);
    expect(assets_cfg_toggle_favorite(&cfg, id, uri));
    expect(hset_test(cfg.fav.set, id));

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
    expect_eq(cfg.user_tags.list.len, 3U);
    require(cfg.user_tags.list.len == 3U);
    expect_eq(cfg.user_tags.list.v[0].tags.len, 2U); // trimmed & deduplicated
    cfg_check_user_tags_sync(test_loc_here(), &cfg);

    // Update u1
    const struct str t1_new[] = { str_lit("c2"), str_lit("c3") };
    assets_cfg_set_user_tags(&cfg, assets_uri_id(u1), u1, t1_new, array_len(t1_new));
    expect_eq(cfg.user_tags.list.len, 3U);
    expect_eq(cfg.user_tags.list.v[1].tags.len, 2U);
    cfg_check_user_tags_sync(test_loc_here(), &cfg);

    // Delete u0 (shifts u1, u2 and updates user_tags.map)
    assets_cfg_set_user_tags(&cfg, assets_uri_id(u0), u0, nullptr, 0);
    expect_eq(cfg.user_tags.list.len, 2U);
    expect(!htable_get(&cfg.user_tags.map, assets_uri_id(u0)).ok);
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
    expect_eq(cfg.user_tags.list.len, 1U);
    require(cfg.user_tags.list.len == 1U);
    expect_eq(cfg.user_tags.list.v[0].tags.len, 2U);

    cfg_check_invalid_mem(test_loc_here(), "unclosed", "(assets (version 1)");
    cfg_check_invalid_mem(test_loc_here(), "extra_close", "(assets (version 1)))");
    cfg_check_invalid_mem(test_loc_here(), "bare_atom", "assets");
    cfg_check_invalid_mem(test_loc_here(), "bad_version_0", "(assets (version 0))");
    cfg_check_invalid_mem(test_loc_here(), "bad_version_2", "(assets (version 2))");
    cfg_check_invalid_mem(test_loc_here(), "neg_tile_size", "(assets (tile_size -5))");
    cfg_check_invalid_mem(test_loc_here(), "bad_kind", "(assets (roots (root (id \"a\") (path \"/a\") (kind bogus))))");
    cfg_check_invalid_mem(test_loc_here(), "empty_root_id", "(assets (roots (root (id \"\") (path \"/a\"))))");
    cfg_check_invalid_mem(test_loc_here(), "ctrl_nl_root_id", "(assets (roots (root (id \"bad\\nid\") (path \"/a\"))))");
    cfg_check_invalid_mem(test_loc_here(), "ctrl_tab_root_id", "(assets (roots (root (id \"bad\\tid\") (path \"/a\"))))");
    cfg_check_invalid_mem(test_loc_here(), "missing_root_path", "(assets (roots (root (id \"a\"))))");
    cfg_check_invalid_mem(test_loc_here(), "bad_disabled", "(assets (disabled_packs 123))");
    cfg_check_invalid_mem(test_loc_here(), "bad_favorites", "(assets (favorites 123))");
    cfg_check_invalid_mem(test_loc_here(), "bad_favorite_packs", "(assets (favorite_packs 123))");
    cfg_check_invalid_mem(test_loc_here(), "empty_user_tag_uri", "(assets (user_tags (asset \"\" \"t\")))");
    cfg_check_invalid_mem(test_loc_here(), "empty_asset_form", "(assets (user_tags (asset)))");

    test_stderr_clear();
    expect(!assets_cfg_load(&cfg, str_lit("/tmp/nonexistent_locus_cfg_12345.cfg")));
}

static void t_cfg_ui_state_roundtrip_and_validation(void)
{
    locus_cleanup(assets_cfg_free) struct assets_cfg cfg = {0};
    assets_cfg_init(&cfg, str_lit("/tmp/locus_ui_default"));

    // Untouched default UI omits (ui ...) completely.
    locus_cleanup(strbuf_free) struct strbuf empty_saved = {0};
    require(assets_cfg_save_mem(&cfg, &empty_saved));
    expect(!str_contains(strbuf_str(&empty_saved), str_lit("(ui")));

    // Populate full UI state and round-trip via memory and disk.
    cfg.ui.kind = asset_kind_object;
    cfg.ui.favorites_only = true;
    cfg.ui.colorable_only = true;
    cfg.ui.wide_tiles = true;
    strbuf_set_cstr(&cfg.ui.search, "oak -burnt");
    cfg.ui.tags.open = true;
    cfg.ui.tags.list_h = 220;
    cfg.ui.tags.only.fav = true;
    cfg.ui.tags.only.selected = false;
    cfg.ui.tags.only.relevant = true;
    strbuf_set_cstr(&cfg.ui.tags.search, "sto");
    arr_push(&cfg.ui.tags.active, strbuf_from(str_lit("stone")));
    arr_push(&cfg.ui.tags.active, strbuf_from(str_lit("wood")));
    cfg.ui.packs.open = false;
    cfg.ui.packs.list_h = 180;
    cfg.ui.packs.only.fav = false;
    cfg.ui.packs.only.selected = true;
    cfg.ui.packs.only.relevant = false;
    strbuf_set_cstr(&cfg.ui.packs.search, "core");
    arr_push(&cfg.ui.packs.active, strbuf_from(str_lit("core_pack")));
    arr_push(&cfg.ui.packs.active, strbuf_from(str_lit("Core_Pack")));

    // Verify assets_ui_cfg_copy (deep copy + self-copy).
    locus_cleanup(assets_ui_cfg_free) struct assets_ui_cfg copy = {0};
    assets_ui_cfg_copy(&copy, &cfg.ui);
    assets_ui_cfg_copy(&copy, &copy);
    expect_eq(copy.kind, asset_kind_object);
    expect(copy.wide_tiles);
    expect_str_eq(strbuf_cstr(&copy.search), "oak -burnt");
    expect_eq(copy.tags.list_h, 220);
    expect_str_eq(strbuf_cstr(&copy.tags.search), "sto");
    expect_eq(copy.tags.active.len, 2U);
    expect_str_eq(strbuf_cstr(&copy.packs.search), "core");
    expect_eq(copy.packs.active.len, 2U);

    locus_cleanup(strbuf_free) struct strbuf saved = {0};
    require(assets_cfg_save_mem(&cfg, &saved));
    expect(str_contains(strbuf_str(&saved), str_lit("(ui")));

    locus_cleanup(assets_cfg_free) struct assets_cfg loaded = {0};
    assets_cfg_init(&loaded, str_lit("/tmp/locus_ui_default"));
    require(assets_cfg_load_mem(&loaded, str_lit("ui_mem"), strbuf_str(&saved)));
    expect_eq(loaded.ui.kind, asset_kind_object);
    expect(loaded.ui.favorites_only);
    expect(loaded.ui.colorable_only);
    expect(loaded.ui.wide_tiles);
    expect_str_eq(strbuf_cstr(&loaded.ui.search), "oak -burnt");
    expect(loaded.ui.tags.open);
    expect_eq(loaded.ui.tags.list_h, 220);
    expect(loaded.ui.tags.only.fav);
    expect(!loaded.ui.tags.only.selected);
    expect(loaded.ui.tags.only.relevant);
    expect_str_eq(strbuf_cstr(&loaded.ui.tags.search), "sto");
    require(expect_eq(loaded.ui.tags.active.len, 2U));
    expect_str_eq(strbuf_cstr(&loaded.ui.tags.active.v[0]), "stone");
    expect_str_eq(strbuf_cstr(&loaded.ui.tags.active.v[1]), "wood");
    expect(!loaded.ui.packs.open);
    expect_eq(loaded.ui.packs.list_h, 180);
    expect(!loaded.ui.packs.only.fav);
    expect(loaded.ui.packs.only.selected);
    expect(!loaded.ui.packs.only.relevant);
    expect_str_eq(strbuf_cstr(&loaded.ui.packs.search), "core");
    require(expect_eq(loaded.ui.packs.active.len, 2U));
    expect_str_eq(strbuf_cstr(&loaded.ui.packs.active.v[0]), "core_pack");
    expect_str_eq(strbuf_cstr(&loaded.ui.packs.active.v[1]), "Core_Pack");

    // Forward-compat unknown keys + active dedup (CI for tags, case-sensitive for packs).
    const char *fwd_ui =
        "(assets\n"
        "  (version 1)\n"
        "  (ui\n"
        "    (kind nil)\n"
        "    (favorites_only false)\n"
        "    (unknown_ui_key 42 \"x\")\n"
        "    (tags\n"
        "      (open true)\n"
        "      (height 190)\n"
        "      (future_tag_opt true)\n"
        "      (active \" Stone \" \"\" \"stone\" \"Wood\"))\n"
        "    (packs\n"
        "      (open true)\n"
        "      (future_pack_opt (nested 1))\n"
        "      (active \"p1\" \"\" \"p1\" \"P1\"))))\n";
    locus_cleanup(assets_cfg_free) struct assets_cfg fwd = {0};
    assets_cfg_init(&fwd, str_nil());
    require(assets_cfg_load_mem(&fwd, str_lit("fwd_ui"), make_str_cstr(fwd_ui)));
    expect_eq(fwd.ui.kind, asset_kind_nil);
    expect(!fwd.ui.favorites_only);
    expect(fwd.ui.tags.open);
    expect_eq(fwd.ui.tags.list_h, 190);
    require(expect_eq(fwd.ui.tags.active.len, 2U));
    expect_str_eq(strbuf_cstr(&fwd.ui.tags.active.v[0]), "Stone");
    expect_str_eq(strbuf_cstr(&fwd.ui.tags.active.v[1]), "Wood");
    expect(fwd.ui.packs.open);
    require(expect_eq(fwd.ui.packs.active.len, 2U));
    expect_str_eq(strbuf_cstr(&fwd.ui.packs.active.v[0]), "p1");
    expect_str_eq(strbuf_cstr(&fwd.ui.packs.active.v[1]), "P1");

    // Duplicate (ui ...) form replaces rather than merging into the first.
    const char *dup_ui =
        "(assets\n"
        "  (version 1)\n"
        "  (ui\n"
        "    (kind object)\n"
        "    (favorites_only true)\n"
        "    (tags (open true) (height 240) (active \"old_tag\"))\n"
        "    (packs (open true) (active \"old_pack\")))\n"
        "  (ui\n"
        "    (kind wall)\n"
        "    (tags (active \"new_tag\"))))\n";
    locus_cleanup(assets_cfg_free) struct assets_cfg dup = {0};
    assets_cfg_init(&dup, str_nil());
    require(assets_cfg_load_mem(&dup, str_lit("dup_ui"), make_str_cstr(dup_ui)));
    expect_eq(dup.ui.kind, asset_kind_wall);
    expect(!dup.ui.favorites_only);
    expect(!dup.ui.tags.open);
    expect_eq(dup.ui.tags.list_h, 0);
    require(expect_eq(dup.ui.tags.active.len, 1U));
    expect_str_eq(strbuf_cstr(&dup.ui.tags.active.v[0]), "new_tag");
    expect(!dup.ui.packs.open);
    expect_eq(dup.ui.packs.active.len, 0U);

    // Malformed (ui ...) cases fail cleanly.
    cfg_check_invalid_mem(test_loc_here(), "ui_bad_kind", "(assets (ui (kind bogus)))");
    cfg_check_invalid_mem(test_loc_here(), "ui_neg_tags_h", "(assets (ui (tags (height -10))))");
    cfg_check_invalid_mem(test_loc_here(), "ui_neg_packs_h", "(assets (ui (packs (height -1))))");
    cfg_check_invalid_mem(test_loc_here(), "ui_bad_open", "(assets (ui (tags (open 123))))");
    cfg_check_invalid_mem(test_loc_here(), "ui_bad_active", "(assets (ui (packs (active 123))))");

    // assets_db_has_tag & assets_db_user_tags cover catalog + user tags cleanly.
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_db_tags_XXXXXX");
    require(dir.ok);
    locus_cleanup(strbuf_free) struct strbuf root = {0};
    path_join(&root, make_str_cstr(dir.path), str_lit("root"));
    require(dir_create_all(strbuf_str(&root)));

    locus_cleanup(strbuf_free) struct strbuf img_path = {0};
    path_join(&img_path, strbuf_str(&root), str_lit("crate.png"));
    struct image img = image_new(8, 8);
    require(image_save(&img, strbuf_str(&img_path)));
    image_free(&img);

    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .default_root = strbuf_str(&root),
        .no_default_root = true,
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));

    locus_cleanup(assets_query_res_free) struct assets_query_res qr = {0};
    assets_query(db, (struct assets_query_opts) {0}, &qr);
    require(expect_eq(assets_db_result_count(&qr), 1U));
    asset_id aid = assets_db_result_id(&qr, 0);

    expect(!assets_db_has_tag(db, aid, str_lit("custom")));
    expect_eq(assets_db_user_tags(db, aid, nullptr, 0), 0U);

    const struct str utags[] = { str_lit("Custom"), str_lit("Hero") };
    require(assets_db_set_user_tags(db, aid, utags, array_len(utags)));
    expect(assets_db_has_tag(db, aid, str_lit(" custom ")));
    expect(assets_db_has_tag(db, aid, str_lit("HERO")));
    expect(!assets_db_has_tag(db, aid, str_lit("missing")));

    expect_eq(assets_db_user_tags(db, aid, nullptr, 0), 2U);
    struct str got_ut[4] = {0};
    expect_eq(assets_db_user_tags(db, aid, got_ut, array_len(got_ut)), 2U);
    expect(str_eq(got_ut[0], str_lit("Custom")));
    expect(str_eq(got_ut[1], str_lit("Hero")));
    assets_db_free(db);
}

static void t_cfg_ui_profiles_roundtrip_and_db(void)
{
    locus_cleanup(assets_cfg_free) struct assets_cfg cfg = {0};
    assets_cfg_init(&cfg, str_lit("/tmp/locus_prof_default"));

    // Empty context resolves to default &cfg.ui; missing tool context returns nullptr.
    expect_eq(assets_cfg_ui_for(&cfg, str_nil()), &cfg.ui);
    expect_null(assets_cfg_ui_for(&cfg, str_lit("brush")));

    locus_cleanup(assets_ui_cfg_free) struct assets_ui_cfg def_ui = {
        .kind = asset_kind_object,
        .search = strbuf_from(str_lit("barrel")),
    };
    assets_cfg_set_ui_for(&cfg, str_nil(), &def_ui);
    expect_eq(cfg.ui.kind, asset_kind_object);
    expect_str_eq(strbuf_cstr(&cfg.ui.search), "barrel");

    locus_cleanup(assets_ui_cfg_free) struct assets_ui_cfg area_ui = {
        .kind = asset_kind_floor,
        .favorites_only = true,
        .fuzzy_threshold = 0.8f,
        .search = strbuf_from(str_lit("cobble")),
        .tags = { .open = true, .list_h = 160 },
    };
    arr_push(&area_ui.tags.active, strbuf_from(str_lit("stone")));
    assets_cfg_set_ui_for(&cfg, str_lit("area"), &area_ui);

    locus_cleanup(assets_ui_cfg_free) struct assets_ui_cfg brush_ui = {
        .kind = asset_kind_path,
        .colorable_only = true,
        .packs = { .open = true, .only = { .fav = true } },
    };
    arr_push(&brush_ui.packs.active, strbuf_from(str_lit("core_pack")));
    assets_cfg_set_ui_for(&cfg, str_lit("brush"), &brush_ui);

    // Overwrite and self-alias update cleanly without duplicating entries.
    brush_ui.favorites_only = true;
    assets_cfg_set_ui_for(&cfg, str_lit("brush"), &brush_ui);
    assets_cfg_set_ui_for(&cfg, str_lit("area"), assets_cfg_ui_for(&cfg, str_lit("area")));
    expect_eq(cfg.profiles.len, 2U);

    locus_cleanup(strbuf_free) struct strbuf saved = {0};
    require(assets_cfg_save_mem(&cfg, &saved));
    expect(str_contains(strbuf_str(&saved), str_lit("(ui-profiles")));
    expect(str_contains(strbuf_str(&saved), str_lit("(profile \"area\"")));
    expect(str_contains(strbuf_str(&saved), str_lit("(profile \"brush\"")));

    locus_cleanup(assets_cfg_free) struct assets_cfg loaded = {0};
    assets_cfg_init(&loaded, str_lit("/tmp/locus_prof_default"));
    require(assets_cfg_load_mem(&loaded, str_lit("prof_mem"), strbuf_str(&saved)));

    expect_eq(loaded.ui.kind, asset_kind_object);
    expect_str_eq(strbuf_cstr(&loaded.ui.search), "barrel");
    expect_eq(loaded.profiles.len, 2U);

    const struct assets_ui_cfg *l_area = assets_cfg_ui_for(&loaded, str_lit("area"));
    require_not_null(l_area);
    expect_eq(l_area->kind, asset_kind_floor);
    expect(l_area->favorites_only);
    expect_near(l_area->fuzzy_threshold, 0.8, 1e-4);
    expect_str_eq(strbuf_cstr(&l_area->search), "cobble");
    expect(l_area->tags.open);
    expect_eq(l_area->tags.list_h, 160);
    require(expect_eq(l_area->tags.active.len, 1U));
    expect_str_eq(strbuf_cstr(&l_area->tags.active.v[0]), "stone");

    const struct assets_ui_cfg *l_brush = assets_cfg_ui_for(&loaded, str_lit("brush"));
    require_not_null(l_brush);
    expect_eq(l_brush->kind, asset_kind_path);
    expect(l_brush->favorites_only);
    expect(l_brush->colorable_only);
    expect(l_brush->packs.open);
    expect(l_brush->packs.only.fav);
    require(expect_eq(l_brush->packs.active.len, 1U));
    expect_str_eq(strbuf_cstr(&l_brush->packs.active.v[0]), "core_pack");
    expect_null(assets_cfg_ui_for(&loaded, str_lit("wall")));

    // Backward-compat: old config without (ui-profiles ...) loads cleanly.
    const char *legacy =
        "(assets\n"
        "  (version 1)\n"
        "  (tile_size 64)\n"
        "  (ui (kind wall) (favorites_only true)))\n";
    locus_cleanup(assets_cfg_free) struct assets_cfg leg_cfg = {0};
    assets_cfg_init(&leg_cfg, str_nil());
    require(assets_cfg_load_mem(&leg_cfg, str_lit("legacy"), make_str_cstr(legacy)));
    expect_eq(leg_cfg.ui.kind, asset_kind_wall);
    expect(leg_cfg.ui.favorites_only);
    expect_eq(leg_cfg.profiles.len, 0U);
    expect_null(assets_cfg_ui_for(&leg_cfg, str_lit("wall")));

    // Malformed (ui-profiles ...) cases fail cleanly.
    cfg_check_invalid_mem(test_loc_here(), "prof_empty_ctx",
            "(assets (ui-profiles (profile \"\")))");
    cfg_check_invalid_mem(test_loc_here(), "prof_no_ctx",
            "(assets (ui-profiles (profile)))");
    cfg_check_invalid_mem(test_loc_here(), "prof_bad_kind",
            "(assets (ui-profiles (profile \"area\" (kind bogus))))");

    // assets_db_set_ui_profile persists to assets.cfg on disk.
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_db_prof_XXXXXX");
    require(dir.ok);
    locus_cleanup(strbuf_free) struct strbuf cfg_path = {0};
    locus_cleanup(strbuf_free) struct strbuf cache_dir = {0};
    locus_cleanup(strbuf_free) struct strbuf root_dir = {0};
    path_join(&cfg_path, make_str_cstr(dir.path), str_lit("assets.cfg"));
    path_join(&cache_dir, make_str_cstr(dir.path), str_lit("cache"));
    path_join(&root_dir, make_str_cstr(dir.path), str_lit("root"));
    require(dir_create_all(strbuf_str(&root_dir)));

    engine_test_init(make_rect(0, 0, 128, 128));
    (void) engine_test_take_wake();

    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = strbuf_str(&cfg_path),
        .cache_dir = strbuf_str(&cache_dir),
        .default_root = strbuf_str(&root_dir),
    });
    require_not_null(db);

    uint32_t gen0 = assets_db_gen(db);
    assets_db_set_ui_profile(db, str_lit("level_bg"), &area_ui);
    expect_gt(engine_test_take_wake(), 0ULL);
    assets_db_set_tile_size(db, 96);
    expect_gt(engine_test_take_wake(), 0ULL);
    (void) assets_db_poll(db);
    expect_gt(engine_test_take_wake(), 0ULL);
    expect(assets_db_toggle_favorite_pack(db, str_lit("Core Pack")));
    expect(assets_db_is_favorite_pack(db, str_lit("Core Pack")));
    expect_eq(assets_db_gen(db), gen0);

    // Flush explicitly writes debounced ui_profile / tile_size to assets.cfg without waiting 500ms.
    assets_db_flush_cfg(db);
    (void) assets_db_poll(db);
    expect_eq(engine_test_take_wake(), 0ULL);

    locus_cleanup(assets_cfg_free) struct assets_cfg flushed = {0};
    assets_cfg_init(&flushed, strbuf_str(&root_dir));
    require(assets_cfg_load(&flushed, strbuf_str(&cfg_path)));
    const struct assets_ui_cfg *r_fl = assets_cfg_ui_for(&flushed, str_lit("level_bg"));
    require_not_null(r_fl);
    expect_eq(flushed.tile_size, 96);
    expect_eq(r_fl->kind, asset_kind_floor);
    expect_str_eq(strbuf_cstr(&r_fl->search), "cobble");

    assets_db_free(db);
    engine_test_close();

    locus_cleanup(assets_cfg_free) struct assets_cfg reloaded = {0};
    assets_cfg_init(&reloaded, strbuf_str(&root_dir));
    require(assets_cfg_load(&reloaded, strbuf_str(&cfg_path)));
    const struct assets_ui_cfg *r_bg = assets_cfg_ui_for(&reloaded, str_lit("level_bg"));
    require_not_null(r_bg);
    expect_eq(r_bg->kind, asset_kind_floor);
    expect_str_eq(strbuf_cstr(&r_bg->search), "cobble");
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case cfg_tests[] = {
    test_case(cfg_roundtrip_mem_and_disk),
    test_case(cfg_mutations_and_default_root),
    test_case(cfg_unknown_and_malformed),
    test_case(cfg_ui_state_roundtrip_and_validation),
    test_case(cfg_ui_profiles_roundtrip_and_db),
};
