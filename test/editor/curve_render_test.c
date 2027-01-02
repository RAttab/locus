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
    .canvas = {
        .event  = editor_curve_spy_canvas_event,
        .render = editor_curve_spy_canvas_render,
    },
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
    expect(ce->draw.pulling);
    ev_inject_mouse(make_pos(p3.x + 32, p3.y), true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect(!ce->draw.pulling);
    expect(ce->draw.has_c1);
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
    expect(ce->draw.close_hover);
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

    // 4b. Delete on active Bezier handle removes the Bezier (straightens to line);
    //     Undo restores it, and Backspace while hovering a handle removes it too.
    editor_test_press_key(ev_key_delete, ev_mods_nil);
    expect_eq(mp->curve.segs.v[0].kind, map_seg_line);
    expect_eq(mp->curve.pts.len, 3U);

    session_undo();
    engine_step();
    expect_eq(mp->curve.segs.v[0].kind, map_seg_cubic);

    struct pos h2_px = editor_world_to_screen(mp->curve.segs.v[0].c2);
    editor_curve_move_and_step(h2_px);
    expect_eq(ce->hover.kind, editor_curve_hit_handle);
    editor_test_press_key(ev_key_backspace, ev_mods_nil);
    expect_eq(mp->curve.segs.v[0].kind, map_seg_line);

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

    // 5b. Active modal/overlay must swallow Delete/Backspace so curve edit doesn't delete vertices behind it.
    editor_curve_move_and_step(editor_world_to_screen(make_pt(6.0, 2.0)));
    expect_eq(ce->hover.kind, editor_curve_hit_vert);
    size_t pts_before_ov = mp->curve.pts.len;
    chrome_show(chrome_view_shortcuts);
    engine_step();
    expect(ui_overlay_active());
    editor_test_press_key(ev_key_delete, ev_mods_nil);
    editor_test_press_key(ev_key_backspace, ev_mods_nil);
    expect_eq(mp->curve.pts.len, pts_before_ov);
    chrome_hide(chrome_view_shortcuts);
    engine_step();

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

static void curve_render_check_portal_zorder(
        struct test_loc loc, struct pos placed_s, struct pos hover_s,
        bool toggle_cut, bool check_hover_red, bool expect_red_high)
{
    test_scope_push(loc, "toggle=%d check_red=%d", toggle_cut, check_hover_red);
    if (toggle_cut) editor_test_press_key('c', ev_mods_nil);
    ev_inject_mouse(hover_s, true);
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    locus_cleanup(image_free) struct image img = engine_capture();

    struct rgba placed_px = *image_at(&img, (uint32_t) placed_s.x, (uint32_t) (placed_s.y - 10));
    expect_lt(placed_px.r, 20);
    expect_lt(placed_px.g, 20);
    expect_lt(placed_px.b, 20);
    if (check_hover_red) {
        struct rgba hov_px = *image_at(&img, (uint32_t) hover_s.x, (uint32_t) (hover_s.y - 16));
        if (expect_red_high) expect_gt(hov_px.r, 95);
        else expect_lt(hov_px.r, 60);
    }
    test_scope_pop();
}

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

    // Pure black opaque 256x256 PNGs (1.0 x 1.0 natural grid cells at 256 px/cell)
    // so multiplicative tint stays (0,0,0), whereas alpha_mask paints highlight_tint brightly.
    locus_cleanup(image_free) struct image blk = image_new(256, 256);
    for (size_t i = 0; i < 256U * 256U; ++i)
        blk.px[i] = make_rgba(0, 0, 0, 255);
    locus_cleanup(image_buf_free) struct image_buf png = image_encode(
            &blk, (struct image_opts) { .format = image_format_png, .lossless = true });
    require(png.data);

    // Vertically asymmetric 256x256 PNG (top half bright red, bottom half bright green)
    // to verify wall start/end cap cross-wall V parity under both unflipped and flipped states.
    locus_cleanup(image_free) struct image asym = image_new(256, 256);
    for (uint32_t y = 0; y < 256U; ++y) {
        struct rgba c = (y < 128U) ? make_rgba(240, 20, 20, 255) : make_rgba(20, 240, 20, 255);
        for (uint32_t x = 0; x < 256U; ++x)
            asym.px[(size_t) y * 256U + x] = c;
    }
    locus_cleanup(image_buf_free) struct image_buf asym_png = image_encode(
            &asym, (struct image_opts) { .format = image_format_png, .lossless = true });
    require(asym_png.data);

    // Bordered path texture (256x128): bright yellow stripes at v in [0.15..0.25] & [0.75..0.85],
    // dark slate interior, transparent outer padding — verifies smooth triangle taper borders.
    locus_cleanup(image_free) struct image bord = image_new(256, 128);
    for (uint32_t y = 0; y < 128U; ++y) {
        struct rgba c = rgba_nil();
        if ((y >= 19U && y < 32U) || (y >= 96U && y < 109U)) c = make_rgba(240, 210, 40, 255);
        else if (y >= 32U && y < 96U) c = make_rgba(60, 60, 70, 255);
        for (uint32_t x = 0; x < 256U; ++x)
            bord.px[(size_t) y * 256U + x] = c;
    }
    locus_cleanup(image_buf_free) struct image_buf bord_png = image_encode(
            &bord, (struct image_opts) { .format = image_format_png, .lossless = true });
    require(bord_png.data);

    char plain_png[PATH_MAX] = {0};
    char asym_wall_png[PATH_MAX] = {0};
    char asym_end_png[PATH_MAX] = {0};
    char bord_path_png[PATH_MAX] = {0};
    test_join_path(plain_png, sizeof(plain_png), dir_w, "plain_wall.png");
    test_join_path(asym_wall_png, sizeof(asym_wall_png), dir_w, "asym_wall.png");
    test_join_path(asym_end_png, sizeof(asym_end_png), dir_w, "asym_wall_end.png");
    test_join_path(bord_path_png, sizeof(bord_path_png), dir_p, "bord_path.png");
    test_write_file(test_loc_here(), path_png, png.data, png.len);
    test_write_file(test_loc_here(), wall_png, png.data, png.len);
    test_write_file(test_loc_here(), end_png,  png.data, png.len);
    test_write_file(test_loc_here(), door_png, png.data, png.len);
    test_write_file(test_loc_here(), plain_png, png.data, png.len);
    test_write_file(test_loc_here(), asym_wall_png, asym_png.data, asym_png.len);
    test_write_file(test_loc_here(), asym_end_png, asym_png.data, asym_png.len);
    test_write_file(test_loc_here(), bord_path_png, bord_png.data, bord_png.len);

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
    struct str u_awall = str_lit("fs:default/textures/walls/asym_wall.png");
    struct str u_aend  = str_lit("fs:default/textures/walls/asym_wall_end.png");
    asset_id aids[] = {
        assets_uri_id(u_path),  assets_uri_id(u_wall),
        assets_uri_id(u_end),   assets_uri_id(u_door),
        assets_uri_id(u_awall), assets_uri_id(u_aend),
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

    // Entity 1: Path A on active layer lyr_a along y = 4.0 (256x256 -> natural 1.0 g at scale 1.0).
    struct map_path pa = map_path_default();
    pa.style.scale = 1.0;
    map_asset_ref_set(&pa.style.asset, u_path, 256, 256);
    map_curve_push(&pa.curve, make_pt(2.0, 4.0));
    map_curve_push(&pa.curve, make_pt(6.0, 4.0));
    map_id pid_a = session_add_path(lyr_a, &pa);
    map_path_free(&pa);
    require(expect_ne(pid_a, map_id_nil));

    // Entity 2: Wall B on active layer lyr_a along y = 6.0 with end caps & anchored portal.
    struct map_wall wb = map_wall_default();
    wb.style.scale = 0.8;
    map_asset_ref_set(&wb.style.asset, u_wall, 256, 256);
    map_asset_ref_set(&wb.style.end_cap.asset, u_end, 256, 256);
    map_curve_push(&wb.curve, make_pt(2.0, 6.0));
    map_curve_push(&wb.curve, make_pt(8.0, 6.0));
    map_id wid_b = session_add_wall(lyr_a, &wb);
    map_wall_free(&wb);
    require(expect_ne(wid_b, map_id_nil));

    struct map_portal ptl = map_portal_default();
    ptl.host.id = wid_b;
    ptl.host.seg.ix = 0;
    ptl.host.seg.t = 0.5;
    ptl.scale = 1.2;
    map_asset_ref_set(&ptl.asset, u_door, 256, 256);
    map_id ptl_id = session_add_portal(lyr_a, &ptl);
    map_portal_free(&ptl);
    require(expect_ne(ptl_id, map_id_nil));

    // Entity 3: Path C on non-active layer lyr_b along y = 8.0.
    struct map_path pc = map_path_default();
    pc.style.scale = 1.0;
    map_asset_ref_set(&pc.style.asset, u_path, 256, 256);
    map_curve_push(&pc.curve, make_pt(2.0, 8.0));
    map_curve_push(&pc.curve, make_pt(6.0, 8.0));
    map_id pid_c = session_add_path(lyr_b, &pc);
    map_path_free(&pc);
    require(expect_ne(pid_c, map_id_nil));

    // Also add a freestanding portal (Open, flipped) to exercise freestanding pose & badge.
    struct map_portal p_free = map_portal_default();
    p_free.pos = make_pt(9.0, 6.0);
    p_free.scale = 1.2;
    p_free.flipped = true;
    p_free.light.state = map_portal_open;
    map_asset_ref_set(&p_free.asset, u_door, 256, 256);
    map_id p_free_id = session_add_portal(lyr_a, &p_free);
    map_portal_free(&p_free);
    require(expect_ne(p_free_id, map_id_nil));

    // Also add a fallback (untextured) path to verify fallback rendering works cleanly.
    struct map_path p_fb = map_path_default();
    p_fb.style.scale = 1.0;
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
    expect_ne(wb_mut->style.end_cap.asset.asset_id, asset_id_nil);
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

    // 6. Asymmetric wall start-cap & end-cap cross-wall V parity regression test:
    //    Straight wall (2, 10) -> (6, 10) with top-red / bottom-green 256x256 texture
    //    must render RED on the +n_left (y = 9.75) side and GREEN on the -n_left (y = 10.25)
    //    side at BOTH start cap (x = 1.75) and end cap (x = 6.25), and invert cleanly when flipped.
    struct map_wall aw = map_wall_default();
    aw.style.scale = 1.0;
    map_asset_ref_set(&aw.style.asset, u_awall, 256, 256);
    map_asset_ref_set(&aw.style.end_cap.asset, u_aend, 256, 256);
    map_curve_push(&aw.curve, make_pt(2.0, 10.0));
    map_curve_push(&aw.curve, make_pt(6.0, 10.0));
    map_id wid_asym = session_add_wall(lyr_a, &aw);
    map_wall_free(&aw);
    require(expect_ne(wid_asym, map_id_nil));

    session_set_cam_center(make_pt(4.0, 10.0));
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    locus_cleanup(image_free) struct image img_asym = engine_capture();

    struct pt cap_probes[3] = { make_pt(1.75, 10.0), make_pt(4.0, 10.0), make_pt(6.25, 10.0) };
    for (size_t i = 0; i < array_len(cap_probes); ++i) {
        struct pos top = editor_world_to_screen(make_pt(cap_probes[i].x, 9.75));
        struct pos bot = editor_world_to_screen(make_pt(cap_probes[i].x, 10.25));
        struct rgba pt_top = *image_at(&img_asym, (uint32_t) top.x, (uint32_t) top.y);
        struct rgba pt_bot = *image_at(&img_asym, (uint32_t) bot.x, (uint32_t) bot.y);
        expect_gt(pt_top.r, 180);
        expect_lt(pt_top.g, 60);
        expect_gt(pt_bot.g, 180);
        expect_lt(pt_bot.r, 60);
    }

    // Flip Center wall: ribbon AND both caps must swap to green-top / red-bottom.
    struct map_wall aw_flip = map_wall_clone(map_wall_get_c(m, wid_asym));
    aw_flip.style.flip = true;
    expect(session_set_walls_props(&wid_asym, 1, &aw_flip, str_lit("Flip Asym Wall"), 0));
    map_wall_free(&aw_flip);
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    locus_cleanup(image_free) struct image img_asym_flip = engine_capture();

    for (size_t i = 0; i < array_len(cap_probes); ++i) {
        struct pos top = editor_world_to_screen(make_pt(cap_probes[i].x, 9.75));
        struct pos bot = editor_world_to_screen(make_pt(cap_probes[i].x, 10.25));
        struct rgba pt_top = *image_at(&img_asym_flip, (uint32_t) top.x, (uint32_t) top.y);
        struct rgba pt_bot = *image_at(&img_asym_flip, (uint32_t) bot.x, (uint32_t) bot.y);
        expect_gt(pt_top.g, 180);
        expect_lt(pt_top.r, 60);
        expect_gt(pt_bot.r, 180);
        expect_lt(pt_bot.g, 60);
    }

    // Track D headless GL regression:
    // 1. Triangle-tapered bordered path renders smooth monotonic yellow borders (no sawtooth steps).
    // 2. Acute Z-bend Miter wall renders solid coverage at the Arm 2->3 junction (no black void).
    {
        struct str uri_bord = str_lit("fs:default/textures/paths/bord_path.png");
        asset_id id_bord = assets_uri_id(uri_bord);
        for (int tries = 0; tries < 200; ++tries) {
            (void) assets_db_poll(db);
            struct assets_tex tx = assets_db_tex_get(db, id_bord);
            if (tx.tex != 0U && !tx.pending) break;
            engine_step();
            sys_sleep_until(sys_now() + 2U * sys_msec);
        }

        struct map_path tp = map_path_default();
        tp.style.scale = 2.0; // 1.0 cell full width
        tp.style.ends.start = (struct path_end_opts) {
            .style = path_end_triangle, .mode = path_taper_last_seg,
        };
        map_asset_ref_set(&tp.style.asset, uri_bord, 256, 128);
        map_curve_push(&tp.curve, make_pt(12.0, 2.0));
        map_curve_push(&tp.curve, make_pt(16.0, 2.0));
        map_id tid = session_add_path(lvl->active_layer, &tp);
        map_path_free(&tp);
        require(expect_ne(tid, map_id_nil));

        // Z-bend Miter wall using top-red / bottom-green asym_wall texture at 1.5x scale.
        struct map_wall zw = map_wall_default();
        zw.style.scale = 1.5;
        zw.style.join = path_join_miter;
        zw.style.end_cap.enabled = false;
        map_asset_ref_set(&zw.style.asset, str_lit("fs:default/textures/walls/asym_wall.png"), 256, 256);
        map_curve_push(&zw.curve, make_pt(11.0, 5.5));
        map_curve_push(&zw.curve, make_pt(15.375, 5.5));
        map_curve_push(&zw.curve, make_pt(14.125, 6.95));
        map_curve_push(&zw.curve, make_pt(15.58, 6.95));
        map_curve_push(&zw.curve, make_pt(14.33, 8.4));
        map_curve_push(&zw.curve, make_pt(11.0, 8.4));
        map_id zid = session_add_wall(lvl->active_layer, &zw);
        map_wall_free(&zw);
        require(expect_ne(zid, map_id_nil));

        session_select_clear();
        session_set_grid(false);
        session_set_zoom(1.0);
        session_set_cam_center(make_pt(14.0, 5.5));
        engine_step();
        expect_eq(glad_glGetError(), editor_gl_no_error);
        locus_cleanup(image_free) struct image img_d = engine_capture();

        // Probe triangle taper top yellow border across x = [12.8 .. 15.8]: topmost yellow y
        // must descend monotonically (or stay within 1px) with no sawtooth reversals.
        struct pos tip_s = editor_world_to_screen(make_pt(12.0, 2.0));
        int prev_top_y = (int) tip_s.y;
        int prev_samples = 0;
        for (int dx = 40; dx <= 220; dx += 6) {
            int x = (int) tip_s.x + dx;
            int top_y = -1;
            for (int y = (int) tip_s.y - 40; y <= (int) tip_s.y; ++y) {
                struct rgba px = *image_at(&img_d, (uint32_t) x, (uint32_t) y);
                if (px.r > 180 && px.g > 150 && px.b < 90) { top_y = y; break; }
            }
            if (top_y >= 0) {
                expect_le(top_y, prev_top_y + 1); // Smooth widening upward (no sawtooth drop)
                prev_top_y = top_y;
                prev_samples++;
            }
        }
        expect_gt(prev_samples, 20);

        // Probe Z-bend Arm 2->3 centerline midpoint (14.85, 6.95) and top half (14.85, 6.65):
        // must be painted red masonry (no black background void).
        struct pos z_probe = editor_world_to_screen(make_pt(14.85, 6.65));
        struct rgba z_px = *image_at(&img_d, (uint32_t) z_probe.x, (uint32_t) z_probe.y);
        expect_gt(z_px.r, 150);

        // High-zoom (800%) regression: projective v/edge keeps BOTH outer yellow edge AND
        // inner yellow->slate border strictly monotonic (zero seesaw/sawtooth at any zoom).
        session_set_zoom(8.0);
        session_set_cam_center(make_pt(13.0, 2.0));
        engine_step();
        expect_eq(glad_glGetError(), editor_gl_no_error);
        locus_cleanup(image_free) struct image img_hi = engine_capture();

        struct pos hi_tip = editor_world_to_screen(make_pt(12.0, 2.0));
        int prev_outer = (int) hi_tip.y;
        int prev_inner = (int) hi_tip.y;
        int hi_samples = 0;
        for (int dx = 60; dx <= 520; dx += 4) {
            int x = (int) hi_tip.x + dx;
            if (x < 0 || x >= (int) img_hi.w) continue;
            int outer_y = -1, inner_y = -1;
            for (int y = locus_max(0, (int) hi_tip.y - 260); y <= (int) hi_tip.y; ++y) {
                struct rgba px = *image_at(&img_hi, (uint32_t) x, (uint32_t) y);
                bool is_yellow = (px.r > 180 && px.g > 150 && px.b < 90);
                if (is_yellow) {
                    if (outer_y < 0) outer_y = y;
                    inner_y = y;
                }
            }
            if (outer_y >= 0 && inner_y > outer_y) {
                expect_le(outer_y, prev_outer);
                expect_le(inner_y, prev_inner);
                prev_outer = outer_y;
                prev_inner = inner_y;
                hi_samples++;
            }
        }
        expect_gt(hi_samples, 80);
    }

    // 7. Hosted portal still renders when host wall bbox is culled offscreen.
    {
        struct map_wall off_w = map_wall_default();
        off_w.style.scale = 0.5;
        map_asset_ref_set(&off_w.style.asset, u_wall, 256, 256);
        map_curve_push(&off_w.curve, make_pt(1.0, 14.0));
        map_curve_push(&off_w.curve, make_pt(1.0, 18.0));
        map_id off_wid = session_add_wall(lyr_a, &off_w);
        map_wall_free(&off_w);
        require(expect_ne(off_wid, map_id_nil));

        // Wall goes (1,14)->(1,18), dir=(0,1), left normal=(1,0); offset=+7.0 puts portal at (8,16).
        struct map_portal off_p = map_portal_default();
        off_p.host.id = off_wid;
        off_p.host.seg.ix = 0;
        off_p.host.seg.t = 0.5;
        off_p.host.offset = 7.0;
        off_p.scale = 1.2;
        map_id off_pid = session_add_portal(lyr_a, &off_p);
        map_portal_free(&off_p);
        require(expect_ne(off_pid, map_id_nil));

        // Zoom 6x at (8.0, 16.0): vis_world.x0 ~ 7.0 > wall padded x1 (~4.0), so host wall is culled.
        session_set_zoom(6.0);
        session_set_cam_center(make_pt(8.0, 16.0));
        session_set_highlight_active(false);
        session_select_clear();
        engine_step();
        expect_eq(glad_glGetError(), editor_gl_no_error);
        locus_cleanup(image_free) struct image img_off_ptl = engine_capture();

        struct pos p_sc = editor_world_to_screen(make_pt(8.0, 16.0));
        struct rgba p_px = *image_at(&img_off_ptl, (uint32_t) p_sc.x, (uint32_t) p_sc.y);
        // Untextured portal fill (0x3B,0x42,0x52) has b ~ 75 vs dark canvas background (b < 30).
        expect_gt(p_px.b, 55);
    }

    // 8. Portal tool cut preview suppresses uncut host wall behind preview opening.
    {
        struct map_wall cut_w = map_wall_default();
        cut_w.style.scale = 3.0;
        cut_w.style.tint = make_rgba(240, 60, 60, 255); // bright red untextured wall (0.75g -> +/-24px at 1x)
        map_curve_push(&cut_w.curve, make_pt(12.0, 18.0));
        map_curve_push(&cut_w.curve, make_pt(18.0, 18.0));
        map_id cut_wid = session_add_wall(lyr_a, &cut_w);
        map_wall_free(&cut_w);
        require(expect_ne(cut_wid, map_id_nil));

        session_set_zoom(1.0);
        session_set_cam_center(make_pt(15.0, 18.0));
        session_select_clear();
        chrome_workspace_set_tool(session_tool_portal, false);
        engine_step();

        // Hover at wall midpoint (15, 18) -> portal preview cuts a 1.0g opening in the red wall.
        struct pos mid_s = editor_world_to_screen(make_pt(15.0, 18.0));
        struct pos side_s = editor_world_to_screen(make_pt(13.0, 18.0));
        ev_inject_mouse(mid_s, true);
        engine_step();
        expect_eq(glad_glGetError(), editor_gl_no_error);
        locus_cleanup(image_free) struct image img_cut = engine_capture();

        // Side of wall is bright red; above portal inside the cut opening (dy=-16px) must be dark canvas.
        struct rgba side_px = *image_at(&img_cut, (uint32_t) side_s.x, (uint32_t) (side_s.y - 16));
        struct rgba gap_px = *image_at(&img_cut, (uint32_t) mid_s.x, (uint32_t) (mid_s.y - 16));
        expect_gt(side_px.r, 180);
        expect_lt(gap_px.r, 60);

        // 9. Already-placed non-cutting portals stay on top of host walls and area walls
        // while Portal tool previews a new portal (both cut_wall=true and cut_wall=false).
        struct map_portal placed = map_portal_default();
        map_asset_ref_set(&placed.asset, u_door, 256, 256);
        placed.host.id = cut_wid;
        placed.host.seg.ix = 0;
        placed.host.seg.t = 0.25; // world (13.5, 18.0)
        placed.scale = 1.0;
        placed.cut.enabled = false;
        map_id placed_id = session_add_portal(lyr_a, &placed);
        map_portal_free(&placed);
        require(expect_ne(placed_id, map_id_nil));

        struct pos placed_s = editor_world_to_screen(make_pt(13.5, 18.0));
        struct pos hover_s = editor_world_to_screen(make_pt(16.5, 18.0));
        // Opaque black placed portal at dy=-10px must stay above the bright red wall (r>180).
        curve_render_check_portal_zorder(test_loc_here(), placed_s, hover_s, false, false, false);
        // Toggle Cut Wall OFF ('c') and hover again: uncut wall stays beneath placed portal,
        // translucent preview over uncut red wall blends to r~111 (vs <60 when cut).
        curve_render_check_portal_zorder(test_loc_here(), placed_s, hover_s, true, true, true);

        // Same check on an Area Wall op host (both cut_wall=false and cut_wall=true).
        struct map_area aw_area = map_area_default();
        struct map_curve aw_curve = {0};
        require(expect(map_area_shape_rect(make_pt(12.0, 22.0), make_pt(18.0, 25.0), &aw_curve)));
        uint32_t aw_ring_id = map_area_add_ring(&aw_area, &aw_curve);
        map_curve_free(&aw_curve);
        require(expect_ne(aw_ring_id, map_area_ring_nil));
        map_id aw_aid = session_add_area(lvl->id, &aw_area);
        map_area_free(&aw_area);
        require(expect_ne(aw_aid, map_id_nil));

        struct map_area_op aw_op = map_area_op_default(map_area_op_wall);
        aw_op.wall.scale = 3.0;
        aw_op.wall.tint = make_rgba(240, 60, 60, 255);
        map_id aw_op_id = session_add_area_op(aw_aid, lyr_a, &aw_op);
        map_area_op_free(&aw_op);
        require(expect_ne(aw_op_id, map_id_nil));

        struct map_portal aw_ptl = map_portal_default();
        map_asset_ref_set(&aw_ptl.asset, u_door, 256, 256);
        aw_ptl.host.id = aw_op_id;
        aw_ptl.host.ring = aw_ring_id;
        aw_ptl.host.seg.ix = 0;
        aw_ptl.host.seg.t = 0.25; // world (13.5, 22.0)
        aw_ptl.scale = 1.0;
        aw_ptl.cut.enabled = false;
        map_id aw_ptl_id = session_add_portal(lyr_a, &aw_ptl);
        map_portal_free(&aw_ptl);
        require(expect_ne(aw_ptl_id, map_id_nil));

        session_set_cam_center(make_pt(15.0, 23.0));
        engine_step();
        struct pos aw_ptl_s = editor_world_to_screen(make_pt(13.5, 22.0));
        struct pos aw_hov_s = editor_world_to_screen(make_pt(16.5, 22.0));

        // Area wall preview with Cut Wall OFF, then toggle back ON ('c'): gap cuts, placed stays on top.
        curve_render_check_portal_zorder(test_loc_here(), aw_ptl_s, aw_hov_s, false, false, false);
        curve_render_check_portal_zorder(test_loc_here(), aw_ptl_s, aw_hov_s, true, true, false);

        chrome_workspace_set_tool(session_tool_select, false);
        engine_step();
    }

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
    locus_cleanup(map_curve_flat_free) struct map_curve_flat pv_flat = {0};
    editor_draw_path_preview(l, &pv_p, true, &pv_flat);
    expect_eq(pv_flat.limit.level, path_limit_over);
    expect((pv_flat.limit.flags & path_limit_flag_overlap) != 0);
    locus_cleanup(strbuf_free) struct strbuf reason = {0};
    editor_format_limit_reason(pv_flat.limit.level, pv_flat.limit.flags, &reason);
    expect(str_contains_ci(strbuf_str(&reason), make_str_cstr("overlap")));

    editor_draw_wall_preview(l + 2, &pv_w, nullptr, 0, nullptr);
    editor_draw_portal_preview(l + 3, &pv_ptl, nullptr);
    pv_ptl.pos = make_pt(1e12, 1e12);
    editor_draw_portal_preview(l + 3, &pv_ptl, nullptr);
    render_layer_pop();
    render_target_end();
    render_target_free(rt);

    map_path_free(&pv_p);
    map_wall_free(&pv_w);
    map_portal_free(&pv_ptl);

    // Curve limit warnings must be zoom-invariant across camera zoom changes.
    {
        struct map_path zp = map_path_default();
        zp.curve.catmull_rom = true;
        zp.style.asset.w = 2654;
        zp.style.asset.h = 302;
        map_curve_push(&zp.curve, make_pt(11.978938876361589,  7.084877929322964));
        map_curve_push(&zp.curve, make_pt(10.283029414918117,  8.005733662286682));
        map_curve_push(&zp.curve, make_pt(10.119493152510042,  9.834314768864140));
        map_curve_push(&zp.curve, make_pt(10.564488710354857, 12.345361130988447));
        map_curve_push(&zp.curve, make_pt(11.851797288405926, 14.141236060862163));
        map_curve_push(&zp.curve, make_pt(12.153758559800622, 16.461570041052980));
        map_id zpid = session_add_path(
                map_active_level_c(session_map())->active_layer, &zp);
        map_path_free(&zp);
        require(expect_ne(zpid, map_id_nil));

        static constexpr double zooms[] = { 0.5, 1.3002, 1.4953, 2.2741, 4.0 };
        for (size_t zi = 0; zi < array_len(zooms); ++zi) {
            session_set_zoom(zooms[zi]);
            engine_step();
            enum path_limit_flags zf = path_limit_flag_none;
            expect_eq(editor_entity_limit(zpid, &zf), path_limit_ok);
            expect_eq(zf, path_limit_flag_none);
        }
        session_set_zoom(1.0);
    }

    editor_render_invalidate();
    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
}

static void t_editor_bvh_cull_and_hosted_portal_parity(void)
{
    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(800, 600),
        .no_msaa = true,
    });
    test_stderr_clear();

    struct map *m = session_map();
    require_not_null(m);
    require(session_resize_map(0, 0, 64 - m->grid.w, 64 - m->grid.h));
    const struct map_level *lvl = map_active_level_c(m);
    require_not_null(lvl);
    map_id lyr = lvl->active_layer;

    // 1. Add visible paths plus an off-screen host wall (1, 30)->(1, 34) with a hosted
    //    portal protruding into view at (8, 32). Total items <= 32 so BVH culling is OFF.
    struct map_path p_vis = map_path_default();
    p_vis.style.tint = make_rgba(220, 80, 60, 255);
    map_curve_push(&p_vis.curve, make_pt(6.0, 30.0));
    map_curve_push(&p_vis.curve, make_pt(10.0, 30.0));
    require(expect_ne(session_add_path(lyr, &p_vis), map_id_nil));
    map_path_free(&p_vis);

    struct map_wall off_w = map_wall_default();
    off_w.style.scale = 0.5;
    map_curve_push(&off_w.curve, make_pt(1.0, 30.0));
    map_curve_push(&off_w.curve, make_pt(1.0, 34.0));
    map_id off_wid = session_add_wall(lyr, &off_w);
    map_wall_free(&off_w);
    require(expect_ne(off_wid, map_id_nil));

    struct map_portal off_p = map_portal_default();
    off_p.host.id = off_wid;
    off_p.host.seg.ix = 0;
    off_p.host.seg.t = 0.5;
    off_p.host.offset = 7.0;
    off_p.scale = 1.2;
    require(expect_ne(session_add_portal(lyr, &off_p), map_id_nil));
    map_portal_free(&off_p);

    session_set_grid(false);
    session_set_zoom(6.0);
    session_set_cam_center(make_pt(8.0, 32.0));
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    expect_le(map_layer_c(m, lyr, nullptr)->items.len, 32U);
    locus_cleanup(image_free) struct image img_uncull = engine_capture();

    struct pos p_sc = editor_world_to_screen(make_pt(8.0, 32.0));
    expect_gt(image_at(&img_uncull, (uint32_t) p_sc.x, (uint32_t) p_sc.y)->b, 55);

    // 2. Push 36 out-of-viewport items (> 32 threshold) to activate BVH culling and O(1)
    //    hosted-portal bucketing, and verify exact pixel identity with the un-culled capture.
    for (size_t i = 0; i < 36U; ++i) {
        struct map_path far_p = map_path_default();
        double x = 30.0 + (double) (i % 6U) * 4.0;
        double y = 30.0 + (double) (i / 6U) * 4.0;
        map_curve_push(&far_p.curve, make_pt(x, y));
        map_curve_push(&far_p.curve, make_pt(x + 2.0, y));
        require(expect_ne(session_add_path(lyr, &far_p), map_id_nil));
        map_path_free(&far_p);
    }
    expect_gt(map_layer_c(m, lyr, nullptr)->items.len, 32U);
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    locus_cleanup(image_free) struct image img_bvh = engine_capture();

    expect_mem_eq(img_bvh.px, img_uncull.px, (size_t) img_uncull.w * img_uncull.h * sizeof(struct rgba));

    editor_render_invalidate();
    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
}
