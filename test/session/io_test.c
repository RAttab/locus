/* io_test.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void session_io_make_db(
        const struct test_tmp_dir *tmp, const char *sub, bool with_assets,
        struct assets_db **out)
{
    *out = nullptr;
    locus_cleanup(strbuf_free) struct strbuf base = {0};
    locus_cleanup(strbuf_free) struct strbuf cfg = {0};
    locus_cleanup(strbuf_free) struct strbuf cache = {0};
    locus_cleanup(strbuf_free) struct strbuf root = {0};
    path_join(&base, make_str_cstr(tmp->path), make_str_cstr(sub));
    path_join(&cfg, strbuf_str(&base), str_lit("assets.cfg"));
    path_join(&cache, strbuf_str(&base), str_lit("cache"));
    path_join(&root, strbuf_str(&base), str_lit("assets"));
    require(dir_create_all(strbuf_str(&cache)));
    require(dir_create_all(strbuf_str(&root)));

    if (with_assets) {
        session_test_write_png(test_loc_here(), strbuf_str(&root),
                "textures/terrain/stone_floor.png", make_rgba(120, 120, 130, 255));
        session_test_write_png(test_loc_here(), strbuf_str(&root),
                "objects/crate.png", make_rgba(160, 110, 70, 255));
    }

    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = strbuf_str(&cfg),
        .cache_dir = strbuf_str(&cache),
        .default_root = strbuf_str(&root),
        .no_default_root = !with_assets,
    });
    require_not_null(db);
    if (with_assets) require(assets_db_scan_sync(db));
    *out = db;
}


// -----------------------------------------------------------------------------
// document load/save, sticky portable embeds, & missing asset collection
// -----------------------------------------------------------------------------

static void t_session_load_save_and_sticky_portable(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
            test_tmp_dir_open("/tmp/locus_session_io_XXXXXX");
    require(tmp.ok);

    struct session_test_log log = {0};
    session_test_begin(&log, str_nil());
    struct assets_db *db_full = nullptr;
    session_io_make_db(&tmp, "full", true, &db_full);
    session_set_assets_db(db_full);

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);
    expect(session_set_map_name(str_lit("Keep")));
    expect(!session_set_level_bg(
            lvl->id, str_lit("fs:default/textures/bad\nfloor.png"),
            32, 32, 1.0, rgba_white(), false, 0));
    expect(!session_set_level_bg(
            lvl->id, str_lit("fs:default/textures/bad\tfloor.png"),
            32, 32, 1.0, rgba_white(), false, 0));
    expect(session_set_level_bg(
            lvl->id, str_lit("fs:default/textures/terrain/stone_floor.png"),
            32, 32, 1.0, rgba_white(), false, 0));

    struct map_object obj = map_object_default();
    obj.pos = make_pt(4.0, 4.0);
    map_asset_ref_set(&obj.asset, str_lit("fs:default/objects/crate.png"), 32, 32);
    map_id obj_id = session_add_object(lvl->active_layer, &obj);
    map_object_free(&obj);
    require(expect_ne(obj_id, map_id_nil));

    struct map_wall wall = map_wall_default();
    arr_push(&wall.curve.pts, ((struct map_curve_pt) { .pos = make_pt(1.0, 1.0) }));
    arr_push(&wall.curve.pts, ((struct map_curve_pt) { .pos = make_pt(5.0, 1.0) }));
    arr_resize(&wall.curve.segs, 2);
    map_asset_ref_set(&wall.style.asset, str_lit("fs:missing/lost_wall.png"), 64, 32);
    map_id wall_id = session_add_wall(lvl->active_layer, &wall);
    map_wall_free(&wall);
    require(expect_ne(wall_id, map_id_nil));

    locus_cleanup(strbuf_free) struct strbuf path_a = {0};
    locus_cleanup(strbuf_free) struct strbuf path_b = {0};
    locus_cleanup(strbuf_free) struct strbuf path_c = {0};
    path_join(&path_a, make_str_cstr(tmp.path), str_lit("map_a.locus"));
    path_join(&path_b, make_str_cstr(tmp.path), str_lit("map_b.locus"));
    path_join(&path_c, make_str_cstr(tmp.path), str_lit("map_c.locus"));

    // Save portable: captures local stone_floor + crate into session_embeds() and warns on lost_wall.
    locus_cleanup(io_report_free) struct io_report rep = {0};
    session_test_log_reset(&log);
    expect(session_save_locus(strbuf_str(&path_a), true, nullptr, 0, &rep));
    expect_str_eq(strbuf_cstr(&path_a), session_file_path().str);
    expect(session_is_portable());
    expect(!session_dirty());
    expect_eq(session_embeds()->len, 2U);
    expect_eq(rep.missing_assets, 1U);
    expect_eq(log.topics, session_topic_map_meta | session_topic_history);

    // Swapping to an empty local DB (pack disappears while map stays open) still retains embeds on re-save.
    struct assets_db *db_swap = nullptr;
    session_io_make_db(&tmp, "swap_empty", false, &db_swap);
    session_set_assets_db(db_swap);
    expect(session_save_locus(strbuf_str(&path_c), true, nullptr, 0, &rep));
    expect_eq(session_embeds()->len, 2U);
    expect(session_load_locus(strbuf_str(&path_c), &rep));
    expect(session_is_portable());
    expect_eq(session_embeds()->len, 2U);

    // Invalid memory load leaves active map untouched.
    expect(!session_load_locus_mem(str_lit("bad"), str_lit("(not-locus)"), &rep));
    expect_str_eq(strbuf_cstr(&session_map()->name), "Keep");

    // Fresh session with empty local assets_db loads path_a and mounts embeds.
    session_test_end(&log);
    session_test_begin(&log, str_nil());
    struct assets_db *db_empty = nullptr;
    session_io_make_db(&tmp, "empty", false, &db_empty);
    session_set_assets_db(db_empty);

    session_test_log_reset(&log);
    expect(session_load_locus(strbuf_str(&path_a), &rep));
    expect_str_eq(strbuf_cstr(&path_a), session_file_path().str);
    expect(session_is_portable());
    expect(!session_dirty());
    expect_eq(session_embeds()->len, 2U);
    expect_eq(log.topics, session_topic_all);
    expect_str_eq(strbuf_cstr(&session_map()->name), "Keep");

    struct assets_info info = {0};
    expect(assets_db_info(
            session_assets_db(),
            assets_uri_id(str_lit("fs:default/textures/terrain/stone_floor.png")), &info));
    expect(assets_db_info(
            session_assets_db(),
            assets_uri_id(str_lit("fs:default/objects/crate.png")), &info));

    // Only lost_wall.png is missing because stone_floor & crate are mounted via embeds.
    locus_cleanup(session_missing_asset_arr_free) session_missing_asset_arr missing = {0};
    session_collect_missing_assets(&missing);
    require(expect_eq(missing.len, 1U));
    expect_str_eq(strbuf_cstr(&missing.v[0].uri), "fs:missing/lost_wall.png");
    expect_eq(missing.v[0].count, 1U);
    require(expect_eq(missing.v[0].entities.len, 1U));
    expect_eq(map_id_kind(missing.v[0].entities.v[0]), map_kind_wall);

    // Sticky portable: re-saving to path_b retains embeds via sess.file.embeds fallback
    // even if the active DB no longer holds those embeds.
    assets_db_clear_embeds(session_assets_db());
    expect(session_save_locus(strbuf_str(&path_b), true, nullptr, 0, &rep));
    locus_cleanup(strbuf_free) struct strbuf mem_out = {0};
    expect(session_save_locus_mem(false, nullptr, 0, &mem_out, &rep));

    session_test_end(&log);
    session_test_begin(&log, str_nil());
    struct assets_db *db_empty2 = nullptr;
    session_io_make_db(&tmp, "empty2", false, &db_empty2);
    session_set_assets_db(db_empty2);
    expect(session_load_locus(strbuf_str(&path_b), &rep));
    expect(session_is_portable());
    expect_eq(session_embeds()->len, 2U);

    // session_load_locus_mem clears file path & map export preset; session_reset_map clears embeds & portable.
    session_set_map_export_preset(str_lit("letter-tiled"));
    expect_str_eq(session_map_export_preset().str, "letter-tiled");
    expect(session_load_locus_mem(str_lit("<mem>"), strbuf_str(&mem_out), &rep));
    expect_eq(session_file_path().len, 0U);
    expect_eq(session_map_export_preset().len, 0U);
    expect(!session_is_portable());
    expect_eq(session_embeds()->len, 0U);

    // Toggling portable marks document dirty until saved or toggled back;
    // saving a 0-asset portable map preserves portable=true on reload.
    expect(!session_dirty());
    session_set_portable(true);
    expect(session_is_portable());
    expect(session_dirty());
    session_set_portable(false);
    expect(!session_dirty());

    locus_cleanup(strbuf_free) struct strbuf empty_port = {0};
    expect(session_save_locus_mem(true, nullptr, 0, &empty_port, &rep));
    expect(session_load_locus_mem(str_lit("<empty-port>"), strbuf_str(&empty_port), &rep));
    expect(session_is_portable());
    expect(!session_dirty());

    session_set_file_path(str_lit("/tmp/test_only.locus"));
    session_set_portable(true);
    session_reset_map(nullptr);
    expect_eq(session_file_path().len, 0U);
    expect(!session_is_portable());
    expect_eq(session_embeds()->len, 0U);

    session_test_end(&log);
}

static void t_session_resolver_and_collect_missing(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
            test_tmp_dir_open("/tmp/locus_session_miss_XXXXXX");
    require(tmp.ok);

    struct session_test_log log = {0};
    session_test_begin(&log, str_nil());
    struct assets_db *db = nullptr;
    session_io_make_db(&tmp, "db", true, &db);
    session_set_assets_db(db);

    // Resolver read_asset + resolve_dd against local catalog.
    struct io_asset_resolver res = session_asset_resolver();
    require_not_null(res.read_asset);
    require_not_null(res.resolve_dd);
    require_not_null(res.pack_meta);

    locus_cleanup(io_embed_asset_free) struct io_embed_asset ea = {0};
    expect(res.read_asset(res.ctx, str_lit("fs:default/objects/crate.png"), &ea));
    expect_gt(ea.bytes.len, 0U);
    expect_eq(ea.w, 32U);

    locus_cleanup(strbuf_free) struct strbuf r_uri = {0};
    struct io_dd_asset_match match = { .uri = &r_uri };
    expect(res.resolve_dd(res.ctx, str_lit("default"), str_lit("OBJECTS/CRATE.PNG"), &match));
    expect_str_eq(strbuf_cstr(&r_uri), "fs:default/objects/crate.png");
    expect_eq(match.w, 32U);
    expect_eq(match.h, 32U);

    struct io_asset_pack_meta pmeta = {0};
    expect(res.pack_meta(res.ctx, str_lit("default"), &pmeta));
    expect(str_eq(pmeta.id, str_lit("default")));

    // Collect missing assets across bg, path, wall+cap, portal, object, light cookie, area ops.
    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    expect(session_set_level_bg(
            lvl->id, str_lit("fs:miss/bg.png"), 64, 64, 1.0, rgba_white(), false, 0));

    struct map_wall wall = map_wall_default();
    arr_push(&wall.curve.pts, ((struct map_curve_pt) { .pos = make_pt(1.0, 1.0) }));
    arr_push(&wall.curve.pts, ((struct map_curve_pt) { .pos = make_pt(4.0, 1.0) }));
    arr_resize(&wall.curve.segs, 2);
    map_asset_ref_set(&wall.style.asset, str_lit("fs:miss/wall_dup.png"), 64, 32);
    map_asset_ref_set(&wall.style.end_cap.asset, str_lit("fs:miss/wall_dup.png"), 32, 32);
    map_id wall_id = session_add_wall(lvl->active_layer, &wall);
    map_wall_free(&wall);
    require(expect_ne(wall_id, map_id_nil));

    struct map_light light = map_light_default(map_light_point);
    light.pos = make_pt(3.0, 3.0);
    map_asset_ref_set(&light.cookie, str_lit("fs:miss/cookie.png"), 64, 64);
    map_id light_id = session_add_light(lvl->id, &light);
    map_light_free(&light);
    require(expect_ne(light_id, map_id_nil));

    struct map_area area = map_area_default();
    struct map_curve ring = {0};
    require(map_area_shape_rect(make_pt(2.0, 2.0), make_pt(6.0, 6.0), &ring));
    expect_ne(map_area_add_ring(&area, &ring), map_area_ring_nil);
    map_curve_free(&ring);
    map_id area_id = session_add_area(lvl->id, &area);
    map_area_free(&area);
    require(expect_ne(area_id, map_id_nil));

    struct map_area_op op = map_area_op_default(map_area_op_floor);
    map_asset_ref_set(&op.floor.asset, str_lit("fs:miss/area_floor.png"), 128, 128);
    map_asset_ref_set(&op.floor.border.asset, str_lit("fs:miss/area_floor.png"), 128, 32);
    map_id op_id = session_add_area_op(area_id, lvl->active_layer, &op);
    map_area_op_free(&op);
    require(expect_ne(op_id, map_id_nil));

    locus_cleanup(session_missing_asset_arr_free) session_missing_asset_arr missing = {0};
    session_collect_missing_assets(&missing);
    require(expect_eq(missing.len, 4U));

    // Sorted lexicographically by URI.
    expect_str_eq(strbuf_cstr(&missing.v[0].uri), "fs:miss/area_floor.png");
    expect_eq(missing.v[0].count, 2U);
    require(expect_eq(missing.v[0].entities.len, 1U));
    expect_eq(missing.v[0].entities.v[0], area_id);

    expect_str_eq(strbuf_cstr(&missing.v[1].uri), "fs:miss/bg.png");
    expect_eq(missing.v[1].count, 1U);
    expect_eq(missing.v[1].entities.len, 0U);

    expect_str_eq(strbuf_cstr(&missing.v[2].uri), "fs:miss/cookie.png");
    expect_eq(missing.v[2].count, 1U);
    require(expect_eq(missing.v[2].entities.len, 1U));
    expect_eq(missing.v[2].entities.v[0], light_id);

    expect_str_eq(strbuf_cstr(&missing.v[3].uri), "fs:miss/wall_dup.png");
    expect_eq(missing.v[3].count, 2U);
    require(expect_eq(missing.v[3].entities.len, 1U));
    expect_eq(missing.v[3].entities.v[0], wall_id);

    // Selecting missing area ID via session_select_set works cleanly.
    session_select_set(missing.v[0].entities.v, missing.v[0].entities.len);
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], area_id);

    session_test_end(&log);
}

static void t_session_export_presets_cfg(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
            test_tmp_dir_open("/tmp/locus_sess_ep_XXXXXX");
    require(tmp.ok);
    locus_cleanup(strbuf_free) struct strbuf cfg_p = {0};
    path_join(&cfg_p, make_str_cstr(tmp.path), str_lit("locus.cfg"));

    struct session_test_log log = {0};
    session_test_begin(&log, strbuf_str(&cfg_p));

    // backup_on_save defaults true (overwriting creates .bak); disabling it skips .bak.
    expect(session_backup_on_save());
    locus_cleanup(strbuf_free) struct strbuf map_p = {0};
    locus_cleanup(strbuf_free) struct strbuf map_bak = {0};
    locus_cleanup(strbuf_free) struct strbuf dd_p = {0};
    locus_cleanup(strbuf_free) struct strbuf dd_bak = {0};
    path_join(&map_p, make_str_cstr(tmp.path), str_lit("bk.locus"));
    strbuf_set(&map_bak, strbuf_str(&map_p));
    strbuf_append(&map_bak, str_lit(".bak"));
    path_join(&dd_p, make_str_cstr(tmp.path), str_lit("bk.dungeondraft_map"));
    strbuf_set(&dd_bak, strbuf_str(&dd_p));
    strbuf_append(&dd_bak, str_lit(".bak"));

    locus_cleanup(io_report_free) struct io_report bk_rep = {0};
    expect(session_save_locus(strbuf_str(&map_p), false, nullptr, 0, &bk_rep));
    expect(!file_exists(strbuf_str(&map_bak)));
    expect(session_save_locus(strbuf_str(&map_p), false, nullptr, 0, &bk_rep));
    expect(file_exists(strbuf_str(&map_bak)));
    expect(file_remove(strbuf_str(&map_bak)));

    expect(session_export_dd(strbuf_str(&dd_p), &bk_rep));
    expect(!file_exists(strbuf_str(&dd_bak)));
    expect(session_export_dd(strbuf_str(&dd_p), &bk_rep));
    expect(file_exists(strbuf_str(&dd_bak)));
    expect(file_remove(strbuf_str(&dd_bak)));

    struct map_prefs_cfg no_bk = *session_prefs();
    no_bk.backup_on_save = false;
    expect(session_apply_prefs((struct session_prefs_update) { .prefs = &no_bk }));
    expect(!session_backup_on_save());
    expect(session_save_locus(strbuf_str(&map_p), false, nullptr, 0, &bk_rep));
    expect(!file_exists(strbuf_str(&map_bak)));
    expect(session_export_dd(strbuf_str(&dd_p), &bk_rep));
    expect(!file_exists(strbuf_str(&dd_bak)));

    // Upsert user export preset persists to locus.cfg and emits session_topic_presets.
    locus_cleanup(io_export_preset_def_free) struct io_export_preset_def ep =
        io_export_preset_def_from_builtin(io_export_preset_vtt_webp);
    strbuf_set_cstr(&ep.name, "Roll20 HiRes");
    ep.opts.ppi = 140;
    ep.opts.quality = 88;
    ep.opts.size_cap_bytes = 5ULL << 20;

    session_test_log_reset(&log);
    expect(session_upsert_export_preset(&ep));
    expect_eq(log.topics, session_topic_presets);
    expect_not_null(io_export_preset_cfg_find_user_c(
            session_export_presets(), str_lit("Roll20 HiRes")));

    // Invalid upsert (built-in name collision) leaves state untouched.
    locus_cleanup(io_export_preset_def_free) struct io_export_preset_def bad =
        io_export_preset_def_from_builtin(io_export_preset_handout);
    session_test_log_reset(&log);
    expect(!session_upsert_export_preset(&bad));
    expect_eq(log.calls, 0U);

    // Apply via session_apply_prefs() with default_name + other prefs intact.
    locus_cleanup(io_export_preset_cfg_free) struct io_export_preset_cfg next_ep = {0};
    io_export_preset_cfg_copy(&next_ep, session_export_presets());
    strbuf_set_cstr(&next_ep.default_name, "Roll20 HiRes");

    session_test_log_reset(&log);
    expect(session_apply_prefs((struct session_prefs_update) { .export_presets = &next_ep }));
    expect_eq(log.topics, session_topic_presets | session_topic_viewport);

    // Reload fresh session from cfg_p and verify persistence.
    session_test_end(&log);
    session_test_begin(&log, strbuf_str(&cfg_p));

    const struct io_export_preset_def *loaded =
        io_export_preset_cfg_find_user_c(session_export_presets(), str_lit("Roll20 HiRes"));
    require_not_null(loaded);
    expect(io_export_preset_def_eq(loaded, &ep));
    expect_str_eq(strbuf_cstr(&session_export_presets()->default_name), "Roll20 HiRes");

    // Color palette preset persistence + undoable map palette switch.
    locus_cleanup(map_palette_free) struct map_palette pal = {
        .name = strbuf_from(str_lit("Fey Swatches")),
    };
    arr_push(&pal.colors, make_rgba(0x38, 0xE4, 0xFF, 0xFF));
    arr_push(&pal.colors, make_rgba(0xE6, 0x5C, 0xD6, 0xFF));
    expect(session_upsert_palette(&pal));

    locus_cleanup(map_palette_cfg_free) struct map_palette_cfg next_pal = {0};
    map_palette_cfg_copy(&next_pal, session_palettes());
    strbuf_set_cstr(&next_pal.default_name, "Fey Swatches");
    expect(session_apply_prefs((struct session_prefs_update) { .palettes = &next_pal }));

    session_test_end(&log);
    session_test_begin(&log, strbuf_str(&cfg_p));
    expect(map_palette_eq(&session_map()->palette, &pal));

    locus_cleanup(map_palette_free) struct map_palette dun =
        map_palette_from_builtin(map_palette_preset_dungeon);
    expect(session_set_map_palette(&dun, str_lit("Switch Palette")));
    expect(map_palette_eq(&session_map()->palette, &dun));
    session_undo();
    expect(map_palette_eq(&session_map()->palette, &pal));
    session_redo();
    expect(map_palette_eq(&session_map()->palette, &dun));

    // Per-map export preferences: dirty tracking + .locus save/load round-trip.
    session_reset_map(nullptr);
    hist_mark_saved(session_hist());
    expect(!session_dirty());
    struct io_print_opts exp_out = {0};
    struct str exp_preset = str_nil();
    expect(!session_map_export_opts(&exp_out, &exp_preset));

    // Linked preset on a brand-new map does not falsely mark dirty, yet persists on save.
    session_set_map_export_preset(str_lit("vtt-webp"));
    expect(!session_dirty());
    expect(session_save_locus(strbuf_str(&map_p), false, nullptr, 0, &bk_rep));
    session_reset_map(nullptr);
    expect(session_load_locus(strbuf_str(&map_p), &bk_rep));
    expect(!session_dirty());
    expect(session_map_export_opts(&exp_out, &exp_preset));
    expect_str_eq(exp_preset.str, "vtt-webp");
    expect_eq(exp_out.format, image_format_webp);
    expect_eq(exp_out.ppi, 100U);

    // Explicit custom export prefs mark map dirty until saved and survive reload.
    struct io_print_opts custom_exp = io_print_opts_default();
    custom_exp.format = image_format_jpeg;
    custom_exp.quality = 78;
    custom_exp.ppi = 240;
    custom_exp.tile.enabled = true;
    custom_exp.tile.paper = map_paper_a4;
    custom_exp.tile.orient = io_print_landscape;
    session_set_map_export_opts(&custom_exp, str_nil());
    expect(session_dirty());
    expect(session_save_locus(strbuf_str(&map_p), false, nullptr, 0, &bk_rep));
    expect(!session_dirty());

    session_reset_map(nullptr);
    expect(session_load_locus(strbuf_str(&map_p), &bk_rep));
    expect(!session_dirty());
    expect(session_map_export_opts(&exp_out, &exp_preset));
    expect(str_empty(exp_preset));
    expect(io_print_opts_eq(&exp_out, &custom_exp));

    // Switching export preset on a saved map marks dirty and emits session_topic_history.
    session_test_log_reset(&log);
    session_set_map_export_preset(str_lit("handout"));
    expect(session_dirty());
    expect(log.topics & session_topic_history);

    // On an unsaved map with custom export opts, switching preset must not silently clear dirty.
    session_reset_map(nullptr);
    hist_mark_saved(session_hist());
    expect(!session_dirty());
    session_set_map_export_opts(&custom_exp, str_nil());
    expect(session_dirty());
    session_test_log_reset(&log);
    session_set_map_export_preset(str_lit("handout"));
    expect(session_dirty());
    expect(log.topics & session_topic_history);

    // Loading a map cancels an active brush stroke cleanly without carrying stale handles.
    {
        locus_cleanup(strbuf_free) struct strbuf mem_out = {0};
        locus_cleanup(io_report_free) struct io_report rep = {0};
        require(session_save_locus_mem(false, nullptr, 0, &mem_out, &rep));

        map_id lyr0 = map_active_level_c(session_map())->layers.v[0].id;
        locus_cleanup(map_brush_free) struct map_brush bsrc = map_brush_default();
        strbuf_set_cstr(&bsrc.name, "LiveStroke");
        map_asset_ref_set(&bsrc.asset, str_lit("fs:d/live.png"), 256, 256);
        map_id stroke_b = session_brush_stroke_begin(lyr0, map_id_nil, &bsrc, false);
        require(expect_ne(stroke_b, map_id_nil));
        struct map_brush_dab dab = {
            .mode = map_brush_paint,
            .radius = 0.5,
            .softness = 0.5,
            .strength = 0.8,
        };
        expect(session_brush_stroke_dab(make_pt(2.0, 2.0), &dab));
        expect(session_brush_stroke_active());

        expect(session_load_locus_mem(str_lit("<cancel-stroke>"), strbuf_str(&mem_out), &rep));
        expect(!session_brush_stroke_active());
        expect(map_validate(session_map()));

        map_id new_lyr0 = map_active_level_c(session_map())->layers.v[0].id;
        map_id post_b = session_brush_stroke_begin(new_lyr0, map_id_nil, &bsrc, false);
        require(expect_ne(post_b, map_id_nil));
        expect(session_brush_stroke_dab(make_pt(3.0, 3.0), &dab));
        expect_ne(session_brush_stroke_commit(str_lit("Post Load")), hist_id_nil);
        expect(!session_brush_stroke_active());
        expect(map_validate(session_map()));
    }

    session_test_end(&log);
}
