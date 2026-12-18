/* curve_render_test.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// snap & magnetic vertex snap tests
// -----------------------------------------------------------------------------

static map_id editor_test_add_layer(map_id lvl_id, const char *name, size_t at_ix)
{
    struct map_layer_def def = {
        .name = strbuf_from(make_str_cstr(name)),
        .shadow_h = 1.0,
        .visible = true,
        .printable = true,
    };
    map_id id = session_add_layer(lvl_id, &def, at_ix);
    map_layer_def_free(&def);
    return id;
}

static void t_editor_snap_and_shift_invert(void)
{
    editor_test_begin();
    engine_step();

    struct map *m = session_map();
    require_not_null(m);
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);
    map_id layer_active = lvl->active_layer;

    // Default snap is ON; Shift inverts snap.
    expect(session_snap());
    ev_inject_mods(ev_mods_nil);
    expect(editor_effective_snap());
    ev_inject_mods(ev_mods_shift);
    expect(!editor_effective_snap());

    session_set_snap(false);
    ev_inject_mods(ev_mods_nil);
    expect(!editor_effective_snap());
    ev_inject_mods(ev_mods_shift);
    expect(editor_effective_snap());
    ev_inject_mods(ev_mods_nil);
    session_set_snap(true);

    // Add a visible unlocked path with vertex at (2.30, 3.30).
    struct map_path p = map_path_default();
    map_curve_push(&p.curve, make_pt(2.30, 3.30));
    map_curve_push(&p.curve, make_pt(5.30, 3.30));
    map_id pid = session_add_path(layer_active, &p);
    map_path_free(&p);
    require(expect_ne(pid, map_id_nil));

    // Add a locked layer path with vertex at (8.30, 3.30) and a hidden layer path at (10.30, 3.30).
    map_id locked_layer = editor_test_add_layer(lvl->id, "Locked", lvl->layers.len);
    require(expect_ne(locked_layer, map_id_nil));
    struct map_wall w_lock = map_wall_default();
    map_curve_push(&w_lock.curve, make_pt(8.30, 3.30));
    map_curve_push(&w_lock.curve, make_pt(9.30, 3.30));
    require(expect_ne(session_add_wall(locked_layer, &w_lock), map_id_nil));
    map_wall_free(&w_lock);
    expect(session_set_layer_locked(locked_layer, true));

    map_id hidden_layer = editor_test_add_layer(lvl->id, "Hidden", lvl->layers.len);
    require(expect_ne(hidden_layer, map_id_nil));
    struct map_path p_hid = map_path_default();
    map_curve_push(&p_hid.curve, make_pt(10.30, 3.30));
    map_curve_push(&p_hid.curve, make_pt(11.30, 3.30));
    require(expect_ne(session_add_path(hidden_layer, &p_hid), map_id_nil));
    map_path_free(&p_hid);
    expect(session_set_layer_visible(hidden_layer, false));

    // Within 10px at 64px/cell (0.15625 cells): magnetic vertex snap beats grid snap.
    struct editor_snap_pt sp = editor_snap_curve_pt(
            m, make_pt(2.34, 3.34), map_id_nil, SIZE_MAX, 64.0);
    expect(sp.snapped_vert);
    expect(!sp.snapped_grid);
    expect_near(sp.world.x, 2.30, 1e-9);
    expect_near(sp.world.y, 3.30, 1e-9);

    // Skipping (pid, 0) avoids self-snap and falls back to grid snap.
    struct editor_snap_pt sp_skip = editor_snap_curve_pt(
            m, make_pt(2.34, 3.34), pid, 0, 64.0);
    expect(!sp_skip.snapped_vert);
    expect(sp_skip.snapped_grid);
    expect_near(sp_skip.world.x, 2.0, 1e-9);
    expect_near(sp_skip.world.y, 3.0, 1e-9);

    // Locked and invisible layers do NOT magnetically snap.
    struct editor_snap_pt sp_lock = editor_snap_curve_pt(
            m, make_pt(8.32, 3.32), map_id_nil, SIZE_MAX, 64.0);
    expect(!sp_lock.snapped_vert);
    expect(sp_lock.snapped_grid);

    struct editor_snap_pt sp_hid = editor_snap_curve_pt(
            m, make_pt(10.32, 3.32), map_id_nil, SIZE_MAX, 64.0);
    expect(!sp_hid.snapped_vert);
    expect(sp_hid.snapped_grid);

    // Farther than 10px falls back to grid snap (or raw when Shift disables snap).
    struct editor_snap_pt sp_far = editor_snap_curve_pt(
            m, make_pt(2.60, 3.60), map_id_nil, SIZE_MAX, 64.0);
    expect(!sp_far.snapped_vert);
    expect(sp_far.snapped_grid);
    expect_near(sp_far.world.x, 3.0, 1e-9);
    expect_near(sp_far.world.y, 4.0, 1e-9);

    ev_inject_mods(ev_mods_shift);
    struct editor_snap_pt sp_raw = editor_snap_curve_pt(
            m, make_pt(2.60, 3.60), map_id_nil, SIZE_MAX, 64.0);
    expect(!sp_raw.snapped_vert);
    expect(!sp_raw.snapped_grid);
    expect_near(sp_raw.world.x, 2.60, 1e-9);
    expect_near(sp_raw.world.y, 3.60, 1e-9);
    ev_inject_mods(ev_mods_nil);

    editor_test_end();
}


// -----------------------------------------------------------------------------
// curve_edit draw & direct handle editing tests
// -----------------------------------------------------------------------------

struct editor_curve_spy_tool
{
    struct editor_curve_edit ce;
    bool finished;
    bool canceled;
    struct rect area;
};

static struct editor_curve_spy_tool *editor_curve_spy = nullptr;

static void *editor_curve_spy_init(enum session_tool)
{
    struct editor_curve_spy_tool *t = mem_alloc_t(t);
    editor_curve_spy = t;
    return t;
}

static void editor_curve_spy_free(void *ctx)
{
    struct editor_curve_spy_tool *t = ctx;
    editor_curve_edit_free(&t->ce);
    if (editor_curve_spy == t) editor_curve_spy = nullptr;
    mem_free(t);
}

static void editor_curve_spy_canvas_event(void *ctx, struct rect area)
{
    struct editor_curve_spy_tool *t = ctx;
    t->area = area;
    if (t->ce.mode == editor_curve_idle) return;
    bool fin = false, can = false;
    editor_curve_event(&t->ce, area, &fin, &can);
    if (fin) t->finished = true;
    if (can) t->canceled = true;
}

static void editor_curve_spy_canvas_render(void *ctx, render_layer base, struct rect area)
{
    struct editor_curve_spy_tool *t = ctx;
    editor_curve_render(&t->ce, base, area);
}

static const struct editor_tool_ops editor_curve_spy_ops = {
    .init = editor_curve_spy_init,
    .free = editor_curve_spy_free,
    .canvas_event = editor_curve_spy_canvas_event,
    .canvas_render = editor_curve_spy_canvas_render,
};

static void editor_curve_move_and_step(struct pos p)
{
    ev_inject_mouse(p, true);
    engine_step();
}

static void editor_curve_click_at(struct pos p, uint8_t clicks)
{
    ev_inject_mouse(p, true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, clicks);
    engine_step();
    ev_inject_button_clicks(ev_button_left, ev_state_up, ev_mods_nil, clicks);
    engine_step();
}

static void editor_curve_dblclick_at(struct pos p)
{
    editor_curve_click_at(p, 1);
    editor_curve_click_at(p, 2);
}

static void t_editor_curve_draw_workflow(void)
{
    editor_test_begin();
    editor_set_tool_ops(session_tool_path, &editor_curve_spy_ops);
    chrome_workspace_set_tool(session_tool_path, false);
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(5.0, 5.0));
    engine_step();

    require_not_null(editor_curve_spy);
    struct rect canvas = chrome_elem_rect(chrome_view_editor, str_lit("canvas"));
    struct editor_curve_edit *ce = &editor_curve_spy->ce;

    // Start draw, place 2nd point, pull C1 handles on 3rd point, then Backspace back to cancel.
    editor_curve_start_draw(ce, make_pt(2.0, 2.0), false);
    expect_eq(ce->mode, editor_curve_draw);
    expect_eq(ce->draft.pts.len, 1U);

    editor_curve_click_at(editor_world_to_screen(make_pt(5.0, 2.0)), 1);
    expect_eq(ce->draft.pts.len, 2U);

    // Click-drag on 3rd vertex pulls symmetric cubic tangent handles.
    struct pos p3 = editor_world_to_screen(make_pt(5.0, 5.0));
    ev_inject_mouse(p3, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    expect_eq(ce->draft.pts.len, 3U);
    expect(ce->pulling);
    ev_inject_mouse(make_pos(p3.x + 32, p3.y), true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect(!ce->pulling);
    expect(ce->has_next_c1);
    expect_eq(ce->draft.segs.v[1].kind, map_seg_cubic);

    // Backspace pops vertices and cancels when < 1 vertex remains.
    editor_test_press_key(ev_key_backspace, ev_mods_nil);
    expect_eq(ce->draft.pts.len, 2U);
    expect(!editor_curve_spy->canceled);
    editor_test_press_key(ev_key_backspace, ev_mods_nil);
    expect_eq(ce->draft.pts.len, 1U);
    editor_test_press_key(ev_key_backspace, ev_mods_nil);
    expect(editor_curve_spy->canceled);
    editor_curve_clear(ce);
    editor_curve_spy->canceled = false;

    // Close loop by clicking pts[0] when draft.pts.len >= 2.
    editor_curve_start_draw(ce, make_pt(2.0, 2.0), false);
    editor_curve_click_at(editor_world_to_screen(make_pt(6.0, 2.0)), 1);
    editor_curve_click_at(editor_world_to_screen(make_pt(6.0, 6.0)), 1);
    struct pos p0 = editor_world_to_screen(make_pt(2.0, 2.0));
    editor_curve_move_and_step(make_pos(p0.x + 3, p0.y));
    expect(ce->close_hover);
    editor_curve_click_at(make_pos(p0.x + 3, p0.y), 1);
    expect(editor_curve_spy->finished);
    expect(ce->draft.closed);
    expect_eq(ce->draft.pts.len, 3U);
    editor_curve_clear(ce);
    editor_curve_spy->finished = false;

    // Double-click finishes without adding a duplicate 2nd-click vertex; Enter also finishes.
    editor_curve_start_draw(ce, make_pt(2.0, 2.0), false);
    struct pos p_end = editor_world_to_screen(make_pt(6.0, 2.0));
    editor_curve_dblclick_at(p_end);
    expect(editor_curve_spy->finished);
    expect_eq(ce->draft.pts.len, 2U);
    editor_curve_clear(ce);
    editor_curve_spy->finished = false;

    editor_curve_start_draw(ce, make_pt(2.0, 2.0), false);
    editor_curve_click_at(p_end, 1);
    editor_test_press_key(ev_key_return, ev_mods_nil);
    expect(editor_curve_spy->finished);
    editor_curve_clear(ce);
    editor_curve_spy->finished = false;

    // Short right-click (<= 4px drag) cancels draw via editor_right_clicked().
    editor_curve_start_draw(ce, make_pt(2.0, 2.0), false);
    struct pos mid = make_pos(canvas.x + canvas.w / 2, canvas.y + canvas.h / 2);
    editor_drag_at(ev_button_right, mid, make_pos(mid.x + 2, mid.y), ev_mods_nil);
    expect(editor_curve_spy->canceled);
    editor_curve_clear(ce);

    editor_set_tool_ops(session_tool_path, nullptr);
    editor_test_end();
}

static void t_editor_curve_direct_handles(void)
{
    editor_test_begin();
    editor_set_tool_ops(session_tool_path, &editor_curve_spy_ops);
    chrome_workspace_set_tool(session_tool_path, false);
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(5.0, 5.0));
    session_set_snap(true);
    engine_step();

    struct map *m = session_map();
    require_not_null(m);
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    struct map_path init_p = map_path_default();
    map_curve_push(&init_p.curve, make_pt(2.0, 2.0));
    map_curve_push(&init_p.curve, make_pt(6.0, 2.0));
    map_curve_push(&init_p.curve, make_pt(6.0, 6.0));
    map_id pid = session_add_path(lvl->active_layer, &init_p);
    map_path_free(&init_p);
    require(expect_ne(pid, map_id_nil));

    struct editor_curve_edit *ce = &editor_curve_spy->ce;
    require(expect(editor_curve_bind_entity(ce, pid)));
    expect_eq(editor_curve_edit_entity(), pid);
    engine_step();

    // 1. Vertex drag (snapped to grid) + coalesce_break on release (single undo reverts whole drag).
    struct pos v1_px = editor_world_to_screen(make_pt(6.0, 2.0));
    struct pos v1_mid_px = editor_world_to_screen(make_pt(6.95, 2.05));
    struct pos v1_dst = editor_world_to_screen(make_pt(7.08, 2.05));
    ev_inject_mouse(v1_px, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(v1_mid_px, true);
    engine_step();
    ev_inject_mouse(v1_dst, true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    const struct map_path *mp = map_path_get_c(m, pid);
    expect_near(mp->curve.pts.v[1].pos.x, 7.0, 1e-9);
    expect_near(mp->curve.pts.v[1].pos.y, 2.0, 1e-9);
    session_undo();
    engine_step();
    expect_near(mp->curve.pts.v[1].pos.x, 6.0, 1e-9);
    expect_near(mp->curve.pts.v[1].pos.y, 2.0, 1e-9);

    // Real 2-step double-click vertex toggles smooth on/off without moving vertex.
    editor_curve_move_and_step(v1_px);
    expect_eq(ce->hover.kind, editor_curve_hit_vert);
    editor_curve_dblclick_at(v1_px);
    expect(mp->curve.pts.v[1].smooth);
    editor_curve_dblclick_at(v1_px);
    expect(!mp->curve.pts.v[1].smooth);

    // Off-grid vertex smooth-toggle under snap-on must NOT snap/move vertex on Click 1.
    struct map_curve off_c = {0};
    map_curve_push(&off_c, make_pt(2.0, 2.0));
    map_curve_push(&off_c, make_pt(6.3, 2.3));
    map_curve_push(&off_c, make_pt(6.0, 6.0));
    expect(session_set_entity_curve(pid, &off_c, str_lit("OffGrid"), 0));
    map_curve_free(&off_c);
    engine_step();
    struct pos off_v1_px = editor_world_to_screen(make_pt(6.3, 2.3));
    editor_curve_move_and_step(off_v1_px);
    expect_eq(ce->hover.kind, editor_curve_hit_vert);
    editor_curve_click_at(off_v1_px, 1);
    expect_near(mp->curve.pts.v[1].pos.x, 6.3, 1e-9);
    expect_near(mp->curve.pts.v[1].pos.y, 2.3, 1e-9);
    expect(!mp->curve.pts.v[1].smooth);
    editor_curve_click_at(off_v1_px, 2);
    expect_near(mp->curve.pts.v[1].pos.x, 6.3, 1e-9);
    expect_near(mp->curve.pts.v[1].pos.y, 2.3, 1e-9);
    expect(mp->curve.pts.v[1].smooth);
    editor_curve_dblclick_at(off_v1_px);
    expect(!mp->curve.pts.v[1].smooth);

    // Straight edge off-center double-click under snap-on inserts vertex without bending on Click 1.
    struct pos straight_off_px = editor_world_to_screen(make_pt(6.0, 5.0));
    editor_curve_move_and_step(straight_off_px);
    expect_eq(ce->hover.kind, editor_curve_hit_edge);
    editor_curve_click_at(straight_off_px, 1);
    expect_eq(mp->curve.segs.v[1].kind, map_seg_line);
    expect_eq(mp->curve.pts.len, 3U);
    editor_curve_click_at(straight_off_px, 2);
    expect_eq(mp->curve.pts.len, 4U);
    editor_test_press_key(ev_key_delete, ev_mods_nil);
    expect_eq(mp->curve.pts.len, 3U);

    // Restore on-grid triangle for fillet, bulge, and handle checks.
    struct map_curve tri_c = {0};
    map_curve_push(&tri_c, make_pt(2.0, 2.0));
    map_curve_push(&tri_c, make_pt(6.0, 2.0));
    map_curve_push(&tri_c, make_pt(6.0, 6.0));
    expect(session_set_entity_curve(pid, &tri_c, str_lit("Tri"), 0));
    map_curve_free(&tri_c);
    engine_step();

    // 2. Inner corner fillet ring drag inward along bisector (-1/sqrt(2), +1/sqrt(2)), snapped.
    struct pos f_start = make_pos(v1_px.x - 10, v1_px.y + 10);
    struct pos f_dst = editor_world_to_screen(make_pt(6.0 - 0.5, 2.0 + 0.5));
    editor_curve_move_and_step(f_start);
    expect_eq(ce->hover.kind, editor_curve_hit_fillet);
    editor_drag_at(ev_button_left, f_start, f_dst, ev_mods_nil);
    expect_gt(mp->curve.pts.v[1].fillet, 0.5);

    // Reset fillet by dragging to corner & release, or double-click vertex smooth toggle twice.
    editor_drag_at(ev_button_left, editor_world_to_screen(ce->hover.world), v1_px, ev_mods_nil);

    // 3. Edge midpoint diamond drag bulges circular arc and snaps to 90 deg (sqrt(2)-1).
    struct map_curve clean_c = {0};
    map_curve_push(&clean_c, make_pt(2.0, 2.0));
    map_curve_push(&clean_c, make_pt(6.0, 2.0));
    map_curve_push(&clean_c, make_pt(6.0, 6.0));
    expect(session_set_entity_curve(pid, &clean_c, str_lit("Reset"), 0));
    map_curve_free(&clean_c);
    engine_step();

    // Segment 0 is (2,2)->(6,2): chord L = 4, n_left = (0, -1), 90 deg apex at (4, 2 - 2*(sqrt(2)-1)).
    struct pos mid0_px = editor_world_to_screen(make_pt(4.0, 2.0));
    double apex_y90 = 2.0 - 2.0 * (M_SQRT2 - 1.0);
    editor_curve_move_and_step(mid0_px);
    expect_eq(ce->hover.kind, editor_curve_hit_mid);
    editor_drag_at(
            ev_button_left, mid0_px, editor_world_to_screen(make_pt(4.0, apex_y90)), ev_mods_nil);
    expect_eq(mp->curve.segs.v[0].kind, map_seg_bulge);
    expect_near(mp->curve.segs.v[0].bulge, M_SQRT2 - 1.0, 1e-6);

    // Real 2-step double-click midpoint resets segment straight.
    editor_curve_move_and_step(editor_world_to_screen(make_pt(4.0, apex_y90)));
    expect_eq(ce->hover.kind, editor_curve_hit_mid);
    editor_curve_dblclick_at(editor_world_to_screen(make_pt(4.0, apex_y90)));
    expect_eq(mp->curve.segs.v[0].kind, map_seg_line);

    // 4. Off-center edge drag bends into cubic Bezier + tangent handle 45 deg snap.
    struct pos off_px = editor_world_to_screen(make_pt(3.0, 2.0));
    editor_curve_move_and_step(off_px);
    expect_eq(ce->hover.kind, editor_curve_hit_edge);
    editor_drag_at(ev_button_left, off_px, make_pos(off_px.x, off_px.y - 32), ev_mods_nil);
    expect_eq(mp->curve.segs.v[0].kind, map_seg_cubic);

    struct pos h1_px = editor_world_to_screen(mp->curve.segs.v[0].c1);
    struct pos h1_dst = make_pos(
            editor_world_to_screen(make_pt(2.0, 2.0)).x + 60,
            editor_world_to_screen(make_pt(2.0, 2.0)).y - 55); // near -45 deg
    editor_curve_move_and_step(h1_px);
    expect_eq(ce->hover.kind, editor_curve_hit_handle);
    editor_drag_at(ev_button_left, h1_px, h1_dst, ev_mods_nil);
    struct pt d_h1 = pt_sub(mp->curve.segs.v[0].c1, mp->curve.pts.v[0].pos);
    expect_near(d_h1.x, -d_h1.y, 1e-6);

    // 5. Real 2-step double-click off-center edge inserts vertex; Delete removes it.
    struct map_curve_sample smp = {0};
    double s_mid = 0.0;
    require(map_curve_seg_to_arc(&ce->flat, 1, 0.25, &s_mid));
    require(map_curve_eval_arc(&ce->flat, s_mid, &smp));
    struct pos ins_px = editor_world_to_screen(smp.pos);
    editor_curve_move_and_step(ins_px);
    expect_eq(ce->hover.kind, editor_curve_hit_edge);
    editor_curve_dblclick_at(ins_px);
    expect_eq(mp->curve.pts.len, 4U);

    editor_test_press_key(ev_key_delete, ev_mods_nil);
    expect_eq(mp->curve.pts.len, 3U);

    // 6. Self-intersection produces non-empty self_hits for red highlight rendering.
    struct map_curve bow = {0};
    map_curve_push(&bow, make_pt(2.0, 2.0));
    map_curve_push(&bow, make_pt(6.0, 6.0));
    map_curve_push(&bow, make_pt(6.0, 2.0));
    map_curve_push(&bow, make_pt(2.0, 6.0));
    expect(session_set_entity_curve(pid, &bow, str_lit("Bowtie"), 0));
    map_curve_free(&bow);
    engine_step();
    expect_gt(ce->flat.self_hits.len, 0U);

    editor_curve_clear(ce);
    expect_eq(editor_curve_edit_entity(), map_id_nil);
    editor_set_tool_ops(session_tool_path, nullptr);
    editor_test_end();
}


// -----------------------------------------------------------------------------
// headless GL entity rendering, caps, portals & alpha_mask Highlight Tint
// -----------------------------------------------------------------------------

static void t_editor_render_entities_and_highlight(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_editor_ent_XXXXXX");
    require(tmp.ok);

    char root[PATH_MAX] = {0}, cfg[PATH_MAX] = {0}, cache[PATH_MAX] = {0};
    char dir_p[PATH_MAX] = {0}, dir_w[PATH_MAX] = {0}, dir_d[PATH_MAX] = {0};
    char path_png[PATH_MAX] = {0}, wall_png[PATH_MAX] = {0};
    char end_png[PATH_MAX] = {0}, door_png[PATH_MAX] = {0};
    test_join_path(root, sizeof(root), tmp.path, "root");
    test_join_path(cfg, sizeof(cfg), tmp.path, "assets.cfg");
    test_join_path(cache, sizeof(cache), tmp.path, "cache");
    test_join_path(dir_p, sizeof(dir_p), root, "textures/paths");
    test_join_path(dir_w, sizeof(dir_w), root, "textures/walls");
    test_join_path(dir_d, sizeof(dir_d), root, "textures/portals");
    test_join_path(path_png, sizeof(path_png), dir_p, "black_path.png");
    test_join_path(wall_png, sizeof(wall_png), dir_w, "black_wall.png");
    test_join_path(end_png,  sizeof(end_png),  dir_w, "black_wall_end.png");
    test_join_path(door_png, sizeof(door_png), dir_d, "black_door.png");
    require(dir_create_all(make_str_cstr(dir_p)));
    require(dir_create_all(make_str_cstr(dir_w)));
    require(dir_create_all(make_str_cstr(dir_d)));

    // Pure black opaque 16x16 PNGs so multiplicative tint stays (0,0,0),
    // whereas alpha_mask = true paints highlight_tint brightly over them.
    locus_cleanup(image_free) struct image blk = image_new(16, 16);
    for (size_t i = 0; i < 16U * 16U; ++i)
        blk.px[i] = make_rgba(0, 0, 0, 255);
    locus_cleanup(image_buf_free) struct image_buf png = image_encode(
            &blk, (struct image_opts) { .format = image_format_png, .lossless = true });
    require(png.data);
    char plain_png[PATH_MAX] = {0};
    test_join_path(plain_png, sizeof(plain_png), dir_w, "plain_wall.png");
    test_write_file(test_loc_here(), path_png, png.data, png.len);
    test_write_file(test_loc_here(), wall_png, png.data, png.len);
    test_write_file(test_loc_here(), end_png,  png.data, png.len);
    test_write_file(test_loc_here(), door_png, png.data, png.len);
    test_write_file(test_loc_here(), plain_png, png.data, png.len);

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

    struct str u_path = str_lit("fs:default/textures/paths/black_path.png");
    struct str u_wall = str_lit("fs:default/textures/walls/black_wall.png");
    struct str u_end  = str_lit("fs:default/textures/walls/black_wall_end.png");
    struct str u_door = str_lit("fs:default/textures/portals/black_door.png");
    asset_id aids[] = {
        assets_uri_id(u_path), assets_uri_id(u_wall),
        assets_uri_id(u_end),  assets_uri_id(u_door),
    };

    for (int i = 0; i < 300; ++i) {
        (void) assets_db_poll(db);
        bool all_ready = true;
        for (size_t k = 0; k < array_len(aids); ++k) {
            struct assets_tex tx = assets_db_tex_get(db, aids[k]);
            if (!tx.tex || tx.pending) all_ready = false;
        }
        engine_step();
        if (all_ready) break;
        sys_sleep_until(sys_now() + 2U * sys_msec);
    }
    for (size_t k = 0; k < array_len(aids); ++k)
        require(expect_ne(assets_db_tex_get(db, aids[k]).tex, 0U));

    struct map *m = session_map();
    require_not_null(m);
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);
    map_id lyr_a = lvl->active_layer;
    map_id lyr_b = editor_test_add_layer(lvl->id, "Other", lvl->layers.len);
    require(expect_ne(lyr_b, map_id_nil));
    expect(session_set_active_layer(lyr_a));

    session_set_grid(false);
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(6.0, 6.0));

    // Entity 1: Path A on active layer lyr_a along y = 4.0.
    struct map_path pa = map_path_default();
    pa.width = 1.0;
    map_asset_ref_set(&pa.asset, u_path, 16, 16);
    map_curve_push(&pa.curve, make_pt(2.0, 4.0));
    map_curve_push(&pa.curve, make_pt(6.0, 4.0));
    map_id pid_a = session_add_path(lyr_a, &pa);
    map_path_free(&pa);
    require(expect_ne(pid_a, map_id_nil));

    // Entity 2: Wall B on active layer lyr_a along y = 6.0 with end caps & anchored portal.
    struct map_wall wb = map_wall_default();
    wb.thickness = 0.8;
    map_asset_ref_set(&wb.asset, u_wall, 16, 16);
    map_asset_ref_set(&wb.end_cap, u_end, 16, 16);
    map_curve_push(&wb.curve, make_pt(2.0, 6.0));
    map_curve_push(&wb.curve, make_pt(8.0, 6.0));
    map_id wid_b = session_add_wall(lyr_a, &wb);
    map_wall_free(&wb);
    require(expect_ne(wid_b, map_id_nil));

    struct map_portal ptl = map_portal_default();
    ptl.host_id = wid_b;
    ptl.seg_ix = 0;
    ptl.seg_t = 0.5;
    ptl.width = 1.2;
    map_asset_ref_set(&ptl.asset, u_door, 16, 16);
    map_id ptl_id = session_add_portal(lyr_a, &ptl);
    map_portal_free(&ptl);
    require(expect_ne(ptl_id, map_id_nil));

    // Entity 3: Path C on non-active layer lyr_b along y = 8.0.
    struct map_path pc = map_path_default();
    pc.width = 1.0;
    map_asset_ref_set(&pc.asset, u_path, 16, 16);
    map_curve_push(&pc.curve, make_pt(2.0, 8.0));
    map_curve_push(&pc.curve, make_pt(6.0, 8.0));
    map_id pid_c = session_add_path(lyr_b, &pc);
    map_path_free(&pc);
    require(expect_ne(pid_c, map_id_nil));

    // Also add a freestanding portal (Open, flipped) to exercise freestanding pose & badge.
    struct map_portal p_free = map_portal_default();
    p_free.pos = make_pt(9.0, 6.0);
    p_free.width = 1.2;
    p_free.flipped = true;
    p_free.light_state = map_portal_open;
    map_asset_ref_set(&p_free.asset, u_door, 16, 16);
    map_id p_free_id = session_add_portal(lyr_a, &p_free);
    map_portal_free(&p_free);
    require(expect_ne(p_free_id, map_id_nil));

    // Also add a fallback (untextured) path to verify fallback rendering works cleanly.
    struct map_path p_fb = map_path_default();
    p_fb.width = 0.5;
    map_curve_push(&p_fb.curve, make_pt(8.0, 2.0));
    map_curve_push(&p_fb.curve, make_pt(10.0, 2.0));
    require(expect_ne(session_add_path(lyr_a, &p_fb), map_id_nil));
    map_path_free(&p_fb);

    // 1. Highlight OFF: black path A & black wall B & black path C all render dark (b < 15).
    session_set_highlight_active(false);
    session_select_clear();
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    locus_cleanup(image_free) struct image img_off = engine_capture();

    struct pos pos_a = editor_world_to_screen(make_pt(4.0, 4.0));
    struct pos pos_b = editor_world_to_screen(make_pt(3.0, 6.0));
    struct pos pos_c = editor_world_to_screen(make_pt(4.0, 8.0));
    struct pos pos_d = editor_world_to_screen(make_pt(5.0, 6.0));
    struct pos pos_cap = editor_world_to_screen(make_pt(1.9, 6.0));
    expect_lt(image_at(&img_off, (uint32_t) pos_a.x, (uint32_t) pos_a.y)->b, 15);
    expect_lt(image_at(&img_off, (uint32_t) pos_b.x, (uint32_t) pos_b.y)->b, 15);
    expect_lt(image_at(&img_off, (uint32_t) pos_c.x, (uint32_t) pos_c.y)->b, 15);
    expect_lt(image_at(&img_off, (uint32_t) pos_d.x, (uint32_t) pos_d.y)->b, 15);
    expect_lt(image_at(&img_off, (uint32_t) pos_cap.x, (uint32_t) pos_cap.y)->b, 15);

    // 2. Highlight ON with empty selection -> active layer (lyr_a: A, B, cap, portal D) gets
    //    alpha_mask cyan tint, while lyr_b (C) stays dark!
    session_set_highlight_active(true);
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    locus_cleanup(image_free) struct image img_hi_layer = engine_capture();

    expect_gt(image_at(&img_hi_layer, (uint32_t) pos_a.x, (uint32_t) pos_a.y)->b, 50);
    expect_gt(image_at(&img_hi_layer, (uint32_t) pos_b.x, (uint32_t) pos_b.y)->b, 50);
    expect_gt(image_at(&img_hi_layer, (uint32_t) pos_d.x, (uint32_t) pos_d.y)->b, 50);
    expect_gt(image_at(&img_hi_layer, (uint32_t) pos_cap.x, (uint32_t) pos_cap.y)->b, 50);
    expect_lt(image_at(&img_hi_layer, (uint32_t) pos_c.x, (uint32_t) pos_c.y)->b, 15);

    // Switch to portal tool so editor-only green Open badge renders at p_free center.
    chrome_workspace_set_tool(session_tool_portal, false);
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    locus_cleanup(image_free) struct image img_badge = engine_capture();
    struct pos pos_free = editor_world_to_screen(make_pt(9.0, 6.0));
    expect_gt(image_at(&img_badge, (uint32_t) pos_free.x, (uint32_t) pos_free.y)->g, 150);
    chrome_workspace_set_tool(session_tool_select, false);

    // 3. Highlight ON with selected-entity scope (only pid_c selected) -> ONLY C gets
    //    highlight tint, while A and B stay dark!
    session_select_set(&pid_c, 1);
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    locus_cleanup(image_free) struct image img_hi_sel = engine_capture();

    expect_lt(image_at(&img_hi_sel, (uint32_t) pos_a.x, (uint32_t) pos_a.y)->b, 15);
    expect_lt(image_at(&img_hi_sel, (uint32_t) pos_b.x, (uint32_t) pos_b.y)->b, 15);
    expect_gt(image_at(&img_hi_sel, (uint32_t) pos_c.x, (uint32_t) pos_c.y)->b, 50);

    // 4. Grid-snapped single clicks offset > 4px from grid intersections must NOT
    //    pull spurious cubic Bezier handles (all segments stay map_seg_line).
    session_set_snap(true);
    session_set_highlight_active(false);
    session_select_clear();
    chrome_workspace_set_tool(session_tool_wall, false);
    engine_step();
    struct pos g0 = editor_world_to_screen(make_pt(3.0, 3.0));
    struct pos g1 = editor_world_to_screen(make_pt(3.0, 5.0));
    struct pos g2 = editor_world_to_screen(make_pt(5.0, 5.0));
    editor_curve_click_at(make_pos(g0.x + 8, g0.y + 8), 1);
    editor_curve_click_at(make_pos(g1.x + 8, g1.y - 8), 1);
    editor_curve_click_at(make_pos(g2.x - 8, g2.y - 8), 1);
    editor_test_press_key(ev_key_return, ev_mods_nil);
    const struct map_level *lvl_after = map_active_level_c(m);
    require(expect_ge(lvl_after->walls.len, 2U));
    const struct map_wall *snapped_w = &lvl_after->walls.v[lvl_after->walls.len - 1U];
    require(expect_eq(map_curve_seg_count(&snapped_w->curve), 2U));
    expect_eq(snapped_w->curve.segs.v[0].kind, map_seg_line);
    expect_eq(snapped_w->curve.segs.v[1].kind, map_seg_line);
    expect(!snapped_w->curve.pts.v[0].smooth);
    expect(!snapped_w->curve.pts.v[1].smooth);
    expect(!snapped_w->curve.pts.v[2].smooth);
    chrome_workspace_set_tool(session_tool_select, false);

    // 5. Previewing an unlinked wall asset during live-audition pick clears stale
    //    end_cap rather than leaving the old wall's end_cap pixels rendered.
    asset_id unlinked_wall = assets_uri_id(str_lit("fs:default/textures/walls/plain_wall.png"));
    struct map_wall *wb_mut = map_wall_get(m, wid_b);
    require_not_null(wb_mut);
    expect_ne(wb_mut->end_cap.asset_id, asset_id_nil);
    require(session_pick_begin_entities(&wid_b, 1, asset_kind_wall));
    expect(session_pick_preview_asset(unlinked_wall));
    engine_step();
    locus_cleanup(image_free) struct image img_pick_nocap = engine_capture();
    // Cap pixel at (1.9, 6.0) was black (b < 15) when wb's black cap rendered;
    // with stale cap suppressed, canvas background shows through cleanly.
    struct rgba bg_px = *image_at(&img_pick_nocap,
            (uint32_t) editor_world_to_screen(make_pt(1.9, 5.2)).x,
            (uint32_t) editor_world_to_screen(make_pt(1.9, 5.2)).y);
    struct rgba cap_px = *image_at(&img_pick_nocap, (uint32_t) pos_cap.x, (uint32_t) pos_cap.y);
    expect_le(abs((int) cap_px.r - (int) bg_px.r), 8);
    expect_le(abs((int) cap_px.g - (int) bg_px.g), 8);
    expect_le(abs((int) cap_px.b - (int) bg_px.b), 8);
    session_pick_cancel();

    // Preview helpers smoke under headless GL.
    struct map_path pv_p = map_path_default();
    map_curve_push(&pv_p.curve, make_pt(1.0, 1.0));
    map_curve_push(&pv_p.curve, make_pt(3.0, 3.0));
    map_curve_push(&pv_p.curve, make_pt(3.0, 1.0));
    map_curve_push(&pv_p.curve, make_pt(1.0, 3.0));
    struct map_wall pv_w = map_wall_default();
    map_curve_push(&pv_w.curve, make_pt(1.0, 5.0));
    map_curve_push(&pv_w.curve, make_pt(3.0, 5.0));
    struct map_portal pv_ptl = map_portal_default();
    pv_ptl.pos = make_pt(5.0, 5.0);

    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(800, 600),
    });
    require_not_null(rt);
    render_target_begin(rt, rgba_black());
    render_layer l = render_layer_push(4);
    editor_curve_draw_dashed(l, make_pt(NAN, 0.0), make_pt(1.0, 1.0), rgba_white(), 1.0f, 64.0);
    editor_curve_draw_dashed(l, make_pt(0.0, 0.0), make_pt(INFINITY, 1.0), rgba_white(), 1.0f, 64.0);
    editor_curve_draw_dashed(l, make_pt(0.0, 0.0), make_pt(1.0, 1.0), rgba_white(), 1.0f, 0.0);
    editor_draw_path_preview(l, &pv_p, true);
    editor_draw_wall_preview(l + 2, &pv_w, nullptr, 0);
    editor_draw_portal_preview(l + 3, &pv_ptl, nullptr);
    pv_ptl.pos = make_pt(1e12, 1e12);
    editor_draw_portal_preview(l + 3, &pv_ptl, nullptr);
    render_layer_pop();
    render_target_end();
    render_target_free(rt);

    map_path_free(&pv_p);
    map_wall_free(&pv_w);
    map_portal_free(&pv_ptl);

    editor_render_invalidate();
    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
}
