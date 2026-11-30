/* tabs_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void tabs_basics_and_empty_guard(void)
{
    ui_test_begin();

    struct ui_tabs tabs = ui_tabs_new(12, true);
    struct ui_layout layout = make_ui_layout(make_pos(0, 0), make_dim(320, 40));
    ui_tabs_render(&tabs, &layout);
    render_clear();

    // Empty tabs click must safely consume and do nothing without crashing.
    ev_test_mouse(make_pos(16, 8), true);
    ev_test_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_tabs_event(&tabs), ui_tabs_ev_nil);
    expect_eq(tabs.first, 0);
    expect_null(ev_next_button(nullptr));

    strbuf_set_cstr(ui_tabs_add(&tabs, 1), "one");
    strbuf_set_cstr(ui_tabs_add_s(&tabs, 2, rgba_yellow()), "two");
    expect_eq(tabs.len, 2);

    ui_tabs_select(&tabs, 2);
    expect_eq(ui_tabs_selected(&tabs), 2);
    ui_tabs_deselect(&tabs);
    expect_eq(ui_tabs_selected(&tabs), 0);

    ui_tabs_clear(&tabs);
    expect_eq(tabs.len, 0);
    expect_eq(tabs.first, 0);

    ui_tabs_free(&tabs);
    expect_null(tabs.list);

    ui_test_end();
}

static void tabs_select_and_close(void)
{
    ui_test_begin();

    struct ui_tabs tabs = ui_tabs_new(10, true);
    strbuf_set_cstr(ui_tabs_add(&tabs, 10), "tabA");
    strbuf_set_cstr(ui_tabs_add(&tabs, 20), "tabB");
    strbuf_set_cstr(ui_tabs_add(&tabs, 30), "tabC");

    struct ui_layout layout = make_ui_layout(make_pos(0, 0), make_dim(480, 40));
    ui_tabs_render(&tabs, &layout);
    render_clear();

    // Click body of tabB -> select 20.
    struct pos body = make_pos(tabs.list[1].x + tabs.s.pad.w + 2, tabs.w.y + 4);
    ev_test_mouse(body, true);
    ev_test_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_tabs_event(&tabs), ui_tabs_ev_select);
    expect_eq(ui_tabs_selected(&tabs), 20);
    ev_test_reset();

    // Click 'x' close button on tabB -> closes 20, selects neighbor 30.
    struct dim cell = engine_cell();
    unit close_x = (tabs.list[1].x + tabs.list[1].w) - (tabs.s.pad.w + cell.w) + 1;
    ev_test_mouse(make_pos(close_x, tabs.w.y + 4), true);
    ev_test_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_tabs_event(&tabs), ui_tabs_ev_close);
    expect_eq(ui_tabs_closed(&tabs), 20);
    expect_eq(ui_tabs_closed(&tabs), 0);
    expect_eq(tabs.len, 2);
    expect_eq(ui_tabs_selected(&tabs), 30);

    ui_tabs_free(&tabs);
    ui_test_end();
}

static void tabs_scroll_arrows(void)
{
    ui_test_begin();

    struct ui_tabs tabs = ui_tabs_new(16, false);
    strbuf_set_cstr(ui_tabs_add(&tabs, 1), "tab_alpha");
    strbuf_set_cstr(ui_tabs_add(&tabs, 2), "tab_beta");
    strbuf_set_cstr(ui_tabs_add(&tabs, 3), "tab_gamma");
    strbuf_set_cstr(ui_tabs_add(&tabs, 4), "tab_delta");

    // Narrow width guarantees overflow and tabs.right.show == true while first == 0.
    struct ui_layout layout = make_ui_layout(make_pos(0, 0), make_dim(180, 40));
    ui_tabs_render(&tabs, &layout);
    render_clear();

    expect_eq(tabs.first, 0);
    expect(!tabs.left.show);
    expect(tabs.right.show);

    // Click right arrow '>' from first == 0 -> advances first to 1.
    ev_test_mouse(make_pos(tabs.right.x + 2, tabs.w.y + 4), true);
    ev_test_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_tabs_event(&tabs), ui_tabs_ev_nil);
    expect_eq(tabs.first, 1);
    ev_test_reset();

    layout = make_ui_layout(make_pos(0, 0), make_dim(180, 40));
    ui_tabs_render(&tabs, &layout);
    render_clear();
    expect(tabs.left.show);

    // Click left arrow '<' -> decrements first back to 0.
    ev_test_mouse(make_pos(tabs.left.x + 2, tabs.w.y + 4), true);
    ev_test_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_tabs_event(&tabs), ui_tabs_ev_nil);
    expect_eq(tabs.first, 0);

    ui_tabs_free(&tabs);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case tabs_tests[] = {
    test_case(tabs_basics_and_empty_guard),
    test_case(tabs_select_and_close),
    test_case(tabs_scroll_arrows),
};
