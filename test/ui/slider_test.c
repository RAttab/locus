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

static void slider_check_drag_case(
        struct test_loc loc,
        double init_val,
        double min_val,
        double max_val,
        double step,
        enum ev_mods mods,
        unit dx,
        double exp_val,
        bool exp_changed)
{
    test_scope_push(loc, "init=%.2f [%.2f,%.2f] step=%.2f mods=%u dx=%ld",
                    init_val, min_val, max_val, step, mods, dx);
    ui_test_begin();

    struct ui_slider sl = ui_slider(
            .value = init_val, .min = min_val, .max = max_val, .step = step, .precision = 2);
    sl.w.r = make_rect(10, 10, 200, sl.w.size.h);

    struct pos start = make_pos(sl.w.x + 100, sl.w.y + sl.w.h / 2);
    ev_inject_mouse(start, true);
    ev_inject_button(ev_button_left, ev_state_down, mods);
    expect(!ui_slider_event(&sl));
    expect(ui_capture_is(&sl.w));
    ev_inject_reset();

    ev_inject_mouse(make_pos(start.x + dx, start.y), true);
    expect_eq(ui_slider_event(&sl), exp_changed);
    expect_near(ui_slider_value(&sl), exp_val, 1e-6);

    ev_inject_button(ev_button_left, ev_state_up, mods);
    expect(!ui_slider_event(&sl));
    expect(!ui_capture_any());
    expect_eq(sl.editing, (bool) !exp_changed);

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
    expect_eq(b.w.size.h, ui_st.metric.ctrl_h);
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

    ui_slider_free(&u);
    ui_slider_free(&b);
    ui_test_end();
}

static void t_slider_drag_scrub_modifiers(void)
{
    // Below 3 DIP threshold: does not scrub.
    slider_check_drag_case(test_loc_here(), 50.0, 0.0, 100.0, 1.0, ev_mods_nil, 2, 50.0, false);

    // Bounded scrub across 200px width: +50px -> +25.0; Shift -> +2.5; Ctrl -> snap to step.
    slider_check_drag_case(test_loc_here(), 20.0, 0.0, 100.0, 5.0, ev_mods_nil, 50, 45.0, true);
    slider_check_drag_case(test_loc_here(), 20.0, 0.0, 100.0, 5.0, ev_mods_shift, 50, 22.5, true);
    slider_check_drag_case(test_loc_here(), 20.0, 0.0, 100.0, 10.0, ev_mods_ctrl, 34, 40.0, true);
    slider_check_drag_case(test_loc_here(), 20.0, 0.0, 100.0, 1.0, ev_mods_nil, 500, 100.0, true);
    slider_check_drag_case(test_loc_here(), 20.0, 0.0, 100.0, 1.0, ev_mods_nil, -500, 0.0, true);

    // Unbounded scrub: step per 2 DIP (step=2, dx=10 -> +10; Shift -> +1).
    slider_check_drag_case(test_loc_here(), 10.0, 0.0, 0.0, 2.0, ev_mods_nil, 10, 20.0, true);
    slider_check_drag_case(test_loc_here(), 10.0, 0.0, 0.0, 2.0, ev_mods_shift, 10, 11.0, true);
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

    // Click without drag enters inline edit mode.
    struct pos mid = make_pos(sl.w.x + sl.w.w / 2, sl.w.y + sl.w.h / 2);
    ev_inject_mouse(mid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect(!ui_slider_event(&sl));
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect(!ui_slider_event(&sl));
    expect(sl.editing);
    expect_eq(ui_focus_element(), &sl.edit.w);

    ui_slider_render(&sl);
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    // Replace text with out-of-range value and press Return -> clamps & commits.
    ui_input_clear(&sl.edit);
    slider_type_str(&sl, "75.5");
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    expect(ui_slider_event(&sl));
    expect(!sl.editing);
    expect_near(ui_slider_value(&sl), 50.0, 1e-9);
    expect_eq(ui_focus_element(), &sl.w);

    // Double-click enters edit mode; Escape cancels without mutating value.
    ev_inject_mouse(mid, true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    expect(!ui_slider_event(&sl));
    expect(sl.editing);
    ui_input_clear(&sl.edit);
    slider_type_str(&sl, "12.0");
    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    expect(!ui_slider_event(&sl));
    expect(!sl.editing);
    expect_near(ui_slider_value(&sl), 50.0, 1e-9);
    expect_eq(ui_focus_element(), &sl.w);

    // Focus loss cancels edit without mutating value.
    ev_inject_mouse(mid, true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    (void) ui_slider_event(&sl);
    expect(sl.editing);
    ui_input_clear(&sl.edit);
    slider_type_str(&sl, "5.0");
    ui_focus_acquire(p, &other.w);
    expect(!ui_slider_event(&sl));
    expect(!sl.editing);
    expect_near(ui_slider_value(&sl), 50.0, 1e-9);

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


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case slider_tests[] = {
    test_case(slider_modes_and_render),
    test_case(slider_drag_scrub_modifiers),
    test_case(slider_inline_edit),
    test_case(slider_keyboard_nudge),
    test_case(slider_nonfinite_and_extreme_bounds),
};
