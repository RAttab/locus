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
        ev_inject_text((uint32_t) (unsigned char) *p);
        (void) ui_input_event(in);
    }
}

static void input_check_unconsumed_key(
        struct test_loc loc, struct ui_input *in, uint32_t key, uint16_t mods)
{
    test_scope_push(loc, "key=%u mods=%u", key, mods);
    ev_inject_key(key, ev_state_down, mods);
    expect(!ui_input_event(in));
    expect_not_null(ev_next_key(nullptr));
    ev_inject_reset();
    test_scope_pop();
}

static void input_check_tab(
        struct test_loc loc,
        struct ui_panel *p,
        uint16_t mods,
        const void *exp_elem,
        bool exp_consumed)
{
    test_scope_push(loc, "mods=%u exp_elem=%p", mods, exp_elem);
    ev_inject_key(ev_key_tab, ev_state_down, mods);
    expect_eq(ui_panel_event(p), ui_panel_ev_nil);
    expect_eq(ui_focus_element(), exp_elem);
    if (exp_consumed) expect_null(ev_next_key(nullptr));
    else expect_not_null(ev_next_key(nullptr));
    ev_inject_reset();
    test_scope_pop();
}

static void input_check_click_caret(
        struct test_loc loc,
        struct ui_input *in,
        unit rel_x,
        size_t exp_caret)
{
    test_scope_push(loc, "rel_x=%ld exp_caret=%zu", rel_x, exp_caret);
    ev_inject_mouse(make_pos(in->w.x + in->s.pad.w + rel_x, in->w.y + in->s.pad.h), true);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_input_event(in);
    expect_eq(in->carret, exp_caret);
    ev_inject_reset();
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_input_standalone_and_click(void)
{
    ui_test_begin();

    struct ui_layout layout = ui_test_layout();
    struct ui_input in = ui_input_new(nullptr, 10);
    expect_null(in.w.panel);

    ui_input_set(&in, "hello");
    ui_input_render(&in, &layout);
    render_clear();

    // Click at col 3 inside input box.
    unit col3_x = font_cursor(in.s.font, strbuf_str(&in.buf), 3).x;
    ev_inject_mouse(make_pos(in.w.x + in.s.pad.w + col3_x, in.w.y + in.s.pad.h), true);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect(!ui_input_event(&in));
    expect_eq(ui_focus_panel(), nullptr);
    expect_eq(ui_focus_element(), &in.w);
    expect_eq(in.carret, 3);
    expect_null(ev_next_button(nullptr));

    // Click outside blurs standalone input.
    ev_inject_mouse(make_pos(500, 500), true);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_input_event(&in);
    expect_null(ui_focus_element());
    expect_not_null(ev_next_button(nullptr));

    ui_input_free(&in);
    ui_test_end();
}

static void t_input_cross_panel_memory(void)
{
    ui_test_begin();

    struct ui_panel *p1 = ui_panel_alloc_title(make_dim(160, 80), ui_str_c("p1"));
    struct ui_panel *p2 = ui_panel_alloc_title(make_dim(160, 80), ui_str_c("p2"));
    require_not_null(p1);
    require_not_null(p2);

    struct ui_input in1 = ui_input_new(p1, 10);
    struct ui_input in2 = ui_input_new(p2, 10);
    expect_eq(in1.w.panel, p1);
    expect_eq(in2.w.panel, p2);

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
    expect_eq(ui_focus_element(), &in1.w);
    expect_eq(p1->focus, &in1.w);

    ev_inject_mouse(input_rect_center(in2.w.r), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_panel_event(p2);
    (void) ui_panel_event(p1);
    ev_inject_reset();

    ev_inject_mouse(input_rect_center(in2.w.r), true);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_input_event(&in2);
    expect_eq(ui_focus_element(), &in2.w);

    // Even when in1 sees the click-up outside its bounds, p1->focus must stay &in1.w.
    (void) ui_input_event(&in1);
    expect_eq(p1->focus, &in1.w);
    expect_eq(ui_focus_panel(), p2);
    expect_eq(ui_focus_element(), &in2.w);

    // Clicking empty space in p2 does not clear p1's remembered focus either.
    ev_inject_mouse(make_pos(p2->w.x + 2, p2->w.y + p2->w.h - 2), true);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_input_event(&in2);
    expect_null(ui_focus_element());
    expect_null(p2->focus);
    (void) ui_input_event(&in1);
    expect_eq(p1->focus, &in1.w);

    // Switching back to p1 restores &in1.w.
    ui_panel_focus(p1);
    expect_eq(ui_focus_panel(), p1);
    expect_eq(ui_focus_element(), &in1.w);

    ui_input_free(&in2);
    ui_input_free(&in1);
    ui_panel_free(p2);
    ui_panel_free(p1);
    ui_test_end();
}

static void t_input_edit_navigation(void)
{
    ui_test_begin();

    struct ui_input in = ui_input_new(nullptr, 4);
    ui_input_focus(&in);

    input_send_str(&in, "ab");
    ev_inject_text('C');
    (void) ui_input_event(&in);
    ev_inject_text('!');
    (void) ui_input_event(&in);

    const char *s = nullptr;
    expect_eq(ui_input_get_str(&in, &s), 4);
    expect_str_eq(s, "abC!");
    expect_eq(in.carret, 4);

    unit inner_w = in.w.w - (2 * in.s.pad.w);
    unit caret_w = locus_min((unit) 2, inner_w);
    unit exp_scroll_4 = locus_max(
            (font_cursor(in.s.font, strbuf_str(&in.buf), in.carret).x + caret_w) - inner_w,
            (unit) 0);
    expect_eq(in.scroll_x, exp_scroll_4);

    // Horizontal pixel scroll past inner_w.
    input_send_str(&in, "xy");
    expect_str_eq(strbuf_cstr(&in.buf), "abC!xy");
    expect_eq(in.carret, 6);
    unit exp_scroll_6 = locus_max(
            (font_cursor(in.s.font, strbuf_str(&in.buf), in.carret).x + caret_w) - inner_w,
            (unit) 0);
    expect_gt(in.scroll_x, 0);
    expect_eq(in.scroll_x, exp_scroll_6);

    ev_inject_key(ev_key_home, ev_state_down, ev_mods_nil);
    (void) ui_input_event(&in);
    expect_eq(in.carret, 0);
    expect_eq(in.scroll_x, 0);

    ev_inject_key(ev_key_right, ev_state_down, ev_mods_nil);
    ev_inject_key(ev_key_delete, ev_state_down, ev_mods_nil);
    (void) ui_input_event(&in);
    expect_str_eq(strbuf_cstr(&in.buf), "aC!xy");

    ev_inject_key(ev_key_end, ev_state_down, ev_mods_nil);
    ev_inject_key(ev_key_left, ev_state_down, ev_mods_nil);
    ev_inject_key(ev_key_backspace, ev_state_down, ev_mods_nil);
    (void) ui_input_event(&in);
    expect_str_eq(strbuf_cstr(&in.buf), "aC!y");

    // Return returns true and consumes key.
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    expect(ui_input_event(&in));
    expect_null(ev_next_key(nullptr));

    ui_input_free(&in);
    ui_test_end();
}

static void t_input_clipboard(void)
{
    ui_test_begin();

    struct ui_input in = ui_input_new(nullptr, 8);
    struct ui_input dst = ui_input_new(nullptr, 8);
    ui_input_set(&in, "aC!y");
    ui_input_focus(&in);

    // Copy & paste via Ctrl+C / Ctrl+V.
    ev_inject_key('c', ev_state_down, ev_mods_ctrl);
    (void) ui_input_event(&in);
    expect_str_eq(ui_clipboard_str(), "aC!y");

    ui_input_focus(&dst);
    ev_inject_key('v', ev_state_down, ev_mods_ctrl);
    expect(!ui_input_event(&dst));
    expect_str_eq(strbuf_cstr(&dst.buf), "aC!y");
    expect_eq(dst.carret, 4);

    // Ctrl+C/V/X continue to work with Caps Lock active.
    ev_inject_key('c', ev_state_down, ev_mods_ctrl | ev_mods_caps_lock);
    (void) ui_input_event(&dst);
    expect_null(ev_next_key(nullptr));
    expect_str_eq(ui_clipboard_str(), "aC!y");

    ev_inject_key('x', ev_state_down, ev_mods_ctrl | ev_mods_caps_lock);
    (void) ui_input_event(&dst);
    expect_null(ev_next_key(nullptr));
    expect_eq(dst.buf.len, 0);
    expect_str_eq(ui_clipboard_str(), "aC!y");

    ev_inject_key('v', ev_state_down, ev_mods_ctrl | ev_mods_caps_lock);
    (void) ui_input_event(&dst);
    expect_null(ev_next_key(nullptr));
    expect_str_eq(strbuf_cstr(&dst.buf), "aC!y");
    expect_eq(dst.carret, 4);

    // Multiline/control characters are stripped by paste.
    ui_input_clear(&dst);
    static const char raw_paste[] = "line1\nline2\r\t\x7F" "end";
    ui_clipboard_copy(raw_paste, sizeof(raw_paste) - 1);
    ev_inject_key('v', ev_state_down, ev_mods_ctrl);
    (void) ui_input_event(&dst);
    expect_str_eq(strbuf_cstr(&dst.buf), "line1line2end");
    expect_eq(dst.carret, 13);

    ui_input_free(&dst);
    ui_input_free(&in);
    ui_test_end();
}

static void t_input_set_strip(void)
{
    ui_test_begin();

    struct ui_input in = ui_input_new(nullptr, 8);
    ui_input_set(&in, "foo\nbar\r\tbaz\x01\x7F");
    expect_str_eq(strbuf_cstr(&in.buf), "foobarbaz");
    expect_eq(in.carret, 0);

    ui_input_clear(&in);
    expect_eq(in.buf.len, 0);
    expect_str_eq(strbuf_cstr(&in.buf), "");
    expect_eq(in.carret, 0);

    ui_input_free(&in);
    ui_test_end();
}

static void t_input_unconsumed_and_guards(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(120, 120), ui_str_c("form"));
    require_not_null(p);

    struct ui_input a = ui_input_new(p, 8);
    ui_focus_register(p, &a.w);

    // Escape, Ctrl+S, Alt+A remain unconsumed by ui_input_event().
    ui_input_focus(&a);
    input_check_unconsumed_key(test_loc_here(), &a, ev_key_escape, ev_mods_nil);
    input_check_unconsumed_key(test_loc_here(), &a, 's', ev_mods_ctrl);
    input_check_unconsumed_key(test_loc_here(), &a, 'a', ev_mods_alt);

    // Hidden input ignores key events.
    ui_widget_hide(&a.w);
    expect_null(ui_focus_element());
    input_check_unconsumed_key(test_loc_here(), &a, 'z', ev_mods_nil);
    ui_widget_show(&a.w);

    // Disabled input ignores both click and key events.
    struct ui_layout root = ui_test_layout();
    struct ui_layout layout = ui_panel_render(p, &root);
    ui_input_render(&a, &layout);
    render_layer_pop();
    render_clear();

    ui_input_focus(&a);
    expect_eq(ui_focus_element(), &a.w);
    ui_widget_disable(&a);
    expect_null(ui_focus_element());

    ev_inject_mouse(input_rect_center(a.w.r), true);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect(!ui_input_event(&a));
    expect_null(ui_focus_element());
    expect_not_null(ev_next_button(nullptr));
    ev_inject_reset();

    input_check_unconsumed_key(test_loc_here(), &a, 'z', ev_mods_nil);

    // Even if disabled directly while focused, ui_input_event ignores keys.
    ui_widget_enable(&a);
    ui_input_focus(&a);
    a.w.disabled = true;
    input_check_unconsumed_key(test_loc_here(), &a, ev_key_return, ev_mods_nil);

    ui_input_free(&a);
    ui_panel_free(p);
    ui_test_end();
}

static void t_input_tab_cycle(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(120, 120), ui_str_c("form"));
    require_not_null(p);

    struct ui_input a = ui_input_new(p, 8);
    struct ui_input b = ui_input_new(p, 8);
    struct ui_input c = ui_input_new(p, 8);
    ui_focus_register(p, &a.w);
    ui_focus_register(p, &b.w);
    ui_focus_register(p, &c.w);

    // Panel focused without element focused -> Tab focuses first field.
    ui_panel_focus(p);
    expect_eq(ui_focus_panel(), p);
    expect_null(ui_focus_element());

    input_check_tab(test_loc_here(), p, ev_mods_nil, &a.w, true);

    // Tab advances forward and wraps: a -> b -> c -> a.
    input_check_tab(test_loc_here(), p, ev_mods_nil, &b.w, true);
    input_check_tab(test_loc_here(), p, ev_mods_nil, &c.w, true);
    input_check_tab(test_loc_here(), p, ev_mods_nil, &a.w, true);

    // Shift+Tab cycles backward and wraps: a -> c -> b.
    input_check_tab(test_loc_here(), p, ev_mods_shift, &c.w, true);
    input_check_tab(test_loc_here(), p, ev_mods_shift, &b.w, true);

    // Ctrl+Tab is ignored and left unconsumed.
    input_check_tab(test_loc_here(), p, ev_mods_ctrl, &b.w, false);

    // Panel focused without element focused -> Shift+Tab selects last field.
    ui_focus_release(p, &b.w);
    expect_eq(ui_focus_panel(), p);
    expect_null(ui_focus_element());
    input_check_tab(test_loc_here(), p, ev_mods_shift, &c.w, true);

    // Multiple Tab events in a single frame advance twice: c -> a -> b.
    ev_inject_key(ev_key_tab, ev_state_down, ev_mods_nil);
    ev_inject_key(ev_key_tab, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(p), ui_panel_ev_nil);
    expect_eq(ui_focus_element(), &b.w);
    expect_null(ev_next_key(nullptr));

    ui_input_free(&c);
    ui_input_free(&b);
    ui_input_free(&a);
    ui_panel_free(p);
    ui_test_end();
}

