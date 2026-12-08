/* ui_link.c
   Rémi Attab (remi.attab@gmail.com), 13 Jul 2021
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct dim ui_link_intrinsic(const struct ui_link *link)
{
    bool has_text = ui_str_has_content(&link->str);
    return has_text ? ui_str_dim(&link->str, link->s->font) : dim_nil();
}

static struct dim ui_link_op_measure(const struct ui_widget *w, struct dim)
{
    return ui_link_intrinsic((const struct ui_link *) w);
}

static void ui_link_op_render(struct ui_widget *w)
{
    ui_link_render((struct ui_link *) w);
}

static void ui_link_op_free(struct ui_widget *w)
{
    ui_link_free((struct ui_link *) w);
}

static const struct ui_widget_ops ui_link_ops = {
    .measure = ui_link_op_measure,
    .render = ui_link_op_render,
    .free = ui_link_op_free,
};


// -----------------------------------------------------------------------------
// link
// -----------------------------------------------------------------------------

struct ui_link ui_link_new(struct ui_link_opts opts)
{
    const struct ui_link_style *s = opts.style ? opts.style : &ui_st.link;
    assert(s);

    struct ui_str str = ui_str_resolve(opts.str, opts.text);

    struct ui_link link = {
        .s = s,
        .str = str,
    };

    struct dim d = ui_link_intrinsic(&link);
    link.w = make_ui_widget(d);
    link.w.tabbable = true;
    link.w.ops = &ui_link_ops;
    link.w.id = opts.id;
    link.w.tooltip = opts.tooltip ? ui_str_c(opts.tooltip) : ui_str_nil();
    return link;
}

void ui_link_free(struct ui_link *link)
{
    if (!link) return;
    ui_widget_free(&link->w);
    ui_str_free(&link->str);
    *link = (struct ui_link) {0};
}

bool ui_link_event(struct ui_link *link)
{
    assert(link);
    return ui_widget_activate_event(&link->w);
}

void ui_link_render(struct ui_link *link)
{
    assert(link);
    if (!link->w.visible) return;
    if (link->w.w <= 0 || link->w.h <= 0) return;

    bool hover = ui_widget_hover(link);
    bool down = ui_capture_is(&link->w) && hover;
    if (hover) engine_set_cursor(engine_cursor_hand);

    struct rgba fg = {0}, bg = {0};
    if (link->w.disabled) { fg = link->s->disabled.fg; bg = link->s->disabled.bg; }
    else if (down)        { fg = link->s->pressed.fg;  bg = link->s->pressed.bg; }
    else if (hover)       { fg = link->s->hover.fg;    bg = link->s->hover.bg; }
    else                  { fg = link->s->idle.fg;     bg = link->s->idle.bg; }

    const render_layer layer_bg = render_layer_push(2);
    const render_layer layer_fg = layer_bg + 1;

    if (!rgba_is_nil(bg))
        render_rect(layer_bg, link->w.r, (struct render_rect_opts) { .fill = bg });

    struct str s = ui_str_str(&link->str);
    ui_widget_render_text_clipped(layer_fg, link->s->font, link->w.r, s, fg);
    ui_widget_render_focus(layer_fg, link, ui_st.radius.row);

    render_layer_pop();
}
