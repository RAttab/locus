/* panel_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_panel_alloc_and_resize(void)
{
    ui_test_begin();

    struct ui_panel *menu = ui_panel_alloc_menu(make_dim(ui_layout_inf, 24));
    require_not_null(menu);
    expect(menu->menu);
    expect(menu->w.visible);
    expect_eq(menu->w.w, ui_layout_inf);
    expect_eq(menu->w.size.w, ui_layout_inf);
    expect_eq(menu->w.h, 24 + menu->s.margin.h * 2);
    expect_eq(menu->w.size.h, 24 + menu->s.margin.h * 2);

    struct ui_panel *title = ui_panel_alloc_title(make_dim(120, 80), ui_str_c("info"));
    require_not_null(title);
    expect(!title->menu);
    expect(title->w.visible);
    expect_eq(title->w.w, 120 + title->s.margin.w * 2);
    expect_eq(title->w.h, 80 + title->s.margin.h * 2);

    ui_panel_resize(title, make_dim(200, ui_layout_inf));
    expect_eq(title->w.w, 200 + title->s.margin.w * 2);
    expect_eq(title->w.h, 80 + title->s.margin.h * 2);
    expect_eq(title->w.size.w, 200 + title->s.margin.w * 2);
    expect_eq(title->w.size.h, 80 + title->s.margin.h * 2);

    ui_panel_free(nullptr);
    ui_panel_free(title);
    ui_panel_free(menu);
    ui_test_end();
}

static void t_panel_show_hide_and_focus(void)
{
    ui_test_begin();

    struct ui_widget elem = make_ui_widget(make_dim(10, 10));
    struct ui_panel *p = ui_panel_alloc_title(make_dim(120, 80), ui_str_c("win"));
    require_not_null(p);

    ui_focus_acquire(p, &elem);
    expect_eq(ui_focus_panel(), p);
    expect_eq(ui_focus_element(), &elem);

    ui_panel_hide(p);
    expect(!p->w.visible);
    expect_null(ui_focus_panel());
    expect_null(ui_focus_element());
    expect_eq(p->focus, &elem);

    // ui_panel_focus() on hidden panel must not acquire focus.
    ui_panel_focus(p);
    expect_null(ui_focus_panel());

    ui_panel_show(p);
    expect(p->w.visible);
    expect_eq(ui_focus_panel(), p);
    expect_eq(ui_focus_element(), &elem);

    ui_panel_free(p);
    ui_test_end();
}

static void t_panel_menu_focus_ignored(void)
{
    ui_test_begin();

    struct ui_panel *menu = ui_panel_alloc_menu(make_dim(200, 24));
    struct ui_panel *win = ui_panel_alloc_title(make_dim(200, 120), ui_str_c("win"));
    require_not_null(menu);
    require_not_null(win);

    struct ui_layout root = ui_test_layout();
    (void) ui_panel_render(menu, &root);
    render_layer_pop();
    ui_layout_next_row(&root);
    (void) ui_panel_render(win, &root);
    render_layer_pop();
    render_clear();

    ui_panel_focus(win);
    expect_eq(ui_focus_panel(), win);

    // Click inside menu bar must NOT steal focus from active titled panel.
    ev_inject_mouse(make_pos(menu->w.x + 10, menu->w.y + 5), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(menu), ui_panel_ev_nil);
    expect_eq(ui_focus_panel(), win);
    ev_inject_reset();

    // ui_panel_focus(menu) and ui_panel_show(menu) must never focus a menu panel.
    ui_panel_focus(menu);
    expect_eq(ui_focus_panel(), win);
    ui_panel_hide(menu);
    ui_panel_show(menu);
    expect(menu->w.visible);
    expect_eq(ui_focus_panel(), win);

    ui_panel_free(win);
    ui_panel_free(menu);
    ui_test_end();
}

static void t_panel_event_click_focus(void)
{
    ui_test_begin();

    struct ui_panel *win = ui_panel_alloc_title(make_dim(200, 120), ui_str_c("win"));
    require_not_null(win);

    struct ui_layout root = ui_test_layout();
    (void) ui_panel_render(win, &root);
    render_layer_pop();
    render_clear();

    // Click inside title panel acquires focus.
    ev_inject_mouse(make_pos(win->w.x + 10, win->w.y + win->w.h - 10), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_eq(ui_focus_panel(), win);
    ev_inject_reset();

    // Click title bar consumes down button; click outside win releases focus.
    ev_inject_mouse(make_pos(win->w.x + 10, win->w.y + 4), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_null(ev_next_button(nullptr));
    ev_inject_reset();

    ev_inject_mouse(make_pos(900, 900), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_null(ui_focus_panel());
    ev_inject_reset();

    ui_panel_free(win);
    ui_test_end();
}

static void t_panel_event_close(void)
{
    ui_test_begin();

    struct ui_panel *win = ui_panel_alloc_title(make_dim(200, 120), ui_str_c("win"));
    require_not_null(win);

    struct ui_layout root = ui_test_layout();
    (void) ui_panel_render(win, &root);
    render_layer_pop();
    render_clear();

    // Click close "X" button on ev_state_up closes and hides titled panel.
    struct pos close_mid = make_pos(
            win->close.w.x + win->close.w.w / 2,
            win->close.w.y + win->close.w.h / 2);
    ev_inject_mouse(close_mid, true);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_close);
    expect(!win->w.visible);
    expect_eq(ui_panel_event(win), ui_panel_ev_skip);

    ui_panel_free(win);
    ui_test_end();
}

static void t_panel_event_tab_cycle(void)
{
    ui_test_begin();

    struct ui_panel *menu = ui_panel_alloc_menu(make_dim(200, 24));
    struct ui_panel *win = ui_panel_alloc_title(make_dim(200, 120), ui_str_c("form"));
    require_not_null(menu);
    require_not_null(win);

    struct ui_input in = ui_input_new(win, 8);
    struct ui_button btn = ui_button_new(ui_str_c("ok"));
    ui_focus_register(win, &in.w);
    ui_focus_register(win, &btn.w);

    // Menu panel never consumes Tab even with widgets registered.
    struct ui_button mbtn = ui_button_new(ui_str_c("m"));
    ui_focus_register(menu, &mbtn.w);
    ev_inject_key(ev_key_tab, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(menu), ui_panel_ev_nil);
    expect_not_null(ev_next_key(nullptr));
    ev_inject_reset();

    // Unfocused titled panel does not consume Tab.
    ev_inject_key(ev_key_tab, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_null(ui_focus_element());
    expect_not_null(ev_next_key(nullptr));
    ev_inject_reset();

    // Focused titled panel cycles forward/backward on Tab/Shift+Tab.
    ui_panel_focus(win);
    ev_inject_key(ev_key_tab, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_eq(ui_focus_element(), &in.w);
    expect_null(ev_next_key(nullptr));

    ev_inject_key(ev_key_tab, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_eq(ui_focus_element(), &btn.w);
    expect_null(ev_next_key(nullptr));

    // Ctrl+Tab is left unconsumed by ui_panel_event().
    ev_inject_key(ev_key_tab, ev_state_down, ev_mods_ctrl);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_eq(ui_focus_element(), &btn.w);
    expect_not_null(ev_next_key(nullptr));
    ev_inject_reset();

    // When all registered widgets are hidden, Tab returns unconsumed.
    ui_widget_hide(&in.w);
    ui_widget_hide(&btn.w);
    expect_null(ui_focus_element());
    ev_inject_key(ev_key_tab, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_not_null(ev_next_key(nullptr));
    ev_inject_reset();

    ui_button_free(&mbtn);
    ui_button_free(&btn);
    ui_input_free(&in);
    ui_panel_free(win);
    ui_panel_free(menu);
    ui_test_end();
}

static void t_panel_event_consume_test(void)
{
    ui_test_begin();

    struct ui_panel *win = ui_panel_alloc_title(make_dim(160, 100), ui_str_c("win"));
    require_not_null(win);

    struct ui_layout root = ui_test_layout();
    (void) ui_panel_render(win, &root);
    render_layer_pop();
    render_clear();

    ui_panel_focus(win);
    ev_inject_mouse(make_pos(win->w.x + 10, win->w.y + 40), true);
    ev_inject_key('k', ev_state_down, ev_mods_nil);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);

    ui_panel_event_consume(win);
    expect_null(ev_next_key(nullptr));
    expect_null(ev_next_button(nullptr));

    ui_panel_free(win);
    ui_test_end();
}

static void t_panel_resize_reflow(void)
{
    ui_test_begin();

    struct ui_panel *bar = ui_panel_alloc_menu(make_dim(ui_layout_inf, 24));
    struct ui_panel *side = ui_panel_alloc_title(make_dim(120, ui_layout_inf), ui_str_c("side"));
    require_not_null(bar);
    require_not_null(side);

    struct ui_list list = ui_list_new(make_dim(ui_layout_inf, ui_layout_inf), 16);
    strbuf_set_cstr(ui_list_add(&list, 1), "item");

    const unit dims[][2] = {
        { 800, 400 },
        { 480, 200 },
        { 4, 4 },
        { 1280, 720 },
    };

    for (size_t i = 0; i < array_len(dims); ++i) {
        test_scope("pass=%zu dim=%ldx%ld", i, dims[i][0], dims[i][1]);

        struct ui_layout root = make_ui_layout(make_pos(0, 0), make_dim(dims[i][0], dims[i][1]));
        (void) ui_panel_render(bar, &root);
        render_layer_pop();
        ui_layout_next_row(&root);

        struct ui_layout inner = ui_panel_render(side, &root);
        ui_list_render(&list, &inner);
        render_layer_pop();
        render_clear();

        expect_eq(bar->w.size.w, ui_layout_inf);
        expect_eq(bar->w.w, dims[i][0]);
        expect_eq(side->w.size.h, ui_layout_inf);
        expect_eq(list.w.size.w, ui_layout_inf);
        expect_eq(list.w.size.h, ui_layout_inf);

        if (dims[i][0] >= 120 + side->s.margin.w * 2) {
            expect_eq(side->w.w, 120 + side->s.margin.w * 2);
            expect_eq(side->w.h, dims[i][1] - bar->w.h);
            expect_gt(list.w.w, 0);
            expect_gt(list.w.h, 0);
        }
        else {
            expect_ge(side->w.w, 0);
            expect_le(side->w.w, dims[i][0]);
            expect_ge(inner.base.dim.w, 0);
            expect_ge(inner.base.dim.h, 0);
        }
    }

    // Dynamic ui_panel_resize preserves ui_layout_inf height across resizes.
    ui_panel_resize(side, make_dim(240, ui_layout_inf));
    expect_eq(side->w.size.w, 240 + side->s.margin.w * 2);
    expect_eq(side->w.size.h, ui_layout_inf);

    struct ui_layout root = make_ui_layout(make_pos(0, 0), make_dim(1000, 500));
    (void) ui_panel_render(bar, &root);
    render_layer_pop();
    ui_layout_next_row(&root);
    (void) ui_panel_render(side, &root);
    render_layer_pop();
    render_clear();

    expect_eq(side->w.w, 240 + side->s.margin.w * 2);
    expect_eq(side->w.h, 500 - bar->w.h);

    ui_list_free(&list);
    ui_panel_free(side);
    ui_panel_free(bar);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case panel_tests[] = {
    test_case(panel_alloc_and_resize),
    test_case(panel_show_hide_and_focus),
    test_case(panel_menu_focus_ignored),
    test_case(panel_event_click_focus),
    test_case(panel_event_close),
    test_case(panel_event_tab_cycle),
    test_case(panel_event_consume_test),
    test_case(panel_resize_reflow),
};
