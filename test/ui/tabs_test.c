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
    ev_inject_mouse(make_pos(16, 8), true);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_tabs_event(&tabs), ui_tabs_ev_nil);
    expect_eq(tabs.first, 0);
    expect_null(ev_next_button(nullptr));

    strbuf_set_cstr(ui_tabs_add(&tabs, 1), "one");
    strbuf_set_cstr(ui_tabs_add_s(&tabs, 2, rgba_yellow()), "two");
    expect_eq(tabs.list.len, 2);

    ui_tabs_select(&tabs, 2);
    expect_eq(ui_tabs_selected(&tabs), 2);
    ui_tabs_deselect(&tabs);
    expect_eq(ui_tabs_selected(&tabs), 0);

    ui_tabs_clear(&tabs);
    expect_eq(tabs.list.len, 0);
    expect_eq(tabs.first, 0);

    ui_tabs_free(&tabs);
    expect_null(tabs.list.v);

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
    struct pos body = make_pos(tabs.list.v[1].x + tabs.s.pad.w + 2, tabs.w.y + 4);
    ev_inject_mouse(body, true);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_tabs_event(&tabs), ui_tabs_ev_select);
    expect_eq(ui_tabs_selected(&tabs), 20);
    ev_inject_reset();

    // Click 'x' close button on tabB -> closes 20, selects neighbor 30.
    unit close_w = font_measure(tabs.s.font, str_lit("x")).w;
    unit close_x = (tabs.list.v[1].x + tabs.list.v[1].w) - (tabs.s.pad.w + close_w) + 1;
    ev_inject_mouse(make_pos(close_x, tabs.w.y + 4), true);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_tabs_event(&tabs), ui_tabs_ev_close);
    expect_eq(ui_tabs_closed(&tabs), 20);
    expect_eq(ui_tabs_closed(&tabs), 0);
    expect_eq(tabs.list.len, 2);
    expect_eq(ui_tabs_selected(&tabs), 30);
    ev_inject_reset();

    // Re-render remaining [10, 30] and close non-selected tabA (10) -> keeps 30 selected.
    layout = make_ui_layout(make_pos(0, 0), make_dim(480, 40));
    ui_tabs_render(&tabs, &layout);
    render_clear();

    close_x = (tabs.list.v[0].x + tabs.list.v[0].w) - (tabs.s.pad.w + close_w) + 1;
    ev_inject_mouse(make_pos(close_x, tabs.w.y + 4), true);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_tabs_event(&tabs), ui_tabs_ev_close);
    expect_eq(ui_tabs_closed(&tabs), 10);
    expect_eq(tabs.list.len, 1);
    expect_eq(ui_tabs_selected(&tabs), 30);
    ev_inject_reset();

    // Close last remaining tab (30) -> len == 0, selected == 0.
    layout = make_ui_layout(make_pos(0, 0), make_dim(480, 40));
    ui_tabs_render(&tabs, &layout);
    render_clear();

    close_x = (tabs.list.v[0].x + tabs.list.v[0].w) - (tabs.s.pad.w + close_w) + 1;
    ev_inject_mouse(make_pos(close_x, tabs.w.y + 4), true);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_tabs_event(&tabs), ui_tabs_ev_close);
    expect_eq(ui_tabs_closed(&tabs), 30);
    expect_eq(tabs.list.len, 0);
    expect_eq(ui_tabs_selected(&tabs), 0);
    ev_inject_reset();

    // Add [1, 2], select rightmost (2), close rightmost (2) -> falls back to 1.
    strbuf_set_cstr(ui_tabs_add(&tabs, 1), "one");
    strbuf_set_cstr(ui_tabs_add(&tabs, 2), "two");
    ui_tabs_select(&tabs, 2);
    layout = make_ui_layout(make_pos(0, 0), make_dim(480, 40));
    ui_tabs_render(&tabs, &layout);
    render_clear();

    close_x = (tabs.list.v[1].x + tabs.list.v[1].w) - (tabs.s.pad.w + close_w) + 1;
    ev_inject_mouse(make_pos(close_x, tabs.w.y + 4), true);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_tabs_event(&tabs), ui_tabs_ev_close);
    expect_eq(ui_tabs_closed(&tabs), 2);
    expect_eq(tabs.list.len, 1);
    expect_eq(ui_tabs_selected(&tabs), 1);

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
    ev_inject_mouse(make_pos(tabs.right.x + 2, tabs.w.y + 4), true);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_tabs_event(&tabs), ui_tabs_ev_nil);
    expect_eq(tabs.first, 1);
    ev_inject_reset();

    layout = make_ui_layout(make_pos(0, 0), make_dim(180, 40));
    ui_tabs_render(&tabs, &layout);
    render_clear();
    expect(tabs.left.show);

    // Click left arrow '<' twice in one frame from first == 1 -> clamps at 0 safely.
    ev_inject_mouse(make_pos(tabs.left.x + 2, tabs.w.y + 4), true);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_tabs_event(&tabs), ui_tabs_ev_nil);
    expect_eq(tabs.first, 0);
    expect(!tabs.left.show);
    ev_inject_reset();

    // Re-render from first == 0: tab 4 is off-screen (hidden).
    layout = make_ui_layout(make_pos(0, 0), make_dim(180, 40));
    ui_tabs_render(&tabs, &layout);
    render_clear();
    expect(tabs.list.v[3].hidden);

    // Programmatic ui_tabs_select(4) must scroll tab 4 into view on next render.
    ui_tabs_select(&tabs, 4);
    layout = make_ui_layout(make_pos(0, 0), make_dim(180, 40));
    ui_tabs_render(&tabs, &layout);
    render_clear();
    expect_eq(ui_tabs_selected(&tabs), 4);
    expect(!tabs.list.v[3].hidden);
    expect_gt(tabs.first, 0);

    // Selecting tab 1 scrolls back left so tab 1 is visible.
    ui_tabs_select(&tabs, 1);
    layout = make_ui_layout(make_pos(0, 0), make_dim(180, 40));
    ui_tabs_render(&tabs, &layout);
    render_clear();
    expect_eq(ui_tabs_selected(&tabs), 1);
    expect(!tabs.list.v[0].hidden);

    ui_tabs_free(&tabs);
    ui_test_end();
}

