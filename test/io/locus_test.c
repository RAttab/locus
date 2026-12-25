/* test/io/locus_test.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers & assertions
// -----------------------------------------------------------------------------

static void io_locus_test_cleanup_map(struct map **m)
{
    map_free(*m);
}

static void io_locus_assert_layer_eq(
        const struct map_layer *a, const struct map_layer *b)
{
    expect_eq(a->id, b->id);
    expect(str_eq(strbuf_str(&a->name), strbuf_str(&b->name)));
    if (isinf(a->shadow_h)) {
        expect(isinf(b->shadow_h) && b->shadow_h > 0.0);
    }
    else {
        expect_eq(a->shadow_h, b->shadow_h);
    }
    expect_eq(a->slot, b->slot);
    expect_eq(a->visible, b->visible);
    expect_eq(a->locked, b->locked);
    expect_eq(a->printable, b->printable);
    require(expect_eq(a->items.len, b->items.len));
    for (size_t i = 0; i < a->items.len; ++i)
        expect_eq(a->items.v[i], b->items.v[i]);
}

static void io_locus_assert_level_eq(
        const struct map_level *a, const struct map_level *b)
{
    expect_eq(a->id, b->id);
    expect(str_eq(strbuf_str(&a->name), strbuf_str(&b->name)));
    expect_eq(a->active_layer, b->active_layer);
    expect(map_asset_ref_eq(&a->bg.asset, &b->bg.asset));
    expect(rgba_eq(a->bg.tint, b->bg.tint));
    expect_eq(a->bg.scale, b->bg.scale);
    expect_eq(a->bg.blur_below, b->bg.blur_below);
    expect(map_light_env_eq(&a->lighting, &b->lighting));

    require(expect_eq(a->layers.len, b->layers.len));
    for (size_t i = 0; i < a->layers.len; ++i)
        io_locus_assert_layer_eq(&a->layers.v[i], &b->layers.v[i]);

    require(expect_eq(a->paths.len, b->paths.len));
    for (size_t i = 0; i < a->paths.len; ++i) {
        expect_eq(a->paths.v[i].id, b->paths.v[i].id);
        expect_eq(a->paths.v[i].layer_id, b->paths.v[i].layer_id);
        expect(map_path_eq(&a->paths.v[i], &b->paths.v[i]));
    }

    require(expect_eq(a->walls.len, b->walls.len));
    for (size_t i = 0; i < a->walls.len; ++i) {
        expect_eq(a->walls.v[i].id, b->walls.v[i].id);
        expect_eq(a->walls.v[i].layer_id, b->walls.v[i].layer_id);
        expect(map_wall_eq(&a->walls.v[i], &b->walls.v[i]));
    }

    require(expect_eq(a->portals.len, b->portals.len));
    for (size_t i = 0; i < a->portals.len; ++i) {
        expect_eq(a->portals.v[i].id, b->portals.v[i].id);
        expect(map_portal_eq(&a->portals.v[i], &b->portals.v[i]));
    }

    require(expect_eq(a->objects.len, b->objects.len));
    for (size_t i = 0; i < a->objects.len; ++i) {
        expect_eq(a->objects.v[i].id, b->objects.v[i].id);
        expect(map_object_eq(&a->objects.v[i], &b->objects.v[i]));
    }

    require(expect_eq(a->texts.len, b->texts.len));
    for (size_t i = 0; i < a->texts.len; ++i) {
        expect_eq(a->texts.v[i].id, b->texts.v[i].id);
        expect(map_text_eq(&a->texts.v[i], &b->texts.v[i]));
    }

    require(expect_eq(a->lights.len, b->lights.len));
    for (size_t i = 0; i < a->lights.len; ++i) {
        expect_eq(a->lights.v[i].id, b->lights.v[i].id);
        expect(map_light_eq(&a->lights.v[i], &b->lights.v[i]));
    }

    require(expect_eq(a->groups.len, b->groups.len));
    for (size_t i = 0; i < a->groups.len; ++i) {
        expect_eq(a->groups.v[i].id, b->groups.v[i].id);
        expect(map_group_eq(&a->groups.v[i], &b->groups.v[i]));
    }

    require(expect_eq(a->areas.len, b->areas.len));
    for (size_t i = 0; i < a->areas.len; ++i) {
        expect_eq(a->areas.v[i].id, b->areas.v[i].id);
        expect(map_area_eq(&a->areas.v[i], &b->areas.v[i]));
        require(expect_eq(a->areas.v[i].ops.len, b->areas.v[i].ops.len));
        for (size_t j = 0; j < a->areas.v[i].ops.len; ++j) {
            expect_eq(a->areas.v[i].ops.v[j].id, b->areas.v[i].ops.v[j].id);
            expect_eq(a->areas.v[i].ops.v[j].layer_id, b->areas.v[i].ops.v[j].layer_id);
        }
    }
}

static void io_locus_assert_map_eq(const struct map *a, const struct map *b)
{
    expect(str_eq(strbuf_str(&a->name), strbuf_str(&b->name)));
    expect(map_grid_eq(&a->grid, &b->grid));
    expect_eq(a->active_level, b->active_level);
    expect_eq(a->next_id_seq, b->next_id_seq);
    require(expect_eq(a->default_layers.len, b->default_layers.len));
    for (size_t i = 0; i < a->default_layers.len; ++i) {
        const struct map_layer_def *da = &a->default_layers.v[i];
        const struct map_layer_def *db = &b->default_layers.v[i];
        expect(str_eq(strbuf_str(&da->name), strbuf_str(&db->name)));
        expect_eq(da->slot, db->slot);
        expect_eq(da->visible, db->visible);
        expect_eq(da->locked, db->locked);
        expect_eq(da->printable, db->printable);
        if (isinf(da->shadow_h)) expect(isinf(db->shadow_h));
        else expect_eq(da->shadow_h, db->shadow_h);
    }

    require(expect_eq(a->levels.len, b->levels.len));
    for (size_t i = 0; i < a->levels.len; ++i)
        io_locus_assert_level_eq(&a->levels.v[i], &b->levels.v[i]);
}

static struct map_curve io_locus_make_mixed_curve(void)
{
    struct map_curve c = { .closed = false, .catmull_rom = false };
    arr_push(&c.pts, ((struct map_curve_pt) { .pos = make_pt(1.0, 1.0) }));
    arr_push(&c.pts, ((struct map_curve_pt) { .pos = make_pt(4.0, 1.0), .fillet = 0.25 }));
    arr_push(&c.pts, ((struct map_curve_pt) { .pos = make_pt(6.0, 3.0), .smooth = true }));
    arr_push(&c.pts, ((struct map_curve_pt) { .pos = make_pt(8.0, 2.0) }));
    arr_push(&c.pts, ((struct map_curve_pt) { .pos = make_pt(11.0, 5.0) }));

    arr_push(&c.segs, ((struct map_curve_seg) { .kind = map_seg_line }));
    arr_push(&c.segs, ((struct map_curve_seg) { .kind = map_seg_bulge, .bulge = -0.25 }));
    arr_push(&c.segs, ((struct map_curve_seg) { .kind = map_seg_quad, .c1 = make_pt(7.0, 0.5) }));
    arr_push(&c.segs, ((struct map_curve_seg) {
        .kind = map_seg_cubic,
        .c1 = make_pt(9.0, 4.0),
        .c2 = make_pt(10.0, 1.0),
    }));
    arr_push(&c.segs, ((struct map_curve_seg) { .kind = map_seg_line }));
    return c;
}

static void io_locus_build_rich_map(struct map **out_map)
{
    struct map_grid grid = map_grid_default();
    grid.kind = map_grid_hex_pointy;
    grid.line = map_grid_line_dashed;
    grid.unit = map_unit_m;
    grid.snap.div = map_snap_quarter;
    grid.snap.hex = map_hex_snap_center | map_hex_snap_vertex;
    grid.visible = false;
    grid.w = 32;
    grid.h = 24;
    grid.ppi = 150;
    grid.cell.in = 0.5;
    grid.cell.scale = 1.5;
    grid.color = make_rgba(0x11, 0x22, 0x33, 0x88);

    struct map *m = map_alloc((struct map_opts) {
        .name = str_lit("Crimson Keep"),
        .grid = grid,
    });
    require_not_null(m);

    struct map_level *lvl0 = map_active_level(m);
    map_level_set_bg(
            lvl0, str_lit("pack://bg/parchment.png"), 1024, 1024, 1.25,
            make_rgba(240, 230, 210, 255), true);

    const struct map_light_preset *dusk = map_light_preset_find(str_lit("dusk"));
    require_not_null(dusk);
    struct map_light_env env = dusk->env;
    env.shadows.hard_walls = true;
    env.shadows.denoise_shadows = true;
    env.grade.bands = 4U;
    env.grade.band_soft = 0.35f;
    env.grade.scope = map_light_bands_indoors;
    expect(map_level_set_lighting(m, lvl0->id, &env));

    // Configure an infinite shadow_h layer and a locked/non-printable layer.
    map_id lyr_floor = lvl0->layers.v[1].id;
    map_id lyr_low = lvl0->layers.v[3].id;
    map_id lyr_wall = lvl0->layers.v[6].id;
    map_id lyr_gm = lvl0->layers.v[9].id;
    expect(map_layer_set_height(m, lyr_wall, INFINITY));
    expect(map_layer_set_locked(m, lyr_gm, true));
    expect(map_layer_set_visible(m, lyr_gm, false));
    expect(map_set_active_layer(m, lyr_wall));

    // Path with line/bulge/quad/cubic segments + end tapers + Ryū edge values.
    locus_cleanup(map_path_free) struct map_path pa = map_path_default();
    strbuf_set_cstr(&pa.name, "Stream");
    pa.curve = io_locus_make_mixed_curve();
    map_asset_ref_set(&pa.style.asset, str_lit("pack://paths/stream.png"), 512, 128);
    pa.style.scale = 0.1 + 0.2;
    pa.style.miter_limit = 5.5;
    pa.style.flip = true;
    pa.style.join = path_join_bevel;
    pa.style.tint = make_rgba(10, 20, 30, 200);
    pa.style.ends.start = (struct path_end_opts) {
        .style = path_end_fade, .mode = path_taper_len, .len = 0.75,
    };
    pa.style.ends.end = (struct path_end_opts) {
        .style = path_end_triangle, .mode = path_taper_last_seg, .len = 1.0,
    };
    map_id paid = map_add_path(m, lyr_low, &pa);

    // Catmull-rom wall with end-cap & translucent light, plus hosted portal.
    locus_cleanup(map_wall_free) struct map_wall wl = map_wall_default();
    strbuf_set_cstr(&wl.name, "Keep Wall");
    map_curve_push(&wl.curve, make_pt(4.0, 4.0));
    map_curve_push(&wl.curve, make_pt(10.0, 4.0));
    map_curve_push(&wl.curve, make_pt(10.0, 10.0));
    expect(map_curve_set_catmull(&wl.curve, true));
    map_asset_ref_set(&wl.style.asset, str_lit("pack://walls/stone.png"), 256, 64);
    map_asset_ref_set(&wl.style.end_cap.asset, str_lit("pack://walls/stone_end.png"), 64, 64);
    wl.style.end_cap.enabled = true;
    wl.style.light.height = map_wall_height_layer;
    wl.style.light.mode = map_wall_light_translucent;
    wl.style.light.tint = make_rgba(80, 140, 220, 255);
    wl.style.light.opacity = 0.45;
    map_id wid = map_add_wall(m, lyr_wall, &wl);

    locus_cleanup(map_portal_free) struct map_portal wptl = map_portal_default();
    strbuf_set_cstr(&wptl.name, "Stained Glass");
    map_asset_ref_set(&wptl.asset, str_lit("pack://portals/window.png"), 256, 64);
    wptl.host.id = wid;
    wptl.host.seg.ix = 0;
    wptl.host.seg.t = 0.5;
    wptl.host.offset = -0.05;
    wptl.cut.enabled = true;
    wptl.cut.scale = 1.1;
    wptl.light.state = map_portal_window;
    wptl.light.tint = make_rgba(120, 180, 255, 255);
    wptl.light.opacity = 0.6;
    map_id wpid = map_add_portal(m, lyr_wall, &wptl);

    // Freestanding portal on lyr_low (so lyr_low mixes path, object, freestanding portal, area_op!).
    locus_cleanup(map_portal_free) struct map_portal fptl = map_portal_default();
    strbuf_set_cstr(&fptl.name, "Trapdoor");
    map_asset_ref_set(&fptl.asset, str_lit("pack://portals/trap.png"), 128, 128);
    fptl.pos = make_pt(14.5, 6.25);
    fptl.angle = 0.5 * M_PI;
    fptl.scale = 1.2;
    fptl.flipped = true;
    fptl.light.state = map_portal_open;
    map_id fpid = map_add_portal(m, lyr_low, &fptl);

    // Object & Text with Ryū exact double precision.
    locus_cleanup(map_object_free) struct map_object obj = map_object_default();
    strbuf_set_cstr(&obj.name, "Anvil");
    map_asset_ref_set(&obj.asset, str_lit("fs:props/anvil with space.png"), 128, 128);
    obj.pos = make_pt(-123.45678901234567, DBL_MIN);
    obj.angle = 1e-12;
    obj.scale = 1.75;
    obj.flip.x = true;
    obj.tint = make_rgba(240, 235, 230, 255);
    obj.custom_color = make_rgba(200, 40, 30, 255);
    map_id oid = map_add_object(m, lyr_low, &obj);

    locus_cleanup(map_text_free) struct map_text txt = map_text_default();
    strbuf_set_cstr(&txt.text, "Hall of \"Echoes\"\nSublevel");
    txt.pos = make_pt(16.0, 9.0);
    txt.font.align = map_text_align_center;
    txt.box.enabled = true;
    map_id tid = map_add_text(m, lyr_low, &txt);

    // Point + Cone light.
    locus_cleanup(map_light_free) struct map_light lgt = map_light_default(map_light_cone);
    strbuf_set_cstr(&lgt.name, "Sconce");
    map_asset_ref_set(&lgt.cookie, str_lit("pack://cookies/bars.png"), 64, 64);
    lgt.pos = make_pt(5.5, 5.5);
    lgt.falloff = map_light_falloff_sharp;
    lgt.style_bands = 3U;
    lgt.angle = 1.25f;
    map_id lid = map_add_light(m, lvl0->id, &lgt);

    require(paid && wid && wpid && fpid && oid && tid && lid);

    // Nested groups.
    map_id g_in = map_add_group(m, lvl0->id, str_lit("Inner"), map_id_nil,
            (map_id[]) { oid, lid }, 2);
    map_id g_out = map_add_group(m, lvl0->id, str_lit("Outer"), map_id_nil,
            (map_id[]) { g_in, wid, wpid, paid, fpid, tid }, 6);
    require(g_in && g_out);

    // Multi-ring Area with ALL 4 area_op kinds (floor+border, wall, path, scatter) + area-op portal!
    locus_cleanup(map_area_free) struct map_area area = map_area_default();
    strbuf_set_cstr(&area.name, "Courtyard");
    area.roofed = true;
    area.origin = make_pt(20.0, 20.0);
    struct map_curve outer_r = {0}, hole_r = {0};
    expect(map_area_shape_rect(make_pt(18.0, 18.0), make_pt(28.0, 26.0), &outer_r));
    expect(map_area_shape_ellipse(make_pt(21.0, 20.0), make_pt(25.0, 24.0), &hole_r));
    uint32_t r_out = map_area_add_ring(&area, &outer_r);
    (void) map_area_add_ring(&area, &hole_r);
    map_curve_free(&outer_r);
    map_curve_free(&hole_r);

    struct map_area_op op_fl = map_area_op_default(map_area_op_floor);
    op_fl.layer_id = lyr_floor;
    map_asset_ref_set(&op_fl.floor.asset, str_lit("pack://floors/cobble.png"), 256, 256);
    map_asset_ref_set(&op_fl.floor.border.asset, str_lit("pack://paths/curb.png"), 256, 64);
    op_fl.floor.border.flip = true;
    op_fl.target.mode = map_area_target_pick;
    arr_push(&op_fl.target.ring_ids, r_out);
    arr_push(&area.ops, op_fl);

    struct map_area_op op_wl = map_area_op_default(map_area_op_wall);
    op_wl.layer_id = lyr_low;
    map_asset_ref_set(&op_wl.wall.asset, str_lit("pack://walls/hedge.png"), 256, 64);
    arr_push(&area.ops, op_wl);

    struct map_area_op op_pa = map_area_op_default(map_area_op_path);
    op_pa.layer_id = lyr_low;
    map_asset_ref_set(&op_pa.path.asset, str_lit("pack://paths/trim.png"), 256, 64);
    arr_push(&area.ops, op_pa);

    struct map_area_op op_sc = map_area_op_default(map_area_op_scatter);
    op_sc.layer_id = lyr_low;
    struct map_scatter_entry se = { .weight = 2.5 };
    map_asset_ref_set(&se.asset, str_lit("pack://objs/pebble.png"), 64, 64);
    arr_push(&op_sc.scatter.palette, se);
    op_sc.scatter.flip.h = true;
    op_sc.scatter.margin = 0.25;
    arr_push(&area.ops, op_sc);

    map_id aid = map_add_area(m, lvl0->id, &area);
    require(expect_ne(aid, map_id_nil));
    const struct map_area *stored_a = map_area_get_c(m, aid);
    map_id op_wl_id = stored_a->ops.v[1].id;
    map_id op_sc_id = stored_a->ops.v[3].id;

    // Area-op hosted portal!
    locus_cleanup(map_portal_free) struct map_portal aptl = map_portal_default();
    strbuf_set_cstr(&aptl.name, "Hedge Gate");
    map_asset_ref_set(&aptl.asset, str_lit("pack://portals/gate.png"), 256, 64);
    aptl.host.id = op_wl_id;
    aptl.host.ring = r_out;
    aptl.host.seg.ix = 1;
    aptl.host.seg.t = 0.5;
    map_id apid = map_add_portal(m, lyr_low, &aptl);
    require(expect_ne(apid, map_id_nil));

    // Reorder lyr_low items to create a custom Z-order mixing entities and area_ops!
    expect(map_layer_reorder_items(m, lyr_low, &op_sc_id, 1, map_zorder_back));
    expect(map_layer_reorder_items(m, lyr_low, &fpid, 1, map_zorder_front));

    // Add Level 2 and make it active!
    map_id lvl2 = map_add_level(m, str_lit("Upper Tower"), 1);
    require(expect_ne(lvl2, map_id_nil));
    expect(map_set_active_level(m, lvl2));

    // Also test a custom default_layers entry on the map.
    strbuf_set_cstr(&m->default_layers.v[0].name, "Custom Subfloor");
    require(map_validate(m));
    *out_map = m;
}


// -----------------------------------------------------------------------------
// mock resolver for portable embedded assets
// -----------------------------------------------------------------------------

struct io_locus_mock_res
{
    bool skip_cobble;
    bool bad_uri;
    bool bad_link;
};

static bool io_locus_mock_read_asset(
        void *ctx, struct str uri, struct io_embed_asset *out)
{
    const struct io_locus_mock_res *mr = ctx;
    if (mr->bad_uri && str_eq(uri, str_lit("pack://walls/stone.png"))) {
        strbuf_set_cstr(&out->uri, "pack://walls/bad\nuri.png");
        out->kind = io_embed_kind_wall;
        static const uint8_t data[] = { 1, 2, 3 };
        arr_append(&out->bytes, data, sizeof(data));
        return true;
    }
    if (mr->bad_link && str_eq(uri, str_lit("pack://walls/stone.png"))) {
        strbuf_set(&out->uri, uri);
        out->kind = io_embed_kind_wall;
        arr_push(&out->links, ((struct io_embed_link) {
            .kind = io_embed_link_wall_end,
            .target_uri = strbuf_from(str_lit("pack://walls/bad\tlink.png")),
        }));
        static const uint8_t data[] = { 1, 2, 3 };
        arr_append(&out->bytes, data, sizeof(data));
        return true;
    }
    if (str_eq(uri, str_lit("pack://walls/stone.png"))) {
        strbuf_set(&out->uri, uri);
        out->kind = io_embed_kind_wall;
        out->flags = io_embed_flag_colorable | io_embed_flag_from_pack;
        out->w = 256;
        out->h = 64;
        arr_push(&out->links, ((struct io_embed_link) {
            .kind = io_embed_link_wall_end,
            .target_uri = strbuf_from(str_lit("pack://walls/stone_cap_transitive.png")),
        }));
        static const uint8_t data[] = { 1, 2, 3, 4, 5 };
        arr_append(&out->bytes, data, sizeof(data));
        return true;
    }
    if (str_eq(uri, str_lit("pack://walls/stone_cap_transitive.png"))) {
        strbuf_set(&out->uri, uri);
        out->kind = io_embed_kind_wall;
        out->flags = io_embed_flag_wall_end;
        out->w = 64;
        out->h = 64;
        static const uint8_t data[] = { 9, 8, 7 };
        arr_append(&out->bytes, data, sizeof(data));
        return true;
    }
    if (!mr->skip_cobble && str_eq(uri, str_lit("pack://floors/cobble.png"))) {
        strbuf_set(&out->uri, uri);
        out->kind = io_embed_kind_floor;
        out->w = 256;
        out->h = 256;
        out->color_override.enabled = true;
        out->color_override.min_redness = 0.25f;
        out->color_override.red_tolerance = 0.1f;
        out->color_override.min_saturation = 0.15f;
        static const uint8_t data[] = { 42, 43, 44 };
        arr_append(&out->bytes, data, sizeof(data));
        return true;
    }
    return false;
}


// -----------------------------------------------------------------------------
// tests
// -----------------------------------------------------------------------------

static void t_locus_detect_ext(void)
{
    expect_eq(io_detect_ext(str_lit("dungeon.locus")), io_format_locus);
    expect_eq(io_detect_ext(str_lit("/tmp/Test.LOCUS")), io_format_locus);
    expect_eq(io_detect_ext(str_lit("a/b/tavern.dungeondraft_map")), io_format_dd_map);
    expect_eq(io_detect_ext(str_lit("TAVERN.Dungeondraft_Map")), io_format_dd_map);
    expect_eq(io_detect_ext(str_lit("crate.prefab")), io_format_prefab);
    expect_eq(io_detect_ext(str_lit("crate.PreFab")), io_format_prefab);
    expect_eq(io_detect_ext(str_lit("image.png")), io_format_nil);
    expect_eq(io_detect_ext(str_lit("noext")), io_format_nil);
    expect_eq(io_detect_ext(str_lit(".locus")), io_format_nil);
}

static void t_locus_roundtrip_and_grid_kinds(void)
{
    locus_cleanup(io_locus_test_cleanup_map) struct map *src = nullptr;
    io_locus_build_rich_map(&src);
    require_not_null(src);
    static const uint8_t thumb[] = { 'R', 'I', 'F', 'F', 10, 20, 30, 'W', 'E', 'B', 'P' };

    locus_cleanup(strbuf_free) struct strbuf text = {0};
    locus_cleanup(io_report_free) struct io_report rep = {0};
    expect(io_locus_save_mem(src, (struct io_locus_save_opts) {
        .portable = false,
        .thumb_webp = thumb,
        .thumb_len = sizeof(thumb),
    }, &text, &rep));
    expect_eq(io_report_warn_count(&rep), 0U);
    expect(strbuf_empty(&rep.err));

    // Probe checks header & stops BEFORE (levels ...).
    locus_cleanup(io_locus_meta_free) struct io_locus_meta meta = {0};
    locus_cleanup(arr_cleanup) u8_arr got_thumb = {0};
    expect(io_locus_probe_mem(str_lit("<rich>"), strbuf_str(&text), &meta, &got_thumb));
    expect_eq(meta.version, io_locus_version);
    expect_eq(meta.level_count, 2U);
    expect(str_eq(strbuf_str(&meta.name), str_lit("Crimson Keep")));
    expect(map_grid_eq(&meta.grid, &src->grid));
    expect(!meta.portable);
    expect(meta.has_thumb);
    require(expect_eq(got_thumb.len, sizeof(thumb)));
    expect_mem_eq(got_thumb.v, thumb, sizeof(thumb));

    // Verify probe stops at (levels ...) without parsing corrupted body inside levels.
    size_t lvl_pos = str_find(strbuf_str(&text), str_lit("(levels"));
    require(lvl_pos < text.len);
    locus_cleanup(strbuf_free) struct strbuf trunc_after_levels = {0};
    strbuf_set(&trunc_after_levels, str_head(strbuf_str(&text), lvl_pos + 7));
    strbuf_append_cstr(&trunc_after_levels, " ((broken syntax here");
    locus_cleanup(io_locus_meta_free) struct io_locus_meta probe2 = {0};
    expect(io_locus_probe_mem(
            str_lit("<probe_stop>"), strbuf_str(&trunc_after_levels), &probe2, nullptr));
    expect_eq(probe2.version, io_locus_version);

    // Full load & exact round-trip comparison.
    locus_cleanup(io_locus_load_out_free) struct io_locus_load_out loaded = {0};
    expect(io_locus_load_mem(str_lit("<rich>"), strbuf_str(&text), &loaded, &rep));
    require_not_null(loaded.map);
    expect(!loaded.had_embeds);
    expect_eq(loaded.embeds.len, 0UL);
    expect_eq(io_report_warn_count(&rep), 0U);
    io_locus_assert_map_eq(loaded.map, src);

    // Disk save/load/probe round-trip.
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
        test_tmp_dir_open("locus_map_XXXXXX");
    require(dir.ok);
    char mpath[PATH_MAX];
    test_join_path(mpath, sizeof(mpath), dir.path, "sub/keep.locus");
    expect(io_locus_save(make_str_cstr(mpath), src, (struct io_locus_save_opts) {
        .thumb_webp = thumb,
        .thumb_len = sizeof(thumb),
    }, &rep));

    locus_cleanup(io_locus_meta_free) struct io_locus_meta disk_meta = {0};
    expect(io_locus_probe(make_str_cstr(mpath), &disk_meta, nullptr));
    expect(disk_meta.has_thumb);
    expect_eq(disk_meta.level_count, 2U);

    locus_cleanup(io_locus_load_out_free) struct io_locus_load_out disk_out = {0};
    expect(io_locus_load(make_str_cstr(mpath), &disk_out, &rep));
    require_not_null(disk_out.map);
    io_locus_assert_map_eq(disk_out.map, src);

    // Verify all 3 grid kinds (square, hex_pointy, hex_flat) round-trip cleanly.
    static const enum map_grid_kind kinds[3] = {
        map_grid_square, map_grid_hex_pointy, map_grid_hex_flat,
    };
    for (size_t k = 0; k < 3; ++k) {
        struct map_grid g = map_grid_default();
        g.kind = kinds[k];
        locus_cleanup(io_locus_test_cleanup_map) struct map *gm = map_alloc((struct map_opts) {
            .name = str_lit("GridKind"),
            .grid = g,
        });
        locus_cleanup(strbuf_free) struct strbuf gtxt = {0};
        expect(io_locus_save_mem(gm, (struct io_locus_save_opts) {0}, &gtxt, nullptr));
        locus_cleanup(io_locus_load_out_free) struct io_locus_load_out gout = {0};
        expect(io_locus_load_mem(str_lit("<gk>"), strbuf_str(&gtxt), &gout, nullptr));
        expect(map_grid_eq(&gout.map->grid, &gm->grid));
    }
}

static void t_locus_portable_embeds_and_fallback(void)
{
    locus_cleanup(io_locus_test_cleanup_map) struct map *src = nullptr;
    io_locus_build_rich_map(&src);
    require_not_null(src);
    struct io_locus_mock_res mock = { .skip_cobble = false };
    struct io_asset_resolver res = {
        .ctx = &mock,
        .read_asset = io_locus_mock_read_asset,
    };

    locus_cleanup(strbuf_free) struct strbuf text = {0};
    locus_cleanup(io_report_free) struct io_report rep = {0};
    expect(io_locus_save_mem(src, (struct io_locus_save_opts) {
        .portable = true,
        .res = &res,
    }, &text, &rep));

    // Other asset URIs not in mock resolver produce missing_assets warnings without failing save.
    expect_gt(rep.missing_assets, 0U);
    expect_gt(io_report_warn_count(&rep), 0U);

    locus_cleanup(io_locus_load_out_free) struct io_locus_load_out loaded = {0};
    expect(io_locus_load_mem(str_lit("<portable>"), strbuf_str(&text), &loaded, &rep));
    expect(loaded.had_embeds);
    expect_eq(loaded.embeds.len, 3UL); // stone.png, cobble.png, + transitive stone_cap_transitive.png

    bool saw_transitive = false, saw_cobble = false;
    for (size_t i = 0; i < loaded.embeds.len; ++i) {
        const struct io_embed_asset *ea = &loaded.embeds.v[i];
        if (str_eq(strbuf_str(&ea->uri), str_lit("pack://walls/stone_cap_transitive.png"))) {
            saw_transitive = true;
            expect_eq(ea->bytes.len, 3UL);
        }
        if (str_eq(strbuf_str(&ea->uri), str_lit("pack://floors/cobble.png"))) {
            saw_cobble = true;
            expect(ea->color_override.enabled);
            expect_eq(ea->color_override.min_redness, 0.25f);
        }
    }
    expect(saw_transitive);
    expect(saw_cobble);

    // Re-save when resolver drops cobble.png: fallback retains cobble.png!
    mock.skip_cobble = true;
    locus_cleanup(strbuf_free) struct strbuf text2 = {0};
    expect(io_locus_save_mem(loaded.map, (struct io_locus_save_opts) {
        .portable = true,
        .res = &res,
        .fallback = &loaded.embeds,
    }, &text2, &rep));

    locus_cleanup(io_locus_load_out_free) struct io_locus_load_out loaded2 = {0};
    expect(io_locus_load_mem(str_lit("<fallback>"), strbuf_str(&text2), &loaded2, &rep));
    expect_eq(loaded2.embeds.len, 3UL);
}

static void t_locus_version_unknown_and_rejections(void)
{
    locus_cleanup(io_locus_test_cleanup_map) struct map *m = map_alloc((struct map_opts) {
        .name = str_lit("ForwardTest"),
    });
    require_not_null(m);
    locus_cleanup(strbuf_free) struct strbuf base = {0};
    expect(io_locus_save_mem(m, (struct io_locus_save_opts) {0}, &base, nullptr));

    // Unknown optional forms within version 1 are skipped + counted in skipped_forms.
    size_t levels_pos = str_find(strbuf_str(&base), str_lit("(levels"));
    require(levels_pos < base.len);
    locus_cleanup(strbuf_free) struct strbuf fwd = {0};
    strbuf_set(&fwd, str_head(strbuf_str(&base), levels_pos));
    strbuf_append_cstr(&fwd, "(future-guides (snap true)) ");
    strbuf_append(&fwd, str_drop_head(strbuf_str(&base), levels_pos));

    size_t lvl_name_pos = str_find(strbuf_str(&fwd), str_lit("(name \"Level 1\")"));
    require(lvl_name_pos < fwd.len);
    locus_cleanup(strbuf_free) struct strbuf fwd2 = {0};
    strbuf_set(&fwd2, str_head(strbuf_str(&fwd), lvl_name_pos));
    strbuf_append_cstr(&fwd2, "(future-brush (r8 %\"AAAA\")) ");
    strbuf_append(&fwd2, str_drop_head(strbuf_str(&fwd), lvl_name_pos));

    locus_cleanup(io_report_free) struct io_report rep = {0};
    locus_cleanup(io_locus_load_out_free) struct io_locus_load_out out = {0};
    expect(io_locus_load_mem(str_lit("<fwd>"), strbuf_str(&fwd2), &out, &rep));
    require_not_null(out.map);
    expect_eq(rep.skipped_forms, 2U);
    expect_eq(io_report_warn_count(&rep), 2U);

    // Rejections: version > 1, version 0, malformed forms, missing header fields.
    locus_cleanup(strbuf_free) struct strbuf v2_map = strbuf_clone(&base);
    size_t ver_pos = str_find(strbuf_str(&v2_map), str_lit("(version 1)"));
    require(ver_pos < v2_map.len);
    strbuf_replace(&v2_map, ver_pos, 11, str_lit("(version 2)"));
    expect(!io_locus_load_mem(str_lit("<v2>"), strbuf_str(&v2_map), &out, &rep));
    expect(out.map == nullptr);
    expect(str_contains(strbuf_str(&rep.err), str_lit("unsupported .locus version")));

    static const struct str bad_maps[] = {
        str_lit("(locus-map (version 2) (name \"x\") (grid (w 10) (h 10)) (levels))"),
        str_lit("(locus-map (version 0) (name \"x\") (grid (w 10) (h 10)) (levels))"),
        str_lit("(wrong-root (version 1))"),
        str_lit("(locus-map (version 1) (name \"x\") (levels))"),
        str_lit("(locus-map (version 1) (name \"x\") (grid (w 10) (h 10)) (levels))"),
        str_lit("(locus-map (version 1) (name \"x\") (grid (w 10) (h 10)) (levels (level (id 1) (name \"L\") (active-layer 2) (layers (layer (id 2) (name \"F\") (shadow-h -1.0) (slot 1) (visible true) (locked false) (printable true) (items))))))"),
        str_lit("(locus-map (version 1) (name \"x\") (grid (w 10) (h 10)) (levels (level (id 1) (name \"L\") (active-layer 2) (layers (layer (id 2) (name \"F\") (shadow-h 0) (slot 1) (visible true) (locked false) (printable true) (items (object 99)))))))"),
        str_lit("(locus-map (version 1) (name \"x\") (grid (w 10) (h 10)) (levels (level (id 1) (name \"L\") (active-layer 2) (layers (layer (id 2) (name \"F\") (shadow-h 0) (slot 1) (visible true) (locked false) (printable true) (items)))))) (trailing)"),
        // Duplicate non-zero slot in (default-layers ...)
        str_lit("(locus-map (version 1) (name \"x\") (grid (w 10) (h 10)) (default-layers (layer (name \"A\") (shadow-h 0) (slot 2)) (layer (name \"B\") (shadow-h 1) (slot 2))) (levels (level (id 1) (name \"L\") (active-layer 2) (layers (layer (id 2) (name \"F\") (shadow-h 0) (slot 1) (visible true) (locked false) (printable true) (items))))))"),
        // Cyclic self-referencing group with duplicate members
        str_lit("(locus-map (version 1) (name \"x\") (grid (w 10) (h 10)) (levels (level (id 1) (name \"L\") (active-layer 2) (layers (layer (id 2) (name \"F\") (shadow-h 0) (slot 1) (visible true) (locked false) (printable true) (items))) (groups (group (id 10) (name \"G\") (members (group 10) (group 10) (group 10) (group 10)))))))"),
        // Zero-byte embedded asset
        str_lit("(locus-map (version 1) (name \"x\") (grid (w 10) (h 10)) (levels (level (id 1) (name \"L\") (active-layer 2) (layers (layer (id 2) (name \"F\") (shadow-h 0) (slot 1) (visible true) (locked false) (printable true) (items)))) (embedded-assets (asset (uri $\"pack://empty.png\") (kind object) (flags 0) (w 16) (h 16) (data %\"\"))))"),
    };
    for (size_t i = 0; i < array_len(bad_maps); ++i) {
        expect(!io_locus_load_mem(str_lit("<bad>"), bad_maps[i], &out, &rep));
        expect(out.map == nullptr);
        expect(!strbuf_empty(&rep.err));
    }

    // Duplicate (style ...) forms on path/wall must not leak prior asset URIs.
    static const char dup_style_map[] =
        "(locus-map (version 1) (name \"DupStyle\") (next-id-seq 20) (active-level 1)\n"
        "  (grid (w 10) (h 10))\n"
        "  (levels (level (id 1) (name \"L\") (active-layer 2)\n"
        "    (layers (layer (id 2) (name \"F\") (shadow-h 0) (slot 1) (visible true) (locked false) (printable true)\n"
        "      (items (path 3) (wall 4))))\n"
        "    (paths (path (id 3) (layer 2) (group 0)\n"
        "      (curve (closed false) (catmull false) (pts (pt 1 1 0 false) (pt 4 1 0 false)) (segs (seg line) (seg line)))\n"
        "      (style (asset $\"pack://first/p.png\" 64 64) (scale 1))\n"
        "      (style (asset $\"pack://second/p.png\" 64 64) (scale 2))))\n"
        "    (walls (wall (id 4) (layer 2) (group 0)\n"
        "      (curve (closed false) (catmull false) (pts (pt 1 2 0 false) (pt 4 2 0 false)) (segs (seg line) (seg line)))\n"
        "      (style (asset $\"pack://first/w.png\" 64 64) (end-cap (asset $\"pack://first/cap.png\" 32 32) (enabled true)))\n"
        "      (style (asset $\"pack://second/w.png\" 64 64) (end-cap (asset $\"pack://second/cap.png\" 32 32) (enabled false))))))))";
    expect(io_locus_load_mem(str_lit("<dupstyle>"), make_str_cstr(dup_style_map), &out, &rep));
    require_not_null(out.map);
    expect_str_eq(strbuf_cstr(&out.map->levels.v[0].paths.v[0].style.asset.uri), "pack://second/p.png");
    expect_str_eq(strbuf_cstr(&out.map->levels.v[0].walls.v[0].style.asset.uri), "pack://second/w.png");
    expect_str_eq(strbuf_cstr(&out.map->levels.v[0].walls.v[0].style.end_cap.asset.uri), "pack://second/cap.png");
    io_locus_load_out_free(&out);

    // Asset URIs or resolver-returned ea->uri / lk->target_uri with control chars (< 0x20) fail cleanly.
    locus_cleanup(io_locus_test_cleanup_map) struct map *bad_uri_map =
        map_alloc((struct map_opts) { .name = str_lit("BadURI") });
    require_not_null(bad_uri_map);
    struct map_level *bu_lvl = map_active_level(bad_uri_map);
    locus_cleanup(map_object_free) struct map_object bu_obj = map_object_default();
    bu_obj.pos = make_pt(2.0, 2.0);
    map_asset_ref_set(&bu_obj.asset, str_lit("pack://objs/bad\nname.png"), 64, 64);
    expect_ne(map_add_object(bad_uri_map, bu_lvl->active_layer, &bu_obj), map_id_nil);

    locus_cleanup(strbuf_free) struct strbuf bad_out = {0};
    expect(!io_locus_save_mem(bad_uri_map, (struct io_locus_save_opts) {0}, &bad_out, &rep));
    expect(!strbuf_empty(&rep.err));

    // Same for resolver-returned ea->uri and lk->target_uri in portable save.
    locus_cleanup(io_locus_test_cleanup_map) struct map *port_map =
        map_alloc((struct map_opts) { .name = str_lit("BadResURI") });
    require_not_null(port_map);
    struct map_level *pm_lvl = map_active_level(port_map);
    locus_cleanup(map_wall_free) struct map_wall pm_wall = map_wall_default();
    map_curve_push(&pm_wall.curve, make_pt(1.0, 1.0));
    map_curve_push(&pm_wall.curve, make_pt(4.0, 1.0));
    map_asset_ref_set(&pm_wall.style.asset, str_lit("pack://walls/stone.png"), 256, 64);
    expect_ne(map_add_wall(port_map, pm_lvl->active_layer, &pm_wall), map_id_nil);

    struct io_locus_mock_res mock_bad_uri = { .bad_uri = true };
    struct io_asset_resolver res_bad_uri = { .ctx = &mock_bad_uri, .read_asset = io_locus_mock_read_asset };
    expect(!io_locus_save_mem(port_map, (struct io_locus_save_opts) {
        .portable = true, .res = &res_bad_uri,
    }, &bad_out, &rep));
    expect(!strbuf_empty(&rep.err));

    struct io_locus_mock_res mock_bad_link = { .bad_link = true };
    struct io_asset_resolver res_bad_link = { .ctx = &mock_bad_link, .read_asset = io_locus_mock_read_asset };
    expect(!io_locus_save_mem(port_map, (struct io_locus_save_opts) {
        .portable = true, .res = &res_bad_link,
    }, &bad_out, &rep));
    expect(!strbuf_empty(&rep.err));
}


// -----------------------------------------------------------------------------
// fuzz: io_locus_fuzz
// -----------------------------------------------------------------------------

static void io_locus_fuzz_one_raw(struct str src)
{
    locus_cleanup(io_locus_load_out_free) struct io_locus_load_out out = {0};
    locus_cleanup(io_locus_meta_free) struct io_locus_meta meta = {0};
    locus_cleanup(arr_cleanup) u8_arr thumb = {0};
    locus_cleanup(io_report_free) struct io_report rep = {0};

    if (io_locus_load_mem(str_lit("<fuzz>"), src, &out, &rep)) {
        expect(map_validate(out.map));
        locus_cleanup(strbuf_free) struct strbuf re = {0};
        expect(io_locus_save_mem(out.map, (struct io_locus_save_opts) {
            .portable = out.had_embeds,
            .fallback = &out.embeds,
        }, &re, &rep));
    }
    (void) io_locus_probe_mem(str_lit("<fuzz>"), src, &meta, &thumb);
}

static void t_io_locus_fuzz(void)
{
    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(32);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        const uint8_t *in = nullptr;
        size_t len = 0;
        if (test_fuzz_input(&fz, &in, &len)) {
            io_locus_fuzz_one_raw(make_str((const char *) in, len));
            continue;
        }

        locus_cleanup(io_locus_test_cleanup_map) struct map *m = map_alloc((struct map_opts) {0});
        require_not_null(m);
        struct map_level *lvl = map_active_level(m);
        map_id lyr = lvl->layers.v[test_fuzz_index(&fz, lvl->layers.len)].id;

        size_t n = test_fuzz_range(&fz, 0, 3);
        for (size_t i = 0; i < n; ++i) {
            locus_cleanup(map_object_free) struct map_object o = map_object_default();
            map_asset_ref_set(&o.asset, str_lit("p://x.png"), 64, 64);
            o.pos = make_pt(test_fuzz_f64(&fz, -5, 5), test_fuzz_f64(&fz, -5, 5));
            o.scale = test_fuzz_f64(&fz, 0.5, 2.0);
            expect_ne(map_add_object(m, lyr, &o), map_id_nil);
        }
        if (test_fuzz_bool(&fz)) {
            locus_cleanup(map_light_free) struct map_light l = map_light_default(map_light_point);
            l.pos = make_pt(test_fuzz_f64(&fz, -5, 5), test_fuzz_f64(&fz, -5, 5));
            expect_ne(map_add_light(m, lvl->id, &l), map_id_nil);
        }

        uint8_t thumb[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
        locus_cleanup(strbuf_free) struct strbuf saved = {0};
        locus_cleanup(io_report_free) struct io_report rep = {0};
        expect(io_locus_save_mem(m, (struct io_locus_save_opts) {
            .thumb_webp = thumb,
            .thumb_len = sizeof(thumb),
        }, &saved, &rep));

        if (test_fuzz_chance(&fz, 1, 4)) {
            size_t cut = test_fuzz_index(&fz, saved.len);
            saved.str[cut] = (char) test_fuzz_range(&fz, 1, 127);
            io_locus_fuzz_one_raw(strbuf_str(&saved));
            continue;
        }

        locus_cleanup(io_locus_load_out_free) struct io_locus_load_out loaded = {0};
        expect(io_locus_load_mem(str_lit("<fz>"), strbuf_str(&saved), &loaded, &rep));
        io_locus_assert_map_eq(loaded.map, m);

        char err[128] = {0};
        expect_eq(test_stderr_read(err, sizeof(err)), 0U);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case locus_tests[] = {
    test_case(locus_detect_ext),
    test_case(locus_roundtrip_and_grid_kinds),
    test_case(locus_portable_embeds_and_fallback),
    test_case(locus_version_unknown_and_rejections),
    test_fuzz_case(io_locus_fuzz),
};
