/* button_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void button_check_click_seq(
        struct test_loc loc,
        bool disabled,
        struct pos down_pos,
        struct pos up_pos,
        uint8_t button,
        bool exp_fire)
{
    test_scope_push(loc, "disabled=%d down=(%ld,%ld) up=(%ld,%ld) btn=%u",
                    disabled, down_pos.x, down_pos.y, up_pos.x, up_pos.y, button);
    ui_test_begin();

    struct ui_button btn = ui_button(.text = "save");
    btn.w.r = make_rect(10, 10, btn.w.size.w, btn.w.size.h);
    ui_widget_disabled(&btn, disabled);

    ev_inject_mouse(down_pos, true);
    ev_inject_button(button, ev_state_down, ev_mods_nil);
    expect(!ui_button_event(&btn));
    ev_inject_reset();

    ev_inject_mouse(up_pos, true);
    ev_inject_button(button, ev_state_up, ev_mods_nil);
    expect_eq(ui_button_event(&btn), exp_fire);
    expect(!ui_capture_any());

    ui_button_free(&btn);
    ui_test_end();
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_button_create_and_variants(void)
{
    ui_test_begin();

    struct ui_button base = ui_button(.text = "ok");
    struct dim exp_base = font_measure(ui_st.button.base.idle.font, str_lit("ok"));
    exp_base.w += ui_st.button.base.pad.w * 2;
    exp_base.h = locus_max(exp_base.h + ui_st.button.base.pad.h * 2, ui_st.button.base.height);
    expect_eq(base.w.w, exp_base.w);
    expect_eq(base.w.h, exp_base.h);
    expect(base.w.tabbable);
    expect(!base.w.disabled);

    struct ui_button icon_sq = ui_button(.icon = icon_plus);
    expect_eq(icon_sq.w.w, ui_ctrl_h);
    expect_eq(icon_sq.w.h, ui_ctrl_h);

    struct ui_button tb_sq = ui_button(.icon = icon_light, .variant = ui_btn_toolbar);
    expect_eq(tb_sq.w.w, ui_st.button.toolbar.height);
    expect_eq(tb_sq.w.h, ui_st.button.toolbar.height);

    struct ui_button combo = ui_button(
            .text = "Open", .icon = icon_file_open, .variant = ui_btn_primary);
    expect_eq(combo.s, &ui_st.button.primary);
    expect_gt(combo.w.w, icon_sq.w.w);

    ui_button_free(&combo);
    ui_button_free(&tb_sq);
    ui_button_free(&icon_sq);
    ui_button_free(&base);
    ui_test_end();
}

static void t_button_pointer_capture(void)
{
    struct pos in = make_pos(20, 20);
    struct pos out = make_pos(400, 400);

    // Press + release inside fires.
    button_check_click_seq(test_loc_here(), false, in, in, ev_button_left, true);

    // Press inside + release outside does NOT fire.
    button_check_click_seq(test_loc_here(), false, in, out, ev_button_left, false);

    // Press outside + release inside does NOT fire.
    button_check_click_seq(test_loc_here(), false, out, in, ev_button_left, false);

    // Right click or disabled does NOT fire.
    button_check_click_seq(test_loc_here(), false, in, in, ev_button_right, false);
    button_check_click_seq(test_loc_here(), true, in, in, ev_button_left, false);

    // Release without prior down does NOT fire.
    ui_test_begin();
    struct ui_button btn = ui_button(.text = "save");
    btn.w.r = make_rect(10, 10, btn.w.size.w, btn.w.size.h);
    ev_inject_mouse(in, true);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect(!ui_button_event(&btn));
    expect_not_null(ev_next_button(nullptr));
    ui_button_free(&btn);
    ui_test_end();
}

static void t_button_toggle(void)
{
    ui_test_begin();

    struct ui_button btn = ui_button(
            .text = "Sun", .icon = icon_sun, .icon_active = icon_sun_off,
            .toggle = true, .checked = false);
    btn.w.r = make_rect(10, 10, btn.w.size.w, btn.w.size.h);
    expect(!ui_button_checked(&btn));

    struct pos mid = make_pos(btn.w.x + btn.w.w / 2, btn.w.y + btn.w.h / 2);
    ev_inject_mouse(mid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect(!ui_button_event(&btn));
    expect(ui_capture_is(&btn));

    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect(ui_button_event(&btn));
    expect(ui_button_checked(&btn));

    ui_button_render(&btn);
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    ui_button_set_checked(&btn, false);
    expect(!ui_button_checked(&btn));

    ui_button_free(&btn);
    ui_test_end();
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

    struct ui_panel *p = ui_panel_alloc_title(make_dim(140, 80), "p");
    require_not_null(p);

    struct ui_button btn = ui_button(.text = "apply");
    ui_layout_build(p) {
        ui_item(&btn);
    }

    ui_panel_render(p, make_rect(0, 0, 140, 80));
    render_clear();

    if (focused) ui_focus_acquire(p, &btn.w);
    if (disabled) ui_widget_disable(&btn.w);
    if (!visible) ui_widget_hide(&btn.w);

    ui_panel_render(p, make_rect(0, 0, 140, 80));
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    ev_inject_key(key, state, ev_mods_nil);
    expect_eq(ui_button_event(&btn), exp_fire);
    if (exp_consumed) expect_null(ev_next_key(nullptr));
    else expect_not_null(ev_next_key(nullptr));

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
    struct ui_button narrow = ui_button(.text = "iiii");
    struct ui_button wide = ui_button(.text = "WWWW");
    unit pad_w = ui_st.button.base.pad.w * 2;
    expect_eq(narrow.w.w, font_measure(font, str_lit("iiii")).w + pad_w);
    expect_eq(wide.w.w, font_measure(font, str_lit("WWWW")).w + pad_w);
    expect_lt(narrow.w.w, wide.w.w);

    narrow.w.r = make_rect(0, 0, 120, narrow.w.size.h);
    enum ui_align aligns[] = { ui_align_start, ui_align_center, ui_align_end };
    for (size_t i = 0; i < array_len(aligns); ++i) {
        narrow.align = aligns[i];
        ui_button_render(&narrow);
        expect_eq(render_layer_push(1), 0);
        render_layer_pop();
        render_clear();
    }

    ui_button_free(&wide);
    ui_button_free(&narrow);
    ui_test_end();
}

static bool button_render_to_target(
        struct ui_button *btn, struct render_target *rt, struct image *out)
{
    render_target_begin(rt, rgba_black());
    ui_button_render(btn);
    render_target_end();
    *out = render_target_read(rt);
    return !image_is_nil(*out);
}

static size_t button_diff_bottom_right(
        const struct image *a, const struct image *b)
{
    size_t diff = 0;
    for (uint32_t y = a->h / 2; y < a->h; ++y) {
        for (uint32_t x = a->w / 2; x < a->w; ++x) {
            size_t ix = (size_t) y * a->w + (size_t) x;
            if (!rgba_eq(a->px[ix], b->px[ix])) diff++;
        }
    }
    return diff;
}

static void t_button_rail_and_badge(void)
{
    ui_test_begin();

    expect_eq(ui_rail_w, 38);
    expect_eq(ui_rail_btn_sz, 28);
    expect_eq(ui_st.button.rail.height, ui_rail_btn_sz);
    expect_eq(ui_st.button.rail.icon_px, ui_icon_md);
    expect_eq(rgba_pack(ui_st.panel.docked.border), rgba_pack(ui_st.border.strong));

    ui_cmd_t cmd_key = ui_cmd(
            .name = str_lit("rail.wall"), .shortcut = make_ui_shortcut('w', ev_mods_nil));
    struct ui_button rail = ui_button(
            .icon = icon_wall, .variant = ui_btn_rail, .toggle = true,
            .badge_cmd = true, .cmd = cmd_key);
    expect_eq(rail.s, &ui_st.button.rail);
    expect_eq(rail.w.w, ui_rail_btn_sz);
    expect_eq(rail.w.h, ui_rail_btn_sz);
    rail.w.r = make_rect(0, 0, rail.w.size.w, rail.w.size.h);

    ui_button_render(&rail);
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    ui_button_free(&rail);

    // Space activation consumes matching ' ' text event so a same-frame newly
    // focused ui_input does not receive a stray space.
    struct ui_panel *sp = ui_panel_alloc_title(make_dim(200, 120), "space_act");
    require_not_null(sp);
    struct ui_button act = ui_button(.text = "Add");
    struct ui_input fld = ui_input(.value = "Preset");
    ui_layout_build(sp) {
        ui_col(.gap = 4) {
            ui_item(&act);
            ui_item(&fld);
        }
    }
    ui_panel_render(sp, make_rect(0, 0, 200, 120));
    render_clear();
    ui_focus_acquire(sp, &act.w);
    ev_inject_key(ev_key_space, ev_state_down, ev_mods_nil);
    ev_inject_text(' ');
    expect(ui_button_event(&act));
    ui_input_focus(&fld);
    ui_input_select_all(&fld);
    (void) ui_input_event(&fld);
    expect_str_eq(strbuf_cstr(&fld.buf), "Preset");
    ev_inject_reset();
    ui_panel_free(sp);

    ui_test_end();

    // Headless GL verification: unmodified 1-char shortcut draws bottom-right badge;
    // modified chords, special keys, unbound, and badge_cmd=false omit it.
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
        .no_msaa = true,
    })));
    ui_init();

    ui_cmd_t gl_key = ui_cmd(
            .name = str_lit("rail.wall"), .shortcut = make_ui_shortcut('w', ev_mods_nil));
    ui_cmd_t gl_mod = ui_cmd(
            .name = str_lit("rail.save"), .shortcut = make_ui_shortcut('s', ev_mods_ctrl));
    ui_cmd_t gl_fn = ui_cmd(
            .name = str_lit("rail.f5"), .shortcut = make_ui_shortcut(ev_key_f5, ev_mods_nil));

    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(ui_rail_btn_sz, ui_rail_btn_sz),
        .fmt = render_target_fmt_srgb8,
    });
    require_not_null(rt);

    struct ui_button b = ui_button(
            .icon = icon_wall, .variant = ui_btn_rail, .toggle = true,
            .badge_cmd = false, .cmd = gl_key);
    b.w.r = make_rect(0, 0, ui_rail_btn_sz, ui_rail_btn_sz);

    locus_cleanup(image_free) struct image img_nobadge = {0};
    locus_cleanup(image_free) struct image img_badge = {0};
    locus_cleanup(image_free) struct image img_checked = {0};
    locus_cleanup(image_free) struct image img_mod = {0};
    locus_cleanup(image_free) struct image img_fn = {0};
    locus_cleanup(image_free) struct image img_nil = {0};

    require(button_render_to_target(&b, rt, &img_nobadge));

    b.badge_cmd = true;
    require(button_render_to_target(&b, rt, &img_badge));
    expect_gt(button_diff_bottom_right(&img_nobadge, &img_badge), 0U);

    ui_button_set_checked(&b, true);
    require(button_render_to_target(&b, rt, &img_checked));
    expect_gt(button_diff_bottom_right(&img_badge, &img_checked), 0U);
    ui_button_set_checked(&b, false);

    b.w.cmd = gl_mod;
    require(button_render_to_target(&b, rt, &img_mod));
    expect_eq(button_diff_bottom_right(&img_nobadge, &img_mod), 0U);

    b.w.cmd = gl_fn;
    require(button_render_to_target(&b, rt, &img_fn));
    expect_eq(button_diff_bottom_right(&img_nobadge, &img_fn), 0U);

    b.w.cmd = ui_cmd_nil;
    require(button_render_to_target(&b, rt, &img_nil));
    expect_eq(button_diff_bottom_right(&img_nobadge, &img_nil), 0U);

    ui_button_free(&b);
    render_target_free(rt);
    ui_close();
    engine_close();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case button_tests[] = {
    test_case(button_create_and_variants),
    test_case(button_pointer_capture),
    test_case(button_toggle),
    test_case(button_keyboard_activation),
    test_case(button_proportional),
    test_case(button_rail_and_badge),
};
