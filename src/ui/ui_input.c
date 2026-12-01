/* ui_input.c
   Rémi Attab (remi.attab@gmail.com), 24 Jun 2021
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// style
// -----------------------------------------------------------------------------

void ui_input_style_default(struct ui_style *s)
{
    s->input.base = (struct ui_input_style) {
        .pad = make_dim(2, 2),
        .font = s->font.base,
        .fg = s->rgba.fg,
        .bg = s->rgba.bg,
        .border = s->rgba.box.border,
        .carret = { .fg = s->rgba.carret, .blink = s->carret.blink },
    };

    s->input.line = s->input.base;
    s->input.line.pad.h = 0;
}


// -----------------------------------------------------------------------------
// input
// -----------------------------------------------------------------------------

static struct rect ui_input_inner(const struct ui_input *input)
{
    unit x = input->w.x + input->s.pad.w;
    unit y = input->w.y + input->s.pad.h;
    unit w = locus_max(input->w.w - (2 * input->s.pad.w), (unit) 0);
    unit h = locus_max(input->w.h - (2 * input->s.pad.h), (unit) 0);
    return make_rect(x, y, w, h);
}

struct ui_input ui_input_new_s(
        struct ui_panel *panel, const struct ui_input_style *s, size_t len)
{
    struct font_metrics m = font_metrics(s->font);
    struct dim d = make_dim(
            ((unit) len * m.mono_w) + (s->pad.w * 2),
            m.line_h + (s->pad.h * 2));
    struct ui_input input = {
        .w = make_ui_widget(d),
        .s = *s,
        .scroll_x = 0,
    };
    input.w.panel = panel;

    strbuf_init(&input.buf, len + 1);
    return input;
}

struct ui_input ui_input_new(struct ui_panel *panel, size_t len)
{
    return ui_input_new_s(panel, &ui_st.input.base, len);
}

void ui_input_free(struct ui_input *input)
{
    ui_focus_unregister(input);
    strbuf_free(&input->buf);
    *input = (struct ui_input) {0};
}

void ui_input_focus(struct ui_input *input)
{
    ui_focus_acquire(input->w.panel, input);
}

static void ui_input_scroll_update(struct ui_input *input)
{
    unit inner_w = locus_max(input->w.w - (2 * input->s.pad.w), (unit) 0);
    unit caret_w = locus_min((unit) 2, inner_w);
    struct str text = strbuf_str(&input->buf);
    unit caret_x = font_cursor_x(input->s.font, text, input->carret);
    unit text_w = font_measure(input->s.font, text).w;

    if (caret_x < input->scroll_x)
        input->scroll_x = caret_x;
    else if (inner_w > 0 && caret_x + caret_w > input->scroll_x + inner_w)
        input->scroll_x = locus_max((caret_x + caret_w) - inner_w, (unit) 0);

    unit max_scroll = locus_max((text_w + caret_w) - inner_w, (unit) 0);
    input->scroll_x = locus_bound(input->scroll_x, (unit) 0, max_scroll);
}

static void ui_input_set_sanitized(struct ui_input *input, struct str s)
{
    strbuf_clear(&input->buf);
    if (!s.len) return;

    strbuf_reserve(&input->buf, s.len + 1);
    for (size_t i = 0; i < s.len; ++i) {
        unsigned char c = (unsigned char) s.str[i];
        if (c < 0x20 || c == 0x7F) continue;
        strbuf_push(&input->buf, (char) c);
    }
}

void ui_input_clear(struct ui_input *input)
{
    strbuf_clear(&input->buf);
    input->carret = 0;
    ui_input_scroll_update(input);
}

void ui_input_set(struct ui_input *input, const char *str)
{
    ui_input_set_sanitized(input, make_str_cstr(str));
    input->carret = 0;
    ui_input_scroll_update(input);
}

size_t ui_input_get_str(struct ui_input *input, const char **str)
{
    struct str s = str_trim_left(strbuf_str(&input->buf));
    *str = s.str;
    return s.len;
}

bool ui_input_get_u64(struct ui_input *input, uint64_t *ret)
{
    return str_parse_u64(str_trim(strbuf_str(&input->buf)), ret);
}

bool ui_input_get_hex(struct ui_input *input, uint64_t *ret)
{
    return str_parse_hex(str_trim(strbuf_str(&input->buf)), ret);
}

bool ui_input_get_symbol(struct ui_input *input, struct symbol *ret)
{
    if (!input->buf.len) return false;
    return symbol_parse(input->buf.str, input->buf.len, ret) >= 0;
}

void ui_input_render(struct ui_input *input, struct ui_layout *layout)
{
    if (!input->w.visible) return;
    ui_layout_add(layout, &input->w);
    ui_input_scroll_update(input);

    const render_layer layer_bg = render_layer_push(3);
    const render_layer layer_fg = layer_bg + 1;
    const render_layer layer_cursor = layer_bg + 2;

    render_rect_fill(layer_bg, input->s.bg, input->w.r);
    if (ui_focus_element() == input && ui_widget_active(input))
        ui_widget_render_focus(layer_fg, input);
    else
        render_rect_line(layer_fg, input->s.border, input->w.r);

    struct rect inner = ui_input_inner(input);
    if (inner.w > 0 && inner.h > 0) {
        struct str text = strbuf_str(&input->buf);
        if (text.len) {
            render_clip_push(inner);
            render_text(
                    layer_fg, input->s.font, input->s.fg,
                    make_pos(inner.x - input->scroll_x, inner.y), text);
            render_clip_pop();
        }

        if (ui_focus_element() == input && ui_widget_active(input)) {
            sys_ts now = sys_now();
            sys_ts blink = input->s.carret.blink;
            if (blink > 0) {
                sys_ts phase = now / blink;
                engine_wake_at((phase + 1) * blink);

                if ((phase % 2) != 0) {
                    unit caret_x = font_cursor_x(input->s.font, text, input->carret);
                    unit line_h = font_metrics(input->s.font).line_h;
                    unit cx0 = locus_max(inner.x, inner.x + caret_x - input->scroll_x);
                    unit cx1 = locus_min(inner.x + inner.w, inner.x + caret_x - input->scroll_x + 2);
                    if (cx1 > cx0) {
                        struct rect carret = {
                            .x = cx0,
                            .y = inner.y,
                            .w = cx1 - cx0,
                            .h = locus_min(line_h, inner.h),
                        };
                        render_rect_fill(layer_cursor, input->s.carret.fg, carret);
                    }
                }
            }
        }
    }

    render_layer_pop();
}

// -----------------------------------------------------------------------------
// event
// -----------------------------------------------------------------------------

static bool ui_input_event_click(struct ui_input *input)
{
    if (!ui_widget_hover(input)) {
        if (ui_focus_element() == input)
            ui_focus_release(input->w.panel, input);
        return false;
    }
    ui_focus_acquire(input->w.panel, input);

    struct pos cursor = ev_mouse_pos();
    struct rect inner = ui_input_inner(input);
    unit rel_x = (cursor.x - inner.x) + input->scroll_x;
    input->carret = font_hit_test(input->s.font, strbuf_str(&input->buf), rel_x);
    ui_input_scroll_update(input);

    return true;
}

static size_t ui_input_utf8_encode(uint32_t cp, char out[4])
{
    if (cp < 0x20 || cp == 0x7F || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
        return 0;

    if (cp <= 0x7F) {
        out[0] = (char) cp;
        return 1;
    }
    if (cp <= 0x7FF) {
        out[0] = (char) (0xC0 | (cp >> 6));
        out[1] = (char) (0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp <= 0xFFFF) {
        out[0] = (char) (0xE0 | (cp >> 12));
        out[1] = (char) (0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char) (0x80 | (cp & 0x3F));
        return 3;
    }

    out[0] = (char) (0xF0 | (cp >> 18));
    out[1] = (char) (0x80 | ((cp >> 12) & 0x3F));
    out[2] = (char) (0x80 | ((cp >> 6) & 0x3F));
    out[3] = (char) (0x80 | (cp & 0x3F));
    return 4;
}

static size_t ui_input_utf8_prev(const struct strbuf *buf, size_t pos)
{
    if (!pos) return 0;
    pos--;
    while (pos > 0 && ((unsigned char) buf->str[pos] & 0xC0) == 0x80)
        pos--;
    return pos;
}

static size_t ui_input_utf8_next(const struct strbuf *buf, size_t pos)
{
    if (pos >= buf->len) return buf->len;
    pos++;
    while (pos < buf->len && ((unsigned char) buf->str[pos] & 0xC0) == 0x80)
        pos++;
    return pos;
}

static void ui_input_event_move(struct ui_input *input, int hori)
{
    if (hori > 0)
        input->carret = ui_input_utf8_next(&input->buf, input->carret);

    if (hori < 0)
        input->carret = ui_input_utf8_prev(&input->buf, input->carret);

    ui_input_scroll_update(input);
}

static void ui_input_event_text(struct ui_input *input, uint32_t codepoint)
{
    char utf8[4];
    size_t len = ui_input_utf8_encode(codepoint, utf8);
    if (!len) return;

    strbuf_insert(&input->buf, input->carret, make_str(utf8, len));
    input->carret += len;
    ui_input_scroll_update(input);
}

static void ui_input_event_copy(struct ui_input *input)
{
    ui_clipboard_copy(strbuf_cstr(&input->buf), input->buf.len);
}

static void ui_input_event_paste(struct ui_input *input)
{
    ui_input_set_sanitized(input, ui_clipboard_get());
    input->carret = input->buf.len;
    ui_input_scroll_update(input);
}

static void ui_input_event_delete(struct ui_input *input)
{
    if (input->carret >= input->buf.len) return;
    size_t next = ui_input_utf8_next(&input->buf, input->carret);
    strbuf_erase(&input->buf, input->carret, next - input->carret);
    ui_input_scroll_update(input);
}

static void ui_input_event_backspace(struct ui_input *input)
{
    if (!input->carret) return;
    size_t prev = ui_input_utf8_prev(&input->buf, input->carret);
    strbuf_erase(&input->buf, prev, input->carret - prev);
    input->carret = prev;
    ui_input_scroll_update(input);
}


bool ui_input_event(struct ui_input *input)
{
    if (!ui_widget_active(input)) return false;
    bool ret = false;

    for (auto ev = ev_next_button(nullptr); ev; ev = ev_next_button(ev)) {
        if (ev->button != ev_button_left) continue;
        if (ev->state != ev_state_up) continue;

        if (ui_input_event_click(input))
            ev_consume_button(ev);
    }

    if (ui_focus_element() != input) return ret;

    for (auto ev = ev_next_key(nullptr); ev; ev = ev_next_key(ev)) {
        if (ev->state == ev_state_up) continue;

        switch (ev->c)
        {
        case ev_key_return: { ev_consume_key(ev); ret = true; break; }

        case ev_key_left: { ev_consume_key(ev); ui_input_event_move(input, -1); break; }
        case ev_key_right: { ev_consume_key(ev); ui_input_event_move(input, 1); break; }

        case ' '...'~': { // from 32 to 126 on the ascii table.
            if (ev_mods_allows(ev->mods, ev_mods_shift | ev_mods_caps_lock)) {
                ev_consume_key(ev);
            }
            else if (ev_mods_has(ev->mods, ev_mods_ctrl)
                    && ev_mods_allows(ev->mods, ev_mods_ctrl | ev_mods_caps_lock))
            {
                switch (ev->c)
                {
                case 'c': { ev_consume_key(ev); ui_input_event_copy(input); break; }
                case 'v': { ev_consume_key(ev); ui_input_event_paste(input); break; }
                case 'x': {
                    ev_consume_key(ev);
                    ui_input_event_copy(input);
                    ui_input_clear(input);
                    break;
                }
                default: { break; }
                }
            }
            break;
        }

        case ev_key_delete: { ev_consume_key(ev); ui_input_event_delete(input); break; }
        case ev_key_backspace: { ev_consume_key(ev); ui_input_event_backspace(input); break; }

        case ev_key_up:
        case ev_key_home: {
            ev_consume_key(ev);
            input->carret = 0;
            ui_input_scroll_update(input);
            break;
        }

        case ev_key_down:
        case ev_key_end: {
            ev_consume_key(ev);
            input->carret = input->buf.len;
            ui_input_scroll_update(input);
            break;
        }

        default: { break; }
        }
    }

    for (auto ev = ev_next_text(nullptr); ev; ev = ev_next_text(ev)) {
        ev_consume_text(ev);
        ui_input_event_text(input, ev->codepoint);
    }

    return ret;
}
