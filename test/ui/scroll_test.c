/* scroll_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_scroll_move_and_update(void)
{
    ui_test_begin();

    struct ui_scroll s = ui_scroll_new(make_dim(160, 80), make_dim(8, 16));
    ui_scroll_move_rows(&s, 5);
    ui_scroll_move_cols(&s, 5);
    expect_eq(ui_scroll_first_row(&s), 0);
    expect_eq(ui_scroll_first_col(&s), 0);

    ui_scroll_update_rows(&s, 20);
    ui_scroll_update_cols(&s, 30);

    ui_scroll_move_rows(&s, 5);
    expect_eq(ui_scroll_first_row(&s), 5);
    ui_scroll_move_rows(&s, -100);
    expect_eq(ui_scroll_first_row(&s), 0);
    ui_scroll_move_rows(&s, 100);
    expect_eq(ui_scroll_first_row(&s), 19);

    ui_scroll_move_cols(&s, 12);
    expect_eq(ui_scroll_first_col(&s), 12);
    ui_scroll_move_cols(&s, 100);
    expect_eq(ui_scroll_first_col(&s), 29);

    ui_scroll_update_rows(&s, 5);
    expect_eq(ui_scroll_first_row(&s), 5);
    ui_scroll_update_cols(&s, 10);
    expect_eq(ui_scroll_first_col(&s), 10);

    ui_scroll_free(&s);
    ui_test_end();
}

static void t_scroll_visible(void)
{
    ui_test_begin();

    struct ui_scroll s = ui_scroll_new(make_dim(160, 80), make_dim(8, 16));
    ui_scroll_update_rows(&s, 50);
    ui_scroll_update_cols(&s, 40);

    // Before first render, visible == 0: must not underflow (visible - 1).
    ui_scroll_visible(&s, 7, 9);
    expect_eq(ui_scroll_first_row(&s), 7);
    expect_eq(ui_scroll_first_col(&s), 9);

    struct ui_layout layout = ui_test_layout();
    (void) ui_scroll_render(&s, &layout);
    render_clear();

    // 80 / 16 = 5 rows minus 1 for horizontal bar -> visible = 4.
    expect_eq(s.rows.visible, 4);
    expect_eq(ui_scroll_last_row(&s), 7 + 4);

    ui_scroll_visible(&s, 2, 1);
    expect_eq(ui_scroll_first_row(&s), 2);
    expect_eq(ui_scroll_first_col(&s), 1);

    ui_scroll_visible(&s, 20, 30);
    expect_eq(ui_scroll_first_row(&s), (20 + 1) - s.rows.visible);
    expect_eq(ui_scroll_first_col(&s), (30 + 1) - s.cols.visible);

    ui_scroll_free(&s);
    ui_test_end();
}

static void t_scroll_center(void)
{
    ui_test_begin();

    struct ui_scroll s = ui_scroll_new(make_dim(80, 400), make_dim(8, 16));
    ui_scroll_update_rows(&s, 100);
    ui_scroll_update_cols(&s, 40);

    // Deferred center before first render must apply during ui_scroll_render().
    ui_scroll_center(&s, 50, 20);
    struct ui_layout layout = ui_test_layout();
    (void) ui_scroll_render(&s, &layout);
    render_clear();

    expect(s.rows.show);
    expect_eq(ui_scroll_first_row(&s), 50 - ((size_t) (s.w.h / s.cell.h) / 2));
    expect_eq(ui_scroll_first_col(&s), 20 - ((size_t) (s.w.w / s.cell.w) / 2));

    // Immediate center after render; col < cols.visible resets first_col to 0.
    ui_scroll_center(&s, 20, 2);
    expect_eq(ui_scroll_first_row(&s), 20 - (s.rows.visible / 2));
    expect_eq(ui_scroll_first_col(&s), 0);

    // Center near top clamps first_row to 0 instead of underflowing.
    ui_scroll_center(&s, 5, 2);
    expect_eq(ui_scroll_first_row(&s), 0);
    expect_eq(ui_scroll_first_col(&s), 0);

    ui_scroll_free(&s);
    ui_test_end();
}

static void t_scroll_page_up_down(void)
{
    ui_test_begin();

    struct ui_scroll s = ui_scroll_new(make_dim(80, 400), make_dim(8, 16));
    ui_scroll_update_rows(&s, 100);
    ui_scroll_update_cols(&s, 40);

    struct ui_layout layout = ui_test_layout();
    (void) ui_scroll_render(&s, &layout);
    render_clear();

    size_t row0 = ui_scroll_first_row(&s);
    ui_scroll_page_down(&s);
    expect_eq(ui_scroll_first_row(&s), row0 + s.rows.visible);
    ui_scroll_page_up(&s);
    expect_eq(ui_scroll_first_row(&s), row0);

    ui_scroll_free(&s);
    ui_test_end();
}

static void t_scroll_event_wheel(void)
{
    ui_test_begin();

    struct ui_scroll s = ui_scroll_new(make_dim(400, 80), make_dim(8, 16));
    ui_scroll_update_rows(&s, 40);
    ui_scroll_update_cols(&s, 100);

    struct ui_layout layout = ui_test_layout();
    (void) ui_scroll_render(&s, &layout);
    render_clear();

    // Wheel scroll inside moves cols/rows; fractional ticks accumulate symmetrically.
    ev_inject_mouse(make_pos(s.w.x + 10, s.w.y + 10), true);
    ev_inject_scroll(3.0, -4.0);
    ui_scroll_event(&s);
    expect_eq(ui_scroll_first_row(&s), 4);
    expect_eq(ui_scroll_first_col(&s), 3);
    expect_null(ev_next_scroll(nullptr));

    ev_inject_scroll(0.5, -0.4);
    ui_scroll_event(&s);
    expect_eq(ui_scroll_first_row(&s), 4);
    expect_eq(ui_scroll_first_col(&s), 3);
    ev_inject_scroll(0.6, -0.7);
    ui_scroll_event(&s);
    expect_eq(ui_scroll_first_row(&s), 5);
    expect_eq(ui_scroll_first_col(&s), 4);

    ev_inject_mouse(make_pos(700, 700), true);
    ev_inject_scroll(2.0, -2.0);
    ui_scroll_event(&s);
    expect_eq(ui_scroll_first_row(&s), 5);
    expect_not_null(ev_next_scroll(nullptr));

    ui_scroll_free(&s);
    ui_test_end();
}

static void t_scroll_event_drag_cols(void)
{
    ui_test_begin();

    // Deliberately wide aspect (w=400, h=80) to catch w.h vs w.w divisor bugs.
    struct ui_scroll s = ui_scroll_new(make_dim(400, 80), make_dim(8, 16));
    ui_scroll_update_cols(&s, 100);

    struct ui_layout layout = ui_test_layout();
    (void) ui_scroll_render(&s, &layout);
    render_clear();
    expect(s.cols.show);

    // Horizontal scrollbar sits at bottom row: y = 80 - 16 + (8 - 4) = 68, x = 0..200.
    unit bar_y = s.w.y + s.w.h - (s.cell.h / 2);
    ev_inject_mouse(make_pos(s.w.x + 20, bar_y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_scroll_event(&s);
    expect_eq(s.drag.type, ui_scroll_cols);
    expect_null(ev_next_button(nullptr));
    ev_inject_reset();

    // Drag +80 px horizontally -> bar=80 -> first = (80 * 100) / 400 = 20.
    ev_inject_mouse(make_pos(s.w.x + 100, bar_y), true);
    ui_scroll_event(&s);
    expect_eq(ui_scroll_first_col(&s), 20);

    // Negative drag clamp (bar < s.w.x) -> first = 0.
    ev_inject_mouse(make_pos(s.w.x - 50, bar_y), true);
    ui_scroll_event(&s);
    expect_eq(ui_scroll_first_col(&s), 0);

    // Release drag.
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    ui_scroll_event(&s);
    expect_eq(s.drag.type, ui_scroll_nil);
    ev_inject_reset();

    ui_scroll_free(&s);
    ui_test_end();
}

static void t_scroll_event_drag_rows(void)
{
    ui_test_begin();

    // Tall aspect (w=80, h=400) to test vertical drag.
    struct ui_scroll s = ui_scroll_new(make_dim(80, 400), make_dim(8, 16));
    ui_scroll_update_rows(&s, 100);
    ui_scroll_update_cols(&s, 40);

    struct ui_layout layout = ui_test_layout();
    (void) ui_scroll_render(&s, &layout);
    render_clear();
    expect(s.rows.show);

    unit bar_x = s.w.x + s.w.w - (s.cell.w / 2);
    ev_inject_mouse(make_pos(bar_x, s.w.y + 10), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_scroll_event(&s);
    expect_eq(s.drag.type, ui_scroll_rows);
    ev_inject_reset();

    // Drag +100 px vertically -> bar=100 -> first = (100 * 100) / 400 = 25.
    ev_inject_mouse(make_pos(bar_x, s.w.y + 110), true);
    ui_scroll_event(&s);
    expect_eq(ui_scroll_first_row(&s), 25);

    // Negative drag clamp (bar < s.w.y) -> first = 0.
    ev_inject_mouse(make_pos(bar_x, s.w.y - 50), true);
    ui_scroll_event(&s);
    expect_eq(ui_scroll_first_row(&s), 0);

    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    ui_scroll_event(&s);
    expect_eq(s.drag.type, ui_scroll_nil);
    ev_inject_reset();

    ui_scroll_free(&s);
    ui_test_end();
}

static void t_scroll_zero_dim(void)
{
    ui_test_begin();

    struct ui_scroll s = ui_scroll_new(make_dim(160, 80), make_dim(8, 16));
    ui_scroll_update_rows(&s, 0);
    ui_scroll_update_cols(&s, 0);
    ui_scroll_visible(&s, 5, 5);
    expect_eq(ui_scroll_first_row(&s), 0);
    expect_eq(ui_scroll_first_col(&s), 0);
    ui_scroll_free(&s);

    // Zero-dimension scroll: render must not underflow visible, drag must not div-by-zero.
    struct ui_scroll zero = ui_scroll_new(make_dim(0, 0), make_dim(8, 16));
    ui_scroll_update_rows(&zero, 10);
    ui_scroll_update_cols(&zero, 10);
    struct ui_layout layout = ui_test_layout();
    (void) ui_scroll_render(&zero, &layout);
    render_clear();
    expect_eq(zero.rows.visible, 0);
    expect_eq(zero.cols.visible, 0);

    zero.drag = (typeof(zero.drag)) { .type = ui_scroll_rows, .start = 0, .bar = 20 };
    ev_inject_mouse(make_pos(10, 10), true);
    ui_scroll_event(&zero);
    expect_eq(ui_scroll_first_row(&zero), 0);

    zero.drag = (typeof(zero.drag)) { .type = ui_scroll_cols, .start = 0, .bar = 20 };
    ui_scroll_event(&zero);
    expect_eq(ui_scroll_first_col(&zero), 0);

    ui_scroll_free(&zero);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case scroll_tests[] = {
    test_case(scroll_move_and_update),
    test_case(scroll_visible),
    test_case(scroll_center),
    test_case(scroll_page_up_down),
    test_case(scroll_event_wheel),
    test_case(scroll_event_drag_cols),
    test_case(scroll_event_drag_rows),
    test_case(scroll_zero_dim),
};
