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

    struct ui_list list = ui_list_new(make_dim(160, 80), 16);

    strbuf_set_cstr(ui_list_add(&list, 10), "alpha");
    strbuf_set_cstr(ui_list_add(&list, 20), "beta");
    expect_eq(list.entries.len, 2);
    expect_eq(list.selected, 0);

    size_t old_cap = list.entries.cap;
    const char *old_buf = list.entries.v[0].str.str;
    ui_list_clear(&list);
    expect_eq(list.entries.len, 0);
    expect_eq(list.entries.cap, old_cap);

    // Re-adding reuses pooled strbuf capacity without reallocating.
    struct strbuf *reused = ui_list_add(&list, 30);
    strbuf_set_cstr(reused, "gamma");
    expect_eq(reused->str, old_buf);
    expect_eq(list.entries.len, 1);

    ui_list_free(&list);
    expect_null(list.entries.v);
    expect_eq(list.entries.cap, 0);

    ui_test_end();
}

static void t_list_select_and_deselect(void)
{
    ui_test_begin();

    struct ui_list list = ui_list_new(make_dim(160, 80), 16);
    strbuf_set_cstr(ui_list_add(&list, 10), "alpha");
    strbuf_set_cstr(ui_list_add(&list, 20), "beta");

    expect(ui_list_select(&list, 20));
    expect_eq(list.selected, 20);

    expect(!ui_list_select(&list, 999));
    expect_eq(list.selected, 0);

    expect(ui_list_select(&list, 10));
    expect_eq(list.selected, 10);
    ui_list_deselect(&list);
    expect_eq(list.selected, 0);

    ui_list_free(&list);
    ui_test_end();
}

static void t_list_event_click(void)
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

static void t_list_realloc_pool_and_free(void)
{
    ui_test_begin();

    struct ui_list list = ui_list_new(make_dim(160, 80), 16);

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

    // Re-add < 8 entries so free covers active [0..2], pooled [3..11], and zeroed [12..15].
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
    test_case(list_event_click),
    test_case(list_realloc_pool_and_free),
};
