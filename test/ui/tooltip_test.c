/* tooltip_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_tooltip_set_and_unset(void)
{
    ui_test_begin();

    expect(!ui_tooltip_active());
    expect_eq(ui_tooltip_str().len, 0);

    struct rect target = make_rect(10, 10, 40, 20);
    ui_tooltip_set(target, ui_str_c("first tooltip"));
    expect(ui_tooltip_active());
    struct str got = ui_tooltip_str();
    expect_eq(got.len, 13);
    expect_str_eq(got.str, "first tooltip");

    // Replacing with an owned ui_str must free the previous string cleanly.
    struct ui_str owned = ui_str_v(16);
    strbuf_set_cstr(ui_str_buf(&owned), "line1\nsecond_line");
    ui_tooltip_set(target, owned);
    expect(ui_tooltip_active());
    got = ui_tooltip_str();
    expect_eq(got.len, 17);
    expect_str_eq(got.str, "line1\nsecond_line");

    ui_tooltip_unset();
    expect(!ui_tooltip_active());
    expect_eq(ui_tooltip_str().len, 0);

    ui_tooltip_set(target, ui_str_c("before close"));
    expect(ui_tooltip_active());
    ui_tooltip_close();
    expect(!ui_tooltip_active());
    expect_eq(ui_tooltip_str().len, 0);

    ui_tooltip_init();
    expect(!ui_tooltip_active());

    ui_test_end();
}

static void t_tooltip_render(void)
{
    ui_test_begin();
    ui_tooltip_set_delay(0);

    struct rect target = make_rect(10, 10, 40, 20);
    ui_tooltip_set(target, ui_str_c("line1\nsecond_line"));

    // Outside target -> no-op.
    ev_inject_mouse(make_pos(200, 200), true);
    ui_tooltip_render();
    expect(ui_tooltip_active());
    expect(!ui_tooltip_visible());
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();

    // Inside target near right edge -> exercises left-flip path cleanly.
    struct rect area = engine_area();
    struct rect edge = make_rect(area.w - 30, 10, 30, 20);
    ui_tooltip_set(edge, ui_str_c("edge tooltip"));
    expect(ui_tooltip_active());
    expect_str_eq(ui_tooltip_str().str, "edge tooltip");
    ev_inject_mouse(make_pos(area.w - 10, 15), true);
    ui_tooltip_render();
    expect(ui_tooltip_visible());
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    ui_tooltip_unset();
    expect(!ui_tooltip_visible());
    ui_tooltip_render();
    expect(!ui_tooltip_visible());
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();

    ui_test_end();
}

static void t_tooltip_idle_delay(void)
{
    ui_test_begin();

    struct rect target = make_rect(10, 10, 80, 30);
    struct pos p0 = make_pos(20, 20);
    ui_tooltip_set_delay(40 * sys_msec);

    // Armed immediately, but not visible until mouse stays idle past delay.
    ev_inject_mouse(p0, true);
    ui_tooltip_set(target, ui_str_c("Delayed tip"));
    expect(ui_tooltip_active());
    (void) engine_test_take_wake();
    sys_ts before = sys_now();
    ui_tooltip_render();
    expect(!ui_tooltip_visible());
    expect_ge(engine_test_take_wake(), before + 35 * sys_msec);

    // Per-frame unset + re-arm of the same target & text preserves idle timer.
    sys_sleep_until(sys_now() + 50 * sys_msec);
    ui_tooltip_unset();
    expect(!ui_tooltip_visible());
    ui_tooltip_set(target, ui_str_c("Delayed tip"));
    ui_tooltip_render();
    expect(ui_tooltip_visible());
    render_clear();

    // Tiny micro-jitter (<= 4 DIPs) does not reset the idle timer or flicker the tooltip.
    ev_inject_mouse(make_pos(p0.x + 2, p0.y - 2), true);
    ui_tooltip_render();
    expect(ui_tooltip_visible());
    render_clear();

    // Moving cursor beyond the jitter deadzone (> 4 DIPs) resets the idle timer.
    ev_inject_mouse(make_pos(p0.x + 8, p0.y), true);
    ui_tooltip_render();
    expect(!ui_tooltip_visible());

    sys_sleep_until(sys_now() + 50 * sys_msec);
    ui_tooltip_render();
    expect(ui_tooltip_visible());
    render_clear();

    // Changing target rect resets idle timer.
    struct rect target2 = make_rect(10, 10, 90, 30);
    ui_tooltip_set(target2, ui_str_c("Delayed tip"));
    ui_tooltip_render();
    expect(!ui_tooltip_visible());

    sys_sleep_until(sys_now() + 50 * sys_msec);
    ui_tooltip_render();
    expect(ui_tooltip_visible());
    render_clear();

    // Changing tooltip text resets idle timer.
    ui_tooltip_set(target2, ui_str_c("Different tip"));
    ui_tooltip_render();
    expect(!ui_tooltip_visible());

    sys_sleep_until(sys_now() + 50 * sys_msec);
    ui_tooltip_render();
    expect(ui_tooltip_visible());
    render_clear();

    // Active mouse button press suppresses tooltip until released + idle.
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_tooltip_render();
    expect(!ui_tooltip_visible());
    ev_consume_all_buttons();
    ev_inject_clear();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    ev_consume_all_buttons();
    ui_tooltip_render();
    expect(!ui_tooltip_visible());
    ev_inject_clear();
    sys_sleep_until(sys_now() + 50 * sys_msec);
    ui_tooltip_render();
    expect(ui_tooltip_visible());
    render_clear();

    // Unset hides tooltip.
    ui_tooltip_unset();
    expect(!ui_tooltip_visible());
    ui_tooltip_render();
    expect(!ui_tooltip_visible());

    // ui_tooltip_init() restores default 1s delay.
    ui_tooltip_init();
    ui_tooltip_set(target, ui_str_c("Default delay"));
    ui_tooltip_render();
    expect(!ui_tooltip_visible());
    sys_sleep_until(sys_now() + 50 * sys_msec);
    ui_tooltip_render();
    expect(!ui_tooltip_visible());

    ui_test_end();
}

static void t_tooltip_consumed_input_and_edge_cases(void)
{
    ui_test_begin();

    // 1. Panel-consumed input resets tooltip idle timer via ev_had_activity().
    struct ui_panel *p = ui_panel_alloc_title(make_dim(220, 120), "tip_act");
    require_not_null(p);
    struct ui_button btn = ui_button(.text = "Act", .tooltip = "Panel tip");
    ui_layout_build(p) { ui_item(&btn); }
    ui_panel_render(p, make_rect(0, 0, 220, 120));
    render_clear();

    ui_tooltip_set_delay(40 * sys_msec);
    struct pos mid = ui_test_rect_mid(btn.w.r);
    ev_inject_mouse(mid, true);
    expect(!ev_had_activity());
    expect_eq(ui_panel_event(p), ui_panel_ev_nil);
    ui_panel_event_consume(p);
    ui_tooltip_render();
    expect(!ui_tooltip_visible());
    ev_inject_clear();

    sys_sleep_until(sys_now() + 50 * sys_msec);
    expect_eq(ui_panel_event(p), ui_panel_ev_nil);
    ui_panel_event_consume(p);
    ui_tooltip_render();
    expect(ui_tooltip_visible());
    render_clear();
    ev_inject_clear();

    // Scroll inside panel is consumed by ui_panel_event_consume, yet must reset tooltip idle.
    ev_inject_scroll(0.0, -1.0);
    expect(ev_had_activity());
    expect_eq(ui_panel_event(p), ui_panel_ev_nil);
    ui_panel_event_consume(p);
    expect_null(ev_next_scroll(nullptr));
    ui_tooltip_render();
    expect(!ui_tooltip_visible());
    ev_inject_clear();
    expect(!ev_had_activity());

    // Wait past delay again -> visible; then hide panel in same frame before render -> hidden.
    sys_sleep_until(sys_now() + 50 * sys_msec);
    expect_eq(ui_panel_event(p), ui_panel_ev_nil);
    ui_panel_hide(p);
    expect(!ui_tooltip_active());
    ui_tooltip_render();
    expect(!ui_tooltip_visible());

    ui_panel_free(p);

    // 2. Huge delay (UINT64_MAX) does not wrap; first frame skips cursor slop check cleanly.
    ui_tooltip_init();
    ui_tooltip_set_delay(UINT64_MAX);
    struct rect far_r = make_rect(1000, 500, 100, 40);
    ev_inject_mouse(make_pos(1050, 520), true);
    ui_tooltip_set(far_r, ui_str_c("Max delay"));
    (void) engine_test_take_wake();
    ui_tooltip_render();
    expect(!ui_tooltip_visible());
    expect_eq(engine_test_take_wake(), UINT64_MAX);

    // First frame after reset with delay=0 shows immediately even far from (0, 0).
    ui_tooltip_init();
    ui_tooltip_set_delay(0);
    ui_tooltip_set(far_r, ui_str_c("Immediate"));
    ui_tooltip_render();
    expect(ui_tooltip_visible());
    render_clear();

    ui_test_end();
}


static void t_tooltip_owned_and_lifecycle(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(220, 120), "tip");
    require_not_null(p);

    struct ui_button btn = ui_button(.text = "Hover");
    struct ui_str dyn_tip = ui_str_v(32);
    strbuf_set_cstr(ui_str_buf(&dyn_tip), "dynamic tip");
    ui_widget_set_tooltip(&btn, dyn_tip);

    ui_layout_build(p) {
        ui_item(&btn);
    }
    ui_panel_render(p, make_rect(0, 0, 220, 120));
    render_clear();

    // Hover publishes an owned copy; mutating the widget's tooltip buffer does not dangle.
    struct pos mid = make_pos(btn.w.x + 4, btn.w.y + 4);
    ev_inject_mouse(mid, true);
    expect_eq(ui_panel_event(p), ui_panel_ev_nil);
    expect(ui_tooltip_active());
    expect_str_eq(ui_tooltip_str().str, "dynamic tip");

    strbuf_set_cstr(ui_str_buf(&btn.w.tooltip), "mutated much longer string to force realloc");
    expect(ui_tooltip_active());
    expect_str_eq(ui_tooltip_str().str, "dynamic tip");

    // Panel hide clears active tooltip.
    ui_panel_hide(p);
    expect(!ui_tooltip_active());

    // Re-show and hover, then overlay push clears tooltip.
    ui_panel_show(p);
    expect_eq(ui_panel_event(p), ui_panel_ev_nil);
    expect(ui_tooltip_active());

    struct ui_dialog *dlg = ui_dialog_alloc_alert("Info", "Overlay clears tooltip");
    ui_dialog_open(dlg);
    expect(!ui_tooltip_active());
    ui_dialog_free(dlg);

    // Hover again, then widget free clears tooltip.
    expect_eq(ui_panel_event(p), ui_panel_ev_nil);
    expect(ui_tooltip_active());
    ui_panel_free(p);
    expect(!ui_tooltip_active());

    ui_test_end();
}

static void t_tooltip_cmd_shortcut(void)
{
    ui_test_begin();

    struct rect target = make_rect(10, 10, 40, 20);

    // Unknown or nil cmd shows base text and unsets empty tooltip.
    ui_tooltip_set_cmd(target, ui_str_c("Save"), 999);
    expect(ui_tooltip_active());
    expect_str_eq(ui_tooltip_str().str, "Save");

    ui_tooltip_set_cmd(target, ui_str_c(""), 999);
    expect(!ui_tooltip_active());
    expect_eq(ui_tooltip_str().len, 0U);

    // Registered command appends " (<shortcut>)" or shows "<shortcut>".
    ui_cmd_t save_cmd = ui_cmd(
            .name = str_lit("test.save"), .shortcut = make_ui_shortcut('s', ev_mods_ctrl));
    ui_cmd_t help_cmd = ui_cmd(
            .name = str_lit("test.help"), .shortcut = make_ui_shortcut('?', ev_mods_nil));

    ui_tooltip_set_cmd(target, ui_str_c("Save"), save_cmd);
    expect(ui_tooltip_active());
    expect_str_eq(ui_tooltip_str().str, "Save (Ctrl+S)");

    ui_tooltip_set_cmd(target, ui_str_c(""), help_cmd);
    expect(ui_tooltip_active());
    expect_str_eq(ui_tooltip_str().str, "?");

    // Hovering layout widgets with .cmd resolves shortcut automatically.
    struct ui_panel *p = ui_panel_alloc_title(make_dim(260, 140), "cmd_tip");
    require_not_null(p);

    struct ui_button b_tip = ui_button(.text = "Save", .tooltip = "Save project", .cmd = save_cmd);
    struct ui_button b_only = ui_button(.text = "Help", .cmd = help_cmd);
    struct ui_button b_nil = ui_button(.text = "None", .cmd = 999);
    ui_layout_build(p) {
        ui_row(.gap = 4) {
            ui_item(&b_tip);
            ui_item(&b_only);
            ui_item(&b_nil);
        }
    }
    ui_panel_render(p, make_rect(0, 0, 260, 140));
    render_clear();

    ev_inject_mouse(ui_test_rect_mid(b_tip.w.r), true);
    expect_eq(ui_panel_event(p), ui_panel_ev_nil);
    expect(ui_tooltip_active());
    expect_str_eq(ui_tooltip_str().str, "Save project (Ctrl+S)");
    ui_tooltip_render();
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    ev_inject_mouse(ui_test_rect_mid(b_only.w.r), true);
    expect_eq(ui_panel_event(p), ui_panel_ev_nil);
    expect(ui_tooltip_active());
    expect_str_eq(ui_tooltip_str().str, "?");

    ev_inject_mouse(ui_test_rect_mid(b_nil.w.r), true);
    expect_eq(ui_panel_event(p), ui_panel_ev_nil);
    expect(!ui_tooltip_active());

    ui_panel_free(p);

    // Remapping and unbinding updates tooltip formatting dynamically.
    expect(ui_cmd_bind(save_cmd, make_ui_shortcut(ev_key_f5, ev_mods_nil)));
    ui_tooltip_set_cmd(target, ui_str_c("Save"), save_cmd);
    expect_str_eq(ui_tooltip_str().str, "Save (F5)");

    expect(ui_cmd_unbind(save_cmd));
    ui_tooltip_set_cmd(target, ui_str_c("Save"), save_cmd);
    expect_str_eq(ui_tooltip_str().str, "Save");

    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case tooltip_tests[] = {
    test_case(tooltip_set_and_unset),
    test_case(tooltip_render),
    test_case(tooltip_idle_delay),
    test_case(tooltip_consumed_input_and_edge_cases),
    test_case(tooltip_owned_and_lifecycle),
    test_case(tooltip_cmd_shortcut),
};
