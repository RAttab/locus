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
    ev_inject_mouse(make_pos(in->w.x + in->s->pad.w + rel_x, in->w.y + in->s->pad.h), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_input_event(in);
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

    struct ui_input in = ui_input(.placeholder = "Search...");
    expect_null(in.w.panel);
    expect(in.w.tabbable);

    ui_input_set(&in, "hello");
    in.w.r = make_rect(0, 0, in.w.size.w, in.w.size.h);
    ui_input_render(&in);
    render_clear();

    // Click at col 3 inside input box.
    unit col3_x = font_cursor(in.s->font, strbuf_str(&in.buf), 3).x;
    ev_inject_mouse(make_pos(in.w.x + in.s->pad.w + col3_x, in.w.y + in.s->pad.h), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect(!ui_input_event(&in));
    expect_eq(ui_focus_panel(), nullptr);
    expect_eq(ui_focus_element(), &in.w);
    expect_eq(in.carret, 3);
    expect(ui_capture_is(&in));
    expect_null(ev_next_button(nullptr));

    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect(!ui_input_event(&in));
    expect(!ui_capture_any());
    expect_null(ev_next_button(nullptr));

    // Click outside blurs standalone input without consuming the event.
    ev_inject_mouse(make_pos(500, 500), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_input_event(&in);
    expect_null(ui_focus_element());
    expect_not_null(ev_next_button(nullptr));

    ui_input_free(&in);
    ui_test_end();
}

static void t_input_cross_panel_memory(void)
{
    ui_test_begin();

    struct ui_panel *p1 = ui_panel_alloc_title(make_dim(160, 80), "p1");
    struct ui_panel *p2 = ui_panel_alloc_title(make_dim(160, 80), "p2");
    require_not_null(p1);
    require_not_null(p2);

    struct ui_input in1 = ui_input();
    struct ui_input in2 = ui_input();
    ui_layout_build(p1) { ui_item(&in1, .w = ui_grow(1)); }
    ui_layout_build(p2) { ui_item(&in2, .w = ui_grow(1)); }
    expect_eq(in1.w.panel, p1);
    expect_eq(in2.w.panel, p2);

    ui_panel_render(p1, make_rect(0, 0, 160, 80));
    ui_panel_render(p2, make_rect(200, 0, 160, 80));
    render_clear();

    // Focus in1 in p1, then click in2 in p2 (both orders).
    ui_input_focus(&in1);
    expect_eq(ui_focus_element(), &in1.w);
    expect_eq(p1->focus, &in1.w);

    ev_inject_mouse(input_rect_center(in2.w.r), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_panel_event(p2);
    (void) ui_panel_event(p1);
    (void) ui_input_event(&in2);
    expect_eq(ui_focus_element(), &in2.w);

    // Even when in1 sees the click outside its bounds, p1->focus must stay &in1.w.
    (void) ui_input_event(&in1);
    expect_eq(p1->focus, &in1.w);
    expect_eq(ui_focus_panel(), p2);
    expect_eq(ui_focus_element(), &in2.w);
    ev_inject_reset();

    ev_inject_mouse(input_rect_center(in2.w.r), true);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_input_event(&in2);
    expect(!ui_capture_any());
    ev_inject_reset();

    // Clicking empty space in p2 does not clear p1's remembered focus either.
    ev_inject_mouse(make_pos(p2->w.x + 2, p2->w.y + p2->w.h - 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_input_event(&in2);
    expect_null(ui_focus_element());
    expect_null(p2->focus);
    (void) ui_input_event(&in1);
    expect_eq(p1->focus, &in1.w);

    // Switching back to p1 restores &in1.w.
    ui_panel_focus(p1);
    expect_eq(ui_focus_panel(), p1);
    expect_eq(ui_focus_element(), &in1.w);

    ui_panel_free(p2);
    ui_panel_free(p1);
    ui_test_end();
}

static void t_input_edit_navigation(void)
{
    ui_test_begin();

    struct ui_input in = ui_input();
    unit box_w = 4 * font_metrics(in.s->font).mono_w + 2 * in.s->pad.w;
    in.w.r = make_rect(0, 0, box_w, in.s->height);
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

    unit inner_w = in.w.w - (2 * in.s->pad.w);
    unit caret_w = locus_min((unit) 2, inner_w);
    unit exp_scroll_4 = locus_max(
            (font_cursor(in.s->font, strbuf_str(&in.buf), in.carret).x + caret_w) - inner_w,
            (unit) 0);
    expect_eq(in.scroll_x, exp_scroll_4);

    // Horizontal pixel scroll past inner_w.
    input_send_str(&in, "xy");
    expect_str_eq(strbuf_cstr(&in.buf), "abC!xy");
    expect_eq(in.carret, 6);
    unit exp_scroll_6 = locus_max(
            (font_cursor(in.s->font, strbuf_str(&in.buf), in.carret).x + caret_w) - inner_w,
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

    struct ui_input in = ui_input();
    struct ui_input dst = ui_input();
    ui_input_set(&in, "aC!y");
    ui_input_focus(&in);

    // Copy & paste via Ctrl+C / Ctrl+V.
    ev_inject_key('c', ev_state_down, ev_mods_ctrl);
    (void) ui_input_event(&in);
    expect_str_eq(ui_clipboard_get().str, "aC!y");

    ui_input_focus(&dst);
    ev_inject_key('v', ev_state_down, ev_mods_ctrl);
    expect(!ui_input_event(&dst));
    expect_str_eq(strbuf_cstr(&dst.buf), "aC!y");
    expect_eq(dst.carret, 4);

    // Ctrl+C/V/X continue to work with Caps Lock active.
    ev_inject_key('c', ev_state_down, ev_mods_ctrl | ev_mods_caps_lock);
    (void) ui_input_event(&dst);
    expect_null(ev_next_key(nullptr));
    expect_str_eq(ui_clipboard_get().str, "aC!y");

    ev_inject_key('x', ev_state_down, ev_mods_ctrl | ev_mods_caps_lock);
    (void) ui_input_event(&dst);
    expect_null(ev_next_key(nullptr));
    expect_eq(dst.buf.len, 0);
    expect_str_eq(ui_clipboard_get().str, "aC!y");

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

    struct ui_input in = ui_input();
    ui_input_set(&in, "foo\nbar\r\tbaz\x01\x7F");
    expect_str_eq(strbuf_cstr(&in.buf), "foobarbaz");
    expect_eq(in.carret, 0);

    ui_input_clear(&in);
    expect_eq(in.buf.len, 0);
    expect_str_eq(strbuf_cstr(&in.buf), "");
    expect_eq(in.carret, 0);

    // max_len clamps cleanly and placeholder/mono/suffix options work.
    struct ui_input lim = ui_input(
            .placeholder = "hint", .suffix = "PPI", .value = "abcdef", .mono = true, .max_len = 4);
    expect_eq(lim.s, &ui_st.input.mono);
    expect_str_eq(strbuf_cstr(&lim.buf), "abcd");
    expect_str_eq(ui_str_str(&lim.suffix).str, "PPI");
    lim.w.r = make_rect(0, 0, 120, lim.w.size.h);
    ui_input_render(&lim);
    ui_input_set_suffix(&lim, "mm");
    expect_str_eq(ui_str_str(&lim.suffix).str, "mm");
    ui_input_clear(&lim);
    ui_input_render(&lim);
    ui_input_set_suffix(&lim, nullptr);
    expect(ui_str_empty(&lim.suffix));
    lim.w.r = make_rect(0, 0, 20, lim.w.size.h);
    ui_input_set_suffix(&lim, "PPI");
    ui_input_render(&lim);
    render_clear();

    // Clicking on .suffix when text overflows clamps to visible text_inner end
    // rather than advancing into hidden characters behind the suffix.
    struct ui_input suf = ui_input(.suffix = "PPI", .value = "0123456789abcdefghij", .mono = true);
    struct ui_input nosuf = ui_input(.value = "0123456789abcdefghij", .mono = true);
    suf.w.r = make_rect(0, 0, 90, suf.w.size.h);
    nosuf.w.r = suf.w.r;
    suf.carret = suf.anchor = 0; suf.scroll_x = 0;
    nosuf.carret = nosuf.anchor = 0; nosuf.scroll_x = 0;
    ui_input_render(&suf);
    ui_input_render(&nosuf);
    render_clear();
    struct pos suf_click = make_pos(suf.w.x + suf.w.w - suf.s->pad.w - 2, suf.w.y + suf.w.h / 2);
    ev_inject_mouse(suf_click, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_input_event(&suf);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_input_event(&suf);
    ev_inject_reset();
    ev_inject_mouse(suf_click, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_input_event(&nosuf);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_input_event(&nosuf);
    ev_inject_reset();
    expect_lt(suf.carret, nosuf.carret);
    expect_lt(suf.carret, suf.buf.len);
    ui_input_free(&nosuf);
    ui_input_free(&suf);

    ui_input_free(&lim);
    ui_input_free(&in);
    ui_test_end();
}

static void t_input_unconsumed_and_guards(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(120, 120), "form");
    require_not_null(p);

    struct ui_input a = ui_input();
    expect(a.w.text_input);
    ui_layout_build(p) { ui_item(&a, .w = ui_grow(1)); }

    // Unmodified Escape blurs a bare focused ui_input and consumes the key.
    ui_input_focus(&a);
    expect_eq(ui_focus_element(), &a.w);
    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    expect(!ui_input_event(&a));
    expect_null(ui_focus_element());
    expect_null(ev_next_key(nullptr));

    // Modified Escape, Ctrl+S, Alt+A remain unconsumed by ui_input_event().
    ui_input_focus(&a);
    input_check_unconsumed_key(test_loc_here(), &a, ev_key_escape, ev_mods_shift);
    expect_eq(ui_focus_element(), &a.w);
    input_check_unconsumed_key(test_loc_here(), &a, ev_key_escape, ev_mods_ctrl);
    input_check_unconsumed_key(test_loc_here(), &a, 's', ev_mods_ctrl);
    input_check_unconsumed_key(test_loc_here(), &a, 'a', ev_mods_alt);

    // Escape is left unconsumed by ui_input_event() when an overlay is active.
    struct ui_dialog *dlg = ui_dialog_alloc_alert("Info", "Overlay active");
    require_not_null(dlg);
    ui_dialog_open(dlg);
    ui_input_focus(&a);
    input_check_unconsumed_key(test_loc_here(), &a, ev_key_escape, ev_mods_nil);
    ui_dialog_free(dlg);

    // Hidden input ignores key events.
    ui_widget_hide(&a.w);
    expect_null(ui_focus_element());
    input_check_unconsumed_key(test_loc_here(), &a, 'z', ev_mods_nil);
    ui_widget_show(&a.w);

    // Disabled input ignores both click and key events.
    ui_panel_render(p, make_rect(0, 0, 120, 120));
    render_clear();

    ui_input_focus(&a);
    expect_eq(ui_focus_element(), &a.w);
    ui_widget_disable(&a);
    expect_null(ui_focus_element());

    ev_inject_mouse(input_rect_center(a.w.r), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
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

    ui_panel_free(p);
    ui_test_end();
}

static void t_input_tab_cycle(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(120, 120), "form");
    require_not_null(p);

    struct ui_input a = ui_input();
    struct ui_input b = ui_input();
    struct ui_input c = ui_input();
    ui_layout_build(p) {
        ui_item(&a, .w = ui_grow(1));
        ui_item(&b, .w = ui_grow(1));
        ui_item(&c, .w = ui_grow(1));
    }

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
    ui_focus_clear(&b.w);
    expect_eq(ui_focus_panel(), p);
    expect_null(ui_focus_element());
    input_check_tab(test_loc_here(), p, ev_mods_shift, &c.w, true);

    // Multiple Tab events in a single frame advance twice: c -> a -> b.
    ev_inject_key(ev_key_tab, ev_state_down, ev_mods_nil);
    ev_inject_key(ev_key_tab, ev_state_down, ev_mods_nil);
    expect_eq(ui_panel_event(p), ui_panel_ev_nil);
    expect_eq(ui_focus_element(), &b.w);
    expect_null(ev_next_key(nullptr));

    ui_panel_free(p);
    ui_test_end();
}

static void t_input_cycle_boundaries(void)
{
    ui_test_begin();

    // Empty panel returns false without consuming Tab.
    struct ui_panel *empty = ui_panel_alloc_title(make_dim(120, 120), "empty");
    require_not_null(empty);
    ui_panel_focus(empty);
    input_check_tab(test_loc_here(), empty, ev_mods_nil, nullptr, false);

    // Single-element panel list with Tab and Shift+Tab keeps focus on that element.
    struct ui_panel *p = ui_panel_alloc_title(make_dim(120, 120), "one");
    require_not_null(p);

    struct ui_input one = ui_input();
    ui_layout_build(p) { ui_item(&one, .w = ui_grow(1)); }
    ui_panel_focus(p);
    expect_null(ui_focus_element());

    input_check_tab(test_loc_here(), p, ev_mods_nil, &one.w, true);
    input_check_tab(test_loc_here(), p, ev_mods_shift, &one.w, true);

    ui_panel_free(p);
    ui_panel_free(empty);
    ui_test_end();
}

static void t_input_get_str(void)
{
    ui_test_begin();

    struct ui_input in = ui_input();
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

static void t_input_str_and_setf(void)
{
    ui_test_begin();

    struct ui_input in = ui_input();

    ui_input_set(&in, "  alpha beta  ");
    struct str trimmed = ui_input_str(&in);
    expect(str_eq(trimmed, str_lit("alpha beta")));

    ui_input_set(&in, "   ");
    expect_eq(ui_input_str(&in).len, 0U);

    ui_input_clear(&in);
    expect_eq(ui_input_str(&in).len, 0U);

    // ui_input_setf formats, strips control chars, and moves caret/anchor to end.
    ui_input_setf(&in, " %s:%d\n ", "item", 42);
    expect_str_eq(strbuf_cstr(&in.buf), " item:42 ");
    expect_eq(in.carret, in.buf.len);
    expect_eq(in.anchor, in.buf.len);
    expect(str_eq(ui_input_str(&in), str_lit("item:42")));

    // Self-aliasing via buffer contents and >256-byte formatted strings work safely.
    char long_pad[300];
    memset(long_pad, 'x', sizeof(long_pad));
    long_pad[sizeof(long_pad) - 1] = '\0';
    ui_input_setf(&in, "%s-%s", strbuf_cstr(&in.buf), long_pad);
    expect_eq(in.buf.len, 9U + 1U + (sizeof(long_pad) - 1U));
    expect_eq(in.carret, in.buf.len);
    expect(str_starts_with(ui_input_str(&in), str_lit("item:42 -xxx")));

    // Respects max_len truncation.
    struct ui_input bounded = ui_input(.max_len = 5);
    ui_input_setf(&bounded, "123456789");
    expect_str_eq(strbuf_cstr(&bounded.buf), "12345");
    expect_eq(bounded.carret, 5U);
    expect_eq(bounded.anchor, 5U);

    ui_input_free(&bounded);
    ui_input_free(&in);
    ui_test_end();
}

static void t_input_get_u64(void)
{
    ui_test_begin();

    struct ui_input in = ui_input();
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

    struct ui_input in = ui_input();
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

static void t_input_get_f64(void)
{
    ui_test_begin();

    struct ui_input in = ui_input();
    double v = 0.0;

    ui_input_set(&in, " -12.5 ");
    expect(ui_input_get_f64(&in, &v));
    expect_near(v, -12.5, 1e-12);

    ui_input_set(&in, "3.25x");
    expect(!ui_input_get_f64(&in, &v));

    ui_input_clear(&in);
    expect(!ui_input_get_f64(&in, &v));

    ui_input_free(&in);
    ui_test_end();
}

static void t_input_get_numeric(void)
{
    ui_test_begin();

    struct ui_input in = ui_input();
    int64_t i64 = 0;
    int32_t i32 = 0;
    uint32_t u32 = 0;
    float f32 = 0.0f;

    // Signed i64 / i32: trims, accepts optional leading '+', rejects malformed signs & overflow.
    ui_input_set(&in, " +42 ");
    expect(ui_input_get_i64(&in, &i64));
    expect_eq(i64, 42);
    expect(ui_input_get_i32(&in, &i32));
    expect_eq(i32, 42);

    ui_input_set(&in, " -2147483648 ");
    expect(ui_input_get_i32(&in, &i32));
    expect_eq(i32, INT32_MIN);

    ui_input_set(&in, "2147483647");
    expect(ui_input_get_i32(&in, &i32));
    expect_eq(i32, INT32_MAX);

    ui_input_set(&in, "2147483648");
    expect(ui_input_get_i64(&in, &i64));
    expect_eq(i64, 2147483648LL);
    expect(!ui_input_get_i32(&in, &i32));
    expect_eq(i32, 0);

    ui_input_set(&in, "-2147483649");
    expect(ui_input_get_i64(&in, &i64));
    expect_eq(i64, -2147483649LL);
    expect(!ui_input_get_i32(&in, &i32));
    expect_eq(i32, 0);

    ui_input_set(&in, "+");
    expect(!ui_input_get_i64(&in, &i64));
    ui_input_set(&in, "+-1");
    expect(!ui_input_get_i64(&in, &i64));
    ui_input_set(&in, "+ 1");
    expect(!ui_input_get_i64(&in, &i64));
    ui_input_set(&in, "++1");
    expect(!ui_input_get_i64(&in, &i64));

    // Unsigned u32: exact upper bound & overflow rejection.
    ui_input_set(&in, " 4294967295 ");
    expect(ui_input_get_u32(&in, &u32));
    expect_eq(u32, UINT32_MAX);

    ui_input_set(&in, "4294967296");
    expect(!ui_input_get_u32(&in, &u32));
    expect_eq(u32, 0U);

    ui_input_set(&in, "-1");
    expect(!ui_input_get_u32(&in, &u32));

    // Float f32: finite values parse; double values overflowing FLT_MAX fail cleanly.
    ui_input_set(&in, " +3.25 ");
    expect(ui_input_get_f32(&in, &f32));
    expect_near(f32, 3.25f, 1e-6);

    ui_input_set(&in, "1e300");
    expect(!ui_input_get_f32(&in, &f32));
    expect_eq(f32, 0.0f);

    ui_input_set(&in, "nan");
    expect(!ui_input_get_f32(&in, &f32));

    ui_input_free(&in);
    ui_test_end();
}

static void t_input_utf8_and_key_isolation(void)
{
    ui_test_begin();

    struct ui_input in = ui_input();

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
    expect_str_eq(ui_clipboard_get().str, "a\xF0\x9F\x98\x80");
    expect_eq(in.buf.len, 0);
    expect_eq(in.carret, 0);

    ui_input_free(&in);
    ui_test_end();
}

static void t_input_caret_wake(void)
{
    ui_test_begin();

    struct ui_input in = ui_input();
    in.w.r = make_rect(0, 0, in.w.size.w, in.w.size.h);

    // Unfocused input does not schedule a wake deadline.
    ui_input_render(&in);
    render_clear();
    expect_eq(engine_test_take_wake(), 0);

    // Focused input schedules a non-zero wake deadline for caret blink.
    ui_input_focus(&in);
    ui_input_render(&in);
    render_clear();
    expect_gt(engine_test_take_wake(), 0);

    // Disabled-while-focused input does not schedule a wake deadline.
    in.w.disabled = true;
    ui_input_render(&in);
    render_clear();
    expect_eq(engine_test_take_wake(), 0);
    in.w.disabled = false;

    // Zero blink rate suppresses wake scheduling even when focused.
    const struct ui_input_style *orig = in.s;
    struct ui_input_style no_blink = *orig;
    no_blink.carret.blink = 0;
    in.s = &no_blink;
    ui_input_render(&in);
    render_clear();
    expect_eq(engine_test_take_wake(), 0);

    // Releasing focus stops scheduling wakeups.
    in.s = orig;
    ui_focus_clear(&in.w);
    ui_input_render(&in);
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

    struct ui_input in = ui_input();
    in.w.r = make_rect(0, 0, 6 * m.mono_w + 2 * in.s->pad.w, in.s->height);
    ui_input_set(&in, "iiWW");
    ui_input_render(&in);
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
        { 0, 0 },
        { x1, 1 },
        { x2 + 1, 2 },
        { (x2 + x3) / 2 + 2, 3 },
        { (x3 + x4) / 2 + 2, 4 },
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
    struct font_metrics m = font_metrics(font);

    struct ui_input narrow = ui_input();
    narrow.w.r = make_rect(0, 0, 4 * m.mono_w + 2 * narrow.s->pad.w, narrow.s->height);
    unit narrow_inner_w = narrow.w.w - (2 * narrow.s->pad.w);
    ui_input_render(&narrow);
    render_clear();

    ui_input_focus(&narrow);
    input_send_str(&narrow, "WWWW");
    expect_eq(narrow.carret, 4);
    unit wwww_w = font_measure(font, str_lit("WWWW")).w;
    expect_gt(wwww_w, narrow_inner_w);
    expect_eq(narrow.scroll_x, (wwww_w + 2) - narrow_inner_w);

    ui_input_render(&narrow);
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    unit cx2 = font_cursor(font, str_lit("WWWW"), 2).x;
    unit cx3 = font_cursor(font, str_lit("WWWW"), 3).x;
    unit rel2 = cx2 - narrow.scroll_x;
    unit rel3 = cx3 - narrow.scroll_x;
    require(expect_ge(rel2, 0));
    require(expect_lt(rel3, narrow_inner_w));

    input_check_click_caret(test_loc_here(), &narrow, rel2, 2);
    input_check_click_caret(test_loc_here(), &narrow, rel3, 3);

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


static void t_input_selection(void)
{
    ui_test_begin();

    struct ui_input in = ui_input(.mono = true, .value = "hello 42.5 world");
    in.w.r = make_rect(0, 0, 260, in.s->height);
    ui_input_focus(&in);

    // Ctrl+A selects all; typing replaces entire selection.
    ev_inject_key('a', ev_state_down, ev_mods_ctrl);
    (void) ui_input_event(&in);
    expect_eq(in.anchor, 0);
    expect_eq(in.carret, in.buf.len);

    // Render with active selection leaves layer stack balanced.
    ui_input_render(&in);
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    // Unmodified Left collapses selection to start; Shift+Right extends it.
    ev_inject_key(ev_key_left, ev_state_down, ev_mods_nil);
    (void) ui_input_event(&in);
    expect_eq(in.anchor, 0);
    expect_eq(in.carret, 0);

    for (size_t i = 0; i < 5; ++i) {
        ev_inject_key(ev_key_right, ev_state_down, ev_mods_shift);
        (void) ui_input_event(&in);
    }
    expect_eq(in.anchor, 0);
    expect_eq(in.carret, 5);

    // Ctrl+C copies only the selected slice; Ctrl+X cuts only the selection.
    ev_inject_key('c', ev_state_down, ev_mods_ctrl);
    (void) ui_input_event(&in);
    expect_str_eq(ui_clipboard_get().str, "hello");

    ev_inject_key('x', ev_state_down, ev_mods_ctrl);
    (void) ui_input_event(&in);
    expect_str_eq(strbuf_cstr(&in.buf), " 42.5 world");
    expect_eq(in.anchor, 0);
    expect_eq(in.carret, 0);

    // Mouse drag selection across "42.5" and paste replaces only that range.
    struct rect inner = ui_rect_inset(in.w.r, in.s->pad);
    unit y = inner.y + inner.h / 2;
    unit x1 = inner.x + font_cursor(in.s->font, strbuf_str(&in.buf), 1).x;
    unit x5 = inner.x + font_cursor(in.s->font, strbuf_str(&in.buf), 5).x;

    ev_inject_mouse(make_pos(x1, y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_input_event(&in);
    expect_eq(in.anchor, 1);
    expect_eq(in.carret, 1);

    ev_inject_mouse(make_pos(x5, y), true);
    (void) ui_input_event(&in);
    expect_eq(in.anchor, 1);
    expect_eq(in.carret, 5);

    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_input_event(&in);
    expect_eq(in.anchor, 1);
    expect_eq(in.carret, 5);

    ev_inject_key('v', ev_state_down, ev_mods_ctrl);
    (void) ui_input_event(&in);
    expect_str_eq(strbuf_cstr(&in.buf), " hello world");
    expect_eq(in.anchor, 6);
    expect_eq(in.carret, 6);

    // Double-click selects word; triple-click selects all; Backspace clears selection.
    unit x_word = inner.x + font_cursor(in.s->font, strbuf_str(&in.buf), 8).x;
    ev_inject_mouse(make_pos(x_word, y), true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    (void) ui_input_event(&in);
    expect_eq(in.anchor, 7);
    expect_eq(in.carret, 12);

    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 3);
    (void) ui_input_event(&in);
    expect_eq(in.anchor, 0);
    expect_eq(in.carret, in.buf.len);

    ev_inject_key(ev_key_backspace, ev_state_down, ev_mods_nil);
    (void) ui_input_event(&in);
    expect_eq(in.buf.len, 0);
    expect_eq(in.anchor, 0);
    expect_eq(in.carret, 0);

    // Replacing a selection succeeds even when buffer is at max_len.
    struct ui_input lim = ui_input(.max_len = 4, .value = "abcd");
    ui_input_focus(&lim);
    ui_input_select_all(&lim);
    ev_inject_text('Z');
    (void) ui_input_event(&lim);
    expect_str_eq(strbuf_cstr(&lim.buf), "Z");
    expect_eq(lim.anchor, 1);
    expect_eq(lim.carret, 1);

    ui_input_free(&lim);
    ui_input_free(&in);
    ui_test_end();
}


struct input_fuzz_state
{
    struct ui_panel *panel;
    struct ui_input in;
    struct ui_widget thief;
};

static void input_fuzz_check_invariants(
        struct test_loc loc, const struct input_fuzz_state *s)
{
    const struct ui_input *in = &s->in;
    test_scope_push(loc, "len=%zu carret=%zu anchor=%zu scroll_x=%ld",
                    in->buf.len, in->carret, in->anchor, in->scroll_x);

    ui_test_check_globals(loc);

    expect_le(in->carret, in->buf.len);
    expect_le(in->anchor, in->buf.len);
    expect_ge(in->scroll_x, 0);
    if (in->max_len)
        expect_le(in->buf.len, in->max_len);

    if (in->buf.str)
        expect_eq(in->buf.str[in->buf.len], '\0');

    if (in->carret < in->buf.len && in->buf.str) {
        uint8_t lead = (uint8_t) in->buf.str[in->carret];
        expect_ne(lead & 0xC0U, 0x80U);
    }
    if (in->anchor < in->buf.len && in->buf.str) {
        uint8_t lead = (uint8_t) in->buf.str[in->anchor];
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

static struct ui_input input_fuzz_new(struct test_fuzz *fz)
{
    static const char *const suffixes[] = { nullptr, "in", "mm", "PPI", "px" };
    bool mono = test_fuzz_bool(fz);
    size_t max_len = test_fuzz_chance(fz, 1, 3) ? test_fuzz_range(fz, 1, 24) : 0;
    const char *suf = suffixes[test_fuzz_index(fz, array_len(suffixes))];
    struct ui_input in = ui_input(.mono = mono, .max_len = max_len, .suffix = suf);
    in.w.r = make_rect(0, 0, test_fuzz_range(fz, 20, 200), in.s->height);
    ui_input_clear(&in);
    return in;
}

static void input_fuzz_op_text(struct test_fuzz *fz, struct input_fuzz_state *s)
{
    size_t burst = test_fuzz_range(fz, 1, 4);
    for (size_t i = 0; i < burst; ++i)
        ev_inject_text(input_fuzz_cp(fz));
    (void) ui_input_event(&s->in);
    ev_inject_reset();
}

static void input_fuzz_op_key(struct test_fuzz *fz, struct input_fuzz_state *s)
{
    struct ui_input *in = &s->in;
    enum ev_mods mods = ev_mods_nil;
    uint16_t key = input_fuzz_key(fz, &mods);
    enum ev_state state = ev_state_down;
    if (test_fuzz_chance(fz, 1, 6)) state = ev_state_repeat;
    else if (test_fuzz_chance(fz, 1, 8)) state = ev_state_up;

    ev_inject_key(key, state, mods);
    bool ret = ui_input_event(in);
    if (key == ev_key_return && state != ev_state_up
            && ui_widget_active(in) && ui_focus_element() == in)
    {
        expect(ret);
    }
    ev_inject_reset();
}

static void input_fuzz_op_clipboard(struct test_fuzz *fz, struct input_fuzz_state *s)
{
    struct ui_input *in = &s->in;
    char clip[64] = {0};
    if (test_fuzz_bool(fz)) {
        size_t clen = input_fuzz_bytes_buf(fz, clip, sizeof(clip), true);
        ui_clipboard_copy(clip, clen);
    }

    static constexpr uint16_t clip_keys[] = { 'a', 'c', 'v', 'x' };
    uint16_t key = clip_keys[test_fuzz_index(fz, array_len(clip_keys))];
    enum ev_mods mods = ev_mods_ctrl;
    if (test_fuzz_bool(fz)) mods |= ev_mods_caps_lock;
    if (test_fuzz_chance(fz, 1, 6)) mods |= ev_mods_shift;

    size_t lo = locus_min(in->anchor, in->carret);
    size_t hi = locus_max(in->anchor, in->carret);
    bool expect_copy = (key == 'c' || key == 'x') && !(mods & ev_mods_shift)
        && hi > lo && ui_widget_active(&in->w) && ui_focus_element() == &in->w
        && !ui_capture_is(&in->w);
    char exp_slice[64] = {0};
    size_t exp_len = 0;
    if (expect_copy && hi - lo < sizeof(exp_slice)) {
        exp_len = hi - lo;
        memcpy(exp_slice, in->buf.str + lo, exp_len);
    }

    ev_inject_key(key, ev_state_down, mods);
    (void) ui_input_event(in);
    ev_inject_reset();

    if (expect_copy && exp_len) {
        struct str pasted = ui_clipboard_get();
        expect_eq(pasted.len, exp_len);
        if (pasted.len == exp_len)
            expect_mem_eq(pasted.str, exp_slice, exp_len);
    }
}

static void input_fuzz_op_click(struct test_fuzz *fz, struct input_fuzz_state *s)
{
    struct ui_input *in = &s->in;
    struct pos p = {0};
    if (test_fuzz_chance(fz, 3, 4)) {
        unit span = locus_max(in->w.w + 8, (unit) 16);
        unit rx = (unit) test_fuzz_irange(fz, -4, span);
        unit ry = (unit) test_fuzz_irange(fz, 0, locus_max(in->w.h - 1, (unit) 0));
        p = make_pos(in->w.x + rx, in->w.y + ry);
    }
    else {
        p = make_pos(in->w.x + in->w.w + 50, in->w.y + in->w.h + 50);
    }

    if (test_fuzz_chance(fz, 1, 3)) {
        // Drag selection (down -> move -> optional capture-loss -> up).
        ev_inject_mouse(p, true);
        ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
        (void) ui_input_event(in);
        unit dx = (unit) test_fuzz_irange(fz, -120, 120);
        ev_inject_mouse(make_pos(p.x + dx, p.y), true);
        (void) ui_input_event(in);
        if (test_fuzz_chance(fz, 1, 5)) {
            ui_capture_set(&s->thief, ev_button_left);
            ui_capture_release(&s->thief);
        }
        ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
        (void) ui_input_event(in);
        ev_inject_reset();
        return;
    }

    ev_inject_mouse(p, true);
    enum ev_state st_btn = test_fuzz_chance(fz, 4, 5)
        ? ev_state_up
        : ev_state_down;
    uint8_t btn = test_fuzz_chance(fz, 5, 6)
        ? ev_button_left
        : ev_button_right;
    enum ev_mods mods = test_fuzz_chance(fz, 1, 5) ? ev_mods_shift : ev_mods_nil;
    uint8_t clicks = 1;
    if (st_btn == ev_state_down && test_fuzz_chance(fz, 1, 5))
        clicks = (uint8_t) test_fuzz_irange(fz, 2, 3);
    ev_inject_button_clicks(btn, st_btn, mods, clicks);
    (void) ui_input_event(in);
    ev_inject_reset();
}

static void input_fuzz_op_set_and_parse(struct test_fuzz *fz, struct input_fuzz_state *s)
{
    struct ui_input *in = &s->in;
    char buf[64] = {0};
    if (test_fuzz_chance(fz, 1, 5)) {
        ui_input_clear(in);
    }
    else if (test_fuzz_chance(fz, 1, 8)) {
        ui_input_set(in, nullptr);
    }
    else {
        (void) input_fuzz_bytes_buf(fz, buf, sizeof(buf), false);
        ui_input_set(in, buf);
    }

    const char *str = nullptr;
    size_t slen = ui_input_get_str(in, &str);
    expect_not_null(str);
    if (str) expect_eq(strnlen(str, slen + 1), slen);

    struct str trimmed = str_trim(strbuf_str(&in->buf));
    int64_t ival = 0;
    bool iok = ui_input_get_i64(in, &ival);
    int32_t i32 = 0;
    bool i32_ok = ui_input_get_i32(in, &i32);
    expect_eq(i32_ok, (bool) (iok && ival >= INT32_MIN && ival <= INT32_MAX));
    if (i32_ok) expect_eq((int64_t) i32, ival);

    uint64_t uval = 0, exp_u = 0;
    bool uok = ui_input_get_u64(in, &uval);
    expect_eq(uok, str_parse_u64(trimmed, &exp_u));
    if (uok) expect_eq(uval, exp_u);
    uint32_t u32 = 0;
    bool u32_ok = ui_input_get_u32(in, &u32);
    expect_eq(u32_ok, (bool) (uok && uval <= UINT32_MAX));
    if (u32_ok) expect_eq((uint64_t) u32, uval);

    uint64_t hval = 0, exp_h = 0;
    bool hok = ui_input_get_hex(in, &hval);
    expect_eq(hok, str_parse_hex(trimmed, &exp_h));
    if (hok) expect_eq(hval, exp_h);

    double fval = 0.0, exp_f = 0.0;
    bool fok = ui_input_get_f64(in, &fval);
    expect_eq(fok, str_parse_f64(trimmed, &exp_f));
    if (fok && isfinite(exp_f)) expect_eq(fval, exp_f);
    float f32 = 0.0f;
    bool f32_ok = ui_input_get_f32(in, &f32);
    expect_eq(f32_ok, (bool) (fok && isfinite((float) fval)));
    if (f32_ok) expect(isfinite(f32));
}

static void input_fuzz_op_flags(struct test_fuzz *fz, struct input_fuzz_state *s)
{
    switch (test_fuzz_range(fz, 0, 4))
    {
    case 0: { ui_widget_hide(&s->in.w); break; }
    case 1: { ui_widget_show(&s->in.w); break; }
    case 2: { ui_widget_disable(&s->in.w); break; }
    case 3: { ui_widget_enable(&s->in.w); break; }
    default: { ui_input_focus(&s->in); break; }
    }
}

static void input_fuzz_op_render(struct test_fuzz *fz, struct input_fuzz_state *s)
{
    struct ui_input *in = &s->in;
    switch (test_fuzz_range(fz, 0, 3))
    {
    case 0: { in->w.r = make_rect(0, 0, 0, 0); break; }
    case 1: { in->w.r = make_rect(10, 20, 2, 2); break; }
    case 2: { in->w.r = make_rect(0, 0, 10000, in->w.size.h); break; }
    default: { in->w.r = make_rect(0, 0, in->w.size.w, in->w.size.h); break; }
    }

    ui_input_render(in);
    ui_test_check_render_flush(test_loc_here());

    unit sx0 = in->scroll_x;
    ui_input_render(in);
    ui_test_check_render_flush(test_loc_here());
    expect_eq(in->scroll_x, sx0);

    if (test_fuzz_chance(fz, 1, 3))
        ui_test_check_measure(test_loc_here(), &in->w);
}

static void t_input_fuzz(void)
{
    static const test_fuzz_op_t(struct input_fuzz_state) ops[] = {
        { 5, "text",          input_fuzz_op_text },
        { 5, "key",           input_fuzz_op_key },
        { 3, "clipboard",     input_fuzz_op_clipboard },
        { 3, "click",         input_fuzz_op_click },
        { 3, "set_and_parse", input_fuzz_op_set_and_parse },
        { 2, "flags",         input_fuzz_op_flags },
        { 3, "render",        input_fuzz_op_render },
    };

    ui_test_begin();

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(128);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        ev_inject_reset();
        ui_clipboard_clear();
        ui_focus_reset();
        ui_tooltip_unset();

        struct input_fuzz_state s = {
            .panel = ui_panel_alloc_menu(make_dim(120, 40)),
            .in = input_fuzz_new(&fz),
            .thief = make_ui_widget(make_dim(10, 10)),
        };
        require_not_null(s.panel);
        struct rect r0 = s.in.w.r;
        ui_layout_build(s.panel) {
            ui_item(&s.in, .w = ui_grow(1));
        }
        s.in.w.r = r0;
        ui_input_focus(&s.in);
        input_fuzz_check_invariants(test_loc_here(), &s);

        test_fuzz_steps(&fz, &s, ops, 8, 48, input_fuzz_check_invariants);

        ui_capture_release(&s.thief);
    ui_panel_free(s.panel);
    ui_widget_free(&s.thief);
    ev_inject_reset();
    ui_tooltip_unset();
    ui_clipboard_clear();
    ui_test_check_teardown(test_loc_here());
}

    ui_test_end();
}

static void t_input_poll_signals(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(220, 120), "form");
    require_not_null(p);

    struct ui_input in = ui_input(.max_len = 6);
    struct ui_button other = ui_button(.text = "Other");
    ui_layout_build(p) {
        ui_item(&in, .w = ui_grow(1));
        ui_item(&other);
    }
    ui_panel_render(p, make_rect(0, 0, 220, 120));
    render_clear();

    ui_input_focus(&in);
    expect(in.was_focused);
    expect_eq(ui_input_poll(&in), ui_input_ev_none);

    // Non-mutating edits (empty backspace/delete/cut, arrows, copy, select-all) never emit changed.
    ev_inject_key(ev_key_backspace, ev_state_down, ev_mods_nil);
    ev_inject_key(ev_key_delete, ev_state_down, ev_mods_nil);
    ev_inject_key('x', ev_state_down, ev_mods_ctrl);
    ev_inject_key('c', ev_state_down, ev_mods_ctrl);
    ev_inject_key('a', ev_state_down, ev_mods_ctrl);
    expect_eq(ui_input_poll(&in), ui_input_ev_none);

    // Text insert mutates buf -> changed.
    ev_inject_text('a');
    ev_inject_text('b');
    expect_eq(ui_input_poll(&in), ui_input_ev_changed);

    // Move caret and Return -> submitted without changed.
    ev_inject_key(ev_key_left, ev_state_down, ev_mods_nil);
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    expect_eq(ui_input_poll(&in), ui_input_ev_submitted);

    // Ctrl+A + Ctrl+X mutates buf -> changed.
    ev_inject_key('a', ev_state_down, ev_mods_ctrl);
    ev_inject_key('x', ev_state_down, ev_mods_ctrl);
    expect_eq(ui_input_poll(&in), ui_input_ev_changed);
    expect_str_eq(strbuf_cstr(&in.buf), "");

    // Ctrl+V of non-empty clipboard -> changed; paste of empty/ctrl-only -> none.
    expect_eq(ui_input_poll(&in), ui_input_ev_none);
    ev_inject_key('v', ev_state_down, ev_mods_ctrl);
    expect_eq(ui_input_poll(&in), ui_input_ev_changed);
    expect_str_eq(strbuf_cstr(&in.buf), "ab");

    ui_clipboard_copy("\n\t", 2);
    ev_inject_key('v', ev_state_down, ev_mods_ctrl);
    expect_eq(ui_input_poll(&in), ui_input_ev_none);

    // Backspace & Delete mutate buf -> changed; max_len rejects extra insert -> none.
    ev_inject_key(ev_key_backspace, ev_state_down, ev_mods_nil);
    expect_eq(ui_input_poll(&in), ui_input_ev_changed);
    ui_input_set(&in, "123456");
    ev_inject_text('7');
    expect_eq(ui_input_poll(&in), ui_input_ev_none);

    // Escape sets cancelled and is mutually exclusive with blurred.
    in.anchor = 0;
    in.carret = 3;
    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    enum ui_input_ev esc_ev = ui_input_poll(&in);
    expect_eq(esc_ev, ui_input_ev_cancelled);
    expect(!(esc_ev & ui_input_ev_blurred));
    expect(!in.was_focused);
    expect_null(ui_focus_element());

    // Blur (via another widget acquiring focus or outside click) emits blurred & resets selection.
    ui_input_focus(&in);
    in.anchor = 1;
    in.carret = 4;
    ui_focus_acquire(p, &other.w);
    expect_eq(ui_input_poll(&in), ui_input_ev_blurred);
    expect_eq(in.anchor, in.carret);
    expect(!in.was_focused);

    // Hiding/disabling focused input must NOT emit a phantom blur on re-show.
    ui_input_focus(&in);
    expect(in.was_focused);
    ui_panel_hide(p);
    expect(!in.was_focused);
    expect_eq(ui_input_poll(&in), ui_input_ev_none);
    ui_panel_show(p);
    expect_eq(ui_input_poll(&in), ui_input_ev_none);

    ui_widget_hide(&in.w);
    expect(!in.was_focused);
    ui_widget_show(&in.w);
    expect_eq(ui_input_poll(&in), ui_input_ev_none);

    ui_panel_free(p);
    ui_test_end();
}

static void t_input_sync(void)
{
    ui_test_begin();

    struct ui_input in = ui_input(.value = "init");
    expect(ui_input_sync(&in, str_lit("next")));
    expect_str_eq(strbuf_cstr(&in.buf), "next");
    expect(!ui_input_sync(&in, str_lit("next")));
    expect(ui_input_sync_cstr(&in, "cstr"));
    expect(!ui_input_sync_cstr(&in, "cstr"));
    expect(ui_input_syncf(&in, "val=%d", 42));
    expect_str_eq(strbuf_cstr(&in.buf), "val=42");
    expect(!ui_input_syncf(&in, "val=%d", 42));

    // Focused input refuses sync without modifying text.
    ui_input_focus(&in);
    expect(!ui_input_sync(&in, str_lit("blocked")));
    expect(!ui_input_sync_cstr(&in, "blocked"));
    expect(!ui_input_syncf(&in, "blocked-%d", 1));
    expect_str_eq(strbuf_cstr(&in.buf), "val=42");

    ui_input_free(&in);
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
    test_case(input_str_and_setf),
    test_case(input_get_u64),
    test_case(input_get_hex),
    test_case(input_get_f64),
    test_case(input_get_numeric),
    test_case(input_utf8_and_key_isolation),
    test_case(input_caret_wake),
    test_case(input_proportional_hit),
    test_case(input_proportional_scroll),
    test_case(input_selection),
    test_case(input_poll_signals),
    test_case(input_sync),
    test_fuzz_case(input_fuzz),
};
