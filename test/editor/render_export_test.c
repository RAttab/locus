/* render_export_test.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// offscreen level tile & thumbnail render tests
// -----------------------------------------------------------------------------

static map_id export_test_add_rect_floor(
        map_id lvl_id, map_id layer_id, struct pt a, struct pt b, struct rgba tint)
{
    struct map_area area = map_area_default();
    struct map_curve ring = {0};
    if (!expect(map_area_shape_rect(a, b, &ring))) return map_id_nil;
    if (!expect_ne(map_area_add_ring(&area, &ring), map_area_ring_nil)) {
        map_curve_free(&ring);
        return map_id_nil;
    }
    map_curve_free(&ring);
    map_id aid = session_add_area(lvl_id, &area);
    map_area_free(&area);
    if (!expect_ne(aid, map_id_nil)) return map_id_nil;

    struct map_area_op op = map_area_op_default(map_area_op_floor);
    op.floor.tint = tint;
    map_id op_id = session_add_area_op(aid, layer_id, &op);
    map_area_op_free(&op);
    if (!expect_ne(op_id, map_id_nil)) return map_id_nil;
    return aid;
}

static void t_editor_render_export_tile_and_thumb(void)
{
    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(800, 600),
        .no_msaa = true,
    });
    chrome_set_tile_renderer(editor_render_level_tile, nullptr);
    test_stderr_clear();

    struct map *m = session_map();
    require_not_null(m);
    require(session_resize_map(0, 0, 16 - m->grid.w, 12 - m->grid.h));
    struct map_grid g = m->grid;
    g.kind = map_grid_square;
    g.visible = true;
    g.color = make_rgba(255, 255, 255, 160);
    expect(session_set_grid_props(&g, 0));

    struct map_level *lvl1 = map_active_level(m);
    require_not_null(lvl1);
    map_id print_layer = lvl1->active_layer;

    locus_cleanup(map_layer_def_free) struct map_layer_def np_def = {
        .name = strbuf_from(str_lit("GM")),
        .visible = true,
        .printable = false,
        .shadow_h = 0.0,
    };
    map_id np_layer = session_add_layer(lvl1->id, &np_def, lvl1->layers.len);
    require(expect_ne(np_layer, map_id_nil));

    // Printable green floor covering [2..14] x [2..10].
    map_id floor_area = export_test_add_rect_floor(
            lvl1->id, print_layer, make_pt(2.0, 2.0), make_pt(14.0, 10.0),
            make_rgba(60, 190, 80, 255));
    require(expect_ne(floor_area, map_id_nil));
    // Non-printable bright blue object at (12, 9).
    struct map_object np_obj = map_object_default();
    np_obj.pos = make_pt(12.0, 9.0);
    np_obj.tint = make_rgba(40, 90, 245, 255);
    np_obj.scale = 1.5;
    require(expect_ne(session_add_object(np_layer, &np_obj), map_id_nil));
    map_object_free(&np_obj);

    // Night ambient + single warm point light at (4, 6).
    struct map_light_env env = map_light_env_default();
    env.sun.enabled = false;
    env.ambient.out.enabled = true;
    env.ambient.out.intensity = 0.06f;
    env.ambient.out.color = make_rgba(30, 40, 70, 255);
    expect(session_set_level_lighting(lvl1->id, &env, str_lit("Night"), 0));

    struct map_light pt_light = map_light_default(map_light_point);
    pt_light.pos = make_pt(4.0, 6.0);
    pt_light.z = 2.0f;
    pt_light.radius.outer = 4.0f;
    pt_light.radius.core = 1.5f;
    pt_light.intensity = 1.8f;
    pt_light.color.center = make_rgba(255, 210, 140, 255);
    pt_light.color.edge = make_rgba(255, 160, 80, 255);
    require(expect_ne(session_add_light(lvl1->id, &pt_light), map_id_nil));

    // Upper level with blur_below enabled.
    map_id lvl2 = session_add_level(str_lit("Upper"), 1);
    require(expect_ne(lvl2, map_id_nil));
    expect(session_set_level_bg(lvl2, str_nil(), 0, 0, 1.0, rgba_white(), true, 0));
    expect(session_set_active_level(lvl1->id));

    // Select floor and turn on highlight wash + camera zoom offset to verify
    // offscreen export ignores selection, highlight, and viewport camera state.
    session_select_set(&floor_area, 1);
    session_set_highlight_active(true);
    session_set_zoom(2.0);
    session_set_cam_center(make_pt(1.0, 1.0));
    struct pt cam_before = session_cam_center();
    double zoom_before = session_zoom();
    engine_step();

    struct bbox bounds = map_grid_bounds(&m->grid);
    struct dim tile_px = make_dim(256, 192);
    struct image tmp_img = {0};

    // 1. Invalid inputs return false cleanly.
    expect(!editor_render_level_tile(
            nullptr, m, lvl1->id, bounds, make_dim(0, 192),
            false, false, false, &tmp_img));
    expect(!editor_render_level_tile(
            nullptr, m, lvl1->id, bounds, make_dim(4097, 192),
            false, false, false, &tmp_img));
    expect(!editor_render_level_tile(
            nullptr, m, map_id_nil, bounds, tile_px,
            false, false, false, &tmp_img));
    expect(!editor_render_level_tile(
            nullptr, m, lvl1->id, bbox_nil(), tile_px,
            false, false, false, &tmp_img));

    // 2. Unlit without grid or non-print: green floor, no blue non-print object.
    locus_cleanup(image_free) struct image img_unlit = {0};
    require(editor_render_level_tile(
            nullptr, m, lvl1->id, bounds, tile_px,
            false, false, false, &img_unlit));
    expect_eq(img_unlit.w, 256U);
    expect_eq(img_unlit.h, 192U);
    expect_eq(glad_glGetError(), editor_gl_no_error);

    // Sample green floor at (4, 6) -> (64, 96) px, and non-print spot (12, 9) -> (192, 144) px.
    struct rgba px_floor = *image_at(&img_unlit, 64, 96);
    expect_gt(px_floor.g, 150);
    expect_lt(px_floor.r, 90);
    struct rgba px_np_off = *image_at(&img_unlit, 192, 144);
    expect_gt(px_np_off.g, 150);
    expect_lt(px_np_off.b, 120);

    // 3. show_non_print = true reveals blue object at (12, 9).
    locus_cleanup(image_free) struct image img_np = {0};
    require(editor_render_level_tile(
            nullptr, m, lvl1->id, bounds, tile_px,
            false, false, true, &img_np));
    struct rgba px_np_on = *image_at(&img_np, 192, 144);
    expect_gt(px_np_on.b, 180);
    expect_lt(px_np_on.g, 120);

    // 4. show_grid = true draws grid lines over the tile.
    locus_cleanup(image_free) struct image img_grid = {0};
    require(editor_render_level_tile(
            nullptr, m, lvl1->id, bounds, tile_px,
            true, false, false, &img_grid));
    expect(editor_rects_differ(&img_unlit, &img_grid, make_rect(0, 0, 256, 192)));

    // 5. show_lighting = true renders bright spot near (4, 6) and dark far corner (13, 3).
    locus_cleanup(image_free) struct image img_lit = {0};
    require(editor_render_level_tile(
            nullptr, m, lvl1->id, bounds, tile_px,
            false, true, false, &img_lit));
    expect_eq(glad_glGetError(), editor_gl_no_error);
    struct rgba px_lit_near = *image_at(&img_lit, 64, 96);
    struct rgba px_lit_far = *image_at(&img_lit, 208, 48);
    expect_gt(light_test_luma(px_lit_near), light_test_luma(px_lit_far) + 120U);

    // 6. Upper level with blur_below = true renders cleanly.
    locus_cleanup(image_free) struct image img_blur = {0};
    require(editor_render_level_tile(
            nullptr, m, lvl2, bounds, tile_px,
            false, false, false, &img_blur));
    expect_eq(glad_glGetError(), editor_gl_no_error);

    // Camera and zoom remained untouched.
    expect_near(session_cam_center().x, cam_before.x, 1e-9);
    expect_near(session_cam_center().y, cam_before.y, 1e-9);
    expect_near(session_zoom(), zoom_before, 1e-9);

    // 7. chrome_render_map_thumb encodes valid WebP at aspect-preserving size (384x288).
    locus_cleanup(arr_cleanup) u8_arr webp = {0};
    session_set_grid(true);
    session_set_lighting(true);
    require(chrome_render_map_thumb(io_locus_thumb_px, &webp));
    expect_gt(webp.len, 0U);
    expect_eq(image_detect_mem(webp.v, webp.len), image_format_webp);

    locus_cleanup(image_free) struct image decoded = image_decode(webp.v, webp.len);
    expect(!image_is_nil(decoded));
    expect_eq(decoded.w, 384U);
    expect_eq(decoded.h, 288U);
    expect_eq(glad_glGetError(), editor_gl_no_error);

    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
}

static void t_editor_render_export_regressions(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_ed_expreg_XXXXXX");
    require(tmp.ok);

    char root[PATH_MAX] = {0}, cfg[PATH_MAX] = {0}, cache[PATH_MAX] = {0};
    char dir_obj[PATH_MAX] = {0}, red_png[PATH_MAX] = {0};
    test_join_path(root, sizeof(root), tmp.path, "root");
    test_join_path(cfg, sizeof(cfg), tmp.path, "assets.cfg");
    test_join_path(cache, sizeof(cache), tmp.path, "cache");
    test_join_path(dir_obj, sizeof(dir_obj), root, "objects/props");
    test_join_path(red_png, sizeof(red_png), dir_obj, "red_crate.png");
    require(dir_create_all(make_str_cstr(dir_obj)));

    locus_cleanup(image_free) struct image red_img = image_new(32, 32);
    for (size_t i = 0; i < 32U * 32U; ++i) red_img.px[i] = make_rgba(240, 30, 30, 255);
    locus_cleanup(image_buf_free) struct image_buf png_buf = image_encode(
            &red_img, (struct image_opts) { .format = image_format_png, .lossless = true });
    require(png_buf.data);
    test_write_file(test_loc_here(), red_png, png_buf.data, png_buf.len);

    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(400, 400),
        .no_msaa = true,
    });
    chrome_set_tile_renderer(editor_render_level_tile, nullptr);
    test_stderr_clear();

    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = make_str_cstr(cfg),
        .cache_dir = make_str_cstr(cache),
        .default_root = make_str_cstr(root),
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));
    session_set_assets_db(db);

    asset_id red_id = assets_uri_id(str_lit("fs:default/objects/props/red_crate.png"));
    (void) assets_db_tex_get(db, red_id);
    chrome_drain_assets();

    struct map *m = session_map();
    require_not_null(m);
    require(session_resize_map(0, 0, 4 - m->grid.w, 4 - m->grid.h));
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);
    map_id layer = lvl->active_layer;

    // 1. Anisotropic 100x200 tile over 4x4 world cells: floor in [0..4]x[2..4], green object at (2, 3).
    require(expect_ne(export_test_add_rect_floor(
            lvl->id, layer, make_pt(0.0, 2.0), make_pt(4.0, 4.0),
            make_rgba(40, 200, 60, 255)), map_id_nil));

    struct map_object obj = map_object_default();
    obj.pos = make_pt(2.0, 3.0);
    obj.tint = make_rgba(40, 90, 245, 255);
    obj.scale = 1.0;
    map_id obj_id = session_add_object(layer, &obj);
    map_object_free(&obj);
    require(expect_ne(obj_id, map_id_nil));

    // 2. Active live pick-draft (red_crate) must NOT leak into offscreen export tile or thumb.
    require(session_pick_begin_entities(&obj_id, 1, asset_kind_object));
    require(session_pick_preview_asset(red_id));

    struct bbox bounds = map_grid_bounds(&m->grid);
    locus_cleanup(image_free) struct image aniso = {0};
    require(editor_render_level_tile(
            nullptr, m, lvl->id, bounds, make_dim(100, 200),
            false, false, false, &aniso));

    // At 100x200 over 4x4: (2, 3) maps to (50, 150) — blue untextured object, NOT red draft, NOT in top half!
    struct rgba px_obj = *image_at(&aniso, 50, 150);
    expect_gt(px_obj.b, 180);
    expect_lt(px_obj.r, 90);
    struct rgba px_top = *image_at(&aniso, 50, 75);
    expect_lt(px_top.b, 90);
    expect_lt(px_top.r, 90);
    struct rgba px_floor = *image_at(&aniso, 15, 150);
    expect_gt(px_floor.g, 150);
    session_pick_cancel();

    // 3. Missing-asset object must NOT stamp a shadow caster into editor_ent_heights_only.
    struct map_light_env env = map_light_env_default();
    env.sun.enabled = true;
    env.sun.intensity = 1.5f;
    env.sun.azimuth = 0.0f;
    env.sun.elevation = 0.4f;
    env.ambient.out.enabled = true;
    env.ambient.out.intensity = 0.1f;
    expect(session_set_level_lighting(lvl->id, &env, str_lit("Day"), 0));

    locus_cleanup(image_free) struct image lit_base = {0};
    require(editor_render_level_tile(
            nullptr, m, lvl->id, bounds, make_dim(128, 128),
            false, true, false, &lit_base));

    struct map_object miss = map_object_default();
    miss.pos = make_pt(1.0, 3.0);
    miss.scale = 1.0;
    map_asset_ref_set(&miss.asset, str_lit("fs:default/objects/props/missing_obj.png"), 256, 256);
    map_id miss_id = session_add_object(layer, &miss);
    map_object_free(&miss);
    require(expect_ne(miss_id, map_id_nil));

    locus_cleanup(image_free) struct image lit_miss = {0};
    require(editor_render_level_tile(
            nullptr, m, lvl->id, bounds, make_dim(128, 128),
            false, true, false, &lit_miss));

    // Sample outside missing object's [0.5..1.5]x[2.5..3.5] bounds in shadow direction (+X: x in [56..96], y in [84..108]).
    expect(!editor_rects_differ(&lit_base, &lit_miss, make_rect(56, 84, 32, 24)));

    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
}
