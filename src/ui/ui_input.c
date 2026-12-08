/* ui_input.c
   Rémi Attab (remi.attab@gmail.com), 24 Jun 2021
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct dim ui_input_default_dim(const struct ui_input_style *s, size_t max_len)
{
    struct font_metrics m = font_metrics(s->font);
    size_t cols = (max_len > 0 && max_len <= 32) ? max_len : 18;
    return make_dim(
            ((unit) cols * m.mono_w) + (s->pad.w * 2),
            locus_max(m.line_h + (s->pad.h * 2), s->height));
}

static struct dim ui_input_op_measure(const struct ui_widget *w, struct dim)
{
    const struct ui_input *input = (const struct ui_input *) w;
    struct dim def = ui_input_default_dim(input->s, input->max_len);
    return make_dim(
            w->size.w != ui_layout_inf ? w->size.w : def.w,
            w->size.h != ui_layout_inf ? w->size.h : def.h);
}

static void ui_input_op_render(struct ui_widget *w)
{
    ui_input_render((struct ui_input *) w);
}

static void ui_input_op_free(struct ui_widget *w)
{
    ui_input_free((struct ui_input *) w);
}

static const struct ui_widget_ops ui_input_ops = {
    .measure = ui_input_op_measure,
    .render = ui_input_op_render,
    .free = ui_input_op_free,
};

static void ui_input_scroll_update(struct ui_input *input)
{
    unit inner_w = locus_max(input->w.w - (2 * input->s->pad.w), (unit) 0);
    unit caret_w = locus_min((unit) 2, inner_w);
    struct str text = strbuf_str(&input->buf);
    unit caret_x = font_cursor(input->s->font, text, input->carret).x;
    unit text_w = font_measure(input->s->font, text).w;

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
    const char *it = s.str;
    const char *end = s.str + s.len;
    while (it < end) {
        uint32_t cp = str_utf8_decode(&it, end);
        if (str_is_ctrl(cp)) continue;

        char utf8[4];
        size_t len = str_utf8_encode(cp, utf8);
        if (!len) continue;
        if (input->max_len && input->buf.len + len > input->max_len) break;
        strbuf_append(&input->buf, make_str(utf8, len));
    }
}

static struct rect ui_input_inner(const struct ui_input *input)
{
    unit x = input->w.x + input->s->pad.w;
    unit y = input->w.y + input->s->pad.h;
    unit w = locus_max(input->w.w - (2 * input->s->pad.w), (unit) 0);
    unit h = locus_max(input->w.h - (2 * input->s->pad.h), (unit) 0);
    return make_rect(x, y, w, h);
}


// -----------------------------------------------------------------------------
// input
// -----------------------------------------------------------------------------

struct ui_input ui_input_new(struct ui_input_opts opts)
{
    const struct ui_input_style *s = opts.style
        ? opts.style
        : (opts.mono ? &ui_st.input.mono : &ui_st.input.base);
    assert(s);

    struct dim d = ui_input_default_dim(s, opts.max_len);
    struct ui_input input = {
        .w = make_ui_widget(d),
        .s = s,
        .placeholder = opts.placeholder ? ui_str_c(opts.placeholder) : ui_str_nil(),
        .max_len = opts.max_len,
    };
    input.w.tabbable = true;
    input.w.ops = &ui_input_ops;
    input.w.id = opts.id;
    input.w.tooltip = opts.tooltip ? ui_str_c(opts.tooltip) : ui_str_nil();

    strbuf_init(&input.buf, opts.max_len ? opts.max_len + 1 : 32);
    if (opts.value) ui_input_set(&input, opts.value);
    return input;
}

void ui_input_free(struct ui_input *input)
{
    if (!input) return;
    ui_widget_free(&input->w);
    ui_str_free(&input->placeholder);
    strbuf_free(&input->buf);
    *input = (struct ui_input) {0};
}

void ui_input_set_panel(struct ui_input *input, struct ui_panel *panel)
{
    assert(ui_widget_valid(&input->w));
    input->w.panel = panel;
}

void ui_input_focus(struct ui_input *input)
{
    assert(input);
    ui_focus_acquire(input->w.panel, input);
}

void ui_input_clear(struct ui_input *input)
{
    assert(input);
    strbuf_clear(&input->buf);
    input->carret = 0;
    ui_input_scroll_update(input);
}

void ui_input_set(struct ui_input *input, const char *str)
{
    assert(input);
    ui_input_set_sanitized(input, make_str_cstr(str));
    input->carret = 0;
    ui_input_scroll_update(input);
}

size_t ui_input_get_str(struct ui_input *input, const char **str)
{
    assert(input && str);
    struct str s = str_trim_left(strbuf_str(&input->buf));
    *str = s.str;
    return s.len;
}

bool ui_input_get_u64(struct ui_input *input, uint64_t *ret)
{
    assert(input && ret);
    return str_parse_u64(str_trim(strbuf_str(&input->buf)), ret);
}

bool ui_input_get_hex(struct ui_input *input, uint64_t *ret)
{
    assert(input && ret);
    return str_parse_hex(str_trim(strbuf_str(&input->buf)), ret);
}

bool ui_input_get_f64(struct ui_input *input, double *ret)
{
    assert(input && ret);
    return str_parse_f64(str_trim(strbuf_str(&input->buf)), ret);
}


// -----------------------------------------------------------------------------
// event
// -----------------------------------------------------------------------------

static void ui_input_place_caret(struct ui_input *input)
{
    struct pos cursor = ev_mouse_pos();
    struct rect inner = ui_input_inner(input);
    unit rel_x = (cursor.x - inner.x) + input->scroll_x;
    input->carret = font_hit_test(
            input->s->font, strbuf_str(&input->buf), make_pos(rel_x, 0));
    ui_input_scroll_update(input);
}

static void ui_input_event_move(struct ui_input *input, int hori)
{
    if (hori > 0)
        input->carret = str_utf8_next(strbuf_str(&input->buf), input->carret);
    if (hori < 0)
        input->carret = str_utf8_prev(strbuf_str(&input->buf), input->carret);
    ui_input_scroll_update(input);
}

static void ui_input_event_text(struct ui_input *input, uint32_t codepoint)
{
    if (str_is_ctrl(codepoint)) return;

    char utf8[4];
    size_t len = str_utf8_encode(codepoint, utf8);
    if (!len) return;
    if (input->max_len && input->buf.len + len > input->max_len) return;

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
    size_t next = str_utf8_next(strbuf_str(&input->buf), input->carret);
    strbuf_erase(&input->buf, input->carret, next - input->carret);
    ui_input_scroll_update(input);
}

static void ui_input_event_backspace(struct ui_input *input)
{
    if (!input->carret) return;
    size_t prev = str_utf8_prev(strbuf_str(&input->buf), input->carret);
    strbuf_erase(&input->buf, prev, input->carret - prev);
    input->carret = prev;
    ui_input_scroll_update(input);
}

static bool ui_input_handle_buttons(struct ui_input *input)
{
    ev_foreach_button(ev) {
        if (ev->button != ev_button_left) continue;

        if (ev->state == ev_state_down) {
            if (ui_widget_hover(input)) {
                ui_focus_acquire(input->w.panel, input);
                ui_input_place_caret(input);
                ui_capture_set(&input->w, ev_button_left);
                ev_consume_button(ev);
            }
            else if (ui_focus_element() == input && !ui_capture_any()) {
                ui_focus_release(input->w.panel, input);
            }
        }
        else if (ev->state == ev_state_up && ui_capture_is(&input->w)) {
            ui_capture_release(&input->w);
            ev_consume_button(ev);
        }
    }
    return false;
}

static bool ui_input_handle_keys(struct ui_input *input)
{
    bool ret = false;
    ev_foreach_key(ev) {
        if (ev->state == ev_state_up) continue;

        switch (ev->c)
        {
        case ev_key_return: { ev_consume_key(ev); ret = true; break; }

        case ev_key_left:  { ev_consume_key(ev); ui_input_event_move(input, -1); break; }
        case ev_key_right: { ev_consume_key(ev); ui_input_event_move(input, 1); break; }

        case ' '...'~': {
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

        case ev_key_delete:    { ev_consume_key(ev); ui_input_event_delete(input); break; }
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
    return ret;
}

bool ui_input_event(struct ui_input *input)
{
    assert(input);
    if (!ui_widget_active(input)) return false;

    (void) ui_input_handle_buttons(input);
    if (ui_focus_element() != input) return false;

    bool ret = ui_input_handle_keys(input);

    ev_foreach_text(ev) {
        ev_consume_text(ev);
        ui_input_event_text(input, ev->codepoint);
    }

    return ret;
}


// -----------------------------------------------------------------------------
// render
// -----------------------------------------------------------------------------

static void ui_input_render_caret(
        const struct ui_input *input, render_layer layer,
        struct rect inner, unit text_y, struct str text)
{
    sys_ts blink = input->s->carret.blink;
    if (blink <= 0) return;

    sys_ts phase = sys_now() / blink;
    engine_wake_at((phase + 1) * blink);
    if ((phase % 2) == 0) return;

    unit caret_x = font_cursor(input->s->font, text, input->carret).x;
    unit line_h = font_metrics(input->s->font).line_h;
    unit cx0 = locus_max(inner.x, inner.x + caret_x - input->scroll_x);
    unit cx1 = locus_min(inner.x + inner.w, inner.x + caret_x - input->scroll_x + 2);
    if (cx1 <= cx0) return;

    unit cy0 = locus_max(inner.y, text_y);
    unit cy1 = locus_min(inner.y + inner.h, text_y + line_h);
    if (cy1 <= cy0) return;

    struct rect carret = {
        .x = cx0,
        .y = cy0,
        .w = cx1 - cx0,
        .h = cy1 - cy0,
    };
    render_rect(layer, carret, (struct render_rect_opts) { .fill = input->s->carret.fg });
}

void ui_input_render(struct ui_input *input)
{
    assert(input);
    if (!input->w.visible) return;
    if (input->w.w <= 0 || input->w.h <= 0) return;

    ui_input_scroll_update(input);
    if (ui_widget_hover(input)) engine_set_cursor(engine_cursor_ibeam);

    const render_layer layer_bg = render_layer_push(3);
    const render_layer layer_fg = layer_bg + 1;
    const render_layer layer_cursor = layer_bg + 2;

    bool focused = (ui_focus_element() == input) && ui_widget_active(input);
    struct rgba bg = input->w.disabled ? input->s->disabled_bg : input->s->bg;
    struct rgba fg = input->w.disabled ? input->s->disabled_fg : input->s->fg;
    struct rgba border = focused ? input->s->border_focus : input->s->border;

    render_rect(layer_bg, input->w.r, (struct render_rect_opts) {
        .fill = bg,
        .stroke = border,
        .stroke_width = 1.0f,
        .radius = input->s->radius,
    });

    struct rect inner = ui_input_inner(input);
    if (inner.w <= 0 || inner.h <= 0) {
        render_layer_pop();
        return;
    }

    unit line_h = font_metrics(input->s->font).line_h;
    unit text_y = input->w.y + (input->w.h - line_h) / 2;
    struct str text = strbuf_str(&input->buf);

    if (text.len) {
        render_clip_push(inner);
        render_text(
                layer_fg, input->s->font,
                make_pos(inner.x - input->scroll_x, text_y), text,
                (struct render_text_opts) { .fg = fg });
        render_clip_pop();
    }
    else if (!ui_str_empty(&input->placeholder)) {
        struct rgba ph_fg = input->w.disabled
            ? input->s->disabled_fg
            : input->s->placeholder;
        render_clip_push(inner);
        render_text(
                layer_fg, input->s->font,
                make_pos(inner.x, text_y), ui_str_str(&input->placeholder),
                (struct render_text_opts) { .fg = ph_fg });
        render_clip_pop();
    }

    if (focused)
        ui_input_render_caret(input, layer_cursor, inner, text_y, text);

    render_layer_pop();
}
