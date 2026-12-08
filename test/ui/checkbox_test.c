/* checkbox_test.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void checkbox_check_click(
        struct test_loc loc,
        bool init_checked,
        bool disabled,
        struct pos down_pos,
        struct pos up_pos,
        uint8_t button,
        bool exp_fire,
        bool exp_checked)
{
    test_scope_push(loc, "init=%d disabled=%d down=(%ld,%ld) up=(%ld,%ld) btn=%u",
                    init_checked, disabled,
                    down_pos.x, down_pos.y, up_pos.x, up_pos.y, button);
    ui_test_begin();

    struct ui_checkbox cb = ui_checkbox(.text = "Cast shadows", .checked = init_checked);
    cb.w.r = make_rect(10, 10, cb.w.size.w, cb.w.size.h);
    ui_widget_disabled(&cb, disabled);

    ev_inject_mouse(down_pos, true);
    ev_inject_button(button, ev_state_down, ev_mods_nil);
    expect(!ui_checkbox_event(&cb));
    ev_inject_reset();

    ev_inject_mouse(up_pos, true);
    ev_inject_button(button, ev_state_up, ev_mods_nil);
    expect_eq(ui_checkbox_event(&cb), exp_fire);
    expect_eq(ui_checkbox_checked(&cb), exp_checked);
    expect(!ui_capture_any());
    expect(!cb.w.pressed);

    ui_checkbox_free(&cb);
    ui_test_end();
    test_scope_pop();
}

static void checkbox_check_key(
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

    struct ui_panel *p = ui_panel_alloc_title(make_dim(180, 80), "p");
    require_not_null(p);

    struct ui_checkbox cb = ui_checkbox(.text = "Enable", .checked = false);
    ui_layout_build(p) { ui_item(&cb); }
    ui_panel_render(p, make_rect(0, 0, 180, 80));
    render_clear();

    if (focused) ui_focus_acquire(p, &cb.w);
    if (disabled) ui_widget_disable(&cb.w);
    if (!visible) ui_widget_hide(&cb.w);

    ev_inject_key(key, state, ev_mods_nil);
    expect_eq(ui_checkbox_event(&cb), exp_fire);
    expect_eq(ui_checkbox_checked(&cb), exp_fire);
    if (exp_consumed) expect_null(ev_next_key(nullptr));
    else expect_not_null(ev_next_key(nullptr));

    ui_panel_free(p);
    ui_test_end();
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_checkbox_create_and_render(void)
{
    ui_test_begin();

    struct ui_checkbox def = ui_checkbox(.text = "Snap", .id = "snap", .tooltip = "Toggle snap");
    expect(!ui_checkbox_checked(&def));
    expect(def.w.tabbable);
    expect_str_eq(def.w.id, "snap");
    expect_str_eq(ui_str_str(&def.w.tooltip).str, "Toggle snap");
    expect_eq(def.w.size.h, ui_st.metric.row_h);
    expect_gt(def.w.size.w, ui_st.metric.check_box);

    struct ui_checkbox box_only = ui_checkbox(.checked = true);
    expect(ui_checkbox_checked(&box_only));
    expect_eq(box_only.w.size.w, ui_st.metric.check_box);
    expect_eq(box_only.w.size.h, ui_st.metric.row_h);

    ui_checkbox_set_checked(&def, true);
    expect(ui_checkbox_checked(&def));
    def.w.r = make_rect(10, 10, def.w.size.w, def.w.size.h);
    ui_checkbox_render(&def);
    ui_widget_disable(&def);
    ui_checkbox_render(&def);
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    ui_checkbox_free(&box_only);
    ui_checkbox_free(&def);
    ui_test_end();
}

static void t_checkbox_pointer_capture(void)
{
    struct pos in = make_pos(16, 20);
    struct pos out = make_pos(300, 300);

    checkbox_check_click(test_loc_here(), false, false, in, in, ev_button_left, true, true);
    checkbox_check_click(test_loc_here(), true, false, in, in, ev_button_left, true, false);
    checkbox_check_click(test_loc_here(), false, false, in, out, ev_button_left, false, false);
    checkbox_check_click(test_loc_here(), false, false, out, in, ev_button_left, false, false);
    checkbox_check_click(test_loc_here(), false, false, in, in, ev_button_right, false, false);
    checkbox_check_click(test_loc_here(), false, true, in, in, ev_button_left, false, false);

    ui_test_begin();
    struct ui_checkbox cb = ui_checkbox(.text = "Snap");
    cb.w.r = make_rect(10, 10, cb.w.size.w, cb.w.size.h);
    ev_inject_mouse(in, true);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect(!ui_checkbox_event(&cb));
    expect(!ui_checkbox_checked(&cb));
    expect_not_null(ev_next_button(nullptr));
    ui_checkbox_free(&cb);
    ui_test_end();
}

static void t_checkbox_keyboard_toggle(void)
{
    checkbox_check_key(test_loc_here(), true, false, true, ev_key_space, ev_state_down, true, true);
    checkbox_check_key(test_loc_here(), true, false, true, ev_key_return, ev_state_down, true, true);
    checkbox_check_key(test_loc_here(), true, false, true, ev_key_space, ev_state_up, false, false);
    checkbox_check_key(test_loc_here(), true, false, true, 'x', ev_state_down, false, false);
    checkbox_check_key(test_loc_here(), false, false, true, ev_key_space, ev_state_down, false, false);
    checkbox_check_key(test_loc_here(), true, true, true, ev_key_space, ev_state_down, false, false);
    checkbox_check_key(test_loc_here(), true, false, false, ev_key_return, ev_state_down, false, false);
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case checkbox_tests[] = {
    test_case(checkbox_create_and_render),
    test_case(checkbox_pointer_capture),
    test_case(checkbox_keyboard_toggle),
};
