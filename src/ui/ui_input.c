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
    return ui_input_default_dim(input->s, input->max_len);
}

static void ui_input_op_render(struct ui_widget *w)
{
    ui_input_render((struct ui_input *) w);
}

static void ui_input_op_deactivate(struct ui_widget *w)
{
    struct ui_input *input = (struct ui_input *) w;
    input->was_focused = false;
}

static void ui_input_op_free(struct ui_widget *w)
{
    ui_input_free((struct ui_input *) w);
}

static const struct ui_widget_ops ui_input_ops = {
    .measure = ui_input_op_measure,
    .render = ui_input_op_render,
    .deactivate = ui_input_op_deactivate,
    .free = ui_input_op_free,
};

static unit ui_input_suffix_reserve(const struct ui_input *input, unit inner_w, struct dim *out_dim)
{
    if (out_dim) *out_dim = make_dim(0, 0);
    if (ui_str_empty(&input->suffix) || inner_w <= 0) return 0;

    struct dim sd = font_measure(ui_st.font.small, ui_str_str(&input->suffix));
    unit reserve = sd.w + ui_gap_xs;
    if (sd.w <= 0 || inner_w <= reserve + 12) return 0;
    if (out_dim) *out_dim = sd;
    return reserve;
}

static void ui_input_scroll_update(struct ui_input *input)
{
    unit full_w = locus_max(input->w.w - (2 * input->s->pad.w), (unit) 0);
    unit inner_w = locus_max(full_w - ui_input_suffix_reserve(input, full_w, nullptr), (unit) 0);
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

static bool ui_input_insert_sanitized(struct ui_input *input, struct str s)
{
    if (!s.len) return false;

    size_t start_len = input->buf.len;
    strbuf_reserve(&input->buf, input->buf.len + s.len + 1);
    const char *it = s.str;
    const char *end = s.str + s.len;
    while (it < end) {
        uint32_t cp = str_utf8_decode(&it, end);
        if (str_is_ctrl(cp)) continue;
        size_t len = str_utf8_len(cp);
        if (!len) continue;
        if (input->max_len && input->buf.len + len > input->max_len) break;
        input->carret += strbuf_insert_utf8(&input->buf, input->carret, cp);
    }
    return input->buf.len != start_len;
}

static void ui_input_set_text(struct ui_input *input, struct str s, bool to_end)
{
    strbuf_clear(&input->buf);
    input->carret = 0;
    ui_input_insert_sanitized(input, s);
    input->carret = to_end ? input->buf.len : 0;
    input->anchor = input->carret;
    ui_input_scroll_update(input);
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
        .suffix = opts.suffix ? ui_str_c(opts.suffix) : ui_str_nil(),
        .max_len = opts.max_len,
    };
    input.w.tabbable = true;
    input.w.text_input = true;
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
    ui_str_free(&input->suffix);
    strbuf_free(&input->buf);
    *input = (struct ui_input) {0};
}

void ui_input_set_suffix(struct ui_input *input, const char *suffix)
{
    assert(input);
    ui_str_free(&input->suffix);
    input->suffix = suffix ? ui_str_c(suffix) : ui_str_nil();
    ui_input_scroll_update(input);
}

void ui_input_focus(struct ui_input *input)
{
    assert(input);
    ui_focus_acquire(input->w.panel, input);
    input->was_focused = (ui_focus_element() == &input->w);
}

void ui_input_clear(struct ui_input *input)
{
    assert(input);
    strbuf_clear(&input->buf);
    input->carret = 0;
    input->anchor = 0;
    ui_input_scroll_update(input);
}

void ui_input_set_str(struct ui_input *input, struct str s)
{
    assert(input);
    ui_input_set_text(input, s, false);
}

void ui_input_set_end_str(struct ui_input *input, struct str s)
{
    assert(input);
    ui_input_set_text(input, s, true);
}

void ui_input_set(struct ui_input *input, const char *str)
{
    ui_input_set_str(input, make_str_cstr(str));
}

