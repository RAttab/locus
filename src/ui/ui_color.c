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
    struct { bool commit, done; } dirty;
    enum ui_color_drag drag;

    struct ui_color *owner;
    struct ui_widget w;
    struct ui_panel panel;
    struct rect rect;
    struct { struct rect anchor, area; } last;

    struct ui_input hex;
    struct ui_slider sliders[4];
    struct mesh mesh;

    struct
    {
        struct rgba v[ui_color_recent_cap];
        size_t len;
    } recent;
} ui_color_pop = {0};

static void ui_color_pop_open(struct ui_color *);
static void ui_color_pop_close(bool commit, bool restore_focus);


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
    s = str_strip_prefix(str_trim(s), str_lit("#"));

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
    for (size_t i = 0; i < ui_color_pop.recent.len; ++i) {
        if (rgba_eq(ui_color_pop.recent.v[i], c)) {
            found = i;
            break;
        }
    }

    size_t limit = (found < ui_color_recent_cap)
        ? found
        : locus_min(ui_color_pop.recent.len, ui_color_recent_cap - 1);
    for (size_t i = limit; i > 0; --i)
        ui_color_pop.recent.v[i] = ui_color_pop.recent.v[i - 1];

    ui_color_pop.recent.v[0] = c;
    if (found == ui_color_recent_cap && ui_color_pop.recent.len < ui_color_recent_cap)
        ui_color_pop.recent.len++;
}

