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

    require(expect_eq(a->brushes.len, b->brushes.len));
    for (size_t i = 0; i < a->brushes.len; ++i) {
        expect_eq(a->brushes.v[i].id, b->brushes.v[i].id);
        expect_eq(a->brushes.v[i].layer_id, b->brushes.v[i].layer_id);
        expect(map_brush_eq(&a->brushes.v[i], &b->brushes.v[i]));
    }
}

static void io_locus_assert_map_eq(const struct map *a, const struct map *b)
{
    expect(str_eq(strbuf_str(&a->name), strbuf_str(&b->name)));
    expect(map_grid_eq(&a->grid, &b->grid));
    expect(map_palette_eq(&a->palette, &b->palette));
    expect_eq(a->active_level, b->active_level);
    expect_eq(a->next_id_seq, b->next_id_seq);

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
    pa.style.join = path_join_miter;
    pa.style.tint = make_rgba(10, 20, 30, 200);
    pa.style.ends.start = (struct path_end_opts) {
        .style = path_end_fade, .mode = path_taper_len, .len = 0.75,
    };
    pa.style.ends.end = (struct path_end_opts) {
        .style = path_end_triangle, .mode = path_taper_last_seg, .len = 0.0,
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

    // Customize map color palette for round-trip persistence.
    strbuf_set_cstr(&m->palette.name, "Crimson Swatches");
    arr_clear(&m->palette.colors);
    arr_push(&m->palette.colors, make_rgba(0xC0, 0x30, 0x20, 0xFF));
    arr_push(&m->palette.colors, make_rgba(0x40, 0x80, 0xB0, 0xC0));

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
        arr_push(&out->links, ((struct io_embed_link) {
            .kind = io_embed_link_wall_end,
            .target_uri = strbuf_from(str_lit("pack://walls/stone_cap_transitive.png")),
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
    expect(!str_contains(strbuf_str(&text), str_lit("(default-layers")));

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

    // Verify all 3 grid kinds (square, hex_pointy, hex_flat) round-trip cleanly
    // and inactive/empty boilerplate is omitted from saved output.
    static const enum map_grid_kind kinds[3] = {
        map_grid_square, map_grid_hex_pointy, map_grid_hex_flat,
    };
    for (size_t k = 0; k < array_len(kinds); ++k) {
        struct map_grid g = map_grid_default();
        g.kind = kinds[k];
        if (g.kind == map_grid_square) g.snap.div = map_snap_quarter;
        locus_cleanup(io_locus_test_cleanup_map) struct map *gm = map_alloc((struct map_opts) {
            .name = str_lit("GridKind"),
            .grid = g,
        });
        struct map_level *gl = map_active_level(gm);
        map_id glyr = gl->layers.v[0].id;
        struct map_light_env genv = gl->lighting;
        genv.ambient.out.enabled = false;
        genv.sun.enabled = false;
        genv.ao.enabled = false;
        genv.grade.bands = 0;
        expect(map_level_set_lighting(gm, gl->id, &genv));

        locus_cleanup(map_path_free) struct map_path rp = map_path_default();
        map_curve_push(&rp.curve, make_pt(1.0, 1.0));
        map_curve_push(&rp.curve, make_pt(4.0, 1.0));
        expect_ne(map_add_path(gm, glyr, &rp), map_id_nil);

        locus_cleanup(map_text_free) struct map_text nt = map_text_default();
        strbuf_set_cstr(&nt.text, "Plain");
        nt.pos = make_pt(2.0, 2.0);
        nt.halo.enabled = false;
        nt.box.enabled = false;
        expect_ne(map_add_text(gm, glyr, &nt), map_id_nil);

        locus_cleanup(map_light_free) struct map_light nl = map_light_default(map_light_point);
        nl.pos = make_pt(3.0, 3.0);
        expect_ne(map_add_light(gm, gl->id, &nl), map_id_nil);

        locus_cleanup(map_portal_free) struct map_portal np = map_portal_default();
        np.pos = make_pt(5.0, 5.0);
        np.cut.enabled = false;
        np.light.state = map_portal_open;
        expect_ne(map_add_portal(gm, glyr, &np), map_id_nil);

        locus_cleanup(strbuf_free) struct strbuf gtxt = {0};
        expect(io_locus_save_mem(gm, (struct io_locus_save_opts) {0}, &gtxt, nullptr));
        struct str gs = strbuf_str(&gtxt);
        expect(!str_contains(gs, str_lit("(miter-limit")));
        expect(!str_contains(gs, str_lit("(start ")));
        expect(!str_contains(gs, str_lit("(end ")));
        expect(!str_contains(gs, str_lit("(segs")));
        expect(!str_contains(gs, str_lit("(group ")));
        expect(!str_contains(gs, str_lit("(name \"\"")));
        expect(!str_contains(gs, str_lit("(halo")));
        expect(!str_contains(gs, str_lit("(box")));
        expect(!str_contains(gs, str_lit("(cone")));
        expect(!str_contains(gs, str_lit("(cookie")));
        expect(!str_contains(gs, str_lit("(host")));
        expect(!str_contains(gs, str_lit("(cut")));
        expect(!str_contains(gs, str_lit("(sun")));
        expect(!str_contains(gs, str_lit("(ao")));
        expect(!str_contains(gs, str_lit("(band-soft")));
        expect(!str_contains(gs, str_lit("(walls")));
        expect(!str_contains(gs, str_lit("(objects")));
        if (g.kind == map_grid_square) expect(!str_contains(gs, str_lit("(hex ")));
        else expect(!str_contains(gs, str_lit("(div ")));

        locus_cleanup(io_locus_load_out_free) struct io_locus_load_out gout = {0};
        expect(io_locus_load_mem(str_lit("<gk>"), gs, &gout, nullptr));
        io_locus_assert_map_eq(gout.map, gm);
    }

    // Legacy verbose forms with explicit disabled/unused fields still load with zero warnings.
    static const char legacy_verbose[] =
        "(locus-map (version 1) (name \"LegacyVerbose\") (next-id-seq 20) (active-level 1)\n"
        "  (grid (kind square) (snap (div 1) (hex 7)) (w 10) (h 10))\n"
        "  (levels (level (id 1) (name \"L\") (active-layer 2)\n"
        "    (lighting (ambient (out (enabled false) (color #FFFFFFFF) (intensity 0.5)) (in (enabled true) (color #202020FF) (intensity 0.3)))"
        "      (sun (enabled false) (color #FFFFFFFF) (intensity 1.0) (indoor 0.5) (azimuth 0.5) (elevation 0.8) (softness 0.1))"
        "      (ao (enabled false) (radius 0.5) (strength 0.3)))\n"
        "    (layers (layer (id 2) (name \"F\") (shadow-h 0) (slot 1) (visible true) (locked false) (printable true)\n"
        "      (items (path 3) (portal 4) (text 5))))\n"
        "    (paths (path (id 3) (layer 2) (group 0) (name \"\")\n"
        "      (curve (closed false) (catmull false) (pts (pt 1 1 0 false) (pt 4 1 0 false)) (segs (seg line) (seg line)))\n"
        "      (style (asset $\"\" 0 0) (scale 1) (miter-limit 4) (flip false) (join round) (tint #FFFFFFFF) (start none len 0) (end triangle last-seg 1.0))))\n"
        "    (portals (portal (id 4) (layer 2) (group 0) (host none) (name \"\") (asset $\"\" 0 0) (ring 0) (seg 0 0) (offset 0) (pos 3 3) (angle 0) (scale 1) (flipped false) (cut false 1.0) (light open #FFFFFFFF 0.35)))\n"
        "    (texts (text (id 5) (layer 2) (group 0) (body \"Hi\") (family \"IBM Plex Sans\") (style \"Regular\") (size 0.5) (align left) (pos 2 2) (angle 0) (color #FFFFFFFF)\n"
        "      (halo (enabled false) (color #000000FF) (width 0.1)) (box (enabled false) (fill #000000FF) (border #000000FF) (border-w 0.05) (padding 0.2) (radius 0.1)))))))";
    locus_cleanup(io_locus_load_out_free) struct io_locus_load_out lv_out = {0};
    expect(io_locus_load_mem(str_lit("<lv>"), make_str_cstr(legacy_verbose), &lv_out, &rep));
    require_not_null(lv_out.map);
    expect_eq(io_report_warn_count(&rep), 0U);
    const struct map_level *lvl_lv = &lv_out.map->levels.v[0];
    expect(!lvl_lv->lighting.ambient.out.enabled);
    expect(lvl_lv->lighting.ambient.in.enabled);
    expect(!lvl_lv->lighting.sun.enabled);
    expect(!lvl_lv->lighting.ao.enabled);
    expect(!lvl_lv->portals.v[0].cut.enabled);
    expect_eq(lvl_lv->portals.v[0].light.state, map_portal_open);
    expect(!lvl_lv->texts.v[0].halo.enabled);
    expect(!lvl_lv->texts.v[0].box.enabled);
    expect_eq(lvl_lv->paths.v[0].style.ends.end.mode, path_taper_last_seg);
    expect_eq(lvl_lv->paths.v[0].style.ends.end.len, 1.0);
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

    // Legacy (default-layers ...) form is silently ignored with zero warnings.
    locus_cleanup(strbuf_free) struct strbuf legacy = {0};
    strbuf_set(&legacy, str_head(strbuf_str(&base), levels_pos));
    strbuf_append_cstr(&legacy, "(default-layers (layer (name \"Legacy\") (shadow-h 0) (slot 1))) ");
    strbuf_append(&legacy, str_drop_head(strbuf_str(&base), levels_pos));
    expect(io_locus_load_mem(str_lit("<legacy>"), strbuf_str(&legacy), &out, &rep));
    require_not_null(out.map);
    expect_eq(rep.skipped_forms, 0U);
    expect_eq(io_report_warn_count(&rep), 0U);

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
        // Cyclic self-referencing group with duplicate members
        str_lit("(locus-map (version 1) (name \"x\") (grid (w 10) (h 10)) (levels (level (id 1) (name \"L\") (active-layer 2) (layers (layer (id 2) (name \"F\") (shadow-h 0) (slot 1) (visible true) (locked false) (printable true) (items))) (groups (group (id 10) (name \"G\") (members (group 10) (group 10) (group 10) (group 10)))))))"),
        // Zero-byte embedded asset
        str_lit("(locus-map (version 1) (name \"x\") (grid (w 10) (h 10)) (levels (level (id 1) (name \"L\") (active-layer 2) (layers (layer (id 2) (name \"F\") (shadow-h 0) (slot 1) (visible true) (locked false) (printable true) (items)))) (embedded-assets (asset (uri $\"pack://empty.png\") (kind object) (flags 0) (w 16) (h 16) (data %\"\"))))"),
        // Duplicate top-level (levels ...)
        str_lit("(locus-map (version 1) (name \"x\") (grid (w 10) (h 10)) (levels (level (id 1) (name \"L\") (active-layer 2) (layers (layer (id 2) (name \"F\") (shadow-h 0) (slot 1) (visible true) (locked false) (printable true) (items))))) (levels))"),
        // Duplicate top-level (embedded-assets ...)
        str_lit("(locus-map (version 1) (name \"x\") (grid (w 10) (h 10)) (levels (level (id 1) (name \"L\") (active-layer 2) (layers (layer (id 2) (name \"F\") (shadow-h 0) (slot 1) (visible true) (locked false) (printable true) (items))))) (embedded-assets) (embedded-assets))"),
        // Duplicate (layers ...) inside level
        str_lit("(locus-map (version 1) (name \"x\") (grid (w 10) (h 10)) (levels (level (id 1) (name \"L\") (active-layer 2) (layers (layer (id 2) (name \"F\") (shadow-h 0) (slot 1) (visible true) (locked false) (printable true) (items))) (layers))))"),
        // Duplicate (paths ...) inside level
        str_lit("(locus-map (version 1) (name \"x\") (grid (w 10) (h 10)) (levels (level (id 1) (name \"L\") (active-layer 2) (layers (layer (id 2) (name \"F\") (shadow-h 0) (slot 1) (visible true) (locked false) (printable true) (items))) (paths) (paths))))"),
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

    // Duplicate (curve ...) inside (path ...) resets instead of concatenating points/closed flag.
    static const char dup_curve_map[] =
        "(locus-map (version 1) (name \"DupCurve\") (next-id-seq 10) (active-level 1)\n"
        "  (grid (w 10) (h 10))\n"
        "  (levels (level (id 1) (name \"L\") (active-layer 2)\n"
        "    (layers (layer (id 2) (name \"F\") (shadow-h 0) (slot 1) (visible true) (locked false) (printable true)\n"
        "      (items (path 3))))\n"
        "    (paths (path (id 3) (layer 2) (group 0)\n"
        "      (curve (closed true) (catmull true) (pts (pt 0 0 0 false) (pt 5 0 0 false) (pt 5 5 0 false)) (segs (seg line) (seg line) (seg line)))\n"
        "      (curve (closed false) (catmull false) (pts (pt 1 2 0 false) (pt 4 2 0 false)) (segs (seg line) (seg line))))))))";
    expect(io_locus_load_mem(str_lit("<dupcurve>"), make_str_cstr(dup_curve_map), &out, &rep));
    require_not_null(out.map);
    require(expect_eq(out.map->levels.v[0].paths.len, 1U));
    const struct map_curve *dc = &out.map->levels.v[0].paths.v[0].curve;
    expect(!dc->closed);
    expect(!dc->catmull_rom);
    require(expect_eq(dc->pts.len, 2U));
    expect_near(dc->pts.v[0].pos.x, 1.0, 1e-9);
    expect_near(dc->pts.v[0].pos.y, 2.0, 1e-9);
    expect_near(dc->pts.v[1].pos.x, 4.0, 1e-9);
    expect_near(dc->pts.v[1].pos.y, 2.0, 1e-9);
    io_locus_load_out_free(&out);

    // Duplicate collections/sub-forms reset instead of concatenating or keeping stale fields.
    static const char dup_reset_map[] =
        "(locus-map (version 1) (name \"DupReset\") (next-id-seq 20) (active-level 1)\n"
        "  (grid (w 10) (h 10))\n"
        "  (levels (level (id 1) (name \"L\") (active-layer 2)\n"
        "    (layers (layer (id 2) (name \"F\") (shadow-h 0) (slot 1) (visible true) (locked false) (printable true)\n"
        "      (items (path 3) (wall 4))\n"
        "      (items (path 3) (wall 4) (portal 5) (text 6) (area-op 8 0))))\n"
        "    (paths (path (id 3) (layer 2) (group 7)\n"
        "      (curve (closed false) (catmull false) (pts (pt 1 1 0 false) (pt 4 1 0 false)) (segs (seg line) (seg line)))))\n"
        "    (walls (wall (id 4) (layer 2) (group 0)\n"
        "      (curve (closed false) (catmull false) (pts (pt 1 2 0 false) (pt 4 2 0 false)) (segs (seg line) (seg line)))\n"
        "      (style (asset $\"pack://w.png\" 64 64)\n"
        "        (end-cap (asset $\"pack://first/cap.png\" 32 32) (enabled true))\n"
        "        (end-cap (enabled false)))))\n"
        "    (portals (portal (id 5) (layer 2) (group 0) (host none) (pos 3 3)\n"
        "      (light window #112233FF 0.9)\n"
        "      (light open)))\n"
        "    (texts (text (id 6) (layer 2) (group 0) (body \"Hi\") (pos 2 2)\n"
        "      (halo (color #FF0000FF) (width 0.5)) (halo (enabled false))\n"
        "      (box (fill #FF0000FF) (border #00FF00FF) (border-w 0.2) (padding 0.8) (radius 0.4)) (box (enabled false))))\n"
        "    (groups (group (id 7) (name \"G\")\n"
        "      (members (path 3) (wall 4))\n"
        "      (members (path 3))))\n"
        "    (areas (area (id 8) (name \"A\") (next-ring-id 2) (roofed false) (origin 0 0)\n"
        "      (rings (ring (id 1) (curve (closed true) (catmull false) (pts (pt 0 0 0 false) (pt 4 0 0 false) (pt 0 4 0 false)) (segs (seg line) (seg line) (seg line)))))\n"
        "      (ops (op (id 9) (kind floor) (layer 2) (target all)\n"
        "        (border (asset $\"pack://first/b.png\" 32 32) (enabled true) (flip true) (scale 2.5))\n"
        "        (border (enabled false))))))))\n"
        "  (embedded-assets (asset (uri $\"pack://w.png\") (kind wall) (flags 0) (w 64) (h 64)\n"
        "    (links (wall_end $\"pack://first/cap.png\"))\n"
        "    (links (wall_end $\"pack://second/cap.png\"))\n"
        "    (data %\"AQID\"))))";
    expect(io_locus_load_mem(str_lit("<dupreset>"), make_str_cstr(dup_reset_map), &out, &rep));
    require_not_null(out.map);
    const struct map_level *rl = &out.map->levels.v[0];
    expect_eq(rl->layers.v[0].items.len, 5U);
    expect(!rl->walls.v[0].style.end_cap.enabled);
    expect(strbuf_empty(&rl->walls.v[0].style.end_cap.asset.uri));
    expect_eq(rl->portals.v[0].light.state, map_portal_open);
    expect(rgba_eq(rl->portals.v[0].light.tint, rgba_white()));
    expect_near(rl->portals.v[0].light.opacity, 0.35, 1e-9);
    expect(!rl->texts.v[0].halo.enabled);
    expect(rgba_eq(rl->texts.v[0].halo.color, make_rgba(16, 16, 18, 230)));
    expect_near(rl->texts.v[0].halo.width, 0.12, 1e-9);
    expect(!rl->texts.v[0].box.enabled);
    expect(rgba_eq(rl->texts.v[0].box.fill, make_rgba(22, 23, 26, 210)));
    expect(rgba_eq(rl->texts.v[0].box.border, make_rgba(180, 174, 162, 180)));
    expect_near(rl->texts.v[0].box.border_w, 0.05, 1e-9);
    expect_near(rl->texts.v[0].box.padding, 0.25, 1e-9);
    expect_near(rl->texts.v[0].box.radius, 0.12, 1e-9);
    require(expect_eq(rl->groups.v[0].members.len, 1U));
    expect_eq(rl->groups.v[0].members.v[0], make_map_id(map_kind_path, 3));
    expect(!rl->areas.v[0].ops.v[0].floor.border.enabled);
    expect(!rl->areas.v[0].ops.v[0].floor.border.flip);
    expect_near(rl->areas.v[0].ops.v[0].floor.border.scale, 1.0, 1e-9);
    expect(strbuf_empty(&rl->areas.v[0].ops.v[0].floor.border.asset.uri));
    require(expect_eq(out.embeds.len, 1U));
    require(expect_eq(out.embeds.v[0].links.len, 1U));
    expect_str_eq(strbuf_cstr(&out.embeds.v[0].links.v[0].target_uri), "pack://second/cap.png");
    io_locus_load_out_free(&out);

    // Probe succeeds when (levels ...) appears before (version 1) and (grid ...).
    static const char reordered_probe[] =
        "(locus-map (name \"Reordered\")\n"
        "  (levels (level (id 1) (name \"L\") (active-layer 2)\n"
        "    (layers (layer (id 2) (name \"F\") (shadow-h 0) (slot 1) (visible true) (locked false) (printable true) (items)))))\n"
        "  (version 1) (level-count 1) (grid (w 12) (h 8)))";
    locus_cleanup(io_locus_meta_free) struct io_locus_meta rmeta = {0};
    expect(io_locus_probe_mem(str_lit("<reordered>"), make_str_cstr(reordered_probe), &rmeta, nullptr));
    expect_eq(rmeta.version, io_locus_version);
    expect_eq(rmeta.level_count, 1U);
    expect_str_eq(strbuf_cstr(&rmeta.name), "Reordered");
    expect_eq(rmeta.grid.w, 12U);
    expect_eq(rmeta.grid.h, 8U);

    // Asset URIs or resolver-returned ea->uri / lk->target_uri with control chars (< 0x20) fail cleanly.
    locus_cleanup(io_locus_test_cleanup_map) struct map *bad_uri_map =
        map_alloc((struct map_opts) { .name = str_lit("BadURI") });
    require_not_null(bad_uri_map);
    struct map_level *bu_lvl = map_active_level(bad_uri_map);
    locus_cleanup(map_object_free) struct map_object bu_obj = map_object_default();
    bu_obj.pos = make_pt(2.0, 2.0);
    map_asset_ref_set(&bu_obj.asset, str_lit("pack://objs/bad\nname.png"), 64, 64);
    expect_eq(map_add_object(bad_uri_map, bu_lvl->active_layer, &bu_obj), map_id_nil);
    map_asset_ref_set(&bu_obj.asset, str_lit("pack://objs/good.png"), 64, 64);
    map_id bu_id = map_add_object(bad_uri_map, bu_lvl->active_layer, &bu_obj);
    require(expect_ne(bu_id, map_id_nil));
    struct map_object *bu_mut = map_object_get(bad_uri_map, bu_id);
    require_not_null(bu_mut);
    map_asset_ref_set(&bu_mut->asset, str_lit("pack://objs/bad\nname.png"), 64, 64);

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

    // Invalid companion link target URI (< 0x20) is dropped without aborting portable save.
    struct io_locus_mock_res mock_bad_link = { .bad_link = true };
    struct io_asset_resolver res_bad_link = { .ctx = &mock_bad_link, .read_asset = io_locus_mock_read_asset };
    locus_cleanup(strbuf_free) struct strbuf port_ok = {0};
    expect(io_locus_save_mem(port_map, (struct io_locus_save_opts) {
        .portable = true, .res = &res_bad_link,
    }, &port_ok, &rep));
    expect_str_eq(strbuf_cstr(&rep.err), "");

    locus_cleanup(io_locus_load_out_free) struct io_locus_load_out port_loaded = {0};
    expect(io_locus_load_mem(str_lit("<bad_link_dropped>"), strbuf_str(&port_ok), &port_loaded, &rep));
    require(expect_eq(port_loaded.embeds.len, 2U));
    const struct io_embed_asset *stone_ea = nullptr;
    for (size_t i = 0; i < port_loaded.embeds.len; ++i) {
        if (str_eq(strbuf_str(&port_loaded.embeds.v[i].uri), str_lit("pack://walls/stone.png"))) {
            stone_ea = &port_loaded.embeds.v[i];
            break;
        }
    }
    require_not_null(stone_ea);
    require(expect_eq(stone_ea->links.len, 1U));
    expect_str_eq(strbuf_cstr(&stone_ea->links.v[0].target_uri), "pack://walls/stone_cap_transitive.png");
}


static void t_locus_export_prefs(void)
{
    locus_cleanup(io_locus_test_cleanup_map) struct map *m =
        map_alloc((struct map_opts) { .name = str_lit("ExportPrefs") });
    require_not_null(m);

    locus_cleanup(strbuf_free) struct strbuf text = {0};
    locus_cleanup(io_locus_load_out_free) struct io_locus_load_out loaded = {0};
    locus_cleanup(io_report_free) struct io_report rep = {0};

    // 1. Omitted when export_cfg.opts is nullptr.
    expect(io_locus_save_mem(m, (struct io_locus_save_opts) {0}, &text, &rep));
    expect_null(strstr(strbuf_cstr(&text), "(export"));
    expect(io_locus_load_mem(str_lit("no_exp.locus"), strbuf_str(&text), &loaded, &rep));
    expect(!loaded.export_cfg.has_opts);

    // 2. Compact PNG omits quality, lossless, tile, and size-cap-bytes.
    struct io_print_opts png_opts = io_print_opts_default();
    png_opts.format = image_format_png;
    png_opts.ppi = 200;
    png_opts.show.grid = false;
    png_opts.show.non_print = true;
    expect(io_locus_save_mem(m, (struct io_locus_save_opts) {
        .export_cfg = { .opts = &png_opts },
    }, &text, &rep));
    expect_not_null(strstr(strbuf_cstr(&text), "(export"));
    expect_null(strstr(strbuf_cstr(&text), "(quality"));
    expect_null(strstr(strbuf_cstr(&text), "(lossless"));
    expect_null(strstr(strbuf_cstr(&text), "(tile"));
    expect_null(strstr(strbuf_cstr(&text), "(size-cap-bytes"));
    expect(io_locus_load_mem(str_lit("png_exp.locus"), strbuf_str(&text), &loaded, &rep));
    expect(loaded.export_cfg.has_opts);
    expect(strbuf_empty(&loaded.export_cfg.preset));
    expect(io_print_opts_eq(&loaded.export_cfg.opts, &png_opts));

    // 3. Lossless WebP emits lossless true and omits quality.
    struct io_print_opts webp_ll = io_print_opts_default();
    webp_ll.format = image_format_webp;
    webp_ll.lossless = true;
    webp_ll.ppi = 140;
    expect(io_locus_save_mem(m, (struct io_locus_save_opts) {
        .export_cfg = { .opts = &webp_ll },
    }, &text, &rep));
    expect_not_null(strstr(strbuf_cstr(&text), "(lossless true)"));
    expect_null(strstr(strbuf_cstr(&text), "(quality"));
    expect(io_locus_load_mem(str_lit("webp_ll.locus"), strbuf_str(&text), &loaded, &rep));
    expect(loaded.export_cfg.has_opts);
    expect(io_print_opts_eq(&loaded.export_cfg.opts, &webp_ll));

    // 4. Tiled JPEG with custom paper, preset name, size cap, and thumb probe.
    struct io_print_opts tiled = io_print_opts_default();
    tiled.format = image_format_jpeg;
    tiled.quality = 82;
    tiled.scope = io_print_all_levels;
    tiled.ppi = 300;
    tiled.cell_in = 1.25;
    tiled.show = (typeof(tiled.show)) { .grid = true, .lighting = false, .non_print = true };
    tiled.tile = (typeof(tiled.tile)) {
        .enabled = true,
        .paper = map_paper_custom,
        .orient = io_print_landscape,
        .custom = { .w_in = 11.0, .h_in = 17.0 },
        .margin_in = 0.5,
        .overlap_in = 0.25,
        .crop_marks = false,
    };
    tiled.size_cap_bytes = 20ULL << 20;
    static const uint8_t thumb_bytes[] = { 'R', 'I', 'F', 'F', 1, 2, 3, 4 };
    expect(io_locus_save_mem(m, (struct io_locus_save_opts) {
        .thumb_webp = thumb_bytes,
        .thumb_len = sizeof(thumb_bytes),
        .export_cfg = { .opts = &tiled, .preset = str_lit("Table Print") },
    }, &text, &rep));
    expect(io_locus_load_mem(str_lit("tiled.locus"), strbuf_str(&text), &loaded, &rep));
    expect(loaded.export_cfg.has_opts);
    expect_str_eq(strbuf_cstr(&loaded.export_cfg.preset), "Table Print");
    expect(io_print_opts_eq(&loaded.export_cfg.opts, &tiled));

    locus_cleanup(io_locus_meta_free) struct io_locus_meta meta = {0};
    locus_cleanup(arr_cleanup) u8_arr probed_thumb = {0};
    expect(io_locus_probe_mem(
            str_lit("tiled.locus"), strbuf_str(&text), &meta, &probed_thumb));
    expect(meta.has_thumb);
    expect_eq(probed_thumb.len, sizeof(thumb_bytes));

    // 5. Invalid export opts fail save; invalid (export ...) fails load.
    struct io_print_opts bad = io_print_opts_default();
    bad.quality = 150;
    expect(!io_locus_save_mem(m, (struct io_locus_save_opts) {
        .export_cfg = { .opts = &bad },
    }, &text, &rep));
    expect(!strbuf_empty(&rep.err));

    static constexpr char bad_exp[] =
        "(locus-map (version 1) (name \"X\") (next-id-seq 2) (active-level 1)"
        " (grid (w 4) (h 4) (ppi 70) (cell-in 1.0) (cell-val 5.0) (unit ft))"
        " (export (format bogus))"
        " (levels (level (id 1) (name \"L\") (active-layer 2)"
        "  (layers (layer (id 2) (name \"G\") (shadow-h 0.0))))))";
    expect(!io_locus_load_mem(
            str_lit("bad_exp.locus"), make_str_cstr(bad_exp), &loaded, &rep));
}

static bool io_locus_mock_brush_read_asset(
        void *, struct str uri, struct io_embed_asset *out)
{
    if (str_eq(uri, str_lit("pack://floors/moss.png")) ||
        str_eq(uri, str_lit("pack://floors/cobble.png")))
    {
        strbuf_set(&out->uri, uri);
        out->kind = io_embed_kind_floor;
        out->w = 256;
        out->h = 256;
        static const uint8_t data[] = { 11, 22, 33, 44 };
        arr_append(&out->bytes, data, sizeof(data));
        return true;
    }
    return false;
}

static void io_locus_make_webp_b64(
        uint32_t w, uint32_t h, uint8_t fill_r, struct strbuf *out_b64)
{
    strbuf_clear(out_b64);
    locus_cleanup(image_free) struct image img = image_new(w, h);
    require(!image_is_nil(img));
    size_t total = (size_t) w * (size_t) h;
    struct rgba c = make_rgba(fill_r, fill_r, fill_r, 255);
    for (size_t i = 0; i < total; ++i) img.px[i] = c;
    locus_cleanup(image_buf_free) struct image_buf enc = image_encode(&img, (struct image_opts) {
        .format = image_format_webp,
        .lossless = true,
    });
    require(enc.data && enc.len > 0);
    b64_encode(enc.data, enc.len, out_b64);
}

static void t_locus_brushes_roundtrip_and_embeds(void)
{
    locus_cleanup(io_locus_test_cleanup_map) struct map *m = map_alloc((struct map_opts) {
        .name = str_lit("BrushKeep"),
    });
    require_not_null(m);

    struct map_level *lvl = map_active_level(m);
    map_id lyr0 = lvl->layers.v[0].id;
    map_id lyr1 = lvl->layers.v[1].id;

    // 1. Empty brush mask (0 chunks, preserves metadata & Z-order).
    locus_cleanup(map_brush_free) struct map_brush b_empty = map_brush_default();
    strbuf_set_cstr(&b_empty.name, "Empty Grass");
    map_asset_ref_set(&b_empty.asset, str_lit("pack://floors/grass.png"), 512, 512);
    b_empty.origin = (typeof(b_empty.origin)) { .x = -3, .y = 7 };
    b_empty.scale = 1.5;
    b_empty.angle = 0.75;
    b_empty.tint = make_rgba(120, 200, 140, 220);
    map_id bid_empty = map_add_brush(m, lyr0, &b_empty);
    require(expect_ne(bid_empty, map_id_nil));

    // 2. Single-chunk & cross-chunk painted/erased/smoothed mask with negative coords & non-zero origin.
    locus_cleanup(map_brush_free) struct map_brush b_paint = map_brush_default();
    strbuf_set_cstr(&b_paint.name, "Moss Path");
    map_asset_ref_set(&b_paint.asset, str_lit("pack://floors/moss.png"), 256, 256);
    b_paint.origin = (typeof(b_paint.origin)) { .x = 4, .y = -5 };
    b_paint.scale = 0.85;
    b_paint.angle = -0.35;
    b_paint.tint = make_rgba(190, 210, 170, 255);

    struct map_brush_dab dab_paint = {
        .mode = map_brush_paint, .radius = 1.6, .softness = 0.35, .strength = 0.9, .noise = 0.1,
    };
    double acc = 0.0;
    expect(map_brush_stroke_seg(
            &b_paint, nullptr, make_pt(1.0, -7.5), make_pt(5.2, -3.8), &dab_paint, &acc));
    struct map_brush_dab dab_erase = {
        .mode = map_brush_erase, .radius = 0.6, .softness = 0.25, .strength = 1.0,
    };
    expect(map_brush_dab_apply(&b_paint, nullptr, make_pt(2.5, -6.0), &dab_erase));
    struct map_brush_dab dab_smooth = {
        .mode = map_brush_smooth, .radius = 1.0, .softness = 0.5, .strength = 0.7,
    };
    expect(map_brush_dab_apply(&b_paint, nullptr, make_pt(3.5, -5.0), &dab_smooth));
    (void) map_brush_prune_empty(&b_paint);
    expect_not_null(map_brush_chunk_get_c(&b_paint, -1, -1));
    expect_not_null(map_brush_chunk_get_c(&b_paint, 0, 0));
    map_id bid_paint = map_add_brush(m, lyr1, &b_paint);
    require(expect_ne(bid_paint, map_id_nil));

    // 3. Multi-macro-tile mask spanning > 4096 px (cx = +100 inserted before cx = -100).
    locus_cleanup(map_brush_free) struct map_brush b_far = map_brush_default();
    strbuf_set_cstr(&b_far.name, "Far Tiles");
    map_asset_ref_set(&b_far.asset, str_lit("pack://floors/cobble.png"), 256, 256);
    struct map_brush_chunk *c_pos = map_brush_chunk_ensure(&b_far, 100, 10);
    struct map_brush_chunk *c_neg0 = map_brush_chunk_ensure(&b_far, -100, -10);
    struct map_brush_chunk *c_neg1 = map_brush_chunk_ensure(&b_far, -99, -10);
    require(c_pos && c_neg0 && c_neg1);
    c_pos->px[0] = 200;
    c_pos->px[64 * 64 - 1] = 77;
    c_neg0->px[5 * 64 + 9] = 123;
    c_neg1->px[63 * 64 + 0] = 255;
    (void) map_brush_chunk_recount(c_pos);
    (void) map_brush_chunk_recount(c_neg0);
    (void) map_brush_chunk_recount(c_neg1);
    map_id bid_far = map_add_brush(m, lyr0, &b_far);
    require(expect_ne(bid_far, map_id_nil));

    // Mix object + brushes on lyr0 and adjust Z-order.
    locus_cleanup(map_object_free) struct map_object obj = map_object_default();
    obj.pos = make_pt(2.0, 2.0);
    map_id oid = map_add_object(m, lyr0, &obj);
    require(expect_ne(oid, map_id_nil));
    expect(map_layer_reorder_items(m, lyr0, &bid_far, 1, map_zorder_front));
    expect(map_layer_reorder_items(m, lyr0, &oid, 1, map_zorder_back));
    require(map_validate(m));

    // Save portable with mock resolver (grass.png missing -> warning; moss + cobble embedded).
    struct io_asset_resolver res = { .read_asset = io_locus_mock_brush_read_asset };
    locus_cleanup(strbuf_free) struct strbuf saved1 = {0};
    locus_cleanup(io_report_free) struct io_report rep = {0};
    expect(io_locus_save_mem(m, (struct io_locus_save_opts) {
        .portable = true,
        .res = &res,
    }, &saved1, &rep));
    expect_eq(rep.missing_assets, 1U);
    expect_eq(io_report_warn_count(&rep), 1U);

    struct str s1 = strbuf_str(&saved1);
    expect(str_contains(s1, str_lit("(brushes")));
    expect(str_contains(s1, str_lit("(tile -6400 -640 %\"")));
    expect(str_contains(s1, str_lit("(tile 6400 640 %\"")));

    // Load and verify exact pixel-for-pixel & metadata equality + portable embeds.
    locus_cleanup(io_locus_load_out_free) struct io_locus_load_out loaded = {0};
    expect(io_locus_load_mem(str_lit("<brushes>"), s1, &loaded, &rep));
    require_not_null(loaded.map);
    expect(loaded.had_embeds);
    expect_eq(loaded.embeds.len, 2UL);
    io_locus_assert_map_eq(loaded.map, m);

    // Deterministic re-save idempotency (save -> load -> save produces identical bytes).
    locus_cleanup(strbuf_free) struct strbuf saved2 = {0};
    expect(io_locus_save_mem(loaded.map, (struct io_locus_save_opts) {
        .portable = true,
        .res = &res,
    }, &saved2, &rep));
    expect_str_eq(strbuf_cstr(&saved1), strbuf_cstr(&saved2));
}

static void t_locus_brush_rejections(void)
{
    locus_cleanup(strbuf_free) struct strbuf tile64_b64 = {0};
    io_locus_make_webp_b64(64, 64, 42, &tile64_b64);

    locus_cleanup(strbuf_free) struct strbuf zero64_b64 = {0};
    io_locus_make_webp_b64(64, 64, 0, &zero64_b64);

    locus_cleanup(strbuf_free) struct strbuf png64_b64 = {0};
    {
        locus_cleanup(image_free) struct image png_img = image_new(64, 64);
        require(!image_is_nil(png_img));
        struct rgba c = make_rgba(42, 42, 42, 255);
        for (size_t i = 0; i < 64UL * 64UL; ++i) png_img.px[i] = c;
        locus_cleanup(image_buf_free) struct image_buf png_enc = image_encode(&png_img, (struct image_opts) {
            .format = image_format_png,
        });
        require(png_enc.data && png_enc.len > 0);
        b64_encode(png_enc.data, png_enc.len, &png64_b64);
    }

    locus_cleanup(strbuf_free) struct strbuf tile4096_b64 = {0};
    io_locus_make_webp_b64(4096, 4096, 99, &tile4096_b64);

    // Craft a minimal valid PNG signature + IHDR claiming 8192x8192 (> 4096 px cap).
    static const uint8_t huge_png_hdr[33] = {
        0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a,
        0, 0, 0, 13, 'I', 'H', 'D', 'R',
        0, 0, 0x20, 0, 0, 0, 0x20, 0,
        8, 6, 0, 0, 0, 0, 0, 0, 0,
    };
    locus_cleanup(strbuf_free) struct strbuf huge_png_b64 = {0};
    b64_encode(huge_png_hdr, sizeof(huge_png_hdr), &huge_png_b64);

    static const char *const bad_cases[] = {
        // Negative scale
        "(locus-map (version 1) (name \"x\") (next-id-seq 10) (active-level 1)"
        " (grid (w 10) (h 10))"
        " (levels (level (id 1) (name \"L\") (active-layer 2)"
        "  (layers (layer (id 2) (name \"F\") (shadow-h 0) (slot 1) (items (brush 3))))"
        "  (brushes (brush (id 3) (layer 2) (origin 0 0) (scale -1.0) (angle 0.0) (tint #FFFFFFFF))))))",
        // Zero scale
        "(locus-map (version 1) (name \"x\") (next-id-seq 10) (active-level 1)"
        " (grid (w 10) (h 10))"
        " (levels (level (id 1) (name \"L\") (active-layer 2)"
        "  (layers (layer (id 2) (name \"F\") (shadow-h 0) (slot 1) (items (brush 3))))"
        "  (brushes (brush (id 3) (layer 2) (origin 0 0) (scale 0.0) (angle 0.0) (tint #FFFFFFFF))))))",
        // Non-numeric / NaN scale
        "(locus-map (version 1) (name \"x\") (next-id-seq 10) (active-level 1)"
        " (grid (w 10) (h 10))"
        " (levels (level (id 1) (name \"L\") (active-layer 2)"
        "  (layers (layer (id 2) (name \"F\") (shadow-h 0) (slot 1) (items (brush 3))))"
        "  (brushes (brush (id 3) (layer 2) (origin 0 0) (scale nan) (angle 0.0) (tint #FFFFFFFF))))))",
        // Non-finite / non-numeric angle
        "(locus-map (version 1) (name \"x\") (next-id-seq 10) (active-level 1)"
        " (grid (w 10) (h 10))"
        " (levels (level (id 1) (name \"L\") (active-layer 2)"
        "  (layers (layer (id 2) (name \"F\") (shadow-h 0) (slot 1) (items (brush 3))))"
        "  (brushes (brush (id 3) (layer 2) (origin 0 0) (scale 1.0) (angle inf) (tint #FFFFFFFF))))))",
        // Missing layer_id
        "(locus-map (version 1) (name \"x\") (next-id-seq 10) (active-level 1)"
        " (grid (w 10) (h 10))"
        " (levels (level (id 1) (name \"L\") (active-layer 2)"
        "  (layers (layer (id 2) (name \"F\") (shadow-h 0) (slot 1) (items (brush 3))))"
        "  (brushes (brush (id 3) (origin 0 0) (scale 1.0) (angle 0.0) (tint #FFFFFFFF))))))",
        // Nonexistent layer_id
        "(locus-map (version 1) (name \"x\") (next-id-seq 10) (active-level 1)"
        " (grid (w 10) (h 10))"
        " (levels (level (id 1) (name \"L\") (active-layer 2)"
        "  (layers (layer (id 2) (name \"F\") (shadow-h 0) (slot 1) (items (brush 3))))"
        "  (brushes (brush (id 3) (layer 999) (origin 0 0) (scale 1.0) (angle 0.0) (tint #FFFFFFFF))))))",
        // Corrupt WebP bytes
        "(locus-map (version 1) (name \"x\") (next-id-seq 10) (active-level 1)"
        " (grid (w 10) (h 10))"
        " (levels (level (id 1) (name \"L\") (active-layer 2)"
        "  (layers (layer (id 2) (name \"F\") (shadow-h 0) (slot 1) (items (brush 3))))"
        "  (brushes (brush (id 3) (layer 2) (origin 0 0) (scale 1.0) (angle 0.0) (tint #FFFFFFFF)"
        "   (tiles (tile 0 0 %\"bm90LXdlYnA=\")))))))",
        // Truncated WebP header
        "(locus-map (version 1) (name \"x\") (next-id-seq 10) (active-level 1)"
        " (grid (w 10) (h 10))"
        " (levels (level (id 1) (name \"L\") (active-layer 2)"
        "  (layers (layer (id 2) (name \"F\") (shadow-h 0) (slot 1) (items (brush 3))))"
        "  (brushes (brush (id 3) (layer 2) (origin 0 0) (scale 1.0) (angle 0.0) (tint #FFFFFFFF)"
        "   (tiles (tile 0 0 %\"UklGRgAA\")))))))",
        // Duplicate (brushes ...) section
        "(locus-map (version 1) (name \"x\") (next-id-seq 10) (active-level 1)"
        " (grid (w 10) (h 10))"
        " (levels (level (id 1) (name \"L\") (active-layer 2)"
        "  (layers (layer (id 2) (name \"F\") (shadow-h 0) (slot 1) (items)))"
        "  (brushes) (brushes))))",
    };

    locus_cleanup(io_locus_load_out_free) struct io_locus_load_out out = {0};
    locus_cleanup(io_report_free) struct io_report rep = {0};
    for (size_t i = 0; i < array_len(bad_cases); ++i) {
        expect(!io_locus_load_mem(
                str_lit("<bad_brush>"), make_str_cstr(bad_cases[i]), &out, &rep));
        expect_null(out.map);
    }

    // Out-of-range tile coords (below -limit*64 and crossing +limit*64 - 1), duplicate/overlapping tiles,
    // oversized 8192x8192 tile, and > map_brush_max_chunks (5 x 4096x4096 tiles = 20480 chunks).
    locus_cleanup(strbuf_free) struct strbuf doc = {0};
    int64_t min_px = -(int64_t) map_brush_chunk_limit * (int64_t) map_brush_chunk_px;
    int64_t max_px = (int64_t) map_brush_chunk_limit * (int64_t) map_brush_chunk_px - 1;

    static const char prefix[] =
        "(locus-map (version 1) (name \"x\") (next-id-seq 10) (active-level 1)"
        " (grid (w 10) (h 10))"
        " (levels (level (id 1) (name \"L\") (active-layer 2)"
        "  (layers (layer (id 2) (name \"F\") (shadow-h 0) (slot 1) (items (brush 3))))"
        "  (brushes (brush (id 3) (layer 2) (origin 0 0) (scale 1.0) (angle 0.0) (tint #FFFFFFFF)"
        "   (tiles ";
    static const char suffix[] = "))))))";

    // Out-of-range negative ox_px
    strbuf_setf(&doc, "%s(tile %ld 0 %%\"%.*s\")%s",
            prefix, min_px - 1, str_fmt(strbuf_str(&tile64_b64)), suffix);
    expect(!io_locus_load_mem(str_lit("<oob_neg>"), strbuf_str(&doc), &out, &rep));
    expect_null(out.map);

    // Out-of-range positive ox_px + w - 1 > max_px
    strbuf_setf(&doc, "%s(tile %ld 0 %%\"%.*s\")%s",
            prefix, max_px - 16, str_fmt(strbuf_str(&tile64_b64)), suffix);
    expect(!io_locus_load_mem(str_lit("<oob_pos>"), strbuf_str(&doc), &out, &rep));
    expect_null(out.map);

    // Duplicate exact tile (0, 0)
    strbuf_setf(&doc, "%s(tile 0 0 %%\"%.*s\") (tile 0 0 %%\"%.*s\")%s",
            prefix, str_fmt(strbuf_str(&tile64_b64)),
            str_fmt(strbuf_str(&tile64_b64)), suffix);
    expect(!io_locus_load_mem(str_lit("<dup_tile>"), strbuf_str(&doc), &out, &rep));
    expect_null(out.map);

    // Partially overlapping tile (0, 0) and (32, 0)
    strbuf_setf(&doc, "%s(tile 0 0 %%\"%.*s\") (tile 32 0 %%\"%.*s\")%s",
            prefix, str_fmt(strbuf_str(&tile64_b64)),
            str_fmt(strbuf_str(&tile64_b64)), suffix);
    expect(!io_locus_load_mem(str_lit("<ovl_tile>"), strbuf_str(&doc), &out, &rep));
    expect_null(out.map);

    // Hostile oversized 8192x8192 PNG header
    strbuf_setf(&doc, "%s(tile 0 0 %%\"%.*s\")%s",
            prefix, str_fmt(strbuf_str(&huge_png_b64)), suffix);
    expect(!io_locus_load_mem(str_lit("<huge_tile>"), strbuf_str(&doc), &out, &rep));
    expect_null(out.map);

    // Valid 64x64 PNG tile rejected (WebP format required)
    strbuf_setf(&doc, "%s(tile 0 0 %%\"%s\")%s",
            prefix, strbuf_cstr(&png64_b64), suffix);
    expect(!io_locus_load_mem(str_lit("<png_tile>"), strbuf_str(&doc), &out, &rep));
    expect_null(out.map);

    // All-zero 64x64 WebP tile rejected as empty
    strbuf_setf(&doc, "%s(tile 0 0 %%\"%.*s\")%s",
            prefix, str_fmt(strbuf_str(&zero64_b64)), suffix);
    expect(!io_locus_load_mem(str_lit("<zero_tile>"), strbuf_str(&doc), &out, &rep));
    expect_null(out.map);

    // Exceeding map_brush_max_chunks (5 x 4096x4096 non-zero tiles = 20480 > 16384 chunks)
    strbuf_set_cstr(&doc, prefix);
    for (int i = 0; i < 5; ++i) {
        strbuf_fmt(&doc, "(tile %d 0 %%\"%.*s\")",
                i * 4096, str_fmt(strbuf_str(&tile4096_b64)));
    }
    strbuf_append_cstr(&doc, suffix);
    expect(!io_locus_load_mem(str_lit("<too_many_chunks>"), strbuf_str(&doc), &out, &rep));
    expect_null(out.map);

    // Duplicate (tiles ...) inside one (brush ...) replaces previous chunks cleanly without leaks.
    strbuf_setf(&doc,
            "(locus-map (version 1) (name \"x\") (next-id-seq 10) (active-level 1)"
            " (grid (w 10) (h 10))"
            " (levels (level (id 1) (name \"L\") (active-layer 2)"
            "  (layers (layer (id 2) (name \"F\") (shadow-h 0) (slot 1) (items (brush 3))))"
            "  (brushes (brush (id 3) (layer 2) (origin 0 0) (scale 1.0) (angle 0.0) (tint #FFFFFFFF)"
            "   (tiles (tile 0 0 %%\"%.*s\"))"
            "   (tiles (tile 64 0 %%\"%.*s\")))))))",
            str_fmt(strbuf_str(&tile64_b64)),
            str_fmt(strbuf_str(&tile64_b64)));
    expect(io_locus_load_mem(str_lit("<dup_tiles>"), strbuf_str(&doc), &out, &rep));
    require_not_null(out.map);
    require(expect_eq(out.map->levels.v[0].brushes.len, 1U));
    expect_null(map_brush_chunk_get_c(&out.map->levels.v[0].brushes.v[0], 0, 0));
    expect_not_null(map_brush_chunk_get_c(&out.map->levels.v[0].brushes.v[0], 1, 0));
}

static void t_locus_brush_macro_and_legacy_tiles(void)
{
    // 1. Multi-chunk scattered round-trip across 8x8 macro-tile packing buckets.
    locus_cleanup(io_locus_test_cleanup_map) struct map *m = map_alloc((struct map_opts) {
        .name = str_lit("MacroTiles"),
    });
    require_not_null(m);
    struct map_level *lvl = map_active_level(m);
    map_id lyr = lvl->layers.v[0].id;

    locus_cleanup(map_brush_free) struct map_brush b = map_brush_default();
    static const struct { int32_t cx, cy; uint8_t v; } pts[] = {
        { 0, 0, 11 }, { 7, 7, 22 }, { 8, 0, 33 }, { 9, 1, 44 },
        { -8, -8, 55 }, { -1, -1, 66 }, { -9, -1, 77 }, { 16, -9, 88 },
    };
    for (size_t i = 0; i < array_len(pts); ++i) {
        struct map_brush_chunk *c = map_brush_chunk_ensure(&b, pts[i].cx, pts[i].cy);
        require_not_null(c);
        c->px[(i * 137U) % map_brush_chunk_bytes] = pts[i].v;
        c->px[map_brush_chunk_bytes - 1U - i] = (uint8_t) (255U - pts[i].v);
        (void) map_brush_chunk_recount(c);
    }
    expect_ne(map_add_brush(m, lyr, &b), map_id_nil);

    locus_cleanup(strbuf_free) struct strbuf saved = {0};
    locus_cleanup(io_report_free) struct io_report rep = {0};
    expect(io_locus_save_mem(m, (struct io_locus_save_opts) {0}, &saved, &rep));

    // Bucket (0,0) spans chunks 0..7 -> (tile 0 0 ...), bucket (1,0) spans 8..9 -> (tile 512 0 ...).
    struct str s = strbuf_str(&saved);
    expect(str_contains(s, str_lit("(tile 0 0 %\"")));
    expect(str_contains(s, str_lit("(tile 512 0 %\"")));
    expect(str_contains(s, str_lit("(tile -512 -512 %\"")));

    locus_cleanup(io_locus_load_out_free) struct io_locus_load_out loaded = {0};
    expect(io_locus_load_mem(str_lit("<macro>"), s, &loaded, &rep));
    require_not_null(loaded.map);
    io_locus_assert_map_eq(loaded.map, m);

    // 2. Backward-compatible loading of > 512 px legacy tiles (aligned 1024x1024 + unaligned 700x700).
    locus_cleanup(image_free) struct image big_img = image_new(1024, 1024);
    require(!image_is_nil(big_img));
    const struct rgba zero_px = make_rgba(0, 0, 0, 255);
    for (size_t i = 0; i < 1024UL * 1024UL; ++i) big_img.px[i] = zero_px;
    // Populate chunk (0, 0) and chunk (15, 15) only; middle chunks remain zero and must be skipped.
    *image_at(&big_img, 5, 7) = make_rgba(111, 111, 111, 255);
    *image_at(&big_img, 1020, 1021) = make_rgba(222, 222, 222, 255);
    locus_cleanup(image_buf_free) struct image_buf big_enc = image_encode(&big_img, (struct image_opts) {
        .format = image_format_webp, .lossless = true,
    });
    require(big_enc.data && big_enc.len > 0);
    locus_cleanup(strbuf_free) struct strbuf big_b64 = {0};
    b64_encode(big_enc.data, big_enc.len, &big_b64);

    locus_cleanup(image_free) struct image unaligned_img = image_new(700, 700);
    require(!image_is_nil(unaligned_img));
    for (size_t i = 0; i < 700UL * 700UL; ++i) unaligned_img.px[i] = zero_px;
    *image_at(&unaligned_img, 0, 0) = make_rgba(55, 55, 55, 255);
    *image_at(&unaligned_img, 699, 699) = make_rgba(99, 99, 99, 255);
    locus_cleanup(image_buf_free) struct image_buf un_enc = image_encode(&unaligned_img, (struct image_opts) {
        .format = image_format_webp, .lossless = true,
    });
    require(un_enc.data && un_enc.len > 0);
    locus_cleanup(strbuf_free) struct strbuf un_b64 = {0};
    b64_encode(un_enc.data, un_enc.len, &un_b64);

    locus_cleanup(strbuf_free) struct strbuf legacy_doc = {0};
    strbuf_setf(&legacy_doc,
            "(locus-map (version 1) (name \"leg\") (next-id-seq 10) (active-level 1)"
            " (grid (w 20) (h 20))"
            " (levels (level (id 1) (name \"L\") (active-layer 2)"
            "  (layers (layer (id 2) (name \"F\") (shadow-h 0) (slot 1) (items (brush 3))))"
            "  (brushes (brush (id 3) (layer 2) (origin 0 0) (scale 1.0) (angle 0.0) (tint #FFFFFFFF)"
            "   (tiles (tile 0 0 %%\"%.*s\") (tile 1056 1056 %%\"%.*s\")))))))",
            str_fmt(strbuf_str(&big_b64)), str_fmt(strbuf_str(&un_b64)));
    expect(io_locus_load_mem(str_lit("<legacy>"), strbuf_str(&legacy_doc), &loaded, &rep));
    require_not_null(loaded.map);
    const struct map_brush *lb = &loaded.map->levels.v[0].brushes.v[0];
    expect_eq(lb->chunks.len, 4UL); // (0,0), (15,15) from aligned 1024x1024; (16,16), (27,27) from unaligned
    expect_eq(map_brush_chunk_get_c(lb, 0, 0)->px[7 * 64 + 5], 111);
    expect_eq(map_brush_chunk_get_c(lb, 15, 15)->px[(1021 - 960) * 64 + (1020 - 960)], 222);
    expect_null(map_brush_chunk_get_c(lb, 5, 5));
    expect_eq(map_brush_chunk_get_c(lb, 16, 16)->px[32 * 64 + 32], 55);
    expect_eq(map_brush_chunk_get_c(lb, 27, 27)->px[(1755 & 63) * 64 + (1755 & 63)], 99);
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

static void io_locus_fuzz_add_brush(struct test_fuzz *fz, struct map *m, map_id lyr)
{
    locus_cleanup(map_brush_free) struct map_brush b = map_brush_default();
    if (test_fuzz_bool(fz)) strbuf_set_cstr(&b.name, "FzBrush");
    if (test_fuzz_bool(fz)) map_asset_ref_set(&b.asset, str_lit("p://floor.png"), 256, 256);
    b.origin.x = (int32_t) test_fuzz_irange(fz, -20, 20);
    b.origin.y = (int32_t) test_fuzz_irange(fz, -20, 20);
    b.scale = test_fuzz_f64(fz, 0.25, 3.0);
    b.angle = test_fuzz_f64(fz, -3.14, 3.14);
    b.tint = make_rgba(
            (uint8_t) test_fuzz_range(fz, 0, 255),
            (uint8_t) test_fuzz_range(fz, 0, 255),
            (uint8_t) test_fuzz_range(fz, 0, 255),
            (uint8_t) test_fuzz_range(fz, 1, 255));

    size_t nc = test_fuzz_range(fz, 0, 3);
    for (size_t i = 0; i < nc; ++i) {
        int32_t bx = (int32_t) test_fuzz_irange(fz, -2, 1);
        int32_t by = (int32_t) test_fuzz_irange(fz, -2, 1);
        int32_t cx = bx * 64 + (int32_t) test_fuzz_range(fz, 0, 2);
        int32_t cy = by * 64 + (int32_t) test_fuzz_range(fz, 0, 2);
        struct map_brush_chunk *c = map_brush_chunk_ensure(&b, cx, cy);
        require_not_null(c);
        size_t np = test_fuzz_range(fz, 1, 8);
        for (size_t p = 0; p < np; ++p) {
            size_t idx = test_fuzz_index(fz, map_brush_chunk_bytes);
            c->px[idx] = (uint8_t) test_fuzz_range(fz, 0, 255);
        }
        (void) map_brush_chunk_recount(c);
    }
    (void) map_brush_prune_empty(&b);
    expect_ne(map_add_brush(m, lyr, &b), map_id_nil);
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
        if (test_fuzz_bool(&fz)) io_locus_fuzz_add_brush(&fz, m, lyr);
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
        if (expect(io_locus_load_mem(str_lit("<fz>"), strbuf_str(&saved), &loaded, &rep)))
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
    test_case(locus_export_prefs),
    test_case(locus_brushes_roundtrip_and_embeds),
    test_case(locus_brush_rejections),
    test_case(locus_brush_macro_and_legacy_tiles),
    test_fuzz_case(io_locus_fuzz),
};
