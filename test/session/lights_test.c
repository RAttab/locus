/* lights_test.c
   Rémi Attab (remi.attab@gmail.com), 23 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct map_light session_test_make_light(
        struct pt pos, enum map_light_kind kind, struct str uri)
{
    struct map_light l = map_light_default(kind);
    l.pos = pos;
    if (uri.len) map_asset_ref_set(&l.cookie, uri, 64, 64);
    return l;
}


// -----------------------------------------------------------------------------
// tests: level lighting, light CRUD, props, move, transform, delete, groups
// -----------------------------------------------------------------------------

static void t_session_lights_and_level_env(void)
{
    struct session_test_log log = {0};
    session_test_begin(&log, str_nil());

    struct map *m = session_map();
    map_id lvl0 = m->active_level;
    const struct map_level *lvl = map_level_c(m, lvl0);
    map_id lyr0 = lvl->layers.v[0].id;

    // 1. Tool switch to Lighting auto-enables lighting toggle; manual off stays respected.
    expect(!session_lighting());
    session_test_log_reset(&log);
    session_set_tool(session_tool_light);
    expect(session_lighting());
    expect_eq(log.topics, session_topic_tool | session_topic_viewport);

    session_set_lighting(false);
    expect(!session_lighting());
    session_test_log_reset(&log);
    session_set_tool(session_tool_light); // Already in Light -> does not re-enable
    expect(!session_lighting());
    expect_eq(log.calls, 0U);

    session_set_tool(session_tool_select);
    session_set_tool(session_tool_light); // Transitioning in -> auto-enables again
    expect(session_lighting());
    session_set_tool(session_tool_select);

    // 2. session_set_level_lighting() undo / redo / coalesce & invalid rejection.
    struct map_light_env env1 = map_light_env_default();
    env1.sun.intensity = 2.0f;
    env1.ambient.out.intensity = 0.8f;

    struct map_light_env bad_env = env1;
    bad_env.sun.elevation = 0.0f;
    expect(!session_set_level_lighting(lvl0, &bad_env, str_lit("Bad"), 0));
    expect(!session_set_level_lighting(map_id_nil, &env1, str_lit("Bad"), 0));

    size_t h0 = hist_count(session_hist());
    uint64_t l_ckey = hist_ckey(session_ckey_ns_light, 1U);
    session_test_log_reset(&log);
    expect(session_set_level_lighting(lvl0, &env1, str_lit("Sun"), l_ckey));
    expect_eq(log.topics, session_topic_lights | session_topic_history);

    env1.sun.intensity = 2.5f;
    expect(session_set_level_lighting(lvl0, &env1, str_lit("Sun"), l_ckey));
    expect_eq(hist_count(session_hist()), h0 + 1U);
    expect_near(map_level_c(m, lvl0)->lighting.sun.intensity, 2.5, 1e-6);

    // No-op equal env does not push history
    expect(session_set_level_lighting(lvl0, &env1, str_lit("Sun"), 0));
    expect_eq(hist_count(session_hist()), h0 + 1U);

    session_test_log_reset(&log);
    session_undo();
    expect(log.topics & session_topic_lights);
    expect_near(map_level_c(m, lvl0)->lighting.sun.intensity, 1.15, 1e-6);
    session_redo();
    expect_near(map_level_c(m, lvl0)->lighting.sun.intensity, 2.5, 1e-6);

    // 3. session_add_light() + session_set_lights_props() + BVH sync + cookie clear.
    locus_cleanup(map_light_free) struct map_light l1_s =
        session_test_make_light(make_pt(4.0, 4.0), map_light_point, str_lit("fs:d/cookie.png"));
    locus_cleanup(map_light_free) struct map_light l2_s =
        session_test_make_light(make_pt(8.0, 4.0), map_light_cone, str_nil());

    session_test_log_reset(&log);
    map_id lid1 = session_add_light(lvl0, &l1_s);
    map_id lid2 = session_add_light(lvl0, &l2_s);
    require(lid1 != map_id_nil && lid2 != map_id_nil);
    expect_eq(log.topics, session_topic_lights | session_topic_history);
    expect(map_validate(m));

    // Coalescing props edit + BVH update on radius.source change + cookie clear.
    size_t h1 = hist_count(session_hist());
    locus_cleanup(map_light_free) struct map_light l_edit =
        map_light_clone(map_light_get_c(m, lid1));
    l_edit.intensity = 3.0f;
    l_edit.radius.source = 0.65f;
    expect(session_set_lights_props(&lid1, 1, &l_edit, str_lit("Light Props"), l_ckey));
    l_edit.intensity = 3.5f;
    map_asset_ref_clear(&l_edit.cookie);
    expect(session_set_lights_props(&lid1, 1, &l_edit, str_lit("Light Props"), l_ckey));
    expect_eq(hist_count(session_hist()), h1 + 1U);
    expect_near(map_light_get_c(m, lid1)->intensity, 3.5, 1e-6);
    expect_eq(map_light_get_c(m, lid1)->cookie.asset_id, 0ULL);
    expect(map_validate(m));

    session_undo();
    expect_near(map_light_get_c(m, lid1)->intensity, 1.25, 1e-6);
    expect_ne(map_light_get_c(m, lid1)->cookie.asset_id, 0ULL);
    session_redo();
    expect_eq(map_light_get_c(m, lid1)->cookie.asset_id, 0ULL);

    // 4. Layer-less lights stay unlocked even when ALL layers on the level are locked!
    for (size_t i = 0; i < lvl->layers.len; ++i)
        expect(session_set_layer_locked(lvl->layers.v[i].id, true));

    // session_set_entities_layer skips map_kind_light cleanly.
    expect(session_set_entities_layer(&lid1, 1, lyr0));

    // session_move_entities moves light and emits session_topic_lights without session_topic_entities.
    struct pt orig_p1 = map_light_get_c(m, lid1)->pos;
    session_test_log_reset(&log);
    expect(session_move_entities(&lid1, 1, 1.5, -0.5, 911));
    expect(session_move_entities(&lid1, 1, 0.5, 1.5, 911));
    expect_eq(log.topics, session_topic_lights | session_topic_history);
    expect_near(map_light_get_c(m, lid1)->pos.x, orig_p1.x + 2.0, 1e-9);
    expect_near(map_light_get_c(m, lid1)->pos.y, orig_p1.y + 1.0, 1e-9);
    expect(map_validate(m));
    session_undo();
    expect_near(map_light_get_c(m, lid1)->pos.x, orig_p1.x, 1e-9);

    // Mixed move (non-light + light) emits both session_topic_entities and session_topic_lights.
    expect(session_set_layer_locked(lyr0, false));
    locus_cleanup(map_object_free) struct map_object mix_obj = map_object_default();
    mix_obj.pos = make_pt(3.0, 3.0);
    map_id mix_oid = session_add_object(lyr0, &mix_obj);
    require(expect_ne(mix_oid, map_id_nil));
    map_id mix_ids[2] = { mix_oid, lid1 };
    session_test_log_reset(&log);
    expect(session_move_entities(mix_ids, 2, 1.0, 0.5, 912));
    expect_eq(log.topics,
            session_topic_entities | session_topic_lights | session_topic_history);
    session_undo();
    expect(session_del_entities(&mix_oid, 1));
    expect(session_set_layer_locked(lyr0, true));

    // session_transform_entities transforms light even with all layers locked!
    session_test_log_reset(&log);
    expect(session_transform_entities(
            &lid2, 1, make_pt(0.0, 0.0), 0.5 * f64_pi, 2.0, str_lit("Transform Light"), 0));
    expect_eq(log.topics, session_topic_entities | session_topic_lights | session_topic_history);
    expect_near(map_light_get_c(m, lid2)->pos.x, -8.0, 1e-6);
    expect_near(map_light_get_c(m, lid2)->pos.y, 16.0, 1e-6);
    expect_near(map_light_get_c(m, lid2)->radius.outer, 12.0, 1e-5);
    expect_near(map_light_get_c(m, lid2)->angle, 0.5 * f64_pi, 1e-5);
    expect(map_validate(m));
    session_undo();
    expect_near(map_light_get_c(m, lid2)->pos.x, 8.0, 1e-6);

    // 5. Grouping, ungroup, clipboard, prefab stamp & delete with lights (all layers locked).
    map_id g_lights[] = { lid1, lid2 };
    session_select_set(g_lights, 2);
    session_test_log_reset(&log);
    map_id gid = session_group_selection(str_lit("LightRig"), map_id_nil);
    require(expect_ne(gid, map_id_nil));
    expect(log.topics & session_topic_lights);
    expect(map_validate(m));

    // Transform group containing lights succeeds even with all layers locked!
    expect(session_transform_entities(
            &gid, 1, make_pt(6.0, 4.0), 0.0, 1.5, str_lit("Scale Rig"), 0));
    expect_near(map_light_get_c(m, lid1)->pos.x, 3.0, 1e-6);
    expect_near(map_light_get_c(m, lid1)->radius.outer, 9.0, 1e-5);
    session_undo();

    // Clipboard copy / cut / paste / duplicate with lights.
    expect(session_clipboard_copy(&gid, 1));
    session_test_log_reset(&log);
    expect(session_clipboard_duplicate(&gid, 1));
    expect(log.topics & session_topic_lights);
    expect_eq(lvl->lights.len, 4U);
    expect(map_validate(m));
    session_undo();
    expect_eq(lvl->lights.len, 2U);

    session_test_log_reset(&log);
    expect(session_clipboard_paste(true, make_pt(12.0, 12.0)));
    expect(log.topics & session_topic_lights);
    expect_eq(lvl->lights.len, 4U);
    session_undo();
    expect_eq(lvl->lights.len, 2U);

    // Stamp prefab containing lights.
    locus_cleanup(map_bundle_free) struct map_bundle bundle = {0};
    require(map_bundle_capture(m, &gid, 1, true, &bundle));
    session_test_log_reset(&log);
    map_id stamped = session_stamp_prefab(&bundle, (struct map_bundle_stamp_opts) {
        .pos = make_pt(16.0, 16.0),
        .scale = 1.0,
    });
    require(expect_ne(stamped, map_id_nil));
    expect(log.topics & session_topic_lights);
    expect_eq(lvl->lights.len, 4U);
    session_undo();
    expect_eq(lvl->lights.len, 2U);

    // Ungroup + delete lights + empty-group pruning + undo/redo.
    session_select_set(&gid, 1);
    session_test_log_reset(&log);
    expect(session_ungroup_selection());
    expect(log.topics & session_topic_lights);
    expect_null(map_group_get_c(m, gid));
    session_undo();
    expect_not_null(map_group_get_c(m, gid));

    // Delete individual lights -> prunes gid automatically; undo restores gid before lights!
    session_test_log_reset(&log);
    expect(session_del_entities(g_lights, 2));
    expect(log.topics & session_topic_lights);
    expect_null(map_light_get_c(m, lid1));
    expect_null(map_light_get_c(m, lid2));
    expect_null(map_group_get_c(m, gid));
    expect(map_validate(m));

    session_undo();
    expect_not_null(map_group_get_c(m, gid));
    expect_not_null(map_light_get_c(m, lid1));
    expect_not_null(map_light_get_c(m, lid2));
    expect_eq(map_entity_group_id(m, lid1), gid);
    expect(map_validate(m));

    session_test_end(&log);
}

static void t_session_light_cookie_pick_and_presets(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_session_light_pick_XXXXXX");
    require(tmp.ok);

    locus_cleanup(strbuf_free) struct strbuf cfg_p = {0};
    locus_cleanup(strbuf_free) struct strbuf acfg_p = {0};
    locus_cleanup(strbuf_free) struct strbuf cache_p = {0};
    locus_cleanup(strbuf_free) struct strbuf root_p = {0};
    path_join(&cfg_p, make_str_cstr(tmp.path), str_lit("locus.cfg"));
    path_join(&acfg_p, make_str_cstr(tmp.path), str_lit("assets.cfg"));
    path_join(&cache_p, make_str_cstr(tmp.path), str_lit("cache"));
    path_join(&root_p, make_str_cstr(tmp.path), str_lit("assets"));
    require(dir_create_all(strbuf_str(&cache_p)));
    require(dir_create_all(strbuf_str(&root_p)));

    session_test_write_png(test_loc_here(), strbuf_str(&root_p),
            "textures/lights/candle.png", make_rgba(255, 220, 140, 255));
    session_test_write_png(test_loc_here(), strbuf_str(&root_p),
            "textures/lights/torch.png", make_rgba(255, 160, 80, 255));

    asset_id id_candle = assets_uri_id(str_lit("fs:default/textures/lights/candle.png"));
    asset_id id_torch = assets_uri_id(str_lit("fs:default/textures/lights/torch.png"));

    struct session_test_log log = {0};
    session_test_begin(&log, strbuf_str(&cfg_p));
    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = strbuf_str(&acfg_p),
        .cache_dir = strbuf_str(&cache_p),
        .default_root = strbuf_str(&root_p),
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));
    session_set_assets_db(db);

    struct map *m = session_map();
    map_id lvl0 = m->active_level;
    locus_cleanup(map_light_free) struct map_light l_s =
        session_test_make_light(make_pt(5.0, 5.0), map_light_point, str_nil());
    map_id lid = session_add_light(lvl0, &l_s);
    require(expect_ne(lid, map_id_nil));

    // 1. Live-audition pick for map_kind_light cookie.
    size_t h0 = hist_count(session_hist());
    session_test_log_reset(&log);
    expect(session_pick_begin_entities(&lid, 1, asset_kind_light));
    expect_eq(session_assets_ctx(), session_assets_ctx_light);
    expect_str_eq(session_pick_target_label().str, "Light");
    expect(!session_pick_can_apply());

    expect(session_pick_preview_asset(id_candle));
    expect(session_pick_can_apply());
    struct map_asset_ref ref = {0};
    expect(session_pick_entity_asset(lid, &ref));
    expect_eq(ref.asset_id, id_candle);
    map_asset_ref_free(&ref);
    expect_eq(hist_count(session_hist()), h0); // Preview did not mutate map/hist

    session_test_log_reset(&log);
    expect(session_pick_apply());
    expect(!session_pick_active());
    expect_eq(log.topics,
            session_topic_pick | session_topic_assets
            | session_topic_lights | session_topic_history);
    expect_eq(hist_count(session_hist()), h0 + 1U);
    expect_eq(map_light_get_c(m, lid)->cookie.asset_id, id_candle);

    // Cancel leaves cookie untouched.
    expect(session_pick_begin_entities(&lid, 1, asset_kind_light));
    expect(session_pick_preview_asset(id_torch));
    session_pick_cancel();
    expect_eq(map_light_get_c(m, lid)->cookie.asset_id, id_candle);

    // Clearing cookie via preview(asset_id_nil) + apply commits 1 undo step.
    expect(session_pick_begin_entities(&lid, 1, asset_kind_light));
    expect(session_pick_preview_asset(asset_id_nil));
    expect(session_pick_can_apply());
    expect(session_pick_entity_asset(lid, &ref));
    expect_eq(ref.asset_id, 0ULL);
    map_asset_ref_free(&ref);
    expect(session_pick_apply());
    expect_eq(map_light_get_c(m, lid)->cookie.asset_id, 0ULL);

    session_undo();
    expect_eq(map_light_get_c(m, lid)->cookie.asset_id, id_candle);

    // Direct pick-to-pick replacement emits a dirty light edit for the reverted entity.
    expect(session_pick_begin_entities(&lid, 1, asset_kind_light));
    expect(session_pick_preview_asset(id_torch));
    session_clear_dirty();
    expect(session_pick_begin_stamp_set());
    size_t pick_elen = 0;
    const struct session_light_edit *pick_eds = session_light_edits(&pick_elen);
    require(expect_eq(pick_elen, 1U));
    expect_eq(pick_eds[0].level_id, lvl0);
    expect_eq(pick_eds[0].domains, session_light_dom_lights);
    expect(bbox_contains_bbox(pick_eds[0].box, map_entity_bounds(m, lid)));
    session_pick_cancel();
    session_clear_dirty();

    // 2. Lighting presets + light_quality / draft_mode round-trip & default level lighting inheritance.
    locus_cleanup(map_light_preset_def_free) struct map_light_preset_def lp =
        map_light_preset_def_from_builtin(map_light_preset_night);
    strbuf_set_cstr(&lp.name, "Crypt Mood");
    lp.builtin = false;
    lp.env.ao.strength = 0.77f;

    session_test_log_reset(&log);
    expect(session_upsert_light_preset(&lp));
    expect_eq(log.topics, session_topic_presets);

    locus_cleanup(map_light_preset_cfg_free) struct map_light_preset_cfg next_lp = {0};
    map_light_preset_cfg_copy(&next_lp, session_light_presets());
    strbuf_set_cstr(&next_lp.default_name, "Crypt Mood");

    struct map_prefs_cfg next_prefs = *session_prefs();
    next_prefs.light_quality = map_light_quality_medium;
    next_prefs.draft_mode = map_draft_on;

    session_test_log_reset(&log);
    expect(session_apply_prefs((struct session_prefs_update) {
        .prefs = &next_prefs, .light_presets = &next_lp,
    }));
    expect_eq(log.topics,
            session_topic_presets | session_topic_viewport | session_topic_lights);
    expect_eq(session_light_quality(), map_light_quality_medium);
    expect_eq(session_draft_mode(), map_draft_on);

    // New level & fresh session inherit "Crypt Mood" default lighting + quality/draft prefs.
    map_id lvl1 = session_add_level(str_lit("Crypt"), 1);
    require(expect_ne(lvl1, map_id_nil));
    expect(map_light_env_eq(&map_level_c(m, lvl1)->lighting, &lp.env));

    session_test_end(&log);
    session_test_begin(&log, strbuf_str(&cfg_p));
    expect_eq(session_light_quality(), map_light_quality_medium);
    expect_eq(session_draft_mode(), map_draft_on);
    expect_not_null(map_light_preset_cfg_find_user_c(
            session_light_presets(), str_lit("Crypt Mood")));
    expect(map_light_env_eq(
            &map_level_c(session_map(), session_map()->active_level)->lighting,
            &lp.env));

    // 3. Invalid quality/draft values clamp safely & legacy light-scale migration helpers work.
    expect_eq(map_prefs_migrate_light_scale(0.25), map_light_quality_low);
    expect_eq(map_prefs_migrate_light_scale(0.374), map_light_quality_low);
    expect_eq(map_prefs_migrate_light_scale(0.375), map_light_quality_medium);
    expect_eq(map_prefs_migrate_light_scale(0.74), map_light_quality_medium);
    expect_eq(map_prefs_migrate_light_scale(0.75), map_light_quality_auto);
    expect_eq(map_prefs_migrate_light_scale(0.0), map_light_quality_auto);
    expect_eq(map_prefs_migrate_light_scale(-1.0), map_light_quality_auto);
    expect_eq(map_prefs_migrate_light_scale(NAN), map_light_quality_auto);

    struct map_prefs_cfg snap_prefs = *session_prefs();
    snap_prefs.light_quality = map_light_quality_low;
    snap_prefs.draft_mode = map_draft_off;
    session_test_log_reset(&log);
    expect(session_apply_prefs((struct session_prefs_update) { .prefs = &snap_prefs }));
    expect_eq(log.topics,
            session_topic_presets | session_topic_viewport | session_topic_lights);
    expect_eq(session_light_quality(), map_light_quality_low);
    expect_eq(session_draft_mode(), map_draft_off);

    snap_prefs.light_quality = (enum map_light_quality) 99;
    snap_prefs.draft_mode = (enum map_draft_mode) 99;
    expect(session_apply_prefs((struct session_prefs_update) { .prefs = &snap_prefs }));
    expect_eq(session_light_quality(), map_light_quality_auto);
    expect_eq(session_draft_mode(), map_draft_auto);

    // 4. Multi-light props edit partial rollback & size_bytes accounting.
    m = session_map();
    lvl0 = m->active_level;
    locus_cleanup(map_light_free) struct map_light la_s =
        session_test_make_light(make_pt(2.0, 2.0), map_light_point, str_nil());
    locus_cleanup(map_light_free) struct map_light lb_s =
        session_test_make_light(make_pt(4.0, 2.0), map_light_point, str_nil());
    map_id la = session_add_light(lvl0, &la_s);
    map_id lb = session_add_light(lvl0, &lb_s);
    require(la != map_id_nil && lb != map_id_nil);

    locus_cleanup(map_light_free) struct map_light na =
        map_light_clone(map_light_get_c(m, la));
    locus_cleanup(map_light_free) struct map_light nb =
        map_light_clone(map_light_get_c(m, lb));
    na.intensity = 4.5f;
    strbuf_set_cstr(&na.name, "0123456789abcdef0123456789abcdef0123456789abcdef");
    nb.intensity = 5.5f;
    struct map_light next_ab[2] = { na, nb };
    map_id pair[2] = { la, lb };
    expect(session_set_lights_props(pair, 2, next_ab, str_lit("Pair"), 0));
    expect_near((double) map_light_get_c(m, la)->intensity, 4.5, 1e-6);
    expect_near((double) map_light_get_c(m, lb)->intensity, 5.5, 1e-6);

    struct hist_node_info hinfo = {0};
    expect(hist_node_info(session_hist(), hist_current(session_hist()), &hinfo));
    expect_ge(hinfo.mem_bytes, 2U * sizeof(struct map_light) + na.name.cap);

    // Delete lb directly so undo fails at item 1 and must roll back item 0 (la) to next (4.5f).
    expect(map_del_entity(m, lb));
    expect(!hist_undo(session_hist(), m));
    expect_near((double) map_light_get_c(m, la)->intensity, 4.5, 1e-6);
    expect(map_validate(m));

    // 5. session_upsert_light_preset save-failure atomicity (does not mutate memory on save error).
    session_set_cfg_path(make_str_cstr(tmp.path)); // Directory path fails config_splice/write
    test_stderr_clear();
    size_t prev_lp_cnt = session_light_presets()->user.len;
    locus_cleanup(map_light_preset_def_free) struct map_light_preset_def fail_lp =
        map_light_preset_def_from_builtin(map_light_preset_dawn);
    strbuf_set_cstr(&fail_lp.name, "Should Not Persist");
    fail_lp.builtin = false;
    session_test_log_reset(&log);
    test_stderr_clear();
    expect(!session_upsert_light_preset(&fail_lp));
    test_stderr_clear();
    expect_eq(session_light_presets()->user.len, prev_lp_cnt);
    expect_null(map_light_preset_cfg_find_user_c(
            session_light_presets(), str_lit("Should Not Persist")));
    expect_eq(log.calls, 0U);

    session_test_end(&log);
}

static void t_session_light_edit_domains(void)
{
    struct session_test_log log = {0};
    session_test_begin(&log, str_nil());

    struct map *m = session_map();
    map_id lvl0 = m->active_level;

    struct map_layer_def l0_def = {
        .name = strbuf_from(str_lit("FlatFloor")), .shadow_h = 0.0,
        .visible = true, .printable = true,
    };
    struct map_layer_def lh_def = {
        .name = strbuf_from(str_lit("TallProps")), .shadow_h = 2.0,
        .visible = true, .printable = true,
    };
    map_id flat_lyr = session_add_layer(lvl0, &l0_def, SIZE_MAX);
    map_id tall_lyr = session_add_layer(lvl0, &lh_def, SIZE_MAX);
    map_layer_def_free(&l0_def);
    map_layer_def_free(&lh_def);
    require(flat_lyr != map_id_nil && tall_lyr != map_id_nil);
    session_clear_dirty();

    expect_eq(session_light_domains(), session_light_dom_none);
    size_t elen = 99;
    expect_not_null(session_light_edits(&elen));
    expect_eq(elen, 0U);

    // 1. shadow_h == 0 object/brush edit -> albedo only.
    struct map_object o0 = map_object_default();
    o0.pos = make_pt(2.0, 2.0);
    map_id flat_oid = session_add_object(flat_lyr, &o0);
    map_object_free(&o0);
    require(expect_ne(flat_oid, map_id_nil));
    expect_eq(session_light_domains(), session_light_dom_albedo);
    session_clear_dirty();

    struct map_brush b0 = map_brush_default();
    map_id bid = session_brush_stroke_begin(flat_lyr, map_id_nil, &b0, false);
    map_brush_free(&b0);
    require(expect_ne(bid, map_id_nil));
    struct map_brush_dab dab = { .mode = map_brush_paint, .radius = 1.0, .strength = 1.0 };
    expect(session_brush_stroke_dab(make_pt(4.0, 4.0), &dab));
    expect_eq(session_light_domains(), session_light_dom_albedo);
    expect_ne(session_brush_stroke_commit(str_lit("FlatBrush")), hist_id_nil);
    session_clear_dirty();

    // 2. shadow_h > 0 object -> heights | albedo.
    struct map_object o1 = map_object_default();
    o1.pos = make_pt(6.0, 2.0);
    map_id tall_oid = session_add_object(tall_lyr, &o1);
    map_object_free(&o1);
    require(expect_ne(tall_oid, map_id_nil));
    expect_eq(session_light_domains(), session_light_dom_heights | session_light_dom_albedo);
    session_clear_dirty();

    // 3. Portal light.*-only toggle -> walls only; pose change -> walls | albedo.
    struct map_wall w = map_wall_default();
    map_curve_push(&w.curve, make_pt(2.0, 8.0));
    map_curve_push(&w.curve, make_pt(8.0, 8.0));
    map_id wid = session_add_wall(tall_lyr, &w);
    map_wall_free(&w);
    require(expect_ne(wid, map_id_nil));
    session_clear_dirty();

    struct map_portal ptl = map_portal_default();
    ptl.host.id = wid;
    ptl.host.seg = (struct map_seg_pos) { .ix = 0, .t = 0.5 };
    map_id pid = session_add_portal(tall_lyr, &ptl);
    map_portal_free(&ptl);
    require(expect_ne(pid, map_id_nil));
    expect_eq(session_light_domains(), session_light_dom_walls | session_light_dom_albedo);
    session_clear_dirty();

    struct map_portal p_light = map_portal_clone(map_portal_get_c(m, pid));
    p_light.light.state = map_portal_open;
    expect(session_set_portals_props(&pid, 1, &p_light, str_lit("Toggle Portal"), 0));
    map_portal_free(&p_light);
    expect_eq(session_light_domains(), session_light_dom_walls);
    session_clear_dirty();

    struct map_portal p_pose = map_portal_clone(map_portal_get_c(m, pid));
    p_pose.flipped = !p_pose.flipped;
    expect(session_set_portals_props(&pid, 1, &p_pose, str_lit("Flip Portal"), 0));
    map_portal_free(&p_pose);
    expect_eq(session_light_domains(), session_light_dom_walls | session_light_dom_albedo);
    session_clear_dirty();

    // 4. Light entity edit -> lights only; env edit -> env only.
    locus_cleanup(map_light_free) struct map_light ls =
        session_test_make_light(make_pt(5.0, 5.0), map_light_point, str_nil());
    map_id lid = session_add_light(lvl0, &ls);
    require(expect_ne(lid, map_id_nil));
    expect_eq(session_light_domains(), session_light_dom_lights);
    session_clear_dirty();

    struct map_light_env env = map_level_c(m, lvl0)->lighting;
    env.sun.azimuth += 0.25f;
    expect(session_set_level_lighting(lvl0, &env, str_lit("Sun"), 0));
    expect_eq(session_light_domains(), session_light_dom_env);
    session_clear_dirty();

    // 5. Curve vertex drag box covers BOTH prev and next regions, and resolves wall height.
    struct map_wall w_layer = map_wall_default();
    w_layer.style.light.height = map_wall_height_layer;
    map_curve_push(&w_layer.curve, make_pt(2.0, 10.0));
    map_curve_push(&w_layer.curve, make_pt(8.0, 10.0));
    map_id w_lid = session_add_wall(tall_lyr, &w_layer);
    map_wall_free(&w_layer);
    require(expect_ne(w_lid, map_id_nil));
    const struct session_light_edit *eds = session_light_edits(&elen);
    require(expect_eq(elen, 1U));
    expect(!eds[0].inf_height);
    expect_near((double) eds[0].max_h, 2.0, 1e-6);
    session_clear_dirty();

    struct map_curve dragged = map_curve_clone(&map_wall_get_c(m, w_lid)->curve);
    dragged.pts.v[0].pos = make_pt(10.0, 10.0);
    dragged.pts.v[1].pos = make_pt(18.0, 14.0);
    expect(session_set_entity_curve(w_lid, &dragged, str_lit("Drag Wall"), 0));
    map_curve_free(&dragged);
    eds = session_light_edits(&elen);
    require(expect_eq(elen, 1U));
    expect_le(eds[0].box.x0, 2.0);
    expect_le(eds[0].box.y0, 10.0);
    expect_ge(eds[0].box.x1, 18.0);
    expect_ge(eds[0].box.y1, 14.0);
    expect(!eds[0].inf_height);
    expect_near((double) eds[0].max_h, 2.0, 1e-6);
    session_clear_dirty();

    // 6. Wall height downgrade (infinite -> layer) & delete preserve inf_height / max_h.
    struct map_wall w_inf = map_wall_clone(map_wall_get_c(m, w_lid));
    w_inf.style.light.height = map_wall_height_infinite;
    expect(session_set_walls_props(&w_lid, 1, &w_inf, str_lit("Wall Inf"), 0));
    map_wall_free(&w_inf);
    eds = session_light_edits(&elen);
    require(expect_eq(elen, 1U));
    expect(eds[0].inf_height);
    session_clear_dirty();

    struct map_wall w_down = map_wall_clone(map_wall_get_c(m, w_lid));
    w_down.style.light.height = map_wall_height_layer;
    expect(session_set_walls_props(&w_lid, 1, &w_down, str_lit("Wall Layer"), 0));
    map_wall_free(&w_down);
    eds = session_light_edits(&elen);
    require(expect_eq(elen, 1U));
    expect(eds[0].inf_height);
    expect_near((double) eds[0].max_h, 2.0, 1e-6);
    session_clear_dirty();

    // Aborted transaction must not leak phantom dirty edits.
    map_id bad_walls[2] = { w_lid, 999999ULL };
    expect(!session_set_walls_curve_flags(bad_walls, 2, true, true, false, false, str_lit("Abort")));
    expect_eq(session_light_domains(), session_light_dom_none);
    (void) session_light_edits(&elen);
    expect_eq(elen, 0U);

    // Delete infinite wall reports inf_height == true; layer wall reports max_h == 2.0.
    struct map_wall w_del_inf = map_wall_clone(map_wall_get_c(m, w_lid));
    w_del_inf.style.light.height = map_wall_height_infinite;
    expect(session_set_walls_props(&w_lid, 1, &w_del_inf, str_lit("Wall Inf2"), 0));
    map_wall_free(&w_del_inf);
    session_clear_dirty();
    expect(session_del_entities(&w_lid, 1));
    eds = session_light_edits(&elen);
    require(expect_eq(elen, 1U));
    expect(eds[0].inf_height);
    expect_le(eds[0].box.x0, 10.0);
    expect_ge(eds[0].box.x1, 18.0);
    session_clear_dirty();

    // 7. Portal props move covers BOTH prev and next boxes & resolves layer height;
    //    moving a wall with an offset hosted portal includes hosted portal bounds.
    struct map_portal fp = map_portal_default();
    fp.pos = make_pt(3.0, 3.0);
    map_id fp_id = session_add_portal(tall_lyr, &fp);
    map_portal_free(&fp);
    require(expect_ne(fp_id, map_id_nil));
    session_clear_dirty();

    struct map_portal fp_next = map_portal_clone(map_portal_get_c(m, fp_id));
    fp_next.pos = make_pt(14.0, 12.0);
    expect(session_set_portals_props(&fp_id, 1, &fp_next, str_lit("Move Portal"), 0));
    map_portal_free(&fp_next);
    eds = session_light_edits(&elen);
    require(expect_eq(elen, 1U));
    expect_le(eds[0].box.x0, 3.0);
    expect_le(eds[0].box.y0, 3.0);
    expect_ge(eds[0].box.x1, 14.0);
    expect_ge(eds[0].box.y1, 12.0);
    expect(!eds[0].inf_height);
    expect_near((double) eds[0].max_h, 2.0, 1e-6);
    session_clear_dirty();

    struct map_portal p_off = map_portal_clone(map_portal_get_c(m, pid));
    p_off.host.offset = 3.0;
    expect(session_set_portals_props(&pid, 1, &p_off, str_lit("Offset Portal"), 0));
    map_portal_free(&p_off);
    struct bbox hosted_bb = map_entity_bounds(m, pid);
    session_clear_dirty();
    expect(session_move_entities(&wid, 1, 4.0, 2.0, 0));
    eds = session_light_edits(&elen);
    require(expect_eq(elen, 1U));
    expect(bbox_contains_bbox(eds[0].box, hosted_bb));
    expect(bbox_contains_bbox(eds[0].box, bbox_shift(hosted_bb, 4.0, 2.0)));
    session_clear_dirty();

    // 8. Area boolean union covers BOTH prev and next regions & resolves wall op height.
    struct map_area area = map_area_default();
    struct map_curve r_a = {0};
    r_a.closed = true;
    map_curve_push(&r_a, make_pt(2.0, 2.0));
    map_curve_push(&r_a, make_pt(6.0, 2.0));
    map_curve_push(&r_a, make_pt(6.0, 6.0));
    map_curve_push(&r_a, make_pt(2.0, 6.0));
    require(map_area_add_ring(&area, &r_a) != map_area_ring_nil);
    map_curve_free(&r_a);
    struct map_area_op wop = map_area_op_default(map_area_op_wall);
    wop.layer_id = tall_lyr;
    wop.wall.light.height = map_wall_height_layer;
    arr_push(&area.ops, wop);
    map_id aid = session_add_area(lvl0, &area);
    map_area_free(&area);
    require(expect_ne(aid, map_id_nil));
    eds = session_light_edits(&elen);
    require(expect_eq(elen, 1U));
    expect(!eds[0].inf_height);
    expect_near((double) eds[0].max_h, 2.0, 1e-6);
    session_clear_dirty();

    struct map_curve r_u = {0};
    r_u.closed = true;
    map_curve_push(&r_u, make_pt(4.0, 4.0));
    map_curve_push(&r_u, make_pt(15.0, 4.0));
    map_curve_push(&r_u, make_pt(15.0, 14.0));
    map_curve_push(&r_u, make_pt(4.0, 14.0));
    expect_eq(session_area_apply_bool(aid, &r_u, map_area_bool_union), map_area_bool_ok);
    map_curve_free(&r_u);
    eds = session_light_edits(&elen);
    require(expect_eq(elen, 1U));
    expect_le(eds[0].box.x0, 2.0);
    expect_le(eds[0].box.y0, 2.0);
    expect_ge(eds[0].box.x1, 15.0);
    expect_ge(eds[0].box.y1, 14.0);
    expect_near((double) eds[0].max_h, 2.0, 1e-6);
    session_clear_dirty();

    // 9. Transform rotate/scale covers BOTH prev and next regions.
    struct map_path p_xf = map_path_default();
    map_curve_push(&p_xf.curve, make_pt(12.0, 10.0));
    map_curve_push(&p_xf.curve, make_pt(14.0, 10.0));
    map_id xpid = session_add_path(tall_lyr, &p_xf);
    map_path_free(&p_xf);
    require(expect_ne(xpid, map_id_nil));
    session_clear_dirty();
    expect(session_transform_entities(
            &xpid, 1, make_pt(10.0, 10.0), 0.5 * f64_pi, 2.0, str_lit("RotScale"), 0));
    eds = session_light_edits(&elen);
    require(expect_eq(elen, 1U));
    expect_le(eds[0].box.x0, 10.0);
    expect_le(eds[0].box.y0, 10.0);
    expect_ge(eds[0].box.x1, 14.0);
    expect_ge(eds[0].box.y1, 18.0);
    session_clear_dirty();

    // 10. Brush gen does not rewind when session_set_brushes_props follows live dab.
    struct map_brush b_mono = map_brush_default();
    map_id bmid = session_brush_stroke_begin(flat_lyr, map_id_nil, &b_mono, false);
    map_brush_free(&b_mono);
    require(expect_ne(bmid, map_id_nil));
    expect(session_brush_stroke_dab(make_pt(3.0, 3.0), &dab));
    expect_ne(session_brush_stroke_commit(str_lit("Dab")), hist_id_nil);
    uint64_t gen_before_meta = map_brush_get_c(m, bmid)->gen;
    struct session_brush_props bprops = { .scale = 1.5 };
    expect(session_set_brushes_props(
            &bmid, 1, session_brush_prop_scale, &bprops, 0, str_lit("BrushScale")));
    expect_gt(map_brush_get_c(m, bmid)->gen, gen_before_meta);
    session_clear_dirty();

    // 11. Implicit pick auto-cancel emits light edit on level switch.
    map_id lvl1 = session_add_level(str_lit("Upper"), 1);
    require(expect_ne(lvl1, map_id_nil));
    expect(session_set_active_level(lvl0));
    expect(session_pick_begin_entities(&tall_oid, 1, asset_kind_object));
    session_clear_dirty();
    expect(session_set_active_level(lvl1));
    expect(!session_pick_active());
    eds = session_light_edits(&elen);
    require(expect_eq(elen, 1U));
    expect_eq(eds[0].level_id, lvl0);
    expect_eq(eds[0].domains, session_light_dom_heights | session_light_dom_albedo);
    session_clear_dirty();

    // 12. Coalescing bounded <-> nil preserves the unbounded bbox_nil() sentinel.
    expect(session_set_active_level(lvl0));
    session_clear_dirty();
    struct map_object o_coal = map_object_default();
    o_coal.pos = make_pt(2.5, 2.5);
    map_id coal_oid = session_add_object(flat_lyr, &o_coal);
    require(expect_ne(coal_oid, map_id_nil));
    eds = session_light_edits(&elen);
    require(expect_eq(elen, 1U));
    expect(!bbox_is_nil(eds[0].box));

    expect(session_set_level_bg(
            lvl0, str_lit("fs:bg/a.png"), 64, 64, 1.0, rgba_white(), false, 0));
    eds = session_light_edits(&elen);
    require(expect_eq(elen, 1U));
    expect_eq(eds[0].domains, session_light_dom_albedo);
    expect(bbox_is_nil(eds[0].box));
    session_clear_dirty();

    expect(session_set_level_bg(
            lvl0, str_lit("fs:bg/b.png"), 64, 64, 1.0, rgba_white(), false, 0));
    eds = session_light_edits(&elen);
    require(expect_eq(elen, 1U));
    expect(bbox_is_nil(eds[0].box));

    o_coal.pos = make_pt(3.5, 3.5);
    map_id coal_oid2 = session_add_object(flat_lyr, &o_coal);
    map_object_free(&o_coal);
    require(expect_ne(coal_oid2, map_id_nil));
    eds = session_light_edits(&elen);
    require(expect_eq(elen, 1U));
    expect_eq(eds[0].domains, session_light_dom_albedo);
    expect(bbox_is_nil(eds[0].box));
    session_clear_dirty();

    // 13. No-op props edit must not leak push_mark across undo/aborted edits,
    //     and tx rollback must restore all >= 3 prior dirty entries.
    expect(session_set_objects_props(
            &coal_oid2, 1, map_object_get_c(m, coal_oid2), str_lit("NoOp"), 0));
    session_undo();
    eds = session_light_edits(&elen);
    require(expect_eq(elen, 1U));
    expect_eq(session_light_domains(), session_light_dom_global);

    map_id abort_walls[2] = { wid, 999999ULL };
    expect(!session_set_walls_curve_flags(
            abort_walls, 2, true, true, false, false, str_lit("AbortAfterUndo")));
    eds = session_light_edits(&elen);
    require(expect_eq(elen, 1U));
    expect_eq(session_light_domains(), session_light_dom_global);
    session_clear_dirty();

    struct map_object o_snap = map_object_default();
    o_snap.pos = make_pt(1.5, 1.5);
    map_id snap_oid = session_add_object(flat_lyr, &o_snap);
    map_object_free(&o_snap);
    require(expect_ne(snap_oid, map_id_nil));

    locus_cleanup(map_light_free) struct map_light snap_ls =
        session_test_make_light(make_pt(2.0, 7.0), map_light_point, str_nil());
    map_id snap_lid = session_add_light(lvl0, &snap_ls);
    require(expect_ne(snap_lid, map_id_nil));

    struct map_light_env snap_env = map_level_c(m, lvl0)->lighting;
    snap_env.sun.azimuth += 0.1f;
    expect(session_set_level_lighting(lvl0, &snap_env, str_lit("SnapEnv"), 0));

    eds = session_light_edits(&elen);
    require(expect_eq(elen, 3U));
    struct session_light_edit saved_eds[3] = { eds[0], eds[1], eds[2] };

    expect(!session_set_walls_curve_flags(
            abort_walls, 2, true, true, false, false, str_lit("Abort3")));
    eds = session_light_edits(&elen);
    require(expect_eq(elen, 3U));
    for (size_t i = 0; i < array_len(saved_eds); ++i) {
        expect_eq(eds[i].level_id, saved_eds[i].level_id);
        expect_eq(eds[i].domains, saved_eds[i].domains);
        expect_eq(eds[i].inf_height, saved_eds[i].inf_height);
        expect_near((double) eds[i].max_h, (double) saved_eds[i].max_h, 1e-6);
        expect(bbox_eq(eds[i].box, saved_eds[i].box));
    }
    session_clear_dirty();

    // Also verify full 64-entry delta snapshot restoration across overflow inside an aborted tx.
    map_id lvl1_lyr = map_level_c(m, lvl1)->layers.v[0].id;
    struct map_wall w_flat = map_wall_default();
    map_curve_push(&w_flat.curve, make_pt(1.0, 12.0));
    map_curve_push(&w_flat.curve, make_pt(5.0, 12.0));
    map_id w_flat_id = session_add_wall(flat_lyr, &w_flat);
    map_wall_free(&w_flat);
    require(expect_ne(w_flat_id, map_id_nil));
    session_clear_dirty();

    for (size_t i = 0; i < 64U; ++i) {
        struct map_object o_fill = map_object_default();
        o_fill.pos = make_pt(1.0 + 0.1 * (double) i, 1.0);
        map_id target_lyr = (i & 1U) ? lvl1_lyr : flat_lyr;
        require(expect_ne(session_add_object(target_lyr, &o_fill), map_id_nil));
        map_object_free(&o_fill);
    }
    eds = session_light_edits(&elen);
    require(expect_eq(elen, 64U));
    struct session_light_edit saved_e1 = eds[1];
    struct session_light_edit saved_e31 = eds[31];

    map_id abort_overflow[3] = { wid, w_flat_id, 999999ULL };
    expect(!session_set_walls_curve_flags(
            abort_overflow, 3, true, true, false, false, str_lit("Abort64")));
    eds = session_light_edits(&elen);
    require(expect_eq(elen, 64U));
    expect_eq(eds[1].level_id, saved_e1.level_id);
    expect_eq(eds[1].domains, saved_e1.domains);
    expect(bbox_eq(eds[1].box, saved_e1.box));
    expect_eq(eds[31].level_id, saved_e31.level_id);
    expect_eq(eds[31].domains, saved_e31.domains);
    expect(bbox_eq(eds[31].box, saved_e31.box));
    session_clear_dirty();

    // 14. Toggling light.state on an offset hosted portal covers both the offset
    //     sprite and the host-wall centerline cutout.
    struct map_wall w_off = map_wall_default();
    map_curve_push(&w_off.curve, make_pt(2.0, 16.0));
    map_curve_push(&w_off.curve, make_pt(10.0, 16.0));
    map_id w_off_id = session_add_wall(tall_lyr, &w_off);
    map_wall_free(&w_off);
    require(expect_ne(w_off_id, map_id_nil));

    struct map_portal p_off_s = map_portal_default();
    p_off_s.host.id = w_off_id;
    p_off_s.host.seg = (struct map_seg_pos) { .ix = 0, .t = 0.5 };
    p_off_s.host.offset = 3.0;
    p_off_s.cut.enabled = true;
    p_off_s.cut.scale = 2.0;
    map_id p_off_id = session_add_portal(tall_lyr, &p_off_s);
    map_portal_free(&p_off_s);
    require(expect_ne(p_off_id, map_id_nil));
    session_clear_dirty();

    struct map_portal p_off_next = map_portal_clone(map_portal_get_c(m, p_off_id));
    p_off_next.light.state = map_portal_open;
    expect(session_set_portals_props(
            &p_off_id, 1, &p_off_next, str_lit("Toggle Offset Portal"), 0));
    map_portal_free(&p_off_next);

    eds = session_light_edits(&elen);
    require(expect_eq(elen, 1U));
    expect_eq(eds[0].domains, session_light_dom_walls);
    struct bbox off_sprite_bb = map_entity_bounds(m, p_off_id);
    expect(bbox_contains_bbox(eds[0].box, off_sprite_bb));
    expect_le(eds[0].box.x0, 5.0);
    expect_ge(eds[0].box.x1, 7.0);
    expect_le(eds[0].box.y0, 16.0);
    expect_ge(eds[0].box.y1, off_sprite_bb.y1);
    session_clear_dirty();

    session_test_end(&log);
}