static void t_input_cycle_boundaries(void)
{
    ui_test_begin();

    // Empty panel returns false without consuming Tab.
    struct ui_panel *empty = ui_panel_alloc_title(make_dim(120, 120), ui_str_c("empty"));
    require_not_null(empty);
    ui_panel_focus(empty);
    input_check_tab(test_loc_here(), empty, ev_mods_nil, nullptr, false);

    // Single-element panel list with Tab and Shift+Tab keeps focus on that element.
    struct ui_panel *p = ui_panel_alloc_title(make_dim(120, 120), ui_str_c("one"));
    require_not_null(p);

    struct ui_input one = ui_input_new(p, 8);
    ui_focus_register(p, &one.w);
    ui_panel_focus(p);
    expect_null(ui_focus_element());

    input_check_tab(test_loc_here(), p, ev_mods_nil, &one.w, true);
    input_check_tab(test_loc_here(), p, ev_mods_shift, &one.w, true);

    ui_input_free(&one);
    ui_panel_free(p);
    ui_panel_free(empty);
    ui_test_end();
}

static void t_input_get_str(void)
{
    ui_test_begin();

    struct ui_input in = ui_input_new(nullptr, 16);
    const char *s = nullptr;

    ui_input_set(&in, "  alpha ");
    expect_eq(ui_input_get_str(&in, &s), 6);
    expect_str_eq(s, "alpha ");

    ui_input_clear(&in);
    expect_eq(ui_input_get_str(&in, &s), 0);
    expect_str_eq(s, "");

    ui_input_free(&in);
    ui_test_end();
}