void ui_input_set_end(struct ui_input *input, const char *str)
{
    ui_input_set_end_str(input, make_str_cstr(str));
}

void ui_input_setf(struct ui_input *input, const char *fmt, ...)
{
    assert(input && fmt);
    locus_cleanup(strbuf_free) struct strbuf tmp = {0};
    va_list args;
    va_start(args, fmt);
    (void) strbuf_vsetf(&tmp, fmt, args);
    va_end(args);
    ui_input_set_end_str(input, strbuf_str(&tmp));
}

bool ui_input_sync(struct ui_input *input, struct str s)
{
    assert(input);
    if (ui_focus_element() == &input->w) return false;
    if (str_eq(strbuf_str(&input->buf), s)) return false;
    ui_input_set_str(input, s);
    return true;
}

bool ui_input_sync_cstr(struct ui_input *input, const char *str)
{
    return ui_input_sync(input, make_str_cstr(str));
}

bool ui_input_syncf(struct ui_input *input, const char *fmt, ...)
{
    assert(input && fmt);
    if (ui_focus_element() == &input->w) return false;

    locus_cleanup(strbuf_free) struct strbuf tmp = {0};
    va_list args;
    va_start(args, fmt);
    (void) strbuf_vsetf(&tmp, fmt, args);
    va_end(args);
    return ui_input_sync(input, strbuf_str(&tmp));
}

void ui_input_select_all(struct ui_input *input)
{
    assert(input);
    input->anchor = 0;
    input->carret = input->buf.len;
    ui_input_scroll_update(input);
}

struct str ui_input_str(const struct ui_input *input)
{
    assert(input);
    return str_trim(strbuf_str(&input->buf));
}

size_t ui_input_get_str(const struct ui_input *input, const char **str)
{
    assert(input && str);
    struct str s = str_trim_left(strbuf_str(&input->buf));
    *str = s.str;
    return s.len;
}

bool ui_input_get_i64(const struct ui_input *input, int64_t *ret)
{
    assert(input && ret);
    *ret = 0;

    struct str s = ui_input_str(input);
    if (s.len > 1 && s.str[0] == '+') {
        if (!str_is_digit(s.str[1])) return false;
        s = str_drop_head(s, 1);
    }
    return str_parse_i64(s, ret);
}

bool ui_input_get_i32(const struct ui_input *input, int32_t *ret)
{
    assert(input && ret);
    *ret = 0;

    int64_t val = 0;
    if (!ui_input_get_i64(input, &val) || val < INT32_MIN || val > INT32_MAX)
        return false;
    *ret = (int32_t) val;
    return true;
}

bool ui_input_get_u64(const struct ui_input *input, uint64_t *ret)
{
    assert(input && ret);
    return str_parse_u64(ui_input_str(input), ret);
}

bool ui_input_get_u32(const struct ui_input *input, uint32_t *ret)
{
    assert(input && ret);
    *ret = 0;

    uint64_t val = 0;
    if (!ui_input_get_u64(input, &val) || val > UINT32_MAX)
        return false;
    *ret = (uint32_t) val;
    return true;
}

bool ui_input_get_hex(const struct ui_input *input, uint64_t *ret)
{
    assert(input && ret);
    return str_parse_hex(ui_input_str(input), ret);
}

bool ui_input_get_f64(const struct ui_input *input, double *ret)
{
    assert(input && ret);
    return str_parse_f64(ui_input_str(input), ret);
}

bool ui_input_get_f32(const struct ui_input *input, float *ret)
{
    assert(input && ret);
    *ret = 0.0f;

    double val = 0.0;
    if (!ui_input_get_f64(input, &val)) return false;

    float f = (float) val;
    if (!isfinite(f)) return false;
    *ret = f;
    return true;
}


// -----------------------------------------------------------------------------
// selection & event
// -----------------------------------------------------------------------------

