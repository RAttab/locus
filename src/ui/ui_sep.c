/* ui_sep.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static bool ui_sep_is_vert(const struct ui_sep *sep)
{
    if (sep->orient == ui_sep_vert) return true;
    if (sep->orient == ui_sep_hori) return false;

    const struct ui_widget *w = &sep->w;
    if (!w->tree || w->node_ix == ui_widget_no_node) return false;

    ui_block parent = w->tree->nodes.v[w->node_ix].parent;
    if (parent >= w->tree->nodes.len) return false;
    return w->tree->nodes.v[parent].kind == ui_node_row;
}

static struct dim ui_sep_op_measure(const struct ui_widget *w, struct dim)
{
    const struct ui_sep *sep = (const struct ui_sep *) w;
    return ui_sep_is_vert(sep)
        ? make_dim(sep->thickness, 1)
        : make_dim(1, sep->thickness);
}

static void ui_sep_op_render(struct ui_widget *w)
{
    ui_sep_render((struct ui_sep *) w);
}

static void ui_sep_op_free(struct ui_widget *w)
{
    ui_sep_free((struct ui_sep *) w);
}

static const struct ui_widget_ops ui_sep_ops = {
    .measure = ui_sep_op_measure,
    .render = ui_sep_op_render,
    .free = ui_sep_op_free,
};


// -----------------------------------------------------------------------------
// sep
// -----------------------------------------------------------------------------

struct ui_sep ui_sep_new(struct ui_sep_opts opts)
{
    const struct ui_sep_style *s = opts.style ? opts.style : &ui_st.sep;
    assert(s);

    unit thickness = opts.thickness > 0 ? opts.thickness : s->thickness;
    unit inset = opts.inset > 0 ? opts.inset : s->inset;
    struct dim d = (opts.orient == ui_sep_vert)
        ? make_dim(thickness, 1)
        : make_dim(1, thickness);

    struct ui_sep sep = {
        .w = make_ui_widget(d),
        .s = s,
        .orient = opts.orient,
        .thickness = thickness,
        .inset = inset,
    };
    sep.w.ops = &ui_sep_ops;
    return sep;
}

void ui_sep_free(struct ui_sep *sep)
{
    if (!sep) return;
    ui_widget_free(&sep->w);
    *sep = (struct ui_sep) {0};
}

void ui_sep_render(struct ui_sep *sep)
{
    assert(sep);
    if (!sep->w.visible || sep->w.w <= 0 || sep->w.h <= 0) return;

    struct rect line = rect_nil();
    if (ui_sep_is_vert(sep)) {
        unit h = sep->w.h - sep->inset * 2;
        if (h <= 0) return;
        unit x = sep->w.x + (sep->w.w - sep->thickness) / 2;
        line = make_rect(x, sep->w.y + sep->inset, sep->thickness, h);
    }
    else {
        unit w = sep->w.w - sep->inset * 2;
        if (w <= 0) return;
        unit y = sep->w.y + (sep->w.h - sep->thickness) / 2;
        line = make_rect(sep->w.x + sep->inset, y, w, sep->thickness);
    }

    const render_layer layer = render_layer_push(1);
    render_rect(layer, line, (struct render_rect_opts) { .fill = sep->s->color });
    render_layer_pop();
}
