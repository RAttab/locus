/* ui_slider.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static constexpr unit ui_slider_drag_threshold = 3;
static constexpr size_t ui_slider_default_cols = 12;
static constexpr double ui_slider_default_steps = 100.0;
static constexpr double ui_slider_log_steps = 50.0;
static constexpr double ui_slider_drag_px_per_step = 2.0;

static double ui_slider_half_span(double min, double max)
{
    return max * 0.5 - min * 0.5;
}

static double ui_slider_clamp(const struct ui_slider *sl, double val)
{
    if (!isfinite(val)) return sl->value;
    if (sl->has_range) return locus_bound(val, sl->min, sl->max);
    return val;
}

static double ui_slider_to_norm(const struct ui_slider *sl, double val)
{
    if (!sl->has_range || !isfinite(val)) return 0.0;
    if (val <= sl->min) return 0.0;
    if (val >= sl->max) return 1.0;

    if (sl->log) {
        double lo = log(sl->min);
        double span = log(sl->max) - lo;
        if (!f64_is_pos(span)) return 0.0;
        double t = (log(val) - lo) / span;
        return isfinite(t) ? locus_bound(t, 0.0, 1.0) : 0.0;
    }

    double half_span = ui_slider_half_span(sl->min, sl->max);
    double t = f64_is_pos(half_span)
        ? (val * 0.5 - sl->min * 0.5) / half_span
        : 0.0;
    return isfinite(t) ? locus_bound(t, 0.0, 1.0) : 0.0;
}

static double ui_slider_from_norm(const struct ui_slider *sl, double t)
{
    if (!sl->has_range || !isfinite(t)) return sl->value;
    if (t <= 0.0) return sl->min;
    if (t >= 1.0) return sl->max;

    if (sl->log) {
        double lo = log(sl->min);
        double span = log(sl->max) - lo;
        double v = exp(lo + t * span);
        return isfinite(v) ? ui_slider_clamp(sl, v) : sl->max;
    }

    double half_span = ui_slider_half_span(sl->min, sl->max);
    double v = sl->min + t * half_span;
    if (isfinite(v)) v += t * half_span;
    return isfinite(v) ? ui_slider_clamp(sl, v) : sl->max;
}

static double ui_slider_clean_step(double v, double step)
{
    if (!isfinite(v) || !f64_is_pos(step)) return v;
    static constexpr double pow10[] = { 1.0, 10.0, 100.0, 1e3, 1e4, 1e5, 1e6 };
    for (size_t i = 0; i < array_len(pow10); ++i) {
        double p = pow10[i];
        double sp = step * p;
        if (!isfinite(sp) || sp > 1e12) break;
        double rsp = round(sp);
        if (rsp <= 0.0 || fabs(sp - rsp) > 1e-9 * rsp) continue;
        if (fabs(v) > 1e15 / p) return v;
        double clean = round(v * p) / p;
        if (fabs(clean - v) <= 1e-12 * fmax(1.0, fabs(v)))
            return (clean == 0.0) ? 0.0 : clean;
        return v;
    }
    return v;
}

static double ui_slider_snap(const struct ui_slider *sl, double val)
{
    if (!isfinite(val)) return val;
    if (sl->has_range && sl->log) {
        double t = ui_slider_to_norm(sl, val);
        double snapped_t = round(t * ui_slider_log_steps) / ui_slider_log_steps;
        return ui_slider_from_norm(sl, snapped_t);
    }
    if (!f64_is_pos(sl->step)) return val;
    double base = sl->has_range ? sl->min : 0.0;
    double half_diff = val * 0.5 - base * 0.5;
    double half_step = sl->step * 0.5;
    double steps = (half_step > 0.0 && isfinite(half_diff))
        ? round(half_diff / half_step)
        : round((val - base) / sl->step);
    return ui_slider_clean_step(base + steps * sl->step, sl->step);
}

static size_t ui_slider_fmt(const struct ui_slider *sl, char *dst, size_t cap)
{
    uint8_t prec = locus_min(sl->precision, (uint8_t) 6);
    int n = snprintf(dst, cap, "%.*f", (int) prec, sl->value);
    if (n <= 0) {
        if (cap) dst[0] = '\0';
        return 0;
    }
    return locus_min((size_t) n, cap - 1);
}

static struct dim ui_slider_default_dim(const struct ui_slider_style *s)
{
    struct font_metrics m = font_metrics(s->font);
    return make_dim(
            ((unit) ui_slider_default_cols * m.mono_w) + (s->pad.w * 2),
            locus_max(m.line_h + (s->pad.h * 2), s->height));
}

static struct dim ui_slider_op_measure(const struct ui_widget *w, struct dim)
{
    return ui_slider_default_dim(((const struct ui_slider *) w)->s);
}

static void ui_slider_op_render(struct ui_widget *w)
{
    ui_slider_render((struct ui_slider *) w);
}

static void ui_slider_cancel_edit(struct ui_slider *, bool restore_focus);

static void ui_slider_op_deactivate(struct ui_widget *w)
{
    struct ui_slider *sl = (struct ui_slider *) w;
    if (sl->drag.moved) sl->pending_done = true;
    sl->drag = (typeof(sl->drag)) {0};
    if (sl->editing) ui_slider_cancel_edit(sl, false);
    ui_widget_deactivate(&sl->edit.w);
    ui_capture_release(&sl->edit.w);
    ui_focus_clear(&sl->edit.w);
}

static void ui_slider_op_detach(struct ui_widget *w)
{
    struct ui_slider *sl = (struct ui_slider *) w;
    ui_layout_detach_widget(&sl->edit.w);
}

static void ui_slider_op_free(struct ui_widget *w)
{
    ui_slider_free((struct ui_slider *) w);
}

static const struct ui_widget_ops ui_slider_ops = {
    .measure = ui_slider_op_measure,
    .render = ui_slider_op_render,
    .deactivate = ui_slider_op_deactivate,
    .detach = ui_slider_op_detach,
    .free = ui_slider_op_free,
};


// -----------------------------------------------------------------------------
// edit mode
// -----------------------------------------------------------------------------

static void ui_slider_enter_edit(struct ui_slider *sl)
{
    char buf[64];
    ui_slider_fmt(sl, buf, sizeof(buf));

    ui_capture_release(&sl->w);
    sl->editing = true;
    sl->drag = (typeof(sl->drag)) {0};
    sl->edit.w.panel = sl->w.panel;
    sl->edit.w.r = sl->w.r;
    ui_input_set(&sl->edit, buf);
    ui_input_select_all(&sl->edit);
    ui_focus_acquire(sl->w.panel, &sl->edit.w);
}

static void ui_slider_cancel_edit(struct ui_slider *sl, bool restore_focus)
{
    sl->editing = false;
    ui_capture_release(&sl->edit.w);
    if (restore_focus && ui_widget_active(sl))
        ui_focus_acquire(sl->w.panel, &sl->w);
    else if (ui_focus_element() == &sl->edit.w)
        ui_focus_clear(&sl->edit.w);
}

static enum ui_slider_ev ui_slider_event_edit(struct ui_slider *sl)
{
    sl->edit.w.panel = sl->w.panel;
    sl->edit.w.r = sl->w.r;

    if (ui_focus_element() != &sl->edit.w) {
        ui_slider_cancel_edit(sl, false);
        return ui_slider_ev_none;
    }

    if (ev_key_press(ev_key_escape, ev_mods_nil)) {
        ui_slider_cancel_edit(sl, true);
        return ui_slider_ev_none;
    }

    bool commit = ui_input_event(&sl->edit);
    if (ui_focus_element() != &sl->edit.w) {
        ui_slider_cancel_edit(sl, false);
        return ui_slider_ev_none;
    }
    if (!commit) return ui_slider_ev_none;

    double parsed = 0.0;
    bool ok = ui_input_get_f64(&sl->edit, &parsed);
    ui_slider_cancel_edit(sl, true);
    if (!ok || !isfinite(parsed)) return ui_slider_ev_none;

    double next = ui_slider_clamp(sl, parsed);
    if (next == sl->value) return ui_slider_ev_none;
    sl->value = next;
    return ui_slider_ev_changed | ui_slider_ev_done;
}


// -----------------------------------------------------------------------------
// drag & keyboard
// -----------------------------------------------------------------------------

static bool ui_slider_event_drag(struct ui_slider *sl)
{
    if (!ui_capture_is(&sl->w)) return false;

    unit dx = ev_mouse_pos().x - sl->drag.start_x;
    if (!sl->drag.moved && (dx >= ui_slider_drag_threshold || dx <= -ui_slider_drag_threshold))
        sl->drag.moved = true;
    if (!sl->drag.moved) return false;

    double scale = (sl->drag.mods & ev_mods_shift) ? 0.1 : 1.0;
    double next = sl->drag.start_val;
    if (sl->has_range && sl->log) {
        unit span = locus_max(sl->w.w, (unit) 1);
        double start_t = ui_slider_to_norm(sl, sl->drag.start_val);
        double next_t = start_t + ((double) dx / (double) span) * scale;
        next = ui_slider_from_norm(sl, next_t);
    }
    else if (sl->has_range) {
        unit span = locus_max(sl->w.w, (unit) 1);
        double half_span = ui_slider_half_span(sl->min, sl->max);
        double half_delta = ((double) dx / (double) span) * half_span * scale;
        next += half_delta;
        if (isfinite(next)) next += half_delta;
    }
    else {
        next += ((double) dx / ui_slider_drag_px_per_step) * sl->step * scale;
    }

    if (sl->drag.mods & ev_mods_ctrl) next = ui_slider_snap(sl, next);
    if (sl->has_range && isinf(next)) next = (next > 0.0) ? sl->max : sl->min;
    next = ui_slider_clamp(sl, next);
    if (next == sl->value) return false;

    sl->value = next;
    return true;
}

static bool ui_slider_event_keys(struct ui_slider *sl)
{
    if (ui_focus_element() != &sl->w) return false;

    bool changed = false;
    ev_foreach_key(ev) {
        if (ev->state == ev_state_up) continue;
        if (ev->c != ev_key_left && ev->c != ev_key_right) continue;
        if (!ev_mods_allows(ev->mods, ev_mods_shift | ev_mods_caps_lock)) continue;

        double dir = (ev->c == ev_key_right) ? 1.0 : -1.0;
        double mult = ev_mods_has(ev->mods, ev_mods_shift) ? 0.1 : 1.0;
        double next = sl->value;
        if (sl->has_range && sl->log) {
            double t = ui_slider_to_norm(sl, sl->value);
            double dt = (1.0 / ui_slider_log_steps) * mult;
            next = ui_slider_from_norm(sl, t + dir * dt);
        }
        else {
            double eff_step = sl->step * mult;
            next = ui_slider_clamp(sl, ui_slider_clean_step(sl->value + dir * eff_step, eff_step));
        }
        ev_consume_key(ev);

        if (next != sl->value) {
            sl->value = next;
            changed = true;
        }
    }
    return changed;
}


// -----------------------------------------------------------------------------
// slider
// -----------------------------------------------------------------------------

struct ui_slider ui_slider_new(struct ui_slider_opts opts)
{
    const struct ui_slider_style *s = opts.style ? opts.style : &ui_st.slider;
    assert(s);

    bool bounded = f64_all_finite(opts.min, opts.max) && opts.max > opts.min;
    double min = bounded ? opts.min : 0.0;
    double max = bounded ? opts.max : 0.0;
    double half_span = bounded ? ui_slider_half_span(min, max) : 0.0;
    double step = f64_is_pos(opts.step)
        ? opts.step
        : (bounded ? f64_pos_or(half_span / (ui_slider_default_steps * 0.5), DBL_TRUE_MIN) : 1.0);

    bool is_log = bounded && opts.log && f64_is_pos(min) && f64_is_pos(max)
        && f64_is_pos(log(max) - log(min));

    struct ui_slider sl = {
        .w = make_ui_widget(ui_slider_default_dim(s)),
        .s = s,
        .min = min,
        .max = max,
        .step = step,
        .precision = opts.precision,
        .has_range = bounded,
        .log = is_log,
        .unit = opts.unit,
        .edit = ui_input(.mono = true, .max_len = 64),
    };
    sl.w.tabbable = true;
    sl.w.nav_keys = true;
    sl.w.ops = &ui_slider_ops;
    sl.w.id = opts.id;
    sl.w.tooltip = opts.tooltip ? ui_str_c(opts.tooltip) : ui_str_nil();
    sl.edit.w.tabbable = false;

    double v = isfinite(opts.value) ? opts.value : (bounded ? min : 0.0);
    sl.value = ui_slider_clamp(&sl, v);
    return sl;
}

void ui_slider_free(struct ui_slider *sl)
{
    if (!sl) return;
    ui_input_free(&sl->edit);
    ui_widget_free(&sl->w);
    *sl = (struct ui_slider) {0};
}

double ui_slider_value(const struct ui_slider *sl)
{
    assert(sl);
    return sl->value;
}

int64_t ui_slider_i64(const struct ui_slider *sl)
{
    double v = ui_slider_value(sl);
    if (!isfinite(v)) return 0;
    double r = round(v);
    if (r <= -0x1p63) return INT64_MIN;
    if (r >= 0x1p63) return INT64_MAX;
    return (int64_t) r;
}

int32_t ui_slider_i32(const struct ui_slider *sl)
{
    int64_t v = ui_slider_i64(sl);
    return (int32_t) locus_bound(v, (int64_t) INT32_MIN, (int64_t) INT32_MAX);
}

uint64_t ui_slider_u64(const struct ui_slider *sl)
{
    double v = ui_slider_value(sl);
    if (!isfinite(v) || v <= 0.0) return 0;
    double r = round(v);
    if (r >= 0x1p64) return UINT64_MAX;
    return (uint64_t) r;
}

uint32_t ui_slider_u32(const struct ui_slider *sl)
{
    uint64_t v = ui_slider_u64(sl);
    return (uint32_t) locus_min(v, (uint64_t) UINT32_MAX);
}

double ui_slider_f64(const struct ui_slider *sl)
{
    return ui_slider_value(sl);
}

float ui_slider_f32(const struct ui_slider *sl)
{
    double v = ui_slider_value(sl);
    if (!isfinite(v)) return 0.0f;
    return (float) locus_bound(v, -(double) FLT_MAX, (double) FLT_MAX);
}

void ui_slider_set(struct ui_slider *sl, double value)
{
    assert(sl);
    sl->value = ui_slider_clamp(sl, value);
}

static bool ui_slider_handle_buttons(struct ui_slider *sl, enum ui_slider_ev *ev_out)
{
    ev_foreach_button(ev) {
        if (ev->button != ev_button_left) continue;

        if (ev->state == ev_state_down) {
            if (!ui_widget_hover(sl)) continue;
            ev_consume_button(ev);
            if (ev->clicks >= 2) {
                ui_slider_enter_edit(sl);
                return true;
            }
            sl->drag.moved = false;
            sl->drag.mods = ev->mods;
            sl->drag.start_x = ev_mouse_pos().x;
            sl->drag.start_val = sl->value;
            ui_capture_set(&sl->w, ev_button_left);
        }
        else if (ev->state == ev_state_up && ui_capture_is(&sl->w)) {
            if (ui_slider_event_drag(sl)) *ev_out |= ui_slider_ev_changed;
            struct rect vr = ui_widget_visible_rect(&sl->w);
            bool hit = !rect_is_nil(vr) && ev_mouse_in(vr);
            bool moved = sl->drag.moved;
            sl->drag = (typeof(sl->drag)) {0};
            ui_capture_release(&sl->w);
            ev_consume_button(ev);
            if (moved) {
                *ev_out |= ui_slider_ev_done;
            }
            else if (hit) {
                ui_slider_enter_edit(sl);
                return true;
            }
        }
    }
    return false;
}

enum ui_slider_ev ui_slider_poll(struct ui_slider *sl)
{
    assert(sl);
    enum ui_slider_ev ev = sl->pending_done ? ui_slider_ev_done : ui_slider_ev_none;
    sl->pending_done = false;

    if (!ui_widget_active(sl)) {
        if (sl->editing) ui_slider_cancel_edit(sl, false);
        if (sl->drag.moved) ev |= ui_slider_ev_done;
        sl->drag = (typeof(sl->drag)) {0};
        return ev;
    }

    if (sl->editing) {
        ev |= ui_slider_event_edit(sl);
        return ev;
    }

    if (!ui_capture_is(&sl->w)) {
        if (sl->drag.moved) ev |= ui_slider_ev_done;
        sl->drag = (typeof(sl->drag)) {0};
    }

    if (ui_slider_handle_buttons(sl, &ev)) return ev;
    if (ui_slider_event_drag(sl)) ev |= ui_slider_ev_changed;
    if (ui_slider_event_keys(sl)) ev |= ui_slider_ev_changed | ui_slider_ev_done;
    return ev;
}


// -----------------------------------------------------------------------------
// render
// -----------------------------------------------------------------------------

static void ui_slider_render_fill(
        const struct ui_slider *sl, render_layer layer_fill, render_layer layer_edge)
{
    if (!sl->has_range) return;

    double t = ui_slider_to_norm(sl, sl->value);
    unit fill_w = (unit) lround((double) sl->w.w * t);
    if (fill_w <= 0) return;

    struct rgba fill = sl->w.disabled ? sl->s->disabled.fill : sl->s->fill.bg;
    render_clip_push(sl->w.r);
    render_rect(layer_fill, make_rect(sl->w.x, sl->w.y, fill_w, sl->w.h),
            (struct render_rect_opts) {
                .fill = fill,
                .radius = sl->s->radius,
            });
    if (!sl->w.disabled && fill_w > 1 && sl->w.h > 4) {
        render_rect(layer_edge,
                make_rect(sl->w.x + 1, sl->w.y + sl->w.h - 2,
                        locus_min(fill_w, sl->w.w - 2), 2),
                (struct render_rect_opts) { .fill = sl->s->fill.edge });
    }
    render_clip_pop();
}

static void ui_slider_render_text(const struct ui_slider *sl, render_layer layer_fg)
{
    unit iw = sl->w.w - (2 * sl->s->pad.w);
    unit ih = sl->w.h - (2 * sl->s->pad.h);
    if (iw <= 0 || ih <= 0) return;

    struct rect inner = make_rect(sl->w.x + sl->s->pad.w, sl->w.y + sl->s->pad.h, iw, ih);
    char buf[64];
    size_t len = ui_slider_fmt(sl, buf, sizeof(buf));
    struct str val_str = make_str(buf, len);

    struct rgba fg = sl->w.disabled ? sl->s->disabled.fg : sl->s->fg;
    struct rgba unit_fg = sl->w.disabled ? sl->s->disabled.fg : sl->s->unit.fg;
    bool has_unit = (sl->unit && sl->unit[0] != '\0');
    struct str unit_str = has_unit ? make_str_cstr(sl->unit) : str_nil();

    unit val_w = font_measure(sl->s->font, val_str).w;
    unit val_h = font_metrics(sl->s->font).line_h;
    unit val_y = sl->w.y + (sl->w.h - val_h) / 2;
    unit val_x = has_unit
        ? inner.x
        : inner.x + locus_max((inner.w - val_w) / 2, (unit) 0);

    render_clip_push(inner);
    render_text(layer_fg, sl->s->font, make_pos(val_x, val_y), val_str,
            (struct render_text_opts) { .fg = fg });

    if (has_unit) {
        unit unit_w = font_measure(sl->s->unit.font, unit_str).w;
        unit unit_h = font_metrics(sl->s->unit.font).line_h;
        unit unit_x = inner.x + inner.w - unit_w;
        unit unit_y = sl->w.y + (sl->w.h - unit_h) / 2;
        if (unit_x >= inner.x + val_w + ui_gap_sm) {
            render_text(layer_fg, sl->s->unit.font, make_pos(unit_x, unit_y), unit_str,
                    (struct render_text_opts) { .fg = unit_fg });
        }
    }
    render_clip_pop();
}

void ui_slider_render(struct ui_slider *sl)
{
    assert(sl);
    if (sl->w.w <= 0 || sl->w.h <= 0) return;

    if (sl->editing) {
        if (!ui_widget_active(sl) || ui_focus_element() != &sl->edit.w) {
            ui_slider_cancel_edit(sl, false);
        }
        else {
            sl->edit.w.r = sl->w.r;
            ui_input_render(&sl->edit);
            return;
        }
    }

    bool hover = ui_widget_hover(sl);
    bool focused = (ui_focus_element() == &sl->w) && ui_widget_active(sl);
    if (hover || ui_capture_is(&sl->w))
        engine_set_cursor(engine_cursor_hresize);

    struct rgba bg = sl->w.disabled ? sl->s->disabled.bg : sl->s->bg;
    struct rgba border = sl->w.disabled
        ? sl->s->border.idle
        : (focused ? sl->s->border.focus : (hover ? sl->s->border.hover : sl->s->border.idle));

    const render_layer layer_bg = render_layer_push(4);
    render_rect(layer_bg, sl->w.r, (struct render_rect_opts) {
        .fill = bg,
        .radius = sl->s->radius,
    });

    ui_slider_render_fill(sl, layer_bg + 1, layer_bg + 2);

    render_rect(layer_bg + 2, sl->w.r, (struct render_rect_opts) {
        .stroke = border,
        .stroke_width = 1.0f,
        .radius = sl->s->radius,
    });

    ui_slider_render_text(sl, layer_bg + 3);
    render_layer_pop();
}
