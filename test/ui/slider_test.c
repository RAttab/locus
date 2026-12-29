/* slider_test.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void slider_type_str(struct ui_slider *sl, const char *str)
{
    for (const char *p = str; *p; ++p) {
        ev_inject_text((uint32_t) (unsigned char) *p);
        (void) ui_slider_event(sl);
    }
}

struct slider_drag_case
{
    double init;
    double min;
    double max;
    double step;
    enum ev_mods mods;
    unit dx;
    struct { double val; bool changed; } exp;
};

static void slider_check_drag_case(
        struct test_loc loc, const struct slider_drag_case *c)
{
    test_scope_push(loc, "init=%.2f [%.2f,%.2f] step=%.2f mods=%u dx=%ld",
                    c->init, c->min, c->max, c->step, c->mods, c->dx);
    ui_test_begin();

    struct ui_slider sl = ui_slider(
            .value = c->init, .min = c->min, .max = c->max,
            .step = c->step, .precision = 2);
    sl.w.r = make_rect(10, 10, 200, sl.w.size.h);

    struct pos start = make_pos(sl.w.x + 100, sl.w.y + sl.w.h / 2);
    ev_inject_mouse(start, true);
    ev_inject_button(ev_button_left, ev_state_down, c->mods);
    expect(!ui_slider_event(&sl));
    expect(ui_capture_is(&sl.w));
    ev_inject_reset();

    ev_inject_mouse(make_pos(start.x + c->dx, start.y), true);
    expect_eq(ui_slider_event(&sl), c->exp.changed);
    expect_near(ui_slider_value(&sl), c->exp.val, 1e-6);

    ev_inject_button(ev_button_left, ev_state_up, c->mods);
    expect(!ui_slider_event(&sl));
    expect(!ui_capture_any());
    expect_eq(sl.editing, (bool) !c->exp.changed);

    ui_slider_free(&sl);
    ui_test_end();
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_slider_modes_and_render(void)
{
    ui_test_begin();

    // Bounded mode clamps initial and set values.
    struct ui_slider b = ui_slider(
            .value = 120.0, .min = 1.0, .max = 50.0, .step = 0.5,
            .precision = 1, .unit = "ft", .id = "radius");
    expect(b.has_range);
    expect(b.w.tabbable);
    expect_eq(b.w.size.h, ui_ctrl_h);
    expect_near(ui_slider_value(&b), 50.0, 1e-9);
    ui_slider_set(&b, -10.0);
    expect_near(ui_slider_value(&b), 1.0, 1e-9);

    // Unbounded mode when min == 0 && max == 0 && !has_range.
    struct ui_slider u = ui_slider(.value = -42.5, .step = 1.0, .precision = 1);
    expect(!u.has_range);
    expect_near(ui_slider_value(&u), -42.5, 1e-9);
    ui_slider_set(&u, 999.0);
    expect_near(ui_slider_value(&u), 999.0, 1e-9);

    b.w.r = make_rect(0, 0, 180, b.w.size.h);
    u.w.r = make_rect(0, 40, 180, u.w.size.h);
    ui_slider_render(&b);
    ui_slider_render(&u);
    ui_widget_disable(&b);
    ui_slider_render(&b);
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    // Subnormal span produces a positive finite step (>= DBL_TRUE_MIN).
    struct ui_slider sub = ui_slider(.value = 0.0, .min = 0.0, .max = DBL_TRUE_MIN);
    expect(sub.has_range);
    expect(f64_is_pos(sub.step));
    expect_eq(sub.step, DBL_TRUE_MIN);
    ui_slider_free(&sub);

    // Deactivating slider in edit mode clears edit.was_focused cleanly.
    struct ui_panel *ep = ui_panel_alloc_title(make_dim(220, 120), "sl_deact");
    require_not_null(ep);
    struct ui_slider esl = ui_slider(.value = 10.0, .min = 0.0, .max = 50.0);
    ui_layout_build(ep) { ui_item(&esl, .w = ui_grow(1)); }
    ui_panel_render(ep, make_rect(0, 0, 220, 120));
    render_clear();
    struct pos emid = make_pos(esl.w.x + esl.w.w / 2, esl.w.y + esl.w.h / 2);
    ev_inject_mouse(emid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect(!ui_slider_event(&esl));
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect(!ui_slider_event(&esl));
    expect(esl.editing);
    expect(!ui_slider_event(&esl));
    expect(esl.edit.was_focused);
    ui_widget_deactivate(&esl.w);
    expect(!esl.editing);
    expect(!esl.edit.was_focused);
    expect_null(ui_focus_element());
    ui_panel_free(ep);

    ui_slider_free(&u);
    ui_slider_free(&b);
    ui_test_end();
}

static void t_slider_drag_scrub_modifiers(void)
{
    static const struct slider_drag_case cases[] = {
        // Below 3 DIP threshold: does not scrub.
        { 50.0, 0.0, 100.0, 1.0, ev_mods_nil, 2, { 50.0, false } },
        // Bounded scrub across 200px width: +50px -> +25.0; Shift -> +2.5; Ctrl -> snap to step.
        { 20.0, 0.0, 100.0, 5.0, ev_mods_nil, 50, { 45.0, true } },
        { 20.0, 0.0, 100.0, 5.0, ev_mods_shift, 50, { 22.5, true } },
        { 20.0, 0.0, 100.0, 10.0, ev_mods_ctrl, 34, { 40.0, true } },
        { 20.0, 0.0, 100.0, 1.0, ev_mods_nil, 500, { 100.0, true } },
        { 20.0, 0.0, 100.0, 1.0, ev_mods_nil, -500, { 0.0, true } },
        // Unbounded scrub: step per 2 DIP (step=2, dx=10 -> +10; Shift -> +1).
        { 10.0, 0.0, 0.0, 2.0, ev_mods_nil, 10, { 20.0, true } },
        { 10.0, 0.0, 0.0, 2.0, ev_mods_shift, 10, { 11.0, true } },
    };
    for (size_t i = 0; i < array_len(cases); ++i)
        slider_check_drag_case(test_loc_here(), &cases[i]);
}

static void t_slider_inline_edit(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(220, 120), "sl");
    require_not_null(p);

    struct ui_slider sl = ui_slider(.value = 10.0, .min = 0.0, .max = 50.0, .precision = 1);
    struct ui_button other = ui_button(.text = "Other");
    ui_layout_build(p) {
        ui_item(&sl, .w = ui_grow(1));
        ui_item(&other);
    }
    ui_panel_render(p, make_rect(0, 0, 220, 120));
    render_clear();

    // Click without drag enters inline edit mode with full text selected.
    struct pos mid = make_pos(sl.w.x + sl.w.w / 2, sl.w.y + sl.w.h / 2);
    ev_inject_mouse(mid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect(!ui_slider_event(&sl));
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect(!ui_slider_event(&sl));
    expect(sl.editing);
    expect_eq(ui_focus_element(), &sl.edit.w);
    expect_eq(sl.edit.anchor, 0);
    expect_eq(sl.edit.carret, sl.edit.buf.len);

    ui_slider_render(&sl);
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    // Typing immediately replaces the pre-selected text; Return clamps & commits.
    slider_type_str(&sl, "75.5");
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    expect(ui_slider_event(&sl));
    expect(!sl.editing);
    expect_near(ui_slider_value(&sl), 50.0, 1e-9);
    expect_eq(ui_focus_element(), &sl.w);

    // Drag-selecting a substring inside edit mode replaces just that slice.
    ev_inject_mouse(mid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect(!ui_slider_event(&sl));
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect(!ui_slider_event(&sl));
    expect(sl.editing);
    expect_str_eq(strbuf_cstr(&sl.edit.buf), "50.0");

    struct rect inner = ui_rect_inset(sl.edit.w.r, sl.edit.s->pad);
    unit x0 = inner.x + font_cursor(sl.edit.s->font, strbuf_str(&sl.edit.buf), 0).x;
    unit x2 = inner.x + font_cursor(sl.edit.s->font, strbuf_str(&sl.edit.buf), 2).x;
    ev_inject_mouse(make_pos(x0, mid.y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect(!ui_slider_event(&sl));
    ev_inject_mouse(make_pos(x2, mid.y), true);
    expect(!ui_slider_event(&sl));
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect(!ui_slider_event(&sl));
    expect_eq(sl.edit.anchor, 0);
    expect_eq(sl.edit.carret, 2);

    slider_type_str(&sl, "25");
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    expect(ui_slider_event(&sl));
    expect(!sl.editing);
    expect_near(ui_slider_value(&sl), 25.0, 1e-9);

    // Double-click enters edit mode; Escape cancels without mutating value.
    ev_inject_mouse(mid, true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    expect(!ui_slider_event(&sl));
    expect(sl.editing);
    slider_type_str(&sl, "12.0");
    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    expect(!ui_slider_event(&sl));
    expect(!sl.editing);
    expect_near(ui_slider_value(&sl), 25.0, 1e-9);
    expect_eq(ui_focus_element(), &sl.w);

    // Focus loss cancels edit without mutating value.
    ev_inject_mouse(mid, true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    (void) ui_slider_event(&sl);
    expect(sl.editing);
    slider_type_str(&sl, "5.0");
    ui_focus_acquire(p, &other.w);
    expect(!ui_slider_event(&sl));
    expect(!sl.editing);
    expect_near(ui_slider_value(&sl), 25.0, 1e-9);

    ui_panel_free(p);
    ui_test_end();
}

static void t_slider_keyboard_nudge(void)
{
    ui_test_begin();

    struct ui_slider sl = ui_slider(.value = 10.0, .min = 0.0, .max = 20.0, .step = 2.0);
    sl.w.r = make_rect(0, 0, 180, sl.w.size.h);

    // Unfocused ignores arrow keys.
    ev_inject_key(ev_key_right, ev_state_down, ev_mods_nil);
    expect(!ui_slider_event(&sl));
    expect_not_null(ev_next_key(nullptr));
    expect_near(ui_slider_value(&sl), 10.0, 1e-9);
    ev_inject_reset();

    // Focused nudges by step and 0.1x step with Shift.
    ui_focus_acquire(nullptr, &sl.w);
    ev_inject_key(ev_key_right, ev_state_down, ev_mods_nil);
    expect(ui_slider_event(&sl));
    expect_near(ui_slider_value(&sl), 12.0, 1e-9);
    expect_null(ev_next_key(nullptr));

    ev_inject_key(ev_key_left, ev_state_down, ev_mods_shift);
    expect(ui_slider_event(&sl));
    expect_near(ui_slider_value(&sl), 11.8, 1e-9);

    // Disabled ignores keys.
    ui_widget_disable(&sl);
    ev_inject_key(ev_key_right, ev_state_down, ev_mods_nil);
    expect(!ui_slider_event(&sl));
    expect_near(ui_slider_value(&sl), 11.8, 1e-9);

    ui_slider_free(&sl);
    ui_test_end();
}

static void t_slider_nonfinite_and_extreme_bounds(void)
{
    ui_test_begin();

    // Non-finite min/max/value/step fall back cleanly to finite defaults.
    struct ui_slider s_nan = ui_slider(
            .value = NAN, .min = NAN, .max = 10.0, .step = NAN);
    expect(!s_nan.has_range);
    expect_near(ui_slider_value(&s_nan), 0.0, 1e-9);
    expect(isfinite(s_nan.step) && s_nan.step > 0.0);
    ui_slider_free(&s_nan);

    struct ui_slider s_inf = ui_slider(
            .value = INFINITY, .min = 5.0, .max = INFINITY, .step = -2.0);
    expect(!s_inf.has_range);
    expect_near(ui_slider_value(&s_inf), 0.0, 1e-9);
    expect(isfinite(s_inf.step) && s_inf.step > 0.0);
    ui_slider_free(&s_inf);

    struct ui_slider s_bnd_nan = ui_slider(
            .value = NAN, .min = 10.0, .max = 20.0, .step = INFINITY);
    expect(s_bnd_nan.has_range);
    expect_near(ui_slider_value(&s_bnd_nan), 10.0, 1e-9);
    expect(isfinite(s_bnd_nan.step) && s_bnd_nan.step > 0.0);
    ui_slider_free(&s_bnd_nan);

    // Wide finite range [-1e308, 1e308] avoids (max - min) overflow on init, drag, and render.
    struct ui_slider wide = ui_slider(.value = 0.0, .min = -1e308, .max = 1e308);
    expect(wide.has_range);
    expect(isfinite(wide.step) && wide.step > 0.0);
    wide.w.r = make_rect(10, 10, 200, wide.w.size.h);

    ui_slider_set(&wide, NAN);
    expect_near(ui_slider_value(&wide), 0.0, 1e-9);
    ui_slider_set(&wide, INFINITY);
    expect_near(ui_slider_value(&wide), 0.0, 1e-9);

    ui_slider_render(&wide);
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    struct pos start = make_pos(wide.w.x + 100, wide.w.y + wide.w.h / 2);
    ev_inject_mouse(start, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_slider_event(&wide);
    ev_inject_mouse(make_pos(start.x + 50, start.y), true);
    expect(ui_slider_event(&wide));
    expect(isfinite(ui_slider_value(&wide)) && ui_slider_value(&wide) > 0.0);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_slider_event(&wide);
    ev_inject_reset();

    ui_slider_free(&wide);
    ui_test_end();
}

static void t_slider_edit_exit_releases_capture(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(220, 120), "cap");
    require_not_null(p);

    struct ui_slider sl = ui_slider(.value = 10.0, .min = 0.0, .max = 50.0, .step = 1.0);
    struct ui_button other = ui_button(.text = "Other");
    ui_layout_build(p) {
        ui_col(.gap = 4) {
            ui_item(&sl, .w = ui_grow(1));
            ui_item(&other);
        }
    }
    ui_panel_render(p, make_rect(0, 0, 220, 120));
    render_clear();

    struct pos mid = make_pos(sl.w.x + sl.w.w / 2, sl.w.y + sl.w.h / 2);

    // 1. Escape while dragging selection inside inline edit releases capture.
    ev_inject_mouse(mid, true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    (void) ui_slider_event(&sl);
    expect(sl.editing);

    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 1);
    (void) ui_slider_event(&sl);
    expect(ui_capture_is(&sl.edit.w));

    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    (void) ui_slider_event(&sl);
    expect(!sl.editing);
    expect(!ui_capture_any());
    ev_inject_reset();

    // 2. Blur while dragging selection inside inline edit releases capture on event and render.
    ev_inject_mouse(mid, true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    (void) ui_slider_event(&sl);
    expect(sl.editing);

    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 1);
    (void) ui_slider_event(&sl);
    expect(ui_capture_is(&sl.edit.w));

    ui_focus_acquire(p, &other.w);
    ui_slider_render(&sl);
    render_clear();
    expect(!sl.editing);
    expect(!ui_capture_any());

    // 3. Double-clicking while slider holds drag capture releases capture on entering edit.
    ev_inject_reset();
    ev_inject_mouse(mid, true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 1);
    (void) ui_slider_event(&sl);
    expect(ui_capture_is(&sl.w));
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    (void) ui_slider_event(&sl);
    expect(sl.editing);
    expect(!ui_capture_is(&sl.w));
    expect(!ui_capture_any());
    ev_inject_reset();

    ui_panel_free(p);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

struct slider_fuzz_state
{
    struct ui_panel *panel;
    struct ui_slider sl;
    struct ui_widget other;
    bool tracked_edit;
    double pre_edit_val;
};

static double slider_fuzz_double(struct test_fuzz *fz)
{
    static constexpr double edges[] = {
        0.0, -0.0, 1.0, -1.0, 0.001, 100.0, -100.0,
        1e12, -1e12, 1e308, -1e308, 1e-308, -1e-308,
        NAN, INFINITY, -INFINITY,
    };

    if (test_fuzz_bool(fz))
        return edges[test_fuzz_index(fz, array_len(edges))];
    return test_fuzz_f64(fz, -1000.0, 1000.0);
}

static void slider_fuzz_sync_edit_track(struct slider_fuzz_state *s)
{
    if (s->sl.editing && !s->tracked_edit) {
        s->tracked_edit = true;
        s->pre_edit_val = s->sl.value;
    }
    else if (!s->sl.editing) {
        s->tracked_edit = false;
    }
}

static void slider_fuzz_check_invariants(
        struct test_loc loc, const struct slider_fuzz_state *s)
{
    const struct ui_slider *sl = &s->sl;
    test_scope_push(loc, "val=%.6g range=%d [%.6g,%.6g] step=%.6g edit=%d",
                    sl->value, sl->has_range, sl->min, sl->max, sl->step, sl->editing);

    ui_test_check_globals(loc);

    expect(isfinite(sl->value));
    expect_eq(ui_slider_f64(sl), sl->value);
    expect(isfinite(ui_slider_f32(sl)));
    int64_t si64 = ui_slider_i64(sl);
    int32_t si32 = ui_slider_i32(sl);
    uint64_t su64 = ui_slider_u64(sl);
    uint32_t su32 = ui_slider_u32(sl);
    expect_eq(si32, (int32_t) locus_bound(si64, (int64_t) INT32_MIN, (int64_t) INT32_MAX));
    expect_eq(su32, (uint32_t) locus_min(su64, (uint64_t) UINT32_MAX));
    if (sl->value <= 0.0) expect_eq(su64, 0ULL);
    expect(isfinite(sl->step));
    expect_gt(sl->step, 0.0);
    if (sl->has_range) {
        expect(isfinite(sl->min));
        expect(isfinite(sl->max));
        expect_le(sl->min, sl->max);
        expect_ge(sl->value, sl->min);
        expect_le(sl->value, sl->max);
    }

    if (ui_capture_is(&sl->w))
        expect(ui_widget_active(&sl->w));
    if (ui_capture_is(&sl->edit.w))
        expect(sl->editing);

    expect_le(sl->edit.carret, sl->edit.buf.len);
    expect_le(sl->edit.anchor, sl->edit.buf.len);
    expect_ge(sl->edit.scroll_x, 0);
    if (sl->edit.max_len)
        expect_le(sl->edit.buf.len, sl->edit.max_len);
    if (sl->edit.buf.str)
        expect_eq(sl->edit.buf.str[sl->edit.buf.len], '\0');

    test_scope_pop();
}

static void slider_fuzz_recreate(struct test_fuzz *fz, struct slider_fuzz_state *s)
{
    if (s->panel) ui_layout_tree_clear(&s->panel->layout);
    ui_slider_free(&s->sl);
    s->tracked_edit = false;

    double min = 0.0;
    double max = 0.0;
    if (test_fuzz_chance(fz, 3, 4)) {
        min = slider_fuzz_double(fz);
        max = slider_fuzz_double(fz);
    }

    static const char *const units[] = { nullptr, "", "px", "ft", "%" };
    s->sl = ui_slider(
            .value = slider_fuzz_double(fz),
            .min = min,
            .max = max,
            .step = slider_fuzz_double(fz),
            .precision = (uint8_t) test_fuzz_range(fz, 0, 8),
            .unit = units[test_fuzz_index(fz, array_len(units))]);
    if (s->panel) {
        ui_layout_build(s->panel) {
            ui_item(&s->sl);
        }
    }
    s->sl.w.r = make_rect(
            10, 10,
            (unit) test_fuzz_range(fz, 0, 320),
            s->sl.w.size.h);
}

static void slider_fuzz_op_drag(struct test_fuzz *fz, struct slider_fuzz_state *s)
{
    struct ui_slider *sl = &s->sl;
    struct pos start = make_pos(
            sl->w.x + (unit) test_fuzz_irange(fz, -6, locus_max(sl->w.w + 6, (unit) 12)),
            sl->w.y + (unit) test_fuzz_irange(fz, -2, locus_max(sl->w.h + 2, (unit) 6)));

    enum ev_mods mods = ev_mods_nil;
    if (test_fuzz_chance(fz, 1, 3)) mods |= ev_mods_shift;
    if (test_fuzz_chance(fz, 1, 3)) mods |= ev_mods_ctrl;

    bool was_active = ui_widget_active(&sl->w);
    double prev_val = ui_slider_value(sl);
    uint8_t clicks = test_fuzz_chance(fz, 1, 4) ? 2 : 1;
    ev_inject_mouse(start, true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, mods, clicks);
    bool changed = ui_slider_event(sl);
    if (!was_active) {
        expect(!changed);
        expect_eq(ui_slider_value(sl), prev_val);
        expect_not_null(ev_next_button(nullptr));
        ev_inject_reset();
        return;
    }

    size_t moves = test_fuzz_range(fz, 0, 3);
    unit x = start.x;
    for (size_t i = 0; i < moves; ++i) {
        x += (unit) test_fuzz_irange(fz, -400, 400);
        ev_inject_mouse(make_pos(x, start.y), true);
        (void) ui_slider_event(sl);
    }

    if (test_fuzz_chance(fz, 4, 5)) {
        ev_inject_button(ev_button_left, ev_state_up, mods);
        (void) ui_slider_event(sl);
    }
    ev_inject_reset();
    slider_fuzz_sync_edit_track(s);
}

static void slider_fuzz_op_key_text(struct test_fuzz *fz, struct slider_fuzz_state *s)
{
    static constexpr uint16_t keys[] = {
        ev_key_left, ev_key_right, ev_key_up, ev_key_down,
        ev_key_home, ev_key_end, ev_key_backspace, ev_key_delete,
        ev_key_return, ev_key_escape, 'a', 'c', 'v', 'x',
    };

    if (!s->sl.editing && test_fuzz_chance(fz, 2, 3))
        ui_focus_acquire(s->panel, &s->sl.w);

    bool was_active = ui_widget_active(&s->sl.w);
    bool was_editing = s->sl.editing;
    bool had_edit_focus = was_editing && (ui_focus_element() == &s->sl.edit.w);
    double prev_val = ui_slider_value(&s->sl);
    bool is_escape = false;
    bool is_commit = false;

    if (test_fuzz_chance(fz, 1, 5)) {
        ev_inject_mouse(ui_test_rect_mid(s->sl.w.r), true);
        ev_inject_scroll(0.0, test_fuzz_bool(fz) ? 1.0 : -1.0);
    }

    if (test_fuzz_bool(fz)) {
        static const char *const snippets[] = {
            "0", "-42.5", "1e309", "nan", "inf", "abc", "999999999", ".25", "-0.0",
        };
        const char *txt = snippets[test_fuzz_index(fz, array_len(snippets))];
        for (const char *p = txt; *p; ++p)
            ev_inject_text((uint32_t) (unsigned char) *p);
    }
    else {
        uint16_t key = keys[test_fuzz_index(fz, array_len(keys))];
        enum ev_mods mods = ev_mods_nil;
        if (key == 'a' || key == 'c' || key == 'v' || key == 'x') {
            mods = ev_mods_ctrl;
        }
        else {
            if (test_fuzz_chance(fz, 1, 3)) mods |= ev_mods_shift;
            if (test_fuzz_chance(fz, 1, 4)) mods |= ev_mods_ctrl;
        }
        is_escape = (key == ev_key_escape) && ev_mods_eq(mods, ev_mods_nil);
        is_commit = (key == ev_key_return) && (mods == ev_mods_nil || mods == ev_mods_caps_lock);
        ev_inject_key(key, ev_state_down, mods);
    }

    bool changed = ui_slider_event(&s->sl);
    if (!was_active) {
        expect(!changed);
        expect_eq(ui_slider_value(&s->sl), prev_val);
    }
    else if (was_editing && is_escape && !s->sl.editing && s->tracked_edit) {
        expect(!changed);
        expect_eq(ui_slider_value(&s->sl), s->pre_edit_val);
    }
    else if (was_editing && had_edit_focus && is_commit) {
        expect(!s->sl.editing);
    }
    ev_inject_reset();
    slider_fuzz_sync_edit_track(s);
}

static void slider_fuzz_op_set_recreate(struct test_fuzz *fz, struct slider_fuzz_state *s)
{
    if (test_fuzz_chance(fz, 2, 3)) {
        double v = slider_fuzz_double(fz);
        double before = ui_slider_value(&s->sl);
        ui_slider_set(&s->sl, v);
        if (isfinite(v)) {
            double exp = s->sl.has_range ? locus_bound(v, s->sl.min, s->sl.max) : v;
            expect_eq(ui_slider_value(&s->sl), exp);
        }
        else {
            expect_eq(ui_slider_value(&s->sl), before);
        }
        if (s->sl.editing) s->pre_edit_val = ui_slider_value(&s->sl);
    }
    else {
        slider_fuzz_recreate(fz, s);
    }
}

static void slider_fuzz_op_flags_focus(struct test_fuzz *fz, struct slider_fuzz_state *s)
{
    switch (test_fuzz_range(fz, 0, 6))
    {
    case 0: { ui_widget_hide(&s->sl.w); break; }
    case 1: { ui_widget_show(&s->sl.w); break; }
    case 2: { ui_widget_disable(&s->sl.w); break; }
    case 3: { ui_widget_enable(&s->sl.w); break; }
    case 4: {
        bool was_edit = s->sl.editing;
        ui_focus_acquire(nullptr, &s->other);
        if (was_edit && s->tracked_edit) {
            expect(!ui_slider_event(&s->sl));
            expect(!s->sl.editing);
            expect_eq(ui_slider_value(&s->sl), s->pre_edit_val);
            s->tracked_edit = false;
        }
        break;
    }
    case 5: { ui_focus_reset(); break; }
    default: {
        static constexpr unit ws[] = { 0, 2, 16, 80, 200, 480 };
        s->sl.w.r = make_rect(10, 10, ws[test_fuzz_index(fz, array_len(ws))], s->sl.w.size.h);
        break;
    }
    }
    slider_fuzz_sync_edit_track(s);
}

static void slider_fuzz_op_render(struct test_fuzz *fz, struct slider_fuzz_state *s)
{
    ui_slider_render(&s->sl);
    ui_test_check_render_flush(test_loc_here());
    slider_fuzz_sync_edit_track(s);

    if (test_fuzz_chance(fz, 1, 3)) {
        double v0 = ui_slider_value(&s->sl);
        bool e0 = s->sl.editing;
        ui_slider_render(&s->sl);
        ui_test_check_render_flush(test_loc_here());
        expect_eq(ui_slider_value(&s->sl), v0);
        expect_eq(s->sl.editing, e0);
        ui_test_check_measure(test_loc_here(), &s->sl.w);
    }
}

static void t_slider_fuzz(void)
{
    static const test_fuzz_op_t(struct slider_fuzz_state) ops[] = {
        { 5, "drag",         slider_fuzz_op_drag },
        { 5, "key_text",     slider_fuzz_op_key_text },
        { 4, "set_recreate", slider_fuzz_op_set_recreate },
        { 3, "flags_focus",  slider_fuzz_op_flags_focus },
        { 4, "render",       slider_fuzz_op_render },
    };

    ui_test_begin();

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(128);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        ev_inject_reset();
        ui_clipboard_clear();
        ui_focus_reset();
        ui_tooltip_unset();

        struct slider_fuzz_state s = {
            .panel = ui_panel_alloc_menu(make_dim(120, 40)),
            .other = make_ui_widget(make_dim(40, 20)),
        };
        require_not_null(s.panel);
        s.other.tabbable = true;
        slider_fuzz_recreate(&fz, &s);
        slider_fuzz_op_render(&fz, &s);
        slider_fuzz_check_invariants(test_loc_here(), &s);

        test_fuzz_steps(&fz, &s, ops, 8, 48, slider_fuzz_check_invariants);

    ui_panel_free(s.panel);
    ui_widget_free(&s.other);
    ui_tooltip_unset();
    ui_clipboard_clear();
    ev_inject_reset();
    ui_test_check_teardown(test_loc_here());
}

    ui_test_end();
}

static void t_slider_poll_done_signals(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(220, 120), "sl");
    require_not_null(p);

    struct ui_slider sl = ui_slider(.value = 10.0, .min = 0.0, .max = 100.0, .step = 5.0);
    ui_layout_build(p) { ui_item(&sl, .w = ui_grow(1)); }
    ui_panel_render(p, make_rect(0, 0, 220, 120));
    render_clear();

    struct pos mid = ui_test_rect_mid(sl.w.r);

    // 1. Click without drag enters edit without done; Escape cancels without done.
    ev_inject_mouse(mid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_slider_poll(&sl), ui_slider_ev_none);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_slider_poll(&sl), ui_slider_ev_none);
    expect(sl.editing);
    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    expect_eq(ui_slider_poll(&sl), ui_slider_ev_none);
    expect(!sl.editing);

    // 2. Inline edit Return commit emits changed | done.
    ev_inject_reset();
    ev_inject_mouse(mid, true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    expect_eq(ui_slider_poll(&sl), ui_slider_ev_none);
    slider_type_str(&sl, "25");
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    expect_eq(ui_slider_poll(&sl), ui_slider_ev_changed | ui_slider_ev_done);
    expect_near(ui_slider_value(&sl), 25.0, 1e-9);

    // 3. Discrete arrow-key change emits changed | done; clamped no-op emits none.
    ev_inject_key(ev_key_right, ev_state_down, ev_mods_nil);
    expect_eq(ui_slider_poll(&sl), ui_slider_ev_changed | ui_slider_ev_done);
    expect_near(ui_slider_value(&sl), 30.0, 1e-9);
    ui_slider_set(&sl, 100.0);
    ev_inject_key(ev_key_right, ev_state_down, ev_mods_nil);
    expect_eq(ui_slider_poll(&sl), ui_slider_ev_none);

    // 4. Drag emits changed while moving and done on mouse-up.
    ev_inject_reset();
    ev_inject_mouse(mid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_slider_poll(&sl), ui_slider_ev_none);
    ev_inject_mouse(make_pos(mid.x - 20, mid.y), true);
    expect_eq(ui_slider_poll(&sl), ui_slider_ev_changed);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_slider_poll(&sl), ui_slider_ev_done);

    // 5. External capture loss while drag.moved emits done.
    ev_inject_reset();
    ev_inject_mouse(mid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_slider_poll(&sl), ui_slider_ev_none);
    ev_inject_mouse(make_pos(mid.x - 20, mid.y), true);
    expect_eq(ui_slider_poll(&sl), ui_slider_ev_changed);
    ui_capture_clear();
    expect_eq(ui_slider_poll(&sl), ui_slider_ev_done);
    expect_eq(ui_slider_poll(&sl), ui_slider_ev_none);
    ev_inject_reset();

    // 6. Deactivate while drag.moved latches pending_done and drains on next poll.
    ev_inject_mouse(mid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_slider_poll(&sl), ui_slider_ev_none);
    ev_inject_mouse(make_pos(mid.x - 20, mid.y), true);
    expect_eq(ui_slider_poll(&sl), ui_slider_ev_changed);
    ui_panel_hide(p);
    expect(sl.pending_done);
    ui_panel_show(p);
    expect_eq(ui_slider_poll(&sl), ui_slider_ev_done);
    expect_eq(ui_slider_poll(&sl), ui_slider_ev_none);
    ev_inject_reset();

    ui_panel_free(p);
    ui_test_end();
}

static void t_slider_numeric_readers(void)
{
    ui_test_begin();

    struct ui_slider sl = ui_slider(.value = 0.0, .step = 1.0);

    // Rounding to nearest integer (halfway away from zero via round()).
    ui_slider_set(&sl, 2.4);
    expect_eq(ui_slider_i64(&sl), 2LL);
    expect_eq(ui_slider_i32(&sl), 2);
    expect_eq(ui_slider_u64(&sl), 2ULL);
    expect_eq(ui_slider_u32(&sl), 2U);
    expect_near(ui_slider_f64(&sl), 2.4, 1e-12);
    expect_near(ui_slider_f32(&sl), 2.4f, 1e-6);

    ui_slider_set(&sl, 2.5);
    expect_eq(ui_slider_i32(&sl), 3);
    expect_eq(ui_slider_u32(&sl), 3U);

    ui_slider_set(&sl, -2.5);
    expect_eq(ui_slider_i64(&sl), -3LL);
    expect_eq(ui_slider_i32(&sl), -3);
    expect_eq(ui_slider_u64(&sl), 0ULL);
    expect_eq(ui_slider_u32(&sl), 0U);

    // Saturation at 32-bit, 64-bit, and float extremes without UB.
    ui_slider_set(&sl, 1e12);
    expect_eq(ui_slider_i64(&sl), 1000000000000LL);
    expect_eq(ui_slider_i32(&sl), INT32_MAX);
    expect_eq(ui_slider_u64(&sl), 1000000000000ULL);
    expect_eq(ui_slider_u32(&sl), UINT32_MAX);

    ui_slider_set(&sl, -1e12);
    expect_eq(ui_slider_i64(&sl), -1000000000000LL);
    expect_eq(ui_slider_i32(&sl), INT32_MIN);
    expect_eq(ui_slider_u64(&sl), 0ULL);

    ui_slider_set(&sl, 1e300);
    expect_eq(ui_slider_i64(&sl), INT64_MAX);
    expect_eq(ui_slider_i32(&sl), INT32_MAX);
    expect_eq(ui_slider_u64(&sl), UINT64_MAX);
    expect_eq(ui_slider_u32(&sl), UINT32_MAX);
    expect_eq(ui_slider_f32(&sl), FLT_MAX);

    ui_slider_set(&sl, -1e300);
    expect_eq(ui_slider_i64(&sl), INT64_MIN);
    expect_eq(ui_slider_i32(&sl), INT32_MIN);
    expect_eq(ui_slider_u64(&sl), 0ULL);
    expect_eq(ui_slider_u32(&sl), 0U);
    expect_eq(ui_slider_f32(&sl), -FLT_MAX);

    ui_slider_free(&sl);
    ui_test_end();
}

static void t_slider_log_scale(void)
{
    ui_test_begin();

    // Log slider on [0.1, 10.0]: geometric midpoint is 1.0 (t = 0.5).
    struct ui_slider sl = ui_slider(
            .value = 1.0, .min = 0.1, .max = 10.0, .step = 0.05,
            .precision = 2, .log = true, .unit = "x");
    sl.w.r = make_rect(10, 10, 200, 22);
    expect(sl.log);

    // Dragging -50px (-25% of width) from 1.0 (t=0.5) moves to t=0.25 -> 10^-0.5 ~= 0.3162.
    ev_inject_mouse(make_pos(110, 20), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_slider_poll(&sl), ui_slider_ev_none);
    ev_inject_reset();
    ev_inject_mouse(make_pos(60, 20), true);
    expect_eq(ui_slider_poll(&sl), ui_slider_ev_changed);
    expect_near(ui_slider_value(&sl), sqrt(0.1), 1e-6);

    // Dragging +50px (+25% of width) from start moves to t=0.75 -> 10^+0.5 ~= 3.1623.
    ev_inject_mouse(make_pos(160, 20), true);
    expect_eq(ui_slider_poll(&sl), ui_slider_ev_changed);
    expect_near(ui_slider_value(&sl), sqrt(10.0), 1e-6);

    // Dragging to exact left bound clamps cleanly to min.
    ev_inject_mouse(make_pos(0, 20), true);
    expect_eq(ui_slider_poll(&sl), ui_slider_ev_changed);
    expect_near(ui_slider_value(&sl), 0.1, 1e-12);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_slider_poll(&sl), ui_slider_ev_done);
    ev_inject_reset();

    // Shift fine drag scales log step by 0.1x.
    ui_slider_set(&sl, 1.0);
    ev_inject_mouse(make_pos(110, 20), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_shift);
    (void) ui_slider_poll(&sl);
    ev_inject_reset();
    ev_inject_mouse(make_pos(60, 20), true); // -25% * 0.1 = -2.5% -> t = 0.475 -> 10^-0.05
    expect_eq(ui_slider_poll(&sl), ui_slider_ev_changed);
    expect_near(ui_slider_value(&sl), pow(10.0, -0.05), 1e-6);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_shift);
    (void) ui_slider_poll(&sl);
    ev_inject_reset();

    // Non-positive min, equal bounds, NaN/Inf fall back cleanly to linear.
    struct ui_slider bad0 = ui_slider(.value = 1.0, .min = 0.0, .max = 10.0, .log = true);
    expect(!bad0.log);
    ui_slider_free(&bad0);

    struct ui_slider bad_neg = ui_slider(.value = 1.0, .min = -1.0, .max = 10.0, .log = true);
    expect(!bad_neg.log);
    expect(bad_neg.has_range);
    ui_slider_free(&bad_neg);

    struct ui_slider bad_eq = ui_slider(.value = 5.0, .min = 5.0, .max = 5.0, .log = true);
    expect(!bad_eq.log);
    expect(!bad_eq.has_range);
    ui_slider_free(&bad_eq);

    struct ui_slider bad_nan = ui_slider(.value = NAN, .min = NAN, .max = 10.0, .log = true);
    expect(!bad_nan.log);
    expect(!bad_nan.has_range);
    expect(isfinite(ui_slider_value(&bad_nan)));
    ui_slider_free(&bad_nan);

    struct ui_slider bad_inf = ui_slider(.value = INFINITY, .min = 1.0, .max = INFINITY, .log = true);
    expect(!bad_inf.log);
    expect(!bad_inf.has_range);
    expect(isfinite(ui_slider_value(&bad_inf)));
    ui_slider_free(&bad_inf);

    // Wide log slider [1e-6, 1e6]: arrow keys step smoothly across every decade in log space.
    struct ui_slider wide = ui_slider(.value = 1e-6, .min = 1e-6, .max = 1e6, .log = true);
    wide.w.r = make_rect(10, 40, 200, 22);
    expect(wide.log);
    ui_focus_acquire(nullptr, &wide.w);

    ev_inject_key(ev_key_right, ev_state_down, ev_mods_nil);
    expect_eq(ui_slider_poll(&wide), ui_slider_ev_changed | ui_slider_ev_done);
    // 1/50 of 12 decades = 10^(-6 + 0.24) = 10^-5.76 (does NOT jump straight to 1e4!)
    expect_near(ui_slider_value(&wide), pow(10.0, -5.76), 1e-10);
    expect_lt(ui_slider_value(&wide), 1e-5);

    // 24 more Right steps reach exact geometric midpoint 1.0 (t = 25/50 = 0.5).
    for (int i = 0; i < 24; ++i) {
        ev_inject_key(ev_key_right, ev_state_down, ev_mods_nil);
        expect_eq(ui_slider_poll(&wide), ui_slider_ev_changed | ui_slider_ev_done);
    }
    expect_near(ui_slider_value(&wide), 1.0, 1e-9);

    // Shift+Left takes 0.1x log step (t = 0.5 - 0.002 = 0.498 -> 10^-0.024).
    ev_inject_key(ev_key_left, ev_state_down, ev_mods_shift);
    expect_eq(ui_slider_poll(&wide), ui_slider_ev_changed | ui_slider_ev_done);
    expect_near(ui_slider_value(&wide), pow(10.0, -0.024), 1e-9);

    // Ctrl-drag on [1e-6, 1e6] snaps in log space without collapsing lower decades onto min!
    ui_slider_set(&wide, 1e-4); // t = 2/12 = 1/6 ~= 0.1667
    ev_inject_mouse(make_pos(110, 50), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_ctrl);
    (void) ui_slider_poll(&wide);
    ev_inject_reset();
    // +10px / 200px = +0.05 -> t = 0.2167 -> snaps to 11/50 = 0.22 -> 10^(-6 + 12*0.22) = 10^-3.36
    ev_inject_mouse(make_pos(120, 50), true);
    expect_eq(ui_slider_poll(&wide), ui_slider_ev_changed);
    expect_near(ui_slider_value(&wide), pow(10.0, -3.36), 1e-8);
    expect_gt(ui_slider_value(&wide), 1e-4);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_ctrl);
    (void) ui_slider_poll(&wide);
    ev_inject_reset();
    ui_slider_free(&wide);

    // DBL_TRUE_MIN positive lower bound stays finite under log arrow keys & render.
    struct ui_slider sub = ui_slider(.value = DBL_TRUE_MIN, .min = DBL_TRUE_MIN, .max = 1.0, .log = true);
    sub.w.r = make_rect(10, 40, 200, 22);
    expect(sub.log);
    ui_focus_acquire(nullptr, &sub.w);
    ev_inject_key(ev_key_right, ev_state_down, ev_mods_nil);
    expect_eq(ui_slider_poll(&sub), ui_slider_ev_changed | ui_slider_ev_done);
    expect(isfinite(ui_slider_value(&sub)));
    expect_gt(ui_slider_value(&sub), DBL_TRUE_MIN);
    expect_lt(ui_slider_value(&sub), 1.0);
    ui_slider_render(&sub);
    ui_slider_free(&sub);

    // Extreme positive bounds (1e-300 .. 1e300) stay finite under render & drag.
    struct ui_slider ext = ui_slider(.value = 1.0, .min = 1e-300, .max = 1e300, .log = true);
    ext.w.r = make_rect(10, 40, 200, 22);
    expect(ext.log);
    ui_slider_render(&ext);
    ev_inject_mouse(make_pos(110, 50), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_slider_poll(&ext);
    ev_inject_reset();
    ev_inject_mouse(make_pos(130, 50), true);
    expect_eq(ui_slider_poll(&ext), ui_slider_ev_changed);
    expect(isfinite(ui_slider_value(&ext)));
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_slider_poll(&ext);
    ev_inject_reset();
    ui_slider_free(&ext);

    ui_slider_render(&sl);
    ui_slider_free(&sl);

    // Decimal step snapping & keyboard stepping avoid 1-ULP IEEE-754 drift (e.g. 0.6 vs 0.6000000000000001).
    struct ui_slider dec = ui_slider(
            .value = 0.25, .min = 0.05, .max = 2.05, .step = 0.05, .precision = 2);
    dec.w.r = make_rect(10, 40, 200, 22);
    ui_focus_acquire(nullptr, &dec.w);
    for (int i = 0; i < 7; ++i) {
        ev_inject_key(ev_key_right, ev_state_down, ev_mods_nil);
        expect_eq(ui_slider_poll(&dec), ui_slider_ev_changed | ui_slider_ev_done);
        ev_inject_reset();
    }
    expect(ui_slider_value(&dec) == 0.6);

    // Ctrl+drag snap from 0.25 -> ~0.60 also lands on exact IEEE-754 0.6.
    ui_slider_set(&dec, 0.25);
    ev_inject_mouse(make_pos(30, 50), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_ctrl);
    (void) ui_slider_poll(&dec);
    ev_inject_reset();
    ev_inject_mouse(make_pos(65, 50), true); // +35/200 * 2.0 = +0.35 -> 0.60
    expect_eq(ui_slider_poll(&dec), ui_slider_ev_changed);
    expect(ui_slider_value(&dec) == 0.6);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_ctrl);
    (void) ui_slider_poll(&dec);
    ev_inject_reset();
    ui_slider_free(&dec);

    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case slider_tests[] = {
    test_case(slider_modes_and_render),
    test_case(slider_drag_scrub_modifiers),
    test_case(slider_inline_edit),
    test_case(slider_keyboard_nudge),
    test_case(slider_nonfinite_and_extreme_bounds),
    test_case(slider_edit_exit_releases_capture),
    test_case(slider_poll_done_signals),
    test_case(slider_numeric_readers),
    test_case(slider_log_scale),
    test_fuzz_case(slider_fuzz),
};
