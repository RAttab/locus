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
    if (!icon_valid(label->icon)) return 0;
    return label->icon_px > 0 ? label->icon_px : label->s->icon_px;
}

static struct dim ui_label_intrinsic(const struct ui_label *label)
{
    unit icon_sz = ui_label_icon_px(label);
    bool has_icon = icon_sz > 0;
    bool has_text = (label->str.cols > 0) || !ui_str_empty(&label->str);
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

    struct ui_str str = opts.str;
    if (ui_str_empty(&str) && !str.cols && opts.text)
        str = ui_str_c(opts.text);

    struct ui_label label = {
        .s = s,
        .str = str,
        .icon = opts.icon,
        .icon_style = opts.icon_style,
        .icon_px = opts.icon_px,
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
    if (!label->w.visible) return;
    if (label->w.w <= 0 || label->w.h <= 0) return;

    const render_layer layer_bg = render_layer_push(2);
    const render_layer layer_fg = layer_bg + 1;

    struct rgba fg = label->w.disabled
        ? label->s->disabled
        : (!rgba_is_nil(label->fg) ? label->fg : label->s->fg);

    if (!rgba_is_nil(label->s->bg))
        render_rect(layer_bg, label->w.r, (struct render_rect_opts) { .fill = label->s->bg });

    unit icon_sz = ui_label_icon_px(label);
    bool has_icon = icon_sz > 0;
    struct str s = ui_str_str(&label->str);
    bool has_text = s.len > 0;

    if (has_icon || has_text) {
        unit text_w = has_text ? font_measure(label->s->font, s).w : 0;
        unit gap = (has_icon && has_text) ? label->s->gap : 0;
        unit content_w = icon_sz + gap + text_w;

        unit x = label->w.x;
        if (label->align == ui_align_center)
            x += locus_max((label->w.w - content_w) / 2, (unit) 0);
        else if (label->align == ui_align_end)
            x += locus_max(label->w.w - content_w, (unit) 0);

        bool clipped = content_w > label->w.w || icon_sz > label->w.h;
        if (clipped) render_clip_push(label->w.r);

        if (has_icon) {
            unit iy = label->w.y + (label->w.h - icon_sz) / 2;
            render_icon(layer_fg, label->icon, make_rect(x, iy, icon_sz, icon_sz),
                    (struct render_icon_opts) {
                        .style = label->icon_style,
                        .tint = icon_is_color(label->icon) ? rgba_nil() : fg,
                    });
            x += icon_sz + gap;
        }

        if (has_text) {
            unit line_h = font_metrics(label->s->font).line_h;
            unit ty = label->w.y + (label->w.h - line_h) / 2;
            render_text(layer_fg, label->s->font, make_pos(x, ty), s,
                    (struct render_text_opts) { .fg = fg });
        }

        if (clipped) render_clip_pop();
    }

    render_layer_pop();
}


// -----------------------------------------------------------------------------
// label values
// -----------------------------------------------------------------------------

struct ui_values ui_values_new(const struct ui_value *list, size_t len)
{
    struct ui_values values = {
        .len = len,
        .list = mem_array_alloc_t(*list, len),
    };
    if (len) memcpy(values.list, list, len * sizeof(*list));
    return values;
}

void ui_values_free(struct ui_values *values)
{
    if (!values) return;
    mem_free(values->list);
    *values = (struct ui_values) {0};
}

void ui_values_set(struct ui_values *values, struct ui_label *label, uint64_t user)
{
    assert(values && label);
    const struct ui_value *it = values->list;
    const struct ui_value *end = it + values->len;

    for (; it < end; it++) {
        if (it->user != user) continue;

        label->fg = it->fg;
        strbuf_set_cstr(ui_set(label), it->str);
        return;
    }

    label->fg = rgba_nil();
    ui_set_nil(label);
}
