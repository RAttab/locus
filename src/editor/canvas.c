/* canvas.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & coordinate math
// -----------------------------------------------------------------------------

constexpr unit editor_pan_thresh = 4;
constexpr double editor_zoom_step_btn   = 1.25;
constexpr double editor_zoom_step_wheel = 1.15;

static struct rect editor_canvas_rect(const struct editor *)
{
    struct rect r = session_canvas_rect();
    if (r.w > 0 && r.h > 0) return r;
    return engine_area();
}

static void editor_ensure_canvas_rect(const struct editor *ed)
{
    struct rect r = session_canvas_rect();
    if (r.w <= 0 || r.h <= 0)
        session_set_canvas_rect(editor_canvas_rect(ed));
}

static inline double editor_px_per_cell(const struct editor *)
{
    return session_zoom() * session_base_px_per_cell;
}

static struct pt editor_screen_to_world(const struct editor *ed, struct pos p)
{
    editor_ensure_canvas_rect(ed);
    return session_screen_to_world(p);
}

static struct pos editor_world_to_screen(const struct editor *ed, struct pt world)
{
    editor_ensure_canvas_rect(ed);
    return session_world_to_screen(world);
}


// -----------------------------------------------------------------------------
// input, pan, zoom & shortcuts
// -----------------------------------------------------------------------------

static void editor_activate_slot(uint8_t slot)
{
    const struct map *m = session_map();
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    if (!lvl) return;

    for (size_t i = 0; i < lvl->layers.len; ++i) {
        if (lvl->layers.v[i].slot != slot) continue;
        (void) session_set_active_layer(lvl->layers.v[i].id);
        return;
    }
}

static void editor_poll_cmds(struct editor *ed)
{
    if (ui_cmd_poll(ux_cmd_edit_undo)) { session_undo(); return; }
    if (ui_cmd_poll(ux_cmd_edit_redo) || ui_cmd_poll(ux_cmd_edit_redo_alt)) {
        session_redo();
        return;
    }

    ui_cmd_t pick_cmd = ui_cmd_poll_scope(ux_scope_editor_pick);
    if (pick_cmd == ux_cmd_pick_cancel) { ux_workspace_cancel_level_bg_pick(); return; }
    if (pick_cmd == ux_cmd_pick_apply)  { ux_workspace_apply_level_bg_pick(); return; }

    if (ui_cmd_poll_scope(ux_scope_editor_ruler) == ux_cmd_ruler_cancel) {
        ed->ruler_drag = (typeof(ed->ruler_drag)) {0};
        session_set_ruler(false);
        return;
    }

    ui_cmd_t cmd = ui_cmd_poll_scope(ux_scope_editor);
    if (!cmd) return;

    if (cmd >= ux_cmd_tool_select && cmd <= ux_cmd_tool_light) {
        ed->ruler_drag.active = false;
        ux_workspace_set_tool((enum session_tool) (cmd - ux_cmd_tool_select), false);
        editor_sync_active_tool(ed);
        return;
    }
    if (cmd >= ux_cmd_layer_slot_1 && cmd <= ux_cmd_layer_slot_0) {
        editor_activate_slot((uint8_t) (cmd - ux_cmd_layer_slot_1 + 1U));
        return;
    }

    struct rect area = editor_canvas_rect(ed);
    struct pos center_px = make_pos(area.x + area.w / 2, area.y + area.h / 2);

    switch (cmd)
    {
    case ux_cmd_view_map:             { ux_workspace_toggle_left(ux_view_map); break; }
    case ux_cmd_view_scene:           { ux_workspace_toggle_left(ux_view_scene); break; }
    case ux_cmd_view_history:         { ux_workspace_toggle_left(ux_view_history); break; }
    case ux_cmd_history_bookmark:     { ux_show_arg(ux_view_history, 1); break; }
    case ux_cmd_editor_zoom_in:       { session_zoom_step(editor_zoom_step_btn, center_px); break; }
    case ux_cmd_editor_zoom_out:      { session_zoom_step(1.0 / editor_zoom_step_btn, center_px); break; }
    case ux_cmd_editor_zoom_fit:      { session_zoom_fit(); break; }
    case ux_cmd_editor_zoom_100:      { session_set_zoom(1.0); break; }
    case ux_cmd_editor_toggle_snap:   { session_set_snap(!session_snap()); break; }
    case ux_cmd_editor_toggle_grid:   { session_set_grid(!session_grid()); break; }
    case ux_cmd_editor_toggle_light:  { session_set_lighting(!session_lighting()); break; }
    case ux_cmd_editor_toggle_ruler: {
        bool next = !session_ruler();
        if (!next) ed->ruler_drag = (typeof(ed->ruler_drag)) {0};
        session_set_ruler(next);
        break;
    }
    case ux_cmd_editor_toggle_coords: { session_set_coords_on_cursor(!session_coords_on_cursor()); break; }
    case ux_cmd_editor_toggle_hi:     { session_set_highlight_active(!session_highlight_active()); break; }
    default: { break; }
    }
}

static bool editor_space_pan_allowed(void)
{
    return ev_space_down() && !ui_focus_is_text_input() && !ui_overlay_active();
}

static void editor_update_keys(struct editor *)
{
    if (ui_focus_is_text_input() || ui_overlay_active()) return;
    if (ux_point_occluded(ev_mouse_pos())) return;

    ev_foreach_key(ev) {
        if (ev->c == ev_key_space) ev_consume_key(ev);
    }
}

static struct pt editor_ruler_pt(const struct editor *ed, struct pos mp, enum ev_mods mods)
{
    struct pt wp = editor_screen_to_world(ed, mp);
    const struct map *m = session_map();
    if (m && ev_mods_has(mods, ev_mods_shift))
        wp = map_grid_snap(&m->grid, wp);
    return wp;
}

static void editor_handle_buttons(struct editor *ed, struct rect area)
{
    struct pos mp = ev_mouse_pos();
    bool can_start = !ui_capture_any() && !ux_point_occluded(mp) && rect_contains(area, mp);

    ev_foreach_button(ev) {
        if (ev->state == ev_state_down) {
            if (!can_start) continue;
            if (ev->button == ev_button_right) {
                ui_focus_reset();
                ed->pan = (typeof(ed->pan)) {
                    .pending = true, .btn = ev_button_right,
                    .start_px = mp, .start_center = session_cam_center(),
                };
                ev_consume_button(ev);
            }
            else if (ev->button == ev_button_left) {
                bool space_pan = editor_space_pan_allowed();
                ui_focus_reset();
                if (space_pan) {
                    ed->pan = (typeof(ed->pan)) {
                        .pending = true, .btn = ev_button_left,
                        .start_px = mp, .start_center = session_cam_center(),
                    };
                    ev_consume_button(ev);
                }
                else if (session_ruler()) {
                    struct pt wp = editor_ruler_pt(ed, mp, ev->mods);
                    ed->ruler_drag = (typeof(ed->ruler_drag)) {
                        .active = true, .has_measure = true, .start = wp, .end = wp,
                    };
                    ev_consume_button(ev);
                }
            }
        }
        else if (ev->state == ev_state_up) {
            if ((ed->pan.pending || ed->pan.active) && ev->button == ed->pan.btn) {
                if (!ed->pan.active && ev->button == ev_button_right)
                    ed->ruler_drag = (typeof(ed->ruler_drag)) {0};
                ed->pan.pending = false;
                ed->pan.active = false;
                ev_consume_button(ev);
            }
            else if (ed->ruler_drag.active && ev->button == ev_button_left) {
                ed->ruler_drag.end = editor_ruler_pt(ed, mp, ev->mods);
                ed->ruler_drag.active = false;
                ev_consume_button(ev);
            }
        }
    }
}

static void editor_update_drags(struct editor *ed)
{
    struct pos mp = ev_mouse_pos();

    if (ed->pan.pending || ed->pan.active) {
        bool space_lost = (ed->pan.btn == ev_button_left) && !editor_space_pan_allowed();
        if (!ev_button_down(ed->pan.btn) || space_lost) {
            ed->pan.pending = false;
            ed->pan.active = false;
        }
        else {
            int64_t dx = mp.x - ed->pan.start_px.x;
            int64_t dy = mp.y - ed->pan.start_px.y;
            if (ed->pan.pending && (dx * dx + dy * dy) > (editor_pan_thresh * editor_pan_thresh)) {
                ed->pan.pending = false;
                ed->pan.active = true;
            }
            if (ed->pan.active) {
                double s = editor_px_per_cell(ed);
                session_set_cam_center(make_pt(
                        ed->pan.start_center.x - (double) dx / s,
                        ed->pan.start_center.y - (double) dy / s));
                engine_redraw();
            }
        }
    }

    if (ed->ruler_drag.active) {
        if (!ev_button_down(ev_button_left)) {
            ed->ruler_drag.active = false;
        }
        else {
            ed->ruler_drag.end = editor_ruler_pt(ed, mp, ev_mods());
            engine_redraw();
        }
    }
}

static void editor_handle_wheel(struct editor *, struct rect area)
{
    struct pos mp = ev_mouse_pos();
    if (ui_capture_any() || ux_point_occluded(mp) || !rect_contains(area, mp))
        return;

    bool bare_ok = session_bare_wheel_zoom(session_tool());
    ev_foreach_scroll(ev) {
        bool ctrl = ev_mods_has(ev->mods, ev_mods_ctrl);
        if (!ctrl && (!bare_ok || !ev_mods_eq(ev->mods, ev_mods_nil))) continue;
        if (ev->dy == 0.0) continue;

        double steps = locus_bound(ev->dy, -8.0, 8.0);
        session_zoom_step(pow(editor_zoom_step_wheel, steps), mp);
        ev_consume_scroll(ev);
    }
}

static void editor_sync_cursor(const struct editor *ed)
{
    struct pos mp = ev_mouse_pos();
    struct rect area = editor_canvas_rect(ed);
    bool in = rect_contains(area, mp) && !ux_point_occluded(mp);
    session_set_cursor(editor_screen_to_world(ed, mp), in);
}

static void editor_canvas_event(struct editor *ed)
{
    struct rect area = editor_canvas_rect(ed);
    editor_ensure_canvas_rect(ed);
    editor_poll_cmds(ed);
    editor_sync_active_tool(ed);
    editor_update_keys(ed);
    editor_handle_buttons(ed, area);
    editor_update_drags(ed);
    editor_handle_wheel(ed, area);
    editor_sync_cursor(ed);

    if (!ed->pan.active && !ed->ruler_drag.active && !session_ruler()) {
        struct editor_tool_slot *slot = editor_active_slot(ed);
        if (slot->ops && slot->ops->canvas_event)
            slot->ops->canvas_event(slot->state, area);
    }

    struct pos mp = ev_mouse_pos();
    if (ed->pan.active) engine_set_cursor(engine_cursor_hand);
    else if (!ux_point_occluded(mp) && rect_contains(area, mp))
        engine_set_cursor(session_ruler() ? engine_cursor_crosshair : engine_cursor_arrow);
}
