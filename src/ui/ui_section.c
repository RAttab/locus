/* ui_section.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct dim ui_section_intrinsic(const struct ui_section *sec)
{
    bool has_text = ui_str_has_content(&sec->str);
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

static void ui_section_op_event(struct ui_widget *w)
{
    (void) ui_section_event((struct ui_section *) w);
}

static void ui_section_op_render(struct ui_widget *w)
{
    ui_section_render((struct ui_section *) w);
}

static void ui_section_op_detach(struct ui_widget *w)
{
    struct ui_section *sec = (struct ui_section *) w;
    sec->content = ui_node_nil;
}

static void ui_section_op_free(struct ui_widget *w)
{
    ui_section_free((struct ui_section *) w);
}

static const struct ui_widget_ops ui_section_ops = {
    .measure = ui_section_op_measure,
    .event = ui_section_op_event,
    .render = ui_section_op_render,
    .detach = ui_section_op_detach,
    .free = ui_section_op_free,
};


// -----------------------------------------------------------------------------
// section
// -----------------------------------------------------------------------------

struct ui_section ui_section_new(struct ui_section_opts opts)
{
    const struct ui_section_style *s = opts.style ? opts.style : &ui_st.section;
    assert(s);

    struct ui_str str = ui_str_resolve(opts.str, opts.text);

    struct ui_section sec = {
        .s = s,
        .str = str,
        .open = opts.open,
        .def_open = opts.open,
        .content = ui_node_nil,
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

bool ui_section_default_open(const struct ui_section *sec)
{
    assert(sec);
    return sec->def_open;
}

struct ui_section *ui_section_from_widget(struct ui_widget *w)
{
    return (w && w->ops == &ui_section_ops) ? (struct ui_section *) w : nullptr;
}

void ui_section_set_open(struct ui_section *sec, bool open)
{
    assert(sec);
    if (sec->open == open) return;

    sec->open = open;
    if (sec->w.tree && sec->content != ui_node_nil)
        ui_node_visible(sec->w.tree, sec->content, open);
}

void ui_section_set_active(struct ui_section *sec, bool active)
{
    assert(sec);
    sec->active = active;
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
    if (sec->w.w <= 0 || sec->w.h <= 0) return;

    bool hover = ui_widget_hover(sec);
    bool down = ui_capture_is(&sec->w) && hover;

    struct rgba fg = sec->active ? sec->s->active.fg : sec->s->idle.fg;
    struct rgba bg = sec->active ? sec->s->active.bg : sec->s->idle.bg;
    struct rgba icon_fg = sec->active ? sec->s->active.icon : sec->s->idle.icon;
    if (sec->w.disabled) {
        fg = sec->s->disabled.fg;
        bg = sec->s->disabled.bg;
        icon_fg = sec->s->disabled.icon;
    }
    else if (down) {
        fg = sec->active ? sec->s->active.fg : sec->s->pressed.fg;
        bg = sec->s->pressed.bg;
        icon_fg = sec->active ? sec->s->active.icon : sec->s->pressed.icon;
    }
    else if (hover) {
        fg = sec->active ? sec->s->active.fg : sec->s->hover.fg;
        bg = sec->s->hover.bg;
        icon_fg = sec->active ? sec->s->active.icon : sec->s->hover.icon;
    }

    const render_layer layer_bg = render_layer_push(2);
    const render_layer layer_fg = layer_bg + 1;

    if (!rgba_is_nil(bg)) {
        render_rect(layer_bg, sec->w.r, (struct render_rect_opts) {
            .fill = bg,
            .radius = sec->s->radius,
        });
    }

    ui_widget_render_icon_text(layer_fg, (struct ui_icon_text_opts) {
        .box = sec->w.r,
        .pad = make_dim(sec->s->pad.w, 0),
        .align = ui_align_start,
        .icon = {
            .id = sec->open ? icon_chevron_down : icon_chevron_right,
            .style = icon_style_outline,
            .px = sec->s->icon_px,
            .tint = icon_fg,
        },
        .gap = sec->s->gap,
        .font = sec->s->font,
        .text = ui_str_str(&sec->str),
        .fg = fg,
    });

    ui_widget_render_focus(layer_fg, sec, sec->s->radius);
    render_layer_pop();
}
