/* brushes_test.c
   Rémi Attab (remi.attab@gmail.com), 28 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct map_brush brushes_test_make(struct str name, struct str uri, int32_t ox, int32_t oy)
{
    struct map_brush b = map_brush_default();
    if (name.len) strbuf_set(&b.name, name);
    if (uri.len) map_asset_ref_set(&b.asset, uri, 256, 256);
    b.origin.x = ox;
    b.origin.y = oy;
    return b;
}

static struct map_brush_dab brushes_test_dab(enum map_brush_mode mode, double radius, double strength)
{
    return (struct map_brush_dab) {
        .mode = mode,
        .radius = radius,
        .softness = 0.5,
        .strength = strength,
        .noise = 0.0,
    };
}


// -----------------------------------------------------------------------------
// tests: add brush & props coalescing
// -----------------------------------------------------------------------------

static void t_session_brushes_add_and_props(void)
{
    struct session_test_log log = {0};
    session_test_begin(&log, str_nil());

    struct map *m = session_map();
    const struct map_level *lvl = map_active_level_c(m);
    map_id lyr0 = lvl->layers.v[0].id;

    // Invalid add cases
    locus_cleanup(map_brush_free) struct map_brush bad = brushes_test_make(str_lit("Bad"), str_nil(), 0, 0);
    bad.scale = 0.0;
    expect_eq(session_add_brush(lyr0, &bad), map_id_nil);
    bad.scale = 1.0;
    expect_eq(session_add_brush(map_id_nil, &bad), map_id_nil);

    // Add empty brush + undo/redo
    locus_cleanup(map_brush_free) struct map_brush b0_src =
        brushes_test_make(str_lit("Moss"), str_lit("fs:d/moss.png"), 1, 2);
    session_test_log_reset(&log);
    map_id b0 = session_add_brush(lyr0, &b0_src);
    require(expect_ne(b0, map_id_nil));
    expect_eq(log.topics, session_topic_entities | session_topic_history);
    expect(map_validate(m));
    expect(map_brush_eq(map_brush_get_c(m, b0), &b0_src));

    // Add pre-populated brush + undo/redo
    locus_cleanup(map_brush_free) struct map_brush b1_src =
        brushes_test_make(str_lit("Dirt"), str_lit("fs:d/dirt.png"), 0, 0);
    struct map_brush_dab paint_dab = brushes_test_dab(map_brush_paint, 0.5, 1.0);
    require(map_brush_dab_apply(&b1_src, nullptr, make_pt(1.0, 1.0), &paint_dab));
    map_id b1 = session_add_brush(lyr0, &b1_src);
    require(expect_ne(b1, map_id_nil));
    expect(map_validate(m));
    expect(map_brush_eq(map_brush_get_c(m, b1), &b1_src));

    session_undo();
    expect_null(map_brush_get_c(m, b1));
    expect_not_null(map_brush_get_c(m, b0));
    expect(map_validate(m));

    session_undo();
    expect_null(map_brush_get_c(m, b0));
    expect(map_validate(m));

    session_redo();
    expect_not_null(map_brush_get_c(m, b0));
    expect(map_brush_eq(map_brush_get_c(m, b0), &b0_src));

    session_redo();
    expect_not_null(map_brush_get_c(m, b1));
    expect(map_brush_eq(map_brush_get_c(m, b1), &b1_src));
    expect(map_validate(m));

    // Props coalescing + multi-select batch update
    size_t h0 = hist_count(session_hist());
    uint64_t ckey = hist_ckey(session_ckey_ns_brush, 1U);
    struct session_brush_props p = {
        .scale = 1.5,
        .angle = 0.25,
        .tint = make_rgba(200, 210, 220, 255),
    };
    expect(session_set_brushes_props(
            &b0, 1, session_brush_prop_scale | session_brush_prop_tint,
            &p, ckey, str_lit("Brush Scale")));
    p.scale = 2.25;
    expect(session_set_brushes_props(
            &b0, 1, session_brush_prop_scale,
            &p, ckey, str_lit("Brush Scale")));
    expect_eq(hist_count(session_hist()), h0 + 1U);
    expect_near(map_brush_get_c(m, b0)->scale, 2.25, 1e-9);
    expect(rgba_eq(map_brush_get_c(m, b0)->tint, p.tint));
    expect_near(map_brush_get_c(m, b0)->angle, 0.0, 1e-9); // Unmasked untouched

    // No-op props edit pushes nothing
    expect(session_set_brushes_props(
            &b0, 1, session_brush_prop_scale, &p, ckey, str_lit("Brush Scale")));
    expect_eq(hist_count(session_hist()), h0 + 1U);

    // Invalid props rejected without mutating
    p.scale = -1.0;
    expect(!session_set_brushes_props(
            &b0, 1, session_brush_prop_scale, &p, 0, str_nil()));
    p.scale = 2.0;
    p.angle = NAN;
    expect(!session_set_brushes_props(
            &b0, 1, session_brush_prop_angle, &p, 0, str_nil()));
    expect_near(map_brush_get_c(m, b0)->scale, 2.25, 1e-9);

    // Batch update on [b0, b1]
    session_coalesce_break();
    map_id both[] = { b0, b1 };
    p.name = str_lit("SharedFloor");
    p.angle = 1.25;
    map_asset_ref_set(&p.asset, str_lit("fs:d/stone.png"), 512, 512);
    expect(session_set_brushes_props(
            both, 2,
            session_brush_prop_name | session_brush_prop_angle | session_brush_prop_asset,
            &p, ckey, str_lit("Batch Brush Props")));
    map_asset_ref_free(&p.asset);
    expect_eq(hist_count(session_hist()), h0 + 2U);
    expect_str_eq(strbuf_cstr(&map_brush_get_c(m, b0)->name), "SharedFloor");
    expect_str_eq(strbuf_cstr(&map_brush_get_c(m, b1)->name), "SharedFloor");
    expect_near(map_brush_get_c(m, b1)->angle, 1.25, 1e-9);
    expect_str_eq(strbuf_cstr(&map_brush_get_c(m, b1)->asset.uri), "fs:d/stone.png");
    locus_cleanup(strbuf_free) struct strbuf exp_name = strbuf_from(str_lit("SharedFloor"));
    expect(map_brush_eq(map_brush_get_c(m, b1), &(struct map_brush) {
        .name = exp_name,
        .asset = map_brush_get_c(m, b1)->asset,
        .origin = b1_src.origin,
        .scale = 1.0,
        .angle = 1.25,
        .tint = rgba_white(),
        .chunks = b1_src.chunks,
        .chunk_index = b1_src.chunk_index,
    }));

    session_undo();
    expect_str_eq(strbuf_cstr(&map_brush_get_c(m, b0)->name), "Moss");
    expect_str_eq(strbuf_cstr(&map_brush_get_c(m, b1)->name), "Dirt");
    expect_near(map_brush_get_c(m, b1)->angle, 0.0, 1e-9);

    session_undo();
    expect_near(map_brush_get_c(m, b0)->scale, 1.0, 1e-9);
    expect(rgba_eq(map_brush_get_c(m, b0)->tint, rgba_white()));

    session_redo();
    session_redo();
    expect_str_eq(strbuf_cstr(&map_brush_get_c(m, b1)->name), "SharedFloor");
    expect(map_validate(m));

    session_test_end(&log);
}


// -----------------------------------------------------------------------------
// tests: live stroke lifecycle, multi-mask erase, cancel & auto-cancel
// -----------------------------------------------------------------------------

static void t_session_brushes_live_strokes(void)
{
    struct session_test_log log = {0};
    session_test_begin(&log, str_nil());

    struct map *m = session_map();
    map_id lvl0 = m->active_level;
    const struct map_level *lvl = map_level_c(m, lvl0);
    map_id lyr0 = lvl->layers.v[0].id;
    map_id lyr1 = lvl->layers.v[1].id;

    // 1. Locked layer rejects stroke_begin
    expect(session_set_layer_locked(lyr0, true));
    locus_cleanup(map_brush_free) struct map_brush create_src =
        brushes_test_make(str_lit("Grass"), str_lit("fs:d/grass.png"), 0, 0);
    expect_eq(session_brush_stroke_begin(lyr0, map_id_nil, &create_src, false), map_id_nil);
    expect_eq(session_brush_stroke_begin(lyr0, map_id_nil, nullptr, true), map_id_nil);
    expect(!session_brush_stroke_active());
    expect(session_set_layer_locked(lyr0, false));

    // Empty layer rejects erase-all
    expect_eq(session_brush_stroke_begin(lyr0, map_id_nil, nullptr, true), map_id_nil);
    expect(!session_brush_stroke_active());

    // 2. Auto-create + zero-pixel stroke (strength 0) deletes temp brush, pushes nothing,
    //    and prunes selection + pick targets.
    size_t h0 = hist_count(session_hist());
    map_id tmp_id = session_brush_stroke_begin(lyr0, map_id_nil, &create_src, false);
    require(expect_ne(tmp_id, map_id_nil));
    expect(session_brush_stroke_active());
    expect_not_null(map_brush_get_c(m, tmp_id));
    session_select_set(&tmp_id, 1);
    expect(session_pick_begin_entities(&tmp_id, 1, asset_kind_floor));
    expect_eq(session_select_count(), 1U);
    expect(session_pick_active());
    struct map_brush_dab zero_dab = brushes_test_dab(map_brush_paint, 0.5, 0.0);
    expect(session_brush_stroke_dab(make_pt(2.0, 2.0), &zero_dab));
    session_test_log_reset(&log);
    expect_eq(session_brush_stroke_commit(str_lit("Empty")), hist_id_nil);
    expect(!session_brush_stroke_active());
    expect_null(map_brush_get_c(m, tmp_id));
    expect_eq(session_select_count(), 0U);
    expect(!session_pick_active());
    expect(log.topics & session_topic_selection);
    expect(log.topics & session_topic_pick);
    expect_eq(hist_count(session_hist()), h0);
    expect(map_validate(m));

    // 3. Auto-create + paint + cancel deletes temp brush, pushes nothing,
    //    and prunes selection + pick targets.
    tmp_id = session_brush_stroke_begin(lyr0, map_id_nil, &create_src, false);
    require(expect_ne(tmp_id, map_id_nil));
    struct map_brush_dab paint_dab = brushes_test_dab(map_brush_paint, 0.6, 0.85);
    expect(session_brush_stroke_dab(make_pt(1.5, 1.5), &paint_dab));
    expect_gt(map_brush_get_c(m, tmp_id)->chunks.len, 0U);
    session_select_set(&tmp_id, 1);
    expect(session_pick_begin_entities(&tmp_id, 1, asset_kind_floor));
    session_test_log_reset(&log);
    session_brush_stroke_cancel();
    expect(!session_brush_stroke_active());
    expect_null(map_brush_get_c(m, tmp_id));
    expect_eq(session_select_count(), 0U);
    expect(!session_pick_active());
    expect_eq(hist_count(session_hist()), h0);
    expect(log.topics & session_topic_entities);
    expect(log.topics & session_topic_selection);
    expect(log.topics & session_topic_pick);
    expect(map_validate(m));

    // 4. Auto-create + paint + commit -> single undo removes, redo restores exact pixels & Z-order
    struct map_path p_anchor = map_path_default();
    map_curve_push(&p_anchor.curve, make_pt(0.0, 0.0));
    map_curve_push(&p_anchor.curve, make_pt(1.0, 1.0));
    map_id pid = session_add_path(lyr0, &p_anchor);
    map_path_free(&p_anchor);
    require(pid);

    size_t h_before_create = hist_count(session_hist());
    session_test_log_reset(&log);
    map_id b_auto = session_brush_stroke_begin(lyr0, map_id_nil, &create_src, false);
    require(expect_ne(b_auto, map_id_nil));
    expect(log.topics & session_topic_entities);
    double acc = 0.0;
    expect(session_brush_stroke_seg(make_pt(2.0, 2.0), make_pt(4.5, 2.5), &paint_dab, &acc));
    hist_id hid_create = session_brush_stroke_commit(str_lit("Paint Grass"));
    expect_ne(hid_create, hist_id_nil);
    expect(!session_brush_stroke_active());
    expect_eq(hist_count(session_hist()), h_before_create + 1U);
    expect(map_validate(m));

    locus_cleanup(map_brush_free) struct map_brush snap_auto =
        map_brush_clone(map_brush_get_c(m, b_auto));
    expect_gt(snap_auto.chunks.len, 0U);
    const struct map_layer *l0 = map_layer_c(m, lyr0, nullptr);
    expect_eq(l0->items.len, 2U);
    expect_eq(l0->items.v[0], pid);
    expect_eq(l0->items.v[1], b_auto);

    session_undo();
    expect_null(map_brush_get_c(m, b_auto));
    expect_eq(map_layer_c(m, lyr0, nullptr)->items.len, 1U);
    expect(map_validate(m));

    session_redo();
    expect_not_null(map_brush_get_c(m, b_auto));
    expect(map_brush_eq(map_brush_get_c(m, b_auto), &snap_auto));
    expect_eq(map_layer_c(m, lyr0, nullptr)->items.len, 2U);
    expect_eq(map_layer_c(m, lyr0, nullptr)->items.v[1], b_auto);
    expect(map_validate(m));

    // 5. Existing mask paint/erase/smooth + commit + delta size check + cancel rollback
    struct map_brush_dab erase_dab = brushes_test_dab(map_brush_erase, 0.35, 0.7);
    struct map_brush_dab smooth_dab = brushes_test_dab(map_brush_smooth, 0.45, 0.6);

    // Cancel on existing mask restores exact pre-stroke pixels
    expect_ne(session_brush_stroke_begin(lyr0, b_auto, nullptr, false), map_id_nil);
    expect(session_brush_stroke_dab(make_pt(2.5, 2.1), &erase_dab));
    expect(!map_brush_eq(map_brush_get_c(m, b_auto), &snap_auto));
    session_brush_stroke_cancel();
    expect(map_brush_eq(map_brush_get_c(m, b_auto), &snap_auto));

    // Commit smooth stroke -> undo restores pre-stroke, redo restores post-stroke
    expect_ne(session_brush_stroke_begin(lyr0, b_auto, nullptr, false), map_id_nil);
    expect(session_brush_stroke_dab(make_pt(3.0, 2.2), &smooth_dab));
    hist_id hid_smooth = session_brush_stroke_commit(str_lit("Smooth Grass"));
    expect_ne(hid_smooth, hist_id_nil);

    struct hist_node_info info = {0};
    expect(hist_node_info(session_hist(), hid_smooth, &info));
    expect_gt(info.mem_bytes, 0U);
    expect_lt(info.mem_bytes, map_brush_chunk_bytes * 4U);

    locus_cleanup(map_brush_free) struct map_brush snap_smooth =
        map_brush_clone(map_brush_get_c(m, b_auto));
    expect(!map_brush_eq(&snap_smooth, &snap_auto));

    session_undo();
    expect(map_brush_eq(map_brush_get_c(m, b_auto), &snap_auto));
    session_redo();
    expect(map_brush_eq(map_brush_get_c(m, b_auto), &snap_smooth));
    expect(map_validate(m));

    // 6. Erase all_layer_masks = true across 3 stacked masks -> single undo restores all 3!
    locus_cleanup(map_brush_free) struct map_brush m1_s =
        brushes_test_make(str_lit("M1"), str_lit("fs:d/a.png"), 0, 0);
    locus_cleanup(map_brush_free) struct map_brush m2_s =
        brushes_test_make(str_lit("M2"), str_lit("fs:d/b.png"), 0, 0);
    locus_cleanup(map_brush_free) struct map_brush m3_s =
        brushes_test_make(str_lit("M3"), str_lit("fs:d/c.png"), 0, 0);
    struct map_brush_dab big_paint = brushes_test_dab(map_brush_paint, 1.0, 1.0);
    require(map_brush_dab_apply(&m1_s, nullptr, make_pt(6.0, 6.0), &big_paint));
    require(map_brush_dab_apply(&m2_s, nullptr, make_pt(6.0, 6.0), &big_paint));
    require(map_brush_dab_apply(&m3_s, nullptr, make_pt(6.0, 6.0), &big_paint));

    map_id m1 = session_add_brush(lyr1, &m1_s);
    map_id m2 = session_add_brush(lyr1, &m2_s);
    map_id m3 = session_add_brush(lyr1, &m3_s);
    require(m1 && m2 && m3);

    size_t h_pre_erase = hist_count(session_hist());
    map_id first_t = session_brush_stroke_begin(lyr1, map_id_nil, nullptr, true);
    expect_eq(first_t, m1);
    double erase_acc = 0.0;
    struct map_brush_dab full_erase = brushes_test_dab(map_brush_erase, 0.5, 1.0);
    expect(session_brush_stroke_seg(make_pt(5.5, 6.0), make_pt(6.5, 6.0), &full_erase, &erase_acc));
    hist_id hid_erase_all = session_brush_stroke_commit(str_lit("Erase All"));
    expect_ne(hid_erase_all, hist_id_nil);
    expect_eq(hist_count(session_hist()), h_pre_erase + 1U);

    expect(!map_brush_eq(map_brush_get_c(m, m1), &m1_s));
    expect(!map_brush_eq(map_brush_get_c(m, m2), &m2_s));
    expect(!map_brush_eq(map_brush_get_c(m, m3), &m3_s));

    locus_cleanup(map_brush_free) struct map_brush post_e1 =
        map_brush_clone(map_brush_get_c(m, m1));
    locus_cleanup(map_brush_free) struct map_brush post_e2 =
        map_brush_clone(map_brush_get_c(m, m2));
    locus_cleanup(map_brush_free) struct map_brush post_e3 =
        map_brush_clone(map_brush_get_c(m, m3));
    expect_eq(post_e2.chunks.len, post_e1.chunks.len);
    expect_eq(post_e3.chunks.len, post_e1.chunks.len);
    for (size_t ci = 0; ci < post_e1.chunks.len; ++ci) {
        const struct map_brush_chunk *c1 = post_e1.chunks.v[ci];
        const struct map_brush_chunk *c2 = map_brush_chunk_get_c(&post_e2, c1->cx, c1->cy);
        const struct map_brush_chunk *c3 = map_brush_chunk_get_c(&post_e3, c1->cx, c1->cy);
        require(c2 && c3);
        expect_mem_eq(c2->px, c1->px, sizeof(c1->px));
        expect_mem_eq(c3->px, c1->px, sizeof(c1->px));
    }

    session_undo();
    expect(map_brush_eq(map_brush_get_c(m, m1), &m1_s));
    expect(map_brush_eq(map_brush_get_c(m, m2), &m2_s));
    expect(map_brush_eq(map_brush_get_c(m, m3), &m3_s));

    session_redo();
    expect(map_brush_eq(map_brush_get_c(m, m1), &post_e1));
    expect(map_brush_eq(map_brush_get_c(m, m2), &post_e2));
    expect(map_brush_eq(map_brush_get_c(m, m3), &post_e3));

    // 7. Auto-cancellation on undo / set_active_level
    map_id lvl1 = session_add_level(str_lit("Upper"), 1);
    require(lvl1);
    expect(session_set_active_level(lvl0));
    map_id temp_b = session_brush_stroke_begin(lyr0, map_id_nil, &create_src, false);
    require(temp_b);
    expect(session_brush_stroke_dab(make_pt(1.0, 1.0), &paint_dab));
    expect(session_brush_stroke_active());
    session_undo(); // Auto-cancels temp_b before undoing lvl1 add
    expect(!session_brush_stroke_active());
    expect_null(map_brush_get_c(m, temp_b));
    expect(map_validate(m));

    session_redo(); // Restores lvl1 (and switches active_level to lvl1)
    expect(session_set_active_level(lvl0));
    expect_ne(session_brush_stroke_begin(lyr1, m1, nullptr, false), map_id_nil);
    expect(session_brush_stroke_dab(make_pt(6.0, 6.0), &paint_dab));
    expect(session_set_active_level(lvl1));
    expect(!session_brush_stroke_active());
    expect(map_brush_eq(map_brush_get_c(m, m1), &post_e1));

    // 8. Contradictory all_layer_masks + explicit brush/create_src rejected cleanly.
    expect(session_set_active_level(lvl0));
    expect_eq(session_brush_stroke_begin(lyr1, m1, nullptr, true), map_id_nil);
    expect_eq(session_brush_stroke_begin(lyr1, map_id_nil, &create_src, true), map_id_nil);

    // 9. Mutating uncommitted auto-created brush via props/reorder or adding a level
    //    auto-cancels the active stroke cleanly without wedging undo history.
    map_id uc_b = session_brush_stroke_begin(lyr0, map_id_nil, &create_src, false);
    require(uc_b);
    expect(session_brush_stroke_dab(make_pt(1.5, 1.5), &paint_dab));
    struct session_brush_props p_scale = { .scale = 2.0 };
    expect(!session_set_brushes_props(
            &uc_b, 1, session_brush_prop_scale, &p_scale, 0, str_nil()));
    expect(!session_brush_stroke_active());
    expect_null(map_brush_get_c(m, uc_b));
    expect(map_validate(m));

    uc_b = session_brush_stroke_begin(lyr1, map_id_nil, &create_src, false);
    require(uc_b);
    expect(!session_reorder_entities(&uc_b, 1, map_zorder_back));
    expect(!session_brush_stroke_active());
    expect_null(map_brush_get_c(m, uc_b));
    expect(map_validate(m));

    uc_b = session_brush_stroke_begin(lyr0, map_id_nil, &create_src, false);
    require(uc_b);
    map_id lvl2 = session_add_level(str_lit("Attic"), 2);
    require(lvl2);
    expect(!session_brush_stroke_active());
    expect_null(map_brush_get_c(m, uc_b));
    session_undo();
    expect(map_validate(m));

    session_test_end(&log);
}


// -----------------------------------------------------------------------------
// tests: delete, layer move, Z-order, layer delete, selection & clipboard
// -----------------------------------------------------------------------------

static void t_session_brushes_cascades_and_zorder(void)
{
    struct session_test_log log = {0};
    session_test_begin(&log, str_nil());

    struct map *m = session_map();
    const struct map_level *lvl = map_active_level_c(m);
    map_id lyr0 = lvl->layers.v[0].id;
    map_id lyr1 = lvl->layers.v[1].id;

    struct map_brush_dab paint_dab = brushes_test_dab(map_brush_paint, 0.5, 1.0);
    locus_cleanup(map_brush_free) struct map_brush b0_s =
        brushes_test_make(str_lit("B0"), str_lit("fs:d/b0.png"), 0, 0);
    locus_cleanup(map_brush_free) struct map_brush b1_s =
        brushes_test_make(str_lit("B1"), str_lit("fs:d/b1.png"), 2, 2);
    require(map_brush_dab_apply(&b0_s, nullptr, make_pt(1.0, 1.0), &paint_dab));
    require(map_brush_dab_apply(&b1_s, nullptr, make_pt(3.0, 3.0), &paint_dab));

    struct map_object o_s = map_object_default();
    o_s.pos = make_pt(5.0, 5.0);
    map_asset_ref_set(&o_s.asset, str_lit("fs:d/crate.png"), 128, 128);

    map_id b0 = session_add_brush(lyr0, &b0_s);
    map_id o0 = session_add_object(lyr0, &o_s);
    map_id b1 = session_add_brush(lyr0, &b1_s);
    map_object_free(&o_s);
    require(b0 && o0 && b1);

    // Selection & clipboard behavior
    session_select_set((map_id[]) { b0, b1 }, 2);
    expect_eq(session_select_count(), 2U);
    expect_eq(session_select_common_kind(), map_kind_brush);

    // Clipboard ignores map_kind_brush alone, and skips it in mixed selection
    expect(!session_clipboard_copy((map_id[]) { b0, b1 }, 2));
    expect(!session_clipboard_has_data());
    expect(session_clipboard_copy((map_id[]) { b0, o0, b1 }, 3));
    expect(session_clipboard_has_data());

    // Move & transform skip map_kind_brush cleanly without crashing or mutating
    expect(session_move_entities(&b0, 1, 2.0, 3.0, 0));
    expect(!session_transform_entities(&b0, 1, make_pt(0.0, 0.0), 0.5, 2.0, str_nil(), 0));
    expect(map_brush_eq(map_brush_get_c(m, b0), &b0_s));

    // Delete b0 from middle/bottom [b0, o0, b1] -> undo restores exact Z-order!
    expect(session_del_entities(&b0, 1));
    expect_null(map_brush_get_c(m, b0));
    expect_eq(map_layer_c(m, lyr0, nullptr)->items.len, 2U);
    expect_eq(map_layer_c(m, lyr0, nullptr)->items.v[0], o0);
    expect_eq(map_layer_c(m, lyr0, nullptr)->items.v[1], b1);
    expect(map_validate(m));

    session_undo();
    expect_not_null(map_brush_get_c(m, b0));
    expect(map_brush_eq(map_brush_get_c(m, b0), &b0_s));
    expect_eq(map_layer_c(m, lyr0, nullptr)->items.len, 3U);
    expect_eq(map_layer_c(m, lyr0, nullptr)->items.v[0], b0);
    expect_eq(map_layer_c(m, lyr0, nullptr)->items.v[1], o0);
    expect_eq(map_layer_c(m, lyr0, nullptr)->items.v[2], b1);
    expect(map_validate(m));

    // Z-order reorder within lyr0 + undo/redo
    expect(session_reorder_entities(&b0, 1, map_zorder_front));
    expect_eq(map_layer_c(m, lyr0, nullptr)->items.v[0], o0);
    expect_eq(map_layer_c(m, lyr0, nullptr)->items.v[1], b1);
    expect_eq(map_layer_c(m, lyr0, nullptr)->items.v[2], b0);
    session_undo();
    expect_eq(map_layer_c(m, lyr0, nullptr)->items.v[0], b0);
    session_redo();
    expect_eq(map_layer_c(m, lyr0, nullptr)->items.v[2], b0);

    // session_set_entities_layer on brush + undo/redo
    expect(session_set_entities_layer(&b1, 1, lyr1));
    expect_eq(map_entity_layer_id(m, b1), lyr1);
    expect(map_validate(m));
    session_undo();
    expect_eq(map_entity_layer_id(m, b1), lyr0);
    session_redo();
    expect_eq(map_entity_layer_id(m, b1), lyr1);

    // session_move_entities_to_layer_pos across layers & exact Z-position
    expect(session_entity_is_movable_layer_item(m, b0));
    expect(session_move_entities_to_layer_pos(&b0, 1, lyr1, 0));
    expect_eq(map_entity_layer_id(m, b0), lyr1);
    expect_eq(map_layer_c(m, lyr1, nullptr)->items.v[0], b0);
    expect_eq(map_layer_c(m, lyr1, nullptr)->items.v[1], b1);
    expect(map_validate(m));

    session_undo();
    expect_eq(map_entity_layer_id(m, b0), lyr0);
    expect_eq(map_layer_c(m, lyr1, nullptr)->items.len, 1U);
    expect_eq(map_layer_c(m, lyr1, nullptr)->items.v[0], b1);

    session_redo();
    expect_eq(map_layer_c(m, lyr1, nullptr)->items.v[0], b0);
    expect_eq(map_layer_c(m, lyr1, nullptr)->items.v[1], b1);

    // session_del_layer snapshots & restores all brushes + exact Z-order on undo
    expect(session_del_layer(lyr1));
    expect_null(map_layer_c(m, lyr1, nullptr));
    expect_null(map_brush_get_c(m, b0));
    expect_null(map_brush_get_c(m, b1));
    expect(map_validate(m));

    session_undo();
    expect_not_null(map_layer_c(m, lyr1, nullptr));
    expect(map_brush_eq(map_brush_get_c(m, b0), &b0_s));
    expect(map_brush_eq(map_brush_get_c(m, b1), &b1_s));
    expect_eq(map_layer_c(m, lyr1, nullptr)->items.v[0], b0);
    expect_eq(map_layer_c(m, lyr1, nullptr)->items.v[1], b1);
    expect(map_validate(m));

    session_redo();
    expect_null(map_brush_get_c(m, b0));
    expect_null(map_brush_get_c(m, b1));
    expect(map_validate(m));

    session_test_end(&log);
}


// -----------------------------------------------------------------------------
// tests: live-audition floor asset picking for map_kind_brush
// -----------------------------------------------------------------------------

static void t_session_brushes_asset_pick(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_session_brush_pick_XXXXXX");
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
            "textures/terrain/moss_floor.png", make_rgba(80, 140, 70, 255));
    session_test_write_png(test_loc_here(), strbuf_str(&root_p),
            "textures/terrain/slate_floor.png", make_rgba(110, 115, 125, 255));
    session_test_write_png(test_loc_here(), strbuf_str(&root_p),
            "textures/walls/stone_wall.png", make_rgba(90, 90, 90, 255));

    struct str uri_moss = str_lit("fs:default/textures/terrain/moss_floor.png");
    struct str uri_slate = str_lit("fs:default/textures/terrain/slate_floor.png");
    asset_id id_moss = assets_uri_id(uri_moss);
    asset_id id_slate = assets_uri_id(uri_slate);
    asset_id id_wall = assets_uri_id(str_lit("fs:default/textures/walls/stone_wall.png"));

    struct session_test_log log = {0};
    session_test_begin(&log, str_nil());

    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = strbuf_str(&cfg_p),
        .cache_dir = strbuf_str(&cache_p),
        .default_root = strbuf_str(&root_p),
    });
    require_not_null(db);
    session_set_assets_db(db);
    assets_db_scan_async(db);

    bool scanned = false;
    struct assets_info scan_info = {0};
    for (int i = 0; i < 500; ++i) {
        session_tick();
        if (assets_db_info(db, id_slate, &scan_info)) { scanned = true; break; }
        sys_sleep_until(sys_now() + 2 * sys_msec);
    }
    require(scanned);

    struct map *m = session_map();
    map_id lyr0 = map_active_level_c(m)->layers.v[0].id;
    locus_cleanup(map_brush_free) struct map_brush b0_s =
        brushes_test_make(str_lit("B0"), uri_moss, 0, 0);
    locus_cleanup(map_brush_free) struct map_brush b1_s =
        brushes_test_make(str_lit("B1"), uri_moss, 0, 0);
    map_id b0 = session_add_brush(lyr0, &b0_s);
    map_id b1 = session_add_brush(lyr0, &b1_s);
    require(b0 && b1);

    map_id pair[] = { b0, b1 };
    size_t h0 = hist_count(session_hist());

    // Begin pick -> preview -> cancel does not mutate or push history
    expect(session_pick_begin_entities(pair, 2, asset_kind_floor));
    expect(session_pick_active());
    expect_eq(session_assets_ctx(), session_assets_ctx_brush);
    expect(session_picking_entity(b0));
    expect(session_picking_entity(b1));
    expect(!session_pick_preview_asset(id_wall)); // Non-floor rejected
    expect(session_pick_preview_asset(id_slate));

    struct map_asset_ref ref = {0};
    expect(session_pick_entity_asset(b0, &ref));
    expect_eq(ref.asset_id, id_slate);
    map_asset_ref_free(&ref);

    session_pick_cancel();
    expect(!session_pick_active());
    expect_eq(hist_count(session_hist()), h0);
    expect_eq(map_brush_get_c(m, b0)->asset.asset_id, id_moss);

    // Begin pick -> preview -> apply commits single undoable history entry
    expect(session_pick_begin_entities(pair, 2, asset_kind_floor));
    expect(session_pick_preview_asset(id_slate));
    expect(session_pick_apply());
    expect(!session_pick_active());
    expect_eq(hist_count(session_hist()), h0 + 1U);
    expect_eq(map_brush_get_c(m, b0)->asset.asset_id, id_slate);
    expect_eq(map_brush_get_c(m, b1)->asset.asset_id, id_slate);
    expect(map_validate(m));

    session_undo();
    expect_eq(map_brush_get_c(m, b0)->asset.asset_id, id_moss);
    expect_eq(map_brush_get_c(m, b1)->asset.asset_id, id_moss);

    session_redo();
    expect_eq(map_brush_get_c(m, b0)->asset.asset_id, id_slate);
    expect_eq(map_brush_get_c(m, b1)->asset.asset_id, id_slate);

    session_test_end(&log);
}


static void t_session_brushes_stroke_interruptions(void)
{
    struct session_test_log log = {0};
    session_test_begin(&log, str_nil());

    struct map *m = session_map();
    const struct map_level *lvl = map_active_level_c(m);
    map_id lyr0 = lvl->layers.v[0].id;
    map_id lyr1 = lvl->layers.v[1].id;
    map_id lyr2 = lvl->layers.v[2].id;

    locus_cleanup(map_brush_free) struct map_brush create_src =
        brushes_test_make(str_lit("LiveMask"), str_lit("fs:d/live.png"), 0, 0);
    struct map_brush_dab paint_dab = brushes_test_dab(map_brush_paint, 0.5, 0.9);

    // 1. Invalid stroke_begin while a stroke is active preserves the active stroke.
    expect(session_set_layer_locked(lyr2, true));
    map_id b_keep = session_brush_stroke_begin(lyr0, map_id_nil, &create_src, false);
    require(expect_ne(b_keep, map_id_nil));
    expect(session_brush_stroke_dab(make_pt(1.5, 1.5), &paint_dab));
    expect(session_brush_stroke_active());

    expect_eq(session_brush_stroke_begin(lyr2, map_id_nil, &create_src, false), map_id_nil);
    expect_eq(session_brush_stroke_begin(lyr1, map_id_nil, nullptr, true), map_id_nil);
    expect_eq(session_brush_stroke_begin(lyr0, map_id_nil, nullptr, true), map_id_nil);
    expect_eq(session_brush_stroke_begin(lyr0, b_keep, nullptr, false), map_id_nil);
    expect_eq(session_brush_stroke_begin(lyr0, make_map_id(map_kind_brush, 99999), nullptr, false), map_id_nil);
    expect_eq(session_brush_stroke_begin(lyr1, b_keep, nullptr, false), map_id_nil);
    expect_eq(session_brush_stroke_begin(lyr0, map_id_nil, nullptr, false), map_id_nil);
    expect(session_brush_stroke_active());
    expect_not_null(map_brush_get_c(m, b_keep));
    expect_gt(map_brush_get_c(m, b_keep)->chunks.len, 0U);
    expect_ne(session_brush_stroke_commit(str_lit("Preserved")), hist_id_nil);
    expect(!session_brush_stroke_active());
    expect(session_set_layer_locked(lyr2, false));

    // 2. session_del_entities during active stroke on auto-created brush:
    //    cancels cleanly, does not push delete history, and undo never resurrects it.
    size_t h_base = hist_count(session_hist());
    map_id auto1 = session_brush_stroke_begin(lyr0, map_id_nil, &create_src, false);
    require(expect_ne(auto1, map_id_nil));
    expect(session_brush_stroke_dab(make_pt(2.0, 2.0), &paint_dab));
    expect(!session_del_entities(&auto1, 1));
    expect(!session_brush_stroke_active());
    expect_null(map_brush_get_c(m, auto1));
    expect_eq(hist_count(session_hist()), h_base);
    expect(map_validate(m));
    session_undo();
    expect_null(map_brush_get_c(m, auto1));
    expect(map_validate(m));
    session_redo();

    // 3. session_del_layer during active stroke on auto-created brush:
    //    cancels stroke before snapshotting layer; undo restores layer WITHOUT auto-created brush.
    map_id auto2 = session_brush_stroke_begin(lyr1, map_id_nil, &create_src, false);
    require(expect_ne(auto2, map_id_nil));
    expect(session_brush_stroke_dab(make_pt(2.0, 2.0), &paint_dab));
    expect(session_del_layer(lyr1));
    expect(!session_brush_stroke_active());
    expect_null(map_brush_get_c(m, auto2));
    expect(map_validate(m));
    session_undo();
    expect_not_null(map_layer_c(m, lyr1, nullptr));
    expect_null(map_brush_get_c(m, auto2));
    expect(map_validate(m));

    // 4. session_set_layer_locked during active stroke on auto-created brush:
    //    cancels stroke before locking; undo unlocks WITHOUT resurrecting brush.
    map_id auto3 = session_brush_stroke_begin(lyr0, map_id_nil, &create_src, false);
    require(expect_ne(auto3, map_id_nil));
    expect(session_brush_stroke_dab(make_pt(3.0, 3.0), &paint_dab));
    expect(session_set_layer_locked(lyr0, true));
    expect(!session_brush_stroke_active());
    expect_null(map_brush_get_c(m, auto3));
    expect(map_validate(m));
    session_undo();
    expect_null(map_brush_get_c(m, auto3));
    expect(map_validate(m));

    // 5. session_set_entities_layer during active stroke:
    //    auto-created brush cancels and returns false; existing brush rolls back then moves.
    map_id auto4 = session_brush_stroke_begin(lyr0, map_id_nil, &create_src, false);
    require(expect_ne(auto4, map_id_nil));
    expect(session_brush_stroke_dab(make_pt(3.0, 3.0), &paint_dab));
    expect(!session_set_entities_layer(&auto4, 1, lyr1));
    expect(!session_brush_stroke_active());
    expect_null(map_brush_get_c(m, auto4));
    expect(map_validate(m));

    locus_cleanup(map_brush_free) struct map_brush pre_b = map_brush_clone(map_brush_get_c(m, b_keep));
    expect_ne(session_brush_stroke_begin(lyr0, b_keep, nullptr, false), map_id_nil);
    expect(session_brush_stroke_dab(make_pt(8.0, 8.0), &paint_dab));
    expect(!map_brush_eq(map_brush_get_c(m, b_keep), &pre_b));
    expect(session_set_entities_layer(&b_keep, 1, lyr1));
    expect(!session_brush_stroke_active());
    expect_eq(map_entity_layer_id(m, b_keep), lyr1);
    expect(map_brush_eq(map_brush_get_c(m, b_keep), &pre_b));
    expect(map_validate(m));

    // 6. session_resize_map during active stroke:
    //    zero-delta is a no-op; non-zero delta cancels auto-created or rolls back existing brush.
    map_id auto5 = session_brush_stroke_begin(lyr0, map_id_nil, &create_src, false);
    require(expect_ne(auto5, map_id_nil));
    expect(session_brush_stroke_dab(make_pt(4.0, 4.0), &paint_dab));
    expect(session_resize_map(0, 0, 0, 0));
    expect(session_brush_stroke_active());
    expect(session_resize_map(2, 1, 0, 0));
    expect(!session_brush_stroke_active());
    expect_null(map_brush_get_c(m, auto5));
    expect(map_validate(m));
    session_undo();
    expect_null(map_brush_get_c(m, auto5));
    expect(map_validate(m));

    locus_cleanup(map_brush_free) struct map_brush pre_resize =
        map_brush_clone(map_brush_get_c(m, b_keep));
    expect_ne(session_brush_stroke_begin(lyr1, b_keep, nullptr, false), map_id_nil);
    expect(session_brush_stroke_dab(make_pt(7.0, 7.0), &paint_dab));
    expect(!map_brush_eq(map_brush_get_c(m, b_keep), &pre_resize));
    expect(session_resize_map(3, -1, 0, 0));
    expect(!session_brush_stroke_active());
    expect_eq(map_brush_get_c(m, b_keep)->origin.x, pre_resize.origin.x + 3);
    expect_eq(map_brush_get_c(m, b_keep)->origin.y, pre_resize.origin.y - 1);
    expect(map_validate(m));
    session_undo();
    expect(map_brush_eq(map_brush_get_c(m, b_keep), &pre_resize));
    expect(map_validate(m));

    session_test_end(&log);
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case brushes_tests[] = {
    test_case(session_brushes_add_and_props),
    test_case(session_brushes_live_strokes),
    test_case(session_brushes_cascades_and_zorder),
    test_case(session_brushes_asset_pick),
    test_case(session_brushes_stroke_interruptions),
};
