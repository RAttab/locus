/* scroll_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_scroll_move_and_clamp(void)
{
    ui_test_begin();

    struct ui_scroll s = ui_scroll_new(ui_scroll_both);
    ui_scroll_set_area(&s, make_rect(0, 0, 200, 100), make_dim(600, 400));
    expect(s.x.show);
    expect(s.y.show);
    expect_lt(s.viewport.w, 200);
    expect_lt(s.viewport.h, 100);

    ui_scroll_by(&s, 50, 80);
    expect_eq(s.x.off, 50);
    expect_eq(s.y.off, 80);

    ui_scroll_by(&s, -200, -200);
    expect_eq(s.x.off, 0);
    expect_eq(s.y.off, 0);

    ui_scroll_to(&s, 10000, 10000);
    expect_eq(s.x.off, ui_scroll_max_x(&s));
    expect_eq(s.y.off, ui_scroll_max_y(&s));

    ui_scroll_set_content(&s, make_dim(100, 50));
    expect(!s.x.show);
    expect(!s.y.show);
    expect_eq(s.x.off, 0);
    expect_eq(s.y.off, 0);

    ui_scroll_free(&s);
    ui_test_end();
}

static void t_scroll_ensure_visible_and_page(void)
{
    ui_test_begin();

    struct ui_scroll s = ui_scroll_new(ui_scroll_vert);
    ui_scroll_set_area(&s, make_rect(0, 0, 120, 100), make_dim(120, 500));
    expect(s.y.show);
    expect(!s.x.show);

    ui_scroll_ensure_visible(&s, 250, 24, true);
    expect_eq(s.y.off, 274 - 100);

    ui_scroll_ensure_visible(&s, 40, 24, true);
    expect_eq(s.y.off, 40);

    unit before = s.y.off;
    ui_scroll_page_down(&s);
    expect_eq(s.y.off, before + s.y.view);
    ui_scroll_page_up(&s);
    expect_eq(s.y.off, before);

    ui_scroll_free(&s);
    ui_test_end();
}

static void t_scroll_event_wheel(void)
{
    ui_test_begin();

    struct ui_scroll s = ui_scroll_new(ui_scroll_both);
    s.step = 20;
    ui_scroll_set_area(&s, make_rect(10, 10, 200, 100), make_dim(600, 500));

    // Wheel scroll inside accumulates fractional ticks and moves offsets.
    ev_inject_mouse(make_pos(40, 40), true);
    ev_inject_scroll(1.0, -2.0);
    expect(ui_scroll_event(&s));
    expect_eq(s.y.off, 40);
    expect_eq(s.x.off, 20);
    expect_null(ev_next_scroll(nullptr));

    ev_inject_scroll(0.04, -0.04);
    expect(!ui_scroll_event(&s));
    expect_eq(s.y.off, 40);
    expect_eq(s.x.off, 20);

    ev_inject_scroll(0.02, -0.02);
    expect(ui_scroll_event(&s));
    expect_eq(s.y.off, 41);
    expect_eq(s.x.off, 21);

    // Outside scroll does not move or consume.
    ev_inject_mouse(make_pos(700, 700), true);
    ev_inject_scroll(2.0, -2.0);
    expect(!ui_scroll_event(&s));
    expect_eq(s.y.off, 41);

    ui_scroll_free(&s);
    ui_test_end();
}

static void t_scroll_event_drag_thumb(void)
{
    ui_test_begin();

    struct ui_scroll s = ui_scroll_new(ui_scroll_vert);
    ui_scroll_set_area(&s, make_rect(0, 0, 100, 200), make_dim(100, 800));
    expect(s.y.show);

    unit thumb_x = s.w.x + s.w.w - s.s->pad - (s.s->width / 2);
    ev_inject_mouse(make_pos(thumb_x, 10), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_scroll_event(&s);
    expect_eq(s.drag.axis, ui_scroll_vert);
    expect(ui_capture_is(&s));
    expect_null(ev_next_button(nullptr));
    ev_inject_reset();

    // Drag down +75px -> off > 0.
    ev_inject_mouse(make_pos(thumb_x, 85), true);
    expect(ui_scroll_event(&s));
    expect_gt(s.y.off, 0);

    // Negative clamp.
    ev_inject_mouse(make_pos(thumb_x, -40), true);
    expect(ui_scroll_event(&s));
    expect_eq(s.y.off, 0);

    // Release drag.
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_scroll_event(&s);
    expect_eq(s.drag.axis, ui_scroll_none);
    expect(!ui_capture_any());

    ui_scroll_render(&s);
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    ui_scroll_free(&s);
    ui_test_end();
}

static void t_scroll_zero_dim(void)
{
    ui_test_begin();

    struct ui_scroll zero = ui_scroll_new(ui_scroll_both);
    ui_scroll_set_area(&zero, make_rect(0, 0, 0, 0), make_dim(200, 200));
    expect_eq(zero.x.view, 0);
    expect_eq(zero.y.view, 0);
    ui_scroll_render(&zero);
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    ui_scroll_free(&zero);
    ui_test_end();
}

static void t_scroll_nonfinite_delta_ignored(void)
{
    ui_test_begin();

    struct ui_scroll s = ui_scroll_new(ui_scroll_both);
    s.step = 20;
    ui_scroll_set_area(&s, make_rect(0, 0, 200, 100), make_dim(600, 500));

    ev_inject_mouse(make_pos(40, 40), true);
    ev_inject_scroll(NAN, 1.0);
    ev_inject_scroll(0.0, INFINITY);
    ev_inject_scroll(-INFINITY, -NAN);
    expect_null(ev_next_scroll(nullptr));
    expect(!ui_scroll_event(&s));
    expect_eq(s.x.off, 0);
    expect_eq(s.y.off, 0);
    expect_near(s.x.rem, 0.0, 1e-12);
    expect_near(s.y.rem, 0.0, 1e-12);

    ev_inject_scroll(0.02, -0.02);
    expect(!ui_scroll_event(&s));
    expect_eq(s.x.off, 0);
    expect_eq(s.y.off, 0);

    // Overflowing wheel product resets remainder cleanly without NaN/UB.
    ev_inject_scroll(1e308, 1e308);
    expect(!ui_scroll_event(&s));
    expect_null(ev_next_scroll(nullptr));
    expect_eq(s.x.off, 0);
    expect_eq(s.y.off, 0);
    expect_near(s.x.rem, 0.0, 1e-12);
    expect_near(s.y.rem, 0.0, 1e-12);

    // Huge finite deltas clamp before casting to unit.
    ev_inject_scroll(1e300, -1e300);
    expect(ui_scroll_event(&s));
    expect_eq(s.x.off, ui_scroll_max_x(&s));
    expect_eq(s.y.off, ui_scroll_max_y(&s));
    expect_near(s.x.rem, 0.0, 1e-12);
    expect_near(s.y.rem, 0.0, 1e-12);

    ev_inject_scroll(-1e300, 1e300);
    expect(ui_scroll_event(&s));
    expect_eq(s.x.off, 0);
    expect_eq(s.y.off, 0);
    expect_near(s.x.rem, 0.0, 1e-12);
    expect_near(s.y.rem, 0.0, 1e-12);

    ev_inject_scroll(1.0, -2.0);
    expect(ui_scroll_event(&s));
    expect_eq(s.x.off, 20);
    expect_eq(s.y.off, 40);

    ui_scroll_free(&s);
    ui_test_end();
}


static void t_scroll_large_bounds_no_overflow(void)
{
    ui_test_begin();

    struct ui_scroll s = ui_scroll_new(ui_scroll_both);
    unit huge = (unit) INT32_MAX * 2;
    ui_scroll_set_area(&s, make_rect(0, 0, huge, huge), make_dim(huge * 2, huge * 2));
    ui_scroll_by(&s, INT64_MAX, INT64_MAX);
    expect_eq(s.x.off, ui_scroll_max_x(&s));
    expect_eq(s.y.off, ui_scroll_max_y(&s));

    render_clear();
    ui_scroll_render(&s);

    ui_scroll_by(&s, INT64_MIN, INT64_MIN);
    expect_eq(s.x.off, 0);
    expect_eq(s.y.off, 0);

    ui_scroll_free(&s);
    ui_test_end();
}

static void t_scroll_drag_capture_stolen_resets_axis(void)
{
    ui_test_begin();

    struct ui_scroll s = ui_scroll_new(ui_scroll_vert);
    ui_scroll_set_area(&s, make_rect(0, 0, 100, 200), make_dim(100, 800));
    expect(s.y.show);

    unit thumb_x = s.w.x + s.w.w - s.s->pad - (s.s->width / 2);
    ev_inject_mouse(make_pos(thumb_x, 10), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_scroll_event(&s);
    expect_eq(s.drag.axis, ui_scroll_vert);
    expect(ui_capture_is(&s));
    ev_inject_reset();

    struct ui_widget thief = make_ui_widget(make_dim(10, 10));
    ui_capture_set(&thief, ev_button_left);
    expect(!ui_capture_is(&s));

    ev_inject_mouse(make_pos(thumb_x, 90), true);
    expect(!ui_scroll_event(&s));
    expect_eq(s.drag.axis, ui_scroll_none);
    expect_eq(s.y.off, 0);

    ui_capture_release(&thief);
    ui_widget_free(&thief);
    ui_scroll_free(&s);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case scroll_tests[] = {
    test_case(scroll_move_and_clamp),
    test_case(scroll_ensure_visible_and_page),
    test_case(scroll_event_wheel),
    test_case(scroll_event_drag_thumb),
    test_case(scroll_zero_dim),
    test_case(scroll_nonfinite_delta_ignored),
    test_case(scroll_large_bounds_no_overflow),
    test_case(scroll_drag_capture_stolen_resets_axis),
};
