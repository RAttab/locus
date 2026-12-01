/* list_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void list_add_select_clear(void)
{
    ui_test_begin();

    struct ui_list list = ui_list_new(make_dim(160, 80), 16);

    strbuf_set_cstr(ui_list_add(&list, 10), "alpha");
    strbuf_set_cstr(ui_list_add(&list, 20), "beta");
    expect_eq(list.len, 2);
    expect_eq(list.selected, 0);

    expect(ui_list_select(&list, 20));
    expect_eq(list.selected, 20);

    expect(!ui_list_select(&list, 999));
    expect_eq(list.selected, 0);

    expect(ui_list_select(&list, 10));
    ui_list_deselect(&list);
    expect_eq(list.selected, 0);

    size_t old_cap = list.cap;
    ui_list_clear(&list);
    expect_eq(list.len, 0);
    expect_eq(list.cap, old_cap);

    ui_list_free(&list);
    expect_null(list.entries);
    expect_eq(list.cap, 0);

    ui_test_end();
}

static void list_event_click(void)
{
    ui_test_begin();

    struct ui_list list = ui_list_new(make_dim(160, 80), 16);
    strbuf_set_cstr(ui_list_add(&list, 101), "row0");
    strbuf_set_cstr(ui_list_add(&list, 202), "row1");

    struct ui_layout layout = ui_test_layout();
    ui_list_render(&list, &layout);
    render_clear();

    struct font_metrics m = font_metrics(list.s.idle.font);
    struct pos row1 = make_pos(list.w.x + m.mono_w, list.w.y + m.line_h + 2);

    // Click must fire only on ev_state_up, never ev_state_down.
    ev_inject_mouse(row1, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_list_event(&list), 0);
    expect_eq(list.selected, 0);
    expect_not_null(ev_next_button(nullptr));
    ev_inject_reset();

    ev_inject_mouse(row1, true);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_list_event(&list), 202);
    expect_eq(list.selected, 202);
    expect_null(ev_next_button(nullptr));

    // Clicking empty row below entries consumes click and returns 0.
    ev_inject_mouse(make_pos(list.w.x + m.mono_w, list.w.y + 3 * m.line_h + 2), true);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_list_event(&list), 0);
    expect_eq(list.selected, 202);
    expect_null(ev_next_button(nullptr));

    // Clicking outside leaves event unconsumed.
    ev_inject_mouse(make_pos(500, 500), true);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_list_event(&list), 0);
    expect_not_null(ev_next_button(nullptr));

    ui_list_free(&list);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case list_tests[] = {
    test_case(list_add_select_clear),
    test_case(list_event_click),
};
