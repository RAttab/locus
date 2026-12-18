/* modal_test.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

struct test_custom_modal
{
    struct ui_modal modal;
    struct ui_input in;
    struct ui_button apply;
    int apply_clicks;
    int dismiss_count;
};

static_assert(offsetof(struct test_custom_modal, modal) == 0);

static void test_custom_modal_event(struct ui_modal *m)
{
    struct test_custom_modal *cm = (struct test_custom_modal *) m;
    if (ui_input_event(&cm->in)) {
        ui_modal_close(&cm->modal);
        return;
    }
    if (ui_button_event(&cm->apply)) {
        cm->apply_clicks++;
        ui_modal_close(&cm->modal);
    }
}

static void test_custom_modal_dismiss(struct ui_modal *m)
{
    struct test_custom_modal *cm = (struct test_custom_modal *) m;
    cm->dismiss_count++;
}

static const struct ui_modal_ops test_custom_modal_ops = {
    .event = test_custom_modal_event,
    .dismiss = test_custom_modal_dismiss,
};


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_modal_open_close_and_center(void)
{
    ui_test_begin();

    struct ui_modal m = ui_modal(.title = "Shell", .closable = true);
    expect(!ui_modal_is_open(&m));
    expect(rect_is_nil(ui_modal_rect(&m)));
    expect(rect_is_nil(ui_modal_elem(&m, str_lit("panel"))));
    expect_not_null(ui_modal_panel(&m));
    expect_not_null(ui_modal_layout(&m));

    expect(ui_modal_open(&m));
    expect(ui_modal_is_open(&m));
    expect(ui_overlay_has_modal());
    expect_eq(ui_focus_panel(), ui_modal_panel(&m));

    struct rect area = engine_area();
    struct rect mr = ui_modal_rect(&m);
    expect_gt(mr.w, 0);
    expect_gt(mr.h, 0);
    expect_eq(mr.x, area.x + (area.w - mr.w) / 2);
    expect_eq(mr.y, area.y + (area.h - mr.h) / 2);
    expect_eq(m.panel->s->radius, ui_radius_popup);
    expect(rect_eq(ui_modal_elem(&m, str_nil()), mr));
    expect(rect_eq(ui_modal_elem(&m, str_lit("panel")), mr));
    expect(rect_eq(ui_modal_elem(&m, str_lit("close")), ui_panel_close_rect(m.panel)));
    expect(rect_is_nil(ui_modal_elem(&m, str_lit("missing"))));

    ui_overlay_render();
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    // Freeing while open closes cleanly; nullptr is a no-op.
    ui_modal_free(&m);
    expect(!ui_overlay_has_modal());
    ui_modal_free(nullptr);
    ui_test_end();
}

static void t_modal_clamp_stack_scroll_and_non_closable(void)
{
    ui_test_begin();

    // Oversized modal clamps to viewport minus max_margin.
    struct ui_modal big = ui_modal(.title = "Big", .size = make_dim(5000, 4000), .closable = true);
    expect(ui_modal_open(&big));
    struct rect br = ui_modal_rect(&big);
    expect_eq(br.w, engine_area().w - ui_st.modal.max_margin);
    expect_eq(br.h, engine_area().h - ui_st.modal.max_margin);
    ui_modal_free(&big);

    // Non-closable modal ignores Escape, Shift+Escape, and multiple queued Escapes.
    struct ui_modal locked = ui_modal(.title = "Locked", .closable = false);
    expect(ui_modal_open(&locked));
    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_shift);
    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    ev_inject_reset();
    expect(ui_modal_is_open(&locked));
    ui_modal_free(&locked);

    // Modal runs ui_layout_scroll_event on scrollable body containers.
    struct ui_modal sc_m = ui_modal(.title = "Scroll", .size = make_dim(300, 140), .closable = true);
    struct ui_scroll scroll = ui_scroll_new(ui_scroll_vert);
    struct ui_label rows[16] = {0};
    ui_layout_build(ui_modal_panel(&sc_m)) {
        ui_col(.w = ui_grow(1), .h = ui_grow(1), .scroll = &scroll) {
            for (size_t i = 0; i < array_len(rows); ++i) {
                rows[i] = ui_label(.text = "Row");
                ui_item(&rows[i], .h = ui_px(24));
            }
        }
    }
    expect(ui_modal_open(&sc_m));
    ui_overlay_render();
    render_clear();
    expect_eq(scroll.y.off, 0);
    ev_inject_mouse(ui_test_rect_mid(scroll.w.r), true);
    ev_inject_scroll(0.0, -2.0);
    ui_overlay_event();
    ev_inject_reset();
    expect_gt(scroll.y.off, 0);
    ui_modal_free(&sc_m);

    // Pushing beyond ui_overlay_cap returns false without leaking open state.
    struct ui_modal stack[ui_overlay_cap + 1] = {0};
    for (size_t i = 0; i < ui_overlay_cap; ++i) {
        stack[i] = ui_modal(.title = "S", .closable = true);
        expect(ui_modal_open(&stack[i]));
    }
    stack[ui_overlay_cap] = ui_modal(.title = "Overflow", .closable = true);
    expect(!ui_modal_open(&stack[ui_overlay_cap]));
    expect(!ui_modal_is_open(&stack[ui_overlay_cap]));
    for (size_t i = ui_overlay_cap + 1; i > 0; --i)
        ui_modal_free(&stack[i - 1]);

    ui_test_end();

    // Tiny viewport smaller than min_w/min_h clamps safely to >= 1 px.
    engine_test_init(make_rect(0, 0, 80, 50));
    ev_inject_reset();
    ui_init();
    struct ui_modal tiny = ui_modal(.title = "Tiny", .closable = true);
    expect(ui_modal_open(&tiny));
    struct rect tr = ui_modal_rect(&tiny);
    expect_eq(tr.w, 80);
    expect_eq(tr.h, 50);
    ui_modal_free(&tiny);
    ui_test_end();
}

static void t_modal_ops_custom_and_nested(void)
{
    ui_test_begin();

    struct ui_panel *bg = ui_panel_alloc_title(make_dim(180, 120), "bg");
    require_not_null(bg);
    struct ui_button bg_btn = ui_button(.text = "bg");
    ui_layout_build(bg) { ui_item(&bg_btn); }
    ui_panel_render(bg, make_rect(0, 0, 180, 120));
    render_clear();
    ui_focus_acquire(bg, &bg_btn.w);

    struct test_custom_modal cm = {
        .modal = ui_modal(
                .title = "Custom",
                .size = make_dim(480, 260),
                .closable = true,
                .ops = &test_custom_modal_ops),
        .in = ui_input(.placeholder = "Name", .id = "custom_in"),
        .apply = ui_button(.text = "Apply", .variant = ui_btn_primary, .id = "custom_apply"),
    };
    ui_layout_build(ui_modal_panel(&cm.modal)) {
        ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_md) {
            ui_item(&cm.in, .w = ui_grow(1));
            ui_spacer();
            ui_row(.w = ui_grow(1)) {
                ui_spacer();
                ui_item(&cm.apply);
            }
        }
    }

    expect(ui_modal_open(&cm.modal));
    expect(!rect_is_nil(ui_modal_elem(&cm.modal, str_lit("custom_in"))));
    expect(!rect_is_nil(ui_modal_elem(&cm.modal, str_lit("custom_apply"))));
    ui_focus_acquire(ui_modal_panel(&cm.modal), &cm.in.w);

    // Push a nested dialog on top of the custom modal.
    struct ui_dialog *d = ui_dialog_alloc_confirm("Nested", "Overwrite?", "Overwrite");
    ui_dialog_open(d);
    expect(ui_overlay_blocks_panel(ui_modal_panel(&cm.modal)));
    expect(!ui_overlay_blocks_panel(ui_dialog_panel(d)));
    expect_eq(ui_focus_panel(), ui_dialog_panel(d));

    // Clicking cm's Apply while d is on top is blocked.
    expect(!rect_contains(ui_dialog_rect(d), ui_test_rect_mid(cm.apply.w.r)));
    ui_test_overlay_click(cm.apply.w.r);
    expect_eq(cm.apply_clicks, 0);
    expect(ui_dialog_is_open(d));

    // Confirming d restores focus to cm and cm.in.
    ui_test_overlay_click(ui_dialog_btn_rect(d, ui_dialog_ok));
    expect(!ui_dialog_is_open(d));
    expect_eq(ui_dialog_event(d), ui_dialog_ok);
    expect(ui_modal_is_open(&cm.modal));
    expect_eq(ui_focus_panel(), ui_modal_panel(&cm.modal));
    expect_eq(ui_focus_element(), &cm.in.w);

    // Clicking cm's Apply closes without invoking dismiss and restores bg focus.
    ui_test_overlay_click(cm.apply.w.r);
    expect_eq(cm.apply_clicks, 1);
    expect_eq(cm.dismiss_count, 0);
    expect(!ui_modal_is_open(&cm.modal));
    expect_eq(ui_focus_panel(), bg);
    expect_eq(ui_focus_element(), &bg_btn.w);

    // Reopening and pressing Escape invokes ops->dismiss once.
    expect(ui_modal_open(&cm.modal));
    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    ev_inject_reset();
    expect(!ui_modal_is_open(&cm.modal));
    expect_eq(cm.dismiss_count, 1);

    ui_dialog_free(d);
    ui_modal_free(&cm.modal);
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

    struct ui_modal m1 = ui_modal(.title = "Notice", .closable = true);
    expect(ui_modal_open(&m1));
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
    ui_node blk = ui_node_nil;
    struct ui_button *bg2_btn = mem_alloc_t(bg2_btn);
    *bg2_btn = ui_button(.text = "Temp", .id = "temp");
    struct ui_button keep = ui_button(.text = "Keep", .id = "keep");
    ui_layout_build(bg2) {
        ui_col(.handle = &blk) { ui_item(bg2_btn); }
    }
    ui_panel_render(bg2, make_rect(0, 0, 200, 120));
    render_clear();
    ui_focus_acquire(bg2, &bg2_btn->w);

    struct ui_modal m2 = ui_modal(.title = "Notice", .closable = true);
    expect(ui_modal_open(&m2));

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

static void t_modal_move_and_resize(void)
{
    ui_test_begin();

    struct ui_modal m = ui_modal(
            .title = "Resizable",
            .size = make_dim(400, 240),
            .min_size = make_dim(240, 160),
            .closable = true,
            .resizable = true);
    expect(ui_modal_open(&m));
    struct rect init = ui_modal_rect(&m);

    // Drag titlebar (+100, +60): position persists across ui_overlay_render().
    struct pos bar = make_pos(init.x + 80, init.y + 12);
    ev_inject_mouse(bar, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    ev_inject_mouse(make_pos(bar.x + 100, bar.y + 60), true);
    ui_overlay_event();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    ui_overlay_event();
    ev_inject_reset();

    ui_overlay_render();
    render_clear();
    struct rect moved = ui_modal_rect(&m);
    expect_eq(moved.x, init.x + 100);
    expect_eq(moved.y, init.y + 60);
    expect_eq(moved.w, init.w);
    expect_eq(moved.h, init.h);

    // Drag bottom-right corner (+80, +50): top-left stays anchored 1:1.
    struct pos br = make_pos(moved.x + moved.w, moved.y + moved.h);
    ev_inject_mouse(br, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    ev_inject_mouse(make_pos(br.x + 80, br.y + 50), true);
    ui_overlay_event();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    ui_overlay_event();
    ev_inject_reset();

    ui_overlay_render();
    render_clear();
    struct rect grown = ui_modal_rect(&m);
    expect_eq(grown.x, moved.x);
    expect_eq(grown.y, moved.y);
    expect_eq(grown.w, moved.w + 80);
    expect_eq(grown.h, moved.h + 50);

    // Closing and reopening re-centers the modal at its resized dimensions.
    ui_modal_close(&m);
    expect(ui_modal_open(&m));
    struct rect area = engine_area();
    struct rect reopened = ui_modal_rect(&m);
    expect_eq(reopened.w, grown.w);
    expect_eq(reopened.h, grown.h);
    expect_eq(reopened.x, area.x + (area.w - reopened.w) / 2);
    expect_eq(reopened.y, area.y + (area.h - reopened.h) / 2);

    ui_modal_free(&m);
    ui_test_end();
}

static void t_modal_recenter(void)
{
    ui_test_begin();

    // Closed modal recenter is a safe no-op.
    struct ui_modal m = ui_modal(
            .title = "Recenter", .size = make_dim(300, 200), .closable = true);
    ui_modal_recenter(&m);
    expect(!ui_modal_is_open(&m));
    expect(rect_is_nil(ui_modal_rect(&m)));

    expect(ui_modal_open(&m));
    ui_panel_resize(ui_modal_panel(&m), make_dim(420, 260));
    ui_modal_recenter(&m);
    struct rect area = engine_area();
    struct rect r1 = ui_modal_rect(&m);
    expect_eq(r1.w, 420);
    expect_eq(r1.h, 260);
    expect_eq(r1.x, area.x + (area.w - r1.w) / 2);
    expect_eq(r1.y, area.y + (area.h - r1.h) / 2);

    engine_test_resize(make_rect(0, 0, 900, 700));
    ui_modal_recenter(&m);
    struct rect area2 = engine_area();
    struct rect r2 = ui_modal_rect(&m);
    expect_eq(r2.x, area2.x + (area2.w - r2.w) / 2);
    expect_eq(r2.y, area2.y + (area2.h - r2.h) / 2);

    ui_modal_free(&m);
    ui_test_end();
}

struct test_modal_menu_ctx
{
    struct ui_modal modal;
    struct ui_button menu_btn;
    struct ui_color col;
    uint64_t picked;
};

static_assert(offsetof(struct test_modal_menu_ctx, modal) == 0);

static void test_modal_menu_event(struct ui_modal *m)
{
    struct test_modal_menu_ctx *ctx = (struct test_modal_menu_ctx *) m;
    uint64_t id = ui_menu_poll(ctx);
    if (id) ctx->picked = id;
    (void) ui_color_poll(&ctx->col);
    if (ui_button_event(&ctx->menu_btn)) {
        ui_menu_begin(ui_modal_panel(m), ctx, make_pos(ctx->menu_btn.w.x, ctx->menu_btn.w.y + ctx->menu_btn.w.h));
        ui_menu_item(7, .text = "Action");
        ui_menu_open();
    }
}

static const struct ui_modal_ops test_modal_menu_ops = {
    .event = test_modal_menu_event,
};

static void t_modal_alias_menu_and_color_delegation(void)
{
    ui_test_begin();

    struct test_modal_menu_ctx ctx = {
        .modal = ui_modal(
                .title = "Delegated", .id = "dlg",
                .size = make_dim(320, 200), .closable = true,
                .ops = &test_modal_menu_ops),
        .menu_btn = ui_button(.text = "Menu", .id = "menu_btn"),
        .col = ui_color(.value = make_rgba(0x20, 0xA0, 0x60, 0xFF), .id = "tint"),
    };
    ui_layout_build(ui_modal_panel(&ctx.modal)) {
        ui_row(.gap = ui_gap_sm) {
            ui_item(&ctx.menu_btn);
            ui_item(&ctx.col);
        }
    }

    expect(ui_modal_open(&ctx.modal));
    expect(rect_eq(ui_modal_elem(&ctx.modal, str_lit("modal")), ui_modal_rect(&ctx.modal)));
    expect(rect_eq(ui_modal_elem(&ctx.modal, str_lit("tint.swatch")), ui_color_swatch_rect(&ctx.col)));

    // Clicking menu_btn inside ops->event calls ui_menu_begin(ui_modal_panel(m), ctx, ...), binding modal panel.
    ui_test_overlay_click(ctx.menu_btn.w.r);
    expect(ui_menu_is_open(&ctx));
    expect_eq(ui_menu_owner_panel(), ui_modal_panel(&ctx.modal));
    expect(rect_eq(ui_modal_elem(&ctx.modal, str_lit("menu")), ui_menu_rect(0)));

    ui_id_arr ids = {0};
    ui_modal_list_ids(&ctx.modal, &ids);
    bool has_menu = false, has_sw = false;
    for (size_t i = 0; i < ids.len; ++i) {
        if (strcmp(ids.v[i], "menu") == 0) has_menu = true;
        if (strcmp(ids.v[i], "tint.swatch") == 0) has_sw = true;
    }
    expect(has_menu);
    expect(has_sw);
    arr_free(&ids);

    // Closing modal auto-closes owned menu cleanly.
    ui_modal_close(&ctx.modal);
    expect(!ui_menu_is_open(nullptr));
    expect_null(ui_menu_owner_panel());

    ui_modal_free(&ctx.modal);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case modal_tests[] = {
    test_case(modal_open_close_and_center),
    test_case(modal_clamp_stack_scroll_and_non_closable),
    test_case(modal_ops_custom_and_nested),
    test_case(modal_restore_freed_background),
    test_case(modal_move_and_resize),
    test_case(modal_alias_menu_and_color_delegation),
    test_case(modal_recenter),
};