static bool ui_input_sel_range(const struct ui_input *input, size_t *lo, size_t *hi)
{
    size_t a = locus_min(input->anchor, input->buf.len);
    size_t b = locus_min(input->carret, input->buf.len);
    if (lo) *lo = locus_min(a, b);
    if (hi) *hi = locus_max(a, b);
    return a != b;
}

static bool ui_input_delete_sel(struct ui_input *input)
{
    size_t lo = 0, hi = 0;
    if (!ui_input_sel_range(input, &lo, &hi)) return false;

    strbuf_erase(&input->buf, lo, hi - lo);
    input->carret = lo;
    input->anchor = lo;
    return true;
}

static uint8_t ui_input_char_class(uint32_t cp)
{
    if (cp == ' ' || cp == '\t') return 0;
    bool is_word = (cp >= '0' && cp <= '9') ||
        (cp >= 'a' && cp <= 'z') ||
        (cp >= 'A' && cp <= 'Z') ||
        cp == '_' || cp == '.' || cp >= 0x80;
    return is_word ? 1 : 2;
}

static void ui_input_select_word(struct ui_input *input, size_t pos)
{
    struct str text = strbuf_str(&input->buf);
    if (!text.len) {
        input->anchor = 0;
        input->carret = 0;
        return;
    }
    if (pos >= text.len) pos = str_utf8_prev(text, text.len);

    const char *end = text.str + text.len;
    const char *p = text.str + pos;
    uint8_t cls = ui_input_char_class(str_utf8_decode(&p, end));

    size_t lo = pos;
    while (lo > 0) {
        size_t prev = str_utf8_prev(text, lo);
        const char *q = text.str + prev;
        if (ui_input_char_class(str_utf8_decode(&q, end)) != cls) break;
        lo = prev;
    }

    size_t hi = (size_t) (p - text.str);
    while (hi < text.len) {
        const char *q = text.str + hi;
        if (ui_input_char_class(str_utf8_decode(&q, end)) != cls) break;
        hi = (size_t) (q - text.str);
    }

    input->anchor = lo;
    input->carret = hi;
}

static size_t ui_input_hit_pos(const struct ui_input *input, bool clamp_suffix)
{
    struct pos cursor = ev_mouse_pos();
    struct rect inner = ui_rect_inset(input->w.r, input->s->pad);
    unit cx = cursor.x;
    if (clamp_suffix) {
        unit suf_res = ui_input_suffix_reserve(input, inner.w, nullptr);
        if (suf_res > 0) cx = locus_min(cx, inner.x + inner.w - suf_res);
    }
    unit rel_x = (cx - inner.x) + input->scroll_x;
    return font_hit_test(input->s->font, strbuf_str(&input->buf), make_pos(rel_x, 0));
}

static void ui_input_event_move(struct ui_input *input, int hori, bool extend)
{
    size_t lo = 0, hi = 0;
    if (!extend && ui_input_sel_range(input, &lo, &hi)) {
        input->carret = hori < 0 ? lo : hi;
        input->anchor = input->carret;
        ui_input_scroll_update(input);
        return;
    }

    if (hori > 0)
        input->carret = str_utf8_next(strbuf_str(&input->buf), input->carret);
    if (hori < 0)
        input->carret = str_utf8_prev(strbuf_str(&input->buf), input->carret);
    if (!extend) input->anchor = input->carret;
    ui_input_scroll_update(input);
}

static bool ui_input_event_text(struct ui_input *input, uint32_t codepoint)
{
    if (str_is_ctrl(codepoint)) return false;
    size_t len = str_utf8_len(codepoint);
    if (!len) return false;

    size_t lo = 0, hi = 0;
    (void) ui_input_sel_range(input, &lo, &hi);
    if (input->max_len && (input->buf.len - (hi - lo)) + len > input->max_len) return false;

    ui_input_delete_sel(input);
    input->carret += strbuf_insert_utf8(&input->buf, input->carret, codepoint);
    input->anchor = input->carret;
    ui_input_scroll_update(input);
    return true;
}

