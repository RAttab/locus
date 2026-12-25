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
    struct strbuf wrapped;
    struct rect rect;
    struct rect box;
    bool help;

    struct
    {
        struct pos cursor;
        struct rect rect;
        struct strbuf text;
        bool help;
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
    strbuf_free(&ui_tooltip.wrapped);
    strbuf_free(&ui_tooltip.last.text);
    ui_tooltip = (struct ui_tooltip) { .delay = ui_tooltip_delay_default };
}

void ui_tooltip_set_delay(sys_ts delay)
{
    ui_tooltip.delay = delay;
}

static void ui_tooltip_set_opts(
        struct rect rect, struct ui_str str, ui_cmd_t cmd, bool help)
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
    ui_tooltip.help = ui_tooltip.buf.len ? help : false;
    ui_str_free(&str);
}

void ui_tooltip_set(struct rect rect, struct ui_str str)
{
    ui_tooltip_set_opts(rect, str, ui_cmd_nil, false);
}

void ui_tooltip_set_help(struct rect rect, struct ui_str str)
{
    ui_tooltip_set_opts(rect, str, ui_cmd_nil, true);
}

void ui_tooltip_set_cmd(struct rect rect, struct ui_str str, ui_cmd_t cmd)
{
    ui_tooltip_set_opts(rect, str, cmd, false);
}

void ui_tooltip_unset(void)
{
    ui_tooltip.rect = rect_nil();
    ui_tooltip.box = rect_nil();
    strbuf_clear(&ui_tooltip.buf);
    ui_tooltip.help = false;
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

struct str ui_tooltip_wrapped_str(void)
{
    return ui_tooltip.shown ? strbuf_str(&ui_tooltip.wrapped) : str_nil();
}

struct rect ui_tooltip_rect(void)
{
    return ui_tooltip.shown ? ui_tooltip.box : rect_nil();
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
    ui_tooltip.box = rect_nil();
    ui_tooltip.last.rect = rect_nil();
    ui_tooltip.last.help = false;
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
        || ui_tooltip.help != ui_tooltip.last.help
        || !str_eq(text, strbuf_str(&ui_tooltip.last.text));
    bool active = ui_tooltip_user_active();

    if (ui_tooltip.idle_since == 0 || moved || target_changed || active) {
        ui_tooltip.last.cursor = cursor;
        ui_tooltip.last.rect = ui_tooltip.rect;
        ui_tooltip.last.help = ui_tooltip.help;
        strbuf_set(&ui_tooltip.last.text, text);
        ui_tooltip.idle_since = now;
        ui_tooltip.shown = false;
    }

    sys_ts delay = ui_tooltip.help
        ? locus_min(ui_tooltip.delay, ui_tooltip_delay_help)
        : ui_tooltip.delay;
    if (engine_wake_pending(ui_tooltip.idle_since, delay, now))
        return false;

    ui_tooltip.shown = true;
    return true;
}

static bool ui_tooltip_is_ws(char c)
{
    return c == ' ' || c == '\t';
}

static void ui_tooltip_emit_line(
        struct str line, bool *first_out, struct strbuf *out)
{
    if (!*first_out) strbuf_push(out, '\n');
    *first_out = false;
    if (line.len) strbuf_append(out, line);
}

static size_t ui_tooltip_skip_ws(struct str line, size_t pos)
{
    while (pos < line.len && ui_tooltip_is_ws(line.str[pos]))
        pos++;
    return pos;
}

static size_t ui_tooltip_skip_word(struct str line, size_t pos)
{
    while (pos < line.len && !ui_tooltip_is_ws(line.str[pos]))
        pos++;
    return pos;
}

static void ui_tooltip_wrap_line(
        struct font_spec font,
        struct str line,
        unit max_w,
        bool *first_out,
        struct strbuf *out)
{
    if (!line.len || font_measure(font, line).w <= max_w) {
        ui_tooltip_emit_line(line, first_out, out);
        return;
    }

    size_t pos = 0;
    while (pos < line.len) {
        if (pos > 0) {
            pos = ui_tooltip_skip_ws(line, pos);
            if (pos >= line.len) break;
        }

        size_t seg_start = pos;
        if (pos == 0) pos = ui_tooltip_skip_ws(line, pos);
        pos = ui_tooltip_skip_word(line, pos);
        size_t seg_end = pos;

        while (pos < line.len) {
            size_t next = ui_tooltip_skip_word(line, ui_tooltip_skip_ws(line, pos));
            struct str cand = make_str(line.str + seg_start, next - seg_start);
            if (font_measure(font, cand).w > max_w) break;
            seg_end = next;
            pos = next;
        }

        ui_tooltip_emit_line(
                make_str(line.str + seg_start, seg_end - seg_start), first_out, out);
    }
}

static void ui_tooltip_wrap(
        struct font_spec font, struct str src, unit max_w, struct strbuf *out)
{
    strbuf_clear(out);
    if (!src.len || max_w <= 0) {
        if (src.len) strbuf_set(out, src);
        return;
    }

    const char *line_start = src.str;
    const char *end = src.str + src.len;
    bool first_out = true;

    for (;;) {
        const char *nl = line_start < end
            ? memchr(line_start, '\n', (size_t) (end - line_start))
            : nullptr;
        const char *line_end = nl ? nl : end;
        struct str line = make_str(line_start, (size_t) (line_end - line_start));
        ui_tooltip_wrap_line(font, line, max_w, &first_out, out);
        if (!nl) break;
        line_start = nl + 1;
    }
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
    ui_tooltip_wrap(st->font, s, ui_tooltip_max_w, &ui_tooltip.wrapped);
    struct str wrapped = strbuf_str(&ui_tooltip.wrapped);
    struct dim text_dim = font_measure(st->font, wrapped);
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

    ui_tooltip.box = rect;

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
            wrapped, (struct render_text_opts) { .fg = st->fg });

    render_layer_pop();
}
