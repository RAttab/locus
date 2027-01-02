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
    chrome_set_level_renderer(editor_render_level_image, nullptr);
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
    expect(!editor_render_level_image(
            nullptr, m, lvl1->id, bounds, make_dim(0, 192),
            false, false, false, &tmp_img));
    expect(!editor_render_level_image(
            nullptr, m, lvl1->id, bounds, make_dim(4097, 192),
            false, false, false, &tmp_img));
    expect(!editor_render_level_image(
            nullptr, m, map_id_nil, bounds, tile_px,
            false, false, false, &tmp_img));
    expect(!editor_render_level_image(
            nullptr, m, lvl1->id, bbox_nil(), tile_px,
            false, false, false, &tmp_img));
    expect(!editor_render_level_image(
            nullptr, m, lvl1->id, make_bbox(0.0, 0.0, 1e-45, 1.0), tile_px,
            false, false, false, &tmp_img));
    expect(!editor_render_level_image(
            nullptr, m, lvl1->id, make_bbox(0.0, 0.0, 1.0, 1e-45), tile_px,
            false, false, false, &tmp_img));
    expect(!editor_render_level_image(
            nullptr, m, lvl1->id, make_bbox(0.0, 0.0, 1e39, 1.0), tile_px,
            false, false, false, &tmp_img));
    expect(!editor_render_level_image(
            nullptr, m, lvl1->id, make_bbox(1e39, 0.0, 1e39 + 1e24, 1.0), tile_px,
            false, false, false, &tmp_img));
    expect(!editor_render_level_image(
            nullptr, m, lvl1->id, make_bbox(NAN, 0.0, 1.0, 1.0), tile_px,
            false, false, false, &tmp_img));
    expect_eq(glad_glGetError(), editor_gl_no_error);

    // 2. Unlit without grid or non-print: green floor, no blue non-print object.
    locus_cleanup(image_free) struct image img_unlit = {0};
    require(editor_render_level_image(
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
    require(editor_render_level_image(
            nullptr, m, lvl1->id, bounds, tile_px,
            false, false, true, &img_np));
    struct rgba px_np_on = *image_at(&img_np, 192, 144);
    expect_gt(px_np_on.b, 180);
    expect_lt(px_np_on.g, 120);

    // 4. show_grid = true draws grid lines over the tile.
    locus_cleanup(image_free) struct image img_grid = {0};
    require(editor_render_level_image(
            nullptr, m, lvl1->id, bounds, tile_px,
            true, false, false, &img_grid));
    expect(editor_rects_differ(&img_unlit, &img_grid, make_rect(0, 0, 256, 192)));

    // 5. show_lighting = true renders bright spot near (4, 6) and dark far corner (13, 3).
    locus_cleanup(image_free) struct image img_lit = {0};
    require(editor_render_level_image(
            nullptr, m, lvl1->id, bounds, tile_px,
            false, true, false, &img_lit));
    expect_eq(glad_glGetError(), editor_gl_no_error);
    struct rgba px_lit_near = *image_at(&img_lit, 64, 96);
    struct rgba px_lit_far = *image_at(&img_lit, 208, 48);
    expect_gt(light_test_luma(px_lit_near), light_test_luma(px_lit_far) + 120U);

    // 6. Upper level with blur_below = true renders cleanly (unlit, lit export, and cached lit canvas)
    //    and always excludes non-printable layers from the blurred lower level.
    locus_cleanup(image_free) struct image img_blur = {0};
    require(editor_render_level_image(
            nullptr, m, lvl2, bounds, tile_px,
            false, false, true, &img_blur));
    expect_eq(glad_glGetError(), editor_gl_no_error);
    struct rgba blur_np_px = *image_at(&img_blur, 192, 144);
    expect_gt(blur_np_px.g, blur_np_px.b + 20);

    // Give lvl2 pitch-dark ambient & zero lights so any glow at (4, 6) must come from
    // lvl1's own lighting (and must not be double-lit/darkened by lvl2's ambient).
    struct map_light_env dark_upper = map_light_env_default();
    dark_upper.sun.enabled = false;
    dark_upper.ambient.out.enabled = true;
    dark_upper.ambient.out.intensity = 0.01f;
    dark_upper.ambient.out.color = make_rgba(10, 10, 15, 255);
    expect(session_set_level_lighting(lvl2, &dark_upper, str_lit("DarkUpper"), 0));

    locus_cleanup(image_free) struct image img_blur_lit = {0};
    require(editor_render_level_image(
            nullptr, m, lvl2, bounds, tile_px,
            false, true, false, &img_blur_lit));
    expect_eq(glad_glGetError(), editor_gl_no_error);
    struct rgba blur_near = *image_at(&img_blur_lit, 64, 96);
    struct rgba blur_far = *image_at(&img_blur_lit, 208, 48);
    expect_gt(light_test_luma(blur_near), light_test_luma(blur_far) + 45U);

    // Camera and zoom remained untouched by offscreen tile renders.
    expect_near(session_cam_center().x, cam_before.x, 1e-9);
    expect_near(session_cam_center().y, cam_before.y, 1e-9);
    expect_near(session_zoom(), zoom_before, 1e-9);

    // Live lit canvas with blur_below renders lvl1's lighting and caches across upper-level edits.
    struct editor *ed = chrome_state(chrome_view_editor);
    require_not_null(ed);
    expect(session_set_active_level(lvl2));
    session_set_lighting(true);
    session_set_grid(false);
    session_set_highlight_active(false);
    session_select_clear();
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(8.0, 6.0));
    engine_step();

    uint64_t blur_c0 = ed->blur.render_count;
    expect_gt(blur_c0, 0U);
    locus_cleanup(image_free) struct image live_blur = engine_capture();
    require(!image_is_nil(live_blur));
    struct pos p_near = editor_world_to_screen(make_pt(4.0, 6.0));
    struct pos p_far = editor_world_to_screen(make_pt(13.0, 3.0));
    struct rgba live_near = *image_at(&live_blur, (uint32_t) p_near.x, (uint32_t) p_near.y);
    struct rgba live_far = *image_at(&live_blur, (uint32_t) p_far.x, (uint32_t) p_far.y);
    expect_gt(light_test_luma(live_near), light_test_luma(live_far) + 45U);

    // Steady frame and upper-level entity/light edits reuse the cached blur target.
    engine_step();
    expect_eq(ed->blur.render_count, blur_c0);

    const struct map_level *lvl2_c = map_level_c(m, lvl2);
    require_not_null(lvl2_c);
    struct map_object upper_obj = map_object_default();
    upper_obj.pos = make_pt(12.0, 9.0);
    upper_obj.tint = make_rgba(220, 80, 220, 255);
    require(expect_ne(session_add_object(lvl2_c->active_layer, &upper_obj), map_id_nil));
    map_object_free(&upper_obj);
    engine_step();
    expect_eq(ed->blur.render_count, blur_c0);

    struct map_light upper_light = map_light_default(map_light_point);
    upper_light.pos = make_pt(12.0, 9.0);
    upper_light.radius.outer = 3.0f;
    upper_light.intensity = 1.0f;
    require(expect_ne(session_add_light(lvl2, &upper_light), map_id_nil));
    engine_step();
    expect_eq(ed->blur.render_count, blur_c0);

    // Small 0.5-cell pan stays inside the 1.5x overscan safe rect (0 blur re-renders,
    // visibly shifted pixels), while panning past the 25% margin re-anchors (+1 render).
    session_set_cam_center(make_pt(8.5, 6.0));
    engine_step();
    expect_eq(ed->blur.render_count, blur_c0);
    locus_cleanup(image_free) struct image live_blur_pan = engine_capture();
    require(!image_is_nil(live_blur_pan));
    expect(editor_rects_differ(&live_blur, &live_blur_pan, make_rect(100, 100, 400, 300)));

    session_set_cam_center(make_pt(12.5, 6.0));
    engine_step();
    expect_eq(ed->blur.render_count, blur_c0 + 1U);

    session_set_cam_center(make_pt(8.5, 6.0));
    session_undo();
    engine_step();
    expect_eq(ed->blur.render_count, blur_c0 + 2U);

    // Unlit live canvas blur_below also excludes lvl1's blue non-printable object at (12, 9).
    session_undo(); // remove upper_obj at (12, 9) so lvl1 (12, 9) shows through
    session_set_lighting(false);
    engine_step();
    locus_cleanup(image_free) struct image live_blur_unlit = engine_capture();
    require(!image_is_nil(live_blur_unlit));
    struct pos p_np = editor_world_to_screen(make_pt(12.0, 9.0));
    struct rgba live_np = *image_at(&live_blur_unlit, (uint32_t) p_np.x, (uint32_t) p_np.y);
    expect_gt(live_np.g, live_np.b + 20);

    // Toggling a lower layer's printable or visibility flag (session_topic_layers)
    // invalidates the cached ed->blur target while viewing lvl2.
    uint64_t blur_lyr = ed->blur.render_count;
    expect(session_set_layer_printable(np_layer, true));
    engine_step();
    expect_gt(ed->blur.render_count, blur_lyr);
    locus_cleanup(image_free) struct image live_blur_np_on = engine_capture();
    require(!image_is_nil(live_blur_np_on));
    struct rgba live_np_on = *image_at(&live_blur_np_on, (uint32_t) p_np.x, (uint32_t) p_np.y);
    expect_gt(live_np_on.b, live_np.b + 20);

    blur_lyr = ed->blur.render_count;
    expect(session_set_layer_printable(np_layer, false));
    engine_step();
    expect_gt(ed->blur.render_count, blur_lyr);

    blur_lyr = ed->blur.render_count;
    expect(session_set_layer_visible(print_layer, false));
    engine_step();
    expect_gt(ed->blur.render_count, blur_lyr);

    blur_lyr = ed->blur.render_count;
    expect(session_set_layer_visible(print_layer, true));
    engine_step();
    expect_gt(ed->blur.render_count, blur_lyr);

    // Restore lvl1 active before thumbnail check.
    expect(session_set_active_level(lvl1->id));
    engine_step();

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
    char dir_obj[PATH_MAX] = {0}, red_png[PATH_MAX] = {0}, bg_png[PATH_MAX] = {0};
    char on_png[PATH_MAX] = {0}, off_obj_png[PATH_MAX] = {0};
    char off_ptl_png[PATH_MAX] = {0}, off_scat_png[PATH_MAX] = {0};
    char off_cookie_png[PATH_MAX] = {0};
    test_join_path(root, sizeof(root), tmp.path, "root");
    test_join_path(cfg, sizeof(cfg), tmp.path, "assets.cfg");
    test_join_path(cache, sizeof(cache), tmp.path, "cache");
    test_join_path(dir_obj, sizeof(dir_obj), root, "objects/props");
    test_join_path(red_png, sizeof(red_png), dir_obj, "red_crate.png");
    test_join_path(bg_png, sizeof(bg_png), dir_obj, "blur_bg_green.png");
    test_join_path(on_png, sizeof(on_png), dir_obj, "on_crate.png");
    test_join_path(off_obj_png, sizeof(off_obj_png), dir_obj, "off_obj.png");
    test_join_path(off_ptl_png, sizeof(off_ptl_png), dir_obj, "off_ptl.png");
    test_join_path(off_scat_png, sizeof(off_scat_png), dir_obj, "off_scat.png");
    test_join_path(off_cookie_png, sizeof(off_cookie_png), dir_obj, "off_cookie.png");
    require(dir_create_all(make_str_cstr(dir_obj)));

    locus_cleanup(image_free) struct image red_img = image_new(32, 32);
    for (size_t i = 0; i < 32U * 32U; ++i) red_img.px[i] = make_rgba(240, 30, 30, 255);
    locus_cleanup(image_buf_free) struct image_buf png_buf = image_encode(
            &red_img, (struct image_opts) { .format = image_format_png, .lossless = true });
    require(png_buf.data);
    test_write_file(test_loc_here(), red_png, png_buf.data, png_buf.len);
    test_write_file(test_loc_here(), on_png, png_buf.data, png_buf.len);
    test_write_file(test_loc_here(), off_obj_png, png_buf.data, png_buf.len);
    test_write_file(test_loc_here(), off_ptl_png, png_buf.data, png_buf.len);
    test_write_file(test_loc_here(), off_scat_png, png_buf.data, png_buf.len);
    test_write_file(test_loc_here(), off_cookie_png, png_buf.data, png_buf.len);

    locus_cleanup(image_free) struct image green_img = image_new(32, 32);
    for (size_t i = 0; i < 32U * 32U; ++i) green_img.px[i] = make_rgba(30, 235, 50, 255);
    locus_cleanup(image_buf_free) struct image_buf green_buf = image_encode(
            &green_img, (struct image_opts) { .format = image_format_png, .lossless = true });
    require(green_buf.data);
    test_write_file(test_loc_here(), bg_png, green_buf.data, green_buf.len);

    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(400, 400),
        .no_msaa = true,
    });
    chrome_set_level_renderer(editor_render_level_image, nullptr);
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
    require(editor_render_level_image(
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
    require(editor_render_level_image(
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
    require(editor_render_level_image(
            nullptr, m, lvl->id, bounds, make_dim(128, 128),
            false, true, false, &lit_miss));

    // Sample outside missing object's [0.5..1.5]x[2.5..3.5] bounds in shadow direction (+X: x in [56..96], y in [84..108]).
    expect(!editor_rects_differ(&lit_base, &lit_miss, make_rect(56, 84, 32, 24)));

    // 4. Off-screen objects, portals, and scatter items must NOT enqueue GPU canvas textures.
    require(session_resize_map(0, 0, 16 - m->grid.w, 16 - m->grid.h));
    asset_id on_id = assets_uri_id(str_lit("fs:default/objects/props/on_crate.png"));
    asset_id off_obj_id = assets_uri_id(str_lit("fs:default/objects/props/off_obj.png"));
    asset_id off_ptl_id = assets_uri_id(str_lit("fs:default/objects/props/off_ptl.png"));
    asset_id off_scat_id = assets_uri_id(str_lit("fs:default/objects/props/off_scat.png"));
    asset_id off_cookie_id = assets_uri_id(str_lit("fs:default/objects/props/off_cookie.png"));

    struct map_light off_lt = map_light_default(map_light_point);
    off_lt.pos = make_pt(14.5, 14.5);
    off_lt.radius.outer = 1.5f;
    off_lt.radius.core = 0.5f;
    map_asset_ref_set(&off_lt.cookie, str_lit("fs:default/objects/props/off_cookie.png"), 0, 0);
    require(expect_ne(session_add_light(lvl->id, &off_lt), map_id_nil));
    map_light_free(&off_lt);

    struct map_object on_obj = map_object_default();
    on_obj.pos = make_pt(2.0, 2.0);
    map_asset_ref_set(&on_obj.asset, str_lit("fs:default/objects/props/on_crate.png"), 0, 0);
    require(expect_ne(session_add_object(layer, &on_obj), map_id_nil));
    map_object_free(&on_obj);

    struct map_object off_obj = map_object_default();
    off_obj.pos = make_pt(14.0, 14.0);
    map_asset_ref_set(&off_obj.asset, str_lit("fs:default/objects/props/off_obj.png"), 0, 0);
    require(expect_ne(session_add_object(layer, &off_obj), map_id_nil));
    map_object_free(&off_obj);

    struct map_portal off_ptl = map_portal_default();
    off_ptl.pos = make_pt(14.0, 10.0);
    map_asset_ref_set(&off_ptl.asset, str_lit("fs:default/objects/props/off_ptl.png"), 0, 0);
    require(expect_ne(session_add_portal(layer, &off_ptl), map_id_nil));
    map_portal_free(&off_ptl);

    struct map_area scat_area = map_area_default();
    struct map_curve scat_ring = {0};
    require(map_area_shape_rect(make_pt(10.0, 10.0), make_pt(15.0, 15.0), &scat_ring));
    require(expect_ne(map_area_add_ring(&scat_area, &scat_ring), map_area_ring_nil));
    map_curve_free(&scat_ring);
    map_id scat_aid = session_add_area(lvl->id, &scat_area);
    map_area_free(&scat_area);
    require(expect_ne(scat_aid, map_id_nil));

    struct map_area_op scat_op = map_area_op_default(map_area_op_scatter);
    scat_op.scatter.density = 2.0;
    struct map_scatter_entry entry = { .weight = 1.0 };
    map_asset_ref_set(&entry.asset, str_lit("fs:default/objects/props/off_scat.png"), 0, 0);
    arr_push(&scat_op.scatter.palette, entry);
    require(expect_ne(session_add_area_op(scat_aid, layer, &scat_op), map_id_nil));
    map_area_op_free(&scat_op);

    // Render only [0..4]x[0..4] via export scope: on_id renders synchronously into
    // cull_tile without polluting lru.canvas, and off_* remain uncached.
    uint32_t canvas_before = assets_db_gpu_stats(db).canvas.count;
    locus_cleanup(image_free) struct image cull_tile = {0};
    require(editor_render_level_image(
            nullptr, m, lvl->id, make_bbox(0.0, 0.0, 4.0, 4.0), make_dim(128, 128),
            false, false, false, &cull_tile));
    struct rgba px_on = *image_at(&cull_tile, 64, 64);
    expect_gt(px_on.r, 180);
    expect_lt(px_on.g, 80);
    expect_eq(assets_db_gpu_stats(db).canvas.count, canvas_before);

    // Live canvas zoomed on (2, 2) with lighting on enqueues only on_id,
    // never off_obj/off_ptl/off_scat/off_cookie.
    session_set_lighting(true);
    session_set_cam_center(make_pt(2.0, 2.0));
    session_set_zoom(2.0);
    engine_step();
    chrome_drain_assets();

    struct assets_tex t_on = assets_db_tex_get(db, on_id);
    expect_ne(t_on.tex, 0U);
    expect(!t_on.pending);

    struct assets_tex t_off_obj = assets_db_tex_get(db, off_obj_id);
    expect_eq(t_off_obj.tex, 0U);
    expect(t_off_obj.pending);

    struct assets_tex t_off_ptl = assets_db_tex_get(db, off_ptl_id);
    expect_eq(t_off_ptl.tex, 0U);
    expect(t_off_ptl.pending);

    struct assets_tex t_off_scat = assets_db_tex_get(db, off_scat_id);
    expect_eq(t_off_scat.tex, 0U);
    expect(t_off_scat.pending);

    // Non-enqueuing peek must see off_cookie as unloaded without starting a decode.
    struct assets_tex t_peek_cold = assets_db_tex_peek(db, off_cookie_id);
    expect_eq(t_peek_cold.tex, 0U);
    expect(!t_peek_cold.pending);

    struct assets_tex t_off_cookie = assets_db_tex_get(db, off_cookie_id);
    expect_eq(t_off_cookie.tex, 0U);
    expect(t_off_cookie.pending);

    sys_ts deadline = sys_now() + 5 * sys_sec;
    while (assets_db_pending(db) && sys_now() < deadline) {
        sys_sleep_until(sys_now() + 2 * sys_msec);
        (void) assets_db_poll(db);
    }

    // Once off_cookie is resident, panning to (14.5, 14.5) and back to (2.0, 2.0)
    // must keep its cookie bound via assets_db_tex_peek() (stable cookie.hash,
    // no pan-out tile invalidation or unmasked rebake).
    session_set_cam_center(make_pt(14.5, 14.5));
    engine_step();
    engine_step();
    struct editor *ed_lt = chrome_state(chrome_view_editor);
    require_not_null(ed_lt);
    uint64_t cookie_hash_at_lt = ed_lt->light.last.src.cookie.hash;
    expect_ne(cookie_hash_at_lt, 0ULL);

    session_set_cam_center(make_pt(2.0, 2.0));
    engine_step();
    expect_eq(ed_lt->light.last.src.cookie.hash, cookie_hash_at_lt);
    session_set_lighting(false);

    // 5. Overhanging lit export tile preserves unlit canvas.bg outside map bounds.
    struct map_light_env dark_env = map_light_env_default();
    dark_env.ambient.out.enabled = true;
    dark_env.ambient.out.color = make_rgba(10, 10, 15, 255);
    dark_env.ambient.out.intensity = 0.05f;
    dark_env.sun.enabled = false;
    expect(session_set_level_lighting(lvl->id, &dark_env, str_lit("Night"), 0));

    locus_cleanup(image_free) struct image overhang_unlit = {0};
    locus_cleanup(image_free) struct image overhang_lit = {0};
    struct bbox overhang_box = make_bbox(-2.0, -2.0, 2.0, 2.0);
    require(editor_render_level_image(
            nullptr, m, lvl->id, overhang_box, make_dim(64, 64),
            false, false, false, &overhang_unlit));
    require(editor_render_level_image(
            nullptr, m, lvl->id, overhang_box, make_dim(64, 64),
            false, true, false, &overhang_lit));
    struct rgba bg_unlit = *image_at(&overhang_unlit, 8, 8);
    struct rgba bg_lit = *image_at(&overhang_lit, 8, 8);
    expect_eq(bg_lit.r, bg_unlit.r);
    expect_eq(bg_lit.g, bg_unlit.g);
    expect_eq(bg_lit.b, bg_unlit.b);
    expect_eq(bg_lit.a, 255);

    // 6. Opening directly on level 2 with blur_below refreshes once level 1's async bg texture loads.
    struct map_light_env bright_env = map_light_env_default();
    bright_env.sun.enabled = false;
    bright_env.ambient.out.enabled = true;
    bright_env.ambient.out.color = rgba_white();
    bright_env.ambient.out.intensity = 1.0f;
    expect(session_set_level_lighting(lvl->id, &bright_env, str_lit("Bright"), 0));
    expect(session_set_level_bg(
            lvl->id, str_lit("fs:default/objects/props/blur_bg_green.png"),
            32, 32, 1.0, rgba_white(), false, 0));

    map_id upper_id = session_add_level(str_lit("UpperAsync"), 1);
    require(expect_ne(upper_id, map_id_nil));
    expect(session_set_level_bg(upper_id, str_nil(), 0, 0, 1.0, rgba_white(), true, 0));
    expect(session_set_active_level(upper_id));
    session_set_lighting(true);
    session_set_grid(false);
    session_set_cam_center(make_pt(8.0, 8.0));
    session_set_zoom(1.0);

    // First frame starts async decode for lvl1's green bg texture (not cached in GPU LRU yet).
    engine_step();
    struct editor *ed = chrome_state(chrome_view_editor);
    require_not_null(ed);
    uint64_t blur_before = ed->blur.render_count;
    expect_gt(blur_before, 0U);

    // Drain async texture upload and step without moving camera -> blur cache must refresh!
    chrome_drain_assets();
    engine_step();
    expect_gt(ed->blur.render_count, blur_before);
    uint64_t blur_after = ed->blur.render_count;
    expect(!ed->blur.cache.had_pending);

    locus_cleanup(image_free) struct image loaded_blur = engine_capture();
    require(!image_is_nil(loaded_blur));
    struct pos bg_sample = editor_world_to_screen(make_pt(8.0, 8.0));
    struct rgba bg_px = *image_at(&loaded_blur, (uint32_t) bg_sample.x, (uint32_t) bg_sample.y);
    expect_gt(bg_px.g, 120);
    expect_gt(bg_px.g, bg_px.r + 60);

    // Subsequent steady frame reuses cached blur without re-rendering.
    engine_step();
    expect_eq(ed->blur.render_count, blur_after);

    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
}

static void export_test_check_parity(
        struct test_loc loc, const char *label,
        struct image *live, struct rect cv,
        struct image *exp, struct rect inner_screen, uint8_t max_tol)
{
    uint32_t max_diff = 0;
    size_t mismatches = 0;
    unit first_x = 0, first_y = 0;
    struct rgba first_live = {0}, first_exp = {0};

    for (unit y = inner_screen.y; y < inner_screen.y + inner_screen.h; ++y) {
        for (unit x = inner_screen.x; x < inner_screen.x + inner_screen.w; ++x) {
            struct rgba a = *image_at(live, (uint32_t) x, (uint32_t) y);
            struct rgba b = *image_at(exp, (uint32_t) (x - cv.x), (uint32_t) (y - cv.y));
            uint32_t dr = (uint32_t) abs((int) a.r - (int) b.r);
            uint32_t dg = (uint32_t) abs((int) a.g - (int) b.g);
            uint32_t db = (uint32_t) abs((int) a.b - (int) b.b);
            uint32_t da = (uint32_t) abs((int) a.a - (int) b.a);
            uint32_t d = locus_max(locus_max(dr, dg), locus_max(db, da));
            if (d > max_diff) max_diff = d;
            if (d > max_tol) {
                if (!mismatches) {
                    first_x = x;
                    first_y = y;
                    first_live = a;
                    first_exp = b;
                }
                mismatches++;
            }
        }
    }

    (void) test_record_bool_f(loc, mismatches == 0, "mismatches == 0",
            "%s: %zu px diverged (max_diff=%u > tol=%u) at (%lld,%lld): "
            "live=(%u,%u,%u,%u) exp=(%u,%u,%u,%u)",
            label, mismatches, max_diff, max_tol,
            (long long) first_x, (long long) first_y,
            first_live.r, first_live.g, first_live.b, first_live.a,
            first_exp.r, first_exp.g, first_exp.b, first_exp.a);
}

static void t_editor_render_export_parity(void)
{
    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(640, 480),
        .no_msaa = true,
    });
    chrome_set_level_renderer(editor_render_level_image, nullptr);
    chrome_hide(chrome_view_tool);
    test_stderr_clear();

    // Pin live lighting quality to High (1.0x) so live canvas matches full-res export.
    struct map_prefs_cfg prefs = *session_prefs();
    prefs.light_quality = map_light_quality_high;
    require(session_apply_prefs((struct session_prefs_update) { .prefs = &prefs }));

    struct map *m = session_map();
    require_not_null(m);
    require(session_resize_map(0, 0, 12 - m->grid.w, 8 - m->grid.h));
    struct map_grid g = m->grid;
    g.kind = map_grid_square;
    g.visible = true;
    g.color = make_rgba(255, 255, 255, 180);
    expect(session_set_grid_props(&g, 0));

    struct map_level *lvl1 = map_active_level(m);
    require_not_null(lvl1);
    map_id print_layer = lvl1->active_layer;

    locus_cleanup(map_layer_def_free) struct map_layer_def shadow_def = {
        .name = strbuf_from(str_lit("Raised")),
        .visible = true,
        .printable = true,
        .shadow_h = 1.5,
    };
    map_id shadow_layer = session_add_layer(lvl1->id, &shadow_def, lvl1->layers.len);
    require(expect_ne(shadow_layer, map_id_nil));

    locus_cleanup(map_layer_def_free) struct map_layer_def np_def = {
        .name = strbuf_from(str_lit("GM")),
        .visible = true,
        .printable = false,
        .shadow_h = 0.0,
    };
    map_id np_layer = session_add_layer(lvl1->id, &np_def, lvl1->layers.len);
    require(expect_ne(np_layer, map_id_nil));

    require(expect_ne(export_test_add_rect_floor(
            lvl1->id, print_layer, make_pt(1.0, 1.0), make_pt(11.0, 7.0),
            make_rgba(65, 175, 95, 255)), map_id_nil));

    // Painted Terrain Brush masks on shadow_h == 0 and shadow_h > 0 layers.
    struct map_brush floor_br = map_brush_default();
    floor_br.tint = make_rgba(110, 145, 210, 255);
    map_id br0 = session_brush_stroke_begin(print_layer, map_id_nil, &floor_br, false);
    map_brush_free(&floor_br);
    require(expect_ne(br0, map_id_nil));
    struct map_brush_dab br_dab = {
        .mode = map_brush_paint, .radius = 0.9, .softness = 0.35, .strength = 1.0,
    };
    require(session_brush_stroke_dab(make_pt(3.0, 2.2), &br_dab));
    require(expect_ne(session_brush_stroke_commit(str_lit("Paint Floor")), hist_id_nil));

    struct map_brush raised_br = map_brush_default();
    raised_br.tint = make_rgba(180, 120, 80, 255);
    map_id br1 = session_brush_stroke_begin(shadow_layer, map_id_nil, &raised_br, false);
    map_brush_free(&raised_br);
    require(expect_ne(br1, map_id_nil));
    require(session_brush_stroke_dab(make_pt(6.2, 2.4), &br_dab));
    require(expect_ne(session_brush_stroke_commit(str_lit("Paint Raised")), hist_id_nil));

    // Shadow-casting wall and printable object + non-printable GM object.
    struct map_wall wall = map_wall_default();
    map_curve_push(&wall.curve, make_pt(4.5, 2.0));
    map_curve_push(&wall.curve, make_pt(4.5, 6.0));
    require(expect_ne(session_add_wall(print_layer, &wall), map_id_nil));
    map_wall_free(&wall);

    struct map_object obj = map_object_default();
    obj.pos = make_pt(7.0, 4.0);
    obj.tint = make_rgba(210, 140, 60, 255);
    obj.scale = 1.2;
    require(expect_ne(session_add_object(print_layer, &obj), map_id_nil));
    map_object_free(&obj);

    struct map_object np_obj = map_object_default();
    np_obj.pos = make_pt(9.5, 5.5);
    np_obj.tint = make_rgba(50, 110, 240, 255);
    np_obj.scale = 1.0;
    require(expect_ne(session_add_object(np_layer, &np_obj), map_id_nil));
    map_object_free(&np_obj);

    // Night ambient + warm point light casting a shadow across the wall.
    struct map_light_env env = map_light_env_default();
    env.sun.enabled = false;
    env.ambient.out.enabled = true;
    env.ambient.out.intensity = 0.08f;
    env.ambient.out.color = make_rgba(30, 40, 70, 255);
    expect(session_set_level_lighting(lvl1->id, &env, str_lit("Night"), 0));

    struct map_light pt_light = map_light_default(map_light_point);
    pt_light.pos = make_pt(2.5, 4.0);
    pt_light.z = 2.0f;
    pt_light.radius.outer = 5.5f;
    pt_light.radius.core = 1.5f;
    pt_light.intensity = 1.8f;
    pt_light.color.center = make_rgba(255, 210, 140, 255);
    pt_light.color.edge = make_rgba(255, 160, 80, 255);
    require(expect_ne(session_add_light(lvl1->id, &pt_light), map_id_nil));

    // Upper level with blur_below and dark ambient so blurred lvl1 shines through.
    map_id lvl2 = session_add_level(str_lit("Upper"), 1);
    require(expect_ne(lvl2, map_id_nil));
    expect(session_set_level_bg(lvl2, str_nil(), 0, 0, 1.0, rgba_white(), true, 0));
    struct map_light_env dark_upper = map_light_env_default();
    dark_upper.sun.enabled = false;
    dark_upper.ambient.out.enabled = true;
    dark_upper.ambient.out.intensity = 0.02f;
    dark_upper.ambient.out.color = make_rgba(12, 12, 18, 255);
    expect(session_set_level_lighting(lvl2, &dark_upper, str_lit("DarkUpper"), 0));

    session_set_tool(session_tool_brush);
    session_select_clear();
    session_set_highlight_active(false);
    session_set_coords_on_cursor(false);
    session_set_ruler(false);
    session_set_zoom(0.75);
    session_set_cam_center(make_pt(6.0, 4.0));
    expect(session_set_active_level(lvl1->id));
    engine_step();

    struct rect cv = editor_canvas_rect();
    require(cv.w > 64 && cv.h > 64);
    double ppc = editor_px_per_cell();
    struct pt cam = session_cam_center();
    double cw = (double) cv.w / ppc;
    double ch = (double) cv.h / ppc;
    struct bbox world_rect = make_bbox(
            cam.x - 0.5 * cw, cam.y - 0.5 * ch,
            cam.x + 0.5 * cw, cam.y + 0.5 * ch);

    struct pos fp0 = editor_world_to_screen(make_pt(0.0, 0.0));
    struct pos fp1 = editor_world_to_screen(make_pt((double) m->grid.w, (double) m->grid.h));
    struct rect inner_screen = rect_intersect(cv, make_rect(
            fp0.x + 4, fp0.y + 4,
            locus_max(fp1.x - fp0.x - 8, (unit) 0),
            locus_max(fp1.y - fp0.y - 8, (unit) 0)));
    require(inner_screen.w > 64 && inner_screen.h > 64);

    // 1. Level 1 unlit (grid + non-print): live canvas == export tile.
    session_set_lighting(false);
    session_set_grid(true);
    engine_step();
    locus_cleanup(image_free) struct image live_unlit = engine_capture();
    locus_cleanup(image_free) struct image exp_unlit = {0};
    require(editor_render_level_image(
            nullptr, m, lvl1->id, world_rect, rect_dim(cv),
            true, false, true, &exp_unlit));
    export_test_check_parity(
            test_loc_here(), "lvl1 unlit", &live_unlit, cv, &exp_unlit, inner_screen, 1);

    // 2. Level 1 lit (grid + non-print, 1.0x light scale):
    //    - At zoom = 0.75 (48 ppc export vs 64 ppc Po2 live tile cache + world-locked IGN),
    //      the ~0.5 px caster silhouette ring on br1 shifts by a sub-texel, while >99.5% of
    //      the canvas (and all floor/wall/object samples) agree within tol = 2.
    //    - At zoom = 1.0 (64 ppc matching tile bucket k = 0) with denoise smoothing IGN phase,
    //      live canvas matches untiled export pixel-for-pixel (mismatches == 0, tol = 2).
    session_set_lighting(true);
    session_set_grid(true);
    engine_step();
    locus_cleanup(image_free) struct image live_lit = engine_capture();
    locus_cleanup(image_free) struct image exp_lit = {0};
    require(editor_render_level_image(
            nullptr, m, lvl1->id, world_rect, rect_dim(cv),
            true, true, true, &exp_lit));
    size_t lit_div = 0;
    size_t lit_tot = (size_t) inner_screen.w * (size_t) inner_screen.h;
    for (unit y = inner_screen.y; y < inner_screen.y + inner_screen.h; ++y) {
        for (unit x = inner_screen.x; x < inner_screen.x + inner_screen.w; ++x) {
            struct rgba a = *image_at(&live_lit, (uint32_t) x, (uint32_t) y);
            struct rgba b = *image_at(&exp_lit, (uint32_t) (x - cv.x), (uint32_t) (y - cv.y));
            uint32_t d = locus_max(
                    locus_max((uint32_t) abs((int) a.r - (int) b.r),
                              (uint32_t) abs((int) a.g - (int) b.g)),
                    locus_max((uint32_t) abs((int) a.b - (int) b.b),
                              (uint32_t) abs((int) a.a - (int) b.a)));
            if (d > 2U) lit_div++;
        }
    }
    expect_lt(lit_div * 200U, lit_tot);

    struct map_light_env env_denoise = env;
    env_denoise.shadows.denoise_shadows = true;
    expect(session_set_level_lighting(lvl1->id, &env_denoise, str_lit("NightDenoise"), 0));
    session_set_zoom(1.0);
    engine_step();
    double ppc_1x = editor_px_per_cell();
    double cw_1x = (double) cv.w / ppc_1x;
    double ch_1x = (double) cv.h / ppc_1x;
    struct bbox world_1x = make_bbox(
            cam.x - 0.5 * cw_1x, cam.y - 0.5 * ch_1x,
            cam.x + 0.5 * cw_1x, cam.y + 0.5 * ch_1x);
    struct pos fp0_1x = editor_world_to_screen(make_pt(0.0, 0.0));
    struct pos fp1_1x = editor_world_to_screen(make_pt((double) m->grid.w, (double) m->grid.h));
    struct rect inner_1x = rect_intersect(cv, make_rect(
            fp0_1x.x + 4, fp0_1x.y + 4,
            locus_max(fp1_1x.x - fp0_1x.x - 8, (unit) 0),
            locus_max(fp1_1x.y - fp0_1x.y - 8, (unit) 0)));
    locus_cleanup(image_free) struct image live_1x = engine_capture();
    locus_cleanup(image_free) struct image exp_1x = {0};
    require(editor_render_level_image(
            nullptr, m, lvl1->id, world_1x, rect_dim(cv),
            true, true, true, &exp_1x));
    export_test_check_parity(
            test_loc_here(), "lvl1 lit 1.0x", &live_1x, cv, &exp_1x, inner_1x, 2);

    expect(session_set_level_lighting(lvl1->id, &env, str_lit("Night"), 0));
    session_set_zoom(0.75);

    // 3. Level 2 unlit blur-below with grid enabled: lower level must NOT bake grid lines
    //    into the blurred target, and live canvas must match export.
    struct editor *ed = chrome_state(chrome_view_editor);
    require_not_null(ed);
    expect(session_set_active_level(lvl2));
    session_set_lighting(false);
    session_set_grid(true);
    engine_step();
    uint64_t blur_c = ed->blur.render_count;
    expect_gt(blur_c, 0U);

    locus_cleanup(image_free) struct image live_blur_unlit = engine_capture();
    locus_cleanup(image_free) struct image exp_blur_unlit = {0};
    require(editor_render_level_image(
            nullptr, m, lvl2, world_rect, rect_dim(cv),
            true, false, true, &exp_blur_unlit));
    export_test_check_parity(
            test_loc_here(), "lvl2 blur unlit+grid",
            &live_blur_unlit, cv, &exp_blur_unlit, inner_screen, 1);

    // Toggling grid must not invalidate the unlit blur cache.
    session_set_grid(false);
    engine_step();
    expect_eq(ed->blur.render_count, blur_c);

    // 4. Level 2 lit blur-below: live canvas == export tile.
    session_set_lighting(true);
    session_set_grid(false);
    engine_step();
    locus_cleanup(image_free) struct image live_blur_lit = engine_capture();
    locus_cleanup(image_free) struct image exp_blur_lit = {0};
    require(editor_render_level_image(
            nullptr, m, lvl2, world_rect, rect_dim(cv),
            false, true, true, &exp_blur_lit));
    export_test_check_parity(
            test_loc_here(), "lvl2 blur lit",
            &live_blur_lit, cv, &exp_blur_lit, inner_screen, 2);

    expect_eq(glad_glGetError(), editor_gl_no_error);
    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
}

static void t_editor_render_export_blur_seam_and_hex_grid(void);

static void t_editor_render_bundle_thumb_cold_lru(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_bundle_cold_XXXXXX");
    require(tmp.ok);

    char root[PATH_MAX] = {0}, cfg[PATH_MAX] = {0}, cache[PATH_MAX] = {0};
    test_join_path(root, sizeof(root), tmp.path, "root");
    test_join_path(cfg, sizeof(cfg), tmp.path, "assets.cfg");
    test_join_path(cache, sizeof(cache), tmp.path, "cache");
    area_test_write_tex(root, "objects/props/bundle_crate.png", 64, make_rgba(240, 60, 45, 255));

    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(320, 240),
        .no_msaa = true,
    });
    test_stderr_clear();

    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = make_str_cstr(cfg),
        .cache_dir = make_str_cstr(cache),
        .default_root = make_str_cstr(root),
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));
    session_set_assets_db(db);

    // Canvas LRU must start cold (0 entries) before calling editor_render_bundle_thumb().
    expect_eq(assets_db_gpu_stats(db).canvas.count, 0U);

    locus_cleanup(map_bundle_free) struct map_bundle bundle = {0};
    struct map_bundle_item *it = arr_add(&bundle.items);
    it->kind = map_kind_object;
    it->local_id = 1;
    it->object = map_object_default();
    it->object.pos = make_pt(0.0, 0.0);
    it->object.scale = 1.0;
    map_asset_ref_set(&it->object.asset,
            str_lit("fs:default/objects/props/bundle_crate.png"), 64, 64);
    bundle.dim.w = 1.0;
    bundle.dim.h = 1.0;

    locus_cleanup(image_free) struct image thumb = editor_render_bundle_thumb(&bundle, 128);
    require(!image_is_nil(thumb));
    expect_eq(thumb.w, 128U);
    expect_eq(thumb.h, 128U);

    struct rgba center = *image_at(&thumb, 64, 64);
    expect_gt(center.r, 180);
    expect_lt(center.g, 90);
    expect_gt(center.a, 200);
    expect_eq(assets_db_gpu_stats(db).canvas.count, 0U);

    expect_eq(glad_glGetError(), editor_gl_no_error);
    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
    t_editor_render_export_blur_seam_and_hex_grid();
}

