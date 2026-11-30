/* panel_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void panel_alloc_and_resize(void)
{
    ui_test_begin();

    struct ui_panel *menu = ui_panel_alloc_menu(make_dim(ui_layout_inf, 24));
    require_not_null(menu);
    expect(menu->menu);
    expect(menu->visible);
    expect_eq(menu->w.w, ui_layout_inf);
    expect_eq(menu->w.h, 24 + menu->s.margin.h * 2);

    struct ui_panel *title = ui_panel_alloc_title(make_dim(120, 80), ui_str_c("info"));
    require_not_null(title);
    expect(!title->menu);
    expect(title->visible);
    expect_eq(title->w.w, 120 + title->s.margin.w * 2);
    expect_eq(title->w.h, 80 + title->s.margin.h * 2);

    ui_panel_resize(title, make_dim(200, ui_layout_inf));
    expect_eq(title->w.w, 200 + title->s.margin.w * 2);
    expect_eq(title->w.h, 80 + title->s.margin.h * 2);

    ui_panel_free(nullptr);
    ui_panel_free(title);
    ui_panel_free(menu);
    ui_test_end();
}

static void panel_show_hide_and_focus(void)
{
    ui_test_begin();

    int elem = 0;
    struct ui_panel *p = ui_panel_alloc_title(make_dim(120, 80), ui_str_c("win"));
    require_not_null(p);

    ui_focus_acquire(p, &elem);
    expect_eq(ui_focus_panel(), p);
    expect_eq(ui_focus_element(), &elem);

    ui_panel_hide(p);
    expect(!p->visible);
    expect_null(ui_focus_panel());
    expect_null(ui_focus_element());
    expect_eq(p->focus, &elem);

    // ui_panel_focus() on hidden panel must not acquire focus.
    ui_panel_focus(p);
    expect_null(ui_focus_panel());

    ui_panel_show(p);
    expect(p->visible);
    expect_eq(ui_focus_panel(), p);
    expect_eq(ui_focus_element(), &elem);

    ui_panel_free(p);
    ui_test_end();
}

static void panel_event_click_menu_and_close(void)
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

    // Click inside title panel acquires focus.
    ev_test_mouse(make_pos(win->w.x + 10, win->w.y + win->w.h - 10), true);
    ev_test_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_eq(ui_focus_panel(), win);
    ev_test_reset();

    // Click inside menu bar must NOT steal focus from active titled panel.
    ev_test_mouse(make_pos(menu->w.x + 10, menu->w.y + 5), true);
    ev_test_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(menu), ui_panel_ev_nil);
    expect_eq(ui_focus_panel(), win);
    ev_test_reset();

    // ui_panel_focus(menu) and ui_panel_show(menu) must never focus a menu panel.
    ui_panel_focus(menu);
    expect_eq(ui_focus_panel(), win);
    ui_panel_hide(menu);
    ui_panel_show(menu);
    expect(menu->visible);
    expect_eq(ui_focus_panel(), win);

    // Click title bar consumes down button; click outside win releases focus.
    ev_test_mouse(make_pos(win->w.x + 10, win->w.y + 4), true);
    ev_test_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_null(ev_next_button(nullptr));
    ev_test_reset();

    ev_test_mouse(make_pos(900, 900), true);
    ev_test_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_null(ui_focus_panel());
    ev_test_reset();

    // Click close "X" button on ev_state_up closes and hides titled panel.
    struct pos close_mid = make_pos(
            win->close.w.x + win->close.w.w / 2,
            win->close.w.y + win->close.w.h / 2);
    ev_test_mouse(close_mid, true);
    ev_test_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_close);
    expect(!win->visible);
    expect_eq(ui_panel_event(win), ui_panel_ev_skip);

    ui_panel_free(win);
    ui_panel_free(menu);
    ui_test_end();
}

static void panel_event_consume_test(void)
{
    ui_test_begin();

    struct ui_panel *win = ui_panel_alloc_title(make_dim(160, 100), ui_str_c("win"));
    require_not_null(win);

    struct ui_layout root = ui_test_layout();
    (void) ui_panel_render(win, &root);
    render_layer_pop();
    render_clear();

    ui_panel_focus(win);
    ev_test_mouse(make_pos(win->w.x + 10, win->w.y + 40), true);
    ev_test_key('k', ev_state_down, ev_mods_nil);
    ev_test_button(ev_button_right, ev_state_down, ev_mods_nil);

    ui_panel_event_consume(win);
    expect_null(ev_next_key(nullptr));
    expect_null(ev_next_button(nullptr));

    ui_panel_free(win);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case panel_tests[] = {
    test_case(panel_alloc_and_resize),
    test_case(panel_show_hide_and_focus),
    test_case(panel_event_click_menu_and_close),
    test_case(panel_event_consume_test),
};
