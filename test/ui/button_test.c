/* button_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void button_check_click_case(
        struct test_loc loc,
        bool disabled,
        struct pos click_pos,
        uint8_t button,
        enum ev_state state,
        bool exp_fire,
        bool exp_consumed)
{
    test_scope_push(loc, "disabled=%d pos=(%ld,%ld) btn=%u state=%u",
                    disabled, click_pos.x, click_pos.y, button, state);
    ui_test_begin();

    struct ui_layout layout = ui_test_layout();
    struct ui_button btn = ui_button_new(ui_str_c("save"));
    ui_widget_disabled(&btn, disabled);
    ui_button_render(&btn, &layout);
    render_clear();

    ev_test_mouse(click_pos, true);
    ev_test_button(button, state, ev_mods_nil);

    expect_eq(ui_button_event(&btn), exp_fire);
    if (exp_consumed) expect_null(ev_next_button(nullptr));
    else expect_not_null(ev_next_button(nullptr));

    ui_button_free(&btn);
    ui_test_end();
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void button_create(void)
{
    ui_test_begin();

    struct ui_button base = ui_button_new(ui_str_c("ok"));
    struct dim exp_base = engine_dim_margin(2, 1, ui_st.button.base.margin);
    expect_eq(base.w.w, exp_base.w);
    expect_eq(base.w.h, exp_base.h);
    expect(!base.w.disabled);

    struct ui_button line = ui_button_new_s(&ui_st.button.line, ui_str_v(6));
    struct dim exp_line = engine_dim_margin(6, 1, ui_st.button.line.margin);
    expect_eq(line.w.w, exp_line.w);
    expect_eq(line.w.h, exp_line.h);
    expect_eq(line.s.align, ui_st.button.line.align);

    ui_button_free(&line);
    ui_button_free(&base);
    ui_test_end();
}

static void button_click(void)
{
    struct pos in = make_pos(4, 4);
    struct pos out = make_pos(400, 400);

    button_check_click_case(
            test_loc_here(), false, in, ev_button_left, ev_state_down, false, false);
    button_check_click_case(
            test_loc_here(), false, in, ev_button_left, ev_state_up, true, true);
    button_check_click_case(
            test_loc_here(), false, out, ev_button_left, ev_state_up, false, false);
    button_check_click_case(
            test_loc_here(), false, in, ev_button_right, ev_state_up, false, false);
    button_check_click_case(
            test_loc_here(), true, in, ev_button_left, ev_state_up, false, false);
}

static void button_check_key_case(
        struct test_loc loc,
        bool focused,
        bool disabled,
        bool visible,
        uint16_t key,
        enum ev_state state,
        bool exp_fire,
        bool exp_consumed)
{
    test_scope_push(loc, "focused=%d disabled=%d visible=%d key=%u state=%u",
                    focused, disabled, visible, key, state);
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(120, 80), ui_str_c("p"));
    require_not_null(p);

    struct ui_button btn = ui_button_new(ui_str_c("apply"));
    ui_focus_register(p, &btn.w);

    struct ui_layout root = ui_test_layout();
    struct ui_layout layout = ui_panel_render(p, &root);
    ui_button_render(&btn, &layout);
    render_layer_pop();
    render_clear();

    if (focused) ui_focus_acquire(p, &btn.w);
    if (disabled) ui_widget_disable(&btn.w);
    if (!visible) ui_widget_hide(&btn.w);

    layout = ui_panel_render(p, &root);
    ui_button_render(&btn, &layout);
    render_layer_pop();
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    ev_test_key(key, state, ev_mods_nil);
    expect_eq(ui_button_event(&btn), exp_fire);
    if (exp_consumed) expect_null(ev_next_key(nullptr));
    else expect_not_null(ev_next_key(nullptr));

    // Hidden button also ignores mouse clicks.
    if (!visible) {
        ev_test_reset();
        ev_test_mouse(make_pos(btn.w.x + 2, btn.w.y + 2), true);
        ev_test_button(ev_button_left, ev_state_up, ev_mods_nil);
        expect(!ui_button_event(&btn));
        expect_not_null(ev_next_button(nullptr));
    }

    ui_button_free(&btn);
    ui_panel_free(p);
    ui_test_end();
    test_scope_pop();
}

static void button_keyboard_activation(void)
{
    button_check_key_case(test_loc_here(), true, false, true, ev_key_return, ev_state_down, true, true);
    button_check_key_case(test_loc_here(), true, false, true, ev_key_space, ev_state_down, true, true);
    button_check_key_case(test_loc_here(), true, false, true, ev_key_return, ev_state_up, false, false);
    button_check_key_case(test_loc_here(), true, false, true, 'a', ev_state_down, false, false);
    button_check_key_case(test_loc_here(), false, false, true, ev_key_return, ev_state_down, false, false);
    button_check_key_case(test_loc_here(), true, true, true, ev_key_return, ev_state_down, false, false);
    button_check_key_case(test_loc_here(), true, true, true, ev_key_space, ev_state_down, false, false);
    button_check_key_case(test_loc_here(), true, false, false, ev_key_return, ev_state_down, false, false);
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case button_tests[] = {
    test_case(button_create),
    test_case(button_click),
    test_case(button_keyboard_activation),
};
