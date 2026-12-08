/* ui_tooltip.c
   Rémi Attab (remi.attab@gmail.com), 23 Jul 2021
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// style
// -----------------------------------------------------------------------------

void ui_tooltip_style_default(struct ui_style *s)
{
    s->tooltip = (struct ui_tooltip_style) {
        .font = s->font.small,
        .fg = s->rgba.fg.base,
        .bg = s->rgba.bg.panel,
        .border = s->rgba.border.strong,
        .pad = s->pad.ctrl,
        .radius = s->radius.ctrl,
    };
}


// -----------------------------------------------------------------------------
// tooltip
// -----------------------------------------------------------------------------

static struct ui_tooltip
{
    struct ui_tooltip_style s;
    struct ui_str str;
    struct rowcol rc;
    struct rect rect;
} ui_tooltip = {0};

void ui_tooltip_init(void)
{
    ui_tooltip.s = ui_st.tooltip;
}

void ui_tooltip_close(void)
{
    ui_str_free(&ui_tooltip.str);
    ui_tooltip = (struct ui_tooltip) {0};
}

void ui_tooltip_set(struct rect rect, struct ui_str str)
{
    ui_str_free(&ui_tooltip.str);

    ui_tooltip.str = str;
    ui_tooltip.rect = rect;

    struct str s = ui_str_str(&ui_tooltip.str);
    uint16_t cols = 0;
    struct rowcol rc = { .row = 1, .col = 0 };
    for (size_t i = 0; i < s.len; ++i) {
        if (unlikely(s.str[i] == '\n')) { rc.row++; cols = 0; continue; }
        cols++;
        rc.col = locus_max(rc.col, cols);
    }

    ui_tooltip.rc = rc;
}

void ui_tooltip_unset(void)
{
    ui_tooltip.rect = rect_nil();
}

bool ui_tooltip_active(void)
{
    return !rect_is_nil(ui_tooltip.rect);
}

struct str ui_tooltip_str(void)
{
    return ui_tooltip_active() ? ui_str_str(&ui_tooltip.str) : str_nil();
}

struct rowcol ui_tooltip_rc(void)
{
    return ui_tooltip_active() ? ui_tooltip.rc : (struct rowcol) {0};
}

void ui_tooltip_render(void)
{
    if (rect_is_nil(ui_tooltip.rect)) return;

    struct pos cursor = ev_mouse_pos();
    if (!rect_contains(ui_tooltip.rect, cursor)) return;

    struct str s = ui_str_str(&ui_tooltip.str);
    if (!s.len) return;

    struct rect area = engine_area();
    struct dim text_dim = font_measure(ui_tooltip.s.font, s);
    struct dim box = make_dim(
            text_dim.w + (ui_tooltip.s.pad.w * 2),
            text_dim.h + (ui_tooltip.s.pad.h * 2));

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
        .fill = ui_tooltip.s.bg,
        .stroke = ui_tooltip.s.border,
        .stroke_width = 1.0f,
        .radius = ui_tooltip.s.radius,
    });
    render_text(
            layer_fg, ui_tooltip.s.font,
            make_pos(rect.x + ui_tooltip.s.pad.w, rect.y + ui_tooltip.s.pad.h),
            s, (struct render_text_opts) { .fg = ui_tooltip.s.fg });

    render_layer_pop();
}
