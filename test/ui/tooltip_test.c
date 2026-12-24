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

static void t_tooltip_word_wrap(void)
{
    ui_test_begin();
    ui_tooltip_set_delay(0);

    const struct ui_tooltip_style *st = &ui_st.tooltip;
    struct rect target = make_rect(20, 20, 60, 24);
    ev_inject_mouse(ui_test_rect_mid(target), true);

    // 1. Short single-line tooltip preserves exact width and height.
    struct str short_txt = str_lit("Short tip");
    struct dim short_dim = font_measure(st->font, short_txt);
    expect_le(short_dim.w, ui_tooltip_max_w);
    ui_tooltip_set(target, ui_str_s(short_txt));
    ui_tooltip_render();
    expect(ui_tooltip_visible());
    expect_str_eq(ui_tooltip_wrapped_str().str, "Short tip");
    struct rect short_box = ui_tooltip_rect();
    expect_eq(short_box.w, short_dim.w + st->pad.w * 2);
    expect_eq(short_box.h, short_dim.h + st->pad.h * 2);
    render_clear();

    // 2. Explicit newlines are preserved verbatim when each line <= ui_tooltip_max_w.
    struct str nl_txt = str_lit("First line\n\nSecond line");
    struct dim nl_dim = font_measure(st->font, nl_txt);
    ui_tooltip_set(target, ui_str_s(nl_txt));
    ui_tooltip_render();
    expect(ui_tooltip_visible());
    expect_str_eq(ui_tooltip_wrapped_str().str, "First line\n\nSecond line");
    struct rect nl_box = ui_tooltip_rect();
    expect_eq(nl_box.w, nl_dim.w + st->pad.w * 2);
    expect_eq(nl_box.h, nl_dim.h + st->pad.h * 2);
    render_clear();

    // 3. Long line word-wraps at whitespace boundaries so every line fits <= ui_tooltip_max_w.
    const char *long_msg =
        "Snaps grid intersections and wall endpoints cleanly across zoom levels "
        "without distorting underlying map coordinates.";
    expect_gt(font_measure(st->font, make_str_cstr(long_msg)).w, ui_tooltip_max_w);
    ui_tooltip_set(target, ui_str_c(long_msg));
    ui_tooltip_render();
    expect(ui_tooltip_visible());

    struct str wrapped = ui_tooltip_wrapped_str();
    expect_gt(wrapped.len, 0U);
    expect(str_has_char(wrapped, '\n'));
    struct str it = wrapped;
    struct str line = {0};
    size_t line_count = 0;
    while (str_next_line(&it, &line)) {
        expect_le(font_measure(st->font, line).w, ui_tooltip_max_w);
        line_count++;
    }
    expect_ge(line_count, 2U);
    struct rect wrap_box = ui_tooltip_rect();
    expect_le(wrap_box.w, ui_tooltip_max_w + st->pad.w * 2);
    expect_gt(wrap_box.h, short_box.h);
    render_clear();

    // 4. UTF-8 multi-byte text wraps cleanly without splitting codepoints.
    const char *utf8_msg =
        "R\xc3\xa9sum\xc3\xa9 caf\xc3\xa9 na\xc3\xafve \xe2\x80\x94 "
        "multi-line tooltip wrapping test with accented glyphs and spaces.";
    ui_tooltip_set(target, ui_str_c(utf8_msg));
    ui_tooltip_render();
    expect(ui_tooltip_visible());
    wrapped = ui_tooltip_wrapped_str();
    it = wrapped;
    while (str_next_line(&it, &line))
        expect_le(font_measure(st->font, line).w, ui_tooltip_max_w);
    render_clear();

    // 5. Unbreakable long word stays intact and never loops infinitely.
    const char *unbreakable =
        "SupercalifragilisticexpialidociousSupercalifragilisticexpialidocious";
    struct dim word_dim = font_measure(st->font, make_str_cstr(unbreakable));
    expect_gt(word_dim.w, ui_tooltip_max_w);
    ui_tooltip_set(target, ui_str_c(unbreakable));
    ui_tooltip_render();
    expect(ui_tooltip_visible());
    expect_str_eq(ui_tooltip_wrapped_str().str, unbreakable);
    expect_eq(ui_tooltip_rect().w, word_dim.w + st->pad.w * 2);
    render_clear();

    ui_tooltip_unset();
    ui_test_end();
}