static void tabs_resize_reflow(void)
{
    ui_test_begin();

    struct ui_tabs tabs = ui_tabs_new(16, false);
    strbuf_set_cstr(ui_tabs_add(&tabs, 1), "tab_alpha");
    strbuf_set_cstr(ui_tabs_add(&tabs, 2), "tab_beta");
    strbuf_set_cstr(ui_tabs_add(&tabs, 3), "tab_gamma");
    strbuf_set_cstr(ui_tabs_add(&tabs, 4), "tab_delta");

    // Wide container: all 4 tabs visible, no scroll arrows.
    struct ui_layout layout = make_ui_layout(make_pos(0, 0), make_dim(480, 40));
    ui_tabs_render(&tabs, &layout);
    render_clear();
    expect_eq(tabs.w.w, 480);
    expect_eq(tabs.w.size.w, ui_layout_inf);
    expect(!tabs.left.show);
    expect(!tabs.right.show);
    for (size_t i = 0; i < tabs.list.len; ++i)
        expect(!tabs.list.v[i].hidden);

    // Shrink container: triggers reflow on width change without touching tabs.update.
    layout = make_ui_layout(make_pos(0, 0), make_dim(180, 40));
    ui_tabs_render(&tabs, &layout);
    render_clear();
    expect_eq(tabs.w.w, 180);
    expect(tabs.right.show);
    expect_eq(tabs.right.x, 180 - tabs.right.w);
    expect(tabs.list.v[3].hidden);

    // Extreme tiny container: clamps without underflow or crash.
    layout = make_ui_layout(make_pos(0, 0), make_dim(8, 40));
    ui_tabs_render(&tabs, &layout);
    render_clear();
    expect_eq(tabs.w.w, 8);
    expect_le(tabs.left.w + tabs.right.w, 8);
    expect_ge(tabs.right.x, tabs.w.x);

    // Grow back: tabs expand again and all 4 become visible.
    layout = make_ui_layout(make_pos(0, 0), make_dim(480, 40));
    ui_tabs_render(&tabs, &layout);
    render_clear();
    expect_eq(tabs.w.w, 480);
    expect_eq(tabs.first, 0);
    expect(!tabs.left.show);
    expect(!tabs.right.show);
    for (size_t i = 0; i < tabs.list.len; ++i)
        expect(!tabs.list.v[i].hidden);

    // Shift x at same width: tab positions shift cleanly.
    unit old_x = tabs.list.v[0].x;
    layout = make_ui_layout(make_pos(100, 0), make_dim(480, 40));
    ui_tabs_render(&tabs, &layout);
    render_clear();
    expect_eq(tabs.list.v[0].x, old_x + 100);

    ui_tabs_free(&tabs);
    ui_test_end();
}

