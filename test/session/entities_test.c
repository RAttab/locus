/* entities_test.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct map_curve session_test_line_curve(struct pt a, struct pt b)
{
    struct map_curve c = {0};
    map_curve_push(&c, a);
    map_curve_push(&c, b);
    return c;
}

static struct map_path session_test_make_path(struct pt a, struct pt b, struct str uri)
{
    struct map_path p = map_path_default();
    p.curve = session_test_line_curve(a, b);
    if (uri.len) map_asset_ref_set(&p.style.asset, uri, 32, 32);
    return p;
}

static struct map_wall session_test_make_wall(struct pt a, struct pt b, struct str uri)
{
    struct map_wall w = map_wall_default();
    w.curve = session_test_line_curve(a, b);
    if (uri.len) map_asset_ref_set(&w.style.asset, uri, 32, 32);
    return w;
}

static struct map_portal session_test_make_hosted_portal(
        map_id wall_id, uint32_t seg_ix, double seg_t, struct str uri)
{
    struct map_portal p = map_portal_default();
    p.host.id = wall_id;
    p.host.seg.ix = seg_ix;
    p.host.seg.t = seg_t;
    if (uri.len) map_asset_ref_set(&p.asset, uri, 32, 32);
    return p;
}

static struct map_portal session_test_make_free_portal(struct pt pos, struct str uri)
{
    struct map_portal p = map_portal_default();
    p.pos = pos;
    if (uri.len) map_asset_ref_set(&p.asset, uri, 32, 32);
    return p;
}

static void session_test_write_png_dim(
        struct test_loc loc, struct str root, const char *rel,
        uint32_t w, uint32_t h, struct rgba fill)
{
    locus_cleanup(strbuf_free) struct strbuf full = {0};
    path_join(&full, root, make_str_cstr(rel));

    size_t slash = 0;
    for (size_t i = full.len; i > 0; --i) {
        if (full.str[i - 1] == '/') { slash = i - 1; break; }
    }
    if (slash > 0) require(dir_create_all(make_str(full.str, slash)));

    struct image img = image_new(w, h);
    for (uint32_t y = 0; y < img.h; ++y)
        for (uint32_t x = 0; x < img.w; ++x)
            *image_at(&img, x, y) = fill;

    locus_cleanup(image_buf_free) struct image_buf buf =
        image_encode(&img, (struct image_opts) { .format = image_format_png });
    image_free(&img);
    require(buf.data != nullptr && buf.len > 0);
    test_write_file(loc, strbuf_cstr(&full), buf.data, buf.len);
}

static struct assets_tex session_test_wait_canvas(struct assets_db *db, asset_id id)
{
    for (int i = 0; i < 400; ++i) {
        (void) assets_db_poll(db);
        struct assets_tex t = assets_db_tex_get(db, id);
        if (!t.pending) return t;
        sys_sleep_until(sys_now() + 2 * sys_msec);
    }
    return assets_db_tex_get(db, id);
}


// -----------------------------------------------------------------------------
// selection & auto-prune
// -----------------------------------------------------------------------------

static void t_session_selection_and_prune(void)
{
    struct session_test_log log = {0};
    session_test_begin(&log, str_nil());

    struct map *m = session_map();
    map_id lvl0 = m->active_level;
    map_id lyr0 = map_level_c(m, lvl0)->active_layer;

    struct map_path mp = session_test_make_path(make_pt(1, 1), make_pt(4, 1), str_nil());
    struct map_wall mw = session_test_make_wall(make_pt(1, 3), make_pt(5, 3), str_nil());
    map_id pid = session_add_path(lyr0, &mp);
    map_id wid = session_add_wall(lyr0, &mw);
    map_path_free(&mp);
    map_wall_free(&mw);
    require(expect_ne(pid, map_id_nil));
    require(expect_ne(wid, map_id_nil));

    map_id lvl1 = session_add_level(str_lit("Upper"), 1);
    require(expect_ne(lvl1, map_id_nil));
    map_id lyr1 = map_level_c(m, lvl1)->active_layer;
    struct map_wall mw_up = session_test_make_wall(make_pt(2, 2), make_pt(6, 2), str_nil());
    map_id wid_up = session_add_wall(lyr1, &mw_up);
    map_wall_free(&mw_up);
    require(expect_ne(wid_up, map_id_nil));

    // Switch back to lvl0 so wid_up is off-active-level.
    expect(session_set_active_level(lvl0));

    expect_eq(session_select_count(), 0U);
    expect_eq(session_select_common_kind(), map_kind_nil);
    expect(!session_is_selected(pid));

    // Empty clear emits nothing.
    session_test_log_reset(&log);
    session_select_clear();
    expect_eq(log.calls, 0U);

    // Deduplicate & ignore invalid/non-existent/off-active-level IDs.
    map_id batch[] = { map_id_nil, pid, wid_up, lyr0, pid, (map_id) 0x0500000000009999ULL, wid };
    session_test_log_reset(&log);
    session_select_set(batch, array_len(batch));
    expect_eq(log.topics, session_topic_selection);
    expect_eq(session_select_count(), 2U);
    expect(session_is_selected(pid));
    expect(session_is_selected(wid));
    expect(!session_is_selected(wid_up));
    expect_eq(session_select_ids()[0], pid);
    expect_eq(session_select_ids()[1], wid);
    expect_eq(session_select_common_kind(), map_kind_nil); // Mixed path + wall

    // Redundant set with identical selection emits nothing.
    session_test_log_reset(&log);
    map_id same_batch[] = { pid, wid, pid };
    session_select_set(same_batch, array_len(same_batch));
    expect_eq(log.calls, 0U);

    // Toggle removes wid -> uniform map_kind_path; toggle re-adds wid.
    session_test_log_reset(&log);
    session_select_toggle(wid);
    expect_eq(log.topics, session_topic_selection);
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_common_kind(), map_kind_path);

    session_select_add(pid); // Duplicate add is a no-op
    session_select_add(wid_up); // Off-level add is a no-op
    expect_eq(session_select_count(), 1U);

    session_select_toggle(wid);
    expect_eq(session_select_count(), 2U);

    // Auto-prune on session_del_entities + undo/redo.
    session_test_log_reset(&log);
    expect(session_del_entities(&wid, 1));
    expect(log.topics & session_topic_selection);
    expect_eq(session_select_count(), 1U);
    expect(session_is_selected(pid));
    expect(!session_is_selected(wid));

    // Deleting pid too clears selection; undo restores pid/wid (selection stays empty).
    expect(session_del_entities(&pid, 1));
    expect_eq(session_select_count(), 0U);
    session_undo();
    expect_eq(session_select_count(), 0U);

    // Select pid, undo its add -> pid disappears -> auto-pruned!
    session_undo(); // Restore wid
    session_select_set(&wid, 1);
    expect_eq(session_select_count(), 1U);
    expect(session_set_active_level(lvl1));
    expect_eq(session_select_count(), 0U);

    // Select wid_up on lvl1, then delete wid_up's layer or reset map -> pruned.
    session_select_add(wid_up);
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_common_kind(), map_kind_wall);
    session_test_log_reset(&log);
    session_reset_map(nullptr);
    expect(log.topics & session_topic_selection);
    expect_eq(session_select_count(), 0U);

    session_test_end(&log);
}


// -----------------------------------------------------------------------------
// prefs & live gpu cache budget propagation
// -----------------------------------------------------------------------------

static void t_session_prefs_and_budget(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_session_budget_XXXXXX");
    require(tmp.ok);

    locus_cleanup(strbuf_free) struct strbuf cfg_p = {0};
    locus_cleanup(strbuf_free) struct strbuf root_p = {0};
    path_join(&cfg_p, make_str_cstr(tmp.path), str_lit("locus.cfg"));
    path_join(&root_p, make_str_cstr(tmp.path), str_lit("assets"));
    require(dir_create_all(strbuf_str(&root_p)));

    // Two 2800x2800 RGBA+mip textures (~41.8 MB each, ~83.6 MB total):
    // both fit at 512 MiB, while shrinking to 64 MiB immediately evicts LRU tail.
    session_test_write_png_dim(
            test_loc_here(), strbuf_str(&root_p), "textures/terrain/a.png",
            2800, 2800, make_rgba(100, 110, 120, 255));
    session_test_write_png_dim(
            test_loc_here(), strbuf_str(&root_p), "textures/terrain/b.png",
            2800, 2800, make_rgba(130, 140, 150, 255));

    engine_test_init(make_rect(0, 0, 128, 128));
    struct session_test_log log = {0};
    session_init((struct session_opts) {
        .user_cfg = false,
        .cfg_path = strbuf_str(&cfg_p),
        .assets = { .no_default_root = true },
        .on_change = session_test_on_change,
        .ctx = &log,
    });

    struct assets_db *db = session_assets_db();
    require(assets_db_add_root(db, strbuf_str(&root_p), asset_kind_floor));
    require(assets_db_scan_sync(db));

    struct str rid = strbuf_str(&assets_db_cfg(db)->roots.v[0].id);
    locus_cleanup(strbuf_free) struct strbuf ua = {0};
    locus_cleanup(strbuf_free) struct strbuf ub = {0};
    strbuf_setf(&ua, "fs:%.*s/textures/terrain/a.png", str_fmt(rid));
    strbuf_setf(&ub, "fs:%.*s/textures/terrain/b.png", str_fmt(rid));
    asset_id id_a = assets_uri_id(strbuf_str(&ua));
    asset_id id_b = assets_uri_id(strbuf_str(&ub));

    require(!session_test_wait_canvas(db, id_a).pending);
    require(!session_test_wait_canvas(db, id_b).pending);
    expect(!assets_db_tex_get(db, id_a).pending);
    expect(!assets_db_tex_get(db, id_b).pending);

    struct map_prefs_cfg next_prefs = *session_prefs();
    next_prefs.highlight_tint = make_rgba(0x11, 0x22, 0x33, 0x44);
    next_prefs.gpu_cache_mb = 64;
    expect(session_apply_prefs((struct session_prefs_update) {
        .presets = session_presets(),
        .default_layers = session_default_layers(),
        .prefs = &next_prefs,
    }));
    expect(rgba_eq(session_highlight_tint(), next_prefs.highlight_tint));
    expect_eq(session_gpu_cache_mb(), 64U);

    // Budget shrink to 64 MiB must have evicted LRU tail `id_a` immediately while keeping `id_b`.
    expect(assets_db_tex_get(db, id_a).pending);
    expect(!assets_db_tex_get(db, id_b).pending);
    require(!session_test_wait_canvas(db, id_a).pending); // Drain async job before teardown

    session_close();
    engine_test_close();
}


// -----------------------------------------------------------------------------
// entity undo/redo, curve remap, move, layer, cascade delete & del_layer
// -----------------------------------------------------------------------------

static void t_session_entity_undo_and_cascade(void)
{
    struct session_test_log log = {0};
    session_test_begin(&log, str_nil());

    struct map *m = session_map();
    map_id lvl0 = m->active_level;
    const struct map_level *lvl = map_level_c(m, lvl0);
    map_id lyr0 = lvl->layers.v[0].id;
    map_id lyr1 = lvl->layers.v[1].id;

    // 1. Add path, wall, hosted portal, and freestanding portal + undo/redo preserving IDs.
    struct map_path p_src = session_test_make_path(make_pt(1, 1), make_pt(6, 1), str_lit("fs:d/p.png"));
    struct map_wall w_src = session_test_make_wall(make_pt(2, 4), make_pt(10, 4), str_lit("fs:d/w.png"));
    map_id pid = session_add_path(lyr0, &p_src);
    map_id wid = session_add_wall(lyr0, &w_src);
    map_path_free(&p_src);
    map_wall_free(&w_src);
    require(expect_ne(pid, map_id_nil));
    require(expect_ne(wid, map_id_nil));

    struct map_portal hp_src = session_test_make_hosted_portal(wid, 0, 0.5, str_lit("fs:d/d.png"));
    struct map_portal fp_src = session_test_make_free_portal(make_pt(8, 8), str_lit("fs:d/d2.png"));
    map_id hpid = session_add_portal(lyr1, &hp_src); // Synced to host wall's layer lyr0
    map_id fpid = session_add_portal(lyr0, &fp_src);
    map_portal_free(&hp_src);
    map_portal_free(&fp_src);
    require(expect_ne(hpid, map_id_nil));
    require(expect_ne(fpid, map_id_nil));
    expect_eq(map_portal_get_c(m, hpid)->layer_id, lyr0);

    session_undo();
    expect_null(map_portal_get_c(m, fpid));
    session_redo();
    expect_not_null(map_portal_get_c(m, fpid));

    // 2. Curve edit coalescing + vertex insert/delete remapping hosted portal cleanly.
    size_t h_c0 = hist_count(session_hist());
    struct map_curve c1 = session_test_line_curve(make_pt(2, 4), make_pt(12, 4));
    struct map_curve c2 = session_test_line_curve(make_pt(2, 4), make_pt(14, 4));
    expect(session_set_entity_curve(wid, &c1, str_lit("Move Node"), 701));
    expect(session_set_entity_curve(wid, &c2, str_lit("Move Node"), 701));
    map_curve_free(&c1);
    map_curve_free(&c2);
    expect_eq(hist_count(session_hist()), h_c0 + 1U);
    expect_near(map_wall_get_c(m, wid)->curve.pts.v[1].pos.x, 14.0, 1e-9);

    session_undo();
    expect_near(map_wall_get_c(m, wid)->curve.pts.v[1].pos.x, 10.0, 1e-9);
    session_redo();
    expect_near(map_wall_get_c(m, wid)->curve.pts.v[1].pos.x, 14.0, 1e-9);

    // Insert vertex at (0, 0.25): portal at (0, 0.5) remaps to seg_ix=1, seg_t=1/3!
    size_t new_vix = 0;
    expect(session_curve_insert_vert(wid, 0, 0.25, &new_vix));
    expect_eq(new_vix, 1U);
    expect_eq(map_wall_get_c(m, wid)->curve.pts.len, 3U);
    expect_eq(map_portal_get_c(m, hpid)->host.seg.ix, 1U);
    expect_near(map_portal_get_c(m, hpid)->host.seg.t, 1.0 / 3.0, 1e-9);

    session_undo();
    expect_eq(map_wall_get_c(m, wid)->curve.pts.len, 2U);
    expect_eq(map_portal_get_c(m, hpid)->host.seg.ix, 0U);
    expect_near(map_portal_get_c(m, hpid)->host.seg.t, 0.5, 1e-9);
    session_redo();
    expect_eq(map_portal_get_c(m, hpid)->host.seg.ix, 1U);

    // Delete middle vertex: portal remaps back to seg 0 at exact world midpoint.
    expect(session_curve_del_vert(wid, 1));
    expect_eq(map_wall_get_c(m, wid)->curve.pts.len, 2U);
    expect_eq(map_portal_get_c(m, hpid)->host.seg.ix, 0U);
    expect_near(map_portal_get_c(m, hpid)->host.seg.t, 0.5, 1e-9);
    session_undo();
    expect_eq(map_wall_get_c(m, wid)->curve.pts.len, 3U);
    expect_eq(map_portal_get_c(m, hpid)->host.seg.ix, 1U);
    expect_near(map_portal_get_c(m, hpid)->host.seg.t, 1.0 / 3.0, 1e-9);
    session_undo(); // Back to 2-vert wall with (0, 0.5)

    // 3. Batch props preserve untouched fields + portal slide/re-anchor.
    struct map_wall w_vals[1] = { map_wall_clone(map_wall_get_c(m, wid)) };
    w_vals[0].style.scale = 1.75;
    w_vals[0].style.light.mode = map_wall_light_translucent;
    expect(session_set_walls_props(&wid, 1, w_vals, str_lit("Wall Props"), 0));
    map_wall_free(&w_vals[0]);
    expect_near(map_wall_get_c(m, wid)->style.scale, 1.75, 1e-9);
    expect_eq(map_wall_get_c(m, wid)->style.light.mode, map_wall_light_translucent);
    expect_str_eq(strbuf_cstr(&map_wall_get_c(m, wid)->style.asset.uri), "fs:d/w.png");

    // Re-anchor freestanding fpid onto wid in batch props, then undo back to freestanding.
    struct map_portal p_vals[1] = { map_portal_clone(map_portal_get_c(m, fpid)) };
    p_vals[0].host.id = wid;
    p_vals[0].host.seg.ix = 0;
    p_vals[0].host.seg.t = 0.8;
    expect(session_set_portals_props(&fpid, 1, p_vals, str_lit("Snap Portal"), 0));
    map_portal_free(&p_vals[0]);
    expect_eq(map_portal_get_c(m, fpid)->host.id, wid);
    expect(map_validate(m));
    session_undo();
    expect_eq(map_portal_get_c(m, fpid)->host.id, map_id_nil);
    expect(map_validate(m));

    // 4. Move entities: no double-move of hosted portal, solo hosted portal ignored, bit-exact coalesced undo.
    struct pt w0_a = map_wall_get_c(m, wid)->curve.pts.v[0].pos;
    struct pt fp0 = map_portal_get_c(m, fpid)->pos;
    size_t h_m0 = hist_count(session_hist());
    expect(session_move_entities(&hpid, 1, 5.0, 5.0, 0)); // Solo hosted portal -> no-op
    expect_eq(hist_count(session_hist()), h_m0);

    map_id move_ids[] = { wid, hpid, pid, fpid, wid };
    expect(session_move_entities(move_ids, array_len(move_ids), 1.25, -0.5, 901));
    expect(session_move_entities(move_ids, array_len(move_ids), 0.75, 1.5, 901));
    expect_eq(hist_count(session_hist()), h_m0 + 1U);
    expect_near(map_wall_get_c(m, wid)->curve.pts.v[0].pos.x, w0_a.x + 2.0, 1e-9);
    expect_near(map_portal_get_c(m, fpid)->pos.x, fp0.x + 2.0, 1e-9);
    expect_near(map_portal_get_c(m, hpid)->host.seg.t, 0.5, 1e-9);

    session_undo();
    expect_eq(map_wall_get_c(m, wid)->curve.pts.v[0].pos.x, w0_a.x);
    expect_eq(map_wall_get_c(m, wid)->curve.pts.v[0].pos.y, w0_a.y);
    expect_eq(map_portal_get_c(m, fpid)->pos.x, fp0.x);

    // 5. Reassign layer cascades hosted portals automatically.
    expect(session_set_entities_layer(move_ids, array_len(move_ids), lyr1));
    expect_eq(map_entity_layer_id(m, wid), lyr1);
    expect_eq(map_entity_layer_id(m, hpid), lyr1);
    expect_eq(map_entity_layer_id(m, pid), lyr1);
    expect_eq(map_entity_layer_id(m, fpid), lyr1);
    session_undo();
    expect_eq(map_entity_layer_id(m, wid), lyr0);
    expect_eq(map_entity_layer_id(m, hpid), lyr0);

    // 6. Cascade delete wall -> deletes anchored hpid automatically; undo restores wall before portal.
    map_id del_ids[] = { wid, pid };
    expect(session_del_entities(del_ids, array_len(del_ids)));
    expect_null(map_wall_get_c(m, wid));
    expect_null(map_portal_get_c(m, hpid));
    expect_null(map_path_get_c(m, pid));
    expect_not_null(map_portal_get_c(m, fpid));
    expect(map_validate(m));

    session_undo();
    expect_not_null(map_wall_get_c(m, wid));
    expect_not_null(map_portal_get_c(m, hpid));
    expect_not_null(map_path_get_c(m, pid));
    expect(map_validate(m));

    // 7. session_del_layer() on non-empty layer snapshots entities and restores them cleanly on undo.
    size_t orig_items = map_layer_c(m, lyr0, nullptr)->items.len;
    expect_gt(orig_items, 0U);
    expect(session_del_layer(lyr0));
    expect_null(map_layer_c(m, lyr0, nullptr));
    expect_null(map_wall_get_c(m, wid));
    expect_null(map_portal_get_c(m, hpid));
    expect(map_validate(m));

    session_undo();
    expect_not_null(map_layer_c(m, lyr0, nullptr));
    expect_eq(map_layer_c(m, lyr0, nullptr)->items.len, orig_items);
    expect_not_null(map_wall_get_c(m, wid));
    expect_not_null(map_portal_get_c(m, hpid));
    expect_not_null(map_path_get_c(m, pid));
    expect_not_null(map_portal_get_c(m, fpid));
    expect(map_validate(m));

    session_test_end(&log);
}


// -----------------------------------------------------------------------------
// generalized entity pick & wall_end resolution
// -----------------------------------------------------------------------------

static void t_session_entity_pick(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_session_ent_pick_XXXXXX");
    require(tmp.ok);

    locus_cleanup(strbuf_free) struct strbuf cfg_p = {0};
    locus_cleanup(strbuf_free) struct strbuf cache_p = {0};
    locus_cleanup(strbuf_free) struct strbuf root_p = {0};
    path_join(&cfg_p, make_str_cstr(tmp.path), str_lit("assets.cfg"));
    path_join(&cache_p, make_str_cstr(tmp.path), str_lit("cache"));
    path_join(&root_p, make_str_cstr(tmp.path), str_lit("assets"));
    require(dir_create_all(strbuf_str(&cache_p)));
    require(dir_create_all(strbuf_str(&root_p)));

    session_test_write_png(test_loc_here(), strbuf_str(&root_p),
            "textures/walls/brick_wall.png", make_rgba(180, 90, 80, 255));
    session_test_write_png(test_loc_here(), strbuf_str(&root_p),
            "textures/walls/brick_wall_end.png", make_rgba(190, 100, 90, 255));
    session_test_write_png(test_loc_here(), strbuf_str(&root_p),
            "textures/walls/plain_wall.png", make_rgba(120, 120, 120, 255));

    asset_id id_brick = assets_uri_id(str_lit("fs:default/textures/walls/brick_wall.png"));
    asset_id id_brick_end = assets_uri_id(str_lit("fs:default/textures/walls/brick_wall_end.png"));
    asset_id id_plain = assets_uri_id(str_lit("fs:default/textures/walls/plain_wall.png"));

    struct session_test_log log = {0};
    session_test_begin(&log, str_nil());
    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = strbuf_str(&cfg_p),
        .cache_dir = strbuf_str(&cache_p),
        .default_root = strbuf_str(&root_p),
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));
    session_set_assets_db(db);

    // Helper session_resolve_wall_end resolves linked wall_end cleanly.
    struct map_asset_ref cap_ref = {0};
    expect(session_resolve_wall_end(id_brick, &cap_ref));
    expect_eq(cap_ref.asset_id, id_brick_end);
    expect(!session_resolve_wall_end(id_plain, &cap_ref));
    expect_eq(cap_ref.asset_id, 0ULL);
    map_asset_ref_free(&cap_ref);

    struct map *m = session_map();
    map_id lyr0 = map_active_level_c(m)->active_layer;
    struct map_wall wa = session_test_make_wall(
            make_pt(1, 1), make_pt(4, 1), str_lit("fs:default/textures/walls/plain_wall.png"));
    struct map_wall wb = session_test_make_wall(make_pt(1, 3), make_pt(4, 3), str_nil());
    struct map_path pa = session_test_make_path(make_pt(1, 5), make_pt(4, 5), str_nil());
    map_id wid_a = session_add_wall(lyr0, &wa);
    map_id wid_b = session_add_wall(lyr0, &wb);
    map_id pid_a = session_add_path(lyr0, &pa);
    map_wall_free(&wa);
    map_wall_free(&wb);
    map_path_free(&pa);

    // Validation failures: empty, wrong kind, mixed kinds.
    map_id mixed[] = { wid_a, pid_a };
    expect(!session_pick_begin_entities(nullptr, 0, asset_kind_wall));
    expect(!session_pick_begin_entities(&wid_a, 1, asset_kind_floor));
    expect(!session_pick_begin_entities(&wid_a, 1, asset_kind_path));
    expect(!session_pick_begin_entities(mixed, 2, asset_kind_wall));

    // Begin on single wall -> label "Wall", initial asset = id_plain.
    expect(session_pick_begin_entities(&wid_a, 1, asset_kind_wall));
    expect_eq(session_pick_kind(), session_pick_entity);
    expect_str_eq(session_pick_target_label().str, "Wall");
    expect(session_picking_entity(wid_a));
    expect(!session_picking_entity(wid_b));
    expect(session_pick_can_apply());
    session_pick_cancel();

    // Begin on 2 walls with mixed assets -> label "2 Walls", has_asset = false until preview.
    map_id walls[] = { wid_a, wid_b };
    size_t h0 = hist_count(session_hist());
    session_set_tool(session_tool_select);
    session_test_log_reset(&log);
    expect(session_pick_begin_entities(walls, 2, asset_kind_wall));
    expect_str_eq(session_pick_target_label().str, "2 Walls");
    expect_eq(session_assets_ctx(), session_assets_ctx_wall);
    expect(!session_pick_can_apply());
    expect(!session_pick_apply());
    expect_eq(log.topics, session_topic_pick | session_topic_assets);

    // Preview updates draft without mutating map or hist_tree.
    expect(session_pick_preview_asset(id_brick));
    expect(session_pick_can_apply());
    struct map_asset_ref prev_ref = {0};
    expect(session_pick_entity_asset(wid_a, &prev_ref));
    expect_eq(prev_ref.asset_id, id_brick);
    expect(session_pick_entity_asset(wid_b, &prev_ref));
    expect_eq(prev_ref.asset_id, id_brick);
    expect(!session_pick_entity_asset(pid_a, &prev_ref));
    map_asset_ref_free(&prev_ref);
    expect_eq(hist_count(session_hist()), h0);
    expect_str_eq(strbuf_cstr(&map_wall_get_c(m, wid_b)->style.asset.uri), "");

    // Apply commits across BOTH walls in 1 atomic undo step + resolves wall_end companion!
    session_test_log_reset(&log);
    expect(session_pick_apply());
    expect(!session_pick_active());
    expect_eq(session_assets_ctx(), session_assets_ctx_nil);
    expect_eq(hist_count(session_hist()), h0 + 1U);
    expect_eq(log.topics,
            session_topic_pick | session_topic_assets
            | session_topic_entities | session_topic_history);
    expect_eq(map_wall_get_c(m, wid_a)->style.asset.asset_id, id_brick);
    expect_eq(map_wall_get_c(m, wid_a)->style.end_cap.asset.asset_id, id_brick_end);
    expect_eq(map_wall_get_c(m, wid_b)->style.asset.asset_id, id_brick);
    expect_eq(map_wall_get_c(m, wid_b)->style.end_cap.asset.asset_id, id_brick_end);

    // Switching to plain_wall clears stale end_cap; undo restores brick + brick_end.
    expect(session_pick_begin_entities(walls, 2, asset_kind_wall));
    expect(session_pick_preview_asset(id_plain));
    expect(session_pick_apply());
    expect_eq(map_wall_get_c(m, wid_a)->style.asset.asset_id, id_plain);
    expect_eq(map_wall_get_c(m, wid_a)->style.end_cap.asset.asset_id, 0ULL);
    session_undo();
    expect_eq(map_wall_get_c(m, wid_a)->style.asset.asset_id, id_brick);
    expect_eq(map_wall_get_c(m, wid_a)->style.end_cap.asset.asset_id, id_brick_end);

    // Applying without changing a wall's base URI preserves its existing/custom end_cap.asset
    // even when the wall pack is missing from assets_db.
    struct map_wall wc = session_test_make_wall(
            make_pt(1, 7), make_pt(4, 7), str_lit("fs:missing/wall.png"));
    map_asset_ref_set(&wc.style.end_cap.asset, str_lit("fs:missing/custom_cap.png"), 64, 32);
    map_id wid_c = session_add_wall(lyr0, &wc);
    map_wall_free(&wc);
    size_t h_keep = hist_count(session_hist());
    expect(session_pick_begin_entities(&wid_c, 1, asset_kind_wall));
    expect(session_pick_apply());
    expect(!session_pick_active());
    expect_eq(hist_count(session_hist()), h_keep);
    const struct map_wall *wc_after = map_wall_get_c(m, wid_c);
    require_not_null(wc_after);
    expect_str_eq(strbuf_cstr(&wc_after->style.asset.uri), "fs:missing/wall.png");
    expect_str_eq(strbuf_cstr(&wc_after->style.end_cap.asset.uri), "fs:missing/custom_cap.png");
    expect_eq(wc_after->style.end_cap.asset.w, 64U);
    expect_eq(wc_after->style.end_cap.asset.h, 32U);

    // Auto-cancel when target entity disappears (del_entities) or tool changes.
    expect(session_pick_begin_entities(&wid_a, 1, asset_kind_wall));
    expect(session_pick_active());
    expect(session_del_entities(&wid_a, 1));
    expect(!session_pick_active());

    expect(session_pick_begin_entities(&wid_b, 1, asset_kind_wall));
    expect(session_pick_active());
    session_set_tool(session_tool_path);
    expect(!session_pick_active());

    session_test_end(&log);
}

static void t_session_curve_coalesce_portal_remap(void)
{
    struct session_test_log log = {0};
    session_test_begin(&log, str_nil());

    struct map *m = session_map();
    map_id lyr0 = map_active_level_c(m)->active_layer;

    struct map_wall w_src = map_wall_default();
    map_curve_push(&w_src.curve, make_pt(0.0, 0.0));
    map_curve_push(&w_src.curve, make_pt(4.0, 0.0));
    map_curve_push(&w_src.curve, make_pt(8.0, 0.0));
    map_curve_push(&w_src.curve, make_pt(12.0, 0.0));
    map_id wid = session_add_wall(lyr0, &w_src);
    map_wall_free(&w_src);
    require(expect_ne(wid, map_id_nil));

    struct map_portal hp_src = session_test_make_hosted_portal(wid, 2, 0.5, str_nil());
    map_id hpid = session_add_portal(lyr0, &hp_src);
    map_portal_free(&hp_src);
    require(expect_ne(hpid, map_id_nil));

    // Sequence A: coalesced shrink (remaps OOB portal) then non-shrinking edit -> undo -> redo.
    session_coalesce_break();
    size_t h0 = hist_count(session_hist());
    {
        struct map_curve c_shrink = {0};
        map_curve_push(&c_shrink, make_pt(0.0, 0.0));
        map_curve_push(&c_shrink, make_pt(4.0, 0.0));
        map_curve_push(&c_shrink, make_pt(8.0, 0.0));
        expect(session_set_entity_curve(wid, &c_shrink, str_lit("Shrink"), 801));
        map_curve_free(&c_shrink);

        struct map_curve c_edit = {0};
        map_curve_push(&c_edit, make_pt(0.0, 0.0));
        map_curve_push(&c_edit, make_pt(4.0, 0.0));
        map_curve_push(&c_edit, make_pt(9.0, 0.0));
        expect(session_set_entity_curve(wid, &c_edit, str_lit("Edit"), 801));
        map_curve_free(&c_edit);
    }
    expect_eq(hist_count(session_hist()), h0 + 1U);
    expect_eq(map_portal_get_c(m, hpid)->host.seg.ix, 1U);
    expect(map_validate(m));

    session_undo();
    expect_eq(map_wall_get_c(m, wid)->curve.pts.len, 4U);
    expect_eq(map_portal_get_c(m, hpid)->host.seg.ix, 2U);
    expect_near(map_portal_get_c(m, hpid)->host.seg.t, 0.5, 1e-9);
    expect(map_validate(m));

    session_redo();
    expect_eq(map_wall_get_c(m, wid)->curve.pts.len, 3U);
    expect_eq(map_portal_get_c(m, hpid)->host.seg.ix, 1U);
    expect_near(map_portal_get_c(m, hpid)->host.seg.t, 1.0, 1e-9);
    expect(map_validate(m));

    session_undo(); // Restore 4-pt wall with portal at (2, 0.5)
    expect_eq(map_portal_get_c(m, hpid)->host.seg.ix, 2U);
    expect_near(map_portal_get_c(m, hpid)->host.seg.t, 0.5, 1e-9);

    // Sequence B: coalesced non-shrinking edit then shrink -> undo restores portal seg_ix.
    session_coalesce_break();
    h0 = hist_count(session_hist());
    {
        struct map_curve c_edit = {0};
        map_curve_push(&c_edit, make_pt(0.0, 0.0));
        map_curve_push(&c_edit, make_pt(4.0, 0.0));
        map_curve_push(&c_edit, make_pt(8.0, 0.0));
        map_curve_push(&c_edit, make_pt(14.0, 0.0));
        expect(session_set_entity_curve(wid, &c_edit, str_lit("Edit"), 802));
        map_curve_free(&c_edit);

        struct map_curve c_shrink = {0};
        map_curve_push(&c_shrink, make_pt(0.0, 0.0));
        map_curve_push(&c_shrink, make_pt(4.0, 0.0));
        map_curve_push(&c_shrink, make_pt(8.0, 0.0));
        expect(session_set_entity_curve(wid, &c_shrink, str_lit("Shrink"), 802));
        map_curve_free(&c_shrink);
    }
    expect_eq(hist_count(session_hist()), h0 + 1U);
    expect_eq(map_portal_get_c(m, hpid)->host.seg.ix, 1U);
    expect(map_validate(m));

    session_undo();
    expect_eq(map_wall_get_c(m, wid)->curve.pts.len, 4U);
    expect_eq(map_portal_get_c(m, hpid)->host.seg.ix, 2U);
    expect_near(map_portal_get_c(m, hpid)->host.seg.t, 0.5, 1e-9);
    expect(map_validate(m));

    session_redo();
    expect_eq(map_wall_get_c(m, wid)->curve.pts.len, 3U);
    expect_eq(map_portal_get_c(m, hpid)->host.seg.ix, 1U);
    expect_near(map_portal_get_c(m, hpid)->host.seg.t, 1.0, 1e-9);
    expect(map_validate(m));

    // Negative check: map_id_nil must abort cleanly without hitting htable's assert(key).
    const map_id bad_ids[2] = { wid, map_id_nil };
    expect(!session_set_walls_curve_flags(bad_ids, 2, true, true, false, false, str_lit("Nil")));
    expect(!map_wall_get_c(m, wid)->curve.closed);
    expect(map_validate(m));

    // Regression: session_move_entities rejects freestanding portal bounds overflow and
    // mixed batches where one entity's map_curve_shift overflows atomically.
    {
        struct map_portal fp = map_portal_default();
        fp.pos = make_pt(1e307, 0.0);
        map_id fpid = session_add_portal(lyr0, &fp);
        map_portal_free(&fp);
        require(expect_ne(fpid, map_id_nil));
        expect(!session_move_entities(&fpid, 1, 1.75e308, 0.0, 0));
        expect_near(map_portal_get_c(m, fpid)->pos.x, 1e307, 1e300);

        struct map_path hp = map_path_default();
        map_curve_push(&hp.curve, make_pt(1e307, 0.0));
        map_curve_push(&hp.curve, make_pt(1e307, 1.0));
        map_id hpid2 = session_add_path(lyr0, &hp);
        map_path_free(&hp);
        require(expect_ne(hpid2, map_id_nil));

        double wid_x0 = map_wall_get_c(m, wid)->curve.pts.v[0].pos.x;
        const map_id mix_ids[2] = { wid, hpid2 };
        expect(!session_move_entities(mix_ids, 2, 1.75e308, 0.0, 0));
        expect_near(map_wall_get_c(m, wid)->curve.pts.v[0].pos.x, wid_x0, 1e-9);
        expect_near(map_path_get_c(m, hpid2)->curve.pts.v[0].pos.x, 1e307, 1e300);
        expect(map_validate(m));
    }

    session_test_end(&log);
}


// -----------------------------------------------------------------------------
// portal object compatibility & allowed asset-kind masks
// -----------------------------------------------------------------------------

static void t_session_portal_object_and_kind_mask(void)
{
    expect_eq(session_asset_kind_mask(asset_kind_nil), 0U);
    expect_eq(session_asset_kind_mask(asset_kind_portal),
            asset_kind_bit(asset_kind_portal) | asset_kind_bit(asset_kind_object));
    expect_eq(session_asset_kind_mask(asset_kind_object), asset_kind_bit(asset_kind_object));
    expect_eq(session_asset_kind_mask(asset_kind_wall), asset_kind_bit(asset_kind_wall));
    expect_eq(session_asset_kind_mask(asset_kind_floor), asset_kind_bit(asset_kind_floor));
    expect_eq(session_asset_kind_mask(asset_kind_path), asset_kind_bit(asset_kind_path));
    expect_eq(session_asset_kind_mask(asset_kind_light), asset_kind_bit(asset_kind_light));
    expect_eq(session_asset_kind_mask(asset_kind_prefab), asset_kind_bit(asset_kind_prefab));

    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_session_portal_obj_XXXXXX");
    require(tmp.ok);

    locus_cleanup(strbuf_free) struct strbuf cfg_p = {0};
    locus_cleanup(strbuf_free) struct strbuf cache_p = {0};
    locus_cleanup(strbuf_free) struct strbuf root_p = {0};
    path_join(&cfg_p, make_str_cstr(tmp.path), str_lit("assets.cfg"));
    path_join(&cache_p, make_str_cstr(tmp.path), str_lit("cache"));
    path_join(&root_p, make_str_cstr(tmp.path), str_lit("assets"));
    require(dir_create_all(strbuf_str(&cache_p)));
    require(dir_create_all(strbuf_str(&root_p)));

    session_test_write_png(test_loc_here(), strbuf_str(&root_p),
            "textures/portals/oak_door.png", make_rgba(140, 90, 50, 255));
    session_test_write_png(test_loc_here(), strbuf_str(&root_p),
            "textures/objects/archway.png", make_rgba(170, 170, 180, 255));
    session_test_write_png(test_loc_here(), strbuf_str(&root_p),
            "textures/walls/stone_wall.png", make_rgba(110, 110, 120, 255));
    session_test_write_png(test_loc_here(), strbuf_str(&root_p),
            "textures/terrain/cobble.png", make_rgba(90, 95, 100, 255));

    asset_id id_door = assets_uri_id(str_lit("fs:default/textures/portals/oak_door.png"));
    asset_id id_arch = assets_uri_id(str_lit("fs:default/textures/objects/archway.png"));
    asset_id id_wall = assets_uri_id(str_lit("fs:default/textures/walls/stone_wall.png"));
    asset_id id_floor = assets_uri_id(str_lit("fs:default/textures/terrain/cobble.png"));

    struct session_test_log log = {0};
    session_test_begin(&log, str_nil());
    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = strbuf_str(&cfg_p),
        .cache_dir = strbuf_str(&cache_p),
        .default_root = strbuf_str(&root_p),
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));
    session_set_assets_db(db);

    // Non-pick context masks.
    session_set_assets_ctx(session_assets_ctx_nil, asset_kind_nil);
    expect_eq(session_assets_allowed_kinds(), 0U);
    session_set_assets_ctx(session_assets_ctx_object, asset_kind_object);
    expect_eq(session_assets_allowed_kinds(),
            asset_kind_bit(asset_kind_object) | asset_kind_bit(asset_kind_prefab));
    session_set_assets_ctx(session_assets_ctx_portal, asset_kind_portal);
    expect_eq(session_assets_allowed_kinds(),
            asset_kind_bit(asset_kind_portal) | asset_kind_bit(asset_kind_object));
    session_set_assets_ctx(session_assets_ctx_wall, asset_kind_wall);
    expect_eq(session_assets_allowed_kinds(), asset_kind_bit(asset_kind_wall));
    session_set_assets_ctx(session_assets_ctx_path, asset_kind_path);
    expect_eq(session_assets_allowed_kinds(), asset_kind_bit(asset_kind_path));
    session_set_assets_ctx(session_assets_ctx_brush, asset_kind_floor);
    expect_eq(session_assets_allowed_kinds(), asset_kind_bit(asset_kind_floor));
    session_set_assets_ctx(session_assets_ctx_area, asset_kind_floor);
    expect_eq(session_assets_allowed_kinds(), asset_kind_bit(asset_kind_floor));
    session_set_assets_ctx(session_assets_ctx_level_bg, asset_kind_floor);
    expect_eq(session_assets_allowed_kinds(), asset_kind_bit(asset_kind_floor));
    session_set_assets_ctx(session_assets_ctx_light, asset_kind_light);
    expect_eq(session_assets_allowed_kinds(), asset_kind_bit(asset_kind_light));

    struct map *m = session_map();
    map_id lvl0 = m->active_level;
    map_id lyr0 = map_level_c(m, lvl0)->active_layer;

    // Level background pick accepts floors only and rejects objects/walls.
    require(session_pick_begin_level_bg(lvl0));
    expect_eq(session_assets_allowed_kinds(), asset_kind_bit(asset_kind_floor));
    expect(!session_pick_preview_asset(id_arch));
    expect(!session_pick_preview_asset(id_wall));
    expect(session_pick_preview_asset(id_floor));
    session_pick_cancel();

    // Portal entity pick allows both portal and object assets, rejects wall/floor, and applies cleanly.
    struct map_portal p = session_test_make_free_portal(
            make_pt(4, 4), str_lit("fs:default/textures/portals/oak_door.png"));
    map_id pid = session_add_portal(lyr0, &p);
    map_portal_free(&p);
    require(expect_ne(pid, map_id_nil));

    require(session_pick_begin_entities(&pid, 1, asset_kind_portal));
    expect_eq(session_assets_allowed_kinds(),
            asset_kind_bit(asset_kind_portal) | asset_kind_bit(asset_kind_object));
    expect(!session_pick_preview_asset(id_wall));
    expect(!session_pick_preview_asset(id_floor));
    expect(session_pick_preview_asset(id_door));
    expect(session_pick_preview_asset(id_arch));
    expect(session_pick_apply());
    expect_eq(map_portal_get_c(m, pid)->asset.asset_id, id_arch);
    expect(str_eq(strbuf_str(&map_portal_get_c(m, pid)->asset.uri),
            str_lit("fs:default/textures/objects/archway.png")));

    session_undo();
    require_not_null(map_portal_get_c(m, pid));
    expect_eq(map_portal_get_c(m, pid)->asset.asset_id, id_door);
    session_redo();
    require_not_null(map_portal_get_c(m, pid));
    expect_eq(map_portal_get_c(m, pid)->asset.asset_id, id_arch);

    // Object entity pick allows objects only (rejects portals).
    struct map_object obj = map_object_default();
    obj.pos = make_pt(6, 6);
    map_id oid = session_add_object(lyr0, &obj);
    map_object_free(&obj);
    require(expect_ne(oid, map_id_nil));
    require(session_pick_begin_entities(&oid, 1, asset_kind_object));
    expect_eq(session_assets_allowed_kinds(), asset_kind_bit(asset_kind_object));
    expect(!session_pick_preview_asset(id_door));
    expect(session_pick_preview_asset(id_arch));
    session_pick_cancel();

    // Stamp set pick narrows Object context to objects only and accepts objects via toggle.
    session_set_tool(session_tool_object);
    session_set_assets_ctx(session_assets_ctx_object, asset_kind_object);
    expect_eq(session_assets_allowed_kinds(),
            asset_kind_bit(asset_kind_object) | asset_kind_bit(asset_kind_prefab));
    require(session_pick_begin_stamp_set());
    expect_eq(session_assets_allowed_kinds(), asset_kind_bit(asset_kind_object));
    expect(!session_pick_toggle_asset(id_door));
    expect(session_pick_toggle_asset(id_arch));
    session_pick_cancel();
    expect_eq(session_assets_allowed_kinds(),
            asset_kind_bit(asset_kind_object) | asset_kind_bit(asset_kind_prefab));

    session_test_end(&log);
}