static void t_input_get_u64(void)
{
    ui_test_begin();

    struct ui_input in = ui_input_new(nullptr, 16);
    uint64_t u = 0;

    ui_input_set(&in, " 42 ");
    expect(ui_input_get_u64(&in, &u));
    expect_eq(u, 42);

    ui_input_set(&in, "12x");
    expect(!ui_input_get_u64(&in, &u));

    ui_input_clear(&in);
    expect(!ui_input_get_u64(&in, &u));

    ui_input_free(&in);
    ui_test_end();
}

static void t_input_get_hex(void)
{
    ui_test_begin();

    struct ui_input in = ui_input_new(nullptr, 16);
    uint64_t u = 0;

    ui_input_set(&in, " 0xbeef ");
    expect(ui_input_get_hex(&in, &u));
    expect_eq(u, 0xbeef);

    ui_input_set(&in, "nope");
    expect(!ui_input_get_hex(&in, &u));

    ui_input_clear(&in);
    expect(!ui_input_get_hex(&in, &u));

    ui_input_free(&in);
    ui_test_end();
}

static void t_input_get_symbol(void)
{
    ui_test_begin();

    struct ui_input in = ui_input_new(nullptr, 16);
    struct symbol sym = {0};

    ui_input_set(&in, "foo_bar");
    expect(ui_input_get_symbol(&in, &sym));
    expect_str_eq(sym.c, "foo_bar");

    ui_input_clear(&in);
    expect(!ui_input_get_symbol(&in, &sym));

    ui_input_free(&in);
    ui_test_end();
}

