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
    btn.disabled = disabled;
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
    expect(!base.disabled);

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


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case button_tests[] = {
    test_case(button_create),
    test_case(button_click),
};
