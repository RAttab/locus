/* dialog_test.c
   Rémi Attab (remi.attab@gmail.com), 10 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_dialog_buttons_close_escape_and_return(void)
{
    ui_test_begin();

    // OK button click returns ui_dialog_ok once.
    struct ui_dialog *d = ui_dialog_alloc_confirm("Confirm", "Proceed?", "Yes");
    require_not_null(d);
    expect(!ui_dialog_is_open(d));
    expect(rect_is_nil(ui_dialog_rect(d)));
    expect(rect_is_nil(ui_dialog_btn_rect(d, ui_dialog_ok)));
    expect_not_null(ui_dialog_panel(d));
    expect_not_null(ui_dialog_layout(d));
    expect_eq(ui_dialog_event(d), ui_dialog_none);

    ui_dialog_open(d);
    expect(rect_is_nil(ui_dialog_btn_rect(d, ui_dialog_none)));
    expect(rect_is_nil(ui_dialog_btn_rect(d, ui_dialog_alt)));
    ui_overlay_render();
    render_clear();

    ui_test_overlay_click(ui_dialog_btn_rect(d, ui_dialog_ok));
    expect(!ui_dialog_is_open(d));
    expect_eq(ui_dialog_event(d), ui_dialog_ok);
    expect_eq(ui_dialog_event(d), ui_dialog_none);

    // Cancel button click returns ui_dialog_cancel once.
    ui_dialog_open(d);
    ui_test_overlay_click(ui_dialog_btn_rect(d, ui_dialog_cancel));
    expect(!ui_dialog_is_open(d));
    expect_eq(ui_dialog_event(d), ui_dialog_cancel);
    expect_eq(ui_dialog_event(d), ui_dialog_none);

    // Titlebar close X button returns ui_dialog_cancel.
    ui_dialog_open(d);
    struct rect cr = ui_panel_close_rect(ui_dialog_panel(d));
    expect(!rect_is_nil(cr));
    ui_test_overlay_click(cr);
    expect(!ui_dialog_is_open(d));
    expect_eq(ui_dialog_event(d), ui_dialog_cancel);

    // Escape key dismisses with ui_dialog_cancel.
    ui_dialog_open(d);
    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_dialog_is_open(d));
    expect_eq(ui_dialog_event(d), ui_dialog_cancel);
    ev_inject_reset();

    // Return key confirms ui_dialog_ok when Cancel is not focused, or Cancel when focused.
    ui_dialog_open(d);
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_dialog_is_open(d));
    expect_eq(ui_dialog_event(d), ui_dialog_ok);
    ev_inject_reset();

    ui_dialog_open(d);
    ev_inject_key(ev_key_tab, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect_eq(ui_focus_element(), &d->btns.v[0].btn.w);
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_dialog_is_open(d));
    expect_eq(ui_dialog_event(d), ui_dialog_cancel);
    ev_inject_reset();

    // Programmatic close leaves ui_dialog_event() == ui_dialog_none.
    ui_dialog_open(d);
    ui_dialog_close(d);
    expect(!ui_dialog_is_open(d));
    expect_eq(ui_dialog_event(d), ui_dialog_none);

    ui_dialog_free(d);
    ui_test_end();
}

static void t_dialog_presets_and_edge_cases(void)
{
    ui_test_begin();

    // Alert dialog has single OK button and no Cancel button.
    struct ui_dialog *alert = ui_dialog_alloc_alert("Notice", "Saved.");
    require_not_null(alert);
    ui_dialog_open(alert);
    expect_null(ui_layout_find_id(ui_dialog_layout(alert), str_lit("cancel")));
    expect_not_null(ui_layout_find_id(ui_dialog_layout(alert), str_lit("ok")));
    ui_test_overlay_click(ui_dialog_btn_rect(alert, ui_dialog_ok));
    expect_eq(ui_dialog_event(alert), ui_dialog_ok);
    ui_dialog_free(alert);

    // Danger preset uses danger style for OK button and returns ui_dialog_ok.
    struct ui_dialog *danger = ui_dialog_alloc_danger("Delete", "Remove item?", "Delete");
    require_not_null(danger);
    expect_eq(danger->btns.len, 2);
    expect_eq(danger->btns.v[1].btn.s, &ui_st.button.danger);
    ui_dialog_open(danger);
    ui_test_overlay_click(ui_dialog_btn_rect(danger, ui_dialog_ok));
    expect_eq(ui_dialog_event(danger), ui_dialog_ok);
    ui_dialog_free(danger);

    // Custom 3-button array (Save / Discard / Cancel) returns ui_dialog_alt on Discard.
    struct ui_dialog *tri = ui_dialog_alloc(
            .title = "Unsaved", .message = "Save before closing?", .closable = true,
            .btns = {
                ui_dialog_btn_cancel(nullptr),
                {
                    .text = "Discard", .id = "discard",
                    .variant = ui_btn_danger, .res = ui_dialog_alt,
                },
                ui_dialog_btn_ok("Save"),
            });
    require_not_null(tri);
    ui_dialog_open(tri);
    expect_not_null(ui_layout_find_id(ui_dialog_layout(tri), str_lit("discard")));
    ui_test_overlay_click(ui_dialog_btn_rect(tri, ui_dialog_alt));
    expect_eq(ui_dialog_event(tri), ui_dialog_alt);
    ui_dialog_free(tri);

    // Null message + empty btns defaults to [OK]; disabled submit ignores Return.
    struct ui_dialog *bare = ui_dialog_alloc(.title = "Bare", .closable = false);
    require_not_null(bare);
    expect_eq(bare->btns.len, 1);
    ui_dialog_open(bare);
    expect_null(ui_layout_find_id(ui_dialog_layout(bare), str_lit("message")));
    expect(rect_is_nil(ui_panel_close_rect(ui_dialog_panel(bare))));
    ui_widget_disabled(&bare->btns.v[0].btn, true);
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_shift);
    ui_overlay_event();
    ev_inject_reset();
    expect(ui_dialog_is_open(bare));
    expect_eq(ui_dialog_event(bare), ui_dialog_none);

    // Re-enabling submit allows clicking OK, and free while open / nullptr cleans up.
    ui_widget_disabled(&bare->btns.v[0].btn, false);
    ui_test_overlay_click(ui_dialog_btn_rect(bare, ui_dialog_ok));
    expect_eq(ui_dialog_event(bare), ui_dialog_ok);
    ui_dialog_open(bare);
    ui_dialog_free(bare);
    expect(!ui_overlay_has_modal());
    ui_dialog_free(nullptr);

    ui_test_end();
}

static void t_dialog_blocks_background_and_traps_focus(void)
{
    ui_test_begin();

    struct ui_panel *bg = ui_panel_alloc_title(make_dim(220, 140), "bg");
    require_not_null(bg);
    struct ui_input bg_in = ui_input(.id = "bg_in");
    struct ui_button bg_btn = ui_button(.text = "Click", .id = "bg_btn");
    ui_layout_build(bg) {
        ui_item(&bg_in, .w = ui_grow(1));
        ui_item(&bg_btn);
    }
    ui_panel_render(bg, make_rect(10, 10, 220, 140));
    render_clear();
    ui_focus_acquire(bg, &bg_in.w);
    expect_eq(ui_focus_panel(), bg);
    expect_eq(ui_focus_element(), &bg_in.w);

    struct ui_dialog *d = ui_dialog_alloc_confirm("Confirm", "Discard changes?", "Discard");
    require_not_null(d);
    ui_dialog_open(d);
    expect(ui_overlay_blocks_panel(bg));
    expect(!ui_overlay_blocks_panel(ui_dialog_panel(d)));
    expect_eq(ui_focus_panel(), ui_dialog_panel(d));

    // Clicking background button while dialog is open is blocked and swallowed.
    ev_inject_mouse(ui_test_rect_mid(bg_btn.w.r), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect_eq(ui_panel_event(bg), ui_panel_ev_skip);
    expect(!ui_button_event(&bg_btn));
    expect(ui_dialog_is_open(d));
    ev_inject_reset();

    // Backdrop click does NOT escape focus trap.
    expect_eq(ui_focus_panel(), ui_dialog_panel(d));

    // Tab and Shift+Tab cycle strictly inside the dialog's panel (cancel <-> ok).
    ev_inject_key(ev_key_tab, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect_eq(ui_focus_panel(), ui_dialog_panel(d));
    expect_eq(ui_focus_element(), &d->btns.v[0].btn.w);

    ev_inject_key(ev_key_tab, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect_eq(ui_focus_element(), &d->btns.v[1].btn.w);

    ev_inject_key(ev_key_tab, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect_eq(ui_focus_element(), &d->btns.v[0].btn.w);

    ev_inject_key(ev_key_tab, ev_state_down, ev_mods_shift);
    ui_overlay_event();
    expect_eq(ui_focus_element(), &d->btns.v[1].btn.w);

    // Closing dialog restores previous panel and element focus.
    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect_eq(ui_dialog_event(d), ui_dialog_cancel);
    expect_eq(ui_focus_panel(), bg);
    expect_eq(ui_focus_element(), &bg_in.w);
    expect(!ui_overlay_blocks_panel(bg));

    ui_dialog_free(d);
    ui_panel_free(bg);
    ui_test_end();
}

static void t_dialog_nested(void)
{
    ui_test_begin();

    struct ui_panel *bg = ui_panel_alloc_title(make_dim(180, 120), "bg");
    require_not_null(bg);
    struct ui_button bg_btn = ui_button(.text = "bg");
    ui_layout_build(bg) { ui_item(&bg_btn); }
    ui_panel_render(bg, make_rect(0, 0, 180, 120));
    render_clear();
    ui_focus_acquire(bg, &bg_btn.w);

    struct ui_dialog *d1 = ui_dialog_alloc(
            .title = "Primary",
            .message = "Apply changes?",
            .size = make_dim(480, 260),
            .btns = { ui_dialog_btn_cancel(nullptr), ui_dialog_btn_ok("Apply") },
            .closable = true);
    require_not_null(d1);
    ui_dialog_open(d1);
    ui_focus_acquire(ui_dialog_panel(d1), &d1->btns.v[1].btn.w);

    struct ui_dialog *d2 = ui_dialog_alloc_confirm("Nested", "Overwrite?", "Overwrite");
    require_not_null(d2);
    ui_dialog_open(d2);
    expect(ui_overlay_blocks_panel(ui_dialog_panel(d1)));
    expect(!ui_overlay_blocks_panel(ui_dialog_panel(d2)));
    expect_eq(ui_focus_panel(), ui_dialog_panel(d2));

    struct rect d1_ok = ui_dialog_btn_rect(d1, ui_dialog_ok);
    expect(!rect_contains(ui_dialog_rect(d2), ui_test_rect_mid(d1_ok)));
    ui_test_overlay_click(d1_ok);
    expect(ui_dialog_is_open(d2));
    expect(ui_dialog_is_open(d1));
    expect_eq(ui_dialog_event(d1), ui_dialog_none);

    ui_test_overlay_click(ui_dialog_btn_rect(d2, ui_dialog_ok));
    expect(!ui_dialog_is_open(d2));
    expect_eq(ui_dialog_event(d2), ui_dialog_ok);
    expect(ui_dialog_is_open(d1));
    expect_eq(ui_focus_panel(), ui_dialog_panel(d1));
    expect_eq(ui_focus_element(), &d1->btns.v[1].btn.w);

    ui_test_overlay_click(ui_dialog_btn_rect(d1, ui_dialog_ok));
    expect(!ui_dialog_is_open(d1));
    expect_eq(ui_dialog_event(d1), ui_dialog_ok);
    expect_eq(ui_focus_panel(), bg);
    expect_eq(ui_focus_element(), &bg_btn.w);

    ui_dialog_free(d2);
    ui_dialog_free(d1);
    ui_panel_free(bg);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case dialog_tests[] = {
    test_case(dialog_buttons_close_escape_and_return),
    test_case(dialog_presets_and_edge_cases),
    test_case(dialog_blocks_background_and_traps_focus),
    test_case(dialog_nested),
};