static void t_input_utf8_and_key_isolation(void)
{
    ui_test_begin();

    struct ui_input in = ui_input_new(nullptr, 16);

    // Unfocused input ignores and does not consume text events.
    ev_inject_text('q');
    expect(!ui_input_event(&in));
    expect_not_null(ev_next_text(nullptr));
    expect_eq(in.buf.len, 0);
    ev_inject_reset();

    ui_input_focus(&in);

    // Printable ev_key without Ctrl/Alt is consumed without inserting characters.
    ev_inject_key('z', ev_state_down, ev_mods_nil);
    ev_inject_key('z', ev_state_down, ev_mods_shift);
    ev_inject_key('z', ev_state_down, ev_mods_caps_lock);
    expect(!ui_input_event(&in));
    expect_null(ev_next_key(nullptr));
    expect_eq(in.buf.len, 0);

    // Control/invalid codepoints in ev_text are consumed and ignored.
    ev_inject_text('\n');
    ev_inject_text(0x7F);
    ev_inject_text(0xD800);
    (void) ui_input_event(&in);
    expect_null(ev_next_text(nullptr));
    expect_eq(in.buf.len, 0);

    // Multi-byte UTF-8: ASCII + 2-byte 'é' (U+00E9) + 3-byte '€' (U+20AC) + 4-byte U+1F600.
    ev_inject_text('a');
    ev_inject_text(0x00E9);
    ev_inject_text(0x20AC);
    ev_inject_text(0x1F600);
    (void) ui_input_event(&in);
    expect_null(ev_next_text(nullptr));
    expect_str_eq(strbuf_cstr(&in.buf), "a\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80");
    expect_eq(in.carret, 10);

    // Left moves by whole UTF-8 codepoints (10 -> 6 -> 3), Backspace removes 2-byte 'é'.
    ev_inject_key(ev_key_left, ev_state_down, ev_mods_nil);
    ev_inject_key(ev_key_left, ev_state_down, ev_mods_nil);
    (void) ui_input_event(&in);
    expect_eq(in.carret, 3);

    ev_inject_key(ev_key_backspace, ev_state_down, ev_mods_nil);
    (void) ui_input_event(&in);
    expect_eq(in.carret, 1);
    expect_str_eq(strbuf_cstr(&in.buf), "a\xE2\x82\xAC\xF0\x9F\x98\x80");

    // Delete removes whole 3-byte '€' at carret == 1.
    ev_inject_key(ev_key_delete, ev_state_down, ev_mods_nil);
    (void) ui_input_event(&in);
    expect_eq(in.carret, 1);
    expect_str_eq(strbuf_cstr(&in.buf), "a\xF0\x9F\x98\x80");

    // Ctrl+X copies to clipboard and clears input.
    ev_inject_key('x', ev_state_down, ev_mods_ctrl);
    (void) ui_input_event(&in);
    expect_str_eq(ui_clipboard_str(), "a\xF0\x9F\x98\x80");
    expect_eq(in.buf.len, 0);
    expect_eq(in.carret, 0);

    ui_input_free(&in);
    ui_test_end();
}

