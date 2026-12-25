/* ui_help.c
   Rémi Attab (remi.attab@gmail.com), 23 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

constexpr unit ui_help_icon_px = 13;

static struct dim ui_help_op_measure(const struct ui_widget *, struct dim)
{
    return make_dim(ui_help_box_px, ui_help_box_px);
}

static void ui_help_op_render(struct ui_widget *w)
{
    ui_help_render((struct ui_help *) w);
}

static void ui_help_op_free(struct ui_widget *w)
{
    ui_help_free((struct ui_help *) w);
}

static const struct ui_widget_ops ui_help_ops = {
    .measure = ui_help_op_measure,
    .render = ui_help_op_render,
    .free = ui_help_op_free,
};


// -----------------------------------------------------------------------------
// help
// -----------------------------------------------------------------------------

struct ui_help ui_help_new(struct ui_help_opts opts)
{
    struct ui_help help = {
        .w = make_ui_widget(make_dim(ui_help_box_px, ui_help_box_px)),
    };
    help.w.ops = &ui_help_ops;
    help.w.tabbable = false;
    help.w.help_tooltip = true;
    help.w.id = opts.id;
    help.w.tooltip = ui_str_resolve(opts.str, opts.text);
    return help;
}

void ui_help_free(struct ui_help *help)
{
    if (!help) return;
    ui_widget_free(&help->w);
    *help = (struct ui_help) {0};
}

void ui_help_render(struct ui_help *help)
{
    assert(help);
    if (help->w.w <= 0 || help->w.h <= 0) return;

    unit icon_px = locus_min(ui_help_icon_px, locus_min(help->w.w, help->w.h));
    if (icon_px <= 0) return;

    struct rgba tint = ui_st.fg.muted;
    if (help->w.disabled) tint = ui_st.fg.disabled;
    else if (ui_widget_hover(help)) tint = ui_st.accent.fg;

    unit ix = help->w.x + (help->w.w - icon_px) / 2;
    unit iy = help->w.y + (help->w.h - icon_px) / 2;

    const render_layer layer = render_layer_push(1);
    render_icon(layer, icon_help, make_rect(ix, iy, icon_px, icon_px),
            (struct render_icon_opts) {
                .style = icon_style_outline,
                .tint = tint,
            });
    render_layer_pop();
}
