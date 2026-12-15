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

static struct rect ux_editor_canvas_rect(const struct ux_editor *ed)
{
    if (ed && ed->canvas_rect.w > 0 && ed->canvas_rect.h > 0)
        return ed->canvas_rect;
    return engine_area();
}

static inline double ux_editor_px_per_cell(const struct ux_editor *ed)
{
    return ed->cam.zoom * ux_editor_base_px_per_cell;
}

static struct pt ux_editor_screen_to_world(const struct ux_editor *ed, struct pos p)
{
    struct rect area = ux_editor_canvas_rect(ed);
    double s = ux_editor_px_per_cell(ed);
    double cx = (double) area.x + 0.5 * (double) area.w;
    double cy = (double) area.y + 0.5 * (double) area.h;
    return make_pt(
            ed->cam.center.x + ((double) p.x - cx) / s,
            ed->cam.center.y + ((double) p.y - cy) / s);
}

static struct pt ux_editor_world_to_screen_pt(const struct ux_editor *ed, struct pt world)
{
    struct rect area = ux_editor_canvas_rect(ed);
    double s = ux_editor_px_per_cell(ed);
    double cx = (double) area.x + 0.5 * (double) area.w;
    double cy = (double) area.y + 0.5 * (double) area.h;
    return make_pt(
            cx + (world.x - ed->cam.center.x) * s,
            cy + (world.y - ed->cam.center.y) * s);
}

static struct pos ux_editor_world_to_screen(const struct ux_editor *ed, struct pt world)
{
    struct pt sp = ux_editor_world_to_screen_pt(ed, world);
    double x = locus_bound(sp.x, -1e9, 1e9);
    double y = locus_bound(sp.y, -1e9, 1e9);
    return make_pos((unit) llround(x), (unit) llround(y));
}

static void ux_editor_sync_scopes(const struct ux_editor *ed)
{
    if (!ui_scope_is_active(ux_scope_editor)) return;
    ui_scope_set_mode(ux_editor_tools[ed->tool].scope);
    if (ed->ruler) ui_scope_push(ux_scope_editor_ruler);
}

static void ux_editor_sync_title(struct ux_editor *ed)
{
    if (!ed || !ed->map) return;

    const struct map_level *lvl = map_active_level_c(ed->map);
    struct str map_name = strbuf_str(&ed->map->name);
    struct str lvl_name = lvl ? strbuf_str(&lvl->name) : str_lit("Level 1");
    const char *dirty_mark = ux_editor_dirty() ? " *" : "";

    locus_cleanup(strbuf_free) struct strbuf next = {0};
    strbuf_setf(&next, "%.*s%s \xe2\x80\x94 %.*s \xe2\x80\x94 Locus",
            str_fmt(map_name), dirty_mark, str_fmt(lvl_name));

    if (!ed->title_init || !str_eq(strbuf_str(&next), strbuf_str(&ed->title_cache))) {
        strbuf_set(&ed->title_cache, strbuf_str(&next));
        ed->title_init = true;
        engine_set_title(strbuf_cstr(&ed->title_cache));
    }
}


// -----------------------------------------------------------------------------
// public status toggles & viewport
// -----------------------------------------------------------------------------

bool ux_editor_snap(void)             { struct ux_editor *ed = ux_editor(); return ed && ed->snap; }
bool ux_editor_grid(void)             { struct ux_editor *ed = ux_editor(); return ed && ed->grid; }
bool ux_editor_lighting(void)         { struct ux_editor *ed = ux_editor(); return ed && ed->lighting; }
bool ux_editor_ruler(void)            { struct ux_editor *ed = ux_editor(); return ed && ed->ruler; }
bool ux_editor_coords_on_cursor(void) { struct ux_editor *ed = ux_editor(); return ed && ed->coords_on_cursor; }
bool ux_editor_highlight_active(void) { struct ux_editor *ed = ux_editor(); return ed && ed->highlight_active; }
double ux_editor_zoom(void)           { struct ux_editor *ed = ux_editor(); return ed ? ed->cam.zoom : ux_editor_default_zoom; }

void ux_editor_set_snap(bool on)
{
    struct ux_editor *ed = ux_editor();
    if (!ed || ed->snap == on) return;
    ed->snap = on;
    ux_editor_bump_view(ed);
}

void ux_editor_set_grid(bool on)
{
    struct ux_editor *ed = ux_editor();
    if (!ed || ed->grid == on) return;
    ed->grid = on;
    ux_editor_bump_view(ed);
}

void ux_editor_set_lighting(bool on)
{
    struct ux_editor *ed = ux_editor();
    if (!ed || ed->lighting == on) return;
    ed->lighting = on;
    ux_editor_bump_view(ed);
}

