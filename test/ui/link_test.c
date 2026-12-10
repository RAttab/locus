/* link_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void link_check_click_seq(
        struct test_loc loc,
        bool disabled,
        struct pos down_pos,
        struct pos up_pos,
        bool exp_fire)
{
    test_scope_push(loc, "disabled=%d down=(%ld,%ld) up=(%ld,%ld)",
                    disabled, down_pos.x, down_pos.y, up_pos.x, up_pos.y);
    ui_test_begin();

    struct ui_link link = ui_link(.text = "docs");
    link.w.r = make_rect(0, 0, link.w.size.w, link.w.size.h);
    ui_widget_disabled(&link, disabled);

    ev_inject_mouse(down_pos, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect(!ui_link_event(&link));
    ev_inject_reset();

    ev_inject_mouse(up_pos, true);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_link_event(&link), exp_fire);
    expect(!ui_capture_any());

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
    struct ui_link link = ui_link(.text = "docs");
    struct dim exp = font_measure(ui_st.link.font, str_lit("docs"));
    expect_eq(link.w.w, exp.w);
    expect_eq(link.w.h, exp.h);
    expect(link.w.tabbable);
    expect(!link.w.disabled);
    link.w.r = make_rect(0, 0, link.w.w, link.w.h);
    ui_link_render(&link);
    render_clear();
    ui_link_free(&link);
    ui_test_end();

    struct pos in = make_pos(4, 4);
    struct pos out = make_pos(400, 400);

    link_check_click_seq(test_loc_here(), false, in, in, true);
    link_check_click_seq(test_loc_here(), false, in, out, false);
    link_check_click_seq(test_loc_here(), false, out, in, false);
    link_check_click_seq(test_loc_here(), true, in, in, false);
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case link_tests[] = {
    test_case(link_create_and_click),
};
