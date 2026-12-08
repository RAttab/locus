/* ui_color.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// popover state
// -----------------------------------------------------------------------------

constexpr size_t ui_color_recent_cap = 8;
constexpr size_t ui_color_sv_grid = 8;

enum ui_color_drag : uint8_t
{
    ui_color_drag_none = 0,
    ui_color_drag_sv,
    ui_color_drag_hue,
    ui_color_drag_alpha,
};

struct ui_color_pop_rects
{
    struct rect sv, hue, alpha;
    struct rect preview, hex;
    struct rect sliders[4];
    struct pos presets_pos, recent_pos;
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

static int ui_color_hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

static bool ui_color_parse_hex(struct str s, bool alpha, struct rgba *out)
{
    s = str_trim_left(s);
    while (s.len && str_is_space(s.str[s.len - 1])) s.len--;
    if (s.len && s.str[0] == '#') {
        s.str++;
        s.len--;
    }

    if (s.len != 6 && !(alpha && s.len == 8)) return false;

    uint8_t bytes[4] = { 0, 0, 0, 255 };
    for (size_t i = 0; i < s.len / 2; ++i) {
        int hi = ui_color_hex_digit(s.str[i * 2]);
        int lo = ui_color_hex_digit(s.str[i * 2 + 1]);
        if (hi < 0 || lo < 0) return false;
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

static struct rect ui_color_swatch_rect(const struct ui_color *c)
{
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
    c->hex.w.panel = c->w.panel;
    c->hex.w.tree = c->w.tree;
    c->hex.w.visible = c->w.visible;
    c->hex.w.disabled = c->w.disabled;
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
        struct rect inner = make_rect(r.x + 1, r.y + 1, r.w - 2, r.h - 2);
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

static void ui_color_pop_close(bool commit);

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
// popover layout & mesh
// -----------------------------------------------------------------------------

static struct dim ui_color_pop_measure(const struct ui_color *c)
{
    const struct ui_color_style *s = c->s;
    unit gap = ui_st.gap.md;
    unit w = s->pop_sv_w + s->pop_pad.w * 2;
    unit h = s->pop_pad.h * 2 + s->pop_sv_h + gap + s->pop_bar_h + gap;
    if (c->alpha) h += s->pop_bar_h + gap;
    h += s->swatch_sz + gap + ui_st.metric.row_h + gap + s->pop_preset_sz;

    if (c->presets && c->presets_len > 0) {
        size_t rows = (c->presets_len + ui_color_recent_cap - 1) / ui_color_recent_cap;
        h += (unit) rows * s->pop_preset_sz + (unit) (rows - 1) * ui_st.gap.sm + gap;
    }

    return make_dim(w, h);
}

static struct ui_color_pop_rects ui_color_pop_layout(const struct ui_color *c)
{
    const struct ui_color_style *s = c->s;
    struct rect pr = ui_color_pop.rect;
    unit x = pr.x + s->pop_pad.w;
    unit y = pr.y + s->pop_pad.h;
    unit w = s->pop_sv_w;
    unit gap = ui_st.gap.md;

    struct ui_color_pop_rects lo = {0};
    lo.sv = make_rect(x, y, w, s->pop_sv_h);
    y += s->pop_sv_h + gap;

    lo.hue = make_rect(x, y, w, s->pop_bar_h);
    y += s->pop_bar_h + gap;

    if (c->alpha) {
        lo.alpha = make_rect(x, y, w, s->pop_bar_h);
        y += s->pop_bar_h + gap;
    }

    lo.preview = make_rect(x, y, s->swatch_sz, s->swatch_sz);
    lo.hex = make_rect(x + s->swatch_sz + gap, y, w - s->swatch_sz - gap, s->swatch_sz);
    y += s->swatch_sz + gap;

    size_t n_ch = c->alpha ? 4 : 3;
    unit s_gap = ui_st.gap.sm;
    unit sw = (w - (unit) (n_ch - 1) * s_gap) / (unit) n_ch;
    for (size_t i = 0; i < n_ch; ++i) {
        unit sx = x + (unit) i * (sw + s_gap);
        unit rw = (i + 1 == n_ch) ? (x + w - sx) : sw;
        lo.sliders[i] = make_rect(sx, y, rw, ui_st.metric.row_h);
    }
    y += ui_st.metric.row_h + gap;

    if (c->presets && c->presets_len > 0) {
        lo.presets_pos = make_pos(x, y);
        size_t rows = (c->presets_len + ui_color_recent_cap - 1) / ui_color_recent_cap;
        y += (unit) rows * s->pop_preset_sz + (unit) (rows - 1) * ui_st.gap.sm + gap;
    }

    lo.recent_pos = make_pos(x, y);
    return lo;
}

static struct rect ui_color_swatch_slot(struct pos origin, size_t ix, unit sz)
{
    size_t col = ix % ui_color_recent_cap;
    size_t row = ix / ui_color_recent_cap;
    return make_rect(
            origin.x + (unit) col * (sz + ui_st.gap.sm),
            origin.y + (unit) row * (sz + ui_st.gap.sm),
            sz, sz);
}

static void ui_color_push_quad_elems(struct mesh *m, uint32_t tl, uint32_t tr, uint32_t bl, uint32_t br)
{
    arr_push(&m->elems, tl);
    arr_push(&m->elems, tr);
    arr_push(&m->elems, br);
    arr_push(&m->elems, tl);
    arr_push(&m->elems, br);
    arr_push(&m->elems, bl);
}

static void ui_color_build_sv_mesh(struct mesh *m, struct rect r, float hue)
{
    mesh_clear(m);
    size_t cols = ui_color_sv_grid + 1;
    for (size_t row = 0; row <= ui_color_sv_grid; ++row) {
        float v = 1.0f - (float) row / (float) ui_color_sv_grid;
        double py = (double) r.y + ((double) row / (double) ui_color_sv_grid) * (double) r.h;
        for (size_t col = 0; col <= ui_color_sv_grid; ++col) {
            float s = (float) col / (float) ui_color_sv_grid;
            double px = (double) r.x + ((double) col / (double) ui_color_sv_grid) * (double) r.w;
            arr_push(&m->verts, (struct mesh_vert) {
                .x = px,
                .y = py,
                .color = hsv_to_rgb((struct hsv) { .h = hue, .s = s, .v = v }),
            });
        }
    }

    for (size_t row = 0; row < ui_color_sv_grid; ++row) {
        for (size_t col = 0; col < ui_color_sv_grid; ++col) {
            uint32_t tl = (uint32_t) (row * cols + col);
            uint32_t tr = tl + 1;
            uint32_t bl = tl + (uint32_t) cols;
            uint32_t br = bl + 1;
            ui_color_push_quad_elems(m, tl, tr, bl, br);
        }
    }
}

static void ui_color_build_hue_mesh(struct mesh *m, struct rect r)
{
    mesh_clear(m);
    for (size_t i = 0; i <= 6; ++i) {
        double px = (double) r.x + ((double) i / 6.0) * (double) r.w;
        float h = (i == 6) ? 0.0f : (float) i / 6.0f;
        struct rgba c = hsv_to_rgb((struct hsv) { .h = h, .s = 1.0f, .v = 1.0f });
        arr_push(&m->verts, (struct mesh_vert) { .x = px, .y = (double) r.y, .color = c });
        arr_push(&m->verts, (struct mesh_vert) { .x = px, .y = (double) (r.y + r.h), .color = c });
    }

    for (uint32_t i = 0; i < 6; ++i) {
        uint32_t b = i * 2;
        ui_color_push_quad_elems(m, b, b + 2, b + 1, b + 3);
    }
}

static void ui_color_build_alpha_mesh(struct mesh *m, struct rect r, struct rgba c)
{
    mesh_clear(m);
    struct rgba c0 = make_rgba(c.r, c.g, c.b, 0);
    struct rgba c1 = make_rgba(c.r, c.g, c.b, 255);
    arr_push(&m->verts, (struct mesh_vert) { .x = r.x, .y = r.y, .color = c0 });
    arr_push(&m->verts, (struct mesh_vert) { .x = r.x + r.w, .y = r.y, .color = c1 });
    arr_push(&m->verts, (struct mesh_vert) { .x = r.x, .y = r.y + r.h, .color = c0 });
    arr_push(&m->verts, (struct mesh_vert) { .x = r.x + r.w, .y = r.y + r.h, .color = c1 });
    ui_color_push_quad_elems(m, 0, 1, 2, 3);
}


// -----------------------------------------------------------------------------
// popover overlay
// -----------------------------------------------------------------------------

static void ui_color_pop_close(bool commit)
{
    if (!ui_color_pop.open) return;

    struct ui_color *owner = ui_color_pop.owner;
    if (commit && ui_color_pop.dirty_commit && owner)
        ui_color_recent_push(owner->value);

    ui_capture_release(&ui_color_pop.w);
    ui_capture_release(&ui_color_pop.hex.w);
    for (size_t i = 0; i < 4; ++i) {
        ui_capture_release(&ui_color_pop.sliders[i].w);
        ui_color_pop.sliders[i].editing = false;
        ui_color_pop.sliders[i].drag = (typeof(ui_color_pop.sliders[i].drag)) {0};
    }
    if (ui_focus_panel() == &ui_color_pop.panel)
        ui_focus_panel_release(&ui_color_pop.panel);

    ui_color_pop.open = false;
    ui_color_pop.dirty_commit = false;
    ui_color_pop.drag = ui_color_drag_none;
    ui_color_pop.owner = nullptr;

    if (ui_overlay_has(&ui_color_pop))
        ui_overlay_pop(&ui_color_pop);

    if (owner && ui_widget_active(owner))
        ui_focus_acquire(owner->w.panel, &owner->w);
}

static void ui_color_pop_dismiss(void *)
{
    ui_color_pop_close(true);
}

static struct rect ui_color_pop_bounds(void *)
{
    return ui_color_pop.open ? ui_color_pop.rect : rect_nil();
}

static void ui_color_pop_apply_drag(struct ui_color *c, const struct ui_color_pop_rects *lo)
{
    struct pos cur = ev_mouse_pos();
    if (ui_color_pop.drag == ui_color_drag_sv) {
        double s = (double) (cur.x - lo->sv.x) / (double) locus_max(lo->sv.w, (unit) 1);
        double v = 1.0 - (double) (cur.y - lo->sv.y) / (double) locus_max(lo->sv.h, (unit) 1);
        c->hsv.s = (float) locus_bound(s, 0.0, 1.0);
        c->hsv.v = (float) locus_bound(v, 0.0, 1.0);
        ui_color_apply_hsv(c);
    }
    else if (ui_color_pop.drag == ui_color_drag_hue) {
        double h = (double) (cur.x - lo->hue.x) / (double) locus_max(lo->hue.w, (unit) 1);
        c->hsv.h = (float) locus_bound(h, 0.0, 1.0);
        ui_color_apply_hsv(c);
    }
    else if (ui_color_pop.drag == ui_color_drag_alpha && c->alpha) {
        double t = (double) (cur.x - lo->alpha.x) / (double) locus_max(lo->alpha.w, (unit) 1);
        t = locus_bound(t, 0.0, 1.0);
        struct rgba next = c->value;
        next.a = (uint8_t) locus_bound(lround(t * 255.0), 0L, 255L);
        ui_color_apply(c, next, false);
    }
}

static bool ui_color_pop_click_swatches(
        struct ui_color *c, const struct ui_color_pop_rects *lo, struct pos cur)
{
    unit sz = c->s->pop_preset_sz;
    for (size_t i = 0; i < c->presets_len; ++i) {
        if (rect_contains(ui_color_swatch_slot(lo->presets_pos, i, sz), cur)) {
            ui_color_apply(c, c->presets[i], true);
            return true;
        }
    }

    for (size_t i = 0; i < ui_color_pop.recent_len; ++i) {
        if (rect_contains(ui_color_swatch_slot(lo->recent_pos, i, sz), cur)) {
            ui_color_apply(c, ui_color_pop.recent[i], true);
            return true;
        }
    }
    return false;
}

static void ui_color_pop_event_bars(struct ui_color *c, const struct ui_color_pop_rects *lo)
{
    struct pos cur = ev_mouse_pos();
    ev_foreach_button(ev) {
        if (ev->button != ev_button_left) continue;

        if (ev->state == ev_state_down) {
            if (rect_contains(lo->sv, cur)) ui_color_pop.drag = ui_color_drag_sv;
            else if (rect_contains(lo->hue, cur)) ui_color_pop.drag = ui_color_drag_hue;
            else if (c->alpha && rect_contains(lo->alpha, cur)) ui_color_pop.drag = ui_color_drag_alpha;
            else if (ui_color_pop_click_swatches(c, lo, cur)) {
                ev_consume_button(ev);
                continue;
            }
            else continue;

            ui_capture_set(&ui_color_pop.w, ev_button_left);
            ev_consume_button(ev);
            ui_color_pop_apply_drag(c, lo);
        }
        else if (ev->state == ev_state_up && ui_capture_is(&ui_color_pop.w)) {
            ui_color_pop.drag = ui_color_drag_none;
            ui_capture_release(&ui_color_pop.w);
            ev_consume_button(ev);
        }
    }

    if (ui_color_pop.drag != ui_color_drag_none) {
        if (!ui_capture_is(&ui_color_pop.w))
            ui_color_pop.drag = ui_color_drag_none;
        else
            ui_color_pop_apply_drag(c, lo);
    }
}

static void ui_color_pop_event_inputs(struct ui_color *c, const struct ui_color_pop_rects *lo)
{
    ui_color_pop.hex.w.r = lo->hex;
    if (ui_input_event(&ui_color_pop.hex)) {
        const char *str = nullptr;
        size_t len = ui_input_get_str(&ui_color_pop.hex, &str);
        struct rgba parsed = {0};
        if (ui_color_parse_hex(make_str(str, len), c->alpha, &parsed))
            ui_color_apply(c, parsed, true);
        else
            ui_color_sync_inputs(c);
    }

    size_t n_ch = c->alpha ? 4 : 3;
    for (size_t i = 0; i < n_ch; ++i) {
        struct ui_slider *sl = &ui_color_pop.sliders[i];
        sl->w.r = lo->sliders[i];
        if (!ui_slider_event(sl)) continue;

        uint8_t v = (uint8_t) locus_bound(lround(ui_slider_value(sl)), 0L, 255L);
        struct rgba next = c->value;
        if (i == 0) next.r = v;
        else if (i == 1) next.g = v;
        else if (i == 2) next.b = v;
        else next.a = v;
        ui_color_apply(c, next, i < 3);
    }
}

static void ui_color_pop_event(void *)
{
    if (!ui_color_pop.open || !ui_color_pop.owner) return;

    struct ui_color *c = ui_color_pop.owner;
    struct ui_color_pop_rects lo = ui_color_pop_layout(c);

    ui_color_pop_event_bars(c, &lo);
    if (ui_color_pop.drag == ui_color_drag_none)
        ui_color_pop_event_inputs(c, &lo);
}

static void ui_color_render_handle(
        render_layer layer, struct rect bar, double t, const struct ui_color_style *s)
{
    unit hx = bar.x + (unit) lround(locus_bound(t, 0.0, 1.0) * (double) bar.w);
    struct rect hr = make_rect(hx - 2, bar.y - 2, 5, bar.h + 4);
    render_rect(layer, hr, (struct render_rect_opts) {
        .fill = s->reticle_inner,
        .stroke = s->reticle_outer,
        .stroke_width = 1.0f,
        .radius = 2.0f,
    });
}

static void ui_color_render_swatches_row(
        render_layer layer_bg,
        render_layer layer_fg,
        const struct ui_color *c,
        const struct ui_color_pop_rects *lo)
{
    const struct ui_color_style *s = c->s;
    unit sz = s->pop_preset_sz;
    struct pos cur = ev_mouse_pos();

    for (size_t i = 0; i < c->presets_len; ++i) {
        struct rect sr = ui_color_swatch_slot(lo->presets_pos, i, sz);
        bool sel = rgba_eq(c->presets[i], c->value);
        bool hov = rect_contains(sr, cur);
        struct rgba b = sel ? s->border_focus : (hov ? s->border_hover : s->border);
        ui_color_render_swatch(layer_bg, layer_fg, s, sr, c->presets[i], b, s->preset_radius);
    }

    for (size_t i = 0; i < ui_color_recent_cap; ++i) {
        struct rect sr = ui_color_swatch_slot(lo->recent_pos, i, sz);
        if (i >= ui_color_pop.recent_len) {
            render_rect(layer_fg, sr, (struct render_rect_opts) {
                .fill = s->slot_empty_bg,
                .stroke = s->slot_empty_border,
                .stroke_width = 1.0f,
                .radius = s->preset_radius,
            });
            continue;
        }
        bool sel = rgba_eq(ui_color_pop.recent[i], c->value);
        bool hov = rect_contains(sr, cur);
        struct rgba b = sel ? s->border_focus : (hov ? s->border_hover : s->border);
        ui_color_render_swatch(
                layer_bg, layer_fg, s, sr, ui_color_pop.recent[i], b, s->preset_radius);
    }
}

static void ui_color_pop_render(void *)
{
    if (!ui_color_pop.open || !ui_color_pop.owner) return;

    struct ui_color *c = ui_color_pop.owner;
    const struct ui_color_style *s = c->s;
    struct ui_color_pop_rects lo = ui_color_pop_layout(c);

    const render_layer layer_bg = render_layer_push(4);
    render_rect(layer_bg, ui_color_pop.rect, (struct render_rect_opts) {
        .fill = s->pop_bg,
        .stroke = s->pop_border,
        .stroke_width = 1.0f,
        .radius = s->pop_radius,
    });

    ui_color_build_sv_mesh(&ui_color_pop.mesh, lo.sv, c->hsv.h);
    render_mesh(layer_bg + 1, &ui_color_pop.mesh, (struct render_mesh_opts) { .color = rgba_nil() });
    render_rect(layer_bg + 2, lo.sv, (struct render_rect_opts) {
        .stroke = ui_st.rgba.border.base,
        .stroke_width = 1.0f,
    });

    struct pos ret = make_pos(
            lo.sv.x + (unit) lround((double) c->hsv.s * (double) lo.sv.w),
            lo.sv.y + (unit) lround((1.0 - (double) c->hsv.v) * (double) lo.sv.h));
    render_clip_push(lo.sv);
    render_circle(layer_bg + 3, ret, 5.5, (struct render_circle_opts) {
        .stroke = s->reticle_outer,
        .stroke_width = 1.5f,
    });
    render_circle(layer_bg + 3, ret, 4.5, (struct render_circle_opts) {
        .stroke = s->reticle_inner,
        .stroke_width = 1.5f,
    });
    render_clip_pop();

    ui_color_build_hue_mesh(&ui_color_pop.mesh, lo.hue);
    render_mesh(layer_bg + 1, &ui_color_pop.mesh, (struct render_mesh_opts) { .color = rgba_nil() });
    render_rect(layer_bg + 2, lo.hue, (struct render_rect_opts) {
        .stroke = ui_st.rgba.border.base,
        .stroke_width = 1.0f,
    });
    ui_color_render_handle(layer_bg + 3, lo.hue, (double) c->hsv.h, s);

    if (c->alpha) {
        ui_color_render_checker(layer_bg + 1, lo.alpha, s->checker_sz, s->checker_a, s->checker_b);
        ui_color_build_alpha_mesh(&ui_color_pop.mesh, lo.alpha, c->value);
        render_mesh(layer_bg + 2, &ui_color_pop.mesh, (struct render_mesh_opts) { .color = rgba_nil() });
        render_rect(layer_bg + 2, lo.alpha, (struct render_rect_opts) {
            .stroke = ui_st.rgba.border.base,
            .stroke_width = 1.0f,
        });
        ui_color_render_handle(layer_bg + 3, lo.alpha, (double) c->value.a / 255.0, s);
    }

    ui_color_render_swatch(layer_bg + 1, layer_bg + 2, s, lo.preview, c->value, s->border, s->radius);
    ui_color_render_swatches_row(layer_bg + 1, layer_bg + 2, c, &lo);

    ui_color_pop.hex.w.r = lo.hex;
    ui_input_render(&ui_color_pop.hex);

    size_t n_ch = c->alpha ? 4 : 3;
    for (size_t i = 0; i < n_ch; ++i) {
        ui_color_pop.sliders[i].w.r = lo.sliders[i];
        ui_slider_render(&ui_color_pop.sliders[i]);
    }

    render_layer_pop();
}

static const struct ui_overlay_ops ui_color_overlay_ops = {
    .event = ui_color_pop_event,
    .render = ui_color_pop_render,
    .dismiss = ui_color_pop_dismiss,
    .bounds = ui_color_pop_bounds,
};

static void ui_color_pop_open(struct ui_color *c)
{
    if (ui_color_pop.open)
        ui_color_pop_close(true);

    struct rect sw = ui_color_swatch_rect(c);
    if (rect_is_nil(sw)) sw = c->w.r;

    struct dim pop_dim = ui_color_pop_measure(c);
    ui_color_pop.rect = ui_rect_clamp_popup(sw, pop_dim, engine_area(), true);
    ui_color_pop.owner = c;
    ui_color_pop.dirty_commit = false;
    ui_color_pop.drag = ui_color_drag_none;
    ui_color_pop.hex.max_len = c->alpha ? 9 : 7;
    ui_color_pop.open = ui_overlay_push(
            ui_overlay_popup, &ui_color_overlay_ops, &ui_color_pop, &ui_color_pop.panel);

    if (!ui_color_pop.open) {
        ui_color_pop.owner = nullptr;
        return;
    }
    ui_color_sync_inputs(c);
}


// -----------------------------------------------------------------------------
// color
// -----------------------------------------------------------------------------

void ui_color_init(void)
{
    ui_color_close();

    ui_widget_init(&ui_color_pop.w, dim_nil());
    ui_widget_init(&ui_color_pop.panel.w, dim_nil());

    ui_color_pop.hex = ui_input(.mono = true, .max_len = 9);
    ui_color_pop.hex.w.panel = &ui_color_pop.panel;
    ui_color_pop.hex.w.tabbable = false;

    static const char *const units[4] = { "R", "G", "B", "A" };
    for (size_t i = 0; i < 4; ++i) {
        ui_color_pop.sliders[i] = ui_slider(
                .value = 0.0, .min = 0.0, .max = 255.0, .step = 1.0,
                .precision = 0, .unit = units[i]);
        ui_color_pop.sliders[i].w.panel = &ui_color_pop.panel;
        ui_color_pop.sliders[i].w.tabbable = false;
        ui_color_pop.sliders[i].edit.w.panel = &ui_color_pop.panel;
    }
}

void ui_color_close(void)
{
    if (ui_color_pop.open)
        ui_color_pop_close(false);

    ui_capture_release(&ui_color_pop.w);
    ui_input_free(&ui_color_pop.hex);
    for (size_t i = 0; i < 4; ++i)
        ui_slider_free(&ui_color_pop.sliders[i]);
    mesh_free(&ui_color_pop.mesh);
    ui_color_pop = (typeof(ui_color_pop)) {0};
}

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

    if (c->show_hex && ui_input_event(&c->hex)) {
        const char *str = nullptr;
        size_t len = ui_input_get_str(&c->hex, &str);
        struct rgba parsed = {0};
        if (ui_color_parse_hex(make_str(str, len), c->alpha, &parsed)) {
            if (!rgba_eq(c->value, parsed)) {
                ui_color_apply(c, parsed, true);
                ui_color_recent_push(c->value);
                c->changed = false;
                changed = true;
            }
            else {
                ui_color_sync_inputs(c);
            }
        }
        else {
            ui_color_sync_inputs(c);
        }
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
