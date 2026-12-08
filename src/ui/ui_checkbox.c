/* ui_checkbox.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct dim ui_checkbox_intrinsic(const struct ui_checkbox *cb)
{
    bool has_text = (cb->str.cols > 0) || !ui_str_empty(&cb->str);
    struct dim td = has_text ? ui_str_dim(&cb->str, cb->s->font) : dim_nil();
    unit w = cb->s->box_sz + (has_text ? cb->s->gap + td.w : 0);
    unit h = locus_max(cb->s->height, locus_max(cb->s->box_sz, td.h));
    return make_dim(w, h);
}

static struct dim ui_checkbox_op_measure(const struct ui_widget *w, struct dim)
{
    return ui_checkbox_intrinsic((const struct ui_checkbox *) w);
}

static void ui_checkbox_op_render(struct ui_widget *w)
{
    ui_checkbox_render((struct ui_checkbox *) w);
}

static void ui_checkbox_op_free(struct ui_widget *w)
{
    ui_checkbox_free((struct ui_checkbox *) w);
}

static const struct ui_widget_ops ui_checkbox_ops = {
    .measure = ui_checkbox_op_measure,
    .render = ui_checkbox_op_render,
    .free = ui_checkbox_op_free,
};


// -----------------------------------------------------------------------------
// checkbox
// -----------------------------------------------------------------------------

struct ui_checkbox ui_checkbox_new(struct ui_checkbox_opts opts)
{
    const struct ui_checkbox_style *s = opts.style ? opts.style : &ui_st.checkbox;
    assert(s);

    struct ui_str str = opts.str;
    if (ui_str_empty(&str) && !str.cols && opts.text)
        str = ui_str_c(opts.text);

    struct ui_checkbox cb = {
        .s = s,
        .str = str,
        .checked = opts.checked,
    };

    cb.w = make_ui_widget(ui_checkbox_intrinsic(&cb));
    cb.w.tabbable = true;
    cb.w.ops = &ui_checkbox_ops;
    cb.w.id = opts.id;
    cb.w.tooltip = opts.tooltip ? ui_str_c(opts.tooltip) : ui_str_nil();
    return cb;
}

void ui_checkbox_free(struct ui_checkbox *cb)
{
    if (!cb) return;
    ui_widget_free(&cb->w);
    ui_str_free(&cb->str);
    *cb = (struct ui_checkbox) {0};
}

bool ui_checkbox_checked(const struct ui_checkbox *cb)
{
    assert(cb);
    return cb->checked;
}

void ui_checkbox_set_checked(struct ui_checkbox *cb, bool checked)
{
    assert(cb);
    cb->checked = checked;
}

bool ui_checkbox_event(struct ui_checkbox *cb)
{
    assert(cb);
    if (!ui_widget_activate_event(&cb->w)) return false;
    cb->checked = !cb->checked;
    return true;
}

void ui_checkbox_render(struct ui_checkbox *cb)
{
    assert(cb);
    if (!cb->w.visible || cb->w.w <= 0 || cb->w.h <= 0) return;

    const bool hover = ui_widget_hover(cb);
    struct rgba fg = cb->s->unchecked.fg;
    struct rgba bg = cb->s->unchecked.bg;
    struct rgba border = cb->s->unchecked.border;
    struct rgba check = cb->s->checked.check;

    if (cb->w.disabled) {
        fg = cb->s->disabled.fg;
        bg = cb->s->disabled.bg;
        border = cb->s->disabled.border;
        check = cb->s->disabled.check;
    }
    else if (cb->checked) {
        fg = hover ? cb->s->hover.fg : cb->s->checked.fg;
        bg = cb->s->checked.bg;
        border = hover ? cb->s->hover.border : cb->s->checked.border;
    }
    else if (hover) {
        fg = cb->s->hover.fg;
        border = cb->s->hover.border;
    }

    const render_layer layer_bg = render_layer_push(2);
    const render_layer layer_fg = layer_bg + 1;

    unit by = cb->w.y + (cb->w.h - cb->s->box_sz) / 2;
    struct rect box = make_rect(cb->w.x, by, cb->s->box_sz, cb->s->box_sz);

    render_rect(layer_bg, box, (struct render_rect_opts) {
        .fill = bg,
        .stroke = border,
        .stroke_width = 1.0f,
        .radius = cb->s->radius,
    });

    if (cb->checked) {
        unit inset = cb->s->box_sz > 4 ? 1 : 0;
        struct rect icon_r = make_rect(
                box.x + inset, box.y + inset,
                box.w - inset * 2, box.h - inset * 2);
        render_icon(layer_fg, icon_check, icon_r, (struct render_icon_opts) {
            .style = icon_style_outline,
            .tint = check,
        });
    }

    struct str s = ui_str_str(&cb->str);
    if (s.len) {
        unit tx = box.x + box.w + cb->s->gap;
        unit avail_w = locus_max((cb->w.x + cb->w.w) - tx, (unit) 0);
        if (avail_w > 0) {
            unit line_h = font_metrics(cb->s->font).line_h;
            unit ty = cb->w.y + (cb->w.h - line_h) / 2;
            unit text_w = font_measure(cb->s->font, s).w;
            bool clipped = text_w > avail_w;
            if (clipped) render_clip_push(make_rect(tx, cb->w.y, avail_w, cb->w.h));
            render_text(layer_fg, cb->s->font, make_pos(tx, ty), s,
                    (struct render_text_opts) { .fg = fg });
            if (clipped) render_clip_pop();
        }
    }

    ui_widget_render_focus(layer_fg, cb, cb->s->radius);
    render_layer_pop();
}