static void t_editor_render_export_blur_seam_and_hex_grid(void)
{
    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(640, 480),
        .no_msaa = true,
    });
    test_stderr_clear();

    struct map *m = session_map();
    require_not_null(m);
    require(session_resize_map(0, 0, 16 - m->grid.w, 12 - m->grid.h));
    struct map_level *lvl1 = map_active_level(m);
    require_not_null(lvl1);

    // Contrasting floor halves meeting directly at the tile seam x = 8.0.
    require(expect_ne(export_test_add_rect_floor(
            lvl1->id, lvl1->active_layer, make_pt(0.0, 0.0), make_pt(8.0, 12.0),
            make_rgba(20, 35, 120, 255)), map_id_nil));
    require(expect_ne(export_test_add_rect_floor(
            lvl1->id, lvl1->active_layer, make_pt(8.0, 0.0), make_pt(16.0, 12.0),
            make_rgba(245, 225, 45, 255)), map_id_nil));

    struct map_light_env env = map_light_env_default();
    env.sun.enabled = false;
    env.ambient.out.enabled = true;
    env.ambient.out.intensity = 0.35f;
    env.ambient.out.color = rgba_white();
    expect(session_set_level_lighting(lvl1->id, &env, str_lit("Flat"), 0));

    struct map_light pt = map_light_default(map_light_point);
    pt.pos = make_pt(9.0, 6.0);
    pt.z = 1.5f;
    pt.radius.outer = 5.0f;
    pt.radius.core = 1.0f;
    pt.intensity = 1.6f;
    pt.color.center = make_rgba(255, 240, 200, 255);
    pt.color.edge = make_rgba(255, 180, 100, 255);
    require(expect_ne(session_add_light(lvl1->id, &pt), map_id_nil));
    map_light_free(&pt);

    map_id lvl2 = session_add_level(str_lit("UpperBlur"), 1);
    require(expect_ne(lvl2, map_id_nil));
    expect(session_set_level_bg(lvl2, str_nil(), 0, 0, 1.0, rgba_white(), true, 0));

    // 1. Finding 3: Full-image vs two-tile blur_below export must match at seam x = 8.0.
    for (int lit = 0; lit <= 1; ++lit) {
        locus_cleanup(image_free) struct image full = {0};
        locus_cleanup(image_free) struct image left = {0};
        locus_cleanup(image_free) struct image right = {0};
        require(editor_render_level_image(
                nullptr, m, lvl2, make_bbox(0.0, 0.0, 16.0, 12.0), make_dim(512, 384),
                false, lit != 0, true, &full));
        require(editor_render_level_image(
                nullptr, m, lvl2, make_bbox(0.0, 0.0, 8.0, 12.0), make_dim(256, 384),
                false, lit != 0, true, &left));
        require(editor_render_level_image(
                nullptr, m, lvl2, make_bbox(8.0, 0.0, 16.0, 12.0), make_dim(256, 384),
                false, lit != 0, true, &right));

        uint32_t max_seam_diff = 0U;
        for (uint32_t y = 16; y < 368; ++y) {
            for (uint32_t dx = 0; dx < 6; ++dx) {
                uint32_t lx = 250U + dx;
                struct rgba la = *image_at(&left, lx, y);
                struct rgba lf = *image_at(&full, lx, y);
                uint32_t dl = locus_max(
                        locus_max((uint32_t) abs((int) la.r - (int) lf.r),
                                  (uint32_t) abs((int) la.g - (int) lf.g)),
                        (uint32_t) abs((int) la.b - (int) lf.b));
                if (dl > max_seam_diff) max_seam_diff = dl;

                uint32_t rx = dx;
                struct rgba ra = *image_at(&right, rx, y);
                struct rgba rf = *image_at(&full, 256U + rx, y);
                uint32_t dr = locus_max(
                        locus_max((uint32_t) abs((int) ra.r - (int) rf.r),
                                  (uint32_t) abs((int) ra.g - (int) rf.g)),
                        (uint32_t) abs((int) ra.b - (int) rf.b));
                if (dr > max_seam_diff) max_seam_diff = dr;
            }
        }
        expect_le(max_seam_diff, 2U);
    }

    // 2. Finding 6: Hex grid above 16384 cells renders at s = 8.0 and cuts off below 8.0.
    require(session_resize_map(0, 0, 160 - m->grid.w, 140 - m->grid.h));
    struct map_grid hg = m->grid;
    hg.kind = map_grid_hex_pointy;
    hg.visible = true;
    hg.line = map_grid_line_solid;
    hg.color = make_rgba(255, 255, 255, 255);
    expect(session_set_grid_props(&hg, 0));

    locus_cleanup(image_free) struct image hex_on = {0};
    require(editor_render_level_image(
            nullptr, m, lvl1->id, make_bbox(0.0, 0.0, 160.0, 140.0), make_dim(1280, 1120),
            true, false, false, &hex_on));
    size_t bright_on = 0;
    for (uint32_t y = 360; y < 760; ++y) {
        for (uint32_t x = 400; x < 880; ++x) {
            struct rgba px = *image_at(&hex_on, x, y);
            if (px.r > 180 && px.g > 180 && px.b > 180) bright_on++;
        }
    }
    expect_gt(bright_on, 1000U);

    locus_cleanup(image_free) struct image hex_off = {0};
    require(editor_render_level_image(
            nullptr, m, lvl1->id, make_bbox(0.0, 0.0, 160.0, 140.0), make_dim(1264, 1106),
            true, false, false, &hex_off));
    size_t bright_off = 0;
    for (uint32_t y = 350; y < 750; ++y) {
        for (uint32_t x = 390; x < 870; ++x) {
            struct rgba px = *image_at(&hex_off, x, y);
            if (px.r > 180 && px.g > 180 && px.b > 180) bright_off++;
        }
    }
    expect_eq(bright_off, 0U);

    expect_eq(glad_glGetError(), editor_gl_no_error);
    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
}