static void ui_input_event_copy(struct ui_input *input)
{
    size_t lo = 0, hi = 0;
    if (ui_input_sel_range(input, &lo, &hi))
        ui_clipboard_copy(input->buf.str + lo, hi - lo);
    else
        ui_clipboard_copy(strbuf_cstr(&input->buf), input->buf.len);
}

static bool ui_input_event_cut(struct ui_input *input)
{
    ui_input_event_copy(input);
    if (ui_input_delete_sel(input)) {
        ui_input_scroll_update(input);
        return true;
    }
    if (!input->buf.len) return false;
    ui_input_clear(input);
    return true;
}

static bool ui_input_event_paste(struct ui_input *input)
{
    struct str s = ui_clipboard_get();
    if (!s.len) return false;

    bool mutated = ui_input_delete_sel(input);
    mutated |= ui_input_insert_sanitized(input, s);
    if (!mutated) return false;

    input->anchor = input->carret;
    ui_input_scroll_update(input);
    return true;
}

static bool ui_input_event_delete(struct ui_input *input)
{
    if (ui_input_delete_sel(input)) {
        ui_input_scroll_update(input);
        return true;
    }
    if (input->carret >= input->buf.len) return false;
    size_t next = str_utf8_next(strbuf_str(&input->buf), input->carret);
    strbuf_erase(&input->buf, input->carret, next - input->carret);
    input->anchor = input->carret;
    ui_input_scroll_update(input);
    return true;
}

static bool ui_input_event_backspace(struct ui_input *input)
{
    if (ui_input_delete_sel(input)) {
        ui_input_scroll_update(input);
        return true;
    }
    if (!input->carret) return false;
    size_t prev = str_utf8_prev(strbuf_str(&input->buf), input->carret);
    strbuf_erase(&input->buf, prev, input->carret - prev);
    input->carret = prev;
    input->anchor = prev;
    ui_input_scroll_update(input);
    return true;
}

static void ui_input_drag_update(struct ui_input *input)
{
    unit mx = ev_mouse_pos().x;
    if (mx == input->drag_x) return;
    input->drag_x = mx;
    input->carret = ui_input_hit_pos(input, false);
    ui_input_scroll_update(input);
}

static void ui_input_press(struct ui_input *input, const struct ev_button *ev)
{
    ui_focus_acquire(input->w.panel, input);
    size_t pos = ui_input_hit_pos(input, true);
    if (ev->clicks >= 3) {
        input->anchor = 0;
        input->carret = input->buf.len;
    }
    else if (ev->clicks == 2) {
        ui_input_select_word(input, pos);
    }
    else {
        input->carret = pos;
        if (!ev_mods_has(ev->mods, ev_mods_shift)) input->anchor = pos;
        input->drag_x = ev_mouse_pos().x;
        ui_capture_set(&input->w, ev_button_left);
    }
    ui_input_scroll_update(input);
    ev_consume_button(ev);
}

static void ui_input_handle_buttons(struct ui_input *input)
{
    ev_foreach_button(ev) {
        if (ev->button != ev_button_left) continue;

        if (ev->state == ev_state_down) {
            if (ui_widget_hover(input)) {
                ui_input_press(input, ev);
            }
            else if (ui_focus_element() == input && !ui_capture_any()) {
                input->anchor = input->carret;
                ui_focus_clear(input);
            }
        }
        else if (ev->state == ev_state_up && ui_capture_is(&input->w)) {
            ui_input_drag_update(input);
            ui_capture_release(&input->w);
            ev_consume_button(ev);
        }
    }

    if (ui_capture_is(&input->w))
        ui_input_drag_update(input);
}

static enum ui_input_ev ui_input_ctrl_key(struct ui_input *input, const struct ev_key *ev)
{
    if (ev_mods_allows(ev->mods, ev_mods_shift | ev_mods_caps_lock)) {
        ev_consume_key(ev);
        return ui_input_ev_none;
    }
    if (!ev_mods_has(ev->mods, ev_mods_ctrl) ||
        !ev_mods_allows(ev->mods, ev_mods_ctrl | ev_mods_caps_lock)) {
        return ui_input_ev_none;
    }