static void tabs_proportional_widths(void)
{
    ui_test_begin();

    struct ui_tabs tabs = ui_tabs_new(8, true);
    strbuf_set_cstr(ui_tabs_add(&tabs, 1), "iiii");
    strbuf_set_cstr(ui_tabs_add(&tabs, 2), "WWWW");

    struct ui_layout layout = make_ui_layout(make_pos(0, 0), make_dim(480, 40));
    ui_tabs_render(&tabs, &layout);
    render_clear();

    unit close_w = font_measure(tabs.s.font, str_lit("x")).w;
    unit extra = font_metrics(tabs.s.font).space_w + close_w + (tabs.s.pad.w * 2);
    unit narrow_w = locus_max(
            font_measure(tabs.s.font, str_lit("iiii")).w,
            font_measure(tabs.s.bold, str_lit("iiii")).w);
    unit wide_w = locus_max(
            font_measure(tabs.s.font, str_lit("WWWW")).w,
            font_measure(tabs.s.bold, str_lit("WWWW")).w);
    expect_eq(tabs.list.v[0].w, narrow_w + extra);
    expect_eq(tabs.list.v[1].w, wide_w + extra);
    expect_lt(tabs.list.v[0].w, tabs.list.v[1].w);

    // Close proportional 'x' on wide tab 2.
    unit close_x = (tabs.list.v[1].x + tabs.list.v[1].w) - (tabs.s.pad.w + close_w) + 1;
    ev_inject_mouse(make_pos(close_x, tabs.w.y + 4), true);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_tabs_event(&tabs), ui_tabs_ev_close);
    expect_eq(ui_tabs_closed(&tabs), 2);

    ui_tabs_free(&tabs);
    ui_test_end();
}

static void tabs_pool_reuse_and_realloc(void)
{
    ui_test_begin();

    struct ui_tabs tabs = ui_tabs_new(12, true);
    strbuf_set_cstr(ui_tabs_add(&tabs, 1), "alpha");
    strbuf_set_cstr(ui_tabs_add(&tabs, 2), "beta_old");
    strbuf_set_cstr(ui_tabs_add(&tabs, 3), "gamma");
    strbuf_set_cstr(ui_tabs_add(&tabs, 4), "delta");

    struct ui_layout layout = make_ui_layout(make_pos(0, 0), make_dim(640, 40));
    ui_tabs_render(&tabs, &layout);
    render_clear();

    // Close middle tab (2) -> rotates its pooled strbuf to slot [3] in [len, cap).
    unit close_w = font_measure(tabs.s.font, str_lit("x")).w;
    unit close_x = (tabs.list.v[1].x + tabs.list.v[1].w) - (tabs.s.pad.w + close_w) + 1;
    const char *closed_buf = tabs.list.v[1].str.str;
    ev_inject_mouse(make_pos(close_x, tabs.w.y + 4), true);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_tabs_event(&tabs), ui_tabs_ev_close);
    expect_eq(ui_tabs_closed(&tabs), 2);
    expect_eq(tabs.list.len, 3U);
    ev_inject_reset();

    // Re-adding reuses pooled slot [3] and clears old label before returning.
    struct strbuf *reused = ui_tabs_add(&tabs, 5);
    expect_eq(reused->str, closed_buf);
    expect_eq(reused->len, 0U);
    expect_str_eq(strbuf_cstr(reused), "");
    strbuf_set_cstr(reused, "epsilon");

    // Add past arr_init_cap (8 -> 16) and verify all labels survive realloc.
    for (size_t id = 6; id <= 12; ++id)
        strbuf_setf(ui_tabs_add(&tabs, id), "tab_%zu", id);

    expect_eq(tabs.list.len, 11U);
    expect_eq(tabs.list.cap, 16U);
    expect_eq(tabs.list.v[0].user, 1U);
    expect_str_eq(strbuf_cstr(&tabs.list.v[0].str), "alpha");
    expect_eq(tabs.list.v[3].user, 5U);
    expect_str_eq(strbuf_cstr(&tabs.list.v[3].str), "epsilon");
    expect_eq(tabs.list.v[10].user, 12U);
    expect_str_eq(strbuf_cstr(&tabs.list.v[10].str), "tab_12");

    // Close one tab after realloc so free covers active, pooled inactive, and zeroed tail slots.
    layout = make_ui_layout(make_pos(0, 0), make_dim(1280, 40));
    ui_tabs_render(&tabs, &layout);
    render_clear();
    close_x = (tabs.list.v[1].x + tabs.list.v[1].w) - (tabs.s.pad.w + close_w) + 1;
    ev_inject_mouse(make_pos(close_x, tabs.w.y + 4), true);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_tabs_event(&tabs), ui_tabs_ev_close);
    expect_eq(ui_tabs_closed(&tabs), 3);
    expect_eq(tabs.list.len, 10U);

    ui_tabs_free(&tabs);
    expect_null(tabs.list.v);
    expect_eq(tabs.list.len, 0U);
    expect_eq(tabs.list.cap, 0U);

    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case tabs_tests[] = {
    test_case(tabs_basics_and_empty_guard),
    test_case(tabs_select_and_close),
    test_case(tabs_scroll_arrows),
    test_case(tabs_resize_reflow),
    test_case(tabs_proportional_widths),
    test_case(tabs_pool_reuse_and_realloc),
};
