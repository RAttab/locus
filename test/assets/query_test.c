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

struct query_test_spec
{
    const char *uri;
    const char *name;
    const char *rel;
    uint32_t pack_ix;
    enum asset_kind kind;
    enum asset_flags flags;
    const char *tags[2];
    size_t ntags;
};

static const struct query_test_spec query_test_specs[8] = {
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

    for (size_t i = 0; i < array_len(query_test_specs); ++i) {
        const struct query_test_spec *sp = &query_test_specs[i];
        struct str uri = make_str_cstr(sp->uri);
        asset_id id = assets_uri_id(uri);
        env->ids[i] = id;

        struct str tstrs[2] = {0};
        for (size_t k = 0; k < sp->ntags; ++k)
            tstrs[k] = make_str_cstr(sp->tags[k]);
        uint32_t tag_off = 0;
        uint32_t tag_len = query_test_add_tags(&b, tstrs, sp->ntags, &tag_off);

        arr_push(&b.entries, (struct assets_entry_rec) {
            .id = id,
            .uri = assets_builder_add_str(&b, uri),
            .name = assets_builder_add_str(&b, make_str_cstr(sp->name)),
            .rel_path = assets_builder_add_str(&b, make_str_cstr(sp->rel)),
            .pack_ix = sp->pack_ix,
            .tags = { .off = tag_off, .len = tag_len },
            .kind = sp->kind,
            .flags = sp->flags,
        });
    }

    locus_cleanup(strbuf_free) struct strbuf blob = {0};
    require(assets_idx_encode(&b, &blob));
    require(assets_idx_open_mem(blob.str, blob.len, &env->cat));

    assets_cfg_set_pack_disabled(&env->cfg, str_lit("disabled_pack"), true);
    assets_catalog_apply_cfg(&env->cat, &env->cfg);

    struct str u6 = make_str_cstr(query_test_specs[6].uri);
    const struct str ut6[] = { str_lit("CustomStone"), str_lit("tavern") };
    assets_cfg_set_user_tags(&env->cfg, env->ids[6], u6, ut6, array_len(ut6));
    expect(assets_cfg_toggle_favorite(&env->cfg, env->ids[6], u6));

    // Also add user tag matching an existing catalog tag ("rock") on entry 0 to test deduplication
    struct str u0 = make_str_cstr(query_test_specs[0].uri);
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

static void t_query_multi_tag_union_filter(void)
{
    locus_cleanup(query_test_env_free) struct query_test_env env = {0};
    query_test_build_env(&env);

    locus_cleanup(assets_query_res_free) struct assets_query_res res = {0};

    // Union of 2 disjoint catalog tags ("rock" on entry 0 + "fire" on entry 4).
    const struct str disjoint_pair[] = { str_lit("ROCK"), str_lit("fire") };
    assets_catalog_query(&env.cat, &env.cfg, (struct assets_query_opts) {
        .tags = disjoint_pair,
        .tags_len = array_len(disjoint_pair),
    }, &res);
    expect_eq(assets_db_result_count(&res), 2U);
    expect_ne(assets_db_result_pos(&res, env.ids[0]), SIZE_MAX);
    expect_ne(assets_db_result_pos(&res, env.ids[4]), SIZE_MAX);

    // Overlapping tags on the same entry ("Stone" + "dungeon" on entry 3) deduplicate to 1 hit.
    const struct str overlap_pair[] = { str_lit("STONE"), str_lit("dungeon") };
    assets_catalog_query(&env.cat, &env.cfg, (struct assets_query_opts) {
        .tags = overlap_pair,
        .tags_len = array_len(overlap_pair),
    }, &res);
    expect_eq(assets_db_result_count(&res), 1U);
    require(assets_db_result_count(&res) == 1U);
    expect_eq(assets_db_result_id(&res, 0), env.ids[3]);

    // Union of catalog tag ("rock" -> entry 0) + user tag ("tavern" -> entry 6).
    const struct str mixed_tags[] = { str_lit("rock"), str_lit("TAVERN") };
    assets_catalog_query(&env.cat, &env.cfg, (struct assets_query_opts) {
        .tags = mixed_tags,
        .tags_len = array_len(mixed_tags),
    }, &res);
    expect_eq(assets_db_result_count(&res), 2U);
    expect_ne(assets_db_result_pos(&res, env.ids[0]), SIZE_MAX);
    expect_ne(assets_db_result_pos(&res, env.ids[6]), SIZE_MAX);

    // Combined opts.tag + opts.tags union filter.
    const struct str extra_fire[] = { str_lit("fire") };
    assets_catalog_query(&env.cat, &env.cfg, (struct assets_query_opts) {
        .tag = str_lit("rock"),
        .tags = extra_fire,
        .tags_len = array_len(extra_fire),
    }, &res);
    expect_eq(assets_db_result_count(&res), 2U);
    expect_ne(assets_db_result_pos(&res, env.ids[0]), SIZE_MAX);
    expect_ne(assets_db_result_pos(&res, env.ids[4]), SIZE_MAX);

    // Non-matching tag in either position still returns hits from the matching tag.
    const struct str miss_second[] = { str_lit("stone"), str_lit("nonexistent") };
    assets_catalog_query(&env.cat, &env.cfg, (struct assets_query_opts) {
        .tags = miss_second,
        .tags_len = array_len(miss_second),
    }, &res);
    expect_eq(assets_db_result_count(&res), 1U);
    expect_eq(assets_db_result_id(&res, 0), env.ids[3]);

    const struct str miss_first[] = { str_lit("nonexistent"), str_lit("fire") };
    assets_catalog_query(&env.cat, &env.cfg, (struct assets_query_opts) {
        .tags = miss_first,
        .tags_len = array_len(miss_first),
    }, &res);
    expect_eq(assets_db_result_count(&res), 1U);
    expect_eq(assets_db_result_id(&res, 0), env.ids[4]);

    // Substring-only does not match exact tag in any position.
    const struct str substr_only[] = { str_lit("ston") };
    assets_catalog_query(&env.cat, &env.cfg, (struct assets_query_opts) {
        .tags = substr_only,
        .tags_len = array_len(substr_only),
    }, &res);
    expect_eq(assets_db_result_count(&res), 0U);

    const struct str substr_second[] = { str_lit("rock"), str_lit("dung") };
    assets_catalog_query(&env.cat, &env.cfg, (struct assets_query_opts) {
        .tags = substr_second,
        .tags_len = array_len(substr_second),
    }, &res);
    expect_eq(assets_db_result_count(&res), 1U);
    expect_eq(assets_db_result_id(&res, 0), env.ids[0]);

    // Combined with text search tokens (text intersects with tag union).
    assets_catalog_query(&env.cat, &env.cfg, (struct assets_query_opts) {
        .text = str_lit("torch"),
        .tags = disjoint_pair,
        .tags_len = array_len(disjoint_pair),
    }, &res);
    expect_eq(assets_db_result_count(&res), 1U);
    expect_eq(assets_db_result_id(&res, 0), env.ids[4]);

    assets_catalog_query(&env.cat, &env.cfg, (struct assets_query_opts) {
        .text = str_lit("-torch"),
        .tags = disjoint_pair,
        .tags_len = array_len(disjoint_pair),
    }, &res);
    expect_eq(assets_db_result_count(&res), 1U);
    expect_eq(assets_db_result_id(&res, 0), env.ids[0]);

    // All three filters together: Search ∩ Pack ∩ (tag1 ∪ tag2 ∪ tag3).
    const struct str cross_pack[] = { str_lit("rock"), str_lit("cloth"), str_lit("wood") };
    assets_catalog_query(&env.cat, &env.cfg, (struct assets_query_opts) {
        .pack_id = str_lit("tavern_props"),
        .tags = cross_pack,
        .tags_len = array_len(cross_pack),
    }, &res);
    expect_eq(assets_db_result_count(&res), 2U);
    expect_ne(assets_db_result_pos(&res, env.ids[5]), SIZE_MAX);
    expect_ne(assets_db_result_pos(&res, env.ids[6]), SIZE_MAX);

    assets_catalog_query(&env.cat, &env.cfg, (struct assets_query_opts) {
        .text = str_lit("bar"),
        .pack_id = str_lit("tavern_props"),
        .tags = cross_pack,
        .tags_len = array_len(cross_pack),
    }, &res);
    expect_eq(assets_db_result_count(&res), 1U);
    expect_eq(assets_db_result_id(&res, 0), env.ids[6]);

    assets_catalog_query(&env.cat, &env.cfg, (struct assets_query_opts) {
        .text = str_lit("bar"),
        .pack_id = str_lit("dungeon_core"),
        .tags = cross_pack,
        .tags_len = array_len(cross_pack),
    }, &res);
    expect_eq(assets_db_result_count(&res), 0U);
}

static bool query_test_strbuf_has(const strbuf_arr *arr, struct str needle, bool ci)
{
    for (size_t i = 0; i < arr->len; ++i) {
        struct str cur = strbuf_str(&arr->v[i]);
        if (ci ? str_eq_ci(cur, needle) : str_eq(cur, needle)) return true;
    }
    return false;
}

static void t_query_multi_pack_union_and_facets(void)
{
    locus_cleanup(query_test_env_free) struct query_test_env env = {0};
    query_test_build_env(&env);

    locus_cleanup(assets_query_res_free) struct assets_query_res res = {0};

    // Multi-pack union of both active packs returns all 7 active entries.
    const struct str both_packs[] = { str_lit("dungeon_core"), str_lit("tavern_props") };
    assets_catalog_query(&env.cat, &env.cfg, (struct assets_query_opts) {
        .packs = both_packs,
        .packs_len = array_len(both_packs),
    }, &res);
    expect_eq(assets_db_result_count(&res), 7U);

    // Pack union with missing/disabled pack still returns hits from active pack.
    const struct str mixed_packs[] = {
        str_lit("disabled_pack"), str_lit("missing_pack"), str_lit("tavern_props"),
    };
    assets_catalog_query(&env.cat, &env.cfg, (struct assets_query_opts) {
        .packs = mixed_packs,
        .packs_len = array_len(mixed_packs),
    }, &res);
    expect_eq(assets_db_result_count(&res), 2U);
    expect_ne(assets_db_result_pos(&res, env.ids[5]), SIZE_MAX);
    expect_ne(assets_db_result_pos(&res, env.ids[6]), SIZE_MAX);

    // Only disabled/missing packs returns 0 hits.
    const struct str bad_packs[] = { str_lit("disabled_pack"), str_lit("missing_pack") };
    assets_catalog_query(&env.cat, &env.cfg, (struct assets_query_opts) {
        .packs = bad_packs,
        .packs_len = array_len(bad_packs),
    }, &res);
    expect_eq(assets_db_result_count(&res), 0U);

    // Union of pack_id + packs.
    const struct str one_pack[] = { str_lit("tavern_props") };
    assets_catalog_query(&env.cat, &env.cfg, (struct assets_query_opts) {
        .pack_id = str_lit("dungeon_core"),
        .packs = one_pack,
        .packs_len = array_len(one_pack),
    }, &res);
    expect_eq(assets_db_result_count(&res), 7U);

    // Search ∩ (Pack1 ∪ Pack2) ∩ (Tag1 ∪ Tag2).
    const struct str pair_tags[] = { str_lit("rock"), str_lit("tavern") };
    assets_catalog_query(&env.cat, &env.cfg, (struct assets_query_opts) {
        .text = str_lit("stone"),
        .packs = both_packs,
        .packs_len = array_len(both_packs),
        .tags = pair_tags,
        .tags_len = array_len(pair_tags),
    }, &res);
    expect_eq(assets_db_result_count(&res), 2U);
    expect_ne(assets_db_result_pos(&res, env.ids[0]), SIZE_MAX);
    expect_ne(assets_db_result_pos(&res, env.ids[6]), SIZE_MAX);

    // Matching tags for tavern_props includes catalog + custom user tags, excludes dungeon_core tags.
    locus_cleanup(strbuf_arr_free) strbuf_arr facets = {0};
    assets_catalog_matching_tags(&env.cat, &env.cfg, (struct assets_query_opts) {
        .packs = one_pack,
        .packs_len = array_len(one_pack),
    }, &facets);
    expect_eq(facets.len, 4U); // cloth, wood, CustomStone, tavern
    expect(query_test_strbuf_has(&facets, str_lit("cloth"), true));
    expect(query_test_strbuf_has(&facets, str_lit("wood"), true));
    expect(query_test_strbuf_has(&facets, str_lit("customstone"), true));
    expect(query_test_strbuf_has(&facets, str_lit("tavern"), true));
    expect(!query_test_strbuf_has(&facets, str_lit("rock"), true));
    expect(!query_test_strbuf_has(&facets, str_lit("fire"), true));

    // Matching tags for dungeon_core deduplicates catalog + user tag "rock".
    assets_catalog_matching_tags(&env.cat, &env.cfg, (struct assets_query_opts) {
        .pack_id = str_lit("dungeon_core"),
        .kind = asset_kind_object,
    }, &facets);
    expect_eq(facets.len, 3U); // rock, Stone, dungeon
    expect(query_test_strbuf_has(&facets, str_lit("rock"), true));
    expect(query_test_strbuf_has(&facets, str_lit("stone"), true));
    expect(query_test_strbuf_has(&facets, str_lit("dungeon"), true));

    // Matching packs for kind = wall -> only dungeon_core.
    assets_catalog_matching_packs(&env.cat, &env.cfg, (struct assets_query_opts) {
        .kind = asset_kind_wall,
    }, &facets);
    expect_eq(facets.len, 1U);
    expect(query_test_strbuf_has(&facets, str_lit("dungeon_core"), false));

    // Matching packs for tag = "tavern" (user tag) -> only tavern_props.
    assets_catalog_matching_packs(&env.cat, &env.cfg, (struct assets_query_opts) {
        .tag = str_lit("tavern"),
    }, &facets);
    expect_eq(facets.len, 1U);
    expect(query_test_strbuf_has(&facets, str_lit("tavern_props"), false));

    // Matching packs for colorable_only -> both dungeon_core (wall) and tavern_props (flag).
    assets_catalog_matching_packs(&env.cat, &env.cfg, (struct assets_query_opts) {
        .colorable_only = true,
    }, &facets);
    expect_eq(facets.len, 2U);
    expect(query_test_strbuf_has(&facets, str_lit("dungeon_core"), false));
    expect(query_test_strbuf_has(&facets, str_lit("tavern_props"), false));
}


static void t_query_empty_postings_and_dup_pack_id(void)
{
    // 1. Valid catalog with tags.len > 0 and asset_tags.len == 0 (tag_index.postings.v == nullptr).
    locus_cleanup(assets_catalog_builder_free) struct assets_catalog_builder b1 = {0};
    arr_push(&b1.packs, (struct assets_pack_rec) {
        .pack_id = assets_builder_add_str(&b1, str_lit("solo")),
        .name = assets_builder_add_str(&b1, str_lit("Solo")),
        .entry_count = 1U,
    });
    (void) assets_builder_intern_tag(&b1, str_lit("orphan_tag"));
    arr_push(&b1.entries, (struct assets_entry_rec) {
        .id = assets_uri_id(str_lit("fs:solo/a.png")),
        .uri = assets_builder_add_str(&b1, str_lit("fs:solo/a.png")),
        .name = assets_builder_add_str(&b1, str_lit("a")),
        .rel_path = assets_builder_add_str(&b1, str_lit("a.png")),
        .pack_ix = 0U,
        .kind = asset_kind_object,
    });

    locus_cleanup(strbuf_free) struct strbuf blob1 = {0};
    require(assets_idx_encode(&b1, &blob1));
    locus_cleanup(assets_catalog_free) struct assets_catalog cat1 = {0};
    require(assets_idx_open_mem(blob1.str, blob1.len, &cat1));
    expect_eq(cat1.tags.len, 1U);
    expect_eq(cat1.asset_tags.len, 0U);
    expect_null(cat1.tag_idx.postings.v);

    locus_cleanup(assets_query_res_free) struct assets_query_res res = {0};
    assets_catalog_query(&cat1, nullptr, (struct assets_query_opts) {
        .tag = str_lit("orphan_tag"),
    }, &res);
    expect_eq(assets_db_result_count(&res), 0U);

    // 2. Duplicate pack_id across two packs: both packs' entries match pack filter,
    //    and matching_packs deduplicates the returned pack_id.
    locus_cleanup(assets_catalog_builder_free) struct assets_catalog_builder b2 = {0};
    arr_push(&b2.packs, (struct assets_pack_rec) {
        .pack_id = assets_builder_add_str(&b2, str_lit("dup_pack")),
        .name = assets_builder_add_str(&b2, str_lit("Dup Pack A")),
        .entry_count = 1U,
        .is_pack_file = 1U,
    });
    arr_push(&b2.packs, (struct assets_pack_rec) {
        .pack_id = assets_builder_add_str(&b2, str_lit("dup_pack")),
        .name = assets_builder_add_str(&b2, str_lit("Dup Pack B")),
        .entry_count = 1U,
        .is_pack_file = 1U,
    });
    asset_id id_a = assets_uri_id(str_lit("dd:dup_pack/a.png"));
    asset_id id_b = assets_uri_id(str_lit("dd:dup_pack/b.png"));
    arr_push(&b2.entries, (struct assets_entry_rec) {
        .id = id_a,
        .uri = assets_builder_add_str(&b2, str_lit("dd:dup_pack/a.png")),
        .name = assets_builder_add_str(&b2, str_lit("alpha")),
        .rel_path = assets_builder_add_str(&b2, str_lit("a.png")),
        .pack_ix = 0U,
        .kind = asset_kind_object,
    });
    arr_push(&b2.entries, (struct assets_entry_rec) {
        .id = id_b,
        .uri = assets_builder_add_str(&b2, str_lit("dd:dup_pack/b.png")),
        .name = assets_builder_add_str(&b2, str_lit("beta")),
        .rel_path = assets_builder_add_str(&b2, str_lit("b.png")),
        .pack_ix = 1U,
        .kind = asset_kind_object,
    });

    locus_cleanup(strbuf_free) struct strbuf blob2 = {0};
    require(assets_idx_encode(&b2, &blob2));
    locus_cleanup(assets_catalog_free) struct assets_catalog cat2 = {0};
    require(assets_idx_open_mem(blob2.str, blob2.len, &cat2));
    expect(cat2.pack_idx.has_dups);

    assets_catalog_query(&cat2, nullptr, (struct assets_query_opts) {
        .pack_id = str_lit("dup_pack"),
    }, &res);
    expect_eq(assets_db_result_count(&res), 2U);
    expect_ne(assets_db_result_pos(&res, id_a), SIZE_MAX);
    expect_ne(assets_db_result_pos(&res, id_b), SIZE_MAX);

    locus_cleanup(strbuf_arr_free) strbuf_arr mp = {0};
    assets_catalog_matching_packs(&cat2, nullptr, (struct assets_query_opts) {0}, &mp);
    expect_eq(mp.len, 1U);
    expect(query_test_strbuf_has(&mp, str_lit("dup_pack"), false));

    // 3. Forged pack.entry_count values that wrap uint32_t back to entries.len must
    //    fall back to scanning entries rather than returning a wrapped total_active.
    struct assets_pack_rec *packs_mut = (struct assets_pack_rec *) cat2.packs.v;
    packs_mut[0].entry_count = UINT32_MAX;
    packs_mut[1].entry_count = cat2.entries.len + 1U;
    bits_grow(&cat2.pack_idx.disabled, cat2.packs.len);
    bits_set(&cat2.pack_idx.disabled, 1U);
    assets_catalog_query(&cat2, nullptr, (struct assets_query_opts) {0}, &res);
    expect_eq(res.total_active, 1U);
}


static void t_query_fuzzy_and_or(void)
{
    locus_cleanup(assets_catalog_builder_free) struct assets_catalog_builder b = {0};
    arr_push(&b.packs, (struct assets_pack_rec) {
        .pack_id = assets_builder_add_str(&b, str_lit("inn_pack")),
        .name = assets_builder_add_str(&b, str_lit("Inn Pack")),
        .author = assets_builder_add_str(&b, str_lit("Mapper")),
        .entry_count = 6U,
        .is_pack_file = 1U,
    });

    const char *names[6] = {
        "wooden_tavern_chair_02", // 0: exact "tavern" + exact "chair"
        "wooden_tavern_table_01", // 1: exact "tavern" only
        "stone_chair_01",         // 2: exact "chair" only
        "porch_lantern",          // 3: distance 1 from "torch" ("porch") -> tests -torch non-fuzz
        "iron_brazier",           // 4: transposition target for "brazeir"
        "oak_barrel",             // 5: unrelated to "tavern chair"
    };
    asset_id ids[6] = {0};
    for (size_t i = 0; i < array_len(names); ++i) {
        locus_cleanup(strbuf_free) struct strbuf uri = {0};
        strbuf_setf(&uri, "dd:inn_pack/textures/objects/%s.png", names[i]);
        ids[i] = assets_uri_id(strbuf_str(&uri));
        arr_push(&b.entries, (struct assets_entry_rec) {
            .id = ids[i],
            .uri = assets_builder_add_str(&b, strbuf_str(&uri)),
            .name = assets_builder_add_str(&b, make_str_cstr(names[i])),
            .rel_path = assets_builder_add_str(&b, make_str_cstr(names[i])),
            .pack_ix = 0U,
            .kind = asset_kind_object,
        });
    }

    locus_cleanup(strbuf_free) struct strbuf blob = {0};
    require(assets_idx_encode(&b, &blob));
    locus_cleanup(assets_catalog_free) struct assets_catalog cat = {0};
    require(assets_idx_open_mem(blob.str, blob.len, &cat));

    locus_cleanup(assets_query_res_free) struct assets_query_res res = {0};

    // 1. Multi-word OR with coverage-dominant relevance:
    //    "tavern chair" returns 2/2 hit first, then 1/2 hits, excluding unrelated assets.
    assets_catalog_query(&cat, nullptr, (struct assets_query_opts) {
        .text = str_lit("tavern chair"),
        .fuzzy_threshold = 0.75f,
    }, &res);
    require(expect_eq(assets_db_result_count(&res), 3U));
    expect_eq(assets_db_result_id(&res, 0), ids[0]); // wooden_tavern_chair_02 (2/2)
    expect_ne(assets_db_result_pos(&res, ids[1]), SIZE_MAX); // wooden_tavern_table_01 (1/2)
    expect_ne(assets_db_result_pos(&res, ids[2]), SIZE_MAX); // stone_chair_01 (1/2)
    expect_eq(assets_db_result_pos(&res, ids[5]), SIZE_MAX); // oak_barrel excluded

    // 2. Typo tolerance (transposition): "taevrn chari" matches 2/2 fuzzy first, then 1/2 fuzzy.
    assets_catalog_query(&cat, nullptr, (struct assets_query_opts) {
        .text = str_lit("taevrn chari"),
        .fuzzy_threshold = 0.75f,
    }, &res);
    require(expect_eq(assets_db_result_count(&res), 3U));
    expect_eq(assets_db_result_id(&res, 0), ids[0]);

    // 3. Single typo "brazeir" matches "iron_brazier" at 75%, but NOT at 100% (exact/substr only).
    assets_catalog_query(&cat, nullptr, (struct assets_query_opts) {
        .text = str_lit("brazeir"),
        .fuzzy_threshold = 0.75f,
    }, &res);
    require(expect_eq(assets_db_result_count(&res), 1U));
    expect_eq(assets_db_result_id(&res, 0), ids[4]);

    assets_catalog_query(&cat, nullptr, (struct assets_query_opts) {
        .text = str_lit("brazeir"),
        .fuzzy_threshold = 1.0f,
    }, &res);
    expect_eq(assets_db_result_count(&res), 0U);

    // 4. Lowering threshold to 0.50 catches 2-edit typos ("brazzy" -> "brazier", dist 2 / 7 = 0.71,
    //    and "chxyr" -> "chair", dist 2 / 5 = 0.60) that fail at 0.75.
    assets_catalog_query(&cat, nullptr, (struct assets_query_opts) {
        .text = str_lit("chxyr"),
        .fuzzy_threshold = 0.75f,
    }, &res);
    expect_eq(assets_db_result_count(&res), 0U);

    assets_catalog_query(&cat, nullptr, (struct assets_query_opts) {
        .text = str_lit("chxyr"),
        .fuzzy_threshold = 0.50f,
    }, &res);
    expect_eq(assets_db_result_count(&res), 2U);

    // 5. Negated tokens (-torch) are NEVER fuzzed so "porch_lantern" (dist 1, sim 0.80)
    //    stays visible at both 0.75 and 0.50!
    assets_catalog_query(&cat, nullptr, (struct assets_query_opts) {
        .text = str_lit("lantern -torch"),
        .fuzzy_threshold = 0.75f,
    }, &res);
    require(expect_eq(assets_db_result_count(&res), 1U));
    expect_eq(assets_db_result_id(&res, 0), ids[3]);

    assets_catalog_query(&cat, nullptr, (struct assets_query_opts) {
        .text = str_lit("porch -torch"),
        .fuzzy_threshold = 0.50f,
    }, &res);
    require(expect_eq(assets_db_result_count(&res), 1U));
    expect_eq(assets_db_result_id(&res, 0), ids[3]);
}

static void t_query_wall_end_filtering(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_query_wall_end_XXXXXX");
    require(dir.ok);

    locus_cleanup(strbuf_free) struct strbuf root = {0};
    path_join(&root, make_str_cstr(dir.path), str_lit("root"));
    locus_cleanup(strbuf_free) struct strbuf wall_dir = {0};
    path_join(&wall_dir, strbuf_str(&root), str_lit("textures/walls"));
    require(dir_create_all(strbuf_str(&wall_dir)));

    struct image img = image_new(4, 4);
    locus_cleanup(strbuf_free) struct strbuf p_wall = {0};
    locus_cleanup(strbuf_free) struct strbuf p_end = {0};
    path_join(&p_wall, strbuf_str(&wall_dir), str_lit("stone_wall.png"));
    path_join(&p_end, strbuf_str(&wall_dir), str_lit("stone_wall_end.png"));
    require(image_save(&img, strbuf_str(&p_wall)));
    require(image_save(&img, strbuf_str(&p_end)));

    // Second pack containing only a wall_end asset with a unique tag to verify matching_packs/tags.
    locus_cleanup(image_buf_free) struct image_buf png_bytes =
            image_encode(&img, (struct image_opts) { .format = image_format_png });
    require(png_bytes.data && png_bytes.len);
    image_free(&img);

    static const char cap_pack_json[] =
        "{\"id\":\"cap_pack\",\"name\":\"Cap Pack\",\"author\":\"Tester\"}";
    static const char cap_tags_json[] =
        "{\"tags\":{\"cap_only\":[\"textures/walls/cap_only_wall_end.png\"]}}";
    struct pck_test_item pck_items[] = {
        { "res://pack.json", cap_pack_json, sizeof(cap_pack_json) - 1U },
        { "res://data/default.dungeondraft_tags", cap_tags_json, sizeof(cap_tags_json) - 1U },
        { "res://textures/walls/cap_only_wall_end.png", png_bytes.data, png_bytes.len },
    };
    locus_cleanup(strbuf_free) struct strbuf pck_path = {0};
    path_join(&pck_path, strbuf_str(&root), str_lit("cap_pack.dungeondraft_pack"));
    pck_test_write_v1(test_loc_here(), strbuf_cstr(&pck_path), pck_items, array_len(pck_items));

    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .default_root = strbuf_str(&root),
        .no_default_root = true,
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));

    asset_id wall_id = assets_uri_id(str_lit("fs:default/textures/walls/stone_wall.png"));
    asset_id end_id = assets_uri_id(str_lit("fs:default/textures/walls/stone_wall_end.png"));
    asset_id cap_only_id = assets_uri_id(str_lit("dd:cap_pack/textures/walls/cap_only_wall_end.png"));

    // Default queries hide wall_end assets and omit wall_end-only facets.
    locus_cleanup(assets_query_res_free) struct assets_query_res res = {0};
    assets_query(db, (struct assets_query_opts) { .kind = asset_kind_wall }, &res);
    expect_eq(res.total_active, 1U);
    expect_eq(assets_db_result_count(&res), 1U);
    expect_ne(assets_db_result_pos(&res, wall_id), SIZE_MAX);
    expect_eq(assets_db_result_pos(&res, end_id), SIZE_MAX);
    expect_eq(assets_db_result_pos(&res, cap_only_id), SIZE_MAX);

    locus_cleanup(strbuf_arr_free) strbuf_arr tags = {0};
    assets_db_matching_tags(db, (struct assets_query_opts) {0}, &tags);
    expect(!query_test_strbuf_has(&tags, str_lit("cap_only"), true));

    locus_cleanup(strbuf_arr_free) strbuf_arr packs = {0};
    assets_db_matching_packs(db, (struct assets_query_opts) {0}, &packs);
    expect(!query_test_strbuf_has(&packs, str_lit("cap_pack"), false));

    // include_wall_ends = true returns wall_end assets and their facets.
    assets_query(db, (struct assets_query_opts) {
        .kind = asset_kind_wall,
        .include_wall_ends = true,
    }, &res);
    expect_eq(res.total_active, 3U);
    expect_eq(assets_db_result_count(&res), 3U);
    expect_ne(assets_db_result_pos(&res, wall_id), SIZE_MAX);
    expect_ne(assets_db_result_pos(&res, end_id), SIZE_MAX);
    expect_ne(assets_db_result_pos(&res, cap_only_id), SIZE_MAX);

    assets_db_matching_tags(db, (struct assets_query_opts) { .include_wall_ends = true }, &tags);
    expect(query_test_strbuf_has(&tags, str_lit("cap_only"), true));

    assets_db_matching_packs(db, (struct assets_query_opts) { .include_wall_ends = true }, &packs);
    expect(query_test_strbuf_has(&packs, str_lit("cap_pack"), false));

    // assets_db_info() and assets_db_links() remain unfiltered.
    struct assets_info info = {0};
    expect(assets_db_info(db, end_id, &info));
    expect_eq(info.kind, asset_kind_wall);
    expect(info.flags & asset_flag_wall_end);

    struct assets_link links[4] = {0};
    size_t n_links = assets_db_links(db, wall_id, links, array_len(links));
    require(expect_eq(n_links, 1U));
    expect_eq(links[0].kind, asset_link_wall_end);
    expect_eq(links[0].target, end_id);

    assets_db_free(db);
}

