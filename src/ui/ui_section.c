/* ui_section.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct dim ui_section_intrinsic(const struct ui_section *sec)
{
    bool has_text = (sec->str.cols > 0) || !ui_str_empty(&sec->str);
    struct dim td = has_text ? ui_str_dim(&sec->str, sec->s->font) : dim_nil();
    unit icon_sz = sec->s->icon_px;
    unit content_w = icon_sz + (has_text ? sec->s->gap + td.w : 0);
    unit content_h = locus_max(icon_sz, td.h);

    return make_dim(
            content_w + sec->s->pad.w * 2,
            locus_max(content_h + sec->s->pad.h * 2, sec->s->height));
}

static struct dim ui_section_op_measure(const struct ui_widget *w, struct dim)
{
    return ui_section_intrinsic((const struct ui_section *) w);
}

static void ui_section_op_render(struct ui_widget *w)
{
    ui_section_render((struct ui_section *) w);
}

static void ui_section_op_free(struct ui_widget *w)
{
    ui_section_free((struct ui_section *) w);
}

static const struct ui_widget_ops ui_section_ops = {
    .measure = ui_section_op_measure,
    .render = ui_section_op_render,
    .free = ui_section_op_free,
};


// -----------------------------------------------------------------------------
// section
// -----------------------------------------------------------------------------

struct ui_section ui_section_new(struct ui_section_opts opts)
{
    const struct ui_section_style *s = opts.style ? opts.style : &ui_st.section;
    assert(s);

    struct ui_str str = opts.str;
    if (ui_str_empty(&str) && !str.cols && opts.text)
        str = ui_str_c(opts.text);

    struct ui_section sec = {
        .s = s,
        .str = str,
        .open = opts.open,
        .content = ui_block_nil,
    };

    sec.w = make_ui_widget(ui_section_intrinsic(&sec));
    sec.w.tabbable = true;
    sec.w.ops = &ui_section_ops;
    sec.w.id = opts.id;
    sec.w.tooltip = opts.tooltip ? ui_str_c(opts.tooltip) : ui_str_nil();
    return sec;
}

void ui_section_free(struct ui_section *sec)
{
    if (!sec) return;
    ui_widget_free(&sec->w);
    ui_str_free(&sec->str);
    *sec = (struct ui_section) {0};
}

bool ui_section_open(const struct ui_section *sec)
{
    assert(sec);
    return sec->open;
}

void ui_section_set_open(struct ui_section *sec, bool open)
{
    assert(sec);
    if (sec->open == open) return;

    sec->open = open;
    if (sec->w.tree && sec->content != ui_block_nil)
        ui_block_visible(sec->w.tree, sec->content, open);
}

bool ui_section_event(struct ui_section *sec)
{
    assert(sec);
    if (!ui_widget_activate_event(&sec->w)) return false;
    ui_section_set_open(sec, !sec->open);
    return true;
}

void ui_section_render(struct ui_section *sec)
{
    assert(sec);
    if (!sec->w.visible || sec->w.w <= 0 || sec->w.h <= 0) return;

    bool hover = ui_widget_hover(sec);
    bool down = ui_capture_is(&sec->w) && hover;

    struct rgba fg = sec->s->idle.fg;
    struct rgba bg = sec->s->idle.bg;
    struct rgba icon_fg = sec->s->idle.icon;
    if (sec->w.disabled) {
        fg = sec->s->disabled.fg;
        bg = sec->s->disabled.bg;
        icon_fg = sec->s->disabled.icon;
    }
    else if (down) {
        fg = sec->s->pressed.fg;
        bg = sec->s->pressed.bg;
        icon_fg = sec->s->pressed.icon;
    }
    else if (hover) {
        fg = sec->s->hover.fg;
        bg = sec->s->hover.bg;
        icon_fg = sec->s->hover.icon;
    }

    const render_layer layer_bg = render_layer_push(2);
    const render_layer layer_fg = layer_bg + 1;

    if (!rgba_is_nil(bg)) {
        render_rect(layer_bg, sec->w.r, (struct render_rect_opts) {
            .fill = bg,
            .radius = sec->s->radius,
        });
    }

    unit icon_sz = sec->s->icon_px;
    unit x = sec->w.x + sec->s->pad.w;
    unit iy = sec->w.y + (sec->w.h - icon_sz) / 2;
    enum icon_id icon = sec->open ? icon_chevron_down : icon_chevron_right;

    render_icon(layer_fg, icon, make_rect(x, iy, icon_sz, icon_sz),
            (struct render_icon_opts) {
                .style = icon_style_outline,
                .tint = icon_fg,
            });
    x += icon_sz + sec->s->gap;

    struct str s = ui_str_str(&sec->str);
    if (s.len) {
        unit avail_w = locus_max((sec->w.x + sec->w.w - sec->s->pad.w) - x, (unit) 0);
        if (avail_w > 0) {
            unit line_h = font_metrics(sec->s->font).line_h;
            unit ty = sec->w.y + (sec->w.h - line_h) / 2;
            bool clipped = font_measure(sec->s->font, s).w > avail_w;
            if (clipped) render_clip_push(make_rect(x, sec->w.y, avail_w, sec->w.h));
            render_text(layer_fg, sec->s->font, make_pos(x, ty), s,
                    (struct render_text_opts) { .fg = fg });
            if (clipped) render_clip_pop();
        }
    }

    ui_widget_render_focus(layer_fg, sec, sec->s->radius);
    render_layer_pop();
}
