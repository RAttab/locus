/* panel_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_panel_alloc_and_resize(void)
{
    ui_test_begin();

    struct ui_panel *menu = ui_panel_alloc_menu(make_dim(0, 32));
    require_not_null(menu);
    expect_eq(menu->kind, ui_panel_menu);
    expect(menu->visible);
    expect_eq(menu->w.w, 0);
    expect_eq(menu->w.size.w, 0);
    expect_eq(menu->w.h, 32);

    struct ui_panel *title = ui_panel_alloc_title(make_dim(200, 120), "info");
    require_not_null(title);
    expect_eq(title->kind, ui_panel_title);
    expect(title->visible);
    expect_eq(title->w.w, 200);
    expect_eq(title->w.h, 120);

    struct ui_panel *framed = ui_panel_alloc_framed(make_dim(240, 160), "modal");
    require_not_null(framed);
    expect_eq(framed->kind, ui_panel_framed);
    expect_eq(framed->s, &ui_st.panel.framed);

    ui_panel_resize(title, make_dim(260, 0));
    expect_eq(title->w.w, 260);
    expect_eq(title->w.h, 120);
    expect_eq(title->w.size.w, 260);
    expect_eq(title->w.size.h, 120);

    ui_panel_free(nullptr);
    ui_panel_free(framed);
    ui_panel_free(title);
    ui_panel_free(menu);
    ui_test_end();
}

static void t_panel_show_hide_and_focus(void)
{
    ui_test_begin();

    struct ui_widget elem = make_ui_widget(make_dim(10, 10));
    struct ui_panel *p = ui_panel_alloc_title(make_dim(120, 80), "win");
    require_not_null(p);

    ui_focus_acquire(p, &elem);
    expect_eq(ui_focus_panel(), p);
    expect_eq(ui_focus_element(), &elem);

    ui_panel_hide(p);
    expect(!p->visible);
    expect_null(ui_focus_panel());
    expect_null(ui_focus_element());
    expect_eq(p->focus, &elem);

    ui_panel_focus(p);
    expect_null(ui_focus_panel());

    ui_panel_show(p);
    expect(p->visible);
    expect_eq(ui_focus_panel(), p);
    expect_eq(ui_focus_element(), &elem);

    ui_panel_free(p);
    ui_test_end();
}

static void t_panel_menu_focus_ignored(void)
{
    ui_test_begin();

    struct ui_panel *menu = ui_panel_alloc_menu(make_dim(200, 32));
    struct ui_panel *win = ui_panel_alloc_title(make_dim(200, 120), "win");
    require_not_null(menu);
    require_not_null(win);

    ui_panel_render(menu, make_rect(0, 0, 200, 32));
    ui_panel_render(win, make_rect(0, 32, 200, 120));
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    ui_panel_focus(win);
    expect_eq(ui_focus_panel(), win);

    ev_inject_mouse(make_pos(menu->w.x + 10, menu->w.y + 5), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(menu), ui_panel_ev_nil);
    expect_eq(ui_focus_panel(), win);
    ev_inject_reset();

    ui_panel_focus(menu);
    expect_eq(ui_focus_panel(), win);
    ui_panel_hide(menu);
    ui_panel_show(menu);
    expect(menu->visible);
    expect_eq(ui_focus_panel(), win);

    ui_panel_free(win);
    ui_panel_free(menu);
    ui_test_end();
}

static void t_panel_event_click_focus(void)
{
    ui_test_begin();

    struct ui_panel *win = ui_panel_alloc_title(make_dim(200, 120), "win");
    require_not_null(win);

    ui_panel_render(win, make_rect(0, 0, 200, 120));
    render_clear();

    ev_inject_mouse(make_pos(win->w.x + 10, win->w.y + win->w.h - 10), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_eq(ui_focus_panel(), win);
    ev_inject_reset();

    ev_inject_mouse(make_pos(win->w.x + 10, win->w.y + 4), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_null(ev_next_button(nullptr));
    ev_inject_reset();

    ev_inject_mouse(make_pos(900, 900), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_null(ui_focus_panel());
    ev_inject_reset();

    ui_panel_free(win);
    ui_test_end();
}

static void t_panel_event_close(void)
{
    ui_test_begin();

    struct ui_panel *win = ui_panel_alloc_title(make_dim(200, 120), "win");
    require_not_null(win);

    ui_panel_render(win, make_rect(0, 0, 200, 120));
    render_clear();

    struct rect cr = ui_panel_close_rect(win);
    struct pos close_mid = make_pos(cr.x + cr.w / 2, cr.y + cr.h / 2);
    ev_inject_mouse(close_mid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect(ui_capture_is(&win->w));

    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_close);
    expect(!win->visible);
    expect(!ui_capture_any());
    expect_eq(ui_panel_event(win), ui_panel_ev_skip);

    ui_panel_free(win);
    ui_test_end();
}

static void t_panel_event_tab_cycle(void)
{
    ui_test_begin();

    struct ui_panel *menu = ui_panel_alloc_menu(make_dim(200, 32));
    struct ui_panel *win = ui_panel_alloc_title(make_dim(200, 120), "form");
    require_not_null(menu);
    require_not_null(win);

    struct ui_input in = ui_input();
    struct ui_button btn = ui_button(.text = "ok");
    ui_layout_build(win) {
        ui_item(&in, .w = ui_grow(1));
        ui_item(&btn);
    }

    // Menu panel never consumes Tab.
    struct ui_button mbtn = ui_button(.text = "m");
    ui_layout_build(menu) { ui_item(&mbtn); }
    ev_inject_key(ev_key_tab, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(menu), ui_panel_ev_nil);
    expect_not_null(ev_next_key(nullptr));
    ev_inject_reset();

    // Unfocused titled panel does not consume Tab.
    ev_inject_key(ev_key_tab, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_null(ui_focus_element());
    expect_not_null(ev_next_key(nullptr));
    ev_inject_reset();

    // Focused titled panel cycles forward/backward on Tab/Shift+Tab.
    ui_panel_focus(win);
    ev_inject_key(ev_key_tab, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_eq(ui_focus_element(), &in.w);
    expect_null(ev_next_key(nullptr));

    ev_inject_key(ev_key_tab, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_eq(ui_focus_element(), &btn.w);
    expect_null(ev_next_key(nullptr));

    // Ctrl+Tab is left unconsumed.
    ev_inject_key(ev_key_tab, ev_state_down, ev_mods_ctrl);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_eq(ui_focus_element(), &btn.w);
    expect_not_null(ev_next_key(nullptr));
    ev_inject_reset();

    // When all widgets are hidden, Tab returns unconsumed.
    ui_widget_hide(&in.w);
    ui_widget_hide(&btn.w);
    expect_null(ui_focus_element());
    ev_inject_key(ev_key_tab, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_not_null(ev_next_key(nullptr));
    ev_inject_reset();

    ui_panel_free(win);
    ui_panel_free(menu);
    ui_test_end();
}

static void t_panel_event_consume_test(void)
{
    ui_test_begin();

    struct ui_panel *win = ui_panel_alloc_title(make_dim(160, 100), "win");
    require_not_null(win);

    ui_panel_render(win, make_rect(0, 0, 160, 100));
    render_clear();

    ui_panel_focus(win);
    ev_inject_mouse(make_pos(win->w.x + 10, win->w.y + 40), true);
    ev_inject_key('k', ev_state_down, ev_mods_nil);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);

    ui_panel_event_consume(win);
    expect_null(ev_next_key(nullptr));
    expect_null(ev_next_button(nullptr));

    ui_panel_free(win);
    ui_test_end();
}

static void t_panel_resize_reflow(void)
{
    ui_test_begin();

    struct ui_panel *side = ui_panel_alloc_title(make_dim(220, 0), "side");
    require_not_null(side);

    struct ui_list list = ui_list();
    strbuf_set_cstr(ui_list_add(&list, 1), "item");
    ui_layout_build(side) {
        ui_item(&list, .w = ui_grow(1), .h = ui_grow(1));
    }

    const unit dims[][2] = {
        { 220, 400 },
        { 180, 200 },
        { 4, 4 },
        { 320, 720 },
    };

    for (size_t i = 0; i < array_len(dims); ++i) {
        test_scope("pass=%zu dim=%ldx%ld", i, dims[i][0], dims[i][1]);

        struct rect area = make_rect(0, 32, dims[i][0], dims[i][1]);
        ui_panel_render(side, area);
        expect_eq(render_layer_push(1), 0);
        render_layer_pop();
        render_clear();

        struct rect content = ui_panel_content_rect(side, area);
        expect(rect_eq(side->content, content));
        if (dims[i][0] > side->s->pad.w * 2 && dims[i][1] > side->s->bar_h + side->s->pad.h * 2) {
            expect_eq(list.w.w, content.w);
            expect_eq(list.w.h, content.h);
        }
        else {
            expect_ge(content.w, 0);
            expect_ge(content.h, 0);
        }
    }

    ui_panel_free(side);
    ui_test_end();
}

static void t_panel_hide_capture_and_close_stolen(void)
{
    ui_test_begin();

    struct ui_panel *win = ui_panel_alloc_title(make_dim(200, 120), "win");
    require_not_null(win);

    struct ui_button btn = ui_button(.text = "Hold");
    ui_layout_build(win) { ui_item(&btn); }
    ui_panel_render(win, make_rect(0, 0, 200, 120));
    render_clear();

    // Hiding panel releases capture held by a child widget inside the panel.
    ui_capture_set(&btn.w, ev_button_left);
    expect(ui_capture_is(&btn.w));
    ui_panel_hide(win);
    expect(!ui_capture_any());

    // Stealing capture cancels close without closing the panel.
    ui_panel_show(win);
    ui_panel_render(win, make_rect(0, 0, 200, 120));
    render_clear();

    struct rect cr = ui_panel_close_rect(win);
    struct pos close_mid = make_pos(cr.x + cr.w / 2, cr.y + cr.h / 2);
    ev_inject_mouse(close_mid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect(ui_capture_is(&win->w));

    struct ui_widget thief = make_ui_widget(make_dim(10, 10));
    ui_capture_set(&thief, ev_button_left);
    ui_panel_render(win, make_rect(0, 0, 200, 120));
    render_clear();
    expect(!ui_capture_is(&win->w));
    expect(win->visible);

    ui_capture_release(&thief);
    ui_panel_free(win);
    ui_test_end();
}

static void t_panel_hide_deactivates_color_popover(void)
{
    ui_test_begin();

    struct ui_panel *win = ui_panel_alloc_title(make_dim(220, 140), "win");
    require_not_null(win);

    struct ui_color col = ui_color(
            .value = make_rgba(0xFF, 0x80, 0x20, 0xFF),
            .show_hex = true);
    ui_layout_build(win) {
        ui_item(&col);
    }
    ui_panel_render(win, make_rect(0, 0, 220, 140));
    render_clear();

    struct rect sw = ui_color_swatch_rect(&col);
    struct pos sw_mid = make_pos(sw.x + sw.w / 2, sw.y + sw.h / 2);
    ev_inject_mouse(sw_mid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_color_event(&col);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_color_event(&col);

    expect(ui_color_is_open(&col));
    expect(ui_overlay_active());

    ui_panel_hide(win);
    expect(!ui_color_is_open(&col));
    expect(!ui_overlay_active());
    expect(!ui_capture_any());

    ui_panel_free(win);
    ui_test_end();
}

static void t_panel_edge_drag_resize(void)
{
    ui_test_begin();

    struct ui_panel *win = ui_panel_alloc_title(make_dim(220, 0), "dock");
    require_not_null(win);
    ui_panel_set_resizable(win, (struct ui_panel_resize_opts) {
        .edges = ui_panel_edge_right,
        .min = make_dim(160, 0),
        .max = make_dim(360, 0),
    });

    ui_panel_render(win, make_rect(0, 0, 220, 400));
    render_clear();

    // Drag right edge +60px -> width grows to 280, height stays 0.
    ev_inject_mouse(make_pos(220, 200), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_eq(win->resize.active, ui_panel_edge_right);
    expect(ui_capture_is(&win->w));

    ev_inject_mouse(make_pos(280, 210), true);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_eq(win->w.size.w, 280);
    expect_eq(win->w.size.h, 0);

    // Clamp to max (360) and min (160).
    ev_inject_mouse(make_pos(900, 210), true);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_eq(win->w.size.w, 360);

    ev_inject_mouse(make_pos(10, 210), true);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_eq(win->w.size.w, 160);

    // Release stops resizing.
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_eq(win->resize.active, ui_panel_edge_none);
    expect(!ui_capture_any());

    // All-edge panel supports corner drag (left + top) and respects close button priority.
    ui_panel_resize(win, make_dim(220, 180));
    ui_panel_set_resizable(win, (struct ui_panel_resize_opts) {
        .edges = ui_panel_edge_all,
        .min = make_dim(140, 100),
        .max = make_dim(400, 300),
    });
    ui_panel_render(win, make_rect(100, 100, 220, 180));
    render_clear();

    ev_inject_mouse(make_pos(100, 100), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_eq(win->resize.active, ui_panel_edge_left | ui_panel_edge_top);

    ev_inject_mouse(make_pos(80, 70), true);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_eq(win->w.size.w, 240);
    expect_eq(win->w.size.h, 210);

    // Disabling resize mid-drag cleanly releases capture.
    ui_panel_set_resizable(win, (struct ui_panel_resize_opts) {0});
    expect_eq(win->resize.active, ui_panel_edge_none);
    expect(!ui_capture_any());

    // Close button still wins over top/right edge hit zone.
    ui_panel_set_resizable(win, (struct ui_panel_resize_opts) { .edges = ui_panel_edge_all });
    struct rect cr = ui_panel_close_rect(win);
    ev_inject_mouse(make_pos(cr.x + cr.w / 2, cr.y + cr.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_eq(win->resize.active, ui_panel_edge_none);
    expect(ui_capture_is(&win->w));

    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_close);
    expect(!win->visible);

    // Unbounded docked (!movable) panel clamps right/bottom and left/top drags to engine_area().
    struct rect area = engine_area();
    struct ui_panel *dock = ui_panel_alloc_title(make_dim(220, 180), "dock_area");
    require_not_null(dock);
    expect(!dock->movable);
    ui_panel_set_resizable(dock, (struct ui_panel_resize_opts) {
        .edges = ui_panel_edge_all,
    });
    ui_panel_render(dock, make_rect(200, 150, 220, 180));
    render_clear();

    ev_inject_mouse(make_pos(420, 330), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(dock), ui_panel_ev_nil);
    expect_eq(dock->resize.active, ui_panel_edge_right | ui_panel_edge_bottom);

    ev_inject_mouse(make_pos(area.x + area.w + 500, area.y + area.h + 500), true);
    expect_eq(ui_panel_event(dock), ui_panel_ev_nil);
    expect_eq(dock->w.size.w, (area.x + area.w) - 200);
    expect_eq(dock->w.size.h, (area.y + area.h) - 150);

    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_panel_event(dock), ui_panel_ev_nil);
    expect(!ui_capture_any());

    ui_panel_resize(dock, make_dim(220, 180));
    ui_panel_render(dock, make_rect(200, 150, 220, 180));
    render_clear();

    ev_inject_mouse(make_pos(200, 150), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(dock), ui_panel_ev_nil);
    expect_eq(dock->resize.active, ui_panel_edge_left | ui_panel_edge_top);

    ev_inject_mouse(make_pos(area.x - 500, area.y - 400), true);
    expect_eq(ui_panel_event(dock), ui_panel_ev_nil);
    expect_eq(dock->w.x, area.x);
    expect_eq(dock->w.y, area.y);
    expect_eq(dock->w.size.w, (200 + 220) - area.x);
    expect_eq(dock->w.size.h, (150 + 180) - area.y);

    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_panel_event(dock), ui_panel_ev_nil);
    expect(!ui_capture_any());

    ui_panel_free(dock);
    ui_panel_free(win);
    ui_test_end();
}

static void t_panel_auto_section_and_scroll_events(void)
{
    ui_test_begin();

    struct ui_panel *win = ui_panel_alloc_title(make_dim(220, 140), "auto");
    require_not_null(win);

    struct ui_scroll outer_sc = ui_scroll_new(ui_scroll_vert);
    struct ui_scroll inner_sc = ui_scroll_new(ui_scroll_vert);
    struct ui_section sec = ui_section_w(.text = "Group", .open = true);
    struct ui_widget tall_inner = make_ui_widget(make_dim(100, 300));
    struct ui_widget tall_outer = make_ui_widget(make_dim(100, 300));

    ui_layout_build(win) {
        ui_col(.scroll = &outer_sc, .w = ui_grow(1), .h = ui_grow(1)) {
            ui_section(&sec) {
                ui_col(.scroll = &inner_sc, .w = ui_grow(1), .h = ui_px(60)) {
                    ui_item(&tall_inner);
                }
            }
            ui_item(&tall_outer);
        }
    }

    ui_panel_render(win, make_rect(0, 0, 220, 140));
    render_clear();

    // Wheel over nested inner scroll container scrolls inner first, leaving outer at 0.
    struct rect ivp = ui_scroll_viewport(&inner_sc);
    ev_inject_mouse(make_pos(ivp.x + ivp.w / 2, ivp.y + ivp.h / 2), true);
    ev_inject_scroll(0.0, -2.0);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    ui_panel_event_consume(win);
    expect_gt(ui_scroll_offset(&inner_sc).y, 0);
    expect_eq(ui_scroll_offset(&outer_sc).y, 0);

    // Clicking the section header collapses it automatically via ui_panel_event().
    struct pos smid = make_pos(sec.w.x + sec.w.w / 2, sec.w.y + sec.w.h / 2);
    ev_inject_mouse(smid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect(!sec.open);
    expect(!ui_node_is_visible(&win->layout, sec.content));

    // Wheel over outer container (now outside collapsed inner) scrolls outer automatically.
    ui_panel_render(win, make_rect(0, 0, 220, 140));
    render_clear();
    struct rect ovp = ui_scroll_viewport(&outer_sc);
    ev_inject_mouse(make_pos(ovp.x + ovp.w / 2, ovp.y + ovp.h - 4), true);
    ev_inject_scroll(0.0, -2.0);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    ui_panel_event_consume(win);
    expect_gt(ui_scroll_offset(&outer_sc).y, 0);

    ui_panel_free(win);
    ui_test_end();
}

static void t_panel_framed_move_and_anchored_resize(void)
{
    ui_test_begin();

    struct ui_panel *win = ui_panel_alloc_framed(make_dim(300, 200), "MoveMe");
    require_not_null(win);
    expect(win->movable);
    ui_panel_set_resizable(win, (struct ui_panel_resize_opts) {
        .edges = ui_panel_edge_all,
        .min = make_dim(180, 120),
    });

    ui_panel_render(win, make_rect(400, 300, 300, 200));
    render_clear();

    // Drag titlebar (+120, -80) moves panel cleanly.
    struct pos title_pt = make_pos(480, 312);
    ev_inject_mouse(title_pt, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_eq(win->drag.mode, ui_panel_drag_move);
    expect(ui_capture_is(&win->w));

    ev_inject_mouse(make_pos(title_pt.x + 120, title_pt.y - 80), true);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_eq(win->w.x, 520);
    expect_eq(win->w.y, 220);

    // Dragging way off top/left clamps titlebar inside viewport.
    ev_inject_mouse(make_pos(-2000, -2000), true);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_eq(win->w.y, 0);
    expect_gt(win->w.x + win->w.w, 0);

    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_eq(win->drag.mode, ui_panel_drag_none);
    expect(!ui_capture_any());

    // Re-position cleanly and drag top-left corner (-40, -30): bottom-right stays anchored.
    ui_panel_render(win, make_rect(400, 300, 300, 200));
    render_clear();
    ev_inject_mouse(make_pos(400, 300), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_eq(win->drag.mode, ui_panel_drag_resize);
    expect_eq(win->resize.active, ui_panel_edge_left | ui_panel_edge_top);

    ev_inject_mouse(make_pos(360, 270), true);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_eq(win->w.x, 360);
    expect_eq(win->w.y, 270);
    expect_eq(win->w.w, 340);
    expect_eq(win->w.h, 230);
    expect_eq(win->w.x + win->w.w, 700);
    expect_eq(win->w.y + win->w.h, 500);

    // Dragging top-left past min size clamps without sliding bottom-right anchor.
    ev_inject_mouse(make_pos(900, 900), true);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect_eq(win->w.w, 180);
    expect_eq(win->w.h, 120);
    expect_eq(win->w.x + win->w.w, 700);
    expect_eq(win->w.y + win->w.h, 500);

    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_panel_event(win), ui_panel_ev_nil);
    expect(!ui_capture_any());

    // Docked panel is not movable by default.
    struct ui_panel *dock = ui_panel_alloc_title(make_dim(220, 200), "Dock");
    require_not_null(dock);
    expect(!dock->movable);
    ui_panel_render(dock, make_rect(0, 0, 220, 200));
    render_clear();
    ev_inject_mouse(make_pos(80, 12), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(dock), ui_panel_ev_nil);
    expect_eq(dock->drag.mode, ui_panel_drag_none);
    ev_inject_reset();

    ui_panel_free(dock);
    ui_panel_free(win);
    ui_test_end();
}

static void t_panel_tiny_close_rect_clamped(void)
{
    ui_test_begin();

    struct ui_panel *win = ui_panel_alloc_title(make_dim(12, 10), "tiny");
    require_not_null(win);

    // Sub-16px rect: close button stays strictly inside titlebar bounds.
    struct rect r1 = make_rect(10, 20, 12, 10);
    ui_panel_solve(win, r1);
    struct rect c1 = ui_panel_close_rect(win);
    expect_gt(c1.w, 0);
    expect_gt(c1.h, 0);
    expect_ge(c1.x, r1.x);
    expect_ge(c1.y, r1.y);
    expect_le(c1.x + c1.w, r1.x + r1.w);
    expect_le(c1.y + c1.h, r1.y + r1.h);

    // Degenerate <= 4px width: close button collapses cleanly to rect_nil().
    ui_panel_solve(win, make_rect(10, 20, 4, 4));
    expect(rect_is_nil(ui_panel_close_rect(win)));
    ui_panel_solve(win, make_rect(10, 20, 3, 24));
    expect(rect_is_nil(ui_panel_close_rect(win)));

    ui_panel_free(win);
    ui_test_end();
}

static void t_panel_elem_list_ids_and_popup_teardown(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(240, 180), "Panel");
    require_not_null(p);
    ui_widget_set_id(p, "root_panel");

    struct ui_button btn = ui_button(.text = "Act", .id = "act");
    struct ui_color col = ui_color(.value = make_rgba(0x40, 0x80, 0xC0, 0xFF), .id = "tint");
    ui_layout_build(p) {
        ui_col(.w = ui_grow(1), .gap = ui_gap_sm, .id_prefix = "sec.") {
            ui_item(&btn);
            ui_item(&col);
        }
    }
    ui_panel_render(p, make_rect(10, 10, 240, 180));
    render_clear();

    // ui_panel_elem resolves layout IDs, <color>.swatch, panel, root_panel, close, and menu.
    expect(rect_eq(ui_panel_elem(p, str_lit("panel")), p->w.r));
    expect(rect_eq(ui_panel_elem(p, str_lit("root_panel")), p->w.r));
    expect(rect_eq(ui_panel_elem(p, str_lit("close")), ui_panel_close_rect(p)));
    expect(rect_eq(ui_panel_elem(p, str_lit("sec.act")), ui_widget_visible_rect(&btn.w)));
    expect(rect_eq(ui_panel_elem(p, str_lit("sec.tint.swatch")), ui_color_swatch_rect(&col)));
    expect(rect_is_nil(ui_panel_elem(p, str_lit("menu"))));
    expect(rect_is_nil(ui_panel_elem(p, str_lit("missing"))));

    // Open color popover -> sec.tint.popover resolves and panel_hide closes cleanly without stale focus.
    struct rect sw = ui_panel_elem(p, str_lit("sec.tint.swatch"));
    ev_inject_mouse(ui_test_rect_mid(sw), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_color_poll(&col), ui_color_ev_none);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_color_poll(&col), ui_color_ev_none);
    ev_inject_reset();
    expect(ui_color_is_open(&col));
    expect(rect_eq(ui_panel_elem(p, str_lit("sec.tint.popover")), ui_color_popover_rect()));
    ui_panel_hide(p);
    expect(!ui_color_is_open(&col));
    expect_null(ui_focus_panel());
    expect_null(ui_focus_element());
    expect(rect_is_nil(ui_panel_elem(p, str_lit("sec.act"))));

    // Open menu owned by panel -> ui_panel_elem("menu") and ui_panel_list_ids include "menu".
    ui_panel_show(p);
    int menu_owner = 1;
    ui_menu_begin(p, &menu_owner, make_pos(20, 20));
    ui_menu_set_searchable(true);
    ui_menu_item(1, .text = "Item");
    ui_menu_open();
    expect(rect_eq(ui_panel_elem(p, str_lit("menu")), ui_menu_rect(0)));

    ui_id_arr ids = {0};
    ui_panel_list_ids(p, &ids);
    bool has_root = false, has_act = false, has_sw = false, has_menu = false;
    for (size_t i = 0; i < ids.len; ++i) {
        if (strcmp(ids.v[i], "root_panel") == 0) has_root = true;
        if (strcmp(ids.v[i], "sec.act") == 0) has_act = true;
        if (strcmp(ids.v[i], "sec.tint.swatch") == 0) has_sw = true;
        if (strcmp(ids.v[i], "menu") == 0) has_menu = true;
    }
    expect(has_root);
    expect(has_act);
    expect(has_sw);
    expect(has_menu);
    arr_free(&ids);

    // Freeing panel while searchable menu is open closes menu cleanly with zero focus leak.
    ui_panel_free(p);
    expect(!ui_menu_is_open(nullptr));
    expect_null(ui_menu_owner_panel());
    expect_null(ui_focus_panel());
    expect_null(ui_focus_element());
    ui_test_end();
}


static void panel_clip_gl_render(void *ctx)
{
    struct ui_panel *p = ctx;
    render_layer l = render_layer_push(1);
    render_rect(l, engine_area(), (struct render_rect_opts) { .fill = rgba_black() });
    if (p) ui_panel_render(p, make_rect(0, 0, 100, 100));
    render_layer_pop();
}

static void t_panel_clips_overflowing_content(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(256, 128),
        .no_msaa = true,
    })));
    ev_inject_reset();
    ui_init();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(100, 100), "clip");
    require_not_null(p);
    struct ui_button left = ui_button(.text = "Left");
    struct ui_label wide = ui_label(.text = "WWWWWWWWWWWWWWWWWWWWWWWWWWWW");
    ui_layout_build(p) {
        ui_row(.w = ui_grow(1), .gap = ui_gap_xs) {
            ui_item(&left);
            ui_item(&wide);
        }
    }
    engine_set_host((struct engine_host) {
        .ctx = p,
        .render = panel_clip_gl_render,
    });

    engine_step();
    locus_cleanup(image_free) struct image cap = engine_capture();
    require(!image_is_nil(cap));
    expect_gt(wide.w.x + wide.w.w, p->w.x + p->w.w);

    // Every pixel outside panel->w.r (x >= 102) must remain pure black background.
    bool leaked = false;
    for (uint32_t y = 0; y < 100 && !leaked; ++y) {
        for (uint32_t x = 102; x < 240; ++x) {
            struct rgba px = *image_at(&cap, x, y);
            if (px.r || px.g || px.b) {
                leaked = true;
                break;
            }
        }
    }
    expect(!leaked);

    engine_set_host((struct engine_host) {0});
    ui_panel_free(p);
    ui_close();
    engine_close();
    ev_inject_reset();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case panel_tests[] = {
    test_case(panel_alloc_and_resize),
    test_case(panel_show_hide_and_focus),
    test_case(panel_menu_focus_ignored),
    test_case(panel_event_click_focus),
    test_case(panel_event_close),
    test_case(panel_event_tab_cycle),
    test_case(panel_event_consume_test),
    test_case(panel_resize_reflow),
    test_case(panel_hide_capture_and_close_stolen),
    test_case(panel_hide_deactivates_color_popover),
    test_case(panel_edge_drag_resize),
    test_case(panel_auto_section_and_scroll_events),
    test_case(panel_framed_move_and_anchored_resize),
    test_case(panel_tiny_close_rect_clamped),
    test_case(panel_elem_list_ids_and_popup_teardown),
    test_case(panel_clips_overflowing_content),
};