static void t_query_kind_mask(void)
{
    expect_eq(asset_kind_bit(asset_kind_nil), 0U);
    expect_eq(asset_kind_bit(asset_kind_len), 0U);
    expect_ne(asset_kind_bit(asset_kind_object), 0U);
    expect_ne(asset_kind_bit(asset_kind_portal), 0U);
    expect_eq(asset_kind_bit(asset_kind_object) & asset_kind_bit(asset_kind_portal), 0U);

    locus_cleanup(assets_catalog_builder_free) struct assets_catalog_builder b = {0};
    struct
    {
        const char *pack_id;
        const char *tag;
        const char *name;
        enum asset_kind kind;
    } items[] = {
        { "pack_obj",    "tag_obj",    "oak_table",    asset_kind_object },
        { "pack_portal", "tag_portal", "iron_door",    asset_kind_portal },
        { "pack_wall",   "tag_wall",   "stone_wall",   asset_kind_wall   },
        { "pack_floor",  "tag_floor",  "cobble_floor", asset_kind_floor  },
        { "pack_prefab", "tag_prefab", "tavern_set",   asset_kind_prefab },
    };

    asset_id ids[array_len(items)] = {0};
    for (size_t i = 0; i < array_len(items); ++i) {
        arr_push(&b.packs, (struct assets_pack_rec) {
            .pack_id = assets_builder_add_str(&b, make_str_cstr(items[i].pack_id)),
            .name = assets_builder_add_str(&b, make_str_cstr(items[i].pack_id)),
            .author = assets_builder_add_str(&b, str_lit("Tester")),
            .entry_count = 1U,
            .is_pack_file = 1U,
        });
        uint32_t tag_off = 0U;
        struct str tname = make_str_cstr(items[i].tag);
        uint32_t tag_cnt = query_test_add_tags(&b, &tname, 1U, &tag_off);

        locus_cleanup(strbuf_free) struct strbuf uri = {0};
        strbuf_setf(&uri, "dd:%s/%s.png", items[i].pack_id, items[i].name);
        ids[i] = assets_uri_id(strbuf_str(&uri));
        arr_push(&b.entries, (struct assets_entry_rec) {
            .id = ids[i],
            .uri = assets_builder_add_str(&b, strbuf_str(&uri)),
            .name = assets_builder_add_str(&b, make_str_cstr(items[i].name)),
            .rel_path = assets_builder_add_str(&b, make_str_cstr(items[i].name)),
            .pack_ix = (uint32_t) i,
            .tags = { .off = tag_off, .len = tag_cnt },
            .kind = items[i].kind,
        });
    }

    locus_cleanup(strbuf_free) struct strbuf blob = {0};
    require(assets_idx_encode(&b, &blob));
    locus_cleanup(assets_catalog_free) struct assets_catalog cat = {0};
    require(assets_idx_open_mem(blob.str, blob.len, &cat));

    locus_cleanup(assets_query_res_free) struct assets_query_res res = {0};
    locus_cleanup(strbuf_arr_free) strbuf_arr packs = {0};
    locus_cleanup(strbuf_arr_free) strbuf_arr tags = {0};

    // Unrestricted mask (0) returns all 5 kinds.
    assets_catalog_query(&cat, nullptr, (struct assets_query_opts) {0}, &res);
    expect_eq(assets_db_result_count(&res), 5U);

    // Portal | Object mask with kind == nil returns only object and portal, and scopes facets.
    uint32_t portal_mask = asset_kind_bit(asset_kind_portal) | asset_kind_bit(asset_kind_object);
    assets_catalog_query(&cat, nullptr, (struct assets_query_opts) {
        .kind_mask = portal_mask,
    }, &res);
    expect_eq(assets_db_result_count(&res), 2U);
    expect_ne(assets_db_result_pos(&res, ids[0]), SIZE_MAX);
    expect_ne(assets_db_result_pos(&res, ids[1]), SIZE_MAX);
    expect_eq(assets_db_result_pos(&res, ids[2]), SIZE_MAX);
    expect_eq(assets_db_result_pos(&res, ids[3]), SIZE_MAX);
    expect_eq(assets_db_result_pos(&res, ids[4]), SIZE_MAX);

    assets_catalog_matching_packs(&cat, nullptr, (struct assets_query_opts) {
        .kind_mask = portal_mask,
    }, &packs);
    expect_eq(packs.len, 2U);
    expect(query_test_strbuf_has(&packs, str_lit("pack_obj"), false));
    expect(query_test_strbuf_has(&packs, str_lit("pack_portal"), false));
    expect(!query_test_strbuf_has(&packs, str_lit("pack_wall"), false));

    assets_catalog_matching_tags(&cat, nullptr, (struct assets_query_opts) {
        .kind_mask = portal_mask,
    }, &tags);
    expect_eq(tags.len, 2U);
    expect(query_test_strbuf_has(&tags, str_lit("tag_obj"), true));
    expect(query_test_strbuf_has(&tags, str_lit("tag_portal"), true));
    expect(!query_test_strbuf_has(&tags, str_lit("tag_floor"), true));

    // Intersecting kind_mask with an allowed kind narrows to that kind; disallowed kind returns 0.
    assets_catalog_query(&cat, nullptr, (struct assets_query_opts) {
        .kind = asset_kind_object,
        .kind_mask = portal_mask,
    }, &res);
    expect_eq(assets_db_result_count(&res), 1U);
    expect_eq(assets_db_result_id(&res, 0), ids[0]);

    assets_catalog_query(&cat, nullptr, (struct assets_query_opts) {
        .kind = asset_kind_wall,
        .kind_mask = portal_mask,
    }, &res);
    expect_eq(assets_db_result_count(&res), 0U);
}

