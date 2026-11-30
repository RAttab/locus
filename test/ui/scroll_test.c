/* scroll_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void scroll_bounds_and_move(void)
{
    ui_test_begin();

    struct ui_scroll s = ui_scroll_new(make_dim(160, 80), engine_cell());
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

static void scroll_visible_and_zero_guard(void)
{
    ui_test_begin();

    struct ui_scroll s = ui_scroll_new(make_dim(160, 80), engine_cell());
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

    ui_scroll_update_rows(&s, 0);
    ui_scroll_update_cols(&s, 0);
    ui_scroll_visible(&s, 5, 5);
    expect_eq(ui_scroll_first_row(&s), 0);
    expect_eq(ui_scroll_first_col(&s), 0);

    ui_scroll_free(&s);
    ui_test_end();
}

static void scroll_drag_and_wheel(void)
{
    ui_test_begin();

    // Deliberately wide aspect (w=400, h=80) to catch w.h vs w.w divisor bugs.
    struct ui_scroll s = ui_scroll_new(make_dim(400, 80), engine_cell());
    ui_scroll_update_cols(&s, 100);

    struct ui_layout layout = ui_test_layout();
    (void) ui_scroll_render(&s, &layout);
    render_clear();
    expect(s.cols.show);

    // Horizontal scrollbar sits at bottom row: y = 80 - 16 + (8 - 4) = 68, x = 0..200.
    unit bar_y = s.w.y + s.w.h - (s.cell.h / 2);
    ev_test_mouse(make_pos(s.w.x + 20, bar_y), true);
    ev_test_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_scroll_event(&s);
    expect_eq(s.drag.type, ui_scroll_cols);
    expect_null(ev_next_button(nullptr));
    ev_test_reset();

    // Drag +80 px horizontally -> bar=80 -> first = (80 * 100) / 400 = 20.
    ev_test_mouse(make_pos(s.w.x + 100, bar_y), true);
    ui_scroll_event(&s);
    expect_eq(ui_scroll_first_col(&s), 20);

    // Release drag.
    ev_test_button(ev_button_left, ev_state_up, ev_mods_nil);
    ui_scroll_event(&s);
    expect_eq(s.drag.type, ui_scroll_nil);
    ev_test_reset();

    // Wheel scroll inside moves cols/rows; outside does not.
    ui_scroll_update_rows(&s, 40);
    ev_test_mouse(make_pos(s.w.x + 10, s.w.y + 10), true);
    ev_test_scroll(3, -4);
    ui_scroll_event(&s);
    expect_eq(ui_scroll_first_row(&s), 4);
    expect_eq(ui_scroll_first_col(&s), 23);
    expect_null(ev_next_scroll(nullptr));

    ev_test_mouse(make_pos(700, 700), true);
    ev_test_scroll(2, -2);
    ui_scroll_event(&s);
    expect_eq(ui_scroll_first_row(&s), 4);
    expect_not_null(ev_next_scroll(nullptr));

    ui_scroll_free(&s);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case scroll_tests[] = {
    test_case(scroll_bounds_and_move),
    test_case(scroll_visible_and_zero_guard),
    test_case(scroll_drag_and_wheel),
};
