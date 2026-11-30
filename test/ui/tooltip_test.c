/* tooltip_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void tooltip_lifecycle_and_render(void)
{
    ui_test_begin();

    struct rect target = make_rect(10, 10, 40, 20);
    ui_tooltip_set(target, ui_str_c("first tooltip"));

    // Replacing with an owned ui_str must free the previous string cleanly.
    struct ui_str owned = ui_str_v(16);
    strbuf_set_cstr(ui_str_buf(&owned), "line1\nline2");
    ui_tooltip_set(target, owned);

    // Outside target -> no-op.
    ev_test_mouse(make_pos(200, 200), true);
    ui_tooltip_render();

    // Inside target near right edge -> exercises left-flip path cleanly.
    struct rect area = engine_area();
    struct rect edge = make_rect(area.w - 30, 10, 30, 20);
    ui_tooltip_set(edge, ui_str_c("edge tooltip"));
    ev_test_mouse(make_pos(area.w - 10, 15), true);
    ui_tooltip_render();
    render_clear();

    ui_tooltip_unset();
    ui_tooltip_render();

    ui_tooltip_close();
    ui_tooltip_init();

    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case tooltip_tests[] = {
    test_case(tooltip_lifecycle_and_render),
};
