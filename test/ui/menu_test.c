/* menu_test.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void menu_build_sample(const void *owner, struct pos pos, bool checked, bool radio)
{
    ui_context_menu_begin(owner, pos);
    ui_menu_item(10, .text = "Cut", .icon = icon_copy,
                 .shortcut = make_ui_shortcut('x', ev_mods_ctrl));
    ui_menu_sep();
    ui_menu_item(11, .text = "Locked", .disabled = true);
    ui_menu_item(12, .text = "Grid", .checked = checked, .radio = radio,
                 .shortcut_text = "G");
    if (ui_menu_sub_begin("Arrange", icon_layers)) {
        ui_menu_item(20, .text = "Bring Forward");
        ui_menu_item(21, .text = "Disabled Sub", .disabled = true);
        ui_menu_item(22, .text = "Send Backward");
        ui_menu_sub_end();
    }
    ui_menu_sep();
    ui_menu_item(13, .text = "Delete", .icon = icon_trash, .danger = true,
                 .shortcut = make_ui_shortcut(ev_key_delete, ev_mods_nil));
    ui_context_menu_open();
}

static struct pos menu_row_center(struct rect pane, size_t row_ix, size_t seps_before)
{
    unit y = pane.y + ui_st.menu.pad.h
        + (unit) row_ix * ui_st.menu.row_h
        + (unit) seps_before * ui_st.menu.sep_h
        + ui_st.menu.row_h / 2;
    return make_pos(pane.x + pane.w / 2, y);
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_menu_open_click_poll_and_dismiss(void)
{
    ui_test_begin();

    int owner_a = 1;
    int owner_b = 2;

    menu_build_sample(&owner_a, make_pos(40, 40), true, false);
    expect(ui_menu_is_open(&owner_a));
    expect(!ui_menu_is_open(&owner_b));
    expect(ui_overlay_active());

    struct rect r0 = ui_menu_rect(0);
    expect_gt(r0.w, 0);
    expect_gt(r0.h, 0);
    expect(rect_is_nil(ui_menu_rect(1)));

    // Render balanced across all states (normal, checked, disabled, submenu, danger).
    ui_overlay_render();
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    // Clicking disabled item (row 1 after 1 sep) consumes click and keeps menu open.
    struct pos dis_pos = menu_row_center(r0, 1, 1);
    ev_inject_mouse(dis_pos, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(ui_menu_is_open(&owner_a));
    expect_null(ev_next_button(nullptr));
    expect_eq(ui_context_menu_poll(&owner_a), 0);

    // Clicking danger item (row 4 after 2 seps) activates id 13 and closes menu.
    struct pos del_pos = menu_row_center(r0, 4, 2);
    ev_inject_mouse(del_pos, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_menu_is_open(nullptr));
    expect_eq(ui_context_menu_poll(&owner_b), 0);
    expect_eq(ui_context_menu_poll(&owner_a), 13);
    expect_eq(ui_context_menu_poll(&owner_a), 0);

    // Outside click dismisses without producing a result.
    menu_build_sample(&owner_a, make_pos(40, 40), true, true);
    expect(ui_menu_is_open(&owner_a));
    ev_inject_mouse(make_pos(10, 10), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_menu_is_open(nullptr));
    expect_eq(ui_context_menu_poll(&owner_a), 0);

    // Escape dismisses without producing a result.
    menu_build_sample(&owner_a, make_pos(40, 40), false, true);
    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_menu_is_open(nullptr));
    expect_eq(ui_context_menu_poll(&owner_a), 0);

    ui_test_end();
}

static void t_menu_keyboard_navigation_and_submenus(void)
{
    ui_test_begin();

    int owner = 1;
    menu_build_sample(&owner, make_pos(40, 40), true, false);
    expect(ui_menu_is_open(&owner));

    // Down from unselected -> row 0 (Cut, id 10).
    // Down again -> skips sep and disabled row 1 -> row 2 (Grid, id 12).
    // Down again -> row 3 (Arrange submenu).
    for (int i = 0; i < 3; ++i) {
        ev_inject_key(ev_key_down, ev_state_down, ev_mods_nil);
        ui_overlay_event();
        expect_null(ev_next_key(nullptr));
    }
    expect(rect_is_nil(ui_menu_rect(1)));

    // Right opens Arrange submenu and highlights first item (20).
    ev_inject_key(ev_key_right, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    struct rect sub = ui_menu_rect(1);
    expect_gt(sub.w, 0);
    expect_ge(sub.x, ui_menu_rect(0).x + ui_menu_rect(0).w);

    ui_overlay_render();
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    // Down in submenu skips Disabled Sub (21) -> selects Send Backward (22).
    ev_inject_key(ev_key_down, ev_state_down, ev_mods_nil);
    ui_overlay_event();

    // Left closes submenu, keeping root open.
    ev_inject_key(ev_key_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(ui_menu_is_open(&owner));
    expect(rect_is_nil(ui_menu_rect(1)));

    // Return on Arrange re-opens submenu; Up wraps from first (20) to last (22); Return activates 22.
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect_gt(ui_menu_rect(1).w, 0);

    ev_inject_key(ev_key_up, ev_state_down, ev_mods_nil);
    ui_overlay_event();

    ev_inject_key(ev_key_space, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_menu_is_open(nullptr));
    expect_eq(ui_context_menu_poll(&owner), 22);

    ui_test_end();
}

static void t_menu_depth_cap_hover_and_clamping(void)
{
    ui_test_begin();

    int owner = 1;
    // Open near right edge of 1920x1080 so submenu flips to the left.
    ui_context_menu_begin(&owner, make_pos(1880, 40));
    ui_menu_item(1, .text = "Top");
    expect(ui_menu_sub_begin("L1", icon_nil));
    expect(ui_menu_sub_begin("L2", icon_nil));
    expect(ui_menu_sub_begin("L3", icon_nil));
    expect(!ui_menu_sub_begin("L4_over", icon_nil));
    ui_menu_item(42, .text = "Deep Leaf");
    ui_menu_sub_end();
    ui_menu_sub_end();
    ui_menu_sub_end();
    ui_context_menu_open();

    struct rect r0 = ui_menu_rect(0);
    expect_le(r0.x + r0.w, engine_area().w);

    // Hover L1 row -> opens L1 submenu to the LEFT of r0.
    struct pos l1_pos = menu_row_center(r0, 1, 0);
    ev_inject_mouse(l1_pos, true);
    ui_overlay_event();
    struct rect r1 = ui_menu_rect(1);
    expect_gt(r1.w, 0);
    expect_le(r1.x + r1.w, r0.x);

    // Hover L2 and L3 -> opens up to depth 4 (indices 0..3).
    ev_inject_mouse(menu_row_center(r1, 0, 0), true);
    ui_overlay_event();
    struct rect r2 = ui_menu_rect(2);
    expect_gt(r2.w, 0);

    ev_inject_mouse(menu_row_center(r2, 0, 0), true);
    ui_overlay_event();
    struct rect r3 = ui_menu_rect(3);
    expect_gt(r3.w, 0);

    // Click Deep Leaf in depth 3.
    ev_inject_mouse(menu_row_center(r3, 0, 0), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_menu_is_open(nullptr));
    expect_eq(ui_context_menu_poll(&owner), 42);

    ui_test_end();
}

static void t_menu_submenu_right_middle_click(void)
{
    ui_test_begin();

    int owner = 1;
    menu_build_sample(&owner, make_pos(40, 40), true, false);
    expect(ui_menu_is_open(&owner));

    // Hover Arrange (row 3 after 1 sep) to open submenu pane 1.
    struct rect r0 = ui_menu_rect(0);
    ev_inject_mouse(menu_row_center(r0, 3, 1), true);
    ui_overlay_event();

    struct rect r1 = ui_menu_rect(1);
    expect_gt(r1.w, 0);
    expect_gt(r1.h, 0);

    // Right and middle clicks inside submenu pane 1 are swallowed without dismissing menu.
    struct pos sub_pt = menu_row_center(r1, 0, 0);
    ev_inject_mouse(sub_pt, true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(ui_menu_is_open(&owner));
    expect(!rect_is_nil(ui_menu_rect(1)));
    expect_null(ev_next_button(nullptr));

    ev_inject_button(ev_button_middle, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(ui_menu_is_open(&owner));
    expect(!rect_is_nil(ui_menu_rect(1)));
    expect_null(ev_next_button(nullptr));

    // Clicking outside both panes dismisses the menu.
    ev_inject_mouse(make_pos(5, 5), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_menu_is_open(nullptr));

    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case menu_tests[] = {
    test_case(menu_open_click_poll_and_dismiss),
    test_case(menu_keyboard_navigation_and_submenus),
    test_case(menu_depth_cap_hover_and_clamping),
    test_case(menu_submenu_right_middle_click),
};