    switch (ev->c)
    {
    case 'a': { ev_consume_key(ev); ui_input_select_all(input); break; }
    case 'c': { ev_consume_key(ev); ui_input_event_copy(input); break; }
    case 'v': {
        ev_consume_key(ev);
        if (ui_input_event_paste(input)) return ui_input_ev_changed;
        break;
    }
    case 'x': {
        ev_consume_key(ev);
        if (ui_input_event_cut(input)) return ui_input_ev_changed;
        break;
    }
    default:  { break; }
    }
    return ui_input_ev_none;
}

static enum ui_input_ev ui_input_handle_key(struct ui_input *input, const struct ev_key *ev)
{
    if (ev->c >= ' ' && ev->c <= '~')
        return ui_input_ctrl_key(input, ev);

    bool shift = ev_mods_has(ev->mods, ev_mods_shift);
    switch (ev->c)
    {
    case ev_key_escape: {
        if (ev_mods_eq(ev->mods, ev_mods_nil) && !ui_overlay_active()) {
            ev_consume_key(ev);
            ui_focus_clear(input);
            return ui_input_ev_cancelled;
        }
        break;
    }
    case ev_key_return:    { ev_consume_key(ev); return ui_input_ev_submitted; }
    case ev_key_left:      { ev_consume_key(ev); ui_input_event_move(input, -1, shift); break; }
    case ev_key_right:     { ev_consume_key(ev); ui_input_event_move(input, 1, shift); break; }
    case ev_key_delete: {
        ev_consume_key(ev);
        if (ui_input_event_delete(input)) return ui_input_ev_changed;
        break;
    }
    case ev_key_backspace: {
        ev_consume_key(ev);
        if (ui_input_event_backspace(input)) return ui_input_ev_changed;
        break;
    }
    case ev_key_up:
    case ev_key_home: {
        ev_consume_key(ev);
        input->carret = 0;
        if (!shift) input->anchor = 0;
        ui_input_scroll_update(input);
        break;
    }
    case ev_key_down:
    case ev_key_end: {
        ev_consume_key(ev);
        input->carret = input->buf.len;
        if (!shift) input->anchor = input->carret;
        ui_input_scroll_update(input);
        break;
    }
    default: { break; }
    }
    return ui_input_ev_none;
}

static enum ui_input_ev ui_input_handle_keys(struct ui_input *input)
{
    enum ui_input_ev res = ui_input_ev_none;
    ev_foreach_key(ev) {
        if (ev->state == ev_state_up) continue;
        res |= ui_input_handle_key(input, ev);
        if (ui_focus_element() != input) break;
    }
    return res;
}

enum ui_input_ev ui_input_poll(struct ui_input *input)
{
    assert(input);
    if (!ui_widget_active(input)) {
        input->was_focused = false;
        return ui_input_ev_none;
    }

    ui_input_handle_buttons(input);

    enum ui_input_ev res = ui_input_ev_none;
    if (ui_focus_element() == input) {
        res |= ui_input_handle_keys(input);
        if (ui_focus_element() == input) {
            ev_foreach_text(ev) {
                ev_consume_text(ev);
                if (ui_input_event_text(input, ev->codepoint))
                    res |= ui_input_ev_changed;
            }
        }
    }

    if (input->was_focused && ui_focus_element() != &input->w &&
        !(res & ui_input_ev_cancelled)) {
        res |= ui_input_ev_blurred;
        input->anchor = input->carret;
    }
    input->was_focused = (ui_focus_element() == &input->w);
    return res;
}


// -----------------------------------------------------------------------------
// render
// -----------------------------------------------------------------------------

static void ui_input_render_sel(
        const struct ui_input *input, render_layer layer,
        struct rect inner, unit text_y, struct str text)
{
    size_t lo = 0, hi = 0;
    if (!ui_input_sel_range(input, &lo, &hi)) return;

