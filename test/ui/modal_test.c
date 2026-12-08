/* modal_test.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct pos modal_rect_mid(struct rect r)
{
    return make_pos(r.x + r.w / 2, r.y + r.h / 2);
}

static void modal_click(struct rect r)
{
    ev_inject_mouse(modal_rect_mid(r), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    ui_overlay_event();
    ev_inject_reset();
}

struct modal_custom_ctx
{
    struct ui_modal *modal;
    struct ui_input in;
    struct ui_button apply;
    int apply_clicks;
    bool submitted;
};

static void modal_custom_on_event(void *user)
{
    struct modal_custom_ctx *ctx = user;
    if (ui_input_event(&ctx->in)) {
        ctx->submitted = true;
        ctx->modal->result = ui_modal_ok;
        ui_modal_close(ctx->modal);
        return;
    }
    if (ui_button_event(&ctx->apply)) {
        ctx->apply_clicks++;
        ctx->modal->result = ui_modal_ok;
        ui_modal_close(ctx->modal);
    }
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_modal_open_close_and_center(void)
{
    ui_test_begin();

    struct ui_modal m = ui_modal_confirm("Delete Layer", "Remove active wall layer?", "Delete");
    expect(!ui_modal_is_open(&m));
    expect(rect_is_nil(ui_modal_rect(&m)));
    expect_not_null(ui_modal_panel(&m));
    expect_not_null(ui_modal_layout(&m));
    expect_eq(ui_modal_event(&m), ui_modal_none);

    ui_modal_open(&m);
    expect(ui_modal_is_open(&m));
    expect(ui_overlay_has_modal());
    expect_eq(ui_focus_panel(), ui_modal_panel(&m));

    struct rect area = engine_area();
    struct rect mr = ui_modal_rect(&m);
    expect_gt(mr.w, 0);
    expect_gt(mr.h, 0);
    expect_eq(mr.x, area.x + (area.w - mr.w) / 2);
    expect_eq(mr.y, area.y + (area.h - mr.h) / 2);
    expect_eq(m.panel->s->radius, ui_st.radius.popup);

    ui_overlay_render();
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    ui_modal_close(&m);
    expect(!ui_modal_is_open(&m));
    expect(!ui_overlay_has_modal());
    expect(rect_is_nil(ui_modal_rect(&m)));
    expect_eq(ui_modal_event(&m), ui_modal_none);

    ui_modal_free(&m);
    ui_test_end();
}

static void t_modal_buttons_close_escape_and_return(void)
{
    ui_test_begin();

    // OK button click returns ui_modal_ok once.
    struct ui_modal m = ui_modal_confirm("Confirm", "Proceed?", "Yes");
    ui_modal_open(&m);
    modal_click(m.ok.w.r);
    expect(!ui_modal_is_open(&m));
    expect_eq(ui_modal_event(&m), ui_modal_ok);
    expect_eq(ui_modal_event(&m), ui_modal_none);

    // Cancel button click returns ui_modal_cancel once.
    ui_modal_open(&m);
    modal_click(m.cancel.w.r);
    expect(!ui_modal_is_open(&m));
    expect_eq(ui_modal_event(&m), ui_modal_cancel);
    expect_eq(ui_modal_event(&m), ui_modal_none);

    // Titlebar close X button returns ui_modal_cancel.
    ui_modal_open(&m);
    struct rect cr = ui_panel_close_rect(ui_modal_panel(&m));
    expect(!rect_is_nil(cr));
    modal_click(cr);
    expect(!ui_modal_is_open(&m));
    expect_eq(ui_modal_event(&m), ui_modal_cancel);

    // Escape key dismisses with ui_modal_cancel.
    ui_modal_open(&m);
    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_modal_is_open(&m));
    expect_eq(ui_modal_event(&m), ui_modal_cancel);
    ev_inject_reset();

    // Return key confirms ui_modal_ok when Cancel is not focused.
    ui_modal_open(&m);
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(!ui_modal_is_open(&m));
    expect_eq(ui_modal_event(&m), ui_modal_ok);
    ev_inject_reset();

    ui_modal_free(&m);

    // Alert modal has single OK button and no Cancel button.
    struct ui_modal alert = ui_modal_alert("Notice", "Saved.");
    ui_modal_open(&alert);
    expect_null(ui_layout_find_id(ui_modal_layout(&alert), str_lit("cancel")));
    expect_not_null(ui_layout_find_id(ui_modal_layout(&alert), str_lit("ok")));
    modal_click(alert.ok.w.r);
    expect_eq(ui_modal_event(&alert), ui_modal_ok);
    ui_modal_free(&alert);

    // Non-closable modal hides close X and ignores Escape.
    struct ui_modal locked = ui_modal(
            .title = "Locked", .message = "Wait", .closable = false, .show_cancel = true);
    ui_modal_open(&locked);
    expect(rect_is_nil(ui_panel_close_rect(ui_modal_panel(&locked))));
    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect(ui_modal_is_open(&locked));
    expect_eq(ui_modal_event(&locked), ui_modal_none);
    modal_click(locked.cancel.w.r);
    expect_eq(ui_modal_event(&locked), ui_modal_cancel);
    ui_modal_free(&locked);

    ui_test_end();
}

static void t_modal_blocks_background_and_traps_focus(void)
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

    struct ui_modal m = ui_modal_confirm("Confirm", "Discard changes?", "Discard");
    ui_modal_open(&m);
    expect(ui_overlay_blocks_panel(bg));
    expect(!ui_overlay_blocks_panel(ui_modal_panel(&m)));
    expect_eq(ui_focus_panel(), ui_modal_panel(&m));

    // Clicking background button while modal is open is blocked and swallowed.
    ev_inject_mouse(modal_rect_mid(bg_btn.w.r), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect_eq(ui_panel_event(bg), ui_panel_ev_skip);
    expect(!ui_button_event(&bg_btn));
    expect(ui_modal_is_open(&m));
    ev_inject_reset();

    // Backdrop click does NOT escape focus trap.
    expect_eq(ui_focus_panel(), ui_modal_panel(&m));

    // Tab and Shift+Tab cycle strictly inside the modal's panel (cancel <-> ok).
    ev_inject_key(ev_key_tab, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect_eq(ui_focus_panel(), ui_modal_panel(&m));
    expect_eq(ui_focus_element(), &m.cancel.w);

    ev_inject_key(ev_key_tab, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect_eq(ui_focus_element(), &m.ok.w);

    ev_inject_key(ev_key_tab, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect_eq(ui_focus_element(), &m.cancel.w);

    ev_inject_key(ev_key_tab, ev_state_down, ev_mods_shift);
    ui_overlay_event();
    expect_eq(ui_focus_element(), &m.ok.w);

    // Closing modal restores previous panel and element focus.
    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect_eq(ui_modal_event(&m), ui_modal_cancel);
    expect_eq(ui_focus_panel(), bg);
    expect_eq(ui_focus_element(), &bg_in.w);
    expect(!ui_overlay_blocks_panel(bg));

    ui_modal_free(&m);
    ui_panel_free(bg);
    ui_test_end();
}

static void t_modal_nested_and_custom_body(void)
{
    ui_test_begin();

    struct ui_panel *bg = ui_panel_alloc_title(make_dim(180, 120), "bg");
    require_not_null(bg);
    struct ui_button bg_btn = ui_button(.text = "bg");
    ui_layout_build(bg) { ui_item(&bg_btn); }
    ui_panel_render(bg, make_rect(0, 0, 180, 120));
    render_clear();
    ui_focus_acquire(bg, &bg_btn.w);

    // Custom body modal.
    struct modal_custom_ctx ctx = {
        .in = ui_input(.placeholder = "Name", .id = "custom_in"),
        .apply = ui_button(.text = "Apply", .variant = ui_btn_primary, .id = "custom_apply"),
    };
    struct ui_modal m1 = ui_modal(
            .title = "Custom",
            .size = make_dim(360, 180),
            .closable = true,
            .custom_body = true,
            .on_event = modal_custom_on_event,
            .user = &ctx);
    ctx.modal = &m1;
    ui_layout_build(ui_modal_panel(&m1)) {
        ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_st.gap.md) {
            ui_item(&ctx.in, .w = ui_grow(1));
            ui_spacer();
            ui_row(.w = ui_grow(1)) {
                ui_spacer();
                ui_item(&ctx.apply);
            }
        }
    }

    ui_modal_open(&m1);
    expect_not_null(ui_layout_find_id(ui_modal_layout(&m1), str_lit("custom_in")));
    expect_not_null(ui_layout_find_id(ui_modal_layout(&m1), str_lit("custom_apply")));
    ui_focus_acquire(ui_modal_panel(&m1), &ctx.in.w);

    // Push a nested confirm modal on top of m1.
    struct ui_modal m2 = ui_modal_confirm("Nested", "Overwrite?", "Overwrite");
    ui_modal_open(&m2);
    expect(ui_overlay_blocks_panel(ui_modal_panel(&m1)));
    expect(!ui_overlay_blocks_panel(ui_modal_panel(&m2)));
    expect_eq(ui_focus_panel(), ui_modal_panel(&m2));

    // Clicking m1's Apply while m2 is on top is blocked.
    modal_click(ctx.apply.w.r);
    expect_eq(ctx.apply_clicks, 0);
    expect(ui_modal_is_open(&m2));

    // Confirming m2 restores focus to m1 and ctx.in.
    modal_click(m2.ok.w.r);
    expect(!ui_modal_is_open(&m2));
    expect_eq(ui_modal_event(&m2), ui_modal_ok);
    expect(ui_modal_is_open(&m1));
    expect_eq(ui_focus_panel(), ui_modal_panel(&m1));
    expect_eq(ui_focus_element(), &ctx.in.w);

    // Now clicking m1's Apply succeeds and restores bg focus.
    modal_click(ctx.apply.w.r);
    expect_eq(ctx.apply_clicks, 1);
    expect(!ui_modal_is_open(&m1));
    expect_eq(ui_modal_event(&m1), ui_modal_ok);
    expect_eq(ui_focus_panel(), bg);
    expect_eq(ui_focus_element(), &bg_btn.w);

    ui_modal_free(&m2);
    ui_modal_free(&m1);
    ui_panel_free(bg);
    ui_test_end();
}

static void t_modal_restore_freed_background(void)
{
    ui_test_begin();

    // Case 1: background panel is freed while modal is open -> no UAF on close.
    struct ui_panel *bg1 = ui_panel_alloc_title(make_dim(200, 120), "bg1");
    require_not_null(bg1);
    struct ui_button *bg1_btn = mem_alloc_t(bg1_btn);
    *bg1_btn = ui_button(.text = "Gone", .id = "gone");
    ui_layout_build(bg1) { ui_item(bg1_btn); }
    ui_panel_render(bg1, make_rect(0, 0, 200, 120));
    render_clear();
    ui_focus_acquire(bg1, &bg1_btn->w);

    struct ui_modal m1 = ui_modal_alert("Notice", "Background gone");
    ui_modal_open(&m1);
    expect_eq(ui_focus_panel(), ui_modal_panel(&m1));

    ui_panel_free(bg1);
    mem_free(bg1_btn);

    ui_modal_close(&m1);
    expect(!ui_modal_is_open(&m1));
    expect_null(ui_focus_panel());
    expect_null(ui_focus_element());
    ui_modal_free(&m1);

    // Case 2: background panel stays live, but its focused widget is freed/rebuilt away.
    struct ui_panel *bg2 = ui_panel_alloc_title(make_dim(200, 120), "bg2");
    require_not_null(bg2);
    ui_block blk = ui_block_nil;
    struct ui_button *bg2_btn = mem_alloc_t(bg2_btn);
    *bg2_btn = ui_button(.text = "Temp", .id = "temp");
    struct ui_button keep = ui_button(.text = "Keep", .id = "keep");
    ui_layout_build(bg2) {
        ui_col(.handle = &blk) { ui_item(bg2_btn); }
    }
    ui_panel_render(bg2, make_rect(0, 0, 200, 120));
    render_clear();
    ui_focus_acquire(bg2, &bg2_btn->w);

    struct ui_modal m2 = ui_modal_alert("Notice", "Widget rebuilt");
    ui_modal_open(&m2);

    ui_layout_rebuild(&bg2->layout, blk) { ui_item(&keep); }
    ui_button_free(bg2_btn);
    mem_free(bg2_btn);

    ui_modal_close(&m2);
    expect_eq(ui_focus_panel(), bg2);
    expect_null(ui_focus_element());

    ui_modal_free(&m2);
    ui_panel_free(bg2);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case modal_tests[] = {
    test_case(modal_open_close_and_center),
    test_case(modal_buttons_close_escape_and_return),
    test_case(modal_blocks_background_and_traps_focus),
    test_case(modal_nested_and_custom_body),
    test_case(modal_restore_freed_background),
};
