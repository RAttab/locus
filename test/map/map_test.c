/* map_test.c
   Rémi Attab (remi.attab@gmail.com), 14 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

struct map_test_shift_probe
{
    size_t calls;
    double last_dx, last_dy;
    struct map *last_map;
};

static void map_test_shift_hook_cb(struct map *m, double dx, double dy, void *ctx)
{
    struct map_test_shift_probe *p = ctx;
    p->calls++;
    p->last_dx = dx;
    p->last_dy = dy;
    p->last_map = m;
}

static void map_test_shift_hook_noop(struct map *, double, double, void *ctx)
{
    size_t *n = ctx;
    (*n)++;
}

static void map_test_shift_hook_self_del(struct map *m, double, double, void *ctx)
{
    size_t *n = ctx;
    (*n)++;
    map_del_shift_hook(m, map_test_shift_hook_self_del, ctx);
}

static void map_test_cleanup_map(struct map **m)
{
    map_free(*m);
}

static struct map_layer_def map_test_make_layer_def(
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

static void map_test_check_default_stack(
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

static void t_map_types_and_ids(void)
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

static void t_map_default_layers_cfg(void)
{
    locus_cleanup(strbuf_free) struct strbuf home_cfg = {0};
    if (map_config_path(&home_cfg))
        expect(str_ends_with(strbuf_str(&home_cfg), str_lit("/.locus/locus.cfg")));

    locus_cleanup(map_layer_def_arr_free) map_layer_def_arr defs = {0};
    map_layer_cfg_default(&defs);
    map_test_check_default_stack(test_loc_here(), &defs);

    // Memory round-trip preserving +INFINITY as `inf`.
    locus_cleanup(strbuf_free) struct strbuf saved = {0};
    expect(map_layer_cfg_save_mem(&defs, &saved));
    expect(str_contains(strbuf_str(&saved), str_lit("(shadow-h inf)")));

    locus_cleanup(map_layer_def_arr_free) map_layer_def_arr loaded = {0};
    expect(map_layer_cfg_load_mem(&loaded, str_lit("<mem>"), strbuf_str(&saved)));
    map_test_check_default_stack(test_loc_here(), &loaded);

    // Missing (default-layers ...) returns true and populates built-in defaults.
    expect(map_layer_cfg_load_mem(&loaded, str_lit("<siblings>"),
            str_lit("(window (w 1280) (h 800))\n(keybindings (save \"Ctrl+S\"))\n")));
    map_test_check_default_stack(test_loc_here(), &loaded);

    // Empty source returns true with defaults.
    expect(map_layer_cfg_load_mem(&loaded, str_lit("<empty>"), str_nil()));
    map_test_check_default_stack(test_loc_here(), &loaded);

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
            map_test_check_default_stack(test_loc_here(), &loaded);
        }
    }

    // Invalid save_mem rejects duplicate slots and negative heights.
    locus_cleanup(map_layer_def_arr_free) map_layer_def_arr bad_defs = {0};
    expect(!map_layer_cfg_save_mem(&bad_defs, &saved));
    arr_push(&bad_defs, map_test_make_layer_def("A", 1.0, 2));
    arr_push(&bad_defs, map_test_make_layer_def("B", 1.0, 2));
    expect(!map_layer_cfg_save_mem(&bad_defs, &saved));
    bad_defs.v[1].slot = 3;
    bad_defs.v[1].shadow_h = -0.5;
    expect(!map_layer_cfg_save_mem(&bad_defs, &saved));
    bad_defs.v[1].shadow_h = -0.0;
    expect(!map_layer_cfg_save_mem(&bad_defs, &saved));

    // File splice preserves sibling (window ...) and (keybindings ...) forms.
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_map_cfg_XXXXXX");
    require(dir.ok);
    locus_cleanup(strbuf_free) struct strbuf cfg_path = {0};
    path_join(&cfg_path, make_str_cstr(dir.path), str_lit("locus.cfg"));

    // Missing file returns true with defaults.
    expect(map_layer_cfg_load(&loaded, strbuf_str(&cfg_path)));
    map_test_check_default_stack(test_loc_here(), &loaded);

    const char *seed =
            "; user config\n"
            "(window (w 1440) (h 900) (maximized true))\n"
            "(keybindings (file_save \"Ctrl+S\"))\n";
    test_write_file(test_loc_here(), strbuf_cstr(&cfg_path), seed, strlen(seed));
    require(!test_failed());

    locus_cleanup(map_layer_def_arr_free) map_layer_def_arr custom = {0};
    arr_push(&custom, map_test_make_layer_def("Floor", 0.0, 1));
    arr_push(&custom, map_test_make_layer_def("Walls", INFINITY, 7));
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

    // (shadow-h -0.0) normalizes to +0.0 on load.
    expect(map_layer_cfg_load_mem(&loaded, str_lit("<neg0>"),
            str_lit("(default-layers (layer (name \"NegZero\") (shadow-h -0.0)))")));
    expect_eq(loaded.len, 1UL);
    expect(loaded.v[0].shadow_h == 0.0 && !signbit(loaded.v[0].shadow_h));
}

static void t_map_defaults_cfg(void)
{
    struct map_defaults_cfg def = map_defaults_cfg_default();
    expect_eq(def.kind, map_grid_square);
    expect_eq(def.unit, map_unit_ft);
    expect_near(def.cell_scale, map_grid_default_cell_scale, 0.0);
    expect_near(def.cell_in, map_grid_default_cell_in, 0.0);
    expect_eq(def.ppi, map_grid_default_ppi);

    struct map_grid dg = map_grid_from_defaults(&def);
    expect(map_grid_valid(&dg));
    expect_eq(dg.kind, def.kind);
    expect_eq(dg.unit, def.unit);
    expect_near(dg.cell_scale, def.cell_scale, 0.0);
    expect_near(dg.cell_in, def.cell_in, 0.0);
    expect_eq(dg.ppi, def.ppi);

    // Memory round-trip with custom values.
    struct map_defaults_cfg custom = {
        .kind = map_grid_hex_pointy,
        .unit = map_unit_m,
        .cell_scale = 1.5,
        .cell_in = 0.5,
        .ppi = 140,
    };
    locus_cleanup(strbuf_free) struct strbuf saved = {0};
    expect(map_defaults_cfg_save_mem(&custom, &saved));

    struct map_defaults_cfg loaded = {0};
    expect(map_defaults_cfg_load_mem(&loaded, str_lit("<mem>"), strbuf_str(&saved)));
    expect_eq(loaded.kind, custom.kind);
    expect_eq(loaded.unit, custom.unit);
    expect_near(loaded.cell_scale, 1.5, 1e-9);
    expect_near(loaded.cell_in, 0.5, 1e-9);
    expect_eq(loaded.ppi, 140U);

    // Integer tokens and partial fields parse and fill remaining fields from defaults.
    expect(map_defaults_cfg_load_mem(&loaded, str_lit("<int>"),
            str_lit("(map-defaults (kind hex_flat) (unit km) (cell-scale 5) (cell-in 1) (ppi 70))")));
    expect_eq(loaded.kind, map_grid_hex_flat);
    expect_eq(loaded.unit, map_unit_km);
    expect_near(loaded.cell_scale, 5.0, 0.0);
    expect_near(loaded.cell_in, 1.0, 0.0);
    expect_eq(loaded.ppi, 70U);

    expect(map_defaults_cfg_load_mem(&loaded, str_lit("<partial>"),
            str_lit("(map-defaults (ppi 200) (unknown-key 123))")));
    expect_eq(loaded.kind, map_grid_square);
    expect_eq(loaded.unit, map_unit_ft);
    expect_near(loaded.cell_scale, 5.0, 0.0);
    expect_near(loaded.cell_in, 1.0, 0.0);
    expect_eq(loaded.ppi, 200U);

    // Missing form or empty source returns true with defaults.
    expect(map_defaults_cfg_load_mem(&loaded, str_lit("<empty>"), str_nil()));
    expect_eq(loaded.ppi, map_grid_default_ppi);
    expect(map_defaults_cfg_load_mem(&loaded, str_lit("<siblings>"),
            str_lit("(window (w 1280) (h 800))\n(default-layers (layer (name \"Floor\")))\n")));
    expect_eq(loaded.kind, map_grid_square);
    expect_eq(loaded.ppi, map_grid_default_ppi);

    // Malformed / out-of-range inputs fail cleanly and reset to defaults.
    static const char *const bad_cfgs[] = {
        "(map-defaults",
        "(map-defaults (kind iso))",
        "(map-defaults (unit cubits))",
        "(map-defaults (cell-scale 0))",
        "(map-defaults (cell-scale -2.5))",
        "(map-defaults (cell-in 0.0))",
        "(map-defaults (cell-in bogus))",
        "(map-defaults (ppi 15))",
        "(map-defaults (ppi 1201))",
    };
    for (size_t i = 0; i < array_len(bad_cfgs); ++i) {
        test_scope("bad_defaults=%zu", i) {
            test_stderr_clear();
            loaded = custom;
            expect(!map_defaults_cfg_load_mem(
                    &loaded, str_lit("<bad>"), make_str_cstr(bad_cfgs[i])));
            expect_eq(loaded.kind, map_grid_square);
            expect_eq(loaded.unit, map_unit_ft);
            expect_near(loaded.cell_scale, map_grid_default_cell_scale, 0.0);
            expect_near(loaded.cell_in, map_grid_default_cell_in, 0.0);
            expect_eq(loaded.ppi, map_grid_default_ppi);
        }
    }

    // save_mem rejects invalid fields.
    test_stderr_clear();
    struct map_defaults_cfg bad = custom;
    bad.kind = map_grid_kind_len;
    expect(!map_defaults_cfg_save_mem(&bad, &saved));
    bad = custom;
    bad.unit = map_unit_len;
    expect(!map_defaults_cfg_save_mem(&bad, &saved));
    bad = custom;
    bad.cell_scale = 0.0;
    expect(!map_defaults_cfg_save_mem(&bad, &saved));
    bad = custom;
    bad.cell_in = NAN;
    expect(!map_defaults_cfg_save_mem(&bad, &saved));
    bad = custom;
    bad.ppi = map_grid_min_ppi - 1;
    expect(!map_defaults_cfg_save_mem(&bad, &saved));
    bad.ppi = map_grid_max_ppi + 1;
    expect(!map_defaults_cfg_save_mem(&bad, &saved));

    // Disk splice preserves comments and sibling forms.
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_map_def_XXXXXX");
    require(dir.ok);
    locus_cleanup(strbuf_free) struct strbuf cfg_path = {0};
    path_join(&cfg_path, make_str_cstr(dir.path), str_lit("locus.cfg"));

    expect(map_defaults_cfg_load(&loaded, strbuf_str(&cfg_path)));
    expect_eq(loaded.ppi, map_grid_default_ppi);

    const char *seed =
            "; user map defaults\n"
            "(window (w 1280) (h 800))\n";
    test_write_file(test_loc_here(), strbuf_cstr(&cfg_path), seed, strlen(seed));
    require(!test_failed());

    expect(map_defaults_cfg_save(&custom, strbuf_str(&cfg_path)));

    locus_cleanup(strbuf_free) struct strbuf file_text = {0};
    expect(file_read_all(strbuf_str(&cfg_path), file_read_default_max, &file_text));
    expect(str_contains(strbuf_str(&file_text), str_lit("; user map defaults")));
    expect(str_contains(strbuf_str(&file_text), str_lit("(window (w 1280) (h 800))")));
    expect(str_contains(strbuf_str(&file_text), str_lit("(map-defaults")));

    expect(map_defaults_cfg_load(&loaded, strbuf_str(&cfg_path)));
    expect_eq(loaded.kind, custom.kind);
    expect_eq(loaded.unit, custom.unit);
    expect_near(loaded.cell_scale, 1.5, 1e-9);
    expect_near(loaded.cell_in, 0.5, 1e-9);
    expect_eq(loaded.ppi, 140U);

    // Negative disk paths: empty path "" and malformed disk file fail and reset to defaults.
    test_stderr_clear();
    loaded = custom;
    expect(!map_defaults_cfg_load(&loaded, str_lit("")));
    expect_eq(loaded.kind, map_grid_square);
    expect_eq(loaded.unit, map_unit_ft);
    expect_near(loaded.cell_scale, map_grid_default_cell_scale, 0.0);
    expect_near(loaded.cell_in, map_grid_default_cell_in, 0.0);
    expect_eq(loaded.ppi, map_grid_default_ppi);

    const char *bad_disk = "(map-defaults (ppi 9999))\n";
    test_write_file(test_loc_here(), strbuf_cstr(&cfg_path), bad_disk, strlen(bad_disk));
    require(!test_failed());
    loaded = custom;
    expect(!map_defaults_cfg_load(&loaded, strbuf_str(&cfg_path)));
    expect_eq(loaded.kind, map_grid_square);
    expect_eq(loaded.unit, map_unit_ft);
    expect_near(loaded.cell_scale, map_grid_default_cell_scale, 0.0);
    expect_near(loaded.cell_in, map_grid_default_cell_in, 0.0);
    expect_eq(loaded.ppi, map_grid_default_ppi);
}

static void t_map_restore_and_setters(void)
{
    locus_cleanup(map_test_cleanup_map) struct map *m =
            map_alloc((struct map_opts) { .name = str_lit("RestoreTest") });
    require_not_null(m);
    expect(map_validate(m));

    map_id base_lvl_id = m->levels.v[0].id;
    map_id upper_id = map_add_level(m, str_lit("Upper"), 1);
    require(expect_ne(upper_id, map_id_nil));

    // Level rename including self-alias and rejection of empty/missing.
    expect(map_level_set_name(m, upper_id, str_lit("Upper Hall")));
    expect_str_eq(strbuf_cstr(&map_level_c(m, upper_id)->name), "Upper Hall");
    struct map_level *upper_mut = map_level(m, upper_id);
    expect(map_level_set_name(m, upper_id, str_head(strbuf_str(&upper_mut->name), 5)));
    expect_str_eq(strbuf_cstr(&upper_mut->name), "Upper");
    expect(!map_level_set_name(m, upper_id, str_nil()));
    expect(!map_level_set_name(m, map_id_nil, str_lit("X")));
    expect(map_validate(m));

    // Layer visibility/lock/printable setters.
    map_id layer_id = upper_mut->layers.v[2].id;
    expect(map_layer_set_visible(m, layer_id, false));
    expect(!map_layer_c(m, layer_id, nullptr)->visible);
    expect(map_layer_set_locked(m, layer_id, true));
    expect(map_layer_c(m, layer_id, nullptr)->locked);
    expect(map_layer_set_printable(m, layer_id, false));
    expect(!map_layer_c(m, layer_id, nullptr)->printable);
    expect(!map_layer_set_visible(m, base_lvl_id, false));
    expect(!map_layer_set_locked(m, map_id_nil, true));
    expect(!map_layer_set_printable(m, map_id_nil, false));
    expect(map_validate(m));

    // Clone layer (verifying -0.0 normalization and deep-copied name), then delete and restore.
    struct map_layer saved_layer = map_layer_clone(map_layer_c(m, layer_id, nullptr));
    expect_str_eq(strbuf_cstr(&saved_layer.name), strbuf_cstr(&map_layer_c(m, layer_id, nullptr)->name));
    {
        struct map_layer src_neg0 = {
            .id = layer_id,
            .name = strbuf_from(str_lit("OrigName")),
            .shadow_h = -0.0,
            .slot = 4,
            .visible = false,
            .locked = true,
            .printable = false,
        };
        struct map_layer cloned = map_layer_clone(&src_neg0);
        strbuf_set_cstr(&src_neg0.name, "Mutated");
        expect_eq(cloned.id, layer_id);
        expect_str_eq(strbuf_cstr(&cloned.name), "OrigName");
        expect(cloned.shadow_h == 0.0 && !signbit(cloned.shadow_h));
        expect_eq(cloned.slot, 4);
        expect(!cloned.visible);
        expect(cloned.locked);
        expect(!cloned.printable);
        strbuf_free(&src_neg0.name);
        map_layer_free(&cloned);
    }
    uint8_t orig_slot = saved_layer.slot;
    expect(map_del_layer(m, layer_id));
    expect_null(map_layer(m, layer_id, nullptr));
    expect(map_validate(m));

    // Steal orig_slot on a sibling layer, then restore saved_layer -> clears sibling slot.
    map_id sibling_id = map_level(m, upper_id)->layers.v[0].id;
    expect(map_layer_set_slot(m, sibling_id, orig_slot));
    expect(map_restore_layer(m, upper_id, &saved_layer, 2));
    expect_eq(map_layer_c(m, sibling_id, nullptr)->slot, 0);
    const struct map_layer *restored_l = map_layer_c(m, layer_id, nullptr);
    require_not_null(restored_l);
    expect_eq(restored_l->id, layer_id);
    expect_eq(restored_l->slot, orig_slot);
    expect(!restored_l->visible);
    expect(restored_l->locked);
    expect(!restored_l->printable);
    expect_eq(map_layer_index(map_level_c(m, upper_id), layer_id), 2UL);
    expect(map_validate(m));

    // Duplicate restore / future seq / wrong kind rejected cleanly.
    expect(!map_restore_layer(m, upper_id, &saved_layer, 0));
    struct map_layer bad_layer = saved_layer;
    bad_layer.name = strbuf_from(str_lit("Bad"));
    bad_layer.id = make_map_id(map_kind_level, m->next_id_seq - 1);
    expect(!map_restore_layer(m, upper_id, &bad_layer, 0));
    bad_layer.id = make_map_id(map_kind_layer, m->next_id_seq);
    expect(!map_restore_layer(m, upper_id, &bad_layer, 0));
    strbuf_free(&bad_layer.name);
    map_layer_free(&saved_layer);
    expect(map_validate(m));

    // Detach and restore level preserving ID, child layer IDs, BVH, and index.
    map_id ent_id = map_new_id(m, map_kind_object);
    bvh_node bnode = bvh_insert(&map_level(m, upper_id)->spatial, make_bbox(1, 2, 5, 6), ent_id);
    expect_ne(bnode, bvh_nil);
    map_level_set_bg(map_level(m, upper_id), str_lit("dd:bg/floor.png"), 64, 64, 2.0, rgba_white(), true);
    expect(map_set_active_level(m, upper_id));

    locus_cleanup(map_level_free) struct map_level detached = {0};
    size_t det_ix = SIZE_MAX;
    expect(map_detach_level(m, upper_id, &detached, &det_ix));
    expect_eq(det_ix, 1UL);
    expect_eq(detached.id, upper_id);
    expect_null(map_level(m, upper_id));
    expect_null(map_layer(m, layer_id, nullptr));
    expect_eq(m->active_level, base_lvl_id);
    expect(map_validate(m));

    // Cannot detach last remaining level.
    struct map_level fail_det = {0};
    expect(!map_detach_level(m, base_lvl_id, &fail_det, nullptr));

    // Invalid restore attempts leave detached intact and map valid.
    map_id orig_det_id = detached.id;
    detached.id = make_map_id(map_kind_level, m->next_id_seq); // Future seq
    expect(!map_restore_level(m, &detached, det_ix));
    expect_gt(detached.layers.len, 0UL);
    detached.id = orig_det_id;

    // layers.len == 0 rejected.
    map_layer_arr orig_layers = detached.layers;
    detached.layers = (map_layer_arr) {0};
    expect(!map_restore_level(m, &detached, det_ix));
    detached.layers = orig_layers;

    // Duplicate internal layer IDs rejected.
    require(expect_ge(detached.layers.len, 2UL));
    map_id orig_l1_id = detached.layers.v[1].id;
    detached.layers.v[1].id = detached.layers.v[0].id;
    expect(!map_restore_level(m, &detached, det_ix));
    detached.layers.v[1].id = orig_l1_id;

    // Duplicate internal layer slots rejected.
    uint8_t orig_s0 = detached.layers.v[0].slot;
    uint8_t orig_s1 = detached.layers.v[1].slot;
    detached.layers.v[0].slot = 3;
    detached.layers.v[1].slot = 3;
    expect(!map_restore_level(m, &detached, det_ix));
    detached.layers.v[0].slot = orig_s0;
    detached.layers.v[1].slot = orig_s1;

    // Missing active_layer rejected.
    map_id orig_active = detached.active_layer;
    detached.active_layer = map_id_nil;
    expect(!map_restore_level(m, &detached, det_ix));
    detached.active_layer = make_map_id(map_kind_layer, m->next_id_seq - 1);
    expect(!map_restore_level(m, &detached, det_ix));
    detached.active_layer = orig_active;

    // Non-positive / non-finite bg.scale rejected.
    double orig_scale = detached.bg.scale;
    detached.bg.scale = 0.0;
    expect(!map_restore_level(m, &detached, det_ix));
    detached.bg.scale = -1.0;
    expect(!map_restore_level(m, &detached, det_ix));
    detached.bg.scale = NAN;
    expect(!map_restore_level(m, &detached, det_ix));
    detached.bg.scale = orig_scale;
    expect(map_validate(m));

    // Valid restore transfers ownership, zeroes `detached`, and passes map_validate().
    expect(map_restore_level(m, &detached, det_ix));
    expect_eq(detached.id, map_id_nil);
    expect_eq(detached.layers.len, 0UL);
    expect_eq(map_level_index(m, upper_id), det_ix);
    const struct map_level *restored_lvl = map_level_c(m, upper_id);
    require_not_null(restored_lvl);
    expect_eq(restored_lvl->spatial.len, 1U);
    expect(restored_lvl->bg.blur_below);
    expect_not_null(map_layer_c(m, layer_id, nullptr));
    expect(map_validate(m));
}

static void t_map_levels_and_layers(void)
{
    locus_cleanup(map_test_cleanup_map) struct map *m =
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
    expect_near(map_active_level_c(m)->bg.scale, 1.5, 0.0);
    map_level_set_bg(map_active_level(m),
            str_nil(), 0, 0, -2.0, rgba_white(), false);
    expect_eq(map_active_level_c(m)->bg.asset.asset_id, 0ULL);
    expect_eq(map_active_level_c(m)->bg.asset.uri.len, 0UL);
    expect_near(map_active_level_c(m)->bg.scale, 1.0, 0.0);
    map_level_set_bg(map_active_level(m),
            str_lit("res://bg/slate.png"), 512, 512, INFINITY, rgba_white(), false);
    expect_near(map_active_level_c(m)->bg.scale, 1.0, 0.0);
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

    struct map_layer_def custom_def = map_test_make_layer_def("Pillars", 2.0, 7);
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
    expect(map_layer_set_height(m, pillars_id, -0.0));
    expect(map_layer_c(m, pillars_id, nullptr)->shadow_h == 0.0 &&
           !signbit(map_layer_c(m, pillars_id, nullptr)->shadow_h));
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

    // -0.0 shadow_h normalizes on map_add_layer() and map_alloc(), and map_validate() rejects -0.0.
    struct map_layer_def neg0_def = map_test_make_layer_def("NegZeroAdd", -0.0, 0);
    map_id neg0_id = map_add_layer(m, lvl0_id, &neg0_def, 0);
    map_layer_def_free(&neg0_def);
    expect_ne(neg0_id, map_id_nil);
    const struct map_layer *neg0_layer = map_layer_c(m, neg0_id, nullptr);
    require_not_null(neg0_layer);
    expect(neg0_layer->shadow_h == 0.0 && !signbit(neg0_layer->shadow_h));
    expect(map_validate(m));

    struct map_layer *neg0_mut = map_layer(m, neg0_id, nullptr);
    neg0_mut->shadow_h = -0.0;
    expect(!map_validate(m));
    neg0_mut->shadow_h = 0.0;
    expect(map_validate(m));
    expect(map_del_layer(m, neg0_id));

    // map_max_layers and map_max_levels ceilings.
    while (lvl->layers.len < map_max_layers) {
        struct map_layer_def d = map_test_make_layer_def("Extra", 0.0, 0);
        expect_ne(map_add_layer(m, lvl0_id, &d, SIZE_MAX), map_id_nil);
        map_layer_def_free(&d);
    }
    {
        struct map_layer_def d = map_test_make_layer_def("Overflow", 0.0, 0);
        expect_eq(map_add_layer(m, lvl0_id, &d, 0), map_id_nil);
        map_layer_def_free(&d);
    }
    while (m->levels.len < map_max_levels)
        expect_ne(map_add_level(m, str_lit("Floor"), SIZE_MAX), map_id_nil);
    expect_eq(map_add_level(m, str_lit("TooMany"), 0), map_id_nil);
    expect(map_validate(m));

    // map_alloc with {0} grid falls back to default grid and deduplicates custom layer slots.
    struct map_layer_def custom_stack[2] = {
        map_test_make_layer_def("Base", -0.0, 3),
        map_test_make_layer_def("DupSlot", 1.0, 3),
    };
    locus_cleanup(map_test_cleanup_map) struct map *m_def = map_alloc((struct map_opts) {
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
    expect(m_def->default_layers.v[0].shadow_h == 0.0 &&
           !signbit(m_def->default_layers.v[0].shadow_h));
    expect(m_def->levels.v[0].layers.v[0].shadow_h == 0.0 &&
           !signbit(m_def->levels.v[0].layers.v[0].shadow_h));
    expect_eq(m_def->default_layers.v[0].slot, 3);
    expect_eq(m_def->default_layers.v[1].slot, 0);
    expect_eq(m_def->levels.v[0].layers.v[0].slot, 3);
    expect_eq(m_def->levels.v[0].layers.v[1].slot, 0);
    expect(map_validate(m_def));

    // map_validate accepts next_id_seq == map_id_seq_mask + 1 and rejects +2.
    uint64_t saved_seq = m_def->next_id_seq;
    m_def->next_id_seq = map_id_seq_mask + 1;
    expect(map_validate(m_def));
    m_def->next_id_seq = map_id_seq_mask + 2;
    expect(!map_validate(m_def));
    m_def->next_id_seq = saved_seq;
}

static void t_map_resize_and_shift_hooks(void)
{
    locus_cleanup(map_test_cleanup_map) struct map *m = map_alloc((struct map_opts) {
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

    struct map_test_shift_probe probe = {0};
    size_t removed_calls = 0;
    map_add_shift_hook(m, map_test_shift_hook_cb, &probe);
    map_add_shift_hook(m, map_test_shift_hook_noop, &removed_calls);
    map_del_shift_hook(m, map_test_shift_hook_noop, &removed_calls);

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

    // Re-entrant map_del_shift_hook inside callback never skips subsequent hooks.
    size_t self_calls = 0, after_calls = 0;
    map_add_shift_hook(m, map_test_shift_hook_self_del, &self_calls);
    map_add_shift_hook(m, map_test_shift_hook_noop, &after_calls);
    expect(map_resize(m, 1, 0, 0, 0));
    expect_eq(self_calls, 1UL);
    expect_eq(after_calls, 1UL);
    expect(map_resize(m, -1, 0, 0, 0));
    expect_eq(self_calls, 1UL);
    expect_eq(after_calls, 2UL);
    expect(map_validate(m));
}

static void map_test_cleanup_hist(struct hist_tree **h)
{
    hist_free(*h);
}

static void t_map_hist_resize_undo(void)
{
    locus_cleanup(map_test_cleanup_map) struct map *m = map_alloc((struct map_opts) {
        .name = str_lit("Vault"),
        .grid = map_grid_from_preset(map_preset_vtt_small),
    });
    require_not_null(m);

    locus_cleanup(map_test_cleanup_hist) struct hist_tree *hist =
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

    struct map_test_shift_probe probe = {0};
    map_add_shift_hook(m, map_test_shift_hook_cb, &probe);

    // Invalid or all-zero resize fails/returns nil without mutating map or history.
    expect_eq(map_hist_resize(m, hist, 0, 0, 0, 0), hist_id_nil);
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

    // BVH slot-reuse ABA regression & post-resize added level revert.
    struct bbox aba_orig = make_bbox(1.0, 1.0, 2.0, 2.0);
    map_id aba_id1 = map_new_id(m, map_kind_object);
    bvh_node aba_n = bvh_insert(&lvl0->spatial, aba_orig, aba_id1);
    expect_ne(map_hist_resize(m, hist, 5, 5, 0, 0), hist_id_nil);

    bvh_remove(&lvl0->spatial, aba_n);
    struct bbox aba_new = make_bbox(20.0, 20.0, 22.0, 22.0);
    map_id aba_id2 = map_new_id(m, map_kind_wall);
    bvh_node reused_n = bvh_insert(&lvl0->spatial, aba_new, aba_id2);
    expect_eq(reused_n, aba_n);

    map_id post_lvl_id = map_add_level(m, str_lit("PostResize"), SIZE_MAX);
    require(post_lvl_id != map_id_nil);
    struct map_level *post_lvl = map_level(m, post_lvl_id);
    bvh_node post_n = bvh_insert(
            &post_lvl->spatial, make_bbox(10.0, 10.0, 12.0, 12.0),
            map_new_id(m, map_kind_object));

    expect(hist_undo(hist, m));
    expect_eq(bvh_val(&lvl0->spatial, reused_n), aba_id2);
    struct bbox got_aba = bvh_bbox(&lvl0->spatial, reused_n);
    expect_near(got_aba.x0, 15.0, 0.0);
    expect_near(got_aba.y0, 15.0, 0.0);
    struct bbox got_post = bvh_bbox(&post_lvl->spatial, post_n);
    expect_near(got_post.x0, 5.0, 0.0);
    expect_near(got_post.y0, 5.0, 0.0);
    expect(map_validate(m));
}


// -----------------------------------------------------------------------------
// map_cfg_fuzz
// -----------------------------------------------------------------------------

static void map_cfg_fuzz_check(struct str name, struct str src)
{
    locus_cleanup(map_layer_def_arr_free) map_layer_def_arr defs = {0};
    bool ok = map_layer_cfg_load_mem(&defs, name, src);

    expect_ge(defs.len, 1UL);
    expect_le(defs.len, map_max_layers);
    uint32_t seen_slots = 0;
    for (size_t i = 0; i < defs.len; ++i) {
        const struct map_layer_def *d = &defs.v[i];
        expect_gt(d->name.len, 0UL);
        expect_le(d->name.len, map_name_max);
        expect(!str_has_char(strbuf_str(&d->name), '\0'));
        expect(!isnan(d->shadow_h) && d->shadow_h >= 0.0);
        if (d->shadow_h == 0.0) expect(!signbit(d->shadow_h));
        expect_le(d->slot, map_layer_slots);
        if (d->slot > 0) {
            uint32_t bit = 1U << d->slot;
            expect_eq(seen_slots & bit, 0U);
            seen_slots |= bit;
        }
    }

    if (!ok) return;

    locus_cleanup(strbuf_free) struct strbuf saved1 = {0};
    locus_cleanup(strbuf_free) struct strbuf saved2 = {0};
    locus_cleanup(strbuf_free) struct strbuf spliced = {0};
    locus_cleanup(strbuf_free) struct strbuf saved3 = {0};
    locus_cleanup(map_layer_def_arr_free) map_layer_def_arr defs2 = {0};
    locus_cleanup(map_layer_def_arr_free) map_layer_def_arr defs3 = {0};

    expect(map_layer_cfg_save_mem(&defs, &saved1));
    expect(map_layer_cfg_load_mem(&defs2, str_lit("<rt>"), strbuf_str(&saved1)));
    expect(map_layer_cfg_save_mem(&defs2, &saved2));
    expect(str_eq(strbuf_str(&saved1), strbuf_str(&saved2)));

    static const struct str base_cfg = str_lit("; hdr\n(window (w 800))\n");
    expect(config_splice_form_mem(
            str_lit("<sp>"), base_cfg, str_lit("default-layers"),
            strbuf_str(&saved1), &spliced));
    expect(str_contains(strbuf_str(&spliced), str_lit("(window (w 800))")));
    expect(map_layer_cfg_load_mem(&defs3, str_lit("<sp_rt>"), strbuf_str(&spliced)));
    expect(map_layer_cfg_save_mem(&defs3, &saved3));
    expect(str_eq(strbuf_str(&saved1), strbuf_str(&saved3)));
}

static void map_cfg_fuzz_gen(struct test_fuzz *fz, struct strbuf *out)
{
    strbuf_clear(out);
    if (test_fuzz_chance(fz, 1, 8))
        strbuf_append(out, str_lit("(window (w 1280))\n"));

    strbuf_append(out, str_lit("(default-layers\n"));
    size_t n = (size_t) test_fuzz_range(fz, 0, 8);
    for (size_t i = 0; i < n; ++i) {
        char name_buf[160] = {0};
        size_t nlen = test_fuzz_utf8(fz, name_buf, sizeof(name_buf) - 1, false);
        for (size_t k = 0; k < nlen; ++k) {
            if (name_buf[k] == '"' || name_buf[k] == '\\' || name_buf[k] == '\0')
                name_buf[k] = 'x';
        }
        if (!nlen) { name_buf[0] = 'L'; nlen = 1; }

        strbuf_fmt(out, "  (layer (name \"%.*s\")", (int) nlen, name_buf);
        if (test_fuzz_chance(fz, 1, 4)) strbuf_append(out, str_lit(" (shadow-h inf)"));
        else if (test_fuzz_chance(fz, 1, 5)) strbuf_append(out, str_lit(" (shadow-h -0.0)"));
        else strbuf_fmt(out, " (shadow-h %.3f)", test_fuzz_f64(fz, 0.0, 8.0));

        uint64_t slot = test_fuzz_range(fz, 0, map_layer_slots);
        strbuf_fmt(out, " (slot %lu) (visible %s) (locked %s) (printable %s))\n",
                slot,
                test_fuzz_bool(fz) ? "true" : "false",
                test_fuzz_bool(fz) ? "true" : "false",
                test_fuzz_bool(fz) ? "true" : "false");
    }
    strbuf_append(out, str_lit(")\n"));

    if (test_fuzz_chance(fz, 1, 4) && out->len > 0) {
        uint8_t mut[2048] = {0};
        size_t copy = locus_min(out->len, sizeof(mut));
        memcpy(mut, out->str, copy);
        size_t mlen = test_fuzz_mutate(fz, mut, copy, sizeof(mut));
        strbuf_set(out, make_str((const char *) mut, mlen));
    }
}

static void t_map_cfg_fuzz(void)
{
    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(256);
    locus_cleanup(strbuf_free) struct strbuf gen = {0};
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        const uint8_t *in = nullptr;
        size_t len = 0;
        if (test_fuzz_input(&fz, &in, &len)) {
            map_cfg_fuzz_check(str_lit("<afl>"), make_str((const char *) in, len));
            continue;
        }
        map_cfg_fuzz_gen(&fz, &gen);
        map_cfg_fuzz_check(str_lit("<fuzz>"), strbuf_str(&gen));
    }
}


// -----------------------------------------------------------------------------
// map_fuzz (stateful document + BVH + resize + history)
// -----------------------------------------------------------------------------

struct map_fuzz_state
{
    struct map *m;
    struct hist_tree *hist;
    arr(hist_id) hist_ids;
    size_t hook_calls;
};

static void map_fuzz_check_invariants(
        struct test_loc loc, struct map_fuzz_state *s)
{
    test_scope_push(loc, "levels=%zu hist=%zu", s->m->levels.len, hist_count(s->hist));
    expect(map_validate(s->m));
    expect(hist_validate(s->hist));
    test_scope_pop();
}

static map_id map_fuzz_rand_level(struct test_fuzz *fz, const struct map *m)
{
    return m->levels.v[test_fuzz_index(fz, m->levels.len)].id;
}

static map_id map_fuzz_rand_layer(
        struct test_fuzz *fz, const struct map *m, struct map_level **out_lvl)
{
    size_t lix = test_fuzz_index(fz, m->levels.len);
    struct map_level *lvl = (struct map_level *) &m->levels.v[lix];
    if (out_lvl) *out_lvl = lvl;
    return lvl->layers.v[test_fuzz_index(fz, lvl->layers.len)].id;
}

static bvh_node map_fuzz_rand_bvh_node(struct test_fuzz *fz, const struct bvh *b)
{
    if (!b->len || b->pool.len <= 1) return bvh_nil;
    size_t start = 1 + test_fuzz_index(fz, b->pool.len - 1);
    for (size_t off = 0; off < b->pool.len - 1; ++off) {
        size_t ix = 1 + ((start - 1 + off) % (b->pool.len - 1));
        if (b->pool.v[ix].height == 0) return (bvh_node) ix;
    }
    return bvh_nil;
}

static void map_fuzz_op_level_crud(struct test_fuzz *fz, struct map_fuzz_state *s)
{
    switch (test_fuzz_range(fz, 0, 4))
    {
    case 0: {
        size_t ix = test_fuzz_range(fz, 0, s->m->levels.len);
        (void) map_add_level(s->m, str_lit("Lvl"), ix);
        break;
    }
    case 1: {
        (void) map_del_level(s->m, map_fuzz_rand_level(fz, s->m));
        break;
    }
    case 2: {
        size_t to = test_fuzz_range(fz, 0, s->m->levels.len);
        (void) map_move_level(s->m, map_fuzz_rand_level(fz, s->m), to);
        break;
    }
    case 3: {
        (void) map_set_active_level(s->m, map_fuzz_rand_level(fz, s->m));
        break;
    }
    default: {
        struct map_level *lvl = map_level(s->m, map_fuzz_rand_level(fz, s->m));
        struct str uri = test_fuzz_bool(fz) ? str_lit("res://bg.png") : str_nil();
        map_level_set_bg(lvl, uri, 256, 256,
                test_fuzz_f64(fz, -1.0, 4.0), rgba_white(), test_fuzz_bool(fz));
        break;
    }
    }
}

static void map_fuzz_op_layer_crud(struct test_fuzz *fz, struct map_fuzz_state *s)
{
    map_id lid = map_fuzz_rand_layer(fz, s->m, nullptr);
    switch (test_fuzz_range(fz, 0, 6))
    {
    case 0: {
        map_id lvl_id = map_fuzz_rand_level(fz, s->m);
        struct map_layer_def def = map_test_make_layer_def(
                "Lay", test_fuzz_chance(fz, 1, 4) ? INFINITY : test_fuzz_f64(fz, 0.0, 5.0),
                (uint8_t) test_fuzz_range(fz, 0, map_layer_slots));
        (void) map_add_layer(s->m, lvl_id, &def, test_fuzz_range(fz, 0, 12));
        map_layer_def_free(&def);
        break;
    }
    case 1: { (void) map_del_layer(s->m, lid); break; }
    case 2: { (void) map_move_layer(s->m, lid, test_fuzz_range(fz, 0, 12)); break; }
    case 3: { (void) map_set_active_layer(s->m, lid); break; }
    case 4: { (void) map_layer_set_slot(s->m, lid, (uint8_t) test_fuzz_range(fz, 0, map_layer_slots)); break; }
    case 5: { (void) map_layer_set_height(s->m, lid, test_fuzz_f64(fz, -0.5, 5.0)); break; }
    default: { (void) map_layer_set_name(s->m, lid, str_lit("Renamed")); break; }
    }
}

static void map_fuzz_op_bvh(struct test_fuzz *fz, struct map_fuzz_state *s)
{
    struct map_level *lvl = map_level(s->m, map_fuzz_rand_level(fz, s->m));
    double x = test_fuzz_f64(fz, -100.0, 100.0);
    double y = test_fuzz_f64(fz, -100.0, 100.0);
    struct bbox box = make_bbox(x, y, x + test_fuzz_f64(fz, 0.0, 10.0), y + test_fuzz_f64(fz, 0.0, 10.0));

    uint64_t op = test_fuzz_range(fz, 0, 2);
    if (op == 0 || !lvl->spatial.len) {
        if (lvl->spatial.len < 64 && s->m->next_id_seq <= map_id_seq_mask)
            (void) bvh_insert(&lvl->spatial, box, map_new_id(s->m, map_kind_object));
        return;
    }

    bvh_node n = map_fuzz_rand_bvh_node(fz, &lvl->spatial);
    if (n == bvh_nil) return;
    if (op == 1) (void) bvh_update(&lvl->spatial, n, box);
    else bvh_remove(&lvl->spatial, n);
}

static void map_fuzz_op_resize(struct test_fuzz *fz, struct map_fuzz_state *s)
{
    int32_t dl = (int32_t) test_fuzz_irange(fz, -16, 16);
    int32_t dt = (int32_t) test_fuzz_irange(fz, -16, 16);
    int32_t dr = (int32_t) test_fuzz_irange(fz, -16, 16);
    int32_t db = (int32_t) test_fuzz_irange(fz, -16, 16);

    if (test_fuzz_bool(fz)) {
        (void) map_resize(s->m, dl, dt, dr, db);
        return;
    }

    hist_id hid = map_hist_resize(s->m, s->hist, dl, dt, dr, db);
    if (hid != hist_id_nil) arr_push(&s->hist_ids, hid);
}

static void map_fuzz_op_hooks(struct test_fuzz *fz, struct map_fuzz_state *s)
{
    if (test_fuzz_bool(fz)) {
        map_add_shift_hook(s->m, map_test_shift_hook_self_del, &s->hook_calls);
        map_add_shift_hook(s->m, map_test_shift_hook_noop, &s->hook_calls);
    }
    else {
        map_del_shift_hook(s->m, map_test_shift_hook_noop, &s->hook_calls);
    }
}

static void map_fuzz_op_hist(struct test_fuzz *fz, struct map_fuzz_state *s)
{
    switch (test_fuzz_range(fz, 0, 2))
    {
    case 0: { (void) hist_undo(s->hist, s->m); break; }
    case 1: { (void) hist_redo(s->hist, s->m); break; }
    default: {
        if (s->hist_ids.len) {
            hist_id target = s->hist_ids.v[test_fuzz_index(fz, s->hist_ids.len)];
            (void) hist_jump(s->hist, s->m, target);
        }
        break;
    }
    }
}

static void t_map_fuzz(void)
{
    static const test_fuzz_op_t(struct map_fuzz_state) ops[] = {
        { 3, "level_crud", map_fuzz_op_level_crud },
        { 4, "layer_crud", map_fuzz_op_layer_crud },
        { 4, "bvh",        map_fuzz_op_bvh },
        { 3, "resize",     map_fuzz_op_resize },
        { 1, "hooks",      map_fuzz_op_hooks },
        { 3, "hist",       map_fuzz_op_hist },
    };

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(64);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        struct map_fuzz_state s = {
            .m = map_alloc((struct map_opts) {0}),
            .hist = hist_alloc((struct hist_opts) {0}),
        };
        require_not_null(s.m);
        require_not_null(s.hist);
        arr_push(&s.hist_ids, hist_root(s.hist));

        test_fuzz_steps(&fz, &s, ops, 24, 96, map_fuzz_check_invariants);

        arr_free(&s.hist_ids);
        hist_free(s.hist);
        map_free(s.m);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case map_tests[] = {
    test_case(map_types_and_ids),
    test_case(map_default_layers_cfg),
    test_case(map_defaults_cfg),
    test_case(map_restore_and_setters),
    test_case(map_levels_and_layers),
    test_case(map_resize_and_shift_hooks),
    test_case(map_hist_resize_undo),
    test_fuzz_case(map_cfg_fuzz),
    test_fuzz_case(map_fuzz),
};
