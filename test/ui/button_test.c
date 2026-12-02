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

    ev_inject_mouse(click_pos, true);
    ev_inject_button(button, state, ev_mods_nil);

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

static void t_button_create(void)
{
    ui_test_begin();

    struct ui_button base = ui_button_new(ui_str_c("ok"));
    struct dim exp_base = font_measure(ui_st.button.base.idle.font, str_lit("ok"));
    exp_base.w += ui_st.button.base.margin.w * 2;
    exp_base.h += ui_st.button.base.margin.h * 2;
    expect_eq(base.w.w, exp_base.w);
    expect_eq(base.w.h, exp_base.h);
    expect(!base.w.disabled);

    struct ui_button line = ui_button_new_s(&ui_st.button.line, ui_str_v(6));
    struct font_metrics lm = font_metrics(ui_st.button.line.idle.font);
    struct dim exp_line = make_dim(
            (6 * lm.mono_w) + (ui_st.button.line.margin.w * 2),
            lm.line_h + (ui_st.button.line.margin.h * 2));
    expect_eq(line.w.w, exp_line.w);
    expect_eq(line.w.h, exp_line.h);
    expect_eq(line.s.align, ui_st.button.line.align);

    ui_button_free(&line);
    ui_button_free(&base);
    ui_test_end();
}

static void t_button_click(void)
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

    ev_inject_key(key, state, ev_mods_nil);
    expect_eq(ui_button_event(&btn), exp_fire);
    if (exp_consumed) expect_null(ev_next_key(nullptr));
    else expect_not_null(ev_next_key(nullptr));

    // Hidden button also ignores mouse clicks.
    if (!visible) {
        ev_inject_reset();
        ev_inject_mouse(make_pos(btn.w.x + 2, btn.w.y + 2), true);
        ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
        expect(!ui_button_event(&btn));
        expect_not_null(ev_next_button(nullptr));
    }

    ui_button_free(&btn);
    ui_panel_free(p);
    ui_test_end();
    test_scope_pop();
}

static void t_button_keyboard_activation(void)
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

static void t_button_proportional(void)
{
    ui_test_begin();

    struct font_spec font = ui_st.button.base.idle.font;
    struct ui_button narrow = ui_button_new(ui_str_c("iiii"));
    struct ui_button wide = ui_button_new(ui_str_c("WWWW"));
    unit pad_w = ui_st.button.base.margin.w * 2;
    expect_eq(narrow.w.w, font_measure(font, str_lit("iiii")).w + pad_w);
    expect_eq(wide.w.w, font_measure(font, str_lit("WWWW")).w + pad_w);
    expect_lt(narrow.w.w, wide.w.w);

    // Alignment on wider fixed-width button renders cleanly with balanced layers.
    ui_widget_set_dim(&narrow, make_dim(120, narrow.w.size.h));
    enum ui_align aligns[] = { ui_align_left, ui_align_center, ui_align_right };
    for (size_t i = 0; i < array_len(aligns); ++i) {
        narrow.s.align = aligns[i];
        struct ui_layout layout = ui_test_layout();
        ui_button_render(&narrow, &layout);
        expect_eq(render_layer_push(1), 0);
        render_layer_pop();
        render_clear();
    }

    ui_button_free(&wide);
    ui_button_free(&narrow);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case button_tests[] = {
    test_case(button_create),
    test_case(button_click),
    test_case(button_keyboard_activation),
    test_case(button_proportional),
};
