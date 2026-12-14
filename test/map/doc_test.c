/* doc_test.c
   Rémi Attab (remi.attab@gmail.com), 14 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

struct doc_shift_probe
{
    size_t calls;
    double last_dx, last_dy;
    struct map *last_map;
};

static void doc_shift_hook_cb(struct map *m, double dx, double dy, void *ctx)
{
    struct doc_shift_probe *p = ctx;
    p->calls++;
    p->last_dx = dx;
    p->last_dy = dy;
    p->last_map = m;
}

static void doc_shift_hook_noop(struct map *, double, double, void *ctx)
{
    size_t *n = ctx;
    (*n)++;
}

static void doc_cleanup_map(struct map **m)
{
    map_free(*m);
}

static struct map_layer_def doc_make_layer_def(
        const char *name, double shadow_h, uint8_t slot)
{
    return (struct map_layer_def) {
        .name = strbuf_from(make_str_cstr(name)),
        .shadow_h = shadow_h,
        .slot = slot,
        .visible = true,
        .locked = false,
        .printable = true,
    };
}

static void doc_check_default_stack(
        struct test_loc loc, const map_layer_def_arr *defs)
{
    static const struct
    {
        const char *name;
        double shadow_h;
        uint8_t slot;
        bool printable;
    } exp[10] = {
        { "Underfloor", 0.0,      1,  true  },
        { "Floor",      0.0,      2,  true  },
        { "Ground",     0.0,      3,  true  },
        { "Low Props",  0.5,      4,  true  },
        { "Mid Props",  1.0,      5,  true  },
        { "Tall Props", 2.5,      6,  true  },
        { "Walls",      INFINITY, 7,  true  },
        { "Canopy",     3.5,      8,  true  },
        { "Labels",     0.0,      9,  true  },
        { "GM Notes",   0.0,      10, false },
    };

    test_scope_push(loc, "len=%zu", defs->len);
    expect_eq(defs->len, 10UL);
    size_t n = locus_min(defs->len, array_len(exp));
    for (size_t i = 0; i < n; ++i) {
        expect_str_eq(strbuf_cstr(&defs->v[i].name), exp[i].name);
        expect_eq(defs->v[i].slot, exp[i].slot);
        expect(defs->v[i].visible);
        expect(!defs->v[i].locked);
        expect_eq(defs->v[i].printable, exp[i].printable);
        if (isinf(exp[i].shadow_h)) expect(isinf(defs->v[i].shadow_h) && defs->v[i].shadow_h > 0.0);
        else expect_near(defs->v[i].shadow_h, exp[i].shadow_h, 0.0);
    }
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// tests
// -----------------------------------------------------------------------------

static void t_doc_types_and_ids(void)
{
    for (enum map_kind k = map_kind_nil; k < map_kind_len; ++k) {
        struct str s = map_kind_str(k);
        expect(s.len > 0);
        expect_eq(map_kind_parse(s), k);
    }
    expect_eq(map_kind_parse(str_lit("WALL")), map_kind_wall);
    expect_eq(map_kind_parse(str_lit("Portal")), map_kind_portal);
    expect_eq(map_kind_parse(str_lit("unknown")), map_kind_nil);
    expect_eq(map_kind_parse(str_nil()), map_kind_nil);

    expect_eq(map_id_nil, 0ULL);
    expect_eq(map_id_kind(map_id_nil), map_kind_nil);
    expect_eq(map_id_seq(map_id_nil), 0ULL);

    map_id max_id = make_map_id(map_kind_light, map_id_seq_mask);
    expect_eq(map_id_kind(max_id), map_kind_light);
    expect_eq(map_id_seq(max_id), map_id_seq_mask);

    // Asset ref decoupling & self-aliasing.
    expect_eq(map_asset_uri_id(str_nil()), 0ULL);
    expect_ne(map_asset_uri_id(str_lit("res://tiles/stone.png")), 0ULL);

    locus_cleanup(map_asset_ref_free) struct map_asset_ref ref = {0};
    locus_cleanup(map_asset_ref_free) struct map_asset_ref copy = {0};
    map_asset_ref_set(&ref, str_lit("pack://props/chair.webp"), 128, 256);
    expect_eq(ref.asset_id, map_asset_uri_id(str_lit("pack://props/chair.webp")));
    expect_eq(ref.w, 128U);
    expect_eq(ref.h, 256U);

    map_asset_ref_set(&ref, strbuf_str(&ref.uri), 64, 64);
    expect_str_eq(strbuf_cstr(&ref.uri), "pack://props/chair.webp");
    expect_eq(ref.w, 64U);

    map_asset_ref_copy(&copy, &ref);
    expect_eq(copy.asset_id, ref.asset_id);
    expect_str_eq(strbuf_cstr(&copy.uri), strbuf_cstr(&ref.uri));
    expect_eq(copy.w, 64U);
    expect_eq(copy.h, 64U);

    map_asset_ref_clear(&ref);
    expect_eq(ref.asset_id, 0ULL);
    expect_eq(ref.uri.len, 0UL);
    expect_eq(ref.w, 0U);
}

static void t_doc_default_layers_cfg(void)
{
    locus_cleanup(strbuf_free) struct strbuf home_cfg = {0};
    if (map_config_path(&home_cfg))
        expect(str_ends_with(strbuf_str(&home_cfg), str_lit("/.locus/locus.cfg")));

    locus_cleanup(map_layer_def_arr_free) map_layer_def_arr defs = {0};
    map_layer_cfg_default(&defs);
    doc_check_default_stack(test_loc_here(), &defs);

    // Memory round-trip preserving +INFINITY as `inf`.
    locus_cleanup(strbuf_free) struct strbuf saved = {0};
    expect(map_layer_cfg_save_mem(&defs, &saved));
    expect(str_contains(strbuf_str(&saved), str_lit("(shadow-h inf)")));

    locus_cleanup(map_layer_def_arr_free) map_layer_def_arr loaded = {0};
    expect(map_layer_cfg_load_mem(&loaded, str_lit("<mem>"), strbuf_str(&saved)));
    doc_check_default_stack(test_loc_here(), &loaded);

    // Missing (default-layers ...) returns true and populates built-in defaults.
    expect(map_layer_cfg_load_mem(&loaded, str_lit("<siblings>"),
            str_lit("(window (w 1280) (h 800))\n(keybindings (save \"Ctrl+S\"))\n")));
    doc_check_default_stack(test_loc_here(), &loaded);

    // Empty source returns true with defaults.
    expect(map_layer_cfg_load_mem(&loaded, str_lit("<empty>"), str_nil()));
    doc_check_default_stack(test_loc_here(), &loaded);

    // Duplicate slots deduplicate and oversized names cap to map_name_max.
    char long_name[200];
    memset(long_name, 'a', sizeof(long_name));
    locus_cleanup(strbuf_free) struct strbuf dup_cfg = {0};
    strbuf_setf(&dup_cfg,
            "(default-layers\n"
            "  (layer (name \"%.*s\") (shadow-h 1.5) (slot 4))\n"
            "  (layer (name \"Second\") (shadow-h 0.0) (slot 4) (printable false)))",
            (int) sizeof(long_name), long_name);
    expect(map_layer_cfg_load_mem(&loaded, str_lit("<dup>"), strbuf_str(&dup_cfg)));
    expect_eq(loaded.len, 2UL);
    expect_eq(loaded.v[0].name.len, map_name_max);
    expect_eq(loaded.v[0].slot, 4);
    expect_eq(loaded.v[1].slot, 0);
    expect(!loaded.v[1].printable);

    // Multibyte UTF-8 straddling map_name_max truncates cleanly at codepoint boundary.
    char utf8_name[map_name_max + 8];
    memset(utf8_name, 'x', sizeof(utf8_name));
    utf8_name[map_name_max - 1] = (char) 0xC3;
    utf8_name[map_name_max] = (char) 0xA9;
    strbuf_setf(&dup_cfg, "(default-layers (layer (name \"%.*s\") (shadow-h 0.0)))",
            (int) sizeof(utf8_name), utf8_name);
    expect(map_layer_cfg_load_mem(&loaded, str_lit("<utf8>"), strbuf_str(&dup_cfg)));
    expect_eq(loaded.v[0].name.len, map_name_max - 1);

    // map_layer_def_arr_copy handles normal and self-alias copies.
    locus_cleanup(map_layer_def_arr_free) map_layer_def_arr copied = {0};
    map_layer_def_arr_copy(&copied, &loaded);
    expect_eq(copied.len, loaded.len);
    expect_str_eq(strbuf_cstr(&copied.v[0].name), strbuf_cstr(&loaded.v[0].name));
    map_layer_def_arr_copy(&copied, &copied);
    expect_eq(copied.len, loaded.len);

    // Malformed / invalid configs fail cleanly and populate defaults as fallback.
    static const char *const bad_cfgs[] = {
        "(default-layers",
        "(default-layers)",
        "(default-layers (layer (name \"\") (shadow-h 0.0)))",
        "(default-layers (layer (name \"Bad\") (shadow-h -1.0)))",
        "(default-layers (layer (name \"Bad\") (shadow-h bogus)))",
        "(default-layers (layer (name \"Bad\") (slot 11)))",
    };
    for (size_t i = 0; i < array_len(bad_cfgs); ++i) {
        test_scope("bad_cfg=%zu", i) {
            expect(!map_layer_cfg_load_mem(
                    &loaded, str_lit("<bad>"), make_str_cstr(bad_cfgs[i])));
            doc_check_default_stack(test_loc_here(), &loaded);
        }
    }

    // Invalid save_mem rejects duplicate slots and negative heights.
    locus_cleanup(map_layer_def_arr_free) map_layer_def_arr bad_defs = {0};
    expect(!map_layer_cfg_save_mem(&bad_defs, &saved));
    arr_push(&bad_defs, doc_make_layer_def("A", 1.0, 2));
    arr_push(&bad_defs, doc_make_layer_def("B", 1.0, 2));
    expect(!map_layer_cfg_save_mem(&bad_defs, &saved));
    bad_defs.v[1].slot = 3;
    bad_defs.v[1].shadow_h = -0.5;
    expect(!map_layer_cfg_save_mem(&bad_defs, &saved));

    // File splice preserves sibling (window ...) and (keybindings ...) forms.
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_map_cfg_XXXXXX");
    require(dir.ok);
    locus_cleanup(strbuf_free) struct strbuf cfg_path = {0};
    path_join(&cfg_path, make_str_cstr(dir.path), str_lit("locus.cfg"));

    // Missing file returns true with defaults.
    expect(map_layer_cfg_load(&loaded, strbuf_str(&cfg_path)));
    doc_check_default_stack(test_loc_here(), &loaded);

    const char *seed =
            "; user config\n"
            "(window (w 1440) (h 900) (maximized true))\n"
            "(keybindings (file_save \"Ctrl+S\"))\n";
    test_write_file(test_loc_here(), strbuf_cstr(&cfg_path), seed, strlen(seed));
    require(!test_failed());

    locus_cleanup(map_layer_def_arr_free) map_layer_def_arr custom = {0};
    arr_push(&custom, doc_make_layer_def("Floor", 0.0, 1));
    arr_push(&custom, doc_make_layer_def("Walls", INFINITY, 7));
    expect(map_layer_cfg_save(&custom, strbuf_str(&cfg_path)));

    locus_cleanup(strbuf_free) struct strbuf file_text = {0};
    expect(file_read_all(strbuf_str(&cfg_path), file_read_default_max, &file_text));
    expect(str_contains(strbuf_str(&file_text), str_lit("; user config")));
    expect(str_contains(strbuf_str(&file_text), str_lit("(window (w 1440) (h 900) (maximized true))")));
    expect(str_contains(strbuf_str(&file_text), str_lit("(keybindings (file_save \"Ctrl+S\"))")));
    expect(str_contains(strbuf_str(&file_text), str_lit("(default-layers")));

    expect(map_layer_cfg_load(&loaded, strbuf_str(&cfg_path)));
    expect_eq(loaded.len, 2UL);
    expect_str_eq(strbuf_cstr(&loaded.v[0].name), "Floor");
    expect_str_eq(strbuf_cstr(&loaded.v[1].name), "Walls");
    expect(isinf(loaded.v[1].shadow_h) && loaded.v[1].shadow_h > 0.0);
}

static void t_doc_levels_and_layers(void)
{
    locus_cleanup(doc_cleanup_map) struct map *m =
            map_alloc_preset(map_preset_ansi_c, str_lit("Keep"), nullptr, 0);
    require_not_null(m);
    expect(map_validate(m));
    expect_eq(m->grid.w, 18U);
    expect_eq(m->grid.h, 24U);
    expect_eq(m->levels.len, 1UL);

    struct map_level *lvl0 = map_active_level(m);
    require_not_null(lvl0);
    map_id lvl0_id = lvl0->id;
    expect_eq(lvl0->layers.len, 10UL);
    expect(!map_del_level(m, lvl0_id)); // Cannot delete last level.

    // Add, move, lookup, and delete levels.
    map_id cellar_id = map_add_level(m, str_lit("Cellar"), 0);
    map_id roof_id = map_add_level(m, str_lit("Roof"), SIZE_MAX);
    expect_ne(cellar_id, map_id_nil);
    expect_ne(roof_id, map_id_nil);
    expect_eq(map_add_level(m, str_nil(), 0), map_id_nil);
    expect_eq(map_level_index(m, cellar_id), 0UL);
    expect_eq(map_level_index(m, lvl0_id), 1UL);
    expect_eq(map_level_index(m, roof_id), 2UL);
    expect(map_validate(m));

    expect(map_move_level(m, roof_id, 0));
    expect_eq(map_level_index(m, roof_id), 0UL);
    expect_eq(map_level_index(m, cellar_id), 1UL);
    expect_eq(map_level_index(m, lvl0_id), 2UL);
    expect(map_move_level(m, roof_id, SIZE_MAX));
    expect_eq(map_level_index(m, roof_id), 2UL);
    expect(map_validate(m));

    expect(map_set_active_level(m, roof_id));
    expect(map_active_level_c(m)->id == roof_id);
    map_level_set_bg(map_active_level(m),
            str_lit("res://bg/slate.png"), 512, 512, 1.5, make_rgba(200, 210, 220, 255), true);
    expect_near(map_active_level_c(m)->bg_scale, 1.5, 0.0);
    map_level_set_bg(map_active_level(m),
            str_nil(), 0, 0, -2.0, rgba_white(), false);
    expect_eq(map_active_level_c(m)->bg.asset_id, 0ULL);
    expect_eq(map_active_level_c(m)->bg.uri.len, 0UL);
    expect_near(map_active_level_c(m)->bg_scale, 1.0, 0.0);
    map_level_set_bg(map_active_level(m),
            str_lit("res://bg/slate.png"), 512, 512, INFINITY, rgba_white(), false);
    expect_near(map_active_level_c(m)->bg_scale, 1.0, 0.0);
    expect(map_validate(m));

    expect(map_del_level(m, roof_id));
    expect_null(map_level(m, roof_id));
    expect_eq(map_level_index(m, roof_id), SIZE_MAX);
    expect(map_active_level_c(m) != nullptr);
    expect(map_validate(m));

    // Layer CRUD, slot uniqueness (1..10), height validation, and name validation.
    struct map_level *lvl = map_level(m, lvl0_id);
    require_not_null(lvl);
    map_id walls_id = lvl->layers.v[6].id;
    expect_eq(lvl->layers.v[6].slot, 7);
    expect_eq(map_layer_index(lvl, walls_id), 6UL);

    struct map_layer_def custom_def = doc_make_layer_def("Pillars", 2.0, 7);
    map_id pillars_id = map_add_layer(m, lvl0_id, &custom_def, 7);
    map_layer_def_free(&custom_def);
    expect_ne(pillars_id, map_id_nil);
    expect_eq(map_layer_index(lvl, pillars_id), 7UL);
    // Sibling layer on same level had slot 7 cleared to 0; other level unaffected.
    expect_eq(map_layer_c(m, walls_id, nullptr)->slot, 0);
    expect_eq(map_layer_c(m, pillars_id, nullptr)->slot, 7);
    expect_eq(map_level_c(m, cellar_id)->layers.v[6].slot, 7);
    expect(map_validate(m));

    expect(map_layer_set_slot(m, walls_id, 10));
    expect_eq(map_layer_c(m, walls_id, nullptr)->slot, 10);
    expect_eq(lvl->layers.v[10].slot, 0); // GM Notes on same level yielded slot 10.
    expect(!map_layer_set_slot(m, walls_id, 11));
    expect(map_layer_set_slot(m, walls_id, 0));
    expect_eq(map_layer_c(m, walls_id, nullptr)->slot, 0);

    expect(!map_layer_set_height(m, pillars_id, -0.1));
    expect(!map_layer_set_height(m, pillars_id, NAN));
    expect(!map_layer_set_height(m, pillars_id, -INFINITY));
    expect(map_layer_set_height(m, pillars_id, INFINITY));
    expect(map_layer_set_height(m, pillars_id, 0.0));
    expect(map_layer_set_name(m, pillars_id, str_lit("Columns")));
    expect(!map_layer_set_name(m, pillars_id, str_nil()));
    struct map_layer *pillars_p = map_layer(m, pillars_id, nullptr);
    expect(map_layer_set_name(m, pillars_id, str_head(strbuf_str(&pillars_p->name), 3)));
    expect_str_eq(strbuf_cstr(&pillars_p->name), "Col");

    expect(map_move_layer(m, pillars_id, 0));
    expect_eq(map_layer_index(lvl, pillars_id), 0UL);
    expect(map_move_layer(m, pillars_id, SIZE_MAX));
    expect_eq(map_layer_index(lvl, pillars_id), lvl->layers.len - 1);
    expect(map_set_active_level(m, lvl0_id));
    expect(map_set_active_layer(m, pillars_id));
    expect(map_active_layer(m)->id == pillars_id);
    expect(map_validate(m));

    // Deleting active layer falls back to a valid sibling; cannot delete last layer.
    expect(map_del_layer(m, pillars_id));
    expect_null(map_layer(m, pillars_id, nullptr));
    expect(map_active_layer(m) != nullptr);
    while (lvl->layers.len > 1)
        expect(map_del_layer(m, lvl->layers.v[lvl->layers.len - 1].id));
    expect(!map_del_layer(m, lvl->layers.v[0].id));
    expect(map_validate(m));

    // map_max_layers and map_max_levels ceilings.
    while (lvl->layers.len < map_max_layers) {
        struct map_layer_def d = doc_make_layer_def("Extra", 0.0, 0);
        expect_ne(map_add_layer(m, lvl0_id, &d, SIZE_MAX), map_id_nil);
        map_layer_def_free(&d);
    }
    {
        struct map_layer_def d = doc_make_layer_def("Overflow", 0.0, 0);
        expect_eq(map_add_layer(m, lvl0_id, &d, 0), map_id_nil);
        map_layer_def_free(&d);
    }
    while (m->levels.len < map_max_levels)
        expect_ne(map_add_level(m, str_lit("Floor"), SIZE_MAX), map_id_nil);
    expect_eq(map_add_level(m, str_lit("TooMany"), 0), map_id_nil);
    expect(map_validate(m));

    // map_alloc with {0} grid falls back to default grid and deduplicates custom layer slots.
    struct map_layer_def custom_stack[2] = {
        doc_make_layer_def("Base", 0.0, 3),
        doc_make_layer_def("DupSlot", 1.0, 3),
    };
    locus_cleanup(doc_cleanup_map) struct map *m_def = map_alloc((struct map_opts) {
        .default_layers = custom_stack,
        .default_layers_len = array_len(custom_stack),
    });
    map_layer_def_free(&custom_stack[0]);
    map_layer_def_free(&custom_stack[1]);
    require_not_null(m_def);
    expect_eq(m_def->grid.w, map_grid_default().w);
    expect_eq(m_def->grid.h, map_grid_default().h);
    expect_eq(m_def->grid.ppi, map_grid_default().ppi);
    expect_eq(m_def->default_layers.len, 2UL);
    expect_eq(m_def->default_layers.v[0].slot, 3);
    expect_eq(m_def->default_layers.v[1].slot, 0);
    expect_eq(m_def->levels.v[0].layers.v[0].slot, 3);
    expect_eq(m_def->levels.v[0].layers.v[1].slot, 0);
    expect(map_validate(m_def));
}

static void t_doc_resize_and_shift_hooks(void)
{
    locus_cleanup(doc_cleanup_map) struct map *m = map_alloc((struct map_opts) {
        .name = str_lit("Castle"),
        .grid = map_grid_from_preset(map_preset_vtt_small),
    });
    require_not_null(m);

    map_id lvl0_id = m->levels.v[0].id;
    map_id lvl1_id = map_add_level(m, str_lit("Upper"), 1);
    require(lvl1_id != map_id_nil);

    struct map_level *lvl0 = map_level(m, lvl0_id);
    struct map_level *lvl1 = map_level(m, lvl1_id);

    // Overhanging art outside [0..W]x[0..H] must survive resize & shift cleanly.
    bvh_node overhang = bvh_insert(
            &lvl0->spatial, make_bbox(-5.0, -3.0, -1.0, 2.0),
            map_new_id(m, map_kind_object));
    bvh_node inside = bvh_insert(
            &lvl1->spatial, make_bbox(2.0, 4.0, 6.0, 8.0),
            map_new_id(m, map_kind_wall));

    struct doc_shift_probe probe = {0};
    size_t removed_calls = 0;
    map_add_shift_hook(m, doc_shift_hook_cb, &probe);
    map_add_shift_hook(m, doc_shift_hook_noop, &removed_calls);
    map_del_shift_hook(m, doc_shift_hook_noop, &removed_calls);

    // Right/bottom-only resize does not shift BVH or fire shift hooks.
    expect(map_resize(m, 0, 0, 5, -4));
    expect_eq(m->grid.w, 25U);
    expect_eq(m->grid.h, 16U);
    expect_eq(probe.calls, 0UL);

    // Left/top expand + crop shifts every level's BVH and invokes hooks.
    expect(map_resize(m, 4, -2, -3, 6));
    expect_eq(m->grid.w, 26U);
    expect_eq(m->grid.h, 20U);
    expect_eq(probe.calls, 1UL);
    expect_eq(removed_calls, 0UL);
    expect(probe.last_map == m);
    expect_near(probe.last_dx, 4.0, 0.0);
    expect_near(probe.last_dy, -2.0, 0.0);

    struct bbox b0 = bvh_bbox(&lvl0->spatial, overhang);
    expect_near(b0.x0, -1.0, 0.0);
    expect_near(b0.y0, -5.0, 0.0);
    expect_near(b0.x1, 3.0, 0.0);
    expect_near(b0.y1, 0.0, 0.0);

    struct bbox b1 = bvh_bbox(&lvl1->spatial, inside);
    expect_near(b1.x0, 6.0, 0.0);
    expect_near(b1.y0, 2.0, 0.0);
    expect_near(b1.x1, 10.0, 0.0);
    expect_near(b1.y1, 6.0, 0.0);

    // Invalid resizes fail without shifting or firing hooks.
    expect(!map_resize(m, -26, 0, 0, 0));
    expect(!map_resize(m, 0, 0, (int32_t) map_grid_max_dim, 0));
    expect(!map_resize(m, INT32_MAX, 0, INT32_MAX, 0));
    expect_eq(m->grid.w, 26U);
    expect_eq(m->grid.h, 20U);
    expect_eq(probe.calls, 1UL);
    expect(map_validate(m));
}

static void doc_cleanup_hist(struct hist_tree **h)
{
    hist_free(*h);
}

static void t_doc_hist_resize(void)
{
    locus_cleanup(doc_cleanup_map) struct map *m = map_alloc((struct map_opts) {
        .name = str_lit("Vault"),
        .grid = map_grid_from_preset(map_preset_vtt_small),
    });
    require_not_null(m);

    locus_cleanup(doc_cleanup_hist) struct hist_tree *hist =
            hist_alloc((struct hist_opts) { .root_label = str_lit("Open") });
    require_not_null(hist);
    hist_mark_saved(hist);

    map_id lvl0_id = m->levels.v[0].id;
    map_id lvl1_id = map_add_level(m, str_lit("Upper"), 1);
    require(lvl1_id != map_id_nil);

    struct map_level *lvl0 = map_level(m, lvl0_id);
    struct map_level *lvl1 = map_level(m, lvl1_id);

    // Extreme sub-ULP coordinates: (1e-12 + 1000.0) - 1000.0 would lose all low
    // bits under naive inverse shift, so snapshot restore must be bit-exact.
    struct bbox orig0 = make_bbox(1e-12, -1e-12, 1.0 + 1e-12, 2.0 - 1e-12);
    struct bbox orig1 = make_bbox(3.25, 4.5, 7.75, 9.125);
    bvh_node n0 = bvh_insert(&lvl0->spatial, orig0, map_new_id(m, map_kind_object));
    bvh_node n1 = bvh_insert(&lvl1->spatial, orig1, map_new_id(m, map_kind_wall));

    struct doc_shift_probe probe = {0};
    map_add_shift_hook(m, doc_shift_hook_cb, &probe);

    // Invalid resize fails without mutating map or history.
    expect_eq(map_hist_resize(m, hist, -20, 0, 0, 0), hist_id_nil);
    expect_eq(hist_count(hist), 1UL);
    expect(!hist_is_dirty(hist));
    expect_eq(probe.calls, 0UL);

    // Right/bottom-only resize does not fire shift hooks on apply, undo, or redo.
    hist_id h_rb = map_hist_resize(m, hist, 0, 0, 4, -2);
    expect_ne(h_rb, hist_id_nil);
    expect_eq(m->grid.w, 24U);
    expect_eq(m->grid.h, 18U);
    expect_eq(probe.calls, 0UL);
    expect(hist_undo(hist, m));
    expect_eq(m->grid.w, 20U);
    expect_eq(m->grid.h, 20U);
    expect_eq(probe.calls, 0UL);
    expect(hist_redo(hist, m));
    expect_eq(m->grid.w, 24U);
    expect_eq(m->grid.h, 18U);
    expect_eq(probe.calls, 0UL);

    // 4-edge resize with large Left/Top shift.
    hist_id h_lt = map_hist_resize(m, hist, 1000, 500, 10, 20);
    expect_ne(h_lt, hist_id_nil);
    expect_eq(m->grid.w, 1034U);
    expect_eq(m->grid.h, 538U);
    expect_eq(probe.calls, 1UL);
    expect_near(probe.last_dx, 1000.0, 0.0);
    expect_near(probe.last_dy, 500.0, 0.0);

    // Undo restores grid dims, fires inverse shift hook, and restores bit-exact BVH boxes.
    expect(hist_undo(hist, m));
    expect_eq(m->grid.w, 24U);
    expect_eq(m->grid.h, 18U);
    expect_eq(probe.calls, 2UL);
    expect_near(probe.last_dx, -1000.0, 0.0);
    expect_near(probe.last_dy, -500.0, 0.0);

    struct bbox got0 = bvh_bbox(&lvl0->spatial, n0);
    struct bbox got1 = bvh_bbox(&lvl1->spatial, n1);
    expect_mem_eq(&got0, &orig0, sizeof(orig0));
    expect_mem_eq(&got1, &orig1, sizeof(orig1));
    expect(map_validate(m));

    // Redo reapplies resize & shift hook cleanly.
    expect(hist_redo(hist, m));
    expect_eq(m->grid.w, 1034U);
    expect_eq(m->grid.h, 538U);
    expect_eq(probe.calls, 3UL);
    expect_near(probe.last_dx, 1000.0, 0.0);
    expect_near(probe.last_dy, 500.0, 0.0);
    expect(map_validate(m));

    // Jump back to saved root clears dirty state and restores bit-exact coords.
    expect(hist_jump(hist, m, hist_root(hist)));
    expect(!hist_is_dirty(hist));
    expect_eq(m->grid.w, 20U);
    expect_eq(m->grid.h, 20U);
    got0 = bvh_bbox(&lvl0->spatial, n0);
    expect_mem_eq(&got0, &orig0, sizeof(orig0));
    expect(hist_validate(hist));
    expect(map_validate(m));

    // Resize revert cleanly skips deleted BVH nodes and deleted levels.
    expect_ne(map_hist_resize(m, hist, 5, 5, 0, 0), hist_id_nil);
    bvh_remove(&lvl0->spatial, n0);
    expect(map_del_level(m, lvl1_id));
    expect(hist_undo(hist, m));
    expect_eq(m->grid.w, 20U);
    expect_eq(m->grid.h, 20U);
    expect(map_validate(m));
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case doc_tests[] = {
    test_case(doc_types_and_ids),
    test_case(doc_default_layers_cfg),
    test_case(doc_levels_and_layers),
    test_case(doc_resize_and_shift_hooks),
    test_case(doc_hist_resize),
};
