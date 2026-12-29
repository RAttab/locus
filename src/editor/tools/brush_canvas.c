/* brush_canvas.c
   Rémi Attab (remi.attab@gmail.com), 28 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// canvas commands, wheel & stroke input
// -----------------------------------------------------------------------------

static struct str brush_stroke_label(enum map_brush_mode mode)
{
    switch (mode)
    {
    case map_brush_erase:  { return str_lit("Erase Mask"); }
    case map_brush_smooth: { return str_lit("Smooth Mask"); }
    default:               { return str_lit("Paint Mask"); }
    }
}

static void brush_tool_poll_cmds(struct brush_tool *bt)
{
    ui_cmd_t cmd = ui_cmd_poll_scope(chrome_scope_editor_brush);
    if (!cmd) return;

    switch (cmd)
    {
    case chrome_cmd_brush_mode_paint: {
        if (bt->stroke.active) break;
        bt->mode = map_brush_paint;
        brush_tool_sync(bt, 0);
        break;
    }
    case chrome_cmd_brush_mode_erase: {
        if (bt->stroke.active) break;
        bt->mode = map_brush_erase;
        brush_tool_sync(bt, 0);
        break;
    }
    case chrome_cmd_brush_mode_smooth: {
        if (bt->stroke.active) break;
        bt->mode = map_brush_smooth;
        brush_tool_sync(bt, 0);
        break;
    }
    case chrome_cmd_brush_cancel: {
        if (bt->stroke.active) brush_tool_cancel_drag(bt);
        else chrome_workspace_set_tool(session_tool_select, false);
        break;
    }
    default: { break; }
    }
}

static void brush_tool_handle_wheel(struct brush_tool *bt)
{
    if (ui_focus_is_text_input() || ui_overlay_active()) return;

    ev_foreach_scroll(ev) {
        if (ev_mods_has(ev->mods, ev_mods_ctrl) ||
            !isfinite(ev->dy) || ev->dy == 0.0)
        {
            continue;
        }

        if (ev_mods_has(ev->mods, ev_mods_shift)) {
            bt->dab.softness = locus_bound(bt->dab.softness + ev->dy * 0.05, 0.0, 1.0);
            ui_slider_set(&bt->ui.softness, bt->dab.softness * 100.0);
        }
        else if (ev_mods_has(ev->mods, ev_mods_alt)) {
            bt->dab.strength = locus_bound(bt->dab.strength + ev->dy * 0.05, 0.01, 1.0);
            ui_slider_set(&bt->ui.strength, bt->dab.strength * 100.0);
        }
        else {
            bt->dab.radius = locus_bound(
                    bt->dab.radius * pow(1.12, ev->dy),
                    brush_radius_min, brush_radius_max);
            ui_slider_set(&bt->ui.radius, bt->dab.radius);
        }
        ev_consume_scroll(ev);
    }
}

static void brush_tool_stroke_begin_click(
        struct brush_tool *bt, const struct map *m, struct pos mp)
{
    const struct map_layer *lyr = map_active_layer_c(m);
    if (!lyr || lyr->locked) { chrome_log(st_warn, "Active layer is locked"); return; }
    if (!lyr->visible) { chrome_log(st_warn, "Active layer is hidden"); return; }

    enum map_brush_mode eff_mode = ev_mods_has(ev_mods(), ev_mods_alt)
        ? map_brush_erase : bt->mode;
    bool all_masks = (eff_mode == map_brush_erase && bt->erase_all);

    map_id sid = map_id_nil;
    if (all_masks) {
        sid = session_brush_stroke_begin(lyr->id, map_id_nil, nullptr, true);
    }
    else if (bt->target_id != map_id_nil &&
             map_entity_layer_id(m, bt->target_id) == lyr->id)
    {
        sid = session_brush_stroke_begin(lyr->id, bt->target_id, nullptr, false);
    }
    else if (eff_mode == map_brush_paint) {
        struct map_brush src = map_brush_clone(&bt->defaults);
        sid = session_brush_stroke_begin(lyr->id, map_id_nil, &src, false);
        map_brush_free(&src);
    }
    if (sid == map_id_nil) return;

    struct pt wp = editor_screen_to_world(mp);
    struct map_brush_dab dab = bt->dab;
    dab.mode = eff_mode;

    bt->stroke = (typeof(bt->stroke)) {
        .active = true,
        .all_masks = all_masks,
        .mode = eff_mode,
        .brush_id = sid,
        .layer_id = lyr->id,
        .prev_target_id = bt->target_id,
        .last_w = wp,
        .acc_dist = 0.0,
        .hist = session_hist() ? hist_current(session_hist()) : hist_id_nil,
    };
    if (bt->target_id == map_id_nil && eff_mode == map_brush_paint)
        bt->target_id = sid;

    if (!session_brush_stroke_dab(wp, &dab)) {
        chrome_log(st_warn, "Brush chunk limit reached");
        brush_tool_cancel_drag(bt);
    }
}

static void brush_tool_stroke_update(
        struct brush_tool *bt, const struct map *m, struct pos mp)
{
    if (editor_right_clicked() || ev_button_down(ev_button_right)) {
        brush_tool_cancel_drag(bt);
        return;
    }

    hist_id cur_hist = session_hist() ? hist_current(session_hist()) : hist_id_nil;
    const struct map_layer *lyr = map_active_layer_c(m);
    if (cur_hist != bt->stroke.hist || !session_brush_stroke_active() ||
        !lyr || lyr->id != bt->stroke.layer_id || lyr->locked || !lyr->visible)
    {
        brush_tool_cancel_drag(bt);
        return;
    }

    struct pt wp = editor_screen_to_world(mp);
    struct map_brush_dab dab = bt->dab;
    dab.mode = bt->stroke.mode;
    if (!pt_eq(wp, bt->stroke.last_w)) {
        if (!session_brush_stroke_seg(bt->stroke.last_w, wp, &dab, &bt->stroke.acc_dist)) {
            chrome_log(st_warn, "Brush chunk limit reached");
            brush_tool_cancel_drag(bt);
            return;
        }
        bt->stroke.last_w = wp;
    }

    if (editor_left_released()) {
        map_id bid = bt->stroke.brush_id;
        bool all_masks = bt->stroke.all_masks;
        hist_id h = session_brush_stroke_commit(brush_stroke_label(bt->stroke.mode));
        if (!all_masks && h != hist_id_nil && bid != map_id_nil && map_brush_get_c(m, bid))
            bt->target_id = bid;
        else if (!map_brush_get_c(m, bt->target_id))
            bt->target_id = map_id_nil;
        bt->stroke = (typeof(bt->stroke)) {0};
        brush_tool_sync(bt, 0);
    }
}

static void brush_tool_canvas_event(void *ctx, struct rect area)
{
    struct brush_tool *bt = ctx;
    const struct map *m = session_map();
    if (bt->inspect.active || !m) return;

    brush_tool_poll_cmds(bt);
    if (session_tool() != session_tool_brush) return;

    struct pos mp = ev_mouse_pos();
    if (bt->stroke.active) {
        brush_tool_stroke_update(bt, m, mp);
        return;
    }

    if (ui_capture_any() || chrome_point_occluded(mp) || !rect_contains(area, mp))
        return;

    brush_tool_handle_wheel(bt);

    ev_foreach_button(ev) {
        if (ev->button != ev_button_left || ev->state != ev_state_down) continue;
        ev_consume_button(ev);
        brush_tool_stroke_begin_click(bt, m, mp);
        return;
    }
}


// -----------------------------------------------------------------------------
// canvas cursor rendering
// -----------------------------------------------------------------------------

static void brush_tool_canvas_render(void *ctx, render_layer base, struct rect area)
{
    struct brush_tool *bt = ctx;
    const struct map *m = session_map();
    if (bt->inspect.active || !m) return;

    struct pos mp = ev_mouse_pos();
    if (!bt->stroke.active &&
        (ui_capture_any() || chrome_point_occluded(mp) || !rect_contains(area, mp)))
    {
        return;
    }

    const struct map_layer *lyr = map_active_layer_c(m);
    bool editable = lyr && !lyr->locked && lyr->visible;
    enum map_brush_mode eff_mode = bt->stroke.active
        ? bt->stroke.mode
        : (ev_mods_has(ev_mods(), ev_mods_alt) ? map_brush_erase : bt->mode);

    const struct editor_stroke_style *st = &editor_st.brush.paint;
    if (!editable)                         st = &editor_st.brush.locked;
    else if (eff_mode == map_brush_erase)  st = &editor_st.brush.erase;
    else if (eff_mode == map_brush_smooth) st = &editor_st.brush.smooth;

    double ppc = editor_px_per_cell();
    double outer_r = fmax(bt->dab.radius * ppc, 2.0);
    double inner_r = bt->dab.radius * (1.0 - bt->dab.softness) * ppc;

    render_clip_push(area);
    render_circle(base, mp, outer_r, (struct render_circle_opts) {
        .stroke = st->color,
        .stroke_width = st->width,
    });
    if (bt->dab.softness > 0.02 && inner_r >= 2.0) {
        render_circle(base, mp, inner_r, (struct render_circle_opts) {
            .stroke = rgba_alpha(st->color, editor_st.brush.inner.alpha),
            .stroke_width = editor_st.brush.inner.width,
            .dash = editor_st.brush.inner.dash,
        });
    }
    render_circle(base, mp, editor_st.brush.center_dot.r, (struct render_circle_opts) {
        .center = st->color,
    });
    render_clip_pop();
}
