/* query_test.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

struct query_test_env
{
    struct assets_cfg cfg;
    struct assets_catalog cat;
    asset_id ids[8];
};

static void query_test_env_free(struct query_test_env *env)
{
    assets_catalog_free(&env->cat);
    assets_cfg_free(&env->cfg);
}

static uint32_t query_test_add_tags(
        struct assets_catalog_builder *b, const struct str *tags, size_t n, uint32_t *off_out)
{
    *off_out = (uint32_t) b->asset_tags.len;
    for (size_t i = 0; i < n; ++i)
        arr_push(&b->asset_tags, assets_builder_intern_tag(b, tags[i]));
    return (uint32_t) n;
}

static void query_test_build_env(struct query_test_env *env)
{
    *env = (struct query_test_env) {0};
    assets_cfg_init(&env->cfg, str_lit("/tmp/query_test_root"));

    locus_cleanup(assets_catalog_builder_free) struct assets_catalog_builder b = {0};
    arr_push(&b.packs, (struct assets_pack_rec) {
        .pack_id = assets_builder_add_str(&b, str_lit("dungeon_core")),
        .name = assets_builder_add_str(&b, str_lit("Dungeon Core")),
        .author = assets_builder_add_str(&b, str_lit("StoneForge")),
        .entry_count = 5U,
        .is_pack_file = 1U,
    });
    arr_push(&b.packs, (struct assets_pack_rec) {
        .pack_id = assets_builder_add_str(&b, str_lit("tavern_props")),
        .name = assets_builder_add_str(&b, str_lit("Tavern Props")),
        .author = assets_builder_add_str(&b, str_lit("OakWorks")),
        .entry_count = 2U,
        .is_pack_file = 1U,
    });
    arr_push(&b.packs, (struct assets_pack_rec) {
        .pack_id = assets_builder_add_str(&b, str_lit("disabled_pack")),
        .name = assets_builder_add_str(&b, str_lit("Disabled Stone Pack")),
        .author = assets_builder_add_str(&b, str_lit("Hidden")),
        .entry_count = 1U,
        .is_pack_file = 1U,
    });

    struct {
        const char *uri;
        const char *name;
        const char *rel;
        uint32_t pack_ix;
        enum asset_kind kind;
        enum asset_flags flags;
        const char *tags[2];
        size_t ntags;
    } specs[8] = {
        // 0: exact stem "stone"
        { "dd:dungeon_core/textures/objects/stone.png", "stone", "textures/objects/stone.png",
          0, asset_kind_object, asset_flag_from_pack, { "rock" }, 1 },
        // 1: prefix stem "stone_wall"
        { "dd:dungeon_core/textures/walls/stone_wall.png", "stone_wall", "textures/walls/stone_wall.png",
          0, asset_kind_wall, asset_flag_from_pack | asset_flag_colorable, { "wall" }, 1 },
        // 2: substring stem "old_stone_arch"
        { "dd:dungeon_core/textures/portals/old_stone_arch.png", "old_stone_arch", "textures/portals/old_stone_arch.png",
          0, asset_kind_portal, asset_flag_from_pack, { "arch" }, 1 },
        // 3: tag match "stone" (stem is "pillar")
        { "dd:dungeon_core/textures/objects/pillar.png", "pillar", "textures/objects/pillar.png",
          0, asset_kind_object, asset_flag_from_pack, { "Stone", "dungeon" }, 2 },
        // 4: pack/author match "StoneForge" (stem is "torch", no "stone" in name/tags/rel)
        { "dd:dungeon_core/textures/lights/torch.png", "torch", "textures/lights/torch.png",
          0, asset_kind_light, asset_flag_from_pack, { "fire" }, 1 },
        // 5: rel_path match "stone" (in OakWorks pack, name is "flag", rel_path contains "stone_set")
        { "dd:tavern_props/textures/objects/stone_set/flag.png", "flag", "textures/objects/stone_set/flag.png",
          1, asset_kind_object, asset_flag_from_pack | asset_flag_colorable, { "cloth" }, 1 },
        // 6: tavern pack (name "barrel", gets user tag "stone" + favorite)
        { "dd:tavern_props/textures/objects/barrel.png", "barrel", "textures/objects/barrel.png",
          1, asset_kind_object, asset_flag_from_pack, { "wood" }, 1 },
        // 7: disabled pack entry
        { "dd:disabled_pack/textures/objects/stone_idol.png", "stone_idol", "textures/objects/stone_idol.png",
          2, asset_kind_object, asset_flag_from_pack, { "stone" }, 1 },
    };

    for (size_t i = 0; i < array_len(specs); ++i) {
        struct str uri = make_str_cstr(specs[i].uri);
        asset_id id = assets_uri_id(uri);
        env->ids[i] = id;

        struct str tstrs[2] = {0};
        for (size_t k = 0; k < specs[i].ntags; ++k)
            tstrs[k] = make_str_cstr(specs[i].tags[k]);
        uint32_t tag_off = 0;
        uint32_t tag_len = query_test_add_tags(&b, tstrs, specs[i].ntags, &tag_off);

        arr_push(&b.entries, (struct assets_entry_rec) {
            .id = id,
            .uri = assets_builder_add_str(&b, uri),
            .name = assets_builder_add_str(&b, make_str_cstr(specs[i].name)),
            .rel_path = assets_builder_add_str(&b, make_str_cstr(specs[i].rel)),
            .pack_ix = specs[i].pack_ix,
            .tag_off = tag_off,
            .tag_len = tag_len,
            .kind = specs[i].kind,
            .flags = specs[i].flags,
        });
    }

    locus_cleanup(strbuf_free) struct strbuf blob = {0};
    require(assets_idx_encode(&b, &blob));
    require(assets_idx_open_mem(blob.str, blob.len, &env->cat));

    assets_cfg_set_pack_disabled(&env->cfg, str_lit("disabled_pack"), true);
    assets_catalog_apply_cfg(&env->cat, &env->cfg);

    struct str u6 = make_str_cstr(specs[6].uri);
    const struct str ut6[] = { str_lit("CustomStone"), str_lit("tavern") };
    assets_cfg_set_user_tags(&env->cfg, env->ids[6], u6, ut6, array_len(ut6));
    expect(assets_cfg_toggle_favorite(&env->cfg, env->ids[6], u6));

    // Also add user tag matching an existing catalog tag ("rock") on entry 0 to test deduplication
    struct str u0 = make_str_cstr(specs[0].uri);
    const struct str ut0[] = { str_lit("rock") };
    assets_cfg_set_user_tags(&env->cfg, env->ids[0], u0, ut0, array_len(ut0));
}


// -----------------------------------------------------------------------------
// tests
// -----------------------------------------------------------------------------

static void t_query_ranking_and_tokens(void)
{
    locus_cleanup(query_test_env_free) struct query_test_env env = {0};
    query_test_build_env(&env);

    locus_cleanup(assets_query_res_free) struct assets_query_res res = {0};

    // Empty query excludes disabled pack and sets total_active = 7
    assets_catalog_query(&env.cat, &env.cfg, (struct assets_query_opts) {0}, &res);
    expect_eq(res.total_active, 7U);
    expect_eq(assets_db_result_count(&res), 7U);
    expect_eq(assets_db_result_pos(&res, env.ids[7]), SIZE_MAX);
    expect_eq(assets_db_result_pos(&res, asset_id_nil), SIZE_MAX);

    // Ranked relevance: exact stem > prefix > substring > tag > pack/author/rel_path
    assets_catalog_query(&env.cat, &env.cfg, (struct assets_query_opts) {
        .text = str_lit("stone"),
        .sort = assets_sort_relevance,
    }, &res);
    expect_eq(assets_db_result_count(&res), 7U);
    require(assets_db_result_count(&res) == 7U);
    expect_eq(assets_db_result_id(&res, 0), env.ids[0]); // exact "stone"
    expect_eq(assets_db_result_id(&res, 1), env.ids[1]); // prefix "stone_wall"
    expect_eq(assets_db_result_id(&res, 2), env.ids[2]); // substring "old_stone_arch"
    expect_eq(assets_db_result_id(&res, 3), env.ids[3]); // catalog tag "Stone"
    expect_eq(assets_db_result_id(&res, 4), env.ids[6]); // user tag "CustomStone" (substr 800)
    expect_eq(assets_db_result_id(&res, 5), env.ids[4]); // pack/author "StoneForge"
    expect_eq(assets_db_result_id(&res, 6), env.ids[5]); // rel_path "stone_set"
    expect_eq(assets_db_result_pos(&res, env.ids[0]), 0U);
    expect_eq(assets_db_result_pos(&res, env.ids[3]), 3U);

    // Multi-token AND + #tag (catalog & user) + @pack + -exclude (-term, -#tag, -@pack)
    assets_catalog_query(&env.cat, &env.cfg, (struct assets_query_opts) {
        .text = str_lit("stone #dungeon -wall"),
    }, &res);
    expect_eq(assets_db_result_count(&res), 1U);
    require(assets_db_result_count(&res) == 1U);
    expect_eq(assets_db_result_id(&res, 0), env.ids[3]);

    assets_catalog_query(&env.cat, &env.cfg, (struct assets_query_opts) {
        .text = str_lit("#customstone @oakworks"),
    }, &res);
    expect_eq(assets_db_result_count(&res), 1U);
    require(assets_db_result_count(&res) == 1U);
    expect_eq(assets_db_result_id(&res, 0), env.ids[6]);

    assets_catalog_query(&env.cat, &env.cfg, (struct assets_query_opts) {
        .text = str_lit("@dungeon_core -#fire -arch -flag -stone_wall"),
    }, &res);
    expect_eq(assets_db_result_count(&res), 2U);
    require(assets_db_result_count(&res) == 2U);
    expect(assets_db_result_pos(&res, env.ids[0]) != SIZE_MAX);
    expect(assets_db_result_pos(&res, env.ids[3]) != SIZE_MAX);

    assets_catalog_query(&env.cat, &env.cfg, (struct assets_query_opts) {
        .text = str_lit("stone -@dungeon_core"),
    }, &res);
    expect_eq(assets_db_result_count(&res), 2U);
    require(assets_db_result_count(&res) == 2U);
    expect_eq(assets_db_result_id(&res, 0), env.ids[6]);
    expect_eq(assets_db_result_id(&res, 1), env.ids[5]);
}

static void t_query_filters_and_sorts(void)
{
    locus_cleanup(query_test_env_free) struct query_test_env env = {0};
    query_test_build_env(&env);

    locus_cleanup(assets_query_res_free) struct assets_query_res res = {0};

    // Kind & colorable_only
    assets_catalog_query(&env.cat, &env.cfg, (struct assets_query_opts) {
        .kind = asset_kind_object,
        .colorable_only = true,
    }, &res);
    expect_eq(assets_db_result_count(&res), 1U);
    require(assets_db_result_count(&res) == 1U);
    expect_eq(assets_db_result_id(&res, 0), env.ids[5]);

    // favorites_only
    assets_catalog_query(&env.cat, &env.cfg, (struct assets_query_opts) {
        .favorites_only = true,
    }, &res);
    expect_eq(assets_db_result_count(&res), 1U);
    require(assets_db_result_count(&res) == 1U);
    expect_eq(assets_db_result_id(&res, 0), env.ids[6]);

    // opts.tag via CSR tag_postings + user_tags (including deduplicated "rock" and user-only "tavern")
    assets_catalog_query(&env.cat, &env.cfg, (struct assets_query_opts) {
        .tag = str_lit("ROCK"),
    }, &res);
    expect_eq(assets_db_result_count(&res), 1U);
    require(assets_db_result_count(&res) == 1U);
    expect_eq(assets_db_result_id(&res, 0), env.ids[0]);

    assets_catalog_query(&env.cat, &env.cfg, (struct assets_query_opts) {
        .tag = str_lit("tavern"),
    }, &res);
    expect_eq(assets_db_result_count(&res), 1U);
    require(assets_db_result_count(&res) == 1U);
    expect_eq(assets_db_result_id(&res, 0), env.ids[6]);

    // Disabled pack filter returns 0
    assets_catalog_query(&env.cat, &env.cfg, (struct assets_query_opts) {
        .pack_id = str_lit("disabled_pack"),
    }, &res);
    expect_eq(assets_db_result_count(&res), 0U);
    expect_eq(res.total_active, 7U);

    // Sort by name
    assets_catalog_query(&env.cat, &env.cfg, (struct assets_query_opts) {
        .pack_id = str_lit("dungeon_core"),
        .sort = assets_sort_name,
    }, &res);
    expect_eq(assets_db_result_count(&res), 5U);
    require(assets_db_result_count(&res) == 5U);
    expect_eq(assets_db_result_id(&res, 0), env.ids[2]); // old_stone_arch
    expect_eq(assets_db_result_id(&res, 4), env.ids[4]); // torch

    // Sort by pack
    assets_catalog_query(&env.cat, &env.cfg, (struct assets_query_opts) {
        .sort = assets_sort_pack,
    }, &res);
    expect_eq(assets_db_result_count(&res), 7U);
    require(assets_db_result_count(&res) == 7U);
    // "Dungeon Core" (0..4) precedes "Tavern Props" (5..6)
    expect_eq(assets_db_result_id(&res, 5), env.ids[6]); // barrel
    expect_eq(assets_db_result_id(&res, 6), env.ids[5]); // flag

    // Cleanup idempotency & out-of-bounds accessors
    expect_eq(assets_db_result_id(&res, 999), asset_id_nil);
    assets_query_res_free(&res);
    assets_query_res_free(&res);
    expect_eq(assets_db_result_count(&res), 0U);
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case query_tests[] = {
    test_case(query_ranking_and_tokens),
    test_case(query_filters_and_sorts),
};
