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
    unit x0 = pop.x + s->pop.pad.w;
    unit sv_y = pop.y + s->pop.pad.h;
    unit hue_y = sv_y + s->pop.sv.h + ui_gap_md;
    unit alpha_y = hue_y + s->pop.bar_h + ui_gap_md;

    // 1. Hue drag to ~0.333 (green) in the hue strip.
    ev_inject_mouse(make_pos(x0 + s->pop.sv.w / 3, hue_y + s->pop.bar_h / 2), true);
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
    ev_inject_mouse(make_pos(x0 + s->pop.sv.w / 2, sv_y + s->pop.sv.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(ui_capture_any());
    ev_inject_mouse(make_pos(x0, sv_y + s->pop.sv.h), true);
    ui_overlay_event();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_capture_any());
    expect(ui_color_event(&c));
    expect(rgba_eq(ui_color_value(&c), make_rgba(0, 0, 0, 255)));
    expect_near(c.hsv.h, saved_h, 1e-4);

    // Drag SV back to top-right (S=1, V=1) -> recovers green hue cleanly.
    ev_inject_mouse(make_pos(x0 + s->pop.sv.w, sv_y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    ui_overlay_event();
    expect(ui_color_event(&c));
    expect_gt(ui_color_value(&c).g, 200);

    // 3. Alpha drag to middle (~128).
    ev_inject_mouse(make_pos(x0 + s->pop.sv.w / 2, alpha_y + s->pop.bar_h / 2), true);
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
    unit row_y = pop2.y + s->pop.pad.h + s->pop.sv.h + ui_gap_md
        + s->pop.bar_h + ui_gap_md + s->pop.bar_h + ui_gap_md;
    unit hex_x = pop2.x + s->pop.pad.w + s->swatch_sz + ui_gap_md + 20;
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
    unit sl_y = row_y + s->swatch_sz + ui_gap_md + ui_row_h / 2;
    unit sl_x = pop2.x + s->pop.pad.w + 15;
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
    unit x0 = pop.x + s->pop.pad.w;
    unit presets_y = pop.y + s->pop.pad.h + s->pop.sv.h + ui_gap_md
        + s->pop.bar_h + ui_gap_md + s->pop.bar_h + ui_gap_md
        + s->swatch_sz + ui_gap_md + ui_row_h + ui_gap_md;
    unit slot1_x = x0 + s->pop.preset.sz + ui_gap_sm + s->pop.preset.sz / 2;
    unit slot1_y = presets_y + s->pop.preset.sz / 2;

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
    unit rec_x = pop2.x + s->pop.pad.w + s->pop.preset.sz / 2;
    unit rec_y = pop2.y + pop2.h - s->pop.pad.h - s->pop.preset.sz / 2;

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
    struct pos sv_pt = make_pos(pop.x + c.s->pop.pad.w + 4, pop.y + c.s->pop.pad.h + 4);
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

static void t_color_popover_close_releases_slider_capture(void)
{
    ui_test_begin();

    struct ui_color c = ui_color(.value = make_rgba(0x40, 0x80, 0xC0, 0xFF), .alpha = true);
    c.w.r = make_rect(40, 40, c.w.size.w, c.w.size.h);
    color_click_swatch(&c);
    expect(ui_color_is_open(&c));

    // Enter inline edit on the first popover channel slider and start a selection drag.
    struct rect pop = ui_color_popover_rect();
    const struct ui_color_style *s = c.s;
    unit row_y = pop.y + s->pop.pad.h + s->pop.sv.h + ui_gap_md
        + s->pop.bar_h + ui_gap_md + s->pop.bar_h + ui_gap_md;
    unit sl_y = row_y + s->swatch_sz + ui_gap_md + ui_row_h / 2;
    unit sl_x = pop.x + s->pop.pad.w + 15;

    ev_inject_mouse(make_pos(sl_x, sl_y), true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 1);
    ui_overlay_event();
    ev_inject_button_clicks(ev_button_left, ev_state_up, ev_mods_nil, 1);
    ui_overlay_event();
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 1);
    ui_overlay_event();
    expect(ui_capture_any());

    // Dismissing popover (via outside click) must release nested slider inline-edit capture and focus.
    ev_inject_mouse(make_pos(pop.x - 10, pop.y - 10), true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 1);
    ui_overlay_event();
    expect(!ui_color_is_open(nullptr));
    expect(!ui_capture_any());
    expect_eq(ui_focus_element(), &c.w);

    ui_color_free(&c);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

struct color_fuzz_state
{
    struct ui_panel *panel;
    struct ui_color c[2];
    struct ui_widget thief;
};

static void color_fuzz_check_invariants(
        struct test_loc loc, const struct color_fuzz_state *s)
{
    bool open0 = ui_color_is_open(&s->c[0]);
    bool open1 = ui_color_is_open(&s->c[1]);
    bool any = ui_color_is_open(nullptr);

    test_scope_push(loc, "open0=%d open1=%d any=%d", open0, open1, any);

    ui_test_check_globals(loc);

    expect(!(open0 && open1));
    expect_eq(any, (bool) (open0 || open1));

    struct rect pop = ui_color_popover_rect();
    struct rect vp = engine_area();
    if (!any) {
        expect(rect_is_nil(pop));
        expect(!ui_overlay_active());
    }
    else {
        expect(ui_overlay_active());
        expect_gt(pop.w, 0);
        expect_gt(pop.h, 0);
        expect_ge(pop.x, vp.x);
        expect_ge(pop.y, vp.y);
        expect_le(pop.x + pop.w, vp.x + vp.w);
        expect_le(pop.y + pop.h, vp.y + vp.h);
    }

    for (size_t i = 0; i < 2; ++i) {
        const struct ui_color *c = &s->c[i];
        struct rect sw = ui_color_swatch_rect(c);
        if (!rect_is_nil(sw)) {
            expect_ge(sw.x, c->w.x);
            expect_ge(sw.y, c->w.y);
            expect_le(sw.x + sw.w, c->w.x + c->w.w);
            expect_le(sw.y + sw.h, c->w.y + c->w.h);
        }
        if (!c->alpha) expect_eq(c->value.a, 255U);
        expect(isfinite(c->hsv.h));
        expect(isfinite(c->hsv.s));
        expect(isfinite(c->hsv.v));

        if (c->hsv.v > 0.0f && c->hsv.s > 0.0f) {
            struct rgba rt = hsv_to_rgb(c->hsv);
            expect_le(abs((int) rt.r - (int) c->value.r), 2);
            expect_le(abs((int) rt.g - (int) c->value.g), 2);
            expect_le(abs((int) rt.b - (int) c->value.b), 2);
        }
    }

    test_scope_pop();
}

static struct ui_color color_fuzz_make(struct test_fuzz *fz, struct rect vp)
{
    bool alpha = test_fuzz_bool(fz);
    bool show_hex = test_fuzz_bool(fz);
    bool use_presets = test_fuzz_bool(fz);
    struct rgba val = make_rgba(
            (uint8_t) test_fuzz_range(fz, 0, 255),
            (uint8_t) test_fuzz_range(fz, 0, 255),
            (uint8_t) test_fuzz_range(fz, 0, 255),
            (uint8_t) test_fuzz_range(fz, 0, 255));

    struct ui_color c = ui_color(
            .value = val,
            .alpha = alpha,
            .show_hex = show_hex,
            .presets = use_presets ? color_test_presets : nullptr,
            .presets_len = use_presets ? array_len(color_test_presets) : 0);

    unit x = (unit) test_fuzz_irange(fz, 0, locus_max(vp.w - 20, (unit) 1));
    unit y = (unit) test_fuzz_irange(fz, 0, locus_max(vp.h - 20, (unit) 1));
    c.w.r = make_rect(x, y, c.w.size.w, c.w.size.h);
    return c;
}

static void color_fuzz_pump_events(struct color_fuzz_state *s)
{
    struct rgba before0 = ui_color_value(&s->c[0]);
    struct rgba before1 = ui_color_value(&s->c[1]);
    ui_overlay_event();
    bool ret0 = ui_color_event(&s->c[0]);
    bool ret1 = ui_color_event(&s->c[1]);
    if (!rgba_eq(ui_color_value(&s->c[0]), before0)) expect(ret0);
    if (!rgba_eq(ui_color_value(&s->c[1]), before1)) expect(ret1);
}

static struct pos color_fuzz_target_pos(struct test_fuzz *fz, struct color_fuzz_state *s)
{
    struct rect pop = ui_color_popover_rect();
    if (!rect_is_nil(pop) && test_fuzz_chance(fz, 3, 4)) {
        const struct ui_color_style *st = &ui_st.color;
        unit x0 = pop.x + st->pop.pad.w;
        unit sv_y = pop.y + st->pop.pad.h;
        unit hue_y = sv_y + st->pop.sv.h + ui_gap_md;
        unit alpha_y = hue_y + st->pop.bar_h + ui_gap_md;

        switch (test_fuzz_range(fz, 0, 5))
        {
        case 0: {
            return make_pos(
                    x0 + (unit) test_fuzz_irange(fz, -4, st->pop.sv.w + 4),
                    sv_y + (unit) test_fuzz_irange(fz, -4, st->pop.sv.h + 4));
        }
        case 1: {
            return make_pos(
                    x0 + (unit) test_fuzz_irange(fz, -4, st->pop.sv.w + 4),
                    hue_y + st->pop.bar_h / 2);
        }
        case 2: {
            return make_pos(
                    x0 + (unit) test_fuzz_irange(fz, -4, st->pop.sv.w + 4),
                    alpha_y + st->pop.bar_h / 2);
        }
        case 3: {
            // Hex input, sliders, presets, or recent rows anywhere inside popover.
            return make_pos(
                    pop.x + (unit) test_fuzz_irange(fz, 0, pop.w),
                    pop.y + (unit) test_fuzz_irange(fz, 0, pop.h));
        }
        default: {
            // Outside click to dismiss popover.
            return make_pos(
                    pop.x > 10 ? pop.x - 10 : pop.x + pop.w + 10,
                    pop.y > 10 ? pop.y - 10 : pop.y + pop.h + 10);
        }
        }
    }

    struct ui_color *c = &s->c[test_fuzz_bool(fz) ? 1 : 0];
    if (test_fuzz_bool(fz))
        return ui_test_rect_mid(ui_color_swatch_rect(c));
    return make_pos(
            c->w.x + (unit) test_fuzz_irange(fz, 0, locus_max(c->w.w, (unit) 1)),
            c->w.y + c->w.h / 2);
}

static void color_fuzz_op_click_drag(struct test_fuzz *fz, struct color_fuzz_state *s)
{
    struct pos start = color_fuzz_target_pos(fz, s);
    uint8_t clicks = test_fuzz_chance(fz, 1, 5) ? 2 : 1;

    ev_inject_mouse(start, true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, clicks);
    color_fuzz_pump_events(s);

    if (test_fuzz_bool(fz)) {
        struct pos mid = make_pos(
                start.x + (unit) test_fuzz_irange(fz, -120, 120),
                start.y + (unit) test_fuzz_irange(fz, -120, 120));
        ev_inject_mouse(mid, true);
        color_fuzz_pump_events(s);
    }

    if (test_fuzz_chance(fz, 4, 5)) {
        ev_inject_button_clicks(ev_button_left, ev_state_up, ev_mods_nil, 1);
        color_fuzz_pump_events(s);
    }
    ev_inject_reset();
}

static void color_fuzz_op_key_text(struct test_fuzz *fz, struct color_fuzz_state *s)
{
    static const char *const hexes[] = {
        "#000000", "#FFFFFF", "#11223344", "E89F3C", "zzzzzz", "#123", "", "255", "-5",
    };
    static constexpr uint16_t keys[] = {
        ev_key_return, ev_key_escape, ev_key_space, ev_key_tab,
        ev_key_left, ev_key_right, ev_key_backspace, ev_key_delete,
        'a', 'c', 'v', 'x',
    };

    if (test_fuzz_bool(fz)) {
        const char *txt = hexes[test_fuzz_index(fz, array_len(hexes))];
        for (const char *p = txt; *p; ++p)
            ev_inject_text((uint32_t) (unsigned char) *p);
    }
    else {
        uint16_t key = keys[test_fuzz_index(fz, array_len(keys))];
        enum ev_mods mods = (key == 'a' || key == 'c' || key == 'v' || key == 'x')
            ? ev_mods_ctrl : ev_mods_nil;
        ev_inject_key(key, ev_state_down, mods);
    }

    color_fuzz_pump_events(s);
    ev_inject_reset();
}

static void color_fuzz_op_mutate(struct test_fuzz *fz, struct color_fuzz_state *s)
{
    struct ui_color *c = &s->c[test_fuzz_bool(fz) ? 1 : 0];
    switch (test_fuzz_range(fz, 0, 6))
    {
    case 0: {
        struct rgba v = make_rgba(
                (uint8_t) test_fuzz_range(fz, 0, 255),
                (uint8_t) test_fuzz_range(fz, 0, 255),
                (uint8_t) test_fuzz_range(fz, 0, 255),
                (uint8_t) test_fuzz_range(fz, 0, 255));
        ui_color_set(c, v);
        break;
    }
    case 1: { ui_widget_hide(&c->w); break; }
    case 2: { ui_widget_show(&c->w); break; }
    case 3: { ui_widget_disable(&c->w); break; }
    case 4: { ui_widget_enable(&c->w); break; }
    case 5: {
        ui_focus_acquire(s->panel, &c->w);
        color_fuzz_pump_events(s);
        break;
    }
    default: {
        // External capture steal / release during drag.
        ui_capture_set(&s->thief, ev_button_left);
        ui_capture_release(&s->thief);
        break;
    }
    }
}

static void color_fuzz_op_render(struct test_fuzz *fz, struct color_fuzz_state *s)
{
    ui_color_render(&s->c[0]);
    ui_color_render(&s->c[1]);
    ui_overlay_render();
    ui_test_check_render_flush(test_loc_here());

    for (size_t i = 0; i < 2; ++i) {
        const struct ui_color *c = &s->c[i];
        if (c->show_hex && ui_focus_element() != &c->hex.w) {
            char exp_hex[16] = {0};
            if (c->alpha)
                snprintf(exp_hex, sizeof(exp_hex), "#%02X%02X%02X%02X",
                         c->value.r, c->value.g, c->value.b, c->value.a);
            else
                snprintf(exp_hex, sizeof(exp_hex), "#%02X%02X%02X",
                         c->value.r, c->value.g, c->value.b);
            expect_str_eq(strbuf_cstr(&c->hex.buf), exp_hex);
        }
    }

    if (!test_fuzz_chance(fz, 1, 3)) return;

    struct rect pop0 = ui_color_popover_rect();
    ui_color_render(&s->c[0]);
    ui_color_render(&s->c[1]);
    ui_overlay_render();
    ui_test_check_render_flush(test_loc_here());
    expect(rect_eq(ui_color_popover_rect(), pop0));
    ui_test_check_measure(test_loc_here(), &s->c[0].w);
    ui_test_check_measure(test_loc_here(), &s->c[1].w);
}

static void t_color_fuzz(void)
{
    static const test_fuzz_op_t(struct color_fuzz_state) ops[] = {
        { 6, "click_drag", color_fuzz_op_click_drag },
        { 5, "key_text",   color_fuzz_op_key_text },
        { 3, "mutate",     color_fuzz_op_mutate },
        { 4, "render",     color_fuzz_op_render },
    };

    ui_test_begin();

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(128);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        ev_inject_reset();
        ui_clipboard_clear();
        ui_focus_reset();
        ui_tooltip_unset();

        struct rect vp = engine_area();
        struct color_fuzz_state s = {
            .panel = ui_panel_alloc_menu(make_dim(300, 120)),
            .c = { color_fuzz_make(&fz, vp), color_fuzz_make(&fz, vp) },
            .thief = make_ui_widget(make_dim(10, 10)),
        };
        require_not_null(s.panel);
        struct rect r0 = s.c[0].w.r;
        struct rect r1 = s.c[1].w.r;
        ui_layout_build(s.panel) {
            ui_item(&s.c[0]);
            ui_item(&s.c[1]);
        }
        s.c[0].w.r = r0;
        s.c[1].w.r = r1;

        color_fuzz_op_render(&fz, &s);
        color_fuzz_check_invariants(test_loc_here(), &s);

        test_fuzz_steps(&fz, &s, ops, 8, 48, color_fuzz_check_invariants);

    ui_capture_release(&s.thief);
    ui_panel_free(s.panel);
    ui_widget_free(&s.thief);
    ui_tooltip_unset();
    ui_clipboard_clear();
    ev_inject_reset();
    ui_test_check_teardown(test_loc_here());
}

    ui_test_end();
}

static void t_color_poll_and_popover_done(void)
{
    ui_test_begin();

    struct ui_color c = ui_color(
            .value = make_rgba(0x40, 0x80, 0xC0, 0xFF),
            .alpha = true,
            .show_hex = true,
            .presets = color_test_presets,
            .presets_len = array_len(color_test_presets));
    c.w.r = make_rect(40, 40, c.w.size.w, c.w.size.h);
    ui_color_render(&c);
    render_clear();

    // 1. Inline hex submit -> changed | done; blur/cancel -> re-sync without done.
    struct pos hex_mid = ui_test_rect_mid(c.hex.w.r);
    ev_inject_mouse(hex_mid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_color_poll(&c), ui_color_ev_none);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_color_poll(&c), ui_color_ev_none);
    ev_inject_reset();
    ui_input_clear(&c.hex);
    color_type_str(&c, "#11223344");
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    expect_eq(ui_color_poll(&c), ui_color_ev_changed | ui_color_ev_done);

    ui_input_clear(&c.hex);
    color_type_str(&c, "#99887766");
    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    expect_eq(ui_color_poll(&c), ui_color_ev_none);
    expect(rgba_eq(ui_color_value(&c), make_rgba(0x11, 0x22, 0x33, 0x44)));
    expect_str_eq(strbuf_cstr(&c.hex.buf), "#11223344");

    // 2. Popover bar drag -> changed during drag, done on mouse-up same frame.
    color_click_swatch(&c);
    expect(ui_color_is_open(&c));
    struct rect pop = ui_color_popover_rect();
    const struct ui_color_style *s = c.s;
    unit x0 = pop.x + s->pop.pad.w;
    unit sv_y = pop.y + s->pop.pad.h;
    unit hue_y = sv_y + s->pop.sv.h + ui_gap_md;
    unit alpha_y = hue_y + s->pop.bar_h + ui_gap_md;
    unit row_y = alpha_y + s->pop.bar_h + ui_gap_md;
    unit sl_y = row_y + s->swatch_sz + ui_gap_md;
    unit preset_y = sl_y + ui_row_h + ui_gap_md;

    ev_inject_mouse(make_pos(x0 + s->pop.sv.w - 4, sv_y + 4), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect_eq(ui_color_poll(&c), ui_color_ev_changed);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    ui_overlay_event();
    expect_eq(ui_color_poll(&c), ui_color_ev_done);

    // 3. Preset swatch click -> changed | done; clicking same color again -> none.
    struct rect p0_r = make_rect(x0, preset_y, s->pop.preset.sz, s->pop.preset.sz);
    ui_test_overlay_click(p0_r);
    expect_eq(ui_color_poll(&c), ui_color_ev_changed | ui_color_ev_done);
    ui_test_overlay_click(p0_r);
    expect_eq(ui_color_poll(&c), ui_color_ev_none);

    // 4. Popover slider inline edit Return -> changed | done.
    ui_test_overlay_click(make_rect(x0 + 12, sl_y + ui_row_h / 2, 4, 4));
    for (int i = 0; i < 4; ++i) {
        ev_inject_key(ev_key_backspace, ev_state_down, ev_mods_nil);
        ui_overlay_event();
    }
    const char *r_val = "100";
    for (const char *p = r_val; *p; ++p) {
        ev_inject_text((uint32_t) (unsigned char) *p);
        ui_overlay_event();
    }
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect_eq(ui_color_poll(&c), ui_color_ev_changed | ui_color_ev_done);
    expect_eq(ui_color_value(&c).r, 100);

    // 5. Popover hex submit -> changed | done.
    unit hex_x = x0 + s->swatch_sz + ui_gap_md + 20;
    ui_test_overlay_click(make_rect(hex_x, row_y + s->swatch_sz / 2, 4, 4));
    ev_inject_key('a', ev_state_down, ev_mods_ctrl);
    ui_overlay_event();
    const char *pop_hex = "#AABBCCDD";
    for (const char *p = pop_hex; *p; ++p) {
        ev_inject_text((uint32_t) (unsigned char) *p);
        ui_overlay_event();
    }
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect_eq(ui_color_poll(&c), ui_color_ev_changed | ui_color_ev_done);
    expect(rgba_eq(ui_color_value(&c), make_rgba(0xAA, 0xBB, 0xCC, 0xDD)));

    // 6. Closing via Escape after no new edits emits none; mid-drag Escape emits done.
    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_color_is_open(&c));
    expect_eq(ui_color_poll(&c), ui_color_ev_none);

    color_click_swatch(&c);
    pop = ui_color_popover_rect();
    x0 = pop.x + s->pop.pad.w;
    sv_y = pop.y + s->pop.pad.h;
    ev_inject_mouse(make_pos(x0 + 2, sv_y + s->pop.sv.h - 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect_eq(ui_color_poll(&c), ui_color_ev_changed);
    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_color_is_open(&c));
    expect_eq(ui_color_poll(&c), ui_color_ev_done);
    ev_inject_reset();

    ui_color_free(&c);
    ui_test_end();
}


static void t_color_popover_escape_slider_no_stale_done(void)
{
    ui_test_begin();

    struct ui_color c1 = ui_color(.value = make_rgba(0x40, 0x80, 0xC0, 0xFF), .alpha = true);
    struct ui_color c2 = ui_color(.value = make_rgba(0x80, 0x40, 0x20, 0xFF), .alpha = true);
    c1.w.r = make_rect(40, 40, c1.w.size.w, c1.w.size.h);
    c2.w.r = make_rect(120, 40, c2.w.size.w, c2.w.size.h);

    color_click_swatch(&c1);
    expect(ui_color_is_open(&c1));

    struct rect pop = ui_color_popover_rect();
    const struct ui_color_style *s = c1.s;
    unit x0 = pop.x + s->pop.pad.w;
    unit sv_y = pop.y + s->pop.pad.h;
    unit hue_y = sv_y + s->pop.sv.h + ui_gap_md;
    unit alpha_y = hue_y + s->pop.bar_h + ui_gap_md;
    unit row_y = alpha_y + s->pop.bar_h + ui_gap_md;
    unit sl_y = row_y + s->swatch_sz + ui_gap_md + ui_row_h / 2;
    unit sl_w = (s->pop.sv.w - 3 * ui_gap_sm) / 4;
    unit r_x = x0 + sl_w / 2;

    // Start dragging R slider on c1, then dismiss via Escape before mouse-up.
    ev_inject_mouse(make_pos(r_x, sl_y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    ev_inject_mouse(make_pos(r_x - 16, sl_y), true);
    ui_overlay_event();
    expect_eq(ui_color_poll(&c1), ui_color_ev_changed);

    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_color_is_open(nullptr));
    expect_eq(ui_color_poll(&c1), ui_color_ev_done);
    ev_inject_reset();

    // Open c2 and drag G slider; must not emit stale ui_color_ev_done mid-drag.
    color_click_swatch(&c2);
    expect(ui_color_is_open(&c2));
    expect_eq(ui_color_poll(&c2), ui_color_ev_none);

    struct rect pop2 = ui_color_popover_rect();
    unit x0_2 = pop2.x + s->pop.pad.w;
    unit sv_y_2 = pop2.y + s->pop.pad.h;
    unit sl_y_2 = sv_y_2 + s->pop.sv.h + ui_gap_md + s->pop.bar_h + ui_gap_md
        + s->pop.bar_h + ui_gap_md + s->swatch_sz + ui_gap_md + ui_row_h / 2;
    unit g_x = x0_2 + sl_w + ui_gap_sm + sl_w / 2;

    ev_inject_mouse(make_pos(g_x, sl_y_2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect_eq(ui_color_poll(&c2), ui_color_ev_none);

    ev_inject_mouse(make_pos(g_x - 16, sl_y_2), true);
    ui_overlay_event();
    expect_eq(ui_color_poll(&c2), ui_color_ev_changed);

    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    ui_overlay_event();
    expect_eq(ui_color_poll(&c2), ui_color_ev_done);
    ev_inject_reset();

    ui_color_free(&c2);
    ui_color_free(&c1);
    ui_test_end();
}

static void t_color_deactivate_clears_hex_focus(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_menu(make_dim(220, 80));
    require_not_null(p);

    struct ui_color c = ui_color(.value = make_rgba(0x11, 0x22, 0x33, 0xFF), .show_hex = true);
    ui_layout_build(p) { ui_item(&c); }
    ui_panel_render(p, make_rect(0, 0, 220, 80));
    render_clear();

    (void) ui_color_poll(&c);
    struct pos hex_mid = ui_test_rect_mid(c.hex.w.r);
    ev_inject_mouse(hex_mid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_color_poll(&c), ui_color_ev_none);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_color_poll(&c), ui_color_ev_none);
    expect_eq(ui_focus_element(), &c.hex.w);
    expect(c.hex.was_focused);
    ev_inject_reset();

    ui_panel_hide(p);
    expect(!c.hex.was_focused);
    expect_ne(ui_focus_element(), &c.hex.w);

    ui_panel_show(p);
    expect_eq(ui_color_poll(&c), ui_color_ev_none);
    expect_eq(ui_input_poll(&c.hex), ui_input_ev_none);

    ui_panel_free(p);
    ui_test_end();
}


static void t_color_popover_reticle_and_units_gl(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(360, 420),
        .no_msaa = true,
    })));
    ui_init();

    // V = 1.0, R = 255, A = 255: exercises top-edge SV reticle (unclipped) and
    // 3-digit RGBA sliders showing their "R"/"G"/"B"/"A" unit suffixes.
    struct ui_color c = ui_color(
            .value = make_rgba(0xFF, 0xC6, 0x76, 0xFF),
            .alpha = true,
            .show_hex = true);
    c.w.r = make_rect(12, 12, c.w.size.w, c.w.size.h);
    color_click_swatch(&c);
    require(expect(ui_color_is_open(&c)));

    struct rect pop = ui_color_popover_rect();
    const struct ui_color_style *s = c.s;
    unit sv_x = pop.x + s->pop.pad.w;
    unit sv_y = pop.y + s->pop.pad.h;
    unit ret_x = sv_x + (unit) lround((double) c.hsv.s * (double) s->pop.sv.w);

    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(360, 420),
    });
    require_not_null(rt);
    render_target_begin(rt, rgba_black());
    ui_color_render(&c);
    ui_overlay_render();
    render_target_end();

    locus_cleanup(image_free) struct image img = render_target_read(rt);
    require(!image_is_nil(img));

    // 1. Reticle ring must extend unclipped into the top popover padding above lo.sv.y.
    struct rgba pop_bg = s->pop.bg;
    bool reticle_above_sv = false;
    for (unit dy = 2; dy <= 5; ++dy) {
        for (unit dx = -3; dx <= 3; ++dx) {
            struct rgba px = *image_at(&img, (uint32_t) (ret_x + dx), (uint32_t) (sv_y - dy));
            if (abs((int) px.r - (int) pop_bg.r) > 25 ||
                abs((int) px.g - (int) pop_bg.g) > 25 ||
                abs((int) px.b - (int) pop_bg.b) > 25) {
                reticle_above_sv = true;
            }
        }
    }
    expect(reticle_above_sv);

    // 2. R slider (255) must render its right-aligned "R" unit glyph inside its inner right half.
    unit hue_y = sv_y + s->pop.sv.h + ui_gap_md;
    unit alpha_y = hue_y + s->pop.bar_h + ui_gap_md;
    unit row_y = alpha_y + s->pop.bar_h + ui_gap_md;
    unit sl_y = row_y + s->swatch_sz + ui_gap_md;
    unit sl_w = (s->pop.sv.w - 3 * ui_gap_sm) / 4;
    unit unit_x0 = sv_x + sl_w - ui_st.slider.pad.w - 9;
    unit unit_x1 = sv_x + sl_w - ui_st.slider.pad.w;
    bool unit_glyph_drawn = false;
    struct rgba fill_bg = ui_st.slider.fill.bg;
    for (unit y = sl_y + 4; y < sl_y + ui_row_h - 4; ++y) {
        for (unit x = unit_x0; x < unit_x1; ++x) {
            struct rgba px = *image_at(&img, (uint32_t) x, (uint32_t) y);
            if (abs((int) px.r - (int) fill_bg.r) > 25 ||
                abs((int) px.g - (int) fill_bg.g) > 25 ||
                abs((int) px.b - (int) fill_bg.b) > 25) {
                unit_glyph_drawn = true;
            }
        }
    }
    expect(unit_glyph_drawn);

    render_target_free(rt);
    ui_color_close();
    ui_color_free(&c);
    ui_close();
    engine_close();
}

