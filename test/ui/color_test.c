/* color_test.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static const struct rgba color_test_presets[] = {
    { 0xE8, 0x9F, 0x3C, 0xFF },
    { 0x38, 0xBD, 0xF8, 0xFF },
    { 0xEB, 0x6B, 0x6B, 0x80 },
};

static void color_type_str(struct ui_color *c, const char *str)
{
    for (const char *p = str; *p; ++p) {
        ev_inject_text((uint32_t) (unsigned char) *p);
        (void) ui_color_event(c);
    }
}

static void color_click_swatch(struct ui_color *c)
{
    unit sz = ui_st.color.swatch_sz;
    struct pos p = make_pos(c->w.x + sz / 2, c->w.y + c->w.h / 2);
    ev_inject_mouse(p, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_color_event(c);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_color_event(c);
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_color_inline_hex_and_render(void)
{
    ui_test_begin();

    struct ui_color sw_only = ui_color(.value = make_rgba(0x10, 0x20, 0x30, 0x40));
    expect_eq(sw_only.w.size.w, ui_st.color.swatch_sz);
    expect_eq(sw_only.w.size.h, ui_st.color.swatch_sz);
    expect_eq(ui_color_value(&sw_only).a, 0xFF);
    sw_only.w.r = make_rect(10, 10, sw_only.w.size.w, sw_only.w.size.h);
    ui_color_render(&sw_only);

    struct ui_color with_hex = ui_color(
            .value = make_rgba(0xE8, 0x9F, 0x3C, 0x80),
            .alpha = true,
            .show_hex = true,
            .id = "tint");
    expect_gt(with_hex.w.size.w, ui_st.color.swatch_sz);
    expect_str_eq(with_hex.hex.buf.str, "#E89F3C80");

    with_hex.w.r = make_rect(10, 50, with_hex.w.size.w, with_hex.w.size.h);
    ui_color_render(&with_hex);
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    // Edit inline hex input and commit with Return.
    (void) ui_color_event(&with_hex);
    struct pos hex_mid = make_pos(
            with_hex.hex.w.x + with_hex.hex.w.w / 2,
            with_hex.hex.w.y + with_hex.hex.w.h / 2);
    ev_inject_mouse(hex_mid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect(!ui_color_event(&with_hex));
    expect_eq(ui_focus_element(), &with_hex.hex.w);

    ui_input_clear(&with_hex.hex);
    color_type_str(&with_hex, "#11223344");
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    expect(ui_color_event(&with_hex));
    expect(rgba_eq(ui_color_value(&with_hex), make_rgba(0x11, 0x22, 0x33, 0x44)));

    // Invalid hex reverts to current value without emitting change.
    ui_input_clear(&with_hex.hex);
    color_type_str(&with_hex, "zzzzzz");
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    expect(!ui_color_event(&with_hex));
    expect(rgba_eq(ui_color_value(&with_hex), make_rgba(0x11, 0x22, 0x33, 0x44)));
    expect_str_eq(with_hex.hex.buf.str, "#11223344");

    ui_color_set(&with_hex, make_rgba(0xFF, 0x00, 0x80, 0xCC));
    expect(rgba_eq(ui_color_value(&with_hex), make_rgba(0xFF, 0x00, 0x80, 0xCC)));
    expect_str_eq(with_hex.hex.buf.str, "#FF0080CC");

    ui_color_free(&with_hex);
    ui_color_free(&sw_only);
    ui_test_end();
}

static void t_color_popover_sv_hue_alpha_drag(void)
{
    ui_test_begin();

    struct ui_color c = ui_color(
            .value = make_rgba(0xFF, 0x00, 0x00, 0xFF),
            .alpha = true,
            .show_hex = true);
    c.w.r = make_rect(40, 40, c.w.size.w, c.w.size.h);

    color_click_swatch(&c);
    expect(ui_color_is_open(&c));

    struct rect pop = ui_color_popover_rect();
    expect_gt(pop.w, 0);
    expect_gt(pop.h, 0);
    expect_ge(pop.y, c.w.y + ui_st.color.swatch_sz);

    ui_overlay_render();
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    const struct ui_color_style *s = c.s;
    unit x0 = pop.x + s->pop_pad.w;
    unit sv_y = pop.y + s->pop_pad.h;
    unit hue_y = sv_y + s->pop_sv_h + ui_st.gap.md;
    unit alpha_y = hue_y + s->pop_bar_h + ui_st.gap.md;

    // 1. Hue drag to ~0.333 (green) in the hue strip.
    ev_inject_mouse(make_pos(x0 + s->pop_sv_w / 3, hue_y + s->pop_bar_h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(ui_capture_any());
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_capture_any());
    expect(ui_color_event(&c));
    struct rgba after_hue = ui_color_value(&c);
    expect_gt(after_hue.g, 200);
    expect_lt(after_hue.r, 40);

    // 2. SV drag to bottom-left (S=0, V=0 -> black) and verify hue is preserved!
    float saved_h = c.hsv.h;
    ev_inject_mouse(make_pos(x0 + s->pop_sv_w / 2, sv_y + s->pop_sv_h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(ui_capture_any());
    ev_inject_mouse(make_pos(x0, sv_y + s->pop_sv_h), true);
    ui_overlay_event();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_capture_any());
    expect(ui_color_event(&c));
    expect(rgba_eq(ui_color_value(&c), make_rgba(0, 0, 0, 255)));
    expect_near(c.hsv.h, saved_h, 1e-4);

    // Drag SV back to top-right (S=1, V=1) -> recovers green hue cleanly.
    ev_inject_mouse(make_pos(x0 + s->pop_sv_w, sv_y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    ui_overlay_event();
    expect(ui_color_event(&c));
    expect_gt(ui_color_value(&c).g, 200);

    // 3. Alpha drag to middle (~128).
    ev_inject_mouse(make_pos(x0 + s->pop_sv_w / 2, alpha_y + s->pop_bar_h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    ui_overlay_event();
    expect(ui_color_event(&c));
    expect_ge(ui_color_value(&c).a, 120);
    expect_le(ui_color_value(&c).a, 136);

    // Render with alpha bar & SV mesh populated.
    ui_overlay_render();
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_color_is_open(nullptr));

    // Re-open with Space when swatch is focused, edit popover Hex & R slider.
    ui_focus_acquire(nullptr, &c.w);
    ev_inject_key(ev_key_space, ev_state_down, ev_mods_nil);
    expect(!ui_color_event(&c));
    expect(ui_color_is_open(&c));

    struct rect pop2 = ui_color_popover_rect();
    unit row_y = pop2.y + s->pop_pad.h + s->pop_sv_h + ui_st.gap.md
        + s->pop_bar_h + ui_st.gap.md + s->pop_bar_h + ui_st.gap.md;
    unit hex_x = pop2.x + s->pop_pad.w + s->swatch_sz + ui_st.gap.md + 20;
    ev_inject_mouse(make_pos(hex_x, row_y + s->swatch_sz / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    ui_overlay_event();
    ev_inject_key(ev_key_end, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    for (int i = 0; i < 10; ++i) {
        ev_inject_key(ev_key_backspace, ev_state_down, ev_mods_nil);
        ui_overlay_event();
    }
    const char *new_hex = "#20406080";
    for (const char *p = new_hex; *p; ++p) {
        ev_inject_text((uint32_t) (unsigned char) *p);
        ui_overlay_event();
    }
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(ui_color_event(&c));
    expect(rgba_eq(ui_color_value(&c), make_rgba(0x20, 0x40, 0x60, 0x80)));

    // Nudge R slider via inline click-edit on first slider in popover.
    unit sl_y = row_y + s->swatch_sz + ui_st.gap.md + ui_st.metric.row_h / 2;
    unit sl_x = pop2.x + s->pop_pad.w + 15;
    ev_inject_mouse(make_pos(sl_x, sl_y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    ui_overlay_event();
    for (int i = 0; i < 4; ++i) {
        ev_inject_key(ev_key_backspace, ev_state_down, ev_mods_nil);
        ui_overlay_event();
    }
    const char *r_val = "250";
    for (const char *p = r_val; *p; ++p) {
        ev_inject_text((uint32_t) (unsigned char) *p);
        ui_overlay_event();
    }
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(ui_color_event(&c));
    expect_eq(ui_color_value(&c).r, 250);
    expect_eq(ui_color_value(&c).g, 0x40);

    ui_color_free(&c);
    ui_test_end();
}

static void t_color_presets_recent_and_clamp(void)
{
    ui_test_begin();

    struct ui_color c1 = ui_color(
            .value = make_rgba(0xFF, 0xFF, 0xFF, 0xFF),
            .alpha = true,
            .presets = color_test_presets,
            .presets_len = array_len(color_test_presets));
    // Place near bottom-right so popover clamps/flips inside 1920x1080.
    c1.w.r = make_rect(1880, 1040, c1.w.size.w, c1.w.size.h);

    color_click_swatch(&c1);
    expect(ui_color_is_open(&c1));
    struct rect pop = ui_color_popover_rect();
    expect_le(pop.x + pop.w, engine_area().w);
    expect_le(pop.y + pop.h, engine_area().h);
    expect_le(pop.y + pop.h, c1.w.y);

    // Compute preset slot 1 position (cyan #38BDF8FF) and click it.
    const struct ui_color_style *s = c1.s;
    unit x0 = pop.x + s->pop_pad.w;
    unit presets_y = pop.y + s->pop_pad.h + s->pop_sv_h + ui_st.gap.md
        + s->pop_bar_h + ui_st.gap.md + s->pop_bar_h + ui_st.gap.md
        + s->swatch_sz + ui_st.gap.md + ui_st.metric.row_h + ui_st.gap.md;
    unit slot1_x = x0 + s->pop_preset_sz + ui_st.gap.sm + s->pop_preset_sz / 2;
    unit slot1_y = presets_y + s->pop_preset_sz / 2;

    ev_inject_mouse(make_pos(slot1_x, slot1_y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    ui_overlay_event();
    expect(ui_color_event(&c1));
    expect(rgba_eq(ui_color_value(&c1), color_test_presets[1]));

    // Close popover by clicking outside -> pushes cyan into shared recent[0].
    ev_inject_mouse(make_pos(10, 10), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_color_is_open(nullptr));

    // Open a second color widget (no presets) and click recent[0].
    struct ui_color c2 = ui_color(.value = make_rgba(0x10, 0x10, 0x10, 0xFF));
    c2.w.r = make_rect(50, 50, c2.w.size.w, c2.w.size.h);
    color_click_swatch(&c2);
    struct rect pop2 = ui_color_popover_rect();
    unit rec_x = pop2.x + s->pop_pad.w + s->pop_preset_sz / 2;
    unit rec_y = pop2.y + pop2.h - s->pop_pad.h - s->pop_preset_sz / 2;

    ev_inject_mouse(make_pos(rec_x, rec_y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    ui_overlay_event();
    expect(ui_color_event(&c2));
    expect(rgba_eq(ui_color_value(&c2), color_test_presets[1]));

    ui_color_free(&c2);
    ui_color_free(&c1);
    ui_test_end();
}

static void t_color_popover_drag_capture_loss(void)
{
    ui_test_begin();

    struct ui_color c = ui_color(.value = make_rgba(0xFF, 0x00, 0x00, 0xFF));
    c.w.r = make_rect(40, 40, c.w.size.w, c.w.size.h);
    color_click_swatch(&c);
    expect(ui_color_is_open(&c));

    struct rect pop = ui_color_popover_rect();
    struct pos sv_pt = make_pos(pop.x + c.s->pop_pad.w + 4, pop.y + c.s->pop_pad.h + 4);
    ev_inject_mouse(sv_pt, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    (void) ui_color_event(&c);
    struct rgba before = ui_color_value(&c);

    // Steal capture externally; moving mouse must clear drag instead of mutating color.
    struct ui_widget thief = make_ui_widget(make_dim(10, 10));
    ui_capture_set(&thief, ev_button_left);
    ev_inject_mouse(make_pos(sv_pt.x + 80, sv_pt.y + 80), true);
    ui_overlay_event();
    expect(rgba_eq(ui_color_value(&c), before));
    expect(!ui_color_event(&c));

    ui_capture_release(&thief);
    ui_color_free(&c);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case color_tests[] = {
    test_case(color_inline_hex_and_render),
    test_case(color_popover_sv_hue_alpha_drag),
    test_case(color_presets_recent_and_clamp),
    test_case(color_popover_drag_capture_loss),
};