static void ui_color_apply(struct ui_color *c, struct rgba val, bool sync_hsv)
{
    if (!c->alpha) val.a = 255;
    if (sync_hsv) c->hsv = hsv_from_rgb(val);

    if (!rgba_eq(c->value, val)) {
        c->value = val;
        c->changed = true;
        if (ui_color_pop.open && ui_color_pop.owner == c) {
            ui_color_pop.dirty.commit = true;
            ui_color_pop.dirty.done = true;
        }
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
    if (!c->s || !ui_widget_is_visible(c) || c->w.w <= 0 || c->w.h <= 0) return rect_nil();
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

    if (ui_focus_element() != &c->hex.w) {
        char buf[16];
        ui_color_fmt_hex(c->value, c->alpha, buf, sizeof(buf));
        if (!str_eq(strbuf_str(&c->hex.buf), make_str_cstr(buf)))
            ui_input_set(&c->hex, buf);
    }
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
    if (color.a < 255) {
        render_checker(layer_bg, r, (struct render_checker_opts) {
            .a = s->checker.a,
            .b = s->checker.b,
            .cell = (float) s->checker.sz,
            .radius = radius,
        });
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
    return ui_color_intrinsic((const struct ui_color *) w);
}

static void ui_color_op_render(struct ui_widget *w)
{
    ui_color_render((struct ui_color *) w);
}

static void ui_color_op_deactivate(struct ui_widget *w)
{
    struct ui_color *c = (struct ui_color *) w;
    if (ui_color_is_open(c)) ui_color_pop_close(false, false);
    ui_widget_deactivate(&c->hex.w);
    ui_color_sync_inputs(c);
}

static void ui_color_op_detach(struct ui_widget *w)
{
    struct ui_color *c = (struct ui_color *) w;
    ui_layout_detach_widget(&c->hex.w);
}

static void ui_color_op_free(struct ui_widget *w)
{
    ui_color_free((struct ui_color *) w);
}

static const struct ui_widget_ops ui_color_ops = {
    .measure = ui_color_op_measure,
    .render = ui_color_op_render,
    .deactivate = ui_color_op_deactivate,
    .detach = ui_color_op_detach,
    .free = ui_color_op_free,
};

static bool ui_widget_is_color(const struct ui_widget *w)
{
    return w && w->ops == &ui_color_ops;
}


// -----------------------------------------------------------------------------
// palettes
// -----------------------------------------------------------------------------

static constexpr struct rgba ui_color_palette_generic_tbl[] = {
    { 0xFF, 0xFF, 0xFF, 0xFF }, // Pure White
    { 0xF2, 0xE8, 0xD5, 0xFF }, // Warm Ivory
    { 0xD8, 0xC3, 0x9E, 0xFF }, // Parchment
    { 0x8E, 0x95, 0x9E, 0xFF }, // Stone Gray
    { 0x4C, 0x56, 0x6A, 0xFF }, // Slate
    { 0x23, 0x27, 0x30, 0xFF }, // Charcoal
    { 0x00, 0x00, 0x00, 0xFF }, // Black
    { 0x7A, 0x4E, 0x2D, 0xFF }, // Umber Wood

    { 0xD9, 0x48, 0x48, 0xFF }, // Crimson
    { 0xE0, 0x7A, 0x38, 0xFF }, // Rust Orange
    { 0xE5, 0xB8, 0x3B, 0xFF }, // Gold
    { 0x5B, 0x9A, 0x59, 0xFF }, // Moss Green
    { 0x2E, 0x8B, 0x7A, 0xFF }, // Forest Teal
    { 0x3B, 0x82, 0xC4, 0xFF }, // Cobalt Blue
    { 0x6B, 0x5B, 0xB8, 0xFF }, // Royal Indigo
    { 0xA8, 0x4B, 0x8C, 0xFF }, // Plum
};

static constexpr struct rgba ui_color_palette_light_tbl[] = {
    { 0xFF, 0xAE, 0x42, 0xFF }, // Candlelight
    { 0xFF, 0xCC, 0x80, 0xFF }, // Warm Torch
    { 0xFF, 0x7B, 0x29, 0xFF }, // Hearth Flame
    { 0xE8, 0x4A, 0x1C, 0xFF }, // Campfire Ember
    { 0xFF, 0xE0, 0x82, 0xFF }, // Lantern Gold
    { 0xFF, 0xF3, 0xD6, 0xFF }, // Warm Daylight
    { 0xFF, 0xFF, 0xFF, 0xFF }, // Pure White
    { 0xCF, 0xE4, 0xFF, 0xFF }, // Overcast Sky

    { 0x9E, 0xC5, 0xFF, 0xFF }, // Moonlight
    { 0x5C, 0x85, 0xD6, 0xFF }, // Deep Twilight
    { 0x38, 0xE4, 0xFF, 0xFF }, // Arcane Cyan
    { 0x3E, 0xE8, 0x8A, 0xFF }, // Eldritch Emerald
    { 0xA6, 0xF0, 0x38, 0xFF }, // Toxic Lime
    { 0xF2, 0x5C, 0xD6, 0xFF }, // Fey Magenta
    { 0x9B, 0x6B, 0xFF, 0xFF }, // Arcane Violet
    { 0xFF, 0x38, 0x38, 0xFF }, // Crimson Lava
};

static struct
{
    bool set;
    struct rgba v[ui_color_palette_max];
    size_t len;
} ui_color_palettes[ui_color_palette_len] = {0};

void ui_color_set_palette(
        enum ui_color_palette palette, const struct rgba *colors, size_t len)
{
    if (palette <= ui_color_palette_none || palette >= ui_color_palette_len) return;
    if (!colors && len > 0) return;

    size_t n = locus_min(len, ui_color_palette_max);
    ui_color_palettes[palette].set = true;
    ui_color_palettes[palette].len = n;
    if (n > 0) memcpy(ui_color_palettes[palette].v, colors, n * sizeof(*colors));
}

const struct rgba *ui_color_palette_get(enum ui_color_palette palette, size_t *out_len)
{
    if (palette > ui_color_palette_none && palette < ui_color_palette_len &&
        ui_color_palettes[palette].set)
    {
        if (out_len) *out_len = ui_color_palettes[palette].len;
        return ui_color_palettes[palette].len ? ui_color_palettes[palette].v : nullptr;
    }

    switch (palette)
    {
    case ui_color_palette_generic: {
        if (out_len) *out_len = array_len(ui_color_palette_generic_tbl);
        return ui_color_palette_generic_tbl;
    }
    case ui_color_palette_light: {
        if (out_len) *out_len = array_len(ui_color_palette_light_tbl);
        return ui_color_palette_light_tbl;
    }
    case ui_color_palette_none:
    default: {
        if (out_len) *out_len = 0;
        return nullptr;
    }
    }
}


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
        .palette = opts.palette,
        .custom_presets = opts.presets != nullptr,
        .presets = { .v = opts.presets, .len = opts.presets_len },
    };

    if (!c.presets.v && !c.presets.len && opts.palette != ui_color_palette_none)
        c.presets.v = ui_color_palette_get(opts.palette, &c.presets.len);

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
    if (ui_color_pop.open && ui_color_pop.owner == c) {
        ui_color_pop.owner = nullptr;
        ui_color_pop_close(false, false);
    }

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

bool ui_color_is_open_for_panel(const struct ui_panel *panel)
{
    return panel && ui_color_pop.open && ui_color_pop.owner &&
        ui_color_pop.owner->w.panel == panel;
}

struct rect ui_color_popover_rect(void)
{
    return ui_color_pop.open ? ui_color_pop.rect : rect_nil();
}

static void ui_color_event_swatch(struct ui_color *c)
{
    struct rect hit = rect_intersect(ui_color_swatch_rect(c), ui_widget_visible_rect(&c->w));
    if (!ui_widget_activate_rect_event(c, hit)) return;

    if (ui_color_is_open(c)) ui_color_pop_close(true, true);
    else ui_color_pop_open(c);
}

void ui_color_close_for_panel(struct ui_panel *panel)
{
    if (!panel || !ui_color_pop.open || !ui_color_pop.owner) return;
    if (ui_color_pop.owner->w.panel == panel)
        ui_color_pop_close(false, false);
}

enum ui_color_ev ui_color_poll(struct ui_color *c)
{
    assert(c);
    enum ui_color_ev ev = ui_color_ev_none;
    if (c->changed) { ev |= ui_color_ev_changed; c->changed = false; }
    if (c->done)    { ev |= ui_color_ev_done;    c->done = false; }

    if (!ui_widget_active(c)) {
        if (ui_color_is_open(c)) {
            ui_color_pop_close(false, false);
            if (c->done) { ev |= ui_color_ev_done; c->done = false; }
        }
        return ev;
    }

    ui_color_sync_hex_widget(c);
    ui_color_event_swatch(c);
    if (c->done) { ev |= ui_color_ev_done; c->done = false; }

    if (c->show_hex) {
        enum ui_input_ev hev = ui_input_poll(&c->hex);
        if (hev & ui_input_ev_submitted) {
            if (ui_color_commit_hex(c, &c->hex, true)) {
                ev |= ui_color_ev_changed | ui_color_ev_done;
                c->changed = false;
                c->done = false;
            }
        }
        else if (hev & (ui_input_ev_blurred | ui_input_ev_cancelled)) {
            ui_color_sync_inputs(c);
        }
        ui_color_sync_hex_widget(c);
    }

    return ev;
}

static struct rgba ui_color_disabled_fill(struct rgba c)
{
    struct rgba bg = ui_st.bg.ctrl.disabled;
    constexpr uint32_t w = 140U; // ~55% blend toward disabled control bg
    constexpr uint32_t inv = 255U - w;
    return make_rgba(
            (uint8_t) ((c.r * inv + bg.r * w + 127U) / 255U),
            (uint8_t) ((c.g * inv + bg.g * w + 127U) / 255U),
            (uint8_t) ((c.b * inv + bg.b * w + 127U) / 255U),
            c.a);
}

void ui_color_render(struct ui_color *c)
{
    assert(c);
    if (c->w.w <= 0 || c->w.h <= 0) return;

    const struct ui_color_style *s = c->s;
    struct rect sw = ui_color_swatch_rect(c);
    bool hover = ui_widget_hover(c) && ev_mouse_in(sw);
    bool open = ui_color_is_open(c);
    bool focused = (ui_focus_element() == &c->w) && ui_widget_active(c);

    struct rgba border = c->w.disabled
        ? ui_st.border.subtle
        : (focused || open ? s->border.focus : (hover ? s->border.hover : s->border.idle));
    struct rgba fill = c->w.disabled ? ui_color_disabled_fill(c->value) : c->value;

    const render_layer layer_bg = render_layer_push(2);
    ui_color_render_swatch(layer_bg, layer_bg + 1, s, sw, fill, border, s->radius);
    render_layer_pop();

    if (c->show_hex) {
        ui_color_sync_hex_widget(c);
        ui_input_render(&c->hex);
    }
}
