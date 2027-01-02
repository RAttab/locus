/* brush_tool_test.c
   Rémi Attab (remi.attab@gmail.com), 28 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void brush_test_write_tex(
        const char *root, const char *rel, uint32_t sz, struct rgba col)
{
    locus_cleanup(strbuf_free) struct strbuf p = {0};
    path_join(&p, make_str_cstr(root), make_str_cstr(rel));
    require(dir_create_all(path_parent(strbuf_str(&p))));

    locus_cleanup(image_free) struct image img = image_new(sz, sz);
    for (size_t i = 0; i < (size_t) sz * (size_t) sz; ++i)
        img.px[i] = col;
    locus_cleanup(image_buf_free) struct image_buf png = image_encode(
            &img, (struct image_opts) { .format = image_format_png, .lossless = true });
    require(png.data);
    test_write_file(test_loc_here(), strbuf_cstr(&p), png.data, png.len);
}

static uint64_t brush_test_sum_alpha(const struct map_brush *br)
{
    uint64_t sum = 0;
    for (size_t i = 0; i < br->chunks.len; ++i) {
        const struct map_brush_chunk *c = br->chunks.v[i];
        for (size_t j = 0; j < map_brush_chunk_bytes; ++j)
            sum += c->px[j];
    }
    return sum;
}

static struct ui_button *brush_test_btn(struct ui_panel *tp, const char *id)
{
    struct ui_button *b = (struct ui_button *) ui_layout_find_id(
            &tp->layout, make_str_cstr(id));
    (void) expect_not_null(b);
    return b;
}

static struct ui_slider *brush_test_slider(struct ui_panel *tp, const char *id)
{
    struct ui_slider *s = (struct ui_slider *) ui_layout_find_id(
            &tp->layout, make_str_cstr(id));
    (void) expect_not_null(s);
    return s;
}


// -----------------------------------------------------------------------------
// 1. Terrain Brush (B) tool workflow, wheel, strokes, masks & material props
// -----------------------------------------------------------------------------

static void t_editor_brush_tool_workflow(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_brush_tool_XXXXXX");
    require(tmp.ok);

    char root[PATH_MAX] = {0}, cfg[PATH_MAX] = {0}, cache[PATH_MAX] = {0};
    test_join_path(root, sizeof(root), tmp.path, "root");
    test_join_path(cfg, sizeof(cfg), tmp.path, "assets.cfg");
    test_join_path(cache, sizeof(cache), tmp.path, "cache");
    brush_test_write_tex(root, "textures/terrain/moss.png", 32, make_rgba(60, 170, 70, 255));
    brush_test_write_tex(root, "textures/terrain/slate.png", 32, make_rgba(120, 130, 145, 255));

    editor_test_begin();
    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = make_str_cstr(cfg),
        .cache_dir = make_str_cstr(cache),
        .default_root = make_str_cstr(root),
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));
    session_set_assets_db(db);

    session_set_zoom(1.0);
    session_set_cam_center(make_pt(8.0, 8.0));
    chrome_workspace_set_tool(session_tool_brush, true);
    engine_step();

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    struct editor *ed = chrome_state(chrome_view_editor);
    require_not_null(ed);
    struct ui_panel *tp = ed->tool.panel;
    require_not_null(tp);

    // 1. Panel layout exposes creation & material controls.
    static const char *const panel_elems[] = {
        "brush.mode_paint", "brush.mode_erase", "brush.mode_smooth",
        "brush.erase_active", "brush.erase_all",
        "brush.radius", "brush.softness", "brush.strength", "brush.noise",
        "brush.mask_add", "brush.brush_asset",
        "brush.scale", "brush.angle", "brush.tint",
    };
    for (size_t i = 0; i < array_len(panel_elems); ++i)
        expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, make_str_cstr(panel_elems[i]))));

    // 2. Mode shortcuts 1/2/3 + panel mode buttons update active mode.
    struct ui_button *b_paint = brush_test_btn(tp, "brush.mode_paint");
    struct ui_button *b_erase = brush_test_btn(tp, "brush.mode_erase");
    struct ui_button *b_smooth = brush_test_btn(tp, "brush.mode_smooth");
    require(b_paint && b_erase && b_smooth);
    expect(ui_button_checked(b_paint));
    editor_test_press_key('2', ev_mods_nil);
    expect(ui_button_checked(b_erase));
    editor_test_press_key('3', ev_mods_nil);
    expect(ui_button_checked(b_smooth));
    editor_test_press_key('1', ev_mods_nil);
    expect(ui_button_checked(b_paint));

    // 3. Wheel controls: bare = radius (without zooming), Shift = softness,
    //    Alt = strength, Ctrl = zoom (without changing radius).
    struct rect cv = chrome_elem_rect(chrome_view_editor, str_lit("canvas"));
    struct pos mid = make_pos(cv.x + cv.w / 2, cv.y + cv.h / 2);
    struct ui_slider *s_rad = brush_test_slider(tp, "brush.radius");
    struct ui_slider *s_soft = brush_test_slider(tp, "brush.softness");
    struct ui_slider *s_str = brush_test_slider(tp, "brush.strength");
    require(s_rad && s_soft && s_str);

    double r0 = ui_slider_value(s_rad);
    editor_scroll_at(mid, 1.0, ev_mods_nil);
    expect_near(ui_slider_value(s_rad), r0 * 1.12, 1e-6);
    expect_near(session_zoom(), 1.0, 1e-9);
    editor_scroll_at(mid, -1.0, ev_mods_nil);
    expect_near(ui_slider_value(s_rad), r0, 1e-6);

    double soft0 = ui_slider_value(s_soft);
    editor_scroll_at(mid, 1.0, ev_mods_shift);
    expect_near(ui_slider_value(s_soft), soft0 + 5.0, 1e-6);

    double str0 = ui_slider_value(s_str);
    editor_scroll_at(mid, -1.0, ev_mods_alt);
    expect_near(ui_slider_value(s_str), str0 - 5.0, 1e-6);

    double r_before_ctrl = ui_slider_value(s_rad);
    editor_scroll_at(mid, 1.0, ev_mods_ctrl);
    expect_gt(session_zoom(), 1.0);
    expect_near(ui_slider_value(s_rad), r_before_ctrl, 1e-9);
    session_set_zoom(1.0);

    editor_scroll_at(mid, NAN, ev_mods_nil);
    expect(isfinite(ui_slider_value(s_rad)));
    expect_near(ui_slider_value(s_rad), r_before_ctrl, 1e-9);
    editor_scroll_at(mid, NAN, ev_mods_shift);
    expect(isfinite(ui_slider_value(s_soft)));
    editor_scroll_at(mid, NAN, ev_mods_alt);
    expect(isfinite(ui_slider_value(s_str)));

    // 4. Selecting floor asset and painting a stroke auto-creates top mask + undo/redo.
    asset_id moss_aid = assets_uri_id(str_lit("fs:default/textures/terrain/moss.png"));
    asset_id slate_aid = assets_uri_id(str_lit("fs:default/textures/terrain/slate.png"));
    session_set_selected_asset(moss_aid);
    engine_step();

    editor_drag_at(
            ev_button_left,
            editor_world_to_screen(make_pt(4.0, 4.0)),
            editor_world_to_screen(make_pt(6.0, 4.0)),
            ev_mods_nil);
    require(expect_eq(lvl->brushes.len, 1U));
    map_id b1 = lvl->brushes.v[0].id;
    const struct map_brush *br1 = map_brush_get_c(m, b1);
    require_not_null(br1);
    expect_eq(br1->asset.asset_id, moss_aid);
    uint64_t painted_sum = brush_test_sum_alpha(br1);
    expect_gt(painted_sum, 0U);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("brush.mask_0"))));

    session_undo();
    expect_eq(lvl->brushes.len, 0U);
    session_redo();
    require(expect_eq(lvl->brushes.len, 1U));
    expect_eq(brush_test_sum_alpha(map_brush_get_c(m, b1)), painted_sum);

    // 5. Alt+Drag erases pixels cleanly (undoable).
    editor_drag_at(
            ev_button_left,
            editor_world_to_screen(make_pt(5.0, 4.0)),
            editor_world_to_screen(make_pt(5.5, 4.0)),
            ev_mods_alt);
    uint64_t after_erase = brush_test_sum_alpha(map_brush_get_c(m, b1));
    expect_lt(after_erase, painted_sum);
    session_undo();
    expect_eq(brush_test_sum_alpha(map_brush_get_c(m, b1)), painted_sum);

    // 6. Mid-stroke Esc cancels without modifying mask.
    ev_inject_mouse(editor_world_to_screen(make_pt(5.0, 5.0)), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    expect(session_brush_stroke_active());
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!session_brush_stroke_active());
    expect_eq(session_tool(), session_tool_brush);
    expect_eq(brush_test_sum_alpha(map_brush_get_c(m, b1)), painted_sum);

    // 7. Material controls edit targeted mask + undo/redo.
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "brush.scale", "2.0");
    expect_near(map_brush_get_c(m, b1)->scale, 2.0, 1e-9);
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "brush.angle", "45");
    expect_near(map_brush_get_c(m, b1)->angle, M_PI / 4.0, 1e-6);

    // 8. + New creates empty mask with current Material defaults; picking moss auto-targets b1.
    session_set_selected_asset(slate_aid);
    engine_step();
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "brush.mask_add", ev_mods_nil);
    require(expect_eq(lvl->brushes.len, 2U));
    map_id b2 = lvl->brushes.v[1].id;
    expect_eq(map_brush_get_c(m, b2)->asset.asset_id, slate_aid);

    // Paint onto b2 so both b1 and b2 have coverage at (5.0, 4.0).
    editor_drag_at(
            ev_button_left,
            editor_world_to_screen(make_pt(4.5, 4.0)),
            editor_world_to_screen(make_pt(5.5, 4.0)),
            ev_mods_nil);
    uint64_t b2_sum = brush_test_sum_alpha(map_brush_get_c(m, b2));
    expect_gt(b2_sum, 0U);

    // Picking moss in Assets auto-targets b1 (active-only Alt+Drag erases b1, not b2).
    session_set_selected_asset(moss_aid);
    engine_step();
    editor_drag_at(
            ev_button_left,
            editor_world_to_screen(make_pt(5.0, 4.0)),
            editor_world_to_screen(make_pt(5.0, 4.0)),
            ev_mods_alt);
    expect_lt(brush_test_sum_alpha(map_brush_get_c(m, b1)), painted_sum);
    expect_eq(brush_test_sum_alpha(map_brush_get_c(m, b2)), b2_sum);
    uint64_t b1_after_active_erase = brush_test_sum_alpha(map_brush_get_c(m, b1));

    // 9. Erase scope is disabled outside Erase mode; in Erase mode, All erases across BOTH b1 and b2
    // without overwriting targeted top mask b2.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "brush.mask_0", ev_mods_nil);
    struct ui_button *b_erase_active = brush_test_btn(tp, "brush.erase_active");
    struct ui_button *b_erase_all = brush_test_btn(tp, "brush.erase_all");
    require_not_null(b_erase_active);
    require_not_null(b_erase_all);
    expect(b_erase_active->w.disabled);
    expect(b_erase_all->w.disabled);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "brush.erase_all", ev_mods_nil);
    expect(!ui_button_checked(b_erase_all));

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "brush.mode_erase", ev_mods_nil);
    expect(!b_erase_active->w.disabled);
    expect(!b_erase_all->w.disabled);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "brush.erase_all", ev_mods_nil);
    expect(ui_button_checked(b_erase_all));
    editor_drag_at(
            ev_button_left,
            editor_world_to_screen(make_pt(5.0, 4.0)),
            editor_world_to_screen(make_pt(5.0, 4.0)),
            ev_mods_nil);
    uint64_t b1_after_all = brush_test_sum_alpha(map_brush_get_c(m, b1));
    uint64_t b2_after_all = brush_test_sum_alpha(map_brush_get_c(m, b2));
    expect_lt(b1_after_all, b1_after_active_erase);
    expect_lt(b2_after_all, b2_sum);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "brush.erase_active", ev_mods_nil);
    editor_drag_at(
            ev_button_left,
            editor_world_to_screen(make_pt(5.0, 4.0)),
            editor_world_to_screen(make_pt(5.0, 4.0)),
            ev_mods_nil);
    expect_lt(brush_test_sum_alpha(map_brush_get_c(m, b2)), b2_after_all);
    expect_eq(brush_test_sum_alpha(map_brush_get_c(m, b1)), b1_after_all);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "brush.mode_paint", ev_mods_nil);
    expect(b_erase_active->w.disabled);
    expect(b_erase_all->w.disabled);

    // 10. Reorder & Delete mask rows in Layer Masks list.
    // Top row (index 0) is b2; click mask_down_0 moves b2 below b1 -> b1 becomes top (index 0).
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "brush.mask_down_0", ev_mods_nil);
    const struct map_layer *lyr = map_active_layer_c(m);
    require_not_null(lyr);
    expect_eq(lyr->items.v[lyr->items.len - 1U], b1);
    expect_eq(lyr->items.v[lyr->items.len - 2U], b2);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "brush.mask_del_0", ev_mods_nil);
    expect_eq(lvl->brushes.len, 1U);
    expect_eq(lvl->brushes.v[0].id, b2);

    // 10b. Smooth stroke mode executes cleanly on targeted mask and is undoable.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "brush.mask_0", ev_mods_nil);
    editor_test_press_key('3', ev_mods_nil);
    expect(ui_button_checked(b_smooth));
    uint64_t b2_pre_smooth = brush_test_sum_alpha(map_brush_get_c(m, b2));
    editor_drag_at(
            ev_button_left,
            editor_world_to_screen(make_pt(4.5, 4.0)),
            editor_world_to_screen(make_pt(6.0, 4.0)),
            ev_mods_nil);
    expect_ne(brush_test_sum_alpha(map_brush_get_c(m, b2)), b2_pre_smooth);
    session_undo();
    expect_eq(brush_test_sum_alpha(map_brush_get_c(m, b2)), b2_pre_smooth);
    editor_test_press_key('1', ev_mods_nil);

    // 11. Locked layer prevents painting.
    expect(session_set_layer_locked(lyr->id, true));
    editor_drag_at(
            ev_button_left,
            editor_world_to_screen(make_pt(7.0, 7.0)),
            editor_world_to_screen(make_pt(8.0, 7.0)),
            ev_mods_nil);
    expect_eq(lvl->brushes.len, 1U);
    expect(session_set_layer_locked(lyr->id, false));

    // 11b. Mid-stroke active-layer switch cancels the stroke cleanly.
    map_id other_lyr = map_id_nil;
    for (size_t i = 0; i < lvl->layers.len; ++i) {
        if (lvl->layers.v[i].id != lyr->id && !lvl->layers.v[i].locked && lvl->layers.v[i].visible) {
            other_lyr = lvl->layers.v[i].id;
            break;
        }
    }
    require(expect_ne(other_lyr, map_id_nil));
    ev_inject_mouse(editor_world_to_screen(make_pt(7.0, 7.0)), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    expect(session_brush_stroke_active());
    expect(session_set_active_layer(other_lyr));
    ev_inject_mouse(editor_world_to_screen(make_pt(8.0, 7.0)), true);
    engine_step();
    expect(!session_brush_stroke_active());
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_eq(lvl->brushes.len, 1U);
    expect(session_set_active_layer(lyr->id));

    // 12. Idle Esc switches back to Select tool.
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect_eq(session_tool(), session_tool_select);

    editor_test_end();
}


// -----------------------------------------------------------------------------
// 2. Select (V) integration: 9th filter, Items tree, Inspector reuse, no pick
// -----------------------------------------------------------------------------

static void t_editor_brush_select_integration(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_brush_select_XXXXXX");
    require(tmp.ok);

    char root[PATH_MAX] = {0}, cfg[PATH_MAX] = {0}, cache[PATH_MAX] = {0};
    test_join_path(root, sizeof(root), tmp.path, "root");
    test_join_path(cfg, sizeof(cfg), tmp.path, "assets.cfg");
    test_join_path(cache, sizeof(cache), tmp.path, "cache");
    brush_test_write_tex(root, "textures/terrain/moss.png", 32, make_rgba(60, 170, 70, 255));
    brush_test_write_tex(root, "textures/terrain/sand.png", 32, make_rgba(210, 185, 110, 255));

    editor_test_begin();
    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = make_str_cstr(cfg),
        .cache_dir = make_str_cstr(cache),
        .default_root = make_str_cstr(root),
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));
    session_set_assets_db(db);

    session_set_zoom(1.0);
    session_set_cam_center(make_pt(8.0, 8.0));

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    asset_id moss_aid = assets_uri_id(str_lit("fs:default/textures/terrain/moss.png"));
    asset_id sand_aid = assets_uri_id(str_lit("fs:default/textures/terrain/sand.png"));

    struct map_brush src = map_brush_default();
    map_asset_ref_set(&src.asset, str_lit("fs:default/textures/terrain/moss.png"), 32, 32);
    map_id bid = session_brush_stroke_begin(lvl->active_layer, map_id_nil, &src, false);
    map_brush_free(&src);
    require(expect_ne(bid, map_id_nil));
    struct map_brush_dab dab = {
        .mode = map_brush_paint, .radius = 1.5, .softness = 0.2, .strength = 1.0,
    };
    require(session_brush_stroke_dab(make_pt(6.0, 6.0), &dab));
    require(expect_ne(session_brush_stroke_commit(str_lit("Paint")), hist_id_nil));

    // Also add an object far away at (12, 12) to test solo/filter in Select.
    struct map_object obj = map_object_default();
    obj.pos = make_pt(12.0, 12.0);
    map_id oid = session_add_object(lvl->active_layer, &obj);
    map_object_free(&obj);
    require(expect_ne(oid, map_id_nil));

    chrome_workspace_set_tool(session_tool_select, true);
    engine_step();

    // 1. Canvas click & marquee over painted brush pixels MUST NOT select the brush.
    tools_test_click_pos(editor_world_to_screen(make_pt(6.0, 6.0)), ev_mods_nil, 1);
    expect_eq(session_select_count(), 0U);
    editor_drag_at(
            ev_button_left,
            editor_world_to_screen(make_pt(4.0, 4.0)),
            editor_world_to_screen(make_pt(8.0, 8.0)),
            ev_mods_nil);
    expect_eq(session_select_count(), 0U);

    // 2. 9th filter button select.filter_brush toggles brush visibility in Items tree.
    struct editor *ed = chrome_state(chrome_view_editor);
    require_not_null(ed);
    struct ui_panel *tp = ed->tool.panel;
    require_not_null(tp);
    struct ui_tree *tree = (struct ui_tree *) ui_layout_find_id(
            &tp->layout, str_lit("select.select_tree"));
    require_not_null(tree);

    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("select.filter_brush"))));
    expect_ne(ui_tree_user(tree, bid), ui_tree_node_nil);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.filter_brush", ev_mods_nil);
    expect_eq(ui_tree_user(tree, bid), ui_tree_node_nil);
    expect_ne(ui_tree_user(tree, oid), ui_tree_node_nil);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.filter_brush", ev_mods_alt);
    expect_ne(ui_tree_user(tree, bid), ui_tree_node_nil);
    expect_eq(ui_tree_user(tree, oid), ui_tree_node_nil);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.filter_reset", ev_mods_nil);
    expect_ne(ui_tree_user(tree, bid), ui_tree_node_nil);
    expect_ne(ui_tree_user(tree, oid), ui_tree_node_nil);

    // 3. Selecting brush in Items tree & opening Inspector reuses Brush Material UI only.
    session_select_set(&bid, 1);
    engine_step();
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_inspector", ev_mods_nil);

    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("brush.brush_asset"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("brush.scale"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("brush.angle"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("brush.tint"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("brush.mode_paint"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("brush.radius"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("brush.mask_add"))));

    tools_test_set_slider(test_loc_here(), chrome_view_tool, "brush.scale", "2.5");
    expect_near(map_brush_get_c(m, bid)->scale, 2.5, 1e-9);
    session_undo();
    expect_near(map_brush_get_c(m, bid)->scale, 1.0, 1e-9);

    // 4. Clicking brush.brush_asset in Inspector opens warm-amber live-audition entity pick.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "brush.brush_asset", ev_mods_nil);
    expect(session_pick_active());
    expect(session_picking_entity(bid));
    expect(session_pick_preview_asset(sand_aid));
    expect(session_pick_apply());
    expect_eq(map_brush_get_c(m, bid)->asset.asset_id, sand_aid);

    session_undo();
    expect_eq(map_brush_get_c(m, bid)->asset.asset_id, moss_aid);

    editor_test_end();
}


// -----------------------------------------------------------------------------
// 3. Headless GL brush rendering: paged GL_R8 atlas, border sampling,
//    live-audition pick, missing/untextured fallbacks & highlight wash
// -----------------------------------------------------------------------------

static void t_editor_brush_headless_render(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_brush_gl_XXXXXX");
    require(tmp.ok);

    char root[PATH_MAX] = {0}, cfg[PATH_MAX] = {0}, cache[PATH_MAX] = {0};
    test_join_path(root, sizeof(root), tmp.path, "root");
    test_join_path(cfg, sizeof(cfg), tmp.path, "assets.cfg");
    test_join_path(cache, sizeof(cache), tmp.path, "cache");
    brush_test_write_tex(root, "textures/terrain/green.png", 32, make_rgba(40, 200, 60, 255));
    brush_test_write_tex(root, "textures/terrain/red.png", 32, make_rgba(220, 45, 45, 255));

    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(640, 480),
        .no_msaa = true,
    });
    chrome_hide(chrome_view_tool);
    test_stderr_clear();

    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = make_str_cstr(cfg),
        .cache_dir = make_str_cstr(cache),
        .default_root = make_str_cstr(root),
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));
    session_set_assets_db(db);
    editor_test_drain_tex(db, "fs:default/textures/terrain/green.png");
    editor_test_drain_tex(db, "fs:default/textures/terrain/red.png");

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    session_set_grid(false);
    session_set_lighting(false);
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(4.0, 4.0));
    chrome_workspace_set_tool(session_tool_select, false);

    // 1. Textured brush spanning chunk boundary x=2.0 -> uploads bordered 66x66 slots.
    struct map_brush tex_b = map_brush_default();
    map_asset_ref_set(&tex_b.asset, str_lit("fs:default/textures/terrain/green.png"), 32, 32);
    map_id b_tex = session_brush_stroke_begin(lvl->active_layer, map_id_nil, &tex_b, false);
    map_brush_free(&tex_b);
    require(expect_ne(b_tex, map_id_nil));
    struct map_brush_dab dab = {
        .mode = map_brush_paint, .radius = 1.0, .softness = 0.0, .strength = 1.0,
    };
    require(session_brush_stroke_dab(make_pt(2.0, 2.0), &dab));
    require(expect_ne(session_brush_stroke_commit(str_lit("Green")), hist_id_nil));

    engine_step();
    struct editor *ed = chrome_state(chrome_view_editor);
    require_not_null(ed);
    expect_eq(render_atlas_page_count(ed->brush_gpu.atlas), 1U);
    expect_ge(map_brush_get_c(m, b_tex)->chunks.len, 2U);

    locus_cleanup(image_free) struct image img_green = engine_capture();
    struct pos seam_px = editor_world_to_screen(make_pt(2.0, 2.0));
    struct rgba px_g = *image_at(&img_green, (uint32_t) seam_px.x, (uint32_t) seam_px.y);
    expect_gt(px_g.g, 150);
    expect_lt(px_g.r, 80);

    // 2. Live-audition pick swaps green -> red without mutating map entity.
    asset_id red_aid = assets_uri_id(str_lit("fs:default/textures/terrain/red.png"));
    require(session_pick_begin_entities(&b_tex, 1, asset_kind_floor));
    require(session_pick_preview_asset(red_aid));
    engine_step();
    locus_cleanup(image_free) struct image img_pick = engine_capture();
    struct rgba px_r = *image_at(&img_pick, (uint32_t) seam_px.x, (uint32_t) seam_px.y);
    expect_gt(px_r.r, 150);
    expect_lt(px_r.g, 80);
    session_pick_cancel();

    // 3. Untextured brush + missing-asset brush + highlight wash render without GL errors.
    struct map_brush untex_b = map_brush_default();
    map_id b_untex = session_brush_stroke_begin(lvl->active_layer, map_id_nil, &untex_b, false);
    map_brush_free(&untex_b);
    require(expect_ne(b_untex, map_id_nil));
    require(session_brush_stroke_dab(make_pt(5.0, 2.0), &dab));
    require(expect_ne(session_brush_stroke_commit(str_lit("Untex")), hist_id_nil));

    struct map_brush miss_b = map_brush_default();
    map_asset_ref_set(&miss_b.asset, str_lit("fs:default/textures/terrain/missing.png"), 32, 32);
    map_id b_miss = session_brush_stroke_begin(lvl->active_layer, map_id_nil, &miss_b, false);
    map_brush_free(&miss_b);
    require(expect_ne(b_miss, map_id_nil));
    require(session_brush_stroke_dab(make_pt(5.0, 5.0), &dab));
    require(expect_ne(session_brush_stroke_commit(str_lit("Missing")), hist_id_nil));

    session_select_set(&b_tex, 1);
    session_set_highlight_active(true);
    engine_step();
    locus_cleanup(image_free) struct image img_hi = engine_capture();
    struct rgba px_hi = *image_at(&img_hi, (uint32_t) seam_px.x, (uint32_t) seam_px.y);
    expect(px_hi.r != px_g.r || px_hi.g != px_g.g || px_hi.b != px_g.b);

    // 4. Deleting a brush sweeps its cached slots back to free list on next render.
    size_t used_before = render_atlas_slot_count(ed->brush_gpu.atlas);
    require(session_del_entities(&b_miss, 1));
    engine_step();
    expect_lt(render_atlas_slot_count(ed->brush_gpu.atlas), used_before);

    // 5. Chunk gen ABA: paint chunk (3,2) at P1, render, erase to empty + prune,
    //    repaint different pixels P2 in chunk (3,2), render -> GPU renders P2, not stale P1.
    session_set_highlight_active(false);
    session_select_clear();
    engine_step();

    struct pos p1_px = editor_world_to_screen(make_pt(6.5, 4.5));
    struct pos p2_px = editor_world_to_screen(make_pt(7.5, 5.5));
    locus_cleanup(image_free) struct image img_bg = engine_capture();
    struct rgba bg_p1 = *image_at(&img_bg, (uint32_t) p1_px.x, (uint32_t) p1_px.y);
    struct rgba bg_p2 = *image_at(&img_bg, (uint32_t) p2_px.x, (uint32_t) p2_px.y);

    struct map_brush aba_b = map_brush_default();
    map_asset_ref_set(&aba_b.asset, str_lit("fs:default/textures/terrain/green.png"), 32, 32);
    map_id b_aba = session_brush_stroke_begin(lvl->active_layer, map_id_nil, &aba_b, false);
    map_brush_free(&aba_b);
    require(expect_ne(b_aba, map_id_nil));
    struct map_brush_dab small_dab = {
        .mode = map_brush_paint, .radius = 0.35, .softness = 0.0, .strength = 1.0,
    };
    require(session_brush_stroke_dab(make_pt(6.5, 4.5), &small_dab));
    require(expect_ne(session_brush_stroke_commit(str_lit("ABA P1")), hist_id_nil));
    engine_step();

    locus_cleanup(image_free) struct image img_p1 = engine_capture();
    struct rgba px_aba1 = *image_at(&img_p1, (uint32_t) p1_px.x, (uint32_t) p1_px.y);
    expect_gt(px_aba1.g, 150);
    expect_lt(px_aba1.r, 80);

    size_t slots_before_erase = render_atlas_slot_count(ed->brush_gpu.atlas);
    require(expect_ne(session_brush_stroke_begin(lvl->active_layer, b_aba, nullptr, false), map_id_nil));
    struct map_brush_dab erase_dab = {
        .mode = map_brush_erase, .radius = 1.5, .softness = 0.0, .strength = 1.0,
    };
    require(session_brush_stroke_dab(make_pt(7.0, 5.0), &erase_dab));
    require(expect_ne(session_brush_stroke_commit(str_lit("ABA Erase")), hist_id_nil));
    expect_eq(map_brush_get_c(m, b_aba)->chunks.len, 0U);
    engine_step();
    expect_lt(render_atlas_slot_count(ed->brush_gpu.atlas), slots_before_erase);

    require(expect_ne(session_brush_stroke_begin(lvl->active_layer, b_aba, nullptr, false), map_id_nil));
    require(session_brush_stroke_dab(make_pt(7.5, 5.5), &small_dab));
    require(expect_ne(session_brush_stroke_commit(str_lit("ABA P2")), hist_id_nil));
    engine_step();

    locus_cleanup(image_free) struct image img_p2 = engine_capture();
    struct rgba px_aba_old = *image_at(&img_p2, (uint32_t) p1_px.x, (uint32_t) p1_px.y);
    struct rgba px_aba_new = *image_at(&img_p2, (uint32_t) p2_px.x, (uint32_t) p2_px.y);
    expect(rgba_eq(px_aba_old, bg_p1));
    expect(!rgba_eq(px_aba_new, bg_p2));
    expect_gt(px_aba_new.g, 150);
    expect_lt(px_aba_new.r, 80);

    // 6. Switching to a new level drops cached brushes for the inactive level,
    //    while rendering an inactive level (blur_below / export) retains its cache
    //    across passes without thrashing.
    require(expect_eq(ed->brush_gpu.docs.len, 1U));
    expect_gt(ed->brush_gpu.docs.v[0].brushes.len, 0U);
    map_id lvl2 = session_add_level(str_lit("Upper"), 1);
    require(expect_ne(lvl2, map_id_nil));
    engine_step();
    expect_eq(ed->brush_gpu.docs.v[0].brushes.len, 0U);

    // Enable blur_below on Upper and verify Lower's brush stays cached across
    // repeated renders on Upper (no per-pass eviction thrash).
    expect(session_set_level_bg(lvl2, str_nil(), 0, 0, 1.0, rgba_white(), true, 0));
    engine_step();
    size_t cached_below = ed->brush_gpu.docs.v[0].brushes.len;
    expect_gt(cached_below, 0U);
    engine_step();
    expect_eq(ed->brush_gpu.docs.v[0].brushes.len, cached_below);

    // 7. Separate extreme-origin (INT32_MAX) and tiny-scale (1e-300) brushes render
    //    cleanly, exercising both editor_brush_draw_chunk's int32 guard and
    //    editor_brush_prepare_draw's float32 UV/scale guard.
    map_id upper_lyr = map_active_level_c(m)->active_layer;
    struct map_brush ext_b = map_brush_default();
    ext_b.origin = (typeof(ext_b.origin)) { INT32_MAX, INT32_MAX };
    ext_b.scale = 1.0;
    struct map_brush_chunk *ec = map_brush_chunk_ensure(&ext_b, 1, 1);
    require_not_null(ec);
    ec->px[0] = 255;
    ec->non_zero = 1;
    map_id b_ext = session_add_brush(upper_lyr, &ext_b);
    map_brush_free(&ext_b);
    require(expect_ne(b_ext, map_id_nil));
    {
        double ox = (double) INT32_MAX;
        locus_cleanup(image_free) struct image ext_img = {0};
        require(expect(editor_render_level_image(
                ed, m, lvl2, make_bbox(ox, ox, ox + 8.0, ox + 8.0), make_dim(32, 32),
                false, false, false, &ext_img)));
    }

    struct map_brush tiny_b = map_brush_default();
    tiny_b.origin = (typeof(tiny_b.origin)) { 0, 0 };
    tiny_b.scale = 1e-300;
    struct map_brush_chunk *tc = map_brush_chunk_ensure(&tiny_b, 1, 1);
    require_not_null(tc);
    tc->px[0] = 255;
    tc->non_zero = 1;
    map_id b_tiny = session_add_brush(upper_lyr, &tiny_b);
    map_brush_free(&tiny_b);
    require(expect_ne(b_tiny, map_id_nil));
    session_select_set(&b_tiny, 1);
    engine_step();

    // 8. Two live maps share ed->brush_gpu.atlas without flushing each other,
    //    isolate ed->cache even when entity map_ids collide, and map_free(m2)
    //    immediately releases only m2's atlas slots via free_hook.
    session_select_clear();
    struct map_path pm = map_path_default();
    pm.style.scale = 2.0;
    pm.style.tint = make_rgba(220, 40, 40, 255);
    map_curve_push(&pm.curve, make_pt(2.2, 3.5));
    map_curve_push(&pm.curve, make_pt(3.8, 3.5));
    map_id p_m = session_add_path(upper_lyr, &pm);
    map_path_free(&pm);
    require(expect_ne(p_m, map_id_nil));
    engine_step();

    size_t m1_slots = render_atlas_slot_count(ed->brush_gpu.atlas);
    expect_gt(m1_slots, 0U);
    struct map *m2 = map_alloc((struct map_opts) {0});
    require_not_null(m2);
    struct map_level *m2_lvl = map_active_level(m2);
    require_not_null(m2_lvl);
    struct map_brush b2_src = map_brush_default();
    struct map_brush_chunk *b2_c = map_brush_chunk_ensure(&b2_src, 0, 0);
    require_not_null(b2_c);
    memset(b2_c->px, 255, sizeof(b2_c->px));
    b2_c->non_zero = map_brush_chunk_bytes;
    map_id b2_id = map_add_brush(m2, m2_lvl->active_layer, &b2_src);
    map_brush_free(&b2_src);
    require(expect_ne(b2_id, map_id_nil));

    // Advance m2's entity IDs so p_m2 collides with p_m in ed->cache.
    struct map_path pm2 = map_path_default();
    pm2.style.scale = 2.0;
    pm2.style.tint = make_rgba(40, 60, 220, 255);
    map_curve_push(&pm2.curve, make_pt(2.2, 1.0));
    map_curve_push(&pm2.curve, make_pt(3.8, 1.0));
    map_id p_m2 = map_id_nil;
    for (size_t k = 0; k < 256; ++k) {
        map_id id = map_add_path(m2, m2_lvl->active_layer, &pm2);
        require(expect_ne(id, map_id_nil));
        if (id == p_m) {
            p_m2 = id;
            break;
        }
        require(map_del_entity(m2, id));
    }
    map_path_free(&pm2);
    require(expect_eq(p_m2, p_m));

    editor_brush_gpu_track(ed, m2);
    locus_cleanup(image_free) struct image m2_img = {0};
    require(expect(editor_render_level_image(
            ed, m2, m2_lvl->id, make_bbox(0.0, 0.0, 4.0, 4.0), make_dim(64, 64),
            false, false, false, &m2_img)));
    expect_eq(ed->brush_gpu.docs.len, 2U);
    expect_eq(render_atlas_slot_count(ed->brush_gpu.atlas), m1_slots + 1U);

    // m2_img (16 px/cell over [0..4]): (3.0, 1.0) -> (48, 16) is blue; (3.0, 3.5) -> (48, 56) is bg.
    struct rgba m2_hit = *image_at(&m2_img, 48, 16);
    struct rgba m2_miss = *image_at(&m2_img, 48, 56);
    expect_gt(m2_hit.b, 150);
    expect_lt(m2_hit.r, 80);
    expect_lt(m2_miss.b, 100);

    // m's cached mesh at (3.0, 3.5) remains intact and unpoisoned by m2.
    engine_step();
    locus_cleanup(image_free) struct image img_m1 = engine_capture();
    struct pos m1_px = editor_world_to_screen(make_pt(3.0, 3.5));
    struct rgba m1_hit = *image_at(&img_m1, (uint32_t) m1_px.x, (uint32_t) m1_px.y);
    expect_gt(m1_hit.r, 150);
    expect_lt(m1_hit.b, 80);

    // Freeing m2 immediately releases only m2's slot; m1 stays warm.
    map_free(m2);
    expect_eq(ed->brush_gpu.docs.len, 1U);
    expect_eq(ed->brush_gpu.docs.v[0].m, m);
    expect_eq(render_atlas_slot_count(ed->brush_gpu.atlas), m1_slots);

    // 9. Untracked const map export drops its temporary doc bucket + atlas slots on return,
    //    and reverse teardown (editor_brush_gpu_free before map_free) unhooks cleanly.
    struct map *m3 = map_alloc((struct map_opts) {0});
    require_not_null(m3);
    struct map_level *m3_lvl = map_active_level(m3);
    require_not_null(m3_lvl);
    struct map_brush b3_src = map_brush_default();
    struct map_brush_chunk *b3_c = map_brush_chunk_ensure(&b3_src, 0, 0);
    require_not_null(b3_c);
    memset(b3_c->px, 255, sizeof(b3_c->px));
    b3_c->non_zero = map_brush_chunk_bytes;
    require(expect_ne(map_add_brush(m3, m3_lvl->active_layer, &b3_src), map_id_nil));
    map_brush_free(&b3_src);

    locus_cleanup(image_free) struct image m3_img = {0};
    require(expect(editor_render_level_image(
            ed, m3, m3_lvl->id, make_bbox(0.0, 0.0, 4.0, 4.0), make_dim(64, 64),
            false, false, false, &m3_img)));
    expect_eq(ed->brush_gpu.docs.len, 1U);
    expect_eq(render_atlas_slot_count(ed->brush_gpu.atlas), m1_slots);

    struct editor *tmp_ed = mem_alloc_t(tmp_ed);
    require_not_null(tmp_ed);
    editor_brush_gpu_track(tmp_ed, m3);
    locus_cleanup(image_free) struct image m3_tmp_img = {0};
    require(expect(editor_render_level_image(
            tmp_ed, m3, m3_lvl->id, make_bbox(0.0, 0.0, 4.0, 4.0), make_dim(64, 64),
            false, false, false, &m3_tmp_img)));
    expect_eq(render_atlas_slot_count(tmp_ed->brush_gpu.atlas), 1U);
    editor_brush_gpu_free(tmp_ed);
    editor_mesh_cache_free(tmp_ed);
    mem_free(tmp_ed);
    map_free(m3);

    expect_eq(glad_glGetError(), editor_gl_no_error);
    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
}

static void t_editor_brush_border_sig_isolation(void)
{
    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(640, 480),
        .no_msaa = true,
    });
    test_stderr_clear();
    engine_perf_set_detailed(engine_perf_src_hud, true);

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    session_set_grid(false);
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(2.0, 1.0));

    struct map_brush src = map_brush_default();
    map_id bid = session_brush_stroke_begin(lvl->active_layer, map_id_nil, &src, false);
    map_brush_free(&src);
    require(expect_ne(bid, map_id_nil));

    // Seed interior cells in adjacent chunks (0, 0) [0..2) and (1, 0) [2..4).
    struct map_brush_dab init_dab = { .mode = map_brush_paint, .radius = 0.35, .strength = 1.0 };
    expect(session_brush_stroke_dab(make_pt(1.0, 1.0), &init_dab));
    expect(session_brush_stroke_dab(make_pt(3.0, 1.0), &init_dab));
    expect_ne(session_brush_stroke_commit(str_lit("Seed")), hist_id_nil);

    engine_step();
    engine_perf_flush();
    const struct engine_perf_frame *f1 = engine_perf_latest_ready();
    require_not_null(f1);
    expect_eq(f1->counts.cache.brush_uploads, 2U);

    // Interior edit inside chunk (1, 0) must NOT re-upload neighbor (0, 0) -> 1 upload.
    require(expect_ne(session_brush_stroke_begin(lvl->active_layer, bid, nullptr, false), map_id_nil));
    struct map_brush_dab int_dab = { .mode = map_brush_erase, .radius = 0.25, .strength = 1.0 };
    expect(session_brush_stroke_dab(make_pt(3.0, 1.0), &int_dab));
    expect_ne(session_brush_stroke_commit(str_lit("Interior")), hist_id_nil);

    engine_step();
    engine_perf_flush();
    const struct engine_perf_frame *f2 = engine_perf_latest_ready();
    require_not_null(f2);
    expect_eq(f2->counts.cache.brush_uploads, 1U);

    // Border edit touching x=0 seam of chunk (1, 0) ONLY updates neighbor (0, 0) via border_sig -> 2 uploads.
    struct map_brush *br = map_brush_get(m, bid);
    require_not_null(br);
    struct map_brush_chunk *c1 = map_brush_chunk_get(br, 1, 0);
    require_not_null(c1);
    c1->px[32 * map_brush_chunk_px + 0] = 255;
    (void) map_brush_chunk_recount(c1);
    c1->gen = ++br->gen;
    br->gen++;

    engine_step();
    engine_perf_flush();
    const struct engine_perf_frame *f3 = engine_perf_latest_ready();
    require_not_null(f3);
    expect_eq(f3->counts.cache.brush_uploads, 2U);

    engine_perf_set_detailed(engine_perf_src_hud, false);
    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
}
