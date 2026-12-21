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

    struct
    {
        struct pos cursor;
        struct rect rect;
        struct strbuf text;
    } last;

    sys_ts idle_since;
    sys_ts delay;
    bool shown;
} ui_tooltip = { .delay = ui_tooltip_delay_default };

void ui_tooltip_init(void)
{
    ui_tooltip_close();
}

void ui_tooltip_close(void)
{
    strbuf_free(&ui_tooltip.buf);
    strbuf_free(&ui_tooltip.last.text);
    ui_tooltip = (struct ui_tooltip) { .delay = ui_tooltip_delay_default };
}

void ui_tooltip_set_delay(sys_ts delay)
{
    ui_tooltip.delay = delay;
}

void ui_tooltip_set(struct rect rect, struct ui_str str)
{
    ui_tooltip_set_cmd(rect, str, ui_cmd_nil);
}

void ui_tooltip_set_cmd(struct rect rect, struct ui_str str, ui_cmd_t cmd)
{
    struct ui_shortcut_str sc_str = {0};
    if (cmd) {
        struct ui_shortcut sc = ui_cmd_shortcut(cmd);
        if (!ui_shortcut_is_nil(sc)) sc_str = ui_shortcut_fmt(sc);
    }

    struct str base = ui_str_str(&str);
    strbuf_clear(&ui_tooltip.buf);
    if (base.len) strbuf_set(&ui_tooltip.buf, base);
    if (sc_str.len) {
        struct str sc_s = ui_shortcut_str(&sc_str);
        if (base.len) strbuf_fmt(&ui_tooltip.buf, " (%.*s)", str_fmt(sc_s));
        else strbuf_set(&ui_tooltip.buf, sc_s);
    }

    ui_tooltip.rect = ui_tooltip.buf.len ? rect : rect_nil();
    ui_str_free(&str);
}

void ui_tooltip_unset(void)
{
    ui_tooltip.rect = rect_nil();
    strbuf_clear(&ui_tooltip.buf);
    ui_tooltip.shown = false;
}

bool ui_tooltip_active(void)
{
    return !rect_is_nil(ui_tooltip.rect);
}

bool ui_tooltip_visible(void)
{
    return ui_tooltip.shown;
}

struct str ui_tooltip_str(void)
{
    return ui_tooltip_active() ? strbuf_str(&ui_tooltip.buf) : str_nil();
}

static bool ui_tooltip_user_active(void)
{
    return ui_capture_any()
        || ev_had_activity()
        || ev_button_down(ev_button_left)
        || ev_button_down(ev_button_right)
        || ev_button_down(ev_button_middle);
}

static void ui_tooltip_reset_idle(void)
{
    ui_tooltip.shown = false;
    ui_tooltip.idle_since = 0;
    ui_tooltip.last.rect = rect_nil();
    strbuf_clear(&ui_tooltip.last.text);
}

constexpr unit ui_tooltip_move_slop = 4;

static bool ui_tooltip_ready(struct pos cursor, struct str text)
{
    sys_ts now = sys_now();
    bool moved = false;
    if (ui_tooltip.idle_since != 0) {
        unit dx = cursor.x - ui_tooltip.last.cursor.x;
        unit dy = cursor.y - ui_tooltip.last.cursor.y;
        moved = dx < -ui_tooltip_move_slop || dx > ui_tooltip_move_slop ||
                dy < -ui_tooltip_move_slop || dy > ui_tooltip_move_slop;
    }
    bool target_changed = !rect_eq(ui_tooltip.rect, ui_tooltip.last.rect)
        || !str_eq(text, strbuf_str(&ui_tooltip.last.text));
    bool active = ui_tooltip_user_active();

    if (ui_tooltip.idle_since == 0 || moved || target_changed || active) {
        ui_tooltip.last.cursor = cursor;
        ui_tooltip.last.rect = ui_tooltip.rect;
        strbuf_set(&ui_tooltip.last.text, text);
        ui_tooltip.idle_since = now;
        ui_tooltip.shown = false;
    }

    if (engine_wake_pending(ui_tooltip.idle_since, ui_tooltip.delay, now))
        return false;

    ui_tooltip.shown = true;
    return true;
}

void ui_tooltip_render(void)
{
    struct pos cursor = ev_mouse_pos();
    if (rect_is_nil(ui_tooltip.rect) || !rect_contains(ui_tooltip.rect, cursor)
            || !ui_tooltip.buf.len) {
        ui_tooltip_reset_idle();
        return;
    }

    struct str s = strbuf_str(&ui_tooltip.buf);
    if (!ui_tooltip_ready(cursor, s)) return;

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