static void t_input_caret_wake(void)
{
    ui_test_begin();

    struct ui_layout layout = ui_test_layout();
    struct ui_input in = ui_input_new(nullptr, 10);

    // Unfocused input does not schedule a wake deadline.
    ui_input_render(&in, &layout);
    render_clear();
    expect_eq(engine_test_take_wake(), 0);

    // Focused input schedules a non-zero wake deadline for caret blink.
    ui_input_focus(&in);
    ui_input_render(&in, &layout);
    render_clear();
    expect_gt(engine_test_take_wake(), 0);

    // Disabled-while-focused input does not schedule a wake deadline.
    in.w.disabled = true;
    ui_input_render(&in, &layout);
    render_clear();
    expect_eq(engine_test_take_wake(), 0);
    in.w.disabled = false;

    // Zero blink rate suppresses wake scheduling even when focused.
    in.s.carret.blink = 0;
    ui_input_render(&in, &layout);
    render_clear();
    expect_eq(engine_test_take_wake(), 0);

    // Releasing focus stops scheduling wakeups.
    in.s.carret.blink = ui_st.carret.blink;
    ui_focus_release(nullptr, &in.w);
    ui_input_render(&in, &layout);
    render_clear();
    expect_eq(engine_test_take_wake(), 0);

    ui_input_free(&in);
    ui_test_end();
}

static void t_input_proportional_hit(void)
{
    ui_test_begin();

    struct font_spec font = ui_st.input.base.font;
    struct font_metrics m = font_metrics(font);

    // len=6 -> inner_w = 6 * mono_w; "iiWW" fits without scrolling because 'i' is narrow.
    struct ui_layout layout = ui_test_layout();
    struct ui_input in = ui_input_new(nullptr, 6);
    ui_input_set(&in, "iiWW");
    ui_input_render(&in, &layout);
    render_clear();
    expect_eq(in.scroll_x, 0);

    struct str iiww = strbuf_str(&in.buf);
    unit x1 = font_cursor(font, iiww, 1).x;
    unit x2 = font_cursor(font, iiww, 2).x;
    unit x3 = font_cursor(font, iiww, 3).x;
    unit x4 = font_cursor(font, iiww, 4).x;
    expect_lt(x2, 2 * m.mono_w);
    expect_gt(x4 - x2, 2 * m.mono_w);

    const struct { unit rel_x; size_t exp_caret; } clicks[] = {
        { 0, 0 },                  // start of first 'i'
        { x1, 1 },                 // boundary between 'i'[0] and 'i'[1]
        { x2 + 1, 2 },             // left half of first 'W' -> offset 2 (mono would pick earlier)
        { (x2 + x3) / 2 + 2, 3 },  // right half of first 'W' -> offset 3
        { (x3 + x4) / 2 + 2, 4 },  // right half of second 'W' -> end
    };

    for (size_t i = 0; i < array_len(clicks); ++i)
        input_check_click_caret(test_loc_here(), &in, clicks[i].rel_x, clicks[i].exp_caret);

    ui_input_free(&in);
    ui_test_end();
}