static void t_query_prefilter_tables_and_sort_key(void)
{
    locus_cleanup(assets_catalog_builder_free) struct assets_catalog_builder b = {0};
    arr_push(&b.packs, (struct assets_pack_rec) {
        .pack_id = assets_builder_add_str(&b, str_lit("castle_pack")),
        .name = assets_builder_add_str(&b, str_lit("Castle Pack")),
        .author = assets_builder_add_str(&b, str_lit("BrickBuilder")),
        .entry_count = 7U,
        .is_pack_file = 1U,
    });

    const char *names[7] = {
        "dungeon_floor_02",       // 0: >= 8-byte shared prefix, middle
        "Dungeon_Floor_01",       // 1: >= 8-byte shared prefix, earliest (mixed case)
        "dungeon_floor_10",       // 2: >= 8-byte shared prefix, latest
        "dun",                    // 3: < 8-byte prefix (tests 0-padding of sort_key)
        "dungeon",                // 4: 7-byte exact prefix
        "ox",                     // 5: max_word_len = 2 (tests length/mask prefilter)
        "torch_sconce",           // 6: fuzzy name target for "torhc" + tag/pack dominance
    };
    const char *tags[7] = {
        "cobble", "cobble", "cobble", "brick", "brick", "tiny", "torhc_tag",
    };

    asset_id ids[7] = {0};
    for (size_t i = 0; i < array_len(names); ++i) {
        locus_cleanup(strbuf_free) struct strbuf uri = {0};
        strbuf_setf(&uri, "dd:castle_pack/objects/%s.png", names[i]);
        ids[i] = assets_uri_id(strbuf_str(&uri));
        uint32_t tag_off = 0;
        struct str t = make_str_cstr(tags[i]);
        uint32_t tag_len = query_test_add_tags(&b, &t, 1U, &tag_off);

        arr_push(&b.entries, (struct assets_entry_rec) {
            .id = ids[i],
            .uri = assets_builder_add_str(&b, strbuf_str(&uri)),
            .name = assets_builder_add_str(&b, make_str_cstr(names[i])),
            .rel_path = assets_builder_add_str(&b, make_str_cstr(names[i])),
            .pack_ix = 0U,
            .tags = { .off = tag_off, .len = tag_len },
            .kind = asset_kind_object,
        });
    }

    locus_cleanup(strbuf_free) struct strbuf blob = {0};
    require(assets_idx_encode(&b, &blob));
    locus_cleanup(assets_catalog_free) struct assets_catalog cat = {0};
    require(assets_idx_open_mem(blob.str, blob.len, &cat));
    expect_eq(cat.search_meta.len, 7U);
    expect_eq((uint32_t) (cat.search_meta.v[5].name_mask >> 56), 2U);
    expect_eq((uint32_t) (cat.search_meta.v[0].name_mask >> 56), 7U); // "dungeon"

    locus_cleanup(assets_query_res_free) struct assets_query_res res = {0};

    // 1. 64-bit prefix sort key + full str_cmp_ci fallback for >= 8-byte shared prefixes.
    assets_catalog_query(&cat, nullptr, (struct assets_query_opts) {
        .sort = assets_sort_name,
    }, &res);
    require(expect_eq(assets_db_result_count(&res), 7U));
    expect_eq(assets_db_result_id(&res, 0), ids[3]); // "dun"
    expect_eq(assets_db_result_id(&res, 1), ids[4]); // "dungeon"
    expect_eq(assets_db_result_id(&res, 2), ids[1]); // "Dungeon_Floor_01"
    expect_eq(assets_db_result_id(&res, 3), ids[0]); // "dungeon_floor_02"
    expect_eq(assets_db_result_id(&res, 4), ids[2]); // "dungeon_floor_10"
    expect_eq(assets_db_result_id(&res, 5), ids[5]); // "ox"
    expect_eq(assets_db_result_id(&res, 6), ids[6]); // "torch_sconce"

    // 2. max_word_len prefilter rejects "abcdefgh" against "ox" (max_word = 2),
    //    while "ox" does not match fuzzy "ax" at 0.75 (diff=1, max_dist=0).
    assets_catalog_query(&cat, nullptr, (struct assets_query_opts) {
        .text = str_lit("abcdefgh"),
        .fuzzy_threshold = 0.65f,
    }, &res);
    expect_eq(assets_db_result_count(&res), 0U);

    // 3. Fuzzy score dominance & tag/pack lookup tables:
    //    "torch" matches entry 6 by substring (2500) and "torhc" matches entry 6 by
    //    fuzzy name (100+...) while not false-matching short words.
    assets_catalog_query(&cat, nullptr, (struct assets_query_opts) {
        .text = str_lit("torhc"),
        .fuzzy_threshold = 0.75f,
    }, &res);
    require(expect_eq(assets_db_result_count(&res), 1U));
    expect_eq(assets_db_result_id(&res, 0), ids[6]);

    // 4. Pack table fuzzy match ("BrickBulder" -> author "BrickBuilder").
    assets_catalog_query(&cat, nullptr, (struct assets_query_opts) {
        .text = str_lit("BrickBulder"),
        .fuzzy_threshold = 0.75f,
    }, &res);
    expect_eq(assets_db_result_count(&res), 7U);
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case query_tests[] = {
    test_case(query_ranking_and_tokens),
    test_case(query_filters_and_sorts),
    test_case(query_multi_tag_union_filter),
    test_case(query_multi_pack_union_and_facets),
    test_case(query_empty_postings_and_dup_pack_id),
    test_case(query_fuzzy_and_or),
    test_case(query_wall_end_filtering),
    test_case(query_kind_mask),
    test_case(query_prefilter_tables_and_sort_key),
};
