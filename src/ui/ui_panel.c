/* ui_panel.c
   Rémi Attab (remi.attab@gmail.com), 11 Jun 2021
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// panel event stack
// -----------------------------------------------------------------------------

constexpr size_t ui_panel_event_cap = 8;

static struct
{
    struct ui_panel *stack[ui_panel_event_cap];
    size_t len;
} ui_panel_ev_stack = {0};

static void ui_panel_ev_reset(void)
{
    ui_panel_ev_stack = (typeof(ui_panel_ev_stack)) {0};
}

void ui_panel_event_push(struct ui_panel *panel)
{
    assert(ui_panel_ev_stack.len < ui_panel_event_cap);
    ui_panel_ev_stack.stack[ui_panel_ev_stack.len++] = panel;
}

void ui_panel_event_pop(struct ui_panel *panel)
{
    assert(ui_panel_ev_stack.len > 0);
    assert(ui_panel_ev_stack.stack[ui_panel_ev_stack.len - 1] == panel);
    ui_panel_ev_stack.stack[--ui_panel_ev_stack.len] = nullptr;
}

static struct ui_panel *ui_panel_event_current(void)
{
    return ui_panel_ev_stack.len
        ? ui_panel_ev_stack.stack[ui_panel_ev_stack.len - 1]
        : nullptr;
}

static void ui_menu_close_for_panel(struct ui_panel *);


// -----------------------------------------------------------------------------
// panel
// -----------------------------------------------------------------------------

static struct ui_panel *ui_panel_alloc_base(
        struct dim dim, enum ui_panel_kind kind, const struct ui_panel_style *s)
{
    struct ui_panel *panel = mem_alloc_t(panel);
    *panel = (struct ui_panel) {
        .w = make_ui_widget(dim),
        .s = s,
        .kind = kind,
        .visible = true,
        .closable = (kind != ui_panel_menu),
        .movable = (kind == ui_panel_framed),
    };
    panel->w.panel = panel;
    ui_layout_tree_init(&panel->layout, panel);
    ui_focus_panel_register(panel);
    return panel;
}

struct ui_panel *ui_panel_alloc_menu(struct dim dim)
{
    return ui_panel_alloc_base(dim, ui_panel_menu, &ui_st.panel.menu);
}

struct ui_panel *ui_panel_alloc_title(struct dim dim, const char *title)
{
    struct ui_panel *panel = ui_panel_alloc_base(dim, ui_panel_title, &ui_st.panel.docked);
    panel->title = ui_str_c(title);
    return panel;
}

struct ui_panel *ui_panel_alloc_framed(struct dim dim, const char *title)
{
    struct ui_panel *panel = ui_panel_alloc_base(dim, ui_panel_framed, &ui_st.panel.framed);
    panel->title = ui_str_c(title);
    return panel;
}

void ui_panel_free(struct ui_panel *panel)
{
    if (!panel) return;
    panel->visible = false;
    ui_tooltip_unset();
    ui_menu_close_for_panel(panel);
    ui_color_close_for_panel(panel);
    ui_layout_free_widgets(&panel->layout);
    ui_capture_release_panel(panel);
    ui_capture_release(&panel->w);
    ui_focus_panel_unregister(panel);
    ui_layout_tree_free(&panel->layout);
    ui_str_free(&panel->title);
    mem_free(panel);
}

void ui_panel_resize(struct ui_panel *panel, struct dim dim)
{
    assert(panel);
    if (dim.w > 0) panel->w.size.w = panel->w.w = dim.w;
    if (dim.h > 0) panel->w.size.h = panel->w.h = dim.h;
    ui_layout_tree_dirty(&panel->layout);
}

void ui_panel_set_resizable(struct ui_panel *panel, struct ui_panel_resize_opts opts)
{
    assert(panel);
    panel->resize.edges = opts.edges & ui_panel_edge_all;
    panel->resize.min = opts.min;
    panel->resize.max = opts.max;
    if (!panel->resize.edges) {
        if (panel->drag.mode == ui_panel_drag_resize && ui_capture_is(&panel->w))
            ui_capture_release(&panel->w);
        if (panel->drag.mode == ui_panel_drag_resize)
            panel->drag.mode = ui_panel_drag_none;
        panel->resize.active = ui_panel_edge_none;
    }
}

void ui_panel_set_title(struct ui_panel *panel, struct ui_str title)
{
    assert(panel);
    ui_str_free(&panel->title);
    panel->title = title;
}

void ui_panel_set_scope(struct ui_panel *panel, ui_scope_t scope)
{
    assert(panel);
    if (scope != ui_scope_nil) {
        const struct ui_scope_info *sp = ui_scope_info(scope);
        assert(sp && sp->kind == ui_scope_kind_panel);
    }
    panel->scope = scope;
}

void ui_panel_focus(struct ui_panel *panel)
{
    assert(panel);
    if (panel->kind != ui_panel_menu && panel->visible && !ui_overlay_blocks_panel(panel))
        ui_focus_panel_acquire(panel);
}

void ui_panel_show(struct ui_panel *panel)
{
    assert(panel);
    panel->visible = true;
    ui_layout_tree_dirty(&panel->layout);
    if (panel->kind != ui_panel_menu && !ui_overlay_blocks_panel(panel))
        ui_focus_panel_acquire(panel);
}

void ui_panel_hide(struct ui_panel *panel)
{
    assert(panel);
    panel->visible = false;
    panel->drag.mode = ui_panel_drag_none;
    panel->resize.active = ui_panel_edge_none;
    ui_tooltip_unset();
    ui_menu_close_for_panel(panel);
    ui_color_close_for_panel(panel);
    ui_layout_deactivate(&panel->layout);
    ui_capture_release_panel(panel);
    ui_focus_panel_release(panel);
}

struct ui_layout_tree *ui_panel_layout(struct ui_panel *panel)
{
    assert(panel);
    return &panel->layout;
}

static struct rect ui_panel_title_rect_for(const struct ui_panel *panel, struct rect area)
{
    if (panel->kind == ui_panel_menu) return rect_nil();
    unit bar_h = locus_min(panel->s->bar_h, area.h);
    return make_rect(area.x, area.y, area.w, locus_max(bar_h, (unit) 0));
}

struct rect ui_panel_content_rect(const struct ui_panel *panel, struct rect area)
{
    assert(panel);
    unit top = area.y;
    if (panel->kind != ui_panel_menu) {
        struct rect title_r = ui_panel_title_rect_for(panel, area);
        top = title_r.y + title_r.h;
    }
    struct rect body = make_rect(
            area.x, top, area.w, locus_max((area.y + area.h) - top, (unit) 0));
    return ui_rect_inset(body, panel->s->pad);
}

struct rect ui_panel_close_rect(const struct ui_panel *panel)
{
    assert(panel);
    return panel->close;
}

struct rect ui_panel_elem(const struct ui_panel *panel, struct str id)
{
    assert(panel);
    if (!panel->visible) return rect_nil();

    struct rect r = ui_layout_elem_rect(&panel->layout, id);
    if (!rect_is_nil(r)) return r;

    if (str_eq(id, str_lit("menu")) && ui_menu_owner_panel() == panel)
        return ui_menu_rect(0);
    if (str_empty(id) || str_eq(id, str_lit("panel")) ||
        (panel->w.id && str_eq(id, make_str_cstr(panel->w.id)))) {
        return panel->w.r;
    }
    if (str_eq(id, str_lit("close")))
        return ui_panel_close_rect(panel);
    return rect_nil();
}

void ui_panel_list_ids(const struct ui_panel *panel, ui_id_arr *out)
{
    assert(panel && out);
    if (!panel->visible) return;
    if (panel->w.id && panel->w.r.w > 0 && panel->w.r.h > 0)
        arr_push(out, panel->w.id);
    ui_layout_list_ids(&panel->layout, out);
    if (ui_menu_owner_panel() == panel) {
        struct rect mr = ui_menu_rect(0);
        if (mr.w > 0 && mr.h > 0) arr_push(out, "menu");
    }
}


// -----------------------------------------------------------------------------
// event
// -----------------------------------------------------------------------------

static struct rect ui_panel_title_rect(const struct ui_panel *panel)
{
    return ui_panel_title_rect_for(panel, panel->w.r);
}

static bool ui_panel_close_hover(const struct ui_panel *panel)
{
    if (!panel->closable || panel->kind == ui_panel_menu) return false;
    if (ui_overlay_blocks_panel(panel)) return false;
    if (ui_capture_any() && !ui_capture_is(&panel->w)) return false;
    return ev_mouse_in(panel->close);
}

static enum ui_panel_edge ui_panel_hit_edges(const struct ui_panel *panel, struct pos m)
{
    if (!panel->resize.edges || !panel->visible) return ui_panel_edge_none;
    if (panel->w.w <= 0 || panel->w.h <= 0) return ui_panel_edge_none;
    if (ui_overlay_blocks_panel(panel)) return ui_panel_edge_none;
    if (ui_capture_any() && !ui_capture_is(&panel->w)) return ui_panel_edge_none;
    if (ui_panel_close_hover(panel)) return ui_panel_edge_none;

    struct rect r = panel->w.r;
    unit half = locus_max(panel->s->resize.hit_w / 2, (unit) 3);
    if (m.x < r.x - half || m.x >= r.x + r.w + half) return ui_panel_edge_none;
    if (m.y < r.y - half || m.y >= r.y + r.h + half) return ui_panel_edge_none;

    enum ui_panel_edge hit = ui_panel_edge_none;
    bool on_l = (panel->resize.edges & ui_panel_edge_left) && (m.x < r.x + half);
    bool on_r = (panel->resize.edges & ui_panel_edge_right) && (m.x >= r.x + r.w - half);
    if (on_l && on_r)
        hit |= (m.x - r.x <= (r.x + r.w) - m.x) ? ui_panel_edge_left : ui_panel_edge_right;
    else if (on_l) hit |= ui_panel_edge_left;
    else if (on_r) hit |= ui_panel_edge_right;

    bool on_t = (panel->resize.edges & ui_panel_edge_top) && (m.y < r.y + half);
    bool on_b = (panel->resize.edges & ui_panel_edge_bottom) && (m.y >= r.y + r.h - half);
    if (on_t && on_b)
        hit |= (m.y - r.y <= (r.y + r.h) - m.y) ? ui_panel_edge_top : ui_panel_edge_bottom;
    else if (on_t) hit |= ui_panel_edge_top;
    else if (on_b) hit |= ui_panel_edge_bottom;

    return hit;
}

static unit ui_panel_clamp_axis(unit base, unit delta, unit min_v, unit max_v)
{
    unit sum = 0;
    if (ckd_add(&sum, base, delta))
        sum = delta >= 0 ? INT32_MAX : 0;
    if (min_v > 0 && sum < min_v) sum = min_v;
    if (max_v > 0 && max_v >= min_v && sum > max_v) sum = max_v;
    return locus_max(sum, (unit) 1);
}

constexpr unit ui_panel_keep_w = 64;
constexpr unit ui_panel_default_min_w = 120;
constexpr unit ui_panel_default_min_body_h = 40;
constexpr unit ui_panel_default_min_h = 60;

static struct rect ui_panel_clamp_pos(const struct ui_panel *panel, struct rect r)
{
    struct rect area = engine_area();
    unit title_h = locus_max(locus_min(panel->s->bar_h, r.h), (unit) 1);

    unit keep = locus_min(r.w, ui_panel_keep_w);
    unit min_x = area.x + keep - r.w;
    unit max_x = area.x + area.w - keep;
    r.x = (min_x <= max_x) ? locus_bound(r.x, min_x, max_x) : area.x;

    unit min_y = area.y;
    unit max_y = area.y + locus_max(area.h - title_h, (unit) 0);
    r.y = locus_bound(r.y, min_y, max_y);
    return r;
}

static void ui_panel_update_move(struct ui_panel *panel)
{
    if (panel->drag.mode != ui_panel_drag_move || !ui_capture_is(&panel->w)) return;

    struct pos m = ev_mouse_pos();
    unit dx = m.x - panel->drag.start_mouse.x;
    unit dy = m.y - panel->drag.start_mouse.y;

    struct rect next = panel->drag.start_rect;
    unit nx = 0, ny = 0;
    next.x = ckd_add(&nx, next.x, dx) ? (dx >= 0 ? INT32_MAX : INT32_MIN) : nx;
    next.y = ckd_add(&ny, next.y, dy) ? (dy >= 0 ? INT32_MAX : INT32_MIN) : ny;
    next = ui_panel_clamp_pos(panel, next);

    if (next.x != panel->w.x || next.y != panel->w.y) {
        panel->w.x = next.x;
        panel->w.y = next.y;
        ui_layout_tree_dirty(&panel->layout);
    }
}

static bool ui_panel_resize_axis(
        bool on_near, bool on_far, bool clamp_area,
        unit start_pos, unit start_len, unit delta,
        unit area_pos, unit area_len, unit min_v, unit max_v,
        unit *cur_pos, unit cur_size, unit *out_len)
{
    if (!on_near && !on_far) return false;

    if (clamp_area) {
        unit avail = on_near
            ? locus_max((start_pos + start_len) - area_pos, min_v)
            : locus_max((area_pos + area_len) - start_pos, min_v);
        max_v = max_v > 0 ? locus_min(max_v, avail) : avail;
    }

    unit next = ui_panel_clamp_axis(start_len, on_far ? delta : -delta, min_v, max_v);
    *out_len = next;

    bool changed = (next != cur_size);
    if (on_near) {
        unit npos = start_pos + (start_len - next);
        if (npos != *cur_pos) { *cur_pos = npos; changed = true; }
    }
    return changed;
}

static void ui_panel_update_resize(struct ui_panel *panel)
{
    if (panel->drag.mode != ui_panel_drag_resize || !ui_capture_is(&panel->w)) return;

    struct pos m = ev_mouse_pos();
    unit dx = m.x - panel->drag.start_mouse.x;
    unit dy = m.y - panel->drag.start_mouse.y;

    unit min_w = panel->resize.min.w > 0 ? panel->resize.min.w : ui_panel_default_min_w;
    unit min_h = panel->resize.min.h > 0
        ? panel->resize.min.h
        : locus_max(panel->s->bar_h + ui_panel_default_min_body_h, ui_panel_default_min_h);

    struct rect sr = panel->drag.start_rect;
    struct rect area = engine_area();
    struct dim next = dim_nil();

    bool changed = false;
    changed |= ui_panel_resize_axis(
            (panel->resize.active & ui_panel_edge_left) != 0,
            (panel->resize.active & ui_panel_edge_right) != 0,
            true, sr.x, sr.w, dx, area.x, area.w,
            min_w, panel->resize.max.w, &panel->w.x, panel->w.size.w, &next.w);
    changed |= ui_panel_resize_axis(
            (panel->resize.active & ui_panel_edge_top) != 0,
            (panel->resize.active & ui_panel_edge_bottom) != 0,
            true, sr.y, sr.h, dy, area.y, area.h,
            min_h, panel->resize.max.h, &panel->w.y, panel->w.size.h, &next.h);

    if (changed) ui_panel_resize(panel, next);
}

static void ui_panel_start_drag(struct ui_panel *panel, enum ui_panel_drag mode)
{
    panel->drag.mode = mode;
    panel->drag.start_mouse = ev_mouse_pos();
    panel->drag.start_rect = panel->w.r;
    ui_capture_set(&panel->w, ev_button_left);
}

static void ui_panel_press(
        struct ui_panel *panel, const struct ev_button *ev, struct rect title_r)
{
    if (ui_panel_close_hover(panel)) {
        ui_panel_start_drag(panel, ui_panel_drag_close);
        ui_focus_panel_acquire(panel);
        ev_consume_button(ev);
        return;
    }

    enum ui_panel_edge hit = ui_panel_hit_edges(panel, ev_mouse_pos());
    if (hit != ui_panel_edge_none) {
        ui_panel_start_drag(panel, ui_panel_drag_resize);
        panel->resize.active = hit;
        if (panel->kind != ui_panel_menu) ui_focus_panel_acquire(panel);
        ev_consume_button(ev);
        return;
    }

    if (panel->kind != ui_panel_menu && ev_mouse_in(title_r)) {
        if (panel->movable) ui_panel_start_drag(panel, ui_panel_drag_move);
        ui_focus_panel_acquire(panel);
        ev_consume_button(ev);
        return;
    }

    if (ev_mouse_in(panel->w.r)) {
        if (panel->kind != ui_panel_menu) ui_focus_panel_acquire(panel);
    }
    else if (!ui_capture_any()) {
        ui_focus_panel_release(panel);
    }
}

static bool ui_panel_handle_buttons(struct ui_panel *panel)
{
    bool closed = false;
    struct rect title_r = ui_panel_title_rect(panel);

    if (!ui_capture_is(&panel->w)) {
        panel->drag.mode = ui_panel_drag_none;
        panel->resize.active = ui_panel_edge_none;
    }

    ev_foreach_button(ev) {
        if (ev->button != ev_button_left) continue;

        if (ev->state == ev_state_down) {
            ui_panel_press(panel, ev, title_r);
        }
        else if (ev->state == ev_state_up && ui_capture_is(&panel->w)) {
            enum ui_panel_drag mode = panel->drag.mode;
            panel->drag.mode = ui_panel_drag_none;
            panel->resize.active = ui_panel_edge_none;
            ui_capture_release(&panel->w);
            ev_consume_button(ev);

            if (mode == ui_panel_drag_close && ev_mouse_in(panel->close)) {
                closed = true;
                ui_panel_hide(panel);
                break;
            }
        }
    }

    if (panel->drag.mode == ui_panel_drag_move)
        ui_panel_update_move(panel);
    else if (panel->drag.mode == ui_panel_drag_resize)
        ui_panel_update_resize(panel);

    return closed;
}

enum ui_panel_ev ui_panel_event(struct ui_panel *panel)
{
    assert(panel);
    if (!panel->visible || ui_overlay_blocks_panel(panel))
        return ui_panel_ev_skip;

    if (ui_panel_handle_buttons(panel)) return ui_panel_ev_close;

    if (panel->kind != ui_panel_menu && ui_focus_panel() == panel) {
        ev_foreach_key(ev) {
            if (ev->state != ev_state_down || ev->c != ev_key_tab) continue;
            if (!ev_mods_allows(ev->mods, ev_mods_shift | ev_mods_caps_lock)) continue;

            if (ui_focus_cycle(panel, ev_mods_has(ev->mods, ev_mods_shift)))
                ev_consume_key(ev);
        }
    }

    ui_layout_event(&panel->layout);
    ui_layout_hover_tooltip(&panel->layout);
    return ui_panel_ev_nil;
}

void ui_panel_event_consume(struct ui_panel *panel)
{
    assert(panel);
    if (!panel->visible || ui_overlay_blocks_panel(panel)) return;

    ui_layout_scroll_event(&panel->layout);

    if (ui_focus_panel() == panel) {
        ev_consume_all_keys();
        ev_consume_all_text();
    }

    if (panel->drag.mode != ui_panel_drag_none || ev_mouse_in(panel->w.r)) {
        ev_consume_all_buttons();
        ev_consume_all_scroll();
    }
}


// -----------------------------------------------------------------------------
// render
// -----------------------------------------------------------------------------

static void ui_panel_compute_rects(struct ui_panel *panel, struct rect area)
{
    panel->w.r = area;
    panel->close = rect_nil();

    if (panel->kind != ui_panel_menu) {
        struct rect title_r = ui_panel_title_rect_for(panel, area);
        if (panel->closable && title_r.h > 0 && title_r.w > 0) {
            unit max_sz = locus_min(title_r.h, locus_max(title_r.w - 4, (unit) 0));
            unit btn_sz = locus_min(locus_max(title_r.h - 6, (unit) 16), max_sz);
            if (btn_sz > 0) {
                panel->close = make_rect(
                        title_r.x + title_r.w - btn_sz - 4,
                        title_r.y + (title_r.h - btn_sz) / 2,
                        btn_sz, btn_sz);
            }
        }
    }

    panel->content = ui_panel_content_rect(panel, area);
}

static void ui_panel_render_titlebar(
        struct ui_panel *panel, render_layer layer_bg, render_layer layer_fg, bool focused)
{
    struct rect title_r = ui_panel_title_rect(panel);
    if (title_r.h <= 0) return;

    struct rgba bar_bg = focused ? panel->s->focused.bg : panel->s->head.bg;
    struct rgba bar_fg = focused ? panel->s->focused.fg : panel->s->head.fg;
    struct rgba bar_border = focused ? panel->s->focused.border : panel->s->head.border;
    struct font_spec font = focused ? panel->s->focused.font : panel->s->head.font;

    render_rect(layer_bg, title_r, (struct render_rect_opts) {
        .fill = bar_bg,
        .radius = panel->s->radius,
    });
    if (panel->s->radius > 0.0f && title_r.h > (unit) panel->s->radius) {
        unit cap_h = locus_min((unit) ceilf(panel->s->radius), title_r.h);
        render_rect(layer_bg,
                make_rect(title_r.x, title_r.y + title_r.h - cap_h, title_r.w, cap_h),
                (struct render_rect_opts) { .fill = bar_bg });
    }
    render_rect(layer_fg, make_rect(title_r.x, title_r.y + title_r.h - 1, title_r.w, 1),
            (struct render_rect_opts) { .fill = bar_border });

    struct str s = ui_str_str(&panel->title);
    if (s.len) {
        unit right = (!rect_is_nil(panel->close))
            ? panel->close.x - ui_gap_sm
            : title_r.x + title_r.w - panel->s->pad.w;
        unit tx = title_r.x + panel->s->pad.w;
        if (right > tx) {
            ui_widget_render_text_clipped(
                    layer_fg, font, make_rect(tx, title_r.y, right - tx, title_r.h), s, bar_fg);
        }
    }

    if (!panel->closable || rect_is_nil(panel->close)) return;

    bool hover = ui_panel_close_hover(panel);
    bool down = ui_capture_is(&panel->w) && panel->drag.mode == ui_panel_drag_close && hover;
    if (down || hover) {
        render_rect(layer_bg, panel->close, (struct render_rect_opts) {
            .fill = down ? ui_st.bg.ctrl_pressed : ui_st.bg.ctrl_hover,
            .radius = ui_radius_ctrl,
        });
    }

    unit icon_sz = locus_min(ui_icon_sm, locus_min(panel->close.w, panel->close.h));
    ui_widget_render_icon(
            layer_fg, icon_close, icon_style_outline, panel->close,
            panel->close.x + (panel->close.w - icon_sz) / 2,
            icon_sz, hover ? ui_st.fg.strong : bar_fg);
}

void ui_panel_solve(struct ui_panel *panel, struct rect area)
{
    assert(panel);
    if (!panel->visible) {
        panel->content = rect_nil();
        return;
    }
    ui_panel_compute_rects(panel, area);
    ui_layout_solve(&panel->layout, panel->content);
}

static void ui_panel_render_resize(const struct ui_panel *panel, render_layer layer)
{
    if (!panel->resize.edges) return;

    bool dragging = (panel->drag.mode == ui_panel_drag_resize) && ui_capture_is(&panel->w);
    enum ui_panel_edge edges = dragging
        ? panel->resize.active
        : (panel->drag.mode == ui_panel_drag_none ? ui_panel_hit_edges(panel, ev_mouse_pos()) : ui_panel_edge_none);
    if (!edges) return;

    bool horiz = (edges & (ui_panel_edge_left | ui_panel_edge_right)) != 0;
    engine_set_cursor(horiz ? engine_cursor_hresize : engine_cursor_vresize);

    struct rgba col = dragging ? panel->s->resize.drag : panel->s->resize.hover;
    unit vis = locus_max(panel->s->resize.vis_w, (unit) 1);
    struct rect r = panel->w.r;

    if (edges & ui_panel_edge_left)
        render_rect(layer, make_rect(r.x, r.y, vis, r.h), (struct render_rect_opts) { .fill = col });
    if (edges & ui_panel_edge_right)
        render_rect(layer, make_rect(r.x + r.w - vis, r.y, vis, r.h), (struct render_rect_opts) { .fill = col });
    if (edges & ui_panel_edge_top)
        render_rect(layer, make_rect(r.x, r.y, r.w, vis), (struct render_rect_opts) { .fill = col });
    if (edges & ui_panel_edge_bottom)
        render_rect(layer, make_rect(r.x, r.y + r.h - vis, r.w, vis), (struct render_rect_opts) { .fill = col });
}

void ui_panel_render(struct ui_panel *panel, struct rect area)
{
    assert(panel);
    if (!panel->visible) {
        panel->content = rect_nil();
        return;
    }

    ui_panel_compute_rects(panel, area);
    bool focused = (panel->kind != ui_panel_menu) && (ui_focus_panel() == panel);

    const render_layer layer_bg = render_layer_push(2);
    const render_layer layer_fg = layer_bg + 1;

    render_rect(layer_bg, panel->w.r, (struct render_rect_opts) {
        .fill = panel->s->bg,
        .radius = panel->s->radius,
    });

    if (panel->kind != ui_panel_menu)
        ui_panel_render_titlebar(panel, layer_bg, layer_fg, focused);

    ui_layout_render(&panel->layout, panel->content);

    render_layer layer_border = render_layer_push_max();
    render_rect(layer_border, panel->w.r, (struct render_rect_opts) {
        .stroke = panel->s->border,
        .stroke_width = 1.0f,
        .radius = panel->s->radius,
    });
    ui_panel_render_resize(panel, layer_border);
    render_layer_pop();

    render_layer_pop();
}
