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

static void input_standalone_and_click(void)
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

static void input_cross_panel_memory(void)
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

static void input_edit_navigation(void)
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

static void input_clipboard(void)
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

static void input_set_strip(void)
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

static void input_unconsumed_and_guards(void)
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

static void input_tab_cycle(void)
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

static void input_cycle_boundaries(void)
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

static void input_get_str(void)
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

static void input_get_u64(void)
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

static void input_get_hex(void)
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

static void input_get_symbol(void)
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

static void input_utf8_and_key_isolation(void)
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

static void input_caret_wake(void)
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

static void input_proportional_hit(void)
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

static void input_proportional_scroll(void)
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
};
