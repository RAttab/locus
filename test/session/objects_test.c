/* objects_test.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct map_object session_test_make_obj(
        struct pt pos, struct str name, struct str uri)
{
    struct map_object o = map_object_default();
    o.pos = pos;
    if (name.len) strbuf_set(&o.name, name);
    if (uri.len) map_asset_ref_set(&o.asset, uri, 256, 256);
    return o;
}

static struct map_text session_test_make_text(
        struct pt pos, struct str body)
{
    struct map_text t = map_text_default();
    t.pos = pos;
    strbuf_set(&t.text, body);
    return t;
}

static bool session_test_layer_order_eq(
        const struct map_layer *l, const map_id *expected, size_t len)
{
    if (!l || l->items.len != len) return false;
    for (size_t i = 0; i < len; ++i) {
        if (l->items.v[i] != expected[i]) return false;
    }
    return true;
}


// -----------------------------------------------------------------------------
// tests: object & text CRUD, props, coalescing & text dim sync
// -----------------------------------------------------------------------------

static void t_session_objects_and_text_props(void)
{
    struct session_test_log log = {0};
    session_test_begin(&log, str_nil());

    struct map *m = session_map();
    const struct map_level *lvl = map_active_level_c(m);
    map_id lyr0 = lvl->layers.v[0].id;

    locus_cleanup(map_object_free) struct map_object o_src =
        session_test_make_obj(make_pt(4.0, 5.0), str_lit("Crate"), str_lit("fs:d/crate.png"));
    map_id oid = session_add_object(lyr0, &o_src);
    require(expect_ne(oid, map_id_nil));
    expect(map_validate(m));

    locus_cleanup(map_text_free) struct map_text t_src =
        session_test_make_text(make_pt(7.0, 8.0), str_lit("Tavern"));
    map_id tid = session_add_text(lyr0, &t_src);
    require(expect_ne(tid, map_id_nil));
    expect(map_validate(m));

    // Coalescing object props edit + undo/redo
    size_t h0 = hist_count(session_hist());
    uint64_t o_ckey = hist_ckey(session_ckey_ns_object, 1U);
    locus_cleanup(map_object_free) struct map_object o_edit =
        map_object_clone(map_object_get_c(m, oid));
    o_edit.scale = 1.5;
    expect(session_set_objects_props(&oid, 1, &o_edit, str_lit("Scale Object"), o_ckey));
    o_edit.scale = 2.25;
    expect(session_set_objects_props(&oid, 1, &o_edit, str_lit("Scale Object"), o_ckey));
    expect_eq(hist_count(session_hist()), h0 + 1U);
    expect_near(map_object_get_c(m, oid)->scale, 2.25, 1e-9);

    // No-op props edit does not push history
    expect(session_set_objects_props(&oid, 1, &o_edit, str_lit("Scale Object"), 0));
    expect_eq(hist_count(session_hist()), h0 + 1U);

    session_undo();
    expect_near(map_object_get_c(m, oid)->scale, 1.0, 1e-9);
    session_redo();
    expect_near(map_object_get_c(m, oid)->scale, 2.25, 1e-9);

    // Coalescing text props edit + undo/redo
    size_t h1 = hist_count(session_hist());
    uint64_t t_ckey = hist_ckey(session_ckey_ns_text, 1U);
    locus_cleanup(map_text_free) struct map_text t_edit =
        map_text_clone(map_text_get_c(m, tid));
    t_edit.font.size = 1.0;
    expect(session_set_texts_props(&tid, 1, &t_edit, str_lit("Text Size"), t_ckey));
    t_edit.font.size = 1.75;
    strbuf_set(&t_edit.text, str_lit("Inn"));
    expect(session_set_texts_props(&tid, 1, &t_edit, str_lit("Text Size"), t_ckey));
    expect_eq(hist_count(session_hist()), h1 + 1U);
    expect_near(map_text_get_c(m, tid)->font.size, 1.75, 1e-9);
    expect(str_eq(strbuf_str(&map_text_get_c(m, tid)->text), str_lit("Inn")));

    session_undo();
    expect_near(map_text_get_c(m, tid)->font.size, map_text_default_size, 1e-9);
    expect(str_eq(strbuf_str(&map_text_get_c(m, tid)->text), str_lit("Tavern")));
    session_redo();
    expect_near(map_text_get_c(m, tid)->font.size, 1.75, 1e-9);

    // session_sync_text_dim updates cached_dim + spatial without pushing history
    // or emitting session_topic_entities; invalid/NaN/Inf inputs are rejected cleanly.
    size_t h_before_sync = hist_count(session_hist());
    session_test_log_reset(&log);
    session_sync_text_dim(tid, 3.4, 1.2);
    expect_eq(hist_count(session_hist()), h_before_sync);
    expect_eq(log.topics, session_topic_nil);
    expect_eq(log.calls, 0U);
    expect_near(map_text_get_c(m, tid)->cached_dim.w, 3.4, 1e-9);
    expect_near(map_text_get_c(m, tid)->cached_dim.h, 1.2, 1e-9);
    expect(map_validate(m));

    session_sync_text_dim(tid, -1.0, 2.0);
    session_sync_text_dim(tid, NAN, 2.0);
    session_sync_text_dim(tid, 2.0, INFINITY);
    expect_near(map_text_get_c(m, tid)->cached_dim.w, 3.4, 1e-9);
    expect_near(map_text_get_c(m, tid)->cached_dim.h, 1.2, 1e-9);

    session_test_log_reset(&log);
    session_sync_text_dim(tid, 3.4 + 1e-9, 1.2 - 1e-9);
    expect_eq(log.topics, session_topic_nil);
    expect_eq(log.calls, 0U);

    // Invalid/NaN/Inf rejection on session_set_{objects,texts}_props()
    o_edit.scale = 0.0;
    expect(!session_set_objects_props(&oid, 1, &o_edit, str_nil(), 0));
    o_edit.scale = NAN;
    expect(!session_set_objects_props(&oid, 1, &o_edit, str_nil(), 0));
    o_edit.scale = 1.0;
    o_edit.pos.x = INFINITY;
    expect(!session_set_objects_props(&oid, 1, &o_edit, str_nil(), 0));
    expect_near(map_object_get_c(m, oid)->scale, 2.25, 1e-9);

    t_edit.font.size = 0.0;
    expect(!session_set_texts_props(&tid, 1, &t_edit, str_nil(), 0));
    t_edit.font.size = NAN;
    expect(!session_set_texts_props(&tid, 1, &t_edit, str_nil(), 0));
    t_edit.font.size = 1.0;
    t_edit.pos.y = INFINITY;
    expect(!session_set_texts_props(&tid, 1, &t_edit, str_nil(), 0));
    expect_near(map_text_get_c(m, tid)->font.size, 1.75, 1e-9);

    session_test_end(&log);
}


// -----------------------------------------------------------------------------
// tests: transform & z-order
// -----------------------------------------------------------------------------

static void t_session_transform_and_zorder(void)
{
    struct session_test_log log = {0};
    session_test_begin(&log, str_nil());

    struct map *m = session_map();
    const struct map_level *lvl = map_active_level_c(m);
    map_id lyr0 = lvl->layers.v[0].id;
    map_id lyr1 = lvl->layers.v[1].id;
    map_id lyr2 = lvl->layers.v[2].id;

    locus_cleanup(map_object_free) struct map_object o1_s =
        session_test_make_obj(make_pt(2.0, 0.0), str_lit("O1"), str_lit("fs:d/o1.png"));
    locus_cleanup(map_object_free) struct map_object o2_s =
        session_test_make_obj(make_pt(4.0, 0.0), str_lit("O2"), str_lit("fs:d/o2.png"));
    locus_cleanup(map_object_free) struct map_object o3_locked_s =
        session_test_make_obj(make_pt(6.0, 0.0), str_lit("O3"), str_lit("fs:d/o3.png"));
    locus_cleanup(map_text_free) struct map_text t_s =
        session_test_make_text(make_pt(0.0, 2.0), str_lit("Label"));
    locus_cleanup(map_path_free) struct map_path p_s =
        session_test_make_path(make_pt(1.0, 1.0), make_pt(3.0, 1.0), str_lit("fs:d/p.png"));
    locus_cleanup(map_wall_free) struct map_wall w_s =
        session_test_make_wall(make_pt(0.0, 4.0), make_pt(4.0, 4.0), str_lit("fs:d/w.png"));

    map_id o1 = session_add_object(lyr0, &o1_s);
    map_id o2 = session_add_object(lyr0, &o2_s);
    map_id o3 = session_add_object(lyr1, &o3_locked_s);
    map_id tid = session_add_text(lyr0, &t_s);
    map_id pid = session_add_path(lyr0, &p_s);
    map_id wid = session_add_wall(lyr2, &w_s);
    require(o1 && o2 && o3 && tid && pid && wid);

    locus_cleanup(map_portal_free) struct map_portal hp_s =
        session_test_make_hosted_portal(wid, 0, 0.5, str_lit("fs:d/door.png"));
    locus_cleanup(map_portal_free) struct map_portal fp_s =
        session_test_make_free_portal(make_pt(5.0, 5.0), str_lit("fs:d/win.png"));
    map_id hpid = session_add_portal(lyr2, &hp_s);
    map_id fpid = session_add_portal(lyr0, &fp_s);
    require(hpid && fpid);

    // Group [o1, tid, wid, hpid]
    map_id g_src[] = { o1, tid, wid, hpid };
    session_select_set(g_src, array_len(g_src));
    map_id gid = session_group_selection(str_lit("G1"), map_id_nil);
    require(expect_ne(gid, map_id_nil));

    // Lock lyr1 (o3) and verify transform skips locked layer, avoids double-transform
    // when both gid and child o1 are passed, scales hosted portal, and coalesces.
    expect(session_set_layer_locked(lyr1, true));
    expect(!session_transform_entities(&o3, 1, make_pt(0, 0), 0.5, 1.5, str_nil(), 0));

    struct pt orig_o1 = map_object_get_c(m, o1)->pos;
    struct pt orig_w1 = map_wall_get_c(m, wid)->curve.pts.v[1].pos;
    double orig_hp_scale = map_portal_get_c(m, hpid)->scale;
    double orig_fp_scale = map_portal_get_c(m, fpid)->scale;

    size_t h_xform = hist_count(session_hist());
    uint64_t x_ckey = hist_ckey(session_ckey_ns_object, 42U);
    map_id x_ids[] = { gid, o1, o3, pid, fpid };
    expect(session_transform_entities(
            x_ids, array_len(x_ids), make_pt(0, 0), 0.0, 2.0, str_lit("Scale"), x_ckey));
    expect(session_transform_entities(
            x_ids, array_len(x_ids), make_pt(0, 0), 0.5 * f64_pi, 1.0, str_lit("Rotate"), x_ckey));

    expect_eq(hist_count(session_hist()), h_xform + 1U);
    expect_near(map_object_get_c(m, o1)->pos.x, 0.0, 1e-9);
    expect_near(map_object_get_c(m, o1)->pos.y, 4.0, 1e-9);
    expect_near(map_object_get_c(m, o1)->scale, 2.0, 1e-9);
    expect_near(map_object_get_c(m, o3)->pos.x, 6.0, 1e-9); // Locked layer untouched
    expect_near(map_portal_get_c(m, hpid)->scale, orig_hp_scale * 2.0, 1e-9);
    expect_near(map_portal_get_c(m, fpid)->scale, orig_fp_scale * 2.0, 1e-9);
    expect_near(map_wall_get_c(m, wid)->curve.pts.v[1].pos.x, -8.0, 1e-9);
    expect(map_validate(m));

    session_undo();
    expect_near(map_object_get_c(m, o1)->pos.x, orig_o1.x, 1e-9);
    expect_near(map_object_get_c(m, o1)->pos.y, orig_o1.y, 1e-9);
    expect_near(map_object_get_c(m, o1)->scale, 1.0, 1e-9);
    expect_near(map_portal_get_c(m, hpid)->scale, orig_hp_scale, 1e-9);
    expect_near(map_wall_get_c(m, wid)->curve.pts.v[1].pos.x, orig_w1.x, 1e-9);
    expect(map_validate(m));

    session_redo();
    expect_near(map_object_get_c(m, o1)->pos.y, 4.0, 1e-9);
    expect_near(map_portal_get_c(m, hpid)->scale, orig_hp_scale * 2.0, 1e-9);

    // Mixed-lock group [o1 (lyr0), o3 (locked lyr1)] is skipped rigidly;
    // standalone hosted portal with non-zero host.offset preserves offset when host wall
    // isn't transformed, and scales offset when host wall IS transformed.
    expect(session_set_layer_locked(lyr1, false));
    map_id mix_sel[] = { o2, o3 };
    session_select_set(mix_sel, 2);
    map_id g_mixed = session_group_selection(str_lit("MixedLock"), map_id_nil);
    require(expect_ne(g_mixed, map_id_nil));
    expect(session_set_layer_locked(lyr1, true));

    struct pt orig_o2 = map_object_get_c(m, o2)->pos;
    struct pt orig_o3 = map_object_get_c(m, o3)->pos;
    expect(!session_transform_entities(&g_mixed, 1, make_pt(0, 0), 0.5, 2.0, str_nil(), 0));
    expect_near(map_object_get_c(m, o2)->pos.x, orig_o2.x, 1e-9);
    expect_near(map_object_get_c(m, o3)->pos.x, orig_o3.x, 1e-9);
    expect(map_validate(m));

    locus_cleanup(map_portal_free) struct map_portal hpo_s =
        session_test_make_hosted_portal(wid, 0, 0.5, str_lit("fs:d/door.png"));
    hpo_s.host.offset = 0.25;
    map_id hpo_id = session_add_portal(lyr2, &hpo_s);
    require(expect_ne(hpo_id, map_id_nil));

    double hpo_scale0 = map_portal_get_c(m, hpo_id)->scale;
    expect(session_transform_entities(&hpo_id, 1, make_pt(0, 0), 0.0, 2.0, str_nil(), 0));
    expect_near(map_portal_get_c(m, hpo_id)->scale, hpo_scale0 * 2.0, 1e-9);
    expect_near(map_portal_get_c(m, hpo_id)->host.offset, 0.25, 1e-9);

    map_id both_hp[] = { wid, hpo_id };
    expect(session_transform_entities(both_hp, 2, make_pt(0, 0), 0.0, 2.0, str_nil(), 0));
    expect_near(map_portal_get_c(m, hpo_id)->scale, hpo_scale0 * 4.0, 1e-9);
    expect_near(map_portal_get_c(m, hpo_id)->host.offset, 0.5, 1e-9);
    expect(map_validate(m));
    session_undo();
    session_undo();
    expect(session_del_entities(&hpo_id, 1));
    expect(session_set_layer_locked(lyr1, false));
    session_select_set(&g_mixed, 1);
    expect(session_ungroup_selection());
    expect(session_set_layer_locked(lyr1, true));

    // Z-order across lyr0 items: [o1, o2, tid, pid, fpid]
    const struct map_layer *l0 = map_layer_c(m, lyr0, nullptr);
    map_id init_order[] = { o1, o2, tid, pid, fpid };
    require(session_test_layer_order_eq(l0, init_order, 5));

    // Locked layer only -> returns false
    expect(!session_reorder_entities(&o3, 1, map_zorder_front));

    // Bring Forward on multi-select [o1, pid] -> [o2, o1, tid, fpid, pid]
    map_id z_sel[] = { o1, pid };
    expect(session_reorder_entities(z_sel, 2, map_zorder_forward));
    map_id exp_fwd[] = { o2, o1, tid, fpid, pid };
    expect(session_test_layer_order_eq(l0, exp_fwd, 5));

    // Send Backward on [pid] -> [o2, o1, tid, pid, fpid]
    expect(session_reorder_entities(&pid, 1, map_zorder_backward));
    map_id exp_bwd[] = { o2, o1, tid, pid, fpid };
    expect(session_test_layer_order_eq(l0, exp_bwd, 5));

    // Bring to Front on [o2, tid] -> [o1, pid, fpid, o2, tid]
    map_id z_sel2[] = { o2, tid };
    expect(session_reorder_entities(z_sel2, 2, map_zorder_front));
    map_id exp_front[] = { o1, pid, fpid, o2, tid };
    expect(session_test_layer_order_eq(l0, exp_front, 5));

    // Already at front -> returns false
    expect(!session_reorder_entities(&tid, 1, map_zorder_front));

    // Send to Back on [o2, tid] -> [o2, tid, o1, pid, fpid]
    expect(session_reorder_entities(z_sel2, 2, map_zorder_back));
    map_id exp_back[] = { o2, tid, o1, pid, fpid };
    expect(session_test_layer_order_eq(l0, exp_back, 5));

    // Undo back through all 4 Z-order commands
    session_undo();
    expect(session_test_layer_order_eq(l0, exp_front, 5));
    session_undo();
    expect(session_test_layer_order_eq(l0, exp_bwd, 5));
    session_undo();
    expect(session_test_layer_order_eq(l0, exp_fwd, 5));
    session_undo();
    expect(session_test_layer_order_eq(l0, init_order, 5));
    session_redo();
    expect(session_test_layer_order_eq(l0, exp_fwd, 5));

    session_test_end(&log);
}


// -----------------------------------------------------------------------------
// tests: groups, prefabs, delete cascade, empty-group cleanup & del_layer
// -----------------------------------------------------------------------------

static void t_session_groups_prefab_delete_and_layers(void)
{
    struct session_test_log log = {0};
    session_test_begin(&log, str_nil());

    struct map *m = session_map();
    map_id lvl0 = m->active_level;
    const struct map_level *lvl = map_level_c(m, lvl0);
    map_id lyr0 = lvl->layers.v[0].id;
    map_id lyr1 = lvl->layers.v[1].id;

    locus_cleanup(map_object_free) struct map_object o1_s =
        session_test_make_obj(make_pt(2.0, 2.0), str_lit("A"), str_lit("fs:d/a.png"));
    locus_cleanup(map_object_free) struct map_object o2_s =
        session_test_make_obj(make_pt(4.0, 2.0), str_lit("B"), str_lit("fs:d/b.png"));
    locus_cleanup(map_text_free) struct map_text t1_s =
        session_test_make_text(make_pt(3.0, 3.0), str_lit("Note"));
    locus_cleanup(map_wall_free) struct map_wall w1_s =
        session_test_make_wall(make_pt(1.0, 1.0), make_pt(5.0, 1.0), str_lit("fs:d/w.png"));

    map_id o1 = session_add_object(lyr0, &o1_s);
    map_id o2 = session_add_object(lyr1, &o2_s);
    map_id t1 = session_add_text(lyr1, &t1_s);
    map_id w1 = session_add_wall(lyr0, &w1_s);
    require(o1 && o2 && t1 && w1);

    locus_cleanup(map_portal_free) struct map_portal hp_s =
        session_test_make_hosted_portal(w1, 0, 0.5, str_lit("fs:d/door.png"));
    map_id hp = session_add_portal(lyr0, &hp_s);
    require(hp);

    // Group sub = [o2, t1]
    map_id sub_sel[] = { o2, t1 };
    session_select_set(sub_sel, 2);
    map_id g_sub = session_group_selection(str_lit("Inner"), map_id_nil);
    require(expect_ne(g_sub, map_id_nil));
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], g_sub);

    // Rename group + undo/redo
    expect(session_rename_group(g_sub, str_lit("InnerRenamed")));
    expect(str_eq(strbuf_str(&map_group_get_c(m, g_sub)->name), str_lit("InnerRenamed")));
    session_undo();
    expect(str_eq(strbuf_str(&map_group_get_c(m, g_sub)->name), str_lit("Inner")));
    session_redo();
    expect(str_eq(strbuf_str(&map_group_get_c(m, g_sub)->name), str_lit("InnerRenamed")));

    // Group root = [g_sub, o1, w1] (hosted portal hp automatically follows w1!)
    map_id root_sel[] = { g_sub, o1, w1 };
    session_select_set(root_sel, 3);
    map_id g_root = session_group_selection(str_lit("Outer"), map_id_nil);
    require(expect_ne(g_root, map_id_nil));
    expect_eq(map_entity_group_id(m, hp), g_root);
    expect_eq(map_entity_group_id(m, g_sub), g_root);
    expect(map_validate(m));

    // Move g_root + member o1 -> shared descendant o1 & o2 moved exactly once!
    struct pt orig_o1 = map_object_get_c(m, o1)->pos;
    struct pt orig_o2 = map_object_get_c(m, o2)->pos;
    map_id mv_ids[] = { g_root, o1, o2 };
    expect(session_move_entities(mv_ids, 3, 2.5, -1.0, 0));
    expect_near(map_object_get_c(m, o1)->pos.x, orig_o1.x + 2.5, 1e-9);
    expect_near(map_object_get_c(m, o2)->pos.x, orig_o2.x + 2.5, 1e-9);
    expect(map_validate(m));
    session_undo();
    expect_near(map_object_get_c(m, o1)->pos.x, orig_o1.x, 1e-9);

    // Layer move supports object/text and skips group cleanly
    map_id lm_ids[] = { g_root, o1 };
    expect(session_set_entities_layer(lm_ids, 2, lyr1));
    expect_eq(map_entity_layer_id(m, o1), lyr1);
    session_undo();
    expect_eq(map_entity_layer_id(m, o1), lyr0);

    // Ungroup both nested groups at once -> children selected, undo restores exact hierarchy!
    map_id ug_sel[] = { g_root, g_sub };
    session_select_set(ug_sel, 2);
    expect(session_ungroup_selection());
    expect_null(map_group_get_c(m, g_root));
    expect_null(map_group_get_c(m, g_sub));
    expect_eq(map_entity_group_id(m, o2), map_id_nil);
    expect_eq(session_select_count(), 5U);
    expect(map_validate(m));

    session_undo();
    expect_not_null(map_group_get_c(m, g_root));
    expect_not_null(map_group_get_c(m, g_sub));
    expect_eq(map_entity_group_id(m, o2), g_sub);
    expect_eq(map_entity_group_id(m, g_sub), g_root);
    expect(map_validate(m));

    // Deleting all members of g_sub prunes empty g_sub automatically; undo restores g_sub!
    map_id del_sub_mems[] = { o2, t1 };
    expect(session_del_entities(del_sub_mems, 2));
    expect_null(map_object_get_c(m, o2));
    expect_null(map_text_get_c(m, t1));
    expect_null(map_group_get_c(m, g_sub));
    expect_not_null(map_group_get_c(m, g_root));
    expect(map_validate(m));

    session_undo();
    expect_not_null(map_group_get_c(m, g_sub));
    expect_not_null(map_object_get_c(m, o2));
    expect_not_null(map_text_get_c(m, t1));
    expect_eq(map_entity_group_id(m, o2), g_sub);
    expect_eq(map_entity_group_id(m, g_sub), g_root);
    expect(map_validate(m));

    // Deleting g_root deletes entire nested subtree (including hp); undo restores!
    expect(session_del_entities(&g_root, 1));
    expect_null(map_group_get_c(m, g_root));
    expect_null(map_group_get_c(m, g_sub));
    expect_null(map_object_get_c(m, o1));
    expect_null(map_object_get_c(m, o2));
    expect_null(map_portal_get_c(m, hp));
    expect(map_validate(m));

    session_undo();
    expect_not_null(map_group_get_c(m, g_root));
    expect_not_null(map_group_get_c(m, g_sub));
    expect_not_null(map_object_get_c(m, o1));
    expect_not_null(map_portal_get_c(m, hp));
    expect(map_validate(m));

    // Capture g_root as bundle -> stamp_prefab wraps/selects group; 1 undo deletes, redo keeps exact IDs!
    locus_cleanup(map_bundle_free) struct map_bundle bundle = {0};
    require(map_bundle_capture(m, &g_root, 1, true, &bundle));
    strbuf_set(&bundle.name, str_lit("StampedPref"));
    map_id stamped_g = session_stamp_prefab(&bundle, (struct map_bundle_stamp_opts) {
        .pos = make_pt(12.0, 12.0),
        .scale = 1.0,
    });
    require(expect_ne(stamped_g, map_id_nil));
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], stamped_g);
    locus_cleanup(arr_cleanup) map_id_arr stamped_leaves = {0};
    map_group_collect_leaves(m, stamped_g, &stamped_leaves);
    expect_eq(stamped_leaves.len, 5U);
    map_id first_leaf_id = stamped_leaves.v[0];
    expect(map_validate(m));

    session_undo();
    expect_null(map_group_get_c(m, stamped_g));
    expect_eq(map_entity_kind(m, first_leaf_id), map_kind_nil);
    expect(map_validate(m));

    session_redo();
    expect_not_null(map_group_get_c(m, stamped_g));
    expect_ne(map_entity_kind(m, first_leaf_id), map_kind_nil);
    expect(map_validate(m));

    // session_del_layer snapshots & restores objects, texts, and pruned empty groups!
    locus_cleanup(map_object_free) struct map_object lo_s =
        session_test_make_obj(make_pt(9.0, 9.0), str_lit("LyrObj"), str_lit("fs:d/lo.png"));
    locus_cleanup(map_text_free) struct map_text lt_s =
        session_test_make_text(make_pt(9.5, 9.5), str_lit("LyrTxt"));
    map_id lyr2 = lvl->layers.v[2].id;
    map_id lo = session_add_object(lyr2, &lo_s);
    map_id lt = session_add_text(lyr2, &lt_s);
    map_id lg_sel[] = { lo, lt };
    session_select_set(lg_sel, 2);
    map_id lg = session_group_selection(str_lit("LyrOnlyGroup"), map_id_nil);
    require(lo && lt && lg);

    expect(session_del_layer(lyr2));
    expect_null(map_layer_c(m, lyr2, nullptr));
    expect_null(map_object_get_c(m, lo));
    expect_null(map_text_get_c(m, lt));
    expect_null(map_group_get_c(m, lg));
    expect(map_validate(m));

    session_undo();
    expect_not_null(map_layer_c(m, lyr2, nullptr));
    expect_not_null(map_object_get_c(m, lo));
    expect_not_null(map_text_get_c(m, lt));
    expect_not_null(map_group_get_c(m, lg));
    expect_eq(map_entity_group_id(m, lo), lg);
    expect(map_validate(m));

    // Group selection rejects splitting a wall from a hosted portal sitting in a child group;
    // ungroup rejects splitting an intermediate group whose wall hosts a portal in a child group;
    // grouping [g_sub_w, hp_outer] succeeds when g_sub_w holds the host wall.
    locus_cleanup(map_wall_free) struct map_wall ws_s =
        session_test_make_wall(make_pt(2.0, 8.0), make_pt(6.0, 8.0), str_lit("fs:d/ws.png"));
    map_id ws = session_add_wall(lyr0, &ws_s);
    require(ws);
    locus_cleanup(map_portal_free) struct map_portal hpc_s =
        session_test_make_hosted_portal(ws, 0, 0.3, str_lit("fs:d/hpc.png"));
    locus_cleanup(map_portal_free) struct map_portal hpo_s =
        session_test_make_hosted_portal(ws, 0, 0.7, str_lit("fs:d/hpo.png"));
    map_id hpc = session_add_portal(lyr0, &hpc_s);
    map_id hpo = session_add_portal(lyr0, &hpo_s);
    require(hpc && hpo);

    session_select_set((map_id[]) { ws, hpc, hpo }, 3);
    map_id g_top = session_group_selection(str_lit("TopSplit"), map_id_nil);
    require(g_top);
    session_select_set((map_id[]) { hpc }, 1);
    map_id g_child = session_group_selection(str_lit("ChildPortal"), g_top);
    require(g_child);

    // Grouping only [ws] under g_top would leave hpc in sibling g_child -> rejected cleanly.
    session_select_set((map_id[]) { ws }, 1);
    expect_eq(session_group_selection(str_lit("BadSplit"), g_top), map_id_nil);
    expect_eq(map_entity_group_id(m, ws), g_top);
    expect(map_validate(m));

    // Wrap [ws, g_child] into non-root intermediate group g_mid under g_top, then test ungroup rejection.
    session_select_set((map_id[]) { ws, g_child }, 2);
    map_id g_mid = session_group_selection(str_lit("MidSplit"), g_top);
    require(g_mid);
    session_select_set((map_id[]) { g_mid }, 1);
    expect(!session_ungroup_selection());
    expect_not_null(map_group_get_c(m, g_mid));
    expect(map_validate(m));

    // Grouping [g_sub_w, hp2] where g_sub_w holds w2 and hp2 is at root level -> succeeds.
    locus_cleanup(map_wall_free) struct map_wall w2_s =
        session_test_make_wall(make_pt(2.0, 10.0), make_pt(6.0, 10.0), str_lit("fs:d/w2.png"));
    map_id w2 = session_add_wall(lyr0, &w2_s);
    require(w2);
    session_select_set((map_id[]) { w2 }, 1);
    map_id g_sub_w = session_group_selection(str_lit("WallSub"), map_id_nil);
    require(g_sub_w);

    locus_cleanup(map_portal_free) struct map_portal hp2_s =
        session_test_make_hosted_portal(w2, 0, 0.5, str_lit("fs:d/hp2.png"));
    map_id hp2 = session_add_portal(lyr0, &hp2_s);
    require(hp2);
    expect_eq(map_entity_group_id(m, hp2), map_id_nil);

    session_select_set((map_id[]) { g_sub_w, hp2 }, 2);
    map_id g_wrap = session_group_selection(str_lit("WrapSubAndPortal"), map_id_nil);
    require(expect_ne(g_wrap, map_id_nil));
    expect_eq(map_entity_group_id(m, g_sub_w), g_wrap);
    expect_eq(map_entity_group_id(m, hp2), g_wrap);
    expect(map_validate(m));

    session_test_end(&log);
}


// -----------------------------------------------------------------------------
// tests: universal clipboard (copy, cut, paste, duplicate) across ALL kinds
// -----------------------------------------------------------------------------

static void t_session_clipboard_all_kinds(void)
{
    struct session_test_log log = {0};
    session_test_begin(&log, str_nil());

    struct map *m = session_map();
    map_id lvl0 = m->active_level;
    const struct map_level *l0 = map_level_c(m, lvl0);
    map_id lyr0 = l0->layers.v[0].id;
    map_id lyr1 = l0->layers.v[1].id;
    expect(!session_clipboard_has_data());

    // Build all entity kinds: Area (+ wall_op + hosted portal), Path, Wall (+ hosted portal),
    // freestanding Portal, Object, Text, and nested Group.
    struct map_area a_src = map_area_default();
    struct map_curve rc = {0};
    require(map_area_shape_rect(make_pt(1.0, 1.0), make_pt(4.0, 4.0), &rc));
    uint32_t r1 = map_area_add_ring(&a_src, &rc);
    map_curve_free(&rc);
    struct map_area_op fop = map_area_op_default(map_area_op_floor);
    map_asset_ref_set(&fop.floor.asset, str_lit("fs:d/floor.png"), 256, 256);
    fop.layer_id = lyr0;
    arr_push(&a_src.ops, fop);
    struct map_area_op wop = map_area_op_default(map_area_op_wall);
    map_asset_ref_set(&wop.wall.asset, str_lit("fs:d/wall.png"), 256, 64);
    wop.layer_id = lyr1;
    arr_push(&a_src.ops, wop);
    map_id aid = session_add_area(lvl0, &a_src);
    map_area_free(&a_src);
    require(aid);
    map_id wop_id = map_area_get_c(m, aid)->ops.v[1].id;
    struct map_portal area_ptl_s = session_test_make_hosted_portal(
            wop_id, 0, 0.5, str_lit("fs:d/door.png"));
    area_ptl_s.host.ring = r1;
    map_id area_ptl = session_add_portal(lyr1, &area_ptl_s);
    map_portal_free(&area_ptl_s);

    locus_cleanup(map_path_free) struct map_path p_s =
        session_test_make_path(make_pt(5.0, 1.0), make_pt(7.0, 2.0), str_lit("fs:d/p.png"));
    locus_cleanup(map_wall_free) struct map_wall w_s =
        session_test_make_wall(make_pt(5.0, 3.0), make_pt(8.0, 3.0), str_lit("fs:d/w.png"));
    locus_cleanup(map_portal_free) struct map_portal fp_s =
        session_test_make_free_portal(make_pt(6.0, 4.0), str_lit("fs:d/win.png"));
    locus_cleanup(map_object_free) struct map_object o_s =
        session_test_make_obj(make_pt(6.5, 5.0), str_lit("Chair"), str_lit("fs:d/chair.png"));
    locus_cleanup(map_text_free) struct map_text t_s =
        session_test_make_text(make_pt(6.5, 6.0), str_lit("Room"));

    map_id pid = session_add_path(lyr0, &p_s);
    map_id wid = session_add_wall(lyr1, &w_s);
    map_id fpid = session_add_portal(lyr0, &fp_s);
    map_id oid = session_add_object(lyr1, &o_s);
    map_id tid = session_add_text(lyr0, &t_s);
    require(area_ptl && pid && wid && fpid && oid && tid);

    locus_cleanup(map_portal_free) struct map_portal wp_s =
        session_test_make_hosted_portal(wid, 0, 0.5, str_lit("fs:d/gate.png"));
    map_id wpid = session_add_portal(lyr1, &wp_s);
    require(wpid);

    // Nested group: inner = [oid, tid]; outer = [inner, wid, wpid]
    session_select_set((map_id[]) { oid, tid }, 2);
    map_id g_in = session_group_selection(str_lit("Sub"), map_id_nil);
    session_select_set((map_id[]) { g_in, wid, wpid }, 3);
    map_id g_out = session_group_selection(str_lit("Top"), map_id_nil);
    require(g_in && g_out);

    // Copy all entities across all kinds
    map_id all_top[] = { aid, pid, fpid, g_out };
    expect(session_clipboard_copy(all_top, array_len(all_top)));
    expect(session_clipboard_has_data());

    // Duplicate without clobbering clipboard -> 1 undo step, selects duplicated top-level IDs
    size_t areas_before = l0->areas.len;
    size_t groups_before = l0->groups.len;
    expect(session_clipboard_duplicate((map_id[]) { g_out }, 1));
    expect_eq(l0->groups.len, groups_before + 2U);
    expect_eq(session_select_count(), 1U);
    map_id dup_g = session_select_ids()[0];
    expect_ne(dup_g, g_out);
    expect_eq(map_id_kind(dup_g), map_kind_group);
    session_undo();
    expect_eq(l0->groups.len, groups_before);

    // Paste on same level at explicit world_pos -> preserves original layers, 1 undo step
    expect(session_clipboard_paste(true, make_pt(20.0, 20.0)));
    expect_eq(l0->areas.len, areas_before + 1U);
    expect_eq(l0->groups.len, groups_before + 2U);
    expect_eq(session_select_count(), 4U);
    expect(map_validate(m));

    // Find pasted entities by kind (bundle_stamp emits groups before areas/leaves)
    map_id pasted_area = map_id_nil, pasted_path = map_id_nil, pasted_grp = map_id_nil;
    for (size_t i = 0; i < session_select_count(); ++i) {
        map_id sid = session_select_ids()[i];
        enum map_kind sk = map_id_kind(sid);
        if (sk == map_kind_area) pasted_area = sid;
        else if (sk == map_kind_path) pasted_path = sid;
        else if (sk == map_kind_group) pasted_grp = sid;
    }
    require(pasted_area && pasted_path && pasted_grp);
    expect_eq(map_entity_layer_id(m, pasted_path), lyr0);
    expect_eq(map_area_get_c(m, pasted_area)->ops.v[1].layer_id, lyr1);
    locus_cleanup(arr_cleanup) map_id_arr p_leaves = {0};
    map_group_collect_leaves(m, pasted_grp, &p_leaves);
    expect_eq(p_leaves.len, 4U);

    session_undo();
    expect_eq(l0->areas.len, areas_before);
    expect_eq(l0->groups.len, groups_before);
    expect(map_validate(m));
    session_redo();
    expect_eq(l0->areas.len, areas_before + 1U);
    session_undo();

    // Verify pasted path kept lyr0 and pasted group's wall kept lyr1
    // Also verify same-level prefer_src_layer_id distinguishes layers sharing a name.
    struct map_layer_def dup_def = {
        .name = strbuf_clone(&l0->layers.v[0].name),
        .visible = true, .printable = true,
    };
    map_id lyr_dup = session_add_layer(lvl0, &dup_def, l0->layers.len);
    map_layer_def_free(&dup_def);
    require(lyr_dup);
    locus_cleanup(map_object_free) struct map_object dup_o_s =
        session_test_make_obj(make_pt(2.0, 2.0), str_lit("DupLyr"), str_lit("fs:d/dl.png"));
    map_id dup_o = session_add_object(lyr_dup, &dup_o_s);
    require(dup_o);
    expect(session_clipboard_copy(&dup_o, 1));
    expect(session_clipboard_paste(true, make_pt(15.0, 15.0)));
    expect_eq(session_select_count(), 1U);
    expect_eq(map_entity_layer_id(m, session_select_ids()[0]), lyr_dup);
    session_undo();

    // Restore original all_top clipboard for cross-level paste test
    expect(session_clipboard_copy(all_top, array_len(all_top)));

    // Cross-level paste: add Level 2 with custom layer matching lyr1's name
    map_id lvl2 = session_add_level(str_lit("Upper"), 1);
    require(expect_ne(lvl2, map_id_nil));
    const struct map_level *l2 = map_level_c(m, lvl2);
    expect(session_clipboard_paste(false, make_pt(0, 0)));
    expect_eq(l2->areas.len, 1U);
    expect_eq(l2->groups.len, 2U);
    expect(map_validate(m));

    // Switch back to lvl0 & test Cut skipping locked layer
    expect(session_set_active_level(lvl0));
    expect(session_set_layer_locked(lyr0, true));
    // Cut [pid (locked), fpid (locked), g_out (has tid on locked lyr0)] -> all locked -> false!
    expect(!session_clipboard_cut((map_id[]) { pid, fpid, g_out }, 3));
    expect(session_set_layer_locked(lyr0, false));

    // Cut [pid, fpid] -> copies & deletes in 1 undo step
    expect(session_clipboard_cut((map_id[]) { pid, fpid }, 2));
    expect_null(map_path_get_c(m, pid));
    expect_null(map_portal_get_c(m, fpid));
    session_undo();
    expect_not_null(map_path_get_c(m, pid));
    expect_not_null(map_portal_get_c(m, fpid));

    // Paste across session_reset_map() matches by layer_name rather than ABA-aliased level_id.
    session_reset_map(nullptr);
    struct map *m1 = session_map();
    map_id old_lvl0 = m1->active_level;
    struct map_layer_def c_def = {
        .name = strbuf_from(str_lit("Custom Floor")),
        .visible = true, .printable = true,
    };
    map_id old_custom_lyr = session_add_layer(
            old_lvl0, &c_def, map_active_level_c(m1)->layers.len);
    require(old_custom_lyr);
    locus_cleanup(map_object_free) struct map_object c_obj_s =
        session_test_make_obj(make_pt(3.0, 3.0), str_lit("CustomObj"), str_lit("fs:d/co.png"));
    map_id c_obj = session_add_object(old_custom_lyr, &c_obj_s);
    require(c_obj);
    expect(session_clipboard_copy(&c_obj, 1));

    session_reset_map(nullptr);
    struct map *m2 = session_map();
    expect_eq(m2->active_level, old_lvl0); // Verify numeric level_id collides (ABA)
    struct map_layer_def spacer_def = {
        .name = strbuf_from(str_lit("Spacer")),
        .visible = true, .printable = true,
    };
    map_id spacer_lyr = session_add_layer(
            m2->active_level, &spacer_def, map_active_level_c(m2)->layers.len);
    map_id new_custom_lyr = session_add_layer(
            m2->active_level, &c_def, map_active_level_c(m2)->layers.len);
    map_layer_def_free(&spacer_def);
    map_layer_def_free(&c_def);
    require(spacer_lyr && new_custom_lyr);
    expect_eq(spacer_lyr, old_custom_lyr); // Verify numeric layer_id also collides (ABA)
    expect_ne(new_custom_lyr, old_custom_lyr);

    expect(session_clipboard_paste(true, make_pt(4.0, 4.0)));
    expect_eq(session_select_count(), 1U);
    expect_eq(map_entity_layer_id(m2, session_select_ids()[0]), new_custom_lyr);
    expect(map_validate(m2));

    session_test_end(&log);
}


// -----------------------------------------------------------------------------
// tests: scatter bake, object pick & stamp set
// -----------------------------------------------------------------------------

static void t_session_scatter_bake_and_object_pick(void)
{
    struct session_test_log log = {0};
    session_test_begin(&log, str_nil());

    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
            test_tmp_dir_open("/tmp/locus_sess_obj_XXXXXX");
    require(tmp.ok);

    struct str root = make_str_cstr(tmp.path);
    session_test_write_png(test_loc_here(), root, "textures/objects/barrel.png", make_rgba(140, 90, 50, 255));
    session_test_write_png(test_loc_here(), root, "textures/objects/crate.png", make_rgba(180, 140, 80, 255));

    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .default_root = root,
        .no_default_root = true,
    });
    require(assets_db_scan_sync(db));
    session_set_assets_db(db);

    asset_id id_barrel = assets_uri_id(str_lit("fs:default/textures/objects/barrel.png"));
    asset_id id_crate = assets_uri_id(str_lit("fs:default/textures/objects/crate.png"));

    struct map *m = session_map();
    map_id lvl0 = m->active_level;
    const struct map_level *lvl = map_level_c(m, lvl0);
    map_id lyr0 = lvl->layers.v[0].id;

    // Area with Scatter op
    struct map_area src = map_area_default();
    struct map_curve rc = {0};
    require(map_area_shape_rect(make_pt(2.0, 2.0), make_pt(10.0, 10.0), &rc));
    (void) map_area_add_ring(&src, &rc);
    map_curve_free(&rc);
    map_id aid = session_add_area(lvl0, &src);
    map_area_free(&src);
    require(aid);

    struct map_area_op sop = map_area_op_default(map_area_op_scatter);
    strbuf_set(&sop.name, str_lit("Barrels"));
    sop.scatter.density = 1.0;
    sop.scatter.seed = 42ULL;
    map_id sop_id = session_add_area_op(aid, lyr0, &sop);
    map_area_op_free(&sop);
    require(sop_id);

    // 0-item scatter bake returns false without deleting op
    expect(!session_detach_area_op(sop_id, nullptr));
    expect_not_null(map_area_op_get_c(m, sop_id, nullptr));

    // Populate palette & bake -> removes op, inserts objects on lyr0, wraps in group, selects it!
    struct map_area_op sop2 = map_area_op_clone(map_area_op_get_c(m, sop_id, nullptr));
    struct map_scatter_entry se = { .weight = 1.0 };
    map_asset_ref_set(&se.asset, str_lit("fs:default/textures/objects/barrel.png"), 32, 32);
    arr_push(&sop2.scatter.palette, se);
    expect(session_set_area_op_props(sop_id, &sop2, str_lit("Palette"), 0));
    map_area_op_free(&sop2);

    locus_cleanup(arr_cleanup) map_id_arr baked = {0};
    expect(session_detach_area_op(sop_id, &baked));
    expect_eq(baked.len, 1U);
    map_id sg = baked.v[0];
    expect_eq(map_id_kind(sg), map_kind_group);
    expect(str_eq(strbuf_str(&map_group_get_c(m, sg)->name), str_lit("Barrels")));
    expect_null(map_area_op_get_c(m, sop_id, nullptr));
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], sg);
    expect_gt(lvl->objects.len, 0U);
    expect_eq(map_entity_layer_id(m, lvl->objects.v[0].id), lyr0);
    expect(map_validate(m));

    size_t baked_objs = lvl->objects.len;
    session_undo();
    expect_not_null(map_area_op_get_c(m, sop_id, nullptr));
    expect_null(map_group_get_c(m, sg));
    expect_eq(lvl->objects.len, 0U);
    expect(map_validate(m));

    session_redo();
    expect_null(map_area_op_get_c(m, sop_id, nullptr));
    expect_not_null(map_group_get_c(m, sg));
    expect_eq(lvl->objects.len, baked_objs);
    expect(map_validate(m));

    // Object entity pick + apply + undo
    map_id oid = lvl->objects.v[0].id;
    expect(session_pick_begin_entities(&oid, 1, asset_kind_object));
    expect(session_pick_preview_asset(id_crate));
    struct map_asset_ref preview_ref = {0};
    expect(session_pick_entity_asset(oid, &preview_ref));
    expect_eq(preview_ref.asset_id, id_crate);
    map_asset_ref_free(&preview_ref);

    expect(session_pick_apply());
    expect_eq(map_object_get_c(m, oid)->asset.asset_id, id_crate);
    session_undo();
    expect_eq(map_object_get_c(m, oid)->asset.asset_id, id_barrel);

    // Stamp set API & topic emission
    size_t ss_len = 0;
    expect_eq(session_stamp_set_ids(&ss_len), nullptr);
    expect_eq(ss_len, 0U);

    session_test_log_reset(&log);
    expect(session_stamp_set_toggle(id_barrel));
    expect_eq(log.topics, session_topic_assets);
    expect(session_stamp_set_has(id_barrel));
    expect(!session_stamp_set_has(id_crate));
    expect(session_stamp_set_toggle(id_crate));
    expect_not_null(session_stamp_set_ids(&ss_len));
    expect_eq(ss_len, 2U);

    expect(!session_stamp_set_toggle(id_barrel));
    expect(!session_stamp_set_has(id_barrel));
    (void) session_stamp_set_ids(&ss_len);
    expect_eq(ss_len, 1U);

    asset_id set_both[] = { id_barrel, id_crate, id_barrel };
    session_stamp_set_set(set_both, 3);
    (void) session_stamp_set_ids(&ss_len);
    expect_eq(ss_len, 2U);

    session_test_log_reset(&log);
    session_stamp_set_set(set_both, 3); // Unchanged -> no topic emit
    expect_eq(log.topics, session_topic_nil);

    session_stamp_set_clear();
    expect_eq(log.topics, session_topic_assets);
    (void) session_stamp_set_ids(&ss_len);
    expect_eq(ss_len, 0U);

    // session_pick_begin_stamp_set() survives undo/redo/entity-add/level-switch cleanly.
    expect(session_pick_begin_stamp_set());
    expect_eq(session_pick_kind(), session_pick_stamp_set);
    expect(session_pick_toggle_asset(id_barrel));
    expect(session_pick_has_asset(id_barrel));

    locus_cleanup(map_object_free) struct map_object extra_o_s =
        session_test_make_obj(make_pt(1.0, 1.0), str_lit("Extra"), str_lit("fs:default/textures/objects/crate.png"));
    map_id extra_o = session_add_object(lyr0, &extra_o_s);
    require(extra_o);
    expect_eq(session_pick_kind(), session_pick_stamp_set);
    session_undo();
    expect_eq(session_pick_kind(), session_pick_stamp_set);
    session_redo();
    expect_eq(session_pick_kind(), session_pick_stamp_set);

    map_id lvl2 = session_add_level(str_lit("Floor2"), 1);
    require(lvl2);
    expect(session_set_active_level(lvl2));
    expect_eq(session_pick_kind(), session_pick_stamp_set);
    expect(session_pick_has_asset(id_barrel));

    expect(session_pick_apply());
    expect_eq(session_pick_kind(), session_pick_nil);
    expect(session_stamp_set_has(id_barrel));

    expect(session_pick_begin_stamp_set());
    expect(session_pick_toggle_asset(id_crate));
    expect(session_pick_has_asset(id_crate));
    session_pick_cancel();
    expect_eq(session_pick_kind(), session_pick_nil);
    expect(!session_stamp_set_has(id_crate));
    expect(session_stamp_set_has(id_barrel));

    // session_set_{paths,walls,portals}_props() preserve group_id even when caller
    // passes fresh structs with group_id = 0.
    expect(session_set_active_level(lvl0));
    locus_cleanup(map_path_free) struct map_path gp_s =
        session_test_make_path(make_pt(1.0, 1.0), make_pt(4.0, 1.0), str_lit("fs:default/textures/objects/barrel.png"));
    locus_cleanup(map_wall_free) struct map_wall gw_s =
        session_test_make_wall(make_pt(1.0, 3.0), make_pt(4.0, 3.0), str_lit("fs:default/textures/objects/barrel.png"));
    locus_cleanup(map_portal_free) struct map_portal gfp_s =
        session_test_make_free_portal(make_pt(2.0, 4.0), str_lit("fs:default/textures/objects/crate.png"));
    map_id g_path = session_add_path(lyr0, &gp_s);
    map_id g_wall = session_add_wall(lyr0, &gw_s);
    map_id g_ptl = session_add_portal(lyr0, &gfp_s);
    require(g_path && g_wall && g_ptl);

    session_select_set((map_id[]) { g_path, g_wall, g_ptl }, 3);
    map_id prop_grp = session_group_selection(str_lit("PropGrp"), map_id_nil);
    require(prop_grp);

    size_t h_noop = hist_count(session_hist());
    locus_cleanup(map_path_free) struct map_path p_edit = map_path_clone(map_path_get_c(m, g_path));
    locus_cleanup(map_wall_free) struct map_wall w_edit = map_wall_clone(map_wall_get_c(m, g_wall));
    locus_cleanup(map_portal_free) struct map_portal ptl_edit = map_portal_clone(map_portal_get_c(m, g_ptl));
    p_edit.group_id = map_id_nil;
    w_edit.group_id = map_id_nil;
    ptl_edit.group_id = map_id_nil;

    // Difference only in group_id -> no-op (no history entry)
    expect(session_set_paths_props(&g_path, 1, &p_edit, str_nil(), 0));
    expect(session_set_walls_props(&g_wall, 1, &w_edit, str_nil(), 0));
    expect(session_set_portals_props(&g_ptl, 1, &ptl_edit, str_nil(), 0));
    expect_eq(hist_count(session_hist()), h_noop);

    // Real prop edits with group_id = 0 preserve group_id across apply/undo/redo
    p_edit.style.scale = 1.75;
    w_edit.style.scale = 1.35;
    ptl_edit.scale = 1.5;
    expect(session_set_paths_props(&g_path, 1, &p_edit, str_nil(), 0));
    expect(session_set_walls_props(&g_wall, 1, &w_edit, str_nil(), 0));
    expect(session_set_portals_props(&g_ptl, 1, &ptl_edit, str_nil(), 0));
    expect_eq(map_entity_group_id(m, g_path), prop_grp);
    expect_eq(map_entity_group_id(m, g_wall), prop_grp);
    expect_eq(map_entity_group_id(m, g_ptl), prop_grp);
    expect_near(map_path_get_c(m, g_path)->style.scale, 1.75, 1e-9);
    expect_near(map_wall_get_c(m, g_wall)->style.scale, 1.35, 1e-9);
    expect_near(map_portal_get_c(m, g_ptl)->scale, 1.5, 1e-9);
    expect(map_validate(m));

    session_undo();
    session_undo();
    session_undo();
    expect_eq(map_entity_group_id(m, g_path), prop_grp);
    expect_eq(map_entity_group_id(m, g_wall), prop_grp);
    expect_eq(map_entity_group_id(m, g_ptl), prop_grp);
    expect(map_validate(m));

    session_redo();
    session_redo();
    session_redo();
    expect_eq(map_entity_group_id(m, g_path), prop_grp);
    expect_eq(map_entity_group_id(m, g_wall), prop_grp);
    expect_eq(map_entity_group_id(m, g_ptl), prop_grp);
    expect(map_validate(m));

    session_test_end(&log);
}


// -----------------------------------------------------------------------------
// tests: cross-layer & exact Z-order move
// -----------------------------------------------------------------------------

static void t_session_move_entities_to_layer_pos(void)
{
    struct session_test_log log = {0};
    session_test_begin(&log, str_nil());

    struct map *m = session_map();
    const struct map_level *lvl = map_active_level_c(m);
    map_id lyr0 = lvl->layers.v[0].id;
    map_id lyr1 = lvl->layers.v[1].id;
    map_id lyr2 = lvl->layers.v[2].id;

    locus_cleanup(map_object_free) struct map_object o1_s =
        session_test_make_obj(make_pt(1.0, 1.0), str_lit("O1"), str_lit("fs:d/o1.png"));
    locus_cleanup(map_object_free) struct map_object o2_s =
        session_test_make_obj(make_pt(2.0, 1.0), str_lit("O2"), str_lit("fs:d/o2.png"));
    locus_cleanup(map_path_free) struct map_path p1_s =
        session_test_make_path(make_pt(1.0, 2.0), make_pt(4.0, 2.0), str_lit("fs:d/p1.png"));
    locus_cleanup(map_wall_free) struct map_wall w1_s =
        session_test_make_wall(make_pt(1.0, 3.0), make_pt(4.0, 3.0), str_lit("fs:d/w1.png"));
    locus_cleanup(map_object_free) struct map_object o3_s =
        session_test_make_obj(make_pt(3.0, 1.0), str_lit("O3"), str_lit("fs:d/o3.png"));

    map_id o1 = session_add_object(lyr0, &o1_s);
    map_id o2 = session_add_object(lyr0, &o2_s);
    map_id p1 = session_add_path(lyr0, &p1_s);
    map_id w1 = session_add_wall(lyr1, &w1_s);
    map_id o3 = session_add_object(lyr1, &o3_s);
    require(o1 && o2 && p1 && w1 && o3);

    locus_cleanup(map_portal_free) struct map_portal hp_s =
        session_test_make_hosted_portal(w1, 0, 0.5, str_lit("fs:d/door.png"));
    map_id hp = session_add_portal(lyr1, &hp_s);
    require(hp);

    const struct map_layer *l0 = map_layer_c(m, lyr0, nullptr);
    const struct map_layer *l1 = map_layer_c(m, lyr1, nullptr);
    require(session_test_layer_order_eq(l0, (map_id[]) { o1, o2, p1 }, 3));
    require(session_test_layer_order_eq(l1, (map_id[]) { w1, o3 }, 2));

    // 1. Same-layer reorder: move o1 (at 0) to insert_ix = 2 -> [o2, o1, p1], 1-step undo.
    size_t h0 = hist_count(session_hist());
    expect(session_move_entities_to_layer_pos(&o1, 1, lyr0, 2));
    expect_eq(hist_count(session_hist()), h0 + 1U);
    expect(session_test_layer_order_eq(l0, (map_id[]) { o2, o1, p1 }, 3));
    session_undo();
    expect(session_test_layer_order_eq(l0, (map_id[]) { o1, o2, p1 }, 3));
    session_redo();
    expect(session_test_layer_order_eq(l0, (map_id[]) { o2, o1, p1 }, 3));

    // 2. Cross-layer move to exact slot: move [w1, o3] from lyr1 onto lyr0 at insert_ix = 1
    //    -> [o2, w1, o3, o1, p1], cascading hosted portal hp, in ONE history step!
    size_t h1 = hist_count(session_hist());
    map_id cross_ids[] = { w1, o3, hp };
    expect(session_move_entities_to_layer_pos(cross_ids, 3, lyr0, 1));
    expect_eq(hist_count(session_hist()), h1 + 1U);
    expect_eq(map_entity_layer_id(m, w1), lyr0);
    expect_eq(map_entity_layer_id(m, o3), lyr0);
    expect_eq(map_entity_layer_id(m, hp), lyr0);
    expect_eq(l1->items.len, 0U);
    expect(session_test_layer_order_eq(l0, (map_id[]) { o2, w1, o3, o1, p1 }, 5));
    expect(map_validate(m));

    session_undo();
    expect_eq(map_entity_layer_id(m, w1), lyr1);
    expect_eq(map_entity_layer_id(m, o3), lyr1);
    expect_eq(map_entity_layer_id(m, hp), lyr1);
    expect(session_test_layer_order_eq(l0, (map_id[]) { o2, o1, p1 }, 3));
    expect(session_test_layer_order_eq(l1, (map_id[]) { w1, o3 }, 2));
    expect(map_validate(m));

    session_redo();
    expect(session_test_layer_order_eq(l0, (map_id[]) { o2, w1, o3, o1, p1 }, 5));
    expect_eq(map_entity_layer_id(m, hp), lyr0);

    // 3. Cross-layer move to top (SIZE_MAX), partial extraction undo, no-op, locked source/target.
    expect(session_move_entities_to_layer_pos((map_id[]) { o2, p1 }, 2, lyr1, SIZE_MAX));
    expect(session_test_layer_order_eq(l1, (map_id[]) { o2, p1 }, 2));
    expect(session_test_layer_order_eq(l0, (map_id[]) { w1, o3, o1 }, 3));

    // Partial extraction of middle item o3 from lyr0 -> lyr1, then undo restores [w1, o3, o1].
    expect(session_move_entities_to_layer_pos(&o3, 1, lyr1, 1));
    expect(session_test_layer_order_eq(l1, (map_id[]) { o2, o3, p1 }, 3));
    expect(session_test_layer_order_eq(l0, (map_id[]) { w1, o1 }, 2));
    session_undo();
    expect(session_test_layer_order_eq(l0, (map_id[]) { w1, o3, o1 }, 3));
    expect(session_test_layer_order_eq(l1, (map_id[]) { o2, p1 }, 2));

    // No-op same-layer reorder returns false and does not push a history node.
    size_t h_noop = hist_count(session_hist());
    expect(!session_move_entities_to_layer_pos(&o3, 1, lyr0, 1));
    expect_eq(hist_count(session_hist()), h_noop);

    // Locked target and locked source rejection.
    expect(session_set_layer_locked(lyr2, true));
    expect(!session_move_entities_to_layer_pos(&o1, 1, lyr2, 0));
    expect(session_set_layer_locked(lyr2, false));
    expect(session_set_layer_locked(lyr0, true));
    expect(!session_move_entities_to_layer_pos(&o1, 1, lyr2, 0));
    expect(session_set_layer_locked(lyr0, false));
    expect(!session_move_entities_to_layer_pos(&hp, 1, lyr2, 0));

    session_test_end(&log);
}