static void t_color_disabled_swatch_gl(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(200, 120),
        .no_msaa = true,
    })));
    ui_init();

    const struct rgba bright = make_rgba(0xFF, 0xC6, 0x76, 0xFF);
    struct ui_color en = ui_color(.value = bright, .alpha = false);
    struct ui_color dis = ui_color(.value = bright, .alpha = false);
    en.w.r = make_rect(12, 12, en.w.size.w, en.w.size.h);
    dis.w.r = make_rect(12, 48, dis.w.size.w, dis.w.size.h);
    ui_widget_disable(&dis.w);

    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(200, 120),
    });
    require_not_null(rt);
    render_target_begin(rt, rgba_black());
    ui_color_render(&en);
    ui_color_render(&dis);
    render_target_end();

    // Rendering disabled swatch must not mutate c->value.
    expect(rgba_eq(ui_color_value(&dis), bright));

    locus_cleanup(image_free) struct image img = render_target_read(rt);
    require(!image_is_nil(img));

    struct rect en_sw = ui_color_swatch_rect(&en);
    struct rect dis_sw = ui_color_swatch_rect(&dis);
    struct rgba en_px = *image_at(
            &img, (uint32_t) (en_sw.x + en_sw.w / 2), (uint32_t) (en_sw.y + en_sw.h / 2));
    struct rgba dis_px = *image_at(
            &img, (uint32_t) (dis_sw.x + dis_sw.w / 2), (uint32_t) (dis_sw.y + dis_sw.h / 2));

    expect_gt(en_px.r, 240U);
    expect_lt((uint32_t) dis_px.r + 60U, (uint32_t) en_px.r);
    expect_lt((uint32_t) dis_px.g + 50U, (uint32_t) en_px.g);
    expect_gt(dis_px.r, dis_px.g);
    expect_gt(dis_px.g, dis_px.b);
    expect_gt((uint32_t) dis_px.r, (uint32_t) ui_st.bg.ctrl.disabled.r + 50U);

    render_target_free(rt);
    ui_color_free(&dis);
    ui_color_free(&en);
    ui_close();
    engine_close();
}