void ux_editor_set_ruler(bool on)
{
    struct ux_editor *ed = ux_editor();
    if (!ed || ed->ruler == on) return;
    ed->ruler = on;
    if (!on) ed->ruler_drag = (typeof(ed->ruler_drag)) {0};
    ux_editor_sync_scopes(ed);
    ux_editor_bump_view(ed);
}

void ux_editor_set_coords_on_cursor(bool on)
{
    struct ux_editor *ed = ux_editor();
    if (!ed || ed->coords_on_cursor == on) return;
    ed->coords_on_cursor = on;
    ux_editor_bump_view(ed);
}

void ux_editor_set_highlight_active(bool on)
{
    struct ux_editor *ed = ux_editor();
    if (!ed || ed->highlight_active == on) return;
    ed->highlight_active = on;
    ux_editor_bump_view(ed);
}

struct pt ux_editor_cursor_world(bool *in_canvas_out)
{
    struct ux_editor *ed = ux_editor();
    if (!ed) {
        if (in_canvas_out) *in_canvas_out = false;
        return pt_nil();
    }

    struct pos mp = ev_mouse_pos();
    struct rect area = ux_editor_canvas_rect(ed);
    bool in = rect_contains(area, mp) && !ux_point_occluded(mp);
    if (in_canvas_out) *in_canvas_out = in;
    return ux_editor_screen_to_world(ed, mp);
}

struct map_cell ux_editor_cursor_cell(bool *in_canvas_out)
{
    struct ux_editor *ed = ux_editor();
    if (!ed || !ed->map) {
        if (in_canvas_out) *in_canvas_out = false;
        return make_map_cell(0, 0);
    }
    struct pt wp = ux_editor_cursor_world(in_canvas_out);
    return map_grid_pt_to_cell(&ed->map->grid, wp);
}

void ux_editor_set_zoom(double zoom)
{
    struct ux_editor *ed = ux_editor();
    if (!ed || !isfinite(zoom)) return;
    ed->cam.zoom = locus_bound(zoom, ux_editor_min_zoom, ux_editor_max_zoom);
    ux_editor_bump_view(ed);
}

void ux_editor_zoom_step(double factor, struct pos pivot_px)
{
    struct ux_editor *ed = ux_editor();
    if (!ed || !f64_is_pos(factor)) return;

    struct pt world_before = ux_editor_screen_to_world(ed, pivot_px);
    ed->cam.zoom = locus_bound(ed->cam.zoom * factor, ux_editor_min_zoom, ux_editor_max_zoom);

    struct rect area = ux_editor_canvas_rect(ed);
    double s = ux_editor_px_per_cell(ed);
    double cx = (double) area.x + 0.5 * (double) area.w;
    double cy = (double) area.y + 0.5 * (double) area.h;
    ed->cam.center = make_pt(
            world_before.x - ((double) pivot_px.x - cx) / s,
            world_before.y - ((double) pivot_px.y - cy) / s);
    ux_editor_bump_view(ed);
}

void ux_editor_zoom_fit(void)
{
    struct ux_editor *ed = ux_editor();
    if (!ed || !ed->map) return;

    struct rect area = ux_editor_canvas_rect(ed);
    double w = (double) ed->map->grid.w;
    double h = (double) ed->map->grid.h;
    double pad = locus_min(24.0, 0.1 * locus_min((double) area.w, (double) area.h));
    double avail_w = locus_max((double) area.w - 2.0 * pad, 1.0);
    double avail_h = locus_max((double) area.h - 2.0 * pad, 1.0);
    double ppc = locus_min(avail_w / w, avail_h / h);

    ed->cam.zoom = locus_bound(
            ppc / ux_editor_base_px_per_cell, ux_editor_min_zoom, ux_editor_max_zoom);
    ed->cam.center = make_pt(0.5 * w, 0.5 * h);
    ux_editor_bump_view(ed);
}

void ux_editor_center_on(struct pt world)
{
    struct ux_editor *ed = ux_editor();
    if (!ed || !pt_finite(world)) return;
    ed->cam.center = world;
    ux_editor_bump_view(ed);
}


// -----------------------------------------------------------------------------
// input, pan, zoom & shortcuts
// -----------------------------------------------------------------------------

static bool ux_editor_bare_wheel_zoom(enum ux_tool tool)
{
    return tool == ux_tool_select
        || tool == ux_tool_area
        || tool == ux_tool_path
        || tool == ux_tool_wall
        || tool == ux_tool_text;
}

static void ux_editor_activate_slot(struct ux_editor *ed, uint8_t slot)
{
    struct map_level *lvl = map_active_level(ed->map);
    if (!lvl) return;

    for (size_t i = 0; i < lvl->layers.len; ++i) {
        if (lvl->layers.v[i].slot != slot) continue;
        if (lvl->active_layer != lvl->layers.v[i].id) {
            (void) map_set_active_layer(ed->map, lvl->layers.v[i].id);
            ux_editor_bump_map(ed, false);
        }
        return;
    }
}

