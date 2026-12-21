/* dropdown_test.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static const struct ui_dropdown_item dropdown_sample_items[] = {
    { .id = 1, .text = "Linear", .icon = icon_line },
    { .id = 2, .text = "Inverse Square", .icon = icon_light },
    { .id = 3, .text = "Disabled Opt", .disabled = true },
};

static void dropdown_type_str(const char *s)
{
    for (const unsigned char *p = (const unsigned char *) s; *p; ++p)
        ev_inject_text((uint32_t) *p);
    ui_overlay_event();
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_dropdown_static_and_dynamic(void)
{
    ui_test_begin();

    // Borrowed static slice -> zero dynamic allocations.
    struct ui_dropdown dd = ui_dropdown(
            .items = dropdown_sample_items,
            .len = array_len(dropdown_sample_items),
            .selected = 1,
            .placeholder = "Choose...",
            .id = "falloff");
    expect(dd.w.tabbable);
    expect_null(dd.dyn.v);
    expect_eq(dd.w.size.h, ui_ctrl_h);
    expect_eq(ui_dropdown_selected(&dd), 1);

    expect(ui_dropdown_select(&dd, 2));
    expect_eq(ui_dropdown_selected(&dd), 2);
    expect(!ui_dropdown_select(&dd, 999));
    expect_eq(ui_dropdown_selected(&dd), 0);

    // Dynamic clear + add reuses capacity cleanly.
    ui_dropdown_clear(&dd);
    expect_eq(ui_dropdown_selected(&dd), 0);
    ui_dropdown_add(&dd, (struct ui_dropdown_item) { .id = 10, .text = "Locus (*.locus)" });
    ui_dropdown_add(&dd, (struct ui_dropdown_item) { .id = 20, .text = "PNG (*.png)" });
    expect(ui_dropdown_select(&dd, 20));
    expect_eq(ui_dropdown_selected(&dd), 20);

    size_t old_cap = dd.dyn.cap;
    ui_dropdown_clear(&dd);
    ui_dropdown_add(&dd, (struct ui_dropdown_item) { .id = 30, .text = "All (*)" });
    expect_eq(dd.dyn.cap, old_cap);
    expect(ui_dropdown_select(&dd, 30));

    dd.w.r = make_rect(10, 10, 180, dd.w.size.h);
    ui_dropdown_render(&dd);
    ui_widget_disable(&dd);
    ui_dropdown_render(&dd);
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    ui_dropdown_free(&dd);
    ui_test_end();
}

static void t_dropdown_click_and_select(void)
{
    ui_test_begin();

    struct ui_dropdown dd = ui_dropdown(
            .items = dropdown_sample_items,
            .len = array_len(dropdown_sample_items),
            .selected = 1);
    dd.w.r = make_rect(20, 40, 160, dd.w.size.h);

    struct pos trig = make_pos(dd.w.x + dd.w.w / 2, dd.w.y + dd.w.h / 2);
    ev_inject_mouse(trig, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect(!ui_dropdown_event(&dd));
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect(!ui_dropdown_event(&dd));
    expect(ui_menu_is_open(&dd));

    // Menu anchored directly below trigger with at least trigger width.
    struct rect mr = ui_menu_rect(0);
    expect_eq(mr.x, dd.w.x);
    expect_eq(mr.y, dd.w.y + dd.w.h);
    expect_ge(mr.w, dd.w.w);

    ui_dropdown_render(&dd);
    ui_overlay_render();
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    // Click second item (Inverse Square, id 2).
    unit row1_y = mr.y + ui_st.menu.pad.h + ui_st.menu.row.h + ui_st.menu.row.h / 2;
    ev_inject_mouse(make_pos(mr.x + mr.w / 2, row1_y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_menu_is_open(nullptr));
    expect(ui_dropdown_event(&dd));
    expect_eq(ui_dropdown_selected(&dd), 2);
    expect(!ui_dropdown_event(&dd));

    // Selecting the already-selected item returns false.
    ev_inject_mouse(trig, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_dropdown_event(&dd);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_dropdown_event(&dd);
    expect(ui_menu_is_open(&dd));
    ev_inject_mouse(make_pos(mr.x + mr.w / 2, row1_y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_dropdown_event(&dd));
    expect_eq(ui_dropdown_selected(&dd), 2);

    ui_dropdown_free(&dd);
    ui_test_end();
}

static void t_dropdown_keyboard_and_disabled(void)
{
    ui_test_begin();

    struct ui_dropdown dd = ui_dropdown(
            .items = dropdown_sample_items,
            .len = array_len(dropdown_sample_items),
            .selected = 2);
    dd.w.r = make_rect(20, 1050, 160, dd.w.size.h);

    ui_focus_acquire(nullptr, &dd.w);

    // Down arrow opens anchored above when near bottom edge of 1080p.
    ev_inject_key(ev_key_down, ev_state_down, ev_mods_nil);
    expect(!ui_dropdown_event(&dd));
    expect(ui_menu_is_open(&dd));
    struct rect mr = ui_menu_rect(0);
    expect_le(mr.y + mr.h, dd.w.y);

    // Down -> item 0 (id 1), Return -> selects id 1.
    ev_inject_key(ev_key_down, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(ui_dropdown_event(&dd));
    expect_eq(ui_dropdown_selected(&dd), 1);

    // Outside click dismisses without changing selection.
    ev_inject_key(ev_key_space, ev_state_down, ev_mods_nil);
    expect(!ui_dropdown_event(&dd));
    expect(ui_menu_is_open(&dd));
    ev_inject_mouse(make_pos(5, 5), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_menu_is_open(nullptr));
    expect(!ui_dropdown_event(&dd));
    expect_eq(ui_dropdown_selected(&dd), 1);

    // Disabled dropdown ignores clicks and keys.
    ui_widget_disable(&dd);
    ev_inject_mouse(make_pos(dd.w.x + 10, dd.w.y + 10), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect(!ui_dropdown_event(&dd));
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect(!ui_dropdown_event(&dd));
    expect(!ui_menu_is_open(nullptr));

    ui_dropdown_free(&dd);
    ui_test_end();
}

static void t_dropdown_tall_scroll_and_checked(void)
{
    ui_test_begin();

    struct ui_dropdown dd = ui_dropdown(.id = "tall_dd");
    for (size_t i = 0; i < 80; ++i) {
        char buf[32] = {0};
        snprintf(buf, sizeof(buf), "Option %02zu", i + 1);
        ui_dropdown_add(&dd, (struct ui_dropdown_item) {
            .id = (uint64_t) (i + 1),
            .text = buf,
        });
    }
    expect(ui_dropdown_select(&dd, 65));
    dd.w.r = make_rect(20, 40, 180, dd.w.size.h);

    // Open below trigger: clamped <= 360, checked item 65 scrolled to bottom row of popup.
    struct pos trig = make_pos(dd.w.x + dd.w.w / 2, dd.w.y + dd.w.h / 2);
    ev_inject_mouse(trig, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_dropdown_event(&dd);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_dropdown_event(&dd);
    expect(ui_menu_is_open(&dd));

    struct rect mr = ui_menu_rect(0);
    expect_le(mr.h, 360);
    expect_eq(mr.y, dd.w.y + dd.w.h);
    expect_le(mr.y + mr.h, engine_area().h);

    ui_dropdown_render(&dd);
    ui_overlay_render();
    ui_test_check_render_flush(test_loc_here());

    // Row above bottom row should be option 64 (auto-scroll placed 65 at bottom).
    unit row_above_bot = mr.y + mr.h - ui_st.menu.pad.h - ui_st.menu.row.h - ui_st.menu.row.h / 2;
    ev_inject_mouse(make_pos(mr.x + 30, row_above_bot), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(ui_dropdown_event(&dd));
    expect_eq(ui_dropdown_selected(&dd), 64U);

    // Re-open near bottom edge -> flips above trigger and clamps height; Home selects 1.
    dd.w.r = make_rect(20, 1050, 180, dd.w.size.h);
    ui_focus_acquire(nullptr, &dd.w);
    ev_inject_key(ev_key_down, ev_state_down, ev_mods_nil);
    (void) ui_dropdown_event(&dd);
    expect(ui_menu_is_open(&dd));

    mr = ui_menu_rect(0);
    expect_le(mr.h, 360);
    expect_le(mr.y + mr.h, dd.w.y);

    ev_inject_key(ev_key_home, ev_state_down, ev_mods_nil);
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(ui_dropdown_event(&dd));
    expect_eq(ui_dropdown_selected(&dd), 1U);

    // Re-open and End -> Return selects 80.
    ev_inject_key(ev_key_down, ev_state_down, ev_mods_nil);
    (void) ui_dropdown_event(&dd);
    expect(ui_menu_is_open(&dd));
    ev_inject_key(ev_key_end, ev_state_down, ev_mods_nil);
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(ui_dropdown_event(&dd));
    expect_eq(ui_dropdown_selected(&dd), 80U);

    ui_dropdown_free(&dd);
    ui_test_end();
}

static void t_dropdown_searchable(void)
{
    ui_test_begin();

    static const struct ui_dropdown_item items[] = {
        { .id = 1, .text = "All Packs" },
        { .id = 2, .text = "Core Pack" },
        { .id = 3, .text = "Dungeon Props" },
        { .id = 4, .text = "Tavern Set" },
        { .id = 5, .text = "Disabled Core", .disabled = true },
    };

    struct ui_dropdown dd = ui_dropdown(
            .items = items,
            .len = array_len(items),
            .selected = 1,
            .searchable = true);
    dd.w.r = make_rect(20, 40, 180, dd.w.size.h);

    struct pos trig = make_pos(dd.w.x + dd.w.w / 2, dd.w.y + dd.w.h / 2);

    // Open searchable dropdown, type case-insensitive substring, press Return -> selects match.
    ev_inject_mouse(trig, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_dropdown_event(&dd);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_dropdown_event(&dd);
    expect(ui_menu_is_open(&dd));
    expect(ui_focus_is_text_input());

    dropdown_type_str("DUNGEON");
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_menu_is_open(nullptr));
    expect(ui_dropdown_event(&dd));
    expect_eq(ui_dropdown_selected(&dd), 3U);

    // Re-open, type query containing a space, click filtered row below search box.
    ev_inject_mouse(trig, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_dropdown_event(&dd);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_dropdown_event(&dd);
    expect(ui_menu_is_open(&dd));

    dropdown_type_str("tavern set");
    expect(ui_menu_is_open(&dd));
    struct rect mr = ui_menu_rect(0);
    unit list_top = mr.y + ui_st.menu.pad.h + ui_st.input.base.height + ui_gap_xs;
    ev_inject_mouse(make_pos(mr.x + mr.w / 2, list_top + ui_st.menu.row.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_menu_is_open(nullptr));
    expect(ui_dropdown_event(&dd));
    expect_eq(ui_dropdown_selected(&dd), 4U);

    // Re-open, type non-matching query -> renders "No matches", Escape dismisses cleanly.
    ev_inject_mouse(trig, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_dropdown_event(&dd);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_dropdown_event(&dd);
    expect(ui_menu_is_open(&dd));

    dropdown_type_str("zzzz");
    ui_dropdown_render(&dd);
    ui_overlay_render();
    ui_test_check_render_flush(test_loc_here());

    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(ui_menu_is_open(&dd));

    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_menu_is_open(nullptr));
    expect(!ui_dropdown_event(&dd));
    expect_eq(ui_dropdown_selected(&dd), 4U);

    ui_dropdown_free(&dd);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case dropdown_tests[] = {
    test_case(dropdown_static_and_dynamic),
    test_case(dropdown_click_and_select),
    test_case(dropdown_keyboard_and_disabled),
    test_case(dropdown_tall_scroll_and_checked),
    test_case(dropdown_searchable),
};
