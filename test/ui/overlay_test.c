/* overlay_test.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

struct overlay_test_ctx
{
    struct rect rect;
    struct ui_panel *panel;
    int events;
    int renders;
    int dismisses;
    bool consume_click;
    int id;
    int *order;
    size_t *order_len;
};

static void overlay_test_event(void *raw)
{
    struct overlay_test_ctx *ctx = raw;
    ctx->events++;
    if (ctx->consume_click && ev_mouse_in(ctx->rect))
        (void) ev_button_press(ctx->rect, ev_button_left, nullptr);
}

static void overlay_test_render(void *raw)
{
    struct overlay_test_ctx *ctx = raw;
    ctx->renders++;
    render_layer l = render_layer_push(1);
    render_rect(l, ctx->rect, (struct render_rect_opts) { .fill = ui_st.bg.panel });
    render_layer_pop();
}

static void overlay_test_dismiss(void *raw)
{
    struct overlay_test_ctx *ctx = raw;
    ctx->dismisses++;
    if (ctx->order && ctx->order_len)
        ctx->order[(*ctx->order_len)++] = ctx->id;
}

static struct rect overlay_test_bounds(void *raw)
{
    const struct overlay_test_ctx *ctx = raw;
    return ctx->rect;
}

static const struct ui_overlay_ops overlay_test_ops = {
    .event = overlay_test_event,
    .render = overlay_test_render,
    .dismiss = overlay_test_dismiss,
    .bounds = overlay_test_bounds,
};


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_overlay_popup_stack_and_dismiss(void)
{
    ui_test_begin();

    struct ui_panel *bg = ui_panel_alloc_title(make_dim(200, 200), "bg");
    struct ui_panel *pop_p = ui_panel_alloc_menu(make_dim(120, 80));
    require_not_null(bg);
    require_not_null(pop_p);

    struct overlay_test_ctx p1 = {
        .rect = make_rect(100, 100, 120, 80),
        .panel = pop_p,
        .consume_click = true,
    };
    struct overlay_test_ctx p2 = {
        .rect = make_rect(210, 120, 100, 60),
    };

    expect(!ui_overlay_active());
    expect_eq(ui_overlay_count(), 0U);
    expect_null(ui_overlay_at(0));
    expect(!ui_overlay_blocks_panel(bg));

    expect(ui_overlay_push(ui_overlay_popup, &overlay_test_ops, &p1, pop_p));
    expect_eq(ui_overlay_count(), 1U);
    expect_eq(ui_overlay_at(0), &p1);
    expect_null(ui_overlay_at(1));
    expect(ui_overlay_active());
    expect(ui_overlay_has(&p1));
    expect(!ui_overlay_has_modal());
    expect(ui_overlay_blocks_panel(bg));
    expect(!ui_overlay_blocks_panel(pop_p));

    expect(ui_overlay_push(ui_overlay_popup, &overlay_test_ops, &p2, nullptr));
    expect_eq(ui_overlay_count(), 2U);
    expect_eq(ui_overlay_at(0), &p1);
    expect_eq(ui_overlay_at(1), &p2);
    expect_null(ui_overlay_at(2));
    expect(ui_overlay_blocks_panel(pop_p));

    // Clicking inside p1 (outside p2) dismisses p2 only and consumes click.
    ev_inject_mouse(make_pos(120, 120), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect_eq(p2.dismisses, 1);
    expect_eq(p1.dismisses, 0);
    expect(!ui_overlay_has(&p2));
    expect(ui_overlay_has(&p1));
    expect_null(ev_next_button(nullptr));
    ev_inject_reset();

    // Clicking inside p1 interior swallows buttons & scroll without dismissing p1.
    ev_inject_mouse(make_pos(120, 120), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ev_inject_scroll(0.0, -1.0);
    ui_overlay_event();
    expect_eq(p1.dismisses, 0);
    expect(ui_overlay_has(&p1));
    expect_null(ev_next_button(nullptr));
    expect_null(ev_next_scroll(nullptr));
    ev_inject_reset();

    // Escape dismisses top popup.
    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect_eq(p1.dismisses, 1);
    expect(!ui_overlay_active());
    expect_null(ev_next_key(nullptr));

    ui_panel_free(pop_p);
    ui_panel_free(bg);
    ui_test_end();
}

static void t_overlay_modal_blocks_input_and_renders(void)
{
    ui_test_begin();

    struct ui_panel *bg = ui_panel_alloc_title(make_dim(200, 200), "bg");
    require_not_null(bg);

    struct overlay_test_ctx modal = {
        .rect = make_rect(300, 200, 320, 180),
    };
    expect(ui_overlay_push(ui_overlay_modal, &overlay_test_ops, &modal, nullptr));
    expect(ui_overlay_has_modal());
    expect(ui_overlay_blocks_panel(bg));

    // Outside click does NOT dismiss a modal, and ALL input is swallowed.
    ev_inject_mouse(make_pos(10, 10), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ev_inject_key('a', ev_state_down, ev_mods_nil);
    ev_inject_text('a');
    ev_inject_scroll(1.0, -2.0);
    ui_overlay_event();
    expect(ui_overlay_has(&modal));
    expect_eq(modal.dismisses, 0);
    expect_null(ev_next_button(nullptr));
    expect_null(ev_next_key(nullptr));
    expect_null(ev_next_text(nullptr));
    expect_null(ev_next_scroll(nullptr));

    // Renders backdrop + modal with balanced layers.
    ui_overlay_render();
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    // Popping clears stack cleanly.
    ui_overlay_pop(&modal);
    expect(!ui_overlay_active());
    expect(!ui_overlay_has_modal());

    ui_panel_free(bg);
    ui_test_end();
}

static void t_overlay_clamp_popup(void)
{
    ui_test_begin();

    struct rect area = make_rect(0, 0, 400, 300);

    // Fits below anchor cleanly.
    struct rect r1 = ui_rect_clamp_popup(
            make_rect(20, 40, 80, 24), make_dim(120, 100), area, true);
    expect_eq(r1.x, 20);
    expect_eq(r1.y, 64);

    // Near bottom edge -> flips above anchor.
    struct rect r2 = ui_rect_clamp_popup(
            make_rect(20, 240, 80, 24), make_dim(120, 100), area, true);
    expect_eq(r2.x, 20);
    expect_eq(r2.y, 140);

    // Near right edge -> aligns right edge with anchor.
    struct rect r3 = ui_rect_clamp_popup(
            make_rect(350, 40, 40, 24), make_dim(120, 100), area, true);
    expect_eq(r3.x, 270);
    expect_eq(r3.y, 64);

    // Sideways submenu near right edge -> flips left of anchor.
    struct rect r4 = ui_rect_clamp_popup(
            make_rect(320, 50, 60, 24), make_dim(120, 100), area, false);
    expect_eq(r4.x, 200);
    expect_eq(r4.y, 50);

    ui_test_end();
}

static void t_overlay_clear_dismisses_top_down(void)
{
    ui_test_begin();

    int order[4] = {0};
    size_t order_len = 0;

    struct overlay_test_ctx p1 = { .id = 1, .order = order, .order_len = &order_len };
    struct overlay_test_ctx m1 = { .id = 2, .order = order, .order_len = &order_len };
    struct overlay_test_ctx p2 = { .id = 3, .order = order, .order_len = &order_len };

    expect(ui_overlay_push(ui_overlay_popup, &overlay_test_ops, &p1, nullptr));
    expect(ui_overlay_push(ui_overlay_modal, &overlay_test_ops, &m1, nullptr));
    expect(ui_overlay_push(ui_overlay_popup, &overlay_test_ops, &p2, nullptr));
    expect(ui_overlay_active());
    expect(ui_overlay_has_modal());

    ui_overlay_clear();
    expect(!ui_overlay_active());
    expect(!ui_overlay_has_modal());
    expect(!ui_overlay_has(&p1));
    expect(!ui_overlay_has(&m1));
    expect(!ui_overlay_has(&p2));
    expect_eq(p1.dismisses, 1);
    expect_eq(m1.dismisses, 1);
    expect_eq(p2.dismisses, 1);
    expect_eq(order_len, 3U);
    expect_eq(order[0], 3);
    expect_eq(order[1], 2);
    expect_eq(order[2], 1);

    ui_overlay_clear();
    expect_eq(order_len, 3U);

    ui_test_end();
}

static void t_overlay_deep_stack_render(void)
{
    ui_test_begin();

    struct ui_panel *bg = ui_panel_alloc_framed(make_dim(400, 300), "bg");
    require_not_null(bg);
    struct ui_slider sl = ui_slider(.value = 0.5, .min = 0.0, .max = 1.0);
    struct ui_color col = ui_color(.value = make_rgba(0xE8, 0x9F, 0x3C, 0xFF), .alpha = true);
    ui_layout_build(bg) {
        ui_item(&sl, .w = ui_grow(1));
        ui_item(&col);
    }

    // First render populates col.r so its swatch opens a color popover.
    render_clear();
    ui_panel_render(bg, make_rect(20, 20, 400, 300));
    ui_test_check_render_flush(test_loc_here());

    struct rect sw = ui_color_swatch_rect(&col);
    require(!rect_is_nil(sw));
    ev_inject_mouse(ui_test_rect_mid(sw), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_color_event(&col);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_color_event(&col);
    ev_inject_reset();
    expect(ui_color_is_open(&col));

    // Stack up to ui_overlay_cap overlays (color popover + menu + 6 modals) and render.
    int menu_owner = 0;
    ui_menu_begin(nullptr, &menu_owner, make_pos(80, 80));
    ui_menu_item(1, .text = "Item");
    ui_menu_open();
    expect(ui_menu_is_open(&menu_owner));

    struct ui_dialog *dlgs[ui_overlay_cap - 2] = {0};
    for (size_t i = 0; i < array_len(dlgs); ++i) {
        dlgs[i] = ui_dialog_alloc_confirm("Confirm", "Proceed?", "OK");
        require_not_null(dlgs[i]);
        ui_dialog_open(dlgs[i]);
        expect(ui_dialog_is_open(dlgs[i]));
    }

    ui_tooltip_set(make_rect(10, 10, 40, 20), ui_str_c("Tip"));

    render_clear();
    ui_panel_render(bg, make_rect(20, 20, 400, 300));
    ui_overlay_render();
    ui_tooltip_render();
    ui_test_check_render_flush(test_loc_here());

    for (size_t i = array_len(dlgs); i > 0; --i)
        ui_dialog_free(dlgs[i - 1]);
    ui_menu_close_popup();
    ui_overlay_clear();
    ui_tooltip_unset();
    ui_panel_free(bg);
    ui_test_check_teardown(test_loc_here());
    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case overlay_tests[] = {
    test_case(overlay_popup_stack_and_dismiss),
    test_case(overlay_modal_blocks_input_and_renders),
    test_case(overlay_clamp_popup),
    test_case(overlay_clear_dismisses_top_down),
    test_case(overlay_deep_stack_render),
};
