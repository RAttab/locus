/* scan_test.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct image_buf scan_test_encode_img(
        uint32_t w, uint32_t h, enum image_format fmt)
{
    locus_cleanup(image_free) struct image img = image_new(w, h);
    for (size_t i = 0; i < (size_t) w * h; ++i)
        img.px[i] = make_rgba(180, 90, 60, 255);
    return image_encode(&img, (struct image_opts) { .format = fmt, .lossless = true });
}

static bool scan_test_has_link(
        const struct assets_catalog *cat, const struct assets_entry_rec *e,
        asset_id target, enum asset_link_kind kind)
{
    for (uint32_t i = 0; i < e->links.len; ++i) {
        const struct assets_link *l = &cat->links.v[e->links.off + i];
        if (l->target == target && l->kind == kind) return true;
    }
    return false;
}

static void scan_test_write_img(
        struct test_loc loc, struct str path, const struct image_buf *img)
{
    require(dir_create_all(path_parent(path)));
    locus_cleanup(strbuf_free) struct strbuf cpath = strbuf_from(path);
    test_write_file(loc, strbuf_cstr(&cpath), img->data, img->len);
}

static void scan_check_entry(
        struct test_loc loc, const struct assets_catalog *cat, struct str uri,
        enum asset_kind exp_kind, uint8_t exp_flags, uint32_t exp_w, uint32_t exp_h)
{
    test_scope_push(loc, "uri=%.*s", str_fmt(uri));
    const struct assets_entry_rec *e = assets_catalog_find(cat, assets_uri_id(uri));
    expect_not_null(e);
    if (e) {
        expect_eq(e->kind, exp_kind);
        expect_eq(e->flags, exp_flags);
        expect_eq(e->w, exp_w);
        expect_eq(e->h, exp_h);
    }
    test_scope_pop();
}

static void scan_check_bilink(
        struct test_loc loc, const struct assets_catalog *cat,
        struct str uri_a, struct str uri_b, enum asset_link_kind kind)
{
    struct str kind_s = asset_link_kind_str(kind);
    test_scope_push(loc, "link=%.*s", str_fmt(kind_s));
    asset_id id_a = assets_uri_id(uri_a);
    asset_id id_b = assets_uri_id(uri_b);
    const struct assets_entry_rec *a = assets_catalog_find(cat, id_a);
    const struct assets_entry_rec *b = assets_catalog_find(cat, id_b);
    expect_not_null(a);
    expect_not_null(b);
    if (a && b) {
        expect(scan_test_has_link(cat, a, id_b, kind));
        expect(scan_test_has_link(cat, b, id_a, kind));
    }
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// tests: packs, metadata, kinds, & companion links
// -----------------------------------------------------------------------------

static void t_scan_packs_and_links(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_scan_pck_XXXXXX");
    require(dir.ok);

    locus_cleanup(image_buf_free) struct image_buf png4x4 = scan_test_encode_img(4, 4, image_format_png);
    locus_cleanup(image_buf_free) struct image_buf webp8x6 = scan_test_encode_img(8, 6, image_format_webp);
    require(png4x4.data && webp8x6.data);

    static const char pack_a_json[] =
        "{\n"
        "  \"id\": \"alpha_pack\",\n"
        "  \"name\": \"Alpha Essentials\",\n"
        "  \"author\": \"Cartographer\",\n"
        "  \"version\": \"2.1\",\n"
        "  \"custom_color_overrides\": {\n"
        "    \"enabled\": true,\n"
        "    \"min_redness\": 0.3,\n"
        "    \"red_tolerance\": 0.15,\n"
        "    \"min_saturation\": 0.25,\n"
        "  },\n"
        "}\n";
    static const char pack_a_tags[] =
        "{\r\n"
        "  \"tags\": {\r\n"
        "    \"Furniture\": [\r\n"
        "      \"/textures/objects/chair.png\",\r\n"
        "      \"packs/alpha_pack/textures/objects/chair.png\",\r\n"
        "    ],\r\n"
        "    \"Colorable\": [\r\n"
        "      \"textures/objects/tinted.png\",\r\n"
        "    ],\r\n"
        "  },\r\n"
        "  \"sets\": {\r\n"
        "    \"Tavern\": [\r\n"
        "      \"Furniture\",\r\n"
        "    ],\r\n"
        "  },\r\n"
        "}\r\n";
    static const char tileset_json[] =
        "{ \"path\": \"/textures/tilesets/simple/stone_tile.png\", \"type\": \"custom_color\", }";
    static const char wall_json[] =
        "{ \"path\": \"packs/alpha_pack/textures/walls/brick_wall.png\", \"type\": \"custom_color\" }";

    const struct pck_test_item pack_a_items[] = {
        { "res://packs/alpha_pack/pack.json", pack_a_json, sizeof(pack_a_json) - 1U },
        { "res://packs/alpha_pack/data/default.dungeondraft_tags", pack_a_tags, sizeof(pack_a_tags) - 1U },
        { "res://packs/alpha_pack/data/tilesets/stone.dungeondraft_tileset", tileset_json, sizeof(tileset_json) - 1U },
        { "res://packs/alpha_pack/data/walls/brick.dungeondraft_wall", wall_json, sizeof(wall_json) - 1U },
        { "res://packs/alpha_pack/preview.png", png4x4.data, png4x4.len },
        { "res://packs/alpha_pack/thumbnails/chair.png", png4x4.data, png4x4.len },
        { "res://packs/alpha_pack/textures/roofs/slate.png", png4x4.data, png4x4.len },
        { "res://packs/alpha_pack/textures/tilesets/smart/s.png", png4x4.data, png4x4.len },
        { "res://packs/alpha_pack/textures/tilesets/smartdouble/sd.png", png4x4.data, png4x4.len },
        { "res://packs/alpha_pack/textures/objects/chair.png", png4x4.data, png4x4.len },
        { "res://packs/alpha_pack/textures/objects/tinted.png", png4x4.data, png4x4.len },
        { "res://packs/alpha_pack/textures/objects/Colorable/shield.png", png4x4.data, png4x4.len },
        { "res://packs/alpha_pack/textures/objects/rug_colorable.png", png4x4.data, png4x4.len },
        { "res://packs/alpha_pack/textures/paths/rope.webp", webp8x6.data, webp8x6.len },
        { "res://packs/alpha_pack/textures/walls/brick_wall.png", png4x4.data, png4x4.len },
        { "res://packs/alpha_pack/textures/walls/stone_wall.png", png4x4.data, png4x4.len },
        { "res://packs/alpha_pack/textures/walls/stone_wall_end.png", png4x4.data, png4x4.len },
        { "res://packs/alpha_pack/textures/walls/sub/iron_wall.png", png4x4.data, png4x4.len },
        { "res://packs/alpha_pack/textures/walls/sub/iron_end.png", png4x4.data, png4x4.len },
        { "res://packs/alpha_pack/textures/walls/sub/brick_wall.png", png4x4.data, png4x4.len },
        { "res://packs/alpha_pack/textures/walls/sub/brick_wall_end.png", png4x4.data, png4x4.len },
        { "res://packs/alpha_pack/textures/portals/arch_door.png", png4x4.data, png4x4.len },
        { "res://packs/alpha_pack/textures/lights/torch.png", png4x4.data, png4x4.len },
        { "res://packs/alpha_pack/textures/terrain/grass.png", png4x4.data, png4x4.len },
        { "res://packs/alpha_pack/textures/patterns/colorable/banner.png", png4x4.data, png4x4.len },
        { "res://packs/alpha_pack/textures/patterns/cobble_tile.png", png4x4.data, png4x4.len },
        { "res://packs/alpha_pack/textures/paths/cobble_border.png", png4x4.data, png4x4.len },
        { "res://packs/alpha_pack/textures/tilesets/simple/stone_tile.png", png4x4.data, png4x4.len },
        { "res://packs/alpha_pack/textures/caves/ice_floor.png", png4x4.data, png4x4.len },
        { "res://packs/alpha_pack/textures/caves/ice_wall.png", png4x4.data, png4x4.len },
        { "res://packs/alpha_pack/textures/caves/lava/floor.png", png4x4.data, png4x4.len },
        { "res://packs/alpha_pack/textures/caves/lava/wall.png", png4x4.data, png4x4.len },
        { "res://packs/alpha_pack/textures/caves/crypt/wall.png", png4x4.data, png4x4.len },
        { "res://packs/alpha_pack/textures/materials/marble.png", png4x4.data, png4x4.len },
        { "res://packs/alpha_pack/textures/materials/marble_border.png", png4x4.data, png4x4.len },
    };

    // Pack B omits "id" in pack.json (falls back to stem "beta_stem") & overlaps filenames
    // to verify zero cross-pack false links.
    static const char pack_b_json[] = "{ \"name\": \"Beta Pack\" }";
    const struct pck_test_item pack_b_items[] = {
        { "res://pack.json", pack_b_json, sizeof(pack_b_json) - 1U },
        { "res://textures/walls/stone_wall.png", png4x4.data, png4x4.len },
        { "res://textures/caves/lava/wall.png", png4x4.data, png4x4.len },
        { "res://textures/materials/marble_border.png", png4x4.data, png4x4.len },
    };

    char path_a[PATH_MAX] = {0}, path_b[PATH_MAX] = {0}, path_bad[PATH_MAX] = {0};
    test_join_path(path_a, sizeof(path_a), dir.path, "alpha.dungeondraft_pack");
    test_join_path(path_b, sizeof(path_b), dir.path, "beta_stem.dungeondraft_pack");
    test_join_path(path_bad, sizeof(path_bad), dir.path, "corrupt.dungeondraft_pack");
    pck_test_write_v1(test_loc_here(), path_a, pack_a_items, array_len(pack_a_items));
    pck_test_write_v1(test_loc_here(), path_b, pack_b_items, array_len(pack_b_items));
    test_write_file(test_loc_here(), path_bad, "NOT_A_PCK", 9U);

    locus_cleanup(assets_cfg_free) struct assets_cfg cfg = {0};
    assets_cfg_init(&cfg, make_str_cstr(dir.path));

    struct assets_scan_ctx sctx = {0};
    locus_cleanup(assets_catalog_builder_free) struct assets_catalog_builder b = {0};
    require(assets_scan_build(&cfg, str_nil(), nullptr, &sctx, &b));
    expect_eq(sctx.packs_error, 1U);
    expect_eq(sctx.sources.done, 3U);
    expect_eq(sctx.sources.total, 3U);

    locus_cleanup(strbuf_free) struct strbuf blob = {0};
    require(assets_idx_encode(&b, &blob));
    locus_cleanup(assets_catalog_free) struct assets_catalog cat = {0};
    require(assets_idx_open_mem(blob.str, blob.len, &cat));

    expect_eq(cat.packs.len, 2U);
    uint32_t pix_a = assets_catalog_find_pack(&cat, str_lit("alpha_pack"));
    uint32_t pix_b = assets_catalog_find_pack(&cat, str_lit("beta_stem"));
    require(pix_a != UINT32_MAX && pix_b != UINT32_MAX);
    expect(str_eq(assets_catalog_str(&cat, cat.packs.v[pix_a].name), str_lit("Alpha Essentials")));
    expect(str_eq(assets_catalog_str(&cat, cat.packs.v[pix_a].author), str_lit("Cartographer")));
    expect(str_eq(assets_catalog_str(&cat, cat.packs.v[pix_a].version), str_lit("2.1")));
    expect_eq(cat.packs.v[pix_a].has_color, 1U);
    expect_near(cat.packs.v[pix_a].color.min_redness, 0.3f, 1e-4f);
    expect_near(cat.packs.v[pix_a].color.red_tolerance, 0.15f, 1e-4f);
    expect_near(cat.packs.v[pix_a].color.min_saturation, 0.25f, 1e-4f);

    // Ignored / skipped entries must be absent
    expect_null(assets_catalog_find(&cat, assets_uri_id(str_lit("dd:alpha_pack/preview.png"))));
    expect_null(assets_catalog_find(&cat, assets_uri_id(str_lit("dd:alpha_pack/thumbnails/chair.png"))));
    expect_null(assets_catalog_find(&cat, assets_uri_id(str_lit("dd:alpha_pack/textures/roofs/slate.png"))));
    expect_null(assets_catalog_find(&cat, assets_uri_id(str_lit("dd:alpha_pack/textures/tilesets/smart/s.png"))));
    expect_null(assets_catalog_find(&cat, assets_uri_id(str_lit("dd:alpha_pack/textures/tilesets/smartdouble/sd.png"))));

    // All 6 kinds + colorable + wall_end + dimensions
    scan_check_entry(test_loc_here(), &cat, str_lit("dd:alpha_pack/textures/objects/chair.png"),
            asset_kind_object, asset_flag_from_pack, 4U, 4U);
    scan_check_entry(test_loc_here(), &cat, str_lit("dd:alpha_pack/textures/paths/rope.webp"),
            asset_kind_path, asset_flag_from_pack, 8U, 6U);
    scan_check_entry(test_loc_here(), &cat, str_lit("dd:alpha_pack/textures/walls/stone_wall_end.png"),
            asset_kind_wall, asset_flag_from_pack | asset_flag_wall_end, 4U, 4U);
    scan_check_entry(test_loc_here(), &cat, str_lit("dd:alpha_pack/textures/portals/arch_door.png"),
            asset_kind_portal, asset_flag_from_pack, 4U, 4U);
    scan_check_entry(test_loc_here(), &cat, str_lit("dd:alpha_pack/textures/lights/torch.png"),
            asset_kind_light, asset_flag_from_pack, 4U, 4U);
    scan_check_entry(test_loc_here(), &cat, str_lit("dd:alpha_pack/textures/terrain/grass.png"),
            asset_kind_floor, asset_flag_from_pack, 4U, 4U);
    scan_check_entry(test_loc_here(), &cat, str_lit("dd:alpha_pack/textures/caves/ice_wall.png"),
            asset_kind_wall, asset_flag_from_pack, 4U, 4U);
    scan_check_entry(test_loc_here(), &cat, str_lit("dd:alpha_pack/textures/materials/marble_border.png"),
            asset_kind_path, asset_flag_from_pack, 4U, 4U);

    // Colorable detection (all 5 mechanisms)
    uint8_t col_pack = asset_flag_from_pack | asset_flag_colorable;
    scan_check_entry(test_loc_here(), &cat, str_lit("dd:alpha_pack/textures/patterns/colorable/banner.png"),
            asset_kind_floor, col_pack, 4U, 4U);
    scan_check_entry(test_loc_here(), &cat, str_lit("dd:alpha_pack/textures/tilesets/simple/stone_tile.png"),
            asset_kind_floor, col_pack, 4U, 4U);
    scan_check_entry(test_loc_here(), &cat, str_lit("dd:alpha_pack/textures/walls/brick_wall.png"),
            asset_kind_wall, col_pack, 4U, 4U);
    scan_check_entry(test_loc_here(), &cat, str_lit("dd:alpha_pack/textures/objects/tinted.png"),
            asset_kind_object, col_pack, 4U, 4U);
    scan_check_entry(test_loc_here(), &cat, str_lit("dd:alpha_pack/textures/objects/Colorable/shield.png"),
            asset_kind_object, col_pack, 4U, 4U);
    scan_check_entry(test_loc_here(), &cat, str_lit("dd:alpha_pack/textures/objects/rug_colorable.png"),
            asset_kind_object, col_pack, 4U, 4U);

    // Tags + sets bound & deduplicated
    const struct assets_entry_rec *chair =
            assets_catalog_find(&cat, assets_uri_id(str_lit("dd:alpha_pack/textures/objects/chair.png")));
    require_not_null(chair);
    expect_eq(chair->tags.len, 2U);
    expect(assets_test_has_tag(&cat, chair, str_lit("furniture")));
    expect(assets_test_has_tag(&cat, chair, str_lit("tavern")));

    // Bidirectional companion links & directory disambiguation
    scan_check_bilink(test_loc_here(), &cat,
            str_lit("dd:alpha_pack/textures/walls/stone_wall.png"),
            str_lit("dd:alpha_pack/textures/walls/stone_wall_end.png"), asset_link_wall_end);
    scan_check_bilink(test_loc_here(), &cat,
            str_lit("dd:alpha_pack/textures/walls/sub/iron_wall.png"),
            str_lit("dd:alpha_pack/textures/walls/sub/iron_end.png"), asset_link_wall_end);
    scan_check_bilink(test_loc_here(), &cat,
            str_lit("dd:alpha_pack/textures/walls/sub/brick_wall.png"),
            str_lit("dd:alpha_pack/textures/walls/sub/brick_wall_end.png"), asset_link_wall_end);

    const struct assets_entry_rec *top_brick =
            assets_catalog_find(&cat, assets_uri_id(str_lit("dd:alpha_pack/textures/walls/brick_wall.png")));
    require_not_null(top_brick);
    expect_eq(top_brick->links.len, 0U); // sub/brick_wall_end matched sub/brick_wall only

    scan_check_bilink(test_loc_here(), &cat,
            str_lit("dd:alpha_pack/textures/caves/ice_floor.png"),
            str_lit("dd:alpha_pack/textures/caves/ice_wall.png"), asset_link_cave);
    scan_check_bilink(test_loc_here(), &cat,
            str_lit("dd:alpha_pack/textures/caves/lava/floor.png"),
            str_lit("dd:alpha_pack/textures/caves/lava/wall.png"), asset_link_cave);
    const struct assets_entry_rec *lava_floor =
            assets_catalog_find(&cat, assets_uri_id(str_lit("dd:alpha_pack/textures/caves/lava/floor.png")));
    require_not_null(lava_floor);
    expect_eq(lava_floor->links.len, 1U); // Did NOT link to crypt/wall.png

    scan_check_bilink(test_loc_here(), &cat,
            str_lit("dd:alpha_pack/textures/materials/marble.png"),
            str_lit("dd:alpha_pack/textures/materials/marble_border.png"), asset_link_material);
    scan_check_bilink(test_loc_here(), &cat,
            str_lit("dd:alpha_pack/textures/patterns/cobble_tile.png"),
            str_lit("dd:alpha_pack/textures/paths/cobble_border.png"), asset_link_material);

    // Zero cross-pack false links into Pack B
    const struct assets_entry_rec *b_wall =
            assets_catalog_find(&cat, assets_uri_id(str_lit("dd:beta_stem/textures/walls/stone_wall.png")));
    const struct assets_entry_rec *b_cave =
            assets_catalog_find(&cat, assets_uri_id(str_lit("dd:beta_stem/textures/caves/lava/wall.png")));
    const struct assets_entry_rec *b_mat =
            assets_catalog_find(&cat, assets_uri_id(str_lit("dd:beta_stem/textures/materials/marble_border.png")));
    require(b_wall && b_cave && b_mat);
    expect_eq(b_wall->links.len, 0U);
    expect_eq(b_cave->links.len, 0U);
    expect_eq(b_mat->links.len, 0U);
}


// -----------------------------------------------------------------------------
// tests: loose folders, incremental rescan, & cancellation
// -----------------------------------------------------------------------------

static void t_scan_loose_and_incremental(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_scan_loose_XXXXXX");
    require(dir.ok);

    locus_cleanup(image_buf_free) struct image_buf png6x5 = scan_test_encode_img(6, 5, image_format_png);
    locus_cleanup(image_buf_free) struct image_buf webp3x7 = scan_test_encode_img(3, 7, image_format_webp);
    require(png6x5.data && webp3x7.data);

    char sub[PATH_MAX] = {0};
    test_join_path(sub, sizeof(sub), dir.path, "root1");
    locus_cleanup(strbuf_free) struct strbuf p = {0};

    // Unpacked DD + non-DD + hidden + skipped files
    path_join(&p, make_str_cstr(sub), str_lit("furniture/tavern/barrel.png"));
    scan_test_write_img(test_loc_here(), strbuf_str(&p), &png6x5);
    path_join(&p, make_str_cstr(sub), str_lit("props/Colorable/cloak.webp"));
    scan_test_write_img(test_loc_here(), strbuf_str(&p), &webp3x7);
    path_join(&p, make_str_cstr(sub), str_lit("textures/walls/oak_wall.png"));
    scan_test_write_img(test_loc_here(), strbuf_str(&p), &png6x5);
    path_join(&p, make_str_cstr(sub), str_lit("textures/walls/oak_wall_end.png"));
    scan_test_write_img(test_loc_here(), strbuf_str(&p), &png6x5);
    path_join(&p, make_str_cstr(sub), str_lit("textures/roofs/skip.png"));
    scan_test_write_img(test_loc_here(), strbuf_str(&p), &png6x5);
    path_join(&p, make_str_cstr(sub), str_lit(".hidden.png"));
    scan_test_write_img(test_loc_here(), strbuf_str(&p), &png6x5);

    // Also include a .dungeondraft_pack in root1 for incremental mtime+size cache test
    static const char pjson[] = "{ \"id\": \"cached_pck\", \"name\": \"Cached\" }";
    const struct pck_test_item pitems[] = {
        { "res://pack.json", pjson, sizeof(pjson) - 1U },
        { "res://textures/objects/lamp.png", png6x5.data, png6x5.len },
    };
    char pck_path[PATH_MAX] = {0};
    test_join_path(pck_path, sizeof(pck_path), sub, "cached.dungeondraft_pack");
    pck_test_write_v1(test_loc_here(), pck_path, pitems, array_len(pitems));

    // Disabled second root
    char dis_dir[PATH_MAX] = {0};
    test_join_path(dis_dir, sizeof(dis_dir), dir.path, "disabled_root");
    path_join(&p, make_str_cstr(dis_dir), str_lit("ignored.png"));
    scan_test_write_img(test_loc_here(), strbuf_str(&p), &png6x5);

    locus_cleanup(assets_cfg_free) struct assets_cfg cfg = {0};
    assets_cfg_init(&cfg, make_str_cstr(sub));
    arr_push(&cfg.roots, (struct assets_root_cfg) {
        .id = strbuf_from(str_lit("off")),
        .path = strbuf_from(make_str_cstr(dis_dir)),
        .default_kind = asset_kind_floor,
        .enabled = false,
    });

    locus_cleanup(assets_catalog_builder_free) struct assets_catalog_builder b1 = {0};
    require(assets_scan_build(&cfg, str_nil(), nullptr, nullptr, &b1));
    locus_cleanup(strbuf_free) struct strbuf blob1 = {0};
    require(assets_idx_encode(&b1, &blob1));
    locus_cleanup(assets_catalog_free) struct assets_catalog cat1 = {0};
    require(assets_idx_open_mem(blob1.str, blob1.len, &cat1));

    expect_null(assets_catalog_find(&cat1, assets_uri_id(str_lit("fs:default/.hidden.png"))));
    expect_null(assets_catalog_find(&cat1, assets_uri_id(str_lit("fs:default/textures/roofs/skip.png"))));
    expect_null(assets_catalog_find(&cat1, assets_uri_id(str_lit("fs:off/ignored.png"))));

    scan_check_entry(test_loc_here(), &cat1, str_lit("fs:default/furniture/tavern/barrel.png"),
            asset_kind_object, asset_flag_nil, 6U, 5U);
    scan_check_entry(test_loc_here(), &cat1, str_lit("fs:default/props/Colorable/cloak.webp"),
            asset_kind_object, asset_flag_colorable, 3U, 7U);
    scan_check_entry(test_loc_here(), &cat1, str_lit("fs:default/textures/walls/oak_wall_end.png"),
            asset_kind_wall, asset_flag_wall_end, 6U, 5U);
    scan_check_bilink(test_loc_here(), &cat1,
            str_lit("fs:default/textures/walls/oak_wall.png"),
            str_lit("fs:default/textures/walls/oak_wall_end.png"), asset_link_wall_end);

    const struct assets_entry_rec *barrel =
            assets_catalog_find(&cat1, assets_uri_id(str_lit("fs:default/furniture/tavern/barrel.png")));
    require_not_null(barrel);
    expect_eq(barrel->tags.len, 2U);
    expect(assets_test_has_tag(&cat1, barrel, str_lit("furniture")));
    expect(assets_test_has_tag(&cat1, barrel, str_lit("tavern")));

    // Overwrite cached.dungeondraft_pack AND barrel.png with same-length garbage,
    // restoring original (mtime, size) to prove incremental rescan reuses prev without opening.
    struct file_info pck_info = {0}, bar_info = {0};
    require(file_stat(make_str_cstr(pck_path), &pck_info));
    path_join(&p, make_str_cstr(sub), str_lit("furniture/tavern/barrel.png"));
    require(file_stat(strbuf_str(&p), &bar_info));

    locus_cleanup(strbuf_free) struct strbuf junk = {0};
    strbuf_append_n(&junk, 'X', (size_t) pck_info.size);
    test_write_file(test_loc_here(), pck_path, junk.str, junk.len);
    struct timespec pck_ts[2] = { { .tv_sec = pck_info.mtime }, { .tv_sec = pck_info.mtime } };
    require(utimensat(AT_FDCWD, pck_path, pck_ts, 0) == 0);

    strbuf_clear(&junk);
    strbuf_append_n(&junk, 'Y', (size_t) bar_info.size);
    test_write_file(test_loc_here(), strbuf_cstr(&p), junk.str, junk.len);
    struct timespec bar_ts[2] = { { .tv_sec = bar_info.mtime }, { .tv_sec = bar_info.mtime } };
    require(utimensat(AT_FDCWD, strbuf_cstr(&p), bar_ts, 0) == 0);

    struct assets_scan_ctx sctx2 = {0};
    locus_cleanup(assets_catalog_builder_free) struct assets_catalog_builder b2 = {0};
    require(assets_scan_build(&cfg, str_nil(), &cat1, &sctx2, &b2));
    expect_eq(sctx2.packs_error, 0U);
    expect_eq(b2.entries.len, cat1.entries.len);

    locus_cleanup(strbuf_free) struct strbuf blob2 = {0};
    require(assets_idx_encode(&b2, &blob2));
    locus_cleanup(assets_catalog_free) struct assets_catalog cat2 = {0};
    require(assets_idx_open_mem(blob2.str, blob2.len, &cat2));
    scan_check_entry(test_loc_here(), &cat2, str_lit("dd:cached_pck/textures/objects/lamp.png"),
            asset_kind_object, asset_flag_from_pack, 6U, 5U);
    scan_check_entry(test_loc_here(), &cat2, str_lit("fs:default/furniture/tavern/barrel.png"),
            asset_kind_object, asset_flag_nil, 6U, 5U);

    // Cooperative cancellation returns false and leaves builder empty
    struct assets_scan_ctx cancel_ctx = {0};
    assets_scan_cancel(&cancel_ctx);
    locus_cleanup(assets_catalog_builder_free) struct assets_catalog_builder bc = {0};
    expect(!assets_scan_build(&cfg, str_nil(), nullptr, &cancel_ctx, &bc));
    expect_eq(bc.entries.len, 0U);
}

static void t_scan_tag_sets_pool_growth(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_scan_sets_XXXXXX");
    require(dir.ok);

    locus_cleanup(image_buf_free) struct image_buf png4x4 = scan_test_encode_img(4, 4, image_format_png);
    require(png4x4.data);

    // >32B in "sets" tag keys forces scan_tag_set_map.pool reallocations
    static const char pjson[] = "{ \"id\": \"pool_pack\", \"name\": \"Pool Pack\" }";
    static const char tags_json[] =
        "{\n"
        "  \"sets\": {\n"
        "    \"AlphaSet\": [\n"
        "      \"set_key_alpha_00\", \"set_key_alpha_01\", \"set_key_alpha_02\", \"set_key_alpha_03\",\n"
        "      \"set_key_alpha_04\", \"set_key_alpha_05\", \"set_key_alpha_06\", \"set_key_alpha_07\"\n"
        "    ],\n"
        "    \"BetaSet\": [\n"
        "      \"set_key_beta_08\", \"set_key_beta_09\", \"set_key_beta_10\", \"set_key_beta_11\",\n"
        "      \"set_key_beta_12\", \"set_key_beta_13\", \"set_key_beta_14\", \"set_key_beta_15\"\n"
        "    ]\n"
        "  },\n"
        "  \"tags\": {\n"
        "    \"set_key_alpha_00\": [ \"textures/objects/relic.png\" ],\n"
        "    \"set_key_alpha_07\": [ \"textures/objects/relic.png\" ],\n"
        "    \"set_key_beta_15\":  [ \"textures/objects/relic.png\" ]\n"
        "  }\n"
        "}\n";

    const struct pck_test_item items[] = {
        { "res://pack.json", pjson, sizeof(pjson) - 1U },
        { "res://data/default.dungeondraft_tags", tags_json, sizeof(tags_json) - 1U },
        { "res://textures/objects/relic.png", png4x4.data, png4x4.len },
    };

    char pck_path[PATH_MAX] = {0};
    test_join_path(pck_path, sizeof(pck_path), dir.path, "pool.dungeondraft_pack");
    pck_test_write_v1(test_loc_here(), pck_path, items, array_len(items));

    locus_cleanup(assets_cfg_free) struct assets_cfg cfg = {0};
    assets_cfg_init(&cfg, make_str_cstr(dir.path));

    locus_cleanup(assets_catalog_builder_free) struct assets_catalog_builder b = {0};
    require(assets_scan_build(&cfg, str_nil(), nullptr, nullptr, &b));
    locus_cleanup(strbuf_free) struct strbuf blob = {0};
    require(assets_idx_encode(&b, &blob));
    locus_cleanup(assets_catalog_free) struct assets_catalog cat = {0};
    require(assets_idx_open_mem(blob.str, blob.len, &cat));

    const struct assets_entry_rec *relic = assets_catalog_find(
            &cat, assets_uri_id(str_lit("dd:pool_pack/textures/objects/relic.png")));
    require_not_null(relic);
    expect_eq(relic->tags.len, 5U);
    expect(assets_test_has_tag(&cat, relic, str_lit("set_key_alpha_00")));
    expect(assets_test_has_tag(&cat, relic, str_lit("set_key_alpha_07")));
    expect(assets_test_has_tag(&cat, relic, str_lit("set_key_beta_15")));
    expect(assets_test_has_tag(&cat, relic, str_lit("alphaset")));
    expect(assets_test_has_tag(&cat, relic, str_lit("betaset")));
}

static void t_scan_pack_json_slashes(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_scan_slash_XXXXXX");
    require(dir.ok);

    locus_cleanup(image_buf_free) struct image_buf png4x4 = scan_test_encode_img(4, 4, image_format_png);
    require(png4x4.data);

    static const char foo_json[] = "{ \"id\": \"foo_id\", \"name\": \"Foo Slash\" }";
    static const char foo_tags[] = "{ \"tags\": { \"Crystal\": [ \"textures/objects/gem.png\" ] } }";
    const struct pck_test_item foo_items[] = {
        { "res://packs\\foo\\pack.json", foo_json, sizeof(foo_json) - 1U },
        { "res://packs\\foo\\data\\default.dungeondraft_tags", foo_tags, sizeof(foo_tags) - 1U },
        { "res://packs\\foo\\textures\\objects\\gem.png", png4x4.data, png4x4.len },
    };

    static const char bar_json[] = "{ \"id\": \"bar_id\", \"name\": \"Bar Double\" }";
    const struct pck_test_item bar_items[] = {
        { "res://packs//bar/pack.json", bar_json, sizeof(bar_json) - 1U },
        { "res://packs//bar/textures//objects/coin.png", png4x4.data, png4x4.len },
    };

    char path_foo[PATH_MAX] = {0}, path_bar[PATH_MAX] = {0};
    test_join_path(path_foo, sizeof(path_foo), dir.path, "foo.dungeondraft_pack");
    test_join_path(path_bar, sizeof(path_bar), dir.path, "bar.dungeondraft_pack");
    pck_test_write_v1(test_loc_here(), path_foo, foo_items, array_len(foo_items));
    pck_test_write_v1(test_loc_here(), path_bar, bar_items, array_len(bar_items));

    locus_cleanup(assets_cfg_free) struct assets_cfg cfg = {0};
    assets_cfg_init(&cfg, make_str_cstr(dir.path));

    locus_cleanup(assets_catalog_builder_free) struct assets_catalog_builder b = {0};
    require(assets_scan_build(&cfg, str_nil(), nullptr, nullptr, &b));
    locus_cleanup(strbuf_free) struct strbuf blob = {0};
    require(assets_idx_encode(&b, &blob));
    locus_cleanup(assets_catalog_free) struct assets_catalog cat = {0};
    require(assets_idx_open_mem(blob.str, blob.len, &cat));

    uint32_t pix_foo = assets_catalog_find_pack(&cat, str_lit("foo_id"));
    uint32_t pix_bar = assets_catalog_find_pack(&cat, str_lit("bar_id"));
    require(pix_foo != UINT32_MAX && pix_bar != UINT32_MAX);
    expect(str_eq(assets_catalog_str(&cat, cat.packs.v[pix_foo].name), str_lit("Foo Slash")));
    expect(str_eq(assets_catalog_str(&cat, cat.packs.v[pix_bar].name), str_lit("Bar Double")));

    const struct assets_entry_rec *gem = assets_catalog_find(
            &cat, assets_uri_id(str_lit("dd:foo_id/textures/objects/gem.png")));
    require_not_null(gem);
    expect(assets_test_has_tag(&cat, gem, str_lit("crystal")));
    expect_not_null(assets_catalog_find(
            &cat, assets_uri_id(str_lit("dd:bar_id/textures/objects/coin.png"))));
}


static void t_scan_long_paths_uri(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_scan_long_XXXXXX");
    require(dir.ok);

    locus_cleanup(image_buf_free) struct image_buf png4x4 =
            scan_test_encode_img(4, 4, image_format_png);
    require(png4x4.data);

    // Build a >270-byte shared relative prefix (well past str_fmt's 256-byte cap).
    locus_cleanup(strbuf_free) struct strbuf rel_dir = strbuf_from(str_lit("textures/objects"));
    for (int i = 0; i < 8; ++i)
        strbuf_fmt(&rel_dir, "/segment_%02d_padding_directory_name", i);
    require(expect_gt(rel_dir.len, 270U));

    locus_cleanup(strbuf_free) struct strbuf rel_a = strbuf_clone(&rel_dir);
    locus_cleanup(strbuf_free) struct strbuf rel_b = strbuf_clone(&rel_dir);
    strbuf_append(&rel_a, str_lit("/alpha_relic.png"));
    strbuf_append(&rel_b, str_lit("/beta_relic.png"));
    require(expect_gt(rel_a.len, 300U));
    require(expect_gt(rel_b.len, 300U));

    // Loose files with >300-byte relative paths sharing >270-byte prefix.
    locus_cleanup(strbuf_free) struct strbuf abs_dir = {0};
    path_join(&abs_dir, make_str_cstr(dir.path), strbuf_str(&rel_dir));
    require(dir_create_all(strbuf_str(&abs_dir)));

    locus_cleanup(strbuf_free) struct strbuf abs_a = {0};
    locus_cleanup(strbuf_free) struct strbuf abs_b = {0};
    path_join(&abs_a, make_str_cstr(dir.path), strbuf_str(&rel_a));
    path_join(&abs_b, make_str_cstr(dir.path), strbuf_str(&rel_b));
    require(file_write_atomic(strbuf_str(&abs_a), png4x4.data, png4x4.len, false));
    require(file_write_atomic(strbuf_str(&abs_b), png4x4.data, png4x4.len, false));

    // Pack entries with >300-byte relative paths sharing >270-byte prefix.
    static const char pjson[] = "{ \"id\": \"long_pack\", \"name\": \"Long Pack\" }";
    locus_cleanup(strbuf_free) struct strbuf pck_rel_a = strbuf_from(str_lit("res://"));
    locus_cleanup(strbuf_free) struct strbuf pck_rel_b = strbuf_from(str_lit("res://"));
    strbuf_append(&pck_rel_a, strbuf_str(&rel_a));
    strbuf_append(&pck_rel_b, strbuf_str(&rel_b));
    const struct pck_test_item items[] = {
        { "res://pack.json", pjson, sizeof(pjson) - 1U },
        { strbuf_cstr(&pck_rel_a), png4x4.data, png4x4.len },
        { strbuf_cstr(&pck_rel_b), png4x4.data, png4x4.len },
    };
    char pck_path[PATH_MAX] = {0};
    test_join_path(pck_path, sizeof(pck_path), dir.path, "long.dungeondraft_pack");
    pck_test_write_v1(test_loc_here(), pck_path, items, array_len(items));

    locus_cleanup(assets_cfg_free) struct assets_cfg cfg = {0};
    assets_cfg_init(&cfg, make_str_cstr(dir.path));

    locus_cleanup(assets_catalog_builder_free) struct assets_catalog_builder b = {0};
    require(assets_scan_build(&cfg, str_nil(), nullptr, nullptr, &b));
    locus_cleanup(strbuf_free) struct strbuf blob = {0};
    require(assets_idx_encode(&b, &blob));
    locus_cleanup(assets_catalog_free) struct assets_catalog cat = {0};
    require(assets_idx_open_mem(blob.str, blob.len, &cat));

    expect_eq(cat.entries.len, 4U);

    locus_cleanup(strbuf_free) struct strbuf fs_a = strbuf_from(str_lit("fs:default/"));
    locus_cleanup(strbuf_free) struct strbuf fs_b = strbuf_from(str_lit("fs:default/"));
    locus_cleanup(strbuf_free) struct strbuf dd_a = strbuf_from(str_lit("dd:long_pack/"));
    locus_cleanup(strbuf_free) struct strbuf dd_b = strbuf_from(str_lit("dd:long_pack/"));
    strbuf_append(&fs_a, strbuf_str(&rel_a));
    strbuf_append(&fs_b, strbuf_str(&rel_b));
    strbuf_append(&dd_a, strbuf_str(&rel_a));
    strbuf_append(&dd_b, strbuf_str(&rel_b));

    asset_id id_fs_a = assets_uri_id(strbuf_str(&fs_a));
    asset_id id_fs_b = assets_uri_id(strbuf_str(&fs_b));
    asset_id id_dd_a = assets_uri_id(strbuf_str(&dd_a));
    asset_id id_dd_b = assets_uri_id(strbuf_str(&dd_b));
    expect_ne(id_fs_a, id_fs_b);
    expect_ne(id_dd_a, id_dd_b);

    const struct assets_entry_rec *e_fs_a = assets_catalog_find(&cat, id_fs_a);
    const struct assets_entry_rec *e_fs_b = assets_catalog_find(&cat, id_fs_b);
    const struct assets_entry_rec *e_dd_a = assets_catalog_find(&cat, id_dd_a);
    const struct assets_entry_rec *e_dd_b = assets_catalog_find(&cat, id_dd_b);
    require_not_null(e_fs_a);
    require_not_null(e_fs_b);
    require_not_null(e_dd_a);
    require_not_null(e_dd_b);

    expect(str_eq(assets_catalog_str(&cat, e_fs_a->uri), strbuf_str(&fs_a)));
    expect(str_eq(assets_catalog_str(&cat, e_fs_b->uri), strbuf_str(&fs_b)));
    expect(str_eq(assets_catalog_str(&cat, e_dd_a->uri), strbuf_str(&dd_a)));
    expect(str_eq(assets_catalog_str(&cat, e_dd_b->uri), strbuf_str(&dd_b)));
}


static void t_scan_wall_end_suffix_link(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_scan_wend_XXXXXX");
    require(dir.ok);

    locus_cleanup(image_buf_free) struct image_buf png4x4 =
            scan_test_encode_img(4, 4, image_format_png);
    require(png4x4.data);
    static const char pjson[] = "{ \"id\": \"wend_pack\", \"name\": \"Wall End Pack\" }";
    const struct pck_test_item items[] = {
        { "res://pack.json", pjson, sizeof(pjson) - 1U },
        { "res://textures/walls/obsidian_wall.png", png4x4.data, png4x4.len },
        { "res://textures/walls/obsidian_wall_wall_end.png", png4x4.data, png4x4.len },
    };

    char pck_path[PATH_MAX] = {0};
    test_join_path(pck_path, sizeof(pck_path), dir.path, "wend.dungeondraft_pack");
    pck_test_write_v1(test_loc_here(), pck_path, items, array_len(items));

    locus_cleanup(assets_cfg_free) struct assets_cfg cfg = {0};
    assets_cfg_init(&cfg, make_str_cstr(dir.path));

    locus_cleanup(assets_catalog_builder_free) struct assets_catalog_builder b = {0};
    require(assets_scan_build(&cfg, str_nil(), nullptr, nullptr, &b));
    locus_cleanup(strbuf_free) struct strbuf blob = {0};
    require(assets_idx_encode(&b, &blob));
    locus_cleanup(assets_catalog_free) struct assets_catalog cat = {0};
    require(assets_idx_open_mem(blob.str, blob.len, &cat));

    asset_id wall_id = assets_uri_id(str_lit("dd:wend_pack/textures/walls/obsidian_wall.png"));
    asset_id end_id = assets_uri_id(str_lit("dd:wend_pack/textures/walls/obsidian_wall_wall_end.png"));
    const struct assets_entry_rec *wall_e = assets_catalog_find(&cat, wall_id);
    const struct assets_entry_rec *end_e = assets_catalog_find(&cat, end_id);
    require_not_null(wall_e);
    require_not_null(end_e);
    expect_ne(end_e->flags & asset_flag_wall_end, 0U);
    expect_eq(wall_e->links.len, 1U);
    expect_eq(cat.links.v[wall_e->links.off].kind, asset_link_wall_end);
    expect_eq(cat.links.v[wall_e->links.off].target, end_id);
}


static void scan_test_run_build(
        struct test_loc loc, const struct assets_cfg *cfg, struct str prefabs_dir,
        const struct assets_catalog *prev, struct assets_scan_ctx *opt_ctx,
        struct assets_catalog *out)
{
    test_scope_push(loc, "scan_build");
    locus_cleanup(assets_catalog_builder_free) struct assets_catalog_builder b = {0};
    require(assets_scan_build(cfg, prefabs_dir, prev, opt_ctx, &b));
    locus_cleanup(strbuf_free) struct strbuf blob = {0};
    require(assets_idx_encode(&b, &blob));
    require(assets_idx_open_mem(blob.str, blob.len, out));
    test_scope_pop();
}

static bool scan_test_has_source(const struct assets_catalog *cat, const char *disk_path)
{
    struct str target = make_str_cstr(disk_path);
    for (uint32_t i = 0; i < cat->sources.len; ++i) {
        if (str_eq(assets_catalog_str(cat, cat->sources.v[i].path), target))
            return true;
    }
    return false;
}

static const struct assets_pack_rec *scan_test_find_pack_by_disk(
        const struct assets_catalog *cat, const char *disk_path)
{
    struct str target = make_str_cstr(disk_path);
    for (uint32_t i = 0; i < cat->packs.len; ++i) {
        if (str_eq(assets_catalog_str(cat, cat->packs.v[i].disk_path), target))
            return &cat->packs.v[i];
    }
    return nullptr;
}

static void t_scan_shadowed_pack_recovery(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_scan_shadow_XXXXXX");
    require(dir.ok);

    locus_cleanup(image_buf_free) struct image_buf png4x4 =
            scan_test_encode_img(4, 4, image_format_png);
    locus_cleanup(image_buf_free) struct image_buf png8x8 =
            scan_test_encode_img(8, 8, image_format_png);
    require(png4x4.data && png8x8.data);

    static const char pjson[] = "{ \"id\": \"shared_pack\", \"name\": \"Shared\" }";
    const struct pck_test_item items_a[] = {
        { "res://pack.json", pjson, sizeof(pjson) - 1U },
        { "res://textures/objects/chair.png", png4x4.data, png4x4.len },
    };
    const struct pck_test_item items_b[] = {
        { "res://pack.json", pjson, sizeof(pjson) - 1U },
        { "res://textures/objects/chair.png", png8x8.data, png8x8.len },
        { "res://textures/objects/table.png", png8x8.data, png8x8.len },
        // Intra-pack duplicate path should NOT disable b_pack's stamp once unshadowed.
        { "res://textures\\objects\\table.png", png8x8.data, png8x8.len },
    };
    const struct pck_test_item items_c[] = {
        { "res://pack.json", pjson, sizeof(pjson) - 1U },
        { "res://textures/objects/chair.png", png8x8.data, png8x8.len },
    };

    char path_a[PATH_MAX] = {0}, path_b[PATH_MAX] = {0}, path_c[PATH_MAX] = {0};
    test_join_path(path_a, sizeof(path_a), dir.path, "a_pack.dungeondraft_pack");
    test_join_path(path_b, sizeof(path_b), dir.path, "b_pack.dungeondraft_pack");
    test_join_path(path_c, sizeof(path_c), dir.path, "c_pack.dungeondraft_pack");

    locus_cleanup(assets_cfg_free) struct assets_cfg cfg = {0};
    assets_cfg_init(&cfg, make_str_cstr(dir.path));

    // 1. Fresh scan {a_pack, b_pack, c_pack}: b_pack (partial) & c_pack (full) are shadowed
    //    so their assets_source_stamp must be omitted, allowing recovery when a_pack is removed.
    pck_test_write_v1(test_loc_here(), path_a, items_a, array_len(items_a));
    pck_test_write_v1(test_loc_here(), path_b, items_b, array_len(items_b));
    pck_test_write_v1(test_loc_here(), path_c, items_c, array_len(items_c));

    locus_cleanup(assets_catalog_free) struct assets_catalog cat1 = {0};
    scan_test_run_build(test_loc_here(), &cfg, str_nil(), nullptr, nullptr, &cat1);

    const struct assets_pack_rec *pb1 = scan_test_find_pack_by_disk(&cat1, path_b);
    const struct assets_pack_rec *pc1 = scan_test_find_pack_by_disk(&cat1, path_c);
    require_not_null(pb1);
    require_not_null(pc1);
    expect_eq(pb1->entry_count, 1U);
    expect_eq(pc1->entry_count, 0U);
    expect(scan_test_has_source(&cat1, path_a));
    expect(!scan_test_has_source(&cat1, path_b));
    expect(!scan_test_has_source(&cat1, path_c));
    scan_check_entry(test_loc_here(), &cat1, str_lit("dd:shared_pack/textures/objects/chair.png"),
            asset_kind_object, asset_flag_from_pack, 4U, 4U);
    scan_check_entry(test_loc_here(), &cat1, str_lit("dd:shared_pack/textures/objects/table.png"),
            asset_kind_object, asset_flag_from_pack, 8U, 8U);

    // Remove a_pack and rescan with prev = &cat1 -> b_pack recovers chair.png (8x8) & gets stamped.
    require(file_remove(make_str_cstr(path_a)));
    locus_cleanup(assets_catalog_free) struct assets_catalog cat2 = {0};
    scan_test_run_build(test_loc_here(), &cfg, str_nil(), &cat1, nullptr, &cat2);

    const struct assets_pack_rec *pb2 = scan_test_find_pack_by_disk(&cat2, path_b);
    const struct assets_pack_rec *pc2 = scan_test_find_pack_by_disk(&cat2, path_c);
    require_not_null(pb2);
    require_not_null(pc2);
    expect_eq(pb2->entry_count, 2U);
    expect_eq(pc2->entry_count, 0U);
    expect(scan_test_has_source(&cat2, path_b));
    expect(!scan_test_has_source(&cat2, path_c));
    scan_check_entry(test_loc_here(), &cat2, str_lit("dd:shared_pack/textures/objects/chair.png"),
            asset_kind_object, asset_flag_from_pack, 8U, 8U);

    // Remove b_pack and rescan with prev = &cat2 -> c_pack recovers chair.png.
    require(file_remove(make_str_cstr(path_b)));
    locus_cleanup(assets_catalog_free) struct assets_catalog cat3 = {0};
    scan_test_run_build(test_loc_here(), &cfg, str_nil(), &cat2, nullptr, &cat3);
    const struct assets_pack_rec *pc3 = scan_test_find_pack_by_disk(&cat3, path_c);
    require_not_null(pc3);
    expect_eq(pc3->entry_count, 1U);
    expect(scan_test_has_source(&cat3, path_c));
    scan_check_entry(test_loc_here(), &cat3, str_lit("dd:shared_pack/textures/objects/chair.png"),
            asset_kind_object, asset_flag_from_pack, 8U, 8U);

    // 2. Cached b_pack before a_pack is added -> cached copy sees copied < ps->entries.count ->
    //    omits b_pack source stamp -> removing a_pack recovers all b_pack assets.
    require(file_remove(make_str_cstr(path_c)));
    pck_test_write_v1(test_loc_here(), path_b, items_b, array_len(items_b));
    locus_cleanup(assets_catalog_free) struct assets_catalog cat_cached = {0};
    scan_test_run_build(test_loc_here(), &cfg, str_nil(), nullptr, nullptr, &cat_cached);
    expect(scan_test_has_source(&cat_cached, path_b));

    pck_test_write_v1(test_loc_here(), path_a, items_a, array_len(items_a));
    locus_cleanup(assets_catalog_free) struct assets_catalog cat_shadowed = {0};
    scan_test_run_build(test_loc_here(), &cfg, str_nil(), &cat_cached, nullptr, &cat_shadowed);
    const struct assets_pack_rec *pb_sh = scan_test_find_pack_by_disk(&cat_shadowed, path_b);
    require_not_null(pb_sh);
    expect_eq(pb_sh->entry_count, 1U);
    expect(scan_test_has_source(&cat_shadowed, path_a));
    expect(!scan_test_has_source(&cat_shadowed, path_b));

    require(file_remove(make_str_cstr(path_a)));
    locus_cleanup(assets_catalog_free) struct assets_catalog cat_rec = {0};
    scan_test_run_build(test_loc_here(), &cfg, str_nil(), &cat_shadowed, nullptr, &cat_rec);
    const struct assets_pack_rec *pb_rec = scan_test_find_pack_by_disk(&cat_rec, path_b);
    require_not_null(pb_rec);
    expect_eq(pb_rec->entry_count, 2U);
    expect(scan_test_has_source(&cat_rec, path_b));
    scan_check_entry(test_loc_here(), &cat_rec, str_lit("dd:shared_pack/textures/objects/chair.png"),
            asset_kind_object, asset_flag_from_pack, 8U, 8U);
    scan_check_entry(test_loc_here(), &cat_rec, str_lit("dd:shared_pack/textures/objects/table.png"),
            asset_kind_object, asset_flag_from_pack, 8U, 8U);
}

static void t_scan_ctrl_char_rejections(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_scan_ctrl_XXXXXX");
    require(dir.ok);

    locus_cleanup(image_buf_free) struct image_buf png4x4 =
            scan_test_encode_img(4, 4, image_format_png);
    require(png4x4.data);

    struct str tmp = make_str_cstr(dir.path);
    locus_cleanup(strbuf_free) struct strbuf root_dir = {0};
    locus_cleanup(strbuf_free) struct strbuf prefabs_dir = {0};
    path_join(&root_dir, tmp, str_lit("root"));
    path_join(&prefabs_dir, tmp, str_lit("prefabs"));
    require(dir_create_all(strbuf_str(&root_dir)));
    require(dir_create_all(strbuf_str(&prefabs_dir)));

    // 1. Pack with control byte in pack.json "id" -> rejected.
    static const char bad_pjson[] = "{ \"id\": \"bad\\nid\", \"name\": \"Bad\" }";
    const struct pck_test_item bad_id_items[] = {
        { "res://pack.json", bad_pjson, sizeof(bad_pjson) - 1U },
        { "res://textures/objects/chair.png", png4x4.data, png4x4.len },
    };
    char pck_bad_json[PATH_MAX] = {0};
    test_join_path(pck_bad_json, sizeof(pck_bad_json), strbuf_cstr(&root_dir), "bad_json.dungeondraft_pack");
    pck_test_write_v1(test_loc_here(), pck_bad_json, bad_id_items, array_len(bad_id_items));

    // 2. Pack without "id" whose filename stem contains < 0x20 -> rejected.
    const struct pck_test_item bad_stem_items[] = {
        { "res://textures/objects/chair.png", png4x4.data, png4x4.len },
    };
    char pck_bad_stem[PATH_MAX] = {0};
    test_join_path(pck_bad_stem, sizeof(pck_bad_stem), strbuf_cstr(&root_dir), "bad\x01stem.dungeondraft_pack");
    pck_test_write_v1(test_loc_here(), pck_bad_stem, bad_stem_items, array_len(bad_stem_items));

    // 3. Loose files: good.png admitted, bad\nimg.png skipped cleanly.
    locus_cleanup(strbuf_free) struct strbuf p = {0};
    path_join(&p, strbuf_str(&root_dir), str_lit("good.png"));
    scan_test_write_img(test_loc_here(), strbuf_str(&p), &png4x4);
    path_join(&p, strbuf_str(&root_dir), str_lit("bad\nimg.png"));
    scan_test_write_img(test_loc_here(), strbuf_str(&p), &png4x4);

    // 4. Prefabs: good.prefab admitted, bad\nprefab.prefab skipped cleanly.
    prefab_test_write(test_loc_here(), strbuf_str(&prefabs_dir), "good.prefab",
            "Good", "\"misc\"", 1.0, 1.0, nullptr);
    prefab_test_write(test_loc_here(), strbuf_str(&prefabs_dir), "bad\nprefab.prefab",
            "Bad", "\"misc\"", 1.0, 1.0, nullptr);

    locus_cleanup(assets_cfg_free) struct assets_cfg cfg = {0};
    assets_cfg_init(&cfg, strbuf_str(&root_dir));

    struct assets_scan_ctx sctx = {0};
    locus_cleanup(assets_catalog_free) struct assets_catalog cat = {0};
    scan_test_run_build(test_loc_here(), &cfg, strbuf_str(&prefabs_dir), nullptr, &sctx, &cat);

    expect_eq(sctx.packs_error, 2U);
    expect_eq(sctx.sources.done, sctx.sources.total);
    expect_eq(cat.entries.len, 2U);
    expect_not_null(assets_catalog_find(&cat, assets_uri_id(str_lit("fs:default/good.png"))));
    expect_not_null(assets_catalog_find(&cat, assets_uri_id(str_lit("prefab:good"))));
    expect_null(assets_catalog_find(&cat, assets_uri_id(str_lit("fs:default/bad\nimg.png"))));
    expect_null(assets_catalog_find(&cat, assets_uri_id(str_lit("prefab:bad\nprefab"))));

    // 5. Embed ingestion rejects < 0x20 in embed URI and companion link target URIs.
    locus_cleanup(cache_db_cleanup) struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .no_default_root = true,
        .read_only = true,
    });
    require_not_null(db);

    const struct assets_embed_link links[] = {
        { .kind = asset_link_wall_end, .target_uri = str_lit("dd:p/bad\tlink.png") },
        { .kind = asset_link_wall_end, .target_uri = str_lit("dd:p/good_end.png") },
    };
    const struct assets_embed_entry embeds[] = {
        {
            .uri = str_lit("dd:p/bad\nuri.png"),
            .kind = asset_kind_object,
            .bytes = png4x4.data,
            .bytes_len = png4x4.len,
        },
        {
            .uri = str_lit("dd:p/good.png"),
            .kind = asset_kind_wall,
            .links = links,
            .links_len = array_len(links),
            .bytes = png4x4.data,
            .bytes_len = png4x4.len,
        },
    };
    assets_db_set_embeds(db, embeds, array_len(embeds));

    struct assets_info info = {0};
    expect(!assets_db_info(db, assets_uri_id(str_lit("dd:p/bad\nuri.png")), &info));
    require(assets_db_info(db, assets_uri_id(str_lit("dd:p/good.png")), &info));

    struct assets_link out_links[4] = {0};
    size_t nlinks = assets_db_links(db, assets_uri_id(str_lit("dd:p/good.png")),
            out_links, array_len(out_links));
    require(expect_eq(nlinks, 1U));
    expect_eq(out_links[0].target, assets_uri_id(str_lit("dd:p/good_end.png")));
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case scan_tests[] = {
    test_case(scan_packs_and_links),
    test_case(scan_loose_and_incremental),
    test_case(scan_tag_sets_pool_growth),
    test_case(scan_pack_json_slashes),
    test_case(scan_long_paths_uri),
    test_case(scan_wall_end_suffix_link),
    test_case(scan_shadowed_pack_recovery),
    test_case(scan_ctrl_char_rejections),
};