static void t_input_proportional_scroll(void)
{
    ui_test_begin();

    struct font_spec font = ui_st.input.base.font;

    // Overflow proportional text ("WWWW") in len=4 box scrolls by pixel width.
    struct ui_input narrow = ui_input_new(nullptr, 4);
    unit narrow_inner_w = narrow.w.w - (2 * narrow.s.pad.w);
    struct ui_layout layout = ui_test_layout();
    ui_input_render(&narrow, &layout);
    render_clear();

    ui_input_focus(&narrow);
    input_send_str(&narrow, "WWWW");
    expect_eq(narrow.carret, 4);
    unit wwww_w = font_measure(font, str_lit("WWWW")).w;
    expect_gt(wwww_w, narrow_inner_w);
    expect_eq(narrow.scroll_x, (wwww_w + 2) - narrow_inner_w);

    // Render clipped scrolled text + caret with balanced layers.
    layout = ui_test_layout();
    ui_input_render(&narrow, &layout);
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    // Click inside scrolled viewport accounts for scroll_x.
    unit cx2 = font_cursor(font, str_lit("WWWW"), 2).x;
    unit cx3 = font_cursor(font, str_lit("WWWW"), 3).x;
    unit rel2 = cx2 - narrow.scroll_x;
    unit rel3 = cx3 - narrow.scroll_x;
    require(expect_ge(rel2, 0));
    require(expect_lt(rel3, narrow_inner_w));

    input_check_click_caret(test_loc_here(), &narrow, rel2, 2);
    input_check_click_caret(test_loc_here(), &narrow, rel3, 3);

    // Multi-byte UTF-8 click hit-test with scroll_x > 0 ("Waé€W").
    const struct str utf8 = str_lit("Wa\xC3\xA9\xE2\x82\xACW");
    ui_input_clear(&narrow);
    ui_input_focus(&narrow);
    ev_inject_text('W');
    ev_inject_text('a');
    ev_inject_text(0x00E9);
    ev_inject_text(0x20AC);
    ev_inject_text('W');
    (void) ui_input_event(&narrow);
    expect_eq(narrow.carret, utf8.len);

    unit utf8_w = font_measure(font, utf8).w;
    expect_gt(utf8_w, narrow_inner_w);
    expect_eq(narrow.scroll_x, (utf8_w + 2) - narrow_inner_w);

    unit u_x4 = font_cursor(font, utf8, 4).x;
    unit u_x7 = font_cursor(font, utf8, 7).x;
    unit u_mid = (u_x4 + u_x7) / 2;
    unit rel_before = (u_mid - 2) - narrow.scroll_x;
    require(expect_ge(rel_before, 0));
    require(expect_lt(rel_before, narrow_inner_w));
    input_check_click_caret(test_loc_here(), &narrow, rel_before, 4);

    unit rel_after = (u_mid + 2) - narrow.scroll_x;
    require(expect_ge(rel_after, 0));
    require(expect_lt(rel_after, narrow_inner_w));
    input_check_click_caret(test_loc_here(), &narrow, rel_after, 7);

    ui_input_free(&narrow);
    ui_test_end();
}


static void input_fuzz_check_invariants(
        struct test_loc loc, const struct ui_input *in)
{
    test_scope_push(loc, "len=%zu carret=%zu scroll_x=%ld",
                    in->buf.len, in->carret, in->scroll_x);

    expect_le(in->carret, in->buf.len);
    expect_ge(in->scroll_x, 0);

    if (in->buf.str)
        expect_eq(in->buf.str[in->buf.len], '\0');

    if (in->carret < in->buf.len && in->buf.str) {
        uint8_t lead = (uint8_t) in->buf.str[in->carret];
        expect_ne(lead & 0xC0U, 0x80U);
    }

    if (in->buf.len) {
        expect_not_null(in->buf.str);
        if (in->buf.str) {
            const char *it = in->buf.str;
            const char *end = in->buf.str + in->buf.len;
            while (it < end) {
                const char *before = it;
                uint32_t cp = str_utf8_decode(&it, end);
                expect_f(!str_is_ctrl(cp), "ctrl cp=0x%x at off=%zu",
                         cp, (size_t) (before - in->buf.str));

                char reenc[4] = {0};
                size_t rlen = str_utf8_encode(cp, reenc);
                expect_gt(rlen, 0U);
                expect_eq_f((size_t) (it - before), rlen,
                            "invalid utf8 at off=%zu",
                            (size_t) (before - in->buf.str));
                if (rlen == (size_t) (it - before))
                    expect_mem_eq(before, reenc, rlen);
            }
            expect_eq(it, end);
        }
    }

    test_scope_pop();
}

static uint32_t input_fuzz_cp(struct test_fuzz *fz)
{
    static constexpr uint32_t weights[] = { 4, 4, 2, 1, 1 };
    switch (test_fuzz_pick(fz, weights, array_len(weights)))
    {
    case 0: { return test_fuzz_utf8_cp(fz); }
    case 1: { return (uint32_t) test_fuzz_range(fz, 0x20, 0x7E); }
    case 2: {
        if (test_fuzz_chance(fz, 1, 8)) return 0x7F;
        return (uint32_t) test_fuzz_range(fz, 0x00, 0x1F);
    }
    case 3: { return (uint32_t) test_fuzz_range(fz, 0xD800, 0xDFFF); }
    default: {
        return test_fuzz_bool(fz)
            ? UINT32_MAX
            : (uint32_t) test_fuzz_range(fz, 0x110000, 0x1FFFFF);
    }
    }
}