static struct rect color_test_preset_rect(
        const struct ui_color *c, struct rect pop, size_t ix)
{
    const struct ui_color_style *s = c->s;
    unit x0 = pop.x + s->pop.pad.w;
    unit y0 = pop.y + s->pop.pad.h + s->pop.sv.h + ui_gap_md + s->pop.bar_h + ui_gap_md;
    if (c->alpha) y0 += s->pop.bar_h + ui_gap_md;
    y0 += s->swatch_sz + ui_gap_md + ui_row_h + ui_gap_md;

    constexpr size_t cols = 8;
    size_t col = ix % cols;
    size_t row = ix / cols;
    return make_rect(
            x0 + (unit) col * (s->pop.preset.sz + ui_gap_sm),
            y0 + (unit) row * (s->pop.preset.sz + ui_gap_sm),
            s->pop.preset.sz, s->pop.preset.sz);
}

static void t_color_palette_presets(void)
{
    ui_test_begin();

    size_t len = 99;
    expect_eq(ui_color_palette_get(ui_color_palette_none, &len), nullptr);
    expect_eq(len, 0U);

    const struct rgba *gen = ui_color_palette_get(ui_color_palette_generic, &len);
    require_not_null(gen);
    expect_eq(len, 16U);
    expect(rgba_eq(gen[0], make_rgba(0xFF, 0xFF, 0xFF, 0xFF)));
    expect(rgba_eq(gen[15], make_rgba(0xA8, 0x4B, 0x8C, 0xFF)));

    const struct rgba *light = ui_color_palette_get(ui_color_palette_light, &len);
    require_not_null(light);
    expect_eq(len, 16U);
    expect(rgba_eq(light[0], make_rgba(0xFF, 0xAE, 0x42, 0xFF)));
    expect(rgba_eq(light[15], make_rgba(0xFF, 0x38, 0x38, 0xFF)));
    expect_eq(ui_color_palette_get(ui_color_palette_light, nullptr), light);

    // 1. Light palette: 2 rows x 8, row 1 + row 2 swatch selection.
    struct ui_color c_light = ui_color(
            .value = make_rgba(0x10, 0x20, 0x30, 0xFF),
            .alpha = false,
            .palette = ui_color_palette_light);
    expect_eq(c_light.presets.v, light);
    expect_eq(c_light.presets.len, 16U);
    c_light.w.r = make_rect(40, 40, c_light.w.size.w, c_light.w.size.h);

    color_click_swatch(&c_light);
    require(expect(ui_color_is_open(&c_light)));
    struct rect pop_l = ui_color_popover_rect();
    ui_overlay_render();
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    ui_test_overlay_click(color_test_preset_rect(&c_light, pop_l, 2));
    expect_eq(ui_color_poll(&c_light), ui_color_ev_changed | ui_color_ev_done);
    expect(rgba_eq(ui_color_value(&c_light), light[2]));

    ui_test_overlay_click(color_test_preset_rect(&c_light, pop_l, 11));
    expect_eq(ui_color_poll(&c_light), ui_color_ev_changed | ui_color_ev_done);
    expect(rgba_eq(ui_color_value(&c_light), light[11]));

    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_color_is_open(nullptr));

    // 2. Generic palette (with alpha): 2 rows x 8, row 1 + row 2 swatch selection.
    struct ui_color c_gen = ui_color(
            .value = make_rgba(0x10, 0x20, 0x30, 0x80),
            .alpha = true,
            .palette = ui_color_palette_generic);
    expect_eq(c_gen.presets.v, gen);
    expect_eq(c_gen.presets.len, 16U);
    c_gen.w.r = make_rect(120, 40, c_gen.w.size.w, c_gen.w.size.h);

    color_click_swatch(&c_gen);
    require(expect(ui_color_is_open(&c_gen)));
    struct rect pop_g = ui_color_popover_rect();
    ui_overlay_render();
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    ui_test_overlay_click(color_test_preset_rect(&c_gen, pop_g, 1));
    expect_eq(ui_color_poll(&c_gen), ui_color_ev_changed | ui_color_ev_done);
    expect(rgba_eq(ui_color_value(&c_gen), gen[1]));

    ui_test_overlay_click(color_test_preset_rect(&c_gen, pop_g, 13));
    expect_eq(ui_color_poll(&c_gen), ui_color_ev_changed | ui_color_ev_done);
    expect(rgba_eq(ui_color_value(&c_gen), gen[13]));

    // 3. Dynamic palette override updates existing ui_color popovers live.
    static constexpr struct rgba dyn_pal[] = {
        { 0x12, 0x34, 0x56, 0xFF },
        { 0xAB, 0xCD, 0xEF, 0xFF },
    };
    ui_color_set_palette(ui_color_palette_generic, dyn_pal, array_len(dyn_pal));
    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    color_click_swatch(&c_gen);
    require(expect(ui_color_is_open(&c_gen)));
    struct rect pop_dyn = ui_color_popover_rect();
    ui_test_overlay_click(color_test_preset_rect(&c_gen, pop_dyn, 1));
    expect_eq(ui_color_poll(&c_gen), ui_color_ev_changed | ui_color_ev_done);
    expect(rgba_eq(ui_color_value(&c_gen), dyn_pal[1]));
    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    ui_overlay_event();

    // 4. Explicit .presets takes precedence over .palette.
    struct ui_color c_ovr = ui_color(
            .value = make_rgba(0x10, 0x20, 0x30, 0xFF),
            .palette = ui_color_palette_light,
            .presets = color_test_presets,
            .presets_len = array_len(color_test_presets));
    expect_eq(c_ovr.presets.v, color_test_presets);
    expect_eq(c_ovr.presets.len, array_len(color_test_presets));

    ui_color_free(&c_ovr);
    ui_color_free(&c_gen);
    ui_color_free(&c_light);
    ui_test_end();
}

