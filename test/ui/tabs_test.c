/* tabs_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static enum ui_tabs_ev tabs_click(struct ui_tabs *tabs, struct pos p)
{
    ev_inject_mouse(p, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_tabs_event(tabs);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    enum ui_tabs_ev ev = ui_tabs_event(tabs);
    ev_inject_reset();
    return ev;
}

static void tabs_check_close(
        struct test_loc loc,
        struct ui_tabs *tabs,
        size_t idx,
        uint64_t exp_closed,
        size_t exp_len,
        uint64_t exp_selected)
{
    test_scope_push(loc, "idx=%zu exp_closed=%lu", idx, exp_closed);
    unit close_sz = ui_st.metric.icon_sm;
    unit close_x = (tabs->list.v[idx].x + tabs->list.v[idx].w)
            - (tabs->s->pad.w + close_sz) + 2;
    expect_eq(tabs_click(tabs, make_pos(close_x, tabs->w.y + tabs->w.h / 2)), ui_tabs_ev_close);
    expect_eq(ui_tabs_closed(tabs), exp_closed);
    expect_eq(ui_tabs_closed(tabs), 0);
    expect_eq(tabs->list.len, exp_len);
    expect_eq(ui_tabs_selected(tabs), exp_selected);
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_tabs_add_select_clear(void)
{
    ui_test_begin();

    struct ui_tabs tabs = ui_tabs(.closable = true);
    expect(tabs.w.tabbable);
    strbuf_set_cstr(ui_tabs_add(&tabs, 1), "one");
    strbuf_set_cstr(ui_tabs_add_s(&tabs, 2, ui_st.rgba.status.warn), "two");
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

static void t_tabs_empty_click(void)
{
    ui_test_begin();

    struct ui_tabs tabs = ui_tabs(.closable = true);
    tabs.w.r = make_rect(0, 0, 320, tabs.s->height);
    ui_tabs_render(&tabs);
    render_clear();

    expect_eq(tabs_click(&tabs, make_pos(16, 8)), ui_tabs_ev_nil);
    expect_eq(tabs.first, 0);

    ui_tabs_free(&tabs);
    ui_test_end();
}

static void t_tabs_event_select_and_keys(void)
{
    ui_test_begin();

    struct ui_tabs tabs = ui_tabs(.closable = true);
    strbuf_set_cstr(ui_tabs_add(&tabs, 10), "tabA");
    strbuf_set_cstr(ui_tabs_add(&tabs, 20), "tabB");
    strbuf_set_cstr(ui_tabs_add(&tabs, 30), "tabC");

    tabs.w.r = make_rect(0, 0, 480, tabs.s->height);
    ui_tabs_render(&tabs);
    render_clear();

    struct pos body = make_pos(tabs.list.v[1].x + tabs.s->pad.w + 2, tabs.w.y + 8);
    expect_eq(tabs_click(&tabs, body), ui_tabs_ev_select);
    expect_eq(ui_tabs_selected(&tabs), 20);
    expect(rect_eq(ui_tabs_tab_rect(&tabs, 20),
            make_rect(tabs.list.v[1].x, tabs.w.y, tabs.list.v[1].w, tabs.w.h)));

    ui_focus_acquire(nullptr, &tabs.w);
    ev_inject_key(ev_key_right, ev_state_down, ev_mods_nil);
    expect_eq(ui_tabs_event(&tabs), ui_tabs_ev_select);
    expect_eq(ui_tabs_selected(&tabs), 30);

    ev_inject_key(ev_key_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_tabs_event(&tabs), ui_tabs_ev_select);
    expect_eq(ui_tabs_selected(&tabs), 20);

    ui_tabs_free(&tabs);
    ui_test_end();
}

static void t_tabs_event_close(void)
{
    ui_test_begin();

    struct ui_tabs tabs = ui_tabs(.closable = true);
    strbuf_set_cstr(ui_tabs_add(&tabs, 10), "tabA");
    strbuf_set_cstr(ui_tabs_add(&tabs, 20), "tabB");
    strbuf_set_cstr(ui_tabs_add(&tabs, 30), "tabC");
    ui_tabs_select(&tabs, 20);

    tabs.w.r = make_rect(0, 0, 480, tabs.s->height);
    ui_tabs_render(&tabs);
    render_clear();

    tabs_check_close(test_loc_here(), &tabs, 1, 20, 2, 30);

    ui_tabs_render(&tabs);
    render_clear();
    tabs_check_close(test_loc_here(), &tabs, 0, 10, 1, 30);

    ui_tabs_render(&tabs);
    render_clear();
    tabs_check_close(test_loc_here(), &tabs, 0, 30, 0, 0);

    strbuf_set_cstr(ui_tabs_add(&tabs, 1), "one");
    strbuf_set_cstr(ui_tabs_add(&tabs, 2), "two");
    ui_tabs_select(&tabs, 2);
    ui_tabs_render(&tabs);
    render_clear();
    tabs_check_close(test_loc_here(), &tabs, 1, 2, 1, 1);

    ui_tabs_free(&tabs);
    ui_test_end();
}

static void t_tabs_event_arrows(void)
{
    ui_test_begin();

    struct ui_tabs tabs = ui_tabs();
    strbuf_set_cstr(ui_tabs_add(&tabs, 1), "tab_alpha");
    strbuf_set_cstr(ui_tabs_add(&tabs, 2), "tab_beta");
    strbuf_set_cstr(ui_tabs_add(&tabs, 3), "tab_gamma");
    strbuf_set_cstr(ui_tabs_add(&tabs, 4), "tab_delta");

    tabs.w.r = make_rect(0, 0, 180, tabs.s->height);
    ui_tabs_render(&tabs);
    render_clear();

    expect_eq(tabs.first, 0);
    expect(!tabs.left.show);
    expect(tabs.right.show);

    expect_eq(tabs_click(&tabs, make_pos(tabs.right.x + 2, tabs.w.y + 8)), ui_tabs_ev_nil);
    expect_eq(tabs.first, 1);

    ui_tabs_render(&tabs);
    render_clear();
    expect(tabs.left.show);

    expect_eq(tabs_click(&tabs, make_pos(tabs.left.x + 2, tabs.w.y + 8)), ui_tabs_ev_nil);
    expect_eq(tabs.first, 0);
    expect(!tabs.left.show);

    ui_tabs_free(&tabs);
    ui_test_end();
}

static void t_tabs_select_scroll(void)
{
    ui_test_begin();

    struct ui_tabs tabs = ui_tabs();
    strbuf_set_cstr(ui_tabs_add(&tabs, 1), "tab_alpha");
    strbuf_set_cstr(ui_tabs_add(&tabs, 2), "tab_beta");
    strbuf_set_cstr(ui_tabs_add(&tabs, 3), "tab_gamma");
    strbuf_set_cstr(ui_tabs_add(&tabs, 4), "tab_delta");

    tabs.w.r = make_rect(0, 0, 180, tabs.s->height);
    ui_tabs_render(&tabs);
    render_clear();
    expect(tabs.list.v[3].hidden);

    ui_tabs_select(&tabs, 4);
    ui_tabs_render(&tabs);
    render_clear();
    expect_eq(ui_tabs_selected(&tabs), 4);
    expect(!tabs.list.v[3].hidden);
    expect_gt(tabs.first, 0);

    ui_tabs_select(&tabs, 1);
    ui_tabs_render(&tabs);
    render_clear();
    expect_eq(ui_tabs_selected(&tabs), 1);
    expect(!tabs.list.v[0].hidden);

    ui_tabs_free(&tabs);
    ui_test_end();
}

static void t_tabs_resize_reflow(void)
{
    ui_test_begin();

    struct ui_tabs tabs = ui_tabs();
    strbuf_set_cstr(ui_tabs_add(&tabs, 1), "tab_alpha");
    strbuf_set_cstr(ui_tabs_add(&tabs, 2), "tab_beta");
    strbuf_set_cstr(ui_tabs_add(&tabs, 3), "tab_gamma");
    strbuf_set_cstr(ui_tabs_add(&tabs, 4), "tab_delta");

    tabs.w.r = make_rect(0, 0, 480, tabs.s->height);
    ui_tabs_render(&tabs);
    render_clear();
    expect_eq(tabs.w.w, 480);
    expect_eq(tabs.w.size.w, ui_layout_inf);
    expect(!tabs.left.show);
    expect(!tabs.right.show);
    for (size_t i = 0; i < tabs.list.len; ++i)
        expect(!tabs.list.v[i].hidden);

    tabs.w.r = make_rect(0, 0, 180, tabs.s->height);
    ui_tabs_render(&tabs);
    render_clear();
    expect_eq(tabs.w.w, 180);
    expect(tabs.right.show);
    expect_eq(tabs.right.x, 180 - tabs.right.w);
    expect(tabs.list.v[3].hidden);

    tabs.w.r = make_rect(0, 0, 8, tabs.s->height);
    ui_tabs_render(&tabs);
    render_clear();
    expect_eq(tabs.w.w, 8);
    expect_le(tabs.left.w + tabs.right.w, 8);
    expect_ge(tabs.right.x, tabs.w.x);

    tabs.w.r = make_rect(0, 0, 480, tabs.s->height);
    ui_tabs_render(&tabs);
    render_clear();
    expect_eq(tabs.w.w, 480);
    expect_eq(tabs.first, 0);
    expect(!tabs.left.show);
    expect(!tabs.right.show);
    for (size_t i = 0; i < tabs.list.len; ++i)
        expect(!tabs.list.v[i].hidden);

    unit old_x = tabs.list.v[0].x;
    tabs.w.r = make_rect(100, 0, 480, tabs.s->height);
    ui_tabs_render(&tabs);
    render_clear();
    expect_eq(tabs.list.v[0].x, old_x + 100);

    ui_tabs_free(&tabs);
    ui_test_end();
}

static void t_tabs_proportional_widths(void)
{
    ui_test_begin();

    struct ui_tabs tabs = ui_tabs(.closable = true);
    strbuf_set_cstr(ui_tabs_add(&tabs, 1), "iiii");
    strbuf_set_cstr(ui_tabs_add(&tabs, 2), "WWWW");

    tabs.w.r = make_rect(0, 0, 480, tabs.s->height);
    ui_tabs_render(&tabs);
    render_clear();

    unit extra = ui_st.gap.md + ui_st.metric.icon_sm + (tabs.s->pad.w * 2);
    unit narrow_w = locus_max(
            font_measure(tabs.s->font, str_lit("iiii")).w,
            font_measure(tabs.s->bold, str_lit("iiii")).w);
    unit wide_w = locus_max(
            font_measure(tabs.s->font, str_lit("WWWW")).w,
            font_measure(tabs.s->bold, str_lit("WWWW")).w);
    expect_eq(tabs.list.v[0].w, narrow_w + extra);
    expect_eq(tabs.list.v[1].w, wide_w + extra);
    expect_lt(tabs.list.v[0].w, tabs.list.v[1].w);

    tabs_check_close(test_loc_here(), &tabs, 1, 2, 1, 0);

    ui_tabs_free(&tabs);
    ui_test_end();
}

static void t_tabs_pool_reuse_and_realloc(void)
{
    ui_test_begin();

    struct ui_tabs tabs = ui_tabs(.closable = true);
    strbuf_set_cstr(ui_tabs_add(&tabs, 1), "alpha");
    strbuf_set_cstr(ui_tabs_add(&tabs, 2), "beta_old");
    strbuf_set_cstr(ui_tabs_add(&tabs, 3), "gamma");
    strbuf_set_cstr(ui_tabs_add(&tabs, 4), "delta");

    tabs.w.r = make_rect(0, 0, 640, tabs.s->height);
    ui_tabs_render(&tabs);
    render_clear();

    const char *closed_buf = tabs.list.v[1].str.str;
    tabs_check_close(test_loc_here(), &tabs, 1, 2, 3U, 0);

    struct strbuf *reused = ui_tabs_add(&tabs, 5);
    expect_eq(reused->str, closed_buf);
    expect_eq(reused->len, 0U);
    expect_str_eq(strbuf_cstr(reused), "");
    strbuf_set_cstr(reused, "epsilon");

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

    tabs.w.r = make_rect(0, 0, 1280, tabs.s->height);
    ui_tabs_render(&tabs);
    render_clear();
    tabs_check_close(test_loc_here(), &tabs, 1, 3, 10U, 0);

    ui_tabs_free(&tabs);
    expect_null(tabs.list.v);
    expect_eq(tabs.list.len, 0U);
    expect_eq(tabs.list.cap, 0U);

    ui_test_end();
}

static void t_tabs_select_invalid_under_overflow(void)
{
    ui_test_begin();

    struct ui_tabs tabs = ui_tabs();
    strbuf_set_cstr(ui_tabs_add(&tabs, 1), "tab_alpha");
    strbuf_set_cstr(ui_tabs_add(&tabs, 2), "tab_beta");
    strbuf_set_cstr(ui_tabs_add(&tabs, 3), "tab_gamma");
    strbuf_set_cstr(ui_tabs_add(&tabs, 4), "tab_delta");

    tabs.w.r = make_rect(0, 0, 180, tabs.s->height);
    ui_tabs_render(&tabs);
    render_clear();

    ui_tabs_select(&tabs, 2);
    ui_tabs_select(&tabs, 0);
    ui_tabs_render(&tabs);
    render_clear();
    expect_eq(ui_tabs_selected(&tabs), 0U);
    expect(!tabs.select.update);

    ui_tabs_select(&tabs, 9999);
    ui_tabs_render(&tabs);
    render_clear();
    expect_eq(ui_tabs_selected(&tabs), 9999U);
    expect(!tabs.select.update);

    ui_tabs_free(&tabs);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case tabs_tests[] = {
    test_case(tabs_add_select_clear),
    test_case(tabs_empty_click),
    test_case(tabs_event_select_and_keys),
    test_case(tabs_event_close),
    test_case(tabs_event_arrows),
    test_case(tabs_select_scroll),
    test_case(tabs_resize_reflow),
    test_case(tabs_proportional_widths),
    test_case(tabs_pool_reuse_and_realloc),
    test_case(tabs_select_invalid_under_overflow),
};
