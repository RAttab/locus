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

    struct rect target = make_rect(10, 10, 40, 20);
    ui_tooltip_set(target, ui_str_c("line1\nsecond_line"));

    // Outside target -> no-op.
    ev_inject_mouse(make_pos(200, 200), true);
    ui_tooltip_render();
    expect(ui_tooltip_active());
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
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    ui_tooltip_unset();
    ui_tooltip_render();
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();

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

static struct ui_shortcut tooltip_test_shortcut_fn(uint64_t cmd)
{
    if (cmd == 1) return make_ui_shortcut('s', ev_mods_ctrl);
    if (cmd == 2) return make_ui_shortcut('?', ev_mods_nil);
    return ui_shortcut_nil();
}

static void t_tooltip_cmd_shortcut_hook(void)
{
    ui_test_begin();

    struct rect target = make_rect(10, 10, 40, 20);

    // Without shortcut_fn, base text is shown and empty text unsets tooltip.
    ui_tooltip_set_cmd(target, ui_str_c("Save"), 1);
    expect(ui_tooltip_active());
    expect_str_eq(ui_tooltip_str().str, "Save");

    ui_tooltip_set_cmd(target, ui_str_c(""), 1);
    expect(!ui_tooltip_active());
    expect_eq(ui_tooltip_str().len, 0U);

    // With shortcut_fn, non-nil shortcut appends " (<shortcut>)" or shows "<shortcut>".
    ui_tooltip_set_shortcut_fn(tooltip_test_shortcut_fn);
    ui_tooltip_set_cmd(target, ui_str_c("Save"), 1);
    expect(ui_tooltip_active());
    expect_str_eq(ui_tooltip_str().str, "Save (Ctrl+S)");

    ui_tooltip_set_cmd(target, ui_str_c(""), 2);
    expect(ui_tooltip_active());
    expect_str_eq(ui_tooltip_str().str, "?");

    ui_tooltip_set_cmd(target, ui_str_c(""), 999);
    expect(!ui_tooltip_active());

    // Hovering layout widgets with .cmd resolves shortcut automatically.
    struct ui_panel *p = ui_panel_alloc_title(make_dim(260, 140), "cmd_tip");
    require_not_null(p);

    struct ui_button b_tip = ui_button(.text = "Save", .tooltip = "Save project", .cmd = 1);
    struct ui_button b_only = ui_button(.text = "Help", .cmd = 2);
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

    // ui_tooltip_close() / ui_tooltip_init() resets shortcut_fn.
    ui_tooltip_close();
    ui_tooltip_init();
    ui_tooltip_set_cmd(target, ui_str_c("Save"), 1);
    expect(ui_tooltip_active());
    expect_str_eq(ui_tooltip_str().str, "Save");

    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case tooltip_tests[] = {
    test_case(tooltip_set_and_unset),
    test_case(tooltip_render),
    test_case(tooltip_owned_and_lifecycle),
    test_case(tooltip_cmd_shortcut_hook),
};
