/* ui_label.c
   Rémi Attab (remi.attab@gmail.com), 11 Jun 2021
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static const struct ui_label_style *ui_label_style_for(enum ui_label_variant v)
{
    switch (v)
    {
    case ui_label_base:    { return &ui_st.label.base; }
    case ui_label_bold:    { return &ui_st.label.bold; }
    case ui_label_small:   { return &ui_st.label.small; }
    case ui_label_header:  { return &ui_st.label.header; }
    case ui_label_muted:   { return &ui_st.label.muted; }
    case ui_label_mono:    { return &ui_st.label.mono; }
    case ui_label_error:   { return &ui_st.label.error; }
    case ui_label_warn:    { return &ui_st.label.warn; }
    case ui_label_ok:      { return &ui_st.label.ok; }
    case ui_label_caption: { return &ui_st.label.caption; }
    case ui_label_mono_sm: { return &ui_st.label.mono_sm; }
    default:               { assert(false); }
    }
}

static unit ui_label_icon_px(const struct ui_label *label)
{
    if (!icon_valid(label->icon.id)) return 0;
    return label->icon.px > 0 ? label->icon.px : label->s->icon_px;
}

static struct dim ui_label_intrinsic(const struct ui_label *label)
{
    unit icon_sz = ui_label_icon_px(label);
    bool has_icon = icon_sz > 0;
    bool has_text = ui_str_has_content(&label->str);
    struct dim td = has_text ? ui_str_dim(&label->str, label->s->font) : dim_nil();

    if (has_icon && has_text) {
        return make_dim(
                icon_sz + label->s->gap + td.w,
                locus_max(icon_sz, td.h));
    }
    if (has_icon) return make_dim(icon_sz, icon_sz);
    return td;
}

static struct dim ui_label_op_measure(const struct ui_widget *w, struct dim)
{
    return ui_label_intrinsic((const struct ui_label *) w);
}

static void ui_label_op_render(struct ui_widget *w)
{
    ui_label_render((struct ui_label *) w);
}

static void ui_label_op_free(struct ui_widget *w)
{
    ui_label_free((struct ui_label *) w);
}

static const struct ui_widget_ops ui_label_ops = {
    .measure = ui_label_op_measure,
    .render = ui_label_op_render,
    .free = ui_label_op_free,
};


// -----------------------------------------------------------------------------
// label
// -----------------------------------------------------------------------------

struct ui_label ui_label_new(struct ui_label_opts opts)
{
    const struct ui_label_style *s = opts.style
        ? opts.style
        : ui_label_style_for(opts.variant);
    assert(s);

    struct ui_str str = ui_str_resolve(opts.str, opts.text);

    struct ui_label label = {
        .s = s,
        .str = str,
        .icon = { .id = opts.icon, .style = opts.icon_style, .px = opts.icon_px },
        .align = opts.align,
    };

    struct dim d = ui_label_intrinsic(&label);
    label.w = make_ui_widget(d);
    label.w.ops = &ui_label_ops;
    label.w.id = opts.id;
    label.w.tooltip = opts.tooltip ? ui_str_c(opts.tooltip) : ui_str_nil();
    return label;
}

void ui_label_free(struct ui_label *label)
{
    if (!label) return;
    ui_widget_free(&label->w);
    ui_str_free(&label->str);
    *label = (struct ui_label) {0};
}

void ui_label_render(struct ui_label *label)
{
    assert(label);
    if (label->w.w <= 0 || label->w.h <= 0) return;

    const render_layer layer_bg = render_layer_push(2);
    const render_layer layer_fg = layer_bg + 1;

    struct rgba fg = label->w.disabled ? label->s->disabled : label->s->fg;

    if (!rgba_is_nil(label->s->bg))
        render_rect(layer_bg, label->w.r, (struct render_rect_opts) { .fill = label->s->bg });

    ui_widget_render_icon_text(layer_fg, (struct ui_icon_text_opts) {
        .box = label->w.r,
        .align = label->align,
        .icon = {
            .id = label->icon.id,
            .style = label->icon.style,
            .px = ui_label_icon_px(label),
            .tint = fg,
        },
        .gap = label->s->gap,
        .font = label->s->font,
        .text = ui_str_str(&label->str),
        .fg = fg,
    });

    render_layer_pop();
}
