/* menu_test.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void menu_build_sample(const void *owner, struct pos pos, bool checked, bool radio)
{
    ui_menu_begin(nullptr, owner, pos);
    ui_menu_item(10, .text = "Cut", .icon = icon_copy,
                 .shortcut = make_ui_shortcut('x', ev_mods_ctrl));
    ui_menu_sep();
    ui_menu_item(11, .text = "Locked", .disabled = true);
    ui_menu_item(12, .text = "Grid", .checked = checked, .radio = radio,
                 .shortcut = make_ui_shortcut('g', ev_mods_nil));
    if (ui_menu_sub_begin("Arrange", icon_layers)) {
        ui_menu_item(20, .text = "Bring Forward");
        ui_menu_item(21, .text = "Disabled Sub", .disabled = true);
        ui_menu_item(22, .text = "Send Backward");
        ui_menu_sub_end();
    }
    ui_menu_sep();
    ui_menu_item(13, .text = "Delete", .icon = icon_trash, .danger = true,
                 .shortcut = make_ui_shortcut(ev_key_delete, ev_mods_nil));
    ui_menu_open();
}

static struct pos menu_row_center(struct rect pane, size_t row_ix, size_t seps_before)
{
    unit y = pane.y + ui_st.menu.pad.h
        + (unit) row_ix * ui_st.menu.row.h
        + (unit) seps_before * ui_st.menu.sep.h
        + ui_st.menu.row.h / 2;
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
    expect_eq(ui_menu_poll(&owner_a), 0);

    // Clicking danger item (row 4 after 2 seps) activates id 13 and closes menu.
    struct pos del_pos = menu_row_center(r0, 4, 2);
    ev_inject_mouse(del_pos, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_menu_is_open(nullptr));
    expect_eq(ui_menu_poll(&owner_b), 0);
    expect_eq(ui_menu_poll(&owner_a), 13);
    expect_eq(ui_menu_poll(&owner_a), 0);

    // Outside click dismisses without producing a result.
    menu_build_sample(&owner_a, make_pos(40, 40), true, true);
    expect(ui_menu_is_open(&owner_a));
    ev_inject_mouse(make_pos(10, 10), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_menu_is_open(nullptr));
    expect_eq(ui_menu_poll(&owner_a), 0);

    // Escape dismisses without producing a result.
    menu_build_sample(&owner_a, make_pos(40, 40), false, true);
    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_menu_is_open(nullptr));
    expect_eq(ui_menu_poll(&owner_a), 0);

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
    expect_eq(ui_menu_poll(&owner), 22);

    ui_test_end();
}

static void t_menu_depth_cap_hover_and_clamping(void)
{
    ui_test_begin();

    int owner = 1;
    // Open near right edge of 1920x1080 so submenu flips to the left.
    ui_menu_begin(nullptr, &owner, make_pos(1880, 40));
    ui_menu_item(1, .text = "Top");
    expect(ui_menu_sub_begin("L1", icon_nil));
    expect(ui_menu_sub_begin("L2", icon_nil));
    expect(ui_menu_sub_begin("L3", icon_nil));
    expect(!ui_menu_sub_begin("L4_over", icon_nil));
    ui_menu_item(42, .text = "Deep Leaf");
    ui_menu_sub_end();
    ui_menu_sub_end();
    ui_menu_sub_end();
    ui_menu_open();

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
    expect_eq(ui_menu_poll(&owner), 42);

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

static void menu_build_tall(const void *owner, struct pos pos, size_t count, size_t checked_ix)
{
    ui_menu_begin(nullptr, owner, pos);
    for (size_t i = 0; i < count; ++i) {
        char buf[32] = {0};
        snprintf(buf, sizeof(buf), "Item %02zu", i + 1);
        ui_menu_item((uint64_t) (i + 1), .text = buf, .checked = (i == checked_ix));
    }
    ui_menu_open();
}

static void t_menu_scrollable_wheel_drag_and_keys(void)
{
    ui_test_begin();

    int owner = 1;
    // Measure a short menu with the same label width to verify scrollbar width reservation.
    menu_build_tall(&owner, make_pos(40, 40), 3, SIZE_MAX);
    struct rect r_short = ui_menu_rect(0);
    ui_menu_close_popup();

    // 80-item menu clamps height <= 360 and widens by scrollbar track width.
    menu_build_tall(&owner, make_pos(40, 40), 80, SIZE_MAX);
    struct rect r0 = ui_menu_rect(0);
    expect_le(r0.h, 360);
    expect_lt(r0.h, 80 * ui_st.menu.row.h);
    expect_eq(r0.w, r_short.w + ui_scroll_w + ui_st.scroll.pad * 2);

    ui_overlay_render();
    ui_test_check_render_flush(test_loc_here());

    // Wheel down scrolls rows so clicking row 0 activates an item > 1.
    ev_inject_mouse(make_pos(r0.x + 30, r0.y + 30), true);
    ev_inject_scroll(0.0, -5.0);
    ui_overlay_event();
    expect(ui_menu_is_open(&owner));

    unit row0_y = r0.y + ui_st.menu.pad.h + ui_st.menu.row.h / 2;
    ev_inject_mouse(make_pos(r0.x + 30, row0_y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_menu_is_open(nullptr));
    uint64_t wheeled_id = ui_menu_poll(&owner);
    expect_gt(wheeled_id, 5U);

    // Thumb drag scrolls to bottom without activating/dismissing; clicking row 0 picks near end.
    menu_build_tall(&owner, make_pos(40, 40), 80, SIZE_MAX);
    r0 = ui_menu_rect(0);
    unit sb_x = r0.x + r0.w - ui_st.menu.pad.w - ui_st.scroll.pad - ui_scroll_w / 2;
    ev_inject_mouse(make_pos(sb_x, r0.y + ui_st.menu.pad.h + 4), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(ui_menu_is_open(&owner));
    expect(ui_capture_any());
    const struct ui_scroll *sc = (const struct ui_scroll *) ui_capture_widget();
    require_not_null(sc);
    expect(sc->y.show);

    ev_inject_mouse(make_pos(sb_x + 40, r0.y + r0.h - ui_st.menu.pad.h - 4), true);
    ui_overlay_event();
    expect(ui_menu_is_open(&owner));
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    ui_overlay_event();
    expect(ui_menu_is_open(&owner));
    expect(!ui_capture_any());

    ev_inject_mouse(make_pos(r0.x + 30, row0_y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_menu_is_open(nullptr));
    expect_gt(ui_menu_poll(&owner), 60U);

    // Keyboard navigation: Down, PageDown, End, Home.
    menu_build_tall(&owner, make_pos(40, 40), 80, SIZE_MAX);
    ev_inject_key(ev_key_down, ev_state_down, ev_mods_nil);
    ev_inject_key(ev_key_page_down, ev_state_down, ev_mods_nil);
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect_gt(ui_menu_poll(&owner), 10U);

    menu_build_tall(&owner, make_pos(40, 40), 80, SIZE_MAX);
    ev_inject_key(ev_key_end, ev_state_down, ev_mods_nil);
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect_eq(ui_menu_poll(&owner), 80U);

    menu_build_tall(&owner, make_pos(40, 40), 80, SIZE_MAX);
    ev_inject_key(ev_key_end, ev_state_down, ev_mods_nil);
    ev_inject_key(ev_key_home, ev_state_down, ev_mods_nil);
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect_eq(ui_menu_poll(&owner), 1U);

    // Checked item (60) auto-scrolls into view on open (bottom row of viewport).
    menu_build_tall(&owner, make_pos(40, 40), 80, 59);
    r0 = ui_menu_rect(0);
    unit bot_row_y = r0.y + r0.h - ui_st.menu.pad.h - ui_st.menu.row.h / 2;
    ev_inject_mouse(make_pos(r0.x + 30, bot_row_y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect_eq(ui_menu_poll(&owner), 60U);

    ui_test_end();
}

static void t_menu_small_viewport_and_scrolled_submenu(void)
{
    engine_test_init(make_rect(0, 0, 320, 200));
    ev_inject_reset();
    ui_init();

    int owner = 1;
    ui_menu_begin(nullptr, &owner, make_pos(10, 10));
    for (size_t i = 0; i < 30; ++i) {
        if (i == 20 && ui_menu_sub_begin("Sub21", icon_nil)) {
            ui_menu_item(999, .text = "Leaf");
            ui_menu_sub_end();
        }
        else {
            char buf[24] = {0};
            snprintf(buf, sizeof(buf), "Row %02zu", i + 1);
            ui_menu_item((uint64_t) (i + 1), .text = buf);
        }
    }
    ui_menu_open();

    struct rect r0 = ui_menu_rect(0);
    expect_gt(r0.h, 0);
    expect_le(r0.y + r0.h, 200);

    // Navigate to item 21 (Sub21) and open submenu; submenu stays clamped in 320x200.
    for (size_t i = 0; i < 21; ++i)
        ev_inject_key(ev_key_down, ev_state_down, ev_mods_nil);
    ev_inject_key(ev_key_right, ev_state_down, ev_mods_nil);
    ui_overlay_event();

    struct rect r1 = ui_menu_rect(1);
    expect_gt(r1.w, 0);
    expect_ge(r1.y, 0);
    expect_le(r1.y + r1.h, 200);

    ui_overlay_render();
    ui_test_check_render_flush(test_loc_here());

    ui_close();
    ev_inject_reset();
    engine_test_close();
}

static void t_menu_submenu_drag_capture_release(void)
{
    ui_test_begin();

    int owner = 1;
    ui_menu_begin(nullptr, &owner, make_pos(40, 40));
    if (ui_menu_sub_begin("LongSub", icon_nil)) {
        for (size_t i = 0; i < 40; ++i) {
            char buf[24] = {0};
            snprintf(buf, sizeof(buf), "Sub %02zu", i + 1);
            ui_menu_item((uint64_t) (i + 1), .text = buf);
        }
        ui_menu_sub_end();
    }
    ui_menu_open();

    // Open scrollable submenu pane 1 via keyboard.
    ev_inject_key(ev_key_down, ev_state_down, ev_mods_nil);
    ev_inject_key(ev_key_right, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    struct rect r1 = ui_menu_rect(1);
    require(expect_gt(r1.w, 0));

    // Start dragging submenu pane 1's scrollbar thumb.
    unit sb_x = r1.x + r1.w - ui_st.menu.pad.w - ui_st.scroll.pad - ui_scroll_w / 2;
    ev_inject_mouse(make_pos(sb_x, r1.y + ui_st.menu.pad.h + 4), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    require(expect(ui_capture_any()));

    // Pressing Left closes submenu pane 1 and must release its scrollbar capture.
    ev_inject_key(ev_key_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(ui_menu_is_open(&owner));
    expect(rect_is_nil(ui_menu_rect(1)));
    expect(!ui_capture_any());

    ui_menu_close_popup();
    ui_test_end();
}

static void t_menu_overlapping_submenu_zorder(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(180, 120),
        .no_msaa = true,
    })));
    ui_init();

    int owner = 1;
    ui_menu_begin(nullptr, &owner, make_pos(4, 4));
    if (ui_menu_sub_begin("Parent Submenu", icon_nil)) {
        ui_menu_item(1, .text = "A");
        ui_menu_item(2, .text = "B");
        ui_menu_sub_end();
    }
    ui_menu_item(10, .text = "Parent Wide Item");
    ui_menu_open();

    // Hover Row 0 of parent -> parent draws row_hover on layer +1, submenu has no hovered row.
    struct rect r0 = ui_menu_rect(0);
    ev_inject_mouse(menu_row_center(r0, 0, 0), true);
    ui_overlay_event();

    struct rect r1 = ui_menu_rect(1);
    struct rect ov = rect_intersect(r0, r1);
    require(expect_gt(ov.w, 20));
    require(expect_gt(ov.h, 20));

    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(180, 120),
    });
    require_not_null(rt);
    render_target_begin(rt, rgba_black());
    ui_overlay_render();
    render_target_end();
    locus_cleanup(image_free) struct image img = render_target_read(rt);
    render_target_free(rt);
    require(!image_is_nil(img));

    // Sample inside the overlap on parent's hovered Row 0, right of submenu's "A" label.
    unit sx = ov.x + ov.w - ui_st.menu.pad.w - 4;
    unit sy = r0.y + ui_st.menu.pad.h + ui_st.menu.row.h / 2;
    require(expect(sx >= ov.x && sx < ov.x + ov.w && sy >= ov.y && sy < ov.y + ov.h));
    struct rgba px = img.px[(size_t) sy * img.w + (size_t) sx];
    struct rgba bg = ui_st.menu.bg;
    struct rgba hov = ui_st.menu.row.hover;
    expect(!rgba_eq(bg, hov));
    expect_le(abs((int) px.r - (int) bg.r), 2);
    expect_le(abs((int) px.g - (int) bg.g), 2);
    expect_le(abs((int) px.b - (int) bg.b), 2);

    ui_menu_close_popup();
    ui_close();
    engine_close();
}

static void menu_type_str(const char *s)
{
    for (const unsigned char *p = (const unsigned char *) s; *p; ++p)
        ev_inject_text((uint32_t) *p);
    ui_overlay_event();
}

static void menu_open_searchable_sample(const void *owner)
{
    ui_menu_begin(nullptr, owner, make_pos(40, 40));
    ui_menu_set_searchable(true);
    ui_menu_item(1, .text = "Core Pack");
    ui_menu_item(2, .text = "Tavern Props");
    ui_menu_sep();
    ui_menu_item(3, .text = "Disabled Core", .disabled = true);
    ui_menu_item(4, .text = "Zeta Pack");
    ui_menu_item(5, .text = "Alpha Core");
    ui_menu_open();
}

static void t_menu_searchable_filter_and_keys(void)
{
    ui_test_begin();

    int owner = 1;
    menu_open_searchable_sample(&owner);
    expect(ui_menu_is_open(&owner));
    expect(ui_focus_is_text_input());

    struct rect r0 = ui_menu_rect(0);
    expect_ge(r0.w, 160);
    ui_overlay_render();
    ui_test_check_render_flush(test_loc_here());

    // Case-insensitive substring "core" matches Core Pack (1) and Alpha Core (5), skipping disabled (3).
    menu_type_str("CoRe");
    ev_inject_key(ev_key_down, ev_state_down, ev_mods_nil);
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_menu_is_open(nullptr));
    expect_eq(ui_menu_poll(&owner), 5U);

    // Space in query types into search box (does not activate menu); Return picks match.
    menu_open_searchable_sample(&owner);
    menu_type_str("tavern");
    ev_inject_key(ev_key_space, ev_state_down, ev_mods_nil);
    ev_inject_text(' ');
    ui_overlay_event();
    expect(ui_menu_is_open(&owner));
    menu_type_str("props");
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_menu_is_open(nullptr));
    expect_eq(ui_menu_poll(&owner), 2U);

    // Zero matches -> renders "No matches", Return stays open, Backspace restores all items.
    menu_open_searchable_sample(&owner);
    menu_type_str("zzzz");
    ui_overlay_render();
    ui_test_check_render_flush(test_loc_here());

    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(ui_menu_is_open(&owner));

    for (int i = 0; i < 4; ++i)
        ev_inject_key(ev_key_backspace, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    r0 = ui_menu_rect(0);
    unit list_top = r0.y + ui_st.menu.pad.h + ui_st.input.base.height + ui_gap_xs;
    ev_inject_mouse(make_pos(r0.x + r0.w / 2, list_top + ui_st.menu.row.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_menu_is_open(nullptr));
    expect_eq(ui_menu_poll(&owner), 1U);

    // Clicking filtered item selects it; Escape closes without result.
    menu_open_searchable_sample(&owner);
    menu_type_str("zeta");
    r0 = ui_menu_rect(0);
    list_top = r0.y + ui_st.menu.pad.h + ui_st.input.base.height + ui_gap_xs;
    ev_inject_mouse(make_pos(r0.x + r0.w / 2, list_top + ui_st.menu.row.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_menu_is_open(nullptr));
    expect_eq(ui_menu_poll(&owner), 4U);

    menu_open_searchable_sample(&owner);
    menu_type_str("pack");
    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_menu_is_open(nullptr));
    expect_eq(ui_menu_poll(&owner), 0U);
    expect_null(ui_focus_element());
    expect_null(ui_focus_panel());

    ui_test_end();
}

static void t_menu_searchable_drag_focus_and_submenu(void)
{
    ui_test_begin();

    int owner = 1;

    // 1. Panel-less focused widget is restored when searchable menu closes.
    struct ui_input standalone = ui_input(.placeholder = "Standalone");
    standalone.w.r = make_rect(10, 10, 120, 28);
    ui_focus_acquire(nullptr, &standalone);
    expect_eq(ui_focus_element(), &standalone);
    expect_null(ui_focus_panel());

    // Tall searchable menu so scrollbar is active; drag scrollbar outside pane & release.
    ui_menu_begin(nullptr, &owner, make_pos(40, 40));
    ui_menu_set_searchable(true);
    for (size_t i = 0; i < 40; ++i) {
        char buf[32] = {0};
        snprintf(buf, sizeof(buf), "Entry %02zu", i + 1);
        ui_menu_item((uint64_t) (i + 1), .text = buf);
    }
    ui_menu_open();
    expect(ui_menu_is_open(&owner));
    expect(ui_focus_is_text_input());

    struct rect r0 = ui_menu_rect(0);
    unit list_top = r0.y + ui_st.menu.pad.h + ui_st.input.base.height + ui_gap_xs;
    unit sb_x = r0.x + r0.w - ui_st.menu.pad.w - ui_st.scroll.pad - ui_scroll_w / 2;

    ev_inject_mouse(make_pos(sb_x, list_top + 6), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(ui_capture_any());

    // Drag outside pane and release LMB -> search input MUST re-acquire focus!
    ev_inject_mouse(make_pos(r0.x + r0.w + 80, r0.y + r0.h - 10), true);
    ui_overlay_event();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    ui_overlay_event();
    expect(ui_menu_is_open(&owner));
    expect(!ui_capture_any());
    expect(ui_focus_is_text_input());

    // Typing still filters after drag-release outside pane.
    menu_type_str("Entry 39");
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_menu_is_open(nullptr));
    expect_eq(ui_menu_poll(&owner), 39U);

    // Panel-less standalone widget regained focus cleanly!
    expect_eq(ui_focus_element(), &standalone);
    expect_null(ui_focus_panel());

    // 2. Freeing panel-less widget while menu is open does not UAF or leave stale focus.
    ui_menu_begin(nullptr, &owner, make_pos(40, 40));
    ui_menu_set_searchable(true);
    ui_menu_item(1, .text = "One");
    ui_menu_open();
    ui_input_free(&standalone);
    ui_menu_close_popup();
    expect_null(ui_focus_element());
    expect_null(ui_focus_panel());

    // 3. Searchable menu with open submenu routes Up/Down/Return to deepest open pane.
    ui_menu_begin(nullptr, &owner, make_pos(40, 40));
    ui_menu_set_searchable(true);
    ui_menu_item(1, .text = "Top Action");
    require(ui_menu_sub_begin("More", icon_nil));
    ui_menu_item(101, .text = "Sub First");
    ui_menu_item(102, .text = "Sub Second");
    ui_menu_sub_end();
    ui_menu_open();

    r0 = ui_menu_rect(0);
    list_top = r0.y + ui_st.menu.pad.h + ui_st.input.base.height + ui_gap_xs;
    ev_inject_mouse(make_pos(r0.x + r0.w / 2, list_top + ui_st.menu.row.h + ui_st.menu.row.h / 2), true);
    ui_overlay_event();
    expect_gt(ui_menu_rect(1).w, 0);

    // Down selects Sub First -> Down selects Sub Second -> Return activates 102.
    ev_inject_key(ev_key_down, ev_state_down, ev_mods_nil);
    ev_inject_key(ev_key_down, ev_state_down, ev_mods_nil);
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_menu_is_open(nullptr));
    expect_eq(ui_menu_poll(&owner), 102U);

    ui_test_end();
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

static constexpr size_t menu_fuzz_item_cap = 256;

struct menu_fuzz_item
{
    uint64_t id;
    bool disabled;
};

struct menu_fuzz_state
{
    int owner_a;
    int owner_b;
    const void *cur_owner;
    uint64_t next_id;
    struct menu_fuzz_item items[menu_fuzz_item_cap];
    size_t item_len;
};

static void menu_fuzz_check_polled(
        struct test_loc loc, const struct menu_fuzz_state *s, uint64_t id)
{
    if (!id) return;
    test_scope_push(loc, "polled_id=%lu item_len=%zu", id, s->item_len);
    expect(!ui_menu_is_open(nullptr));
    bool found = false;
    bool disabled = true;
    for (size_t i = 0; i < s->item_len; ++i) {
        if (s->items[i].id == id) {
            found = true;
            disabled = s->items[i].disabled;
            break;
        }
    }
    expect(found);
    expect(!disabled);
    test_scope_pop();
}

static void menu_fuzz_check_invariants(
        struct test_loc loc, const struct menu_fuzz_state *s)
{
    bool any_open = ui_menu_is_open(nullptr);
    test_scope_push(loc, "open=%d owner_a=%d owner_b=%d",
                    any_open, ui_menu_is_open(&s->owner_a), ui_menu_is_open(&s->owner_b));

    ui_test_check_globals(loc);

    struct rect vp = engine_area();
    if (!any_open) {
        expect(!ui_menu_is_open(&s->owner_a));
        expect(!ui_menu_is_open(&s->owner_b));
        expect(!ui_overlay_active());
        for (size_t d = 0; d < ui_menu_depth_cap; ++d)
            expect(rect_is_nil(ui_menu_rect(d)));
    }
    else {
        expect(ui_overlay_active());
        expect(ui_menu_is_open(&s->owner_a) != ui_menu_is_open(&s->owner_b));

        bool seen_nil = false;
        for (size_t d = 0; d < ui_menu_depth_cap; ++d) {
            struct rect r = ui_menu_rect(d);
            if (rect_is_nil(r)) {
                seen_nil = true;
                expect_gt(d, 0U);
            }
            else {
                expect(!seen_nil);
                expect_gt(r.w, 0);
                expect_gt(r.h, 0);
                expect_ge(r.x, vp.x);
                expect_ge(r.y, vp.y);
                expect_le(r.x + r.w, vp.x + vp.w);
                expect_le(r.y + r.h, vp.y + vp.h);
            }
        }
        expect(rect_is_nil(ui_menu_rect(ui_menu_depth_cap)));
    }

    test_scope_pop();
}

static void menu_fuzz_populate(
        struct test_fuzz *fz, struct menu_fuzz_state *s, size_t depth)
{
    static constexpr enum icon_id icons[] = {
        icon_nil, icon_copy, icon_layers, icon_trash, icon_folder,
    };
    static constexpr uint16_t sc_keys[] = {
        0, 'a', 'c', 'g', 'x', ev_key_delete, ev_key_backspace,
    };

    size_t count = test_fuzz_range(fz, 0, depth == 0 ? 8 : 5);
    for (size_t i = 0; i < count; ++i) {
        uint32_t kind = (uint32_t) test_fuzz_range(fz, 0, 5);
        if (kind == 0) {
            ui_menu_sep();
            continue;
        }
        if (kind == 1 && depth <= ui_menu_depth_cap) {
            char label[20] = {0};
            test_fuzz_ascii(fz, label, sizeof(label));
            bool ok = ui_menu_sub_begin(
                    label[0] ? label : "Sub",
                    icons[test_fuzz_index(fz, array_len(icons))]);
            if (depth + 1 >= ui_menu_depth_cap) {
                expect(!ok);
            }
            else if (ok) {
                menu_fuzz_populate(fz, s, depth + 1);
                ui_menu_sub_end();
            }
            continue;
        }

        char text[28] = {0};
        if (test_fuzz_chance(fz, 4, 5))
            test_fuzz_utf8(fz, text, sizeof(text), false);

        uint16_t key = sc_keys[test_fuzz_index(fz, array_len(sc_keys))];
        enum ev_mods mods = ev_mods_nil;
        if (key && test_fuzz_bool(fz)) mods |= ev_mods_ctrl;
        if (key && test_fuzz_chance(fz, 1, 3)) mods |= ev_mods_shift;

        uint64_t id = ++s->next_id;
        bool disabled = test_fuzz_chance(fz, 1, 5);
        ui_menu_add(id, (struct ui_menu_item_opts) {
            .text = text,
            .icon = icons[test_fuzz_index(fz, array_len(icons))],
            .shortcut = key ? make_ui_shortcut(key, mods) : ui_shortcut_nil(),
            .disabled = disabled,
            .checked = test_fuzz_chance(fz, 1, 5),
            .radio = test_fuzz_chance(fz, 1, 6),
            .danger = test_fuzz_chance(fz, 1, 6),
        });
        if (s->item_len < menu_fuzz_item_cap) {
            s->items[s->item_len++] = (struct menu_fuzz_item) {
                .id = id,
                .disabled = disabled,
            };
        }
    }
}

static void menu_fuzz_op_open(struct test_fuzz *fz, struct menu_fuzz_state *s)
{
    const void *owner = test_fuzz_bool(fz) ? &s->owner_a : &s->owner_b;
    s->cur_owner = owner;
    s->item_len = 0;

    struct rect vp = engine_area();
    if (test_fuzz_bool(fz)) {
        unit x = (unit) test_fuzz_irange(fz, -20, vp.w + 20);
        unit y = (unit) test_fuzz_irange(fz, -20, vp.h + 20);
        ui_menu_begin(nullptr, owner, make_pos(x, y));
    }
    else {
        struct rect anchor = make_rect(
                (unit) test_fuzz_irange(fz, -10, vp.w + 10),
                (unit) test_fuzz_irange(fz, -10, vp.h + 10),
                (unit) test_fuzz_range(fz, 0, 240),
                (unit) test_fuzz_range(fz, 0, 60));
        unit min_w = (unit) test_fuzz_range(fz, 0, 300);
        ui_menu_begin_anchored(nullptr, owner, anchor, min_w, test_fuzz_bool(fz));
    }

    if (test_fuzz_chance(fz, 1, 3))
        ui_menu_set_searchable(true);
    menu_fuzz_populate(fz, s, 0);
    ui_menu_open();
}

static struct pos menu_fuzz_pick_pos(struct test_fuzz *fz)
{
    size_t open_d = 0;
    while (open_d < ui_menu_depth_cap && !rect_is_nil(ui_menu_rect(open_d)))
        open_d++;

    if (open_d && test_fuzz_chance(fz, 4, 5)) {
        size_t d = test_fuzz_index(fz, open_d);
        struct rect r = ui_menu_rect(d);
        unit x = r.x + (unit) test_fuzz_irange(fz, -2, r.w + 2);
        unit y = r.y + (unit) test_fuzz_irange(fz, -2, r.h + 2);
        return make_pos(x, y);
    }

    struct rect vp = engine_area();
    return make_pos(
            (unit) test_fuzz_irange(fz, 0, vp.w),
            (unit) test_fuzz_irange(fz, 0, vp.h));
}

static void menu_fuzz_op_hover(struct test_fuzz *fz, struct menu_fuzz_state *s)
{
    (void) s;
    ev_inject_mouse(menu_fuzz_pick_pos(fz), true);
    ui_overlay_event();
    ev_inject_reset();
}

static void menu_fuzz_op_click(struct test_fuzz *fz, struct menu_fuzz_state *s)
{
    static constexpr uint8_t btns[] = {
        ev_button_left, ev_button_left, ev_button_left,
        ev_button_right, ev_button_middle,
    };

    struct pos p = menu_fuzz_pick_pos(fz);
    uint8_t btn = btns[test_fuzz_index(fz, array_len(btns))];

    ev_inject_mouse(p, true);
    ev_inject_button(btn, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    ev_inject_button(btn, ev_state_up, ev_mods_nil);
    ui_overlay_event();
    ev_inject_reset();

    uint64_t r1 = ui_menu_poll(&s->owner_a);
    if (r1) {
        menu_fuzz_check_polled(test_loc_here(), s, r1);
        expect_eq(ui_menu_poll(&s->owner_a), 0U);
    }
    uint64_t r2 = ui_menu_poll(&s->owner_b);
    if (r2) {
        menu_fuzz_check_polled(test_loc_here(), s, r2);
        expect_eq(ui_menu_poll(&s->owner_b), 0U);
    }
}

static void menu_fuzz_op_key(struct test_fuzz *fz, struct menu_fuzz_state *s)
{
    static constexpr uint16_t keys[] = {
        ev_key_up, ev_key_down, ev_key_left, ev_key_right,
        ev_key_home, ev_key_end, ev_key_return, ev_key_space,
        ev_key_escape, ev_key_backspace,
    };

    if (ui_focus_is_text_input() && test_fuzz_chance(fz, 1, 2)) {
        char q[12] = {0};
        test_fuzz_utf8(fz, q, sizeof(q), false);
        const char *it = q;
        const char *end = q + strlen(q);
        while (it < end)
            ev_inject_text(str_utf8_decode(&it, end));
    }

    size_t burst = test_fuzz_chance(fz, 1, 4) ? test_fuzz_range(fz, 2, 3) : 1;
    for (size_t i = 0; i < burst; ++i) {
        uint16_t key = keys[test_fuzz_index(fz, array_len(keys))];
        enum ev_state st = test_fuzz_chance(fz, 1, 5) ? ev_state_repeat : ev_state_down;
        enum ev_mods mods = ev_mods_nil;
        if (test_fuzz_chance(fz, 1, 5)) mods |= ev_mods_shift;
        if (test_fuzz_chance(fz, 1, 6)) mods |= ev_mods_ctrl;
        if (test_fuzz_chance(fz, 1, 8)) mods |= ev_mods_alt;
        ev_inject_key(key, st, mods);
    }
    ui_overlay_event();
    ev_inject_reset();

    uint64_t r1 = ui_menu_poll(&s->owner_a);
    if (r1) {
        menu_fuzz_check_polled(test_loc_here(), s, r1);
        expect_eq(ui_menu_poll(&s->owner_a), 0U);
    }
    uint64_t r2 = ui_menu_poll(&s->owner_b);
    if (r2) {
        menu_fuzz_check_polled(test_loc_here(), s, r2);
        expect_eq(ui_menu_poll(&s->owner_b), 0U);
    }
}

static void menu_fuzz_op_render(struct test_fuzz *fz, struct menu_fuzz_state *s)
{
    (void) s;
    ui_overlay_render();
    ui_test_check_render_flush(test_loc_here());

    if (test_fuzz_chance(fz, 1, 3)) {
        struct rect before[ui_menu_depth_cap];
        for (size_t d = 0; d < ui_menu_depth_cap; ++d)
            before[d] = ui_menu_rect(d);

        ui_overlay_render();
        ui_test_check_render_flush(test_loc_here());

        for (size_t d = 0; d < ui_menu_depth_cap; ++d)
            expect(rect_eq(ui_menu_rect(d), before[d]));
    }
}

static void menu_fuzz_op_close(struct test_fuzz *fz, struct menu_fuzz_state *s)
{
    (void) fz;
    ui_menu_close_popup();
    expect(!ui_menu_is_open(nullptr));
    (void) ui_menu_poll(&s->owner_a);
    (void) ui_menu_poll(&s->owner_b);
}

static void t_menu_fuzz(void)
{
    static const test_fuzz_op_t(struct menu_fuzz_state) ops[] = {
        { 4, "open",   menu_fuzz_op_open },
        { 6, "hover",  menu_fuzz_op_hover },
        { 5, "click",  menu_fuzz_op_click },
        { 6, "key",    menu_fuzz_op_key },
        { 4, "render", menu_fuzz_op_render },
        { 2, "close",  menu_fuzz_op_close },
    };

    ui_test_begin();

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(128);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        ev_inject_reset();
        ui_menu_close_popup();
        ui_focus_reset();

        struct menu_fuzz_state s = { .owner_a = 1, .owner_b = 2 };
        menu_fuzz_op_open(&fz, &s);
        menu_fuzz_check_invariants(test_loc_here(), &s);

        test_fuzz_steps(&fz, &s, ops, 8, 48, menu_fuzz_check_invariants);

    ui_menu_close_popup();
    (void) ui_menu_poll(&s.owner_a);
    (void) ui_menu_poll(&s.owner_b);
    ev_inject_reset();
    ui_test_check_teardown(test_loc_here());
}

    ui_test_end();
}

static void t_menu_panel_ownership(void)
{
    ui_test_begin();

    struct ui_panel *p1 = ui_panel_alloc_title(make_dim(220, 140), "P1");
    struct ui_panel *p2 = ui_panel_alloc_title(make_dim(220, 140), "P2");
    require_not_null(p1);
    require_not_null(p2);

    struct ui_button btn = ui_button(.text = "Focus");
    const struct ui_dropdown_item dd_items[] = {
        { .id = 1, .text = "Alpha" },
        { .id = 2, .text = "Beta" },
    };
    struct ui_dropdown dd = ui_dropdown(.items = dd_items, .len = array_len(dd_items), .selected = 1);
    ui_layout_build(p1) {
        ui_item(&btn);
        ui_item(&dd);
    }
    ui_panel_render(p1, make_rect(0, 0, 220, 140));
    ui_panel_render(p2, make_rect(240, 0, 220, 140));
    render_clear();

    // Non-widget opaque owner with explicit panel must never be cast to ui_widget*.
    struct { uint32_t not_magic; } opaque_owner = { 0xDEADBEEFU };
    ui_focus_acquire(p1, &btn.w);
    ui_menu_begin(p1, &opaque_owner, make_pos(20, 20));
    ui_menu_set_searchable(true);
    ui_menu_item(1, .text = "One");
    ui_menu_open();

    expect(ui_menu_is_open(&opaque_owner));
    expect_eq(ui_menu_owner_panel(), p1);

    // Hiding p2 does not close menu owned by p1.
    ui_panel_hide(p2);
    expect(ui_menu_is_open(&opaque_owner));
    expect_eq(ui_menu_owner_panel(), p1);

    // Hiding p1 closes menu owned by p1 without restoring stale focus into p1.
    ui_panel_hide(p1);
    expect(!ui_menu_is_open(nullptr));
    expect_null(ui_menu_owner_panel());
    expect_null(ui_focus_panel());
    expect_null(ui_focus_element());

    // ui_dropdown captures dd.w.panel via ui_menu_begin_anchored, and ui_panel_free closes it.
    ui_panel_show(p1);
    ev_inject_mouse(ui_test_rect_mid(dd.w.r), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect(!ui_dropdown_event(&dd));
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect(!ui_dropdown_event(&dd));
    ev_inject_reset();
    expect(ui_menu_is_open(&dd));
    expect_eq(ui_menu_owner_panel(), p1);

    ui_panel_free(p1);
    expect(!ui_menu_is_open(nullptr));
    expect_null(ui_menu_owner_panel());
    expect_null(ui_focus_panel());
    expect_null(ui_focus_element());

    ui_panel_free(p2);
    ui_test_end();
}

static void t_menu_tooltip_clear_on_leave_row_and_close(void)
{
    ui_test_begin();

    int owner = 1;
    ui_menu_begin(nullptr, &owner, make_pos(40, 40));
    ui_menu_item(1, .text = "With Tip", .tooltip = "Helpful tip");
    ui_menu_item(2, .text = "Plain Row");
    ui_menu_open();

    struct rect r0 = ui_menu_rect(0);
    // Hover row 0 (has tooltip) -> tooltip becomes active.
    ev_inject_mouse(menu_row_center(r0, 0, 0), true);
    ui_overlay_event();
    expect(ui_tooltip_active());
    expect_str_eq(ui_tooltip_str().str, "Helpful tip");

    // Move to row 1 (no tooltip) -> tooltip MUST clear immediately.
    ev_inject_mouse(menu_row_center(r0, 1, 0), true);
    ui_overlay_event();
    expect(!ui_tooltip_active());

    // Hover row 0 again -> tooltip active; move outside menu -> tooltip MUST clear.
    ev_inject_mouse(menu_row_center(r0, 0, 0), true);
    ui_overlay_event();
    expect(ui_tooltip_active());
    ev_inject_mouse(make_pos(4, 4), true);
    ui_overlay_event();
    expect(!ui_tooltip_active());

    // Hover row 0 again, then close popup -> tooltip MUST clear.
    ev_inject_mouse(menu_row_center(r0, 0, 0), true);
    ui_overlay_event();
    expect(ui_tooltip_active());
    ui_menu_close_popup();
    expect(!ui_tooltip_active());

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
    test_case(menu_scrollable_wheel_drag_and_keys),
    test_case(menu_small_viewport_and_scrolled_submenu),
    test_case(menu_submenu_drag_capture_release),
    test_case(menu_overlapping_submenu_zorder),
    test_case(menu_searchable_filter_and_keys),
    test_case(menu_searchable_drag_focus_and_submenu),
    test_case(menu_panel_ownership),
    test_case(menu_tooltip_clear_on_leave_row_and_close),
    test_fuzz_case(menu_fuzz),
};
