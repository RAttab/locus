/* input_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct pos input_rect_center(struct rect r)
{
    return make_pos(r.x + (r.w / 2), r.y + (r.h / 2));
}

static void input_send_str(struct ui_input *in, const char *str)
{
    for (const char *p = str; *p; ++p) {
        ev_test_key((uint16_t) (unsigned char) *p, ev_state_down, ev_mods_nil);
        (void) ui_input_event(in);
    }
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void input_standalone_and_click(void)
{
    ui_test_begin();

    struct ui_layout layout = ui_test_layout();
    struct ui_input in = ui_input_new(nullptr, 10);
    expect_null(in.panel);

    ui_input_set(&in, "hello");
    ui_input_render(&in, &layout);
    render_clear();

    // Click at col 3 inside input box.
    struct dim cell = engine_cell();
    ev_test_mouse(make_pos(in.w.x + 3 * cell.w, in.w.y + in.s.pad.h), true);
    ev_test_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect(!ui_input_event(&in));
    expect_eq(ui_focus_panel(), nullptr);
    expect_eq(ui_focus_element(), &in);
    expect_eq(in.carret, 3);
    expect_null(ev_next_button(nullptr));

    // Click outside blurs standalone input.
    ev_test_mouse(make_pos(500, 500), true);
    ev_test_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_input_event(&in);
    expect_null(ui_focus_element());
    expect_not_null(ev_next_button(nullptr));

    ui_input_free(&in);
    ui_test_end();
}

static void input_cross_panel_memory(void)
{
    ui_test_begin();

    struct ui_panel *p1 = ui_panel_alloc_title(make_dim(160, 80), ui_str_c("p1"));
    struct ui_panel *p2 = ui_panel_alloc_title(make_dim(160, 80), ui_str_c("p2"));
    require_not_null(p1);
    require_not_null(p2);

    struct ui_input in1 = ui_input_new(p1, 10);
    struct ui_input in2 = ui_input_new(p2, 10);
    expect_eq(in1.panel, p1);
    expect_eq(in2.panel, p2);

    struct ui_layout root = ui_test_layout();
    struct ui_layout l1 = ui_panel_render(p1, &root);
    ui_input_render(&in1, &l1);
    render_layer_pop();

    struct ui_layout l2 = ui_panel_render(p2, &root);
    ui_input_render(&in2, &l2);
    render_layer_pop();
    render_clear();

    // Focus in1 in p1, then click in2 in p2 (both orders).
    ui_input_focus(&in1);
    expect_eq(ui_focus_element(), &in1);
    expect_eq(p1->focus, &in1);

    ev_test_mouse(input_rect_center(in2.w), true);
    ev_test_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_panel_event(p2);
    (void) ui_panel_event(p1);
    ev_test_reset();

    ev_test_mouse(input_rect_center(in2.w), true);
    ev_test_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_input_event(&in2);
    expect_eq(ui_focus_element(), &in2);

    // Even when in1 sees the click-up outside its bounds, p1->focus must stay &in1.
    (void) ui_input_event(&in1);
    expect_eq(p1->focus, &in1);
    expect_eq(ui_focus_panel(), p2);
    expect_eq(ui_focus_element(), &in2);

    // Clicking empty space in p2 does not clear p1's remembered focus either.
    ev_test_mouse(make_pos(p2->w.x + 2, p2->w.y + p2->w.h - 2), true);
    ev_test_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_input_event(&in2);
    expect_null(ui_focus_element());
    expect_null(p2->focus);
    (void) ui_input_event(&in1);
    expect_eq(p1->focus, &in1);

    // Switching back to p1 restores &in1.
    ui_panel_focus(p1);
    expect_eq(ui_focus_panel(), p1);
    expect_eq(ui_focus_element(), &in1);

    ui_input_free(&in2);
    ui_input_free(&in1);
    ui_panel_free(p2);
    ui_panel_free(p1);
    ui_test_end();
}

static void input_editing_and_clipboard(void)
{
    ui_test_begin();

    struct ui_input in = ui_input_new(nullptr, 4);
    struct ui_input dst = ui_input_new(nullptr, 8);
    ui_input_focus(&in);

    input_send_str(&in, "ab");
    ev_test_key('c', ev_state_down, ev_mods_shift);
    (void) ui_input_event(&in);
    ev_test_key('1', ev_state_down, ev_mods_shift);
    (void) ui_input_event(&in);

    const char *s = nullptr;
    expect_eq(ui_input_get_str(&in, &s), 4);
    expect_str_eq(s, "abC!");
    expect_eq(in.carret, 4);
    expect_eq(in.view.col, 1);

    // Horizontal view scroll past view.len = 4.
    input_send_str(&in, "xy");
    expect_str_eq(strbuf_cstr(&in.buf), "abC!xy");
    expect_eq(in.carret, 6);
    expect_eq(in.view.col, 3);

    ev_test_key(ev_key_home, ev_state_down, ev_mods_nil);
    (void) ui_input_event(&in);
    expect_eq(in.carret, 0);
    expect_eq(in.view.col, 0);

    ev_test_key(ev_key_right, ev_state_down, ev_mods_nil);
    ev_test_key(ev_key_delete, ev_state_down, ev_mods_nil);
    (void) ui_input_event(&in);
    expect_str_eq(strbuf_cstr(&in.buf), "aC!xy");

    ev_test_key(ev_key_end, ev_state_down, ev_mods_nil);
    ev_test_key(ev_key_left, ev_state_down, ev_mods_nil);
    ev_test_key(ev_key_backspace, ev_state_down, ev_mods_nil);
    (void) ui_input_event(&in);
    expect_str_eq(strbuf_cstr(&in.buf), "aC!y");

    // Copy & paste via Ctrl+C / Ctrl+V.
    ev_test_key('c', ev_state_down, ev_mods_ctrl);
    (void) ui_input_event(&in);
    expect_str_eq(ui_clipboard_str(), "aC!y");

    ui_input_focus(&dst);
    ev_test_key('v', ev_state_down, ev_mods_ctrl);
    expect(!ui_input_event(&dst));
    expect_str_eq(strbuf_cstr(&dst.buf), "aC!y");
    expect_eq(dst.carret, 4);

    // Return returns true and consumes key.
    ev_test_key(ev_key_return, ev_state_down, ev_mods_nil);
    expect(ui_input_event(&dst));
    expect_null(ev_next_key(nullptr));

    ui_input_free(&dst);
    ui_input_free(&in);
    ui_test_end();
}

static void input_unconsumed_and_cycle(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(120, 120), ui_str_c("form"));
    require_not_null(p);

    struct ui_input a = ui_input_new(p, 8);
    struct ui_input b = ui_input_new(p, 8);
    struct ui_input c = ui_input_new(p, 8);
    struct ui_input *fields[] = { &a, &b, &c };

    // Escape, Tab, Ctrl+S, Alt+A remain unconsumed by ui_input_event().
    ui_input_focus(&a);
    ev_test_key(ev_key_escape, ev_state_down, ev_mods_nil);
    expect(!ui_input_event(&a));
    expect_not_null(ev_next_key(nullptr));
    ev_test_reset();

    ev_test_key('s', ev_state_down, ev_mods_ctrl);
    expect(!ui_input_event(&a));
    expect_not_null(ev_next_key(nullptr));
    ev_test_reset();

    ev_test_key('a', ev_state_down, ev_mods_alt);
    expect(!ui_input_event(&a));
    expect_not_null(ev_next_key(nullptr));
    ev_test_reset();

    // Panel focused without element focused -> Tab focuses first field.
    ui_focus_release(p, &a);
    expect_eq(ui_focus_panel(), p);
    expect_null(ui_focus_element());

    ev_test_key(ev_key_tab, ev_state_down, ev_mods_nil);
    expect(ui_input_cycle(fields, array_len(fields)));
    expect_eq(ui_focus_element(), &a);
    expect_null(ev_next_key(nullptr));

    // Tab advances forward and wraps: a -> b -> c -> a.
    ev_test_key(ev_key_tab, ev_state_down, ev_mods_nil);
    expect(ui_input_cycle(fields, array_len(fields)));
    expect_eq(ui_focus_element(), &b);

    ev_test_key(ev_key_tab, ev_state_down, ev_mods_nil);
    expect(ui_input_cycle(fields, array_len(fields)));
    expect_eq(ui_focus_element(), &c);

    ev_test_key(ev_key_tab, ev_state_down, ev_mods_nil);
    expect(ui_input_cycle(fields, array_len(fields)));
    expect_eq(ui_focus_element(), &a);

    // Shift+Tab cycles backward and wraps: a -> c -> b.
    ev_test_key(ev_key_tab, ev_state_down, ev_mods_shift);
    expect(ui_input_cycle(fields, array_len(fields)));
    expect_eq(ui_focus_element(), &c);

    ev_test_key(ev_key_tab, ev_state_down, ev_mods_shift);
    expect(ui_input_cycle(fields, array_len(fields)));
    expect_eq(ui_focus_element(), &b);

    // Ctrl+Tab is ignored and left unconsumed.
    ev_test_key(ev_key_tab, ev_state_down, ev_mods_ctrl);
    expect(!ui_input_cycle(fields, array_len(fields)));
    expect_not_null(ev_next_key(nullptr));
    ev_test_reset();

    // Panel focused without element focused -> Shift+Tab selects last field.
    ui_focus_release(p, &b);
    expect_eq(ui_focus_panel(), p);
    expect_null(ui_focus_element());
    ev_test_key(ev_key_tab, ev_state_down, ev_mods_shift);
    expect(ui_input_cycle(fields, array_len(fields)));
    expect_eq(ui_focus_element(), &c);
    expect_null(ev_next_key(nullptr));

    // Multiple Tab events in a single frame advance twice: c -> a -> b.
    ev_test_key(ev_key_tab, ev_state_down, ev_mods_nil);
    ev_test_key(ev_key_tab, ev_state_down, ev_mods_nil);
    expect(ui_input_cycle(fields, array_len(fields)));
    expect_eq(ui_focus_element(), &b);
    expect_null(ev_next_key(nullptr));

    ui_input_free(&c);
    ui_input_free(&b);
    ui_input_free(&a);
    ui_panel_free(p);
    ui_test_end();
}

static void input_cycle_boundaries(void)
{
    ui_test_begin();

    // len == 0 returns false without consuming Tab.
    ev_test_key(ev_key_tab, ev_state_down, ev_mods_nil);
    expect(!ui_input_cycle(nullptr, 0));
    expect_not_null(ev_next_key(nullptr));
    ev_test_reset();

    // Standalone (panel == nullptr) when unfocused returns false without consuming Tab.
    struct ui_input solo = ui_input_new(nullptr, 8);
    struct ui_input *solo_list[] = { &solo };
    expect_null(ui_focus_element());

    ev_test_key(ev_key_tab, ev_state_down, ev_mods_nil);
    expect(!ui_input_cycle(solo_list, array_len(solo_list)));
    expect_not_null(ev_next_key(nullptr));
    ev_test_reset();

    // Single-element panel list with Tab and Shift+Tab keeps focus on that element.
    struct ui_panel *p = ui_panel_alloc_title(make_dim(120, 120), ui_str_c("one"));
    require_not_null(p);

    struct ui_input one = ui_input_new(p, 8);
    struct ui_input *one_list[] = { &one };
    ui_panel_focus(p);
    expect_null(ui_focus_element());

    ev_test_key(ev_key_tab, ev_state_down, ev_mods_nil);
    expect(ui_input_cycle(one_list, array_len(one_list)));
    expect_eq(ui_focus_element(), &one);
    expect_null(ev_next_key(nullptr));

    ev_test_key(ev_key_tab, ev_state_down, ev_mods_shift);
    expect(ui_input_cycle(one_list, array_len(one_list)));
    expect_eq(ui_focus_element(), &one);
    expect_null(ev_next_key(nullptr));

    ui_input_free(&one);
    ui_panel_free(p);
    ui_input_free(&solo);
    ui_test_end();
}

static void input_parsers(void)
{
    ui_test_begin();

    struct ui_input in = ui_input_new(nullptr, 16);
    const char *s = nullptr;
    uint64_t u = 0;
    struct symbol sym = {0};

    ui_input_set(&in, "  alpha ");
    expect_eq(ui_input_get_str(&in, &s), 6);
    expect_str_eq(s, "alpha ");

    ui_input_set(&in, " 42 ");
    expect(ui_input_get_u64(&in, &u));
    expect_eq(u, 42);

    ui_input_set(&in, "12x");
    expect(!ui_input_get_u64(&in, &u));

    ui_input_set(&in, " 0xbeef ");
    expect(ui_input_get_hex(&in, &u));
    expect_eq(u, 0xbeef);

    ui_input_set(&in, "nope");
    expect(!ui_input_get_hex(&in, &u));

    ui_input_set(&in, "foo_bar");
    expect(ui_input_get_symbol(&in, &sym));
    expect_str_eq(sym.c, "foo_bar");

    ui_input_clear(&in);
    expect(!ui_input_get_symbol(&in, &sym));

    ui_input_free(&in);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case input_tests[] = {
    test_case(input_standalone_and_click),
    test_case(input_cross_panel_memory),
    test_case(input_editing_and_clipboard),
    test_case(input_unconsumed_and_cycle),
    test_case(input_cycle_boundaries),
    test_case(input_parsers),
};
