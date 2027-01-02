/* canvas.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & coordinate math
// -----------------------------------------------------------------------------

constexpr double editor_zoom_step_btn   = 1.25;
constexpr double editor_zoom_step_wheel = 1.15;

struct rect editor_canvas_rect(void)
{
    struct rect r = session_canvas_rect();
    if (r.w > 0 && r.h > 0) return r;
    return engine_area();
}

static void editor_ensure_canvas_rect(void)
{
    struct rect r = session_canvas_rect();
    if (r.w <= 0 || r.h <= 0)
        session_set_canvas_rect(editor_canvas_rect());
}

double editor_px_per_cell(void)
{
    return session_zoom() * session_base_px_per_cell;
}

struct pt editor_screen_to_world(struct pos p)
{
    editor_ensure_canvas_rect();
    return session_screen_to_world(p);
}

struct pos editor_world_to_screen(struct pt world)
{
    editor_ensure_canvas_rect();
    return session_world_to_screen(world);
}


// -----------------------------------------------------------------------------
// snapping
// -----------------------------------------------------------------------------

bool editor_effective_snap(void)
{
    return session_snap() != ev_mods_has(ev_mods(), ev_mods_shift);
}

struct editor_snap_ctx
{
    const struct map *m;
    struct pt world;
    struct { map_id entity_id; size_t vert_ix; } skip;
    struct { bool found; double d2; struct pt pt; } best;
};

static void editor_snap_visit_curve(
        struct editor_snap_ctx *ctx,
        map_id id,
        uint32_t ring_id,
        uint32_t skip_ring_id,
        const struct map_curve *curve)
{
    for (size_t i = 0; i < curve->pts.len; ++i) {
        if (id == ctx->skip.entity_id &&
            (skip_ring_id == 0 || ring_id == skip_ring_id) &&
            i == ctx->skip.vert_ix)
        {
            continue;
        }
        double d2 = pt_dist2(ctx->world, curve->pts.v[i].pos);
        if (!ctx->best.found ? (d2 <= ctx->best.d2) : (d2 < ctx->best.d2)) {
            ctx->best.d2 = d2;
            ctx->best.pt = curve->pts.v[i].pos;
            ctx->best.found = true;
        }
    }
}

static bool editor_snap_visit(bvh_node, struct bbox, uint64_t val, void *raw)
{
    struct editor_snap_ctx *ctx = raw;
    map_id id = (map_id) val;
    if (map_id_kind(id) == map_kind_area) {
        if (!editor_entity_unlocked(ctx->m, id)) return true;
        const struct map_area *area = map_area_get_c(ctx->m, id);
        if (!area) return true;
        if (area->ops.len > 0) {
            bool any_vis = false;
            for (size_t i = 0; i < area->ops.len; ++i) {
                if (editor_layer_unlocked_visible(ctx->m, area->ops.v[i].layer_id, true)) {
                    any_vis = true;
                    break;
                }
            }
            if (!any_vis) return true;
        }
        uint32_t skip_ring = (editor_curve_edit_entity() == id) ? editor_curve_edit_ring() : 0;
        for (size_t ri = 0; ri < area->rings.len; ++ri) {
            const struct map_area_ring *ring = &area->rings.v[ri];
            editor_snap_visit_curve(ctx, id, ring->id, skip_ring, &ring->curve);
        }
        return true;
    }

    const struct map_curve *curve = map_entity_curve_c(ctx->m, id);
    if (!curve) return true;
    if (!editor_layer_unlocked_visible(ctx->m, map_entity_layer_id(ctx->m, id), true))
        return true;

    editor_snap_visit_curve(ctx, id, 0, 0, curve);
    return true;
}

struct editor_snap_pt editor_snap_curve_pt(
        const struct map *m,
        struct pt world,
        map_id skip_entity_id,
        size_t skip_vert_ix,
        double px_per_cell)
{
    if (!m || !pt_finite(world)) return (struct editor_snap_pt) { .world = world };

    const struct map_level *lvl = map_active_level_c(m);
    if (lvl && f64_is_pos(px_per_cell)) {
        double rad = 10.0 / px_per_cell;
        struct editor_snap_ctx ctx = {
            .m = m,
            .world = world,
            .skip = { .entity_id = skip_entity_id, .vert_ix = skip_vert_ix },
            .best = { .d2 = rad * rad },
        };
        (void) bvh_query_radius(&lvl->spatial, world, rad, editor_snap_visit, &ctx);
        if (ctx.best.found)
            return (struct editor_snap_pt) { .world = ctx.best.pt, .snapped_vert = true };
    }

    if (editor_effective_snap()) {
        return (struct editor_snap_pt) {
            .world = map_grid_snap(&m->grid, world),
            .snapped_grid = true,
        };
    }
    return (struct editor_snap_pt) { .world = world };
}


// -----------------------------------------------------------------------------
// input, pan, zoom & shortcuts
// -----------------------------------------------------------------------------

bool editor_left_released(void)
{
    bool released = !ev_button_down(ev_button_left);
    ev_foreach_button(ev) {
        if (ev->button == ev_button_left && ev->state == ev_state_up) {
            ev_consume_button(ev);
            released = true;
        }
    }
    return released;
}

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

static void editor_step_level(int dir)
{
    const struct map *m = session_map();
    if (!m || m->levels.len < 2U) return;
    size_t ix = map_level_index(m, m->active_level);
    if (ix == SIZE_MAX) return;

    if (dir > 0 && ix + 1U < m->levels.len)
        (void) session_set_active_level(m->levels.v[ix + 1U].id);
    else if (dir < 0 && ix > 0U)
        (void) session_set_active_level(m->levels.v[ix - 1U].id);
}

static void editor_handle_clipboard_cmd(struct editor *ed, ui_cmd_t cmd)
{
    if (ui_focus_is_text_input() || editor_text_editing()) return;

    if (cmd == chrome_cmd_edit_paste) {
        if (!session_clipboard_has_data()) return;
        editor_cancel_drags(ed);
        bool in_canvas = false;
        struct pt cursor = session_cursor_world(&in_canvas);
        const struct map *m = session_map();
        if (in_canvas && m) {
            struct pt pos = editor_effective_snap() ? map_grid_snap(&m->grid, cursor) : cursor;
            (void) session_clipboard_paste(true, pos);
        }
        else {
            (void) session_clipboard_paste(false, make_pt(0, 0));
        }
        return;
    }

    size_t n = session_select_count();
    if (!n) return;

    switch (cmd)
    {
    case chrome_cmd_edit_copy: {
        if (session_clipboard_copy(session_select_ids(), n))
            chrome_log(st_info, "Copied %zu %s", n, n == 1 ? "item" : "items");
        break;
    }
    case chrome_cmd_edit_cut: {
        editor_cancel_drags(ed);
        (void) session_clipboard_cut(session_select_ids(), n);
        break;
    }
    case chrome_cmd_edit_duplicate: {
        editor_cancel_drags(ed);
        (void) session_clipboard_duplicate(session_select_ids(), n);
        break;
    }
    default: { break; }
    }
}

static void editor_poll_cmds(struct editor *ed)
{
    if (ui_cmd_poll(chrome_cmd_edit_undo)) {
        editor_cancel_drags(ed);
        session_undo();
        return;
    }
    if (ui_cmd_poll(chrome_cmd_edit_redo) || ui_cmd_poll(chrome_cmd_edit_redo_alt)) {
        editor_cancel_drags(ed);
        session_redo();
        return;
    }

    ui_cmd_t pick_cmd = ui_cmd_poll_scope(chrome_scope_editor_pick);
    if (pick_cmd == chrome_cmd_pick_cancel) { session_pick_cancel(); return; }
    if (pick_cmd == chrome_cmd_pick_apply)  { (void) session_pick_apply(); return; }

    if (ui_cmd_poll_scope(chrome_scope_editor_ruler) == chrome_cmd_ruler_cancel) {
        ed->ruler_drag = (typeof(ed->ruler_drag)) {0};
        session_set_ruler(false);
        return;
    }

    ui_cmd_t cmd = ui_cmd_poll_scope(chrome_scope_editor);
    if (!cmd) return;

    static_assert(chrome_cmd_tool_area   - chrome_cmd_tool_select == session_tool_area);
    static_assert(chrome_cmd_tool_brush  - chrome_cmd_tool_select == session_tool_brush);
    static_assert(chrome_cmd_tool_path   - chrome_cmd_tool_select == session_tool_path);
    static_assert(chrome_cmd_tool_wall   - chrome_cmd_tool_select == session_tool_wall);
    static_assert(chrome_cmd_tool_portal - chrome_cmd_tool_select == session_tool_portal);
    static_assert(chrome_cmd_tool_object - chrome_cmd_tool_select == session_tool_object);
    static_assert(chrome_cmd_tool_text   - chrome_cmd_tool_select == session_tool_text);
    static_assert(chrome_cmd_tool_light  - chrome_cmd_tool_select == session_tool_light);
    static_assert(chrome_cmd_tool_light  - chrome_cmd_tool_select + 1 == session_tool_len);

    static_assert(chrome_cmd_layer_slot_2 - chrome_cmd_layer_slot_1 == 1);
    static_assert(chrome_cmd_layer_slot_3 - chrome_cmd_layer_slot_1 == 2);
    static_assert(chrome_cmd_layer_slot_4 - chrome_cmd_layer_slot_1 == 3);
    static_assert(chrome_cmd_layer_slot_5 - chrome_cmd_layer_slot_1 == 4);
    static_assert(chrome_cmd_layer_slot_6 - chrome_cmd_layer_slot_1 == 5);
    static_assert(chrome_cmd_layer_slot_7 - chrome_cmd_layer_slot_1 == 6);
    static_assert(chrome_cmd_layer_slot_8 - chrome_cmd_layer_slot_1 == 7);
    static_assert(chrome_cmd_layer_slot_9 - chrome_cmd_layer_slot_1 == 8);
    static_assert(chrome_cmd_layer_slot_0 - chrome_cmd_layer_slot_1 == 9);
    static_assert(chrome_cmd_layer_slot_0 - chrome_cmd_layer_slot_1 + 1 == map_layer_slots);

    if (cmd >= chrome_cmd_tool_select && cmd <= chrome_cmd_tool_light) {
        ed->ruler_drag.active = false;
        chrome_workspace_set_tool((enum session_tool) (cmd - chrome_cmd_tool_select), false);
        return;
    }
    if (cmd >= chrome_cmd_layer_slot_1 && cmd <= chrome_cmd_layer_slot_0) {
        editor_activate_slot((uint8_t) (cmd - chrome_cmd_layer_slot_1 + 1U));
        return;
    }

    struct rect area = editor_canvas_rect();
    struct pos center_px = make_pos(area.x + area.w / 2, area.y + area.h / 2);

    switch (cmd)
    {
    case chrome_cmd_view_map:             { chrome_workspace_toggle_left(chrome_view_map); break; }
    case chrome_cmd_view_scene:           { chrome_workspace_toggle_left(chrome_view_scene); break; }
    case chrome_cmd_view_history:         { chrome_workspace_toggle_left(chrome_view_history); break; }
    case chrome_cmd_history_bookmark:     { chrome_show_arg(chrome_view_history, 1); break; }
    case chrome_cmd_level_up:             { editor_step_level(1); break; }
    case chrome_cmd_level_down:           { editor_step_level(-1); break; }
    case chrome_cmd_editor_zoom_in:       { session_zoom_step(editor_zoom_step_btn, center_px); break; }
    case chrome_cmd_editor_zoom_out:      { session_zoom_step(1.0 / editor_zoom_step_btn, center_px); break; }
    case chrome_cmd_editor_zoom_fit:      { session_zoom_fit(); break; }
    case chrome_cmd_editor_zoom_100:      { session_set_zoom(1.0); break; }
    case chrome_cmd_editor_toggle_snap:   { session_set_snap(!session_snap()); break; }
    case chrome_cmd_editor_toggle_grid:   { session_set_grid(!session_grid()); break; }
    case chrome_cmd_editor_toggle_light:  { session_set_lighting(!session_lighting()); break; }
    case chrome_cmd_editor_toggle_ruler: {
        bool next = !session_ruler();
        if (next) {
            editor_text_edit_commit();
            editor_cancel_drags(ed);
        }
        else {
            ed->ruler_drag = (typeof(ed->ruler_drag)) {0};
        }
        session_set_ruler(next);
        break;
    }
    case chrome_cmd_editor_toggle_coords: { session_set_coords_on_cursor(!session_coords_on_cursor()); break; }
    case chrome_cmd_editor_toggle_hi:     { session_set_highlight_active(!session_highlight_active()); break; }
    case chrome_cmd_edit_copy:
    case chrome_cmd_edit_cut:
    case chrome_cmd_edit_paste:
    case chrome_cmd_edit_duplicate:       { editor_handle_clipboard_cmd(ed, cmd); break; }
    default: { break; }
    }
}

static bool editor_space_pan_allowed(void)
{
    return ev_space_down() && !ui_focus_is_text_input() &&
        !editor_text_editing() && !ui_overlay_active();
}

static void editor_consume_pan_key(void)
{
    if (ui_focus_is_text_input() || editor_text_editing() || ui_overlay_active())
        return;
    if (chrome_point_occluded(ev_mouse_pos())) return;

    ev_foreach_key(ev) {
        if (ev->c == ev_key_space) ev_consume_key(ev);
    }
}

static struct pt editor_ruler_pt(struct pos mp, enum ev_mods mods)
{
    struct pt wp = editor_screen_to_world(mp);
    const struct map *m = session_map();
    if (m && ev_mods_has(mods, ev_mods_shift))
        wp = map_grid_snap(&m->grid, wp);
    return wp;
}

static void editor_start_pan(struct editor *ed, enum ev_button_code btn, struct pos mp)
{
    ed->pan = (typeof(ed->pan)) {
        .pending = true,
        .btn = btn,
        .start = { .px = mp, .center = session_cam_center() },
    };
}

static void editor_handle_button_down(
        struct editor *ed, const struct ev_button *ev, struct pos mp)
{
    if (ev->button == ev_button_right) {
        ui_focus_reset();
        editor_start_pan(ed, ev_button_right, mp);
        ev_consume_button(ev);
        return;
    }
    if (ev->button != ev_button_left) return;

    ui_focus_reset();
    if (editor_space_pan_allowed()) {
        editor_start_pan(ed, ev_button_left, mp);
        ev_consume_button(ev);
    }
    else if (session_ruler()) {
        struct pt wp = editor_ruler_pt(mp, ev->mods);
        ed->ruler_drag = (typeof(ed->ruler_drag)) {
            .active = true, .has_measure = true, .start = wp, .end = wp,
        };
        ev_consume_button(ev);
    }
}

static void editor_handle_button_up(
        struct editor *ed, const struct ev_button *ev, struct pos mp)
{
    if ((ed->pan.pending || ed->pan.active) && ev->button == ed->pan.btn) {
        if (ed->pan.pending && !ed->pan.active && ev->button == ev_button_right) {
            double dx = (double) mp.x - (double) ed->pan.start.px.x;
            double dy = (double) mp.y - (double) ed->pan.start.px.y;
            unit thresh = editor_st.canvas.pan_thresh;
            if ((dx * dx + dy * dy) <= (double) (thresh * thresh)) {
                ed->short_right_click = true;
                ed->ruler_drag = (typeof(ed->ruler_drag)) {0};
            }
        }
        ed->pan.pending = false;
        ed->pan.active = false;
        ev_consume_button(ev);
        return;
    }
    if (ed->ruler_drag.active && ev->button == ev_button_left) {
        ed->ruler_drag.end = editor_ruler_pt(mp, ev->mods);
        ed->ruler_drag.active = false;
        ev_consume_button(ev);
    }
}

static void editor_handle_buttons(struct editor *ed, struct rect area)
{
    struct pos mp = ev_mouse_pos();
    bool can_start = !ui_capture_any() && !chrome_point_occluded(mp) && rect_contains(area, mp);

    ev_foreach_button(ev) {
        if (ev->state == ev_state_down && can_start)
            editor_handle_button_down(ed, ev, mp);
        else if (ev->state == ev_state_up)
            editor_handle_button_up(ed, ev, mp);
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
            double dx = (double) mp.x - (double) ed->pan.start.px.x;
            double dy = (double) mp.y - (double) ed->pan.start.px.y;
            unit thresh = editor_st.canvas.pan_thresh;
            if (ed->pan.pending && (dx * dx + dy * dy) > (double) (thresh * thresh)) {
                ed->pan.pending = false;
                ed->pan.active = true;
                editor_cancel_drags_ex(ed, true);
            }
            if (ed->pan.active) {
                double s = editor_px_per_cell();
                session_set_cam_center(make_pt(
                        ed->pan.start.center.x - dx / s,
                        ed->pan.start.center.y - dy / s));
                engine_redraw();
            }
        }
    }

    if (ed->ruler_drag.active) {
        if (!ev_button_down(ev_button_left)) {
            ed->ruler_drag.active = false;
        }
        else {
            ed->ruler_drag.end = editor_ruler_pt(mp, ev_mods());
            engine_redraw();
        }
    }
}

static void editor_sync_cursor(void)
{
    struct pos mp = ev_mouse_pos();
    struct rect area = editor_canvas_rect();
    bool in = rect_contains(area, mp) && !chrome_point_occluded(mp);
    session_set_cursor(editor_screen_to_world(mp), in);
}

static void editor_handle_wheel(struct rect area)
{
    struct pos mp = ev_mouse_pos();
    if (ui_capture_any() || chrome_point_occluded(mp) || !rect_contains(area, mp))
        return;

    bool zoomed = false;
    ev_foreach_scroll(ev) {
        if (!ev_mods_has(ev->mods, ev_mods_ctrl) && !ev_mods_eq(ev->mods, ev_mods_nil))
            continue;
        if (ev->dy == 0.0) continue;

        double steps = locus_bound(ev->dy, -8.0, 8.0);
        session_zoom_step(pow(editor_zoom_step_wheel, steps), mp);
        ev_consume_scroll(ev);
        zoomed = true;
    }
    if (zoomed) editor_sync_cursor();
}

void editor_canvas_event(struct editor *ed)
{
    ed->short_right_click = false;
    struct rect area = editor_canvas_rect();
    editor_ensure_canvas_rect();
    editor_poll_cmds(ed);
    editor_sync_active_tool(ed);
    editor_consume_pan_key();
    editor_handle_buttons(ed, area);
    editor_update_drags(ed);
    editor_sync_cursor();

    struct pos mp = ev_mouse_pos();
    if (!chrome_point_occluded(mp) && rect_contains(area, mp)) {
        engine_set_cursor(session_ruler()
                ? engine_cursor_crosshair
                : (editor_text_editing() ? engine_cursor_ibeam : engine_cursor_arrow));
    }

    if (!ed->pan.active && !ed->ruler_drag.active && !session_ruler()) {
        if (editor_text_editing()) {
            enum chrome_view left_v = chrome_slot(chrome_slot_left);
            const struct ui_widget *fw = ui_focus_element();
            bool in_text_content = fw && fw->id && strcmp(fw->id, "text_content") == 0;
            if (session_pick_active() ||
                (ui_focus_is_text_input() && !in_text_content) ||
                ui_overlay_has_modal() ||
                (left_v != chrome_view_nil && left_v != chrome_view_tool))
            {
                editor_text_edit_commit();
            }
            else if (!in_text_content) {
                editor_text_edit_event(area);
            }
        }
        else {
            struct editor_tool_slot *slot = editor_active_slot(ed);
            if (slot->ops && slot->ops->canvas.event)
                slot->ops->canvas.event(slot->state, area);
        }
    }

    editor_handle_wheel(area);

    if (ed->pan.active) engine_set_cursor(engine_cursor_hand);
}


// -----------------------------------------------------------------------------
// overlays: pills, ruler, cursor coords & active layer badge
// -----------------------------------------------------------------------------

static struct dim editor_pill_dim(const struct editor_pill_style *s, struct str text)
{
    struct dim td = font_measure(s->font, text);
    return make_dim(td.w + s->pad.w * 2, td.h + s->pad.h * 2);
}

static void editor_draw_pill(
        render_layer layer_bg, render_layer layer_fg,
        struct pos p, struct str text, const struct editor_pill_style *s)
{
    struct dim d = editor_pill_dim(s, text);
    struct rect box = make_rect(p.x, p.y, d.w, d.h);
    render_rect(layer_bg, box, (struct render_rect_opts) {
        .fill = s->bg,
        .stroke = s->border.color,
        .stroke_width = s->border.width,
        .radius = s->radius,
    });
    render_text(layer_fg, s->font, make_pos(box.x + s->pad.w, box.y + s->pad.h), text,
            (struct render_text_opts) { .fg = s->fg });
}

static void editor_render_ruler(
        const struct editor *ed, const struct map *m,
        render_layer layer_bg, render_layer layer_fg, struct rect area)
{
    if (!session_ruler() || !ed->ruler_drag.has_measure) return;

    const typeof(editor_st.overlay.ruler) *rs = &editor_st.overlay.ruler;
    struct pos sa = editor_world_to_screen(ed->ruler_drag.start);
    struct pos sb = editor_world_to_screen(ed->ruler_drag.end);
    render_line(layer_bg, (struct line) { sa, sb }, (struct render_line_opts) {
        .a_fg = rs->line.color, .width = rs->line.width, .cap = render_cap_round,
    });
    struct render_circle_opts copts = {
        .center = rs->end.fill,
        .stroke = rs->end.stroke.color,
        .stroke_width = rs->end.stroke.width,
    };
    render_circle(layer_bg, sa, rs->end.radius, copts);
    render_circle(layer_bg, sb, rs->end.radius, copts);

    double cells = pt_dist(ed->ruler_drag.start, ed->ruler_drag.end);
    double dist = cells * m->grid.cell.scale;
    locus_cleanup(strbuf_free) struct strbuf lbl = {0};
    if (m->grid.unit == map_unit_cells) {
        strbuf_setf(&lbl, "%.1f cells", cells);
    }
    else {
        struct str u = map_unit_str(m->grid.unit);
        strbuf_setf(&lbl, "%.1f %.*s \xc2\xb7 %.1f cells", dist, str_fmt(u), cells);
    }

    struct dim pd = editor_pill_dim(&rs->pill, strbuf_str(&lbl));
    struct pos lp = make_pos(
            locus_bound((sa.x + sb.x) / 2 + 8, area.x + 4, locus_max(area.x + 4, area.x + area.w - pd.w - 4)),
            locus_bound((sa.y + sb.y) / 2 - pd.h - 8, area.y + 4, locus_max(area.y + 4, area.y + area.h - pd.h - 4)));
    editor_draw_pill(layer_bg, layer_fg, lp, strbuf_str(&lbl), &rs->pill);
}

static void editor_render_coords(
        const struct map *m,
        render_layer layer_bg, render_layer layer_fg, struct rect area)
{
    if (!session_coords_on_cursor()) return;
    struct pos mp = ev_mouse_pos();
    if (chrome_point_occluded(mp) || !rect_contains(area, mp)) return;

    const typeof(editor_st.overlay.coords) *cs = &editor_st.overlay.coords;
    struct render_line_opts copts = {
        .a_fg = cs->cross.color, .width = cs->cross.width, .cap = render_cap_butt,
    };
    render_line(layer_bg, (struct line) { make_pos(mp.x - cs->arm, mp.y), make_pos(mp.x + cs->arm, mp.y) }, copts);
    render_line(layer_bg, (struct line) { make_pos(mp.x, mp.y - cs->arm), make_pos(mp.x, mp.y + cs->arm) }, copts);

    struct map_cell cell = map_grid_pt_to_cell(&m->grid, editor_screen_to_world(mp));
    locus_cleanup(strbuf_free) struct strbuf buf = {0};
    map_grid_fmt_cell(cell, &buf);

    struct dim pd = editor_pill_dim(&cs->pill, strbuf_str(&buf));
    struct pos lp = make_pos(
            locus_bound(mp.x + 12, area.x + 4, locus_max(area.x + 4, area.x + area.w - pd.w - 4)),
            locus_bound(mp.y + 12, area.y + 4, locus_max(area.y + 4, area.y + area.h - pd.h - 4)));
    editor_draw_pill(layer_bg, layer_fg, lp, strbuf_str(&buf), &cs->pill);
}

static void editor_render_highlight(
        const struct map *m, render_layer layer_bg, render_layer layer_fg, struct rect area)
{
    if (!session_highlight_active()) return;
    const struct map_layer *layer = map_active_layer((struct map *) m);
    if (!layer) return;

    const struct editor_pill_style *ps = &editor_st.overlay.highlight.pill;
    locus_cleanup(strbuf_free) struct strbuf lbl = {0};
    strbuf_setf(&lbl, "Active: %.*s", str_fmt(strbuf_str(&layer->name)));
    struct dim pd = editor_pill_dim(ps, strbuf_str(&lbl));
    struct pos lp = make_pos(
            locus_max(area.x + 8, area.x + area.w - pd.w - 8),
            area.y + 8);
    editor_draw_pill(layer_bg, layer_fg, lp, strbuf_str(&lbl), ps);
}

void editor_render_canvas_overlays(
        const struct editor *ed, const struct map *m,
        render_layer layer_bg, render_layer layer_fg, struct rect area)
{
    editor_render_ruler(ed, m, layer_bg, layer_fg, area);
    editor_render_coords(m, layer_bg, layer_fg, area);
    editor_render_highlight(m, layer_bg, layer_fg, area);
}
