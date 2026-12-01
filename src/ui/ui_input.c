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
        .font = font_base,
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

struct ui_input ui_input_new_s(
        struct ui_panel *panel, const struct ui_input_style *s, size_t len)
{
    struct ui_input input = {
        .w = make_ui_widget(engine_dim_margin(len, 1, s->pad)),
        .s = *s,
        .view = { .col = 0, .len = len },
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

static void ui_input_view_update(struct ui_input *input)
{
    if (input->carret < input->view.col)
        input->view.col = input->carret;

    if (input->view.len && input->carret >= input->view.col + input->view.len)
        input->view.col = (input->carret - input->view.len) + 1;
}

void ui_input_clear(struct ui_input *input)
{
    strbuf_clear(&input->buf);
    input->carret = 0;
    ui_input_view_update(input);
}

void ui_input_set(struct ui_input *input, const char *str)
{
    strbuf_set_cstr(&input->buf, str);
    input->carret = 0;
    ui_input_view_update(input);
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

    const render_layer layer_bg = render_layer_push(3);
    const render_layer layer_fg = layer_bg + 1;
    const render_layer layer_cursor = layer_bg + 2;

    render_rect_fill(layer_bg, input->s.bg, input->w.r);
    if (ui_focus_element() == input && ui_widget_active(input))
        ui_widget_render_focus(layer_fg, input);
    else
        render_rect_line(layer_fg, input->s.border, input->w.r);

    struct pos pos = {
        .x = input->w.x + input->s.pad.w,
        .y = input->w.y + input->s.pad.h,
    };

    assert(input->view.col <= input->buf.len);
    struct str view = str_sub(strbuf_str(&input->buf), input->view.col, input->view.len);
    if (view.len)
        render_font(layer_fg, input->s.font, input->s.fg, pos, view.str, view.len);

    if (ui_focus_element() == input) {
        sys_ts now = sys_now();
        sys_ts blink = input->s.carret.blink;
        if (blink > 0) {
            sys_ts phase = now / blink;
            engine_wake_at((phase + 1) * blink);

            if ((phase % 2) != 0) {
                struct dim cell = engine_cell();
                struct rect carret = {
                    .x = pos.x + (input->carret - input->view.col) * cell.w,
                    .y = pos.y,
                    .w = cell.w,
                    .h = cell.h
                };
                render_rect_fill(layer_cursor, input->s.carret.fg, carret);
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
    size_t col = (size_t) ((cursor.x - input->w.x) / engine_cell().w) + input->view.col;
    input->carret = locus_min(col, input->buf.len);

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

    ui_input_view_update(input);
}

static void ui_input_event_text(struct ui_input *input, uint32_t codepoint)
{
    char utf8[4];
    size_t len = ui_input_utf8_encode(codepoint, utf8);
    if (!len) return;

    strbuf_insert(&input->buf, input->carret, make_str(utf8, len));
    input->carret += len;
    ui_input_view_update(input);
}

static void ui_input_event_copy(struct ui_input *input)
{
    ui_clipboard_copy(strbuf_cstr(&input->buf), input->buf.len);
}

static void ui_input_event_paste(struct ui_input *input)
{
    strbuf_set(&input->buf, ui_clipboard_get());
    input->carret = input->buf.len;
    ui_input_view_update(input);
}

static void ui_input_event_delete(struct ui_input *input)
{
    if (input->carret >= input->buf.len) return;
    size_t next = ui_input_utf8_next(&input->buf, input->carret);
    strbuf_erase(&input->buf, input->carret, next - input->carret);
}

static void ui_input_event_backspace(struct ui_input *input)
{
    if (!input->carret) return;
    size_t prev = ui_input_utf8_prev(&input->buf, input->carret);
    strbuf_erase(&input->buf, prev, input->carret - prev);
    input->carret = prev;
    ui_input_view_update(input);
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
            else if (ev->mods == ev_mods_ctrl) {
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
            ui_input_view_update(input);
            break;
        }

        case ev_key_down:
        case ev_key_end: {
            ev_consume_key(ev);
            input->carret = input->buf.len;
            ui_input_view_update(input);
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