    unit x0 = font_cursor(input->s->font, text, lo).x;
    unit x1 = font_cursor(input->s->font, text, hi).x;
    unit line_h = font_metrics(input->s->font).line_h;
    struct rect sel = rect_intersect(
            inner, make_rect(inner.x + x0 - input->scroll_x, text_y, x1 - x0, line_h));
    if (sel.w <= 0 || sel.h <= 0) return;

    render_rect(layer, sel, (struct render_rect_opts) { .fill = input->s->select });
}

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
    struct rect carret = rect_intersect(
            inner, make_rect(inner.x + caret_x - input->scroll_x, text_y, 2, line_h));
    if (carret.w <= 0 || carret.h <= 0) return;

    render_rect(layer, carret, (struct render_rect_opts) { .fill = input->s->carret.fg });
}

void ui_input_render(struct ui_input *input)
{
    assert(input);
    if (input->w.w <= 0 || input->w.h <= 0) return;

    ui_input_scroll_update(input);
    if (ui_widget_hover(input) || ui_capture_is(&input->w))
        engine_set_cursor(engine_cursor_ibeam);

    const render_layer layer_bg = render_layer_push(4);
    const render_layer layer_sel = layer_bg + 1;
    const render_layer layer_fg = layer_bg + 2;
    const render_layer layer_cursor = layer_bg + 3;

    bool focused = (ui_focus_element() == input) && ui_widget_active(input);
    struct rgba bg = input->w.disabled ? input->s->disabled.bg : input->s->bg;
    struct rgba fg = input->w.disabled ? input->s->disabled.fg : input->s->fg;
    struct rgba border = focused ? input->s->border.focus : input->s->border.idle;

    render_rect(layer_bg, input->w.r, (struct render_rect_opts) {
        .fill = bg,
        .stroke = border,
        .stroke_width = 1.0f,
        .radius = input->s->radius,
    });

    struct rect inner = ui_rect_inset(input->w.r, input->s->pad);
    if (inner.w <= 0 || inner.h <= 0) {
        render_layer_pop();
        return;
    }

    struct dim suf_dim = {0};
    unit suf_res = ui_input_suffix_reserve(input, inner.w, &suf_dim);
    struct rect text_inner = inner;
    text_inner.w = locus_max(inner.w - suf_res, (unit) 0);

    unit line_h = font_metrics(input->s->font).line_h;
    unit text_y = input->w.y + (input->w.h - line_h) / 2;
    struct str text = strbuf_str(&input->buf);

    if (text.len) {
        if (focused) ui_input_render_sel(input, layer_sel, text_inner, text_y, text);
        render_clip_push(text_inner);
        render_text(
                layer_fg, input->s->font,
                make_pos(text_inner.x - input->scroll_x, text_y), text,
                (struct render_text_opts) { .fg = fg });
        render_clip_pop();
    }
    else if (!ui_str_empty(&input->placeholder)) {
        struct rgba ph_fg = input->w.disabled
            ? input->s->disabled.fg
            : input->s->placeholder;
        ui_widget_render_text_clipped(
                layer_fg, input->s->font, text_inner, ui_str_str(&input->placeholder), ph_fg);
    }

    if (suf_res > 0) {
        struct rgba suf_fg = input->w.disabled
            ? input->s->disabled.fg
            : input->s->placeholder;
        unit suf_y = input->w.y + (input->w.h - suf_dim.h) / 2;
        render_clip_push(inner);
        render_text(
                layer_fg, ui_st.font.small,
                make_pos(inner.x + inner.w - suf_dim.w, suf_y),
                ui_str_str(&input->suffix),
                (struct render_text_opts) { .fg = suf_fg });
        render_clip_pop();
    }

    if (focused)
        ui_input_render_caret(input, layer_cursor, text_inner, text_y, text);

    render_layer_pop();
}
