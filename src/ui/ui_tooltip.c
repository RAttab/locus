/* ui_tooltip.c
   Rémi Attab (remi.attab@gmail.com), 23 Jul 2021
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// tooltip
// -----------------------------------------------------------------------------

static struct ui_tooltip
{
    struct strbuf buf;
    struct rect rect;
} ui_tooltip = {0};

void ui_tooltip_init(void)
{
    ui_tooltip = (struct ui_tooltip) {0};
}

void ui_tooltip_close(void)
{
    strbuf_free(&ui_tooltip.buf);
    ui_tooltip = (struct ui_tooltip) {0};
}

void ui_tooltip_set(struct rect rect, struct ui_str str)
{
    strbuf_set(&ui_tooltip.buf, ui_str_str(&str));
    ui_str_free(&str);
    ui_tooltip.rect = rect;
}

void ui_tooltip_unset(void)
{
    ui_tooltip.rect = rect_nil();
    strbuf_clear(&ui_tooltip.buf);
}

bool ui_tooltip_active(void)
{
    return !rect_is_nil(ui_tooltip.rect);
}

struct str ui_tooltip_str(void)
{
    return ui_tooltip_active() ? strbuf_str(&ui_tooltip.buf) : str_nil();
}

void ui_tooltip_render(void)
{
    if (rect_is_nil(ui_tooltip.rect)) return;

    struct pos cursor = ev_mouse_pos();
    if (!rect_contains(ui_tooltip.rect, cursor)) return;

    struct str s = strbuf_str(&ui_tooltip.buf);
    if (!s.len) return;

    const struct ui_tooltip_style *st = &ui_st.tooltip;
    struct rect area = engine_area();
    struct dim text_dim = font_measure(st->font, s);
    struct dim box = make_dim(
            text_dim.w + (st->pad.w * 2),
            text_dim.h + (st->pad.h * 2));

    constexpr unit cursor_dx = 14;
    constexpr unit cursor_h = 18;
    struct rect anchor = make_rect(cursor.x + cursor_dx, cursor.y, 0, cursor_h);
    struct rect rect = ui_rect_clamp_popup(anchor, box, area, true);
    if (cursor.x + cursor_dx + box.w > area.x + area.w &&
        cursor.x - 4 - box.w >= area.x) {
        rect.x = cursor.x - 4 - box.w;
    }

    const render_layer layer_bg = render_layer_push(2);
    const render_layer layer_fg = layer_bg + 1;

    render_rect(layer_bg, rect, (struct render_rect_opts) {
        .fill = st->bg,
        .stroke = st->border,
        .stroke_width = 1.0f,
        .radius = st->radius,
    });
    render_text(
            layer_fg, st->font,
            make_pos(rect.x + st->pad.w, rect.y + st->pad.h),
            s, (struct render_text_opts) { .fg = st->fg });

    render_layer_pop();
}
