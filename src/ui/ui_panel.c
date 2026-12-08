/* ui_panel.c
   Rémi Attab (remi.attab@gmail.com), 11 Jun 2021
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// style
// -----------------------------------------------------------------------------

void ui_panel_style_default(struct ui_style *s)
{
    s->panel.docked = (struct ui_panel_style) {
        .pad = s->pad.panel,
        .bar_h = s->metric.bar_h,
        .radius = 0.0f,
        .bg = s->rgba.bg.panel,
        .border = s->rgba.border.base,
        .head = {
            .font = s->font.header,
            .fg = s->rgba.fg.muted,
            .bg = s->rgba.bg.header,
            .border = s->rgba.border.subtle,
        },
        .focused = {
            .font = s->font.header,
            .fg = s->rgba.fg.base,
            .bg = s->rgba.bg.header,
            .border = s->rgba.border.base,
        },
    };

    s->panel.framed = s->panel.docked;
    s->panel.framed.radius = s->radius.panel;
    s->panel.framed.border = s->rgba.border.strong;

    s->panel.menu = (struct ui_panel_style) {
        .pad = make_dim(s->gap.md, s->gap.sm),
        .bar_h = 0,
        .radius = 0.0f,
        .bg = s->rgba.bg.header,
        .border = s->rgba.border.base,
    };
}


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
        .closable = (kind != ui_panel_menu),
    };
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
    ui_capture_release(&panel->w);
    ui_focus_panel_unregister(panel);
    ui_layout_free_widgets(&panel->layout);
    ui_layout_tree_free(&panel->layout);
    ui_str_free(&panel->title);
    mem_free(panel);
}

void ui_panel_resize(struct ui_panel *panel, struct dim dim)
{
    assert(panel);
    if (dim.w != ui_layout_inf)
        panel->w.size.w = panel->w.w = dim.w;
    if (dim.h != ui_layout_inf)
        panel->w.size.h = panel->w.h = dim.h;
    ui_layout_tree_dirty(&panel->layout);
}

void ui_panel_set_title(struct ui_panel *panel, struct ui_str title)
{
    assert(panel);
    ui_str_free(&panel->title);
    panel->title = title;
}

void ui_panel_focus(struct ui_panel *panel)
{
    assert(panel);
    if (panel->kind != ui_panel_menu && panel->w.visible)
        ui_focus_panel_acquire(panel);
}

void ui_panel_show(struct ui_panel *panel)
{
    assert(panel);
    panel->w.visible = true;
    ui_layout_tree_dirty(&panel->layout);
    if (panel->kind != ui_panel_menu) ui_focus_panel_acquire(panel);
}

void ui_panel_hide(struct ui_panel *panel)
{
    assert(panel);
    panel->w.visible = false;
    panel->close.pressed = false;
    ui_capture_release_panel(panel);
    ui_focus_panel_release(panel);
}

struct ui_layout_tree *ui_panel_layout(struct ui_panel *panel)
{
    assert(panel);
    return &panel->layout;
}

struct rect ui_panel_content_rect(const struct ui_panel *panel)
{
    assert(panel);
    return panel->content;
}

struct rect ui_panel_close_rect(const struct ui_panel *panel)
{
    assert(panel);
    return panel->close.r;
}


// -----------------------------------------------------------------------------
// event
// -----------------------------------------------------------------------------

static struct rect ui_panel_title_rect(const struct ui_panel *panel)
{
    if (panel->kind == ui_panel_menu) return rect_nil();
    unit bar_h = locus_min(panel->s->bar_h, panel->w.h);
    return make_rect(panel->w.x, panel->w.y, panel->w.w, locus_max(bar_h, (unit) 0));
}

static bool ui_panel_close_hover(const struct ui_panel *panel)
{
    if (!panel->closable || panel->kind == ui_panel_menu) return false;
    if (ui_overlay_blocks_panel(panel)) return false;
    if (ui_capture_any() && !ui_capture_is(&panel->w)) return false;
    return ev_mouse_in(panel->close.r);
}

static enum ui_panel_ev ui_panel_handle_buttons(struct ui_panel *panel)
{
    enum ui_panel_ev ret = ui_panel_ev_nil;
    struct rect title_r = ui_panel_title_rect(panel);
    if (panel->close.pressed && !ui_capture_is(&panel->w))
        panel->close.pressed = false;

    ev_foreach_button(ev) {
        if (ev->button != ev_button_left) continue;

        if (ev->state == ev_state_down) {
            if (panel->closable && ui_panel_close_hover(panel)) {
                panel->close.pressed = true;
                ui_capture_set(&panel->w, ev_button_left);
                ui_focus_panel_acquire(panel);
                ev_consume_button(ev);
                continue;
            }

            if (panel->kind != ui_panel_menu && ev_mouse_in(title_r))
                ev_consume_button(ev);

            if (ev_mouse_in(panel->w.r)) {
                if (panel->kind != ui_panel_menu) ui_focus_panel_acquire(panel);
            }
            else if (!ui_capture_any())
                ui_focus_panel_release(panel);
        }
        else if (ev->state == ev_state_up && ui_capture_is(&panel->w)) {
            bool hit = panel->close.pressed && ev_mouse_in(panel->close.r);
            panel->close.pressed = false;
            ui_capture_release(&panel->w);
            ev_consume_button(ev);
            if (hit) {
                ret = ui_panel_ev_close;
                ui_panel_hide(panel);
                break;
            }
        }
    }

    return ret;
}

enum ui_panel_ev ui_panel_event(struct ui_panel *panel)
{
    assert(panel);
    if (!panel->w.visible || ui_overlay_blocks_panel(panel))
        return ui_panel_ev_skip;

    enum ui_panel_ev ret = ui_panel_handle_buttons(panel);
    if (ret != ui_panel_ev_nil || !panel->w.visible) return ret;

    if (panel->kind != ui_panel_menu && ui_focus_panel() == panel) {
        ev_foreach_key(ev) {
            if (ev->state != ev_state_down || ev->c != ev_key_tab) continue;
            if (!ev_mods_allows(ev->mods, ev_mods_shift | ev_mods_caps_lock)) continue;

            if (ui_focus_cycle(panel, ev_mods_has(ev->mods, ev_mods_shift)))
                ev_consume_key(ev);
        }
    }

    ui_layout_hover_tooltip(&panel->layout);
    return ret;
}

void ui_panel_event_consume(struct ui_panel *panel)
{
    assert(panel);
    if (!panel->w.visible || ui_overlay_blocks_panel(panel)) return;

    if (ui_focus_panel() == panel) {
        ev_consume_all_keys();
        ev_foreach_text(ev)
            ev_consume_text(ev);
    }

    if (ev_mouse_in(panel->w.r)) {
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
    unit top = area.y;

    if (panel->kind != ui_panel_menu) {
        struct rect title_r = ui_panel_title_rect(panel);
        top = title_r.y + title_r.h;

        if (panel->closable && title_r.h > 0 && title_r.w > 0) {
            unit btn_sz = locus_max(title_r.h - 6, (unit) 16);
            btn_sz = locus_min(btn_sz, title_r.w);
            panel->close.r = make_rect(
                    title_r.x + title_r.w - btn_sz - 4,
                    title_r.y + (title_r.h - btn_sz) / 2,
                    btn_sz, btn_sz);
        }
        else panel->close.r = rect_nil();
    }
    else panel->close.r = rect_nil();

    unit cx = area.x + panel->s->pad.w;
    unit cy = top + panel->s->pad.h;
    unit cw = locus_max(area.w - panel->s->pad.w * 2, (unit) 0);
    unit ch = locus_max((area.y + area.h) - top - panel->s->pad.h * 2, (unit) 0);
    panel->content = make_rect(cx, cy, cw, ch);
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
        unit line_h = font_metrics(font).line_h;
        struct pos text_pos = make_pos(
                title_r.x + panel->s->pad.w,
                title_r.y + locus_max((title_r.h - line_h) / 2, (unit) 0));
        render_text(layer_fg, font, text_pos, s, (struct render_text_opts) { .fg = bar_fg });
    }

    if (!panel->closable || rect_is_nil(panel->close.r)) return;

    if (panel->close.pressed && !ui_capture_is(&panel->w))
        panel->close.pressed = false;

    bool hover = ui_panel_close_hover(panel);
    bool down = panel->close.pressed && ui_capture_is(&panel->w) && hover;
    if (down || hover) {
        render_rect(layer_bg, panel->close.r, (struct render_rect_opts) {
            .fill = down ? ui_st.rgba.bg.ctrl_pressed : ui_st.rgba.bg.ctrl_hover,
            .radius = ui_st.radius.ctrl,
        });
    }

    unit icon_sz = locus_min(ui_st.metric.icon_sm, locus_min(panel->close.r.w, panel->close.r.h));
    struct rect icon_r = make_rect(
            panel->close.r.x + (panel->close.r.w - icon_sz) / 2,
            panel->close.r.y + (panel->close.r.h - icon_sz) / 2,
            icon_sz, icon_sz);
    render_icon(layer_fg, icon_close, icon_r, (struct render_icon_opts) {
        .style = icon_style_outline,
        .tint = hover ? ui_st.rgba.fg.strong : bar_fg,
    });
}

void ui_panel_solve(struct ui_panel *panel, struct rect area)
{
    assert(panel);
    if (!panel->w.visible) {
        panel->content = rect_nil();
        return;
    }
    ui_panel_compute_rects(panel, area);
    ui_layout_solve(&panel->layout, panel->content);
}

void ui_panel_render(struct ui_panel *panel, struct rect area)
{
    assert(panel);
    if (!panel->w.visible) {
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
    render_layer_pop();

    render_layer_pop();
}
