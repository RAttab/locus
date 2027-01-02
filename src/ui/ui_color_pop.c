/* ui_color_pop.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// popover layout & mesh
// -----------------------------------------------------------------------------

constexpr size_t ui_color_sv_grid = 8;

struct ui_color_pop_rects
{
    struct rect sv, hue, alpha;
    struct rect preview, hex;
    struct rect sliders[4];
    struct { struct pos presets, recent; } pos;
};

static const struct rgba *ui_color_resolve_presets(
        const struct ui_color *c, size_t *out_len)
{
    if (c->custom_presets) {
        if (out_len) *out_len = c->presets.len;
        return c->presets.len ? c->presets.v : nullptr;
    }
    return ui_color_palette_get(c->palette, out_len);
}

static struct dim ui_color_pop_measure(const struct ui_color *c)
{
    const struct ui_color_style *s = c->s;
    unit gap = ui_gap_md;
    unit w = s->pop.sv.w + s->pop.pad.w * 2;
    unit h = s->pop.pad.h * 2 + s->pop.sv.h + gap + s->pop.bar_h + gap;
    if (c->alpha) h += s->pop.bar_h + gap;
    h += s->swatch_sz + gap + ui_row_h + gap + s->pop.preset.sz;

    size_t n_presets = 0;
    if (ui_color_resolve_presets(c, &n_presets) && n_presets > 0) {
        size_t rows = u64_ceil_div(n_presets, ui_color_recent_cap);
        h += (unit) rows * s->pop.preset.sz + (unit) (rows - 1) * ui_gap_sm + gap;
    }

    return make_dim(w, h);
}

static void ui_color_pop_sync_rect(const struct ui_color *c)
{
    struct dim pop_dim = ui_color_pop_measure(c);
    struct rect sw = ui_color_swatch_rect(c);
    if (rect_is_nil(sw)) sw = c->w.r;
    struct rect area = engine_area();
    if (pop_dim.w == ui_color_pop.rect.w && pop_dim.h == ui_color_pop.rect.h &&
        rect_eq(sw, ui_color_pop.last.anchor) && rect_eq(area, ui_color_pop.last.area))
        return;
    ui_color_pop.last.anchor = sw;
    ui_color_pop.last.area = area;
    ui_color_pop.rect = ui_rect_clamp_popup(sw, pop_dim, area, true);
}

static struct ui_color_pop_rects ui_color_pop_layout(const struct ui_color *c)
{
    ui_color_pop_sync_rect(c);
    const struct ui_color_style *s = c->s;
    struct rect pr = ui_color_pop.rect;
    unit x = pr.x + s->pop.pad.w;
    unit y = pr.y + s->pop.pad.h;
    unit w = s->pop.sv.w;
    unit gap = ui_gap_md;

    struct ui_color_pop_rects lo = {0};
    lo.sv = make_rect(x, y, w, s->pop.sv.h);
    y += s->pop.sv.h + gap;

    lo.hue = make_rect(x, y, w, s->pop.bar_h);
    y += s->pop.bar_h + gap;

    if (c->alpha) {
        lo.alpha = make_rect(x, y, w, s->pop.bar_h);
        y += s->pop.bar_h + gap;
    }

    lo.preview = make_rect(x, y, s->swatch_sz, s->swatch_sz);
    lo.hex = make_rect(x + s->swatch_sz + gap, y, w - s->swatch_sz - gap, s->swatch_sz);
    y += s->swatch_sz + gap;

    size_t n_ch = c->alpha ? 4 : 3;
    unit s_gap = ui_gap_sm;
    unit sw = (w - (unit) (n_ch - 1) * s_gap) / (unit) n_ch;
    for (size_t i = 0; i < n_ch; ++i) {
        unit sx = x + (unit) i * (sw + s_gap);
        unit rw = (i + 1 == n_ch) ? (x + w - sx) : sw;
        lo.sliders[i] = make_rect(sx, y, rw, ui_row_h);
    }
    y += ui_row_h + gap;

    size_t n_presets = 0;
    if (ui_color_resolve_presets(c, &n_presets) && n_presets > 0) {
        lo.pos.presets = make_pos(x, y);
        size_t rows = u64_ceil_div(n_presets, ui_color_recent_cap);
        y += (unit) rows * s->pop.preset.sz + (unit) (rows - 1) * ui_gap_sm + gap;
    }

    lo.pos.recent = make_pos(x, y);
    return lo;
}

static struct rect ui_color_swatch_slot(struct pos origin, size_t ix, unit sz)
{
    size_t col = ix % ui_color_recent_cap;
    size_t row = ix / ui_color_recent_cap;
    return make_rect(
            origin.x + (unit) col * (sz + ui_gap_sm),
            origin.y + (unit) row * (sz + ui_gap_sm),
            sz, sz);
}

static void ui_color_push_quad_elems(
        struct mesh *m, uint32_t tl, uint32_t tr, uint32_t bl, uint32_t br)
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

static void ui_color_pop_close(bool commit, bool restore_focus)
{
    if (!ui_color_pop.open) return;

    struct ui_color *owner = ui_color_pop.owner;
    if (owner) {
        if (commit && ui_color_pop.dirty.commit)
            ui_color_recent_push(owner->value);
        if (ui_color_pop.dirty.done)
            owner->done = true;
    }

    ui_capture_release(&ui_color_pop.w);
    ui_widget_deactivate(&ui_color_pop.hex.w);
    for (size_t i = 0; i < 4; ++i) {
        ui_widget_deactivate(&ui_color_pop.sliders[i].w);
        ui_color_pop.sliders[i].pending_done = false;
    }
    ui_color_pop.panel.focus = nullptr;
    if (ui_focus_panel() == &ui_color_pop.panel)
        ui_focus_panel_release(&ui_color_pop.panel);

    ui_color_pop.open = false;
    ui_color_pop.dirty = (typeof(ui_color_pop.dirty)) {0};
    ui_color_pop.drag = ui_color_drag_none;
    ui_color_pop.owner = nullptr;

    if (ui_overlay_has(&ui_color_pop))
        ui_overlay_pop(&ui_color_pop);

    if (restore_focus && owner && ui_widget_active(owner) &&
        !ui_overlay_blocks_panel(owner->w.panel))
        ui_focus_acquire(owner->w.panel, &owner->w);
}

static void ui_color_pop_dismiss(void *)
{
    ui_color_pop_close(true, true);
}

static struct rect ui_color_pop_bounds(void *)
{
    if (!ui_color_pop.open) return rect_nil();
    if (ui_color_pop.owner) ui_color_pop_sync_rect(ui_color_pop.owner);
    return ui_color_pop.rect;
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

static bool ui_color_pop_click_grid(
        struct ui_color *c, struct pos origin, const struct rgba *colors, size_t len, struct pos cur)
{
    unit sz = c->s->pop.preset.sz;
    for (size_t i = 0; i < len; ++i) {
        if (rect_contains(ui_color_swatch_slot(origin, i, sz), cur)) {
            ui_color_apply(c, colors[i], true);
            return true;
        }
    }
    return false;
}

static bool ui_color_pop_click_swatches(
        struct ui_color *c, const struct ui_color_pop_rects *lo, struct pos cur)
{
    size_t n_presets = 0;
    const struct rgba *presets = ui_color_resolve_presets(c, &n_presets);
    return ui_color_pop_click_grid(c, lo->pos.presets, presets, n_presets, cur) ||
           ui_color_pop_click_grid(
                   c, lo->pos.recent, ui_color_pop.recent.v, ui_color_pop.recent.len, cur);
}

static void ui_color_pop_latch_done(struct ui_color *c)
{
    if (ui_color_pop.dirty.done) {
        c->done = true;
        ui_color_pop.dirty.done = false;
    }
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
                ui_color_pop_latch_done(c);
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
            ui_color_pop_latch_done(c);
        }
    }

    if (ui_color_pop.drag != ui_color_drag_none) {
        if (!ui_capture_is(&ui_color_pop.w)) {
            ui_color_pop.drag = ui_color_drag_none;
            ui_color_pop_latch_done(c);
        }
        else {
            ui_color_pop_apply_drag(c, lo);
        }
    }
}

static void ui_color_pop_event_inputs(struct ui_color *c, const struct ui_color_pop_rects *lo)
{
    ui_color_pop.hex.w.r = lo->hex;
    enum ui_input_ev hev = ui_input_poll(&ui_color_pop.hex);
    if (hev & ui_input_ev_submitted) {
        if (ui_color_commit_hex(c, &ui_color_pop.hex, false))
            ui_color_pop_latch_done(c);
    }
    else if (hev & (ui_input_ev_blurred | ui_input_ev_cancelled)) {
        ui_color_sync_inputs(c);
    }

    size_t n_ch = c->alpha ? 4 : 3;
    for (size_t i = 0; i < n_ch; ++i) {
        struct ui_slider *sl = &ui_color_pop.sliders[i];
        sl->w.r = lo->sliders[i];
        enum ui_slider_ev sev = ui_slider_poll(sl);
        if (sev & ui_slider_ev_changed) {
            uint8_t v = (uint8_t) locus_min(ui_slider_u32(sl), 255U);
            struct rgba next = c->value;
            if (i == 0) next.r = v;
            else if (i == 1) next.g = v;
            else if (i == 2) next.b = v;
            else next.a = v;
            ui_color_apply(c, next, i < 3);
        }
        if (sev & ui_slider_ev_done)
            ui_color_pop_latch_done(c);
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
        .fill = s->reticle.inner,
        .stroke = s->reticle.outer,
        .stroke_width = 1.0f,
        .radius = 2.0f,
    });
}

static void ui_color_render_bar(
        render_layer layer_bg,
        const struct ui_color_style *s,
        struct rect bar,
        double t,
        bool checker)
{
    if (checker) {
        ui_widget_render_checker(
                layer_bg + 1, bar, s->checker.sz, s->checker.a, s->checker.b);
    }
    render_mesh(layer_bg + 2, &ui_color_pop.mesh, (struct render_mesh_opts) { .color = rgba_nil() });
    render_rect(layer_bg + 2, bar, (struct render_rect_opts) {
        .stroke = ui_st.border.base,
        .stroke_width = 1.0f,
    });
    ui_color_render_handle(layer_bg + 3, bar, t, s);
}

static void ui_color_render_swatch_grid(
        render_layer layer_bg,
        render_layer layer_fg,
        const struct ui_color *c,
        struct pos origin,
        const struct rgba *colors,
        size_t len,
        size_t cap,
        struct pos cur)
{
    const struct ui_color_style *s = c->s;
    unit sz = s->pop.preset.sz;

    for (size_t i = 0; i < cap; ++i) {
        struct rect sr = ui_color_swatch_slot(origin, i, sz);
        if (i >= len) {
            render_rect(layer_fg, sr, (struct render_rect_opts) {
                .fill = s->slot_empty.bg,
                .stroke = s->slot_empty.border,
                .stroke_width = 1.0f,
                .radius = s->pop.preset.radius,
            });
            continue;
        }
        bool sel = rgba_eq(colors[i], c->value);
        bool hov = rect_contains(sr, cur);
        struct rgba b = sel ? s->border.focus : (hov ? s->border.hover : s->border.idle);
        ui_color_render_swatch(layer_bg, layer_fg, s, sr, colors[i], b, s->pop.preset.radius);
    }
}

static void ui_color_render_swatches_row(
        render_layer layer_bg,
        render_layer layer_fg,
        const struct ui_color *c,
        const struct ui_color_pop_rects *lo)
{
    struct pos cur = ev_mouse_pos();
    size_t n_presets = 0;
    const struct rgba *presets = ui_color_resolve_presets(c, &n_presets);
    ui_color_render_swatch_grid(
            layer_bg, layer_fg, c, lo->pos.presets,
            presets, n_presets, n_presets, cur);
    ui_color_render_swatch_grid(
            layer_bg, layer_fg, c, lo->pos.recent,
            ui_color_pop.recent.v, ui_color_pop.recent.len, ui_color_recent_cap, cur);
}

static void ui_color_pop_render(void *)
{
    if (!ui_color_pop.open || !ui_color_pop.owner) return;

    struct ui_color *c = ui_color_pop.owner;
    const struct ui_color_style *s = c->s;
    struct ui_color_pop_rects lo = ui_color_pop_layout(c);

    const render_layer layer_bg = render_layer_push(4);
    render_rect(layer_bg, ui_color_pop.rect, (struct render_rect_opts) {
        .fill = s->pop.bg,
        .stroke = s->pop.border,
        .stroke_width = 1.0f,
        .radius = s->pop.radius,
    });

    ui_color_build_sv_mesh(&ui_color_pop.mesh, lo.sv, c->hsv.h);
    render_mesh(layer_bg + 1, &ui_color_pop.mesh, (struct render_mesh_opts) { .color = rgba_nil() });
    render_rect(layer_bg + 2, lo.sv, (struct render_rect_opts) {
        .stroke = ui_st.border.base,
        .stroke_width = 1.0f,
    });

    struct pos ret = make_pos(
            lo.sv.x + (unit) lround((double) c->hsv.s * (double) lo.sv.w),
            lo.sv.y + (unit) lround((1.0 - (double) c->hsv.v) * (double) lo.sv.h));
    render_circle(layer_bg + 3, ret, 5.5, (struct render_circle_opts) {
        .stroke = s->reticle.outer,
        .stroke_width = 1.5f,
    });
    render_circle(layer_bg + 3, ret, 4.5, (struct render_circle_opts) {
        .stroke = s->reticle.inner,
        .stroke_width = 1.5f,
    });

    ui_color_build_hue_mesh(&ui_color_pop.mesh, lo.hue);
    ui_color_render_bar(layer_bg, s, lo.hue, (double) c->hsv.h, false);

    if (c->alpha) {
        ui_color_build_alpha_mesh(&ui_color_pop.mesh, lo.alpha, c->value);
        ui_color_render_bar(layer_bg, s, lo.alpha, (double) c->value.a / 255.0, true);
    }

    ui_color_render_swatch(
            layer_bg + 1, layer_bg + 2, s, lo.preview, c->value, s->border.idle, s->radius);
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
        ui_color_pop_close(true, true);

    struct rect sw = ui_color_swatch_rect(c);
    if (rect_is_nil(sw)) sw = c->w.r;

    struct dim pop_dim = ui_color_pop_measure(c);
    struct rect area = engine_area();
    ui_color_pop.last.anchor = sw;
    ui_color_pop.last.area = area;
    ui_color_pop.rect = ui_rect_clamp_popup(sw, pop_dim, area, true);
    ui_color_pop.owner = c;
    ui_color_pop.dirty = (typeof(ui_color_pop.dirty)) {0};
    ui_color_pop.drag = ui_color_drag_none;
    for (size_t i = 0; i < 4; ++i)
        ui_color_pop.sliders[i].pending_done = false;
    ui_color_pop.hex.max_len = c->alpha ? 9 : 7;
    ui_color_pop.open = ui_overlay_push(
            ui_overlay_popup, &ui_color_overlay_ops, &ui_color_pop, &ui_color_pop.panel);

    if (!ui_color_pop.open) {
        ui_color_pop.owner = nullptr;
        return;
    }
    ui_color_pop.panel.focus = nullptr;
    ui_focus_panel_acquire(&ui_color_pop.panel);
    ui_color_sync_inputs(c);
}


// -----------------------------------------------------------------------------
// lifecycle
// -----------------------------------------------------------------------------

void ui_color_init(void)
{
    ui_color_close();

    ui_widget_init(&ui_color_pop.w, dim_nil());
    ui_widget_init(&ui_color_pop.panel.w, dim_nil());
    ui_color_pop.panel.visible = true;
    ui_color_pop.w.panel = &ui_color_pop.panel;

    ui_color_pop.hex = ui_input(.mono = true, .max_len = 9);
    ui_color_pop.hex.w.panel = &ui_color_pop.panel;
    ui_color_pop.hex.w.tabbable = false;

    static const char *const units[4] = { "R", "G", "B", "A" };
    for (size_t i = 0; i < array_len(units); ++i) {
        ui_color_pop.sliders[i] = ui_slider(
                .value = 0.0, .min = 0.0, .max = 255.0, .step = 1.0,
                .precision = 0, .unit = units[i]);
        ui_color_pop.sliders[i].w.panel = &ui_color_pop.panel;
        ui_color_pop.sliders[i].w.tabbable = false;
        ui_color_pop.sliders[i].edit.w.panel = &ui_color_pop.panel;
    }
}

void ui_color_close_popup(void)
{
    ui_color_pop_close(true, true);
}

void ui_color_close(void)
{
    if (ui_color_pop.open)
        ui_color_pop_close(false, false);

    ui_capture_release(&ui_color_pop.w);
    ui_input_free(&ui_color_pop.hex);
    for (size_t i = 0; i < 4; ++i)
        ui_slider_free(&ui_color_pop.sliders[i]);
    mesh_free(&ui_color_pop.mesh);
    ui_color_pop = (typeof(ui_color_pop)) {0};
    memset(ui_color_palettes, 0, sizeof(ui_color_palettes));
}
