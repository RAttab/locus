/* test/io/prefab_test.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void io_prefab_test_cleanup_map(struct map **m)
{
    map_free(*m);
}

static struct map_curve io_prefab_test_make_line(struct pt a, struct pt b)
{
    struct map_curve c = {0};
    map_curve_push(&c, a);
    map_curve_push(&c, b);
    return c;
}

static void io_prefab_test_build_scene(
        struct map *m, map_id lyr_low, map_id lyr_wall, map_id lyr_lbl,
        map_id *out_top_group, map_id *out_area)
{
    map_id lvl_id = m->active_level;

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
    w.curve = io_prefab_test_make_line(make_pt(8.0, 8.0), make_pt(14.0, 8.0));
    map_id wid = map_add_wall(m, lyr_wall, &w);

    locus_cleanup(map_portal_free) struct map_portal ptl = map_portal_default();
    map_asset_ref_set(&ptl.asset, str_lit("pack://portals/door.png"), 256, 64);
    ptl.host.id = wid;
    ptl.host.seg.t = 0.5;
    ptl.host.offset = 0.1;
    map_id pid = map_add_portal(m, lyr_wall, &ptl);

    locus_cleanup(map_path_free) struct map_path pa = map_path_default();
    pa.curve = io_prefab_test_make_line(make_pt(8.0, 12.0), make_pt(14.0, 12.0));
    pa.curve.segs.v[0].kind = map_seg_bulge;
    pa.curve.segs.v[0].bulge = 0.35;
    map_id paid = map_add_path(m, lyr_low, &pa);
    require(oid && tid && wid && pid && paid);

    map_id inner_mems[2] = { oid, tid };
    map_id inner_g = map_add_group(m, lvl_id, str_lit("Inner"), map_id_nil, inner_mems, 2);
    map_id outer_mems[4] = { inner_g, wid, pid, paid };
    map_id outer_g = map_add_group(m, lvl_id, str_lit("Vignette"), map_id_nil, outer_mems, 4);
    require(inner_g && outer_g);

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

    *out_top_group = outer_g;
    *out_area = aid;
}


// -----------------------------------------------------------------------------
// prefab S-expr save / load / probe / thumb / compat
// -----------------------------------------------------------------------------

static void t_prefab_save_load_probe(void)
{
    locus_cleanup(io_prefab_test_cleanup_map) struct map *m = map_alloc((struct map_opts) {0});
    require_not_null(m);
    struct map_level *lvl0 = map_active_level(m);
    map_id outer_g = 0, aid = 0;
    io_prefab_test_build_scene(
            m, lvl0->layers.v[3].id, lvl0->layers.v[6].id, lvl0->layers.v[8].id,
            &outer_g, &aid);

    map_id cap_ids[2] = { outer_g, aid };
    locus_cleanup(map_bundle_free) struct map_bundle src = {0};
    expect(map_bundle_capture(m, cap_ids, 2, true, &src));
    strbuf_set_cstr(&src.name, "Alcove Set");
    arr_push(&src.tags, strbuf_from(str_lit("tavern")));
    arr_push(&src.tags, strbuf_from(str_lit("wood")));
    expect_ne(src.origin.x, 0.0);

    static const uint8_t fake_webp[] = { 'R', 'I', 'F', 'F', 1, 2, 3, 4, 'W', 'E', 'B', 'P' };
    locus_cleanup(strbuf_free) struct strbuf text = {0};
    expect(io_prefab_save_mem(&src, fake_webp, sizeof(fake_webp), &text));

    // Verify new typed literal tokens are emitted (#RRGGBBAA, %"...", $"...").
    struct str text_s = strbuf_str(&text);
    expect(str_contains(text_s, str_lit("(thumb %\"")));
    expect(str_contains(text_s, str_lit("$\"pack://objs/crate.png\"")));
    expect(str_contains(text_s, str_lit("(custom-color #C83228FF)")));

    // Probe & thumb read without full bundle parse.
    locus_cleanup(io_prefab_meta_free) struct io_prefab_meta meta = {0};
    expect(io_prefab_probe_mem(str_lit("<mem>"), text_s, &meta));
    expect_eq(meta.version, io_prefab_version);
    expect_str_eq(strbuf_cstr(&meta.name), "Alcove Set");
    expect_eq(meta.tags.len, 2UL);
    expect_str_eq(strbuf_cstr(&meta.tags.v[0]), "tavern");
    expect_near(meta.dim.w, src.dim.w, 1e-12);
    expect_near(meta.dim.h, src.dim.h, 1e-12);

    locus_cleanup(arr_cleanup) u8_arr got_thumb = {0};
    expect(io_prefab_read_thumb_mem(str_lit("<mem>"), text_s, &got_thumb));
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
    expect(io_prefab_load_mem(str_lit("<mem>"), text_s, &loaded));
    expect(map_bundle_eq(&loaded, &expected));

    // Disk save/load + stamp onto map.
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
        test_tmp_dir_open("locus_prefab_XXXXXX");
    require(dir.ok);
    char ppath[PATH_MAX];
    test_join_path(ppath, sizeof(ppath), dir.path, "sub/alcove.prefab");
    expect(io_prefab_save(make_str_cstr(ppath), &src, fake_webp, sizeof(fake_webp)));
    locus_cleanup(map_bundle_free) struct map_bundle disk = {0};
    expect(io_prefab_load(make_str_cstr(ppath), &disk));
    expect(map_bundle_eq(&disk, &expected));

    expect(map_bundle_stamp(m, &disk, (struct map_bundle_stamp_opts) {
        .pos = make_pt(25.0, 25.0),
        .wrap_as_group = true,
    }, nullptr, nullptr));
    expect(map_validate(m));

    // Rejections: version != 1, unknown field, non-typed or bad thumb b64, trailing form.
    test_stderr_clear();
    static const struct str bad_inputs[] = {
        str_lit("(prefab (version 2) (name \"x\") (dim 1.0 1.0) (items (group (local-id 1) (group 0) (name \"g\"))))"),
        str_lit("(prefab (version 0) (name \"x\") (dim 1.0 1.0) (items (group (local-id 1) (group 0) (name \"g\"))))"),
        str_lit("(prefab (version 1) (name \"x\") (dim 1.0 1.0) (unknown 1) (items (group (local-id 1) (group 0) (name \"g\"))))"),
        str_lit("(prefab (version 1) (name \"x\") (dim 1.0 1.0) (thumb \"UklGRgECAwRXRUJQ\") (items (group (local-id 1) (group 0) (name \"g\"))))"),
        str_lit("(prefab (version 1) (name \"x\") (dim 1.0 1.0) (thumb %\"***\") (items (group (local-id 1) (group 0) (name \"g\"))))"),
        str_lit("(prefab (version 1) (name \"x\") (dim 1.0 1.0) (items))"),
        str_lit("(prefab (version 1) (name \"x\") (dim 1.0 1.0) (items (group (local-id 1) (group 1) (name \"g\"))))"),
        str_lit("(prefab (version 1) (name \"x\") (dim 1.0 1.0) (items (group (local-id 1) (group 0) (name \"g\"))))(extra)"),
        str_lit("(prefab (version 1) (name \"x\") (dim 1.0 1.0) (items (path (local-id 1) (group 0) (layer \"L\") (name \"\") (curve (closed false) (catmull false) (pts (pt 0 0 0 false) (pt 1 0 0 false)) (pts (pt 2 0 0 false)) (segs (seg line) (seg line))) (style (asset \"\" 0 0) (scale 1) (miter-limit 4) (flip false) (join round) (tint \"#ffffffff\") (start none len 0) (end none len 0)))))"),
        str_lit("(prefab (version 1) (name \"x\") (dim 1.0 1.0) (items (path (local-id 1) (group 0) (layer \"L\") (name \"\") (curve (closed false) (catmull false) (pts (pt 0 0 0 false) (pt 1 0 0 false)) (segs (seg line) (seg line)) (segs (seg line))) (style (asset \"\" 0 0) (scale 1) (miter-limit 4) (flip false) (join round) (tint \"#ffffffff\") (start none len 0) (end none len 0)))))"),
        str_lit("(prefab (version 1) (name \"x\") (dim 1.0 1.0) (items (area (local-id 1) (name \"A\") (next-ring-id 2) (roofed false) (origin 0 0) (rings (ring (id 1) (curve (closed true) (catmull false) (pts (pt 0 0 0 false) (pt 1 0 0 false) (pt 0 1 0 false)) (segs (seg line) (seg line) (seg line))))) (ops (op (kind floor) (layer \"L\") (name \"\") (target all) (target all) (asset \"\" 0 0) (scale 1) (rotation 0) (tint \"#ffffffff\") (border (asset \"\" 0 0) (enabled false) (flip false) (scale 1)))))))"),
    };
    for (size_t i = 0; i < array_len(bad_inputs); ++i) {
        expect(!io_prefab_load_mem(str_lit("<bad>"), bad_inputs[i], &loaded));
        expect_eq(loaded.items.len, 0UL);
        test_stderr_clear();
    }

    // Duplicate nested sub-forms reset cleanly instead of retaining stale fields.
    static const char dup_sub_prefab[] =
        "(prefab (version 1) (name \"DupSub\") (dim 4.0 4.0)\n"
        "  (items\n"
        "    (wall (local-id 1) (group 0) (layer \"L\")\n"
        "      (curve (closed false) (catmull false) (pts (pt 0 0 0 false) (pt 2 0 0 false)) (segs (seg line) (seg line)))\n"
        "      (style (asset $\"pack://w.png\" 64 64)\n"
        "        (end-cap (asset $\"pack://first/cap.png\" 32 32) (enabled true))\n"
        "        (end-cap (enabled false))))\n"
        "    (portal (local-id 2) (group 0) (layer \"L\") (host 0 0) (pos 1 1)\n"
        "      (light window #112233FF 0.9)\n"
        "      (light open))\n"
        "    (text (local-id 3) (group 0) (layer \"L\") (body \"Hi\") (pos 1 2)\n"
        "      (halo (color #FF0000FF) (width 0.5)) (halo (enabled false))\n"
        "      (box (fill #FF0000FF) (border #00FF00FF) (border-w 0.2) (padding 0.8) (radius 0.4)) (box (enabled false)))\n"
        "    (area (local-id 4) (name \"A\") (next-ring-id 2) (roofed false) (origin 0 0)\n"
        "      (rings (ring (id 1) (curve (closed true) (catmull false) (pts (pt 0 0 0 false) (pt 2 0 0 false) (pt 0 2 0 false)) (segs (seg line) (seg line) (seg line)))))\n"
        "      (ops (op (kind floor) (layer \"L\") (target all)\n"
        "        (border (asset $\"pack://first/b.png\" 32 32) (enabled true) (flip true) (scale 2.5))\n"
        "        (border (enabled false)))))))";
    expect(io_prefab_load_mem(str_lit("<dupsub>"), make_str_cstr(dup_sub_prefab), &loaded));
    require(expect_eq(loaded.items.len, 4UL));
    expect(!loaded.items.v[0].wall.style.end_cap.enabled);
    expect(strbuf_empty(&loaded.items.v[0].wall.style.end_cap.asset.uri));
    expect_eq(loaded.items.v[1].portal.light.state, map_portal_open);
    expect(rgba_eq(loaded.items.v[1].portal.light.tint, rgba_white()));
    expect_near(loaded.items.v[1].portal.light.opacity, 0.35, 1e-9);
    expect(!loaded.items.v[2].text.halo.enabled);
    expect(rgba_eq(loaded.items.v[2].text.halo.color, make_rgba(16, 16, 18, 230)));
    expect_near(loaded.items.v[2].text.halo.width, 0.12, 1e-9);
    expect(!loaded.items.v[2].text.box.enabled);
    expect(rgba_eq(loaded.items.v[2].text.box.fill, make_rgba(22, 23, 26, 210)));
    expect(rgba_eq(loaded.items.v[2].text.box.border, make_rgba(180, 174, 162, 180)));
    expect_near(loaded.items.v[2].text.box.border_w, 0.05, 1e-9);
    expect_near(loaded.items.v[2].text.box.padding, 0.25, 1e-9);
    expect_near(loaded.items.v[2].text.box.radius, 0.12, 1e-9);
    expect(!loaded.items.v[3].area.ops.v[0].floor.border.enabled);
    expect(!loaded.items.v[3].area.ops.v[0].floor.border.flip);
    expect_near(loaded.items.v[3].area.ops.v[0].floor.border.scale, 1.0, 1e-9);
    expect(strbuf_empty(&loaded.items.v[3].area.ops.v[0].floor.border.asset.uri));

    locus_cleanup(strbuf_free) struct strbuf pdir = {0};
    if (path_home().len > 0) {
        expect(io_prefab_dir(&pdir));
        expect(str_ends_with(strbuf_str(&pdir), str_lit(".locus/prefabs")));
    }
}

static void t_prefab_lights_and_validation(void)
{
    locus_cleanup(io_prefab_test_cleanup_map) struct map *m = map_alloc((struct map_opts) {0});
    require_not_null(m);
    struct map_level *lvl0 = map_active_level(m);

    // Light falloff round-trip in v1 prefab.
    locus_cleanup(map_light_free) struct map_light pl = map_light_default(map_light_point);
    pl.pos = make_pt(6.0, 6.0);
    pl.falloff = map_light_falloff_tabletop;
    pl.style_bands = 4U;
    map_asset_ref_set(&pl.cookie, str_lit("pack://cookies/grate.png"), 128, 128);
    map_id plid = map_add_light(m, lvl0->id, &pl);
    require(expect_ne(plid, map_id_nil));

    locus_cleanup(map_bundle_free) struct map_bundle lb = {0};
    expect(map_bundle_capture(m, &plid, 1, false, &lb));
    strbuf_set_cstr(&lb.name, "Torch Falloff");

    locus_cleanup(strbuf_free) struct strbuf ltxt = {0};
    expect(io_prefab_save_mem(&lb, nullptr, 0, &ltxt));
    expect(str_contains(strbuf_str(&ltxt), str_lit("(falloff tabletop)")));

    locus_cleanup(io_prefab_meta_free) struct io_prefab_meta meta = {0};
    expect(io_prefab_probe_mem(str_lit("<v1>"), strbuf_str(&ltxt), &meta));
    expect_eq(meta.version, 1U);

    locus_cleanup(map_bundle_free) struct map_bundle expected = map_bundle_clone(&lb);
    expect(map_bundle_shift(&expected, -lb.origin.x, -lb.origin.y));
    for (size_t i = 0; i < expected.items.len; ++i)
        expected.items.v[i].src_layer_id = map_id_nil;

    locus_cleanup(map_bundle_free) struct map_bundle lloaded = {0};
    expect(io_prefab_load_mem(str_lit("<light>"), strbuf_str(&ltxt), &lloaded));
    expect(map_bundle_eq(&lloaded, &expected));

    // Malformed (light ...) rejections.
    locus_cleanup(map_bundle_free) struct map_bundle lbad = {0};
    test_stderr_clear();
    static const struct str bad_lights[] = {
        str_lit("(prefab (version 1) (name \"Bad\") (dim 1 1) (items (light (local-id 1) (group 0) (kind bogus))))"),
        str_lit("(prefab (version 1) (name \"Bad\") (dim 1 1) (items (light (local-id 1) (group 0) (kind point) (z 99))))"),
        str_lit("(prefab (version 1) (name \"Bad\") (dim 1 1) (items (light (local-id 1) (group 0) (kind point) (radius (outer 2) (core 3) (source 0.2)))))"),
        str_lit("(prefab (version 1) (name \"Bad\") (dim 1 1) (items (light (local-id 1) (group 0) (kind cone) (cone (spread 0) (soft 0)))))"),
        str_lit("(prefab (version 1) (name \"Bad\") (dim 1 1) (items (light (local-id 1) (group 0) (kind point) (unknown 1))))"),
    };
    for (size_t i = 0; i < array_len(bad_lights); ++i) {
        expect(!io_prefab_load_mem(str_lit("<bad_l>"), bad_lights[i], &lbad));
        expect_eq(lbad.items.len, 0UL);
        test_stderr_clear();
    }

    // Asset URIs with control chars (< 0x20) fail io_prefab_save_mem() cleanly.
    struct map_bundle bad_uri_b = {
        .name = strbuf_from(str_lit("BadURI")),
        .dim = { .w = 1.0, .h = 1.0 },
    };
    struct map_bundle_item bu_it = {
        .local_id = 1,
        .kind = map_kind_object,
        .layer_name = strbuf_from(str_lit("Objects")),
        .object = map_object_default(),
    };
    map_asset_ref_set(&bu_it.object.asset, str_lit("pack://objs/bad\turi.png"), 64, 64);
    arr_push(&bad_uri_b.items, bu_it);
    locus_cleanup(strbuf_free) struct strbuf bad_p_out = {0};
    expect(!io_prefab_save_mem(&bad_uri_b, nullptr, 0, &bad_p_out));
    map_bundle_free(&bad_uri_b);
}


// -----------------------------------------------------------------------------
// fuzz: io_prefab_fuzz
// -----------------------------------------------------------------------------

static void io_prefab_fuzz_one_raw(struct str src)
{
    locus_cleanup(map_bundle_free) struct map_bundle b = {0};
    locus_cleanup(io_prefab_meta_free) struct io_prefab_meta meta = {0};
    locus_cleanup(arr_cleanup) u8_arr thumb = {0};

    if (io_prefab_load_mem(str_lit("<fuzz>"), src, &b)) {
        expect(map_bundle_valid(&b));
        locus_cleanup(strbuf_free) struct strbuf re = {0};
        expect(io_prefab_save_mem(&b, nullptr, 0, &re));
    }
    (void) io_prefab_probe_mem(str_lit("<fuzz>"), src, &meta);
    (void) io_prefab_read_thumb_mem(str_lit("<fuzz>"), src, &thumb);
}

static void t_io_prefab_fuzz(void)
{
    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(64);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        const uint8_t *in = nullptr;
        size_t len = 0;
        if (test_fuzz_input(&fz, &in, &len)) {
            io_prefab_fuzz_one_raw(make_str((const char *) in, len));
            continue;
        }

        locus_cleanup(io_prefab_test_cleanup_map) struct map *m = map_alloc((struct map_opts) {0});
        require_not_null(m);
        struct map_level *lvl = map_active_level(m);
        map_id lyr = lvl->layers.v[test_fuzz_index(&fz, lvl->layers.len)].id;

        locus_cleanup(arr_cleanup) map_id_arr ids = {0};
        size_t n = test_fuzz_range(&fz, 1, 4);
        for (size_t i = 0; i < n; ++i) {
            locus_cleanup(map_object_free) struct map_object o = map_object_default();
            strbuf_set_cstr(&o.name, "O");
            map_asset_ref_set(&o.asset, str_lit("p://x.png"), 128, 128);
            o.pos = make_pt(test_fuzz_f64(&fz, -5, 5), test_fuzz_f64(&fz, -5, 5));
            o.angle = test_fuzz_f64(&fz, -3, 3);
            o.scale = test_fuzz_f64(&fz, 0.5, 2.0);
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
        expect(io_prefab_save_mem(&b, thumb, 8, &saved));

        if (test_fuzz_chance(&fz, 1, 4)) {
            size_t cut = test_fuzz_index(&fz, saved.len);
            saved.str[cut] = (char) test_fuzz_range(&fz, 1, 127);
            io_prefab_fuzz_one_raw(strbuf_str(&saved));
            continue;
        }

        locus_cleanup(map_bundle_free) struct map_bundle loaded = {0};
        expect(io_prefab_load_mem(str_lit("<fz>"), strbuf_str(&saved), &loaded));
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
    test_case(prefab_save_load_probe),
    test_case(prefab_lights_and_validation),
    test_fuzz_case(io_prefab_fuzz),
};
