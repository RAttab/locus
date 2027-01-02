/* test/map/objects_test.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void obj_cleanup_map(struct map **m)
{
    map_free(*m);
}

static void obj_cleanup_hist(struct hist_tree **h)
{
    hist_free(*h);
}

static void obj_cleanup_arr(map_object_arr *a)
{
    for (size_t i = 0; i < a->len; ++i)
        map_object_free(&a->v[i]);
    arr_free(a);
}

static struct map_curve obj_make_line(struct pt a, struct pt b)
{
    struct map_curve c = {0};
    map_curve_push(&c, a);
    map_curve_push(&c, b);
    return c;
}

static struct map_object obj_make_sample(
        struct str name, struct str uri, uint32_t w, uint32_t h,
        struct pt pos, double angle, double scale)
{
    struct map_object o = map_object_default();
    strbuf_set(&o.name, name);
    map_asset_ref_set(&o.asset, uri, w, h);
    o.pos = pos;
    o.angle = angle;
    o.scale = scale;
    return o;
}


// -----------------------------------------------------------------------------
// object & text lifecycle, OBB, transform, & resize undo
// -----------------------------------------------------------------------------

static void t_obj_object_lifecycle(void)
{
    locus_cleanup(map_object_free) struct map_object o = map_object_default();
    expect_near(o.scale, 1.0, 0.0);
    expect(rgba_eq(o.tint, rgba_white()));
    expect(rgba_is_nil(o.custom_color));
    expect_near(map_object_width(&o), map_object_fallback_dim, 0.0);
    expect_near(map_object_height(&o), map_object_fallback_dim, 0.0);
    expect(map_object_valid(&o));

    map_asset_ref_set(&o.asset, str_lit("pack://objs/crate.png"), 512, 256);
    o.pos = make_pt(10.0, 20.0);
    o.angle = 0.0;
    o.scale = 2.0;
    o.flip.x = true;
    o.custom_color = make_rgba(120, 40, 200, 255);
    expect_near(map_object_width(&o), 4.0, 1e-9);
    expect_near(map_object_height(&o), 2.0, 1e-9);
    expect(map_object_valid(&o));

    // OBB containment at 0 rad and 90 deg rotation.
    expect(map_object_contains(&o, make_pt(11.9, 20.9), 0.0));
    expect(!map_object_contains(&o, make_pt(12.2, 20.0), 0.0));
    expect(map_object_contains(&o, make_pt(12.2, 20.0), 0.25));

    o.angle = 0.5 * f64_pi;
    struct bbox bb = map_object_bounds(&o);
    expect_near(bb.x0, 9.0, 1e-9);
    expect_near(bb.x1, 11.0, 1e-9);
    expect_near(bb.y0, 18.0, 1e-9);
    expect_near(bb.y1, 22.0, 1e-9);
    expect(map_object_contains(&o, make_pt(10.0, 21.9), 0.0));
    expect(!map_object_contains(&o, make_pt(11.5, 20.0), 0.0));

    // Clone & eq (ignores id/spatial_node, checks layer_id/group_id/value fields).
    locus_cleanup(map_object_free) struct map_object c = map_object_clone(&o);
    c.id = make_map_id(map_kind_object, 42);
    c.spatial_node = 9;
    expect(map_object_eq(&o, &c));
    c.layer_id = make_map_id(map_kind_layer, 3);
    expect(!map_object_eq(&o, &c));
    c.layer_id = o.layer_id;
    c.group_id = make_map_id(map_kind_group, 7);
    expect(!map_object_eq(&o, &c));
    c.group_id = o.group_id;
    c.custom_color = rgba_nil();
    expect(!map_object_eq(&o, &c));

    // Transform around pivot.
    expect(map_object_transform(&o, make_pt(10.0, 10.0), 0.5 * f64_pi, 0.5));
    expect_near(o.pos.x, 5.0, 1e-9);
    expect_near(o.pos.y, 10.0, 1e-9);
    expect_near(o.angle, f64_pi, 1e-9);
    expect_near(o.scale, 1.0, 1e-9);

    // Invalid rejections.
    expect(!map_object_valid(nullptr));
    map_object_free(nullptr);
    c.scale = 0.0;
    expect(!map_object_valid(&c));
    c.scale = -1.0;
    expect(!map_object_valid(&c));
    c.scale = DBL_TRUE_MIN;
    expect(!map_object_valid(&c));
    c.scale = DBL_MAX;
    expect(!map_object_valid(&c));
    c.scale = 1.0;
    c.pos.x = NAN;
    expect(!map_object_valid(&c));
    c.pos.x = 0.0;
    c.angle = INFINITY;
    expect(!map_object_valid(&c));
    expect(!bbox_valid(map_object_bounds(&c)));
    expect(!map_object_contains(&c, make_pt(0, 0), 0.0));
}

static void t_obj_text_lifecycle(void)
{
    locus_cleanup(map_text_free) struct map_text t = map_text_default();
    expect_str_eq(strbuf_cstr(&t.font.family), "IBM Plex Sans");
    expect_str_eq(strbuf_cstr(&t.font.style), "Regular");
    expect_near(t.font.size, map_text_default_size, 0.0);
    expect_eq(t.font.align, map_text_align_left);
    expect(t.halo.enabled);
    expect(!t.box.enabled);
    expect(map_text_valid(&t));

    // Empty text fallback dim: max(1,0)*0.6*0.5 = 0.3, 1*0.5 = 0.5.
    double w = 0.0, h = 0.0;
    expect(map_text_box_size(&t, &w, &h));
    expect_near(w, 0.3, 1e-9);
    expect_near(h, 0.5, 1e-9);

    // Multiline UTF-8 fallback heuristic ("éà\nabcd" -> 2 lines, max 4 codepoints).
    strbuf_set_cstr(&t.text, "\xC3\xA9\xC3\xA0\nabcd");
    t.font.size = 1.0;
    expect(map_text_box_size(&t, &w, &h));
    expect_near(w, 2.4, 1e-9);
    expect_near(h, 2.0, 1e-9);

    // Box padding adds 2 * padding * font.size.
    t.box.enabled = true;
    t.box.padding = 0.25;
    expect(map_text_box_size(&t, &w, &h));
    expect_near(w, 2.9, 1e-9);
    expect_near(h, 2.5, 1e-9);

    // Cached dim overrides fallback, ignored by eq, and scaled proportionally by transform.
    t.box.enabled = false;
    t.cached_dim.w = 4.0;
    t.cached_dim.h = 2.0;
    t.pos = make_pt(2.0, 4.0);
    expect(map_text_contains(&t, make_pt(3.9, 4.9), 0.0));
    expect(!map_text_contains(&t, make_pt(4.1, 4.0), 0.0));

    locus_cleanup(map_text_free) struct map_text t2 = map_text_clone(&t);
    t2.id = make_map_id(map_kind_text, 7);
    t2.cached_dim.w = 99.0;
    expect(map_text_eq(&t, &t2));
    t2.font.align = map_text_align_center;
    expect(!map_text_eq(&t, &t2));

    expect(map_text_transform(&t, make_pt(2.0, 4.0), 0.5 * f64_pi, 64.0));
    expect_near(t.font.size, map_text_max_size, 1e-9);
    // Clamped 1.0 -> 32.0 (32x), so cached_dim scales 32x too!
    expect_near(t.cached_dim.w, 128.0, 1e-9);
    expect_near(t.cached_dim.h, 64.0, 1e-9);

    // Validation bounds.
    t2.font.size = map_text_min_size * 0.5;
    expect(!map_text_valid(&t2));
    t2.font.size = map_text_max_size * 2.0;
    expect(!map_text_valid(&t2));
    t2.font.size = 1.0;
    strbuf_append_n(&t2.text, 'a', map_text_max_bytes + 1);
    expect(!map_text_valid(&t2));
    strbuf_clear(&t2.text);
    strbuf_append(&t2.text, make_str("a\0b", 3));
    expect(!map_text_valid(&t2));
}


// -----------------------------------------------------------------------------
// groups, cross-layer hierarchy, transform, & resize
// -----------------------------------------------------------------------------

static void t_obj_groups_and_resize(void)
{
    locus_cleanup(obj_cleanup_map) struct map *m = map_alloc((struct map_opts) {0});
    require_not_null(m);
    struct map_level *lvl = map_active_level(m);
    map_id lyr_a = lvl->layers.v[0].id;
    map_id lyr_b = lvl->layers.v[3].id;

    locus_cleanup(map_object_free) struct map_object o =
        obj_make_sample(str_lit("Chair"), str_lit("p://c.png"), 256, 256, make_pt(2, 2), 0, 1);
    map_id oid = map_add_object(m, lyr_a, &o);

    locus_cleanup(map_text_free) struct map_text t = map_text_default();
    strbuf_set_cstr(&t.text, "Table");
    t.pos = make_pt(6, 2);
    map_id tid = map_add_text(m, lyr_b, &t);

    locus_cleanup(map_wall_free) struct map_wall w = map_wall_default();
    w.curve = obj_make_line(make_pt(0, 0), make_pt(8, 0));
    map_id wid = map_add_wall(m, lyr_a, &w);

    locus_cleanup(map_portal_free) struct map_portal ptl = map_portal_default();
    ptl.host.id = wid;
    ptl.host.seg.t = 0.5;
    ptl.host.offset = 0.25;
    map_id pid = map_add_portal(m, lyr_a, &ptl);
    require(oid && tid && wid && pid);

    // Hosted portal alone cannot enter a group when host wall is not in group/ancestor.
    expect_eq(map_add_group(m, lvl->id, str_lit("Bad"), map_id_nil, &pid, 1), map_id_nil);

    // Cross-layer nested groups: sub = [oid (lyr_a), tid (lyr_b)]; root = [sub, wid, pid].
    map_id sub_mems[2] = { oid, tid };
    map_id sub_g = map_add_group(m, lvl->id, str_lit("Sub"), map_id_nil, sub_mems, 2);
    require(expect_ne(sub_g, map_id_nil));
    expect_eq(map_entity_layer_id(m, oid), lyr_a);
    expect_eq(map_entity_layer_id(m, tid), lyr_b);

    map_id root_mems[3] = { sub_g, wid, pid };
    map_id root_g = map_add_group(m, lvl->id, str_lit("Root"), map_id_nil, root_mems, 3);
    require(expect_ne(root_g, map_id_nil));
    expect(map_validate(m));

    expect_eq(map_entity_group_id(m, oid), sub_g);
    expect_eq(map_entity_top_group(m, oid), root_g);
    expect_eq(map_entity_top_group(m, root_g), root_g);
    expect(map_entity_in_group(m, oid, sub_g));
    expect(map_entity_in_group(m, oid, root_g));
    expect(!map_entity_in_group(m, root_g, root_g));

    locus_cleanup(arr_cleanup) map_id_arr leaves = {0};
    map_group_collect_leaves(m, root_g, &leaves);
    expect_eq(leaves.len, 4UL);

    // Non-empty group cannot be deleted directly via map_del_entity.
    expect(!map_del_entity(m, root_g));

    // Hosted portal cannot be transformed directly; group transform moves wall & scales portal.
    expect(!map_entity_transform(m, pid, make_pt(0, 0), 0.1, 1.0));
    expect(map_entity_transform(m, root_g, make_pt(0, 0), 0.0, 2.0));
    expect_near(map_object_get_c(m, oid)->pos.x, 4.0, 1e-9);
    expect_near(map_wall_get_c(m, wid)->curve.pts.v[1].pos.x, 16.0, 1e-9);
    expect_near(map_portal_get_c(m, pid)->scale, 2.0, 1e-9);
    expect_near(map_portal_get_c(m, pid)->host.offset, 0.5, 1e-9);
    expect(map_validate(m));

    // Bit-exact resize undo across objects, texts, and groups.
    locus_cleanup(obj_cleanup_hist) struct hist_tree *hist =
        hist_alloc((struct hist_opts) { .root_label = str_lit("Init") });
    require_not_null(hist);
    struct pt orig_opos = map_object_get_c(m, oid)->pos;
    struct pt orig_tpos = map_text_get_c(m, tid)->pos;
    struct bbox orig_gbb = bvh_bbox(&lvl->spatial, map_group_get_c(m, root_g)->spatial_node);
    expect_ne(map_hist_resize(m, hist, 1000, 500, 0, 0), hist_id_nil);
    expect_near(map_object_get_c(m, oid)->pos.x, orig_opos.x + 1000.0, 1e-9);
    expect_near(map_text_get_c(m, tid)->pos.y, orig_tpos.y + 500.0, 1e-9);
    expect(map_validate(m));
    expect(hist_undo(hist, m));
    expect_mem_eq(&map_object_get_c(m, oid)->pos, &orig_opos, sizeof(orig_opos));
    expect_mem_eq(&map_text_get_c(m, tid)->pos, &orig_tpos, sizeof(orig_tpos));
    struct bbox got_gbb = bvh_bbox(&lvl->spatial, map_group_get_c(m, root_g)->spatial_node);
    expect_mem_eq(&got_gbb, &orig_gbb, sizeof(orig_gbb));
    expect(map_validate(m));

    // Leaf deletion detaches from parent group; restore re-attaches; ungroup + restore_group works.
    locus_cleanup(map_object_free) struct map_object snap_o =
        map_object_clone(map_object_get_c(m, oid));
    expect(map_del_entity(m, oid));
    expect_eq(map_group_get_c(m, sub_g)->members.len, 1UL);
    expect(map_validate(m));
    expect(map_restore_object(m, &snap_o));
    expect_eq(map_group_get_c(m, sub_g)->members.len, 2UL);
    expect(map_validate(m));

    locus_cleanup(map_group_free) struct map_group snap_sub =
        map_group_clone(map_group_get_c(m, sub_g));
    expect(map_ungroup(m, sub_g));
    expect_eq(map_entity_group_id(m, oid), root_g);
    expect_null(map_group_get_c(m, sub_g));
    expect(map_validate(m));
    expect(map_restore_group(m, lvl->id, &snap_sub));
    expect_eq(map_entity_group_id(m, oid), sub_g);
    expect(map_validate(m));

    // Depth limit: 16 nested groups allowed, 17th rejected.
    map_id chain = map_id_nil;
    map_id deepest = map_id_nil;
    for (uint32_t d = 1; d <= map_group_max_depth; ++d) {
        chain = map_add_group(m, lvl->id, str_lit("D"), map_id_nil,
                              chain ? &chain : nullptr, chain ? 1 : 0);
        require(expect_ne(chain, map_id_nil));
        if (d == 1) deepest = chain;
    }
    expect_eq(map_add_group(m, lvl->id, str_lit("TooDeep"), map_id_nil, &chain, 1),
              map_id_nil);
    expect_eq(map_add_group(m, lvl->id, str_lit("TooDeepChild"), deepest, nullptr, 0),
              map_id_nil);
    expect(map_validate(m));

    // Wall-in-child-group & non-root intermediate map_ungroup rejections:
    // G_top -> G_mid -> [w2, G_in{p2}].
    locus_cleanup(map_wall_free) struct map_wall w2 = map_wall_default();
    w2.curve = obj_make_line(make_pt(20, 0), make_pt(26, 0));
    map_id w2_id = map_add_wall(m, lyr_a, &w2);
    locus_cleanup(map_portal_free) struct map_portal p2 = map_portal_default();
    p2.host.id = w2_id;
    p2.host.seg.t = 0.5;
    map_id p2_id = map_add_portal(m, lyr_a, &p2);
    require(w2_id && p2_id);

    map_id g_in = map_add_group(m, lvl->id, str_lit("GIn"), map_id_nil, &p2_id, 1);
    // Direct creation of GIn with p2 alone fails; wrap w2 + p2 in G_mid first, then split p2.
    expect_eq(g_in, map_id_nil);
    map_id mid_init[2] = { w2_id, p2_id };
    map_id g_mid = map_add_group(m, lvl->id, str_lit("GMid"), map_id_nil, mid_init, 2);
    map_id g_top = map_add_group(m, lvl->id, str_lit("GTop"), map_id_nil, &g_mid, 1);
    g_in = map_add_group(m, lvl->id, str_lit("GIn"), g_mid, &p2_id, 1);
    require(g_mid && g_top && g_in);

    // Grouping w2 alone under g_mid while p2 sits in child g_in would orphan p2 into sibling branch.
    expect_eq(map_add_group(m, lvl->id, str_lit("BadWallSplit"), g_mid, &w2_id, 1), map_id_nil);
    // Ungrouping non-root intermediate g_mid while child g_in holds p2 must fail.
    expect(!map_ungroup(m, g_mid));
    expect(map_validate(m));
    // Ungrouping g_in first, then g_mid succeeds cleanly.
    expect(map_ungroup(m, g_in));
    expect(map_ungroup(m, g_mid));
    expect(map_validate(m));

    // Extreme-coordinate flip: origin == p == 1e308 must not overflow 2*origin; opposite 1e308 rejects.
    locus_cleanup(map_curve_free) struct map_curve extreme_c =
        obj_make_line(make_pt(1e308, 1e308), make_pt(1e308 - 2.0, 1e308 - 3.0));
    expect(map_curve_flip(&extreme_c, make_pt(1e308, 1e308), true, true));
    expect(pt_eq(extreme_c.pts.v[0].pos, make_pt(1e308, 1e308)));
    expect(pt_finite(extreme_c.pts.v[1].pos));

    locus_cleanup(map_curve_free) struct map_curve ov_c =
        obj_make_line(make_pt(-1e308, 0.0), make_pt(-1e308 + 1.0, 0.0));
    expect(!map_curve_flip(&ov_c, make_pt(1e308, 0.0), true, false));
    expect(pt_eq(ov_c.pts.v[0].pos, make_pt(-1e308, 0.0)));
}


// -----------------------------------------------------------------------------
// intra-layer Z-order & scatter bake
// -----------------------------------------------------------------------------

static void t_obj_zorder(void)
{
    locus_cleanup(obj_cleanup_map) struct map *m = map_alloc((struct map_opts) {0});
    require_not_null(m);
    map_id lyr = map_active_level(m)->layers.v[0].id;

    map_id ids[4] = {0};
    for (size_t i = 0; i < array_len(ids); ++i) {
        locus_cleanup(map_object_free) struct map_object o = map_object_default();
        o.pos = make_pt((double) i, 0.0);
        ids[i] = map_add_object(m, lyr, &o);
        require(expect_ne(ids[i], map_id_nil));
    }
    const struct map_layer *l = map_layer_c(m, lyr, nullptr);
    map_id orig[4] = { ids[0], ids[1], ids[2], ids[3] };

    // Forward [0, 2] on [0, 1, 2, 3] -> [1, 0, 3, 2].
    map_id sel[2] = { ids[2], ids[0] }; // Unsorted order must still preserve layer relative order!
    expect(map_layer_reorder_items(m, lyr, sel, 2, map_zorder_forward));
    expect_eq(l->items.v[0], ids[1]);
    expect_eq(l->items.v[1], ids[0]);
    expect_eq(l->items.v[2], ids[3]);
    expect_eq(l->items.v[3], ids[2]);

    // Forward [2, 3] at front is a no-op -> returns false.
    map_id at_front[2] = { ids[3], ids[2] };
    expect(!map_layer_reorder_items(m, lyr, at_front, 2, map_zorder_forward));
    expect(!map_layer_reorder_items(m, lyr, at_front, 2, map_zorder_front));

    // Back [0, 2] on [1, 0, 3, 2] -> [0, 2, 1, 3].
    expect(map_layer_reorder_items(m, lyr, sel, 2, map_zorder_back));
    expect_eq(l->items.v[0], ids[0]);
    expect_eq(l->items.v[1], ids[2]);
    expect_eq(l->items.v[2], ids[1]);
    expect_eq(l->items.v[3], ids[3]);

    // Backward [2, 3] on [0, 2, 1, 3] -> [2, 0, 3, 1].
    map_id sel2[2] = { ids[2], ids[3] };
    expect(map_layer_reorder_items(m, lyr, sel2, 2, map_zorder_backward));
    expect_eq(l->items.v[0], ids[2]);
    expect_eq(l->items.v[1], ids[0]);
    expect_eq(l->items.v[2], ids[3]);
    expect_eq(l->items.v[3], ids[1]);

    // Front [0] -> [2, 3, 1, 0].
    expect(map_layer_reorder_items(m, lyr, &ids[0], 1, map_zorder_front));
    expect_eq(l->items.v[3], ids[0]);

    // Adjacent pair forward [0, 1] on [0, 1, 2, 3] -> [2, 0, 1, 3].
    expect(map_layer_set_items_order(m, lyr, orig, 4));
    map_id adj[2] = { ids[0], ids[1] };
    expect(map_layer_reorder_items(m, lyr, adj, 2, map_zorder_forward));
    expect_eq(l->items.v[0], ids[2]);
    expect_eq(l->items.v[1], ids[0]);
    expect_eq(l->items.v[2], ids[1]);
    expect_eq(l->items.v[3], ids[3]);
    expect(map_layer_set_items_order(m, lyr, orig, 4));

    // Exact undo permutation restore, self-alias, & rejections.
    expect(map_layer_set_items_order(m, lyr, l->items.v, l->items.len));
    map_id bad_perm[4] = { ids[0], ids[0], ids[1], ids[2] };
    expect(!map_layer_set_items_order(m, lyr, bad_perm, 4));
    expect(!map_layer_set_items_order(m, lyr, orig, 3));
    map_id dup_sel[2] = { ids[0], ids[0] };
    expect(!map_layer_reorder_items(m, lyr, dup_sel, 2, map_zorder_front));
    expect(map_layer_set_items_order(m, lyr, orig, 4));
    for (size_t i = 0; i < array_len(orig); ++i) expect_eq(l->items.v[i], orig[i]);
    expect(map_validate(m));

    // > 64 items z-order reorder across multi-word bitset.
    map_id lyr2 = map_active_level(m)->layers.v[1].id;
    map_id many[70] = {0};
    for (size_t i = 0; i < array_len(many); ++i) {
        locus_cleanup(map_object_free) struct map_object o = map_object_default();
        o.pos = make_pt((double) i, 1.0);
        many[i] = map_add_object(m, lyr2, &o);
        require(expect_ne(many[i], map_id_nil));
    }
    const struct map_layer *l2 = map_layer_c(m, lyr2, nullptr);
    map_id many_sel[3] = { many[69], many[0], many[65] };
    expect(map_layer_reorder_items(m, lyr2, many_sel, 3, map_zorder_forward));
    expect_eq(l2->items.v[0], many[1]);
    expect_eq(l2->items.v[1], many[0]);
    expect_eq(l2->items.v[65], many[66]);
    expect_eq(l2->items.v[66], many[65]);
    expect_eq(l2->items.v[69], many[69]);
    expect(map_layer_reorder_items(m, lyr2, many_sel, 3, map_zorder_back));
    expect_eq(l2->items.v[0], many[0]);
    expect_eq(l2->items.v[1], many[65]);
    expect_eq(l2->items.v[2], many[69]);
    expect(map_validate(m));
}

static void t_obj_scatter_bake(void)
{
    locus_cleanup(map_area_free) struct map_area area = map_area_default();
    struct map_curve rect = {0};
    expect(map_area_shape_rect(make_pt(0, 0), make_pt(8, 8), &rect));
    (void) map_area_add_ring(&area, &rect);
    map_curve_free(&rect);

    locus_cleanup(map_area_op_free) struct map_area_op op =
        map_area_op_default(map_area_op_scatter);
    op.layer_id = make_map_id(map_kind_layer, 4);
    op.scatter.custom_color = make_rgba(180, 30, 60, 255);
    op.scatter.tint = make_rgba(220, 230, 240, 255);
    op.scatter.flip.h = true;
    op.scatter.flip.v = true;
    op.scatter.density = 2.0;

    locus_cleanup(obj_cleanup_arr) map_object_arr baked = {0};
    locus_cleanup(map_area_geom_free) struct map_area_geom geom = {0};
    expect(map_area_eval_geom(&area, 0.02, &geom));

    // Empty palette succeeds with 0 baked objects.
    expect(map_area_bake_scatter(&area, &geom, &op, &baked));
    expect_eq(baked.len, 0UL);

    struct map_scatter_entry e = { .weight = 1.0 };
    map_asset_ref_set(&e.asset, str_lit("pack://objs/rock.png"), 256, 128);
    arr_push(&op.scatter.palette, e);

    locus_cleanup(arr_cleanup) map_area_scatter_item_arr items = {0};
    expect(map_area_build_scatter(&area, &geom, &op, &items));
    expect(map_area_bake_scatter(&area, &geom, &op, &baked));
    require(expect_eq(baked.len, items.len));
    expect_gt(baked.len, 0UL);

    for (size_t i = 0; i < baked.len; ++i) {
        expect(map_object_valid(&baked.v[i]));
        expect_eq(baked.v[i].layer_id, op.layer_id);
        expect(pt_eq(baked.v[i].pos, items.v[i].pos));
        expect_near(baked.v[i].angle, items.v[i].angle, 0.0);
        expect_near(baked.v[i].scale, items.v[i].scale, 0.0);
        expect(baked.v[i].flip.x == items.v[i].flip.x);
        expect(baked.v[i].flip.y == items.v[i].flip.y);
        expect(rgba_eq(baked.v[i].tint, op.scatter.tint));
        expect(rgba_eq(baked.v[i].custom_color, op.scatter.custom_color));
    }

    // Subnormal scatter scale.min underflows half-dim to 0 -> must fail validation.
    op.scatter.scale.min = DBL_TRUE_MIN;
    op.scatter.scale.max = 1.0;
    expect(!map_area_op_valid(&op));
}


// -----------------------------------------------------------------------------
// fuzz: map_objects_fuzz
// -----------------------------------------------------------------------------

struct obj_fuzz_state
{
    struct map *m;
    struct hist_tree *hist;
};

static void obj_fuzz_check(struct test_loc loc, struct obj_fuzz_state *s)
{
    test_scope_push(loc, "objs=%zu texts=%zu groups=%zu",
            map_active_level_c(s->m)->objects.len,
            map_active_level_c(s->m)->texts.len,
            map_active_level_c(s->m)->groups.len);
    expect(map_validate(s->m));
    expect(hist_validate(s->hist));
    test_scope_pop();
}

static map_id obj_fuzz_rand_layer(struct test_fuzz *fz, const struct map_level *lvl)
{
    return lvl->layers.v[test_fuzz_index(fz, lvl->layers.len)].id;
}

static map_id obj_fuzz_rand_any_entity(struct test_fuzz *fz, const struct map_level *lvl)
{
    size_t total = lvl->objects.len + lvl->texts.len + lvl->walls.len +
                   lvl->portals.len + lvl->groups.len;
    if (!total) return map_id_nil;
    size_t ix = test_fuzz_index(fz, total);
    if (ix < lvl->objects.len) return lvl->objects.v[ix].id;
    ix -= lvl->objects.len;
    if (ix < lvl->texts.len) return lvl->texts.v[ix].id;
    ix -= lvl->texts.len;
    if (ix < lvl->walls.len) return lvl->walls.v[ix].id;
    ix -= lvl->walls.len;
    if (ix < lvl->portals.len) return lvl->portals.v[ix].id;
    ix -= lvl->portals.len;
    return lvl->groups.v[ix].id;
}

static void obj_fuzz_op_add_obj(struct test_fuzz *fz, struct obj_fuzz_state *s)
{
    struct map_level *lvl = map_active_level(s->m);
    if (lvl->objects.len >= 32) return;
    locus_cleanup(map_object_free) struct map_object o = obj_make_sample(
            str_lit("Obj"), str_lit("p://o.png"), 128, 256,
            make_pt(test_fuzz_f64(fz, -10, 30), test_fuzz_f64(fz, -10, 30)),
            test_fuzz_f64(fz, -4, 4), test_fuzz_f64(fz, 0.25, 3.0));
    expect_ne(map_add_object(s->m, obj_fuzz_rand_layer(fz, lvl), &o), map_id_nil);
}

static void obj_fuzz_op_add_text(struct test_fuzz *fz, struct obj_fuzz_state *s)
{
    struct map_level *lvl = map_active_level(s->m);
    if (lvl->texts.len >= 16) return;
    locus_cleanup(map_text_free) struct map_text t = map_text_default();
    strbuf_set_cstr(&t.text, test_fuzz_bool(fz) ? "Room A\nCellar" : "X");
    t.pos = make_pt(test_fuzz_f64(fz, -10, 30), test_fuzz_f64(fz, -10, 30));
    t.font.size = test_fuzz_f64(fz, map_text_min_size, 4.0);
    t.box.enabled = test_fuzz_bool(fz);
    expect_ne(map_add_text(s->m, obj_fuzz_rand_layer(fz, lvl), &t), map_id_nil);
}

static void obj_fuzz_op_add_wall(struct test_fuzz *fz, struct obj_fuzz_state *s)
{
    struct map_level *lvl = map_active_level(s->m);
    if (lvl->walls.len >= 12) return;
    locus_cleanup(map_wall_free) struct map_wall w = map_wall_default();
    double x = test_fuzz_f64(fz, 0, 20), y = test_fuzz_f64(fz, 0, 20);
    w.curve = obj_make_line(make_pt(x, y), make_pt(x + 4.0, y + 1.0));
    map_id lyr = obj_fuzz_rand_layer(fz, lvl);
    map_id wid = map_add_wall(s->m, lyr, &w);
    require(expect_ne(wid, map_id_nil));
    if (test_fuzz_bool(fz)) {
        locus_cleanup(map_portal_free) struct map_portal p = map_portal_default();
        p.host.id = wid;
        p.host.seg.t = test_fuzz_f64(fz, 0.1, 0.9);
        expect_ne(map_add_portal(s->m, lyr, &p), map_id_nil);
    }
}

static void obj_fuzz_op_group(struct test_fuzz *fz, struct obj_fuzz_state *s)
{
    struct map_level *lvl = map_active_level(s->m);
    if (lvl->groups.len >= 24) return;
    map_id parent = map_id_nil;
    if (lvl->groups.len > 0 && test_fuzz_bool(fz))
        parent = lvl->groups.v[test_fuzz_index(fz, lvl->groups.len)].id;

    locus_cleanup(arr_cleanup) map_id_arr cands = {0};
    for (size_t i = 0; i < lvl->objects.len; ++i) {
        if (lvl->objects.v[i].group_id == parent && test_fuzz_bool(fz))
            arr_push(&cands, lvl->objects.v[i].id);
    }
    for (size_t i = 0; i < lvl->texts.len; ++i) {
        if (lvl->texts.v[i].group_id == parent && test_fuzz_bool(fz))
            arr_push(&cands, lvl->texts.v[i].id);
    }
    for (size_t i = 0; i < lvl->walls.len; ++i) {
        if (lvl->walls.v[i].group_id == parent && test_fuzz_bool(fz)) {
            arr_push(&cands, lvl->walls.v[i].id);
            for (size_t j = 0; j < lvl->portals.len; ++j) {
                if (lvl->portals.v[j].host.id == lvl->walls.v[i].id &&
                    lvl->portals.v[j].group_id == parent)
                    arr_push(&cands, lvl->portals.v[j].id);
            }
        }
    }
    for (size_t i = 0; i < lvl->groups.len; ++i) {
        if (lvl->groups.v[i].group_id == parent && test_fuzz_bool(fz))
            arr_push(&cands, lvl->groups.v[i].id);
    }
    if (!cands.len) return;
    (void) map_add_group(s->m, lvl->id, str_lit("G"), parent, cands.v, cands.len);
}

static void obj_fuzz_op_ungroup(struct test_fuzz *fz, struct obj_fuzz_state *s)
{
    struct map_level *lvl = map_active_level(s->m);
    if (!lvl->groups.len) return;
    map_id gid = lvl->groups.v[test_fuzz_index(fz, lvl->groups.len)].id;
    (void) map_ungroup(s->m, gid);
}

static void obj_fuzz_op_del(struct test_fuzz *fz, struct obj_fuzz_state *s)
{
    struct map_level *lvl = map_active_level(s->m);
    map_id id = obj_fuzz_rand_any_entity(fz, lvl);
    if (id != map_id_nil) (void) map_del_entity(s->m, id);
}

static void obj_fuzz_op_transform(struct test_fuzz *fz, struct obj_fuzz_state *s)
{
    struct map_level *lvl = map_active_level(s->m);
    map_id id = obj_fuzz_rand_any_entity(fz, lvl);
    if (id == map_id_nil) return;
    struct pt pivot = make_pt(test_fuzz_f64(fz, -5, 15), test_fuzz_f64(fz, -5, 15));
    (void) map_entity_transform(
            s->m, id, pivot, test_fuzz_f64(fz, -1.5, 1.5),
            test_fuzz_f64(fz, 0.5, 1.5));
}

static void obj_fuzz_op_zorder(struct test_fuzz *fz, struct obj_fuzz_state *s)
{
    struct map_level *lvl = map_active_level(s->m);
    struct map_layer *l = &lvl->layers.v[test_fuzz_index(fz, lvl->layers.len)];
    if (!l->items.len) return;
    locus_cleanup(arr_cleanup) map_id_arr sel = {0};
    for (size_t i = 0; i < l->items.len; ++i) {
        if (test_fuzz_bool(fz)) arr_push(&sel, l->items.v[i]);
    }
    if (!sel.len) arr_push(&sel, l->items.v[0]);
    enum map_zorder_op op = (enum map_zorder_op) test_fuzz_range(fz, 0, map_zorder_back);
    (void) map_layer_reorder_items(s->m, l->id, sel.v, sel.len, op);
}

static void obj_fuzz_op_resize(struct test_fuzz *fz, struct obj_fuzz_state *s)
{
    int32_t dl = (int32_t) test_fuzz_irange(fz, -4, 8);
    int32_t dt = (int32_t) test_fuzz_irange(fz, -4, 8);
    (void) map_hist_resize(s->m, s->hist, dl, dt, 0, 0);
    if (test_fuzz_bool(fz) && hist_can_undo(s->hist))
        expect(hist_undo(s->hist, s->m));
}

static void t_map_objects_fuzz(void)
{
    static const test_fuzz_op_t(struct obj_fuzz_state) ops[] = {
        { 3, "add_obj",   obj_fuzz_op_add_obj   },
        { 2, "add_text",  obj_fuzz_op_add_text  },
        { 2, "add_wall",  obj_fuzz_op_add_wall  },
        { 2, "group",     obj_fuzz_op_group     },
        { 1, "ungroup",   obj_fuzz_op_ungroup   },
        { 1, "del",       obj_fuzz_op_del       },
        { 2, "transform", obj_fuzz_op_transform },
        { 2, "zorder",    obj_fuzz_op_zorder    },
        { 1, "resize",    obj_fuzz_op_resize    },
    };

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(64);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        locus_cleanup(obj_cleanup_map) struct map *m = map_alloc((struct map_opts) {0});
        locus_cleanup(obj_cleanup_hist) struct hist_tree *hist =
            hist_alloc((struct hist_opts) { .root_label = str_lit("Root") });
        require(m && hist);

        struct obj_fuzz_state st = { .m = m, .hist = hist };
        test_fuzz_steps(&fz, &st, ops, 16, 48, obj_fuzz_check);
        expect(map_validate(m));
        char err[128] = {0};
        expect_eq(test_stderr_read(err, sizeof(err)), 0U);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case objects_tests[] = {
    test_case(obj_object_lifecycle),
    test_case(obj_text_lifecycle),
    test_case(obj_groups_and_resize),
    test_case(obj_zorder),
    test_case(obj_scatter_bake),
    test_fuzz_case(map_objects_fuzz),
};
