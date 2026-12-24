/* test/map/prefab_test.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void prefab_cleanup_map(struct map **m)
{
    map_free(*m);
}

static void prefab_build_sample_scene(
        struct map *m, map_id lyr_low, map_id lyr_wall, map_id lyr_lbl,
        map_id *out_top_group, map_id *out_area, map_id *out_hosted_ptl)
{
    map_id lvl_id = m->active_level;

    // 1. Object + Text inside inner group, plus Wall + hosted Portal in outer group.
    locus_cleanup(map_object_free) struct map_object o = map_object_default();
    strbuf_set_cstr(&o.name, "Crate");
    map_asset_ref_set(&o.asset, str_lit("pack://objs/crate.png"), 256, 256);
    o.pos = make_pt(10.0, 10.0);
    o.angle = 0.25;
    o.scale = 1.5;
    o.custom_color = make_rgba(200, 50, 40, 255);
    map_id oid = map_add_object(m, lyr_low, &o);

    locus_cleanup(map_text_free) struct map_text t = map_text_default();
    strbuf_set_cstr(&t.text, "Storage\nRoom");
    t.pos = make_pt(12.0, 10.0);
    t.box.enabled = true;
    map_id tid = map_add_text(m, lyr_lbl, &t);

    locus_cleanup(map_wall_free) struct map_wall w = map_wall_default();
    w.curve = obj_make_line(make_pt(8.0, 8.0), make_pt(14.0, 8.0));
    map_id wid = map_add_wall(m, lyr_wall, &w);

    locus_cleanup(map_portal_free) struct map_portal ptl = map_portal_default();
    map_asset_ref_set(&ptl.asset, str_lit("pack://portals/door.png"), 256, 64);
    ptl.host.id = wid;
    ptl.host.seg.t = 0.5;
    ptl.host.offset = 0.1;
    map_id pid = map_add_portal(m, lyr_wall, &ptl);

    locus_cleanup(map_path_free) struct map_path pa = map_path_default();
    pa.curve = obj_make_line(make_pt(8.0, 12.0), make_pt(14.0, 12.0));
    pa.curve.segs.v[0].kind = map_seg_bulge;
    pa.curve.segs.v[0].bulge = 0.35;
    map_id paid = map_add_path(m, lyr_low, &pa);
    require(oid && tid && wid && pid && paid);

    map_id inner_mems[2] = { oid, tid };
    map_id inner_g = map_add_group(m, lvl_id, str_lit("Inner"), map_id_nil, inner_mems, 2);
    map_id outer_mems[4] = { inner_g, wid, pid, paid };
    map_id outer_g = map_add_group(m, lvl_id, str_lit("Vignette"), map_id_nil, outer_mems, 4);
    require(inner_g && outer_g);

    // 2. Area with Floor + Wall op + Area-hosted Portal.
    locus_cleanup(map_area_free) struct map_area area = map_area_default();
    strbuf_set_cstr(&area.name, "Alcove");
    area.origin = make_pt(10.0, 14.0);
    struct map_curve rect = {0};
    expect(map_area_shape_rect(make_pt(9.0, 14.0), make_pt(13.0, 16.0), &rect));
    uint32_t rid = map_area_add_ring(&area, &rect);
    map_curve_free(&rect);
    struct map_area_op wop = map_area_op_default(map_area_op_wall);
    wop.layer_id = lyr_wall;
    arr_push(&area.ops, wop);
    map_id aid = map_add_area(m, lvl_id, &area);
    require(expect_ne(aid, map_id_nil));
    map_id op_id = map_area_get_c(m, aid)->ops.v[0].id;

    locus_cleanup(map_portal_free) struct map_portal aptl = map_portal_default();
    aptl.host.id = op_id;
    aptl.host.ring = rid;
    aptl.host.seg.t = 0.5;
    map_id apid = map_add_portal(m, lyr_wall, &aptl);
    require(expect_ne(apid, map_id_nil));

    if (out_top_group) *out_top_group = outer_g;
    if (out_area) *out_area = aid;
    if (out_hosted_ptl) *out_hosted_ptl = pid;
}


// -----------------------------------------------------------------------------
// bundle capture & stamp
// -----------------------------------------------------------------------------

static void t_prefab_bundle_capture_and_stamp(void)
{
    locus_cleanup(prefab_cleanup_map) struct map *m = map_alloc((struct map_opts) {0});
    require_not_null(m);
    struct map_level *lvl0 = map_active_level(m);
    map_id lyr_low = lvl0->layers.v[3].id;  // Low Objects
    map_id lyr_wall = lvl0->layers.v[6].id; // Walls
    map_id lyr_lbl = lvl0->layers.v[8].id;  // Labels

    map_id outer_g = 0, aid = 0, wall_ptl = 0;
    prefab_build_sample_scene(m, lyr_low, lyr_wall, lyr_lbl, &outer_g, &aid, &wall_ptl);

    // 1. Capture hosted portal WITHOUT host wall -> becomes freestanding!
    locus_cleanup(map_bundle_free) struct map_bundle ptl_b = {0};
    expect(map_bundle_capture(m, &wall_ptl, 1, false, &ptl_b));
    require(expect_eq(ptl_b.items.len, 1UL));
    expect_eq(ptl_b.items.v[0].kind, map_kind_portal);
    expect_eq(ptl_b.items.v[0].host_local_id, 0U);
    expect_eq(ptl_b.items.v[0].portal.host.id, map_id_nil);
    expect_near(ptl_b.items.v[0].portal.pos.x, 11.0, 1e-9);
    expect_near(ptl_b.items.v[0].portal.pos.y, 7.9, 1e-9);

    // 2. Capture outer_g + area (include_areas = true), deduplicating overlapping selection.
    // Inject stale NaN/Inf pose on hosted portals to verify capture resets unused pose fields.
    struct map_portal *mut_wp = map_portal_get(m, wall_ptl);
    require_not_null(mut_wp);
    mut_wp->pos = make_pt(NAN, INFINITY);
    mut_wp->angle = NAN;

    map_id cap_ids[3] = { outer_g, wall_ptl, aid };
    locus_cleanup(map_bundle_free) struct map_bundle b = {0};
    expect(map_bundle_capture(m, cap_ids, 3, true, &b));
    strbuf_set_cstr(&b.name, "Tavern Vignette");
    expect(map_bundle_valid(&b));
    expect_eq(b.items.len, 9UL); // outer_g, inner_g, area, obj, path, wall, text, wall_ptl, area_ptl
    for (size_t i = 0; i < b.items.len; ++i) {
        if (b.items.v[i].kind == map_kind_portal && b.items.v[i].host_local_id != 0) {
            expect(pt_eq(b.items.v[i].portal.pos, pt_nil()));
            expect_near(b.items.v[i].portal.angle, 0.0, 0.0);
        }
    }

    // 3. Stamp onto Level 2 whose "Low Props" tests alias fallback, flipped & rotated.
    map_id lvl2_id = map_add_level(m, str_lit("Level 2"), 1);
    require(expect_ne(lvl2_id, map_id_nil));
    expect(map_set_active_level(m, lvl2_id));
    map_id l2_low = map_active_level(m)->layers.v[3].id;
    expect(map_layer_set_name(m, l2_low, str_lit("Low Props")));

    locus_cleanup(arr_cleanup) map_id_arr top_ids = {0};
    locus_cleanup(arr_cleanup) map_id_arr all_ids = {0};
    struct map_bundle_stamp_opts sopts = {
        .pos = make_pt(30.0, 30.0),
        .angle = 0.5 * f64_pi,
        .scale = 1.0,
        .flip = { .x = true },
        .wrap_as_group = true,
    };
    expect(map_bundle_stamp(m, &b, sopts, &top_ids, &all_ids));
    expect_eq(all_ids.len, 9UL);
    // Single top-level group renamed to bundle->name (not double-wrapped) + 1 area = 2 top IDs.
    expect_eq(top_ids.len, 2UL);
    expect(map_validate(m));

    bool saw_renamed_group = false;
    bool saw_props_obj = false;
    for (size_t i = 0; i < all_ids.len; ++i) {
        if (map_id_kind(all_ids.v[i]) == map_kind_group) {
            const struct map_group *g = map_group_get_c(m, all_ids.v[i]);
            if (str_eq(strbuf_str(&g->name), str_lit("Tavern Vignette")))
                saw_renamed_group = true;
        }
        if (map_id_kind(all_ids.v[i]) == map_kind_object) {
            const struct map_object *o = map_object_get_c(m, all_ids.v[i]);
            expect_eq(o->layer_id, l2_low);
            expect(o->flip.x);
            saw_props_obj = true;
        }
    }
    expect(saw_renamed_group);
    expect(saw_props_obj);

    // 4. [G_outer{W, G_inner{P}}] capture + stamp + failed-stamp clean rollback.
    locus_cleanup(prefab_cleanup_map) struct map *mn = map_alloc((struct map_opts) {0});
    require_not_null(mn);
    struct map_level *nlvl = map_active_level(mn);
    map_id nlyr = nlvl->layers.v[6].id;

    locus_cleanup(map_wall_free) struct map_wall nw = map_wall_default();
    nw.curve = obj_make_line(make_pt(2.0, 2.0), make_pt(8.0, 2.0));
    map_id nwid = map_add_wall(mn, nlyr, &nw);
    locus_cleanup(map_portal_free) struct map_portal np = map_portal_default();
    np.host.id = nwid;
    np.host.seg.t = 0.5;
    np.host.offset = 0.1;
    map_id npid = map_add_portal(mn, nlyr, &np);
    require(nwid && npid);
    map_portal_get(mn, npid)->pos = make_pt(NAN, -INFINITY);
    map_portal_get(mn, npid)->angle = INFINITY;

    map_id ng_outer = map_add_group(mn, nlvl->id, str_lit("GOut"), map_id_nil,
                                    (map_id[]) { nwid, npid }, 2);
    map_id ng_inner = map_add_group(mn, nlvl->id, str_lit("GIn"), ng_outer, &npid, 1);
    require(ng_outer && ng_inner);

    locus_cleanup(map_bundle_free) struct map_bundle nested_b = {0};
    expect(map_bundle_capture(mn, &ng_outer, 1, false, &nested_b));
    expect(map_bundle_valid(&nested_b));

    locus_cleanup(arr_cleanup) map_id_arr n_top = {0};
    locus_cleanup(arr_cleanup) map_id_arr n_all = {0};
    expect(map_bundle_stamp(mn, &nested_b, (struct map_bundle_stamp_opts) {
        .pos = make_pt(20.0, 20.0),
        .scale = 2.0,
    }, &n_top, &n_all));
    expect_eq(n_top.len, 1UL);
    expect_eq(n_all.len, 4UL);
    expect(map_validate(mn));
    for (size_t i = 0; i < n_all.len; ++i) {
        if (map_id_kind(n_all.v[i]) == map_kind_portal) {
            const struct map_portal *sp = map_portal_get_c(mn, n_all.v[i]);
            expect_near(sp->scale, 2.0, 1e-9);
            expect_near(sp->host.offset, 0.2, 1e-9);
            expect_ne(sp->group_id, n_top.v[0]);
            expect(map_entity_in_group(mn, sp->id, n_top.v[0]));
        }
    }

    // Stamp under depth-15 parent group: GOut succeeds at 16, GIn fails at 17 -> full rollback!
    map_id chain = map_id_nil;
    for (uint32_t d = 0; d < map_group_max_depth - 1; ++d) {
        chain = map_add_group(mn, nlvl->id, str_lit("C"), chain, nullptr, 0);
        require(expect_ne(chain, map_id_nil));
    }
    size_t prev_index_len = mn->id_index.len;
    size_t prev_groups = nlvl->groups.len;
    size_t prev_walls = nlvl->walls.len;
    size_t prev_portals = nlvl->portals.len;
    expect(!map_bundle_stamp(mn, &nested_b, (struct map_bundle_stamp_opts) {
        .pos = make_pt(30.0, 30.0),
        .parent_group_id = chain,
    }, &n_top, &n_all));
    expect_eq(n_top.len, 0UL);
    expect_eq(n_all.len, 0UL);
    expect_eq(mn->id_index.len, prev_index_len);
    expect_eq(nlvl->groups.len, prev_groups);
    expect_eq(nlvl->walls.len, prev_walls);
    expect_eq(nlvl->portals.len, prev_portals);
    expect(map_validate(mn));

    // 5. Extreme-coordinate identity fast-path & +-1e308 dim overflow capture rejection.
    struct pt xout = {0};
    expect(map_bundle_xform_pt(
            make_pt(1e308, 1e308), make_pt(1e308, 1e308),
            (struct map_bundle_stamp_opts) { .pos = make_pt(-1e308, -1e308) },
            1.0, 1.0, 0.0, &xout));
    expect(pt_eq(xout, make_pt(-1e308, -1e308)));

    locus_cleanup(prefab_cleanup_map) struct map *mov = map_alloc((struct map_opts) {0});
    require_not_null(mov);
    map_id olyr = map_active_level(mov)->layers.v[3].id;
    locus_cleanup(map_object_free) struct map_object oa =
        obj_make_sample(str_lit("A"), str_lit("p://a.png"), 256, 256, make_pt(-1e308, 0.0), 0.0, 1.0);
    locus_cleanup(map_object_free) struct map_object ob =
        obj_make_sample(str_lit("B"), str_lit("p://b.png"), 256, 256, make_pt(1e308, 0.0), 0.0, 1.0);
    map_id ov_ids[2] = { map_add_object(mov, olyr, &oa), map_add_object(mov, olyr, &ob) };
    require(ov_ids[0] && ov_ids[1]);
    locus_cleanup(map_bundle_free) struct map_bundle ov_b = {0};
    expect(!map_bundle_capture(mov, ov_ids, 2, false, &ov_b));
    expect_eq(ov_b.items.len, 0UL);

    // 6. Invalid portal-group bundle rejections.
    // (a) Area-hosted portal inside a group.
    locus_cleanup(map_bundle_free) struct map_bundle bad_area_ptl = map_bundle_clone(&b);
    for (size_t i = 0; i < bad_area_ptl.items.len; ++i) {
        if (bad_area_ptl.items.v[i].kind == map_kind_portal &&
            bad_area_ptl.items.v[i].host_local_id != 0 &&
            bad_area_ptl.items.v[bad_area_ptl.items.v[i].host_local_id - 1].kind == map_kind_area)
        {
            bad_area_ptl.items.v[i].group_local_id = 1;
            break;
        }
    }
    expect(!map_bundle_valid(&bad_area_ptl));

    // (b) Wall-hosted portal with non-zero host.id when host_local_id != 0.
    locus_cleanup(map_bundle_free) struct map_bundle bad_host_id = map_bundle_clone(&nested_b);
    bad_host_id.items.v[3].portal.host.id = make_map_id(map_kind_wall, 1);
    expect(!map_bundle_valid(&bad_host_id));

    // (c) Wall-hosted portal grouped when host wall is ungrouped.
    locus_cleanup(map_bundle_free) struct map_bundle bad_ungrp_wall = map_bundle_clone(&nested_b);
    bad_ungrp_wall.items.v[2].group_local_id = 0; // wall ungrouped, portal still in group
    expect(!map_bundle_valid(&bad_ungrp_wall));

    // (d) Wall-hosted portal in sibling group of host wall.
    locus_cleanup(map_bundle_free) struct map_bundle bad_sib = map_bundle_clone(&nested_b);
    bad_sib.items.v[1].group_local_id = 0; // GIn now sibling of GOut!
    expect(!map_bundle_valid(&bad_sib));
}


// -----------------------------------------------------------------------------
// prefab S-expr save / load / probe / thumb
// -----------------------------------------------------------------------------

static void t_prefab_save_load_probe(void)
{
    locus_cleanup(prefab_cleanup_map) struct map *m = map_alloc((struct map_opts) {0});
    require_not_null(m);
    struct map_level *lvl0 = map_active_level(m);
    map_id outer_g = 0, aid = 0;
    prefab_build_sample_scene(
            m, lvl0->layers.v[3].id, lvl0->layers.v[6].id, lvl0->layers.v[8].id,
            &outer_g, &aid, nullptr);

    map_id cap_ids[2] = { outer_g, aid };
    locus_cleanup(map_bundle_free) struct map_bundle src = {0};
    expect(map_bundle_capture(m, cap_ids, 2, true, &src));
    strbuf_set_cstr(&src.name, "Alcove Set");
    arr_push(&src.tags, strbuf_from(str_lit("tavern")));
    arr_push(&src.tags, strbuf_from(str_lit("wood")));
    expect_ne(src.origin.x, 0.0);

    static const uint8_t fake_webp[] = { 'R', 'I', 'F', 'F', 1, 2, 3, 4, 'W', 'E', 'B', 'P' };
    locus_cleanup(strbuf_free) struct strbuf text = {0};
    expect(map_prefab_save_mem(&src, fake_webp, sizeof(fake_webp), &text));

    // Probe & thumb read without full bundle parse.
    locus_cleanup(map_prefab_meta_free) struct map_prefab_meta meta = {0};
    expect(map_prefab_probe_mem(str_lit("<mem>"), strbuf_str(&text), &meta));
    expect_eq(meta.version, map_prefab_version);
    expect_str_eq(strbuf_cstr(&meta.name), "Alcove Set");
    expect_eq(meta.tags.len, 2UL);
    expect_str_eq(strbuf_cstr(&meta.tags.v[0]), "tavern");
    expect_near(meta.dim.w, src.dim.w, 1e-12);
    expect_near(meta.dim.h, src.dim.h, 1e-12);

    locus_cleanup(arr_cleanup) u8_arr got_thumb = {0};
    expect(map_prefab_read_thumb_mem(str_lit("<mem>"), strbuf_str(&text), &got_thumb));
    require(expect_eq(got_thumb.len, sizeof(fake_webp)));
    expect_mem_eq(got_thumb.v, fake_webp, sizeof(fake_webp));

    // Full load round-trip (origin normalized to (0, 0); source layer IDs cleared).
    locus_cleanup(map_bundle_free) struct map_bundle expected = map_bundle_clone(&src);
    expect(map_bundle_shift(&expected, -src.origin.x, -src.origin.y));
    for (size_t i = 0; i < expected.items.len; ++i) {
        expected.items.v[i].src_layer_id = map_id_nil;
        if (expected.items.v[i].kind == map_kind_area) {
            for (size_t j = 0; j < expected.items.v[i].area.ops.len; ++j)
                expected.items.v[i].area.ops.v[j].layer_id = map_id_nil;
        }
    }

    locus_cleanup(map_bundle_free) struct map_bundle loaded = {0};
    expect(map_prefab_load_mem(str_lit("<mem>"), strbuf_str(&text), &loaded));
    expect(map_bundle_eq(&loaded, &expected));

    // Disk save/load + stamp onto map.
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
        test_tmp_dir_open("locus_prefab_XXXXXX");
    require(dir.ok);
    char ppath[PATH_MAX];
    test_join_path(ppath, sizeof(ppath), dir.path, "sub/alcove.prefab");
    expect(map_prefab_save(make_str_cstr(ppath), &src, fake_webp, sizeof(fake_webp)));
    locus_cleanup(map_bundle_free) struct map_bundle disk = {0};
    expect(map_prefab_load(make_str_cstr(ppath), &disk));
    expect(map_bundle_eq(&disk, &expected));

    expect(map_bundle_stamp(m, &disk, (struct map_bundle_stamp_opts) {
        .pos = make_pt(25.0, 25.0),
        .wrap_as_group = true,
    }, nullptr, nullptr));
    expect(map_validate(m));

    // Rejections: version > map_prefab_version, version 0, unknown field, bad thumb b64, trailing form.
    test_stderr_clear();
    static const struct str bad_inputs[] = {
        str_lit("(prefab (version 3) (name \"x\") (dim 1.0 1.0) (items (group (local-id 1) (group 0) (name \"g\"))))"),
        str_lit("(prefab (version 0) (name \"x\") (dim 1.0 1.0) (items (group (local-id 1) (group 0) (name \"g\"))))"),
        str_lit("(prefab (version 1) (name \"x\") (dim 1.0 1.0) (unknown 1) (items (group (local-id 1) (group 0) (name \"g\"))))"),
        str_lit("(prefab (version 1) (name \"x\") (dim 1.0 1.0) (thumb \"***\") (items (group (local-id 1) (group 0) (name \"g\"))))"),
        str_lit("(prefab (version 1) (name \"x\") (dim 1.0 1.0) (items))"),
        str_lit("(prefab (version 1) (name \"x\") (dim 1.0 1.0) (items (group (local-id 1) (group 1) (name \"g\"))))"),
        str_lit("(prefab (version 1) (name \"x\") (dim 1.0 1.0) (items (group (local-id 1) (group 0) (name \"g\"))))(extra)"),
        str_lit("(prefab (version 1) (name \"x\") (dim 1.0 1.0) (items (path (local-id 1) (group 0) (layer \"L\") (name \"\") (curve (closed false) (catmull false) (pts (pt 0 0 0 false) (pt 1 0 0 false)) (pts (pt 2 0 0 false)) (segs (seg line) (seg line))) (style (asset \"\" 0 0) (scale 1) (miter-limit 4) (flip false) (join round) (tint \"#ffffffff\") (start none len 0) (end none len 0)))))"),
        str_lit("(prefab (version 1) (name \"x\") (dim 1.0 1.0) (items (path (local-id 1) (group 0) (layer \"L\") (name \"\") (curve (closed false) (catmull false) (pts (pt 0 0 0 false) (pt 1 0 0 false)) (segs (seg line) (seg line)) (segs (seg line))) (style (asset \"\" 0 0) (scale 1) (miter-limit 4) (flip false) (join round) (tint \"#ffffffff\") (start none len 0) (end none len 0)))))"),
        str_lit("(prefab (version 1) (name \"x\") (dim 1.0 1.0) (items (area (local-id 1) (name \"A\") (next-ring-id 2) (roofed false) (origin 0 0) (rings (ring (id 1) (curve (closed true) (catmull false) (pts (pt 0 0 0 false) (pt 1 0 0 false) (pt 0 1 0 false)) (segs (seg line) (seg line) (seg line))))) (ops (op (kind floor) (layer \"L\") (name \"\") (target all) (target all) (asset \"\" 0 0) (scale 1) (rotation 0) (tint \"#ffffffff\") (border (asset \"\" 0 0) (enabled false) (flip false) (scale 1)))))))"),
    };
    for (size_t i = 0; i < array_len(bad_inputs); ++i) {
        expect(!map_prefab_load_mem(str_lit("<bad>"), bad_inputs[i], &loaded));
        expect_eq(loaded.items.len, 0UL);
        test_stderr_clear();
    }

    locus_cleanup(strbuf_free) struct strbuf pdir = {0};
    if (path_home().len > 0) {
        expect(map_prefab_dir(&pdir));
        expect(str_ends_with(strbuf_str(&pdir), str_lit(".locus/prefabs")));
    }

    // Light falloff round-trip & backward-compat default when omitted in v2 prefab.
    locus_cleanup(map_light_free) struct map_light pl = map_light_default(map_light_point);
    pl.pos = make_pt(6.0, 6.0);
    pl.falloff = map_light_falloff_tabletop;
    map_id plid = map_add_light(m, lvl0->id, &pl);
    require(expect_ne(plid, map_id_nil));
    locus_cleanup(map_bundle_free) struct map_bundle lb = {0};
    expect(map_bundle_capture(m, &plid, 1, false, &lb));
    strbuf_set_cstr(&lb.name, "Torch Falloff");
    locus_cleanup(strbuf_free) struct strbuf ltxt = {0};
    expect(map_prefab_save_mem(&lb, nullptr, 0, &ltxt));
    expect(str_contains(strbuf_str(&ltxt), str_lit("(falloff tabletop)")));
    locus_cleanup(map_bundle_free) struct map_bundle lloaded = {0};
    expect(map_prefab_load_mem(str_lit("<light>"), strbuf_str(&ltxt), &lloaded));
    require(expect_eq(lloaded.items.len, 1U));
    expect_eq(lloaded.items.v[0].light.falloff, map_light_falloff_tabletop);

    locus_cleanup(map_bundle_free) struct map_bundle lcompat = {0};
    expect(map_prefab_load_mem(str_lit("<light_compat>"),
            str_lit("(prefab (version 2) (name \"L\") (dim 1 1) (items (light (local-id 1) (group 0) (kind point) (enabled true) (name \"\") (cookie \"\" 0 0) (pos 0 0) (z 1.8) (radius (outer 6) (core 1.5) (source 0.3)) (intensity 1.25) (center \"#ffcc80ff\") (edge \"#00000000\") (angle 0) (cone (spread 0.785398) (soft 0.15)))))"),
            &lcompat));
    require(expect_eq(lcompat.items.len, 1U));
    expect_eq(lcompat.items.v[0].light.falloff, map_light_falloff_smooth);
}


// -----------------------------------------------------------------------------
// fuzz: map_prefab_fuzz
// -----------------------------------------------------------------------------

static void prefab_fuzz_one_raw(struct str src)
{
    locus_cleanup(map_bundle_free) struct map_bundle b = {0};
    locus_cleanup(map_prefab_meta_free) struct map_prefab_meta meta = {0};
    locus_cleanup(arr_cleanup) u8_arr thumb = {0};

    if (map_prefab_load_mem(str_lit("<fuzz>"), src, &b)) {
        expect(map_bundle_valid(&b));
        locus_cleanup(strbuf_free) struct strbuf re = {0};
        expect(map_prefab_save_mem(&b, nullptr, 0, &re));
    }
    (void) map_prefab_probe_mem(str_lit("<fuzz>"), src, &meta);
    (void) map_prefab_read_thumb_mem(str_lit("<fuzz>"), src, &thumb);
}

static void t_map_prefab_fuzz(void)
{
    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(64);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        const uint8_t *in = nullptr;
        size_t len = 0;
        if (test_fuzz_input(&fz, &in, &len)) {
            prefab_fuzz_one_raw(make_str((const char *) in, len));
            continue;
        }

        locus_cleanup(prefab_cleanup_map) struct map *m = map_alloc((struct map_opts) {0});
        require_not_null(m);
        struct map_level *lvl = map_active_level(m);
        map_id lyr = lvl->layers.v[test_fuzz_index(&fz, lvl->layers.len)].id;

        locus_cleanup(arr_cleanup) map_id_arr ids = {0};
        size_t n = test_fuzz_range(&fz, 1, 4);
        for (size_t i = 0; i < n; ++i) {
            locus_cleanup(map_object_free) struct map_object o = obj_make_sample(
                    str_lit("O"), str_lit("p://x.png"), 128, 128,
                    make_pt(test_fuzz_f64(&fz, -5, 5), test_fuzz_f64(&fz, -5, 5)),
                    test_fuzz_f64(&fz, -3, 3), test_fuzz_f64(&fz, 0.5, 2.0));
            arr_push(&ids, map_add_object(m, lyr, &o));
        }
        if (test_fuzz_bool(&fz)) {
            locus_cleanup(map_text_free) struct map_text t = map_text_default();
            strbuf_set_cstr(&t.text, "Label\nLine2");
            t.pos = make_pt(test_fuzz_f64(&fz, -5, 5), test_fuzz_f64(&fz, -5, 5));
            arr_push(&ids, map_add_text(m, lyr, &t));
        }
        if (test_fuzz_bool(&fz)) {
            map_id gid = map_add_group(m, lvl->id, str_lit("Grp"), map_id_nil, ids.v, ids.len);
            arr_clear(&ids);
            arr_push(&ids, gid);
        }

        locus_cleanup(map_bundle_free) struct map_bundle b = {0};
        require(map_bundle_capture(m, ids.v, ids.len, true, &b));
        strbuf_set_cstr(&b.name, "FuzzPrefab");

        uint8_t thumb[16] = { 1, 2, 3, 4, 5, 6, 7, 8 };
        locus_cleanup(strbuf_free) struct strbuf saved = {0};
        expect(map_prefab_save_mem(&b, thumb, 8, &saved));

        if (test_fuzz_chance(&fz, 1, 4)) {
            // Mutate saved text to verify malformed resilience.
            size_t cut = test_fuzz_index(&fz, saved.len);
            saved.str[cut] = (char) test_fuzz_range(&fz, 1, 127);
            prefab_fuzz_one_raw(strbuf_str(&saved));
            continue;
        }

        locus_cleanup(map_bundle_free) struct map_bundle loaded = {0};
        expect(map_prefab_load_mem(str_lit("<fz>"), strbuf_str(&saved), &loaded));
        expect(map_bundle_shift(&b, -b.origin.x, -b.origin.y));
        for (size_t i = 0; i < b.items.len; ++i) b.items.v[i].src_layer_id = map_id_nil;
        expect(map_bundle_eq(&loaded, &b));

        expect(map_bundle_stamp(m, &loaded, (struct map_bundle_stamp_opts) {
            .pos = make_pt(15.0, 15.0),
            .flip = { .x = test_fuzz_bool(&fz), .y = test_fuzz_bool(&fz) },
            .wrap_as_group = test_fuzz_bool(&fz),
        }, nullptr, nullptr));
        expect(map_validate(m));

        char err[128] = {0};
        expect_eq(test_stderr_read(err, sizeof(err)), 0U);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case prefab_tests[] = {
    test_case(prefab_bundle_capture_and_stamp),
    test_case(prefab_save_load_probe),
    test_fuzz_case(map_prefab_fuzz),
};
