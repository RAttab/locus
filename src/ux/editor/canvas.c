/* canvas.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & coordinate math
// -----------------------------------------------------------------------------

constexpr unit ux_editor_pan_thresh = 4;
constexpr double ux_editor_zoom_step_btn   = 1.25;
constexpr double ux_editor_zoom_step_wheel = 1.15;

static struct rect ux_editor_canvas_rect(const struct ux_editor *)
{
    struct rect r = session_canvas_rect();
    if (r.w > 0 && r.h > 0) return r;
    return engine_area();
}

static void ux_editor_ensure_canvas_rect(const struct ux_editor *ed)
{
    struct rect r = session_canvas_rect();
    if (r.w <= 0 || r.h <= 0)
        session_set_canvas_rect(ux_editor_canvas_rect(ed));
}

static inline double ux_editor_px_per_cell(const struct ux_editor *)
{
    return session_zoom() * session_base_px_per_cell;
}

static struct pt ux_editor_screen_to_world(const struct ux_editor *ed, struct pos p)
{
    ux_editor_ensure_canvas_rect(ed);
    return session_screen_to_world(p);
}

static struct pos ux_editor_world_to_screen(const struct ux_editor *ed, struct pt world)
{
    ux_editor_ensure_canvas_rect(ed);
    return session_world_to_screen(world);
}


// -----------------------------------------------------------------------------
// public status toggles & viewport
// -----------------------------------------------------------------------------

bool ux_editor_snap(void)             { return session_snap(); }
bool ux_editor_grid(void)             { return session_grid(); }
bool ux_editor_lighting(void)         { return session_lighting(); }
bool ux_editor_ruler(void)            { return session_ruler(); }
bool ux_editor_coords_on_cursor(void) { return session_coords_on_cursor(); }
bool ux_editor_highlight_active(void) { return session_highlight_active(); }
double ux_editor_zoom(void)           { return session_zoom(); }

void ux_editor_set_snap(bool on)             { session_set_snap(on); }
void ux_editor_set_grid(bool on)             { session_set_grid(on); }
void ux_editor_set_lighting(bool on)         { session_set_lighting(on); }
void ux_editor_set_coords_on_cursor(bool on) { session_set_coords_on_cursor(on); }
void ux_editor_set_highlight_active(bool on) { session_set_highlight_active(on); }

void ux_editor_set_ruler(bool on)
{
    struct ux_editor *ed = ux_editor();
    if (!on) ed->ruler_drag = (typeof(ed->ruler_drag)) {0};
    session_set_ruler(on);
}

static void ux_editor_sync_cursor(const struct ux_editor *ed)
{
    struct pos mp = ev_mouse_pos();
    struct rect area = ux_editor_canvas_rect(ed);
    bool in = rect_contains(area, mp) && !ux_point_occluded(mp);
    session_set_cursor(ux_editor_screen_to_world(ed, mp), in);
}

struct pt ux_editor_cursor_world(bool *in_canvas_out)
{
    ux_editor_sync_cursor(ux_editor());
    return session_cursor_world(in_canvas_out);
}

struct map_cell ux_editor_cursor_cell(bool *in_canvas_out)
{
    ux_editor_sync_cursor(ux_editor());
    return session_cursor_cell(in_canvas_out);
}

void ux_editor_set_zoom(double zoom)
{
    session_set_zoom(zoom);
}

void ux_editor_zoom_step(double factor, struct pos pivot_px)
{
    ux_editor_ensure_canvas_rect(ux_editor());
    session_zoom_step(factor, pivot_px);
}

void ux_editor_zoom_fit(void)
{
    ux_editor_ensure_canvas_rect(ux_editor());
    session_zoom_fit();
}

void ux_editor_center_on(struct pt world)
{
    session_center_on(world);
}


// -----------------------------------------------------------------------------
// input, pan, zoom & shortcuts
// -----------------------------------------------------------------------------

bool ux_editor_bare_wheel_zoom(enum ux_tool tool)
{
    return session_bare_wheel_zoom((enum session_tool) tool);
}

static void ux_editor_activate_slot(uint8_t slot)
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

static void ux_editor_poll_cmds(struct ux_editor *ed)
{
    if (ui_cmd_poll(ux_cmd_edit_undo)) { ux_editor_undo(); return; }
    if (ui_cmd_poll(ux_cmd_edit_redo) || ui_cmd_poll(ux_cmd_edit_redo_alt)) { ux_editor_redo(); return; }

    ui_cmd_t pick_cmd = ui_cmd_poll_scope(ux_scope_editor_pick);
    if (pick_cmd == ux_cmd_pick_cancel) { ux_editor_cancel_level_bg_pick(); return; }
    if (pick_cmd == ux_cmd_pick_apply)  { ux_editor_apply_level_bg_pick(); return; }

    if (ui_cmd_poll_scope(ux_scope_editor_ruler) == ux_cmd_ruler_cancel) {
        ux_editor_set_ruler(false);
        return;
    }

    ui_cmd_t cmd = ui_cmd_poll_scope(ux_scope_editor);
    if (!cmd) return;

    if (cmd >= ux_cmd_tool_select && cmd <= ux_cmd_tool_light) {
        ux_editor_set_tool((enum ux_tool) (cmd - ux_cmd_tool_select), false);
        return;
    }
    if (cmd >= ux_cmd_layer_slot_1 && cmd <= ux_cmd_layer_slot_0) {
        ux_editor_activate_slot((uint8_t) (cmd - ux_cmd_layer_slot_1 + 1U));
        return;
    }

    struct rect area = ux_editor_canvas_rect(ed);
    struct pos center_px = make_pos(area.x + area.w / 2, area.y + area.h / 2);

    switch (cmd)
    {
    case ux_cmd_view_map:          { ux_editor_toggle_left_drawer(ux_view_map); break; }
    case ux_cmd_view_scene:        { ux_editor_toggle_left_drawer(ux_view_scene); break; }
    case ux_cmd_view_history:      { ux_editor_toggle_left_drawer(ux_view_history); break; }
    case ux_cmd_history_bookmark: {
        if (ux_slot(ux_slot_left) != ux_view_history)
            ux_editor_toggle_left_drawer(ux_view_history);
        ux_history_focus_bookmark();
        break;
    }
    case ux_cmd_editor_zoom_in:       { ux_editor_zoom_step(ux_editor_zoom_step_btn, center_px); break; }
    case ux_cmd_editor_zoom_out:      { ux_editor_zoom_step(1.0 / ux_editor_zoom_step_btn, center_px); break; }
    case ux_cmd_editor_zoom_fit:      { ux_editor_zoom_fit(); break; }
    case ux_cmd_editor_zoom_100:      { ux_editor_set_zoom(1.0); break; }
    case ux_cmd_editor_toggle_snap:   { ux_editor_set_snap(!session_snap()); break; }
    case ux_cmd_editor_toggle_grid:   { ux_editor_set_grid(!session_grid()); break; }
    case ux_cmd_editor_toggle_light:  { ux_editor_set_lighting(!session_lighting()); break; }
    case ux_cmd_editor_toggle_ruler:  { ux_editor_set_ruler(!session_ruler()); break; }
    case ux_cmd_editor_toggle_coords: { ux_editor_set_coords_on_cursor(!session_coords_on_cursor()); break; }
    case ux_cmd_editor_toggle_hi:     { ux_editor_set_highlight_active(!session_highlight_active()); break; }
    default: { break; }
    }
}

static bool ux_editor_space_pan_allowed(void)
{
    return ev_space_down() && !ui_focus_is_text_input() && !ui_overlay_active();
}

static void ux_editor_update_keys(struct ux_editor *)
{
    if (ui_focus_is_text_input() || ui_overlay_active()) return;
    if (ux_point_occluded(ev_mouse_pos())) return;

    ev_foreach_key(ev) {
        if (ev->c == ev_key_space) ev_consume_key(ev);
    }
}

static struct pt ux_editor_ruler_pt(const struct ux_editor *ed, struct pos mp, enum ev_mods mods)
{
    struct pt wp = ux_editor_screen_to_world(ed, mp);
    const struct map *m = session_map();
    if (m && ev_mods_has(mods, ev_mods_shift))
        wp = map_grid_snap(&m->grid, wp);
    return wp;
}

static void ux_editor_handle_buttons(struct ux_editor *ed, struct rect area)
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
                bool space_pan = ux_editor_space_pan_allowed();
                ui_focus_reset();
                if (space_pan) {
                    ed->pan = (typeof(ed->pan)) {
                        .pending = true, .btn = ev_button_left,
                        .start_px = mp, .start_center = session_cam_center(),
                    };
                    ev_consume_button(ev);
                }
                else if (session_ruler()) {
                    struct pt wp = ux_editor_ruler_pt(ed, mp, ev->mods);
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
                ed->ruler_drag.end = ux_editor_ruler_pt(ed, mp, ev->mods);
                ed->ruler_drag.active = false;
                ev_consume_button(ev);
            }
        }
    }
}

static void ux_editor_update_drags(struct ux_editor *ed)
{
    struct pos mp = ev_mouse_pos();

    if (ed->pan.pending || ed->pan.active) {
        bool space_lost = (ed->pan.btn == ev_button_left) && !ux_editor_space_pan_allowed();
        if (!ev_button_down(ed->pan.btn) || space_lost) {
            ed->pan.pending = false;
            ed->pan.active = false;
        }
        else {
            int64_t dx = mp.x - ed->pan.start_px.x;
            int64_t dy = mp.y - ed->pan.start_px.y;
            if (ed->pan.pending && (dx * dx + dy * dy) > (ux_editor_pan_thresh * ux_editor_pan_thresh)) {
                ed->pan.pending = false;
                ed->pan.active = true;
            }
            if (ed->pan.active) {
                double s = ux_editor_px_per_cell(ed);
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
            ed->ruler_drag.end = ux_editor_ruler_pt(ed, mp, ev_mods());
            engine_redraw();
        }
    }
}

static void ux_editor_handle_wheel(struct ux_editor *, struct rect area)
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
        ux_editor_zoom_step(pow(ux_editor_zoom_step_wheel, steps), mp);
        ev_consume_scroll(ev);
    }
}

static void ux_editor_canvas_event(struct ux_editor *ed)
{
    struct rect area = ux_editor_canvas_rect(ed);
    ux_editor_ensure_canvas_rect(ed);
    ux_editor_poll_cmds(ed);
    ux_editor_update_keys(ed);
    ux_editor_handle_buttons(ed, area);
    ux_editor_update_drags(ed);
    ux_editor_handle_wheel(ed, area);
    ux_editor_sync_cursor(ed);

    struct pos mp = ev_mouse_pos();
    if (ed->pan.active) engine_set_cursor(engine_cursor_hand);
    else if (!ux_point_occluded(mp) && rect_contains(area, mp))
        engine_set_cursor(session_ruler() ? engine_cursor_crosshair : engine_cursor_arrow);
}
