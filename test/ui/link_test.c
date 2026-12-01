/* link_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void link_check_click_case(
        struct test_loc loc,
        bool disabled,
        struct pos click_pos,
        enum ev_state state,
        bool exp_fire,
        bool exp_consumed)
{
    test_scope_push(loc, "disabled=%d pos=(%ld,%ld) state=%u",
                    disabled, click_pos.x, click_pos.y, state);
    ui_test_begin();

    struct ui_layout layout = ui_test_layout();
    struct ui_link link = ui_link_new(ui_str_c("docs"));
    ui_widget_disabled(&link, disabled);
    ui_link_render(&link, &layout);
    render_clear();

    ev_inject_mouse(click_pos, true);
    ev_inject_button(ev_button_left, state, ev_mods_nil);

    expect_eq(ui_link_event(&link), exp_fire);
    if (exp_consumed) expect_null(ev_next_button(nullptr));
    else expect_not_null(ev_next_button(nullptr));

    ui_link_free(&link);
    ui_test_end();
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_link_create_and_click(void)
{
    ui_test_begin();
    struct ui_link link = ui_link_new(ui_str_c("docs"));
    struct dim exp = font_measure(ui_st.link.font, str_lit("docs"));
    expect_eq(link.w.w, exp.w);
    expect_eq(link.w.h, exp.h);
    expect(!link.w.disabled);
    ui_link_free(&link);
    ui_test_end();

    struct pos in = make_pos(4, 4);
    struct pos out = make_pos(400, 400);

    link_check_click_case(test_loc_here(), false, in, ev_state_down, false, false);
    link_check_click_case(test_loc_here(), false, in, ev_state_up, true, true);
    link_check_click_case(test_loc_here(), false, out, ev_state_up, false, false);
    link_check_click_case(test_loc_here(), true, in, ev_state_up, false, false);
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case link_tests[] = {
    test_case(link_create_and_click),
};
