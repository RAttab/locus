/* light_test.c
   Rémi Attab (remi.attab@gmail.com), 23 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct rgba light_test_sample(const struct image *img, struct pos p)
{
    if (!img || !img->px || p.x < 0 || p.y < 0 ||
        (uint32_t) p.x >= img->w || (uint32_t) p.y >= img->h)
        return rgba_nil();
    return *image_at((struct image *) img, (uint32_t) p.x, (uint32_t) p.y);
}

static uint32_t light_test_luma(struct rgba c)
{
    return (uint32_t) c.r + (uint32_t) c.g + (uint32_t) c.b;
}

static void light_test_drag_checked_dyn(
        struct pos a, struct pos b, map_id expect_dyn_id)
{
    ev_inject_mouse(a, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(b, true);
    engine_step();
    expect_eq(editor_dyn_light(), expect_dyn_id);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_eq(editor_dyn_light(), map_id_nil);
}


// -----------------------------------------------------------------------------
// 1. Lighting (L) enter, 3 tabs, Ambiance, Presets & Layer Heights
// -----------------------------------------------------------------------------

static void t_editor_light_tool_tabs_and_ambiance(void)
{
    tools_test_full_begin();
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(8.0, 8.0));
    engine_step();

    expect(!session_lighting());
    chrome_workspace_set_tool(session_tool_light, true);
    engine_step();

    // Auto-enables lighting and keeps Right Assets drawer closed.
    expect(session_lighting());
    expect_ne(chrome_slot(chrome_slot_right), chrome_view_assets);
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_tool);

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    // 3 tabs present and switchable.
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.tab_sources"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.tab_ambiance"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.tab_heights"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.light_z"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.light_preset"))));

    // Switch to Ambiance tab -> apply Night preset, mutate Sun, save custom preset, Undo.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.tab_ambiance", ev_mods_nil);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.light_preset"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.light_z"))));

    const struct map_light_preset *night = map_light_preset_get(map_light_preset_night);
    require_not_null(night);
    // Built-in presets are ordered Dawn(0), Day(1), Dusk(2), Night(3), Dungeon(4).
    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "light.light_preset", 3);
    expect(map_light_env_eq(&lvl->lighting, &night->env));

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_sun_on", ev_mods_nil);
    expect(lvl->lighting.sun.enabled != night->env.sun.enabled);
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "light.light_amb_out_intensity", "1.75");
    expect_near(lvl->lighting.ambient.out.intensity, 1.75f, 1e-4f);

    size_t user_n0 = session_light_presets()->user.len;
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_preset_name", ev_mods_nil);
    tools_test_type_str("Test Mood");
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_preset_save", ev_mods_nil);
    expect_eq(session_light_presets()->user.len, user_n0 + 1U);
    expect_not_null(map_light_preset_cfg_find_user_c(session_light_presets(), str_lit("Test Mood")));

    session_undo();
    expect_near(lvl->lighting.ambient.out.intensity, night->env.ambient.out.intensity, 1e-4f);

    // Manage button opens Preferences -> Lighting Presets tab.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_preset_manage", ev_mods_nil);
    expect(ui_overlay_has_modal());
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_prefs, str_lit("prefs_light_add"))));
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!ui_overlay_has_modal());

    // Switch to Layer Heights tab -> edit top layer height & toggle infinite, undo/redo.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.tab_heights", ev_mods_nil);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.lh_h_0"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.lh_inf_0"))));

    const struct map_layer *top = &lvl->layers.v[lvl->layers.len - 1U];
    double h0 = top->shadow_h;
    if (isinf(h0)) {
        tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.lh_inf_0", ev_mods_nil);
        expect(!isinf(top->shadow_h));
    }
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "light.lh_h_0", "2.5");
    expect_near(top->shadow_h, 2.5, 1e-6);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.lh_inf_0", ev_mods_nil);
    expect(isinf(top->shadow_h));
    session_undo();
    expect_near(top->shadow_h, 2.5, 1e-6);

    // Switch back to Sources tab.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.tab_sources", ev_mods_nil);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.light_z"))));

    editor_test_end();
}


// -----------------------------------------------------------------------------
// 2. Canvas placement, Gizmo drags (dyn isolation) & Zoom-preserving wheel
// -----------------------------------------------------------------------------

static void t_editor_light_canvas_gizmo_and_zoom_preservation(void)
{
    tools_test_full_begin();
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(8.0, 8.0));
    chrome_workspace_set_tool(session_tool_light, true);
    engine_step();

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    // 1. Click empty canvas -> places Point light at snapped position and selects it.
    tools_test_click_pos(editor_world_to_screen(make_pt(6.0, 6.0)), ev_mods_nil, 1);
    require(expect_eq(lvl->lights.len, 1U));
    map_id pt_id = lvl->lights.v[0].id;
    const struct map_light *pt = map_light_get_c(m, pt_id);
    require_not_null(pt);
    expect_eq(pt->kind, map_light_point);
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], pt_id);
    expect_near(pt->pos.x, 6.0, 1e-6);
    expect_near(pt->pos.y, 6.0, 1e-6);

    // 2. Drag elevated bulb vertically -> adjusts z and isolates dyn_light_id during drag.
    double ppc = editor_px_per_cell();
    struct pos ground_px = editor_world_to_screen(pt->pos);
    struct pos bulb_px = make_pos(
            ground_px.x,
            ground_px.y - (unit) llround((double) pt->z * ppc * 0.5));
    float z0 = pt->z;
    light_test_drag_checked_dyn(bulb_px, make_pos(bulb_px.x, bulb_px.y - 32), pt_id);
    expect_near(pt->z, z0 + 1.0f, 0.05f);

    // 3. Drag outer radius handle -> resizes radius.outer and clears dyn_light_id.
    struct pos rad_px = editor_world_to_screen(make_pt(pt->pos.x + (double) pt->radius.outer, pt->pos.y));
    light_test_drag_checked_dyn(rad_px, make_pos(rad_px.x + 64, rad_px.y), pt_id);
    expect_near(pt->radius.outer, 7.0f, 0.1f);

    // 4. Drag ground crosshair -> moves XY and isolates dyn_light_id.
    light_test_drag_checked_dyn(
            editor_world_to_screen(pt->pos),
            editor_world_to_screen(make_pt(7.0, 6.0)),
            pt_id);
    expect_near(pt->pos.x, 7.0, 1e-6);
    expect_near(pt->pos.y, 6.0, 1e-6);

    // 5. Zoom preservation with single light selected in Lighting (L):
    //    bare Wheel and Ctrl+Wheel MUST zoom without changing z or radius.outer!
    struct rect canvas = chrome_elem_rect(chrome_view_editor, str_lit("canvas"));
    struct pos mid = make_pos(canvas.x + canvas.w / 2, canvas.y + canvas.h / 2);
    float z_before = pt->z;
    float r_before = pt->radius.outer;

    session_set_zoom(1.0);
    editor_scroll_at(mid, 1.0, ev_mods_nil);
    expect_gt(session_zoom(), 1.0);
    expect_near(pt->z, z_before, 1e-6f);
    expect_near(pt->radius.outer, r_before, 1e-6f);

    session_set_zoom(1.0);
    editor_scroll_at(mid, 1.0, ev_mods_ctrl);
    expect_gt(session_zoom(), 1.0);
    expect_near(pt->z, z_before, 1e-6f);
    expect_near(pt->radius.outer, r_before, 1e-6f);

    // Shift+Wheel (+/-0.25g z), Shift+Alt+Wheel (+/-0.05g z), Alt+Wheel (+/-0.5g radius)
    // adjust the light WITHOUT zooming!
    session_set_zoom(1.0);
    editor_scroll_at(mid, 1.0, ev_mods_shift);
    expect_near(session_zoom(), 1.0, 1e-9);
    expect_near(pt->z, z_before + 0.25f, 1e-4f);

    editor_scroll_at(mid, 1.0, ev_mods_shift | ev_mods_alt);
    expect_near(session_zoom(), 1.0, 1e-9);
    expect_near(pt->z, z_before + 0.30f, 1e-4f);

    editor_scroll_at(mid, 1.0, ev_mods_alt);
    expect_near(session_zoom(), 1.0, 1e-9);
    expect_near(pt->radius.outer, r_before + 0.5f, 1e-4f);

    // 6. Escape deselects; switch creation default to Cone and drag-create & aim Cone light.
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect_eq(session_select_count(), 0U);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_kind_cone", ev_mods_nil);

    editor_drag_at(
            ev_button_left,
            editor_world_to_screen(make_pt(10.0, 10.0)),
            editor_world_to_screen(make_pt(14.0, 10.0)),
            ev_mods_nil);
    require(expect_eq(lvl->lights.len, 2U));
    map_id cone_id = lvl->lights.v[1].id;
    const struct map_light *cone = map_light_get_c(m, cone_id);
    require_not_null(cone);
    expect_eq(cone->kind, map_light_cone);
    expect_near(cone->pos.x, 10.0, 1e-6);
    expect_near(cone->pos.y, 10.0, 1e-6);
    expect_near(cone->radius.outer, 4.0f, 0.1f);
    expect_near(cone->angle, 0.0f, 0.05f);

    // Drag cone aim handle downward (+90 deg) and +spread handle wider.
    struct pos aim_px = editor_world_to_screen(
            make_pt(cone->pos.x + (double) cone->radius.outer, cone->pos.y));
    light_test_drag_checked_dyn(aim_px, editor_world_to_screen(make_pt(10.0, 15.0)), cone_id);
    expect_near(cone->angle, f32_pi * 0.5f, 0.08f);
    expect_near(cone->radius.outer, 5.0f, 0.1f);

    double sp_ang = (double) cone->angle + (double) cone->cone.spread;
    struct pos sp_px = editor_world_to_screen(make_pt(
            cone->pos.x + (double) cone->radius.outer * cos(sp_ang),
            cone->pos.y + (double) cone->radius.outer * sin(sp_ang)));
    double target_ang = (double) cone->angle + (75.0 * M_PI / 180.0);
    struct pos sp_dst = editor_world_to_screen(make_pt(
            cone->pos.x + (double) cone->radius.outer * cos(target_ang),
            cone->pos.y + (double) cone->radius.outer * sin(target_ang)));
    light_test_drag_checked_dyn(sp_px, sp_dst, cone_id);
    expect_near(cone->cone.spread, (float) (75.0 * M_PI / 180.0), 0.08f);

    // Delete key deletes selected cone light.
    editor_test_press_key(ev_key_delete, ev_mods_nil);
    expect_eq(lvl->lights.len, 1U);
    expect_eq(session_select_count(), 0U);

    editor_test_end();
}


// -----------------------------------------------------------------------------
// 3. Select (V) integration: Filter, Lights tree, Inspector, Groups, Clipboard
// -----------------------------------------------------------------------------

static void t_editor_light_select_integration_and_clipboard(void)
{
    tools_test_full_begin();
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(8.0, 8.0));
    chrome_workspace_set_tool(session_tool_select, true);
    engine_step();

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    struct map_light ldef = map_light_default(map_light_point);
    strbuf_set_cstr(&ldef.name, "Torch A");
    ldef.pos = make_pt(5.0, 5.0);
    map_id lid = session_add_light(lvl->id, &ldef);
    map_light_free(&ldef);
    require(expect_ne(lid, map_id_nil));

    map_id oid = sel_test_add_obj(lvl->active_layer, 8.0, 5.0, "Crate", nullptr);
    require(expect_ne(oid, map_id_nil));
    engine_step();

    struct ui_panel *tp = ui_focus_panel();
    if (!tp) {
        tools_test_click_elem(test_loc_here(), chrome_view_tool, "panel", ev_mods_nil);
        tp = ui_focus_panel();
    }
    require_not_null(tp);
    struct ui_tree *tree = (struct ui_tree *) ui_layout_find_id(
            &tp->layout, str_lit("select.select_tree"));
    require_not_null(tree);

    // 1. Lights top group exists in Items tree; 8th Light filter solos Lights cleanly.
    const uint64_t lights_grp = (0xFFULL << 56) | 3ULL;
    expect_ne(ui_tree_user(tree, lights_grp), ui_tree_node_nil);
    expect_ne(ui_tree_user(tree, lid), ui_tree_node_nil);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.filter_light", ev_mods_alt);
    expect_ne(ui_tree_user(tree, lid), ui_tree_node_nil);
    expect_eq(ui_tree_user(tree, oid), ui_tree_node_nil);
    tools_test_click_pos(editor_world_to_screen(make_pt(8.0, 5.0)), ev_mods_nil, 1);
    expect_eq(session_select_count(), 0U);
    tools_test_click_pos(editor_world_to_screen(make_pt(5.0, 5.0)), ev_mods_nil, 1);
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], lid);

    // 2. Standalone Sources Inspector reuse: tabs/Ambiance/Heights & Layer/Z-order hidden.
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.light_z"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.light_radius"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.tab_sources"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.tab_ambiance"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.tab_heights"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("select.insp_layer"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("select.z_back"))));

    // 3. Zoom preservation in Select (V) with single light selected + Shift+Wheel.
    struct rect canvas = chrome_elem_rect(chrome_view_editor, str_lit("canvas"));
    struct pos mid = make_pos(canvas.x + canvas.w / 2, canvas.y + canvas.h / 2);
    const struct map_light *lptr = map_light_get_c(m, lid);
    float z0 = lptr->z;

    session_set_zoom(1.0);
    editor_scroll_at(mid, 1.0, ev_mods_nil);
    expect_gt(session_zoom(), 1.0);
    expect_near(lptr->z, z0, 1e-6f);

    session_set_zoom(1.0);
    editor_scroll_at(mid, 1.0, ev_mods_shift);
    expect_near(session_zoom(), 1.0, 1e-9);
    expect_near(lptr->z, z0 + 0.25f, 1e-4f);

    // 4. Reset filter, group Object + Light (Ctrl+G), and Duplicate (Ctrl+D).
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.filter_reset", ev_mods_nil);
    const map_id grp_ids[2] = { oid, lid };
    session_select_set(grp_ids, 2);
    engine_step();
    editor_test_press_key('g', ev_mods_ctrl);
    require(expect_eq(session_select_count(), 1U));
    map_id gid = session_select_ids()[0];
    expect_eq(map_id_kind(gid), map_kind_group);
    expect_ne(ui_tree_user(tree, gid), ui_tree_node_nil);
    expect_ne(ui_tree_user(tree, lid), ui_tree_node_nil);

    editor_test_press_key('d', ev_mods_ctrl);
    expect_eq(lvl->lights.len, 2U);
    expect_eq(lvl->objects.len, 2U);
    expect_eq(lvl->groups.len, 2U);

    // Ungroup & copy/paste single light.
    session_select_set(&gid, 1);
    editor_test_press_key('g', ev_mods_ctrl | ev_mods_shift);
    session_select_set(&lid, 1);
    editor_test_press_key('c', ev_mods_ctrl);
    ev_inject_mouse(editor_world_to_screen(make_pt(11.0, 9.0)), true);
    engine_step();
    editor_test_press_key('v', ev_mods_ctrl);
    expect_eq(lvl->lights.len, 3U);

    editor_test_end();
}


// -----------------------------------------------------------------------------
// 4. Headless-GL lit canvas rendering (albedo + roof_mask + shadow_h + unlit)
// -----------------------------------------------------------------------------

static void t_editor_light_headless_render(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_light_render_XXXXXX");
    require(tmp.ok);

    char root[PATH_MAX] = {0}, cfg[PATH_MAX] = {0}, cache[PATH_MAX] = {0};
    test_join_path(root, sizeof(root), tmp.path, "root");
    test_join_path(cfg, sizeof(cfg), tmp.path, "assets.cfg");
    test_join_path(cache, sizeof(cache), tmp.path, "cache");

    area_test_write_tex(root, "textures/terrain/bright_floor.png", 32, make_rgba(220, 220, 220, 255));
    area_test_write_tex(root, "textures/objects/tall_pillar.png", 128, make_rgba(180, 180, 180, 255));
    area_test_write_tex(root, "textures/objects/gm_note.png", 128, make_rgba(240, 230, 80, 255));

    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(800, 600),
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

    area_test_drain_tex(db, "fs:default/textures/terrain/bright_floor.png");
    area_test_drain_tex(db, "fs:default/textures/objects/tall_pillar.png");
    area_test_drain_tex(db, "fs:default/textures/objects/gm_note.png");

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    session_set_grid(false);
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(8.0, 6.0));
    chrome_workspace_set_tool(session_tool_wall, false);

    // Dark indoor ambient, bright sun from upper-left (-x/-y -> casts shadow toward +x/+y).
    struct map_light_env env = map_light_env_default();
    env.ambient.out = (struct map_light_amb) { .enabled = true, .color = rgba_white(), .intensity = 0.8f };
    env.ambient.in  = (struct map_light_amb) { .enabled = true, .color = make_rgba(20, 20, 30, 255), .intensity = 0.05f };
    env.sun = (typeof(env.sun)) {
        .enabled = true,
        .color = rgba_white(),
        .intensity = 1.6f,
        .azimuth = 0.785398f,
        .elevation = 0.60f,
        .softness = 0.01f,
    };
    env.shadows = (typeof(env.shadows)) { .hard_walls = false, .obj_shadows = true };
    expect(session_set_level_lighting(lvl->id, &env, str_lit("Test Env"), 0));

    // Floor layer (shadow_h = 0), printable pillar layer (shadow_h = 2.0), and GM Notes.
    map_id print_lyr = lvl->active_layer;
    expect(session_set_layer_height(print_lyr, 2.0, 0));

    struct map_layer_def fl_def = {
        .name = strbuf_from(str_lit("Floor Base")),
        .shadow_h = 0.0,
        .visible = true,
        .printable = true,
    };
    map_id floor_lyr = session_add_layer(lvl->id, &fl_def, 0);
    map_layer_def_free(&fl_def);
    require(expect_ne(floor_lyr, map_id_nil));
    require(expect_ne(floor_lyr, print_lyr));

    struct map_layer_def gm_def = {
        .name = strbuf_from(str_lit("GM Notes")),
        .shadow_h = 0.0,
        .visible = true,
        .printable = false,
    };
    map_id gm_lyr = session_add_layer(lvl->id, &gm_def, lvl->layers.len);
    map_layer_def_free(&gm_def);
    require(expect_ne(gm_lyr, map_id_nil));

    // Floor area across [1..15] x [1..11] (unroofed) + roofed room [10..14] x [2..5].
    map_id floor_area = area_test_add_rect(lvl->id, make_pt(1.0, 1.0), make_pt(15.0, 11.0));
    require(expect_ne(floor_area, map_id_nil));
    struct map_area_op fop = map_area_op_default(map_area_op_floor);
    map_asset_ref_set(&fop.floor.asset, str_lit("fs:default/textures/terrain/bright_floor.png"), 32, 32);
    expect_ne(session_add_area_op(floor_area, floor_lyr, &fop), map_id_nil);
    map_area_op_free(&fop);

    map_id roof_area = area_test_add_rect(lvl->id, make_pt(10.0, 2.0), make_pt(14.0, 5.0));
    require(expect_ne(roof_area, map_id_nil));
    expect(session_set_area_props(roof_area, str_lit("Roof"), true));

    // Tall pillar on printable layer at (4.0, 4.0) casts shadow toward (5.5, 5.5).
    struct map_object pillar = map_object_default();
    pillar.pos = make_pt(4.0, 4.0);
    pillar.scale = 2.0;
    map_asset_ref_set(&pillar.asset, str_lit("fs:default/textures/objects/tall_pillar.png"), 128, 128);
    expect_ne(session_add_object(print_lyr, &pillar), map_id_nil);
    map_object_free(&pillar);

    // Non-printable note inside the dark roofed room at (12.0, 3.5) -> must stay bright unlit!
    struct map_object note = map_object_default();
    note.pos = make_pt(12.0, 3.5);
    note.scale = 1.0;
    map_asset_ref_set(&note.asset, str_lit("fs:default/textures/objects/gm_note.png"), 128, 128);
    expect_ne(session_add_object(gm_lyr, &note), map_id_nil);
    map_object_free(&note);

    session_set_lighting(true);
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    locus_cleanup(image_free) struct image lit_img = engine_capture();

    // Outdoor sunlit floor (4.0, 8.0) must be much brighter than dark roofed floor (10.5, 4.0).
    struct rgba out_px = light_test_sample(&lit_img, editor_world_to_screen(make_pt(4.0, 8.0)));
    struct rgba roof_px = light_test_sample(&lit_img, editor_world_to_screen(make_pt(10.5, 4.0)));
    expect_gt(light_test_luma(out_px), light_test_luma(roof_px) + 120U);

    // Shadow behind tall pillar (5.4, 5.4) must be darker than sunlit outdoor floor (4.0, 8.0).
    struct rgba sh_px = light_test_sample(&lit_img, editor_world_to_screen(make_pt(5.4, 5.4)));
    expect_lt(light_test_luma(sh_px) + 40U, light_test_luma(out_px));

    // Non-printable GM Note inside dark roofed room must remain unlit & bright yellow.
    struct rgba gm_px = light_test_sample(&lit_img, editor_world_to_screen(make_pt(12.0, 3.5)));
    expect_gt((uint32_t) gm_px.r, 150U);
    expect_gt((uint32_t) gm_px.g, 150U);

    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
}