static size_t input_fuzz_bytes_buf(
        struct test_fuzz *fz, char *buf, size_t cap, bool allow_nul)
{
    static const char *const samples[] = {
        "",
        " 42 ",
        "0xdeadbeef",
        " 0x0 ",
        "foo_bar",
        "  alpha ",
        "18446744073709551615",
        "line1\nline2\r\t\x7F" "end",
        "\x80\x81\xFF",
        "\xC3\n\xA9",
        "\xED\xA0\x80",
    };

    switch (test_fuzz_range(fz, 0, 3))
    {
    case 0: {
        const char *s = samples[test_fuzz_index(fz, array_len(samples))];
        size_t len = strlen(s);
        if (len >= cap) len = cap - 1;
        memcpy(buf, s, len);
        buf[len] = '\0';
        return len;
    }
    case 1: {
        return test_fuzz_utf8(fz, buf, cap, true);
    }
    case 2: {
        size_t len = test_fuzz_len(fz, 0, cap - 1);
        test_fuzz_bytes(fz, buf, len);
        for (size_t i = 0; i < len; ++i) {
            if (test_fuzz_chance(fz, 1, 5))
                buf[i] = test_fuzz_bool(fz) ? '\n' : '\x7F';
            if (!allow_nul && buf[i] == '\0')
                buf[i] = '\x01';
        }
        buf[len] = '\0';
        return len;
    }
    default: {
        return test_fuzz_ascii(fz, buf, cap);
    }
    }
}

static uint16_t input_fuzz_key(struct test_fuzz *fz, enum ev_mods *out_mods)
{
    static constexpr uint16_t keys[] = {
        ev_key_left,
        ev_key_right,
        ev_key_home,
        ev_key_end,
        ev_key_up,
        ev_key_down,
        ev_key_backspace,
        ev_key_delete,
        ev_key_return,
        ev_key_escape,
        'a',
        'z',
        ' ',
        '0',
        '~',
    };

    enum ev_mods mods = ev_mods_nil;
    if (test_fuzz_chance(fz, 1, 4)) mods |= ev_mods_shift;
    if (test_fuzz_chance(fz, 1, 4)) mods |= ev_mods_caps_lock;
    if (test_fuzz_chance(fz, 1, 5)) mods |= ev_mods_ctrl;
    if (test_fuzz_chance(fz, 1, 6)) mods |= ev_mods_alt;
    *out_mods = mods;

    return keys[test_fuzz_index(fz, array_len(keys))];
}

