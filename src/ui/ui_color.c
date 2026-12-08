/* ui_color.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// popover state
// -----------------------------------------------------------------------------

constexpr size_t ui_color_recent_cap = 8;

enum ui_color_drag : uint8_t
{
    ui_color_drag_none = 0,
    ui_color_drag_sv,
    ui_color_drag_hue,
    ui_color_drag_alpha,
};

static struct
{
    bool open;
    bool dirty_commit;
    enum ui_color_drag drag;

    struct ui_color *owner;
    struct ui_widget w;
    struct ui_panel panel;
    struct rect rect;

    struct ui_input hex;
    struct ui_slider sliders[4];
    struct mesh mesh;

    struct rgba recent[ui_color_recent_cap];
    size_t recent_len;
} ui_color_pop = {0};

static void ui_color_pop_open(struct ui_color *);
static void ui_color_pop_close(bool commit);


// -----------------------------------------------------------------------------
// hex & color helpers
// -----------------------------------------------------------------------------

static void ui_color_fmt_hex(struct rgba c, bool alpha, char *dst, size_t cap)
{
    if (alpha)
        snprintf(dst, cap, "#%02X%02X%02X%02X", c.r, c.g, c.b, c.a);
    else
        snprintf(dst, cap, "#%02X%02X%02X", c.r, c.g, c.b);
}

static bool ui_color_parse_hex(struct str s, bool alpha, struct rgba *out)
{
    s = str_trim(s);
    if (s.len && s.str[0] == '#') {
        s.str++;
        s.len--;
    }

    if (s.len != 6 && !(alpha && s.len == 8)) return false;

    uint8_t bytes[4] = { 0, 0, 0, 255 };
    for (size_t i = 0; i < s.len / 2; ++i) {
        uint8_t hi = str_charhex(s.str[i * 2]);
        uint8_t lo = str_charhex(s.str[i * 2 + 1]);
        if (hi == 0xFF || lo == 0xFF) return false;
        bytes[i] = (uint8_t) ((hi << 4) | lo);
    }

    *out = make_rgba(bytes[0], bytes[1], bytes[2], alpha ? bytes[3] : 255);
    return true;
}

static void ui_color_sync_inputs(struct ui_color *c)
{
    char buf[16];
    ui_color_fmt_hex(c->value, c->alpha, buf, sizeof(buf));
    if (c->show_hex) ui_input_set(&c->hex, buf);

    if (ui_color_pop.open && ui_color_pop.owner == c) {
        ui_input_set(&ui_color_pop.hex, buf);
        ui_slider_set(&ui_color_pop.sliders[0], (double) c->value.r);
        ui_slider_set(&ui_color_pop.sliders[1], (double) c->value.g);
        ui_slider_set(&ui_color_pop.sliders[2], (double) c->value.b);
        ui_slider_set(&ui_color_pop.sliders[3], (double) c->value.a);
    }
}

static void ui_color_recent_push(struct rgba c)
{
    size_t found = ui_color_recent_cap;
    for (size_t i = 0; i < ui_color_pop.recent_len; ++i) {
        if (rgba_eq(ui_color_pop.recent[i], c)) {
            found = i;
            break;
        }
    }

    size_t limit = (found < ui_color_recent_cap)
        ? found
        : locus_min(ui_color_pop.recent_len, ui_color_recent_cap - 1);
    for (size_t i = limit; i > 0; --i)
        ui_color_pop.recent[i] = ui_color_pop.recent[i - 1];

    ui_color_pop.recent[0] = c;
    if (found == ui_color_recent_cap && ui_color_pop.recent_len < ui_color_recent_cap)
        ui_color_pop.recent_len++;
}

static void ui_color_apply(struct ui_color *c, struct rgba val, bool sync_hsv)
{
    if (!c->alpha) val.a = 255;
    if (sync_hsv) c->hsv = hsv_from_rgb(val);

    if (!rgba_eq(c->value, val)) {
        c->value = val;
        c->changed = true;
        if (ui_color_pop.open && ui_color_pop.owner == c)
            ui_color_pop.dirty_commit = true;
    }
    ui_color_sync_inputs(c);
}

static void ui_color_apply_hsv(struct ui_color *c)
{
    struct rgba rgb = hsv_to_rgb(c->hsv);
    rgb.a = c->alpha ? c->value.a : 255;
    ui_color_apply(c, rgb, false);
}

static bool ui_color_commit_hex(
        struct ui_color *c, struct ui_input *in, bool commit_recent)
{
    const char *str = nullptr;
    size_t len = ui_input_get_str(in, &str);
    struct rgba parsed = {0};
    if (!ui_color_parse_hex(make_str(str, len), c->alpha, &parsed)) {
        ui_color_sync_inputs(c);
        return false;
    }

    if (rgba_eq(c->value, parsed)) {
        ui_color_sync_inputs(c);
        return false;
    }

    ui_color_apply(c, parsed, true);
    if (commit_recent) {
        ui_color_recent_push(c->value);
        c->changed = false;
    }
    return true;
}

struct rect ui_color_swatch_rect(const struct ui_color *c)
{
    assert(c);
    if (!c->s || !c->w.visible || c->w.w <= 0 || c->w.h <= 0) return rect_nil();
    unit sz = locus_min(c->s->swatch_sz, locus_min(c->w.w, c->w.h));
    if (sz <= 0) return rect_nil();
    return make_rect(c->w.x, c->w.y + (c->w.h - sz) / 2, sz, sz);
}

static void ui_color_sync_hex_widget(struct ui_color *c)
{
    if (!c->show_hex) return;
    struct rect sw = ui_color_swatch_rect(c);
    unit x = sw.x + sw.w + c->s->gap;
    unit w = locus_max((c->w.x + c->w.w) - x, (unit) 0);
    ui_widget_sync_child(&c->hex.w, &c->w);
    c->hex.w.r = make_rect(x, c->w.y, w, c->w.h);
}

static void ui_color_render_checker(
        render_layer layer, struct rect r, unit cell, struct rgba a, struct rgba b)
{
    if (r.w <= 0 || r.h <= 0 || cell <= 0) return;

    render_clip_push(r);
    render_rect(layer, r, (struct render_rect_opts) { .fill = b });
    for (unit y = 0; y < r.h; y += cell) {
        unit row = (y / cell) & 1;
        for (unit x = row * cell; x < r.w; x += cell * 2) {
            render_rect(layer, make_rect(r.x + x, r.y + y, cell, cell),
                    (struct render_rect_opts) { .fill = a });
        }
    }
    render_clip_pop();
}

static void ui_color_render_swatch(
        render_layer layer_bg,
        render_layer layer_fg,
        const struct ui_color_style *s,
        struct rect r,
        struct rgba color,
        struct rgba border,
        float radius)
{
    if (r.w <= 0 || r.h <= 0) return;
    if (color.a < 255 && r.w > 2 && r.h > 2) {
        struct rect inner = ui_rect_inset(r, make_dim(1, 1));
        ui_color_render_checker(layer_bg, inner, s->checker_sz, s->checker_a, s->checker_b);
    }
    render_rect(layer_fg, r, (struct render_rect_opts) {
        .fill = color,
        .stroke = border,
        .stroke_width = 1.0f,
        .radius = radius,
    });
}


// -----------------------------------------------------------------------------
// widget ops
// -----------------------------------------------------------------------------

static struct dim ui_color_intrinsic(const struct ui_color *c)
{
    unit w = c->s->swatch_sz;
    if (c->show_hex) w += c->s->gap + c->hex.w.size.w;
    return make_dim(w, c->s->swatch_sz);
}

static struct dim ui_color_op_measure(const struct ui_widget *w, struct dim)
{
    const struct ui_color *c = (const struct ui_color *) w;
    struct dim intr = ui_color_intrinsic(c);
    return make_dim(
            w->size.w != ui_layout_inf ? w->size.w : intr.w,
            w->size.h != ui_layout_inf ? w->size.h : intr.h);
}

static void ui_color_op_render(struct ui_widget *w)
{
    ui_color_render((struct ui_color *) w);
}

static void ui_color_op_deactivate(struct ui_widget *w)
{
    struct ui_color *c = (struct ui_color *) w;
    if (ui_color_is_open(c)) ui_color_pop_close(false);
    ui_capture_release(&c->hex.w);
    ui_focus_forget(&c->hex.w);
}

static void ui_color_op_free(struct ui_widget *w)
{
    ui_color_free((struct ui_color *) w);
}

static const struct ui_widget_ops ui_color_ops = {
    .measure = ui_color_op_measure,
    .render = ui_color_op_render,
    .deactivate = ui_color_op_deactivate,
    .free = ui_color_op_free,
};


// -----------------------------------------------------------------------------
// color
// -----------------------------------------------------------------------------

struct ui_color ui_color_new(struct ui_color_opts opts)
{
    const struct ui_color_style *s = opts.style ? opts.style : &ui_st.color;
    assert(s);
    assert(opts.presets || !opts.presets_len);

    struct rgba val = opts.value;
    if (!opts.alpha) val.a = 255;

    struct ui_color c = {
        .s = s,
        .value = val,
        .hsv = hsv_from_rgb(val),
        .alpha = opts.alpha,
        .show_hex = opts.show_hex,
        .presets = opts.presets,
        .presets_len = opts.presets_len,
    };

    if (c.show_hex) {
        c.hex = ui_input(.mono = true, .max_len = c.alpha ? 9 : 7);
        ui_color_sync_inputs(&c);
    }

    c.w = make_ui_widget(ui_color_intrinsic(&c));
    c.w.tabbable = true;
    c.w.ops = &ui_color_ops;
    c.w.id = opts.id;
    c.w.tooltip = opts.tooltip ? ui_str_c(opts.tooltip) : ui_str_nil();
    return c;
}

void ui_color_free(struct ui_color *c)
{
    if (!c) return;
    if (ui_color_pop.open && ui_color_pop.owner == c)
        ui_color_pop_close(false);

    ui_input_free(&c->hex);
    ui_widget_free(&c->w);
    *c = (struct ui_color) {0};
}

struct rgba ui_color_value(const struct ui_color *c)
{
    assert(c);
    return c->value;
}

void ui_color_set(struct ui_color *c, struct rgba value)
{
    assert(c);
    if (!c->alpha) value.a = 255;
    c->value = value;
    c->hsv = hsv_from_rgb(value);
    ui_color_sync_inputs(c);
}

bool ui_color_is_open(const struct ui_color *c)
{
    if (!ui_color_pop.open) return false;
    return c ? (ui_color_pop.owner == c) : true;
}

struct rect ui_color_popover_rect(void)
{
    return ui_color_pop.open ? ui_color_pop.rect : rect_nil();
}

static void ui_color_event_swatch(struct ui_color *c)
{
    struct rect sw = ui_color_swatch_rect(c);
    bool toggle = false;

    ev_foreach_button(ev) {
        if (ev->button != ev_button_left) continue;
        if (ev->state == ev_state_down) {
            if (!ui_widget_hover(c) || !ev_mouse_in(sw)) continue;
            c->w.pressed = true;
            ui_capture_set(&c->w, ev_button_left);
            ev_consume_button(ev);
        }
        else if (ev->state == ev_state_up && ui_capture_is(&c->w)) {
            bool hit = ev_mouse_in(sw);
            ui_capture_release(&c->w);
            ev_consume_button(ev);
            if (hit) toggle = true;
        }
    }

    if (ui_focus_element() == &c->w &&
        (ev_key_press(ev_key_return, ev_mods_nil) ||
         ev_key_press(ev_key_space, ev_mods_nil))) {
        toggle = true;
    }

    if (!toggle) return;
    if (ui_color_is_open(c)) ui_color_pop_close(true);
    else ui_color_pop_open(c);
}

bool ui_color_event(struct ui_color *c)
{
    assert(c);
    bool changed = c->changed;
    c->changed = false;

    if (!ui_widget_active(c)) {
        if (ui_color_is_open(c)) ui_color_pop_close(false);
        return changed;
    }

    ui_color_sync_hex_widget(c);
    ui_color_event_swatch(c);

    if (c->show_hex && ui_input_event(&c->hex) &&
        ui_color_commit_hex(c, &c->hex, true)) {
        changed = true;
    }

    return changed;
}

void ui_color_render(struct ui_color *c)
{
    assert(c);
    if (!c->w.visible || c->w.w <= 0 || c->w.h <= 0) return;

    const struct ui_color_style *s = c->s;
    struct rect sw = ui_color_swatch_rect(c);
    bool hover = ui_widget_hover(c) && ev_mouse_in(sw);
    bool open = ui_color_is_open(c);
    bool focused = (ui_focus_element() == &c->w) && ui_widget_active(c);

    struct rgba border = c->w.disabled
        ? ui_st.rgba.border.subtle
        : (focused || open ? s->border_focus : (hover ? s->border_hover : s->border));

    const render_layer layer_bg = render_layer_push(2);
    ui_color_render_swatch(layer_bg, layer_bg + 1, s, sw, c->value, border, s->radius);
    render_layer_pop();

    if (c->show_hex) {
        ui_color_sync_hex_widget(c);
        ui_input_render(&c->hex);
    }
}