static void t_tooltip_help_delay_and_widget(void)
{
    ui_test_begin();

    // 1. Standalone ui_help widget: intrinsic size, flags, hover tint, and teardown.
    struct ui_help standalone = ui_help_new((struct ui_help_opts) {
        .text = "Standalone help",
        .id = "help_standalone",
    });
    expect_eq(standalone.w.size.w, 16);
    expect_eq(standalone.w.size.h, 16);
    expect(!standalone.w.tabbable);
    expect(standalone.w.help_tooltip);
    expect_str_eq(ui_str_str(&standalone.w.tooltip).str, "Standalone help");
    ui_test_check_measure(test_loc_here(), &standalone.w);

    standalone.w.r = make_rect(10, 10, 16, 16);
    ev_inject_mouse(make_pos(200, 200), true);
    ui_help_render(&standalone);
    ev_inject_mouse(make_pos(18, 18), true);
    ui_help_render(&standalone);
    ui_widget_disable(&standalone);
    ui_help_render(&standalone);
    ui_test_check_render_flush(test_loc_here());
    ui_help_free(&standalone);

    // 2. ui_help() and ui_field(..., .help = ...) inside a form layout.
    struct ui_panel *p = ui_panel_alloc_title(make_dim(300, 220), "help_panel");
    require_not_null(p);

    struct ui_slider sl_auto = ui_slider(.value = 50.0, .min = 0.0, .max = 100.0, .id = "sl_auto");
    struct ui_slider sl_fixed = ui_slider(.value = 5.0, .min = 0.0, .max = 10.0, .id = "sl_fixed");
    struct ui_button std_btn = ui_button(.text = "Std", .tooltip = "Standard tooltip");

    ui_node sl_auto_node = ui_node_nil;
    ui_node sl_fixed_node = ui_node_nil;

    ui_layout_build(p) {
        ui_col(.gap = ui_gap_sm, .w = ui_grow(1)) {
            ui_form(80) {
                sl_auto_node = ui_field("Opacity", &sl_auto,
                        .help = "Line 1\nLine 2 with extra words to wrap nicely across multiple lines inside the field help tooltip.");
                sl_fixed_node = ui_field("Snap", &sl_fixed, .w = ui_px(60),
                        .help = "Snap interval");
            }
            ui_row(.gap = ui_gap_sm, .align = ui_align_center) {
                ui_item(&std_btn);
                ui_help("Standalone DSL help", .id = "dsl_help");
            }
        }
    }

    ui_panel_render(p, make_rect(0, 0, 300, 220));
    render_clear();

    // ui_field returns the element node, not the row wrapper.
    expect_eq(sl_auto_node, sl_auto.w.node);
    expect_eq(sl_fixed_node, sl_fixed.w.node);

    // Help icon sits immediately right of the control inside the row.
    ui_node auto_row = p->layout.nodes.v[sl_auto.w.node].tree.parent;
    expect_eq(p->layout.nodes.v[auto_row].kind, ui_node_row);
    ui_node auto_help_node = p->layout.nodes.v[sl_auto.w.node].tree.next;
    expect_ne(auto_help_node, ui_node_nil);
    expect(p->layout.nodes.v[auto_help_node].owned);
    struct ui_widget *auto_help = p->layout.nodes.v[auto_help_node].ref.widget;
    expect(auto_help->help_tooltip);
    expect(!auto_help->tabbable);
    expect_eq(auto_help->w, 16);
    expect_eq(auto_help->h, 16);
    expect_eq(auto_help->x, sl_auto.w.x + sl_auto.w.w + ui_gap_xs);

    ui_node fixed_help_node = p->layout.nodes.v[sl_fixed.w.node].tree.next;
    struct ui_widget *fixed_help = p->layout.nodes.v[fixed_help_node].ref.widget;
    expect_eq(sl_fixed.w.w, 60);
    expect_eq(fixed_help->x, sl_fixed.w.x + 60 + ui_gap_xs);

    struct ui_widget *dsl_help = ui_layout_find_id(&p->layout, str_lit("dsl_help"));
    require_not_null(dsl_help);
    expect_eq(dsl_help->w, 16);
    expect_eq(dsl_help->h, 16);

    // Focus cycling skips ui_help widgets (tabbable == false).
    struct ui_widget *foc = nullptr;
    expect(ui_layout_focus_cycle(&p->layout, &sl_auto.w, false, &foc));
    expect_eq(foc, &sl_fixed.w);
    expect(ui_layout_focus_cycle(&p->layout, &std_btn.w, false, &foc));
    expect_eq(foc, &sl_auto.w);

    // 3. Help tooltip pops up at 150ms while standard tooltip still waits 1000ms.
    ev_inject_mouse(ui_test_rect_mid(auto_help->r), true);
    expect_eq(ui_panel_event(p), ui_panel_ev_nil);
    expect(ui_tooltip_active());
    ui_tooltip_render();
    expect(!ui_tooltip_visible());

    sys_sleep_until(sys_now() + 100 * sys_msec);
    expect_eq(ui_panel_event(p), ui_panel_ev_nil);
    ui_tooltip_render();
    expect(!ui_tooltip_visible());

    sys_sleep_until(sys_now() + 60 * sys_msec);
    expect_eq(ui_panel_event(p), ui_panel_ev_nil);
    ui_tooltip_render();
    expect(ui_tooltip_visible());
    expect_le(ui_tooltip_rect().w, ui_tooltip_max_w + ui_st.tooltip.pad.w * 2);
    expect(str_has_char(ui_tooltip_wrapped_str(), '\n'));
    render_clear();

    // Standard button tooltip does not appear at 200ms, only after 1000ms.
    ev_inject_mouse(ui_test_rect_mid(std_btn.w.r), true);
    expect_eq(ui_panel_event(p), ui_panel_ev_nil);
    expect(ui_tooltip_active());
    ui_tooltip_render();
    expect(!ui_tooltip_visible());

    sys_sleep_until(sys_now() + 200 * sys_msec);
    expect_eq(ui_panel_event(p), ui_panel_ev_nil);
    ui_tooltip_render();
    expect(!ui_tooltip_visible());

    sys_sleep_until(sys_now() + 850 * sys_msec);
    expect_eq(ui_panel_event(p), ui_panel_ev_nil);
    ui_tooltip_render();
    expect(ui_tooltip_visible());
    render_clear();

    // ui_tooltip_set_delay(0) override applies to help tooltips as well.
    ui_tooltip_set_delay(0);
    ev_inject_mouse(ui_test_rect_mid(dsl_help->r), true);
    expect_eq(ui_panel_event(p), ui_panel_ev_nil);
    ui_tooltip_render();
    expect(ui_tooltip_visible());
    expect_str_eq(ui_tooltip_str().str, "Standalone DSL help");
    render_clear();

    ui_panel_free(p);
    ui_test_check_teardown(test_loc_here());
    ui_test_end();
}

