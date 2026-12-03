/* ui_label.c
   Rémi Attab (remi.attab@gmail.com), 11 Jun 2021
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// style
// -----------------------------------------------------------------------------

void ui_label_style_default(struct ui_style *s)
{
    void set_fg(struct ui_label_style *label, struct rgba color)
    {
        *label = s->label.base;
        label->fg = color;
    }

    s->label.base = (struct ui_label_style) {
        .font = s->font.base,
        .fg = s->rgba.fg,
        .bg = s->rgba.bg,
        .zeroes = rgba_gray(0xCC),
        .disabled = s->rgba.disabled,
    };

    s->label.index = s->label.base;
    s->label.index.fg = s->rgba.index.fg;
    s->label.index.bg = s->rgba.index.bg;
    s->label.index.zeroes = s->rgba.index.fg;

    s->label.bold = s->label.base;
    s->label.bold.font = s->font.bold;

    set_fg(&s->label.in, s->rgba.in);
    set_fg(&s->label.out, s->rgba.out);
    set_fg(&s->label.work, s->rgba.work);
    set_fg(&s->label.active, s->rgba.active);
    set_fg(&s->label.waiting, s->rgba.waiting);
    set_fg(&s->label.error, s->rgba.error);
    set_fg(&s->label.required, rgba_red());
}


// -----------------------------------------------------------------------------
// label
// -----------------------------------------------------------------------------

struct ui_label ui_label_new_s(
        const struct ui_label_style *s,
        struct ui_str str)
{
    return (struct ui_label) {
        .w = make_ui_widget(ui_str_dim(&str, s->font)),
        .s = *s,
        .str = str,
    };
}

struct ui_label ui_label_new(struct ui_str str)
{
    return ui_label_new_s(&ui_st.label.base, str);
}

void ui_label_free(struct ui_label *label)
{
    ui_str_free(&label->str);
    *label = (struct ui_label) {0};
}

void ui_label_render(struct ui_label *label, struct ui_layout *layout)
{
    if (!label->w.visible) return;
    ui_layout_add(layout, &label->w);

    const render_layer layer_bg = render_layer_push(2);
    const render_layer layer_fg = layer_bg + 1;

    struct pos pos = rect_pos(label->w.r);
    struct rgba fg = label->w.disabled ? label->s.disabled : label->s.fg;
    struct rgba bg = label->s.bg;

    if (!rgba_is_nil(bg))
        render_rect(layer_bg, label->w.r, (struct render_rect_opts) { .fill = bg });

    struct str s = ui_str_str(&label->str);
    const char *start = s.str;
    const char *end = s.len ? start + s.len : start;

    const char *it = start;
    if (!label->w.disabled) while (it < end && *it == '0') ++it;

    if (it > start) {
        struct str prefix = make_str(start, (size_t) (it - start));
        render_text(layer_fg, label->s.font, pos, prefix,
                (struct render_text_opts) { .fg = label->s.zeroes });
        pos.x += font_measure(label->s.font, prefix).w;
    }

    if (it < end) {
        struct str rest = make_str(it, (size_t) (end - it));
        render_text(layer_fg, label->s.font, pos, rest,
                (struct render_text_opts) { .fg = fg });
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
    memcpy(values.list, list, len * sizeof(*list));
    return values;
}

void ui_values_free(struct ui_values *values)
{
    mem_free(values->list);
    *values = (struct ui_values) {0};
}

void ui_values_set(struct ui_values *values, struct ui_label *label, uint64_t user)
{
    const struct ui_value *it = values->list;
    const struct ui_value *end = it + values->len;

    for (; it < end; it++) {
        if (it->user != user) continue;

        label->s.fg = it->fg;
        strbuf_set_cstr(ui_set(label), it->str);
        return;
    }

    ui_set_nil(label);
}
