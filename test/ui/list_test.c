/* list_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_list_add_and_clear(void)
{
    ui_test_begin();

    struct ui_list list = ui_list();
    expect(list.w.tabbable);
    expect_eq(list.row_h, ui_st.list.row_h);

    strbuf_set_cstr(ui_list_add(&list, 10), "alpha");
    strbuf_set_cstr(ui_list_add_opts(&list, 20,
            (struct ui_list_add_opts) { .icon = icon_folder, .icon_right = icon_eye }),
            "beta");
    expect_eq(list.entries.len, 2);
    expect_eq(list.selected, 0);
    expect_eq(list.entries.v[1].icon, icon_folder);
    expect_eq(list.entries.v[1].icon_right, icon_eye);

    size_t old_cap = list.entries.cap;
    const char *old_buf = list.entries.v[0].str.str;
    ui_list_clear(&list);
    expect_eq(list.entries.len, 0);
    expect_eq(list.entries.cap, old_cap);

    // Re-adding reuses pooled strbuf capacity without reallocating and clears opts.
    struct strbuf *reused = ui_list_add(&list, 30);
    strbuf_set_cstr(reused, "gamma");
    expect_eq(reused->str, old_buf);
    expect_eq(list.entries.len, 1);
    expect_eq(list.entries.v[0].icon, icon_nil);

    ui_list_free(&list);
    expect_null(list.entries.v);
    expect_eq(list.entries.cap, 0);

    ui_test_end();
}

static void t_list_select_and_deselect(void)
{
    ui_test_begin();

    struct ui_list list = ui_list();
    strbuf_set_cstr(ui_list_add(&list, 10), "alpha");
    strbuf_set_cstr(ui_list_add(&list, 20), "beta");

    expect(ui_list_select(&list, 20));
    expect_eq(ui_list_selected(&list), 20);

    expect(!ui_list_select(&list, 999));
    expect_eq(ui_list_selected(&list), 0);

    expect(ui_list_select(&list, 10));
    expect_eq(ui_list_selected(&list), 10);
    ui_list_deselect(&list);
    expect_eq(ui_list_selected(&list), 0);

    ui_list_free(&list);
    ui_test_end();
}

static void t_list_event_click_and_activate(void)
{
    ui_test_begin();

    struct ui_list list = ui_list();
    list.w.r = make_rect(0, 0, 160, 120);
    strbuf_set_cstr(ui_list_add(&list, 101), "row0");
    strbuf_set_cstr(ui_list_add(&list, 202), "row1");
    strbuf_set_cstr(ui_list_add_opts(&list, 303,
            (struct ui_list_add_opts) { .disabled = true }), "row2_dis");

    ui_list_render(&list);
    render_clear();

    unit y0 = list.w.y + list.s->pad.h;
    struct pos row1 = make_pos(list.w.x + 20, y0 + list.row_h + 4);
    struct pos row2 = make_pos(list.w.x + 20, y0 + 2 * list.row_h + 4);

    // Click down selects row1; ev_state_up consumes without re-firing.
    ev_inject_mouse(row1, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_list_event(&list), 202);
    expect_eq(ui_list_selected(&list), 202);
    expect(!ui_list_activated(&list));
    expect_null(ev_next_button(nullptr));

    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_list_event(&list), 0);
    expect_null(ev_next_button(nullptr));

    // Double-click activates row1.
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    expect_eq(ui_list_event(&list), 202);
    expect(ui_list_activated(&list));

    // Disabled row ignores selection.
    ev_inject_mouse(row2, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_list_event(&list), 0);
    expect_eq(ui_list_selected(&list), 202);

    // Clicking empty row below entries consumes click and keeps selection.
    ev_inject_mouse(make_pos(list.w.x + 20, y0 + 4 * list.row_h + 4), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_list_event(&list), 0);
    expect_eq(ui_list_selected(&list), 202);
    expect_null(ev_next_button(nullptr));

    // Clicking outside leaves event unconsumed.
    ev_inject_mouse(make_pos(500, 500), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_list_event(&list), 0);
    expect_not_null(ev_next_button(nullptr));

    ui_list_free(&list);
    ui_test_end();
}

static void t_list_keyboard_nav(void)
{
    ui_test_begin();

    struct ui_list list = ui_list();
    list.w.r = make_rect(0, 0, 160, 60);
    for (uint64_t i = 1; i <= 6; ++i)
        strbuf_setf(ui_list_add(&list, i * 10), "item_%lu", i);

    ui_list_render(&list);
    render_clear();
    ui_focus_acquire(nullptr, &list.w);

    ev_inject_key(ev_key_down, ev_state_down, ev_mods_nil);
    expect_eq(ui_list_event(&list), 10);
    ev_inject_key(ev_key_down, ev_state_down, ev_mods_nil);
    expect_eq(ui_list_event(&list), 20);
    ev_inject_key(ev_key_end, ev_state_down, ev_mods_nil);
    expect_eq(ui_list_event(&list), 60);
    expect_gt(list.scroll.y.off, 0);

    ev_inject_key(ev_key_home, ev_state_down, ev_mods_nil);
    expect_eq(ui_list_event(&list), 10);
    expect_eq(list.scroll.y.off, 0);

    ev_inject_key(ev_key_page_down, ev_state_down, ev_mods_nil);
    expect_gt(ui_list_event(&list), 10);

    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    expect_eq(ui_list_event(&list), ui_list_selected(&list));
    expect(ui_list_activated(&list));

    ui_list_free(&list);
    ui_test_end();
}

static void t_list_realloc_pool_and_free(void)
{
    ui_test_begin();

    struct ui_list list = ui_list();

    for (size_t i = 1; i <= 12; ++i)
        strbuf_setf(ui_list_add(&list, i), "item_%zu", i);

    expect_eq(list.entries.len, 12U);
    expect_eq(list.entries.cap, 16U);
    expect(ui_list_select(&list, 12));
    expect_eq(list.selected, 12U);
    expect_str_eq(strbuf_cstr(&list.entries.v[0].str), "item_1");
    expect_str_eq(strbuf_cstr(&list.entries.v[11].str), "item_12");

    const char *old_buf0 = list.entries.v[0].str.str;
    ui_list_clear(&list);
    expect_eq(list.entries.len, 0U);
    expect_eq(list.entries.cap, 16U);

    for (size_t i = 0; i < 3; ++i) {
        struct strbuf *sb = ui_list_add(&list, 100 + i);
        expect_eq(sb->len, 0U);
        expect_str_eq(strbuf_cstr(sb), "");
        if (i == 0) expect_eq(sb->str, old_buf0);
        strbuf_setf(sb, "re_%zu", i);
    }
    expect_eq(list.entries.len, 3U);
    expect_eq(list.entries.cap, 16U);

    ui_list_free(&list);
    expect_null(list.entries.v);
    expect_eq(list.entries.len, 0U);
    expect_eq(list.entries.cap, 0U);

    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case list_tests[] = {
    test_case(list_add_and_clear),
    test_case(list_select_and_deselect),
    test_case(list_event_click_and_activate),
    test_case(list_keyboard_nav),
    test_case(list_realloc_pool_and_free),
};