static void ux_editor_poll_cmds(struct ux_editor *ed)
{
    if (ui_cmd_poll(ux_cmd_edit_undo)) { ux_editor_undo(); return; }
    if (ui_cmd_poll(ux_cmd_edit_redo) || ui_cmd_poll(ux_cmd_edit_redo_alt)) { ux_editor_redo(); return; }
    if (ui_cmd_poll(ux_cmd_file_new)) { ux_editor_open_new_map(); return; }
    if (ui_cmd_poll(ux_cmd_app_prefs)) { ux_editor_open_prefs(); return; }
    if (ui_cmd_poll(ux_cmd_app_quit)) { engine_quit(); return; }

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
        ux_editor_activate_slot(ed, (uint8_t) (cmd - ux_cmd_layer_slot_1 + 1U));
        return;
    }

    struct rect area = ux_editor_canvas_rect(ed);
    struct pos center_px = make_pos(area.x + area.w / 2, area.y + area.h / 2);

    switch (cmd)
    {
    case ux_cmd_view_map:          { ux_editor_toggle_left_drawer(ux_view_map); break; }
    case ux_cmd_view_scene:        { ux_editor_toggle_left_drawer(ux_view_scene); break; }
    case ux_cmd_view_history:      { ux_editor_toggle_left_drawer(ux_view_history); break; }
    case ux_cmd_editor_zoom_in:    { ux_editor_zoom_step(ux_editor_zoom_step_btn, center_px); break; }
    case ux_cmd_editor_zoom_out:   { ux_editor_zoom_step(1.0 / ux_editor_zoom_step_btn, center_px); break; }
    case ux_cmd_editor_zoom_fit:   { ux_editor_zoom_fit(); break; }
    case ux_cmd_editor_zoom_100:   { ux_editor_set_zoom(1.0); break; }
    case ux_cmd_editor_toggle_snap:   { ux_editor_set_snap(!ed->snap); break; }
    case ux_cmd_editor_toggle_grid:   { ux_editor_set_grid(!ed->grid); break; }
    case ux_cmd_editor_toggle_light:  { ux_editor_set_lighting(!ed->lighting); break; }
    case ux_cmd_editor_toggle_ruler:  { ux_editor_set_ruler(!ed->ruler); break; }
    case ux_cmd_editor_toggle_coords: { ux_editor_set_coords_on_cursor(!ed->coords_on_cursor); break; }
    case ux_cmd_editor_toggle_hi:     { ux_editor_set_highlight_active(!ed->highlight_active); break; }
    default: { break; }
    }
}

static void ux_editor_update_keys(struct ux_editor *ed)
{
    ev_foreach_key(ev) {
        if (ev->c != ev_key_space) continue;
        if (ev->state == ev_state_up) ed->space_down = false;
        else if (!ui_focus_is_text_input() && !ui_overlay_active()) ed->space_down = true;
    }
}

static struct pt ux_editor_ruler_pt(const struct ux_editor *ed, struct pos mp, enum ev_mods mods)
{
    struct pt wp = ux_editor_screen_to_world(ed, mp);
    if (ev_mods_has(mods, ev_mods_shift))
        wp = map_grid_snap(&ed->map->grid, wp);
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
                    .start_px = mp, .start_center = ed->cam.center,
                };
                ev_consume_button(ev);
            }
            else if (ev->button == ev_button_left) {
                ui_focus_reset();
                if (ed->space_down) {
                    ed->pan = (typeof(ed->pan)) {
                        .pending = true, .btn = ev_button_left,
                        .start_px = mp, .start_center = ed->cam.center,
                    };
                    ev_consume_button(ev);
                }
                else if (ed->ruler) {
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
        if (!ev_button_down(ed->pan.btn)) {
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
                ed->cam.center = make_pt(
                        ed->pan.start_center.x - (double) dx / s,
                        ed->pan.start_center.y - (double) dy / s);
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

static void ux_editor_handle_wheel(struct ux_editor *ed, struct rect area)
{
    struct pos mp = ev_mouse_pos();
    if (ui_capture_any() || ux_point_occluded(mp) || !rect_contains(area, mp))
        return;

    bool bare_ok = ux_editor_bare_wheel_zoom(ed->tool);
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
    ux_editor_poll_cmds(ed);
    ux_editor_update_keys(ed);
    ux_editor_handle_buttons(ed, area);
    ux_editor_update_drags(ed);
    ux_editor_handle_wheel(ed, area);

    struct pos mp = ev_mouse_pos();
    if (ed->pan.active) engine_set_cursor(engine_cursor_hand);
    else if (!ux_point_occluded(mp) && rect_contains(area, mp))
        engine_set_cursor(ed->ruler ? engine_cursor_crosshair : engine_cursor_arrow);
}
