/* ui_button.c
   Rémi Attab (remi.attab@gmail.com), 11 Jun 2021
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static const struct ui_button_style *ui_button_style_for(enum ui_btn_variant v)
{
    switch (v)
    {
    case ui_btn_base:    { return &ui_st.button.base; }
    case ui_btn_primary: { return &ui_st.button.primary; }
    case ui_btn_ghost:   { return &ui_st.button.ghost; }
    case ui_btn_danger:  { return &ui_st.button.danger; }
    case ui_btn_toolbar: { return &ui_st.button.toolbar; }
    default:             { assert(false); }
    }
}

static unit ui_button_icon_px(const struct ui_button *btn)
{
    if (!icon_valid(btn->icon)) return 0;
    return btn->icon_px > 0 ? btn->icon_px : btn->s->icon_px;
}

static struct dim ui_button_intrinsic(const struct ui_button *btn)
{
    unit icon_sz = ui_button_icon_px(btn);
    bool has_icon = icon_sz > 0;
    bool has_text = (btn->str.cols > 0) || !ui_str_empty(&btn->str);
    const struct font_spec font = btn->s->idle.font;
    struct dim td = has_text ? ui_str_dim(&btn->str, font) : dim_nil();

    if (has_icon && !has_text) {
        unit sq = locus_max(btn->s->height, icon_sz + btn->s->pad.h * 2);
        return make_dim(sq, sq);
    }

    unit content_w = (has_icon ? icon_sz : 0)
        + ((has_icon && has_text) ? btn->s->gap : 0)
        + td.w;
    unit content_h = locus_max(icon_sz, td.h);

    return make_dim(
            content_w + btn->s->pad.w * 2,
            locus_max(content_h + btn->s->pad.h * 2, btn->s->height));
}

static struct dim ui_button_op_measure(const struct ui_widget *w, struct dim)
{
    return ui_button_intrinsic((const struct ui_button *) w);
}

static void ui_button_op_render(struct ui_widget *w)
{
    ui_button_render((struct ui_button *) w);
}

static void ui_button_op_free(struct ui_widget *w)
{
    ui_button_free((struct ui_button *) w);
}

static const struct ui_widget_ops ui_button_ops = {
    .measure = ui_button_op_measure,
    .render = ui_button_op_render,
    .free = ui_button_op_free,
};


// -----------------------------------------------------------------------------
// button
// -----------------------------------------------------------------------------

struct ui_button ui_button_new(struct ui_button_opts opts)
{
    const struct ui_button_style *s = opts.style
        ? opts.style
        : ui_button_style_for(opts.variant);
    assert(s);

    struct ui_str str = opts.str;
    if (ui_str_empty(&str) && !str.cols && opts.text)
        str = ui_str_c(opts.text);

    struct ui_button btn = {
        .s = s,
        .str = str,
        .icon = opts.icon,
        .icon_active = opts.icon_active,
        .icon_px = opts.icon_px,
        .align = (opts.align != ui_align_start) ? opts.align : s->align,
        .toggle = opts.toggle,
        .checked = opts.toggle && opts.checked,
    };

    struct dim d = ui_button_intrinsic(&btn);
    btn.w = make_ui_widget(d);
    btn.w.tabbable = true;
    btn.w.ops = &ui_button_ops;
    btn.w.id = opts.id;
    btn.w.tooltip = opts.tooltip ? ui_str_c(opts.tooltip) : ui_str_nil();
    return btn;
}

void ui_button_free(struct ui_button *btn)
{
    if (!btn) return;
    ui_widget_free(&btn->w);
    ui_str_free(&btn->str);
    *btn = (struct ui_button) {0};
}

void ui_button_set_checked(struct ui_button *btn, bool checked)
{
    assert(btn);
    btn->checked = btn->toggle && checked;
}

bool ui_button_checked(const struct ui_button *btn)
{
    assert(btn);
    return btn->toggle && btn->checked;
}

bool ui_button_event(struct ui_button *btn)
{
    assert(btn);
    if (!ui_widget_active(btn)) return false;

    bool ret = false;
    ev_foreach_button(ev) {
        if (ev->button != ev_button_left) continue;

        if (ev->state == ev_state_down) {
            if (!ui_widget_hover(btn)) continue;
            btn->w.pressed = true;
            ui_capture_set(&btn->w, ev_button_left);
            ev_consume_button(ev);
        }
        else if (ev->state == ev_state_up && ui_capture_is(&btn->w)) {
            bool hit = ev_mouse_in(btn->w.r);
            ui_capture_release(&btn->w);
            ev_consume_button(ev);
            if (hit) ret = true;
        }
    }

    if (ui_focus_element() == btn) {
        if (ev_key_press(ev_key_return, ev_mods_nil) ||
            ev_key_press(ev_key_space, ev_mods_nil)) {
            ret = true;
        }
    }

    if (ret && btn->toggle) btn->checked = !btn->checked;
    return ret;
}

void ui_button_render(struct ui_button *btn)
{
    assert(btn);
    if (!btn->w.visible) return;
    if (btn->w.w <= 0 || btn->w.h <= 0) return;

    bool active_checked = !btn->w.disabled && btn->toggle && btn->checked;
    const struct ui_button_style *palette = active_checked ? &ui_st.button.active : btn->s;

    bool hover = ui_widget_hover(btn);
    bool down = ui_capture_is(&btn->w) && hover;

    const struct ui_button_state *bs = nullptr;
    if (btn->w.disabled) bs = &btn->s->disabled;
    else if (down)       bs = &palette->pressed;
    else if (hover)      bs = &palette->hover;
    else                 bs = &palette->idle;

    const render_layer layer_bg = render_layer_push(2);
    const render_layer layer_fg = layer_bg + 1;

    if (!rgba_is_nil(bs->bg) || !rgba_is_nil(bs->border)) {
        render_rect(layer_bg, btn->w.r, (struct render_rect_opts) {
            .fill = bs->bg,
            .stroke = bs->border,
            .stroke_width = rgba_is_nil(bs->border) ? 0.0f : 1.0f,
            .radius = btn->s->radius,
        });
    }

    enum icon_id icon = (active_checked && icon_valid(btn->icon_active))
        ? btn->icon_active
        : btn->icon;
    enum icon_style istyle = active_checked ? icon_style_filled : icon_style_outline;
    unit icon_sz = icon_valid(icon) ? (btn->icon_px > 0 ? btn->icon_px : btn->s->icon_px) : 0;
    struct str str = ui_str_str(&btn->str);
    bool has_icon = icon_sz > 0;
    bool has_text = str.len > 0;

    if (has_icon || has_text) {
        unit text_w = has_text ? font_measure(bs->font, str).w : 0;
        unit gap = (has_icon && has_text) ? btn->s->gap : 0;
        unit content_w = icon_sz + gap + text_w;

        unit x = btn->w.x;
        switch (btn->align)
        {
        case ui_align_center:  { x += (btn->w.w - content_w) / 2; break; }
        case ui_align_end:     { x += btn->w.w - btn->s->pad.w - content_w; break; }
        case ui_align_start:
        case ui_align_stretch:
        default:               { x += btn->s->pad.w; break; }
        }
        x = locus_max(x, btn->w.x);

        bool clipped = content_w > btn->w.w || icon_sz > btn->w.h;
        if (clipped) render_clip_push(btn->w.r);

        if (has_icon) {
            unit iy = btn->w.y + (btn->w.h - icon_sz) / 2;
            render_icon(layer_fg, icon, make_rect(x, iy, icon_sz, icon_sz),
                    (struct render_icon_opts) {
                        .style = istyle,
                        .tint = icon_is_color(icon) ? rgba_nil() : bs->fg,
                    });
            x += icon_sz + gap;
        }

        if (has_text) {
            unit line_h = font_metrics(bs->font).line_h;
            unit ty = btn->w.y + (btn->w.h - line_h) / 2;
            render_text(layer_fg, bs->font, make_pos(x, ty), str,
                    (struct render_text_opts) { .fg = bs->fg });
        }

        if (clipped) render_clip_pop();
    }

    ui_widget_render_focus(layer_fg, btn, btn->s->radius);
    render_layer_pop();
}