static void t_tooltip_form_help_col_and_col_span(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(320, 220), "help_col_panel");
    require_not_null(p);

    struct ui_slider sl_with = ui_slider(.value = 25.0, .min = 0.0, .max = 100.0, .id = "sl_with");
    struct ui_slider sl_no = ui_slider(.value = 50.0, .min = 0.0, .max = 100.0, .id = "sl_no");
    struct ui_slider sl_span = ui_slider(.value = 75.0, .min = 0.0, .max = 100.0, .id = "sl_span");
    struct ui_slider sl_plain = ui_slider(.value = 10.0, .min = 0.0, .max = 100.0, .id = "sl_plain");

    ui_layout_build(p) {
        ui_col(.gap = ui_gap_sm, .w = ui_grow(1)) {
            ui_form(80, .help_col = true) {
                ui_field("With", &sl_with, .help = "Has help icon");
                ui_field("Without", &sl_no);
                ui_field("Span", &sl_span, .col_span = 2, .help = "Spans both columns");
            }
            ui_form(80) {
                ui_field("Plain", &sl_plain);
            }
        }
    }

    ui_panel_render(p, make_rect(0, 0, 320, 220));
    render_clear();

    // Mixed help_col form aligns control right edges cleanly across rows with and without .help.
    expect_eq(sl_with.w.x, sl_no.w.x);
    expect_eq(sl_with.w.x + sl_with.w.w, sl_no.w.x + sl_no.w.w);

    ui_node no_row = p->layout.nodes.v[sl_no.w.node].tree.parent;
    expect_eq(p->layout.nodes.v[no_row].kind, ui_node_row);
    ui_node pad_node = p->layout.nodes.v[sl_no.w.node].tree.next;
    expect_ne(pad_node, ui_node_nil);
    expect_eq(p->layout.nodes.v[pad_node].kind, ui_node_row);
    expect_eq(p->layout.nodes.v[pad_node].out.rect.w, ui_help_box_px);
    expect_eq(p->layout.nodes.v[pad_node].out.rect.h, 1);

    // col_span forwards onto the wrapper row so the spanned control reaches the same right edge.
    ui_node span_row = p->layout.nodes.v[sl_span.w.node].tree.parent;
    expect_eq(p->layout.nodes.v[span_row].kind, ui_node_row);
    expect_eq(p->layout.nodes.v[span_row].grid.span, 2U);
    expect_lt(sl_span.w.x, sl_with.w.x);
    expect_eq(sl_span.w.x + sl_span.w.w, sl_with.w.x + sl_with.w.w);

    // Subsequent form without .help_col does not reserve a trailing placeholder.
    ui_node plain_parent = p->layout.nodes.v[sl_plain.w.node].tree.parent;
    expect_eq(p->layout.nodes.v[plain_parent].kind, ui_node_grid);
    expect_gt(sl_plain.w.w, sl_no.w.w);

    ui_panel_free(p);
    ui_test_check_teardown(test_loc_here());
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
    test_case(tooltip_word_wrap),
    test_case(tooltip_help_delay_and_widget),
    test_case(tooltip_form_help_col_and_col_span),
};