static void t_input_fuzz(void)
{
    ui_test_begin();

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(128);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        ev_inject_reset();
        ui_clipboard_clear();
        ui_focus_reset();

        struct ui_input_style st = test_fuzz_bool(&fz)
            ? ui_st.input.base
            : ui_st.input.line;
        if (test_fuzz_bool(&fz))
            st.font = ui_st.font.mono;
        else if (test_fuzz_chance(&fz, 1, 4))
            st.font = ui_st.font.bold;

        if (test_fuzz_chance(&fz, 1, 4))
            st.pad = make_dim(0, 0);

        size_t width_cols = test_fuzz_range(&fz, 0, 24);
        struct ui_input in = ui_input_new_s(nullptr, &st, width_cols);
        ui_input_clear(&in);
        ui_input_focus(&in);
        input_fuzz_check_invariants(test_loc_here(), &in);

        size_t steps = test_fuzz_range(&fz, 8, 48);
        for (size_t step = 0; step < steps && !test_failed() && !test_fuzz_eof(&fz); ++step) {
            static constexpr uint32_t op_weights[] = {
                5, // text events
                5, // navigation / editing keys
                3, // clipboard shortcuts & random paste
                3, // mouse clicks inside / outside
                3, // set / getters / clear
                2, // hide / show / disable / enable / focus
                3, // render
            };
            size_t op = test_fuzz_pick(&fz, op_weights, array_len(op_weights));

            test_scope("step=%zu op=%zu", step, op) {
                switch (op)
                {
                case 0: {
                    size_t burst = test_fuzz_range(&fz, 1, 4);
                    for (size_t i = 0; i < burst; ++i)
                        ev_inject_text(input_fuzz_cp(&fz));
                    (void) ui_input_event(&in);
                    ev_inject_reset();
                    break;
                }

                case 1: {
                    enum ev_mods mods = ev_mods_nil;
                    uint16_t key = input_fuzz_key(&fz, &mods);
                    enum ev_state state = ev_state_down;
                    if (test_fuzz_chance(&fz, 1, 6)) state = ev_state_repeat;
                    else if (test_fuzz_chance(&fz, 1, 8)) state = ev_state_up;

                    ev_inject_key(key, state, mods);
                    bool ret = ui_input_event(&in);
                    if (key == ev_key_return && state != ev_state_up
                            && ui_widget_active(&in) && ui_focus_element() == &in)
                    {
                        expect(ret);
                    }
                    ev_inject_reset();
                    break;
                }

                case 2: {
                    char clip[64] = {0};
                    if (test_fuzz_bool(&fz)) {
                        size_t clen = input_fuzz_bytes_buf(&fz, clip, sizeof(clip), true);
                        ui_clipboard_copy(clip, clen);
                    }

                    static constexpr uint16_t clip_keys[] = { 'c', 'v', 'x' };
                    uint16_t key = clip_keys[test_fuzz_index(&fz, array_len(clip_keys))];
                    enum ev_mods mods = ev_mods_ctrl;
                    if (test_fuzz_bool(&fz)) mods |= ev_mods_caps_lock;
                    if (test_fuzz_chance(&fz, 1, 6)) mods |= ev_mods_shift;

                    ev_inject_key(key, ev_state_down, mods);
                    (void) ui_input_event(&in);
                    ev_inject_reset();
                    break;
                }

                case 3: {
                    struct pos p = {0};
                    if (test_fuzz_chance(&fz, 3, 4)) {
                        unit span = locus_max(in.w.w + 8, (unit) 16);
                        unit rx = (unit) test_fuzz_irange(&fz, -4, span);
                        unit ry = (unit) test_fuzz_irange(&fz, 0, locus_max(in.w.h - 1, (unit) 0));
                        p = make_pos(in.w.x + rx, in.w.y + ry);
                    }
                    else {
                        p = make_pos(in.w.x + in.w.w + 50, in.w.y + in.w.h + 50);
                    }

                    ev_inject_mouse(p, true);
                    enum ev_state st_btn = test_fuzz_chance(&fz, 4, 5)
                        ? ev_state_up
                        : ev_state_down;
                    uint8_t btn = test_fuzz_chance(&fz, 5, 6)
                        ? ev_button_left
                        : ev_button_right;
                    ev_inject_button(btn, st_btn, ev_mods_nil);
                    (void) ui_input_event(&in);
                    ev_inject_reset();
                    break;
                }

                case 4: {
                    char buf[64] = {0};
                    if (test_fuzz_chance(&fz, 1, 5)) {
                        ui_input_clear(&in);
                    }
                    else if (test_fuzz_chance(&fz, 1, 8)) {
                        ui_input_set(&in, nullptr);
                    }
                    else {
                        (void) input_fuzz_bytes_buf(&fz, buf, sizeof(buf), false);
                        ui_input_set(&in, buf);
                    }

                    const char *s = nullptr;
                    size_t slen = ui_input_get_str(&in, &s);
                    expect_not_null(s);
                    if (s) expect_eq(strlen(s), slen);

                    uint64_t uval = 0;
                    (void) ui_input_get_u64(&in, &uval);
                    (void) ui_input_get_hex(&in, &uval);

                    struct symbol sym = {0};
                    (void) ui_input_get_symbol(&in, &sym);
                    break;
                }

                case 5: {
                    switch (test_fuzz_range(&fz, 0, 4))
                    {
                    case 0: { ui_widget_hide(&in.w); break; }
                    case 1: { ui_widget_show(&in.w); break; }
                    case 2: { ui_widget_disable(&in.w); break; }
                    case 3: { ui_widget_enable(&in.w); break; }
                    default: { ui_input_focus(&in); break; }
                    }
                    break;
                }

                default: {
                    struct ui_layout layout = test_fuzz_chance(&fz, 1, 5)
                        ? make_ui_layout(make_pos(10, 20), make_dim(2, 2))
                        : ui_test_layout();
                    ui_input_render(&in, &layout);
                    expect_eq(render_layer_push(1), 0);
                    render_layer_pop();
                    render_clear();
                    break;
                }
                }

                input_fuzz_check_invariants(test_loc_here(), &in);
            }
        }

        ui_input_free(&in);
        ev_inject_reset();
        ui_clipboard_clear();
        ui_focus_reset();
    }

    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case input_tests[] = {
    test_case(input_standalone_and_click),
    test_case(input_cross_panel_memory),
    test_case(input_edit_navigation),
    test_case(input_clipboard),
    test_case(input_set_strip),
    test_case(input_unconsumed_and_guards),
    test_case(input_tab_cycle),
    test_case(input_cycle_boundaries),
    test_case(input_get_str),
    test_case(input_get_u64),
    test_case(input_get_hex),
    test_case(input_get_symbol),
    test_case(input_utf8_and_key_isolation),
    test_case(input_caret_wake),
    test_case(input_proportional_hit),
    test_case(input_proportional_scroll),
    test_fuzz_case(input_fuzz),
};
