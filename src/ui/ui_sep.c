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
    enum ui_node_kind kind = ui_node_col;
    return ui_node_parent_kind(w->tree, w->node, &kind) && kind == ui_node_row;
}

static unit ui_sep_cross_dim(unit thickness, unit pad)
{
    unit t = locus_max(thickness, (unit) 1);
    unit p = locus_max(pad, (unit) 0);
    unit p2 = 0;
    if (ckd_mul(&p2, p, (unit) 2)) return INT64_MAX;
    unit cross = 0;
    if (ckd_add(&cross, t, p2)) return INT64_MAX;
    return cross;
}

static struct dim ui_sep_op_measure(const struct ui_widget *w, struct dim)
{
    const struct ui_sep *sep = (const struct ui_sep *) w;
    unit cross = ui_sep_cross_dim(sep->thickness, sep->pad);
    return ui_sep_is_vert(sep)
        ? make_dim(cross, 1)
        : make_dim(1, cross);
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

    unit thickness = locus_max(opts.thickness > 0 ? opts.thickness : s->thickness, (unit) 1);
    unit inset = locus_max(opts.inset > 0 ? opts.inset : s->inset, (unit) 0);
    unit pad = locus_max(opts.pad > 0 ? opts.pad : s->pad, (unit) 0);
    unit cross = ui_sep_cross_dim(thickness, pad);
    struct dim d = (opts.orient == ui_sep_vert)
        ? make_dim(cross, 1)
        : make_dim(1, cross);

    struct ui_sep sep = {
        .w = make_ui_widget(d),
        .s = s,
        .orient = opts.orient,
        .thickness = thickness,
        .inset = inset,
        .pad = pad,
    };
    sep.w.ops = &ui_sep_ops;
    return sep;
}

struct ui_sep ui_sep_section_new(struct ui_sep_opts opts)
{
    const struct ui_sep_style *s = opts.style ? opts.style : &ui_st.sep;
    assert(s);
    if (opts.pad <= 0) opts.pad = s->section_pad;
    return ui_sep_new(opts);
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
    if (sep->w.w <= 0 || sep->w.h <= 0 || sep->thickness <= 0) return;

    unit inset = locus_max(sep->inset, (unit) 0);
    unit inset2 = 0;
    if (ckd_mul(&inset2, inset, (unit) 2)) return;

    struct rect line = rect_nil();
    if (ui_sep_is_vert(sep)) {
        if (sep->w.h <= inset2) return;
        unit h = sep->w.h - inset2;
        unit t = locus_min(sep->thickness, sep->w.w);
        unit x = sep->w.x + (sep->w.w - t) / 2;
        line = make_rect(x, sep->w.y + inset, t, h);
    }
    else {
        if (sep->w.w <= inset2) return;
        unit w = sep->w.w - inset2;
        unit t = locus_min(sep->thickness, sep->w.h);
        unit y = sep->w.y + (sep->w.h - t) / 2;
        line = make_rect(sep->w.x + inset, y, w, t);
    }

    const render_layer layer = render_layer_push(1);
    render_rect(layer, line, (struct render_rect_opts) { .fill = sep->s->color });
    render_layer_pop();
}
