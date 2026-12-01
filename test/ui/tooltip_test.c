/* tooltip_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_tooltip_set_and_unset(void)
{
    ui_test_begin();

    expect(!ui_tooltip_active());
    expect_eq(ui_tooltip_str().len, 0);
    expect_eq(ui_tooltip_rc().row, 0);

    struct rect target = make_rect(10, 10, 40, 20);
    ui_tooltip_set(target, ui_str_c("first tooltip"));
    expect(ui_tooltip_active());
    struct str got = ui_tooltip_str();
    expect_eq(got.len, 13);
    expect_str_eq(got.str, "first tooltip");
    expect_eq(ui_tooltip_rc().row, 1);
    expect_eq(ui_tooltip_rc().col, 13);

    // Replacing with an owned ui_str must free the previous string cleanly.
    struct ui_str owned = ui_str_v(16);
    strbuf_set_cstr(ui_str_buf(&owned), "line1\nsecond_line");
    ui_tooltip_set(target, owned);
    expect(ui_tooltip_active());
    got = ui_tooltip_str();
    expect_eq(got.len, 17);
    expect_str_eq(got.str, "line1\nsecond_line");
    expect_eq(ui_tooltip_rc().row, 2);
    expect_eq(ui_tooltip_rc().col, 11);

    ui_tooltip_unset();
    expect(!ui_tooltip_active());
    expect_eq(ui_tooltip_str().len, 0);
    expect_eq(ui_tooltip_rc().row, 0);

    ui_tooltip_set(target, ui_str_c("before close"));
    expect(ui_tooltip_active());
    ui_tooltip_close();
    expect(!ui_tooltip_active());
    expect_eq(ui_tooltip_str().len, 0);

    ui_tooltip_init();
    expect(!ui_tooltip_active());

    ui_test_end();
}

static void t_tooltip_render(void)
{
    ui_test_begin();

    struct rect target = make_rect(10, 10, 40, 20);
    ui_tooltip_set(target, ui_str_c("line1\nsecond_line"));

    // Outside target -> no-op.
    ev_inject_mouse(make_pos(200, 200), true);
    ui_tooltip_render();
    expect(ui_tooltip_active());
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();

    // Inside target near right edge -> exercises left-flip path cleanly.
    struct rect area = engine_area();
    struct rect edge = make_rect(area.w - 30, 10, 30, 20);
    ui_tooltip_set(edge, ui_str_c("edge tooltip"));
    expect(ui_tooltip_active());
    expect_str_eq(ui_tooltip_str().str, "edge tooltip");
    ev_inject_mouse(make_pos(area.w - 10, 15), true);
    ui_tooltip_render();
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    ui_tooltip_unset();
    ui_tooltip_render();
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();

    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case tooltip_tests[] = {
    test_case(tooltip_set_and_unset),
    test_case(tooltip_render),
};