static void t_color_popover_clears_background_input_focus(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(260, 120), "BgPanel");
    require_not_null(p);

    struct ui_input in = ui_input(.id = "bg_in");
    struct ui_color c = ui_color(.value = make_rgba(0x40, 0x80, 0xC0, 0xFF));
    ui_input_set(&in, "abc");
    ui_layout_build(p) {
        ui_item(&in);
        ui_item(&c);
    }
    ui_panel_render(p, make_rect(0, 0, 260, 120));
    render_clear();

    ui_focus_acquire(p, &in.w);
    expect_eq(ui_focus_panel(), p);
    expect_eq(ui_focus_element(), &in.w);
    expect_eq(ui_input_poll(&in), ui_input_ev_none);

    color_click_swatch(&c);
    require(expect(ui_color_is_open(&c)));
    expect(ui_color_is_open_for_panel(p));
    expect_ne(ui_focus_panel(), p);
    expect_null(ui_focus_element());

    // Simulate background panel event loop running while color popover is open.
    ev_inject_text('x');
    ev_inject_text('y');
    ev_inject_text('z');
    ev_inject_key(ev_key_backspace, ev_state_down, ev_mods_nil);
    expect_eq(ui_input_poll(&in), ui_input_ev_blurred);
    expect_str_eq(strbuf_cstr(&in.buf), "abc");
    ev_inject_reset();

    // Focusing popover hex input, closing via Escape, and reopening must not leak focus.
    struct rect pop = ui_color_popover_rect();
    const struct ui_color_style *s = c.s;
    unit row_y = pop.y + s->pop.pad.h + s->pop.sv.h + ui_gap_md + s->pop.bar_h + ui_gap_md;
    unit hex_x = pop.x + s->pop.pad.w + s->swatch_sz + ui_gap_md + 20;
    ui_test_overlay_click(make_rect(hex_x, row_y + s->swatch_sz / 2, 4, 4));
    expect(ui_focus_is_text_input());

    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    ev_inject_reset();
    expect(!ui_color_is_open(nullptr));
    expect_eq(ui_focus_panel(), p);
    expect_eq(ui_focus_element(), &c.w);

    color_click_swatch(&c);
    require(expect(ui_color_is_open(&c)));
    expect_null(ui_focus_element());
    ui_color_close_popup();
    expect(!ui_color_is_open(nullptr));
    expect_eq(ui_focus_panel(), p);
    expect_eq(ui_focus_element(), &c.w);

    ui_panel_free(p);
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
    test_case(color_popover_close_releases_slider_capture),
    test_case(color_poll_and_popover_done),
    test_case(color_popover_escape_slider_no_stale_done),
    test_case(color_deactivate_clears_hex_focus),
    test_case(color_popover_reticle_and_units_gl),
    test_case(color_disabled_swatch_gl),
    test_case(color_palette_presets),
    test_case(color_popover_clears_background_input_focus),
    test_fuzz_case(color_fuzz),
};
